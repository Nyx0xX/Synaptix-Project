#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <format>
#include <string_view>

namespace synaptix::net
{
namespace
{
core::Result<void> CheckFieldReadyWave8(ZoneState state, std::string_view method)
{
    if (state != ZoneState::FieldReady)
    {
        return core::MakeError(std::format("ZoneSession::{} requires FieldReady state", method));
    }
    return {};
}
} // namespace

// [3, 37] InitMsg_PlayerRevivalRequest_clzo — sub_558910 (RF_Online_415.bin.c:323918)
core::Result<void> ZoneSession::SendPlayerRevival()
{
    if (auto ok = CheckFieldReadyWave8(state_, "SendPlayerRevival"); !ok)
    {
        return ok.GetError();
    }
    const auto payload = EncodePlayerRevivalRequest();
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeInit, wire::kSubPlayerRevivalReq, payload.Value());
}

// [3, 41] InitMsg_ExitWorldRequest_clzo — sub_55E850 (RF_Online_415.bin.c:326853)
core::Result<void> ZoneSession::SendExitWorld()
{
    if (state_ != ZoneState::CharListReceived && state_ != ZoneState::SelCharSent &&
        state_ != ZoneState::FieldDownloadSent && state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendExitWorld requires an authenticated encrypted ZoneServer session");
    }
    const auto payload = EncodeExitWorldRequest();
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeInit, wire::kSubExitWorldReq, payload.Value());
}

// [13, 36] InitMsg_MacroRequest_clzo — sub_55F160 (RF_Online_415.bin.c:327223)
core::Result<void> ZoneSession::SendInitMacroSave(const MacroDownloadEvent& macroData)
{
    if (auto ok = CheckFieldReadyWave8(state_, "SendInitMacroSave"); !ok)
    {
        return ok.GetError();
    }
    const auto payload = EncodeInitMacroRequest(macroData);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeInventory, wire::kSubInitMacroReq, payload.Value());
}

// [13, 103] UIMsg_PatriarchShoutMsgLoadRequest_clzo — sub_55F3B0 (RF_Online_415.bin.c:327298)
core::Result<void> ZoneSession::SendPatriarchShoutMsgLoad(std::uint8_t flag, std::string_view message)
{
    if (auto ok = CheckFieldReadyWave8(state_, "SendPatriarchShoutMsgLoad"); !ok)
    {
        return ok.GetError();
    }
    const auto payload = EncodePatriarchShoutMsgLoadRequest(flag, message);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeInventory, wire::kSubPatriarchShoutMsgLoadReq, payload.Value());
}

// [13, 115] Patriarch candidate pledge — sub_55F4E0 (RF_Online_415.bin.c:327328)
core::Result<void> ZoneSession::SendPatriarchCandidatePledge(std::uint8_t mode, std::string_view characterName,
                                                             std::string_view pledgeText)
{
    if (auto ok = CheckFieldReadyWave8(state_, "SendPatriarchCandidatePledge"); !ok)
    {
        return ok.GetError();
    }
    const auto payload = EncodePatriarchCandidatePledgeRequest(mode, characterName, pledgeText);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeInventory, wire::kSubPatriarchCandidatePledgeReq, payload.Value());
}

} // namespace synaptix::net
