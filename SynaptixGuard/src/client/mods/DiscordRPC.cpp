#define WIN32_LEAN_AND_MEAN
#include "mods/DiscordRPC.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <windows.h>

namespace Mods {
namespace DiscordRPC {

// ── Discord IPC Protocol ────────────────────────────────────────
// Named pipe: \\.\pipe\discord-ipc-0
// Frame format: [opcode:4][length:4][json:length]
enum IPC_Opcode {
  IPC_HANDSHAKE = 0,
  IPC_FRAME = 1,
  IPC_CLOSE = 2,
  IPC_PING = 3,
  IPC_PONG = 4
};

#pragma pack(push, 1)
struct IPCFrameRaw {
  uint32_t opcode;
  uint32_t length;
  char data[512]; // max JSON payload
};
#pragma pack(pop)

// ── Globals ────────────────────────────────────────────────────
static HANDLE g_hPipe = INVALID_HANDLE_VALUE;
static std::atomic<bool> g_running{false};
static std::thread g_pipeThread;
static char g_appId[64] = {0};
static long long g_startTime =
    0; // Recorded once at Init() — keeps Discord timer continuous

// ── Pipe I/O (OVERLAPPED) ──────────────────────────────────────
static bool ConnectPipe() {
  const char *pipeNames[] = {"\\\\.\\pipe\\discord-ipc-0",
                             "\\\\.\\pipe\\discord-ipc-1"};

  for (int i = 0; i < 2; ++i) {
    g_hPipe = CreateFileA(pipeNames[i], GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);

    if (g_hPipe != INVALID_HANDLE_VALUE)
      return true;
  }
  return false;
}

static bool SendFrame(IPC_Opcode opcode, const char *json, int jsonLen) {
  if (g_hPipe == INVALID_HANDLE_VALUE)
    return false;

  // Build header
  char header[8];
  memcpy(header, &opcode, 4);
  memcpy(header + 4, &jsonLen, 4);

  // OVERLAPPED write
  OVERLAPPED ov = {0};
  ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
  if (!ov.hEvent)
    return false;

  DWORD written = 0;
  WriteFile(g_hPipe, header, 8, &written, &ov);
  if (GetLastError() == ERROR_IO_PENDING)
    GetOverlappedResult(g_hPipe, &ov, &written, TRUE);

  if (jsonLen > 0) {
    OVERLAPPED ov2 = {0};
    ov2.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!ov2.hEvent) {
      CloseHandle(ov.hEvent);
      return false;
    }

    WriteFile(g_hPipe, json, jsonLen, &written, &ov2);
    if (GetLastError() == ERROR_IO_PENDING)
      GetOverlappedResult(g_hPipe, &ov2, &written, TRUE);
    CloseHandle(ov2.hEvent);
  }

  CloseHandle(ov.hEvent);
  return true;
}

static bool ReadFrame(char *buffer, int bufSize, int *outLen) {
  if (g_hPipe == INVALID_HANDLE_VALUE)
    return false;

  // Read 8-byte header
  OVERLAPPED ov = {0};
  ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
  if (!ov.hEvent)
    return false;

  char header[8] = {0};
  DWORD read = 0;
  ReadFile(g_hPipe, header, 8, &read, &ov);
  if (GetLastError() == ERROR_IO_PENDING)
    GetOverlappedResult(g_hPipe, &ov, &read, TRUE);
  CloseHandle(ov.hEvent);

  if (read < 8)
    return false;

  uint32_t respOpcode = *(uint32_t *)header;
  uint32_t respLen = *(uint32_t *)(header + 4);

  if (respOpcode == IPC_CLOSE)
    return false;
  if (respLen == 0 || respLen >= (uint32_t)bufSize)
    return false;

  // Read payload
  OVERLAPPED ov2 = {0};
  ov2.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
  if (!ov2.hEvent)
    return false;

  ReadFile(g_hPipe, buffer, respLen, &read, &ov2);
  if (GetLastError() == ERROR_IO_PENDING)
    GetOverlappedResult(g_hPipe, &ov2, &read, TRUE);
  CloseHandle(ov2.hEvent);

  buffer[read] = '\0';
  if (outLen)
    *outLen = (int)read;
  return true;
}

// ── Build JSON ─────────────────────────────────────────────────
static std::string BuildHandshakeJson() {
  return "{\"v\":1,\"client_id\":\"" + std::string(g_appId) + "\"}";
}

static std::string BuildPresenceJson() {
  char buf[1024];
  // Use g_startTime (set once at Init) so Discord shows continuous uptime,
  // not resetting every 15 seconds.
  long long start = g_startTime;
  if (start == 0)
    start = (long long)time(NULL); // fallback
  sprintf_s(buf, sizeof(buf),
            "{"
            "\"cmd\":\"SET_ACTIVITY\","
            "\"args\":{"
            "\"pid\":%d,"
            "\"activity\":{"
            "\"state\":\"Playing RF Online\","
            "\"details\":\"RF Online by Synaptix\","
            "\"timestamps\":{\"start\":%lld}"
            "}"
            "},"
            "\"nonce\":\"%s\""
            "}",
            GetCurrentProcessId(), start, "synaptix_presence_1");
  return std::string(buf);
}

// ── Pipe Thread ────────────────────────────────────────────────
static void PipeThread() {
  // Keep trying to connect (Discord may not be running yet)
  for (int retry = 0; retry < 60 && g_running; ++retry) {
    if (ConnectPipe())
      break;
    Sleep(1000);
  }

  if (g_hPipe == INVALID_HANDLE_VALUE)
    return; // Discord not available

  // Handshake
  std::string handshakeJson = BuildHandshakeJson();
  if (!SendFrame(IPC_HANDSHAKE, handshakeJson.c_str(),
                 (int)handshakeJson.size()))
    return;

  char resp[1024] = {0};
  int respLen = 0;
  if (!ReadFrame(resp, sizeof(resp), &respLen))
    return;

  // Main loop: send presence every 15 seconds
  while (g_running) {
    std::string presenceJson = BuildPresenceJson();
    SendFrame(IPC_FRAME, presenceJson.c_str(), (int)presenceJson.size());

    // Read response (discard)
    char dummy[256] = {0};
    int dummyLen = 0;
    ReadFrame(dummy, sizeof(dummy), &dummyLen);

    // Wait 15 seconds
    for (int i = 0; i < 150 && g_running; ++i)
      Sleep(100);
  }

  // Cleanup
  if (g_hPipe != INVALID_HANDLE_VALUE) {
    CloseHandle(g_hPipe);
    g_hPipe = INVALID_HANDLE_VALUE;
  }
}

// ── Public API ─────────────────────────────────────────────────
void Init(const char *applicationId) {
  if (g_running)
    return; // already started

  // Record start time ONCE — keeps Discord timer continuous
  g_startTime = (long long)time(NULL);

  strncpy_s(g_appId, sizeof(g_appId), applicationId, _TRUNCATE);

  g_running = true;
  g_pipeThread = std::thread(PipeThread);
  g_pipeThread.detach();
}

void Shutdown() {
  g_running = false;

  if (g_hPipe != INVALID_HANDLE_VALUE) {
    // Send CLOSE frame
    SendFrame(IPC_CLOSE, nullptr, 0);
  }

  if (g_pipeThread.joinable())
    g_pipeThread.join();

  if (g_hPipe != INVALID_HANDLE_VALUE) {
    CloseHandle(g_hPipe);
    g_hPipe = INVALID_HANDLE_VALUE;
  }
}

} // namespace DiscordRPC
} // namespace Mods
