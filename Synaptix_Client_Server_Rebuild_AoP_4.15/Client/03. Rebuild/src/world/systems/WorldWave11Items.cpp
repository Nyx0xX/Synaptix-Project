#include "world/WorldWave11Items.h"

#include <algorithm>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 1. CItemData / CAnimusItem / CMacroItem / CGroundItem / CBoardObject / CObjectBoard
// ---------------------------------------------------------------------------
std::int8_t CItemData::GetAttackHandGroup() const noexcept
{
    // sub_004637E0 (.c:185290)
    if (tableCode != 6u)
    {
        return tableCode == 7u ? 1 : 0;
    }
    const std::uint32_t subType = (modelCode & 0xFF00u) >> 8;
    switch (subType)
    {
    case 0u:
    case 3u:
    case 6u:
    case 0xAu:
    case 0xCu:
        return 2;
    case 1u:
    case 4u:
    case 7u:
    case 0xBu:
    case 0xDu:
    case 0xEu:
    case 0xFu:
    case 0x10u:
    case 0x11u:
    case 0x13u:
    case 0x14u:
    case 0x15u:
    case 0x16u:
    case 0x17u:
    case 0x18u:
    case 0x1Au:
    case 0x1Bu:
    case 0x1Cu:
    case 0x1Du:
    case 0x1Eu:
    case 0x1Fu:
    case 0x20u:
        return 3;
    case 2u:
    case 9u:
    case 0x12u:
    case 0x19u:
    case 0x21u:
    case 0x22u:
        return 4;
    case 5u:
    case 8u:
        return 1;
    default:
        return 2;
    }
}

std::int8_t CItemData::ClassifyMeleeOrRanged() const noexcept
{
    // sub_00463890 (.c:185349)
    if (tableCode != 6u)
    {
        return -1;
    }
    const std::uint32_t subType = (modelCode & 0xFF00u) >> 8;
    if (subType <= 5u)
    {
        return subType == 5u ? 1 : 0;
    }
    switch (subType)
    {
    case 6u:
    case 7u:
    case 9u:
    case 0xAu:
    case 0xBu:
    case 0xCu:
    case 0xDu:
    case 0xEu:
    case 0xFFu:
        return 0;
    case 8u:
    case 0xFu:
    case 0x10u:
    case 0x11u:
    case 0x12u:
    case 0x13u:
    case 0x14u:
    case 0x15u:
    case 0x16u:
    case 0x17u:
    case 0x18u:
    case 0x19u:
    case 0x1Au:
    case 0x1Bu:
    case 0x1Du:
    case 0x1Eu:
    case 0x1Fu:
    case 0x20u:
        return 1;
    default:
        return -1;
    }
}

bool CItemData::MatchesPotionEffects(std::span<const std::uint8_t> targetActiveEffects) const noexcept
{
    // sub_00463D00 (.c:185502) & sub_463D90 (.c:185524)
    if (tableCode != 0xBu || targetActiveEffects.empty())
    {
        return false;
    }
    for (const std::uint8_t activeEffect : targetActiveEffects)
    {
        for (const std::uint8_t potionEffect : potionEffectIds)
        {
            if (potionEffect == activeEffect)
            {
                return true;
            }
        }
    }
    return false;
}

bool CItemData::IsSameItemKind(const CItemData& other) const noexcept
{
    // sub_4631F0 (.c:185117)
    return tableCode != 0xFFu && tableCode == other.tableCode && itemIndex == other.itemIndex;
}

bool CItemData::IsEquippableTable() const noexcept
{
    // sub_4632C0 (.c:185143)
    return tableCode >= 1u && tableCode <= 0xAu;
}

void CAnimusItem::UpdateExpAndStats(std::uint64_t newExp, std::span<const AnimusLevelRecord> levelTable) noexcept
{
    // sub_00467480 (.c:187456), sub_4675C0 (.c:187489), sub_467640 (.c:187509)
    exp = newExp;
    if (levelTable.empty())
    {
        return;
    }

    std::size_t matchedIdx = 0;
    for (std::size_t i = 0; i < levelTable.size(); ++i)
    {
        if (exp <= levelTable[i].expThreshold || i + 1 == levelTable.size())
        {
            matchedIdx = i;
            break;
        }
    }

    const AnimusLevelRecord& cur = levelTable[matchedIdx];
    const std::uint64_t prevThreshold = (matchedIdx > 0) ? levelTable[matchedIdx - 1].expThreshold : 0ULL;
    const std::uint64_t curDelta = (exp >= prevThreshold) ? (exp - prevThreshold) : 0ULL;
    const std::uint64_t levelSpan = (cur.expThreshold > prevThreshold) ? (cur.expThreshold - prevThreshold) : 1ULL;

    level = cur.level;
    maxHp = cur.maxHp;
    maxFp = cur.maxFp;
    expPercent = static_cast<float>(static_cast<double>(curDelta) / static_cast<double>(levelSpan) * 100.0);
    SetHp(hp);
    SetFp(fp);
}

void CAnimusItem::SetHp(std::uint32_t newHp) noexcept
{
    // sub_4676C0 (.c:187529)
    hp = (maxHp > 0u && newHp > maxHp) ? maxHp : newHp;
}

void CAnimusItem::SetFp(std::uint32_t newFp) noexcept
{
    // sub_4677A0 (.c:187572)
    fp = (maxFp > 0u && newFp > maxFp) ? maxFp : newFp;
}

bool CMacroItem::InitPreset(std::uint8_t typeTag, std::int32_t preset) noexcept
{
    // sub_0046B7B0 (.c:189818)
    boardType = typeTag;
    presetIndex = preset;
    switch (preset)
    {
    case 0:
        nameStringId = 0x8ECu;
        iconIndex = 0u;
        category = 1u;
        break;
    case 1:
        nameStringId = 0x8EDu;
        iconIndex = 1u;
        category = 1u;
        break;
    case 2:
        nameStringId = 0x8EEu;
        iconIndex = 2u;
        category = 1u;
        break;
    case 3:
        nameStringId = 0x8EFu;
        iconIndex = 3u;
        category = 2u;
        break;
    case 4:
        nameStringId = 0x8F0u;
        iconIndex = 4u;
        category = 2u;
        break;
    default:
        nameStringId = 0u;
        category = 0u;
        return false;
    }

    const std::uint32_t encoded = static_cast<std::uint32_t>(preset) | 0xF0000000u;
    serial = encoded;
    itemIndex = encoded;
    return true;
}

void CGroundItem::Reset(float randomPhase) noexcept
{
    // sub_0046E160 (.c:191304)
    objectType = 2u;
    gradeNibble = 0xFFu;
    serial = kInvalidBoardSerial;
    itemIndex = kInvalidBoardSerial;
    meshId = kDefaultGroundMeshId;
    glowType = 5u;
    secondaryMeshId = kDefaultGroundMeshId;
    secondaryGlowType = 5u;
    state = 0u;
    animPhase = randomPhase;
    extraBytes.fill(0u);
}

bool CGroundItem::SetItemMeshAndGlow(std::uint8_t tableCode, std::uint32_t encodedIndex,
                                     std::uint32_t recordMeshCode, bool skipGradeGlow) noexcept
{
    // sub_0046E260 (.c:191343)
    const std::uint8_t nibble = static_cast<std::uint8_t>((encodedIndex & 0xF0000000u) >> 28);
    const std::uint32_t rawIndex = encodedIndex & 0x0FFFFFFFu;
    gradeNibble = nibble;
    if (rawIndex == 0x0FFFFFFFu)
    {
        return false;
    }

    const std::uint32_t maskedIndex = rawIndex | 0xF0000000u;
    serial = maskedIndex;
    itemIndex = maskedIndex;

    std::uint32_t resolvedMesh = recordMeshCode;
    std::uint8_t resolvedGlow = 5u;
    if (!skipGradeGlow)
    {
        if (nibble == 14u)
        {
            resolvedGlow = 6u;
        }
        else if (nibble != 15u)
        {
            // sub_5F63B0 (.c:400014) & sub_5F63D0 (.c:400020)
            const std::uint32_t bits20To27 = (recordMeshCode & 0x0FF00000u) >> 20;
            const std::uint32_t bits16To19 = (recordMeshCode & 0x000F0000u) >> 16;
            if (bits16To19 == 0u && bits20To27 != 10u && (recordMeshCode & 0xFF00u) != 0x700u)
            {
                resolvedMesh = (static_cast<std::uint32_t>(nibble) << 20) | (recordMeshCode & 0xFF0FFFFFu);
            }
        }
        if (tableCode == 8u)
        {
            resolvedGlow = 5u;
        }
    }

    meshId = resolvedMesh;
    glowType = resolvedGlow;
    secondaryMeshId = resolvedMesh;
    secondaryGlowType = resolvedGlow;
    state = 0u;
    return true;
}

bool LinkBoardObject(CBoardObject& dst, const CBoardObject& src, std::uint32_t resolvedSfRecordIndex) noexcept
{
    // sub_0046B010 (.c:189532)
    if (src.IsEmpty() || dst.IsEmpty())
    {
        return false;
    }

    if (src.objectType == BoardObjectType::Item)
    {
        if (dst.objectType == BoardObjectType::Animus)
        {
            dst.serial = src.serial;
            dst.animus.animusType = static_cast<std::uint8_t>(src.item.itemIndex);
            dst.animus.exp = src.animus.exp;
            dst.animus.SetHp(src.item.durability);
            dst.animus.SetFp(src.item.maxDurability);
        }
        else if (dst.objectType == BoardObjectType::SkillForce)
        {
            if (resolvedSfRecordIndex == 0u)
            {
                return false;
            }
            dst.serial = src.serial;
            dst.sfRecordIndex = resolvedSfRecordIndex;
            dst.item.itemIndex = src.item.itemIndex;
            dst.sfMasteryData = src.item.durability;
        }
    }
    else if (src.objectType == BoardObjectType::Animus)
    {
        dst.serial = src.serial;
        dst.animus.exp = src.animus.exp;
        dst.item.durability = src.animus.hp;
        dst.item.maxDurability = src.animus.fp;
        dst.item.upgradeBits = src.animus.hp | (src.animus.fp << 16);
    }
    else if (src.objectType == BoardObjectType::SkillForce)
    {
        if (!src.usable)
        {
            return false;
        }
        dst.serial = src.serial;
        dst.sfMasteryData = src.sfMasteryData;
        dst.item.upgradeBits = src.sfMasteryData;
        dst.linkCount = 1u;
    }
    else if (src.objectType == BoardObjectType::Unit)
    {
        dst.serial = src.serial;
        dst.unitFrameIndex = src.unitFrameIndex;
    }
    return true;
}

std::optional<CBoardObject> CreateBoardObjectByTag(std::uint8_t tag, std::uint8_t subCode,
                                                   std::uint32_t indexOrPreset) noexcept
{
    // sub_0046BF80 (.c:190052) & sub_0046C640 (.c:190280)
    CBoardObject obj{};
    switch (tag)
    {
    case 1u:
        obj.objectType = BoardObjectType::Item;
        obj.factoryTag = BoardFactoryTag::ItemData;
        obj.item.tableCode = subCode;
        obj.item.itemIndex = indexOrPreset;
        break;
    case 2u:
        obj.objectType = BoardObjectType::SkillForce;
        obj.factoryTag = BoardFactoryTag::SkillForce;
        obj.sfRecordIndex = indexOrPreset;
        break;
    case 3u:
        obj.objectType = BoardObjectType::Animus;
        obj.factoryTag = BoardFactoryTag::Animus;
        obj.animus.animusType = subCode;
        break;
    case 4u:
        obj.objectType = BoardObjectType::Unit;
        obj.factoryTag = BoardFactoryTag::UnitPart;
        obj.item.tableCode = subCode;
        obj.item.itemIndex = indexOrPreset;
        break;
    case 5u:
        obj.objectType = BoardObjectType::Unit;
        obj.factoryTag = BoardFactoryTag::UnitBullet;
        obj.item.tableCode = subCode;
        obj.item.itemIndex = indexOrPreset;
        break;
    case 6u:
        obj.objectType = BoardObjectType::Gesture;
        obj.factoryTag = BoardFactoryTag::Gesture;
        obj.item.tableCode = tag;
        obj.item.itemIndex = indexOrPreset | 0xF0000000u;
        obj.serial = indexOrPreset;
        return obj;
    case 7u:
        obj.objectType = BoardObjectType::Macro;
        obj.factoryTag = BoardFactoryTag::Macro;
        if (!obj.macro.InitPreset(tag, static_cast<std::int32_t>(indexOrPreset)))
        {
            return std::nullopt;
        }
        obj.serial = indexOrPreset;
        return obj;
    default:
        obj.objectType = BoardObjectType::Item;
        obj.factoryTag = BoardFactoryTag::ItemData;
        obj.item.tableCode = subCode;
        obj.item.itemIndex = indexOrPreset;
        break;
    }

    obj.serial = indexOrPreset;
    obj.item.serial = indexOrPreset;
    return obj;
}

const CBoardObject* CObjectBoard::FindByTypeAndSerial(BoardObjectType type, std::uint32_t serial) const noexcept
{
    // sub_0046C5A0 (.c:190248) & sub_45FD40 (.c:183398)
    for (const CBoardObject& obj : objects)
    {
        if (!obj.IsEmpty() && obj.objectType == type && obj.serial == serial)
        {
            return &obj;
        }
    }
    return nullptr;
}

const CBoardObject* CObjectBoard::FindBySerial(std::uint32_t serial) const noexcept
{
    // sub_0045FCD0 (.c:183382)
    if (serial == kInvalidBoardSerial)
    {
        return nullptr;
    }
    for (const CBoardObject& obj : objects)
    {
        if (!obj.IsEmpty() && obj.serial == serial)
        {
            return &obj;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// 3. CUnitItem (MAU parts/weapons/backpack/stats)
// ---------------------------------------------------------------------------
namespace
{
constexpr std::array<float, CUnitItem::kPartCount> kUnitDefenseWeights{
    0.2f, 0.40000001f, 0.30000001f, 0.1f, 0.0f, 0.0f}; // flt_BAAF70 (.c:112675)
} // namespace

bool CUnitItem::InitFromFrame(const UnitFrameInitData& frame) noexcept
{
    // sub_004682E0 (.c:187957)
    Reset();
    frameIndex = frame.frameIndex;
    baseDelay = frame.baseDelay;
    for (std::size_t i = 0; i < kPartCount; ++i)
    {
        UnitSlotItem part{};
        part.activeFlag = true;
        part.tableCode = static_cast<std::uint8_t>(0x25u + i);
        part.itemIndex = frame.defaultPartIndices[i];
        parts[i] = part;
    }
    active = true;
    return true;
}

bool CUnitItem::SyncParts(const UnitSyncPayload& payload) noexcept
{
    // sub_00468480 (.c:188008)
    for (std::size_t i = 0; i < kPartCount; ++i)
    {
        parts[i].reset();
        if (payload.parts[i].has_value())
        {
            parts[i] = payload.parts[i];
            parts[i]->tableCode = static_cast<std::uint8_t>(0x25u + i);
        }
    }
    return true;
}

bool CUnitItem::SyncWeapons(const UnitSyncPayload& payload) noexcept
{
    // sub_00468510 (.c:188024)
    for (std::size_t i = 0; i < kWeaponCount; ++i)
    {
        weapons[i].reset();
        if (payload.weapons[i].has_value())
        {
            weapons[i] = payload.weapons[i];
            weapons[i]->tableCode = static_cast<std::uint8_t>(0x28u + i);
        }
    }
    return true;
}

bool CUnitItem::SyncBackpacks(const UnitSyncPayload& payload) noexcept
{
    // sub_004685A0 (.c:188040)
    for (std::size_t i = 0; i < kBackpackCount; ++i)
    {
        backpacks[i].reset();
        if (payload.backpacks[i].has_value())
        {
            backpacks[i] = payload.backpacks[i];
            backpacks[i]->tableCode = 0x2Bu;
        }
    }
    return true;
}

void CUnitItem::Reset() noexcept
{
    // sub_00468620 (.c:188056)
    for (auto& bp : backpacks)
    {
        bp.reset();
    }
    for (auto& wp : weapons)
    {
        wp.reset();
    }
    for (auto& pt : parts)
    {
        pt.reset();
    }
    active = false;
    unitKey = 0;
    frameIndex = 0;
    baseDelay = 0.0f;
    pendingReloadWeaponSlot = 0xFFu;
    pendingReloadBackpackIndex = 0xFFu;
}

std::int8_t CUnitItem::FindMatchingAmmoBackpack(std::uint8_t weaponSlot) noexcept
{
    // sub_004696D0 (.c:188678)
    if (weaponSlot < 40u || weaponSlot > 41u)
    {
        return -1;
    }
    const auto& wp = weapons[static_cast<std::size_t>(weaponSlot - 40u)];
    if (!wp.has_value() || wp->ammoType < 0)
    {
        return -1;
    }

    const std::int8_t targetAmmoType = wp->ammoType;
    for (std::size_t i = 0; i < kBackpackCount; ++i)
    {
        if (backpacks[i].has_value() && backpacks[i]->ammoType == targetAmmoType)
        {
            pendingReloadWeaponSlot = weaponSlot;
            pendingReloadBackpackIndex = static_cast<std::uint8_t>(i);
            return static_cast<std::int8_t>(i);
        }
    }
    return -1;
}

std::uint32_t CUnitItem::ComputeWeightedDefense() const noexcept
{
    // sub_00469910 (.c:188753)
    if (frameIndex == 0u && !active)
    {
        return 0u;
    }
    double total = 0.0;
    for (std::size_t i = 0; i < kPartCount; ++i)
    {
        if (parts[i].has_value())
        {
            total += static_cast<double>(parts[i]->defense) * static_cast<double>(kUnitDefenseWeights[i]);
        }
    }
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(total));
}

std::uint8_t CUnitItem::ComputeMoveSpeedBonus() const noexcept
{
    // sub_00469A50 (.c:188788)
    if (frameIndex == 0u && !active)
    {
        return 0u;
    }
    std::uint32_t total = 0u;
    for (std::size_t i = 0; i < kPartCount; ++i)
    {
        if (parts[i].has_value() && (parts[i]->tableCode == 0x25u || parts[i]->tableCode == 0x26u))
        {
            total += parts[i]->moveSpeedBonus;
        }
    }
    const std::uint8_t wrapped = static_cast<std::uint8_t>(total & 0xFFu);
    return wrapped > 99u ? 99u : wrapped;
}

float CUnitItem::ComputeAttackDelay() const noexcept
{
    // sub_00469B10 (.c:188807)
    if (frameIndex == 0u && !active)
    {
        return 0.0f;
    }
    float delay = baseDelay;
    for (std::size_t i = 0; i < kPartCount; ++i)
    {
        if (parts[i].has_value())
        {
            delay -= parts[i]->delayReduction;
        }
    }
    return delay * 15.0f;
}

std::int16_t CUnitItem::ComputeElementalResist(std::uint8_t elemIdx) const noexcept
{
    // sub_00469CE0 (.c:188870)
    if ((frameIndex == 0u && !active) || elemIdx >= 5u)
    {
        return 0;
    }
    std::int32_t sum = 0;
    for (std::size_t i = 0; i < kPartCount; ++i)
    {
        if (parts[i].has_value())
        {
            sum += parts[i]->elementalResists[elemIdx];
        }
    }
    return static_cast<std::int16_t>(sum);
}

void CUnitItem::MarkAllEquippedActive() noexcept
{
    // sub_0046A160 (.c:189034)
    for (auto& pt : parts)
    {
        if (pt.has_value())
        {
            pt->activeFlag = true;
        }
    }
    for (auto& wp : weapons)
    {
        if (wp.has_value())
        {
            wp->activeFlag = true;
        }
    }
    for (auto& bp : backpacks)
    {
        if (bp.has_value())
        {
            bp->activeFlag = true;
        }
    }
}

bool CUnitItem::EquipByUnifiedSlot(std::uint8_t unifiedSlot, const UnitSlotItem& item, bool activeFlag) noexcept
{
    // sub_0046A370 (.c:189127)
    UnitSlotItem installed = item;
    installed.activeFlag = activeFlag;
    if (unifiedSlot < 6u)
    {
        installed.tableCode = static_cast<std::uint8_t>(0x25u + unifiedSlot);
        parts[unifiedSlot] = installed;
        return true;
    }
    if (unifiedSlot < 8u)
    {
        const std::size_t wIdx = static_cast<std::size_t>(unifiedSlot - 6u);
        installed.tableCode = static_cast<std::uint8_t>(0x28u + wIdx);
        weapons[wIdx] = installed;
        return true;
    }
    const std::size_t bpIdx = static_cast<std::size_t>(unifiedSlot - 8u);
    if (bpIdx >= kBackpackCount)
    {
        return false;
    }
    installed.tableCode = 0x2Bu;
    backpacks[bpIdx] = installed;
    return true;
}

bool CUnitItem::InstallByCategorySlot(std::uint8_t category, std::uint8_t subSlot,
                                      const UnitSlotItem& srcItem) noexcept
{
    // sub_0046A460 (.c:189159)
    if (category == 0u)
    {
        if (subSlot >= kPartCount)
        {
            return false;
        }
        parts[subSlot] = srcItem;
        parts[subSlot]->tableCode = static_cast<std::uint8_t>(0x25u + subSlot);
        return true;
    }
    if (category == 1u)
    {
        if (subSlot >= 2u)
        {
            if (subSlot >= 10u)
            {
                return false;
            }
            const std::size_t bpIdx = static_cast<std::size_t>(subSlot - 2u);
            backpacks[bpIdx] = srcItem;
            backpacks[bpIdx]->tableCode = 0x2Bu;
            return true;
        }
        weapons[subSlot] = srcItem;
        weapons[subSlot]->tableCode = static_cast<std::uint8_t>(0x28u + subSlot);
        return true;
    }
    return false;
}
} // namespace synaptix::world
