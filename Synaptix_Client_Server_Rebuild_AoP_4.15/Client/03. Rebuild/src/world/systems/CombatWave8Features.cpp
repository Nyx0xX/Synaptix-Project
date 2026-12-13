#include "world/CombatSystem.h"

#include <algorithm>

namespace synaptix::world
{
// CMagicTrackRuntime aura / weapon-glow playback sync (sub_76F3C0 .c:566557)
bool CombatSystem::AttachMagicTrack(std::uint32_t actorSerial, std::uint8_t trackSlot, std::uint32_t effectId,
                                      float durationSec)
{
    if (actorSerial == 0u || trackSlot >= kMaxActorMagicTracks || effectId == 0u)
    {
        return false;
    }
    const bool persistent = (durationSec <= 0.0f);
    for (MagicTrackSlot& slot : magicTracks_)
    {
        if (slot.actorSerial == actorSerial && slot.trackSlot == trackSlot)
        {
            slot.effectId = effectId;
            slot.remainingSec = persistent ? 0.0f : durationSec;
            slot.persistent = persistent;
            return true;
        }
    }
    magicTracks_.push_back(MagicTrackSlot{actorSerial, trackSlot, effectId, persistent ? 0.0f : durationSec,
                                          persistent});
    return true;
}

void CombatSystem::DetachMagicTrack(std::uint32_t actorSerial, std::uint8_t trackSlot) noexcept
{
    magicTracks_.erase(
        std::remove_if(magicTracks_.begin(), magicTracks_.end(),
                       [actorSerial, trackSlot](const MagicTrackSlot& s)
                       { return s.actorSerial == actorSerial && s.trackSlot == trackSlot; }),
        magicTracks_.end());
}

void CombatSystem::ClearActorMagicTracks(std::uint32_t actorSerial) noexcept
{
    magicTracks_.erase(
        std::remove_if(magicTracks_.begin(), magicTracks_.end(),
                       [actorSerial](const MagicTrackSlot& s) { return s.actorSerial == actorSerial; }),
        magicTracks_.end());
}

void CombatSystem::StepMagicTracks(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    for (std::size_t i = 0u; i < magicTracks_.size();)
    {
        MagicTrackSlot& s = magicTracks_[i];
        if (!s.persistent)
        {
            s.remainingSec -= dtSeconds;
            if (s.remainingSec <= 0.0f)
            {
                magicTracks_[i] = magicTracks_.back();
                magicTracks_.pop_back();
                continue;
            }
        }
        ++i;
    }
}

void CombatSystem::SetTutorialTarget(std::uint32_t targetSerial, std::uint32_t hp) noexcept
{
    tutorialTargetSerial_ = targetSerial;
    tutorialTargetHp_ = hp;
}

// Tutorial simulated attack / skill / force combat (sub_555610 .c:322018)
TutorialCombatResult CombatSystem::ExecuteTutorialCombat(TutorialAttackKind kind, std::uint32_t attackerSerial,
                                                           std::uint32_t seedRoll, EntityStore& store)
{
    TutorialCombatResult res{};
    if (tutorialTargetSerial_ == 0u || tutorialTargetHp_ == 0u)
    {
        return res;
    }

    // Native sub_555610 damage ranges: case 1 = 200..209, case 2/3 = 300..349
    std::uint32_t dmg = 200u;
    if (kind == TutorialAttackKind::Normal)
    {
        dmg = 200u + (seedRoll % 10u);
    }
    else
    {
        dmg = 300u + (seedRoll % 50u);
    }

    tutorialTargetHp_ = (tutorialTargetHp_ > dmg) ? (tutorialTargetHp_ - dmg) : 0u;
    ++tutorialStepCount_;

    res.triggered = true;
    res.damage = dmg;
    res.targetRemainingHp = tutorialTargetHp_;
    res.tutorialStep = tutorialStepCount_;
    res.targetKilled = (tutorialTargetHp_ == 0u);

    const net::AttackDamageEntry hitEntry{0u, tutorialTargetSerial_, dmg, false, 0u};
    if (kind == TutorialAttackKind::Force)
    {
        net::AttackForceResult forceEv{};
        forceEv.attackerSerial = attackerSerial;
        forceEv.damages.push_back(hitEntry);
        OnAttackForce(forceEv, store);
    }
    else if (kind == TutorialAttackKind::Skill)
    {
        net::AttackSkillResult skillEv{};
        skillEv.attackerSerial = attackerSerial;
        skillEv.damages.push_back(hitEntry);
        OnAttackSkill(skillEv, store);
    }
    else
    {
        net::AttackGenResult genEv{};
        genEv.attackerSerial = attackerSerial;
        genEv.damages.push_back(hitEntry);
        OnAttackGen(genEv, store);
    }

    if (res.targetKilled)
    {
        OnActorDie(tutorialTargetSerial_, store);
    }
    return res;
}
} // namespace synaptix::world
