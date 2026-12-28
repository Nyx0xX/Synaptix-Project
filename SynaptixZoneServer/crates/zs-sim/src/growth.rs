//! Recovery, EXP, mastery counters, classes, death and revival.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CPlayer::AutoRecover` (`.c:54411`)
//! - `CPlayer::Emb_AlterStat` (`.c:55882`)
//! - `CPlayer::CalcExp` (`.c:56347`), `CalcExpForAnimus` (`.c:56527`), `AlterExp` (`.c:57072`),
//!   `GetPartyExpDistributionRate` (`.c:57825`), `IsPassExpLimitLvDiff` (`.c:69855`)
//! - `CPlayer::Corpse` (`.c:51824`), `pc_Revival` (`.c:95485`),
//!   `pc_UseRecoverLossExpItem` (`.c:51569`)
//! - `pc_SelectClassRequest` (`.c:78110`), `RewardChangeClassMastery` (`.c:78293`),
//!   `RewardChangeClassRewardItem` (`.c:78500`), `pc_InitClass` (`.c:79013`),
//!   `GetInitClassCost` (`.c:58934`)

#![allow(non_snake_case)]

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::combat_wire::{_player_die_zocl, _player_revival_zocl};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::_stat_inform_zocl;
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::move_wire::_level_up_zocl;
use zs_protocol::notice_wire::_alter_exp_party_inform_zocl;
use zs_protocol::social_wire::_party_member_upd;
use zs_protocol::summon_wire::TOWER_DESTROY_RESET;
use zs_protocol::stat_uncap::{_max_hfsp_zocl_32, _recover_zocl_32};
use zs_protocol::MAX_PLAYER;
use zs_world::CMapOperation;

use crate::battle::{Swing, Unit, OBJ_ID_PLAYER};
use crate::effect_param::{have, state};
use crate::inventory::{_STORAGE_LIST_db_con, INVALID_ITEM_SERIAL, STORAGE_POS_INVEN};
use crate::mastery::{
    stat_index, MASTERY_DEFENCE, MASTERY_FORCE, MASTERY_MAKE, MASTERY_SHIELD, MASTERY_SKILL,
    MASTERY_SPECIAL, MASTERY_WEAPON, STAT_CUM_MAX, STAT_SKILL,
};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Highest level of all: `Exp.dat` has 81 rows, 0 to 80 (`GetMaxLv`, `.c:123503`). Each character has
/// its own limit below that ([`CPlayer::m_byMaxLevel`]).
pub const MAX_PLAYER_LEVEL: u8 = 80;
/// `s_fExpDivUnderParty_Kill` (`.c:31353`): kill EXP of a party of one to eight.
pub(crate) const PARTY_KILL_EXP: [f32; 8] = [1.0, 1.1, 1.5, 2.0, 2.5, 3.0, 3.5, 4.5];
/// `s_nRevDefPoint` (`.c:31356`).
const RECOVER_DP: i32 = 10;
const RECOVER_INTERVAL_MS: u64 = 2000;
/// `.c:54491`.
const MAX_STEP_PER_RECOVERY: f32 = 400.0;
/// Gold for the first five class resets (`.c:58945`); every further one costs the last.
const CLASS_RESET_COST: [u32; 5] = [1_000, 10_000, 100_000, 1_000_000, 1_000_000];

/// `byReason` of `Emb_AlterStat`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StatReason {
    /// Trained by using it.
    Use = 0,
    /// Given as is, by a class change.
    Reward = 1,
    /// Reward of a quest: no level factor, but the bonuses (`.c:58366-58420`).
    Quest = 2,
}

/// Where EXP comes from.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum ExpSource {
    Hunt,
    /// Death or an animus penalty: the rate of the server applies and the loss can be recovered.
    Loss,
    /// Item that gives lost EXP back: no bonus of any kind.
    Recovery,
    /// `AlterExp_Potion` (`.c:57338`): as it is, with the rest kept for the next level.
    Potion,
    /// The rates of the server and of effects, but no EXP charm (`.c:57105-57170`).
    Quest,
}

impl CPlayer {
    /// `m_nAddDfnMstByClass`.
    pub(crate) fn defence_mastery_factor(&self, tables: Option<&zs_data::GameDataTables>) -> i32 {
        self.class_chain()
            .filter_map(|c| tables?.class_row(c))
            .map(|row| row.m_nUpValueDefMastery)
            .sum()
    }

    /// `m_dwExpRate` for the client: `100_000_000` is the whole level.
    pub(crate) fn exp_rate(&self, tables: Option<&zs_data::GameDataTables>) -> u32 {
        let limit = tables.and_then(|t| t.exp_limit(self.m_byLevel)).filter(|l| *l > 0.0);
        limit.map_or(0, |l| (self.m_dExp / l * 100_000_000.0).clamp(0.0, 100_000_000.0) as u32)
    }
}

impl CMainThread {
    pub(crate) fn send_recover(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _recover_zocl_32 {
                dwHP: p.m_dwHP,
                dwFP: p.m_dwFP,
                dwST: p.m_dwSP,
                dwDP: p.m_dwDP,
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Recomputes bonuses and maximum vitals and tells the client what changed.
    /// Native: `ReCalcMaxHFSP` (`.c:60571`), `CheckAlterMaxPoint` (`.c:83760`).
    pub fn refresh_vitals_after_equip_change(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let maxima = |p: &CPlayer| [p.m_dwMaxHP, p.m_dwMaxFP, p.m_dwMaxSP];
        let old = maxima(&self.players[idx]);
        let old_dp = (self.players[idx].m_dwMaxDP, self.players[idx].m_dwDP);
        self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
        let p = &self.players[idx];
        if maxima(p) != old {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _max_hfsp_zocl_32 {
                    dwMaxHP: p.m_dwMaxHP,
                    dwMaxFP: p.m_dwMaxFP,
                    dwMaxST: p.m_dwMaxSP,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
            self.send_recover(slot, gate_out);
        }
        if p.m_dwMaxDP != old_dp.0 {
            let max = p.m_dwMaxDP.min(u32::from(u16::MAX)) as u16;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: RfFrame::new(11, 133, max.to_le_bytes().to_vec()),
            });
        }
        if p.m_dwDP != old_dp.1 {
            self.send_dp_inform(slot, gate_out);
        }
    }

    /// Timers of every player: recovery each two seconds, the defence mastery limit each second.
    pub(crate) fn tick_player_growth(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let (now, step) = (self.now_ms(), self.cfg.tick_interval_ms.max(1));
        let due = |every: u64| now % every < step;
        if due(1000) {
            self.players.iter_mut().for_each(|p| p.m_byDefMatCount = 0);
            for slot in 0..self.players.len() as u16 {
                self.check_pos_in_town(slot, gate_out);
                if self.players[usize::from(slot)].m_LastInforms.is_some() {
                    self.changed_informs(slot, gate_out);
                }
                // Every loop in the original (`.c:53752`): an end by time has no other event.
                self.SenseState(slot, gate_out);
            }
        }
        if due(RECOVER_INTERVAL_MS) {
            for slot in 0..self.players.len() {
                let p = &self.players[slot];
                if p.m_bLoad && p.m_bLive && p.m_bMapIn {
                    self.auto_recover(slot as u16, gate_out);
                    if self.players[slot].race_index() == 1 {
                        self.recover_stored_animus(slot as u16);
                    }
                }
                if self.players[slot].m_bLoad && self.players[slot].race_index() == 0 {
                    self.charge_booster(slot as u16, gate_out);
                }
            }
        }
    }

    /// Native: `CPlayer::CheckPosInTown` (`.c:60863`): `[4, 34]` tells the player which town it
    /// stands in, after a step of more than 50 units.
    fn check_pos_in_town(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bLoad || !p.m_bMapIn {
            return;
        }
        let (map, pos, last) = (p.m_wMapIndex, p.m_fCurPos, p.m_TownCheck);
        let far = |a: f32, b: f32| (a - b).abs() > 50.0;
        if last.is_some_and(|(m, at, _)| m == map && !far(pos[0], at[0]) && !far(pos[2], at[1])) {
            return;
        }
        let town = self.town_at(map, pos, p.race_index()).unwrap_or(u8::MAX);
        self.players[usize::from(slot)].m_TownCheck = Some((map, [pos[0], pos[2]], town));
        if last.is_none_or(|l| l.2 != town) {
            gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(4, 34, vec![town]) });
        }
    }

    /// The jump check of `CPlayer::AutoRecover` (`.c:54476-54512`): who moved more than 400 units
    /// since the last recovery goes back to that place.
    fn jumped(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) -> bool {
        let idx = usize::from(slot);
        if self.users[idx].m_byUserDgr != 0 {
            return false;
        }
        let p = &mut self.players[idx];
        let (map, pos, layer) = (p.m_wMapIndex, p.m_fCurPos, p.m_wMapLayer);
        let last = p.m_LastRecv.replace((map, pos));
        let Some((_, back)) = last.filter(|(m, _)| *m == map) else { return false };
        let step = (pos[0] - back[0]).abs().max((pos[2] - back[2]).abs());
        if step <= MAX_STEP_PER_RECOVERY {
            return false;
        }
        tracing::warn!(slot, serial = p.m_dwAvatorSerial, map, step, "player jumped, sent back");
        self.change_map(slot, map, layer, back, 4, gate_out);
        let frame = crate::guild_battle::recall_result(map, back, 4);
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        true
    }

    /// Native: `CPlayer::AutoRecover` (`.c:54411`).
    fn auto_recover(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        if self.jumped(slot, gate_out) {
            return;
        }
        let own_town = self
            .unit(OBJ_ID_PLAYER, slot)
            .is_some_and(|u| self.town_at(u.map, u.pos, u.race) == Some(u.race));
        let p = &mut self.players[usize::from(slot)];
        if p.is_riding() {
            return;
        }
        let ep = &p.m_EP;
        let sitting = p.m_byStandType == 1;
        // Points while walking, standing and sitting. Running and flying give none.
        let point = |walk: i32, stand: i32, sit: i32| match (p.m_bMove, p.m_byMoveType) {
            (true, 0) => walk,
            (true, _) => 0,
            _ if sitting => sit,
            _ => stand,
        } as f32;
        let blocked = |s: usize| ep.state(state::NO_RECOVER) || ep.state(s);
        let (mut hp, mut fp, mut sp) = (0, 0, 0);
        if !blocked(state::NO_RECOVER_HP) && p.m_dwHP < p.m_dwMaxHP {
            hp = (point(2, 4, 6) * ep.rate(14)) as i32;
        }
        let still = !p.m_bMove || p.m_byMoveType == 0;
        if !blocked(state::NO_RECOVER_FP) && p.m_dwFP < p.m_dwMaxFP && still {
            fp = (point(1, 2, 3) * ep.rate(15) + (ep.plus(25) as i32 / 100) as f32) as i32;
        }
        if !blocked(state::NO_RECOVER_SP) {
            sp = (point(1, 2, 3) * ep.rate(16)) as i32;
        }
        if sp == 0 && p.m_bMove && !own_town {
            sp = match p.m_byMoveType {
                1 => -2,
                2 => -60,
                _ => 0,
            };
        }
        let dp = if p.m_dwDP < p.m_dwMaxDP { RECOVER_DP } else { 0 };
        let extra = |base: i32, flat: usize, share: usize, max: u32| {
            let with_flat = (base as f32 + ep.plus(flat)) as i32;
            (with_flat as f32 + ep.have(share).max(0.0) * max as f32) as i32
        };
        hp = extra(hp, 32, 12, p.m_dwMaxHP);
        fp = extra(fp, 33, 13, p.m_dwMaxFP);
        sp = extra(sp, 34, 14, p.m_dwMaxSP);
        // Losing HP this way never goes below a tenth.
        if hp < 0 && i64::from(p.m_dwHP) + i64::from(hp) <= i64::from(p.m_dwMaxHP / 10) {
            hp = 0;
        }

        let old = (p.m_dwHP, p.m_dwFP, p.m_dwSP, p.m_dwDP);
        p.m_dwHP = p.m_dwHP.saturating_add_signed(hp).clamp(1, p.m_dwMaxHP);
        p.m_dwFP = p.m_dwFP.saturating_add_signed(fp).min(p.m_dwMaxFP);
        p.m_dwSP = p.m_dwSP.saturating_add_signed(sp).min(p.m_dwMaxSP);
        p.m_dwDP = p.m_dwDP.saturating_add_signed(dp).min(p.m_dwMaxDP);
        if old != (p.m_dwHP, p.m_dwFP, p.m_dwSP, p.m_dwDP) {
            self.send_recover(slot, gate_out);
        }
    }

    /// Native: `CPlayer::Emb_AlterStat` (`.c:55882`): raises one mastery counter. For skills
    /// `index` is the skill, not its mastery.
    pub(crate) fn alter_stat(
        &mut self,
        slot: u16,
        class: u8,
        index: usize,
        amount: i32,
        reason: StatReason,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let tables = self.data_tables.clone();
        let tables = tables.as_deref();
        let idx = usize::from(slot);
        let Some(stat) = stat_index(class, index) else {
            tracing::warn!(slot, class, index, "mastery index outside the native range");
            return;
        };
        let p = &self.players[idx];
        if amount <= 0 || !p.m_bLoad || p.m_bInGuildBattle {
            return;
        }
        let server = self.room_rate(
            slot,
            |r| r.PremiumBasseMastery,
            tables.map_or(1.0, |t| t.server_rate_ini.MasteryGetRate),
        );
        let time = self.play_time_rate(slot);
        let mut gain = amount;
        if reason != StatReason::Reward {
            if reason == StatReason::Use {
                gain = gain.saturating_mul(5 * (i32::from(p.m_byLevel) / 10 + 1));
            }
            // The special mastery of Cora takes no bonus.
            if class != MASTERY_SPECIAL || p.race_index() != 1 {
                let base = gain as f32;
                let charm = match p.m_EP.have(have::MASTERY_1) {
                    0.0 => p.m_EP.have(have::MASTERY_2),
                    first => first + p.m_EP.have(have::MASTERY_2),
                };
                gain = (base + base * (server - 1.0)) as i32;
                if charm > 1.0 {
                    gain = (gain as f32 + base * (charm - 1.0)) as i32;
                }
                gain = (gain as f32 + base * (p.m_EP.rate(35) - 1.0)) as i32;
            }
        }
        gain = (f64::from(gain) * time) as i32;
        let mastery = if class == MASTERY_SKILL {
            let row = tables.and_then(|t| t.sf_use_row(0, index as u16));
            match row.map(|r| usize::try_from(r.m_nMastIndex).unwrap_or(usize::MAX)) {
                Some(m) if m < 8 => m,
                Some(_) => return,
                None => index,
            }
        } else {
            index
        };
        let room = p.mastery_room(tables, class, mastery);
        let gain = (gain.max(0) as u32).min(room);
        if gain == 0 || p.m_StatCum[stat] > STAT_CUM_MAX {
            return;
        }
        let before = p.m_pmMst.clone();
        let p = &mut self.players[idx];
        p.m_StatCum[stat] = p.m_StatCum[stat].saturating_add(gain);
        let new_stat = p.m_StatCum[stat];
        p.refresh_mastery(tables);
        let raised = p.m_pmMst.levels_differ(&before);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _stat_inform_zocl {
                byStatIndex: stat as u8,
                dwNewStat: new_stat,
                byReason: reason as u8,
            }
            .encode(),
        });
        if raised {
            self.refresh_vitals_after_equip_change(slot, gate_out);
        }
    }

    /// Using a force also trains the force item itself: `dur += scale * (lv / 10 + 1) * amount`
    /// (`.c:72540`, `.c:79990`) and `[3, 44]`.
    pub(crate) fn train_force_item(
        &mut self,
        slot: u16,
        serial: u16,
        amount: i32,
        scale: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let rate = self
            .data_tables
            .as_deref()
            .map_or(1.0, |t| t.server_rate_ini.ForceLiverAccumRate);
        let rate = self.room_rate(slot, |r| r.PremiumSkillForceMastery, rate);
        let p = &mut self.players[usize::from(slot)];
        let gain = scale * (i32::from(p.m_byLevel) / 10 + 1) * amount;
        let gain = (gain as f32 * rate * p.m_EP.have(have::MASTERY_1).max(1.0)) as i32;
        let Some(item) = p.m_dbForce.GetPtrFromSerialMut(serial).filter(|_| gain > 0) else {
            return;
        };
        item.m_dwDur = (item.m_dwDur + gain as u64).min(u64::from(STAT_CUM_MAX));
        let mut body = serial.to_le_bytes().to_vec();
        body.extend((item.m_dwDur as u32).to_le_bytes());
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(3, 44, body) });
    }

    /// Native: `_GetPartyMemberInCircle` (`.c:56245`): living members near `slot`, itself included.
    pub(crate) fn party_in_circle(&self, slot: u16) -> Vec<u16> {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return Vec::new();
        };
        let near = |u: &Unit| {
            u.is_with(&me)
                && (u.pos[0] - me.pos[0]).abs() <= 540.0
                && (u.pos[2] - me.pos[2]).abs() <= 540.0
                && (u.pos[1] - me.pos[1]).abs() <= 100.0
        };
        self.party_members(slot)
            .into_iter()
            .filter(|&m| self.unit(OBJ_ID_PLAYER, m).is_some_and(|u| near(&u)))
            .collect()
    }

    /// A tenth of the defence mastery goes to the party around (`.c:58280-58350`).
    pub(crate) fn share_defence_mastery(
        &mut self,
        slot: u16,
        amount: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let level = i32::from(self.players[usize::from(slot)].m_byLevel);
        let share = (((level / 10 + 1) * amount) as f32 * 0.1 + 0.5) as i32;
        for member in self.party_in_circle(slot) {
            if member != slot {
                self.alter_stat(member, MASTERY_DEFENCE, 0, share, StatReason::Reward, gate_out);
            }
        }
    }

    /// `(attack EXP allowed, any EXP allowed)` for a level gap (`.c:69855`).
    pub(crate) fn exp_level_gap_ok(&self, slot: u16, level: i32) -> bool {
        let p = &self.players[usize::from(slot)];
        let gap = (i32::from(p.m_byLevel) - level) as f32;
        let wider = p.m_EP.have(have::EXP_LEVEL_GAP);
        gap <= wider + 3.0 && gap >= -10.0 - wider
    }

    /// Native: `_check_exp_after_attack` (`.c:74865`). Returns the whole damage.
    pub(crate) fn check_exp_after_attack(
        &mut self,
        slot: u16,
        swing: &Swing,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> i32 {
        let mut total = 0i32;
        for hit in &swing.hits {
            let sum = hit.damage.saturating_add(hit.active.unwrap_or(0));
            if hit.damage > 0 {
                total = total.saturating_add(sum);
            }
            if hit.dst.id == OBJ_ID_MONSTER && hit.damage > 1 {
                self.calc_exp(slot, &hit.dst, sum, gate_out);
            }
        }
        total
    }

    /// Kill EXP of a monster: 30 % of its EXP. Native gives 50 % for one in emotion state 4 (fear),
    /// which this server's monsters never enter. Open.
    pub(crate) fn kill_exp(&self, mon: &Unit) -> f32 {
        let m = &self.monsters[usize::from(mon.index)];
        m.m_Row.m_fExt * 0.3
    }

    /// Native: `CPlayer::CalcExp` and, for Cora, `CalcExpForAnimus`. Runs before the damage counts.
    fn calc_exp(
        &mut self,
        slot: u16,
        mon: &Unit,
        damage: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let me = self.unit(OBJ_ID_PLAYER, slot);
        if damage <= 0 || me.is_none_or(|u| self.in_town(&u)) {
            return;
        }
        let cora = self.players[usize::from(slot)].race_index() == 1;
        let allowed = self.exp_level_gap_ok(slot, mon.level);
        // Cora still feeds the animus of the party when the gap is too large.
        if !allowed && !cora {
            return;
        }
        let kill = damage as u32 >= mon.hp;
        let m = &self.monsters[usize::from(mon.index)];
        if allowed && !m.is_pit_boss() {
            let part = (damage as u32).min(mon.hp) as f32 / m.m_Row.m_fMaxHP.max(1.0);
            let exp = m.m_Row.m_fExt * 0.7 * part;
            if self.players[usize::from(slot)].is_riding() {
                let rate = self
                    .data_tables
                    .as_deref()
                    .map_or(1.0, |t| t.server_rate_ini.UnitHitExp);
                self.alter_exp(slot, f64::from(exp * rate), ExpSource::Hunt, gate_out);
                self.train_pilot(slot, exp, mon.level, gate_out);
            } else {
                self.alter_exp(slot, f64::from(exp), ExpSource::Hunt, gate_out);
            }
        }
        if !kill {
            return;
        }
        let mut exp = self.kill_exp(mon);
        if self.players[usize::from(slot)].m_wPartyIndex.is_none() {
            let riding = self.players[usize::from(slot)].is_riding();
            if allowed {
                self.alter_exp(slot, f64::from(exp), ExpSource::Hunt, gate_out);
                if riding {
                    self.train_pilot(slot, exp, mon.level, gate_out);
                }
            }
            if cora && !riding {
                self.feed_animus(slot, exp, mon.level, gate_out);
            }
            return;
        }
        let members = self.party_in_circle(slot);
        if members.is_empty() {
            return;
        }
        exp *= PARTY_KILL_EXP[members.len().min(8) - 1];
        let mut levels: Vec<i32> = members
            .iter()
            .map(|m| i32::from(self.players[usize::from(*m)].m_byLevel))
            .collect();
        let total: i32 = levels.iter().sum();
        if total <= 1 {
            return;
        }
        let of_member = levels.clone();
        levels.sort_unstable_by(|a, b| b.cmp(a));
        let (best, second) = (levels[0], levels.get(1).copied().unwrap_or(0));
        for (member, level) in members.into_iter().zip(of_member) {
            let share = exp * level as f32 / total as f32;
            let share = share + party_share_rate(level, best, second) * share;
            if share < 1.0 {
                continue;
            }
            if allowed {
                self.alter_exp(member, f64::from(share), ExpSource::Hunt, gate_out);
                // `.c:56501`
                Self::send_to(gate_out, member, _alter_exp_party_inform_zocl { fExp: share }.encode());
                if self.players[usize::from(member)].is_riding() {
                    self.train_pilot(member, share, mon.level, gate_out);
                }
            }
            if cora && !self.players[usize::from(member)].is_riding() {
                self.feed_animus(member, share, mon.level, gate_out);
            }
        }
    }

    /// Kill EXP for the summoned animus (`.c:56716-56737`): `exp / 5000 + monster level`.
    fn feed_animus(
        &mut self,
        master: u16,
        exp: f32,
        level: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let animus = self.unit(zs_protocol::summon_wire::OBJ_ID_ANIMUS, master);
        if animus.is_some_and(|a| (a.level - level).abs() <= 10) {
            self.animus_alter_exp(master, (exp / 5000.0 + level as f32) as i64, gate_out);
        }
    }

    /// Special mastery of a MAU pilot: `exp / 180 + monster level`.
    pub(crate) fn train_pilot(
        &mut self,
        slot: u16,
        exp: f32,
        level: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let gain = (exp / 180.0 + level as f32) as i32;
        self.alter_stat(slot, MASTERY_SPECIAL, 0, gain, StatReason::Use, gate_out);
    }

    /// Native: `CPlayer::AlterExp` (`.c:57072`).
    pub(crate) fn alter_exp(
        &mut self,
        slot: u16,
        amount: f64,
        source: ExpSource,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let tables = self.data_tables.clone();
        let Some(tables) = tables.as_deref() else {
            return;
        };
        let (in_pc_room, time) = (self.in_pc_room(slot), self.play_time_rate(slot));
        let p = &mut self.players[idx];
        if !p.m_bLoad || amount == 0.0 || !amount.is_finite() || p.m_byLevel >= p.m_byMaxLevel {
            return;
        }
        let mut gain = amount;
        if !matches!(source, ExpSource::Recovery | ExpSource::Potion) {
            let ini = &tables.server_rate_ini;
            // Quests take the normal rate in a PC room too (`.c:57175`).
            let server = match amount < 0.0 {
                true => ini.PlayerLostExp,
                false if in_pc_room && source != ExpSource::Quest => ini.PremiumPlayerExp,
                false => ini.PlayerExpRate,
            };
            gain += amount * f64::from(server - 1.0);
            // The original unlocks the bonus list of a MAU pilot for this.
            let locked = std::mem::replace(&mut p.m_EP.m_bLock, false);
            let ep = &p.m_EP;
            if gain > 0.0 && source != ExpSource::Quest {
                let charms = [have::EXP_1, have::EXP_2, have::EXP_3, have::EXP_4, have::EXP_5];
                let mut bonus: f32 = charms.iter().map(|&i| ep.have(i) - 1.0).sum();
                if in_pc_room {
                    // This charm counts only for what it gives above the room.
                    let charm = ep.have(have::EXP_4);
                    bonus += (charm - ini.PremiumPlayerExp).max(0.0) - (charm - 1.0);
                }
                gain += amount * f64::from(bonus.max(0.0));
            }
            gain += amount * f64::from(ep.rate(34) - 1.0 + ep.rate(38) - 1.0);
            p.m_EP.m_bLock = locked;
            if amount < 0.0 {
                p.m_dLossExp = -gain;
            }
        } else {
            p.m_dLossExp = 0.0;
        }

        let exp = (p.m_dExp + gain * time).max(0.0);
        let limit = tables.exp_limit(p.m_byLevel).unwrap_or(f64::MAX);
        if exp < limit {
            p.m_dExp = exp;
            self.send_exp(slot, gate_out);
            return;
        }
        // One level at a time; what is left over is only kept for recovered EXP.
        let keep = matches!(source, ExpSource::Recovery | ExpSource::Potion)
            && p.m_byLevel + 1 < p.m_byMaxLevel;
        p.m_dExp = if keep { exp - limit } else { 0.0 };
        let level = p.m_byLevel + 1;
        self.set_level(slot, level, gate_out);
        self.send_exp(slot, gate_out);
    }

    /// Native: `SendMsg_AlterExpInform` (`[11, 4]`, `u32`, `.c:106015`).
    pub(crate) fn send_exp(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let rate = self.players[usize::from(slot)].exp_rate(self.data_tables.as_deref());
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(11, 4, rate.to_le_bytes().to_vec()),
        });
    }

    /// Native: `CPlayer::SetLevel`: new level, full HP, FP and SP.
    pub(crate) fn set_level(
        &mut self,
        slot: u16,
        level: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        self.players[idx].m_byLevel = level.clamp(1, MAX_PLAYER_LEVEL);
        self.refresh_vitals_after_equip_change(slot, gate_out);
        let p = &mut self.players[idx];
        p.m_dwHP = p.m_dwMaxHP;
        p.m_dwFP = p.m_dwMaxFP;
        p.m_dwSP = p.m_dwMaxSP;
        let (serial, level) = (p.m_dwAvatorSerial, p.m_byLevel);
        let (map, pos) = (p.m_wMapIndex, p.m_fCurPos);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(map, pos, Some(slot)),
            except_slot: None,
            frame: _level_up_zocl { dwSerial: serial, byLevel: level }.encode(),
        });
        self.send_recover(slot, gate_out);
        self.send_party_member_upd(slot, _party_member_upd::Lv(level), gate_out);
        self.quest_level_up(slot, gate_out);
        self.equip_level_limit(slot, gate_out);
        self.class_change_inform(slot, gate_out);
    }

    /// `[11, 5]`: the level for the next class is reached (`.c:54102`, `.c:50510`, `.c:106123`).
    pub(crate) fn class_change_inform(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        if p.class_level_reached(self.data_tables.as_deref()) {
            let class = p.m_wClassRecordIndex.to_le_bytes().to_vec();
            Self::send_class_result(slot, 5, class, gate_out);
        }
    }

    /// Native: `CPlayer::Corpse` (`.c:51824`).
    pub(crate) fn player_corpse(
        &mut self,
        slot: u16,
        killer: Option<&Unit>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let me = self.unit(OBJ_ID_PLAYER, slot);
        let (serial, map, pos) = {
            let p = &mut self.players[idx];
            p.m_dwHP = 0;
            p.m_bLive = false;
            p.m_bMove = false;
            p.m_SelfDestruct = None;
            (p.m_dwAvatorSerial, p.m_wMapIndex, p.m_fCurPos)
        };
        self.guild_battle_death(slot, killer.map(|k| (k.id, k.index)), gate_out);
        self.clear_effects_on_death(slot, gate_out);
        self.leave_siege_mode(slot, gate_out);
        self.stop_mining(slot, gate_out);
        self.animus_master_died(slot);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(map, pos, Some(slot)),
            except_slot: None,
            frame: _player_die_zocl { wIndex: slot, dwSerial: serial }.encode(),
        });
        let revive = (self.players[idx].m_EP.have(51) * 100.0).clamp(0.0, 100.0) as u32;
        if revive > 0 && self.m_CombatRng.next_range_u32(100) <= revive {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: RfFrame::new(3, 58, vec![revive as u8]),
            });
        }
        if let Some((me, mon)) = me.zip(killer.filter(|k| k.id == OBJ_ID_MONSTER)) {
            self.lose_exp_on_death(slot, &me, mon, gate_out);
        }
        if let Some(killer) = killer {
            self.player_killed_by(slot, killer, gate_out);
        }
    }

    /// Only a monster that takes EXP does, half of the time, outside towns and above level 7
    /// (`.c:51965-52030`).
    fn lose_exp_on_death(
        &mut self,
        slot: u16,
        me: &Unit,
        mon: &Unit,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let takes = self.monsters[usize::from(mon.index)].m_Row.m_bExpDown != 0;
        let field = self
            .maps
            .get(usize::from(me.map))
            .is_none_or(|m| m.m_pMapSet.m_nMapType == 0);
        let rng = &mut self.m_CombatRng;
        if self.players[usize::from(slot)].m_bInGuildBattle {
            return;
        }
        if !takes || !field || me.level <= 7 || rng.next_range_u32(100) >= 50 {
            return;
        }
        let steps = (me.level - mon.level).abs() + rng.next_range_u32(5) as i32 + 1;
        let part = f64::from(steps.min(20)) * 0.01 * f64::from(rng.next_range_u32(100)) / 100.0;
        if self.in_town(me) {
            return;
        }
        let loss = self.players[usize::from(slot)].m_dExp * part;
        if loss > 1.0 {
            self.alter_exp(slot, -loss, ExpSource::Loss, gate_out);
        }
    }

    /// Native: `CPlayer::pc_Revival` (`.c:95485`): back to the start point with full vitals.
    pub fn pc_Revival(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || self.players[idx].m_bLive {
            return;
        }
        // Who dies in a dungeon comes back where the way in was (`.c:95523`).
        if let Some((map, pos)) = self.leave_dungeon(slot, false, gate_out) {
            return self.revive_at(slot, map, pos, gate_out);
        }
        let race = self.players[idx].race_index();
        let serial = self.players[idx].m_dwAvatorSerial;
        let old_map = self.players[idx].m_wMapIndex;
        // A fighter of a guild battle comes back at the start of the own side (`.c:438500`).
        let (map, pos) = self
            .guild_battle_bind(slot)
            .or_else(|| CMapOperation::GetPosStartMap(&self.maps, race, serial))
            .unwrap_or((old_map, [0.0; 3]));
        self.revive_at(slot, map, pos, gate_out);
    }

    /// Alive again with full vitals at a place, with the answer `[4, 6]` of the revival.
    pub(crate) fn revive_at(
        &mut self,
        slot: u16,
        map: u16,
        pos: [f32; 3],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let old_map = self.players[idx].m_wMapIndex;
        let special = |m: &zs_world::CMapData| m.m_pMapSet.m_nMapType != 0;
        let special = self.maps.get(usize::from(map)).is_some_and(special);
        self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
        let p = &mut self.players[idx];
        p.m_bLive = true;
        p.m_bMove = false;
        p.m_byMoveType = 1;
        p.m_dwHP = p.m_dwMaxHP;
        p.m_dwFP = p.m_dwMaxFP;
        p.m_dwSP = p.m_dwMaxSP;
        p.m_wMapIndex = map;
        p.m_wMapLayer = 0;
        if !special {
            p.m_SavedPlace = None;
        }
        p.m_fOldPos = pos;
        p.m_fCurPos = pos;
        p.m_fTarPos = pos;
        p.m_LastRecv = Some((map, pos));
        let short = |v: u32| v.min(u32::from(u16::MAX)) as u16;
        let frame = _player_revival_zocl {
            byRet: 0,
            wStartMapIndex: map,
            zPos: float_to_short3(pos),
            byLevel: p.m_byLevel,
            wCurHP: short(p.m_dwHP),
            wCurFP: short(p.m_dwFP),
            wCurST: short(p.m_dwSP),
            byZoneCode: u8::from(map != old_map),
        }
        .encode();
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        self.send_recover(slot, gate_out);
    }

    /// Native: `pc_UseRecoverLossExpItem` (`.c:51569`, `[7, 26]` -> `[7, 27]`): returns the
    /// recovered percentage or a negative error.
    pub fn pc_UseRecoverLossExpItemRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let (Some(p), Some(raw)) = (self.players.get(usize::from(slot)), payload.get(..2)) else {
            return;
        };
        if !p.m_bLoad {
            return;
        }
        let serial = u16::from_le_bytes([raw[0], raw[1]]);
        let ret = self.recover_loss_exp(slot, serial, gate_out).unwrap_or_else(|code| code);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(7, 27, vec![ret as u8]),
        });
    }

    fn recover_loss_exp(
        &mut self,
        slot: u16,
        serial: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<i8, i8> {
        let idx = usize::from(slot);
        let p = &self.players[idx];
        let checks = [
            (p.m_dLossExp == 0.0, -1),
            (!p.m_bMapIn, -2),
            (!p.m_bLive, -3),
            (p.m_byStandType == 1, -4),
            (p.m_bSiegeMode, -5),
            (p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP), -7),
        ];
        if let Some((_, code)) = checks.iter().find(|(failed, _)| *failed) {
            return Err(*code);
        }
        let item = p.m_dbInven.GetPtrFromSerial(serial).ok_or(-6)?;
        if item.m_byTableCode != 30 {
            return Err(-6);
        }
        let row = self
            .data_tables
            .as_deref()
            .and_then(|t| t.recovery_row(item.m_wItemIndex))
            .ok_or(-6)?;
        let level = i32::from(p.m_byLevel);
        let too_high = row.m_nUpLevelLim != -1 && level > row.m_nUpLevelLim;
        if item.m_bLock || level < row.m_nLevelLim || too_high {
            return Err(-9);
        }
        let (storage, loss) = (item.m_byStorageIndex, p.m_dLossExp);
        let span = (row.m_nMaxRecoveryPro - row.m_nMinRecoveryPro + 1).max(1) as u32;
        let percent = row.m_nMinRecoveryPro + self.m_CombatRng.next_range_u32(span) as i32;
        let exp = loss * f64::from(percent) / 100.0;
        if exp <= 0.0 {
            return Err(-10);
        }
        self.alter_exp(slot, exp, ExpSource::Recovery, gate_out);
        let p = &mut self.players[idx];
        p.m_dLossExp = 0.0;
        p.Emb_AlterDurPoint(STORAGE_POS_INVEN, storage, -1);
        Ok(percent.clamp(0, 127) as i8)
    }

    fn send_class_result(slot: u16, sub: u8, body: Vec<u8>, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(11, sub, body) });
    }

    /// Native: `CPlayer::pc_CanSelectClassRequest` (`.c:79107`, `[11, 28]` -> `[11, 29]`).
    pub fn pc_CanSelectClassRequest(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(p) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return;
        };
        let promotions = p.promotions();
        let ret = if !p.class_level_reached(self.data_tables.as_deref()) {
            1
        } else if promotions > 1 {
            3
        } else {
            0
        };
        // Set when the character had this grade before, against the name of the field.
        let real = promotions < usize::from(p.m_byLastClassGrade);
        Self::send_class_result(slot, 29, vec![ret, u8::from(real)], gate_out);
    }

    /// Native: `CPlayer::pc_SelectClassRequest` (`.c:78110`, `[11, 6]` -> `[11, 7]`).
    pub fn pc_SelectClassRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let (Some(p), Some(raw)) = (self.players.get(usize::from(slot)), payload.get(..3)) else {
            return;
        };
        if !p.m_bLoad {
            return;
        }
        let class = u16::from_le_bytes([raw[0], raw[1]]);
        let ret = self.select_class(slot, class, raw[2], gate_out).err().unwrap_or(0);
        Self::send_class_result(slot, 7, vec![ret], gate_out);
        if ret == 0 {
            let p = &self.players[usize::from(slot)];
            let mut body = p.m_dwAvatorSerial.to_le_bytes().to_vec();
            body.extend(class.to_le_bytes());
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.gather_entity_aoi(p.m_wMapIndex, p.m_fCurPos, Some(slot)),
                except_slot: None,
                frame: RfFrame::new(17, 8, body),
            });
        }
    }

    fn select_class(
        &mut self,
        slot: u16,
        class: u16,
        reward: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let idx = usize::from(slot);
        let tables = self.data_tables.clone().ok_or(2u8)?;
        let p = &self.players[idx];
        if !p.class_level_reached(Some(&tables)) {
            return Err(1);
        }
        let row = tables.class_row(class).ok_or(2u8)?;
        let code = tables
            .m_tblClass
            .GetRecord(usize::from(class))
            .and_then(zs_data::_base_fld::from_row_prefix)
            .map(|b| b.m_strCode)
            .ok_or(2u8)?;
        let branches = tables.class_branches(p.m_wClassRecordIndex);
        let own = branches.iter().take_while(|b| !b.starts_with("-1")).any(|b| *b == code);
        if !own {
            return Err(2);
        }
        let promotions = p.promotions();
        if promotions >= p.m_wClassHistory.len() {
            return Err(3);
        }
        // Rewards are only given the first time a character gets this far.
        let real = promotions + 1 > usize::from(p.m_byLastClassGrade);
        let items = tables.class_reward_items(class);
        if real {
            let free = p.m_dbInven.GetNumEmptyCon(p.active_inven_capacity());
            let needed = if reward == u8::MAX {
                if row.m_bSelectRewardItem != 0 {
                    return Err(4);
                }
                items.iter().filter(|(c, _)| !c.starts_with("-1")).count()
            } else {
                let picked = items.get(usize::from(reward)).filter(|(c, _)| !c.starts_with('0'));
                if row.m_bSelectRewardItem == 0 || picked.is_none() {
                    return Err(4);
                }
                1
            };
            if free < needed {
                return Err(5);
            }
        }

        let p = &mut self.players[idx];
        p.m_wClassHistory[promotions] = p.m_wClassRecordIndex;
        p.m_wClassRecordIndex = class;
        p.m_szClassCode = code.clone();
        p.recalc_max_vitals(Some(&tables));
        if real {
            p.m_byLastClassGrade = (promotions + 1) as u8;
        }
        // Who played too long gets nothing for it (`.c:78258`).
        if real && !self.played_too_long(slot) {
            self.reward_class_mastery(slot, class, gate_out);
            for (i, (code, amount)) in items.iter().enumerate() {
                if (reward == u8::MAX || usize::from(reward) == i) && !code.starts_with("-1") {
                    self.reward_class_item(slot, code, *amount, gate_out);
                }
            }
        }
        self.refresh_vitals_after_equip_change(slot, gate_out);
        if real {
            self.quest_event(slot, zs_data::quest_tables::EVENT_PROMOTE, &code, gate_out);
        }
        Ok(())
    }

    /// Native: `RewardChangeClassMastery` (`.c:78293`).
    fn reward_class_mastery(
        &mut self,
        slot: u16,
        class: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(tables) = self.data_tables.clone() else {
            return;
        };
        let Some(row) = tables.class_row(class) else {
            return;
        };
        let b = &row.m_nBnsMastery;
        let single = [(MASTERY_SPECIAL, 0, b[2]), (MASTERY_DEFENCE, 0, b[3]), (MASTERY_SHIELD, 0, b[4])];
        let list = (0..2)
            .map(|i| (MASTERY_WEAPON, i, b[i]))
            .chain(single)
            .chain((0..3).map(|i| (MASTERY_MAKE, i, b[5 + i])))
            .chain((0..24).map(|i| (MASTERY_FORCE, i, b[16 + i])));
        for (kind, index, amount) in list {
            self.alter_stat(slot, kind, index, amount, StatReason::Reward, gate_out);
        }
        for mastery in 0..8usize {
            let bonus = b[8 + mastery];
            let skills: Vec<usize> = (0..48u16)
                .filter(|&i| {
                    tables.sf_use_row(0, i).is_some_and(|r| r.m_nMastIndex == mastery as i32)
                })
                .map(usize::from)
                .collect();
            if bonus <= 0 || skills.is_empty() {
                continue;
            }
            let cum: Vec<u32> = skills
                .iter()
                .map(|s| self.players[usize::from(slot)].m_StatCum[STAT_SKILL + s])
                .collect();
            let total: f32 = cum.iter().map(|c| *c as f32).sum();
            for (skill, cum) in skills.iter().zip(&cum) {
                let gain = if total > 0.0 {
                    if *cum == 0 {
                        continue;
                    }
                    (*cum as f32 / total * bonus as f32 + 1.0) as i32
                } else {
                    (bonus as u32).div_ceil(skills.len() as u32) as i32
                };
                self.alter_stat(slot, MASTERY_SKILL, *skill, gain, StatReason::Reward, gate_out);
            }
        }
    }

    /// Native: `RewardChangeClassRewardItem` (`.c:78500`) and `[11, 9]` (`.c:106175`).
    pub(crate) fn reward_class_item(
        &mut self,
        slot: u16,
        code: &str,
        amount: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some((table, index)) =
            self.data_tables.as_deref().and_then(|t| t.resolve_item_code(code))
        else {
            tracing::warn!(code, "class reward item is not in the item tables");
            return;
        };
        // The original gives no unit keys here.
        if table == 19 {
            return;
        }
        let sockets = self
            .data_tables
            .as_deref()
            .and_then(|t| t.get_item_proto(table, index))
            .map_or(0, |proto| proto.max_upgrade_sockets);
        let item = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_dwDur: if IsOverLapItem(table) { amount.max(1) } else { amount.max(0) } as u64,
            m_dwLv: crate::inventory::new_item_lv(
                self.data_tables.as_deref(),
                table,
                index,
                sockets,
            ),
            m_wSerial: INVALID_ITEM_SERIAL,
            ..Default::default()
        };
        let p = &mut self.players[usize::from(slot)];
        let Some(at) = p.Emb_AddInven(item) else {
            tracing::warn!(slot, code, "no bag space for a class reward");
            return;
        };
        let item = &p.m_dbInven.m_pStorageList[usize::from(at)];
        let mut body = vec![item.m_byTableCode];
        body.extend(item.m_wItemIndex.to_le_bytes());
        body.extend(item.m_dwDur.to_le_bytes());
        body.extend(item.m_dwLv.to_le_bytes());
        body.extend(item.m_wSerial.to_le_bytes());
        body.extend([0, item.m_byCsMethod]);
        body.extend(item.m_dwT.to_le_bytes());
        Self::send_class_result(slot, 9, body, gate_out);
    }

    fn class_reset_cost(p: &CPlayer) -> u32 {
        let last = CLASS_RESET_COST.len() - 1;
        CLASS_RESET_COST[(p.m_dwClassInitCnt as usize).min(last)]
    }

    /// Native: `[11, 26]` -> `[11, 27]`, 4 bytes: the price in gold.
    pub fn pc_InitClassCostRequest(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        if let Some(p) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) {
            let cost = Self::class_reset_cost(p).to_le_bytes().to_vec();
            Self::send_class_result(slot, 27, cost, gate_out);
        }
    }

    /// Native: `InitClassRequest` (`.c:196960`, `[11, 24]` -> `[11, 25]`).
    pub fn pc_InitClassRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let cost = Self::class_reset_cost(&self.players[idx]);
        let ret = self.init_class(slot, cost, gate_out).err().unwrap_or(0);
        Self::send_class_result(slot, 25, vec![ret], gate_out);
    }

    /// `RFEvent_ClassRefine::CanDoEvent` (`.c:346151`): the free reset of an event. While the event
    /// runs the original compares the player with its own record of him and always refuses with 10
    /// (exe `0x140290F9F`), so it never gave a reset. `[CLASS REFINE EVENT]` is off in the shipped
    /// `WorldSystem.ini`, which is code 6.
    pub(crate) fn class_refine_event(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        const NO_EVENT: u8 = 6;
        if self.players[usize::from(slot)].m_bLoad {
            Self::send_class_result(slot, 25, vec![NO_EVENT], gate_out);
        }
    }

    pub(crate) fn init_class(
        &mut self,
        slot: u16,
        cost: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let idx = usize::from(slot);
        let p = &self.players[idx];
        if p.m_dwGold < cost {
            return Err(3);
        }
        // Counted even when the reset fails (`.c:79092`), so the next one costs more.
        self.players[idx].m_dwClassInitCnt = p.m_dwClassInitCnt.saturating_add(1);
        let p = &self.players[idx];
        let base = p.m_wClassHistory[0];
        if base == u16::MAX {
            return Err(2);
        }
        if p.is_riding() || self.parking_units.get(idx).is_some_and(|u| u.m_bLive) {
            return Err(4);
        }
        if self.has_animus(slot) {
            return Err(5);
        }
        let code = self
            .data_tables
            .as_deref()
            .and_then(|t| t.m_tblClass.GetRecord(usize::from(base)))
            .and_then(zs_data::_base_fld::from_row_prefix)
            .map(|b| b.m_strCode)
            .ok_or(1u8)?;
        let p = &mut self.players[idx];
        p.m_dwGold -= cost;
        p.m_wClassHistory = [u16::MAX; 3];
        p.m_wClassRecordIndex = base;
        p.m_szClassCode = code;
        p.recalc_max_vitals(self.data_tables.as_deref());
        self.reward_class_mastery(slot, base, gate_out);
        self.return_all_towers(slot, TOWER_DESTROY_RESET, gate_out);
        self.destroy_all_traps(slot, gate_out);
        self.remove_all_effects(slot, gate_out);
        self.refresh_vitals_after_equip_change(slot, gate_out);
        let frame = self.players[idx].SendMsg_AlterMoneyInform(0);
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        Ok(())
    }
}

impl CPlayer {
    /// How often the character was promoted since the last class reset.
    pub(crate) fn promotions(&self) -> usize {
        self.m_wClassHistory.iter().take_while(|c| **c != u16::MAX).count()
    }

    /// Native: `IsClassChangeableLv` (`.c:122676`).
    fn class_level_reached(&self, tables: Option<&zs_data::GameDataTables>) -> bool {
        tables
            .and_then(|t| t.class_row(self.m_wClassRecordIndex))
            .is_some_and(|row| i32::from(self.m_byLevel) >= row.m_nUpGradeLv)
    }
}

/// Native: `GetPartyExpDistributionRate` (`.c:57825`).
fn party_share_rate(level: i32, best: i32, second: i32) -> f32 {
    if best == 0 || second == 0 {
        return 0.0;
    }
    let gap = if level >= best { level - second } else { level - best };
    0.05 * gap as f32
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_higher_party_member_gets_more_and_a_lower_one_less() {
        assert_eq!(party_share_rate(50, 50, 48), 0.05 * 2.0);
        assert_eq!(party_share_rate(48, 50, 48), 0.05 * -2.0);
        assert_eq!(party_share_rate(50, 50, 0), 0.0);
    }

    #[test]
    fn class_resets_get_more_expensive() {
        let mut p = CPlayer::new(0);
        let mut cost = |n| {
            p.m_dwClassInitCnt = n;
            CMainThread::class_reset_cost(&p)
        };
        assert_eq!((cost(0), cost(2), cost(9)), (1_000, 100_000, 1_000_000));
    }
}
