#include "mods/NpcBuffer.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "lua/Player.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <windows.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

extern lua_State* L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace NpcBuffer {

namespace {

// ============================================================================
// Verified Native ZoneServer x64 RVAs & Struct Offsets
// (Cross-checked against ZoneServer_Regular_1_0_x64 (Default).exe.asm/.c/.h)
// ============================================================================
constexpr size_t    kMaxPlayers              = 2532;
constexpr size_t    kMaxNpcs                 = 500;
constexpr size_t    kPlayerStride            = 0xC6E0;
constexpr size_t    kMerchantStride          = 0x768; // CMainThread::GetObjectA @ 0x181610

// CGameObject / CCharacter / CPlayer offsets
constexpr uintptr_t kOffObjIndex             = 0x12;   // uint16_t m_ObjID.m_wIndex
constexpr uintptr_t kOffObjSerial            = 0x14;   // uint32_t m_dwObjSerial
constexpr uintptr_t kOffObjLive              = 0x18;   // bool     m_bLive
constexpr uintptr_t kOffObjCorpse            = 0x20;   // bool     m_bCorpse (pc_DarkHoleOpenRequest L116251)
constexpr uintptr_t kOffObjCurPos            = 0x28;   // float[3] m_fCurPos
constexpr uintptr_t kOffObjCurMap            = 0x58;   // CMapData* m_pCurMap
constexpr uintptr_t kOffObjMapLayer          = 0x68;   // uint16_t m_wMapLayerIndex

constexpr uintptr_t kOffPlayerOper           = 0x751;  // bool     m_bOper
constexpr uintptr_t kOffPlayerUserDgr        = 0x754;  // uint8_t  m_byUserDgr (GM grade)
constexpr uintptr_t kOffPlayerUserDB         = 0x790;  // CUserDB* m_pUserDB (GetBillingType L62836)
constexpr uintptr_t kOffPlayerParam          = 0x7A0;  // CPlayerDB m_Param (SubDalant L50860)
constexpr uintptr_t kOffPlayerClassData      = 0xA850; // _class_fld* m_Param.m_pClassData (AlterPvPCashBag L62342)
constexpr uintptr_t kOffClassGrade           = 0x50;   // int32_t  _class_fld::m_nGrade (AlterPvPCashBag L62343)
constexpr uintptr_t kOffPlayerDTradeMode     = 0xABF8; // bool     m_pmTrd.bDTradeMode (pc_DarkHoleOpenRequest L116247)
constexpr uintptr_t kOffPlayerPvpOrderView   = 0xC3B0; // CPvpOrderView m_kPvpOrderView (AlterPvPCashBag L62311)
constexpr uintptr_t kOffPlayerBattleMode     = 0xC3F8; // uint8_t  m_byBattleMode (Is_Battle_Mode L72418)

// CMerchant / CItemStore / _StoreList_fld offsets
constexpr uintptr_t kOffMerchantItemStore    = 0x750;  // CItemStore* m_pItemStore (asm L631205)
constexpr uintptr_t kOffStoreRec             = 0x20;   // _StoreList_fld* m_pRec (GetNpcCode L561349)
constexpr uintptr_t kOffStoreNpcCode         = 0x84;   // char[64] m_strStore_NPCcode (GetNpcCode L561350)
constexpr uintptr_t kOffStoreNpcClass        = 0x150;  // int32_t[10] m_nNpc_Class

// _force_fld (code 1) and _skill_fld / _class_skill_fld (code 0, 2) offsets
constexpr uintptr_t kOffFldUsableRace        = 0x15C;  // char[64] m_strUsableRace
constexpr uintptr_t kOffForceContEffectType  = 0x364;  // int32_t  m_nContEffectType (AssistForce L323908)
constexpr uintptr_t kOffForceContEffectSec   = 0x420;  // int32_t[7] m_nContEffectSec (AssistForce L323975)
constexpr uintptr_t kOffSkillContEffectType  = 0x398;  // int32_t  m_nContEffectType (AssistSkill L324350)
constexpr uintptr_t kOffSkillContEffectSec   = 0x45C;  // int32_t[7] m_nContEffectSec (AssistSkill L324417)

// Additional verified RVAs not yet declared in shared RVA.h
constexpr uintptr_t kRvaGNpc                 = 0xEA4118; // CMerchant* g_NPC
constexpr uintptr_t kRvaSubDalant            = 0x02D280; // CPlayer::SubDalant(CPlayer*, uint32_t)
constexpr uintptr_t kRvaSubGold              = 0x02D4B0; // CPlayer::SubGold(CPlayer*, uint32_t)
constexpr uintptr_t kRvaSendAlterMoneyInform = 0x0A2A00; // CPlayer::SendMsg_AlterMoneyInform(CPlayer*, uint8_t)
constexpr uintptr_t kRvaAlterPvPCashBag      = 0x0386C0; // CPlayer::AlterPvPCashBag(CPlayer*, double, int)
constexpr uintptr_t kRvaGetPvpCash           = 0x04FA40; // CPvpOrderView::GetPvpCash(CPvpOrderView*)
constexpr uintptr_t kRvaGetBillingType       = 0x038DD0; // CPlayer::GetBillingType(CPlayer*)

#pragma pack(push, 1)
struct WireMsgHeader {
    uint16_t m_wSize;
    uint8_t  m_byType[2];
};
static_assert(sizeof(WireMsgHeader) == 4, "WireMsgHeader must be 4 bytes");
#pragma pack(pop)

// Native ZoneServer function pointer types
using tGetRecord            = void* (__fastcall*)(void* pTbl, int nIndex);
using tGetRaceCode          = uint8_t (__fastcall*)(void* pPlayerDB);
using tGetDalant            = uint32_t (__fastcall*)(void* pPlayerDB);
using tGetGold              = uint32_t (__fastcall*)(void* pPlayerDB);
using tGetLevel             = int (__fastcall*)(void* pPlayer);
using tIsApplyPcbangPrimium = uint8_t (__fastcall*)(void* pPlayer);
using tGetBillingType       = int (__fastcall*)(void* pPlayer);
using tSubDalant            = void (__fastcall*)(void* pPlayer, uint32_t dwSub);
using tSubGold              = void (__fastcall*)(void* pPlayer, uint32_t dwSub);
using tSendAlterMoneyInform = void (__fastcall*)(void* pPlayer, uint8_t byReason);
using tGetPvpCash           = double (__fastcall*)(void* pPvpOrderView);
using tAlterPvPCashBag      = void (__fastcall*)(void* pPlayer, double dAlter, int ioCode);
using tInsertSFContEffect   = uint8_t (__fastcall*)(void* pChar, uint8_t byContCode, uint8_t byEffectCode,
                                                    int dwEffectIndex, uint16_t wDurSec, uint8_t byLv,
                                                    bool* pbUpMty, void* pActChar);
using tLoadSendMsgRaw       = void (__fastcall*)(void* pNetProcess, uint32_t dwIndex, uint8_t* pbyType,
                                                 char* szMsg, uint16_t nLen);

tGetRecord            fnGetRecord            = nullptr;
tGetRaceCode          fnGetRaceCode          = nullptr;
tGetDalant            fnGetDalant            = nullptr;
tGetGold              fnGetGold              = nullptr;
tGetLevel             fnGetLevel             = nullptr;
tIsApplyPcbangPrimium fnIsApplyPcbangPrimium = nullptr;
tGetBillingType       fnGetBillingType       = nullptr;
tSubDalant            fnSubDalant            = nullptr;
tSubGold              fnSubGold              = nullptr;
tSendAlterMoneyInform fnSendAlterMoneyInform = nullptr;
tGetPvpCash           fnGetPvpCash           = nullptr;
tAlterPvPCashBag      fnAlterPvPCashBag      = nullptr;
tInsertSFContEffect   fnInsertSFContEffect   = nullptr;
tLoadSendMsgRaw       fnLoadSendMsgRaw       = nullptr;

Detail::PolicySnapshot g_Policy;
std::mutex             g_PolicyMutex;
Detail::RateBucket     g_RateBuckets[kMaxPlayers] = {};
bool                   g_Initialized = false;

void EnsureFunctionsBound() {
    if (fnInsertSFContEffect && fnLoadSendMsgRaw && fnGetRecord) return;
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return;
    fnGetRecord            = reinterpret_cast<tGetRecord>(base + RVA::GetRecord);
    fnGetRaceCode          = reinterpret_cast<tGetRaceCode>(base + RVA::CPlayerDB_GetRaceCode);
    fnGetDalant            = reinterpret_cast<tGetDalant>(base + RVA::GetDalant);
    fnGetGold              = reinterpret_cast<tGetGold>(base + RVA::GetGold);
    fnGetLevel             = reinterpret_cast<tGetLevel>(base + RVA::GetLevel);
    fnIsApplyPcbangPrimium = reinterpret_cast<tIsApplyPcbangPrimium>(base + RVA::IsPremium);
    fnGetBillingType       = reinterpret_cast<tGetBillingType>(base + kRvaGetBillingType);
    fnSubDalant            = reinterpret_cast<tSubDalant>(base + kRvaSubDalant);
    fnSubGold              = reinterpret_cast<tSubGold>(base + kRvaSubGold);
    fnSendAlterMoneyInform = reinterpret_cast<tSendAlterMoneyInform>(base + kRvaSendAlterMoneyInform);
    fnGetPvpCash           = reinterpret_cast<tGetPvpCash>(base + kRvaGetPvpCash);
    fnAlterPvPCashBag      = reinterpret_cast<tAlterPvPCashBag>(base + kRvaAlterPvPCashBag);
    fnInsertSFContEffect   = reinterpret_cast<tInsertSFContEffect>(base + RVA::InsertSFContEffect);
    fnLoadSendMsgRaw       = reinterpret_cast<tLoadSendMsgRaw>(base + RVA::LoadSendMsg_Raw);
}

void SendRawReply(unsigned int clientIndex, const void* payload, uint16_t payloadLen) {
    if (!fnLoadSendMsgRaw || !payload || payloadLen == 0) return;
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return;
    void* pNetProc = *reinterpret_cast<void**>(base + RVA::g_NetProcess);
    if (!pNetProc || IsBadReadPtr(pNetProc, sizeof(void*))) return;
    uint8_t msgType[2] = { NpcBufferProtocol::PacketType0, NpcBufferProtocol::PacketSubReply };
    fnLoadSendMsgRaw(pNetProc, clientIndex, msgType,
                     const_cast<char*>(static_cast<const char*>(payload)), payloadLen);
}

void SendResultReply(unsigned int clientIndex, NpcBufferProtocol::Op op,
                     NpcBufferProtocol::Result res, uint16_t buffKey,
                     uint8_t level, NpcBufferProtocol::Currency currency,
                     uint8_t flags, uint16_t durSec) {
    NpcBufferProtocol::ReplyHeader hdr{};
    hdr.byOp         = static_cast<uint8_t>(op);
    hdr.byResult     = static_cast<uint8_t>(res);
    hdr.wBuffKey     = buffKey;
    hdr.byLevel      = level;
    hdr.byCurrency   = static_cast<uint8_t>(currency);
    hdr.byCount      = 0;
    hdr.byFlags      = flags;
    hdr.wDurationSec = durSec;
    hdr.wReserved    = 0;
    SendRawReply(clientIndex, &hdr, static_cast<uint16_t>(sizeof(hdr)));
}

void* LookupEffectRecord(uint8_t effectCode, uint16_t effectIndex) {
    if (!fnGetRecord || effectCode > NpcBufferProtocol::EffectCodeClassSkill) return nullptr;
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return nullptr;
    void* pTbl = reinterpret_cast<void*>(
        base + RVA::EffectRecordTables + static_cast<uintptr_t>(effectCode) * RVA::RecordDataStride);
    void* pRec = fnGetRecord(pTbl, static_cast<int>(effectIndex));
    if (!pRec || IsBadReadPtr(pRec, 0x480)) return nullptr;
    return pRec;
}

bool ReadEffectMetadata(uint8_t effectCode, uint16_t effectIndex, uint8_t level,
                        uint16_t& outDurSec, uint8_t& outUsableRaceMask) {
    outDurSec = 0;
    outUsableRaceMask = 0;
    if (!NpcBufferProtocol::IsValidBuffLevel(level)) return false;
    void* pRec = LookupEffectRecord(effectCode, effectIndex);
    if (!pRec) return false;

    const auto* bytes = static_cast<const uint8_t*>(pRec);
    const bool isForce = (effectCode == NpcBufferProtocol::EffectCodeForce);
    const uintptr_t contTypeOff = isForce ? kOffForceContEffectType : kOffSkillContEffectType;
    const uintptr_t contSecOff  = isForce ? kOffForceContEffectSec  : kOffSkillContEffectSec;

    const int32_t contType = *reinterpret_cast<const int32_t*>(bytes + contTypeOff);
    if (contType != 1) {
        return false; // Only beneficial continuous effects (Help == 1) are allowed
    }

    const int32_t rawDur = *reinterpret_cast<const int32_t*>(
        bytes + contSecOff + static_cast<uintptr_t>(level - 1) * sizeof(int32_t));
    if (rawDur <= 0) {
        return false;
    }
    outDurSec = static_cast<uint16_t>((rawDur > 65535) ? 65535 : rawDur);
    outUsableRaceMask = Detail::ParseUsableRaceMask(
        reinterpret_cast<const char*>(bytes + kOffFldUsableRace));
    return true;
}

bool IsPlayerPremium(void* pPlayer) {
    if (!pPlayer) return false;
    if (fnIsApplyPcbangPrimium && fnIsApplyPcbangPrimium(pPlayer) != 0) return true;
    if (fnGetBillingType && fnGetBillingType(pPlayer) > 0) return true;
    return false;
}

uint8_t GetPlayerRaceGroup(void* pPlayer) {
    if (!pPlayer || !fnGetRaceCode) return 0xFF;
    void* pParam = static_cast<uint8_t*>(pPlayer) + kOffPlayerParam;
    const uint8_t raceSex = fnGetRaceCode(pParam);
    return (raceSex <= 4) ? static_cast<uint8_t>(raceSex / 2) : 0xFF;
}

uint8_t BuildReplyFlags(const Detail::PolicySnapshot& policy, void* pPlayer) {
    uint8_t flags = 0;
    if (policy.requirePremium)    flags |= NpcBufferProtocol::RepFlagPremiumReq;
    if (policy.chargeEnabled)     flags |= NpcBufferProtocol::RepFlagCharged;
    if (policy.allowSlashCommand) flags |= NpcBufferProtocol::RepFlagSlashTest;
    if (IsPlayerPremium(pPlayer)) flags |= NpcBufferProtocol::RepFlagIsPremium;
    return flags;
}

NpcBufferProtocol::Result ValidateNpcTarget(const Detail::PolicySnapshot& policy,
                                            void* pPlayer,
                                            const NpcBufferProtocol::RequestPacket& req) {
    // Portable / GM slash-command bypass (/buffer or %npcbuff open).
    // Real NPC button clicks always provide a non-zero dwNpcSerial (and byFlags == 0),
    // so they still enforce full g_NPC lookup, map/layer, distance, and StoreList class-156 validation.
    const bool isPortableOrSlash =
        ((req.byFlags & NpcBufferProtocol::ReqFlagGmTestMode) != 0) ||
        (req.wNpcIndex == NpcBufferProtocol::UnknownNpcIndex && req.dwNpcSerial == 0);
    if (isPortableOrSlash) {
        const uint8_t userDgr = *(static_cast<const uint8_t*>(pPlayer) + kOffPlayerUserDgr);
        if (userDgr >= policy.minGmGrade) {
            return NpcBufferProtocol::Result::Ok;
        }
        if (policy.allowSlashCommand && !policy.requireGmForSlash) {
            return NpcBufferProtocol::Result::Ok;
        }
        return NpcBufferProtocol::Result::NpcInvalid;
    }

    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return NpcBufferProtocol::Result::NpcInvalid;
    auto* npcBase = *reinterpret_cast<uint8_t**>(base + kRvaGNpc);
    if (!npcBase || IsBadReadPtr(npcBase, kMerchantStride)) {
        return NpcBufferProtocol::Result::NpcInvalid;
    }

    uint8_t* pNpc = nullptr;
    if (req.wNpcIndex < kMaxNpcs) {
        uint8_t* cand = npcBase + static_cast<uintptr_t>(req.wNpcIndex) * kMerchantStride;
        if (!IsBadReadPtr(cand, kMerchantStride) &&
            *(cand + kOffObjLive) != 0 &&
            *reinterpret_cast<const uint32_t*>(cand + kOffObjSerial) == req.dwNpcSerial) {
            pNpc = cand;
        }
    }
    if (!pNpc && req.dwNpcSerial != 0) {
        for (size_t i = 0; i < kMaxNpcs; ++i) {
            uint8_t* cand = npcBase + i * kMerchantStride;
            if (IsBadReadPtr(cand, kMerchantStride)) break;
            if (*(cand + kOffObjLive) != 0 &&
                *reinterpret_cast<const uint32_t*>(cand + kOffObjSerial) == req.dwNpcSerial) {
                pNpc = cand;
                break;
            }
        }
    }
    if (!pNpc) {
        return NpcBufferProtocol::Result::NpcInvalid;
    }

    // Map & layer equality
    const auto* pPlayerBytes = static_cast<const uint8_t*>(pPlayer);
    void* const playerMap = *reinterpret_cast<void* const*>(pPlayerBytes + kOffObjCurMap);
    void* const npcMap    = *reinterpret_cast<void* const*>(pNpc + kOffObjCurMap);
    const uint16_t playerLayer = *reinterpret_cast<const uint16_t*>(pPlayerBytes + kOffObjMapLayer);
    const uint16_t npcLayer    = *reinterpret_cast<const uint16_t*>(pNpc + kOffObjMapLayer);
    if (!playerMap || playerMap != npcMap || playerLayer != npcLayer) {
        return NpcBufferProtocol::Result::OutOfRange;
    }

    // 3D Euclidean distance check (XZ/XYZ consistent with GetSqrt)
    const auto* pPos = reinterpret_cast<const float*>(pPlayerBytes + kOffObjCurPos);
    const auto* nPos = reinterpret_cast<const float*>(pNpc + kOffObjCurPos);
    const float dx = pPos[0] - nPos[0];
    const float dz = pPos[2] - nPos[2];
    const float dist = std::sqrt(dx * dx + dz * dz);
    if (dist > policy.maxDistance) {
        return NpcBufferProtocol::Result::OutOfRange;
    }

    // Authenticate NPC via StoreList m_nNpc_Class[10] containing configured ButtonID (156)
    void* pItemStore = *reinterpret_cast<void**>(pNpc + kOffMerchantItemStore);
    if (!pItemStore || IsBadReadPtr(pItemStore, 0x30)) {
        return NpcBufferProtocol::Result::NpcInvalid;
    }
    const auto* pStoreRec = *reinterpret_cast<const uint8_t* const*>(
        static_cast<const uint8_t*>(pItemStore) + kOffStoreRec);
    if (!pStoreRec || IsBadReadPtr(pStoreRec, kOffStoreNpcClass + 10 * sizeof(int32_t))) {
        return NpcBufferProtocol::Result::NpcInvalid;
    }

    if (policy.requireNpcClass) {
        const auto* classes = reinterpret_cast<const int32_t*>(pStoreRec + kOffStoreNpcClass);
        bool hasClass = false;
        for (int i = 0; i < 10; ++i) {
            if (classes[i] == static_cast<int32_t>(policy.buttonId)) {
                hasClass = true;
                break;
            }
        }
        if (!hasClass) {
            return NpcBufferProtocol::Result::NpcInvalid;
        }
    }

    if (!policy.npcCodes.empty()) {
        char codeBuf[65] = {};
        std::memcpy(codeBuf, pStoreRec + kOffStoreNpcCode, 64);
        if (policy.npcCodes.find(codeBuf) == policy.npcCodes.end()) {
            return NpcBufferProtocol::Result::NpcInvalid;
        }
    }

    return NpcBufferProtocol::Result::Ok;
}

void SendCatalogSnapshot(unsigned int clientIndex, void* pPlayer,
                         const Detail::PolicySnapshot& policy) {
    const uint8_t playerRace = GetPlayerRaceGroup(pPlayer);
    const uint8_t raceBit    = NpcBufferProtocol::RaceToBit(playerRace);
    const uint8_t replyFlags = BuildReplyFlags(policy, pPlayer);

    uint8_t wireBuf[NpcBufferProtocol::MaxReplyPayloadBytes] = {};
    auto* hdr     = reinterpret_cast<NpcBufferProtocol::ReplyHeader*>(wireBuf);
    auto* entries = reinterpret_cast<NpcBufferProtocol::CatalogEntry*>(
        wireBuf + sizeof(NpcBufferProtocol::ReplyHeader));

    uint8_t count = 0;
    for (const auto& cfg : policy.buffs) {
        if (count >= NpcBufferProtocol::MaxCatalogEntries) break;

        uint16_t durSec = 0;
        uint8_t  datRaceMask = 0;
        if (!ReadEffectMetadata(cfg.effectCode, cfg.effectIndex, cfg.level, durSec, datRaceMask)) {
            continue;
        }

        const uint8_t effectiveRaceMask = (cfg.raceMask != 0) ? cfg.raceMask : datRaceMask;
        if (raceBit == 0 || (effectiveRaceMask & raceBit) == 0) {
            continue;
        }

        NpcBufferProtocol::CatalogEntry& out = entries[count++];
        std::memset(&out, 0, sizeof(out));
        out.wBuffKey     = NpcBufferProtocol::PackBuffKey(cfg.effectCode, cfg.effectIndex);
        out.byLevel      = cfg.level;
        out.byCurrency   = static_cast<uint8_t>(
            policy.chargeEnabled ? policy.currency : NpcBufferProtocol::Currency::Free);
        out.dwCost       = policy.chargeEnabled ? cfg.cost : 0u;
        out.wDurationSec = durSec;
        out.byRaceMask   = effectiveRaceMask;
        out.byReserved   = 0;
        strncpy_s(out.szName, sizeof(out.szName), cfg.name.c_str(), _TRUNCATE);
    }

    hdr->byOp         = static_cast<uint8_t>(NpcBufferProtocol::Op::CatalogQuery);
    hdr->byResult     = static_cast<uint8_t>(NpcBufferProtocol::Result::Ok);
    hdr->wBuffKey     = 0;
    hdr->byLevel      = policy.defaultLevel;
    hdr->byCurrency   = static_cast<uint8_t>(
        policy.chargeEnabled ? policy.currency : NpcBufferProtocol::Currency::Free);
    hdr->byCount      = count;
    hdr->byFlags      = replyFlags;
    hdr->wDurationSec = 0;
    hdr->wReserved    = 0;

    const uint16_t totalLen = static_cast<uint16_t>(
        sizeof(NpcBufferProtocol::ReplyHeader) +
        static_cast<size_t>(count) * sizeof(NpcBufferProtocol::CatalogEntry));
    SendRawReply(clientIndex, wireBuf, totalLen);
}

void HandleBuyBuff(unsigned int clientIndex, void* pPlayer,
                   const Detail::PolicySnapshot& policy,
                   const NpcBufferProtocol::RequestPacket& req) {
    using namespace NpcBufferProtocol;
    const uint8_t replyFlags = BuildReplyFlags(policy, pPlayer);
    const Currency activeCurrency = policy.chargeEnabled ? policy.currency : Currency::Free;

    // 1. Combat gate
    if (policy.blockInCombat) {
        const uint8_t battleMode = *(static_cast<const uint8_t*>(pPlayer) + kOffPlayerBattleMode);
        if (battleMode != 0) {
            SendResultReply(clientIndex, Op::BuyBuff, Result::InCombat,
                            req.wBuffKey, req.byLevel, activeCurrency, replyFlags, 0);
            return;
        }
    }

    // 2. Premium & MinLevel access gates
    if (policy.requirePremium && !IsPlayerPremium(pPlayer)) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::NotPremium,
                        req.wBuffKey, req.byLevel, activeCurrency, replyFlags, 0);
        return;
    }
    const int playerLevel = fnGetLevel ? fnGetLevel(pPlayer) : 0;
    if (playerLevel < policy.minLevel) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::LevelOrGradeTooLow,
                        req.wBuffKey, req.byLevel, activeCurrency, replyFlags, 0);
        return;
    }

    // 3. Look up authoritative buff entry in server catalog
    const Detail::BuffEntry* entry = Detail::FindBuffByKey(policy.buffs, req.wBuffKey);
    if (!entry) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::BuffInvalid,
                        req.wBuffKey, req.byLevel, activeCurrency, replyFlags, 0);
        return;
    }

    // 4. Validate requested mastery level (must be 0 or match entry, always clamped 1..7)
    const uint8_t appliedLv = entry->level;
    if (req.byLevel != 0 && (!IsValidBuffLevel(req.byLevel) || req.byLevel != appliedLv)) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::BadLevel,
                        req.wBuffKey, req.byLevel, activeCurrency, replyFlags, 0);
        return;
    }

    // 5. Dynamic duration & effect type validation from Force.dat / Skill.dat / ClassSkill.dat
    uint16_t durSec = 0;
    uint8_t  datRaceMask = 0;
    if (!ReadEffectMetadata(entry->effectCode, entry->effectIndex, appliedLv, durSec, datRaceMask)) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::BuffInvalid,
                        req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
        return;
    }

    // 6. Race authority validation (blocks cross-race packet spoofing)
    const uint8_t playerRace = GetPlayerRaceGroup(pPlayer);
    const uint8_t raceBit    = RaceToBit(playerRace);
    const uint8_t effectiveRaceMask = (entry->raceMask != 0) ? entry->raceMask : datRaceMask;
    if (raceBit == 0 || (effectiveRaceMask & raceBit) == 0) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::RaceMismatch,
                        req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
        return;
    }

    // 7. Pre-check currency availability before invoking InsertSFContEffect
    const uint32_t cost = policy.chargeEnabled ? entry->cost : 0u;
    void* const pParam = static_cast<uint8_t*>(pPlayer) + kOffPlayerParam;
    void* const pPvpView = static_cast<uint8_t*>(pPlayer) + kOffPlayerPvpOrderView;

    if (cost > 0) {
        switch (activeCurrency) {
            case Currency::Free:
                break;
            case Currency::Race:
                if (!fnGetDalant || !fnSubDalant || fnGetDalant(pParam) < cost) {
                    SendResultReply(clientIndex, Op::BuyBuff, Result::InsufficientFunds,
                                    req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
                    return;
                }
                break;
            case Currency::Gold:
                if (!fnGetGold || !fnSubGold || fnGetGold(pParam) < cost) {
                    SendResultReply(clientIndex, Op::BuyBuff, Result::InsufficientFunds,
                                    req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
                    return;
                }
                break;
            case Currency::PvpCash: {
                // ZoneServer AlterPvPCashBag silently no-ops unless Lv > 39 && class grade >= 1.
                const auto* pClassData = *reinterpret_cast<const uint8_t* const*>(
                    static_cast<const uint8_t*>(pPlayer) + kOffPlayerClassData);
                const int32_t classGrade = (pClassData && !IsBadReadPtr(pClassData, kOffClassGrade + 4))
                    ? *reinterpret_cast<const int32_t*>(pClassData + kOffClassGrade)
                    : 0;
                if (playerLevel <= 39 || classGrade < 1) {
                    SendResultReply(clientIndex, Op::BuyBuff, Result::LevelOrGradeTooLow,
                                    req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
                    return;
                }
                if (!fnGetPvpCash || !fnAlterPvPCashBag ||
                    fnGetPvpCash(pPvpView) < static_cast<double>(cost)) {
                    SendResultReply(clientIndex, Op::BuyBuff, Result::InsufficientFunds,
                                    req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
                    return;
                }
                break;
            }
            case Currency::CashUnsupported:
            default:
                SendResultReply(clientIndex, Op::BuyBuff, Result::CurrencyUnsupported,
                                req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
                return;
        }
    }

    // 8. Insert continuous effect FIRST so a full/blocked buff bar never charges the player.
    // InsertSFContEffect (0x11A7B0) seamlessly routes through BuffExtension slots 8..15 and
    // calls SFContInsertMessage -> native [17, 10] SendMsg_AddEffect automatically.
    if (!fnInsertSFContEffect) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::InsertFailed,
                        req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
        return;
    }

    bool bUpMty = false;
    const uint8_t rc = fnInsertSFContEffect(
        pPlayer, 1, entry->effectCode, static_cast<int>(entry->effectIndex),
        durSec, appliedLv, &bUpMty, nullptr);
    if (rc != 0) {
        SendResultReply(clientIndex, Op::BuyBuff, Result::InsertFailed,
                        req.wBuffKey, appliedLv, activeCurrency, replyFlags, 0);
        return;
    }

    // 9. Deduct currency atomically & sync wallet to client
    if (cost > 0) {
        if (activeCurrency == Currency::Race) {
            fnSubDalant(pPlayer, cost);
            if (fnSendAlterMoneyInform) fnSendAlterMoneyInform(pPlayer, 0);
        } else if (activeCurrency == Currency::Gold) {
            fnSubGold(pPlayer, cost);
            if (fnSendAlterMoneyInform) fnSendAlterMoneyInform(pPlayer, 0);
        } else if (activeCurrency == Currency::PvpCash) {
            fnAlterPvPCashBag(pPlayer, -static_cast<double>(cost), 0);
        }
    }

    if (policy.logPurchases || SynaptixCore::IsDebugMode()) {
        printf("[NpcBuffer] player=%u buff=%s(code=%u idx=%u lv=%u dur=%us) cost=%u cur=%u\n",
               clientIndex, entry->name.c_str(), static_cast<unsigned>(entry->effectCode),
               static_cast<unsigned>(entry->effectIndex), static_cast<unsigned>(appliedLv),
               static_cast<unsigned>(durSec), cost, static_cast<unsigned>(activeCurrency));
    }

    SendResultReply(clientIndex, Op::BuyBuff, Result::Ok,
                    req.wBuffKey, appliedLv, activeCurrency, replyFlags, durSec);
}

void ParsePolicyFromLuaTable(lua_State* L, int cfgIdx, Detail::PolicySnapshot& out) {
    auto readBool = [&](const char* key, bool def) {
        lua_getfield(L, cfgIdx, key);
        const bool val = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : def;
        lua_pop(L, 1);
        return val;
    };
    auto readInt = [&](const char* key, int def) {
        lua_getfield(L, cfgIdx, key);
        const int val = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : def;
        lua_pop(L, 1);
        return val;
    };
    auto readFloat = [&](const char* key, float def) {
        lua_getfield(L, cfgIdx, key);
        const float val = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : def;
        lua_pop(L, 1);
        return val;
    };
    auto readStr = [&](const char* key, const char* def) -> std::string {
        lua_getfield(L, cfgIdx, key);
        std::string val = lua_isstring(L, -1) ? lua_tostring(L, -1) : def;
        lua_pop(L, 1);
        return val;
    };

    out.enabled           = readBool("Enabled", true);
    out.buttonId          = static_cast<uint32_t>(std::clamp(readInt("ButtonID", 156), 156, 255));
    out.maxDistance       = std::clamp(readFloat("MaxDistance", 60.0f), 5.0f, 500.0f);
    out.rateLimitPerSec   = std::clamp(readInt("RateLimitPerSec", 3), 1, 20);
    out.requireNpcClass   = readBool("RequireNpcClass", true);
    out.blockInCombat     = readBool("BlockInCombat", readBool("CombatCheck", true));
    out.defaultLevel      = NpcBufferProtocol::ClampBuffLevel(
        static_cast<uint8_t>(std::clamp(readInt("DefaultLevel", 6), 1, 7)));
    out.allowSlashCommand = readBool("AllowSlashCommand", readBool("AllowSlashTest", false));
    out.requireGmForSlash = readBool("RequireGmForSlash", true);
    out.minGmGrade        = static_cast<uint8_t>(std::clamp(readInt("MinGmGrade", 2), 0, 10));
    out.logPurchases      = readBool("LogPurchases", false);

    // Access sub-table (also accepts legacy flat isPremium)
    out.requirePremium = readBool("isPremium", false);
    out.minLevel       = std::clamp(readInt("MinLevel", 1), 1, 99);
    lua_getfield(L, cfgIdx, "Access");
    if (lua_istable(L, -1)) {
        const int accIdx = lua_gettop(L);
        lua_getfield(L, accIdx, "Premium");
        if (lua_isboolean(L, -1)) out.requirePremium = (lua_toboolean(L, -1) != 0);
        lua_pop(L, 1);
        lua_getfield(L, accIdx, "MinLevel");
        if (lua_isnumber(L, -1)) out.minLevel = std::clamp(static_cast<int>(lua_tonumber(L, -1)), 1, 99);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    // Charge sub-table (also accepts legacy flat isCharged / ChargeCurrency / DefaultCost)
    out.chargeEnabled = readBool("isCharged", true);
    out.currency      = Detail::ParseCurrencyMode(readStr("ChargeCurrency", "Race").c_str());
    out.defaultCost   = static_cast<uint32_t>((std::max)(0, readInt("DefaultCost", 5000)));
    lua_getfield(L, cfgIdx, "Charge");
    if (lua_istable(L, -1)) {
        const int chgIdx = lua_gettop(L);
        lua_getfield(L, chgIdx, "Enabled");
        if (lua_isboolean(L, -1)) out.chargeEnabled = (lua_toboolean(L, -1) != 0);
        lua_pop(L, 1);
        lua_getfield(L, chgIdx, "Currency");
        if (lua_isstring(L, -1)) out.currency = Detail::ParseCurrencyMode(lua_tostring(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, chgIdx, "Default");
        if (lua_isnumber(L, -1)) out.defaultCost = static_cast<uint32_t>((std::max)(0, static_cast<int>(lua_tonumber(L, -1))));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    // Optional NpcCodes whitelist
    out.npcCodes.clear();
    lua_getfield(L, cfgIdx, "NpcCodes");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_isstring(L, -2) && lua_toboolean(L, -1) != 0) {
                out.npcCodes.insert(lua_tostring(L, -2));
            } else if (lua_isstring(L, -1)) {
                out.npcCodes.insert(lua_tostring(L, -1));
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    // Buff catalog ("Buffs" or legacy "BuffList")
    out.buffs.clear();
    lua_getfield(L, cfgIdx, "Buffs");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_getfield(L, cfgIdx, "BuffList");
    }
    if (lua_istable(L, -1)) {
        const int listIdx = lua_gettop(L);
        const size_t n = lua_objlen(L, listIdx);
        for (size_t i = 1; i <= n; ++i) {
            lua_rawgeti(L, listIdx, static_cast<int>(i));
            if (lua_istable(L, -1)) {
                const int rowIdx = lua_gettop(L);
                Detail::BuffEntry item{};

                lua_getfield(L, rowIdx, "Name");
                item.name = lua_isstring(L, -1) ? lua_tostring(L, -1) : "Buff";
                lua_pop(L, 1);

                lua_getfield(L, rowIdx, "Code");
                if (!lua_isnumber(L, -1)) {
                    lua_pop(L, 1);
                    lua_getfield(L, rowIdx, "Type");
                }
                const int codeVal = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : 1;
                lua_pop(L, 1);
                item.effectCode = static_cast<uint8_t>(std::clamp(codeVal, 0, 2));

                lua_getfield(L, rowIdx, "Index");
                const int idxVal = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : -1;
                lua_pop(L, 1);

                lua_getfield(L, rowIdx, "Level");
                const int lvVal = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1))
                                                      : static_cast<int>(out.defaultLevel);
                lua_pop(L, 1);
                item.level = NpcBufferProtocol::ClampBuffLevel(
                    static_cast<uint8_t>(std::clamp(lvVal, 1, 7)));

                lua_getfield(L, rowIdx, "Cost");
                const int costVal = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1))
                                                        : static_cast<int>(out.defaultCost);
                lua_pop(L, 1);
                item.cost = static_cast<uint32_t>((std::max)(0, costVal));

                uint8_t raceMask = 0;
                lua_getfield(L, rowIdx, "Races");
                if (lua_istable(L, -1)) {
                    lua_pushnil(L);
                    while (lua_next(L, -2) != 0) {
                        if (lua_isboolean(L, -1)) {
                            // Map style: { [0]=true, [1]=false, [2]=false }
                            if (lua_toboolean(L, -1) != 0 && lua_isnumber(L, -2)) {
                                const int r = static_cast<int>(lua_tonumber(L, -2));
                                if (r >= 0 && r <= 2) raceMask |= NpcBufferProtocol::RaceToBit(static_cast<uint8_t>(r));
                            }
                        } else if (lua_isnumber(L, -1)) {
                            // Array style: { 0 } or { 0, 1 }
                            const int r = static_cast<int>(lua_tonumber(L, -1));
                            if (r >= 0 && r <= 2) raceMask |= NpcBufferProtocol::RaceToBit(static_cast<uint8_t>(r));
                        }
                        lua_pop(L, 1);
                    }
                }
                lua_pop(L, 1);
                item.raceMask = raceMask;

                if (idxVal >= 0 && idxVal <= 0x0FFF) {
                    item.effectIndex = static_cast<uint16_t>(idxVal);
                    out.buffs.push_back(std::move(item));
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    if (out.buffs.empty()) {
        out.buffs = Detail::BuildDefaultCatalog();
    }
}

} // namespace

void Install() {
    EnsureFunctionsBound();
    std::lock_guard<std::mutex> lock(g_PolicyMutex);
    if (!g_Initialized) {
        g_Policy = Detail::PolicySnapshot{};
        g_Policy.buffs = Detail::BuildDefaultCatalog();
        g_Initialized = true;
    }
    if (SynaptixCore::IsDebugMode()) {
        printf("%-20s %s\n", "[NpcBuffer]", "Server dispatcher ready on native [17,115]/[17,116].");
    }
}

bool OnClientPacket(unsigned int clientIndex, const void* pMsgHeader, void* pMsg) {
    if (!pMsgHeader) return false;
    const auto* hdr = static_cast<const WireMsgHeader*>(pMsgHeader);
    if (hdr->m_byType[0] != NpcBufferProtocol::PacketType0 ||
        hdr->m_byType[1] != NpcBufferProtocol::PacketSubRequest) {
        return false;
    }

    // Consume all [17, 115] packets so native ZoneServer never sees an unknown opcode.
    if (clientIndex >= kMaxPlayers || !pMsg ||
        hdr->m_wSize != sizeof(WireMsgHeader) + sizeof(NpcBufferProtocol::RequestPacket)) {
        return true;
    }

    EnsureFunctionsBound();

    NpcBufferProtocol::RequestPacket req{};
    std::memcpy(&req, pMsg, sizeof(req));
    if (!NpcBufferProtocol::IsValidRequestPayload(&req, sizeof(req))) {
        return true;
    }

    // Snapshot policy once per packet (no lock held across engine calls)
    Detail::PolicySnapshot policy;
    {
        std::lock_guard<std::mutex> lock(g_PolicyMutex);
        if (!g_Initialized) {
            g_Policy.buffs = Detail::BuildDefaultCatalog();
            g_Initialized = true;
        }
        policy = g_Policy;
    }

    const auto op = static_cast<NpcBufferProtocol::Op>(req.byOp);
    const auto activeCurrency = policy.chargeEnabled ? policy.currency : NpcBufferProtocol::Currency::Free;

    if (!policy.enabled) {
        SendResultReply(clientIndex, op, NpcBufferProtocol::Result::Disabled,
                        req.wBuffKey, req.byLevel, activeCurrency, 0, 0);
        return true;
    }

    // Rate limit per player slot
    if (!Detail::ConsumeRateToken(g_RateBuckets[clientIndex], GetTickCount(), policy.rateLimitPerSec)) {
        SendResultReply(clientIndex, op, NpcBufferProtocol::Result::RateLimited,
                        req.wBuffKey, req.byLevel, activeCurrency, 0, 0);
        return true;
    }

    // Resolve authoritative CPlayer pointer
    const uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return true;
    auto* pPlayer = reinterpret_cast<uint8_t*>(
        base + RVA::g_Player + static_cast<uintptr_t>(clientIndex) * kPlayerStride);
    if (IsBadReadPtr(pPlayer, kPlayerStride)) return true;

    const bool bLive   = *(pPlayer + kOffObjLive) != 0;
    const bool bOper   = *(pPlayer + kOffPlayerOper) != 0;
    const bool bCorpse = *(pPlayer + kOffObjCorpse) != 0;
    const bool bTrade  = *(pPlayer + kOffPlayerDTradeMode) != 0;
    if (!bLive || !bOper || bCorpse || bTrade) {
        SendResultReply(clientIndex, op, NpcBufferProtocol::Result::InvalidState,
                        req.wBuffKey, req.byLevel, activeCurrency,
                        BuildReplyFlags(policy, pPlayer), 0);
        return true;
    }

    // Validate NPC existence, map, distance, and store class 156 (unless authorized GM/test)
    const auto npcStatus = ValidateNpcTarget(policy, pPlayer, req);
    if (npcStatus != NpcBufferProtocol::Result::Ok) {
        SendResultReply(clientIndex, op, npcStatus, req.wBuffKey, req.byLevel,
                        activeCurrency, BuildReplyFlags(policy, pPlayer), 0);
        return true;
    }

    if (op == NpcBufferProtocol::Op::CatalogQuery) {
        SendCatalogSnapshot(clientIndex, pPlayer, policy);
    } else {
        HandleBuyBuff(clientIndex, pPlayer, policy, req);
    }
    return true;
}

bool HandleGmTestOpen(void* pPlayer) {
    if (!pPlayer) return false;
    EnsureFunctionsBound();
    const auto* pBytes = static_cast<const uint8_t*>(pPlayer);
    if (IsBadReadPtr(pBytes, kPlayerStride)) return false;

    const uint16_t clientIndex = *reinterpret_cast<const uint16_t*>(pBytes + kOffObjIndex);
    if (clientIndex >= kMaxPlayers) return false;

    Detail::PolicySnapshot policy;
    {
        std::lock_guard<std::mutex> lock(g_PolicyMutex);
        if (!g_Initialized) {
            g_Policy.buffs = Detail::BuildDefaultCatalog();
            g_Initialized = true;
        }
        policy = g_Policy;
    }

    const uint8_t userDgr = *(pBytes + kOffPlayerUserDgr);
    if (policy.requireGmForSlash && userDgr < policy.minGmGrade) {
        return false;
    }
    SendCatalogSnapshot(clientIndex, pPlayer, policy);
    return true;
}

int Lua_ApplyNpcBufferPolicy(lua_State* L) {
    std::lock_guard<std::recursive_mutex> luaLock(g_LuaMutex);
    Detail::PolicySnapshot next{};
    next.buffs = Detail::BuildDefaultCatalog();

    if (L) {
        const int top = lua_gettop(L);
        bool foundTable = false;

        lua_getglobal(L, "System_Mod_NpcBuffer");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Config");
            if (lua_istable(L, -1)) {
                ParsePolicyFromLuaTable(L, lua_gettop(L), next);
                foundTable = true;
            }
        }
        lua_settop(L, top);

        if (!foundTable) {
            lua_getglobal(L, "Mod_NpcBuffer");
            if (lua_istable(L, -1)) {
                ParsePolicyFromLuaTable(L, lua_gettop(L), next);
            }
            lua_settop(L, top);
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_PolicyMutex);
        g_Policy = std::move(next);
        g_Initialized = true;
    }

    if (SynaptixCore::IsDebugMode()) {
        std::lock_guard<std::mutex> lock(g_PolicyMutex);
        printf("[NpcBuffer] Policy synced: Enabled=%d Buffs=%zu Charged=%d Currency=%u Premium=%d Slash=%d\n",
               g_Policy.enabled ? 1 : 0, g_Policy.buffs.size(),
               g_Policy.chargeEnabled ? 1 : 0, static_cast<unsigned>(g_Policy.currency),
               g_Policy.requirePremium ? 1 : 0, g_Policy.allowSlashCommand ? 1 : 0);
    }
    return 0;
}

namespace {

bool StartsWithNoCase(const char* str, const char* prefix, size_t prefixLen) {
    if (!str || !prefix) return false;
    for (size_t i = 0; i < prefixLen; ++i) {
        char a = str[i];
        char b = prefix[i];
        if (a == '\0') return false;
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + 32);
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + 32);
        if (a != b) return false;
    }
    return true;
}

bool HasGmGrade(void* pPlayer, uint8_t minGmGrade) {
    if (!pPlayer) return true; // Server console invocation
    const auto* pBytes = static_cast<const uint8_t*>(pPlayer);
    if (IsBadReadPtr(pBytes, kPlayerStride)) return false;
    return *(pBytes + kOffPlayerUserDgr) >= minGmGrade;
}

void SendGmChat(void* pPlayer, const char* msg) {
    if (!pPlayer || !msg) return;
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    if (!base) return;
    using tSendDataChatTrans = void(__fastcall*)(void*, int, uint32_t, uint32_t, int, char*, uint32_t, void*);
    auto fnSendChat = reinterpret_cast<tSendDataChatTrans>(base + RVA::SendData_ChatTrans);
    char buf[256] = {};
    strncpy_s(buf, sizeof(buf), msg, _TRUNCATE);
    fnSendChat(pPlayer, 0, 0xFFFFFFFFu, 0xFFu, 0, buf, 0xFFu, nullptr);
}

bool IsWordBoundary(char c) {
    return c == '\0' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool DispatchGmCommand(void* pPlayer, const char* cmdLine, lua_State* L) {
    if (!cmdLine) return false;
    while (*cmdLine == ' ' || *cmdLine == '\t') ++cmdLine;
    if (*cmdLine == '%') ++cmdLine;

    const char* rest = nullptr;
    if (StartsWithNoCase(cmdLine, "npcbuffer", 9) && IsWordBoundary(cmdLine[9])) {
        rest = cmdLine + 9;
    } else if (StartsWithNoCase(cmdLine, "npcbuff", 7) && IsWordBoundary(cmdLine[7])) {
        rest = cmdLine + 7;
    } else {
        return false;
    }

    Detail::PolicySnapshot policy;
    {
        std::lock_guard<std::mutex> lock(g_PolicyMutex);
        if (!g_Initialized) {
            g_Policy.buffs = Detail::BuildDefaultCatalog();
            g_Initialized = true;
        }
        policy = g_Policy;
    }

    if (!HasGmGrade(pPlayer, policy.minGmGrade)) {
        SendGmChat(pPlayer, "npcbuff >> ERROR (authority)");
        return true; // Matched %npcbuff, denied due to insufficient GM grade
    }

    while (*rest == ' ' || *rest == '\t') ++rest;

    if (StartsWithNoCase(rest, "reload", 6) && IsWordBoundary(rest[6])) {
        Lua_ApplyNpcBufferPolicy(L ? L : L_Main);
        Detail::PolicySnapshot updated;
        {
            std::lock_guard<std::mutex> lock(g_PolicyMutex);
            updated = g_Policy;
        }
        char msg[224] = {};
        std::snprintf(msg, sizeof(msg),
                      "npcbuff >> OK (reloaded: enabled=%d buffs=%zu slash=%d gmSlash=%d)",
                      updated.enabled ? 1 : 0, updated.buffs.size(),
                      updated.allowSlashCommand ? 1 : 0, updated.requireGmForSlash ? 1 : 0);
        SendGmChat(pPlayer, msg);
        printf("[NpcBuffer] Policy reloaded via %%npcbuff.\n");
        return true;
    }

    if ((StartsWithNoCase(rest, "status", 6) && IsWordBoundary(rest[6])) ||
        (StartsWithNoCase(rest, "info", 4) && IsWordBoundary(rest[4]))) {
        char msg[240] = {};
        std::snprintf(msg, sizeof(msg),
                      "npcbuff >> enabled=%d buffs=%zu charged=%d cur=%u prem=%d dist=%.0f slash=%d gmSlash=%d minGm=%u",
                      policy.enabled ? 1 : 0, policy.buffs.size(),
                      policy.chargeEnabled ? 1 : 0, static_cast<unsigned>(policy.currency),
                      policy.requirePremium ? 1 : 0, policy.maxDistance,
                      policy.allowSlashCommand ? 1 : 0, policy.requireGmForSlash ? 1 : 0,
                      static_cast<unsigned>(policy.minGmGrade));
        SendGmChat(pPlayer, msg);
        printf("[NpcBuffer] Status: Enabled=%d Buffs=%zu Charged=%d Currency=%u Premium=%d MaxDist=%.1f Slash=%d\n",
               policy.enabled ? 1 : 0, policy.buffs.size(),
               policy.chargeEnabled ? 1 : 0, static_cast<unsigned>(policy.currency),
               policy.requirePremium ? 1 : 0, policy.maxDistance,
               policy.allowSlashCommand ? 1 : 0);
        return true;
    }

    if (*rest == '\0' || (StartsWithNoCase(rest, "open", 4) && IsWordBoundary(rest[4]))) {
        if (pPlayer) {
            const bool opened = HandleGmTestOpen(pPlayer);
            SendGmChat(pPlayer, opened ? "npcbuff >> OK (catalog pushed)" : "npcbuff >> ERROR (open failed)");
        }
        return true;
    }

    SendGmChat(pPlayer, "npcbuff >> usage: %npcbuff [status|reload|open]");
    return true;
}

} // namespace

bool HandleGmCommand(void* pPlayer, const char* cmdLine) {
    return DispatchGmCommand(pPlayer, cmdLine, L_Main);
}

int Lua_NpcBufferCommand(lua_State* L) {
    if (!L) {
        lua_pushboolean(L, 0);
        return 1;
    }
    SynaptixPlayer* luaPlayer = SynaptixPlayer::Check(L, 1);
    const char* msg = lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;
    if (!luaPlayer || !luaPlayer->m_pPlayer || !msg) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const bool handled = DispatchGmCommand(luaPlayer->m_pPlayer, msg, L);
    lua_pushboolean(L, handled ? 1 : 0);
    return 1;
}

} // namespace NpcBuffer
} // namespace Mods
