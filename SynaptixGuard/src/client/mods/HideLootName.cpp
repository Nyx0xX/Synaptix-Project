#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/ClientStrings.h"
#include "MinHook.h"
#include <cstdio>
#include <cstring>

// =========================================================
// Mod: HideLootName
// =========================================================
// Replaces the name drawn on ground loot items with a
// custom string sent by the server via opcode 801.
// =========================================================

namespace Mods {
namespace HideLootName {

static volatile LONG g_bReady = 0;
static char g_szReplacement[64] = {0};
static FARPROC g_pOriginalDrawName = nullptr;

static const DWORD RVA_GROUND_ITEM_DRAW_NAME = 0x00470980;

char *__fastcall hkDrawName(void *pThis) {
  if (!g_bReady)
    return ((char *(__fastcall *)(void *))g_pOriginalDrawName)(pThis);
  if (SafeRead::IsBad(pThis, 48))
    return ((char *(__fastcall *)(void *))g_pOriginalDrawName)(pThis);
  char *pName = (char *)((BYTE *)pThis + 16);
  char backup[32];
  memcpy(backup, pName, 32);
  size_t len = strlen(g_szReplacement);
  if (len > 31)
    len = 31;
  memcpy(pName, g_szReplacement, len);
  pName[len] = '\0';
  char *result = ((char *(__fastcall *)(void *))g_pOriginalDrawName)(pThis);
  memcpy(pName, backup, 32);
  return result;
}

void Init() {
  MH_STATUS status =
      MH_CreateHook((LPVOID)RVA_GROUND_ITEM_DRAW_NAME, (LPVOID)&hkDrawName,
                    (LPVOID *)&g_pOriginalDrawName);
  if (status != MH_OK)
    return;
  status = MH_EnableHook((LPVOID)RVA_GROUND_ITEM_DRAW_NAME);
  if (status != MH_OK)
    return;
}

void OnPacket(unsigned short opcode, const char *data, int size) {
  if (opcode != 801)
    return;
  if (!data || size <= 0)
    return;
  int strLen = 0;
  while (strLen < size && data[strLen] != '\0')
    strLen++;
  if (strLen >= size || strLen == 0 || strLen > 63)
    return;
  memcpy(g_szReplacement, data, strLen + 1);
  InterlockedExchange(&g_bReady, 1);
}

bool IsActive() { return g_bReady != 0; }

} // namespace HideLootName
} // namespace Mods
