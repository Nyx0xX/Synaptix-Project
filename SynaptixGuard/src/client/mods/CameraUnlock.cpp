#include "mods/CameraUnlock.h"
#include "core/SafeRead.h"
#include "core/Logger.h"
#include "MinHook.h"
#include <windows.h>

namespace Mods {

static float s_fCameraMaxDistance = 500.0f; // Default fallback (server-driven)
static bool s_bEnabled = true;

typedef double(__thiscall *t_GetCameraMaxDist)(void *pThis, int raceIndex);
static t_GetCameraMaxDist oGetCameraMaxDist = nullptr;

// Hook for sub_538280 (0x00538280): CCamera::GetMaxDistance(int raceIndex)
// Original implementation: return this[raceIndex + 71]; (array of floats at offset 0x11C)
static double __fastcall hkGetCameraMaxDist(void *pThis, void *edx, int raceIndex) {
  if (!s_bEnabled) {
    return oGetCameraMaxDist ? oGetCameraMaxDist(pThis, raceIndex) : 250.0;
  }
  // Zero hardcoding: completely driven by server-streamed MaxDistance from Lua
  return (double)s_fCameraMaxDistance;
}

void ModCameraUnlock::Init() {
  uintptr_t addrGetMaxDist = 0x00538280;
  if (MH_CreateHook((LPVOID)addrGetMaxDist, (LPVOID)hkGetCameraMaxDist,
                    (LPVOID *)&oGetCameraMaxDist) == MH_OK) {
    MH_EnableHook((LPVOID)addrGetMaxDist);
  } else {
    // Core::Log("[CameraUnlock] Failed to hook sub_538280!\n");
  }
}

void ModCameraUnlock::Update(int gameState) {
  s_bEnabled = IsEnabled();

  // When in-game (gameState == 20), also synchronize the internal CCamera array
  // at offset 0x11C (indices 71..75) so any subsystem reading raw memory directly gets the new distance.
  if (gameState == 20 && s_bEnabled) {
    float **ppCamera = (float **)0x027BB9AC; // dword_27BB9AC
    if (ppCamera && !SafeRead::IsBad(ppCamera, sizeof(float *))) {
      float *pCamera = *ppCamera;
      if (pCamera && !SafeRead::IsBad(pCamera, 304)) {
        // Indices 71..75 (offsets 284..300, 0x11C..0x12C)
        for (int i = 0; i < 5; ++i) {
          if (pCamera[71 + i] != s_fCameraMaxDistance) {
            pCamera[71 + i] = s_fCameraMaxDistance;
          }
        }
      }
    }
  }
}

void ModCameraUnlock::OnPacket(unsigned short opcode, const char *data, int size) {
  // Opcode 1001: CameraConfigReply (S2C_SEND_CAMERA_CONFIG)
  if (opcode == 1001 && data && size >= (int)sizeof(float)) {
    float serverMaxDist = *(const float *)data;
    if (serverMaxDist > 0.0f) {
      s_fCameraMaxDistance = serverMaxDist;
    }
  }
}

float ModCameraUnlock::GetMaxDistance() {
  return s_fCameraMaxDistance;
}

void ModCameraUnlock::SetMaxDistance(float dist) {
  if (dist > 0.0f) {
    s_fCameraMaxDistance = dist;
  }
}

} // namespace Mods
