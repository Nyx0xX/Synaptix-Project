#pragma once
#include "core/IClientMod.h"
#include "protocol/BuffExtensionProtocol.h"
#include <cstdint>

namespace Mods {

namespace BuffExtensionClientDetail {

enum class PatchGuardResult : uint8_t {
    Ok = 0,
    AlreadyApplied,
    InvalidCapacity,
    PlayerAlreadyConstructed,
    SignatureMismatch,
    MemoryUnreadable
};

// Expected 4-byte instruction at RF_Online_415.bin VA 0x004472D3 (raw 0x466D3):
//   C6 40 1E 08   mov byte ptr [eax+1Eh], 8
constexpr uint8_t kExpectedCapInsn[4] = { 0xC6, 0x40, 0x1E, 0x08 };

inline PatchGuardResult ValidatePatchSite(
    const uint8_t* insn4,
    uintptr_t localPlayerPtr,
    uint8_t desiredCapacity,
    bool alreadyApplied) {
    if (alreadyApplied) {
        return PatchGuardResult::AlreadyApplied;
    }
    if (desiredCapacity <= BuffExtensionProtocol::NativeSlotCount ||
        desiredCapacity > BuffExtensionProtocol::MaxTotalSlots) {
        return PatchGuardResult::InvalidCapacity;
    }
    if (localPlayerPtr != 0) {
        return PatchGuardResult::PlayerAlreadyConstructed;
    }
    if (!insn4) {
        return PatchGuardResult::MemoryUnreadable;
    }
    for (int i = 0; i < 4; ++i) {
        if (insn4[i] != kExpectedCapInsn[i]) {
            return PatchGuardResult::SignatureMismatch;
        }
    }
    return PatchGuardResult::Ok;
}

} // namespace BuffExtensionClientDetail

class ModBuffExtension final : public IClientMod {
public:
    static ModBuffExtension& Get();

    ModBuffExtension();
    ~ModBuffExtension() override = default;

    const char* Name() const override { return BuffExtensionProtocol::ModName; }
    void Init() override;
    void OnPacket(unsigned short opcode, const char* data, int size) override;
    void Shutdown() override;

    // Single-shot capacity patch cannot be safely reverted once CCharacter / CGUISkillForceQueue exist.
    bool CanDisable() const override { return false; }

    bool IsPatchApplied() const { return m_patchApplied; }
    uint8_t GetAppliedCapacity() const { return m_appliedCapacity; }
    uint8_t GetConfiguredHelpMax() const { return m_serverHelpMax; }
    uint8_t GetConfiguredDmgMax() const { return m_serverDmgMax; }

private:
    bool TryApplyCapacityPatch(uint8_t capacity);

    bool    m_configReceived  = false;
    bool    m_patchApplied    = false;
    uint8_t m_serverHelpMax   = BuffExtensionProtocol::NativeSlotCount;
    uint8_t m_serverDmgMax    = BuffExtensionProtocol::NativeSlotCount;
    uint8_t m_targetCapacity  = BuffExtensionProtocol::NativeSlotCount;
    uint8_t m_appliedCapacity = BuffExtensionProtocol::NativeSlotCount;
};

} // namespace Mods
