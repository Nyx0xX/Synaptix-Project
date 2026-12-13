#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
struct ChipWarStateEvent
{
    std::uint8_t raceCode = 0; // 0=Bellato, 1=Cora, 2=Accretia
    float chipHpPercent = 100.0f;
    std::uint16_t remainingSec = 0;
};

struct PatriarchCandidateEntry
{
    std::uint8_t classRank = 0;
    double score = 0.0;
    std::uint32_t serial = 0;
    std::string name;
    std::string guildName;
};

struct PatriarchRankEntry
{
    std::uint8_t rank = 0;
    std::string name;
    std::string guildName;
    std::uint32_t votesOrSerial = 0;
};

struct PatriarchVoteEntry
{
    std::uint8_t rank = 0;
    std::string name;
    std::uint8_t percent = 0;
};

struct PatriarchHistoryEntry
{
    std::uint8_t rank = 0xFFu;
    std::uint8_t slot = 0;
    double score = 0.0;
    std::string name;
};

struct PatriarchEvent
{
    enum class Action : std::uint8_t
    {
        CandidateList = 0,
        RankList,
        VoteBoard,
        Winners,
        DismissInform,
        TaxRate,
        TaxResult,
        PunishInform,
        History,
        Error,
    };
    Action action = Action::Error;
    std::uint8_t errCode = 0;
    std::uint8_t taxRate = 0;
    std::uint8_t roleOrReason = 0;
    std::uint8_t subFlag = 0;
    double amount = 0.0;
    std::string name;
    std::vector<PatriarchCandidateEntry> candidates;
    std::vector<PatriarchRankEntry> ranks;
    std::vector<PatriarchVoteEntry> voteEntries;
    std::vector<std::string> winners;
    std::vector<PatriarchHistoryEntry> history;
};

struct DungeonEvent
{
    enum class Action : std::uint8_t
    {
        Error = 0,
        GateCreate,
        GateDestroy,
        GateFixPosition,
        GateState,
        EnterResult,
        OpenFlag,
        ExitResult,
        MissionInfo,
    };
    Action action = Action::Error;
    std::uint8_t errCode = 0;
    std::uint16_t gateType = 0;
    std::uint32_t serial = 0;
    std::uint32_t keeperSerial = 0;
    std::uint16_t recIndex = 0;
    std::uint8_t state = 0;
    std::uint8_t mapIndex = 0;
    core::Vec3 position{};
    std::uint16_t remainingSec = 0;
    std::uint16_t killsRemaining = 0;
};

struct NuclearMissileEntry
{
    std::uint8_t raceCode = 0;
    std::uint8_t missileIndex = 0;
    core::Vec3 position{};
};

struct NuclearEvent
{
    enum class Action : std::uint8_t
    {
        Warn = 0,
        Launch,
        DropStart,
        DropPos,
        Impact,
        WarnState,
        End,
        Cancel,
        List,
    };
    Action action = Action::Warn;
    std::uint8_t state = 0;
    std::uint8_t raceCode = 0;
    std::uint8_t missileIndex = 0;
    core::Vec3 position{};
    std::vector<NuclearMissileEntry> missiles;
};

struct WorldObjectNoticeEvent
{
    std::uint8_t type = 0;
    std::uint8_t subType = 0;
    std::size_t payloadSize = 0;
};

struct TransportShipEvent
{
    enum class Action : std::uint8_t
    {
        ScheduleNotify = 0,
        DepartWarning,
        TicketResult,
        TicketDurability,
    };
    Action action = Action::ScheduleNotify;
    bool dockedOrActive = false;
    std::uint8_t boardFlag = 0;
    std::uint8_t route = 0;
    std::uint32_t remainSec = 0;
    std::uint8_t errCode = 0;
    std::uint8_t dur0 = 0;
    std::uint8_t dur1 = 0;
};

struct BossSmsEvent
{
    enum class Action : std::uint8_t
    {
        SendResult = 0,
        StatusNotice,
        BroadcastResult,
        BroadcastMessage,
    };
    Action action = Action::SendResult;
    std::uint8_t errCode = 0;
    std::uint32_t param = 0;
    std::string message;
};

// [25, x], [28, 26] Chip War & Guard Tower codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeMakeTowerRequest(std::uint8_t isTower, std::uint8_t raceCode,
                                                                std::uint16_t itemIndex, std::uint32_t itemSerial);
[[nodiscard]] core::Result<ChipWarStateEvent> DecodeChipWarChipHp(std::span<const std::uint8_t> payload);

// [56, x] Patriarch codecs
[[nodiscard]] std::vector<std::uint8_t> EncodePatriarchVoteRequest(std::uint32_t candidateSerial);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePatriarchAppointRequest(std::uint8_t slot,
                                                                                    std::string_view charName);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodePatriarchPunishRequest(std::uint8_t mode,
                                                                                   std::string_view charName);
[[nodiscard]] std::vector<std::uint8_t> EncodePatriarchTaxRateRequest(std::uint8_t taxRate);
[[nodiscard]] core::Result<PatriarchEvent> DecodePatriarchPacket(std::uint8_t subType,
                                                                 std::span<const std::uint8_t> payload);

// [19, x] Dungeon codecs
[[nodiscard]] core::Result<DungeonEvent> DecodeDungeonPacket(std::uint8_t subType,
                                                             std::span<const std::uint8_t> payload);

// [60, x] Nuclear & [61/62/63, x] DynamicPortal / HolyGem / HolyGuardian codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeNuclearItemRequest(std::uint16_t itemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeNuclearTargetRequest(const core::Vec3& target);
[[nodiscard]] core::Result<NuclearEvent> DecodeNuclearPacket(std::uint8_t subType,
                                                             std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeDynamicPortalUseRequest(std::uint32_t portalSerial,
                                                                      std::uint8_t destIndex);
[[nodiscard]] core::Result<WorldObjectNoticeEvent> DecodeWorldObjectNoticePacket(std::uint8_t type,
                                                                                 std::uint8_t subType,
                                                                                 std::span<const std::uint8_t> payload);

// [33, x] TransportShip & [52, x] BossSms codecs
[[nodiscard]] core::Result<TransportShipEvent> DecodeTransportShipPacket(std::uint8_t subType,
                                                                         std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeBossSmsRequest(std::string_view message);
[[nodiscard]] core::Result<BossSmsEvent> DecodeBossSmsPacket(std::uint8_t subType,
                                                             std::span<const std::uint8_t> payload);
} // namespace synaptix::net
