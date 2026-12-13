#include "mods/ItemLock.h"
#include "mods/MountSystem.h"
#include "protocol/ItemLockProtocol.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "addresses/RVA.h"
#include "net/Network.h"
#include <sql.h>
#include <sqlext.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace Mods {
namespace ItemLock {

#pragma pack(push, 1)

struct WireMsgHeader {
    uint16_t m_wSize;
    uint8_t  m_byType[2];
};
static_assert(sizeof(WireMsgHeader) == 4, "WireMsgHeader size must be 4");

// Native ZoneServer wire structures (verified against ZoneServer_Regular_1_0_x64)
struct _STORAGE_POS_INDIV {
    uint8_t  byStorageCode;
    uint16_t wItemSerial;
    uint8_t  byNum;
};
static_assert(sizeof(_STORAGE_POS_INDIV) == 4, "_STORAGE_POS_INDIV size must be 4");

struct _CHRID {
    uint8_t  byID;
    uint16_t wIndex;
    uint32_t dwSerial;
};
static_assert(sizeof(_CHRID) == 7, "_CHRID size must be 7");

// [7, 5] ThrowStorageRequest
struct _throw_storage_request_clzo {
    _STORAGE_POS_INDIV Item;
};
static_assert(sizeof(_throw_storage_request_clzo) == 4, "_throw_storage_request_clzo size must be 4");

// [7, 7] UsePotionRequest
struct _use_potion_request_clzo {
    _CHRID idDst;
    _STORAGE_POS_INDIV Item;
};
static_assert(sizeof(_use_potion_request_clzo) == 11, "_use_potion_request_clzo size must be 11");

// [7, 15] MakeItemRequest
struct _make_item_request_clzo {
    _STORAGE_POS_INDIV ipMakeTool;
    uint16_t wManualIndex;
    uint8_t  byMaterialNum;
    _STORAGE_POS_INDIV ipMaterials[100];
};
static_assert(offsetof(_make_item_request_clzo, ipMaterials) == 7, "_make_item_request_clzo header size must be 7");

// [7, 17] UpgradeItemRequest
struct _upgrade_item_request_clzo {
    _STORAGE_POS_INDIV m_posUpgItem;
    _STORAGE_POS_INDIV m_posTalik;
    _STORAGE_POS_INDIV m_posToolItem;
    uint8_t  byJewelNum;
    _STORAGE_POS_INDIV m_posUpgJewel[4];
};
static_assert(offsetof(_upgrade_item_request_clzo, m_posUpgJewel) == 13, "_upgrade_item_request_clzo header size must be 13");

// [7, 19] DownGradeItemRequest
struct _downgrade_item_request_clzo {
    _STORAGE_POS_INDIV m_posUpgItem;
    _STORAGE_POS_INDIV m_posTalik;
    _STORAGE_POS_INDIV m_posToolItem;
};
static_assert(sizeof(_downgrade_item_request_clzo) == 12, "_downgrade_item_request_clzo size must be 12");

// [7, 21] AddBagRequest
struct _add_bag_request_clzo {
    uint16_t wBagItemSerial;
};
static_assert(sizeof(_add_bag_request_clzo) == 2, "_add_bag_request_clzo size must be 2");

// [7, 26] UseRecoverLossExpItemRequest
struct _use_recover_lossexp_item_request_clzo {
    uint16_t wItemSerial;
};
static_assert(sizeof(_use_recover_lossexp_item_request_clzo) == 2, "_use_recover_lossexp_item_request_clzo size must be 2");

// [7, 28] CombineItemRequest
struct _combine_item_request_clzo {
    uint16_t wManualIndex;
    uint16_t wOverlapItemSerial;
    uint8_t  byMaterialNum;
    _STORAGE_POS_INDIV ipMaterials[100];
};
static_assert(offsetof(_combine_item_request_clzo, ipMaterials) == 5, "_combine_item_request_clzo header size must be 5");

// [7, 30] ExchangeItemRequest
struct _exchange_item_request_clzo {
    uint16_t wManualIndex;
    uint16_t wItemSerial;
};
static_assert(sizeof(_exchange_item_request_clzo) == 4, "_exchange_item_request_clzo size must be 4");

// [7, 32] CombineExItemRequest
struct _combine_ex_item_request_clzo {
    struct _list {
        uint8_t  byStorageCode;
        uint16_t wItemSerial;
        uint8_t  byAmount;
    };
    uint32_t wManualIndex;
    uint8_t  byCombineSlotNum;
    _list    iCombineSlot[5];
    int32_t  bUseNpcLink;
    int64_t  clientTimeSerial;
};
static_assert(offsetof(_combine_ex_item_request_clzo, iCombineSlot) == 5, "_combine_ex_item_request_clzo header size must be 5");
static_assert(sizeof(_combine_ex_item_request_clzo) == 37, "_combine_ex_item_request_clzo size must be 37");

// [7, 35] CombineExItemAcceptRequest
struct _combine_ex_item_accept_request_clzo {
    uint8_t  byDlgType;
    uint32_t dwCheckKey;
    uint8_t  bySelectNum;
    uint8_t  bySelectIndexList[24];
};
static_assert(sizeof(_combine_ex_item_accept_request_clzo) == 30, "_combine_ex_item_accept_request_clzo size must be 30");

// [7, 37] UseFireCrackerItemRequest
struct _use_fire_cracker_item_request_clzo {
    uint16_t wSerial;
};
static_assert(sizeof(_use_fire_cracker_item_request_clzo) == 2, "_use_fire_cracker_item_request_clzo size must be 2");

// [7, 46] UseSoccerBallItemRequest
struct _use_soccer_ball_item_request_clzo {
    uint16_t wSerial;
};
static_assert(sizeof(_use_soccer_ball_item_request_clzo) == 2, "_use_soccer_ball_item_request_clzo size must be 2");

// [7, 49] UseRadarItemRequest
struct _use_radar_item_request_clzo {
    _STORAGE_POS_INDIV Item;
    uint16_t wConsumeItemSerial[3];
};
static_assert(sizeof(_use_radar_item_request_clzo) == 10, "_use_radar_item_request_clzo size must be 10");

// [7, 63] UseRecallTeleportItemRequest
struct _use_recall_teleport_item_request_clzo {
    _STORAGE_POS_INDIV Item;
    char wszRecallName[17];
};
static_assert(sizeof(_use_recall_teleport_item_request_clzo) == 21, "_use_recall_teleport_item_request_clzo size must be 21");

// [7, 66] CharacterRenameCash
struct _character_rename_cash_request_clzo {
    uint8_t bChange;
    _STORAGE_POS_INDIV Item;
    char strCharacterName[17];
};
static_assert(sizeof(_character_rename_cash_request_clzo) == 22, "_character_rename_cash_request_clzo size must be 22");

// [7, 75] TalikCrystalExchangeRequest
struct _talik_crystal_exchange_clzo {
    struct _list {
        uint16_t wSerial;
        uint8_t  byItemCount;
    };
    uint8_t byExchangeNum;
    _list   Item[24];
};
static_assert(offsetof(_talik_crystal_exchange_clzo, Item) == 1, "_talik_crystal_exchange_clzo header size must be 1");

// [12, 4] SellStoreRequest
struct _sell_store_request_clzo {
    uint32_t dwStoreIndex;
    uint8_t  bySellNum;
    int32_t  bUseNPCLinkIntem;
    struct _list {
        uint8_t  byStorageCode;
        uint16_t wSerial;
        uint8_t  byAmount;
    } Item[100];
};
static_assert(offsetof(_sell_store_request_clzo, Item) == 9, "_sell_store_request_clzo header size must be 9");

// [12, 21] PvpCashRecorverWithTalik
struct _pvp_cash_point_recorver_request_clzo {
    uint32_t dwItemSerial;
    uint8_t  byItemCnt;
};
static_assert(sizeof(_pvp_cash_point_recorver_request_clzo) == 5, "_pvp_cash_point_recorver_request_clzo size must be 5");

// [13, 2] ForceInvenChangeRequest
struct _force_inven_change_request_clzo {
    _STORAGE_POS_INDIV Item;
    uint16_t wReplaceSerial;
};
static_assert(sizeof(_force_inven_change_request_clzo) == 6, "_force_inven_change_request_clzo size must be 6");

// [13, 4] AnimusInvenChangeRequest
struct _animus_inven_change_request_clzo {
    _STORAGE_POS_INDIV Item;
    uint16_t wReplaceSerial;
};
static_assert(sizeof(_animus_inven_change_request_clzo) == 6, "_animus_inven_change_request_clzo size must be 6");

// [13, 8] ResDivisionRequest
struct _res_division_request_clzo {
    uint16_t wStartSerial;
    uint16_t wTarSerial;
    uint8_t  byMoveAmount;
};
static_assert(sizeof(_res_division_request_clzo) == 5, "_res_division_request_clzo size must be 5");

// [13, 14] PotionSocketDivisionRequest
struct _potionsocket_division_request_clzo {
    uint16_t wStartSerial;
    uint16_t wTarSerial;
    uint8_t  byMoveAmount;
};
static_assert(sizeof(_potionsocket_division_request_clzo) == 5, "_potionsocket_division_request_clzo size must be 5");

// [14, 9] ResCuttingRequest
struct _ore_cutting_request_clzo {
    uint8_t  byCuttingHouse;
    uint16_t wOreSerial;
    uint8_t  byProcessNum;
};
static_assert(sizeof(_ore_cutting_request_clzo) == 4, "_ore_cutting_request_clzo size must be 4");

// [17, 18] MakeTowerRequest
struct _make_tower_request_clzo {
    struct __material {
        uint16_t wItemSerial;
        uint8_t  byMaterSlotIndex;
        uint8_t  byAmount;
    };
    uint16_t   wSkillIndex;
    int16_t    zPos[3];
    uint16_t   wTowerItemSerial;
    uint16_t   wConsumeItemSerial[3];
    uint8_t    byMaterialNum;
    __material Material[30];
};
static_assert(offsetof(_make_tower_request_clzo, Material) == 17, "_make_tower_request_clzo header size must be 17");
static_assert(sizeof(_make_tower_request_clzo::__material) == 4, "_make_tower_request_clzo::__material size must be 4");

// [17, 27] MakeTrapRequest
struct _make_trap_request_clzo {
    uint16_t wSkillIndex;
    int16_t  zPos[3];
    uint16_t wTrapItemSerial;
    uint16_t wConsumeItemSerial[3];
};
static_assert(sizeof(_make_trap_request_clzo) == 16, "_make_trap_request_clzo size must be 16");

// [18, 13] DTradeAddRequest
struct _d_trade_add_request_clzo {
    uint8_t  byStorageCode;
    uint32_t dwSerial;
    uint8_t  bySlotIndex;
    uint8_t  byAmount;
};
static_assert(sizeof(_d_trade_add_request_clzo) == 7, "_d_trade_add_request_clzo size must be 7");

// [18, 22] DTradeOKRequest
struct _d_trade_ok_request_clzo {
    uint32_t dwKey[4];
};
static_assert(sizeof(_d_trade_ok_request_clzo) == 16, "_d_trade_ok_request_clzo size must be 16");

// [23, 3] UnitSellRequest
struct _unit_sell_request_clzo {
    uint8_t bySlotIndex;
    int32_t bUseNPCLinkIntem;
};
static_assert(sizeof(_unit_sell_request_clzo) == 5, "_unit_sell_request_clzo size must be 5");

// [30, 3] ATradeRegItemRequest
struct _a_trade_reg_item_request_clzo {
    uint8_t  byStoreIndex;
    uint16_t wItemSerial;
    uint8_t  byAmount;
    uint8_t  byItemTableCode;
    uint16_t wItemIndex;
    uint32_t dwPrice;
    uint8_t  byTax;
    int32_t  bUseNpcLink;
};
static_assert(sizeof(_a_trade_reg_item_request_clzo) == 16, "_a_trade_reg_item_request_clzo size must be 16");

// [34, 14] TrunkIoMoveRequest
struct _trunk_io_move_request_clzo {
    uint8_t  byStartStorageIndex;
    uint8_t  byTarStorageIndex;
    uint16_t wItemSerial;
    uint8_t  byClientSlotIndex;
};
static_assert(sizeof(_trunk_io_move_request_clzo) == 5, "_trunk_io_move_request_clzo size must be 5");

// [34, 15] TrunkIoSwapRequest
struct _trunk_io_swap_request_clzo {
    uint8_t  byStartStorageIndex;
    uint8_t  byTarStorageIndex;
    uint16_t wStartItemSerial;
    uint16_t wTarItemSerial;
};
static_assert(sizeof(_trunk_io_swap_request_clzo) == 6, "_trunk_io_swap_request_clzo size must be 6");

// [34, 16] TrunkIoMergeRequest
struct _trunk_io_merge_request_clzo {
    uint8_t  byStartStorageIndex;
    uint8_t  byTarStorageIndex;
    uint16_t wStartItemSerial;
    uint16_t wTarItemSerial;
    uint16_t wMoveAmount;
};
static_assert(sizeof(_trunk_io_merge_request_clzo) == 8, "_trunk_io_merge_request_clzo size must be 8");

// [35, 201] DarkHoleOpenRequest
struct _darkhole_open_request_clzo {
    uint32_t dwItemSerial;
};
static_assert(sizeof(_darkhole_open_request_clzo) == 4, "_darkhole_open_request_clzo size must be 4");

// [58, 1] PostSendRequest
struct _post_request_clzo {
    char wszRecvName[17];
    char wszTitle[21];
    char wszContent[201];
    _STORAGE_POS_INDIV Item;
    uint32_t dwGold;
};
static_assert(offsetof(_post_request_clzo, Item) == 239, "_post_request_clzo Item offset must be 239");
static_assert(sizeof(_post_request_clzo) == 247, "_post_request_clzo size must be 247");

// Native ZoneServer failure response wire structures
// [7, 8] UsePotionResult (10B)
struct _use_potion_result_zocl {
    uint8_t  byErrCode;
    uint16_t wPotionSerial;
    uint16_t wHP;
    uint16_t wFP;
    uint16_t wSP;
    uint8_t  byLeftNum;
};
static_assert(sizeof(_use_potion_result_zocl) == 10, "_use_potion_result_zocl size must be 10");

// [7, 38] UseFireCrackerResult (3B)
struct _use_fire_cracker_item_result_zocl {
    int8_t   cRet;
    uint16_t wSerial;
};
static_assert(sizeof(_use_fire_cracker_item_result_zocl) == 3, "_use_fire_cracker_item_result_zocl size must be 3");

// [7, 47] UseSoccerBallResult (3B)
struct _use_soccer_ball_item_result_zocl {
    uint8_t  byRet;
    uint16_t wSerial;
};
static_assert(sizeof(_use_soccer_ball_item_result_zocl) == 3, "_use_soccer_ball_item_result_zocl size must be 3");

// [7, 50] UseRadarResult (7B)
struct _use_radar_result_zocl {
    uint8_t  byErrCode;
    uint16_t wRadarSerial;
    uint32_t dwDelay;
};
static_assert(sizeof(_use_radar_result_zocl) == 7, "_use_radar_result_zocl size must be 7");

// [7, 67] CharacterRenameCashResult (2B)
struct _character_rename_cash_result_zocl {
    uint8_t bChange;
    uint8_t byErrorCode;
};
static_assert(sizeof(_character_rename_cash_result_zocl) == 2, "_character_rename_cash_result_zocl size must be 2");

// [12, 5] SellStoreResult (0x13 = 19B)
struct _sell_store_result_zocl {
    uint8_t  bSucc;
    uint32_t dwLeftDalant;
    uint32_t dwLeftGold;
    uint32_t dwProfitDalant;
    uint32_t dwProfitGold;
    uint8_t  byDiscountRate;
    uint8_t  byRetCode;
};
static_assert(sizeof(_sell_store_result_zocl) == 19, "_sell_store_result_zocl size must be 19");

// [30, 29] ATradeRegistItemErrorResult (7B)
struct _unmannedtrader_regist_item_error_result_zocl {
    uint8_t  byRet;
    uint16_t wItemSerial;
    uint32_t dwRetParam1;
};
static_assert(sizeof(_unmannedtrader_regist_item_error_result_zocl) == 7, "_unmannedtrader_regist_item_error_result_zocl size must be 7");

// [34, 17] TrunkIoResult (0x0A = 10B)
struct _trunk_io_result_zocl {
    uint8_t  byCase;
    uint8_t  byRetCode;
    uint32_t dwLeftDalant;
    uint32_t dwConsumDalant;
};
static_assert(sizeof(_trunk_io_result_zocl) == 10, "_trunk_io_result_zocl size must be 10");

// [35, 202] DarkHoleOpenResult (7B)
struct _darkhole_open_result_zocl {
    uint8_t  byRetCode;
    uint16_t wHoleIndex;
    uint32_t dwHoleSerial;
};
static_assert(sizeof(_darkhole_open_result_zocl) == 7, "_darkhole_open_result_zocl size must be 7");

// [58, 2] PostSendReply (5B)
struct _post_result_zocl {
    uint8_t  byErrCode;
    uint32_t dwGold;
};
static_assert(sizeof(_post_result_zocl) == 5, "_post_result_zocl size must be 5");

#pragma pack(pop)

// Verified native ZoneServer_Regular_1_0_x64 offsets
constexpr uintptr_t kCPlayerStride            = 0xC6E0;
constexpr unsigned int kMaxPlayers            = 2532;
constexpr uintptr_t kCPlayerObjSerialOffset   = 0x14;
constexpr uintptr_t kCPlayerParamOffset       = 0x7A0;
constexpr uintptr_t kCPlayerStoragePtrOffset  = 0x7A0 + 0x4550; // m_Param.m_pStoragePtr[8]
constexpr uintptr_t kCPlayerDTradeModeOffset  = 0xABF8;         // m_pmTrd.bDTradeMode
constexpr uintptr_t kCPlayerDTradeNodesOffset = 0xAC04;         // m_pmTrd.DItemNode[15]
constexpr size_t    kDTradeNodeStride         = 12;             // sizeof(_DTRADE_ITEM)
constexpr int       kDTradeMaxNodes           = 15;
constexpr uintptr_t kMainWorldDbOffset        = 0x8F6B0;        // g_Main.m_pWorldDB
constexpr uintptr_t kDbOdbcNameOffset         = 0x311;          // CRFNewDatabase::m_szOdbcName[32]
constexpr uintptr_t kDbAccountNameOffset      = 0x331;          // CRFNewDatabase::m_szAccountName[32]
constexpr uintptr_t kDbPasswordOffset         = 0x351;          // CRFNewDatabase::m_szPassword[32]
constexpr size_t    kMaxStateNotifyEntries    = 128;            // 3 + 128 * 11 = 1411B (<= 4096B safety cap)

// Little-endian x64 message type matching CNetProcess::LoadSendMsg(WORD wType):
// ((uint8_t*)&wType)[0] = byType0 (low byte), ((uint8_t*)&wType)[1] = byType1 (high byte).
static constexpr uint16_t MakeMsgType(uint8_t byType0, uint8_t byType1) {
    return static_cast<uint16_t>((static_cast<uint16_t>(byType1) << 8) | byType0);
}

struct LockRecord {
    uint8_t  storageType;         // 0 = Inven, 1 = Equip (0..7 Equip, 8..14 Embellish, 15 Mount)
    uint8_t  slotIndex;           // 0..99 or 0..15
    uint64_t itemKey;             // Permanent DB identity (m_lnUID)
    uint16_t liveSerial = 0xFFFF; // Session runtime m_wSerial (in-memory only, refreshed from CPlayer)
    uint8_t  lockState;           // 1 = Locked, 2 = Unlocking
    int64_t  unlockEpoch;         // UTC unix epoch
};

enum class LoadStatus : uint8_t {
    Unloaded = 0,
    Loaded,
    LoadFailed
};

struct PolicyConfig {
    bool     enabled            = false; // Safe default until Lua_ApplyItemLockPolicy applies config
    uint32_t unlockDelaySeconds = 0;
    bool     allowEquipToggle   = true;
    bool     logOperations      = false;
};

static PolicyConfig g_Policy;
static std::mutex g_PolicyMutex;

static void LogOp(const char* fmt, ...) {
    {
        std::lock_guard<std::mutex> pLock(g_PolicyMutex);
        if (!g_Policy.logOperations) return;
    }
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    SynaptixLog(buf);
}

static uintptr_t ResolvePlayerPtr(unsigned int clientIndex) {
    if (clientIndex >= kMaxPlayers) return 0;
    uintptr_t baseExe = SynaptixCore::GetExeBase();
    if (!baseExe) return 0;
    uintptr_t pPlayer = baseExe + RVA::g_Player + (uintptr_t)clientIndex * kCPlayerStride;
    if (IsBadReadPtr(reinterpret_cast<const void*>(pPlayer), 0x1000)) return 0;
    return pPlayer;
}

static bool ResolveClientAndSerial(void* pPlayer, unsigned int& outIndex, uint32_t& outCharSerial) {
    if (!pPlayer || IsBadReadPtr(pPlayer, 0x1000)) return false;
    uintptr_t baseExe = SynaptixCore::GetExeBase();
    uintptr_t arrayBase = baseExe + RVA::g_Player;
    uintptr_t ptr = reinterpret_cast<uintptr_t>(pPlayer);
    if (ptr < arrayBase) return false;
    uintptr_t diff = ptr - arrayBase;
    if ((diff % kCPlayerStride) != 0) return false;
    uintptr_t idx = diff / kCPlayerStride;
    if (idx >= kMaxPlayers) return false;
    uint32_t charSerial = *(const uint32_t*)((const char*)pPlayer + kCPlayerObjSerialOffset);
    if (!charSerial || charSerial == 0xFFFFFFFF) return false;
    outIndex = static_cast<unsigned int>(idx);
    outCharSerial = charSerial;
    return true;
}

// Character Serial -> Lock Records
static std::unordered_map<uint32_t, std::vector<LockRecord>> g_PlayerLocks;
// Character Serial -> Load status (Loaded vs LoadFailed for fail-closed security)
static std::unordered_map<uint32_t, LoadStatus> g_LoadStatus;
// Character Serial -> Last DB load retry tick (ms) while LoadFailed
static std::unordered_map<uint32_t, uint64_t> g_LastLoadRetryTick;
// Client Index -> Character Serial
static std::unordered_map<unsigned int, uint32_t> g_ClientToSerial;
// Queued charSerial notifications from TimerWorker, drained strictly on CMainThread
static std::vector<uint32_t> g_PendingNotifyChars;
static std::unordered_set<uint32_t> g_PendingAsyncWriteChars;
static AsyncResultQueue g_AsyncWriteResults;
static std::recursive_mutex g_LockMutex;

static std::atomic<bool> g_TimerRunning(false);
static HANDLE g_StopEvent = nullptr;
static HANDLE g_TimerThreadHandle = nullptr;

// ── Dedicated ODBC Management (NEVER steals ZoneServer's m_pWorldDB->m_hDbc) ──
static SQLHENV g_hEnv = SQL_NULL_HENV;
static SQLHDBC g_hDbc = SQL_NULL_HDBC;
static uint64_t g_NextReconnectTick = 0;
static uint32_t g_ReconnectBackoffMs = 2000;
static std::mutex g_DbMutex;

static void LogOdbcError(SQLSMALLINT handleType, SQLHANDLE handle, const char* context) {
    SQLCHAR state[8] = {0};
    SQLCHAR msg[512] = {0};
    SQLINTEGER native = 0;
    SQLSMALLINT msgLen = 0;
    for (SQLSMALLINT i = 1; ; ++i) {
        SQLRETURN r = SQLGetDiagRecA(handleType, handle, i, state, &native, msg, sizeof(msg), &msgLen);
        if (r == SQL_NO_DATA || !SQL_SUCCEEDED(r)) break;
        char buf[640];
        sprintf_s(buf, "[ItemLock] ODBC %s: SQLSTATE=%s native=%ld: %s", context, (const char*)state, (long)native, (const char*)msg);
        SynaptixLog(buf);
    }
}

static bool ReadNativeWorldDbCredentials(std::string& outDsn, std::string& outUser, std::string& outPass) {
    outDsn.clear();
    outUser.clear();
    outPass.clear();

    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return false;
    void* const* ppWorldDb = reinterpret_cast<void* const*>(base + RVA::g_Main + kMainWorldDbOffset);
    if (IsBadReadPtr(ppWorldDb, sizeof(void*))) return false;
    const char* pWorldDb = reinterpret_cast<const char*>(*ppWorldDb);
    if (!pWorldDb || IsBadReadPtr(pWorldDb + kDbOdbcNameOffset, 96)) return false;

    auto copyField = [](const char* src, size_t maxLen) -> std::string {
        size_t len = strnlen(src, maxLen);
        return std::string(src, len);
    };

    outDsn  = copyField(pWorldDb + kDbOdbcNameOffset, 32);
    outUser = copyField(pWorldDb + kDbAccountNameOffset, 32);
    outPass = copyField(pWorldDb + kDbPasswordOffset, 32);
    return !outDsn.empty();
}

static bool EnsureDatabaseConnected() {
    if (g_hDbc != SQL_NULL_HDBC) {
        SQLUINTEGER isDead = SQL_CD_FALSE;
        SQLRETURN attrRet = SQLGetConnectAttrA(g_hDbc, SQL_ATTR_CONNECTION_DEAD, &isDead, 0, nullptr);
        if (SQL_SUCCEEDED(attrRet) && isDead == SQL_CD_FALSE) {
            return true;
        }
        SynaptixLog("[ItemLock] Dedicated ODBC connection dead or stale; reconnecting...");
        SQLDisconnect(g_hDbc);
        SQLFreeHandle(SQL_HANDLE_DBC, g_hDbc);
        g_hDbc = SQL_NULL_HDBC;
    }

    uint64_t nowMs = GetTickCount64();
    if (g_NextReconnectTick != 0 && nowMs < g_NextReconnectTick) {
        return false;
    }

    if (g_hEnv == SQL_NULL_HENV) {
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &g_hEnv))) {
            SynaptixLog("[ItemLock] Failed to allocate SQL HENV");
            g_NextReconnectTick = nowMs + g_ReconnectBackoffMs;
            g_ReconnectBackoffMs = (std::min)(g_ReconnectBackoffMs * 2u, 30000u);
            return false;
        }
        SQLSetEnvAttr(g_hEnv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0);
    }

    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_DBC, g_hEnv, &g_hDbc))) {
        SynaptixLog("[ItemLock] Failed to allocate SQL HDBC");
        g_NextReconnectTick = nowMs + g_ReconnectBackoffMs;
        g_ReconnectBackoffMs = (std::min)(g_ReconnectBackoffMs * 2u, 30000u);
        return false;
    }

    // Short login timeout (3s, matching ZoneServer CRFNewDatabase::StartDataBase)
    SQLSetConnectAttrA(g_hDbc, SQL_ATTR_LOGIN_TIMEOUT, (SQLPOINTER)3, 0);

    SQLRETURN ret = SQL_ERROR;
    std::string dsn, user, pass;
    if (ReadNativeWorldDbCredentials(dsn, user, pass)) {
        ret = SQLConnectA(g_hDbc,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(dsn.c_str())), SQL_NTS,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(user.c_str())), SQL_NTS,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(pass.c_str())), SQL_NTS);
    }

    if (!SQL_SUCCEEDED(ret)) {
        SQLCHAR outConn[512];
        SQLSMALLINT outLen = 0;
        std::string connStr = "DSN=" + (dsn.empty() ? std::string("RF_WORLD") : dsn) + ";Trusted_Connection=Yes;";
        ret = SQLDriverConnectA(g_hDbc, NULL,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(connStr.c_str())), SQL_NTS,
            outConn, sizeof(outConn), &outLen, SQL_DRIVER_NOPROMPT);

        if (!SQL_SUCCEEDED(ret)) {
            std::string fallbackConn = "DSN=" + (dsn.empty() ? std::string("RF_WORLD") : dsn) + ";";
            ret = SQLDriverConnectA(g_hDbc, NULL,
                reinterpret_cast<SQLCHAR*>(const_cast<char*>(fallbackConn.c_str())), SQL_NTS,
                outConn, sizeof(outConn), &outLen, SQL_DRIVER_NOPROMPT);
        }
    }

    if (!SQL_SUCCEEDED(ret)) {
        LogOdbcError(SQL_HANDLE_DBC, g_hDbc, "DedicatedConnect");
        SynaptixLog("[ItemLock] ERROR: Dedicated ODBC connect failed (backoff active; never borrowing ZoneServer m_hDbc).");
        SQLFreeHandle(SQL_HANDLE_DBC, g_hDbc);
        g_hDbc = SQL_NULL_HDBC;
        g_NextReconnectTick = nowMs + g_ReconnectBackoffMs;
        g_ReconnectBackoffMs = (std::min)(g_ReconnectBackoffMs * 2u, 30000u);
        return false;
    }

    g_NextReconnectTick = 0;
    g_ReconnectBackoffMs = 2000;
    return true;
}

static void ResetDedicatedConnection() {
    if (g_hDbc != SQL_NULL_HDBC) {
        SQLDisconnect(g_hDbc);
        SQLFreeHandle(SQL_HANDLE_DBC, g_hDbc);
        g_hDbc = SQL_NULL_HDBC;
    }
}

struct DbStatement {
    SQLHSTMT handle             = SQL_NULL_HSTMT;
    SQLHDBC  conn               = SQL_NULL_HDBC;
    bool     resetConnOnDestroy = false;

    DbStatement() {
        if (EnsureDatabaseConnected()) {
            conn = g_hDbc;
            if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, conn, &handle))) {
                SQLSetStmtAttr(handle, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0);
            } else {
                LogOdbcError(SQL_HANDLE_DBC, conn, "AllocStmt");
                handle = SQL_NULL_HSTMT;
            }
        }
    }

    ~DbStatement() {
        if (handle != SQL_NULL_HSTMT) {
            SQLFreeHandle(SQL_HANDLE_STMT, handle);
            handle = SQL_NULL_HSTMT;
        }
        if (resetConnOnDestroy) {
            ResetDedicatedConnection();
        }
    }

    bool HasDiagnosticError(const char* context) {
        if (handle == SQL_NULL_HSTMT) return true;
        SQLCHAR state[8] = {0};
        SQLCHAR msg[512] = {0};
        SQLINTEGER native = 0;
        SQLSMALLINT msgLen = 0;
        bool hasErr = false;
        for (SQLSMALLINT i = 1; ; ++i) {
            SQLRETURN r = SQLGetDiagRecA(SQL_HANDLE_STMT, handle, i, state, &native, msg, sizeof(msg), &msgLen);
            if (r == SQL_NO_DATA) break;
            if (!SQL_SUCCEEDED(r)) return true;
            // Ignore benign SQL Server PRINT / database-context info notices
            if ((strcmp(reinterpret_cast<const char*>(state), "01000") == 0 && native == 0) ||
                strcmp(reinterpret_cast<const char*>(state), "01003") == 0) {
                continue;
            }
            char buf[640];
            sprintf_s(buf, "[ItemLock] ODBC %s: SQLSTATE=%s native=%ld: %s", context,
                      reinterpret_cast<const char*>(state), (long)native, reinterpret_cast<const char*>(msg));
            SynaptixLog(buf);
            // Defer parent HDBC teardown until after child SQLHSTMT is freed in ~DbStatement()
            if (strncmp(reinterpret_cast<const char*>(state), "08", 2) == 0) {
                resetConnOnDestroy = true;
            }
            hasErr = true;
        }
        return hasErr;
    }

    bool Exec(const std::string& sql, bool allowNoData = true) {
        if (handle == SQL_NULL_HSTMT) return false;
        SQLRETURN ret = SQLExecDirectA(handle, reinterpret_cast<SQLCHAR*>(const_cast<char*>(sql.c_str())), SQL_NTS);
        bool diagErr = (ret != SQL_SUCCESS) && HasDiagnosticError("Exec");
        if (ret == SQL_NO_DATA) {
            return allowNoData && !diagErr;
        }
        if (!SQL_SUCCEEDED(ret) || diagErr) {
            return false;
        }
        return true;
    }

    bool ExecAll(const std::string& sql, bool allowNoData = true) {
        if (!Exec(sql, allowNoData)) return false;
        for (;;) {
            SQLRETURN ret = SQLMoreResults(handle);
            if (ret == SQL_NO_DATA) return true;
            bool diagErr = (ret != SQL_SUCCESS) && HasDiagnosticError("MoreResults");
            if (!SQL_SUCCEEDED(ret) || diagErr) return false;
        }
    }

    template <typename T>
    bool GetColumn(SQLUSMALLINT col, SQLSMALLINT cType, T& outVal) {
        SQLLEN ind = 0;
        SQLRETURN ret = SQLGetData(handle, col, cType, &outVal, sizeof(outVal), &ind);
        return SQL_SUCCEEDED(ret) && ind != SQL_NULL_DATA;
    }
};

struct WorkerStatement {
    SQLHSTMT handle             = SQL_NULL_HSTMT;
    bool     resetConnOnDestroy = false;

    explicit WorkerStatement(SQLHDBC conn) {
        if (conn != SQL_NULL_HDBC) {
            if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, conn, &handle))) {
                SQLSetStmtAttr(handle, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0);
            } else {
                LogOdbcError(SQL_HANDLE_DBC, conn, "AsyncAllocStmt");
                handle = SQL_NULL_HSTMT;
            }
        }
    }

    ~WorkerStatement() {
        if (handle != SQL_NULL_HSTMT) {
            SQLFreeHandle(SQL_HANDLE_STMT, handle);
            handle = SQL_NULL_HSTMT;
        }
        if (resetConnOnDestroy) {
            SynaptixCore::ResetAsyncDbConnection();
        }
    }

    bool HasDiagnosticError(const char* context) {
        if (handle == SQL_NULL_HSTMT) return true;
        SQLCHAR state[8] = {0};
        SQLCHAR msg[512] = {0};
        SQLINTEGER native = 0;
        SQLSMALLINT msgLen = 0;
        bool hasErr = false;
        for (SQLSMALLINT i = 1; ; ++i) {
            SQLRETURN r = SQLGetDiagRecA(SQL_HANDLE_STMT, handle, i, state, &native, msg, sizeof(msg), &msgLen);
            if (r == SQL_NO_DATA) break;
            if (!SQL_SUCCEEDED(r)) return true;
            if ((strcmp(reinterpret_cast<const char*>(state), "01000") == 0 && native == 0) ||
                strcmp(reinterpret_cast<const char*>(state), "01003") == 0) {
                continue;
            }
            char buf[640];
            sprintf_s(buf, "[ItemLock::Async] ODBC %s: SQLSTATE=%s native=%ld: %s", context,
                      reinterpret_cast<const char*>(state), (long)native, reinterpret_cast<const char*>(msg));
            SynaptixLog(buf);
            if (strncmp(reinterpret_cast<const char*>(state), "08", 2) == 0) {
                resetConnOnDestroy = true;
            }
            hasErr = true;
        }
        return hasErr;
    }

    bool ExecAll(const std::string& sql, bool allowNoData = true) {
        if (handle == SQL_NULL_HSTMT) return false;
        SQLRETURN ret = SQLExecDirectA(handle, reinterpret_cast<SQLCHAR*>(const_cast<char*>(sql.c_str())), SQL_NTS);
        bool diagErr = (ret != SQL_SUCCESS) && HasDiagnosticError("Exec");
        if (ret == SQL_NO_DATA) {
            if (!allowNoData || diagErr) return false;
        } else if (!SQL_SUCCEEDED(ret) || diagErr) {
            return false;
        }
        for (;;) {
            SQLRETURN more = SQLMoreResults(handle);
            if (more == SQL_NO_DATA) return true;
            bool moreErr = (more != SQL_SUCCESS) && HasDiagnosticError("MoreResults");
            if (!SQL_SUCCEEDED(more) || moreErr) return false;
        }
    }
};

static bool DbSaveLockOnConn(SQLHDBC conn, uint32_t charSerial, const AsyncLockRecord& rec) {
    WorkerStatement stmt(conn);
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    const int32_t sChar = static_cast<int32_t>(charSerial);
    const int64_t sKey  = static_cast<int64_t>(rec.itemKey);
    std::ostringstream sql;
    sql << "SET XACT_ABORT ON; BEGIN TRANSACTION; ";
    if (rec.itemKey != 0) {
        sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock "
               "WHERE CharSerial=" << sChar
            << " AND ItemKey=" << sKey
            << " AND NOT (StorageType=" << (int)rec.storageType
            << " AND SlotIndex=" << (int)rec.slotIndex << "); ";
    }
    sql << "EXEC dbo.sp_Synaptix_DB_ModItemLock_Set "
        << sChar << ","
        << (int)rec.storageType << ","
        << (int)rec.slotIndex << ","
        << sKey << ","
        << (int)rec.lockState << ","
        << rec.unlockEpoch << "; COMMIT TRANSACTION;";

    bool ok = stmt.ExecAll(sql.str(), true);
    if (!ok) {
        SynaptixLog("[ItemLock] Async DbSaveLock FAILED!");
    } else {
        LogOp("[ItemLock] Async DbSaveLock: charSerial=%u, storage=%u, slot=%u, uid=%llu, state=%u",
              charSerial, (unsigned)rec.storageType, (unsigned)rec.slotIndex,
              (unsigned long long)rec.itemKey, (unsigned)rec.lockState);
    }
    return ok;
}

static bool DbRemoveLockByKeyOnConn(SQLHDBC conn, uint32_t charSerial, uint64_t itemKey, uint8_t storageType, uint8_t slotIndex) {
    WorkerStatement stmt(conn);
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    std::ostringstream sql;
    sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock WHERE CharSerial="
        << static_cast<int32_t>(charSerial) << " AND (";
    if (itemKey != 0) {
        sql << "ItemKey=" << static_cast<int64_t>(itemKey) << " OR ";
    }
    sql << "(StorageType=" << (int)storageType << " AND SlotIndex=" << (int)slotIndex << "));";

    bool ok = stmt.ExecAll(sql.str(), true);
    if (!ok) {
        SynaptixLog("[ItemLock] Async DbRemoveLockByKey FAILED!");
    } else {
        LogOp("[ItemLock] Async DbRemoveLockByKey: charSerial=%u, uid=%llu, slot=(%u,%u)",
              charSerial, (unsigned long long)itemKey, (unsigned)storageType, (unsigned)slotIndex);
    }
    return ok;
}

static bool DbRemoveExpiredUnlockOnConn(SQLHDBC conn, uint32_t charSerial, uint64_t itemKey, uint8_t storageType, uint8_t slotIndex, int64_t nowUtc) {
    WorkerStatement stmt(conn);
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    std::ostringstream sql;
    sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock WHERE CharSerial="
        << static_cast<int32_t>(charSerial)
        << " AND LockState=2 AND UnlockEpoch<=" << nowUtc << " AND (";
    if (itemKey != 0) {
        sql << "ItemKey=" << static_cast<int64_t>(itemKey) << " OR ";
    }
    sql << "(StorageType=" << (int)storageType << " AND SlotIndex=" << (int)slotIndex << "));";

    return stmt.ExecAll(sql.str(), true);
}

// ── Database Operations (signed INT/BIGINT casts matching SQL schema) ─────────
static bool DbLoadPlayerLocks(uint32_t charSerial, std::vector<LockRecord>& outRecords) {
    outRecords.clear();
    std::lock_guard<std::mutex> dbLock(g_DbMutex);

    DbStatement stmt;
    if (stmt.handle == SQL_NULL_HSTMT) {
        SynaptixLog("[ItemLock] ERROR: Failed to obtain DB statement in DbLoadPlayerLocks!");
        return false;
    }

    std::string sql =
        "SELECT StorageType, SlotIndex, ItemKey, LockState, UnlockEpoch "
        "FROM dbo.tbl_Synaptix_DB_ModItemLock WITH (NOLOCK) "
        "WHERE CharSerial = " + std::to_string(static_cast<int32_t>(charSerial));
    if (!stmt.Exec(sql, true)) {
        char errBuf[128];
        sprintf_s(errBuf, "[ItemLock] DbLoadPlayerLocks: Query failed for charSerial=%u", charSerial);
        SynaptixLog(errBuf);
        return false;
    }

    for (;;) {
        SQLRETURN ret = SQLFetch(stmt.handle);
        if (ret == SQL_NO_DATA) break;
        if (!SQL_SUCCEEDED(ret)) {
            stmt.HasDiagnosticError("Fetch");
            outRecords.clear();
            return false;
        }

        LockRecord rec{};
        int64_t rawKey = 0;
        if (!stmt.GetColumn(1, SQL_C_UTINYINT, rec.storageType) ||
            !stmt.GetColumn(2, SQL_C_UTINYINT, rec.slotIndex) ||
            !stmt.GetColumn(3, SQL_C_SBIGINT,  rawKey) ||
            !stmt.GetColumn(4, SQL_C_UTINYINT, rec.lockState) ||
            !stmt.GetColumn(5, SQL_C_SBIGINT,  rec.unlockEpoch)) {
            SynaptixLog("[ItemLock] DbLoadPlayerLocks: Column read/NULL error; aborting load.");
            outRecords.clear();
            return false;
        }
        rec.itemKey = static_cast<uint64_t>(rawKey);
        outRecords.push_back(rec);
    }
    return true;
}

static bool DbSaveLock(uint32_t charSerial, const LockRecord& rec) {
    std::lock_guard<std::mutex> dbLock(g_DbMutex);
    DbStatement stmt;
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    const int32_t sChar = static_cast<int32_t>(charSerial);
    const int64_t sKey  = static_cast<int64_t>(rec.itemKey);
    std::ostringstream sql;
    sql << "SET XACT_ABORT ON; BEGIN TRANSACTION; ";
    if (rec.itemKey != 0) {
        // Ensure uniqueness by (CharSerial, ItemKey) even if live SQL DB hasn't re-applied updated SP yet
        sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock "
               "WHERE CharSerial=" << sChar
            << " AND ItemKey=" << sKey
            << " AND NOT (StorageType=" << (int)rec.storageType
            << " AND SlotIndex=" << (int)rec.slotIndex << "); ";
    }
    sql << "EXEC dbo.sp_Synaptix_DB_ModItemLock_Set "
        << sChar << ","
        << (int)rec.storageType << ","
        << (int)rec.slotIndex << ","
        << sKey << ","
        << (int)rec.lockState << ","
        << rec.unlockEpoch << "; COMMIT TRANSACTION;";

    bool ok = stmt.ExecAll(sql.str(), true);
    if (!ok) {
        SynaptixLog("[ItemLock] DbSaveLock FAILED!");
    } else {
        LogOp("[ItemLock] DbSaveLock: charSerial=%u, storage=%u, slot=%u, uid=%llu, state=%u",
              charSerial, (unsigned)rec.storageType, (unsigned)rec.slotIndex,
              (unsigned long long)rec.itemKey, (unsigned)rec.lockState);
    }
    return ok;
}

static bool DbRemoveLock(uint32_t charSerial, uint8_t storageType, uint8_t slotIndex) {
    std::lock_guard<std::mutex> dbLock(g_DbMutex);
    DbStatement stmt;
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    std::string sql = "EXEC dbo.sp_Synaptix_DB_ModItemLock_Remove " +
        std::to_string(static_cast<int32_t>(charSerial)) + "," +
        std::to_string((int)storageType) + "," +
        std::to_string((int)slotIndex);
    bool ok = stmt.ExecAll(sql, true);
    if (!ok) {
        SynaptixLog("[ItemLock] DbRemoveLock FAILED!");
    } else {
        LogOp("[ItemLock] DbRemoveLock: charSerial=%u, storage=%u, slot=%u",
              charSerial, (unsigned)storageType, (unsigned)slotIndex);
    }
    return ok;
}

static bool DbRemoveLockByKey(uint32_t charSerial, uint64_t itemKey, uint8_t storageType, uint8_t slotIndex) {
    std::lock_guard<std::mutex> dbLock(g_DbMutex);
    DbStatement stmt;
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    std::ostringstream sql;
    sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock WHERE CharSerial="
        << static_cast<int32_t>(charSerial) << " AND (";
    if (itemKey != 0) {
        sql << "ItemKey=" << static_cast<int64_t>(itemKey) << " OR ";
    }
    sql << "(StorageType=" << (int)storageType << " AND SlotIndex=" << (int)slotIndex << "));";

    bool ok = stmt.ExecAll(sql.str(), true);
    if (!ok) {
        SynaptixLog("[ItemLock] DbRemoveLockByKey FAILED!");
    } else {
        LogOp("[ItemLock] DbRemoveLockByKey: charSerial=%u, uid=%llu, slot=(%u,%u)",
              charSerial, (unsigned long long)itemKey, (unsigned)storageType, (unsigned)slotIndex);
    }
    return ok;
}

// Conditional delete for expired unlocks: atomic against concurrent C2S_CancelUnlockReq (LockState=1).
static bool DbRemoveExpiredUnlock(uint32_t charSerial, uint64_t itemKey, uint8_t storageType, uint8_t slotIndex, int64_t nowUtc) {
    std::lock_guard<std::mutex> dbLock(g_DbMutex);
    DbStatement stmt;
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    std::ostringstream sql;
    sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock WHERE CharSerial="
        << static_cast<int32_t>(charSerial)
        << " AND LockState=2 AND UnlockEpoch<=" << nowUtc << " AND (";
    if (itemKey != 0) {
        sql << "ItemKey=" << static_cast<int64_t>(itemKey) << " OR ";
    }
    sql << "(StorageType=" << (int)storageType << " AND SlotIndex=" << (int)slotIndex << "));";

    bool ok = stmt.ExecAll(sql.str(), true);
    if (!ok) {
        SynaptixLog("[ItemLock] DbRemoveExpiredUnlock FAILED!");
    } else {
        LogOp("[ItemLock] DbRemoveExpiredUnlock: charSerial=%u, uid=%llu, slot=(%u,%u)",
              charSerial, (unsigned long long)itemKey, (unsigned)storageType, (unsigned)slotIndex);
    }
    return ok;
}

struct PendingSlotMove {
    size_t   recIndex;
    uint64_t itemKey;
    uint8_t  oldStorage;
    uint8_t  oldSlot;
    uint8_t  newStorage;
    uint8_t  newSlot;
    uint8_t  lockState;
    int64_t  unlockEpoch;
};

// Atomically apply 1..N slot updates in a single SQL transaction without uint8_t staging limits
// and without sp_Synaptix_DB_ModItemLock_Move silent swap side effects.
static bool DbApplySlotMovesAtomic(uint32_t charSerial, const std::vector<PendingSlotMove>& moves) {
    if (moves.empty()) return true;
    std::lock_guard<std::mutex> dbLock(g_DbMutex);
    DbStatement stmt;
    if (stmt.handle == SQL_NULL_HSTMT) return false;

    const int32_t sChar = static_cast<int32_t>(charSerial);
    std::ostringstream sql;
    sql << "SET NOCOUNT ON; SET XACT_ABORT ON; BEGIN TRANSACTION; ";
    sql << "DELETE FROM dbo.tbl_Synaptix_DB_ModItemLock WHERE CharSerial=" << sChar << " AND (";
    for (size_t i = 0; i < moves.size(); ++i) {
        if (i > 0) sql << " OR ";
        const auto& m = moves[i];
        if (m.itemKey != 0) {
            sql << "ItemKey=" << static_cast<int64_t>(m.itemKey)
                << " OR (StorageType=" << (int)m.oldStorage << " AND SlotIndex=" << (int)m.oldSlot << ")";
        } else {
            sql << "(StorageType=" << (int)m.oldStorage << " AND SlotIndex=" << (int)m.oldSlot << ")";
        }
    }
    sql << "); ";

    sql << "INSERT INTO dbo.tbl_Synaptix_DB_ModItemLock "
           "(CharSerial, StorageType, SlotIndex, ItemKey, LockState, UnlockEpoch, CreatedAt, UpdateDate) VALUES ";
    for (size_t i = 0; i < moves.size(); ++i) {
        if (i > 0) sql << ",";
        const auto& m = moves[i];
        sql << "(" << sChar
            << "," << (int)m.newStorage
            << "," << (int)m.newSlot
            << "," << static_cast<int64_t>(m.itemKey)
            << "," << (int)m.lockState
            << "," << m.unlockEpoch
            << ",GETUTCDATE(),GETDATE())";
    }
    sql << "; COMMIT TRANSACTION;";

    bool ok = stmt.ExecAll(sql.str(), true);
    if (!ok) {
        SynaptixLog("[ItemLock] DbApplySlotMovesAtomic FAILED!");
    } else {
        LogOp("[ItemLock] DbApplySlotMovesAtomic: charSerial=%u, count=%zu", charSerial, moves.size());
    }
    return ok;
}

// ── Packet Dispatch (MUST ONLY be called on CMainThread!) ─────────────────────
static void SendEmptyStateNotify(unsigned int clientIndex) {
    ItemLockProtocol::StateNotifyHeader header{};
    header.subOpcode  = static_cast<uint8_t>(ItemLockProtocol::SubOpcode::S2C_StateNotify);
    header.entryCount = 0;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, ItemLockProtocol::MessageType,
                                  reinterpret_cast<const char*>(&header), sizeof(header));
}

static void SendStateNotify(unsigned int clientIndex, uint32_t charSerial) {
    std::vector<ItemLockProtocol::LockEntry> entries;
    int64_t nowUtc = (int64_t)time(nullptr);

    {
        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
        auto it = g_PlayerLocks.find(charSerial);
        if (it != g_PlayerLocks.end()) {
            entries.reserve((std::min)(it->second.size(), kMaxStateNotifyEntries));
            for (const auto& rec : it->second) {
                // Never emit legacy/staged StorageType == 2 entries on the wire (IL-M06)
                if (rec.storageType > 1) continue;
                if (rec.storageType == 0 && rec.slotIndex >= 100) continue;
                if (rec.storageType == 1 && rec.slotIndex > 15) continue;
                if (entries.size() >= kMaxStateNotifyEntries) break; // IL-M07 payload safety cap

                ItemLockProtocol::LockEntry entry{};
                entry.storageType = rec.storageType;
                entry.slotIndex   = rec.slotIndex;
                entry.lockState   = rec.lockState;
                entry.itemSerial  = (rec.liveSerial == 0xFFFF)
                    ? ItemLockProtocol::InvalidSerial
                    : (uint32_t)rec.liveSerial;
                if (rec.lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking && rec.unlockEpoch > nowUtc) {
                    entry.remainingSec = (uint32_t)(rec.unlockEpoch - nowUtc);
                } else {
                    entry.remainingSec = 0;
                }
                entries.push_back(entry);
            }
        }
    }

    size_t payloadSize = sizeof(ItemLockProtocol::StateNotifyHeader) + entries.size() * sizeof(ItemLockProtocol::LockEntry);
    std::vector<char> buffer(payloadSize);

    auto* header = reinterpret_cast<ItemLockProtocol::StateNotifyHeader*>(buffer.data());
    header->subOpcode   = static_cast<uint8_t>(ItemLockProtocol::SubOpcode::S2C_StateNotify);
    header->entryCount  = static_cast<uint16_t>(entries.size());

    if (!entries.empty()) {
        memcpy(buffer.data() + sizeof(ItemLockProtocol::StateNotifyHeader), entries.data(),
               entries.size() * sizeof(ItemLockProtocol::LockEntry));
    }

    SynaptixNetwork::InjectPacket((DWORD)clientIndex, ItemLockProtocol::MessageType, buffer.data(), (WORD)payloadSize);
}

static void SendErrorNotify(unsigned int clientIndex, uint32_t stringId) {
    ItemLockProtocol::ErrorNotify err{};
    err.subOpcode = static_cast<uint8_t>(ItemLockProtocol::SubOpcode::S2C_ErrorNotify);
    err.stringId  = stringId;

    SynaptixNetwork::InjectPacket((DWORD)clientIndex, ItemLockProtocol::MessageType,
                                  reinterpret_cast<const char*>(&err), sizeof(err));
}

static void GetPlayerMoney(uintptr_t pPlayer, uint32_t& outDalant, uint32_t& outGold) {
    outDalant = 0;
    outGold   = 0;
    if (!pPlayer) return;
    typedef uint32_t(__fastcall *tGetCurrency)(void* pPlayerDB);
    uintptr_t baseExe = SynaptixCore::GetExeBase();
    void* pParam = reinterpret_cast<void*>(pPlayer + kCPlayerParamOffset);
    auto fnGetDalant = reinterpret_cast<tGetCurrency>(baseExe + RVA::GetDalant);
    auto fnGetGold   = reinterpret_cast<tGetCurrency>(baseExe + RVA::GetGold);
    if (fnGetDalant) outDalant = fnGetDalant(pParam);
    if (fnGetGold)   outGold   = fnGetGold(pParam);
}

static void GetPlayerVitals(uintptr_t pPlayer, uint16_t& outHP, uint16_t& outFP, uint16_t& outSP) {
    outHP = 0;
    outFP = 0;
    outSP = 0;
    if (!pPlayer) return;
    typedef int64_t(__fastcall *tGetVital)(void* pPlayer);
    uintptr_t baseExe = SynaptixCore::GetExeBase();
    void* pPlr = reinterpret_cast<void*>(pPlayer);
    auto fnHP = reinterpret_cast<tGetVital>(baseExe + RVA::GetHP);
    auto fnFP = reinterpret_cast<tGetVital>(baseExe + RVA::GetFP);
    auto fnSP = reinterpret_cast<tGetVital>(baseExe + RVA::GetSP);
    if (fnHP) outHP = static_cast<uint16_t>(fnHP(pPlr));
    if (fnFP) outFP = static_cast<uint16_t>(fnFP(pPlr));
    if (fnSP) outSP = static_cast<uint16_t>(fnSP(pPlr));
}

// Inject a zero-padded native failure result packet whose error code sits at byte 0.
static void InjectFixedErrorByte(unsigned int clientIndex, uint8_t byType0, uint8_t byType1, size_t packetBytes, uint8_t errCode) {
    if (packetBytes == 0 || packetBytes > 512) return;
    char buf[512]{};
    buf[0] = static_cast<char>(errCode);
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(byType0, byType1), buf, static_cast<WORD>(packetBytes));
}

static void InjectUsePotionError(unsigned int clientIndex, uintptr_t pPlayer, uint16_t wSerial, uint8_t byErrCode) {
    _use_potion_result_zocl res{};
    res.byErrCode     = byErrCode;
    res.wPotionSerial = wSerial;
    GetPlayerVitals(pPlayer, res.wHP, res.wFP, res.wSP);
    res.byLeftNum     = 0;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(7, 8),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectFireCrackerError(unsigned int clientIndex, uint16_t wSerial, int8_t cRet) {
    _use_fire_cracker_item_result_zocl res{};
    res.cRet    = cRet;
    res.wSerial = wSerial;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(7, 38),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectSoccerBallError(unsigned int clientIndex, uint16_t wSerial, uint8_t byRet) {
    _use_soccer_ball_item_result_zocl res{};
    res.byRet   = byRet;
    res.wSerial = wSerial;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(7, 47),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectRadarError(unsigned int clientIndex, uint16_t wSerial, uint8_t byErrCode) {
    _use_radar_result_zocl res{};
    res.byErrCode    = byErrCode;
    res.wRadarSerial = wSerial;
    res.dwDelay      = 0;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(7, 50),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectRenameCharError(unsigned int clientIndex, uint8_t bChange, uint8_t byErrCode) {
    _character_rename_cash_result_zocl res{};
    res.bChange     = bChange;
    res.byErrorCode = byErrCode;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(7, 67),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectSellError(unsigned int clientIndex, uintptr_t pPlayer, uint8_t byRetCode) {
    _sell_store_result_zocl res{};
    res.bSucc = 0;
    GetPlayerMoney(pPlayer, res.dwLeftDalant, res.dwLeftGold);
    res.byRetCode = byRetCode;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(12, 5),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectTrunkError(unsigned int clientIndex, uintptr_t pPlayer, uint8_t byCase, uint8_t byRetCode) {
    _trunk_io_result_zocl res{};
    uint32_t unusedGold = 0;
    res.byCase    = byCase;
    res.byRetCode = byRetCode;
    GetPlayerMoney(pPlayer, res.dwLeftDalant, unusedGold);
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(34, 17),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectDarkHoleError(unsigned int clientIndex, uint8_t byRetCode) {
    _darkhole_open_result_zocl res{};
    res.byRetCode    = byRetCode;
    res.wHoleIndex   = 0xFFFF;
    res.dwHoleSerial = 0xFFFFFFFFu;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(35, 202),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectPostError(unsigned int clientIndex, uint8_t byErrCode) {
    _post_result_zocl res{};
    res.byErrCode = byErrCode;
    res.dwGold    = 0;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(58, 2),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

static void InjectAuctionRegError(unsigned int clientIndex, uint16_t wItemSerial, uint8_t byRet) {
    _unmannedtrader_regist_item_error_result_zocl res{};
    res.byRet       = byRet;
    res.wItemSerial = wItemSerial;
    res.dwRetParam1 = 0xFFFFFFFFu;
    SynaptixNetwork::InjectPacket((DWORD)clientIndex, MakeMsgType(30, 29),
                                  reinterpret_cast<const char*>(&res), sizeof(res));
}

// ── State Queries ─────────────────────────────────────────────────────────────
bool IsEnabled() {
    std::lock_guard<std::mutex> pLock(g_PolicyMutex);
    return g_Policy.enabled;
}

bool IsEquipToggleAllowed() {
    std::lock_guard<std::mutex> pLock(g_PolicyMutex);
    return g_Policy.allowEquipToggle;
}

static bool IsPlayerLoadFailed(uint32_t charSerial) {
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto it = g_LoadStatus.find(charSerial);
    return (it != g_LoadStatus.end() && it->second == LoadStatus::LoadFailed);
}

bool IsItemLocked(uint32_t charSerial, uint8_t storageType, uint8_t slotIndex) {
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto itLoad = g_LoadStatus.find(charSerial);
    if (itLoad != g_LoadStatus.end() && itLoad->second == LoadStatus::LoadFailed) {
        return true; // Fail-closed on DB load error (IL-H02)
    }
    auto it = g_PlayerLocks.find(charSerial);
    if (it != g_PlayerLocks.end()) {
        for (const auto& rec : it->second) {
            if (rec.storageType == storageType && rec.slotIndex == slotIndex) {
                return true; // Both Locked and Unlocking states are restricted from disposal
            }
        }
    }
    return false;
}

bool IsSerialLocked(uint32_t charSerial, uint32_t serial) {
    if (!ItemLockProtocol::IsValidItemSerial(serial)) return false;
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto itLoad = g_LoadStatus.find(charSerial);
    if (itLoad != g_LoadStatus.end() && itLoad->second == LoadStatus::LoadFailed) {
        return true;
    }
    auto it = g_PlayerLocks.find(charSerial);
    if (it != g_PlayerLocks.end()) {
        for (const auto& rec : it->second) {
            if (rec.liveSerial != 0xFFFF && (uint32_t)rec.liveSerial == serial) {
                return true;
            }
        }
    }
    return false;
}

bool IsItemUnlocking(uint32_t charSerial, uint8_t storageType, uint8_t slotIndex, uint32_t& outRemainSec) {
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto it = g_PlayerLocks.find(charSerial);
    if (it != g_PlayerLocks.end()) {
        int64_t nowUtc = (int64_t)time(nullptr);
        for (const auto& rec : it->second) {
            if (rec.storageType == storageType && rec.slotIndex == slotIndex) {
                if (rec.lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking) {
                    outRemainSec = (rec.unlockEpoch > nowUtc) ? (uint32_t)(rec.unlockEpoch - nowUtc) : 0;
                    return true;
                }
            }
        }
    }
    return false;
}

// ── Live Storage Validation Helpers ───────────────────────────────────────────
static bool HasPayloadSize(size_t payloadBytes, size_t needed) {
    return payloadBytes >= needed;
}

static bool HasVarPayloadSize(size_t payloadBytes, size_t headerSize, size_t count, size_t elemSize, size_t maxCount) {
    if (count > maxCount || payloadBytes < headerSize) return false;
    return (payloadBytes - headerSize) / elemSize >= count;
}

struct LiveStorageItem {
    uint8_t  storageType; // 0 = Bag, 1 = Equip(0..7)/EmbellishUI(8..14)/Mount(15)
    uint8_t  slotIndex;
    uint16_t wSerial;
    uint64_t lnUID;
    uint8_t  tableCode;
    uint8_t  bNativeLock; // _STORAGE_LIST::_storage_con::m_bLock (+19)
};

static const char* GetLiveStorageList(uintptr_t pPlayer, uint8_t storageCode, int& outListNum) {
    if (!pPlayer || storageCode >= 8) return nullptr;
    char* pStorage = *(char**)(pPlayer + kCPlayerStoragePtrOffset + (size_t)storageCode * 8);
    if (!pStorage || IsBadReadPtr(pStorage, 32)) return nullptr;
    int listNum = *(const int*)(pStorage + 0);
    const char* listPtr = *(const char* const*)(pStorage + 12);
    if (listNum <= 0 || listNum > 100 || !listPtr) return nullptr;
    outListNum = listNum;
    return listPtr;
}

static bool IsPlayerInDirectTrade(uintptr_t pPlayer) {
    if (!pPlayer) return false;
    const uint8_t* pMode = reinterpret_cast<const uint8_t*>(pPlayer + kCPlayerDTradeModeOffset);
    if (IsBadReadPtr(pMode, 1)) return false;
    return (*pMode != 0);
}

static std::vector<LiveStorageItem> CollectLivePlayerItems(
    uintptr_t pPlayer,
    uint32_t charSerial,
    std::unordered_set<uint64_t>* outAllLiveUids = nullptr,
    bool* outBagReadable = nullptr,
    bool* outMountReadable = nullptr) {

    std::vector<LiveStorageItem> items;
    items.reserve(116);
    if (outBagReadable)   *outBagReadable = false;
    if (outMountReadable) *outMountReadable = false;

    // Bag (storageCode 0 -> StorageType 0, slot 0..99)
    int bagNum = 0;
    if (const char* bagPtr = GetLiveStorageList(pPlayer, 0, bagNum)) {
        if (outBagReadable) *outBagReadable = true;
        for (int i = 0; i < bagNum; ++i) {
            const char* e = bagPtr + (size_t)i * 50;
            if (*(const uint8_t*)(e + 0) != 0) {
                uint64_t uid = *(const uint64_t*)(e + 24);
                if (outAllLiveUids && uid != 0) outAllLiveUids->insert(uid);
                items.push_back({
                    0,
                    *(const uint8_t*)(e + 2),
                    *(const uint16_t*)(e + 17),
                    uid,
                    *(const uint8_t*)(e + 1),
                    *(const uint8_t*)(e + 19)
                });
            }
        }
    }

    // Equip (storageCode 1 -> StorageType 1, slot 0..7)
    int eqNum = 0;
    if (const char* eqPtr = GetLiveStorageList(pPlayer, 1, eqNum)) {
        for (int i = 0; i < eqNum && i < 8; ++i) {
            const char* e = eqPtr + (size_t)i * 50;
            if (*(const uint8_t*)(e + 0) != 0) {
                uint64_t uid = *(const uint64_t*)(e + 24);
                if (outAllLiveUids && uid != 0) outAllLiveUids->insert(uid);
                items.push_back({
                    1,
                    (uint8_t)i,
                    *(const uint16_t*)(e + 17),
                    uid,
                    *(const uint8_t*)(e + 1),
                    *(const uint8_t*)(e + 19)
                });
            }
        }
    }

    // Embellish (storageCode 2 -> canonical StorageType 1, slot 8..14)
    int embNum = 0;
    if (const char* embPtr = GetLiveStorageList(pPlayer, 2, embNum)) {
        for (int i = 0; i < embNum && i < 7; ++i) {
            const char* e = embPtr + (size_t)i * 50;
            if (*(const uint8_t*)(e + 0) != 0) {
                uint64_t uid = *(const uint64_t*)(e + 24);
                if (outAllLiveUids && uid != 0) outAllLiveUids->insert(uid);
                items.push_back({
                    1,
                    (uint8_t)(8 + i),
                    *(const uint16_t*)(e + 17),
                    uid,
                    *(const uint8_t*)(e + 1),
                    *(const uint8_t*)(e + 19)
                });
            }
        }
    }

    // Force (3) & Animus (4) — collect UIDs so items stored there are never falsely pruned as orphans
    if (outAllLiveUids) {
        for (uint8_t sc = 3; sc <= 4; ++sc) {
            int sNum = 0;
            if (const char* sPtr = GetLiveStorageList(pPlayer, sc, sNum)) {
                for (int i = 0; i < sNum; ++i) {
                    const char* e = sPtr + (size_t)i * 50;
                    if (*(const uint8_t*)(e + 0) != 0) {
                        uint64_t uid = *(const uint64_t*)(e + 24);
                        if (uid != 0) outAllLiveUids->insert(uid);
                    }
                }
            }
        }
    }

    // Mount Slot 15
    char mountItem[50]{};
    bool mountEquipped = false;
    if (MountSystem::GetLoadedItem(charSerial, mountItem, mountEquipped)) {
        if (outMountReadable) *outMountReadable = true;
        if (mountEquipped) {
            uint64_t uid = *(const uint64_t*)(mountItem + 24);
            if (outAllLiveUids && uid != 0) outAllLiveUids->insert(uid);
            items.push_back({
                1,
                15,
                *(const uint16_t*)(mountItem + 17),
                uid,
                *(const uint8_t*)(mountItem + 1),
                *(const uint8_t*)(mountItem + 19)
            });
        }
    }

    return items;
}

static bool FindLiveItemBySerial(uintptr_t pPlayer, uint8_t storageCode, uint16_t itemSerial,
                                 uint8_t& outSlot, uint64_t* outUid = nullptr,
                                 uint8_t* outTableCode = nullptr, uint8_t* outNativeLock = nullptr) {
    if (itemSerial == 0xFFFF || storageCode >= 8) return false;
    int listNum = 0;
    const char* listPtr = GetLiveStorageList(pPlayer, storageCode, listNum);
    if (!listPtr) return false;

    for (int i = 0; i < listNum; ++i) {
        const char* entry = listPtr + (size_t)i * 50;
        if (*(const uint8_t*)(entry + 0) != 0 && *(const uint16_t*)(entry + 17) == itemSerial) {
            outSlot = (storageCode == 0) ? *(const uint8_t*)(entry + 2) : (uint8_t)i;
            if (outUid)        *outUid        = *(const uint64_t*)(entry + 24);
            if (outTableCode)  *outTableCode  = *(const uint8_t*)(entry + 1);
            if (outNativeLock) *outNativeLock = *(const uint8_t*)(entry + 19);
            return true;
        }
    }
    return false;
}

static bool FindLiveItemAtSlot(uintptr_t pPlayer, uint32_t charSerial, uint8_t storageType, uint8_t slotIndex,
                               LiveStorageItem& outItem) {
    if (storageType == 0) {
        if (slotIndex >= 100) return false;
        int listNum = 0;
        const char* listPtr = GetLiveStorageList(pPlayer, 0, listNum);
        if (!listPtr) return false;
        for (int i = 0; i < listNum; ++i) {
            const char* entry = listPtr + (size_t)i * 50;
            if (*(const uint8_t*)(entry + 0) != 0 && *(const uint8_t*)(entry + 2) == slotIndex) {
                outItem = {
                    0, slotIndex,
                    *(const uint16_t*)(entry + 17),
                    *(const uint64_t*)(entry + 24),
                    *(const uint8_t*)(entry + 1),
                    *(const uint8_t*)(entry + 19)
                };
                return outItem.wSerial != 0xFFFF;
            }
        }
        return false;
    }

    if (storageType == 1) {
        if (slotIndex < 8) {
            int listNum = 0;
            const char* listPtr = GetLiveStorageList(pPlayer, 1, listNum);
            if (!listPtr || slotIndex >= listNum) return false;
            const char* entry = listPtr + (size_t)slotIndex * 50;
            if (*(const uint8_t*)(entry + 0) == 0) return false;
            outItem = {
                1, slotIndex,
                *(const uint16_t*)(entry + 17),
                *(const uint64_t*)(entry + 24),
                *(const uint8_t*)(entry + 1),
                *(const uint8_t*)(entry + 19)
            };
            return outItem.wSerial != 0xFFFF;
        }
        if (slotIndex <= 14) {
            uint8_t embIdx = (uint8_t)(slotIndex - 8);
            int listNum = 0;
            const char* listPtr = GetLiveStorageList(pPlayer, 2, listNum);
            if (!listPtr || embIdx >= listNum) return false;
            const char* entry = listPtr + (size_t)embIdx * 50;
            if (*(const uint8_t*)(entry + 0) == 0) return false;
            outItem = {
                1, slotIndex,
                *(const uint16_t*)(entry + 17),
                *(const uint64_t*)(entry + 24),
                *(const uint8_t*)(entry + 1),
                *(const uint8_t*)(entry + 19)
            };
            return outItem.wSerial != 0xFFFF;
        }
        if (slotIndex == 15) {
            char mountItem[50]{};
            bool mountEquipped = false;
            if (MountSystem::GetLoadedItem(charSerial, mountItem, mountEquipped) && mountEquipped) {
                outItem = {
                    1, 15,
                    *(const uint16_t*)(mountItem + 17),
                    *(const uint64_t*)(mountItem + 24),
                    *(const uint8_t*)(mountItem + 1),
                    *(const uint8_t*)(mountItem + 19)
                };
                return outItem.wSerial != 0xFFFF;
            }
            return false;
        }
    }

    return false;
}

static bool IsUidLocked(uint32_t charSerial, uint64_t lnUID) {
    if (lnUID == 0) return false;
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto itLoad = g_LoadStatus.find(charSerial);
    if (itLoad != g_LoadStatus.end() && itLoad->second == LoadStatus::LoadFailed) {
        return true;
    }
    auto it = g_PlayerLocks.find(charSerial);
    if (it != g_PlayerLocks.end()) {
        for (const auto& rec : it->second) {
            if (rec.itemKey == lnUID) return true;
        }
    }
    return false;
}

// Check if a slot has a legacy lock record with itemKey == 0 (never matches a different live UID -> IL-H01).
static bool IsLegacySlotLockedWithoutUid(uint32_t charSerial, uint8_t storageType, uint8_t slotIndex) {
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto it = g_PlayerLocks.find(charSerial);
    if (it != g_PlayerLocks.end()) {
        for (const auto& rec : it->second) {
            if (rec.storageType == storageType && rec.slotIndex == slotIndex && rec.itemKey == 0) {
                return true;
            }
        }
    }
    return false;
}

static bool IsLiveSlotLocked(uint32_t charSerial, uintptr_t pPlayer, uint8_t storageCode, uint16_t itemSerial) {
    if (itemSerial == 0xFFFF || storageCode > 4) return false;
    if (IsPlayerLoadFailed(charSerial)) return true; // Fail-closed (IL-H02)

    uint8_t liveSlot = 0;
    uint64_t liveUid = 0;
    if (FindLiveItemBySerial(pPlayer, storageCode, itemSerial, liveSlot, &liveUid)) {
        // When live item has a permanent m_lnUID, match strictly by UID (never shadow-lock an unrelated item at same slot: IL-H01).
        if (liveUid != 0) {
            if (IsUidLocked(charSerial, liveUid)) return true;
            if (storageCode == 0) return IsLegacySlotLockedWithoutUid(charSerial, 0, liveSlot);
            if (storageCode == 1) return IsLegacySlotLockedWithoutUid(charSerial, 1, liveSlot);
            if (storageCode == 2) {
                return IsLegacySlotLockedWithoutUid(charSerial, 2, liveSlot) ||
                       IsLegacySlotLockedWithoutUid(charSerial, 1, (uint8_t)(8 + liveSlot));
            }
            return false; // storageCode 3 (Force) / 4 (Animus) already checked by UID above
        }

        // Fallback only when live item has no UID (lnUID == 0)
        if (storageCode == 0) return IsItemLocked(charSerial, 0, liveSlot) || IsSerialLocked(charSerial, itemSerial);
        if (storageCode == 1) return IsItemLocked(charSerial, 1, liveSlot) || IsSerialLocked(charSerial, itemSerial);
        if (storageCode == 2) {
            return IsItemLocked(charSerial, 2, liveSlot) ||
                   IsItemLocked(charSerial, 1, (uint8_t)(8 + liveSlot)) ||
                   IsSerialLocked(charSerial, itemSerial);
        }
        return IsSerialLocked(charSerial, itemSerial);
    }

    // Mount Slot 15 check
    if (storageCode == 1 || storageCode == 2) {
        char mountItem[50]{};
        bool mountEquipped = false;
        if (MountSystem::GetLoadedItem(charSerial, mountItem, mountEquipped) && mountEquipped &&
            *(const uint16_t*)(mountItem + 17) == itemSerial) {
            uint64_t mountUid = *(const uint64_t*)(mountItem + 24);
            if (mountUid != 0) {
                return IsUidLocked(charSerial, mountUid) || IsLegacySlotLockedWithoutUid(charSerial, 1, 15);
            }
            return IsItemLocked(charSerial, 1, 15) || IsSerialLocked(charSerial, itemSerial);
        }
    }

    return false;
}

static bool IsPosLocked(uint32_t charSerial, uintptr_t pPlayer, const _STORAGE_POS_INDIV& pos) {
    return IsLiveSlotLocked(charSerial, pPlayer, pos.byStorageCode, pos.wItemSerial);
}

static bool HasLockedItemInDirectTrade(uint32_t charSerial, uintptr_t pPlayer) {
    if (!pPlayer) return false;
    const char* pNodes = reinterpret_cast<const char*>(pPlayer + kCPlayerDTradeNodesOffset);
    if (IsBadReadPtr(pNodes, kDTradeNodeStride * kDTradeMaxNodes)) return false;
    for (int i = 0; i < kDTradeMaxNodes; ++i) {
        const char* node = pNodes + (size_t)i * kDTradeNodeStride;
        uint8_t bLoad = *(const uint8_t*)(node + 0);
        if (!bLoad) continue;
        uint8_t storageCode = *(const uint8_t*)(node + 1);
        uint32_t dwSerial   = *(const uint32_t*)(node + 4);
        if (IsLiveSlotLocked(charSerial, pPlayer, storageCode, (uint16_t)dwSerial)) {
            return true;
        }
    }
    return false;
}

static bool IsUnitKeySlotLocked(uint32_t charSerial, uintptr_t pPlayer, uint8_t unitSlotIndex) {
    if (IsPlayerLoadFailed(charSerial)) return true;
    int bagNum = 0;
    const char* bagPtr = GetLiveStorageList(pPlayer, 0, bagNum);
    if (!bagPtr) return false;
    for (int i = 0; i < bagNum; ++i) {
        const char* e = bagPtr + (size_t)i * 50;
        if (*(const uint8_t*)(e + 0) != 0 &&
            *(const uint8_t*)(e + 1) == 25 && // tbl_code_key (UnitKey)
            *(const uint32_t*)(e + 13) == (uint32_t)unitSlotIndex) {
            uint16_t wSerial = *(const uint16_t*)(e + 17);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, wSerial)) {
                return true;
            }
        }
    }
    return false;
}

// Reconcile g_PlayerLocks[charSerial] (matched by m_lnUID) with live storage positions & wSerials.
// Must be called with g_LockMutex held; DB updates run atomically in one transaction (IL-C03, IL-M01, IL-M03, IL-H01).
static bool ReconcileLocksLocked(uintptr_t pPlayer, uint32_t charSerial, std::vector<LockRecord>& records,
                                 bool allowLegacyUidMigration, bool pruneOrphans) {
    if (records.empty() || !pPlayer) return false;

    std::unordered_set<uint64_t> allLiveUids;
    bool bagReadable = false;
    bool mountReadable = false;
    auto liveItems = CollectLivePlayerItems(pPlayer, charSerial, &allLiveUids, &bagReadable, &mountReadable);
    bool anyChanged = false;

    // Count live bag items sharing m_byClientIndex == 0 to detect TransInCon unequip/swap collisions (IL-C03)
    int bagSlotZeroCount = 0;
    bool occupiedBagSlots[100]{};
    for (const auto& item : liveItems) {
        if (item.storageType == 0 && item.slotIndex < 100) {
            occupiedBagSlots[item.slotIndex] = true;
            if (item.slotIndex == 0) ++bagSlotZeroCount;
        }
    }

    std::vector<PendingSlotMove> moves;
    std::vector<size_t> deferredBagZeroRecs;
    std::vector<size_t> orphanIndices;

    for (size_t i = 0; i < records.size(); ++i) {
        LockRecord& r = records[i];
        const LiveStorageItem* matched = nullptr;

        for (const auto& item : liveItems) {
            if (item.lnUID != 0 && item.lnUID == r.itemKey) {
                matched = &item;
                break;
            }
        }

        // One-time legacy migration if pre-Phase2 DB rows stored 16-bit wSerial as ItemKey (IL-M03)
        if (!matched && allowLegacyUidMigration && r.itemKey > 0 && r.itemKey <= 0xFFFF) {
            uint8_t oldStorage = r.storageType;
            uint8_t oldSlot    = r.slotIndex;
            uint8_t targetS    = (oldStorage == 2) ? 1 : oldStorage;
            uint8_t targetSlot = (oldStorage == 2) ? (uint8_t)(8 + oldSlot) : oldSlot;
            for (const auto& item : liveItems) {
                if (item.storageType == targetS && item.slotIndex == targetSlot && item.lnUID != 0) {
                    LockRecord migrated = r;
                    migrated.itemKey     = item.lnUID;
                    migrated.storageType = item.storageType;
                    migrated.slotIndex   = item.slotIndex;
                    if (DbSaveLock(charSerial, migrated)) {
                        if (oldStorage != item.storageType || oldSlot != item.slotIndex) {
                            DbRemoveLock(charSerial, oldStorage, oldSlot);
                        }
                        r.itemKey     = item.lnUID;
                        r.storageType = item.storageType;
                        r.slotIndex   = item.slotIndex;
                        r.liveSerial  = item.wSerial;
                        matched       = &item;
                        anyChanged    = true;
                        LogOp("[ItemLock] Migrated legacy wSerial -> m_lnUID=%llu for charSerial=%u",
                              (unsigned long long)item.lnUID, charSerial);
                    }
                    break;
                }
            }
        }

        if (!matched) {
            // Prune confirmed orphaned lock records (expired timed mounts/items, depleted stacks) (IL-H01)
            bool safeToPruneThis = pruneOrphans && bagReadable &&
                (r.itemKey != 0) &&
                (allLiveUids.find(r.itemKey) == allLiveUids.end()) &&
                (!(r.storageType == 1 && r.slotIndex == 15) || mountReadable);
            if (safeToPruneThis) {
                orphanIndices.push_back(i);
            }
            continue;
        }

        if (r.liveSerial != matched->wSerial) {
            r.liveSerial = matched->wSerial;
            anyChanged = true;
        }

        if (r.storageType != matched->storageType || r.slotIndex != matched->slotIndex) {
            // Guard against _STORAGE_LIST::TransInCon setting m_byClientIndex = 0 before AlterItemSlotRequest (IL-C03)
            if (matched->storageType == 0 && matched->slotIndex == 0 && bagSlotZeroCount > 1) {
                deferredBagZeroRecs.push_back(i);
            } else {
                moves.push_back({
                    i, r.itemKey,
                    r.storageType, r.slotIndex,
                    matched->storageType, matched->slotIndex,
                    r.lockState, r.unlockEpoch
                });
            }
        }
    }

    // Handle swap case where a normal move (e.g. Bag -> Equip/Mount) targets the old slot of a deferredBagZero item
    if (!deferredBagZeroRecs.empty() && !moves.empty()) {
        // Track bag slots currently locked or occupied, plus bag slots just vacated by normal moves
        bool reservedBag[100]{};
        for (int s = 0; s < 100; ++s) reservedBag[s] = occupiedBagSlots[s];
        for (const auto& rec : records) {
            if (rec.storageType == 0 && rec.slotIndex < 100) reservedBag[rec.slotIndex] = true;
        }
        std::vector<uint8_t> vacatedBagSlots;
        for (const auto& m : moves) {
            if (m.oldStorage == 0 && m.oldSlot < 100 && !occupiedBagSlots[m.oldSlot]) {
                reservedBag[m.oldSlot] = false;
                vacatedBagSlots.push_back(m.oldSlot);
            }
            if (m.newStorage == 0 && m.newSlot < 100) {
                reservedBag[m.newSlot] = true;
            }
        }

        for (size_t defIdx : deferredBagZeroRecs) {
            const LockRecord& defRec = records[defIdx];
            bool blocksNormalMove = false;
            for (const auto& m : moves) {
                if (m.newStorage == defRec.storageType && m.newSlot == defRec.slotIndex) {
                    blocksNormalMove = true;
                    break;
                }
            }
            if (!blocksNormalMove) continue;

            // Pick a guaranteed empty, non-colliding bag slot (preferring just-vacated swap slot)
            uint8_t tempSlot = 0xFF;
            for (uint8_t vs : vacatedBagSlots) {
                if (!reservedBag[vs]) {
                    tempSlot = vs;
                    break;
                }
            }
            if (tempSlot == 0xFF) {
                for (uint8_t s = 1; s < 100; ++s) {
                    if (!reservedBag[s]) {
                        tempSlot = s;
                        break;
                    }
                }
            }
            if (tempSlot != 0xFF) {
                reservedBag[tempSlot] = true;
                moves.push_back({
                    defIdx, defRec.itemKey,
                    defRec.storageType, defRec.slotIndex,
                    0, tempSlot,
                    defRec.lockState, defRec.unlockEpoch
                });
            }
        }
    }

    // 1. Delete confirmed orphans BEFORE applying moves so vacated slots are clean in DB
    if (!orphanIndices.empty()) {
        std::vector<bool> erased(records.size(), false);
        bool anyErased = false;
        for (size_t idx : orphanIndices) {
            const auto& r = records[idx];
            if (DbRemoveLockByKey(charSerial, r.itemKey, r.storageType, r.slotIndex)) {
                erased[idx] = true;
                anyErased = true;
                anyChanged = true;
                LogOp("[ItemLock] Pruned orphaned lock: charSerial=%u, storage=%u, slot=%u, uid=%llu",
                      charSerial, (unsigned)r.storageType, (unsigned)r.slotIndex, (unsigned long long)r.itemKey);
            }
        }
        // Remap PendingSlotMove::recIndex if any records were erased
        if (anyErased) {
            std::vector<size_t> oldToNew(records.size(), (size_t)-1);
            std::vector<LockRecord> kept;
            kept.reserve(records.size());
            for (size_t i = 0; i < records.size(); ++i) {
                if (!erased[i]) {
                    oldToNew[i] = kept.size();
                    kept.push_back(records[i]);
                }
            }
            records.swap(kept);
            for (auto& m : moves) {
                m.recIndex = oldToNew[m.recIndex];
            }
        }
    }

    // 2. Apply all non-colliding slot moves atomically in a single SQL transaction (zero staging overflow, zero silent swaps)
    if (!moves.empty()) {
        std::vector<bool> isMovingRec(records.size(), false);
        for (const auto& m : moves) {
            if (m.recIndex < records.size()) isMovingRec[m.recIndex] = true;
        }
        std::unordered_set<uint16_t> occupiedStatic;
        for (size_t i = 0; i < records.size(); ++i) {
            if (!isMovingRec[i]) {
                occupiedStatic.insert((uint16_t)((records[i].storageType << 8) | records[i].slotIndex));
            }
        }
        std::unordered_set<uint16_t> claimedTargets;
        std::vector<PendingSlotMove> safeMoves;
        safeMoves.reserve(moves.size());
        for (const auto& m : moves) {
            if (m.recIndex >= records.size()) continue;
            uint16_t dstKey = (uint16_t)((m.newStorage << 8) | m.newSlot);
            if (occupiedStatic.count(dstKey) || claimedTargets.count(dstKey)) {
                continue; // Never violate PK (CharSerial, StorageType, SlotIndex)
            }
            claimedTargets.insert(dstKey);
            safeMoves.push_back(m);
        }

        if (!safeMoves.empty() && DbApplySlotMovesAtomic(charSerial, safeMoves)) {
            for (const auto& m : safeMoves) {
                records[m.recIndex].storageType = m.newStorage;
                records[m.recIndex].slotIndex   = m.newSlot;
            }
            anyChanged = true;
        }
    }

    return anyChanged;
}

void ReconcilePlayerLocks(void* pPlayer, bool notifyClient) {
    if (!IsEnabled()) return;
    unsigned int clientIndex = 0;
    uint32_t charSerial = 0;
    if (!ResolveClientAndSerial(pPlayer, clientIndex, charSerial)) return;

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
        auto it = g_PlayerLocks.find(charSerial);
        if (it == g_PlayerLocks.end() || it->second.empty()) return;
        changed = ReconcileLocksLocked(reinterpret_cast<uintptr_t>(pPlayer), charSerial, it->second, false, true);
    }

    if (changed && notifyClient) {
        SendStateNotify(clientIndex, charSerial);
    }
}

bool CheckEquipBagItemAllowed(void* pPlayer, uint16_t bagSerial, bool isMount) {
    if (!IsEnabled() || IsEquipToggleAllowed()) return true;
    unsigned int clientIndex = 0;
    uint32_t charSerial = 0;
    if (!ResolveClientAndSerial(pPlayer, clientIndex, charSerial)) return true;
    if (IsPlayerLoadFailed(charSerial)) {
        SendErrorNotify(clientIndex, 4380);
        return false;
    }

    uintptr_t pPtr = reinterpret_cast<uintptr_t>(pPlayer);
    uint8_t bagSlot = 0;
    uint64_t bagUid = 0;
    uint8_t tableCode = 0xFF;
    if (FindLiveItemBySerial(pPtr, 0, bagSerial, bagSlot, &bagUid, &tableCode)) {
        if (IsLiveSlotLocked(charSerial, pPtr, 0, bagSerial)) {
            SendErrorNotify(clientIndex, 4380);
            return false;
        }
        // Native pc_EquipPart swaps with m_dbEquip[tableCode] if !isMount && tableCode < 8.
        // Mount items share tableCode 7 (Cloak) but target Mount Slot 15 (checked in Detour_pc_EquipPart: IL-M04).
        if (!isMount && tableCode < 8) {
            LiveStorageItem existing{};
            if (FindLiveItemAtSlot(pPtr, charSerial, 1, tableCode, existing) &&
                IsLiveSlotLocked(charSerial, pPtr, 1, existing.wSerial)) {
                SendErrorNotify(clientIndex, 4380);
                return false;
            }
        }
    }
    return true;
}

bool CheckEmbellishItemAllowed(void* pPlayer, uint16_t bagSerial, uint16_t changeSerial) {
    if (!IsEnabled() || IsEquipToggleAllowed()) return true;
    unsigned int clientIndex = 0;
    uint32_t charSerial = 0;
    if (!ResolveClientAndSerial(pPlayer, clientIndex, charSerial)) return true;
    if (IsPlayerLoadFailed(charSerial)) {
        SendErrorNotify(clientIndex, 4380);
        return false;
    }

    uintptr_t pPtr = reinterpret_cast<uintptr_t>(pPlayer);
    if (IsLiveSlotLocked(charSerial, pPtr, 0, bagSerial)) {
        SendErrorNotify(clientIndex, 4380);
        return false;
    }
    if (changeSerial != 0xFFFF && IsLiveSlotLocked(charSerial, pPtr, 2, changeSerial)) {
        SendErrorNotify(clientIndex, 4380);
        return false;
    }
    return true;
}

bool CheckOffPartItemAllowed(void* pPlayer, uint8_t storageCode, uint16_t itemSerial) {
    if (!IsEnabled() || IsEquipToggleAllowed()) return true;
    unsigned int clientIndex = 0;
    uint32_t charSerial = 0;
    if (!ResolveClientAndSerial(pPlayer, clientIndex, charSerial)) return true;
    if (IsPlayerLoadFailed(charSerial)) {
        SendErrorNotify(clientIndex, 4380);
        return false;
    }

    uintptr_t pPtr = reinterpret_cast<uintptr_t>(pPlayer);
    if (IsLiveSlotLocked(charSerial, pPtr, storageCode, itemSerial)) {
        SendErrorNotify(clientIndex, 4380);
        return false;
    }
    return true;
}

// ── Player Lifecycle ──────────────────────────────────────────────────────────
static void CleanupStaleClientMappingLocked(unsigned int clientIndex, uint32_t newCharSerial) {
    auto itOld = g_ClientToSerial.find(clientIndex);
    if (itOld != g_ClientToSerial.end() && itOld->second != 0 && itOld->second != newCharSerial) {
        uint32_t oldChar = itOld->second;
        bool stillMappedElsewhere = false;
        for (const auto& kv : g_ClientToSerial) {
            if (kv.first != clientIndex && kv.second == oldChar) {
                stillMappedElsewhere = true;
                break;
            }
        }
        if (!stillMappedElsewhere) {
            g_PlayerLocks.erase(oldChar);
            g_LoadStatus.erase(oldChar);
            g_LastLoadRetryTick.erase(oldChar);
        }
    }
    g_ClientToSerial[clientIndex] = newCharSerial;
}

void OnPlayerEnterWorld(unsigned int clientIndex, uint32_t charSerial) {
    {
        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
        CleanupStaleClientMappingLocked(clientIndex, charSerial);
    }

    std::vector<LockRecord> loaded;
    bool dbOk = false;
    try {
        dbOk = DbLoadPlayerLocks(charSerial, loaded);
    } catch (...) {
        dbOk = false;
    }

    if (!dbOk) {
        SynaptixLog("[ItemLock] OnPlayerEnterWorld: DB load failed; marking LoadFailed (fail-closed) for retry.");
        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
        g_LoadStatus[charSerial] = LoadStatus::LoadFailed;
        g_LastLoadRetryTick[charSerial] = GetTickCount64();
        g_PlayerLocks.erase(charSerial);
        return;
    }

    // Filter expired unlocking records
    int64_t nowUtc = (int64_t)time(nullptr);
    std::vector<LockRecord> active;
    for (const auto& rec : loaded) {
        if (rec.lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking && rec.unlockEpoch <= nowUtc) {
            bool removed = false;
            try {
                removed = DbRemoveExpiredUnlock(charSerial, rec.itemKey, rec.storageType, rec.slotIndex, nowUtc);
            } catch (...) {
                removed = false;
            }
            if (!removed) {
                active.push_back(rec);
            }
        } else {
            active.push_back(rec);
        }
    }

    uintptr_t pPlayer = ResolvePlayerPtr(clientIndex);
    {
        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
        ReconcileLocksLocked(pPlayer, charSerial, active, true, true);
        g_PlayerLocks[charSerial] = active;
        g_LoadStatus[charSerial]  = LoadStatus::Loaded;
        g_LastLoadRetryTick.erase(charSerial);
    }

    SendStateNotify(clientIndex, charSerial);
}

void OnPlayerLeaveWorld(unsigned int clientIndex, uint32_t charSerial) {
    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
    auto it = g_ClientToSerial.find(clientIndex);
    if (it != g_ClientToSerial.end() && it->second == charSerial) {
        g_ClientToSerial.erase(it);
    }
    g_PlayerLocks.erase(charSerial);
    g_LoadStatus.erase(charSerial);
    g_LastLoadRetryTick.erase(charSerial);
}

void OnPlayerNetClose(void* pPlayer) {
    unsigned int clientIndex = 0;
    uint32_t charSerial = 0;
    if (ResolveClientAndSerial(pPlayer, clientIndex, charSerial)) {
        OnPlayerLeaveWorld(clientIndex, charSerial);
    }
}

// Drain async [85, 17] DB write completions & expired-unlock notifications strictly on CMainThread (IL-C04 / ZS.2)
void OnMainLoopTick() {
    if (!IsEnabled()) {
        g_AsyncWriteResults.Clear();
        return;
    }

    // 1. Drain completed async [85, 17] DB operations every tick (zero 200ms latency)
    if (!g_AsyncWriteResults.Empty()) {
        std::vector<AsyncDbResult> completed;
        completed.reserve(32);
        g_AsyncWriteResults.Drain(completed, 128);
        for (const auto& res : completed) {
            bool notifyClient = false;
            {
                std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
                g_PendingAsyncWriteChars.erase(res.charSerial);

                auto itStatus = g_LoadStatus.find(res.charSerial);
                auto itMap    = g_ClientToSerial.find(res.clientIndex);
                bool stillMapped = (itStatus != g_LoadStatus.end() &&
                                    itStatus->second == LoadStatus::Loaded &&
                                    itMap != g_ClientToSerial.end() &&
                                    itMap->second == res.charSerial);
                if (stillMapped) {
                    notifyClient = true;
                    if (res.dbOk) {
                        auto& records = g_PlayerLocks[res.charSerial];
                        if (res.op == AsyncOpKind::SaveLock) {
                            auto itRec = std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
                                return (res.record.itemKey != 0 && r.itemKey == res.record.itemKey) ||
                                       (r.storageType == res.record.storageType && r.slotIndex == res.record.slotIndex);
                            });
                            LockRecord applied{};
                            applied.storageType = res.record.storageType;
                            applied.slotIndex   = res.record.slotIndex;
                            applied.itemKey     = res.record.itemKey;
                            applied.liveSerial  = res.record.liveSerial;
                            applied.lockState   = res.record.lockState;
                            applied.unlockEpoch = res.record.unlockEpoch;
                            if (itRec != records.end()) {
                                *itRec = applied;
                            } else if (res.isNewInsert) {
                                records.push_back(applied);
                            }
                        } else if (res.op == AsyncOpKind::RemoveLockByKey) {
                            records.erase(std::remove_if(records.begin(), records.end(), [&](const LockRecord& r) {
                                if (res.record.itemKey != 0) {
                                    return r.itemKey == res.record.itemKey ||
                                           (r.storageType == res.record.storageType && r.slotIndex == res.record.slotIndex);
                                }
                                return r.storageType == res.record.storageType && r.slotIndex == res.record.slotIndex;
                            }), records.end());
                        } else if (res.op == AsyncOpKind::RemoveExpiredUnlock) {
                            records.erase(std::remove_if(records.begin(), records.end(), [&](const LockRecord& r) {
                                return r.lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking &&
                                       r.unlockEpoch <= res.nowUtc;
                            }), records.end());
                            uintptr_t pPlr = ResolvePlayerPtr(res.clientIndex);
                            if (pPlr && *(const uint32_t*)(pPlr + kCPlayerObjSerialOffset) == res.charSerial) {
                                ReconcileLocksLocked(pPlr, res.charSerial, records, false, true);
                            }
                        }
                    }
                }
            }

            if (notifyClient) {
                uintptr_t pPlayer = ResolvePlayerPtr(res.clientIndex);
                if (pPlayer && *(const uint32_t*)(pPlayer + kCPlayerObjSerialOffset) == res.charSerial) {
                    if (!res.dbOk) {
                        SendErrorNotify(res.clientIndex, 4380);
                    }
                    SendStateNotify(res.clientIndex, res.charSerial);
                }
            }
        }
    }

    // 2. Rate-limited drain for background TimerWorker expired-unlock notifications
    static uint64_t s_lastDrainMs = 0;
    uint64_t nowMs = GetTickCount64();
    if (nowMs - s_lastDrainMs < 200) return;
    s_lastDrainMs = nowMs;

    std::vector<uint32_t> pendingChars;
    {
        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
        if (g_PendingNotifyChars.empty()) return;
        pendingChars.swap(g_PendingNotifyChars);
    }

    std::sort(pendingChars.begin(), pendingChars.end());
    pendingChars.erase(std::unique(pendingChars.begin(), pendingChars.end()), pendingChars.end());

    for (uint32_t charSerial : pendingChars) {
        unsigned int clientIdx = kMaxPlayers;
        {
            std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
            for (const auto& kv : g_ClientToSerial) {
                if (kv.second == charSerial) {
                    clientIdx = kv.first;
                    break;
                }
            }
        }
        if (clientIdx >= kMaxPlayers) continue;

        // Re-verify live CPlayer identity on CMainThread before sending
        uintptr_t pPlayer = ResolvePlayerPtr(clientIdx);
        if (!pPlayer) continue;
        if (*(const uint32_t*)(pPlayer + kCPlayerObjSerialOffset) != charSerial) continue;

        SendStateNotify(clientIdx, charSerial);
    }
}

// ── Packet Interception & Security Enforcement ────────────────────────────────
static void ResolveClientTargetSlot(uintptr_t pPlayer, uint32_t charSerial,
                                    const ItemLockProtocol::ActionRequest* req,
                                    uint8_t& outStorage, uint8_t& outSlot,
                                    LiveStorageItem& outLiveItem, bool& outHasLive) {
    outStorage = req->storageType;
    outSlot    = req->slotIndex;
    outHasLive = false;

    // Inventory (storageType == 0): resolve by itemSerial FIRST to eliminate the 5s [13,16] batching window (IL-H03)
    if (req->storageType == 0 && ItemLockProtocol::IsValidItemSerial(req->itemSerial)) {
        uint8_t bagSlot = 0;
        uint64_t bagUid = 0;
        uint8_t tableCode = 0;
        uint8_t nativeLock = 0;
        if (FindLiveItemBySerial(pPlayer, 0, (uint16_t)req->itemSerial, bagSlot, &bagUid, &tableCode, &nativeLock)) {
            outSlot = bagSlot;
            outLiveItem = { 0, bagSlot, (uint16_t)req->itemSerial, bagUid, tableCode, nativeLock };
            outHasLive = true;
            return;
        }
    }

    // Embellish (storageType == 1, slotIndex 8..14): REQUIRE live serial match in m_dbEmbellish (IL-M06)
    // Never fall back to m_dbEmbellish[slotIndex - 8], which conflates typed UI slots with packed server indices.
    if (req->storageType == 1 && req->slotIndex >= 8 && req->slotIndex <= 14) {
        if (ItemLockProtocol::IsValidItemSerial(req->itemSerial)) {
            uint8_t embIdx = 0;
            if (FindLiveItemBySerial(pPlayer, 2, (uint16_t)req->itemSerial, embIdx)) {
                outSlot = (uint8_t)(8 + embIdx);
                outHasLive = FindLiveItemAtSlot(pPlayer, charSerial, 1, outSlot, outLiveItem);
            }
        }
        return;
    }

    outHasLive = FindLiveItemAtSlot(pPlayer, charSerial, outStorage, outSlot, outLiveItem);
}

static std::vector<LockRecord>::iterator FindMatchingLockRecord(
    std::vector<LockRecord>& records, uint8_t targetStorage, uint8_t targetSlot,
    uint32_t reqSerial, uint64_t liveUid) {

    // 1. Prefer exact UID match if we resolved a live item
    if (liveUid != 0) {
        auto itUid = std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
            return r.itemKey == liveUid;
        });
        if (itUid != records.end()) return itUid;
    }

    // 2. For Embellish (8..14), match by liveSerial first since UI slot != packed server index
    if (targetStorage == 1 && targetSlot >= 8 && targetSlot <= 14) {
        if (ItemLockProtocol::IsValidItemSerial(reqSerial)) {
            auto itEmb = std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
                return r.storageType == 1 && r.slotIndex >= 8 && r.slotIndex <= 14 &&
                       r.liveSerial != 0xFFFF && r.liveSerial == (uint16_t)reqSerial;
            });
            if (itEmb != records.end()) return itEmb;
        }
        return std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
            return r.storageType == targetStorage && r.slotIndex == targetSlot;
        });
    }

    // 3. For Inventory (0), match by liveSerial if slot moved within the 5s [13,16] batching window (IL-H03)
    if (targetStorage == 0 && ItemLockProtocol::IsValidItemSerial(reqSerial)) {
        auto itSer = std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
            return r.storageType == 0 && r.liveSerial != 0xFFFF && r.liveSerial == (uint16_t)reqSerial;
        });
        if (itSer != records.end()) return itSer;
    }

    // 4. Exact slot match
    return std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
        return r.storageType == targetStorage && r.slotIndex == targetSlot;
    });
}

bool OnClientPacket(unsigned int n, const void* pMsgHeader, void* pMsg) {
    if (!pMsgHeader) return false;

    try {
        const auto* hdr = reinterpret_cast<const WireMsgHeader*>(pMsgHeader);
        if (hdr->m_wSize < sizeof(WireMsgHeader)) return false;

        size_t payloadBytes = (size_t)hdr->m_wSize - sizeof(WireMsgHeader);
        uint8_t byType0 = hdr->m_byType[0];
        uint8_t byType1 = hdr->m_byType[1];

        // 1. Fast-path filter: verified ZoneServer wire opcodes
        bool isCustomReq          = (byType0 == ItemLockProtocol::PacketType0 && byType1 == ItemLockProtocol::PacketType1);
        bool isDropReq            = (byType0 == 7  && byType1 == 5);   // ThrowStorageRequest
        bool isUsePotionReq       = (byType0 == 7  && byType1 == 7);   // UsePotionRequest
        bool isMakeReq            = (byType0 == 7  && byType1 == 15);  // MakeItemRequest
        bool isUpgReq             = (byType0 == 7  && byType1 == 17);  // UpgradeItemRequest
        bool isDowngradeReq       = (byType0 == 7  && byType1 == 19);  // DownGradeItemRequest
        bool isAddBagReq          = (byType0 == 7  && byType1 == 21);  // AddBagRequest
        bool isRecoverExpReq      = (byType0 == 7  && byType1 == 26);  // UseRecoverLossExpItemRequest
        bool isCombineReq         = (byType0 == 7  && byType1 == 28);  // CombineItemRequest
        bool isExchangeReq        = (byType0 == 7  && byType1 == 30);  // ExchangeItemRequest
        bool isCombineExReq       = (byType0 == 7  && byType1 == 32);  // CombineExItemRequest
        bool isCombineExAcceptReq = (byType0 == 7  && byType1 == 35);  // CombineExItemAcceptRequest
        bool isFireCrackerReq     = (byType0 == 7  && byType1 == 37);  // UseFireCrackerItemRequest
        bool isSoccerBallReq      = (byType0 == 7  && byType1 == 46);  // UseSoccerBallItemRequest
        bool isRadarReq           = (byType0 == 7  && byType1 == 49);  // UseRadarItemRequest
        bool isRecallTeleportReq  = (byType0 == 7  && byType1 == 63);  // UseRecallTeleportItemRequest
        bool isRenameCashReq      = (byType0 == 7  && byType1 == 66);  // CharacterRenameCash
        bool isTalikExReq         = (byType0 == 7  && byType1 == 75);  // TalikCrystalExchangeRequest
        bool isSellReq            = (byType0 == 12 && byType1 == 4);   // SellStoreRequest
        bool isPvpTalikReq        = (byType0 == 12 && byType1 == 21);  // PvpCashRecorverWithTalik
        bool isForceInvenReq      = (byType0 == 13 && byType1 == 2);   // ForceInvenChangeRequest
        bool isAnimusInvenReq     = (byType0 == 13 && byType1 == 4);   // AnimusInvenChangeRequest
        bool isResDivReq          = (byType0 == 13 && byType1 == 8);   // ResDivisionRequest
        bool isPotionDivReq       = (byType0 == 13 && byType1 == 14);  // PotionSocketDivisionRequest
        bool isOreCutReq          = (byType0 == 14 && byType1 == 9);   // ResCuttingRequest
        bool isMakeTowerReq       = (byType0 == 17 && byType1 == 18);  // MakeTowerRequest
        bool isMakeTrapReq        = (byType0 == 17 && byType1 == 27);  // MakeTrapRequest
        bool isTradeAddReq        = (byType0 == 18 && byType1 == 13);  // DTradeAddRequest
        bool isTradeOkReq         = (byType0 == 18 && byType1 == 22);  // DTradeOKRequest
        bool isUnitSellReq        = (byType0 == 23 && byType1 == 3);   // UnitSellRequest
        bool isAuctionRegReq      = (byType0 == 30 && byType1 == 3);   // ATradeRegItemRequest
        bool isTrunkReq           = (byType0 == 34 && (byType1 >= 14 && byType1 <= 16)); // TrunkIoMove/Swap/Merge
        bool isDarkHoleOpenReq    = (byType0 == 35 && byType1 == 201); // DarkHoleOpenRequest
        bool isPostReq            = (byType0 == 58 && byType1 == 1);   // PostSendRequest
        bool isLoginReq           = (byType0 == 3  && (byType1 == 1 || byType1 == 3 || byType1 == 5));

        if (!isCustomReq && !isDropReq && !isUsePotionReq && !isMakeReq && !isUpgReq && !isDowngradeReq &&
            !isAddBagReq && !isRecoverExpReq && !isCombineReq && !isExchangeReq && !isCombineExReq &&
            !isCombineExAcceptReq && !isFireCrackerReq && !isSoccerBallReq && !isRadarReq &&
            !isRecallTeleportReq && !isRenameCashReq && !isTalikExReq && !isSellReq && !isPvpTalikReq &&
            !isForceInvenReq && !isAnimusInvenReq && !isResDivReq && !isPotionDivReq && !isOreCutReq &&
            !isMakeTowerReq && !isMakeTrapReq && !isTradeAddReq && !isTradeOkReq && !isUnitSellReq &&
            !isAuctionRegReq && !isTrunkReq && !isDarkHoleOpenReq && !isPostReq && !isLoginReq) {
            return false;
        }

        // 2. Check if mod is enabled — ALWAYS swallow custom [85, 17] packets so native ClientLineAnalysis never disconnects (IL-C05)
        if (!IsEnabled()) {
            if (isCustomReq) {
                uintptr_t pPlr = ResolvePlayerPtr(n);
                if (pPlr) {
                    uint32_t cs = *(const uint32_t*)(pPlr + kCPlayerObjSerialOffset);
                    if (cs && cs != 0xFFFFFFFF) {
                        SendEmptyStateNotify(n);
                    }
                }
                return true;
            }
            return false;
        }

        // 3. Resolve and validate player
        uintptr_t pPlayer = ResolvePlayerPtr(n);
        if (!pPlayer) return isCustomReq; // Swallow [85, 17] cleanly (IL-C05)

        uint32_t charSerial = *(const uint32_t*)(pPlayer + kCPlayerObjSerialOffset);
        if (!charSerial || charSerial == 0xFFFFFFFF) return isCustomReq;

        // 4. Lazy-load character locks once per session (and rate-limited retry if previously LoadFailed: IL-H02)
        bool needsLoad = false;
        {
            std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
            auto itMap = g_ClientToSerial.find(n);
            bool clientChanged = (itMap == g_ClientToSerial.end() || itMap->second != charSerial);
            auto itStatus = g_LoadStatus.find(charSerial);
            LoadStatus status = (itStatus != g_LoadStatus.end()) ? itStatus->second : LoadStatus::Unloaded;

            if (clientChanged || status == LoadStatus::Unloaded) {
                CleanupStaleClientMappingLocked(n, charSerial);
                needsLoad = true;
            } else if (status == LoadStatus::LoadFailed) {
                uint64_t nowMs = GetTickCount64();
                auto itRetry = g_LastLoadRetryTick.find(charSerial);
                if (itRetry == g_LastLoadRetryTick.end() || (nowMs - itRetry->second) >= 5000) {
                    needsLoad = true;
                }
            } else if (isLoginReq) {
                ReconcileLocksLocked(pPlayer, charSerial, g_PlayerLocks[charSerial], false, true);
            }
        }
        if (needsLoad) {
            OnPlayerEnterWorld(n, charSerial);
        } else if (isLoginReq) {
            SendStateNotify(n, charSerial);
        }

        if (isLoginReq) {
            return false; // let native engine process login/download packet
        }

        // 5. Custom Item Lock Action Request [85, 17]
        if (isCustomReq) {
            {
                static std::unordered_map<uint32_t, uint64_t> g_LastCustomReqTick;
                constexpr uint64_t kCustomReqCooldownMs = 500;
                uint64_t nowMs = GetTickCount64();
                std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
                auto itCooldown = g_LastCustomReqTick.find(charSerial);
                if (itCooldown != g_LastCustomReqTick.end() &&
                    (nowMs - itCooldown->second) < kCustomReqCooldownMs) {
                    return true; // Rate-limited: swallow packet without hitting ODBC
                }
                g_LastCustomReqTick[charSerial] = nowMs;
            }
            if (!pMsg || !HasPayloadSize(payloadBytes, sizeof(uint8_t))) return true;
            uint8_t rawSubOp = *reinterpret_cast<const uint8_t*>(pMsg);
            auto subOp = static_cast<ItemLockProtocol::SubOpcode>(rawSubOp);

            if (subOp == ItemLockProtocol::SubOpcode::C2S_QueryStateReq) {
                bool cacheLoaded = false;
                bool pendingWrite = false;
                std::vector<AsyncLockRecord> expiredToDelete;
                int64_t nowUtc = (int64_t)time(nullptr);
                {
                    std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
                    auto itStatus = g_LoadStatus.find(charSerial);
                    auto itCache  = g_PlayerLocks.find(charSerial);
                    if (itStatus != g_LoadStatus.end() && itStatus->second == LoadStatus::Loaded &&
                        itCache != g_PlayerLocks.end() && g_ClientToSerial[n] == charSerial) {
                        cacheLoaded = true;
                        if (g_PendingAsyncWriteChars.count(charSerial) != 0) {
                            pendingWrite = true;
                        } else {
                            auto& records = itCache->second;
                            for (const auto& rec : records) {
                                if (rec.lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking &&
                                    rec.unlockEpoch <= nowUtc) {
                                    AsyncLockRecord ar{};
                                    ar.storageType = rec.storageType;
                                    ar.slotIndex   = rec.slotIndex;
                                    ar.itemKey     = rec.itemKey;
                                    ar.liveSerial  = rec.liveSerial;
                                    ar.lockState   = rec.lockState;
                                    ar.unlockEpoch = rec.unlockEpoch;
                                    expiredToDelete.push_back(ar);
                                }
                            }
                            if (expiredToDelete.empty()) {
                                ReconcileLocksLocked(pPlayer, charSerial, records, false, true);
                            } else {
                                g_PendingAsyncWriteChars.insert(charSerial);
                            }
                        }
                    }
                }
                if (!cacheLoaded) {
                    OnPlayerEnterWorld(n, charSerial);
                } else if (!expiredToDelete.empty() && !pendingWrite) {
                    bool queued = SynaptixCore::SubmitAsyncDbTask(
                        [n, charSerial, nowUtc, expired = std::move(expiredToDelete)](void* rawHdbc) {
                            SQLHDBC conn = static_cast<SQLHDBC>(rawHdbc);
                            bool allOk = (conn != SQL_NULL_HDBC);
                            if (allOk) {
                                for (const auto& ex : expired) {
                                    if (!DbRemoveExpiredUnlockOnConn(conn, charSerial, ex.itemKey, ex.storageType, ex.slotIndex, nowUtc)) {
                                        allOk = false;
                                    }
                                }
                            }
                            AsyncDbResult res{};
                            res.op          = AsyncOpKind::RemoveExpiredUnlock;
                            res.clientIndex = n;
                            res.charSerial  = charSerial;
                            res.dbOk        = allOk;
                            res.nowUtc      = nowUtc;
                            g_AsyncWriteResults.TryPush(res);
                        });
                    if (!queued) {
                        std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
                        g_PendingAsyncWriteChars.erase(charSerial);
                        SynaptixLog("[ItemLock] Async DB queue overflow on C2S_QueryStateReq.");
                        SendStateNotify(n, charSerial);
                    }
                } else {
                    SendStateNotify(n, charSerial);
                }
                return true;
            }

            if (!HasPayloadSize(payloadBytes, sizeof(ItemLockProtocol::ActionRequest))) {
                return true;
            }

            // Refuse lock mutations while DB state is LoadFailed (IL-H02)
            if (IsPlayerLoadFailed(charSerial)) {
                SendErrorNotify(n, 4380);
                return true;
            }

            auto* req = reinterpret_cast<const ItemLockProtocol::ActionRequest*>(pMsg);
            bool validTarget = (req->storageType == 0 && req->slotIndex < 100) ||
                               (req->storageType == 1 && req->slotIndex <= 15);
            if (!validTarget) {
                SendStateNotify(n, charSerial);
                return true;
            }

            int64_t nowUtc = (int64_t)time(nullptr);
            uint32_t delaySec = 0;
            {
                std::lock_guard<std::mutex> pLock(g_PolicyMutex);
                delaySec = g_Policy.unlockDelaySeconds;
            }

            uint8_t targetStorage = req->storageType;
            uint8_t targetSlot    = req->slotIndex;
            LiveStorageItem resolvedLive{};
            bool hasResolvedLive = false;
            ResolveClientTargetSlot(pPlayer, charSerial, req, targetStorage, targetSlot, resolvedLive, hasResolvedLive);

            std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
            if (g_PendingAsyncWriteChars.count(charSerial) != 0) {
                SendErrorNotify(n, 4380);
                SendStateNotify(n, charSerial);
                return true;
            }
            auto& records = g_PlayerLocks[charSerial];

            if (subOp == ItemLockProtocol::SubOpcode::C2S_LockReq) {
                // Reject locking while in Direct Trade or if native item m_bLock is set (IL-C06)
                if (IsPlayerInDirectTrade(pPlayer)) {
                    SendErrorNotify(n, 4380);
                    SendStateNotify(n, charSerial);
                    return true;
                }
                if (!hasResolvedLive || resolvedLive.lnUID == 0 || resolvedLive.bNativeLock != 0) {
                    if (hasResolvedLive && resolvedLive.bNativeLock != 0) {
                        SendErrorNotify(n, 4380);
                    }
                    SendStateNotify(n, charSerial);
                    return true;
                }
                if (ItemLockProtocol::IsValidItemSerial(req->itemSerial) &&
                    (uint16_t)req->itemSerial != resolvedLive.wSerial) {
                    SendStateNotify(n, charSerial);
                    return true;
                }

                // Match existing record by UID first, then by slot
                auto itExisting = std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
                    return r.itemKey == resolvedLive.lnUID;
                });
                if (itExisting == records.end()) {
                    itExisting = std::find_if(records.begin(), records.end(), [&](const LockRecord& r) {
                        return r.storageType == targetStorage && r.slotIndex == targetSlot;
                    });
                }

                AsyncLockRecord targetRec{};
                targetRec.storageType = targetStorage;
                targetRec.slotIndex   = targetSlot;
                targetRec.itemKey     = resolvedLive.lnUID;
                targetRec.liveSerial  = resolvedLive.wSerial;
                targetRec.lockState   = (uint8_t)ItemLockProtocol::LockState::Locked;
                targetRec.unlockEpoch = 0;
                const bool isNewInsert = (itExisting == records.end());

                g_PendingAsyncWriteChars.insert(charSerial);
                bool queued = SynaptixCore::SubmitAsyncDbTask(
                    [n, charSerial, isNewInsert, targetRec](void* rawHdbc) {
                        SQLHDBC conn = static_cast<SQLHDBC>(rawHdbc);
                        bool ok = (conn != SQL_NULL_HDBC) && DbSaveLockOnConn(conn, charSerial, targetRec);
                        AsyncDbResult res{};
                        res.op          = AsyncOpKind::SaveLock;
                        res.clientIndex = n;
                        res.charSerial  = charSerial;
                        res.dbOk        = ok;
                        res.isNewInsert = isNewInsert;
                        res.record      = targetRec;
                        g_AsyncWriteResults.TryPush(res);
                    });
                if (!queued) {
                    g_PendingAsyncWriteChars.erase(charSerial);
                    SynaptixLog("[ItemLock] Async DB queue overflow on C2S_LockReq.");
                    SendErrorNotify(n, 4380);
                    SendStateNotify(n, charSerial);
                }
            }
            else if (subOp == ItemLockProtocol::SubOpcode::C2S_UnlockReq ||
                     subOp == ItemLockProtocol::SubOpcode::C2S_CancelUnlockReq) {
                const bool isCancel = (subOp == ItemLockProtocol::SubOpcode::C2S_CancelUnlockReq);
                if (!isCancel) {
                    LogOp("[ItemLock] C2S_UnlockReq: charSerial=%u, storage=%u, slot=%u (req=%u), serial=%u, delaySec=%u",
                          charSerial, targetStorage, targetSlot, req->slotIndex, req->itemSerial, delaySec);
                }

                uint64_t liveUid = hasResolvedLive ? resolvedLive.lnUID : 0;
                auto it = FindMatchingLockRecord(records, targetStorage, targetSlot, req->itemSerial, liveUid);
                if (it == records.end()) {
                    SendStateNotify(n, charSerial);
                    return true;
                }

                if (hasResolvedLive && liveUid != 0 && it->itemKey != 0 && it->itemKey != liveUid) {
                    SendStateNotify(n, charSerial);
                    return true;
                }
                if (ItemLockProtocol::IsValidItemSerial(req->itemSerial) &&
                    it->liveSerial != 0xFFFF && it->liveSerial != (uint16_t)req->itemSerial) {
                    SendStateNotify(n, charSerial);
                    return true;
                }

                AsyncLockRecord targetRec{};
                targetRec.storageType = it->storageType;
                targetRec.slotIndex   = it->slotIndex;
                targetRec.itemKey     = it->itemKey;
                targetRec.liveSerial  = it->liveSerial;

                if (!isCancel && delaySec == 0) {
                    g_PendingAsyncWriteChars.insert(charSerial);
                    bool queued = SynaptixCore::SubmitAsyncDbTask(
                        [n, charSerial, targetRec](void* rawHdbc) {
                            SQLHDBC conn = static_cast<SQLHDBC>(rawHdbc);
                            bool ok = (conn != SQL_NULL_HDBC) &&
                                      DbRemoveLockByKeyOnConn(conn, charSerial, targetRec.itemKey,
                                                              targetRec.storageType, targetRec.slotIndex);
                            AsyncDbResult res{};
                            res.op          = AsyncOpKind::RemoveLockByKey;
                            res.clientIndex = n;
                            res.charSerial  = charSerial;
                            res.dbOk        = ok;
                            res.record      = targetRec;
                            g_AsyncWriteResults.TryPush(res);
                        });
                    if (!queued) {
                        g_PendingAsyncWriteChars.erase(charSerial);
                        SynaptixLog("[ItemLock] Async DB queue overflow on C2S_UnlockReq (immediate).");
                        SendErrorNotify(n, 4380);
                        SendStateNotify(n, charSerial);
                    }
                } else {
                    targetRec.lockState = isCancel
                        ? (uint8_t)ItemLockProtocol::LockState::Locked
                        : (uint8_t)ItemLockProtocol::LockState::Unlocking;
                    targetRec.unlockEpoch = isCancel ? 0 : (nowUtc + delaySec);

                    g_PendingAsyncWriteChars.insert(charSerial);
                    bool queued = SynaptixCore::SubmitAsyncDbTask(
                        [n, charSerial, targetRec](void* rawHdbc) {
                            SQLHDBC conn = static_cast<SQLHDBC>(rawHdbc);
                            bool ok = (conn != SQL_NULL_HDBC) && DbSaveLockOnConn(conn, charSerial, targetRec);
                            AsyncDbResult res{};
                            res.op          = AsyncOpKind::SaveLock;
                            res.clientIndex = n;
                            res.charSerial  = charSerial;
                            res.dbOk        = ok;
                            res.isNewInsert = false;
                            res.record      = targetRec;
                            g_AsyncWriteResults.TryPush(res);
                        });
                    if (!queued) {
                        g_PendingAsyncWriteChars.erase(charSerial);
                        SynaptixLog("[ItemLock] Async DB queue overflow on C2S_UnlockReq/Cancel.");
                        SendErrorNotify(n, 4380);
                        SendStateNotify(n, charSerial);
                    }
                }
            }

            return true; // Handled
        }

        // Reject malformed/truncated intercepted packets cleanly
        if (!pMsg) return true;

        // 6. Intercept Item Drop [7, 5] (ThrowStorageRequest)
        if (isDropReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_throw_storage_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _throw_storage_request_clzo*>(pMsg);
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item)) {
                InjectFixedErrorByte(n, 7, 6, 1, 9);
                SendErrorNotify(n, 4381); // "You cannot throw out this item."
                return true;
            }
        }

        // 6b. Intercept Potion / Consumable Use [7, 7] (UsePotionRequest) (IL-C06)
        if (isUsePotionReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_use_potion_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _use_potion_request_clzo*>(pMsg);
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item)) {
                InjectUsePotionError(n, pPlayer, pRecv->Item.wItemSerial, 11);
                SendErrorNotify(n, 4376); // "This is a sealed item."
                return true;
            }
        }

        // 7. Intercept Make / Craft [7, 15] (MakeItemRequest)
        if (isMakeReq) {
            constexpr size_t kHdr = offsetof(_make_item_request_clzo, ipMaterials);
            if (!HasPayloadSize(payloadBytes, kHdr)) return true;
            auto* pRecv = reinterpret_cast<const _make_item_request_clzo*>(pMsg);
            if (!HasVarPayloadSize(payloadBytes, kHdr, pRecv->byMaterialNum, sizeof(_STORAGE_POS_INDIV), 100)) return true;

            if (IsPosLocked(charSerial, pPlayer, pRecv->ipMakeTool)) {
                InjectFixedErrorByte(n, 7, 16, 1, 10);
                SendErrorNotify(n, 5012);
                return true;
            }
            for (uint8_t i = 0; i < pRecv->byMaterialNum; ++i) {
                if (IsPosLocked(charSerial, pPlayer, pRecv->ipMaterials[i])) {
                    InjectFixedErrorByte(n, 7, 16, 1, 10);
                    SendErrorNotify(n, 5012);
                    return true;
                }
            }
        }

        // 8. Intercept Item Upgrade / Talik Enchant [7, 17] (UpgradeItemRequest)
        if (isUpgReq) {
            constexpr size_t kHdr = offsetof(_upgrade_item_request_clzo, m_posUpgJewel);
            if (!HasPayloadSize(payloadBytes, kHdr)) return true;
            auto* pRecv = reinterpret_cast<const _upgrade_item_request_clzo*>(pMsg);
            if (!HasVarPayloadSize(payloadBytes, kHdr, pRecv->byJewelNum, sizeof(_STORAGE_POS_INDIV), 4)) return true;

            if (IsPosLocked(charSerial, pPlayer, pRecv->m_posUpgItem) ||
                IsPosLocked(charSerial, pPlayer, pRecv->m_posTalik) ||
                IsPosLocked(charSerial, pPlayer, pRecv->m_posToolItem)) {
                InjectFixedErrorByte(n, 7, 18, 1, 13);
                SendErrorNotify(n, 5012);
                return true;
            }
            for (uint8_t i = 0; i < pRecv->byJewelNum; ++i) {
                if (IsPosLocked(charSerial, pPlayer, pRecv->m_posUpgJewel[i])) {
                    InjectFixedErrorByte(n, 7, 18, 1, 13);
                    SendErrorNotify(n, 5012);
                    return true;
                }
            }
        }

        // 9. Intercept Item Downgrade [7, 19] (DownGradeItemRequest)
        if (isDowngradeReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_downgrade_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _downgrade_item_request_clzo*>(pMsg);
            if (IsPosLocked(charSerial, pPlayer, pRecv->m_posUpgItem) ||
                IsPosLocked(charSerial, pPlayer, pRecv->m_posTalik) ||
                IsPosLocked(charSerial, pPlayer, pRecv->m_posToolItem)) {
                InjectFixedErrorByte(n, 7, 20, 1, 13);
                SendErrorNotify(n, 5012);
                return true;
            }
        }

        // 9b. Intercept AddBag [7, 21] & Special Consumables [7, 26/37/46/49/63/66] (IL-C06)
        if (isAddBagReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_add_bag_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _add_bag_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wBagItemSerial)) {
                InjectFixedErrorByte(n, 7, 22, 1, 11);
                SendErrorNotify(n, 4376);
                return true;
            }
        }
        if (isRecoverExpReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_use_recover_lossexp_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _use_recover_lossexp_item_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wItemSerial)) {
                InjectFixedErrorByte(n, 7, 27, 1, 0xFF);
                SendErrorNotify(n, 4376);
                return true;
            }
        }
        if (isFireCrackerReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_use_fire_cracker_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _use_fire_cracker_item_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wSerial)) {
                InjectFireCrackerError(n, pRecv->wSerial, -1);
                SendErrorNotify(n, 4376);
                return true;
            }
        }
        if (isSoccerBallReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_use_soccer_ball_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _use_soccer_ball_item_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wSerial)) {
                InjectSoccerBallError(n, pRecv->wSerial, 1);
                SendErrorNotify(n, 4376);
                return true;
            }
        }
        if (isRadarReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_use_radar_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _use_radar_item_request_clzo*>(pMsg);
            bool blocked = IsPosLocked(charSerial, pPlayer, pRecv->Item);
            for (int i = 0; !blocked && i < 3; ++i) {
                if (pRecv->wConsumeItemSerial[i] != 0xFFFF &&
                    IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wConsumeItemSerial[i])) {
                    blocked = true;
                }
            }
            if (blocked) {
                InjectRadarError(n, pRecv->Item.wItemSerial, 4);
                SendErrorNotify(n, 4376);
                return true;
            }
        }
        if (isRecallTeleportReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_use_recall_teleport_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _use_recall_teleport_item_request_clzo*>(pMsg);
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item)) {
                InjectUsePotionError(n, pPlayer, pRecv->Item.wItemSerial, 11);
                SendErrorNotify(n, 4376);
                return true;
            }
        }
        if (isRenameCashReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_character_rename_cash_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _character_rename_cash_request_clzo*>(pMsg);
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item)) {
                InjectRenameCharError(n, pRecv->bChange, 9);
                SendErrorNotify(n, 4376);
                return true;
            }
        }

        // 10. Intercept Combine Item [7, 28] (CombineItemRequest)
        if (isCombineReq) {
            constexpr size_t kHdr = offsetof(_combine_item_request_clzo, ipMaterials);
            if (!HasPayloadSize(payloadBytes, kHdr)) return true;
            auto* pRecv = reinterpret_cast<const _combine_item_request_clzo*>(pMsg);
            if (!HasVarPayloadSize(payloadBytes, kHdr, pRecv->byMaterialNum, sizeof(_STORAGE_POS_INDIV), 100)) return true;

            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wOverlapItemSerial)) {
                InjectFixedErrorByte(n, 7, 29, 22, 10);
                SendErrorNotify(n, 5012);
                return true;
            }
            for (uint8_t i = 0; i < pRecv->byMaterialNum; ++i) {
                if (IsPosLocked(charSerial, pPlayer, pRecv->ipMaterials[i])) {
                    InjectFixedErrorByte(n, 7, 29, 22, 10);
                    SendErrorNotify(n, 5012);
                    return true;
                }
            }
        }

        // 11. Intercept Exchange Item [7, 30] (ExchangeItemRequest)
        if (isExchangeReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_exchange_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _exchange_item_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wItemSerial)) {
                InjectFixedErrorByte(n, 7, 31, 14, 10);
                SendErrorNotify(n, 5012);
                return true;
            }
        }

        // 12. Intercept Combine Ex Item [7, 32] & Accept [7, 35]
        if (isCombineExReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_combine_ex_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _combine_ex_item_request_clzo*>(pMsg);
            if (pRecv->byCombineSlotNum > 5) return true;
            for (uint8_t i = 0; i < pRecv->byCombineSlotNum; ++i) {
                // Native ItemCombineMgr::RequestCombineProcess always reads m_dbInven (storage 0), ignoring byStorageCode!
                if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->iCombineSlot[i].wItemSerial) ||
                    IsLiveSlotLocked(charSerial, pPlayer,
                                     pRecv->iCombineSlot[i].byStorageCode,
                                     pRecv->iCombineSlot[i].wItemSerial)) {
                    InjectFixedErrorByte(n, 7, 33, 308, 5);
                    SendErrorNotify(n, 5012);
                    return true;
                }
            }
        }
        if (isCombineExAcceptReq) {
            // Note: native RequestCombineProcess ([7, 32]) already consumed materials; [7, 35] only claims output items.
            if (!HasPayloadSize(payloadBytes, sizeof(_combine_ex_item_accept_request_clzo))) return true;
            if (IsPlayerLoadFailed(charSerial)) {
                InjectFixedErrorByte(n, 7, 36, 1, 14);
                SendErrorNotify(n, 5012);
                return true;
            }
        }

        // 13. Intercept Talik Crystal Exchange [7, 75] (TalikCrystalExchangeRequest)
        if (isTalikExReq) {
            constexpr size_t kHdr = offsetof(_talik_crystal_exchange_clzo, Item);
            if (!HasPayloadSize(payloadBytes, kHdr)) return true;
            auto* pRecv = reinterpret_cast<const _talik_crystal_exchange_clzo*>(pMsg);
            if (!HasVarPayloadSize(payloadBytes, kHdr, pRecv->byExchangeNum, sizeof(_talik_crystal_exchange_clzo::_list), 24)) return true;

            for (uint8_t i = 0; i < pRecv->byExchangeNum; ++i) {
                if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->Item[i].wSerial)) {
                    InjectFixedErrorByte(n, 7, 76, 25, 5);
                    SendErrorNotify(n, 5012);
                    return true;
                }
            }
        }

        // 14. Intercept Item Sell [12, 4] (SellStoreRequest) & PVP Talik Recover [12, 21]
        if (isSellReq) {
            constexpr size_t kHdr = offsetof(_sell_store_request_clzo, Item);
            if (!HasPayloadSize(payloadBytes, kHdr)) return true;
            auto* pRecv = reinterpret_cast<const _sell_store_request_clzo*>(pMsg);
            if (!HasVarPayloadSize(payloadBytes, kHdr, pRecv->bySellNum, sizeof(_sell_store_request_clzo::_list), 100)) return true;

            for (uint8_t i = 0; i < pRecv->bySellNum; ++i) {
                if (pRecv->Item[i].byStorageCode < 8 &&
                    IsLiveSlotLocked(charSerial, pPlayer, pRecv->Item[i].byStorageCode, pRecv->Item[i].wSerial)) {
                    InjectSellError(n, pPlayer, 10);
                    SendErrorNotify(n, 4376); // "This is a sealed item."
                    return true;
                }
            }
        }
        if (isPvpTalikReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_pvp_cash_point_recorver_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _pvp_cash_point_recorver_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, (uint16_t)pRecv->dwItemSerial)) {
                InjectFixedErrorByte(n, 12, 22, 5, 1);
                SendErrorNotify(n, 5012);
                return true;
            }
        }

        // 15. Intercept Force/Animus Storage Moves [13, 2]/[13, 4] & Stack Merges [13, 8]/[13, 14] (IL-C06)
        if (isForceInvenReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_force_inven_change_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _force_inven_change_request_clzo*>(pMsg);
            uint8_t targetStorage = (pRecv->Item.byStorageCode == 0) ? 3 : 0;
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item) ||
                (pRecv->wReplaceSerial != 0xFFFF &&
                 IsLiveSlotLocked(charSerial, pPlayer, targetStorage, pRecv->wReplaceSerial))) {
                InjectFixedErrorByte(n, 13, 3, 1, 11);
                SendErrorNotify(n, 4380);
                return true;
            }
        }
        if (isAnimusInvenReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_animus_inven_change_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _animus_inven_change_request_clzo*>(pMsg);
            uint8_t targetStorage = (pRecv->Item.byStorageCode == 0) ? 4 : 0;
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item) ||
                (pRecv->wReplaceSerial != 0xFFFF &&
                 IsLiveSlotLocked(charSerial, pPlayer, targetStorage, pRecv->wReplaceSerial))) {
                InjectFixedErrorByte(n, 13, 5, 1, 11);
                SendErrorNotify(n, 4380);
                return true;
            }
        }
        if (isResDivReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_res_division_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _res_division_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wStartSerial) ||
                IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wTarSerial)) {
                InjectFixedErrorByte(n, 13, 9, 7, 11);
                SendErrorNotify(n, 4380);
                return true;
            }
        }
        if (isPotionDivReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_potionsocket_division_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _potionsocket_division_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wStartSerial) ||
                IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wTarSerial)) {
                InjectFixedErrorByte(n, 13, 15, 7, 0xF5); // sErrorCode = -11
                SendErrorNotify(n, 4380);
                return true;
            }
        }

        // 16. Intercept Ore Cutting [14, 9], Guard Tower [17, 18], Trap [17, 27] (IL-C06)
        if (isOreCutReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_ore_cutting_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _ore_cutting_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wOreSerial)) {
                InjectFixedErrorByte(n, 14, 10, 11, 11);
                SendErrorNotify(n, 5012);
                return true;
            }
        }
        if (isMakeTowerReq) {
            constexpr size_t kHdr = offsetof(_make_tower_request_clzo, Material);
            if (!HasPayloadSize(payloadBytes, kHdr)) return true;
            auto* pRecv = reinterpret_cast<const _make_tower_request_clzo*>(pMsg);
            if (!HasVarPayloadSize(payloadBytes, kHdr, pRecv->byMaterialNum, sizeof(_make_tower_request_clzo::__material), 30)) return true;

            bool blocked = IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wTowerItemSerial);
            for (int i = 0; !blocked && i < 3; ++i) {
                if (pRecv->wConsumeItemSerial[i] != 0xFFFF &&
                    IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wConsumeItemSerial[i])) {
                    blocked = true;
                }
            }
            for (uint8_t i = 0; !blocked && i < pRecv->byMaterialNum; ++i) {
                if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->Material[i].wItemSerial)) {
                    blocked = true;
                }
            }
            if (blocked) {
                InjectFixedErrorByte(n, 17, 19, 7, 11);
                SendErrorNotify(n, 4380);
                return true;
            }
        }
        if (isMakeTrapReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_make_trap_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _make_trap_request_clzo*>(pMsg);
            bool blocked = IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wTrapItemSerial);
            for (int i = 0; !blocked && i < 3; ++i) {
                if (pRecv->wConsumeItemSerial[i] != 0xFFFF &&
                    IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wConsumeItemSerial[i])) {
                    blocked = true;
                }
            }
            if (blocked) {
                InjectFixedErrorByte(n, 17, 28, 7, 11);
                SendErrorNotify(n, 4380);
                return true;
            }
        }

        // 17. Intercept Direct Player Trade Add [18, 13] & OK [18, 22] (IL-C02, IL-C06)
        if (isTradeAddReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_d_trade_add_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _d_trade_add_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, pRecv->byStorageCode, (uint16_t)pRecv->dwSerial)) {
                // Client sub_579390 handles [18, 14] non-zero errCode by unlocking trade board and reverting the pending slot cleanly
                InjectFixedErrorByte(n, 18, 14, 1, 9);
                SendErrorNotify(n, 4380); // "You cannot deal with this item."
                return true;
            }
        }
        if (isTradeOkReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_d_trade_ok_request_clzo))) return true;
            if (HasLockedItemInDirectTrade(charSerial, pPlayer)) {
                InjectFixedErrorByte(n, 18, 23, 1, 1);
                SendErrorNotify(n, 4380);
                return true;
            }
        }

        // 18. Intercept MAU Unit Sell [23, 3] (UnitSellRequest -> _DeleteUnitKey) (IL-C06)
        if (isUnitSellReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_unit_sell_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _unit_sell_request_clzo*>(pMsg);
            if (IsUnitKeySlotLocked(charSerial, pPlayer, pRecv->bySlotIndex)) {
                InjectFixedErrorByte(n, 23, 4, 64, 5);
                SendErrorNotify(n, 4376);
                return true;
            }
        }

        // 19. Intercept Auction / Market Trade Initial Registration [30, 3]
        // (Note: [30, 34] ATradeReRegistRequest operates on already-registered expired auction-DB items -> no Bag lock check: IL-M05)
        if (isAuctionRegReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_a_trade_reg_item_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _a_trade_reg_item_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, pRecv->wItemSerial)) {
                InjectAuctionRegError(n, pRecv->wItemSerial, 15);
                SendErrorNotify(n, 4380);
                return true;
            }
        }

        // 20. Intercept Storage / Trunk Deposit / Swap / Merge [34, 14..16]
        if (isTrunkReq) {
            if (byType1 == 14) {
                if (!HasPayloadSize(payloadBytes, sizeof(_trunk_io_move_request_clzo))) return true;
                auto* pRecv = reinterpret_cast<const _trunk_io_move_request_clzo*>(pMsg);
                if (IsLiveSlotLocked(charSerial, pPlayer, pRecv->byStartStorageIndex, pRecv->wItemSerial)) {
                    InjectTrunkError(n, pPlayer, 0, 10);
                    SendErrorNotify(n, 4382); // "You cannot keep this item in the storage."
                    return true;
                }
            } else if (byType1 == 15) {
                if (!HasPayloadSize(payloadBytes, sizeof(_trunk_io_swap_request_clzo))) return true;
                auto* pRecv = reinterpret_cast<const _trunk_io_swap_request_clzo*>(pMsg);
                if (IsLiveSlotLocked(charSerial, pPlayer, pRecv->byStartStorageIndex, pRecv->wStartItemSerial) ||
                    IsLiveSlotLocked(charSerial, pPlayer, pRecv->byTarStorageIndex, pRecv->wTarItemSerial)) {
                    InjectTrunkError(n, pPlayer, 1, 10);
                    SendErrorNotify(n, 4382);
                    return true;
                }
            } else if (byType1 == 16) {
                if (!HasPayloadSize(payloadBytes, sizeof(_trunk_io_merge_request_clzo))) return true;
                auto* pRecv = reinterpret_cast<const _trunk_io_merge_request_clzo*>(pMsg);
                if (IsLiveSlotLocked(charSerial, pPlayer, pRecv->byStartStorageIndex, pRecv->wStartItemSerial) ||
                    IsLiveSlotLocked(charSerial, pPlayer, pRecv->byTarStorageIndex, pRecv->wTarItemSerial)) {
                    InjectTrunkError(n, pPlayer, 2, 10);
                    SendErrorNotify(n, 4382);
                    return true;
                }
            }
        }

        // 21. Intercept DarkHole Key Open [35, 201] (DarkHoleOpenRequest) (IL-C06)
        if (isDarkHoleOpenReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_darkhole_open_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _darkhole_open_request_clzo*>(pMsg);
            if (IsLiveSlotLocked(charSerial, pPlayer, 0, (uint16_t)pRecv->dwItemSerial)) {
                InjectDarkHoleError(n, 1);
                SendErrorNotify(n, 4376);
                return true;
            }
        }

        // 22. Intercept Mail / Post Attachment [58, 1] (PostSendRequest)
        if (isPostReq) {
            if (!HasPayloadSize(payloadBytes, sizeof(_post_request_clzo))) return true;
            auto* pRecv = reinterpret_cast<const _post_request_clzo*>(pMsg);
            if (IsPosLocked(charSerial, pPlayer, pRecv->Item)) {
                InjectPostError(n, 6);
                SendErrorNotify(n, 4380); // "You cannot deal with this item."
                return true;
            }
        }
    } catch (const std::exception& e) {
        printf("[Synaptix::ItemLock] Exception caught in OnClientPacket: %s\n", e.what());
        return false;
    } catch (...) {
        printf("[Synaptix::ItemLock] Unknown exception caught in OnClientPacket\n");
        return false;
    }

    return false; // Pass through to native engine
}

// ── Background Countdown Timer Worker (DB-only; NEVER calls LoadSendMsg!) ─────
struct ExpiredCandidate {
    uint32_t charSerial;
    uint64_t itemKey;
    uint8_t  storageType;
    uint8_t  slotIndex;
};

static DWORD WINAPI TimerWorkerProc(LPVOID) {
    while (g_TimerRunning.load()) {
        DWORD waitRes = g_StopEvent ? WaitForSingleObject(g_StopEvent, 1000) : WAIT_TIMEOUT;
        if (!g_TimerRunning.load() || waitRes == WAIT_OBJECT_0) break;
        if (!IsEnabled()) continue;

        int64_t nowUtc = (int64_t)time(nullptr);
        std::vector<ExpiredCandidate> candidates;

        // Phase 1: Snapshot expired records briefly under g_LockMutex (NEVER hold g_LockMutex during ODBC!)
        try {
            std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
            for (const auto& pair : g_PlayerLocks) {
                for (const auto& rec : pair.second) {
                    if (rec.lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking &&
                        rec.unlockEpoch <= nowUtc) {
                        candidates.push_back({ pair.first, rec.itemKey, rec.storageType, rec.slotIndex });
                    }
                }
            }
        } catch (...) {
            continue;
        }

        if (candidates.empty()) continue;

        // Phase 2: Perform conditional ODBC deletions WITHOUT holding g_LockMutex (safe against concurrent C2S_CancelUnlockReq)
        std::vector<ExpiredCandidate> deleted;
        deleted.reserve(candidates.size());
        for (const auto& c : candidates) {
            if (!g_TimerRunning.load()) break;
            try {
                if (DbRemoveExpiredUnlock(c.charSerial, c.itemKey, c.storageType, c.slotIndex, nowUtc)) {
                    deleted.push_back(c);
                }
            } catch (...) {}
        }

        if (deleted.empty()) continue;

        // Phase 3: Remove from memory and queue charSerial for CMainThread OnMainLoopTick() SendStateNotify
        try {
            std::lock_guard<std::recursive_mutex> lock(g_LockMutex);
            for (const auto& d : deleted) {
                auto itPlr = g_PlayerLocks.find(d.charSerial);
                if (itPlr == g_PlayerLocks.end()) continue;
                auto& records = itPlr->second;
                bool erasedAny = false;
                for (auto it = records.begin(); it != records.end(); ) {
                    bool sameItem = (d.itemKey != 0)
                        ? (it->itemKey == d.itemKey)
                        : (it->storageType == d.storageType && it->slotIndex == d.slotIndex);
                    if (sameItem &&
                        it->lockState == (uint8_t)ItemLockProtocol::LockState::Unlocking &&
                        it->unlockEpoch <= nowUtc) {
                        it = records.erase(it);
                        erasedAny = true;
                    } else {
                        ++it;
                    }
                }
                if (erasedAny) {
                    g_PendingNotifyChars.push_back(d.charSerial);
                }
            }
        } catch (...) {}
    }
    return 0;
}

static void ShutdownTimerAndDb() {
    g_TimerRunning.store(false);
    if (g_StopEvent) {
        SetEvent(g_StopEvent);
    }
    if (g_TimerThreadHandle) {
        WaitForSingleObject(g_TimerThreadHandle, 500);
        CloseHandle(g_TimerThreadHandle);
        g_TimerThreadHandle = nullptr;
    }
    if (g_StopEvent) {
        CloseHandle(g_StopEvent);
        g_StopEvent = nullptr;
    }
    std::unique_lock<std::mutex> dbLock(g_DbMutex, std::try_to_lock);
    if (dbLock.owns_lock()) {
        ResetDedicatedConnection();
        if (g_hEnv != SQL_NULL_HENV) {
            SQLFreeHandle(SQL_HANDLE_ENV, g_hEnv);
            g_hEnv = SQL_NULL_HENV;
        }
    }
}

struct LifecycleGuard {
    ~LifecycleGuard() {
        ShutdownTimerAndDb();
    }
};
static LifecycleGuard g_LifecycleGuard;

// ── Lua Configuration Policy ──────────────────────────────────────────────────
int Lua_ApplyItemLockPolicy(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_PolicyMutex);

    g_Policy.enabled            = true;
    g_Policy.unlockDelaySeconds = 0;
    g_Policy.allowEquipToggle   = true;
    g_Policy.logOperations      = false;

    if (!L) return 0;

    lua_getglobal(L, "System_Mod_ItemLock");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "Config");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "UnlockDelaySeconds");
            if (lua_isnumber(L, -1)) {
                g_Policy.unlockDelaySeconds = (uint32_t)lua_tonumber(L, -1);
            }
            lua_pop(L, 1);

            lua_getfield(L, -1, "Enabled");
            if (lua_isboolean(L, -1)) {
                g_Policy.enabled = (lua_toboolean(L, -1) != 0);
            }
            lua_pop(L, 1);

            lua_getfield(L, -1, "AllowEquipToggle");
            if (lua_isboolean(L, -1)) {
                g_Policy.allowEquipToggle = (lua_toboolean(L, -1) != 0);
            }
            lua_pop(L, 1);

            lua_getfield(L, -1, "LogOperations");
            if (lua_isboolean(L, -1)) {
                g_Policy.logOperations = (lua_toboolean(L, -1) != 0);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    return 0;
}

// ── Installation ──────────────────────────────────────────────────────────────
void Install() {
    if (!g_StopEvent) {
        g_StopEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    }
    if (!g_TimerThreadHandle) {
        g_TimerRunning.store(true);
        g_TimerThreadHandle = CreateThread(nullptr, 0, TimerWorkerProc, nullptr, 0, nullptr);
    }

    if (SynaptixCore::IsDebugMode()) {
        printf("%-20s %s\n", "[Synaptix::ItemLock]", "Item Lock / Seal System Active.");
    }
}

} // namespace ItemLock
} // namespace Mods
