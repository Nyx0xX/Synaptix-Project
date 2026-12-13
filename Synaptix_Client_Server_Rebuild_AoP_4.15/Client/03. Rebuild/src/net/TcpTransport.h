#pragma once

#include "core/Result.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace synaptix::net
{
class ITransport
{
public:
    virtual ~ITransport() = default;

    [[nodiscard]] virtual core::Result<void> Connect(std::uint32_t ipNetOrder, std::uint16_t portHostOrder) = 0;
    [[nodiscard]] virtual core::Result<void> Send(std::span<const std::uint8_t> data) = 0;
    [[nodiscard]] virtual core::Result<std::size_t> Receive(std::span<std::uint8_t> out) = 0;
    virtual void Close() noexcept = 0;
    [[nodiscard]] virtual bool IsConnected() const noexcept = 0;
};

// Winsock2 TCP client transport: synchronous blocking connect (for explicit refusal reporting),
// then switched to non-blocking FIONBIO so Receive() returns 0 cleanly when no bytes are ready.
class TcpTransport final : public ITransport
{
public:
    TcpTransport() = default;
    ~TcpTransport() override;
    TcpTransport(const TcpTransport&) = delete;
    TcpTransport& operator=(const TcpTransport&) = delete;

    [[nodiscard]] core::Result<void> Connect(std::uint32_t ipNetOrder, std::uint16_t portHostOrder) override;
    [[nodiscard]] core::Result<void> Send(std::span<const std::uint8_t> data) override;
    [[nodiscard]] core::Result<std::size_t> Receive(std::span<std::uint8_t> out) override;
    void Close() noexcept override;
    [[nodiscard]] bool IsConnected() const noexcept override { return connected_; }

    [[nodiscard]] static core::Result<std::uint32_t> ParseIpv4(std::string_view dottedQuad);

private:
    bool wsaInitialized_ = false;
    bool connected_ = false;
    std::uintptr_t socket_ = ~static_cast<std::uintptr_t>(0);
};

// In-memory bidirectional loopback pair for deterministic offline protocol and replay testing.
class LoopbackChannel
{
public:
    std::deque<std::uint8_t> clientToServer;
    std::deque<std::uint8_t> serverToClient;
    bool clientConnected = false;
    bool serverClosed = false;
};

class LoopbackClientTransport final : public ITransport
{
public:
    explicit LoopbackClientTransport(std::shared_ptr<LoopbackChannel> channel) : channel_(std::move(channel)) {}

    [[nodiscard]] core::Result<void> Connect(std::uint32_t, std::uint16_t) override;
    [[nodiscard]] core::Result<void> Send(std::span<const std::uint8_t> data) override;
    [[nodiscard]] core::Result<std::size_t> Receive(std::span<std::uint8_t> out) override;
    void Close() noexcept override;
    [[nodiscard]] bool IsConnected() const noexcept override;

private:
    std::shared_ptr<LoopbackChannel> channel_;
};

class LoopbackPeerTransport final : public ITransport
{
public:
    explicit LoopbackPeerTransport(std::shared_ptr<LoopbackChannel> channel) : channel_(std::move(channel)) {}

    [[nodiscard]] core::Result<void> Connect(std::uint32_t, std::uint16_t) override;
    [[nodiscard]] core::Result<void> Send(std::span<const std::uint8_t> data) override;
    [[nodiscard]] core::Result<std::size_t> Receive(std::span<std::uint8_t> out) override;
    void Close() noexcept override;
    [[nodiscard]] bool IsConnected() const noexcept override;

private:
    std::shared_ptr<LoopbackChannel> channel_;
};
} // namespace synaptix::net
