#ifndef SYNAPTIX_PATCHES_H
#define SYNAPTIX_PATCHES_H

#include "core/Globals.h"
#include <iostream>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// Simple Patch Helper
class SynaptixPatcher {
public:
  static void WriteByte(uintptr_t address, unsigned char value);
  static void WriteInt32(uintptr_t address, int32_t value);
  static void WriteUInt32(uintptr_t address, uint32_t value);
  static void WriteBytes(uintptr_t address,
                         const std::vector<unsigned char> &bytes);
  static void Nop(uintptr_t address, size_t length);
};

// Main Patch Loader
void InitSynaptixPatches(lua_State *L);

#endif // SYNAPTIX_PATCHES_H
