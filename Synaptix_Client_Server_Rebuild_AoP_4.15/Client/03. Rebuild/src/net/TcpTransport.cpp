#include "net/TcpTransport.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <format>
#include <string>

namespace synaptix::net
{
namespace
{
std::string FormatIp(std::uint32_t ipNetOrder)
{
    return std::format("{}.{}.{}.{}", ipNetOrder & 0xFFu, (ipNetOrder >> 8) & 0xFFu, (ipNetOrder >> 16) & 0xFFu,
                       (ipNetOrder >> 24) & 0xFFu);
}
} // namespace

TcpTransport::~TcpTransport()
{
    Close();
    if (wsaInitialized_)
    {
        ::WSACleanup();
        wsaInitialized_ = false;
    }
}

core::Result<std::uint32_t> TcpTransport::ParseIpv4(std::string_view dottedQuad)
{
    const std::string nullTerminated(dottedQuad);
    in_addr addr{};
    if (::inet_pton(AF_INET, nullTerminated.c_str(), &addr) != 1)
    {
        return core::MakeError(std::format("TcpTransport: invalid IPv4 '{}'", dottedQuad));
    }
    return static_cast<std::uint32_t>(addr.s_addr);
}

core::Result<void> TcpTransport::Connect(std::uint32_t ipNetOrder, std::uint16_t portHostOrder)
{
    if (!wsaInitialized_)
    {
        WSADATA wsa{};
        const int rc = ::WSAStartup(MAKEWORD(2, 2), &wsa);
        if (rc != 0)
        {
            return core::MakeError(std::format("WSAStartup failed: {}", rc));
        }
        wsaInitialized_ = true;
    }

    Close();

    const SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
    {
        return core::MakeError(std::format("socket() failed: WSA {}", ::WSAGetLastError()));
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = ::htons(portHostOrder);
    addr.sin_addr.s_addr = ipNetOrder;

    if (::connect(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR)
    {
        const int err = ::WSAGetLastError();
        ::closesocket(s);
        return core::MakeError(std::format("connect() to {}:{} failed: WSA {}", FormatIp(ipNetOrder), portHostOrder, err));
    }

    u_long nonBlocking = 1;
    if (::ioctlsocket(s, FIONBIO, &nonBlocking) != 0)
    {
        const int err = ::WSAGetLastError();
        ::closesocket(s);
        return core::MakeError(std::format("ioctlsocket(FIONBIO) failed: WSA {}", err));
    }

    socket_ = static_cast<std::uintptr_t>(s);
    connected_ = true;
    return {};
}

core::Result<void> TcpTransport::Send(std::span<const std::uint8_t> data)
{
    if (!connected_)
    {
        return core::MakeError("TcpTransport::Send on closed socket");
    }
    if (data.empty())
    {
        return {};
    }
    const auto* ptr = reinterpret_cast<const char*>(data.data());
    std::size_t sent = 0;
    while (sent < data.size())
    {
        const int rc = ::send(static_cast<SOCKET>(socket_), ptr + sent, static_cast<int>(data.size() - sent), 0);
        if (rc == SOCKET_ERROR)
        {
            const int err = ::WSAGetLastError();
            if (err == WSAEWOULDBLOCK)
            {
                ::Sleep(1);
                continue;
            }
            Close();
            return core::MakeError(std::format("send() failed: WSA {}", err));
        }
        sent += static_cast<std::size_t>(rc);
    }
    return {};
}

core::Result<std::size_t> TcpTransport::Receive(std::span<std::uint8_t> out)
{
    if (!connected_)
    {
        return core::MakeError("TcpTransport::Receive on closed socket");
    }
    if (out.empty())
    {
        return std::size_t(0);
    }
    const int rc = ::recv(static_cast<SOCKET>(socket_), reinterpret_cast<char*>(out.data()), static_cast<int>(out.size()), 0);
    if (rc > 0)
    {
        return static_cast<std::size_t>(rc);
    }
    if (rc == 0)
    {
        Close();
        return core::MakeError("peer closed connection");
    }
    const int err = ::WSAGetLastError();
    if (err == WSAEWOULDBLOCK)
    {
        return std::size_t(0);
    }
    Close();
    return core::MakeError(std::format("recv() failed: WSA {}", err));
}

void TcpTransport::Close() noexcept
{
    if (socket_ != ~static_cast<std::uintptr_t>(0))
    {
        ::closesocket(static_cast<SOCKET>(socket_));
        socket_ = ~static_cast<std::uintptr_t>(0);
    }
    connected_ = false;
}

core::Result<void> LoopbackClientTransport::Connect(std::uint32_t, std::uint16_t)
{
    if (channel_ == nullptr)
    {
        return core::MakeError("LoopbackClientTransport: null channel");
    }
    channel_->clientConnected = true;
    channel_->serverClosed = false;
    return {};
}

core::Result<void> LoopbackClientTransport::Send(std::span<const std::uint8_t> data)
{
    if (!IsConnected())
    {
        return core::MakeError("LoopbackClientTransport: not connected");
    }
    channel_->clientToServer.insert(channel_->clientToServer.end(), data.begin(), data.end());
    return {};
}

core::Result<std::size_t> LoopbackClientTransport::Receive(std::span<std::uint8_t> out)
{
    if (channel_ == nullptr)
    {
        return core::MakeError("LoopbackClientTransport: null channel");
    }
    if (channel_->serverToClient.empty())
    {
        if (!channel_->clientConnected || channel_->serverClosed)
        {
            channel_->clientConnected = false;
            return core::MakeError("LoopbackClientTransport: peer closed");
        }
        return std::size_t(0);
    }
    const std::size_t count = (std::min)(out.size(), channel_->serverToClient.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        out[i] = channel_->serverToClient.front();
        channel_->serverToClient.pop_front();
    }
    return count;
}

void LoopbackClientTransport::Close() noexcept
{
    if (channel_ != nullptr)
    {
        channel_->clientConnected = false;
    }
}

bool LoopbackClientTransport::IsConnected() const noexcept
{
    return channel_ != nullptr && channel_->clientConnected && !channel_->serverClosed;
}

core::Result<void> LoopbackPeerTransport::Connect(std::uint32_t, std::uint16_t)
{
    if (channel_ == nullptr)
    {
        return core::MakeError("LoopbackPeerTransport: null channel");
    }
    channel_->clientConnected = true;
    channel_->serverClosed = false;
    return {};
}

core::Result<void> LoopbackPeerTransport::Send(std::span<const std::uint8_t> data)
{
    if (channel_ == nullptr || channel_->serverClosed)
    {
        return core::MakeError("LoopbackPeerTransport: closed");
    }
    channel_->serverToClient.insert(channel_->serverToClient.end(), data.begin(), data.end());
    return {};
}

core::Result<std::size_t> LoopbackPeerTransport::Receive(std::span<std::uint8_t> out)
{
    if (channel_ == nullptr)
    {
        return core::MakeError("LoopbackPeerTransport: null channel");
    }
    if (channel_->clientToServer.empty())
    {
        if (channel_->serverClosed)
        {
            return core::MakeError("LoopbackPeerTransport: closed");
        }
        return std::size_t(0);
    }
    const std::size_t count = (std::min)(out.size(), channel_->clientToServer.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        out[i] = channel_->clientToServer.front();
        channel_->clientToServer.pop_front();
    }
    return count;
}

void LoopbackPeerTransport::Close() noexcept
{
    if (channel_ != nullptr)
    {
        channel_->serverClosed = true;
    }
}

bool LoopbackPeerTransport::IsConnected() const noexcept
{
    return channel_ != nullptr && !channel_->serverClosed;
}
} // namespace synaptix::net
