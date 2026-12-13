#pragma once
#include <stdint.h>

struct lua_State;

namespace Mods {
namespace RightClickBuff {

void Install();
int Lua_ApplyRightClickBuffPolicy(lua_State* L);

} // namespace RightClickBuff
} // namespace Mods
