#define _CRT_SECURE_NO_WARNINGS
#include "core/Globals.h"
#include "net/ModSyncClient.h"
#include "net/SocketIO.h"
#include "net/UIConfig.h"
#include <mutex>
#include "Protocol.h"
#include "ModNames.h"
#include "protocol/ItemCollectionProtocol.h"
#include "mods/ClientStrings.h"
#include "mods/GradeVisuals.h"
#include "mods/ItemCollection.h"
#include "core/ModRegistry.h"
#include <cstring>
#include <windows.h>
#include <winsock2.h>

extern "C" void ApplyServerAnimusRanks(const char *data, int size);

#pragma comment(lib, "ws2_32.lib")

static char g_AuthHost[128] = "127.0.0.1";
static int g_AuthPort = 10005;
static std::recursive_mutex commandMutex;
static std::mutex endpointMutex;

namespace Core {
namespace Network {

SOCKET g_AuthSocket = INVALID_SOCKET;
// [Aether] Removed shadowing g_bEnable* bools here so ClientConfigRequest writes
//          directly to ::g_bEnable* globals defined in Core/Globals.cpp.

void Stop();

bool ConnectAuth() {
  std::lock_guard<std::recursive_mutex> commandLock(commandMutex);
  if (g_AuthSocket != INVALID_SOCKET) return true;
  WSADATA wsaData{};
  if (WSAStartup(MAKEWORD(2, 2), &wsaData)) return false;
  g_AuthSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  char host[128]; int port;
  { std::lock_guard<std::mutex> endpointLock(endpointMutex); memcpy(host, g_AuthHost, sizeof(host)); port = g_AuthPort; }
  if (g_AuthSocket == INVALID_SOCKET || !SocketIO::Connect(g_AuthSocket, host, port, GetTickCount64() + 3000)) {
    if (g_AuthSocket != INVALID_SOCKET) closesocket(g_AuthSocket);
    g_AuthSocket = INVALID_SOCKET; WSACleanup(); return false;
  }
  return true;
}

bool SendCommand(int type, long long /*value*/, std::vector<char>* dataInOut) {
  std::lock_guard<std::recursive_mutex> commandLock(commandMutex);
  if (!ConnectAuth()) return false;
  const auto deadline = GetTickCount64() + 3000;
  SynPacketHeader head{SYN_PACKET_MAGIC, static_cast<uint16_t>(type), 0};
  if (type == static_cast<int>(Opcode::SessionAuthRequest)) {
    if (!dataInOut || dataInOut->size() < 64) return false;
    head.length = 64;
    SynPacketHeader response{};
    bool ok = SocketIO::Transfer(g_AuthSocket, reinterpret_cast<char*>(&head), sizeof(head), true, deadline) &&
      SocketIO::Transfer(g_AuthSocket, dataInOut->data(), 64, true, deadline) &&
      SocketIO::Transfer(g_AuthSocket, reinterpret_cast<char*>(&response), sizeof(response), false, deadline);
    ok = ok && response.magic == SYN_PACKET_MAGIC &&
      response.opcode == static_cast<uint16_t>(Opcode::SessionAuthSuccess) &&
      response.length == 36;
    std::vector<char> body;
    if (ok) {
      body.resize(response.length);
      ok = SocketIO::Transfer(g_AuthSocket, body.data(), body.size(), false, deadline);
    }
    if (!ok) { Stop(); return false; }
    *dataInOut = std::move(body);
    return true;
  }
  switch (static_cast<Opcode>(type)) {
    case Opcode::CreditsRequest: case Opcode::StringsRequest: case Opcode::MapCountRequest:
    case Opcode::AnimusRankRequest: case Opcode::ClientConfigRequest: case Opcode::HideLootNameRequest:
    case Opcode::DiscordRpcRequest: case Opcode::CameraConfigRequest: case Opcode::MaxStackConfigRequest:
    case Opcode::ItemCollectionCatalogRequest: case Opcode::AuctionHouseConfigRequest:
    case Opcode::PartySizeConfigRequest: case Opcode::BuffExtensionConfigRequest: break;
    default: return false;
  }
  const bool sendRequestBody =
      (type == static_cast<int>(Opcode::ItemCollectionCatalogRequest)) &&
      dataInOut != nullptr && !dataInOut->empty() && dataInOut->size() <= 64u;
  if (sendRequestBody) {
    head.length = static_cast<uint32_t>(dataInOut->size());
  }
  SynPacketHeader response{};
  bool ok = SocketIO::Transfer(g_AuthSocket, reinterpret_cast<char*>(&head), sizeof(head), true, deadline);
  if (ok && sendRequestBody) {
    ok = SocketIO::Transfer(g_AuthSocket, dataInOut->data(), dataInOut->size(), true, deadline);
  }
  ok = ok && SocketIO::Transfer(g_AuthSocket, reinterpret_cast<char*>(&response), sizeof(response), false, deadline);
  ok = ok && response.magic == SYN_PACKET_MAGIC && response.opcode == type + 1 && response.length <= 1024u * 1024u;
  std::vector<char> body;
  if (ok) {
    body.resize(response.length);
    ok = SocketIO::Transfer(g_AuthSocket, body.data(), body.size(), false, deadline);
  }
  if (!ok) { Stop(); return false; }
  if (dataInOut) *dataInOut = std::move(body);
  return true;
}

bool Start() {
  std::unique_lock<std::recursive_mutex> commandLock(commandMutex);
  bool uiCapability = false;
  if (!ConnectAuth())
    return true;
  SynPacketHeader head;
  head.magic = SYN_PACKET_MAGIC;
  head.opcode = static_cast<uint16_t>(Opcode::AuthRequest);
  head.length = 0;
  const auto authDeadline = GetTickCount64() + 3000;
  if (!SocketIO::Transfer(g_AuthSocket, reinterpret_cast<char*>(&head), sizeof(head), true, authDeadline)) {
    Stop();
    return true;
  }
  SynPacketHeader resp;
  const bool authRead = SocketIO::Transfer(g_AuthSocket, reinterpret_cast<char*>(&resp), sizeof(resp), false, authDeadline);
  if (authRead && resp.magic == SYN_PACKET_MAGIC && resp.length == 0 &&
      resp.opcode == static_cast<uint16_t>(Opcode::AuthSuccess)) {
    std::vector<char> configBuffer;
    if (SendCommand(static_cast<int>(Opcode::ClientConfigRequest), 0, &configBuffer)) {
      if (configBuffer.size() >= sizeof(int)) {
        int count = 0; memcpy(&count, configBuffer.data(), sizeof(count));
        char *ptr = configBuffer.data() + sizeof(int);
        const size_t expectedSize = count >= 0 && count <= 1024 ? 4u + static_cast<size_t>(count) * 33u : 0;
        if (expectedSize && configBuffer.size() == expectedSize) {
          for (int i = 0; i < count; ++i) {
            char name[33] = {0};
            memcpy(name, ptr, 32);
            bool enabled = *(ptr + 32) != 0;
            ptr += 33;
            if (strcmp(name, UIConfigProtocol::Capability) == 0) { uiCapability = enabled; continue; }
            auto *mod = ModRegistry::Get().FindByName(name);
            if (mod)
              mod->SetEnabled(enabled);
            else {
              if (strcmp(name, ModNames::CooldownTimer) == 0)
                ::g_bEnableCooldownTimer = enabled;
              else if (strcmp(name, ModNames::BorderGradeIcon) == 0)
                ::g_bEnableBorderGradeIcon = enabled;
              else if (strcmp(name, ModNames::BorderGradeTooltip) == 0)
                ::g_bEnableBorderGradeTooltip = enabled;
              else if (strcmp(name, ModNames::GradeVisuals) == 0)
                Mods::GradeVisuals::Get().SetEnabled(enabled);
              else if (strcmp(name, ModNames::MapLimitPatch) == 0)
                ::g_bEnableMapLimitPatch = enabled;
            }
          }
        }
      }
    }
    // BuffExtension: Fetch extended buff slot limits FIRST (TCP 1700/1701) so the
    // single-byte CSFCont capacity patch at 0x004472D6 lands before CMyCharacter exists.
    auto *pBuffExt = ModRegistry::Get().FindByName(ModNames::BuffExtension);
    if (pBuffExt && pBuffExt->IsEnabled()) {
      std::vector<char> buffExtBuffer;
      if (SendCommand(static_cast<int>(Opcode::BuffExtensionConfigRequest), 0, &buffExtBuffer) &&
          !buffExtBuffer.empty()) {
        pBuffExt->OnPacket(static_cast<uint16_t>(Opcode::BuffExtensionConfigReply),
                           buffExtBuffer.data(), static_cast<int>(buffExtBuffer.size()));
      }
    }
    std::vector<char> stringBuffer;
    if (SendCommand(static_cast<int>(Opcode::StringsRequest), 0, &stringBuffer))
      if (!stringBuffer.empty())
        Hooks::Game::ApplyServerStrings(stringBuffer.data(),
                                        (int)stringBuffer.size());
    auto *pMapLimit = ModRegistry::Get().FindByName(ModNames::MapLimitPatch);
    if (pMapLimit && pMapLimit->IsEnabled()) {
      std::vector<char> mapBuffer;
      if (SendCommand(static_cast<int>(Opcode::MapCountRequest), 0, &mapBuffer) &&
          mapBuffer.size() >= sizeof(int32_t)) {
        pMapLimit->OnPacket(static_cast<uint16_t>(Opcode::MapCountReply),
                            mapBuffer.data(), (int)mapBuffer.size());
      }
    }
    std::vector<char> animusRankBuffer;
    if (SendCommand(static_cast<int>(Opcode::AnimusRankRequest), 0, &animusRankBuffer))
      if (!animusRankBuffer.empty())
        ApplyServerAnimusRanks(animusRankBuffer.data(),
                               (int)animusRankBuffer.size());
    auto *pHideLoot = ModRegistry::Get().FindByName(ModNames::HideLootName);
    if (pHideLoot && pHideLoot->IsEnabled()) {
      std::vector<char> lootNameBuffer;
      if (SendCommand(static_cast<int>(Opcode::HideLootNameRequest), 0, &lootNameBuffer) && !lootNameBuffer.empty())
        pHideLoot->OnPacket(static_cast<uint16_t>(Opcode::HideLootNameReply), lootNameBuffer.data(),
                            (int)lootNameBuffer.size());
    }

    // DiscordRPC: Request App ID from server (sent via control plane from Mod_DiscordRPC.lua)
    auto *pDiscordRPC = ModRegistry::Get().FindByName(ModNames::DiscordRPC);
    if (pDiscordRPC && pDiscordRPC->IsEnabled()) {
      std::vector<char> discordBuffer;
      if (SendCommand(static_cast<int>(Opcode::DiscordRpcRequest), 0, &discordBuffer) && !discordBuffer.empty())
        pDiscordRPC->OnPacket(static_cast<uint16_t>(Opcode::DiscordRpcReply), discordBuffer.data(),
                              (int)discordBuffer.size());
    }

    // CameraUnlock: Request MaxDistance from server (sent via control plane from ModConfig.lua)
    auto *pCameraUnlock = ModRegistry::Get().FindByName(ModNames::CameraUnlock);
    if (pCameraUnlock && pCameraUnlock->IsEnabled()) {
      std::vector<char> cameraBuffer;
      if (SendCommand(static_cast<int>(Opcode::CameraConfigRequest), 0, &cameraBuffer) && !cameraBuffer.empty())
        pCameraUnlock->OnPacket(static_cast<uint16_t>(Opcode::CameraConfigReply), cameraBuffer.data(),
                                (int)cameraBuffer.size());
    }

    // MaxStackSize: Request MaxStack from server (sent via control plane from Mod_MaxStackSize.lua)
    auto *pMaxStack = ModRegistry::Get().FindByName(ModNames::MaxStackSize);
    if (pMaxStack && pMaxStack->IsEnabled()) {
      std::vector<char> stackBuffer;
      if (SendCommand(static_cast<int>(Opcode::MaxStackConfigRequest), 0, &stackBuffer) && !stackBuffer.empty())
        pMaxStack->OnPacket(static_cast<uint16_t>(Opcode::MaxStackConfigReply), stackBuffer.data(),
                            (int)stackBuffer.size());
    }

    // AuctionHouse: Request currency/tax/portable config from server (TCP 1500/1501)
    auto *pAuctionHouse = ModRegistry::Get().FindByName(ModNames::AuctionHouse);
    if (pAuctionHouse && pAuctionHouse->IsEnabled()) {
      std::vector<char> ahBuffer;
      if (SendCommand(static_cast<int>(Opcode::AuctionHouseConfigRequest), 0, &ahBuffer) &&
          !ahBuffer.empty()) {
        pAuctionHouse->OnPacket(static_cast<uint16_t>(Opcode::AuctionHouseConfigReply),
                                ahBuffer.data(), static_cast<int>(ahBuffer.size()));
      }
    }

    // PartySizeExpansion: Request max party size config from server (TCP 1600/1601)
    auto *pPartySize = ModRegistry::Get().FindByName(ModNames::PartySizeExpansion);
    if (pPartySize && pPartySize->IsEnabled()) {
      std::vector<char> partyBuf;
      if (SendCommand(static_cast<int>(Opcode::PartySizeConfigRequest), 0, &partyBuf) &&
          !partyBuf.empty()) {
        pPartySize->OnPacket(static_cast<uint16_t>(Opcode::PartySizeConfigReply),
                             partyBuf.data(), static_cast<int>(partyBuf.size()));
      }
    }

    // ItemCollection: Request read-only catalog sync from server (TCP 1300/1301, 8B TcpCatalogRequest)
    auto *pItemCollection = ModRegistry::Get().FindByName(ModNames::ItemCollection);
    if (pItemCollection && pItemCollection->IsEnabled()) {
      ItemCollectionProtocol::TcpCatalogRequest req{};
      req.version = 1u;
      req.flags = 0u;
      req.clientCrc32 = Mods::ModItemCollection::Get().GetCatalogCrc32();
      std::vector<char> icBuffer(sizeof(req));
      memcpy(icBuffer.data(), &req, sizeof(req));
      if (SendCommand(static_cast<int>(Opcode::ItemCollectionCatalogRequest), 0, &icBuffer) &&
          !icBuffer.empty()) {
        Mods::ModItemCollection::Get().OnCatalogPayload(icBuffer.data(),
                                                        static_cast<int>(icBuffer.size()));
      }
    }

    char host[128]; int port;
    { std::lock_guard<std::mutex> endpointLock(endpointMutex); memcpy(host, g_AuthHost, sizeof(host)); port = g_AuthPort; }
    commandLock.unlock();
    if (uiCapability) UIConfig::Fetch(host, port);
    return true;
  }
  Stop();
  return true;
}

void Stop() {
  std::lock_guard<std::recursive_mutex> commandLock(commandMutex);
  if (g_AuthSocket != INVALID_SOCKET) {
    closesocket(g_AuthSocket);
    g_AuthSocket = INVALID_SOCKET;
    WSACleanup();
  }
}

void SetAuthHost(const char *host, int port) {
  std::lock_guard<std::mutex> endpointLock(endpointMutex);
  if (host) { strncpy_s(g_AuthHost, host, _TRUNCATE); }
  g_AuthPort = port;
}

bool SendSessionToken(const char *token) {
  if (!token || strlen(token) == 0)
    return false;
  std::vector<char> buffer(64, 0);
  strncpy(buffer.data(), token, 63);
  return SendCommand(103, 0, &buffer);
}

bool Login(const char *, const char *, char *) { return false; }
int GetServerList(SDK_ServerInfo *, int) { return 0; }
bool LaunchGame(int, const char *, const char *) { return false; }

} // namespace Network
} // namespace Core
