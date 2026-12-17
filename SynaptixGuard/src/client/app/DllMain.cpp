#pragma comment(linker, "/NODEFAULTLIB:LIBCMT")

#include "core/Globals.h"
#include "mods/RecreateLobby.h"
#include "mods/RecreateCharacterSelection.h"
#include "mods/RecreateCharacterCreation.h"
#include "mods/InGameProbe.h"
#include "mods/RecreateHudGauges.h"
#include "mods/RecreateWindowChrome.h"
#include "mods/NativeFont.h"
#include "mods/ItemFormat455Bridge.h"
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "core/ThreadOptimizer.h"
#include "net/ModSyncClient.h"
#include <atomic>
#include "mods/Adapters.h"
#include "mods/CooldownTimer.h"
#include "mods/ClientStrings.h"
#include "mods/AnimusRank.h"
#include "mods/GameCredits.h"
#include "mods/Ping.h"
#include "mods/MountSystem.h"
#include "mods/CameraUnlock.h"
#include "mods/RightClickBuff.h"
#include "mods/MaxStackSize.h"
#include "mods/MapLimitPatch.h"
#include "mods/StatUncap.h"
#include "mods/ItemLock.h"
#include "mods/BuffExtension.h"
#include "mods/NpcBuffer.h"
#include "mods/ItemCollection.h"
#include "mods/AuctionHouse.h"
#include "mods/PartySizeExpansion.h"
#include "mods/AutoReconnect.h"
#include "hooks/D3D.h"
#include "hooks/Grade.h"
#include "hooks/Input.h"
#include "hooks/NpcButtonHook.h"
#include "hooks/UI.h"
#include "hooks/Winsock.h"
#include "nativefix/CloakTooltipType.h"
#include "nativefix/HTTP.h"
#include "nativefix/PatternListUncap.h"
#include "nativefix/WarRenderOptimizer.h"
#include "ui/EtherAtlas.h"
#include "ui/NativeIconProvider.h"
#include "MinHook.h"

// =========================================================
// WATCHDOG: Sync Console with GUI
// =========================================================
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
  // Step 1: Wait for the first window to appear (Max 60s for client)
  for (int i = 0; i < 600; ++i) {
    bool hasWindow = false;
    EnumWindows(EnumWindowsProc, (LPARAM)&hasWindow);
    if (hasWindow) {
      foundWindow = true;
      break;
    }
    Sleep(100);
  }

  if (!foundWindow)
    return;

  // Step 2: Now wait for all windows to disappear
  while (true) {
    Sleep(1000);
    bool hasWindow = false;
    EnumWindows(EnumWindowsProc, (LPARAM)&hasWindow);
    if (!hasWindow) {
      // All GUI windows closed! Kill the console/process.
      FreeConsole();
      TerminateProcess(GetCurrentProcess(), 0);
      return;
    }
  }
}

// CRASH HANDLER (Parity with Server)
LONG WINAPI SynaptixCrashHandler(PEXCEPTION_POINTERS pExceptionInfo) {
  FreeConsole();
  return EXCEPTION_CONTINUE_SEARCH;
}

// =========================================================
// INTERNAL HOOKS: Token Capture
// =========================================================
typedef LPWSTR(WINAPI *tGetCommandLineW)();
tGetCommandLineW OriginalGetCommandLineW = nullptr;

typedef void(WINAPI *tExitProcess)(UINT);
tExitProcess OriginalExitProcess = nullptr;
static std::atomic<bool> s_shutdownStarted{false};

static void RunCleanShutdown(bool waitForThreads) {
  bool expected = false;
  if (!s_shutdownStarted.compare_exchange_strong(expected, true,
                                                 std::memory_order_acq_rel)) {
    return;
  }
  NativeFix::WarRenderOptimizer::Shutdown();
  Hooks::Winsock::Shutdown(waitForThreads);
  Hooks::NpcButtonHook::Shutdown();
  ModRegistry::Get().ShutdownAll();
  UI::EtherAtlas::Shutdown();
  UI::NativeIconProvider::Shutdown();
  Core::ThreadOptimizer::Shutdown();
}

VOID WINAPI hkExitProcess(UINT uExitCode) {
  RunCleanShutdown(true);
  if (OriginalExitProcess)
    OriginalExitProcess(uExitCode);
}

LPWSTR WINAPI hkGetCommandLineW() {
  LPWSTR cmd = OriginalGetCommandLineW();
  if (cmd && g_SessionToken[0] == 0) {
    std::wstring wcmd = cmd;
    size_t pos = wcmd.find(L"/synx:");
    if (pos != std::wstring::npos) {
      std::wstring wtoken = wcmd.substr(pos + 6);
      size_t space = wtoken.find(L" ");
      if (space != std::wstring::npos)
        wtoken = wtoken.substr(0, space);

      size_t converted = 0;
      wcstombs_s(&converted, g_SessionToken, 64, wtoken.c_str(), 63);
    }
  }
  return cmd;
}

// =========================================================
// MAIN INITIALIZATION
// =========================================================
DWORD WINAPI InitSynaptixClient(LPVOID lpParam) {

  // 1. OS Runtime Tuning (DPI fallback, 1ms timer resolution, LFH)
  Core::ThreadOptimizer::InitOsRuntime();

  // 2. Console & Logger (only when diagnostic logging is enabled)
  if (g_bEnableLog) {
    AllocConsole();
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
    SetConsoleTitleA("Synaptix GameGuard - RF_Online.bin");

    // [Safety] Set a handler for the Console Close button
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

  // [WATCHDOG] Monitor for GUI Window Closure
  std::thread(WindowWatchdog).detach();

  // [Safety] Set Crash Handler
  SetUnhandledExceptionFilter(SynaptixCrashHandler);

  // 2. MinHook Init
  if (MH_Initialize() != MH_OK) {
    return 0;
  }

  // Hook Command Line & ExitProcess Early (before engine initializes device)
  MH_CreateHookApi(L"kernel32", "GetCommandLineW", &hkGetCommandLineW,
                   (LPVOID *)&OriginalGetCommandLineW);
  MH_CreateHookApi(L"kernel32", "ExitProcess", &hkExitProcess,
                   (LPVOID *)&OriginalExitProcess);
  MH_EnableHook(MH_ALL_HOOKS);

  Mods::NativeFont::InstallEarly(); // Before native font-cache creation; never patch a live font atlas.
  Mods::ItemFormat455Bridge::InstallEarly(); // Before RF_Online.bin decrypts Item.edf / NDItem.edf / ItemCombine.edf.
  Hooks::D3D::Init();        // Hook Direct3D9 Create early (Internal)

  // =========================================================
  // MOD REGISTRY: Unified Mod Lifecycle
  // =========================================================
  // Registration order = execution order.
  // Dependencies:
  //   - GradeVisuals MUST init before GradeHooks (Features use it)
  //   - Ping MUST render before FPS (FPS reads Ping layout vars)
  //   - Credits registered after HUD overlays so fullscreen Credits renders on top
  // =========================================================
  static ModCredits s_modCredits;
  static ModAnimusRank s_modAnimusRank;
  static ModPing s_modPing;
  static ModGameString s_modGameString;
  static ModGradeVisuals s_modGradeVisuals;
  static ModGradeHooks s_modGradeHooks;
  static ModHideLootName s_modHideLootName;
  static ModWatermark s_modWatermark;
  static ModFPS s_modFPS;
  static ModDiscordRPC s_modDiscordRPC;
  static Mods::ModMountSystem s_modMountSystem;
  static Mods::ModCameraUnlock s_modCameraUnlock;
  static Mods::ModRightClickBuff s_modRightClickBuff;
  static Mods::ModMaxStackSize s_modMaxStackSize;
  static Mods::ModMapLimitPatch s_modMapLimitPatch;
  static Mods::ModStatUncap s_modStatUncap;
  static ModThreadOptimizer s_modThreadOptimizer;

  ModRegistry &registry = ModRegistry::Get();
  registry.Register(&s_modAnimusRank);
  registry.Register(&s_modPing);
  registry.Register(&s_modGameString);
  registry.Register(&s_modGradeVisuals); // Before GradeHooks!
  registry.Register(&s_modGradeHooks);   // After GradeVisuals!
  registry.Register(&s_modHideLootName);
  registry.Register(&Mods::RecreateLobby::Get());
  registry.Register(&Mods::RecreateCharacterSelection::Get());
  registry.Register(&Mods::RecreateCharacterCreation::Get());
  registry.Register(&Mods::RecreateHudGauges::Get()); // HUD gauges restyle (spike: in-pass draw proof), before the passive probe
  registry.Register(&Mods::RecreateWindowChrome::Get()); // Window chrome (spike S5a: survey of the window family), before the passive probe
  registry.Register(&Mods::NativeFont::Get());
  registry.Register(&Mods::InGameProbe::Get()); // Passive in-game UI probe, after the Recreate* mods
  registry.Register(&s_modWatermark);
  registry.Register(&s_modFPS);          // After Ping (layout dep)!
  registry.Register(&s_modCredits);      // Fullscreen overlay after HUD badges!
  registry.Register(&s_modDiscordRPC);   // Discord Rich Presence (player-side)
  registry.Register(&s_modMountSystem);
  registry.Register(&s_modCameraUnlock);
  registry.Register(&s_modRightClickBuff);
  registry.Register(&s_modMaxStackSize);
  registry.Register(&s_modMapLimitPatch);
  registry.Register(&s_modStatUncap);
  registry.Register(&Mods::ModItemLock::Get());
  registry.Register(&Mods::ModBuffExtension::Get());
  registry.Register(&Mods::NpcBuffer::Get());
  registry.Register(&Mods::ModItemCollection::Get());
  registry.Register(&Mods::ModAuctionHouse::Get());
  registry.Register(&Mods::ModPartySizeExpansion::Get());
  registry.Register(&Mods::AutoReconnect::Get()); // After HUD/Credits so Severed Signal renders on top
  registry.Register(&s_modThreadOptimizer);

  // 3. Init Modules
  // [NETWORK] Side-Channel Synchronization (Optional Connection)
  // Must be started AFTER mods are registered but BEFORE registry.InitAll()
  // so that the registry is populated when receiving configuration packets.
  Core::Network::Start();

  registry.InitAll();

  // [FEATURES]
  Features::CooldownTimer::Init();

  // [INFRASTRUCTURE] These are NOT mods — they are core D3D/Input pipeline
  Hooks::Input::Init();      // Hook WndProc for Cursor/Input Logic
  Hooks::Winsock::Init();    // Safe socket capture on connect/WSAConnect
  Hooks::NpcButtonHook::Init(); // sub_4613A0 router (156..255 custom NPC buttons)
  Hooks::UI::ChatCommand::Subscribe([](const char *line) -> bool {
    return Mods::ModAuctionHouse::Get().HandleChatCommand(line);
  });
  Hooks::UI::ChatCommand::Subscribe([](const char *line) -> bool {
    return Mods::ModItemCollection::Get().HandleChatCommand(line);
  });
  Hooks::UI::ChatCommand::Subscribe([](const char *line) -> bool {
    if (Mods::NpcBuffer::Get().IsEnabled() && Mods::NpcBuffer::IsSlashBufferCommand(line)) {
      return Mods::NpcBuffer::Get().OpenSlashTest();
    }
    return false;
  });
  Hooks::UI::ChatCommand::Init(); // Single shared sub_438CE0 slash-command hook

  // [NATIVE ENGINE FIXES]
  NativeFix::CloakTooltipType::Init(); // Fix native CCR CloakItem Type ("Upper" -> "Cloak")
  NativeFix::HTTP::Init();   // Fix 60s freeze on map change & dead analytics requests
  NativeFix::PatternListUncap::Init(); // Expand PatternList.txt limit 2100 -> 16384
  NativeFix::WarRenderOptimizer::Init(); // Adaptive large-scale war R3Engine LOD/budgeting

  return 1;
}

// =========================================================
// DLL ENTRY POINT
// =========================================================
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call,
                      LPVOID lpReserved) {
  switch (ul_reason_for_call) {
  case DLL_PROCESS_ATTACH:
    g_hModule = hModule;
    // Earliest possible DPI awareness setup before any game HWND/D3D device exists.
    Core::ThreadOptimizer::EnableDpiAwareness();
    Core::ThreadOptimizer::CaptureMainThreadId(GetCurrentThreadId());
    DisableThreadLibraryCalls(hModule);
    CreateThread(nullptr, 0, InitSynaptixClient, nullptr, 0, nullptr);
    break;
  case DLL_PROCESS_DETACH:
    Mods::AutoReconnect::Get().SignalShutdown(); // Signal-only, safe under loader lock
    if (lpReserved == nullptr) {
      RunCleanShutdown(false);
    } else {
      Core::ThreadOptimizer::Shutdown();
    }
    break;
  }
  return TRUE;
}

// =========================================================
// LEGACY EXPORTS (Ref: Synaptix.def)
// =========================================================
extern "C" {
// --- Synaptix SDK "API Out" (For External Launchers) ---

__declspec(dllexport) void SynAPI_SetHost(const char *host, int port) {
  Core::Network::SetAuthHost(host, port);
}

__declspec(dllexport) bool SynAPI_Login(const char *user, const char *pass,
                                        char *outToken) {
  return Core::Network::Login(user, pass, outToken);
}

__declspec(dllexport) int
SynAPI_GetServers(Core::Network::SDK_ServerInfo *outServers, int maxCount) {
  return Core::Network::GetServerList(outServers, maxCount);
}

__declspec(dllexport) bool SynAPI_Launch(int serverID, const char *token,
                                         const char *gameExe) {
  return Core::Network::LaunchGame(serverID, token, gameExe);
}

// --- Legacy Exports ---
void SynaptixInit() {}
void SynaptixVersion() {}
void SynaptixConfig() {}
}
