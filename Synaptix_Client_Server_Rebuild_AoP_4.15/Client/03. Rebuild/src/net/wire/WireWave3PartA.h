#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// Wave-3 Part A processors: Notify (59), Billing (29), Assist (17 ext), Combat (5 ext), Map (8 ext), Chat (2 ext).
inline constexpr std::uint8_t kTypeBilling = 29;
inline constexpr std::uint8_t kTypeNotify = 59;

// Notify [59, x] (`CNetMsgProcessor_Notify`, `sub_596150`)
inline constexpr std::uint8_t kSubNotifyEventState = 1;
inline constexpr std::uint8_t kSubNotifyBanner = 2;
inline constexpr std::uint8_t kSubNotifyCountdown = 3;
inline constexpr std::uint8_t kSubNotifySysMsg = 5;
inline constexpr std::uint8_t kSubNotifyFatigueStage = 6;
inline constexpr std::uint8_t kSubNotifyPlayTime = 7;
inline constexpr std::uint8_t kSubNotifyFatigueNotice = 8;
inline constexpr std::uint8_t kSubNotifyRestHours = 9;
inline constexpr std::uint8_t kSubNotifyNumericParam = 15;
inline constexpr std::uint8_t kSubNotifyItemExpiry = 16;
inline constexpr std::uint8_t kSubNotifyCashShopMode = 17;
inline constexpr std::uint8_t kSubNotifyBossMonster = 22;

// Billing [29, x] (`CNetMsgProcessor_Billing`, `sub_595490`)
inline constexpr std::uint8_t kSubBillingRemainTime = 1;
inline constexpr std::uint8_t kSubBillingCurrentType = 2;
inline constexpr std::uint8_t kSubBillingChangeType = 3;
inline constexpr std::uint8_t kSubBillingExpireWarn = 5;

// Assist [17, x] extended (`CNetMsgProcessor_Assist`, `sub_57E470`)
inline constexpr std::uint8_t kSubAssistCastForceReq = 1;
inline constexpr std::uint8_t kSubAssistCastForceRes = 2;
inline constexpr std::uint8_t kSubAssistCastForceZocl = 3;
inline constexpr std::uint8_t kSubAssistCastSkillReq = 4;
inline constexpr std::uint8_t kSubAssistCastSkillRes = 5;
inline constexpr std::uint8_t kSubAssistCastSkillZocl = 6;
inline constexpr std::uint8_t kSubAssistCastClassSkillReq = 7;
inline constexpr std::uint8_t kSubAssistCastClassSkillRes = 8;
inline constexpr std::uint8_t kSubAssistCastClassSkillZocl = 9;
inline constexpr std::uint8_t kSubAssistSetFp = 12;
inline constexpr std::uint8_t kSubAssistSetDp = 114;
inline constexpr std::uint8_t kSubAssistSkillMakeItemZocl = 15;
inline constexpr std::uint8_t kSubAssistClearAllZocl = 16;
inline constexpr std::uint8_t kSubAssistClearOneZocl = 17;
inline constexpr std::uint8_t kSubAssistTowerBuildReq = 18;
inline constexpr std::uint8_t kSubAssistTowerBuildRes = 19;
inline constexpr std::uint8_t kSubAssistTowerDestroyReq = 20;
inline constexpr std::uint8_t kSubAssistTowerDestroyRes = 21;
inline constexpr std::uint8_t kSubAssistTowerHpZocl = 22;
inline constexpr std::uint8_t kSubAssistTowerCompleteZocl = 23;
inline constexpr std::uint8_t kSubAssistBuffListSyncZocl = 24;
inline constexpr std::uint8_t kSubAssistBuffRefreshZocl = 25;
inline constexpr std::uint8_t kSubAssistStealthLinkZocl = 26;
inline constexpr std::uint8_t kSubAssistTrapDeployReq = 27;
inline constexpr std::uint8_t kSubAssistTrapDeployRes = 28;
inline constexpr std::uint8_t kSubAssistTrapCountZocl = 29;
inline constexpr std::uint8_t kSubAssistTowerRebuildZocl = 30;
inline constexpr std::uint8_t kSubAssistTwoObjLinkZocl = 31;
inline constexpr std::uint8_t kSubAssistRecallDenyZocl = 32;
inline constexpr std::uint8_t kSubAssistRecallInviteZocl = 33;
inline constexpr std::uint8_t kSubAssistRecallAnswerReq = 34;
inline constexpr std::uint8_t kSubAssistRecallResultZocl = 35;
inline constexpr std::uint8_t kSubAssistClearOwnerBuffZocl = 37;
inline constexpr std::uint8_t kSubAssistTrapDisarmReq = 38;
inline constexpr std::uint8_t kSubAssistTrapCompleteZocl = 39;
inline constexpr std::uint8_t kSubAssistSkillErrZocl = 43;
inline constexpr std::uint8_t kSubAssistUnlockCastZocl = 45;
inline constexpr std::uint8_t kSubAssistBulletSkillReq = 99;
inline constexpr std::uint8_t kSubAssistBulletSkillRes = 100;
inline constexpr std::uint8_t kSubAssistBulletSkillZocl = 101;
inline constexpr std::uint8_t kSubAssistRuneSkillReq = 102;
inline constexpr std::uint8_t kSubAssistRuneSkillRes = 103;
inline constexpr std::uint8_t kSubAssistRuneSkillZocl = 104;
inline constexpr std::uint8_t kSubAssistTrapDisarmRes = 231;

// Combat [5, x] extended (`CNetMsgProcessor_Combat`, `sub_582780`)
inline constexpr std::uint8_t kSubAttackCounterReq = 5;
inline constexpr std::uint8_t kSubAttackErrorZocl = 6;
inline constexpr std::uint8_t kSubAttackUnitZocl = 10;
inline constexpr std::uint8_t kSubAttackCounterZocl = 11;
inline constexpr std::uint8_t kSubAttackCancelZocl = 12;
inline constexpr std::uint8_t kSubAttackTowerZocl = 13;
inline constexpr std::uint8_t kSubAttackTrapZocl = 14;
inline constexpr std::uint8_t kSubAttackForceUnitZocl = 15;
inline constexpr std::uint8_t kSubAttackForceTriggerZocl = 16;
inline constexpr std::uint8_t kSubAttackUnitDurZocl = 19;
inline constexpr std::uint8_t kSubAttackWeaponDurZocl = 20;
inline constexpr std::uint8_t kSubAttackBulletCountZocl = 21;
inline constexpr std::uint8_t kSubAttackConstraintErrZocl = 22;
inline constexpr std::uint8_t kSubAttackCounterHpZocl = 23;
inline constexpr std::uint8_t kSubAttackStiffLockZocl = 24;
inline constexpr std::uint8_t kSubAttackSiegeReq = 55;
inline constexpr std::uint8_t kSubAttackSiegeAreaZocl = 122;
inline constexpr std::uint8_t kSubAttackForceCastBcastZocl = 151;
inline constexpr std::uint8_t kSubAttackDieBcastZocl = 152;

// Map [8, x] extended (`CNetMsgProcessor_Map`, `sub_560F00`)
inline constexpr std::uint8_t kSubMapBindPointReq = 3;
inline constexpr std::uint8_t kSubMapBindPointRes = 4;
inline constexpr std::uint8_t kSubMapBindInfoZocl = 5;
inline constexpr std::uint8_t kSubMapBindAreaZocl = 6;
inline constexpr std::uint8_t kSubMapPortalCreateZocl = 7;
inline constexpr std::uint8_t kSubMapPortalDestroyZocl = 8;
inline constexpr std::uint8_t kSubMapRecallReq = 9;
inline constexpr std::uint8_t kSubMapRecallAckZocl = 10;

// Chat [2, x] extended (`CNetMsgProcessor_Chat`, `sub_5A3950`)
inline constexpr std::uint8_t kSubChatSendResultZocl = 4;
inline constexpr std::uint8_t kSubChatSpecialReceiptZocl = 11;
inline constexpr std::uint8_t kSubChatNoticeBannerZocl = 13;
inline constexpr std::uint8_t kSubChatSaveLogZocl = 15;
inline constexpr std::uint8_t kSubChatRaceNoticeMultiZocl = 102;
inline constexpr std::uint8_t kSubChatLeaderNotifyZocl = 103;
inline constexpr std::uint8_t kSubChatSysPopupZocl = 115;

#pragma pack(push, 1)

struct NotifyPlayTimeZocl
{
    std::uint8_t hours{};
    std::uint8_t minutes{};
};
static_assert(sizeof(NotifyPlayTimeZocl) == 2);

struct NotifyBossMonsterZocl
{
    std::uint8_t kind{};
    std::uint32_t monsterRecIndex{};
    std::uint32_t mapIndex{};
};
static_assert(sizeof(NotifyBossMonsterZocl) == 9);

struct BillingTimeZocl
{
    std::int16_t billingType{};
    std::uint8_t mode{};
    std::int32_t remainSecOrMin{};
    std::uint16_t year{};
    std::uint16_t month{};
    std::uint16_t reserved{};
    std::uint16_t day{};
    std::uint16_t hour{};
    std::uint16_t min{};
};
static_assert(sizeof(BillingTimeZocl) == 19);

struct BillingChangeTypeZocl
{
    std::uint8_t reserved[24]{};
    std::uint8_t newBillingType{};
};
static_assert(sizeof(BillingChangeTypeZocl) == 25);

struct BillingExpireZocl
{
    std::uint8_t expireType{};
    std::uint16_t remainSec{};
};
static_assert(sizeof(BillingExpireZocl) == 3);

struct AssistCastForceReqClzo
{
    std::uint16_t forceItemSerial{};
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
    std::uint8_t pad{};
    std::uint16_t domainCrc[3]{};
};
static_assert(sizeof(AssistCastForceReqClzo) == 16);

struct AssistCastSkillReqClzo
{
    std::uint8_t skillIndex{};
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
    std::uint8_t pad{};
    std::uint16_t domainCrc[3]{};
};
static_assert(sizeof(AssistCastSkillReqClzo) == 15);

struct AssistCastClassSkillReqClzo
{
    std::uint16_t classSkillIndex{};
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
    std::uint8_t pad{};
    std::uint16_t domainCrc[3]{};
};
static_assert(sizeof(AssistCastClassSkillReqClzo) == 16);

struct AssistCastBroadcastZocl
{
    std::uint8_t errCode{};
    std::uint8_t effectIndex{};
    std::uint8_t level{};
    std::uint8_t srcId{};
    std::uint16_t srcIndex{};
    std::uint32_t srcSerial{};
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
};
static_assert(sizeof(AssistCastBroadcastZocl) == 17);

struct AssistSkillMakeItemZocl
{
    std::uint8_t errCode{};
    std::uint8_t tableCode{};
    std::uint16_t itemIndex{};
    std::uint32_t durOrQty{};
    std::uint16_t itemSerial{};
    std::uint32_t lvBit{};
};
static_assert(sizeof(AssistSkillMakeItemZocl) == 14);

struct AssistClearAllZocl
{
    std::uint8_t objId{};
    std::uint16_t objIndex{};
    std::uint32_t serial{};
};
static_assert(sizeof(AssistClearAllZocl) == 7);

struct AssistClearOneZocl
{
    std::uint8_t objId{};
    std::uint32_t serial{};
    std::uint16_t effectBit{};
};
static_assert(sizeof(AssistClearOneZocl) == 7);

struct AssistTowerBuildResultZocl
{
    std::uint8_t errCode{};
    std::uint32_t towerSerial{};
    std::uint16_t kitItemSerial{};
};
static_assert(sizeof(AssistTowerBuildResultZocl) == 7);

struct AssistTowerHpZocl
{
    std::uint16_t towerSerial{};
    std::uint16_t hpScaled10000{};
};
static_assert(sizeof(AssistTowerHpZocl) == 4);

struct AssistTowerCompleteZocl
{
    std::uint32_t towerSerial{};
    std::uint32_t ownerOrState{};
    std::uint16_t kitItemSerial{};
};
static_assert(sizeof(AssistTowerCompleteZocl) == 10);

struct AssistBuffRefreshZocl
{
    std::uint8_t contType{};
    std::uint16_t effectBit{};
    std::uint16_t leftTimeSec{};
};
static_assert(sizeof(AssistBuffRefreshZocl) == 5);

struct AssistStealthLinkZocl
{
    std::uint32_t monsterSerial{};
    std::uint32_t playerSerial{};
    std::uint16_t effectCode{};
};
static_assert(sizeof(AssistStealthLinkZocl) == 10);

struct AssistTwoObjLinkZocl
{
    std::uint8_t srcId{};
    std::uint16_t srcIndex{};
    std::uint32_t srcSerial{};
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
    std::uint16_t effectCode{};
};
static_assert(sizeof(AssistTwoObjLinkZocl) == 16);

struct AssistTrapDeployReqClzo
{
    std::uint16_t itemSerial{};
    std::int16_t pos[3]{};
    std::uint16_t trapIndex{};
    std::uint16_t domainCrc[3]{};
};
static_assert(sizeof(AssistTrapDeployReqClzo) == 16);

struct AssistTrapDisarmReqClzo
{
    std::uint32_t trapSerial{};
    std::uint16_t disarmItemSerial{};
};
static_assert(sizeof(AssistTrapDisarmReqClzo) == 6);

struct AssistRecallInviteZocl
{
    std::uint16_t callerIndex{};
    char callerName[17]{};
};
static_assert(sizeof(AssistRecallInviteZocl) == 19);

struct AssistRecallAnswerReqClzo
{
    std::uint16_t callerIndex{};
    std::uint8_t rejectFlag{};
};
static_assert(sizeof(AssistRecallAnswerReqClzo) == 3);

struct AssistRecallResultZocl
{
    std::uint8_t resultCode{};
    std::uint32_t callerSerial{};
};
static_assert(sizeof(AssistRecallResultZocl) == 5);

struct AssistOtherBuffZocl
{
    std::uint8_t contType{};
    std::uint16_t effectBit{};
    std::uint32_t playerSerial{};
};
static_assert(sizeof(AssistOtherBuffZocl) == 7);

struct AttackCounterReqClzo
{
    std::uint8_t attType{};
    std::uint8_t weaponPart{};
    std::uint16_t bulletSerial{};
    std::uint8_t pad{};
    std::int16_t targetX{};
    std::int16_t targetZ{};
};
static_assert(sizeof(AttackCounterReqClzo) == 9);

struct AttackSiegeReqClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::int16_t posX{};
    std::int16_t posZ{};
    std::uint8_t attPart{};
    std::uint16_t bulletSerial{};
    std::uint16_t effBtSerial{};
};
static_assert(sizeof(AttackSiegeReqClzo) == 12);

struct AttackFixedHitZocl
{
    std::uint32_t attackerSerial{};
    std::uint8_t attPart{};
    std::uint8_t hitFlag{};
    std::uint8_t dstId{};
    std::uint32_t dstSerial{};
    std::uint16_t damage{};
};
static_assert(sizeof(AttackFixedHitZocl) == 13);

struct AttackUnitDurZocl
{
    std::uint16_t partCode{};
    std::uint32_t targetSerial{};
    std::uint16_t ammoOrGauge{};
    std::uint8_t attPart{};
};
static_assert(sizeof(AttackUnitDurZocl) == 9);

struct AttackWeaponDurZocl
{
    std::uint8_t attPart{};
    std::uint16_t pad{};
    std::uint16_t durability{};
};
static_assert(sizeof(AttackWeaponDurZocl) == 5);

struct AttackBulletCountZocl
{
    std::uint16_t slot{};
    std::uint16_t count{};
};
static_assert(sizeof(AttackBulletCountZocl) == 4);

struct AttackConstraintErrZocl
{
    std::uint8_t reason{};
    std::uint16_t code{};
};
static_assert(sizeof(AttackConstraintErrZocl) == 3);

struct AttackCounterHpZocl
{
    std::uint8_t pad{};
    std::uint32_t newHp{};
};
static_assert(sizeof(AttackCounterHpZocl) == 5);

struct AttackStiffLockZocl
{
    std::uint8_t mode{};
    std::uint8_t id0{};
    std::uint32_t serial0{};
    std::uint8_t id1{};
    std::uint32_t serial1{};
};
static_assert(sizeof(AttackStiffLockZocl) == 11);

struct MapBindPointReqClzo
{
    std::int16_t npcIndex{};
};
static_assert(sizeof(MapBindPointReqClzo) == 2);

struct MapBindInfoZocl
{
    std::uint8_t pad{};
    std::uint32_t bindMapIndex{};
    std::uint32_t bindTimer{};
};
static_assert(sizeof(MapBindInfoZocl) == 9);

struct MapPortalCreateZocl
{
    std::uint16_t recIndex{};
    std::uint16_t objIndex{};
    std::uint32_t serial{};
    std::uint8_t reserved[19]{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(MapPortalCreateZocl) == 33);

struct ChatSpecialHeaderZocl
{
    std::uint8_t chatKind{};
    std::uint8_t flag{};
    std::uint32_t senderSerial{};
    char senderName[17]{};
    std::uint8_t raceCode{};
    std::uint8_t tag{};
    std::uint8_t textLen{};
};
static_assert(sizeof(ChatSpecialHeaderZocl) == 26);

struct ChatLeaderNotifyZocl
{
    char leaderName[17]{};
    std::uint8_t actionCode{};
};
static_assert(sizeof(ChatLeaderNotifyZocl) == 18);

#pragma pack(pop)
} // namespace synaptix::net::wire
