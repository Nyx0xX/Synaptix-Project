#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <utility>

namespace synaptix::net
{
core::Result<bool> ZoneSession::HandleWave7Message(const DecodedMessage& msg)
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

    if (msg.type == wire::kTypeSystem)
    {
        switch (msg.subType)
        {
        case wire::kSubMoveoutRes:
            return emitDecoded(DecodeMoveoutUserResult(msg.payload));
        case wire::kSubServerNotify:
            return emitDecoded(DecodeServerNotify(msg.payload));
        case wire::kSubNotArrangedChar:
            return emitDecoded(DecodeNotArrangedCharList(msg.payload));
        case wire::kSubAliveCharRes:
            return emitDecoded(DecodeAliveCharResult(msg.payload));
        default:
            return false;
        }
    }

    if (msg.type == wire::kTypeInit)
    {
        switch (msg.subType)
        {
        case wire::kSubForceDownloadRes:
            return emitDecoded(DecodeForceDownloadResult(msg.payload));
        case wire::kSubUnitDownloadRes:
            return emitDecoded(DecodeUnitDownloadResult(msg.payload));
        case wire::kSubAnimusDownloadRes:
            return emitDecoded(DecodeAnimusDownloadResult(msg.payload));
        case wire::kSubAnimusDestroy:
            return emitDecoded(DecodeAnimusDestroy(msg.payload));
        case wire::kSubTowerDestroy:
            return emitDecoded(DecodeTowerDestroy(msg.payload));
        case wire::kSubOtherMapOut:
            return emitDecoded(DecodePlayerMapOut(msg.payload));
        case wire::kSubLinkerDownloadRes:
            return emitDecoded(DecodeLinkerDownloadResult(msg.payload));
        case wire::kSubMacroDownloadRes:
            return emitDecoded(DecodeMacroDownloadResult(msg.payload));
        case wire::kSubAmpDownloadRes:
            return emitDecoded(DecodeAmpDownloadResult(msg.payload));
        default:
            return false;
        }
    }

    if (msg.type == wire::kTypeMove && msg.subType == wire::kSubAnimusMove)
    {
        return emitDecoded(DecodeAnimusMove(msg.payload));
    }

    return false;
}

core::Result<void> ZoneSession::SendAliveCharRequest(std::uint8_t slotIndex, std::uint32_t recordNum,
                                                     std::string_view avatorName, std::uint8_t checkFlag)
{
    if (state_ != ZoneState::CharListReceived)
    {
        return core::MakeError("ZoneSession::SendAliveCharRequest requires CharListReceived state");
    }
    const auto payload = EncodeAliveCharRequest(slotIndex, recordNum, avatorName, checkFlag);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeSystem, wire::kSubAliveCharReq, payload.Value());
}
} // namespace synaptix::net
