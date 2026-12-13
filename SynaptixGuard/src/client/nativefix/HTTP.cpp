#include "nativefix/HTTP.h"
#include "core/Logger.h"
#include "MinHook.h"
#include <windows.h>
#include <shellapi.h>
#include <cstring>

namespace NativeFix {
namespace HTTP {

// Target RVAs in RF_Online.bin (Base 0x00400000)
// 1. sub_79AC80: GameAnalytics Event Dispatcher (__thiscall, 28 bytes args)
// 2. sub_84D5B0: Internal curl_easy_perform (__cdecl, 1 param)
static const uintptr_t ADDR_GameAnalytics_Event = 0x0079AC80;
static const uintptr_t ADDR_curl_easy_perform   = 0x0084D5B0;

typedef int (__cdecl *tCurlEasyPerform)(void* curl);
static tCurlEasyPerform Original_CurlEasyPerform = nullptr;

typedef HINSTANCE (WINAPI *tShellExecuteA)(
    HWND hwnd,
    LPCSTR lpOperation,
    LPCSTR lpFile,
    LPCSTR lpParameters,
    LPCSTR lpDirectory,
    INT nShowCmd
);
static tShellExecuteA Original_ShellExecuteA = nullptr;

// Instantly returns CURLE_COULDNT_CONNECT (7) to prevent synchronous 60s freeze
static int __cdecl hkCurlEasyPerform(void* curl) {
    return 7;
}

// Drops outbound browser requests to offline legacy billing/analytics domains
static HINSTANCE WINAPI hkShellExecuteA(
    HWND hwnd,
    LPCSTR lpOperation,
    LPCSTR lpFile,
    LPCSTR lpParameters,
    LPCSTR lpDirectory,
    INT nShowCmd
) {
    if (lpFile) {
        if (strstr(lpFile, "daum.net") || 
            strstr(lpFile, "5u56.com") || 
            strstr(lpFile, "gameanalytics.com")) {
            // Core::Log("[NativeFix::Http] Blocked outbound URL: %s", lpFile);
            return reinterpret_cast<HINSTANCE>(42);
        }
    }
    return Original_ShellExecuteA(hwnd, lpOperation, lpFile, lpParameters, lpDirectory, nShowCmd);
}

static bool PatchMemory(uintptr_t address, const unsigned char* bytes, size_t size) {
    DWORD oldProtect = 0;
    if (VirtualProtect(reinterpret_cast<LPVOID>(address), size, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        memcpy(reinterpret_cast<void*>(address), bytes, size);
        VirtualProtect(reinterpret_cast<LPVOID>(address), size, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), size);
        return true;
    }
    return false;
}

void Init() {
    // 1. Patch GameAnalytics event dispatcher (sub_79AC80) directly with ret 0x1C
    const unsigned char patchRet1C[3] = { 0xC2, 0x1C, 0x00 };
    PatchMemory(ADDR_GameAnalytics_Event, patchRet1C, sizeof(patchRet1C));

    // 2. Hook curl_easy_perform (sub_84D5B0) failsafe
    if (MH_CreateHook(
            reinterpret_cast<LPVOID>(ADDR_curl_easy_perform),
            reinterpret_cast<LPVOID>(&hkCurlEasyPerform),
            reinterpret_cast<LPVOID*>(&Original_CurlEasyPerform)
        ) == MH_OK) {
        MH_EnableHook(reinterpret_cast<LPVOID>(ADDR_curl_easy_perform));
    }

    // 3. Hook ShellExecuteA to filter dead URLs
    if (MH_CreateHookApi(
            L"shell32",
            "ShellExecuteA",
            reinterpret_cast<LPVOID>(&hkShellExecuteA),
            reinterpret_cast<LPVOID*>(&Original_ShellExecuteA)
        ) == MH_OK) {
        MH_EnableHook(MH_ALL_HOOKS);
    }
}

} // namespace HTTP
} // namespace NativeFix
