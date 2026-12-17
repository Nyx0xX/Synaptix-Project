#include "mods/PartySizeExpansion.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "lua/LuaManager.h"
#include "MinHook.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace PartySizeExpansion {

using namespace PartySizeExpansionProtocol;

namespace {

// ============================================================================
// Verified Native ZoneServer x64 RVAs (ZoneServer_Regular_1_0_x64.exe)
// ============================================================================
constexpr size_t    kMaxPlayerSlots                    = 2532;
constexpr size_t    kCPlayerStride                     = 0xC6E0;
constexpr size_t    kCHolyStoneStride                  = 0x7C0;

// Global data RVAs
constexpr uintptr_t kRvaGlobalPartyPlayer              = 0xEA4170;   // CPartyPlayer g_PartyPlayer[2532]
constexpr uintptr_t kRvaGlobalStonePtr                 = 0xEA4140;   // CHolyStone* g_Stone
constexpr uintptr_t kRvaGlobalExpDivUnderPartyKill     = 0x832F40;   // float CPlayer::s_fExpDivUnderParty_Kill[8]
constexpr uintptr_t kRvaGlobalUnitHitExp               = 0x835420;   // float UNIT_HIT_EXP
constexpr uintptr_t kRvaGlobalMgrLvHistory             = 0xBA6CE0;   // CMgrAvatorLvHistory CPlayer::s_MgrLvHistory
constexpr uintptr_t kRvaGlobalLogSystemError           = 0x397E0DE8; // g_Main.m_logSystemError

// CPartyPlayer method RVAs
constexpr uintptr_t kRvaCPartyPlayer_EnterWorld        = 0x1C8C0;
constexpr uintptr_t kRvaCPartyPlayer_ExitWorld         = 0x1C950;
constexpr uintptr_t kRvaCPartyPlayer_PartyListInit     = 0x1C9D0;
constexpr uintptr_t kRvaCPartyPlayer_IsPartyMode       = 0x1CA50;
constexpr uintptr_t kRvaCPartyPlayer_IsPartyBoss       = 0x1CA70;
constexpr uintptr_t kRvaCPartyPlayer_IsPartyLock       = 0x1CAA0;
constexpr uintptr_t kRvaCPartyPlayer_GetPopPartyMember = 0x1CAD0;
constexpr uintptr_t kRvaCPartyPlayer_GetPtrPartyMember = 0x1CB70;
constexpr uintptr_t kRvaCPartyPlayer_GetPtrFromSerial  = 0x1CBA0;
constexpr uintptr_t kRvaCPartyPlayer_IsPartyMember     = 0x1CC50;
constexpr uintptr_t kRvaCPartyPlayer_FoundParty        = 0x1CD00;
constexpr uintptr_t kRvaCPartyPlayer_DisjointParty     = 0x1CDB0;
constexpr uintptr_t kRvaCPartyPlayer_InsertPartyMember = 0x1CF10;
constexpr uintptr_t kRvaCPartyPlayer_RemovePartyMember = 0x1CFC0;
constexpr uintptr_t kRvaCPartyPlayer_InheritBoss       = 0x1D450;
constexpr uintptr_t kRvaCPartyPlayer_SetLockMode       = 0x1D790;
constexpr uintptr_t kRvaCPartyPlayer_SetLootShareMode  = 0x1D800;
constexpr uintptr_t kRvaCPartyPlayer_SetNextLootAuthor = 0x1D9A0;
constexpr uintptr_t kRvaCPartyPlayer_IsJoinPartyLevel  = 0x1DAC0;

// World action (wa_*) RVAs
constexpr uintptr_t kRvaWa_ExitWorld                   = 0x1DDB0;
constexpr uintptr_t kRvaWa_PartyJoin                   = 0x1DFB0;
constexpr uintptr_t kRvaWa_PartySelfLeave              = 0x1E280;
constexpr uintptr_t kRvaWa_PartyForceLeave             = 0x1E450;
constexpr uintptr_t kRvaWa_PartyDisjoint               = 0x1E670;
constexpr uintptr_t kRvaWa_PartySuccession             = 0x1E7E0;
constexpr uintptr_t kRvaWa_PartyLock                   = 0x1E970;
constexpr uintptr_t kRvaWa_PartyLootShareSystem        = 0x1EAA0;

// Packet sender & helper RVAs
constexpr uintptr_t kRvaCPlayer_GetGroupTarget         = 0x1EBC0;
constexpr uintptr_t kRvaSendMsg_PartyJoinMemberResult  = 0xA0660;
constexpr uintptr_t kRvaSendMsg_PartyJoinJoinerResult  = 0xA0750;
constexpr uintptr_t kRvaSendMsg_PartyLeaveSelfResult   = 0xA0A90;
constexpr uintptr_t kRvaSendMsg_PartyLeaveCompResult   = 0xA0B40;
constexpr uintptr_t kRvaSendMsg_PartyDisjointResult    = 0xA0BE0;
constexpr uintptr_t kRvaSendMsg_PartySuccessResult     = 0xA0C70;
constexpr uintptr_t kRvaSendMsg_PartyLockResult        = 0xA0D10;
constexpr uintptr_t kRvaSendData_PartyMemberInfoToMem  = 0xA0DA0;
constexpr uintptr_t kRvaSendData_PartyMemberInfo       = 0xA10E0;
constexpr uintptr_t kRvaSendMsg_PartyAlterLootShare    = 0xA1D00;
constexpr uintptr_t kRvaSendMsg_PartyLootItemInform    = 0xA1D90;
constexpr uintptr_t kRvaSendMsg_ReleaseGroupTargetRes  = 0xA6400;
constexpr uintptr_t kRvaCDarkHole_Destroy              = 0x10CDF0;

// CPartyModeKillMonsterExpNotify RVAs
constexpr uintptr_t kRvaExpNotify_SetKillMonsterFlag   = 0x50750;
constexpr uintptr_t kRvaExpNotify_Notify               = 0x5E970;
constexpr uintptr_t kRvaExpNotify_Add                  = 0x1114F0;

// _GetPartyMemberInCircle & callers
constexpr uintptr_t kRvaGetPartyMemberInCircle         = 0x35FE0;
constexpr uintptr_t kRvaSF_IncHPCircleParty            = 0x6DB10;
constexpr uintptr_t kRvaEmb_CheckActForQuestParty      = 0x8FDB0;
constexpr uintptr_t kRvaSendMsg_DarkHoleOpenResult     = 0x9DEB0;
constexpr uintptr_t kRvaCalcExpForAnimus               = 0x32AB0;
constexpr uintptr_t kRvaCAnimus_CalcAttExp             = 0xDB310;
constexpr uintptr_t kRvaCAnimus_CalcAttExpForPlayer    = 0xDB980;
constexpr uintptr_t kRvaCalcPvP                        = 0x33C80;
constexpr uintptr_t kRvaSetDamage                      = 0x36780;

// Helper function RVAs used by detoured callers
constexpr uintptr_t kRvaCPlayerDB_GetCharNameA         = 0xF630;
constexpr uintptr_t kRvaMastery_GetCumPerMast          = 0xF790;
constexpr uintptr_t kRvaCPlayer_ReCalcMaxHFSP          = 0x356B0;
constexpr uintptr_t kRvaCPlayer_GetPartyExpDistRate    = 0x363B0;
constexpr uintptr_t kRvaCPlayer_AlterPvPPoint          = 0x38370;
constexpr uintptr_t kRvaCPlayer_IncPvPPoint            = 0x38830;
constexpr uintptr_t kRvaCPlayer_GetMasteryCumAfterAtt  = 0x3C7E0;
constexpr uintptr_t kRvaCPlayer_CheckMasteryCumLim     = 0x3E450;
constexpr uintptr_t kRvaCPlayer_IsPunished             = 0x41460;
constexpr uintptr_t kRvaCPlayerDB_GetPvPPoint          = 0x4C1C0;
constexpr uintptr_t kRvaCPlayerDB_GetCharNameW         = 0x4CD30;
constexpr uintptr_t kRvaHolySys_GetSceneCode           = 0x4D4B0;
constexpr uintptr_t kRvaCPlayer_IsChaosMode            = 0x4E4D0;
constexpr uintptr_t kRvaStatDb_GetStatIndex            = 0x4FBF0;
constexpr uintptr_t kRvaStatDb_IsRangePerMastery       = 0x4FCC0;
constexpr uintptr_t kRvaMastery_AlterCumPerMast        = 0x4FD90;
constexpr uintptr_t kRvaCPlayer_IsPassExpLimitLvDiff   = 0x50760;
constexpr uintptr_t kRvaCPlayer_Emb_CheckActForQuest   = 0x8FAE0;
constexpr uintptr_t kRvaCPlayer_SendMsg_StatInform     = 0x9A570;
constexpr uintptr_t kRvaCUserDB_Update_Stat            = 0xCE8F0;
constexpr uintptr_t kRvaPvpPointLimiter_TakePvpPoint   = 0xD9780;
constexpr uintptr_t kRvaCMonster_GetEmotionState       = 0xF3520;
constexpr uintptr_t kRvaMgrLvHistory_Kill              = 0x1C8E00;

// ============================================================================
// Verified Native Struct Field Offsets (from ZoneServer x64 ASM)
// ============================================================================
// CGameObject / CCharacter / CPlayer
constexpr uintptr_t kOffObjRecordSet                   = 0x08;    // _base_fld* m_pRecordSet
constexpr uintptr_t kOffObjIdById                      = 0x11;    // uint8_t m_ObjID.m_byID (1 = monster)
constexpr uintptr_t kOffObjIdWIndex                    = 0x12;    // uint16_t m_ObjID.m_wIndex
constexpr uintptr_t kOffObjSerial                      = 0x14;    // uint32_t m_dwObjSerial
constexpr uintptr_t kOffObjLive                        = 0x18;    // uint8_t m_bLive
constexpr uintptr_t kOffObjCorpse                      = 0x20;    // uint8_t m_bCorpse
constexpr uintptr_t kOffObjCurPosX                     = 0x28;    // float m_fCurPos[0]
constexpr uintptr_t kOffObjCurPosY                     = 0x2C;    // float m_fCurPos[1]
constexpr uintptr_t kOffObjCurPosZ                     = 0x30;    // float m_fCurPos[2]
constexpr uintptr_t kOffObjCurMap                      = 0x58;    // CMapData* m_pCurMap
constexpr uintptr_t kOffObjMapLayerIndex               = 0x68;    // uint16_t m_wMapLayerIndex

constexpr uintptr_t kOffPlayerOper                     = 0x751;   // uint8_t m_bOper
constexpr uintptr_t kOffPlayerUserDgr                  = 0x754;   // uint8_t m_byUserDgr
constexpr uintptr_t kOffPlayerTakeGravityStone         = 0x780;   // uint8_t m_bTakeGravityStone
constexpr uintptr_t kOffPlayerInGuildBattle            = 0x782;   // uint8_t m_bInGuildBattle
constexpr uintptr_t kOffPlayerGuildBattleColor         = 0x784;   // uint8_t m_byGuildBattleColorInx
constexpr uintptr_t kOffPlayerUserDB                   = 0x790;   // CUserDB* m_pUserDB
constexpr uintptr_t kOffPlayerPartyMgr                 = 0x798;   // CPartyPlayer* m_pPartyMgr
constexpr uintptr_t kOffPlayerParam                    = 0x7A0;   // CPlayerDB m_Param
constexpr uintptr_t kOffPlayerAlterMastery             = 0xA70C;  // uint32_t m_Param.m_dwAlterMastery[]
constexpr uintptr_t kOffPlayerClientIdWIndex           = 0xA9F8;  // uint16_t m_id.wIndex
constexpr uintptr_t kOffPlayerPmMst                    = 0xACD8;  // _MASTERY_PARAM m_pmMst
constexpr uintptr_t kOffPlayerBaseCumDamWpCnt          = 0xACD9;  // uint32_t m_pmMst.m_BaseCum.m_dwDamWpCnt[]
constexpr uintptr_t kOffPlayerMastUpUpdate             = 0xAF48;  // uint8_t m_pmMst.m_MastUpData.bUpdate
constexpr uintptr_t kOffPlayerUpdateEquipMast          = 0xAF52;  // uint8_t m_pmMst.m_bUpdateEquipMast
constexpr uintptr_t kOffPlayerLastBeatenPart           = 0xBD04;  // int32_t m_nLastBeatenPart
constexpr uintptr_t kOffPlayerAddDfnMstByClass         = 0xBD1C;  // int32_t m_nAddDfnMstByClass
constexpr uintptr_t kOffPlayerDefMatCount              = 0xBD99;  // uint8_t m_byDefMatCount
constexpr uintptr_t kOffPlayerRecalledAnimus           = 0xBE08;  // CAnimus* m_pRecalledAnimusChar
constexpr uintptr_t kOffPlayerUpCheckEquipEffect       = 0xC120;  // uint8_t m_bUpCheckEquipEffect
constexpr uintptr_t kOffPlayerPvpPointLimiter          = 0xC368;  // CPvpPointLimiter m_kPvpPointLimiter
constexpr uintptr_t kOffPlayerLvHistoryFileName        = 0xC628;  // char m_szLvHistoryFileName[]

// CAnimus / _monster_fld / CAttack
constexpr uintptr_t kOffAnimusMaster                   = 0x768;   // CPlayer* m_pMaster
constexpr uintptr_t kOffMonsterFldExt                  = 0x124;   // float _monster_fld::m_fExt
constexpr uintptr_t kOffMonsterFldMaxHP                = 0x6AC;   // float _monster_fld::m_fMaxHP
constexpr uintptr_t kOffAttackDamagedObjNum            = 0x14;    // int32_t CAttack::m_nDamagedObjNum
constexpr uintptr_t kOffAttackDamList                  = 0x18;    // _be_damaged_char CAttack::m_DamList[30] (stride 0x18)
constexpr size_t    kBeDamagedCharStride               = 0x18;

// Virtual table offsets (CCharacter / CPlayer / CMonster / CAnimus)
constexpr uintptr_t kVtblSendMsg_SetHPInform           = 0x50;
constexpr uintptr_t kVtblGetHP                         = 0x58;
constexpr uintptr_t kVtblSetHP                         = 0x60;
constexpr uintptr_t kVtblGetMaxHP                      = 0x68;
constexpr uintptr_t kVtblGetLevel                      = 0x100;
constexpr uintptr_t kVtblGetObjRace                    = 0x148;
constexpr uintptr_t kVtblGetObjName                    = 0x150;
constexpr uintptr_t kVtblIsInTown                      = 0x178;

// ============================================================================
// Exact Native Structs (Zero Size Drift)
// ============================================================================
#pragma pack(push, 1)
struct _CLID {
    uint16_t wIndex;
    uint32_t dwSerial;
};
static_assert(sizeof(_CLID) == 6, "_CLID must be 6 bytes");

struct _take_loot_item_inform_zocl {
    uint32_t dwTakerSerial;
    uint8_t  byItemTableCode;
    uint16_t wItemIndex;
    uint8_t  byNum;
};
static_assert(sizeof(_take_loot_item_inform_zocl) == 8, "_take_loot_item_inform_zocl must be 8 bytes");

struct _darkhole_open_result_zocl {
    uint8_t  byRetCode;
    uint16_t wHoleIndex;
    uint32_t dwHoleSerial;
};
static_assert(sizeof(_darkhole_open_result_zocl) == 7, "_darkhole_open_result_zocl must be 7 bytes");
#pragma pack(pop)

// Native CPartyPlayer layout (sizeof == 0x80, untouched in memory)
struct CPartyPlayer {
    uint8_t       m_bLogin;            // +0x00
    _CLID         m_id;                // +0x01..+0x06
    char          m_wszName[17];       // +0x07..+0x17
    uint16_t      m_wZoneIndex;        // +0x18..+0x19
    uint8_t       _pad1A[6];           // +0x1A..+0x1F
    CPartyPlayer* m_pPartyBoss;        // +0x20
    CPartyPlayer* m_pPartyMember[8];   // +0x28..+0x67
    uint8_t       m_bLock;             // +0x68
    uint8_t       m_byLootShareSystem; // +0x69
    uint8_t       _pad6A[6];           // +0x6A..+0x6F
    CPartyPlayer* m_pLootAuthor;       // +0x70
    void*         m_pDarkHole;         // +0x78
};
static_assert(offsetof(CPartyPlayer, m_id) == 0x01, "CPartyPlayer::m_id offset");
static_assert(offsetof(CPartyPlayer, m_wszName) == 0x07, "CPartyPlayer::m_wszName offset");
static_assert(offsetof(CPartyPlayer, m_wZoneIndex) == 0x18, "CPartyPlayer::m_wZoneIndex offset");
static_assert(offsetof(CPartyPlayer, m_pPartyBoss) == 0x20, "CPartyPlayer::m_pPartyBoss offset");
static_assert(offsetof(CPartyPlayer, m_pPartyMember) == 0x28, "CPartyPlayer::m_pPartyMember offset");
static_assert(offsetof(CPartyPlayer, m_bLock) == 0x68, "CPartyPlayer::m_bLock offset");
static_assert(offsetof(CPartyPlayer, m_byLootShareSystem) == 0x69, "CPartyPlayer::m_byLootShareSystem offset");
static_assert(offsetof(CPartyPlayer, m_pLootAuthor) == 0x70, "CPartyPlayer::m_pLootAuthor offset");
static_assert(offsetof(CPartyPlayer, m_pDarkHole) == 0x78, "CPartyPlayer::m_pDarkHole offset");
static_assert(sizeof(CPartyPlayer) == 0x80, "CPartyPlayer sizeof must be 0x80");

struct NativeExpNotifyHeader {
    uint8_t m_bKillMonster; // +0x00
    uint8_t m_byMemberCnt;  // +0x01
};

// ============================================================================
// Runtime Configuration & State
// ============================================================================
struct ConfigSnapshot {
    bool    enabled          = true;
    uint8_t maxPartySize     = ExpandedMaxMembers;
    bool    requireClientCap = true;
    bool    logOperations    = false;
};

struct ClientCapEntry {
    bool    capable      = false;
    uint8_t maxSupported = NativeMaxMembers;
};

static std::mutex s_ConfigMutex;
static ConfigSnapshot s_Config;
static std::atomic<bool> s_Installed{false};
static std::atomic<bool> s_EnabledAtomic{true};
static std::atomic<uint8_t> s_MaxPartySizeAtomic{ExpandedMaxMembers};
static std::atomic<bool> s_RequireClientCapAtomic{true};

// Contiguous 13-slot null-terminated sidecar indexed by boss->m_wZoneIndex
static ContiguousPartySlots<CPartyPlayer*, ExpandedMaxMembers> s_MemberSlots[kMaxPlayerSlots];

// Per-client capability state cleared on enter/exit/disconnect
static ClientCapEntry s_ClientCap[kMaxPlayerSlots];

// Main-thread bounded spill storage for CPartyModeKillMonsterExpNotify entries 8..11
static ExpNotifySpillState<void*> s_ExpSpill;

// ============================================================================
// 10 Byte-Guarded Immediate `cmp ..., 8 -> maxPartySize` Patch Sites
// (Verified byte-for-byte in BOTH Default.exe AND prebuilt ZoneServer x64)
// ============================================================================
struct ByteGuardPatch {
    const char* name;
    uintptr_t   checkRva;
    uintptr_t   imm8OffsetFromCheck;
    uint8_t     expectedBytes[12];
    bool        applied;
    uint8_t     originalByte;
};

static ByteGuardPatch s_BytePatches[] = {
    { "CItemBox::IsTakeRight",
      0x10F35E, 4, { 0x83, 0x7C, 0x24, 0x38, 0x08, 0x7D, 0x37, 0x48, 0x63, 0x44, 0x24, 0x38 }, false, 0x08 },
    { "CPlayer::pc_ChatPartyRequest",
      0x061794, 7, { 0x83, 0xBC, 0x24, 0x90, 0x01, 0x00, 0x00, 0x08, 0x7D, 0x5D, 0x48, 0x63 }, false, 0x08 },
    { "CHolyStoneSystem::GiveHSKQuest",
      0x1F57E8, 4, { 0x83, 0x7C, 0x24, 0x68, 0x08, 0x0F, 0x8D, 0xDC, 0x00, 0x00, 0x00, 0x48 }, false, 0x08 },
    { "CDarkHole::SendMsg_Destroy",
      0x10D3EA, 4, { 0x83, 0x7C, 0x24, 0x70, 0x08, 0x7D, 0x7A, 0x48, 0x63, 0x44, 0x24, 0x70 }, false, 0x08 },
    { "mgr_recall_party_player",
      0x087C1D, 4, { 0x83, 0x7C, 0x24, 0x48, 0x08, 0x0F, 0x8D, 0x98, 0x00, 0x00, 0x00, 0x48 }, false, 0x08 },
    { "CPlayer::pc_SetGroupTargetObjectRequest",
      0x0B9FEF, 4, { 0x83, 0x7C, 0x24, 0x20, 0x08, 0x0F, 0x8D, 0x4F, 0x01, 0x00, 0x00, 0x48 }, false, 0x08 },
    { "CPlayer::pc_ReleaseGroupTargetObjectRequest",
      0x0BA6DC, 4, { 0x83, 0x7C, 0x24, 0x20, 0x08, 0x0F, 0x8D, 0xA0, 0x00, 0x00, 0x00, 0x48 }, false, 0x08 },
    { "CPlayer::pc_RefreshGroupTargetPosition",
      0x0BAA99, 4, { 0x83, 0x7C, 0x24, 0x20, 0x08, 0x0F, 0x8D, 0xE2, 0x00, 0x00, 0x00, 0x48 }, false, 0x08 },
    { "CPlayer::pc_SetGroupMapPointRequest",
      0x0BC1EA, 4, { 0x83, 0x7C, 0x24, 0x30, 0x08, 0x0F, 0x8D, 0xC8, 0x00, 0x00, 0x00, 0x48 }, false, 0x08 },
    { "CMonster::_BossDieWriteLog_Start",
      0x0F3CC4, 7, { 0x83, 0xBC, 0x24, 0x64, 0x06, 0x00, 0x00, 0x08, 0x0F, 0x8D, 0x88, 0x00 }, false, 0x08 },
};

static std::vector<void*> s_InstalledHookTargets;

// ============================================================================
// Logging & Utility Helpers
// ============================================================================
static void LogOp(const char* fmt, ...) {
    bool shouldLog = false;
    {
        std::lock_guard<std::mutex> lk(s_ConfigMutex);
        shouldLog = s_Config.logOperations;
    }
    if (!shouldLog && !SynaptixCore::IsDebugMode()) {
        return;
    }
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    SynaptixLog(buf);
}

static uintptr_t ExeBase() {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) {
        base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    }
    return base;
}

template <typename T>
static inline T ReadAt(const void* obj, uintptr_t offset) {
    return *reinterpret_cast<const T*>(reinterpret_cast<uintptr_t>(obj) + offset);
}

template <typename T>
static inline void WriteAt(void* obj, uintptr_t offset, T val) {
    *reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(obj) + offset) = val;
}

template <typename T>
static inline T* PtrAt(void* obj, uintptr_t offset) {
    return reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(obj) + offset);
}

static inline void* PlayerByZoneIndex(uint16_t zoneIndex) {
    if (zoneIndex >= kMaxPlayerSlots) return nullptr;
    uintptr_t base = ExeBase();
    if (!base) return nullptr;
    return reinterpret_cast<void*>(base + RVA::g_Player + static_cast<uintptr_t>(zoneIndex) * kCPlayerStride);
}

static inline CPartyPlayer* PartyPlayerByIndex(uint16_t index) {
    if (index >= kMaxPlayerSlots) return nullptr;
    uintptr_t base = ExeBase();
    if (!base) return nullptr;
    return reinterpret_cast<CPartyPlayer*>(base + kRvaGlobalPartyPlayer) + index;
}

static inline bool ResolveZoneIndexFromPlayer(void* pPlayer, uint16_t& outIdx) {
    if (!pPlayer) return false;
    uintptr_t base = ExeBase();
    if (!base) return false;
    uintptr_t arrBase = base + RVA::g_Player;
    uintptr_t ptr = reinterpret_cast<uintptr_t>(pPlayer);
    if (ptr < arrBase) return false;
    uintptr_t diff = ptr - arrBase;
    if ((diff % kCPlayerStride) != 0) return false;
    uintptr_t idx = diff / kCPlayerStride;
    if (idx >= kMaxPlayerSlots) return false;
    outIdx = static_cast<uint16_t>(idx);
    return true;
}

// ============================================================================
// Virtual Method Dispatch Helpers
// ============================================================================
static inline int CallVtblGetLevel(void* pChar) {
    using Fn = int(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblGetLevel / sizeof(void*)])(pChar);
}

static inline int CallVtblGetHP(void* pChar) {
    using Fn = int(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblGetHP / sizeof(void*)])(pChar);
}

static inline int CallVtblGetMaxHP(void* pChar) {
    using Fn = int(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblGetMaxHP / sizeof(void*)])(pChar);
}

static inline uint8_t CallVtblSetHP(void* pChar, int nHP, bool bOver) {
    using Fn = uint8_t(__fastcall*)(void*, int, bool);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblSetHP / sizeof(void*)])(pChar, nHP, bOver);
}

static inline void CallVtblSendMsgSetHPInform(void* pChar) {
    using Fn = void(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    reinterpret_cast<Fn>(vtbl[kVtblSendMsg_SetHPInform / sizeof(void*)])(pChar);
}

static inline int CallVtblGetObjRace(void* pChar) {
    using Fn = int(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblGetObjRace / sizeof(void*)])(pChar);
}

static inline char* CallVtblGetObjName(void* pChar) {
    using Fn = char*(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblGetObjName / sizeof(void*)])(pChar);
}

static inline bool CallVtblIsInTown(void* pChar) {
    using Fn = bool(__fastcall*)(void*);
    void** vtbl = *reinterpret_cast<void***>(pChar);
    return reinterpret_cast<Fn>(vtbl[kVtblIsInTown / sizeof(void*)])(pChar);
}

// ============================================================================
// Raw Packet & Chat Feedback Helpers
// ============================================================================
using tLoadSendMsgRaw = int(__fastcall*)(void* pNetProc, unsigned int dwClientIndex,
                                         uint8_t* byType, char* szMsg, uint16_t wLen);

static bool SendRawPacket(uint16_t clientIndex, uint8_t type0, uint8_t type1,
                          const void* payload, uint16_t payloadLen) {
    if (clientIndex >= kMaxPlayerSlots || !payload || payloadLen == 0) return false;
    uintptr_t base = ExeBase();
    if (!base) return false;
    void* pNetProc = *reinterpret_cast<void**>(base + RVA::g_NetProcess);
    if (!pNetProc || IsBadReadPtr(pNetProc, sizeof(void*))) return false;
    auto fnLoadSend = reinterpret_cast<tLoadSendMsgRaw>(base + RVA::LoadSendMsg_Raw);
    uint8_t byType[2] = { type0, type1 };
    return fnLoadSend(pNetProc, static_cast<unsigned int>(clientIndex), byType,
                      const_cast<char*>(static_cast<const char*>(payload)), payloadLen) != 0;
}

static void SendConfigSyncToClient(uint16_t zoneIndex) {
    ConfigSync pkt{};
    pkt.subOpcode        = static_cast<uint8_t>(SubOpcode::S2C_ConfigSync);
    pkt.maxPartyMembers  = GetMaxPartySize();
    pkt.requireClientCap = GetRequireClientCap() ? 1 : 0;
    pkt.flags            = IsEnabled() ? FlagModEnabled : FlagNone;
    SendRawPacket(zoneIndex, PacketType0, PacketType1, &pkt, static_cast<uint16_t>(sizeof(pkt)));
}

static void BroadcastConfigSyncToCapableClients() {
    for (uint16_t i = 0; i < static_cast<uint16_t>(kMaxPlayerSlots); ++i) {
        if (!s_ClientCap[i].capable) continue;
        void* pPlayer = PlayerByZoneIndex(i);
        if (!pPlayer || IsBadReadPtr(pPlayer, 0x800)) continue;
        if (ReadAt<uint8_t>(pPlayer, kOffPlayerOper) == 0) continue;
        SendConfigSyncToClient(i);
    }
}

static void SendGmChatReply(void* pPlayer, const char* fmt, ...) {
    if (!pPlayer) return;
    uintptr_t base = ExeBase();
    if (!base) return;
    using tSendChatTrans = void(__fastcall*)(void*, int, unsigned int, unsigned int,
                                             int, char*, unsigned int, void*);
    auto fnSendChat = reinterpret_cast<tSendChatTrans>(base + RVA::SendData_ChatTrans);
    char msg[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf_s(msg, sizeof(msg), _TRUNCATE, fmt, args);
    va_end(args);
    fnSendChat(pPlayer, 0, 0xFFFFFFFFu, 0xFFu, 0, msg, 0xFFu, nullptr);
}

// ============================================================================
// Sidecar Synchronization Helpers
// ============================================================================
static inline void MirrorSlotsToNative(CPartyPlayer* pBoss, uint16_t bossIdx) {
    if (!pBoss || bossIdx >= kMaxPlayerSlots) return;
    for (size_t i = 0; i < NativeMaxMembers; ++i) {
        pBoss->m_pPartyMember[i] = s_MemberSlots[bossIdx].slots[i];
    }
}

// Lazily initializes sidecar from native m_pPartyMember[0..7] if a party already existed.
static inline ContiguousPartySlots<CPartyPlayer*, ExpandedMaxMembers>* GetSyncedBossSlots(CPartyPlayer* pBoss) {
    if (!pBoss || pBoss->m_wZoneIndex >= kMaxPlayerSlots) return nullptr;
    auto& slots = s_MemberSlots[pBoss->m_wZoneIndex];
    if (pBoss->m_pPartyBoss == pBoss && slots.slots[0] == nullptr && pBoss->m_pPartyMember[0] != nullptr) {
        slots.Clear();
        size_t dst = 0;
        for (size_t i = 0; i < NativeMaxMembers; ++i) {
            if (!pBoss->m_pPartyMember[i]) break;
            slots.slots[dst++] = pBoss->m_pPartyMember[i];
        }
        slots.slots[dst] = nullptr;
    }
    return &slots;
}

static inline void ReleaseGroupTargetIfActive(void* pPlayer) {
    if (!pPlayer || ReadAt<uint8_t>(pPlayer, kOffPlayerOper) == 0) return;
    uintptr_t base = ExeBase();
    using tGetGroupTarget = void*(__fastcall*)(void*, uint8_t);
    using tReleaseTarget  = void(__fastcall*)(void*, uint8_t);
    auto fnGetTarget = reinterpret_cast<tGetGroupTarget>(base + kRvaCPlayer_GetGroupTarget);
    auto fnRelease   = reinterpret_cast<tReleaseTarget>(base + kRvaSendMsg_ReleaseGroupTargetRes);
    void* pTargetSlot = fnGetTarget(pPlayer, 0);
    if (pTargetSlot && *reinterpret_cast<void**>(pTargetSlot) != nullptr) {
        fnRelease(pPlayer, 0);
    }
}

static inline uint8_t ActiveRuntimeCap() {
    if (!s_EnabledAtomic.load(std::memory_order_acquire)) {
        return NativeMaxMembers;
    }
    return ClampPartyCapacity(s_MaxPartySizeAtomic.load(std::memory_order_acquire));
}

// ============================================================================
// Byte-Guarded Immediate Patch Engine
// ============================================================================
static bool WriteSingleByteProtected(uintptr_t addr, uint8_t value) {
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<LPVOID>(addr), 1, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    *reinterpret_cast<uint8_t*>(addr) = value;
    DWORD dummy = 0;
    VirtualProtect(reinterpret_cast<LPVOID>(addr), 1, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), 1);
    return true;
}

static size_t ApplyOrUpdateBytePatches(uint8_t newImm8) {
    uintptr_t base = ExeBase();
    if (!base) return 0;
    size_t activeCount = 0;

    for (auto& patch : s_BytePatches) {
        uintptr_t checkAddr = base + patch.checkRva;
        uintptr_t immAddr   = checkAddr + patch.imm8OffsetFromCheck;

        if (!patch.applied) {
            if (IsBadReadPtr(reinterpret_cast<const void*>(checkAddr), sizeof(patch.expectedBytes))) {
                LogOp("[PartySizeExpansion] Patch skipped (unreadable): %s @ RVA 0x%llX",
                      patch.name, static_cast<unsigned long long>(patch.checkRva));
                continue;
            }
            if (std::memcmp(reinterpret_cast<const void*>(checkAddr),
                            patch.expectedBytes, sizeof(patch.expectedBytes)) != 0) {
                LogOp("[PartySizeExpansion] Patch skipped (byte mismatch): %s @ RVA 0x%llX",
                      patch.name, static_cast<unsigned long long>(patch.checkRva));
                continue;
            }
            patch.originalByte = *reinterpret_cast<const uint8_t*>(immAddr);
            if (WriteSingleByteProtected(immAddr, newImm8)) {
                patch.applied = true;
                ++activeCount;
            }
        } else {
            if (WriteSingleByteProtected(immAddr, newImm8)) {
                ++activeCount;
            }
        }
    }
    return activeCount;
}

static void RestoreBytePatches() {
    uintptr_t base = ExeBase();
    if (!base) return;
    for (auto& patch : s_BytePatches) {
        if (!patch.applied) continue;
        uintptr_t immAddr = base + patch.checkRva + patch.imm8OffsetFromCheck;
        WriteSingleByteProtected(immAddr, patch.originalByte);
        patch.applied = false;
    }
}

// ============================================================================
// Original Trampoline Pointers
// ============================================================================
using tCParty_EnterWorld         = void(__fastcall*)(CPartyPlayer*, void*, uint16_t);
using tCParty_ExitWorld          = void(__fastcall*)(CPartyPlayer*, CPartyPlayer**);
using tCParty_PartyListInit      = void(__fastcall*)(CPartyPlayer*);
using tCParty_GetPopPartyMember  = int(__fastcall*)(CPartyPlayer*);
using tCParty_GetPtrPartyMember  = CPartyPlayer**(__fastcall*)(CPartyPlayer*);
using tCParty_GetPtrFromSerial   = CPartyPlayer*(__fastcall*)(CPartyPlayer*, uint32_t);
using tCParty_IsPartyMember      = uint8_t(__fastcall*)(CPartyPlayer*, void*);
using tCParty_FoundParty         = uint8_t(__fastcall*)(CPartyPlayer*, CPartyPlayer*);
using tCParty_DisjointParty      = uint8_t(__fastcall*)(CPartyPlayer*);
using tCParty_InsertPartyMember  = uint8_t(__fastcall*)(CPartyPlayer*, CPartyPlayer*);
using tCParty_RemovePartyMember  = uint8_t(__fastcall*)(CPartyPlayer*, CPartyPlayer*, CPartyPlayer**);
using tCParty_InheritBoss        = uint8_t(__fastcall*)(CPartyPlayer*, CPartyPlayer*);
using tCParty_SetNextLootAuthor  = void(__fastcall*)(CPartyPlayer*);
using tCParty_IsJoinPartyLevel   = uint8_t(__fastcall*)(CPartyPlayer*, int, float);

using tWa_ExitWorld              = void(__fastcall*)(_CLID*);
using tWa_PartyJoin              = void(__fastcall*)(_CLID*, _CLID*);
using tWa_PartySelfLeave         = void(__fastcall*)(_CLID*);
using tWa_PartyForceLeave        = void(__fastcall*)(_CLID*, _CLID*);
using tWa_PartyDisjoint          = void(__fastcall*)(_CLID*);
using tWa_PartySuccession        = void(__fastcall*)(_CLID*, _CLID*);
using tWa_PartyLock              = void(__fastcall*)(_CLID*, bool);
using tWa_PartyLootShareSystem   = void(__fastcall*)(_CLID*, uint8_t);

using tSendMsg_JoinJoinerResult  = void(__fastcall*)(void*);
using tSendMsg_PartyLootItemInf  = void(__fastcall*)(void*, uint32_t, uint8_t, uint16_t, uint8_t);

using tExpNotify_Add             = uint8_t(__fastcall*)(void*, void*, float);
using tExpNotify_Notify          = void(__fastcall*)(void*);

using tGetPartyMemberInCircle    = uint8_t(__fastcall*)(void*, void**, int, bool);
using tSF_IncHPCircleParty       = bool(__fastcall*)(void*, void*, float);
using tEmb_CheckActForQuestParty = void(__fastcall*)(void*, int, char*, uint16_t);
using tSendMsg_DarkHoleOpenRes   = void(__fastcall*)(void*, uint32_t, int, uint8_t, uint16_t, uint32_t);
using tCalcExpForAnimus          = void(__fastcall*)(void*, void*, int, void*);
using tCAnimus_CalcAttExp        = void(__fastcall*)(void*, void*);
using tCAnimus_CalcAttExpPlayer  = void(__fastcall*)(void*, void*);
using tCalcPvP                   = void(__fastcall*)(void*, void*, uint8_t);
using tSetDamage                 = int(__fastcall*)(void*, int, void*, int, bool, int, uint32_t, bool);

static tCParty_EnterWorld         Orig_CParty_EnterWorld         = nullptr;
static tCParty_ExitWorld          Orig_CParty_ExitWorld          = nullptr;
static tCParty_PartyListInit      Orig_CParty_PartyListInit      = nullptr;
static tCParty_GetPopPartyMember  Orig_CParty_GetPopPartyMember  = nullptr;
static tCParty_GetPtrPartyMember  Orig_CParty_GetPtrPartyMember  = nullptr;
static tCParty_GetPtrFromSerial   Orig_CParty_GetPtrFromSerial   = nullptr;
static tCParty_IsPartyMember      Orig_CParty_IsPartyMember      = nullptr;
static tCParty_FoundParty         Orig_CParty_FoundParty         = nullptr;
static tCParty_DisjointParty      Orig_CParty_DisjointParty      = nullptr;
static tCParty_InsertPartyMember  Orig_CParty_InsertPartyMember  = nullptr;
static tCParty_RemovePartyMember  Orig_CParty_RemovePartyMember  = nullptr;
static tCParty_InheritBoss        Orig_CParty_InheritBoss        = nullptr;
static tCParty_SetNextLootAuthor  Orig_CParty_SetNextLootAuthor  = nullptr;
static tCParty_IsJoinPartyLevel   Orig_CParty_IsJoinPartyLevel   = nullptr;

static tWa_ExitWorld              Orig_Wa_ExitWorld              = nullptr;
static tWa_PartyJoin              Orig_Wa_PartyJoin              = nullptr;
static tWa_PartySelfLeave         Orig_Wa_PartySelfLeave         = nullptr;
static tWa_PartyForceLeave        Orig_Wa_PartyForceLeave        = nullptr;
static tWa_PartyDisjoint          Orig_Wa_PartyDisjoint          = nullptr;
static tWa_PartySuccession        Orig_Wa_PartySuccession        = nullptr;
static tWa_PartyLock              Orig_Wa_PartyLock              = nullptr;
static tWa_PartyLootShareSystem   Orig_Wa_PartyLootShareSystem   = nullptr;

static tSendMsg_JoinJoinerResult  Orig_SendMsg_JoinJoinerResult  = nullptr;
static tSendMsg_PartyLootItemInf  Orig_SendMsg_PartyLootItemInf  = nullptr;

static tExpNotify_Add             Orig_ExpNotify_Add             = nullptr;
static tExpNotify_Notify          Orig_ExpNotify_Notify          = nullptr;

static tGetPartyMemberInCircle    Orig_GetPartyMemberInCircle    = nullptr;
static tSF_IncHPCircleParty       Orig_SF_IncHPCircleParty       = nullptr;
static tEmb_CheckActForQuestParty Orig_Emb_CheckActForQuestParty = nullptr;
static tSendMsg_DarkHoleOpenRes   Orig_SendMsg_DarkHoleOpenRes   = nullptr;
static tCalcExpForAnimus          Orig_CalcExpForAnimus          = nullptr;
static tCAnimus_CalcAttExp        Orig_CAnimus_CalcAttExp        = nullptr;
static tCAnimus_CalcAttExpPlayer  Orig_CAnimus_CalcAttExpPlayer  = nullptr;
static tCalcPvP                   Orig_CalcPvP                   = nullptr;
static tSetDamage                 Orig_SetDamage                 = nullptr;

// ============================================================================
// PART 1: Core CPartyPlayer Method Detours (14 Detours)
// ============================================================================
static void __fastcall Detour_CParty_EnterWorld(CPartyPlayer* pThis, void* pData, uint16_t wZoneIndex) {
    // Do NOT clear s_ClientCap[wZoneIndex] here: the client enters gameState==20 and sends
    // C2S_ClientCapHello ([85, 20]) during world loading BEFORE CPlayer::Create -> wa_EnterWorld
    // -> CPartyPlayer::EnterWorld runs. Clearing here wipes the already-acknowledged handshake
    // back to capable=false. Teardown is handled on disconnect/lobby via OnPlayerNetClose & ExitWorld.
    Orig_CParty_EnterWorld(pThis, pData, wZoneIndex);
}

static void __fastcall Detour_CParty_ExitWorld(CPartyPlayer* pThis, CPartyPlayer** ppoutNewBoss) {
    if (pThis && pThis->m_wZoneIndex < kMaxPlayerSlots) {
        s_ClientCap[pThis->m_wZoneIndex] = {};
    }
    Orig_CParty_ExitWorld(pThis, ppoutNewBoss);
}

static void __fastcall Detour_CParty_PartyListInit(CPartyPlayer* pThis) {
    if (!pThis) return;
    pThis->m_pPartyBoss = nullptr;
    for (size_t i = 0; i < NativeMaxMembers; ++i) {
        pThis->m_pPartyMember[i] = nullptr;
    }
    pThis->m_bLock = 0;
    if (pThis->m_wZoneIndex < kMaxPlayerSlots) {
        s_MemberSlots[pThis->m_wZoneIndex].Clear();
    }
}

static int __fastcall Detour_CParty_GetPopPartyMember(CPartyPlayer* pThis) {
    if (!pThis || !pThis->m_pPartyBoss) return 0;
    auto* slots = GetSyncedBossSlots(pThis->m_pPartyBoss);
    if (!slots) return 0;
    return static_cast<int>(slots->Count(ExpandedMaxMembers));
}

static CPartyPlayer** __fastcall Detour_CParty_GetPtrPartyMember(CPartyPlayer* pThis) {
    if (!pThis || !pThis->m_pPartyBoss) return nullptr;
    auto* slots = GetSyncedBossSlots(pThis->m_pPartyBoss);
    if (!slots) return pThis->m_pPartyBoss->m_pPartyMember;
    return slots->slots;
}

static CPartyPlayer* __fastcall Detour_CParty_GetPtrFromSerial(CPartyPlayer* pThis, uint32_t dwWorldSerial) {
    if (!pThis || !pThis->m_pPartyBoss) return nullptr;
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pThis);
    if (!ppMem) return nullptr;
    for (size_t i = 0; i < ExpandedMaxMembers; ++i) {
        if (!ppMem[i]) return nullptr;
        if (ppMem[i]->m_id.dwSerial == dwWorldSerial) return ppMem[i];
    }
    return nullptr;
}

static uint8_t __fastcall Detour_CParty_IsPartyMember(CPartyPlayer* pThis, void* pkObj) {
    if (!pThis || !pkObj) return 0;
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pThis);
    if (!ppMem) return 0;
    uint32_t objSerial = ReadAt<uint32_t>(pkObj, kOffObjSerial);
    for (size_t i = 0; i < ExpandedMaxMembers && ppMem[i]; ++i) {
        if (ppMem[i]->m_id.dwSerial == objSerial) return 1;
    }
    return 0;
}

static uint8_t __fastcall Detour_CParty_InsertPartyMember(CPartyPlayer* pThis, CPartyPlayer* pJoiner) {
    if (!pThis || !pJoiner) return 0;
    if (pThis->m_pPartyBoss != pThis) return 0;
    auto* slots = GetSyncedBossSlots(pThis);
    if (!slots) return 0;

    uint8_t configuredMax = ActiveRuntimeCap();
    bool requireCap = s_RequireClientCapAtomic.load(std::memory_order_acquire);

    bool joinerCapable = false;
    uint8_t minSupported = ExpandedMaxMembers;
    if (pJoiner->m_wZoneIndex < kMaxPlayerSlots) {
        joinerCapable = s_ClientCap[pJoiner->m_wZoneIndex].capable;
        minSupported = ClampPartyCapacity(s_ClientCap[pJoiner->m_wZoneIndex].maxSupported);
    }

    bool allExistingCapable = true;
    const uint8_t curCount = slots->Count(ExpandedMaxMembers);
    for (uint8_t i = 0; i < curCount; ++i) {
        CPartyPlayer* member = slots->slots[i];
        if (!member || member->m_wZoneIndex >= kMaxPlayerSlots) {
            allExistingCapable = false;
            break;
        }
        const auto& cap = s_ClientCap[member->m_wZoneIndex];
        if (!cap.capable) {
            allExistingCapable = false;
            break;
        }
        uint8_t memberMax = ClampPartyCapacity(cap.maxSupported);
        if (memberMax < minSupported) {
            minSupported = memberMax;
        }
    }

    uint8_t effectiveCap = EffectivePartyCap(
        configuredMax, requireCap, joinerCapable, minSupported, allExistingCapable);

    if (!slots->Insert(pJoiner, effectiveCap)) {
        if (curCount >= NativeMaxMembers && curCount < configuredMax) {
            LogOp("[PartySizeExpansion] Join blocked by cap (%u/%u, requireCap=%d, joinerCap=%d, existingCap=%d)",
                  static_cast<unsigned>(curCount), static_cast<unsigned>(effectiveCap),
                  requireCap ? 1 : 0, joinerCapable ? 1 : 0, allExistingCapable ? 1 : 0);
        }
        return 0;
    }

    pJoiner->m_pPartyBoss = pThis;
    MirrorSlotsToNative(pThis, pThis->m_wZoneIndex);
    return 1;
}

static uint8_t __fastcall Detour_CParty_FoundParty(CPartyPlayer* pThis, CPartyPlayer* pParticiper) {
    if (!pThis || !pParticiper) return 0;
    if (pThis->m_pPartyBoss != nullptr) return 0;
    if (pParticiper->m_pPartyBoss != nullptr) return 0;

    Detour_CParty_PartyListInit(pThis);
    pThis->m_pPartyBoss = pThis;
    pThis->m_byLootShareSystem = 0;
    pThis->m_pLootAuthor = pThis;

    if (pThis->m_wZoneIndex < kMaxPlayerSlots) {
        s_MemberSlots[pThis->m_wZoneIndex].slots[0] = pThis;
        s_MemberSlots[pThis->m_wZoneIndex].slots[1] = nullptr;
        MirrorSlotsToNative(pThis, pThis->m_wZoneIndex);
    } else {
        pThis->m_pPartyMember[0] = pThis;
    }

    Detour_CParty_InsertPartyMember(pThis, pParticiper);
    return 1;
}

static uint8_t __fastcall Detour_CParty_DisjointParty(CPartyPlayer* pThis) {
    if (!pThis || pThis->m_pPartyBoss != pThis) return 0;

    uintptr_t base = ExeBase();
    if (pThis->m_pDarkHole) {
        using tDarkHoleDestroy = uint8_t(__fastcall*)(void*);
        reinterpret_cast<tDarkHoleDestroy>(base + kRvaCDarkHole_Destroy)(pThis->m_pDarkHole);
        pThis->m_pDarkHole = nullptr;
    }

    CPartyPlayer* snapshot[ExpandedMaxMembers] = {};
    auto* slots = GetSyncedBossSlots(pThis);
    if (slots) {
        for (size_t i = 0; i < ExpandedMaxMembers; ++i) {
            snapshot[i] = slots->slots[i];
        }
    }

    for (size_t i = 0; i < ExpandedMaxMembers && snapshot[i]; ++i) {
        void* pOne = PlayerByZoneIndex(snapshot[i]->m_wZoneIndex);
        ReleaseGroupTargetIfActive(pOne);
    }

    for (size_t k = 1; k < ExpandedMaxMembers && snapshot[k]; ++k) {
        Detour_CParty_PartyListInit(snapshot[k]);
    }
    Detour_CParty_PartyListInit(pThis);
    return 1;
}

static uint8_t __fastcall Detour_CParty_RemovePartyMember(CPartyPlayer* pThis,
                                                          CPartyPlayer* pExiter,
                                                          CPartyPlayer** ppoutNewBoss) {
    if (!pThis || !pExiter) return 0;
    if (pThis->m_pPartyBoss != pThis) return 0;
    if (pExiter->m_pPartyBoss != pThis) return 0;

    auto* slots = GetSyncedBossSlots(pThis);
    if (!slots || !slots->Contains(pExiter, ExpandedMaxMembers)) return 0;

    uint8_t nPartyNum = slots->Count(ExpandedMaxMembers);
    if (nPartyNum <= 2) {
        Detour_CParty_DisjointParty(pThis);
        if (ppoutNewBoss) *ppoutNewBoss = nullptr;
        return 1;
    }

    CPartyPlayer* pNewBoss = pThis;
    if (pThis->m_pLootAuthor == pExiter) {
        pThis->m_pLootAuthor = slots->ComputeNextLootAuthor(pThis->m_pLootAuthor, ExpandedMaxMembers);
    }

    if (pThis == pExiter) {
        pNewBoss = slots->slots[1];
        if (!pNewBoss || pNewBoss->m_wZoneIndex >= kMaxPlayerSlots) {
            Detour_CParty_DisjointParty(pThis);
            if (ppoutNewBoss) *ppoutNewBoss = nullptr;
            return 1;
        }

        uint8_t savedLootShare = pThis->m_byLootShareSystem;
        CPartyPlayer* savedLootAuthor = (pThis->m_pLootAuthor == pThis) ? pNewBoss : pThis->m_pLootAuthor;

        CPartyPlayer* remaining[ExpandedMaxMembers] = {};
        size_t remCount = 0;
        for (size_t m = 1; m < ExpandedMaxMembers && slots->slots[m]; ++m) {
            remaining[remCount++] = slots->slots[m];
        }

        Detour_CParty_PartyListInit(pNewBoss);
        pNewBoss->m_pPartyBoss = pNewBoss;
        pNewBoss->m_byLootShareSystem = savedLootShare;
        pNewBoss->m_pLootAuthor = savedLootAuthor;

        auto& newSlots = s_MemberSlots[pNewBoss->m_wZoneIndex];
        newSlots.Clear();
        for (size_t m = 0; m < remCount; ++m) {
            newSlots.slots[m] = remaining[m];
            remaining[m]->m_pPartyBoss = pNewBoss;
        }
        newSlots.slots[remCount] = nullptr;
        MirrorSlotsToNative(pNewBoss, pNewBoss->m_wZoneIndex);

        for (size_t m = 0; m < remCount; ++m) {
            void* pOne = PlayerByZoneIndex(remaining[m]->m_wZoneIndex);
            ReleaseGroupTargetIfActive(pOne);
        }
    } else {
        slots->Remove(pExiter, ExpandedMaxMembers);
        MirrorSlotsToNative(pThis, pThis->m_wZoneIndex);

        void* pOne = PlayerByZoneIndex(pExiter->m_wZoneIndex);
        ReleaseGroupTargetIfActive(pOne);
    }

    Detour_CParty_PartyListInit(pExiter);
    if (ppoutNewBoss) *ppoutNewBoss = pNewBoss;
    return 1;
}

static uint8_t __fastcall Detour_CParty_InheritBoss(CPartyPlayer* pThis, CPartyPlayer* pSuccessor) {
    if (!pThis || !pSuccessor) return 0;
    if (pThis->m_pPartyBoss != pThis) return 0;
    if (pSuccessor->m_pPartyBoss != pThis) return 0;

    auto* oldSlots = GetSyncedBossSlots(pThis);
    if (!oldSlots) return 0;

    int succIdx = oldSlots->FindIndex(pSuccessor, ExpandedMaxMembers);
    if (succIdx < 0) return 0;

    if (pThis->m_pLootAuthor == pSuccessor) {
        pThis->m_pLootAuthor = oldSlots->ComputeNextLootAuthor(pThis->m_pLootAuthor, ExpandedMaxMembers);
    }

    // Exact native right-shift of [0..succIdx-1] so pSuccessor moves to [0]
    if (succIdx > 0) {
        CPartyPlayer* pBuffer = oldSlots->slots[0];
        for (int m = 0; m < succIdx; ++m) {
            CPartyPlayer* p = pBuffer;
            pBuffer = oldSlots->slots[m + 1];
            oldSlots->slots[m + 1] = p;
        }
        oldSlots->slots[0] = pSuccessor;
    }

    uint16_t newBossIdx = pSuccessor->m_wZoneIndex;
    uint16_t oldBossIdx = pThis->m_wZoneIndex;
    if (newBossIdx >= kMaxPlayerSlots) return 0;

    ContiguousPartySlots<CPartyPlayer*, ExpandedMaxMembers> rotated = *oldSlots;
    if (oldBossIdx < kMaxPlayerSlots && oldBossIdx != newBossIdx) {
        s_MemberSlots[oldBossIdx].Clear();
    }
    s_MemberSlots[newBossIdx] = rotated;

    pSuccessor->m_byLootShareSystem = pThis->m_byLootShareSystem;
    pSuccessor->m_pLootAuthor = pThis->m_pLootAuthor;
    MirrorSlotsToNative(pSuccessor, newBossIdx);

    for (size_t k = 0; k < ExpandedMaxMembers && rotated.slots[k]; ++k) {
        rotated.slots[k]->m_pPartyBoss = pSuccessor;
    }

    for (size_t k = 0; k < ExpandedMaxMembers && rotated.slots[k]; ++k) {
        void* pOne = PlayerByZoneIndex(rotated.slots[k]->m_wZoneIndex);
        ReleaseGroupTargetIfActive(pOne);
    }

    return 1;
}

static void __fastcall Detour_CParty_SetNextLootAuthor(CPartyPlayer* pThis) {
    if (!pThis || !pThis->m_pPartyBoss) return;
    CPartyPlayer* pBoss = pThis->m_pPartyBoss;
    if (pBoss->m_byLootShareSystem != 2) return;
    auto* slots = GetSyncedBossSlots(pBoss);
    if (!slots) return;
    pBoss->m_pLootAuthor = slots->ComputeNextLootAuthor(pBoss->m_pLootAuthor, ExpandedMaxMembers);
}

static uint8_t __fastcall Detour_CParty_IsJoinPartyLevel(CPartyPlayer* pThis, int nJoinerLevel, float fProf) {
    if (!pThis) return 0;
    if (pThis->m_pPartyBoss != nullptr) {
        uint8_t byMin = 0xFF;
        uint8_t byMax = 0;
        CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pThis);
        if (ppMem) {
            for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
                void* pMemObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
                if (!pMemObj) continue;
                int lv = CallVtblGetLevel(pMemObj);
                if (static_cast<int>(byMin) > lv) byMin = static_cast<uint8_t>(lv);
                if (static_cast<int>(byMax) < lv) byMax = static_cast<uint8_t>(lv);
            }
        }
        if (byMin == 0xFF || byMax == 0 || static_cast<int>(byMin) > static_cast<int>(byMax)) {
            return 0;
        }
        if (nJoinerLevel > static_cast<int>(byMax) &&
            static_cast<float>(nJoinerLevel - static_cast<int>(byMin)) > (fProf + 10.0f)) {
            return 0;
        }
        if (nJoinerLevel < static_cast<int>(byMin) &&
            static_cast<float>(static_cast<int>(byMax) - nJoinerLevel) > (fProf + 10.0f)) {
            return 0;
        }
        return 1;
    } else {
        void* p = PlayerByZoneIndex(pThis->m_wZoneIndex);
        if (!p) return 0;
        int lv = CallVtblGetLevel(p);
        if (static_cast<float>(std::abs(lv - nJoinerLevel)) > (fProf + 10.0f)) {
            return 0;
        }
        return 1;
    }
}

// ============================================================================
// PART 2: wa_* Actions & [16,7] / [16,30] Senders (10 Detours)
// ============================================================================
static void __fastcall Detour_Wa_ExitWorld(_CLID* pidWorld) {
    if (!pidWorld) return;
    CPartyPlayer* pAvator = PartyPlayerByIndex(pidWorld->wIndex);
    if (!pAvator) return;
    if (pAvator->m_id.dwSerial != pidWorld->dwSerial || !pAvator->m_bLogin) return;

    uintptr_t base = ExeBase();
    using tSendLeaveSelf = void(__fastcall*)(void*, CPartyPlayer*, bool);
    using tSendSuccess   = void(__fastcall*)(void*, CPartyPlayer*);
    auto fnSendLeaveSelf = reinterpret_cast<tSendLeaveSelf>(base + kRvaSendMsg_PartyLeaveSelfResult);
    auto fnSendSuccess   = reinterpret_cast<tSendSuccess>(base + kRvaSendMsg_PartySuccessResult);

    CPartyPlayer* pOldBoss = pAvator->m_pPartyBoss;
    CPartyPlayer* pNewBoss = pAvator->m_pPartyBoss;

    if (pAvator->m_pPartyBoss != nullptr) {
        CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pAvator);
        if (ppMem) {
            for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
                if (ppMem[m] != pAvator) {
                    void* pMemberObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
                    if (pMemberObj) fnSendLeaveSelf(pMemberObj, pAvator, true);
                }
            }
        }
    }

    Detour_CParty_ExitWorld(pAvator, &pNewBoss);

    if (pNewBoss && pNewBoss != pOldBoss) {
        CPartyPlayer** ppMemNew = Detour_CParty_GetPtrPartyMember(pNewBoss);
        if (ppMemNew) {
            for (size_t j = 0; j < ExpandedMaxMembers && ppMemNew[j]; ++j) {
                void* pMemberObj = PlayerByZoneIndex(ppMemNew[j]->m_wZoneIndex);
                if (pMemberObj) fnSendSuccess(pMemberObj, pNewBoss);
            }
        }
    }
}

static void __fastcall Detour_Wa_PartyJoin(_CLID* pidBoss, _CLID* pidJoiner) {
    if (!pidBoss || !pidJoiner) return;
    CPartyPlayer* pBoss   = PartyPlayerByIndex(pidBoss->wIndex);
    CPartyPlayer* pJoiner = PartyPlayerByIndex(pidJoiner->wIndex);
    if (!pBoss || !pJoiner) return;

    if (pBoss->m_id.dwSerial != pidBoss->dwSerial ||
        pJoiner->m_id.dwSerial != pidJoiner->dwSerial ||
        !pBoss->m_bLogin || !pJoiner->m_bLogin ||
        pJoiner->m_pPartyBoss != nullptr ||
        (pBoss->m_pPartyBoss != nullptr && pBoss->m_pPartyBoss != pBoss) ||
        (pBoss->m_pPartyBoss != nullptr && pBoss->m_pPartyBoss->m_bLock != 0)) {
        return;
    }

    if (pBoss->m_pPartyBoss == pBoss) {
        if (!Detour_CParty_InsertPartyMember(pBoss, pJoiner)) return;
    } else if (pBoss->m_pPartyBoss == nullptr) {
        if (!Detour_CParty_FoundParty(pBoss, pJoiner)) return;
    }

    uintptr_t base = ExeBase();
    using tSendJoinMember = void(__fastcall*)(void*, CPartyPlayer*, uint8_t);
    using tSendJoinJoiner = void(__fastcall*)(void*);
    using tSendMemberInfo = void(__fastcall*)(void*, uint16_t);
    using tSendInfoToMem  = void(__fastcall*)(void*);
    auto fnSendJoinMember = reinterpret_cast<tSendJoinMember>(base + kRvaSendMsg_PartyJoinMemberResult);
    auto fnSendJoinJoiner = reinterpret_cast<tSendJoinJoiner>(base + kRvaSendMsg_PartyJoinJoinerResult);
    auto fnSendMemberInfo = reinterpret_cast<tSendMemberInfo>(base + kRvaSendData_PartyMemberInfo);
    auto fnSendInfoToMem  = reinterpret_cast<tSendInfoToMem>(base + kRvaSendData_PartyMemberInfoToMem);

    void* pJoinerObj = PlayerByZoneIndex(pJoiner->m_wZoneIndex);
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pBoss);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
            if (ppMem[m] != pJoiner) {
                void* pMemberObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
                if (pMemberObj) fnSendJoinMember(pMemberObj, pJoiner, pBoss->m_byLootShareSystem);
            }
        }
    }

    if (pJoinerObj) {
        fnSendJoinJoiner(pJoinerObj);
    }

    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
            if (ppMem[m] != pJoiner) {
                void* pMemberObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
                if (pMemberObj) fnSendMemberInfo(pMemberObj, pJoiner->m_wZoneIndex);
            }
        }
    }

    if (pJoinerObj) {
        fnSendInfoToMem(pJoinerObj);
    }
}

static void __fastcall Detour_Wa_PartySelfLeave(_CLID* pidLeaver) {
    if (!pidLeaver) return;
    CPartyPlayer* pLeaver = PartyPlayerByIndex(pidLeaver->wIndex);
    if (!pLeaver) return;
    CPartyPlayer* pBoss = pLeaver->m_pPartyBoss;
    if (!pBoss || pLeaver->m_id.dwSerial != pidLeaver->dwSerial ||
        !pLeaver->m_bLogin || pBoss->m_pPartyBoss != pBoss) {
        return;
    }

    CPartyPlayer* pCopyMember[ExpandedMaxMembers] = {};
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pBoss);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers; ++m) {
            pCopyMember[m] = ppMem[m];
            if (!pCopyMember[m]) break;
        }
    }

    CPartyPlayer* pNewBoss = nullptr;
    if (Detour_CParty_RemovePartyMember(pBoss, pLeaver, &pNewBoss)) {
        uintptr_t base = ExeBase();
        using tSendLeaveSelf = void(__fastcall*)(void*, CPartyPlayer*, bool);
        auto fnSendLeaveSelf = reinterpret_cast<tSendLeaveSelf>(base + kRvaSendMsg_PartyLeaveSelfResult);
        for (size_t m = 0; m < ExpandedMaxMembers && pCopyMember[m]; ++m) {
            void* pMemberObj = PlayerByZoneIndex(pCopyMember[m]->m_wZoneIndex);
            if (pMemberObj) fnSendLeaveSelf(pMemberObj, pLeaver, false);
        }
    }
}

static void __fastcall Detour_Wa_PartyForceLeave(_CLID* pidBoss, _CLID* pidLeaver) {
    if (!pidBoss || !pidLeaver) return;
    CPartyPlayer* pBoss   = PartyPlayerByIndex(pidBoss->wIndex);
    CPartyPlayer* pLeaver = PartyPlayerByIndex(pidLeaver->wIndex);
    if (!pBoss || !pLeaver) return;

    if (pBoss->m_id.dwSerial != pidBoss->dwSerial ||
        pLeaver->m_id.dwSerial != pidLeaver->dwSerial ||
        !pBoss->m_bLogin || !pLeaver->m_bLogin ||
        pLeaver->m_pPartyBoss != pBoss || pBoss->m_pPartyBoss != pBoss) {
        return;
    }

    CPartyPlayer* pCopyMember[ExpandedMaxMembers] = {};
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pBoss);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers; ++m) {
            pCopyMember[m] = ppMem[m];
            if (!pCopyMember[m]) break;
        }
    }

    CPartyPlayer* pNewBoss = nullptr;
    if (Detour_CParty_RemovePartyMember(pBoss, pLeaver, &pNewBoss)) {
        uintptr_t base = ExeBase();
        using tSendLeaveComp = void(__fastcall*)(void*, CPartyPlayer*);
        auto fnSendLeaveComp = reinterpret_cast<tSendLeaveComp>(base + kRvaSendMsg_PartyLeaveCompResult);
        for (size_t m = 0; m < ExpandedMaxMembers && pCopyMember[m]; ++m) {
            void* pMemberObj = PlayerByZoneIndex(pCopyMember[m]->m_wZoneIndex);
            if (pMemberObj) fnSendLeaveComp(pMemberObj, pLeaver);
        }
    }
}

static void __fastcall Detour_Wa_PartyDisjoint(_CLID* pidBoss) {
    if (!pidBoss) return;
    CPartyPlayer* pBoss = PartyPlayerByIndex(pidBoss->wIndex);
    if (!pBoss) return;
    if (pBoss->m_id.dwSerial != pidBoss->dwSerial || pBoss->m_pPartyBoss != pBoss) return;

    CPartyPlayer* pCopyMember[ExpandedMaxMembers] = {};
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pBoss);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers; ++m) {
            pCopyMember[m] = ppMem[m];
            if (!pCopyMember[m]) break;
        }
    }

    Detour_CParty_DisjointParty(pBoss);

    uintptr_t base = ExeBase();
    using tSendDisjoint = void(__fastcall*)(void*, uint8_t);
    auto fnSendDisjoint = reinterpret_cast<tSendDisjoint>(base + kRvaSendMsg_PartyDisjointResult);
    for (size_t m = 0; m < ExpandedMaxMembers && pCopyMember[m]; ++m) {
        void* pMemberObj = PlayerByZoneIndex(pCopyMember[m]->m_wZoneIndex);
        if (pMemberObj) fnSendDisjoint(pMemberObj, 1u);
    }
}

static void __fastcall Detour_Wa_PartySuccession(_CLID* pidBoss, _CLID* pidSuccessor) {
    if (!pidBoss || !pidSuccessor) return;
    CPartyPlayer* pBoss      = PartyPlayerByIndex(pidBoss->wIndex);
    CPartyPlayer* pSuccessor = PartyPlayerByIndex(pidSuccessor->wIndex);
    if (!pBoss || !pSuccessor) return;

    if (pBoss->m_id.dwSerial != pidBoss->dwSerial ||
        pSuccessor->m_id.dwSerial != pidSuccessor->dwSerial ||
        !pBoss->m_bLogin || !pSuccessor->m_bLogin ||
        pBoss->m_pPartyBoss != pBoss || pSuccessor->m_pPartyBoss != pBoss) {
        return;
    }

    if (!Detour_CParty_InheritBoss(pBoss, pSuccessor)) return;

    uintptr_t base = ExeBase();
    using tSendSuccess = void(__fastcall*)(void*, CPartyPlayer*);
    auto fnSendSuccess = reinterpret_cast<tSendSuccess>(base + kRvaSendMsg_PartySuccessResult);
    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pSuccessor);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
            void* pMemberObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
            if (pMemberObj) fnSendSuccess(pMemberObj, pSuccessor);
        }
    }
}

static void __fastcall Detour_Wa_PartyLock(_CLID* pidBoss, bool bLock) {
    if (!pidBoss) return;
    CPartyPlayer* pBoss = PartyPlayerByIndex(pidBoss->wIndex);
    if (!pBoss) return;
    if (pBoss->m_id.dwSerial != pidBoss->dwSerial ||
        !pBoss->m_bLogin || pBoss->m_pPartyBoss != pBoss ||
        (pBoss->m_bLock != 0) == bLock) {
        return;
    }

    uintptr_t base = ExeBase();
    using tSetLockMode = uint8_t(__fastcall*)(CPartyPlayer*, bool);
    using tSendLockRes = void(__fastcall*)(void*, uint8_t);
    auto fnSetLockMode = reinterpret_cast<tSetLockMode>(base + kRvaCPartyPlayer_SetLockMode);
    auto fnSendLockRes = reinterpret_cast<tSendLockRes>(base + kRvaSendMsg_PartyLockResult);

    if (!fnSetLockMode(pBoss, bLock)) return;

    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pBoss);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
            void* pMemberObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
            if (pMemberObj) fnSendLockRes(pMemberObj, bLock ? 1u : 0u);
        }
    }
}

static void __fastcall Detour_Wa_PartyLootShareSystem(_CLID* pidBoss, uint8_t byLootShareMode) {
    if (!pidBoss) return;
    CPartyPlayer* pBoss = PartyPlayerByIndex(pidBoss->wIndex);
    if (!pBoss) return;
    if (pBoss->m_id.dwSerial != pidBoss->dwSerial ||
        !pBoss->m_bLogin || pBoss->m_pPartyBoss != pBoss) {
        return;
    }

    uintptr_t base = ExeBase();
    using tSetLootMode  = uint8_t(__fastcall*)(CPartyPlayer*, uint8_t);
    using tSendLootMode = void(__fastcall*)(void*, uint8_t);
    auto fnSetLootMode  = reinterpret_cast<tSetLootMode>(base + kRvaCPartyPlayer_SetLootShareMode);
    auto fnSendLootMode = reinterpret_cast<tSendLootMode>(base + kRvaSendMsg_PartyAlterLootShare);

    if (!fnSetLootMode(pBoss, byLootShareMode)) return;

    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pBoss);
    if (ppMem) {
        for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
            void* pMemberObj = PlayerByZoneIndex(ppMem[m]->m_wZoneIndex);
            if (pMemberObj) fnSendLootMode(pMemberObj, byLootShareMode);
        }
    }
}

static void __fastcall Detour_SendMsg_PartyJoinJoinerResult(void* pPlayer) {
    if (!pPlayer) return;
    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pPlayer, kOffPlayerPartyMgr);
    if (!pPartyMgr || !pPartyMgr->m_pPartyBoss) return;

    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pPartyMgr);
    if (!ppMem) return;

    PartyJoinerResult12 send{};
    send.byLootShareMode = pPartyMgr->m_pPartyBoss->m_byLootShareSystem;

    uint8_t outCount = 0;
    for (size_t m = 0; m < ExpandedMaxMembers && ppMem[m]; ++m) {
        if (ppMem[m] == pPartyMgr) continue;
        if (outCount >= ExpandedMaxOtherSlots) break;
        send.List[outCount].wIndex   = ppMem[m]->m_id.wIndex;
        send.List[outCount].dwSerial = ppMem[m]->m_id.dwSerial;
        std::memset(send.List[outCount].wszAvatorName, 0, sizeof(send.List[outCount].wszAvatorName));
        strncpy_s(send.List[outCount].wszAvatorName, sizeof(send.List[outCount].wszAvatorName),
                  ppMem[m]->m_wszName, _TRUNCATE);
        ++outCount;
    }

    send.byListNum = outCount;
    uint16_t nLen = ComputeJoinerResultPayloadSize(send.byListNum);
    if (nLen == 0) return;

    uint16_t clientIdx = ReadAt<uint16_t>(pPlayer, kOffObjIdWIndex);
    SendRawPacket(clientIdx, NativePartyMainType, NativeJoinerResultSub, &send, nLen);
}

static void __fastcall Detour_SendMsg_PartyLootItemInform(void* pPlayer,
                                                          uint32_t dwTakerSerial,
                                                          uint8_t byTableCode,
                                                          uint16_t wItemIndex,
                                                          uint8_t byNum) {
    if (!pPlayer) return;
    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pPlayer, kOffPlayerPartyMgr);
    if (!pPartyMgr) return;

    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pPartyMgr);
    if (!ppMem) return;

    _take_loot_item_inform_zocl send{};
    send.dwTakerSerial   = dwTakerSerial;
    send.byItemTableCode = byTableCode;
    send.wItemIndex      = wItemIndex;
    send.byNum           = byNum;

    for (size_t i = 0; i < ExpandedMaxMembers && ppMem[i]; ++i) {
        SendRawPacket(ppMem[i]->m_wZoneIndex, 16u, 30u, &send, static_cast<uint16_t>(sizeof(send)));
    }
}

// ============================================================================
// PART 3: CPartyModeKillMonsterExpNotify Spill Hooks (2 Detours)
// ============================================================================
static uint8_t __fastcall Detour_ExpNotify_Add(void* pThis, void* pkMember, float fExp) {
    if (!pThis || !pkMember) return 0;
    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pkMember, kOffPlayerPartyMgr);
    if (!pPartyMgr || !pPartyMgr->m_pPartyBoss) return 0;

    auto* hdr = reinterpret_cast<NativeExpNotifyHeader*>(pThis);
    if (hdr->m_byMemberCnt < NativeExpNotifyCap) {
        if (hdr->m_byMemberCnt == 0) {
            s_ExpSpill.Reset(pThis);
        }
        return Orig_ExpNotify_Add(pThis, pkMember, fExp);
    }

    // Spill slots 8..11 into main-thread bounded sidecar
    return s_ExpSpill.TryPush(pThis, pkMember, fExp) ? 1u : 0u;
}

static void __fastcall Detour_ExpNotify_Notify(void* pThis) {
    Orig_ExpNotify_Notify(pThis);
    if (!pThis) return;

    auto* hdr = reinterpret_cast<NativeExpNotifyHeader*>(pThis);
    if (hdr->m_bKillMonster && s_ExpSpill.Matches(pThis)) {
        for (uint8_t i = 0; i < s_ExpSpill.count; ++i) {
            void* pkMember = s_ExpSpill.entries[i].player;
            float fExp     = s_ExpSpill.entries[i].exp;
            // Exact match to CPartyModeKillMonsterExpNotify::CExpInfo::Notify (0x1115B0):
            // sends [11, 30] with 4-byte float fExp when pkMember && m_bOper && fExp != 0.0f
            if (pkMember && ReadAt<uint8_t>(pkMember, kOffPlayerOper) != 0 && fExp != 0.0f) {
                uint16_t clientIdx = ReadAt<uint16_t>(pkMember, kOffObjIdWIndex);
                SendRawPacket(clientIdx, 11u, 30u, &fExp, static_cast<uint16_t>(sizeof(fExp)));
            }
        }
    }
    if (s_ExpSpill.owner == pThis) {
        s_ExpSpill.Reset(nullptr);
    }
}

// ============================================================================
// PART 4: _GetPartyMemberInCircle (nMax-Safe) + All 10 Callers (12-Member)
// ============================================================================
static uint8_t __fastcall Detour_GetPartyMemberInCircle(void* pThis, void** out_ppMember, int nMax, bool bOne) {
    if (!pThis || !out_ppMember || nMax <= 0) return 0;

    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pThis, kOffPlayerPartyMgr);
    if (!pPartyMgr) return 0;

    CPartyPlayer** ppMem = Detour_CParty_GetPtrPartyMember(pPartyMgr);
    if (!ppMem) return 0;

    int loopLimit = static_cast<int>(ActiveRuntimeCap());
    if (loopLimit > static_cast<int>(ExpandedMaxMembers)) {
        loopLimit = static_cast<int>(ExpandedMaxMembers);
    }

    void*    selfMap   = ReadAt<void*>(pThis, kOffObjCurMap);
    uint16_t selfLayer = ReadAt<uint16_t>(pThis, kOffObjMapLayerIndex);
    float    selfX     = ReadAt<float>(pThis, kOffObjCurPosX);
    float    selfY     = ReadAt<float>(pThis, kOffObjCurPosY);
    float    selfZ     = ReadAt<float>(pThis, kOffObjCurPosZ);

    uint8_t byCnt = 0;
    for (int i = 0; i < loopLimit && ppMem[i]; ++i) {
        // Strictly enforce caller's buffer capacity nMax so NO caller can ever overflow its stack buffer!
        if (static_cast<int>(byCnt) >= nMax) break;

        void* pMem = PlayerByZoneIndex(ppMem[i]->m_wZoneIndex);
        if (!pMem) continue;
        if (!bOne && pMem == pThis) continue;
        if (ReadAt<uint8_t>(pMem, kOffObjLive) == 0) continue;
        if (ReadAt<uint8_t>(pMem, kOffObjCorpse) != 0) continue;
        if (ReadAt<void*>(pMem, kOffObjCurMap) != selfMap) continue;
        if (ReadAt<uint16_t>(pMem, kOffObjMapLayerIndex) != selfLayer) continue;

        float memX = ReadAt<float>(pMem, kOffObjCurPosX);
        float memY = ReadAt<float>(pMem, kOffObjCurPosY);
        float memZ = ReadAt<float>(pMem, kOffObjCurPosZ);

        if (std::fabs(memX - selfX) <= 540.0f &&
            std::fabs(memZ - selfZ) <= 540.0f &&
            std::fabs(memY - selfY) <= 100.0f) {
            out_ppMember[byCnt++] = pMem;
        }
    }
    return byCnt;
}

// Caller 1: CPlayer::SF_IncHPCircleParty (0x6DB10)
static bool __fastcall Detour_SF_IncHPCircleParty(void* pThis, void* pDstObj, float fEffectValue) {
    (void)pDstObj;
    if (!pThis) return false;
    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pThis, kOffPlayerPartyMgr);
    if (!pPartyMgr || !pPartyMgr->m_pPartyBoss) return false;

    int nCnt = 0;
    void* pMember[ExpandedMaxMembers] = {};
    uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pThis, pMember, ExpandedMaxMembers, true);

    uint8_t selfInGB    = ReadAt<uint8_t>(pThis, kOffPlayerInGuildBattle);
    uint8_t selfGBColor = ReadAt<uint8_t>(pThis, kOffPlayerGuildBattleColor);

    for (uint8_t i = 0; i < byPartyNum; ++i) {
        void* pMem = pMember[i];
        if (!pMem) continue;
        if (ReadAt<uint8_t>(pMem, kOffObjCorpse) != 0) continue;
        uint8_t memInGB = ReadAt<uint8_t>(pMem, kOffPlayerInGuildBattle);
        if (memInGB != 0 && ReadAt<uint8_t>(pMem, kOffPlayerTakeGravityStone) != 0) continue;
        if (selfInGB != 0 && (memInGB == 0 || selfGBColor != ReadAt<uint8_t>(pMem, kOffPlayerGuildBattleColor))) {
            continue;
        }

        int nOldHP = CallVtblGetHP(pMem);
        int nAddHP = static_cast<int>(fEffectValue * static_cast<float>(CallVtblGetMaxHP(pMem)));
        CallVtblSetHP(pMem, nOldHP + nAddHP, false);
        if (nOldHP != CallVtblGetHP(pMem)) {
            ++nCnt;
            CallVtblSendMsgSetHPInform(pMem);
        }
    }
    return nCnt > 0;
}

// Caller 2: CPlayer::Emb_CheckActForQuestParty (0x8FDB0)
static void __fastcall Detour_Emb_CheckActForQuestParty(void* pThis, int nActCode,
                                                        char* pszReqCode, uint16_t wAddCount) {
    if (!pThis) return;
    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pThis, kOffPlayerPartyMgr);
    if (!pPartyMgr || !pPartyMgr->m_pPartyBoss) return;

    void* pMember[ExpandedMaxMembers] = {};
    uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pThis, pMember, ExpandedMaxMembers, true);

    uintptr_t base = ExeBase();
    using tCheckActForQuest = uint8_t(__fastcall*)(void*, int, char*, uint16_t, bool);
    auto fnCheckAct = reinterpret_cast<tCheckActForQuest>(base + kRvaCPlayer_Emb_CheckActForQuest);

    for (uint8_t m = 0; m < byPartyNum; ++m) {
        if (pMember[m] && pMember[m] != pThis) {
            fnCheckAct(pMember[m], nActCode, pszReqCode, wAddCount, true);
        }
    }
}

// Caller 3: CPlayer::SendMsg_DarkHoleOpenResult (0x9DEB0)
static void __fastcall Detour_SendMsg_DarkHoleOpenResult(void* pThis, uint32_t n, int bPartyOnly,
                                                         uint8_t byErrCode, uint16_t wHoleIndex,
                                                         uint32_t dwHoleSerial) {
    if (!pThis) return;
    _darkhole_open_result_zocl send{};
    send.byRetCode    = byErrCode;
    send.wHoleIndex   = wHoleIndex;
    send.dwHoleSerial = dwHoleSerial;

    constexpr uint8_t kType0 = 35u;
    constexpr uint8_t kType1 = 202u; // (uint8_t)-54

    if (bPartyOnly) {
        void* pMember[ExpandedMaxMembers] = {};
        uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pThis, pMember, ExpandedMaxMembers, true);
        for (uint8_t m = 0; m < byPartyNum; ++m) {
            if (pMember[m] && ReadAt<uint8_t>(pMember[m], kOffObjLive) != 0) {
                uint16_t idx = ReadAt<uint16_t>(pMember[m], kOffPlayerClientIdWIndex);
                SendRawPacket(idx, kType0, kType1, &send, static_cast<uint16_t>(sizeof(send)));
            }
        }
    } else {
        SendRawPacket(static_cast<uint16_t>(n), kType0, kType1, &send, static_cast<uint16_t>(sizeof(send)));
        uintptr_t base = ExeBase();
        using tCircleReport = void(__fastcall*)(void*, uint8_t*, char*, int, bool);
        auto fnCircleReport = reinterpret_cast<tCircleReport>(base + RVA::CGameObject_CircleReport_4);
        uint8_t byType[2] = { kType0, kType1 };
        fnCircleReport(pThis, byType, reinterpret_cast<char*>(&send), static_cast<int>(sizeof(send)), false);
    }
}

// Caller 4: CDarkHoleChannel::OpenDungeon (0x1E3F00)
// Verified in decompile: local `pMember[8]` and `byPartyNum` are unused; stores `this->m_pPartyMng = pOpener->m_pPartyMgr`.
// Because Detour_GetPartyMemberInCircle strictly honors `nMax = 8`, OpenDungeon is 100% crash-safe & 12-man functional natively.

// Shared EXP helpers for Callers 5, 6, 7, 8
static inline float GetClampedPartyExpDivisor(uint8_t byPartyNum) {
    uintptr_t base = ExeBase();
    const float* table = reinterpret_cast<const float*>(base + kRvaGlobalExpDivUnderPartyKill);
    return table[ClampExpDivisorIndex(byPartyNum)];
}

// Caller 6: CPlayer::CalcExpForAnimus (0x32AB0)
static void __fastcall Detour_CalcExpForAnimus(void* pThis, void* pDst, int nDam, void* kPartyExpNotify) {
    if (!pThis || !pDst) return;
    if (ReadAt<uint8_t>(pDst, kOffObjIdById) != 1 || nDam <= 0 || CallVtblIsInTown(pThis)) return;

    uintptr_t base = ExeBase();
    using tIsPassExpLimit   = uint8_t(__fastcall*)(void*, int, bool*);
    using tIsBossMonster    = uint8_t(__fastcall*)(void*);
    using tIsRidingUnit     = uint8_t(__fastcall*)(void*);
    using tAlterExp         = void(__fastcall*)(void*, double, int, int, int);
    using tEmbAlterStat     = void(__fastcall*)(void*, uint8_t, uint8_t, int, uint8_t, const char*, bool);
    using tGetEmotionState  = uint8_t(__fastcall*)(void*);
    using tSetKillFlag      = void(__fastcall*)(void*);
    using tGetPartyDistRate = float(__fastcall*)(void*, int, int, int);
    using tExpNotifyAdd     = uint8_t(__fastcall*)(void*, void*, float);
    using tAnimusAlterExp   = void(__fastcall*)(void*, int);

    auto fnIsPassExpLimit   = reinterpret_cast<tIsPassExpLimit>(base + kRvaCPlayer_IsPassExpLimitLvDiff);
    auto fnIsBossMonster    = reinterpret_cast<tIsBossMonster>(base + RVA::IsBossMonster);
    auto fnIsRidingUnit     = reinterpret_cast<tIsRidingUnit>(base + RVA::IsRidingUnit);
    auto fnAlterExp         = reinterpret_cast<tAlterExp>(base + RVA::AlterExp);
    auto fnEmbAlterStat     = reinterpret_cast<tEmbAlterStat>(base + RVA::Emb_AlterStat);
    auto fnGetEmotionState  = reinterpret_cast<tGetEmotionState>(base + kRvaCMonster_GetEmotionState);
    auto fnSetKillFlag      = reinterpret_cast<tSetKillFlag>(base + kRvaExpNotify_SetKillMonsterFlag);
    auto fnGetPartyDistRate = reinterpret_cast<tGetPartyDistRate>(base + kRvaCPlayer_GetPartyExpDistRate);
    auto fnExpNotifyAdd     = reinterpret_cast<tExpNotifyAdd>(base + kRvaExpNotify_Add);
    auto fnAnimusAlterExp   = reinterpret_cast<tAnimusAlterExp>(base + RVA::AlterExp_Animus);
    float fUnitHitExp       = *reinterpret_cast<const float*>(base + kRvaGlobalUnitHitExp);

    bool bGetAttackExp = true;
    int dstLv = CallVtblGetLevel(pDst);
    bool bPlayerGetExp = (fnIsPassExpLimit(pThis, dstLv, &bGetAttackExp) != 0);

    void* pDstRec = ReadAt<void*>(pDst, kOffObjRecordSet);
    if (!pDstRec) return;
    float fMonExt   = ReadAt<float>(pDstRec, kOffMonsterFldExt);
    float fMonMaxHP = ReadAt<float>(pDstRec, kOffMonsterFldMaxHP);

    int nLeftHP = CallVtblGetHP(pDst) - nDam;
    if (fnIsBossMonster(pDst) != 0) {
        bGetAttackExp = false;
    }

    if (bGetAttackExp && bPlayerGetExp) {
        int nCurDam = nDam;
        if (nLeftHP < 0) {
            nLeftHP = 0;
            nCurDam = CallVtblGetHP(pDst);
        }
        float fSetExt = (fMonExt * 0.69999999f) * (static_cast<float>(nCurDam) / fMonMaxHP);
        if (fnIsRidingUnit(pThis) != 0) {
            float fUnitExp = fSetExt * fUnitHitExp;
            fnAlterExp(pThis, static_cast<double>(fUnitExp), 0, 0, 0);
            int monLv = CallVtblGetLevel(pDst);
            fnEmbAlterStat(pThis, 6u, 0u, static_cast<int>((fSetExt / 180.0f) + static_cast<float>(monLv)),
                           0u, "CPlayer::CalcExp()--0", true);
        } else {
            fnAlterExp(pThis, static_cast<double>(fSetExt), 0, 0, 0);
        }
    }

    if (nLeftHP < 0) nLeftHP = 0;
    if (nLeftHP != 0) return;

    uint8_t byMonEmo = fnGetEmotionState(pDst);
    float fKillExt = (byMonEmo == 4u) ? (fMonExt * 0.5f) : (fMonExt * 0.30000001f);

    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pThis, kOffPlayerPartyMgr);
    if (pPartyMgr && pPartyMgr->m_pPartyBoss != nullptr) {
        void* pMember[ExpandedMaxMembers] = {};
        uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pThis, pMember, ExpandedMaxMembers, true);
        if (byPartyNum > 0) {
            fKillExt *= GetClampedPartyExpDivisor(byPartyNum);
        }

        int highLv0 = 0;
        int highLv1 = 0;
        float fTotalLv = 0.0f;
        for (uint8_t i = 0; i < byPartyNum; ++i) {
            int lv = CallVtblGetLevel(pMember[i]);
            fTotalLv += static_cast<float>(lv);
            if (lv <= highLv0) {
                if (lv > highLv1) highLv1 = lv;
            } else {
                highLv1 = highLv0;
                highLv0 = lv;
            }
        }

        if (fTotalLv > 1.0f) {
            if (kPartyExpNotify) fnSetKillFlag(kPartyExpNotify);
            for (uint8_t i = 0; i < byPartyNum; ++i) {
                int memLv = CallVtblGetLevel(pMember[i]);
                float fAddKillExt = (fKillExt * static_cast<float>(memLv)) / fTotalLv;
                float distRate = fnGetPartyDistRate(pThis, memLv, highLv0, highLv1);
                fAddKillExt += distRate * fAddKillExt;

                if (fAddKillExt >= 1.0f) {
                    if (fnIsRidingUnit(pMember[i]) != 0) {
                        if (bPlayerGetExp) {
                            fnAlterExp(pMember[i], static_cast<double>(fAddKillExt), 0, 0, 0);
                            if (kPartyExpNotify) fnExpNotifyAdd(kPartyExpNotify, pMember[i], fAddKillExt);
                            int monLv = CallVtblGetLevel(pDst);
                            fnEmbAlterStat(pMember[i], 6u, 0u,
                                           static_cast<int>((fAddKillExt / 180.0f) + static_cast<float>(monLv)),
                                           0u, "CPlayer::CalcExp()--2", true);
                        }
                    } else {
                        if (bPlayerGetExp) {
                            fnAlterExp(pMember[i], static_cast<double>(fAddKillExt), 0, 0, 0);
                            if (kPartyExpNotify) fnExpNotifyAdd(kPartyExpNotify, pMember[i], fAddKillExt);
                        }
                        void* pAnimus = ReadAt<void*>(pMember[i], kOffPlayerRecalledAnimus);
                        if (pAnimus) {
                            int animusLv = CallVtblGetLevel(pAnimus);
                            int monLv    = CallVtblGetLevel(pDst);
                            if (std::abs(animusLv - monLv) <= 10) {
                                int addAnimusExp = static_cast<int>((fAddKillExt / 5000.0f) + static_cast<float>(monLv));
                                fnAnimusAlterExp(pAnimus, addAnimusExp);
                            }
                        }
                    }
                }
            }
        }
    } else if (fnIsRidingUnit(pThis) != 0) {
        if (bPlayerGetExp) {
            fnAlterExp(pThis, static_cast<double>(fKillExt), 0, 0, 0);
            int monLv = CallVtblGetLevel(pDst);
            fnEmbAlterStat(pThis, 6u, 0u, static_cast<int>((fKillExt / 180.0f) + static_cast<float>(monLv)),
                           0u, "CPlayer::CalcExp()--1", true);
        }
    } else {
        if (bPlayerGetExp) {
            fnAlterExp(pThis, static_cast<double>(fKillExt), 0, 0, 0);
        }
        void* pAnimus = ReadAt<void*>(pThis, kOffPlayerRecalledAnimus);
        if (pAnimus) {
            int animusLv = CallVtblGetLevel(pAnimus);
            int monLv    = CallVtblGetLevel(pDst);
            if (std::abs(animusLv - monLv) <= 10) {
                int addAnimusExp = static_cast<int>((fKillExt / 5000.0f) + static_cast<float>(monLv));
                fnAnimusAlterExp(pAnimus, addAnimusExp);
            }
        }
    }
}

// Caller 7: CAnimus::CalcAttExp (0xDB310)
static void __fastcall Detour_CAnimus_CalcAttExp(void* pThis, void* pAT) {
    if (!pThis || !pAT) return;

    void* pMaster = ReadAt<void*>(pThis, kOffAnimusMaster);
    if (!pMaster) return;

    int nLevel = CallVtblGetLevel(pThis);
    if (nLevel - 1 >= 50 && CallVtblGetLevel(pMaster) < nLevel - 1) return;

    uintptr_t base = ExeBase();
    using tAnimusAlterExp  = void(__fastcall*)(void*, int);
    using tGetEmotionState = uint8_t(__fastcall*)(void*);
    using tIsRidingUnit    = uint8_t(__fastcall*)(void*);
    using tAlterExp        = void(__fastcall*)(void*, double, int, int, int);
    using tEmbAlterStat    = void(__fastcall*)(void*, uint8_t, uint8_t, int, uint8_t, const char*, bool);

    auto fnAnimusAlterExp  = reinterpret_cast<tAnimusAlterExp>(base + RVA::AlterExp_Animus);
    auto fnGetEmotionState = reinterpret_cast<tGetEmotionState>(base + kRvaCMonster_GetEmotionState);
    auto fnIsRidingUnit    = reinterpret_cast<tIsRidingUnit>(base + RVA::IsRidingUnit);
    auto fnAlterExp        = reinterpret_cast<tAlterExp>(base + RVA::AlterExp);
    auto fnEmbAlterStat    = reinterpret_cast<tEmbAlterStat>(base + RVA::Emb_AlterStat);

    int numDamaged = ReadAt<int>(pAT, kOffAttackDamagedObjNum);
    for (int i = 0; i < numDamaged; ++i) {
        uintptr_t entryAddr = reinterpret_cast<uintptr_t>(pAT) + kOffAttackDamList +
                              static_cast<uintptr_t>(i) * kBeDamagedCharStride;
        void* pDst = *reinterpret_cast<void**>(entryAddr);
        int damage = *reinterpret_cast<int*>(entryAddr + 8);
        if (!pDst || ReadAt<uint8_t>(pDst, kOffObjIdById) != 1 || damage <= 1 || CallVtblIsInTown(pThis)) {
            continue;
        }

        int animusLv = CallVtblGetLevel(pThis);
        int dstLv    = CallVtblGetLevel(pDst);
        if (std::abs(animusLv - dstLv) > 10) continue;

        void* pMonRec = ReadAt<void*>(pDst, kOffObjRecordSet);
        if (!pMonRec) continue;
        float fMonExt   = ReadAt<float>(pMonRec, kOffMonsterFldExt);
        float fMonMaxHP = ReadAt<float>(pMonRec, kOffMonsterFldMaxHP);

        int dstHP   = CallVtblGetHP(pDst);
        int nLeftHP = dstHP - damage;
        int nCurDam = damage;
        if (nLeftHP < 0) {
            nLeftHP = 0;
            nCurDam = CallVtblGetHP(pDst);
        }

        float fSetExt = (fMonExt * 0.69999999f) * (static_cast<float>(nCurDam) / fMonMaxHP);
        int monLv = CallVtblGetLevel(pDst);
        int nAddExp = static_cast<int>((fSetExt / 500.0f) + static_cast<float>(monLv));
        fnAnimusAlterExp(pThis, nAddExp);

        if (nLeftHP != 0) continue;

        float fKillExt = (fnGetEmotionState(pDst) == 4u) ? (fMonExt * 0.5f) : (fMonExt * 0.30000001f);

        CPartyPlayer* pMasterParty = ReadAt<CPartyPlayer*>(pMaster, kOffPlayerPartyMgr);
        if (pMasterParty && pMasterParty->m_pPartyBoss != nullptr) {
            void* pMember[ExpandedMaxMembers] = {};
            float fPowMemLv[ExpandedMaxMembers] = {};
            uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pMaster, pMember, ExpandedMaxMembers, true);
            if (byPartyNum > 0) {
                fKillExt *= GetClampedPartyExpDivisor(byPartyNum);
            }

            float fTotalLv = 0.0f;
            for (uint8_t k = 0; k < byPartyNum; ++k) {
                float lv = static_cast<float>(CallVtblGetLevel(pMember[k]));
                fPowMemLv[k] = lv * lv * lv;
                fTotalLv += fPowMemLv[k];
            }

            if (fTotalLv > 0.0f) {
                for (uint8_t k = 0; k < byPartyNum; ++k) {
                    float fAddKillExt = (fKillExt * fPowMemLv[k]) / fTotalLv;
                    if (pMember[k] == pMaster) {
                        int lvNow = CallVtblGetLevel(pDst);
                        fnAnimusAlterExp(pThis, static_cast<int>((fAddKillExt / 500.0f) + static_cast<float>(lvNow)));
                    }
                    if (fnIsRidingUnit(pMember[k]) != 0) {
                        fnAlterExp(pMember[k], static_cast<double>(fAddKillExt), 0, 0, 0);
                        int lvNow = CallVtblGetLevel(pDst);
                        fnEmbAlterStat(pMember[k], 6u, 0u,
                                       static_cast<int>((fAddKillExt / 180.0f) + static_cast<float>(lvNow)),
                                       0u, nullptr, true);
                    } else {
                        fnAlterExp(pMember[k], static_cast<double>(fAddKillExt), 0, 0, 0);
                    }
                }
            }
        } else {
            int lvNow = CallVtblGetLevel(pDst);
            fnAnimusAlterExp(pThis, static_cast<int>((fKillExt / 500.0f) + static_cast<float>(lvNow)));
        }
    }
}

// Caller 8: CAnimus::CalcAttExpForPlayer (0xDB980)
static void __fastcall Detour_CAnimus_CalcAttExpForPlayer(void* pThis, void* pAT) {
    if (!pThis || !pAT) return;

    void* pMaster = ReadAt<void*>(pThis, kOffAnimusMaster);
    bool bAnimusGetExp = true;
    int nLevel = CallVtblGetLevel(pThis);
    if (!pMaster || (nLevel - 1 >= 50 && CallVtblGetLevel(pMaster) < nLevel - 1)) {
        bAnimusGetExp = false;
    }

    uintptr_t base = ExeBase();
    using tIsPassExpLimit  = uint8_t(__fastcall*)(void*, int, bool*);
    using tAnimusAlterExp  = void(__fastcall*)(void*, int);
    using tGetEmotionState = uint8_t(__fastcall*)(void*);
    using tIsRidingUnit    = uint8_t(__fastcall*)(void*);
    using tAlterExp        = void(__fastcall*)(void*, double, int, int, int);
    using tEmbAlterStat    = void(__fastcall*)(void*, uint8_t, uint8_t, int, uint8_t, const char*, bool);

    auto fnIsPassExpLimit  = reinterpret_cast<tIsPassExpLimit>(base + kRvaCPlayer_IsPassExpLimitLvDiff);
    auto fnAnimusAlterExp  = reinterpret_cast<tAnimusAlterExp>(base + RVA::AlterExp_Animus);
    auto fnGetEmotionState = reinterpret_cast<tGetEmotionState>(base + kRvaCMonster_GetEmotionState);
    auto fnIsRidingUnit    = reinterpret_cast<tIsRidingUnit>(base + RVA::IsRidingUnit);
    auto fnAlterExp        = reinterpret_cast<tAlterExp>(base + RVA::AlterExp);
    auto fnEmbAlterStat    = reinterpret_cast<tEmbAlterStat>(base + RVA::Emb_AlterStat);

    bool bGetAttackExp = false;
    int numDamaged = ReadAt<int>(pAT, kOffAttackDamagedObjNum);
    for (int i = 0; i < numDamaged; ++i) {
        uintptr_t entryAddr = reinterpret_cast<uintptr_t>(pAT) + kOffAttackDamList +
                              static_cast<uintptr_t>(i) * kBeDamagedCharStride;
        void* pDst = *reinterpret_cast<void**>(entryAddr);
        int damage = *reinterpret_cast<int*>(entryAddr + 8);
        if (!pDst) continue;

        int dstLv = CallVtblGetLevel(pDst);
        bool bPlayerGetExp = (pMaster != nullptr) && (fnIsPassExpLimit(pMaster, dstLv, &bGetAttackExp) != 0);
        if (std::abs(CallVtblGetLevel(pThis) - dstLv) > 10) {
            bAnimusGetExp = false;
        }

        if (!(bPlayerGetExp || bAnimusGetExp)) continue;
        if (ReadAt<uint8_t>(pDst, kOffObjIdById) != 1 || damage <= 1 || CallVtblIsInTown(pThis)) continue;

        void* pMonRec = ReadAt<void*>(pDst, kOffObjRecordSet);
        if (!pMonRec) continue;
        float fMonExt   = ReadAt<float>(pMonRec, kOffMonsterFldExt);
        float fMonMaxHP = ReadAt<float>(pMonRec, kOffMonsterFldMaxHP);

        int dstHP   = CallVtblGetHP(pDst);
        int nLeftHP = dstHP - damage;
        int nCurDam = damage;
        if (nLeftHP < 0) {
            nLeftHP = 0;
            nCurDam = CallVtblGetHP(pDst);
        }

        float fSetExt = (fMonExt * 0.69999999f) * (static_cast<float>(nCurDam) / fMonMaxHP);
        if (bAnimusGetExp) {
            int monLv = CallVtblGetLevel(pDst);
            fnAnimusAlterExp(pThis, static_cast<int>((fSetExt / 500.0f) + static_cast<float>(monLv)));
        }

        if (nLeftHP != 0) continue;

        float fKillExt = (fnGetEmotionState(pDst) == 4u) ? (fMonExt * 0.5f) : (fMonExt * 0.30000001f);

        CPartyPlayer* pMasterParty = pMaster ? ReadAt<CPartyPlayer*>(pMaster, kOffPlayerPartyMgr) : nullptr;
        if (pMaster && pMasterParty && pMasterParty->m_pPartyBoss != nullptr) {
            void* pMember[ExpandedMaxMembers] = {};
            float fPowMemLv[ExpandedMaxMembers] = {};
            uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pMaster, pMember, ExpandedMaxMembers, true);
            if (byPartyNum > 0) {
                fKillExt *= GetClampedPartyExpDivisor(byPartyNum);
            }

            float fTotalLv = 0.0f;
            for (uint8_t k = 0; k < byPartyNum; ++k) {
                float lv = static_cast<float>(CallVtblGetLevel(pMember[k]));
                fPowMemLv[k] = lv * lv * lv;
                fTotalLv += fPowMemLv[k];
            }

            if (fTotalLv > 0.0f) {
                for (uint8_t k = 0; k < byPartyNum; ++k) {
                    float fAddKillExt = (fKillExt * fPowMemLv[k]) / fTotalLv;
                    if (pMember[k] == pMaster) {
                        if (bAnimusGetExp) {
                            int lvNow = CallVtblGetLevel(pDst);
                            fnAnimusAlterExp(pThis, static_cast<int>((fAddKillExt / 500.0f) + static_cast<float>(lvNow)));
                        }
                        if (bPlayerGetExp) {
                            fnAlterExp(pMaster, static_cast<double>(fAddKillExt), 0, 0, 0);
                        }
                    }
                    if (fnIsRidingUnit(pMember[k]) != 0) {
                        if (bPlayerGetExp) {
                            fnAlterExp(pMember[k], static_cast<double>(fAddKillExt), 0, 0, 0);
                            int lvNow = CallVtblGetLevel(pDst);
                            fnEmbAlterStat(pMember[k], 6u, 0u,
                                           static_cast<int>((fAddKillExt / 180.0f) + static_cast<float>(lvNow)),
                                           0u, nullptr, true);
                        }
                    } else {
                        if (bPlayerGetExp) {
                            fnAlterExp(pMember[k], static_cast<double>(fAddKillExt), 0, 0, 0);
                        }
                        if (pMember[k] != pMaster) {
                            void* pMemAnimus = ReadAt<void*>(pMember[k], kOffPlayerRecalledAnimus);
                            if (pMemAnimus) {
                                int lvNow = CallVtblGetLevel(pDst);
                                fnAnimusAlterExp(pMemAnimus, static_cast<int>((fAddKillExt / 5000.0f) + static_cast<float>(lvNow)));
                            }
                        }
                    }
                }
            }
        } else {
            if (bAnimusGetExp) {
                int lvNow = CallVtblGetLevel(pDst);
                fnAnimusAlterExp(pThis, static_cast<int>((fKillExt / 500.0f) + static_cast<float>(lvNow)));
            }
            if (bPlayerGetExp && pMaster) {
                fnAlterExp(pMaster, static_cast<double>(fKillExt), 0, 0, 0);
            }
        }
    }
}

// Caller 9: CPlayer::CalcPvP (0x33C80)
static void __fastcall Detour_CalcPvP(void* pThis, void* pDier, uint8_t byKillerObjID) {
    (void)byKillerObjID;
    if (!pThis || !pDier) return;

    uintptr_t base = ExeBase();
    using tGetCharNameW   = char*(__fastcall*)(void*);
    using tLvHistoryKill  = void(__fastcall*)(void*, int, char*, char*, char*);
    using tIsChaosMode    = bool(__fastcall*)(void*);
    using tIsPunished     = uint8_t(__fastcall*)(void*, uint8_t, bool);
    using tGetPvPPoint    = double(__fastcall*)(void*);
    using tGetRaceCode    = int(__fastcall*)(void*);
    using tGetSceneCode   = int(__fastcall*)(void*);
    using tTakePvpPoint   = uint8_t(__fastcall*)(void*, double*, void*, void*);
    using tAlterPvPPoint  = void(__fastcall*)(void*, double, int, uint32_t);
    using tIncPvPPoint    = void(__fastcall*)(void*, double, int, uint32_t);

    auto fnGetCharNameW  = reinterpret_cast<tGetCharNameW>(base + kRvaCPlayerDB_GetCharNameW);
    auto fnLvHistoryKill = reinterpret_cast<tLvHistoryKill>(base + kRvaMgrLvHistory_Kill);
    auto fnIsChaosMode   = reinterpret_cast<tIsChaosMode>(base + kRvaCPlayer_IsChaosMode);
    auto fnIsPunished    = reinterpret_cast<tIsPunished>(base + kRvaCPlayer_IsPunished);
    auto fnGetPvPPoint   = reinterpret_cast<tGetPvPPoint>(base + kRvaCPlayerDB_GetPvPPoint);
    auto fnGetRaceCode   = reinterpret_cast<tGetRaceCode>(base + RVA::CPlayerDB_GetRaceCode);
    auto fnGetSceneCode  = reinterpret_cast<tGetSceneCode>(base + kRvaHolySys_GetSceneCode);
    auto fnTakePvpPoint  = reinterpret_cast<tTakePvpPoint>(base + kRvaPvpPointLimiter_TakePvpPoint);
    auto fnAlterPvPPoint = reinterpret_cast<tAlterPvPPoint>(base + kRvaCPlayer_AlterPvPPoint);
    auto fnIncPvPPoint   = reinterpret_cast<tIncPvPPoint>(base + kRvaCPlayer_IncPvPPoint);

    void* pMgrLvHistory  = reinterpret_cast<void*>(base + kRvaGlobalMgrLvHistory);
    void* pThisParam     = PtrAt<void>(pThis, kOffPlayerParam);
    void* pDierParam     = PtrAt<void>(pDier, kOffPlayerParam);
    char* pszHistoryFile = PtrAt<char>(pThis, kOffPlayerLvHistoryFileName);
    uint16_t selfIdx     = ReadAt<uint16_t>(pThis, kOffObjIdWIndex);

    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pThis, kOffPlayerPartyMgr);
    if (pPartyMgr && pPartyMgr->m_pPartyBoss != nullptr) {
        void* pMember[ExpandedMaxMembers] = {};
        uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pThis, pMember, ExpandedMaxMembers, false);
        if (byPartyNum > 0) {
            fnLvHistoryKill(pMgrLvHistory, selfIdx, CallVtblGetObjName(pDier), fnGetCharNameW(pThisParam), pszHistoryFile);
            for (uint8_t i = 0; i < byPartyNum; ++i) {
                fnLvHistoryKill(pMgrLvHistory, selfIdx, CallVtblGetObjName(pDier), fnGetCharNameW(pThisParam), pszHistoryFile);
            }
        } else {
            fnLvHistoryKill(pMgrLvHistory, selfIdx, CallVtblGetObjName(pDier), fnGetCharNameW(pThisParam), pszHistoryFile);
        }
    } else {
        fnLvHistoryKill(pMgrLvHistory, selfIdx, CallVtblGetObjName(pDier), fnGetCharNameW(pThisParam), pszHistoryFile);
    }

    if (fnIsChaosMode(pThis) && CallVtblGetObjRace(pThis) == CallVtblGetObjRace(pDier)) return;
    if (fnIsPunished(pDier, 1u, false) != 0 && CallVtblGetObjRace(pThis) == CallVtblGetObjRace(pDier)) return;

    double dAlter = 1.0;
    bool dierInGB = (ReadAt<uint8_t>(pDier, kOffPlayerInGuildBattle) != 0);

    if (fnGetPvPPoint(pDierParam) > 0.0 &&
        ReadAt<uint8_t>(pThis, kOffPlayerUserDgr) == ReadAt<uint8_t>(pDier, kOffPlayerUserDgr)) {
        double dDstPoint = fnGetPvPPoint(pDierParam) + 10000.0;
        double dMyPoint  = fnGetPvPPoint(pThisParam) + 10000.0;
        dAlter = (dDstPoint / dMyPoint) * 500.0 + 0.5;
        if (dAlter < 1.0) dAlter = 1.0;
        if (dAlter > 100000000.0) dAlter = 100000000.0;
        double dierPvp = fnGetPvPPoint(pDierParam);
        if (dAlter > dierPvp) dAlter = dierPvp;

        uint8_t* pStoneArr = *reinterpret_cast<uint8_t**>(base + kRvaGlobalStonePtr);
        if (pStoneArr) {
            int raceCode = fnGetRaceCode(pThisParam);
            if (raceCode >= 0 && raceCode < 3) {
                void* pStone = pStoneArr + static_cast<size_t>(raceCode) * kCHolyStoneStride;
                void* pHolySys = reinterpret_cast<void*>(base + RVA::g_HolySys);
                if (ReadAt<void*>(pStone, kOffObjCurMap) == ReadAt<void*>(pThis, kOffObjCurMap) &&
                    fnGetSceneCode(pHolySys) == 1) {
                    dAlter *= 3.0;
                }
            }
        }

        if (!dierInGB) {
            void* pLimiter = PtrAt<void>(pDier, kOffPlayerPvpPointLimiter);
            if (!fnTakePvpPoint(pLimiter, &dAlter, pDier, pThis)) {
                return;
            }
            fnAlterPvPPoint(pDier, -dAlter, 2, ReadAt<uint32_t>(pThis, kOffObjSerial));
        }
    }

    if (dierInGB) return;

    dAlter = dAlter * 50.0 / 100.0;
    if (dAlter < 1.0) dAlter = 1.0;

    uint32_t dierSerial = ReadAt<uint32_t>(pDier, kOffObjSerial);
    void* out_ppMember[ExpandedMaxMembers] = {};
    uint8_t partyMemberInCircle = 0;

    if (pPartyMgr && pPartyMgr->m_pPartyBoss != nullptr &&
        dAlter != 1.0 &&
        (partyMemberInCircle = Detour_GetPartyMemberInCircle(pThis, out_ppMember, ExpandedMaxMembers, false)) > 0 &&
        static_cast<double>(partyMemberInCircle) <= dAlter) {
        fnIncPvPPoint(pThis, dAlter * 0.699999988079071, 0, dierSerial);
        int nTotalLv = 0;
        for (uint8_t k = 0; k < partyMemberInCircle; ++k) {
            nTotalLv += CallVtblGetLevel(out_ppMember[k]);
        }
        if (nTotalLv > 0) {
            for (uint8_t k = 0; k < partyMemberInCircle; ++k) {
                float fRate = static_cast<float>(CallVtblGetLevel(out_ppMember[k])) / static_cast<float>(nTotalLv);
                double dPartyAlter = dAlter * 0.300000011920929 * static_cast<double>(fRate);
                if (dPartyAlter >= 1.0) {
                    fnIncPvPPoint(out_ppMember[k], dPartyAlter, 1, dierSerial);
                }
            }
        }
    } else {
        fnIncPvPPoint(pThis, dAlter, 0, dierSerial);
    }
}

// Caller 10: CPlayer::SetDamage (0x36780)
// Post-hook wrapper: lets native SetDamage execute 100% faithfully for combat + members 0..7
// (protected by nMax=8 in _GetPartyMemberInCircle), then distributes identical party defense PT
// to any in-circle members 8..11 whenever native SetDamage triggered the defense PT path.
static int __fastcall Detour_SetDamage(void* pThis, int nDamage, void* pDst, int nDstLv,
                                       bool bCrt, int nAttackType, uint32_t dwAttackSerial,
                                       bool bJadeReturn) {
    if (!pThis) return 0;

    uint8_t prevDefMatCount  = ReadAt<uint8_t>(pThis, kOffPlayerDefMatCount);
    int32_t prevBeatenPart   = ReadAt<int32_t>(pThis, kOffPlayerLastBeatenPart);
    CPartyPlayer* pPartyMgr  = ReadAt<CPartyPlayer*>(pThis, kOffPlayerPartyMgr);
    bool eligibleForSpill    = (nDamage > 0 && pDst != nullptr && prevBeatenPart != 5 &&
                                prevDefMatCount < 2 && pPartyMgr != nullptr && pPartyMgr->m_pPartyBoss != nullptr);

    int retHP = Orig_SetDamage(pThis, nDamage, pDst, nDstLv, bCrt, nAttackType, dwAttackSerial, bJadeReturn);

    if (!eligibleForSpill) return retHP;

    uint8_t curDefMatCount = ReadAt<uint8_t>(pThis, kOffPlayerDefMatCount);
    if (curDefMatCount <= prevDefMatCount) return retHP;

    void* pMember[ExpandedMaxMembers] = {};
    uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pThis, pMember, ExpandedMaxMembers, true);
    if (byPartyNum <= NativeMaxMembers) return retHP;

    uintptr_t base = ExeBase();
    using tGetMasteryCum    = int(__fastcall*)(void*, int);
    using tIsRangePerMast   = bool(__fastcall*)(uint8_t, uint8_t);
    using tCheckMastCumLim  = uint32_t(__fastcall*)(void*, uint8_t, uint8_t);
    using tGetCumPerMast    = int(__fastcall*)(void*, uint8_t, uint8_t);
    using tGetStatIndex     = int(__fastcall*)(uint8_t, uint8_t);
    using tAlterCumPerMast  = bool(__fastcall*)(void*, uint8_t, uint8_t, uint32_t, uint32_t*);
    using tSendMsgStatInf   = void(__fastcall*)(void*, uint8_t, uint32_t, uint8_t);
    using tReCalcMaxHFSP    = void(__fastcall*)(void*, bool, bool);
    using tUpdateStat       = uint8_t(__fastcall*)(void*, uint8_t, uint32_t, bool);
    using tGetCharNameA     = const char*(__fastcall*)(void*);
    using tLogWrite         = void(__cdecl*)(void*, const char*, ...);

    auto fnGetMasteryCum   = reinterpret_cast<tGetMasteryCum>(base + kRvaCPlayer_GetMasteryCumAfterAtt);
    auto fnIsRangePerMast  = reinterpret_cast<tIsRangePerMast>(base + kRvaStatDb_IsRangePerMastery);
    auto fnCheckMastCumLim = reinterpret_cast<tCheckMastCumLim>(base + kRvaCPlayer_CheckMasteryCumLim);
    auto fnGetCumPerMast   = reinterpret_cast<tGetCumPerMast>(base + kRvaMastery_GetCumPerMast);
    auto fnGetStatIndex    = reinterpret_cast<tGetStatIndex>(base + kRvaStatDb_GetStatIndex);
    auto fnAlterCumPerMast = reinterpret_cast<tAlterCumPerMast>(base + kRvaMastery_AlterCumPerMast);
    auto fnSendMsgStatInf  = reinterpret_cast<tSendMsgStatInf>(base + kRvaCPlayer_SendMsg_StatInform);
    auto fnReCalcMaxHFSP   = reinterpret_cast<tReCalcMaxHFSP>(base + kRvaCPlayer_ReCalcMaxHFSP);
    auto fnUpdateStat      = reinterpret_cast<tUpdateStat>(base + kRvaCUserDB_Update_Stat);
    auto fnGetCharNameA    = reinterpret_cast<tGetCharNameA>(base + kRvaCPlayerDB_GetCharNameA);
    auto fnLogWrite        = reinterpret_cast<tLogWrite>(base + RVA::CLogFile_Write);

    int nAddCum = fnGetMasteryCum(pThis, nDstLv);
    int addDfnByClass = ReadAt<int32_t>(pThis, kOffPlayerAddDfnMstByClass);
    int selfLv = CallVtblGetLevel(pThis);

    for (uint8_t i = NativeMaxMembers; i < byPartyNum; ++i) {
        void* pMem = pMember[i];
        if (!pMem || pMem == pThis || ReadAt<uint8_t>(pMem, kOffObjCorpse) != 0) continue;

        if (!fnIsRangePerMast(1u, 0u)) {
            const char* nameA = fnGetCharNameA(PtrAt<void>(pThis, kOffPlayerParam));
            fnLogWrite(reinterpret_cast<void*>(base + kRvaGlobalLogSystemError),
                       "%s: PartyPlayer Div Defence Error", nameA);
            continue;
        }

        float fMyRealAlter = static_cast<float>(((selfLv / 10) + 1) * (addDfnByClass * nAddCum));
        float fDivPartyPlayerAlter = fMyRealAlter * 0.1f;

        int limCum = static_cast<int>(fnCheckMastCumLim(pMem, 1u, 0u));
        int curCum = fnGetCumPerMast(PtrAt<void>(pMem, kOffPlayerPmMst), 1u, 0u);
        int nDivAddAble = limCum - curCum;
        if (nDivAddAble < 0) nDivAddAble = 0;

        if (fDivPartyPlayerAlter > static_cast<float>(nDivAddAble)) {
            fDivPartyPlayerAlter = static_cast<float>(nDivAddAble);
        }
        if (fDivPartyPlayerAlter <= 0.0f) continue;

        fDivPartyPlayerAlter += 0.5f;
        if (fDivPartyPlayerAlter < 1.0f) continue;

        int nStatIndex = fnGetStatIndex(1u, 0u);
        uint32_t baseCumVal = *reinterpret_cast<const uint32_t*>(
            reinterpret_cast<uintptr_t>(pMem) + kOffPlayerBaseCumDamWpCnt + static_cast<uintptr_t>(nStatIndex) * 4u);
        if (baseCumVal > 0xEE6B2800u) continue;

        uint32_t dwDivAfterCum = 0;
        uint32_t alterInt = static_cast<uint32_t>(static_cast<int>(fDivPartyPlayerAlter));
        bool bMastUP = fnAlterCumPerMast(PtrAt<void>(pMem, kOffPlayerPmMst), 1u, 0u, alterInt, &dwDivAfterCum);

        if (ReadAt<uint8_t>(pMem, kOffPlayerUpdateEquipMast) != 0) {
            WriteAt<uint8_t>(pMem, kOffPlayerUpCheckEquipEffect, 1u);
        }
        fnSendMsgStatInf(pMem, static_cast<uint8_t>(nStatIndex), dwDivAfterCum, 0u);
        if (ReadAt<uint8_t>(pMem, kOffPlayerMastUpUpdate) != 0) {
            fnReCalcMaxHFSP(pMem, true, false);
        }
        void* pUserDB = ReadAt<void*>(pMem, kOffPlayerUserDB);
        if (pUserDB) {
            fnUpdateStat(pUserDB, static_cast<uint8_t>(nStatIndex), dwDivAfterCum, bMastUP);
        }
        uint32_t* pAlterMast = reinterpret_cast<uint32_t*>(
            reinterpret_cast<uintptr_t>(pMem) + kOffPlayerAlterMastery + static_cast<uintptr_t>(nStatIndex) * 4u);
        *pAlterMast += alterInt;
    }

    return retHP;
}

// ============================================================================
// Hook Registration Helper
// ============================================================================
static bool InstallHookAt(uintptr_t base, uintptr_t rva, void* detour, void** origOut, const char* name) {
    void* target = reinterpret_cast<void*>(base + rva);
    MH_STATUS st = MH_CreateHook(target, detour, origOut);
    if (st != MH_OK) {
        LogOp("[PartySizeExpansion] MH_CreateHook FAILED for %s (0x%llX): status=%d",
              name, static_cast<unsigned long long>(rva), static_cast<int>(st));
        return false;
    }
    st = MH_EnableHook(target);
    if (st != MH_OK) {
        MH_RemoveHook(target);
        LogOp("[PartySizeExpansion] MH_EnableHook FAILED for %s (0x%llX): status=%d",
              name, static_cast<unsigned long long>(rva), static_cast<int>(st));
        return false;
    }
    s_InstalledHookTargets.push_back(target);
    return true;
}

static bool EqualsCaseInsensitivePrefix(const char* str, const char* prefix, size_t prefixLen) {
    for (size_t i = 0; i < prefixLen; ++i) {
        if (!str[i]) return false;
        if (std::tolower(static_cast<unsigned char>(str[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

} // anonymous namespace

// ============================================================================
// Public API Implementation
// ============================================================================
void ReloadConfig() {
    ConfigSnapshot next;
    next.enabled          = true;
    next.maxPartySize     = ExpandedMaxMembers;
    next.requireClientCap = true;
    next.logOperations    = false;

    lua_State* L = Synaptix::LuaManager::GetState();
    if (L) {
        std::lock_guard<std::recursive_mutex> luaLock(g_LuaMutex);

        // Optional master toggle via _G.ModConfig.PartySizeExpansion.mode
        lua_getglobal(L, "ModConfig");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, ModName);
            if (lua_istable(L, -1)) {
                lua_getfield(L, -1, "mode");
                if (lua_isstring(L, -1)) {
                    const char* modeStr = lua_tostring(L, -1);
                    if (modeStr && _stricmp(modeStr, "disable") == 0) {
                        next.enabled = false;
                    }
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);

        // Per-mod config table PartySizeExpansionConfig
        lua_getglobal(L, "PartySizeExpansionConfig");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Enabled");
            if (lua_isboolean(L, -1)) {
                next.enabled = next.enabled && (lua_toboolean(L, -1) != 0);
            }
            lua_pop(L, 1);

            lua_getfield(L, -1, "MaxPartySize");
            if (lua_isnumber(L, -1)) {
                int raw = static_cast<int>(lua_tonumber(L, -1));
                if (raw < 0) raw = NativeMaxMembers;
                if (raw > 255) raw = ExpandedMaxMembers;
                next.maxPartySize = ClampPartyCapacity(static_cast<uint8_t>(raw));
            }
            lua_pop(L, 1);

            lua_getfield(L, -1, "RequireClientCap");
            if (lua_isboolean(L, -1)) {
                next.requireClientCap = (lua_toboolean(L, -1) != 0);
            }
            lua_pop(L, 1);

            lua_getfield(L, -1, "LogOperations");
            if (lua_isboolean(L, -1)) {
                next.logOperations = (lua_toboolean(L, -1) != 0);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }

    {
        std::lock_guard<std::mutex> lk(s_ConfigMutex);
        s_Config = next;
    }
    s_EnabledAtomic.store(next.enabled, std::memory_order_release);
    s_MaxPartySizeAtomic.store(next.maxPartySize, std::memory_order_release);
    s_RequireClientCapAtomic.store(next.requireClientCap, std::memory_order_release);

    if (s_Installed.load(std::memory_order_acquire)) {
        ApplyOrUpdateBytePatches(ActiveRuntimeCap());
    }

    LogOp("[PartySizeExpansion] Config loaded: Enabled=%d MaxPartySize=%u RequireClientCap=%d LogOperations=%d",
          next.enabled ? 1 : 0, static_cast<unsigned>(next.maxPartySize),
          next.requireClientCap ? 1 : 0, next.logOperations ? 1 : 0);
}

void Install() {
    if (s_Installed.load(std::memory_order_acquire)) return;

    uintptr_t base = ExeBase();
    if (!base) return;

    for (size_t i = 0; i < kMaxPlayerSlots; ++i) {
        s_MemberSlots[i].Clear();
        s_ClientCap[i] = {};
    }
    s_ExpSpill.Reset(nullptr);

    ReloadConfig();

    s_InstalledHookTargets.clear();
    s_InstalledHookTargets.reserve(40);

    // 1. Core CPartyPlayer methods (14 detours)
    InstallHookAt(base, kRvaCPartyPlayer_EnterWorld,        reinterpret_cast<void*>(&Detour_CParty_EnterWorld),         reinterpret_cast<void**>(&Orig_CParty_EnterWorld),         "CPartyPlayer::EnterWorld");
    InstallHookAt(base, kRvaCPartyPlayer_ExitWorld,         reinterpret_cast<void*>(&Detour_CParty_ExitWorld),          reinterpret_cast<void**>(&Orig_CParty_ExitWorld),          "CPartyPlayer::ExitWorld");
    InstallHookAt(base, kRvaCPartyPlayer_PartyListInit,     reinterpret_cast<void*>(&Detour_CParty_PartyListInit),      reinterpret_cast<void**>(&Orig_CParty_PartyListInit),      "CPartyPlayer::PartyListInit");
    InstallHookAt(base, kRvaCPartyPlayer_GetPopPartyMember, reinterpret_cast<void*>(&Detour_CParty_GetPopPartyMember),  reinterpret_cast<void**>(&Orig_CParty_GetPopPartyMember),  "CPartyPlayer::GetPopPartyMember");
    InstallHookAt(base, kRvaCPartyPlayer_GetPtrPartyMember, reinterpret_cast<void*>(&Detour_CParty_GetPtrPartyMember),  reinterpret_cast<void**>(&Orig_CParty_GetPtrPartyMember),  "CPartyPlayer::GetPtrPartyMember");
    InstallHookAt(base, kRvaCPartyPlayer_GetPtrFromSerial,  reinterpret_cast<void*>(&Detour_CParty_GetPtrFromSerial),   reinterpret_cast<void**>(&Orig_CParty_GetPtrFromSerial),   "CPartyPlayer::GetPtrFromSerial");
    InstallHookAt(base, kRvaCPartyPlayer_IsPartyMember,     reinterpret_cast<void*>(&Detour_CParty_IsPartyMember),      reinterpret_cast<void**>(&Orig_CParty_IsPartyMember),      "CPartyPlayer::IsPartyMember");
    InstallHookAt(base, kRvaCPartyPlayer_FoundParty,        reinterpret_cast<void*>(&Detour_CParty_FoundParty),         reinterpret_cast<void**>(&Orig_CParty_FoundParty),         "CPartyPlayer::FoundParty");
    InstallHookAt(base, kRvaCPartyPlayer_DisjointParty,     reinterpret_cast<void*>(&Detour_CParty_DisjointParty),      reinterpret_cast<void**>(&Orig_CParty_DisjointParty),      "CPartyPlayer::DisjointParty");
    InstallHookAt(base, kRvaCPartyPlayer_InsertPartyMember, reinterpret_cast<void*>(&Detour_CParty_InsertPartyMember),  reinterpret_cast<void**>(&Orig_CParty_InsertPartyMember),  "CPartyPlayer::InsertPartyMember");
    InstallHookAt(base, kRvaCPartyPlayer_RemovePartyMember, reinterpret_cast<void*>(&Detour_CParty_RemovePartyMember),  reinterpret_cast<void**>(&Orig_CParty_RemovePartyMember),  "CPartyPlayer::RemovePartyMember");
    InstallHookAt(base, kRvaCPartyPlayer_InheritBoss,       reinterpret_cast<void*>(&Detour_CParty_InheritBoss),        reinterpret_cast<void**>(&Orig_CParty_InheritBoss),        "CPartyPlayer::InheritBoss");
    InstallHookAt(base, kRvaCPartyPlayer_SetNextLootAuthor, reinterpret_cast<void*>(&Detour_CParty_SetNextLootAuthor),  reinterpret_cast<void**>(&Orig_CParty_SetNextLootAuthor),  "CPartyPlayer::SetNextLootAuthor");
    InstallHookAt(base, kRvaCPartyPlayer_IsJoinPartyLevel,  reinterpret_cast<void*>(&Detour_CParty_IsJoinPartyLevel),   reinterpret_cast<void**>(&Orig_CParty_IsJoinPartyLevel),   "CPartyPlayer::IsJoinPartyLevel");

    // 2. wa_* actions & [16,7] / [16,30] senders (10 detours)
    InstallHookAt(base, kRvaWa_ExitWorld,                   reinterpret_cast<void*>(&Detour_Wa_ExitWorld),              reinterpret_cast<void**>(&Orig_Wa_ExitWorld),              "wa_ExitWorld");
    InstallHookAt(base, kRvaWa_PartyJoin,                   reinterpret_cast<void*>(&Detour_Wa_PartyJoin),              reinterpret_cast<void**>(&Orig_Wa_PartyJoin),              "wa_PartyJoin");
    InstallHookAt(base, kRvaWa_PartySelfLeave,              reinterpret_cast<void*>(&Detour_Wa_PartySelfLeave),         reinterpret_cast<void**>(&Orig_Wa_PartySelfLeave),         "wa_PartySelfLeave");
    InstallHookAt(base, kRvaWa_PartyForceLeave,             reinterpret_cast<void*>(&Detour_Wa_PartyForceLeave),        reinterpret_cast<void**>(&Orig_Wa_PartyForceLeave),        "wa_PartyForceLeave");
    InstallHookAt(base, kRvaWa_PartyDisjoint,               reinterpret_cast<void*>(&Detour_Wa_PartyDisjoint),          reinterpret_cast<void**>(&Orig_Wa_PartyDisjoint),          "wa_PartyDisjoint");
    InstallHookAt(base, kRvaWa_PartySuccession,             reinterpret_cast<void*>(&Detour_Wa_PartySuccession),        reinterpret_cast<void**>(&Orig_Wa_PartySuccession),        "wa_PartySuccession");
    InstallHookAt(base, kRvaWa_PartyLock,                   reinterpret_cast<void*>(&Detour_Wa_PartyLock),              reinterpret_cast<void**>(&Orig_Wa_PartyLock),              "wa_PartyLock");
    InstallHookAt(base, kRvaWa_PartyLootShareSystem,        reinterpret_cast<void*>(&Detour_Wa_PartyLootShareSystem),   reinterpret_cast<void**>(&Orig_Wa_PartyLootShareSystem),   "wa_PartyLootShareSystem");
    InstallHookAt(base, kRvaSendMsg_PartyJoinJoinerResult,  reinterpret_cast<void*>(&Detour_SendMsg_PartyJoinJoinerResult), reinterpret_cast<void**>(&Orig_SendMsg_JoinJoinerResult), "SendMsg_PartyJoinJoinerResult");
    InstallHookAt(base, kRvaSendMsg_PartyLootItemInform,    reinterpret_cast<void*>(&Detour_SendMsg_PartyLootItemInform),   reinterpret_cast<void**>(&Orig_SendMsg_PartyLootItemInf), "SendMsg_PartyLootItemInform");

    // 3. CPartyModeKillMonsterExpNotify spill detours (2 detours)
    InstallHookAt(base, kRvaExpNotify_Add,                  reinterpret_cast<void*>(&Detour_ExpNotify_Add),             reinterpret_cast<void**>(&Orig_ExpNotify_Add),             "CPartyModeKillMonsterExpNotify::Add");
    InstallHookAt(base, kRvaExpNotify_Notify,               reinterpret_cast<void*>(&Detour_ExpNotify_Notify),          reinterpret_cast<void**>(&Orig_ExpNotify_Notify),          "CPartyModeKillMonsterExpNotify::Notify");

    // 4. _GetPartyMemberInCircle (nMax-safe) + 8 caller detours (CalcExp via CalcExp12; OpenDungeon safe natively)
    InstallHookAt(base, kRvaGetPartyMemberInCircle,         reinterpret_cast<void*>(&Detour_GetPartyMemberInCircle),    reinterpret_cast<void**>(&Orig_GetPartyMemberInCircle),    "CPlayer::_GetPartyMemberInCircle");
    InstallHookAt(base, kRvaSF_IncHPCircleParty,            reinterpret_cast<void*>(&Detour_SF_IncHPCircleParty),       reinterpret_cast<void**>(&Orig_SF_IncHPCircleParty),       "CPlayer::SF_IncHPCircleParty");
    InstallHookAt(base, kRvaEmb_CheckActForQuestParty,      reinterpret_cast<void*>(&Detour_Emb_CheckActForQuestParty), reinterpret_cast<void**>(&Orig_Emb_CheckActForQuestParty), "CPlayer::Emb_CheckActForQuestParty");
    InstallHookAt(base, kRvaSendMsg_DarkHoleOpenResult,     reinterpret_cast<void*>(&Detour_SendMsg_DarkHoleOpenResult), reinterpret_cast<void**>(&Orig_SendMsg_DarkHoleOpenRes),  "CPlayer::SendMsg_DarkHoleOpenResult");
    InstallHookAt(base, kRvaCalcExpForAnimus,               reinterpret_cast<void*>(&Detour_CalcExpForAnimus),          reinterpret_cast<void**>(&Orig_CalcExpForAnimus),          "CPlayer::CalcExpForAnimus");
    InstallHookAt(base, kRvaCAnimus_CalcAttExp,             reinterpret_cast<void*>(&Detour_CAnimus_CalcAttExp),        reinterpret_cast<void**>(&Orig_CAnimus_CalcAttExp),        "CAnimus::CalcAttExp");
    InstallHookAt(base, kRvaCAnimus_CalcAttExpForPlayer,    reinterpret_cast<void*>(&Detour_CAnimus_CalcAttExpForPlayer), reinterpret_cast<void**>(&Orig_CAnimus_CalcAttExpPlayer),"CAnimus::CalcAttExpForPlayer");
    InstallHookAt(base, kRvaCalcPvP,                        reinterpret_cast<void*>(&Detour_CalcPvP),                   reinterpret_cast<void**>(&Orig_CalcPvP),                   "CPlayer::CalcPvP");
    InstallHookAt(base, kRvaSetDamage,                      reinterpret_cast<void*>(&Detour_SetDamage),                 reinterpret_cast<void**>(&Orig_SetDamage),                 "CPlayer::SetDamage");

    // 5. 10 byte-guarded immediate cmp patches
    size_t appliedPatches = ApplyOrUpdateBytePatches(ActiveRuntimeCap());

    s_Installed.store(true, std::memory_order_release);

    if (SynaptixCore::IsDebugMode()) {
        printf("%-20s PartySizeExpansion active (hooks=%zu, patches=%zu/10, max=%u, requireCap=%d).\n",
               "[Synaptix::Party]", s_InstalledHookTargets.size(), appliedPatches,
               static_cast<unsigned>(GetMaxPartySize()), GetRequireClientCap() ? 1 : 0);
    }
}

void Shutdown() {
    if (!s_Installed.load(std::memory_order_acquire)) return;

    RestoreBytePatches();

    for (void* target : s_InstalledHookTargets) {
        MH_DisableHook(target);
        MH_RemoveHook(target);
    }
    s_InstalledHookTargets.clear();

    s_ExpSpill.Reset(nullptr);
    for (size_t i = 0; i < kMaxPlayerSlots; ++i) {
        s_ClientCap[i] = {};
    }

    s_Installed.store(false, std::memory_order_release);
}

bool IsInstalled() {
    return s_Installed.load(std::memory_order_acquire);
}

bool IsEnabled() {
    return s_EnabledAtomic.load(std::memory_order_acquire);
}

uint8_t GetMaxPartySize() {
    return ActiveRuntimeCap();
}

bool GetRequireClientCap() {
    return s_RequireClientCapAtomic.load(std::memory_order_acquire);
}

ControlConfigReply BuildControlConfigReply() {
    ControlConfigReply reply{};
    bool enabled = IsEnabled();
    reply.enabled          = enabled ? 1u : 0u;
    reply.maxPartyMembers  = GetMaxPartySize();
    reply.requireClientCap = GetRequireClientCap() ? 1u : 0u;
    reply.flags            = enabled ? FlagModEnabled : FlagNone;
    return reply;
}

bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType,
                    const uint8_t* body, uint32_t bodyLen) {
    if (byType != PacketType0 || bySubType != PacketType1) {
        return false;
    }

    uint16_t zoneIdx = 0;
    if (!ResolveZoneIndexFromPlayer(pPlayer, zoneIdx)) {
        return true; // Swallow [85, 20] even on invalid player pointer
    }

    ClientCapHello hello{};
    if (ParseClientCapHello(body, bodyLen, hello)) {
        uint8_t clampedSup = ClampPartyCapacity(hello.maxSupportedMembers);
        s_ClientCap[zoneIdx].capable      = true;
        s_ClientCap[zoneIdx].maxSupported = clampedSup;

        SendConfigSyncToClient(zoneIdx);
        LogOp("[PartySizeExpansion] ClientCapHello idx=%u proto=%u maxSupported=%u",
              static_cast<unsigned>(zoneIdx),
              static_cast<unsigned>(hello.protocolVersion),
              static_cast<unsigned>(clampedSup));
    }

    return true;
}

void OnPlayerEnterWorld(uint16_t zoneIndex) {
    // Intentionally preserve s_ClientCap[zoneIndex]: C2S_ClientCapHello may arrive before
    // CPlayer::Load completes on the same connection. Capability state is cleared cleanly on
    // disconnect / lobby return by OnPlayerNetClose and Detour_CParty_ExitWorld.
    (void)zoneIndex;
}

void OnPlayerNetClose(void* pPlayer) {
    uint16_t zoneIdx = 0;
    if (ResolveZoneIndexFromPlayer(pPlayer, zoneIdx)) {
        s_ClientCap[zoneIdx] = {};
    }
}

bool HandleGmCommand(void* pPlayer, const char* cmdLine) {
    if (!pPlayer || !cmdLine) return false;

    const char* p = cmdLine;
    while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;

    constexpr size_t kPrefixLen = 6; // "%party"
    if (!EqualsCaseInsensitivePrefix(p, "%party", kPrefixLen)) return false;
    if (p[kPrefixLen] != '\0' && !std::isspace(static_cast<unsigned char>(p[kPrefixLen]))) {
        return false;
    }

    // GM authority gate: m_bOper (+0x751) && m_byUserDgr (+0x754) >= 2
    uint8_t bOper = ReadAt<uint8_t>(pPlayer, Offset::GMFlag);
    uint8_t grade = ReadAt<uint8_t>(pPlayer, Offset::UserGrade);
    if (bOper == 0 || grade < 2u) {
        SendGmChatReply(pPlayer, "%%party >> ERROR (authority)");
        return true;
    }

    const char* arg = p + kPrefixLen;
    while (*arg && std::isspace(static_cast<unsigned char>(*arg))) ++arg;

    // %party or %party status
    if (*arg == '\0' || (EqualsCaseInsensitivePrefix(arg, "status", 6) &&
                         (arg[6] == '\0' || std::isspace(static_cast<unsigned char>(arg[6]))))) {
        size_t appliedPatches = 0;
        for (const auto& patch : s_BytePatches) {
            if (patch.applied) ++appliedPatches;
        }
        size_t capClients = 0;
        for (size_t i = 0; i < kMaxPlayerSlots; ++i) {
            if (s_ClientCap[i].capable) ++capClients;
        }
        SendGmChatReply(pPlayer,
                        "%%party >> installed=%d enabled=%d max=%u requirecap=%d patches=%zu/10 capableClients=%zu",
                        IsInstalled() ? 1 : 0, IsEnabled() ? 1 : 0,
                        static_cast<unsigned>(GetMaxPartySize()),
                        GetRequireClientCap() ? 1 : 0,
                        appliedPatches, capClients);
        return true;
    }

    // %party max <8..12>
    if (EqualsCaseInsensitivePrefix(arg, "max", 3) &&
        std::isspace(static_cast<unsigned char>(arg[3]))) {
        const char* valStr = arg + 3;
        while (*valStr && std::isspace(static_cast<unsigned char>(*valStr))) ++valStr;
        char* endPtr = nullptr;
        long parsed = std::strtol(valStr, &endPtr, 10);
        if (endPtr == valStr || parsed < NativeMaxMembers || parsed > ExpandedMaxMembers) {
            SendGmChatReply(pPlayer, "%%party >> USAGE: %%party max <8..12>");
            return true;
        }
        uint8_t newMax = static_cast<uint8_t>(parsed);
        {
            std::lock_guard<std::mutex> lk(s_ConfigMutex);
            s_Config.maxPartySize = newMax;
        }
        s_MaxPartySizeAtomic.store(newMax, std::memory_order_release);
        if (IsInstalled()) {
            ApplyOrUpdateBytePatches(ActiveRuntimeCap());
        }
        BroadcastConfigSyncToCapableClients();
        LogOp("[PartySizeExpansion] GM updated MaxPartySize=%u", static_cast<unsigned>(newMax));
        SendGmChatReply(pPlayer, "%%party >> OK (MaxPartySize=%u)", static_cast<unsigned>(newMax));
        return true;
    }

    // %party requirecap <0|1>
    if (EqualsCaseInsensitivePrefix(arg, "requirecap", 10) &&
        std::isspace(static_cast<unsigned char>(arg[10]))) {
        const char* valStr = arg + 10;
        while (*valStr && std::isspace(static_cast<unsigned char>(*valStr))) ++valStr;
        char* endPtr = nullptr;
        long parsed = std::strtol(valStr, &endPtr, 10);
        if (endPtr == valStr || (parsed != 0 && parsed != 1)) {
            SendGmChatReply(pPlayer, "%%party >> USAGE: %%party requirecap <0|1>");
            return true;
        }
        bool newReq = (parsed != 0);
        {
            std::lock_guard<std::mutex> lk(s_ConfigMutex);
            s_Config.requireClientCap = newReq;
        }
        s_RequireClientCapAtomic.store(newReq, std::memory_order_release);
        BroadcastConfigSyncToCapableClients();
        LogOp("[PartySizeExpansion] GM updated RequireClientCap=%d", newReq ? 1 : 0);
        SendGmChatReply(pPlayer, "%%party >> OK (RequireClientCap=%d)", newReq ? 1 : 0);
        return true;
    }

    // %party reload
    if (EqualsCaseInsensitivePrefix(arg, "reload", 6) &&
        (arg[6] == '\0' || std::isspace(static_cast<unsigned char>(arg[6])))) {
        ReloadConfig();
        BroadcastConfigSyncToCapableClients();
        SendGmChatReply(pPlayer, "%%party >> OK (Reloaded: enabled=%d max=%u requirecap=%d)",
                        IsEnabled() ? 1 : 0, static_cast<unsigned>(GetMaxPartySize()),
                        GetRequireClientCap() ? 1 : 0);
        return true;
    }

    SendGmChatReply(pPlayer, "%%party >> USAGE: %%party status | max <8..12> | requirecap <0|1> | reload");
    return true;
}

// Caller 5: Exported 12-member CPlayer::CalcExp (0x322D0) for Hooks.cpp delegation
void CalcExp12(void* pPlayer, void* pMonster, int nDam, void* kPartyExpNotify,
               void(__fastcall* origCalcExp)(void*, void*, int, void*)) {
    if (!pPlayer || !pMonster) return;

    if (!IsInstalled() || !IsEnabled()) {
        if (origCalcExp) origCalcExp(pPlayer, pMonster, nDam, kPartyExpNotify);
        return;
    }

    if (ReadAt<uint8_t>(pMonster, kOffObjIdById) != 1 || nDam <= 0 || CallVtblIsInTown(pPlayer)) {
        return;
    }

    // Cora players route through CPlayer::CalcExpForAnimus (0x32AB0, detoured above)
    if (CallVtblGetObjRace(pPlayer) == 1) {
        Detour_CalcExpForAnimus(pPlayer, pMonster, nDam, kPartyExpNotify);
        return;
    }

    uintptr_t base = ExeBase();
    using tIsPassExpLimit   = uint8_t(__fastcall*)(void*, int, bool*);
    using tIsBossMonster    = uint8_t(__fastcall*)(void*);
    using tIsRidingUnit     = uint8_t(__fastcall*)(void*);
    using tAlterExp         = void(__fastcall*)(void*, double, int, int, int);
    using tEmbAlterStat     = void(__fastcall*)(void*, uint8_t, uint8_t, int, uint8_t, const char*, bool);
    using tGetEmotionState  = uint8_t(__fastcall*)(void*);
    using tSetKillFlag      = void(__fastcall*)(void*);
    using tGetPartyDistRate = float(__fastcall*)(void*, int, int, int);
    using tExpNotifyAdd     = uint8_t(__fastcall*)(void*, void*, float);

    auto fnIsPassExpLimit   = reinterpret_cast<tIsPassExpLimit>(base + kRvaCPlayer_IsPassExpLimitLvDiff);
    auto fnIsBossMonster    = reinterpret_cast<tIsBossMonster>(base + RVA::IsBossMonster);
    auto fnIsRidingUnit     = reinterpret_cast<tIsRidingUnit>(base + RVA::IsRidingUnit);
    auto fnAlterExp         = reinterpret_cast<tAlterExp>(base + RVA::AlterExp);
    auto fnEmbAlterStat     = reinterpret_cast<tEmbAlterStat>(base + RVA::Emb_AlterStat);
    auto fnGetEmotionState  = reinterpret_cast<tGetEmotionState>(base + kRvaCMonster_GetEmotionState);
    auto fnSetKillFlag      = reinterpret_cast<tSetKillFlag>(base + kRvaExpNotify_SetKillMonsterFlag);
    auto fnGetPartyDistRate = reinterpret_cast<tGetPartyDistRate>(base + kRvaCPlayer_GetPartyExpDistRate);
    auto fnExpNotifyAdd     = reinterpret_cast<tExpNotifyAdd>(base + kRvaExpNotify_Add);
    float fUnitHitExp       = *reinterpret_cast<const float*>(base + kRvaGlobalUnitHitExp);

    bool bGetAttackExp = true;
    int dstLv = CallVtblGetLevel(pMonster);
    if (!fnIsPassExpLimit(pPlayer, dstLv, &bGetAttackExp)) {
        return;
    }

    void* pDstRec = ReadAt<void*>(pMonster, kOffObjRecordSet);
    if (!pDstRec) return;
    float fMonExt   = ReadAt<float>(pDstRec, kOffMonsterFldExt);
    float fMonMaxHP = ReadAt<float>(pDstRec, kOffMonsterFldMaxHP);

    int nLeftHP = CallVtblGetHP(pMonster) - nDam;
    if (fnIsBossMonster(pMonster) != 0) {
        bGetAttackExp = false;
    }

    if (bGetAttackExp) {
        int nCurDam = nDam;
        if (nLeftHP < 0) {
            nLeftHP = 0;
            nCurDam = CallVtblGetHP(pMonster);
        }
        float fSetExt = (fMonExt * 0.69999999f) * (static_cast<float>(nCurDam) / fMonMaxHP);
        if (fnIsRidingUnit(pPlayer) != 0) {
            float fUnitExp = fSetExt * fUnitHitExp;
            fnAlterExp(pPlayer, static_cast<double>(fUnitExp), 0, 0, 0);
            int monLv = CallVtblGetLevel(pMonster);
            fnEmbAlterStat(pPlayer, 6u, 0u, static_cast<int>((fSetExt / 180.0f) + static_cast<float>(monLv)),
                           0u, "CPlayer::CalcExp()--0", true);
        } else {
            fnAlterExp(pPlayer, static_cast<double>(fSetExt), 0, 0, 0);
        }
    }

    if (nLeftHP != 0) return;

    uint8_t byMonEmo = fnGetEmotionState(pMonster);
    float fKillExt = (byMonEmo == 4u) ? (fMonExt * 0.5f) : (fMonExt * 0.30000001f);

    CPartyPlayer* pPartyMgr = ReadAt<CPartyPlayer*>(pPlayer, kOffPlayerPartyMgr);
    if (pPartyMgr && pPartyMgr->m_pPartyBoss != nullptr) {
        void* pMember[ExpandedMaxMembers] = {};
        uint8_t byPartyNum = Detour_GetPartyMemberInCircle(pPlayer, pMember, ExpandedMaxMembers, true);
        if (byPartyNum > 0) {
            fKillExt *= GetClampedPartyExpDivisor(byPartyNum);
        }

        int highLv0 = 0;
        int highLv1 = 0;
        float fTotalLv = 0.0f;
        for (uint8_t i = 0; i < byPartyNum; ++i) {
            int lv = CallVtblGetLevel(pMember[i]);
            fTotalLv += static_cast<float>(lv);
            if (lv <= highLv0) {
                if (lv > highLv1) highLv1 = lv;
            } else {
                highLv1 = highLv0;
                highLv0 = lv;
            }
        }

        if (fTotalLv > 1.0f) {
            if (kPartyExpNotify) fnSetKillFlag(kPartyExpNotify);
            for (uint8_t i = 0; i < byPartyNum; ++i) {
                int memLv = CallVtblGetLevel(pMember[i]);
                float fAddKillExt = (fKillExt * static_cast<float>(memLv)) / fTotalLv;
                float distRate = fnGetPartyDistRate(pPlayer, memLv, highLv0, highLv1);
                fAddKillExt += distRate * fAddKillExt;

                if (fAddKillExt >= 1.0f) {
                    if (fnIsRidingUnit(pMember[i]) != 0) {
                        fnAlterExp(pMember[i], static_cast<double>(fAddKillExt), 0, 0, 0);
                        if (kPartyExpNotify) fnExpNotifyAdd(kPartyExpNotify, pMember[i], fAddKillExt);
                        int monLv = CallVtblGetLevel(pMonster);
                        fnEmbAlterStat(pMember[i], 6u, 0u,
                                       static_cast<int>((fAddKillExt / 180.0f) + static_cast<float>(monLv)),
                                       0u, "CPlayer::CalcExp()--2", true);
                    } else {
                        fnAlterExp(pMember[i], static_cast<double>(fAddKillExt), 0, 0, 0);
                        if (kPartyExpNotify) fnExpNotifyAdd(kPartyExpNotify, pMember[i], fAddKillExt);
                    }
                }
            }
        }
    } else if (fnIsRidingUnit(pPlayer) != 0) {
        fnAlterExp(pPlayer, static_cast<double>(fKillExt), 0, 0, 0);
        int monLv = CallVtblGetLevel(pMonster);
        fnEmbAlterStat(pPlayer, 6u, 0u, static_cast<int>((fKillExt / 180.0f) + static_cast<float>(monLv)),
                       0u, "CPlayer::CalcExp()--1", true);
    } else {
        fnAlterExp(pPlayer, static_cast<double>(fKillExt), 0, 0, 0);
    }
}

} // namespace PartySizeExpansion
} // namespace Mods
