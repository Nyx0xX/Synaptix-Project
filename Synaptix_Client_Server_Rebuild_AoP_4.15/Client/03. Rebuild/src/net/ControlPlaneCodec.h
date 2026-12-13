#pragma once

#include "core/Result.h"
#include "protocol/ModNames.h"
#include "protocol/Opcodes.h"
#include "protocol/Protocol.h"
#include "protocol/UIConfigProtocol.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
inline constexpr std::uint16_t kDefaultControlPlanePort = 10005;
inline constexpr std::uint32_t kMaxControlPlaneBody = 1024u * 1024u;

struct ControlPlaneFrame
{
    Opcode opcode = Opcode::Heartbeat;
    std::vector<std::uint8_t> body;
};

struct CreditEntry
{
    std::string role;
    std::string name;
};

struct AnimusRankEntry
{
    std::uint8_t rankId = 0;
    std::uint8_t level = 0;
};

struct ClientModToggle
{
    std::string name;
    bool enabled = false;
};

// Accumulates TCP bytes and extracts `SynPacketHeader` (`0x5359`) + body frames.
class ControlPlaneStreamDecoder
{
public:
    void Push(std::span<const std::uint8_t> chunk);
    [[nodiscard]] core::Result<bool> PopFrame(ControlPlaneFrame& out);
    void Reset() noexcept { buffer_.clear(); }

private:
    std::vector<std::uint8_t> buffer_;
};

[[nodiscard]] std::vector<std::uint8_t> EncodeControlPlanePacket(Opcode opcode,
                                                                 std::span<const std::uint8_t> body = {});
[[nodiscard]] std::vector<std::uint8_t> EncodeUIConfigRequest(std::uint16_t version = UIConfigProtocol::Version);

[[nodiscard]] core::Result<std::vector<CreditEntry>> DecodeCreditsReply(std::span<const std::uint8_t> body);
[[nodiscard]] core::Result<std::int32_t> DecodeMapCountReply(std::span<const std::uint8_t> body);
[[nodiscard]] core::Result<std::vector<AnimusRankEntry>> DecodeAnimusRankReply(std::span<const std::uint8_t> body);
[[nodiscard]] core::Result<std::vector<ClientModToggle>> DecodeClientConfigReply(std::span<const std::uint8_t> body);
[[nodiscard]] core::Result<std::string> DecodeNullTerminatedReply(std::span<const std::uint8_t> body,
                                                                  std::size_t maxLen);
[[nodiscard]] core::Result<float> DecodeCameraConfigReply(std::span<const std::uint8_t> body);
[[nodiscard]] core::Result<std::uint8_t> DecodeMaxStackConfigReply(std::span<const std::uint8_t> body);
[[nodiscard]] core::Result<UIConfigProtocol::LobbyText> DecodeUIConfigReply(std::span<const std::uint8_t> body);
} // namespace synaptix::net
