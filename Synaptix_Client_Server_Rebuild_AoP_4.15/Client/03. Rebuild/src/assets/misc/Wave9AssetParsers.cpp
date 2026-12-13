#include "assets/Wave9AssetParsers.h"

#include "core/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string_view>

namespace synaptix::assets
{
namespace
{
void AppendUtf8(std::string& out, std::uint32_t cp)
{
    if (cp < 0x80u)
    {
        out.push_back(static_cast<char>(cp));
    }
    else if (cp < 0x800u)
    {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    else if (cp < 0x10000u)
    {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool IsDigit(char c) noexcept
{
    return c >= '0' && c <= '9';
}

bool IsHexDigit(char c) noexcept
{
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool IsNumberChar(char c) noexcept
{
    return IsHexDigit(c) || c == 'x' || c == 'X' || c == '+' || c == '-' || c == '.';
}

bool ParseNumberToken(std::string_view raw, ScriptToken& tok) noexcept
{
    std::string_view s = raw;
    bool neg = false;
    if (!s.empty() && (s.front() == '-' || s.front() == '+'))
    {
        neg = (s.front() == '-');
        s.remove_prefix(1u);
    }
    if (s.empty())
    {
        return false;
    }

    // Hex integer: 0x... / 0X...
    if (s.size() > 2u && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
    {
        std::uint64_t uval = 0;
        const auto [ptr, ec] = std::from_chars(s.data() + 2u, s.data() + s.size(), uval, 16);
        if (ec == std::errc{} && ptr == s.data() + s.size())
        {
            tok.kind = ScriptTokenKind::Integer;
            tok.intValue = neg ? -static_cast<std::int64_t>(uval) : static_cast<std::int64_t>(uval);
            tok.floatValue = static_cast<double>(tok.intValue);
            return true;
        }
        return false;
    }

    const bool hasDot = (s.find('.') != std::string_view::npos);
    if (!hasDot)
    {
        std::int64_t ival = 0;
        const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), ival, 10);
        if (ec == std::errc{} && ptr == raw.data() + raw.size())
        {
            tok.kind = ScriptTokenKind::Integer;
            tok.intValue = ival;
            tok.floatValue = static_cast<double>(ival);
            return true;
        }
    }

    double fval = 0.0;
    const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), fval);
    if (ec == std::errc{} && ptr == raw.data() + raw.size() && std::isfinite(fval))
    {
        tok.kind = ScriptTokenKind::Float;
        tok.floatValue = fval;
        tok.intValue = static_cast<std::int64_t>(fval);
        return true;
    }
    return false;
}

bool ParseF32(std::string_view s, float& out) noexcept
{
    if (s.empty()) return false;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size() && std::isfinite(out);
}

bool ParseI32(std::string_view s, std::int32_t& out) noexcept
{
    if (s.empty()) return false;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

std::vector<std::string_view> SplitLineWs(std::string_view line)
{
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size())
    {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n'))
        {
            ++i;
        }
        if (i >= line.size()) break;
        if (line[i] == '"')
        {
            ++i;
            const std::size_t start = i;
            while (i < line.size() && line[i] != '"') ++i;
            out.push_back(line.substr(start, i - start));
            if (i < line.size()) ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' && line[i] != '\n')
        {
            ++i;
        }
        out.push_back(line.substr(start, i - start));
    }
    return out;
}
} // namespace

// Native UTF-16/ASCII script token lexer (sub_78D160, RF_Online_415.bin.c:578830).
core::Result<LexedScript> LexScriptTokens(std::span<const std::uint8_t> bytes)
{
    LexedScript result{};
    std::string decoded;
    std::string_view text;

    if (bytes.size() >= 2u && bytes[0] == 0xFFu && bytes[1] == 0xFEu)
    {
        result.hadUtf16LeBom = true;
        decoded.reserve(bytes.size() / 2u);
        for (std::size_t i = 2u; i + 1u < bytes.size(); i += 2u)
        {
            const std::uint16_t cu =
                static_cast<std::uint16_t>(bytes[i]) | (static_cast<std::uint16_t>(bytes[i + 1u]) << 8u);
            if (cu == 0u) break;
            AppendUtf8(decoded, cu);
        }
        text = decoded;
    }
    else if (bytes.size() >= 2u && bytes[0] == 0xFEu && bytes[1] == 0xFFu)
    {
        result.hadUtf16BeBom = true;
        decoded.reserve(bytes.size() / 2u);
        for (std::size_t i = 2u; i + 1u < bytes.size(); i += 2u)
        {
            const std::uint16_t cu =
                (static_cast<std::uint16_t>(bytes[i]) << 8u) | static_cast<std::uint16_t>(bytes[i + 1u]);
            if (cu == 0u) break;
            AppendUtf8(decoded, cu);
        }
        text = decoded;
    }
    else if (bytes.size() >= 3u && bytes[0] == 0xEFu && bytes[1] == 0xBBu && bytes[2] == 0xBFu)
    {
        result.hadUtf8Bom = true;
        text = std::string_view(reinterpret_cast<const char*>(bytes.data() + 3u), bytes.size() - 3u);
    }
    else
    {
        text = std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    std::uint32_t line = 1u;
    std::uint32_t col = 1u;
    std::size_t i = 0;

    while (i < text.size())
    {
        const unsigned char uc = static_cast<unsigned char>(text[i]);
        const char ch = text[i];

        if (ch == '\n')
        {
            ++line;
            col = 1u;
            ++i;
            continue;
        }
        if (uc <= 32u || ch == ',')
        {
            ++col;
            ++i;
            continue;
        }

        // Single-line comment `// ...` (sub_78D160 state 4096 -> 0x2000).
        if (ch == '/' && i + 1u < text.size() && text[i + 1u] == '/')
        {
            i += 2u;
            col += 2u;
            while (i < text.size() && text[i] != '\n' && text[i] != '\0')
            {
                ++i;
                ++col;
            }
            continue;
        }

        const std::uint32_t tokLine = line;
        const std::uint32_t tokCol = col;

        // Quoted string `"..."` (sub_78D160 state 16 -> 32 -> 64).
        if (ch == '"')
        {
            ++i;
            ++col;
            const std::size_t start = i;
            while (i < text.size() && text[i] != '"')
            {
                if (text[i] == '\n')
                {
                    ++line;
                    col = 1u;
                }
                else
                {
                    ++col;
                }
                ++i;
            }
            if (i >= text.size())
            {
                return core::MakeError(
                    std::format("ScriptLexer: unterminated quoted string at line {}:{}", tokLine, tokCol));
            }
            ScriptToken tok{};
            tok.kind = ScriptTokenKind::QuotedString;
            tok.text.assign(text.substr(start, i - start));
            tok.line = tokLine;
            tok.column = tokCol;
            result.tokens.push_back(std::move(tok));
            ++i; // consume closing '"'
            ++col;
            continue;
        }

        // Numeric literal starting with digit or +/- (sub_78D160 state 256 -> 512 -> 1024).
        if (IsDigit(ch) || ((ch == '+' || ch == '-') && i + 1u < text.size() &&
                            (IsDigit(text[i + 1u]) || text[i + 1u] == '.')))
        {
            const std::size_t start = i;
            ++i;
            ++col;
            while (i < text.size() && IsNumberChar(text[i]))
            {
                ++i;
                ++col;
            }
            const std::string_view raw = text.substr(start, i - start);
            ScriptToken tok{};
            tok.text.assign(raw);
            tok.line = tokLine;
            tok.column = tokCol;
            if (!ParseNumberToken(raw, tok))
            {
                tok.kind = ScriptTokenKind::Identifier;
            }
            result.tokens.push_back(std::move(tok));
            continue;
        }

        // Identifier / keyword token (stops at whitespace <= 32 or ',').
        const std::size_t start = i;
        while (i < text.size())
        {
            const unsigned char u = static_cast<unsigned char>(text[i]);
            if (u <= 32u || text[i] == ',' || text[i] == '"')
            {
                break;
            }
            if (text[i] == '/' && i + 1u < text.size() && text[i + 1u] == '/')
            {
                break;
            }
            ++i;
            ++col;
        }
        ScriptToken tok{};
        tok.kind = ScriptTokenKind::Identifier;
        tok.text.assign(text.substr(start, i - start));
        tok.line = tokLine;
        tok.column = tokCol;
        result.tokens.push_back(std::move(tok));
    }

    return result;
}

// Native CPlanetLevel .ASE *GEOMOBJECT parser (sub_8F8A50, RF_Online_415.bin.c:778039).
core::Result<AseMeshFile> ParsePlanetAseMesh(std::span<const std::uint8_t> bytes)
{
    if (bytes.empty())
    {
        return core::MakeError("ASE: empty file");
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    AseMeshFile out{};

    bool inGeom = false;
    AseGeomObject current{};
    bool hasBounds = false;

    const auto finishGeom = [&]()
    {
        if (!inGeom) return;
        if (!hasBounds)
        {
            current.boundsMin = {};
            current.boundsMax = {};
        }
        out.objects.push_back(std::move(current));
        current = AseGeomObject{};
        hasBounds = false;
        inGeom = false;
    };

    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos) eol = text.size();
        const std::vector<std::string_view> toks = SplitLineWs(text.substr(pos, eol - pos));
        pos = (eol < text.size()) ? (eol + 1u) : text.size();
        if (toks.empty()) continue;

        const std::string_view key = toks[0];
        if (core::EqualsIgnoreCaseAscii(key, "*GEOMOBJECT"))
        {
            finishGeom();
            inGeom = true;
            continue;
        }
        if (!inGeom) continue;

        if (core::EqualsIgnoreCaseAscii(key, "*NODE_NAME") && toks.size() >= 2u && current.nodeName.empty())
        {
            current.nodeName = std::string(toks[1]);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "*TM_POS") && toks.size() >= 4u)
        {
            (void)ParseF32(toks[1], current.tmPos.x);
            (void)ParseF32(toks[2], current.tmPos.y);
            (void)ParseF32(toks[3], current.tmPos.z);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "*MESH_NUMVERTEX") && toks.size() >= 2u)
        {
            std::int32_t n = 0;
            if (ParseI32(toks[1], n) && n > 0 && n <= 65535)
            {
                current.vertices.reserve(static_cast<std::size_t>(n));
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "*MESH_NUMFACES") && toks.size() >= 2u)
        {
            std::int32_t n = 0;
            if (ParseI32(toks[1], n) && n > 0 && n <= 200000)
            {
                current.indices.reserve(static_cast<std::size_t>(n) * 3u);
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "*MESH_VERTEX") && toks.size() >= 5u)
        {
            core::Vec3 v{};
            if (ParseF32(toks[2], v.x) && ParseF32(toks[3], v.y) && ParseF32(toks[4], v.z))
            {
                if (!hasBounds)
                {
                    current.boundsMin = v;
                    current.boundsMax = v;
                    hasBounds = true;
                }
                else
                {
                    current.boundsMin.x = (std::min)(current.boundsMin.x, v.x);
                    current.boundsMin.y = (std::min)(current.boundsMin.y, v.y);
                    current.boundsMin.z = (std::min)(current.boundsMin.z, v.z);
                    current.boundsMax.x = (std::max)(current.boundsMax.x, v.x);
                    current.boundsMax.y = (std::max)(current.boundsMax.y, v.y);
                    current.boundsMax.z = (std::max)(current.boundsMax.z, v.z);
                }
                current.vertices.push_back(v);
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "*MESH_TVERT") && toks.size() >= 4u)
        {
            float u = 0.0f;
            float v = 0.0f;
            if (ParseF32(toks[2], u) && ParseF32(toks[3], v))
            {
                current.tverts.push_back({u, v});
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "*MESH_FACE") && toks.size() >= 8u)
        {
            // Native sub_8F8A50 reads `A: <aIdx> B: <bIdx> C: <cIdx>` and emits (A, C, B) for D3D LH winding.
            std::int32_t a = -1;
            std::int32_t b = -1;
            std::int32_t c = -1;
            for (std::size_t t = 1u; t + 1u < toks.size(); ++t)
            {
                if (core::EqualsIgnoreCaseAscii(toks[t], "A:"))
                {
                    (void)ParseI32(toks[t + 1u], a);
                }
                else if (core::EqualsIgnoreCaseAscii(toks[t], "B:"))
                {
                    (void)ParseI32(toks[t + 1u], b);
                }
                else if (core::EqualsIgnoreCaseAscii(toks[t], "C:"))
                {
                    (void)ParseI32(toks[t + 1u], c);
                }
            }
            if (a >= 0 && b >= 0 && c >= 0)
            {
                current.indices.push_back(static_cast<std::uint16_t>(a));
                current.indices.push_back(static_cast<std::uint16_t>(c));
                current.indices.push_back(static_cast<std::uint16_t>(b));
            }
        }
    }
    finishGeom();

    if (out.objects.empty())
    {
        return core::MakeError("ASE: no *GEOMOBJECT sections found");
    }
    for (std::size_t oi = 0; oi < out.objects.size(); ++oi)
    {
        const AseGeomObject& obj = out.objects[oi];
        for (const std::uint16_t idx : obj.indices)
        {
            if (static_cast<std::size_t>(idx) >= obj.vertices.size())
            {
                return core::MakeError(
                    std::format("ASE: object {} index {} >= vertex count {}", oi, idx, obj.vertices.size()));
            }
        }
    }
    return out;
}

// Native effect/camera control script parser (sub_7750A0, RF_Online_415.bin.c:569391).
core::Result<EffectCameraControlScript> ParseEffectCameraControlScript(std::span<const std::uint8_t> bytes)
{
    auto lexed = LexScriptTokens(bytes);
    if (!lexed)
    {
        return lexed.GetError();
    }
    EffectCameraControlScript out{};
    const auto& toks = lexed.Value().tokens;
    for (std::size_t i = 0; i < toks.size(); ++i)
    {
        const std::string& k = toks[i].text;
        if (core::EqualsIgnoreCaseAscii(k, "%fov") && i + 1u < toks.size())
        {
            out.fov = static_cast<float>(toks[++i].floatValue);
            out.hasFov = true;
        }
        else if (core::EqualsIgnoreCaseAscii(k, "%change_rgb") && i + 3u < toks.size())
        {
            out.changeRgb = {
                static_cast<float>(toks[i + 1u].floatValue),
                static_cast<float>(toks[i + 2u].floatValue),
                static_cast<float>(toks[i + 3u].floatValue),
            };
            out.hasChangeRgb = true;
            i += 3u;
        }
        else if (core::EqualsIgnoreCaseAscii(k, "%max_cam_dist") && i + 1u < toks.size())
        {
            out.maxCamDist = static_cast<float>(toks[++i].floatValue);
            out.hasMaxCamDist = true;
        }
        else if (core::EqualsIgnoreCaseAscii(k, "%time") && i + 1u < toks.size())
        {
            out.time = static_cast<float>(toks[++i].floatValue);
            out.hasTime = true;
        }
        else if (core::EqualsIgnoreCaseAscii(k, "%real_time") && i + 1u < toks.size())
        {
            out.realTime = static_cast<float>(toks[++i].floatValue);
            out.hasRealTime = true;
        }
        else if (core::EqualsIgnoreCaseAscii(k, "%floor_dist") && i + 1u < toks.size())
        {
            out.floorDist = static_cast<float>(toks[++i].floatValue);
            out.hasFloorDist = true;
        }
    }
    return out;
}

// Native 6-float pair deduplication & index remapping (sub_907270, RF_Online_415.bin.c:788825).
DeduplicatedVertexPairs DeduplicateVertexPairs6F(std::span<const VertexPair6F> rawVertices, float epsilon)
{
    DeduplicatedVertexPairs out{};
    out.remappedIndices.reserve(rawVertices.size());
    out.uniqueVertices.reserve(rawVertices.size());

    const float eps = (std::isfinite(epsilon) && epsilon >= 0.0f) ? epsilon : 1e-5f;
    for (const VertexPair6F& cand : rawVertices)
    {
        std::size_t matchIdx = out.uniqueVertices.size();
        for (std::size_t u = 0; u < out.uniqueVertices.size(); ++u)
        {
            bool eq = true;
            for (std::size_t k = 0; k < 6u; ++k)
            {
                if (std::fabs(out.uniqueVertices[u].values[k] - cand.values[k]) > eps)
                {
                    eq = false;
                    break;
                }
            }
            if (eq)
            {
                matchIdx = u;
                break;
            }
        }
        if (matchIdx == out.uniqueVertices.size())
        {
            out.uniqueVertices.push_back(cand);
        }
        out.remappedIndices.push_back(static_cast<std::uint32_t>(matchIdx));
    }
    return out;
}

// Native PlanetWar sector asset path resolver (sub_8FC6D0, RF_Online_415.bin.c:781446).
PlanetSectorPaths ResolvePlanetSectorPaths(const std::filesystem::path& assetRoot, std::string_view planetGroup,
                                           std::string_view zoneName, std::string_view sectorName)
{
    const std::filesystem::path sectorDir =
        assetRoot / "planetwar" / std::string(planetGroup) / std::string(zoneName) / std::string(sectorName);
    PlanetSectorPaths paths{};
    paths.bspPath = sectorDir / (std::string(sectorName) + ".bsp");
    paths.asePath = sectorDir / (std::string(sectorName) + ".ASE");
    paths.mainMaterialMstPath = sectorDir / "Tex" / "MainMaterial.mst";
    return paths;
}
} // namespace synaptix::assets
