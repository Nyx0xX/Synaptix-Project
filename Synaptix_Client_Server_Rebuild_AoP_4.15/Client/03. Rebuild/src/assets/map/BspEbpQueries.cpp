#include "assets/MapFiles.h"
#include "assets/Wave8AssetParity.h"

#include <algorithm>
#include <cmath>

namespace synaptix::assets
{
BspLeafLightingInfo QueryBspLeafLighting(const BspFile& bsp, std::int32_t leafIndex)
{
    BspLeafLightingInfo info{};
    if (leafIndex < 0 || static_cast<std::size_t>(leafIndex) >= bsp.leaves.size())
    {
        return info;
    }
    const BspLeaf& leaf = bsp.leaves[static_cast<std::size_t>(leafIndex)];
    info.leafIndex = leafIndex;
    info.leafType = leaf.type;

    double sumR = 0.0;
    double sumG = 0.0;
    double sumB = 0.0;
    std::size_t colorSamples = 0;

    const std::size_t mgStart = leaf.matGroupStartId;
    const std::size_t mgEnd = (std::min)(mgStart + static_cast<std::size_t>(leaf.matGroupNum),
                                         bsp.matListInLeaf.size());
    for (std::size_t i = mgStart; i < mgEnd; ++i)
    {
        const std::uint16_t mgId = bsp.matListInLeaf[i];
        if (static_cast<std::size_t>(mgId) >= bsp.matGroups.size())
        {
            continue;
        }
        const BspMatGroup& mg = bsp.matGroups[mgId];
        if (mg.lgtId >= 0)
        {
            info.lightmapIds.push_back(mg.lgtId);
        }
        if (bsp.vertexColors.empty())
        {
            continue;
        }
        const std::size_t faceStart = mg.faceStartId;
        const std::size_t faceEnd = (std::min)(faceStart + static_cast<std::size_t>(mg.faceNum), bsp.faceIds.size());
        for (std::size_t f = faceStart; f < faceEnd; ++f)
        {
            const std::uint32_t faceId = bsp.faceIds[f];
            if (faceId >= bsp.faces.size())
            {
                continue;
            }
            const BspFace& face = bsp.faces[faceId];
            const std::size_t vStart = face.vertexStartId;
            const std::size_t vEnd = (std::min)(vStart + static_cast<std::size_t>(face.vertexCount),
                                                bsp.vertexIds.size());
            for (std::size_t vi = vStart; vi < vEnd; ++vi)
            {
                const std::uint32_t vertId = bsp.vertexIds[vi];
                if (vertId >= bsp.vertexColors.size())
                {
                    continue;
                }
                const std::uint32_t argb = bsp.vertexColors[vertId];
                sumR += static_cast<double>((argb >> 16u) & 0xFFu) / 255.0;
                sumG += static_cast<double>((argb >> 8u) & 0xFFu) / 255.0;
                sumB += static_cast<double>(argb & 0xFFu) / 255.0;
                ++colorSamples;
            }
        }
    }

    std::sort(info.lightmapIds.begin(), info.lightmapIds.end());
    info.lightmapIds.erase(std::unique(info.lightmapIds.begin(), info.lightmapIds.end()), info.lightmapIds.end());
    info.sampledVertexCount = colorSamples;
    if (colorSamples > 0u)
    {
        const double inv = 1.0 / static_cast<double>(colorSamples);
        info.averageVertexAmbient = {
            static_cast<float>(sumR * inv),
            static_cast<float>(sumG * inv),
            static_cast<float>(sumB * inv),
        };
    }
    return info;
}

BspLeafLightingInfo QueryBspLightingAtPoint(const BspFile& bsp, const core::Vec3& worldPos)
{
    return QueryBspLeafLighting(bsp, FindBspLeaf(bsp, worldPos));
}

namespace
{
bool PointInTriangleXZ(float px, float pz, const core::Vec3& a, const core::Vec3& b, const core::Vec3& c,
                       float& outY) noexcept
{
    const float v0x = c.x - a.x;
    const float v0z = c.z - a.z;
    const float v1x = b.x - a.x;
    const float v1z = b.z - a.z;
    const float v2x = px - a.x;
    const float v2z = pz - a.z;

    const float denom = v0x * v1z - v0z * v1x;
    if (std::fabs(denom) <= 1e-6f)
    {
        return false;
    }
    const float invDenom = 1.0f / denom;
    const float u = (v2x * v1z - v2z * v1x) * invDenom;
    const float v = (v0x * v2z - v0z * v2x) * invDenom;
    if (u < -1e-4f || v < -1e-4f || (u + v) > 1.0001f)
    {
        return false;
    }
    const float w = 1.0f - u - v;
    outY = w * a.y + v * b.y + u * c.y;
    return true;
}

void PopulateMaterialMetadata(SurfaceMaterialHit& hit, const R3mFile* r3m, const R3tFile* r3t) noexcept
{
    if (r3m == nullptr || hit.materialId < 0 || static_cast<std::size_t>(hit.materialId) >= r3m->materials.size())
    {
        return;
    }
    const R3mMaterial& mat = r3m->materials[static_cast<std::size_t>(hit.materialId)];
    hit.materialName = mat.name;
    if (!mat.layers.empty())
    {
        const R3mLayer& l0 = mat.layers[0];
        hit.layerFlags = l0.flags;
        hit.isWater = (l0.flags & kR3mLayerWater) != 0u;
        hit.isNoCollision = (l0.flags & kR3mLayerNoCollision) != 0u;
        if (r3t != nullptr && l0.surface >= 1 && static_cast<std::size_t>(l0.surface) <= r3t->entries.size())
        {
            hit.textureName = r3t->entries[static_cast<std::size_t>(l0.surface - 1)].name;
        }
    }
}
} // namespace

SurfaceMaterialHit QuerySurfaceMaterialAtPoint(const BspFile& bsp, const R3mFile* r3m, const R3tFile* r3t,
                                               const core::Vec3& worldPos, float maxStepUp) noexcept
{
    SurfaceMaterialHit out{};
    out.leafIndex = FindBspLeaf(bsp, worldPos);
    if (bsp.matGroups.empty())
    {
        return out;
    }

    const float ceilingY = worldPos.y + (std::max)(0.0f, maxStepUp);
    bool haveBelow = false;
    float bestBelowY = -1.0e30f;
    bool haveAny = false;
    float bestAbsDy = 1.0e30f;
    float bestAnyY = 0.0f;
    std::uint16_t bestMgIdx = 0;

    const auto testMatGroup = [&](std::uint16_t mgId)
    {
        if (static_cast<std::size_t>(mgId) >= bsp.matGroups.size())
        {
            return;
        }
        const BspMatGroup& mg = bsp.matGroups[mgId];
        if (mg.mtlId < 0 || bsp.fVertices.empty())
        {
            return;
        }
        const float minX = static_cast<float>((std::min)(mg.bbMin[0], mg.bbMax[0])) - 1.0f;
        const float maxX = static_cast<float>((std::max)(mg.bbMin[0], mg.bbMax[0])) + 1.0f;
        const float minZ = static_cast<float>((std::min)(mg.bbMin[2], mg.bbMax[2])) - 1.0f;
        const float maxZ = static_cast<float>((std::max)(mg.bbMin[2], mg.bbMax[2])) + 1.0f;
        if (worldPos.x < minX || worldPos.x > maxX || worldPos.z < minZ || worldPos.z > maxZ)
        {
            return;
        }

        const std::size_t faceStart = mg.faceStartId;
        const std::size_t faceEnd = (std::min)(faceStart + static_cast<std::size_t>(mg.faceNum), bsp.faceIds.size());
        for (std::size_t f = faceStart; f < faceEnd; ++f)
        {
            const std::uint32_t faceId = bsp.faceIds[f];
            if (faceId >= bsp.faces.size())
            {
                continue;
            }
            const BspFace& face = bsp.faces[faceId];
            if (face.vertexCount < 3u)
            {
                continue;
            }
            const std::size_t vStart = face.vertexStartId;
            if (vStart + static_cast<std::size_t>(face.vertexCount) > bsp.vertexIds.size())
            {
                continue;
            }
            const std::uint32_t idx0 = bsp.vertexIds[vStart];
            if (idx0 >= bsp.fVertices.size())
            {
                continue;
            }
            const core::Vec3& v0 = bsp.fVertices[idx0];
            for (std::uint16_t k = 1u; k + 1u < face.vertexCount; ++k)
            {
                const std::uint32_t idx1 = bsp.vertexIds[vStart + k];
                const std::uint32_t idx2 = bsp.vertexIds[vStart + k + 1u];
                if (idx1 >= bsp.fVertices.size() || idx2 >= bsp.fVertices.size())
                {
                    continue;
                }
                float hitY = 0.0f;
                if (!PointInTriangleXZ(worldPos.x, worldPos.z, v0, bsp.fVertices[idx1], bsp.fVertices[idx2], hitY))
                {
                    continue;
                }
                if (hitY <= ceilingY)
                {
                    if (!haveBelow || hitY > bestBelowY)
                    {
                        haveBelow = true;
                        bestBelowY = hitY;
                        bestMgIdx = mgId;
                    }
                }
                else if (!haveBelow)
                {
                    const float absDy = std::fabs(hitY - worldPos.y);
                    if (!haveAny || absDy < bestAbsDy)
                    {
                        haveAny = true;
                        bestAbsDy = absDy;
                        bestAnyY = hitY;
                        bestMgIdx = mgId;
                    }
                }
            }
        }
    };

    if (out.leafIndex > 0 && static_cast<std::size_t>(out.leafIndex) < bsp.leaves.size())
    {
        const BspLeaf& leaf = bsp.leaves[static_cast<std::size_t>(out.leafIndex)];
        const std::size_t mgStart = leaf.matGroupStartId;
        const std::size_t mgEnd = (std::min)(mgStart + static_cast<std::size_t>(leaf.matGroupNum),
                                             bsp.matListInLeaf.size());
        for (std::size_t i = mgStart; i < mgEnd; ++i)
        {
            testMatGroup(bsp.matListInLeaf[i]);
        }
    }

    if (!haveBelow && !haveAny)
    {
        for (std::size_t mgId = 0; mgId < bsp.matGroups.size(); ++mgId)
        {
            testMatGroup(static_cast<std::uint16_t>(mgId));
        }
    }

    if (haveBelow || haveAny)
    {
        out.found = true;
        out.matGroupIndex = bestMgIdx;
        out.materialId = bsp.matGroups[bestMgIdx].mtlId;
        out.surfaceY = haveBelow ? bestBelowY : bestAnyY;
        PopulateMaterialMetadata(out, r3m, r3t);
        return out;
    }

    // Fallback to the containing leaf's first valid material group when XZ misses every polygon.
    if (out.leafIndex > 0 && static_cast<std::size_t>(out.leafIndex) < bsp.leaves.size())
    {
        const BspLeaf& leaf = bsp.leaves[static_cast<std::size_t>(out.leafIndex)];
        const std::size_t mgStart = leaf.matGroupStartId;
        const std::size_t mgEnd = (std::min)(mgStart + static_cast<std::size_t>(leaf.matGroupNum),
                                             bsp.matListInLeaf.size());
        for (std::size_t i = mgStart; i < mgEnd; ++i)
        {
            const std::uint16_t mgId = bsp.matListInLeaf[i];
            if (static_cast<std::size_t>(mgId) < bsp.matGroups.size() && bsp.matGroups[mgId].mtlId >= 0)
            {
                out.found = true;
                out.matGroupIndex = mgId;
                out.materialId = bsp.matGroups[mgId].mtlId;
                out.surfaceY = worldPos.y;
                PopulateMaterialMetadata(out, r3m, r3t);
                return out;
            }
        }
    }

    return out;
}

// Native EBP entity distance fade (sub_8E3720, RF_Online_415.bin.c:764650-764758).
float EvaluateEbpEntityFadeAlpha(const EbpEntityDef& def, float distance, float distanceScale) noexcept
{
    const float safeScale = (std::isfinite(distanceScale) && distanceScale > 0.0f) ? distanceScale : 1.0f;
    const float fadeEnd = def.fadeEnd * safeScale;
    const float fadeStart = def.fadeStart;
    if (fadeEnd <= 0.0f)
    {
        return 1.0f;
    }
    if (distance > fadeEnd)
    {
        return 0.0f;
    }
    if (fadeEnd <= fadeStart + 1e-5f || distance <= fadeStart)
    {
        return 1.0f;
    }
    return std::clamp(1.0f - (distance - fadeStart) / (fadeEnd - fadeStart), 0.0f, 1.0f);
}

void QueryEbpLeafEntities(const EbpFile& ebp, std::int32_t leafIndex, const core::Vec3& camPos,
                          std::vector<EbpEntityFadeSample>& outEntities, float distanceScale)
{
    outEntities.clear();
    if (leafIndex <= 0 || static_cast<std::size_t>(leafIndex) >= ebp.leafEntities.size())
    {
        return;
    }
    const EbpLeafSpan& span = ebp.leafEntities[static_cast<std::size_t>(leafIndex)];
    const std::size_t start = span.startId;
    const std::size_t end = (std::min)(start + static_cast<std::size_t>(span.count), ebp.entityIds.size());
    outEntities.reserve(end - start);

    for (std::size_t i = start; i < end; ++i)
    {
        const std::uint16_t placementIdx = ebp.entityIds[i];
        if (static_cast<std::size_t>(placementIdx) >= ebp.placements.size())
        {
            continue;
        }
        const EbpEntityPlacement& pl = ebp.placements[placementIdx];
        if (static_cast<std::size_t>(pl.entityDefId) >= ebp.entityDefs.size())
        {
            continue;
        }
        const EbpEntityDef& def = ebp.entityDefs[pl.entityDefId];
        const float dx = camPos.x - pl.pos[0];
        const float dy = camPos.y - pl.pos[1];
        const float dz = camPos.z - pl.pos[2];
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float alpha = EvaluateEbpEntityFadeAlpha(def, dist, distanceScale);
        if (alpha <= 0.0f)
        {
            continue;
        }
        EbpEntityFadeSample sample{};
        sample.placementIndex = placementIdx;
        sample.entityDefId = pl.entityDefId;
        sample.distance = dist;
        sample.alpha = alpha;
        sample.isParticle = (def.isParticle != 0u);
        outEntities.push_back(sample);
    }
    std::sort(outEntities.begin(), outEntities.end(),
              [](const EbpEntityFadeSample& a, const EbpEntityFadeSample& b) { return a.distance < b.distance; });
}

float EvaluateEbpSoundAttenuation(const EbpSoundPlacement& sound, const core::Vec3& listenerPos,
                                  float* outDistance) noexcept
{
    const float dx = listenerPos.x - sound.pos[0];
    const float dy = listenerPos.y - sound.pos[1];
    const float dz = listenerPos.z - sound.pos[2];
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (outDistance != nullptr)
    {
        *outDistance = dist;
    }

    if ((sound.flag & kEbpSoundVolumeBox) != 0u && sound.boxScale[0] > 0.0f && sound.boxScale[1] > 0.0f &&
        sound.boxScale[2] > 0.0f)
    {
        const float cy = std::cos(-sound.boxRotY);
        const float sy = std::sin(-sound.boxRotY);
        const float rx = dx * cy - dz * sy;
        const float rz = dx * sy + dz * cy;
        const float cx = std::cos(-sound.boxRotX);
        const float sx = std::sin(-sound.boxRotX);
        const float ly = dy * cx - rz * sx;
        const float lz = dy * sx + rz * cx;

        const float nx = std::fabs(rx) / sound.boxScale[0];
        const float ny = std::fabs(ly) / sound.boxScale[1];
        const float nz = std::fabs(lz) / sound.boxScale[2];
        const float normMax = (std::max)(nx, (std::max)(ny, nz));
        if (normMax >= 1.0f)
        {
            return 0.0f;
        }
        const float innerRatio = std::clamp(sound.boxAttn, 0.0f, 1.0f);
        if (normMax <= innerRatio || innerRatio >= 1.0f - 1e-5f)
        {
            return 1.0f;
        }
        return std::clamp(1.0f - (normMax - innerRatio) / (1.0f - innerRatio), 0.0f, 1.0f);
    }

    const float innerR = (std::max)(0.0f, sound.scale);
    const float outerR = (std::max)(innerR, sound.attn);
    if (outerR <= 1e-5f || dist >= outerR)
    {
        return 0.0f;
    }
    if (dist <= innerR || outerR <= innerR + 1e-5f)
    {
        return 1.0f;
    }
    return std::clamp(1.0f - (dist - innerR) / (outerR - innerR), 0.0f, 1.0f);
}

void QueryEbpSoundVolumesAtPoint(const EbpFile& ebp, std::int32_t leafIndex, const core::Vec3& listenerPos,
                                 std::vector<EbpSoundVolumeSample>& outSounds)
{
    outSounds.clear();
    const auto pushPlacement = [&](std::uint16_t placementIdx)
    {
        if (static_cast<std::size_t>(placementIdx) >= ebp.soundPlacements.size())
        {
            return;
        }
        const EbpSoundPlacement& sp = ebp.soundPlacements[placementIdx];
        float dist = 0.0f;
        const float atten = EvaluateEbpSoundAttenuation(sp, listenerPos, &dist);
        if (atten <= 0.0f)
        {
            return;
        }
        EbpSoundVolumeSample sample{};
        sample.placementIndex = placementIdx;
        sample.soundDefId = sp.soundDefId;
        if (static_cast<std::size_t>(sp.soundDefId) < ebp.soundNames.size())
        {
            sample.soundName = ebp.soundNames[sp.soundDefId];
        }
        sample.flag = sp.flag;
        sample.eventTime = sp.eventTime;
        sample.distance = dist;
        sample.attenuation = atten;
        outSounds.push_back(sample);
    };

    if (leafIndex > 0 && static_cast<std::size_t>(leafIndex) < ebp.leafSoundEntities.size())
    {
        const EbpSoundLeafSpan& span = ebp.leafSoundEntities[static_cast<std::size_t>(leafIndex)];
        const std::size_t start = span.startId;
        const std::size_t end = (std::min)(start + static_cast<std::size_t>(span.count), ebp.soundEntityIds.size());
        for (std::size_t i = start; i < end; ++i)
        {
            pushPlacement(ebp.soundEntityIds[i]);
        }
    }
    else
    {
        for (std::size_t i = 0; i < ebp.soundPlacements.size(); ++i)
        {
            pushPlacement(static_cast<std::uint16_t>(i));
        }
    }

    std::sort(outSounds.begin(), outSounds.end(),
              [](const EbpSoundVolumeSample& a, const EbpSoundVolumeSample& b)
              { return a.attenuation > b.attenuation; });
}

// Native sub_8A0EF0 / sub_8E1DB0 ground-light bake curve: `floor(channel * 0.65 + 25.5)`.
std::uint32_t BakeEntityGroundLightArgb(std::uint32_t rawRgb) noexcept
{
    const auto bake = [](std::uint32_t ch) noexcept -> std::uint32_t
    {
        const double v = static_cast<double>(ch & 0xFFu) * 0.65 + 25.5;
        return static_cast<std::uint32_t>(std::clamp(static_cast<std::int32_t>(v), 0, 255));
    };
    const std::uint32_t r = bake(rawRgb >> 16u);
    const std::uint32_t g = bake(rawRgb >> 8u);
    const std::uint32_t b = bake(rawRgb);
    return 0xFF000000u | (r << 16u) | (g << 8u) | b;
}

namespace
{
bool BarycentricXZ(float px, float pz, const core::Vec3& a, const core::Vec3& b, const core::Vec3& c, float& outW0,
                   float& outW1, float& outW2, float& outY) noexcept
{
    const float v0x = c.x - a.x;
    const float v0z = c.z - a.z;
    const float v1x = b.x - a.x;
    const float v1z = b.z - a.z;
    const float v2x = px - a.x;
    const float v2z = pz - a.z;
    const float denom = v0x * v1z - v0z * v1x;
    if (std::fabs(denom) <= 1e-6f)
    {
        return false;
    }
    const float invD = 1.0f / denom;
    const float u = (v2x * v1z - v2z * v1x) * invD;
    const float v = (v0x * v2z - v0z * v2x) * invD;
    if (u < -1e-4f || v < -1e-4f || (u + v) > 1.0001f)
    {
        return false;
    }
    outW0 = 1.0f - u - v;
    outW1 = v;
    outW2 = u;
    outY = outW0 * a.y + outW1 * b.y + outW2 * c.y;
    return true;
}

std::uint32_t BlendVertexColorsBarycentric(std::uint32_t c0, std::uint32_t c1, std::uint32_t c2, float w0, float w1,
                                           float w2) noexcept
{
    const auto mix = [&](unsigned shift) noexcept -> std::uint32_t
    {
        const float f = static_cast<float>((c0 >> shift) & 0xFFu) * w0 +
                        static_cast<float>((c1 >> shift) & 0xFFu) * w1 +
                        static_cast<float>((c2 >> shift) & 0xFFu) * w2;
        return static_cast<std::uint32_t>(std::clamp(static_cast<std::int32_t>(std::lround(f)), 0, 255));
    };
    return (mix(24u) << 24u) | (mix(16u) << 16u) | (mix(8u) << 8u) | mix(0u);
}

BspPointLightSample SampleBspPointLightOnce(const BspFile& bsp, const core::Vec3& worldPos, float probeHeight) noexcept
{
    BspPointLightSample out{};
    out.leafIndex = FindBspLeaf(bsp, worldPos);
    if (bsp.fVertices.empty() || bsp.matGroups.empty())
    {
        return out;
    }

    const float maxRange = (std::max)(1.0f, probeHeight);
    float bestDistY = 1.0e30f;

    const auto scanMatGroup = [&](std::uint16_t mgId)
    {
        if (static_cast<std::size_t>(mgId) >= bsp.matGroups.size())
        {
            return;
        }
        const BspMatGroup& mg = bsp.matGroups[mgId];
        const float minX = static_cast<float>((std::min)(mg.bbMin[0], mg.bbMax[0])) - 1.0f;
        const float maxX = static_cast<float>((std::max)(mg.bbMin[0], mg.bbMax[0])) + 1.0f;
        const float minZ = static_cast<float>((std::min)(mg.bbMin[2], mg.bbMax[2])) - 1.0f;
        const float maxZ = static_cast<float>((std::max)(mg.bbMin[2], mg.bbMax[2])) + 1.0f;
        if (worldPos.x < minX || worldPos.x > maxX || worldPos.z < minZ || worldPos.z > maxZ)
        {
            return;
        }

        const std::size_t faceStart = mg.faceStartId;
        const std::size_t faceEnd = (std::min)(faceStart + static_cast<std::size_t>(mg.faceNum), bsp.faceIds.size());
        for (std::size_t f = faceStart; f < faceEnd; ++f)
        {
            const std::uint32_t faceId = bsp.faceIds[f];
            if (faceId >= bsp.faces.size())
            {
                continue;
            }
            const BspFace& face = bsp.faces[faceId];
            if (face.vertexCount < 3u ||
                face.vertexStartId + static_cast<std::size_t>(face.vertexCount) > bsp.vertexIds.size())
            {
                continue;
            }
            const std::size_t vs0 = face.vertexStartId;
            const std::uint32_t iv0 = bsp.vertexIds[vs0];
            if (iv0 >= bsp.fVertices.size())
            {
                continue;
            }
            const core::Vec3& p0 = bsp.fVertices[iv0];
            for (std::uint16_t k = 1u; k + 1u < face.vertexCount; ++k)
            {
                const std::size_t vs1 = vs0 + k;
                const std::size_t vs2 = vs0 + k + 1u;
                const std::uint32_t iv1 = bsp.vertexIds[vs1];
                const std::uint32_t iv2 = bsp.vertexIds[vs2];
                if (iv1 >= bsp.fVertices.size() || iv2 >= bsp.fVertices.size())
                {
                    continue;
                }
                const core::Vec3& p1 = bsp.fVertices[iv1];
                const core::Vec3& p2 = bsp.fVertices[iv2];
                float w0 = 0.0f, w1 = 0.0f, w2 = 0.0f, hitY = 0.0f;
                if (!BarycentricXZ(worldPos.x, worldPos.z, p0, p1, p2, w0, w1, w2, hitY))
                {
                    continue;
                }
                const float dy = worldPos.y - hitY;
                if (dy < -maxRange * 0.25f || dy > maxRange)
                {
                    continue;
                }
                const float absDy = std::fabs(dy);
                if (absDy >= bestDistY)
                {
                    continue;
                }
                bestDistY = absDy;
                out.hit = true;
                out.matGroupIndex = mgId;
                out.lightmapId = mg.lgtId;
                out.surfaceY = hitY;

                // Barycentric surface normal & lgtUv interpolation (sub_89F770).
                const core::Vec3 e1{p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
                const core::Vec3 e2{p2.x - p0.x, p2.y - p0.y, p2.z - p0.z};
                const core::Vec3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
                const float nLen = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                out.surfaceNormal = (nLen > 1e-6f) ? core::Vec3{n.x / nLen, n.y / nLen, n.z / nLen}
                                                   : core::Vec3{0.0f, 1.0f, 0.0f};

                if (vs2 < bsp.lgtUvs.size())
                {
                    constexpr float kInvShort = 1.0f / 32767.0f;
                    out.lightmapUv[0] = (static_cast<float>(bsp.lgtUvs[vs0][0]) * w0 +
                                         static_cast<float>(bsp.lgtUvs[vs1][0]) * w1 +
                                         static_cast<float>(bsp.lgtUvs[vs2][0]) * w2) *
                                        kInvShort;
                    out.lightmapUv[1] = (static_cast<float>(bsp.lgtUvs[vs0][1]) * w0 +
                                         static_cast<float>(bsp.lgtUvs[vs1][1]) * w1 +
                                         static_cast<float>(bsp.lgtUvs[vs2][1]) * w2) *
                                        kInvShort;
                }

                // Barycentric vertex-color interpolation (sub_89FEB0).
                if (iv0 < bsp.vertexColors.size() && iv1 < bsp.vertexColors.size() && iv2 < bsp.vertexColors.size())
                {
                    out.rawVertexArgb = BlendVertexColorsBarycentric(bsp.vertexColors[iv0], bsp.vertexColors[iv1],
                                                                     bsp.vertexColors[iv2], w0, w1, w2);
                }
                else
                {
                    out.rawVertexArgb = 0xFFFFFFFFu;
                }
                out.bakedEntityArgb = BakeEntityGroundLightArgb(out.rawVertexArgb);
            }
        }
    };

    if (out.leafIndex > 0 && static_cast<std::size_t>(out.leafIndex) < bsp.leaves.size())
    {
        const BspLeaf& leaf = bsp.leaves[static_cast<std::size_t>(out.leafIndex)];
        const std::size_t mgStart = leaf.matGroupStartId;
        const std::size_t mgEnd = (std::min)(mgStart + static_cast<std::size_t>(leaf.matGroupNum),
                                             bsp.matListInLeaf.size());
        for (std::size_t i = mgStart; i < mgEnd; ++i)
        {
            scanMatGroup(bsp.matListInLeaf[i]);
        }
    }
    if (!out.hit)
    {
        for (std::size_t mgId = 0; mgId < bsp.matGroups.size(); ++mgId)
        {
            scanMatGroup(static_cast<std::uint16_t>(mgId));
        }
    }
    return out;
}
} // namespace

// Native CR3Bsp::sub_8A0EF0 + sub_89F770 + sub_89FEB0 + sub_8E1DB0 (30u -> 60u retry).
BspPointLightSample SampleBspPointLight(const BspFile& bsp, const core::Vec3& worldPos, float probeHeight,
                                        bool retryDoubleRange) noexcept
{
    BspPointLightSample sample = SampleBspPointLightOnce(bsp, worldPos, probeHeight);
    if (!sample.hit && retryDoubleRange)
    {
        sample = SampleBspPointLightOnce(bsp, worldPos, probeHeight * 2.0f);
    }
    return sample;
}
} // namespace synaptix::assets
