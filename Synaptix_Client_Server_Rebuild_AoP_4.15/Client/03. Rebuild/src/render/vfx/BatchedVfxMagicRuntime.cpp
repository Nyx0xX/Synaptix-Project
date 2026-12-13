#include "render/Wave9RenderEffects.h"

#include <algorithm>
#include <cmath>

namespace synaptix::render
{
namespace
{
void ResolveColorForRawCode(MagicEffectKind kind, std::uint32_t code, float& outR, float& outG, float& outB) noexcept
{
    if (kind == MagicEffectKind::SiegeOrMauAttack || kind == MagicEffectKind::SpecialUnitAttack)
    {
        outR = 1.00f;
        outG = 0.56f;
        outB = 0.18f;
        return;
    }
    const std::uint32_t elem = (code >> 16u) & 0x0Fu;
    switch (elem)
    {
    case 0u: // Fire
        outR = 1.00f;
        outG = 0.36f;
        outB = 0.14f;
        break;
    case 1u: // Aqua / Ice
        outR = 0.28f;
        outG = 0.82f;
        outB = 1.00f;
        break;
    case 2u: // Terra / Earth
        outR = 0.72f;
        outG = 0.94f;
        outB = 0.30f;
        break;
    case 3u: // Wind
        outR = 0.65f;
        outG = 1.00f;
        outB = 0.82f;
        break;
    default: // Dark / Holy / Skill
        outR = 0.86f;
        outG = 0.44f;
        outB = 1.00f;
        break;
    }
}

core::Vec3 NormDir(const core::Vec3& from, const core::Vec3& to) noexcept
{
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float dz = to.z - from.z;
    const float lenSq = dx * dx + dy * dy + dz * dz;
    if (lenSq <= 1.0e-8f)
    {
        return {0.0f, 0.0f, 1.0f};
    }
    const float inv = 1.0f / std::sqrt(lenSq);
    return {dx * inv, dy * inv, dz * inv};
}
} // namespace

MagicCodeResolution MagicEffectRuntimeManager::ResolveMagicEffectCodeAndSound(
    MagicEffectKind kind, std::uint32_t skillCode, std::uint32_t phaseMode, std::uint8_t actorLevel,
    std::uint8_t weaponSubType, std::uint32_t rngSeed) noexcept
{
    // 1:1 sub_77A640 (RF_Online_415.bin.c:570959-571096): map skill/force IDs across <45 vs >=45 level tiers.
    MagicCodeResolution res{};
    const std::uint32_t variant = rngSeed % 2u;
    if (kind == MagicEffectKind::NormalAttack && phaseMode == 5u)
    {
        res.resolvedSoundId = (skillCode & 0xFFFFu) | ((phaseMode & 0xFFu) << 16u) | 0x3F000000u;
        res.castEffectId = (skillCode & 0xFFFFFu) | ((phaseMode & 0xFFu) << 20u) | 0x300D0000u;
        return res;
    }

    const bool highTier = actorLevel >= 45u;
    std::uint32_t baseCode = (kind == MagicEffectKind::NormalAttack)
                                 ? ((skillCode << 8u) | 0x50F10010u)
                                 : ((skillCode & 0xAF0FFFF0u) | 0x50F00000u);
    if (highTier)
    {
        baseCode = (kind == MagicEffectKind::NormalAttack) ? ((skillCode << 8u) | 0x50F10010u)
                                                           : (0x00800000u | (skillCode & 0xAF0FFFF0u) | 0x50000000u);
        if (weaponSubType == 4u)
        {
            baseCode = (baseCode & 0xFFFFFF00u) | 4u;
        }
    }

    switch (phaseMode)
    {
    case 0u:
        res.castEffectId = (baseCode & 0xFF0FFFFFu) | (highTier ? 0x00500000u : 0x00100000u);
        break;
    case 4u:
        res.hitEffectId = (baseCode & 0xFF0FFFFFu) | (highTier ? 0x00600000u : 0x00200000u);
        break;
    case 3u:
        res.trailEffectId = (baseCode & 0xAF0FFFFFu) | 0x50300000u;
        break;
    case 6u:
        res.beamEffectId = (baseCode & 0xAF0FFFFFu) | (highTier ? 0x50700000u : 0x50400000u);
        break;
    default:
        res.castEffectId = baseCode;
        break;
    }
    res.resolvedSoundId = 50u * (skillCode & 0xFFu) + 3u * variant + (highTier ? 260020u : 260000u);
    return res;
}

core::Vec3 MagicEffectRuntimeManager::EvaluateEffectArcPoint(const core::Vec3& startPos, const core::Vec3& endPos,
                                                             float progress, float arcHeight) noexcept
{
    // 1:1 sub_785370 dynamic effect curve point evaluation (RF_Online_415.bin.c:575776-575996)
    const float t = std::clamp(progress, 0.0f, 1.0f);
    const float oneMinus = 1.0f - t;
    const float lift = 4.0f * t * oneMinus * arcHeight;
    return core::Vec3{startPos.x + (endPos.x - startPos.x) * t, startPos.y + (endPos.y - startPos.y) * t + lift,
                      startPos.z + (endPos.z - startPos.z) * t};
}

std::uint32_t MagicEffectRuntimeManager::DispatchSkillOrForceEffect(const MagicSpawnRequest& req)
{
    // 1:1 sub_77A9E0, sub_77C060, sub_77F0E0, sub_780EE0, sub_782070 combined magic/skill/attack spawner.
    const MagicCodeResolution resolved = ResolveMagicEffectCodeAndSound(
        req.kind, req.rawCode, static_cast<std::uint32_t>(req.delivery), req.actorRaceLevel, req.weaponSubType,
        dispatchedTotal_);

    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    ResolveColorForRawCode(req.kind, req.rawCode, r, g, b);

    const core::Vec3 muzzle = ComputeForwardMuzzlePoint(req.casterPos, req.casterYawDeg, 2.2f, 12.0f, &req.targetPos);
    const core::Vec3 aimEnd{req.targetPos.x, req.targetPos.y + 12.0f, req.targetPos.z};

    // Spawn cast flash mesh (0xF100000 / castEffectId)
    ActiveMagicMeshInstance castMesh{};
    castMesh.mode = static_cast<std::uint32_t>(req.kind);
    castMesh.flags = 0x10u | 0x100u;
    castMesh.effectId = (resolved.castEffectId != 0xFFFFFFFFu) ? resolved.castEffectId : req.rawCode;
    castMesh.worldPos = muzzle;
    castMesh.maxFrame30 = (std::max)(15.0f, req.durationSec * 15.0f);
    castMesh.scale = (req.kind == MagicEffectKind::SiegeOrMauAttack) ? 1.8f : 1.15f;
    const std::uint32_t rb = static_cast<std::uint32_t>(r * 255.0f) & 0xFFu;
    const std::uint32_t gb = static_cast<std::uint32_t>(g * 255.0f) & 0xFFu;
    const std::uint32_t bb = static_cast<std::uint32_t>(b * 255.0f) & 0xFFu;
    castMesh.tintArgb = 0xFF000000u | (rb << 16u) | (gb << 8u) | bb;
    meshes_.push_back(castMesh);

    if (req.delivery == MagicDeliveryMode::ProjectileTrack || req.delivery == MagicDeliveryMode::BeamTarget)
    {
        DynamicMagicProjectile proj{};
        proj.state = (req.delivery == MagicDeliveryMode::BeamTarget) ? 4u : 3u;
        proj.kind = req.kind;
        proj.effectId = (resolved.beamEffectId != 0xFFFFFFFFu) ? resolved.beamEffectId : req.rawCode;
        proj.casterSerial = req.casterSerial;
        proj.targetSerial = req.targetSerial;
        proj.startPos = muzzle;
        proj.currentPos = muzzle;
        proj.targetPos = aimEnd;
        proj.forwardDir = NormDir(muzzle, aimEnd);
        const float dx = aimEnd.x - muzzle.x;
        const float dy = aimEnd.y - muzzle.y;
        const float dz = aimEnd.z - muzzle.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        // 1:1 sub_77A9E0 / sub_77C060 projectile travel speed: dist * 1.8f + 145.0f
        proj.speed = (req.projectileSpeed > 1.0f) ? req.projectileSpeed : (dist * 1.8f + 145.0f);
        proj.remainingSec = (std::max)(0.25f, req.durationSec);
        proj.r = r;
        proj.g = g;
        proj.b = b;
        proj.useArcSpline = (req.delivery == MagicDeliveryMode::ProjectileTrack);
        projectiles_.push_back(proj);
    }

    ++dispatchedTotal_;
    return resolved.resolvedSoundId;
}

void MagicEffectRuntimeManager::StepAll(float dtSeconds, std::vector<VfxQuadInstance>& outVfx,
                                        std::vector<DynamicPointLight>& outLights)
{
    // 1:1 sub_786EC0 (dynamic projectile & trail tick), sub_76B0E0 (magic mesh fade), sub_76BAF0 (particle tick),
    // and sub_7893A0 (character VFX per-frame tick).
    const float dt = std::clamp(dtSeconds, 0.0f, 0.25f);
    const float dtFrame30 = dt * 30.0f;

    // 1. Update active dynamic projectiles / homing / linger impacts (sub_786EC0)
    for (std::size_t i = 0; i < projectiles_.size();)
    {
        DynamicMagicProjectile& p = projectiles_[i];
        p.ageSec += dt;
        p.remainingSec -= dt;

        if (p.state == 0u) // Impacted & fading over linger duration
        {
            const float fade = std::clamp(p.remainingSec / 1.0f, 0.0f, 1.0f);
            outVfx.push_back(VfxQuadInstance{p.currentPos.x, p.currentPos.y, p.currentPos.z, 3.6f * (2.0f - fade),
                                             p.r, p.g, p.b, fade, static_cast<std::uint32_t>(VfxVisualKind::HitBurst),
                                             1.0f - fade, 0.0f, 0.0f});
            if (p.remainingSec <= 0.0f)
            {
                projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
        }
        else
        {
            const float dx = p.targetPos.x - p.startPos.x;
            const float dy = p.targetPos.y - p.startPos.y;
            const float dz = p.targetPos.z - p.startPos.z;
            const float totalDist = (std::max)(0.5f, std::sqrt(dx * dx + dy * dy + dz * dz));
            const float travelFrac = std::clamp((p.ageSec * p.speed) / totalDist, 0.0f, 1.0f);
            if (p.useArcSpline)
            {
                p.currentPos = EvaluateEffectArcPoint(p.startPos, p.targetPos, travelFrac, (std::min)(12.0f, totalDist * 0.15f));
            }
            else
            {
                p.currentPos = {p.startPos.x + dx * travelFrac, p.startPos.y + dy * travelFrac,
                                p.startPos.z + dz * travelFrac};
            }

            outVfx.push_back(VfxQuadInstance{p.currentPos.x, p.currentPos.y, p.currentPos.z, 1.85f, p.r, p.g, p.b,
                                             p.alpha, static_cast<std::uint32_t>(VfxVisualKind::Projectile),
                                             travelFrac, 0.0f, 0.0f});
            outLights.push_back(DynamicPointLight{p.currentPos, 32.0f, {p.r, p.g, p.b}, 1.15f * p.alpha});

            if (travelFrac >= 0.999f || p.remainingSec <= 0.0f)
            {
                p.state = 0u;
                p.remainingSec = 0.45f;
                p.impacted = true;
                ++impactTriggeredTotal_;
                outVfx.push_back(VfxQuadInstance{p.targetPos.x, p.targetPos.y, p.targetPos.z, 4.5f, p.r, p.g, p.b, 1.0f,
                                                 static_cast<std::uint32_t>(VfxVisualKind::HitBurst), 0.15f, 0.0f,
                                                 0.0f});
            }
        }
        ++i;
    }

    // 2. Step active magic mesh instances & fade (sub_76B0E0)
    for (std::size_t i = 0; i < meshes_.size();)
    {
        ActiveMagicMeshInstance& m = meshes_[i];
        m.ageFrame30 += dtFrame30;
        if (m.ageFrame30 > m.maxFrame30)
        {
            meshes_.erase(meshes_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        const float ratio = std::clamp(m.ageFrame30 / (std::max)(1.0f, m.maxFrame30), 0.0f, 1.0f);
        const float alpha = std::clamp(1.0f - ratio, 0.0f, 1.0f);
        const float r = static_cast<float>((m.tintArgb >> 16u) & 0xFFu) / 255.0f;
        const float g = static_cast<float>((m.tintArgb >> 8u) & 0xFFu) / 255.0f;
        const float b = static_cast<float>(m.tintArgb & 0xFFu) / 255.0f;
        outVfx.push_back(VfxQuadInstance{m.worldPos.x, m.worldPos.y, m.worldPos.z, (std::max)(1.2f, 2.8f * m.scale), r,
                                         g, b, alpha, static_cast<std::uint32_t>(VfxVisualKind::GroundLight), ratio,
                                         0.0f, 0.0f});
        ++i;
    }
}

void MagicEffectRuntimeManager::StepGlobalEnvAndLighting(float dtSeconds, bool sacredZoneActive, bool flashTriggered,
                                                         bool cameraZoomActive)
{
    // 1:1 sub_774080 (RF_Online_415.bin.c:568939) & sub_7731E0 (.c:568469): Crag Mine / Holy Zone lightning & FOV lerp
    const float dt = (std::max)(0.0f, dtSeconds);
    globalEnv_.targetFovDeg = cameraZoomActive ? 38.0f : 60.0f;
    globalEnv_.currentFovDeg += (globalEnv_.targetFovDeg - globalEnv_.currentFovDeg) * std::clamp(0.30f + dt * 4.0f, 0.0f, 1.0f);

    if (flashTriggered)
    {
        globalEnv_.flashIntensity = 0.85f;
        globalEnv_.flashDecaySec = 2.0f;
        globalEnv_.quakeStrength = 1.5f;
        globalEnv_.quakeDurationSec = 0.15f;
    }
    if (globalEnv_.flashDecaySec > 0.0f)
    {
        globalEnv_.flashDecaySec = (std::max)(0.0f, globalEnv_.flashDecaySec - dt);
        globalEnv_.flashIntensity = (globalEnv_.flashDecaySec / 2.0f) * 0.85f;
    }
    else
    {
        globalEnv_.flashIntensity = 0.0f;
    }
    globalEnv_.quakeDurationSec = (std::max)(0.0f, globalEnv_.quakeDurationSec - dt);

    if (sacredZoneActive)
    {
        const float flashBoost = 1.0f + globalEnv_.flashIntensity * 0.6f;
        globalEnv_.ambientTint = {0.82f * flashBoost, 0.78f * flashBoost, 0.96f * flashBoost};
    }
    else
    {
        globalEnv_.ambientTint = {1.0f, 1.0f, 1.0f};
    }
}

void MagicEffectRuntimeManager::AppendRuntimeArtifacts(std::span<const ActiveMagicMeshInstance> meshes,
                                                         std::span<const DynamicMagicProjectile> projectiles,
                                                         std::uint32_t dispatchIncrement)
{
    meshes_.insert(meshes_.end(), meshes.begin(), meshes.end());
    projectiles_.insert(projectiles_.end(), projectiles.begin(), projectiles.end());
    dispatchedTotal_ += dispatchIncrement;
}

void MagicEffectRuntimeManager::Clear() noexcept
{
    projectiles_.clear();
    meshes_.clear();
    globalEnv_ = {};
}
} // namespace synaptix::render
