#pragma once

#include "IClientMod.h"
#include <vector>

// =========================================================
// SYNAPTIX MOD REGISTRY — Unified Lifecycle Manager
// =========================================================
// Singleton that manages all registered IClientMod instances.
// Registration order IS execution order (important for
// dependencies like FPS depending on Ping's layout output).
//
// Thread Safety: Register() must only be called from init
// thread. Dispatch methods are called from render thread.
// =========================================================

class ModRegistry {
public:
    static ModRegistry& Get();

    // --- REGISTRATION (init thread only, before InitAll) ---
    void Register(IClientMod* mod);

    // --- LIFECYCLE DISPATCH ---
    void InitAll();
    void UpdateAll(int gameState);
    void RenderAll(int gameState);
    void ShutdownAll();
    void OnPacketAll(unsigned short opcode, const char* data, int size);

    // --- QUERY ---
    const std::vector<IClientMod*>& GetMods() const { return m_mods; }
    IClientMod* FindByName(const char* name) const;

private:
    ModRegistry() = default;
    ModRegistry(const ModRegistry&) = delete;
    ModRegistry& operator=(const ModRegistry&) = delete;

    std::vector<IClientMod*> m_mods;
    bool m_bInitialized = false;
};
