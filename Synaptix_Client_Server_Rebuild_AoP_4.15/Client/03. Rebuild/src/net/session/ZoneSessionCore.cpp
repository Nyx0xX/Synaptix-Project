#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <utility>

namespace synaptix::net
{
namespace
{
std::string ReadFixedStringTrimmed(const char* data, std::size_t cap)
{
    if (data == nullptr || cap == 0)
    {
        return {};
    }
    const void* nul = std::memchr(data, 0, cap);
    const std::size_t len = nul != nullptr ? static_cast<std::size_t>(static_cast<const char*>(nul) - data) : cap;
    return std::string(data, len);
}

template <class T> std::span<const std::uint8_t> AsSpan(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

bool IsUnknownSubTypeError(std::string_view msg) noexcept
{
    return msg.find("unknown subType") != std::string_view::npos ||
           msg.find("unsupported subtype") != std::string_view::npos ||
           msg.find("unsupported subType") != std::string_view::npos;
}
} // namespace

ZoneSession::ZoneSession(ITransport& transport, ZoneSessionConfig config) : transport_(transport), config_(config)
{
    // Native CNetMsgProcessor_Base lifecycle (sub_55F7A0 ctor, sub_55F830 SendNetMessage, sub_896220 CalcCodeKey).
    if (config_.speedChallengeDelayMs < kMinSafeChallengeDelayMs)
    {
        // Enforce safe margin above the ZoneServer's 4500-4700 ms anti-speedhack threshold.
        config_.speedChallengeDelayMs = kMinSafeChallengeDelayMs;
    }
    aes_.InitNativeClientKeys();
    decoder_.SetEncrypted(true, &aes_);
    outboundTokens_ = static_cast<double>(config_.outboundBucketCapacity);
}

const char* ZoneSession::StateName(ZoneState state) noexcept
{
    switch (state)
    {
    case ZoneState::Disconnected:
        return "Disconnected";
    case ZoneState::SecureInitSent:
        return "SecureInitSent";
    case ZoneState::ResponseSent:
        return "ResponseSent";
    case ZoneState::EnterWorldSent:
        return "EnterWorldSent";
    case ZoneState::InWorld:
        return "InWorld";
    case ZoneState::CharListSent:
        return "CharListSent";
    case ZoneState::CharListReceived:
        return "CharListReceived";
    case ZoneState::SelCharSent:
        return "SelCharSent";
    case ZoneState::FieldDownloadSent:
        return "FieldDownloadSent";
    case ZoneState::FieldReady:
        return "FieldReady";
    case ZoneState::Rejected:
        return "Rejected";
    }
    return "Unknown";
}

core::Result<void> ZoneSession::BeginConnect(const DefaultSetData& handoff, std::uint64_t nowMs)
{
    ResetForReconnect();
    handoff_ = handoff;
    lastTokenRefillMs_ = nowMs;

    const core::Result<void> connected = transport_.Connect(handoff.serverIp, handoff.serverPort);
    if (!connected)
    {
        FailState(connected.GetError().message);
        return connected.GetError();
    }

    lastKeepAliveSentMs_ = nowMs;
    fieldReplies_ = 0;
    if (config_.directEnterWorld)
    {
        return SendEnterWorldRequest();
    }
    const std::uint8_t initPayload = 1;
    const core::Result<void> sent =
        SendEncrypted(wire::kTypeAntiTamper, wire::kSubSecureInit, std::span<const std::uint8_t>(&initPayload, 1));
    if (!sent)
    {
        FailState(sent.GetError().message);
        return sent.GetError();
    }
    state_ = ZoneState::SecureInitSent;
    return {};
}

core::Result<void> ZoneSession::SendEnterWorldRequest()
{
    wire::EnterWorldRequestZone enter{};
    enter.accountSerial = handoff_.accountSerial;
    const std::array<std::uint32_t, 4> key = CalcCodeKey(handoff_.masterKey);
    for (std::size_t i = 0; i < 4; ++i)
    {
        enter.masterKey[i] = key[i];
    }
    enter.fullMode = 1;
    enter.protocolVer = config_.protocolVer;
    std::memcpy(enter.clientVerCheckKey, wire::kNativeVerCheckKey, sizeof(enter.clientVerCheckKey));
    const core::Result<void> sent = SendEncrypted(wire::kTypeSystem, wire::kSubEnterWorldReq, AsSpan(enter));
    if (!sent)
    {
        FailState(sent.GetError().message);
        return sent.GetError();
    }
    state_ = ZoneState::EnterWorldSent;
    return {};
}

core::Result<void> ZoneSession::SendFieldDownloadBurst()
{
    // Witnessed 10-packet post-character-select burst (GateSession.h:108-123 & RF_Online_415.bin.c).
    struct BurstStep
    {
        std::uint8_t subType;
        std::uint8_t payloadLen;
        std::uint8_t payloadByte;
    };
    static constexpr BurstStep kBurst[10] = {
        {wire::kSubBaseDownloadReq, 0, 0},    // [3,3] _base_download_request_clzo
        {wire::kSubInvenDownloadReq, 0, 0},   // [3,5] _inven_download_request_clzo
        {wire::kSubForceDownloadReq, 0, 0},   // [3,9] force download
        {wire::kSubSkillDownloadReq, 0, 0},   // [3,7] skill/misc download
        {wire::kSubQuestDownloadReq, 0, 0},   // [3,11] _quest_download_request_clzo
        {wire::kSubSpecialDownloadReq, 0, 0}, // [3,13] _special_download_request_clzo
        {wire::kSubAmpDownloadReq, 0, 0},     // [3,54] AMP download
        {wire::kSubResListDownloadReq, 0, 0}, // [3,46] resource/store list trigger
        {wire::kSubMacroReq, 1, 0},           // [3,49] _macro_request_clzo
        {wire::kSubNewPosStartReq, 1, 0},     // [3,1] _new_pos_start_request_clzo
    };
    for (const BurstStep& step : kBurst)
    {
        const std::span<const std::uint8_t> body = step.payloadLen == 1
                                                       ? std::span<const std::uint8_t>(&step.payloadByte, 1)
                                                       : std::span<const std::uint8_t>{};
        const core::Result<void> sent = SendEncrypted(wire::kTypeInit, step.subType, body);
        if (!sent)
        {
            FailState(sent.GetError().message);
            return sent.GetError();
        }
    }
    state_ = ZoneState::FieldDownloadSent;
    return {};
}

core::Result<void> ZoneSession::SelectCharacter(std::uint8_t slotIndex)
{
    if (state_ != ZoneState::CharListReceived)
    {
        return core::MakeError(std::format("ZoneSession::SelectCharacter invalid in state {}", StateName(state_)));
    }
    wire::SelCharRequestZone req{};
    req.slotIndex = slotIndex;
    const core::Result<void> sent = SendEncrypted(wire::kTypeSystem, wire::kSubSelCharReq, AsSpan(req));
    if (!sent)
    {
        FailState(sent.GetError().message);
        return sent.GetError();
    }
    state_ = ZoneState::SelCharSent;
    return {};
}

core::Result<void> ZoneSession::SendCreateCharacter(const CharCreateRequest& req)
{
    if (state_ != ZoneState::CharListReceived)
    {
        return core::MakeError("ZoneSession::SendCreateCharacter requires CharListReceived state");
    }
    const auto payload = EncodeAddCharRequest(req);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeSystem, wire::kSubAddCharReq, payload.Value());
}

core::Result<void> ZoneSession::SendDeleteCharacter(std::uint8_t slotIndex)
{
    if (state_ != ZoneState::CharListReceived)
    {
        return core::MakeError("ZoneSession::SendDeleteCharacter requires CharListReceived state");
    }
    return SendEncrypted(wire::kTypeSystem, wire::kSubDelCharReq, EncodeDelCharRequest(slotIndex));
}

core::Result<void> ZoneSession::Tick(std::uint64_t nowMs)
{
    if (state_ == ZoneState::Disconnected || state_ == ZoneState::Rejected)
    {
        return {};
    }
    RefillOutboundTokens(nowMs);

    std::array<std::uint8_t, 16384> chunk{};
    for (;;)
    {
        const core::Result<std::size_t> recv = transport_.Receive(chunk);
        if (!recv)
        {
            FailState(recv.GetError().message);
            return recv.GetError();
        }
        if (recv.Value() == 0)
        {
            break;
        }
        decoder_.PushBytes(std::span<const std::uint8_t>(chunk.data(), recv.Value()));
        for (;;)
        {
            DecodedMessage msg;
            const core::Result<bool> next = decoder_.NextMessage(msg);
            if (!next)
            {
                ++stats_.malformedPacketsDropped;
                stats_.lastErrorDetail = next.GetError().message;
                FailState(next.GetError().message);
                return next.GetError();
            }
            if (!next.Value())
            {
                break;
            }
            msgCountedDropped_ = false;
            const core::Result<void> handled = HandleMessage(msg, nowMs);
            if (!handled)
            {
                const std::string& errMsg = handled.GetError().message;
                if (state_ == ZoneState::Rejected)
                {
                    ++stats_.malformedPacketsDropped;
                    stats_.lastErrorDetail = errMsg;
                    return handled.GetError();
                }
                if (IsUnknownSubTypeError(errMsg))
                {
                    RecordUnknownPacket(msg);
                    if (state_ >= ZoneState::InWorld)
                    {
                        continue;
                    }
                    return handled.GetError();
                }
                ++stats_.malformedPacketsDropped;
                stats_.lastErrorDetail = errMsg;
                if (state_ >= ZoneState::InWorld)
                {
                    continue;
                }
                return handled.GetError();
            }
            if (!msgCountedDropped_)
            {
                ++stats_.packetsDecodedByType[msg.type];
            }
            if (state_ == ZoneState::Rejected)
            {
                break;
            }
        }
    }

    if (state_ == ZoneState::Rejected || !transport_.IsConnected())
    {
        return {};
    }

    // Native `[102, 2]` -> `[102, 3]` anti-speedhack gate: never reply before `speedChallengeDelayMs` (>= 4850 ms).
    if (challengePending_ && nowMs >= challengeReceivedAtMs_ &&
        (nowMs - challengeReceivedAtMs_) >= config_.speedChallengeDelayMs)
    {
        wire::SpeedChallengePayload resp{};
        for (std::size_t i = 0; i < 4; ++i)
        {
            resp.key[i] = pendingChallengeKey_[i];
        }
        const core::Result<void> sent = SendEncrypted(wire::kTypeSpeedChallenge, wire::kSubSpeedResponse, AsSpan(resp));
        if (!sent)
        {
            FailState(sent.GetError().message);
            return sent.GetError();
        }
        challengePending_ = false;
        ++speedResponsesSent_;
        lastKeepAliveSentMs_ = nowMs;
        if (!pingProbeInFlight_)
        {
            lastPingProbeSentMs_ = nowMs;
            pingProbeInFlight_ = true;
        }
    }

    // Native idle keepalive `[101, 1]` every > 2500 ms.
    if (nowMs >= lastKeepAliveSentMs_ && (nowMs - lastKeepAliveSentMs_) >= config_.keepAliveIntervalMs)
    {
        const std::uint8_t keepAliveByte = 0;
        const core::Result<void> sent =
            SendEncrypted(wire::kTypeKeepAlive, wire::kSubKeepAlive, std::span<const std::uint8_t>(&keepAliveByte, 1));
        if (!sent)
        {
            FailState(sent.GetError().message);
            return sent.GetError();
        }
        lastKeepAliveSentMs_ = nowMs;
        ++keepAlivesSent_;
        if (!pingProbeInFlight_)
        {
            lastPingProbeSentMs_ = nowMs;
            pingProbeInFlight_ = true;
        }
    }

    // Rate-limit `[3,30]` shape requests so mass-bot spawns never flood the server recv queue.
    if (state_ == ZoneState::FieldReady && !pendingShapeRequests_.empty() &&
        (lastShapeDispatchMs_ == 0 || nowMs - lastShapeDispatchMs_ >= 20u))
    {
        lastShapeDispatchMs_ = nowMs;
        for (int sentCount = 0; sentCount < 8 && !pendingShapeRequests_.empty(); ++sentCount)
        {
            const std::uint16_t idx = pendingShapeRequests_.front();
            pendingShapeRequests_.pop_front();
            if (const auto r = SendOtherShapeRequest(idx, 0, 0); !r)
            {
                return r;
            }
        }
    }

    return {};
}

void ZoneSession::MaybeAutoRequestShape(std::uint16_t netIndex, std::uint32_t serial)
{
    if (!config_.autoRequestShapes || state_ != ZoneState::FieldReady || serial == 0 || serial == worldSerial_ ||
        netIndex == 0xFFFFu)
    {
        return;
    }
    const auto it = requestedShapeSerialByIndex_.find(netIndex);
    if (it != requestedShapeSerialByIndex_.end() && it->second == serial)
    {
        return;
    }
    requestedShapeSerialByIndex_[netIndex] = serial;
    pendingShapeRequests_.push_back(netIndex);
}

core::Result<void> ZoneSession::SendNewPosStartRequest(std::uint8_t mapInMode)
{
    newPosAcked_ = false;
    return SendEncrypted(wire::kTypeInit, wire::kSubNewPosStartReq, std::span<const std::uint8_t>(&mapInMode, 1));
}

void ZoneSession::RecordVisitedMap(std::uint16_t mapIndex)
{
    for (const std::uint16_t m : visitedMaps_)
    {
        if (m == mapIndex)
        {
            return;
        }
    }
    visitedMaps_.push_back(mapIndex);
}

core::Result<void> ZoneSession::ApplyMapTransition(const MapTransitionResult& res)
{
    lastMapTransitionRet_ = res.retCode;
    if (res.retCode != 0)
    {
        return {};
    }
    baseDownload_.mapIndex = res.mapIndex;
    baseDownload_.position = res.startPos;
    ++mapChanges_;
    requestedShapeSerialByIndex_.clear();
    pendingShapeRequests_.clear();
    RecordVisitedMap(baseDownload_.mapIndex);
    EmitEvent(MapChangedEvent{baseDownload_.mapIndex, res.startPos, res.mapInMode});
    return SendNewPosStartRequest(res.mapInMode);
}

void ZoneSession::DrainEvents(std::vector<ZoneEvent>& out)
{
    out.insert(out.end(), std::make_move_iterator(events_.begin()), std::make_move_iterator(events_.end()));
    events_.clear();
}

void ZoneSession::Disconnect() noexcept
{
    transport_.Close();
    decoder_.Reset();
    state_ = ZoneState::Disconnected;
    challengePending_ = false;
    characters_.clear();
    baseDownload_ = {};
    worldSerial_ = 0;
    newPosAcked_ = false;
    newPosAckCount_ = 0;
    mapChanges_ = 0;
    lastMapTransitionRet_ = 0;
    shapeRepliesReceived_ = 0;
    pendingPartyInviterIndex_ = 0;
    pendingPartyInviterSerial_ = 0;
    requestedShapeSerialByIndex_.clear();
    pendingShapeRequests_.clear();
    lastShapeDispatchMs_ = 0;
    visitedMaps_.clear();
    error_.clear();
}

void ZoneSession::ResetForReconnect() noexcept
{
    Disconnect();
    handoff_ = {};
    aes_.InitNativeClientKeys();
    decoder_.SetEncrypted(true, &aes_);
    decoder_.Reset();
    lastKeepAliveSentMs_ = 0;
    keepAlivesSent_ = 0;
    pendingChallengeKey_ = {};
    challengeReceivedAtMs_ = 0;
    speedResponsesSent_ = 0;
    fieldReplies_ = 0;
    combatPacketsReceived_ = 0;
    invenItemsDownloaded_ = 0;
    questsDownloaded_ = 0;
    pendingTradeCodeKey_ = {};
    events_.clear();
    stats_ = {};
    msgCountedDropped_ = false;
    outboundTokens_ = static_cast<double>(config_.outboundBucketCapacity);
    lastTokenRefillMs_ = 0;
    lastPingProbeSentMs_ = 0;
    pingProbeInFlight_ = false;
}

core::Result<void> ZoneSession::SendPingProbe(std::uint64_t nowMs)
{
    if (state_ == ZoneState::Disconnected || state_ == ZoneState::Rejected)
    {
        return core::MakeError("ZoneSession::SendPingProbe requires active session");
    }
    const std::uint8_t keepAliveByte = 0;
    const core::Result<void> sent =
        SendEncrypted(wire::kTypeKeepAlive, wire::kSubKeepAlive, std::span<const std::uint8_t>(&keepAliveByte, 1));
    if (!sent)
    {
        return sent.GetError();
    }
    lastKeepAliveSentMs_ = nowMs;
    ++keepAlivesSent_;
    lastPingProbeSentMs_ = nowMs;
    pingProbeInFlight_ = true;
    return {};
}

void ZoneSession::SetOutboundRateLimit(bool enabled, std::uint32_t capacity, std::uint32_t tokensPerSec) noexcept
{
    config_.enableOutboundRateLimit = enabled;
    config_.outboundBucketCapacity = capacity;
    config_.outboundTokensPerSec = tokensPerSec;
    outboundTokens_ = static_cast<double>(capacity);
}

bool ZoneSession::IsCriticalOutboundPacket(std::uint8_t type, std::uint8_t subType) noexcept
{
    (void)subType;
    switch (type)
    {
    case wire::kTypeSystem:
    case wire::kTypeInit:
    case wire::kTypeMove:
    case wire::kTypeAttack:
    case wire::kTypeMap:
    case wire::kTypeEffect:
    case wire::kTypeAssist:
    case wire::kTypeAntiTamper:
    case wire::kTypeKeepAlive:
    case wire::kTypeSpeedChallenge:
        return true;
    default:
        return false;
    }
}

void ZoneSession::RefillOutboundTokens(std::uint64_t nowMs) noexcept
{
    if (config_.outboundBucketCapacity == 0)
    {
        outboundTokens_ = 0.0;
        lastTokenRefillMs_ = nowMs;
        return;
    }
    if (lastTokenRefillMs_ == 0)
    {
        lastTokenRefillMs_ = nowMs;
        return;
    }
    if (nowMs > lastTokenRefillMs_)
    {
        const double elapsedSec = static_cast<double>(nowMs - lastTokenRefillMs_) / 1000.0;
        const double cap = static_cast<double>(config_.outboundBucketCapacity);
        outboundTokens_ = (std::min)(cap, outboundTokens_ + elapsedSec * static_cast<double>(config_.outboundTokensPerSec));
        lastTokenRefillMs_ = nowMs;
    }
}

void ZoneSession::RecordRttSample(std::uint32_t rttMs) noexcept
{
    stats_.lastPingMs = rttMs;
    ++stats_.pingSamples;
    if (stats_.pingSamples == 1)
    {
        stats_.minPingMs = rttMs;
        stats_.maxPingMs = rttMs;
        stats_.avgPingMs = rttMs;
    }
    else
    {
        stats_.minPingMs = (std::min)(stats_.minPingMs, rttMs);
        stats_.maxPingMs = (std::max)(stats_.maxPingMs, rttMs);
        stats_.avgPingMs = static_cast<std::uint32_t>((static_cast<std::uint64_t>(stats_.avgPingMs) * 7u + rttMs) / 8u);
    }
}

core::Result<void> ZoneSession::SendEncrypted(std::uint8_t type, std::uint8_t subType,
                                              std::span<const std::uint8_t> payload)
{
    if (config_.enableOutboundRateLimit && !IsCriticalOutboundPacket(type, subType))
    {
        if (outboundTokens_ < 1.0)
        {
            ++stats_.rateLimitedPacketsDropped;
            stats_.lastErrorDetail = std::format("ZoneSession: outbound rate limit dropped [{},{}]", type, subType);
            return core::MakeError(stats_.lastErrorDetail);
        }
        outboundTokens_ -= 1.0;
    }
    const std::vector<std::uint8_t> wireBytes = BuildEncryptedFrame(aes_, type, subType, payload);
    if (wireBytes.empty())
    {
        return core::MakeError("ZoneSession: frame exceeds 65535-byte wire limit");
    }
    return transport_.Send(wireBytes);
}

core::Result<void> ZoneSession::HandleHandshake(const DecodedMessage& msg)
{
    if (msg.type == wire::kTypeAntiTamper && msg.subType == wire::kSubSecureChallenge)
    {
        if (msg.payload.size() < sizeof(wire::AhnHsTransBuffer))
        {
            FailState("AntiTamper[98,2]: truncated challenge");
            return core::MakeError(error_);
        }
        wire::AhnHsTransBuffer response{};
        const std::size_t copyBytes = std::min(msg.payload.size(), sizeof(response));
        std::memcpy(&response, msg.payload.data(), copyBytes);
        const core::Result<void> sent =
            SendEncrypted(wire::kTypeAntiTamper, wire::kSubSecureResponse, AsSpan(response));
        if (!sent)
        {
            FailState(sent.GetError().message);
            return sent.GetError();
        }
        state_ = ZoneState::ResponseSent;
        return {};
    }

    if (msg.type == wire::kTypeAntiTamper && msg.subType == wire::kSubSecureResult)
    {
        if (msg.payload.empty() || msg.payload[0] != 102u)
        {
            const std::uint8_t code = msg.payload.empty() ? 0 : msg.payload[0];
            FailState(std::format("AntiTamper[98,4]: rejected with code {}", code));
            return core::MakeError(error_);
        }
        return SendEnterWorldRequest();
    }

    if (msg.type == wire::kTypeSystem && msg.subType == wire::kSubEnterWorldRes)
    {
        if (msg.payload.size() < sizeof(wire::EnterWorldResultZone))
        {
            FailState("EnterWorldResult[1,2]: truncated payload");
            return core::MakeError(error_);
        }
        wire::EnterWorldResultZone res{};
        std::memcpy(&res, msg.payload.data(), sizeof(res));
        if (res.result != 0)
        {
            FailState(std::format("EnterWorldResult[1,2]: rejected result={}", res.result));
            return core::MakeError(error_);
        }
        state_ = ZoneState::InWorld;
        const core::Result<void> sent = SendEncrypted(wire::kTypeSystem, wire::kSubRegedCharReq, {});
        if (!sent)
        {
            FailState(sent.GetError().message);
            return sent.GetError();
        }
        state_ = ZoneState::CharListSent;
        return {};
    }

    if (msg.type == wire::kTypeSystem && msg.subType == wire::kSubRegedCharRes)
    {
        if (msg.payload.size() < sizeof(wire::RegedCharResultZone))
        {
            FailState("RegedCharResult[1,9]: truncated payload");
            return core::MakeError(error_);
        }
        wire::RegedCharResultZone res{};
        std::memcpy(&res, msg.payload.data(), sizeof(res));
        if (res.retCode != 0)
        {
            FailState(std::format("RegedCharResult[1,9]: rejected retCode={}", res.retCode));
            return core::MakeError(error_);
        }
        characters_.clear();
        const std::size_t count = std::min<std::size_t>(res.charNum, 3);
        for (std::size_t i = 0; i < count; ++i)
        {
            const wire::RegedAvatorDb& src = res.regedList[i];
            CharacterSlotSummary summary;
            summary.name = ReadFixedStringTrimmed(src.avatorName, sizeof(src.avatorName));
            summary.recordNum = src.recordNum;
            summary.raceSexCode = src.raceSexCode;
            summary.slotIndex = src.slotIndex;
            summary.classCode = ReadFixedStringTrimmed(src.classCode, sizeof(src.classCode));
            summary.level = src.level;
            summary.dalant = src.dalant;
            summary.gold = src.gold;
            summary.baseShape = src.baseShape;
            for (std::size_t slot = 0; slot < 8; ++slot)
            {
                summary.equipKey[slot] = src.equipKey[slot].itemIndex;
                summary.equipLv[slot] = src.equipLv[slot];
            }
            characters_.push_back(std::move(summary));
        }
        state_ = ZoneState::CharListReceived;

        if (config_.autoSelectChar)
        {
            if (characters_.empty())
            {
                FailState("RegedCharResult[1,9]: no characters available for auto-select");
                return core::MakeError(error_);
            }
            std::uint8_t chosenSlot = characters_.front().slotIndex;
            for (const CharacterSlotSummary& ch : characters_)
            {
                if (ch.slotIndex == config_.preferredSlot)
                {
                    chosenSlot = ch.slotIndex;
                    break;
                }
            }
            return SelectCharacter(chosenSlot);
        }
        return {};
    }

    if (msg.type == wire::kTypeSystem && msg.subType == wire::kSubAddCharRes)
    {
        auto r = DecodeAddCharResult(msg.payload);
        if (!r)
        {
            return r.GetError();
        }
        EmitEvent(std::move(r).TakeValue());
        return {};
    }

    if (msg.type == wire::kTypeSystem && msg.subType == wire::kSubDelCharRes)
    {
        auto r = DecodeDelCharResult(msg.payload);
        if (!r)
        {
            return r.GetError();
        }
        EmitEvent(std::move(r).TakeValue());
        return {};
    }

    if (msg.type == wire::kTypeSystem && msg.subType == wire::kSubSelCharRes)
    {
        if (msg.payload.size() < sizeof(wire::SelCharResultZone))
        {
            FailState("SelCharResult[1,15]: truncated payload");
            return core::MakeError(error_);
        }
        wire::SelCharResultZone res{};
        std::memcpy(&res, msg.payload.data(), sizeof(res));
        if (res.retCode != 0)
        {
            FailState(std::format("SelCharResult[1,15]: rejected retCode={}", res.retCode));
            return core::MakeError(error_);
        }
        worldSerial_ = res.worldSerial;
        return SendFieldDownloadBurst();
    }

    if (msg.type == wire::kTypeInit && msg.subType == wire::kSubBaseDownloadRes)
    {
        const core::Result<BaseDownloadState> decoded = DecodeBaseDownloadResult(msg.payload);
        if (!decoded)
        {
            FailState(decoded.GetError().message);
            return decoded.GetError();
        }
        baseDownload_ = decoded.Value();
        if (baseDownload_.retCode != 0)
        {
            FailState(std::format("BaseDownloadResult[3,4]: rejected retCode={}", baseDownload_.retCode));
            return core::MakeError(error_);
        }
        state_ = ZoneState::FieldReady;
        RecordVisitedMap(baseDownload_.mapIndex);
        EmitEvent(ZoneConnectedEvent{worldSerial_, baseDownload_});
        return {};
    }

    if (msg.type == wire::kTypeInit && msg.subType == wire::kSubNewPosStartRes)
    {
        newPosAcked_ = true;
        ++newPosAckCount_;
        return {};
    }

    if (auto handled7 = HandleWave7Message(msg); !handled7)
    {
        return handled7.GetError();
    }
    else if (handled7.Value())
    {
        return {};
    }

    RecordUnknownPacket(msg);
    return {};
}

void ZoneSession::EmitEvent(ZoneEventPayload payload)
{
    events_.push_back(ZoneEvent{std::move(payload)});
}

void ZoneSession::RecordUnknownPacket(const DecodedMessage& msg)
{
    ++stats_.unknownPacketsDropped;
    msgCountedDropped_ = true;
    EmitEvent(RawZoneMessageEvent{msg.type, msg.subType, msg.payload});
}

void ZoneSession::FailState(std::string reason)
{
    error_ = std::move(reason);
    state_ = ZoneState::Rejected;
}
} // namespace synaptix::net
