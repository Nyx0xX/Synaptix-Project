#include "ModRegistry.h"
#include "Logger.h"
#include <cstring>
#include <windows.h>

// =========================================================
// SYNAPTIX MOD REGISTRY — Implementation
// =========================================================

namespace {

// Stage G Rev4: Collapse per-mod SEH frames (25+ __try/__except per pass) into a single
// guarded dispatch loop while preserving full per-mod crash isolation and resume semantics.
void DispatchUpdateGuarded(IClientMod* const* mods, size_t count, int gameState) {
    size_t startIdx = 0;
    while (startIdx < count) {
        volatile size_t currentIdx = startIdx;
        __try {
            for (size_t i = startIdx; i < count; ++i) {
                currentIdx = i;
                IClientMod* mod = mods[i];
                if (mod->IsEnabled()) {
                    mod->Update(gameState);
                }
            }
            return;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            const size_t failed = currentIdx;
            if (failed < count && mods[failed]) {
                Core::Log("[ModRegistry] !!! CRASH in %s::Update() — Mod disabled.", mods[failed]->Name());
                if (mods[failed]->CanDisable()) mods[failed]->SetEnabled(false);
            }
            startIdx = failed + 1;
        }
    }
}

void DispatchRenderGuarded(IClientMod* const* mods, size_t count, int gameState) {
    size_t startIdx = 0;
    while (startIdx < count) {
        volatile size_t currentIdx = startIdx;
        __try {
            for (size_t i = startIdx; i < count; ++i) {
                currentIdx = i;
                IClientMod* mod = mods[i];
                if (mod->IsEnabled()) {
                    mod->Render(gameState);
                }
            }
            return;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            const size_t failed = currentIdx;
            if (failed < count && mods[failed]) {
                Core::Log("[ModRegistry] !!! CRASH in %s::Render() — Mod disabled.", mods[failed]->Name());
                if (mods[failed]->CanDisable()) mods[failed]->SetEnabled(false);
            }
            startIdx = failed + 1;
        }
    }
}

void DispatchPacketGuarded(IClientMod* const* mods, size_t count, unsigned short opcode, const char* data, int size) {
    size_t startIdx = 0;
    while (startIdx < count) {
        volatile size_t currentIdx = startIdx;
        __try {
            for (size_t i = startIdx; i < count; ++i) {
                currentIdx = i;
                IClientMod* mod = mods[i];
                if (mod->IsEnabled()) {
                    mod->OnPacket(opcode, data, size);
                }
            }
            return;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            const size_t failed = currentIdx;
            if (failed < count && mods[failed]) {
                Core::Log("[ModRegistry] !!! CRASH in %s::OnPacket(0x%04X)", mods[failed]->Name(), opcode);
            }
            startIdx = failed + 1;
        }
    }
}

} // namespace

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

    for (size_t i = 0; i < m_mods.size(); ++i) {
        IClientMod* mod = m_mods[i];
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
    if (m_mods.empty()) return;
    DispatchUpdateGuarded(m_mods.data(), m_mods.size(), gameState);
}

void ModRegistry::RenderAll(int gameState) {
    if (m_mods.empty()) return;
    DispatchRenderGuarded(m_mods.data(), m_mods.size(), gameState);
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
    if (m_mods.empty()) return;
    DispatchPacketGuarded(m_mods.data(), m_mods.size(), opcode, data, size);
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
