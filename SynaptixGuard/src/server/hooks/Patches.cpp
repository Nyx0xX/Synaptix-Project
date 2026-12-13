#include "hooks/Patches.h"
#include "core/Globals.h"
#include "addresses/RVA.h"
#include <stdio.h>


// Helper Implementation
void SynaptixPatcher::WriteByte(uintptr_t address, unsigned char value) {
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)address, 1, PAGE_EXECUTE_READWRITE, &oldProtect)) {
    *(unsigned char *)address = value;
    VirtualProtect((LPVOID)address, 1, oldProtect, &oldProtect);
  } else {
    printf("[Patch] FAILED to protect %p\n", (void *)address);
  }
}

void SynaptixPatcher::WriteInt32(uintptr_t address, int32_t value) {
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)address, sizeof(int32_t), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    *(int32_t *)address = value;
    VirtualProtect((LPVOID)address, sizeof(int32_t), oldProtect, &oldProtect);
  } else {
    printf("[Patch] FAILED to protect %p\n", (void *)address);
  }
}

void SynaptixPatcher::WriteUInt32(uintptr_t address, uint32_t value) {
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)address, sizeof(uint32_t), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    *(uint32_t *)address = value;
    VirtualProtect((LPVOID)address, sizeof(uint32_t), oldProtect, &oldProtect);
  } else {
    printf("[Patch] FAILED to protect %p\n", (void *)address);
  }
}

void SynaptixPatcher::WriteBytes(uintptr_t address,
                                 const std::vector<unsigned char> &bytes) {
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)address, bytes.size(), PAGE_EXECUTE_READWRITE,
                     &oldProtect)) {
    memcpy((void *)address, bytes.data(), bytes.size());
    VirtualProtect((LPVOID)address, bytes.size(), oldProtect, &oldProtect);
  }
}

void SynaptixPatcher::Nop(uintptr_t address, size_t length) {
  DWORD oldProtect;
  if (VirtualProtect((LPVOID)address, length, PAGE_EXECUTE_READWRITE,
                     &oldProtect)) {
    memset((void *)address, 0x90, length);
    VirtualProtect((LPVOID)address, length, oldProtect, &oldProtect);
  }
}

// =========================================================
// PATCH LOGIC
// =========================================================

void InitSynaptixPatches(lua_State *L) {
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);

  // [MasterSkills] Surgical Hex Patches
  // Bypassing the 'Error 3' (Not enough Mastery) check in pc_ForceRequest and skill_process
  SynaptixPatcher::WriteByte(base + RVA::pc_ForceRequest_MasteryJump, 0xEB); // JNZ (75) -> JMP (EB)
  SynaptixPatcher::WriteByte(base + RVA::skill_process_MasteryJump, 0xEB);   // JNZ (75) -> JMP (EB)

  printf("[MasterSkills] Surgical Hex Patches Applied (Bypass Mastery Jumps).\n");
  printf("[System] Memory Patches Module Ready.\n");
}
