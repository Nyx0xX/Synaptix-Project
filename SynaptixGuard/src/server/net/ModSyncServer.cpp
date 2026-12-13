#include "net/ModSyncServer.h"
#include "lua/UIConfig.h"
#include "protocol/UIConfigProtocol.h"
#include "core/Core.h"
#include "mods/MaxStackSize.h"
#include <asio.hpp>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

using asio::ip::tcp;

namespace Synaptix {

// Global Credits Cache populated by Lua
std::vector<char> g_CreditsCache;
// Global String Overrides Cache populated by Lua
std::vector<char> g_StringOverridesCache;
// Global Animus Rank Cache populated by Lua
std::vector<char> g_AnimusRankCache;
// Global Client Config Cache populated by Lua
std::vector<char> g_ClientConfigCache;
// Global Discord RPC Config Cache populated by Lua
std::vector<char> g_DiscordRpcConfigCache;

// Global Map Count
int g_SynaptixMapCount = 0;

// Count map records from Map_Data.spt (lines starting with '*')
static void CountMapsFromFile() {
  FILE *f = fopen(".\\Map\\Map_Data.spt", "r");
  if (!f) {
    printf("%-20s %s\n", "[Synaptix::Core]",
           "WARNING: Map_Data.spt not found, defaulting map count to 37");
    g_SynaptixMapCount = 37;
    return;
  }
  int count = 0;
  char line[1024];
  while (fgets(line, sizeof(line), f)) {
    // Each map record starts with '*'
    if (line[0] == '*') {
      count++;
      if (count >= 255) {
        count = 255;
        break;
      }
    }
  }
  fclose(f);
  g_SynaptixMapCount = count;
  if (SynaptixCore::IsDebugMode()) {
    printf("%-20s Map_Data.spt parsed: %d maps detected.\n", "[Synaptix::Core]",
           count);
  }
}

class AsyncSession : public std::enable_shared_from_this<AsyncSession> {
public:
  AsyncSession(tcp::socket socket) : socket_(std::move(socket)) {}

  void Start() {
    std::error_code ec;
    auto ep = socket_.remote_endpoint(ec);
    if (ec) {
      Close();
      return;
    }
    remoteIP_ = ep.address().to_string();
    // printf("[ModSyncServer] Client Connected (Async): %s\n",
    // remoteIP_.c_str());
    DoRead();
  }

private:
  void Close() {
    if (closed_) return;
    closed_ = true;
    if (UIConfigProtocol::ClearsSession(role_)) ModSyncServer::Get().ClearSession(remoteIP_);
    std::error_code ignored;
    socket_.shutdown(tcp::socket::shutdown_both, ignored);
    socket_.close(ignored);
  }
  void DoRead() {
    auto self(shared_from_this());
    asio::async_read(
        socket_, asio::buffer(&header_, sizeof(header_)),
        [this, self](std::error_code ec, std::size_t /*length*/) {
          if (!ec) {
            if (header_.magic != 0x5359) {
              if (SynaptixCore::IsDebugMode()) {
                printf("[Synaptix::Net] Dropped %s: Invalid Magic.\n",
                       remoteIP_.c_str());
              }
              Close(); return;
            }
            const bool uiRequest = header_.opcode == static_cast<uint16_t>(Opcode::UIConfigRequest);
            if (role_ == UIConfigProtocol::SessionRole::Unknown)
              role_ = uiRequest ? UIConfigProtocol::SessionRole::UIContent : UIConfigProtocol::SessionRole::General;
            if ((uiRequest && role_ != UIConfigProtocol::SessionRole::UIContent) ||
                (role_ == UIConfigProtocol::SessionRole::UIContent && (!uiRequest || header_.length != sizeof(UIConfigProtocol::Request)))) {
              Close(); return;
            }
            body_.clear();
            if (header_.length > 0) {
              // Protect against overflow
              if (header_.length > 1024 * 1024) { Close(); return; }
              body_.resize(header_.length);
              asio::async_read(socket_,
                               asio::buffer(body_.data(), header_.length),
                               [this, self](std::error_code ec2, std::size_t) {
                                 if (!ec2) ProcessPacket();
                                 else Close();
                               });
            } else {
              ProcessPacket();
            }
          } else {
            // printf("[ModSyncServer] Session Disconnected: %s (%s)\n",
            // remoteIP_.c_str(), ec.message().c_str());
            Close();
          }
        });
  }

  void ProcessPacket() {
    if (role_ == UIConfigProtocol::SessionRole::UIContent) {
      UIConfigProtocol::Request request{};
      if (body_.size() != sizeof(request)) { Close(); return; }
      memcpy(&request, body_.data(), sizeof(request));
      if (request.version != UIConfigProtocol::Version || request.reserved) { Close(); return; }
      const auto payload = UIConfig::CopyPayload();
      SynPacketHeader response{SYN_PACKET_MAGIC, static_cast<uint16_t>(Opcode::UIConfigReply), static_cast<uint32_t>(payload.size())};
      std::string output(reinterpret_cast<const char*>(&response), sizeof(response));
      output.append(payload.data(), payload.size());
      DoWrite(output);
    } else if (header_.opcode == 100) { // C2S_AUTH_REQ
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 101; // S2C_AUTH_OK
      res.length = 0;
      std::string outData((char *)&res, sizeof(res));
      DoWrite(outData);
    } else if (header_.opcode == 103) { // C2S_SESSION_AUTH
      char token[64] = {0};
      size_t readLen = (body_.size() > 63) ? 63 : body_.size();
      if (readLen > 0)
        memcpy(token, body_.data(), readLen);
      token[63] = '\0';

      if (readLen == 0 || token[0] == '\0') {
        Close();
        return;
      }

      const char *accountID = "User_Native";
      int grade = 0; // Do not grant Admin privileges on unvalidated tokens

      SessionData data;
      data.accountID = accountID;
      data.grade = grade;
      data.subGrade = 0;
      data.isPremium = false;
      data.isValidated = false;
      ModSyncServer::Get().UpdateSession(remoteIP_, data);

      SynPacketHeader resHeader;
      resHeader.magic = 0x5359;
      resHeader.opcode = 104; // S2C_SESSION_AUTH_OK
      resHeader.length = 36;

      std::string outBuf;
      outBuf.append((char *)&resHeader, sizeof(resHeader));

      char resBody[36] = {0};
      strncpy_s(resBody, 32, accountID, 31);
      *(int *)(resBody + 32) = grade;

      outBuf.append(resBody, 36);
      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Session Auth from %s (grade=0)\n",
               remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 300) { // C2S_REQ_CREDITS
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 301; // S2C_SEND_CREDITS
      res.length = (uint32_t)g_CreditsCache.size();

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      if (!g_CreditsCache.empty()) {
        outBuf.append(g_CreditsCache.data(), g_CreditsCache.size());
      }
      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Sending %d bytes of Credits to %s\n",
               res.length, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 400) { // C2S_REQ_STRINGS
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 401; // S2C_SEND_STRINGS
      res.length = (uint32_t)g_StringOverridesCache.size();

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      if (!g_StringOverridesCache.empty()) {
        outBuf.append(g_StringOverridesCache.data(),
                      g_StringOverridesCache.size());
      }
      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Sending %d bytes of String Overrides to %s\n",
               res.length, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 600) { // C2S_REQ_ANIMUS_RANKS
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 601; // S2C_SEND_ANIMUS_RANKS
      res.length = (uint32_t)g_AnimusRankCache.size();

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      if (!g_AnimusRankCache.empty()) {
        outBuf.append(g_AnimusRankCache.data(), g_AnimusRankCache.size());
      }
      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Sending %d bytes of Animus Ranks to %s\n",
               res.length, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 500) { // C2S_REQ_MAP_COUNT
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 501; // S2C_MAP_COUNT
      res.length = sizeof(int32_t);

      int32_t mapCount = g_SynaptixMapCount;

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      outBuf.append((char *)&mapCount, sizeof(int32_t));

      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Sending MapCount=%d to %s\n", mapCount,
               remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 700) { // C2S_REQ_CLIENT_CONFIG
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 701; // S2C_SEND_CLIENT_CONFIG
      std::vector<char> config;
      { std::lock_guard<std::recursive_mutex> lock(g_LuaMutex); config = g_ClientConfigCache; }
      res.length = static_cast<uint32_t>(config.size());
      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      if (!config.empty()) outBuf.append(config.data(), config.size());
      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Sending %d bytes of Client Config to %s\n",
               res.length, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 800) { // C2S_REQ_LOOT_NAME
      std::string replacement =
          ""; // fallback — Mod_HideLootName.lua::Init() will set "Synaptix"

      if (L_Main) {
        std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
        lua_getglobal(L_Main, "HideLootNameConfig");
        if (lua_istable(L_Main, -1)) {
          lua_getfield(L_Main, -1, "LootNameReplacement");
          if (lua_isstring(L_Main, -1)) {
            size_t len = 0;
            const char *str = lua_tolstring(L_Main, -1, &len);
            if (str && len > 0 && len <= 64) {
              replacement.assign(str, len);
            }
          }
          lua_pop(L_Main, 1); // pop LootNameReplacement
        }
        lua_pop(L_Main, 1); // pop HideLootNameConfig
      }

      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 801; // S2C_SEND_LOOT_NAME
      res.length =
          (uint32_t)(replacement.size() + 1); // include null terminator

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      outBuf.append(replacement.c_str(), replacement.size() + 1);

      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] HideLootName: Sending replacement '%s' to %s\n",
               replacement.c_str(), remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 900) { // C2S_REQ_DISCORD_RPC
      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 901; // S2C_SEND_DISCORD_RPC
      res.length = (uint32_t)g_DiscordRpcConfigCache.size();

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      if (!g_DiscordRpcConfigCache.empty()) {
        outBuf.append(g_DiscordRpcConfigCache.data(),
                      g_DiscordRpcConfigCache.size());
      }
      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] Sending %d bytes of Discord RPC Config to %s\n",
               res.length, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 1000) { // C2S_REQ_CAMERA_CONFIG
      float maxDistance = 500.0f; // fallback

      if (L_Main) {
        std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
        lua_getglobal(L_Main, "CameraConfig");
        if (lua_istable(L_Main, -1)) {
          lua_getfield(L_Main, -1, "MaxDistance");
          if (lua_isnumber(L_Main, -1)) {
            maxDistance = (float)lua_tonumber(L_Main, -1);
          }
          lua_pop(L_Main, 1); // pop MaxDistance
        }
        lua_pop(L_Main, 1); // pop CameraConfig
      }

      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 1001; // S2C_SEND_CAMERA_CONFIG
      res.length = sizeof(float);

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      outBuf.append((char *)&maxDistance, sizeof(float));

      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] CameraConfig: Sending MaxDistance=%.1f to %s\n",
               maxDistance, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else if (header_.opcode == 1100) { // C2S_REQ_MAX_STACK_CONFIG (Opcode::MaxStackConfigRequest)
      uint8_t maxStack = SynaptixMaxStackSize::GetMaxStack();

      SynPacketHeader res;
      res.magic = 0x5359;
      res.opcode = 1101; // S2C_SEND_MAX_STACK_CONFIG (Opcode::MaxStackConfigReply)
      res.length = sizeof(uint8_t);

      std::string outBuf;
      outBuf.append((char *)&res, sizeof(res));
      outBuf.append((char *)&maxStack, sizeof(uint8_t));

      if (SynaptixCore::IsDebugMode()) {
        printf("[Synaptix::Net] MaxStackConfig: Sending MaxStack=%u to %s\n",
               maxStack, remoteIP_.c_str());
      }
      DoWrite(outBuf);
    } else {
      // Ignore unknown opcode, keep reading
      DoRead();
    }
  }

  void DoWrite(const std::string &data) {
    auto self(shared_from_this());
    writeBuf_ = data;
    asio::async_write(socket_, asio::buffer(writeBuf_.data(), writeBuf_.size()),
                      [this, self](std::error_code ec, std::size_t) {
                        if (!ec) {
                          if (role_ == UIConfigProtocol::SessionRole::UIContent) Close();
                          else DoRead(); // Wait for next packet
                        } else {
                          Close();
                        }
                      });
  }

  UIConfigProtocol::SessionRole role_ = UIConfigProtocol::SessionRole::Unknown;
  bool closed_ = false;
  tcp::socket socket_;
  std::string remoteIP_;
  SynPacketHeader header_;
  std::vector<char> body_;
  std::string writeBuf_;
};

struct ModSyncServer::Impl {
  asio::io_context io_context;
  std::unique_ptr<tcp::acceptor> acceptor;
  bool running = false;
  std::vector<std::thread> workers;

  void DoAccept() {
    acceptor->async_accept([this](std::error_code ec, tcp::socket socket) {
      if (!ec) {
        std::make_shared<AsyncSession>(std::move(socket))->Start();
      }
      if (running)
        DoAccept();
    });
  }
};

ModSyncServer::ModSyncServer() : m_pImpl(std::make_unique<Impl>()) {}
ModSyncServer::~ModSyncServer() { Stop(); }

ModSyncServer &ModSyncServer::Get() {
  static ModSyncServer instance;
  return instance;
}

void ModSyncServer::Start(int port) {
  if (m_pImpl->running)
    return;
  m_pImpl->running = true;

  // Count maps from server data at boot
  CountMapsFromFile();

  try {
    m_pImpl->acceptor = std::make_unique<tcp::acceptor>(
        m_pImpl->io_context, tcp::endpoint(tcp::v4(), port));

    m_pImpl->DoAccept();

    // Spawn workers for IOCP Event Loop
    for (int i = 0; i < 2; i++) {
      m_pImpl->workers.emplace_back([this]() {
        try {
          auto work_guard = asio::make_work_guard(m_pImpl->io_context);
          m_pImpl->io_context.run();
        } catch (...) {
        }
      });
    }

    if (SynaptixCore::IsDebugMode()) {
      printf("%-20s %s%d\n", "[Synaptix::Net]",
             "High-Performance State-Bound Active on Port ", port);
    }
  } catch (std::exception &e) {
    printf("%-20s %s%s\n", "[Synaptix::Net]", "Start Fail: ", e.what());
  }
}

void ModSyncServer::Stop() {
  if (!m_pImpl->running)
    return;
  m_pImpl->running = false;

  if (m_pImpl->acceptor)
    m_pImpl->acceptor->close();

  m_pImpl->io_context.stop();

  // Note: We do NOT join worker threads here because Stop() might be called
  // during ExitProcess detour or DllMain, where joining suspended threads
  // causes a deadlock. Detach cleanly before clearing so std::terminate is not
  // invoked on joinable threads.
  for (auto &w : m_pImpl->workers) {
    if (w.joinable()) {
      w.detach();
    }
  }
  m_pImpl->workers.clear();
}

bool ModSyncServer::GetSessionByIP(const std::string &ip, SessionData &outData) {
  std::lock_guard<std::mutex> lock(m_SessionMutex);
  auto it = m_SessionMap.find(ip);
  if (it != m_SessionMap.end()) {
    outData = it->second;
    return true;
  }
  return false;
}

void ModSyncServer::UpdateSession(const std::string &ip,
                                 const SessionData &data) {
  std::lock_guard<std::mutex> lock(m_SessionMutex);
  m_SessionMap[ip] = data;
}

void ModSyncServer::ClearSession(const std::string &ip) {
  std::lock_guard<std::mutex> lock(m_SessionMutex);
  m_SessionMap.erase(ip);
}

} // namespace Synaptix
