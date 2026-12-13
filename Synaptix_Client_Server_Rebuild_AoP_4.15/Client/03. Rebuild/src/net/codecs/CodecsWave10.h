#pragma once

#include "core/Result.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{

inline constexpr std::size_t kMaxWhisperHistoryEntries = 10; // sub_438040 (.c:161885)

struct ParsedWhisperCommand
{
    std::vector<std::string> recipients;
    std::string message;
    bool usedMultiTargetPrefix = false;
};

/// Parses native `'target1,target2 message` multi-target whisper syntax (`sub_4379F0`, `.c:161697-161771`).
/// Falls back to `fallbackTarget` when no leading `'` target list is present.
[[nodiscard]] core::Result<ParsedWhisperCommand> ParseWhisperCommand(std::string_view rawCommand,
                                                                     std::string_view fallbackTarget = {});

/// Appends unique single-whisper recipient to a 10-slot MRU list (`sub_438040`, `.c:161885-161907`).
void UpdateWhisperMruHistory(std::vector<std::string>& history, std::string_view recipient);

} // namespace synaptix::net
