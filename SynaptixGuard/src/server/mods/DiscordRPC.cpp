#include "mods/DiscordRPC.h"
#include "core/Core.h"
#include <cstdio>
#include <cstring>
#include <stdint.h>
#include <string>
#include <windows.h>

namespace Mods {
namespace DiscordRPC {

// ── Discord IPC Protocol ────────────────────────────────────────
// Named pipe: \\.\pipe\discord-ipc-0
// Frame: [opcode:4][length:4][json:length]
enum IPC_Opcode {
  IPC_HANDSHAKE = 0,
  IPC_FRAME = 1,
  IPC_CLOSE = 2,
  IPC_PING = 3,
  IPC_PONG = 4
};

struct IPCFrame {
  uint32_t opcode;
  uint32_t length;
  // followed by uint8_t data[length]
};

#pragma pack(push, 1)
struct IPCFrameRaw {
  uint32_t opcode;
  uint32_t length;
};
#pragma pack(pop)

static HANDLE g_hPipe = INVALID_HANDLE_VALUE;
static HANDLE g_hPipeThread = INVALID_HANDLE_VALUE;
static volatile bool g_bRunning = false;
static std::string g_ApplicationId;
static std::string g_ServerName;
static int g_PlayerCount = 0;
static int g_MaxPlayers = 200;
static uint64_t g_StartTime = 0;

// ── Pipe Communication ──────────────────────────────────────────
static bool ConnectPipe() {
  if (g_hPipe != INVALID_HANDLE_VALUE)
    return true;

  // Try multiple pipe names (different Discord client versions)
  const char *pipeNames[] = {"\\\\.\\pipe\\discord-ipc-0",
                             "\\\\.\\pipe\\discord-ipc-1", nullptr};

  for (int i = 0; pipeNames[i]; i++) {
    g_hPipe = CreateFileA(pipeNames[i], GENERIC_READ | GENERIC_WRITE, 0, NULL,
                          OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (g_hPipe != INVALID_HANDLE_VALUE) {
      DWORD mode = PIPE_READMODE_MESSAGE;
      SetNamedPipeHandleState(g_hPipe, &mode, NULL, NULL);
      return true;
    }
  }
  return false;
}

static bool SendFrame(IPC_Opcode opcode, const char *json, int jsonLen) {
  if (g_hPipe == INVALID_HANDLE_VALUE)
    return false;

  IPCFrameRaw header;
  header.opcode = (uint32_t)opcode;
  header.length = (uint32_t)jsonLen;

  OVERLAPPED ov = {0};
  ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);

  DWORD written = 0;
  WriteFile(g_hPipe, &header, sizeof(header), &written, &ov);
  GetOverlappedResult(g_hPipe, &ov, &written, TRUE);

  if (jsonLen > 0) {
    ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    WriteFile(g_hPipe, json, jsonLen, &written, &ov);
    GetOverlappedResult(g_hPipe, &ov, &written, TRUE);
  }
  return true;
}

static bool ReadFrame(char *buffer, int bufSize, int *outLen) {
  if (g_hPipe == INVALID_HANDLE_VALUE)
    return false;

  IPCFrameRaw header;
  OVERLAPPED ov = {0};
  ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);

  DWORD read = 0;
  if (!ReadFile(g_hPipe, &header, sizeof(header), &read, &ov)) {
    if (GetLastError() == ERROR_IO_PENDING) {
      // Wait up to 100ms
      if (WaitForSingleObject(ov.hEvent, 100) != WAIT_OBJECT_0) {
        CancelIo(g_hPipe);
        return false;
      }
      GetOverlappedResult(g_hPipe, &ov, &read, TRUE);
    } else {
      return false;
    }
  }

  uint32_t dataLen = header.length;
  if (dataLen > 0 && dataLen < (uint32_t)bufSize) {
    ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!ReadFile(g_hPipe, buffer, dataLen, &read, &ov)) {
      if (GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, 500) != WAIT_OBJECT_0) {
          CancelIo(g_hPipe);
          return false;
        }
        GetOverlappedResult(g_hPipe, &ov, &read, TRUE);
      }
    }
    buffer[read] = '\0';
    *outLen = read;
  }

  return true;
}

// ── JSON Builder ────────────────────────────────────────────────
static std::string BuildPresenceJson() {
  char buf[2048];
  uint64_t now = GetTickCount64() / 1000;
  uint64_t uptime = now - g_StartTime;

  char timeStr[64];
  sprintf_s(timeStr, "%02dh %02dm", (int)(uptime / 3600),
            (int)((uptime % 3600) / 60));

  char details[64];
  if (g_PlayerCount > 0)
    sprintf_s(details, "%d / %d players", g_PlayerCount, g_MaxPlayers);
  else
    sprintf_s(details, "Server Online");

  // Generate nonce (unique ID for each command)
  static uint64_t nonceCounter = 0;
  nonceCounter++;

  sprintf_s(buf, sizeof(buf),
            "{"
            "\"cmd\":\"SET_ACTIVITY\","
            "\"args\":{"
            "\"pid\":%d,"
            "\"activity\":{"
            "\"state\":\"%s\","
            "\"details\":\"%s\","
            "\"timestamps\":{\"start\":%llu},"
            "\"assets\":{"
            "\"large_image\":\"logo\","
            "\"large_text\":\"%s\","
            "\"small_image\":\"online\","
            "\"small_text\":\"Uptime: %s\""
            "}"
            "}"
            "},"
            "\"nonce\":\"nonce_%llu\""
            "}",
            GetCurrentProcessId(), g_ServerName.c_str(), details,
            (unsigned long long)g_StartTime, g_ServerName.c_str(), timeStr,
            (unsigned long long)nonceCounter);

  return std::string(buf);
}

static std::string BuildHandshakeJson() {
  char buf[256];
  sprintf_s(buf, sizeof(buf), "{\"v\":1,\"client_id\":\"%s\"}",
            g_ApplicationId.c_str());
  return std::string(buf);
}

// ── Pipe Thread ─────────────────────────────────────────────────
static DWORD WINAPI PipeThread(LPVOID) {
  g_StartTime = GetTickCount64() / 1000;

  while (g_bRunning) {
    // Try to connect
    if (g_hPipe == INVALID_HANDLE_VALUE) {
      if (!ConnectPipe()) {
        Sleep(5000); // Retry every 5s
        continue;
      }

      // Send handshake
      std::string hs = BuildHandshakeJson();
      SendFrame(IPC_HANDSHAKE, hs.c_str(), (int)hs.size());

      // Read handshake response
      char resp[1024];
      int respLen = 0;
      ReadFrame(resp, sizeof(resp), &respLen);

      if (SynaptixCore::IsDebugMode())
        printf("[DiscordRPC] Connected. Response: %s\n", resp);
    }

    // Update player count from the global list
    g_PlayerCount = (int)SynaptixCore::g_PlayerList.size();

    // Send presence update
    {
      std::string json = BuildPresenceJson();
      SendFrame(IPC_FRAME, json.c_str(), (int)json.size());
    }

    // Wait and handle ping/pong
    for (int i = 0; i < 15 && g_bRunning; i++) { // 15 seconds total
      char buf[1024];
      int len = 0;
      if (ReadFrame(buf, sizeof(buf), &len)) {
        // Check if it's a ping (opcode 3) — respond with pong
        // ReadFrame already consumed the frame, just continue
      }
      Sleep(1000);
    }
  }

  // Cleanup
  if (g_hPipe != INVALID_HANDLE_VALUE) {
    CloseHandle(g_hPipe);
    g_hPipe = INVALID_HANDLE_VALUE;
  }
  return 0;
}

// ── Public API ──────────────────────────────────────────────────
void Init(const char *applicationId, const char *serverName) {
  if (g_bRunning)
    return;

  g_ApplicationId = applicationId;
  g_ServerName = serverName;
  g_PlayerCount = 0;
  g_bRunning = true;

  g_hPipeThread = CreateThread(NULL, 0, PipeThread, NULL, 0, NULL);

  if (SynaptixCore::IsDebugMode())
    printf("[DiscordRPC] Initialized (AppID: %s)\n", applicationId);
}

void UpdatePlayers(int count, int maxCount) {
  g_PlayerCount = count;
  g_MaxPlayers = maxCount;
}

void UpdateState(const char *state) { g_ServerName = state; }

void Shutdown() {
  g_bRunning = false;

  if (g_hPipeThread != INVALID_HANDLE_VALUE) {
    WaitForSingleObject(g_hPipeThread, 3000);
    CloseHandle(g_hPipeThread);
    g_hPipeThread = INVALID_HANDLE_VALUE;
  }

  if (SynaptixCore::IsDebugMode())
    printf("[DiscordRPC] Shutdown.\n");
}

} // namespace DiscordRPC
} // namespace Mods
