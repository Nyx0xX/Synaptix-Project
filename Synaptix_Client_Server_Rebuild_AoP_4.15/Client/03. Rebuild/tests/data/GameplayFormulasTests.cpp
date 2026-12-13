#include "TestHarness.h"

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/MapTable.h"
#include "data/StringTable.h"
#include "data/tables/GameplayFormulas.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
std::string LowerAscii(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::filesystem::path FindFile(const std::filesystem::path& folder, const std::string& name)
{
    std::error_code error;
    const std::string target = LowerAscii(name);
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        if (it->is_regular_file(error) && LowerAscii(it->path().filename().string()) == target)
        {
            return it->path();
        }
    }
    return {};
}

bool Near(float actual, float expected, float eps = 1e-3f) noexcept
{
    return std::fabs(actual - expected) <= eps;
}
} // namespace

SYN_TEST(GameplayFormulas, SyntheticBitfieldMasteryAndRle)
{
    // 1. Upgrade bitfield decode/encode round-trip (sub_465080 / sub_465220)
    const DecodedUpgradeSlots none = DecodeUpgradeBitfield(0xFFFFFFFFu);
    SYN_CHECK_EQ(none.maxSlots, static_cast<std::uint8_t>(0));
    SYN_CHECK_EQ(none.filledSlots, static_cast<std::uint8_t>(0));

    DecodedUpgradeSlots slots;
    slots.maxSlots = 7;
    slots.filledSlots = 4;
    slots.talics[0] = 0; // Keen
    slots.talics[1] = 0; // Keen
    slots.talics[2] = 0; // Keen
    slots.talics[3] = 7; // Sacred Fire
    const std::uint32_t encoded = EncodeUpgradeBitfield(slots);
    const DecodedUpgradeSlots decoded = DecodeUpgradeBitfield(encoded);
    SYN_CHECK_EQ(decoded.maxSlots, static_cast<std::uint8_t>(7));
    SYN_CHECK_EQ(decoded.filledSlots, static_cast<std::uint8_t>(4));
    SYN_CHECK_EQ(decoded.CountTalic(0), static_cast<std::uint8_t>(3));
    SYN_CHECK_EQ(decoded.CountTalic(7), static_cast<std::uint8_t>(1));
    SYN_CHECK(decoded.HasElementalTalic());

    // Clamping maxSlots > 7
    const DecodedUpgradeSlots clamped = DecodeUpgradeBitfield(0xF0000000u);
    SYN_CHECK_EQ(clamped.maxSlots, kMaxUpgradeSlots);

    // 2. Skill/Force PT/GM mastery helpers (sub_466260 / sub_4662C0 / sub_466700 / sub_466780)
    SYN_CHECK_EQ(ClampSkillForceMastery(0, 0), static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(ClampSkillForceMastery(3, 2), static_cast<std::uint8_t>(5));
    SYN_CHECK_EQ(ClampSkillForceMastery(7, 3), static_cast<std::uint8_t>(7));
    SYN_CHECK_EQ(SkillForceMasteryTier(1), static_cast<std::uint8_t>(0));
    SYN_CHECK_EQ(SkillForceMasteryTier(3), static_cast<std::uint8_t>(0));
    SYN_CHECK_EQ(SkillForceMasteryTier(4), static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(SkillForceMasteryTier(6), static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(SkillForceMasteryTier(7), static_cast<std::uint8_t>(2));

    SkillForceEntry skill;
    skill.durationMs = {10000, 15000, 20000, 25000, 30000, 35000, 60000};
    skill.effects[0].effectCode = 5;
    skill.effects[0].levelValues = {1.1f, 1.2f, 1.3f, 1.4f, 1.5f, 1.6f, 2.0f};
    const EvaluatedSkillForce lv1 = EvaluateSkillForceAtMastery(skill, 1);
    SYN_CHECK_EQ(lv1.effectiveLevel, static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(lv1.masteryTier, static_cast<std::uint8_t>(0));
    SYN_CHECK(!lv1.isGm);
    SYN_CHECK_EQ(lv1.durationMs, 10000u);
    SYN_CHECK(Near(lv1.primaryEffectValue, 1.1f));

    const EvaluatedSkillForce gm = EvaluateSkillForceAtMastery(skill, 6, 2);
    SYN_CHECK_EQ(gm.effectiveLevel, static_cast<std::uint8_t>(7));
    SYN_CHECK_EQ(gm.masteryTier, static_cast<std::uint8_t>(2));
    SYN_CHECK(gm.isGm);
    SYN_CHECK_EQ(gm.durationMs, 60000u);
    SYN_CHECK(Near(gm.primaryEffectValue, 2.0f));

    // 3. Recipe validation (split stacks, missing ingredient, insufficient fee, race mismatch)
    ItemRecipeEntry recipe;
    recipe.outputTable = 6;
    recipe.fee = 500;
    recipe.raceMask = 0x03; // Bellato M/F
    recipe.materialCount = 1;
    recipe.materials[0].tableIndex = 17;
    recipe.materials[0].itemCode = 0x12345678u;
    recipe.materials[0].count = 10;

    const std::array<InventoryItemStack, 2> splitStacks = {
        InventoryItemStack{17, 0x12345678u, 4},
        InventoryItemStack{17, 0x12345678u, 6},
    };
    SYN_CHECK(ValidateItemRecipe(recipe, splitStacks, 0, 500).valid);
    SYN_CHECK(ValidateItemRecipe(recipe, splitStacks, 4, 500).raceMismatch);
    SYN_CHECK(ValidateItemRecipe(recipe, splitStacks, 0, 499).insufficientFee);

    const std::array<InventoryItemStack, 1> shortStack = {InventoryItemStack{17, 0x12345678u, 3}};
    const RecipeValidationResult missing = ValidateItemRecipe(recipe, shortStack, 0, 500);
    SYN_CHECK(!missing.valid && missing.missingIngredient);
    SYN_CHECK_EQ(missing.missingCount, 7u);

    // 4. Map RLE region grid decode + bounds check
    const std::array<std::uint8_t, 6> rle = {2, 0, 1, 0, 0, 5}; // 3x(1), 1x(5)
    const std::vector<std::uint8_t> cells = DecodeMapRegionGridRle(rle, 16);
    SYN_REQUIRE(cells.size() == 4u);
    SYN_CHECK_EQ(cells[0], static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(cells[2], static_cast<std::uint8_t>(1));
    SYN_CHECK_EQ(cells[3], static_cast<std::uint8_t>(5));
    SYN_CHECK(DecodeMapRegionGridRle(rle, 3).empty()); // Exceeds maxCells
    SYN_CHECK(DecodeMapRegionGridRle(std::span<const std::uint8_t>(rle.data(), 5), 16).empty()); // Not % 3

    // 5. Locale string fallback on empty StringTable
    const StringTable emptyStrings;
    SYN_CHECK_EQ(LookupLocaleString(emptyStrings, 0, "<missing>"), "<missing>");
}

SYN_TEST(GameplayFormulas, LiveInstallTalicScalingRecipesMapAndLocale)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    // 1. Live Item.edf: all 14 Talics (T17 rows 20..33), compatibility & +1..+7 scaling
    const auto loadedItems = LoadItemTables(FindFile(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;

    for (std::uint8_t t = 0; t < kTalicTypeCount; ++t)
    {
        const TalicDefinition def = ReadTalicDefinition(items, t);
        SYN_REQUIRE(def.valid);
        SYN_CHECK_EQ(def.statKind, static_cast<std::uint8_t>(t + 1));
    }
    const TalicDefinition keen = ReadTalicDefinition(items, 0);
    const TalicDefinition favor = ReadTalicDefinition(items, 5);
    const TalicDefinition fire = ReadTalicDefinition(items, 7);
    const TalicDefinition grace = ReadTalicDefinition(items, 11);
    const TalicDefinition mercy = ReadTalicDefinition(items, 12);
    SYN_CHECK(Near(keen.levelValues[0], 0.05f) && Near(keen.levelValues[6], 2.0f));
    SYN_CHECK(Near(favor.levelValues[0], 0.05f) && Near(favor.levelValues[6], 2.0f));
    SYN_CHECK(Near(fire.levelValues[0], 4.0f) && Near(fire.levelValues[6], 28.0f));
    SYN_CHECK(Near(grace.levelValues[6], 100.0f));
    SYN_CHECK(Near(mercy.levelValues[6], 100.0f));

    // Weapon T06[50] (+7 Keen => 3.0x GA; Sacred Fire => element 0; second elemental => DuplicateElemental)
    const ItemBaseInfo weaponBase = items.ReadItemInfo(6, 50);
    SYN_REQUIRE(weaponBase.valid && weaponBase.gaMin > 0 && weaponBase.gaMax >= weaponBase.gaMin);
    DecodedUpgradeSlots keen7;
    keen7.maxSlots = 7;
    keen7.filledSlots = 7;
    keen7.talics.fill(0);
    const EffectiveEquipmentStats weaponKeen7 =
        ComputeEffectiveEquipmentStats(items, 6, 50, EncodeUpgradeBitfield(keen7));
    SYN_REQUIRE(weaponKeen7.valid);
    SYN_CHECK_EQ(weaponKeen7.upgradeLevel, static_cast<std::uint8_t>(7));
    SYN_CHECK_EQ(weaponKeen7.gaMin, weaponBase.gaMin * 3);
    SYN_CHECK_EQ(weaponKeen7.gaMax, weaponBase.gaMax * 3);

    const UpgradeValidationResult addFire = ValidateItemUpgrade(items, 6, 50, 0x7FFFFFFFu, 7);
    SYN_REQUIRE(addFire.valid);
    const EffectiveEquipmentStats weaponFire = ComputeEffectiveEquipmentStats(items, 6, 50, addFire.resultingDwLv);
    SYN_CHECK_EQ(weaponFire.element, static_cast<std::int8_t>(0));
    const UpgradeValidationResult addWaterDup = ValidateItemUpgrade(items, 6, 50, addFire.resultingDwLv, 8);
    SYN_CHECK(!addWaterDup.valid);
    SYN_CHECK_EQ(static_cast<int>(addWaterDup.compatibility), static_cast<int>(TalicCompatResult::DuplicateElemental));

    // Incompatible talics: Favor on Weapon, Keen on Upper Armor (T01[100])
    SYN_CHECK_EQ(static_cast<int>(CheckTalicCompatibility(items, 6, 50, {}, 5)),
                 static_cast<int>(TalicCompatResult::IncompatibleSlot));
    SYN_CHECK_EQ(static_cast<int>(CheckTalicCompatibility(items, 1, 100, {}, 0)),
                 static_cast<int>(TalicCompatResult::IncompatibleSlot));
    SYN_CHECK_EQ(static_cast<int>(CheckTalicCompatibility(items, 1, 100, {}, 5)),
                 static_cast<int>(TalicCompatResult::Compatible));

    // Upper Armor T01[100] (+7 Favor => 3.0x defFc; +7 Sacred Fire => +28 Fire resist)
    const ItemBaseInfo armorBase = items.ReadItemInfo(1, 100);
    SYN_REQUIRE(armorBase.valid && armorBase.defFc > 0);
    DecodedUpgradeSlots favor7;
    favor7.maxSlots = 7;
    favor7.filledSlots = 7;
    favor7.talics.fill(5);
    const EffectiveEquipmentStats armorFavor7 =
        ComputeEffectiveEquipmentStats(items, 1, 100, EncodeUpgradeBitfield(favor7));
    SYN_CHECK_EQ(armorFavor7.defFc, armorBase.defFc * 3u);

    DecodedUpgradeSlots fire7;
    fire7.maxSlots = 7;
    fire7.filledSlots = 7;
    fire7.talics.fill(7);
    const EffectiveEquipmentStats armorFire7 =
        ComputeEffectiveEquipmentStats(items, 1, 100, EncodeUpgradeBitfield(fire7));
    SYN_CHECK_EQ(armorFire7.elemResist[0], static_cast<std::int16_t>(armorBase.elemResist[0] + 28));

    // Full slots rejection
    const UpgradeValidationResult full = ValidateItemUpgrade(items, 6, 50, EncodeUpgradeBitfield(keen7), 0);
    SYN_CHECK(!full.valid && full.slotsFull);

    // 2. Live ItemSetEffect aggregation
    const auto loadedSets = LoadItemSetEffectTable(FindFile(dataTable, "ItemSetEffect.edf"));
    SYN_REQUIRE(loadedSets);
    const ItemSetEffectTable& sets = loadedSets.Value()->table;
    std::vector<ItemSetMemberRef> equipped;
    for (const ItemSetMemberRef& ref : sets.Entry(0).items)
    {
        if (ref.Valid())
        {
            equipped.push_back(ref);
        }
    }
    const std::vector<AggregatedSetEffect> aggSets = AggregateActiveSetBonuses(sets, equipped);
    SYN_CHECK(!aggSets.empty());
    SYN_CHECK(aggSets[0].sourceCount >= 1u);

    // 3. Live SkillForce PT/GM evaluation
    const auto loadedSf = LoadSkillForceTables(FindFile(dataTable, "SkillForce.edf"),
                                               FindFile(enPh, "NDSkillForce.edf"));
    SYN_REQUIRE(loadedSf);
    const SkillForceEntry& force0 = loadedSf.Value()->table.Entry(SkillForceGroup::Force, 0);
    const EvaluatedSkillForce forceLv1 = EvaluateSkillForceAtMastery(force0, 1);
    const EvaluatedSkillForce forceGm = EvaluateSkillForceAtMastery(force0, 7);
    SYN_CHECK(!forceLv1.isGm && forceGm.isGm);
    SYN_CHECK_EQ(forceGm.masteryTier, static_cast<std::uint8_t>(2));
    SYN_CHECK(forceGm.durationMs >= forceLv1.durationMs);

    // 4. Live Recipes (Item.edf T44/T45), ItemCombine.edf & Ore Cutting (T16)
    const std::vector<ItemRecipeEntry> recipes = ParseItemRecipes(items);
    SYN_REQUIRE(!recipes.empty());
    const ItemRecipeEntry& r0 = recipes[0];
    std::vector<InventoryItemStack> bag;
    for (std::uint8_t m = 0; m < r0.materialCount; ++m)
    {
        bag.push_back(InventoryItemStack{r0.materials[m].tableIndex, r0.materials[m].itemCode, r0.materials[m].count});
    }
    std::uint8_t allowedRace = 0;
    for (std::uint8_t rs = 0; rs < 5; ++rs)
    {
        if ((r0.raceMask & static_cast<std::uint8_t>(1u << rs)) != 0)
        {
            allowedRace = rs;
            break;
        }
    }
    SYN_CHECK(ValidateItemRecipe(r0, bag, allowedRace, r0.fee).valid);

    const auto loadedCombine = LoadItemCombineTable(FindFile(dataTable, "ItemCombine.edf"));
    SYN_REQUIRE(loadedCombine);
    const ItemCombineTable& combine = loadedCombine.Value()->table;
    bool verifiedCombineRow = false;
    for (std::uint32_t i = 0; i < combine.RecipeCount() && i < 64; ++i)
    {
        const ItemCombineRecipeRow row = combine.Recipe(i);
        if (!row.valid || row.active == 0 || row.primaryMatTable >= kItemDefinitionTableCount || row.primaryMatCount == 0)
        {
            continue;
        }
        std::uint8_t combineRace = 0;
        for (std::uint8_t rs = 0; rs < 5; ++rs)
        {
            if (row.raceMask == 0 || (row.raceMask & static_cast<std::uint8_t>(1u << rs)) != 0)
            {
                combineRace = rs;
                break;
            }
        }
        const std::array<InventoryItemStack, 1> mat = {
            InventoryItemStack{row.primaryMatTable, row.primaryMatCode, row.primaryMatCount}};
        SYN_CHECK(ValidateItemCombineRow(combine, i, mat, combineRace, row.combineFee).valid);
        verifiedCombineRow = true;
        break;
    }
    SYN_CHECK(verifiedCombineRow);

    bool verifiedOre = false;
    const std::uint32_t oreCount = items.Table(16).count;
    for (std::uint32_t r = 0; r < oreCount; ++r)
    {
        const OreItemInfo ore = items.ReadOreInfo(r);
        if (ore.valid && IsProcessableOre(ore))
        {
            const OreCuttingValidationResult ok = ValidateOreCutting(items, r, 5, 100000000ull);
            SYN_CHECK(ok.valid && ok.processCost >= 0.0);
            SYN_CHECK(ValidateOreCutting(items, r, 0, 100000000ull).invalidQuantity);
            verifiedOre = true;
            break;
        }
    }
    SYN_CHECK(verifiedOre);

    // 5. Live Map.edf + NDMap.edf: portal code lookup, mine regions, area markers, detail points & RLE grids
    const auto loadedMap = LoadMapTable(FindFile(dataTable, "Map.edf"), FindFile(enPh, "NDMap.edf"));
    SYN_REQUIRE(loadedMap);
    const MapTable& maps = loadedMap.Value()->table;
    const std::optional<MapPortalInfo> portal = FindMapPortalByCode(maps, 0, "DPGOTO_RESOURCES");
    SYN_REQUIRE(portal.has_value());
    SYN_CHECK_EQ(portal->destMapIndex, 2u);
    SYN_CHECK_EQ(portal->destMapCode, "resources");

    const std::vector<MapMineRegion> mines = DecodeMapMineRegions(maps.Map(2));
    SYN_CHECK_EQ(mines.size(), static_cast<std::size_t>(226));

    const std::vector<MapAreaMarker> markers = DecodeMapAreaMarkers(maps.Map(2));
    SYN_CHECK(!markers.empty());
    SYN_CHECK(!markers[0].name.empty());

    const MapArea* minimapNeutralB = FindMapAreaByName(maps, 0, "neutralb");
    SYN_REQUIRE(minimapNeutralB != nullptr);
    const std::vector<MapDetailPoint> minimapPts = ListMapDetailPoints(maps, 0, "NeutralB");
    SYN_CHECK_EQ(minimapPts.size(), minimapNeutralB->subs.size());
    SYN_CHECK(!minimapPts.empty() && !minimapPts[0].label.empty());
    const std::vector<std::uint8_t> neutralGrid = DecodeMapRegionGridRle(minimapNeutralB->blob);
    SYN_CHECK_EQ(neutralGrid.size(),
                 static_cast<std::size_t>(minimapNeutralB->value0) * static_cast<std::size_t>(minimapNeutralB->value1));

    const MapArea* worldMap1 = FindMapAreaByName(maps, 1, "map1");
    SYN_REQUIRE(worldMap1 != nullptr);
    const std::vector<std::uint8_t> worldGrid = DecodeMapRegionGridRle(worldMap1->blob);
    SYN_CHECK_EQ(worldGrid.size(),
                 static_cast<std::size_t>(worldMap1->value0) * static_cast<std::size_t>(worldMap1->value1));

    // 6. Live NDLanguage.edf typed LookupLocaleString
    const auto loadedStrings = LoadStringTable(FindFile(enPh, "NDLanguage.edf"));
    SYN_REQUIRE(loadedStrings);
    const StringTable& strings = loadedStrings.Value()->table;
    SYN_CHECK_EQ(LookupLocaleString(strings, 0), "Bellato");
    SYN_CHECK_EQ(LookupLocaleString(strings, 1), "Cora");
    SYN_CHECK_EQ(LookupLocaleString(strings, 2), "Accretia");
    SYN_CHECK_EQ(LookupLocaleString(strings, -99999, "<fallback>"), "<fallback>");
}
