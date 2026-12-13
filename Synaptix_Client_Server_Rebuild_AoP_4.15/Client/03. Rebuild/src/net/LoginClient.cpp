#include "net/LoginClient.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecsWave8.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>

namespace synaptix::net
{
LoginClient::LoginClient(ITransport& transport) : transport_(transport)
{
}

core::Result<void> LoginClient::BeginConnect(std::uint32_t loginIpNetOrder, std::uint16_t loginPortHostOrder,
                                             std::string accountId, std::string password, std::uint8_t serverType,
                                             std::uint16_t preferredWorldIndex, bool autoSelectWorld)
{
    decoder_.Reset();
    worlds_.clear();
    zoneHandoff_ = {};
    error_.clear();
    accountSerial_ = 0;
    loginIpNetOrder_ = loginIpNetOrder;
    accountId_ = std::move(accountId);
    password_ = std::move(password);
    serverType_ = serverType;
    preferredWorldIndex_ = preferredWorldIndex;
    autoSelectWorld_ = autoSelectWorld;

    if (auto rc = transport_.Connect(loginIpNetOrder, loginPortHostOrder); !rc)
    {
        state_ = LoginState::Failed;
        error_ = rc.GetError().message;
        return rc.GetError();
    }
    const std::uint8_t keyReqByte = 0;
    if (auto rc = SendPlain(wire::kTypeLogin, wire::kSubLoginCryptKeyReq,
                            std::span<const std::uint8_t>(&keyReqByte, 1));
        !rc)
    {
        state_ = LoginState::Failed;
        error_ = rc.GetError().message;
        return rc.GetError();
    }
    state_ = LoginState::WaitingCryptKey;
    return {};
}

core::Result<void> LoginClient::SendPlain(std::uint8_t type, std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    const std::vector<std::uint8_t> wire = BuildPlainFrame(type, subType, payload);
    if (wire.empty())
    {
        return core::MakeError("LoginClient: frame exceeds 65535-byte wire limit");
    }
    return transport_.Send(wire);
}

core::Result<void> LoginClient::Pump()
{
    if (state_ == LoginState::Failed || state_ == LoginState::WorldSelected)
    {
        return {};
    }

    std::array<std::uint8_t, 8192> rx{};
    for (;;)
    {
        auto nRes = transport_.Receive(rx);
        if (!nRes)
        {
            state_ = LoginState::Failed;
            error_ = nRes.GetError().message;
            return nRes.GetError();
        }
        if (nRes.Value() == 0)
        {
            break;
        }
        decoder_.PushBytes(std::span<const std::uint8_t>(rx.data(), nRes.Value()));
    }

    for (;;)
    {
        DecodedMessage msg;
        auto hasMsg = decoder_.NextMessage(msg);
        if (!hasMsg)
        {
            state_ = LoginState::Failed;
            error_ = hasMsg.GetError().message;
            return hasMsg.GetError();
        }
        if (!hasMsg.Value())
        {
            break;
        }
        if (auto rc = HandleMessage(msg); !rc)
        {
            state_ = LoginState::Failed;
            error_ = rc.GetError().message;
            return rc.GetError();
        }
        if (state_ == LoginState::WorldSelected || state_ == LoginState::Failed)
        {
            break;
        }
    }
    return {};
}

core::Result<void> LoginClient::HandleMessage(const DecodedMessage& msg)
{
    if (msg.type != wire::kTypeLogin)
    {
        return {};
    }

    if (msg.subType == wire::kSubLoginCryptKey)
    {
        if (msg.payload.size() < sizeof(wire::LoginCryptKeyInform))
        {
            return core::MakeError("LoginClient: truncated [21,13] crypt key");
        }
        // R-NET-01 §6 (sub_553F30 / sub_8953C0): plus = raw[0] + 1, xor = (raw[1] + 3) & 0xFF; encrypt only encUser[13] + encPass[13].
        cryptPlus_ = static_cast<std::uint8_t>(msg.payload[0] + 1u);
        cryptXor_ = static_cast<std::uint8_t>(msg.payload[1] + 3u);
        state_ = LoginState::CryptKeyReceived;

        wire::LauncherLoginAccountRequest req{};
        const std::size_t idLen = (std::min)(accountId_.size(), sizeof(req.encUser) - 1);
        const std::size_t pwLen = (std::min)(password_.size(), sizeof(req.encPass) - 1);
        std::memcpy(req.encUser, accountId_.data(), idLen);
        std::memcpy(req.encPass, password_.data(), pwLen);
        std::memcpy(req.plainUser, accountId_.data(), idLen);
        std::memcpy(req.plainPass, password_.data(), pwLen);

        auto encSpan = std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(&req), 26);
        CryptStringInPlace(encSpan, cryptPlus_, cryptXor_);
        password_.clear();

        const auto fullSpan = std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&req), sizeof(req));
        if (auto rc = SendPlain(wire::kTypeLogin, wire::kSubLoginAccountReq, fullSpan); !rc)
        {
            return rc;
        }
        state_ = LoginState::LoginSent;
        return {};
    }

    if (msg.subType == wire::kSubLoginAccountRes)
    {
        if (msg.payload.size() < 5)
        {
            return core::MakeError("LoginClient: truncated [21,4] login result");
        }
        const std::uint8_t ret = msg.payload[0];
        if (ret != 0 && ret != 6)
        {
            return core::MakeError(std::format("LoginClient: [21,4] auth rejected ret={}", ret));
        }
        std::memcpy(&accountSerial_, msg.payload.data() + 1, sizeof(accountSerial_));
        state_ = LoginState::Authenticated;

        const std::array<std::uint8_t, 4> zeros{};
        if (auto rc = SendPlain(wire::kTypeLogin, wire::kSubWorldListReq, zeros); !rc)
        {
            return rc;
        }
        state_ = LoginState::WorldListRequested;
        return {};
    }

    if (msg.subType == wire::kSubWorldListRes)
    {
        core::ByteReader r(msg.payload);
        const std::uint8_t ret = r.ReadOr<std::uint8_t>();
        r.Skip(2);
        const std::uint8_t count = r.ReadOr<std::uint8_t>();
        if (r.Failed())
        {
            return core::MakeError("LoginClient: truncated [21,6] world list header");
        }
        if (ret != 0)
        {
            return core::MakeError(std::format("LoginClient: [21,6] world list error ret={}", ret));
        }
        worlds_.clear();
        for (std::uint16_t i = 0; i < count; ++i)
        {
            const std::uint8_t open = r.ReadOr<std::uint8_t>();
            const std::uint8_t nameLen = r.ReadOr<std::uint8_t>();
            const std::span<const std::uint8_t> nameBytes = r.ReadBytes(nameLen);
            const std::uint8_t worldType = r.ReadOr<std::uint8_t>();
            if (r.Failed())
            {
                return core::MakeError("LoginClient: truncated [21,6] world entry");
            }
            WorldServerInfo info;
            info.index = i;
            info.open = (open != 0);
            info.type = worldType;
            const auto nul = std::find(nameBytes.begin(), nameBytes.end(), 0);
            info.name.assign(reinterpret_cast<const char*>(nameBytes.data()),
                             static_cast<std::size_t>(nul - nameBytes.begin()));
            worlds_.push_back(std::move(info));
        }
        state_ = LoginState::WorldListReceived;
        if (autoSelectWorld_)
        {
            if (worlds_.empty())
            {
                return core::MakeError("LoginClient: [21,6] empty world list for auto-select");
            }
            const std::uint16_t idx = preferredWorldIndex_ < worlds_.size() ? preferredWorldIndex_ : 0u;
            if (auto rc = SelectWorld(idx); !rc)
            {
                return rc;
            }
        }
        return {};
    }

    if (msg.subType == wire::kSubSelectWorldRes)
    {
        if (msg.payload.size() < sizeof(wire::SelectWorldResult))
        {
            return core::MakeError("LoginClient: truncated [21,8] select world result");
        }
        wire::SelectWorldResult res{};
        std::memcpy(&res, msg.payload.data(), sizeof(res));
        if (res.retCode != 0)
        {
            return core::MakeError(std::format("LoginClient: [21,8] world select rejected ret={}", res.retCode));
        }
        zoneHandoff_.serverIp = (res.gateIp != 0) ? res.gateIp : loginIpNetOrder_;
        zoneHandoff_.serverPort = (res.gatePort != 0) ? res.gatePort : 27780u;
        zoneHandoff_.accountId = accountId_;
        zoneHandoff_.accountSerial = accountSerial_;
        zoneHandoff_.accountSerialEcho = accountSerial_;
        zoneHandoff_.worldId = preferredWorldIndex_;
        for (std::size_t i = 0; i < 4; ++i)
        {
            zoneHandoff_.masterKey[i] = res.masterKey[i];
        }
        state_ = LoginState::WorldSelected;
        return {};
    }

    return {};
}

core::Result<void> LoginClient::SelectWorld(std::uint16_t worldIndex)
{
    if (state_ != LoginState::WorldListReceived)
    {
        return core::MakeError("LoginClient::SelectWorld requires WorldListReceived state");
    }
    if (worldIndex >= worlds_.size())
    {
        return core::MakeError(
            std::format("LoginClient::SelectWorld: worldIndex {} out of range ({})", worldIndex, worlds_.size()));
    }
    preferredWorldIndex_ = worldIndex;
    wire::SelectWorldRequest sel{};
    sel.worldIndex = worldIndex;
    if (auto rc = SendPlain(wire::kTypeLogin, wire::kSubSelectWorldReq,
                            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&sel), sizeof(sel)));
        !rc)
    {
        state_ = LoginState::Failed;
        error_ = rc.GetError().message;
        return rc;
    }
    state_ = LoginState::SelectWorldSent;
    return {};
}

core::Result<void> LoginClient::SendPushClose(std::string_view accountId, std::string_view password)
{
    if (state_ == LoginState::Disconnected)
    {
        return core::MakeError("LoginClient::SendPushClose requires an active LoginServer connection");
    }
    const auto payload = EncodePushCloseRequest(accountId, password);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendPlain(wire::kTypeLogin, wire::kSubPushCloseReq, payload.Value());
}
} // namespace synaptix::net
