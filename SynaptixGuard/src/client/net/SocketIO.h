#pragma once
#include "core/Globals.h"
#include <climits>
namespace Core { namespace Network { namespace SocketIO {
inline bool Wait(SOCKET socket, bool writing, ULONGLONG deadline) {
    const auto now = GetTickCount64(); if (now >= deadline) return false;
    const auto remaining = deadline - now;
    timeval timeout{static_cast<long>(remaining / 1000), static_cast<long>((remaining % 1000) * 1000)};
    fd_set ready; FD_ZERO(&ready); FD_SET(socket, &ready);
    return select(0, writing ? nullptr : &ready, writing ? &ready : nullptr, nullptr, &timeout) > 0;
}
inline bool Transfer(SOCKET socket, char* buffer, size_t length, bool writing, ULONGLONG deadline) {
    size_t offset = 0;
    while (offset < length) {
        if (!Wait(socket, writing, deadline)) return false;
        const int count = static_cast<int>((length - offset > INT_MAX) ? INT_MAX : length - offset);
        const int done = writing ? send(socket, buffer + offset, count, 0) : recv(socket, buffer + offset, count, 0);
        if (done > 0) offset += static_cast<size_t>(done);
        else if (done == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) continue;
        else return false;
    }
    return true;
}
inline bool Connect(SOCKET socket, const char* host, int port, ULONGLONG deadline) {
    if (port < 1 || port > 65535) return false;
    u_long nonblocking = 1;
    if (ioctlsocket(socket, FIONBIO, &nonblocking)) return false;
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_port = htons(static_cast<u_short>(port));
    if (inet_pton(AF_INET, host, &address.sin_addr) != 1) return false;
    if (connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) return true;
    if (WSAGetLastError() != WSAEWOULDBLOCK || !Wait(socket, true, deadline)) return false;
    int error = 0, size = sizeof(error);
    return getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) == 0 && error == 0;
}
} } }
