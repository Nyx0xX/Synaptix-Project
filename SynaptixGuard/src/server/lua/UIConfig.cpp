#include "lua/UIConfig.h"
#include "protocol/UIConfigProtocol.h"
#include <cstdio>
#include <mutex>
extern "C" {
#include <lua.h>
}
namespace Synaptix {
namespace {
std::mutex cacheMutex;
UIConfigProtocol::LobbyText snapshot;
std::vector<char> payload = UIConfigProtocol::Encode(snapshot);
bool published = false;
}
void UIConfig::Parse(lua_State* state, bool loadSucceeded) {
    UIConfigProtocol::LobbyText next;
    bool valid = state && loadSucceeded;
    const int top = state ? lua_gettop(state) : 0;
    if (valid) {
        lua_getglobal(state, "UIConfig"); valid = lua_istable(state, -1) != 0;
        if (valid) { lua_getfield(state, -1, "RecreateLobby"); valid = lua_istable(state, -1) != 0; }
        if (valid) {
            const int section = lua_gettop(state);
            const char* names[] = {"Title", "Subtitle", "Tagline", "Start", "Credits", "Exit"};
            for (size_t i = 0; i < 6 && valid; ++i) {
                lua_settop(state, section);
                if (i >= 3) { lua_getfield(state, section, "Buttons"); valid = lua_istable(state, -1) != 0; }
                if (!valid) break;
                lua_getfield(state, -1, names[i]);
                valid = lua_type(state, -1) == LUA_TSTRING;
                if (!valid) break;
                size_t length = 0; const char* text = lua_tolstring(state, -1, &length);
                if (length > UIConfigProtocol::Limits[i]) { valid = false; break; }
                next.text[i].assign(text, length);
                const auto begin = next.text[i].find_first_not_of(' ');
                if (begin == std::string::npos) next.text[i].clear();
                else next.text[i] = next.text[i].substr(begin, next.text[i].find_last_not_of(' ') - begin + 1);
                valid = UIConfigProtocol::ValidField(i, next.text[i]);
            }
        }
    }
    if (state) lua_settop(state, top);
    std::lock_guard<std::mutex> lock(cacheMutex);
    if (!valid) {
        std::printf("%-20s Lua rejected (action=%s).\n", "[Synaptix::UIConfig]", published ? "retain-last-good" : "defaults");
        return;
    }
    next.flags = 0;
    if (published && next.text == snapshot.text) return;
    next.generation = published ? snapshot.generation + 1 : 1;
    if (!next.generation) next.generation = 1;
    auto bytes = UIConfigProtocol::Encode(next);
    if (bytes.empty()) return;
    snapshot = std::move(next); payload = std::move(bytes); published = true;
    std::printf("%-20s Snapshot ready (generation=%u, flags=0).\n", "[Synaptix::UIConfig]", snapshot.generation);
}
std::vector<char> UIConfig::CopyPayload() { std::lock_guard<std::mutex> lock(cacheMutex); return payload; }
void UIConfig::Reset() {
    std::lock_guard<std::mutex> lock(cacheMutex);
    snapshot = UIConfigProtocol::LobbyText(); payload = UIConfigProtocol::Encode(snapshot); published = false;
}
}
