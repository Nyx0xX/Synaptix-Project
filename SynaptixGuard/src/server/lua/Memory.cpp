#include "lua/Memory.h"
#include "MinHook.h"
#include "core/Core.h" // [NEW] For IsDebugMode()
#include "core/Globals.h"
#include <stdio.h>
#include <stdlib.h>


// [SYNAPTIX] MIMALLOC INTEGRATION (SAFE HYBRID MODE)
// Hook ONLY Engine allocators - leave System/CRT alone

#ifdef USE_MIMALLOC
#include <mimalloc.h>
#endif

extern void SynaptixLog(const char *msg);

// =============================================================
// HELPER: ASLR CALCULATION
// =============================================================
const uintptr_t IDA_BASE = 0x140000000; // Base Address x64 standard

uintptr_t GetRealAddress(uintptr_t idaAddress) {
  static uintptr_t moduleBase = (uintptr_t)GetModuleHandle(NULL);
  return moduleBase + (idaAddress - IDA_BASE);
}

// =============================================================
// TYPEDEF (ENGINE ONLY)
// =============================================================
typedef void *(__fastcall *t_Jmalloc)(int size);
typedef void(__fastcall *t_FreePointer)(void *ptr);
typedef void *(__fastcall *t_Dmalloc)(int size);

t_Jmalloc fpJmalloc = nullptr;
t_FreePointer fpFreePointer = nullptr;
t_Dmalloc fpDmalloc = nullptr;

// =============================================================
// DETOURS (HANYA UNTUK ENGINE RF)
// =============================================================

// TIDAK hook InitJmalloc agar engine inisialisasi normal
// TIDAK hook MSVCRT malloc/free (mencegah conflict dengan Debug CRT)
// TIDAK override operator new/delete (mencegah conflict dengan MFC)

void *__fastcall Detour_Jmalloc(int size) {
  if (size < 0)
    return nullptr;
#ifdef USE_MIMALLOC
  return mi_malloc((size_t)size);
#else
  return malloc((size_t)size);
#endif
}

void __fastcall Detour_FreePointer(void *ptr) {
  if (!ptr)
    return;
#ifdef USE_MIMALLOC
  if (mi_is_in_heap_region(ptr)) {
    mi_free(ptr);
  } else if (fpFreePointer) {
    fpFreePointer(ptr);
  }
#else
  free(ptr);
#endif
}

void *__fastcall Detour_Dmalloc(int size) {
  if (size < 0)
    return nullptr;
#ifdef USE_MIMALLOC
  return mi_malloc((size_t)size);
#else
  return malloc((size_t)size);
#endif
}

// =============================================================
// INSTALLATION (SAFE HYBRID MODE)
// =============================================================

void SynaptixMemory::InstallHooks() {
#ifdef USE_MIMALLOC
  mi_version(); // Init library
#endif

  if (SynaptixCore::IsDebugMode())
    SynaptixLog("[Memory] Installing Hooks (Safe Hybrid Mode)...");

  // DATA ADDRESS DARI IDA
  uintptr_t ida_Jmalloc = 0x140431000;
  uintptr_t ida_FreePointer = 0x140431110;
  uintptr_t ida_Dmalloc = 0x1404311F0;

  // Hitung Address Asli (ASLR)
  LPVOID real_Jmalloc = (LPVOID)GetRealAddress(ida_Jmalloc);
  LPVOID real_FreePointer = (LPVOID)GetRealAddress(ida_FreePointer);
  LPVOID real_Dmalloc = (LPVOID)GetRealAddress(ida_Dmalloc);

  char logBuf[256];
  sprintf_s(logBuf,
            "[Memory] Base: %p | Jmalloc: %p | FreePointer: %p | Dmalloc: %p",
            (void *)GetModuleHandle(NULL), real_Jmalloc, real_FreePointer,
            real_Dmalloc);
  if (SynaptixCore::IsDebugMode())
    SynaptixLog(logBuf);

  // Create Hooks (Engine Only - NO MSVCRT, NO new/delete)
  bool hookOK = true;
  if (MH_CreateHook(real_Jmalloc, &Detour_Jmalloc, (LPVOID *)&fpJmalloc) !=
      MH_OK) {
    SynaptixLog("[Memory] FAILED: Hook Jmalloc");
    hookOK = false;
  }
  if (MH_CreateHook(real_FreePointer, &Detour_FreePointer,
                    (LPVOID *)&fpFreePointer) != MH_OK) {
    SynaptixLog("[Memory] FAILED: Hook FreePointer");
    hookOK = false;
  }
  if (MH_CreateHook(real_Dmalloc, &Detour_Dmalloc, (LPVOID *)&fpDmalloc) !=
      MH_OK) {
    SynaptixLog("[Memory] FAILED: Hook Dmalloc");
    hookOK = false;
  }

  // Enable Hooks
  if (MH_EnableHook(MH_ALL_HOOKS) == MH_OK && hookOK) {
#ifdef USE_MIMALLOC
    SynaptixLog(
        "[Memory] Hybrid Mode Active (Engine: mimalloc | System: Default)");
    OutputDebugStringA("[SYNAPTIX] Memory: Hybrid Mode Active (Engine: "
                       "mimalloc | System: Default)");
#else
    /*
    SynaptixLog(
        "[Memory] Hybrid Mode Active (Engine: malloc | System: Default)");
    */
#endif
  } else {
    SynaptixLog("[Memory] CRITICAL: Memory Hook Failed!");
    OutputDebugStringA("[SYNAPTIX] CRITICAL: Memory Hook Failed!");
  }
}

// =============================================================
// LUA API (Memory Read/Write)
// =============================================================

// Helper to Change Memory Protection and Write
template <typename T> bool WriteMemory(uintptr_t address, T value) {
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)address, sizeof(T), PAGE_EXECUTE_READWRITE,
                     &oldProtect)) {
    *(T *)address = value;
    VirtualProtect((LPVOID)address, sizeof(T), oldProtect, &oldProtect);
    return true;
  }
  return false;
}

// Synaptix.Memory.WriteInt(address, value)
int SynaptixMemory::Lua_WriteInt(lua_State *L) {
  uintptr_t address = (uintptr_t)lua_tonumber(L, 1);
  int value = (int)lua_tonumber(L, 2);

  if (address == 0) {
    lua_pushboolean(L, false);
    return 1;
  }

  bool success = WriteMemory<int>(address, value);
  lua_pushboolean(L, success);
  return 1;
}

// Synaptix.Memory.ReadInt(address)
int SynaptixMemory::Lua_ReadInt(lua_State *L) {
  uintptr_t address = (uintptr_t)lua_tonumber(L, 1);

  if (IsBadReadPtr((void *)address, sizeof(int))) {
    lua_pushnil(L);
  } else {
    int value = *(int *)address;
    lua_pushinteger(L, value);
  }
  return 1;
}

// Synaptix.Memory.ReadByte(address)
int SynaptixMemory::Lua_ReadByte(lua_State *L) {
  uintptr_t address = (uintptr_t)lua_tonumber(L, 1);

  if (IsBadReadPtr((void *)address, sizeof(unsigned char))) {
    lua_pushnil(L);
  } else {
    unsigned char value = *(unsigned char *)address;
    lua_pushinteger(L, value);
  }
  return 1;
}

// Synaptix.Memory.WriteByte(address, value)
int SynaptixMemory::Lua_WriteByte(lua_State *L) {
  uintptr_t address = (uintptr_t)lua_tonumber(L, 1);
  unsigned char value = (unsigned char)lua_tonumber(L, 2);

  if (address == 0) {
    lua_pushboolean(L, false);
    return 1;
  }

  bool success = WriteMemory<unsigned char>(address, value);
  lua_pushboolean(L, success);
  return 1;
}

// Synaptix.Memory.WriteDouble(address, value)
int SynaptixMemory::Lua_WriteDouble(lua_State *L) {
  uintptr_t address = (uintptr_t)lua_tonumber(L, 1);
  double value = (double)lua_tonumber(L, 2);

  if (address == 0) {
    lua_pushboolean(L, false);
    return 1;
  }

  bool success = WriteMemory<double>(address, value);
  lua_pushboolean(L, success);
  return 1;
}

static const luaL_Reg memory_funcs[] = {
    {"WriteInt", SynaptixMemory::Lua_WriteInt},
    {"ReadInt", SynaptixMemory::Lua_ReadInt},
    {"ReadByte", SynaptixMemory::Lua_ReadByte},
    {"WriteByte", SynaptixMemory::Lua_WriteByte},
    {"WriteDouble", SynaptixMemory::Lua_WriteDouble},
    {NULL, NULL}};

void SynaptixMemory::Register(lua_State *L) {
  // Create Global Table "Synaptix" if not exists
  lua_getglobal(L, "Synaptix");
  if (lua_isnil(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setglobal(L, "Synaptix");
  }

  // Create Table "Memory" inside "Synaptix"
  lua_pushstring(L, "Memory");
  lua_newtable(L);

  // Register Functions
  luaL_register(L, NULL, memory_funcs);

  // Set "Memory" table into "Synaptix"
  lua_settable(L, -3); // Synaptix.Memory = {}

  lua_pop(L, 1); // Pop Synaptix

  if (SynaptixCore::IsDebugMode())
    SynaptixLog("API Registered: Synaptix.Memory (Read/Write Support)");
}
