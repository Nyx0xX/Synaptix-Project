#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// Chat [2, x] & BossSms [52, x]
inline constexpr std::uint8_t kSubChatOperatorReq = 1;
inline constexpr std::uint8_t kSubChatNormalReq = 2;
inline constexpr std::uint8_t kSubChatPartyReq = 3;
inline constexpr std::uint8_t kSubChatGuildReq = 4;
inline constexpr std::uint8_t kSubChatWhisperReq = 5;
inline constexpr std::uint8_t kSubChatFarFailure = 6;
inline constexpr std::uint8_t kSubChatCheatReq = 7;
inline constexpr std::uint8_t kSubChatRaceReq = 8;
inline constexpr std::uint8_t kSubChatReceipt = 10;
inline constexpr std::uint8_t kSubChatMapReq = 11;
inline constexpr std::uint8_t kSubChatTradeReq = 13;
inline constexpr std::uint8_t kSubChatGmNoticeInform = 14;
inline constexpr std::uint8_t kSubChatGmNoticeReq = 105;
inline constexpr std::uint8_t kSubBossSmsReq = 1;
inline constexpr std::uint8_t kSubBossSmsSendRes = 2;
inline constexpr std::uint8_t kSubBossSmsNoticeZocl = 3;
inline constexpr std::uint8_t kSubBossSmsBroadcastRes = 4;
inline constexpr std::uint8_t kSubBossSmsBroadcastZocl = 5;

// Party [16, x]
inline constexpr std::uint8_t kSubPartyInviteReq = 1;
inline constexpr std::uint8_t kSubPartyInviteQuestion = 2;
inline constexpr std::uint8_t kSubPartyInviteAcceptReq = 3;
inline constexpr std::uint8_t kSubPartyLeaveReq = 9;
inline constexpr std::uint8_t kSubPartyMemberUpdate = 19;

// Journal / Quest [24, x]
inline constexpr std::uint8_t kSubQuestStartInform = 1;
inline constexpr std::uint8_t kSubQuestCompleteInform = 5;
inline constexpr std::uint8_t kSubQuestProgressInform = 6;
inline constexpr std::uint8_t kSubQuestFailInform = 7;
inline constexpr std::uint8_t kSubQuestRewardPrompt = 8;
inline constexpr std::uint8_t kSubQuestRewardSelectReq = 9;
inline constexpr std::uint8_t kSubQuestAcceptReq = 17;
inline constexpr std::uint8_t kSubQuestAcceptRes = 18;
inline constexpr std::uint8_t kSubQuestStartInformAlt = 111;

// Vote [26, x]
inline constexpr std::uint8_t kSubVoteChatReq = 1;
inline constexpr std::uint8_t kSubVoteChatRes = 2;
inline constexpr std::uint8_t kSubVoteBroadcastZocl = 3;
inline constexpr std::uint8_t kSubVoteCandidateTickZocl = 4;
inline constexpr std::uint8_t kSubVoteCastReq = 5;
inline constexpr std::uint8_t kSubVoteCastRes = 6;
inline constexpr std::uint8_t kSubVoteEndZocl = 7;
inline constexpr std::uint8_t kSubVoteBroadcastExtZocl = 33;

// Guild [27, x]
inline constexpr std::uint8_t kSubGuildEstablishReq = 1;
inline constexpr std::uint8_t kSubGuildEstablishRes = 2;
inline constexpr std::uint8_t kSubGuildMemberDownloadZocl = 3;
inline constexpr std::uint8_t kSubGuildApplierDownloadZocl = 4;
inline constexpr std::uint8_t kSubGuildApplierListReq = 5;
inline constexpr std::uint8_t kSubGuildApplyReq = 6;
inline constexpr std::uint8_t kSubGuildApplyRes = 7;
inline constexpr std::uint8_t kSubGuildMemberAddZocl = 8;
inline constexpr std::uint8_t kSubGuildMemberDelZocl = 9;
inline constexpr std::uint8_t kSubGuildLeaveReq = 16;
inline constexpr std::uint8_t kSubGuildLeaveRes = 17;
inline constexpr std::uint8_t kSubGuildLeaveInformZocl = 18;
inline constexpr std::uint8_t kSubGuildEmblemReq = 25;
inline constexpr std::uint8_t kSubGuildMemberLvPvpZocl = 31;
inline constexpr std::uint8_t kSubGuildMemberRankClassZocl = 32;
inline constexpr std::uint8_t kSubGuildProfileZocl = 34;
inline constexpr std::uint8_t kSubGuildMoneyIoZocl = 37;
inline constexpr std::uint8_t kSubGuildEmblemOtherZocl = 39;
inline constexpr std::uint8_t kSubGuildGradeEmblemZocl = 40;
inline constexpr std::uint8_t kSubGuildCommitteeZocl = 49;

// Buddy [31, x]
inline constexpr std::uint8_t kSubBuddyLoginZocl = 1;
inline constexpr std::uint8_t kSubBuddyLogoffZocl = 2;
inline constexpr std::uint8_t kSubBuddyListReq = 3;
inline constexpr std::uint8_t kSubBuddyListRes = 4;
inline constexpr std::uint8_t kSubBuddyMoveZocl = 5;
inline constexpr std::uint8_t kSubBuddyAddReq = 8;
inline constexpr std::uint8_t kSubBuddyAddErrZocl = 10;
inline constexpr std::uint8_t kSubBuddyAddAskZocl = 11;
inline constexpr std::uint8_t kSubBuddyAddAnswerReq = 12;
inline constexpr std::uint8_t kSubBuddyAddRes = 13;
inline constexpr std::uint8_t kSubBuddyDelReq = 15;
inline constexpr std::uint8_t kSubBuddyDelRes = 16;
inline constexpr std::uint8_t kSubBuddyNameChangeZocl = 17;

#pragma pack(push, 1)

struct QuestEntryZocl
{
    std::uint8_t slotIndex{};
    std::uint8_t questType{};
    std::uint16_t questIndex{};
    std::uint16_t count[3]{};
    std::uint32_t elapsedSec{};
};
static_assert(sizeof(QuestEntryZocl) == 14);

struct PartyInviteReqClzo
{
    std::uint16_t dstIndex{};
};
static_assert(sizeof(PartyInviteReqClzo) == 2);

struct PartyMemberUpdateZocl
{
    std::uint32_t serial{};
    std::uint16_t hpScaled10000{};
    std::uint16_t fpScaled10000{};
    std::uint16_t spScaled10000{};
    std::uint8_t level{};
    std::uint8_t mapIndex{};
    std::int16_t x{};
    std::int16_t z{};
    std::uint8_t buffCount{};
};
static_assert(sizeof(PartyMemberUpdateZocl) == 17);

struct GuildEstablishReqClzo
{
    char guildName[17]{};
};
static_assert(sizeof(GuildEstablishReqClzo) == 17);

struct GuildEmblemReqClzo
{
    std::uint32_t emblemCode{};
    std::uint8_t pad{};
};
static_assert(sizeof(GuildEmblemReqClzo) == 5);

struct VoteCastReqClzo
{
    std::uint32_t candidateSerial{};
    std::uint8_t pad{};
};
static_assert(sizeof(VoteCastReqClzo) == 5);

struct ChatMessageReceiptUdp
{
    std::uint8_t messageType{};
    std::uint32_t senderSerial{};
    char senderName[17]{};
    std::uint8_t raceCode{};
    std::uint8_t filtering{};
    std::uint8_t pvpGrade{};
    std::uint8_t size{};
    char chatData[256]{};
};
static_assert(sizeof(ChatMessageReceiptUdp) == 282);

struct PartyInviteQuestionZocl
{
    std::uint16_t inviterIndex{};
    std::uint32_t inviterSerial{};
};
static_assert(sizeof(PartyInviteQuestionZocl) == 6);

struct PartyJoinAnswerClzo
{
    std::uint16_t inviterIndex{};
    std::uint32_t inviterSerial{};
};
static_assert(sizeof(PartyJoinAnswerClzo) == 6);

struct QuestStartInformZocl
{
    std::uint8_t slot{};
    std::uint8_t questType{};
    std::uint16_t questIndex{};
};
static_assert(sizeof(QuestStartInformZocl) == 4);

struct QuestProgressInformZocl
{
    std::uint8_t slot{};
    std::uint8_t actIndex{};
    std::uint16_t count{};
};
static_assert(sizeof(QuestProgressInformZocl) == 4);

struct QuestAcceptReqClzo
{
    std::uint32_t npcSerial{};
    std::uint32_t questCode{};
};
static_assert(sizeof(QuestAcceptReqClzo) == 8);

// Buddy [31, x] (`CNetMsgProcessor_Buddy`, `sub_596D50`)
struct BuddyStatusPosZocl
{
    std::uint32_t serial{};
    std::uint8_t mapIndex{};
    std::uint8_t regionIndex{};
};
static_assert(sizeof(BuddyStatusPosZocl) == 6);

struct BuddyAddReqClzo
{
    std::int16_t dstIndex{};
    std::uint32_t dstSerial{};
    char dstName[17]{};
};
static_assert(sizeof(BuddyAddReqClzo) == 23);

struct BuddyAddAskZocl
{
    std::uint16_t reqIndex{};
    std::uint32_t reqSerial{};
    char reqName[17]{};
};
static_assert(sizeof(BuddyAddAskZocl) == 23);

struct BuddyAddAnswerReqClzo
{
    std::uint8_t accept{};
    std::int16_t reqIndex{};
    std::uint32_t reqSerial{};
};
static_assert(sizeof(BuddyAddAnswerReqClzo) == 7);

struct BuddyAddResZocl
{
    std::uint8_t errCode{};
    std::uint8_t isTarget{};
    std::uint32_t requesterSerial{};
    std::uint16_t buddyIndex{};
    std::uint32_t buddySerial{};
    char buddyName[17]{};
};
static_assert(sizeof(BuddyAddResZocl) == 29);

struct BuddyDelResZocl
{
    std::uint8_t errCode{};
    std::uint32_t serial{};
};
static_assert(sizeof(BuddyDelResZocl) == 5);

struct BuddyNameChangeZocl
{
    std::uint32_t serial{};
    char newName[17]{};
};
static_assert(sizeof(BuddyNameChangeZocl) == 21);

// Guild extended [27, x] (`CNetMsgProcessor_Guild`, `sub_58C6F0`)
struct GuildMemberDownloadHeaderZocl
{
    std::uint8_t pad0{};
    std::uint32_t guildSerial{};
    std::uint8_t grade{};
    std::uint32_t backIdx{};
    std::uint32_t markIdx{};
    double dalant{};
    double gold{};
    std::uint8_t flag30{};
    std::uint32_t val31{};
    std::uint8_t flag35{};
    std::uint32_t val36{};
    std::uint32_t val40{};
    std::uint32_t val44{};
    std::uint8_t flag48{};
    std::uint16_t pad49{};
};
static_assert(sizeof(GuildMemberDownloadHeaderZocl) == 51);

struct GuildLeaveInformZocl
{
    std::uint8_t isExpel{};
    std::uint8_t flag1{};
    std::uint32_t memberSerial{};
};
static_assert(sizeof(GuildLeaveInformZocl) == 6);

struct GuildMemberLvPvpEntryZocl
{
    std::uint32_t serial{};
    std::uint8_t level{};
    std::uint32_t pvpPt{};
};
static_assert(sizeof(GuildMemberLvPvpEntryZocl) == 9);

struct GuildMemberRankClassEntryZocl
{
    std::uint32_t serial{};
    std::uint8_t rankMinus1{};
    std::int8_t classType{};
};
static_assert(sizeof(GuildMemberRankClassEntryZocl) == 6);

struct GuildProfileZocl
{
    std::uint32_t guildSerial{};
    char guildName[17]{};
    std::uint8_t grade{};
    std::uint32_t backIdx{};
    std::uint32_t markIdx{};
    std::uint32_t val30{};
    std::uint32_t val34{};
    std::uint32_t val38{};
    std::uint8_t flag42{};
};
static_assert(sizeof(GuildProfileZocl) == 43);

struct GuildMoneyIoZocl
{
    std::uint32_t actorSerial{};
    std::uint8_t action{};
    std::uint8_t inOut{};
    double deltaDalant{};
    double deltaGold{};
    double guildDalant{};
    double guildGold{};
    std::uint8_t tail[4]{};
};
static_assert(sizeof(GuildMoneyIoZocl) == 42);

struct GuildEmblemOtherZocl
{
    std::uint32_t playerSerial{};
    std::uint32_t markIdx{};
    std::uint16_t backIdx{};
};
static_assert(sizeof(GuildEmblemOtherZocl) == 10);

struct GuildGradeEmblemZocl
{
    std::uint32_t guildSerial{};
    std::uint8_t grade{};
    std::uint32_t backIdx{};
    std::uint32_t markIdx{};
    std::uint32_t val13{};
    std::uint32_t val17{};
    std::uint32_t val21{};
};
static_assert(sizeof(GuildGradeEmblemZocl) == 25);

struct GuildCommitteeHeaderZocl
{
    std::uint8_t committeeIdx{};
    std::uint8_t subState{};
    std::uint32_t leaderSerial{};
    std::uint32_t money{};
    std::uint8_t slotCnt{};
    std::uint8_t slotStates[100]{};
    std::uint8_t memberCnt{};
};
static_assert(sizeof(GuildCommitteeHeaderZocl) == 112);

struct GuildCommitteeMemberZocl
{
    char name[17]{};
    std::uint8_t grade{};
    std::uint8_t state{};
    std::uint32_t value{};
};
static_assert(sizeof(GuildCommitteeMemberZocl) == 23);

// Vote [26, x] (`CNetMsgProcessor_Vote`, `sub_5860D0`)
struct VoteBroadcastHeaderZocl
{
    std::uint32_t senderSerial{};
    std::uint8_t scope{};
    std::uint16_t msgLen{};
    std::uint16_t pad{};
};
static_assert(sizeof(VoteBroadcastHeaderZocl) == 9);

struct VoteBroadcastExtHeaderZocl
{
    std::uint32_t senderSerial{};
    std::uint8_t scope{};
    std::uint16_t msgLen{};
    std::uint8_t flag{};
    std::uint16_t yesVotes{};
    std::uint16_t noVotes{};
    std::uint8_t pad[5]{};
};
static_assert(sizeof(VoteBroadcastExtHeaderZocl) == 17);

struct VoteTallyZocl
{
    std::uint32_t candidateSerial{};
    std::uint16_t yesVotes{};
    std::uint16_t noVotes{};
};
static_assert(sizeof(VoteTallyZocl) == 8);

struct VoteCastResZocl
{
    std::uint8_t errCode{};
    std::uint32_t candidateSerial{};
    std::uint16_t yesVotes{};
    std::uint16_t noVotes{};
};
static_assert(sizeof(VoteCastResZocl) == 9);

#pragma pack(pop)
} // namespace synaptix::net::wire
