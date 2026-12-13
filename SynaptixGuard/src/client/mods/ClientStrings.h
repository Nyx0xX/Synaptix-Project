#pragma once
#include "core/Globals.h"

namespace Mods {
namespace ClientStrings {
void Init();
void ApplyServerStrings(const char* data, int size);
} // namespace ClientStrings
} // namespace Mods

// Compatibility alias for legacy Hooks::Game namespace
namespace Hooks {
namespace Game = Mods::ClientStrings;
}
