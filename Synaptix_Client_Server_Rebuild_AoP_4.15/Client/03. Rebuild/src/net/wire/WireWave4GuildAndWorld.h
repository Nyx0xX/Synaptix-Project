#pragma once

#include "net/wire/WireCombat.h"
#include "net/wire/WireCore.h"
#include "net/wire/WireSocial.h"

#include <cstdint>

namespace synaptix::net::wire
{
// ===========================================================================
// Wave-4 Position [4, x] (`CNetMsgProcessor_Position`, `sub_59E130`)
// Note: kTypeMove (4) and kSubPlayerMove..kSubTrapFixPos (1..5,9,11,15,16,19..22,26..29,125)
//       are defined in WireCore.h.
// ===========================================================================
inline constexpr std::uint8_t kSubAnimusFixPos = 24;
inline constexpr std::uint8_t kSubPlayerStateFlag1Zocl = 25;
inline constexpr std::uint8_t kSubBreakStopZocl = 30;
inline constexpr std::uint8_t kSubMoveTypeChangeReq = 31;
inline constexpr std::uint8_t kSubPositionActionAReq = 32;
inline constexpr std::uint8_t kSubPositionActionBReq = 33;
inline constexpr std::uint8_t kSubLocalPlayerStateZocl = 34;
inline constexpr std::uint8_t kSubTowerStateZocl = 35;
inline constexpr std::uint8_t kSubPositionTargetQueryReq = 39;
inline constexpr std::uint8_t kSubPositionFollowNoticeZocl = 40;
inline constexpr std::uint8_t kSubPlayerStateFlag2Zocl = 41;
inline constexpr std::uint8_t kSubLimitMapExitReq = 42;
inline constexpr std::uint8_t kSubLimitMapWarpZocl = 43;
inline constexpr std::uint8_t kSubHolyStoneFixPos = 166;
inline constexpr std::uint8_t kSubStaticKeeperFixPos = 167;
inline constexpr std::uint8_t kSubGuardTowerFixPos = 168;
inline constexpr std::uint8_t kSubMineGateBoxFixPos = 170;
inline constexpr std::uint8_t kSubBattleTrapFixPos = 171;
inline constexpr std::uint8_t kSubBattleGateOpenZocl = 172;
inline constexpr std::uint8_t kSubBattleGateBarrierZocl = 173;
inline constexpr std::uint8_t kSubBattleGateVfxZocl = 174;
inline constexpr std::uint8_t kSubBattleGateSideZocl = 175;
inline constexpr std::uint8_t kSubKeeperMoveZocl = 177;
inline constexpr std::uint8_t kSubSpecialObjFixPos = 180;

// ===========================================================================
// Wave-4 Event C2S [11, x] (`CNetMsgProcessor_Event`, `sub_584170`)
// Note: kTypeEffect (11) is in WireCore.h; kSubEventClassRefineReq (6) &
//       kSubEventSelectRewardReq (33) are in WireCombat.h.
//       All Event S2C [11,5..37,151..154] are handled in DecodeWorldEffectPacket.
// ===========================================================================
inline constexpr std::uint8_t kSubEventClassInitConfirmReq = 24;
inline constexpr std::uint8_t kSubEventClassInitCheckReq = 26;
inline constexpr std::uint8_t kSubEventPvpResetReq = 28;

// ===========================================================================
// Wave-4 Guild [27, 41..126] (`CNetMsgProcessor_Guild`, `sub_58C6F0`)
// Note: kTypeGuild (27) is in WireCore.h; kSubGuildEstablishReq..kSubGuildCommitteeZocl
//       (1..9,16..18,25,31,32,34,37,39,40,49) are in WireSocial.h.
// ===========================================================================
inline constexpr std::uint8_t kSubGuildMoneyIoHistoryZocl = 41;
inline constexpr std::uint8_t kSubGuildDissolvedZocl = 42;
inline constexpr std::uint8_t kSubGuildOnlineListZocl = 43;
inline constexpr std::uint8_t kSubGuildMemberLoginZocl = 44;
inline constexpr std::uint8_t kSubGuildMemberLogoutZocl = 45;
inline constexpr std::uint8_t kSubGuildMemberMapChangeZocl = 46;
inline constexpr std::uint8_t kSubGuildBattleInfoReq = 47;
inline constexpr std::uint8_t kSubGuildBattleStub48Zocl = 48;
inline constexpr std::uint8_t kSubGuildBattleChallengeReq = 50;
inline constexpr std::uint8_t kSubGuildBattleRankCacheZocl = 51;
inline constexpr std::uint8_t kSubGuildBattleRankBoardZocl = 52;
inline constexpr std::uint8_t kSubGuildBattleChallengeAckZocl = 53;
inline constexpr std::uint8_t kSubGuildBattleReplyResultZocl = 54;
inline constexpr std::uint8_t kSubGuildBattleChallengeAskZocl = 55;
inline constexpr std::uint8_t kSubGuildBattleCancelReq = 56;
inline constexpr std::uint8_t kSubGuildBattleCancelResZocl = 57;
inline constexpr std::uint8_t kSubGuildBattleReplyReq = 58;
inline constexpr std::uint8_t kSubGuildBattleSchedCacheZocl = 59;
inline constexpr std::uint8_t kSubGuildBattleSchedEmptyZocl = 60;
inline constexpr std::uint8_t kSubGuildBattleSchedBoardZocl = 61;
inline constexpr std::uint8_t kSubGuildBattleReadyReq = 62;
inline constexpr std::uint8_t kSubGuildBattleReadyNoticeZocl = 63;
inline constexpr std::uint8_t kSubGuildBattleScoreboardZocl = 64;
inline constexpr std::uint8_t kSubGuildBattleStateByteZocl = 65;
inline constexpr std::uint8_t kSubGuildBattlePlayerStateZocl = 66;
inline constexpr std::uint8_t kSubGuildBattleStub67Zocl = 67;
inline constexpr std::uint8_t kSubGuildBattleStartZocl = 68;
inline constexpr std::uint8_t kSubGuildBattleGateVfxZocl = 69;
inline constexpr std::uint8_t kSubGuildBattleActionAReq = 70;
inline constexpr std::uint8_t kSubGuildBattleScoreGoalReq = 71;
inline constexpr std::uint8_t kSubGuildBattleGoalCaptureZocl = 72;
inline constexpr std::uint8_t kSubGuildBattleActionBReq = 73;
inline constexpr std::uint8_t kSubGuildBattleGoalScoreZocl = 74;
inline constexpr std::uint8_t kSubGuildBattleScoreTickZocl = 75;
inline constexpr std::uint8_t kSubGuildBattleWinZocl = 76;
inline constexpr std::uint8_t kSubGuildBattleLoseZocl = 77;
inline constexpr std::uint8_t kSubGuildBattleDrawZocl = 78;
inline constexpr std::uint8_t kSubGuildBattleRewardZocl = 79;
inline constexpr std::uint8_t kSubGuildBattleAllyIconAddZocl = 80;
inline constexpr std::uint8_t kSubGuildBattleAllyIconDelZocl = 81;
inline constexpr std::uint8_t kSubGuildBattlePlayerIconAddZocl = 82;
inline constexpr std::uint8_t kSubGuildBattlePlayerIconDelZocl = 83;
inline constexpr std::uint8_t kSubGuildBattleRejoinZocl = 84;
inline constexpr std::uint8_t kSubGuildBattleWarn60sZocl = 85;
inline constexpr std::uint8_t kSubGuildBattleEffectZocl = 86;
inline constexpr std::uint8_t kSubGuildBattleClearSideZocl = 87;
inline constexpr std::uint8_t kSubGuildBattleGlobalBroadcastAZocl = 88;
inline constexpr std::uint8_t kSubGuildBattleGlobalBroadcastBZocl = 89;
inline constexpr std::uint8_t kSubGuildBattleCacheResetZocl = 90;
inline constexpr std::uint8_t kSubGuildBattleEndPostZocl = 91;
inline constexpr std::uint8_t kSubGuildNoticeAZocl = 92;
inline constexpr std::uint8_t kSubGuildNoticeBZocl = 93;
inline constexpr std::uint8_t kSubGuildRoomFlagZocl = 100;
inline constexpr std::uint8_t kSubGuildRoomRentReq = 102;
inline constexpr std::uint8_t kSubGuildRoomRentResZocl = 103;
inline constexpr std::uint8_t kSubGuildRoomEnterReq = 104;
inline constexpr std::uint8_t kSubGuildRoomEnterResZocl = 105;
inline constexpr std::uint8_t kSubGuildRoomExitResZocl = 107;
inline constexpr std::uint8_t kSubGuildRoomStateZocl = 110;
inline constexpr std::uint8_t kSubGuildElectionListAZocl = 112;
inline constexpr std::uint8_t kSubGuildElectionSlateReq = 113;
inline constexpr std::uint8_t kSubGuildElectionSlateResZocl = 114;
inline constexpr std::uint8_t kSubGuildElectionQueryReq = 115;
inline constexpr std::uint8_t kSubGuildElectionStatusZocl = 116;
inline constexpr std::uint8_t kSubGuildElectionVoteResZocl = 117;
inline constexpr std::uint8_t kSubGuildElectionListBZocl = 119;
inline constexpr std::uint8_t kSubGuildElectionTimerZocl = 120;
inline constexpr std::uint8_t kSubGuildDisbandNotifyZocl = 121;
inline constexpr std::uint8_t kSubGuildMemberGradeZocl = 122;
inline constexpr std::uint8_t kSubGuildManageCommandReq = 123;
inline constexpr std::uint8_t kSubGuildManageCommandResZocl = 124;
inline constexpr std::uint8_t kSubGuildAllianceVoteResZocl = 125;
inline constexpr std::uint8_t kSubGuildGovernanceFlagZocl = 126;

#pragma pack(push, 1)

// ---------------------------------------------------------------------------
// Position [4, x] Wire Structs
// ---------------------------------------------------------------------------
struct AnimusFixPositionZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t cur[3]{};
    std::int16_t tar[2]{};
    std::uint8_t level{};
    std::uint16_t hp{};
    std::uint32_t masterSerial{};
    float speed{};
};
static_assert(sizeof(AnimusFixPositionZocl) == 29);

struct PlayerStateFlagZocl
{
    std::uint32_t serial{};
    std::uint64_t stateFlag{};
};
static_assert(sizeof(PlayerStateFlagZocl) == 12);

struct BreakStopZocl
{
    std::uint8_t objId{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(BreakStopZocl) == 11);

struct MoveTypeChangeReqClzo
{
    std::uint8_t moveType{};
};
static_assert(sizeof(MoveTypeChangeReqClzo) == 1);

struct PositionParamReqClzo
{
    std::uint32_t param{};
};
static_assert(sizeof(PositionParamReqClzo) == 4);

struct LimitMapExitReqClzo
{
    std::uint8_t pad{};
};
static_assert(sizeof(LimitMapExitReqClzo) == 1);

struct TowerStateZocl
{
    std::uint32_t towerSerial{};
    std::uint8_t state{};
};
static_assert(sizeof(TowerStateZocl) == 5);

struct LimitMapWarpZocl
{
    std::uint8_t errCode{};
    std::uint8_t mapCode{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(LimitMapWarpZocl) == 8);

struct HolyStoneFixPosZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
    std::uint8_t raceCode{};
    std::uint8_t state{};
    std::uint8_t hpByte{};
    std::uint32_t ownerId{};
};
static_assert(sizeof(HolyStoneFixPosZocl) == 21);

struct StaticKeeperFixPosZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(StaticKeeperFixPosZocl) == 14);

struct GuardTowerFixPosZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
    std::uint16_t buildSec{};
    std::uint32_t masterSerial{};
    std::uint8_t state{};
    std::uint8_t raceCode{};
};
static_assert(sizeof(GuardTowerFixPosZocl) == 22);

struct MineGateBoxFixPosZocl
{
    std::uint16_t recIndex{};
    std::uint32_t serial{};
    std::uint32_t ownerSerial{};
    char name[17]{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(MineGateBoxFixPosZocl) == 33);

struct BattleTrapFixPosZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(BattleTrapFixPosZocl) == 14);

struct BattleGateBarrierZocl
{
    std::uint32_t gateIdx{};
    std::uint8_t active{};
};
static_assert(sizeof(BattleGateBarrierZocl) == 5);

struct BattleGateVfxZocl
{
    std::uint32_t gateIdx{};
};
static_assert(sizeof(BattleGateVfxZocl) == 4);

struct BattleGateSideZocl
{
    std::uint32_t gateIdx{};
    std::uint8_t side{};
};
static_assert(sizeof(BattleGateSideZocl) == 5);

struct KeeperMoveZocl
{
    std::uint32_t serial{};
    std::int16_t cur[3]{};
    std::int16_t tar[2]{};
};
static_assert(sizeof(KeeperMoveZocl) == 14);

struct SpecialObjFixPosZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t hp{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(SpecialObjFixPosZocl) == 16);

// ---------------------------------------------------------------------------
// Event C2S [11, 24/26/28] Wire Structs
// ---------------------------------------------------------------------------
struct EventClassInitConfirmReqClzo
{
    std::uint8_t baseClassIdx{};
};
static_assert(sizeof(EventClassInitConfirmReqClzo) == 1);

struct EventPadReqClzo
{
    std::uint8_t pad{};
};
static_assert(sizeof(EventPadReqClzo) == 1);

// ---------------------------------------------------------------------------
// Guild [27, 41..126] Wire Structs
// ---------------------------------------------------------------------------
struct GuildMoneyIoHistoryHeaderZocl
{
    std::uint16_t reserved{};
    std::uint8_t count{};
};
static_assert(sizeof(GuildMoneyIoHistoryHeaderZocl) == 3);

struct GuildMoneyIoHistoryTailWire
{
    double deltaDalant{};
    double deltaGold{};
    double balDalant{};
    double balGold{};
    std::uint32_t timestamp{};
};
static_assert(sizeof(GuildMoneyIoHistoryTailWire) == 36);

struct GuildOnlineListHeaderZocl
{
    std::uint16_t reserved{};
    std::uint8_t count{};
};
static_assert(sizeof(GuildOnlineListHeaderZocl) == 3);

struct GuildOnlineMemberWire
{
    std::uint32_t serial{};
    std::uint8_t mapIdx{};
    std::uint8_t pad{};
    std::uint8_t classIdx{};
};
static_assert(sizeof(GuildOnlineMemberWire) == 7);

struct GuildBattleInfoReqClzo
{
    std::uint8_t mode{};
    std::uint32_t param{};
};
static_assert(sizeof(GuildBattleInfoReqClzo) == 5);

struct GuildBattleChallengeReqClzo
{
    std::uint32_t targetGuildSerial{};
    std::uint8_t mapIdx{};
    std::uint8_t option{};
};
static_assert(sizeof(GuildBattleChallengeReqClzo) == 6);

struct GuildBattleCancelReqClzo
{
    std::uint8_t pad{};
};
static_assert(sizeof(GuildBattleCancelReqClzo) == 1);

struct GuildBattleReplyReqClzo
{
    std::uint32_t challengerGuildSerial{};
    std::uint8_t accept{};
    std::uint8_t option{};
};
static_assert(sizeof(GuildBattleReplyReqClzo) == 6);

struct GuildBattleReadyReqClzo
{
    std::uint8_t pad{};
};
static_assert(sizeof(GuildBattleReadyReqClzo) == 1);

struct GuildBattleActionReqClzo
{
    std::uint32_t targetOrGoalId{};
};
static_assert(sizeof(GuildBattleActionReqClzo) == 4);

struct GuildBattleScoreGoalReqClzo
{
    std::uint16_t goalIdx{};
    std::uint32_t param{};
};
static_assert(sizeof(GuildBattleScoreGoalReqClzo) == 6);

struct GuildBattleRankEntryWire
{
    std::uint32_t rank{};
    std::uint8_t grade{};
    char guildName[17]{};
    std::uint32_t win{};
    std::uint32_t lose{};
    std::uint32_t draw{};
    std::uint32_t points{};
};
static_assert(sizeof(GuildBattleRankEntryWire) == 38);

struct GuildBattleRankBoardZocl
{
    std::uint32_t version{};
    std::uint8_t tab{};
    std::uint8_t page{};
    std::uint8_t maxPage{};
    std::uint8_t hasSelf{};
    std::uint8_t count{};
    GuildBattleRankEntryWire entries[10]{};
    GuildBattleRankEntryWire selfEntry{};
};
static_assert(sizeof(GuildBattleRankBoardZocl) == 427);

struct GuildBattleErrNameZocl
{
    std::uint8_t errCode{};
    char guildName[17]{};
};
static_assert(sizeof(GuildBattleErrNameZocl) == 18);

struct GuildBattleAskZocl
{
    char guildName[17]{};
};
static_assert(sizeof(GuildBattleAskZocl) == 17);

struct GuildBattleSchedEmptyZocl
{
    std::uint8_t param0{};
    std::uint8_t param1{};
    std::uint8_t tab{};
};
static_assert(sizeof(GuildBattleSchedEmptyZocl) == 3);

struct GuildBattleSchedEntryWire
{
    char guildA[17]{};
    std::uint8_t sideFlag{};
    char guildB[17]{};
    std::uint8_t meta[5]{};
};
static_assert(sizeof(GuildBattleSchedEntryWire) == 40);

struct GuildBattleSchedBoardZocl
{
    std::uint32_t version{};
    std::uint8_t param4{};
    std::uint8_t param5{};
    std::uint8_t tab{};
    std::uint8_t page{};
    std::uint8_t maxPage{};
    std::uint8_t hasSelf{};
    std::uint8_t count{};
    GuildBattleSchedEntryWire entries[4]{};
    GuildBattleSchedEntryWire selfEntry{};
};
static_assert(sizeof(GuildBattleSchedBoardZocl) == 211);

struct GuildBattleScoreboardZocl
{
    char guildA[17]{};
    char guildB[17]{};
    std::uint32_t scoreA{};
    std::uint32_t scoreB{};
    std::uint32_t killA{};
    std::uint32_t killB{};
    std::uint8_t time[3]{};
};
static_assert(sizeof(GuildBattleScoreboardZocl) == 53);

struct GuildBattleStartZocl
{
    std::uint8_t side{};
    std::uint32_t scoreA{};
    std::uint32_t scoreB{};
    std::uint32_t killA{};
    std::uint32_t killB{};
    std::uint8_t time[3]{};
    std::uint32_t goalA{};
    std::uint32_t goalB{};
    std::uint32_t subGoals[3]{};
};
static_assert(sizeof(GuildBattleStartZocl) == 40);

struct GuildBattleGoalCaptureZocl
{
    std::uint8_t errCode{};
    char guildName[17]{};
    char playerName[17]{};
    std::uint32_t goalSerial{};
    std::uint8_t stateFlag{};
};
static_assert(sizeof(GuildBattleGoalCaptureZocl) == 40);

struct GuildBattleGoalScoreZocl
{
    std::uint8_t errCode{};
    char guildName[17]{};
    std::uint32_t playerSerial{};
    char playerName[17]{};
    std::uint32_t scoreA{};
    std::uint32_t scoreB{};
    std::uint32_t killA{};
    std::uint32_t killB{};
    std::uint8_t time[3]{};
};
static_assert(sizeof(GuildBattleGoalScoreZocl) == 58);

struct GuildBattleScoreTickZocl
{
    std::uint32_t scoreA{};
    std::uint32_t scoreB{};
    std::uint8_t time[3]{};
};
static_assert(sizeof(GuildBattleScoreTickZocl) == 11);

struct GuildBattleResultNamesZocl
{
    char guildA[17]{};
    char guildB[17]{};
};
static_assert(sizeof(GuildBattleResultNamesZocl) == 34);

struct GuildBattleRewardZocl
{
    std::uint8_t winSide{};
    double reward{};
};
static_assert(sizeof(GuildBattleRewardZocl) == 9);

struct GuildBattleMinimapIconZocl
{
    std::int16_t x{};
    std::int16_t z{};
    std::uint8_t side{};
    std::uint32_t serial{};
};
static_assert(sizeof(GuildBattleMinimapIconZocl) == 9);

struct GuildBattleEffectZocl
{
    std::uint8_t pad{};
    std::uint32_t serial{};
};
static_assert(sizeof(GuildBattleEffectZocl) == 5);

struct GuildBattleGlobalBroadcastZocl
{
    std::uint8_t code{};
    char guild1[17]{};
    char guild2[17]{};
};
static_assert(sizeof(GuildBattleGlobalBroadcastZocl) == 35);

struct GuildBattleCacheResetZocl
{
    std::uint8_t mode{};
    std::uint32_t version{};
};
static_assert(sizeof(GuildBattleCacheResetZocl) == 5);

struct GuildRoomFlagZocl
{
    std::uint32_t guildSerial{};
    std::uint8_t flag{};
};
static_assert(sizeof(GuildRoomFlagZocl) == 5);

struct GuildRoomRentReqClzo
{
    std::uint32_t roomId{};
    std::uint8_t roomType{};
};
static_assert(sizeof(GuildRoomRentReqClzo) == 5);

struct GuildRoomRentResZocl
{
    std::uint8_t result{};
    std::uint8_t pad{};
    std::uint8_t state{};
};
static_assert(sizeof(GuildRoomRentResZocl) == 3);

struct GuildRoomEnterReqClzo
{
    std::uint32_t roomId{};
};
static_assert(sizeof(GuildRoomEnterReqClzo) == 4);

struct GuildRoomEnterResZocl
{
    std::uint8_t result{};
    std::uint8_t pad1{};
    std::uint8_t mapIdx{};
    std::uint16_t pad3{};
    std::int16_t pos[3]{};
    std::uint32_t remainSec{};
};
static_assert(sizeof(GuildRoomEnterResZocl) == 15);

struct GuildRoomExitResZocl
{
    std::uint8_t result{};
    std::uint8_t mapIdx{};
    std::uint16_t pad2{};
    std::int16_t pos[3]{};
    std::uint8_t pad10{};
};
static_assert(sizeof(GuildRoomExitResZocl) == 11);

struct GuildElectionSlateEntryWire
{
    char name[17]{};
    std::uint8_t rank{};
};
static_assert(sizeof(GuildElectionSlateEntryWire) == 18);

struct GuildElectionSlateReqClzo
{
    std::uint8_t count{};
    GuildElectionSlateEntryWire entries[5]{};
};
static_assert(sizeof(GuildElectionSlateReqClzo) == 91);

struct GuildElectionQueryReqClzo
{
    std::uint8_t page{};
};
static_assert(sizeof(GuildElectionQueryReqClzo) == 1);

struct GuildElectionListHeaderZocl
{
    std::uint8_t count{};
    std::uint8_t pad[5]{};
};
static_assert(sizeof(GuildElectionListHeaderZocl) == 6);

struct GuildElectionListEntryWire
{
    std::uint32_t guildSerial{};
    std::uint32_t param{};
    char guildName[17]{};
    char masterName[17]{};
    std::uint8_t rankOrFlag{};
    std::uint8_t pad[4]{};
};
static_assert(sizeof(GuildElectionListEntryWire) == 47);

struct GuildElectionStatusHeaderZocl
{
    std::uint8_t state0{};
    std::uint8_t state1{};
    std::uint8_t count{};
};
static_assert(sizeof(GuildElectionStatusHeaderZocl) == 3);

struct GuildElectionStatusEntryWire
{
    std::uint8_t rankOrIdx{};
    char nameA[17]{};
    char nameB[17]{};
};
static_assert(sizeof(GuildElectionStatusEntryWire) == 35);

struct GuildElectionTimerZocl
{
    std::uint8_t mode{};
    std::uint8_t pad{};
    std::uint8_t param2{};
    std::uint8_t param3{};
    std::uint8_t param4{};
    std::uint8_t param5{};
};
static_assert(sizeof(GuildElectionTimerZocl) == 6);

struct GuildMemberGradeZocl
{
    std::uint8_t grade{};
    std::uint32_t playerSerial{};
};
static_assert(sizeof(GuildMemberGradeZocl) == 5);

struct GuildManageCommandReqClzo
{
    std::uint8_t opCode{};
    std::uint32_t params[4]{};
};
static_assert(sizeof(GuildManageCommandReqClzo) == 17);

struct GuildAllianceVoteResZocl
{
    std::uint8_t errCode{};
    char guildName[17]{};
};
static_assert(sizeof(GuildAllianceVoteResZocl) == 18);

#pragma pack(pop)
} // namespace synaptix::net::wire
