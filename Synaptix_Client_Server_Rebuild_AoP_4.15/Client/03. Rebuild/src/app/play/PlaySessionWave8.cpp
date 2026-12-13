#include "app/play/PlaySessionInternal.h"

#include "assets/Wave8AssetParity.h"
#include "net/codecs/CodecsWave8.h"
#include "net/codecs/ServerErrorsWave8.h"

#include <format>

namespace synaptix::app::play_detail
{
void InitializeWave8Systems(PlaySessionState& state)
{
    state.blockStreamer.Configure(3, 3, 3);
    if (!state.options.assetsPath.has_value())
    {
        return;
    }
    const std::filesystem::path dtDir = *state.options.assetsPath / "DataTable";
    const std::filesystem::path ndDir = dtDir / "en-ph";

    if (auto es = data::LoadEventSoundTable(dtDir / "EventSound.edf"); es)
    {
        state.eventSoundTable = std::move(es).TakeValue();
        if (state.audio != nullptr)
        {
            std::vector<data::EventSoundEntry> esEntries;
            esEntries.reserve(state.eventSoundTable->table.Count());
            for (std::size_t i = 0; i < state.eventSoundTable->table.Count(); ++i)
            {
                esEntries.push_back(state.eventSoundTable->table.Entry(i));
            }
            (void)state.audio->BindEventSoundTable(esEntries);
        }
    }
    if (auto bd = data::LoadBattleDungeonTable(dtDir / "BattleDungeon.edf"); bd)
    {
        state.battleDungeonTable = std::move(bd).TakeValue();
    }
    if (auto pe = data::LoadPatriarchEnchantTable(dtDir / "PatriarchEnchant.edf", ndDir / "NDPatriarchEnchant.edf"); pe)
    {
        state.patriarchEnchantTable = std::move(pe).TakeValue();
    }
    if (auto pm = data::LoadPeriodMissionTable(dtDir / "PERIOD_MISSION.edf", ndDir / "NDPERIOD_MISSION.edf"); pm)
    {
        state.periodMissionTable = std::move(pm).TakeValue();
    }
    if (auto ss = data::LoadSpecialStoreTable(dtDir / "SpecialStore.edf"); ss)
    {
        state.specialStoreTable = std::move(ss).TakeValue();
    }

    if (auto purCfg = core::Purifier::LoadConfigFile(*state.options.assetsPath / "System" / "Purifier.ini"); purCfg)
    {
        state.purifier.ApplyConfig(purCfg.Value());
    }
}

void StepWave8Systems(PlaySessionState& state, float dtSeconds)
{
    render::StepAniObjectEvents(state.aniObjects, dtSeconds);
    const core::Vec3 localPos = state.sync.LocalPosition();
    (void)state.blockStreamer.UpdateForWorldPosition(localPos);
    (void)state.planetWar.StepStreaming(localPos);
    state.combat.StepMagicTracks(dtSeconds);

    if (state.audio != nullptr)
    {
        state.skyAtmosphere.dayTimeHours = state.audio->WorldTimeOfDay();
    }
    const render::SkyHemisphereResult sky = render::ComputeSkyHemisphereAndAmbient(state.skyAtmosphere);
    (void)sky;
    if (state.charRenderer != nullptr)
    {
        render::EnvironmentLightingState env = state.charRenderer->EnvironmentLighting();
        env.enabled = true;
        env.dayPhase = state.skyAtmosphere.dayTimeHours / 24.0f;
        env.weather = state.activeWeather;
        env.weatherIntensity = state.weatherIntensity;
        state.charRenderer->SetEnvironmentLighting(env);
    }
    if (state.wave6Bsp.has_value())
    {
        (void)assets::SampleBspPointLight(*state.wave6Bsp, localPos);
    }
}

void PopulateWave8HudSnapshot(PlaySessionState& state, ui::HudSnapshot& s)
{
    s.wave8.autoTakeFilter = state.autoTakeFilter;
    if (state.periodMissionTable && state.periodMissionTable->table.MissionCount() > 0u)
    {
        const data::PeriodMissionEntry& m = state.periodMissionTable->table.Mission(0u);
        s.wave8.battleMission.missionActive = true;
        s.wave8.battleMission.missionTitle = std::string(m.title);
    }
}

bool HandleWave8UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs)
{
    (void)nowMs;
    switch (act.kind)
    {
    case ui::UiActionKind::HotbarBeltSelect:
        return true;
    case ui::UiActionKind::SkillQueueCancel:
        return true;
    case ui::UiActionKind::AuxEquipSlot:
        return true;
    case ui::UiActionKind::AutoTakeFilterToggle:
        if (act.arg0 == 0u)
            state.autoTakeFilter.normal = !state.autoTakeFilter.normal;
        else if (act.arg0 == 1u)
            state.autoTakeFilter.rare = !state.autoTakeFilter.rare;
        else if (act.arg0 == 2u)
            state.autoTakeFilter.unique = !state.autoTakeFilter.unique;
        else if (act.arg0 == 3u)
            state.autoTakeFilter.ore = !state.autoTakeFilter.ore;
        else if (act.arg0 == 4u)
            state.autoTakeFilter.potion = !state.autoTakeFilter.potion;
        else if (act.arg0 == 5u)
            state.autoTakeFilter.ammo = !state.autoTakeFilter.ammo;
        return true;
    case ui::UiActionKind::CombineCandidateSelect:
    case ui::UiActionKind::CombineResultConfirm:
    case ui::UiActionKind::CashSetPlusClaim:
    case ui::UiActionKind::UnitStoreSelect:
    case ui::UiActionKind::UnitStorePurchase:
    case ui::UiActionKind::VendingBracketSelect:
    case ui::UiActionKind::VendingSlotRegister:
    case ui::UiActionKind::DailyToolClaim:
        return true;
    case ui::UiActionKind::PatriarchAction:
        if (state.zoneSession.IsFieldReady())
        {
            if (act.arg0 == 0u)
            {
                (void)state.zoneSession.SendPatriarchShoutMsgLoad(0u, "Patriarch Announcement");
            }
            else
            {
                (void)state.zoneSession.SendPatriarchCandidatePledge(0u, state.activeCharName, "For the Race!");
            }
        }
        return true;
    case ui::UiActionKind::MacroSlotBind:
        if (state.zoneSession.IsFieldReady())
        {
            const net::MacroDownloadEvent macroEv{};
            (void)state.zoneSession.SendInitMacroSave(macroEv);
        }
        return true;
    default:
        return false;
    }
}

bool PlanWave8ClickMovePath(PlaySessionState& state, const core::Vec3& from, const core::Vec3& to)
{
    state.clickMoveWaypoints.clear();
    if (state.activeCollision.LeafCount() == 0u)
    {
        return false;
    }
    if (!state.activeCollision.FindPath(from, to, state.clickMoveWaypoints))
    {
        return false;
    }
    state.activeCollision.SmoothPathWaypoints(state.clickMoveWaypoints);
    if (!state.clickMoveWaypoints.empty())
    {
        state.clickMoveTarget = state.clickMoveWaypoints.front();
        return true;
    }
    return false;
}

std::string FormatWave8ServerError(const PlaySessionState& state, std::uint8_t domainKind, std::uint8_t errCode)
{
    net::ServerErrorStringSpec spec{};
    switch (domainKind)
    {
    case 0u:
        spec = net::ResolveTransportShipError(errCode);
        break;
    case 1u:
        spec = net::ResolveDungeonError(errCode);
        break;
    case 2u:
        spec = net::ResolveHskQuestError(errCode);
        break;
    case 3u:
        spec = net::ResolveUnitError(errCode);
        break;
    case 4u:
        spec = net::ResolveItemTradeError(errCode);
        break;
    default:
        spec = net::ResolveGuildError(errCode);
        break;
    }
    if (state.localeStrings)
    {
        if (const auto text = state.localeStrings->table.Find(spec.stringId); text.has_value() && !text->empty())
        {
            return std::string(*text);
        }
    }
    return std::format("ServerError(id={}, code={})", spec.stringId, errCode);
}
} // namespace synaptix::app::play_detail
