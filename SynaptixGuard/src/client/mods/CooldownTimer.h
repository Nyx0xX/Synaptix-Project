#pragma once
#include "core/Globals.h"

namespace Mods {
namespace CooldownTimer {

void Init();
void OnEndScene();
void OnDeviceLost();
void OnDeviceReset();

} // namespace CooldownTimer
} // namespace Mods

// Compatibility alias for legacy Features::CooldownTimer namespace
namespace Features {
namespace CooldownTimer = Mods::CooldownTimer;
}
