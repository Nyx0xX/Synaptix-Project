#include "mods/ClientStrings.h"
#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "core/SafeRead.h"
#include "MinHook.h"
#include <atomic>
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

// String override map: stringID -> custom string
static std::unordered_map<int, std::string> g_StringOverrides;
static std::mutex g_StringOverridesMutex;
static std::atomic<size_t> g_overrideCount{0};
static std::atomic<bool> g_enabled{true};
static std::atomic<IClientMod*> g_selfMod{nullptr};
static std::atomic<uint32_t> g_enabledFrameGen{0u};

static bool IsModEnabledFast() {
    const uint32_t gen = SafeRead::CurrentFrameGen();
    if (g_enabledFrameGen.load(std::memory_order_relaxed) != gen) {
        g_enabledFrameGen.store(gen, std::memory_order_relaxed);
        IClientMod* mod = g_selfMod.load(std::memory_order_acquire);
        if (!mod) {
            mod = ModRegistry::Get().FindByName("ClientStrings");
            if (mod) g_selfMod.store(mod, std::memory_order_release);
        }
        if (mod) g_enabled.store(mod->IsEnabled(), std::memory_order_relaxed);
    }
    return g_enabled.load(std::memory_order_relaxed);
}

// =============================================================
// DETOUR
// =============================================================
const char* __fastcall hkGetString(void* pThis, void* edx_unused, int stringID) {
    // Stage G fast-path: skip mutex and registry lookup when no server overrides are loaded
    if (g_overrideCount.load(std::memory_order_relaxed) == 0) {
        return Original_GetString(pThis, edx_unused, stringID);
    }
    if (!IsModEnabledFast()) {
        return Original_GetString(pThis, edx_unused, stringID);
    }

    // Check override map (Server-driven) before invoking native GetString
    {
        std::lock_guard<std::mutex> lock(g_StringOverridesMutex);
        auto it = g_StringOverrides.find(stringID);
        if (it != g_StringOverrides.end()) {
            return it->second.c_str();
        }
    }

    // Miss: call original once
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
    g_overrideCount.store(g_StringOverrides.size(), std::memory_order_release);
}

// =============================================================
// PUBLIC API
// =============================================================

void Init() {
    if (auto* mod = ModRegistry::Get().FindByName("ClientStrings")) {
        g_selfMod.store(mod, std::memory_order_release);
        g_enabled.store(mod->IsEnabled(), std::memory_order_relaxed);
    }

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
