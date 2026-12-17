#pragma once
#include "core/IClientMod.h"
#include "protocol/PartySizeExpansionProtocol.h"
#include <cstdint>

namespace Mods {

class ModPartySizeExpansion : public IClientMod {
public:
    static ModPartySizeExpansion& Get();

    const char* Name() const override { return PartySizeExpansionProtocol::ModName; }
    bool CanDisable() const override { return false; }

    void Init() override;
    void Update(int gameState) override;
    void OnPacket(unsigned short opcode, const char* data, int size) override;
    void Shutdown() override;

    // Convenience entry point for native sub_553FA0 packet dispatcher integration.
    // Returns true if [type0, type1] matched [85, 20] and was consumed.
    static bool HandleIncomingPacket(uint8_t type0, uint8_t type1, const char* data, int size);

    // Runtime configuration synchronized from server (TCP 1601 or game-socket [85, 20]).
    static void ApplyConfig(uint8_t maxMembers, bool enabled, bool allowGuild8Plus = true);
    static uint8_t GetMaxPartyMembers();
    static uint8_t GetMaxOtherMembers();

    // Ether chrome skin integration helpers for CGUIPartyWindow.
    // Returns the external CGUIPartyMemberInfo slot address when bound to partyWindow,
    // or falls back to native inline slot (partyWindow + 664 + 0x4888 * index) for index < 7.
    static uintptr_t GetMemberSlotPtr(uintptr_t partyWindow, int index);
    static int GetActiveMaxOtherSlots();

private:
    ModPartySizeExpansion() = default;
    void SendClientCapHello();

    bool     m_inGame         = false;
    bool     m_helloSent      = false;
    uint8_t  m_helloAttempts  = 0;
    uint32_t m_lastHelloTick  = 0;
};

} // namespace Mods
