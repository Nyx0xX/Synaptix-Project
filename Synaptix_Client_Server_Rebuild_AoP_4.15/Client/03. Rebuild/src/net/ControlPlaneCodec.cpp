#include "net/ControlPlaneCodec.h"

#include "core/ByteReader.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
void ControlPlaneStreamDecoder::Push(std::span<const std::uint8_t> chunk)
{
    buffer_.insert(buffer_.end(), chunk.begin(), chunk.end());
}

core::Result<bool> ControlPlaneStreamDecoder::PopFrame(ControlPlaneFrame& out)
{
    if (buffer_.size() < sizeof(SynPacketHeader))
    {
        return false;
    }
    SynPacketHeader hdr{};
    std::memcpy(&hdr, buffer_.data(), sizeof(hdr));
    if (hdr.magic != SYN_PACKET_MAGIC)
    {
        return core::MakeError(
            std::format("ControlPlane: invalid magic 0x{:04X}", static_cast<unsigned>(hdr.magic)));
    }
    if (hdr.length > kMaxControlPlaneBody)
    {
        return core::MakeError(std::format("ControlPlane: body length {} exceeds max", hdr.length));
    }
    const std::size_t total = sizeof(SynPacketHeader) + static_cast<std::size_t>(hdr.length);
    if (buffer_.size() < total)
    {
        return false;
    }
    out.opcode = static_cast<Opcode>(hdr.opcode);
    out.body.assign(buffer_.begin() + sizeof(SynPacketHeader), buffer_.begin() + total);
    buffer_.erase(buffer_.begin(), buffer_.begin() + total);
    return true;
}

std::vector<std::uint8_t> EncodeControlPlanePacket(Opcode opcode, std::span<const std::uint8_t> body)
{
    SynPacketHeader hdr{};
    hdr.magic = SYN_PACKET_MAGIC;
    hdr.opcode = static_cast<std::uint16_t>(opcode);
    hdr.length = static_cast<std::uint32_t>(body.size());
    std::vector<std::uint8_t> out(sizeof(hdr) + body.size());
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    if (!body.empty())
    {
        std::memcpy(out.data() + sizeof(hdr), body.data(), body.size());
    }
    return out;
}

std::vector<std::uint8_t> EncodeUIConfigRequest(std::uint16_t version)
{
    UIConfigProtocol::Request req{version, 0};
    std::array<std::uint8_t, sizeof(req)> body{};
    std::memcpy(body.data(), &req, sizeof(req));
    return EncodeControlPlanePacket(Opcode::UIConfigRequest, body);
}

core::Result<std::vector<CreditEntry>> DecodeCreditsReply(std::span<const std::uint8_t> body)
{
    core::ByteReader r(body);
    std::int32_t count = 0;
    if (!r.Read(count) || count < 0 || count > 1024)
    {
        return core::MakeError("CreditsReply: invalid count");
    }
    std::vector<CreditEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t i = 0; i < count; ++i)
    {
        std::uint8_t roleLen = 0;
        if (!r.Read(roleLen) || r.Remaining() < roleLen)
        {
            return core::MakeError("CreditsReply: truncated role");
        }
        const auto roleBytes = r.ReadBytes(roleLen);
        std::uint8_t nameLen = 0;
        if (!r.Read(nameLen) || r.Remaining() < nameLen)
        {
            return core::MakeError("CreditsReply: truncated name");
        }
        const auto nameBytes = r.ReadBytes(nameLen);
        entries.push_back(CreditEntry{
            std::string(reinterpret_cast<const char*>(roleBytes.data()), roleBytes.size()),
            std::string(reinterpret_cast<const char*>(nameBytes.data()), nameBytes.size()),
        });
    }
    return entries;
}

core::Result<std::int32_t> DecodeMapCountReply(std::span<const std::uint8_t> body)
{
    core::ByteReader r(body);
    std::int32_t count = 0;
    if (!r.Read(count))
    {
        return core::MakeError("MapCountReply: truncated payload");
    }
    return count;
}

core::Result<std::vector<AnimusRankEntry>> DecodeAnimusRankReply(std::span<const std::uint8_t> body)
{
    core::ByteReader r(body);
    std::int32_t count = 0;
    if (!r.Read(count) || count < 0 || count > 256)
    {
        return core::MakeError("AnimusRankReply: invalid count");
    }
    std::vector<AnimusRankEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t i = 0; i < count; ++i)
    {
        AnimusRankEntry e{};
        if (!r.Read(e.rankId) || !r.Read(e.level))
        {
            return core::MakeError("AnimusRankReply: truncated entry");
        }
        entries.push_back(e);
    }
    return entries;
}

core::Result<std::vector<ClientModToggle>> DecodeClientConfigReply(std::span<const std::uint8_t> body)
{
    core::ByteReader r(body);
    std::int32_t count = 0;
    if (!r.Read(count) || count < 0 || count > 1024)
    {
        return core::MakeError("ClientConfigReply: invalid count");
    }
    std::vector<ClientModToggle> entries;
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t i = 0; i < count; ++i)
    {
        char nameBuf[32]{};
        std::uint8_t enabled = 0;
        if (!r.Read(nameBuf) || !r.Read(enabled))
        {
            return core::MakeError("ClientConfigReply: truncated entry");
        }
        const std::size_t len = strnlen(nameBuf, sizeof(nameBuf));
        entries.push_back(ClientModToggle{std::string(nameBuf, len), enabled != 0});
    }
    return entries;
}

core::Result<std::string> DecodeNullTerminatedReply(std::span<const std::uint8_t> body, std::size_t maxLen)
{
    if (body.empty())
    {
        return std::string{};
    }
    const std::string_view raw(reinterpret_cast<const char*>(body.data()), body.size());
    const std::size_t nul = raw.find('\0');
    const std::size_t len = std::min(maxLen, (nul == std::string_view::npos) ? raw.size() : nul);
    return std::string(raw.substr(0, len));
}

core::Result<float> DecodeCameraConfigReply(std::span<const std::uint8_t> body)
{
    core::ByteReader r(body);
    float maxDist = 500.0f;
    if (!r.Read(maxDist))
    {
        return core::MakeError("CameraConfigReply: truncated payload");
    }
    return maxDist;
}

core::Result<std::uint8_t> DecodeMaxStackConfigReply(std::span<const std::uint8_t> body)
{
    core::ByteReader r(body);
    std::uint8_t maxStack = 99;
    if (!r.Read(maxStack))
    {
        return core::MakeError("MaxStackConfigReply: truncated payload");
    }
    return maxStack;
}

core::Result<UIConfigProtocol::LobbyText> DecodeUIConfigReply(std::span<const std::uint8_t> body)
{
    UIConfigProtocol::LobbyText out;
    if (!UIConfigProtocol::Decode(reinterpret_cast<const char*>(body.data()), body.size(), out))
    {
        return core::MakeError("UIConfigReply: validation or decode failed");
    }
    return out;
}
} // namespace synaptix::net
