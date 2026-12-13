#pragma once

// =========================================================
// SYNAPTIX MOD LIFECYCLE INTERFACE
// =========================================================
// All client mods implement this interface to participate in
// the unified ModRegistry lifecycle. Adapters wrap existing
// namespace-based mods without modifying their source.
//
// Default implementations are no-ops — override only what
// your mod needs.
// =========================================================

class IClientMod {
public:
    virtual ~IClientMod() = default;

    // --- IDENTITY ---
    virtual const char* Name() const = 0;

    // --- LIFECYCLE ---
    // Called once during InitSynaptixClient (startup)
    virtual void Init() {}

    // Called every frame from hkEndScene (logic tick)
    // gameState: RF native state (9=Lobby, 10=Credits, 20=InGame, etc.)
    virtual void Update(int gameState) {}

    // Called every frame from hkEndScene (ImGui/D3D rendering)
    // gameState: same as Update
    virtual void Render(int gameState) {}

    // Called when a Synaptix network packet is received
    virtual void OnPacket(unsigned short opcode, const char* data, int size) {}

    // Called on shutdown (best-effort cleanup)
    virtual void Shutdown() {}

    // --- RUNTIME CONTROL ---
    // Hook-based mods return false — MinHook detours CANNOT be safely
    // disabled at runtime. Only rendering/updating can be toggled.
    virtual bool CanDisable() const { return true; }

    bool IsEnabled() const { return m_bEnabled; }

    virtual void SetEnabled(bool enabled) {
        m_bEnabled = enabled;
    }

protected:
    bool m_bEnabled = true;
};
