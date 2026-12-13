#include "ModRegistry.h"
#include "Logger.h"
#include <cstring>
#include <windows.h>

// =========================================================
// SYNAPTIX MOD REGISTRY — Implementation
// =========================================================

ModRegistry& ModRegistry::Get() {
    static ModRegistry instance;
    return instance;
}

void ModRegistry::Register(IClientMod* mod) {
    if (!mod) return;

    // Guard: Don't register after InitAll
    if (m_bInitialized) {
        Core::Log("[ModRegistry] WARNING: Attempted to register '%s' after InitAll!", mod->Name());
        return;
    }

    // Guard: Don't register duplicates
    for (const auto* existing : m_mods) {
        if (existing == mod) {
            Core::Log("[ModRegistry] WARNING: '%s' already registered!", mod->Name());
            return;
        }
    }

    m_mods.push_back(mod);
    Core::Log("[ModRegistry] Registered: %s", mod->Name());
}

void ModRegistry::InitAll() {
    if (m_bInitialized) {
        Core::Log("[ModRegistry] WARNING: InitAll called twice! Ignoring.");
        return;
    }

    Core::Log("[ModRegistry] ==========================================");
    Core::Log("[ModRegistry] Initializing %d mods...", (int)m_mods.size());
    Core::Log("[ModRegistry] ==========================================");

    for (auto* mod : m_mods) {
        __try {
            Core::Log("[ModRegistry] Init: %s", mod->Name());
            mod->Init();
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            Core::Log("[ModRegistry] !!! CRASH in %s::Init() — Mod disabled.", mod->Name());
            mod->SetEnabled(false);
        }
    }

    m_bInitialized = true;
    Core::Log("[ModRegistry] All mods initialized. Total: %d", (int)m_mods.size());
}

void ModRegistry::UpdateAll(int gameState) {
    for (auto* mod : m_mods) {
        if (!mod->IsEnabled()) continue;

        __try {
            mod->Update(gameState);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            Core::Log("[ModRegistry] !!! CRASH in %s::Update() — Mod disabled.", mod->Name());
            if (mod->CanDisable()) mod->SetEnabled(false);
        }
    }
}

void ModRegistry::RenderAll(int gameState) {
    for (auto* mod : m_mods) {
        if (!mod->IsEnabled()) continue;

        __try {
            mod->Render(gameState);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            Core::Log("[ModRegistry] !!! CRASH in %s::Render() — Mod disabled.", mod->Name());
            if (mod->CanDisable()) mod->SetEnabled(false);
        }
    }
}

void ModRegistry::ShutdownAll() {
    if (!m_bInitialized) return;
    m_bInitialized = false;

    Core::Log("[ModRegistry] Shutting down %d mods...", (int)m_mods.size());

    // Shutdown in reverse order (LIFO)
    for (int i = (int)m_mods.size() - 1; i >= 0; i--) {
        __try {
            Core::Log("[ModRegistry] Shutdown: %s", m_mods[i]->Name());
            m_mods[i]->Shutdown();
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            Core::Log("[ModRegistry] !!! CRASH in %s::Shutdown() — Ignored.", m_mods[i]->Name());
        }
    }
}

void ModRegistry::OnPacketAll(unsigned short opcode, const char* data, int size) {
    for (auto* mod : m_mods) {
        if (!mod->IsEnabled()) continue;

        __try {
            mod->OnPacket(opcode, data, size);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            Core::Log("[ModRegistry] !!! CRASH in %s::OnPacket(0x%04X)", mod->Name(), opcode);
        }
    }
}

IClientMod* ModRegistry::FindByName(const char* name) const {
    if (!name) return nullptr;

    for (auto* mod : m_mods) {
        if (strcmp(mod->Name(), name) == 0) {
            return mod;
        }
    }
    return nullptr;
}
