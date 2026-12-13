#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "net/wire/WireWave4GuildAndWorld.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::net
{
// ===========================================================================
// Position [4, x] Wave-4 Event
// ===========================================================================
struct PositionWave4Event
{
    enum class Action : std::uint8_t
    {
        AnimusFixPos = 0,
        PlayerStateFlag1,
        BreakStop,
        LocalPlayerState,
        TowerState,
        FollowNotice,
        PlayerStateFlag2,
        LimitMapWarp,
        HolyStoneFixPos,
        StaticKeeperFixPos,
        GuardTowerFixPos,
        MineGateBoxFixPos,
        TrapFixPos,
        BattleGateOpen,
        BattleGateBarrier,
        BattleGateVfx,
        BattleGateSide,
        KeeperMove,
        SpecialObjFixPos,
    };

    Action action = Action::AnimusFixPos;
    std::uint8_t subType = 0;
    std::uint8_t objId = 0;
    std::uint8_t errOrState = 0;
    std::uint8_t mapOrRace = 0;
    std::uint8_t levelOrSide = 0;
    std::uint8_t hpByte = 0;
    bool active = false;
    std::uint16_t recIndex = 0;
    std::uint16_t netIndex = 0;
    std::uint16_t hpOrBuildSec = 0;
    std::uint32_t serial = 0;
    std::uint32_t ownerOrMasterSerial = 0;
    std::uint64_t stateFlag = 0;
    float speed = 0.0f;
    core::Vec3 position{};
    float targetX = 0.0f;
    float targetZ = 0.0f;
    bool hasTarget = false;
    std::string name;
};

// ===========================================================================
// Guild [27, 41..126] Wave-4 Sub-Structs & Event
// ===========================================================================
struct GuildMoneyIoHistoryEntry
{
    std::string actorName;
    double deltaDalant = 0.0;
    double deltaGold = 0.0;
    double balanceDalant = 0.0;
    double balanceGold = 0.0;
    std::uint32_t timestamp = 0;
};

struct GuildOnlineMemberEntry
{
    std::uint32_t serial = 0;
    std::uint8_t mapIndex = 0;
    std::uint8_t classType = 0;
};

struct GuildBattleRosterMember
{
    std::string name;
    std::uint8_t level = 0;
    std::uint8_t classType = 0;
    std::uint32_t serial = 0;
};

struct GuildBattleRankEntry
{
    std::uint32_t rank = 0;
    std::uint8_t grade = 0;
    std::string guildName;
    std::uint32_t win = 0;
    std::uint32_t lose = 0;
    std::uint32_t draw = 0;
    std::uint32_t points = 0;
};

struct GuildBattleScheduleEntry
{
    std::string guildA;
    std::uint8_t sideFlag = 0;
    std::string guildB;
    std::array<std::uint8_t, 5> meta{};
};

struct GuildElectionSlateEntry
{
    std::string name;
    std::uint8_t rank = 0;
};

struct GuildElectionCandidateEntry
{
    std::uint32_t guildSerial = 0;
    std::uint32_t param = 0;
    std::string guildName;
    std::string masterName;
    std::uint8_t rankOrFlag = 0;
};

struct GuildElectionStatusEntry
{
    std::uint8_t rankOrIndex = 0;
    std::string nameA;
    std::string nameB;
};

struct GuildWave4Event
{
    enum class Action : std::uint8_t
    {
        MoneyIoHistory = 0,
        Dissolved,
        OnlineMemberList,
        MemberLogin,
        MemberLogout,
        MemberMapChange,
        BattleStub48,
        BattleRoster,
        BattleRankCacheHit,
        BattleRankBoard,
        BattleChallengeAck,
        BattleReplyResult,
        BattleChallengeAsk,
        BattleCancelResult,
        BattleScheduleCacheHit,
        BattleScheduleEmpty,
        BattleScheduleBoard,
        BattleReadyNotice,
        BattleScoreboard,
        BattleStateByte,
        BattlePlayerState,
        BattleStub67,
        BattleStart,
        BattleGateVfx,
        BattleGoalCapture,
        BattleGoalScore,
        BattleScoreTick,
        BattleWin,
        BattleLose,
        BattleDraw,
        BattleReward,
        BattleAllyIconAdd,
        BattleAllyIconRemove,
        BattlePlayerIconAdd,
        BattlePlayerIconRemove,
        BattleRejoin,
        BattleWarn60s,
        BattleEffect,
        BattleClearSide,
        BattleGlobalBroadcastA,
        BattleGlobalBroadcastB,
        BattleCacheReset,
        BattleEndPost,
        GovernanceNoticeA,
        GovernanceNoticeB,
        RoomFlag,
        RoomRentResult,
        RoomEnterResult,
        RoomExitResult,
        RoomState,
        ElectionListA,
        ElectionSlateResult,
        ElectionStatus,
        ElectionVoteResult,
        ElectionListB,
        ElectionTimer,
        DisbandNotify,
        MemberGradeUpdate,
        ManageCommandResult,
        AllianceVoteResult,
        GovernanceFlag,
    };

    Action action = Action::MoneyIoHistory;
    std::uint8_t subType = 0;
    std::uint8_t errOrState = 0;
    std::uint8_t sideOrTab = 0;
    std::uint8_t page = 0;
    std::uint8_t maxPage = 0;
    std::uint8_t mapIndex = 0;
    std::uint8_t gradeOrFlag = 0;
    bool hasSelf = false;
    std::uint32_t version = 0;
    std::uint32_t guildSerial = 0;
    std::uint32_t actorSerial = 0;
    std::uint32_t scoreA = 0;
    std::uint32_t scoreB = 0;
    std::uint32_t killA = 0;
    std::uint32_t killB = 0;
    std::uint32_t goalA = 0;
    std::uint32_t goalB = 0;
    std::uint32_t remainSec = 0;
    double reward = 0.0;
    std::int16_t iconX = 0;
    std::int16_t iconZ = 0;
    core::Vec3 position{};
    std::array<std::uint8_t, 3> time{};
    std::array<std::uint8_t, 4> params{};
    std::array<std::uint32_t, 3> subGoals{};
    std::string primaryName;
    std::string secondaryName;
    std::vector<std::uint8_t> rosterSlotStates;
    std::vector<GuildMoneyIoHistoryEntry> moneyHistory;
    std::vector<GuildOnlineMemberEntry> onlineMembers;
    std::vector<GuildBattleRosterMember> battleRoster;
    std::vector<GuildBattleRankEntry> rankEntries;
    GuildBattleRankEntry selfRankEntry{};
    std::vector<GuildBattleScheduleEntry> scheduleEntries;
    GuildBattleScheduleEntry selfScheduleEntry{};
    std::vector<GuildElectionCandidateEntry> electionCandidates;
    std::vector<GuildElectionStatusEntry> electionStatusEntries;
};

// ===========================================================================
// Position [4, x] Wave-4 Encoders & Decoder
// ===========================================================================
[[nodiscard]] std::vector<std::uint8_t> EncodeMoveModeChangeRequest(std::uint8_t moveType);
[[nodiscard]] std::vector<std::uint8_t> EncodePositionParamRequest(std::uint32_t param);
[[nodiscard]] std::vector<std::uint8_t> EncodeLimitMapExitRequest(std::uint8_t pad = 0);
[[nodiscard]] core::Result<PositionWave4Event> DecodePositionWave4Packet(std::uint8_t subType,
                                                                         std::span<const std::uint8_t> payload);

// ===========================================================================
// Event C2S [11, 24/26/28] Encoders
// ===========================================================================
[[nodiscard]] std::vector<std::uint8_t> EncodeEventClassInitConfirmRequest(std::uint8_t baseClassIdx);
[[nodiscard]] std::vector<std::uint8_t> EncodeEventClassInitCheckRequest(std::uint8_t pad = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeEventPvpResetRequest(std::uint8_t pad = 0);

// ===========================================================================
// Guild [27, 41..126] Wave-4 Encoders & Decoder
// ===========================================================================
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleInfoRequest(std::uint8_t mode, std::uint32_t param);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleChallengeRequest(std::uint32_t targetGuildSerial,
                                                                          std::uint8_t mapIdx, std::uint8_t option);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleCancelRequest(std::uint8_t pad = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleReplyRequest(std::uint32_t challengerGuildSerial,
                                                                      std::uint8_t accept, std::uint8_t option);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleReadyRequest(std::uint8_t pad = 0);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleActionRequest(std::uint32_t targetOrGoalId);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildBattleScoreGoalRequest(std::uint16_t goalIdx, std::uint32_t param);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildRoomRentRequest(std::uint32_t roomId, std::uint8_t roomType);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildRoomEnterRequest(std::uint32_t roomId);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeGuildElectionSlateRequest(
    std::span<const GuildElectionSlateEntry> entries);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildElectionQueryRequest(std::uint8_t page);
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildManageCommandRequest(
    std::uint8_t opCode, const std::array<std::uint32_t, 4>& params = {});
[[nodiscard]] core::Result<GuildWave4Event> DecodeGuildWave4Packet(std::uint8_t subType,
                                                                   std::span<const std::uint8_t> payload);
} // namespace synaptix::net
