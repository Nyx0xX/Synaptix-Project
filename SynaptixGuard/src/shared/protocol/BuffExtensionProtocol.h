#pragma once
#include <cstddef>
#include <cstdint>

namespace BuffExtensionProtocol {

constexpr const char* ModName = "BuffExtension";
constexpr uint8_t ProtocolVersion = 1;

// Control-plane read-only config opcodes (TCP 10005, license-gated)
constexpr uint16_t OpcodeConfigRequest = 1700;
constexpr uint16_t OpcodeConfigReply   = 1701;

// Native RF Online 4.15 continuous effect slot geometry
constexpr uint8_t NativeSlotCount     = 8;
constexpr uint8_t MaxShadowSlots      = 8;
constexpr uint8_t MaxTotalSlots       = NativeSlotCount + MaxShadowSlots; // 16
constexpr uint8_t DefaultMaxHelpSlots = 16;
constexpr uint8_t DefaultMaxDmgSlots  = 8;

// Continuous effect group polarity (verified against ZoneServer x64 & Client 4.15)
constexpr uint8_t ContCodeHarmful = 0; // Debuffs (DCF)
constexpr uint8_t ContCodeHelp    = 1; // Buffs   (HCF)

// Effect table indices (g_Main.m_tblEffectData[0..3])
constexpr uint8_t EffectCodeSkill  = 0;
constexpr uint8_t EffectCodeForce  = 1;
constexpr uint8_t EffectCodeClass  = 2;
constexpr uint8_t EffectCodeBullet = 3;

#pragma pack(push, 1)

struct ConfigReply {
    uint8_t version;       // Must equal ProtocolVersion (1)
    uint8_t maxHelpSlots;  // 8..16
    uint8_t maxDmgSlots;   // 8..16
};

static_assert(sizeof(ConfigReply) == 3, "BuffExtensionProtocol::ConfigReply must be exactly 3 bytes");

#pragma pack(pop)

inline uint8_t ClampSlotLimit(int rawLimit) {
    if (rawLimit < static_cast<int>(NativeSlotCount)) {
        return NativeSlotCount;
    }
    if (rawLimit > static_cast<int>(MaxTotalSlots)) {
        return MaxTotalSlots;
    }
    return static_cast<uint8_t>(rawLimit);
}

inline uint8_t ComputeClientCapacity(uint8_t maxHelpSlots, uint8_t maxDmgSlots) {
    const uint8_t clampedHelp = ClampSlotLimit(static_cast<int>(maxHelpSlots));
    const uint8_t clampedDmg  = ClampSlotLimit(static_cast<int>(maxDmgSlots));
    return (clampedHelp >= clampedDmg) ? clampedHelp : clampedDmg;
}

inline bool ParseConfigReply(const char* data, int size, ConfigReply& out) {
    if (!data || size < static_cast<int>(sizeof(ConfigReply))) {
        return false;
    }
    ConfigReply parsed{};
    parsed.version      = static_cast<uint8_t>(data[0]);
    parsed.maxHelpSlots = static_cast<uint8_t>(data[1]);
    parsed.maxDmgSlots  = static_cast<uint8_t>(data[2]);
    if (parsed.version != ProtocolVersion) {
        return false;
    }
    if (parsed.maxHelpSlots < NativeSlotCount || parsed.maxHelpSlots > MaxTotalSlots) {
        return false;
    }
    if (parsed.maxDmgSlots < NativeSlotCount || parsed.maxDmgSlots > MaxTotalSlots) {
        return false;
    }
    out = parsed;
    return true;
}

inline uint16_t CalcEffectBit(uint8_t effectCode, uint16_t effectIndex) {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(effectCode & 0x0Fu) << 12) |
        (effectIndex & 0x0FFFu));
}

} // namespace BuffExtensionProtocol
