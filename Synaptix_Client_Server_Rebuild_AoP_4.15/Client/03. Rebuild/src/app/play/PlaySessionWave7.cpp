#include "app/play/PlaySessionInternal.h"

#include "assets/Wave7AssetHelpers.h"
#include "data/tables/PvpAndChatRules.h"
#include "net/codecs/CodecsWave7.h"
#include "world/WorldWave7Systems.h"

#include <algorithm>
#include <format>

namespace synaptix::app::play_detail
{
namespace
{
void SyncOptionsToUiAndAudio(PlaySessionState& state)
{
    state.ui.Settings().masterVolume = state.audio ? state.audio->MasterVolume() : 1.0f;
    state.ui.Settings().musicVolume = state.gameSettings.musicVolume;
    state.ui.Settings().sfxVolume = state.gameSettings.soundVolume;
    if (state.audio != nullptr)
    {
        audio::OptionAudioProfile profile = state.audio->ExportOptionAudioProfile();
        profile.bgmVolume = state.gameSettings.musicVolume;
        profile.sfxVolume = state.gameSettings.soundVolume;
        profile.ambientVolume = state.gameSettings.ambientVolume;
        profile.muteWhisperChime = state.gameSettings.blockWhisper;
        state.audio->ApplyOptionAudioProfile(profile);
    }
}
} // namespace

void InitializeWave7Systems(PlaySessionState& state)
{
    if (state.options.assetsPath.has_value())
    {
        const std::filesystem::path iniPath = *state.options.assetsPath / "DataTable" / "GameSetting.ini";
        if (auto loaded = core::LoadGameSettingIniFile(iniPath); loaded)
        {
            state.gameSettings = loaded.Value();
        }
        if (auto credits = assets::LoadLobbyCreditsBundle(*state.options.assetsPath, true); credits)
        {
            state.wave7CreditsLines.clear();
            state.wave7CreditsLines.reserve(credits.Value().lines.size());
            for (const auto& line : credits.Value().lines)
            {
                if (!line.text.empty())
                {
                    state.wave7CreditsLines.push_back(line.text);
                }
            }
        }
    }
    SyncOptionsToUiAndAudio(state);

    if (state.device != nullptr)
    {
        state.screenFadePass = std::make_unique<render::ScreenFadePass>(*state.device);
        (void)state.screenFadePass->Initialize();
        state.preview3dViewport = std::make_unique<render::Offscreen3dPreviewViewport>(*state.device);
        (void)state.preview3dViewport->Initialize();
    }
}

void ShutdownWave7Systems(PlaySessionState& state)
{
    if (state.options.assetsPath.has_value())
    {
        const std::filesystem::path iniPath = *state.options.assetsPath / "DataTable" / "GameSetting.ini";
        (void)core::WriteGameSettingIniFile(iniPath, state.gameSettings);
    }
    state.preview3dViewport.reset();
    state.screenFadePass.reset();
}

void ReconcileWave7ZoneEvents(std::span<const net::ZoneEvent> events, PlaySessionState& state, float nowSec)
{
    for (const net::ZoneEvent& ev : events)
    {
        if (const auto* mvOut = std::get_if<net::MoveoutUserEvent>(&ev.data))
        {
            state.ui.PushChatMessage(1u, "System",
                                     std::format("Zone handoff ret={} port={}", mvOut->retCode, mvOut->zonePort));
        }
        else if (const auto* srvNotify = std::get_if<net::ServerNotifyEvent>(&ev.data))
        {
            state.ui.PushChatMessage(1u, "System", std::format("Server notice code={}", srvNotify->notifyCode));
        }
        else if (const auto* unarr = std::get_if<net::NotArrangedCharListEvent>(&ev.data))
        {
            state.unarrangedAvatars.Clear();
            for (const net::NotArrangedCharEntry& e : unarr->entries)
            {
                UnarrangedAvatarEntry entry{};
                entry.serial = e.recordNum;
                entry.raceSexCode = e.raceSexCode;
                entry.dalant = e.dalant;
                entry.gold = e.gold;
                entry.name = e.avatorName;
                entry.sourceServerName = e.worldName;
                entry.classCode = e.classCode;
                entry.assignedSlot = e.slotIndex;
                state.unarrangedAvatars.AddUnarrangedAvatar(std::move(entry));
            }
        }
        else if (const auto* alive = std::get_if<net::AliveCharResultEvent>(&ev.data))
        {
            state.ui.PushChatMessage(1u, "System",
                                     std::format("Alive char '{}' Lv{} ret={}", alive->avatorName, alive->level,
                                                 alive->retCode));
        }
        else if (std::get_if<net::ForceDownloadEvent>(&ev.data) != nullptr ||
                 std::get_if<net::UnitDownloadEvent>(&ev.data) != nullptr ||
                 std::get_if<net::AnimusDownloadEvent>(&ev.data) != nullptr ||
                 std::get_if<net::LinkerDownloadEvent>(&ev.data) != nullptr ||
                 std::get_if<net::AmpDownloadEvent>(&ev.data) != nullptr)
        {
            // Stored in NetWorldSync / ZoneSession download state.
        }
        else if (const auto* macroDl = std::get_if<net::MacroDownloadEvent>(&ev.data))
        {
            (void)macroDl;
        }
        else if (const auto* objDes = std::get_if<net::ObjectDestroyWave7Event>(&ev.data))
        {
            (void)objDes;
        }
        else if (const auto* aniMove = std::get_if<net::AnimusMoveEvent>(&ev.data))
        {
            state.sync.Wave7().SetActorAction(aniMove->serial, assets::kActionMove, 0.5f);
        }
        else if (const auto* chat = std::get_if<net::ChatMessageEvent>(&ev.data))
        {
            if (chat->messageType == static_cast<std::uint8_t>(net::ChatChannel::Whisper) && !chat->senderName.empty())
            {
                state.sync.Wave7().ChatRouter().SetLastWhisperSender(chat->senderName);
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlaySocialNotificationSound(audio::SocialNotificationSound::WhisperChime,
                                                                   nowSec);
                }
            }
        }
    }
}

void PopulateWave7HudSnapshot(PlaySessionState& state, ui::HudSnapshot& s)
{
    state.wave7MinimapBlips.clear();
    const world::ConstEntityColumns cols = state.store.ConstColumns();
    const std::size_t cap = (std::min<std::size_t>)(state.store.Count(), 128u);
    state.wave7MinimapBlips.reserve(cap);
    for (std::size_t i = 0; i < cap; ++i)
    {
        const std::uint32_t serial = cols.netSerial[i];
        const world::ActorControlFlags flags = state.sync.Wave5().GetActorFlags(serial);
        ui::MinimapRadarBlipKind kind = ui::MinimapRadarBlipKind::AllyPlayer;
        if (serial == state.sync.LocalSerial())
        {
            kind = ui::MinimapRadarBlipKind::LocalPlayer;
        }
        else if (flags.stealth)
        {
            kind = ui::MinimapRadarBlipKind::StealthedSuppressed;
        }
        else if (cols.kind[i] == world::EntityKind::Monster)
        {
            kind = (cols.upgradeLevel[i] >= 5u) ? ui::MinimapRadarBlipKind::BossMonster
                                                : ui::MinimapRadarBlipKind::Monster;
        }
        else if (cols.kind[i] == world::EntityKind::Npc)
        {
            kind = ui::MinimapRadarBlipKind::Npc;
        }
        else if (cols.kind[i] == world::EntityKind::GuardTower)
        {
            kind = ui::MinimapRadarBlipKind::GuardTower;
        }
        state.wave7MinimapBlips.push_back(
            ui::MinimapBlipUi{cols.x[i], cols.z[i], kind, std::format("#{}", serial), serial});
    }
    s.wave7.minimapBlips = state.wave7MinimapBlips;
    s.wave7.activeBuffs = state.wave7ActiveBuffs;
    s.wave7.pvpGrade = data::ComputeEffectivePvpGrade(0u, 10u);
    s.wave7.loading.active = state.wave7LoadingActive;
    s.wave7.creditsLines = state.wave7CreditsLines;
    s.wave7.optionsExt.gamma = state.gameSettings.gamma;
    s.wave7.optionsExt.shadowDetail = static_cast<std::uint8_t>(state.gameSettings.shadowDetail);
    s.wave7.optionsExt.weatherFogLod = static_cast<std::uint8_t>(state.gameSettings.weatherLod);
    s.wave7.optionsExt.uiScale = state.gameSettings.uiScale;
    s.wave7.optionsExt.blockWhisper = state.gameSettings.blockWhisper;
    s.wave7.optionsExt.blockTrade = state.gameSettings.blockTrade;
    s.wave7.optionsExt.blockParty = state.gameSettings.blockParty;
    s.wave7.optionsExt.blockGuild = state.gameSettings.blockGuild;
    if (state.options.assetsPath.has_value())
    {
        const auto emblem = assets::ResolveGuildEmblemSprites(*state.options.assetsPath, 0, 0);
        s.wave7.guildEmblem.valid = emblem.valid;
    }
}

bool HandleWave7UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs)
{
    const float nowSec = static_cast<float>(nowMs) * 0.001f;
    switch (act.kind)
    {
    case ui::UiActionKind::LobbyRotateLeft:
        state.camera.Orbit(-15.0f, 0.0f);
        return true;
    case ui::UiActionKind::LobbyRotateRight:
        state.camera.Orbit(15.0f, 0.0f);
        return true;
    case ui::UiActionKind::OptionBlockToggle:
        if (act.arg0 == 0u)
        {
            state.gameSettings.blockWhisper = !state.gameSettings.blockWhisper;
        }
        else if (act.arg0 == 1u)
        {
            state.gameSettings.blockTrade = !state.gameSettings.blockTrade;
        }
        else if (act.arg0 == 2u)
        {
            state.gameSettings.blockParty = !state.gameSettings.blockParty;
        }
        else if (act.arg0 == 3u)
        {
            state.gameSettings.blockGuild = !state.gameSettings.blockGuild;
        }
        SyncOptionsToUiAndAudio(state);
        return true;
    case ui::UiActionKind::OptionSettingDelta:
        state.gameSettings.gamma = std::clamp(state.gameSettings.gamma + (act.arg0 == 0u ? 0.1f : -0.1f), 0.2f, 3.0f);
        SyncOptionsToUiAndAudio(state);
        return true;
    case ui::UiActionKind::EmotePlay:
        if (state.sync.Wave7().TryPerformGesture(state.sync.LocalSerial(), static_cast<std::uint8_t>(act.arg0), false))
        {
            if (state.audio != nullptr)
            {
                (void)state.audio->PlayEmoteSound(0u, static_cast<std::uint8_t>(act.arg0), nowSec);
            }
        }
        return true;
    case ui::UiActionKind::ExpRecoveryConfirm:
        if (state.sync.Wave7().ConfirmExpRecovery(act.arg0 != 0u))
        {
            state.ui.PushChatMessage(1u, "System", "EXP recovery confirmed.");
        }
        return true;
    case ui::UiActionKind::PvpResetConfirm:
        if (state.sync.Wave7().RequestPvpReset(1u, true))
        {
            state.ui.PushChatMessage(1u, "System", "PvP point reset requested.");
        }
        return true;
    default:
        return false;
    }
}

void AppendWave7VfxAndFade(PlaySessionState& state, std::span<const std::uint32_t> visibleDense,
                           std::vector<render::VfxQuadInstance>& vfxInstances, float elapsedSec)
{
    const world::ConstEntityColumns cols = state.store.ConstColumns();
    const std::size_t cap = (std::min<std::size_t>)(visibleDense.size(), 32u);
    for (std::size_t i = 0; i < cap; ++i)
    {
        const std::uint32_t d = visibleDense[i];
        if (d >= state.store.Count())
        {
            continue;
        }
        const core::Vec3 pos{cols.x[d], cols.y[d], cols.z[d]};
        if (cols.upgradeLevel[d] >= 4u)
        {
            const core::Vec3 muzzle = render::ComputeForwardMuzzlePoint(pos, cols.yaw[d], 8.0f, 12.0f);
            render::AppendWeaponTalicGlow(vfxInstances, {pos.x, pos.y + 10.0f, pos.z}, muzzle,
                                          cols.upgradeLevel[d] % 5u, 0u, elapsedSec);
        }
        if (cols.kind[d] == world::EntityKind::ParkingUnit)
        {
            const bool moving = (cols.flags[d] & world::EntityFlag::Moving) != 0u;
            render::AppendMauChassisAndThrusterVfx(vfxInstances, pos, cols.yaw[d], 0u, 1u, moving, elapsedSec);
        }
        (void)assets::ResolvePlayerActionAnimSlot(assets::kActionIdle);
    }
}

void DrawWave7ScreenFadeAndPreview(PlaySessionState& state, float elapsedSec)
{
    if (state.audio != nullptr)
    {
        state.audio->SetScreenFadeDucking(state.screenFadeAlpha);
    }
    if (state.screenFadePass != nullptr && state.screenFadeAlpha > 0.001f)
    {
        render::ScreenFadeParams fp{};
        fp.alpha = state.screenFadeAlpha;
        (void)state.screenFadePass->DrawFadeScreen(fp);
    }
    if (state.preview3dViewport != nullptr && state.ui.Settings().showCharSheet)
    {
        (void)state.preview3dViewport->RenderDefaultPreviewFrame(elapsedSec);
    }
}

bool TrySendWave7SlashChat(PlaySessionState& state, std::string_view input)
{
    world::ChatRouterContext ctx{};
    ctx.selfName = state.activeCharName;
    ctx.playerLevel = 50u;
    ctx.inParty = true;
    ctx.inGuild = true;
    const world::ChatRouteResult routed = state.sync.Wave7().ChatRouter().ParseAndValidate(input, ctx);
    if (!routed.valid)
    {
        if (!routed.systemOutput.empty())
        {
            state.ui.PushChatMessage(1u, "System", routed.systemOutput);
        }
        return false;
    }
    if (state.zoneSession.IsFieldReady() && !routed.body.empty())
    {
        (void)state.zoneSession.SendChatMap(routed.body);
    }
    return true;
}
} // namespace synaptix::app::play_detail
