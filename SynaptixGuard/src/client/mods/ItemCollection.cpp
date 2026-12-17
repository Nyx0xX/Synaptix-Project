#include "core/Globals.h"
#include "mods/ItemCollection.h"
#include "addresses/Logic.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "hooks/NpcButtonHook.h"
#include "mods/GradeVisuals.h"
#include "mods/ItemLock.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace Mods {

namespace {

using namespace ItemCollectionProtocol;

// ============================================================================
// VERIFIED RF_Online_415.bin ADDRESSES & OFFSETS (Base 0x00400000, no ASLR)
// ============================================================================
constexpr uintptr_t kAddrGameState      = 0x00FEF950u; // int g_nGameState (20 = InGame)
constexpr uintptr_t kAddrNetMgrPtr      = 0x027BB994u; // CNetworkMgr*
constexpr uintptr_t kAddrAvatarPtr      = 0x027BB9A0u; // CAvatar*
constexpr uintptr_t kOffAvatarRaceSex   = 0x4040u;     // sub_419730: return this[16448] / 2
constexpr uintptr_t kAddrGuiMgrPtr      = 0x027B16BCu; // CGUIScreen / focus manager
constexpr uintptr_t kOffGuiFocusedEdit  = 12912u;      // *(DWORD*)(*(DWORD*)0x027B16BC + 12912) != 0 when typing

constexpr uintptr_t kVaSendNetMessage      = 0x00553C40u; // sub_553C40
constexpr uintptr_t kVaPrintSystemMsg      = 0x005C1760u; // sub_5C1760
#ifdef SYNAPTIXCLIENT_EXPORTS
constexpr uintptr_t kVaBoardMgrReturnHover = 0x004FA660u; // sub_4FA660: merge/return dragged hover item to bag
constexpr uintptr_t kVaBoardMgrClearHover  = 0x004F9A30u; // sub_4F9A30: clear hover object, restore cursor, reset src/dst

// Verified CBoardManager (0x028A0128) drag-and-drop offsets (RF_Online_415.bin.c)
constexpr size_t    kOffBoardMgrSrcBoard     = 0xDDu; // int8_t  (0 = Inventory, -1 = none)
constexpr size_t    kOffBoardMgrSrcPack      = 0xDEu; // uint8_t (bag 0..4)
constexpr size_t    kOffBoardMgrSrcSlot      = 0xDFu; // uint8_t (slot 0..19)
constexpr size_t    kOffBoardMgrHoverObject  = 0xECu; // CBoardObject* m_pHoverObject
constexpr size_t    kOffBoardMgrIsLock       = 0xF8u; // BOOL m_bIsLock
constexpr size_t    kOffBoardMgrIsWaitingSrv = 0xFCu; // BOOL m_bIsWaitingServer
constexpr size_t    kBoardMgrMinReadBytes    = 0x100u;
#endif

// Verified CBoardObject / CItem / CRecord offsets (RF_Online_415.bin.c)
constexpr DWORD     kVtItemObject       = 0x00A9A1CCu; // CItemObject wrapper (real CItem* at +584)
constexpr DWORD     kVtDestroyedResObj  = 0x00A99FBCu; // Destroyed CResObject (~CItemObject)
constexpr size_t    kOffWrapCItem       = 584u;        // CBoardObject + 584 -> CItem*
constexpr size_t    kOffCItemSerial     = 4u;          // CItem + 4  -> m_dwSerial (uint32_t)
constexpr size_t    kOffCItemObjType    = 12u;         // CItem + 12 -> object type (0 = normal item)
constexpr size_t    kOffCItemRecord     = 16u;         // CItem + 16 -> CRecord* (sub_404B70 / sub_41EFB0)
constexpr size_t    kOffCItemMaxSlots   = 40u;         // CItem + 40 -> max upgrade sockets (sub_465080 / sub_465220)
constexpr size_t    kOffCItemUpgCount   = 41u;         // CItem + 41 -> inserted talic count (sub_464FF0 / sub_465060)
constexpr size_t    kOffCItemTalicRecs  = 44u;         // CItem + 44 + 4*i -> talic CRecord* (sub_465220: *(DWORD*)rec - 20)
constexpr size_t    kOffRecordIndex     = 0u;          // CRecord + 0   -> m_dwIndex (sub_41E8E0)
constexpr size_t    kOffRecordKind      = 88u;         // CRecord + 88  -> client Item.edf table kind (sub_40FE40)
constexpr size_t    kOffRecordGrade     = 152u;        // CRecord + 152 -> native grade (sub_4205D0, clientKind 1..10)

constexpr uint64_t  kBagScanIntervalMs  = 250u;

// Verified bijection from RF_Online_415.bin byte_AA4560[0..36]:
//   byte_AA4560[serverTableCode] -> client Item.edf table kind (CRecord + 88).
constexpr uint8_t kServerTableToClientKind[37] = {
    0x01, // 0  Upper
    0x02, // 1  Lower
    0x03, // 2  Gauntlet
    0x04, // 3  Shoe
    0x05, // 4  Helmet
    0x07, // 5  Shield
    0x06, // 6  Weapon
    0x08, // 7  Cloak
    0x09, // 8  Ring
    0x0A, // 9  Amulet
    0x0B, // 10 Bullet
    0x0C, // 11 MakeTool
    0x0E, // 12 Bag
    0x0D, // 13 Potion
    0x00, // 14 Face
    0x12, // 15 Force
    0x0F, // 16 Battery
    0x10, // 17 Ore
    0x11, // 18 Resource
    0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B,
    0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24
};

// Inverse table: client Item.edf kind (CRecord + 88) -> ZoneServer tableCode (0..36).
constexpr uint8_t kClientKindToServerTable[37] = {
    14, 0,  1,  2,  3,  4,  6,  5,  7,  8,  9,  10, 11, 13, 12,
    16, 17, 18, 15, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29,
    30, 31, 32, 33, 34, 35, 36
};

using tGetBoard            = void* (__thiscall*)(void* pBoardMgr, int idx);
using tBoardGetItem        = void* (__thiscall*)(void* pBoard, unsigned char bag, unsigned char slot);
using tBoardMgrReturnHover = int   (__thiscall*)(void* pBoardMgr, char boardIdx, uint8_t pack, uint8_t slot, void* pHoverObj);
using tBoardMgrClearHover  = int   (__thiscall*)(void* pBoardMgr);
using tSendNetMessage      = int   (__thiscall*)(void* pNetMgr, int nChannel, unsigned char* pHdr2,
                                                 char* pPayload, int nSize, int nUnused);
using tPrintSystemMsg      = void  (__cdecl*)(const char* msg);

struct RawBagItemPod {
    uint8_t  tableCode;
    uint8_t  itemGrade;
    uint8_t  upgradeLevel;
    uint16_t itemIndex;
    uint32_t serial;
    uint32_t dwLv;
};

#ifdef SYNAPTIXCLIENT_EXPORTS
struct RawNativeDragPod {
    uint8_t       srcPack;
    uint8_t       srcSlot;
    RawBagItemPod item;
};
#endif

bool EqualsNoCaseTrimmed(const char* input, const char* target) {
    if (!input || !target) return false;
    while (*input == ' ' || *input == '\t') ++input;
    while (*input && *target) {
        const char a = (*input >= 'A' && *input <= 'Z') ? static_cast<char>(*input + 32) : *input;
        const char b = (*target >= 'A' && *target <= 'Z') ? static_cast<char>(*target + 32) : *target;
        if (a != b) return false;
        ++input;
        ++target;
    }
    if (*target != '\0') return false;
    while (*input == ' ' || *input == '\t' || *input == '\r' || *input == '\n') ++input;
    return *input == '\0';
}

// ============================================================================
// SEH-ISOLATED POD HELPERS (ZERO C++ objects with unwind inside __try)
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

uint8_t ReadLocalPlayerRaceSafe() {
    __try {
        void* const* ppAvatar = reinterpret_cast<void* const*>(kAddrAvatarPtr);
        if (SafeRead::IsBad(ppAvatar, sizeof(void*))) return 0;
        const auto* pAvatar = reinterpret_cast<const uint8_t*>(*ppAvatar);
        if (!pAvatar || SafeRead::IsBad(pAvatar + kOffAvatarRaceSex, 1)) return 0;
        const uint8_t raceSex = *(pAvatar + kOffAvatarRaceSex);
        return (raceSex <= 4u) ? static_cast<uint8_t>(raceSex / 2u) : 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool IsChatOrEditFocusedSafe() {
    __try {
        void* const* ppGui = reinterpret_cast<void* const*>(kAddrGuiMgrPtr);
        if (SafeRead::IsBad(ppGui, sizeof(void*))) return false;
        const auto* pGui = reinterpret_cast<const uint8_t*>(*ppGui);
        if (!pGui || SafeRead::IsBad(pGui + kOffGuiFocusedEdit, sizeof(uint32_t))) return false;
        return *reinterpret_cast<const uint32_t*>(pGui + kOffGuiFocusedEdit) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void PrintSystemNoticeSafe(const char* msg) {
    if (!msg || !msg[0]) return;
    __try {
        reinterpret_cast<tPrintSystemMsg>(kVaPrintSystemMsg)(msg);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SendNetPacketSafe(const char* payload, int size) {
    if (!payload || size <= 0) return false;
    __try {
        void* const* ppNetMgr = reinterpret_cast<void* const*>(kAddrNetMgrPtr);
        if (SafeRead::IsBad(ppNetMgr, sizeof(void*))) return false;
        void* pNetMgr = *ppNetMgr;
        if (!pNetMgr || SafeRead::IsBad(pNetMgr, 8)) return false;

        unsigned char hdr[2] = {PacketType0, PacketType1};
        reinterpret_cast<tSendNetMessage>(kVaSendNetMessage)(
            pNetMgr, 0, hdr, const_cast<char*>(payload), size, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool UnwrapBoardItemSafe(void* pWrapper, RawBagItemPod& out) {
    out = RawBagItemPod{};
    out.tableCode = 0xFFu;
    out.itemIndex = 0xFFFFu;
    if (!pWrapper) return false;

    __try {
        if (SafeRead::IsBad(pWrapper, 8)) return false;

        DWORD vt = *reinterpret_cast<const DWORD*>(pWrapper);
        if (vt == kVtDestroyedResObj || vt == VT_CSFITEM) return false;

        void* pCItem = pWrapper;
        if (vt == VT_BOARD_OBJECT || vt == kVtItemObject) {
            if (SafeRead::IsBad(reinterpret_cast<const uint8_t*>(pWrapper) + kOffWrapCItem, sizeof(void*))) {
                return false;
            }
            pCItem = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(pWrapper) + kOffWrapCItem);
        }
        if (!pCItem || SafeRead::IsBad(pCItem, 76)) return false;

        const DWORD itemVt = *reinterpret_cast<const DWORD*>(pCItem);
        if (itemVt == VT_CSFITEM || itemVt == kVtDestroyedResObj) return false;
        if (itemVt != VT_CITEM && itemVt != VT_CNORMAL_ITEM && itemVt != VT_CBASE_ITEM) {
            return false;
        }

        const auto* itemBytes = reinterpret_cast<const uint8_t*>(pCItem);
        if (itemBytes[kOffCItemObjType] != 0u) return false;

        const uint32_t serial = *reinterpret_cast<const uint32_t*>(itemBytes + kOffCItemSerial);
        void* pRecord = *reinterpret_cast<void* const*>(itemBytes + kOffCItemRecord);
        if (!pRecord || SafeRead::IsBad(pRecord, kOffRecordGrade + 1u)) return false;

        const auto* recBytes = reinterpret_cast<const uint8_t*>(pRecord);
        const uint32_t recIdx = *reinterpret_cast<const uint32_t*>(recBytes + kOffRecordIndex);
        if (recIdx > 0xFFFFu) return false;

        const uint8_t clientKind = recBytes[kOffRecordKind];
        const uint8_t serverTable = ModItemCollection::ClientKindToServerTable(clientKind);
        if (serverTable == 0xFFu) return false;

        uint8_t itemGrade = 0u;
        uint8_t upgradeLv = 0u;
        uint32_t dwLv     = 0u;

        // Equipment tables (client Item.edf kind 1..10): Armor, Weapon, Shield, Cloak, Ring, Amulet
        if (clientKind >= 1u && clientKind <= 10u) {
            const uint8_t rawGrade = recBytes[kOffRecordGrade];
            itemGrade = Mods::GradeVisuals::IsValidDisplayGrade(rawGrade) ? rawGrade : 0u;

            const uint8_t maxSlots = itemBytes[kOffCItemMaxSlots];
            const uint8_t upgCount = itemBytes[kOffCItemUpgCount];

            // Mirror native CItem::GetUpgradeDwLv (sub_465220 @ 0x00465220)
            if (maxSlots > 0u && maxSlots <= 7u) {
                dwLv = static_cast<uint32_t>(maxSlots) << 28u;
                uint8_t counted = 0u;
                for (uint8_t i = 0u; i < 7u; ++i) {
                    uint32_t nibble = 0xFu;
                    if (i < maxSlots && i < upgCount) {
                        void* pTalicRec = *reinterpret_cast<void* const*>(itemBytes + kOffCItemTalicRecs + 4u * i);
                        if (pTalicRec && !SafeRead::IsBad(pTalicRec, sizeof(uint32_t))) {
                            const uint32_t talicRecIdx = *reinterpret_cast<const uint32_t*>(pTalicRec);
                            if (talicRecIdx >= 20u && (talicRecIdx - 20u) <= 13u) {
                                nibble = (talicRecIdx - 20u) & 0xFu;
                                ++counted;
                            }
                        }
                    }
                    dwLv |= (nibble << (i * 4u));
                }
                upgradeLv = (upgCount <= 7u && counted == upgCount) ? upgCount : counted;
            } else if (upgCount > 0u && upgCount <= 7u) {
                // Fallback if maxSlots was not set on a non-standard upgraded item
                upgradeLv = upgCount;
            }
        }

        out.tableCode    = serverTable;
        out.itemIndex    = static_cast<uint16_t>(recIdx);
        out.serial       = serial;
        out.itemGrade    = itemGrade;
        out.upgradeLevel = upgradeLv;
        out.dwLv         = dwLv;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadBagSlotItemSafe(void* pInvenBoard, uint8_t bag, uint8_t slot, RawBagItemPod& out) {
    out = RawBagItemPod{};
    out.tableCode = 0xFFu;
    out.itemIndex = 0xFFFFu;
    if (!pInvenBoard) return false;

    void* pWrapper = nullptr;
    __try {
        auto fnGetItem = reinterpret_cast<tBoardGetItem>(RVA_BOARD_GET_ITEM);
        pWrapper = fnGetItem(pInvenBoard, bag, slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!pWrapper) return false;
    return UnwrapBoardItemSafe(pWrapper, out);
}

#ifdef SYNAPTIXCLIENT_EXPORTS
bool ReadNativeDragPodSafe(RawNativeDragPod& out) {
    out = RawNativeDragPod{};
    out.srcPack        = 0xFFu;
    out.srcSlot        = 0xFFu;
    out.item.tableCode = 0xFFu;
    out.item.itemIndex = 0xFFFFu;

    void* pHoverObj = nullptr;
    __try {
        const auto* mgr = reinterpret_cast<const uint8_t*>(ADDR_BOARD_MANAGER);
        if (SafeRead::IsBad(mgr, kBoardMgrMinReadBytes)) return false;

        const int8_t  srcBoard = *reinterpret_cast<const int8_t*>(mgr + kOffBoardMgrSrcBoard);
        const uint8_t srcPack  = *reinterpret_cast<const uint8_t*>(mgr + kOffBoardMgrSrcPack);
        const uint8_t srcSlot  = *reinterpret_cast<const uint8_t*>(mgr + kOffBoardMgrSrcSlot);
        const uint32_t isLock  = *reinterpret_cast<const uint32_t*>(mgr + kOffBoardMgrIsLock);
        const uint32_t isWait  = *reinterpret_cast<const uint32_t*>(mgr + kOffBoardMgrIsWaitingSrv);
        pHoverObj              = *reinterpret_cast<void* const*>(mgr + kOffBoardMgrHoverObject);

        if (srcBoard != 0 || srcPack >= 5u || srcSlot >= 20u) return false;
        if (isLock != 0u || isWait != 0u || !pHoverObj) return false;

        out.srcPack = srcPack;
        out.srcSlot = srcSlot;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }

    return UnwrapBoardItemSafe(pHoverObj, out.item);
}
#endif

// Cleanly returns the active native inventory drag back to its originating bag slot
// and restores cursor/board state on the main thread (NO ground drop / NO bag swap).
bool CancelNativeDragToBagSafe() {
#ifdef SYNAPTIXCLIENT_EXPORTS
    __try {
        auto* mgr = reinterpret_cast<uint8_t*>(ADDR_BOARD_MANAGER);
        if (SafeRead::IsBad(mgr, kBoardMgrMinReadBytes)) return false;

        const int8_t   srcBoard  = *reinterpret_cast<const int8_t*>(mgr + kOffBoardMgrSrcBoard);
        const uint8_t  srcPack   = *reinterpret_cast<const uint8_t*>(mgr + kOffBoardMgrSrcPack);
        const uint8_t  srcSlot   = *reinterpret_cast<const uint8_t*>(mgr + kOffBoardMgrSrcSlot);
        const uint32_t isLock    = *reinterpret_cast<const uint32_t*>(mgr + kOffBoardMgrIsLock);
        const uint32_t isWait    = *reinterpret_cast<const uint32_t*>(mgr + kOffBoardMgrIsWaitingSrv);
        void*          pHoverObj = *reinterpret_cast<void* const*>(mgr + kOffBoardMgrHoverObject);

        if (srcBoard != 0 || srcPack >= 5u || srcSlot >= 20u) return false;
        if (isLock != 0u || isWait != 0u || !pHoverObj) return false;

        reinterpret_cast<tBoardMgrReturnHover>(kVaBoardMgrReturnHover)(
            mgr, static_cast<char>(srcBoard), srcPack, srcSlot, pHoverObj);
        reinterpret_cast<tBoardMgrClearHover>(kVaBoardMgrClearHover)(mgr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    return false;
#endif
}

void* GetInventoryBoardSafe() {
    __try {
        void* pBoardMgr = reinterpret_cast<void*>(ADDR_BOARD_MANAGER);
        if (SafeRead::IsBad(pBoardMgr, 64)) return nullptr;
        void* pBoard = reinterpret_cast<tGetBoard>(RVA_GET_BOARD)(pBoardMgr, 0);
        if (!pBoard || SafeRead::IsBad(pBoard, 40)) return nullptr;
        return pBoard;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

std::string ResolveExeDirectory() {
    char buf[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return std::string();
    std::string path(buf, len);
    const size_t slash = path.find_last_of("\\/");
    if (slash == std::string::npos) return std::string();
    return path.substr(0, slash + 1);
}

bool BagSnapshotsEqual(const std::vector<UI::ItemCollectionWindow::BagItemSnapshot>& a,
                       const std::vector<UI::ItemCollectionWindow::BagItemSnapshot>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].bagSlot      != b[i].bagSlot      ||
            a[i].tableCode    != b[i].tableCode    ||
            a[i].itemIndex    != b[i].itemIndex    ||
            a[i].itemSerial   != b[i].itemSerial   ||
            a[i].dwLv         != b[i].dwLv         ||
            a[i].upgradeLevel != b[i].upgradeLevel ||
            a[i].itemGrade    != b[i].itemGrade    ||
            a[i].isLocked     != b[i].isLocked) {
            return false;
        }
    }
    return true;
}

} // namespace

ModItemCollection& ModItemCollection::Get() {
    static ModItemCollection instance;
    return instance;
}

bool ModItemCollection::IsCollectionChatCommand(const char* line) {
    return EqualsNoCaseTrimmed(line, "/collection") ||
           EqualsNoCaseTrimmed(line, "/col");
}

uint8_t ModItemCollection::ClientKindToServerTable(uint8_t clientKind) {
    return (clientKind < 37u) ? kClientKindToServerTable[clientKind] : 0xFFu;
}

uint8_t ModItemCollection::ServerTableToClientKind(uint8_t serverTable) {
    return (serverTable < 37u) ? kServerTableToClientKind[serverTable] : 0xFFu;
}

uint32_t ModItemCollection::GetCatalogCrc32() const {
    return m_cachedCatalogCrc.load(std::memory_order_relaxed);
}

void ModItemCollection::PopulateGradePalette() {
    for (uint8_t g = 0; g < 12u; ++g) {
        m_state.gradePaletteArgb[g] = static_cast<uint32_t>(Mods::GradeVisuals::GetGradeColor(g));
    }
}

void ModItemCollection::LoadLocalFallbackCatalog() {
    const std::string exeDir = ResolveExeDirectory();
    const std::string candidates[3] = {
        "Synaptix/Data/ItemCollection.bin",
        "Synaptix\\Data\\ItemCollection.bin",
        exeDir.empty() ? std::string() : (exeDir + "Synaptix\\Data\\ItemCollection.bin")
    };

    std::string err;
    for (const auto& path : candidates) {
        if (path.empty()) continue;
        if (m_catalog.LoadFromFile(path, &err)) {
            m_state.catalog = &m_catalog;
            m_cachedCatalogCrc.store(m_catalog.Crc32(), std::memory_order_relaxed);
            ++m_state.catalogGeneration;
            Core::Log("[ItemCollection] Loaded local catalog fallback '%s' (%u entries, crc=0x%08X).",
                      path.c_str(),
                      static_cast<unsigned>(m_catalog.Entries().size()),
                      m_catalog.Crc32());
            return;
        }
    }
    Core::Log("[ItemCollection] Local catalog fallback not present yet (awaiting TCP 1301 sync).");
}

void ModItemCollection::Init() {
    m_state = UI::ItemCollectionWindow::State{};
    m_syncRequested = false;
    m_lastGameState = 0;
    m_serverSyncBaseUtc = 0;
    m_serverSyncBaseMs  = 0;
    m_lastBagScanMs     = 0;
    m_lastFrameMs       = 0;
    m_swallowNextJChar.store(false, std::memory_order_relaxed);
    m_swallowNextJKeyUp.store(false, std::memory_order_relaxed);
    m_swallowNextEscKeyUp.store(false, std::memory_order_relaxed);

    PopulateGradePalette();
    LoadLocalFallbackCatalog();
    RefreshNpcButtonRegistration();
}

void ModItemCollection::Shutdown() {
    UnregisterNpcButton();
    ResetSessionState();
    m_catalog.Clear();
    m_state.catalog = nullptr;
    m_cachedCatalogCrc.store(0u, std::memory_order_relaxed);
}

void ModItemCollection::SetEnabled(bool enabled) {
    IClientMod::SetEnabled(enabled);
    if (!enabled) {
        UnregisterNpcButton();
        Close();
    } else {
        RefreshNpcButtonRegistration();
    }
}

void ModItemCollection::RefreshNpcButtonRegistration() {
    const bool shouldRegister = IsEnabled() && m_state.policy.enabled && m_state.policy.enableNpcButton;
    if (shouldRegister && !m_npcButtonRegistered) {
        const bool ok = Hooks::NpcButtonHook::RegisterHandler(
            Hooks::NpcButtonHook::ButtonIdItemCollection,
            [this](const Hooks::NpcButtonHook::NpcButtonContext& /*ctx*/) -> bool {
                if (!IsEnabled() || !m_state.policy.enabled || !m_state.policy.enableNpcButton) {
                    return false;
                }
                Open();
                return true;
            });
        m_npcButtonRegistered = ok;
    } else if (!shouldRegister && m_npcButtonRegistered) {
        UnregisterNpcButton();
    }
}

void ModItemCollection::UnregisterNpcButton() {
    if (!m_npcButtonRegistered) return;
    Hooks::NpcButtonHook::UnregisterHandler(Hooks::NpcButtonHook::ButtonIdItemCollection);
    m_npcButtonRegistered = false;
}

void ModItemCollection::ApplyPendingCatalogIfAny() {
    std::vector<uint8_t> staged;
    {
        std::lock_guard<std::mutex> lk(m_pendingCatalogMutex);
        if (!m_hasPendingCatalog) return;
        staged.swap(m_pendingCatalogPayload);
        m_hasPendingCatalog = false;
    }

    if (staged.empty()) return;

    std::string err;
    if (m_catalog.LoadFromMemory(staged.data(), staged.size(), &err)) {
        m_state.catalog = &m_catalog;
        m_cachedCatalogCrc.store(m_catalog.Crc32(), std::memory_order_relaxed);
        ++m_state.catalogGeneration;
        Core::Log("[ItemCollection] Applied server catalog sync (%u entries, crc=0x%08X).",
                  static_cast<unsigned>(m_catalog.Entries().size()),
                  m_catalog.Crc32());
    } else {
        Core::Log("[ItemCollection] Rejected server catalog payload: %s", err.c_str());
    }
}

void ModItemCollection::Open() {
    if (!IsEnabled()) return;
    if (!m_state.policy.enabled) {
        PrintSystemNoticeSafe("Item Collection is currently disabled.");
        return;
    }
    if (ReadNativeGameStateSafe() != 20) return;

    ApplyPendingCatalogIfAny();
    m_state.playerRace = ReadLocalPlayerRaceSafe();
    m_state.open = true;
    ScanLocalBags(true);
    if (!m_syncRequested) {
        RequestSync();
    }
}

void ModItemCollection::Close() {
    m_state.open = false;
    m_state.confirmModal.active = false;
    m_state.confirmModal.pinnedFromDrag = false;
    m_state.drag = UI::ItemCollectionWindow::NativeDragSnapshot{};
    m_state.frameDropTargets.clear();
    m_state.hasLastWindowRect = false;
}

void ModItemCollection::Toggle() {
    if (m_state.open) {
        Close();
    } else {
        Open();
    }
}

void ModItemCollection::OnWorldEntered() {
    m_syncRequested = false;
    m_state.registerInFlight = false;
    m_state.confirmModal.active = false;
    m_state.confirmModal.pinnedFromDrag = false;
    m_state.drag = UI::ItemCollectionWindow::NativeDragSnapshot{};
    m_state.frameDropTargets.clear();
    m_state.playerRace = ReadLocalPlayerRaceSafe();
    if (IsEnabled()) {
        RequestSync();
    }
}

void ModItemCollection::ResetSessionState() {
    m_state.open                 = false;
    m_state.syncing              = false;
    m_state.registerInFlight     = false;
    m_state.confirmModal.active  = false;
    m_state.confirmModal.pinnedFromDrag = false;
    m_state.drag                 = UI::ItemCollectionWindow::NativeDragSnapshot{};
    m_state.frameDropTargets.clear();
    m_state.hasLastWindowRect    = false;
    m_state.hasServerStats       = false;
    m_state.serverCompletedCount = 0;
    m_state.serverNowUtc         = 0;
    m_state.progress.clear();
    m_state.serverStats.clear();
    m_state.bagItems.clear();
    m_state.noticeTone = UI::ItemCollectionWindow::NoticeTone::None;
    m_state.noticeText.clear();
    ++m_state.progressGeneration;
    ++m_state.bagGeneration;

    m_syncRequested     = false;
    m_serverSyncBaseUtc = 0;
    m_serverSyncBaseMs  = 0;
    m_lastBagScanMs     = 0;
}

void ModItemCollection::RequestSync() {
    SyncRequest req{};
    req.subOpcode = static_cast<uint8_t>(SubOpcode::C2S_SyncReq);
    if (SendNetPacketSafe(reinterpret_cast<const char*>(&req), static_cast<int>(sizeof(req)))) {
        m_syncRequested = true;
        m_state.syncing = true;
    }
}

void ModItemCollection::SendRegisterRequest(uint16_t collectionIdx, uint8_t slotIdx,
                                            uint8_t bagSlot, uint16_t itemSerial) {
    if (m_state.registerInFlight) return;
    RegisterItemRequest req{};
    req.subOpcode     = static_cast<uint8_t>(SubOpcode::C2S_RegisterItemReq);
    req.collectionIdx = collectionIdx;
    req.slotIdx       = slotIdx;
    req.bagSlot       = bagSlot;
    req.itemSerial    = itemSerial;
    req.flags         = 0;

    if (SendNetPacketSafe(reinterpret_cast<const char*>(&req), static_cast<int>(sizeof(req)))) {
        m_state.registerInFlight = true;
    } else {
        SetNotice(UI::ItemCollectionWindow::NoticeTone::Error, "Network manager unavailable.");
    }
}

void ModItemCollection::ScanLocalBags(bool forceBumpGen) {
    void* pInvenBoard = GetInventoryBoardSafe();
    std::vector<UI::ItemCollectionWindow::BagItemSnapshot> next;
    next.reserve(100);

    if (pInvenBoard) {
        const auto& itemLock = ModItemLock::Get();
        for (uint8_t bag = 0u; bag < 5u; ++bag) {
            for (uint8_t slot = 0u; slot < 20u; ++slot) {
                RawBagItemPod raw{};
                if (!ReadBagSlotItemSafe(pInvenBoard, bag, slot, raw)) continue;

                const uint8_t flatSlot = static_cast<uint8_t>(bag * 20u + slot);
                uint32_t remainSec = 0u;
                const bool locked =
                    itemLock.IsSlotLocked(0u, flatSlot) ||
                    itemLock.IsSerialLocked(raw.serial) ||
                    itemLock.IsSlotUnlocking(0u, flatSlot, remainSec) ||
                    itemLock.IsSerialUnlocking(raw.serial, remainSec);

                UI::ItemCollectionWindow::BagItemSnapshot snap{};
                snap.bagSlot      = flatSlot;
                snap.tableCode    = raw.tableCode;
                snap.itemIndex    = raw.itemIndex;
                snap.itemSerial   = static_cast<uint16_t>(raw.serial & 0xFFFFu);
                snap.fullSerial   = raw.serial;
                snap.dwLv         = raw.dwLv;
                snap.upgradeLevel = raw.upgradeLevel;
                snap.itemGrade    = raw.itemGrade;
                snap.isLocked     = locked;
                next.push_back(snap);
            }
        }
    }

    if (forceBumpGen || !BagSnapshotsEqual(m_state.bagItems, next)) {
        m_state.bagItems.swap(next);
        ++m_state.bagGeneration;
    }
    m_lastBagScanMs = GetTickCount64();
}

void ModItemCollection::PollNativeDragPayload() {
#ifdef SYNAPTIXCLIENT_EXPORTS
    RawNativeDragPod raw{};
    if (!ReadNativeDragPodSafe(raw)) {
        if (m_state.drag.active) {
            m_state.drag = UI::ItemCollectionWindow::NativeDragSnapshot{};
        }
        return;
    }

    const uint8_t flatSlot = static_cast<uint8_t>(raw.srcPack * 20u + raw.srcSlot);
    const auto& itemLock = ModItemLock::Get();
    uint32_t remainSec = 0u;
    const bool locked =
        itemLock.IsSlotLocked(0u, flatSlot) ||
        itemLock.IsSerialLocked(raw.item.serial) ||
        itemLock.IsSlotUnlocking(0u, flatSlot, remainSec) ||
        itemLock.IsSerialUnlocking(raw.item.serial, remainSec);

    UI::ItemCollectionWindow::NativeDragSnapshot snap{};
    snap.active       = true;
    snap.bagSlot      = flatSlot;
    snap.srcPack      = raw.srcPack;
    snap.srcSlot      = raw.srcSlot;
    snap.tableCode    = raw.item.tableCode;
    snap.itemIndex    = raw.item.itemIndex;
    snap.itemSerial   = raw.item.serial;
    snap.dwLv         = raw.item.dwLv;
    snap.upgradeLevel = raw.item.upgradeLevel;
    snap.itemGrade    = raw.item.itemGrade;
    snap.isLocked     = locked;

    // Resolve friendly name from catalog if available (keep previous name if same item to avoid scans)
    if (m_state.drag.active &&
        m_state.drag.tableCode == snap.tableCode &&
        m_state.drag.itemIndex == snap.itemIndex &&
        !m_state.drag.itemName.empty()) {
        snap.itemName = m_state.drag.itemName;
    } else if (m_state.catalog && m_state.catalog->IsLoaded()) {
        for (const auto& entry : m_state.catalog->Entries()) {
            for (uint8_t s = 0; s < entry.slotCount; ++s) {
                if (entry.slots[s].tableCode == snap.tableCode &&
                    entry.slots[s].itemIndex == snap.itemIndex) {
                    snap.itemName = entry.slots[s].itemName;
                    break;
                }
            }
            if (!snap.itemName.empty()) break;
        }
    }

    m_state.drag = std::move(snap);
#endif
}

void ModItemCollection::OpenConfirmModalFromDrag(
    const UI::ItemCollectionWindow::SlotDropTarget& target,
    const UI::ItemCollectionWindow::NativeDragSnapshot& drag) {
    const auto* entry = m_state.catalog ? m_state.catalog->FindByIndex(target.collectionIdx) : nullptr;
    if (!entry || target.slotIdx >= entry->slotCount) return;
    const auto& slot = entry->slots[target.slotIdx];

    UI::ItemCollectionWindow::ConfirmModalState modal{};
    modal.active           = true;
    modal.pinnedFromDrag   = true;
    modal.collectionIdx    = entry->collectionIdx;
    modal.slotIdx          = target.slotIdx;
    modal.candidateIndex   = 0;
    modal.bagSlot          = drag.bagSlot;
    modal.itemSerial       = static_cast<uint16_t>(drag.itemSerial & 0xFFFFu);
    modal.itemUpgradeLevel = drag.upgradeLevel;
    modal.itemGrade        = (drag.itemGrade > 0u) ? drag.itemGrade : slot.itemGrade;
    modal.itemLocked       = drag.isLocked;
    modal.collectionName   = entry->name;
    modal.itemName         = !slot.itemName.empty() ? slot.itemName : drag.itemName;

    m_state.selectedCollection = entry->collectionIdx;
    m_state.confirmModal       = std::move(modal);
}

bool ModItemCollection::HandleDragDropRelease(float cursorX, float cursorY) {
    if (!m_state.open || m_state.confirmModal.active || !m_state.drag.active) {
        return false;
    }

    const auto* target = UI::ItemCollectionWindow::FindDropTargetAtPoint(m_state, cursorX, cursorY);
    if (target) {
        const auto dragCopy = m_state.drag;
        const bool canAccept =
            (target->eligibility == UI::ItemCollectionWindow::DragDropEligibility::Eligible) &&
            target->raceAllowed && !target->collectionCompleted;

        CancelNativeDragToBagSafe();
        m_state.drag = UI::ItemCollectionWindow::NativeDragSnapshot{};

        if (canAccept) {
            ScanLocalBags(true);
            OpenConfirmModalFromDrag(*target, dragCopy);
        } else {
            const char* reason = "Item cannot be registered in this slot.";
            if (!target->raceAllowed) {
                reason = "This collection is restricted to another race.";
            } else if (target->collectionCompleted) {
                reason = "This collection is already completed.";
            } else if (!target->reason.empty()) {
                reason = target->reason.c_str();
            }
            SetNotice(UI::ItemCollectionWindow::NoticeTone::Warning, reason, 4.0f);
        }
        return true;
    }

    // If released over the ItemCollection window background (not on a slot),
    // cleanly return the item to its bag slot instead of triggering native world-drop.
    if (m_state.hasLastWindowRect &&
        cursorX >= m_state.lastWindowMin.x && cursorX <= m_state.lastWindowMax.x &&
        cursorY >= m_state.lastWindowMin.y && cursorY <= m_state.lastWindowMax.y) {
        CancelNativeDragToBagSafe();
        m_state.drag = UI::ItemCollectionWindow::NativeDragSnapshot{};
        return true;
    }

    return false;
}

void ModItemCollection::Update(int gameState) {
    ApplyPendingCatalogIfAny();

    if (gameState != 20) {
        if (m_lastGameState == 20 || m_state.open || !m_state.progress.empty() || m_syncRequested) {
            ResetSessionState();
        }
        m_lastGameState = gameState;
        return;
    }

    m_lastGameState = gameState;
    if (!IsEnabled()) return;

    m_state.playerRace = ReadLocalPlayerRaceSafe();

    const uint64_t nowMs = GetTickCount64();
    if (m_serverSyncBaseUtc != 0u && nowMs >= m_serverSyncBaseMs) {
        m_state.serverNowUtc = m_serverSyncBaseUtc + static_cast<uint32_t>((nowMs - m_serverSyncBaseMs) / 1000u);
    }

    // Request initial sync automatically upon entering game world
    if (!m_syncRequested) {
        RequestSync();
    }

    // Refresh inventory snapshot periodically while UI is open
    if (m_state.open && (m_lastBagScanMs == 0u || (nowMs - m_lastBagScanMs) >= kBagScanIntervalMs)) {
        ScanLocalBags(false);
    }
}

void ModItemCollection::Render(int gameState) {
    if (!IsEnabled() || gameState != 20 || !m_state.open) return;

    ApplyPendingCatalogIfAny();
    PollNativeDragPayload();

    const uint64_t nowMs = GetTickCount64();
    const float dtSec = (m_lastFrameMs != 0u && nowMs >= m_lastFrameMs)
        ? static_cast<float>(nowMs - m_lastFrameMs) * 0.001f
        : 0.016f;
    m_lastFrameMs = nowMs;

    UI::ItemCollectionWindow::Actions actions{};
    actions.onRegister = [this](uint16_t collectionIdx, uint8_t slotIdx,
                                uint8_t bagSlot, uint16_t itemSerial) {
        SendRegisterRequest(collectionIdx, slotIdx, bagSlot, itemSerial);
    };
    actions.onRefresh = [this]() {
        ScanLocalBags(true);
        RequestSync();
    };
    actions.onClose = [this]() {
        Close();
    };

    UI::ItemCollectionWindow::Render(m_state, actions, dtSec, nowMs);
}

void ModItemCollection::OnCatalogPayload(const char* data, int size) {
    if (!data || size <= 0) return;

    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    const size_t uSize = static_cast<size_t>(size);

    // Support raw SYIC binary payload directly (if caller already stripped TcpCatalogReplyHeader)
    if (uSize >= sizeof(::ItemCollection::CatalogHeaderDisk) &&
        std::memcmp(bytes, ::ItemCollection::kCatalogMagic, 4) == 0) {
        if (uSize > MaxCatalogFrameBytes) return;
        std::lock_guard<std::mutex> lk(m_pendingCatalogMutex);
        m_pendingCatalogPayload.assign(bytes, bytes + uSize);
        m_hasPendingCatalog = true;
        return;
    }

    // Standard TCP 10005 TcpCatalogReplyHeader + payload framing
    if (uSize < sizeof(TcpCatalogReplyHeader)) return;
    TcpCatalogReplyHeader hdr{};
    std::memcpy(&hdr, bytes, sizeof(hdr));
    if (hdr.version != CatalogWireVersion) return;

    const auto status = static_cast<CatalogReplyStatus>(hdr.status);
    if (status == CatalogReplyStatus::Disabled || status == CatalogReplyStatus::UpToDate) {
        return;
    }
    if (status != CatalogReplyStatus::FullPayload) return;
    if (hdr.payloadBytes == 0u || hdr.payloadBytes > MaxCatalogFrameBytes) return;
    if (uSize < sizeof(TcpCatalogReplyHeader) + static_cast<size_t>(hdr.payloadBytes)) return;

    const uint8_t* payload = bytes + sizeof(TcpCatalogReplyHeader);
    std::lock_guard<std::mutex> lk(m_pendingCatalogMutex);
    m_pendingCatalogPayload.assign(payload, payload + hdr.payloadBytes);
    m_hasPendingCatalog = true;
}

void ModItemCollection::OnPacket(unsigned short opcode, const char* data, int size) {
    // 1. TCP 10005 read-only catalog reply (opcode 1301)
    if (opcode == TcpOpcodeCatalogReply) {
        OnCatalogPayload(data, size);
        return;
    }

    // 2. Native world-entry / session-teardown packets (if routed by central packet hook)
    constexpr unsigned short kOpcodeNewPosStart = static_cast<unsigned short>((2u << 8u) | 3u);  // [3, 2]
    constexpr unsigned short kOpcodeMoveLobby   = static_cast<unsigned short>((7u << 8u) | 1u);  // [1, 7]
    constexpr unsigned short kOpcodeBaseDl      = static_cast<unsigned short>((4u << 8u) | 3u);  // [3, 4]
    constexpr unsigned short kOpcodeExitWorld   = static_cast<unsigned short>((42u << 8u) | 3u); // [3, 42]

    if (opcode == kOpcodeNewPosStart) {
        if (data && size > 0 && (data[0] == 0 || data[0] == 9)) {
            OnWorldEntered();
        }
        return;
    }
    if (opcode == kOpcodeMoveLobby || opcode == kOpcodeBaseDl || opcode == kOpcodeExitWorld) {
        ResetSessionState();
        return;
    }

    // 3. Native game-socket S2C [85, 18] (MessageType == 0x1255)
    if (opcode != MessageType) return;
    if (!data || size < 1) return;

    const auto subOp = static_cast<SubOpcode>(static_cast<uint8_t>(data[0]));
    switch (subOp) {
        case SubOpcode::S2C_FullSyncChunk:
            HandleFullSyncChunk(data, size);
            break;
        case SubOpcode::S2C_RegisterResult:
            HandleRegisterResult(data, size);
            break;
        case SubOpcode::S2C_StatsSnapshot:
            HandleStatsSnapshot(data, size);
            break;
        case SubOpcode::S2C_ExpiryNotify:
            HandleExpiryNotify(data, size);
            break;
        case SubOpcode::S2C_ConfigPolicy:
            HandleConfigPolicy(data, size);
            break;
        default:
            break;
    }
}

void ModItemCollection::HandleFullSyncChunk(const char* data, int size) {
    if (size < static_cast<int>(sizeof(FullSyncChunkHeader))) return;
    FullSyncChunkHeader hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));
    if (hdr.entryCount > MaxSyncEntriesPerChunk) return;

    const size_t required = sizeof(FullSyncChunkHeader) +
                            static_cast<size_t>(hdr.entryCount) * sizeof(ProgressEntry);
    if (static_cast<size_t>(size) < required) return;

    if ((hdr.flags & SyncFlagResetState) != 0 || hdr.chunkIndex == 0u) {
        m_state.progress.clear();
    }

    const char* cursor = data + sizeof(FullSyncChunkHeader);
    for (uint16_t i = 0; i < hdr.entryCount; ++i) {
        ProgressEntry src{};
        std::memcpy(&src, cursor + static_cast<size_t>(i) * sizeof(ProgressEntry), sizeof(src));
        UI::ItemCollectionWindow::CollectionProgress dst{};
        dst.slotMask       = src.slotMask;
        dst.stateFlags     = src.stateFlags;
        dst.completedAtUtc = src.completedAtUtc;
        dst.expiresAtUtc   = src.expiresAtUtc;
        m_state.progress[src.collectionIdx] = dst;
    }

    if (hdr.serverNowUtc != 0u) {
        m_serverSyncBaseUtc  = hdr.serverNowUtc;
        m_serverSyncBaseMs   = GetTickCount64();
        m_state.serverNowUtc = hdr.serverNowUtc;
    }

    if ((hdr.flags & SyncFlagFinalChunk) != 0 || (hdr.totalChunks > 0u && (hdr.chunkIndex + 1u) >= hdr.totalChunks)) {
        m_state.syncing = false;
    }
    ++m_state.progressGeneration;
}

void ModItemCollection::HandleRegisterResult(const char* data, int size) {
    if (size < static_cast<int>(sizeof(RegisterResultPacket))) return;
    RegisterResultPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));

    m_state.registerInFlight            = false;
    m_state.confirmModal.active         = false;
    m_state.confirmModal.pinnedFromDrag = false;

    const auto res = static_cast<RegisterResult>(pkt.result);
    if (res == RegisterResult::Ok) {
        auto& prog = m_state.progress[pkt.collectionIdx];
        prog.slotMask = pkt.newSlotMask;
        if (pkt.completed != 0u) {
            prog.stateFlags |= ProgressFlagCompleted;
            prog.stateFlags &= static_cast<uint8_t>(~ProgressFlagExpired);
            prog.completedAtUtc = m_state.serverNowUtc;
            prog.expiresAtUtc   = pkt.expiresAtUtc;
        }
        if (pkt.rewardGranted != 0u) {
            prog.stateFlags |= ProgressFlagRewardClaimed;
        }
        ++m_state.progressGeneration;

        const char* noticeMsg = (pkt.completed != 0u)
            ? (pkt.rewardGranted != 0u
                   ? "Collection completed! Completion item reward delivered."
                   : "Collection completed! Permanent stat bonuses updated.")
            : ResultMessage(res);
        SetNotice(UI::ItemCollectionWindow::NoticeTone::Success, noticeMsg, 4.5f);
        PrintSystemNoticeSafe(noticeMsg);
    } else {
        const char* errMsg = ResultMessage(res);
        const auto tone = (res == RegisterResult::ItemLocked || res == RegisterResult::BagFullForReward)
            ? UI::ItemCollectionWindow::NoticeTone::Warning
            : UI::ItemCollectionWindow::NoticeTone::Error;
        SetNotice(tone, errMsg, 5.0f);
        PrintSystemNoticeSafe(errMsg);
    }

    ScanLocalBags(true);
}

void ModItemCollection::HandleStatsSnapshot(const char* data, int size) {
    if (size < static_cast<int>(sizeof(StatsSnapshotHeader))) return;
    StatsSnapshotHeader hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));
    if (hdr.entryCount > MaxStatSnapshotEntries) return;

    const size_t required = sizeof(StatsSnapshotHeader) +
                            static_cast<size_t>(hdr.entryCount) * sizeof(StatTotalEntry);
    if (static_cast<size_t>(size) < required) return;

    m_state.serverStats.clear();
    m_state.serverStats.reserve(hdr.entryCount);
    const char* cursor = data + sizeof(StatsSnapshotHeader);
    for (uint8_t i = 0; i < hdr.entryCount; ++i) {
        StatTotalEntry src{};
        std::memcpy(&src, cursor + static_cast<size_t>(i) * sizeof(StatTotalEntry), sizeof(src));
        m_state.serverStats.push_back(UI::ItemCollectionWindow::StatBonusRow{src.effCode, src.valueNative});
    }
    std::sort(m_state.serverStats.begin(), m_state.serverStats.end(),
              [](const UI::ItemCollectionWindow::StatBonusRow& a,
                 const UI::ItemCollectionWindow::StatBonusRow& b) {
                  return a.effCode < b.effCode;
              });
    m_state.serverCompletedCount = hdr.completedCount;
    m_state.hasServerStats       = true;
}

void ModItemCollection::HandleExpiryNotify(const char* data, int size) {
    if (size < static_cast<int>(sizeof(ExpiryNotifyPacket))) return;
    ExpiryNotifyPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));

    auto it = m_state.progress.find(pkt.collectionIdx);
    if (it != m_state.progress.end()) {
        it->second.stateFlags |= ProgressFlagExpired;
        ++m_state.progressGeneration;
    }
    if (pkt.serverNowUtc != 0u) {
        m_serverSyncBaseUtc  = pkt.serverNowUtc;
        m_serverSyncBaseMs   = GetTickCount64();
        m_state.serverNowUtc = pkt.serverNowUtc;
    }

    const auto* entry = m_catalog.IsLoaded() ? m_catalog.FindByIndex(pkt.collectionIdx) : nullptr;
    char buf[160] = {};
    if (entry) {
        std::snprintf(buf, sizeof(buf), "Timed collection expired: %s", entry->name.c_str());
    } else {
        std::snprintf(buf, sizeof(buf), "Timed collection #%u expired.", static_cast<unsigned>(pkt.collectionIdx));
    }
    SetNotice(UI::ItemCollectionWindow::NoticeTone::Warning, buf, 5.0f);
    PrintSystemNoticeSafe(buf);
}

void ModItemCollection::HandleConfigPolicy(const char* data, int size) {
    if (size < static_cast<int>(sizeof(ConfigPolicyPacket))) return;
    ConfigPolicyPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));

    m_state.policy.enabled              = (pkt.enabled != 0u);
    m_state.policy.requireExactUpgrade  = (pkt.requireExactUpgrade != 0u);
    m_state.policy.allowHigherUpgrade   = (pkt.allowHigherUpgrade != 0u);
    m_state.policy.allowInactiveRows    = (pkt.allowInactiveRows != 0u);
    m_state.policy.allowMismatch0002500 = (pkt.allowMismatch0002500 != 0u);
    m_state.policy.enableNpcButton      = (pkt.enableNpcButton != 0u);
    m_state.policy.scopeMode            = pkt.scopeMode;

    ++m_state.progressGeneration;
    RefreshNpcButtonRegistration();

    if (!m_state.policy.enabled && m_state.open) {
        Close();
    }
}

void ModItemCollection::SetNotice(UI::ItemCollectionWindow::NoticeTone tone,
                                  const char* msg, float durationSec) {
    m_state.noticeTone   = tone;
    m_state.noticeText   = msg ? msg : "";
    m_state.noticeExpire = m_state.clockSec + durationSec;
}

bool ModItemCollection::HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (!IsEnabled()) return false;

    // Swallow matching WM_CHAR / WM_KEYUP after Ctrl+J toggle
    if (uMsg == WM_CHAR && m_swallowNextJChar.exchange(false, std::memory_order_acq_rel)) {
        if (wParam == 0x0Au || wParam == 'j' || wParam == 'J') {
            return true;
        }
    }
    if (uMsg == WM_KEYUP && wParam == 'J' && m_swallowNextJKeyUp.exchange(false, std::memory_order_acq_rel)) {
        return true;
    }
    if (uMsg == WM_KEYUP && wParam == VK_ESCAPE && m_swallowNextEscKeyUp.exchange(false, std::memory_order_acq_rel)) {
        return true;
    }

    // Native Inventory Drag-and-Drop release interception (WM_LBUTTONUP)
    if (uMsg == WM_LBUTTONUP && m_state.open && !m_state.confirmModal.active) {
        PollNativeDragPayload();
        if (m_state.drag.active) {
            const float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            const float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            if (HandleDragDropRelease(mx, my)) {
                return true;
            }
        }
    }

    // ESC closes confirmation modal first, then closes the Item Collection window
    if (uMsg == WM_KEYDOWN && wParam == VK_ESCAPE && m_state.open) {
        if (m_state.confirmModal.active) {
            m_state.confirmModal.active = false;
            m_state.confirmModal.pinnedFromDrag = false;
        } else {
            Close();
        }
        m_swallowNextEscKeyUp.store(true, std::memory_order_release);
        return true;
    }

    // Ctrl+J toggle (gated on foreground window, gameState == 20, and chat/edit/ImGui text unfocused)
    if (uMsg == WM_KEYDOWN && wParam == 'J') {
        if ((lParam & (1 << 30)) != 0) return false; // Ignore key auto-repeat

        const bool ctrlHeld  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool altHeld   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        const bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        if (!ctrlHeld || altHeld || shiftHeld) return false;

        if (GetForegroundWindow() != hWnd) return false;
        if (ReadNativeGameStateSafe() != 20) return false;
        if (IsChatOrEditFocusedSafe()) return false;
        if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput) return false;

        Toggle();
        m_swallowNextJChar.store(true, std::memory_order_release);
        m_swallowNextJKeyUp.store(true, std::memory_order_release);
        return true;
    }

    return false;
}

bool ModItemCollection::HandleChatCommand(const char* line) {
    if (!IsEnabled()) return false;
    if (!IsCollectionChatCommand(line)) return false;

    if (!m_state.policy.enabled) {
        PrintSystemNoticeSafe("Item Collection is currently disabled.");
        return true;
    }
    Open();
    return true;
}

} // namespace Mods
