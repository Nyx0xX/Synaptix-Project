#include "render/Wave9RenderEffects.h"

#include <algorithm>
#include <cmath>

namespace synaptix::render
{
namespace
{
core::Vec3 SafeNorm(const core::Vec3& v, const core::Vec3& fallback = {0.0f, 1.0f, 0.0f}) noexcept
{
    const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lenSq <= 1.0e-8f)
    {
        return fallback;
    }
    const float inv = 1.0f / std::sqrt(lenSq);
    return {v.x * inv, v.y * inv, v.z * inv};
}

core::Vec3 CrossVec(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
} // namespace

std::uint32_t BuildSwordTraceMeshVertices(const DynamicSwordTraceState& state, float halfWidth,
                                          const core::Vec3& cameraPos, std::vector<SwordTraceStripVertex>& outVerts)
{
    // 1:1 CSwordTrace segment builder (sub_8C5E50, RF_Online_415.bin.c:742637-742778): 0.02f V step across spline.
    outVerts.clear();
    if (state.activeCount < 2u || state.activeCount > state.historyPoints.size())
    {
        return 0u;
    }

    const std::uint32_t segCount = static_cast<std::uint32_t>(state.activeCount) - 1u;
    const float safeWidth = (std::max)(0.05f, halfWidth);
    const float invSeg = 1.0f / static_cast<float>(segCount);
    outVerts.reserve(static_cast<std::size_t>(segCount + 1u) * 2u);

    for (std::uint32_t i = 0; i <= segCount; ++i)
    {
        const core::Vec3& p = state.historyPoints[i];
        const core::Vec3& pNext = state.historyPoints[(i < segCount) ? (i + 1u) : i];
        const core::Vec3& pPrev = state.historyPoints[(i > 0u) ? (i - 1u) : 0u];
        const core::Vec3 tangent = SafeNorm({pNext.x - pPrev.x, pNext.y - pPrev.y, pNext.z - pPrev.z}, {1.0f, 0.0f, 0.0f});
        const core::Vec3 toCam = SafeNorm({cameraPos.x - p.x, cameraPos.y - p.y, cameraPos.z - p.z}, {0.0f, 1.0f, 0.0f});
        const core::Vec3 side = SafeNorm(CrossVec(tangent, toCam), {0.0f, 0.0f, 1.0f});
        const float vCoord = static_cast<float>(i) * invSeg;
        outVerts.push_back(SwordTraceStripVertex{
            p.x - side.x * safeWidth, p.y - side.y * safeWidth, p.z - side.z * safeWidth, 0xFFFFFFFFu, 0.0f, vCoord});
        outVerts.push_back(SwordTraceStripVertex{
            p.x + side.x * safeWidth, p.y + side.y * safeWidth, p.z + side.z * safeWidth, 0xFFFFFFFFu, 1.0f, vCoord});
    }
    return static_cast<std::uint32_t>(outVerts.size());
}

std::uint32_t StepAndBuildSwordTraceRibbon(DynamicSwordTraceState& state, float dtSeconds, const core::Vec3& tipWorldPos,
                                            float halfWidth, const core::Vec3& cameraPos, float r, float g, float b,
                                            float alpha, std::vector<VfxQuadInstance>& outVfx)
{
    // 1:1 CSwordTrace::MakeTrace (sub_8C6270, RF_Online_415.bin.c:742783-743063): shift trail nodes & fade over 500ms.
    if (state.maxPoints < 2u || state.maxPoints > 64u)
    {
        return 0u;
    }

    if (state.activeCount == 0u)
    {
        state.historyPoints[0] = tipWorldPos;
        state.activeCount = 1u;
        state.decayTimer = 500.0f;
    }
    else
    {
        const core::Vec3& head = state.historyPoints[0];
        const float dx = tipWorldPos.x - head.x;
        const float dy = tipWorldPos.y - head.y;
        const float dz = tipWorldPos.z - head.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        const int shiftSteps = static_cast<int>(std::abs(dist));
        if (shiftSteps <= 0)
        {
            state.decayTimer -= (std::max)(0.0f, dtSeconds) * 1000.0f;
            if (state.decayTimer < 0.0f && state.activeCount > 0u)
            {
                --state.activeCount;
                state.decayTimer += 500.0f;
            }
        }
        else
        {
            const int maxPt = static_cast<int>(state.maxPoints);
            const int stepClamp = (std::min)(shiftSteps, maxPt - 1);
            const int nextCount = (std::min)(static_cast<int>(state.activeCount) + stepClamp, maxPt);
            for (int k = nextCount - 1; k >= stepClamp; --k)
            {
                state.historyPoints[static_cast<std::size_t>(k)] =
                    state.historyPoints[static_cast<std::size_t>(k - stepClamp)];
            }
            const float inv = 1.0f / static_cast<float>(stepClamp);
            for (int k = 1; k < stepClamp; ++k)
            {
                const float t = static_cast<float>(k) * inv;
                state.historyPoints[static_cast<std::size_t>(k)] =
                    core::Vec3{tipWorldPos.x - dx * t, tipWorldPos.y - dy * t, tipWorldPos.z - dz * t};
            }
            state.historyPoints[0] = tipWorldPos;
            state.activeCount = static_cast<std::uint8_t>(nextCount);
            state.decayTimer = 500.0f;
        }
    }

    const std::uint32_t vertCount = BuildSwordTraceMeshVertices(state, halfWidth, cameraPos, state.outStripVertices);
    if (state.activeCount >= 2u)
    {
        const std::uint32_t segCount = static_cast<std::uint32_t>(state.activeCount) - 1u;
        for (std::uint32_t i = 0; i < segCount; ++i)
        {
            const core::Vec3& p0 = state.historyPoints[i];
            const core::Vec3& p1 = state.historyPoints[i + 1u];
            const float t = static_cast<float>(i) / static_cast<float>(segCount);
            const float fadeAlpha = alpha * (1.0f - t);
            AppendSwordTrailRibbon(outVfx, p0, {p0.x, p0.y + halfWidth, p0.z}, p1, {p1.x, p1.y + halfWidth, p1.z}, r,
                                   g, b, fadeAlpha, t);
        }
    }
    return vertCount;
}

void ComputeFaceEdgeNormals(std::span<const core::Vec3> vertices, std::span<const EdgeNormalPolygon> faces,
                            std::vector<EdgePlaneNormal>& outEdgePlanes)
{
    // 1:1 R3Engine::MakeEdgeNormal (sub_8DF2E0, RF_Online_415.bin.c:761542-761770)
    outEdgePlanes.clear();
    if (vertices.empty() || faces.empty())
    {
        return;
    }

    for (const EdgeNormalPolygon& face : faces)
    {
        const std::size_t count = face.vertexIndices.size();
        if (count < 3u)
        {
            continue;
        }

        core::Vec3 centroid{};
        std::size_t validCount = 0u;
        for (const std::uint32_t vid : face.vertexIndices)
        {
            if (vid < vertices.size())
            {
                centroid.x += vertices[vid].x;
                centroid.y += vertices[vid].y;
                centroid.z += vertices[vid].z;
                ++validCount;
            }
        }
        if (validCount < 3u)
        {
            continue;
        }
        const float invN = 1.0f / static_cast<float>(validCount);
        centroid.x *= invN;
        centroid.y *= invN;
        centroid.z *= invN;

        for (std::size_t e = 0; e < count; ++e)
        {
            const std::uint32_t i0 = face.vertexIndices[e];
            const std::uint32_t i1 = face.vertexIndices[(e + 1u) % count];
            if (i0 >= vertices.size() || i1 >= vertices.size())
            {
                continue;
            }
            const core::Vec3& v0 = vertices[i0];
            const core::Vec3& v1 = vertices[i1];
            const float ex = v1.x - v0.x;
            const float ey = v1.y - v0.y;
            const float ez = v1.z - v0.z;
            const float edgeLenSq = ex * ex + ey * ey + ez * ez;
            if (edgeLenSq <= 1.0e-7f)
            {
                continue;
            }
            const float tProj = -(((v0.x - centroid.x) * ex + (v0.y - centroid.y) * ey + (v0.z - centroid.z) * ez) /
                                  edgeLenSq);
            const float nx = centroid.x - (ex * tProj + v0.x);
            const float ny = centroid.y - (ey * tProj + v0.y);
            const float nz = centroid.z - (ez * tProj + v0.z);
            if (std::abs(nx) < 0.01f && std::abs(ny) < 0.01f && std::abs(nz) < 0.01f)
            {
                continue;
            }
            const float invL = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
            EdgePlaneNormal plane{};
            plane.nx = nx * invL;
            plane.ny = ny * invL;
            plane.nz = nz * invL;
            plane.d = plane.nx * v1.x + plane.ny * v1.y + plane.nz * v1.z;
            outEdgePlanes.push_back(plane);
        }
    }
}

void StepGroundDropVisuals(std::span<const GroundDropVisualInput> drops, float dtSeconds, float& inOutBobPhase,
                           std::vector<GroundDropVisualOutput>& outVisuals, std::vector<VfxQuadInstance>& outVfx)
{
    // 1:1 CGroundItem visual update & loot glow (sub_46E730 .c:191509, sub_46EC00 .c:191672):
    // flt_BE8EA0 steps by dt * 0.5f wrapping [0..1], raising drops slightly and pulsing loot highlight.
    outVisuals.clear();
    inOutBobPhase += (std::max)(0.0f, dtSeconds) * 0.5f;
    if (inOutBobPhase > 1.0f)
    {
        inOutBobPhase -= std::floor(inOutBobPhase);
    }

    const float sinLift = std::sin(inOutBobPhase * 6.2831853f) * 0.45f;
    outVisuals.reserve(drops.size());
    for (const GroundDropVisualInput& d : drops)
    {
        GroundDropVisualOutput vis{};
        vis.renderPos = {d.worldPos.x, d.worldPos.y + 0.5f + sinLift, d.worldPos.z};
        vis.bobPhase = inOutBobPhase;
        vis.highlightAlpha = 0.65f + 0.35f * std::sin(inOutBobPhase * 6.2831853f);

        float cr = 0.85f;
        float cg = 0.88f;
        float cb = 0.96f;
        if (d.rarityTier == 1u)
        {
            cr = 1.00f;
            cg = 0.78f;
            cb = 0.24f;
            vis.lootRingArgb = 0xFFFFC73Du;
        }
        else if (d.rarityTier == 2u)
        {
            cr = 0.92f;
            cg = 0.38f;
            cb = 1.00f;
            vis.lootRingArgb = 0xFFEB61FFu;
        }
        else if (d.rarityTier >= 3u)
        {
            cr = 1.00f;
            cg = 0.36f;
            cb = 0.22f;
            vis.lootRingArgb = 0xFFFF5C38u;
        }

        outVfx.push_back(VfxQuadInstance{d.worldPos.x, d.worldPos.y + 0.12f, d.worldPos.z,
                                         (std::max)(1.5f, d.boundingRadius * 1.4f), cr, cg, cb, vis.highlightAlpha,
                                         static_cast<std::uint32_t>(VfxVisualKind::GroundLight), inOutBobPhase, 0.0f,
                                         0.0f});
        if (d.hasSparkleFlag)
        {
            outVfx.push_back(VfxQuadInstance{vis.renderPos.x, vis.renderPos.y + 0.4f, vis.renderPos.z,
                                             (std::max)(1.0f, d.boundingRadius * 0.7f), cr, cg, cb, vis.highlightAlpha,
                                             static_cast<std::uint32_t>(VfxVisualKind::TalicGlow), inOutBobPhase, 0.0f,
                                             1.0f});
        }
        outVisuals.push_back(vis);
    }
}

void StepEquippedPartShaderEffects(std::span<const EquippedPartShaderSlot> slots, float dtSeconds,
                                   const core::Vec3& actorPos, float yawDegrees, float& inOutAnimPhase30,
                                   std::vector<VfxQuadInstance>& outVfx, std::vector<DynamicPointLight>& outLights)
{
    // 1:1 sub_7532B0 (RF_Online_415.bin.c:554266-554486): step animated part shaders at 30 * dt * 0.5f.
    inOutAnimPhase30 += (std::max)(0.0f, dtSeconds) * 15.0f;
    constexpr float kDegToRad = 0.01745329238474369f;
    const float rotYRad = -(180.0f - yawDegrees) * kDegToRad;
    const float cosR = std::cos(rotYRad);
    const float sinR = std::sin(rotYRad);
    const float normPhase = std::fmod(inOutAnimPhase30 / 30.0f, 1.0f);

    for (const EquippedPartShaderSlot& slot : slots)
    {
        if (slot.alpha <= 0.01f)
        {
            continue;
        }
        const core::Vec3 offset =
            slot.worldSpaceAlign
                ? core::Vec3{slot.localOffset.x * cosR - slot.localOffset.z * sinR, slot.localOffset.y,
                             slot.localOffset.x * sinR + slot.localOffset.z * cosR}
                : slot.localOffset;
        const core::Vec3 wp{actorPos.x + offset.x * slot.scale, actorPos.y + offset.y * slot.scale,
                            actorPos.z + offset.z * slot.scale};
        const float r = static_cast<float>((slot.tintArgb >> 16u) & 0xFFu) / 255.0f;
        const float g = static_cast<float>((slot.tintArgb >> 8u) & 0xFFu) / 255.0f;
        const float b = static_cast<float>(slot.tintArgb & 0xFFu) / 255.0f;

        std::uint32_t activeSub = 0u;
        for (const std::uint32_t pid : slot.particleEffectIds)
        {
            if (pid != 0u)
            {
                ++activeSub;
            }
        }
        if (activeSub > 0u || slot.meshEffectId != 0u)
        {
            const float effSize = (std::max)(0.8f, 1.4f * slot.scale);
            outVfx.push_back(VfxQuadInstance{wp.x, wp.y, wp.z, effSize, r, g, b, slot.alpha,
                                             static_cast<std::uint32_t>(VfxVisualKind::TalicGlow), normPhase, 0.0f,
                                             static_cast<float>((std::max)(1u, activeSub))});
            outLights.push_back(DynamicPointLight{wp, (std::max)(18.0f, 22.0f * slot.scale), {r, g, b},
                                                  0.65f * slot.alpha});
        }
    }
}
} // namespace synaptix::render
