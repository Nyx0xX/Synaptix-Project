#include "core/Globals.h"
#include "net/UIConfig.h"
#include "net/SocketIO.h"
#include "protocol/Protocol.h"
#include "core/Logger.h"
#include <mutex>
namespace Core { namespace Network {
namespace {
std::mutex snapshotMutex;
UIConfigProtocol::LobbyText snapshot;
}
UIConfigProtocol::LobbyText UIConfig::Acquire() { std::lock_guard<std::mutex> lock(snapshotMutex); return snapshot; }
bool UIConfig::Fetch(const char* host, int port) {
    WSADATA startup{};
    if (WSAStartup(MAKEWORD(2, 2), &startup)) return false;
    const auto deadline = GetTickCount64() + 1500;
    SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    bool valid = socket != INVALID_SOCKET && SocketIO::Connect(socket, host, port, deadline);
    SynPacketHeader header{SYN_PACKET_MAGIC, static_cast<uint16_t>(Opcode::UIConfigRequest), sizeof(UIConfigProtocol::Request)};
    UIConfigProtocol::Request request{UIConfigProtocol::Version, 0};
    if (valid) valid = SocketIO::Transfer(socket, reinterpret_cast<char*>(&header), sizeof(header), true, deadline) &&
        SocketIO::Transfer(socket, reinterpret_cast<char*>(&request), sizeof(request), true, deadline) &&
        SocketIO::Transfer(socket, reinterpret_cast<char*>(&header), sizeof(header), false, deadline);
    if (valid) valid = header.magic == SYN_PACKET_MAGIC && header.opcode == static_cast<uint16_t>(Opcode::UIConfigReply) &&
        header.length >= sizeof(UIConfigProtocol::Reply) && header.length <= UIConfigProtocol::MaxBody;
    std::vector<char> payload;
    UIConfigProtocol::LobbyText next;
    if (valid) {
        payload.resize(header.length);
        valid = SocketIO::Transfer(socket, payload.data(), payload.size(), false, deadline) &&
            UIConfigProtocol::Decode(payload.data(), payload.size(), next);
    }
    if (socket != INVALID_SOCKET) closesocket(socket);
    WSACleanup();
    if (valid) {
        std::lock_guard<std::mutex> lock(snapshotMutex); snapshot = std::move(next);
    }
    return valid;
}
} }
