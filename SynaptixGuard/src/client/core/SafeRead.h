#pragma once
#include "core/Globals.h"
#include "core/Logger.h"  // winsock2.h has to come before windows.h, Globals.h orders them
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <intrin.h>
#include <memory>

// Readability checks for native memory, shared by every mod that reads RF fields from the render thread.
//
// A mod reads thousands of fields per frame (the item slots alone: ~9,000 checks) from a few dozen regions. A VirtualQuery in the RF
// process measured ~25 us each, and answering each region again every frame cost ~15% of the saturated main thread, so the answer per
// region is kept per thread for Lifetime ms. A region that was readable is assumed to stay readable for that long (the item-slot callbacks
// run under SEH, see hooks/UI.cpp, so a stale answer there costs one skipped icon at worst). Sections of the RF image skip the cache
// entirely. The host calls AdvanceFrame() from the Present hook, which also moves the generation clock.
namespace SafeRead {

constexpr ULONGLONG Lifetime = 10000;  // ms an answer is kept (16 staggered slices of 625 ms)
constexpr ULONGLONG EpochSliceMs = Lifetime / 16;
inline std::atomic<unsigned>& FrameEpoch() { static std::atomic<unsigned> value{16}; return value; }
inline std::atomic<uint64_t>& TotalQueries() { static std::atomic<uint64_t> value{0}; return value; }
inline std::atomic<uint64_t>& TotalEvictions() { static std::atomic<uint64_t> value{0}; return value; }
inline std::atomic<uint32_t> g_frameGen{1u};

__forceinline uint32_t CurrentFrameGen() noexcept {
    return g_frameGen.load(std::memory_order_relaxed);
}

__forceinline DWORD FastCurrentThreadId() noexcept {
#if defined(_M_IX86)
    return static_cast<DWORD>(__readfsdword(0x24));
#elif defined(_M_X64)
    return static_cast<DWORD>(__readgsdword(0x48));
#else
    return GetCurrentThreadId();
#endif
}

// Per-thread answers for the current frame. Unreadable regions are kept too: a probe of a stale pointer repeats every frame.
struct Cache {
    static constexpr size_t Slots = 1024;
    static constexpr size_t PageBuckets = 512;
    static constexpr size_t PageWays = 4;
    struct PageEntry {
        uintptr_t pageBase = 0;
        uintptr_t regionEnd = 0;
        unsigned epoch = 0;
        bool readable = false;
    };
    PageEntry pages[PageBuckets][PageWays] = {};
    uint8_t nextWay[PageBuckets] = {};
    unsigned seen = 0; size_t used = 0, next = 0, last = 0;
    uintptr_t low[Slots] = {}; size_t size[Slots] = {}; bool readable[Slots] = {};
    unsigned calls = 0, queries = 0, unreadable = 0, evictions = 0, advances = 0;
};

// Stage G: Zero-TLS render-thread fast path (trivially destructible .bss, DLL-unload safe).
inline std::atomic<DWORD> g_renderThreadId{0u};
inline Cache g_renderCache{};

inline void ResetRenderThread() noexcept {
    g_renderThreadId.store(0u, std::memory_order_release);
}

__declspec(noinline) inline Cache& SlowThreadCache() {
    thread_local std::unique_ptr<Cache> cache;
    if (!cache) cache = std::make_unique<Cache>();
    return *cache;
}

inline Cache& ThreadCache() {
    const DWORD rtid = g_renderThreadId.load(std::memory_order_relaxed);
    if (rtid != 0u && FastCurrentThreadId() == rtid) {
        return g_renderCache;
    }
    return SlowThreadCache();
}

// Called once at the end of every frame. Registers the render thread fast-path, bumps CurrentFrameGen(),
// and advances the staggered epoch clock every EpochSliceMs.
inline void AdvanceFrame() {
    if (g_renderThreadId.load(std::memory_order_relaxed) == 0u) {
        DWORD expected = 0u;
        g_renderThreadId.compare_exchange_strong(expected, FastCurrentThreadId(), std::memory_order_release, std::memory_order_relaxed);
    }
    g_frameGen.fetch_add(1u, std::memory_order_relaxed);
    static std::atomic<ULONGLONG> generationStart{0};
    const ULONGLONG tick = GetTickCount64(), started = generationStart.load(std::memory_order_relaxed);
    if (tick - started >= EpochSliceMs) { generationStart.store(tick, std::memory_order_relaxed); FrameEpoch().fetch_add(1, std::memory_order_relaxed); }
    Cache& cache = ThreadCache();
    if (++cache.advances < 1800) return;
    // [Aether] Disabled noisy periodic [SafeRead] diagnostic log that spams ZoneServer console.
    // Core::Log("[SafeRead] 1800 frame ends: calls=%u queries=%u unreadable=%u evictions=%u", cache.calls, cache.queries, cache.unreadable, cache.evictions);
    cache.advances = cache.calls = cache.queries = cache.unreadable = cache.evictions = 0;
}

// Readable sections of the process image (RF_Online.bin). They are mapped for the life of the process, so reads of fixed
// addresses (base + RVA) never need a query at all.
struct ImageRange { uintptr_t low; size_t size; };
struct MainImage { ImageRange range[16]; size_t count = 0; };
inline const MainImage& Image() {
    static const MainImage image = [] {
        MainImage found;
        const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (!base) return found;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return found;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return found;
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections && found.count < 16; ++i) {
            const DWORD flags = section[i].Characteristics;
            if (!(flags & IMAGE_SCN_MEM_READ) || (flags & IMAGE_SCN_MEM_DISCARDABLE)) continue;
            const size_t size = section[i].Misc.VirtualSize ? section[i].Misc.VirtualSize : section[i].SizeOfRawData;
            if (size) found.range[found.count++] = {base + section[i].VirtualAddress, size};
        }
        return found;
    }();
    return image;
}

// Bytes readable from `address` to the end of its committed, accessible region; 0 if it is not readable.
inline size_t Room(uintptr_t address) {
    if (!address) return 0;
    Cache& cache = ThreadCache();
    ++cache.calls;
    // Stage F: Probe 4-way page hash cache FIRST (99%+ hot-path pointers are heap, skipping PE section scan).
    const unsigned now = FrameEpoch().load(std::memory_order_relaxed);
    const uintptr_t page = address & ~uintptr_t(0xFFF);
    const size_t bucket = static_cast<size_t>(((address >> 12) * 2654435761u) & (Cache::PageBuckets - 1));
    // Stagger bucket invalidation across 16 sub-epochs so only 1/16th of buckets expire per 625 ms slice.
    const unsigned bucketEpoch = (now + (static_cast<unsigned>(bucket) & 15u)) >> 4;
    Cache::PageEntry* ways = cache.pages[bucket];
    for (size_t w = 0; w < Cache::PageWays; ++w) {
        if (ways[w].epoch == bucketEpoch && ways[w].pageBase == page)
            return ways[w].readable ? (ways[w].regionEnd - address) : 0;
    }
    const MainImage& image = Image();
    for (size_t i = 0; i < image.count; ++i) {
        if (address - image.range[i].low < image.range[i].size) {
            const size_t w = cache.nextWay[bucket] & (Cache::PageWays - 1u);
            cache.nextWay[bucket] = static_cast<uint8_t>((w + 1u) & (Cache::PageWays - 1u));
            ways[w].pageBase = page;
            ways[w].regionEnd = image.range[i].low + image.range[i].size;
            ways[w].epoch = bucketEpoch;
            ways[w].readable = true;
            return image.range[i].size - (address - image.range[i].low);
        }
    }
    const unsigned majorEpoch = now >> 4;
    if (cache.seen != majorEpoch) { cache.seen = majorEpoch; cache.used = 0; cache.next = 0; cache.last = 0; }
    auto storePage = [&](uintptr_t regionLow, size_t regionSize, bool ok) {
        const size_t w = cache.nextWay[bucket] & (Cache::PageWays - 1u);
        cache.nextWay[bucket] = static_cast<uint8_t>((w + 1u) & (Cache::PageWays - 1u));
        ways[w].pageBase = page;
        ways[w].regionEnd = regionLow + regionSize;
        ways[w].epoch = bucketEpoch;
        ways[w].readable = ok;
    };
    if (cache.last < cache.used && address - cache.low[cache.last] < cache.size[cache.last]) {
        const bool ok = cache.readable[cache.last];
        storePage(cache.low[cache.last], cache.size[cache.last], ok);
        return ok ? cache.size[cache.last] - (address - cache.low[cache.last]) : 0;
    }
    for (size_t i = 0; i < cache.used; ++i) {
        if (address - cache.low[i] < cache.size[i]) {
            cache.last = i;
            const bool ok = cache.readable[i];
            storePage(cache.low[i], cache.size[i], ok);
            return ok ? cache.size[i] - (address - cache.low[i]) : 0;
        }
    }
    MEMORY_BASIC_INFORMATION region{};
    ++cache.queries;
    TotalQueries().fetch_add(1, std::memory_order_relaxed);
    if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region))) return 0;
    const uintptr_t low = reinterpret_cast<uintptr_t>(region.BaseAddress);
    if (address - low >= region.RegionSize) return 0;
    const bool ok = region.State == MEM_COMMIT && !(region.Protect & (PAGE_NOACCESS | PAGE_GUARD));
    if (!ok) ++cache.unreadable;
    if (cache.used == Cache::Slots) {
        ++cache.evictions;
        TotalEvictions().fetch_add(1, std::memory_order_relaxed);
    }
    const size_t slot = cache.used < Cache::Slots ? cache.used++ : cache.next++ % Cache::Slots;
    cache.low[slot] = low; cache.size[slot] = region.RegionSize; cache.readable[slot] = ok; cache.last = slot;
    storePage(low, region.RegionSize, ok);
    return ok ? region.RegionSize - (address - low) : 0;
}

inline bool Readable(uintptr_t address, size_t count) { return count <= Room(address); }

// Drop-in pointer readability check (true when the range is NOT readable) via per-frame region cache.
inline bool IsBad(const void* pointer, size_t count) { return !Readable(reinterpret_cast<uintptr_t>(pointer), count); }

// Writeability check (true when range is NOT safely writable) using VirtualQuery.
inline bool IsBadWrite(const void* pointer, size_t count) {
    if (!pointer || count == 0) return true;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(pointer);
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(pointer, &mbi, sizeof(mbi))) return true;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return true;
    constexpr DWORD kWriteMask = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kWriteMask) == 0) return true;
    const uintptr_t low = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    return (addr - low) + count > mbi.RegionSize;
}

}
