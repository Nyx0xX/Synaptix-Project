#include "render/BatchedVfxRenderer.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synaptix::render
{
namespace
{
struct CubicCoeffs
{
    float a = 0.0f;
    float b = 0.0f;
    float c = 0.0f;
    float d = 0.0f;
};

[[nodiscard]] std::size_t ComputeTraceSplit(float dtSeconds) noexcept
{
    const float safeDt = (dtSeconds > 1.0e-4f) ? dtSeconds : 1.0e-4f;
    const float raw = (SwordTraceTrail::kDecayWindowSeconds / safeDt) + 1.0f;
    const std::size_t split = static_cast<std::size_t>(std::clamp(raw, 2.0f, 4096.0f));
    return (split <= 1u) ? 2u : split;
}

// 1:1 port of legacy R3Engine calcNaturalCubic() (cswordtrace.cpp:132-171).
void CalcNaturalCubic(CubicCoeffs* out, std::size_t n, const float* values) noexcept
{
    std::array<float, SwordTraceTrail::kMaxRealSamples> gamma{};
    std::array<float, SwordTraceTrail::kMaxRealSamples> delta{};
    std::array<float, SwordTraceTrail::kMaxRealSamples> deriv{};

    gamma[0] = 0.5f;
    for (std::size_t i = 1; i < n; ++i)
    {
        gamma[i] = 1.0f / (4.0f - gamma[i - 1]);
    }
    gamma[n] = 1.0f / (2.0f - gamma[n - 1]);

    delta[0] = 3.0f * (values[1] - values[0]) * gamma[0];
    for (std::size_t i = 1; i < n; ++i)
    {
        delta[i] = (3.0f * (values[i + 1] - values[i - 1]) - delta[i - 1]) * gamma[i];
    }
    delta[n] = (3.0f * (values[n] - values[n - 1]) - delta[n - 1]) * gamma[n];

    deriv[n] = delta[n];
    for (std::size_t i = n; i-- > 0;)
    {
        deriv[i] = delta[i] - gamma[i] * deriv[i + 1];
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        out[i].a = values[i];
        out[i].b = deriv[i];
        out[i].c = 3.0f * (values[i + 1] - values[i]) - 2.0f * deriv[i] - deriv[i + 1];
        out[i].d = 2.0f * (values[i] - values[i + 1]) + deriv[i] + deriv[i + 1];
    }
}

[[nodiscard]] constexpr float EvalCubic(const CubicCoeffs& k, float u) noexcept
{
    return ((((k.d * u) + k.c) * u + k.b) * u + k.a);
}

[[nodiscard]] float Vec3DistanceSq(const core::Vec3& a, const core::Vec3& b) noexcept
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

[[nodiscard]] VfxQuadInstance MakeSwordTraceSegmentInstance(const core::Vec3& base0, const core::Vec3& tip0,
                                                            const core::Vec3& base1, const core::Vec3& tip1, float r,
                                                            float g, float b, float alpha, float progress) noexcept
{
    const core::Vec3 mid0{(base0.x + tip0.x) * 0.5f, (base0.y + tip0.y) * 0.5f, (base0.z + tip0.z) * 0.5f};
    const core::Vec3 mid1{(base1.x + tip1.x) * 0.5f, (base1.y + tip1.y) * 0.5f, (base1.z + tip1.z) * 0.5f};

    const float bladeLen0 = std::sqrt(Vec3DistanceSq(base0, tip0));
    const float bladeLen1 = std::sqrt(Vec3DistanceSq(base1, tip1));
    const float halfBlade = (std::max)(0.25f, (bladeLen0 + bladeLen1) * 0.25f);

    const core::Vec3 tangent{mid0.x - mid1.x, mid0.y - mid1.y, mid0.z - mid1.z};
    const float segLen = std::sqrt(tangent.x * tangent.x + tangent.y * tangent.y + tangent.z * tangent.z);
    const float horizLen = std::sqrt(tangent.x * tangent.x + tangent.z * tangent.z);
    const float signedHoriz = (horizLen > 1.0e-4f) ? ((tangent.x < 0.0f) ? -horizLen : horizLen) : 0.0f;
    const float angleRad = (segLen > 1.0e-4f) ? std::atan2(tangent.y, signedHoriz) : 0.0f;
    const float lengthScale = (segLen > 1.0e-4f) ? std::clamp((segLen * 0.65f) / halfBlade, 0.35f, 8.0f) : 1.0f;

    return VfxQuadInstance{
        (mid0.x + mid1.x) * 0.5f,
        (mid0.y + mid1.y) * 0.5f,
        (mid0.z + mid1.z) * 0.5f,
        halfBlade,
        r,
        g,
        b,
        alpha,
        static_cast<std::uint32_t>(VfxVisualKind::SwordTrace),
        std::clamp(progress, 0.0f, 1.0f),
        angleRad,
        lengthScale,
    };
}
} // namespace

void SwordTraceTrail::SetActive(bool active) noexcept
{
    if (active_ == active) return;
    active_ = active;
    remainingRealTrace_ =
        active_ ? kMaxRealSamples : ((interpolatedCount_ > 0u) ? ComputeTraceSplit(lastDtSeconds_) : 0u);
}

void SwordTraceTrail::SetColor(float r, float g, float b, float a) noexcept
{
    colorR_ = r;
    colorG_ = g;
    colorB_ = b;
    colorA_ = a;
}

void SwordTraceTrail::Clear() noexcept
{
    realCount_ = 0u;
    interpolatedCount_ = 0u;
    remainingRealTrace_ = active_ ? kMaxRealSamples : 0u;
}

std::size_t SwordTraceTrail::SegmentCount() const noexcept
{
    return (interpolatedCount_ > 1u) ? (interpolatedCount_ - 1u) : 0u;
}

void SwordTraceTrail::PushSample(const core::Vec3& basePos, const core::Vec3& tipPos, float dtSeconds) noexcept
{
    if (dtSeconds > 1.0e-4f) lastDtSeconds_ = dtSeconds;
    if (remainingRealTrace_ == 0u)
    {
        interpolatedCount_ = 0u;
        realCount_ = 0u;
        return;
    }

    if (realCount_ == 0u)
    {
        splineBase_[0] = basePos;
        splineTip_[0] = tipPos;
        interpolatedCount_ = 1u;
        realBase_[0] = basePos;
        realTip_[0] = tipPos;
        realCount_ = 1u;
        if (!active_ && remainingRealTrace_ > 0u && --remainingRealTrace_ == 0u)
        {
            interpolatedCount_ = 0u;
            realCount_ = 0u;
        }
        return;
    }

    constexpr float kMaxJumpSq = kMaxSegmentJump * kMaxSegmentJump;
    if (Vec3DistanceSq(realBase_[realCount_ - 1u], basePos) > kMaxJumpSq ||
        Vec3DistanceSq(realTip_[realCount_ - 1u], tipPos) > kMaxJumpSq)
    {
        interpolatedCount_ = 0u;
        realCount_ = 0u;
        return;
    }

    if (realCount_ >= kMaxRealSamples)
    {
        for (std::size_t i = 0; i + 1u < kMaxRealSamples; ++i)
        {
            realBase_[i] = realBase_[i + 1u];
            realTip_[i] = realTip_[i + 1u];
        }
        realCount_ = kMaxRealSamples - 1u;
    }
    realBase_[realCount_] = basePos;
    realTip_[realCount_] = tipPos;
    ++realCount_;

    const std::size_t calcCount =
        (std::min)(ComputeTraceSplit(lastDtSeconds_), (std::min)(realCount_, remainingRealTrace_));
    if (!active_ && remainingRealTrace_ > 0u) --remainingRealTrace_;

    if (calcCount <= 1u)
    {
        if (remainingRealTrace_ == 0u)
        {
            interpolatedCount_ = 0u;
            realCount_ = 0u;
        }
        return;
    }

    const std::size_t startIdx = realCount_ - calcCount;
    const std::size_t spanCount = calcCount - 1u;

    std::array<std::array<float, kMaxRealSamples>, 6> coords{};
    for (std::size_t i = 0; i < calcCount; ++i)
    {
        const core::Vec3& b = realBase_[startIdx + i];
        const core::Vec3& t = realTip_[startIdx + i];
        coords[0][i] = b.x;
        coords[1][i] = b.y;
        coords[2][i] = b.z;
        coords[3][i] = t.x;
        coords[4][i] = t.y;
        coords[5][i] = t.z;
    }

    std::array<std::array<CubicCoeffs, kMaxRealSamples>, 6> coeffs{};
    for (std::size_t axis = 0; axis < 6u; ++axis)
    {
        CalcNaturalCubic(coeffs[axis].data(), spanCount, coords[axis].data());
    }

    // Mirror legacy order: index 0 = newest (blade edge), index totalSegments = oldest (tail).
    const std::size_t totalSegments = spanCount * kSubdivisionSteps;
    std::size_t writeIdx = totalSegments;
    const auto evalVec = [&](std::size_t offset, std::size_t j, float u) noexcept -> core::Vec3
    {
        return {EvalCubic(coeffs[offset][j], u), EvalCubic(coeffs[offset + 1u][j], u),
                EvalCubic(coeffs[offset + 2u][j], u)};
    };
    splineBase_[writeIdx] = evalVec(0u, 0u, 0.0f);
    splineTip_[writeIdx] = evalVec(3u, 0u, 0.0f);

    for (std::size_t j = 0; j < spanCount; ++j)
    {
        for (std::size_t s = 1; s <= kSubdivisionSteps; ++s)
        {
            --writeIdx;
            const float u = static_cast<float>(s) / static_cast<float>(kSubdivisionSteps);
            splineBase_[writeIdx] = evalVec(0u, j, u);
            splineTip_[writeIdx] = evalVec(3u, j, u);
        }
    }

    interpolatedCount_ = totalSegments + 1u;

    // Legacy UpdateSwordTrace teleport guard (cswordtrace.cpp:348-369): reset if interpolated step > 50.
    if (Vec3DistanceSq(splineBase_[0], splineBase_[1]) > kMaxJumpSq ||
        Vec3DistanceSq(splineTip_[0], splineTip_[1]) > kMaxJumpSq)
    {
        interpolatedCount_ = 0u;
        realCount_ = 0u;
    }
}

void SwordTraceTrail::EmitInstances(std::vector<VfxQuadInstance>& out) const
{
    const std::size_t segCount = SegmentCount();
    if (segCount == 0u)
    {
        return;
    }

    out.reserve(out.size() + segCount);
    const float invSegCount = 1.0f / static_cast<float>(segCount);

    for (std::size_t i = 0; i < segCount; ++i)
    {
        out.push_back(MakeSwordTraceSegmentInstance(splineBase_[i], splineTip_[i], splineBase_[i + 1u],
                                                    splineTip_[i + 1u], colorR_, colorG_, colorB_, colorA_,
                                                    static_cast<float>(i) * invSegCount));
    }
}

void AppendTargetSelectionRing(std::vector<VfxQuadInstance>& out, const core::Vec3& groundPos, float radius, float r,
                               float g, float b, float phaseProgress)
{
    const float phase = phaseProgress - std::floor(phaseProgress);
    out.push_back(VfxQuadInstance{groundPos.x, groundPos.y, groundPos.z, (std::max)(1.0f, radius), r, g, b, 0.95f,
                                  static_cast<std::uint32_t>(VfxVisualKind::TargetRing), phase, 0.0f, 0.0f});
}

void AppendNuclearBlastRings(std::vector<VfxQuadInstance>& out, const core::Vec3& centerPos, float radius,
                             float warningProgress, float impactProgress, bool impacted)
{
    const float safeRadius = (std::max)(2.0f, radius);
    const float warnProg = std::clamp(warningProgress, 0.0f, 1.0f);
    const float impProg = std::clamp(impactProgress, 0.0f, 1.0f);
    const float warnAlpha = impacted ? (std::max)(0.15f, 0.60f * (1.0f - impProg)) : 0.92f;
    out.push_back(VfxQuadInstance{centerPos.x, centerPos.y, centerPos.z, safeRadius, 1.0f,
                                  0.24f + 0.16f * (1.0f - warnProg), 0.08f, warnAlpha,
                                  static_cast<std::uint32_t>(VfxVisualKind::NuclearWarningRing), warnProg, 0.0f, 0.0f});
    if (!impacted) return;
    out.push_back(VfxQuadInstance{centerPos.x, centerPos.y, centerPos.z, safeRadius, 1.0f, 0.68f - 0.30f * impProg,
                                  0.22f * (1.0f - impProg), 1.0f,
                                  static_cast<std::uint32_t>(VfxVisualKind::NuclearImpactRing), impProg, 0.0f, 0.0f});
    out.push_back(VfxQuadInstance{centerPos.x, centerPos.y + (std::max)(4.0f, safeRadius * 0.18f), centerPos.z,
                                  safeRadius * (0.45f + 0.35f * (1.0f - impProg)), 1.0f, 0.92f, 0.72f, 1.0f,
                                  static_cast<std::uint32_t>(VfxVisualKind::HitBurst), impProg, 0.0f, 0.0f});
}

void AppendContactShadow(std::vector<VfxQuadInstance>& out, const core::Vec3& groundPos, float radius, float alpha)
{
    const float safeRadius = (std::max)(0.5f, radius);
    const float safeAlpha = std::clamp(alpha, 0.0f, 1.0f);
    if (safeAlpha <= 1.0e-4f)
    {
        return;
    }
    out.push_back(VfxQuadInstance{groundPos.x, groundPos.y, groundPos.z, safeRadius, 0.03f, 0.03f, 0.05f, safeAlpha,
                                  static_cast<std::uint32_t>(VfxVisualKind::ContactShadow), 0.0f, 0.0f, 0.0f});
}

void AppendPortalVortex(std::vector<VfxQuadInstance>& out, const core::Vec3& centerPos, float radius, float r, float g,
                        float b, float phaseProgress)
{
    const float safeRadius = (std::max)(1.0f, radius);
    const float phase = phaseProgress - std::floor(phaseProgress);
    const float glowProgress = 0.15f + 0.10f * std::sin(phase * 6.2831853f);
    out.push_back(VfxQuadInstance{centerPos.x, centerPos.y, centerPos.z, safeRadius, r, g, b, 0.92f,
                                  static_cast<std::uint32_t>(VfxVisualKind::PortalVortex), phase, 0.0f, 0.0f});
    out.push_back(VfxQuadInstance{centerPos.x, centerPos.y, centerPos.z, safeRadius * 0.65f, r, g, b, 0.55f,
                                  static_cast<std::uint32_t>(VfxVisualKind::GroundLight), glowProgress, 0.0f, 0.0f});
}

void AppendSwordTrailRibbon(std::vector<VfxQuadInstance>& out, const core::Vec3& basePos, const core::Vec3& tipPos,
                            const core::Vec3& prevBasePos, const core::Vec3& prevTipPos, float r, float g, float b,
                            float alpha, float progress)
{
    out.push_back(MakeSwordTraceSegmentInstance(basePos, tipPos, prevBasePos, prevTipPos, r, g, b,
                                                std::clamp(alpha, 0.0f, 1.0f), progress));
}

void AppendWeatherParticles(std::vector<VfxQuadInstance>& out, const core::Vec3& focusPos, WeatherKind weather,
                            float intensity, float elapsedSeconds, std::uint32_t maxCount)
{
    const float safeIntensity = std::clamp(intensity, 0.0f, 1.0f);
    if (weather == WeatherKind::Clear || safeIntensity <= 0.01f || maxCount == 0u)
    {
        return;
    }
    const std::size_t budget =
        (out.size() < kMaxBatchedVfxInstances) ? (kMaxBatchedVfxInstances - out.size()) : std::size_t(0);
    const std::size_t targetCount = (std::min)(
        budget, static_cast<std::size_t>((std::max)(1L, std::lround(safeIntensity * static_cast<float>(maxCount)))));
    if (targetCount == 0u)
    {
        return;
    }

    const bool isSnow = (weather == WeatherKind::Snow);
    const bool isStorm = (weather == WeatherKind::Storm);
    const bool isOvercast = (weather == WeatherKind::Overcast);
    const float fallSpeed = isSnow ? 11.0f : (isStorm ? 72.0f : (isOvercast ? 18.0f : 48.0f));
    const float windDriftX = isSnow ? 3.5f : (isStorm ? 14.0f : 5.0f);
    const float radiusXZ = 110.0f;
    const float heightSpan = 90.0f;

    out.reserve(out.size() + targetCount);
    for (std::size_t i = 0; i < targetCount; ++i)
    {
        std::uint32_t h = static_cast<std::uint32_t>(i) * 747796405u + 2891336453u;
        h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
        h ^= (h >> 22u);
        const float u0 = static_cast<float>(h & 0xFFFFu) / 65535.0f;
        const float u1 = static_cast<float>((h >> 16u) & 0xFFFFu) / 65535.0f;
        const float u2 = static_cast<float>((h * 1664525u + 1013904223u) & 0xFFFFu) / 65535.0f;

        const float yPhase = std::fmod(u2 + (elapsedSeconds * fallSpeed) / heightSpan, 1.0f);
        const float wx = focusPos.x + (u0 * 2.0f - 1.0f) * radiusXZ + std::sin(elapsedSeconds * 1.3f + u1 * 6.2831f) * windDriftX;
        const float wy = focusPos.y + (1.0f - yPhase) * heightSpan;
        const float wz = focusPos.z + (u1 * 2.0f - 1.0f) * radiusXZ;

        VfxQuadInstance p{};
        p.x = wx;
        p.y = wy;
        p.z = wz;
        p.size = isSnow ? (0.85f + 0.45f * u0) : (isStorm ? 0.55f : 0.42f);
        if (isSnow)
        {
            p.r = 0.90f;
            p.g = 0.95f;
            p.b = 1.00f;
            p.a = (0.45f + 0.35f * safeIntensity);
            p.pad0 = elapsedSeconds * 0.4f + u2 * 6.2831f;
            p.pad1 = 1.0f;
        }
        else if (isOvercast)
        {
            p.r = 0.72f;
            p.g = 0.75f;
            p.b = 0.80f;
            p.a = 0.32f * safeIntensity;
            p.pad0 = 1.25f;
            p.pad1 = 2.4f;
        }
        else
        {
            p.r = isStorm ? 0.78f : 0.68f;
            p.g = isStorm ? 0.88f : 0.84f;
            p.b = 1.00f;
            p.a = (0.42f + 0.38f * safeIntensity);
            p.pad0 = isStorm ? 1.32f : 1.44f;
            p.pad1 = isStorm ? 7.5f : 5.5f;
        }
        p.kind = static_cast<std::uint32_t>(VfxVisualKind::WeatherStreak);
        p.progress = yPhase;
        out.push_back(p);
    }
}

void AppendPortalBeaconBeam(std::vector<VfxQuadInstance>& out, const core::Vec3& basePos, float height, float width,
                            float r, float g, float b, float phaseProgress)
{
    const float safeHeight = (std::max)(4.0f, height);
    const float safeWidth = (std::max)(0.5f, width);
    const float phase = phaseProgress - std::floor(phaseProgress);
    const float pulse = 0.75f + 0.25f * std::sin(phase * 6.2831853f);
    const float lengthScale = std::clamp((safeHeight * 0.5f) / safeWidth, 1.0f, 24.0f);

    VfxQuadInstance outer{};
    outer.x = basePos.x;
    outer.y = basePos.y + safeHeight * 0.5f;
    outer.z = basePos.z;
    outer.size = safeWidth;
    outer.r = r;
    outer.g = g;
    outer.b = b;
    outer.a = 0.48f * pulse;
    outer.kind = static_cast<std::uint32_t>(VfxVisualKind::Ribbon);
    outer.progress = 0.15f;
    outer.pad0 = 1.57079632f;
    outer.pad1 = lengthScale;
    out.push_back(outer);

    VfxQuadInstance core{};
    core.x = basePos.x;
    core.y = basePos.y + safeHeight * 0.5f;
    core.z = basePos.z;
    core.size = safeWidth * 0.48f;
    core.r = std::clamp(r + 0.25f, 0.0f, 1.0f);
    core.g = std::clamp(g + 0.25f, 0.0f, 1.0f);
    core.b = std::clamp(b + 0.25f, 0.0f, 1.0f);
    core.a = 0.85f * pulse;
    core.kind = static_cast<std::uint32_t>(VfxVisualKind::Ribbon);
    core.progress = 0.08f;
    core.pad0 = 1.57079632f;
    core.pad1 = std::clamp((safeHeight * 0.5f) / (safeWidth * 0.48f), 1.0f, 24.0f);
    out.push_back(core);

    out.push_back(VfxQuadInstance{basePos.x, basePos.y + 0.1f, basePos.z, safeWidth * 2.2f, r, g, b, 0.65f * pulse,
                                  static_cast<std::uint32_t>(VfxVisualKind::GroundLight), phase, 0.0f, 0.0f});
}

core::Vec3 ComputeForwardMuzzlePoint(const core::Vec3& actorPos, float yawDegrees, float forwardDistance,
                                     float heightOffset, const core::Vec3* targetPos) noexcept
{
    // 1:1 sub_4533C0 (RF_Online_415.bin.c:176444-176486): aim yaw towards targetXZ when present, then offset XZ by
    // (sin(yaw), cos(yaw)) * forwardDistance and elevate Y by bbox height (default 10.0f).
    constexpr float kDegToRad = 6.283185307f / 360.0f;
    float effectiveYaw = yawDegrees;
    if (targetPos != nullptr)
    {
        const float dx = targetPos->x - actorPos.x;
        const float dz = targetPos->z - actorPos.z;
        if ((dx * dx + dz * dz) > 1.0e-6f)
        {
            effectiveYaw = std::atan2(dx, dz) / kDegToRad;
        }
    }
    const float rad = effectiveYaw * kDegToRad;
    const float safeHeight = std::isfinite(heightOffset) ? heightOffset : 10.0f;
    return core::Vec3{std::sin(rad) * forwardDistance + actorPos.x, actorPos.y + safeHeight,
                      std::cos(rad) * forwardDistance + actorPos.z};
}

void AppendWeaponTalicGlow(std::vector<VfxQuadInstance>& out, const core::Vec3& gripPos, const core::Vec3& tipPos,
                           std::uint32_t talicGrade, std::uint32_t weaponSubKind, float elapsedSeconds, float r,
                           float g, float b)
{
    // 1:1 sub_454800 + sub_453E70/453E90 (RF_Online_415.bin.c:177108-177269): talicGrade in [1..4], weaponKind & 3
    // picks 4 blade-length effect tiers (0xE8210000..0xE821000F).
    if (talicGrade == 0u)
    {
        return;
    }
    const std::uint32_t grade = (std::min)(talicGrade, 4u);
    const std::uint32_t lenTier = weaponSubKind & 3u;
    float cr = r;
    float cg = g;
    float cb = b;
    if (cr < 0.0f || cg < 0.0f || cb < 0.0f)
    {
        switch (grade)
        {
        case 1u:
            cr = 1.00f;
            cg = 0.72f;
            cb = 0.24f;
            break;
        case 2u:
            cr = 0.35f;
            cg = 0.85f;
            cb = 1.00f;
            break;
        case 3u:
            cr = 1.00f;
            cg = 0.32f;
            cb = 0.22f;
            break;
        default:
            cr = 0.88f;
            cg = 0.36f;
            cb = 1.00f;
            break;
        }
    }

    const float dx = tipPos.x - gripPos.x;
    const float dy = tipPos.y - gripPos.y;
    const float dz = tipPos.z - gripPos.z;
    const float segLen = std::sqrt(dx * dx + dy * dy + dz * dz);
    const std::uint32_t nodeCount = 2u + lenTier;
    const float baseSize = (1.15f + 0.35f * static_cast<float>(grade)) * (1.0f + 0.14f * static_cast<float>(lenTier));
    const float phaseBase = elapsedSeconds * (1.25f + 0.25f * static_cast<float>(grade));
    const float tiltAngle = (segLen > 1.0e-4f) ? std::atan2(dx, (std::max)(1.0e-3f, std::abs(dy) + std::abs(dz))) : 0.0f;

    out.reserve(out.size() + nodeCount + 1u);
    for (std::uint32_t i = 0; i < nodeCount; ++i)
    {
        const float t = (nodeCount <= 1u) ? 0.5f : (static_cast<float>(i) / static_cast<float>(nodeCount - 1u));
        const float phase = phaseBase + t * 0.65f;
        const float frac = phase - std::floor(phase);
        VfxQuadInstance inst{};
        inst.x = gripPos.x + dx * (0.15f + 0.80f * t);
        inst.y = gripPos.y + dy * (0.15f + 0.80f * t);
        inst.z = gripPos.z + dz * (0.15f + 0.80f * t);
        inst.size = baseSize * (0.85f + 0.25f * std::sin(frac * 6.2831853f));
        inst.r = cr;
        inst.g = cg;
        inst.b = cb;
        inst.a = (0.48f + 0.12f * static_cast<float>(grade));
        inst.kind = static_cast<std::uint32_t>(VfxVisualKind::TalicGlow);
        inst.progress = frac;
        inst.pad0 = tiltAngle;
        inst.pad1 = static_cast<float>(grade);
        out.push_back(inst);
    }
}

void AppendMauChassisAndThrusterVfx(std::vector<VfxQuadInstance>& out, const core::Vec3& chassisPos, float yawDegrees,
                                    std::uint32_t chassisVariant, std::uint32_t thrusterTier, bool moving,
                                    float elapsedSeconds, float chassisRadius)
{
    // 1:1 sub_457F10 (RF_Online_415.bin.c:178981-179132): MAU chassis core aura (variant 7->0x11F7, 8->0x11F9,
    // default->0x11F4) plus twin back/side booster FX (0x59310000..03 & 0x59310004..07) active only while moving.
    constexpr float kDegToRad = 6.283185307f / 360.0f;
    const float rad = yawDegrees * kDegToRad;
    const float fwdX = std::sin(rad);
    const float fwdZ = std::cos(rad);
    const float rightX = fwdZ;
    const float rightZ = -fwdX;
    const float safeRadius = (std::max)(2.5f, chassisRadius);
    const float phase = (elapsedSeconds * 1.6f) - std::floor(elapsedSeconds * 1.6f);

    float coreR = 0.28f;
    float coreG = 0.78f;
    float coreB = 1.00f;
    if (chassisVariant == 7u)
    {
        coreR = 1.00f;
        coreG = 0.56f;
        coreB = 0.22f;
    }
    else if (chassisVariant == 8u)
    {
        coreR = 0.84f;
        coreG = 0.36f;
        coreB = 1.00f;
    }

    VfxQuadInstance chassisCore{};
    chassisCore.x = chassisPos.x;
    chassisCore.y = chassisPos.y + safeRadius * 0.55f;
    chassisCore.z = chassisPos.z;
    chassisCore.size = safeRadius * 0.42f;
    chassisCore.r = coreR;
    chassisCore.g = coreG;
    chassisCore.b = coreB;
    chassisCore.a = 0.70f;
    chassisCore.kind = static_cast<std::uint32_t>(VfxVisualKind::TalicGlow);
    chassisCore.progress = phase;
    chassisCore.pad0 = 0.0f;
    chassisCore.pad1 = 2.0f;
    out.push_back(chassisCore);

    if (!moving || thrusterTier == 0u)
    {
        return;
    }

    const std::uint32_t clampedTier = (std::min)(thrusterTier, 4u);
    const float backDist = safeRadius * 0.65f;
    const float lateralDist = safeRadius * 0.34f;
    const float nozzleY = chassisPos.y + safeRadius * 0.48f;
    const float jetSize = safeRadius * (0.28f + 0.06f * static_cast<float>(clampedTier));
    const float jetLenScale = 1.35f + 0.32f * static_cast<float>(clampedTier);

    float boostR = 0.32f;
    float boostG = 0.84f;
    float boostB = 1.00f;
    if (clampedTier >= 3u)
    {
        boostR = (clampedTier == 4u) ? 1.00f : 0.96f;
        boostG = (clampedTier == 4u) ? 0.44f : 0.72f;
        boostB = (clampedTier == 4u) ? 0.18f : 0.32f;
    }

    for (int side = -1; side <= 1; side += 2)
    {
        const float sideSign = static_cast<float>(side);
        VfxQuadInstance jet{};
        jet.x = chassisPos.x - fwdX * backDist + rightX * (sideSign * lateralDist);
        jet.y = nozzleY;
        jet.z = chassisPos.z - fwdZ * backDist + rightZ * (sideSign * lateralDist);
        jet.size = jetSize;
        jet.r = boostR;
        jet.g = boostG;
        jet.b = boostB;
        jet.a = 0.92f;
        jet.kind = static_cast<std::uint32_t>(VfxVisualKind::MauThruster);
        jet.progress = std::fmod(phase + (side < 0 ? 0.0f : 0.37f), 1.0f);
        jet.pad0 = rad;
        jet.pad1 = jetLenScale;
        out.push_back(jet);
    }
}

void ExtractDynamicLightsFromVfx(std::span<const VfxQuadInstance> instances,
                                 std::span<const DynamicPointLight> extraLights,
                                 std::vector<DynamicPointLight>& outLights)
{
    outLights.clear();
    struct ScoredLight
    {
        DynamicPointLight light{};
        float score = 0.0f;
    };
    std::array<ScoredLight, kMaxDynamicPointLights> top{};
    std::size_t topCount = 0;
    const auto consider = [&](const DynamicPointLight& light, float priority) noexcept
    {
        if (light.intensity <= 1.0e-4f || light.radius <= 1.0e-4f) return;
        const float score = priority * light.intensity * light.radius;
        if (topCount == kMaxDynamicPointLights && score <= top[kMaxDynamicPointLights - 1u].score) return;
        std::size_t pos = (topCount < kMaxDynamicPointLights) ? topCount++ : (kMaxDynamicPointLights - 1u);
        while (pos > 0u && score > top[pos - 1u].score)
        {
            top[pos] = top[pos - 1u];
            --pos;
        }
        top[pos] = ScoredLight{light, score};
    };

    for (const DynamicPointLight& dl : extraLights) consider(dl, 1.0f);
    for (const VfxQuadInstance& inst : instances)
    {
        if (inst.a <= 1.0e-4f || inst.size <= 1.0e-4f) continue;
        const float prog = std::clamp(inst.progress, 0.0f, 1.0f);
        const float fade = 1.0f - prog;
        DynamicPointLight dl{{inst.x, inst.y, inst.z}, 0.0f, {inst.r, inst.g, inst.b}, 0.0f};
        float priority = 1.0f;
        switch (static_cast<VfxVisualKind>(inst.kind))
        {
        case VfxVisualKind::Projectile:
            dl.radius = (std::max)(24.0f, inst.size * 5.0f);
            dl.intensity = (0.55f + 0.65f * fade) * inst.a;
            break;
        case VfxVisualKind::HitBurst:
            dl.radius = (std::max)(32.0f, inst.size * 5.5f);
            dl.intensity = 1.55f * fade * inst.a;
            priority = 1.25f;
            break;
        case VfxVisualKind::GroundLight:
            dl.pos.y += 4.0f;
            dl.radius = (std::max)(28.0f, inst.size * 2.2f);
            dl.intensity = 1.10f * fade * inst.a;
            break;
        case VfxVisualKind::AreaRing:
            dl.pos.y += 6.0f;
            dl.radius = (std::max)(36.0f, inst.size * (0.5f + 0.75f * prog) * 1.6f);
            dl.intensity = 1.15f * fade * inst.a;
            priority = 1.1f;
            break;
        case VfxVisualKind::NuclearWarningRing:
            dl.pos.y += 10.0f;
            dl.radius = (std::max)(48.0f, inst.size * 1.5f);
            dl.intensity = (0.95f + 0.55f * prog) * inst.a;
            priority = 1.5f;
            break;
        case VfxVisualKind::NuclearImpactRing:
            dl.pos.y += 16.0f;
            dl.radius = (std::max)(80.0f, inst.size * (0.5f + 1.25f * prog) * 2.0f);
            dl.intensity = 2.60f * fade * inst.a;
            priority = 2.0f;
            break;
        case VfxVisualKind::PortalVortex:
            dl.pos.y += 6.0f;
            dl.radius = (std::max)(36.0f, inst.size * 2.0f);
            dl.intensity = (0.75f + 0.20f * std::sin(prog * 6.2831853f)) * inst.a;
            priority = 1.15f;
            break;
        case VfxVisualKind::TalicGlow:
            dl.radius = (std::max)(22.0f, inst.size * 6.0f);
            dl.intensity = (0.70f + 0.20f * std::sin(prog * 6.2831853f)) * inst.a;
            priority = 1.1f;
            break;
        case VfxVisualKind::MauThruster:
            dl.radius = (std::max)(26.0f, inst.size * 5.2f);
            dl.intensity = (0.95f + 0.25f * std::sin(prog * 12.5663706f)) * inst.a;
            priority = 1.2f;
            break;
        case VfxVisualKind::ContactShadow:
        default:
            continue;
        }
        consider(dl, priority);
    }

    outLights.reserve(topCount);
    for (std::size_t i = 0; i < topCount; ++i) outLights.push_back(top[i].light);
}
} // namespace synaptix::render
