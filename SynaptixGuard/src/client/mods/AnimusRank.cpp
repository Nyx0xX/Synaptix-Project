#include "mods/AnimusRank.h"
#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "core/SafeRead.h"
#include "MinHook.h"
#include <atomic>
#include <vector>
#include <mutex>

namespace Mods {
namespace AnimusRank {

// --- DATA STRUCTURES ---
struct AnimusRankThreshold {
    unsigned char rankID;
    unsigned char level;
};

std::vector<AnimusRankThreshold> g_RankThresholds;
std::mutex g_RankMutex;
static std::atomic<size_t> g_rankCount{0};
static std::atomic<bool> g_enabled{true};
static std::atomic<IClientMod*> g_selfMod{nullptr};
static std::atomic<uint32_t> g_enabledFrameGen{0u};

static bool IsModEnabledFast() {
    const uint32_t gen = SafeRead::CurrentFrameGen();
    if (g_enabledFrameGen.load(std::memory_order_relaxed) != gen) {
        g_enabledFrameGen.store(gen, std::memory_order_relaxed);
        IClientMod* mod = g_selfMod.load(std::memory_order_acquire);
        if (!mod) {
            mod = ModRegistry::Get().FindByName("AnimusRank");
            if (mod) g_selfMod.store(mod, std::memory_order_release);
        }
        if (mod) g_enabled.store(mod->IsEnabled(), std::memory_order_relaxed);
    }
    return g_enabled.load(std::memory_order_relaxed);
}

// --- NATIVE SIGNATURES ---
typedef char(__thiscall* t_GetGrade)(void* pThis);
t_GetGrade oGetGrade = nullptr;

typedef unsigned char(__thiscall* t_GetLevel)(void* pThis);
t_GetLevel GetLevel = (t_GetLevel)0x0045A2F0;

// --- DETOURS ---

// Replaces 0x0045A330 (CAnimus::GetGrade)
char __fastcall Detour_GetGrade(void* pThis, void* edx) {
    if (!IsModEnabledFast()) {
        return oGetGrade(pThis);
    }
    unsigned char level = GetLevel(pThis);

    // Stage G fast-path: avoid mutex lock when server has not synced custom thresholds
    if (g_rankCount.load(std::memory_order_acquire) == 0) {
        if (level <= 20) return 0;
        if (level <= 40) return 1;
        if (level < 50)  return 2;
        return 3;
    }

    std::lock_guard<std::mutex> lock(g_RankMutex);

    // Fallback logic if server sync failed or empty
    if (g_RankThresholds.empty()) {
        if (level <= 20) return 0;
        if (level <= 40) return 1;
        if (level < 50)  return 2;
        return 3;
    }

    // Dynamic Server-Driven Logic
    char lastRank = 0;
    for (const auto& entry : g_RankThresholds) {
        if (level <= entry.level) {
            return entry.rankID;
        }
        lastRank = entry.rankID;
    }

    return lastRank;
}

// --- SYNC API ---
void ApplyServerRankings(const char* data, int size) {
    if (size < 4) return;

    std::lock_guard<std::mutex> lock(g_RankMutex);
    g_RankThresholds.clear();

    int count = *(int*)data;
    const char* ptr = data + 4;

    for (int i = 0; i < count; i++) {
        if (ptr + 2 > data + size) break;
        unsigned char rID = (unsigned char)*ptr++;
        unsigned char lvl = (unsigned char)*ptr++;
        g_RankThresholds.push_back({ rID, lvl });
    }
    g_rankCount.store(g_RankThresholds.size(), std::memory_order_release);
}

// Export for NetworkClient to find without header bloat
extern "C" void ApplyServerAnimusRanks(const char* data, int size) {
    ApplyServerRankings(data, size);
}

void Init() {
    if (auto* mod = ModRegistry::Get().FindByName("AnimusRank")) {
        g_selfMod.store(mod, std::memory_order_release);
        g_enabled.store(mod->IsEnabled(), std::memory_order_relaxed);
    }
    // Hook CAnimus::GetGrade() - 0x0045A330
    if (MH_CreateHook((LPVOID)0x0045A330, &Detour_GetGrade, (LPVOID*)&oGetGrade) == MH_OK) {
        MH_EnableHook((LPVOID)0x0045A330);
    }
}

} // namespace AnimusRank
} // namespace Mods
