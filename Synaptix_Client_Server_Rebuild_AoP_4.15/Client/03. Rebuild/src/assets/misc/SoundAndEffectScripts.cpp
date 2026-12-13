#include "assets/MiscAssets.h"

#include "core/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

namespace synaptix::assets
{
namespace
{
std::string LowerAscii(std::string_view text)
{
    return core::ToLowerAscii(text);
}

std::vector<std::string> TokenizeSemicolonStripped(std::span<const std::uint8_t> bytes)
{
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::vector<std::string> tokens;
    std::size_t lineStart = 0;
    while (lineStart < text.size())
    {
        std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos)
        {
            lineEnd = text.size();
        }
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        const std::size_t comment = line.find(';');
        if (comment != std::string_view::npos)
        {
            line = line.substr(0, comment);
        }
        std::size_t pos = 0;
        while (pos < line.size())
        {
            while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t' || line[pos] == '\r'))
            {
                ++pos;
            }
            if (pos >= line.size())
            {
                break;
            }
            const std::size_t start = pos;
            while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t' && line[pos] != '\r')
            {
                ++pos;
            }
            tokens.emplace_back(line.substr(start, pos - start));
        }
        lineStart = lineEnd + 1;
    }
    return tokens;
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

bool TryParseFloat(std::string_view token, float& out) noexcept
{
    if (token.empty())
    {
        return false;
    }
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, out);
    return res.ec == std::errc{} && res.ptr == end && std::isfinite(out);
}

// Parses either a literal float (`1.5`) or native `rand(min,max)` token (sub_8C3950).
bool TryParseParticleRange(std::string_view token, ParticleRange& out) noexcept
{
    float scalar = 0.0f;
    if (TryParseFloat(token, scalar))
    {
        out = {scalar, scalar};
        return true;
    }
    if (token.size() >= 7u && core::EqualsIgnoreCaseAscii(token.substr(0, 5), "rand(") && token.back() == ')')
    {
        const std::string_view inner = token.substr(5u, token.size() - 6u);
        const std::size_t comma = inner.find(',');
        if (comma != std::string_view::npos)
        {
            float a = 0.0f;
            float b = 0.0f;
            if (TryParseFloat(inner.substr(0, comma), a) && TryParseFloat(inner.substr(comma + 1u), b))
            {
                out = {(std::min)(a, b), (std::max)(a, b)};
                return true;
            }
        }
    }
    return false;
}

bool ContainsAsciiCaseInsensitive(std::string_view haystack, std::string_view needleLower) noexcept
{
    if (needleLower.empty() || haystack.size() < needleLower.size())
    {
        return false;
    }
    for (std::size_t i = 0; i + needleLower.size() <= haystack.size(); ++i)
    {
        bool match = true;
        for (std::size_t j = 0; j < needleLower.size(); ++j)
        {
            const unsigned char c = static_cast<unsigned char>(haystack[i + j]);
            const char lc = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
            if (lc != needleLower[j])
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return true;
        }
    }
    return false;
}

template <class MatchHeader>
core::Result<SoundListFile> ParseSoundTokenStream(std::span<const std::uint8_t> file, MatchHeader matchHeader,
                                                  bool acceptLoop, std::string_view label)
{
    const std::vector<std::string> tokens = TokenizeSemicolonStripped(file);
    std::size_t idx = 0;
    while (idx < tokens.size() && !matchHeader(tokens[idx]))
    {
        ++idx;
    }
    if (idx >= tokens.size())
    {
        return core::MakeError(std::format("{}: section header not found", label));
    }
    ++idx;

    SoundListFile result;
    while (idx < tokens.size())
    {
        std::uint32_t id = 0;
        if (!TryParseIdToken(tokens[idx], id))
        {
            ++idx;
            continue;
        }
        if (idx + 1 >= tokens.size())
        {
            return core::MakeError(std::format("{}: id {} missing path token", label, tokens[idx]));
        }
        SoundListEntry entry;
        entry.id = id;
        entry.path = LowerAscii(tokens[idx + 1]);
        idx += 2;
        if (acceptLoop && idx < tokens.size() && core::EqualsIgnoreCaseAscii(tokens[idx], "loop"))
        {
            entry.loop = true;
            ++idx;
        }
        result.entries.push_back(std::move(entry));
    }
    return result;
}
} // namespace

const SoundListEntry* SoundListFile::FindFirst(std::uint32_t id) const noexcept
{
    for (const SoundListEntry& entry : entries)
    {
        if (entry.id == id)
        {
            return &entry;
        }
    }
    return nullptr;
}

core::Result<SoundListFile> ParseWaveListSpt(std::span<const std::uint8_t> file)
{
    return ParseSoundTokenStream(
        file, [](std::string_view tok) { return core::EqualsIgnoreCaseAscii(tok, "[WaveList]"); }, true,
        "WaveList.spt");
}

core::Result<SoundListFile> ParseBgmListSpt(std::span<const std::uint8_t> file)
{
    return ParseSoundTokenStream(
        file, [](std::string_view tok) { return core::EqualsIgnoreCaseAscii(tok, "[BGMList]"); }, false,
        "BGMList.spt");
}

SptScriptKind ClassifySptScript(std::span<const std::uint8_t> file) noexcept
{
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (ContainsAsciiCaseInsensitive(text, "[particle]")) return SptScriptKind::Particle;
    if (ContainsAsciiCaseInsensitive(text, "[magictrack]")) return SptScriptKind::MagicTrack;
    if (ContainsAsciiCaseInsensitive(text, "[effectentitylist]")) return SptScriptKind::EffectEntityList;
    if (ContainsAsciiCaseInsensitive(text, "[magcicsptlist]") ||
        ContainsAsciiCaseInsensitive(text, "[magicsptlist]"))
        return SptScriptKind::MagicSptList;
    if (ContainsAsciiCaseInsensitive(text, "[wavelist]")) return SptScriptKind::WaveList;
    if (ContainsAsciiCaseInsensitive(text, "[bgmlist]")) return SptScriptKind::BgmList;
    if (ContainsAsciiCaseInsensitive(text, "[leveldummylistbegin]")) return SptScriptKind::LevelDummy;
    if (ContainsAsciiCaseInsensitive(text, "script_begin")) return SptScriptKind::MapHelper;
    return SptScriptKind::Unknown;
}

core::Result<std::vector<IdPathEntry>> ParseEffectEntityListSpt(std::span<const std::uint8_t> file)
{
    auto list = ParseSoundTokenStream(
        file, [](std::string_view tok) { return core::EqualsIgnoreCaseAscii(tok, "[EffectEntityList]"); }, false,
        "EffectEntityList.spt");
    if (!list)
    {
        return list.GetError();
    }
    std::vector<IdPathEntry> entries;
    entries.reserve(list.Value().entries.size());
    for (SoundListEntry& e : list.Value().entries)
    {
        entries.push_back({e.id, std::move(e.path)});
    }
    return entries;
}

core::Result<std::vector<IdPathEntry>> ParseMagicSptListSpt(std::span<const std::uint8_t> file)
{
    auto list = ParseSoundTokenStream(
        file,
        [](std::string_view tok) {
            return core::EqualsIgnoreCaseAscii(tok, "[MagcicSptList]") ||
                   core::EqualsIgnoreCaseAscii(tok, "[MagicSptList]");
        },
        false, "MagicSptList.spt");
    if (!list)
    {
        return list.GetError();
    }
    std::vector<IdPathEntry> entries;
    entries.reserve(list.Value().entries.size());
    for (SoundListEntry& e : list.Value().entries)
    {
        entries.push_back({e.id, std::move(e.path)});
    }
    return entries;
}

core::Result<std::vector<EffectFileListEntry>> ParseEffectFileListTxt(std::span<const std::uint8_t> file)
{
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    std::vector<EffectFileListEntry> out;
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
        if (parts.empty()) continue;
        std::uint32_t id = 0;
        if (!TryParseIdToken(parts[0], id) || parts.size() < 2)
        {
            return core::MakeError(std::format("EffectFileList.txt: malformed row '{}'", parts[0]));
        }
        std::uint32_t flag = 0;
        if (parts.size() >= 3 && !TryParseIdToken(parts[2], flag))
        {
            return core::MakeError(std::format("EffectFileList.txt: invalid flag for id {}", id));
        }
        out.push_back({id, std::string(parts[1]), flag});
    }
    if (out.empty())
    {
        return core::MakeError("EffectFileList.txt: no entries found");
    }
    return out;
}

core::Result<ParticleScript> ParseParticleSpt(std::span<const std::uint8_t> file)
{
    const std::vector<std::string> tokens = TokenizeSemicolonStripped(file);
    bool hasHeader = false;
    bool inLightBlock = false;
    ParticleScript script;
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        const std::string& t = tokens[i];
        if (core::EqualsIgnoreCaseAscii(t, "[Particle]"))
        {
            hasHeader = true;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "[light]"))
        {
            inLightBlock = true;
            script.hasLight = true;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "[endlight]"))
        {
            inLightBlock = false;
        }
        else if (inLightBlock)
        {
            if (core::EqualsIgnoreCaseAscii(t, "lightcolor") && i + 3 < tokens.size())
            {
                (void)TryParseFloat(tokens[i + 1], script.lightColor.x);
                (void)TryParseFloat(tokens[i + 2], script.lightColor.y);
                (void)TryParseFloat(tokens[i + 3], script.lightColor.z);
                i += 3;
            }
            else if ((core::EqualsIgnoreCaseAscii(t, "power") || core::EqualsIgnoreCaseAscii(t, "radius")) &&
                     i + 1 < tokens.size())
            {
                (void)TryParseFloat(tokens[++i], script.lightRadius);
            }
        }
        else if (core::EqualsIgnoreCaseAscii(t, "entity_file") && i + 1 < tokens.size())
        {
            script.entityFile = tokens[++i];
        }
        else if (core::EqualsIgnoreCaseAscii(t, "num") && i + 1 < tokens.size())
        {
            (void)TryParseIdToken(tokens[++i], script.num);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "live_time") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.liveTime);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "time_speed") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.timeSpeed);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "alpha_type") && i + 1 < tokens.size())
        {
            (void)TryParseIdToken(tokens[++i], script.alphaType);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "y_billboard"))
        {
            script.yBillboard = true;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "no_billboard"))
        {
            script.noBillboard = true;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "always_live"))
        {
            script.alwaysLive = true;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "z_front") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.zFront);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "start_scale") && i + 1 < tokens.size())
        {
            (void)TryParseParticleRange(tokens[++i], script.startScale);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "start_alpha") && i + 1 < tokens.size())
        {
            (void)TryParseParticleRange(tokens[++i], script.startAlpha);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "start_color") && i + 3 < tokens.size())
        {
            (void)TryParseFloat(tokens[i + 1], script.startColor[0]);
            (void)TryParseFloat(tokens[i + 2], script.startColor[1]);
            (void)TryParseFloat(tokens[i + 3], script.startColor[2]);
            i += 3;
        }
        else if ((core::EqualsIgnoreCaseAscii(t, "start_zrot") || core::EqualsIgnoreCaseAscii(t, "star_zrot")) &&
                 i + 1 < tokens.size())
        {
            (void)TryParseParticleRange(tokens[++i], script.startZRot);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "start_yrot") && i + 1 < tokens.size())
        {
            (void)TryParseParticleRange(tokens[++i], script.startYRot);
        }
        else if ((core::EqualsIgnoreCaseAscii(t, "start_power") || core::EqualsIgnoreCaseAscii(t, "star_power")) &&
                 i + 1 < tokens.size())
        {
            if (i + 3 < tokens.size() && TryParseFloat(tokens[i + 1], script.startPower.x) &&
                TryParseFloat(tokens[i + 2], script.startPower.y) && TryParseFloat(tokens[i + 3], script.startPower.z))
            {
                i += 3;
            }
            else if (float p = 0.0f; TryParseFloat(tokens[i + 1], p))
            {
                script.startPower = {0.0f, p, 0.0f};
                ++i;
            }
        }
        else if (core::EqualsIgnoreCaseAscii(t, "gravity") && i + 3 < tokens.size())
        {
            (void)TryParseFloat(tokens[i + 1], script.gravity.x);
            (void)TryParseFloat(tokens[i + 2], script.gravity.y);
            (void)TryParseFloat(tokens[i + 3], script.gravity.z);
            i += 3;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "start_time_range") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.startTimeRange);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "flicker_alpha") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.flickerAlpha);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "flicker_time") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.flickerTime);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "flicker"))
        {
            if (script.keyframes.empty())
            {
                script.flicker = true;
            }
            else
            {
                script.keyframes.back().flicker = true;
            }
        }
        else if (core::EqualsIgnoreCaseAscii(t, "azirang_pos") && i + 3 < tokens.size())
        {
            (void)TryParseFloat(tokens[i + 1], script.azirangPos.x);
            (void)TryParseFloat(tokens[i + 2], script.azirangPos.y);
            (void)TryParseFloat(tokens[i + 3], script.azirangPos.z);
            i += 3;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "azirang_width") && i + 1 < tokens.size())
        {
            (void)TryParseIdToken(tokens[++i], script.azirangWidth);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "azirang_height") && i + 1 < tokens.size())
        {
            (void)TryParseIdToken(tokens[++i], script.azirangHeight);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "azirang_amplitude") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.azirangAmplitude);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "azirang_variance") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.azirangVariance);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "azirang_time") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.azirangTime);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "time") && i + 1 < tokens.size())
        {
            float kfTime = 0.0f;
            if (TryParseFloat(tokens[++i], kfTime))
            {
                ParticleKeyframe kf{};
                kf.time = kfTime;
                script.keyframes.push_back(kf);
                ++script.keyframeCount;
            }
        }
        else if (!script.keyframes.empty())
        {
            ParticleKeyframe& kf = script.keyframes.back();
            if ((core::EqualsIgnoreCaseAscii(t, "scale") || core::EqualsIgnoreCaseAscii(t, "sclae")) &&
                i + 1 < tokens.size())
            {
                if (TryParseParticleRange(tokens[++i], kf.scale))
                {
                    kf.hasScale = true;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(t, "alpha") && i + 1 < tokens.size())
            {
                if (TryParseParticleRange(tokens[++i], kf.alpha))
                {
                    kf.hasAlpha = true;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(t, "color") && i + 3 < tokens.size())
            {
                if (TryParseFloat(tokens[i + 1], kf.color[0]) && TryParseFloat(tokens[i + 2], kf.color[1]) &&
                    TryParseFloat(tokens[i + 3], kf.color[2]))
                {
                    kf.hasColor = true;
                    i += 3;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(t, "zrot") && i + 1 < tokens.size())
            {
                if (TryParseParticleRange(tokens[++i], kf.zRot))
                {
                    kf.hasZRot = true;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(t, "yrot") && i + 1 < tokens.size())
            {
                if (TryParseParticleRange(tokens[++i], kf.yRot))
                {
                    kf.hasYRot = true;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(t, "power") && i + 1 < tokens.size())
            {
                if (i + 3 < tokens.size() && TryParseFloat(tokens[i + 1], kf.power.x) &&
                    TryParseFloat(tokens[i + 2], kf.power.y) && TryParseFloat(tokens[i + 3], kf.power.z))
                {
                    kf.hasPower = true;
                    i += 3;
                }
                else if (float p = 0.0f; TryParseFloat(tokens[i + 1], p))
                {
                    kf.power = {0.0f, p, 0.0f};
                    kf.hasPower = true;
                    ++i;
                }
            }
        }
    }
    if (!hasHeader)
    {
        return core::MakeError("ParticleSpt: missing [Particle]");
    }
    return script;
}

core::Result<MagicTrackScript> ParseMagicTrackSpt(std::span<const std::uint8_t> file)
{
    const std::vector<std::string> tokens = TokenizeSemicolonStripped(file);
    bool hasHeader = false;
    MagicTrackScript script;
    float currentTime = 0.0f;
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        const std::string& t = tokens[i];
        if (core::EqualsIgnoreCaseAscii(t, "[MagicTrack]"))
        {
            hasHeader = true;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "create_type") && i + 1 < tokens.size())
        {
            (void)TryParseIdToken(tokens[++i], script.createType);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "quake_time") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.quakeTime);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "quake_density") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], script.quakeDensity);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "time") && i + 1 < tokens.size())
        {
            (void)TryParseFloat(tokens[++i], currentTime);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "entity_id") && i + 1 < tokens.size())
        {
            std::uint32_t entityId = 0;
            if (TryParseIdToken(tokens[++i], entityId))
            {
                MagicTrackSpawn spawn{};
                spawn.time = currentTime;
                spawn.entityId = entityId;
                script.spawns.push_back(spawn);
            }
        }
        else if (!script.spawns.empty())
        {
            MagicTrackSpawn& cur = script.spawns.back();
            if (core::EqualsIgnoreCaseAscii(t, "pos"))
            {
                std::size_t base = i + 1;
                if (base < tokens.size() && core::EqualsIgnoreCaseAscii(tokens[base], "xyz"))
                {
                    ++base;
                }
                if (base + 2 < tokens.size())
                {
                    (void)TryParseFloat(tokens[base + 0], cur.position.x);
                    (void)TryParseFloat(tokens[base + 1], cur.position.y);
                    (void)TryParseFloat(tokens[base + 2], cur.position.z);
                    i = base + 2;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(t, "scale") && i + 1 < tokens.size())
            {
                (void)TryParseFloat(tokens[++i], cur.scale);
            }
            else if (core::EqualsIgnoreCaseAscii(t, "color") && i + 3 < tokens.size())
            {
                std::uint32_t r = 255u, g = 255u, b = 255u;
                (void)TryParseIdToken(tokens[i + 1], r);
                (void)TryParseIdToken(tokens[i + 2], g);
                (void)TryParseIdToken(tokens[i + 3], b);
                cur.color = {
                    static_cast<std::uint8_t>(std::min(r, 255u)),
                    static_cast<std::uint8_t>(std::min(g, 255u)),
                    static_cast<std::uint8_t>(std::min(b, 255u)),
                };
                i += 3;
            }
            else if (core::EqualsIgnoreCaseAscii(t, "alpha") && i + 1 < tokens.size())
            {
                (void)TryParseFloat(tokens[++i], cur.alpha);
            }
            else if (core::EqualsIgnoreCaseAscii(t, "alpha_apear") && i + 1 < tokens.size())
            {
                (void)TryParseFloat(tokens[++i], cur.alphaAppear);
            }
            else if ((core::EqualsIgnoreCaseAscii(t, "alpha_dispear") ||
                      core::EqualsIgnoreCaseAscii(t, "alpha_disapear")) &&
                     i + 1 < tokens.size())
            {
                (void)TryParseFloat(tokens[++i], cur.alphaDisappear);
            }
            else if (core::EqualsIgnoreCaseAscii(t, "y_angle") && i + 1 < tokens.size())
            {
                (void)TryParseFloat(tokens[++i], cur.yAngleDeg);
            }
            else if (core::EqualsIgnoreCaseAscii(t, "dynamic_light"))
            {
                cur.dynamicLight = true;
                if (i + 1 < tokens.size())
                {
                    std::uint32_t v = 0;
                    if (TryParseIdToken(tokens[i + 1], v))
                    {
                        cur.dynamicLight = (v != 0u);
                        ++i;
                    }
                }
            }
        }
    }
    if (!hasHeader)
    {
        return core::MakeError("MagicTrackSpt: missing [MagicTrack]");
    }
    return script;
}

core::Result<std::vector<LevelDummyEntry>> ParseLevelDummySpt(std::span<const std::uint8_t> file)
{
    const std::vector<std::string> tokens = TokenizeSemicolonStripped(file);
    if (tokens.empty() || !core::EqualsIgnoreCaseAscii(tokens[0], "[LevelDummyListBegin]"))
    {
        return core::MakeError("LevelDummySpt: missing [LevelDummyListBegin]");
    }
    const std::size_t remaining = tokens.size() - 1;
    if (remaining % 5 != 0)
    {
        return core::MakeError("LevelDummySpt: record does not have 5 tokens");
    }
    std::vector<LevelDummyEntry> entries;
    entries.reserve(remaining / 5);
    for (std::size_t i = 1; i < tokens.size(); i += 5)
    {
        LevelDummyEntry e;
        if (!TryParseIdToken(tokens[i], e.type) || !TryParseFloat(tokens[i + 2], e.pos.x) ||
            !TryParseFloat(tokens[i + 3], e.pos.y) || !TryParseFloat(tokens[i + 4], e.pos.z))
        {
            return core::MakeError(std::format("LevelDummySpt: invalid numeric field at token {}", i));
        }
        e.name = tokens[i + 1];
        entries.push_back(std::move(e));
    }
    return entries;
}

const LevelDummyEntry* FindLevelDummyByName(std::span<const LevelDummyEntry> entries, std::string_view name) noexcept
{
    for (const LevelDummyEntry& e : entries)
    {
        if (core::EqualsIgnoreCaseAscii(e.name, name))
        {
            return &e;
        }
    }
    return nullptr;
}

std::vector<const LevelDummyEntry*> FindLevelDummiesByType(std::span<const LevelDummyEntry> entries,
                                                           std::uint32_t type)
{
    std::vector<const LevelDummyEntry*> out;
    for (const LevelDummyEntry& e : entries)
    {
        if (e.type == type)
        {
            out.push_back(&e);
        }
    }
    return out;
}

} // namespace synaptix::assets
