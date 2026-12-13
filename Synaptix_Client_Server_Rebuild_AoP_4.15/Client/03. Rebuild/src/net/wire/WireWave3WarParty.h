#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// Wave-3 Part B processors: Party (16 extended), HSKQuest / ChipWar (25), BattleDungeon (35).
// Note: kTypeParty (16) and kTypeHolySys (25) are defined in WireCore.h.
inline constexpr std::uint8_t kTypeBattleDungeon = 35;

// Party [16, x] extended (`CNetMsgProcessor_Party`, `sub_55F940`)
// Note: kSubPartyInviteReq (1), kSubPartyInviteQuestion (2), kSubPartyInviteAcceptReq (3),
//       kSubPartyLeaveReq (9), kSubPartyMemberUpdate (19) are defined in WireSocial.h.
inline constexpr std::uint8_t kSubPartyApplyReq = 4;
inline constexpr std::uint8_t kSubPartyApplyQuestionZocl = 5;
inline constexpr std::uint8_t kSubPartyApplyAcceptReq = 6;
inline constexpr std::uint8_t kSubPartyJoinerListZocl = 7;
inline constexpr std::uint8_t kSubPartyMemberJoinZocl = 8;
inline constexpr std::uint8_t kSubPartyMemberLeaveZocl = 10;
inline constexpr std::uint8_t kSubPartyKickReq = 11;
inline constexpr std::uint8_t kSubPartyMemberKickZocl = 12;
inline constexpr std::uint8_t kSubPartyDisbandZocl = 14;
inline constexpr std::uint8_t kSubPartyLeaderTransferReq = 15;
inline constexpr std::uint8_t kSubPartyLeaderTransferZocl = 16;
inline constexpr std::uint8_t kSubPartyLockReq = 17;
inline constexpr std::uint8_t kSubPartyLockZocl = 18;
inline constexpr std::uint8_t kSubPartyMemberHpZocl = 20;
inline constexpr std::uint8_t kSubPartyMemberFpZocl = 21;
inline constexpr std::uint8_t kSubPartyMemberSpZocl = 22;
inline constexpr std::uint8_t kSubPartyMemberLevelZocl = 23;
inline constexpr std::uint8_t kSubPartyMemberPosZocl = 24;
inline constexpr std::uint8_t kSubPartyMemberMaxStatStubZocl = 25;
inline constexpr std::uint8_t kSubPartyMemberBuffZocl = 26;
inline constexpr std::uint8_t kSubPartyExpNotifyZocl = 27;
inline constexpr std::uint8_t kSubPartyLootShareReq = 28;
inline constexpr std::uint8_t kSubPartyLootShareZocl = 29;
inline constexpr std::uint8_t kSubPartyMemberLootItemZocl = 30;
inline constexpr std::uint8_t kSubPartyRemoteInviteReq = 31;
inline constexpr std::uint8_t kSubPartyRemoteInviteResultZocl = 32;
inline constexpr std::uint8_t kSubPartyRemoteInviteQuestionZocl = 33;
inline constexpr std::uint8_t kSubPartyRemoteInviteAnswerReq = 34;
inline constexpr std::uint8_t kSubPartyNoticeZocl = 66;

// HSKQuest / ChipWar [25, x] (`CNetMsgProcessor_HSKQuest`, `sub_586B60`)
// Note: kSubHolyChipHp (1) is defined in WireEndgame.h.
inline constexpr std::uint8_t kSubHolyRaceWinZocl = 2;
inline constexpr std::uint8_t kSubHolyWarEndZocl = 3;
inline constexpr std::uint8_t kSubHolyKeeperDieZocl = 4;
inline constexpr std::uint8_t kSubHolyWarStartZocl = 10;
inline constexpr std::uint8_t kSubHolyChipBreakZocl = 11;
inline constexpr std::uint8_t kSubHolyChipStateZocl = 12;
inline constexpr std::uint8_t kSubHolyDeliverResultZocl = 13;
inline constexpr std::uint8_t kSubHolyKeeperHpZocl = 14;
inline constexpr std::uint8_t kSubHolyMineControlZocl = 15;
inline constexpr std::uint8_t kSubHolyTimerZocl = 16;
inline constexpr std::uint8_t kSubHolyChipHolderZocl = 17;
inline constexpr std::uint8_t kSubHolyHudResetZocl = 18;
inline constexpr std::uint8_t kSubHolyWarHudStateZocl = 19;
inline constexpr std::uint8_t kSubHolyMineWarpReq = 24;
inline constexpr std::uint8_t kSubHolyMineWarpRes = 25;
inline constexpr std::uint8_t kSubHolyPromptNoticeZocl = 26;
inline constexpr std::uint8_t kSubHolyKeeperQuestZocl = 27;
inline constexpr std::uint8_t kSubHolyRewardNoticeZocl = 28;
inline constexpr std::uint8_t kSubHolyBannerNoticeZocl = 44;

// BattleDungeon [35, x] (`CNetMsgProcessor_BattleDungeon`, `sub_562370`)
inline constexpr std::uint8_t kSubBattleDungeonMemberAddZocl = 1;
inline constexpr std::uint8_t kSubBattleDungeonMemberDelZocl = 2;
inline constexpr std::uint8_t kSubBattleDungeonMemberReadyZocl = 3;
inline constexpr std::uint8_t kSubBattleDungeonMissionInfoZocl = 4;
inline constexpr std::uint8_t kSubBattleDungeonMissionTickStubZocl = 5;
inline constexpr std::uint8_t kSubBattleDungeonKillCountZocl = 6;
inline constexpr std::uint8_t kSubBattleDungeonPortalUnlockZocl = 7;
inline constexpr std::uint8_t kSubBattleDungeonPortalListZocl = 8;
inline constexpr std::uint8_t kSubBattleDungeonObjectiveDoneZocl = 9;
inline constexpr std::uint8_t kSubBattleDungeonStageAdvanceZocl = 10;
inline constexpr std::uint8_t kSubBattleDungeonMissionClearZocl = 11;
inline constexpr std::uint8_t kSubBattleDungeonMissionFailZocl = 12;
inline constexpr std::uint8_t kSubBattleDungeonMissionStartZocl = 13;
inline constexpr std::uint8_t kSubBattleDungeonTimeoutWarnZocl = 16;
inline constexpr std::uint8_t kSubBattleDungeonMissionSyncZocl = 17;
inline constexpr std::uint8_t kSubBattleDungeonSystemMsgZocl = 18;
inline constexpr std::uint8_t kSubBattleDungeonMissionParamZocl = 19;
inline constexpr std::uint8_t kSubBattleDungeonGateIdleStubZocl = 101;
inline constexpr std::uint8_t kSubBattleDungeonGateClosedZocl = 102;
inline constexpr std::uint8_t kSubBattleDungeonGateDestroyZocl = 103;
inline constexpr std::uint8_t kSubBattleDungeonGateOpenZocl = 104;
inline constexpr std::uint8_t kSubBattleDungeonOpenGateReq = 201;
inline constexpr std::uint8_t kSubBattleDungeonOpenGateRes = 202;
inline constexpr std::uint8_t kSubBattleDungeonEnterReq = 203;
inline constexpr std::uint8_t kSubBattleDungeonEnterRes = 204;
inline constexpr std::uint8_t kSubBattleDungeonExitRes = 208;
inline constexpr std::uint8_t kSubBattleDungeonLootZocl = 212;

#pragma pack(push, 1)

// Party [16, x]
struct PartyApplyReqClzo
{
    std::uint16_t bossIndex{};
};
static_assert(sizeof(PartyApplyReqClzo) == 2);

struct PartyApplyQuestionZocl
{
    std::uint16_t applicantIndex{};
    std::uint32_t applicantSerial{};
};
static_assert(sizeof(PartyApplyQuestionZocl) == 6);

struct PartyApplyAcceptReqClzo
{
    std::uint16_t applicantIndex{};
    std::uint32_t applicantSerial{};
};
static_assert(sizeof(PartyApplyAcceptReqClzo) == 6);

struct PartyMemberEntryWire
{
    std::uint16_t index{};
    std::uint32_t serial{};
    char name[17]{};
};
static_assert(sizeof(PartyMemberEntryWire) == 23);

struct PartyJoinerListHeaderZocl
{
    std::uint8_t lootMode{};
    std::uint8_t listNum{};
};
static_assert(sizeof(PartyJoinerListHeaderZocl) == 2);

struct PartyMemberJoinZocl
{
    std::uint32_t serial{};
    char name[17]{};
    std::uint8_t lootMode{};
    std::uint16_t index{};
};
static_assert(sizeof(PartyMemberJoinZocl) == 24);

struct PartyMemberLeaveZocl
{
    std::uint32_t serial{};
    std::uint8_t isDisconnect{};
};
static_assert(sizeof(PartyMemberLeaveZocl) == 5);

struct PartyMemberBuffEntryWire
{
    std::uint16_t packedEffect{};
    std::uint8_t level{};
};
static_assert(sizeof(PartyMemberBuffEntryWire) == 3);

struct PartyMemberVitalZocl
{
    std::uint32_t serial{};
    std::uint16_t scaled10000{};
};
static_assert(sizeof(PartyMemberVitalZocl) == 6);

struct PartyMemberLevelZocl
{
    std::uint32_t serial{};
    std::uint8_t level{};
};
static_assert(sizeof(PartyMemberLevelZocl) == 5);

struct PartyMemberPosZocl
{
    std::uint32_t serial{};
    std::uint8_t mapCode{};
    std::int16_t posX{};
    std::int16_t posZ{};
};
static_assert(sizeof(PartyMemberPosZocl) == 9);

struct PartyMemberBuffZocl
{
    std::uint32_t serial{};
    std::uint8_t removeFlag{};
    std::uint16_t packedEffect{};
    std::uint8_t level{};
};
static_assert(sizeof(PartyMemberBuffZocl) == 8);

struct PartyMemberLootItemZocl
{
    std::uint32_t looterSerial{};
    std::uint8_t tableCode{};
    std::uint16_t itemIndex{};
    std::uint8_t amount{};
};
static_assert(sizeof(PartyMemberLootItemZocl) == 8);

struct PartyRemoteInviteReqClzo
{
    char targetName[17]{};
};
static_assert(sizeof(PartyRemoteInviteReqClzo) == 17);

struct PartyRemoteInviteQuestionZocl
{
    std::uint16_t bossIndex{};
    std::uint32_t bossSerial{};
    char bossName[17]{};
};
static_assert(sizeof(PartyRemoteInviteQuestionZocl) == 23);

struct PartyRemoteInviteAnswerReqClzo
{
    std::uint8_t accept{};
    std::uint16_t bossIndex{};
    std::uint32_t bossSerial{};
};
static_assert(sizeof(PartyRemoteInviteAnswerReqClzo) == 7);

// HSKQuest / ChipWar [25, x]
struct HolyChipHpExtZocl
{
    std::uint8_t reserved[7]{};
    std::uint16_t chipHp{};
};
static_assert(sizeof(HolyChipHpExtZocl) == 9);

struct HolyWarEndZocl
{
    std::uint8_t reserved[7]{};
    std::uint8_t winRace{};
    std::uint8_t endFlag{};
    std::uint8_t keeperState{};
};
static_assert(sizeof(HolyWarEndZocl) == 10);

struct HolyWarStartZocl
{
    std::uint8_t mode{};
    std::uint32_t chipStateParam{};
    std::uint16_t chipHp{};
    std::uint8_t questStep{};
};
static_assert(sizeof(HolyWarStartZocl) == 8);

struct HolyChipBreakZocl
{
    std::uint8_t winRace{};
    std::uint8_t breakerRace{};
    std::uint8_t pad{};
    char breakerName[17]{};
    std::uint32_t guildOrChipId{};
    std::uint32_t breakerSerial{};
};
static_assert(sizeof(HolyChipBreakZocl) == 28);

struct HolyChipStateZocl
{
    std::uint32_t chipStateParam{};
    std::uint16_t chipHp{};
    std::uint8_t questStep{};
};
static_assert(sizeof(HolyChipStateZocl) == 7);

struct HolyDeliverResultZocl
{
    std::uint8_t reserved{};
    std::uint8_t delivered{};
};
static_assert(sizeof(HolyDeliverResultZocl) == 2);

struct HolyKeeperHpZocl
{
    std::uint32_t keeperSerial{};
    std::uint8_t state{};
    std::uint16_t hpRate10k{};
};
static_assert(sizeof(HolyKeeperHpZocl) == 7);

struct HolyMineControlZocl
{
    std::uint32_t reserved{};
    std::uint8_t controlRace{};
};
static_assert(sizeof(HolyMineControlZocl) == 5);

struct HolyTimerZocl
{
    std::uint16_t remainSec{};
    std::uint8_t popupFlag{};
};
static_assert(sizeof(HolyTimerZocl) == 3);

struct HolyChipHolderZocl
{
    std::uint8_t mode{};
    std::uint8_t race{};
    char holderName[17]{};
};
static_assert(sizeof(HolyChipHolderZocl) == 19);

struct HolyWarHudStateZocl
{
    std::uint8_t attackRace{};
    std::uint8_t defendRace{};
};
static_assert(sizeof(HolyWarHudStateZocl) == 2);

struct HolyMineWarpReqClzo
{
    std::uint8_t pad{};
};
static_assert(sizeof(HolyMineWarpReqClzo) == 1);

struct HolyMineWarpResZocl
{
    std::uint8_t result{};
    std::uint8_t mapCode{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(HolyMineWarpResZocl) == 8);

struct HolyRewardNoticeZocl
{
    std::uint8_t mode{};
    std::uint32_t value{};
};
static_assert(sizeof(HolyRewardNoticeZocl) == 5);

// BattleDungeon [35, x]
struct BattleDungeonMemberAddZocl
{
    std::uint32_t memberSerial{};
    char name[17]{};
};
static_assert(sizeof(BattleDungeonMemberAddZocl) == 21);

struct BattleDungeonMissionInfoZocl
{
    char missionCode[17]{};
    std::uint32_t goalCode{};
    std::uint32_t limitSec{};
    double bonusOrExp{};
    std::uint32_t param1{};
    std::uint32_t param2{};
};
static_assert(sizeof(BattleDungeonMissionInfoZocl) == 41);

struct BattleDungeonKillCountZocl
{
    std::uint8_t targetSlot{};
    std::uint16_t killCount{};
};
static_assert(sizeof(BattleDungeonKillCountZocl) == 3);

struct BattleDungeonMissionStartHeaderZocl
{
    char missionCode[17]{};
    std::uint32_t limitSec{};
    std::uint8_t clearCondition{};
    std::uint8_t objectiveCount{};
};
static_assert(sizeof(BattleDungeonMissionStartHeaderZocl) == 23);

struct BattleDungeonObjectiveStartWire
{
    std::uint8_t actType{};
    std::uint8_t reqSub{};
    std::uint16_t targetIndex{};
    std::int16_t targetCount{};
    char descCode[17]{};
    std::uint8_t isAllPass{};
};
static_assert(sizeof(BattleDungeonObjectiveStartWire) == 24);

struct BattleDungeonMissionSyncHeaderZocl
{
    char missionCode[17]{};
    std::uint32_t limitSec{};
    std::uint32_t elapsedSec{};
    std::uint8_t clearCondition{};
    std::uint8_t objectiveCount{};
};
static_assert(sizeof(BattleDungeonMissionSyncHeaderZocl) == 27);

struct BattleDungeonObjectiveSyncWire
{
    std::uint8_t actType{};
    std::uint8_t reqSub{};
    std::uint16_t targetIndex{};
    std::int16_t targetCount{};
    char descCode[17]{};
    std::uint8_t completeFlag{};
    std::uint16_t progressCount{};
    std::uint8_t isAllPass{};
};
static_assert(sizeof(BattleDungeonObjectiveSyncWire) == 27);

struct BattleDungeonGateDestroyExtZocl
{
    std::uint16_t pad{};
    std::uint32_t gateSerial{};
};
static_assert(sizeof(BattleDungeonGateDestroyExtZocl) == 6);

struct BattleDungeonGateOpenExtZocl
{
    std::uint16_t pad{};
    std::uint16_t gateIndex{};
    std::uint32_t gateSerial{};
};
static_assert(sizeof(BattleDungeonGateOpenExtZocl) == 8);

struct BattleDungeonOpenGateReqClzo
{
    std::uint32_t keyItemSerial{};
};
static_assert(sizeof(BattleDungeonOpenGateReqClzo) == 4);

struct BattleDungeonOpenGateResZocl
{
    std::uint8_t errCode{};
    std::uint16_t gateIndex{};
    std::uint32_t gateSerial{};
};
static_assert(sizeof(BattleDungeonOpenGateResZocl) == 7);

struct BattleDungeonEnterReqClzo
{
    std::uint16_t gateIndex{};
    std::uint32_t gateSerial{};
};
static_assert(sizeof(BattleDungeonEnterReqClzo) == 6);

struct BattleDungeonEnterResZocl
{
    std::uint8_t errCode{};
    std::uint32_t reserved{};
    std::uint8_t mapCode{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(BattleDungeonEnterResZocl) == 12);

struct BattleDungeonExitResZocl
{
    std::uint8_t errCode{};
    std::uint16_t mapCode{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(BattleDungeonExitResZocl) == 9);

struct BattleDungeonLootZocl
{
    std::uint32_t hasItem{};
    std::uint32_t looterSerial{};
    std::uint8_t tableCode{};
    std::uint16_t itemIndex{};
};
static_assert(sizeof(BattleDungeonLootZocl) == 11);

#pragma pack(pop)
} // namespace synaptix::net::wire
