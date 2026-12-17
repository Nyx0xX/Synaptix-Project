#include "mods/BuffExtension.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "MinHook.h"
#include <sql.h>
#include <sqlext.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>
#include <windows.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace BuffExtension {

namespace {

using namespace Detail;

// ============================================================================
// Verified ZoneServer_Regular_1_0_x64 RVAs & Offsets (ImageBase 0x140000000)
// Matches ZoneServer_Regular_1_0_x64 (Default).exe & prebuilt/server/...exe.
// ============================================================================
constexpr uintptr_t kRvaInsertSFContEffect            = 0x11A7B0;
constexpr uintptr_t kRvaRemoveSFContEffect            = 0x11B350;
constexpr uintptr_t kRvaRemoveSFContHelpByEffect      = 0x11B5F0;
constexpr uintptr_t kRvaSetSFCont                     = 0x11BAF0;
constexpr uintptr_t kRvaSFContInit                    = 0x11BF20;
constexpr uintptr_t kRvaRemoveAllContinousEffectGroup = 0x11F250;
constexpr uintptr_t kRvaCheckCumulativeSF             = 0x11A640;
constexpr uintptr_t kRvaSetDbSfEffect                 = 0x0255C0;
constexpr uintptr_t kRvaSendMsg_AddEffect             = 0x0A4410;
constexpr uintptr_t kRvaSendMsg_DelEffect             = 0x0A4540;
constexpr uintptr_t kRvaSendMsg_StartContSF           = 0x0A4340;
constexpr uintptr_t kRvaSendData_ChatTrans            = 0x0A03B0;
constexpr uintptr_t kRvaGetSFContCurTime              = 0x00F730;
constexpr uintptr_t kRvaGetRecordInt                  = 0x00F5F0;
constexpr uintptr_t kRvaGetRecordStr                  = 0x01C790;
constexpr uintptr_t kRvaGetEff_Rate                   = 0x048DE0;
constexpr uintptr_t kRvaGetEff_Plus                   = 0x04CA40;
constexpr uintptr_t kRvaGetEff_Have                   = 0x04CD60;
constexpr uintptr_t kRvaSetEff_Rate                   = 0x04E840;
constexpr uintptr_t kRvaSetEff_Plus                   = 0x04E8E0;
constexpr uintptr_t kRvaSetEff_State                  = 0x04E990;
constexpr uintptr_t kRvaGetCharNameW                  = 0x04CD30;
constexpr uintptr_t kRvaGetCharSerial                 = 0x04CD50;
constexpr uintptr_t kRvaEquipSF_StartContSF           = 0x0D6200;
constexpr uintptr_t kRvaEquipSF_EndContSF             = 0x0D6350;
constexpr uintptr_t kRvaEffectRecordTables            = 0x397E0380;
constexpr size_t    kRecordDataStride                 = 0xB0;
constexpr uintptr_t kRvaGPlayer                       = 0x397EB280;
constexpr size_t    kPlayerStride                     = 0xC6E0;

// CCharacter / CPlayer verified field offsets
constexpr uintptr_t kOffObjByID                  = 0x011; // 0 = CPlayer, 1 = CMonster
constexpr uintptr_t kOffObjIndex                 = 0x012; // uint16_t client slot index
constexpr uintptr_t kOffObjSerial                = 0x014; // uint32_t character serial
constexpr uintptr_t kOffSFCont                   = 0x0FC; // _sf_continous[2][8], stride 0x180/group
constexpr uintptr_t kOffLastContEffectUpdate     = 0x700; // bool
constexpr uintptr_t kOffEffectParameter          = 0x708; // _effect_parameter m_EP
constexpr uintptr_t kOffContEffectSec            = 0x734; // int32_t (-1 = normal)
constexpr uintptr_t kOffPlayerLive               = 0x750; // bool m_bLive
constexpr uintptr_t kOffPlayerOper               = 0x751; // bool m_bOper
constexpr uintptr_t kOffPlayerUserDgr            = 0x754; // uint8_t m_byUserDgr (>=2 = GM)
constexpr uintptr_t kOffPlayerParam              = 0x7A0; // CPlayerDB m_Param
constexpr uintptr_t kOffPlayerLevel              = 0x7ED; // uint8_t m_Param.m_dbChar.m_byLevel (0x7A0 + 0x4D, verified via CPlayerDB::GetLevel @ 0xF6E0)
constexpr uintptr_t kOffEquipItemSFAgent         = 0xB910;

// Verified _skill_fld / _force_fld offsets
constexpr uintptr_t kOffSkillClass               = 0x044; // int32_t m_nClass (4 = Aura)
constexpr uintptr_t kOffSkillContParamList       = 0x3A8; // _cont_param_list[5] (Skill/Class/Bullet)
constexpr uintptr_t kOffForceContParamList       = 0x36C; // _cont_param_list[5] (Force)

// Native function typedefs (all x64 __fastcall)
using tInsertSFContEffect            = uint8_t(__fastcall*)(void*, uint8_t, uint8_t, int, uint16_t, uint8_t, bool*, void*);
using tRemoveSFContEffect            = void(__fastcall*)(void*, uint8_t, uint16_t, bool, bool);
using tRemoveSFContHelpByEffect      = void(__fastcall*)(void*, int, int);
using tSetSFCont                     = void(__fastcall*)(void*, void*, uint8_t, uint16_t, uint8_t, uint32_t, uint16_t, int);
using tSFContInit                    = void(__fastcall*)(void*);
using tRemoveAllContinousEffectGroup = bool(__fastcall*)(void*, uint32_t);
using tCheckCumulativeSF             = uint64_t(__fastcall*)(uint8_t, int, int*, int*, char**);
using tSetDbSfEffect                 = void(__fastcall*)(void*, void*);
using tSendMsg_AddEffect             = void(__fastcall*)(void*, uint16_t, uint8_t, uint16_t, uint32_t, char*);
using tSendMsg_DelEffect             = void(__fastcall*)(void*, uint8_t, uint16_t, uint8_t);
using tSendMsg_StartContSF           = void(__fastcall*)(void*, void*);
using tSendData_ChatTrans            = void(__fastcall*)(void*, int, uint32_t, uint32_t, int, char*, uint32_t, void*);
using tGetSFContCurTime              = uint32_t(__fastcall*)();
using tGetRecordInt                  = void*(__fastcall*)(void*, int);
using tGetRecordStr                  = void*(__fastcall*)(void*, const char*);
using tGetEff_Rate                   = float(__fastcall*)(void*, int);
using tGetEff_Plus                   = float(__fastcall*)(void*, uint32_t);
using tGetEff_Have                   = float(__fastcall*)(void*, uint32_t);
using tSetEff_Rate                   = bool(__fastcall*)(void*, int, float, bool);
using tSetEff_Plus                   = bool(__fastcall*)(void*, int, float, bool);
using tSetEff_State                  = bool(__fastcall*)(void*, int, bool);
using tGetCharNameW                  = char*(__fastcall*)(void*);
using tGetCharSerial                 = uint32_t(__fastcall*)(void*);
using tEquipSF_StartContSF           = void(__fastcall*)(void*, void*);
using tEquipSF_EndContSF             = void(__fastcall*)(void*, void*);

// Originals & resolved native helpers
tInsertSFContEffect            OriginalInsertSFContEffect            = nullptr;
tRemoveSFContEffect            OriginalRemoveSFContEffect            = nullptr;
tRemoveSFContHelpByEffect      OriginalRemoveSFContHelpByEffect      = nullptr;
tSFContInit                    OriginalSFContInit                    = nullptr;
tRemoveAllContinousEffectGroup OriginalRemoveAllContinousEffectGroup = nullptr;
tSetDbSfEffect                 OriginalSetDbSfEffect                 = nullptr;

tSetSFCont           fnSetSFCont           = nullptr;
tCheckCumulativeSF   fnCheckCumulativeSF   = nullptr;
tSendMsg_AddEffect   fnSendMsg_AddEffect   = nullptr;
tSendMsg_DelEffect   fnSendMsg_DelEffect   = nullptr;
tSendMsg_StartContSF fnSendMsg_StartContSF = nullptr;
tSendData_ChatTrans  fnSendData_ChatTrans  = nullptr;
tGetSFContCurTime    fnGetSFContCurTime    = nullptr;
tGetRecordInt        fnGetRecordInt        = nullptr;
tGetRecordStr        fnGetRecordStr        = nullptr;
tGetEff_Rate         fnGetEff_Rate         = nullptr;
tGetEff_Plus         fnGetEff_Plus         = nullptr;
tGetEff_Have         fnGetEff_Have         = nullptr;
tSetEff_Rate         fnSetEff_Rate         = nullptr;
tSetEff_Plus         fnSetEff_Plus         = nullptr;
tSetEff_State        fnSetEff_State        = nullptr;
tGetCharNameW        fnGetCharNameW        = nullptr;
tGetCharSerial       fnGetCharSerial       = nullptr;
tEquipSF_StartContSF fnEquipSF_StartContSF = nullptr;
tEquipSF_EndContSF   fnEquipSF_EndContSF   = nullptr;

// Policy state (read from main thread & ModSyncServer worker threads)
std::mutex     g_PolicyMutex;
PolicySnapshot g_Policy{};
std::atomic<bool> g_Installed{false};

// Main-thread-only flat shadow table (indexed by CPlayer slot 0..2531)
ShadowPlayerState g_ShadowTable[kMaxPlayers]{};
uint32_t          g_LastExpireTickSec = 0;

struct AsyncLoadResult {
    uint32_t     charSerial  = 0;
    uint16_t     clientIndex = 0;
    uint32_t     queuedTick  = 0;
    size_t       rowCount    = 0;
    PersistedRow rows[BuffExtensionProtocol::MaxShadowSlots * 2]{};
};

Synaptix::BoundedMpscQueue<AsyncLoadResult, 2048> g_AsyncLoadQueue;
std::vector<AsyncLoadResult>                      g_DeferredLoads;

PolicySnapshot ReadPolicy() {
    std::lock_guard<std::mutex> lock(g_PolicyMutex);
    return g_Policy;
}

uint32_t GetCurSFContSec() {
    if (fnGetSFContCurTime) {
        return fnGetSFContCurTime();
    }
    return SynaptixCore::GetTickUnixTime();
}

void* GetEffectRecord(uint8_t effectCode, uint16_t effectIndex) {
    if (!fnGetRecordInt || effectCode >= 4) {
        return nullptr;
    }
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) {
        return nullptr;
    }
    void* pTable = reinterpret_cast<void*>(base + kRvaEffectRecordTables +
                                           static_cast<uintptr_t>(effectCode) * kRecordDataStride);
    return fnGetRecordInt(pTable, static_cast<int>(effectIndex));
}

int32_t ResolveNuclearAfterEffectIndex() {
    static std::atomic<int32_t> s_Cached{-2}; // -2 = unresolved, -1 = not found
    int32_t val = s_Cached.load(std::memory_order_relaxed);
    if (val != -2) {
        return val;
    }
    val = -1;
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (base && fnGetRecordStr) {
        void* pBulletTbl = reinterpret_cast<void*>(base + kRvaEffectRecordTables +
                                                   static_cast<uintptr_t>(BuffExtensionProtocol::EffectCodeBullet) * kRecordDataStride);
        void* pRec = fnGetRecordStr(pBulletTbl, "17");
        if (pRec) {
            val = static_cast<int32_t>(*reinterpret_cast<const uint32_t*>(pRec));
        }
    }
    s_Cached.store(val, std::memory_order_relaxed);
    return val;
}

const ContParamEntry* GetContParamList(uint8_t effectCode, const void* pRecord) {
    if (!pRecord) {
        return nullptr;
    }
    const uintptr_t off = (effectCode == BuffExtensionProtocol::EffectCodeForce)
                              ? kOffForceContParamList
                              : kOffSkillContParamList;
    return reinterpret_cast<const ContParamEntry*>(static_cast<const char*>(pRecord) + off);
}

// Validates that pChar is an active CPlayer inside g_Player[0..2531] and extracts slot + serial.
bool ResolvePlayerSlot(const void* pChar, uint16_t& outIndex, uint32_t& outSerial, bool requireOper) {
    if (!pChar) {
        return false;
    }
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) {
        return false;
    }
    const uintptr_t arrBase = base + kRvaGPlayer;
    const uintptr_t ptr     = reinterpret_cast<uintptr_t>(pChar);
    if (ptr < arrBase) {
        return false;
    }
    const uintptr_t diff = ptr - arrBase;
    if ((diff % kPlayerStride) != 0) {
        return false;
    }
    const uintptr_t idx = diff / kPlayerStride;
    if (idx >= kMaxPlayers) {
        return false;
    }
    const auto* raw = static_cast<const uint8_t*>(pChar);
    if (raw[kOffObjByID] != 0) {
        return false; // Not a CPlayer
    }
    if (requireOper && raw[kOffPlayerOper] == 0) {
        return false;
    }
    uint32_t serial = 0;
    std::memcpy(&serial, raw + kOffObjSerial, sizeof(serial));
    if (serial == 0 || serial == 0xFFFFFFFFu) {
        return false;
    }
    outIndex  = static_cast<uint16_t>(idx);
    outSerial = serial;
    return true;
}

void* GetPlayerPtrByIndex(uint16_t index) {
    if (index >= kMaxPlayers) {
        return nullptr;
    }
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) {
        return nullptr;
    }
    return reinterpret_cast<void*>(base + kRvaGPlayer + static_cast<uintptr_t>(index) * kPlayerStride);
}

// Reverts m_EP stat modifiers for a shadow slot, clears m_bExist, and optionally notifies client.
bool RemoveShadowInternal(void* pPlayer, ShadowPlayerState& state, uint8_t contCode, uint8_t shadowIdx, bool bSend) {
    if (!pPlayer || contCode > 1 || shadowIdx >= BuffExtensionProtocol::MaxShadowSlots) {
        return false;
    }
    NativeSFCont& slot = state.slots[contCode][shadowIdx];
    if (!slot.m_bExist) {
        return false;
    }

    const uint8_t  effCode = slot.m_byEffectCode;
    const uint16_t effIdx  = slot.m_wEffectIndex;
    const uint8_t  effLv   = slot.m_byLv;

    // 1. Revert stats on pPlayer->m_EP (identical to CCharacter::RemoveSFContEffect @ 0x11B350)
    void* pRecord = GetEffectRecord(effCode, effIdx);
    const ContParamEntry* params = GetContParamList(effCode, pRecord);
    if (params) {
        void* pEP = static_cast<char*>(pPlayer) + kOffEffectParameter;
        int lvIdx = (effLv > 0) ? static_cast<int>(effLv - 1) : 0;
        if (lvIdx > 6) lvIdx = 6;

        for (int i = 0; i < 5; ++i) {
            const ContParamEntry& p = params[i];
            if (p.m_nContParamCode == -1) {
                break;
            }
            if (p.m_nContParamCode == 0 && fnSetEff_Rate) {
                fnSetEff_Rate(pEP, p.m_nContParamIndex, p.m_fContValue[lvIdx], false);
            } else if (p.m_nContParamCode == 1 && fnSetEff_Plus) {
                fnSetEff_Plus(pEP, p.m_nContParamIndex, p.m_fContValue[lvIdx], false);
            } else if (p.m_nContParamCode == 2 && fnSetEff_State) {
                fnSetEff_State(pEP, p.m_nContParamIndex, false);
            }
        }
    }

    // 2. Clear existence flag BEFORE notifying
    slot.m_bExist = 0;
    state.Recount(contCode);

    // 3. Notify client & equipment SF agent if requested and player is operational
    const uint8_t isOper = *(static_cast<const uint8_t*>(pPlayer) + kOffPlayerOper);
    if (bSend && isOper != 0) {
        if (fnSendMsg_DelEffect) {
            fnSendMsg_DelEffect(pPlayer, effCode, effIdx, effLv);
        }
        if (fnEquipSF_EndContSF) {
            fnEquipSF_EndContSF(static_cast<char*>(pPlayer) + kOffEquipItemSFAgent, &slot);
        }
    }

    *(static_cast<uint8_t*>(pPlayer) + kOffLastContEffectUpdate) = 1;
    return true;
}

uint16_t ComputeAdjustedDuration(void* pChar, uint8_t byContCode, uint8_t byEffectCode, uint16_t wDurSec) {
    void* pEP = static_cast<char*>(pChar) + kOffEffectParameter;
    float fAddTime = 1.0f;
    if (byContCode == BuffExtensionProtocol::ContCodeHarmful &&
        byEffectCode == BuffExtensionProtocol::EffectCodeForce &&
        fnGetEff_Rate) {
        fAddTime = fnGetEff_Rate(pEP, 8);
    }

    int32_t adjDur = static_cast<int32_t>(wDurSec);
    const int32_t overrideSec = *reinterpret_cast<const int32_t*>(static_cast<const char*>(pChar) + kOffContEffectSec);
    if (overrideSec == -1) {
        adjDur = static_cast<int32_t>(static_cast<float>(adjDur) * fAddTime);
        const int32_t maxDur = 2 * static_cast<int32_t>(wDurSec);
        if (adjDur > maxDur) adjDur = maxDur;
    } else {
        adjDur = overrideSec;
    }

    if (byContCode == BuffExtensionProtocol::ContCodeHarmful && fnGetEff_Have) {
        const float fDamgeDec = fnGetEff_Have(pEP, 0x4Du);
        adjDur = static_cast<int32_t>(static_cast<float>(adjDur) * (1.0f - fDamgeDec));
    }

    if (adjDur < 0) adjDur = 0;
    if (adjDur > 0xFFFF) adjDur = 0xFFFF;
    return static_cast<uint16_t>(adjDur);
}

void WriteAndNotifyShadowSlot(
    void* pPlayer,
    ShadowPlayerState& state,
    uint8_t byContCode,
    uint8_t shadowIdx,
    uint8_t byEffectCode,
    uint16_t wEffectIndex,
    uint8_t byLv,
    uint32_t dwStartSec,
    uint16_t wAdjustDurSec,
    void* pActChar) {
    NativeSFCont& slot = state.slots[byContCode][shadowIdx];
    std::memset(&slot, 0, sizeof(slot));

    // Native _set_sf_cont writes m_bExist..m_nCumulCounter, increments m_dwEffSerialCounter,
    // and applies all 5 _cont_param_list modifiers to pPlayer->m_EP.
    if (fnSetSFCont) {
        fnSetSFCont(pPlayer, &slot, byEffectCode, wEffectIndex, byLv, dwStartSec, wAdjustDurSec, 1);
    }
    state.Recount(byContCode);

    if (fnEquipSF_StartContSF) {
        fnEquipSF_StartContSF(static_cast<char*>(pPlayer) + kOffEquipItemSFAgent, &slot);
    }

    uint32_t casterSerial = 0;
    char* casterName = nullptr;
    if (pActChar && *(static_cast<const uint8_t*>(pActChar) + kOffObjByID) == 0) {
        void* pActParam = static_cast<char*>(pActChar) + kOffPlayerParam;
        if (fnGetCharNameW)  casterName   = fnGetCharNameW(pActParam);
        if (fnGetCharSerial) casterSerial = fnGetCharSerial(pActParam);
    }

    if (fnSendMsg_AddEffect) {
        const uint16_t packedCode = BuffExtensionProtocol::CalcEffectBit(byEffectCode, wEffectIndex);
        fnSendMsg_AddEffect(pPlayer, packedCode, byLv, wAdjustDurSec, casterSerial, casterName);
    }

    *(static_cast<uint8_t*>(pPlayer) + kOffLastContEffectUpdate) = 1;
}

// ============================================================================
// ODBC Diagnostic & Async Persistence Helpers (via SynaptixCore::SubmitAsyncDbTask)
// ============================================================================
bool CheckOdbcDiag(SQLHSTMT stmt, const char* ctx) {
    SQLCHAR state[8]{};
    SQLCHAR msg[512]{};
    SQLINTEGER native = 0;
    SQLSMALLINT msgLen = 0;
    bool connLost = false;
    for (SQLSMALLINT i = 1;; ++i) {
        const SQLRETURN r = SQLGetDiagRecA(SQL_HANDLE_STMT, stmt, i, state, &native, msg, sizeof(msg), &msgLen);
        if (r == SQL_NO_DATA || !SQL_SUCCEEDED(r)) {
            break;
        }
        if ((std::strcmp(reinterpret_cast<const char*>(state), "01000") == 0 && native == 0) ||
            std::strcmp(reinterpret_cast<const char*>(state), "01003") == 0) {
            continue;
        }
        if (std::strncmp(reinterpret_cast<const char*>(state), "08", 2) == 0) {
            connLost = true;
        }
        char buf[640]{};
        sprintf_s(buf, "[BuffExtension::DB] %s SQLSTATE=%s native=%ld: %s",
                  ctx, reinterpret_cast<const char*>(state), static_cast<long>(native),
                  reinterpret_cast<const char*>(msg));
        SynaptixLog(buf);
    }
    return connLost;
}

void EnqueueAsyncLoad(uint16_t clientIndex, uint32_t charSerial) {
    const uint32_t queuedAt = SynaptixCore::GetTickUnixTime();
    SynaptixCore::SubmitAsyncDbTask([clientIndex, charSerial, queuedAt](void* rawHdbc) {
        if (!rawHdbc) {
            return;
        }
        SQLHDBC hdbc = static_cast<SQLHDBC>(rawHdbc);
        SQLHSTMT stmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
            return;
        }
        SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(5), 0);

        AsyncLoadResult res{};
        res.charSerial  = charSerial;
        res.clientIndex = clientIndex;
        res.queuedTick  = queuedAt;

        SQLINTEGER paramSerial = static_cast<SQLINTEGER>(charSerial);
        SQLLEN paramInd = 0;
        const char* query =
            "SELECT ContCode, SlotIndex, EffectCode, EffectIndex, EffectLv, LeftSec "
            "FROM dbo.tbl_Synaptix_DB_ModBuffExtension WITH (NOLOCK) "
            "WHERE CharSerial = ? AND LeftSec > 0 "
            "ORDER BY ContCode ASC, SlotIndex ASC";

        bool resetConn = false;
        if (SQL_SUCCEEDED(SQLPrepareA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(query)), SQL_NTS)) &&
            SQL_SUCCEEDED(SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &paramSerial, 0, &paramInd))) {
            const SQLRETURN ret = SQLExecute(stmt);
            if (!SQL_SUCCEEDED(ret) && ret != SQL_NO_DATA) {
                resetConn = CheckOdbcDiag(stmt, "Load");
            } else if (SQL_SUCCEEDED(ret)) {
                while (res.rowCount < BuffExtensionProtocol::MaxShadowSlots * 2 &&
                       SQL_SUCCEEDED(SQLFetch(stmt))) {
                    SQLINTEGER contCode = 0, slotIdx = 0, effCode = 0, effIdx = 0, effLv = 0, leftSec = 0;
                    SQLLEN i1 = 0, i2 = 0, i3 = 0, i4 = 0, i5 = 0, i6 = 0;
                    const bool ok =
                        SQL_SUCCEEDED(SQLGetData(stmt, 1, SQL_C_SLONG, &contCode, sizeof(contCode), &i1)) && i1 != SQL_NULL_DATA &&
                        SQL_SUCCEEDED(SQLGetData(stmt, 2, SQL_C_SLONG, &slotIdx,  sizeof(slotIdx),  &i2)) && i2 != SQL_NULL_DATA &&
                        SQL_SUCCEEDED(SQLGetData(stmt, 3, SQL_C_SLONG, &effCode,  sizeof(effCode),  &i3)) && i3 != SQL_NULL_DATA &&
                        SQL_SUCCEEDED(SQLGetData(stmt, 4, SQL_C_SLONG, &effIdx,   sizeof(effIdx),   &i4)) && i4 != SQL_NULL_DATA &&
                        SQL_SUCCEEDED(SQLGetData(stmt, 5, SQL_C_SLONG, &effLv,    sizeof(effLv),    &i5)) && i5 != SQL_NULL_DATA &&
                        SQL_SUCCEEDED(SQLGetData(stmt, 6, SQL_C_SLONG, &leftSec,  sizeof(leftSec),  &i6)) && i6 != SQL_NULL_DATA;
                    if (ok && contCode >= 0 && contCode <= 1 && slotIdx >= 0 && slotIdx < 8 &&
                        effCode >= 0 && effCode <= 1 && effIdx >= 0 && effIdx <= 0xFFFF &&
                        effLv >= 1 && effLv <= 7 && leftSec > 0) {
                        PersistedRow& row = res.rows[res.rowCount++];
                        row.contCode    = static_cast<uint8_t>(contCode);
                        row.slotIndex   = static_cast<uint8_t>(slotIdx);
                        row.effectCode  = static_cast<uint8_t>(effCode);
                        row.effectIndex = static_cast<uint16_t>(effIdx);
                        row.level       = static_cast<uint8_t>(effLv);
                        row.leftSec     = static_cast<uint16_t>(leftSec > 0xFFFF ? 0xFFFF : leftSec);
                    }
                }
            }
        } else {
            resetConn = CheckOdbcDiag(stmt, "LoadPrepare");
        }

        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        if (resetConn) {
            SynaptixCore::ResetAsyncDbConnection();
        }
        if (res.rowCount > 0) {
            g_AsyncLoadQueue.TryPush(res);
        }
    });
}

void EnqueueAsyncSave(uint32_t charSerial, std::vector<PersistedRow> rows) {
    SynaptixCore::SubmitAsyncDbTask([charSerial, rows = std::move(rows)](void* rawHdbc) {
        if (!rawHdbc) {
            SynaptixLog("[BuffExtension::DB] Save skipped: async ODBC disconnected.");
            return;
        }
        SQLHDBC hdbc = static_cast<SQLHDBC>(rawHdbc);
        SQLHSTMT stmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
            return;
        }
        SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(5), 0);

        const int32_t sSerial = static_cast<int32_t>(charSerial);
        std::ostringstream sql;
        sql << "SET NOCOUNT ON; SET XACT_ABORT ON; BEGIN TRAN; "
            << "DELETE FROM dbo.tbl_Synaptix_DB_ModBuffExtension WHERE CharSerial=" << sSerial << ";";
        for (const PersistedRow& r : rows) {
            sql << " INSERT INTO dbo.tbl_Synaptix_DB_ModBuffExtension "
                   "(CharSerial,ContCode,SlotIndex,EffectCode,EffectIndex,EffectLv,LeftSec) VALUES ("
                << sSerial << ","
                << static_cast<int>(r.contCode) << ","
                << static_cast<int>(r.slotIndex) << ","
                << static_cast<int>(r.effectCode) << ","
                << static_cast<int>(r.effectIndex) << ","
                << static_cast<int>(r.level) << ","
                << static_cast<int>(r.leftSec) << ");";
        }
        sql << " COMMIT TRAN;";

        std::string queryStr = sql.str();
        const SQLRETURN ret = SQLExecDirectA(
            stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(queryStr.c_str())), SQL_NTS);
        bool resetConn = false;
        if (!SQL_SUCCEEDED(ret) && ret != SQL_NO_DATA) {
            resetConn = CheckOdbcDiag(stmt, "Save");
        }
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        if (resetConn) {
            SynaptixCore::ResetAsyncDbConnection();
        }
    });
}

bool TryApplyLoadedResult(const AsyncLoadResult& res, const PolicySnapshot& policy) {
    if (res.clientIndex >= kMaxPlayers) {
        return true; // Drop invalid
    }
    void* pPlayer = GetPlayerPtrByIndex(res.clientIndex);
    if (!pPlayer) {
        return true;
    }
    const auto* raw = static_cast<const uint8_t*>(pPlayer);
    if (raw[kOffPlayerLive] == 0) {
        return true; // Player already logged out
    }
    uint32_t liveSerial = 0;
    std::memcpy(&liveSerial, raw + kOffObjSerial, sizeof(liveSerial));
    if (liveSerial != res.charSerial) {
        return true; // Slot reused by another character
    }
    if (raw[kOffPlayerOper] == 0) {
        // Still entering world; defer up to 15 seconds until m_bOper == 1 so [17,25] reaches live client.
        const uint32_t now = SynaptixCore::GetTickUnixTime();
        if (now - res.queuedTick >= 15u) {
            return true; // Expired defer window
        }
        return false; // Keep deferred
    }

    ShadowPlayerState& state = g_ShadowTable[res.clientIndex];
    if (state.charSerial != res.charSerial) {
        state.ClearAll();
        state.charSerial = res.charSerial;
    }
    state.dbLoaded = true;

    if (!policy.enabled) {
        return true;
    }

    const uint32_t curSec = GetCurSFContSec();
    for (size_t i = 0; i < res.rowCount; ++i) {
        const PersistedRow& row = res.rows[i];
        if (row.contCode > 1) continue;

        const auto* nativeGroup = reinterpret_cast<const NativeSFCont*>(
            static_cast<const char*>(pPlayer) + kOffSFCont +
            static_cast<uintptr_t>(row.contCode) * BuffExtensionProtocol::NativeSlotCount * sizeof(NativeSFCont));

        if (!IsPersistedRowValidForRestore(row, policy, nativeGroup, state.slots[row.contCode])) {
            continue;
        }
        if (!GetEffectRecord(row.effectCode, row.effectIndex)) {
            continue;
        }

        NativeSFCont& slot = state.slots[row.contCode][row.slotIndex];
        std::memset(&slot, 0, sizeof(slot));
        if (fnSetSFCont) {
            fnSetSFCont(pPlayer, &slot, row.effectCode, row.effectIndex, row.level, curSec, row.leftSec, 1);
        }
        state.Recount(row.contCode);
        if (fnEquipSF_StartContSF) {
            fnEquipSF_StartContSF(static_cast<char*>(pPlayer) + kOffEquipItemSFAgent, &slot);
        }
        if (fnSendMsg_StartContSF) {
            fnSendMsg_StartContSF(pPlayer, &slot);
        }
    }

    if (policy.logExpansion) {
        char buf[160]{};
        sprintf_s(buf, "[BuffExtension] Restored shadow buffs for serial=%u (help=%u dmg=%u).",
                  res.charSerial,
                  static_cast<unsigned int>(state.activeCount[1]),
                  static_cast<unsigned int>(state.activeCount[0]));
        SynaptixLog(buf);
    }
    return true;
}

// ============================================================================
// Server Detours (5 own hooks, zero collisions with Hooks.cpp / RightClickBuff)
// ============================================================================

bool IsRuntimeShadowEligible(
    uint8_t contCode,
    uint8_t effectCode,
    uint16_t effectIndex,
    uint8_t level,
    bool isAuraSkill,
    bool isCumulative,
    int32_t playerLevel,
    int32_t afterEffectIdx,
    const PolicySnapshot& policy) {
    if (!policy.enabled || contCode > 1) {
        return false;
    }
    if (policy.ShadowCapacity(contCode) == 0) {
        return false;
    }
    if (playerLevel < policy.minPlayerLevel) {
        return false;
    }
    if (level < 1 || level > 7) {
        return false;
    }
    if (isAuraSkill || isCumulative) {
        return false;
    }
    if (effectCode == BuffExtensionProtocol::EffectCodeSkill && effectIndex == kMountSkillIdx) {
        return false;
    }
    // Allow Skill (0), Force (1), ClassSkill (2), and Help consumable/potion BulletItemEffect (3)
    // in runtime shadow slots; keep Harmful BulletItemEffect & Nuclear AfterEffect ("17") native.
    // Note: DB persistence (CollectPersistSnapshot) remains restricted to Skill(0)/Force(1) to
    // satisfy CK_tbl_Synaptix_DB_ModBuffExtension_EffectCode.
    if (effectCode == BuffExtensionProtocol::EffectCodeSkill ||
        effectCode == BuffExtensionProtocol::EffectCodeForce ||
        effectCode == BuffExtensionProtocol::EffectCodeClass) {
        return true;
    }
    if (effectCode == BuffExtensionProtocol::EffectCodeBullet) {
        if (contCode != BuffExtensionProtocol::ContCodeHelp) {
            return false;
        }
        if (afterEffectIdx >= 0 && static_cast<int32_t>(effectIndex) == afterEffectIdx) {
            return false;
        }
        return true;
    }
    return false;
}

uint8_t __fastcall Detour_InsertSFContEffect(
    void* pChar,
    uint8_t byContCode,
    uint8_t byEffectCode,
    int dwEffectIndex,
    uint16_t wDurSec,
    uint8_t byLv,
    bool* pbUpMty,
    void* pActChar) {
    if (!pChar || !pbUpMty || byContCode > 1) {
        return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
    }

    const PolicySnapshot policy = ReadPolicy();
    if (!policy.enabled) {
        return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
    }

    uint16_t playerIdx  = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pChar, playerIdx, charSerial, false)) {
        return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
    }

    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial) {
        state.ClearAll();
        state.charSerial = charSerial;
    }

    // Check Aura flag (Skill class == 4) and cumulative stacking flag
    bool isAuraSkill = false;
    if (byEffectCode == BuffExtensionProtocol::EffectCodeSkill) {
        const void* pSkillRec = GetEffectRecord(byEffectCode, static_cast<uint16_t>(dwEffectIndex));
        if (pSkillRec) {
            const int32_t skillClass = *reinterpret_cast<const int32_t*>(
                static_cast<const char*>(pSkillRec) + kOffSkillClass);
            if (skillClass == 4) {
                isAuraSkill = true;
            }
        }
    }

    bool isCumulative = false;
    if (fnCheckCumulativeSF && !isAuraSkill &&
        (byEffectCode == BuffExtensionProtocol::EffectCodeSkill ||
         byEffectCode == BuffExtensionProtocol::EffectCodeForce ||
         byEffectCode == BuffExtensionProtocol::EffectCodeClass)) {
        int cumulMax = 1;
        int effCount = -1;
        char* linkCode = nullptr;
        if (fnCheckCumulativeSF(byEffectCode, dwEffectIndex, &cumulMax, &effCount, &linkCode) != 0) {
            // Native InsertSFContEffect only chains cumulative skills when effCount >= 2 and
            // strLinkCode resolves to an actual record in m_tblEffectData[byEffectCode].
            // Standard 4.15 Skill.dat buffs (47/77 rows) have m_bCumulType==1 with effCount==0
            // or non-existent link codes and must not be excluded from shadow slots.
            if (effCount >= 2 && linkCode && linkCode[0] != '\0' &&
                std::strcmp(linkCode, "0") != 0 && std::strcmp(linkCode, "-1") != 0 &&
                fnGetRecordStr) {
                const uintptr_t base = SynaptixCore::GetExeBase();
                if (base) {
                    void* pTbl = reinterpret_cast<void*>(
                        base + kRvaEffectRecordTables +
                        static_cast<uintptr_t>(byEffectCode) * kRecordDataStride);
                    if (fnGetRecordStr(pTbl, linkCode) != nullptr) {
                        isCumulative = true;
                    }
                }
            }
        }
    }

    const int32_t playerLevel = static_cast<int32_t>(
        *(static_cast<const uint8_t*>(pChar) + kOffPlayerLevel));
    const int32_t afterEffectIdx = ResolveNuclearAfterEffectIndex();

    if (!IsRuntimeShadowEligible(byContCode, byEffectCode, static_cast<uint16_t>(dwEffectIndex),
                                 byLv, isAuraSkill, isCumulative, playerLevel, afterEffectIdx, policy)) {
        return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
    }

    // Mirror native harmful immunity check before touching shadow slots
    if (byContCode == BuffExtensionProtocol::ContCodeHarmful && fnGetEff_Plus) {
        if (afterEffectIdx >= 0 &&
            dwEffectIndex != afterEffectIdx &&
            fnGetEff_Plus(static_cast<char*>(pChar) + kOffEffectParameter, 0x17u) > 0.0f) {
            return 10;
        }
    }

    const uint32_t curSec    = GetCurSFContSec();
    const uint8_t  shadowCap = policy.ShadowCapacity(byContCode);
    const auto* nativeGroup  = reinterpret_cast<const NativeSFCont*>(
        static_cast<const char*>(pChar) + kOffSFCont +
        static_cast<uintptr_t>(byContCode) * BuffExtensionProtocol::NativeSlotCount * sizeof(NativeSFCont));

    const InsertDecision dec = EvaluateInsert(
        nativeGroup,
        state.slots[byContCode],
        shadowCap,
        byEffectCode,
        static_cast<uint16_t>(dwEffectIndex),
        byLv,
        wDurSec,
        curSec,
        afterEffectIdx);

    switch (dec.action) {
    case InsertAction::DelegateNative:
        return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);

    case InsertAction::Reject:
        *pbUpMty = true;
        return dec.rejectCode;

    case InsertAction::EvictNativeDelegate: {
        // Evict the oldest native slot first so native InsertSFContEffect fills that free slot.
        // Client receives [17,11] for the evicted buff, then [17,10] for the new buff.
        OriginalRemoveSFContEffect(pChar, byContCode, static_cast<uint16_t>(dec.targetSlot), false, false);
        const uint8_t res = OriginalInsertSFContEffect(
            pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
        if (dec.suppressUpMty) {
            *pbUpMty = false;
        }
        return res;
    }

    case InsertAction::RefreshShadow:
    case InsertAction::EvictShadowInsert:
    case InsertAction::InsertShadow: {
        *pbUpMty = dec.suppressUpMty ? false : true;
        if (dec.action == InsertAction::RefreshShadow) {
            // Revert old stats without sending DelEffect (client updates in place on AddEffect)
            RemoveShadowInternal(pChar, state, byContCode, dec.targetSlot, false);
        } else if (dec.action == InsertAction::EvictShadowInsert) {
            // Evict oldest shadow slot and notify client [17,11] before sending [17,10]
            RemoveShadowInternal(pChar, state, byContCode, dec.targetSlot, true);
        }

        const uint16_t adjDur = ComputeAdjustedDuration(pChar, byContCode, byEffectCode, wDurSec);
        WriteAndNotifyShadowSlot(
            pChar, state, byContCode, dec.targetSlot,
            byEffectCode, static_cast<uint16_t>(dwEffectIndex),
            byLv, curSec, adjDur, pActChar);

        if (policy.logExpansion) {
            const char* tag = (dec.action == InsertAction::RefreshShadow) ? "refresh"
                              : (dec.action == InsertAction::EvictShadowInsert) ? "evict+add"
                                                                                : "add";
            char buf[160]{};
            sprintf_s(buf, "[BuffExtension] %s serial=%u cont=%u slot=%u code=%u idx=%d lv=%u dur=%u",
                      tag, charSerial, static_cast<unsigned int>(byContCode),
                      static_cast<unsigned int>(dec.targetSlot + BuffExtensionProtocol::NativeSlotCount),
                      static_cast<unsigned int>(byEffectCode), dwEffectIndex,
                      static_cast<unsigned int>(byLv), static_cast<unsigned int>(adjDur));
            SynaptixLog(buf);
        }
        return 0;
    }
    }

    return OriginalInsertSFContEffect(pChar, byContCode, byEffectCode, dwEffectIndex, wDurSec, byLv, pbUpMty, pActChar);
}

void __fastcall Detour_RemoveSFContEffect(
    void* pChar,
    uint8_t byContCode,
    uint16_t wListIndex,
    bool bInit,
    bool bAura) {
    if (wListIndex < BuffExtensionProtocol::NativeSlotCount || bAura) {
        OriginalRemoveSFContEffect(pChar, byContCode, wListIndex, bInit, bAura);
        return;
    }

    // Never forward wListIndex >= 8 to native RemoveSFContEffect (OOB into m_SFContAura / m_EP).
    const uint16_t shadowIdx = static_cast<uint16_t>(wListIndex - BuffExtensionProtocol::NativeSlotCount);
    if (shadowIdx >= BuffExtensionProtocol::MaxShadowSlots || byContCode > 1) {
        return;
    }

    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pChar, playerIdx, charSerial, false)) {
        return;
    }
    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial) {
        return;
    }
    RemoveShadowInternal(pChar, state, byContCode, static_cast<uint8_t>(shadowIdx), !bInit);
}

void __fastcall Detour_RemoveSFContHelpByEffect(void* pChar, int nContParamCode, int nContParamIndex) {
    OriginalRemoveSFContHelpByEffect(pChar, nContParamCode, nContParamIndex);

    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pChar, playerIdx, charSerial, false)) {
        return;
    }
    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial || state.activeCount[BuffExtensionProtocol::ContCodeHelp] == 0) {
        return;
    }

    for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
        const NativeSFCont& slot = state.slots[BuffExtensionProtocol::ContCodeHelp][s];
        if (!slot.m_bExist) continue;
        const void* pRec = GetEffectRecord(slot.m_byEffectCode, slot.m_wEffectIndex);
        const ContParamEntry* params = GetContParamList(slot.m_byEffectCode, pRec);
        if (!params) continue;
        for (int c = 0; c < 5; ++c) {
            if (params[c].m_nContParamCode == -1) break;
            if (params[c].m_nContParamCode == nContParamCode &&
                params[c].m_nContParamIndex == nContParamIndex) {
                RemoveShadowInternal(pChar, state, BuffExtensionProtocol::ContCodeHelp, s, true);
                break;
            }
        }
    }
}

void __fastcall Detour_SFContInit(void* pChar) {
    OriginalSFContInit(pChar);

    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pChar, playerIdx, charSerial, false)) {
        return;
    }
    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial || state.TotalActive() == 0) {
        return;
    }
    // Mirror native SFContInit: revert stats with bSend = false (death / Create / Destroy).
    for (uint8_t c = 0; c < 2; ++c) {
        for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
            if (state.slots[c][s].m_bExist) {
                RemoveShadowInternal(pChar, state, c, s, false);
            }
        }
    }
}

bool __fastcall Detour_RemoveAllContinousEffectGroup(void* pChar, uint32_t uiEffectCodeType) {
    bool removedAny = OriginalRemoveAllContinousEffectGroup(pChar, uiEffectCodeType);

    if (uiEffectCodeType > 1) {
        return removedAny;
    }
    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pChar, playerIdx, charSerial, false)) {
        return removedAny;
    }
    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    const uint8_t contCode = static_cast<uint8_t>(uiEffectCodeType);
    if (state.charSerial != charSerial || state.activeCount[contCode] == 0) {
        return removedAny;
    }

    for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
        if (state.slots[contCode][s].m_bExist) {
            if (RemoveShadowInternal(pChar, state, contCode, s, true)) {
                removedAny = true;
            }
        }
    }
    return removedAny;
}

void __fastcall Detour_SetDbSfEffect(void* pPlayer, void* pDBBase) {
    OriginalSetDbSfEffect(pPlayer, pDBBase);

    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pPlayer, playerIdx, charSerial, false)) {
        return;
    }

    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    state.ClearAll();
    state.charSerial = charSerial;

    const PolicySnapshot policy = ReadPolicy();
    if (policy.enabled && policy.persist) {
        EnqueueAsyncLoad(playerIdx, charSerial);
    }
}

// ============================================================================
// Prologue Guarded Hook Installer
// ============================================================================
bool VerifyPrologue(uintptr_t addr, const uint8_t* expected, size_t len, const char* name) {
    const auto* actual = reinterpret_cast<const uint8_t*>(addr);
    if (std::memcmp(actual, expected, len) != 0) {
        char buf[192]{};
        sprintf_s(buf, "[BuffExtension] Prologue mismatch for %s at 0x%llX — hook skipped.",
                  name, static_cast<unsigned long long>(addr));
        SynaptixLog(buf);
        return false;
    }
    return true;
}

template <typename FnPtr>
bool InstallGuardedHook(uintptr_t base, uintptr_t rva, const uint8_t* expected, size_t expectedLen,
                        void* detour, FnPtr* original, const char* name) {
    const uintptr_t addr = base + rva;
    if (!VerifyPrologue(addr, expected, expectedLen, name)) {
        return false;
    }
    const MH_STATUS st = MH_CreateHook(reinterpret_cast<LPVOID>(addr), detour,
                                       reinterpret_cast<LPVOID*>(original));
    if (st != MH_OK) {
        char buf[192]{};
        sprintf_s(buf, "[BuffExtension] MH_CreateHook failed for %s (status=%d).", name, static_cast<int>(st));
        SynaptixLog(buf);
        return false;
    }
    const MH_STATUS en = MH_EnableHook(reinterpret_cast<LPVOID>(addr));
    if (en != MH_OK) {
        char buf[192]{};
        sprintf_s(buf, "[BuffExtension] MH_EnableHook failed for %s (status=%d).", name, static_cast<int>(en));
        SynaptixLog(buf);
        return false;
    }
    return true;
}

void SendGmChat(void* pPlayer, const char* msg) {
    if (!pPlayer || !msg || !fnSendData_ChatTrans) {
        return;
    }
    char buf[256]{};
    strncpy_s(buf, sizeof(buf), msg, _TRUNCATE);
    fnSendData_ChatTrans(pPlayer, 0, 0xFFFFFFFFu, 0xFFu, 0, buf, 0xFFu, nullptr);
}

} // namespace

// ============================================================================
// Public API
// ============================================================================

void Install() {
    if (g_Installed.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) {
        g_Installed.store(false, std::memory_order_release);
        return;
    }

    fnSetSFCont           = reinterpret_cast<tSetSFCont>(base + kRvaSetSFCont);
    fnCheckCumulativeSF   = reinterpret_cast<tCheckCumulativeSF>(base + kRvaCheckCumulativeSF);
    fnSendMsg_AddEffect   = reinterpret_cast<tSendMsg_AddEffect>(base + kRvaSendMsg_AddEffect);
    fnSendMsg_DelEffect   = reinterpret_cast<tSendMsg_DelEffect>(base + kRvaSendMsg_DelEffect);
    fnSendMsg_StartContSF = reinterpret_cast<tSendMsg_StartContSF>(base + kRvaSendMsg_StartContSF);
    fnSendData_ChatTrans  = reinterpret_cast<tSendData_ChatTrans>(base + kRvaSendData_ChatTrans);
    fnGetSFContCurTime    = reinterpret_cast<tGetSFContCurTime>(base + kRvaGetSFContCurTime);
    fnGetRecordInt        = reinterpret_cast<tGetRecordInt>(base + kRvaGetRecordInt);
    fnGetRecordStr        = reinterpret_cast<tGetRecordStr>(base + kRvaGetRecordStr);
    fnGetEff_Rate         = reinterpret_cast<tGetEff_Rate>(base + kRvaGetEff_Rate);
    fnGetEff_Plus         = reinterpret_cast<tGetEff_Plus>(base + kRvaGetEff_Plus);
    fnGetEff_Have         = reinterpret_cast<tGetEff_Have>(base + kRvaGetEff_Have);
    fnSetEff_Rate         = reinterpret_cast<tSetEff_Rate>(base + kRvaSetEff_Rate);
    fnSetEff_Plus         = reinterpret_cast<tSetEff_Plus>(base + kRvaSetEff_Plus);
    fnSetEff_State        = reinterpret_cast<tSetEff_State>(base + kRvaSetEff_State);
    fnGetCharNameW        = reinterpret_cast<tGetCharNameW>(base + kRvaGetCharNameW);
    fnGetCharSerial       = reinterpret_cast<tGetCharSerial>(base + kRvaGetCharSerial);
    fnEquipSF_StartContSF = reinterpret_cast<tEquipSF_StartContSF>(base + kRvaEquipSF_StartContSF);
    fnEquipSF_EndContSF   = reinterpret_cast<tEquipSF_EndContSF>(base + kRvaEquipSF_EndContSF);

    // Verified 8-byte prologues from ZoneServer_Regular_1_0_x64 (Default & prebuilt)
    static constexpr uint8_t kPrologueInsert[8]      = { 0x44, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x88, 0x44 };
    static constexpr uint8_t kPrologueRemove[8]      = { 0x44, 0x88, 0x4C, 0x24, 0x20, 0x66, 0x44, 0x89 };
    static constexpr uint8_t kPrologueHelpByEff[8]   = { 0x44, 0x89, 0x44, 0x24, 0x18, 0x89, 0x54, 0x24 };
    static constexpr uint8_t kPrologueSFContInit[8]  = { 0x48, 0x89, 0x4C, 0x24, 0x08, 0x57, 0x48, 0x83 };
    static constexpr uint8_t kPrologueRemoveAll[8]   = { 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4C, 0x24 };
    static constexpr uint8_t kPrologueSetDbSf[8]     = { 0x48, 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4C };

    bool allOk = true;
    allOk &= InstallGuardedHook(base, kRvaInsertSFContEffect, kPrologueInsert, 8,
                                reinterpret_cast<void*>(&Detour_InsertSFContEffect),
                                &OriginalInsertSFContEffect, "InsertSFContEffect");
    allOk &= InstallGuardedHook(base, kRvaRemoveSFContEffect, kPrologueRemove, 8,
                                reinterpret_cast<void*>(&Detour_RemoveSFContEffect),
                                &OriginalRemoveSFContEffect, "RemoveSFContEffect");
    allOk &= InstallGuardedHook(base, kRvaRemoveSFContHelpByEffect, kPrologueHelpByEff, 8,
                                reinterpret_cast<void*>(&Detour_RemoveSFContHelpByEffect),
                                &OriginalRemoveSFContHelpByEffect, "RemoveSFContHelpByEffect");
    allOk &= InstallGuardedHook(base, kRvaSFContInit, kPrologueSFContInit, 8,
                                reinterpret_cast<void*>(&Detour_SFContInit),
                                &OriginalSFContInit, "SFContInit");
    allOk &= InstallGuardedHook(base, kRvaRemoveAllContinousEffectGroup, kPrologueRemoveAll, 8,
                                reinterpret_cast<void*>(&Detour_RemoveAllContinousEffectGroup),
                                &OriginalRemoveAllContinousEffectGroup, "RemoveAllContinousEffectGroup");
    allOk &= InstallGuardedHook(base, kRvaSetDbSfEffect, kPrologueSetDbSf, 8,
                                reinterpret_cast<void*>(&Detour_SetDbSfEffect),
                                &OriginalSetDbSfEffect, "_set_db_sf_effect");

    if (!allOk) {
        SynaptixLog("[BuffExtension] WARNING: One or more hooks failed verification; disabling BuffExtension fail-closed.");
        std::lock_guard<std::mutex> lock(g_PolicyMutex);
        g_Policy.enabled = false;
        g_Policy.maxHelpSlots = BuffExtensionProtocol::NativeSlotCount;
        g_Policy.maxDmgSlots  = BuffExtensionProtocol::NativeSlotCount;
        return;
    }

    const PolicySnapshot pol = ReadPolicy();
    if (SynaptixCore::IsDebugMode()) {
        printf("%-20s Active (enabled=%d help=%u dmg=%u persist=%d)\n",
               "[Synaptix::BuffExt]",
               pol.enabled ? 1 : 0,
               static_cast<unsigned int>(pol.maxHelpSlots),
               static_cast<unsigned int>(pol.maxDmgSlots),
               pol.persist ? 1 : 0);
    }
}

void Shutdown() {
    g_Installed.store(false, std::memory_order_release);
}

void OnMainLoopTick() {
    if (!g_Installed.load(std::memory_order_acquire)) {
        return;
    }

    const PolicySnapshot policy = ReadPolicy();

    // 1. Drain newly arrived async DB load results
    if (!g_AsyncLoadQueue.Empty()) {
        std::vector<AsyncLoadResult> batch;
        batch.reserve(32);
        g_AsyncLoadQueue.Drain(batch, 64);
        for (const auto& res : batch) {
            if (!TryApplyLoadedResult(res, policy)) {
                g_DeferredLoads.push_back(res);
            }
        }
    }

    // 2. Retry deferred loads waiting on m_bOper == 1
    if (!g_DeferredLoads.empty()) {
        size_t writeIdx = 0;
        for (size_t i = 0; i < g_DeferredLoads.size(); ++i) {
            if (!TryApplyLoadedResult(g_DeferredLoads[i], policy)) {
                if (writeIdx != i) {
                    g_DeferredLoads[writeIdx] = g_DeferredLoads[i];
                }
                ++writeIdx;
            }
        }
        g_DeferredLoads.resize(writeIdx);
    }

    // 3. 1 Hz shadow buff expiration sweep
    const uint32_t curSec = GetCurSFContSec();
    if (curSec == g_LastExpireTickSec) {
        return;
    }
    g_LastExpireTickSec = curSec;

    for (uint16_t idx = 0; idx < kMaxPlayers; ++idx) {
        ShadowPlayerState& state = g_ShadowTable[idx];
        if (state.TotalActive() == 0) {
            continue;
        }
        void* pPlayer = GetPlayerPtrByIndex(idx);
        if (!pPlayer) {
            state.ClearAll();
            continue;
        }
        const auto* raw = static_cast<const uint8_t*>(pPlayer);
        if (raw[kOffPlayerLive] == 0) {
            state.ClearAll();
            continue;
        }
        uint32_t liveSerial = 0;
        std::memcpy(&liveSerial, raw + kOffObjSerial, sizeof(liveSerial));
        if (liveSerial != state.charSerial) {
            state.ClearAll();
            continue;
        }

        for (uint8_t c = 0; c < 2; ++c) {
            if (state.activeCount[c] == 0) continue;
            for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
                const NativeSFCont& slot = state.slots[c][s];
                if (!slot.m_bExist) continue;
                if (ComputeRemainingSec(slot, curSec) == 0) {
                    RemoveShadowInternal(pPlayer, state, c, s, true);
                }
            }
        }
    }
}

void OnPlayerNetClose(void* pPlayer) {
    if (!g_Installed.load(std::memory_order_acquire) || !pPlayer) {
        return;
    }

    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pPlayer, playerIdx, charSerial, false)) {
        return;
    }

    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial) {
        state.ClearAll();
        return;
    }

    const PolicySnapshot policy = ReadPolicy();
    if (policy.persist && (state.TotalActive() > 0 || state.dbLoaded)) {
        PersistedRow snap[BuffExtensionProtocol::MaxShadowSlots * 2]{};
        const size_t cnt = CollectPersistSnapshot(state, GetCurSFContSec(), snap);
        std::vector<PersistedRow> rows(snap, snap + cnt);
        EnqueueAsyncSave(charSerial, std::move(rows));
    }

    // Revert stats cleanly before CPlayer::NetClose -> CCharacter::Destroy clears m_EP
    for (uint8_t c = 0; c < 2; ++c) {
        for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
            if (state.slots[c][s].m_bExist) {
                RemoveShadowInternal(pPlayer, state, c, s, false);
            }
        }
    }
    state.ClearAll();
}

int Lua_ApplyBuffExtensionPolicy(lua_State* L) {
    std::lock_guard<std::recursive_mutex> luaLock(g_LuaMutex);

    PolicySnapshot next{};
    next.enabled        = false;
    next.maxHelpSlots   = BuffExtensionProtocol::NativeSlotCount;
    next.maxDmgSlots    = BuffExtensionProtocol::NativeSlotCount;
    next.minPlayerLevel = 1;
    next.persist        = true;
    next.logExpansion   = false;

    if (L) {
        const int top = lua_gettop(L);
        lua_getglobal(L, "System_Mod_BuffExtension");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Config");
            if (lua_istable(L, -1)) {
                auto readBool = [&](const char* key, bool fallback) {
                    lua_getfield(L, -1, key);
                    const bool val = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : fallback;
                    lua_pop(L, 1);
                    return val;
                };
                auto readInt = [&](const char* key, int fallback) {
                    lua_getfield(L, -1, key);
                    const int val = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : fallback;
                    lua_pop(L, 1);
                    return val;
                };

                next.enabled        = readBool("Enabled", false);
                next.maxHelpSlots   = BuffExtensionProtocol::ClampSlotLimit(readInt("MaxHelpSlots", 16));
                next.maxDmgSlots    = BuffExtensionProtocol::ClampSlotLimit(readInt("MaxDmgSlots", 8));
                next.minPlayerLevel = readInt("MinPlayerLevel", 1);
                if (next.minPlayerLevel < 1) next.minPlayerLevel = 1;
                next.persist        = readBool("Persist", true);
                next.logExpansion   = readBool("LogExpansion", false);
            }
        }
        lua_settop(L, top);
    }

    {
        std::lock_guard<std::mutex> polLock(g_PolicyMutex);
        g_Policy = next;
    }

    if (SynaptixCore::IsDebugMode()) {
        printf("[BuffExtension] Policy updated: enabled=%d help=%u dmg=%u minLv=%d persist=%d log=%d\n",
               next.enabled ? 1 : 0,
               static_cast<unsigned int>(next.maxHelpSlots),
               static_cast<unsigned int>(next.maxDmgSlots),
               next.minPlayerLevel,
               next.persist ? 1 : 0,
               next.logExpansion ? 1 : 0);
    }
    return 0;
}

bool HandleGmCommand(void* pPlayer, const char* cmdLine) {
    if (!pPlayer || !cmdLine) {
        return false;
    }
    const char* p = cmdLine;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '%') ++p;
    if (_strnicmp(p, "buffext", 7) != 0 || (p[7] != '\0' && p[7] != ' ' && p[7] != '\t')) {
        return false;
    }

    const uint8_t grade = *(static_cast<const uint8_t*>(pPlayer) + kOffPlayerUserDgr);
    if (grade < 2) {
        SendGmChat(pPlayer, "buffext >> ERROR (authority)");
        return true;
    }

    const char* arg = p + 7;
    while (*arg == ' ' || *arg == '\t') ++arg;

    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    const bool validPlayer = ResolvePlayerSlot(pPlayer, playerIdx, charSerial, false);
    const PolicySnapshot pol = ReadPolicy();

    if (*arg == '\0' || _stricmp(arg, "status") == 0 || _stricmp(arg, "info") == 0) {
        uint8_t activeHelp = 0, activeDmg = 0;
        if (validPlayer && g_ShadowTable[playerIdx].charSerial == charSerial) {
            activeHelp = g_ShadowTable[playerIdx].activeCount[BuffExtensionProtocol::ContCodeHelp];
            activeDmg  = g_ShadowTable[playerIdx].activeCount[BuffExtensionProtocol::ContCodeHarmful];
        }
        char msg[224]{};
        sprintf_s(msg, "buffext >> enabled=%d caps=%uh/%ud persist=%d selfShadow=%uh/%ud",
                  pol.enabled ? 1 : 0,
                  static_cast<unsigned int>(pol.maxHelpSlots),
                  static_cast<unsigned int>(pol.maxDmgSlots),
                  pol.persist ? 1 : 0,
                  static_cast<unsigned int>(activeHelp),
                  static_cast<unsigned int>(activeDmg));
        SendGmChat(pPlayer, msg);
        return true;
    }

    if (_stricmp(arg, "clear") == 0) {
        if (validPlayer && g_ShadowTable[playerIdx].charSerial == charSerial) {
            ShadowPlayerState& state = g_ShadowTable[playerIdx];
            int cleared = 0;
            for (uint8_t c = 0; c < 2; ++c) {
                for (uint8_t s = 0; s < BuffExtensionProtocol::MaxShadowSlots; ++s) {
                    if (state.slots[c][s].m_bExist && RemoveShadowInternal(pPlayer, state, c, s, true)) {
                        ++cleared;
                    }
                }
            }
            char msg[128]{};
            sprintf_s(msg, "buffext clear >> OK (%d shadow effects removed)", cleared);
            SendGmChat(pPlayer, msg);
        } else {
            SendGmChat(pPlayer, "buffext clear >> OK (0 shadow effects)");
        }
        return true;
    }

    SendGmChat(pPlayer, "buffext >> usage: %buffext [status|clear]");
    return true;
}

bool IsEnabled() {
    std::lock_guard<std::mutex> lock(g_PolicyMutex);
    return g_Policy.enabled;
}

uint8_t GetMaxHelpSlots() {
    std::lock_guard<std::mutex> lock(g_PolicyMutex);
    return g_Policy.enabled ? g_Policy.maxHelpSlots : BuffExtensionProtocol::NativeSlotCount;
}

uint8_t GetMaxDmgSlots() {
    std::lock_guard<std::mutex> lock(g_PolicyMutex);
    return g_Policy.enabled ? g_Policy.maxDmgSlots : BuffExtensionProtocol::NativeSlotCount;
}

bool GetShadowSlot(void* pPlayer, uint8_t contCode, int shadowIdx, ShadowSlotView& outView) {
    if (!pPlayer || contCode > 1 || shadowIdx < 0 ||
        shadowIdx >= static_cast<int>(BuffExtensionProtocol::MaxShadowSlots)) {
        return false;
    }
    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pPlayer, playerIdx, charSerial, false)) {
        return false;
    }
    const ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial) {
        return false;
    }
    const NativeSFCont& slot = state.slots[contCode][shadowIdx];
    if (!slot.m_bExist) {
        return false;
    }

    outView.contCode     = contCode;
    outView.shadowIndex  = static_cast<uint8_t>(shadowIdx);
    outView.effectCode   = slot.m_byEffectCode;
    outView.effectIndex  = slot.m_wEffectIndex;
    outView.level        = slot.m_byLv;
    outView.remainingSec = ComputeRemainingSec(slot, GetCurSFContSec());
    return true;
}

bool RemoveShadow(void* pPlayer, uint8_t contCode, int shadowIdx) {
    if (!pPlayer || contCode > 1 || shadowIdx < 0 ||
        shadowIdx >= static_cast<int>(BuffExtensionProtocol::MaxShadowSlots)) {
        return false;
    }
    uint16_t playerIdx = 0;
    uint32_t charSerial = 0;
    if (!ResolvePlayerSlot(pPlayer, playerIdx, charSerial, false)) {
        return false;
    }
    ShadowPlayerState& state = g_ShadowTable[playerIdx];
    if (state.charSerial != charSerial) {
        return false;
    }
    return RemoveShadowInternal(pPlayer, state, contCode, static_cast<uint8_t>(shadowIdx), true);
}

} // namespace BuffExtension
} // namespace Mods
