#include "assets/MstMaterialParser.h"

#include "core/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

namespace synaptix::assets
{
namespace
{
std::vector<std::string_view> SplitLineTokens(std::string_view line)
{
    if (const std::size_t semi = line.find(';'); semi != std::string_view::npos)
    {
        line = line.substr(0, semi);
    }
    std::vector<std::string_view> tokens;
    std::size_t i = 0;
    while (i < line.size())
    {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n'))
        {
            ++i;
        }
        if (i >= line.size())
        {
            break;
        }
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' && line[i] != '\n')
        {
            ++i;
        }
        tokens.push_back(line.substr(start, i - start));
    }
    return tokens;
}

bool ParseInt32(std::string_view tok, std::int32_t& out) noexcept
{
    const char* begin = tok.data();
    const char* end = tok.data() + tok.size();
    const auto [ptr, ec] = std::from_chars(begin, end, out);
    return ec == std::errc{} && ptr == end;
}

bool ParseUint32(std::string_view tok, std::uint32_t& out) noexcept
{
    std::int64_t signedVal = 0;
    const char* begin = tok.data();
    const char* end = tok.data() + tok.size();
    const auto [ptr, ec] = std::from_chars(begin, end, signedVal);
    if (ec != std::errc{} || ptr != end || signedVal < 0)
    {
        return false;
    }
    out = static_cast<std::uint32_t>(signedVal);
    return true;
}

bool ParseFloat(std::string_view tok, float& out) noexcept
{
    const char* begin = tok.data();
    const char* end = tok.data() + tok.size();
    const auto [ptr, ec] = std::from_chars(begin, end, out);
    return ec == std::errc{} && ptr == end && std::isfinite(out);
}

std::uint8_t ParseClampedByte(std::string_view tok, std::uint8_t fallback) noexcept
{
    std::int32_t v = 0;
    if (!ParseInt32(tok, v))
    {
        return fallback;
    }
    return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
}

std::int16_t EncodeFixed88(float value) noexcept
{
    const float scaled = std::clamp(value * 256.0f, -32768.0f, 32767.0f);
    return static_cast<std::int16_t>(std::lround(scaled));
}

bool ParseBoolTrue(std::string_view tok) noexcept
{
    return core::EqualsIgnoreCaseAscii(tok, "TRUE") || tok == "1";
}

void FinalizeMstLayer(MstLayer& layer) noexcept
{
    // Native sub_8F1960 defaults alphaFlickerRange to 255 (start=0, end=255) when flicker is enabled without range.
    if ((layer.params.flags & kR3mLayerAniAlphaFlicker) != 0u && layer.params.alphaFlickerRange == 0u)
    {
        layer.params.alphaFlickerRange = 255u;
    }
}
} // namespace

core::Result<MstMainFile> ParseMainMaterialMst(std::span<const std::uint8_t> file)
{
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    MstMainFile result;

    bool sawHeader = false;
    bool inBlock = false;
    std::size_t expectedCount = 0;

    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos)
        {
            eol = text.size();
        }
        const std::vector<std::string_view> tokens = SplitLineTokens(text.substr(pos, eol - pos));
        pos = (eol < text.size()) ? (eol + 1u) : text.size();
        if (tokens.empty())
        {
            continue;
        }

        const std::string_view head = tokens[0];
        if (core::EqualsIgnoreCaseAscii(head, "*MATERIAL_NUM"))
        {
            sawHeader = true;
            std::uint32_t n = 0;
            if (tokens.size() >= 2u && ParseUint32(tokens[1], n))
            {
                expectedCount = n;
                result.materials.reserve(expectedCount);
            }
            continue;
        }
        if (head == "{")
        {
            inBlock = true;
            continue;
        }
        if (head == "}")
        {
            inBlock = false;
            continue;
        }
        if (inBlock)
        {
            if (tokens.size() >= 2u)
            {
                std::int32_t idx = static_cast<std::int32_t>(result.materials.size());
                (void)ParseInt32(tokens.back(), idx);
                std::string name;
                for (std::size_t t = 0; t + 1u < tokens.size(); ++t)
                {
                    if (t > 0u)
                    {
                        name.push_back(' ');
                    }
                    name.append(tokens[t]);
                }
                result.materials.push_back(MstIndexEntry{std::move(name), idx});
            }
            continue;
        }

        if (core::EqualsIgnoreCaseAscii(head, "*FOG_START") && tokens.size() >= 2u)
        {
            result.hasFog = ParseFloat(tokens[1], result.fogStart) || result.hasFog;
        }
        else if (core::EqualsIgnoreCaseAscii(head, "*FOG_END") && tokens.size() >= 2u)
        {
            result.hasFog = ParseFloat(tokens[1], result.fogEnd) || result.hasFog;
        }
        else if (core::EqualsIgnoreCaseAscii(head, "*FOG_COLOR") && tokens.size() >= 4u)
        {
            result.fogColor[0] = ParseClampedByte(tokens[1], 0u);
            result.fogColor[1] = ParseClampedByte(tokens[2], 0u);
            result.fogColor[2] = ParseClampedByte(tokens[3], 0u);
            result.hasFog = true;
        }
        else if (core::EqualsIgnoreCaseAscii(head, "*FOG_RANGE") && tokens.size() >= 2u)
        {
            result.fogRange = ParseBoolTrue(tokens[1]);
            result.hasFog = true;
        }
    }

    if (!sawHeader)
    {
        return core::MakeError("MST MainMaterial: missing *MATERIAL_NUM header");
    }
    return result;
}

core::Result<MstMaterialFile> ParseMaterialMst(std::span<const std::uint8_t> file)
{
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    MstMaterialFile mat;

    bool noCollision = false;
    bool water = false;
    bool inLayer = false;
    bool awaitingLayerBrace = false;
    std::size_t currentLayerIdx = 0;

    const auto ensureLayer = [&](std::uint32_t idx) -> std::size_t
    {
        for (std::size_t i = 0; i < mat.layers.size(); ++i)
        {
            if (mat.layers[i].layerIndex == idx)
            {
                return i;
            }
        }
        MstLayer layer{};
        layer.layerIndex = idx;
        layer.params.argb = 0xFFFFFFFFu;
        mat.layers.push_back(std::move(layer));
        return mat.layers.size() - 1u;
    };

    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos)
        {
            eol = text.size();
        }
        const std::vector<std::string_view> tokens = SplitLineTokens(text.substr(pos, eol - pos));
        pos = (eol < text.size()) ? (eol + 1u) : text.size();
        if (tokens.empty())
        {
            continue;
        }

        const std::string_view key = tokens[0];
        if (!inLayer)
        {
            if (core::EqualsIgnoreCaseAscii(key, "*MATERIAL_NUM"))
            {
                return core::MakeError("MST material: input is a MainMaterial.mst index, not a per-material script");
            }
            if (key == "{")
            {
                if (awaitingLayerBrace)
                {
                    inLayer = true;
                    awaitingLayerBrace = false;
                }
                continue;
            }
            if (core::EqualsIgnoreCaseAscii(key, "light_map") && tokens.size() >= 2u)
            {
                if (ParseBoolTrue(tokens[1]))
                {
                    mat.flags |= kMstFlagLightMap;
                }
            }
            else if (core::EqualsIgnoreCaseAscii(key, "sky_sun_light"))
            {
                mat.flags |= kMstFlagSkySunLight;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "sky_night"))
            {
                mat.flags |= kMstFlagSkyNight;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "sky_day"))
            {
                mat.flags |= kMstFlagSkyDay;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "sky_rotate_y"))
            {
                mat.flags |= kMstFlagSkyRotateY;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "texture_splatting"))
            {
                mat.flags |= kMstFlagTextureSplatting;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "detail_texture") && tokens.size() >= 2u)
            {
                mat.flags |= kMstFlagDetailTexture;
                mat.detailTextureName = std::string(tokens[1]);
            }
            else if (core::EqualsIgnoreCaseAscii(key, "detail_texture_scale") && tokens.size() >= 2u)
            {
                (void)ParseFloat(tokens[1], mat.detailScale);
            }
            else if (core::EqualsIgnoreCaseAscii(key, "no_collision"))
            {
                noCollision = true;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "water"))
            {
                water = true;
            }
            else if (core::EqualsIgnoreCaseAscii(key, "shader_object") && tokens.size() >= 2u)
            {
                (void)ParseUint32(tokens[1], mat.shaderObjectId);
            }
            else if (core::EqualsIgnoreCaseAscii(key, "light_object") && tokens.size() >= 2u)
            {
                (void)ParseUint32(tokens[1], mat.lightObjectId);
            }
            else if (core::EqualsIgnoreCaseAscii(key, "layer_num") && tokens.size() >= 2u)
            {
                std::uint32_t declared = 0;
                if (ParseUint32(tokens[1], declared) && declared <= 16u)
                {
                    mat.layers.reserve(declared);
                }
            }
            else if (core::EqualsIgnoreCaseAscii(key, "layer"))
            {
                std::uint32_t idx = static_cast<std::uint32_t>(mat.layers.size());
                if (tokens.size() >= 2u)
                {
                    (void)ParseUint32(tokens[1], idx);
                }
                currentLayerIdx = ensureLayer(idx);
                if (tokens.size() >= 3u && tokens[2] == "{")
                {
                    inLayer = true;
                    awaitingLayerBrace = false;
                }
                else
                {
                    awaitingLayerBrace = true;
                }
            }
            continue;
        }

        // Inside `layer N { ... }` (matches native sub_8F1960).
        if (key == "}")
        {
            FinalizeMstLayer(mat.layers[currentLayerIdx]);
            inLayer = false;
            continue;
        }

        MstLayer& layer = mat.layers[currentLayerIdx];
        R3mLayer& p = layer.params;
        float fVal = 0.0f;

        if (core::EqualsIgnoreCaseAscii(key, "type") && tokens.size() >= 2u)
        {
            std::uint32_t typeVal = 0;
            if (ParseUint32(tokens[1], typeVal))
            {
                p.alphaType = (p.alphaType & (kR3mAlphaZWrite | kR3mAlphaSort)) | typeVal;
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "map_name") && tokens.size() >= 2u)
        {
            layer.mapName = std::string(tokens[1]);
            for (std::size_t t = 2u; t + 1u < tokens.size(); ++t)
            {
                if (core::EqualsIgnoreCaseAscii(tokens[t], "org_file_day"))
                {
                    (void)ParseUint32(tokens[t + 1u], layer.orgFileDay);
                    break;
                }
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "alpha") && tokens.size() >= 2u)
        {
            const std::uint8_t a = ParseClampedByte(tokens[1], 255u);
            p.argb = (p.argb & 0x00FFFFFFu) | (static_cast<std::uint32_t>(a) << 24u);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "color") && tokens.size() >= 4u)
        {
            const std::uint8_t r = ParseClampedByte(tokens[1], 255u);
            const std::uint8_t g = ParseClampedByte(tokens[2], 255u);
            const std::uint8_t b = ParseClampedByte(tokens[3], 255u);
            p.argb = (p.argb & 0xFF000000u) | (static_cast<std::uint32_t>(r) << 16u) |
                     (static_cast<std::uint32_t>(g) << 8u) | static_cast<std::uint32_t>(b);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_scroll_u") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvScrollU;
            p.scrollU = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_scroll_v") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvScrollV;
            p.scrollV = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_rotate") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvRotate;
            p.rotate = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_scale") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvScale;
            p.scaleStart = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_scale_end") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvScale;
            p.scaleEnd = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_scale_speed") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvScale;
            p.scaleSpeed = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_lava") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvLava;
            p.lavaSpeed = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_lava_wave") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.lavaWave = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_metal_floor") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvMetalFloor;
            p.metal = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_metal_wall") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvMetalWall;
            p.metal = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "uv_env"))
        {
            p.flags |= kR3mLayerUvEnv;
        }
        else if ((core::EqualsIgnoreCaseAscii(key, "uv_gradient_alpha_u") ||
                  core::EqualsIgnoreCaseAscii(key, "-uv_gradient_alpha_u")) &&
                 tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvGradAlphaU;
            p.gradientAlpha = EncodeFixed88(key[0] == '-' ? -fVal : fVal);
        }
        else if ((core::EqualsIgnoreCaseAscii(key, "uv_gradient_alpha_v") ||
                  core::EqualsIgnoreCaseAscii(key, "-uv_gradient_alpha_v")) &&
                 tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerUvGradAlphaV;
            p.gradientAlpha = EncodeFixed88(key[0] == '-' ? -fVal : fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "ani_alpha_flicker") && tokens.size() >= 2u &&
                 ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerAniAlphaFlicker;
            p.alphaFlicker = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "ani_alpha_flicker_start") && tokens.size() >= 2u)
        {
            const std::uint8_t s = ParseClampedByte(tokens[1], 0u);
            p.alphaFlickerRange = static_cast<std::uint16_t>((static_cast<std::uint16_t>(s) << 8u) |
                                                             (p.alphaFlickerRange & 0x00FFu));
        }
        else if (core::EqualsIgnoreCaseAscii(key, "ani_alpha_flicker_end") && tokens.size() >= 2u)
        {
            const std::uint8_t e = ParseClampedByte(tokens[1], 255u);
            p.alphaFlickerRange = static_cast<std::uint16_t>((p.alphaFlickerRange & 0xFF00u) | e);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "ani_tex_frame") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.flags |= kR3mLayerAniTexFrame;
            p.aniTexFrame = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "ani_tex_speed") && tokens.size() >= 2u && ParseFloat(tokens[1], fVal))
        {
            p.aniTexSpeed = EncodeFixed88(fVal);
        }
        else if (core::EqualsIgnoreCaseAscii(key, "alpha_sort") && tokens.size() >= 2u && ParseBoolTrue(tokens[1]))
        {
            p.alphaType |= kR3mAlphaSort;
        }
        else if (core::EqualsIgnoreCaseAscii(key, "zwrite"))
        {
            if (tokens.size() < 2u || ParseBoolTrue(tokens[1]))
            {
                p.alphaType |= kR3mAlphaZWrite;
            }
            else
            {
                p.alphaType &= ~kR3mAlphaZWrite;
            }
        }
        else if (core::EqualsIgnoreCaseAscii(key, "tex_clamp"))
        {
            p.flags |= kR3mLayerTexClamp;
        }
        else if (core::EqualsIgnoreCaseAscii(key, "bump_env"))
        {
            p.flags |= kR3mLayerBumpEnv;
        }
        else if ((core::EqualsIgnoreCaseAscii(key, "specular_flikering_scale") ||
                  core::EqualsIgnoreCaseAscii(key, "specular_flickering_scale")) &&
                 tokens.size() >= 2u)
        {
            (void)ParseFloat(tokens[1], layer.specularFlickerScale);
        }
        else if ((core::EqualsIgnoreCaseAscii(key, "specular_flikering_speed") ||
                  core::EqualsIgnoreCaseAscii(key, "specular_flickering_speed")) &&
                 tokens.size() >= 2u)
        {
            (void)ParseFloat(tokens[1], layer.specularFlickerSpeed);
        }
    }

    if (inLayer && currentLayerIdx < mat.layers.size())
    {
        FinalizeMstLayer(mat.layers[currentLayerIdx]);
    }

    if (mat.layers.empty())
    {
        return core::MakeError("MST material: no layer definitions found");
    }

    if (noCollision)
    {
        mat.layers[0].params.flags |= kR3mLayerNoCollision;
    }
    if (water)
    {
        mat.layers[0].params.flags |= (kR3mLayerNoCollision | kR3mLayerWater);
    }
    return mat;
}
} // namespace synaptix::assets
