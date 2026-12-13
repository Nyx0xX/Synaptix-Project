#include "net/codecs/CodecsCombat.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

std::vector<std::uint8_t> EncodeUnitMountRequest(std::uint8_t slot, std::uint32_t keySerial)
{
    return PackStructBytes(wire::UnitMountReqClzo{slot, keySerial});
}

std::vector<std::uint8_t> EncodeAnimusSummonRequest(std::uint32_t itemSerial, std::uint16_t x, std::uint16_t z)
{
    return PackStructBytes(wire::AnimusSummonReqClzo{itemSerial, x, z});
}

std::vector<std::uint8_t> EncodeAnimusTargetRequest(std::uint8_t dstId, std::uint16_t dstIndex, std::uint32_t dstSerial)
{
    return PackStructBytes(wire::AnimusTargetReqClzo{dstId, dstIndex, dstSerial});
}

std::vector<std::uint8_t> EncodeAnimusModeRequest(std::uint8_t mode)
{
    return std::vector<std::uint8_t>{mode};
}

core::Result<AnimusEvent> DecodeAnimusPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    AnimusEvent ev{};
    switch (subType)
    {
    case wire::kSubAnimusSummonRes:
    {
        const auto w = ReadExactStruct<wire::AnimusSummonResZocl>(payload, "AnimusSummonRes[22,2]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = AnimusEvent::Action::SummonResult;
        ev.errCode = w.Value().errCode;
        ev.animusSerial = w.Value().animusSerial;
        ev.hp = w.Value().hp;
        ev.fp = w.Value().fp;
        ev.exp = w.Value().exp;
        ev.ownerFp = w.Value().ownerFp;
        return ev;
    }

    case wire::kSubAnimusRecallRes:
    {
        const auto w = ReadExactStruct<wire::AnimusRecallResZocl>(payload, "AnimusRecallRes[22,4]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = AnimusEvent::Action::RecallResult;
        ev.errCode = w.Value().errCode;
        ev.reasonCode = w.Value().reasonCode;
        return ev;
    }

    case wire::kSubAnimusModeRes:
    {
        ev.action = AnimusEvent::Action::ModeAck;
        return ev;
    }

    case wire::kSubAnimusTargetRes:
    {
        const auto err = ReadSingleByte(payload, "AnimusTargetRes[22,8]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = AnimusEvent::Action::TargetResult;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubAnimusHpTickZocl:
    case wire::kSubAnimusFpTickZocl:
    {
        const auto w = ReadExactStruct<wire::AnimusVitalTickZocl>(payload, "AnimusVitalTick");
        if (!w)
        {
            return w.GetError();
        }
        ev.action =
            (subType == wire::kSubAnimusHpTickZocl) ? AnimusEvent::Action::HpTick : AnimusEvent::Action::FpTick;
        ev.animusIndex = w.Value().animusIndex;
        if (subType == wire::kSubAnimusHpTickZocl)
        {
            ev.hp = w.Value().value;
        }
        else
        {
            ev.fp = w.Value().value;
        }
        return ev;
    }

    case wire::kSubAnimusExpTickZocl:
    {
        const auto w = ReadExactStruct<wire::AnimusExpTickZocl>(payload, "AnimusExpTick[22,11]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = AnimusEvent::Action::ExpTick;
        ev.animusIndex = w.Value().animusIndex;
        ev.exp = w.Value().exp;
        return ev;
    }

    case wire::kSubAnimusLevelUpZocl:
    {
        const auto w = ReadExactStruct<wire::AnimusLevelUpZocl>(payload, "AnimusLevelUp[22,12]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = AnimusEvent::Action::LevelUp;
        ev.animusSerial = w.Value().animusSerial;
        return ev;
    }

    case wire::kSubAnimusAttackZocl:
    {
        const auto w = ReadExactStruct<wire::AnimusAttackZocl>(payload, "AnimusAttack[22,14]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = AnimusEvent::Action::Attack;
        ev.animusSerial = w.Value().animusSerial;
        ev.targetSerial = w.Value().targetSerial;
        ev.skillOrDmg = w.Value().skillOrDmg;
        return ev;
    }

    default:
        return core::MakeError(std::format("Animus: unsupported subType {}", subType));
    }
}

std::vector<std::uint8_t> EncodeUnitBuyFrameRequest(std::uint8_t frameCode, std::uint32_t npcSerial)
{
    return PackStructBytes(wire::UnitBuyFrameReqClzo{frameCode, npcSerial});
}

std::vector<std::uint8_t> EncodeUnitSellFrameRequest(std::uint8_t slot, std::uint32_t npcSerial)
{
    return PackStructBytes(wire::UnitBuyFrameReqClzo{slot, npcSerial});
}

core::Result<std::vector<std::uint8_t>> EncodeUnitTuneRequest(std::uint8_t frameCode, std::uint32_t npcSerial,
                                                              std::span<const UnitPartChoice> parts)
{
    if (parts.empty() || parts.size() > 6u)
    {
        return core::MakeError(std::format("UnitTuneRequest: invalid part count {}", parts.size()));
    }
    const std::uint8_t count = static_cast<std::uint8_t>(parts.size());
    std::vector<std::uint8_t> out(6u + (2u * count), 0);
    out[0] = frameCode;
    out[1] = count;
    std::memcpy(out.data() + 2, &npcSerial, sizeof(npcSerial));
    for (std::size_t i = 0; i < count; ++i)
    {
        out[6u + (2u * i)] = parts[i].tableOrSlot;
        out[6u + (2u * i) + 1u] = static_cast<std::uint8_t>(parts[i].itemIndex & 0xFFu);
    }
    return out;
}

std::vector<std::uint8_t> EncodeUnitSellRequest(std::uint8_t slot, std::uint32_t npcSerial, std::uint32_t keySerial)
{
    return PackStructBytes(wire::UnitSellReqClzo{slot, npcSerial, keySerial});
}

core::Result<std::vector<std::uint8_t>> EncodeUnitBulletFillRequest(std::uint8_t frameCode, std::uint32_t npcSerial,
                                                                    std::span<const UnitPartChoice> bullets)
{
    if (bullets.empty() || bullets.size() > 8u)
    {
        return core::MakeError(std::format("UnitBulletFillRequest: invalid bullet count {}", bullets.size()));
    }
    const std::uint8_t count = static_cast<std::uint8_t>(bullets.size());
    std::vector<std::uint8_t> out(6u + (3u * count), 0);
    out[0] = frameCode;
    out[1] = count;
    std::memcpy(out.data() + 2, &npcSerial, sizeof(npcSerial));
    for (std::size_t i = 0; i < count; ++i)
    {
        out[6u + (3u * i)] = bullets[i].tableOrSlot;
        std::memcpy(out.data() + 6u + (3u * i) + 1u, &bullets[i].itemIndex, sizeof(std::uint16_t));
    }
    return out;
}

std::vector<std::uint8_t> EncodeUnitDeliveryRequest(std::uint8_t slot, std::uint32_t npcSerial, std::int16_t x,
                                                    std::int16_t y, std::int16_t z, std::uint32_t unitKeySerial)
{
    return PackStructBytes(wire::UnitDeliveryReqClzo{slot, npcSerial, {x, y, z}, unitKeySerial});
}

std::vector<std::uint8_t> EncodeUnitBoosterRequest(std::int16_t x, std::int16_t y, std::int16_t z)
{
    return PackStructBytes(wire::UnitBoosterReqClzo{{x, y, z}});
}

std::vector<std::uint8_t> EncodeUnitWeaponUpgradeRequest(std::uint8_t slot, std::uint8_t param,
                                                         std::uint8_t partType)
{
    const std::uint8_t partMinus40 = partType >= 40u ? static_cast<std::uint8_t>(partType - 40u) : partType;
    return PackStructBytes(wire::UnitWeaponUpgradeReqClzo{slot, param, partMinus40});
}

core::Result<UnitEvent> DecodeUnitPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    UnitEvent ev{};
    switch (subType)
    {
    case wire::kSubUnitBuyFrameRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitBuyFrameRes[23,2]: empty payload");
        }
        ev.action = UnitEvent::Action::BuyFrameResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            const auto w = ReadExactStruct<wire::UnitFrameCreateResZocl>(payload, "UnitBuyFrameRes[23,2]");
            if (!w)
            {
                return w.GetError();
            }
            ev.slot = w.Value().slot;
            ev.frameCode = w.Value().frameCode;
            ev.keyIndex = w.Value().keyIndex;
            ev.dalant = w.Value().dalant;
            ev.gold = w.Value().gold;
            ev.keySerial = w.Value().keySerial;
        }
        return ev;
    }

    case wire::kSubUnitSellFrameRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitSellFrameRes[23,4]: empty payload");
        }
        ev.action = UnitEvent::Action::SellFrameResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            const auto w = ReadExactStruct<wire::UnitFrameDestroyResZocl>(payload, "UnitSellFrameRes[23,4]");
            if (!w)
            {
                return w.GetError();
            }
            ev.frameCode = w.Value().frameCode;
            ev.keySerial = w.Value().slotKey;
            ev.dalant = w.Value().dalant;
            ev.gold = w.Value().gold;
        }
        return ev;
    }

    case wire::kSubUnitTuneRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitTuneRes[23,6]: empty payload");
        }
        ev.action = UnitEvent::Action::TuneResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            const auto w = ReadExactStruct<wire::UnitPartMoneyResZocl>(payload, "UnitTuneRes[23,6]");
            if (!w)
            {
                return w.GetError();
            }
            ev.dalant = w.Value().dalant;
            ev.gold = w.Value().gold;
        }
        return ev;
    }

    case wire::kSubUnitSellRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitSellRes[23,8]: empty payload");
        }
        ev.action = UnitEvent::Action::SellResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u || ev.errCode == 43u)
        {
            const auto w = ReadExactStruct<wire::UnitSellResZocl>(payload, "UnitSellRes[23,8]");
            if (!w)
            {
                return w.GetError();
            }
            ev.keySerial = (ev.errCode == 43u) ? w.Value().altParam : w.Value().slotKey;
            ev.slot = w.Value().altFlag;
            ev.dalant = w.Value().dalant;
        }
        return ev;
    }

    case wire::kSubUnitBulletFillRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitBulletFillRes[23,12]: empty payload");
        }
        ev.action = UnitEvent::Action::BulletFillResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            const auto w = ReadExactStruct<wire::UnitBulletMoneyResZocl>(payload, "UnitBulletFillRes[23,12]");
            if (!w)
            {
                return w.GetError();
            }
            ev.dalant = w.Value().dalant;
            ev.gold = w.Value().gold;
        }
        return ev;
    }

    case wire::kSubUnitDeliveryRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitDeliveryRes[23,14]: empty payload");
        }
        ev.action = UnitEvent::Action::DeliveryResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            const auto w = ReadExactStruct<wire::UnitDeliveryResZocl>(payload, "UnitDeliveryRes[23,14]");
            if (!w)
            {
                return w.GetError();
            }
            ev.slot = w.Value().slot;
            ev.dalant = w.Value().dalant;
        }
        return ev;
    }

    case wire::kSubUnitReturnRes:
    {
        if (payload.empty())
        {
            return core::MakeError("UnitReturnRes[23,16]: empty payload");
        }
        ev.action = UnitEvent::Action::ReturnResult;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            const auto w = ReadExactStruct<wire::UnitReturnResZocl>(payload, "UnitReturnRes[23,16]");
            if (!w)
            {
                return w.GetError();
            }
            ev.dalant = w.Value().dalant;
        }
        return ev;
    }

    case wire::kSubUnitBoardLeaveRes:
    case wire::kSubUnitBoosterRes:
    case wire::kSubUnitLeaveAckZocl:
    case wire::kSubUnitTakenNotifyZocl:
    {
        const auto b = ReadSingleByte(payload, "UnitStatusByte");
        if (!b)
        {
            return b.GetError();
        }
        if (subType == wire::kSubUnitBoardLeaveRes)
        {
            ev.action = UnitEvent::Action::BoardLeaveResult;
            ev.errCode = b.Value();
        }
        else if (subType == wire::kSubUnitBoosterRes)
        {
            ev.action = UnitEvent::Action::BoosterResult;
            ev.errCode = b.Value();
        }
        else if (subType == wire::kSubUnitLeaveAckZocl)
        {
            ev.action = UnitEvent::Action::LeaveAck;
            ev.errCode = b.Value();
        }
        else
        {
            ev.action = UnitEvent::Action::TakenNotify;
            ev.slot = b.Value();
        }
        return ev;
    }

    case wire::kSubUnitAlterFeeZocl:
    {
        const auto w = ReadExactStruct<wire::UnitAlterFeeZocl>(payload, "UnitAlterFee[23,21]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UnitEvent::Action::AlterFee;
        ev.slot = w.Value().slot;
        ev.feeOrGauge = w.Value().feeGauge;
        return ev;
    }

    case wire::kSubUnitWeaponDurZocl:
    {
        const auto w = ReadExactStruct<wire::UnitWeaponDurZocl>(payload, "UnitWeaponDur[23,25]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UnitEvent::Action::WeaponDurability;
        ev.slot = w.Value().slot;
        ev.durability = w.Value().dur;
        return ev;
    }

    case wire::kSubUnitDestroyNotifyZocl:
    {
        const auto w = ReadExactStruct<wire::UnitDestroyZocl>(payload, "UnitDestroyNotify[23,27]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = UnitEvent::Action::DestroyedNotify;
        ev.slot = w.Value().slot;
        ev.feeOrGauge = w.Value().destroyFee;
        return ev;
    }

    default:
        return core::MakeError(std::format("Unit: unsupported subType {}", subType));
    }
}

} // namespace synaptix::net
