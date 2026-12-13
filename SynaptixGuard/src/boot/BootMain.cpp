#include <Windows.h>
#include <cstdio>

// =============================================================
// SYNAPTIX BOOT LOADER (ANTI-RE PROXY STUB)
// =============================================================
// String Obfuscation Strategy: Runtime XOR decryption.
// Strings are stored as raw byte arrays in .data section.
// They are NEVER visible as plain text in IDA Pro or Hex Editors.
// Key: 0x6A (changed per release)
// =============================================================

static inline void xor_decrypt(char *buf, const unsigned char *enc,
                               size_t len) {
  for (size_t i = 0; i < len; ++i)
    buf[i] = enc[i] ^ 0x6A;
}

// "Synaptix\Bin\Synaptix-core.dll" XOR'd with 0x6A (null stored as 0x6A ->
// decrypts to 0x00)
static const unsigned char ENC_COREPATH[] = {
    0x39, 0x13, 0x04, 0x0B, 0x1A, 0x1E, 0x03, 0x12, // Synaptix
    0x36, 0x28, 0x03, 0x04, 0x36,                   // Backslash Bin Backslash
    0x39, 0x13, 0x04, 0x0B, 0x1A, 0x1E, 0x03, 0x12, // Synaptix
    0x47, 0x09, 0x05, 0x18, 0x0F,                   // -core
    0x44, 0x0E, 0x06, 0x06,                         // .dll
    0x6A                                            // null
};

// "kernel32.dll" XOR'd with 0x6A
static const unsigned char ENC_KERNEL32[] = {
    0x01, 0x0F, 0x18, 0x04, 0x0F, 0x06, 0x59, 0x58, // kernel32
    0x44, 0x0E, 0x06, 0x06,                         // .dll
    0x6A                                            // null
};

// "LoadLibraryExA" XOR'd with 0x6A
static const unsigned char ENC_LOADLIB[] = {
    0x26, 0x05, 0x0B, 0x0E, 0x26, 0x03, 0x08, 0x18, // LoadLibr
    0x0B, 0x18, 0x13, 0x2F, 0x12, 0x2B,             // aryExA
    0x6A                                            // null
};

// =============================================================
// ANTI-DEBUGGING TRAP (Simplified - no crash risk)
// =============================================================
static void AntiDebug() {
  if (IsDebuggerPresent()) {
    while (true) {
      Sleep(60000);
    }
  }
}

static void Synaptix_LoadCore() {
  AntiDebug();

  char exeDir[MAX_PATH] = {0};
  GetModuleFileNameA(NULL, exeDir, MAX_PATH);

  char* lastSlash = exeDir;
  for (char* p = exeDir; *p; ++p)
      if (*p == '\\' || *p == '/') lastSlash = p;
  *(lastSlash + 1) = '\0';

  // Decrypt the relative suffix: "Synaptix\Bin\Synaptix-core.dll"
  char relPath[64] = {0}; // Increased buffer to prevent any stack overflow possibility
  xor_decrypt(relPath, ENC_COREPATH, sizeof(ENC_COREPATH));

  // Combine: exeDir + relPath
  char fullCorePath[MAX_PATH] = {0};
  snprintf(fullCorePath, sizeof(fullCorePath), "%s%s", exeDir, relPath);

  // Dynamic API resolution (hides imports from static analysis)
  char kernel32[32] = {0}, loadLib[32] = {0};
  xor_decrypt(kernel32, ENC_KERNEL32, sizeof(ENC_KERNEL32));
  xor_decrypt(loadLib, ENC_LOADLIB, sizeof(ENC_LOADLIB));

  HMODULE hKernel = GetModuleHandleA(kernel32);
  if (!hKernel) ExitProcess(0);

  typedef HMODULE(WINAPI* tLoadLibEx)(LPCSTR, HANDLE, DWORD);
  tLoadLibEx pLoadEx = (tLoadLibEx)GetProcAddress(hKernel, loadLib);
  if (!pLoadEx) ExitProcess(0);

  HMODULE hCore = pLoadEx(fullCorePath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);

  if (!hCore) {
    char errMsg[512] = {0};
    snprintf(errMsg, sizeof(errMsg),
        "  Synaptix GameGuard has encountered a fatal error.\n\n"
        "  ERROR DETAILS (FAILED TO LOAD CORE):\n"
        "  Path Decrypted : %s\n"
        "  API Decrypted  : %s -> %s\n"
        "  WinError       : %lu\n\n"
        "  This server cannot run without the Synaptix GameGuard\n"
        "  Please reinstall or contact your administrator.\n\n"
        "  ZoneServer will now terminate.",
        fullCorePath, kernel32, loadLib, GetLastError());

    MessageBoxA(NULL, errMsg, "  Synaptix GameGuard  \x97  Fatal Error",
                MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    ExitProcess(0);
  }
}

// =============================================================
// EXPORT ANCHOR (Required for CFF Explorer IAT Injection)
// =============================================================
extern "C" __declspec(dllexport) void Synaptix_Wakeup() {}

// =============================================================
// DLL ENTRY POINT
// =============================================================
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID) {
  if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(hModule);
    Synaptix_LoadCore();
  }
  return TRUE;
}