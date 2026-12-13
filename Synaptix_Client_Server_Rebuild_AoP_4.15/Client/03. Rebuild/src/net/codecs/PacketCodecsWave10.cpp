#include "net/codecs/CodecsWave10.h"

#include <algorithm>
#include <format>

namespace synaptix::net
{
namespace
{
constexpr std::size_t kMaxTargetFieldLen = 16; // ZoneServer WireSocial dstName[17]
constexpr std::size_t kMaxBodyLen = 254;       // EncodeChatWhisperRequest max payload body
} // namespace

// sub_4379F0 (RF_Online_415.bin.c:161697-161771) / sub_74D240 (.c:550928)
core::Result<ParsedWhisperCommand> ParseWhisperCommand(std::string_view rawCommand, std::string_view fallbackTarget)
{
    if (rawCommand.empty())
    {
        return core::MakeError("ParseWhisperCommand: empty input");
    }

    ParsedWhisperCommand out{};
    if (rawCommand.front() == '\'')
    {
        out.usedMultiTargetPrefix = true;
        std::string_view rest = rawCommand.substr(1);
        const std::size_t spacePos = rest.find(' ');
        if (spacePos == std::string_view::npos)
        {
            return core::MakeError("ParseWhisperCommand: missing message body after whisper target list");
        }
        const std::string_view targetsView = rest.substr(0, spacePos);
        const std::string_view bodyView = rest.substr(spacePos + 1);
        if (bodyView.empty() || bodyView.size() > kMaxBodyLen)
        {
            return core::MakeError(
                std::format("ParseWhisperCommand: invalid message length {} (1..{})", bodyView.size(), kMaxBodyLen));
        }

        std::size_t pos = 0;
        while (pos <= targetsView.size())
        {
            const std::size_t comma = targetsView.find(',', pos);
            const std::string_view token =
                (comma == std::string_view::npos) ? targetsView.substr(pos) : targetsView.substr(pos, comma - pos);
            if (!token.empty())
            {
                if (token.size() > kMaxTargetFieldLen)
                {
                    return core::MakeError(
                        std::format("ParseWhisperCommand: target '{}' exceeds {} bytes", token, kMaxTargetFieldLen));
                }
                if (std::find(out.recipients.begin(), out.recipients.end(), token) == out.recipients.end())
                {
                    out.recipients.emplace_back(token);
                }
            }
            if (comma == std::string_view::npos)
            {
                break;
            }
            pos = comma + 1;
        }

        if (out.recipients.empty())
        {
            return core::MakeError("ParseWhisperCommand: no valid whisper recipients before space");
        }
        out.message.assign(bodyView);
        return out;
    }

    if (fallbackTarget.empty() || fallbackTarget.size() > kMaxTargetFieldLen)
    {
        return core::MakeError("ParseWhisperCommand: missing or invalid fallback whisper recipient");
    }
    if (rawCommand.size() > kMaxBodyLen)
    {
        return core::MakeError(
            std::format("ParseWhisperCommand: invalid message length {} (max {})", rawCommand.size(), kMaxBodyLen));
    }
    out.recipients.emplace_back(fallbackTarget);
    out.message.assign(rawCommand);
    return out;
}

// sub_438040 (RF_Online_415.bin.c:161885-161907)
void UpdateWhisperMruHistory(std::vector<std::string>& history, std::string_view recipient)
{
    if (recipient.empty())
    {
        return;
    }
    if (std::find(history.begin(), history.end(), recipient) != history.end())
    {
        return;
    }
    if (history.size() >= kMaxWhisperHistoryEntries)
    {
        history.erase(history.begin());
    }
    history.emplace_back(recipient);
}

} // namespace synaptix::net
