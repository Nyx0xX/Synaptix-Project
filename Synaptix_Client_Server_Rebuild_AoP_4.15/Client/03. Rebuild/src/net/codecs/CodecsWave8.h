#pragma once

#include "core/Result.h"
#include "net/codecs/CodecsWave7.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace synaptix::net
{

// InitMsg_PlayerRevivalRequest_clzo [3, 37] — sub_558910 (.c:323918)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePlayerRevivalRequest();

// AccountMsg_PushCloseRequest_cllo [21, 9] — sub_55A640 (.c:324816)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePushCloseRequest(std::string_view accountId,
                                                                             std::string_view password);

// InitMsg_ExitWorldRequest_clzo [3, 41] — sub_55E850 (.c:326853)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeExitWorldRequest();

// InitMsg_MacroRequest_clzo [13, 36] — sub_55F160 (.c:327223)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeInitMacroRequest(const MacroDownloadEvent& macroData);

// UIMsg_PatriarchShoutMsgLoadRequest_clzo [13, 103] — sub_55F3B0 (.c:327298)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePatriarchShoutMsgLoadRequest(std::uint8_t flag,
                                                                                         std::string_view message);

// Patriarch candidate pledge [13, 115] — sub_55F4E0 (.c:327328) / sub_55F6C0 (.c:327384)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePatriarchCandidatePledgeRequest(
    std::uint8_t mode, std::string_view characterName, std::string_view pledgeText);

} // namespace synaptix::net
