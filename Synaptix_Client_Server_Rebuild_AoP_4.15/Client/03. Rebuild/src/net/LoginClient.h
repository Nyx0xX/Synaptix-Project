#pragma once

#include "core/Result.h"
#include "net/CryptFrame.h"
#include "net/DefaultSet.h"
#include "net/TcpTransport.h"

#include <cstdint>
#include <string>
#include <vector>

namespace synaptix::net
{
enum class LoginState
{
    Disconnected,
    WaitingCryptKey,
    CryptKeyReceived,
    LoginSent,
    Authenticated,
    WorldListRequested,
    WorldListReceived,
    SelectWorldSent,
    WorldSelected,
    Failed,
};

struct WorldServerInfo
{
    std::uint16_t index = 0;
    bool open = false;
    std::uint8_t type = 0;
    std::string name;
};

// State machine for native RF Online 4.15 LoginServer protocol ([21, x] plain frames):
// [21,13] crypt key -> [21,3] login -> [21,4] serial -> [21,5] world list -> [21,6] -> [21,7] select -> [21,8] ZoneIP/Key
class LoginClient
{
public:
    explicit LoginClient(ITransport& transport);

    [[nodiscard]] core::Result<void> BeginConnect(std::uint32_t loginIpNetOrder, std::uint16_t loginPortHostOrder,
                                                  std::string accountId, std::string password,
                                                  std::uint8_t serverType = 0, std::uint16_t preferredWorldIndex = 0,
                                                  bool autoSelectWorld = true);
    [[nodiscard]] core::Result<void> SelectWorld(std::uint16_t worldIndex);
    [[nodiscard]] core::Result<void> SendPushClose(std::string_view accountId, std::string_view password);

    [[nodiscard]] core::Result<void> Pump();

    [[nodiscard]] LoginState State() const noexcept { return state_; }
    [[nodiscard]] bool IsComplete() const noexcept { return state_ == LoginState::WorldSelected; }
    [[nodiscard]] bool HasFailed() const noexcept { return state_ == LoginState::Failed; }
    [[nodiscard]] const std::string& ErrorMessage() const noexcept { return error_; }
    [[nodiscard]] std::uint32_t AccountSerial() const noexcept { return accountSerial_; }
    [[nodiscard]] const std::vector<WorldServerInfo>& Worlds() const noexcept { return worlds_; }
    [[nodiscard]] const DefaultSetData& SelectedZoneHandoff() const noexcept { return zoneHandoff_; }

private:
    [[nodiscard]] core::Result<void> SendPlain(std::uint8_t type, std::uint8_t subType,
                                               std::span<const std::uint8_t> payload);
    [[nodiscard]] core::Result<void> HandleMessage(const DecodedMessage& msg);

    ITransport& transport_;
    FrameStreamDecoder decoder_{false, nullptr};
    LoginState state_ = LoginState::Disconnected;
    std::uint32_t loginIpNetOrder_ = 0;
    std::string accountId_;
    std::string password_;
    std::uint8_t serverType_ = 0;
    std::uint16_t preferredWorldIndex_ = 0;
    bool autoSelectWorld_ = true;
    std::uint8_t cryptPlus_ = 0;
    std::uint8_t cryptXor_ = 0;
    std::uint32_t accountSerial_ = 0;
    std::vector<WorldServerInfo> worlds_;
    DefaultSetData zoneHandoff_{};
    std::string error_;
};
} // namespace synaptix::net
