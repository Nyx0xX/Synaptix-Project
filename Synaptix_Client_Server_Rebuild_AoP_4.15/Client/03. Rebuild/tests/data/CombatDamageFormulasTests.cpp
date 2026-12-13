#include "TestHarness.h"

#include "data/GameTables.h"
#include "data/ItemTables.h"
#include "data/tables/CombatDamageFormulas.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>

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

bool Near(float actual, float expected, float eps = 1e-4f) noexcept
{
    return std::fabs(actual - expected) <= eps;
}
} // namespace

SYN_TEST(CombatDamageFormulas, SyntheticElementalHitBlockCritAndConColors)
{
    // 1. Elemental advantage cycle: Fire > Wind > Terra > Water > Fire
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Fire, CombatElement::Wind), 1.25f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Wind, CombatElement::Terra), 1.25f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Terra, CombatElement::Water), 1.25f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Water, CombatElement::Fire), 1.25f));

    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Fire, CombatElement::Water), 0.75f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Water, CombatElement::Terra), 0.75f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Terra, CombatElement::Wind), 0.75f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Wind, CombatElement::Fire), 0.75f));

    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Fire, CombatElement::Fire), 0.90f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::Fire, CombatElement::Terra), 1.00f));
    SYN_CHECK(Near(ComputeElementalAdvantageMultiplier(CombatElement::None, CombatElement::Fire), 1.00f));

    // Elemental resist clamping
    SYN_CHECK(Near(ComputeElementalResistMultiplier(0), 1.00f));
    SYN_CHECK(Near(ComputeElementalResistMultiplier(28), 0.72f));
    SYN_CHECK(Near(ComputeElementalResistMultiplier(120), 0.10f)); // Max 90% mitigation floor

    // 2. Armor slot weights sum to 1.0 (sub_446A00 flt_A9B39C[1..5])
    const float weightSum = ArmorDefenseSlotWeight(1) + ArmorDefenseSlotWeight(2) + ArmorDefenseSlotWeight(3) +
                            ArmorDefenseSlotWeight(4) + ArmorDefenseSlotWeight(5);
    SYN_CHECK(Near(weightSum, 1.0f));
    SYN_CHECK(Near(ArmorDefenseSlotWeight(7), 1.0f));

    // 3. Accuracy vs Dodge hit chance
    SYN_CHECK(Near(ComputeHitChance(50.0f, 50.0f, 30, 30), 0.85f));
    SYN_CHECK(ComputeHitChance(100.0f, 20.0f, 40, 30) > 0.95f);
    SYN_CHECK(Near(ComputeHitChance(0.0f, 500.0f, 1, 50), 0.05f));
    SYN_CHECK(Near(ComputeHitChance(500.0f, 0.0f, 50, 1), 0.99f));

    // 4. Shield block rate
    SYN_CHECK(Near(ComputeShieldBlockChance(false, 200u, 99, 0.20f), 0.0f));
    SYN_CHECK(Near(ComputeShieldBlockChance(true, 0u, 99, 0.20f), 0.0f));
    const float blockLow = ComputeShieldBlockChance(true, 100u, 10, 0.0f);
    const float blockHigh = ComputeShieldBlockChance(true, 500u, 99, 0.10f);
    SYN_CHECK(blockLow > 0.05f && blockHigh > blockLow && blockHigh <= 0.75f);

    // 5. Critical hit preview & full combat damage preview
    CombatDamageInput baseInput;
    baseInput.attackMin = 1000;
    baseInput.attackMax = 1200;
    baseInput.defenderDefFc = 400;
    baseInput.attackerAccuracy = 80.0f;
    baseInput.defenderDodge = 60.0f;
    baseInput.attackerLevel = 45;
    baseInput.defenderLevel = 45;
    baseInput.critChanceBonus = 0.20f;
    baseInput.critDamageMultiplier = 1.5f;
    baseInput.attackDelayMs = 1000;

    const CombatDamagePreview neutral = PreviewCombatDamage(baseInput);
    SYN_CHECK_EQ(neutral.rawMin, 1000);
    SYN_CHECK_EQ(neutral.rawMax, 1200);
    SYN_CHECK(neutral.mitigatedMin >= 1 && neutral.mitigatedMin < neutral.rawMin);
    SYN_CHECK(neutral.mitigatedMax >= neutral.mitigatedMin);
    SYN_CHECK(neutral.critical.critDamageMax > neutral.mitigatedMax);
    SYN_CHECK(neutral.expectedDps > 0.0f);

    // Elemental advantage increases damage; elemental resist reduces damage
    CombatDamageInput fireVsWind = baseInput;
    fireVsWind.attackerElement = CombatElement::Fire;
    fireVsWind.defenderElement = CombatElement::Wind;
    const CombatDamagePreview adv = PreviewCombatDamage(fireVsWind);
    SYN_CHECK(adv.mitigatedMax > neutral.mitigatedMax);

    CombatDamageInput fireResisted = fireVsWind;
    fireResisted.defenderElemResist = 40;
    const CombatDamagePreview resisted = PreviewCombatDamage(fireResisted);
    SYN_CHECK(resisted.mitigatedMax < adv.mitigatedMax);

    // Shield lowers expected DPS vs unshielded defender
    CombatDamageInput shielded = baseInput;
    shielded.defenderHasShield = true;
    shielded.shieldDefFc = 300;
    shielded.shieldMasteryPt = 60;
    const CombatDamagePreview vsShield = PreviewCombatDamage(shielded);
    SYN_CHECK(vsShield.blockChance > 0.20f);
    SYN_CHECK(vsShield.expectedDps < neutral.expectedDps);

    // 6. Monster difficulty con-color classifier (exact sub_524A60 L296711)
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(20, 30).color), static_cast<int>(MonsterConColor::Grey));
    SYN_CHECK_EQ(ClassifyMonsterDifficulty(26, 30).nativeTier, static_cast<std::uint8_t>(0)); // diff == -4 -> Grey
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(27, 30).color), static_cast<int>(MonsterConColor::Green));
    SYN_CHECK_EQ(ClassifyMonsterDifficulty(29, 30).nativeTier, static_cast<std::uint8_t>(1)); // diff == -1 -> Green
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(30, 30).color), static_cast<int>(MonsterConColor::White));
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(31, 30).color), static_cast<int>(MonsterConColor::Yellow));
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(32, 30).color), static_cast<int>(MonsterConColor::Orange));
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(33, 30).color), static_cast<int>(MonsterConColor::Red));
    const MonsterConInfo plus4 = ClassifyMonsterDifficulty(34, 30);
    SYN_CHECK_EQ(static_cast<int>(plus4.color), static_cast<int>(MonsterConColor::Purple));
    SYN_CHECK_EQ(plus4.nativeTier, static_cast<std::uint8_t>(6));
    SYN_CHECK(!plus4.isSkullDanger);
    const MonsterConInfo plus5 = ClassifyMonsterDifficulty(35, 30);
    SYN_CHECK_EQ(static_cast<int>(plus5.color), static_cast<int>(MonsterConColor::Purple));
    SYN_CHECK_EQ(plus5.nativeTier, static_cast<std::uint8_t>(7));
    SYN_CHECK(plus5.isSkullDanger);
}

SYN_TEST(CombatDamageFormulas, LiveInstallWeaponDpsArmorDefenseAndMonsterCon)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = LoadItemTables(FindFile(dataTable, "Item.edf"));
    const auto loadedChars = LoadCharacterTables(FindFile(dataTable, "Character.edf"),
                                                 FindFile(enPh, "NDCharacter.edf"));
    SYN_REQUIRE(loadedItems && loadedChars);
    const ItemTables& items = loadedItems.Value()->tables;
    const CharacterTables& chars = loadedChars.Value()->table;

    // 1. Live Weapon T06[50] DPS preview: +0 vs +7 Keen
    const WeaponDpsPreview baseDps = ComputeWeaponDpsPreview(items, 50u, 0xFFFFFFFFu);
    SYN_REQUIRE(baseDps.valid);
    SYN_CHECK(baseDps.physicalDps > 0.0f && baseDps.attacksPerSecond > 0.0f);

    DecodedUpgradeSlots keen7;
    keen7.maxSlots = 7;
    keen7.filledSlots = 7;
    keen7.talics.fill(0); // Keen
    const WeaponDpsPreview keenDps = ComputeWeaponDpsPreview(items, 50u, EncodeUpgradeBitfield(keen7));
    SYN_REQUIRE(keenDps.valid);
    SYN_CHECK(keenDps.physicalDps > baseDps.physicalDps * 2.9f);

    // 2. Live Armor Set Total Defense & Weakest Slot (sub_446A00 / sub_447030)
    DecodedUpgradeSlots favor7;
    favor7.maxSlots = 7;
    favor7.filledSlots = 7;
    favor7.talics.fill(5); // Favor
    const std::uint32_t favor7Lv = EncodeUpgradeBitfield(favor7);

    const std::array<EquippedArmorPiece, 5> plainArmor = {
        EquippedArmorPiece{1, 100, 0xFFFFFFFFu}, // Upper
        EquippedArmorPiece{2, 50, 0xFFFFFFFFu},  // Lower
        EquippedArmorPiece{3, 50, 0xFFFFFFFFu},  // Gauntlet
        EquippedArmorPiece{4, 50, 0xFFFFFFFFu},  // Shoe
        EquippedArmorPiece{5, 50, 0xFFFFFFFFu},  // Helmet
    };
    const std::array<EquippedArmorPiece, 5> favorArmor = {
        EquippedArmorPiece{1, 100, favor7Lv},
        EquippedArmorPiece{2, 50, favor7Lv},
        EquippedArmorPiece{3, 50, favor7Lv},
        EquippedArmorPiece{4, 50, favor7Lv},
        EquippedArmorPiece{5, 50, favor7Lv},
    };
    const TotalArmorDefensePreview defPlain = ComputeTotalArmorDefense(items, plainArmor);
    const TotalArmorDefensePreview defFavor = ComputeTotalArmorDefense(items, favorArmor);
    SYN_CHECK(defPlain.totalDefFc > 0u);
    SYN_CHECK(defFavor.totalDefFc > defPlain.totalDefFc * 2u);
    const std::uint8_t weakest = FindWeakestArmorSlot(items, plainArmor);
    SYN_CHECK(weakest >= 1 && weakest <= 5);
    SYN_CHECK_EQ(defPlain.weakestArmorSlot, weakest);

    // 3. Live MonsterCharacter con-color classification + combat preview vs Monster[0] (Lv1 Young Flym) & Monster[100] (Lv25 Lizard)
    SYN_REQUIRE(chars.MonsterCount() > 100u);
    const MonsterCharacterEntry& flym = chars.Monster(0);
    const MonsterCharacterEntry& lizard = chars.Monster(100);
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(flym, 1u).color), static_cast<int>(MonsterConColor::White));
    SYN_CHECK_EQ(static_cast<int>(ClassifyMonsterDifficulty(flym, 25u).color), static_cast<int>(MonsterConColor::Grey));
    const MonsterConInfo lizardVsLv1 = ClassifyMonsterDifficulty(lizard, 1u);
    SYN_CHECK_EQ(static_cast<int>(lizardVsLv1.color), static_cast<int>(MonsterConColor::Purple));
    SYN_CHECK(lizardVsLv1.isSkullDanger);

    CombatDamageInput vsLizard;
    vsLizard.attackMin = keenDps.effectiveGaMin;
    vsLizard.attackMax = keenDps.effectiveGaMax;
    vsLizard.defenderDefFc = lizard.defFc;
    vsLizard.attackerLevel = 25;
    vsLizard.defenderLevel = static_cast<std::uint8_t>(std::min<std::uint32_t>(lizard.level, 255u));
    vsLizard.attackDelayMs = keenDps.attackDelayMs;
    const CombatDamagePreview dmg = PreviewCombatDamage(vsLizard);
    SYN_CHECK(dmg.mitigatedMin >= 1 && dmg.mitigatedMax >= dmg.mitigatedMin && dmg.expectedDps > 0.0f);
}
