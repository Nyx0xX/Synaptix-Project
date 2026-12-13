#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <utility>

namespace synaptix::net
{
core::Result<bool> ZoneSession::HandleWave4Message(const DecodedMessage& msg)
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
    case wire::kTypeInventory:
        return emitDecoded(DecodeItemArrangementPacket(msg.subType, msg.payload));

    case wire::kTypeJournal:
        return emitDecoded(DecodeJournalWave4Packet(msg.subType, msg.payload));

    case wire::kTypeItemTrade:
        return emitDecoded(DecodeStoreWave4Packet(msg.subType, msg.payload));

    case wire::kTypeMove:
        if (msg.subType == wire::kSubAnimusMove)
        {
            return false;
        }
        return emitDecoded(DecodePositionWave4Packet(msg.subType, msg.payload));

    case wire::kTypeGuild:
        return emitDecoded(DecodeGuildWave4Packet(msg.subType, msg.payload));

    default:
        return false;
    }
}
} // namespace synaptix::net
