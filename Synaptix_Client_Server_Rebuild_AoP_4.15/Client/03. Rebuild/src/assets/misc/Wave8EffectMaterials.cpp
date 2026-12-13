#include "assets/Wave8AssetParity.h"
#include "assets/Wave11AssetLoaders.h"

#include "core/ByteReader.h"
#include "core/File.h"
#include "core/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <string_view>
#include <unordered_map>

namespace synaptix::assets
{
namespace
{
std::string_view TrimAscii(std::string_view s) noexcept
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
    {
        s.remove_prefix(1u);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    {
        s.remove_suffix(1u);
    }
    return s;
}

bool TryFloat(std::string_view s, float& out) noexcept
{
    s = TrimAscii(s);
    if (s.empty()) return false;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size() && std::isfinite(out);
}

bool TryU32(std::string_view s, std::uint32_t& out) noexcept
{
    s = TrimAscii(s);
    if (s.empty()) return false;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

using IniMap = std::unordered_map<std::string, std::unordered_map<std::string, std::string>>;

IniMap ParseSimpleIni(std::span<const std::uint8_t> bytes)
{
    IniMap sections;
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::string currentSection;
    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos) eol = text.size();
        std::string_view line = text.substr(pos, eol - pos);
        pos = (eol < text.size()) ? (eol + 1u) : text.size();
        if (const std::size_t semi = line.find(';'); semi != std::string_view::npos)
        {
            line = line.substr(0, semi);
        }
        line = TrimAscii(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']')
        {
            currentSection = core::ToLowerAscii(TrimAscii(line.substr(1u, line.size() - 2u)));
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos || currentSection.empty()) continue;
        const std::string key = core::ToLowerAscii(TrimAscii(line.substr(0, eq)));
        const std::string val(TrimAscii(line.substr(eq + 1u)));
        sections[currentSection][key] = val;
    }
    return sections;
}

MeshEffectWaveMode ParseWaveMode(std::string_view tok) noexcept
{
    if (core::EqualsIgnoreCaseAscii(tok, "SCROLL")) return MeshEffectWaveMode::Scroll;
    if (core::EqualsIgnoreCaseAscii(tok, "ENV")) return MeshEffectWaveMode::Env;
    if (core::EqualsIgnoreCaseAscii(tok, "ENVWAVE")) return MeshEffectWaveMode::EnvWave;
    if (core::EqualsIgnoreCaseAscii(tok, "BUMP")) return MeshEffectWaveMode::Bump;
    if (core::EqualsIgnoreCaseAscii(tok, "DETAIL")) return MeshEffectWaveMode::Detail;
    return MeshEffectWaveMode::None;
}

std::vector<std::string> TokenizeParenScript(std::span<const std::uint8_t> bytes)
{
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::vector<std::string> tokens;
    std::size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',')
        {
            ++i;
            continue;
        }
        if (c == ';' || (c == '/' && i + 1u < text.size() && text[i + 1u] == '/'))
        {
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (c == '(' || c == ')' || c == '{' || c == '}')
        {
            tokens.emplace_back(1u, c);
            ++i;
            continue;
        }
        if (c == '"')
        {
            ++i;
            const std::size_t start = i;
            while (i < text.size() && text[i] != '"') ++i;
            tokens.emplace_back(text.substr(start, i - start));
            if (i < text.size()) ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < text.size())
        {
            const char ch = text[i];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == ',' || ch == '(' || ch == ')' ||
                ch == '{' || ch == '}' || ch == ';')
            {
                break;
            }
            ++i;
        }
        tokens.emplace_back(text.substr(start, i - start));
    }
    return tokens;
}
} // namespace

// Native R3Engine::CParticleList::sub_8F5EE0 (RF_Online_415.bin.c:776181).
core::Result<std::vector<ParticleInfoEntry>> ParseParticleInfoIni(std::span<const std::uint8_t> bytes)
{
    const IniMap ini = ParseSimpleIni(bytes);
    const auto infoIt = ini.find("particle_info");
    if (infoIt == ini.end())
    {
        return core::MakeError("ParticleInfoIni: missing [PARTICLE_INFO]");
    }
    std::uint32_t maxCount = 0;
    if (const auto mIt = infoIt->second.find("maxparticle"); mIt != infoIt->second.end())
    {
        (void)TryU32(mIt->second, maxCount);
    }

    std::vector<ParticleInfoEntry> out;
    out.reserve(maxCount);
    for (std::uint32_t i = 0; i < maxCount; ++i)
    {
        const auto secIt = ini.find(std::format("particle{}", i));
        if (secIt == ini.end()) continue;
        const auto& kv = secIt->second;
        ParticleInfoEntry e{};
        if (const auto it = kv.find("index"); it != kv.end()) (void)TryU32(it->second, e.index);
        if (const auto it = kv.find("particle"); it != kv.end()) e.scriptPath = it->second;
        if (const auto it = kv.find("scalex"); it != kv.end()) (void)TryFloat(it->second, e.scale.x);
        if (const auto it = kv.find("scaley"); it != kv.end()) (void)TryFloat(it->second, e.scale.y);
        if (const auto it = kv.find("scalez"); it != kv.end()) (void)TryFloat(it->second, e.scale.z);
        if (const auto it = kv.find("absaxis"); it != kv.end())
        {
            std::uint32_t v = 1u;
            if (TryU32(it->second, v)) e.absAxis = (v != 0u);
        }
        if (!e.scriptPath.empty() && !core::EqualsIgnoreCaseAscii(e.scriptPath, "NULL"))
        {
            out.push_back(std::move(e));
        }
    }
    return out;
}

// Native CEntityPartIniLoader sub_8F6240 / sub_755570 (RF_Online_415.bin.c:776330, :554977).
core::Result<std::vector<EntityInfoEntry>> ParseEntityInfoIni(std::span<const std::uint8_t> bytes)
{
    const IniMap ini = ParseSimpleIni(bytes);
    const auto infoIt = ini.find("entity_info");
    if (infoIt == ini.end())
    {
        return core::MakeError("EntityInfoIni: missing [ENTITY_INFO]");
    }
    std::uint32_t maxCount = 0;
    if (const auto mIt = infoIt->second.find("maxentity"); mIt != infoIt->second.end())
    {
        (void)TryU32(mIt->second, maxCount);
    }

    std::vector<EntityInfoEntry> out;
    out.reserve(maxCount);
    for (std::uint32_t i = 0; i < maxCount; ++i)
    {
        const auto secIt = ini.find(std::format("entity{}", i));
        if (secIt == ini.end()) continue;
        const auto& kv = secIt->second;
        EntityInfoEntry e{};
        if (const auto it = kv.find("index"); it != kv.end()) (void)TryU32(it->second, e.index);
        if (const auto it = kv.find("entity"); it != kv.end()) e.entityPath = it->second;
        if (const auto it = kv.find("scalex"); it != kv.end()) (void)TryFloat(it->second, e.scale.x);
        if (const auto it = kv.find("scaley"); it != kv.end()) (void)TryFloat(it->second, e.scale.y);
        if (const auto it = kv.find("scalez"); it != kv.end()) (void)TryFloat(it->second, e.scale.z);
        if (const auto it = kv.find("rotx"); it != kv.end()) (void)TryFloat(it->second, e.rotationDeg.x);
        if (const auto it = kv.find("roty"); it != kv.end()) (void)TryFloat(it->second, e.rotationDeg.y);
        if (const auto it = kv.find("rotz"); it != kv.end()) (void)TryFloat(it->second, e.rotationDeg.z);
        if (const auto it = kv.find("absaxis"); it != kv.end())
        {
            std::uint32_t v = 1u;
            if (TryU32(it->second, v)) e.absAxis = (v != 0u);
        }
        if (!e.entityPath.empty() && !core::EqualsIgnoreCaseAscii(e.entityPath, "NULL"))
        {
            out.push_back(std::move(e));
        }
    }
    return out;
}

// Native MeshEffect script parser sub_913AC0 (RF_Online_415.bin.c:797978).
core::Result<std::vector<MeshEffectDescriptor>> ParseMeshEffectScript(std::span<const std::uint8_t> bytes)
{
    const std::vector<std::string> toks = TokenizeParenScript(bytes);
    std::vector<MeshEffectDescriptor> out;
    MeshEffectDescriptor cur{};
    bool hasCur = false;

    const auto readParenArgs = [&](std::size_t& idx) -> std::vector<std::string_view>
    {
        std::vector<std::string_view> args;
        if (idx + 1u < toks.size() && toks[idx + 1u] == "(")
        {
            idx += 2u;
            while (idx < toks.size() && toks[idx] != ")")
            {
                args.push_back(toks[idx]);
                ++idx;
            }
        }
        return args;
    };

    for (std::size_t i = 0; i < toks.size(); ++i)
    {
        const std::string& t = toks[i];
        if (core::EqualsIgnoreCaseAscii(t, "EFFECT"))
        {
            if (hasCur) out.push_back(std::move(cur));
            cur = MeshEffectDescriptor{};
            hasCur = true;
            if (i + 1u < toks.size() && toks[i + 1u] != "{")
            {
                cur.effectName = toks[++i];
            }
        }
        else if (!hasCur)
        {
            continue;
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETOBJECT"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.objectName = std::string(args[0]);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETTEXTUREPATH"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.texturePath = std::string(args[0]);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETTEXTURE1"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.texture1 = std::string(args[0]);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETTEXTURE2"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.texture2 = std::string(args[0]);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETTEXTUREENVEFF"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.envEffect = core::EqualsIgnoreCaseAscii(args[0], "TRUE");
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETTEXTUREWAVEFF1"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.wave1Mode = ParseWaveMode(args[0]);
            if (args.size() >= 2u) cur.wave1Enabled = core::EqualsIgnoreCaseAscii(args[1], "TRUE");
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETTEXTUREWAVEFF2"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.wave2Mode = ParseWaveMode(args[0]);
            if (args.size() >= 2u) cur.wave2Enabled = core::EqualsIgnoreCaseAscii(args[1], "TRUE");
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETBLENDFACTOR"))
        {
            const auto args = readParenArgs(i);
            if (args.size() >= 1u) (void)TryU32(args[0], cur.blendSrc);
            if (args.size() >= 2u) (void)TryU32(args[1], cur.blendDst);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETGLASSEFFECT"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.glassEffect = core::EqualsIgnoreCaseAscii(args[0], "TRUE");
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SWAPTEXTURE"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.swapTexture = core::EqualsIgnoreCaseAscii(args[0], "TRUE");
        }
        else if (core::EqualsIgnoreCaseAscii(t, "SETMAINTEXTUREALPHA"))
        {
            const auto args = readParenArgs(i);
            if (!args.empty()) cur.mainTextureAlpha = core::EqualsIgnoreCaseAscii(args[0], "TRUE");
        }
    }
    if (hasCur)
    {
        out.push_back(std::move(cur));
    }
    if (out.empty())
    {
        return core::MakeError("MeshEffect: no EFFECT descriptors parsed");
    }
    return out;
}

// Native binary EFFECTEXPORTDATA1 loader (sub_9137B0 c:797875, sub_915180 c:798969).
core::Result<std::vector<MeshEffectDescriptor>> ParseMeshEffectExportBinary(std::span<const std::uint8_t> bytes)
{
    constexpr std::string_view kMagic = "EFFECTEXPORTDATA1";
    if (bytes.size() < kMagic.size() + 4u || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0)
    {
        return core::MakeError("MeshEffectExport: invalid EFFECTEXPORTDATA1 header");
    }
    core::ByteReader reader(bytes.subspan(kMagic.size()));
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || count > 4096u)
    {
        return core::MakeError("MeshEffectExport: invalid descriptor count");
    }

    const auto readFixed = [&](std::size_t len) -> std::string
    {
        const std::span<const std::uint8_t> raw = reader.ReadBytes(len);
        if (raw.empty()) return {};
        const void* nul = std::memchr(raw.data(), 0, raw.size());
        const std::size_t n = nul ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(nul) - raw.data()) : len;
        return std::string(reinterpret_cast<const char*>(raw.data()), n);
    };

    std::vector<MeshEffectDescriptor> out;
    out.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        MeshEffectDescriptor d{};
        d.effectName = readFixed(32u);
        d.objectName = readFixed(32u);
        d.texture1 = readFixed(64u);
        d.texture2 = readFixed(64u);
        const std::uint8_t flags = reader.ReadOr<std::uint8_t>();
        d.wave1Mode = static_cast<MeshEffectWaveMode>(reader.ReadOr<std::uint8_t>());
        d.wave2Mode = static_cast<MeshEffectWaveMode>(reader.ReadOr<std::uint8_t>());
        (void)reader.ReadOr<std::uint8_t>(); // reserved
        d.blendSrc = reader.ReadOr<std::uint32_t>();
        d.blendDst = reader.ReadOr<std::uint32_t>();
        if (reader.Failed())
        {
            return core::MakeError("MeshEffectExport: truncated record");
        }
        d.envEffect = (flags & 0x01u) != 0u;
        d.glassEffect = (flags & 0x02u) != 0u;
        d.swapTexture = (flags & 0x04u) != 0u;
        d.mainTextureAlpha = (flags & 0x08u) != 0u;
        d.wave1Enabled = (flags & 0x10u) != 0u;
        d.wave2Enabled = (flags & 0x20u) != 0u;
        out.push_back(std::move(d));
    }
    return out;
}

// Native CEffectEntityMaterial script loader sub_778E10 / sub_778F50 (RF_Online_415.bin.c:570458, :570481).
core::Result<std::vector<EffectEntityMaterialLayer>> ParseEffectEntityMaterialScript(
    std::span<const std::uint8_t> bytes)
{
    const std::vector<std::string> toks = TokenizeParenScript(bytes);
    std::vector<EffectEntityMaterialLayer> out;
    bool inLayer = false;
    EffectEntityMaterialLayer cur{};

    for (std::size_t i = 0; i < toks.size(); ++i)
    {
        const std::string& t = toks[i];
        if (!inLayer)
        {
            if (core::EqualsIgnoreCaseAscii(t, "layer") && i + 1u < toks.size())
            {
                cur = EffectEntityMaterialLayer{};
                (void)TryU32(toks[++i], cur.layerIndex);
                inLayer = true;
            }
            continue;
        }
        if (t == "}")
        {
            out.push_back(std::move(cur));
            inLayer = false;
            continue;
        }
        if (t == "{") continue;
        if (core::EqualsIgnoreCaseAscii(t, "map_name") && i + 1u < toks.size())
        {
            cur.mapName = toks[++i];
        }
        else if (core::EqualsIgnoreCaseAscii(t, "uv_scroll_u") && i + 1u < toks.size())
        {
            (void)TryFloat(toks[++i], cur.uvScrollU);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "uv_scroll_v") && i + 1u < toks.size())
        {
            (void)TryFloat(toks[++i], cur.uvScrollV);
        }
        else if ((core::EqualsIgnoreCaseAscii(t, "uv_scale") || core::EqualsIgnoreCaseAscii(t, "uv_scale_start")) &&
                 i + 1u < toks.size())
        {
            (void)TryFloat(toks[++i], cur.uvScaleStart);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "uv_scale_end") && i + 1u < toks.size())
        {
            (void)TryFloat(toks[++i], cur.uvScaleEnd);
        }
        else if (core::EqualsIgnoreCaseAscii(t, "uv_scale_speed") && i + 1u < toks.size())
        {
            (void)TryFloat(toks[++i], cur.uvScaleSpeed);
        }
    }
    if (out.empty())
    {
        return core::MakeError("EffectEntityMaterial: no layer blocks parsed");
    }
    return out;
}

EffectEntityUvSample EvaluateEffectEntityMaterialUv(const EffectEntityMaterialLayer& layer, float elapsedSec) noexcept
{
    constexpr float kTwoPi = 6.28318530718f;
    EffectEntityUvSample s{};
    const float t = (std::isfinite(elapsedSec) && elapsedSec > 0.0f) ? elapsedSec : 0.0f;
    s.offsetU = std::fmod(t * layer.uvScrollU, 1.0f);
    s.offsetV = std::fmod(t * layer.uvScrollV, 1.0f);
    if (std::fabs(layer.uvScaleEnd - layer.uvScaleStart) > 1e-4f && std::fabs(layer.uvScaleSpeed) > 1e-4f)
    {
        const float wave = 0.5f - 0.5f * std::cos(t * layer.uvScaleSpeed * kTwoPi);
        s.scale = layer.uvScaleStart + (layer.uvScaleEnd - layer.uvScaleStart) * wave;
    }
    else
    {
        s.scale = layer.uvScaleStart;
    }
    return s;
}

// Native GradeEffect 4-slot .mst loader (sub_779E50, RF_Online_415.bin.c:570701; off_BBABEC[0..3], .asm:3495987):
// Loads Bgrade.mst, Agrade.mst, Cgrade.mst, Dgrade.mst in exact native slot order via sub_778E10 script parser.
core::Result<GradeEffectMaterialSet> LoadGradeEffectMaterials(const std::filesystem::path& assetRoot)
{
    GradeEffectMaterialSet set{};
    std::error_code ec;

    for (std::size_t i = 0; i < kGradeEffectCount; ++i)
    {
        GradeEffectMaterialSlot& slot = set.slots[i];
        slot.filePath = assetRoot / std::filesystem::path(kGradeEffectRelativePaths[i]);
        if (!std::filesystem::is_regular_file(slot.filePath, ec) || ec)
        {
            // Matches sub_778E10 (.c:570467): missing file leaves slot zeroed and continues loop.
            ec.clear();
            continue;
        }

        const auto bytes = core::ReadFile(slot.filePath);
        if (!bytes)
        {
            return core::MakeError(std::format("GradeEffect[{}]: failed to read '{}': {}", i,
                                               slot.filePath.generic_string(), bytes.GetError().message));
        }

        auto parsed = ParseEffectEntityMaterialScript(bytes.Value());
        if (!parsed)
        {
            return core::MakeError(std::format("GradeEffect[{}]: parse error in '{}': {}", i,
                                               slot.filePath.generic_string(), parsed.GetError().message));
        }

        slot.layers = std::move(parsed).TakeValue();
        slot.loaded = true;
        ++set.loadedCount;
    }

    return set;
}
} // namespace synaptix::assets
