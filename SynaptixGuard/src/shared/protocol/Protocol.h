#pragma once
#include <cstdint>
#include <cstddef>
#include "Opcodes.h"

#pragma pack(push, 1)

constexpr uint16_t SYN_PACKET_MAGIC = 0x5359; // 'SY'

struct SynPacketHeader {
    uint16_t magic;  // SYN_PACKET_MAGIC
    uint16_t opcode; // Command Opcode value
    uint32_t length; // Body Length (excluding header)
};

static_assert(sizeof(SynPacketHeader) == 8, "SynPacketHeader must be exactly 8 bytes");

// =============================================================
// NATIVE RF ONLINE GAME PROTOCOL EXTENSIONS
// =============================================================
// C2S [17, 110] - Cancel one continuous effect via Right-Click
struct _effect_cancel_request_zocl {
    uint8_t  byContType;   // 0 = damage/harm, 1 = help/buff
    uint8_t  byReserved;   // must be 0
    uint16_t wEffectCode;  // CalcEffectBit(byEffectCode, wEffectIndex) or low 16 bits of hex code
    uint32_t dwRawCode;    // full 32-bit packed code (e.g. 0x000AF002)
};

static_assert(sizeof(_effect_cancel_request_zocl) == 8, "_effect_cancel_request_zocl must be exactly 8 bytes");

#pragma pack(pop)

