#include "assets/EffectTimelineEvaluator.h"

#include <algorithm>
#include <cmath>

namespace synaptix::assets
{
namespace
{
// Deterministic SplitMix32-style hash returning [0.0f, 1.0f] for reproducible `rand(min,max)` evaluation.
float DeterministicUnit(std::uint32_t seed, std::uint32_t particleIndex, std::uint32_t channelSalt) noexcept
{
    std::uint32_t h = seed ^ (particleIndex * 0x9E3779B9u) ^ (channelSalt * 0x85EBCA6Bu);
    h ^= (h >> 16u);
    h *= 0x7FEB352Du;
    h ^= (h >> 15u);
    h *= 0x846CA68Bu;
    h ^= (h >> 16u);
    return static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x00FFFFFFu);
}

float SampleRange(const ParticleRange& range, std::uint32_t seed, std::uint32_t particleIndex,
                  std::uint32_t channelSalt) noexcept
{
    if (std::fabs(range.max - range.min) <= 1e-6f)
    {
        return range.min;
    }
    const float u = DeterministicUnit(seed, particleIndex, channelSalt);
    return range.min + (range.max - range.min) * u;
}

template <class Predicate, class Getter>
float EvaluateScalarTrack(const ParticleScript& script, float localTime, float startValue, Predicate hasKey,
                          Getter getKey) noexcept
{
    float prevT = 0.0f;
    float prevV = startValue;
    bool hasNext = false;
    float nextT = 0.0f;
    float nextV = startValue;

    for (std::size_t i = 0; i < script.keyframes.size(); ++i)
    {
        const ParticleKeyframe& kf = script.keyframes[i];
        if (!hasKey(kf))
        {
            continue;
        }
        const float v = getKey(kf, i);
        if (kf.time <= localTime)
        {
            if (kf.time >= prevT)
            {
                prevT = kf.time;
                prevV = v;
            }
        }
        else if (!hasNext || kf.time < nextT)
        {
            hasNext = true;
            nextT = kf.time;
            nextV = v;
        }
    }

    if (!hasNext)
    {
        return prevV;
    }
    const float span = nextT - prevT;
    if (span <= 1e-6f)
    {
        return nextV;
    }
    const float frac = std::clamp((localTime - prevT) / span, 0.0f, 1.0f);
    return prevV + (nextV - prevV) * frac;
}

std::array<float, 3> EvaluateColorTrack(const ParticleScript& script, float localTime) noexcept
{
    std::array<float, 3> out{};
    for (std::size_t ch = 0; ch < 3u; ++ch)
    {
        const float raw = EvaluateScalarTrack(
            script, localTime, script.startColor[ch],
            [](const ParticleKeyframe& kf) { return kf.hasColor; },
            [ch](const ParticleKeyframe& kf, std::size_t) { return kf.color[ch]; });
        out[ch] = std::clamp(raw / 255.0f, 0.0f, 1.0f);
    }
    return out;
}
} // namespace

ParticleTimelineSample EvaluateParticleSpt(const ParticleScript& script, float elapsedSec,
                                           std::uint32_t particleIndex, std::uint32_t seed) noexcept
{
    ParticleTimelineSample out{};
    if (!std::isfinite(elapsedSec) || elapsedSec < 0.0f)
    {
        return out;
    }

    const float liveTime = (script.liveTime > 1e-5f) ? script.liveTime : 1.0f;
    const float speed = (script.timeSpeed > 1e-5f) ? script.timeSpeed : 1.0f;

    // Stagger particle start deterministically when `start_time_range > 0` or `num > 1` (matches sub_8C8540).
    float phaseOffset = 0.0f;
    if (script.startTimeRange > 1e-5f && particleIndex > 0u)
    {
        phaseOffset = DeterministicUnit(seed, particleIndex, 101u) * script.startTimeRange;
    }
    const float shiftedTime = elapsedSec * speed - phaseOffset;
    if (shiftedTime < 0.0f)
    {
        return out;
    }

    float localTime = shiftedTime;
    if (script.alwaysLive)
    {
        localTime = std::fmod(shiftedTime, liveTime);
        out.active = true;
    }
    else
    {
        if (shiftedTime > liveTime)
        {
            out.active = false;
            out.localTime = liveTime;
            out.normalizedLife = 1.0f;
            out.alpha = 0.0f;
            return out;
        }
        out.active = true;
    }

    out.localTime = localTime;
    out.normalizedLife = std::clamp(localTime / liveTime, 0.0f, 1.0f);

    const float s0 = SampleRange(script.startScale, seed, particleIndex, 1u);
    const float a0 = SampleRange(script.startAlpha, seed, particleIndex, 2u);
    const float zr0 = SampleRange(script.startZRot, seed, particleIndex, 3u);
    const float yr0 = SampleRange(script.startYRot, seed, particleIndex, 4u);

    out.scale = (std::max)(0.0f, EvaluateScalarTrack(
        script, localTime, s0,
        [](const ParticleKeyframe& kf) { return kf.hasScale; },
        [&](const ParticleKeyframe& kf, std::size_t idx)
        { return SampleRange(kf.scale, seed, particleIndex, static_cast<std::uint32_t>(10u + idx)); }));

    const float rawAlpha = EvaluateScalarTrack(
        script, localTime, a0,
        [](const ParticleKeyframe& kf) { return kf.hasAlpha; },
        [&](const ParticleKeyframe& kf, std::size_t idx)
        { return SampleRange(kf.alpha, seed, particleIndex, static_cast<std::uint32_t>(200u + idx)); });
    out.alpha = std::clamp(rawAlpha / 255.0f, 0.0f, 1.0f);

    if (script.flicker && script.flickerTime > 1e-5f)
    {
        constexpr float kTwoPi = 6.28318530718f;
        const float wave = 0.5f + 0.5f * std::sin((localTime / script.flickerTime) * kTwoPi);
        const float minFlicker = std::clamp(script.flickerAlpha / 255.0f, 0.0f, 1.0f);
        out.alpha *= (minFlicker + (1.0f - minFlicker) * wave);
    }

    out.color = EvaluateColorTrack(script, localTime);

    out.zRotDeg = EvaluateScalarTrack(
        script, localTime, zr0,
        [](const ParticleKeyframe& kf) { return kf.hasZRot; },
        [&](const ParticleKeyframe& kf, std::size_t idx)
        { return SampleRange(kf.zRot, seed, particleIndex, static_cast<std::uint32_t>(400u + idx)); });

    out.yRotDeg = EvaluateScalarTrack(
        script, localTime, yr0,
        [](const ParticleKeyframe& kf) { return kf.hasYRot; },
        [&](const ParticleKeyframe& kf, std::size_t idx)
        { return SampleRange(kf.yRot, seed, particleIndex, static_cast<std::uint32_t>(600u + idx)); });

    const core::Vec3 curPower{
        EvaluateScalarTrack(script, localTime, script.startPower.x,
                            [](const ParticleKeyframe& kf) { return kf.hasPower; },
                            [](const ParticleKeyframe& kf, std::size_t) { return kf.power.x; }),
        EvaluateScalarTrack(script, localTime, script.startPower.y,
                            [](const ParticleKeyframe& kf) { return kf.hasPower; },
                            [](const ParticleKeyframe& kf, std::size_t) { return kf.power.y; }),
        EvaluateScalarTrack(script, localTime, script.startPower.z,
                            [](const ParticleKeyframe& kf) { return kf.hasPower; },
                            [](const ParticleKeyframe& kf, std::size_t) { return kf.power.z; }),
    };

    const float halfT2 = 0.5f * localTime * localTime;
    out.localOffset = {
        curPower.x * localTime + script.gravity.x * halfT2,
        curPower.y * localTime + script.gravity.y * halfT2,
        curPower.z * localTime + script.gravity.z * halfT2,
    };
    return out;
}

MagicTrackTimelineSample EvaluateMagicTrackSpt(const MagicTrackScript& script, float elapsedSec,
                                               float defaultDurationSec)
{
    MagicTrackTimelineSample out{};
    if (!std::isfinite(elapsedSec) || elapsedSec < 0.0f)
    {
        return out;
    }

    if (script.quakeTime > 1e-5f && elapsedSec <= script.quakeTime)
    {
        out.quakeActive = true;
        const float decay = 1.0f - std::clamp(elapsedSec / script.quakeTime, 0.0f, 1.0f);
        out.quakeIntensity = (std::max)(0.0f, script.quakeDensity * decay);
    }

    const float fallbackDur = (std::isfinite(defaultDurationSec) && defaultDurationSec > 1e-4f) ? defaultDurationSec : 1.0f;
    out.activeSpawns.reserve(script.spawns.size());

    for (std::size_t i = 0; i < script.spawns.size(); ++i)
    {
        const MagicTrackSpawn& sp = script.spawns[i];
        if (elapsedSec < sp.time)
        {
            continue;
        }
        const float age = elapsedSec - sp.time;
        const float appearDur = (std::max)(0.0f, sp.alphaAppear);
        const float disappearDur = (std::max)(0.0f, sp.alphaDisappear);
        const float totalDur = (disappearDur > 1e-5f) ? (appearDur + disappearDur) : (std::max)(fallbackDur, appearDur);
        if (age > totalDur)
        {
            continue;
        }

        float envAlpha = std::clamp(sp.alpha, 0.0f, 1.0f);
        if (appearDur > 1e-5f && age < appearDur)
        {
            envAlpha *= std::clamp(age / appearDur, 0.0f, 1.0f);
        }
        else if (disappearDur > 1e-5f && age > totalDur - disappearDur)
        {
            const float rem = (totalDur - age) / disappearDur;
            envAlpha *= std::clamp(rem, 0.0f, 1.0f);
        }

        MagicTrackActiveSpawn active{};
        active.spawnIndex = i;
        active.entityId = sp.entityId;
        active.ageSec = age;
        active.position = sp.position;
        active.scale = sp.scale;
        active.color = {
            static_cast<float>(sp.color[0]) / 255.0f,
            static_cast<float>(sp.color[1]) / 255.0f,
            static_cast<float>(sp.color[2]) / 255.0f,
        };
        active.alpha = envAlpha;
        active.yAngleDeg = sp.yAngleDeg;
        active.dynamicLight = sp.dynamicLight;
        out.activeSpawns.push_back(active);
    }
    return out;
}

void CollectMagicTrackSpawnEvents(const MagicTrackScript& script, float prevElapsedSec, float currElapsedSec,
                                  std::vector<std::size_t>& outSpawnIndices)
{
    outSpawnIndices.clear();
    if (!std::isfinite(currElapsedSec) || currElapsedSec < 0.0f || currElapsedSec < prevElapsedSec)
    {
        return;
    }
    for (std::size_t i = 0; i < script.spawns.size(); ++i)
    {
        const float t = script.spawns[i].time;
        if (t > prevElapsedSec && t <= currElapsedSec)
        {
            outSpawnIndices.push_back(i);
        }
    }
}
} // namespace synaptix::assets
