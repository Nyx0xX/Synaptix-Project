#pragma once
#include <windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace Hooks::NativeRect {
// RF Online 4.15 sub_8B9700: five DWORD stack arguments, caller cleanup,
// EAX forwarded from sub_8B5CE0 (ASM 2058552-2058594). The hook owner publishes
// its pre-verified original trampoline; consumers never re-hook this entry.
inline constexpr uintptr_t Rva = 0x4B9700;
inline constexpr std::array<unsigned char, 16> EntryBytes{{
    0xdb,0x44,0x24,0x08,0x8b,0x44,0x24,0x14,0x50,0x6a,0x00,0xd9,0x5c,0x24,0x10,0x83}};
using Function = int(__cdecl*)(int,int,int,int,int);

class CallGate {
    uintptr_t verifiedTarget = 0;
    std::atomic<Function> original{nullptr};
public:
    bool PrepareBeforeHook(uintptr_t target) {
        original.store(nullptr, std::memory_order_release);
        verifiedTarget = 0;
        MEMORY_BASIC_INFORMATION region{};
        if (!target || !VirtualQuery(reinterpret_cast<void*>(target), &region, sizeof(region)) ||
            region.State != MEM_COMMIT || (region.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        constexpr DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (!(region.Protect & readable)) return false;
        const uintptr_t start = reinterpret_cast<uintptr_t>(region.BaseAddress);
        if (target < start || target - start > region.RegionSize ||
            EntryBytes.size() > region.RegionSize - (target - start) ||
            memcmp(reinterpret_cast<void*>(target), EntryBytes.data(), EntryBytes.size())) return false;
        verifiedTarget = target;
        return true;
    }
    bool PublishAfterCreate(uintptr_t target, Function trampoline, bool created) {
        if (!created || !trampoline || !verifiedTarget || verifiedTarget != target) return false;
        original.store(trampoline, std::memory_order_release);
        return true;
    }
    bool Ready() const { return original.load(std::memory_order_acquire) != nullptr; }
    // True means the verified original was called; it does not interpret EAX as HRESULT.
    bool Fill(int left, int top, int right, int bottom, int color) const {
        const auto call = original.load(std::memory_order_acquire);
        if (!call) return false;
        call(left, top, right, bottom, color);
        return true;
    }
};
inline CallGate shared;
} // namespace Hooks::NativeRect
