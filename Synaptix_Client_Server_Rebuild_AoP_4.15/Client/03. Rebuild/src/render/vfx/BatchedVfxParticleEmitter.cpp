#include "render/BatchedVfxRenderer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synaptix::render
{
namespace
{
float NextUnitRand(std::uint32_t& state) noexcept
{
    state = state * 1664525u + 1013904223u;
    return static_cast<float>((state >> 8u) & 0xFFFFu) / 65535.0f;
}

core::Vec3 TransformVec3ByMat(const core::Vec3& v, const core::Mat4& m, bool isPoint) noexcept
{
    const float w = isPoint ? 1.0f : 0.0f;
    return core::Vec3{
        v.x * m.m[0] + v.y * m.m[4] + v.z * m.m[8] + w * m.m[12],
        v.x * m.m[1] + v.y * m.m[5] + v.z * m.m[9] + w * m.m[13],
        v.x * m.m[2] + v.y * m.m[6] + v.z * m.m[10] + w * m.m[14],
    };
}
} // namespace

void ParticleEmitterInstance::Reset(const ParticleEmitterDesc& desc)
{
    desc_ = desc;
    desc_.maxParticles = std::clamp(desc_.maxParticles, 1u, 512u);
    desc_.timeSpeed = (std::max)(0.05f, desc_.timeSpeed);
    desc_.lifetimeSec = (std::max)(0.05f, desc_.lifetimeSec);
    desc_.emitIntervalSec = (std::max)(0.002f, desc_.emitIntervalSec);
    particles_.assign(desc_.maxParticles, RuntimeParticleState{});
    elapsedSec_ = 0.0f;
    emitCooldown_ = 0.0f;
    jitterOffset_ = 0.0f;
    activeCount_ = 0u;
    rngState_ = 0x51A7BEEFu;
}

float ParticleEmitterInstance::EffectiveLifetime() const noexcept
{
    return desc_.lifetimeSec / (std::max)(0.05f, desc_.timeSpeed);
}

std::uint32_t ParticleEmitterInstance::Step(float dtSeconds, const core::Vec3& originPos,
                                            const core::Mat4* worldTransform)
{
    if (particles_.empty())
    {
        Reset(desc_);
    }

    // 1:1 sub_8F7480 special modes (case 4 attractor lifetime, case 5 velocity ray scale).
    float velocityScale = 1.0f;
    if (desc_.specialMode == 4u || desc_.specialMode == 5u)
    {
        const float dx = desc_.attractorPos.x - originPos.x;
        const float dy = desc_.attractorPos.y - originPos.y;
        const float dz = desc_.attractorPos.z - originPos.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (desc_.specialMode == 4u)
        {
            desc_.lifetimeSec = (std::max)(0.1f, dist);
        }
        else
        {
            velocityScale = (std::max)(0.05f, dist / 10.0f);
        }
    }

    // 1:1 sub_8F6890 (RF_Online_415.bin.c:776598-776745): clamp dt * timeSpeed <= 1.0
    float dt = std::clamp(dtSeconds, 0.0f, 1.0f);
    if (dt * desc_.timeSpeed > 1.0f)
    {
        dt = 1.0f / desc_.timeSpeed;
    }

    elapsedSec_ += dt;
    if (desc_.flags != 0u)
    {
        emitCooldown_ -= dt;
    }

    const float effLife = EffectiveLifetime();
    const float clampedEmissionScale = std::clamp(desc_.emissionRateScale, -2.0f, 0.95f);
    const float emitPeriod = (1.0f - clampedEmissionScale) * desc_.emitIntervalSec;

    std::uint32_t active = 0u;
    for (std::size_t idx = 0; idx < particles_.size(); ++idx)
    {
        RuntimeParticleState& p = particles_[idx];
        if (p.active)
        {
            p.ageSec += dt;
            if (p.ageSec <= effLife)
            {
                ++active;
                // Physics step matching sub_8C6E70 / sub_8C6AA0
                p.vel.x += desc_.gravity.x * dt;
                p.vel.y += desc_.gravity.y * dt;
                p.vel.z += desc_.gravity.z * dt;
                p.pos.x += p.vel.x * dt;
                p.pos.y += p.vel.y * dt;
                p.pos.z += p.vel.z * dt;
                if ((desc_.flags & kParticleFlagJitter) != 0u)
                {
                    const float jitter = (NextUnitRand(p.seed) - 0.5f) * desc_.jitterAmplitude * dt * 30.0f;
                    p.pos.x += jitter;
                    p.pos.z -= jitter;
                }
            }
            else
            {
                p.active = false;
                while (p.ageSec > effLife)
                {
                    p.ageSec -= effLife;
                }
            }
        }

        if ((desc_.flags & kParticleFlagStopped) != 0u)
        {
            continue;
        }
        if ((desc_.flags & kParticleFlagTimedStop) != 0u && elapsedSec_ > desc_.maxDurationSec)
        {
            if (idx + 1u == particles_.size())
            {
                desc_.flags |= kParticleFlagStopped;
            }
            continue;
        }

        if (!p.active && (emitCooldown_ + jitterOffset_) < 0.0f)
        {
            const float overTime = -(emitCooldown_ + jitterOffset_);
            if (emitCooldown_ + dt < 0.0f && dt > 1.0e-5f)
            {
                const std::int64_t remScaled =
                    static_cast<std::int64_t>(emitCooldown_ * 65536.0f) %
                    (std::max)(static_cast<std::int64_t>(1), static_cast<std::int64_t>(dt * 65536.0f));
                emitCooldown_ = static_cast<float>(remScaled) * 0.0000152587890625f;
            }

            // Initialize velocity & transform (sub_8C73D0)
            core::Vec3 localVel{
                (desc_.velocityMin.x + NextUnitRand(rngState_) * (desc_.velocityMax.x - desc_.velocityMin.x)) *
                    velocityScale,
                (desc_.velocityMin.y + NextUnitRand(rngState_) * (desc_.velocityMax.y - desc_.velocityMin.y)) *
                    velocityScale,
                (desc_.velocityMin.z + NextUnitRand(rngState_) * (desc_.velocityMax.z - desc_.velocityMin.z)) *
                    velocityScale,
            };
            if ((desc_.flags & kParticleFlagWorldTransform) != 0u && worldTransform != nullptr)
            {
                localVel = TransformVec3ByMat(localVel, *worldTransform, false);
            }

            p.vel = localVel;
            p.pos = core::Vec3{originPos.x + localVel.x * overTime, originPos.y + localVel.y * overTime,
                               originPos.z + localVel.z * overTime};
            p.ageSec = (std::max)(0.0f, overTime);
            p.seed = rngState_ ^ static_cast<std::uint32_t>(idx * 2654435761u);
            p.active = true;
            ++active;

            // Spatial interpolation along emit trajectory toward youngest active particle (sub_8F6890 .c:776691)
            float youngestAge = 100000.0f;
            std::size_t youngestIdx = particles_.size();
            for (std::size_t other = 0; other < particles_.size(); ++other)
            {
                if (other != idx && particles_[other].active && particles_[other].ageSec < youngestAge)
                {
                    youngestAge = particles_[other].ageSec;
                    youngestIdx = other;
                }
            }
            if (youngestIdx < particles_.size())
            {
                const float dx = particles_[youngestIdx].pos.x - p.pos.x;
                const float dy = particles_[youngestIdx].pos.y - p.pos.y;
                const float dz = particles_[youngestIdx].pos.z - p.pos.z;
                const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                const float denom = emitPeriod - (emitCooldown_ + jitterOffset_);
                if (dist > 1.0e-4f && std::abs(denom) > 1.0e-5f)
                {
                    const float stepMag = -(dist * (emitCooldown_ + jitterOffset_)) / denom;
                    p.pos.x += (dx / dist) * stepMag;
                    p.pos.y += (dy / dist) * stepMag;
                    p.pos.z += (dz / dist) * stepMag;
                }
            }

            emitCooldown_ += emitPeriod;
            jitterOffset_ = (NextUnitRand(rngState_) - 0.5f) * desc_.jitterAmplitude * (1.0f - clampedEmissionScale);
            if ((desc_.flags & kParticleFlagBurstOnce) != 0u && idx + 1u == particles_.size())
            {
                desc_.flags |= kParticleFlagStopped;
            }
        }
    }

    activeCount_ = active;
    return activeCount_;
}

void ParticleEmitterInstance::AppendInstances(std::vector<VfxQuadInstance>& out) const
{
    if (activeCount_ == 0u)
    {
        return;
    }
    const float effLife = EffectiveLifetime();
    out.reserve(out.size() + activeCount_);
    for (const RuntimeParticleState& p : particles_)
    {
        if (!p.active)
        {
            continue;
        }
        const float prog = std::clamp(p.ageSec / effLife, 0.0f, 1.0f);
        VfxQuadInstance q{};
        q.x = p.pos.x;
        q.y = p.pos.y;
        q.z = p.pos.z;
        q.size = desc_.startSize + (desc_.endSize - desc_.startSize) * prog;
        q.r = desc_.colorStart[0] + (desc_.colorEnd[0] - desc_.colorStart[0]) * prog;
        q.g = desc_.colorStart[1] + (desc_.colorEnd[1] - desc_.colorStart[1]) * prog;
        q.b = desc_.colorStart[2] + (desc_.colorEnd[2] - desc_.colorStart[2]) * prog;
        q.a = desc_.colorStart[3] + (desc_.colorEnd[3] - desc_.colorStart[3]) * prog;
        q.kind = static_cast<std::uint32_t>(desc_.visualKind);
        q.progress = prog;
        out.push_back(q);
    }
}

std::uint32_t StepBoneAttachedParticles(BoneParticleAttachmentSlot& slot, float dtSeconds, const core::Vec3& actorPos,
                                        float yawDegrees, const core::Mat4& boneTransform,
                                        std::vector<VfxQuadInstance>& outVfx)
{
    // 1:1 sub_8F5070 / sub_8F5910 (RF_Online_415.bin.c:775664-775705): rotate around yaw + bone offset + actor pos
    constexpr float kDegToRad = 3.14159265f / 180.0f;
    const float rad = (180.0f - yawDegrees) * kDegToRad;
    const float s = std::sin(rad);
    const float c = std::cos(rad);
    core::Mat4 worldMat = boneTransform;
    // Apply horizontal yaw alignment into basis + translation
    const core::Vec3 rotatedOffset{
        slot.localOffset.x * c - slot.localOffset.z * s,
        slot.localOffset.y,
        slot.localOffset.x * s + slot.localOffset.z * c,
    };
    const core::Vec3 worldOrigin{
        actorPos.x + boneTransform.m[12] + rotatedOffset.x,
        actorPos.y + boneTransform.m[13] + rotatedOffset.y,
        actorPos.z + boneTransform.m[14] + rotatedOffset.z,
    };
    worldMat.m[12] = 0.0f;
    worldMat.m[13] = 0.0f;
    worldMat.m[14] = 0.0f;

    std::uint32_t totalActive = 0u;
    for (std::size_t i = 0; i < slot.emitters.size(); ++i)
    {
        if (!slot.emitterEnabled[i])
        {
            continue;
        }
        totalActive += slot.emitters[i].Step(dtSeconds, worldOrigin, &worldMat);
        slot.emitters[i].AppendInstances(outVfx);
    }
    return totalActive;
}
} // namespace synaptix::render
