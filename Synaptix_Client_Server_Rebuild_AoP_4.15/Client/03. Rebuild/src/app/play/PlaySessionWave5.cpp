#include "app/play/PlaySessionInternal.h"

#include "app/RuntimeHardening.h"
#include "data/tables/CombatDamageFormulas.h"

#include <algorithm>
#include <array>
#include <format>
#include <vector>

namespace synaptix::app::play_detail
{
namespace
{
[[nodiscard]] const char* ConColorTag(data::MonsterConColor color) noexcept
{
    switch (color)
    {
    case data::MonsterConColor::Grey:
        return "GREY";
    case data::MonsterConColor::Green:
        return "GREEN";
    case data::MonsterConColor::White:
        return "WHITE";
    case data::MonsterConColor::Yellow:
        return "YELLOW";
    case data::MonsterConColor::Orange:
        return "ORANGE";
    case data::MonsterConColor::Red:
        return "RED";
    case data::MonsterConColor::Purple:
        return "PURPLE";
    default:
        return "WHITE";
    }
}
} // namespace

void RecordWave5FrameTelemetry(PlaySessionState& state, float dtSeconds) noexcept
{
    const float ms = (dtSeconds > 0.0f) ? (dtSeconds * 1000.0f) : 0.0f;
    state.frameMsRing[state.frameMsWriteIdx] = ms;
    state.frameMsWriteIdx = (state.frameMsWriteIdx + 1u) % static_cast<std::uint32_t>(state.frameMsRing.size());
    if (state.frameMsCount < static_cast<std::uint32_t>(state.frameMsRing.size()))
    {
        ++state.frameMsCount;
    }
    if (state.charRenderer != nullptr)
    {
        state.lastDrawCalls = state.charRenderer->Stats().instancedDrawCalls;
    }
}

void PopulateWave5HudSnapshot(const PlaySessionState& state, ui::HudSnapshot& s)
{
    float avgMs = 0.0f;
    float p95Ms = 0.0f;
    if (state.frameMsCount > 0u)
    {
        std::array<float, 64> sorted{};
        double sum = 0.0;
        for (std::uint32_t i = 0; i < state.frameMsCount; ++i)
        {
            sorted[i] = state.frameMsRing[i];
            sum += static_cast<double>(state.frameMsRing[i]);
        }
        avgMs = static_cast<float>(sum / static_cast<double>(state.frameMsCount));
        std::sort(sorted.begin(), sorted.begin() + state.frameMsCount);
        const std::uint32_t p95Idx = (std::min)(
            state.frameMsCount - 1u,
            static_cast<std::uint32_t>(static_cast<float>(state.frameMsCount - 1u) * 0.95f));
        p95Ms = sorted[p95Idx];
    }

    const ProcessMemoryStats mem = CaptureProcessMemoryStats();
    s.debugStats.avgFrameMs = avgMs;
    s.debugStats.p95FrameMs = p95Ms;
    s.debugStats.drawCalls = state.lastDrawCalls;
    s.debugStats.entities = state.store.Count();
    s.debugStats.workingSetMb = static_cast<float>(static_cast<double>(mem.workingSetBytes) / (1024.0 * 1024.0));
    s.debugStats.audioVoices = (state.audio != nullptr) ? state.audio->Stats().activeVoices : 0u;

    const world::LcbCommanderBonusState& lcb = state.sync.Wave5().BonusState();
    s.pcBangTierName = lcb.pcBangActive ? "PC-BANG GOLD" : "STANDARD";
    s.pcBangRemainMin = lcb.pcBangRemainSec / 60u;
    s.playTimeMinutes = lcb.playTimeSec / 60u;
    s.lcbCommanderName = lcb.patriarchName;
}

bool HandleWave5UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs)
{
    const float nowSec = static_cast<float>(nowMs) * 0.001f;
    switch (act.kind)
    {
    case ui::UiActionKind::PcBangClaim:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendInvSocialListQuery(0u, 0u, 0u);
        }
        state.ui.PushChatMessage(1u, "PC-Bang", "PC-Bang item claim requested.");
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayUiSound(audio::UiSoundId::ButtonClick, nowSec);
        }
        return true;
    case ui::UiActionKind::ToolIndexUse:
        if (state.sync.Wave5().TryUsePotion(world::PotionCooldownGroup::HpPotion))
        {
            state.ui.PushChatMessage(1u, "Potion", "HP Potion used.");
            if (state.audio != nullptr)
            {
                (void)state.audio->PlayUiSound(audio::UiSoundId::HotbarUse, nowSec);
            }
        }
        else
        {
            const float rem = state.sync.Wave5().PotionCooldownRemaining(world::PotionCooldownGroup::HpPotion);
            state.ui.PushChatMessage(1u, "Potion", std::format("Potion on cooldown ({:.1f}s).", rem));
            if (state.audio != nullptr)
            {
                (void)state.audio->PlayUiSound(audio::UiSoundId::ActionDenied, nowSec);
            }
        }
        return true;
    case ui::UiActionKind::LcbCommandExecute:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendVoteChat(0u, "LCB Commander Order");
        }
        state.ui.PushChatMessage(1u, "LCB", "LCB Commander order issued.");
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayUiSound(audio::UiSoundId::ButtonClick, nowSec);
        }
        return true;
    case ui::UiActionKind::WebBoardOpen:
        state.ui.PushChatMessage(1u, "WebBoard", "Web Board & Event Notice opened.");
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayUiSound(audio::UiSoundId::WindowOpen, nowSec);
        }
        return true;
    default:
        return false;
    }
}

void ApplyWave5RenderFlags(const PlaySessionState& state, std::uint32_t denseIndex,
                           render::CharacterRenderInput& ci) noexcept
{
    if (denseIndex >= state.store.Count())
    {
        return;
    }
    const world::ConstEntityColumns cols = state.store.ConstColumns();
    const std::uint32_t serial = cols.netSerial[denseIndex];
    const world::ActorControlFlags flags = state.sync.Wave5().GetActorFlags(serial);
    if (flags.stealth)
    {
        ci.stealthAlpha = 0.35f;
    }
    if (flags.hitFlashTimerSec > 0.0f)
    {
        ci.hitFlash = (std::min)(1.0f, flags.hitFlashTimerSec / 0.18f);
    }
    if (serial != 0u && serial == state.sync.LocalSerial() && state.sync.Wave5().BonusState().commanderActive)
    {
        ci.auraKind = 1u;
    }
    else if (cols.kind[denseIndex] == world::EntityKind::Monster && cols.upgradeLevel[denseIndex] >= 5u)
    {
        ci.auraKind = 2u;
    }
}

void StepWave5Footsteps(PlaySessionState& state, bool movingNow, const core::Vec3& pos, float dt, float nowSec)
{
    if (!movingNow)
    {
        state.footstepAccumSec = 0.0f;
        return;
    }
    state.footstepAccumSec += dt;
    if (state.footstepAccumSec < 0.38f)
    {
        return;
    }
    state.footstepAccumSec = 0.0f;
    if (state.audio == nullptr)
    {
        return;
    }
    const audio::FootstepSurface surface = ResolveWave6FootstepSurface(state, pos);
    (void)state.audio->PlaySurfaceFootstepSound(surface, true, pos, pos, nowSec);
}

std::string FormatWave5TargetConLabel(const PlaySessionState& state, std::uint32_t targetSerial,
                                      std::uint32_t monsterLevel)
{
    (void)state;
    const data::MonsterConInfo con = data::ClassifyMonsterDifficulty(monsterLevel, 10u);
    if (con.isSkullDanger)
    {
        return std::format("[{}] TARGET #{}", ConColorTag(con.color), targetSerial);
    }
    return std::format("[{}] TARGET #{}", ConColorTag(con.color), targetSerial);
}

std::string FormatWave5LoadoutPreview(const PlaySessionState& state, std::uint32_t weaponRow)
{
    if (!state.loadedItemTables)
    {
        return "DPS:N/A DEF:N/A";
    }
    const data::WeaponDpsPreview wpn = data::ComputeWeaponDpsPreview(state.loadedItemTables->tables, weaponRow);
    const std::array<data::EquippedArmorPiece, 0> noArmor{};
    const data::TotalArmorDefensePreview def =
        data::ComputeTotalArmorDefense(state.loadedItemTables->tables, noArmor);
    return std::format("DPS:{:.1f} DEF:{}", wpn.valid ? wpn.physicalDps : 0.0f, def.totalDefFc);
}
} // namespace synaptix::app::play_detail
