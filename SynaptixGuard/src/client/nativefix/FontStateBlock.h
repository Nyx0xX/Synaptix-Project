#pragma once
#include "diagnostics/EngineReferenceProbe.h"
#include "MinHook.h"
#include <intrin.h>
#include <array>
#include <cstdint>
#include <cstring>

// Staged 4.15 repair. Promotes automatically when enableForD3D11 is true;
// on non-D3D11 backends it stays off unless capture + EngineReference.fontfix are present.
// The native font initializer creates two owned blocks, then overwrites both
// slots with EndStateBlock outputs. Release only the replaced owned reference.
// UI maintainers: preserve this repair and its EndStateBlock installation in
// hooks/D3D.cpp. ER4 observed three successful native Resets and zero remaining
// refs on the replaced blocks; F7 promoted automatic activation for D3D11.
// Evidence: Engine Reference/research/reset_resource_ownership_2026-11-03/runtime_ER4_results.md.
namespace NativeFix::FontStateBlock {
namespace EngineReference = Diagnostics::EngineReference;
inline bool Readable(uintptr_t address, size_t size) {
    MEMORY_BASIC_INFORMATION region{};
    if (!address || !VirtualQuery(reinterpret_cast<void*>(address),&region,sizeof(region)) ||
        region.State!=MEM_COMMIT || (region.Protect&(PAGE_NOACCESS|PAGE_GUARD))) return false;
    constexpr DWORD readable=PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY|
        PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY;
    const uintptr_t start=reinterpret_cast<uintptr_t>(region.BaseAddress);
    return (region.Protect&readable) && address>=start && address-start<=region.RegionSize &&
        size<=region.RegionSize-(address-start);
}
template<class T> inline bool Read(uintptr_t address,T& value) {
    if (!Readable(address,sizeof(T))) return false;
    memcpy(&value,reinterpret_cast<void*>(address),sizeof(T)); return true;
}
template<size_t N> inline bool Matches(uintptr_t address,const std::array<unsigned char,N>& bytes) {
    return Readable(address,N) && !memcmp(reinterpret_cast<void*>(address),bytes.data(),N);
}
inline constexpr std::array<unsigned char,16> CreatorEntry{{
    0x8b,0x44,0x24,0x04,0xd9,0xe8,0x81,0xec,0x30,0x01,0x00,0x00,0x56,0x8b,0xf1,0x8d}};
inline constexpr std::array<unsigned char,44> CreatorCalls{{
    0x00,0x89,0x4e,0x4c,0x7c,0x28,0x8b,0x06,0x8b,0x10,0x8b,0x92,0xec,0x00,0x00,0x00,
    0x8d,0x4e,0x5c,0x51,0x6a,0x01,0x50,0xff,0xd2,0x8b,0x06,0x8b,0x08,0x8b,0x91,0xec,
    0x00,0x00,0x00,0x83,0xc6,0x60,0x56,0x6a,0x01,0x50,0xff,0xd2}};
inline constexpr std::array<unsigned char,16> CaptureEntry{{
    0x56,0x57,0x8b,0xf1,0x33,0xff,0x8b,0x06,0x8b,0x08,0x8b,0x91,0xf0,0x00,0x00,0x00}};
inline constexpr std::array<unsigned char,24> CaptureCall{{
    0x85,0xff,0x8b,0x06,0x8b,0x08,0x8d,0x56,0x5c,0x74,0x03,0x8d,0x56,0x60,0x52,0x50,
    0x8b,0x81,0xf4,0x00,0x00,0x00,0xff,0xd0}};
inline constexpr uintptr_t FontRvas[]{0x251E3A8,0x251F398,0x251EBA0};
inline constexpr uintptr_t ReturnRva = 0x4EF0BB;
using Function = HRESULT(WINAPI*)(IDirect3DDevice9*, IDirect3DStateBlock9**);

class Policy {
    uintptr_t image = 0;
public:
    bool Prepare(uintptr_t base) {
        image = 0;
        if (!base || !Matches(base+0x4EDE30, CreatorEntry) ||
            !Matches(base+0x4EDE83, CreatorCalls) ||
            !Matches(base+0x4EEF90, CaptureEntry) ||
            !Matches(base+0x4EF0A3, CaptureCall)) return false;
        image = base; return true;
    }
    bool Owns(uintptr_t caller, const void* output, unsigned& font, unsigned& slot) const {
        if (!image || caller != image+ReturnRva) return false;
        const uintptr_t address = reinterpret_cast<uintptr_t>(output);
        for (unsigned f=0; f<3; ++f) for (unsigned s=0; s<2; ++s)
            if (address == image+FontRvas[f]+0x5C+s*4) { font=f; slot=s; return true; }
        return false;
    }
    HRESULT Invoke(Function call, IDirect3DDevice9* device, IDirect3DStateBlock9** output,
                   uintptr_t caller, volatile LONG& releases) const {
        const DWORD entryError = GetLastError();
        unsigned font=0, slot=0;
        IDirect3DStateBlock9* old = nullptr;
        const bool owned = Owns(caller, output, font, slot) &&
            Read(reinterpret_cast<uintptr_t>(output), old);
        SetLastError(entryError);
        const HRESULT result = call(device, output); // Original exactly once.
        const DWORD resultError = GetLastError();
        if (owned && SUCCEEDED(result) && old && *output && old != *output) {
            const ULONG references = old->Release(); // Never the new output, never a resource sweep.
            const LONG count = InterlockedIncrement(&releases);
            EngineReference::Guard guard;
            if (guard) EngineReference::WriteLocked(
                "font-stateblock-replace font=%u slot=%u old=%p new=%p old-remaining-references=%lu released-total=%ld",
                font, slot, old, *output, references, count);
        }
        SetLastError(resultError);
        return result;
    }
};

inline Policy policy;
inline Function original = nullptr;
inline volatile LONG releases = 0;

inline bool ExplicitlyEnabled() {
    EngineReference::Guard guard;
    return guard && EngineReference::HasMarkerFile(L"Synaptix\\EngineReference.fontfix");
}

__declspec(noinline) inline HRESULT WINAPI EndStateBlock(IDirect3DDevice9* device, IDirect3DStateBlock9** output) {
    return policy.Invoke(original,device,output,reinterpret_cast<uintptr_t>(_ReturnAddress()),releases);
}

inline void Install(void* target, bool enableForD3D11 = false) {
    if (original || (!enableForD3D11 && !ExplicitlyEnabled())) return;
    const bool verified = policy.Prepare(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    MH_STATUS created = MH_ERROR_NOT_CREATED, enabled = MH_ERROR_NOT_CREATED;
    if (verified) {
        created = MH_CreateHook(target,reinterpret_cast<void*>(&EndStateBlock),reinterpret_cast<void**>(&original));
        if (created == MH_OK) {
            enabled = MH_EnableHook(target);
            if (enabled != MH_OK) { MH_RemoveHook(target); original=nullptr; }
        }
    }
    EngineReference::Guard guard;
    if (guard) EngineReference::WriteLocked("font-stateblock-fix native-verified=%u create=%d enable=%d active=%u",
        verified?1u:0u,static_cast<int>(created),static_cast<int>(enabled),enabled==MH_OK?1u:0u);
}
} // namespace NativeFix::FontStateBlock
