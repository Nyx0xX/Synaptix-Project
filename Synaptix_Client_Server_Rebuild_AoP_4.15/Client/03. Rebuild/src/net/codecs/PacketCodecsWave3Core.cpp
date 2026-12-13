#include "net/codecs/CodecsWave3Core.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

core::Result<NotifyEvent> DecodeNotifyPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    NotifyEvent ev;
    ev.subType = subType;
    switch (subType)
    {
    case wire::kSubNotifyEventState:
    case wire::kSubNotifyBanner:
    case wire::kSubNotifySysMsg:
    case wire::kSubNotifyFatigueStage:
    case wire::kSubNotifyFatigueNotice:
    case wire::kSubNotifyRestHours:
    case wire::kSubNotifyCashShopMode:
    {
        const auto byteRes = ReadSingleByte(payload, "Notify");
        if (!byteRes)
        {
            return byteRes.GetError();
        }
        ev.code = byteRes.Value();
        if (subType == wire::kSubNotifyEventState)
            ev.action = NotifyEvent::Action::EventState;
        else if (subType == wire::kSubNotifyBanner)
            ev.action = NotifyEvent::Action::Banner;
        else if (subType == wire::kSubNotifySysMsg)
            ev.action = NotifyEvent::Action::SystemMessage;
        else if (subType == wire::kSubNotifyFatigueStage)
            ev.action = NotifyEvent::Action::FatigueStage;
        else if (subType == wire::kSubNotifyFatigueNotice)
            ev.action = NotifyEvent::Action::FatigueNotice;
        else if (subType == wire::kSubNotifyRestHours)
            ev.action = NotifyEvent::Action::RestHours;
        else
            ev.action = NotifyEvent::Action::CashShopMode;
        return ev;
    }
    case wire::kSubNotifyCountdown:
    case wire::kSubNotifyNumericParam:
    {
        const auto valRes = ReadExactStruct<std::uint32_t>(payload, "Notify[u32]");
        if (!valRes)
        {
            return valRes.GetError();
        }
        ev.action = (subType == wire::kSubNotifyCountdown) ? NotifyEvent::Action::Countdown
                                                           : NotifyEvent::Action::NumericParam;
        ev.value0 = valRes.Value();
        return ev;
    }
    case wire::kSubNotifyPlayTime:
    {
        const auto wireRes = ReadExactStruct<wire::NotifyPlayTimeZocl>(payload, "NotifyPlayTime[59,7]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        ev.action = NotifyEvent::Action::PlayTime;
        ev.hours = wireRes.Value().hours;
        ev.minutes = wireRes.Value().minutes;
        return ev;
    }
    case wire::kSubNotifyItemExpiry:
    {
        const auto serialRes = ReadExactStruct<std::uint16_t>(payload, "NotifyItemExpiry[59,16]");
        if (!serialRes)
        {
            return serialRes.GetError();
        }
        ev.action = NotifyEvent::Action::ItemExpiry;
        ev.itemSerial = serialRes.Value();
        return ev;
    }
    case wire::kSubNotifyBossMonster:
    {
        const auto wireRes = ReadExactStruct<wire::NotifyBossMonsterZocl>(payload, "NotifyBossMonster[59,22]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        ev.action = NotifyEvent::Action::BossMonsterNotice;
        ev.code = wireRes.Value().kind;
        ev.value0 = wireRes.Value().monsterRecIndex;
        ev.value1 = wireRes.Value().mapIndex;
        return ev;
    }
    default:
        return core::MakeError(std::format("Notify[59,{}]: unsupported subtype", subType));
    }
}

core::Result<BillingEvent> DecodeBillingPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    BillingEvent ev;
    switch (subType)
    {
    case wire::kSubBillingRemainTime:
    case wire::kSubBillingCurrentType:
    {
        const auto wireRes = ReadExactStruct<wire::BillingTimeZocl>(payload, "BillingTime[29]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        const auto& w = wireRes.Value();
        ev.action = (subType == wire::kSubBillingRemainTime) ? BillingEvent::Action::RemainTime
                                                             : BillingEvent::Action::CurrentType;
        ev.billingType = w.billingType;
        ev.modeOrExpire = w.mode;
        ev.remainSecOrMin = w.remainSecOrMin;
        ev.year = w.year;
        ev.month = w.month;
        ev.day = w.day;
        ev.hour = w.hour;
        ev.min = w.min;
        return ev;
    }
    case wire::kSubBillingChangeType:
    {
        const auto wireRes = ReadExactStruct<wire::BillingChangeTypeZocl>(payload, "BillingChangeType[29,3]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        ev.action = BillingEvent::Action::ChangeType;
        ev.billingType = static_cast<std::int16_t>(wireRes.Value().newBillingType);
        return ev;
    }
    case wire::kSubBillingExpireWarn:
    {
        const auto wireRes = ReadExactStruct<wire::BillingExpireZocl>(payload, "BillingExpireWarn[29,5]");
        if (!wireRes)
        {
            return wireRes.GetError();
        }
        ev.action = BillingEvent::Action::ExpireWarn;
        ev.modeOrExpire = wireRes.Value().expireType;
        ev.remainSecOrMin = static_cast<std::int32_t>(wireRes.Value().remainSec);
        return ev;
    }
    default:
        return core::MakeError(std::format("Billing[29,{}]: unsupported subtype", subType));
    }
}

core::Result<std::uint32_t> DecodeAssistVitalTick(std::span<const std::uint8_t> payload)
{
    if (payload.size() >= sizeof(std::uint32_t))
    {
        const auto u32Res = ReadExactStruct<std::uint32_t>(payload, "AssistVitalTick[u32]");
        if (!u32Res)
        {
            return u32Res.GetError();
        }
        return u32Res.Value();
    }
    const auto u16Res = ReadExactStruct<std::uint16_t>(payload, "AssistVitalTick[u16]");
    if (!u16Res)
    {
        return u16Res.GetError();
    }
    return static_cast<std::uint32_t>(u16Res.Value());
}

std::vector<std::uint8_t> EncodeAssistCastForceRequest(std::uint16_t forceItemSerial, std::uint8_t dstId,
                                                       std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                       const std::array<std::uint16_t, 3>& crc)
{
    wire::AssistCastForceReqClzo req{forceItemSerial, dstId, dstIdx, dstSerial, 0u, {crc[0], crc[1], crc[2]}};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeAssistCastSkillRequest(std::uint8_t skillIdx, std::uint8_t dstId,
                                                       std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                       const std::array<std::uint16_t, 3>& crc)
{
    wire::AssistCastSkillReqClzo req{skillIdx, dstId, dstIdx, dstSerial, 0u, {crc[0], crc[1], crc[2]}};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeAssistCastClassSkillRequest(std::uint16_t classSkillIdx, std::uint8_t dstId,
                                                            std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                            const std::array<std::uint16_t, 3>& crc)
{
    wire::AssistCastClassSkillReqClzo req{classSkillIdx, dstId, dstIdx, dstSerial, 0u, {crc[0], crc[1], crc[2]}};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeAssistTowerBuildRequest(std::uint16_t kitItemSerial, const core::Vec3& pos,
                                                        std::uint16_t kitIdx, std::span<const std::uint16_t> matSerials)
{
    const std::uint8_t matCount = static_cast<std::uint8_t>((std::min<std::size_t>)(matSerials.size(), 30u));
    std::vector<std::uint8_t> out(17u + static_cast<std::size_t>(matCount) * 4u, 0);
    std::memcpy(out.data(), &kitItemSerial, 2);
    const std::int16_t px = ClampInt16(pos.x);
    const std::int16_t py = ClampInt16(pos.y);
    const std::int16_t pz = ClampInt16(pos.z);
    std::memcpy(out.data() + 2, &px, 2);
    std::memcpy(out.data() + 4, &py, 2);
    std::memcpy(out.data() + 6, &pz, 2);
    std::memcpy(out.data() + 8, &kitIdx, 2);
    out[16] = matCount;
    for (std::uint8_t i = 0; i < matCount; ++i)
    {
        const std::size_t off = 17u + static_cast<std::size_t>(i) * 4u;
        std::memcpy(out.data() + off, &matSerials[i], 2);
        out[off + 2] = i;
        out[off + 3] = 1u;
    }
    return out;
}

std::vector<std::uint8_t> EncodeAssistTowerDestroyRequest(std::uint32_t towerSerial)
{
    return SerializeStruct(towerSerial);
}

std::vector<std::uint8_t> EncodeAssistTrapDeployRequest(std::uint16_t itemSerial, const core::Vec3& pos,
                                                        std::uint16_t trapIdx, const std::array<std::uint16_t, 3>& crc)
{
    wire::AssistTrapDeployReqClzo req{
        itemSerial, {ClampInt16(pos.x), ClampInt16(pos.y), ClampInt16(pos.z)}, trapIdx, {crc[0], crc[1], crc[2]}};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeAssistTrapDisarmRequest(std::uint32_t trapSerial, std::uint16_t disarmItemSerial)
{
    wire::AssistTrapDisarmReqClzo req{trapSerial, disarmItemSerial};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeAssistRecallAnswerRequest(std::uint16_t callerIndex, bool accept)
{
    wire::AssistRecallAnswerReqClzo req{callerIndex, static_cast<std::uint8_t>(accept ? 0u : 1u)};
    return SerializeStruct(req);
}

core::Result<AssistExtendedEvent> DecodeAssistPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    AssistExtendedEvent ev;
    ev.subType = subType;
    switch (subType)
    {
    case wire::kSubAssistCastForceRes:
    case wire::kSubAssistCastSkillRes:
    case wire::kSubAssistCastClassSkillRes:
    case wire::kSubAssistTowerDestroyRes:
    case wire::kSubAssistTrapCountZocl:
    case wire::kSubAssistTrapDisarmRes:
    case wire::kSubAssistBulletSkillRes:
    case wire::kSubAssistRuneSkillRes:
    case wire::kSubAssistSkillErrZocl:
    case wire::kSubAssistUnlockCastZocl:
    {
        const auto b = ReadSingleByte(payload, "Assist[u8]");
        if (!b)
        {
            return b.GetError();
        }
        ev.errCode = b.Value();
        if (subType == wire::kSubAssistTowerDestroyRes)
            ev.action = AssistExtendedEvent::Action::TowerDestroyResult;
        else if (subType == wire::kSubAssistTrapCountZocl)
            ev.action = AssistExtendedEvent::Action::TrapCount;
        else if (subType == wire::kSubAssistTrapDisarmRes)
            ev.action = AssistExtendedEvent::Action::TrapDisarmResult;
        else if (subType == wire::kSubAssistSkillErrZocl)
            ev.action = AssistExtendedEvent::Action::SkillError;
        else if (subType == wire::kSubAssistUnlockCastZocl)
            ev.action = AssistExtendedEvent::Action::UnlockCast;
        else
            ev.action = AssistExtendedEvent::Action::CastResult;
        return ev;
    }
    case wire::kSubAssistRecallDenyZocl:
    {
        const auto b = ReadSingleByte(payload, "AssistRecallDeny[17,32]");
        if (!b)
        {
            return b.GetError();
        }
        ev.action = AssistExtendedEvent::Action::RecallResult;
        ev.errCode = b.Value();
        return ev;
    }
    case wire::kSubAssistCastForceZocl:
    case wire::kSubAssistCastSkillZocl:
    case wire::kSubAssistCastClassSkillZocl:
    case wire::kSubAssistBulletSkillZocl:
    case wire::kSubAssistRuneSkillZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistCastBroadcastZocl>(payload, "AssistCastBroadcast[17]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = AssistExtendedEvent::Action::CastBroadcast;
        ev.errCode = w.errCode;
        ev.effectOrItemIdx = w.effectIndex;
        ev.levelOrMode = w.level;
        ev.objId = w.srcId;
        ev.srcSerial = w.srcSerial;
        ev.dstSerial = w.dstSerial;
        return ev;
    }
    case wire::kSubAssistSkillMakeItemZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistSkillMakeItemZocl>(payload, "AssistSkillMakeItem[17,15]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = AssistExtendedEvent::Action::SkillMakeItem;
        ev.errCode = w.errCode;
        ev.objId = w.tableCode;
        ev.effectOrItemIdx = w.itemIndex;
        ev.serial16 = w.itemSerial;
        ev.value = w.durOrQty;
        return ev;
    }
    case wire::kSubAssistClearAllZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistClearAllZocl>(payload, "AssistClearAll[17,16]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::ClearAllEffects;
        ev.objId = wRes.Value().objId;
        ev.effectOrItemIdx = wRes.Value().objIndex;
        ev.dstSerial = wRes.Value().serial;
        return ev;
    }
    case wire::kSubAssistClearOneZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistClearOneZocl>(payload, "AssistClearOne[17,17]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::ClearOneEffect;
        ev.objId = wRes.Value().objId;
        ev.dstSerial = wRes.Value().serial;
        ev.effectOrItemIdx = wRes.Value().effectBit;
        return ev;
    }
    case wire::kSubAssistTowerBuildRes:
    case wire::kSubAssistTrapDeployRes:
    {
        const auto wRes = ReadExactStruct<wire::AssistTowerBuildResultZocl>(payload, "AssistBuildRes[17]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubAssistTowerBuildRes) ? AssistExtendedEvent::Action::TowerBuildResult
                                                               : AssistExtendedEvent::Action::TrapDeployResult;
        ev.errCode = wRes.Value().errCode;
        ev.dstSerial = wRes.Value().towerSerial;
        ev.serial16 = wRes.Value().kitItemSerial;
        return ev;
    }
    case wire::kSubAssistTowerHpZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistTowerHpZocl>(payload, "AssistTowerHp[17,22]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::TowerHp;
        ev.serial16 = wRes.Value().towerSerial;
        ev.value = wRes.Value().hpScaled10000;
        return ev;
    }
    case wire::kSubAssistTowerCompleteZocl:
    case wire::kSubAssistTowerRebuildZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistTowerCompleteZocl>(payload, "AssistTowerComplete[17]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubAssistTowerCompleteZocl) ? AssistExtendedEvent::Action::TowerComplete
                                                                   : AssistExtendedEvent::Action::TowerRebuild;
        ev.dstSerial = wRes.Value().towerSerial;
        ev.value = wRes.Value().ownerOrState;
        ev.serial16 = wRes.Value().kitItemSerial;
        return ev;
    }
    case wire::kSubAssistTrapCompleteZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "AssistTrapComplete[17,39]");
        if (!sRes)
        {
            return sRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::TrapComplete;
        ev.dstSerial = sRes.Value();
        return ev;
    }
    case wire::kSubAssistBuffListSyncZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("AssistBuffListSync[17,24]: truncated count");
        }
        const std::size_t need = static_cast<std::size_t>(count) * 4u;
        if (reader.Remaining() < need)
        {
            return core::MakeError("AssistBuffListSync[17,24]: truncated entry list");
        }
        ev.action = AssistExtendedEvent::Action::BuffListSync;
        ev.buffs.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            std::uint16_t bit = 0;
            std::int16_t leftSec = 0;
            if (!reader.Read(bit) || !reader.Read(leftSec))
            {
                return core::MakeError("AssistBuffListSync[17,24]: truncated entry");
            }
            ev.buffs.push_back({bit, (std::max<std::int16_t>)(0, leftSec)});
        }
        return ev;
    }
    case wire::kSubAssistBuffRefreshZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistBuffRefreshZocl>(payload, "AssistBuffRefresh[17,25]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::BuffRefresh;
        ev.objId = wRes.Value().contType;
        ev.effectOrItemIdx = wRes.Value().effectBit;
        ev.value = wRes.Value().leftTimeSec;
        return ev;
    }
    case wire::kSubAssistStealthLinkZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistStealthLinkZocl>(payload, "AssistStealthLink[17,26]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::StealthLink;
        ev.srcSerial = wRes.Value().monsterSerial;
        ev.dstSerial = wRes.Value().playerSerial;
        ev.effectOrItemIdx = wRes.Value().effectCode;
        return ev;
    }
    case wire::kSubAssistTwoObjLinkZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistTwoObjLinkZocl>(payload, "AssistTwoObjLink[17,31]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::TwoObjLink;
        ev.srcSerial = wRes.Value().srcSerial;
        ev.dstSerial = wRes.Value().dstSerial;
        ev.effectOrItemIdx = wRes.Value().effectCode;
        return ev;
    }
    case wire::kSubAssistRecallInviteZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistRecallInviteZocl>(payload, "AssistRecallInvite[17,33]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::RecallInvite;
        ev.serial16 = wRes.Value().callerIndex;
        ev.callerName = ReadTrimmedFixedString(wRes.Value().callerName, sizeof(wRes.Value().callerName));
        return ev;
    }
    case wire::kSubAssistRecallResultZocl:
    {
        const auto wRes = ReadExactStruct<wire::AssistRecallResultZocl>(payload, "AssistRecallResult[17,35]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::RecallResult;
        ev.errCode = wRes.Value().resultCode;
        ev.srcSerial = wRes.Value().callerSerial;
        return ev;
    }
    case wire::kSubAssistOther:
    {
        const auto wRes = ReadExactStruct<wire::AssistOtherBuffZocl>(payload, "AssistOtherBuff[17,36]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::OtherBuff;
        ev.objId = wRes.Value().contType;
        ev.effectOrItemIdx = wRes.Value().effectBit;
        ev.dstSerial = wRes.Value().playerSerial;
        return ev;
    }
    case wire::kSubAssistClearOwnerBuffZocl:
    {
        const auto fRes = ReadExactStruct<std::uint32_t>(payload, "AssistClearOwnerBuff[17,37]");
        if (!fRes)
        {
            return fRes.GetError();
        }
        ev.action = AssistExtendedEvent::Action::ClearOwnerBuff;
        ev.value = fRes.Value();
        return ev;
    }
    default:
        return core::MakeError(std::format("Assist[17,{}]: unsupported subtype", subType));
    }
}

std::vector<std::uint8_t> EncodeAttackCounterRequest(std::uint8_t attType, std::uint8_t weaponPart,
                                                     std::uint16_t bulletSerial, std::int16_t targetX,
                                                     std::int16_t targetZ)
{
    wire::AttackCounterReqClzo req{attType, weaponPart, bulletSerial, 0xFFu, targetX, targetZ};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeAttackSiegeRequest(std::uint8_t dstId, std::uint16_t dstIdx, std::int16_t posX,
                                                   std::int16_t posZ, std::uint8_t attPart,
                                                   std::uint16_t bulletSerial, std::uint16_t effBtSerial)
{
    wire::AttackSiegeReqClzo req{dstId, dstIdx, posX, posZ, attPart, bulletSerial, effBtSerial};
    return SerializeStruct(req);
}

core::Result<CombatExtendedEvent> DecodeCombatExtendedPacket(std::uint8_t subType,
                                                             std::span<const std::uint8_t> payload, WireMode mode)
{
    CombatExtendedEvent ev;
    ev.subType = subType;
    switch (subType)
    {
    case wire::kSubAttackErrorZocl:
    case wire::kSubAttackCancelZocl:
    {
        const auto b = ReadSingleByte(payload, "Combat[5]");
        if (!b)
        {
            return b.GetError();
        }
        ev.action = (subType == wire::kSubAttackErrorZocl) ? CombatExtendedEvent::Action::Error
                                                           : CombatExtendedEvent::Action::Cancel;
        ev.code = b.Value();
        return ev;
    }
    case wire::kSubAttackForceTriggerZocl:
    {
        ev.action = CombatExtendedEvent::Action::ForceTriggerAck;
        return ev;
    }
    case wire::kSubAttackTowerZocl:
    case wire::kSubAttackTrapZocl:
    case wire::kSubAttackForceUnitZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackFixedHitZocl>(payload, "CombatFixedHit[5]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = (subType == wire::kSubAttackTowerZocl)  ? CombatExtendedEvent::Action::TowerAttack
                    : (subType == wire::kSubAttackTrapZocl) ? CombatExtendedEvent::Action::TrapAttack
                                                            : CombatExtendedEvent::Action::ForceUnitAttack;
        ev.attackerSerial = w.attackerSerial;
        ev.attPart = w.attPart;
        ev.hitFlag = w.hitFlag;
        ev.targetSerial = w.dstSerial;
        ev.targets.push_back({w.dstId, w.dstSerial, w.damage, false, 0u});
        return ev;
    }
    case wire::kSubAttackUnitDurZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackUnitDurZocl>(payload, "AttackUnitDur[5,19]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = CombatExtendedEvent::Action::UnitDurability;
        ev.itemOrSlot = wRes.Value().partCode;
        ev.targetSerial = wRes.Value().targetSerial;
        ev.value = wRes.Value().ammoOrGauge;
        ev.attPart = wRes.Value().attPart;
        return ev;
    }
    case wire::kSubAttackWeaponDurZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackWeaponDurZocl>(payload, "AttackWeaponDur[5,20]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = CombatExtendedEvent::Action::WeaponDurability;
        ev.attPart = wRes.Value().attPart;
        ev.value = wRes.Value().durability;
        return ev;
    }
    case wire::kSubAttackBulletCountZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackBulletCountZocl>(payload, "AttackBulletCount[5,21]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = CombatExtendedEvent::Action::BulletCount;
        ev.itemOrSlot = wRes.Value().slot;
        ev.value = wRes.Value().count;
        return ev;
    }
    case wire::kSubAttackConstraintErrZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackConstraintErrZocl>(payload, "AttackConstraintErr[5,22]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = CombatExtendedEvent::Action::ConstraintError;
        ev.code = wRes.Value().reason;
        ev.itemOrSlot = wRes.Value().code;
        return ev;
    }
    case wire::kSubAttackCounterHpZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackCounterHpZocl>(payload, "AttackCounterHp[5,23]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = CombatExtendedEvent::Action::CounterHp;
        ev.value = wRes.Value().newHp;
        return ev;
    }
    case wire::kSubAttackStiffLockZocl:
    {
        const auto wRes = ReadExactStruct<wire::AttackStiffLockZocl>(payload, "AttackStiffLock[5,24]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = CombatExtendedEvent::Action::StiffLock;
        ev.code = wRes.Value().mode;
        ev.attackerSerial = wRes.Value().serial0;
        ev.targetSerial = wRes.Value().serial1;
        return ev;
    }
    case wire::kSubAttackUnitZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t pad[3]{};
        std::uint16_t eff = 0;
        std::uint8_t listNum = 0;
        if (!reader.Read(ev.attackerSerial) || !reader.Read(pad) || !reader.Read(eff) ||
            !reader.Read(ev.attPart) || !reader.Read(ev.hitFlag) || !reader.Read(listNum))
        {
            return core::MakeError("AttackUnit[5,10]: truncated header");
        }
        ev.action = CombatExtendedEvent::Action::UnitAttack;
        ev.itemOrSlot = eff;
        if (auto res = DecodeAttackDamageList(reader, listNum, mode, "AttackUnit[5,10]", ev.targets); !res)
        {
            return res.GetError();
        }
        return ev;
    }
    case wire::kSubAttackCounterZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t listNum = 0;
        if (!reader.Read(ev.attackerSerial) || !reader.Read(ev.attPart) || !reader.Read(ev.hitFlag) ||
            !reader.Read(listNum) || !reader.Read(ev.code))
        {
            return core::MakeError("AttackCounter[5,11]: truncated header");
        }
        ev.action = CombatExtendedEvent::Action::CounterAttack;
        if (auto res = DecodeAttackDamageList(reader, listNum, mode, "AttackCounter[5,11]", ev.targets); !res)
        {
            return res.GetError();
        }
        return ev;
    }
    case wire::kSubAttackSiegeAreaZocl:
    {
        core::ByteReader reader(payload);
        std::uint16_t eff = 0;
        std::uint8_t rsv[4]{};
        std::uint8_t listNum = 0;
        if (!reader.Read(ev.code) || !reader.Read(ev.attackerSerial) || !reader.Read(ev.attPart) ||
            !reader.Read(eff) || !reader.Read(ev.hitFlag) || !reader.Read(rsv) || !reader.Read(listNum))
        {
            return core::MakeError("AttackSiegeArea[5,122]: truncated header");
        }
        ev.action = CombatExtendedEvent::Action::SiegeAreaAttack;
        ev.itemOrSlot = eff;
        if (auto res = DecodeAttackDamageList(reader, listNum, mode, "AttackSiegeArea[5,122]", ev.targets); !res)
        {
            return res.GetError();
        }
        return ev;
    }
    case wire::kSubAttackForceCastBcastZocl:
    case wire::kSubAttackDieBcastZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t listNum = 0;
        if (!reader.Read(ev.attackerSerial) || !reader.Read(ev.hitFlag) || !reader.Read(listNum))
        {
            return core::MakeError("AttackBcast[5]: truncated header");
        }
        ev.action = (subType == wire::kSubAttackForceCastBcastZocl) ? CombatExtendedEvent::Action::ForceCastBroadcast
                                                                    : CombatExtendedEvent::Action::DieBroadcast;
        if (auto res = DecodeAttackDamageList(reader, listNum, mode, "AttackBcast[5]", ev.targets); !res)
        {
            return res.GetError();
        }
        return ev;
    }
    default:
        return core::MakeError(std::format("Combat[5,{}]: unsupported subtype", subType));
    }
}

std::vector<std::uint8_t> EncodeMapBindPointRequest(std::int16_t npcIndex)
{
    wire::MapBindPointReqClzo req{npcIndex};
    return SerializeStruct(req);
}

std::vector<std::uint8_t> EncodeMapRecallRequest(std::uint16_t targetIndex)
{
    return SerializeStruct(targetIndex);
}

core::Result<MapExtendedEvent> DecodeMapExtendedPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    MapExtendedEvent ev;
    switch (subType)
    {
    case wire::kSubMapBindPointRes:
    {
        const auto b = ReadSingleByte(payload, "MapBindPointRes[8,4]");
        if (!b)
        {
            return b.GetError();
        }
        ev.action = MapExtendedEvent::Action::BindPointResult;
        ev.errCode = b.Value();
        return ev;
    }
    case wire::kSubMapBindInfoZocl:
    {
        const auto wRes = ReadExactStruct<wire::MapBindInfoZocl>(payload, "MapBindInfo[8,5]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = MapExtendedEvent::Action::BindInfo;
        ev.serialOrMap = wRes.Value().bindMapIndex;
        ev.timerSec = wRes.Value().bindTimer;
        return ev;
    }
    case wire::kSubMapBindAreaZocl:
    {
        const auto areaRes = ReadExactStruct<std::uint16_t>(payload, "MapBindArea[8,6]");
        if (!areaRes)
        {
            return areaRes.GetError();
        }
        ev.action = MapExtendedEvent::Action::BindArea;
        ev.objIndex = areaRes.Value();
        return ev;
    }
    case wire::kSubMapPortalCreateZocl:
    {
        const auto wRes = ReadExactStruct<wire::MapPortalCreateZocl>(payload, "MapPortalCreate[8,7]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = MapExtendedEvent::Action::PortalCreate;
        ev.recIndex = wRes.Value().recIndex;
        ev.objIndex = wRes.Value().objIndex;
        ev.serialOrMap = wRes.Value().serial;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }
    case wire::kSubMapPortalDestroyZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "MapPortalDestroy[8,8]");
        if (!sRes)
        {
            return sRes.GetError();
        }
        ev.action = MapExtendedEvent::Action::PortalDestroy;
        ev.serialOrMap = sRes.Value();
        return ev;
    }
    case wire::kSubMapRecallAckZocl:
    {
        ev.action = MapExtendedEvent::Action::RecallAck;
        ev.errCode = payload.empty() ? 0u : payload[0];
        return ev;
    }
    default:
        return core::MakeError(std::format("Map[8,{}]: unsupported subtype", subType));
    }
}

core::Result<ChatExtendedEvent> DecodeChatExtendedPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    ChatExtendedEvent ev;
    ev.subType = subType;
    switch (subType)
    {
    case wire::kSubChatSendResultZocl:
    case wire::kSubChatSysPopupZocl:
    {
        const auto b = ReadSingleByte(payload, "Chat[2]");
        if (!b)
        {
            return b.GetError();
        }
        ev.action = (subType == wire::kSubChatSendResultZocl) ? ChatExtendedEvent::Action::SendResult
                                                              : ChatExtendedEvent::Action::SystemPopup;
        ev.errOrKind = b.Value();
        return ev;
    }
    case wire::kSubChatSpecialReceiptZocl:
    {
        if (payload.size() < sizeof(wire::ChatSpecialHeaderZocl))
        {
            return core::MakeError("ChatSpecialReceipt[2,11]: truncated header");
        }
        core::ByteReader reader(payload);
        wire::ChatSpecialHeaderZocl hdr{};
        if (!reader.Read(hdr))
        {
            return core::MakeError("ChatSpecialReceipt[2,11]: header read failed");
        }
        const std::span<const std::uint8_t> textBytes =
            reader.ReadBytes((std::min<std::size_t>)(hdr.textLen, reader.Remaining()));
        ev.action = ChatExtendedEvent::Action::SpecialReceipt;
        ev.errOrKind = hdr.chatKind;
        ev.raceCode = hdr.raceCode;
        ev.senderSerial = hdr.senderSerial;
        ev.senderName = ReadTrimmedFixedString(hdr.senderName, sizeof(hdr.senderName));
        if (!textBytes.empty())
        {
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(textBytes.data()), textBytes.size());
        }
        return ev;
    }
    case wire::kSubChatNoticeBannerZocl:
    {
        core::ByteReader reader(payload);
        std::uint16_t len = 0;
        if (!reader.Read(len))
        {
            return core::MakeError("ChatNoticeBanner[2,13]: truncated length");
        }
        const std::span<const std::uint8_t> bytes = reader.ReadBytes((std::min<std::size_t>)(len, reader.Remaining()));
        ev.action = ChatExtendedEvent::Action::NoticeBanner;
        if (!bytes.empty())
        {
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        }
        return ev;
    }
    case wire::kSubChatSaveLogZocl:
    {
        if (payload.size() < 26)
        {
            return core::MakeError("ChatSaveLog[2,15]: truncated payload");
        }
        ev.action = ChatExtendedEvent::Action::SaveLog;
        ev.errOrKind = payload[0];
        std::memcpy(&ev.senderSerial, payload.data() + 1, 4);
        ev.senderName = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + 5), 17);
        ev.raceCode = payload[24];
        const std::size_t maxText = payload.size() - 26;
        const std::size_t txtLen = (std::min<std::size_t>)(payload[25], maxText);
        if (txtLen > 0u)
        {
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + 26), txtLen);
        }
        return ev;
    }
    case wire::kSubChatRaceNoticeMultiZocl:
    {
        core::ByteReader reader(payload);
        std::uint16_t pad = 0;
        if (!reader.Read(pad))
        {
            return core::MakeError("ChatRaceNoticeMulti[2,102]: truncated header");
        }
        auto leader = ReadLengthPrefixedString(reader, 32, "ChatRaceNoticeMulti.leader");
        if (!leader)
        {
            return leader.GetError();
        }
        std::uint8_t subCount = 0;
        if (!reader.Read(subCount))
        {
            return core::MakeError("ChatRaceNoticeMulti[2,102]: truncated count");
        }
        if (reader.Remaining() < static_cast<std::size_t>(subCount) + 1u)
        {
            return core::MakeError("ChatRaceNoticeMulti[2,102]: truncated member list");
        }
        ev.action = ChatExtendedEvent::Action::RaceNoticeMulti;
        ev.senderName = std::move(leader).TakeValue();
        ev.subNames.reserve(subCount);
        for (std::uint8_t i = 0; i < subCount; ++i)
        {
            auto sub = ReadLengthPrefixedString(reader, 32, "ChatRaceNoticeMulti.member");
            if (!sub)
            {
                return sub.GetError();
            }
            ev.subNames.push_back(std::move(sub).TakeValue());
        }
        auto msg = ReadLengthPrefixedString(reader, 255, "ChatRaceNoticeMulti.msg");
        if (!msg)
        {
            return msg.GetError();
        }
        ev.text = std::move(msg).TakeValue();
        return ev;
    }
    case wire::kSubChatLeaderNotifyZocl:
    {
        const auto wRes = ReadExactStruct<wire::ChatLeaderNotifyZocl>(payload, "ChatLeaderNotify[2,103]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = ChatExtendedEvent::Action::LeaderNotify;
        ev.senderName = ReadTrimmedFixedString(wRes.Value().leaderName, sizeof(wRes.Value().leaderName));
        ev.errOrKind = wRes.Value().actionCode;
        return ev;
    }
    default:
        return core::MakeError(std::format("Chat[2,{}]: unsupported subtype", subType));
    }
}
} // namespace synaptix::net
