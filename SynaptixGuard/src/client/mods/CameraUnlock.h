#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"

namespace Mods {

class ModCameraUnlock : public IClientMod {
public:
  const char *Name() const override { return ModNames::CameraUnlock; }

  void Init() override;
  void Update(int gameState) override;
  void OnPacket(unsigned short opcode, const char *data, int size) override;

  bool CanDisable() const override { return false; }

  static float GetMaxDistance();
  static void SetMaxDistance(float dist);
};

} // namespace Mods
