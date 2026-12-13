#include "TestHarness.h"
#include "data/GameTables.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "data/MapTable.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/RpgSystems.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

namespace synaptix::world::tests
{
SYN_TEST(RpgSystems, InventoryEquipShopTrunkUpgradeOreQuestTradeAndUts)
{
    RpgSystems rpg;
    rpg.SetBalances(100000, 500);
    SYN_CHECK_EQ(rpg.Dalant(), 100000u);
    SYN_CHECK_EQ(rpg.Gold(), 500u);

    // 1. Talic bitfield pack/unpack
    const std::uint32_t lv = RpgSystems::PackUpgradeBits(5, {0, 0, 1, 0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu});
    SYN_CHECK_EQ(RpgSystems::UnpackSocketCount(lv), 5u);
    SYN_CHECK_EQ(RpgSystems::UnpackUpgradeLevel(lv), 3u);
    SYN_CHECK_EQ(RpgSystems::UnpackTalicAt(lv, 2), 1u);

    // 2. ShopBuy, SplitStack, MoveItem, Equip/Unequip, ShopRepair, ShopSell
    SYN_REQUIRE(rpg.ShopBuy(0, 1001, 10, 500));
    SYN_CHECK_EQ(rpg.Dalant(), 95000u);
    SYN_CHECK_EQ(rpg.BagSlot(0).quantity, 10u);
    SYN_REQUIRE(rpg.SplitStack(0, 1, 4));
    SYN_CHECK_EQ(rpg.BagSlot(0).quantity, 6u);
    SYN_CHECK_EQ(rpg.BagSlot(1).quantity, 4u);
    SYN_REQUIRE(rpg.MoveItem(1, 0)); // merges back to 10
    SYN_CHECK_EQ(rpg.BagSlot(0).quantity, 10u);
    SYN_CHECK(rpg.BagSlot(1).IsEmpty());

    RpgItem weapon;
    weapon.itemIndex = 2001;
    weapon.equipSlotHint = 5;
    weapon.durability = 40;
    weapon.maxDurability = 100;
    weapon.upgradeBits = RpgSystems::PackUpgradeBits(3, {0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu});
    SYN_REQUIRE(rpg.AddItemToBag(weapon));
    SYN_REQUIRE(rpg.EquipItem(1, 5));
    SYN_REQUIRE(rpg.ShopRepair(5, 1000));
    SYN_CHECK_EQ(rpg.EquipSlot(5).durability, 100u);
    SYN_REQUIRE(rpg.UnequipItem(5, 1));

    // 3. UpgradeItem, CombineItems, ProcessOre
    RpgItem talic;
    talic.itemIndex = 3001;
    talic.quantity = 2;
    SYN_REQUIRE(rpg.AddItemToBag(talic));
    SYN_REQUIRE(rpg.UpgradeItem(1, 2, 2, true));
    SYN_CHECK_EQ(RpgSystems::UnpackUpgradeLevel(rpg.BagSlot(1).upgradeBits), 1u);
    SYN_REQUIRE(rpg.CombineItems(1, 2, 4001));
    SYN_CHECK_EQ(rpg.BagSlot(1).itemIndex, 4001u);

    RpgItem ore;
    ore.itemIndex = 5001;
    ore.isOre = true;
    SYN_REQUIRE(rpg.AddItemToBag(ore));
    SYN_REQUIRE(rpg.ProcessOre(2, 5002, 5, 250));
    SYN_CHECK_EQ(rpg.BagSlot(2).itemIndex, 5002u);

    // 4. Trunk/Bank
    SYN_REQUIRE(rpg.TrunkDepositItem(2, 0));
    SYN_REQUIRE(rpg.TrunkDepositDalant(5000));
    SYN_CHECK_EQ(rpg.TrunkDalant(), 5000u);
    SYN_REQUIRE(rpg.TrunkWithdrawItem(0, 2));
    SYN_REQUIRE(rpg.TrunkWithdrawDalant(2000));
    SYN_CHECK_EQ(rpg.TrunkDalant(), 3000u);

    // 5. Quest progress & completion
    SYN_REQUIRE(rpg.AddOrUpdateQuest(RpgQuestEntry{0, 1, 77, {0, 0, 0}, 0, false}));
    SYN_REQUIRE(rpg.UpdateQuestProgress(77, 0, 3));
    const std::uint64_t beforeQuestDalant = rpg.Dalant();
    SYN_REQUIRE(rpg.CompleteQuest(77, 2500));
    SYN_CHECK(rpg.Quests()[0].completed);
    SYN_CHECK_EQ(rpg.Dalant(), beforeQuestDalant + 2500u);

    // 6. Atomic P2P Trade (zero item/money desync)
    const std::uint64_t preTradeDalant = rpg.Dalant();
    SYN_REQUIRE(rpg.BeginTrade(0x9999u));
    SYN_REQUIRE(rpg.AddSelfTradeItem(2));
    SYN_REQUIRE(rpg.SetSelfTradeDalant(1000));
    RpgItem peerGem;
    peerGem.itemIndex = 6001;
    peerGem.quantity = 3;
    rpg.SetPeerTradeOffer({peerGem}, 3500, true);
    rpg.LockSelfTrade();
    SYN_REQUIRE(rpg.ConfirmTrade());
    SYN_CHECK_EQ(rpg.Dalant(), preTradeDalant - 1000u + 3500u);
    SYN_CHECK_EQ(rpg.BagSlot(2).itemIndex, 6001u);

    // 7. Vending & UTS
    SYN_REQUIRE(rpg.ListVendingItem(2, 4000));
    const std::uint64_t preBuyDalant = rpg.Dalant();
    SYN_REQUIRE(rpg.BuyFromVending(rpg.VendingListings()[0].listingId));
    SYN_CHECK_EQ(rpg.Dalant(), preBuyDalant - 4000u);
    SYN_REQUIRE(rpg.ListUtsItem(2, 5000));
    SYN_REQUIRE(rpg.BuyUtsItem(rpg.UtsListings()[0].listingId));
}

namespace
{
void AppendU16(std::vector<std::uint8_t>& buf, std::uint16_t v)
{
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    buf.insert(buf.end(), p, p + sizeof(v));
}

void AppendU32(std::vector<std::uint8_t>& buf, std::uint32_t v)
{
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    buf.insert(buf.end(), p, p + sizeof(v));
}

void AppendFixedString(std::vector<std::uint8_t>& buf, std::string_view text, std::size_t width)
{
    const std::size_t base = buf.size();
    buf.resize(base + width, 0u);
    const std::size_t n = std::min(text.size(), width);
    std::memcpy(buf.data() + base, text.data(), n);
}

void WriteF32At(std::vector<std::uint8_t>& buf, std::size_t offset, float v)
{
    std::memcpy(buf.data() + offset, &v, sizeof(v));
}

void WriteU32At(std::vector<std::uint8_t>& buf, std::size_t offset, std::uint32_t v)
{
    std::memcpy(buf.data() + offset, &v, sizeof(v));
}

void WriteI32At(std::vector<std::uint8_t>& buf, std::size_t offset, std::int32_t v)
{
    std::memcpy(buf.data() + offset, &v, sizeof(v));
}

core::Result<data::MapTable> BuildSyntheticPortalMapTable(std::vector<std::uint8_t>& mapBuf,
                                                             std::vector<std::uint8_t>& ndBuf)
{
    mapBuf.clear();
    ndBuf.clear();

    AppendU32(mapBuf, 1u); // mapCount
    AppendU32(ndBuf, 1u);  // ndCount

    AppendU32(mapBuf, 0u); // map index
    AppendFixedString(mapBuf, "NeutralC", 32u);
    AppendFixedString(ndBuf, "NeutralC", 64u);
    AppendFixedString(mapBuf, "Map/NeutralC/NeutralC.bsp", 128u);
    AppendFixedString(mapBuf, "SpriteImage/Map/NeutralC.spr", 128u);
    AppendU16(mapBuf, 0u);
    AppendU32(mapBuf, 2u); // portalCount

    // Portal 0: usable at (120, 0, 120) linking to map 0, portal 1
    const std::size_t p0 = mapBuf.size();
    mapBuf.resize(p0 + data::kMapPortalStride, 0u);
    WriteU32At(mapBuf, p0 + 0u, 0u);
    WriteU32At(mapBuf, p0 + 4u, 0u);
    WriteF32At(mapBuf, p0 + 80u, 120.0f);
    WriteF32At(mapBuf, p0 + 84u, 0.0f);
    WriteF32At(mapBuf, p0 + 88u, 120.0f);
    WriteU32At(mapBuf, p0 + 96u, 1u);  // portalType
    WriteU32At(mapBuf, p0 + 100u, 1u); // usable
    for (std::size_t r = 0; r < 5u; ++r)
    {
        mapBuf[p0 + 104u + r] = 1u;
    }
    std::memcpy(mapBuf.data() + p0 + 109u, "P0_WARP", 7u);
    mapBuf[p0 + 237u] = 1u; // linkCount
    WriteI32At(mapBuf, p0 + 244u, 1);
    WriteI32At(mapBuf, p0 + 248u, 65);
    WriteU32At(mapBuf, p0 + 272u, 1u);

    // Portal 1: unusable at (105, 0, 105)
    const std::size_t p1 = mapBuf.size();
    mapBuf.resize(p1 + data::kMapPortalStride, 0u);
    WriteU32At(mapBuf, p1 + 0u, 0u);
    WriteU32At(mapBuf, p1 + 4u, 1u);
    WriteF32At(mapBuf, p1 + 80u, 105.0f);
    WriteF32At(mapBuf, p1 + 84u, 0.0f);
    WriteF32At(mapBuf, p1 + 88u, 105.0f);
    WriteU32At(mapBuf, p1 + 96u, 1u);
    WriteU32At(mapBuf, p1 + 100u, 0u); // unusable

    // Portal 0 extra link (8B); Portal 1 has 0 extra links
    AppendFixedString(ndBuf, "Warp Gate Alpha", 64u);
    AppendU32(mapBuf, 0u); // destMapIndex
    AppendU32(mapBuf, 1u); // destPortalIndex
    AppendFixedString(ndBuf, "Disabled Gate", 64u);

    AppendU32(mapBuf, 0u); // records96Count
    AppendU32(mapBuf, 0u); // records84Count
    mapBuf.resize(mapBuf.size() + data::kMapTailBytes, 0u);

    // 2 empty area blocks
    AppendU32(mapBuf, 0u);
    AppendU32(ndBuf, 0u);
    AppendU32(mapBuf, 0u);
    AppendU32(ndBuf, 0u);

    return data::MapTable::Parse(mapBuf, ndBuf);
}
} // namespace

SYN_TEST(RpgSystems, Gm23AuthoritativeWorldReconciliationAndLiveLoop)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    CombatSystem combat;
    RpgSystems rpg;
    EndgameSystems endgame;

    NetWorldSync sync(store, grid);
    sync.SetCombatSystem(&combat);
    sync.SetRpgSystems(&rpg);
    sync.SetEndgameSystems(&endgame);

    // 1. Connect local player
    net::ZoneConnectedEvent conn{};
    conn.worldSerial = 1001u;
    conn.base.mapIndex = 0u;
    conn.base.hp = 500u;
    conn.base.maxHp = 1000u;
    conn.base.sp = 80u;
    conn.base.fp = 50u;
    conn.base.position = {100.0f, 0.0f, 100.0f};
    sync.ApplyEvent(net::ZoneEvent{conn});
    SYN_CHECK_EQ(sync.LocalSerial(), 1001u);
    SYN_CHECK(sync.GetActorHpRatio(1001u) > 0.49f && sync.GetActorHpRatio(1001u) < 0.51f);

    // 2. ItemBoxCreate -> FindNearestLootableBox -> LootResult & ItemBoxDestroy
    sync.ApplyEvent(net::ZoneEvent{net::ItemBoxCreateEvent{5u, 701u, 13u, 10u, {118.0f, 0.0f, 100.0f}, 1001u}});
    sync.ApplyEvent(net::ZoneEvent{net::ItemBoxCreateEvent{6u, 702u, 6u, 22u, {108.0f, 0.0f, 100.0f}, 1001u}});
    SYN_CHECK_EQ(sync.GroundItemBoxes().size(), 2u);
    SYN_CHECK(store.FindBySerial(EntityKind::ItemBox, 701u).IsValid());
    SYN_CHECK(store.FindBySerial(EntityKind::ItemBox, 702u).IsValid());

    const auto nearestBox = sync.FindNearestLootableBox({100.0f, 0.0f, 100.0f}, 30.0f);
    SYN_REQUIRE(nearestBox.has_value());
    SYN_CHECK_EQ(nearestBox->serial, 702u);
    SYN_CHECK(!sync.FindNearestLootableBox({100.0f, 0.0f, 100.0f}, 5.0f).has_value());

    sync.ApplyEvent(net::ZoneEvent{net::LootResultEvent{0u, 6u, 22u, 0x5501u, 1u}});
    SYN_CHECK_EQ(sync.GroundItemBoxes().size(), 1u);
    SYN_CHECK(!store.FindBySerial(EntityKind::ItemBox, 702u).IsValid());
    SYN_CHECK_EQ(rpg.BagSlot(0).serial, 0x5501u);
    SYN_CHECK_EQ(rpg.BagSlot(0).itemIndex, 22u);

    sync.ApplyEvent(net::ZoneEvent{net::ItemBoxDestroyEvent{701u}});
    SYN_CHECK(sync.GroundItemBoxes().empty());
    SYN_CHECK(!store.FindBySerial(EntityKind::ItemBox, 701u).IsValid());

    // 3. EquipResult reconciliation (equip then unequip)
    sync.ApplyEvent(net::ZoneEvent{net::EquipResultEvent{0u, true, 5u, 0x5501u}});
    SYN_CHECK_EQ(rpg.EquipSlot(5u).serial, 0x5501u);
    SYN_CHECK(rpg.BagSlot(0).IsEmpty());
    sync.ApplyEvent(net::ZoneEvent{net::EquipResultEvent{0u, false, 5u, 0x5501u}});
    SYN_CHECK(rpg.EquipSlot(5u).IsEmpty());
    SYN_CHECK_EQ(rpg.BagSlot(0).serial, 0x5501u);

    // 4. ShopResult & CurrencyDelta reconciliation
    sync.ApplyEvent(net::ZoneEvent{net::ShopResultEvent{0u, true, false, 45000u, 320u, 0x5502u}});
    SYN_CHECK_EQ(rpg.Dalant(), 45000ull);
    SYN_CHECK_EQ(rpg.Gold(), 320ull);
    sync.ApplyEvent(net::ZoneEvent{net::ShopResultEvent{7u, true, false, 999999u, 999u, 0u}});
    SYN_CHECK_EQ(rpg.Dalant(), 45000ull);

    sync.ApplyEvent(net::ZoneEvent{net::CurrencyDeltaEvent{88000u, 444u, 250000ull, std::uint8_t{42u}}});
    SYN_CHECK_EQ(rpg.Dalant(), 88000ull);
    SYN_CHECK_EQ(rpg.Gold(), 444ull);
    SYN_CHECK_EQ(sync.Exp(), 250000ull);
    SYN_CHECK_EQ(sync.Level(), 42u);

    // 5. PartyInvite reconciliation
    sync.ApplyEvent(net::ZoneEvent{net::PartyInviteEvent{12u, 0x8888u, "Commander"}});
    SYN_CHECK(endgame.PendingInvite().pending);
    SYN_CHECK_EQ(endgame.PendingInvite().inviterIndex, 12u);
    SYN_CHECK_EQ(endgame.PendingInvite().inviterSerial, 0x8888u);
    SYN_CHECK_EQ(endgame.PendingInvite().inviterName, std::string("Commander"));
    endgame.ClearPendingPartyInvite();
    SYN_CHECK(!endgame.PendingInvite().pending);

    // 6. QuestProgress reconciliation
    sync.ApplyEvent(net::ZoneEvent{net::QuestProgressEvent{1u, 305u, 4u, false}});
    SYN_REQUIRE(rpg.Quests().size() == 1u);
    SYN_CHECK_EQ(rpg.Quests()[0].questIndex, 305u);
    SYN_CHECK_EQ(rpg.Quests()[0].counts[0], 4u);
    SYN_CHECK(!rpg.Quests()[0].completed);
    sync.ApplyEvent(net::ZoneEvent{net::QuestProgressEvent{1u, 305u, 10u, true}});
    SYN_CHECK_EQ(rpg.Quests()[0].counts[0], 10u);
    SYN_CHECK(rpg.Quests()[0].completed);

    // 7. AttackGenResult / ActorDieEvent -> GetActorHpRatio
    net::ActorMoveEvent mobSpawn{};
    mobSpawn.kind = net::ActorKind::Monster;
    mobSpawn.netIndex = 20u;
    mobSpawn.serial = 2001u;
    mobSpawn.cur = {130.0f, 0.0f, 100.0f};
    sync.ApplyEvent(net::ZoneEvent{mobSpawn});
    SYN_CHECK_EQ(sync.GetActorHpRatio(2001u), 1.0f);

    net::AttackGenResult atk{};
    atk.attackerSerial = 1001u;
    atk.damages.push_back(net::AttackDamageEntry{1u, 2001u, 250u, false, 0u});
    sync.ApplyEvent(net::ZoneEvent{atk});
    const float damagedRatio = sync.GetActorHpRatio(2001u);
    SYN_CHECK(damagedRatio > 0.74f && damagedRatio < 0.76f);

    sync.ApplyEvent(net::ZoneEvent{net::ActorDieEvent{20u, 2001u}});
    SYN_CHECK_EQ(sync.GetActorHpRatio(2001u), 0.0f);

    // 8. FindNearestNpcSerial (via SpatialGrid) & FindNearestPortal
    SpawnDesc npcFar{};
    npcFar.kind = EntityKind::Npc;
    npcFar.netIndex = 30u;
    npcFar.netSerial = 3001u;
    npcFar.position = {180.0f, 0.0f, 100.0f};
    npcFar.flags = EntityFlag::Alive;
    (void)store.Spawn(npcFar);

    SpawnDesc npcNear{};
    npcNear.kind = EntityKind::Npc;
    npcNear.netIndex = 31u;
    npcNear.netSerial = 3002u;
    npcNear.position = {112.0f, 0.0f, 100.0f};
    npcNear.flags = EntityFlag::Alive;
    (void)store.Spawn(npcNear);

    sync.RebuildSpatialGrid();
    SYN_CHECK_EQ(sync.FindNearestNpcSerial({100.0f, 0.0f, 100.0f}, 50.0f), 3002u);
    SYN_CHECK_EQ(sync.FindNearestNpcSerial({100.0f, 0.0f, 100.0f}, 5.0f), 0u);

    std::vector<std::uint8_t> mapBuf;
    std::vector<std::uint8_t> ndBuf;
    auto mapsRes = BuildSyntheticPortalMapTable(mapBuf, ndBuf);
    SYN_REQUIRE(mapsRes.Ok());
    const data::MapTable& maps = mapsRes.Value();
    const auto portal = sync.FindNearestPortal(maps, {110.0f, 0.0f, 110.0f}, 30.0f);
    SYN_REQUIRE(portal.has_value());
    SYN_CHECK_EQ(portal->portalIndex, 0u);
    SYN_CHECK_EQ(portal->destMapIndex, 0u);
    SYN_CHECK(!sync.FindNearestPortal(maps, {110.0f, 0.0f, 110.0f}, 5.0f).has_value());

    // 9. CombatSystem::CanExecuteAbility gate checks (cooldown, FP/SP, range)
    SYN_CHECK(combat.CanExecuteAbility(1u, 100u, 50u, 40.0f).allowed);
    SYN_CHECK(!combat.CanExecuteAbility(1u, 100u, 10u, 40.0f).allowed);  // insufficient SP
    SYN_CHECK(!combat.CanExecuteAbility(4u, 10u, 100u, 40.0f).allowed);  // insufficient FP
    SYN_CHECK(!combat.CanExecuteAbility(1u, 100u, 50u, 200.0f).allowed); // out of range
    SYN_REQUIRE(combat.BeginCast(1u, false, 0.1f, 2.0f, {}));
    combat.Step(0.15f);
    SYN_CHECK(!combat.CanExecuteAbility(1u, 100u, 50u, 40.0f).allowed); // on cooldown

    // 10. Wave-1 Skill/Force PT, Mastery progression (0x0041BBB0) & NetWorldSync reconciliation
    SYN_CHECK_EQ(RpgSystems::ComputeMasteryLevel(MasterySlot::Melee, 0u), 1u);
    SYN_CHECK_EQ(RpgSystems::ComputeMasteryLevel(MasterySlot::Melee, 10000000u), 99u);
    SYN_CHECK_EQ(RpgSystems::ComputeMasteryLevel(MasterySlot::WeaponCraft, 3000u), 90u);
    SYN_CHECK_EQ(RpgSystems::ComputeMasteryLevel(MasterySlot::Special, 15000u, true), 2u);

    sync.ReconcileMasteryPt(MasterySlot::Melee, 50000u);
    SYN_CHECK_EQ(rpg.MasteryPt(MasterySlot::Melee), 50000u);
    SYN_CHECK(rpg.MasteryLevel(MasterySlot::Melee) > 1u);
    SYN_CHECK(rpg.MeetsEquipRequirements(40u, 35u, MasterySlot::Melee, rpg.MasteryLevel(MasterySlot::Melee)));
    SYN_CHECK(!rpg.MeetsEquipRequirements(40u, 35u, MasterySlot::Melee, 99u));

    sync.ReconcileSkillPt(2u, 3500u);
    SYN_CHECK_EQ(rpg.SkillProgress(2u).level, 3u);
    rpg.AddSkillPt(2u, 16500u);
    SYN_CHECK_EQ(rpg.SkillProgress(2u).level, 5u);

    sync.ReconcileForceMasteryPt(1u, 25000u);
    SYN_CHECK_EQ(rpg.ForceMasteryProgress(1u).level, 5u);
    SYN_CHECK_EQ(rpg.MasteryPt(MasterySlot::Force), 25000u);

    sync.ReconcileBuddyEntry(BuddyEntry{0xB1u, "Lia", true, 1u, 0u});
    sync.ReconcileBuddyOnline(0xB1u, false);
    SYN_CHECK_EQ(endgame.OnlineBuddyCount(), std::size_t{0});
    sync.ReconcileDungeonGate(true, 3u, 0xD100u, true);
    sync.ReconcileDungeonState(true, 12u, 300u, 5u);
    SYN_CHECK(endgame.Dungeon().inDungeon);
    SYN_CHECK_EQ(endgame.Dungeon().missionProgress, 5u);

    // 11. Wave-2 NetWorldSync reconciliation (Siege, Animus, MAU, TransportShip, Patriarch/Vote, Nuclear)
    sync.ReconcileSiegeState(true, 512u, sync.LocalSerial(), 1u, 0u);
    SYN_CHECK(endgame.Siege().deployed);
    SYN_CHECK_EQ(endgame.Siege().kitItemIndex, 512u);
    SYN_CHECK_EQ(endgame.Siege().ownerSerial, sync.LocalSerial());

    sync.ReconcileAnimusSummon(0u, AnimusClass::Inanna, 0xA901u, 600u, 800u, 250u, 400u, 50000ull, 30u);
    SYN_CHECK(endgame.Animus().summoned);
    sync.ReconcileAnimusHp(720u);
    sync.ReconcileAnimusFp(310u);
    sync.ReconcileAnimusExp(65000ull, 31u);
    SYN_CHECK_EQ(endgame.Animus().hp, 720u);
    SYN_CHECK_EQ(endgame.Animus().level, 31u);
    sync.ReconcileAnimusRecall(0u, 0u);
    SYN_CHECK(!endgame.Animus().summoned);

    endgame.RegisterMauSlot(0u, MauUnitSlot{true, 1u, {1, 2, 3, 4, 5, 6}, 500u, 1000u, 20u, 80u});
    sync.ReconcileMauTake(0u, 0u);
    SYN_CHECK(endgame.Mau().mounted);
    sync.ReconcileMauPartDurability(0u, 350u, 1);
    SYN_CHECK_EQ(endgame.Mau().hangar[0].partDurabilities[1], 350u);
    sync.ReconcileMauAmmo(0u, 0u, 180u, 90u);
    SYN_CHECK_EQ(endgame.Mau().hangar[0].ammoMain, 180u);
    sync.ReconcileMauRepair(0u, 0u);
    SYN_CHECK_EQ(endgame.Mau().hangar[0].durability, 1000u);
    sync.ReconcileMauLeave(0u);
    SYN_CHECK(!endgame.Mau().mounted);

    sync.ReconcileTransportShipSchedule(1u, false, 0u, 45u);
    SYN_CHECK_EQ(endgame.TransportShip().remainingSec, 45u);
    sync.ReconcileTransportShipBoard(true);
    SYN_CHECK(endgame.TransportShip().boarded);

    net::PatriarchEvent patEv{};
    patEv.action = net::PatriarchEvent::Action::TaxRate;
    patEv.taxRate = 18u;
    sync.ApplyEvent(net::ZoneEvent{patEv});
    SYN_CHECK_EQ(endgame.Patriarch().taxRatePercent, 18u);

    net::NuclearEvent nucEv{};
    nucEv.action = net::NuclearEvent::Action::Launch;
    nucEv.raceCode = 1u;
    nucEv.missileIndex = 0u;
    nucEv.position = {50.0f, 0.0f, 60.0f};
    sync.ApplyEvent(net::ZoneEvent{nucEv});
    SYN_CHECK(endgame.ChipWar().nuclearAlert[1]);
    SYN_REQUIRE(!endgame.ChipWar().nuclearMissiles.empty());
}

SYN_TEST(RpgSystems, Wave3TradeTrunkUtsOreCraftAndTalicMixing)
{
    RpgSystems rpg;
    rpg.SetBalances(100000u, 500u);

    // 1. Trunk password, pages, gold & log [34,x]
    SYN_CHECK(!rpg.IsTrunkUnlocked());
    SYN_REQUIRE(rpg.CreateTrunkPassword("1234"));
    SYN_CHECK(rpg.HasTrunkPassword() && rpg.IsTrunkUnlocked());
    rpg.LockTrunk();
    SYN_CHECK(!rpg.IsTrunkUnlocked());
    SYN_CHECK(!rpg.LoginTrunk("wrong"));
    SYN_REQUIRE(rpg.LoginTrunk("1234"));
    SYN_REQUIRE(rpg.ChangeTrunkPassword("1234", "4321"));
    SYN_REQUIRE(rpg.ExtendTrunkPages(3u, 5000u));
    SYN_CHECK_EQ(rpg.TrunkUnlockedPages(), 3u);
    SYN_REQUIRE(rpg.TrunkDepositGold(150u));
    SYN_CHECK_EQ(rpg.TrunkGold(), 150ull);

    RpgItem gear{};
    gear.serial = 2001u;
    gear.tableCode = 1u;
    gear.itemIndex = 55u;
    SYN_REQUIRE(rpg.AddItemToBag(gear));
    SYN_REQUIRE(rpg.TrunkDepositItemChecked(0u, 42u));
    SYN_CHECK(!rpg.TrunkDepositItemChecked(0u, 90u)); // Page 4 locked (> 3 pages)
    SYN_REQUIRE(rpg.TrunkWithdrawItemChecked(42u, 0u));
    SYN_CHECK(rpg.TrunkLogs().size() >= std::size_t{4});

    // 2. Extended P2P Trade ask/accept/gold/confirm [18,x]
    rpg.RecordIncomingTradeRequest(10u, 0x555u, "Merchant");
    SYN_CHECK(rpg.Trade().pendingIncomingRequest);
    SYN_REQUIRE(rpg.AcceptIncomingTrade(true));
    SYN_REQUIRE(rpg.AddSelfTradeItem(0u));
    SYN_REQUIRE(rpg.SetSelfTradeDalant(1000u));
    SYN_REQUIRE(rpg.SetSelfTradeGold(50u));
    rpg.LockSelfTrade();
    rpg.ConfirmSelfTrade();
    RpgItem peerGear{};
    peerGear.serial = 3001u;
    peerGear.tableCode = 6u;
    peerGear.itemIndex = 88u;
    rpg.SetPeerTradeOffer({peerGear}, 2000u, true);
    rpg.SetPeerTradeGold(25u);
    rpg.SetPeerTradeConfirmed(true);
    SYN_REQUIRE(rpg.ConfirmTradeExtended());
    SYN_CHECK_EQ(rpg.BagSlot(0).itemIndex, 88u);

    // 3. UTS Auction House filter, cancel & tax [30,x]
    rpg.SetUtsTaxRate(10u);
    SYN_REQUIRE(rpg.RegisterUtsListing(0u, 10000u, "SellerA", 6u, 35u, 2u));
    const auto hits = rpg.QueryUtsListings(UtsSearchFilter{std::uint8_t{6u}, "Seller", 30u, 45u, 15000u});
    SYN_REQUIRE(hits.size() == std::size_t{1});
    SYN_REQUIRE(rpg.BuyUtsListingWithTax(hits[0].listingId));
    SYN_CHECK_EQ(rpg.UtsTaxCollected(), 1000ull);

    SYN_REQUIRE(rpg.RegisterUtsListing(0u, 5000u, "SellerA", 6u, 35u, 2u));
    const auto hits2 = rpg.QueryUtsListings(UtsSearchFilter{});
    SYN_REQUIRE(hits2.size() == std::size_t{1});
    SYN_REQUIRE(rpg.CancelUtsListing(hits2[0].listingId));
    SYN_CHECK_EQ(rpg.BagSlot(0).itemIndex, 88u);

    // 4. Ore processing, Craft & Talic Mixing [14,x] & [7,x]
    RpgItem ore{};
    ore.serial = 4001u;
    ore.tableCode = 16u;
    ore.itemIndex = 2u;
    ore.quantity = 3u;
    ore.isOre = true;
    SYN_REQUIRE(rpg.AddItemToBag(ore));
    SYN_REQUIRE(rpg.ProcessOreWithTable(1u, 17u, 91u, 5u, 100u));
    SYN_CHECK_EQ(rpg.BagSlot(1).quantity, 2u);
    SYN_CHECK_EQ(rpg.BagSlot(2).itemIndex, 91u);

    SYN_REQUIRE(rpg.CraftItem({CraftIngredient{2u, 2u}}, 6u, 777u, 1u, 500u, true));
    SYN_CHECK_EQ(rpg.BagSlot(2).quantity, 3u);
    SYN_CHECK_EQ(rpg.BagSlot(3).itemIndex, 777u);

    SYN_REQUIRE(rpg.MixTalicOrCombine(3u, 2u, {}, 6u, 778u, RpgSystems::PackUpgradeBits(1u, {0u}), 250u, true));
    SYN_CHECK_EQ(rpg.BagSlot(3).itemIndex, 778u);
    SYN_CHECK_EQ(RpgSystems::UnpackUpgradeLevel(rpg.BagSlot(3).upgradeBits), 1u);
}

namespace
{
std::filesystem::path FindInstallDataFile(const std::filesystem::path& primaryDir,
                                          const std::filesystem::path& fallbackDir,
                                          std::string_view fileName)
{
    auto lower = [](std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    const std::string target = lower(std::string(fileName));
    for (const std::filesystem::path& dir : {primaryDir, fallbackDir})
    {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        {
            if (it->is_regular_file(ec) && lower(it->path().filename().string()) == target)
            {
                return it->path();
            }
        }
    }
    return {};
}
} // namespace

SYN_TEST(AcceptanceGate, Gm26FullInstallDatabaseCrossIntegrity)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = data::LoadItemTables(FindInstallDataFile(dataTable, enPh, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const data::ItemTables& items = loadedItems.Value()->tables;

    const auto loadedNames = data::LoadItemNames(FindInstallDataFile(enPh, dataTable, "NDItem.edf"));
    SYN_REQUIRE(loadedNames);
    const data::ItemNames& itemNames = loadedNames.Value()->names;
    SYN_CHECK(itemNames.NameSectionCount() > 0u);

    const auto loadedMaps = data::LoadMapTable(FindInstallDataFile(dataTable, enPh, "Map.edf"),
                                               FindInstallDataFile(enPh, dataTable, "NDMap.edf"));
    SYN_REQUIRE(loadedMaps);
    const data::MapTable& maps = loadedMaps.Value()->table;
    SYN_REQUIRE(maps.MapCount() > 0u);

    const auto loadedChars = data::LoadCharacterTables(FindInstallDataFile(dataTable, enPh, "Character.edf"),
                                                       FindInstallDataFile(enPh, dataTable, "NDCharacter.edf"));
    SYN_REQUIRE(loadedChars);
    const data::CharacterTables& chars = loadedChars.Value()->table;
    SYN_CHECK(chars.MonsterCount() > 0u);
    SYN_CHECK(chars.ClassCount() > 0u);

    const auto loadedSf = data::LoadSkillForceTables(FindInstallDataFile(dataTable, enPh, "SkillForce.edf"),
                                                     FindInstallDataFile(enPh, dataTable, "NDSkillForce.edf"));
    SYN_REQUIRE(loadedSf);
    const data::SkillForceTables& skillForce = loadedSf.Value()->table;
    SYN_REQUIRE(skillForce.Count() > 0u);

    const auto loadedStores = data::LoadStoreTables(FindInstallDataFile(dataTable, enPh, "Store.edf"),
                                                    FindInstallDataFile(enPh, dataTable, "NDStore.edf"));
    SYN_REQUIRE(loadedStores);
    const data::StoreTables& stores = loadedStores.Value()->table;
    SYN_REQUIRE(stores.Count() > 0u);

    const auto loadedQuests = data::LoadQuestTables(FindInstallDataFile(dataTable, enPh, "Quest.edf"),
                                                    FindInstallDataFile(enPh, dataTable, "NDQuest.edf"));
    SYN_REQUIRE(loadedQuests);
    const data::QuestTables& quests = loadedQuests.Value()->table;
    SYN_REQUIRE(quests.Count() > 0u);

    const std::vector<data::ItemRecipeEntry> recipes = data::ParseItemRecipes(items);
    SYN_REQUIRE(!recipes.empty());

    // 1. Store items resolve in ItemTables::ReadItemInfo + ItemNames
    std::size_t totalStoreItems = 0;
    std::size_t resolvedStoreItems = 0;
    std::size_t namedStoreItems = 0;
    for (std::size_t s = 0; s < stores.Count(); ++s)
    {
        const data::StoreEntry& storeEntry = stores.Entry(s);
        for (const data::StoreItemRef& ref : storeEntry.items)
        {
            ++totalStoreItems;
            const auto row = items.FindRowByCode(ref.tableCode, ref.itemCode);
            if (row.has_value())
            {
                const data::ItemBaseInfo info = items.ReadItemInfo(ref.tableCode, *row);
                if (info.valid && info.code == ref.itemCode)
                {
                    ++resolvedStoreItems;
                    if (!itemNames.Name(ref.tableCode, *row).empty())
                    {
                        ++namedStoreItems;
                    }
                }
            }
        }
    }
    SYN_CHECK(totalStoreItems > 0u);
    SYN_CHECK(resolvedStoreItems > 0u);
    SYN_CHECK(namedStoreItems > 0u);
    SYN_CHECK(resolvedStoreItems * 100u >= totalStoreItems * 90u);

    // 2. Quest reward items resolve in ItemTables::ReadItemInfo
    std::size_t totalQuestRewards = 0;
    std::size_t resolvedQuestRewards = 0;
    for (std::size_t q = 0; q < quests.Count(); ++q)
    {
        const data::QuestEntry& qEntry = quests.Entry(q);
        for (const data::QuestRewardItem& reward : qEntry.rewardItems)
        {
            if (!reward.Valid())
            {
                continue;
            }
            ++totalQuestRewards;
            const auto row = items.FindRowByCode(reward.tableCode, reward.itemCode);
            if (row.has_value())
            {
                const data::ItemBaseInfo info = items.ReadItemInfo(reward.tableCode, *row);
                if (info.valid && info.code == reward.itemCode)
                {
                    ++resolvedQuestRewards;
                }
            }
        }
    }
    SYN_CHECK(totalQuestRewards > 0u);
    SYN_CHECK(resolvedQuestRewards > 0u);
    SYN_CHECK(resolvedQuestRewards * 100u >= totalQuestRewards * 95u);

    // 3. Map portals resolve valid destination maps via MapTable::FindMapByIndex + NetWorldSync::FindNearestPortal
    std::size_t usablePortalsWithLinks = 0;
    std::size_t resolvedDestMaps = 0;
    bool testedLivePortalProximity = false;
    for (std::size_t m = 0; m < maps.MapCount(); ++m)
    {
        const data::MapEntry& mapEntry = maps.Map(m);
        for (std::size_t p = 0; p < mapEntry.portals.size(); ++p)
        {
            const data::MapPortalInfo portal = maps.DecodePortal(m, p);
            if (!portal.valid || !portal.usable || portal.decodedLinkCount == 0u ||
                portal.destMapIndex == data::kInvalidMapPortalIndex)
            {
                continue;
            }
            ++usablePortalsWithLinks;
            const data::MapEntry* destMap = maps.FindMapByIndex(portal.destMapIndex);
            if (destMap != nullptr)
            {
                ++resolvedDestMaps;
            }
            if (!testedLivePortalProximity && m < 65535u)
            {
                EntityStore store;
                SpatialGrid grid(128.0f);
                NetWorldSync sync(store, grid);
                net::ZoneConnectedEvent conn{};
                conn.worldSerial = 1u;
                conn.base.mapIndex = static_cast<std::uint16_t>(m);
                conn.base.position = {portal.position[0], portal.position[1], portal.position[2]};
                sync.ApplyEvent(net::ZoneEvent{conn});
                const auto foundPortal = sync.FindNearestPortal(maps, conn.base.position, 25.0f);
                SYN_CHECK(foundPortal.has_value());
                if (foundPortal.has_value())
                {
                    SYN_CHECK(maps.FindMapByIndex(foundPortal->destMapIndex) != nullptr);
                }
                testedLivePortalProximity = true;
            }
        }
    }
    SYN_CHECK(usablePortalsWithLinks > 0u);
    SYN_CHECK_EQ(resolvedDestMaps, usablePortalsWithLinks);
    SYN_CHECK(testedLivePortalProximity);

    // 4. Real SkillForceTables entries register into CombatSystem::RegisterAbilitySpec & evaluate CanExecuteAbility
    CombatSystem combat;
    std::size_t registeredSkills = 0;
    std::uint16_t testedFpAbility = 0xFFFFu;
    data::SkillForceEntry testedFpEntry{};
    std::uint16_t testedSpAbility = 0xFFFFu;
    data::SkillForceEntry testedSpEntry{};

    for (std::size_t i = 0; i < skillForce.Count(data::SkillForceGroup::Force); ++i)
    {
        const data::SkillForceEntry& e = skillForce.Entry(data::SkillForceGroup::Force, i);
        if (e.actDelayMs > 0.0f && e.needFp > 0u && e.range > 0.0f)
        {
            const std::uint16_t abilityId = static_cast<std::uint16_t>(1000u + (registeredSkills++));
            combat.RegisterAbilitySpec(abilityId, AbilitySpec{e.needFp, e.needSp, e.range,
                                                              e.actDelayMs * 0.001f, 0.25f, true});
            if (testedFpAbility == 0xFFFFu)
            {
                testedFpAbility = abilityId;
                testedFpEntry = e;
            }
            if (registeredSkills >= 16u)
            {
                break;
            }
        }
    }
    for (std::size_t i = 0; i < skillForce.Count(data::SkillForceGroup::Skill); ++i)
    {
        const data::SkillForceEntry& e = skillForce.Entry(data::SkillForceGroup::Skill, i);
        if (e.actDelayMs > 0.0f && e.needSp > 0u)
        {
            const std::uint16_t abilityId = static_cast<std::uint16_t>(2000u + i);
            const float effRange = (e.range > 0.0f) ? e.range : 65.0f;
            combat.RegisterAbilitySpec(abilityId, AbilitySpec{e.needFp, e.needSp, effRange,
                                                              e.actDelayMs * 0.001f, 0.25f, false});
            ++registeredSkills;
            if (testedSpAbility == 0xFFFFu)
            {
                testedSpAbility = abilityId;
                testedSpEntry = e;
            }
            break;
        }
    }
    SYN_REQUIRE(testedFpAbility != 0xFFFFu);
    SYN_REQUIRE(testedSpAbility != 0xFFFFu);
    SYN_CHECK(combat.CanExecuteAbility(testedFpAbility, testedFpEntry.needFp + 10u, testedFpEntry.needSp + 10u,
                                       testedFpEntry.range * 0.5f)
                  .allowed);
    SYN_CHECK(!combat.CanExecuteAbility(testedFpAbility, 0u, 9999u, testedFpEntry.range * 0.5f).allowed);
    SYN_CHECK(!combat.CanExecuteAbility(testedFpAbility, 9999u, 9999u, testedFpEntry.range + 50.0f).allowed);
    SYN_CHECK(combat.CanExecuteAbility(testedSpAbility, 9999u, testedSpEntry.needSp + 10u, 30.0f).allowed);
    SYN_CHECK(!combat.CanExecuteAbility(testedSpAbility, 9999u, 0u, 30.0f).allowed);

    SYN_REQUIRE(combat.BeginCast(testedFpAbility, true, 0.1f, testedFpEntry.actDelayMs * 0.001f, {}));
    combat.Step(0.15f);
    SYN_CHECK(!combat.CanExecuteAbility(testedFpAbility, 9999u, 9999u, testedFpEntry.range * 0.5f).allowed);

    ctx.Note(std::format("GM-26 CrossIntegrity: storeItems={}/{}, questRewards={}/{}, portals={}/{}, recipes={}, "
                         "skillsRegistered={}",
                         resolvedStoreItems, totalStoreItems, resolvedQuestRewards, totalQuestRewards,
                         resolvedDestMaps, usablePortalsWithLinks, recipes.size(), registeredSkills));
}

SYN_TEST(RpgSystems, Wave3NetWorldSyncTrunkTradeUtsAndItemCraft)
{
    EntityStore store;
    SpatialGrid grid;
    NetWorldSync sync(store, grid);
    RpgSystems rpg;
    sync.SetRpgSystems(&rpg);

    // Trunk open + money IO
    net::TrunkEvent trunkOpen{};
    trunkOpen.action = net::TrunkEvent::Action::OpenContents;
    trunkOpen.stdPages = 2u;
    trunkOpen.extPages = 1u;
    trunkOpen.bankDalant = 25000.0;
    trunkOpen.bankGold = 400.0;
    trunkOpen.stdItems.push_back(net::TrunkItemEntry{701u, 1u, 333u, 10u, 99u, 0xFFFFFFFFu, 0u, 0u, 0u});
    sync.ApplyEvent(net::ZoneEvent{trunkOpen});
    SYN_CHECK(rpg.IsTrunkUnlocked());
    SYN_CHECK_EQ(rpg.TrunkUnlockedPages(), 3u);
    SYN_CHECK_EQ(rpg.TrunkDalant(), 25000u);
    SYN_CHECK_EQ(rpg.TrunkSlot(0).itemIndex, 333u);

    // P2P Trade session -> peer item + money -> completed
    net::TradeP2pEvent tradeStart{};
    tradeStart.action = net::TradeP2pEvent::Action::SessionStarted;
    tradeStart.answerSerial = 888u;
    sync.ApplyEvent(net::ZoneEvent{tradeStart});
    SYN_CHECK(rpg.Trade().active);

    net::TradeP2pEvent peerItem{};
    peerItem.action = net::TradeP2pEvent::Action::PeerAddedItem;
    peerItem.slot = 0u;
    peerItem.tableCode = 2u;
    peerItem.itemIndex = 444u;
    peerItem.quantity = 3u;
    sync.ApplyEvent(net::ZoneEvent{peerItem});

    net::TradeP2pEvent peerOk{};
    peerOk.action = net::TradeP2pEvent::Action::PeerPressedOk;
    sync.ApplyEvent(net::ZoneEvent{peerOk});

    net::TradeP2pEvent selfOk{};
    selfOk.action = net::TradeP2pEvent::Action::OkResult;
    sync.ApplyEvent(net::ZoneEvent{selfOk});

    net::TradeP2pEvent completed{};
    completed.action = net::TradeP2pEvent::Action::Completed;
    completed.newDalant = 50000u;
    completed.newGold = 90u;
    sync.ApplyEvent(net::ZoneEvent{completed});
    SYN_CHECK(!rpg.Trade().active);
    SYN_CHECK_EQ(rpg.Dalant(), 50000u);
    SYN_CHECK_EQ(rpg.BagSlot(0).itemIndex, 444u);

    // UTS tax sync + search + buy
    net::UtsEvent taxEv{};
    taxEv.action = net::UtsEvent::Action::TaxSync;
    taxEv.taxRate = 7u;
    sync.ApplyEvent(net::ZoneEvent{taxEv});
    SYN_CHECK_EQ(rpg.UtsTaxRatePercent(), 7u);

    net::UtsEvent buyEv{};
    buyEv.action = net::UtsEvent::Action::BuyResult;
    buyEv.newDalant = 42000u;
    buyEv.buyResults.push_back(net::UtsBuyResultEntry{0u, 0u, 801u, 3u, 555u, 1u, 100u, 0xFFFFFFFFu});
    sync.ApplyEvent(net::ZoneEvent{buyEv});
    SYN_CHECK_EQ(rpg.Dalant(), 42000u);
    SYN_CHECK_EQ(rpg.BagSlot(1).itemIndex, 555u);

    // Item craft / talic upgrade
    net::ItemCraftEvent upgradeEv{};
    upgradeEv.action = net::ItemCraftEvent::Action::TalicUpgradeResult;
    upgradeEv.itemSerial = 801u;
    upgradeEv.lvBit = RpgSystems::PackUpgradeBits(2u, {1u, 0u, 0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu, 0x0Fu});
    sync.ApplyEvent(net::ZoneEvent{upgradeEv});
    SYN_CHECK_EQ(RpgSystems::UnpackUpgradeLevel(rpg.BagSlot(1).upgradeBits), 2u);
}
} // namespace synaptix::world::tests
