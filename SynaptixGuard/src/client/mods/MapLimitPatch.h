#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"
#include <cstdint>

namespace Mods {

// ============================================================================
// ModMapLimitPatch — Client 255-Map Support (Indices 0..254, 0xFF Sentinel)
// ============================================================================
// Replaces the legacy 1-byte immediate poke at 0x0075C5F8 (`cmp dword ptr [eax+8], imm8`)
// which broke at >= 128 maps due to x86 sign-extension of opcode 83 /7 imm8
// (128..255 sign-extended to -128..-1), and fixes the hardcoded `push 25h` (37)
// diagnostic at 0x0075C5FB in CLand::LoadMapInfo (sub_75C490).
// ============================================================================
class ModMapLimitPatch : public IClientMod {
public:
  static constexpr uint32_t MAX_SUPPORTED_MAPS = 255;

  const char *Name() const override { return ModNames::MapLimitPatch; }

  void Init() override;
  void OnPacket(unsigned short opcode, const char *data, int size) override;
  void SetEnabled(bool enabled) override;

  bool CanDisable() const override { return false; }

  static uint32_t GetExpectedMapCount();
  static void ApplyMapCount(uint32_t serverMapCount);
};

} // namespace Mods
