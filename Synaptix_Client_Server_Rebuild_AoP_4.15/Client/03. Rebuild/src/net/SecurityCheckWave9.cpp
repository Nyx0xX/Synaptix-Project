#include "net/SecurityCheckWave9.h"

#include "net/wire/WireCore.h"
#include "net/wire/WireWave9.h"

#include <cstring>
#include <format>

namespace synaptix::net
{

void ArmSpeedChallenge(SpeedHackSlotState& slot, const std::array<std::uint32_t, 4>& expectedKey,
                       std::uint32_t nowMs) noexcept
{
    slot.challengeIssuedAtMs = nowMs;
    slot.expectedKey = expectedKey;
    slot.challengeActive = true;
    slot.shouldDisconnect = false;
    slot.issueNextChallenge = false;
}

// sub_896FE0 (RF_Online_415.bin.c:710815-710947)
SecurityVerdict EvaluateControlSecurityMessage(SpeedHackSlotState& slot, std::uint8_t msgType, std::uint8_t subType,
                                               std::span<const std::uint8_t> payload, std::uint32_t nowMs)
{
    slot.shouldDisconnect = false;
    slot.issueNextChallenge = false;
    slot.diagnosticLog.clear();

    if (msgType == wire::kTypeKeepAlive)
    {
        if (subType == wire::kSubKeepAliveReq)
        {
            return SecurityVerdict::SendKeepAliveAck;
        }
        if (subType == wire::kSubKeepAliveAck2 || subType == wire::kSubKeepAliveAck3)
        {
            return SecurityVerdict::KeepAliveOk;
        }
        return SecurityVerdict::Ignored;
    }

    if (msgType != wire::kTypeSpeedChallenge)
    {
        return SecurityVerdict::Ignored;
    }

    if (payload.size() < sizeof(wire::SpeedChallengePayload))
    {
        slot.shouldDisconnect = true;
        slot.diagnosticLog = std::format("SH: {} (truncated)", slot.peerName);
        return SecurityVerdict::DisconnectKeyMismatch;
    }

    std::array<std::uint32_t, 4> payloadKey{};
    std::memcpy(payloadKey.data(), payload.data(), sizeof(payloadKey));

    if (subType == wire::kSubSpeedChallenge)
    {
        ArmSpeedChallenge(slot, payloadKey, nowMs);
        return SecurityVerdict::ChallengeStored;
    }

    if (subType != wire::kSubSpeedResponse)
    {
        return SecurityVerdict::Ignored;
    }

    if (payloadKey != slot.expectedKey)
    {
        slot.diagnosticLog = std::format("SH: {} (key)", slot.peerName);
        slot.shouldDisconnect = true;
        return SecurityVerdict::DisconnectKeyMismatch;
    }

    const std::uint32_t elapsedMs =
        (nowMs >= slot.challengeIssuedAtMs) ? (nowMs - slot.challengeIssuedAtMs) : 0u;
    if (elapsedMs < wire::kSpeedHackMaxIntervalMs)
    {
        ++slot.strikeCount;
        if (slot.strikeCount > wire::kSpeedHackMaxStrikes)
        {
            if (elapsedMs >= wire::kSpeedHackWarnMinMs)
            {
                slot.diagnosticLog = std::format("SH: {} (T:{}) O", slot.peerName, elapsedMs);
                return SecurityVerdict::GraceWarning;
            }
            slot.diagnosticLog = std::format("SH: {} (T:{}) X", slot.peerName, elapsedMs);
            slot.shouldDisconnect = true;
            return SecurityVerdict::DisconnectStrike;
        }
        if (elapsedMs < wire::kSpeedHackHardRejectMs)
        {
            slot.diagnosticLog = std::format("SH {} (T:{}) XX", slot.peerName, elapsedMs);
            slot.shouldDisconnect = true;
            return SecurityVerdict::DisconnectFast;
        }
    }

    slot.challengeActive = false;
    slot.issueNextChallenge = true;
    return SecurityVerdict::Passed;
}

} // namespace synaptix::net
