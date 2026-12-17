#include "core/Globals.h" // Handles WINSOCK/WIN32 defines

// DISABLE ALL DEBUG CRT ASSERTIONS IN RELEASE
#ifndef _DEBUG
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define _CRT_NONSTDC_NO_WARNINGS
#define _NO_CRT_STDIO_INLINE
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>
#include <winsock2.h>
#include <timeapi.h>

#include "MinHook.h"
#include "net/ModSyncServer.h"
#include "lua/LuaManager.h"
#include "lua/Memory.h"
#include "net/Network.h"


// ... existing code ...

#include "core/Core.h"
#include "core/LicenseManager.h"
#include "core/Logger.h"
#include "hooks/Hooks.h"
#include "hooks/Patches.h"
#include "lua/Player.h"
#include "mods/AutoReconnect.h"
#include "res/resource.h"

// LuaJIT
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// Link libraries
#pragma comment(lib, "lua51.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "legacy_stdio_definitions.lib")

// Ignore conflicting static runtime libraries (Fix LNK4098)
#pragma comment(linker, "/NODEFAULTLIB:LIBCMT")

// CRT STUB FUNCTIONS (Fix Linker Errors LNK2001 in Release builds)
// =========================================================
#ifndef _DEBUG
extern "C" {
// Suppress "inconsistent dll linkage" warning because we are overriding DLL
// functions
#pragma warning(push)
#pragma warning(disable : 4273)

// Stub for __imp__invalid_parameter
void __cdecl _invalid_parameter(const wchar_t *expression,
                                const wchar_t *function, const wchar_t *file,
                                unsigned int line, uintptr_t pReserved) {
  (void)expression;
  (void)function;
  (void)file;
  (void)pReserved;
  printf("[Synaptix] CRT _invalid_parameter invoked (line %u)\n", line);
}

// Stub for __imp__CrtDbgReport
int __cdecl _CrtDbgReport(int reportType, const char *filename, int linenumber,
                          const char *moduleName, const char *format, ...) {
  // Do nothing in release mode
  return 0;
}
#pragma warning(pop)
}
#endif

// =========================================================
// GLOBAL VARIABLES
// =========================================================
HMODULE g_hModule = nullptr;
// L_Main Definition for Linker Compatibility
lua_State *L_Main = nullptr;

// =========================================================
// HELPER FUNCTIONS
// =========================================================
void SynaptixLog(const char *msg) {
  // Balanced Padding: Prefix [Synaptix::Core] is 16 chars.
  // We use 20 chars total for the prefix block to keep it perfectly aligned.
  printf("%-20s %s\n", "[Synaptix::Core]", msg);

  // File Logging
  std::string absPath = SynaptixCore::GetAbsoluteFilePath("Synaptix\\Synaptix.log");
  FILE *fp = fopen(absPath.c_str(), "a");
  if (fp) {
    fprintf(fp, "[Synaptix::Core] %s\n", msg);
    fclose(fp);
  }
}

void FixDllDirectory() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(g_hModule, path, MAX_PATH);
  wchar_t *lastSlash = wcsrchr(path, L'\\');
  if (!lastSlash)
    lastSlash = wcsrchr(path, L'/');
  if (lastSlash)
    *lastSlash = L'\0';
  SetDllDirectoryW(path);
}

// =========================================================
// INITIALIZATION ROUTINES
// =========================================================

void SetColor(int color) {
  HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
  SetConsoleTextAttribute(hConsole, color);
}

void InitSynaptix();

static void ApplyIconToWindow(HWND hwnd, HICON hBig, HICON hSmall) {
  if (!IsWindow(hwnd))
    return;
  if (hBig) {
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hBig));
    SetClassLongPtrW(hwnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(hBig));
  }
  if (hSmall) {
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                 reinterpret_cast<LPARAM>(hSmall));
    SetClassLongPtrW(hwnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(hSmall));
  }
}

struct IconApplyContext {
  DWORD pid;
  HICON hBig;
  HICON hSmall;
};

static BOOL CALLBACK ApplyIconEnumProc(HWND hwnd, LPARAM lParam) {
  auto *ctx = reinterpret_cast<IconApplyContext *>(lParam);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == ctx->pid && (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) == 0) {
    ApplyIconToWindow(hwnd, ctx->hBig, ctx->hSmall);
  }
  return TRUE;
}

static void ApplyZoneServerWindowIcon() {
  static HICON s_iconBig = nullptr;
  static HICON s_iconSmall = nullptr;
  static bool s_loaded = false;
  if (!s_loaded) {
    s_loaded = true;
    if (g_hModule) {
      s_iconBig = static_cast<HICON>(LoadImageW(
          g_hModule, MAKEINTRESOURCEW(IDI_ZONESERVER_ICON), IMAGE_ICON,
          GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
      s_iconSmall = static_cast<HICON>(LoadImageW(
          g_hModule, MAKEINTRESOURCEW(IDI_ZONESERVER_ICON), IMAGE_ICON,
          GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    }
  }
  if (HWND consoleHwnd = GetConsoleWindow()) {
    ApplyIconToWindow(consoleHwnd, s_iconBig, s_iconSmall);
  }
  IconApplyContext ctx{GetCurrentProcessId(), s_iconBig, s_iconSmall};
  EnumWindows(ApplyIconEnumProc, reinterpret_cast<LPARAM>(&ctx));
}

// Helper: Check if the process has any visible non-console windows
static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == GetCurrentProcessId() && IsWindowVisible(hwnd)) {
    char className[256];
    if (GetClassNameA(hwnd, className, sizeof(className))) {
      // Ignore the console window itself
      if (strcmp(className, "ConsoleWindowClass") != 0) {
        *(bool *)lParam = true;
        return FALSE; // Stop enum
      }
    }
  }
  return TRUE;
}

static void WindowWatchdog() {
  bool foundWindow = false;
  // Step 1: Wait for the first window to appear (Grace Period: 30s)
  for (int i = 0; i < 300; ++i) {
    bool hasWindow = false;
    EnumWindows(EnumWindowsProc, (LPARAM)&hasWindow);
    if (hasWindow) {
      foundWindow = true;
      ApplyZoneServerWindowIcon();
      break;
    }
    Sleep(100);
  }

  if (!foundWindow)
    return;

  // Step 2: Now wait for all windows to disappear with a "Confirm Closed" loop
  int disappearCount = 0;
  while (true) {
    Sleep(1000);
    bool hasWindow = false;
    EnumWindows(EnumWindowsProc, (LPARAM)&hasWindow);

    if (!hasWindow) {
      disappearCount++;
      // Must be gone for 5 consecutive seconds to be considered truly closed
      if (disappearCount >= 5) {
        FreeConsole();
        TerminateProcess(GetCurrentProcess(), 0);
        return;
      }
    } else {
      disappearCount = 0; // Reset if window reappears (loading screen etc)
    }
  }
}

void CreateSynaptixConsole() {
  AllocConsole();
  freopen("CONOUT$", "w", stdout);
  freopen("CONOUT$", "w", stderr);

  // 1. Ekstrak nama asli program (.exe) yang dijalankan
  wchar_t exePath[MAX_PATH];
  GetModuleFileNameW(NULL, exePath, MAX_PATH);
  std::wstring pathStr(exePath);
  size_t lastSlash = pathStr.find_last_of(L"\\/");
  std::wstring exeName = (lastSlash != std::wstring::npos)
                             ? pathStr.substr(lastSlash + 1)
                             : pathStr;

  // 2. Pasang nama Konsol Dinamis berdasar Target
  std::wstring title = L"Synaptix GameGuard - " + exeName;
  SetConsoleTitleW(title.c_str());
  ApplyZoneServerWindowIcon();

  // 3. Terapkan Layout Fixed Resolution (Lebar ~100 Col, lock Resizing)
  HWND hwnd = GetConsoleWindow();
  if (hwnd) {
    // Hapus kemampuan Minimize dan Resizing Window agar paten.
    LONG style = GetWindowLong(hwnd, GWL_STYLE);
    style = style & ~WS_MAXIMIZEBOX & ~WS_SIZEBOX;
    SetWindowLong(hwnd, GWL_STYLE, style);

    // Terapkan Buffer Size yang besar agar bisa di-scroll (100 kolom x 5000
    // baris)
    COORD bufferSize = {100, 5000};
    SetConsoleScreenBufferSize(GetStdHandle(STD_OUTPUT_HANDLE), bufferSize);

    // Atur ukuran Window fisik agar tetap rapi (30 baris)
    SMALL_RECT windowSize = {0, 0, 99, 29};
    SetConsoleWindowInfo(GetStdHandle(STD_OUTPUT_HANDLE), TRUE, &windowSize);
  }

  // 4. Aktifkan Fitur Modern Console (ANSI Colors/Virtual Terminal)
  HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD dwMode = 0;
  if (GetConsoleMode(hOut, &dwMode)) {
    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
  }

  FixDllDirectory();

  SetConsoleCtrlHandler(
      [](DWORD ctrlType) -> BOOL {
        if (ctrlType == CTRL_CLOSE_EVENT) {
          TerminateProcess(GetCurrentProcess(), 0);
          return TRUE;
        }
        return FALSE;
      },
      TRUE);
}

void PrintSynaptixBanner() {
  lua_State *L = Synaptix::LuaManager::GetState();

  // Default values if Lua fails
  std::string codename = "Synaptix GameGuard";
  std::string version = "1.0";
  std::string discord = "Unknown";

  if (L) {
    int top = lua_gettop(L);
    lua_getglobal(L, "Synaptix");
    if (lua_istable(L, -1)) {
      lua_getfield(L, -1, "Codename");
      if (lua_isstring(L, -1))
        codename = lua_tostring(L, -1);
      lua_pop(L, 1);
      lua_getfield(L, -1, "Version");
      if (lua_isstring(L, -1))
        version = lua_tostring(L, -1);
      lua_pop(L, 1);
      lua_getfield(L, -1, "Discord");
      if (lua_isstring(L, -1))
        discord = lua_tostring(L, -1);
      lua_pop(L, 1);
    }
    lua_settop(L, top);
  }

  // Brand Header (Cyan)
  SetColor(11);
  printf("\n");
  printf("  ____                              _   _        \n");
  printf(" / ___|  _   _   _ __     __ _   _ __ | |_  (_)  __  __\n");
  printf(" \\___ \\ | | | | | '_ \\   / _` | | '_ \\| __| | |  \\ \\/ /\n");
  printf("  ___) || |_| | | | | | | (_| | | |_) | |_  | |   >  < \n");
  printf(" |____/  \\__, | |_| |_|  \\__,_| | .__/ \\__| |_|  /_/\\_\\\n");
  printf("         |___/                  |_|                    \n");
  printf("\n");

  SetColor(11); // Cyan for Brand
  printf("  [ %s ]\n", codename.c_str());
  SetColor(15); // White for Info
  printf("  >> Discord: %s\n", discord.c_str());
  printf("  >> Version: %s\n", version.c_str());
  printf("\n");
  SetColor(7); // Reset
}

ULONGLONG g_StartTick = 0;

void InitSynaptix() {
  g_StartTick = GetTickCount64();
  CreateSynaptixConsole();

  // [WATCHDOG] Monitor for GUI Window Closure
  // This ensures the console dies when the main ZoneServer GUI is closed.
  std::thread(WindowWatchdog).detach();

  // 1. Initialize MinHook
  // SynaptixLog("Initializing MinHook...");
  if (MH_Initialize() != MH_OK) {
    SetColor(12); // Red
    SynaptixLog("FATAL: MinHook Init Failed!");
    return;
  }
  // SynaptixLog("[Performance] High-Resolution Timer Active (1ms).");

  // 2. Initialize Lua Engine (Creates State, Registers C++ Globals)
  Synaptix::LuaManager::Init();

  // Load just the CoreConfig so PrintSynaptixBanner can read the latest info
  Synaptix::LuaManager::ExecuteFile(SynaptixCore::GetAbsoluteFilePath("Synaptix/System/CoreConfig.lua"));

  PrintSynaptixBanner(); // Dynamic Art using Lua Info
  printf("%-20s %s\n", "[Synaptix::Kernel]", "High-Resolution Timer Active (1ms).");

  // Execute the Main Boot Script (Init.lua)
  if (!Synaptix::LuaManager::ExecuteFile(SynaptixCore::GetAbsoluteFilePath("Synaptix/System/Init.lua"))) {
    if (SynaptixCore::IsDebugMode())
      printf("[Synaptix] FATAL: Failed to load Synaptix/System/Init.lua\n");
  }

  // Parse client configuration at boot
  Synaptix::LuaManager::ParseClientModConfig();
  Synaptix::LuaManager::ParseUIConfig();

  // Sequentially establish the SSMS AutoDeploy so it prints exactly AFTER
  // [Synaptix::Mods]!
  SynaptixCore::DeployDatabaseConfig();

  // Bridge Legacy Global for Network/Player modules
  L_Main = Synaptix::LuaManager::GetState();
  if (L_Main) {
    // SynaptixLog("Lua Bridge: Active.");
  } else {
    SetColor(12);
    SynaptixLog("FATAL: Lua Bridge Failed.");
    SetColor(7);
  }

  // 3. Register Synaptix C++ Core Modules
  SynaptixPlayer::Register(L_Main);
  SynaptixMemory::Register(L_Main);

  // 4. Wire fail-closed entitlement checker (no FFI/HWID calls under DllMain)
  // and start ModSync Server Network Engine (Port 10005)
  Synaptix::ModSyncServer::Get().SetEntitlementChecker(
      [](const std::string &modName) {
        return Synaptix::LicenseManager::IsModAllowed(modName);
      },
      []() { return Synaptix::LicenseManager::IsLicensed(); });
  Synaptix::ModSyncServer::Get().Start(10005);

  // 5. Install Delayed Trigger Hooks (CMainThread::Init and OnLoop)
  SynaptixCore::SetupTriggerHook();

  SetColor(7);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call,
                      LPVOID lpReserved) {
  switch (ul_reason_for_call) {
  case DLL_PROCESS_ATTACH:
    g_hModule = hModule;
    DisableThreadLibraryCalls(hModule);

    // [KERNEL HIGH-RESOLUTION TIMER]
    // Eliminate 15.6ms Windows default timer jitter for server tick loops
    timeBeginPeriod(1);

    // RUN SYNCHRONOUSLY
    // Because we moved from a Suspend-Inject Launcher to an IAT Proxy Load,
    // ZoneServer is no longer paused during injection. We MUST block DllMain
    // to guarantee all hooks and Lua scripts are loaded before the server
    // starts its WinMain routine.
    InitSynaptix();
    break;
  case DLL_PROCESS_DETACH:
    timeEndPeriod(1);
    Mods::AutoReconnect::SignalShutdown();
    Synaptix::LicenseManager::Shutdown();
    SynaptixNetwork::UninstallHooks();
    SynaptixLogger::Shutdown();
    break;
  }
  return TRUE;
}
