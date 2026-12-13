#pragma once

#include "net/wire/WireWave4InventoryAndStore.h"

#include <cstddef>
#include <cstdint>

namespace synaptix::net::wire
{

// Wave 8 IDA full-sweep C2S sub-message IDs (kMsgInit = 3, kMsgUI = 13, kMsgAccount = 21).
// Note: kSubPushCloseReq = 9 is already defined in WireCore.h.
inline constexpr std::uint8_t kSubPlayerRevivalReq = 37;            // InitMsg_PlayerRevivalRequest_clzo [3,37] (sub_558910)
inline constexpr std::uint8_t kSubExitWorldReq = 41;                // InitMsg_ExitWorldRequest_clzo [3,41] (sub_55E850)
inline constexpr std::uint8_t kSubInitMacroReq = 36;                // InitMsg_MacroRequest_clzo [13,36] (sub_55F160)
inline constexpr std::uint8_t kSubPatriarchShoutMsgLoadReq = 103;   // UIMsg_PatriarchShoutMsgLoadRequest_clzo [13,103] (sub_55F3B0)
inline constexpr std::uint8_t kSubPatriarchCandidatePledgeReq = 115; // Patriarch candidate pledge [13,115] (sub_55F4E0)

inline constexpr std::size_t kMaxPatriarchPledgeLength = 1280; // sub_55F6C0 (.c:327384)

#pragma pack(push, 1)

// AccountMsg_PushCloseRequest_cllo [21, 9] — sub_55A640 (.c:324816)
struct PushCloseRequestClo
{
    char id[51]{}; // Zero-padded 51-byte field (0x33)
    char pw[37]{}; // Copy size 0x21 (33) into &Src[51] within 88-byte zeroed frame
};
static_assert(sizeof(PushCloseRequestClo) == 88);

// UIMsg_PatriarchShoutMsgLoadRequest_clzo [13, 103] — sub_55F3B0 (.c:327298)
struct PatriarchShoutMsgLoadReqClzo
{
    std::uint8_t flag = 0;
    char message[65]{}; // 0x41 bytes
};
static_assert(sizeof(PatriarchShoutMsgLoadReqClzo) == 66);

// Patriarch candidate pledge header [13, 115] — sub_55F4E0 (.c:327328) / sub_55F6C0 (.c:327384)
// Followed immediately by `pledgeLength` bytes (clamped <= 1280).
struct PatriarchPledgeHeaderClzo
{
    std::uint8_t mode = 0;
    std::uint16_t pledgeLength = 0;
    char characterName[17]{}; // 0x11 bytes
};
static_assert(sizeof(PatriarchPledgeHeaderClzo) == 20);

#pragma pack(pop)

} // namespace synaptix::net::wire
