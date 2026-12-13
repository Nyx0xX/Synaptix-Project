#pragma once

#include "core/Result.h"
#include "net/CryptFrame.h"
#include "net/DefaultSet.h"
#include "net/PacketCodecs.h"
#include "net/TcpTransport.h"
#include "net/VcAes.h"

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace synaptix::net
{
enum class ZoneState
{
    Disconnected,
    SecureInitSent,
    ResponseSent,
    EnterWorldSent,
    InWorld,
    CharListSent,
    CharListReceived,
    SelCharSent,
    FieldDownloadSent,
    FieldReady,
    Rejected,
};

struct CharacterSlotSummary
{
    std::string name;
    std::uint32_t recordNum = 0;
    std::uint8_t raceSexCode = 0;
    std::uint8_t slotIndex = 0;
    std::string classCode;
    std::uint8_t level = 0;
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::uint32_t baseShape = 0;
    std::array<std::int16_t, 8> equipKey{-1, -1, -1, -1, -1, -1, -1, -1};
    std::array<std::uint8_t, 8> equipLv{};
};

struct ZoneConnectedEvent
{
    std::uint32_t worldSerial = 0;
    BaseDownloadState base;
};

struct VitalsChangedEvent
{
    std::optional<std::uint32_t> hp;
    std::optional<std::uint32_t> sp;
    std::optional<std::uint32_t> fp;
    std::optional<std::uint32_t> dp;
    std::optional<std::uint32_t> maxHp;
    std::optional<std::uint32_t> maxSp;
    std::optional<std::uint32_t> maxFp;
    std::optional<std::uint32_t> maxDp;
};

struct RawZoneMessageEvent
{
    std::uint8_t type = 0;
    std::uint8_t subType = 0;
    std::vector<std::uint8_t> payload;
};

struct MapChangedEvent
{
    std::uint16_t newMapIndex = 0;
    core::Vec3 position{};
    std::uint8_t mapInMode = 3;
};

using ZoneEventPayload = std::variant<ZoneConnectedEvent, MapChangedEvent, ActorMoveEvent, ActorStopEvent,
                                      ActorDespawnEvent, ActorDieEvent, MoveErrorEvent, VitalsChangedEvent,
                                      AttackGenResult, AttackSkillResult, AttackForceResult, BuffStateEvent,
                                      OtherShapeEvent, ItemLockStateEvent, ItemLockErrorEvent, MountStateEvent,
                                      ChatMessageEvent, CharCreatedEvent, CharDeletedEvent, InvenDownloadEvent,
                                      QuestDownloadEvent, PartyMemberEvent, GuildStateEvent, ChipWarStateEvent,
                                      ItemBoxCreateEvent, ItemBoxDestroyEvent, LootResultEvent, EquipResultEvent,
                                      ShopResultEvent, CurrencyDeltaEvent, PartyInviteEvent, QuestProgressEvent,
                                      BuddyEvent, GuildExtendedEvent, VoteEvent, PatriarchEvent, DungeonEvent,
                                      PostEvent, NuclearEvent, WorldObjectNoticeEvent, SiegeEvent, AnimusEvent,
                                      UnitEvent, TransportShipEvent, BossSmsEvent, WorldEffectEvent,
                                      NotifyEvent, BillingEvent, AssistExtendedEvent, CombatExtendedEvent,
                                      MapExtendedEvent, ChatExtendedEvent, PartyExtendedEvent, HskWarEvent,
                                      BattleDungeonEvent, TrunkEvent, TradeP2pEvent, UtsEvent, ItemCraftEvent,
                                      ResourceEvent, CashShopEvent, ItemArrangementEvent, JournalWave4Event,
                                      StoreWave4Event, PositionWave4Event, GuildWave4Event, MoveoutUserEvent,
                                      ServerNotifyEvent, NotArrangedCharListEvent, AliveCharResultEvent,
                                      ForceDownloadEvent, UnitDownloadEvent, AnimusDownloadEvent,
                                      ObjectDestroyWave7Event, LinkerDownloadEvent, MacroDownloadEvent,
                                      AmpDownloadEvent, AnimusMoveEvent, ItemDeleteUseEvent,
                                      ItemActorEffectSpawnEvent, RawZoneMessageEvent>;

struct ZoneEvent
{
    ZoneEventPayload data;
};

struct NetSessionStats
{
    std::array<std::uint64_t, 256> packetsDecodedByType{};
    std::uint64_t unknownPacketsDropped = 0;
    std::uint64_t malformedPacketsDropped = 0;
    std::uint64_t rateLimitedPacketsDropped = 0;
    std::uint32_t lastPingMs = 0;
    std::uint32_t avgPingMs = 0;
    std::uint32_t minPingMs = 0;
    std::uint32_t maxPingMs = 0;
    std::uint64_t pingSamples = 0;
    std::string lastErrorDetail;
};

struct ZoneSessionConfig
{
    WireMode wireMode = WireMode::Vanilla415;
    bool directEnterWorld = true; // Native PH/Korea sends [1,1] directly; false tests [98,1..4]
    std::uint32_t protocolVer = wire::kDefaultZoneProtocolVersion; // 126455 for ZoneServer_Regular_1_0_x64.exe
    bool autoSelectChar = true;
    std::uint8_t preferredSlot = 0;
    bool autoRequestShapes = true;
    std::uint64_t keepAliveIntervalMs = 2500; // Native idle keepalive (`> 2500 ms` -> `[101, 1]`)
    // Server speedhack check rejects `< 4500 ms` and accepts `>= 4700 ms`; native waits `> 5000 ms`.
    std::uint64_t speedChallengeDelayMs = 5000;
    bool enableOutboundRateLimit = true;
    std::uint32_t outboundBucketCapacity = 32;
    std::uint32_t outboundTokensPerSec = 24;
};

// State machine for native RF Online 4.15 ZoneServer AES-192-CBC channel:
// `[98,1..4]` -> `[1,1..15]` -> `[3,1/4/5]` + periodic `[101,1]` keepalive & delayed `[102,2]->[102,3]` challenge.
class ZoneSession
{
public:
    explicit ZoneSession(ITransport& transport, ZoneSessionConfig config = {});

    [[nodiscard]] core::Result<void> BeginConnect(const DefaultSetData& handoff, std::uint64_t nowMs);
    [[nodiscard]] core::Result<void> SelectCharacter(std::uint8_t slotIndex);
    [[nodiscard]] core::Result<void> SendCreateCharacter(const CharCreateRequest& req);
    [[nodiscard]] core::Result<void> SendDeleteCharacter(std::uint8_t slotIndex);
    [[nodiscard]] core::Result<void> Tick(std::uint64_t nowMs);

    [[nodiscard]] core::Result<void> SendMoveRequest(const MoveRequest& req);
    [[nodiscard]] core::Result<void> SendRealMoveRequest(const RealMoveRequest& req);
    [[nodiscard]] core::Result<void> SendPlayerStopRequest(const RealMoveRequest& req);
    [[nodiscard]] core::Result<void> SendChatMap(std::string_view text);
    [[nodiscard]] core::Result<void> SendChatGmNotice(std::string_view text);
    [[nodiscard]] core::Result<void> SendChatCheat(std::string_view command);
    [[nodiscard]] core::Result<void> SendChatMessage(ChatChannel channel, std::string_view text,
                                                     std::string_view targetName = {});
    [[nodiscard]] core::Result<void> SendMovePortalRequest(std::uint8_t portalIndex);
    [[nodiscard]] core::Result<void> SendGotoBasePortalRequest(std::uint16_t itemSerial = 0xFFFFu);
    [[nodiscard]] core::Result<void> SendGotoAvatorRequest(std::string_view avatorName);
    [[nodiscard]] core::Result<void> SendOtherShapeRequest(std::uint16_t index, std::uint8_t reqType = 0,
                                                           std::uint8_t cashChangeStateFlag = 0);
    [[nodiscard]] core::Result<void> SendItemLockAction(const ItemLockActionCmd& cmd);
    [[nodiscard]] core::Result<void> SendItemLockQuery();
    [[nodiscard]] core::Result<void> SendCancelContinuousEffect(std::uint8_t contType, std::uint16_t effectCode,
                                                                std::uint32_t rawCode);
    [[nodiscard]] core::Result<void> SendAttackGenRequest(const AttackGenRequest& req);
    [[nodiscard]] core::Result<void> SendAttackSkillRequest(const AttackSkillRequest& req);
    [[nodiscard]] core::Result<void> SendAttackForceRequest(const AttackForceRequest& req);
    [[nodiscard]] core::Result<void> SendAttackUnitRequest(const AttackUnitRequest& req);
    [[nodiscard]] core::Result<void> SendLootItem(std::uint16_t itemIndex, std::uint16_t itemSerial);
    [[nodiscard]] core::Result<void> SendDropItem(std::uint8_t storageCode, std::uint16_t itemSerial,
                                                  std::uint8_t overlapNum = 1);
    [[nodiscard]] core::Result<void> SendEquipPart(std::uint8_t storageCode, std::uint16_t itemSerial);
    [[nodiscard]] core::Result<void> SendOffPart(std::uint8_t partType, std::uint16_t itemSerial);
    [[nodiscard]] core::Result<void> SendShopBuy(std::uint16_t storeIndex, std::span<const ShopOrderEntry> orders,
                                                 std::uint32_t npcSerial = 0);
    [[nodiscard]] core::Result<void> SendShopSell(std::uint16_t storeIndex, std::span<const ShopOrderEntry> orders,
                                                  std::uint32_t npcSerial = 0);
    [[nodiscard]] core::Result<void> SendShopRepairAll(std::uint16_t storeIndex);
    [[nodiscard]] core::Result<void> SendStorageMove(std::uint8_t storageCode, std::uint16_t srcSerial,
                                                     std::uint16_t dstSerial);
    [[nodiscard]] core::Result<void> SendTradeOk(const std::array<std::uint32_t, 4>& tradeSeed);
    [[nodiscard]] core::Result<void> SendPartyInvite(std::uint16_t dstIndex);
    [[nodiscard]] core::Result<void> SendPartyJoinAnswer(bool accept, std::uint16_t inviterIndex,
                                                         std::uint32_t inviterSerial = 0);
    [[nodiscard]] core::Result<void> SendPartyLeave();
    [[nodiscard]] core::Result<void> SendQuestAccept(std::uint32_t questCode, std::uint32_t npcSerial = 0);
    [[nodiscard]] core::Result<void> SendGuildEstablish(std::string_view guildName);
    [[nodiscard]] core::Result<void> SendGuildApply(std::string_view guildName);
    [[nodiscard]] core::Result<void> SendGuildLeave();
    [[nodiscard]] core::Result<void> SendGuildApplierList();
    [[nodiscard]] core::Result<void> SendGuildEmblem(std::uint32_t emblemCode);
    [[nodiscard]] core::Result<void> SendBuddyList();
    [[nodiscard]] core::Result<void> SendBuddyAdd(std::int16_t dstIndex, std::uint32_t dstSerial,
                                                  std::string_view dstName);
    [[nodiscard]] core::Result<void> SendBuddyAddAnswer(bool accept, std::int16_t reqIndex, std::uint32_t reqSerial);
    [[nodiscard]] core::Result<void> SendBuddyDelete(std::uint32_t buddySerial);
    [[nodiscard]] core::Result<void> SendVoteChat(std::uint8_t targetScope, std::string_view message);
    [[nodiscard]] core::Result<void> SendPatriarchVote(std::uint32_t candidateSerial);
    [[nodiscard]] core::Result<void> SendPatriarchCandidateList();
    [[nodiscard]] core::Result<void> SendPatriarchRankList();
    [[nodiscard]] core::Result<void> SendPatriarchAppoint(std::uint8_t slot, std::string_view charName);
    [[nodiscard]] core::Result<void> SendPatriarchSetTaxRate(std::uint8_t taxRate);
    [[nodiscard]] core::Result<void> SendPatriarchPunish(std::uint8_t mode, std::string_view charName);
    [[nodiscard]] core::Result<void> SendPatriarchHistory();
    [[nodiscard]] core::Result<void> SendPostList();
    [[nodiscard]] core::Result<void> SendPostSend(std::string_view receiver, std::string_view title,
                                                  std::string_view content, std::uint16_t itemSerial = 0xFFFFu,
                                                  std::uint8_t itemAmount = 0, std::uint32_t gold = 0);
    [[nodiscard]] core::Result<void> SendPostRead(std::uint32_t mailSerial);
    [[nodiscard]] core::Result<void> SendPostDelete(std::uint32_t mailSerial);
    [[nodiscard]] core::Result<void> SendPostReturn(std::uint32_t mailSerial);
    [[nodiscard]] core::Result<void> SendPostRecvItem(std::uint32_t mailSerial);
    [[nodiscard]] core::Result<void> SendNuclearItem(std::uint16_t itemSerial);
    [[nodiscard]] core::Result<void> SendNuclearTarget(const core::Vec3& target);
    [[nodiscard]] core::Result<void> SendDynamicPortalUse(std::uint32_t portalSerial, std::uint8_t destIndex);
    [[nodiscard]] core::Result<void> SendSiegeEnter(std::int16_t kitSerial);
    [[nodiscard]] core::Result<void> SendSiegeExit();
    [[nodiscard]] core::Result<void> SendAnimusMode(std::uint8_t mode);
    [[nodiscard]] core::Result<void> SendAnimusTarget(std::uint8_t dstId, std::uint16_t dstIndex,
                                                      std::uint32_t dstSerial);
    [[nodiscard]] core::Result<void> SendUnitBuyFrame(std::uint8_t frameCode, std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendUnitSellFrame(std::uint8_t slot, std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendUnitTune(std::uint8_t frameCode, std::uint32_t npcSerial,
                                                  std::span<const UnitPartChoice> parts);
    [[nodiscard]] core::Result<void> SendUnitSell(std::uint8_t slot, std::uint32_t npcSerial, std::uint32_t keySerial);
    [[nodiscard]] core::Result<void> SendUnitBulletFill(std::uint8_t frameCode, std::uint32_t npcSerial,
                                                        std::span<const UnitPartChoice> bullets);
    [[nodiscard]] core::Result<void> SendUnitDelivery(std::uint8_t slot, std::uint32_t npcSerial, std::int16_t x,
                                                      std::int16_t y, std::int16_t z, std::uint32_t unitKeySerial);
    [[nodiscard]] core::Result<void> SendUnitReturn();
    [[nodiscard]] core::Result<void> SendUnitBoardLeave();
    [[nodiscard]] core::Result<void> SendUnitBooster(std::int16_t x, std::int16_t y, std::int16_t z);
    [[nodiscard]] core::Result<void> SendUnitWeaponUpgrade(std::uint8_t slot, std::uint8_t param,
                                                           std::uint8_t partType);
    [[nodiscard]] core::Result<void> SendBossSms(std::string_view message);
    [[nodiscard]] core::Result<void> SendEventClassRefine(std::int16_t classIdx, std::uint8_t selectIdx);
    [[nodiscard]] core::Result<void> SendEventSelectReward(std::uint32_t itemIdx,
                                                           const std::array<std::uint8_t, 5>& parts);
    [[nodiscard]] core::Result<void> SendUnitMount(std::uint8_t slot, std::uint32_t keySerial);
    [[nodiscard]] core::Result<void> SendUnitDismount(std::uint8_t slot, std::uint32_t keySerial);
    [[nodiscard]] core::Result<void> SendAnimusSummon(std::uint32_t itemSerial, std::uint16_t x, std::uint16_t z);
    [[nodiscard]] core::Result<void> SendAnimusRecall();
    [[nodiscard]] core::Result<void> SendMineStart(std::uint8_t mineArea, std::uint8_t oreType, std::int16_t posCode);
    [[nodiscard]] core::Result<void> SendAssistCastForce(std::uint16_t forceItemSerial, std::uint8_t dstId,
                                                         std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                         const std::array<std::uint16_t, 3>& crc = {});
    [[nodiscard]] core::Result<void> SendAssistCastSkill(std::uint8_t skillIdx, std::uint8_t dstId,
                                                         std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                         const std::array<std::uint16_t, 3>& crc = {});
    [[nodiscard]] core::Result<void> SendAssistCastClassSkill(std::uint16_t classSkillIdx, std::uint8_t dstId,
                                                              std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                              const std::array<std::uint16_t, 3>& crc = {});
    [[nodiscard]] core::Result<void> SendAssistTowerBuild(std::uint16_t kitItemSerial, const core::Vec3& pos,
                                                          std::uint16_t kitIdx,
                                                          std::span<const std::uint16_t> matSerials = {});
    [[nodiscard]] core::Result<void> SendAssistTowerDestroy(std::uint32_t towerSerial);
    [[nodiscard]] core::Result<void> SendAssistTrapDeploy(std::uint16_t itemSerial, const core::Vec3& pos,
                                                          std::uint16_t trapIdx,
                                                          const std::array<std::uint16_t, 3>& crc = {});
    [[nodiscard]] core::Result<void> SendAssistTrapDisarm(std::uint32_t trapSerial, std::uint16_t disarmItemSerial);
    [[nodiscard]] core::Result<void> SendAssistRecallAnswer(std::uint16_t callerIndex, bool accept);
    [[nodiscard]] core::Result<void> SendAttackCounter(std::uint8_t attType, std::uint8_t weaponPart,
                                                       std::uint16_t bulletSerial, std::int16_t targetX,
                                                       std::int16_t targetZ);
    [[nodiscard]] core::Result<void> SendAttackSiege(std::uint8_t dstId, std::uint16_t dstIdx, std::int16_t posX,
                                                     std::int16_t posZ, std::uint8_t attPart,
                                                     std::uint16_t bulletSerial, std::uint16_t effBtSerial = 0xFFFFu);
    [[nodiscard]] core::Result<void> SendMapBindPoint(std::int16_t npcIndex);
    [[nodiscard]] core::Result<void> SendMapRecall(std::uint16_t targetIndex);

    // Wave-3 Part B: Party [16], HSK [25], BattleDungeon [35]
    [[nodiscard]] core::Result<void> SendPartyApply(std::uint16_t bossIndex);
    [[nodiscard]] core::Result<void> SendPartyJoinAccept(std::uint16_t applicantIndex, std::uint32_t applicantSerial);
    [[nodiscard]] core::Result<void> SendPartyKick(std::uint32_t targetSerial);
    [[nodiscard]] core::Result<void> SendPartyLeaderTransfer(std::uint32_t newLeaderSerial);
    [[nodiscard]] core::Result<void> SendPartyLock(bool locked);
    [[nodiscard]] core::Result<void> SendPartyLootShare(std::uint8_t lootShareMode);
    [[nodiscard]] core::Result<void> SendPartyRemoteInvite(std::string_view targetName);
    [[nodiscard]] core::Result<void> SendPartyRemoteInviteAnswer(bool accept, std::uint16_t bossIndex,
                                                                 std::uint32_t bossSerial);
    [[nodiscard]] core::Result<void> SendHskMineWarp();
    [[nodiscard]] core::Result<void> SendBattleDungeonOpenGate(std::uint32_t keyItemSerial);
    [[nodiscard]] core::Result<void> SendBattleDungeonEnter(std::uint16_t gateIndex, std::uint32_t gateSerial);

    // Wave-3 Part B: Trunk [34], Trade P2P [18], UTS [30], Item [7], Resource [14], CashShop [57]
    [[nodiscard]] core::Result<void> SendTrunkCreatePassword(std::string_view password, std::uint8_t hintIdx,
                                                             std::string_view hintAnswer);
    [[nodiscard]] core::Result<void> SendTrunkLogin(std::string_view password);
    [[nodiscard]] core::Result<void> SendTrunkChangePassword(std::string_view oldPassword, std::string_view newPassword,
                                                             std::uint8_t hintIdx, std::string_view hintAnswer);
    [[nodiscard]] core::Result<void> SendTrunkExtend();
    [[nodiscard]] core::Result<void> SendTrunkMove(std::uint8_t srcStore, std::uint8_t dstStore,
                                                   std::uint16_t itemSerial, std::uint8_t dstSlot);
    [[nodiscard]] core::Result<void> SendTrunkSwap(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                   std::uint8_t dstStore, std::uint16_t dstSerial);
    [[nodiscard]] core::Result<void> SendTrunkMoneyIo(bool deposit, std::uint32_t dalant, std::uint32_t gold);
    [[nodiscard]] core::Result<void> SendTrunkClose();
    [[nodiscard]] core::Result<void> SendTradeAsk(std::uint16_t targetIndex);
    [[nodiscard]] core::Result<void> SendTradeAnswer(std::uint16_t askerIndex, std::uint32_t askerSerial);
    [[nodiscard]] core::Result<void> SendTradeCancel();
    [[nodiscard]] core::Result<void> SendTradeLock();
    [[nodiscard]] core::Result<void> SendTradeAddItem(std::uint8_t storageCode, std::uint32_t itemSerial,
                                                      std::uint8_t tradeSlot, std::uint8_t quantity);
    [[nodiscard]] core::Result<void> SendTradeDelItem(std::uint8_t tradeSlot);
    [[nodiscard]] core::Result<void> SendTradeSetMoney(std::uint8_t currency, std::uint32_t amount);
    [[nodiscard]] core::Result<void> SendTradeConfirm();
    [[nodiscard]] core::Result<void> SendUtsTaxRateQuery();
    [[nodiscard]] core::Result<void> SendUtsRegister(std::uint8_t storage, std::uint16_t itemSerial, std::uint8_t qty,
                                                     std::uint8_t tableCode, std::uint16_t itemIdx,
                                                     std::uint32_t price, std::uint8_t taxRate,
                                                     std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendUtsChangePrice(std::uint8_t storage, std::uint16_t itemSerial,
                                                        std::uint32_t registSerial, std::uint32_t newPrice,
                                                        std::uint8_t taxRate);
    [[nodiscard]] core::Result<void> SendUtsCancel(std::uint8_t storage, std::uint16_t itemSerial,
                                                   std::uint32_t registSerial);
    [[nodiscard]] core::Result<void> SendUtsBuy(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                                std::span<const wire::UtsBuyEntryClzo> items,
                                                std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendUtsSearch(std::uint8_t div, std::uint8_t cls, std::uint8_t subCls,
                                                   std::uint8_t sortMode, std::uint16_t page, std::uint32_t version,
                                                   std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendItemMake(std::uint16_t toolSerial, std::uint16_t recipeIdx,
                                                  std::span<const wire::ItemSlotRefWire> materials);
    [[nodiscard]] core::Result<void> SendItemTalicUpgrade(wire::ItemSlotRefWire item, wire::ItemSlotRefWire talic,
                                                          wire::ItemSlotRefWire tool,
                                                          std::span<const wire::ItemSlotRefWire> jewels);
    [[nodiscard]] core::Result<void> SendItemTalicDowngrade(wire::ItemSlotRefWire item, wire::ItemSlotRefWire talic,
                                                            wire::ItemSlotRefWire tool);
    [[nodiscard]] core::Result<void> SendItemHeroCombinePreview(std::uint32_t npcSerial, std::uint32_t itemSerial,
                                                                std::span<const wire::ItemSlotRefWire> materials,
                                                                std::int64_t timestamp);
    [[nodiscard]] core::Result<void> SendItemHeroCombineConfirm(std::uint8_t choiceIdx, std::uint32_t mixId,
                                                                std::span<const std::uint8_t> slots);
    [[nodiscard]] core::Result<void> SendItemMix(std::uint8_t mode, std::span<const wire::ItemMixSlotWire> slots);
    [[nodiscard]] core::Result<void> SendResourceOreProc(std::uint8_t storeOrNpc, std::uint16_t oreSerial,
                                                         std::uint8_t qty);
    [[nodiscard]] core::Result<void> SendResourceOreProcPick(std::uint16_t itemIdx, std::uint16_t slotSerial,
                                                             std::uint8_t actionFlag);
    [[nodiscard]] core::Result<void> SendResourceOreProcSellAll();
    [[nodiscard]] core::Result<void> SendResourcePersonalMineOpen(std::uint32_t machineSerial);
    [[nodiscard]] core::Result<void> SendResourcePersonalMinePower(bool enable);
    [[nodiscard]] core::Result<void> SendCashShopOpen();
    [[nodiscard]] core::Result<void> SendCashShopBuy(std::uint8_t bundleIdx,
                                                     std::span<const wire::CashShopBuyEntryWire> items);

    // Wave-4: ItemArrangement [13], UILock [13,127..137], Journal [24], Store [12], Position [4], Event [11], Guild [27]
    [[nodiscard]] core::Result<void> SendInvForceStorageMove(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                             std::uint16_t dstSerial = 0xFFFFu);
    [[nodiscard]] core::Result<void> SendInvAnimusStorageMove(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                              std::uint16_t dstSerial = 0xFFFFu);
    [[nodiscard]] core::Result<void> SendInvBagSplit(std::uint16_t itemSerial, std::uint8_t splitQty);
    [[nodiscard]] core::Result<void> SendInvBagMerge(std::uint16_t srcSerial, std::uint16_t dstSerial,
                                                     std::uint8_t moveQty);
    [[nodiscard]] core::Result<void> SendInvExtSplit(std::uint16_t itemSerial, std::uint8_t splitQty);
    [[nodiscard]] core::Result<void> SendInvExtMerge(std::uint16_t srcSerial, std::uint16_t dstSerial,
                                                     std::uint8_t moveQty);
    [[nodiscard]] core::Result<void> SendInvAlterSlot(std::span<const InvSlotMoveEntry> moves);
    [[nodiscard]] core::Result<void> SendInvLinkBoardSave(std::uint8_t activePage,
                                                          std::span<const InvLinkSlotEntry> links);
    [[nodiscard]] core::Result<void> SendInvSocialListQuery(std::uint8_t listType, std::uint8_t param,
                                                            std::uint8_t page);
    [[nodiscard]] core::Result<void> SendInvCombatMode(std::uint8_t combatMode, std::uint8_t subFlag = 0);
    [[nodiscard]] core::Result<void> SendInvGesture(std::uint8_t gestureId);
    [[nodiscard]] core::Result<void> SendInvUiOptionSave(const wire::InvUiOptionSaveReqClzo& options);
    [[nodiscard]] core::Result<void> SendInvTargetInfoQuery(bool isKeeper, std::uint8_t objId, std::uint16_t objIdx,
                                                            std::uint32_t objSerial);
    [[nodiscard]] core::Result<void> SendInvTargetHpRefresh(bool isKeeper, std::uint8_t objId, std::uint16_t objIdx,
                                                            std::uint32_t objSerial);
    [[nodiscard]] core::Result<void> SendInvAutoLootToggle(bool enable);
    [[nodiscard]] core::Result<void> SendInvTradeBlockToggle(bool enable);
    [[nodiscard]] core::Result<void> SendInvPartyBlockToggle(bool enable);
    [[nodiscard]] core::Result<void> SendInvChipHudToggle(std::uint8_t mode = 0);
    [[nodiscard]] core::Result<void> SendInvPvpRankQuery(std::uint32_t version, std::uint8_t tab);
    [[nodiscard]] core::Result<void> SendInvRaceRankQuery(std::uint32_t version, std::uint8_t tab);
    [[nodiscard]] core::Result<void> SendInvBeaconSet(std::uint8_t markType, std::uint8_t objId, std::uint16_t objIdx,
                                                      std::uint32_t objSerial);
    [[nodiscard]] core::Result<void> SendInvBeaconClear(std::uint8_t markType);
    [[nodiscard]] core::Result<void> SendInvMinimapPing(std::uint8_t pingType, float worldX, float worldZ);
    [[nodiscard]] core::Result<void> SendInvPatriarchVote(std::uint8_t candidateIdx);
    [[nodiscard]] core::Result<void> SendInvFatigueQuery(std::uint8_t flag = 0);

    [[nodiscard]] core::Result<void> SendUiLockCreate(std::string_view password, std::string_view confirmPassword,
                                                      std::uint8_t hintIdx, std::string_view hintAnswer);
    [[nodiscard]] core::Result<void> SendUiLockCertify(std::string_view password);
    [[nodiscard]] core::Result<void> SendUiLockChangePassword(std::string_view oldPassword,
                                                              std::string_view newPassword,
                                                              std::string_view confirmPassword, std::uint8_t hintIdx,
                                                              std::string_view hintAnswer);
    [[nodiscard]] core::Result<void> SendUiLockForgetPassword();
    [[nodiscard]] core::Result<void> SendUiLockResetHint(std::string_view hintAnswer);

    [[nodiscard]] core::Result<void> SendQuestRewardSelect(std::uint8_t questSlot, std::uint8_t actIndex,
                                                           std::uint8_t rewardChoiceIdx);
    [[nodiscard]] core::Result<void> SendQuestTriggerA(std::uint32_t questCode);
    [[nodiscard]] core::Result<void> SendQuestTriggerB(std::uint32_t questCode);
    [[nodiscard]] core::Result<void> SendQuestEventAck(std::uint8_t questSlot);
    [[nodiscard]] core::Result<void> SendQuestNpcAccept(std::uint32_t npcSerial, std::uint32_t questIdx);
    [[nodiscard]] core::Result<void> SendQuestNpcList(std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendQuestGiveUp(std::uint8_t questSlot);

    [[nodiscard]] core::Result<void> SendStoreBuyCart(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                      std::span<const StoreBuyCartEntry> entries);
    [[nodiscard]] core::Result<void> SendStoreSellCart(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                       std::span<const StoreSellCartEntry> entries);
    [[nodiscard]] core::Result<void> SendStoreListQuery();
    [[nodiscard]] core::Result<void> SendStoreDalantToGold(std::uint32_t amount);
    [[nodiscard]] core::Result<void> SendStoreGoldToDalant(std::uint32_t amount);
    [[nodiscard]] core::Result<void> SendStoreLimitedStockQuery(std::uint32_t npcSerial);
    [[nodiscard]] core::Result<void> SendStoreBuffCatalogQuery();
    [[nodiscard]] core::Result<void> SendStoreBuffBuy(std::uint32_t goodsIndex, std::uint8_t option = 0);
    [[nodiscard]] core::Result<void> SendStoreBuffClose();

    [[nodiscard]] core::Result<void> SendMoveModeChange(std::uint8_t moveType);
    [[nodiscard]] core::Result<void> SendPositionActionA(std::uint32_t param);
    [[nodiscard]] core::Result<void> SendPositionActionB(std::uint32_t param);
    [[nodiscard]] core::Result<void> SendPositionTargetQuery(std::uint32_t param);
    [[nodiscard]] core::Result<void> SendLimitMapExit(std::uint8_t pad = 0);

    [[nodiscard]] core::Result<void> SendEventClassInitConfirm(std::uint8_t baseClassIdx);
    [[nodiscard]] core::Result<void> SendEventClassInitCheck(std::uint8_t pad = 0);
    [[nodiscard]] core::Result<void> SendEventPvpReset(std::uint8_t pad = 0);

    [[nodiscard]] core::Result<void> SendGuildBattleInfoQuery(std::uint8_t mode, std::uint32_t param);
    [[nodiscard]] core::Result<void> SendGuildBattleChallenge(std::uint32_t targetGuildSerial, std::uint8_t mapIdx,
                                                              std::uint8_t option);
    [[nodiscard]] core::Result<void> SendGuildBattleCancel(std::uint8_t pad = 0);
    [[nodiscard]] core::Result<void> SendGuildBattleReply(std::uint32_t challengerGuildSerial, std::uint8_t accept,
                                                          std::uint8_t option = 0);
    [[nodiscard]] core::Result<void> SendGuildBattleReady(std::uint8_t pad = 0);
    [[nodiscard]] core::Result<void> SendGuildBattleActionA(std::uint32_t targetOrGoalId);
    [[nodiscard]] core::Result<void> SendGuildBattleScoreGoal(std::uint16_t goalIdx, std::uint32_t param);
    [[nodiscard]] core::Result<void> SendGuildBattleActionB(std::uint32_t targetOrGoalId);
    [[nodiscard]] core::Result<void> SendGuildRoomRent(std::uint32_t roomId, std::uint8_t roomType);
    [[nodiscard]] core::Result<void> SendGuildRoomEnter(std::uint32_t roomId);
    [[nodiscard]] core::Result<void> SendGuildElectionSlate(std::span<const GuildElectionSlateEntry> entries);
    [[nodiscard]] core::Result<void> SendGuildElectionQuery(std::uint8_t page);
    [[nodiscard]] core::Result<void> SendGuildManageCommand(std::uint8_t opCode,
                                                            const std::array<std::uint32_t, 4>& params = {});
    [[nodiscard]] core::Result<void> SendAliveCharRequest(std::uint8_t slotIndex, std::uint32_t recordNum,
                                                          std::string_view avatorName, std::uint8_t checkFlag = 0);

    // Wave 8 C2S senders (IDA full-sweep parity)
    [[nodiscard]] core::Result<void> SendPlayerRevival();
    [[nodiscard]] core::Result<void> SendExitWorld();
    [[nodiscard]] core::Result<void> SendInitMacroSave(const MacroDownloadEvent& macroData);
    [[nodiscard]] core::Result<void> SendPatriarchShoutMsgLoad(std::uint8_t flag, std::string_view message);
    [[nodiscard]] core::Result<void> SendPatriarchCandidatePledge(std::uint8_t mode, std::string_view characterName,
                                                                  std::string_view pledgeText);

    // Wave 10 multi-target whisper dispatch (sub_4379F0)
    [[nodiscard]] core::Result<std::size_t> SendMultiWhisper(std::string_view rawCommand,
                                                             std::string_view fallbackTarget = {});

    // Wave 11 C2S senders (IDA final-sweep parity)
    [[nodiscard]] core::Result<void> SendGuildLegacyManage(const GuildLegacyManageCommand& cmd);
    [[nodiscard]] core::Result<std::size_t> SendGuildApplierDecisions(
        std::uint8_t decision, std::span<const std::uint32_t> applierSerials);
    [[nodiscard]] core::Result<void> SendChatChannelExtended(std::uint8_t subType, std::string_view text,
                                                             const core::Purifier* purifier = nullptr);
    [[nodiscard]] core::Result<void> SendEquipEmbellish(std::uint8_t storageCode, std::uint16_t slotIndexA,
                                                        std::uint16_t slotIndexB);
    [[nodiscard]] core::Result<void> SendAssistBulletSkill(std::uint16_t bulletItemSerial, std::uint8_t dstId,
                                                           std::uint16_t dstIndex, std::uint32_t dstSerial,
                                                           const std::array<std::uint16_t, 3>& domainCrc = {});
    [[nodiscard]] core::Result<void> SendAssistRuneSkill(std::uint8_t dstId, std::uint16_t dstIndex,
                                                         std::uint32_t dstSerial,
                                                         const std::array<std::uint16_t, 3>& domainCrc = {});
    [[nodiscard]] core::Result<void> SendAutoMineTakeOre(const AutoMineTakeOreCommand& cmd);
    [[nodiscard]] core::Result<void> SendItemCombineMix(std::uint16_t toolItemSerial, std::uint16_t recipeOrMixIdx,
                                                        std::span<const ItemCombineMaterialEntry> materials);

    [[nodiscard]] const std::array<std::uint8_t, 16>& PendingTradeCodeKey() const noexcept
    {
        return pendingTradeCodeKey_;
    }

    void DrainEvents(std::vector<ZoneEvent>& out);
    void Disconnect() noexcept;
    void ResetForReconnect() noexcept;
    [[nodiscard]] core::Result<void> SendPingProbe(std::uint64_t nowMs);
    void SetOutboundRateLimit(bool enabled, std::uint32_t capacity = 32,
                              std::uint32_t tokensPerSec = 24) noexcept;
    [[nodiscard]] double OutboundTokensAvailable() const noexcept { return outboundTokens_; }

    [[nodiscard]] ZoneState State() const noexcept { return state_; }
    [[nodiscard]] bool IsFieldReady() const noexcept { return state_ == ZoneState::FieldReady; }
    [[nodiscard]] bool IsRejected() const noexcept { return state_ == ZoneState::Rejected; }
    [[nodiscard]] const std::string& ErrorMessage() const noexcept { return error_; }
    [[nodiscard]] const NetSessionStats& Stats() const noexcept { return stats_; }
    [[nodiscard]] std::uint32_t WorldSerial() const noexcept { return worldSerial_; }
    [[nodiscard]] const std::vector<CharacterSlotSummary>& Characters() const noexcept { return characters_; }
    [[nodiscard]] const BaseDownloadState& BaseDownload() const noexcept { return baseDownload_; }
    [[nodiscard]] bool HasPendingSpeedChallenge() const noexcept { return challengePending_; }
    [[nodiscard]] std::uint64_t KeepAlivesSent() const noexcept { return keepAlivesSent_; }
    [[nodiscard]] std::uint64_t SpeedResponsesSent() const noexcept { return speedResponsesSent_; }
    [[nodiscard]] bool NewPosAcked() const noexcept { return newPosAcked_; }
    [[nodiscard]] std::uint32_t NewPosAckCount() const noexcept { return newPosAckCount_; }
    [[nodiscard]] std::uint32_t MapChanges() const noexcept { return mapChanges_; }
    [[nodiscard]] std::uint8_t LastMapTransitionRet() const noexcept { return lastMapTransitionRet_; }
    [[nodiscard]] const std::vector<std::uint16_t>& VisitedMaps() const noexcept { return visitedMaps_; }
    [[nodiscard]] std::uint32_t FieldReplies() const noexcept { return fieldReplies_; }
    [[nodiscard]] std::uint32_t ShapeRepliesReceived() const noexcept { return shapeRepliesReceived_; }
    [[nodiscard]] std::uint64_t CombatPacketsReceived() const noexcept { return combatPacketsReceived_; }
    [[nodiscard]] std::uint32_t InvenItemsDownloaded() const noexcept { return invenItemsDownloaded_; }
    [[nodiscard]] std::uint32_t QuestsDownloaded() const noexcept { return questsDownloaded_; }
    [[nodiscard]] WireMode GetWireMode() const noexcept { return config_.wireMode; }

    static constexpr std::uint64_t kMinSafeChallengeDelayMs = 4850;
    static const char* StateName(ZoneState state) noexcept;

private:
    [[nodiscard]] core::Result<void> SendEncrypted(std::uint8_t type, std::uint8_t subType,
                                                   std::span<const std::uint8_t> payload);
    [[nodiscard]] core::Result<void> SendEnterWorldRequest();
    [[nodiscard]] core::Result<void> SendFieldDownloadBurst();
    [[nodiscard]] core::Result<void> SendNewPosStartRequest(std::uint8_t mapInMode);
    [[nodiscard]] core::Result<void> ApplyMapTransition(const MapTransitionResult& res);
    void MaybeAutoRequestShape(std::uint16_t netIndex, std::uint32_t serial);
    void RecordVisitedMap(std::uint16_t mapIndex);
    [[nodiscard]] core::Result<void> HandleMessage(const DecodedMessage& msg, std::uint64_t nowMs);
    [[nodiscard]] core::Result<bool> HandleWave3Message(const DecodedMessage& msg);
    [[nodiscard]] core::Result<bool> HandleWave4Message(const DecodedMessage& msg);
    [[nodiscard]] core::Result<bool> HandleWave7Message(const DecodedMessage& msg);
    [[nodiscard]] core::Result<void> HandleHandshake(const DecodedMessage& msg);
    void EmitEvent(ZoneEventPayload payload);
    void RecordUnknownPacket(const DecodedMessage& msg);
    void FailState(std::string reason);
    [[nodiscard]] static bool IsCriticalOutboundPacket(std::uint8_t type, std::uint8_t subType) noexcept;
    void RefillOutboundTokens(std::uint64_t nowMs) noexcept;
    void RecordRttSample(std::uint32_t rttMs) noexcept;

    ITransport& transport_;
    ZoneSessionConfig config_;
    VcAes aes_;
    FrameStreamDecoder decoder_{true, nullptr};
    DefaultSetData handoff_{};
    ZoneState state_ = ZoneState::Disconnected;
    std::string error_;

    std::uint64_t lastKeepAliveSentMs_ = 0;
    std::uint64_t keepAlivesSent_ = 0;
    bool challengePending_ = false;
    std::array<std::uint32_t, 4> pendingChallengeKey_{};
    std::uint64_t challengeReceivedAtMs_ = 0;
    std::uint64_t speedResponsesSent_ = 0;

    std::uint32_t worldSerial_ = 0;
    std::vector<CharacterSlotSummary> characters_;
    BaseDownloadState baseDownload_{};
    bool newPosAcked_ = false;
    std::uint32_t newPosAckCount_ = 0;
    std::uint32_t mapChanges_ = 0;
    std::uint8_t lastMapTransitionRet_ = 0;
    std::vector<std::uint16_t> visitedMaps_;
    std::uint32_t fieldReplies_ = 0;
    std::uint32_t shapeRepliesReceived_ = 0;
    std::uint64_t combatPacketsReceived_ = 0;
    std::uint32_t invenItemsDownloaded_ = 0;
    std::uint32_t questsDownloaded_ = 0;
    std::uint16_t pendingPartyInviterIndex_ = 0;
    std::uint32_t pendingPartyInviterSerial_ = 0;
    std::array<std::uint8_t, 16> pendingTradeCodeKey_{};
    std::unordered_map<std::uint16_t, std::uint32_t> requestedShapeSerialByIndex_;
    std::deque<std::uint16_t> pendingShapeRequests_;
    std::uint64_t lastShapeDispatchMs_ = 0;
    std::vector<ZoneEvent> events_;
    NetSessionStats stats_{};
    bool msgCountedDropped_ = false;
    double outboundTokens_ = 32.0;
    std::uint64_t lastTokenRefillMs_ = 0;
    std::uint64_t lastPingProbeSentMs_ = 0;
    bool pingProbeInFlight_ = false;
};
} // namespace synaptix::net
