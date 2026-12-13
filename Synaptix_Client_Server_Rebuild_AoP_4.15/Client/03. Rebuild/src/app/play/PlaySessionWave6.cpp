#include "app/play/PlaySessionInternal.h"

#include "app/modes/ClientAppInternal.h"
#include "assets/MapFiles.h"
#include "core/File.h"
#include "data/tables/DropAndExpFormulas.h"
#include "world/WorldWave6Systems.h"

#include <algorithm>
#include <filesystem>
#include <format>

namespace synaptix::app::play_detail
{
namespace
{
[[nodiscard]] audio::WeatherAudioType ToAudioWeather(render::WeatherKind kind) noexcept
{
    switch (kind)
    {
    case render::WeatherKind::Rain:
    case render::WeatherKind::Storm:
        return audio::WeatherAudioType::Rain;
    case render::WeatherKind::Snow:
        return audio::WeatherAudioType::Snow;
    case render::WeatherKind::Overcast:
        return audio::WeatherAudioType::Wind;
    case render::WeatherKind::Clear:
    default:
        return audio::WeatherAudioType::Clear;
    }
}
} // namespace

void LoadWave6SurfaceMap(PlaySessionState& state, std::uint16_t mapIdx)
{
    state.wave6Bsp.reset();
    state.wave6R3m.reset();
    if (!state.options.assetsPath.has_value() || !state.mapTable)
    {
        return;
    }
    const detail::ResolvedNetProbeMapPaths resolved =
        detail::ResolveNetProbeMapPaths(*state.options.assetsPath, state.mapTable->table, mapIdx);
    if (!resolved.valid)
    {
        return;
    }
    if (auto bspFile = core::MappedFile::Open(resolved.bspPath))
    {
        if (auto parsed = assets::ParseBsp(bspFile.Value().Bytes()))
        {
            state.wave6Bsp = std::move(parsed).TakeValue();
        }
    }
    std::filesystem::path r3mPath = resolved.bspPath;
    r3mPath.replace_extension(".r3m");
    std::error_code ec;
    if (std::filesystem::is_regular_file(r3mPath, ec))
    {
        if (auto r3mFile = core::MappedFile::Open(r3mPath))
        {
            if (auto parsed = assets::ParseR3m(r3mFile.Value().Bytes()))
            {
                state.wave6R3m = std::move(parsed).TakeValue();
            }
        }
    }
}

void StepWave6WorldAndNetwork(PlaySessionState& state, float dtSeconds, std::uint64_t nowMs)
{
    (void)world::WorldWave6Systems::StepRemoteEntityInterpolation(state.store, dtSeconds);

    const world::PlayerVitalsSnapshot vitals{
        state.sync.Hp(),
        (std::max)(1u, state.sync.MaxHp()),
        state.sync.Fp(),
        (std::max)(1u, state.sync.MaxFp()),
        state.sync.Sp(),
        (std::max)(1u, state.sync.MaxSp()),
    };
    const bool canAct = state.sync.Wave5().CanActorAttack(state.sync.LocalSerial());
    const std::vector<world::MacroExecutionCommand> cmds =
        state.sync.Wave6().Macro().Step(dtSeconds, vitals, state.sync.Wave5(), canAct);
    for (const world::MacroExecutionCommand& cmd : cmds)
    {
        if (cmd.kind == world::MacroCommandKind::SlotChat && !cmd.chatCommand.empty() &&
            state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendChatMap(cmd.chatCommand);
        }
        else if (cmd.kind == world::MacroCommandKind::SlotSkillOrBuff && cmd.abilityId != 0u)
        {
            (void)state.combat.BeginCast(cmd.abilityId, false, 0.2f, 1.5f, state.combat.SelectedTarget());
        }
    }

    if (state.zoneSession.IsFieldReady() && nowMs - state.lastPingProbeMs >= 2000u)
    {
        state.lastPingProbeMs = nowMs;
        (void)state.zoneSession.SendPingProbe(nowMs);
    }
    const net::NetSessionStats& netStats = state.zoneSession.Stats();
    const std::uint32_t rtt = (netStats.avgPingMs > 0u) ? netStats.avgPingMs : netStats.lastPingMs;
    if (rtt > 0u)
    {
        state.synMods.SetPingMs(rtt);
    }

    if (state.audio != nullptr)
    {
        state.audio->SetWeatherAudio(ToAudioWeather(state.activeWeather), state.weatherIntensity, 1.5f);
    }
}

void AppendWave6Vfx(const PlaySessionState& state, std::vector<render::VfxQuadInstance>& vfxInstances,
                    float elapsedSec)
{
    if (state.activeWeather != render::WeatherKind::Clear && state.weatherIntensity > 0.01f)
    {
        render::AppendWeatherParticles(vfxInstances, state.sync.LocalPosition(), state.activeWeather,
                                       state.weatherIntensity, elapsedSec, 96u);
    }
    if (state.mapTable && state.sync.MapIndex() < state.mapTable->table.MapCount())
    {
        const std::size_t portalCount = state.mapTable->table.Map(state.sync.MapIndex()).portals.size();
        const std::size_t portalCap = (std::min<std::size_t>)(portalCount, 4u);
        for (std::size_t p = 0; p < portalCap; ++p)
        {
            const data::MapPortalInfo info = state.mapTable->table.DecodePortal(state.sync.MapIndex(), p);
            if (info.valid)
            {
                render::AppendPortalBeaconBeam(vfxInstances, {info.position[0], info.position[1], info.position[2]},
                                               90.0f, 10.0f, 0.25f, 0.72f, 1.0f, elapsedSec);
            }
        }
    }
}

void NotifyWave6CombatAudio(PlaySessionState& state)
{
    if (state.audio != nullptr)
    {
        state.audio->NotifyCombatIntensity(0.45f, 1u);
    }
}

audio::FootstepSurface ResolveWave6FootstepSurface(const PlaySessionState& state, const core::Vec3& pos) noexcept
{
    if (state.wave6Bsp.has_value())
    {
        const assets::SurfaceMaterialHit hit = assets::QuerySurfaceMaterialAtPoint(
            *state.wave6Bsp, state.wave6R3m.has_value() ? &*state.wave6R3m : nullptr, nullptr, pos);
        if (hit.found)
        {
            const std::string_view name = !hit.textureName.empty() ? hit.textureName : hit.materialName;
            return audio::AudioEngine::ClassifyFootstepSurface(name, state.sync.MapIndex(), hit.isWater,
                                                               audio::AudioEnvironmentZone::Outdoor);
        }
    }
    return audio::AudioEngine::ClassifyFootstepSurface("", state.sync.MapIndex(), false,
                                                       audio::AudioEnvironmentZone::Outdoor);
}

std::string FormatWave6CharacterProgressionSummary(const PlaySessionState& state)
{
    const data::LevelUpExpInfo lvl = data::ComputeLevelUpProgress(1u, 0u, 0.0);
    const data::CharacterPtCaps caps = data::LookupPtCaps(0u, 1u);
    const data::EnhancementRiskPreview enh = data::PreviewItemEnhancementRisk(data::EnhancementPreviewInput{});
    (void)state;
    return std::format("EXP:{:.1f}% PT:{}/{} UPGRADE:{:.0f}%", lvl.progressPercent, caps.melee, caps.defense,
                       enh.effectiveSuccessRate * 100.0f);
}

assets::CamPoseSample EvaluateWave6LobbyCamera(const assets::CamFile& cam, float elapsedSec)
{
    return assets::SampleLobbyCameraSequence(cam, elapsedSec).pose;
}
} // namespace synaptix::app::play_detail
