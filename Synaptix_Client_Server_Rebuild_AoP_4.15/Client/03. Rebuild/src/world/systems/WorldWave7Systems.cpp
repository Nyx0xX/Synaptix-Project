#include "world/WorldWave7Systems.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace synaptix::world
{
namespace
{
[[nodiscard]] std::string ToLowerAscii(std::string_view s)
{
    std::string out(s);
    for (char& ch : out)
    {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

[[nodiscard]] std::string_view TrimLeft(std::string_view s) noexcept
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
    {
        s.remove_prefix(1);
    }
    return s;
}
} // namespace

void ChatCommandRouter::SetLastWhisperSender(std::string_view senderName)
{
    if (!senderName.empty())
    {
        lastWhisperSender_.assign(senderName);
    }
}

// Mirrors ChatSystem::*ChatAction dispatchers (sub_434090..sub_435310 in RF_Online_415.bin.c)
ChatRouteResult ChatCommandRouter::ParseAndValidate(std::string_view input, const ChatRouterContext& ctx) const
{
    ChatRouteResult res{};
    input = TrimLeft(input);
    if (input.empty())
    {
        return res;
    }

    if (input.front() != '/')
    {
        res.valid = true;
        res.kind = ChatSlashKind::Local;
        res.body.assign(input);
        return res;
    }

    const std::size_t sp = input.find(' ');
    const std::string cmd = ToLowerAscii((sp == std::string_view::npos) ? input : input.substr(0, sp));
    const std::string_view rest = (sp == std::string_view::npos) ? std::string_view{} : TrimLeft(input.substr(sp + 1u));

    if (cmd == "/p")
    {
        // sub_4341A0 / sub_4341F0 (.c:159487)
        res.kind = ChatSlashKind::Party;
        res.valid = ctx.inParty && !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/g")
    {
        // sub_434250 / sub_4342A0 (.c:159515)
        res.kind = ChatSlashKind::Guild;
        res.valid = ctx.inGuild && !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/r")
    {
        // sub_434300 / sub_434350 (.c:159543)
        res.kind = ChatSlashKind::Race;
        res.valid = !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/all")
    {
        // sub_434840 (.c:159799)
        res.kind = ChatSlashKind::All;
        res.valid = !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/t")
    {
        // sub_434890 / sub_4348F0 (.c:159815 / .c:159828): >= level 30 (0x1E)
        res.kind = ChatSlashKind::Trade;
        if (ctx.playerLevel < 30u)
        {
            res.errorStringId = 0xA83u;
            return res;
        }
        res.valid = !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/map")
    {
        // sub_434510 / sub_434560 (.c:159649)
        res.kind = ChatSlashKind::Map;
        res.valid = !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/w")
    {
        // sub_434F50 / sub_435150 (.c:160098 / .c:160186)
        res.kind = ChatSlashKind::Whisper;
        const std::size_t nameEnd = rest.find(' ');
        if (nameEnd == std::string_view::npos)
        {
            return res;
        }
        res.targetName.assign(rest.substr(0, nameEnd));
        const std::string_view msg = TrimLeft(rest.substr(nameEnd + 1u));
        res.body.assign(msg);
        res.valid = !res.targetName.empty() && !res.body.empty();
        return res;
    }
    if (cmd == "/re")
    {
        // sub_435210 / sub_435250 (.c:160219 / .c:160230)
        res.kind = ChatSlashKind::LastWhisper;
        res.targetName = lastWhisperSender_;
        res.body.assign(rest);
        res.valid = !lastWhisperSender_.empty() && !res.body.empty();
        return res;
    }
    if (cmd == "/order")
    {
        // sub_434440 / sub_434490 (.c:159617): <= 48 bytes race order
        res.kind = ChatSlashKind::RaceOrder;
        if (rest.empty() || rest.size() > 48u || ctx.councilRank == 0u)
        {
            res.errorStringId = 0x795u;
            return res;
        }
        res.valid = true;
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/boss")
    {
        // sub_4345F0 / sub_434640 (.c:159710): rank >= 2
        res.kind = ChatSlashKind::RaceBoss;
        if (ctx.councilRank < 2u || rest.empty())
        {
            res.errorStringId = 0x80Cu;
            return res;
        }
        res.valid = true;
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/senate")
    {
        // sub_4346B0 / sub_434700 (.c:159745)
        res.kind = ChatSlashKind::GuildSenate;
        if (ctx.guildSenateRank == 0u || rest.empty())
        {
            res.errorStringId = 0x80Eu;
            return res;
        }
        res.valid = true;
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/rep")
    {
        // sub_434790 (.c:159769)
        res.kind = ChatSlashKind::Representative;
        res.valid = !rest.empty() && (ctx.councilRank > 0u || ctx.guildSenateRank > 0u);
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/notice")
    {
        // sub_434B10 (.c:159915)
        res.kind = ChatSlashKind::GmNotice;
        res.valid = ctx.isGm && !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/vote")
    {
        // sub_4343A0 (.c:159572)
        res.kind = ChatSlashKind::Vote;
        res.valid = !rest.empty();
        res.body.assign(rest);
        return res;
    }
    if (cmd == "/invite")
    {
        // sub_434C60 / sub_434CB0 (.c:159981): self-invite guard
        res.kind = ChatSlashKind::PartyRemoteInvite;
        res.targetName.assign(rest);
        if (res.targetName.empty() || ToLowerAscii(res.targetName) == ToLowerAscii(ctx.selfName))
        {
            res.errorStringId = 0xA86u;
            return res;
        }
        res.valid = true;
        return res;
    }
    if (cmd == "/reprimand")
    {
        // sub_434D10 (.c:160016): sanction type 1..3 + target name
        res.kind = ChatSlashKind::Reprimand;
        const std::size_t arg1End = rest.find(' ');
        if (arg1End == std::string_view::npos)
        {
            res.errorStringId = 0xC08u;
            return res;
        }
        const std::string_view codeStr = rest.substr(0, arg1End);
        const std::string_view target = TrimLeft(rest.substr(arg1End + 1u));
        if (codeStr.size() != 1u || codeStr[0] < '1' || codeStr[0] > '3' || target.empty())
        {
            res.errorStringId = 0xC08u;
            return res;
        }
        res.sanctionType = static_cast<std::uint8_t>(codeStr[0] - '0');
        res.targetName.assign(target);
        res.valid = (ctx.councilRank > 0u);
        return res;
    }
    if (cmd == "/time")
    {
        // sub_435310 (.c:160263): server uptime HH:MM
        res.kind = ChatSlashKind::CheckTime;
        const std::uint32_t hours = ctx.serverUptimeSec / 3600u;
        const std::uint32_t mins = (ctx.serverUptimeSec % 3600u) / 60u;
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%02u:%02u", hours, mins);
        res.systemOutput.assign(buf);
        res.valid = true;
        return res;
    }

    res.kind = ChatSlashKind::Cheat;
    res.body.assign(input.substr(1));
    res.valid = !res.body.empty();
    return res;
}

void AutoChatMacroRunner::SetLines(const std::array<std::string, kLineCount>& lines)
{
    lines_ = lines;
}

bool AutoChatMacroRunner::Start() noexcept
{
    // sub_4F1280 (.c:267680): disallow restart while 30s stop cooldown is active
    if (stopCooldownSec_ > 0.0f)
    {
        return false;
    }
    active_ = true;
    elapsedSinceEmitSec_ = kIntervalSec; // emit immediately on first Step
    return true;
}

void AutoChatMacroRunner::Stop() noexcept
{
    // sub_4F1180 (.c:267662): 30000ms cooldown on stop
    if (active_)
    {
        active_ = false;
        stopCooldownSec_ = kStopCooldownSec;
    }
}

std::string AutoChatMacroRunner::Step(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return {};
    }
    if (stopCooldownSec_ > 0.0f)
    {
        stopCooldownSec_ = std::max(0.0f, stopCooldownSec_ - dtSeconds);
    }
    if (!active_)
    {
        return {};
    }
    elapsedSinceEmitSec_ += dtSeconds;
    if (elapsedSinceEmitSec_ < kIntervalSec)
    {
        return {};
    }
    elapsedSinceEmitSec_ = std::fmod(elapsedSinceEmitSec_, kIntervalSec);

    // Cycle through up to 5 non-empty lines (wrapping 5 -> 0 per sub_4F1280 .c:267682)
    for (std::size_t attempt = 0; attempt < kLineCount; ++attempt)
    {
        const std::size_t idx = (nextIndex_ + attempt) % kLineCount;
        if (!lines_[idx].empty())
        {
            nextIndex_ = (idx + 1u) % kLineCount;
            return lines_[idx];
        }
    }
    return {};
}

// Mirrors CAvatar::MoveSpeed calculation sub_451230 (.c:175405) & sub_4531B0 (.c:176363)
float WorldWave7Systems::ComputeFrameMoveStep(float baseSpeed, float speedBuff, float dtSeconds, bool combatMode,
                                              bool mountedMau, float mauSpeed, bool isTeleport) noexcept
{
    if (dtSeconds <= 0.0f)
    {
        return 0.0f;
    }
    float rate = 0.0f;
    if (mountedMau)
    {
        rate = std::max(0.0f, mauSpeed);
    }
    else if (combatMode)
    {
        rate = std::max(0.0f, baseSpeed * 0.55f + speedBuff * 15.0f);
    }
    else
    {
        rate = std::max(0.0f, baseSpeed + speedBuff * 15.0f);
    }
    const float rawStep = rate * dtSeconds;
    if (!isTeleport)
    {
        return std::min(rawStep, 150.0f * dtSeconds);
    }
    return rawStep;
}

ActionCategory WorldWave7Systems::ActionCategoryOf(std::uint32_t actionId) noexcept
{
    const auto nibble = static_cast<std::uint8_t>((actionId >> 28) & 0x0Fu);
    if (nibble <= static_cast<std::uint8_t>(ActionCategory::Special))
    {
        return static_cast<ActionCategory>(nibble);
    }
    return ActionCategory::Idle;
}

void WorldWave7Systems::SetActorAction(std::uint32_t serial, std::uint32_t actionId, float durationSec)
{
    if (serial == 0u)
    {
        return;
    }
    // Mirrors sub_4401F0 / sub_441660 / sub_44F760 / sub_4500A0
    ActorActionRuntime& rt = actorActions_[serial];
    rt.actionId = actionId;
    rt.actionTimerSec = std::max(0.0f, durationSec);
}

void WorldWave7Systems::TriggerActorAuraFade(std::uint32_t serial, bool fadeIn) noexcept
{
    if (serial == 0u)
    {
        return;
    }
    // Mirrors sub_453CE0 (.c:176764): 0.7s fade-in/out aura timer
    ActorActionRuntime& rt = actorActions_[serial];
    rt.auraFadeMode = fadeIn ? 2u : 1u;
    rt.auraAlpha = fadeIn ? 0.0f : 1.0f;
}

ActorActionRuntime WorldWave7Systems::GetActorAction(std::uint32_t serial) const noexcept
{
    const auto it = actorActions_.find(serial);
    return (it != actorActions_.end()) ? it->second : ActorActionRuntime{};
}

void WorldWave7Systems::UpsertNpcBehavior(std::uint32_t npcSerial, const core::Vec3& homePos, bool questBeacon)
{
    if (npcSerial == 0u)
    {
        return;
    }
    NpcRuntimeBehavior& npc = npcBehaviors_[npcSerial];
    npc.npcSerial = npcSerial;
    npc.homePosition = homePos;
    npc.questBeaconActive = questBeacon;
}

void WorldWave7Systems::MarkNpcCorpse(std::uint32_t npcSerial, bool isCorpse)
{
    if (npcSerial == 0u)
    {
        return;
    }
    NpcRuntimeBehavior& npc = npcBehaviors_[npcSerial];
    npc.npcSerial = npcSerial;
    npc.inCorpseState = isCorpse;
    if (isCorpse)
    {
        SetActorAction(npcSerial, kActionCorpse, 0.0f);
    }
    else
    {
        npc.corpseAlpha = 1.0f;
    }
}

void WorldWave7Systems::StepNpcFrame(std::uint32_t npcSerial, const core::Vec3& ownerOrAnchorPos)
{
    const auto it = npcBehaviors_.find(npcSerial);
    if (it == npcBehaviors_.end())
    {
        return;
    }
    NpcRuntimeBehavior& npc = it->second;
    // sub_460820 (.c:183681): NPC corpse alpha fade -0.01f per frame in 0x50000001
    if (npc.inCorpseState)
    {
        npc.corpseAlpha = std::max(0.0f, npc.corpseAlpha - 0.01f);
    }
    // sub_460BD0 (.c:183773): leash/return trigger when distance > 50.0
    const float dx = npc.homePosition.x - ownerOrAnchorPos.x;
    const float dy = npc.homePosition.y - ownerOrAnchorPos.y;
    const float dz = npc.homePosition.z - ownerOrAnchorPos.z;
    npc.leashedReturning = ((dx * dx + dy * dy + dz * dz) > (kNpcLeashDistance * kNpcLeashDistance));
}

NpcRuntimeBehavior WorldWave7Systems::GetNpcBehavior(std::uint32_t npcSerial) const noexcept
{
    const auto it = npcBehaviors_.find(npcSerial);
    return (it != npcBehaviors_.end()) ? it->second : NpcRuntimeBehavior{};
}

bool WorldWave7Systems::TryPerformGesture(std::uint32_t localSerial, std::uint8_t gestureId, bool mountedMau,
                                          float durationSec)
{
    // sub_4E89D0 (.c:262687): MAU mount lockout
    if (mountedMau || localSerial == 0u)
    {
        return false;
    }
    lastGestureId_ = gestureId;
    const std::uint32_t gestureAction = (static_cast<std::uint32_t>(ActionCategory::Gesture) << 28) | gestureId;
    SetActorAction(localSerial, gestureAction, durationSec);
    return true;
}

void WorldWave7Systems::OpenExpRecovery(std::uint16_t capsuleSerial, std::uint64_t recoverableExp) noexcept
{
    // sub_483090 / sub_483650 / sub_483700 (.c:203336)
    expRecovery_.capsuleSerial = capsuleSerial;
    expRecovery_.recoverableExp = recoverableExp;
    expRecovery_.state = ExpRecoveryBoardState::WaitingConfirm;
}

bool WorldWave7Systems::ConfirmExpRecovery(bool accept) noexcept
{
    if (expRecovery_.state != ExpRecoveryBoardState::WaitingConfirm)
    {
        ++expRecovery_.errorCount;
        return false;
    }
    if (!accept)
    {
        expRecovery_.state = ExpRecoveryBoardState::Closed;
        return true;
    }
    expRecovery_.state = ExpRecoveryBoardState::Requested;
    return true;
}

void WorldWave7Systems::ApplyExpRecoveryResult(bool success) noexcept
{
    if (expRecovery_.state == ExpRecoveryBoardState::Requested)
    {
        expRecovery_.state = success ? ExpRecoveryBoardState::Applied : ExpRecoveryBoardState::Closed;
    }
}

void WorldWave7Systems::PreparePvpReset(std::uint16_t itemSerial, std::uint8_t charges) noexcept
{
    pvpReset_.resetItemSerial = itemSerial;
    pvpReset_.availableCharges = charges;
    pvpReset_.lastErrorCode = 0u;
}

bool WorldWave7Systems::RequestPvpReset(std::uint8_t chargesToConsume, bool isSafeZoneOk) noexcept
{
    // sub_50CCB0 (.c:283130) & sub_50D220 (.c:283366)
    if (!isSafeZoneOk || chargesToConsume == 0u || chargesToConsume > pvpReset_.availableCharges)
    {
        pvpReset_.lastErrorCode = 1u;
        return false;
    }
    pvpReset_.availableCharges = static_cast<std::uint8_t>(pvpReset_.availableCharges - chargesToConsume);
    pvpReset_.lastErrorCode = 0u;
    return true;
}

void WorldWave7Systems::ApplyPvpResetResult(std::uint8_t errCode) noexcept
{
    pvpReset_.lastErrorCode = errCode;
    if (errCode == 0u)
    {
        ++pvpReset_.resetCount;
    }
}

bool WorldWave7Systems::CanTargetActorPvp(bool targetIsPlayer, bool inSafeZone, bool chaosMode, std::uint8_t selfRace,
                                            std::uint8_t targetRace, std::uint32_t* outErrorStringId) noexcept
{
    // sub_451490 (.c:175478) & sub_451540 (.c:175497)
    if (!targetIsPlayer)
    {
        return true;
    }
    if (inSafeZone && !chaosMode)
    {
        if (outErrorStringId != nullptr)
        {
            *outErrorStringId = 0x13Bu;
        }
        return false;
    }
    if (selfRace == targetRace && !chaosMode)
    {
        if (outErrorStringId != nullptr)
        {
            *outErrorStringId = 0x13Bu;
        }
        return false;
    }
    return true;
}

bool WorldWave7Systems::SyncExpiredBuff(CombatSystem& combat, std::uint32_t actorSerial, std::uint8_t effectCode,
                                        std::uint16_t effectIndex)
{
    // sub_415AE0 (.c:143332)
    const std::size_t before = combat.ActiveBuffs().size();
    net::BuffStateEvent ev{};
    ev.active = false;
    ev.effectCode = effectCode;
    ev.effectIndex = effectIndex;
    ev.leftTimeSec = 0u;
    ev.actorSerial = actorSerial;
    combat.OnBuffEvent(ev);
    return combat.ActiveBuffs().size() < before;
}

void WorldWave7Systems::Step(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    (void)autoChat_.Step(dtSeconds);

    for (auto& [serial, rt] : actorActions_)
    {
        (void)serial;
        if (rt.actionTimerSec > 0.0f)
        {
            rt.actionTimerSec = std::max(0.0f, rt.actionTimerSec - dtSeconds);
            if (rt.actionTimerSec <= 0.0f)
            {
                if (rt.actionId == kActionDieStart)
                {
                    rt.actionId = kActionCorpse;
                }
                else if (rt.actionId != kActionCorpse)
                {
                    rt.actionId = 0u;
                }
            }
        }
        // sub_453CE0 (.c:176773): 0.7s fade-in/out aura timer
        if (rt.auraFadeMode == 1u)
        {
            rt.auraAlpha = std::max(0.0f, rt.auraAlpha - dtSeconds / 0.7f);
            if (rt.auraAlpha <= 0.0f)
            {
                rt.auraFadeMode = 0u;
            }
        }
        else if (rt.auraFadeMode == 2u)
        {
            rt.auraAlpha = std::min(1.0f, rt.auraAlpha + dtSeconds / 0.7f);
            if (rt.auraAlpha >= 1.0f)
            {
                rt.auraFadeMode = 0u;
            }
        }
    }
}
} // namespace synaptix::world
