#include "data/ItemTables.h"

#include "core/ByteReader.h"

#include <format>
#include <memory>

namespace synaptix::data
{
namespace
{
[[nodiscard]] std::uint32_t ReadItemRowU32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    if (bytes.size() < offset + sizeof(std::uint32_t))
    {
        return 0;
    }
    core::ByteReader reader(bytes.subspan(offset, sizeof(std::uint32_t)));
    return reader.ReadOr<std::uint32_t>(0);
}

[[nodiscard]] bool IsArmorLikeTable(std::uint32_t table) noexcept
{
    return (table >= 1 && table <= 5) || table == 7 || table == 8;
}
} // namespace

core::Result<ItemTables> ItemTables::Parse(std::span<const std::uint8_t> payload)
{
    ItemTables result;
    if (payload.size() < 2)
    {
        return core::MakeError("Item payload is too short for a section header");
    }
    core::ByteReader peek(payload);
    const std::uint16_t firstCode = peek.ReadOr<std::uint16_t>();
    const bool coded = (firstCode >= kItemFirstCode && firstCode < kItemFirstCode + kItemTableCount) ||
                       firstCode == kItemMetadataCode;

    if (!coded)
    {
        const RecordArrayWalk walk = WalkRecordArrays(payload);
        if (walk.blocks.size() < kItemTableCount)
        {
            return core::MakeError(std::format(
                "Item payload starts with unknown code 0x{:04X} and holds only {} sequential record arrays", firstCode,
                walk.blocks.size()));
        }
        for (std::uint32_t i = 0; i < kItemTableCount; ++i)
        {
            result.tables_[i] = walk.blocks[i];
            result.present_[i] = true;
        }
        result.sequentialFallback_ = true;
        result.consumedBytes_ = walk.consumedBytes;
        return result;
    }

    core::ByteReader reader(payload);
    while (reader.Remaining() > 0)
    {
        const std::size_t cursor = reader.Position();
        if (reader.Remaining() < kItemSectionHeaderSize)
        {
            return core::MakeError(std::format("Item section header at offset {} is truncated", cursor));
        }
        const std::uint16_t code = reader.ReadOr<std::uint16_t>();
        const std::uint32_t length = reader.ReadOr<std::uint32_t>();
        const std::uint32_t offset = reader.ReadOr<std::uint32_t>();
        if (offset != cursor)
        {
            return core::MakeError(std::format("Item section at offset {} declares offset {}", cursor, offset));
        }
        if (length > reader.Remaining())
        {
            return core::MakeError(
                std::format("Item section 0x{:04X} at offset {} runs past the payload end", code, cursor));
        }
        const std::span<const std::uint8_t> body = reader.ReadBytes(length);

        if (code >= kItemFirstCode && code < kItemFirstCode + kItemTableCount)
        {
            const std::uint32_t index = code - kItemFirstCode;
            if (result.present_[index])
            {
                return core::MakeError(std::format("Item table 0x{:04X} appears twice", code));
            }
            core::ByteReader bodyReader(body);
            RecordArrayView view;
            if (!ReadRecordArray(bodyReader, view) || bodyReader.Remaining() != 0)
            {
                return core::MakeError(std::format(
                    "Item table 0x{:04X} at offset {}: count x stride does not match the section length", code, cursor));
            }
            result.tables_[index] = view;
            result.present_[index] = true;
        }
        else if (code == kItemMetadataCode)
        {
            if (result.hasMetadata_)
            {
                return core::MakeError("Item metadata section appears twice");
            }
            if (length != kItemMetadataBytes)
            {
                return core::MakeError(std::format("Item metadata section is {} bytes, expected {}", length,
                                                   kItemMetadataBytes));
            }
            core::ByteReader metadata(body);
            for (std::uint32_t& start : result.metadataStart_)
            {
                start = metadata.ReadOr<std::uint32_t>();
            }
            for (std::uint32_t& count : result.metadataCount_)
            {
                count = metadata.ReadOr<std::uint32_t>();
            }
            result.hasMetadata_ = true;
        }
        else
        {
            ++result.unknownSections_;
        }
    }
    if (!result.hasMetadata_)
    {
        return core::MakeError("Item metadata section is missing");
    }
    result.consumedBytes_ = reader.Position();
    return result;
}

std::uint32_t ItemTables::IconIndex(std::uint32_t table, std::uint32_t row) const noexcept
{
    if (table >= kItemDefinitionTableCount)
    {
        return 0;
    }
    return ReadItemRowU32(Row(table, row), kItemIconIndexOffset);
}

std::uint32_t ItemTables::ModelCode(std::uint32_t table, std::uint32_t row) const noexcept
{
    if (table >= kItemDefinitionTableCount)
    {
        return 0;
    }
    return ReadItemRowU32(Row(table, row), kItemModelCodeOffset);
}

ItemBaseInfo ItemTables::ReadItemInfo(std::uint32_t table, std::uint32_t row) const noexcept
{
    ItemBaseInfo info;
    if (table >= kItemDefinitionTableCount)
    {
        return info;
    }
    const std::span<const std::uint8_t> bytes = Row(table, row);
    if (bytes.size() < kItemBaseHeaderMinBytes)
    {
        return info;
    }

    core::ByteReader reader(bytes);
    info.index = reader.ReadOr<std::uint32_t>();
    info.code = reader.ReadOr<std::uint32_t>();

    if (!reader.Seek(kItemModelCodeOffset))
    {
        return info;
    }
    info.modelCode = reader.ReadOr<std::uint32_t>();
    info.iconIndex = reader.ReadOr<std::uint32_t>();

    std::uint8_t civilMask = 0;
    for (std::size_t i = 0; i < info.civilFlags.size(); ++i)
    {
        const std::uint8_t flag = reader.ReadOr<std::uint8_t>();
        info.civilFlags[i] = flag;
        if (flag != 0)
        {
            civilMask = static_cast<std::uint8_t>(civilMask | (1u << i));
        }
    }
    info.civilMask = civilMask;

    if (!reader.Seek(88))
    {
        return info;
    }
    info.tableCode = reader.ReadOr<std::uint8_t>();
    info.money = reader.ReadOr<std::uint8_t>();

    if (!reader.Seek(92))
    {
        return info;
    }
    info.stdPrice = reader.ReadOr<std::uint32_t>();
    info.pvpPrice = reader.ReadOr<std::uint32_t>();
    info.goldPoint = reader.ReadOr<std::uint32_t>();
    info.procPoint = reader.ReadOr<std::uint32_t>();
    info.killPoint = reader.ReadOr<std::uint32_t>();
    info.storePrice = reader.ReadOr<std::uint32_t>();

    if (!reader.Seek(132))
    {
        return info;
    }
    info.descId = reader.ReadOr<std::uint32_t>(0xFFFFFFFFu);

    if (IsArmorLikeTable(table) && bytes.size() >= 228)
    {
        (void)reader.Seek(152);
        info.itemGrade = reader.ReadOr<std::uint32_t>();
        (void)reader.Seek(160);
        info.upgradeSlots = reader.ReadOr<std::uint32_t>();
        (void)reader.Seek(168);
        info.durUnit = reader.ReadOr<std::uint32_t>();
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(180);
        info.attackDelayMs = reader.ReadOr<std::int32_t>();
        (void)reader.Seek(216);
        info.defFc = reader.ReadOr<std::uint32_t>();
        for (std::int16_t& res : info.elemResist)
        {
            res = reader.ReadOr<std::int16_t>();
        }
    }
    else if (table == 6 && bytes.size() >= 249) // Weapon
    {
        (void)reader.Seek(152);
        info.itemGrade = reader.ReadOr<std::uint32_t>();
        (void)reader.Seek(160);
        info.upgradeSlots = reader.ReadOr<std::uint32_t>();
        (void)reader.Seek(168);
        info.durUnit = reader.ReadOr<std::uint32_t>();
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(180);
        info.attackDelayMs = reader.ReadOr<std::int32_t>();
        (void)reader.Seek(216);
        info.weaponType = reader.ReadOr<std::int32_t>(-1);
        info.subType = reader.ReadOr<std::int32_t>(0);
        info.classLim = reader.ReadOr<std::uint32_t>(0);
        info.range = reader.ReadOr<float>(0.0f);
        info.gaMin = reader.ReadOr<std::int32_t>(0);
        info.gaMax = reader.ReadOr<std::int32_t>(0);
        info.maMin = reader.ReadOr<std::int32_t>(0);
        info.maMax = reader.ReadOr<std::int32_t>(0);
        info.element = reader.ReadOr<std::int8_t>(-1);
    }
    else if ((table == 9 || table == 10) && bytes.size() >= 224) // Ring / Amulet (sub_462D30 + sub_464E80)
    {
        (void)reader.Seek(172);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(216);
        for (std::int16_t& res : info.elemResist)
        {
            res = reader.ReadOr<std::int16_t>();
        }
    }
    else if (table == 11 && bytes.size() >= 164) // Bullet (sub_462C00)
    {
        (void)reader.Seek(160);
        info.durUnit = reader.ReadOr<std::uint32_t>();
    }
    else if (table == 13 && bytes.size() >= 160) // Potion (sub_462D30)
    {
        (void)reader.Seek(152);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(156);
        info.delayMs = reader.ReadOr<std::uint32_t>();
    }
    else if (table == 15 && bytes.size() >= 156) // Battery (sub_462C00)
    {
        (void)reader.Seek(152);
        info.durUnit = reader.ReadOr<std::uint32_t>();
    }
    else if (table == 19 && bytes.size() >= 172) // UnitKey (sub_462C00)
    {
        (void)reader.Seek(168);
        info.durUnit = reader.ReadOr<std::uint32_t>();
        info.maxHp = info.durUnit;
    }
    else if (table == 23 && bytes.size() >= 160) // BattleDungeon
    {
        (void)reader.Seek(156);
        info.timeLimitSec = reader.ReadOr<std::uint32_t>();
    }
    else if (table == 25 && bytes.size() >= 216) // GuardTower (sub_462D30)
    {
        (void)reader.Seek(160);
        info.maxHp = reader.ReadOr<std::uint32_t>();
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(168);
        info.range = reader.ReadOr<float>();
        (void)reader.Seek(192);
        info.gaMin = reader.ReadOr<std::int32_t>();
        info.gaMax = reader.ReadOr<std::int32_t>();
        (void)reader.Seek(204);
        info.defFc = reader.ReadOr<std::uint32_t>();
        (void)reader.Seek(212);
        info.attackDelayMs = reader.ReadOr<std::int32_t>();
    }
    else if (table == 26 && bytes.size() >= 172) // Trap (sub_462D30)
    {
        (void)reader.Seek(164);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(168);
        info.range = reader.ReadOr<float>();
    }
    else if (table == 27 && bytes.size() >= 236) // SiegeKit (sub_462C00 + sub_462D30 + sub_463A20 + sub_463B40)
    {
        (void)reader.Seek(168);
        info.durUnit = reader.ReadOr<std::uint32_t>();
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(224);
        info.range = reader.ReadOr<float>();
        (void)reader.Seek(232);
        info.attackDelayMs = reader.ReadOr<std::int32_t>();
    }
    else if ((table == 28 || table == 31 || table == 35) && bytes.size() >= 153) // Ticket / Box / NPCLink (sub_462D30)
    {
        (void)reader.Seek(152);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
    }
    else if (table == 30 && bytes.size() >= 161) // Recovery (sub_462D30)
    {
        (void)reader.Seek(160);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
    }
    else if (table == 33 && bytes.size() >= 164) // UnmannedMiner (sub_462C00 + sub_462D30)
    {
        (void)reader.Seek(157);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(160);
        info.durUnit = reader.ReadOr<std::uint32_t>();
    }
    else if (table == 34 && bytes.size() >= 176) // Radar (sub_462C00 + sub_462D30)
    {
        (void)reader.Seek(156);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
        (void)reader.Seek(172);
        info.durUnit = reader.ReadOr<std::uint32_t>();
    }
    else if (table == 36 && bytes.size() >= 169) // Coupon (sub_462D30)
    {
        (void)reader.Seek(168);
        info.levelLimit = reader.ReadOr<std::uint8_t>();
    }
    else if ((table == 40 || table == 41) && bytes.size() >= 240) // UnitArms / UnitShoulder (sub_463A20 + sub_463B40)
    {
        (void)reader.Seek(220);
        info.range = reader.ReadOr<float>();
        info.attackDelayMs = reader.ReadOr<std::int32_t>();
        (void)reader.Seek(232);
        info.gaMin = reader.ReadOr<std::int32_t>();
        info.gaMax = reader.ReadOr<std::int32_t>();
    }
    else if ((table == 42 || table == 43) && bytes.size() >= 224) // UnitBack / UnitBullet (sub_462C00)
    {
        (void)reader.Seek(220);
        info.durUnit = reader.ReadOr<std::uint32_t>();
    }

    info.valid = !reader.Failed();
    return info;
}

OreItemInfo ItemTables::ReadOreInfo(std::uint32_t row) const noexcept
{
    OreItemInfo info;
    const std::span<const std::uint8_t> bytes = Row(16, row);
    if (bytes.size() < 161)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(92);
    info.stdPrice = r.ReadOr<std::uint32_t>();
    (void)r.Seek(152);
    info.oreGrade = r.ReadOr<std::uint8_t>();
    info.oreColor = r.ReadOr<std::uint8_t>();
    (void)r.Seek(156);
    info.processPrice = r.ReadOr<std::uint32_t>();
    info.oreType = r.ReadOr<std::uint8_t>();
    info.valid = !r.Failed();
    return info;
}

UnitKeyItemInfo ItemTables::ReadUnitKeyInfo(std::uint32_t row) const noexcept
{
    UnitKeyItemInfo info;
    const std::span<const std::uint8_t> bytes = Row(19, row);
    if (bytes.size() < 204)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(152);
    info.frameIndex = r.ReadOr<std::uint32_t>();
    info.scaleX = r.ReadOr<float>(1.0f);
    info.scaleZ = r.ReadOr<float>(1.0f);
    info.height = r.ReadOr<std::uint32_t>();
    info.maxHp = r.ReadOr<std::uint32_t>();
    info.unitClass = r.ReadOr<std::uint32_t>();
    for (std::uint32_t& part : info.defaultParts)
    {
        part = r.ReadOr<std::uint32_t>();
    }
    info.valid = !r.Failed();
    return info;
}

BattleDungeonItemInfo ItemTables::ReadBattleDungeonInfo(std::uint32_t row) const noexcept
{
    BattleDungeonItemInfo info;
    const std::span<const std::uint8_t> bytes = Row(23, row);
    if (bytes.size() < 180)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(152);
    info.dungeonType = r.ReadOr<std::uint32_t>();
    info.timeLimitSec = r.ReadOr<std::uint32_t>();
    info.gateMode = r.ReadOr<std::uint32_t>();
    (void)r.Seek(168);
    info.killTargetCount = r.ReadOr<std::uint32_t>();
    (void)r.Seek(176);
    info.expReward = r.ReadOr<std::uint32_t>();
    info.valid = !r.Failed();
    return info;
}

GuardTowerItemInfo ItemTables::ReadGuardTowerInfo(std::uint32_t row) const noexcept
{
    GuardTowerItemInfo info;
    const std::span<const std::uint8_t> bytes = Row(25, row);
    if (bytes.size() < 216)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(152);
    info.towerClass = r.ReadOr<std::uint32_t>();
    (void)r.Seek(160);
    info.maxHp = r.ReadOr<std::uint32_t>();
    info.levelLimit = r.ReadOr<std::uint8_t>();
    (void)r.Seek(168);
    info.range = r.ReadOr<float>();
    (void)r.Seek(192);
    info.gaMin = r.ReadOr<std::uint32_t>();
    info.gaMax = r.ReadOr<std::uint32_t>();
    (void)r.Seek(204);
    info.defFc = r.ReadOr<std::uint32_t>();
    (void)r.Seek(212);
    info.attackDelayMs = r.ReadOr<std::uint32_t>();
    info.valid = !r.Failed();
    return info;
}

SiegeKitItemInfo ItemTables::ReadSiegeKitInfo(std::uint32_t row) const noexcept
{
    SiegeKitItemInfo info;
    const std::span<const std::uint8_t> bytes = Row(27, row);
    if (bytes.size() < 236)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(168);
    info.durUnit = r.ReadOr<std::uint32_t>();
    info.levelLimit = r.ReadOr<std::uint8_t>();
    (void)r.Seek(220);
    info.minRange = r.ReadOr<float>();
    info.maxRange = r.ReadOr<float>();
    (void)r.Seek(232);
    info.attackDelayMs = r.ReadOr<std::int32_t>();
    info.valid = !r.Failed();
    return info;
}

UnitPartItemInfo ItemTables::ReadUnitPartInfo(std::uint32_t table, std::uint32_t row) const noexcept
{
    UnitPartItemInfo info;
    if (table < 37 || table > 43)
    {
        return info;
    }
    const std::span<const std::uint8_t> bytes = Row(table, row);
    if (bytes.size() < kItemBaseHeaderMinBytes)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.table = table;
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(92);
    info.stdPrice = r.ReadOr<std::uint32_t>();
    if (bytes.size() >= 201)
    {
        (void)r.Seek(152);
        info.partSlot = r.ReadOr<std::uint8_t>(0xFF);
        (void)r.Seek(164);
        info.defFc = r.ReadOr<std::uint32_t>();
        for (std::int16_t& res : info.elemResist)
        {
            res = r.ReadOr<std::int16_t>();
        }
        (void)r.Seek(200);
        info.reqLevel = r.ReadOr<std::uint8_t>();
    }
    if ((table == 40 || table == 41) && bytes.size() >= 240)
    {
        (void)r.Seek(220);
        info.range = r.ReadOr<float>();
        info.attackDelayMs = r.ReadOr<std::int32_t>();
        (void)r.Seek(232);
        info.gaMin = r.ReadOr<std::uint32_t>();
        info.gaMax = r.ReadOr<std::uint32_t>();
    }
    else if ((table == 42 || table == 43) && bytes.size() >= 224)
    {
        (void)r.Seek(220);
        info.durability = r.ReadOr<std::uint32_t>();
    }
    info.valid = !r.Failed();
    return info;
}

ResourceItemInfo ItemTables::ReadResourceInfo(std::uint32_t row) const noexcept
{
    ResourceItemInfo info;
    const std::span<const std::uint8_t> bytes = Row(17, row);
    if (bytes.size() < 276)
    {
        return info;
    }
    core::ByteReader r(bytes);
    info.index = r.ReadOr<std::uint32_t>();
    info.code = r.ReadOr<std::uint32_t>();
    info.isTalic = ((info.code >> 8) == 0x00D3000Bu);
    (void)r.Seek(kItemModelCodeOffset);
    info.modelCode = r.ReadOr<std::uint32_t>();
    info.iconIndex = r.ReadOr<std::uint32_t>();
    (void)r.Seek(92);
    info.stdPrice = r.ReadOr<std::uint32_t>();
    (void)r.Seek(152);
    info.upgradeEffectCount = r.ReadOr<std::uint8_t>();
    for (std::size_t k = 0; k < info.effects.size(); ++k)
    {
        (void)r.Seek(156 + k * 12);
        info.effects[k].effectCode = r.ReadOr<std::uint8_t>(0xFF);
        (void)r.Seek(156 + k * 12 + 4);
        info.effects[k].valueA = r.ReadOr<float>();
        info.effects[k].valueB = r.ReadOr<float>();
    }
    info.valid = !r.Failed();
    return info;
}

std::uint64_t ComputeStoreBuyPrice(const ItemBaseInfo& item, std::uint8_t quantity,
                                   const StorePriceContext& ctx) noexcept
{
    if (!item.valid || quantity == 0)
    {
        return 0;
    }
    const std::uint64_t base = static_cast<std::uint64_t>(quantity) * ctx.storeRate * item.stdPrice;
    const std::uint64_t buyMult10k =
        ctx.buyExchangeRate > 0.0f ? static_cast<std::uint64_t>(static_cast<double>(ctx.buyExchangeRate) * 10000.0) : 0u;
    const std::uint64_t exchanged = ctx.isGoldCurrency ? base : (base * buyMult10k) / 10000u;
    const std::uint64_t taxMult10k =
        10000u + static_cast<std::uint64_t>(ctx.taxRate > 0.0f ? static_cast<double>(ctx.taxRate) * 10000.0 : 0.0);
    return (exchanged * taxMult10k) / 10000u;
}

std::uint64_t ComputeStoreSellPrice(const ItemBaseInfo& item, std::uint32_t table, std::uint8_t quantity,
                                    float durabilityRatio, const StorePriceContext& ctx) noexcept
{
    if (!item.valid || quantity == 0)
    {
        return 0;
    }
    const std::uint64_t halfBase = (static_cast<std::uint64_t>(quantity) * item.stdPrice) >> 1;
    std::uint64_t value = halfBase;
    if (durabilityRatio != 1.0f)
    {
        const float clamped = durabilityRatio < 0.0f ? 0.0f : (durabilityRatio > 1.0f ? 1.0f : durabilityRatio);
        const std::uint64_t dur10k = static_cast<std::uint64_t>(static_cast<double>(clamped) * 10000.0);
        value = (dur10k * halfBase) / 10000u;
    }
    if (ctx.buyerRaceSex < item.civilFlags.size() && item.civilFlags[ctx.buyerRaceSex] != 0)
    {
        const std::uint64_t taxDelta =
            ctx.taxRate > 0.0f ? static_cast<std::uint64_t>(static_cast<double>(ctx.taxRate) * 10000.0) : 0u;
        const std::uint64_t sellTax10k = taxDelta < 10000u ? (10000u - taxDelta) : 0u;
        value = (value * sellTax10k) / 10000u;
    }
    if (table == 16) // Ore (sub_464170)
    {
        const std::uint64_t ore10k =
            ctx.oreSellRate > 0.0f ? static_cast<std::uint64_t>(static_cast<double>(ctx.oreSellRate) * 10000.0) : 0u;
        value = (value * ore10k) / 10000u;
    }
    if (!ctx.isGoldCurrency)
    {
        const double bonus = 1.0 + static_cast<double>(ctx.sellRateBonus);
        const std::uint64_t bonus10k = bonus > 0.0 ? static_cast<std::uint64_t>(bonus * 10000.0) : 0u;
        value = (value * bonus10k) / 10000u;
    }
    return value;
}

std::uint64_t ComputeStoreRepairOrUnitPrice(const ItemBaseInfo& item, std::uint8_t quantity,
                                            const StorePriceContext& ctx) noexcept
{
    if (!item.valid || quantity == 0)
    {
        return 0;
    }
    const std::uint64_t base = static_cast<std::uint64_t>(quantity) * item.storePrice;
    const std::uint64_t taxMult10k =
        10000u + static_cast<std::uint64_t>(ctx.taxRate > 0.0f ? static_cast<double>(ctx.taxRate) * 10000.0 : 0.0);
    return (base * taxMult10k) / 10000u;
}

double ComputeOreProcessPrice(const OreItemInfo& ore, std::uint8_t quantity, const StorePriceContext& ctx) noexcept
{
    if (!ore.valid || quantity == 0)
    {
        return 0.0;
    }
    const double base = static_cast<double>(ore.processPrice) +
                        static_cast<double>(ore.processPrice * ctx.mineTaxPermille) / 1000.0;
    const double taxMult10k = 10000.0 + (ctx.taxRate > 0.0f ? static_cast<double>(ctx.taxRate) * 10000.0 : 0.0);
    const double perUnit = taxMult10k * base / 10000.0;
    return quantity > 1 ? static_cast<double>(quantity) * perUnit : perUnit;
}

bool IsProcessableOre(const OreItemInfo& ore) noexcept
{
    return ore.valid && ore.oreType != 5;
}

std::uint64_t ComputeSpecialCurrencyPrice(const ItemBaseInfo& item, std::uint8_t quantity,
                                          const StorePriceContext& ctx) noexcept
{
    if (!item.valid || quantity == 0)
    {
        return 0;
    }
    const std::uint64_t taxMult10k =
        10000u + static_cast<std::uint64_t>(ctx.taxRate > 0.0f ? static_cast<double>(ctx.taxRate) * 10000.0 : 0.0);
    switch (item.money)
    {
    case 2:
    case 3: // PvP points (sub_464690 / sub_464730)
        return (static_cast<std::uint64_t>(item.pvpPrice) * quantity * taxMult10k) / 10000u;
    case 4: // Processing points (sub_464440)
        return static_cast<std::uint64_t>(item.procPoint) * quantity;
    case 5: // Kill / Hunter points (sub_464490)
        return static_cast<std::uint64_t>(item.killPoint) * quantity;
    case 6: // Gold points (sub_4644E0)
        return (static_cast<std::uint64_t>(item.goldPoint) * quantity * taxMult10k) / 10000u;
    default:
        return ComputeStoreBuyPrice(item, quantity, ctx);
    }
}

std::optional<std::uint32_t> ItemTables::FindRowByCode(std::uint32_t table, std::uint32_t code) const noexcept
{
    if (table >= kItemDefinitionTableCount || !HasTable(table))
    {
        return std::nullopt;
    }
    const RecordArrayView view = Table(table);
    if (view.stride < 8)
    {
        return std::nullopt;
    }
    for (std::uint32_t r = 0; r < view.count; ++r)
    {
        if (ReadItemRowU32(view.Row(r), 4) == code)
        {
            return r;
        }
    }
    return std::nullopt;
}

core::Result<std::unique_ptr<LoadedItemTables>> LoadItemTables(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedItemTables>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ItemTables> tables = ItemTables::Parse(loaded->edf.payload);
    if (!tables)
    {
        return tables.GetError();
    }
    loaded->tables = std::move(tables).TakeValue();
    return loaded;
}
} // namespace synaptix::data
