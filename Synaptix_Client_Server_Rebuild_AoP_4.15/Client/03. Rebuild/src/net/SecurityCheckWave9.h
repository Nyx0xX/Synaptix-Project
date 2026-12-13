#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace synaptix::net
{

enum class SecurityVerdict : std::uint8_t
{
    Ignored = 0,
    SendKeepAliveAck = 1,
    KeepAliveOk = 2,
    ChallengeStored = 3,
    Passed = 4,
    GraceWarning = 5,
    DisconnectStrike = 6,
    DisconnectFast = 7,
    DisconnectKeyMismatch = 8,
};

/// 1:1 parity state for legacy CNetwork SpeedHack / KeepAlive verification (sub_896FE0, .c:710815-710947).
struct SpeedHackSlotState
{
    std::string peerName;
    std::uint32_t challengeIssuedAtMs = 0; // v9[26] / v3[25]
    std::uint8_t strikeCount = 0;          // *(slot + 108)
    bool challengeActive = false;          // *(slot + 109)
    std::array<std::uint32_t, 4> expectedKey{}; // slot + 112 (16 bytes)
    bool shouldDisconnect = false;
    bool issueNextChallenge = false;
    std::string diagnosticLog;
};

/// Records an outgoing SpeedChallenge window (`sub_896DE0` / `sub_896FE0` [102,2]).
void ArmSpeedChallenge(SpeedHackSlotState& slot, const std::array<std::uint32_t, 4>& expectedKey,
                       std::uint32_t nowMs) noexcept;

/// Evaluates `[101, *]` keepalive and `[102, *]` speedhack handshake messages (`sub_896FE0`, `.c:710815`).
[[nodiscard]] SecurityVerdict EvaluateControlSecurityMessage(SpeedHackSlotState& slot, std::uint8_t msgType,
                                                             std::uint8_t subType,
                                                             std::span<const std::uint8_t> payload,
                                                             std::uint32_t nowMs);

} // namespace synaptix::net
