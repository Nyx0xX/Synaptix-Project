#include "data/GameTables.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <format>

namespace synaptix::data
{
namespace
{
bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::uint8_t PackRaceMask5(const std::array<std::uint8_t, 5>& flags) noexcept
{
    std::uint8_t mask = 0;
    for (std::size_t i = 0; i < flags.size(); ++i)
    {
        if (flags[i] != 0)
        {
            mask = static_cast<std::uint8_t>(mask | (1u << i));
        }
    }
    return mask;
}
} // namespace

// ============================================================================
// CharacterTables
// ============================================================================
core::Result<CharacterTables> CharacterTables::Parse(std::span<const std::uint8_t> charPayload,
                                                     std::span<const std::uint8_t> ndCharPayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(charPayload);
    if (!walk.consumedExactly || walk.blocks.size() < 7)
    {
        return core::MakeError(std::format(
            "Character.edf: expected >= 7 exact record arrays, got {} (consumed {} / {})",
            walk.blocks.size(), walk.consumedBytes, charPayload.size()));
    }
    if (walk.blocks[0].stride < 44 || walk.blocks[2].stride < 224 || walk.blocks[3].stride < 12 ||
        walk.blocks[5].stride < 24 || walk.blocks[6].stride < 100)
    {
        return core::MakeError(std::format(
            "Character.edf: unexpected strides B00={} B02={} B03={} B05={} B06={}",
            walk.blocks[0].stride, walk.blocks[2].stride, walk.blocks[3].stride, walk.blocks[5].stride,
            walk.blocks[6].stride));
    }

    RecordArrayWalk ndWalk;
    const bool hasNd = !ndCharPayload.empty();
    if (hasNd)
    {
        ndWalk = WalkRecordArrays(ndCharPayload);
        if (!ndWalk.consumedExactly || ndWalk.blocks.size() < 4)
        {
            return core::MakeError(std::format(
                "NDCharacter.edf: expected >= 4 exact record arrays, got {} (consumed {} / {})",
                ndWalk.blocks.size(), ndWalk.consumedBytes, ndCharPayload.size()));
        }
        if (ndWalk.blocks[0].stride < 1056 || ndWalk.blocks[1].stride < 96 || ndWalk.blocks[2].stride < 32 ||
            ndWalk.blocks[3].stride < 32)
        {
            return core::MakeError(std::format(
                "NDCharacter.edf: unexpected strides B00={} B01={} B02={} B03={}",
                ndWalk.blocks[0].stride, ndWalk.blocks[1].stride, ndWalk.blocks[2].stride, ndWalk.blocks[3].stride));
        }
    }

    CharacterTables result;
    result.masteryLimitCount_ = walk.blocks[4].count;

    // B00: Classes
    const RecordArrayView& classBlock = walk.blocks[0];
    result.classes_.reserve(classBlock.count);
    result.classByNumericCode_.reserve(classBlock.count);
    for (std::uint32_t i = 0; i < classBlock.count; ++i)
    {
        const std::span<const std::uint8_t> rowBytes = classBlock.Row(i);
        core::ByteReader r(rowBytes);
        CharacterClassEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.baseClassType = static_cast<std::uint8_t>(entry.id & 0xFFu);
        entry.classGrade = static_cast<std::uint8_t>((entry.id >> 8) & 0xFFu);
        entry.code = r.ReadOr<std::uint32_t>();
        entry.icon = r.ReadOr<std::uint32_t>();
        entry.classCode = r.ReadFixedString(32);
        if (!entry.classCode.empty())
        {
            const char lead = entry.classCode[0];
            if (lead == 'B' || lead == 'b')
            {
                entry.race = 0;
            }
            else if (lead == 'C' || lead == 'c')
            {
                entry.race = 1;
            }
            else if (lead == 'A' || lead == 'a')
            {
                entry.race = 2;
            }
        }
        entry.childClassIds.fill(0xFFFFFFFFu);
        if (rowBytes.size() >= 80 && r.Seek(44))
        {
            for (std::uint32_t& childId : entry.childClassIds)
            {
                childId = r.ReadOr<std::uint32_t>(0xFFFFFFFFu);
            }
            entry.iconIndex = r.ReadOr<std::uint32_t>();
        }
        if (hasNd && i < ndWalk.blocks[0].count)
        {
            core::ByteReader nr(ndWalk.blocks[0].Row(i));
            entry.name = nr.ReadFixedString(32);
            entry.description = nr.ReadFixedString(1024);
        }
        result.classByNumericCode_.try_emplace(entry.code, result.classes_.size());
        result.classes_.push_back(entry);
    }

    // B01: Grades (112B stride; @100..111 = 3 x u32 race badge icon IDs per sub_5D6A40)
    const RecordArrayView& gradeBlock = walk.blocks[1];
    result.grades_.reserve(gradeBlock.count);
    for (std::uint32_t i = 0; i < gradeBlock.count; ++i)
    {
        CharacterGradeEntry entry;
        entry.index = i;
        const std::span<const std::uint8_t> rowBytes = gradeBlock.Row(i);
        if (rowBytes.size() >= 112)
        {
            core::ByteReader gr(rowBytes);
            if (gr.Seek(100))
            {
                for (std::uint32_t& iconId : entry.raceIconIds)
                {
                    iconId = gr.ReadOr<std::uint32_t>();
                }
            }
        }
        if (hasNd && i < ndWalk.blocks[1].count)
        {
            core::ByteReader nr(ndWalk.blocks[1].Row(i));
            for (std::string_view& title : entry.raceTitles)
            {
                title = nr.ReadFixedString(32);
            }
        }
        result.grades_.push_back(entry);
    }

    // B02: Monsters
    const RecordArrayView& monsterBlock = walk.blocks[2];
    result.monsters_.reserve(monsterBlock.count);
    result.monsterByModel_.reserve(monsterBlock.count);
    result.monsterById_.reserve(monsterBlock.count);
    for (std::uint32_t i = 0; i < monsterBlock.count; ++i)
    {
        core::ByteReader r(monsterBlock.Row(i));
        MonsterCharacterEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.modelCode = r.ReadOr<std::uint32_t>();
        const std::string_view fallbackName = r.ReadFixedString(32);
        if (hasNd && i < ndWalk.blocks[2].count)
        {
            core::ByteReader nr(ndWalk.blocks[2].Row(i));
            entry.name = nr.ReadFixedString(32);
        }
        if (entry.name.empty())
        {
            entry.name = fallbackName;
        }
        (void)r.Seek(40);
        entry.raceOrGrade = r.ReadOr<std::uint8_t>();
        entry.attribute = r.ReadOr<std::uint8_t>();
        entry.levelByte = r.ReadOr<std::uint8_t>();
        (void)r.Seek(44);
        entry.maxHp = r.ReadOr<std::uint32_t>();
        entry.attackDelayMs = r.ReadOr<std::uint32_t>();
        (void)r.Seek(56);
        entry.width = r.ReadOr<float>();
        (void)r.Seek(64);
        entry.scale = r.ReadOr<float>(1.0f);
        (void)r.Seek(76);
        entry.defFc = r.ReadOr<std::uint32_t>();
        entry.attackRange = r.ReadOr<std::uint32_t>();
        (void)r.Seek(216);
        entry.mobGrade = r.ReadOr<std::uint32_t>();
        entry.level = r.ReadOr<std::uint32_t>();

        const std::size_t idx = result.monsters_.size();
        result.monsterByModel_.try_emplace(entry.modelCode, idx);
        result.monsterById_.try_emplace(entry.id, idx);
        result.monsters_.push_back(entry);
    }

    // B03: Actions / Emotes
    const RecordArrayView& actionBlock = walk.blocks[3];
    result.actions_.reserve(actionBlock.count);
    for (std::uint32_t i = 0; i < actionBlock.count; ++i)
    {
        core::ByteReader r(actionBlock.Row(i));
        CharacterActionEntry entry;
        entry.id = r.ReadOr<std::uint32_t>();
        entry.code = r.ReadOr<std::uint32_t>();
        entry.iconIndex = r.ReadOr<std::uint32_t>();
        if (hasNd && i < ndWalk.blocks[3].count)
        {
            core::ByteReader nr(ndWalk.blocks[3].Row(i));
            entry.name = nr.ReadFixedString(32);
        }
        result.actions_.push_back(entry);
    }

    // B04: Mastery limits (4 base classes x 81 levels, 46B stride)
    const RecordArrayView& masteryBlock = walk.blocks[4];
    if (masteryBlock.stride >= 42)
    {
        result.masteryLimits_.reserve(masteryBlock.count);
        for (std::uint32_t i = 0; i < masteryBlock.count; ++i)
        {
            core::ByteReader r(masteryBlock.Row(i));
            CharacterMasteryLimitEntry entry;
            entry.level = r.ReadOr<std::uint8_t>();
            entry.meleePt = r.ReadOr<std::uint8_t>(1);
            entry.rangePt = r.ReadOr<std::uint8_t>(1);
            entry.specialPt = r.ReadOr<std::uint8_t>(1);
            entry.forcePt = r.ReadOr<std::uint8_t>(1);
            entry.shieldPt = r.ReadOr<std::uint8_t>(1);
            entry.defensePt = r.ReadOr<std::uint8_t>(1);
            entry.makeWeaponPt = r.ReadOr<std::uint8_t>(1);
            entry.makeArmorPt = r.ReadOr<std::uint8_t>(1);
            entry.makeBulletPt = r.ReadOr<std::uint8_t>(1);
            for (std::uint8_t& cap : entry.forceMasteryCaps)
            {
                cap = r.ReadOr<std::uint8_t>(1);
            }
            for (std::uint8_t& cap : entry.meleeSkillCaps)
            {
                cap = r.ReadOr<std::uint8_t>(1);
            }
            for (std::uint8_t& cap : entry.rangeSkillCaps)
            {
                cap = r.ReadOr<std::uint8_t>(1);
            }
            result.masteryLimits_.push_back(entry);
        }
    }

    // B05: Character EXP table (81 levels x 3 races)
    const RecordArrayView& expBlock = walk.blocks[5];
    result.expTable_.reserve(expBlock.count);
    for (std::uint32_t i = 0; i < expBlock.count; ++i)
    {
        core::ByteReader r(expBlock.Row(i));
        CharacterExpEntry entry;
        entry.level = i;
        entry.bellatoExp = r.ReadOr<double>(0.0);
        entry.coraExp = r.ReadOr<double>(0.0);
        entry.accretiaExp = r.ReadOr<double>(0.0);
        result.expTable_.push_back(entry);
    }

    // B06: Animus
    const RecordArrayView& animusBlock = walk.blocks[6];
    result.animus_.reserve(animusBlock.count);
    for (std::uint32_t i = 0; i < animusBlock.count; ++i)
    {
        core::ByteReader r(animusBlock.Row(i));
        AnimusCharacterEntry entry;
        entry.index = i;
        entry.level = r.ReadOr<std::uint8_t>();
        (void)r.Seek(8);
        entry.maxHp = r.ReadOr<std::uint32_t>();
        (void)r.Seek(16);
        entry.attackMin = r.ReadOr<std::uint32_t>();
        entry.attackMax = r.ReadOr<std::uint32_t>();
        (void)r.Seek(88);
        entry.range = r.ReadOr<float>();
        (void)r.Seek(96);
        entry.scale = r.ReadOr<float>(1.0f);
        result.animus_.push_back(entry);
    }

    return result;
}

const CharacterMasteryLimitEntry* CharacterTables::FindMasteryLimit(std::uint8_t baseClassType,
                                                                    std::uint8_t level) const noexcept
{
    if (baseClassType >= 4 || level == 0 || level > 81)
    {
        return nullptr;
    }
    const std::size_t idx = static_cast<std::size_t>(baseClassType) * 81u + static_cast<std::size_t>(level - 1u);
    if (idx < masteryLimits_.size())
    {
        return &masteryLimits_[idx];
    }
    return nullptr;
}

const AnimusCharacterEntry* CharacterTables::FindAnimus(std::uint8_t animusType, std::uint8_t level) const noexcept
{
    if (level == 0 || level > 81)
    {
        return nullptr;
    }
    const std::size_t idx = static_cast<std::size_t>(animusType) * 81u + static_cast<std::size_t>(level - 1u);
    if (idx < animus_.size() && animus_[idx].level == level)
    {
        return &animus_[idx];
    }
    return nullptr;
}

std::optional<std::size_t> CharacterTables::FindByCode(std::uint32_t modelCode) const noexcept
{
    return FindMonsterByModel(modelCode);
}

std::optional<std::size_t> CharacterTables::FindMonsterById(std::uint32_t id) const noexcept
{
    const auto it = monsterById_.find(id);
    return it != monsterById_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::optional<std::size_t> CharacterTables::FindMonsterByModel(std::uint32_t modelCode) const noexcept
{
    const auto it = monsterByModel_.find(modelCode);
    return it != monsterByModel_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::optional<std::size_t> CharacterTables::FindClassByCode(std::string_view classCode) const noexcept
{
    for (std::size_t i = 0; i < classes_.size(); ++i)
    {
        if (EqualsIgnoreCaseAscii(classes_[i].classCode, classCode))
        {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> CharacterTables::FindClassByNumericCode(std::uint32_t code) const noexcept
{
    const auto it = classByNumericCode_.find(code);
    return it != classByNumericCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

core::Result<std::unique_ptr<LoadedCharacterTables>> LoadCharacterTables(
    const std::filesystem::path& characterPath, const std::filesystem::path& ndCharacterPath)
{
    core::Result<EdfDecoded> ch = LoadEdf(characterPath);
    if (!ch)
    {
        return ch.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndCharacterPath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedCharacterTables>();
    loaded->character = std::move(ch).TakeValue();
    loaded->ndCharacter = std::move(nd).TakeValue();
    core::Result<CharacterTables> table = CharacterTables::Parse(loaded->character.payload, loaded->ndCharacter.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}

// ============================================================================
// SkillForceTables
// ============================================================================
core::Result<SkillForceTables> SkillForceTables::Parse(std::span<const std::uint8_t> skillForcePayload,
                                                       std::span<const std::uint8_t> ndSkillForcePayload)
{
    const RecordArrayWalk walk = WalkRecordArrays(skillForcePayload);
    if (!walk.consumedExactly || walk.blocks.size() != kSkillForceGroupCount)
    {
        return core::MakeError(std::format(
            "SkillForce.edf: expected {} exact record arrays, got {} (consumed {} / {})",
            kSkillForceGroupCount, walk.blocks.size(), walk.consumedBytes, skillForcePayload.size()));
    }
    std::size_t totalRows = 0;
    for (std::size_t g = 0; g < kSkillForceGroupCount; ++g)
    {
        if (walk.blocks[g].stride < 1068)
        {
            return core::MakeError(std::format("SkillForce.edf: block {} stride {} is shorter than 1068", g,
                                               walk.blocks[g].stride));
        }
        totalRows += walk.blocks[g].count;
    }

    RecordArrayWalk ndWalk;
    const bool hasNd = !ndSkillForcePayload.empty();
    if (hasNd)
    {
        ndWalk = WalkRecordArrays(ndSkillForcePayload);
        if (!ndWalk.consumedExactly || ndWalk.blocks.size() != kSkillForceGroupCount)
        {
            return core::MakeError(std::format(
                "NDSkillForce.edf: expected {} exact record arrays, got {} (consumed {} / {})",
                kSkillForceGroupCount, ndWalk.blocks.size(), ndWalk.consumedBytes, ndSkillForcePayload.size()));
        }
        for (std::size_t g = 0; g < kSkillForceGroupCount; ++g)
        {
            if (ndWalk.blocks[g].stride < 544)
            {
                return core::MakeError(std::format("NDSkillForce.edf: block {} stride {} is shorter than 544", g,
                                                   ndWalk.blocks[g].stride));
            }
        }
    }

    SkillForceTables result;
    result.entries_.reserve(totalRows);
    result.byCode_.reserve(totalRows);

    for (std::size_t g = 0; g < kSkillForceGroupCount; ++g)
    {
        const auto group = static_cast<SkillForceGroup>(g);
        const RecordArrayView& block = walk.blocks[g];
        result.groups_[g].offset = result.entries_.size();
        result.groups_[g].count = block.count;
        result.byGroupCode_[g].reserve(block.count);

        for (std::uint32_t i = 0; i < block.count; ++i)
        {
            core::ByteReader r(block.Row(i));
            SkillForceEntry entry;
            entry.group = group;
            entry.index = r.ReadOr<std::uint32_t>();
            entry.code = r.ReadOr<std::uint32_t>();
            entry.iconIndex = r.ReadOr<std::uint32_t>();
            entry.classIndex = r.ReadOr<std::uint8_t>();
            (void)r.Seek(15);
            entry.grade = r.ReadOr<std::uint8_t>();
            entry.masteryName = r.ReadFixedString(32);

            (void)r.Seek(112);
            const std::string_view fallbackName = r.ReadFixedString(32);

            // @144..423: 7 x 40B mastery effect slots (sub_466380/466630/4666A0/466700)
            for (std::size_t slotIdx = 0; slotIdx < kSkillForceEffectSlotCount; ++slotIdx)
            {
                (void)r.Seek(144 + slotIdx * 40);
                SkillForceEffectSlot& slot = entry.effects[slotIdx];
                slot.effectCode = r.ReadOr<std::uint8_t>(0xFF);
                for (std::uint8_t& flag : slot.levelFlags)
                {
                    flag = r.ReadOr<std::uint8_t>();
                }
                slot.effectKind = r.ReadOr<std::uint8_t>();
                (void)r.Seek(144 + slotIdx * 40 + 12);
                for (float& val : slot.levelValues)
                {
                    val = r.ReadOr<float>(0.0f);
                }
            }

            (void)r.Seek(424);
            for (std::uint32_t& dur : entry.durationMs)
            {
                dur = r.ReadOr<std::uint32_t>();
            }
            for (std::uint8_t& flag : entry.raceUsable)
            {
                flag = r.ReadOr<std::uint8_t>();
            }
            entry.raceMask = PackRaceMask5(entry.raceUsable);
            (void)r.Seek(460);
            entry.targetClassLim = r.ReadOr<std::uint8_t>(0xFF);

            (void)r.Seek(508);
            entry.needType = r.ReadOr<std::uint8_t>();
            (void)r.Seek(510);
            entry.needHp = r.ReadOr<std::uint16_t>();
            entry.needFp = r.ReadOr<std::uint16_t>();
            entry.needSp = r.ReadOr<std::uint16_t>();
            entry.actDelayMs = r.ReadOr<float>();
            entry.range = r.ReadOr<float>();
            const std::string_view fallbackDesc = r.ReadFixedString(512);
            entry.effectType = r.ReadOr<std::uint8_t>();

            (void)r.Seek(1056);
            for (std::uint8_t& maskByte : entry.weaponClassMask)
            {
                maskByte = r.ReadOr<std::uint8_t>();
            }

            if (hasNd && i < ndWalk.blocks[g].count)
            {
                core::ByteReader nr(ndWalk.blocks[g].Row(i));
                entry.name = nr.ReadFixedString(32);
                entry.description = nr.ReadFixedString(512);
            }
            if (entry.name.empty())
            {
                entry.name = fallbackName;
            }
            if (entry.description.empty())
            {
                entry.description = fallbackDesc;
            }

            const std::size_t flatIndex = result.entries_.size();
            result.byCode_.try_emplace(entry.code, flatIndex);
            result.byGroupCode_[g].try_emplace(entry.code, static_cast<std::size_t>(i));
            result.entries_.push_back(entry);
        }
    }

    return result;
}

std::optional<std::size_t> SkillForceTables::FindByCode(std::uint32_t code) const noexcept
{
    const auto it = byCode_.find(code);
    return it != byCode_.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

std::optional<std::size_t> SkillForceTables::FindByCode(SkillForceGroup group, std::uint32_t code) const noexcept
{
    const auto& map = byGroupCode_[static_cast<std::size_t>(group) % kSkillForceGroupCount];
    const auto it = map.find(code);
    return it != map.end() ? std::optional<std::size_t>(it->second) : std::nullopt;
}

core::Result<std::unique_ptr<LoadedSkillForceTables>> LoadSkillForceTables(
    const std::filesystem::path& skillForcePath, const std::filesystem::path& ndSkillForcePath)
{
    core::Result<EdfDecoded> sf = LoadEdf(skillForcePath);
    if (!sf)
    {
        return sf.GetError();
    }
    core::Result<EdfDecoded> nd = LoadEdf(ndSkillForcePath);
    if (!nd)
    {
        return nd.GetError();
    }
    auto loaded = std::make_unique<LoadedSkillForceTables>();
    loaded->skillForce = std::move(sf).TakeValue();
    loaded->ndSkillForce = std::move(nd).TakeValue();
    core::Result<SkillForceTables> table =
        SkillForceTables::Parse(loaded->skillForce.payload, loaded->ndSkillForce.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}
} // namespace synaptix::data
