#pragma once
#include <cstdint>

namespace MountSystemProtocol {
// S2C game channel [250,16], consumed by the native >100 extension receiver.
constexpr uint16_t StateMessage = 0x10FA;
#pragma pack(push, 1)
struct State {
    uint32_t characterSerial;
    uint16_t zoneIndex;
    uint8_t equipped;
    uint8_t tableCode;
    uint16_t itemIndex;
    uint16_t itemSerial;
    uint64_t durability;
    uint32_t upgrade;
    uint8_t cashMethod;
    uint32_t itemTime;
};
#pragma pack(pop)
static_assert(sizeof(State) == 29, "Mount System state wire layout must match both targets");
}
