#pragma once
#include "diagnostics/EngineReferenceProbe.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

// Read-only profile for decoded local payload SHA-256 25218ea1...1a63f171.
// Never apply these offsets to an unrecognised renderer or write its fields.
namespace Diagnostics::ResetEvidence {
static_assert(sizeof(void*) == 4, "The local renderer profile is PE32 only");
inline std::atomic<uintptr_t> profileBase{0};
inline volatile LONG wrapperDepth = 0, originalDepth = 0, reentries = 0;
inline constexpr std::array<unsigned char,16> Entry{{0x8d,0x4c,0x24,0x04,0x83,0xe4,0xf0,0xff,0x71,0xfc,0x55,0x89,0xe5,0x57,0x56,0x53}};
inline constexpr std::array<unsigned char,14> CounterGate{{0x8b,0x83,0x14,0x08,0x00,0x00,0x85,0xc0,0x0f,0x85,0xc5,0x01,0x00,0x00}};
inline constexpr std::array<unsigned char,5> InvalidReturn{{0xbe,0x6c,0x08,0x76,0x88}};

inline bool Readable(uintptr_t address, size_t size) {
    MEMORY_BASIC_INFORMATION region{};
    if (!address || !VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) ||
        region.State != MEM_COMMIT || (region.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    constexpr DWORD read = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    const uintptr_t start = reinterpret_cast<uintptr_t>(region.BaseAddress);
    return (region.Protect & read) && address >= start && address - start <= region.RegionSize &&
        size <= region.RegionSize - (address - start);
}
template<class T> inline bool Read(uintptr_t address, T& value) {
    if (!Readable(address, sizeof(T))) return false;
    memcpy(&value, reinterpret_cast<void*>(address), sizeof(T)); return true;
}
template<size_t N> inline bool Matches(uintptr_t address, const std::array<unsigned char,N>& bytes) {
    return Readable(address, N) && !memcmp(reinterpret_cast<void*>(address), bytes.data(), N);
}
inline bool Configure(void* resetTarget) {
    profileBase.store(0, std::memory_order_release);
    EngineReference::Guard guard;
    if (!guard) return false;
    MEMORY_BASIC_INFORMATION region{};
    const uintptr_t target = reinterpret_cast<uintptr_t>(resetTarget);
    bool supported = target && VirtualQuery(resetTarget, &region, sizeof(region)) && region.Type == MEM_PRIVATE;
    const uintptr_t base = reinterpret_cast<uintptr_t>(region.AllocationBase);
    supported = supported && target >= base && target - base == 0x2F9D0 &&
        Matches(target, Entry) && Matches(base + 0x2FAB5, CounterGate) && Matches(base + 0x2FD06, InvalidReturn);
    if (supported) profileBase.store(base, std::memory_order_release);
    EngineReference::WriteLocked("reset-layout profile=local-25218ea1 shape-verified=%u private-fields-enabled=%u",
                                           supported ? 1u : 0u, supported ? 1u : 0u);
    return supported;
}
struct Snapshot {
    unsigned valid = 0;
    uint32_t resources = 0, lostState = 0;
    unsigned char countEnabled = 0, extended = 0;
};
inline Snapshot Inspect(const void* device) {
    Snapshot result;
    const uintptr_t base = profileBase.load(std::memory_order_acquire), object = reinterpret_cast<uintptr_t>(device);
    uintptr_t table = 0, parent = 0; MEMORY_BASIC_INFORMATION region{};
    if (!base || !Read(object, table) || !VirtualQuery(reinterpret_cast<void*>(table), &region, sizeof(region)) ||
        reinterpret_cast<uintptr_t>(region.AllocationBase) != base) return result;
    if (Read(object + 0x814, result.resources)) result.valid |= 1;
    if (Read(object + 0x3D5, result.countEnabled)) result.valid |= 2;
    if (Read(object + 0x80C, result.lostState)) result.valid |= 4;
    if (Read(object + 0xC, parent) && Read(parent + 0x18, result.extended)) result.valid |= 8;
    return result;
}
inline void Observe(const char* phase, const void* device) {
    EngineReference::Guard guard; if (!guard) return;
    const Snapshot value = Inspect(device);
    EngineReference::WriteLocked("reset-evidence phase=%s valid=0x%X resources=%lu count-enabled=%u extended=%u lost-state=%lu wrapper-depth=%ld original-depth=%ld",
        phase, value.valid, static_cast<unsigned long>(value.resources), value.countEnabled, value.extended,
        static_cast<unsigned long>(value.lostState), InterlockedCompareExchange(&wrapperDepth,0,0),
        InterlockedCompareExchange(&originalDepth,0,0));
}
struct WrapperScope {
    WrapperScope() { InterlockedIncrement(&wrapperDepth); }
    ~WrapperScope() { InterlockedDecrement(&wrapperDepth); }
};
struct OriginalScope {
    OriginalScope() { InterlockedIncrement(&originalDepth); }
    ~OriginalScope() { InterlockedDecrement(&originalDepth); }
};
inline void ObserveEndSceneEntry() {
    const LONG depth = InterlockedCompareExchange(&wrapperDepth,0,0);
    if (!depth) return;
    const LONG count = InterlockedIncrement(&reentries);
    EngineReference::Guard guard;
    if (guard && count <= 8) EngineReference::WriteLocked("reset-render-reentry count=%ld wrapper-depth=%ld original-depth=%ld",
        count, depth, InterlockedCompareExchange(&originalDepth,0,0));
}
} // namespace Diagnostics::ResetEvidence
