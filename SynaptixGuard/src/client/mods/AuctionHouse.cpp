#include "core/Globals.h"
#include "mods/AuctionHouse.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "hooks/D3D.h"
#include "hooks/NpcButtonHook.h"
#include "protocol/AuctionHouseProtocol.h"
#include "imgui.h"
#include "MinHook.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <mutex>

#pragma intrinsic(_ReturnAddress)

namespace Mods {

namespace {

using namespace AuctionHouseProtocol;

// ============================================================================
// VERIFIED NATIVE CLIENT ADDRESSES (RF_Online_415.bin, Base 0x00400000, no ASLR)
// ============================================================================
constexpr uintptr_t kClientBase                = 0x00400000u;
constexpr uintptr_t kAddrGameState             = 0x00FEF950u; // int g_nGameState (20 = InGame)
constexpr uintptr_t kAddrNetMgrPtr             = 0x027BB994u; // CNetworkMgr*
constexpr uintptr_t kAddrAvatarPtr             = 0x027BB9A0u; // CAvatar*
constexpr uintptr_t kAddrGuiMgrPtr             = 0x027B16BCu; // CGUIScreen / focus manager (+12912 = focused CEdit*)
constexpr uintptr_t kAddrBoardMgrObj           = 0x028A0128u; // CBoardManager embedded object (+252 = request-in-flight flag)

constexpr uintptr_t kOffAvatarNpcLinkObj       = 18408u;      // CAvatar + 18408 -> CLinkNpcHelper (this[1] = bUseNpcLink)
constexpr uintptr_t kOffAvatarNpcInfoPtr       = 22988u;      // CAvatar + 22988 (avatar[5747]) -> link NPC info struct (+8 read by sub_4BD6B0)
constexpr uintptr_t kOffGuiFocusedEdit         = 12912u;      // *(DWORD*)(*(DWORD*)0x027B16BC + 12912) != 0 when typing
constexpr uintptr_t kOffBoardMgrInFlight       = 252u;        // *(DWORD*)(0x028A0128 + 252) != 0 when AH request in flight
constexpr uintptr_t kOffBoardWindowPtr         = 8u;          // CBaseBoard::m_pWindow (points to embedded CGUIWindow at board+12)
constexpr uintptr_t kOffGuiObjX                = 4u;
constexpr uintptr_t kOffGuiObjY                = 8u;
constexpr uintptr_t kOffGuiObjW                = 12u;
constexpr uintptr_t kOffGuiObjH                = 16u;

constexpr uintptr_t kFnSendNetMessage          = 0x00553C40u; // int __thiscall(CNetworkMgr*, int ch, u8* hdr2, char* body, int len, int unused)
constexpr uintptr_t kFnGetBoard                = 0x004F8FA0u; // void* __thiscall(CBoardManager*, uint32_t idx)
constexpr uintptr_t kFnIsBoardVisible          = 0x004F4DE0u; // int __thiscall(CBaseBoard*)
constexpr uintptr_t kFnSetUseNpcLink           = 0x00461380u; // void* __thiscall(void* linkHelper, int val)
constexpr uintptr_t kFnShowVendingItemBoard    = 0x004BB2A0u; // void* __thiscall(CVendingItemBoard*, int show, int arg3)
constexpr uintptr_t kFnShowVendingMachineBoard = 0x004BD6B0u; // void* __thiscall(CVendingMachineBoard*, int show)

constexpr uintptr_t kFnGetCurrencyLabel        = 0x00748C90u; // const char* __cdecl()
constexpr uintptr_t kFnGetDalant               = 0x004349F0u; // uint32_t __thiscall(CAvatar*)
constexpr uintptr_t kFnGetGold                 = 0x00462930u; // uint32_t __thiscall(CAvatar*)
constexpr uintptr_t kFnSetDalant               = 0x0041A6B0u; // int __thiscall(CAvatar*, int val)
constexpr uintptr_t kFnSetGold                 = 0x0041A670u; // int __thiscall(CAvatar*, int val)
constexpr uintptr_t kFnFormatCartTotal         = 0x0067DCF0u; // int __thiscall(CGUIVendingMachineWindow*, int64_t val)
constexpr uintptr_t kFnSetTextWidget           = 0x006180F0u; // int __thiscall(void* widget, const char* text)
constexpr uintptr_t kFnVendingItemHide         = 0x00679B40u; // int __thiscall(CGUIVendingItemWindow*)
constexpr uintptr_t kFnVendingMachineEvent     = 0x0067C590u; // LPARAM __thiscall(CGUIVendingMachineWindow*, int ev)
constexpr uintptr_t kFnPrintChatMsg            = 0x006C8DD0u; // void __cdecl(int tab, const char* text, int color, ...)

constexpr uint32_t  kBoardIdxInventory         = 0x00u;
constexpr uint32_t  kBoardIdxShop              = 0x09u;
constexpr uint32_t  kBoardIdxPlayerTrade       = 0x0Au;
constexpr uint32_t  kBoardIdxExchange          = 0x10u;
constexpr uint32_t  kBoardIdxVendingItem       = 0x1Bu;
constexpr uint32_t  kBoardIdxVendingMachine    = 0x1Cu;

// ============================================================================
// RUNTIME STATE
// ============================================================================
std::mutex g_StateMutex;
ConfigPayload g_Config = []() {
    ConfigPayload c{};
    c.enabled        = 0; // Fail-closed until server sync enables
    c.crossRace      = 1;
    c.currencyMode   = static_cast<uint8_t>(CurrencyMode::Gold);
    c.zeroTax        = 1;
    c.allowPortable  = 1;
    c.taxRatePercent = 0;
    c.npcButtonId    = static_cast<uint16_t>(DefaultNpcButtonId);
    c.maxPrice       = MaxAuctionPriceCap;
    Logic::CopySafeLabel(c.currencyLabel, "Gold");
    return c;
}();

std::atomic<uint64_t> g_CachedCashBalance{0};
std::atomic<bool>     g_HooksInstalled{false};
std::atomic<bool>     g_PortableLinkOwned{false};
std::atomic<bool>     g_NpcButtonRegistered{false};
std::atomic<uint32_t> g_RegisteredNpcButtonId{DefaultNpcButtonId};
std::atomic<bool>     g_SwallowNextHChar{false};
std::atomic<bool>     g_SwallowNextHKeyUp{false};
std::atomic<int>      g_LastGameState{0};

// Native function pointers
using tGetCurrencyLabel    = const char*(__cdecl*)();
using tGetMoney            = uint32_t(__thiscall*)(void*);
using tSetMoney            = int(__thiscall*)(void*, int);
using tFormatCartTotal     = int(__thiscall*)(char*, int64_t);
using tSetTextWidget       = int(__thiscall*)(void*, const char*);
using tVendingItemHide     = int(__thiscall*)(void*);
using tVendingMachineEvent = LPARAM(__thiscall*)(char*, int);
using tGetBoard            = void*(__thiscall*)(void*, uint32_t);
using tIsBoardVisible      = int(__thiscall*)(void*);
using tSetUseNpcLink       = void*(__thiscall*)(void*, int);
using tShowVendingMachine  = void*(__thiscall*)(void*, int);
using tShowVendingItem     = void*(__thiscall*)(void*, int, int);
using tSetWindowPos        = void*(__thiscall*)(void*, int, int);
using tSendNetMessage      = int(__thiscall*)(void*, int, unsigned char*, char*, int, int);
using tPrintChatMsg        = void(__cdecl*)(int, const char*, int, int, int, int, int, int, int);

tGetCurrencyLabel    Orig_GetCurrencyLabel       = nullptr;
tGetMoney            Orig_GetDalant              = nullptr;
tSetMoney            Orig_SetDalant              = nullptr;
tFormatCartTotal     Orig_FormatCartTotal        = nullptr;
tVendingItemHide     Orig_VendingItemHide        = nullptr;
tVendingMachineEvent Orig_VendingMachineEvent    = nullptr;
tShowVendingMachine  Orig_ShowVendingMachineBoard = nullptr;
tShowVendingItem     Orig_ShowVendingItemBoard    = nullptr;

// Sanitized, NUL-terminated label buffer returned to native UI callers on the main thread
char g_ActiveLabelBuf[CurrencyLabelBufSize] = "Gold";

void SyncActiveLabelLocked() {
    AuctionHouseLogic::SanitizeCurrencyLabel(
        g_Config.currencyLabel,
        static_cast<CurrencyMode>(g_Config.currencyMode),
        g_ActiveLabelBuf,
        sizeof(g_ActiveLabelBuf));
}

ConfigPayload SnapshotConfig() {
    std::lock_guard<std::mutex> lk(g_StateMutex);
    return g_Config;
}

bool IsModActive(ConfigPayload& outCfg) {
    if (!ModAuctionHouse::Get().IsEnabled()) return false;
    outCfg = SnapshotConfig();
    return outCfg.enabled != 0;
}

const char* ResolveLabelForCfg(const ConfigPayload& cfg) {
    std::lock_guard<std::mutex> lk(g_StateMutex);
    AuctionHouseLogic::SanitizeCurrencyLabel(
        cfg.currencyLabel,
        static_cast<CurrencyMode>(cfg.currencyMode),
        g_ActiveLabelBuf,
        sizeof(g_ActiveLabelBuf));
    return g_ActiveLabelBuf;
}

// ============================================================================
// SEH-ISOLATED ENGINE HELPERS (no C++ objects with unwind inside __try)
// ============================================================================
int ReadNativeGameStateSafe() {
    __try {
        const auto* pState = reinterpret_cast<const int*>(kAddrGameState);
        if (SafeRead::IsBad(pState, sizeof(int))) return 0;
        return *pState;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void* ReadAvatarSafe() {
    __try {
        void* const* pp = reinterpret_cast<void* const*>(kAddrAvatarPtr);
        if (SafeRead::IsBad(pp, sizeof(void*))) return nullptr;
        void* p = *pp;
        if (!p || SafeRead::IsBad(p, 0x5870)) return nullptr;
        return p;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool IsChatOrEditFocusedSafe() {
    __try {
        void* const* ppGui = reinterpret_cast<void* const*>(kAddrGuiMgrPtr);
        if (SafeRead::IsBad(ppGui, sizeof(void*))) return false;
        const auto* pGui = reinterpret_cast<const uint8_t*>(*ppGui);
        if (!pGui || SafeRead::IsBad(pGui + kOffGuiFocusedEdit, sizeof(uint32_t))) return false;
        return *reinterpret_cast<const uint32_t*>(pGui + kOffGuiFocusedEdit) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsAuctionRequestInFlightSafe() {
    __try {
        const auto* pFlag = reinterpret_cast<const uint32_t*>(kAddrBoardMgrObj + kOffBoardMgrInFlight);
        if (SafeRead::IsBad(pFlag, sizeof(uint32_t))) return false;
        return *pFlag != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* GetBoardSafe(uint32_t idx) {
    __try {
        void* pMgr = reinterpret_cast<void*>(kAddrBoardMgrObj);
        if (SafeRead::IsBad(pMgr, 64)) return nullptr;
        void* board = reinterpret_cast<tGetBoard>(kFnGetBoard)(pMgr, idx);
        if (!board || SafeRead::IsBad(board, 16)) return nullptr;
        return board;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool IsBoardVisibleSafe(uint32_t idx) {
    __try {
        void* board = GetBoardSafe(idx);
        if (!board) return false;
        return reinterpret_cast<tIsBoardVisible>(kFnIsBoardVisible)(board) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* GetBoardWindowSafe(void* board) {
    __try {
        if (!board || SafeRead::IsBad(board, 16)) return nullptr;
        void* win = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(board) + kOffBoardWindowPtr);
        if (!win || SafeRead::IsBad(win, 24)) return nullptr;
        return win;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ReadBoardRectSafe(uint32_t idx, AuctionHouseLogic::BoardRect& outRect) {
    __try {
        void* board = GetBoardSafe(idx);
        void* win = GetBoardWindowSafe(board);
        if (!win) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(win);
        const int x = *reinterpret_cast<const int*>(base + kOffGuiObjX);
        const int y = *reinterpret_cast<const int*>(base + kOffGuiObjY);
        const int w = *reinterpret_cast<const int*>(base + kOffGuiObjW);
        const int h = *reinterpret_cast<const int*>(base + kOffGuiObjH);
        if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;
        outRect = {x, y, w, h};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SetWindowPosSafe(void* win, int x, int y) {
    __try {
        if (!win || SafeRead::IsBad(win, 24)) return false;
        void* const* vtable = *reinterpret_cast<void* const* const*>(win);
        if (!vtable || SafeRead::IsBad(vtable, 8)) return false;
        auto fnSetPos = reinterpret_cast<tSetWindowPos>(vtable[1]); // CGUIWindow::SetPos (+4)
        if (!fnSetPos) return false;
        fnSetPos(win, x, y);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void GetSafeViewportSize(int& outW, int& outH) {
    outW = Hooks::D3D::GetViewportWidth();
    outH = Hooks::D3D::GetViewportHeight();
    if ((outW <= 0 || outH <= 0) && g_hGameWindow) {
        RECT rc{};
        if (GetClientRect(g_hGameWindow, &rc)) {
            outW = rc.right - rc.left;
            outH = rc.bottom - rc.top;
        }
    }
    if (outW <= 0) outW = 1280;
    if (outH <= 0) outH = 720;
}

void ClampBoardWindowPositionSafe(uint32_t boardIdx, uint32_t primaryAvoidIdx, uint32_t secondaryAvoidIdx) {
    void* board = GetBoardSafe(boardIdx);
    void* win   = GetBoardWindowSafe(board);
    if (!win) return;

    AuctionHouseLogic::BoardRect cur{};
    if (!ReadBoardRectSafe(boardIdx, cur)) return;

    AuctionHouseLogic::BoardRect avoid{};
    const AuctionHouseLogic::BoardRect* avoidPtr = nullptr;
    if (primaryAvoidIdx != boardIdx && IsBoardVisibleSafe(primaryAvoidIdx) &&
        ReadBoardRectSafe(primaryAvoidIdx, avoid)) {
        avoidPtr = &avoid;
    } else if (secondaryAvoidIdx != boardIdx && IsBoardVisibleSafe(secondaryAvoidIdx) &&
               ReadBoardRectSafe(secondaryAvoidIdx, avoid)) {
        avoidPtr = &avoid;
    }

    int vpW = 0, vpH = 0;
    GetSafeViewportSize(vpW, vpH);

    const AuctionHouseLogic::BoardPos clamped =
        AuctionHouseLogic::ClampPortableBoardPosition(cur, vpW, vpH, avoidPtr);
    if (clamped.x != cur.x || clamped.y != cur.y) {
        SetWindowPosSafe(win, clamped.x, clamped.y);
    }
}

bool SetAvatarNpcLinkSafe(int val) {
    __try {
        void* avatar = ReadAvatarSafe();
        if (!avatar) return false;
        void* helper = reinterpret_cast<uint8_t*>(avatar) + kOffAvatarNpcLinkObj;
        if (SafeRead::IsBadWrite(helper, 16)) return false;
        reinterpret_cast<tSetUseNpcLink>(kFnSetUseNpcLink)(helper, val);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ReconcilePortableLinkState(int gameState) {
    if (!g_PortableLinkOwned.load(std::memory_order_acquire)) return;

    const bool machineVis = IsBoardVisibleSafe(kBoardIdxVendingMachine);
    const bool itemVis    = IsBoardVisibleSafe(kBoardIdxVendingItem);
    const auto action = AuctionHouseLogic::EvaluatePortableLinkState(
        true, gameState, machineVis, itemVis);

    if (action == AuctionHouseLogic::PortableLinkAction::Release) {
        if (g_PortableLinkOwned.exchange(false, std::memory_order_acq_rel)) {
            // Avoid clobbering an active native NPC Shop/Trade/Exchange session if one preempted AH
            const bool otherNpcSessionActive =
                (gameState == 20) &&
                (IsBoardVisibleSafe(kBoardIdxShop) ||
                 IsBoardVisibleSafe(kBoardIdxPlayerTrade) ||
                 IsBoardVisibleSafe(kBoardIdxExchange));
            if (!otherNpcSessionActive) {
                SetAvatarNpcLinkSafe(0);
            }
        }
    } else if (action == AuctionHouseLogic::PortableLinkAction::KeepAsserted) {
        // Native sub_679B40 / sub_67C590 unconditionally write bUseNpcLink=0 when hiding
        // one vending board; re-assert while the sibling portable board remains visible.
        SetAvatarNpcLinkSafe(1);
    }
}

bool OpenVendingMachineBoardSafe() {
    __try {
        void* avatar = ReadAvatarSafe();
        if (!avatar) return false;
        void* const* ppNpcInfo = reinterpret_cast<void* const*>(
            reinterpret_cast<const uint8_t*>(avatar) + kOffAvatarNpcInfoPtr);
        if (SafeRead::IsBad(ppNpcInfo, sizeof(void*))) return false;
        void* pNpcInfo = *ppNpcInfo;
        if (!pNpcInfo || SafeRead::IsBad(pNpcInfo, 16)) return false;

        void* board = GetBoardSafe(kBoardIdxVendingMachine);
        if (!board) return false;
        if (Orig_ShowVendingMachineBoard) {
            Orig_ShowVendingMachineBoard(board, 1);
        } else {
            reinterpret_cast<tShowVendingMachine>(kFnShowVendingMachineBoard)(board, 1);
        }
        return IsBoardVisibleSafe(kBoardIdxVendingMachine);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void PrintChatNoticeSafe(const char* text, int argbColor) {
    if (!text) return;
    __try {
        reinterpret_cast<tPrintChatMsg>(kFnPrintChatMsg)(0, text, argbColor, 0, 4, -1, 1, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SendRawNativePacketSafe(uint8_t type0, uint8_t type1, const void* payload, int size) {
    __try {
        void* const* ppNet = reinterpret_cast<void* const*>(kAddrNetMgrPtr);
        if (SafeRead::IsBad(ppNet, sizeof(void*))) return;
        void* pNet = *ppNet;
        if (!pNet || SafeRead::IsBad(pNet, 8)) return;
        unsigned char hdr[2] = { type0, type1 };
        reinterpret_cast<tSendNetMessage>(kFnSendNetMessage)(
            pNet, 0, hdr, const_cast<char*>(reinterpret_cast<const char*>(payload)), size, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// ============================================================================
// NATIVE HOOK DETOURS (scoped strictly to Auction House call sites)
// ============================================================================
const char* __cdecl Detour_GetCurrencyLabel() {
    const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
    ConfigPayload cfg{};
    if (IsModActive(cfg) &&
        cfg.currencyMode != static_cast<uint8_t>(CurrencyMode::Racial) &&
        Logic::IsAuctionCurrencyLabelCaller(retAddr, kClientBase)) {
        const char* label = ResolveLabelForCfg(cfg);
        if (label && label[0] != '\0') {
            return label;
        }
    }
    return Orig_GetCurrencyLabel();
}

int __fastcall Detour_FormatCartTotal(char* pThis, void* /*edx*/, int64_t value) {
    ConfigPayload cfg{};
    if (IsModActive(cfg) && cfg.currencyMode != static_cast<uint8_t>(CurrencyMode::Racial)) {
        if (value <= 0) {
            return reinterpret_cast<tSetTextWidget>(kFnSetTextWidget)(pThis + 113812, nullptr);
        }
        const char* label = ResolveLabelForCfg(cfg);
        char buf[64]{};
        AuctionHouseLogic::FormatCurrencyTotal(
            static_cast<uint64_t>(value),
            label,
            buf,
            sizeof(buf),
            static_cast<CurrencyMode>(cfg.currencyMode));
        return reinterpret_cast<tSetTextWidget>(kFnSetTextWidget)(pThis + 113812, buf);
    }
    return Orig_FormatCartTotal(pThis, value);
}

uint32_t __fastcall Detour_GetDalant(void* pAvatar, void* /*edx*/) {
    const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
    ConfigPayload cfg{};
    if (IsModActive(cfg) &&
        cfg.currencyMode != static_cast<uint8_t>(CurrencyMode::Racial) &&
        Logic::IsAuctionCartCheckCaller(retAddr, kClientBase)) {
        if (cfg.currencyMode == static_cast<uint8_t>(CurrencyMode::Gold)) {
            return reinterpret_cast<tGetMoney>(kFnGetGold)(pAvatar);
        }
        if (cfg.currencyMode == static_cast<uint8_t>(CurrencyMode::Cash)) {
            uint64_t bal = g_CachedCashBalance.load(std::memory_order_acquire);
            return (bal > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(bal);
        }
    }
    return Orig_GetDalant(pAvatar);
}

int __fastcall Detour_SetDalant(void* pAvatar, void* /*edx*/, int value) {
    const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
    ConfigPayload cfg{};
    if (IsModActive(cfg) &&
        cfg.currencyMode != static_cast<uint8_t>(CurrencyMode::Racial) &&
        Logic::IsAuctionMoneySyncCaller(retAddr, kClientBase)) {
        if (cfg.currencyMode == static_cast<uint8_t>(CurrencyMode::Gold)) {
            // Redirect AH balance sync packet to SetGold so Dalant is never corrupted
            return reinterpret_cast<tSetMoney>(kFnSetGold)(pAvatar, value);
        }
        if (cfg.currencyMode == static_cast<uint8_t>(CurrencyMode::Cash)) {
            // Preserve Dalant; Cash balance arrives via [85, 19] S2C_ConfigAndBalance
            return reinterpret_cast<int>(pAvatar);
        }
    }
    return Orig_SetDalant(pAvatar, value);
}

void* __fastcall Detour_ShowVendingMachineBoard(void* pThis, void* /*edx*/, int show) {
    void* res = Orig_ShowVendingMachineBoard(pThis, show);
    if (show != 0 && IsBoardVisibleSafe(kBoardIdxVendingMachine)) {
        ClampBoardWindowPositionSafe(kBoardIdxVendingMachine, kBoardIdxInventory, kBoardIdxVendingItem);
    }
    return res;
}

void* __fastcall Detour_ShowVendingItemBoard(void* pThis, void* /*edx*/, int show, int arg3) {
    void* res = Orig_ShowVendingItemBoard(pThis, show, arg3);
    if (show != 0 && IsBoardVisibleSafe(kBoardIdxVendingItem)) {
        ClampBoardWindowPositionSafe(kBoardIdxVendingItem, kBoardIdxVendingMachine, kBoardIdxInventory);
    }
    return res;
}

int __fastcall Detour_VendingItemHide(void* pThis, void* /*edx*/) {
    int res = Orig_VendingItemHide(pThis);
    // Bug 3.10 fix: Do NOT prematurely release portable link if VendingMachine (0x1C) is still open!
    ReconcilePortableLinkState(ReadNativeGameStateSafe());
    return res;
}

LPARAM __fastcall Detour_VendingMachineEvent(char* pThis, void* /*edx*/, int ev) {
    LPARAM res = Orig_VendingMachineEvent(pThis, ev);
    ReconcilePortableLinkState(ReadNativeGameStateSafe());
    return res;
}

template <typename Fn>
bool CreateAndEnableHook(uintptr_t addr, void* detour, Fn* origOut, const char* name) {
    LPVOID target = reinterpret_cast<LPVOID>(addr);
    MH_STATUS st = MH_CreateHook(target, detour, reinterpret_cast<LPVOID*>(origOut));
    if (st != MH_OK && st != MH_ERROR_ALREADY_CREATED) {
        Core::Log("[AuctionHouse] MH_CreateHook failed for %s @ 0x%08X (status=%d)",
                  name, static_cast<unsigned>(addr), static_cast<int>(st));
        return false;
    }
    st = MH_EnableHook(target);
    if (st != MH_OK && st != MH_ERROR_ENABLED) {
        Core::Log("[AuctionHouse] MH_EnableHook failed for %s @ 0x%08X (status=%d)",
                  name, static_cast<unsigned>(addr), static_cast<int>(st));
        return false;
    }
    return true;
}

} // namespace

// ============================================================================
// ModAuctionHouse IMPLEMENTATION
// ============================================================================
ModAuctionHouse& ModAuctionHouse::Get() {
    static ModAuctionHouse instance;
    return instance;
}

void ModAuctionHouse::Init() {
    {
        std::lock_guard<std::mutex> lk(g_StateMutex);
        SyncActiveLabelLocked();
    }

    if (!g_HooksInstalled.exchange(true, std::memory_order_acq_rel)) {
        CreateAndEnableHook(kFnGetCurrencyLabel,        reinterpret_cast<void*>(&Detour_GetCurrencyLabel),        &Orig_GetCurrencyLabel,        "GetCurrencyLabel");
        CreateAndEnableHook(kFnFormatCartTotal,         reinterpret_cast<void*>(&Detour_FormatCartTotal),         &Orig_FormatCartTotal,         "FormatCartTotal");
        CreateAndEnableHook(kFnGetDalant,               reinterpret_cast<void*>(&Detour_GetDalant),               &Orig_GetDalant,               "GetDalant");
        CreateAndEnableHook(kFnSetDalant,               reinterpret_cast<void*>(&Detour_SetDalant),               &Orig_SetDalant,               "SetDalant");
        CreateAndEnableHook(kFnShowVendingMachineBoard, reinterpret_cast<void*>(&Detour_ShowVendingMachineBoard), &Orig_ShowVendingMachineBoard, "ShowVendingMachineBoard");
        CreateAndEnableHook(kFnShowVendingItemBoard,    reinterpret_cast<void*>(&Detour_ShowVendingItemBoard),    &Orig_ShowVendingItemBoard,    "ShowVendingItemBoard");
        CreateAndEnableHook(kFnVendingItemHide,         reinterpret_cast<void*>(&Detour_VendingItemHide),         &Orig_VendingItemHide,         "VendingItemHide");
        CreateAndEnableHook(kFnVendingMachineEvent,     reinterpret_cast<void*>(&Detour_VendingMachineEvent),     &Orig_VendingMachineEvent,     "VendingMachineEvent");
    }

    if (IsEnabled()) {
        RegisterNpcButtonIfNeeded();
    }
}

void ModAuctionHouse::Shutdown() {
    UnregisterNpcButton();
    ResetPortableLinkIfOwned();
}

void ModAuctionHouse::SetEnabled(bool enabled) {
    IClientMod::SetEnabled(enabled);
    if (enabled) {
        RegisterNpcButtonIfNeeded();
    } else {
        UnregisterNpcButton();
        ResetPortableLinkIfOwned();
    }
}

void ModAuctionHouse::RegisterNpcButtonIfNeeded() {
    const ConfigPayload cfg = SnapshotConfig();
    const uint32_t btnId = (cfg.npcButtonId >= Hooks::NpcButtonHook::CustomMinButtonId &&
                            cfg.npcButtonId <= Hooks::NpcButtonHook::CustomMaxButtonId)
        ? static_cast<uint32_t>(cfg.npcButtonId)
        : Hooks::NpcButtonHook::ButtonIdAuctionHouse;

    if (g_NpcButtonRegistered.load(std::memory_order_acquire) &&
        g_RegisteredNpcButtonId.load(std::memory_order_acquire) == btnId) {
        return;
    }

    UnregisterNpcButton();
    if (Hooks::NpcButtonHook::RegisterHandler(btnId, [this](const Hooks::NpcButtonHook::NpcButtonContext&) -> bool {
            return this->OpenPortableAuctionHouse();
        })) {
        g_RegisteredNpcButtonId.store(btnId, std::memory_order_release);
        g_NpcButtonRegistered.store(true, std::memory_order_release);
    }
}

void ModAuctionHouse::UnregisterNpcButton() {
    if (g_NpcButtonRegistered.exchange(false, std::memory_order_acq_rel)) {
        Hooks::NpcButtonHook::UnregisterHandler(g_RegisteredNpcButtonId.load(std::memory_order_acquire));
    }
}

void ModAuctionHouse::ResetPortableLinkIfOwned() {
    if (g_PortableLinkOwned.exchange(false, std::memory_order_acq_rel)) {
        SetAvatarNpcLinkSafe(0);
    }
}

void ModAuctionHouse::RequestServerBalanceSync(uint8_t reason) {
    C2SRequestSyncPacket req{};
    req.subOp  = static_cast<uint8_t>(SubOp::C2S_RequestSync);
    req.reason = reason;
    SendRawNativePacketSafe(PacketType0, PacketType1, &req, static_cast<int>(sizeof(req)));
}

bool ModAuctionHouse::OpenPortableAuctionHouse() {
    ConfigPayload cfg{};
    if (!IsModActive(cfg) || cfg.allowPortable == 0) {
        return false;
    }

    // Strict safety gates
    if (ReadNativeGameStateSafe() != 20) return false;
    if (IsAuctionRequestInFlightSafe()) return false;
    if (IsBoardVisibleSafe(kBoardIdxShop) ||
        IsBoardVisibleSafe(kBoardIdxPlayerTrade) ||
        IsBoardVisibleSafe(kBoardIdxExchange)) {
        return false;
    }
    if (IsBoardVisibleSafe(kBoardIdxVendingMachine) || IsBoardVisibleSafe(kBoardIdxVendingItem)) {
        return false;
    }

    if (cfg.currencyMode == static_cast<uint8_t>(CurrencyMode::Cash)) {
        RequestServerBalanceSync(1);
    }

    if (!SetAvatarNpcLinkSafe(1)) {
        return false;
    }
    g_PortableLinkOwned.store(true, std::memory_order_release);

    if (!OpenVendingMachineBoardSafe()) {
        ResetPortableLinkIfOwned();
        return false;
    }

    // Deterministic viewport clamping + Inventory collision avoidance
    ClampBoardWindowPositionSafe(kBoardIdxVendingMachine, kBoardIdxInventory, kBoardIdxVendingItem);
    return true;
}

void ModAuctionHouse::Update(int gameState) {
    g_LastGameState.store(gameState, std::memory_order_relaxed);

    // Guarantee bUseNpcLink never leaks across ESC, close button, preemption, or world transitions
    ReconcilePortableLinkState(gameState);
}

bool ModAuctionHouse::HandleWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!IsEnabled()) return false;

    // Swallow matching WM_CHAR / WM_KEYUP after Ctrl+H triggers
    if (msg == WM_CHAR && g_SwallowNextHChar.exchange(false, std::memory_order_acq_rel)) {
        if (wParam == 0x08 || wParam == 'h' || wParam == 'H') {
            return true;
        }
    }
    if (msg == WM_KEYUP && wParam == 'H' && g_SwallowNextHKeyUp.exchange(false, std::memory_order_acq_rel)) {
        return true;
    }

    if (msg != WM_KEYDOWN || wParam != 'H') {
        return false;
    }

    const bool isRepeat  = (lParam & (1 << 30)) != 0;
    const bool ctrlHeld  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool altHeld   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    const bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    bool imguiWantKeyboard  = false;
    bool imguiWantTextInput = false;
    if (ImGui::GetCurrentContext() != nullptr) {
        const ImGuiIO& io = ImGui::GetIO();
        imguiWantKeyboard  = io.WantCaptureKeyboard;
        imguiWantTextInput = io.WantTextInput;
    }

    if (!AuctionHouseLogic::ShouldAllowPortableHotkey(
            IsEnabled(),
            true,
            isRepeat,
            ctrlHeld,
            altHeld,
            shiftHeld,
            GetForegroundWindow() == hWnd,
            ReadNativeGameStateSafe(),
            IsChatOrEditFocusedSafe(),
            imguiWantKeyboard,
            imguiWantTextInput)) {
        return false;
    }

    if (OpenPortableAuctionHouse()) {
        g_SwallowNextHChar.store(true, std::memory_order_release);
        g_SwallowNextHKeyUp.store(true, std::memory_order_release);
        return true;
    }
    return false;
}

bool ModAuctionHouse::HandleChatCommand(const char* line) {
    if (!IsEnabled()) return false;
    if (!Logic::IsAuctionHouseChatCommand(line)) return false;

    ConfigPayload cfg{};
    if (!IsModActive(cfg) || cfg.allowPortable == 0) {
        PrintChatNoticeSafe("[AuctionHouse] Portable Auction House is currently disabled.", static_cast<int>(0xFFFFB040u));
        return true;
    }

    if (!OpenPortableAuctionHouse()) {
        PrintChatNoticeSafe("[AuctionHouse] Cannot open Auction House while busy or in another trade window.", static_cast<int>(0xFFFF6060u));
    }
    return true;
}

void ModAuctionHouse::OnPacket(unsigned short opcode, const char* data, int size) {
    if (!data || size <= 0) return;

    // 1. Control-plane read-only config (TCP 10005, Opcode 1501)
    if (opcode == SyncConfigReplyOp) {
        if (size != static_cast<int>(sizeof(ConfigPayload))) return;
        ConfigPayload next{};
        std::memcpy(&next, data, sizeof(next));
        if (!Logic::ValidateConfigPayload(next)) return;
        {
            std::lock_guard<std::mutex> lk(g_StateMutex);
            g_Config = next;
            SyncActiveLabelLocked();
        }
        if (IsEnabled() && next.enabled != 0) {
            RegisterNpcButtonIfNeeded();
        }
        return;
    }

    // 2. Native authenticated game-socket S2C [85, 19] (0x1355)
    if (opcode != PacketWireType) return;

    const auto subOp = static_cast<SubOp>(static_cast<uint8_t>(data[0]));
    if (subOp == SubOp::S2C_ConfigAndBalance && size == static_cast<int>(sizeof(S2CConfigAndBalancePacket))) {
        S2CConfigAndBalancePacket pkt{};
        std::memcpy(&pkt, data, sizeof(pkt));
        if (!Logic::ValidateConfigPayload(pkt.config)) return;
        {
            std::lock_guard<std::mutex> lk(g_StateMutex);
            g_Config = pkt.config;
            SyncActiveLabelLocked();
        }
        g_CachedCashBalance.store(pkt.cashBalance, std::memory_order_release);
        if (IsEnabled() && pkt.config.enabled != 0) {
            RegisterNpcButtonIfNeeded();
        }
        return;
    }

    if (subOp == SubOp::S2C_PendingPayClaimed && size == static_cast<int>(sizeof(S2CPendingPayClaimedPacket))) {
        S2CPendingPayClaimedPacket pkt{};
        std::memcpy(&pkt, data, sizeof(pkt));
        char formattedAmt[64]{};
        AuctionHouseLogic::FormatCurrencyTotal(
            pkt.totalAmount,
            Logic::DefaultCurrencyLabel(static_cast<CurrencyMode>(pkt.currencyMode)),
            formattedAmt,
            sizeof(formattedAmt),
            static_cast<CurrencyMode>(pkt.currencyMode));
        char msg[160]{};
        snprintf(msg, sizeof(msg), "[AuctionHouse] Claimed %s from %u offline sale(s).",
                 formattedAmt,
                 static_cast<unsigned>(pkt.payoutCount));
        PrintChatNoticeSafe(msg, static_cast<int>(0xFFD8B065u));
        return;
    }

    if (subOp == SubOp::S2C_ErrorNotice && size == static_cast<int>(sizeof(S2CErrorNoticePacket))) {
        S2CErrorNoticePacket pkt{};
        std::memcpy(&pkt, data, sizeof(pkt));
        const auto err = static_cast<ErrorCode>(pkt.errorCode);
        const char* text = "[AuctionHouse] Transaction could not be completed.";
        switch (err) {
        case ErrorCode::CashBillingOffline:
            text = "[AuctionHouse] Cash billing service is currently unavailable.";
            break;
        case ErrorCode::ListingBusy:
            text = "[AuctionHouse] Listing is currently being purchased by another player.";
            break;
        case ErrorCode::ItemLocked:
            text = "[AuctionHouse] Sealed items cannot be registered on the Auction House.";
            break;
        case ErrorCode::PriceOutOfRange:
            text = "[AuctionHouse] Listing price is outside the allowed range.";
            break;
        case ErrorCode::InsufficientFunds:
            text = "[AuctionHouse] Insufficient balance to complete this auction transaction.";
            break;
        case ErrorCode::PendingPayOverflow:
            text = "[AuctionHouse] Sale proceeds held in Pending Payout because currency cap was reached.";
            break;
        default:
            break;
        }
        PrintChatNoticeSafe(text, static_cast<int>(0xFFE07A86u));
    }
}

CurrencyMode ModAuctionHouse::GetCurrencyMode() const {
    const ConfigPayload cfg = SnapshotConfig();
    return static_cast<CurrencyMode>(cfg.currencyMode);
}

uint64_t ModAuctionHouse::GetCachedCashBalance() const {
    return g_CachedCashBalance.load(std::memory_order_acquire);
}

const char* ModAuctionHouse::GetCurrencyLabel() const {
    const ConfigPayload cfg = SnapshotConfig();
    return ResolveLabelForCfg(cfg);
}

} // namespace Mods
