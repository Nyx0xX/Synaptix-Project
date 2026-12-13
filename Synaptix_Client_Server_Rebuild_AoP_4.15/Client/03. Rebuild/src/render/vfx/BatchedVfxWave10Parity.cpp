#include "render/Wave10RenderParity.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace synaptix::render
{
namespace
{
constexpr float kPiOver180 = 0.017453292519943295f;

core::Vec3 Cross(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

core::Vec3 NormalizeSafe(const core::Vec3& v, const core::Vec3& fallback = {0.0f, 1.0f, 0.0f}) noexcept
{
    const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lenSq <= 1.0e-8f)
    {
        return fallback;
    }
    const float inv = 1.0f / std::sqrt(lenSq);
    return {v.x * inv, v.y * inv, v.z * inv};
}

float LengthVec(const core::Vec3& v) noexcept
{
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

core::Vec3 RotateAroundAxisDeg(const core::Vec3& vec, const core::Vec3& axis, float angleDeg) noexcept
{
    // 1:1 sub_7845B0 (.c:575465) + sub_8A8EF0 rotation transform around normalized axis
    const core::Vec3 u = NormalizeSafe(axis, {0.0f, 1.0f, 0.0f});
    const float rad = angleDeg * kPiOver180;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const float oneMinusC = 1.0f - c;

    const float r00 = u.x * u.x * oneMinusC + c;
    const float r01 = u.x * u.y * oneMinusC + u.z * s;
    const float r02 = u.x * u.z * oneMinusC - u.y * s;

    const float r10 = u.x * u.y * oneMinusC - u.z * s;
    const float r11 = u.y * u.y * oneMinusC + c;
    const float r12 = u.y * u.z * oneMinusC + u.x * s;

    const float r20 = u.x * u.z * oneMinusC + u.y * s;
    const float r21 = u.y * u.z * oneMinusC - u.x * s;
    const float r22 = u.z * u.z * oneMinusC + c;

    return {vec.x * r00 + vec.y * r10 + vec.z * r20, vec.x * r01 + vec.y * r11 + vec.z * r21,
            vec.x * r02 + vec.y * r12 + vec.z * r22};
}

bool HasMuzzleSlot(std::uint32_t mask, std::uint32_t slot) noexcept
{
    return slot < 32u && ((mask & (1u << slot)) != 0u);
}

void AppendOverlayLine(std::vector<ProfilerOverlayLine>& out, std::int32_t x, std::int32_t y, std::uint32_t argb,
                       float scale, const char* fmt, ...)
{
    char buf[512]{};
    va_list args;
    va_start(args, fmt);
#if defined(_MSC_VER)
    std::vsnprintf(buf, sizeof(buf), fmt, args);
#else
    std::vsnprintf(buf, sizeof(buf), fmt, args);
#endif
    va_end(args);
    out.push_back(ProfilerOverlayLine{x, y, argb, scale, std::string(buf)});
}
} // namespace

SiegeMultiMuzzleResult DispatchSiegeOrMultiMuzzleEffect(MagicEffectRuntimeManager& manager,
                                                      const SiegeMultiMuzzleRequest& req)
{
    // 1:1 sub_77ECE0 (RF_Online_415.bin.c:572970-573093): multi-muzzle siege/MAU effect + recoil burst + projectile.
    SiegeMultiMuzzleResult out{};
    std::uint32_t code = req.effectCode;
    if (req.actorLevel >= 0x2Du)
    {
        code &= 0xFFF5FFFFu;
        out.highTierMasked = true;
    }

    // 1:1 sub_77ECE0 lines 573018-573026: sound choice (< 45 standard uses 261000 + 3 * (rand % 2), >=45 or NormalAttack uses code)
    if (req.effectKind == MagicEffectKind::NormalAttack || req.actorLevel >= 0x2Du)
    {
        out.resolvedSoundId = code;
    }
    else
    {
        out.resolvedSoundId = 261000u + 3u * (req.rngSeed % 2u);
    }

    // 1:1 sub_76E6D0 slot lookup with fallback to slot 1 (when muzzleSlotIndex != 0) or slot 0.
    std::uint32_t slot = static_cast<std::uint32_t>(req.muzzleSlotIndex) + 2u;
    if (!HasMuzzleSlot(req.availableMuzzleMask, slot))
    {
        const std::uint32_t fallback = (req.muzzleSlotIndex != 0u) ? 1u : 0u;
        if (!HasMuzzleSlot(req.availableMuzzleMask, fallback))
        {
            return out;
        }
        slot = fallback;
    }

    const MagicCodeResolution phase5Res = MagicEffectRuntimeManager::ResolveMagicEffectCodeAndSound(
        req.effectKind, req.effectCode, 5u, req.actorLevel, 0u, req.rngSeed);
    std::uint32_t impactBurstId = phase5Res.castEffectId;
    if (req.attackMode == 20u || req.attackMode == 33u)
    {
        impactBurstId = 1345527088u; // 0x50320000+ series MAU/Siege burst in sub_77ECE0 .c:573052
    }
    else if (req.attackMode == 21u)
    {
        impactBurstId = 1345527344u; // 0x50320000+ series heavy siege burst in sub_77ECE0 .c:573054
    }

    const float sideOffset = (slot % 2u == 0u) ? -1.8f : 1.8f;
    const core::Vec3 muzzlePos =
        ComputeForwardMuzzlePoint({req.casterPos.x + sideOffset, req.casterPos.y, req.casterPos.z}, req.casterYawDeg,
                                  2.5f, 12.0f, &req.targetPos);
    const core::Vec3 targetAim{req.targetPos.x, req.targetPos.y + 12.0f, req.targetPos.z};

    std::vector<ActiveMagicMeshInstance> spawnedMeshes;
    spawnedMeshes.reserve(3u);

    // Muzzle flash 0x50111410u (sub_77ECE0 .c:573066)
    spawnedMeshes.push_back(ActiveMagicMeshInstance{
        static_cast<std::uint32_t>(req.effectKind),
        0x10u | 0x100u | (out.highTierMasked ? 0x01000000u : 0u),
        0x50111410u,
        muzzlePos,
        0.0f,
        (std::max)(12.0f, req.durationSec * 12.0f),
        0.0f,
        1.45f,
        0xFFFFA844u,
    });

    // Main muzzle beam/projectile effect (v21 = sub_769FE0(v24, a2, 0, 1))
    spawnedMeshes.push_back(ActiveMagicMeshInstance{
        static_cast<std::uint32_t>(req.effectKind),
        0x10u | 0x20u | 0x100u,
        code,
        muzzlePos,
        0.0f,
        (std::max)(15.0f, req.durationSec * 15.0f),
        0.0f,
        1.75f,
        0xFFFF9230u,
    });

    // Optional follow-up recoil shell casing / flash at muzzleSlotIndex + 3 (0x50111420u .c:573086)
    if (HasMuzzleSlot(req.availableMuzzleMask, static_cast<std::uint32_t>(req.muzzleSlotIndex) + 3u))
    {
        out.secondaryFollowupEmitted = true;
        spawnedMeshes.push_back(ActiveMagicMeshInstance{
            static_cast<std::uint32_t>(req.effectKind),
            0x10u | 0x100u,
            0x50111420u,
            muzzlePos,
            0.0f,
            10.0f,
            0.0f,
            1.15f,
            0xFFFFCC66u,
        });
    }

    // Dynamic homing projectile state=4, speed=300.0f (sub_77ECE0 lines 573076-573084)
    DynamicMagicProjectile proj{};
    proj.state = 4u;
    proj.kind = req.effectKind;
    proj.effectId = code;
    proj.casterSerial = req.casterSerial;
    proj.targetSerial = req.targetSerial;
    proj.startPos = muzzlePos;
    proj.currentPos = muzzlePos;
    proj.targetPos = targetAim;
    proj.forwardDir = NormalizeSafe({targetAim.x - muzzlePos.x, targetAim.y - muzzlePos.y, targetAim.z - muzzlePos.z},
                                    {0.0f, 0.0f, 1.0f});
    proj.speed = 300.0f;
    proj.remainingSec = (std::max)(0.25f, req.durationSec);
    proj.r = 1.00f;
    proj.g = 0.56f;
    proj.b = 0.18f;
    proj.alpha = 1.0f;
    proj.useArcSpline = false;

    const std::array<DynamicMagicProjectile, 1> projSpan{proj};
    manager.AppendRuntimeArtifacts(spawnedMeshes, projSpan, 1u);

    out.dispatched = true;
    out.resolvedEffectCode = code;
    out.impactBurstEffectId = impactBurstId;
    out.primaryMuzzleSlot = slot;
    return out;
}

std::uint32_t DispatchDualMuzzleVolley(MagicEffectRuntimeManager& manager, const SiegeMultiMuzzleRequest& baseReq,
                                       std::array<SiegeMultiMuzzleResult, 2>* outResults)
{
    // 1:1 sub_77F0E0 case 33 (.c:573159): invokes sub_77ECE0 for slot 0 and follow-up slot 1.
    std::uint32_t count = 0u;
    for (std::uint16_t slot = 0u; slot < 2u; ++slot)
    {
        SiegeMultiMuzzleRequest req = baseReq;
        req.muzzleSlotIndex = slot;
        req.rngSeed = baseReq.rngSeed + slot;
        const SiegeMultiMuzzleResult res = DispatchSiegeOrMultiMuzzleEffect(manager, req);
        if (outResults != nullptr)
        {
            (*outResults)[slot] = res;
        }
        if (res.dispatched)
        {
            ++count;
        }
        else
        {
            break;
        }
    }
    return count;
}

EffectArcSubdivisionResult EvaluateEffectArcSubdivision(const core::Vec3& startPos, const core::Vec3& targetPos,
                                                        const core::Vec3& controlPos,
                                                        std::span<const EffectArcSegmentSpec> segments)
{
    // 1:1 sub_785F60 (RF_Online_415.bin.c:576059-576180) + sub_785DC0 segment measure + sub_7845B0 rotation.
    EffectArcSubdivisionResult res{};
    const core::Vec3 chordDelta{targetPos.x - startPos.x, targetPos.y - startPos.y, targetPos.z - startPos.z};
    const float chordLen = LengthVec(chordDelta);
    if (chordLen <= 1.0e-5f || segments.empty())
    {
        return res;
    }

    const core::Vec3 ctrlDelta{controlPos.x - startPos.x, controlPos.y - startPos.y, controlPos.z - startPos.z};
    const float ctrlLen = LengthVec(ctrlDelta);
    const float progress = ctrlLen / chordLen;
    res.chordProgress = progress;

    const EffectArcSegmentSpec* matched = nullptr;
    for (const EffectArcSegmentSpec& seg : segments)
    {
        if (progress >= seg.tStart && progress <= seg.tEnd)
        {
            matched = &seg;
            break;
        }
    }
    if (matched == nullptr || std::abs(matched->arcAngleDeg) <= 1.0e-4f)
    {
        return res;
    }

    res.subStart = {startPos.x + chordDelta.x * matched->tStart, startPos.y + chordDelta.y * matched->tStart,
                    startPos.z + chordDelta.z * matched->tStart};
    res.subEnd = {startPos.x + chordDelta.x * matched->tEnd, startPos.y + chordDelta.y * matched->tEnd,
                  startPos.z + chordDelta.z * matched->tEnd};

    const core::Vec3 spanDelta{res.subEnd.x - res.subStart.x, res.subEnd.y - res.subStart.y,
                               res.subEnd.z - res.subStart.z};
    const float spanLen = LengthVec(spanDelta);
    const float spanHalfLen = spanLen * 0.5f;
    if (spanLen <= 1.0e-5f)
    {
        return res;
    }
    const core::Vec3 spanDir{spanDelta.x / spanLen, spanDelta.y / spanLen, spanDelta.z / spanLen};
    const core::Vec3 spanMid{res.subStart.x + spanDelta.x * 0.5f, res.subStart.y + spanDelta.y * 0.5f,
                             res.subStart.z + spanDelta.z * 0.5f};

    const float halfAngleDeg = matched->arcAngleDeg * 0.5f;
    const float baseAngle = 90.0f - halfAngleDeg;
    const float topAngle = 90.0f + halfAngleDeg;
    const float apexHeight = (baseAngle / halfAngleDeg) * spanHalfLen;

    const core::Vec3 up{0.0f, 1.0f, 0.0f};
    const core::Vec3 binormal = NormalizeSafe(Cross(spanDir, up), {1.0f, 0.0f, 0.0f});
    const core::Vec3 normal = NormalizeSafe(Cross(binormal, spanDir), {0.0f, 1.0f, 0.0f});

    res.apexPoint = {spanMid.x + normal.x * apexHeight, spanMid.y + normal.y * apexHeight,
                     spanMid.z + normal.z * apexHeight};

    const core::Vec3 subToCtrl{controlPos.x - res.subStart.x, controlPos.y - res.subStart.y,
                               controlPos.z - res.subStart.z};
    const float subProgress = LengthVec(subToCtrl) / spanLen;
    const float rotDeg = -(baseAngle - topAngle) * subProgress;

    const core::Vec3 apexToEnd{res.subEnd.x - res.apexPoint.x, res.subEnd.y - res.apexPoint.y,
                               res.subEnd.z - res.apexPoint.z};
    const core::Vec3 rotated = RotateAroundAxisDeg(apexToEnd, binormal, rotDeg);
    res.tangentPoint = {res.apexPoint.x + rotated.x, res.apexPoint.y + rotated.y, res.apexPoint.z + rotated.z};

    res.valid = true;
    res.subSegmentProgress = subProgress;
    res.rotationAngleDeg = rotDeg;
    res.debugLines = {
        EffectArcDebugLine{startPos, controlPos, 0xFF00FF00u},
        EffectArcDebugLine{spanMid, res.apexPoint, 0xFFFF0000u},
        EffectArcDebugLine{res.apexPoint, res.tangentPoint, 0xFF0000FFu},
    };
    return res;
}

std::size_t FormatVfxProfilerOverlay(const VfxProfilerSnapshot& snapshot, std::vector<ProfilerOverlayLine>& outLines)
{
    // 1:1 sub_7836C0 (RF_Online_415.bin.c:575115-575262): telemetry >= 3 && overlayEnabled HUD formatter.
    outLines.clear();
    if (snapshot.telemetryLevel < 3 || !snapshot.overlayEnabled)
    {
        return 0u;
    }

    constexpr double kBytesPerMb = 1000000.0;
    AppendOverlayLine(outLines, 512, 33, 0xFFFFFFFFu, 1.0f, "Dmalloc count/size  = %6d/%d", snapshot.dmallocCount,
                      snapshot.dmallocSizeBytes);
    AppendOverlayLine(outLines, 512, 46, 0xFFFFFFFFu, 1.0f, "R3Tex = %d, TexNum = %d", snapshot.texNumCount,
                      snapshot.r3TexCount);

    AppendOverlayLine(outLines, 200, 240, 0xFFFFCFAFu, 1.0f, "-magic stack-");
    for (std::size_t i = 0; i < snapshot.magicStack.size(); ++i)
    {
        AppendOverlayLine(outLines, 200, 252 + static_cast<std::int32_t>(i * 12u), 0xFFFFCF8Fu, 1.0f, "0x%x",
                          snapshot.magicStack[i]);
    }

    AppendOverlayLine(outLines, 300, 240, 0xFFFFCFAFu, 1.0f, "-magic code-");
    for (std::size_t i = 0; i < snapshot.activeMagicCodes.size(); ++i)
    {
        AppendOverlayLine(outLines, 300, 240 + static_cast<std::int32_t>((i + 1u) * 12u), 0xFFFFBFAFu, 1.0f, "0x%x",
                          snapshot.activeMagicCodes[i]);
    }

    AppendOverlayLine(outLines, 400, 240, 0xFFFFCFAFu, 1.0f, "-effect code-");
    for (std::size_t i = 0; i < snapshot.activeEffectCodes.size(); ++i)
    {
        AppendOverlayLine(outLines, 400, 240 + static_cast<std::int32_t>((i + 1u) * 12u), 0xFFFFCFAFu, 1.0f, "0x%x",
                          snapshot.activeEffectCodes[i]);
    }

    AppendOverlayLine(outLines, 200, 62, 0xFFFFFFFFu, 1.0f, "Ptc:%d Mesh:%d Emit:%d", snapshot.particleCount,
                      snapshot.meshEffectCount, snapshot.emitterCount);
    AppendOverlayLine(outLines, 200, 76, 0xFFFFFFFFu, 1.0f, "Ent:%d Eff:%d", snapshot.loadedEntityCount,
                      snapshot.loadedEffectCount);

    const double dynTotalMb = static_cast<double>(snapshot.dynamicMemBytes[0] + snapshot.dynamicMemBytes[1] +
                                                  snapshot.dynamicMemBytes[2] + snapshot.dynamicMemBytes[3]) /
                              kBytesPerMb;
    AppendOverlayLine(outLines, 200, 88, 0xFFFFFF00u, 1.0f, "Dyn:%.2fMB (P:%.2f M:%.2f E:%.2f O:%.2f)", dynTotalMb,
                      static_cast<double>(snapshot.dynamicMemBytes[0]) / kBytesPerMb,
                      static_cast<double>(snapshot.dynamicMemBytes[1]) / kBytesPerMb,
                      static_cast<double>(snapshot.dynamicMemBytes[2]) / kBytesPerMb,
                      static_cast<double>(snapshot.dynamicMemBytes[3]) / kBytesPerMb);

    const double assetTotalMb = static_cast<double>(snapshot.assetMemBytes[0] + snapshot.assetMemBytes[1] +
                                                    snapshot.assetMemBytes[2] + snapshot.assetMemBytes[3]) /
                                kBytesPerMb;
    AppendOverlayLine(outLines, 200, 103, 0xFF00FFFFu, 1.0f, "Res:%.2fMB (Tex:%.2f Geo:%.2f)", assetTotalMb,
                      static_cast<double>(snapshot.assetMemBytes[0]) / kBytesPerMb,
                      static_cast<double>(snapshot.assetMemBytes[1]) / kBytesPerMb);

    const double mapTotalMb = static_cast<double>(snapshot.bspMeshBytes + snapshot.bspAuxBytes) / kBytesPerMb;
    AppendOverlayLine(outLines, 200, 116, 0xFFFF00FFu, 1.0f, "Map:%.2fMB (Bsp:%d@%.2fMB Vtx:%.2fMB Lgt:%.2fMB)",
                      mapTotalMb, snapshot.bspBlockCount, static_cast<double>(snapshot.bspMeshBytes) / kBytesPerMb,
                      static_cast<double>(snapshot.vertexPoolBytes) / kBytesPerMb,
                      static_cast<double>(snapshot.lightmapBytes) / kBytesPerMb);

    AppendOverlayLine(outLines, 200, 132, 0xFFFF00FFu, 1.0f, "realtime frame :%.2f/%.2f",
                      static_cast<double>(snapshot.realtimeFrame), static_cast<double>(snapshot.frame30Ticks) / 30.0);

    for (std::size_t i = 0; i < snapshot.renderStages.size(); ++i)
    {
        const auto& s = snapshot.renderStages[i];
        AppendOverlayLine(outLines, 550, 148 + static_cast<std::int32_t>(i * 16u), 0xFFFFFFFFu, 1.0f,
                          "%31s:%6.1f,%5.2f%%", s.name.c_str(), static_cast<double>(s.timeMs),
                          static_cast<double>(s.percent));
    }

    if (snapshot.totalCpuTicks > 0)
    {
        for (std::size_t i = 0; i < snapshot.characterSamples.size(); ++i)
        {
            const auto& ch = snapshot.characterSamples[i];
            const float pct =
                static_cast<float>(static_cast<double>(ch.ticks) / static_cast<double>(snapshot.totalCpuTicks));
            AppendOverlayLine(outLines, 550, 500 + static_cast<std::int32_t>(i * 16u), 0xFFFFFFFFu, 1.0f,
                              "Character%d:%5.2f%%", static_cast<int>(ch.characterIndex), static_cast<double>(pct));
        }
    }

    AppendOverlayLine(outLines, 0, 0, 0xFFFFFFFFu, 1.0f, "FPS : %f", static_cast<double>(snapshot.fps));
    return outLines.size();
}

bool UpdateEquipObjectVisual(EquipObjectVisualState& state, std::int32_t actionState) noexcept
{
    // 1:1 sub_46FFB0 (.c:192297) -> sub_46F5B0 (.c:191940) -> sub_46F690 (.c:191982).
    if (state.ownerType == 8)
    {
        switch (actionState)
        {
        case 0:
        case 3:
            state.hasRenderFlag256 = true;
            break;
        case 1:
        case 2:
        case 4:
        case 5:
            state.hasRenderFlag256 = false;
            break;
        default:
            break;
        }
    }

    // 1:1 sub_46F690: pack attached equip talic effect ID ((talicTier << 20) | (part & 0xFF0FFFFF)) * 16 | 0x50000000 | a2
    const std::uint32_t tierField =
        ((static_cast<std::uint32_t>(state.talicTier) << 20u) | (state.slotPartId & 0xFF0FFFFFu)) * 16u;
    state.attachedEffectId = static_cast<std::uint32_t>(actionState) | tierField | 0x50000000u;

    // 1:1 sub_46F5B0: resolve animation clip with fallback to clip 0.
    std::int32_t resolvedAction = actionState;
    const bool hasClip =
        (resolvedAction >= 0 && resolvedAction < 32 && ((state.availableClipMask & (1u << resolvedAction)) != 0u));
    if (!hasClip && resolvedAction != 0)
    {
        resolvedAction = 0;
    }
    const bool hasFallbackZero = ((state.availableClipMask & 1u) != 0u);
    if (!hasClip && !hasFallbackZero)
    {
        return false;
    }

    state.actionState = resolvedAction;
    state.activeClipId = resolvedAction;
    state.animStartFrame = 0u;
    state.animEndFrame = 160u;

    // 1:1 sub_46FFB0 lines 192341-192368: ownerType==8 facing-angle adjustment & dword_BE8EB8 toggle.
    if (state.ownerType == 8)
    {
        switch (actionState)
        {
        case 3:
            if (state.pendingTurnReverseFlag)
            {
                state.ownerYawDeg += state.facingOffsetDeg;
                state.pendingTurnReverseFlag = false;
            }
            break;
        case 4:
            state.pendingTurnReverseFlag = true;
            break;
        case 5:
            state.ownerYawDeg -= state.facingOffsetDeg;
            break;
        default:
            break;
        }
    }
    return true;
}

void BeginEquipVisualFade(EquipObjectVisualState& state, EquipVisualFadeMode mode,
                          std::uint8_t durationFrames) noexcept
{
    // 1:1 sub_470280 (.c:192411): default duration = 60 when durationFrames == 0.
    state.fadeMode = mode;
    state.fadeDurationFrames = (durationFrames != 0u) ? durationFrames : 60u;
    state.fadeCurrentFrame = (mode == EquipVisualFadeMode::FadeOut) ? state.fadeDurationFrames : 0u;
}

void StepEquipVisualFade(EquipObjectVisualState& state) noexcept
{
    // 1:1 sub_470400 (.c:192431): step FadeOut / FadeIn alpha and bit-4 render flag.
    if (state.fadeMode != EquipVisualFadeMode::FadeOut && state.fadeMode != EquipVisualFadeMode::FadeIn)
    {
        return;
    }
    if (state.fadeMode == EquipVisualFadeMode::FadeOut && state.fadeCurrentFrame > 0u)
    {
        if (--state.fadeCurrentFrame == 0u)
        {
            state.hasFadeFlag4 = false;
            state.alpha = 0.0f;
            state.fadeMode = EquipVisualFadeMode::Hidden;
            return;
        }
    }
    else if (state.fadeMode == EquipVisualFadeMode::FadeIn && state.fadeCurrentFrame < state.fadeDurationFrames)
    {
        if (++state.fadeCurrentFrame >= state.fadeDurationFrames)
        {
            state.fadeCurrentFrame = state.fadeDurationFrames;
            state.hasFadeFlag4 = false;
            state.fadeMode = EquipVisualFadeMode::Visible;
            state.alpha = 1.0f;
            return;
        }
    }
    const float denom = static_cast<float>((std::max)(std::uint8_t{1u}, state.fadeDurationFrames));
    state.alpha = static_cast<float>(state.fadeCurrentFrame) / denom;
    state.hasFadeFlag4 = true;
}
} // namespace synaptix::render
