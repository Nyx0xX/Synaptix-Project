#include "core/Globals.h"
#include "mods/MapLimitPatch.h"
#include "core/Logger.h"
#include "protocol/Opcodes.h"
#include <cstring>

namespace Mods {

// Verified against RF_Online_415.bin (ImageBase = 0x00400000) & RF_Online_415.bin.c (sub_75C490):
//   0x0075C5F2: 8B 45 EC          mov eax, dword ptr [ebp - 14h]   ; this (CLand*)
//   0x0075C5F5: 83 78 08 25       cmp dword ptr [eax + 8], 25h     ; 37 (stock 4.15) / 3Ch (60 in Synaptix.bin)
//   0x0075C5F9: 74 4C             je short 0x0075C647              ; match -> compare Map.edf vs NDMap.edf count
//   0x0075C5FB: 6A 25             push 25h                         ; hardcoded 37 for error log
//   0x0075C5FD: 8B 45 EC          mov eax, dword ptr [ebp - 14h]   ; mismatch branch continuation
//   ...
//   0x0075C647: 8B 45 EC          mov eax, dword ptr [ebp - 14h]   ; match branch continuation
//   0x0075C64A: 8B 48 08          mov ecx, dword ptr [eax + 8]
//   0x0075C64D: 3B 8D 7C FC FF FF cmp ecx, dword ptr [ebp - 384h]  ; Map.edf count == NDMap.edf count
//
// CLand::LoadMapInfo dynamically allocates 460 * count + 4 bytes via operator new (no fixed static array),
// and CMapAreaMgr::Load (sub_74A8C0) uses dynamic std::list nodes. Map indices are uint8_t in
// CGUIMiniMapWindow ([this+2788], [this+2789]) and sub_6BC9F0 with 0xFF reserved as the invalid sentinel,
// giving a clean, safe upper bound of 255 maps (indices 0..254).
constexpr uintptr_t RVA_MAP_COUNT_CHECK    = 0x0075C5F5 - 0x00400000; // 8 bytes: 83 78 08 ?? 74 4C 6A 25
constexpr uintptr_t RVA_MAP_COUNT_MISMATCH = 0x0075C5FD - 0x00400000;
constexpr uintptr_t RVA_MAP_COUNT_MATCH    = 0x0075C647 - 0x00400000;
constexpr size_t    PATCH_SITE_LEN         = 8;

static uint32_t s_ExpectedMapCount = 0; // 0 = accept any count in [1..255]
static uintptr_t s_RetMapCountMatch = 0;
static uintptr_t s_RetMapCountMismatch = 0;
static bool s_DetourInstalled = false;

__declspec(naked) static void TrampolineMapCountCheck() {
  __asm {
    // Entry: eax = CLand* this, [eax + 8] = uint32_t fileMapCount from Map.edf
    // Volatile regs ecx, edx are overwritten immediately at both return targets.
    mov ecx, dword ptr [eax + 8]
    cmp ecx, 1
    jb map_count_mismatch
    cmp ecx, 255
    ja map_count_mismatch

    mov edx, s_ExpectedMapCount
    test edx, edx
    jz map_count_match
    cmp ecx, edx
    je map_count_match

map_count_mismatch:
    mov edx, s_ExpectedMapCount
    test edx, edx
    jnz push_expected
    mov edx, 255
push_expected:
    // Replaces `6A 25` (`push 25h`) so the error log prints the actual expected count
    push edx
    jmp [s_RetMapCountMismatch]

map_count_match:
    jmp [s_RetMapCountMatch]
  }
}

static bool InstallDetour() {
  if (s_DetourInstalled) {
    return true;
  }

  uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
  if (!base) {
    return false;
  }

  uintptr_t patchAddr = base + RVA_MAP_COUNT_CHECK;
  const uint8_t *cur = reinterpret_cast<const uint8_t *>(patchAddr);

  // Verify exact instruction bytes at 0x0075C5F5..0x0075C5FC:
  //   83 78 08 ??   cmp dword ptr [eax+8], imm8  (0x25 in stock 4.15, 0x3C in Synaptix.bin)
  //   74 4C         je short 0x0075C647
  //   6A 25         push 25h
  const bool validSignature =
      cur[0] == 0x83 && cur[1] == 0x78 && cur[2] == 0x08 &&
      cur[4] == 0x74 && cur[5] == 0x4C &&
      cur[6] == 0x6A && cur[7] == 0x25;

  if (!validSignature) {
    Core::Log("[MapLimitPatch] Signature mismatch at 0x%08X (%02X %02X %02X %02X %02X %02X %02X %02X) — skipping patch.",
              static_cast<unsigned int>(patchAddr),
              cur[0], cur[1], cur[2], cur[3], cur[4], cur[5], cur[6], cur[7]);
    return false;
  }

  s_RetMapCountMatch = base + RVA_MAP_COUNT_MATCH;
  s_RetMapCountMismatch = base + RVA_MAP_COUNT_MISMATCH;

  uint8_t jmpPatch[PATCH_SITE_LEN];
  memset(jmpPatch, 0x90, sizeof(jmpPatch));
  jmpPatch[0] = 0xE9;
  uint32_t rel = static_cast<uint32_t>(
      reinterpret_cast<uintptr_t>(&TrampolineMapCountCheck) - (patchAddr + 5));
  memcpy(&jmpPatch[1], &rel, sizeof(rel));

  DWORD oldProtect = 0;
  if (!VirtualProtect(reinterpret_cast<LPVOID>(patchAddr), PATCH_SITE_LEN,
                      PAGE_EXECUTE_READWRITE, &oldProtect)) {
    Core::Log("[MapLimitPatch] VirtualProtect failed at 0x%08X (err=%lu).",
              static_cast<unsigned int>(patchAddr), GetLastError());
    return false;
  }

  memcpy(reinterpret_cast<void *>(patchAddr), jmpPatch, PATCH_SITE_LEN);
  VirtualProtect(reinterpret_cast<LPVOID>(patchAddr), PATCH_SITE_LEN,
                 oldProtect, &oldProtect);
  FlushInstructionCache(GetCurrentProcess(),
                        reinterpret_cast<LPCVOID>(patchAddr), PATCH_SITE_LEN);

  s_DetourInstalled = true;
  return true;
}

uint32_t ModMapLimitPatch::GetExpectedMapCount() {
  return s_ExpectedMapCount;
}

void ModMapLimitPatch::ApplyMapCount(uint32_t serverMapCount) {
  if (serverMapCount > MAX_SUPPORTED_MAPS) {
    Core::Log("[MapLimitPatch] WARNING: Server map count %u exceeds client max %u (0xFF sentinel); clamping.",
              serverMapCount, MAX_SUPPORTED_MAPS);
    serverMapCount = MAX_SUPPORTED_MAPS;
  }

  s_ExpectedMapCount = serverMapCount;
  InstallDetour();
}

void ModMapLimitPatch::SetEnabled(bool enabled) {
  IClientMod::SetEnabled(enabled);
  ::g_bEnableMapLimitPatch = enabled;
}

void ModMapLimitPatch::Init() {
  if (!IsEnabled() || !::g_bEnableMapLimitPatch) {
    Core::Log("[MapLimitPatch] Disabled by server configuration — leaving stock Map.edf check intact.");
    return;
  }

  InstallDetour();
}

void ModMapLimitPatch::OnPacket(unsigned short opcode, const char *data, int size) {
  if (opcode != static_cast<uint16_t>(Opcode::MapCountReply) ||
      !data || size < static_cast<int>(sizeof(int32_t))) {
    return;
  }

  int32_t serverMapCount = 0;
  memcpy(&serverMapCount, data, sizeof(serverMapCount));
  if (serverMapCount <= 0) {
    Core::Log("[MapLimitPatch] Ignoring invalid server map count: %d", serverMapCount);
    return;
  }

  ApplyMapCount(static_cast<uint32_t>(serverMapCount));
}

} // namespace Mods
