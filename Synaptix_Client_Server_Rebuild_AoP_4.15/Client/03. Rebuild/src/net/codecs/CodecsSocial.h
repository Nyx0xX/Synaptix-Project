#pragma once

#include "core/Result.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
enum class ChatChannel : std::uint8_t
{
    Normal = 0,
    Party = 1,
    Guild = 2,
    Whisper = 3,
    Race = 4,
    Trade = 5,
    Map = 6,
    GmNotice = 7
};

struct ChatMessageEvent
{
    std::uint8_t messageType = 0;
    std::uint32_t senderSerial = 0;
    std::string senderName;
    std::uint8_t raceCode = 0;
    std::string text;
};

struct QuestSlotData
{
    std::uint8_t slotIndex = 0;
    std::uint8_t questType = 0;
    std::uint16_t questIndex = 0;
    std::array<std::uint16_t, 3> counts{};
    std::uint32_t elapsedSec = 0;
};

struct QuestDownloadEvent
{
    std::uint8_t retCode = 0;
    std::vector<QuestSlotData> quests;
};

struct QuestProgressEvent
{
    std::uint8_t questSlot = 0;
    std::uint32_t questCode = 0;
    std::uint8_t progressCount = 0;
    bool completed = false;
};

struct PartyMemberEvent
{
    std::uint32_t serial = 0;
    float hpRatio = 1.0f;
    float fpRatio = 1.0f;
    float spRatio = 1.0f;
    std::uint8_t level = 1;
    std::uint8_t mapIndex = 0;
    float x = 0.0f;
    float z = 0.0f;
};

struct PartyInviteEvent
{
    std::uint16_t inviterIndex = 0;
    std::uint32_t inviterSerial = 0;
    std::string inviterName;
};

struct GuildStateEvent
{
    std::string guildName;
    std::uint8_t grade = 1;
    std::uint32_t emblemCode = 0;
};

struct BuddyListEntry
{
    std::string name;
    std::uint32_t serial = 0;
    bool online = false;
    std::uint8_t mapIndex = 0xFFu;
    std::uint8_t regionIndex = 0xFFu;
};

struct BuddyEvent
{
    enum class Action : std::uint8_t
    {
        List = 0,
        Login,
        Logoff,
        Move,
        AddAsk,
        AddError,
        AddResult,
        DeleteResult,
        NameChanged,
    };
    Action action = Action::List;
    std::uint8_t errCode = 0;
    std::uint32_t serial = 0;
    std::uint32_t requesterSerial = 0;
    std::uint16_t netIndex = 0;
    bool isTarget = false;
    std::uint8_t mapIndex = 0xFFu;
    std::uint8_t regionIndex = 0xFFu;
    std::string name;
    std::vector<BuddyListEntry> entries;
};

struct GuildMemberEntry
{
    std::string name;
    std::uint32_t serial = 0;
    std::uint8_t level = 0;
    std::uint32_t pvpPoints = 0;
    std::int8_t classType = 0;
    std::uint8_t rank = 1;
};

struct GuildCommitteeMemberEntry
{
    std::string name;
    std::uint8_t grade = 0;
    std::uint8_t state = 0;
    std::uint32_t value = 0;
};

struct GuildExtendedEvent
{
    enum class Action : std::uint8_t
    {
        EstablishResult = 0,
        MemberDownload,
        ApplierDownload,
        ApplyResult,
        MemberAdded,
        MemberRemoved,
        LeaveResult,
        LeaveInform,
        MemberLvPvpUpdate,
        MemberRankClassUpdate,
        Profile,
        MoneyIo,
        EmblemOther,
        GradeEmblem,
        CommitteeDownload,
    };
    Action action = Action::EstablishResult;
    std::uint8_t errCode = 0;
    std::uint32_t guildSerial = 0;
    std::uint32_t actorSerial = 0;
    std::uint8_t grade = 1;
    std::uint32_t backEmblem = 0;
    std::uint32_t markEmblem = 0;
    double dalant = 0.0;
    double gold = 0.0;
    double deltaDalant = 0.0;
    double deltaGold = 0.0;
    std::uint8_t subAction = 0;
    bool flag = false;
    std::string guildName;
    std::vector<GuildMemberEntry> members;
    std::vector<GuildCommitteeMemberEntry> committeeMembers;
};

struct VoteEvent
{
    enum class Action : std::uint8_t
    {
        ChatResult = 0,
        Broadcast,
        BroadcastExt,
        CandidateTick,
        CastResult,
        VoteEnd,
    };
    Action action = Action::ChatResult;
    std::uint8_t errCode = 0;
    std::uint32_t senderSerial = 0;
    std::uint8_t scope = 0;
    std::uint8_t flag = 0;
    std::uint16_t yesVotes = 0;
    std::uint16_t noVotes = 0;
    std::string message;
};

// [2,x] Multi-channel Chat codecs
[[nodiscard]] core::Result<ChatMessageEvent> DecodeChatReceipt(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ChatMessageEvent> DecodeChatGmNoticeInform(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeChatTextRequest(std::string_view text);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeChatWhisperRequest(std::string_view dstName,
                                                                              std::string_view text);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeChatCheatRequest(std::string_view command);

// [3,12], [24,x] Quest codecs
[[nodiscard]] core::Result<QuestDownloadEvent> DecodeQuestDownloadResult(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<QuestProgressEvent> DecodeQuestStartInform(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<QuestProgressEvent> DecodeQuestCompleteInform(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<QuestProgressEvent> DecodeQuestProgressInform(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<QuestProgressEvent> DecodeQuestFailInform(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeQuestAcceptRequest(std::uint32_t questCode,
                                                                   std::uint32_t npcSerial = 0);

// [16, x] Party codecs
[[nodiscard]] std::vector<std::uint8_t> EncodePartyInviteRequest(std::uint16_t dstIndex);
[[nodiscard]] core::Result<PartyInviteEvent> DecodePartyInviteQuestion(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyJoinAnswerRequest(std::uint16_t inviterIndex,
                                                                       std::uint32_t inviterSerial);
[[nodiscard]] core::Result<PartyMemberEvent> DecodePartyMemberUpdate(std::span<const std::uint8_t> payload);

// [31, x] Buddy codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeBuddyListRequest();
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeBuddyAddRequest(std::int16_t dstIndex,
                                                                           std::uint32_t dstSerial,
                                                                           std::string_view dstName);
[[nodiscard]] std::vector<std::uint8_t> EncodeBuddyAddAnswerRequest(bool accept, std::int16_t reqIndex,
                                                                    std::uint32_t reqSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeBuddyDeleteRequest(std::uint32_t buddySerial);
[[nodiscard]] core::Result<BuddyEvent> DecodeBuddyPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [27, x] Guild codecs
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeGuildEstablishRequest(std::string_view guildName);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildEmblemRequest(std::uint32_t emblemCode);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeGuildApplyRequest(std::string_view guildName);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildLeaveRequest();
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildApplierListRequest();
[[nodiscard]] core::Result<GuildExtendedEvent> DecodeGuildPacket(std::uint8_t subType,
                                                                 std::span<const std::uint8_t> payload);

// [26, x] Vote codecs
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeVoteChatRequest(std::uint8_t targetScope,
                                                                          std::string_view message);
[[nodiscard]] core::Result<VoteEvent> DecodeVotePacket(std::uint8_t subType, std::span<const std::uint8_t> payload);
} // namespace synaptix::net
