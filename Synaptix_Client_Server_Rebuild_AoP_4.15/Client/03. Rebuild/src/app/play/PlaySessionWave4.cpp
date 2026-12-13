#include "app/play/PlaySessionInternal.h"

#include <algorithm>
#include <format>

namespace synaptix::app::play_detail
{
void LoadMacroConfigOnBoot(PlaySessionState& state)
{
    if (!state.options.assetsPath.has_value())
    {
        return;
    }
    const std::filesystem::path macroPath = *state.options.assetsPath / "System" / "MacroConfig.ini";
    if (auto loaded = core::LoadMacroConfigFile(macroPath); loaded)
    {
        state.macroConfig = loaded.Value();
        for (std::size_t i = 0; i < core::kMacroSlotCount; ++i)
        {
            const core::MacroSlotConfig& slot = state.macroConfig.slots[i];
            if (slot.kind == core::MacroSlotKind::SkillOrBuff && slot.abilityId != 0u)
            {
                state.ui.ConfigureHotbarSlot(i, slot.abilityId, std::format("M{}", i + 1u));
            }
        }
    }
}

void SaveMacroConfigOnExit(const PlaySessionState& state)
{
    if (!state.options.assetsPath.has_value())
    {
        return;
    }
    const std::filesystem::path macroPath = *state.options.assetsPath / "System" / "MacroConfig.ini";
    (void)core::WriteMacroConfigFile(macroPath, state.macroConfig);
}

void PopulateWave4HudSnapshot(const PlaySessionState& state, ui::HudSnapshot& s)
{
    const world::ClassProgressionState& cls = state.sync.Wave4().ClassState();
    s.pvpKills = cls.pvpKills;
    s.pvpPoints = static_cast<std::uint32_t>(std::max(0.0, cls.pvpPoints));
    s.goldPoints = cls.specialPoints[0];
    s.killPoints = cls.specialPoints[2];
    s.autoLootEnabled = state.sync.Wave4().BagAndStore().autoLootEnabled;
    s.secondPassLocked = state.sync.Wave4().EntityState().secondPassword.locked;
    s.utsTaxRatePct = state.rpg.UtsTaxRatePercent();
    s.eventNoticeText = state.wave4EventNotice;
}

bool HandleWave4UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs)
{
    const float nowSec = static_cast<float>(nowMs) * 0.001f;
    switch (act.kind)
    {
    case ui::UiActionKind::ClassInitReset:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendEventClassInitConfirm(0u);
        }
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayClassChangeSound(0u, nowSec);
        }
        return true;
    case ui::UiActionKind::PvpPointReset:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendEventPvpReset(0u);
        }
        return true;
    case ui::UiActionKind::CasteRewardClaim:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendInvSocialListQuery(0u, 0u, 0u);
        }
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayQuestCompleteSound(nowSec);
        }
        return true;
    case ui::UiActionKind::AttackPartSelect:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendInvCombatMode(static_cast<std::uint8_t>(act.arg0));
        }
        return true;
    case ui::UiActionKind::UpgradeExtExecute:
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayCraftSound(true, nowSec);
        }
        return true;
    case ui::UiActionKind::CurrencyExchange:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendStoreDalantToGold(act.arg0 > 0u ? act.arg0 : 1000u);
        }
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayExchangeSound(true, nowSec);
        }
        return true;
    case ui::UiActionKind::UtsTaxSet:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendPatriarchSetTaxRate(static_cast<std::uint8_t>(act.arg0));
        }
        return true;
    case ui::UiActionKind::AutoLootToggle:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendInvAutoLootToggle(act.arg0 != 0u);
        }
        return true;
    case ui::UiActionKind::PatriarchRegister:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendPatriarchCandidateList();
        }
        return true;
    case ui::UiActionKind::PatriarchShout:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendVoteChat(0u, "Patriarch Broadcast");
        }
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayPatriarchBroadcastSound(nowSec);
        }
        return true;
    case ui::UiActionKind::CommitteeVote:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendInvPatriarchVote(static_cast<std::uint8_t>(act.arg0));
        }
        return true;
    case ui::UiActionKind::LockAuthSubmit:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendUiLockCertify("0000");
        }
        return true;
    case ui::UiActionKind::LockChangeSubmit:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendUiLockChangePassword("0000", "0000", "0000", 0u, "synaptix");
        }
        return true;
    case ui::UiActionKind::PassResetSubmit:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendUiLockForgetPassword();
        }
        return true;
    case ui::UiActionKind::GuildMasterVote:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendGuildElectionQuery(0u);
        }
        return true;
    case ui::UiActionKind::GuildNpcScramble:
        if (state.zoneSession.IsFieldReady())
        {
            (void)state.zoneSession.SendGuildBattleInfoQuery(0u, act.arg0);
        }
        if (state.audio != nullptr)
        {
            (void)state.audio->PlayGuildWarSound(0u, nowSec);
        }
        return true;
    default:
        return false;
    }
}

void ReconcileWave4SfxAndUi(std::span<const net::ZoneEvent> events, PlaySessionState& state, float nowSec)
{
    for (const net::ZoneEvent& ev : events)
    {
        if (const auto* boss = std::get_if<net::BossSmsEvent>(&ev.data))
        {
            state.wave4EventNotice = boss->message.empty() ? "Boss Monster Alert!" : boss->message;
            state.ui.ShowGmNotice(state.wave4EventNotice);
            if (state.audio != nullptr)
            {
                (void)state.audio->PlayBossSmsSound(nowSec);
            }
        }
        else if (const auto* g4 = std::get_if<net::GuildWave4Event>(&ev.data))
        {
            if (g4->action == net::GuildWave4Event::Action::BattleStart && state.audio != nullptr)
            {
                (void)state.audio->PlayGuildWarSound(0u, nowSec);
            }
        }
        else if (const auto* st4 = std::get_if<net::StoreWave4Event>(&ev.data))
        {
            if (st4->action == net::StoreWave4Event::Action::ExchangeResult && state.audio != nullptr)
            {
                (void)state.audio->PlayExchangeSound(st4->errCode == 0u, nowSec);
            }
        }
        else if (const auto* j4 = std::get_if<net::JournalWave4Event>(&ev.data))
        {
            if (j4->action == net::JournalWave4Event::Action::CompleteInform && state.audio != nullptr)
            {
                (void)state.audio->PlayQuestCompleteSound(nowSec);
            }
        }
    }
}

void AppendWave4Vfx(const PlaySessionState& state, std::span<const std::uint32_t> visibleDense,
                    std::vector<render::VfxQuadInstance>& vfxInstances, float elapsedSec)
{
    const world::ConstEntityColumns cols = state.store.ConstColumns();
    const std::size_t shadowCap = (std::min<std::size_t>)(visibleDense.size(), 64u);
    for (std::size_t i = 0; i < shadowCap; ++i)
    {
        const std::uint32_t d = visibleDense[i];
        if (d < state.store.Count())
        {
            render::AppendContactShadow(vfxInstances, {cols.x[d], cols.y[d], cols.z[d]}, 9.5f, 0.42f);
        }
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
                render::AppendPortalVortex(
                    vfxInstances, {info.position[0], info.position[1], info.position[2]}, 22.0f, 0.25f, 0.65f, 1.0f,
                    elapsedSec);
            }
        }
    }
}
} // namespace synaptix::app::play_detail
