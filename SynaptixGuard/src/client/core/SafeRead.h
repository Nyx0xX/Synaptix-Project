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

// Stage G Rev4: Namespace-scope inline atomics eliminate MSVC's function-local _Init_thread_epoch TLS guard (~10k calls/frame).
inline std::atomic<unsigned> g_frameEpoch{16};
inline std::atomic<uint64_t> g_totalQueries{0};
inline std::atomic<uint64_t> g_totalEvictions{0};
inline std::atomic<ULONGLONG> g_generationStart{0};
inline std::atomic<uint32_t> g_frameGen{1u};

__forceinline std::atomic<unsigned>& FrameEpoch() noexcept { return g_frameEpoch; }
__forceinline std::atomic<uint64_t>& TotalQueries() noexcept { return g_totalQueries; }
__forceinline std::atomic<uint64_t>& TotalEvictions() noexcept { return g_totalEvictions; }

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
    static constexpr size_t PageBuckets = 256;  // Stage G Rev4: 256 * 4 * 16B = 16 KB L1d footprint
    static constexpr size_t PageWays = 4;
    struct PageEntry {
        uintptr_t pageBase = 0;
        uintptr_t regionEnd = 0;
        unsigned epoch = 0;
        bool readable = false;
        bool writable = false;
    };
    PageEntry pages[PageBuckets][PageWays] = {};
    uint8_t nextWay[PageBuckets] = {};
    size_t used = 0, next = 0, last = 0;
    uintptr_t low[Slots] = {};
    size_t size[Slots] = {};
    unsigned slotEpoch[Slots] = {};
    bool readable[Slots] = {};
    bool writable[Slots] = {};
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
    const ULONGLONG tick = GetTickCount64();
    const ULONGLONG started = g_generationStart.load(std::memory_order_relaxed);
    if (tick - started >= EpochSliceMs) {
        g_generationStart.store(tick, std::memory_order_relaxed);
        g_frameEpoch.fetch_add(1, std::memory_order_relaxed);
    }
    Cache& cache = ThreadCache();
    if (++cache.advances < 1800) return;
    // [Aether] Disabled noisy periodic [SafeRead] diagnostic log that spams ZoneServer console.
    // Core::Log("[SafeRead] 1800 frame ends: calls=%u queries=%u unreadable=%u evictions=%u", cache.calls, cache.queries, cache.unreadable, cache.evictions);
    cache.advances = cache.calls = cache.queries = cache.unreadable = cache.evictions = 0;
}

// Readable sections of the process image (RF_Online.bin). They are mapped for the life of the process, so reads of fixed
// addresses (base + RVA) never need a query at all.
struct ImageRange { uintptr_t low; size_t size; bool writable; };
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
            if (size) found.range[found.count++] = {base + section[i].VirtualAddress, size, (flags & IMAGE_SCN_MEM_WRITE) != 0};
        }
        return found;
    }();
    return image;
}

// Bytes accessible (readable or writable) from `address` to the end of its committed region; 0 if inaccessible.
inline size_t QueryRegion(uintptr_t address, bool requireWrite) {
    if (!address) return 0;
    Cache& cache = ThreadCache();
    ++cache.calls;
    // Stage F/G Rev4: Probe 4-way 256-bucket page hash cache FIRST (16 KB L1d footprint).
    const unsigned now = g_frameEpoch.load(std::memory_order_relaxed);
    const uintptr_t page = address & ~uintptr_t(0xFFF);
    const size_t bucket = static_cast<size_t>(((address >> 12) * 2654435761u) & (Cache::PageBuckets - 1));
    // Stagger bucket invalidation across 16 sub-epochs so only 1/16th of buckets expire per 625 ms slice.
    const unsigned bucketEpoch = (now + (static_cast<unsigned>(bucket) & 15u)) >> 4;
    Cache::PageEntry* ways = cache.pages[bucket];
    for (size_t w = 0; w < Cache::PageWays; ++w) {
        if (ways[w].epoch == bucketEpoch && ways[w].pageBase == page) {
            const bool ok = requireWrite ? ways[w].writable : ways[w].readable;
            return ok ? (ways[w].regionEnd - address) : 0;
        }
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
            ways[w].writable = image.range[i].writable;
            const bool ok = requireWrite ? image.range[i].writable : true;
            return ok ? (image.range[i].size - (address - image.range[i].low)) : 0;
        }
    }
    auto storePage = [&](uintptr_t regionLow, size_t regionSize, bool canRead, bool canWrite) {
        const size_t w = cache.nextWay[bucket] & (Cache::PageWays - 1u);
        cache.nextWay[bucket] = static_cast<uint8_t>((w + 1u) & (Cache::PageWays - 1u));
        ways[w].pageBase = page;
        ways[w].regionEnd = regionLow + regionSize;
        ways[w].epoch = bucketEpoch;
        ways[w].readable = canRead;
        ways[w].writable = canWrite;
    };
    // Stage G Rev4: Per-slot L2 epoch expiry avoids wiping all 1,024 L2 entries simultaneously every 10s.
    if (cache.last < cache.used && (now - cache.slotEpoch[cache.last]) < 16u &&
        address - cache.low[cache.last] < cache.size[cache.last]) {
        const bool canRead = cache.readable[cache.last];
        const bool canWrite = cache.writable[cache.last];
        storePage(cache.low[cache.last], cache.size[cache.last], canRead, canWrite);
        const bool ok = requireWrite ? canWrite : canRead;
        return ok ? cache.size[cache.last] - (address - cache.low[cache.last]) : 0;
    }
    size_t staleSlot = Cache::Slots;
    for (size_t i = 0; i < cache.used; ++i) {
        if (address - cache.low[i] < cache.size[i]) {
            if ((now - cache.slotEpoch[i]) < 16u) {
                cache.last = i;
                const bool canRead = cache.readable[i];
                const bool canWrite = cache.writable[i];
                storePage(cache.low[i], cache.size[i], canRead, canWrite);
                const bool ok = requireWrite ? canWrite : canRead;
                return ok ? cache.size[i] - (address - cache.low[i]) : 0;
            }
            staleSlot = i;
        }
    }
    MEMORY_BASIC_INFORMATION region{};
    ++cache.queries;
    g_totalQueries.fetch_add(1, std::memory_order_relaxed);
    if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region))) return 0;
    const uintptr_t low = reinterpret_cast<uintptr_t>(region.BaseAddress);
    if (address - low >= region.RegionSize) return 0;
    constexpr DWORD kWriteMask = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    const bool canRead = region.State == MEM_COMMIT && !(region.Protect & (PAGE_NOACCESS | PAGE_GUARD));
    const bool canWrite = canRead && ((region.Protect & kWriteMask) != 0);
    if (!canRead) ++cache.unreadable;
    size_t slot = staleSlot;
    if (slot == Cache::Slots) {
        if (cache.used == Cache::Slots) {
            ++cache.evictions;
            g_totalEvictions.fetch_add(1, std::memory_order_relaxed);
            slot = cache.next++ % Cache::Slots;
        } else {
            slot = cache.used++;
        }
    }
    cache.low[slot] = low;
    cache.size[slot] = region.RegionSize;
    cache.slotEpoch[slot] = now;
    cache.readable[slot] = canRead;
    cache.writable[slot] = canWrite;
    cache.last = slot;
    storePage(low, region.RegionSize, canRead, canWrite);
    const bool ok = requireWrite ? canWrite : canRead;
    return ok ? region.RegionSize - (address - low) : 0;
}

// Bytes readable from `address` to the end of its committed, accessible region; 0 if it is not readable.
inline size_t Room(uintptr_t address) { return QueryRegion(address, false); }

inline bool Readable(uintptr_t address, size_t count) { return count <= Room(address); }

// Drop-in pointer readability check (true when the range is NOT readable) via per-frame region cache.
inline bool IsBad(const void* pointer, size_t count) { return !Readable(reinterpret_cast<uintptr_t>(pointer), count); }

// Writeability check (true when range is NOT safely writable) via fast L1/L2 page cache.
inline bool IsBadWrite(const void* pointer, size_t count) {
    if (!pointer || count == 0) return true;
    return count > QueryRegion(reinterpret_cast<uintptr_t>(pointer), true);
}

}
