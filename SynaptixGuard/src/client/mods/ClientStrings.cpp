#include "mods/ClientStrings.h"
#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "MinHook.h"
#include <unordered_map>
#include <string>
#include <cstdio>
#include <vector>
#include <mutex>

namespace Mods {
namespace ClientStrings {

// =============================================================
// RF_Online.bin String Table Hook
// =============================================================
//
// Target: sub_5DE430 — GetString(this, stringID)
// Convention: __thiscall (32-bit) — 'this' in ECX
// Workaround: Use __fastcall with dummy EDX param
//
// This allows us to override ANY string in the game by ID.
// =============================================================

// Absolute address in RF_Online.bin (32-bit, preferred base 0x400000)
static const uintptr_t ADDR_GetString = 0x5DE430;

// Original function pointer
typedef const char* (__fastcall *tGetString)(void* pThis, void* edx_unused, int stringID);
static tGetString Original_GetString = nullptr;

#include <intrin.h>

// String override map: stringID → custom string
static std::unordered_map<int, std::string> g_StringOverrides;
static std::mutex g_StringOverridesMutex;

// =============================================================
// DETOUR
// =============================================================
const char* __fastcall hkGetString(void* pThis, void* edx_unused, int stringID) {
    auto* mod = ModRegistry::Get().FindByName("ClientStrings");
    if (mod && !mod->IsEnabled()) {
        return Original_GetString(pThis, edx_unused, stringID);
    }

    // Call original first to get the native text
    const char* originalText = Original_GetString(pThis, edx_unused, stringID);

    // Check override map (Server-driven)
    {
        std::lock_guard<std::mutex> lock(g_StringOverridesMutex);
        auto it = g_StringOverrides.find(stringID);
        if (it != g_StringOverrides.end()) {
            return it->second.c_str();
        }
    }

    // Call original
    return Original_GetString(pThis, edx_unused, stringID);
}

// =============================================================
// SERVER-DRIVEN STRING OVERRIDES
// =============================================================
void ApplyServerStrings(const char* data, int size) {
    if (!data || size < 4) return;

    // First 4 bytes = count
    int count = *(int*)data;
    int offset = 4;

    std::lock_guard<std::mutex> lock(g_StringOverridesMutex);
    for (int i = 0; i < count; ++i) {
        if (offset + 6 > size) break; // Need at least 4 (id) + 2 (len)

        int stringID = *(int*)(data + offset);
        offset += 4;

        unsigned short textLen = *(unsigned short*)(data + offset);
        offset += 2;

        if (offset + textLen > size) break; // Bounds check

        std::string text(data + offset, textLen);
        offset += textLen;

        g_StringOverrides[stringID] = text;
    }
}

// =============================================================
// PUBLIC API
// =============================================================

void Init() {
    // Hook GetString (sub_5DE430)
    MH_STATUS status = MH_CreateHook(
        reinterpret_cast<LPVOID>(ADDR_GetString),
        reinterpret_cast<LPVOID>(&hkGetString),
        reinterpret_cast<LPVOID*>(&Original_GetString)
    );

    if (status != MH_OK) return;

    status = MH_EnableHook(reinterpret_cast<LPVOID>(ADDR_GetString));
    if (status != MH_OK) return;
}

} // namespace ClientStrings
} // namespace Mods
