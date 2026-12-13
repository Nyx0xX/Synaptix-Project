#include "assets/MiscAssets.h"

#include "core/ByteReader.h"
#include "core/File.h"
#include "core/Text.h"

#include <charconv>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

namespace synaptix::assets
{
namespace
{
std::string FixedCString(std::span<const std::uint8_t> field)
{
    const void* nul = std::memchr(field.data(), 0, field.size());
    const std::size_t length =
        nul != nullptr ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(nul) - field.data()) : field.size();
    return std::string(reinterpret_cast<const char*>(field.data()), length);
}


bool TryParseIdToken(std::string_view token, std::uint32_t& out) noexcept
{
    if (token.empty())
    {
        return false;
    }
    int base = 10;
    if (token.size() > 2 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X'))
    {
        base = 16;
        token.remove_prefix(2);
    }
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, out, base);
    return res.ec == std::errc{} && res.ptr == end;
}

} // namespace

core::Result<EffFile> ParseEffFile(std::span<const std::uint8_t> file)
{
    if (file.empty())
    {
        return core::MakeError(std::string(kEmptyEffError));
    }
    core::ByteReader reader(file);
    const std::uint16_t stride = reader.ReadOr<std::uint16_t>();
    if (reader.Failed() || (stride != 172u && stride != 176u))
    {
        return core::MakeError(std::format("EFF: unsupported record stride {} (expected 172 or 176)", stride));
    }
    if (file.size() % stride != 0)
    {
        return core::MakeError(std::format("EFF: file size {} is not a multiple of stride {}", file.size(), stride));
    }

    const std::size_t count = file.size() / stride;
    EffFile eff;
    eff.recordStride = stride;
    eff.records.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::span<const std::uint8_t> rec = file.subspan(i * stride, stride);
        std::uint16_t recStride = 0;
        std::memcpy(&recStride, rec.data(), 2);
        if (recStride != stride)
        {
            return core::MakeError(
                std::format("EFF: record {} stride {} mismatches leading stride {}", i, recStride, stride));
        }
        EffRecord out;
        out.stride = recStride;
        out.textureCount = rec[2];
        out.texture0 = FixedCString(rec.subspan(3, 20));
        out.texture1 = FixedCString(rec.subspan(23, 20));
        out.directory = FixedCString(rec.subspan(43, 20));
        std::memcpy(out.renderFlags.data(), rec.data() + 63, 4);
        std::memcpy(&out.alphaMode, rec.data() + 67, 4);
        std::memcpy(&out.uvScrollU, rec.data() + 71, 4);
        std::memcpy(&out.uvScrollV, rec.data() + 75, 4);
        out.alphaEnabled = rec[79];
        out.envMapEnabled = rec[80];
        std::memcpy(out.extraFlags.data(), rec.data() + 81, 3);
        for (std::size_t s = 0; s < 4u; ++s)
        {
            const std::size_t slotOff = 84u + s * 16u;
            std::memcpy(&out.particleSlots[s].localOffset.x, rec.data() + slotOff + 0u, 4);
            std::memcpy(&out.particleSlots[s].localOffset.y, rec.data() + slotOff + 4u, 4);
            std::memcpy(&out.particleSlots[s].localOffset.z, rec.data() + slotOff + 8u, 4);
            std::memcpy(&out.particleSlots[s].particleId, rec.data() + slotOff + 12u, 4);
        }
        std::memcpy(&out.effectParam, rec.data() + 148, 4);
        out.nodeName = FixedCString(rec.subspan(152, 20));
        if (stride == 176u)
        {
            std::memcpy(&out.ribbonOrExtraId, rec.data() + 172, 4);
        }
        eff.records.push_back(std::move(out));
    }
    return eff;
}

core::Result<std::vector<ItemEffectListEntry>> ParseItemEffectListTxt(std::span<const std::uint8_t> file)
{
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    std::vector<ItemEffectListEntry> out;
    std::size_t lineStart = 0;
    while (lineStart < text.size())
    {
        std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) lineEnd = text.size();
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;

        const std::size_t comment = line.find(';');
        if (comment != std::string_view::npos) line = line.substr(0, comment);

        std::vector<std::string_view> parts;
        std::size_t pos = 0;
        while (pos < line.size())
        {
            while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t' || line[pos] == '\r')) ++pos;
            if (pos >= line.size()) break;
            const std::size_t start = pos;
            while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t' && line[pos] != '\r') ++pos;
            parts.push_back(line.substr(start, pos - start));
        }
        if (parts.size() < 7u)
        {
            continue;
        }
        std::uint32_t hexCode = 0;
        const auto hexRes = std::from_chars(parts[0].data(), parts[0].data() + parts[0].size(), hexCode, 16);
        if (hexRes.ec != std::errc{} || hexRes.ptr != parts[0].data() + parts[0].size())
        {
            continue;
        }
        ItemEffectListEntry entry{};
        entry.itemModelCode = hexCode;
        bool ok = true;
        for (std::size_t k = 0; k < 6u; ++k)
        {
            if (!TryParseIdToken(parts[1u + k], entry.effectIds[k]))
            {
                ok = false;
                break;
            }
        }
        if (ok)
        {
            out.push_back(entry);
        }
    }
    if (out.empty())
    {
        return core::MakeError("ItemEffectList.txt: no valid entries found");
    }
    return out;
}

core::Result<std::vector<ChefParticleIniEntry>> ParseChefParticleIni(std::span<const std::uint8_t> file)
{
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    std::vector<ChefParticleIniEntry> out;
    ChefParticleIniEntry current{};
    bool inSection = false;
    bool hasId = false;

    const auto trim = [](std::string_view sv) noexcept -> std::string_view
    {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) sv.remove_suffix(1);
        return sv;
    };

    const auto flushCurrent = [&]()
    {
        if (inSection && hasId && !current.scriptPath.empty())
        {
            out.push_back(std::move(current));
        }
        current = ChefParticleIniEntry{};
        hasId = false;
    };

    std::size_t lineStart = 0;
    while (lineStart < text.size())
    {
        std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) lineEnd = text.size();
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;

        const std::size_t comment = line.find(';');
        if (comment != std::string_view::npos) line = line.substr(0, comment);
        line = trim(line);
        if (line.empty()) continue;

        if (line.front() == '[' && line.back() == ']')
        {
            flushCurrent();
            const std::string_view sec = line.substr(1, line.size() - 2);
            inSection = sec.size() > 8u &&
                        core::EqualsIgnoreCaseAscii(sec.substr(0, 8), "PARTICLE") &&
                        !core::EqualsIgnoreCaseAscii(sec, "PARTICLE_INFO");
            continue;
        }
        if (!inSection) continue;

        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view val = trim(line.substr(eq + 1));

        if (core::EqualsIgnoreCaseAscii(key, "INDEX"))
        {
            std::uint32_t id = 0;
            if (TryParseIdToken(val, id))
            {
                current.id = id;
                hasId = true;
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "PARTICLE"))
        {
            current.scriptPath = std::string(val);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "ABSAXIS"))
        {
            std::uint32_t v = 0;
            if (TryParseIdToken(val, v))
            {
                current.absAxis = (v != 0u);
            }
        }
    }
    flushCurrent();
    if (out.empty())
    {
        return core::MakeError("Particle.INI: no particle entries found");
    }
    return out;
}

void EffectLookupRegistry::Clear() noexcept
{
    effects_.clear();
    magicTracks_.clear();
    effectEntities_.clear();
    itemEffects_.clear();
    chefParticles_.clear();
}

void EffectLookupRegistry::RegisterEffect(std::uint32_t id, std::string path, std::uint32_t flag)
{
    effects_.try_emplace(id, EffectEntry{std::move(path), flag});
}

void EffectLookupRegistry::RegisterMagicTrack(std::uint32_t id, std::string path)
{
    magicTracks_.try_emplace(id, std::move(path));
}

void EffectLookupRegistry::RegisterEffectEntity(std::uint32_t id, std::string path)
{
    effectEntities_.try_emplace(id, std::move(path));
}

void EffectLookupRegistry::RegisterItemEffect(std::uint32_t itemModelCode,
                                              const std::array<std::uint32_t, 6>& effectIds)
{
    itemEffects_.try_emplace(itemModelCode, effectIds);
}

void EffectLookupRegistry::RegisterChefParticle(std::uint32_t particleId, std::string scriptPath, bool absAxis)
{
    chefParticles_.try_emplace(particleId, ChefParticleEntry{std::move(scriptPath), absAxis});
}

std::size_t EffectLookupRegistry::LoadFromInstallRoot(const std::filesystem::path& assetRoot)
{
    Clear();
    if (assetRoot.empty())
    {
        return 0;
    }

    if (const auto bytes = core::ReadFile(assetRoot / "Chef" / "EffectFileList.txt"); bytes)
    {
        if (auto parsed = ParseEffectFileListTxt(bytes.Value()); parsed)
        {
            effects_.reserve(parsed.Value().size());
            for (EffectFileListEntry& entry : parsed.Value())
            {
                effects_.try_emplace(entry.id, EffectEntry{std::move(entry.path), entry.flag});
            }
        }
    }

    if (const auto bytes = core::ReadFile(assetRoot / "Chef" / "ItemEffectList.txt"); bytes)
    {
        if (auto parsed = ParseItemEffectListTxt(bytes.Value()); parsed)
        {
            itemEffects_.reserve(parsed.Value().size());
            for (const ItemEffectListEntry& entry : parsed.Value())
            {
                itemEffects_.try_emplace(entry.itemModelCode, entry.effectIds);
            }
        }
    }

    if (const auto bytes = core::ReadFile(assetRoot / "Chef" / "Particle.INI"); bytes)
    {
        if (auto parsed = ParseChefParticleIni(bytes.Value()); parsed)
        {
            chefParticles_.reserve(parsed.Value().size());
            for (ChefParticleIniEntry& entry : parsed.Value())
            {
                chefParticles_.try_emplace(entry.id, ChefParticleEntry{std::move(entry.scriptPath), entry.absAxis});
            }
        }
    }

    if (const auto bytes = core::ReadFile(assetRoot / "Effect" / "MagicSptList.spt"); bytes)
    {
        if (auto parsed = ParseMagicSptListSpt(bytes.Value()); parsed)
        {
            magicTracks_.reserve(parsed.Value().size());
            for (IdPathEntry& entry : parsed.Value())
            {
                magicTracks_.try_emplace(entry.id, std::move(entry.path));
            }
        }
    }

    if (const auto bytes = core::ReadFile(assetRoot / "Effect" / "EffectEntityList.spt"); bytes)
    {
        if (auto parsed = ParseEffectEntityListSpt(bytes.Value()); parsed)
        {
            effectEntities_.reserve(parsed.Value().size());
            for (IdPathEntry& entry : parsed.Value())
            {
                effectEntities_.try_emplace(entry.id, std::move(entry.path));
            }
        }
    }

    return effects_.size() + magicTracks_.size() + effectEntities_.size() + itemEffects_.size() + chefParticles_.size();
}

core::Result<EffectLookupRegistry> EffectLookupRegistry::Load(const std::filesystem::path& assetRoot)
{
    if (assetRoot.empty())
    {
        return core::MakeError("EffectLookupRegistry: empty asset root");
    }
    EffectLookupRegistry registry;
    if (registry.LoadFromInstallRoot(assetRoot) == 0u)
    {
        return core::MakeError(
            std::format("EffectLookupRegistry: no effect tables loaded under '{}'", assetRoot.generic_string()));
    }
    return registry;
}

std::optional<std::string_view> EffectLookupRegistry::FindEffectPath(std::uint32_t id) const noexcept
{
    const auto it = effects_.find(id);
    if (it == effects_.end())
    {
        return std::nullopt;
    }
    return std::string_view(it->second.path);
}

std::optional<std::uint32_t> EffectLookupRegistry::FindEffectFlag(std::uint32_t id) const noexcept
{
    const auto it = effects_.find(id);
    if (it == effects_.end())
    {
        return std::nullopt;
    }
    return it->second.flag;
}

std::optional<std::string_view> EffectLookupRegistry::FindMagicTrackPath(std::uint32_t id) const noexcept
{
    const auto it = magicTracks_.find(id);
    if (it == magicTracks_.end())
    {
        return std::nullopt;
    }
    return std::string_view(it->second);
}

std::optional<std::string_view> EffectLookupRegistry::FindEffectEntityPath(std::uint32_t id) const noexcept
{
    const auto it = effectEntities_.find(id);
    if (it == effectEntities_.end())
    {
        return std::nullopt;
    }
    return std::string_view(it->second);
}

std::optional<std::array<std::uint32_t, 6>> EffectLookupRegistry::FindItemEffectIds(
    std::uint32_t itemModelCode) const noexcept
{
    const auto it = itemEffects_.find(itemModelCode);
    if (it == itemEffects_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<std::string_view> EffectLookupRegistry::FindChefParticlePath(std::uint32_t particleId) const noexcept
{
    const auto it = chefParticles_.find(particleId);
    if (it == chefParticles_.end())
    {
        return std::nullopt;
    }
    return std::string_view(it->second.scriptPath);
}
} // namespace synaptix::assets
