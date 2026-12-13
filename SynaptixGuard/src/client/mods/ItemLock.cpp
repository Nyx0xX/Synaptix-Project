#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/ItemLock.h"
#include "addresses/Global.h"
#include "addresses/Logic.h"
#include "addresses/UI.h"
#include "addresses/Window.h"
#include "hooks/UI.h"
#include "hooks/D3D.h"
#include "MinHook.h"
#include <windowsx.h>
#include <cstdio>
#include <cstring>
#include <unordered_set>

namespace Mods {

// Native dialog ID used for Item Lock confirmation
static constexpr uint16_t ITEM_LOCK_DIALOG_ID = 0x0510;

// Function pointer for native string retrieval from NDLanguage.edf (sub_5DE430)
typedef const char* (__thiscall *tGetString)(void* pThis, unsigned int stringId);
static tGetString fnGetString = (tGetString)RVA_GET_STRING;

// Function pointer for native CGUIMessagebox creator (4.15 RVA 0x006C8DD0)
typedef void (__cdecl *tSpawnMessageBox)(int a1, const char *a2, int a3, __int16 a4, __int16 a5, int a6, int a7, int a8, int a9);
static tSpawnMessageBox fnSpawnMessageBox = (tSpawnMessageBox)0x006C8DD0;

// Native open-dialog check (sub_5E83F0 @ 0x005E83F0: returns non-zero if dialogId is open & visible)
typedef BOOL (__cdecl *tIsDialogOpen)(void* pOwner, __int16 dialogId);
static tIsDialogOpen fnIsDialogOpen = (tIsDialogOpen)0x005E83F0;

// Function pointer for in-game system/chat message display (sub_5C1760 @ 0x005C1760)
typedef void (__cdecl *tPrintSystemMsg)(const char *msg);
static tPrintSystemMsg fnPrintSystemMsg = (tPrintSystemMsg)0x005C1760;

// Native client packet sender hook (sub_553C40 @ 0x00553C40)
typedef int (__thiscall *tSendNetMessage)(void* pThis, int nChannel, unsigned char* pHdr2, char* pPayload, int nSize, int nUnused);
static tSendNetMessage oSendNetMessage = nullptr;

static int __fastcall Detour_SendNetMessage(void* pThis, void* edx, int nChannel, unsigned char* pHdr2, char* pPayload, int nSize, int nUnused) {
    return oSendNetMessage ? oSendNetMessage(pThis, nChannel, pHdr2, pPayload, nSize, nUnused) : 0;
}

// Native item right-click / potion hooks
// - sub_4F62C0 @ 0x004F62C0: Inventory right-click (0x508 non-potion) & Link/Belt right-click
// - sub_475030 @ 0x00475030: Inventory right-click potion (0x508 table==13)
// (Note: sub_476900 @ 0x00476900 Ctrl+Click equip is shared via ModMountSystem::hk_sub_476900 -> HandleEquipCtrlClick)
typedef int  (__thiscall *tNativeUseItem)(void* pThis, unsigned char bagIndex, unsigned char slotIndex);
typedef void (__thiscall *tUsePotion)(void* pThis, void* pCItem, int raceMgr);
static tNativeUseItem   oNativeUseItem   = nullptr;
static tUsePotion       oUsePotion       = nullptr;

// Native incoming packet dispatcher hook for opcode <= 100 (sub_553FA0 @ 0x00553FA0)
typedef char (__thiscall *t_sub_553FA0)(void* pThis, int a2, int a3, unsigned __int16* a4, char* Src);
static t_sub_553FA0 o_sub_553FA0 = nullptr;

static char __fastcall Detour_sub_553FA0(void* pThis, void* edx, int a2, int a3, unsigned __int16* a4, char* Src) {
    if (a4) {
        uint8_t byType0 = *((uint8_t*)a4 + 2);
        uint8_t byType1 = *((uint8_t*)a4 + 3);
        if (byType0 == ItemLockProtocol::PacketType0 && byType1 == ItemLockProtocol::PacketType1) {
            uint16_t size = *a4;
            int payloadSize = (int)size - 4;
            if (payloadSize > 0 && Src) {
                ModItemLock::Get().OnPacket(ItemLockProtocol::MessageType, Src, payloadSize);
            }
            return 1; // Always swallow custom packet so native engine doesn't report unknown msg
        }
        // Session teardown / fresh character base download: clear all locks & UI caches (IL-H06)
        if ((byType0 == 1 && byType1 == 7)    // MoveLobbyResult
            || (byType0 == 3 && byType1 == 4) // BaseDownloadResult
            || (byType0 == 3 && byType1 == 42)) { // ExitWorldResult
            ModItemLock::Get().ClearAllLocks();
            return o_sub_553FA0(pThis, a2, a3, a4, Src);
        }
        if (byType0 == 3 && byType1 == 2) {
            // NewPosStartResult [3, 2]: Server signals character world entry is complete
            char ret = o_sub_553FA0(pThis, a2, a3, a4, Src);
            if (Src && (Src[0] == 0 || Src[0] == 9) && ModItemLock::Get().IsEnabled()) {
                ModItemLock::Get().QueryServerState();
            }
            return ret;
        }
    }
    return o_sub_553FA0(pThis, a2, a3, a4, Src);
}

// Strict type-0 CItem check (CNormalItem/CBaseItem/CItem with object type byte +12 == 0).
// Rejects CSFItem (Skill/Force), CAnimusItem, CUnitPartsItem, CMacroItem, Action, and CGUIItem.
static inline bool IsNormalCItem(const void* p) {
    if (!p) return false;
    __try {
        if (SafeRead::IsBad(p, 16)) return false;
        DWORD vt = *(const DWORD*)p;
        if (vt == VT_CNORMAL_ITEM || vt == VT_CITEM || vt == VT_CBASE_ITEM) {
            return *(const uint8_t*)((const BYTE*)p + 12) == 0;
        }
    } __except (1) {}
    return false;
}

// Helper to unwrap CBoardObject (0x00A9D00C) / CItemObject (0x00A9A1CC) wrappers to their inner type-0 CItem*
static inline void* UnwrapBoardObjectToCItem(void* pObj) {
    if (!pObj) return nullptr;
    __try {
        if (SafeRead::IsBad(pObj, 8)) return nullptr;
        DWORD vt = *(DWORD*)pObj;
        if (vt == VT_BOARD_OBJECT || vt == 0x00A9A1CC) {
            if (!SafeRead::IsBad((BYTE*)pObj + 584, 4)) {
                void* inner = *(void**)((BYTE*)pObj + 584);
                return IsNormalCItem(inner) ? inner : nullptr;
            }
            return nullptr;
        }
        return IsNormalCItem(pObj) ? pObj : nullptr;
    } __except (1) {}
    return nullptr;
}

// Helper to extract the unique runtime serial from a verified type-0 CItem*, CBoardObject*, or CItemObject*
static inline uint32_t GetCItemSerial(void* pItem) {
    if (!pItem) return ItemLockProtocol::InvalidSerial;
    __try {
        if (SafeRead::IsBad(pItem, 8)) return ItemLockProtocol::InvalidSerial;
        DWORD vt = *(DWORD*)pItem;
        if (vt == VT_BOARD_OBJECT || vt == 0x00A9A1CC) {
            void* realCItem = UnwrapBoardObjectToCItem(pItem);
            if (!realCItem) {
                return ItemLockProtocol::InvalidSerial; // Never read serial from non-item wrappers (Skill/Force/Animus/Action)
            }
            if (!SafeRead::IsBad(realCItem, 12)) {
                uint32_t s = *(uint32_t*)((BYTE*)realCItem + 4);
                if (ItemLockProtocol::IsValidItemSerial(s)) return s;
            }
            if (!SafeRead::IsBad(pItem, 12)) {
                uint32_t wrapSerial = *(uint32_t*)((BYTE*)pItem + 8);
                if (ItemLockProtocol::IsValidItemSerial(wrapSerial)) return wrapSerial; // Serial 0 is valid
            }
            return ItemLockProtocol::InvalidSerial;
        }
        if (!IsNormalCItem(pItem)) return ItemLockProtocol::InvalidSerial;
        uint32_t s = *(uint32_t*)((BYTE*)pItem + 4);
        return ItemLockProtocol::IsValidItemSerial(s) ? s : ItemLockProtocol::InvalidSerial;
    } __except (1) {}
    return ItemLockProtocol::InvalidSerial;
}

// ── Universal Visual -> Serial Tracker ────────────────────────────────────────
static std::unordered_map<DWORD, uint32_t> s_visualToSerial;
static std::unordered_map<DWORD, DWORD>    s_visualToItem;
static std::unordered_map<DWORD, DWORD>    s_boardObjToVisual;

// Track mouse right-click vs F1..F10 hotkey context so Ctrl+F1..F10 hotkeys never trigger Lock dialogs (IL-M10)
static DWORD s_lastRClickTick = 0;
static DWORD s_lastFKeyTick   = 0;

static inline bool IsRightClickTrigger() {
    DWORD now = GetTickCount();
    if (s_lastFKeyTick != 0 && (now - s_lastFKeyTick) <= 150) return false;
    if ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) return true;
    return s_lastRClickTick != 0 && (now - s_lastRClickTick) <= 250;
}

static void* FindLinkBoard(void* pBoardMgr) {
    if (pBoardMgr && !SafeRead::IsBad(pBoardMgr, 4)) {
        typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
        auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
        const int indices[] = { 6, 7, 5, 0, 1, 2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15 };
        for (int idx : indices) {
            void* b = fnGetBoard(pBoardMgr, idx);
            if (b && !SafeRead::IsBad(b, 4) && *(DWORD*)b == ADDR_CLINKBOARD_VTABLE) {
                return b;
            }
        }
    }
    const DWORD ptrAddrs[] = { 0x027BBA28, 0x027BBA24, 0x027BBA20, 0x027BBA2C };
    for (DWORD addr : ptrAddrs) {
        void* p = *(void**)addr;
        if (p && !SafeRead::IsBad(p, 4) && *(DWORD*)p == ADDR_CLINKBOARD_VTABLE) {
            return p;
        }
    }
    return nullptr;
}

static void* FindLinkWindow(void* pBoardMgr, void* pLinkBoard) {
    void* pDirect = *(void**)0x027BBA34;
    if (pDirect && !SafeRead::IsBad(pDirect, 4) && *(DWORD*)pDirect == VT_LINK_WINDOW) return pDirect;

    if (pLinkBoard && !SafeRead::IsBad(pLinkBoard, 40)) {
        void* win = (char*)pLinkBoard + 20;
        if (!SafeRead::IsBad(win, 4) && *(DWORD*)win == VT_LINK_WINDOW) return win;
        void* winPtr = *(void**)((char*)pLinkBoard + 20);
        if (winPtr && !SafeRead::IsBad(winPtr, 4) && *(DWORD*)winPtr == VT_LINK_WINDOW) return winPtr;
    }
    if (pBoardMgr && !SafeRead::IsBad(pBoardMgr, 4)) {
        typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
        auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
        for (int idx = 0; idx < 16; ++idx) {
            void* b = fnGetBoard(pBoardMgr, idx);
            if (b && !SafeRead::IsBad(b, 4) && *(DWORD*)b == VT_LINK_WINDOW) {
                return b;
            }
        }
    }
    const DWORD ptrAddrs[] = { 0x027BBA34, 0x027BBA28, 0x027BBA24, 0x027BBA20, 0x027BBA2C };
    for (DWORD addr : ptrAddrs) {
        void* p = *(void**)addr;
        if (p && !SafeRead::IsBad(p, 4) && *(DWORD*)p == VT_LINK_WINDOW) {
            return p;
        }
    }
    return nullptr;
}

// Helper to retrieve the equipped Mount item (Slot 15) and its serial
static void* GetEquippedMountItem(uint32_t* pOutSerial = nullptr) {
    void* pBoardMgr = (void*)ADDR_BOARD_MANAGER; // 0x028A0128
    if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return nullptr;
    typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
    auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
    void* pEquipMgr = fnGetBoard(pBoardMgr, 1);
    if (!pEquipMgr || SafeRead::IsBad(pEquipMgr, 40)) return nullptr;

    typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
    auto fnGetItem = (tGetItem)0x004F6650;
    void* pWrapper = fnGetItem(pEquipMgr, 0, 15);
    void* pCItem = UnwrapBoardObjectToCItem(pWrapper);

    if (pCItem && pOutSerial) {
        *pOutSerial = GetCItemSerial(pCItem);
    }
    return pCItem;
}

static inline bool IsCtrlHeld() {
    return ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)
        || ((GetKeyState(VK_CONTROL) & 0x8000) != 0);
}

static inline bool IsVisualSlotPopulated(void* vis) {
    if (!vis || SafeRead::IsBad(vis, 96)) return false;
    return *(DWORD*)vis == VT_GUI_ITEM && *(DWORD*)((BYTE*)vis + 92) != 0xFFFFFFFF;
}

// Resolve equipped CItem* strictly from CEquipBoard (0..14) + Slot 15 Mount.
// Never falls back to CPlayer::GetCItem (sub_450B80), which uses 3D part indices (IL-H04).
static void* TryResolveEquipCItem(void* pEquipMgr, int equipSlot) {
    if (equipSlot < 0 || equipSlot > 15) return nullptr;
    void* pItem = nullptr;
    if (pEquipMgr && !SafeRead::IsBad(pEquipMgr, 40)) {
        typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
        auto fnGetItem = (tGetItem)0x004F6650;
        void* pWrapper = fnGetItem(pEquipMgr, 0, (unsigned char)equipSlot);
        pItem = UnwrapBoardObjectToCItem(pWrapper);
    }
    if (!pItem && equipSlot == 15) {
        pItem = GetEquippedMountItem();
    }
    return pItem;
}

static void ResolveSlotLockVisual(uint8_t storageType, uint8_t slotIndex, uint32_t itemSerial,
                                  bool& outIsUnlocking, bool& outIsLocked, uint32_t* pOutRemainSec = nullptr) {
    uint8_t canonicalSlot = slotIndex;
    ModItemLock::Get().ResolveSlotState(storageType, slotIndex, itemSerial,
                                        canonicalSlot, outIsUnlocking, outIsLocked, pOutRemainSec);
}

static void PromptUiSlotLockDialog(uint8_t storageType, uint8_t uiSlot, uint32_t itemSerial) {
    uint8_t canonicalSlot = uiSlot;
    bool isUnlocking = false, isLocked = false;
    ModItemLock::Get().ResolveSlotState(storageType, uiSlot, itemSerial,
                                        canonicalSlot, isUnlocking, isLocked);
    ModItemLock::Get().PromptLockDialog(storageType, canonicalSlot, itemSerial,
                                        isLocked || isUnlocking, isUnlocking);
}

static void* GetSlot15Widget(void* pEquipWin) {
    if (!pEquipWin || SafeRead::IsBad(pEquipWin, 40)) return nullptr;
    typedef int (__thiscall *tGetSlotItem)(void* pThis, int a2, unsigned char slot);
    auto fnGetSlotItem = (tGetSlotItem)0x006491B0;
    int w = fnGetSlotItem(pEquipWin, 0, 15);
    return (void*)w;
}

// Safely resolve a slot's CBoardObject* in CLinkBoard (5 rows x 10 cols) with bounds, vtable & SEH checks (IL-M08)
static void* GetLinkSlotObject(void* pLinkBoard, int row, int col) {
    if (!pLinkBoard || row < 0 || row >= 5 || col < 0 || col >= 10) return nullptr;
    __try {
        if (SafeRead::IsBad(pLinkBoard, 16)) return nullptr;
        if (*(DWORD*)pLinkBoard != ADDR_CLINKBOARD_VTABLE) return nullptr;
        typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
        void* pObj = ((tGetItem)0x004F6650)(pLinkBoard, (unsigned char)row, (unsigned char)col);
        if (!pObj) {
            char* pEntryBase = *(char**)((char*)pLinkBoard + 12);
            if (pEntryBase && !SafeRead::IsBad(pEntryBase, 16 * 5)) {
                char* pColArray = *(char**)(pEntryBase + 16 * row + 4);
                if (pColArray && !SafeRead::IsBad(pColArray, 4 * 10)) {
                    void* pRaw = *(void**)(pColArray + 4 * col);
                    if (pRaw) pObj = pRaw;
                }
            }
        }
        return pObj;
    } __except (1) {}
    return nullptr;
}

// Resolve where a verified type-0 CItem* currently lives in player's live Equipment (0..15) or Inventory (0..99).
static bool FindLiveOwnedItemLocation(void* pBoardMgr, const void* pTargetCItem, uint32_t targetSerial,
                                      uint8_t& outStorage, uint8_t& outSlot, uint32_t& outSerial) {
    outStorage = 0xFF;
    outSlot = 0xFF;
    outSerial = ItemLockProtocol::InvalidSerial;
    if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return false;
    const bool validTargetCItem = IsNormalCItem(pTargetCItem);
    const bool validTargetSerial = ItemLockProtocol::IsValidItemSerial(targetSerial);
    if (!validTargetCItem && !validTargetSerial) return false;

    typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
    typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
    auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
    auto fnGetItem  = (tGetItem)0x004F6650;

    // 1. Live Equipment (0..15 including Embellish 8..14 and Mount 15)
    void* pEquipMgr = fnGetBoard(pBoardMgr, 1);
    for (int eq = 0; eq <= 15; ++eq) {
        void* pEqItem = TryResolveEquipCItem(pEquipMgr, eq);
        if (!pEqItem) continue;
        uint32_t eqSerial = GetCItemSerial(pEqItem);
        if ((validTargetCItem && pEqItem == pTargetCItem)
            || (validTargetSerial && ItemLockProtocol::IsValidItemSerial(eqSerial)
                && static_cast<uint16_t>(eqSerial) == static_cast<uint16_t>(targetSerial))) {
            outStorage = 1;
            outSlot = static_cast<uint8_t>(eq);
            outSerial = ItemLockProtocol::IsValidItemSerial(eqSerial) ? eqSerial : targetSerial;
            return true;
        }
    }

    // 2. Live Inventory (bags 0..4, slots 0..19 -> 0..99)
    void* pInvenMgr = fnGetBoard(pBoardMgr, 0);
    if (pInvenMgr && !SafeRead::IsBad(pInvenMgr, 40)) {
        for (int b = 0; b < 5; ++b) {
            for (int s = 0; s < 20; ++s) {
                void* pWrap = fnGetItem(pInvenMgr, static_cast<unsigned char>(b), static_cast<unsigned char>(s));
                void* pInvItem = UnwrapBoardObjectToCItem(pWrap);
                if (!pInvItem) continue;
                uint32_t invSerial = GetCItemSerial(pInvItem);
                if ((validTargetCItem && pInvItem == pTargetCItem)
                    || (validTargetSerial && ItemLockProtocol::IsValidItemSerial(invSerial)
                        && static_cast<uint16_t>(invSerial) == static_cast<uint16_t>(targetSerial))) {
                    outStorage = 0;
                    outSlot = static_cast<uint8_t>(b * 20 + s);
                    outSerial = ItemLockProtocol::IsValidItemSerial(invSerial) ? invSerial : targetSerial;
                    return true;
                }
            }
        }
    }
    return false;
}

static bool TryResolveLinkWidgetLock(void* pBoardMgr, void* pWidget,
                                     bool& outIsUnlocking, bool& outIsLocked,
                                     uint32_t* pOutRemainSec = nullptr,
                                     uint8_t* pOutStorage = nullptr,
                                     uint8_t* pOutSlot = nullptr,
                                     uint32_t* pOutSerial = nullptr) {
    outIsUnlocking = false;
    outIsLocked = false;
    if (pOutRemainSec) *pOutRemainSec = 0;
    if (pOutStorage)   *pOutStorage   = 0xFF;
    if (pOutSlot)      *pOutSlot      = 0xFF;
    if (pOutSerial)    *pOutSerial    = ItemLockProtocol::InvalidSerial;
    if (!pBoardMgr || !pWidget) return false;

    __try {
        if (SafeRead::IsBad(pBoardMgr, 4)) return false;

        void* pLinkBoard = FindLinkBoard(pBoardMgr);
        void* pLinkWin   = FindLinkWindow(pBoardMgr, pLinkBoard);
        if (!pLinkWin || !pLinkBoard) return false;

        for (int row = 0; row < 5; ++row) {
            char* pRowStart = (char*)pLinkWin + 924 + 11520 * row;
            char* pRowEnd   = pRowStart + (10 * 1092);
            if ((char*)pWidget >= pRowStart && (char*)pWidget < pRowEnd) {
                int offset = (int)((char*)pWidget - pRowStart);
                if (offset % 1092 != 0) return false;

                int col = offset / 1092;
                void* pObj = GetLinkSlotObject(pLinkBoard, row, col);
                if (!pObj) {
                    s_visualToSerial.erase((DWORD)pWidget);
                    s_visualToItem.erase((DWORD)pWidget);
                    return true;
                }

                // Strictly require type-0 CItem (reject Skill/Force/Animus/Action/Macro, IL-C01)
                void* pCItem = UnwrapBoardObjectToCItem(pObj);
                if (!pCItem) {
                    s_visualToSerial.erase((DWORD)pWidget);
                    s_visualToItem.erase((DWORD)pWidget);
                    return true;
                }

                uint32_t itemSerial = GetCItemSerial(pObj);
                if (!ItemLockProtocol::IsValidItemSerial(itemSerial)) {
                    itemSerial = GetCItemSerial(pCItem);
                }

                s_visualToItem[(DWORD)pWidget] = (DWORD)pCItem;
                if (ItemLockProtocol::IsValidItemSerial(itemSerial)) {
                    s_visualToSerial[(DWORD)pWidget] = itemSerial;
                } else {
                    s_visualToSerial.erase((DWORD)pWidget);
                }

                // Verify live ownership in Equip/Inventory so stale/orphaned links never badge
                // and tooltips receive exact (storage, slot, serial) for live countdown (IL-C01, IL-H05, IL-M09)
                uint8_t liveStorage = 0xFF, liveSlot = 0xFF;
                uint32_t liveSerial = ItemLockProtocol::InvalidSerial;
                if (FindLiveOwnedItemLocation(pBoardMgr, pCItem, itemSerial, liveStorage, liveSlot, liveSerial)) {
                    if (ItemLockProtocol::IsValidItemSerial(liveSerial)) {
                        s_visualToSerial[(DWORD)pWidget] = liveSerial;
                    }
                    ResolveSlotLockVisual(liveStorage, liveSlot, liveSerial, outIsUnlocking, outIsLocked, pOutRemainSec);
                    if (outIsUnlocking || outIsLocked) {
                        if (pOutStorage) *pOutStorage = liveStorage;
                        if (pOutSlot)    *pOutSlot    = liveSlot;
                        if (pOutSerial)  *pOutSerial  = liveSerial;
                    }
                }
                return true;
            }
        }
    } __except (1) {}
    return false;
}

static bool TryHandleBoardCtrlClick(void* pThis, unsigned char bagIndex, unsigned char slotIndex, void* pKnownCItem = nullptr) {
    if (!ModItemLock::Get().IsEnabled() || !IsCtrlHeld() || !IsRightClickTrigger() || !pThis) {
        return false;
    }

    __try {
        if (SafeRead::IsBad(pThis, 8)) return false;

        void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
        if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return false;

        typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
        auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
        typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
        auto fnGetItem = (tGetItem)0x004F6650;

        void* pInvenMgr = fnGetBoard(pBoardMgr, 0);
        void* pEquipMgr = fnGetBoard(pBoardMgr, 1);
        uint8_t boardType = *(uint8_t*)((char*)pThis + 4);

        uint8_t targetStorage = 0xFF;
        uint8_t targetSlot = 0xFF;
        uint32_t itemSerial = ItemLockProtocol::InvalidSerial;
        void* pCItem = IsNormalCItem(pKnownCItem) ? pKnownCItem : nullptr;

        // 1. Direct Equipment Board (Board 1)
        if (pThis == pEquipMgr || boardType == 1) {
            if (slotIndex > 15) return false;
            if (!pCItem) pCItem = TryResolveEquipCItem(pThis, slotIndex);
            if (!pCItem) return false;
            targetStorage = 1;
            targetSlot = slotIndex;
            itemSerial = GetCItemSerial(pCItem);
        }
        // 2. Direct Inventory Board (Board 0)
        else if (pThis == pInvenMgr || boardType == 0) {
            if (bagIndex >= 5 || slotIndex >= 20) return false;
            if (!pCItem) {
                void* pWrapper = fnGetItem(pThis, bagIndex, slotIndex);
                pCItem = UnwrapBoardObjectToCItem(pWrapper);
            }
            if (!pCItem) return false;
            targetStorage = 0;
            targetSlot = static_cast<uint8_t>(bagIndex * 20 + slotIndex);
            itemSerial = GetCItemSerial(pCItem);
        }
        // 3. Link Board ONLY (CLinkBoard vtable, strict bounds & type-0 CItem check, IL-C01 / IL-M08)
        else if (*(DWORD*)pThis == ADDR_CLINKBOARD_VTABLE) {
            if (bagIndex >= 5 || slotIndex >= 10) return false;
            void* pWrapper = GetLinkSlotObject(pThis, bagIndex, slotIndex);
            pCItem = UnwrapBoardObjectToCItem(pWrapper);
            if (!pCItem) return false; // Skill/Force/Animus/Action/Macro or empty -> do NOT swallow!

            itemSerial = GetCItemSerial(pWrapper);
            if (!ItemLockProtocol::IsValidItemSerial(itemSerial)) {
                itemSerial = GetCItemSerial(pCItem);
            }

            uint8_t liveStorage = 0xFF, liveSlot = 0xFF;
            uint32_t liveSerial = ItemLockProtocol::InvalidSerial;
            if (FindLiveOwnedItemLocation(pBoardMgr, pCItem, itemSerial, liveStorage, liveSlot, liveSerial)) {
                targetStorage = liveStorage;
                targetSlot = liveSlot;
                itemSerial = liveSerial;
            } else {
                return false;
            }
        }
        // 4. All other boards (Trunk, Animus, Action, Trade, Shop, Macro): do NOT intercept or swallow!
        else {
            return false;
        }

        if (targetStorage != 0xFF && targetSlot != 0xFF) {
            PromptUiSlotLockDialog(targetStorage, targetSlot, itemSerial);
            return true;
        }
    } __except (1) {}

    return false;
}

static int __fastcall Detour_NativeUseItem(void* pThis, void* edx, unsigned char bagIndex, unsigned char slotIndex) {
    if (TryHandleBoardCtrlClick(pThis, bagIndex, slotIndex)) {
        return 1;
    }
    return oNativeUseItem ? oNativeUseItem(pThis, bagIndex, slotIndex) : 0;
}

static void __fastcall Detour_UsePotion(void* pThis, void* edx, void* pCItem, int raceMgr) {
    if (ModItemLock::Get().IsEnabled() && IsCtrlHeld() && IsRightClickTrigger() && pThis && IsNormalCItem(pCItem)) {
        __try {
            typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
            auto fnGetItem = (tGetItem)0x004F6650;
            uint32_t targetSerial = GetCItemSerial(pCItem);
            for (unsigned char b = 0; b < 5; ++b) {
                for (unsigned char s = 0; s < 20; ++s) {
                    void* pWrap = fnGetItem(pThis, b, s);
                    void* pInvItem = UnwrapBoardObjectToCItem(pWrap);
                    if (pInvItem && (pInvItem == pCItem ||
                                     (ItemLockProtocol::IsValidItemSerial(targetSerial) && GetCItemSerial(pInvItem) == targetSerial))) {
                        if (TryHandleBoardCtrlClick(pThis, b, s, pInvItem)) {
                            return; // Swallowed: do not consume potion
                        }
                    }
                }
            }
        } __except (1) {}
    }
    if (oUsePotion) oUsePotion(pThis, pCItem, raceMgr);
}

// Native equipment right-click / unequip hook (sub_471C70 @ 0x00471C70)
typedef int (__thiscall *tNativeUnequipItem)(void* pThis, unsigned char equipSlot);
static tNativeUnequipItem oNativeUnequipItem = nullptr;

static int __fastcall Detour_NativeUnequipItem(void* pThis, void* edx, unsigned char equipSlot) {
    if (IsCtrlHeld() && IsRightClickTrigger() && ModItemLock::Get().IsEnabled()) {
        void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
        typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
        void* pEquipMgr = (pBoardMgr && !SafeRead::IsBad(pBoardMgr, 4)) ? ((tGetBoard)RVA_GET_BOARD)(pBoardMgr, 1) : nullptr;
        void* pItem = TryResolveEquipCItem(pEquipMgr, equipSlot);

        if (pItem) {
            PromptUiSlotLockDialog(1, equipSlot, GetCItemSerial(pItem));
            return 0; // Handled: prevent un-equipping!
        }
    }
    return oNativeUnequipItem ? oNativeUnequipItem(pThis, equipSlot) : 0;
}

// Native dialog completion callback hook (sub_60AD40 @ 0x0060AD40)
typedef void (__thiscall *tDialogCallback)(void* pThis, void* pDialog);
static tDialogCallback oDialogCallback = nullptr;

static void __fastcall Detour_DialogCallback(void* pThis, void* edx, void* pDialog) {
    if (pDialog && !SafeRead::IsBad(pDialog, 1104)) {
        uint16_t dialogId = *(uint16_t*)((char*)pDialog + 324);
        uint16_t resultButton = *(uint16_t*)((char*)pDialog + 1100);
        if (dialogId == ITEM_LOCK_DIALOG_ID) {
            if (resultButton == 1) { // 1 = [OK] / Enter
                ModItemLock::Get().OnDialogConfirm();
            } else { // 2 = [Cancel], 3 = ESC, 4 = Close [X]
                ModItemLock::Get().OnDialogCancel();
            }
        }
    }
    if (oDialogCallback) {
        oDialogCallback(pThis, pDialog);
    }
}

// ── Singleton ─────────────────────────────────────────────────────────────────
ModItemLock& ModItemLock::Get() {
    static ModItemLock s_instance;
    return s_instance;
}

// ── Rendering Hook (Padlock / Lock Visual Badge) ───────────────────────────────
#define D3DFVF_CUSTOMVERTEX (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)
struct CUSTOMVERTEX_ITEMLOCK {
    float x, y, z, rhw;
    D3DCOLOR color;
};

static void DrawPadlockBadge(int x, int y, int w, int h, bool isUnlocking) {
    IDirect3DDevice9* pDevice = Hooks::D3D::g_pd3dDevice;
    if (!pDevice) return;

    // Padlock positioned at top-right corner of the item slot
    float px = (float)(x + w - 13);
    float py = (float)(y + 2);
    float pw = 10.0f;
    float ph = 12.0f;

    // Colors: Gold for locked, Amber/Orange for unlocking
    D3DCOLOR bodyCol    = isUnlocking ? D3DCOLOR_ARGB(245, 255, 140, 0) : D3DCOLOR_ARGB(245, 255, 205, 10);
    D3DCOLOR shackleCol = isUnlocking ? D3DCOLOR_ARGB(255, 255, 220, 160) : D3DCOLOR_ARGB(255, 240, 240, 245);
    D3DCOLOR shadowCol  = D3DCOLOR_ARGB(180, 10, 10, 10);
    D3DCOLOR keyholeCol = D3DCOLOR_ARGB(255, 20, 20, 20);

    DWORD oldAlpha = 0, oldSrc = 0, oldDest = 0, oldZ = 0, oldCull = 0, oldLight = 0, oldFog = 0, oldStencil = 0, oldFVF = 0;
    DWORD oldColorOp0 = 0, oldColorArg10 = 0, oldAlphaOp0 = 0, oldAlphaArg10 = 0, oldColorOp1 = 0;
    IDirect3DBaseTexture9* oldTex = nullptr;
    IDirect3DPixelShader9* oldPS = nullptr;
    IDirect3DVertexShader9* oldVS = nullptr;

    pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE, &oldAlpha);
    pDevice->GetRenderState(D3DRS_SRCBLEND, &oldSrc);
    pDevice->GetRenderState(D3DRS_DESTBLEND, &oldDest);
    pDevice->GetRenderState(D3DRS_ZENABLE, &oldZ);
    pDevice->GetRenderState(D3DRS_CULLMODE, &oldCull);
    pDevice->GetRenderState(D3DRS_LIGHTING, &oldLight);
    pDevice->GetRenderState(D3DRS_FOGENABLE, &oldFog);
    pDevice->GetRenderState(D3DRS_STENCILENABLE, &oldStencil);
    pDevice->GetTextureStageState(0, D3DTSS_COLOROP, &oldColorOp0);
    pDevice->GetTextureStageState(0, D3DTSS_COLORARG1, &oldColorArg10);
    pDevice->GetTextureStageState(0, D3DTSS_ALPHAOP, &oldAlphaOp0);
    pDevice->GetTextureStageState(0, D3DTSS_ALPHAARG1, &oldAlphaArg10);
    pDevice->GetTextureStageState(1, D3DTSS_COLOROP, &oldColorOp1);
    pDevice->GetFVF(&oldFVF);
    pDevice->GetTexture(0, &oldTex);
    pDevice->GetPixelShader(&oldPS);
    pDevice->GetVertexShader(&oldVS);

    pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    pDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    pDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    pDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
    pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    pDevice->SetRenderState(D3DRS_LIGHTING, FALSE);
    pDevice->SetRenderState(D3DRS_FOGENABLE, FALSE);
    pDevice->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    pDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    pDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    pDevice->SetTexture(0, nullptr);
    pDevice->SetPixelShader(nullptr);
    pDevice->SetVertexShader(nullptr);
    pDevice->SetFVF(D3DFVF_CUSTOMVERTEX);

    auto DrawFilledRect = [&](float rx, float ry, float rw, float rh, D3DCOLOR c) {
        CUSTOMVERTEX_ITEMLOCK v[4] = {
            { rx,      ry,      0.0f, 1.0f, c },
            { rx + rw, ry,      0.0f, 1.0f, c },
            { rx,      ry + rh, 0.0f, 1.0f, c },
            { rx + rw, ry + rh, 0.0f, 1.0f, c }
        };
        pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(CUSTOMVERTEX_ITEMLOCK));
    };

    // 1. Drop shadow plate (12x14)
    DrawFilledRect(px - 1.0f, py - 1.0f, pw + 2.0f, ph + 2.0f, shadowCol);

    // 2. Metallic Shackle (top loop)
    DrawFilledRect(px + 2.0f, py + 1.0f, 2.0f, 4.0f, shackleCol);         // Left leg
    DrawFilledRect(px + pw - 4.0f, py + 1.0f, 2.0f, 4.0f, shackleCol);    // Right leg
    DrawFilledRect(px + 2.0f, py + 0.5f, pw - 4.0f, 1.5f, shackleCol);    // Top arch
    DrawFilledRect(px + 4.0f, py + 2.0f, pw - 8.0f, 2.0f, shadowCol);     // Hollow center

    // 3. Lock Body (Solid colored padlock base)
    DrawFilledRect(px, py + 4.5f, pw, ph - 4.5f, bodyCol);

    // 4. Keyhole detail
    DrawFilledRect(px + 4.0f, py + 6.5f, 2.0f, 2.0f, keyholeCol);         // Round keyhole
    DrawFilledRect(px + 4.5f, py + 8.0f, 1.0f, 2.0f, keyholeCol);         // Keyhole slot

    // Restore prior state
    pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, oldAlpha);
    pDevice->SetRenderState(D3DRS_SRCBLEND, oldSrc);
    pDevice->SetRenderState(D3DRS_DESTBLEND, oldDest);
    pDevice->SetRenderState(D3DRS_ZENABLE, oldZ);
    pDevice->SetRenderState(D3DRS_CULLMODE, oldCull);
    pDevice->SetRenderState(D3DRS_LIGHTING, oldLight);
    pDevice->SetRenderState(D3DRS_FOGENABLE, oldFog);
    pDevice->SetRenderState(D3DRS_STENCILENABLE, oldStencil);
    pDevice->SetTextureStageState(0, D3DTSS_COLOROP, oldColorOp0);
    pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, oldColorArg10);
    pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, oldAlphaOp0);
    pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, oldAlphaArg10);
    pDevice->SetTextureStageState(1, D3DTSS_COLOROP, oldColorOp1);
    pDevice->SetFVF(oldFVF);
    pDevice->SetTexture(0, oldTex);
    pDevice->SetPixelShader(oldPS);
    pDevice->SetVertexShader(oldVS);

    if (oldTex) oldTex->Release();
    if (oldPS) oldPS->Release();
    if (oldVS) oldVS->Release();
}

// ── Universal Visual -> Serial Tracker ────────────────────────────────────────

static void OnItemSetVisual(void* item, void* visual) {
    // Handle native detach sub_40A820(pBoardObj, 0): purge ONLY the detached board object's visual (IL-C01)
    if (!visual) {
        if (item) {
            auto itOld = s_boardObjToVisual.find((DWORD)item);
            if (itOld != s_boardObjToVisual.end()) {
                DWORD oldVis = itOld->second;
                s_visualToSerial.erase(oldVis);
                s_visualToItem.erase(oldVis);
                s_boardObjToVisual.erase(itOld);
            }
        }
        return;
    }

    if (!item) {
        s_visualToSerial.erase((DWORD)visual);
        s_visualToItem.erase((DWORD)visual);
        return;
    }

    // If this board object previously bound a different visual that is now empty, drop the stale link
    auto itPrev = s_boardObjToVisual.find((DWORD)item);
    if (itPrev != s_boardObjToVisual.end() && itPrev->second != (DWORD)visual) {
        if (!IsVisualSlotPopulated((void*)itPrev->second)) {
            s_visualToSerial.erase(itPrev->second);
            s_visualToItem.erase(itPrev->second);
        }
    }

    // Only track verified type-0 CItem objects; non-items (Skill/Force/Animus/Action) must clear stale cache
    void* pReal = UnwrapBoardObjectToCItem(item);
    if (!pReal) {
        s_visualToSerial.erase((DWORD)visual);
        s_visualToItem.erase((DWORD)visual);
        s_boardObjToVisual.erase((DWORD)item);
        return;
    }

    s_boardObjToVisual[(DWORD)item] = (DWORD)visual;
    s_visualToItem[(DWORD)visual] = (DWORD)pReal;
    uint32_t serial = GetCItemSerial(item);
    if (ItemLockProtocol::IsValidItemSerial(serial)) {
        s_visualToSerial[(DWORD)visual] = serial;
    } else {
        s_visualToSerial.erase((DWORD)visual);
    }
}

static void OnClearSlot(void* slot) {
    if (slot) {
        s_visualToSerial.erase((DWORD)slot);
        s_visualToItem.erase((DWORD)slot);
    }
}

static void ClearTooltipSealWindows();

static void OnMapChange(int, int) {
    // [Aether] sub_4FA1A0 fires on login arrival, resurrect, recall, and portal.
    // Reset transient dialog/tooltip/input flags so a forced map-change teardown cannot deadlock m_dialogActive (IL-H06).
    ModItemLock::Get().ResetTransientUiState();
    ClearTooltipSealWindows();

    // Inventory/Equip/Belt stay alive; prune dead/empty visual pointers
    // and preserve m_locks/m_serialLocks until authoritative S2C_StateNotify arrives.
    for (auto it = s_visualToSerial.begin(); it != s_visualToSerial.end(); ) {
        if (!IsVisualSlotPopulated((void*)it->first)) {
            s_visualToItem.erase(it->first);
            it = s_visualToSerial.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = s_visualToItem.begin(); it != s_visualToItem.end(); ) {
        if (!IsVisualSlotPopulated((void*)it->first) || !IsNormalCItem((const void*)it->second)) {
            s_visualToSerial.erase(it->first);
            it = s_visualToItem.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = s_boardObjToVisual.begin(); it != s_boardObjToVisual.end(); ) {
        if (!IsVisualSlotPopulated((void*)it->second)) {
            it = s_boardObjToVisual.erase(it);
        } else {
            ++it;
        }
    }
    if (ModItemLock::Get().IsEnabled()) {
        ModItemLock::Get().QueryServerState();
    }
}

static bool TryResolveInventoryOrEquipWidget(void* pWidget, uint8_t& outStorage, uint8_t& outSlot, void*& outCItem) {
    outStorage = 0xFF;
    outSlot = 0xFF;
    outCItem = nullptr;

    void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
    if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return false;

    typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
    auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
    typedef void* (__thiscall *tGetItem)(void* pThis, unsigned char bag, unsigned char slot);
    auto fnGetItem = (tGetItem)0x004F6650;

    // 1. Direct Inventory Boards: pInvenWin->m_pBoard[bag] at pInvenMgr + 1408 + 4*bag
    void* pInvenMgr = fnGetBoard(pBoardMgr, 0);
    if (pInvenMgr && !SafeRead::IsBad(pInvenMgr, 1428)) {
        for (int bag = 0; bag < 5; ++bag) {
            void* pBoard = *(void**)((char*)pInvenMgr + 1408 + 4 * bag);
            if (!pBoard) continue;
            char* pStart = (char*)pBoard + 600;
            char* pEnd   = pStart + (20 * 1092);
            if ((char*)pWidget >= pStart && (char*)pWidget < pEnd) {
                int offset = (int)((char*)pWidget - pStart);
                if (offset % 1092 == 0) {
                    int slotInBag = offset / 1092;
                    outStorage = 0;
                    outSlot = (uint8_t)(bag * 20 + slotInBag);
                    void* pWrapper = fnGetItem(pInvenMgr, (unsigned char)bag, (unsigned char)slotInBag);
                    outCItem = UnwrapBoardObjectToCItem(pWrapper);
                    return true;
                }
            }
        }
    }

    // 2. Direct Equipment Window (Slots 0..14 inline + Slot 15 Mount separate widget)
    void* pEquipMgr = fnGetBoard(pBoardMgr, 1);
    if (pEquipMgr && !SafeRead::IsBad(pEquipMgr, 40)) {
        void* pEquipWin = (char*)pEquipMgr + 36;
        char* pStart = (char*)pEquipWin + 324;
        char* pEnd   = pStart + (15 * 1092);
        int equipSlot = -1;

        if ((char*)pWidget >= pStart && (char*)pWidget < pEnd) {
            int offset = (int)((char*)pWidget - pStart);
            if (offset % 1092 == 0) {
                equipSlot = offset / 1092;
            }
        } else {
            void* pSlot15Widget = GetSlot15Widget(pEquipWin);
            if (pSlot15Widget && pWidget == pSlot15Widget) {
                equipSlot = 15;
            }
        }

        if (equipSlot >= 0) {
            outStorage = 1;
            outSlot = (uint8_t)equipSlot;
            outCItem = TryResolveEquipCItem(pEquipMgr, equipSlot);
            return true;
        }
    }
    return false;
}

static void* LookupWidgetCItem(void* pWidget) {
    if (!pWidget) return nullptr;

    uint8_t storage = 0xFF, slot = 0xFF;
    void* pCItem = nullptr;
    if (TryResolveInventoryOrEquipWidget(pWidget, storage, slot, pCItem)) {
        return pCItem;
    }

    auto itItem = s_visualToItem.find((DWORD)pWidget);
    if (itItem != s_visualToItem.end() && itItem->second) {
        void* cand = reinterpret_cast<void*>(itItem->second);
        if (IsNormalCItem(cand)) return cand;
        s_visualToItem.erase(itItem);
        s_visualToSerial.erase((DWORD)pWidget);
    }
    return nullptr;
}

// ── Native CLinkBoard::SetSlot Hook (sub_4FBC60 @ 0x004FBC60) ─────────────────
typedef int (__thiscall *tBeltSetSlot)(void* pThis, unsigned char row, unsigned char col, void* pBoardObj);
static tBeltSetSlot oBeltSetSlot = nullptr;

static int __fastcall Detour_BeltSetSlot(void* pThis, void* edx, unsigned char row, unsigned char col, void* pBoardObj) {
    int ret = oBeltSetSlot ? oBeltSetSlot(pThis, row, col, pBoardObj) : 0;
    if (ret != 0 && pThis && row < 5 && col < 10) {
        __try {
            if (SafeRead::IsBad(pThis, 4) || *(DWORD*)pThis != ADDR_CLINKBOARD_VTABLE) return ret;
            void* pLinkWin = FindLinkWindow((void*)ADDR_BOARD_MANAGER, pThis);
            if (!pLinkWin) return ret;
            void* pWidget = (void*)((char*)pLinkWin + 924 + 11520 * row + 1092 * col);
            void* pCItem = pBoardObj ? UnwrapBoardObjectToCItem(pBoardObj) : nullptr;
            if (!pCItem) {
                s_visualToSerial.erase((DWORD)pWidget);
                s_visualToItem.erase((DWORD)pWidget);
            } else {
                s_visualToItem[(DWORD)pWidget] = (DWORD)pCItem;
                uint32_t serial = GetCItemSerial(pBoardObj);
                if (!ItemLockProtocol::IsValidItemSerial(serial)) serial = GetCItemSerial(pCItem);
                if (ItemLockProtocol::IsValidItemSerial(serial)) {
                    s_visualToSerial[(DWORD)pWidget] = serial;
                } else {
                    s_visualToSerial.erase((DWORD)pWidget);
                }
            }
        } __except (1) {}
    }
    return ret;
}

static void OnSetSlotItem(void* dest, void* src) {
    if (!dest) return;
    // Always purge previous dest bindings first so stale locked CItem* can NEVER persist (IL-C01)
    s_visualToSerial.erase((DWORD)dest);
    s_visualToItem.erase((DWORD)dest);

    if (!src) return;
    void* pCItem = LookupWidgetCItem(src);
    if (!pCItem) return;

    s_visualToItem[(DWORD)dest] = (DWORD)pCItem;
    uint32_t s = GetCItemSerial(pCItem);
    if (ItemLockProtocol::IsValidItemSerial(s)) {
        s_visualToSerial[(DWORD)dest] = s;
    }
}

static bool s_loggedDrawn[128] = { false };

static void OnIconBlit(void* pWidget, const RECT* pClippedRect, bool isClipped) {
    if (!pWidget || !ModItemLock::Get().IsEnabled()) return;

    __try {
        if (SafeRead::IsBad(pWidget, 112)) return;
        if (*(DWORD*)pWidget != VT_GUI_ITEM) return;
        if (*(DWORD*)((BYTE*)pWidget + 92) == 0xFFFFFFFF) return; // Empty slot

        int x = 0, y = 0, w = 0, h = 0;
        if (!isClipped || !pClippedRect) {
            x = *(int*)((BYTE*)pWidget + 4);
            y = *(int*)((BYTE*)pWidget + 8);
            w = *(int*)((BYTE*)pWidget + 12);
            h = *(int*)((BYTE*)pWidget + 16);
        } else {
            x = pClippedRect->left;
            y = pClippedRect->top;
            w = pClippedRect->right - pClippedRect->left;
            h = pClippedRect->bottom - pClippedRect->top;
        }

        if (w < 16 || h < 16) return;

        // 1 & 2. Direct Inventory & Equipment check (authoritative slot lock state, pure pointer bounds)
        uint8_t invOrEqStorage = 0xFF, invOrEqSlot = 0xFF;
        void* pResolvedCItem = nullptr;
        if (TryResolveInventoryOrEquipWidget(pWidget, invOrEqStorage, invOrEqSlot, pResolvedCItem)) {
            if (!pResolvedCItem) {
                s_visualToItem.erase((DWORD)pWidget);
                s_visualToSerial.erase((DWORD)pWidget);
                return;
            }
            uint32_t itemSerial = GetCItemSerial(pResolvedCItem);
            s_visualToItem[(DWORD)pWidget] = (DWORD)pResolvedCItem;
            if (ItemLockProtocol::IsValidItemSerial(itemSerial)) {
                s_visualToSerial[(DWORD)pWidget] = itemSerial;
            } else {
                s_visualToSerial.erase((DWORD)pWidget);
            }
            bool isUnlocking = false, isLocked = false;
            uint32_t remainSec = 0;
            ResolveSlotLockVisual(invOrEqStorage, invOrEqSlot, itemSerial, isUnlocking, isLocked, &remainSec);
            if (isUnlocking && remainSec == 0) {
                ModItemLock::Get().RequestExpirySyncIfDue();
            }
            if (isUnlocking || isLocked) {
                DrawPadlockBadge(x, y, w, h, isUnlocking);
            }
            return;
        }

        // 2. Quickslot / Link Board check (CLinkBoard / CGUILinkWindow, 5 rows x 10 cols)
        bool isUnlocking = false, isLocked = false;
        uint32_t remainSec = 0;
        if (TryResolveLinkWidgetLock((void*)ADDR_BOARD_MANAGER, pWidget, isUnlocking, isLocked, &remainSec)) {
            if (isUnlocking && remainSec == 0) {
                ModItemLock::Get().RequestExpirySyncIfDue();
            }
            if (isUnlocking || isLocked) {
                DrawPadlockBadge(x, y, w, h, isUnlocking);
            }
            return;
        }

        // 3. Secondary player-owned visual preview (e.g. Tooltip preview copied from Inventory/Equip)
        // Strictly verifies live CItem* ownership + serial match so foreign boards can never render false badges.
        auto itItem = s_visualToItem.find((DWORD)pWidget);
        if (itItem != s_visualToItem.end() && itItem->second) {
            if (ModItemLock::Get().ResolveOwnedCItemLock(reinterpret_cast<const void*>(itItem->second),
                                                         isUnlocking, isLocked, &remainSec)) {
                if (isUnlocking && remainSec == 0) {
                    ModItemLock::Get().RequestExpirySyncIfDue();
                }
                DrawPadlockBadge(x, y, w, h, isUnlocking);
            }
        }
    } __except (1) {
    }
}

#pragma pack(push, 1)
struct TooltipColoredLine {
    uint8_t  lineIdx;
    uint8_t  alignFlag;
    uint16_t pad;
    int32_t  xOffset;
    uint32_t color;
    int32_t  bCentered;
    uint32_t pRangeList;
    char     text[512];
};
#pragma pack(pop)
static_assert(sizeof(TooltipColoredLine) == 532, "TooltipColoredLine must match 532-byte native stride");

struct ActiveTooltipSealWindow {
    bool     active      = false;
    bool     isLocked    = false;
    bool     isUnlocking = false;
    uint8_t  storage     = 0xFF;
    uint8_t  slot        = 0xFF;
    uint8_t  coloredIdx  = 0;
    uint32_t itemSerial  = ItemLockProtocol::InvalidSerial;
    uint32_t lastRemain  = 0xFFFFFFFF;
};

static ActiveTooltipSealWindow s_tooltipSealWin[3];
static void* s_lastTooltipMgr = nullptr;

static void ClearTooltipSealWindows() {
    for (auto& w : s_tooltipSealWin) {
        w = ActiveTooltipSealWindow{};
    }
}

typedef int  (__thiscall *tTooltipSetData)(void* pThis, char plainCount, const char* plainArr, char coloredCount,
                                           const char* coloredArr, void* pVisual, void* pSockets, void* pSet,
                                           int centered, unsigned char windowIdx);
typedef void (__thiscall *tTooltipPostWindowDraw)(void* pThis, unsigned char windowIdx);
static tTooltipSetData        oTooltipSetData        = nullptr;
static tTooltipPostWindowDraw oTooltipPostWindowDraw = nullptr;

static void FormatTooltipSealText(bool isUnlocking, uint32_t remainSec, char* outBuf, size_t bufSize, uint32_t& outColor) {
    if (isUnlocking) {
        outColor = 0xFFFF8C00; // Amber/Orange
        std::snprintf(outBuf, bufSize, "[Unsealing: %02um %02us]", remainSec / 60, remainSec % 60);
        return;
    }

    outColor = 0xFFFFD700; // Gold/Yellow
    const char* pLabel = nullptr;
    void* pStrTable = *(void**)0x027BD4C0;
    if (pStrTable && !SafeRead::IsBad(pStrTable, 4)) {
        pLabel = fnGetString(pStrTable, 4375); // NDLanguage.edf 4375 = "Sealed"
    }
    if (pLabel && !SafeRead::IsBad(pLabel, 4) && pLabel[0] != '\0') {
        if (pLabel[0] == '[') {
            std::snprintf(outBuf, bufSize, "%s", pLabel);
        } else {
            std::snprintf(outBuf, bufSize, "[%s]", pLabel);
        }
    } else {
        std::snprintf(outBuf, bufSize, "[Sealed]");
    }
}

static void RefreshSingleTooltipWindow(void* pTooltipMgr, unsigned char windowIdx, bool forceUpdate) {
    if (windowIdx >= 3 || !pTooltipMgr) return;
    char* pCountAddr = reinterpret_cast<char*>(pTooltipMgr) + 88880 * windowIdx + 34360;
    if (SafeRead::IsBad(pCountAddr, 4)) return;
    auto& w = s_tooltipSealWin[windowIdx];
    if (!w.active) return;

    bool isUnlocking = false, isLocked = false;
    uint32_t remainSec = 0;
    ResolveSlotLockVisual(w.storage, w.slot, w.itemSerial, isUnlocking, isLocked, &remainSec);

    if (isUnlocking && remainSec == 0) {
        ModItemLock::Get().RequestExpirySyncIfDue();
    }

    const bool stateChanged = (isUnlocking != w.isUnlocking) || (isLocked != w.isLocked);
    const bool timerChanged = isUnlocking && (remainSec != w.lastRemain);
    if (!forceUpdate && !stateChanged && !timerChanged) return;

    uint8_t count = *reinterpret_cast<uint8_t*>(pCountAddr);
    if (w.coloredIdx < count) {
        char* pText = reinterpret_cast<char*>(pTooltipMgr) + 88880 * windowIdx + 34384 + 532 * w.coloredIdx;
        uint32_t* pColor = reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(pTooltipMgr) + 88880 * windowIdx + 34372 + 532 * w.coloredIdx);
        if (SafeRead::IsBad(pColor, 4) || SafeRead::IsBad(pText, 512)) return;
        if (isUnlocking) {
            FormatTooltipSealText(true, remainSec, pText, 512, *pColor);
            w.isUnlocking = true;
            w.isLocked    = false;
            w.lastRemain  = remainSec;
        } else if (isLocked) {
            FormatTooltipSealText(false, 0, pText, 512, *pColor);
            w.isUnlocking = false;
            w.isLocked    = true;
            w.lastRemain  = 0;
        } else {
            std::snprintf(pText, 512, "[Unlocked]");
            *pColor       = 0xFF90EE90;
            w.isUnlocking = false;
            w.isLocked    = false;
            w.lastRemain  = 0;
        }
    }
}

static void RefreshOpenTooltips() {
    if (!s_lastTooltipMgr || !ModItemLock::Get().IsEnabled()) return;
    __try {
        for (unsigned char idx = 0; idx < 3; ++idx) {
            if (s_tooltipSealWin[idx].active) {
                RefreshSingleTooltipWindow(s_lastTooltipMgr, idx, true);
            }
        }
    } __except (1) {}
}

static int __fastcall Detour_TooltipSetData(void* pThis, void* edx, char plainCount, const char* plainArr,
                                            char coloredCount, const char* coloredArr, void* pVisual,
                                            void* pSockets, void* pSet, int centered, unsigned char windowIdx) {
    s_lastTooltipMgr = pThis;
    if (windowIdx < 3) {
        s_tooltipSealWin[windowIdx] = ActiveTooltipSealWindow{};
    }

    if (ModItemLock::Get().IsEnabled() && pVisual && !SafeRead::IsBad(pVisual, 8)) {
        uint8_t storage = 0xFF, slot = 0xFF;
        uint32_t itemSerial = ItemLockProtocol::InvalidSerial;
        void* pCItem = nullptr;
        bool isUnlocking = false, isLocked = false;
        uint32_t remainSec = 0;

        if (TryResolveInventoryOrEquipWidget(pVisual, storage, slot, pCItem)) {
            if (pCItem) {
                itemSerial = GetCItemSerial(pCItem);
                ResolveSlotLockVisual(storage, slot, itemSerial, isUnlocking, isLocked, &remainSec);
            }
        } else if (!TryResolveLinkWidgetLock((void*)ADDR_BOARD_MANAGER, pVisual,
                                             isUnlocking, isLocked, &remainSec,
                                             &storage, &slot, &itemSerial)) {
            void* pCandidateItem = nullptr;
            if (*(DWORD*)pVisual == VT_GUI_ITEM) {
                auto itItem = s_visualToItem.find((DWORD)pVisual);
                if (itItem != s_visualToItem.end() && itItem->second) {
                    pCandidateItem = reinterpret_cast<void*>(itItem->second);
                }
            } else {
                pCandidateItem = UnwrapBoardObjectToCItem(pVisual);
            }
            if (pCandidateItem) {
                ModItemLock::Get().ResolveOwnedCItemLock(pCandidateItem, isUnlocking, isLocked,
                                                         &remainSec, &storage, &slot, &itemSerial);
            }
        }

        uint8_t uPlain = static_cast<uint8_t>(plainCount);
        uint8_t uColored = static_cast<uint8_t>(coloredCount);
        if ((isUnlocking || isLocked) && uPlain < 64 && uColored < 64 &&
            (uPlain == 0 || plainArr != nullptr) && (uColored == 0 || coloredArr != nullptr)) {
            static char s_plainScratch[64][512];
            static TooltipColoredLine s_coloredScratch[64];

            if (uPlain > 0) {
                std::memcpy(s_plainScratch, plainArr, static_cast<size_t>(uPlain) * 512);
            }
            std::memset(s_plainScratch[uPlain], 0, 512); // Spacer row for height calculation; empty string skips white draw

            if (uColored > 0) {
                std::memcpy(s_coloredScratch, coloredArr, static_cast<size_t>(uColored) * sizeof(TooltipColoredLine));
            }

            TooltipColoredLine& badge = s_coloredScratch[uColored];
            std::memset(&badge, 0, sizeof(badge));
            badge.lineIdx = uPlain;
            badge.bCentered = 0;
            badge.xOffset = 0;
            if (uPlain < 4 && pThis && windowIdx < 3) {
                // Keep clear of the 64x64 preview icon when tooltip has fewer than 4 lines
                typedef int (__thiscall *tGetCtrlWidth)(void* pCtrl);
                int iconW = ((tGetCtrlWidth)0x00472870)((char*)pThis + 88880 * windowIdx + 69504);
                badge.xOffset = (iconW > 0 ? iconW : 64) + 15;
            }
            FormatTooltipSealText(isUnlocking, remainSec, badge.text, sizeof(badge.text), badge.color);

            if (windowIdx < 3) {
                auto& w = s_tooltipSealWin[windowIdx];
                w.active      = true;
                w.isLocked    = isLocked;
                w.isUnlocking = isUnlocking;
                w.storage     = storage;
                w.slot        = slot;
                w.coloredIdx  = uColored;
                w.itemSerial  = itemSerial;
                w.lastRemain  = remainSec;
            }

            return oTooltipSetData ? oTooltipSetData(
                pThis,
                static_cast<char>(uPlain + 1),
                reinterpret_cast<const char*>(s_plainScratch),
                static_cast<char>(uColored + 1),
                reinterpret_cast<const char*>(s_coloredScratch),
                pVisual, pSockets, pSet, centered, windowIdx) : 0;
        }
    }

    return oTooltipSetData ? oTooltipSetData(pThis, plainCount, plainArr, coloredCount, coloredArr,
                                             pVisual, pSockets, pSet, centered, windowIdx) : 0;
}

static void __fastcall Detour_TooltipPostWindowDraw(void* pThis, void* edx, unsigned char windowIdx) {
    if (ModItemLock::Get().IsEnabled() && windowIdx < 3 && pThis && pThis == s_lastTooltipMgr) {
        __try {
            if (s_tooltipSealWin[windowIdx].active) {
                RefreshSingleTooltipWindow(pThis, windowIdx, false);
            }
        } __except (1) {}
    }
    if (oTooltipPostWindowDraw) oTooltipPostWindowDraw(pThis, windowIdx);
}

// ── Lifecycle ─────────────────────────────────────────────────────────────────
void ModItemLock::Init() {
    // Preserve m_bEnabled set by ControlPlaneClient before InitAll() (IL-C05).

    // Hook native item right-click (sub_4F62C0 @ 0x004F62C0)
    if (MH_CreateHook((LPVOID)0x004F62C0, (LPVOID)&Detour_NativeUseItem, (LPVOID*)&oNativeUseItem) == MH_OK) {
        MH_EnableHook((LPVOID)0x004F62C0);
    }

    // Hook native inventory right-click potion (sub_475030 @ 0x00475030)
    if (MH_CreateHook((LPVOID)0x00475030, (LPVOID)&Detour_UsePotion, (LPVOID*)&oUsePotion) == MH_OK) {
        MH_EnableHook((LPVOID)0x00475030);
    }

    // Hook native equipment right-click / unequip (sub_471C70 @ 0x00471C70)
    if (MH_CreateHook((LPVOID)0x00471C70, (LPVOID)&Detour_NativeUnequipItem, (LPVOID*)&oNativeUnequipItem) == MH_OK) {
        MH_EnableHook((LPVOID)0x00471C70);
    }

    // Hook Dialog Callback Dispatcher (sub_60AD40 @ 0x0060AD40)
    if (MH_CreateHook((LPVOID)0x0060AD40, (LPVOID)&Detour_DialogCallback, (LPVOID*)&oDialogCallback) == MH_OK) {
        MH_EnableHook((LPVOID)0x0060AD40);
    }

    // Hook native incoming packet dispatcher (sub_553FA0 @ 0x00553FA0)
    if (MH_CreateHook((LPVOID)0x00553FA0, (LPVOID)&Detour_sub_553FA0, (LPVOID*)&o_sub_553FA0) == MH_OK) {
        MH_EnableHook((LPVOID)0x00553FA0);
    }

    // Hook native outgoing packet sender (sub_553C40 @ 0x00553C40)
    if (MH_CreateHook((LPVOID)0x00553C40, (LPVOID)&Detour_SendNetMessage, (LPVOID*)&oSendNetMessage) == MH_OK) {
        MH_EnableHook((LPVOID)0x00553C40);
    }

    // Hook native CLinkBoard::SetSlot (sub_4FBC60 @ 0x004FBC60)
    if (MH_CreateHook((LPVOID)0x004FBC60, (LPVOID)&Detour_BeltSetSlot, (LPVOID*)&oBeltSetSlot) == MH_OK) {
        MH_EnableHook((LPVOID)0x004FBC60);
    }

    // Hook CGUITooltip::SetData & post-window draw (R-UI-05 tooltip [Sealed] / countdown)
    if (MH_CreateHook((LPVOID)0x0060BD60, (LPVOID)&Detour_TooltipSetData, (LPVOID*)&oTooltipSetData) == MH_OK) {
        MH_EnableHook((LPVOID)0x0060BD60);
    }
    if (MH_CreateHook((LPVOID)0x0060D6A0, (LPVOID)&Detour_TooltipPostWindowDraw, (LPVOID*)&oTooltipPostWindowDraw) == MH_OK) {
        MH_EnableHook((LPVOID)0x0060D6A0);
    }

    // Universal visual-to-item tracking (do NOT mutate cache on read-only GetVisual, IL-C01)
    Hooks::UI::CItemSetVisual::Subscribe(OnItemSetVisual);
    Hooks::UI::SetSlotItem::Subscribe(OnSetSlotItem);
    Hooks::UI::ClearSlot::Subscribe(OnClearSlot);
    Hooks::UI::DestroySlot::Subscribe(OnClearSlot);
    Hooks::UI::MapChange::Subscribe(OnMapChange);

    // Subscribe to universal slot blitter for padlock overlays
    Hooks::UI::IconBlit::Subscribe(OnIconBlit);
}

void ModItemLock::Shutdown() {
    m_bEnabled = false;
    ClearAllLocks();
    s_lastTooltipMgr = nullptr;
}

// ── State Queries ─────────────────────────────────────────────────────────────
bool ModItemLock::IsSlotLocked(uint8_t storageType, uint8_t slotIndex) const {
    uint16_t key = (static_cast<uint16_t>(storageType) << 8) | slotIndex;
    auto it = m_locks.find(key);
    if (it != m_locks.end()) {
        return (it->second.lockState == static_cast<uint8_t>(ItemLockProtocol::LockState::Locked));
    }
    return false;
}

static inline uint32_t CalcRemainSec(DWORD receivedTick, uint32_t remainingSec) {
    DWORD elapsedSec = (GetTickCount() - receivedTick) / 1000;
    return (remainingSec > elapsedSec) ? (remainingSec - elapsedSec) : 0;
}

static bool PopulateLockOutputs(uint8_t lockState, DWORD receivedTick, uint32_t remainingSec,
                                bool& outIsUnlocking, bool& outIsLocked, uint32_t* pOutRemainSec) {
    if (lockState == static_cast<uint8_t>(ItemLockProtocol::LockState::Unlocking)) {
        outIsUnlocking = true;
        if (pOutRemainSec) *pOutRemainSec = CalcRemainSec(receivedTick, remainingSec);
        return true;
    }
    if (lockState == static_cast<uint8_t>(ItemLockProtocol::LockState::Locked)) {
        outIsLocked = true;
        return true;
    }
    return false;
}

bool ModItemLock::IsSlotUnlocking(uint8_t storageType, uint8_t slotIndex, uint32_t& outRemainSec) const {
    uint16_t key = (static_cast<uint16_t>(storageType) << 8) | slotIndex;
    auto it = m_locks.find(key);
    if (it != m_locks.end() && it->second.lockState == static_cast<uint8_t>(ItemLockProtocol::LockState::Unlocking)) {
        outRemainSec = CalcRemainSec(it->second.receivedTick, it->second.remainingSec);
        return true;
    }
    return false;
}

bool ModItemLock::IsSerialLocked(uint32_t serial) const {
    if (!ItemLockProtocol::IsValidItemSerial(serial)) return false;
    auto it = m_serialLocks.find(serial);
    if (it != m_serialLocks.end()) {
        return (it->second.lockState == static_cast<uint8_t>(ItemLockProtocol::LockState::Locked));
    }
    return false;
}

bool ModItemLock::IsSerialUnlocking(uint32_t serial, uint32_t& outRemainSec) const {
    if (!ItemLockProtocol::IsValidItemSerial(serial)) return false;
    auto it = m_serialLocks.find(serial);
    if (it != m_serialLocks.end() && it->second.lockState == static_cast<uint8_t>(ItemLockProtocol::LockState::Unlocking)) {
        outRemainSec = CalcRemainSec(it->second.receivedTick, it->second.remainingSec);
        return true;
    }
    return false;
}

bool ModItemLock::ResolveSlotState(uint8_t storageType, uint8_t uiSlot, uint32_t itemSerial,
                                   uint8_t& outCanonicalSlot, bool& outIsUnlocking, bool& outIsLocked,
                                   uint32_t* pOutRemainSec) const {
    outCanonicalSlot = uiSlot;
    outIsUnlocking = false;
    outIsLocked = false;
    if (pOutRemainSec) *pOutRemainSec = 0;

    // Packed Embellish (UI slots 8..14 -> Server m_dbEmbellish[0..6] at slots 8..14) must match by serial.
    if (storageType == 1 && uiSlot >= 8 && uiSlot <= 14) {
        if (ItemLockProtocol::IsValidItemSerial(itemSerial)) {
            for (const auto& kv : m_locks) {
                uint8_t sType = static_cast<uint8_t>(kv.first >> 8);
                uint8_t sSlot = static_cast<uint8_t>(kv.first & 0xFF);
                if (sType == 1 && sSlot >= 8 && sSlot <= 14 &&
                    ItemLockProtocol::IsValidItemSerial(kv.second.itemSerial) &&
                    static_cast<uint16_t>(kv.second.itemSerial) == static_cast<uint16_t>(itemSerial)) {
                    outCanonicalSlot = sSlot;
                    return PopulateLockOutputs(kv.second.lockState, kv.second.receivedTick, kv.second.remainingSec,
                                               outIsUnlocking, outIsLocked, pOutRemainSec);
                }
            }
            auto itSer = m_serialLocks.find(itemSerial);
            if (itSer != m_serialLocks.end()) {
                return PopulateLockOutputs(itSer->second.lockState, itSer->second.receivedTick, itSer->second.remainingSec,
                                           outIsUnlocking, outIsLocked, pOutRemainSec);
            }
        }
        return false;
    }

    if (storageType == 0 || (storageType == 1 && (uiSlot < 8 || uiSlot == 15))) {
        outCanonicalSlot = (storageType == 1) ? ItemLockProtocol::MapClientEquipToServerSlot(uiSlot) : uiSlot;
        uint16_t key = (static_cast<uint16_t>(storageType) << 8) | outCanonicalSlot;
        auto it = m_locks.find(key);
        if (it != m_locks.end()) {
            const bool itemHasSerial = ItemLockProtocol::IsValidItemSerial(itemSerial);
            const bool lockHasSerial = ItemLockProtocol::IsValidItemSerial(it->second.itemSerial);
            // Reject slot match if serials conflict OR if lock is orphaned/unresolved while item has a live serial (IL-H01)
            const bool serialMismatch = itemHasSerial && (!lockHasSerial
                || static_cast<uint16_t>(itemSerial) != static_cast<uint16_t>(it->second.itemSerial));
            if (!serialMismatch) {
                return PopulateLockOutputs(it->second.lockState, it->second.receivedTick, it->second.remainingSec,
                                           outIsUnlocking, outIsLocked, pOutRemainSec);
            }
        }
    }

    if (ItemLockProtocol::IsValidItemSerial(itemSerial)) {
        auto itSer = m_serialLocks.find(itemSerial);
        if (itSer != m_serialLocks.end()) {
            return PopulateLockOutputs(itSer->second.lockState, itSer->second.receivedTick, itSer->second.remainingSec,
                                       outIsUnlocking, outIsLocked, pOutRemainSec);
        }
    }
    return false;
}

bool ModItemLock::ResolveOwnedCItemLock(const void* pCItem, bool& outIsUnlocking, bool& outIsLocked,
                                        uint32_t* pOutRemainSec,
                                        uint8_t* pOutStorage,
                                        uint8_t* pOutSlot,
                                        uint32_t* pOutSerial) const {
    outIsUnlocking = false;
    outIsLocked = false;
    if (pOutRemainSec) *pOutRemainSec = 0;
    if (pOutStorage)   *pOutStorage   = 0xFF;
    if (pOutSlot)      *pOutSlot      = 0xFF;
    if (pOutSerial)    *pOutSerial    = ItemLockProtocol::InvalidSerial;
    if (!pCItem || (m_locks.empty() && m_serialLocks.empty())) return false;
    if (!IsNormalCItem(pCItem)) return false;

    void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
    if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return false;

    // 1. Verify pCItem is genuinely LIVE in player's own Inventory (0..99) or Equipment (0..15)
    //    so foreign windows (Shop/Trunk/Inspect) or recycled heap pointers can never match (IL-C01).
    uint32_t targetSerial = GetCItemSerial(const_cast<void*>(pCItem));
    uint8_t liveStorage = 0xFF, liveSlot = 0xFF;
    uint32_t liveSerial = ItemLockProtocol::InvalidSerial;
    if (!FindLiveOwnedItemLocation(pBoardMgr, pCItem, targetSerial, liveStorage, liveSlot, liveSerial)) {
        return false;
    }

    // 2. Match via m_serialLocks first (immune to slot desync during 5s move batching or swap RTT)
    if (ItemLockProtocol::IsValidItemSerial(liveSerial)) {
        auto itSer = m_serialLocks.find(liveSerial);
        if (itSer != m_serialLocks.end()) {
            if (pOutStorage) *pOutStorage = liveStorage;
            if (pOutSlot)    *pOutSlot    = liveSlot;
            if (pOutSerial)  *pOutSerial  = liveSerial;
            return PopulateLockOutputs(itSer->second.lockState, itSer->second.receivedTick, itSer->second.remainingSec,
                                       outIsUnlocking, outIsLocked, pOutRemainSec);
        }
    }

    // 3. Fallback to authoritative slot lookup with strict serial validation (never jump padlock across items!)
    uint8_t canonicalSlot = liveSlot;
    if (ResolveSlotState(liveStorage, liveSlot, liveSerial, canonicalSlot, outIsUnlocking, outIsLocked, pOutRemainSec)) {
        if (pOutStorage) *pOutStorage = liveStorage;
        if (pOutSlot)    *pOutSlot    = liveSlot;
        if (pOutSerial)  *pOutSerial  = liveSerial;
        return true;
    }
    return false;
}

static bool IsPointInGuiRect(const void* pObj, int mx, int my) {
    if (!pObj || SafeRead::IsBad(pObj, 20)) return false;
    int x = *reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(pObj) + 4);
    int y = *reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(pObj) + 8);
    int w = *reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(pObj) + 12);
    int h = *reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(pObj) + 16);
    if (w <= 0 || h <= 0) return false;
    return mx >= x && mx < (x + w) && my >= y && my < (y + h);
}

// Check if any visible modal dialog or higher z-order CGUIScreen child window covers (mx, my) above pEquipWin (IL-M10)
static bool IsEquipWindowOccluded(const void* pEquipWin, int mx, int my) {
    __try {
        void* pScreen = *(void**)0x027BBA28;
        if (!pScreen || SafeRead::IsBad(pScreen, 204)) {
            pScreen = *(void**)0x00BE8B8C;
        }
        if (!pScreen || SafeRead::IsBad(pScreen, 204)) return false;

        int screenW = *(int*)((BYTE*)pScreen + 12);
        int screenH = *(int*)((BYTE*)pScreen + 16);

        // 1. Check active modal dialog list at screen + 188 (sub_5E83D0)
        {
            const BYTE* dlgList = (const BYTE*)pScreen + 188;
            void* head = *(void**)(dlgList + 4);
            uint32_t count = *(uint32_t*)(dlgList + 8);
            if (head && count > 0 && count <= 32 && !SafeRead::IsBad(head, 12)) {
                void* node = *(void**)head;
                for (uint32_t n = 0; n < count && node && node != head; ++n) {
                    if (SafeRead::IsBad(node, 12)) break;
                    void* dlg = *(void**)((BYTE*)node + 8);
                    if (dlg && !SafeRead::IsBad(dlg, 44) && *(int*)((BYTE*)dlg + 40) != 0) {
                        return true; // Modal dialog active on top
                    }
                    node = *(void**)node;
                }
            }
        }

        // 2. Check CGUIScreen child window z-order list at screen + 88 (back-to-front)
        {
            const BYTE* winList = (const BYTE*)pScreen + 88;
            void* head = *(void**)(winList + 4);
            uint32_t count = *(uint32_t*)(winList + 8);
            if (head && count > 0 && count <= 128 && !SafeRead::IsBad(head, 12)) {
                void* node = *(void**)head;
                bool seenEquip = false;
                for (uint32_t n = 0; n < count && node && node != head; ++n) {
                    if (SafeRead::IsBad(node, 12)) break;
                    void* child = *(void**)((BYTE*)node + 8);
                    if (child == pEquipWin) {
                        seenEquip = true;
                    } else if (seenEquip && child && !SafeRead::IsBad(child, 44)) {
                        int visible = *(int*)((BYTE*)child + 40);
                        int cw = *(int*)((BYTE*)child + 12);
                        int ch = *(int*)((BYTE*)child + 16);
                        DWORD vt = *(DWORD*)child;
                        // Ignore hidden windows, fullscreen background containers, and drag/item sprites
                        if (visible != 0 && vt != VT_GUI_ITEM &&
                            !(screenW > 0 && screenH > 0 && cw >= screenW && ch >= screenH) &&
                            IsPointInGuiRect(child, mx, my)) {
                            return true;
                        }
                    }
                    node = *(void**)node;
                }
            }
        }
    } __except (1) {}
    return false;
}

// ── Input Hook (Intercept Ctrl + RightClick on Equipment Window) ─────────────
bool ModItemLock::HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    // Track right-click vs F1..F10 hotkey context even before enable-gated logic (IL-M10)
    if (uMsg == WM_RBUTTONDOWN || uMsg == WM_RBUTTONUP || uMsg == WM_RBUTTONDBLCLK) {
        s_lastRClickTick = GetTickCount();
        s_lastFKeyTick   = 0;
    } else if ((uMsg == WM_KEYDOWN || uMsg == WM_SYSKEYDOWN) && wParam >= VK_F1 && wParam <= VK_F10) {
        s_lastRClickTick = 0;
        s_lastFKeyTick   = GetTickCount();
    } else if (uMsg == WM_KILLFOCUS || uMsg == WM_CANCELMODE || (uMsg == WM_ACTIVATEAPP && !wParam)) {
        m_bEquipRDown = false;
        m_equipRDownSlot = 0xFF;
        s_lastRClickTick = 0;
        s_lastFKeyTick   = 0;
        return false;
    }

    if (!IsEnabled()) return false;

    if (uMsg == WM_RBUTTONDOWN || uMsg == WM_RBUTTONUP) {
        if (!IsCtrlHeld()) {
            m_bEquipRDown = false;
            m_equipRDownSlot = 0xFF;
            return false;
        }

        const int mx = GET_X_LPARAM(lParam);
        const int my = GET_Y_LPARAM(lParam);

        // Check if equip window is open and which slot is under cursor
        void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
        if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return false;
        typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
        auto fnGetBoard = (tGetBoard)RVA_GET_BOARD;
        void* pEquipMgr = fnGetBoard(pBoardMgr, 1);
        if (!pEquipMgr || SafeRead::IsBad(pEquipMgr, 40)) return false;
        void* pEquipWin = (char*)pEquipMgr + 36;
        if (SafeRead::IsBad(pEquipWin, 21088)) return false;

        typedef int (__thiscall *tIsVisible)(void* pThis);
        auto fnIsVisible = (tIsVisible)0x00407A70;
        if (!fnIsVisible(pEquipWin)) return false;

        // Hit-test mouse coordinates against Equipment window & check top-window occlusion (IL-M10)
        if (!IsPointInGuiRect(pEquipWin, mx, my) || IsEquipWindowOccluded(pEquipWin, mx, my)) {
            if (uMsg == WM_RBUTTONUP) {
                m_bEquipRDown = false;
                m_equipRDownSlot = 0xFF;
            }
            return false;
        }

        uint8_t focusedSlot = *(uint8_t*)((char*)pEquipWin + 21084);
        if (focusedSlot > 15) {
            return false;
        }

        // Also hit-test the specific focused slot widget so stale focusedSlot cannot misfire
        void* pSlotWidget = (focusedSlot == 15)
            ? GetSlot15Widget(pEquipWin)
            : (void*)((char*)pEquipWin + 324 + 1092 * focusedSlot);
        if (!IsPointInGuiRect(pSlotWidget, mx, my)) {
            if (uMsg == WM_RBUTTONUP) {
                m_bEquipRDown = false;
                m_equipRDownSlot = 0xFF;
            }
            return false;
        }

        void* pItem = TryResolveEquipCItem(pEquipMgr, focusedSlot);
        if (!pItem) {
            return false; // No item in this slot
        }

        if (uMsg == WM_RBUTTONDOWN) {
            m_bEquipRDown = true;
            m_equipRDownSlot = focusedSlot;
            return true; // Swallow button down so game doesn't do camera rotation
        }

        if (uMsg == WM_RBUTTONUP) {
            if (!m_bEquipRDown || m_equipRDownSlot != focusedSlot) {
                m_bEquipRDown = false;
                m_equipRDownSlot = 0xFF;
                return false;
            }
            m_bEquipRDown = false;
            m_equipRDownSlot = 0xFF;
            ReleaseCapture();

            PromptUiSlotLockDialog(1, focusedSlot, GetCItemSerial(pItem));
            return true;
        }
    }
    return false;
}

void ModItemLock::ResetTransientUiState() {
    m_dialogActive       = false;
    m_pendingStorage     = 0;
    m_pendingSlot        = 0;
    m_pendingSerial      = ItemLockProtocol::InvalidSerial;
    m_pendingIsLocked    = false;
    m_pendingIsUnlocking = false;
    m_bEquipRDown        = false;
    m_equipRDownSlot     = 0xFF;
    s_lastRClickTick     = 0;
    s_lastFKeyTick       = 0;
}

// ── Native Confirmation Dialog ────────────────────────────────────────────────
void ModItemLock::PromptLockDialog(uint8_t storageType, uint8_t slotIndex, uint32_t itemSerial,
                                   bool isCurrentlyLocked, bool isCurrentlyUnlocking) {
    if (!IsEnabled()) return;

    // Guard against stale m_dialogActive if previous dialog was destroyed without sub_60AD40 (IL-H06)
    if (m_dialogActive) {
        if (fnIsDialogOpen && fnIsDialogOpen(nullptr, static_cast<__int16>(ITEM_LOCK_DIALOG_ID))) {
            return;
        }
        ResetTransientUiState();
    }

    m_pendingStorage     = storageType;
    m_pendingSlot        = slotIndex;
    m_pendingSerial      = itemSerial;
    m_pendingIsLocked    = isCurrentlyLocked;
    m_pendingIsUnlocking = isCurrentlyUnlocking;
    m_dialogActive       = true;

    const char* pMsg = nullptr;
    if (isCurrentlyUnlocking) {
        // Distinct re-lock confirmation text when item is in Unlocking countdown (IL-L01)
        pMsg = "Do you want to cancel unsealing and keep the item sealed?";
    } else {
        // Fetch localized string from NDLanguage.edf (4370 = Lock, 4371 = Unlock)
        unsigned int stringId = isCurrentlyLocked ? 4371 : 4370;
        void* pStrTable = *(void**)0x027BD4C0;
        if (pStrTable && !SafeRead::IsBad(pStrTable, 4)) {
            pMsg = fnGetString(pStrTable, stringId);
        }
        if (!pMsg || SafeRead::IsBad(pMsg, 4) || strlen(pMsg) == 0) {
            pMsg = isCurrentlyLocked ? "Do you want to cancel sealing the item?" : "Do you want to seal the item?";
        }
    }

    // Spawn native CGUIMessagebox via sub_6C8DD0
    fnSpawnMessageBox(0, pMsg, -1124073473, ITEM_LOCK_DIALOG_ID, 3, -1, 0, 0, 1);

    // Verify sub_6C8DD0 actually spawned our dialog (it silently drops if 4 slots busy / exit prompt open, IL-H06)
    if (fnIsDialogOpen && !fnIsDialogOpen(nullptr, static_cast<__int16>(ITEM_LOCK_DIALOG_ID))) {
        ResetTransientUiState();
    }
}

void ModItemLock::OnDialogConfirm() {
    if (!m_dialogActive) return;
    m_dialogActive = false;

    if (IsEnabled()) {
        if (!m_pendingIsLocked) {
            SendAction(ItemLockProtocol::SubOpcode::C2S_LockReq, m_pendingStorage, m_pendingSlot, m_pendingSerial);
        } else {
            uint32_t dummy = 0;
            bool isUnlocking = m_pendingIsUnlocking
                            || (ItemLockProtocol::IsValidItemSerial(m_pendingSerial) && IsSerialUnlocking(m_pendingSerial, dummy))
                            || IsSlotUnlocking(m_pendingStorage, m_pendingSlot, dummy);
            if (isUnlocking) {
                // Cancel unlock (re-lock)
                SendAction(ItemLockProtocol::SubOpcode::C2S_CancelUnlockReq, m_pendingStorage, m_pendingSlot, m_pendingSerial);
            } else {
                // Start unlock countdown
                SendAction(ItemLockProtocol::SubOpcode::C2S_UnlockReq, m_pendingStorage, m_pendingSlot, m_pendingSerial);
            }
        }
    }

    m_pendingStorage     = 0;
    m_pendingSlot        = 0;
    m_pendingSerial      = ItemLockProtocol::InvalidSerial;
    m_pendingIsLocked    = false;
    m_pendingIsUnlocking = false;
}

void ModItemLock::OnDialogCancel() {
    if (!m_dialogActive) return;
    m_dialogActive       = false;
    m_pendingStorage     = 0;
    m_pendingSlot        = 0;
    m_pendingSerial      = ItemLockProtocol::InvalidSerial;
    m_pendingIsLocked    = false;
    m_pendingIsUnlocking = false;
}

// ── Network Messaging ─────────────────────────────────────────────────────────
void ModItemLock::SendAction(ItemLockProtocol::SubOpcode subOp, uint8_t storageType, uint8_t slotIndex, uint32_t serial) {
    if (!IsEnabled()) return; // Never emit [85, 17] when disabled via ControlPlane (IL-C05)

    void* pNetMgr = *(void**)0x027BB994;
    if (!pNetMgr || SafeRead::IsBad(pNetMgr, 8)) {
        return;
    }

    ItemLockProtocol::ActionRequest req{};
    req.subOpcode   = static_cast<uint8_t>(subOp);
    req.storageType = storageType;
    req.slotIndex   = slotIndex;
    req.itemSerial  = serial;

    // Packet channel [PacketType0, PacketType1]
    unsigned char hdr[2] = { ItemLockProtocol::PacketType0, ItemLockProtocol::PacketType1 };
    if (oSendNetMessage) {
        oSendNetMessage(pNetMgr, 0, hdr, (char*)&req, sizeof(req), 0);
    } else {
        ((tSendNetMessage)0x00553C40)(pNetMgr, 0, hdr, (char*)&req, sizeof(req), 0);
    }
}

void ModItemLock::QueryServerState() {
    if (!IsEnabled()) return;
    SendAction(ItemLockProtocol::SubOpcode::C2S_QueryStateReq, 0, 0, 0);
}

void ModItemLock::RequestExpirySyncIfDue() {
    if (!IsEnabled()) return;
    DWORD now = GetTickCount();
    if (m_lastExpiryQueryTick != 0 && (now - m_lastExpiryQueryTick) < 2000) {
        return;
    }
    m_lastExpiryQueryTick = now;
    QueryServerState();
}

void ModItemLock::ClearAllLocks() {
    m_locks.clear();
    m_serialLocks.clear();
    s_visualToSerial.clear();
    s_visualToItem.clear();
    s_boardObjToVisual.clear();
    memset(s_loggedDrawn, 0, sizeof(s_loggedDrawn));
    ClearTooltipSealWindows();
    ResetTransientUiState();
    m_lastExpiryQueryTick = 0;
}

bool ModItemLock::HandleEquipCtrlClick(void* pInvenBoard, uint8_t bag, uint8_t slot) {
    return TryHandleBoardCtrlClick(pInvenBoard, bag, slot);
}

void ModItemLock::SyncMountSlotLock() {
    if (!IsEnabled()) return;

    void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
    if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return;
    typedef void* (__thiscall *tGetBoard)(void* pThis, int idx);
    void* pEquipMgr = ((tGetBoard)RVA_GET_BOARD)(pBoardMgr, 1);
    if (!pEquipMgr || SafeRead::IsBad(pEquipMgr, 40)) return;

    void* pMountItem = TryResolveEquipCItem(pEquipMgr, 15);
    if (!pMountItem) return;
    uint32_t mountSerial = GetCItemSerial(pMountItem);
    if (!ItemLockProtocol::IsValidItemSerial(mountSerial)) return;

    // Seed Slot 15 widget caches immediately
    void* pSlot15Widget = GetSlot15Widget((char*)pEquipMgr + 36);
    if (pSlot15Widget) {
        s_visualToSerial[(DWORD)pSlot15Widget] = mountSerial;
        s_visualToItem[(DWORD)pSlot15Widget] = (DWORD)pMountItem;
    }

    // Never overwrite a valid mismatched serial on Slot 15 (IL-H01).
    // If server sent an unresolved slot-15 entry before mount restore, re-query server authoritatively.
    uint16_t slot15Key = (static_cast<uint16_t>(1) << 8) | 15;
    auto itSlot15 = m_locks.find(slot15Key);
    if (itSlot15 != m_locks.end()) {
        if (ItemLockProtocol::IsValidItemSerial(itSlot15->second.itemSerial)) {
            if (static_cast<uint16_t>(itSlot15->second.itemSerial) == static_cast<uint16_t>(mountSerial)) {
                m_serialLocks[mountSerial] = itSlot15->second;
            }
        } else {
            QueryServerState();
        }
    }

    // Refresh any Quickslot (CLinkBoard) widget holding this equipped Mount
    void* pLinkBoard = FindLinkBoard(pBoardMgr);
    void* pLinkWin   = FindLinkWindow(pBoardMgr, pLinkBoard);
    if (pLinkWin && pLinkBoard) {
        for (int row = 0; row < 5; ++row) {
            for (int col = 0; col < 10; ++col) {
                void* pWidget = (void*)((char*)pLinkWin + 924 + 11520 * row + 1092 * col);
                bool u = false, l = false;
                TryResolveLinkWidgetLock(pBoardMgr, pWidget, u, l);
            }
        }
    }
}

void ModItemLock::OnPacket(unsigned short opcode, const char* data, int size) {
    if (opcode != ItemLockProtocol::MessageType || !data || size < 1) return;

    uint8_t subOp = static_cast<uint8_t>(data[0]);
    if (subOp == static_cast<uint8_t>(ItemLockProtocol::SubOpcode::S2C_StateNotify)) {
        HandleStateNotify(data, size);
    } else if (subOp == static_cast<uint8_t>(ItemLockProtocol::SubOpcode::S2C_ErrorNotify)) {
        HandleErrorNotify(data, size);
    }
}

void ModItemLock::HandleStateNotify(const char* payload, int size) {
    if (size < (int)sizeof(ItemLockProtocol::StateNotifyHeader)) return;

    auto* header = reinterpret_cast<const ItemLockProtocol::StateNotifyHeader*>(payload);
    int expectedSize = sizeof(ItemLockProtocol::StateNotifyHeader) + header->entryCount * sizeof(ItemLockProtocol::LockEntry);
    if (size < expectedSize) return;

    m_locks.clear();
    m_serialLocks.clear();
    memset(s_loggedDrawn, 0, sizeof(s_loggedDrawn));
    const auto* entries = reinterpret_cast<const ItemLockProtocol::LockEntry*>(payload + sizeof(ItemLockProtocol::StateNotifyHeader));
    DWORD now = GetTickCount();

    for (uint16_t i = 0; i < header->entryCount; ++i) {
        // Defensively ignore any legacy/staged StorageType == 2 entries (IL-M06)
        if (entries[i].storageType == static_cast<uint8_t>(ItemLockProtocol::StorageType::Embellish)) {
            continue;
        }
        // Only store authoritative entries; never bind an InvalidSerial orphan onto a random live item (IL-H01)
        uint16_t key = (static_cast<uint16_t>(entries[i].storageType) << 8) | entries[i].slotIndex;
        SlotLockInfo info{};
        info.lockState    = entries[i].lockState;
        info.remainingSec = entries[i].remainingSec;
        info.receivedTick = now;
        info.itemSerial   = entries[i].itemSerial;

        m_locks[key] = info;
        if (ItemLockProtocol::IsValidItemSerial(info.itemSerial)) {
            m_serialLocks[info.itemSerial] = info;
        }
    }

    // Immediately refresh any open tooltips ([Sealed] or [Unsealing]) to reflect updated server state (IL-H05)
    RefreshOpenTooltips();
}

static const char* GetFallbackErrorText(uint32_t stringId) {
    switch (stringId) {
    case 4376: return "This is a sealed item.";
    case 4380: return "You cannot trade or modify a sealed item.";
    case 4381: return "You cannot throw out a sealed item.";
    case 4382: return "You cannot store a sealed item in warehouse.";
    case 5012: return "Cannot use sealed item in crafting, upgrade, or synthesis.";
    default:   return "Action blocked: item is sealed.";
    }
}

void ModItemLock::HandleErrorNotify(const char* payload, int size) {
    if (size < (int)sizeof(ItemLockProtocol::ErrorNotify)) return;

    auto* err = reinterpret_cast<const ItemLockProtocol::ErrorNotify*>(payload);
    const char* pMsg = nullptr;

    void* pStrTable = *(void**)0x027BD4C0;
    if (pStrTable && !SafeRead::IsBad(pStrTable, 4)) {
        pMsg = fnGetString(pStrTable, err->stringId);
    }

    const char* displayMsg = (pMsg && !SafeRead::IsBad(pMsg, 4) && strlen(pMsg) > 0)
        ? pMsg
        : GetFallbackErrorText(err->stringId);

    if (fnPrintSystemMsg) {
        fnPrintSystemMsg(displayMsg);
    }
}

} // namespace Mods
