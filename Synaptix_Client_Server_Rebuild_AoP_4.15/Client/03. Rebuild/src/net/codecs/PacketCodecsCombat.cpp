#include "net/codecs/CodecsCombat.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"
#include "protocol/Protocol.h"
#include "protocol/StatUncapProtocol.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
#pragma pack(push, 1)
struct RecoverZoclVanilla
{
    std::uint16_t hp{};
    std::uint16_t fp{};
    std::uint16_t st{};
    std::uint16_t dp{};
};
static_assert(sizeof(RecoverZoclVanilla) == 8);

struct MaxHfspZoclVanilla
{
    std::uint16_t maxHp{};
    std::uint16_t maxFp{};
    std::uint16_t maxSt{};
};
static_assert(sizeof(MaxHfspZoclVanilla) == 6);

struct MaxDpZoclVanilla
{
    std::uint16_t maxDp{};
};
static_assert(sizeof(MaxDpZoclVanilla) == 2);

struct AttackDamListVanilla
{
    std::uint8_t dstId{};
    std::uint32_t dstSerial{};
    std::uint16_t damage{};
    std::uint8_t active{};
    std::uint16_t activeDamage{};
};
static_assert(sizeof(AttackDamListVanilla) == 10);
#pragma pack(pop)
} // namespace

core::Result<RecoverVitals> DecodeRecover(std::span<const std::uint8_t> payload, WireMode mode)
{
    if (mode == WireMode::StatUncap)
    {
        const auto wireRes = ReadExactStruct<_recover_zocl_32>(payload, "Recover[StatUncap]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        return RecoverVitals{wireRes.Value().dwHP, wireRes.Value().dwFP, wireRes.Value().dwST, wireRes.Value().dwDP};
    }
    const auto wireRes = ReadExactStruct<RecoverZoclVanilla>(payload, "Recover[Vanilla]");
    if (!wireRes)
    {
        return wireRes.GetError();
    }
    return RecoverVitals{wireRes.Value().hp, wireRes.Value().fp, wireRes.Value().st, wireRes.Value().dp};
}

core::Result<MaxHfspVitals> DecodeMaxHfsp(std::span<const std::uint8_t> payload, WireMode mode)
{
    if (mode == WireMode::StatUncap)
    {
        const auto wireRes = ReadExactStruct<_max_hfsp_zocl_32>(payload, "MaxHFSP[StatUncap]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        return MaxHfspVitals{wireRes.Value().dwMaxHP, wireRes.Value().dwMaxFP, wireRes.Value().dwMaxST};
    }
    const auto wireRes = ReadExactStruct<MaxHfspZoclVanilla>(payload, "MaxHFSP[Vanilla]");
    if (!wireRes)
    {
        return wireRes.GetError();
    }
    return MaxHfspVitals{wireRes.Value().maxHp, wireRes.Value().maxFp, wireRes.Value().maxSt};
}

core::Result<std::uint32_t> DecodeAlterHp(std::span<const std::uint8_t> payload, WireMode mode)
{
    if (mode == WireMode::StatUncap)
    {
        const auto wireRes = ReadExactStruct<_alter_hp_inform_zocl_32>(payload, "AlterHP[StatUncap]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        return wireRes.Value().dwHP;
    }
    const auto wireRes = ReadExactStruct<wire::AlterHpInformZocl>(payload, "AlterHP[Vanilla]");
    if (!wireRes)
    {
        return wireRes.GetError();
    }
    return static_cast<std::uint32_t>(wireRes.Value().hp);
}

core::Result<std::uint32_t> DecodeAlterSp(std::span<const std::uint8_t> payload, WireMode mode)
{
    if (mode == WireMode::StatUncap)
    {
        const auto wireRes = ReadExactStruct<_alter_sp_inform_zocl_32>(payload, "AlterSP[StatUncap]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        return wireRes.Value().dwNewSP;
    }
    const auto wireRes = ReadExactStruct<wire::AlterSpInformZocl>(payload, "AlterSP[Vanilla]");
    if (!wireRes)
    {
        return wireRes.GetError();
    }
    return static_cast<std::uint32_t>(wireRes.Value().newSp);
}

core::Result<std::uint32_t> DecodeMaxDp(std::span<const std::uint8_t> payload, WireMode mode)
{
    if (mode == WireMode::StatUncap)
    {
        const auto wireRes = ReadExactStruct<_max_dp_zocl_32>(payload, "MaxDP[StatUncap]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        return wireRes.Value().dwMaxDP;
    }
    const auto wireRes = ReadExactStruct<MaxDpZoclVanilla>(payload, "MaxDP[Vanilla]");
    if (!wireRes)
    {
        return wireRes.GetError();
    }
    return static_cast<std::uint32_t>(wireRes.Value().maxDp);
}

namespace detail
{
core::Result<void> DecodeAttackDamageList(core::ByteReader& reader, std::uint8_t listNum, WireMode mode,
                                          const char* tag, std::vector<AttackDamageEntry>& out)
{
    if (listNum > kMaxAttackTargets)
    {
        return core::MakeError(std::format("{}: byListNum={} exceeds limit {}", tag, listNum, kMaxAttackTargets));
    }
    if (listNum == 0)
    {
        return {};
    }

    const std::size_t uncapBytes = static_cast<std::size_t>(listNum) * sizeof(_attack_dam_list_t_32);
    const std::size_t vanillaBytes = static_cast<std::size_t>(listNum) * sizeof(AttackDamListVanilla);

    bool useUncap = (mode == WireMode::StatUncap);
    if (useUncap && reader.Remaining() == vanillaBytes)
    {
        useUncap = false;
    }
    else if (!useUncap && reader.Remaining() == uncapBytes)
    {
        useUncap = true;
    }

    const std::size_t entrySize = useUncap ? sizeof(_attack_dam_list_t_32) : sizeof(AttackDamListVanilla);
    const std::size_t needed = static_cast<std::size_t>(listNum) * entrySize;
    if (reader.Remaining() < needed)
    {
        return core::MakeError(
            std::format("{}: truncated list (need {} bytes for {} targets, have {})", tag, needed, listNum,
                        reader.Remaining()));
    }

    out.reserve(listNum);
    for (std::uint8_t i = 0; i < listNum; ++i)
    {
        if (useUncap)
        {
            _attack_dam_list_t_32 entry{};
            if (!reader.Read(entry))
            {
                return core::MakeError(std::format("{}[StatUncap]: element read failed", tag));
            }
            out.push_back(AttackDamageEntry{entry.byDstID, entry.dwDstSerial, entry.dwDamage,
                                            entry.bActive != 0, entry.dwActiveDamage});
        }
        else
        {
            AttackDamListVanilla entry{};
            if (!reader.Read(entry))
            {
                return core::MakeError(std::format("{}[Vanilla]: element read failed", tag));
            }
            out.push_back(AttackDamageEntry{entry.dstId, entry.dstSerial, entry.damage,
                                            entry.active != 0, entry.activeDamage});
        }
    }
    return {};
}
} // namespace detail

core::Result<AttackGenResult> DecodeAttackGenResult(std::span<const std::uint8_t> payload, WireMode mode)
{
    core::ByteReader reader(payload);
    _attack_gen_result_zocl_header_32 hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("AttackGenResult: truncated header ({} bytes)", payload.size()));
    }

    AttackGenResult result;
    result.attackerId = hdr.byAtterID;
    result.attackerSerial = hdr.dwAtterSerial;
    result.attackPart = hdr.byAttackPart;
    result.bulletIndex = hdr.wBulletIndex;
    result.critical = hdr.bCritical != 0;
    result.wpActive = hdr.bWPActive != 0;

    if (const auto listRes = DecodeAttackDamageList(reader, hdr.byListNum, mode, "AttackGenResult", result.damages);
        !listRes)
    {
        return listRes.GetError();
    }
    return result;
}

core::Result<AttackSkillResult> DecodeAttackSkillResult(std::span<const std::uint8_t> payload, WireMode mode)
{
    core::ByteReader reader(payload);
    _attack_skill_result_zocl_header_32 hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("AttackSkillResult: truncated header ({} bytes)", payload.size()));
    }

    AttackSkillResult result;
    result.attackerId = hdr.byAtterID;
    result.attackerSerial = hdr.dwAtterSerial;
    result.effectCode = hdr.byEffectCode;
    result.skillIndex = hdr.wSkillIndex;
    result.skillLevel = hdr.bySkillLv;
    result.attackPart = hdr.byAttackPart;
    result.bulletIndex = hdr.wBulletIndex;
    result.critical = hdr.bCritical != 0;
    result.targetX = static_cast<float>(hdr.zAttackPos[0]);
    result.targetZ = static_cast<float>(hdr.zAttackPos[1]);
    result.wpActive = hdr.bWPActive != 0;

    if (const auto listRes = DecodeAttackDamageList(reader, hdr.byListNum, mode, "AttackSkillResult", result.damages);
        !listRes)
    {
        return listRes.GetError();
    }
    return result;
}

core::Result<AttackForceResult> DecodeAttackForceResult(std::span<const std::uint8_t> payload, WireMode mode)
{
    core::ByteReader reader(payload);
    _attack_force_result_zocl_header_32 hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("AttackForceResult: truncated header ({} bytes)", payload.size()));
    }

    AttackForceResult result;
    result.attackerId = hdr.byAtterID;
    result.attackerSerial = hdr.dwAtterSerial;
    result.forceIndex = hdr.byForceIndex;
    result.forceLevel = hdr.byForceLv;
    result.areaX = static_cast<float>(hdr.zAreaPos[0]);
    result.areaZ = static_cast<float>(hdr.zAreaPos[1]);
    result.attackPart = hdr.byAttackPart;
    result.critical = hdr.bCritical != 0;
    result.wpActive = hdr.bWPActive != 0;

    if (const auto listRes = DecodeAttackDamageList(reader, hdr.byListNum, mode, "AttackForceResult", result.damages);
        !listRes)
    {
        return listRes.GetError();
    }
    return result;
}

std::vector<std::uint8_t> EncodeAttackGenRequest(const AttackGenRequest& req)
{
    wire::AttackGenRequestClzo w{};
    w.dstId = req.dstId;
    w.dstIndex = req.dstIndex;
    w.attPart = req.attPart;
    w.bulletSerial = req.bulletSerial;
    w.effBtSerial = req.effBtSerial;
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeAttackSkillRequest(const AttackSkillRequest& req)
{
    wire::AttackSkillRequestClzo w{};
    w.dstId = req.dstId;
    w.dstIndex = req.dstIndex;
    w.skillIndex = req.skillIndex;
    w.bulletSerial = req.bulletSerial;
    w.consumeSerial = req.consumeSerial;
    w.tar[0] = ClampInt16(req.targetPos.x);
    w.tar[1] = ClampInt16(req.targetPos.z);
    w.castPos[0] = ClampCastUint16(req.castPos.x);
    w.castPos[1] = ClampCastUint16(req.castPos.y);
    w.castPos[2] = ClampCastUint16(req.castPos.z);
    w.effBtSerial = req.effBtSerial;
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeAttackForceRequest(const AttackForceRequest& req)
{
    wire::AttackForceRequestClzo w{};
    w.dstId = req.dstId;
    w.dstIndex = req.dstIndex;
    w.areaPos[0] = ClampInt16(req.areaPos.x);
    w.areaPos[1] = ClampInt16(req.areaPos.z);
    w.forceSerial = req.forceSerial;
    w.castPos[0] = ClampCastUint16(req.castPos.x);
    w.castPos[1] = ClampCastUint16(req.castPos.y);
    w.castPos[2] = ClampCastUint16(req.castPos.z);
    w.effBtSerial = req.effBtSerial;
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeAttackUnitRequest(const AttackUnitRequest& req)
{
    wire::AttackUnitRequestClzo w{};
    w.dstId = req.dstId;
    w.dstIndex = req.dstIndex;
    w.weaponPart = req.weaponPart;
    return PackStructBytes(w);
}

core::Result<ActorDieEvent> DecodePlayerDie(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerDieZocl>(payload, "PlayerDie");
    if (!w)
    {
        return w.GetError();
    }
    return ActorDieEvent{w.Value().index, w.Value().serial};
}

core::Result<BuffStateEvent> DecodeAssistInsert(std::span<const std::uint8_t> payload, std::uint32_t localSerial)
{
    const auto w = ReadExactStruct<wire::AssistInsertZocl>(payload, "AssistInsert");
    if (!w)
    {
        return w.GetError();
    }
    return BuffStateEvent{true, w.Value().effectCode, w.Value().effectIndex, w.Value().leftTimeSec, localSerial};
}

core::Result<BuffStateEvent> DecodeAssistDelete(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::AssistDeleteZocl>(payload, "AssistDelete");
    if (!w)
    {
        return w.GetError();
    }
    return BuffStateEvent{false, 0, w.Value().effectIndex, 0, w.Value().dstSerial};
}

std::vector<std::uint8_t> EncodeSiegeEnterRequest(std::int16_t kitSerial)
{
    return PackStructBytes(kitSerial);
}

core::Result<AttackGenResult> DecodeAttackSelfDestructResult(std::span<const std::uint8_t> payload, WireMode mode)
{
    core::ByteReader reader(payload);
    _attack_selfdestruct_result_zocl_header_32 hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(
            std::format("AttackSelfDestructResult: truncated header ({} bytes)", payload.size()));
    }
    AttackGenResult result;
    result.attackerId = hdr.byAtterID;
    result.attackerSerial = hdr.dwAtterSerial;
    result.attackPart = hdr.byAttackPart;
    result.bulletIndex = hdr.wBulletIndex;
    result.critical = hdr.bCritical != 0;
    if (const auto listRes =
            DecodeAttackDamageList(reader, hdr.byListNum, mode, "AttackSelfDestructResult", result.damages);
        !listRes)
    {
        return listRes.GetError();
    }
    return result;
}

std::vector<std::uint8_t> EncodeEffectCancelRequest(std::uint8_t contType, std::uint16_t effectCode,
                                                    std::uint32_t rawCode)
{
    _effect_cancel_request_zocl w{};
    w.byContType = contType;
    w.byReserved = 0;
    w.wEffectCode = effectCode;
    w.dwRawCode = rawCode;
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeSiegeExitRequest()
{
    return std::vector<std::uint8_t>{0};
}

core::Result<SiegeEvent> DecodeSiegePacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    SiegeEvent ev{};
    switch (subType)
    {
    case wire::kSubSiegeEnterRes:
    case wire::kSubSiegeExitRes:
    {
        const auto err = ReadSingleByte(payload, "SiegeModeRes");
        if (!err)
        {
            return err.GetError();
        }
        ev.action =
            (subType == wire::kSubSiegeEnterRes) ? SiegeEvent::Action::EnterResult : SiegeEvent::Action::ExitResult;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubSiegeOtherEnterZocl:
    {
        const auto w = ReadExactStruct<wire::SiegeOtherEnterZocl>(payload, "SiegeOtherEnter[28,3]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = SiegeEvent::Action::OtherEnter;
        ev.serial = w.Value().serial;
        ev.siegeState = w.Value().state;
        ev.itemIndex = w.Value().itemIndex;
        return ev;
    }

    case wire::kSubSiegeOtherExitZocl:
    {
        const auto w = ReadExactStruct<wire::SiegeOtherExitZocl>(payload, "SiegeOtherExit[28,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = SiegeEvent::Action::OtherExit;
        ev.serial = w.Value().serial;
        ev.itemIndex = w.Value().itemIndex;
        return ev;
    }

    default:
        return core::MakeError(std::format("Siege: unsupported subType {}", subType));
    }
}

std::vector<std::uint8_t> EncodeEventClassRefineRequest(std::int16_t classIdx, std::uint8_t selectIdx)
{
    return PackStructBytes(wire::EventClassRefineReqClzo{classIdx, selectIdx});
}

std::vector<std::uint8_t> EncodeEventSelectRewardRequest(std::uint32_t itemIdx, const std::array<std::uint8_t, 5>& parts)
{
    wire::EventSelectRewardReqClzo w{};
    w.itemIdx = itemIdx;
    for (std::size_t i = 0; i < 5u; ++i)
    {
        w.parts[i] = parts[i];
    }
    return PackStructBytes(w);
}

core::Result<WorldEffectEvent> DecodeWorldEffectPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    WorldEffectEvent ev{};
    ev.subType = subType;
    switch (subType)
    {
    case 5:
        ev.action = WorldEffectEvent::Action::ClassRefinePrompt;
        return ev;

    case 7:
    case 17:
    case 25:
    case 34:
    {
        const auto b = ReadSingleByte(payload, "WorldEffectByte");
        if (!b)
        {
            return b.GetError();
        }
        ev.errOrReason = b.Value();
        ev.action = (subType == 7)  ? WorldEffectEvent::Action::ClassRefineResult
                  : (subType == 17) ? WorldEffectEvent::Action::MaxDegree
                  : (subType == 25) ? WorldEffectEvent::Action::ClientFlagNotice
                                    : WorldEffectEvent::Action::StatusNotice;
        return ev;
    }

    case 8:
    case 32:
    {
        const auto val = ReadExactStruct<std::uint32_t>(payload, "WorldEffectDword");
        if (!val)
        {
            return val.GetError();
        }
        if (subType == 8)
        {
            ev.action = WorldEffectEvent::Action::OtherClassRefine;
            ev.serial = val.Value();
        }
        else
        {
            ev.action = WorldEffectEvent::Action::EventTimer;
            ev.value0 = val.Value();
        }
        return ev;
    }

    case 9:
    {
        const auto w = ReadExactStruct<wire::EventRewardItemZocl>(payload, "EventRewardItem[11,9]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::RewardItem;
        ev.errOrReason = w.Value().reason;
        ev.flags[0] = w.Value().tableCode;
        ev.flags[1] = w.Value().subFlag;
        ev.itemIndex = w.Value().recIndex;
        ev.itemSerial = w.Value().itemSerial;
        ev.value0 = w.Value().dur;
        ev.value1 = w.Value().dur2;
        ev.value2 = w.Value().lv;
        ev.serial = w.Value().itemTime;
        return ev;
    }

    case 10:
    case 15:
    {
        const auto d = ReadExactStruct<double>(payload, "WorldEffectDouble");
        if (!d)
        {
            return d.GetError();
        }
        ev.action = (subType == 10) ? WorldEffectEvent::Action::PvpPointSet : WorldEffectEvent::Action::AlterPvpCash;
        ev.doubleValue = d.Value();
        return ev;
    }

    case 11:
    {
        const auto w = ReadExactStruct<wire::EventPvpDeltaZocl>(payload, "EventPvpDelta[11,11]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::PvpPointDelta;
        ev.doubleValue = w.Value().pvpPt;
        ev.errOrReason = w.Value().reason;
        return ev;
    }

    case 13:
    case 30:
    {
        const auto f = ReadExactStruct<float>(payload, "WorldEffectFloat");
        if (!f)
        {
            return f.GetError();
        }
        ev.action = (subType == 13) ? WorldEffectEvent::Action::AlterFp : WorldEffectEvent::Action::BonusRate;
        ev.floatValue = f.Value();
        return ev;
    }

    case 18:
    {
        const auto v = ReadExactStruct<std::uint16_t>(payload, "EventTolerance[11,18]");
        if (!v)
        {
            return v.GetError();
        }
        ev.action = WorldEffectEvent::Action::ToleranceUpdate;
        ev.itemIndex = v.Value();
        return ev;
    }

    case 20:
    {
        if (payload.size() < 8u)
        {
            return core::MakeError("EventAttrResist[11,20]: truncated 8-byte payload");
        }
        core::ByteReader reader(payload);
        for (std::size_t i = 0; i < 4u; ++i)
        {
            if (!reader.Read(ev.resists[i]))
            {
                return core::MakeError("EventAttrResist[11,20]: read failed");
            }
        }
        ev.action = WorldEffectEvent::Action::AttrResistUpdate;
        return ev;
    }

    case 27:
    {
        const auto lp = ReadExactStruct<std::uint32_t>(payload, "EventClientNotify[11,27]");
        if (!lp)
        {
            return lp.GetError();
        }
        ev.action = WorldEffectEvent::Action::ClientFlagNotice;
        ev.value0 = lp.Value();
        return ev;
    }

    case 29:
    {
        if (payload.size() < 2u)
        {
            return core::MakeError("EventClientFlag29[11,29]: truncated 2-byte payload");
        }
        ev.action = WorldEffectEvent::Action::ClientFlagNotice;
        ev.flags[0] = payload[0];
        ev.flags[1] = payload[1];
        return ev;
    }

    case 35:
    {
        if (payload.size() < 8u)
        {
            return core::MakeError("EventMasteryFlags[11,35]: truncated 8-byte payload");
        }
        std::memcpy(ev.flags.data(), payload.data(), 8u);
        ev.action = WorldEffectEvent::Action::MasteryFlags;
        return ev;
    }

    case 36:
    {
        const auto w = ReadExactStruct<wire::EventPointAdjustZocl>(payload, "EventPointAdjust[11,36]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::PointAdjust;
        ev.errOrReason = w.Value().ptType;
        ev.value0 = w.Value().value;
        return ev;
    }

    case 37:
    {
        const auto w = ReadExactStruct<wire::EventAllPointsZocl>(payload, "EventAllPoints[11,37]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::AllPoints;
        ev.value0 = w.Value().goldPt;
        ev.value1 = w.Value().procPt;
        ev.value2 = w.Value().killPt;
        return ev;
    }

    case 151:
    {
        const auto w = ReadExactStruct<wire::EventOtherFlagZocl>(payload, "EventOtherUnitState[11,151]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::OtherUnitState;
        ev.serial = w.Value().serial;
        ev.value0 = w.Value().stateFlags;
        return ev;
    }

    case 152:
    {
        const auto w = ReadExactStruct<wire::EventOtherScaleZocl>(payload, "EventOtherScale[11,152]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::OtherScale;
        ev.serial = w.Value().serial;
        ev.errOrReason = w.Value().scaleByte;
        return ev;
    }

    case 153:
    {
        const auto w = ReadExactStruct<wire::EventOtherTargetZocl>(payload, "EventOtherTarget[11,153]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::OtherTarget;
        ev.serial = w.Value().serial;
        ev.value0 = static_cast<std::uint32_t>(w.Value().targetSerial);
        return ev;
    }

    case 154:
    {
        const auto w = ReadExactStruct<wire::EventOtherAnimZocl>(payload, "EventOtherAnim[11,154]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = WorldEffectEvent::Action::OtherAnim;
        ev.serial = w.Value().serial;
        ev.errOrReason = w.Value().mode;
        ev.itemIndex = w.Value().idx1;
        ev.itemSerial = w.Value().idx2;
        return ev;
    }

    default:
        return core::MakeError(std::format("WorldEffect: unsupported subType {}", subType));
    }
}
} // namespace synaptix::net
