#include "data/tables/GameplayFormulas.h"

#include "core/ByteReader.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace synaptix::data
{
namespace
{
constexpr std::size_t kTalicAllowOffset = 224;
constexpr std::size_t kTalicKindOffset = 234;
constexpr std::size_t kTalicValuesOffset = 236;
constexpr std::size_t kTalicMinRowBytes = 264; // 236 + 7 * 4

bool EqualsAsciiIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto lower = [](char c) noexcept
        {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        };
        if (lower(a[i]) != lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

std::uint64_t CountInventoryItem(std::span<const InventoryItemStack> inventory, std::uint32_t tableCode,
                                 std::uint32_t itemCode) noexcept
{
    std::uint64_t total = 0;
    for (const InventoryItemStack& stack : inventory)
    {
        if (stack.tableCode == tableCode && stack.itemCode == itemCode)
        {
            total += stack.count;
        }
    }
    return total;
}

bool RaceMatchesMask(std::uint8_t raceMask, std::uint8_t raceSex) noexcept
{
    if (raceMask == 0)
    {
        return true;
    }
    if (raceSex >= 5)
    {
        return false;
    }
    return (raceMask & static_cast<std::uint8_t>(1u << raceSex)) != 0;
}

std::int32_t ScaleIntStat(std::int32_t baseValue, float multiplier) noexcept
{
    if (baseValue <= 0)
    {
        return baseValue;
    }
    const double scaled = static_cast<double>(baseValue) * static_cast<double>(multiplier);
    return static_cast<std::int32_t>(std::floor(scaled + 0.5));
}

std::uint32_t ScaleUintStat(std::uint32_t baseValue, float multiplier) noexcept
{
    if (baseValue == 0 || multiplier <= 0.0f)
    {
        return 0;
    }
    const double scaled = static_cast<double>(baseValue) * static_cast<double>(multiplier);
    return static_cast<std::uint32_t>(std::floor(scaled + 0.5));
}
} // namespace

std::uint8_t DecodedUpgradeSlots::CountTalic(std::uint8_t talicType) const noexcept
{
    std::uint8_t count = 0;
    const std::uint8_t limit = std::min<std::uint8_t>(filledSlots, kMaxUpgradeSlots);
    for (std::uint8_t i = 0; i < limit; ++i)
    {
        if (talics[i] == talicType)
        {
            ++count;
        }
    }
    return count;
}

bool DecodedUpgradeSlots::HasElementalTalic() const noexcept
{
    const std::uint8_t limit = std::min<std::uint8_t>(filledSlots, kMaxUpgradeSlots);
    for (std::uint8_t i = 0; i < limit; ++i)
    {
        if (talics[i] >= kElementalTalicFirstType && talics[i] <= kElementalTalicLastType)
        {
            return true;
        }
    }
    return false;
}

TalicDefinition ReadTalicDefinition(const ItemTables& items, std::uint8_t talicType) noexcept
{
    TalicDefinition def;
    if (talicType >= kTalicTypeCount)
    {
        return def;
    }
    const std::uint32_t row = kTalicResourceRowBase + static_cast<std::uint32_t>(talicType);
    const std::span<const std::uint8_t> bytes = items.Row(kTalicResourceTable, row);
    if (bytes.size() < kTalicMinRowBytes)
    {
        return def;
    }

    core::ByteReader r(bytes);
    (void)r.ReadOr<std::uint32_t>();
    def.itemCode = r.ReadOr<std::uint32_t>();
    if (!r.Seek(kTalicAllowOffset))
    {
        return def;
    }
    for (std::uint8_t& limit : def.slotLimits)
    {
        limit = r.ReadOr<std::uint8_t>();
    }
    if (!r.Seek(kTalicKindOffset))
    {
        return def;
    }
    def.statKind = r.ReadOr<std::uint8_t>();
    if (!r.Seek(kTalicValuesOffset))
    {
        return def;
    }
    for (float& value : def.levelValues)
    {
        value = r.ReadOr<float>();
    }
    if (r.Failed())
    {
        return def;
    }

    def.talicType = talicType;
    def.resourceRow = row;
    def.valid = true;
    return def;
}

DecodedUpgradeSlots DecodeUpgradeBitfield(std::uint32_t dwLv) noexcept
{
    DecodedUpgradeSlots out;
    if (dwLv == 0xFFFFFFFFu)
    {
        return out;
    }

    const std::uint8_t rawMax = static_cast<std::uint8_t>((dwLv >> 28) & 0x0Fu);
    out.maxSlots = std::min<std::uint8_t>(rawMax, kMaxUpgradeSlots);
    for (std::uint8_t i = 0; i < out.maxSlots; ++i)
    {
        const std::uint8_t nibble = static_cast<std::uint8_t>((dwLv >> (4u * i)) & 0x0Fu);
        if (nibble != kEmptyTalicSlot && nibble < kTalicTypeCount && out.filledSlots < kMaxUpgradeSlots)
        {
            out.talics[out.filledSlots] = nibble;
            ++out.filledSlots;
        }
    }
    return out;
}

std::uint32_t EncodeUpgradeBitfield(const DecodedUpgradeSlots& slots) noexcept
{
    const std::uint8_t clampedMax = std::min<std::uint8_t>(slots.maxSlots, kMaxUpgradeSlots);
    const std::uint8_t clampedFilled = std::min<std::uint8_t>(slots.filledSlots, clampedMax);
    std::uint32_t dwLv = static_cast<std::uint32_t>(clampedMax) << 28;
    for (std::uint8_t i = 0; i < kMaxUpgradeSlots; ++i)
    {
        const bool hasTalic = i < clampedFilled && slots.talics[i] < kTalicTypeCount;
        const std::uint32_t nibble = hasTalic ? static_cast<std::uint32_t>(slots.talics[i])
                                              : static_cast<std::uint32_t>(kEmptyTalicSlot);
        dwLv |= (nibble & 0x0Fu) << (4u * i);
    }
    return dwLv;
}

TalicCompatResult CheckTalicCompatibility(const ItemTables& items, std::uint32_t targetTable, std::uint32_t targetRow,
                                          const DecodedUpgradeSlots& current, std::uint8_t talicType) noexcept
{
    // RF_Online_415 sub_4652F0: only tables 1..8 (Upper..Cloak) accept talics.
    if (targetTable < 1 || targetTable > 8)
    {
        return TalicCompatResult::Invalid;
    }
    const ItemBaseInfo target = items.ReadItemInfo(targetTable, targetRow);
    if (!target.valid)
    {
        return TalicCompatResult::Invalid;
    }
    const TalicDefinition talic = ReadTalicDefinition(items, talicType);
    if (!talic.valid)
    {
        return TalicCompatResult::Invalid;
    }

    if (targetTable == 6)
    {
        const std::int32_t wt = target.weaponType;
        if (wt == 0 || wt == 1 || wt == 2 || wt == 3 || wt == 4 || wt == 9)
        {
            if (talic.slotLimits[5] == 0)
            {
                return TalicCompatResult::IncompatibleSlot;
            }
        }
        else if (wt == 5 || wt == 6 || wt == 7 || wt == 8)
        {
            if (talic.slotLimits[7] == 0)
            {
                return TalicCompatResult::IncompatibleSlot;
            }
        }
        else
        {
            return TalicCompatResult::IncompatibleSlot;
        }

        if (talicType >= kElementalTalicFirstType && talicType <= kElementalTalicLastType &&
            current.HasElementalTalic())
        {
            return TalicCompatResult::DuplicateElemental;
        }
        return TalicCompatResult::Compatible;
    }

    std::size_t allowIndex = 9; // Table 8 (Cloak)
    switch (targetTable)
    {
    case 1:
        allowIndex = 0;
        break;
    case 2:
        allowIndex = 1;
        break;
    case 3:
        allowIndex = 2;
        break;
    case 4:
        allowIndex = 3;
        break;
    case 5:
        allowIndex = 4;
        break;
    case 7:
        allowIndex = 6;
        break;
    default:
        allowIndex = 9;
        break;
    }
    return talic.slotLimits[allowIndex] != 0 ? TalicCompatResult::Compatible : TalicCompatResult::IncompatibleSlot;
}

ItemUpgradeBonuses EvaluateItemUpgradeBonuses(const ItemTables& items, std::uint32_t targetTable,
                                              std::uint32_t dwLv) noexcept
{
    ItemUpgradeBonuses bonuses;
    const DecodedUpgradeSlots slots = DecodeUpgradeBitfield(dwLv);
    bonuses.maxSlots = slots.maxSlots;
    bonuses.filledSlots = slots.filledSlots;
    if (slots.filledSlots == 0)
    {
        return bonuses;
    }

    // Count occurrences of each talic type (sub_465810) and apply sub_465520.
    std::array<std::uint8_t, kTalicTypeCount> counts{};
    for (std::uint8_t i = 0; i < slots.filledSlots; ++i)
    {
        const std::uint8_t t = slots.talics[i];
        if (t < kTalicTypeCount)
        {
            ++counts[t];
        }
    }

    for (std::uint8_t t = 0; t < kTalicTypeCount; ++t)
    {
        const std::uint8_t count = counts[t];
        if (count == 0 || count > kMaxUpgradeSlots)
        {
            continue;
        }
        const TalicDefinition def = ReadTalicDefinition(items, t);
        if (!def.valid)
        {
            continue;
        }
        const float value = def.levelValues[count - 1];
        switch (def.statKind)
        {
        case 1:
            bonuses.attackBonusRatio = value;
            break;
        case 2:
            bonuses.destructionBonus = value;
            break;
        case 3:
            bonuses.darknessBonus = value;
            break;
        case 4:
            bonuses.chaosBonus = value;
            break;
        case 5:
            bonuses.rangeBonus = static_cast<std::uint8_t>(std::clamp(static_cast<int>(value), 0, 255));
            break;
        case 6:
            bonuses.defenseMultiplier = 1.0f + value;
            break;
        case 7:
            bonuses.wisdomBonus = value;
            break;
        case 8:
        case 9:
        case 10:
        case 11:
            if (targetTable == 6)
            {
                bonuses.weaponElement = static_cast<std::int8_t>(def.statKind - 8);
            }
            else
            {
                bonuses.elemResistBonus[def.statKind - 8] = static_cast<std::int16_t>(value);
            }
            break;
        case 12:
            bonuses.accuracyBonus = value;
            break;
        case 13:
            bonuses.dodgeBonus = value;
            break;
        default:
            break;
        }
    }
    return bonuses;
}

EffectiveEquipmentStats ComputeEffectiveEquipmentStats(const ItemTables& items, std::uint32_t table, std::uint32_t row,
                                                       std::uint32_t dwLv) noexcept
{
    EffectiveEquipmentStats stats;
    const ItemBaseInfo base = items.ReadItemInfo(table, row);
    if (!base.valid)
    {
        return stats;
    }

    const ItemUpgradeBonuses bonuses = EvaluateItemUpgradeBonuses(items, table, dwLv);
    stats.valid = true;
    stats.maxSlots = bonuses.maxSlots > 0 ? bonuses.maxSlots : static_cast<std::uint8_t>(std::min<std::uint32_t>(base.upgradeSlots, kMaxUpgradeSlots));
    stats.upgradeLevel = bonuses.filledSlots;
    stats.bonuses = bonuses;

    const float atkMult = 1.0f + bonuses.attackBonusRatio;
    stats.gaMin = ScaleIntStat(base.gaMin, atkMult);
    stats.gaMax = ScaleIntStat(base.gaMax, atkMult);
    stats.maMin = ScaleIntStat(base.maMin, atkMult);
    stats.maMax = ScaleIntStat(base.maMax, atkMult);
    stats.defFc = ScaleUintStat(base.defFc, bonuses.defenseMultiplier);
    stats.range = base.range + static_cast<float>(bonuses.rangeBonus); // sub_464F70
    stats.element = (table == 6 && bonuses.weaponElement >= 0) ? bonuses.weaponElement : base.element; // sub_464F20
    for (std::size_t i = 0; i < 4; ++i)
    {
        stats.elemResist[i] = static_cast<std::int16_t>(base.elemResist[i] + bonuses.elemResistBonus[i]); // sub_464E80
    }
    stats.accuracyBonus = bonuses.accuracyBonus;
    stats.dodgeBonus = bonuses.dodgeBonus;
    stats.chaosBonus = bonuses.chaosBonus;
    return stats;
}

std::vector<AggregatedSetEffect> AggregateActiveSetBonuses(const ItemSetEffectTable& sets,
                                                           std::span<const ItemSetMemberRef> equippedItems)
{
    const std::vector<ActiveSetBonus> active = sets.EvaluateActiveBonuses(equippedItems);
    std::map<std::uint32_t, AggregatedSetEffect> grouped;
    for (const ActiveSetBonus& bonus : active)
    {
        AggregatedSetEffect& agg = grouped[bonus.effectCode];
        agg.effectCode = bonus.effectCode;
        agg.totalValue += bonus.value;
        ++agg.sourceCount;
    }

    std::vector<AggregatedSetEffect> result;
    result.reserve(grouped.size());
    for (const auto& [code, agg] : grouped)
    {
        (void)code;
        result.push_back(agg);
    }
    return result;
}

std::uint8_t ClampSkillForceMastery(std::uint8_t baseLevel, std::uint8_t bonusLevel) noexcept
{
    const std::uint32_t sum = static_cast<std::uint32_t>(baseLevel) + static_cast<std::uint32_t>(bonusLevel);
    if (sum < kMinSkillForceMastery)
    {
        return kMinSkillForceMastery;
    }
    if (sum > kMaxSkillForceMastery)
    {
        return kMaxSkillForceMastery;
    }
    return static_cast<std::uint8_t>(sum);
}

std::uint8_t SkillForceMasteryTier(std::uint8_t effectiveLevel) noexcept
{
    const std::uint8_t clamped = ClampSkillForceMastery(effectiveLevel, 0);
    return static_cast<std::uint8_t>((clamped - 1u) / 3u); // sub_4662C0
}

EvaluatedSkillForce EvaluateSkillForceAtMastery(const SkillForceEntry& entry, std::uint8_t baseLevel,
                                                std::uint8_t bonusLevel) noexcept
{
    EvaluatedSkillForce eval;
    eval.effectiveLevel = ClampSkillForceMastery(baseLevel, bonusLevel);
    eval.masteryTier = SkillForceMasteryTier(eval.effectiveLevel);
    eval.isGm = (eval.effectiveLevel == kMaxSkillForceMastery);
    const std::size_t idx = static_cast<std::size_t>(eval.effectiveLevel - 1u);
    eval.durationMs = entry.durationMs[idx];

    for (std::size_t s = 0; s < kSkillForceEffectSlotCount; ++s)
    {
        const SkillForceEffectSlot& slot = entry.effects[s];
        if (!slot.Active())
        {
            continue;
        }
        eval.slotValues[s] = slot.levelValues[idx];
        if (eval.primaryEffectCode == 0xFF)
        {
            eval.primaryEffectCode = slot.effectCode;
            eval.primaryEffectValue = slot.levelValues[idx];
        }
    }
    return eval;
}

RecipeValidationResult ValidateItemRecipe(const ItemRecipeEntry& recipe, std::span<const InventoryItemStack> inventory,
                                          std::uint8_t raceSex, std::uint64_t playerMoney) noexcept
{
    RecipeValidationResult res;
    res.requiredFee = recipe.fee;
    if (recipe.materialCount == 0 || recipe.materialCount > kItemRecipeMaxMaterials ||
        recipe.outputTable >= kItemDefinitionTableCount)
    {
        res.invalidRecipe = true;
        return res;
    }
    if (!RaceMatchesMask(recipe.raceMask, raceSex))
    {
        res.raceMismatch = true;
        return res;
    }
    if (playerMoney < recipe.fee)
    {
        res.insufficientFee = true;
        return res;
    }

    for (std::uint8_t i = 0; i < recipe.materialCount; ++i)
    {
        const ItemRecipeMaterial& mat = recipe.materials[i];
        if (mat.tableIndex >= kItemDefinitionTableCount || mat.count == 0)
        {
            res.invalidRecipe = true;
            return res;
        }
        const std::uint64_t owned = CountInventoryItem(inventory, mat.tableIndex, mat.itemCode);
        if (owned < mat.count)
        {
            res.missingIngredient = true;
            res.missingTable = mat.tableIndex;
            res.missingItemCode = mat.itemCode;
            res.missingCount = static_cast<std::uint32_t>(mat.count - owned);
            return res;
        }
    }

    res.valid = true;
    return res;
}

RecipeValidationResult ValidateItemCombineRow(const ItemCombineTable& combine, std::uint32_t recipeIndex,
                                              std::span<const InventoryItemStack> inventory, std::uint8_t raceSex,
                                              std::uint64_t playerMoney) noexcept
{
    RecipeValidationResult res;
    const ItemCombineRecipeRow row = combine.Recipe(recipeIndex);
    if (!row.valid || row.active == 0 || row.primaryMatTable >= kItemDefinitionTableCount || row.primaryMatCount == 0)
    {
        res.invalidRecipe = true;
        return res;
    }
    res.requiredFee = row.combineFee;
    if (!RaceMatchesMask(row.raceMask, raceSex))
    {
        res.raceMismatch = true;
        return res;
    }
    if (playerMoney < row.combineFee)
    {
        res.insufficientFee = true;
        return res;
    }
    const std::uint64_t owned = CountInventoryItem(inventory, row.primaryMatTable, row.primaryMatCode);
    if (owned < row.primaryMatCount)
    {
        res.missingIngredient = true;
        res.missingTable = row.primaryMatTable;
        res.missingItemCode = row.primaryMatCode;
        res.missingCount = static_cast<std::uint32_t>(row.primaryMatCount - owned);
        return res;
    }
    res.valid = true;
    return res;
}

OreCuttingValidationResult ValidateOreCutting(const ItemTables& items, std::uint32_t oreRow, std::uint8_t quantity,
                                              std::uint64_t playerMoney, const StorePriceContext& ctx) noexcept
{
    OreCuttingValidationResult res;
    const OreItemInfo ore = items.ReadOreInfo(oreRow);
    if (!ore.valid)
    {
        res.invalidOre = true;
        return res;
    }
    if (!IsProcessableOre(ore))
    {
        res.notProcessable = true;
        return res;
    }
    if (quantity == 0)
    {
        res.invalidQuantity = true;
        return res;
    }
    res.processCost = ComputeOreProcessPrice(ore, quantity, ctx);
    if (static_cast<double>(playerMoney) < res.processCost)
    {
        res.insufficientFee = true;
        return res;
    }
    res.valid = true;
    return res;
}

UpgradeValidationResult ValidateItemUpgrade(const ItemTables& items, std::uint32_t targetTable, std::uint32_t targetRow,
                                            std::uint32_t currentDwLv, std::uint8_t talicType) noexcept
{
    UpgradeValidationResult res;
    const ItemBaseInfo target = items.ReadItemInfo(targetTable, targetRow);
    if (!target.valid)
    {
        return res;
    }

    DecodedUpgradeSlots slots = DecodeUpgradeBitfield(currentDwLv);
    if (currentDwLv == 0xFFFFFFFFu && target.upgradeSlots > 0)
    {
        slots.maxSlots = static_cast<std::uint8_t>(std::min<std::uint32_t>(target.upgradeSlots, kMaxUpgradeSlots));
    }

    res.compatibility = CheckTalicCompatibility(items, targetTable, targetRow, slots, talicType);
    if (res.compatibility != TalicCompatResult::Compatible)
    {
        return res;
    }
    if (slots.maxSlots == 0 || slots.filledSlots >= slots.maxSlots || slots.filledSlots >= kMaxUpgradeSlots)
    {
        res.slotsFull = true;
        return res;
    }

    slots.talics[slots.filledSlots] = talicType;
    ++slots.filledSlots;
    res.resultingDwLv = EncodeUpgradeBitfield(slots);
    res.valid = true;
    return res;
}

std::vector<MapAreaMarker> DecodeMapAreaMarkers(const MapEntry& map)
{
    std::vector<MapAreaMarker> markers;
    const std::size_t count = std::min<std::size_t>(map.records84Count, map.records84.size() / kMapRecord84Stride);
    markers.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::span<const std::uint8_t> rec = map.records84.subspan(i * kMapRecord84Stride, kMapRecord84Stride);
        core::ByteReader r(rec);
        MapAreaMarker marker;
        marker.areaIndex = r.ReadOr<std::uint32_t>();
        marker.left = r.ReadOr<std::uint32_t>();
        marker.top = r.ReadOr<std::uint32_t>();
        marker.right = r.ReadOr<std::uint32_t>();
        marker.bottom = r.ReadOr<std::uint32_t>();
        const std::string_view fallbackName = r.ReadFixedString(64);
        marker.name = (i < map.records84Names.size() && !map.records84Names[i].empty()) ? map.records84Names[i]
                                                                                        : fallbackName;
        if (!r.Failed())
        {
            markers.push_back(marker);
        }
    }
    return markers;
}

std::vector<MapMineRegion> DecodeMapMineRegions(const MapEntry& map)
{
    std::vector<MapMineRegion> regions;
    const std::size_t count = std::min<std::size_t>(map.records96Count, map.records96.size() / kMapRecord96Stride);
    regions.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::span<const std::uint8_t> rec = map.records96.subspan(i * kMapRecord96Stride, kMapRecord96Stride);
        core::ByteReader r(rec);
        if (!r.Seek(8))
        {
            continue;
        }
        MapMineRegion region;
        for (float& v : region.bboxMin)
        {
            v = r.ReadOr<float>();
        }
        for (float& v : region.bboxMax)
        {
            v = r.ReadOr<float>();
        }
        if (!r.Failed())
        {
            regions.push_back(region);
        }
    }
    return regions;
}

std::optional<MapPortalInfo> FindMapPortalByCode(const MapTable& maps, std::size_t mapIndex,
                                                 std::string_view portalCode) noexcept
{
    if (mapIndex >= maps.MapCount())
    {
        return std::nullopt;
    }
    const MapEntry& map = maps.Map(mapIndex);
    for (std::size_t p = 0; p < map.portals.size(); ++p)
    {
        const MapPortalInfo info = maps.DecodePortal(mapIndex, p);
        if (info.valid && EqualsAsciiIgnoreCase(info.code, portalCode))
        {
            return info;
        }
    }
    return std::nullopt;
}

const MapArea* FindMapAreaByName(const MapTable& maps, std::size_t blockWhich, std::string_view areaName) noexcept
{
    const MapAreaBlock& block = maps.AreaBlock(blockWhich);
    for (const MapArea& area : block.areas)
    {
        if (EqualsAsciiIgnoreCase(area.name, areaName))
        {
            return &area;
        }
    }
    return nullptr;
}

std::vector<MapDetailPoint> ListMapDetailPoints(const MapTable& maps, std::size_t blockWhich, std::string_view areaName)
{
    std::vector<MapDetailPoint> points;
    const MapArea* area = FindMapAreaByName(maps, blockWhich, areaName);
    if (area == nullptr)
    {
        return points;
    }
    points.reserve(area->subs.size());
    for (const MapAreaSub& sub : area->subs)
    {
        MapDetailPoint pt;
        pt.argbColor = sub.values[0] | 0xFF000000u; // sub_74A8C0
        pt.x = sub.values[1];
        pt.y = sub.values[2];
        pt.subIndex = sub.values[3];
        pt.label = sub.text;
        points.push_back(pt);
    }
    return points;
}

std::vector<std::uint8_t> DecodeMapRegionGridRle(std::span<const std::uint8_t> blob, std::size_t maxCells)
{
    std::vector<std::uint8_t> cells;
    if (blob.size() < 3 || (blob.size() % 3) != 0)
    {
        return cells;
    }
    core::ByteReader r(blob);
    while (r.Remaining() >= 3)
    {
        const std::uint16_t runMinusOne = r.ReadOr<std::uint16_t>();
        const std::uint8_t regionIndex = r.ReadOr<std::uint8_t>();
        if (r.Failed())
        {
            break;
        }
        const std::size_t runLength = static_cast<std::size_t>(runMinusOne) + 1u;
        if (cells.size() + runLength > maxCells)
        {
            cells.clear();
            return cells;
        }
        cells.insert(cells.end(), runLength, regionIndex);
    }
    return cells;
}
} // namespace synaptix::data
