#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// TransportShip [33, x]
inline constexpr std::uint8_t kSubShipScheduleZocl = 1;
inline constexpr std::uint8_t kSubShipDepartWarnZocl = 2;
inline constexpr std::uint8_t kSubShipTicketResZocl = 3;
inline constexpr std::uint8_t kSubShipTicketDurZocl = 4;

// HolySys / ChipWar [25, x]
inline constexpr std::uint8_t kSubHolyChipHp = 1;

// Dungeon [19, x]
inline constexpr std::uint8_t kSubDungeonErrorZocl = 2;
inline constexpr std::uint8_t kSubDungeonGateCreateZocl = 3;
inline constexpr std::uint8_t kSubDungeonGateDestroyZocl = 4;
inline constexpr std::uint8_t kSubDungeonGateFixPosZocl = 5;
inline constexpr std::uint8_t kSubDungeonGateStateZocl = 6;
inline constexpr std::uint8_t kSubDungeonEnterRes = 8;
inline constexpr std::uint8_t kSubDungeonOpenFlagZocl = 9;
inline constexpr std::uint8_t kSubDungeonExitRes = 11;
inline constexpr std::uint8_t kSubDungeonMissionInfoZocl = 12;

// Patriarch [56, x]
inline constexpr std::uint8_t kSubPatriarchCandidateReq = 1;
inline constexpr std::uint8_t kSubPatriarchCandidateRes = 2;
inline constexpr std::uint8_t kSubPatriarchRankReq = 3;
inline constexpr std::uint8_t kSubPatriarchAppointReq = 4;
inline constexpr std::uint8_t kSubPatriarchRankRes = 5;
inline constexpr std::uint8_t kSubPatriarchVoteBoardZocl = 6;
inline constexpr std::uint8_t kSubPatriarchWinnersZocl = 7;
inline constexpr std::uint8_t kSubPatriarchDismissReq = 8;
inline constexpr std::uint8_t kSubPatriarchDismissZocl = 9;
inline constexpr std::uint8_t kSubPatriarchChatAppointReq = 10;
inline constexpr std::uint8_t kSubPatriarchTaxRateZocl = 11;
inline constexpr std::uint8_t kSubPatriarchTaxRateReq = 12;
inline constexpr std::uint8_t kSubPatriarchTaxResultZocl = 13;
inline constexpr std::uint8_t kSubPatriarchPunishInformZocl = 14;
inline constexpr std::uint8_t kSubPatriarchPunishReq = 15;
inline constexpr std::uint8_t kSubPatriarchHistoryReq = 16;
inline constexpr std::uint8_t kSubPatriarchHistoryRes = 17;
inline constexpr std::uint8_t kSubPatriarchErrorZocl = 255;

// Nuclear [60, x]
inline constexpr std::uint8_t kSubNuclearWarnZocl = 0;
inline constexpr std::uint8_t kSubNuclearItemReq = 1;
inline constexpr std::uint8_t kSubNuclearTargetReq = 2;
inline constexpr std::uint8_t kSubNuclearLaunchZocl = 3;
inline constexpr std::uint8_t kSubNuclearDropStartZocl = 4;
inline constexpr std::uint8_t kSubNuclearDropPosZocl = 5;
inline constexpr std::uint8_t kSubNuclearImpactZocl = 6;
inline constexpr std::uint8_t kSubNuclearWarnStateZocl = 7;
inline constexpr std::uint8_t kSubNuclearEndZocl = 8;
inline constexpr std::uint8_t kSubNuclearCancelZocl = 9;
inline constexpr std::uint8_t kSubNuclearListZocl = 10;

// DynamicPortal [61, x], HolyGem [62, x] & HolyGuardian [63, x]
inline constexpr std::uint8_t kSubDyPortalCreateZocl = 1;
inline constexpr std::uint8_t kSubDyPortalDestroyZocl = 2;
inline constexpr std::uint8_t kSubDyPortalFixPosZocl = 3;
inline constexpr std::uint8_t kSubDyPortalOutportListZocl = 5;
inline constexpr std::uint8_t kSubDyPortalUseReq = 6;
inline constexpr std::uint8_t kSubHolyGemCreateZocl = 1;
inline constexpr std::uint8_t kSubHolyGemDestroyZocl = 2;
inline constexpr std::uint8_t kSubHolyGemFixPosZocl = 3;
inline constexpr std::uint8_t kSubHolyGuardianCreateZocl = 1;
inline constexpr std::uint8_t kSubHolyGuardianDestroyZocl = 2;
inline constexpr std::uint8_t kSubHolyGuardianFixPosZocl = 3;
inline constexpr std::uint8_t kSubHolyGuardianAttackZocl = 4;

#pragma pack(push, 1)

struct HolyChipHpZocl
{
    std::uint8_t raceCode{};
    std::uint32_t hpScaled10000{};
    std::uint16_t remainingSec{};
};
static_assert(sizeof(HolyChipHpZocl) == 7);

struct NuclearTargetReqClzo
{
    float x{};
    float y{};
    float z{};
};
static_assert(sizeof(NuclearTargetReqClzo) == 12);

// Patriarch [56, x] (`CNetMsgProcessor_Patriarch`, `sub_597A50`)
struct PatriarchNameActionReqClzo
{
    std::uint8_t slotOrMode{};
    char name[17]{};
};
static_assert(sizeof(PatriarchNameActionReqClzo) == 18);

struct PatriarchCandidateZocl
{
    std::uint8_t classRank{};
    double score{};
    std::uint32_t serial{};
    char name[17]{};
    char guild[17]{};
};
static_assert(sizeof(PatriarchCandidateZocl) == 47);

struct PatriarchRankEntryZocl
{
    std::uint8_t rank{};
    char name[17]{};
    char guild[17]{};
    std::uint32_t votesOrSerial{};
};
static_assert(sizeof(PatriarchRankEntryZocl) == 39);

struct PatriarchVoteEntryZocl
{
    std::uint8_t rank{};
    char name[17]{};
    std::uint8_t percent{};
};
static_assert(sizeof(PatriarchVoteEntryZocl) == 19);

struct PatriarchDismissZocl
{
    std::uint8_t role{};
    std::uint8_t sub{};
    char name[17]{};
};
static_assert(sizeof(PatriarchDismissZocl) == 19);

struct PatriarchTaxResultZocl
{
    std::uint8_t errOrFlag{};
    std::uint8_t sub{};
    double amount{};
    char name[17]{};
};
static_assert(sizeof(PatriarchTaxResultZocl) == 27);

struct PatriarchHistoryEntryZocl
{
    std::uint8_t rank{};
    std::uint8_t slot{};
    double score{};
    char name[17]{};
};
static_assert(sizeof(PatriarchHistoryEntryZocl) == 27);

// Dungeon [19, x] (`CNetMsgProcessor_Dungeon`, `sub_563DE0`)
struct DungeonGateCreateZocl
{
    std::uint16_t gateType{};
    std::uint32_t serial{};
    std::uint32_t keeperSerial{};
    std::uint16_t recIndex{};
    std::uint8_t state{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(DungeonGateCreateZocl) == 19);

struct DungeonGateDestroyZocl
{
    std::uint16_t pad{};
    std::uint32_t serial{};
};
static_assert(sizeof(DungeonGateDestroyZocl) == 6);

struct DungeonGateStateZocl
{
    std::uint8_t state{};
    std::uint16_t pad{};
    std::uint32_t serial{};
};
static_assert(sizeof(DungeonGateStateZocl) == 7);

struct DungeonTransitionResZocl
{
    std::uint8_t errCode{};
    std::uint8_t mapIndex{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(DungeonTransitionResZocl) == 8);

struct DungeonMissionInfoZocl
{
    std::uint16_t remainingSec{};
    std::uint16_t killsRemaining{};
};
static_assert(sizeof(DungeonMissionInfoZocl) == 4);

// Nuclear [60, x] & DynamicPortal [61, 6] (`sub_5A24C0`, `sub_5A3260`)
struct NuclearLaunchZocl
{
    std::uint32_t pad0{};
    float pos[3]{};
    std::uint8_t missileIndex{};
};
static_assert(sizeof(NuclearLaunchZocl) == 17);

struct NuclearRaceMissileZocl
{
    std::uint8_t raceCode{};
    std::uint8_t missileIndex{};
};
static_assert(sizeof(NuclearRaceMissileZocl) == 2);

struct NuclearDropPosZocl
{
    std::uint8_t raceCode{};
    std::uint8_t missileIndex{};
    float pos[3]{};
};
static_assert(sizeof(NuclearDropPosZocl) == 14);

struct NuclearImpactZocl
{
    std::uint8_t raceCode{};
    std::uint8_t pad[3]{};
    std::uint8_t missileIndex{};
};
static_assert(sizeof(NuclearImpactZocl) == 5);

struct DyPortalUseReqClzo
{
    std::uint32_t portalSerial{};
    std::uint8_t destIndex{};
};
static_assert(sizeof(DyPortalUseReqClzo) == 5);

// Wave-2: TransportShip [33, x] (`CNetMsgProcessor_TransportShip`, `sub_561CD0`)
struct TransportShipStateZocl
{
    std::uint8_t stateFlag{};
    std::uint8_t boardFlag{};
    std::uint8_t route{};
    std::uint32_t remainSec{};
};
static_assert(sizeof(TransportShipStateZocl) == 7);

struct TransportShipTicketDurZocl
{
    std::uint8_t pad0[5]{};
    std::uint8_t dur0{};
    std::uint8_t pad6[2]{};
    std::uint8_t dur1{};
};
static_assert(sizeof(TransportShipTicketDurZocl) == 9);

#pragma pack(pop)
} // namespace synaptix::net::wire
