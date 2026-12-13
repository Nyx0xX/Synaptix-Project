#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "net/wire/WireWave3WarParty.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
struct PartyMemberListEntry
{
    std::uint16_t index = 0;
    std::uint32_t serial = 0;
    std::string name;
};

struct PartyMemberBuffEntry
{
    std::uint8_t contType = 0;
    std::uint16_t effectCode = 0;
    std::uint8_t level = 0;
};

struct PartyExtendedEvent
{
    enum class Action : std::uint8_t
    {
        InviteQuestion = 0,
        ApplyQuestion,
        JoinerList,
        MemberJoin,
        MemberLeave,
        MemberKick,
        Disband,
        LeaderTransfer,
        LockResult,
        MemberStatusSync,
        MemberHp,
        MemberFp,
        MemberSp,
        MemberLevel,
        MemberPosition,
        MemberMaxStatStub,
        MemberBuff,
        ExpNotify,
        LootShareUpdated,
        MemberLootItem,
        RemoteInviteResult,
        RemoteInviteQuestion,
        Notice,
    };

    Action action = Action::InviteQuestion;
    std::uint8_t subType = 0;
    std::uint8_t code = 0;
    std::uint8_t lootMode = 0;
    std::uint8_t level = 0;
    std::uint8_t mapCode = 0;
    std::uint8_t tableCode = 0;
    std::uint8_t amount = 0;
    bool flag = false;
    std::uint16_t netIndex = 0;
    std::uint16_t itemIndex = 0;
    std::uint32_t serial = 0;
    std::uint32_t rawValue = 0;
    float hpRatio = 0.0f;
    float fpRatio = 0.0f;
    float spRatio = 0.0f;
    float posX = 0.0f;
    float posZ = 0.0f;
    double expRatio = 0.0;
    std::string name;
    std::vector<PartyMemberListEntry> members;
    std::vector<PartyMemberBuffEntry> buffs;
};

struct HskWarEvent
{
    enum class Action : std::uint8_t
    {
        ChipHp = 0,
        RaceWin,
        WarEnd,
        KeeperDie,
        WarStart,
        ChipBreak,
        ChipState,
        DeliverResult,
        KeeperHp,
        MineControl,
        Timer,
        ChipHolder,
        HudReset,
        WarHudState,
        MineWarpResult,
        PromptNotice,
        KeeperQuestGrant,
        RewardNotice,
        BannerNotice,
    };

    Action action = Action::ChipHp;
    std::uint8_t subType = 0;
    std::uint8_t raceCode = 0xFFu;
    std::uint8_t secondaryRace = 0xFFu;
    std::uint8_t stateOrMode = 0;
    std::uint8_t questStep = 0;
    std::uint8_t mapCode = 0;
    std::uint8_t code = 0;
    bool flag = false;
    std::uint16_t chipHp = 0;
    std::uint16_t remainSec = 0;
    std::uint32_t serial = 0;
    std::uint32_t param = 0;
    float hpRatio = 0.0f;
    core::Vec3 position{};
    std::string name;
};

struct BattleDungeonObjectiveEntry
{
    std::uint8_t actType = 0;
    std::uint8_t reqSub = 0;
    std::uint16_t targetIndex = 0;
    std::int16_t targetCount = 0;
    std::string descCode;
    bool complete = false;
    std::uint16_t progressCount = 0;
    bool allPass = false;
};

struct BattleDungeonEvent
{
    enum class Action : std::uint8_t
    {
        MemberAdded = 0,
        MemberRemoved,
        MemberReady,
        MissionInfo,
        MissionTickStub,
        KillCount,
        PortalUnlock,
        PortalList,
        ObjectiveDone,
        StageAdvance,
        MissionClear,
        MissionFail,
        MissionStart,
        TimeoutWarn,
        MissionSync,
        SystemMessage,
        MissionParam,
        GateIdleStub,
        GateClosed,
        GateDestroy,
        GateOpen,
        OpenGateResult,
        EnterResult,
        ExitResult,
        LootNotify,
    };

    Action action = Action::MemberAdded;
    std::uint8_t subType = 0;
    std::uint8_t errCode = 0;
    std::uint8_t slotOrFlag = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t gateIndex = 0;
    std::uint16_t mapCode = 0;
    std::uint16_t itemOrKillCount = 0;
    std::uint32_t serial = 0;
    std::uint32_t goalOrParam = 0;
    std::uint32_t limitSec = 0;
    std::uint32_t elapsedSec = 0;
    std::uint32_t param1 = 0;
    std::uint32_t param2 = 0;
    double bonusOrExp = 0.0;
    core::Vec3 position{};
    std::string text;
    std::vector<std::uint8_t> unlockedPortals;
    std::vector<BattleDungeonObjectiveEntry> objectives;
};

// [16, x] Party extended encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodePartyApplyRequest(std::uint16_t bossIndex);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyJoinAcceptRequest(std::uint16_t applicantIndex,
                                                                     std::uint32_t applicantSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyLeaveRequest();
[[nodiscard]] std::vector<std::uint8_t> EncodePartyKickRequest(std::uint32_t targetSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyLeaderTransferRequest(std::uint32_t newLeaderSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyLockRequest(bool locked);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyLootShareRequest(std::uint8_t lootShareMode);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePartyRemoteInviteRequest(std::string_view targetName);
[[nodiscard]] std::vector<std::uint8_t> EncodePartyRemoteInviteAnswerRequest(bool accept, std::uint16_t bossIndex,
                                                                               std::uint32_t bossSerial);
[[nodiscard]] core::Result<PartyExtendedEvent> DecodePartyExtendedPacket(std::uint8_t subType,
                                                                         std::span<const std::uint8_t> payload);

// [25, x] HSKQuest / ChipWar encoder & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeHskMineWarpRequest(std::uint8_t pad = 0);
[[nodiscard]] core::Result<HskWarEvent> DecodeHskWarPacket(std::uint8_t subType,
                                                           std::span<const std::uint8_t> payload);

// [35, x] BattleDungeon encoders & decoder
[[nodiscard]] std::vector<std::uint8_t> EncodeBattleDungeonOpenGateRequest(std::uint32_t keyItemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeBattleDungeonEnterRequest(std::uint16_t gateIndex,
                                                                        std::uint32_t gateSerial);
[[nodiscard]] core::Result<BattleDungeonEvent> DecodeBattleDungeonPacket(std::uint8_t subType,
                                                                         std::span<const std::uint8_t> payload);
} // namespace synaptix::net
