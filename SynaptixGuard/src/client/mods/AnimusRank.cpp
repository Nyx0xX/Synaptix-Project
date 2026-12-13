#include "mods/AnimusRank.h"
#include "core/Logger.h"
#include "core/ModRegistry.h"
#include "MinHook.h"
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

// --- NATIVE SIGNATURES ---
typedef char(__thiscall* t_GetGrade)(void* pThis);
t_GetGrade oGetGrade = nullptr;

typedef unsigned char(__thiscall* t_GetLevel)(void* pThis);
t_GetLevel GetLevel = (t_GetLevel)0x0045A2F0;

// --- DETOURS ---

// Replaces 0x0045A330 (CAnimus::GetGrade)
char __fastcall Detour_GetGrade(void* pThis, void* edx) {
    auto* mod = ModRegistry::Get().FindByName("AnimusRank");
    if (mod && !mod->IsEnabled()) {
        return oGetGrade(pThis);
    }
    unsigned char level = GetLevel(pThis);
    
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
}

// Export for NetworkClient to find without header bloat
extern "C" void ApplyServerAnimusRanks(const char* data, int size) {
    ApplyServerRankings(data, size);
}

void Init() {
    // Hook CAnimus::GetGrade() - 0x0045A330
    if (MH_CreateHook((LPVOID)0x0045A330, &Detour_GetGrade, (LPVOID*)&oGetGrade) == MH_OK) {
        MH_EnableHook((LPVOID)0x0045A330);
    }
}

} // namespace AnimusRank
} // namespace Mods
