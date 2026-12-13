#pragma once
#include <vector>
struct lua_State;
namespace Synaptix {
class UIConfig {
public:
    static void Parse(lua_State* state, bool loadSucceeded);
    static std::vector<char> CopyPayload();
    static void Reset();
};
}
