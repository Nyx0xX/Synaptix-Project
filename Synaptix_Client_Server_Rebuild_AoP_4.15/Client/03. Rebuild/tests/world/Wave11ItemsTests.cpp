#include "TestHarness.h"
#include "world/WorldWave11Items.h"

#include <array>
#include <vector>

namespace synaptix::world::tests
{
SYN_TEST(WorldWave11Items, BoardObjectsMacrosGroundItemsAndAnimus)
{
    // 1. Factory by tag (sub_0046BF80 / sub_0046C640) & CMacroItem (sub_0046B7B0)
    const auto itemObj = CreateBoardObjectByTag(1u, 6u, 42u);
    SYN_REQUIRE(itemObj.has_value());
    SYN_CHECK(itemObj->objectType == BoardObjectType::Item);
    SYN_CHECK_EQ(itemObj->item.tableCode, static_cast<std::uint8_t>(6u));
    SYN_CHECK_EQ(itemObj->serial, 42u);

    const auto gestureObj = CreateBoardObjectByTag(6u, 6u, 3u);
    SYN_REQUIRE(gestureObj.has_value());
    SYN_CHECK(gestureObj->objectType == BoardObjectType::Gesture);
    SYN_CHECK_EQ(gestureObj->item.itemIndex, 0xF0000003u);

    const auto macroObj = CreateBoardObjectByTag(7u, 7u, 4u);
    SYN_REQUIRE(macroObj.has_value());
    SYN_CHECK(macroObj->objectType == BoardObjectType::Macro);
    SYN_CHECK_EQ(macroObj->macro.nameStringId, 0x8F0u);
    SYN_CHECK_EQ(macroObj->macro.category, static_cast<std::uint8_t>(2u));
    SYN_CHECK_EQ(macroObj->macro.serial, 0xF0000004u);

    CMacroItem macroPreset0{};
    SYN_CHECK(macroPreset0.InitPreset(7u, 0));
    SYN_CHECK_EQ(macroPreset0.nameStringId, 0x8ECu);
    SYN_CHECK_EQ(macroPreset0.category, static_cast<std::uint8_t>(1u));
    SYN_CHECK(!macroPreset0.InitPreset(7u, 9));

    // 2. CObjectBoard search (sub_0046C5A0 / sub_0045FCD0) & LinkBoardObject (sub_0046B010)
    CObjectBoard board;
    board.objects.push_back(*itemObj);
    board.objects.push_back(*macroObj);
    SYN_CHECK(board.FindByTypeAndSerial(BoardObjectType::Item, 42u) != nullptr);
    SYN_CHECK(board.FindByTypeAndSerial(BoardObjectType::Animus, 42u) == nullptr);
    SYN_CHECK(board.FindBySerial(0xFFFFFFFFu) == nullptr);
    SYN_CHECK(board.FindBySerial(4u) != nullptr);

    CBoardObject animusDst{};
    animusDst.objectType = BoardObjectType::Animus;
    CBoardObject animusSrc = *itemObj;
    animusSrc.item.durability = 250u;
    animusSrc.item.maxDurability = 120u;
    animusSrc.animus.exp = 5000ULL;
    SYN_CHECK(LinkBoardObject(animusDst, animusSrc));
    SYN_CHECK_EQ(animusDst.animus.hp, 250u);
    SYN_CHECK_EQ(animusDst.animus.fp, 120u);

    // 3. CItemData attack hand, melee/ranged, potion match (sub_004637E0 / 463890 / 463D00)
    CItemData weapon{};
    weapon.tableCode = 6u;
    weapon.modelCode = 0x0500u; // subtype 5 -> hand 1, ranged (1)
    SYN_CHECK_EQ(weapon.GetAttackHandGroup(), static_cast<std::int8_t>(1));
    SYN_CHECK_EQ(weapon.ClassifyMeleeOrRanged(), static_cast<std::int8_t>(1));
    weapon.modelCode = 0x0100u; // subtype 1 -> hand 3 (2H), melee (0)
    SYN_CHECK_EQ(weapon.GetAttackHandGroup(), static_cast<std::int8_t>(3));
    SYN_CHECK_EQ(weapon.ClassifyMeleeOrRanged(), static_cast<std::int8_t>(0));
    weapon.modelCode = 0x0200u; // subtype 2 -> hand 4 (staff)
    SYN_CHECK_EQ(weapon.GetAttackHandGroup(), static_cast<std::int8_t>(4));

    CItemData potion{};
    potion.tableCode = 0xBu;
    potion.potionEffectIds = {12u, 24u};
    const std::array<std::uint8_t, 2> activeEffects{5u, 24u};
    SYN_CHECK(potion.MatchesPotionEffects(activeEffects));
    const std::array<std::uint8_t, 1> otherEffects{99u};
    SYN_CHECK(!potion.MatchesPotionEffects(otherEffects));

    // 4. CGroundItem reset + glow nibble bits 20..23 (sub_0046E160 / 46E260)
    CGroundItem ground{};
    ground.Reset(0.35f);
    SYN_CHECK_EQ(ground.meshId, kDefaultGroundMeshId);
    SYN_CHECK_EQ(ground.gradeNibble, static_cast<std::uint8_t>(0xFFu));
    SYN_CHECK(ground.SetItemMeshAndGlow(6u, (5u << 28) | 0x123u, 0x00001234u));
    SYN_CHECK_EQ(ground.meshId, 0x00501234u);
    SYN_CHECK_EQ(ground.glowType, static_cast<std::uint8_t>(5u));

    // 5. CAnimusItem EXP/level/HP/FP update (sub_00467480)
    const std::array<AnimusLevelRecord, 2> levels{{
        {1u, 1000ULL, 300u, 100u, 1000u, 5u},
        {2u, 3000ULL, 600u, 200u, 1000u, 8u},
    }};
    CAnimusItem animus{};
    animus.hp = 9999u;
    animus.fp = 9999u;
    animus.UpdateExpAndStats(2000ULL, levels);
    SYN_CHECK_EQ(animus.level, static_cast<std::uint8_t>(2u));
    SYN_CHECK_EQ(animus.hp, 600u);
    SYN_CHECK_EQ(animus.fp, 200u);
    SYN_CHECK(animus.expPercent > 49.0f && animus.expPercent < 51.0f);
}

SYN_TEST(WorldWave11Items, EquipBoardInvenBoardAndUnitItem)
{
    // 1. CEquipBoard eligibility, cache, type 0x11 clamped bonus, type 0x1C race match
    CEquipBoard equip;
    EquipPlayerContext player{};
    player.level = 45u;
    player.raceCode = 0u;

    CItemData twoHandWeapon{};
    twoHandWeapon.tableCode = 6u;
    twoHandWeapon.itemIndex = 10u;
    twoHandWeapon.serial = 700u;
    twoHandWeapon.modelCode = 0x0100u; // hand group 3 (2H)
    twoHandWeapon.equipLevelMin = 40u;

    CBoardObject shieldSlot{};
    shieldSlot.objectType = BoardObjectType::Item;
    shieldSlot.serial = 701u;
    shieldSlot.item.tableCode = 7u;
    equip.slots[6] = shieldSlot; // slot 6 = shield

    const auto blocked2H = equip.CheckEquipEligibility(twoHandWeapon, 3u, player);
    SYN_CHECK(!blocked2H.eligible);
    SYN_CHECK_EQ(blocked2H.errorStringId, 0xA5u);

    equip.slots[6] = CBoardObject{};
    SYN_CHECK(equip.CheckEquipEligibility(twoHandWeapon, 3u, player).eligible);

    equip.slots[10] = shieldSlot;
    equip.slots[10].serial = 888u;
    equip.RefreshEquipSlotIdCache();
    SYN_CHECK_EQ(equip.cachedSlotSerials[0], 888);
    SYN_CHECK_EQ(equip.cachedSlotSerials[6], -1);

    CBoardObject ring1{};
    ring1.objectType = BoardObjectType::Item;
    ring1.serial = 900u;
    ring1.item.tableCode = 0x11u;
    ring1.item.itemIndex = 50u;
    ring1.item.quantity = 2u;
    ring1.item.type11GroupId = 3u;
    ring1.item.type11Effects = {{2u, 10.0f, 15.0f}};
    equip.slots[8] = ring1;
    // 2 * 10.0 = 20.0, clamped to 15.0 (sub_00477AA0 / sub_00477D00)
    SYN_CHECK(equip.GetTotalType11EffectBonus(2u, false) == 15.0f);

    CBoardObject raceCharm{};
    raceCharm.objectType = BoardObjectType::Item;
    raceCharm.serial = 905u;
    raceCharm.item.tableCode = 0x1Cu;
    raceCharm.item.type1CRaceTag = "BELLATO";
    equip.slots[14] = raceCharm;
    SYN_CHECK(equip.HasMatchingType1CRaceItem(10, 0u));

    // 2. CInvenBoard cache, ammo search, merge cap 99, split, swap SFX, destroy guard
    CInvenBoard inven;
    CBoardObject ammo{};
    ammo.objectType = BoardObjectType::Item;
    ammo.serial = 1001u;
    ammo.item.tableCode = 15u;
    ammo.item.itemIndex = 12u;
    ammo.item.ammoSubType = 3u; // outside 5..10
    ammo.item.stackable = true;
    ammo.item.quantity = 60u;
    SYN_CHECK(inven.PlaceObjectInSlot(0u, 0u, ammo));
    inven.RefreshBagIdCache();
    SYN_CHECK_EQ(inven.cachedBagSerials[0], 1001);

    const auto ammoFound = inven.FindFirstNonSpecialAmmo(true);
    SYN_REQUIRE(ammoFound.has_value());
    SYN_CHECK_EQ(ammoFound->first, static_cast<std::uint8_t>(0u));
    SYN_CHECK_EQ(ammoFound->second, static_cast<std::uint8_t>(0u));

    CBoardObject moreAmmo = ammo;
    moreAmmo.serial = 1002u;
    moreAmmo.item.quantity = 50u;
    inven.cursorItem = moreAmmo;
    inven.cursorSrcBoardMode = 0u;
    inven.cursorSrcBag = 0u;
    inven.cursorSrcSlot = 1u;
    SYN_CHECK(inven.MergeCursorStackCap99(0u, 0u)); // 60 + 50 -> 99 in slot (0,0), 11 returned to (0,1)
    SYN_CHECK_EQ(inven.bags[0][0].item.quantity, static_cast<std::uint8_t>(99u));
    SYN_CHECK_EQ(inven.bags[0][1].item.quantity, static_cast<std::uint8_t>(11u));

    inven.cursorSrcBag = 0u;
    inven.cursorSrcSlot = 0u;
    SYN_CHECK(inven.SplitStackToSlot(0u, 2u, 20u));
    SYN_CHECK_EQ(inven.bags[0][0].item.quantity, static_cast<std::uint8_t>(79u));
    SYN_CHECK_EQ(inven.bags[0][2].item.quantity, static_cast<std::uint8_t>(20u));

    inven.cursorItem = moreAmmo;
    const auto swapRes = inven.SwapCursorWithSlot(1u, 0u, 2u);
    SYN_CHECK(swapRes.success);
    SYN_CHECK_EQ(swapRes.sfxId, 0x42A6Bu);

    inven.bags[0][2].locked = true;
    const auto destroyGuard = inven.GuardDestroyOrSell(0u, 2u, true, false);
    SYN_CHECK_EQ(destroyGuard.errorStringId, 0x175u);

    inven.cursorSrcBoardMode = 39u;
    const auto route39 = inven.RouteEmptySlotClick(0u, 0u, 5u);
    SYN_CHECK(route39.success);
    SYN_CHECK_EQ(route39.routedHandlerMode, static_cast<std::uint8_t>(39u));

    // 3. CUnitItem (MAU parts/weapons/backpack/stats)
    CUnitItem unit;
    UnitFrameInitData frame{1u, 2.0f, {10u, 11u, 12u, 13u, 14u, 15u}};
    SYN_CHECK(unit.InitFromFrame(frame));
    unit.parts[0]->defense = 100u;
    unit.parts[1]->defense = 100u;
    unit.parts[0]->moveSpeedBonus = 60u;
    unit.parts[1]->moveSpeedBonus = 50u;
    unit.parts[0]->delayReduction = 0.5f;
    unit.parts[0]->elementalResists[2] = 25;
    unit.parts[1]->elementalResists[2] = 15;
    SYN_CHECK_EQ(unit.ComputeWeightedDefense(), 60u); // 100*0.2 + 100*0.4
    SYN_CHECK_EQ(unit.ComputeMoveSpeedBonus(), static_cast<std::uint8_t>(99u));
    SYN_CHECK(unit.ComputeAttackDelay() > 22.4f && unit.ComputeAttackDelay() < 22.6f);
    SYN_CHECK_EQ(unit.ComputeElementalResist(2u), static_cast<std::int16_t>(40));

    UnitSlotItem wp{};
    wp.ammoType = 4;
    SYN_CHECK(unit.EquipByUnifiedSlot(6u, wp, true));
    UnitSlotItem bp{};
    bp.ammoType = 4;
    SYN_CHECK(unit.InstallByCategorySlot(1u, 5u, bp)); // backpack index 3
    SYN_CHECK_EQ(unit.FindMatchingAmmoBackpack(40u), static_cast<std::int8_t>(3));
}
} // namespace synaptix::world::tests
