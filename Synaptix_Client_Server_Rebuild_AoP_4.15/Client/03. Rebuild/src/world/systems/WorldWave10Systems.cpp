#include "world/WorldWave10Systems.h"

#include <algorithm>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 1. CNpc Click Interaction Gatekeeper (sub_460FA0 .c:183914)
// ---------------------------------------------------------------------------
NpcClickGateResult EvaluateNpcClickInteraction(const NpcClickContext& ctx) noexcept
{
    NpcClickGateResult out{};
    if (ctx.npcSerial == 0u)
    {
        return out;
    }

    const bool raceAllowed = (ctx.npcRaceCode == 255u) ||
                             ((ctx.localRaceMask & static_cast<std::uint8_t>(1u << (ctx.npcRaceCode % 8u))) != 0u) ||
                             (ctx.localRaceMask == static_cast<std::uint8_t>(2u * ctx.npcRaceCode));
    if (!raceAllowed)
    {
        out.errorStringId = 0x13Cu; // sub_460FA0 (.c:184024)
        return out;
    }

    if (ctx.hasBlockingModalUi)
    {
        return out;
    }

    std::uint8_t activeButtons = 0u;
    for (std::size_t i = 0u; i < ctx.rawButtonCodes.size(); ++i)
    {
        const std::uint8_t code = ctx.rawButtonCodes[i];
        out.buttonCodes[i] = code;
        if (code != 0u)
        {
            ++activeButtons;
        }
    }
    out.buttonCount = activeButtons;

    for (std::uint8_t i = 0u; i < activeButtons; ++i)
    {
        bool enabled = true;
        const std::uint8_t code = out.buttonCodes[i];
        switch (code)
        {
        case 6u:
            if (ctx.inGuild)
            {
                enabled = false;
            }
            else
            {
                out.triggeredGuildMissingMsg = true;
            }
            break;
        case 0xFu:
            if (ctx.subRaceRestricted)
            {
                enabled = false;
            }
            break;
        case 0x10u:
            enabled = false;
            if (!ctx.inGuild)
            {
                out.triggeredGuildMissingMsg = true;
            }
            break;
        case 0x12u:
            if (!ctx.inGuild)
            {
                enabled = false;
            }
            break;
        case 0x21u:
            if (ctx.inGuild && ctx.guildRank == 5u)
            {
                out.triggeredGuildMasterSync = true;
            }
            enabled = false;
            break;
        case 0x24u:
            enabled = true;
            break;
        case 0x34u:
        case 0x5Fu:
            if (!ctx.siegeOrChipWarAllowed)
            {
                enabled = false;
            }
            break;
        default:
            break;
        }
        out.buttonEnabled[i] = enabled;
    }

    out.openedDialog = true;
    out.selectedNpcSerial = ctx.npcSerial;
    out.merchantIndex = ctx.npcMerchantIndex;
    return out;
}

// ---------------------------------------------------------------------------
// 2. Set-Item Effect Tracker (sub_470E30 .c:192758)
// ---------------------------------------------------------------------------
void SetItemEffectTracker::RegisterSetDef(const SetItemDef& def)
{
    for (SetItemDef& existing : defs_)
    {
        if (existing.setId == def.setId)
        {
            existing = def;
            return;
        }
    }
    defs_.push_back(def);
}

std::size_t SetItemEffectTracker::ApplyEquipChange(std::uint8_t /*equipSlotKind*/, std::uint32_t pieceGroupMask,
                                                   bool equipping)
{
    for (const SetItemDef& def : defs_)
    {
        if (!def.raceCompatible || (def.pieceMaskRequired & pieceGroupMask) == 0u)
        {
            continue;
        }
        auto it = std::find_if(activeSets_.begin(), activeSets_.end(),
                               [&](const ActiveSetSlot& slot) { return slot.setId == def.setId; });
        if (it == activeSets_.end() && equipping && activeSets_.size() < kMaxActiveSets)
        {
            activeSets_.push_back(ActiveSetSlot{def.setId, 0u, def.requiredPieces, false});
            it = std::prev(activeSets_.end());
        }
        if (it != activeSets_.end())
        {
            if (equipping)
            {
                it->equippedCount = (it->equippedCount < kMaxPieceCount) ? static_cast<std::uint8_t>(it->equippedCount + 1u)
                                                                       : kMaxPieceCount;
            }
            else if (it->equippedCount > 0u)
            {
                --it->equippedCount;
            }
            if (it->equippedCount == 0u)
            {
                activeSets_.erase(it);
            }
        }
    }

    for (ActiveSetSlot& slot : activeSets_)
    {
        slot.bonusActive = (slot.equippedCount >= slot.requiredPieces);
    }
    return activeSets_.size();
}

// ---------------------------------------------------------------------------
// 3. CUnitProc MAU Model-156 Thruster / Dust / Siege VFX (sub_764790)
// ---------------------------------------------------------------------------
MauModel156StepResult MauModel156FxState::Step(const MauModel156Input& in) noexcept
{
    MauModel156StepResult out{};
    if (in.actorKind != 6u || in.modelId != 156u)
    {
        return out;
    }

    if (in.moveSpeedRatio <= 0.0f)
    {
        activeThrusterSound_ = 0u;
    }
    else
    {
        if (activeThrusterSound_ == 0u)
        {
            activeThrusterSound_ = kThrusterSoundId;
            out.startChimeSoundId = 0x18C84u;
        }
        out.thrusterPlaying = true;
        out.thrusterSoundId = activeThrusterSound_;
    }

    const float clampedRatio = std::min(in.moveSpeedRatio, 0.2f);
    for (std::size_t i = 0u; i < 2u; ++i)
    {
        if (in.footHeightDelta[i] >= 1.0f)
        {
            footLatch_[i] = false;
        }
        else if (!footLatch_[i])
        {
            footLatch_[i] = true;
            ++out.footDustCount;
            out.footDustVfxId = kFootDustVfxId;
            out.screenQuakeStrength = std::max(out.screenQuakeStrength, clampedRatio * 6.0f);
        }
    }

    if (in.actionState == kSiegeActionId)
    {
        const std::uint32_t subMode = static_cast<std::uint32_t>(in.weaponSubMode & 0xFu);
        const std::uint32_t triggerMs = (subMode == 3u) ? 4000u : 5600u; // sub_764790 (.c:562511..562523)
        if (triggerMs > lastAttackFrameCursor_ && triggerMs <= in.animElapsedMs)
        {
            out.siegeAttackFired = true;
            out.siegeAttackSoundId = 3u * subMode + 101480u;
            out.siegePrimaryVfxId = (subMode << 24) | 0x201F09C2u;
            out.siegeSecondaryVfxId = (subMode << 24) | 0x202F09C2u;
            out.screenQuakeStrength = std::max(out.screenQuakeStrength, clampedRatio * 6.0f);
        }
        lastAttackFrameCursor_ = in.animElapsedMs;
    }
    else
    {
        lastAttackFrameCursor_ = 0u;
    }
    return out;
}

// ---------------------------------------------------------------------------
// 4. CSF_Manager Buff Slot & Low-Time Blink (sub_447260 / 448040 / 448B50)
// ---------------------------------------------------------------------------
void SfBuffSlotManager::Initialize(std::uint32_t nowMs) noexcept
{
    categories_[0].clear();
    categories_[1].clear();
    lastTickMs_ = nowMs;
}

int SfBuffSlotManager::UpsertSlot(std::uint8_t category, std::uint8_t effectCode, std::uint32_t effectId,
                                  std::uint8_t level, std::uint32_t durationMs, std::uint32_t nowMs)
{
    if (category >= 2u || effectId == 0u || durationMs == 0u)
    {
        return 0;
    }
    lastTickMs_ = nowMs;
    auto& slots = categories_[category];
    for (SfTimedSlot& s : slots)
    {
        if (s.effectCode == effectCode && s.effectId == effectId)
        {
            if (level < s.level)
            {
                return 0; // sub_448040 (.c:170555)
            }
            s.level = level;
            s.totalDurationMs = durationMs;
            s.remainingMs = durationMs;
            s.lowTimeBlink = false;
            return 2;
        }
    }
    if (slots.size() >= kMaxSlotsPerCategory)
    {
        slots.erase(slots.begin()); // sub_448040 (.c:170569)
    }
    slots.push_back(SfTimedSlot{category, effectCode, effectId, level, durationMs, durationMs, false});
    return 1;
}

std::vector<std::uint32_t> SfBuffSlotManager::StepTimers(std::uint32_t nowMs)
{
    std::vector<std::uint32_t> expired;
    const std::uint32_t dtMs = (nowMs >= lastTickMs_) ? (nowMs - lastTickMs_) : 0u;
    lastTickMs_ = nowMs;

    for (auto& slots : categories_)
    {
        for (std::size_t i = 0u; i < slots.size();)
        {
            SfTimedSlot& s = slots[i];
            s.remainingMs = (dtMs <= s.remainingMs) ? (s.remainingMs - dtMs) : 0u;
            if (s.remainingMs == 0u)
            {
                expired.push_back(s.effectId);
                slots.erase(slots.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            s.lowTimeBlink = (s.remainingMs <= (s.totalDurationMs / 10u)); // sub_448B50 (.c:170833)
            ++i;
        }
    }
    return expired;
}

const std::vector<SfTimedSlot>& SfBuffSlotManager::Slots(std::uint8_t category) const noexcept
{
    return categories_[category < 2u ? category : 0u];
}

std::size_t SfBuffSlotManager::TotalActiveSlots() const noexcept
{
    return categories_[0].size() + categories_[1].size();
}

// ---------------------------------------------------------------------------
// 5. CPlanetWar Lgt.R3T / .rvp / EXT.spt Asset Loader (sub_8FA720)
// ---------------------------------------------------------------------------
PlanetZoneAuxFiles ResolvePlanetZoneAuxFiles(const std::filesystem::path& baseMapStem, bool checkDisk)
{
    PlanetZoneAuxFiles out{};
    const std::string stem = baseMapStem.string();
    out.bspPath = std::filesystem::path(stem + ".bsp");
    out.lightmapPath = std::filesystem::path(stem + "Lgt.R3T");
    out.vertexPresetPath = std::filesystem::path(stem + ".rvp");
    out.extScriptPath = std::filesystem::path(stem + "EXT.spt");

    if (checkDisk)
    {
        std::error_code ec;
        out.hasBsp = std::filesystem::exists(out.bspPath, ec);
        out.hasLightmap = std::filesystem::exists(out.lightmapPath, ec);
        out.hasVertexPreset = std::filesystem::exists(out.vertexPresetPath, ec);
        out.hasExtScript = std::filesystem::exists(out.extScriptPath, ec);
    }
    return out;
}

// ---------------------------------------------------------------------------
// 6. CGP_MainGame Target Click, Ctrl-Click & Hotbar Execution (sub_5478F0..548770)
// ---------------------------------------------------------------------------
MainGameTargetClickResult EvaluateMainGameTargetClick(const MainGameTargetClickInput& in) noexcept
{
    MainGameTargetClickResult res{};
    if (in.clickedSerial == 0u || !in.localAlive)
    {
        return res;
    }

    if (in.actorKind == 2u) // NPC (sub_548380)
    {
        res.kind = MainGameClickOutcomeKind::NpcApproachOrDialog;
        res.targetSerial = in.clickedSerial;
        res.approachStopDist =
            (in.distanceToTarget <= in.npcInteractRadius) ? 0.0f : (in.distanceToTarget - in.npcInteractRadius + 2.0f);
        return res;
    }

    if (in.actorKind == 3u) // Ground ItemBox
    {
        if (in.targetAlive)
        {
            res.kind = MainGameClickOutcomeKind::LootItemBox;
            res.targetSerial = in.clickedSerial;
        }
        return res;
    }

    if (in.ctrlHeld) // sub_547B90 (.c:314609)
    {
        res.kind = MainGameClickOutcomeKind::CtrlFollowOrInspect;
        res.targetSerial = in.clickedSerial;
        return res;
    }

    if (!in.targetAlive)
    {
        return res;
    }

    if (in.currentSelectedSerial != in.clickedSerial)
    {
        res.kind = MainGameClickOutcomeKind::SelectTarget;
        res.targetSerial = in.clickedSerial;
        return res;
    }

    if (!in.combatMode)
    {
        res.enterCombatMode = true;
    }
    res.kind = MainGameClickOutcomeKind::AttackSelectedTarget;
    res.targetSerial = in.clickedSerial;
    return res;
}

HotbarExecOutcomeKind EvaluateHotbarSkillExecution(const HotbarSkillSlotInput& in) noexcept
{
    if (!in.inGameActive || !in.localAlive || !in.skillCooldownReady)
    {
        return HotbarExecOutcomeKind::Blocked;
    }
    if (in.isAttackActionOnly)
    {
        return (in.targetSerial != 0u) ? HotbarExecOutcomeKind::AutoAttackTarget
                                       : HotbarExecOutcomeKind::CastOnSelfOrGround;
    }
    if (in.targetSerial != 0u)
    {
        return HotbarExecOutcomeKind::CastOnTarget;
    }
    return in.selfCastAllowed ? HotbarExecOutcomeKind::CastOnSelfOrGround
                              : HotbarExecOutcomeKind::RequireTargetPrompt;
}

// ---------------------------------------------------------------------------
// 7. CCombat 'Damaged' Hit Feedback (sub_581F20 .c:347880)
// ---------------------------------------------------------------------------
std::vector<CombatDamagedFeedback> ProcessCombatDamagedFeedback(std::span<const CombatDamagedWireEntry> entries,
                                                                std::uint8_t attackTypeCode, bool isSkillOrForce)
{
    std::vector<CombatDamagedFeedback> out;
    out.reserve(entries.size());
    for (const CombatDamagedWireEntry& e : entries)
    {
        CombatDamagedFeedback fb{};
        fb.defenderSerial = e.defenderSerial;
        if (e.rawDamage == 65534u) // sub_581F20 (.c:347914)
        {
            fb.criticalMarker = true;
            fb.appliedDamage = 0u;
        }
        else
        {
            fb.appliedDamage = e.rawDamage;
        }
        if (isSkillOrForce && attackTypeCode != 4u && e.extraFlag == 1u)
        {
            fb.hasReflectDamage = true;
            fb.reflectDamage = e.reflectDamage;
        }
        fb.feedbackTag = "Damaged";
        out.push_back(std::move(fb));
    }
    return out;
}
} // namespace synaptix::world
