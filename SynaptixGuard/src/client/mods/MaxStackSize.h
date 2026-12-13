#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"
#include <stdint.h>

namespace Mods {

class ModMaxStackSize : public IClientMod {
public:
  const char *Name() const override { return ModNames::MaxStackSize; }

  void Init() override;
  void OnPacket(unsigned short opcode, const char *data, int size) override;

  bool CanDisable() const override { return false; }

  static uint8_t GetMaxStack();
  static void ApplyMaxStack(uint8_t cap);
};

} // namespace Mods
