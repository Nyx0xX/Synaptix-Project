#include "app/play/PlaySessionInternal.h"

#include "net/codecs/CodecsWave10.h"
#include "net/codecs/ServerErrorsWave10.h"

#include <windows.h>

#include <format>

namespace synaptix::app::play_detail
{
void InitializeWave10Systems(PlaySessionState& state)
{
    state.sfBuffManager.Initialize(0u);
    state.keyMapBindings = ui::UiSystem::LoadKeyMapIniOrDefault("");
    if (state.options.assetsPath.has_value())
    {
        const std::filesystem::path cmdIni = *state.options.assetsPath / "DataTable" / "en-ph" / "ChatCommand.ini";
        if (auto loaded = data::ChatCommandTable::LoadFromFile(cmdIni); loaded)
        {
            state.chatCommandTable = std::move(loaded).TakeValue();
        }
    }
}

void StepWave10Systems(PlaySessionState& state, std::span<const InputEvent> winEvents, float dtSeconds,
                       std::uint64_t nowMs)
{
    // CGP_LogIn Enter/WM_CHAR input hook (sub_52DA60)
    if (state.phase == PlayPhase::Login)
    {
        for (const InputEvent& ev : winEvents)
        {
            if (ev.kind == InputEventKind::KeyDown && ev.code == VK_RETURN && !state.loginStarted)
            {
                BeginLogin(state);
            }
        }
        return;
    }

    // CGP_Tutorial input & cutscene step (sub_54C6E0 / sub_54A260)
    if (!state.tutorialCompleted && state.phase == PlayPhase::InWorld)
    {
        for (const InputEvent& ev : winEvents)
        {
            if (ev.kind == InputEventKind::KeyDown && ev.code == VK_ESCAPE)
            {
                state.tutorialCompleted = true;
                break;
            }
        }
    }

    if (state.phase != PlayPhase::InWorld)
    {
        return;
    }

    // CGP_MainGame WndProc / hotkey / debug-camera hooks (sub_54FA60 / sub_54C1C0 / sub_548380 / sub_54EF40)
    (void)dtSeconds;
    const std::uint32_t nowU32 = static_cast<std::uint32_t>(nowMs & 0xFFFFFFFFu);
    (void)state.sfBuffManager.StepTimers(nowU32);
    render::StepEquipVisualFade(state.equipVisualState);

    world::PeriodicCombatTickInput tickIn{};
    tickIn.hasCombatTarget = state.combat.SelectedTargetSerial() != 0u;
    (void)world::TickPeriodicCombat(state.periodicCombatState, tickIn);

    world::MauModel156Input mauIn{};
    mauIn.moveSpeedRatio = state.wasMoving ? 1.0f : 0.0f;
    const world::MauModel156StepResult mauRes = state.mau156Fx.Step(mauIn);
    if (state.audio != nullptr)
    {
        const core::Vec3 pos = state.sync.LocalPosition();
        (void)state.audio->UpdateMauModel156ThrusterAudio(mauIn.modelId, mauRes.thrusterPlaying, pos, pos,
                                                          static_cast<float>(nowMs) * 0.001f);
    }

    if (state.showDebugOverlay)
    {
        render::VfxProfilerSnapshot snap{};
        snap.telemetryLevel = 3;
        snap.overlayEnabled = true;
        snap.fps = (dtSeconds > 0.0f) ? (1.0f / dtSeconds) : 0.0f;
        std::vector<render::ProfilerOverlayLine> lines;
        (void)render::FormatVfxProfilerOverlay(snap, lines);
    }
}

bool HandleWave10UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs)
{
    const float nowSec = static_cast<float>(nowMs) * 0.001f;
    switch (act.kind)
    {
    case ui::UiActionKind::OreProcess:
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayOreInventoryCueSound(audio::OreInventoryCueKind::SplitStack, nowSec);
        }
        return true;
    case ui::UiActionKind::CashSetPlusClaim:
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayCashShopBasketCueSound(audio::CashShopBasketCueKind::CheckoutSuccess, nowSec);
        }
        return true;
    case ui::UiActionKind::DailyToolClaim:
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayQbiCursorCueSound(audio::QbiCursorCueKind::ClickConfirm, nowSec);
        }
        return true;
    default:
        return false;
    }
}

bool TrySendWave10MultiWhisper(PlaySessionState& state, std::string_view rawCommand)
{
    const auto parsed = net::ParseWhisperCommand(rawCommand, "");
    if (!parsed.Ok())
    {
        return false;
    }
    for (const std::string& recipient : parsed.Value().recipients)
    {
        net::UpdateWhisperMruHistory(state.whisperMruHistory, recipient);
    }
    if (state.zoneSession.IsFieldReady())
    {
        return state.zoneSession.SendMultiWhisper(rawCommand).Ok();
    }
    return true;
}

std::string FormatWave10ServerError(const PlaySessionState& state, bool isElection, std::uint8_t errCode)
{
    const net::ServerErrorStringSpec spec =
        isElection ? net::ResolveElectionOrVoteError(errCode) : net::ResolveEconomyOrNpcError(errCode);
    if (state.localeStrings)
    {
        if (const auto text = state.localeStrings->table.Find(spec.stringId); text.has_value() && !text->empty())
        {
            return std::string(*text);
        }
    }
    return std::format("Wave10ServerError(id={}, code={})", spec.stringId, errCode);
}
} // namespace synaptix::app::play_detail
