#include "mods/ItemCollection.h"
#include "mods/ItemLock.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "MinHook.h"
#include <sql.h>
#include <sqlext.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

extern lua_State* L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace ItemCollection {

namespace {

// ============================================================================
// Verified ZoneServer_Regular_1_0_x64 (Default).exe RVAs & Struct Offsets
// (PE32+ ImageBase = 0x140000000; RVA = VA - 0x140000000)
// ============================================================================
constexpr size_t    kMaxPlayers              = 2532;
constexpr size_t    kPlayerStride            = 0xC6E0;
constexpr size_t    kStorageConStride        = 50; // 0x32 packed _STORAGE_LIST::_db_con
constexpr uint8_t   kInvenStorageCode        = 0;
constexpr uint8_t   kMaxBagSlots             = 100;
constexpr uint32_t  kMaxStackFallback        = 99;

// CGameObject / CCharacter / CPlayer offsets
constexpr uintptr_t kOffObjId                = 0x11;   // uint8_t  m_ObjID.m_byID (0 = Player)
constexpr uintptr_t kOffObjIndex             = 0x12;   // uint16_t m_ObjID.m_wIndex
constexpr uintptr_t kOffObjSerial            = 0x14;   // uint32_t m_dwObjSerial
constexpr uintptr_t kOffObjLive              = 0x18;   // bool     m_bLive
constexpr uintptr_t kOffObjCorpse            = 0x20;   // bool     m_bCorpse
constexpr uintptr_t kOffCharEP               = 0x708;  // _effect_parameter m_EP (m_pDataParam* @+0, m_bLock @+8)
constexpr uintptr_t kOffPlayerOper           = 0x751;  // bool     m_bOper
constexpr uintptr_t kOffPlayerUserDgr        = 0x754;  // uint8_t  m_byUserDgr (>= 2 = GM)
constexpr uintptr_t kOffPlayerUserDB         = 0x790;  // CUserDB* m_pUserDB
constexpr uintptr_t kOffPlayerParam          = 0x7A0;  // CPlayerDB m_Param
constexpr uintptr_t kOffPlayerDbInven        = 0x80B;  // _STORAGE_LIST m_Param.m_dbInven
constexpr uintptr_t kOffPlayerDTradeMode     = 0xABF8; // bool     m_pmTrd.bDTradeMode
constexpr uintptr_t kOffPlayerUnitPvRepPr    = 0xC360; // float    m_fUnitPv_RepPr (MAU repair multiplier)

// CUserDB offsets
constexpr uintptr_t kOffUserDbAccountSerial  = 0x58;   // uint32_t m_dwAccountSerial (verified asm)

// __param_data offsets (inside CCharacter::m_EP.m_pDataParam, sizeof 0x340)
constexpr uintptr_t kOffEpRateArray          = 0x000;  // float[66]
constexpr uintptr_t kOffEpPlusArray          = 0x108;  // float[42]
constexpr uintptr_t kOffEpStateArray         = 0x1B0;  // char[29]
constexpr uintptr_t kOffEpHaveArray          = 0x1D0;  // float[92]

// Native RVAs (kept local per Wave 1 single-writer rule)
constexpr uintptr_t kRvaApplyNormalItemStdEff     = 0x03AAF0; // CPlayer::apply_normal_item_std_effect
constexpr uintptr_t kRvaSetHaveEffect             = 0x028040; // CPlayer::SetHaveEffect(CPlayer*, bool)
constexpr uintptr_t kRvaGetMaxHP                  = 0x048D60; // CPlayer::GetMaxHP (virtual vtbl[13])
constexpr uintptr_t kRvaGetMaxFP                  = 0x04E520; // CPlayer::GetMaxFP
constexpr uintptr_t kRvaGetMaxSP                  = 0x04E5A0; // CPlayer::GetMaxSP
constexpr uintptr_t kRvaGetHP                     = 0x048EA0; // CPlayer::GetHP
constexpr uintptr_t kRvaGetFP                     = 0x04FAA0; // CPlayer::GetFP
constexpr uintptr_t kRvaGetSP                     = 0x04FAE0; // CPlayer::GetSP
constexpr uintptr_t kRvaSetHP                     = 0x037CB0; // CPlayer::SetHP(CPlayer*, int, bool)
constexpr uintptr_t kRvaSetFP                     = 0x037E50; // CPlayer::SetFP(CPlayer*, int, bool)
constexpr uintptr_t kRvaSetSP                     = 0x037F50; // CPlayer::SetSP(CPlayer*, int, bool)
constexpr uintptr_t kRvaGetDefFC                  = 0x038F90; // CPlayer::GetDefFC(CPlayer*, int, CCharacter*, int*)
constexpr uintptr_t kRvaGetAttackDamPoint         = 0x1191C0; // CCharacter::GetAttackDamPoint
constexpr uintptr_t kRvaCheckDstParamAfterAttack  = 0x05CA10; // CPlayer::_check_dst_param_after_attack
constexpr uintptr_t kRvaUnitFrameRepairRequest    = 0x0BF000; // CPlayer::pc_UnitFrameRepairRequest
constexpr uintptr_t kRvaEmbDelStorage             = 0x02FBF0; // CPlayer::Emb_DelStorage
constexpr uintptr_t kRvaEmbAddStorage             = 0x02F410; // CPlayer::Emb_AddStorage
constexpr uintptr_t kRvaEmbAlterDurPoint          = 0x0303F0; // CPlayer::Emb_AlterDurPoint
constexpr uintptr_t kRvaSendAdjustAmountInform    = 0x09FD50; // CPlayer::SendMsg_AdjustAmountInform
constexpr uintptr_t kRvaSendRewardAddItem         = 0x0A2370; // CPlayer::SendMsg_RewardAddItem
constexpr uintptr_t kRvaPcGiveItem                = 0x025A50; // CPlayer::pc_GiveItem
constexpr uintptr_t kRvaGetIndexEmptyCon          = 0x0C7490; // _STORAGE_LIST::GetIndexEmptyCon
constexpr uintptr_t kRvaGetNewItemSerial          = 0x0C5C60; // CPlayerDB::GetNewItemSerial
constexpr uintptr_t kRvaGetRaceCode               = 0x00F650; // CPlayerDB::GetRaceCode
constexpr uintptr_t kRvaIsOverLapItem             = 0x0168F0; // IsOverLapItem(int)
constexpr uintptr_t kRvaGetDefItemUpgSocketNum    = 0x0165E0; // GetDefItemUpgSocketNum(int, int)
constexpr uintptr_t kRvaGetBitAfterSetLimSocket   = 0x018F00; // GetBitAfterSetLimSocket(uint8_t)
constexpr uintptr_t kRvaGetItemDurPoint           = 0x0115D0; // GetItemDurPoint(int, int)
constexpr uintptr_t kRvaSendMsgMaxHFSP            = 0x099C80; // CPlayer::SendMsg_MaxHFSP
constexpr uintptr_t kRvaSendMsgRecover            = 0x099D40; // CPlayer::SendMsg_Recover
constexpr uintptr_t kRvaSendDataChatTrans         = 0x0A03B0; // CPlayer::SendData_ChatTrans

#pragma pack(push, 1)
struct WireMsgHeader {
    uint16_t m_wSize;
    uint8_t  m_byType[2];
};
static_assert(sizeof(WireMsgHeader) == 4, "WireMsgHeader must be 4 bytes");

struct StorageListView {
    int32_t m_nListNum;
    int32_t m_nUsedNum;
    int32_t m_nListCode;
    uint8_t* m_pStorageList;
};

struct DbConDisk {
    uint8_t  m_bLoad;            // +0
    uint8_t  m_byTableCode;      // +1
    uint8_t  m_byClientIndex;    // +2
    uint16_t m_wItemIndex;       // +3
    uint64_t m_dwDur;            // +5
    uint32_t m_dwLv;             // +13
    uint16_t m_wSerial;          // +17
    uint8_t  m_bLock;            // +19
    uint32_t m_dwETSerialNumber; // +20
    uint64_t m_lnUID;            // +24
    uint8_t  m_byCsMethod;       // +32
    uint32_t m_dwT;              // +33
    uint32_t m_dwLendRegdTime;   // +37
    uint64_t m_pInList;          // +41
    uint8_t  m_byStorageIndex;   // +49
};
static_assert(sizeof(DbConDisk) == 50, "DbConDisk must be exactly 50 bytes");
#pragma pack(pop)

// Native function pointer types
using tApplyNormalStdEff    = void (__fastcall*)(void* pPlayer, int nEffCode, float fVal, bool bEquip);
using tSetEffRate           = bool (__fastcall*)(void* pEP, int nIdx, float fVal, bool bAdd);
using tSetEffPlus           = bool (__fastcall*)(void* pEP, int nIdx, float fVal, bool bAdd);
using tSetHaveEffect        = void (__fastcall*)(void* pPlayer, bool bLogin);
using tGetIntStat           = int (__fastcall*)(void* pPlayer);
using tSetIntStat           = char (__fastcall*)(void* pPlayer, int nVal, bool bOver);
using tGetDefFC             = int (__fastcall*)(void* pPlayer, int nAttPart, void* pAtt, int* pnConvertPart);
using tGetAttackDamPoint    = int (__fastcall*)(void* pAttacker, int nAttPnt, int nAttPart, int nTolType, void* pDst);
using tCheckDstParamAfter   = void (__fastcall*)(void* pAttacker, int nTotalDam, void* pTarget);
using tUnitFrameRepairReq   = void (__fastcall*)(void* pPlayer, uint8_t bySlot, int bUseNpcLink, int bUnitRepairOut);
using tEmbDelStorage        = char (__fastcall*)(void* pPlayer, uint8_t byCode, uint8_t byIdx, bool bEquipChange, bool bDelete, const char* szErrPos);
using tEmbAddStorage        = void* (__fastcall*)(void* pPlayer, uint8_t byCode, void* pCon, bool bEquipChange, bool bAdd);
using tEmbAlterDurPoint     = uint32_t (__fastcall*)(void* pPlayer, uint8_t byCode, uint8_t byIdx, int nAlter, bool bUpdate, bool bSend);
using tSendAdjustAmount     = void (__fastcall*)(void* pPlayer, uint8_t byCode, uint16_t wSerial, uint32_t dwLeft);
using tSendRewardAddItem    = void (__fastcall*)(void* pPlayer, void* pCon, uint8_t byReason);
using tPcGiveItem           = bool (__fastcall*)(void* pPlayer, void* pCon, const char* szReason, bool bDrop);
using tGetIndexEmptyCon     = uint8_t (__fastcall*)(void* pStorageList);
using tGetNewItemSerial     = uint16_t (__fastcall*)(void* pPlayerDB);
using tGetRaceCode          = uint8_t (__fastcall*)(void* pPlayerDB);
using tIsOverLapItem        = bool (__fastcall*)(int nTableCode);
using tGetDefUpgSocketNum   = int (__fastcall*)(int nTableCode, int nItemIndex);
using tGetBitAfterSetLim    = uint32_t (__fastcall*)(uint8_t byLimSocket);
using tGetItemDurPoint      = uint32_t (__fastcall*)(int nTableCode, int nItemIndex);
using tSendPlayerVoid       = void (__fastcall*)(void* pPlayer);
using tLoadSendMsgRaw       = void (__fastcall*)(void* pNetProcess, uint32_t dwClientIdx, const uint8_t* byType, const char* pMsg, uint16_t wLen);

// Global state
uintptr_t g_BaseExe = 0;
std::atomic<bool> g_Installed{false};

std::mutex g_PolicyMutex;
PolicySnapshot g_Policy;

std::mutex g_CatalogMutex;
::ItemCollection::Catalog g_Catalog;

// Native function pointers + MinHook originals
tApplyNormalStdEff    fnApplyNormalStdEff    = nullptr;
tSetEffRate           fnSetEffRate           = nullptr;
tSetEffPlus           fnSetEffPlus           = nullptr;
tSetHaveEffect        oSetHaveEffect         = nullptr;
tGetIntStat           oGetMaxHP              = nullptr;
tGetIntStat           oGetMaxFP              = nullptr;
tGetIntStat           oGetMaxSP              = nullptr;
tGetIntStat           fnGetHP                = nullptr;
tGetIntStat           fnGetFP                = nullptr;
tGetIntStat           fnGetSP                = nullptr;
tSetIntStat           fnSetHP                = nullptr;
tSetIntStat           fnSetFP                = nullptr;
tSetIntStat           fnSetSP                = nullptr;
tGetDefFC             oGetDefFC              = nullptr;
tGetAttackDamPoint    oGetAttackDamPoint     = nullptr;
tCheckDstParamAfter   oCheckDstParamAfter    = nullptr;
tUnitFrameRepairReq   oUnitFrameRepairReq    = nullptr;
tEmbDelStorage        fnEmbDelStorage        = nullptr;
tEmbAddStorage        fnEmbAddStorage        = nullptr;
tEmbAlterDurPoint     fnEmbAlterDurPoint     = nullptr;
tSendAdjustAmount     fnSendAdjustAmount     = nullptr;
tSendRewardAddItem    fnSendRewardAddItem    = nullptr;
tPcGiveItem           fnPcGiveItem           = nullptr;
tGetIndexEmptyCon     fnGetIndexEmptyCon     = nullptr;
tGetNewItemSerial     fnGetNewItemSerial     = nullptr;
tGetRaceCode          fnGetRaceCode          = nullptr;
tIsOverLapItem        fnIsOverLapItem        = nullptr;
tGetDefUpgSocketNum   fnGetDefUpgSocketNum   = nullptr;
tGetBitAfterSetLim    fnGetBitAfterSetLim    = nullptr;
tGetItemDurPoint      fnGetItemDurPoint      = nullptr;
tSendPlayerVoid       fnSendMsgMaxHFSP       = nullptr;
tSendPlayerVoid       fnSendMsgRecover       = nullptr;
tLoadSendMsgRaw       fnLoadSendMsgRaw       = nullptr;

// Per-player runtime state (owned strictly by CMainThread; flat O(1) indexed by wIndex)
struct PlayerState {
    uint32_t charSerial       = 0;
    uint32_t accountSerial    = 0;
    uint8_t  raceCode         = 0;
    uint8_t  ownerType        = 0;
    uint32_t ownerId          = 0;
    uint8_t  ownerRace        = 0;
    bool     active           = false;
    bool     loaded           = false;
    bool     loadPending      = false;
    uint64_t lastRegisterMs   = 0;

    std::unordered_map<uint16_t, uint8_t>          slotMasks;
    std::unordered_map<uint16_t, CompletionRecord> completed;
    AggregatedStats appliedStats; // Exact values currently applied to m_EP & hooks
};

std::array<PlayerState, kMaxPlayers> g_Players;

// Async DB Load result queue (ODBC worker -> CMainThread)
struct AsyncLoadResult {
    uint16_t clientIndex   = 0;
    uint32_t charSerial    = 0;
    uint8_t  ownerType     = 0;
    uint32_t ownerId       = 0;
    uint8_t  ownerRace     = 0;
    bool     dbOk          = false;
    std::vector<std::pair<uint16_t, uint8_t>> slots;
    std::vector<std::pair<uint16_t, CompletionRecord>> completed;
};

std::mutex g_LoadQueueMutex;
std::vector<AsyncLoadResult> g_PendingLoads;
uint64_t g_LastExpirySweepMs = 0;

// ── Utility Helpers ──────────────────────────────────────────────────────────

uint64_t NowUnixSec() {
    const std::time_t t = std::time(nullptr);
    return (t > 0) ? static_cast<uint64_t>(t) : 0u;
}

uint64_t NowTickMs() {
    return GetTickCount64();
}

void LogOp(const char* fmt, ...) {
    PolicySnapshot pol = GetPolicySnapshot();
    if (!pol.logOperations && !SynaptixCore::IsDebugMode()) return;
    char buf[512] = {};
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    SynaptixLog(buf);
}

void SendGmChat(void* pPlayer, const char* msg) {
    if (!pPlayer || !msg) return;
    uintptr_t base = g_BaseExe ? g_BaseExe : SynaptixCore::GetExeBase();
    if (!base) base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    if (!base) return;
    using tSendDataChatTrans = void(__fastcall*)(void*, int, uint32_t, uint32_t, int, char*, uint32_t, void*);
    auto fnSendChat = reinterpret_cast<tSendDataChatTrans>(base + kRvaSendDataChatTrans);
    char buf[256] = {};
    strncpy_s(buf, sizeof(buf), msg, _TRUNCATE);
    fnSendChat(pPlayer, 0, 0xFFFFFFFFu, 0xFFu, 0, buf, 0xFFu, nullptr);
}

void* GetPlayerPtr(uint16_t clientIndex) {
    if (!g_BaseExe || clientIndex >= kMaxPlayers) return nullptr;
    return reinterpret_cast<void*>(g_BaseExe + RVA::g_Player + static_cast<uintptr_t>(clientIndex) * kPlayerStride);
}

bool IsValidLivePlayer(void* pPlayer, uint16_t* outIdx = nullptr, uint32_t* outSerial = nullptr) {
    if (!pPlayer) return false;
    const uint8_t objId = *reinterpret_cast<const uint8_t*>(static_cast<const char*>(pPlayer) + kOffObjId);
    if (objId != 0) return false;
    const uint16_t idx = *reinterpret_cast<const uint16_t*>(static_cast<const char*>(pPlayer) + kOffObjIndex);
    const uint32_t ser = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(pPlayer) + kOffObjSerial);
    const bool oper    = *reinterpret_cast<const bool*>(static_cast<const char*>(pPlayer) + kOffPlayerOper);
    if (idx >= kMaxPlayers || ser == 0 || !oper) return false;
    if (outIdx) *outIdx = idx;
    if (outSerial) *outSerial = ser;
    return true;
}

void ResolveOwnerKey(void* pPlayer, const PolicySnapshot& pol, uint8_t& outType, uint32_t& outId, uint8_t& outRace, uint32_t& outAccSerial, uint8_t& outPlayerRace) {
    const uint32_t charSerial = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(pPlayer) + kOffObjSerial);
    void* pParam  = static_cast<char*>(pPlayer) + kOffPlayerParam;
    void* pUserDB = *reinterpret_cast<void**>(static_cast<char*>(pPlayer) + kOffPlayerUserDB);

    outPlayerRace = fnGetRaceCode ? fnGetRaceCode(pParam) : 0;
    if (outPlayerRace > 2) outPlayerRace = 0;

    outAccSerial = 0;
    if (pUserDB) {
        outAccSerial = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(pUserDB) + kOffUserDbAccountSerial);
    }

    if (pol.scopeMode == ItemCollectionProtocol::ScopeAccountRace && outAccSerial != 0) {
        outType = ItemCollectionProtocol::ScopeAccountRace;
        outId   = outAccSerial;
        outRace = outPlayerRace;
    } else {
        outType = ItemCollectionProtocol::ScopeCharacter;
        outId   = charSerial;
        outRace = 0;
    }
}

void SendGamePacket(uint16_t clientIndex, const void* payload, uint16_t len) {
    if (!g_BaseExe || !fnLoadSendMsgRaw || !payload || len == 0 || clientIndex >= kMaxPlayers) return;
    void* pNetProcess = *reinterpret_cast<void**>(g_BaseExe + RVA::g_NetProcess);
    if (!pNetProcess) return;
    const uint8_t byType[2] = {
        ItemCollectionProtocol::PacketType0,
        ItemCollectionProtocol::PacketType1,
    };
    fnLoadSendMsgRaw(pNetProcess, static_cast<uint32_t>(clientIndex), byType, static_cast<const char*>(payload), len);
}

void SendPolicyPacket(uint16_t clientIndex, const PolicySnapshot& pol) {
    ItemCollectionProtocol::ConfigPolicyPacket pkt{};
    pkt.subOpcode            = static_cast<uint8_t>(ItemCollectionProtocol::SubOpcode::S2C_ConfigPolicy);
    pkt.enabled              = pol.enabled ? 1 : 0;
    pkt.requireExactUpgrade  = pol.requireExactUpgrade ? 1 : 0;
    pkt.allowHigherUpgrade   = pol.allowHigherUpgrade ? 1 : 0;
    pkt.allowInactiveRows    = pol.allowInactiveRows ? 1 : 0;
    pkt.allowMismatch0002500 = pol.allowMismatch0002500 ? 1 : 0;
    pkt.enableNpcButton      = pol.enableNpcButton ? 1 : 0;
    pkt.scopeMode            = pol.scopeMode;
    pkt.reserved             = 0;
    SendGamePacket(clientIndex, &pkt, static_cast<uint16_t>(sizeof(pkt)));
}

void SendStatsSnapshot(uint16_t clientIndex, const AggregatedStats& stats) {
    uint8_t buf[sizeof(ItemCollectionProtocol::StatsSnapshotHeader) +
                ItemCollectionProtocol::MaxStatSnapshotEntries * sizeof(ItemCollectionProtocol::StatTotalEntry)] = {};
    auto* hdr = reinterpret_cast<ItemCollectionProtocol::StatsSnapshotHeader*>(buf);
    auto* entries = reinterpret_cast<ItemCollectionProtocol::StatTotalEntry*>(
        buf + sizeof(ItemCollectionProtocol::StatsSnapshotHeader));

    uint8_t count = 0;
    for (uint16_t code = 1; code < AggregatedStats::kMaxEffectCode; ++code) {
        const float v = stats.byCode[code];
        if (std::fabs(v) > 1e-6f && count < ItemCollectionProtocol::MaxStatSnapshotEntries) {
            entries[count].effCode     = code;
            entries[count].valueNative = v;
            ++count;
        }
    }

    hdr->subOpcode      = static_cast<uint8_t>(ItemCollectionProtocol::SubOpcode::S2C_StatsSnapshot);
    hdr->entryCount     = count;
    hdr->completedCount = stats.activeCompletedCount;

    const uint16_t totalLen = static_cast<uint16_t>(
        sizeof(ItemCollectionProtocol::StatsSnapshotHeader) +
        static_cast<size_t>(count) * sizeof(ItemCollectionProtocol::StatTotalEntry));
    SendGamePacket(clientIndex, buf, totalLen);
}

void SendFullSync(uint16_t clientIndex, const PlayerState& st) {
    const uint64_t now = NowUnixSec();
    std::vector<ItemCollectionProtocol::ProgressEntry> items;
    items.reserve(st.slotMasks.size() + st.completed.size());

    std::unordered_map<uint16_t, ItemCollectionProtocol::ProgressEntry> merged;
    for (const auto& kv : st.slotMasks) {
        ItemCollectionProtocol::ProgressEntry pe{};
        pe.collectionIdx = kv.first;
        pe.slotMask      = kv.second;
        merged[kv.first] = pe;
    }
    for (const auto& kv : st.completed) {
        auto& pe = merged[kv.first];
        pe.collectionIdx  = kv.first;
        pe.completedAtUtc = static_cast<uint32_t>(kv.second.completedAtUtc);
        pe.expiresAtUtc   = static_cast<uint32_t>(kv.second.expiresAtUtc);
        pe.stateFlags    |= ItemCollectionProtocol::ProgressFlagCompleted;
        if (kv.second.rewardClaimed) {
            pe.stateFlags |= ItemCollectionProtocol::ProgressFlagRewardClaimed;
        }
        if (kv.second.expiresAtUtc > 0 && now >= kv.second.expiresAtUtc) {
            pe.stateFlags |= ItemCollectionProtocol::ProgressFlagExpired;
        }
    }
    for (const auto& kv : merged) {
        items.push_back(kv.second);
    }
    std::sort(items.begin(), items.end(),
              [](const auto& a, const auto& b) { return a.collectionIdx < b.collectionIdx; });

    const size_t perChunk = ItemCollectionProtocol::MaxSyncEntriesPerChunk;
    const uint8_t totalChunks = items.empty()
        ? 1u
        : static_cast<uint8_t>((items.size() + perChunk - 1u) / perChunk);

    uint8_t buf[sizeof(ItemCollectionProtocol::FullSyncChunkHeader) +
                ItemCollectionProtocol::MaxSyncEntriesPerChunk * sizeof(ItemCollectionProtocol::ProgressEntry)] = {};

    for (uint8_t chunk = 0; chunk < totalChunks; ++chunk) {
        const size_t start = static_cast<size_t>(chunk) * perChunk;
        const size_t count = (start < items.size())
            ? (std::min)(perChunk, items.size() - start)
            : 0u;

        auto* hdr = reinterpret_cast<ItemCollectionProtocol::FullSyncChunkHeader*>(buf);
        hdr->subOpcode    = static_cast<uint8_t>(ItemCollectionProtocol::SubOpcode::S2C_FullSyncChunk);
        hdr->chunkIndex   = chunk;
        hdr->totalChunks  = totalChunks;
        hdr->flags        = 0;
        if (chunk == 0) hdr->flags |= ItemCollectionProtocol::SyncFlagResetState;
        if (chunk + 1u == totalChunks) hdr->flags |= ItemCollectionProtocol::SyncFlagFinalChunk;
        hdr->entryCount   = static_cast<uint16_t>(count);
        hdr->serverNowUtc = static_cast<uint32_t>(now);

        if (count > 0) {
            std::memcpy(buf + sizeof(ItemCollectionProtocol::FullSyncChunkHeader),
                        items.data() + start,
                        count * sizeof(ItemCollectionProtocol::ProgressEntry));
        }

        const uint16_t pktLen = static_cast<uint16_t>(
            sizeof(ItemCollectionProtocol::FullSyncChunkHeader) +
            count * sizeof(ItemCollectionProtocol::ProgressEntry));
        SendGamePacket(clientIndex, buf, pktLen);
    }

    SendStatsSnapshot(clientIndex, st.appliedStats);
}

void SendRegisterResult(
    uint16_t clientIndex,
    ItemCollectionProtocol::RegisterResult res,
    uint16_t colIdx,
    uint8_t slotIdx,
    uint8_t newMask,
    bool completed,
    bool rewardGranted,
    uint32_t expiresAtUtc) {
    ItemCollectionProtocol::RegisterResultPacket pkt{};
    pkt.subOpcode     = static_cast<uint8_t>(ItemCollectionProtocol::SubOpcode::S2C_RegisterResult);
    pkt.result        = static_cast<uint8_t>(res);
    pkt.collectionIdx = colIdx;
    pkt.slotIdx       = slotIdx;
    pkt.newSlotMask   = newMask;
    pkt.completed     = completed ? 1 : 0;
    pkt.rewardGranted = rewardGranted ? 1 : 0;
    pkt.expiresAtUtc  = expiresAtUtc;
    pkt.reserved      = 0;
    SendGamePacket(clientIndex, &pkt, static_cast<uint16_t>(sizeof(pkt)));
}

// ── 36-Effect Application into Native m_EP & Hooks (Zero Drift) ──────────────

// Codes handled by CPlayer::apply_normal_item_std_effect (0x3AAF0)
constexpr uint16_t kNativeStdEffCodes[] = {
    1, 3, 4, 6, 7, 16, 17, 18, 19, 27, 28, 29, 30, 32
};

void ApplyHaveDeltasDirect(void* pPlayer, const AggregatedStats& stats) {
    if (!pPlayer) return;
    uint8_t* pEP = static_cast<uint8_t*>(pPlayer) + kOffCharEP;
    uint8_t* pDataParam = *reinterpret_cast<uint8_t**>(pEP);
    if (!pDataParam) return;
    float* haveArr = reinterpret_cast<float*>(pDataParam + kOffEpHaveArray);

    // Have[2] (EXP, 1.0-based), Have[7] (Mining, 1.0-based), Have[8] (Drop, 1.0-based),
    // Have[10] (Shop Sell +%, 0.0-based), Have[11] (Shop Buy -%, 0.0-based).
    if (stats.Get(59) != 0.0f) haveArr[2]  += stats.Get(59);
    if (stats.Get(60) != 0.0f) haveArr[7]  += stats.Get(60);
    if (stats.Get(58) != 0.0f) haveArr[8]  += stats.Get(58);
    if (stats.Get(62) != 0.0f) haveArr[10] += stats.Get(62);
    if (stats.Get(61) != 0.0f) haveArr[11] += stats.Get(61);
}

void ApplyOrRemoveEpEffects(void* pPlayer, const AggregatedStats& stats, bool bApply) {
    if (!pPlayer) return;
    void* pEP = static_cast<char*>(pPlayer) + kOffCharEP;
    if (!*reinterpret_cast<void**>(pEP)) return;

    // 1. N14 native item-effect path (exact 4.15/4.55 code match)
    if (fnApplyNormalStdEff) {
        for (uint16_t code : kNativeStdEffCodes) {
            const float val = stats.Get(code);
            if (std::fabs(val) > 1e-6f) {
                fnApplyNormalStdEff(pPlayer, static_cast<int>(code), val, bApply);
            }
        }
        // Code 51 (Block Rate +%, 0 active rows) aliases Plus[29] via code 28
        const float v51 = stats.Get(51);
        if (std::fabs(v51) > 1e-6f) {
            fnApplyNormalStdEff(pPlayer, 28, v51, bApply);
        }
    }

    // 2. Direct SetEff_Plus (Plus[32/33/34] HP/FP/SP Recovery per 2 sec)
    if (fnSetEffPlus) {
        const float v45 = stats.Get(45);
        const float v53 = stats.Get(53);
        const float v52 = stats.Get(52);
        if (std::fabs(v45) > 1e-6f) fnSetEffPlus(pEP, 32, v45, bApply);
        if (std::fabs(v53) > 1e-6f) fnSetEffPlus(pEP, 33, v53, bApply);
        if (std::fabs(v52) > 1e-6f) fnSetEffPlus(pEP, 34, v52, bApply);
    }

    // 3. Direct SetEff_Rate (Rate[40] SP Absorb, Rate[18/19/20] HP/FP/SP Potion Recovery %)
    if (fnSetEffRate) {
        const float v47 = stats.Get(47);
        const float v54 = stats.Get(54);
        const float v56 = stats.Get(56);
        const float v55 = stats.Get(55);
        if (std::fabs(v47) > 1e-6f) fnSetEffRate(pEP, 40, v47, bApply);
        if (std::fabs(v54) > 1e-6f) fnSetEffRate(pEP, 18, v54, bApply);
        if (std::fabs(v56) > 1e-6f) fnSetEffRate(pEP, 19, v56, bApply);
        if (std::fabs(v55) > 1e-6f) fnSetEffRate(pEP, 20, v55, bApply);
    }
}

void RecomputeAndApplyPlayerStats(void* pPlayer, PlayerState& st, bool notifyClient) {
    if (!pPlayer || !st.active) return;

    // 1. Undo exact previously applied m_EP deltas (zero float drift)
    ApplyOrRemoveEpEffects(pPlayer, st.appliedStats, false);

    // 2. Compute fresh authoritative totals under current policy & clock
    const PolicySnapshot pol = GetPolicySnapshot();
    AggregatedStats nextStats;
    if (pol.enabled && st.loaded) {
        std::lock_guard<std::mutex> catLock(g_CatalogMutex);
        nextStats = ComputeAggregatedStats(g_Catalog, st.completed, pol, NowUnixSec());
    }

    // 3. Store & apply exact new m_EP deltas (hooks for 37/40/41/43/46/48/49/50/57 read st.appliedStats directly)
    st.appliedStats = nextStats;
    ApplyOrRemoveEpEffects(pPlayer, st.appliedStats, true);

    // 4. Refresh Have-based bonuses (58/59/60/61/62) via SetHaveEffect post-hook
    if (oSetHaveEffect) {
        oSetHaveEffect(pPlayer, false);
        ApplyHaveDeltasDirect(pPlayer, st.appliedStats);
    }

    // 5. Push 32-bit StatUncap-aware MaxHFSP & Recover to client
    if (fnSendMsgMaxHFSP) fnSendMsgMaxHFSP(pPlayer);
    if (fnSendMsgRecover) fnSendMsgRecover(pPlayer);

    if (notifyClient) {
        const uint16_t idx = *reinterpret_cast<const uint16_t*>(static_cast<const char*>(pPlayer) + kOffObjIndex);
        if (idx < kMaxPlayers) {
            SendStatsSnapshot(idx, st.appliedStats);
        }
    }
}

// ── MinHook Detours for Non-m_EP Effects ─────────────────────────────────────

void __fastcall hkSetHaveEffect(void* pPlayer, bool bLogin) {
    if (oSetHaveEffect) {
        oSetHaveEffect(pPlayer, bLogin);
    }
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (!IsValidLivePlayer(pPlayer, &idx, &ser)) return;
    const PlayerState& st = g_Players[idx];
    if (st.active && st.loaded && st.charSerial == ser) {
        ApplyHaveDeltasDirect(pPlayer, st.appliedStats);
    }
}

int __fastcall hkGetMaxHP(void* pPlayer) {
    int val = oGetMaxHP ? oGetMaxHP(pPlayer) : 1;
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (IsValidLivePlayer(pPlayer, &idx, &ser)) {
        const PlayerState& st = g_Players[idx];
        if (st.active && st.loaded && st.charSerial == ser) {
            const int bonus = static_cast<int>(std::lround(st.appliedStats.Get(46)));
            if (bonus > 0) val += bonus;
        }
    }
    return (val < 1) ? 1 : val;
}

int __fastcall hkGetMaxFP(void* pPlayer) {
    int val = oGetMaxFP ? oGetMaxFP(pPlayer) : 1;
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (IsValidLivePlayer(pPlayer, &idx, &ser)) {
        const PlayerState& st = g_Players[idx];
        if (st.active && st.loaded && st.charSerial == ser) {
            const int bonus = static_cast<int>(std::lround(st.appliedStats.Get(43)));
            if (bonus > 0) val += bonus;
        }
    }
    return (val < 1) ? 1 : val;
}

int __fastcall hkGetMaxSP(void* pPlayer) {
    int val = oGetMaxSP ? oGetMaxSP(pPlayer) : 1;
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (IsValidLivePlayer(pPlayer, &idx, &ser)) {
        const PlayerState& st = g_Players[idx];
        if (st.active && st.loaded && st.charSerial == ser) {
            const int bonus = static_cast<int>(std::lround(st.appliedStats.Get(37)));
            if (bonus > 0) val += bonus;
        }
    }
    return (val < 1) ? 1 : val;
}

int __fastcall hkGetAttackDamPoint(void* pAttacker, int nAttPnt, int nAttPart, int nTolType, void* pDst) {
    if (pAttacker) {
        uint16_t idx = 0;
        uint32_t ser = 0;
        if (IsValidLivePlayer(pAttacker, &idx, &ser)) {
            const PlayerState& st = g_Players[idx];
            if (st.active && st.loaded && st.charSerial == ser) {
                const int flatAtk = static_cast<int>(std::lround(st.appliedStats.Get(40)));
                if (flatAtk > 0) nAttPnt += flatAtk;
            }
        }
    }
    return oGetAttackDamPoint ? oGetAttackDamPoint(pAttacker, nAttPnt, nAttPart, nTolType, pDst) : 0;
}

int __fastcall hkGetDefFC(void* pPlayer, int nAttPart, void* pAtt, int* pnConvertPart) {
    int def = oGetDefFC ? oGetDefFC(pPlayer, nAttPart, pAtt, pnConvertPart) : 0;
    if (def == -2) return def; // Preserve native shield-block sentinel (-2)!
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (IsValidLivePlayer(pPlayer, &idx, &ser)) {
        const PlayerState& st = g_Players[idx];
        if (st.active && st.loaded && st.charSerial == ser) {
            const int flatDef = static_cast<int>(std::lround(st.appliedStats.Get(41)));
            if (flatDef > 0) def += flatDef;
        }
    }
    return def;
}

void __fastcall hkCheckDstParamAfterAttack(void* pAttacker, int nTotalDam, void* pTarget) {
    if (oCheckDstParamAfter) {
        oCheckDstParamAfter(pAttacker, nTotalDam, pTarget);
    }
    if (!pAttacker || nTotalDam <= 0) return;
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (!IsValidLivePlayer(pAttacker, &idx, &ser)) return;
    const PlayerState& st = g_Players[idx];
    if (!st.active || !st.loaded || st.charSerial != ser) return;

    const int recHP = static_cast<int>(std::lround(st.appliedStats.Get(48)));
    const int recFP = static_cast<int>(std::lround(st.appliedStats.Get(49)));
    const int recSP = static_cast<int>(std::lround(st.appliedStats.Get(50)));
    if (recHP <= 0 && recFP <= 0 && recSP <= 0) return;

    if (recHP > 0 && fnGetHP && fnSetHP) {
        const int cur = fnGetHP(pAttacker);
        const int maxV = hkGetMaxHP(pAttacker);
        if (cur > 0 && cur < maxV) {
            fnSetHP(pAttacker, (std::min)(maxV, cur + recHP), false);
        }
    }
    if (recFP > 0 && fnGetFP && fnSetFP) {
        const int cur = fnGetFP(pAttacker);
        const int maxV = hkGetMaxFP(pAttacker);
        if (cur < maxV) {
            fnSetFP(pAttacker, (std::min)(maxV, cur + recFP), false);
        }
    }
    if (recSP > 0 && fnGetSP && fnSetSP) {
        const int cur = fnGetSP(pAttacker);
        const int maxV = hkGetMaxSP(pAttacker);
        if (cur < maxV) {
            fnSetSP(pAttacker, (std::min)(maxV, cur + recSP), false);
        }
    }
}

void __fastcall hkUnitFrameRepairRequest(void* pPlayer, uint8_t bySlot, int bUseNpcLink, int bUnitRepairOut) {
    if (!oUnitFrameRepairReq) return;
    uint16_t idx = 0;
    uint32_t ser = 0;
    float savedRepPr = 0.0f;
    bool scaled = false;

    if (IsValidLivePlayer(pPlayer, &idx, &ser)) {
        const PlayerState& st = g_Players[idx];
        if (st.active && st.loaded && st.charSerial == ser) {
            float disc = st.appliedStats.Get(57);
            if (disc > 0.0f) {
                if (disc > 0.90f) disc = 0.90f;
                float* pRepPr = reinterpret_cast<float*>(static_cast<char*>(pPlayer) + kOffPlayerUnitPvRepPr);
                savedRepPr = *pRepPr;
                *pRepPr = savedRepPr * (1.0f - disc);
                scaled = true;
            }
        }
    }

    oUnitFrameRepairReq(pPlayer, bySlot, bUseNpcLink, bUnitRepairOut);

    if (scaled) {
        *reinterpret_cast<float*>(static_cast<char*>(pPlayer) + kOffPlayerUnitPvRepPr) = savedRepPr;
    }
}

// ── Raw Win32 ODBC Persistence (via SynaptixCore::SubmitAsyncDbTask) ─────────

void QueueAsyncLoadForPlayer(uint16_t clientIndex, uint32_t charSerial, uint8_t ownerType, uint32_t ownerId, uint8_t ownerRace) {
    SynaptixCore::SubmitAsyncDbTask([clientIndex, charSerial, ownerType, ownerId, ownerRace](void* hdbcVoid) {
        AsyncLoadResult res{};
        res.clientIndex = clientIndex;
        res.charSerial  = charSerial;
        res.ownerType   = ownerType;
        res.ownerId     = ownerId;
        res.ownerRace   = ownerRace;

        SQLHDBC hdbc = reinterpret_cast<SQLHDBC>(hdbcVoid);
        if (!hdbc) {
            std::lock_guard<std::mutex> lk(g_LoadQueueMutex);
            g_PendingLoads.push_back(std::move(res));
            return;
        }

        bool ok = true;

        // 1. Load slot progress
        {
            SQLHSTMT hstmt = SQL_NULL_HSTMT;
            if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &hstmt))) {
                SQLCHAR sql[] = "{CALL dbo.sp_Synaptix_DB_ModItemCollection_LoadSlots(?, ?, ?)}";
                SQLSMALLINT pOwnerType = static_cast<SQLSMALLINT>(ownerType);
                SQLINTEGER  pOwnerId   = static_cast<SQLINTEGER>(ownerId);
                SQLSMALLINT pRaceCode  = static_cast<SQLSMALLINT>(ownerRace);
                SQLBindParameter(hstmt, 1, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_TINYINT, 0, 0, &pOwnerType, 0, nullptr);
                SQLBindParameter(hstmt, 2, SQL_PARAM_INPUT, SQL_C_SLONG,  SQL_INTEGER, 0, 0, &pOwnerId,   0, nullptr);
                SQLBindParameter(hstmt, 3, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_TINYINT, 0, 0, &pRaceCode,  0, nullptr);

                if (SQL_SUCCEEDED(SQLExecDirectA(hstmt, sql, SQL_NTS))) {
                    SQLSMALLINT colIdx = 0;
                    SQLSMALLINT mask   = 0;
                    SQLLEN ind1 = 0, ind2 = 0;
                    SQLBindCol(hstmt, 1, SQL_C_SSHORT, &colIdx, 0, &ind1);
                    SQLBindCol(hstmt, 2, SQL_C_SSHORT, &mask,   0, &ind2);
                    while (SQL_SUCCEEDED(SQLFetch(hstmt))) {
                        if (colIdx >= 0 && mask >= 0 && mask <= 63) {
                            res.slots.emplace_back(static_cast<uint16_t>(colIdx), static_cast<uint8_t>(mask));
                        }
                    }
                } else {
                    ok = false;
                }
                SQLFreeHandle(SQL_HANDLE_STMT, hstmt);
            } else {
                ok = false;
            }
        }

        // 2. Load completed collections
        if (ok) {
            SQLHSTMT hstmt = SQL_NULL_HSTMT;
            if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &hstmt))) {
                SQLCHAR sql[] = "{CALL dbo.sp_Synaptix_DB_ModItemCollection_LoadCompleted(?, ?, ?)}";
                SQLSMALLINT pOwnerType = static_cast<SQLSMALLINT>(ownerType);
                SQLINTEGER  pOwnerId   = static_cast<SQLINTEGER>(ownerId);
                SQLSMALLINT pRaceCode  = static_cast<SQLSMALLINT>(ownerRace);
                SQLBindParameter(hstmt, 1, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_TINYINT, 0, 0, &pOwnerType, 0, nullptr);
                SQLBindParameter(hstmt, 2, SQL_PARAM_INPUT, SQL_C_SLONG,  SQL_INTEGER, 0, 0, &pOwnerId,   0, nullptr);
                SQLBindParameter(hstmt, 3, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_TINYINT, 0, 0, &pRaceCode,  0, nullptr);

                if (SQL_SUCCEEDED(SQLExecDirectA(hstmt, sql, SQL_NTS))) {
                    SQLSMALLINT colIdx = 0;
                    SQLBIGINT   compAt = 0;
                    SQLBIGINT   expAt  = 0;
                    SQLCHAR     rew    = 0;
                    SQLLEN ind1 = 0, ind2 = 0, ind3 = 0, ind4 = 0;
                    SQLBindCol(hstmt, 1, SQL_C_SSHORT,   &colIdx, 0, &ind1);
                    SQLBindCol(hstmt, 2, SQL_C_SBIGINT,  &compAt, 0, &ind2);
                    SQLBindCol(hstmt, 3, SQL_C_SBIGINT,  &expAt,  0, &ind3);
                    SQLBindCol(hstmt, 4, SQL_C_BIT,      &rew,    0, &ind4);
                    while (SQL_SUCCEEDED(SQLFetch(hstmt))) {
                        if (colIdx >= 0) {
                            CompletionRecord rec{};
                            rec.completedAtUtc = (compAt > 0) ? static_cast<uint64_t>(compAt) : 0u;
                            rec.expiresAtUtc   = (expAt > 0)  ? static_cast<uint64_t>(expAt)  : 0u;
                            rec.rewardClaimed  = (rew != 0);
                            res.completed.emplace_back(static_cast<uint16_t>(colIdx), rec);
                        }
                    }
                } else {
                    ok = false;
                }
                SQLFreeHandle(SQL_HANDLE_STMT, hstmt);
            } else {
                ok = false;
            }
        }

        res.dbOk = ok;
        std::lock_guard<std::mutex> lk(g_LoadQueueMutex);
        g_PendingLoads.push_back(std::move(res));
    });
}

void QueueAsyncSaveRegister(
    uint8_t ownerType,
    uint32_t ownerId,
    uint32_t charSerial,
    uint8_t raceCode,
    uint16_t collectionIdx,
    uint8_t slotIdx,
    uint8_t newSlotMask,
    bool isCompleted,
    uint64_t completedAtUtc,
    uint64_t expiresAtUtc,
    bool rewardClaimed,
    uint8_t itemTableCode,
    uint16_t itemIndex,
    uint8_t itemUpgrade,
    uint64_t itemUid) {
    SynaptixCore::SubmitAsyncDbTask([=](void* hdbcVoid) {
        SQLHDBC hdbc = reinterpret_cast<SQLHDBC>(hdbcVoid);
        if (!hdbc) return;
        SQLHSTMT hstmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &hstmt))) return;

        SQLCHAR sql[] = "{CALL dbo.sp_Synaptix_DB_ModItemCollection_RegisterSlot(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)}";
        SQLSMALLINT pOwnerType  = static_cast<SQLSMALLINT>(ownerType);
        SQLINTEGER  pOwnerId    = static_cast<SQLINTEGER>(ownerId);
        SQLINTEGER  pCharSer    = static_cast<SQLINTEGER>(charSerial);
        SQLSMALLINT pRace       = static_cast<SQLSMALLINT>(raceCode);
        SQLSMALLINT pColIdx     = static_cast<SQLSMALLINT>(collectionIdx);
        SQLSMALLINT pSlotIdx    = static_cast<SQLSMALLINT>(slotIdx);
        SQLSMALLINT pNewMask    = static_cast<SQLSMALLINT>(newSlotMask);
        SQLCHAR     pIsComp     = isCompleted ? 1 : 0;
        SQLBIGINT   pCompAt     = static_cast<SQLBIGINT>(completedAtUtc);
        SQLBIGINT   pExpAt      = static_cast<SQLBIGINT>(expiresAtUtc);
        SQLCHAR     pRew        = rewardClaimed ? 1 : 0;
        SQLSMALLINT pTbl        = static_cast<SQLSMALLINT>(itemTableCode);
        SQLSMALLINT pItemIdx    = static_cast<SQLSMALLINT>(itemIndex);
        SQLSMALLINT pUpg        = static_cast<SQLSMALLINT>(itemUpgrade);
        SQLBIGINT   pUid        = static_cast<SQLBIGINT>(itemUid);

        SQLBindParameter(hstmt,  1, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_TINYINT,  0, 0, &pOwnerType, 0, nullptr);
        SQLBindParameter(hstmt,  2, SQL_PARAM_INPUT, SQL_C_SLONG,   SQL_INTEGER,  0, 0, &pOwnerId,   0, nullptr);
        SQLBindParameter(hstmt,  3, SQL_PARAM_INPUT, SQL_C_SLONG,   SQL_INTEGER,  0, 0, &pCharSer,   0, nullptr);
        SQLBindParameter(hstmt,  4, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_TINYINT,  0, 0, &pRace,      0, nullptr);
        SQLBindParameter(hstmt,  5, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_SMALLINT, 0, 0, &pColIdx,    0, nullptr);
        SQLBindParameter(hstmt,  6, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_TINYINT,  0, 0, &pSlotIdx,   0, nullptr);
        SQLBindParameter(hstmt,  7, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_TINYINT,  0, 0, &pNewMask,   0, nullptr);
        SQLBindParameter(hstmt,  8, SQL_PARAM_INPUT, SQL_C_BIT,     SQL_BIT,      0, 0, &pIsComp,    0, nullptr);
        SQLBindParameter(hstmt,  9, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT,   0, 0, &pCompAt,    0, nullptr);
        SQLBindParameter(hstmt, 10, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT,   0, 0, &pExpAt,     0, nullptr);
        SQLBindParameter(hstmt, 11, SQL_PARAM_INPUT, SQL_C_BIT,     SQL_BIT,      0, 0, &pRew,       0, nullptr);
        SQLBindParameter(hstmt, 12, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_TINYINT,  0, 0, &pTbl,       0, nullptr);
        SQLBindParameter(hstmt, 13, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_SMALLINT, 0, 0, &pItemIdx,   0, nullptr);
        SQLBindParameter(hstmt, 14, SQL_PARAM_INPUT, SQL_C_SSHORT,  SQL_TINYINT,  0, 0, &pUpg,       0, nullptr);
        SQLBindParameter(hstmt, 15, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT,   0, 0, &pUid,       0, nullptr);

        SQLExecDirectA(hstmt, sql, SQL_NTS);
        SQLFreeHandle(SQL_HANDLE_STMT, hstmt);
    });
}

void QueueAsyncReset(uint8_t ownerType, uint32_t ownerId, uint32_t charSerial, uint8_t raceCode, int16_t collectionIdx) {
    SynaptixCore::SubmitAsyncDbTask([=](void* hdbcVoid) {
        SQLHDBC hdbc = reinterpret_cast<SQLHDBC>(hdbcVoid);
        if (!hdbc) return;
        SQLHSTMT hstmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &hstmt))) return;

        SQLCHAR sql[] = "{CALL dbo.sp_Synaptix_DB_ModItemCollection_Reset(?,?,?,?,?)}";
        SQLSMALLINT pOwnerType = static_cast<SQLSMALLINT>(ownerType);
        SQLINTEGER  pOwnerId   = static_cast<SQLINTEGER>(ownerId);
        SQLINTEGER  pCharSer   = static_cast<SQLINTEGER>(charSerial);
        SQLSMALLINT pRace      = static_cast<SQLSMALLINT>(raceCode);
        SQLSMALLINT pColIdx    = static_cast<SQLSMALLINT>(collectionIdx);

        SQLBindParameter(hstmt, 1, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_TINYINT,  0, 0, &pOwnerType, 0, nullptr);
        SQLBindParameter(hstmt, 2, SQL_PARAM_INPUT, SQL_C_SLONG,  SQL_INTEGER,  0, 0, &pOwnerId,   0, nullptr);
        SQLBindParameter(hstmt, 3, SQL_PARAM_INPUT, SQL_C_SLONG,  SQL_INTEGER,  0, 0, &pCharSer,   0, nullptr);
        SQLBindParameter(hstmt, 4, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_TINYINT,  0, 0, &pRace,      0, nullptr);
        SQLBindParameter(hstmt, 5, SQL_PARAM_INPUT, SQL_C_SSHORT, SQL_SMALLINT, 0, 0, &pColIdx,    0, nullptr);

        SQLExecDirectA(hstmt, sql, SQL_NTS);
        SQLFreeHandle(SQL_HANDLE_STMT, hstmt);
    });
}

// ── Atomic Item Registration & Reward Grant ──────────────────────────────────

void EnsurePlayerInitialized(void* pPlayer, uint16_t clientIndex) {
    PlayerState& st = g_Players[clientIndex];
    const uint32_t charSerial = *reinterpret_cast<const uint32_t*>(static_cast<const char*>(pPlayer) + kOffObjSerial);
    if (st.active && st.charSerial == charSerial) return;

    // Reset stale slot cleanly
    st = PlayerState{};
    const PolicySnapshot pol = GetPolicySnapshot();
    st.active     = true;
    st.charSerial = charSerial;
    ResolveOwnerKey(pPlayer, pol, st.ownerType, st.ownerId, st.ownerRace, st.accountSerial, st.raceCode);
    st.loadPending = true;

    SendPolicyPacket(clientIndex, pol);
    QueueAsyncLoadForPlayer(clientIndex, charSerial, st.ownerType, st.ownerId, st.ownerRace);
}

bool GrantRewardItemSafe(void* pPlayer, uint8_t tbl, uint16_t idx) {
    if (!pPlayer || tbl == 0xFF || idx == 0xFFFF) return false;
    void* pInven = static_cast<char*>(pPlayer) + kOffPlayerDbInven;
    void* pParam = static_cast<char*>(pPlayer) + kOffPlayerParam;

    if (!fnGetIndexEmptyCon || !fnGetNewItemSerial || !fnEmbAddStorage || !fnSendRewardAddItem) {
        return false;
    }

    const bool overlap = fnIsOverLapItem ? fnIsOverLapItem(static_cast<int>(tbl)) : false;

    // Try merging into existing unlocked stack if stackable
    if (overlap && fnEmbAlterDurPoint && fnSendAdjustAmount) {
        auto* listView = reinterpret_cast<StorageListView*>(pInven);
        const int usedSlots = (std::min)(static_cast<int>(kMaxBagSlots), (std::max)(0, listView->m_nUsedNum));
        if (listView->m_pStorageList) {
            for (int i = 0; i < usedSlots; ++i) {
                auto* con = reinterpret_cast<DbConDisk*>(listView->m_pStorageList + static_cast<size_t>(i) * kStorageConStride);
                if (con->m_bLoad && con->m_byTableCode == tbl && con->m_wItemIndex == idx &&
                    !con->m_bLock && con->m_byCsMethod == 0 && (con->m_dwDur + 1u) <= kMaxStackFallback) {
                    const uint32_t newDur = fnEmbAlterDurPoint(pPlayer, kInvenStorageCode, static_cast<uint8_t>(i), 1, true, true);
                    fnSendAdjustAmount(pPlayer, kInvenStorageCode, con->m_wSerial, newDur);
                    return true;
                }
            }
        }
    }

    // Must have an empty slot (pre-checked before consuming item!)
    if (fnGetIndexEmptyCon(pInven) == 255) {
        return false;
    }

    DbConDisk tmp{};
    std::memset(&tmp, 0, sizeof(tmp));
    tmp.m_bLoad       = 1;
    tmp.m_byTableCode = tbl;
    tmp.m_wItemIndex  = idx;
    tmp.m_dwDur       = overlap ? 1u : (fnGetItemDurPoint ? fnGetItemDurPoint(static_cast<int>(tbl), static_cast<int>(idx)) : 1u);
    const int sockets = fnGetDefUpgSocketNum ? fnGetDefUpgSocketNum(static_cast<int>(tbl), static_cast<int>(idx)) : 0;
    tmp.m_dwLv        = fnGetBitAfterSetLim ? fnGetBitAfterSetLim(static_cast<uint8_t>(sockets > 0 ? sockets : 0)) : 0x0FFFFFFFu;
    tmp.m_wSerial     = fnGetNewItemSerial(pParam);
    tmp.m_lnUID       = 0; // Emb_AddStorage assigns UIDGenerator::getuid automatically

    if (fnPcGiveItem) {
        // pc_GiveItem internally runs Emb_AddStorage + SendMsg_RewardAddItem(reason=4) + history log
        // Safe because we already verified GetIndexEmptyCon != 255 above!
        return fnPcGiveItem(pPlayer, &tmp, "ItemColReward", false);
    }

    void* pAdded = fnEmbAddStorage(pPlayer, kInvenStorageCode, &tmp, false, true);
    if (!pAdded) return false;
    fnSendRewardAddItem(pPlayer, pAdded, 0);
    return true;
}

void HandleRegisterRequest(void* pPlayer, uint16_t clientIndex, const ItemCollectionProtocol::RegisterItemRequest& req) {
    using ItemCollectionProtocol::RegisterResult;

    const PolicySnapshot pol = GetPolicySnapshot();
    if (!pol.enabled) {
        SendRegisterResult(clientIndex, RegisterResult::Disabled, req.collectionIdx, req.slotIdx, 0, false, false, 0);
        return;
    }

    EnsurePlayerInitialized(pPlayer, clientIndex);
    PlayerState& st = g_Players[clientIndex];

    if (!st.loaded) {
        SendRegisterResult(clientIndex, RegisterResult::NotLoadedYet, req.collectionIdx, req.slotIdx, 0, false, false, 0);
        return;
    }

    // Anti-spam rate limit
    const uint64_t nowMs = NowTickMs();
    if (st.lastRegisterMs != 0 && (nowMs - st.lastRegisterMs) < pol.registerCooldownMs) {
        SendRegisterResult(clientIndex, RegisterResult::BusyOrInvalidState, req.collectionIdx, req.slotIdx, 0, false, false, 0);
        return;
    }

    // Alive / not corpse / not in player trade
    const bool isLive    = *reinterpret_cast<const bool*>(static_cast<const char*>(pPlayer) + kOffObjLive);
    const bool isCorpse  = *reinterpret_cast<const bool*>(static_cast<const char*>(pPlayer) + kOffObjCorpse);
    const bool inTrade   = *reinterpret_cast<const bool*>(static_cast<const char*>(pPlayer) + kOffPlayerDTradeMode);
    if (!isLive || isCorpse || inTrade) {
        SendRegisterResult(clientIndex, RegisterResult::BusyOrInvalidState, req.collectionIdx, req.slotIdx, 0, false, false, 0);
        return;
    }

    // Lookup collection under catalog lock (copy entry out so no lock held during ZoneServer calls)
    ::ItemCollection::CatalogEntry entry{};
    {
        std::lock_guard<std::mutex> catLock(g_CatalogMutex);
        const auto* found = g_Catalog.FindByIndex(req.collectionIdx);
        if (!found || !g_Catalog.IsEntryEnabled(*found, pol.allowInactiveRows, pol.allowMismatch0002500)) {
            SendRegisterResult(clientIndex, RegisterResult::InvalidCollection, req.collectionIdx, req.slotIdx, 0, false, false, 0);
            return;
        }
        entry = *found;
    }

    if (req.slotIdx >= entry.slotCount || req.bagSlot >= kMaxBagSlots) {
        SendRegisterResult(clientIndex, RegisterResult::InvalidSlot, req.collectionIdx, req.slotIdx, 0, false, false, 0);
        return;
    }

    // Race check when collection targets a specific race subset
    const uint8_t playerRaceBit = static_cast<uint8_t>(1u << (st.raceCode & 3u));
    if (entry.raceMask != 0 && (entry.raceMask & playerRaceBit) == 0 && entry.applyRace == 1) {
        SendRegisterResult(clientIndex, RegisterResult::RaceMismatch, req.collectionIdx, req.slotIdx, 0, false, false, 0);
        return;
    }

    const uint64_t nowUtc = NowUnixSec();
    const auto compIt = st.completed.find(req.collectionIdx);
    if (compIt != st.completed.end()) {
        const bool expired = pol.enablePeriodExpiry &&
                             compIt->second.expiresAtUtc > 0 &&
                             nowUtc >= compIt->second.expiresAtUtc;
        if (!expired) {
            SendRegisterResult(clientIndex, RegisterResult::AlreadyCompleted, req.collectionIdx, req.slotIdx, entry.FullSlotMask(), true, compIt->second.rewardClaimed, static_cast<uint32_t>(compIt->second.expiresAtUtc));
            return;
        }
        // Expired timed event collection: allow re-registration from scratch
        st.completed.erase(compIt);
        st.slotMasks.erase(req.collectionIdx);
    }

    const uint8_t curMask = (st.slotMasks.count(req.collectionIdx) ? st.slotMasks[req.collectionIdx] : 0u);
    const uint8_t bit = static_cast<uint8_t>(1u << req.slotIdx);
    if ((curMask & bit) != 0) {
        SendRegisterResult(clientIndex, RegisterResult::AlreadyFilled, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
        return;
    }

    // Locate item in player's bag storage
    void* pInven = static_cast<char*>(pPlayer) + kOffPlayerDbInven;
    auto* listView = reinterpret_cast<StorageListView*>(pInven);
    if (!listView->m_pStorageList || req.bagSlot >= static_cast<uint32_t>((std::min)(static_cast<int>(kMaxBagSlots), (std::max)(0, listView->m_nUsedNum)))) {
        SendRegisterResult(clientIndex, RegisterResult::ItemNotFound, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
        return;
    }

    auto* con = reinterpret_cast<DbConDisk*>(listView->m_pStorageList + static_cast<size_t>(req.bagSlot) * kStorageConStride);
    if (!con->m_bLoad || con->m_wSerial != req.itemSerial) {
        SendRegisterResult(clientIndex, RegisterResult::ItemNotFound, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
        return;
    }

    // Native lock + Synaptix ItemLock check (MANDATORY)
    if (con->m_bLock != 0) {
        SendRegisterResult(clientIndex, RegisterResult::ItemLocked, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
        return;
    }
    if (Mods::ItemLock::IsEnabled()) {
        if (Mods::ItemLock::IsSerialLocked(st.charSerial, con->m_wSerial) ||
            Mods::ItemLock::IsItemLocked(st.charSerial, kInvenStorageCode, req.bagSlot)) {
            SendRegisterResult(clientIndex, RegisterResult::ItemLocked, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
            return;
        }
    }

    // Verify (tableCode, itemIndex) match
    const auto& targetSlot = entry.slots[req.slotIdx];
    if (con->m_byTableCode != targetSlot.tableCode || con->m_wItemIndex != targetSlot.itemIndex) {
        SendRegisterResult(clientIndex, RegisterResult::ItemMismatch, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
        return;
    }

    // Verify upgrade requirement (TTLL)
    ::ItemCollection::UpgradeCheckPolicy upgPol{};
    upgPol.requireExactUpgrade = pol.requireExactUpgrade;
    upgPol.allowHigherUpgrade  = pol.allowHigherUpgrade;
    const RegisterResult upgRes = ::ItemCollection::ValidateSlotUpgrade(
        targetSlot.talicType, targetSlot.minUpgrade, con->m_dwLv, upgPol);
    if (upgRes != RegisterResult::Ok) {
        SendRegisterResult(clientIndex, upgRes, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
        return;
    }

    const uint8_t newMask     = static_cast<uint8_t>(curMask | bit);
    const bool willComplete   = (newMask == entry.FullSlotMask());
    const bool needsRewardItem = willComplete &&
                                 entry.rewardType == ItemCollectionProtocol::RewardTypeItem &&
                                 entry.rewardItemTable != 0xFF &&
                                 entry.rewardItemIndex != 0xFFFF;

    // Pre-check free bag slot BEFORE consuming item if completing an item-reward collection!
    if (needsRewardItem) {
        const bool isStackable = fnIsOverLapItem ? fnIsOverLapItem(static_cast<int>(con->m_byTableCode)) : false;
        const bool slotWillFree = !isStackable || con->m_dwDur <= 1u;
        const uint8_t emptyIdx  = fnGetIndexEmptyCon ? fnGetIndexEmptyCon(pInven) : 255;
        if (emptyIdx == 255 && !slotWillFree) {
            SendRegisterResult(clientIndex, RegisterResult::BagFullForReward, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
            return;
        }
    }

    // Snapshot item metadata BEFORE deletion (Emb_DelStorage clears m_bLoad)
    const uint8_t  itemTbl = con->m_byTableCode;
    const uint16_t itemIdx = con->m_wItemIndex;
    const uint16_t itemSer = con->m_wSerial;
    const uint64_t itemUid = con->m_lnUID;
    const uint8_t  itemUpg = ::ItemCollection::ExtractUpgradeLevelFromDwLv(con->m_dwLv);
    const bool     overlap = fnIsOverLapItem ? fnIsOverLapItem(static_cast<int>(itemTbl)) : false;

    // Consume EXACTLY 1 unit safely
    if (overlap) {
        if (!fnEmbAlterDurPoint || con->m_dwDur < 1u) {
            SendRegisterResult(clientIndex, RegisterResult::InternalError, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
            return;
        }
        const uint32_t left = fnEmbAlterDurPoint(pPlayer, kInvenStorageCode, req.bagSlot, -1, true, true);
        // Native Emb_AlterDurPoint deletes & sends [7,23] automatically when left == 0!
        if (left > 0 && fnSendAdjustAmount) {
            fnSendAdjustAmount(pPlayer, kInvenStorageCode, itemSer, left);
        }
    } else {
        if (!fnEmbDelStorage) {
            SendRegisterResult(clientIndex, RegisterResult::InternalError, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
            return;
        }
        // Native Emb_DelStorage sends [7,23] itself when bDelete == true (do NOT double-send!)
        const char delOk = fnEmbDelStorage(pPlayer, kInvenStorageCode, req.bagSlot, false, true, "ItemCol");
        if (!delOk) {
            SendRegisterResult(clientIndex, RegisterResult::InternalError, req.collectionIdx, req.slotIdx, curMask, false, false, 0);
            return;
        }
    }

    // Commit in-memory state atomically (anti-dupe barrier)
    st.lastRegisterMs = nowMs;
    st.slotMasks[req.collectionIdx] = newMask;

    uint64_t completedAt = 0;
    uint64_t expiresAt   = 0;
    bool rewardGranted   = false;

    if (willComplete) {
        completedAt = nowUtc;
        if (pol.enablePeriodExpiry && entry.IsTimed()) {
            expiresAt = nowUtc + static_cast<uint64_t>(entry.periodSeconds);
        }
        if (needsRewardItem) {
            rewardGranted = GrantRewardItemSafe(pPlayer, entry.rewardItemTable, entry.rewardItemIndex);
        }

        CompletionRecord compRec{};
        compRec.completedAtUtc = completedAt;
        compRec.expiresAtUtc   = expiresAt;
        compRec.rewardClaimed  = rewardGranted;
        st.completed[req.collectionIdx] = compRec;

        RecomputeAndApplyPlayerStats(pPlayer, st, true);
    }

    // Persist asynchronously via raw Win32 ODBC worker
    QueueAsyncSaveRegister(
        st.ownerType, st.ownerId, st.charSerial, st.ownerRace,
        req.collectionIdx, req.slotIdx, newMask,
        willComplete, completedAt, expiresAt, rewardGranted,
        itemTbl, itemIdx, itemUpg, itemUid);

    SendRegisterResult(
        clientIndex, RegisterResult::Ok, req.collectionIdx, req.slotIdx,
        newMask, willComplete, rewardGranted, static_cast<uint32_t>(expiresAt));

    LogOp("[ItemCollection] Char=%u registered col=%u slot=%u (mask=0x%02X, complete=%d, reward=%d)",
          st.charSerial, req.collectionIdx, req.slotIdx, newMask, willComplete ? 1 : 0, rewardGranted ? 1 : 0);
}

// ── Catalog Loading Helper ───────────────────────────────────────────────────

bool LoadCatalogFromPolicyPath(const std::string& path) {
    ::ItemCollection::Catalog fresh;
    std::string err;
    if (!fresh.LoadFromFile(path, &err)) {
        char buf[384] = {};
        std::snprintf(buf, sizeof(buf), "[ItemCollection] Failed to load catalog '%s': %s", path.c_str(), err.c_str());
        SynaptixLog(buf);
        return false;
    }
    const uint32_t crc   = fresh.Crc32();
    const size_t   total = fresh.Entries().size();
    const uint32_t act   = fresh.ActiveCount();
    {
        std::lock_guard<std::mutex> lk(g_CatalogMutex);
        g_Catalog = std::move(fresh);
    }
    char buf[256] = {};
    std::snprintf(buf, sizeof(buf), "[ItemCollection] Loaded catalog '%s' (%zu entries, %u active, CRC=0x%08X)",
                  path.c_str(), total, act, crc);
    SynaptixLog(buf);
    return true;
}

} // namespace

// ============================================================================
// Pure Stat Aggregator (Header-Exported for Unit Tests)
// ============================================================================

AggregatedStats ComputeAggregatedStats(
    const ::ItemCollection::Catalog& catalog,
    const std::unordered_map<uint16_t, CompletionRecord>& completed,
    const PolicySnapshot& policy,
    uint64_t nowUtc) {
    AggregatedStats out;
    if (!policy.enabled || !catalog.IsLoaded()) return out;

    for (const auto& kv : completed) {
        const uint16_t colIdx = kv.first;
        const CompletionRecord& rec = kv.second;
        if (policy.enablePeriodExpiry && rec.expiresAtUtc > 0 && nowUtc >= rec.expiresAtUtc) {
            continue;
        }
        const auto* entry = catalog.FindByIndex(colIdx);
        if (!entry) continue;
        if (!catalog.IsEntryEnabled(*entry, policy.allowInactiveRows, policy.allowMismatch0002500)) {
            continue;
        }

        ++out.activeCompletedCount;
        if (entry->rewardType != ItemCollectionProtocol::RewardTypeEffect) continue;

        for (uint8_t i = 0; i < entry->effCount; ++i) {
            const uint16_t code = entry->effects[i].code;
            if (code == 0 || code >= AggregatedStats::kMaxEffectCode || !::ItemCollection::IsKnownEffectCode(code)) {
                continue;
            }
            float effScale = policy.globalStatScale;
            const auto ovIt = policy.effectOverrides.find(code);
            if (ovIt != policy.effectOverrides.end()) {
                if (!ovIt->second.enabled) continue;
                effScale *= ovIt->second.scale;
            }
            out.byCode[code] += entry->effects[i].valueNative * effScale;
        }
    }

    // Apply per-effect caps deterministically after summation
    for (const auto& ov : policy.effectOverrides) {
        if (ov.first < AggregatedStats::kMaxEffectCode && ov.second.cap > 0.0f) {
            if (out.byCode[ov.first] > ov.second.cap) {
                out.byCode[ov.first] = ov.second.cap;
            }
        }
    }
    return out;
}

// ============================================================================
// Public Server API
// ============================================================================

PolicySnapshot GetPolicySnapshot() {
    std::lock_guard<std::mutex> lk(g_PolicyMutex);
    return g_Policy;
}

bool IsEnabled() {
    std::lock_guard<std::mutex> lk(g_PolicyMutex);
    return g_Policy.enabled;
}

uint32_t GetLoadedCatalogCrc32() {
    std::lock_guard<std::mutex> lk(g_CatalogMutex);
    return g_Catalog.Crc32();
}

int Lua_ApplyItemCollectionPolicy(lua_State* L) {
    if (!L) return 0;

    PolicySnapshot next{};
    lua_getglobal(L, "System_Mod_ItemCollection");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "Config");
        if (lua_istable(L, -1)) {
            auto readBool = [&](const char* k, bool def) -> bool {
                lua_getfield(L, -1, k);
                bool r = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : def;
                lua_pop(L, 1);
                return r;
            };
            auto readFloat = [&](const char* k, float def) -> float {
                lua_getfield(L, -1, k);
                float r = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : def;
                lua_pop(L, 1);
                return r;
            };
            auto readString = [&](const char* k, const char* def) -> std::string {
                lua_getfield(L, -1, k);
                std::string r = lua_isstring(L, -1) ? lua_tostring(L, -1) : def;
                lua_pop(L, 1);
                return r;
            };

            next.enabled              = readBool("Enabled", false);
            const std::string scope   = readString("Scope", "character");
            next.scopeMode            = (scope == "account_race") ? ItemCollectionProtocol::ScopeAccountRace
                                                                  : ItemCollectionProtocol::ScopeCharacter;
            next.catalogPath          = readString("CatalogPath", "Synaptix/Data/ItemCollection.bin");
            next.requireExactUpgrade  = readBool("RequireExactUpgrade", false);
            next.allowHigherUpgrade   = readBool("AllowHigherUpgrade", true);
            next.enablePeriodExpiry   = readBool("EnablePeriodExpiry", true);
            next.enableNpcButton      = readBool("EnableNpcButton", true);
            next.allowInactiveRows    = readBool("AllowInactiveRows", false);
            next.allowMismatch0002500 = readBool("AllowMismatch0002500", true);
            next.globalStatScale      = (std::max)(0.0f, (std::min)(10.0f, readFloat("GlobalStatScale", 1.0f)));
            const float cd            = readFloat("RegisterCooldownMs", 250.0f);
            next.registerCooldownMs   = static_cast<uint32_t>((std::max)(50.0f, (std::min)(5000.0f, cd)));
            next.logOperations        = readBool("LogOperations", false);

            lua_getfield(L, -1, "EffectOverrides");
            if (lua_istable(L, -1)) {
                lua_pushnil(L);
                while (lua_next(L, -2) != 0) {
                    if (lua_isnumber(L, -2) && lua_istable(L, -1)) {
                        const int code = static_cast<int>(lua_tonumber(L, -2));
                        if (code > 0 && code < static_cast<int>(AggregatedStats::kMaxEffectCode)) {
                            EffectOverride ov{};
                            lua_getfield(L, -1, "enabled");
                            if (lua_isboolean(L, -1)) ov.enabled = (lua_toboolean(L, -1) != 0);
                            lua_pop(L, 1);

                            lua_getfield(L, -1, "scale");
                            if (lua_isnumber(L, -1)) ov.scale = static_cast<float>(lua_tonumber(L, -1));
                            lua_pop(L, 1);

                            lua_getfield(L, -1, "cap");
                            if (lua_isnumber(L, -1)) ov.cap = static_cast<float>(lua_tonumber(L, -1));
                            lua_pop(L, 1);

                            next.effectOverrides[static_cast<uint16_t>(code)] = ov;
                        }
                    }
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    {
        std::lock_guard<std::mutex> lk(g_PolicyMutex);
        g_Policy = next;
    }

    if (next.enabled) {
        LoadCatalogFromPolicyPath(next.catalogPath);
    }

    // If already running, re-apply stats & policy to online players
    if (g_Installed.load(std::memory_order_acquire)) {
        for (uint16_t i = 0; i < kMaxPlayers; ++i) {
            if (g_Players[i].active && g_Players[i].loaded) {
                void* pPlayer = GetPlayerPtr(i);
                uint32_t ser = 0;
                if (IsValidLivePlayer(pPlayer, nullptr, &ser) && ser == g_Players[i].charSerial) {
                    SendPolicyPacket(i, next);
                    RecomputeAndApplyPlayerStats(pPlayer, g_Players[i], true);
                }
            }
        }
    }

    return 0;
}

void Install() {
    bool expected = false;
    if (!g_Installed.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }

    g_BaseExe = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    if (!g_BaseExe) {
        g_Installed.store(false, std::memory_order_release);
        return;
    }

    // Bind verified native ZoneServer functions
    fnApplyNormalStdEff  = reinterpret_cast<tApplyNormalStdEff>(g_BaseExe + kRvaApplyNormalItemStdEff);
    fnSetEffRate         = reinterpret_cast<tSetEffRate>(g_BaseExe + RVA::SetEff_Rate);
    fnSetEffPlus         = reinterpret_cast<tSetEffPlus>(g_BaseExe + RVA::SetEff_Plus);
    fnGetHP              = reinterpret_cast<tGetIntStat>(g_BaseExe + kRvaGetHP);
    fnGetFP              = reinterpret_cast<tGetIntStat>(g_BaseExe + kRvaGetFP);
    fnGetSP              = reinterpret_cast<tGetIntStat>(g_BaseExe + kRvaGetSP);
    fnSetHP              = reinterpret_cast<tSetIntStat>(g_BaseExe + kRvaSetHP);
    fnSetFP              = reinterpret_cast<tSetIntStat>(g_BaseExe + kRvaSetFP);
    fnSetSP              = reinterpret_cast<tSetIntStat>(g_BaseExe + kRvaSetSP);
    fnEmbDelStorage      = reinterpret_cast<tEmbDelStorage>(g_BaseExe + kRvaEmbDelStorage);
    fnEmbAddStorage      = reinterpret_cast<tEmbAddStorage>(g_BaseExe + kRvaEmbAddStorage);
    fnEmbAlterDurPoint   = reinterpret_cast<tEmbAlterDurPoint>(g_BaseExe + kRvaEmbAlterDurPoint);
    fnSendAdjustAmount   = reinterpret_cast<tSendAdjustAmount>(g_BaseExe + kRvaSendAdjustAmountInform);
    fnSendRewardAddItem  = reinterpret_cast<tSendRewardAddItem>(g_BaseExe + kRvaSendRewardAddItem);
    fnPcGiveItem         = reinterpret_cast<tPcGiveItem>(g_BaseExe + kRvaPcGiveItem);
    fnGetIndexEmptyCon   = reinterpret_cast<tGetIndexEmptyCon>(g_BaseExe + kRvaGetIndexEmptyCon);
    fnGetNewItemSerial   = reinterpret_cast<tGetNewItemSerial>(g_BaseExe + kRvaGetNewItemSerial);
    fnGetRaceCode        = reinterpret_cast<tGetRaceCode>(g_BaseExe + kRvaGetRaceCode);
    fnIsOverLapItem      = reinterpret_cast<tIsOverLapItem>(g_BaseExe + kRvaIsOverLapItem);
    fnGetDefUpgSocketNum = reinterpret_cast<tGetDefUpgSocketNum>(g_BaseExe + kRvaGetDefItemUpgSocketNum);
    fnGetBitAfterSetLim  = reinterpret_cast<tGetBitAfterSetLim>(g_BaseExe + kRvaGetBitAfterSetLimSocket);
    fnGetItemDurPoint    = reinterpret_cast<tGetItemDurPoint>(g_BaseExe + kRvaGetItemDurPoint);
    fnSendMsgMaxHFSP     = reinterpret_cast<tSendPlayerVoid>(g_BaseExe + kRvaSendMsgMaxHFSP);
    fnSendMsgRecover     = reinterpret_cast<tSendPlayerVoid>(g_BaseExe + kRvaSendMsgRecover);
    fnLoadSendMsgRaw     = reinterpret_cast<tLoadSendMsgRaw>(g_BaseExe + RVA::LoadSendMsg_Raw);

    // Install 7 clean non-colliding MinHook detours for non-m_EP & Have effects
    auto installHook = [](uintptr_t rva, void* detour, void** orig, const char* name) {
        LPVOID target = reinterpret_cast<LPVOID>(g_BaseExe + rva);
        if (MH_CreateHook(target, detour, orig) == MH_OK) {
            MH_EnableHook(target);
        } else {
            char buf[160] = {};
            std::snprintf(buf, sizeof(buf), "[ItemCollection] WARNING: failed to hook %s (0x%llX)",
                          name, static_cast<unsigned long long>(rva));
            SynaptixLog(buf);
        }
    };

    installHook(kRvaSetHaveEffect,            reinterpret_cast<void*>(&hkSetHaveEffect),            reinterpret_cast<void**>(&oSetHaveEffect),         "SetHaveEffect");
    installHook(kRvaGetMaxHP,                 reinterpret_cast<void*>(&hkGetMaxHP),                 reinterpret_cast<void**>(&oGetMaxHP),              "GetMaxHP");
    installHook(kRvaGetMaxFP,                 reinterpret_cast<void*>(&hkGetMaxFP),                 reinterpret_cast<void**>(&oGetMaxFP),              "GetMaxFP");
    installHook(kRvaGetMaxSP,                 reinterpret_cast<void*>(&hkGetMaxSP),                 reinterpret_cast<void**>(&oGetMaxSP),              "GetMaxSP");
    installHook(kRvaGetAttackDamPoint,        reinterpret_cast<void*>(&hkGetAttackDamPoint),        reinterpret_cast<void**>(&oGetAttackDamPoint),     "GetAttackDamPoint");
    installHook(kRvaGetDefFC,                 reinterpret_cast<void*>(&hkGetDefFC),                 reinterpret_cast<void**>(&oGetDefFC),              "GetDefFC");
    installHook(kRvaCheckDstParamAfterAttack, reinterpret_cast<void*>(&hkCheckDstParamAfterAttack), reinterpret_cast<void**>(&oCheckDstParamAfter),    "_check_dst_param_after_attack");
    installHook(kRvaUnitFrameRepairRequest,   reinterpret_cast<void*>(&hkUnitFrameRepairRequest),   reinterpret_cast<void**>(&oUnitFrameRepairReq),    "pc_UnitFrameRepairRequest");

    // Load catalog if Lua already configured it
    const PolicySnapshot pol = GetPolicySnapshot();
    if (pol.enabled && GetLoadedCatalogCrc32() == 0) {
        LoadCatalogFromPolicyPath(pol.catalogPath);
    }

    SynaptixLog("[ItemCollection] Server hooks installed (36-effect engine active; [85,18] ready).");
}

void Shutdown() {
    g_Installed.store(false, std::memory_order_release);
}

bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType, const uint8_t* body, uint32_t bodyLen) {
    // Observe native world-entry packets [3,1]/[3,3]/[3,5] non-destructively to preload DB progress
    if (byType == 3 && (bySubType == 1 || bySubType == 3 || bySubType == 5)) {
        uint16_t idx = 0;
        if (IsEnabled() && IsValidLivePlayer(pPlayer, &idx)) {
            EnsurePlayerInitialized(pPlayer, idx);
        }
        return false; // Never swallow native login packets!
    }

    if (byType != ItemCollectionProtocol::PacketType0 || bySubType != ItemCollectionProtocol::PacketType1) {
        return false;
    }

    // Always swallow [85,18] so ZoneServer never rejects/disconnects the client
    uint16_t clientIndex = 0;
    if (!IsValidLivePlayer(pPlayer, &clientIndex) || !body || bodyLen < 1) {
        return true;
    }

    const auto subOp = static_cast<ItemCollectionProtocol::SubOpcode>(body[0]);
    if (subOp == ItemCollectionProtocol::SubOpcode::C2S_SyncReq) {
        if (bodyLen != sizeof(ItemCollectionProtocol::SyncRequest)) return true;
        const PolicySnapshot pol = GetPolicySnapshot();
        SendPolicyPacket(clientIndex, pol);
        if (!pol.enabled) return true;

        EnsurePlayerInitialized(pPlayer, clientIndex);
        PlayerState& st = g_Players[clientIndex];
        if (st.loaded) {
            SendFullSync(clientIndex, st);
        }
        return true;
    }

    if (subOp == ItemCollectionProtocol::SubOpcode::C2S_RegisterItemReq) {
        if (bodyLen != sizeof(ItemCollectionProtocol::RegisterItemRequest)) return true;
        ItemCollectionProtocol::RegisterItemRequest req{};
        std::memcpy(&req, body, sizeof(req));
        HandleRegisterRequest(pPlayer, clientIndex, req);
        return true;
    }

    return true;
}

bool OnClientPacketRaw(unsigned int clientIndex, const void* pMsgHeader, void* pMsg) {
    if (!pMsgHeader || clientIndex >= kMaxPlayers) return false;
    const auto* hdr = reinterpret_cast<const WireMsgHeader*>(pMsgHeader);
    const uint32_t bodyLen = (hdr->m_wSize >= 4) ? static_cast<uint32_t>(hdr->m_wSize - 4u) : 0u;
    void* pPlayer = GetPlayerPtr(static_cast<uint16_t>(clientIndex));
    return OnClientPacket(pPlayer, hdr->m_byType[0], hdr->m_byType[1], static_cast<const uint8_t*>(pMsg), bodyLen);
}

void OnPlayerEnterWorld(unsigned int clientIndex, uint32_t /*charSerial*/) {
    if (!IsEnabled() || clientIndex >= kMaxPlayers) return;
    void* pPlayer = GetPlayerPtr(static_cast<uint16_t>(clientIndex));
    if (IsValidLivePlayer(pPlayer)) {
        EnsurePlayerInitialized(pPlayer, static_cast<uint16_t>(clientIndex));
    }
}

void OnPlayerNetClose(void* pPlayer) {
    if (!pPlayer) return;
    const uint16_t idx = *reinterpret_cast<const uint16_t*>(static_cast<const char*>(pPlayer) + kOffObjIndex);
    if (idx >= kMaxPlayers) return;
    PlayerState& st = g_Players[idx];
    if (!st.active) return;

    // Remove exact applied m_EP deltas cleanly before CCharacter::Destroy
    ApplyOrRemoveEpEffects(pPlayer, st.appliedStats, false);
    st = PlayerState{};
}

void OnMainLoopTick() {
    if (!g_Installed.load(std::memory_order_acquire)) return;

    // 1. Drain completed async DB loads on CMainThread
    std::vector<AsyncLoadResult> completedLoads;
    {
        std::lock_guard<std::mutex> lk(g_LoadQueueMutex);
        if (!g_PendingLoads.empty()) {
            completedLoads.swap(g_PendingLoads);
        }
    }

    for (auto& lr : completedLoads) {
        if (lr.clientIndex >= kMaxPlayers) continue;
        PlayerState& st = g_Players[lr.clientIndex];
        if (!st.active || st.charSerial != lr.charSerial) continue;

        st.loadPending = false;
        if (!lr.dbOk) {
            SynaptixLog("[ItemCollection] WARNING: DB load failed for player — keeping locked/fail-closed.");
            continue;
        }

        st.slotMasks.clear();
        for (const auto& s : lr.slots) {
            st.slotMasks[s.first] = s.second;
        }
        st.completed.clear();
        for (const auto& c : lr.completed) {
            st.completed[c.first] = c.second;
        }
        st.loaded = true;

        void* pPlayer = GetPlayerPtr(lr.clientIndex);
        uint32_t liveSer = 0;
        if (IsValidLivePlayer(pPlayer, nullptr, &liveSer) && liveSer == lr.charSerial) {
            RecomputeAndApplyPlayerStats(pPlayer, st, false);
            SendFullSync(lr.clientIndex, st);
        }
    }

    // 2. Periodic expiry sweep for timed Event collections (every 5 seconds)
    const uint64_t nowMs = NowTickMs();
    if (nowMs - g_LastExpirySweepMs < 5000u) return;
    g_LastExpirySweepMs = nowMs;

    const PolicySnapshot pol = GetPolicySnapshot();
    if (!pol.enabled || !pol.enablePeriodExpiry) return;

    const uint64_t nowUtc = NowUnixSec();
    for (uint16_t i = 0; i < kMaxPlayers; ++i) {
        PlayerState& st = g_Players[i];
        if (!st.active || !st.loaded || st.completed.empty()) continue;

        std::vector<uint16_t> expiredCols;
        for (const auto& kv : st.completed) {
            if (kv.second.expiresAtUtc > 0 && nowUtc >= kv.second.expiresAtUtc) {
                expiredCols.push_back(kv.first);
            }
        }
        if (expiredCols.empty()) continue;

        void* pPlayer = GetPlayerPtr(i);
        uint32_t liveSer = 0;
        if (!IsValidLivePlayer(pPlayer, nullptr, &liveSer) || liveSer != st.charSerial) continue;

        for (uint16_t colIdx : expiredCols) {
            st.completed.erase(colIdx);
            st.slotMasks.erase(colIdx);

            ItemCollectionProtocol::ExpiryNotifyPacket expPkt{};
            expPkt.subOpcode     = static_cast<uint8_t>(ItemCollectionProtocol::SubOpcode::S2C_ExpiryNotify);
            expPkt.collectionIdx = colIdx;
            expPkt.serverNowUtc  = static_cast<uint32_t>(nowUtc);
            SendGamePacket(i, &expPkt, static_cast<uint16_t>(sizeof(expPkt)));
        }
        RecomputeAndApplyPlayerStats(pPlayer, st, true);
    }
}

bool HandleGmCommand(void* pPlayer, const char* cmdLine) {
    if (!pPlayer || !cmdLine) return false;
    // Match "%collection" or "collection" (case-insensitive prefix)
    const char* p = cmdLine;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '%') ++p;
    if (_strnicmp(p, "collection", 10) != 0) return false;
    if (p[10] != '\0' && p[10] != ' ' && p[10] != '\t' && p[10] != '\r' && p[10] != '\n') return false;

    // Enforce GM privilege (m_byUserDgr >= 2)
    const uint8_t userDgr = *reinterpret_cast<const uint8_t*>(static_cast<const char*>(pPlayer) + kOffPlayerUserDgr);
    if (userDgr < 2) {
        SendGmChat(pPlayer, "collection >> ERROR (authority)");
        return true;
    }

    uint16_t idx = 0;
    if (!IsValidLivePlayer(pPlayer, &idx)) {
        SendGmChat(pPlayer, "collection >> ERROR (invalid player state)");
        return true;
    }

    std::istringstream iss(p + 10);
    std::string sub;
    iss >> sub;

    EnsurePlayerInitialized(pPlayer, idx);
    PlayerState& st = g_Players[idx];

    if (_stricmp(sub.c_str(), "reload") == 0) {
        {
            std::lock_guard<std::recursive_mutex> luaLk(g_LuaMutex);
            if (L_Main) {
                luaL_dostring(L_Main, "if System_Mod_ItemCollection and System_Mod_ItemCollection.Init then System_Mod_ItemCollection.Init() end");
            }
        }
        const PolicySnapshot pol = GetPolicySnapshot();
        size_t catalogCount = 0;
        {
            std::lock_guard<std::mutex> catLk(g_CatalogMutex);
            catalogCount = g_Catalog.Entries().size();
        }
        char buf[224] = {};
        std::snprintf(buf, sizeof(buf),
                      "collection >> OK (reloaded: enabled=%d catalog=%zu)",
                      pol.enabled ? 1 : 0, catalogCount);
        SendGmChat(pPlayer, buf);
        SynaptixLog("[ItemCollection] GM triggered reload.");
        return true;
    }

    if (sub.empty() || _stricmp(sub.c_str(), "status") == 0 || _stricmp(sub.c_str(), "info") == 0) {
        const PolicySnapshot pol = GetPolicySnapshot();
        size_t catalogCount = 0;
        {
            std::lock_guard<std::mutex> catLk(g_CatalogMutex);
            catalogCount = g_Catalog.Entries().size();
        }
        char buf[256] = {};
        std::snprintf(buf, sizeof(buf),
                      "collection >> enabled=%d catalog=%zu char=%u loaded=%d completed=%u slots=%zu atk+=%.0f def+=%.0f hp+=%.0f exp+=%.1f%%",
                      pol.enabled ? 1 : 0, catalogCount,
                      st.charSerial, st.loaded ? 1 : 0, st.appliedStats.activeCompletedCount,
                      st.slotMasks.size(), st.appliedStats.Get(40), st.appliedStats.Get(41),
                      st.appliedStats.Get(46), st.appliedStats.Get(59) * 100.0f);
        SendGmChat(pPlayer, buf);
        SynaptixLog(buf);
        return true;
    }

    if (_stricmp(sub.c_str(), "reset") == 0) {
        int targetIdx = -1;
        iss >> targetIdx;
        if (targetIdx < 0) {
            st.slotMasks.clear();
            st.completed.clear();
        } else {
            st.slotMasks.erase(static_cast<uint16_t>(targetIdx));
            st.completed.erase(static_cast<uint16_t>(targetIdx));
        }
        st.loaded = true;
        RecomputeAndApplyPlayerStats(pPlayer, st, true);
        SendFullSync(idx, st);
        QueueAsyncReset(st.ownerType, st.ownerId, st.charSerial, st.ownerRace, static_cast<int16_t>(targetIdx));
        char buf[160] = {};
        if (targetIdx < 0) {
            std::snprintf(buf, sizeof(buf), "collection reset >> OK (cleared all collections)");
        } else {
            std::snprintf(buf, sizeof(buf), "collection reset >> OK (cleared idx=%d)", targetIdx);
        }
        SendGmChat(pPlayer, buf);
        return true;
    }

    if (_stricmp(sub.c_str(), "complete") == 0) {
        int targetIdx = -1;
        if (!(iss >> targetIdx) || targetIdx < 0 || targetIdx > 65535) {
            SendGmChat(pPlayer, "collection >> usage: %collection complete <idx>");
            return true;
        }
        const uint16_t colIdx = static_cast<uint16_t>(targetIdx);

        ::ItemCollection::CatalogEntry entry{};
        const PolicySnapshot pol = GetPolicySnapshot();
        {
            std::lock_guard<std::mutex> catLk(g_CatalogMutex);
            const auto* found = g_Catalog.FindByIndex(colIdx);
            if (!found) {
                char errBuf[128] = {};
                std::snprintf(errBuf, sizeof(errBuf), "collection complete >> ERROR (idx=%u not found)", static_cast<unsigned>(colIdx));
                SendGmChat(pPlayer, errBuf);
                return true;
            }
            entry = *found;
        }
        const uint64_t nowUtc = NowUnixSec();
        const uint64_t expUtc = (pol.enablePeriodExpiry && entry.IsTimed()) ? (nowUtc + entry.periodSeconds) : 0u;
        st.loaded = true;
        st.slotMasks[colIdx] = entry.FullSlotMask();
        st.completed[colIdx] = CompletionRecord{nowUtc, expUtc, false};
        RecomputeAndApplyPlayerStats(pPlayer, st, true);
        SendFullSync(idx, st);
        QueueAsyncSaveRegister(st.ownerType, st.ownerId, st.charSerial, st.ownerRace,
                               colIdx, 255, entry.FullSlotMask(), true, nowUtc, expUtc, false, 255, 0, 0, 0);
        char okBuf[160] = {};
        std::snprintf(okBuf, sizeof(okBuf), "collection complete >> OK (idx=%u completed)", static_cast<unsigned>(colIdx));
        SendGmChat(pPlayer, okBuf);
        return true;
    }

    SendGmChat(pPlayer, "collection >> usage: %collection [status|reload|reset [idx]|complete <idx>]");
    return true;
}

std::vector<char> HandleTcpCatalogRequest(const uint8_t* reqBody, size_t reqLen, bool licenseAllowed) {
    // Fail-closed: empty reply when disallowed or disabled (Contract Freeze v1 #173)
    if (!licenseAllowed || !IsEnabled()) {
        return {};
    }

    uint32_t clientCrc = 0;
    if (reqBody && reqLen >= sizeof(ItemCollectionProtocol::TcpCatalogRequest)) {
        ItemCollectionProtocol::TcpCatalogRequest req{};
        std::memcpy(&req, reqBody, sizeof(req));
        if (req.version == ItemCollectionProtocol::CatalogWireVersion) {
            clientCrc = req.clientCrc32;
        }
    }

    std::lock_guard<std::mutex> lk(g_CatalogMutex);
    if (!g_Catalog.IsLoaded()) {
        ItemCollectionProtocol::TcpCatalogReplyHeader hdr{};
        hdr.version      = ItemCollectionProtocol::CatalogWireVersion;
        hdr.status       = static_cast<uint8_t>(ItemCollectionProtocol::CatalogReplyStatus::Disabled);
        hdr.reserved     = 0;
        hdr.crc32        = 0;
        hdr.payloadBytes = 0;
        std::vector<char> out(sizeof(hdr));
        std::memcpy(out.data(), &hdr, sizeof(hdr));
        return out;
    }

    if (clientCrc != 0 && clientCrc == g_Catalog.Crc32()) {
        ItemCollectionProtocol::TcpCatalogReplyHeader hdr{};
        hdr.version      = ItemCollectionProtocol::CatalogWireVersion;
        hdr.status       = static_cast<uint8_t>(ItemCollectionProtocol::CatalogReplyStatus::UpToDate);
        hdr.reserved     = 0;
        hdr.crc32        = g_Catalog.Crc32();
        hdr.payloadBytes = 0;
        std::vector<char> out(sizeof(hdr));
        std::memcpy(out.data(), &hdr, sizeof(hdr));
        return out;
    }

    const auto& raw = g_Catalog.RawBytes();
    if (raw.size() + sizeof(ItemCollectionProtocol::TcpCatalogReplyHeader) > ItemCollectionProtocol::MaxCatalogFrameBytes) {
        return {};
    }

    ItemCollectionProtocol::TcpCatalogReplyHeader hdr{};
    hdr.version      = ItemCollectionProtocol::CatalogWireVersion;
    hdr.status       = static_cast<uint8_t>(ItemCollectionProtocol::CatalogReplyStatus::FullPayload);
    hdr.reserved     = 0;
    hdr.crc32        = g_Catalog.Crc32();
    hdr.payloadBytes = static_cast<uint32_t>(raw.size());

    std::vector<char> out(sizeof(hdr) + raw.size());
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    std::memcpy(out.data() + sizeof(hdr), raw.data(), raw.size());
    return out;
}

} // namespace ItemCollection
} // namespace Mods
