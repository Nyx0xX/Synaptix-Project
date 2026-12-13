#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// Vital / Stat [11, x] & Attack [5, x]
inline constexpr std::uint8_t kSubLevelUpInform = 1;
inline constexpr std::uint8_t kSubRecover = 2;
inline constexpr std::uint8_t kSubMaxHfsp = 3;
inline constexpr std::uint8_t kSubAlterExpInform = 4;
inline constexpr std::uint8_t kSubAlterSp = 12;
inline constexpr std::uint8_t kSubAlterHp = 14;
inline constexpr std::uint8_t kSubAlterMoneyInform = 19;
inline constexpr std::uint8_t kSubMaxDp = 133;
inline constexpr std::uint8_t kSubAttackGenReq = 1;
inline constexpr std::uint8_t kSubAttackSkillReq = 2;
inline constexpr std::uint8_t kSubAttackForceReq = 3;
inline constexpr std::uint8_t kSubAttackUnitReq = 4;
inline constexpr std::uint8_t kSubAttackGenResult = 7;
inline constexpr std::uint8_t kSubAttackSkillResult = 8;
inline constexpr std::uint8_t kSubAttackForceResult = 9;
inline constexpr std::uint8_t kSubAttackSelfDestructResult = 25;
inline constexpr std::uint8_t kSubAssistInsert = 10;
inline constexpr std::uint8_t kSubAssistDelete = 11;
inline constexpr std::uint8_t kSubAssistHpTick = 13;
inline constexpr std::uint8_t kSubAssistFpTick = 14;
inline constexpr std::uint8_t kSubAssistOther = 36;
inline constexpr std::uint8_t kSubAssistCancelReq = 110;

// Summon / Animus [22, x], Unit / MAU [23, x], Siege [28, x] & Event [11, x]
inline constexpr std::uint8_t kSubAnimusSummonReq = 1;
inline constexpr std::uint8_t kSubAnimusSummonRes = 2;
inline constexpr std::uint8_t kSubAnimusRecallReq = 3;
inline constexpr std::uint8_t kSubAnimusRecallRes = 4;
inline constexpr std::uint8_t kSubAnimusModeReq = 5;
inline constexpr std::uint8_t kSubAnimusModeRes = 6;
inline constexpr std::uint8_t kSubAnimusTargetReq = 7;
inline constexpr std::uint8_t kSubAnimusTargetRes = 8;
inline constexpr std::uint8_t kSubAnimusHpTickZocl = 9;
inline constexpr std::uint8_t kSubAnimusFpTickZocl = 10;
inline constexpr std::uint8_t kSubAnimusExpTickZocl = 11;
inline constexpr std::uint8_t kSubAnimusLevelUpZocl = 12;
inline constexpr std::uint8_t kSubAnimusAttackZocl = 14;
inline constexpr std::uint8_t kSubUnitBuyFrameReq = 1;
inline constexpr std::uint8_t kSubUnitMountReq = 1;
inline constexpr std::uint8_t kSubUnitBuyFrameRes = 2;
inline constexpr std::uint8_t kSubUnitDismountReq = 3;
inline constexpr std::uint8_t kSubUnitSellFrameReq = 3;
inline constexpr std::uint8_t kSubUnitSellFrameRes = 4;
inline constexpr std::uint8_t kSubUnitTuneReq = 5;
inline constexpr std::uint8_t kSubUnitTuneRes = 6;
inline constexpr std::uint8_t kSubUnitSellReq = 7;
inline constexpr std::uint8_t kSubUnitSellRes = 8;
inline constexpr std::uint8_t kSubUnitRepairReq = 9;
inline constexpr std::uint8_t kSubUnitRepairRes = 10;
inline constexpr std::uint8_t kSubUnitBulletFillReq = 11;
inline constexpr std::uint8_t kSubUnitBulletFillRes = 12;
inline constexpr std::uint8_t kSubUnitDeliveryReq = 13;
inline constexpr std::uint8_t kSubUnitDeliveryRes = 14;
inline constexpr std::uint8_t kSubUnitReturnReq = 15;
inline constexpr std::uint8_t kSubUnitReturnRes = 16;
inline constexpr std::uint8_t kSubUnitBoardLeaveReq = 17;
inline constexpr std::uint8_t kSubUnitBoardLeaveRes = 18;
inline constexpr std::uint8_t kSubUnitBoosterReq = 19;
inline constexpr std::uint8_t kSubUnitBoosterRes = 20;
inline constexpr std::uint8_t kSubUnitAlterFeeZocl = 21;
inline constexpr std::uint8_t kSubUnitWeaponUpgradeReq = 23;
inline constexpr std::uint8_t kSubUnitLeaveAckZocl = 24;
inline constexpr std::uint8_t kSubUnitWeaponDurZocl = 25;
inline constexpr std::uint8_t kSubUnitTakenNotifyZocl = 26;
inline constexpr std::uint8_t kSubUnitDestroyNotifyZocl = 27;
inline constexpr std::uint8_t kSubSiegeEnterReq = 1;
inline constexpr std::uint8_t kSubSiegeEnterRes = 2;
inline constexpr std::uint8_t kSubSiegeOtherEnterZocl = 3;
inline constexpr std::uint8_t kSubSiegeExitReq = 4;
inline constexpr std::uint8_t kSubSiegeExitRes = 5;
inline constexpr std::uint8_t kSubSiegeOtherExitZocl = 6;
inline constexpr std::uint8_t kSubEventClassRefineReq = 6;
inline constexpr std::uint8_t kSubMakeTowerReq = 26;
inline constexpr std::uint8_t kSubEventSelectRewardReq = 33;

#pragma pack(push, 1)

struct AttackGenRequestClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint8_t attPart{};
    std::uint16_t bulletSerial{0xFFFFu};
    std::uint16_t effBtSerial{0xFFFFu};
};
static_assert(sizeof(AttackGenRequestClzo) == 8);

struct AttackSkillRequestClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint8_t skillIndex{};
    std::uint16_t bulletSerial{0xFFFFu};
    std::uint16_t consumeSerial{0xFFFFu};
    std::int16_t tar[2]{};
    std::uint16_t castPos[3]{};
    std::uint16_t effBtSerial{0xFFFFu};
};
static_assert(sizeof(AttackSkillRequestClzo) == 20);

struct AttackForceRequestClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::int16_t areaPos[2]{};
    std::uint16_t forceSerial{0xFFFFu};
    std::uint16_t castPos[3]{};
    std::uint16_t effBtSerial{0xFFFFu};
};
static_assert(sizeof(AttackForceRequestClzo) == 17);

struct AttackUnitRequestClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint8_t weaponPart{};
};
static_assert(sizeof(AttackUnitRequestClzo) == 4);

struct AssistInsertZocl
{
    std::uint8_t effectCode{};
    std::uint16_t effectIndex{};
    std::uint16_t leftTimeSec{};
    std::uint32_t casterSerial{};
    char casterName[16]{};
};
static_assert(sizeof(AssistInsertZocl) == 25);

struct AssistDeleteZocl
{
    std::uint16_t effectIndex{};
    std::uint32_t dstSerial{};
};
static_assert(sizeof(AssistDeleteZocl) == 6);

struct UnitRepairReqClzo
{
    std::uint8_t slot{};
    std::uint32_t npcSerial{};
    std::uint16_t parts[2]{0xFFFFu, 0xFFFFu};
};
static_assert(sizeof(UnitRepairReqClzo) == 9);

struct UnitRepairResZocl
{
    std::uint8_t errCode{};
    std::uint8_t reserved[33]{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
};
static_assert(sizeof(UnitRepairResZocl) == 42);

struct LevelUpInformZocl
{
    std::uint32_t serial{};
    std::uint8_t newLevel{};
};
static_assert(sizeof(LevelUpInformZocl) == 5);

struct AlterExpInformZocl
{
    std::uint32_t expRate{};
};
static_assert(sizeof(AlterExpInformZocl) == 4);

struct AlterMoneyInformZocl
{
    std::uint8_t reason{};
    std::uint32_t gold{};
    std::uint32_t dalant{};
};
static_assert(sizeof(AlterMoneyInformZocl) == 9);

struct UnitMountReqClzo
{
    std::uint8_t slot{};
    std::uint32_t keySerial{};
};
static_assert(sizeof(UnitMountReqClzo) == 5);

struct AnimusSummonReqClzo
{
    std::uint32_t itemSerial{};
    std::uint16_t x{};
    std::uint16_t z{};
};
static_assert(sizeof(AnimusSummonReqClzo) == 8);

struct AnimusTargetReqClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
};
static_assert(sizeof(AnimusTargetReqClzo) == 7);

struct MakeTowerReqClzo
{
    std::uint8_t isTower{1};
    std::uint8_t raceCode{};
    std::uint16_t itemIndex{};
    std::uint32_t itemSerial{};
};
static_assert(sizeof(MakeTowerReqClzo) == 8);

struct AlterHpInformZocl
{
    std::uint16_t hp{};
};
static_assert(sizeof(AlterHpInformZocl) == 2);

struct AlterSpInformZocl
{
    std::uint16_t newSp{};
};
static_assert(sizeof(AlterSpInformZocl) == 2);

// Wave-2: Siege [28, x] (`CNetMsgProcessor_Siege`, `sub_572550`)
struct SiegeOtherEnterZocl
{
    std::uint32_t serial{};
    std::uint16_t pad{};
    std::uint8_t state{};
    std::uint16_t itemIndex{};
};
static_assert(sizeof(SiegeOtherEnterZocl) == 9);

struct SiegeOtherExitZocl
{
    std::uint32_t serial{};
    std::uint16_t itemIndex{};
};
static_assert(sizeof(SiegeOtherExitZocl) == 6);

// Wave-2: Summon / Animus [22, x] (`CNetMsgProcessor_Summon`, `sub_571900`)
struct AnimusSummonResZocl
{
    std::uint8_t errCode{};
    std::uint32_t animusSerial{};
    std::uint16_t hp{};
    std::uint16_t fp{};
    std::uint64_t exp{};
    std::uint16_t ownerFp{};
};
static_assert(sizeof(AnimusSummonResZocl) == 19);

struct AnimusRecallResZocl
{
    std::uint8_t errCode{};
    std::uint16_t pad{};
    std::uint8_t reasonCode{};
};
static_assert(sizeof(AnimusRecallResZocl) == 4);

struct AnimusVitalTickZocl
{
    std::uint16_t animusIndex{};
    std::uint16_t value{};
};
static_assert(sizeof(AnimusVitalTickZocl) == 4);

struct AnimusExpTickZocl
{
    std::uint16_t animusIndex{};
    std::uint64_t exp{};
};
static_assert(sizeof(AnimusExpTickZocl) == 10);

struct AnimusLevelUpZocl
{
    std::uint16_t pad{};
    std::uint32_t animusSerial{};
};
static_assert(sizeof(AnimusLevelUpZocl) == 6);

struct AnimusAttackZocl
{
    std::uint32_t animusSerial{};
    std::uint32_t targetSerial{};
    std::uint16_t skillOrDmg{};
};
static_assert(sizeof(AnimusAttackZocl) == 10);

// Wave-2: Unit / MAU [23, x] (`CNetMsgProcessor_Unit`, `sub_572AA0`)
struct UnitBuyFrameReqClzo
{
    std::uint8_t frameOrSlot{};
    std::uint32_t npcSerial{};
};
static_assert(sizeof(UnitBuyFrameReqClzo) == 5);

struct UnitFrameCreateResZocl
{
    std::uint8_t errCode{};
    std::uint8_t slot{};
    std::uint8_t frameCode{};
    std::uint8_t keyTable{};
    std::uint16_t keyIndex{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
    std::uint8_t pad[20]{};
    std::uint32_t keySerial{};
    std::uint32_t feeOrSerial{};
};
static_assert(sizeof(UnitFrameCreateResZocl) == 42);

struct UnitFrameDestroyResZocl
{
    std::uint8_t errCode{};
    std::uint8_t frameCode{};
    std::uint16_t pad2{};
    std::uint32_t val1{};
    std::uint32_t slotKey{};
    std::uint32_t val3{};
    std::uint8_t pad16[20]{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
};
static_assert(sizeof(UnitFrameDestroyResZocl) == 44);

struct UnitPartMoneyResZocl
{
    std::uint8_t errCode{};
    std::uint8_t pad[43]{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
};
static_assert(sizeof(UnitPartMoneyResZocl) == 52);

struct UnitSellReqClzo
{
    std::uint8_t slot{};
    std::uint32_t npcSerial{};
    std::uint32_t keySerial{};
};
static_assert(sizeof(UnitSellReqClzo) == 9);

struct UnitSellResZocl
{
    std::uint8_t errCode{};
    std::uint8_t pad{};
    std::uint32_t slotKey{};
    std::uint32_t altParam{};
    std::uint8_t altFlag{};
    std::uint32_t dalant{};
};
static_assert(sizeof(UnitSellResZocl) == 15);

struct UnitBulletMoneyResZocl
{
    std::uint8_t errCode{};
    std::uint8_t pad[29]{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
};
static_assert(sizeof(UnitBulletMoneyResZocl) == 38);

struct UnitDeliveryReqClzo
{
    std::uint8_t slot{};
    std::uint32_t npcSerial{};
    std::int16_t pos[3]{};
    std::uint32_t unitKeySerial{};
};
static_assert(sizeof(UnitDeliveryReqClzo) == 15);

struct UnitDeliveryResZocl
{
    std::uint8_t errCode{};
    std::uint8_t slot{};
    std::uint8_t pad[9]{};
    std::uint32_t dalant{};
};
static_assert(sizeof(UnitDeliveryResZocl) == 15);

struct UnitReturnResZocl
{
    std::uint8_t errCode{};
    std::uint32_t pad{};
    std::uint32_t dalant{};
};
static_assert(sizeof(UnitReturnResZocl) == 9);

struct UnitBoosterReqClzo
{
    std::int16_t pos[3]{};
};
static_assert(sizeof(UnitBoosterReqClzo) == 6);

struct UnitAlterFeeZocl
{
    std::uint8_t slot{};
    std::uint32_t feeGauge{};
};
static_assert(sizeof(UnitAlterFeeZocl) == 5);

struct UnitWeaponUpgradeReqClzo
{
    std::uint8_t slot{};
    std::uint8_t param{};
    std::uint8_t partMinus40{};
};
static_assert(sizeof(UnitWeaponUpgradeReqClzo) == 3);

struct UnitWeaponDurZocl
{
    std::uint8_t slot{};
    std::uint16_t dur{};
};
static_assert(sizeof(UnitWeaponDurZocl) == 3);

struct UnitDestroyZocl
{
    std::uint8_t slot{};
    std::uint32_t destroyFee{};
};
static_assert(sizeof(UnitDestroyZocl) == 5);

// Wave-2: Event / Effect [11, x] (`CNetMsgProcessor_Event`, `sub_584170`)
struct EventClassRefineReqClzo
{
    std::int16_t classIdx{};
    std::uint8_t selectIdx{};
};
static_assert(sizeof(EventClassRefineReqClzo) == 3);

struct EventRewardItemZocl
{
    std::uint8_t tableCode{};
    std::uint16_t recIndex{};
    std::uint32_t dur{};
    std::uint32_t dur2{};
    std::uint32_t lv{};
    std::uint16_t itemSerial{};
    std::uint8_t reason{};
    std::uint8_t subFlag{};
    std::uint32_t itemTime{};
};
static_assert(sizeof(EventRewardItemZocl) == 23);

struct EventPvpDeltaZocl
{
    double pvpPt{};
    std::uint8_t reason{};
};
static_assert(sizeof(EventPvpDeltaZocl) == 9);

struct EventPointAdjustZocl
{
    std::uint8_t ptType{};
    std::uint32_t value{};
};
static_assert(sizeof(EventPointAdjustZocl) == 5);

struct EventAllPointsZocl
{
    std::uint32_t goldPt{};
    std::uint32_t procPt{};
    std::uint32_t killPt{};
};
static_assert(sizeof(EventAllPointsZocl) == 12);

struct EventSelectRewardReqClzo
{
    std::uint32_t itemIdx{};
    std::uint8_t parts[5]{};
};
static_assert(sizeof(EventSelectRewardReqClzo) == 9);

struct EventOtherFlagZocl
{
    std::uint32_t serial{};
    std::uint16_t stateFlags{};
};
static_assert(sizeof(EventOtherFlagZocl) == 6);

struct EventOtherScaleZocl
{
    std::uint32_t serial{};
    std::uint8_t scaleByte{};
};
static_assert(sizeof(EventOtherScaleZocl) == 5);

struct EventOtherTargetZocl
{
    std::uint32_t serial{};
    std::int32_t targetSerial{};
};
static_assert(sizeof(EventOtherTargetZocl) == 8);

struct EventOtherAnimZocl
{
    std::uint32_t serial{};
    std::uint8_t mode{};
    std::uint16_t idx1{};
    std::uint16_t idx2{};
};
static_assert(sizeof(EventOtherAnimZocl) == 9);

#pragma pack(pop)
} // namespace synaptix::net::wire
