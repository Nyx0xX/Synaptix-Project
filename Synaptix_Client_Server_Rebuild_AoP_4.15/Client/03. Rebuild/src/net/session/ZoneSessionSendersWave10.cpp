#include "net/ZoneSession.h"

#include "net/WirePackets.h"

namespace synaptix::net
{

// sub_4379F0 (RF_Online_415.bin.c:161697-161771)
core::Result<std::size_t> ZoneSession::SendMultiWhisper(std::string_view rawCommand, std::string_view fallbackTarget)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendMultiWhisper requires FieldReady state");
    }
    const auto parsed = ParseWhisperCommand(rawCommand, fallbackTarget);
    if (!parsed)
    {
        return parsed.GetError();
    }

    std::vector<std::vector<std::uint8_t>> payloads;
    payloads.reserve(parsed.Value().recipients.size());
    for (const std::string& recipient : parsed.Value().recipients)
    {
        const auto encoded = EncodeChatWhisperRequest(recipient, parsed.Value().message);
        if (!encoded)
        {
            return encoded.GetError();
        }
        payloads.push_back(encoded.Value());
    }

    for (const auto& payload : payloads)
    {
        if (auto rc = SendEncrypted(wire::kTypeChat, wire::kSubChatWhisperReq, payload); !rc)
        {
            return rc.GetError();
        }
    }
    return payloads.size();
}

} // namespace synaptix::net
