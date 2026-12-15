#include "mods/ClientStrings.h"
#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "core/SafeRead.h"
#include "MinHook.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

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

// Stage G Rev4: Lock-free immutable snapshot for hot-path hkGetString reads.
// Old snapshots are retained in g_retiredSnapshots so concurrent readers and callers holding
// returned c_str() pointers never observe use-after-free (server updates occur rarely).
struct StringEntry {
    int id;
    std::string text;
};

struct StringSnapshot {
    std::vector<StringEntry> entries; // sorted ascending by id
};

static std::unordered_map<int, std::string> g_StringOverrides;
static std::vector<std::unique_ptr<StringSnapshot>> g_retiredSnapshots;
static std::mutex g_StringOverridesMutex;
static std::atomic<const StringSnapshot*> g_snapshot{nullptr};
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
    // Stage G Rev4: Lock-free immutable snapshot lookup (zero mutex on hot path).
    const StringSnapshot* snap = g_snapshot.load(std::memory_order_acquire);
    if (!snap || snap->entries.empty()) {
        return Original_GetString(pThis, edx_unused, stringID);
    }
    if (!IsModEnabledFast()) {
        return Original_GetString(pThis, edx_unused, stringID);
    }

    const auto& entries = snap->entries;
    const auto it = std::lower_bound(
        entries.begin(), entries.end(), stringID,
        [](const StringEntry& entry, int id) { return entry.id < id; });
    if (it != entries.end() && it->id == stringID) {
        return it->text.c_str();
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

        g_StringOverrides[stringID] = std::move(text);
    }

    auto next = std::make_unique<StringSnapshot>();
    next->entries.reserve(g_StringOverrides.size());
    for (const auto& kv : g_StringOverrides) {
        next->entries.push_back(StringEntry{kv.first, kv.second});
    }
    std::sort(next->entries.begin(), next->entries.end(),
              [](const StringEntry& a, const StringEntry& b) { return a.id < b.id; });
    const StringSnapshot* published = next.get();
    g_retiredSnapshots.push_back(std::move(next));
    g_snapshot.store(published, std::memory_order_release);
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
