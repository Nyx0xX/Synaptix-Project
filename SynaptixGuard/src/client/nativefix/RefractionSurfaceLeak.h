#pragma once

#include <windows.h>
#include <d3d9.h>
#include <array>
#include <cstdint>
#include <cstring>

// Native 4.15 R3Engine refraction callers acquire COM surface/render-target
// references immediately before IDirect3DDevice9::StretchRect without calling
// Release() on the acquired pointers:
//   - 0x008B6390 (RVA 0x4B6390): leaks dstSurf from rtTex->GetSurfaceLevel(0)
//   - 0x008B6580 (RVA 0x4B6580): leaks dstSurf from rtTex->GetSurfaceLevel(0)
//   - 0x008B6600 (RVA 0x4B6600): leaks srcSurf from GetRenderTarget(0) and dstSurf from GetSurfaceLevel(0)
//   - 0x008B6800 (RVA 0x4B6800): leaks dstSurf from rtTex->GetSurfaceLevel(0)
// Those leaked references pin D3DPOOL_DEFAULT render targets across
// sub_8AC960 / sub_8B6030, causing IDirect3DDevice9::Reset to fail with D3DERR_INVALIDCALL.
namespace NativeFix::RefractionSurfaceLeak {

struct CallSite {
    uintptr_t fnRva;
    uintptr_t callSeqRva;
    uintptr_t retRva;
    bool releaseSrc;
    bool releaseDst;
    std::array<uint8_t, 16> entry16;
};

inline constexpr std::array<uint8_t, 17> StretchRectCallSeq{{
    0x8B, 0x89, 0x88, 0x00, 0x00, 0x00,
    0x6A, 0x02, 0x6A, 0x00, 0x52, 0x6A, 0x00, 0x50, 0x56,
    0xFF, 0xD1
}};

inline constexpr std::array<CallSite, 4> Sites{{
    {0x4B6390, 0x4B63DD, 0x4B63EE, false, true, {{0x83, 0xEC, 0x24, 0x56, 0x57, 0xE8, 0xB6, 0x6B, 0xFF, 0xFF, 0x83, 0x3D, 0xC4, 0xFB, 0x91, 0x02}}},
    {0x4B6580, 0x4B65CD, 0x4B65DE, false, true, {{0x83, 0xEC, 0x08, 0x56, 0x57, 0xE8, 0xC6, 0x69, 0xFF, 0xFF, 0x83, 0x3D, 0xC4, 0xFB, 0x91, 0x02}}},
    {0x4B6600, 0x4B664E, 0x4B665F, true,  true, {{0x83, 0xEC, 0x24, 0x53, 0x56, 0x57, 0xE8, 0x45, 0x69, 0xFF, 0xFF, 0x83, 0x3D, 0xC4, 0xFB, 0x91}}},
    {0x4B6800, 0x4B684E, 0x4B685F, false, true, {{0x83, 0xEC, 0x78, 0x53, 0x56, 0x57, 0xE8, 0x45, 0x67, 0xFF, 0xFF, 0x83, 0x3D, 0xC4, 0xFB, 0x91}}},
}};

inline bool Readable(uintptr_t address, size_t size) {
    MEMORY_BASIC_INFORMATION region{};
    if (!address || !VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) ||
        region.State != MEM_COMMIT || (region.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        return false;
    }
    constexpr DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                               PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    const uintptr_t start = reinterpret_cast<uintptr_t>(region.BaseAddress);
    return (region.Protect & readable) && address >= start && (address - start) <= region.RegionSize &&
           size <= region.RegionSize - (address - start);
}

template <size_t N>
inline bool Matches(uintptr_t address, const std::array<uint8_t, N>& bytes) {
    return Readable(address, N) && std::memcmp(reinterpret_cast<const void*>(address), bytes.data(), N) == 0;
}

inline bool MatchesEntryOrDetour(uintptr_t address, const std::array<uint8_t, 16>& entry16) {
    if (!Readable(address, entry16.size())) return false;
    const auto* ptr = reinterpret_cast<const uint8_t*>(address);
    if (std::memcmp(ptr, entry16.data(), entry16.size()) == 0) {
        return true;
    }
    // Survive a 5-byte E9 JMP detour (e.g., MinHook prologue hook on sub_8B6600 in WarRenderOptimizer)
    // by verifying the trailing 11 prologue bytes [5..15] alongside the StretchRect call sequence.
    if (ptr[0] == 0xE9 && std::memcmp(ptr + 5, entry16.data() + 5, entry16.size() - 5) == 0) {
        return true;
    }
    return false;
}

class Policy {
public:
    bool Prepare(uintptr_t base) {
        image_ = 0;
        siteArmed_.fill(false);
        if (!base) return false;
        size_t armed = 0;
        for (size_t i = 0; i < Sites.size(); ++i) {
            const auto& site = Sites[i];
            if (MatchesEntryOrDetour(base + site.fnRva, site.entry16) &&
                Matches(base + site.callSeqRva, StretchRectCallSeq)) {
                siteArmed_[i] = true;
                ++armed;
            }
        }
        if (armed == 0) {
            return false;
        }
        image_ = base;
        return true;
    }

    bool IsPrepared() const { return image_ != 0; }
    bool IsSiteArmed(size_t index) const { return index < siteArmed_.size() && siteArmed_[index]; }

    bool ReleaseIfLeaked(uintptr_t caller, IDirect3DSurface9* src, IDirect3DSurface9* dst) const {
        if (!image_ || !caller) return false;
        for (size_t i = 0; i < Sites.size(); ++i) {
            if (!siteArmed_[i]) continue;
            const auto& site = Sites[i];
            if (caller == image_ + site.retRva) {
                if (site.releaseDst && dst) dst->Release();
                if (site.releaseSrc && src) src->Release();
                return true;
            }
        }
        return false;
    }

private:
    uintptr_t image_ = 0;
    std::array<bool, Sites.size()> siteArmed_{};
};

namespace Detail {

inline INIT_ONCE& PolicyOnce() {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    return once;
}

inline Policy& ProcessPolicy() {
    static Policy policy;
    return policy;
}

inline BOOL CALLBACK InitProcessPolicy(PINIT_ONCE, PVOID, PVOID*) {
    ProcessPolicy().Prepare(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    return TRUE;
}

} // namespace Detail

inline void ReleaseLeakedStretchRectArgs(const void* returnAddress, IDirect3DSurface9* src, IDirect3DSurface9* dst) {
    InitOnceExecuteOnce(&Detail::PolicyOnce(), Detail::InitProcessPolicy, nullptr, nullptr);
    Detail::ProcessPolicy().ReleaseIfLeaked(reinterpret_cast<uintptr_t>(returnAddress), src, dst);
}

} // namespace NativeFix::RefractionSurfaceLeak
