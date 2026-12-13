#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <utility>

namespace synaptix::net
{
core::Result<bool> ZoneSession::HandleWave3Message(const DecodedMessage& msg)
{
    auto emitDecoded = [this](auto result) -> core::Result<bool>
    {
        if (!result)
        {
            return result.GetError();
        }
        EmitEvent(std::move(result).TakeValue());
        return true;
    };

    switch (msg.type)
    {
    case wire::kTypeNotify:
        return emitDecoded(DecodeNotifyPacket(msg.subType, msg.payload));

    case wire::kTypeBilling:
        return emitDecoded(DecodeBillingPacket(msg.subType, msg.payload));

    case wire::kTypeAssist:
        if (msg.subType == wire::kSubAssistSetFp || msg.subType == wire::kSubAssistHpTick ||
            msg.subType == wire::kSubAssistFpTick || msg.subType == wire::kSubAssistSetDp)
        {
            auto tick = DecodeAssistVitalTick(msg.payload);
            if (!tick)
            {
                return tick.GetError();
            }
            VitalsChangedEvent vitals;
            if (msg.subType == wire::kSubAssistSetFp)
                vitals.fp = tick.Value();
            else if (msg.subType == wire::kSubAssistHpTick)
                vitals.hp = tick.Value();
            else if (msg.subType == wire::kSubAssistFpTick)
                vitals.sp = tick.Value();
            else
                vitals.dp = tick.Value();
            EmitEvent(vitals);
            return true;
        }
        return emitDecoded(DecodeAssistPacket(msg.subType, msg.payload));

    case wire::kTypeAttack:
        return emitDecoded(DecodeCombatExtendedPacket(msg.subType, msg.payload, config_.wireMode));

    case wire::kTypeMap:
        return emitDecoded(DecodeMapExtendedPacket(msg.subType, msg.payload));

    case wire::kTypeChat:
        return emitDecoded(DecodeChatExtendedPacket(msg.subType, msg.payload));

    case wire::kTypeParty:
        return emitDecoded(DecodePartyExtendedPacket(msg.subType, msg.payload));

    case wire::kTypeHolySys:
        return emitDecoded(DecodeHskWarPacket(msg.subType, msg.payload));

    case wire::kTypeBattleDungeon:
        return emitDecoded(DecodeBattleDungeonPacket(msg.subType, msg.payload));

    case wire::kTypeTrunk:
        return emitDecoded(DecodeTrunkPacket(msg.subType, msg.payload));

    case wire::kTypeTrade:
    {
        auto r = DecodeTradeP2pPacket(msg.subType, msg.payload);
        if (!r)
        {
            return r.GetError();
        }
        if (r.Value().action == TradeP2pEvent::Action::SessionStarted)
        {
            pendingTradeCodeKey_ = r.Value().codeKey;
        }
        EmitEvent(std::move(r).TakeValue());
        return true;
    }

    case wire::kTypeUts:
        return emitDecoded(DecodeUtsPacket(msg.subType, msg.payload));

    case wire::kTypeItem:
        return emitDecoded(DecodeItemWave3Packet(msg.subType, msg.payload));

    case wire::kTypeResource:
        return emitDecoded(DecodeResourcePacket(msg.subType, msg.payload));

    case wire::kTypeCashShop:
        return emitDecoded(DecodeCashShopPacket(msg.subType, msg.payload));

    default:
        return false;
    }
}
} // namespace synaptix::net
