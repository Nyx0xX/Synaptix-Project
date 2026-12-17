#include "core/Globals.h"
#include "mods/PartySizeExpansion.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "MinHook.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace Mods {
namespace {

// ============================================================================
// RF_Online_415.bin RVAs (native ImageBase = 0x00400000; always resolved via
// GetModuleHandleW(nullptr) + RVA).
// ============================================================================
constexpr uintptr_t kRvaPartyBoardPtr          = 0x007EA790; // dword_BEA790 (CPartyBoard*)
constexpr uintptr_t kRvaNetMgrPtr              = 0x023BB994; // dword_27BB994 (CNetworkMgr*)
constexpr uintptr_t kRvaLocalPlayerPtr         = 0x023BB9A0; // dword_27BB9A0 (CMyCharacter*)
constexpr uintptr_t kRvaSendNetMessage         = 0x00153C40; // sub_553C40

// Byte-patch RVAs
constexpr uintptr_t kRvaPatchCanAddMember      = 0x000A1441; // sub_4A1420: 83 F8 08 72 04
constexpr uintptr_t kRvaPatchGuildCreate       = 0x000CFBF7; // sub_4CFBE0: 83 F8 08 75 22
constexpr uintptr_t kRvaPatchCountZero         = 0x002B8EC0; // sub_6B8E90: 6A 08 68 E6 03 00
constexpr uintptr_t kRvaPatchCountNonZero      = 0x002B8EE0; // sub_6B8E90: 6A 08 8B 45 F8

// CGUIPartyMemberInfo helpers
constexpr uintptr_t kRvaMemberCtor             = 0x002B6040; // sub_6B6040
constexpr uintptr_t kRvaMemberDtor             = 0x002B61A0; // sub_6B61A0
constexpr uintptr_t kRvaMemberInit             = 0x002B62A0; // sub_6B62A0
constexpr uintptr_t kRvaMemberClear            = 0x002B68B0; // sub_6B68B0
constexpr uintptr_t kRvaMemberSetSerial        = 0x002B6910; // sub_6B6910
constexpr uintptr_t kRvaMemberSetName          = 0x002B6940; // sub_6B6940
constexpr uintptr_t kRvaMemberSetLevel         = 0x002B6970; // sub_6B6970
constexpr uintptr_t kRvaMemberSetGauge         = 0x002B6A90; // sub_6B6A90
constexpr uintptr_t kRvaMemberAddBuff          = 0x002B6B20; // sub_6B6B20
constexpr uintptr_t kRvaMemberDelBuff          = 0x002B6CC0; // sub_6B6CC0
constexpr uintptr_t kRvaMemberClearBuff        = 0x002B6E70; // sub_6B6E70
constexpr uintptr_t kRvaMemberEnableKickBtn    = 0x002B6ED0; // sub_6B6ED0
constexpr uintptr_t kRvaMemberEnableLeaderBtn  = 0x002B6F20; // sub_6B6F20
constexpr uintptr_t kRvaMemberGetSerial        = 0x002B7B30; // sub_6B7B30
constexpr uintptr_t kRvaMemberGetNameText      = 0x002B8620; // sub_6B8620

// CGUIPartyWindow & GUI helpers
constexpr uintptr_t kRvaTextGetFont            = 0x001E5AD0; // sub_5E5AD0
constexpr uintptr_t kRvaSetObjSizeFromPair     = 0x001FF130; // sub_5FF130
constexpr uintptr_t kRvaPartySetActionBtnEnable = 0x002B8A90; // sub_6B8A90
constexpr uintptr_t kRvaPartyUpdateCount       = 0x002B8E90; // sub_6B8E90

// All 17 CGUIPartyWindow detour RVAs (slot-array and slot-index methods)
constexpr uintptr_t kRvaPartyWinCtor           = 0x002B70B0; // sub_6B70B0
constexpr uintptr_t kRvaPartyWinDtor           = 0x002B7280; // sub_6B7280
constexpr uintptr_t kRvaPartyWinInit           = 0x002B73A0; // sub_6B73A0
constexpr uintptr_t kRvaPartyWinSetPartyMode   = 0x002B7680; // sub_6B7680
constexpr uintptr_t kRvaPartyWinAddMember      = 0x002B7B50; // sub_6B7B50
constexpr uintptr_t kRvaPartyWinRemoveMember   = 0x002B7EB0; // sub_6B7EB0
constexpr uintptr_t kRvaPartyWinClearAll       = 0x002B8190; // sub_6B8190
constexpr uintptr_t kRvaPartyWinSetLeader      = 0x002B8370; // sub_6B8370
constexpr uintptr_t kRvaPartyWinUnsetLeader    = 0x002B8640; // sub_6B8640
constexpr uintptr_t kRvaPartyWinSetMemberLevel = 0x002B8760; // sub_6B8760
constexpr uintptr_t kRvaPartyWinSetHP          = 0x002B87F0; // sub_6B87F0
constexpr uintptr_t kRvaPartyWinSetFP          = 0x002B8840; // sub_6B8840
constexpr uintptr_t kRvaPartyWinSetSP          = 0x002B8890; // sub_6B8890
constexpr uintptr_t kRvaPartyWinAddBuff        = 0x002B88E0; // sub_6B88E0
constexpr uintptr_t kRvaPartyWinDelBuff        = 0x002B8950; // sub_6B8950
constexpr uintptr_t kRvaPartyWinClearBuff      = 0x002B89C0; // sub_6B89C0
constexpr uintptr_t kRvaPartyWinFindSlot       = 0x002B8FA0; // sub_6B8FA0

// CGUIPartyWindow field byte offsets (verified against RF_Online_415.bin.c)
constexpr size_t kOffWinX                      = 4;
constexpr size_t kOffWinY                      = 8;
constexpr size_t kOffWinW                      = 12;
constexpr size_t kOffWinH                      = 16;
constexpr size_t kOffBgBoard                   = 324;      // this + 81*4
constexpr size_t kOffHeaderY                   = 472;      // this + 118*4
constexpr size_t kOffHeaderH                   = 480;      // this + 120*4
constexpr size_t kOffNativeMemberArray         = 664;      // m_kMemberInfo[7]
constexpr size_t kMemberStride                 = 0x4888;   // 18568 bytes
constexpr size_t kOffMemberHeight              = 16;       // CGUIObject::m_nHeight
constexpr size_t kOffNativeSlotIndex           = 130640;   // m_bySlotIndex[7]
constexpr size_t kOffOtherMemberCount          = 130647;   // m_byOtherMemberCount
constexpr size_t kOffSelectedMarkerObj         = 130916;   // this + 32729*4
constexpr size_t kOffSelectedSerial            = 131004;   // this + 32751*4
constexpr size_t kOffActionBtn                 = 131008;   // this + 32752*4
constexpr size_t kOffActionBtnW                = 131020;   // this + 32755*4
constexpr size_t kOffActionBtnH                = 131024;   // this + 32756*4
constexpr size_t kOffPartyMode                 = 131308;   // m_byPartyMode (0=none,1=member,2=leader)
constexpr size_t kOffPartyBoardWindow          = 24;       // CPartyBoard + 0x18 = CGUIPartyWindow

constexpr int32_t  kLeaderNameColor            = -6701825; // 0xFF99BCFF
constexpr int32_t  kNormalNameColor            = -8541481; // 0xFF7DACD7
constexpr uint32_t kInvalidSerial              = 0xFFFFFFFFu;
constexpr uint8_t  kInvalidSlot                = 0xFFu;
constexpr uint8_t  kMaxHelloAttempts           = 5;
constexpr uint32_t kHelloRetryIntervalMs       = 2000;

// ============================================================================
// Native Function Typedefs
// ============================================================================
using tMemberVoidFn          = void(__thiscall*)(void* slot);
using tMemberInitFn          = unsigned int(__thiscall*)(void* slot);
using tMemberClearFn         = int(__thiscall*)(void* slot);
using tMemberSetSerialFn     = void*(__thiscall*)(void* slot, uint32_t serial);
using tMemberSetNameFn       = int(__thiscall*)(void* slot, const char* name);
using tMemberSetLevelFn      = int(__thiscall*)(void* slot, int level);
using tMemberSetGaugeFn      = int(__thiscall*)(void* slot, uint8_t gaugeIdx, float ratio);
using tMemberAddBuffFn       = int(__thiscall*)(void* slot, uint8_t contType, char a3, int a4, int a5);
using tMemberDelBuffFn       = int(__thiscall*)(void* slot, uint8_t contType, int a3, int a4);
using tMemberClearBuffFn     = int(__thiscall*)(void* slot);
using tMemberEnableBtnFn     = int(__thiscall*)(void* slot, int enable);
using tMemberGetSerialFn     = uint32_t(__thiscall*)(void* slot);
using tMemberGetNameTextFn   = char*(__thiscall*)(void* slot);
using tTextGetFontFn         = char*(__thiscall*)(void* textObj);
using tSetObjSizeFromPairFn  = int(__thiscall*)(void* obj, int* sizePair);
using tPartySetActionBtnFn   = int(__thiscall*)(void* win, int enable);
using tPartyUpdateCountFn    = int(__thiscall*)(void* win, uint8_t count);
using tSendNetMessageFn      = int(__thiscall*)(void* netMgr, int channel, unsigned char* hdr2, char* payload, int size, int unused);

// Original trampoline typedefs for all 17 CGUIPartyWindow detours
using tPartyWinCtor          = void*(__thiscall*)(void* win);
using tPartyWinDtor          = void(__thiscall*)(void* win);
using tPartyWinInit          = unsigned int(__thiscall*)(void* win);
using tPartyWinSetPartyMode  = char*(__thiscall*)(void* win, uint8_t mode);
using tPartyWinAddMember     = int(__thiscall*)(void* win, void* memberInfo);
using tPartyWinRemoveMember  = int(__thiscall*)(void* win, uint32_t serial);
using tPartyWinClearAll      = int(__thiscall*)(void* win);
using tPartyWinSetLeader     = char*(__thiscall*)(void* win, uint32_t serial);
using tPartyWinUnsetLeader   = char*(__thiscall*)(void* win, uint32_t serial);
using tPartyWinSetLevel      = void(__thiscall*)(void* win, uint32_t serial, int level);
using tPartyWinSetGauge      = int(__thiscall*)(void* win, uint32_t serial, float ratio);
using tPartyWinAddBuff       = int(__thiscall*)(void* win, uint32_t serial, uint8_t a3, uint8_t a4, int a5, int a6);
using tPartyWinDelBuff       = int(__thiscall*)(void* win, uint32_t serial, uint8_t a3, uint8_t a4, int a5);
using tPartyWinClearBuff     = int(__thiscall*)(void* win, uint32_t serial);
using tPartyWinFindSlot      = uint8_t(__thiscall*)(void* win, uint32_t serial);

// ============================================================================
// External 11-Slot Sidecar Context (keeps sizeof(CPartyBoard) = 0x20124)
// ============================================================================
struct ExternalPartyWindowCtx {
    static constexpr int MaxSlots = PartySizeExpansionProtocol::ExpandedMaxOtherSlots; // 11

    uintptr_t windowPtr = 0;
    alignas(16) uint8_t slotsRaw[MaxSlots][kMemberStride];
    uint8_t slotIndex[MaxSlots];
    bool constructed = false;
    bool initialized = false;

    ExternalPartyWindowCtx() {
        std::memset(slotsRaw, 0, sizeof(slotsRaw));
        std::memset(slotIndex, kInvalidSlot, sizeof(slotIndex));
    }

    void* Slot(int i) noexcept { return &slotsRaw[i][0]; }
    uintptr_t SlotAddr(int i) const noexcept {
        return reinterpret_cast<uintptr_t>(&slotsRaw[i][0]);
    }
    int SlotHeight(int i) const noexcept {
        return *reinterpret_cast<const int*>(&slotsRaw[i][kOffMemberHeight]);
    }
};

// ============================================================================
// Module State
// ============================================================================
uintptr_t g_moduleBase = 0;
bool      g_initialized = false;
bool      g_hooksActive = false;

// Fail-closed defaults until server confirms via TCP 1601 or [85, 20] S2C_ConfigSync.
// Keep requested policy separate so TCP 1601 arriving before Init() is preserved.
std::atomic<bool>    g_requestedEnabled{false};
std::atomic<uint8_t> g_requestedMaxMembers{PartySizeExpansionProtocol::NativeMaxMembers};
std::atomic<bool>    g_requestedAllowGuild8Plus{false};

std::atomic<uint8_t> g_maxPartyMembers{PartySizeExpansionProtocol::NativeMaxMembers};
std::atomic<bool>    g_allowGuild8Plus{false};
std::atomic<bool>    g_pendingRefresh{false};
std::atomic<bool>    g_serverSynced{false};

std::mutex g_patchMutex;
bool g_patchCanAddVerified       = false;
bool g_patchGuildCreateVerified  = false;
bool g_patchCountZeroVerified    = false;
bool g_patchCountNonZeroVerified = false;

std::mutex g_ctxMutex;
std::vector<std::unique_ptr<ExternalPartyWindowCtx>> g_contexts;

// Resolved native helper pointers
tMemberVoidFn         fnMemberCtor             = nullptr;
tMemberVoidFn         fnMemberDtor             = nullptr;
tMemberInitFn         fnMemberInit             = nullptr;
tMemberClearFn        fnMemberClear            = nullptr;
tMemberSetSerialFn    fnMemberSetSerial        = nullptr;
tMemberSetNameFn      fnMemberSetName          = nullptr;
tMemberSetLevelFn     fnMemberSetLevel         = nullptr;
tMemberSetGaugeFn     fnMemberSetGauge         = nullptr;
tMemberAddBuffFn      fnMemberAddBuff          = nullptr;
tMemberDelBuffFn      fnMemberDelBuff          = nullptr;
tMemberClearBuffFn    fnMemberClearBuff        = nullptr;
tMemberEnableBtnFn    fnMemberEnableKickBtn    = nullptr;
tMemberEnableBtnFn    fnMemberEnableLeaderBtn  = nullptr;
tMemberGetSerialFn    fnMemberGetSerial        = nullptr;
tMemberGetNameTextFn  fnMemberGetNameText      = nullptr;
tTextGetFontFn        fnTextGetFont            = nullptr;
tSetObjSizeFromPairFn fnSetObjSizeFromPair     = nullptr;
tPartySetActionBtnFn  fnPartySetActionBtnEnable = nullptr;
tPartyUpdateCountFn   fnPartyUpdateCount       = nullptr;
tSendNetMessageFn     fnSendNetMessage         = nullptr;

// Original trampolines
tPartyWinCtor         o_6B70B0 = nullptr;
tPartyWinDtor         o_6B7280 = nullptr;
tPartyWinInit         o_6B73A0 = nullptr;
tPartyWinSetPartyMode o_6B7680 = nullptr;
tPartyWinAddMember    o_6B7B50 = nullptr;
tPartyWinRemoveMember o_6B7EB0 = nullptr;
tPartyWinClearAll     o_6B8190 = nullptr;
tPartyWinSetLeader    o_6B8370 = nullptr;
tPartyWinUnsetLeader  o_6B8640 = nullptr;
tPartyWinSetLevel     o_6B8760 = nullptr;
tPartyWinSetGauge     o_6B87F0 = nullptr;
tPartyWinSetGauge     o_6B8840 = nullptr;
tPartyWinSetGauge     o_6B8890 = nullptr;
tPartyWinAddBuff      o_6B88E0 = nullptr;
tPartyWinDelBuff      o_6B8950 = nullptr;
tPartyWinClearBuff    o_6B89C0 = nullptr;
tPartyWinFindSlot     o_6B8FA0 = nullptr;

// ============================================================================
// Vtable Dispatch Helpers (CGUIObject / CGUIContainer)
// ============================================================================
inline void CallSetPos(void* obj, int x, int y) {
    using Fn = void(__thiscall*)(void*, int, int);
    void** vt = *reinterpret_cast<void***>(obj);
    reinterpret_cast<Fn>(vt[1])(obj, x, y); // vtable + 4
}

inline int CallSetPosRet(void* obj, int x, int y) {
    using Fn = int(__thiscall*)(void*, int, int);
    void** vt = *reinterpret_cast<void***>(obj);
    return reinterpret_cast<Fn>(vt[1])(obj, x, y); // vtable + 4
}

inline void CallSetSize(void* obj, int w, int h) {
    using Fn = void(__thiscall*)(void*, int, int);
    void** vt = *reinterpret_cast<void***>(obj);
    reinterpret_cast<Fn>(vt[3])(obj, w, h); // vtable + 12
}

inline void CallAddObject(void* container, void* child) {
    using Fn = void(__thiscall*)(void*, void*);
    void** vt = *reinterpret_cast<void***>(container);
    reinterpret_cast<Fn>(vt[31])(container, child); // vtable + 124
}

inline void CallRemoveObject(void* container, void* child) {
    using Fn = void(__thiscall*)(void*, void*);
    void** vt = *reinterpret_cast<void***>(container);
    reinterpret_cast<Fn>(vt[34])(container, child); // vtable + 136
}

// ============================================================================
// Memory Patching Helpers (with exact expected-bytes verification)
// ============================================================================
bool WriteProtectedBytes(uintptr_t addr, const void* bytes, size_t len) {
    if (!addr || !bytes || len == 0) return false;
    DWORD oldProtect = 0;
    if (!VirtualProtect(reinterpret_cast<LPVOID>(addr), len, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    std::memcpy(reinterpret_cast<void*>(addr), bytes, len);
    DWORD unused = 0;
    VirtualProtect(reinterpret_cast<LPVOID>(addr), len, oldProtect, &unused);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), len);
    return true;
}

bool VerifyExpectedBytes(uintptr_t addr, const uint8_t* expected, size_t len) {
    if (!addr || !expected || len == 0) return false;
    if (!SafeRead::Readable(addr, len)) return false;
    return std::memcmp(reinterpret_cast<const void*>(addr), expected, len) == 0;
}

void VerifyAllPatchSitesLocked(uintptr_t base) {
    static constexpr uint8_t kExpCanAdd[5]       = {0x83, 0xF8, 0x08, 0x72, 0x04};
    static constexpr uint8_t kExpGuildCreate[5]  = {0x83, 0xF8, 0x08, 0x75, 0x22};
    static constexpr uint8_t kExpCountZero[6]    = {0x6A, 0x08, 0x68, 0xE6, 0x03, 0x00};
    static constexpr uint8_t kExpCountNonZero[5] = {0x6A, 0x08, 0x8B, 0x45, 0xF8};

    g_patchCanAddVerified       = VerifyExpectedBytes(base + kRvaPatchCanAddMember, kExpCanAdd, sizeof(kExpCanAdd));
    g_patchGuildCreateVerified  = VerifyExpectedBytes(base + kRvaPatchGuildCreate, kExpGuildCreate, sizeof(kExpGuildCreate));
    g_patchCountZeroVerified    = VerifyExpectedBytes(base + kRvaPatchCountZero, kExpCountZero, sizeof(kExpCountZero));
    g_patchCountNonZeroVerified = VerifyExpectedBytes(base + kRvaPatchCountNonZero, kExpCountNonZero, sizeof(kExpCountNonZero));

    if (!g_patchCanAddVerified || !g_patchGuildCreateVerified ||
        !g_patchCountZeroVerified || !g_patchCountNonZeroVerified) {
        Core::Log("[PartySizeExpansion] Byte-guard verification: CanAdd=%d Guild=%d Cnt0=%d CntN=%d",
                  g_patchCanAddVerified ? 1 : 0,
                  g_patchGuildCreateVerified ? 1 : 0,
                  g_patchCountZeroVerified ? 1 : 0,
                  g_patchCountNonZeroVerified ? 1 : 0);
    }
}

void ApplyBytePatches(uint8_t partyCap, bool allowGuild8Plus) {
    std::lock_guard<std::mutex> lock(g_patchMutex);
    if (!g_moduleBase) return;

    const uint8_t cap = PartySizeExpansionProtocol::ClampPartyCapacity(partyCap);

    // 1. CPartyBoard::CanAddMember (RVA 0x0A1441): 83 F8 <cap> 72 04
    if (g_patchCanAddVerified) {
        WriteProtectedBytes(g_moduleBase + kRvaPatchCanAddMember + 2, &cap, 1);
    }

    // 2. Guild creation check sub_4CFBE0 (RVA 0x0CFBF7): 83 F8 08 <72|75> 22
    //    0x72 = jb (fail only if < 8, so >= 8 members can establish guild)
    //    0x75 = jnz (native == 8 check)
    if (g_patchGuildCreateVerified) {
        const uint8_t jcc = allowGuild8Plus ? 0x72u : 0x75u;
        WriteProtectedBytes(g_moduleBase + kRvaPatchGuildCreate + 3, &jcc, 1);
    }

    // 3. CGUIPartyWindow count label sub_6B8E90 (RVAs 0x2B8EC0 & 0x2B8EE0): 6A <cap>
    if (g_patchCountZeroVerified) {
        WriteProtectedBytes(g_moduleBase + kRvaPatchCountZero + 1, &cap, 1);
    }
    if (g_patchCountNonZeroVerified) {
        WriteProtectedBytes(g_moduleBase + kRvaPatchCountNonZero + 1, &cap, 1);
    }
}

// ============================================================================
// Context Registry Helpers
// ============================================================================
ExternalPartyWindowCtx* FindContextLocked(uintptr_t winPtr) {
    for (auto& up : g_contexts) {
        if (up && up->windowPtr == winPtr) {
            return up.get();
        }
    }
    return nullptr;
}

ExternalPartyWindowCtx* EnsureContext(void* thisPtr, bool ensureInited) {
    if (!thisPtr || !fnMemberCtor || !fnMemberInit) return nullptr;
    const uintptr_t winPtr = reinterpret_cast<uintptr_t>(thisPtr);

    ExternalPartyWindowCtx* ctx = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_ctxMutex);
        ctx = FindContextLocked(winPtr);
        if (!ctx) {
            auto created = std::make_unique<ExternalPartyWindowCtx>();
            created->windowPtr = winPtr;
            ctx = created.get();
            g_contexts.push_back(std::move(created));
        }
    }

    if (!ctx->constructed) {
        for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
            fnMemberCtor(ctx->Slot(i));
        }
        ctx->constructed = true;
    }

    if (ensureInited && !ctx->initialized) {
        for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
            fnMemberInit(ctx->Slot(i));
        }
        ctx->initialized = true;
    }

    return ctx;
}

void DestroyContextFor(void* thisPtr) {
    if (!thisPtr) return;
    const uintptr_t winPtr = reinterpret_cast<uintptr_t>(thisPtr);

    std::unique_ptr<ExternalPartyWindowCtx> removed;
    {
        std::lock_guard<std::mutex> lock(g_ctxMutex);
        for (auto it = g_contexts.begin(); it != g_contexts.end(); ++it) {
            if (*it && (*it)->windowPtr == winPtr) {
                removed = std::move(*it);
                g_contexts.erase(it);
                break;
            }
        }
    }

    if (removed && removed->constructed) {
        for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
            CallRemoveObject(thisPtr, removed->Slot(i));
        }
        if (fnMemberDtor) {
            for (int i = ExternalPartyWindowCtx::MaxSlots - 1; i >= 0; --i) {
                fnMemberDtor(removed->Slot(i));
            }
        }
        removed->constructed = false;
        removed->initialized = false;
    }
}

void MirrorNativeSlotIndices(void* thisPtr, const ExternalPartyWindowCtx* ctx) {
    if (!thisPtr || !ctx) return;
    uint8_t* nativeIdx = reinterpret_cast<uint8_t*>(thisPtr) + kOffNativeSlotIndex;
    for (int i = 0; i < PartySizeExpansionProtocol::NativeMaxOtherSlots; ++i) {
        nativeIdx[i] = ctx->slotIndex[i];
    }
}

uint8_t FindSlotIndex(ExternalPartyWindowCtx* ctx, uint32_t dwSerial) {
    if (!ctx || !fnMemberGetSerial) return kInvalidSlot;
    for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
        const uint32_t serial = fnMemberGetSerial(ctx->Slot(i));
        if (serial != kInvalidSerial && serial == dwSerial) {
            return static_cast<uint8_t>(i);
        }
    }
    return kInvalidSlot;
}

void RefreshLivePartyWindowCount() {
    if (!g_moduleBase || !fnPartyUpdateCount) return;

    uintptr_t winPtr = 0;
    {
        std::lock_guard<std::mutex> lock(g_ctxMutex);
        if (!g_contexts.empty() && g_contexts.back() && g_contexts.back()->initialized) {
            winPtr = g_contexts.back()->windowPtr;
        }
    }

    if (!winPtr) {
        const uintptr_t boardPtrAddr = g_moduleBase + kRvaPartyBoardPtr;
        if (SafeRead::Readable(boardPtrAddr, sizeof(uintptr_t))) {
            const uintptr_t partyBoard = *reinterpret_cast<const uintptr_t*>(boardPtrAddr);
            if (partyBoard && SafeRead::Readable(partyBoard + kOffPartyBoardWindow, kOffPartyMode + 4)) {
                winPtr = partyBoard + kOffPartyBoardWindow;
            }
        }
    }

    if (winPtr && SafeRead::Readable(winPtr, kOffPartyMode + 4)) {
        const uint8_t curCount = *reinterpret_cast<const uint8_t*>(winPtr + kOffOtherMemberCount);
        fnPartyUpdateCount(reinterpret_cast<void*>(winPtr), curCount);
    }
}

// ============================================================================
// ALL 17 CGUIPartyWindow Detours (verified against RF_Online_415.bin.c/.asm)
// ============================================================================

// 1. sub_6B70B0 (ctor)
void* __fastcall hk_6B70B0(void* thisPtr, void* /*edx*/) {
    void* ret = o_6B70B0(thisPtr);
    EnsureContext(thisPtr, false);
    return ret;
}

// 2. sub_6B7280 (dtor)
void __fastcall hk_6B7280(void* thisPtr, void* /*edx*/) {
    DestroyContextFor(thisPtr);
    o_6B7280(thisPtr);
}

// 3. sub_6B73A0 (Init, vtable[37])
unsigned int __fastcall hk_6B73A0(void* thisPtr, void* /*edx*/) {
    const unsigned int ret = o_6B73A0(thisPtr);
    EnsureContext(thisPtr, true);
    return ret;
}

// 4. sub_6B7680 (SetPartyMode)
char* __fastcall hk_6B7680(void* thisPtr, void* /*edx*/, uint8_t mode) {
    char* ret = o_6B7680(thisPtr, mode);
    if (mode == 1 || mode == 2) {
        ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
        if (ctx) {
            const int enable = (mode == 2) ? 1 : 0;
            for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
                void* slot = ctx->Slot(i);
                if (fnMemberGetSerial(slot) != kInvalidSerial) {
                    fnMemberEnableLeaderBtn(slot, enable);
                    fnMemberEnableKickBtn(slot, enable);
                }
            }
        }
    }
    return ret;
}

// 5. sub_6B7B50 (AddMember)
int __fastcall hk_6B7B50(void* thisPtr, void* /*edx*/, void* memberInfo) {
    auto* self = reinterpret_cast<uint8_t*>(thisPtr);
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx || !memberInfo) return 0;

    const uint8_t maxOther = ModPartySizeExpansion::GetMaxOtherMembers();
    if (!self[kOffPartyMode] || self[kOffOtherMemberCount] >= maxOther) {
        return 0;
    }

    int freeSlot = -1;
    for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
        if (fnMemberGetSerial(ctx->Slot(i)) == kInvalidSerial) {
            freeSlot = i;
            break;
        }
    }
    if (freeSlot == -1) return 0;

    int visPos = -1;
    for (int j = 0; j < static_cast<int>(maxOther); ++j) {
        if (ctx->slotIndex[j] == kInvalidSlot) {
            ctx->slotIndex[j] = static_cast<uint8_t>(freeSlot);
            visPos = j;
            break;
        }
    }
    if (visPos == -1) return 0;
    MirrorNativeSlotIndices(thisPtr, ctx);

    void* slot = ctx->Slot(freeSlot);
    const uint32_t serial = *reinterpret_cast<const uint32_t*>(memberInfo);
    const char* name = reinterpret_cast<const char*>(memberInfo) + 4;
    fnMemberSetSerial(slot, serial);
    fnMemberSetName(slot, name);

    if (self[kOffPartyMode] == 2) {
        fnMemberEnableKickBtn(slot, 1);
        fnMemberEnableLeaderBtn(slot, 1);
    } else {
        fnMemberEnableKickBtn(slot, 0);
        fnMemberEnableLeaderBtn(slot, 0);
    }

    const int winX  = *reinterpret_cast<const int*>(self + kOffWinX);
    const int winY  = *reinterpret_cast<const int*>(self + kOffWinY);
    const int winW  = *reinterpret_cast<const int*>(self + kOffWinW);
    const int hdrY  = *reinterpret_cast<const int*>(self + kOffHeaderY);
    const int hdrH  = *reinterpret_cast<const int*>(self + kOffHeaderH);
    const int slotH = ctx->SlotHeight(freeSlot);

    CallSetPos(slot, winX + 7, visPos * (slotH + 3) + hdrH + hdrY);
    CallAddObject(thisPtr, slot);

    fnPartyUpdateCount(thisPtr, static_cast<uint8_t>(self[kOffOtherMemberCount] + 1));

    if (self[kOffOtherMemberCount] >= maxOther) {
        if (self[kOffPartyMode] == 2) {
            fnPartySetActionBtnEnable(thisPtr, 0);
        }
    } else if (self[kOffOtherMemberCount] == 1 && (self[kOffPartyMode] == 2 || self[kOffPartyMode] == 1)) {
        fnPartySetActionBtnEnable(thisPtr, 1);
    }

    const int slot0H = ctx->SlotHeight(0);
    const int btnH   = *reinterpret_cast<const int*>(self + kOffActionBtnH);
    const int newH   = (slot0H + 3) * static_cast<int>(self[kOffOtherMemberCount]) + hdrH + hdrY - winY + btnH + 20;
    CallSetSize(thisPtr, winW, newH);
    fnSetObjSizeFromPair(self + kOffBgBoard, reinterpret_cast<int*>(self + kOffWinW));

    const int curWinW = *reinterpret_cast<const int*>(self + kOffWinW);
    const int curWinH = *reinterpret_cast<const int*>(self + kOffWinH);
    const int btnW    = *reinterpret_cast<const int*>(self + kOffActionBtnW);
    CallSetPos(self + kOffActionBtn,
               *reinterpret_cast<const int*>(self + kOffWinX) + (curWinW - btnW) / 2,
               curWinH + *reinterpret_cast<const int*>(self + kOffWinY) - btnH - 10);
    return 1;
}

// 6. sub_6B7EB0 (RemoveMember)
int __fastcall hk_6B7EB0(void* thisPtr, void* /*edx*/, uint32_t dwSerial) {
    auto* self = reinterpret_cast<uint8_t*>(thisPtr);
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    int result = reinterpret_cast<int>(thisPtr);
    if (!ctx || !self[kOffPartyMode]) return result;

    for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
        const uint8_t slotIdx = ctx->slotIndex[i];
        if (slotIdx < ExternalPartyWindowCtx::MaxSlots &&
            fnMemberGetSerial(ctx->Slot(slotIdx)) == dwSerial) {
            void* slot = ctx->Slot(slotIdx);
            fnMemberClear(slot);
            CallRemoveObject(thisPtr, slot);
            ctx->slotIndex[i] = kInvalidSlot;

            if (dwSerial == *reinterpret_cast<const uint32_t*>(self + kOffSelectedSerial)) {
                CallRemoveObject(thisPtr, self + kOffSelectedMarkerObj);
            }

            const uint8_t curCount  = self[kOffOtherMemberCount];
            const uint8_t nextCount = (curCount > 0) ? static_cast<uint8_t>(curCount - 1) : 0u;
            fnPartyUpdateCount(thisPtr, nextCount);

            if (!self[kOffOtherMemberCount] && self[kOffPartyMode] == 1) {
                fnPartySetActionBtnEnable(thisPtr, 0);
            }

            const int winX = *reinterpret_cast<const int*>(self + kOffWinX);
            const int hdrY = *reinterpret_cast<const int*>(self + kOffHeaderY);
            const int hdrH = *reinterpret_cast<const int*>(self + kOffHeaderH);

            for (int j = i; j < ExternalPartyWindowCtx::MaxSlots - 1 && ctx->slotIndex[j + 1] != kInvalidSlot; ++j) {
                ctx->slotIndex[j] = ctx->slotIndex[j + 1];
                ctx->slotIndex[j + 1] = kInvalidSlot;
                const uint8_t moved = ctx->slotIndex[j];
                if (moved < ExternalPartyWindowCtx::MaxSlots) {
                    CallSetPos(ctx->Slot(moved), winX + 7, j * (ctx->SlotHeight(j) + 3) + hdrH + hdrY);
                }
            }
            MirrorNativeSlotIndices(thisPtr, ctx);

            const int winY   = *reinterpret_cast<const int*>(self + kOffWinY);
            const int winW   = *reinterpret_cast<const int*>(self + kOffWinW);
            const int btnH   = *reinterpret_cast<const int*>(self + kOffActionBtnH);
            const int slot0H = ctx->SlotHeight(0);
            const int newH   = (slot0H + 3) * static_cast<int>(self[kOffOtherMemberCount]) + hdrH + hdrY - winY + btnH + 20;
            CallSetSize(thisPtr, winW, newH);
            fnSetObjSizeFromPair(self + kOffBgBoard, reinterpret_cast<int*>(self + kOffWinW));

            const int curWinW = *reinterpret_cast<const int*>(self + kOffWinW);
            const int curWinH = *reinterpret_cast<const int*>(self + kOffWinH);
            const int btnW    = *reinterpret_cast<const int*>(self + kOffActionBtnW);
            return CallSetPosRet(self + kOffActionBtn,
                                 *reinterpret_cast<const int*>(self + kOffWinX) + (curWinW - btnW) / 2,
                                 curWinH + *reinterpret_cast<const int*>(self + kOffWinY) - btnH - 10);
        }
        result = i + 1;
    }
    return result;
}

// 7. sub_6B8190 (ClearAll)
int __fastcall hk_6B8190(void* thisPtr, void* /*edx*/) {
    auto* self = reinterpret_cast<uint8_t*>(thisPtr);
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (ctx) {
        for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
            void* slot = ctx->Slot(i);
            fnMemberClear(slot);
            CallRemoveObject(thisPtr, slot);
            ctx->slotIndex[i] = kInvalidSlot;
        }
        MirrorNativeSlotIndices(thisPtr, ctx);
    }

    fnPartyUpdateCount(thisPtr, 0);
    fnPartySetActionBtnEnable(thisPtr, 0);

    const int winW = *reinterpret_cast<const int*>(self + kOffWinW);
    const int hdrH = *reinterpret_cast<const int*>(self + kOffHeaderH);
    const int btnH = *reinterpret_cast<const int*>(self + kOffActionBtnH);
    CallSetSize(thisPtr, winW, hdrH + btnH + 20);
    fnSetObjSizeFromPair(self + kOffBgBoard, reinterpret_cast<int*>(self + kOffWinW));

    const int curWinW = *reinterpret_cast<const int*>(self + kOffWinW);
    const int curWinH = *reinterpret_cast<const int*>(self + kOffWinH);
    const int btnW    = *reinterpret_cast<const int*>(self + kOffActionBtnW);
    return CallSetPosRet(self + kOffActionBtn,
                         *reinterpret_cast<const int*>(self + kOffWinX) + (curWinW - btnW) / 2,
                         curWinH + *reinterpret_cast<const int*>(self + kOffWinY) - btnH - 10);
}

// 8. sub_6B8370 (SetLeader)
char* __fastcall hk_6B8370(void* thisPtr, void* /*edx*/, uint32_t dwSerial) {
    auto* self = reinterpret_cast<uint8_t*>(thisPtr);
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    char* result = reinterpret_cast<char*>(thisPtr);
    if (!ctx || ctx->slotIndex[0] >= ExternalPartyWindowCtx::MaxSlots) {
        return result;
    }

    auto setLeaderColor = [&](uint8_t slotIdx) -> char* {
        char* nameText = fnMemberGetNameText(ctx->Slot(slotIdx));
        char* font = fnTextGetFont(nameText);
        *reinterpret_cast<int32_t*>(font + 8) = kLeaderNameColor;
        return font;
    };

    const uint32_t firstSerial = fnMemberGetSerial(ctx->Slot(ctx->slotIndex[0]));
    if (firstSerial == dwSerial) {
        return setLeaderColor(ctx->slotIndex[0]);
    }

    int foundPos = -1;
    for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
        const uint8_t idx = ctx->slotIndex[i];
        if (idx < ExternalPartyWindowCtx::MaxSlots &&
            fnMemberGetSerial(ctx->Slot(idx)) == dwSerial) {
            result = reinterpret_cast<char*>(static_cast<uintptr_t>(i));
            foundPos = i;
            break;
        }
        result = reinterpret_cast<char*>(static_cast<uintptr_t>(i + 1));
    }

    if (foundPos != -1) {
        if (foundPos != 0) {
            uint8_t reordered[ExternalPartyWindowCtx::MaxSlots];
            std::memset(reordered, kInvalidSlot, sizeof(reordered));

            reordered[0] = ctx->slotIndex[foundPos];
            ctx->slotIndex[foundPos] = kInvalidSlot;

            int dst = 1;
            for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots && dst < ExternalPartyWindowCtx::MaxSlots; ++i) {
                if (ctx->slotIndex[i] != kInvalidSlot) {
                    reordered[dst++] = ctx->slotIndex[i];
                }
            }

            if (ctx->slotIndex[0] < ExternalPartyWindowCtx::MaxSlots) {
                char* oldNameText = fnMemberGetNameText(ctx->Slot(ctx->slotIndex[0]));
                char* oldFont = fnTextGetFont(oldNameText);
                *reinterpret_cast<int32_t*>(oldFont + 8) = kNormalNameColor;
            }

            std::memcpy(ctx->slotIndex, reordered, ExternalPartyWindowCtx::MaxSlots);
            MirrorNativeSlotIndices(thisPtr, ctx);

            const int winX = *reinterpret_cast<const int*>(self + kOffWinX);
            const int hdrY = *reinterpret_cast<const int*>(self + kOffHeaderY);
            const int hdrH = *reinterpret_cast<const int*>(self + kOffHeaderH);
            for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
                const uint8_t idx = ctx->slotIndex[i];
                if (idx < ExternalPartyWindowCtx::MaxSlots) {
                    CallSetPos(ctx->Slot(idx), winX + 7, i * (ctx->SlotHeight(i) + 3) + hdrH + hdrY);
                }
            }
        }
        if (ctx->slotIndex[0] < ExternalPartyWindowCtx::MaxSlots) {
            return setLeaderColor(ctx->slotIndex[0]);
        }
    }
    return result;
}

// 9. sub_6B8640 (UnsetLeader)
char* __fastcall hk_6B8640(void* thisPtr, void* /*edx*/, uint32_t dwSerial) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    char* result = reinterpret_cast<char*>(thisPtr);
    if (!ctx || ctx->slotIndex[0] >= ExternalPartyWindowCtx::MaxSlots) {
        return result;
    }

    auto clearLeaderColor = [&](uint8_t slotIdx) -> char* {
        char* nameText = fnMemberGetNameText(ctx->Slot(slotIdx));
        char* font = fnTextGetFont(nameText);
        *reinterpret_cast<int32_t*>(font + 8) = kNormalNameColor;
        return font;
    };

    if (fnMemberGetSerial(ctx->Slot(ctx->slotIndex[0])) == dwSerial) {
        return clearLeaderColor(ctx->slotIndex[0]);
    }

    int foundPos = -1;
    for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
        const uint8_t idx = ctx->slotIndex[i];
        if (idx < ExternalPartyWindowCtx::MaxSlots &&
            fnMemberGetSerial(ctx->Slot(idx)) == dwSerial) {
            result = reinterpret_cast<char*>(static_cast<uintptr_t>(i));
            foundPos = i;
            break;
        }
        result = reinterpret_cast<char*>(static_cast<uintptr_t>(i + 1));
    }

    if (foundPos != -1 && ctx->slotIndex[foundPos] < ExternalPartyWindowCtx::MaxSlots) {
        return clearLeaderColor(ctx->slotIndex[foundPos]);
    }
    return result;
}

// 10. sub_6B8760 (SetMemberLevel)
void __fastcall hk_6B8760(void* thisPtr, void* /*edx*/, uint32_t dwSerial, int level) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return;
    for (int i = 0; i < ExternalPartyWindowCtx::MaxSlots; ++i) {
        void* slot = ctx->Slot(i);
        const uint32_t serial = fnMemberGetSerial(slot);
        if (serial != kInvalidSerial && serial == dwSerial) {
            fnMemberSetLevel(slot, level);
            return;
        }
    }
}

// 11. sub_6B87F0 (SetHP)
int __fastcall hk_6B87F0(void* thisPtr, void* /*edx*/, uint32_t dwSerial, float ratio) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    const uint8_t idx = FindSlotIndex(ctx, dwSerial);
    if (idx < ExternalPartyWindowCtx::MaxSlots) {
        return fnMemberSetGauge(ctx->Slot(idx), 0, ratio);
    }
    return idx;
}

// 12. sub_6B8840 (SetFP)
int __fastcall hk_6B8840(void* thisPtr, void* /*edx*/, uint32_t dwSerial, float ratio) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    const uint8_t idx = FindSlotIndex(ctx, dwSerial);
    if (idx < ExternalPartyWindowCtx::MaxSlots) {
        return fnMemberSetGauge(ctx->Slot(idx), 1, ratio);
    }
    return idx;
}

// 13. sub_6B8890 (SetSP)
int __fastcall hk_6B8890(void* thisPtr, void* /*edx*/, uint32_t dwSerial, float ratio) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    const uint8_t idx = FindSlotIndex(ctx, dwSerial);
    if (idx < ExternalPartyWindowCtx::MaxSlots) {
        return fnMemberSetGauge(ctx->Slot(idx), 2, ratio);
    }
    return idx;
}

// 14. sub_6B88E0 (AddBuff)
int __fastcall hk_6B88E0(void* thisPtr, void* /*edx*/, uint32_t dwSerial, uint8_t a3, uint8_t a4, int a5, int a6) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    const uint8_t idx = FindSlotIndex(ctx, dwSerial);
    if (idx < ExternalPartyWindowCtx::MaxSlots) {
        return fnMemberAddBuff(ctx->Slot(idx), (a4 == 2) ? 1u : 0u, static_cast<char>(a3), a5, a6);
    }
    return idx;
}

// 15. sub_6B8950 (DelBuff)
int __fastcall hk_6B8950(void* thisPtr, void* /*edx*/, uint32_t dwSerial, uint8_t a3, uint8_t a4, int a5) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    const uint8_t idx = FindSlotIndex(ctx, dwSerial);
    if (idx < ExternalPartyWindowCtx::MaxSlots) {
        return fnMemberDelBuff(ctx->Slot(idx), (a4 == 2) ? 1u : 0u, static_cast<int>(a3), a5);
    }
    return idx;
}

// 16. sub_6B89C0 (ClearBuff)
int __fastcall hk_6B89C0(void* thisPtr, void* /*edx*/, uint32_t dwSerial) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    const uint8_t idx = FindSlotIndex(ctx, dwSerial);
    if (idx < ExternalPartyWindowCtx::MaxSlots) {
        return fnMemberClearBuff(ctx->Slot(idx));
    }
    return idx;
}

// 17. sub_6B8FA0 (FindSlotBySerial)
uint8_t __fastcall hk_6B8FA0(void* thisPtr, void* /*edx*/, uint32_t dwSerial) {
    ExternalPartyWindowCtx* ctx = EnsureContext(thisPtr, true);
    if (!ctx) return kInvalidSlot;
    return FindSlotIndex(ctx, dwSerial);
}

bool InstallSingleHook(uintptr_t targetAddr, void* detour, void** original, const char* label) {
    const MH_STATUS stCreate = MH_CreateHook(reinterpret_cast<LPVOID>(targetAddr), detour, original);
    if (stCreate != MH_OK && stCreate != MH_ERROR_ALREADY_CREATED) {
        Core::Log("[PartySizeExpansion] MH_CreateHook failed for %s (0x%08X): %d",
                  label, static_cast<unsigned>(targetAddr), static_cast<int>(stCreate));
        return false;
    }
    const MH_STATUS stEnable = MH_EnableHook(reinterpret_cast<LPVOID>(targetAddr));
    if (stEnable != MH_OK && stEnable != MH_ERROR_ENABLED) {
        Core::Log("[PartySizeExpansion] MH_EnableHook failed for %s (0x%08X): %d",
                  label, static_cast<unsigned>(targetAddr), static_cast<int>(stEnable));
        return false;
    }
    return true;
}

} // namespace

// ============================================================================
// ModPartySizeExpansion Public API
// ============================================================================

ModPartySizeExpansion& ModPartySizeExpansion::Get() {
    static ModPartySizeExpansion instance;
    return instance;
}

void ModPartySizeExpansion::Init() {
    if (g_initialized) return;

    g_moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_moduleBase) {
        Core::Log("[PartySizeExpansion] Failed to resolve main module base.");
        return;
    }

    // Resolve all native helper entry points relative to module base.
    fnMemberCtor              = reinterpret_cast<tMemberVoidFn>(g_moduleBase + kRvaMemberCtor);
    fnMemberDtor              = reinterpret_cast<tMemberVoidFn>(g_moduleBase + kRvaMemberDtor);
    fnMemberInit              = reinterpret_cast<tMemberInitFn>(g_moduleBase + kRvaMemberInit);
    fnMemberClear             = reinterpret_cast<tMemberClearFn>(g_moduleBase + kRvaMemberClear);
    fnMemberSetSerial         = reinterpret_cast<tMemberSetSerialFn>(g_moduleBase + kRvaMemberSetSerial);
    fnMemberSetName           = reinterpret_cast<tMemberSetNameFn>(g_moduleBase + kRvaMemberSetName);
    fnMemberSetLevel          = reinterpret_cast<tMemberSetLevelFn>(g_moduleBase + kRvaMemberSetLevel);
    fnMemberSetGauge          = reinterpret_cast<tMemberSetGaugeFn>(g_moduleBase + kRvaMemberSetGauge);
    fnMemberAddBuff           = reinterpret_cast<tMemberAddBuffFn>(g_moduleBase + kRvaMemberAddBuff);
    fnMemberDelBuff           = reinterpret_cast<tMemberDelBuffFn>(g_moduleBase + kRvaMemberDelBuff);
    fnMemberClearBuff         = reinterpret_cast<tMemberClearBuffFn>(g_moduleBase + kRvaMemberClearBuff);
    fnMemberEnableKickBtn     = reinterpret_cast<tMemberEnableBtnFn>(g_moduleBase + kRvaMemberEnableKickBtn);
    fnMemberEnableLeaderBtn   = reinterpret_cast<tMemberEnableBtnFn>(g_moduleBase + kRvaMemberEnableLeaderBtn);
    fnMemberGetSerial         = reinterpret_cast<tMemberGetSerialFn>(g_moduleBase + kRvaMemberGetSerial);
    fnMemberGetNameText       = reinterpret_cast<tMemberGetNameTextFn>(g_moduleBase + kRvaMemberGetNameText);
    fnTextGetFont             = reinterpret_cast<tTextGetFontFn>(g_moduleBase + kRvaTextGetFont);
    fnSetObjSizeFromPair      = reinterpret_cast<tSetObjSizeFromPairFn>(g_moduleBase + kRvaSetObjSizeFromPair);
    fnPartySetActionBtnEnable = reinterpret_cast<tPartySetActionBtnFn>(g_moduleBase + kRvaPartySetActionBtnEnable);
    fnPartyUpdateCount        = reinterpret_cast<tPartyUpdateCountFn>(g_moduleBase + kRvaPartyUpdateCount);
    fnSendNetMessage          = reinterpret_cast<tSendNetMessageFn>(g_moduleBase + kRvaSendNetMessage);

    // Verify expected bytes at all 3 patch sites (4 instructions) before patching.
    {
        std::lock_guard<std::mutex> lock(g_patchMutex);
        VerifyAllPatchSitesLocked(g_moduleBase);
    }

    // Install all 17 CGUIPartyWindow detours.
    bool ok = true;
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinCtor,           reinterpret_cast<void*>(&hk_6B70B0), reinterpret_cast<void**>(&o_6B70B0), "CGUIPartyWindow::ctor");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinDtor,           reinterpret_cast<void*>(&hk_6B7280), reinterpret_cast<void**>(&o_6B7280), "CGUIPartyWindow::dtor");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinInit,           reinterpret_cast<void*>(&hk_6B73A0), reinterpret_cast<void**>(&o_6B73A0), "CGUIPartyWindow::Init");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinSetPartyMode,   reinterpret_cast<void*>(&hk_6B7680), reinterpret_cast<void**>(&o_6B7680), "CGUIPartyWindow::SetPartyMode");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinAddMember,      reinterpret_cast<void*>(&hk_6B7B50), reinterpret_cast<void**>(&o_6B7B50), "CGUIPartyWindow::AddMember");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinRemoveMember,   reinterpret_cast<void*>(&hk_6B7EB0), reinterpret_cast<void**>(&o_6B7EB0), "CGUIPartyWindow::RemoveMember");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinClearAll,       reinterpret_cast<void*>(&hk_6B8190), reinterpret_cast<void**>(&o_6B8190), "CGUIPartyWindow::ClearAll");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinSetLeader,      reinterpret_cast<void*>(&hk_6B8370), reinterpret_cast<void**>(&o_6B8370), "CGUIPartyWindow::SetLeader");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinUnsetLeader,    reinterpret_cast<void*>(&hk_6B8640), reinterpret_cast<void**>(&o_6B8640), "CGUIPartyWindow::UnsetLeader");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinSetMemberLevel, reinterpret_cast<void*>(&hk_6B8760), reinterpret_cast<void**>(&o_6B8760), "CGUIPartyWindow::SetMemberLevel");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinSetHP,          reinterpret_cast<void*>(&hk_6B87F0), reinterpret_cast<void**>(&o_6B87F0), "CGUIPartyWindow::SetHP");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinSetFP,          reinterpret_cast<void*>(&hk_6B8840), reinterpret_cast<void**>(&o_6B8840), "CGUIPartyWindow::SetFP");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinSetSP,          reinterpret_cast<void*>(&hk_6B8890), reinterpret_cast<void**>(&o_6B8890), "CGUIPartyWindow::SetSP");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinAddBuff,        reinterpret_cast<void*>(&hk_6B88E0), reinterpret_cast<void**>(&o_6B88E0), "CGUIPartyWindow::AddBuff");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinDelBuff,        reinterpret_cast<void*>(&hk_6B8950), reinterpret_cast<void**>(&o_6B8950), "CGUIPartyWindow::DelBuff");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinClearBuff,      reinterpret_cast<void*>(&hk_6B89C0), reinterpret_cast<void**>(&o_6B89C0), "CGUIPartyWindow::ClearBuff");
    ok &= InstallSingleHook(g_moduleBase + kRvaPartyWinFindSlot,       reinterpret_cast<void*>(&hk_6B8FA0), reinterpret_cast<void**>(&o_6B8FA0), "CGUIPartyWindow::FindSlotBySerial");

    g_hooksActive = ok;
    g_initialized = true;

    // Reconcile any TCP 1601 config that may have arrived before Init() completed.
    const bool reqEnabled = g_requestedEnabled.load(std::memory_order_acquire);
    const uint8_t reqMax  = g_requestedMaxMembers.load(std::memory_order_acquire);
    const bool reqGuild   = g_requestedAllowGuild8Plus.load(std::memory_order_acquire);
    const uint8_t effCap  = (reqEnabled && g_hooksActive)
        ? PartySizeExpansionProtocol::ClampPartyCapacity(reqMax)
        : PartySizeExpansionProtocol::NativeMaxMembers;
    const bool effGuild   = reqEnabled && g_hooksActive && reqGuild;

    g_maxPartyMembers.store(effCap, std::memory_order_release);
    g_allowGuild8Plus.store(effGuild, std::memory_order_release);
    ApplyBytePatches(effCap, effGuild);

    Core::Log("[PartySizeExpansion] Initialized (hooks=%d cap=%u guild8+=%d).",
              g_hooksActive ? 1 : 0,
              static_cast<unsigned>(effCap),
              effGuild ? 1 : 0);
}

void ModPartySizeExpansion::SendClientCapHello() {
    if (!g_moduleBase || !fnSendNetMessage) return;

    const uintptr_t netMgrPtrAddr = g_moduleBase + kRvaNetMgrPtr;
    if (!SafeRead::Readable(netMgrPtrAddr, sizeof(void*))) return;
    void* netMgr = *reinterpret_cast<void* const*>(netMgrPtrAddr);
    if (!netMgr || SafeRead::IsBad(netMgr, 8)) return;

    PartySizeExpansionProtocol::ClientCapHello hello{};
    hello.subOpcode           = static_cast<uint8_t>(PartySizeExpansionProtocol::SubOpcode::C2S_ClientCapHello);
    hello.protocolVersion     = PartySizeExpansionProtocol::ClientProtocolVersion;
    hello.maxSupportedMembers = g_hooksActive
        ? PartySizeExpansionProtocol::ExpandedMaxMembers
        : PartySizeExpansionProtocol::NativeMaxMembers;
    hello.flags               = 0;

    unsigned char hdr[2] = {
        PartySizeExpansionProtocol::PacketType0,
        PartySizeExpansionProtocol::PacketType1,
    };

    fnSendNetMessage(netMgr, 0, hdr, reinterpret_cast<char*>(&hello), static_cast<int>(sizeof(hello)), 0);
}

void ModPartySizeExpansion::Update(int gameState) {
    if (!g_initialized) return;

    // Apply deferred config updates and refresh live CGUIPartyWindow count text on the main thread.
    if (g_pendingRefresh.exchange(false, std::memory_order_acq_rel)) {
        ApplyBytePatches(g_maxPartyMembers.load(std::memory_order_acquire),
                         g_allowGuild8Plus.load(std::memory_order_acquire));
        RefreshLivePartyWindowCount();
    }

    if (gameState != 20) {
        if (m_inGame) {
            m_inGame        = false;
            m_helloSent     = false;
            m_helloAttempts = 0;
            m_lastHelloTick = 0;
            g_serverSynced.store(false, std::memory_order_release);
        }
        return;
    }

    if (!m_inGame) {
        m_inGame        = true;
        m_helloSent     = false;
        m_helloAttempts = 0;
        m_lastHelloTick = 0;
    }

    // Wait until local player (CMyCharacter*) is instantiated before advertising capability,
    // then retry up to kMaxHelloAttempts until S2C_ConfigSync confirms receipt.
    if (!g_serverSynced.load(std::memory_order_acquire) && m_helloAttempts < kMaxHelloAttempts) {
        const uintptr_t localPlayerPtrAddr = g_moduleBase + kRvaLocalPlayerPtr;
        uintptr_t localPlayer = 0;
        if (g_moduleBase && SafeRead::Readable(localPlayerPtrAddr, sizeof(uintptr_t))) {
            localPlayer = *reinterpret_cast<const uintptr_t*>(localPlayerPtrAddr);
        }
        if (localPlayer != 0) {
            const uint32_t now = GetTickCount();
            if (!m_helloSent || (now - m_lastHelloTick) >= kHelloRetryIntervalMs) {
                SendClientCapHello();
                m_helloSent     = true;
                m_lastHelloTick = now;
                ++m_helloAttempts;
            }
        }
    }
}

void ModPartySizeExpansion::OnPacket(unsigned short opcode, const char* data, int size) {
    if (!data || size <= 0) return;

    if (opcode == PartySizeExpansionProtocol::ControlOpcodeConfigReply) {
        PartySizeExpansionProtocol::ControlConfigReply reply{};
        if (PartySizeExpansionProtocol::ParseControlConfigReply(
                reinterpret_cast<const uint8_t*>(data), static_cast<uint32_t>(size), reply)) {
            const bool enabled = (reply.enabled != 0);
            const bool allowGuild8Plus =
                enabled && ((reply.flags & PartySizeExpansionProtocol::FlagAllowGuild8Plus) != 0);
            ApplyConfig(reply.maxPartyMembers, enabled, allowGuild8Plus);
        }
        return;
    }

    if (opcode == PartySizeExpansionProtocol::MessageType) {
        PartySizeExpansionProtocol::ConfigSync sync{};
        if (PartySizeExpansionProtocol::ParseConfigSync(
                reinterpret_cast<const uint8_t*>(data), static_cast<uint32_t>(size), sync)) {
            g_serverSynced.store(true, std::memory_order_release);
            const bool enabled = (sync.flags & PartySizeExpansionProtocol::FlagModEnabled) != 0;
            const bool allowGuild8Plus =
                enabled && ((sync.flags & PartySizeExpansionProtocol::FlagAllowGuild8Plus) != 0);
            ApplyConfig(sync.maxPartyMembers, enabled, allowGuild8Plus);
        }
        return;
    }
}

bool ModPartySizeExpansion::HandleIncomingPacket(uint8_t type0, uint8_t type1, const char* data, int size) {
    if (type0 != PartySizeExpansionProtocol::PacketType0 ||
        type1 != PartySizeExpansionProtocol::PacketType1) {
        return false;
    }
    if (data && size > 0) {
        Get().OnPacket(PartySizeExpansionProtocol::MessageType, data, size);
    }
    return true;
}

void ModPartySizeExpansion::ApplyConfig(uint8_t maxMembers, bool enabled, bool allowGuild8Plus) {
    const uint8_t clamped = PartySizeExpansionProtocol::ClampPartyCapacity(maxMembers);
    g_requestedEnabled.store(enabled, std::memory_order_release);
    g_requestedMaxMembers.store(clamped, std::memory_order_release);
    g_requestedAllowGuild8Plus.store(allowGuild8Plus, std::memory_order_release);

    const uint8_t effectiveCap = (enabled && g_hooksActive)
        ? clamped
        : PartySizeExpansionProtocol::NativeMaxMembers;
    const bool effectiveGuild = enabled && g_hooksActive && allowGuild8Plus;

    g_maxPartyMembers.store(effectiveCap, std::memory_order_release);
    g_allowGuild8Plus.store(effectiveGuild, std::memory_order_release);

    if (g_initialized) {
        ApplyBytePatches(effectiveCap, effectiveGuild);
        g_pendingRefresh.store(true, std::memory_order_release);
    }

    Core::Log("[PartySizeExpansion] Config applied: enabled=%d requested=%u effective=%u guild8+=%d",
              enabled ? 1 : 0, static_cast<unsigned>(clamped),
              static_cast<unsigned>(effectiveCap), effectiveGuild ? 1 : 0);
}

uint8_t ModPartySizeExpansion::GetMaxPartyMembers() {
    return g_maxPartyMembers.load(std::memory_order_acquire);
}

uint8_t ModPartySizeExpansion::GetMaxOtherMembers() {
    return PartySizeExpansionProtocol::MaxOtherSlotsFor(GetMaxPartyMembers());
}

uintptr_t ModPartySizeExpansion::GetMemberSlotPtr(uintptr_t partyWindow, int index) {
    if (!partyWindow || index < 0) return 0;

    if (g_hooksActive && index < ExternalPartyWindowCtx::MaxSlots) {
        std::lock_guard<std::mutex> lock(g_ctxMutex);
        if (ExternalPartyWindowCtx* ctx = FindContextLocked(partyWindow)) {
            if (ctx->constructed) {
                return ctx->SlotAddr(index);
            }
        }
    }

    if (index < PartySizeExpansionProtocol::NativeMaxOtherSlots) {
        return partyWindow + kOffNativeMemberArray + kMemberStride * static_cast<uintptr_t>(index);
    }
    return 0;
}

int ModPartySizeExpansion::GetActiveMaxOtherSlots() {
    return g_hooksActive
        ? static_cast<int>(PartySizeExpansionProtocol::ExpandedMaxOtherSlots)
        : static_cast<int>(PartySizeExpansionProtocol::NativeMaxOtherSlots);
}

void ModPartySizeExpansion::Shutdown() {
    // MinHook detours on CGUIPartyWindow cannot be safely torn down mid-session
    // while external slots may be attached to the live window.
}

} // namespace Mods
