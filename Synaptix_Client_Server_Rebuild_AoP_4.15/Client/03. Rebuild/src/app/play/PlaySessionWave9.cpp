#include "app/play/PlaySessionInternal.h"

#include "assets/Wave9AssetParsers.h"
#include "data/tables/QbiAndNpcRules.h"
#include "net/codecs/CodecsWave9.h"

#include <algorithm>
#include <array>
#include <format>

namespace synaptix::app::play_detail
{
void InitializeWave9Systems(PlaySessionState& state)
{
    // CGP_Tutorial camera spline choreography (sub_54AA70)
    static constexpr std::array<core::Vec3, 4> kTutorialControlPts{
        core::Vec3{0.0f, 35.0f, -120.0f},
        core::Vec3{60.0f, 45.0f, -60.0f},
        core::Vec3{40.0f, 30.0f, 40.0f},
        core::Vec3{0.0f, 20.0f, 80.0f},
    };
    (void)state.tutorialCameraCurve.Build(kTutorialControlPts);
    state.tutorialElapsedSec = 0.0f;
    state.securitySlot.peerName = "ZoneServer";
}

void StepWave9Systems(PlaySessionState& state, float dtSeconds, float nowSec,
                      std::vector<render::VfxQuadInstance>& vfxInstances)
{
    // CGP_LogIn lobby camera/lighting preview (sub_530F60 / sub_52E2C0)
    if (state.phase == PlayPhase::Login || state.phase == PlayPhase::CharSelect)
    {
        state.camera.Orbit(dtSeconds * 4.0f, 0.0f);
    }

    // CGP_Tutorial scripted intro choreography (sub_54AA70)
    if (!state.tutorialCompleted && state.phase == PlayPhase::InWorld)
    {
        if (state.tutorialElapsedSec == 0.0f && state.audio != nullptr)
        {
            (void)state.audio->PlayTutorialCueSound(audio::TutorialCueKind::StepStart, nowSec);
            (void)state.audio->PlayQbiPromptSound(audio::QbiPromptCueKind::NodeOpen, nowSec);
        }
        state.tutorialElapsedSec += dtSeconds;
        const float t = std::clamp(state.tutorialElapsedSec / 6.0f, 0.0f, 1.0f);
        (void)state.tutorialCameraCurve.Evaluate(t);
    }

    // CChatBubble 6000ms TTL decay (sub_44CB40)
    const float dtMs = dtSeconds * 1000.0f;
    for (ui::ChatBubbleUi& b : state.wave9ChatBubbles)
    {
        b.remainingMs -= dtMs;
    }
    std::erase_if(state.wave9ChatBubbles, [](const ui::ChatBubbleUi& b) { return b.remainingMs <= 0.0f; });

    // CSwordTrace dynamic ribbon (sub_8C6270)
    const core::Vec3 focus = state.sync.LocalPosition();
    const core::Vec3 eye = state.camera.ComputeEye(focus);
    if (state.swordTraceTimerSec > 0.0f)
    {
        (void)render::StepAndBuildSwordTraceRibbon(state.dynamicSwordTrace, dtSeconds,
                                                    {focus.x, focus.y + 12.0f, focus.z}, 2.0f, eye, 0.3f, 0.7f,
                                                    1.0f, 0.9f, vfxInstances);
    }

    // MagicEffectRuntimeManager & equipped part shaders (sub_77A9E0..sub_7893A0 / sub_7532B0)
    std::vector<render::DynamicPointLight> magicLights;
    state.magicEffectMgr.StepAll(dtSeconds, vfxInstances, magicLights);
    state.magicEffectMgr.StepGlobalEnvAndLighting(dtSeconds, false, false, false);

    // CAvatar 30.0u distance-gating auto-close (sub_407A90)
    std::array<world::AvatarGateWindowState, 3> gates{
        world::AvatarGateWindowState{world::AvatarGateWindowId::NpcShop, state.npcDialog.npcSerial,
                                     state.ui.Settings().showShop, false, false, true, false, focus},
        world::AvatarGateWindowState{world::AvatarGateWindowId::Trunk, state.npcDialog.npcSerial,
                                     state.ui.Settings().showBank, false, false, true, false, focus},
        world::AvatarGateWindowState{world::AvatarGateWindowId::ItemUpgrade, state.npcDialog.npcSerial,
                                     state.ui.Settings().showUpgrade, false, false, true, false, focus},
    };
    const auto closed = world::EvaluateAvatarInteractionGates(focus, false, gates);
    for (const world::AvatarGateWindowId wid : closed)
    {
        if (wid == world::AvatarGateWindowId::NpcShop)
            state.ui.Settings().showShop = false;
        else if (wid == world::AvatarGateWindowId::Trunk)
            state.ui.Settings().showBank = false;
        else if (wid == world::AvatarGateWindowId::ItemUpgrade)
            state.ui.Settings().showUpgrade = false;
    }
}

void ReconcileWave9ZoneEvents(std::span<const net::ZoneEvent> events, PlaySessionState& state, float nowSec)
{
    for (const net::ZoneEvent& ev : events)
    {
        if (const auto* itemDel = std::get_if<net::ItemDeleteUseEvent>(&ev.data))
        {
            (void)itemDel;
        }
        else if (const auto* eff = std::get_if<net::ItemActorEffectSpawnEvent>(&ev.data))
        {
            render::MagicSpawnRequest req{};
            req.kind = render::MagicEffectKind::ItemConsume;
            req.rawCode = eff->effectId;
            req.casterSerial = eff->actorSerial;
            req.targetSerial = eff->actorSerial;
            req.casterPos = state.sync.LocalPosition();
            req.targetPos = state.sync.LocalPosition();
            (void)state.magicEffectMgr.DispatchSkillOrForceEffect(req);
        }
        else if (const auto* chat = std::get_if<net::ChatMessageEvent>(&ev.data))
        {
            if (!chat->text.empty())
            {
                state.wave9ChatBubbles.push_back(
                    ui::ChatBubbleUi{chat->senderSerial, chat->messageType, 0u, 6000.0f, chat->text});
                if (state.wave9ChatBubbles.size() > 16u)
                {
                    state.wave9ChatBubbles.erase(state.wave9ChatBubbles.begin());
                }
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlayChatBubbleSound(chat->messageType == 5u || chat->messageType == 3u,
                                                           state.sync.LocalPosition(), state.sync.LocalPosition(),
                                                           nowSec);
                }
            }
        }
        else if (const auto* box = std::get_if<net::ItemBoxCreateEvent>(&ev.data))
        {
            if (state.audio != nullptr)
            {
                (void)state.audio->PlayGroundItemCueSound(audio::GroundItemCueKind::DropStandard,
                                                            box->tableCode, box->position,
                                                            state.sync.LocalPosition(), nowSec);
            }
        }
    }
}

void PopulateWave9HudSnapshot(PlaySessionState& state, ui::HudSnapshot& s)
{
    s.wave9.chatBubbles = state.wave9ChatBubbles;
    if (state.combat.SelectedTargetSerial() != 0u)
    {
        s.wave9.targetBoard.valid = true;
        s.wave9.targetBoard.serial = state.combat.SelectedTargetSerial();
        s.wave9.targetBoard.name = s.targetUi.label;
        s.wave9.targetBoard.hpRatio = s.targetUi.hpRatio;
    }
    s.wave9.netDelay.visible = state.showDebugOverlay;
    s.wave9.netDelay.pingMs = state.synMods.PingMs();
    s.wave9.activeQbiTargetId = state.wave9QbiTargetId;
}

bool TryExecuteWave9GmOrMacroChat(PlaySessionState& state, std::string_view input)
{
    const world::GmChatCommandResult gm = world::ParseGmChatPrefixCommand(input, state.activeCharName);
    if (gm.handled)
    {
        if (!gm.formattedMessage.empty())
        {
            state.ui.PushChatMessage(1u, "GM", gm.formattedMessage);
        }
        return true;
    }
    const ui::MacroCommandParseResult macro = ui::UiSystem::ParseMacroSystemCommand(input, state.activeCharName);
    if (macro.valid)
    {
        state.ui.PushChatMessage(macro.channel, state.activeCharName, macro.formattedLine);
        return true;
    }
    return false;
}
} // namespace synaptix::app::play_detail
