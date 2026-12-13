#pragma once

#include <cstdint>

namespace synaptix::net::wire
{
// Message [type, subType] opcodes verified against RF_Online_415.bin.c and ZoneServer IDA (ZoneProtocol.gen.h).
inline constexpr std::uint8_t kTypeSystem = 1;
inline constexpr std::uint8_t kTypeChat = 2;
inline constexpr std::uint8_t kTypeInit = 3;
inline constexpr std::uint8_t kTypeMove = 4;
inline constexpr std::uint8_t kTypeAttack = 5;
inline constexpr std::uint8_t kTypeItem = 7;
inline constexpr std::uint8_t kTypeMap = 8;
inline constexpr std::uint8_t kTypeEffect = 11;
inline constexpr std::uint8_t kTypeItemTrade = 12;
inline constexpr std::uint8_t kTypeInventory = 13;
inline constexpr std::uint8_t kTypeResource = 14;
inline constexpr std::uint8_t kTypeParty = 16;
inline constexpr std::uint8_t kTypeAssist = 17;
inline constexpr std::uint8_t kTypeTrade = 18;
inline constexpr std::uint8_t kTypeDungeon = 19;
inline constexpr std::uint8_t kTypeLogin = 21;
inline constexpr std::uint8_t kTypeAnimus = 22;
inline constexpr std::uint8_t kTypeUnit = 23;
inline constexpr std::uint8_t kTypeJournal = 24;
inline constexpr std::uint8_t kTypeHolySys = 25;
inline constexpr std::uint8_t kTypeVote = 26;
inline constexpr std::uint8_t kTypeGuild = 27;
inline constexpr std::uint8_t kTypeSiege = 28;
inline constexpr std::uint8_t kTypeUts = 30;
inline constexpr std::uint8_t kTypeBuddy = 31;
inline constexpr std::uint8_t kTypeTransportShip = 33;
inline constexpr std::uint8_t kTypeTrunk = 34;
inline constexpr std::uint8_t kTypeBossSms = 52;
inline constexpr std::uint8_t kTypePatriarch = 56;
inline constexpr std::uint8_t kTypePost = 58;
inline constexpr std::uint8_t kTypeNuclear = 60;
inline constexpr std::uint8_t kTypeDynamicPortal = 61;
inline constexpr std::uint8_t kTypeHolyGem = 62;
inline constexpr std::uint8_t kTypeHolyGuardian = 63;
inline constexpr std::uint8_t kTypeItemLock = 85;
inline constexpr std::uint8_t kTypeAntiTamper = 98;
inline constexpr std::uint8_t kTypeKeepAlive = 101;
inline constexpr std::uint8_t kTypeSpeedChallenge = 102;
inline constexpr std::uint8_t kTypeMountSystem = 250;

// LoginServer [21, x]
inline constexpr std::uint8_t kSubLoginAccountReq = 3;
inline constexpr std::uint8_t kSubLoginAccountRes = 4;
inline constexpr std::uint8_t kSubWorldListReq = 5;
inline constexpr std::uint8_t kSubWorldListRes = 6;
inline constexpr std::uint8_t kSubSelectWorldReq = 7;
inline constexpr std::uint8_t kSubSelectWorldRes = 8;
inline constexpr std::uint8_t kSubPushCloseReq = 9;
inline constexpr std::uint8_t kSubLoginCryptKeyReq = 12;
inline constexpr std::uint8_t kSubLoginCryptKey = 13;

// Anti-tamper [98, x] & Netlib [101/102, x]
inline constexpr std::uint8_t kSubSecureInit = 1;
inline constexpr std::uint8_t kSubSecureChallenge = 2;
inline constexpr std::uint8_t kSubSecureResponse = 3;
inline constexpr std::uint8_t kSubSecureResult = 4;
inline constexpr std::uint8_t kSubKeepAlive = 1;
inline constexpr std::uint8_t kSubSpeedChallenge = 2;
inline constexpr std::uint8_t kSubSpeedResponse = 3;

// System [1, x]
inline constexpr std::uint8_t kSubEnterWorldReq = 1;
inline constexpr std::uint8_t kSubEnterWorldRes = 2;
inline constexpr std::uint8_t kSubMoveoutReq = 6;
inline constexpr std::uint8_t kSubMoveoutRes = 7;
inline constexpr std::uint8_t kSubRegedCharReq = 8;
inline constexpr std::uint8_t kSubRegedCharRes = 9;
inline constexpr std::uint8_t kSubAddCharReq = 10;
inline constexpr std::uint8_t kSubAddCharRes = 11;
inline constexpr std::uint8_t kSubDelCharReq = 12;
inline constexpr std::uint8_t kSubDelCharRes = 13;
inline constexpr std::uint8_t kSubSelCharReq = 14;
inline constexpr std::uint8_t kSubSelCharRes = 15;
inline constexpr std::uint8_t kSubNotArrangedChar = 21;
inline constexpr std::uint8_t kSubAliveCharReq = 22;

// Map / Portal [8, x]
inline constexpr std::uint8_t kSubMovePortalReq = 1;
inline constexpr std::uint8_t kSubMovePortalRes = 2;

// Init / Spawn / Despawn [3, x] (RF_Online_415.bin.c:325529, 325851, 326807 & GateSession.h:108-119)
inline constexpr std::uint8_t kSubNewPosStartReq = 1;
inline constexpr std::uint8_t kSubNewPosStartRes = 2;
inline constexpr std::uint8_t kSubBaseDownloadReq = 3;
inline constexpr std::uint8_t kSubBaseDownloadRes = 4;
inline constexpr std::uint8_t kSubInvenDownloadReq = 5;
inline constexpr std::uint8_t kSubInvenDownloadRes = 6;
inline constexpr std::uint8_t kSubForceDownloadReq = 9;
inline constexpr std::uint8_t kSubSkillDownloadReq = 7;
inline constexpr std::uint8_t kSubQuestDownloadReq = 11;
inline constexpr std::uint8_t kSubQuestDownloadRes = 12;
inline constexpr std::uint8_t kSubSpecialDownloadReq = 13;
inline constexpr std::uint8_t kSubMacroReq = 49;
inline constexpr std::uint8_t kSubAmpDownloadReq = 54;
inline constexpr std::uint8_t kSubResListDownloadReq = 46;
inline constexpr std::uint8_t kSubMonsterCreate = 16;
inline constexpr std::uint8_t kSubAnimusCreate = 18;
inline constexpr std::uint8_t kSubTowerCreate = 19;
inline constexpr std::uint8_t kSubItemboxCreate = 20;
inline constexpr std::uint8_t kSubParkingUnitCreate = 21;
inline constexpr std::uint8_t kSubPlayerDestroy = 22;
inline constexpr std::uint8_t kSubPlayerDie = 23;
inline constexpr std::uint8_t kSubMonsterDestroy = 24;
inline constexpr std::uint8_t kSubItemboxDestroy = 28;
inline constexpr std::uint8_t kSubParkingUnitDestroy = 29;
inline constexpr std::uint8_t kSubOtherShapeReq = 30;
inline constexpr std::uint8_t kSubOtherShapeAll = 31;
inline constexpr std::uint8_t kSubOtherShapePart = 32;
inline constexpr std::uint8_t kSubOtherNewView = 36;
inline constexpr std::uint8_t kSubOtherMapOut = 39;
inline constexpr std::uint8_t kSubTrapDestroy = 210;
inline constexpr std::uint8_t kSubTrapCreate = 212;

// Movement [4, x]
inline constexpr std::uint8_t kSubMoveReq = 1;
inline constexpr std::uint8_t kSubRealMoveReq = 2;
inline constexpr std::uint8_t kSubMoveErrorRes = 3;
inline constexpr std::uint8_t kSubPlayerMove = 4;
inline constexpr std::uint8_t kSubMonsterMove = 5;
inline constexpr std::uint8_t kSubPlayerFixPos = 9;
inline constexpr std::uint8_t kSubMonsterFixPos = 11;
inline constexpr std::uint8_t kSubItemBoxFixPos = 15;
inline constexpr std::uint8_t kSubParkingUnitFixPos = 16;
inline constexpr std::uint8_t kSubPlayerStopReq = 19;
inline constexpr std::uint8_t kSubPlayerStopInform = 20;
inline constexpr std::uint8_t kSubPlayerRealMove = 21;
inline constexpr std::uint8_t kSubMonsterRealMove = 22;
inline constexpr std::uint8_t kSubGotoBasePortalReq = 26;
inline constexpr std::uint8_t kSubGotoBasePortalRes = 27;
inline constexpr std::uint8_t kSubGotoAvatorReq = 28;
inline constexpr std::uint8_t kSubOtherShapeAllMove = 28;
inline constexpr std::uint8_t kSubGotoAvatorRes = 29;
inline constexpr std::uint8_t kSubOtherShapePartMove = 29;
inline constexpr std::uint8_t kSubTrapFixPos = 125;

inline constexpr std::uint32_t kDefaultZoneProtocolVersion = 126455; // ZoneServer_Regular_1_0_x64.exe (R-NET-01 §3)
inline constexpr std::uint32_t kNativeProtocolVersion = 100644;      // 4GAMEID variant
inline constexpr const char* kNativeVerCheckKey = "4ec74e3e8d40705eaf389410eb131999";

#pragma pack(push, 1)

struct LauncherLoginAccountRequest
{
    char encUser[13]{};
    char encPass[13]{};
    char plainUser[13]{};
    char plainPass[13]{};
    std::uint8_t trailingZero{};
};
static_assert(sizeof(LauncherLoginAccountRequest) == 53);

struct LoginCryptKeyInform
{
    std::uint8_t plusKey{};
    std::uint8_t xorKey{};
};
static_assert(sizeof(LoginCryptKeyInform) == 2);

struct LoginAccountRequest
{
    char accountId[51]{};
    char password[33]{};
    std::uint8_t serverType{};
    std::uint8_t tail85[257]{};
};
static_assert(sizeof(LoginAccountRequest) == 342);

struct LoginAccountResult
{
    std::uint8_t retCode{};
    std::uint32_t accountSerial{};
    std::uint8_t reserved[45]{};
};
static_assert(sizeof(LoginAccountResult) == 50);

struct SelectWorldRequest
{
    std::uint16_t worldIndex{};
};
static_assert(sizeof(SelectWorldRequest) == 2);

struct SelectWorldResult
{
    std::uint8_t retCode{};
    std::uint32_t gateIp{};
    std::uint16_t gatePort{};
    std::uint32_t masterKey[4]{};
};
static_assert(sizeof(SelectWorldResult) == 23);

struct AhnHsTransBuffer
{
    std::uint8_t buffer[400]{};
    std::uint16_t length{};
};
static_assert(sizeof(AhnHsTransBuffer) == 402);

struct SpeedChallengePayload
{
    std::uint32_t key[4]{};
};
static_assert(sizeof(SpeedChallengePayload) == 16);

struct EnterWorldRequestZone
{
    std::uint32_t accountSerial{};
    std::uint32_t masterKey[4]{};
    std::uint8_t fullMode{};
    std::uint32_t protocolVer{};
    char clientVerCheckKey[33]{};
};
static_assert(sizeof(EnterWorldRequestZone) == 58);

struct EnterWorldResultZone
{
    std::uint8_t result{};
    std::uint8_t userGrade{};
    std::uint8_t svrType{};
};
static_assert(sizeof(EnterWorldResultZone) == 3);

struct EquipKeySmall
{
    std::int16_t itemIndex{};
};
static_assert(sizeof(EquipKeySmall) == 2);

struct RegedAvatorDb
{
    char avatorName[17]{};
    std::uint32_t recordNum{};
    std::uint8_t raceSexCode{};
    std::uint8_t slotIndex{};
    char classCode[5]{};
    std::uint8_t level{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
    std::uint32_t baseShape{};
    EquipKeySmall equipKey[8]{};
    std::uint8_t equipLv[8]{};
    std::uint32_t lastConnTime{};
};
static_assert(sizeof(RegedAvatorDb) == 69);

struct RegedCharResultZone
{
    std::uint8_t retCode{};
    std::uint8_t charNum{};
    std::int32_t lockType[3]{};
    RegedAvatorDb regedList[3]{};
};
static_assert(sizeof(RegedCharResultZone) == 221);

struct SelCharRequestZone
{
    std::uint8_t slotIndex{};
};
static_assert(sizeof(SelCharRequestZone) == 1);

struct SelCharResultZone
{
    std::uint8_t retCode{};
    std::uint8_t slotIndex{};
    std::uint32_t worldSerial{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
};
static_assert(sizeof(SelCharResultZone) == 14);

struct AddCharRequestZone
{
    std::uint8_t slotIndex{};
    char charName[17]{};
    std::uint8_t raceSexCode{};
    char classCode[4]{};
    std::uint8_t pad{};
    std::uint32_t baseShape{};
};
static_assert(sizeof(AddCharRequestZone) == 28);

struct AddCharResultZone
{
    std::uint8_t retCode{};
    std::uint8_t slotIndex{};
};
static_assert(sizeof(AddCharResultZone) == 2);

struct DelCharRequestZone
{
    std::uint8_t slotIndex{};
};
static_assert(sizeof(DelCharRequestZone) == 1);

struct DelCharResultZone
{
    std::uint8_t retCode{};
    std::uint8_t slotIndex{};
};
static_assert(sizeof(DelCharResultZone) == 2);

struct BaseDownloadEquip
{
    std::int8_t tableCode{};
    std::uint16_t itemIndex{};
    std::uint32_t uptInfo{};
    std::uint8_t csMethod{};
    std::uint32_t t{};
};
static_assert(sizeof(BaseDownloadEquip) == 12);

struct BaseDownloadEmbellish
{
    std::int8_t tableCode{};
    std::uint16_t itemIndex{};
    std::uint16_t num{};
    std::int8_t clientIndex{};
    std::uint8_t csMethod{};
    std::uint32_t t{};
};
static_assert(sizeof(BaseDownloadEmbellish) == 11);

// Vanilla 4.15 BaseDownloadResult (274 bytes)
struct BaseDownloadResultVanilla
{
    std::uint8_t retCode{};
    std::uint16_t zoneIndex{};
    std::uint32_t expRate{};
    std::uint16_t classHistory[3]{};
    std::uint32_t hp{};
    std::uint32_t sp{};
    std::uint32_t fp{};
    double pvpPoint{};
    double pvpCashBag{};
    double pvpTempCash{};
    std::uint32_t pvpRank{};
    std::uint8_t pvpClass{};
    std::uint8_t plusKey{};
    std::uint16_t xorKey{};
    std::uint32_t maxHp{};
    std::uint32_t maxSp{};
    std::uint32_t maxFp{};
    std::uint16_t mapIndex{};
    float pos[3]{};
    BaseDownloadEquip equipList[8]{};
    BaseDownloadEmbellish embellishList[7]{};
    std::uint8_t holyMasterState{};
    std::uint32_t guildSerial{};
    std::uint8_t guildGrade{};
    std::uint8_t effectValue[2]{};
    std::uint8_t useTrunkSlotNum{};
    std::uint32_t maxDp{};
    std::uint32_t dp{};
    std::uint8_t honorGuildRank{};
};
static_assert(sizeof(BaseDownloadResultVanilla) == 274);

struct MoveRequestClzo
{
    std::uint8_t moveType{};
    float cur[3]{};
    std::uint32_t serial{};
    std::int16_t tar[2]{};
    std::uint8_t direct{};
};
static_assert(sizeof(MoveRequestClzo) == 22);

struct RealMoveRequestClzo
{
    std::uint32_t serial{};
    float cur[3]{};
};
static_assert(sizeof(RealMoveRequestClzo) == 16);

struct MoveErrorResultZocl
{
    std::uint8_t errCode{};
    float cur[3]{};
};
static_assert(sizeof(MoveErrorResultZocl) == 13);

struct PlayerMoveZocl
{
    std::uint32_t serial{};
    std::int16_t cur[3]{};
    std::int16_t tar[2]{};
    std::int16_t addSpeed{};
    std::uint8_t direct{};
};
static_assert(sizeof(PlayerMoveZocl) == 17);

struct MonsterMoveZocl
{
    std::uint32_t serial{};
    std::int16_t cur[3]{};
    std::int16_t tar[2]{};
};
static_assert(sizeof(MonsterMoveZocl) == 14);

struct PlayerFixPositionZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t equipVer{};
    std::uint8_t raceCode{};
    std::int16_t cur[3]{};
    std::uint16_t lastEffectCode{};
    std::uint64_t stateFlag{};
    std::uint64_t stateFlagEx{};
    std::uint8_t color{};
};
static_assert(sizeof(PlayerFixPositionZocl) == 34);

struct MonsterFixPositionZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t lastEffectCode{};
    std::int16_t cur[3]{};
    std::uint8_t yAngle{};
    std::uint16_t stateInfo{};
};
static_assert(sizeof(MonsterFixPositionZocl) == 19);

struct PlayerRealMoveZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t equipVer{};
    std::uint8_t raceCode{};
    std::int16_t cur[3]{};
    std::int16_t tar[2]{};
    std::uint16_t lastEffectCode{};
    std::uint64_t stateFlag{};
    std::uint64_t stateFlagEx{};
    std::int16_t addSpeed{};
    std::uint8_t direct{};
    std::uint8_t color{};
};
static_assert(sizeof(PlayerRealMoveZocl) == 41);

struct MonsterRealMoveZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t lastEffectCode{};
    std::int16_t cur[3]{};
    std::int16_t tar[2]{};
    std::uint16_t stateInfo{};
};
static_assert(sizeof(MonsterRealMoveZocl) == 22);

struct MonsterCreateZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
    std::uint8_t yAngle{};
    std::uint16_t stateInfo{};
};
static_assert(sizeof(MonsterCreateZocl) == 17);

struct PlayerDestroyZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint8_t state{};
};
static_assert(sizeof(PlayerDestroyZocl) == 7);

struct PlayerDieZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
};
static_assert(sizeof(PlayerDieZocl) == 6);

struct MonsterDestroyZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint8_t destroyCode{};
};
static_assert(sizeof(MonsterDestroyZocl) == 7);

struct PlayerStopZocl
{
    std::uint32_t serial{};
    std::int16_t cur[3]{};
};
static_assert(sizeof(PlayerStopZocl) == 10);

struct OtherShapeModel
{
    std::uint16_t partIndex{};
    std::uint8_t lv{};
};
static_assert(sizeof(OtherShapeModel) == 3);

struct OtherShapeAllZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t equipVer{};
    std::uint8_t cashChangeStateFlag{};
    std::uint8_t recIndex{};
    std::uint8_t faceIndex{};
    std::uint8_t hairIndex{};
    OtherShapeModel modelPerPart[8]{};
    std::uint8_t userGrade{};
    std::uint32_t guildSerial{};
    char name[17]{};
    std::uint8_t color{};
    std::uint8_t honorGuildRank{};
    std::uint8_t specialPart{};
    std::uint8_t frameIndex{};
    std::uint8_t unitPartIndex[6]{};
};
static_assert(sizeof(OtherShapeAllZocl) == 68);

struct OtherShapeRequestClzo
{
    std::uint16_t index{};
    std::uint8_t reqType{};
    std::uint8_t cashChangeStateFlag{};
};
static_assert(sizeof(OtherShapeRequestClzo) == 4);

struct OtherShapePartZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t equipVer{};
    std::uint8_t cashChangeStateFlag{};
    OtherShapeModel modelPerPart[8]{};
    std::uint8_t honorGuildRank{};
    std::uint8_t specialPart{};
    std::uint8_t frameIndex{};
    std::uint8_t unitPartIndex[6]{};
};
static_assert(sizeof(OtherShapePartZocl) == 42);

struct OtherNewViewZocl
{
    std::uint16_t index{};
    std::uint32_t serial{};
    std::uint16_t equipVer{};
    std::int16_t pos[3]{};
    std::uint8_t raceCode{};
    std::uint8_t viewType{};
    std::uint64_t stateFlag{};
    std::uint64_t stateFlagEx{};
    std::uint16_t lastEffectCode{};
    std::uint8_t color{};
};
static_assert(sizeof(OtherNewViewZocl) == 35);

struct MovePortalRequestClzo
{
    std::uint8_t portalIndex{};
    std::uint16_t consumeItemSerial[3]{};
};
static_assert(sizeof(MovePortalRequestClzo) == 7);

struct MovePortalResultZocl
{
    std::uint8_t retCode{};
    std::uint8_t mapIndex{};
    float startPos[3]{};
    std::uint8_t zoneCode{};
};
static_assert(sizeof(MovePortalResultZocl) == 15);

struct GotoBasePortalRequestClzo
{
    std::uint16_t itemSerial{};
};
static_assert(sizeof(GotoBasePortalRequestClzo) == 2);

struct GotoBasePortalResultZocl
{
    std::uint8_t retCode{};
    std::uint8_t mapCode{};
    std::int16_t pos[3]{};
};
static_assert(sizeof(GotoBasePortalResultZocl) == 8);

struct GotoAvatorRequestClzo
{
    char avatorName[17]{};
};
static_assert(sizeof(GotoAvatorRequestClzo) == 17);

struct GotoAvatorResultZocl
{
    std::uint8_t retCode{};
    std::uint8_t mapCode{};
    float startPos[3]{};
    std::uint8_t mapInType{};
};
static_assert(sizeof(GotoAvatorResultZocl) == 15);

struct ChrIdWire
{
    std::uint8_t id{};
    std::uint16_t index{};
    std::uint32_t serial{};
};
static_assert(sizeof(ChrIdWire) == 7);

struct ItemBoxCreateZocl
{
    std::uint8_t itemTableCode{};
    std::uint16_t itemRecIndex{};
    std::uint8_t amount{};
    std::uint16_t boxIndex{};
    std::uint32_t ownerSerial{};
    ChrIdWire dumper{};
    std::uint8_t state{};
    std::int16_t pos[3]{};
    std::uint8_t throwerRace{};
};
static_assert(sizeof(ItemBoxCreateZocl) == 25);

struct ItemBoxDestroyZocl
{
    std::uint16_t index{};
};
static_assert(sizeof(ItemBoxDestroyZocl) == 2);

struct ItemBoxFixPositionZocl
{
    std::uint8_t itemTableCode{};
    std::uint16_t itemRecIndex{};
    std::uint8_t amount{};
    std::uint16_t boxIndex{};
    std::uint32_t ownerSerial{};
    std::int16_t pos[3]{};
    std::uint8_t state{};
    std::uint8_t throwerRace{};
};
static_assert(sizeof(ItemBoxFixPositionZocl) == 18);

struct ParkingUnitCreateZocl
{
    std::uint16_t objIndex{};
    std::uint32_t objSerial{};
    std::uint8_t createType{};
    std::uint8_t frame{};
    std::uint8_t part[6]{};
    std::uint32_t ownerSerial{};
    std::int16_t pos[3]{};
    std::uint8_t transDistCode{};
};
static_assert(sizeof(ParkingUnitCreateZocl) == 25);

struct ParkingUnitDestroyZocl
{
    std::uint16_t objIndex{};
    std::uint32_t objSerial{};
    std::uint8_t destroyCode{};
};
static_assert(sizeof(ParkingUnitDestroyZocl) == 7);

struct ParkingUnitFixPositionZocl
{
    std::uint16_t objIndex{};
    std::uint32_t objSerial{};
    std::uint8_t frame{};
    std::uint8_t part[6]{};
    std::int16_t pos[3]{};
    std::uint32_t masterSerial{};
};
static_assert(sizeof(ParkingUnitFixPositionZocl) == 23);

struct TrapCreateZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
    std::uint32_t masterSerial{};
    std::uint8_t raceCode{};
};
static_assert(sizeof(TrapCreateZocl) == 19);

struct TrapDestroyZocl
{
    std::uint32_t serial{};
    std::uint8_t destroyCode{};
};
static_assert(sizeof(TrapDestroyZocl) == 5);

struct TrapFixPositionZocl
{
    std::uint16_t recIndex{};
    std::uint16_t index{};
    std::uint32_t serial{};
    std::int16_t cur[3]{};
    std::uint16_t compLeftSec{};
    std::uint32_t masterSerial{};
    std::uint8_t transpar{};
    std::uint8_t raceCode{};
};
static_assert(sizeof(TrapFixPositionZocl) == 22);

#pragma pack(pop)
} // namespace synaptix::net::wire
