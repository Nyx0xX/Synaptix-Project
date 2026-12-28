//! PvP points and PvP cash: `CPlayer::CalcPvP` and `CalPvpTempCash` (`.c:56820-57071`),
//! `CPvpPointLimiter` (`.c:132706`), `CPvpCashPoint` (`.c:446754`) and `CPvpOrderView`
//! (`.c:447757`).
//!
//! A kill moves "temporary cash" between the two players. It becomes real PvP cash at the first
//! login of the next day.

use zs_db::{current_unix_u32, PersistedPvpDay};
use zs_protocol::chipwar_wire::race_battle_point_inform;
use zs_protocol::frame::RfFrame;

use crate::battle::Unit;
use crate::clock::LocalTime;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `PVP_MONEY_ALTER_TYPE`.
pub(crate) const CASH_REWARD: u8 = 1;
pub(crate) const CASH_QUEST: u8 = 4;

const MAX_CASH: f64 = 999_999.0;
/// A player loses at most this part of the points per day (`.c:132915`).
const DAILY_LOSS: f64 = 3.0 / 100.0;
const MAX_KILLERS: usize = 10;
/// Three minutes without a fight end the PvP state (`.c:448011`).
const PVP_STATE_MS: u64 = 180_000;

const ERR_KILLED_BEFORE: u8 = 3;
const ERR_KILLED_THIS_ONE_BEFORE: u8 = 4;
const ERR_NOT_A_PVP_MAP: u8 = 9;

/// What the limiter, the order view and the cash rules remember of one day.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct PvpDay {
    pub m_iDay: i32,
    pub m_dLimitPoint: f64,
    pub m_dUsePoint: f64,
    pub m_nKill: u32,
    pub m_nDeath: u32,
    pub m_dTodayPoint: f64,
    pub m_dTempCash: f64,
    /// The last ten players who killed this one; they get nothing for the next kill.
    pub m_Killers: Vec<u32>,
    pub m_bRaceWarRecvr: bool,
    /// Points of the last change, told with the kill message.
    last_change: f64,
    /// Time of the last hit given and taken.
    fights: [Option<u64>; 2],
}

fn frame(minor: u8, body: Vec<u8>) -> RfFrame {
    RfFrame::new(13, minor, body)
}

impl CPlayer {
    /// A new day: the temporary cash becomes real (`.c:447795`), the limit is set anew. The list of
    /// killers stays; the original only clears it at a race war (`.c:283658`).
    pub(crate) fn pvp_login(&mut self, saved: Option<&PersistedPvpDay>) {
        let today = LocalTime::at(current_unix_u32()).day_number;
        let old = saved.cloned().unwrap_or_default();
        let mut day = PvpDay {
            m_iDay: old.day,
            m_dLimitPoint: old.limit,
            m_dUsePoint: old.used,
            m_nKill: old.kills,
            m_nDeath: old.deaths,
            m_dTodayPoint: old.today_point,
            m_dTempCash: old.temp_cash,
            m_Killers: old.killers,
            m_bRaceWarRecvr: old.war_reward,
            ..PvpDay::default()
        };
        if day.m_iDay != today {
            self.m_dPvpCash = (self.m_dPvpCash + day.m_dTempCash).clamp(-MAX_CASH, MAX_CASH);
            day = PvpDay {
                m_iDay: today,
                m_dLimitPoint: self.m_dPvpPoint * DAILY_LOSS,
                m_Killers: day.m_Killers,
                ..PvpDay::default()
            };
        }
        self.m_PvpDay = day;
    }

    pub(crate) fn pvp_day_for_db(&self) -> PersistedPvpDay {
        let d = &self.m_PvpDay;
        PersistedPvpDay {
            day: d.m_iDay,
            limit: d.m_dLimitPoint,
            used: d.m_dUsePoint,
            kills: d.m_nKill,
            deaths: d.m_nDeath,
            today_point: d.m_dTodayPoint,
            temp_cash: d.m_dTempCash,
            killers: d.m_Killers.clone(),
            war_reward: d.m_bRaceWarRecvr,
        }
    }

    /// `[13, 124]`.
    fn order_view(&self) -> RfFrame {
        let d = &self.m_PvpDay;
        let mut body = d.m_nKill.to_le_bytes().to_vec();
        body.extend(d.m_nDeath.to_le_bytes());
        body.extend(d.m_dTodayPoint.to_le_bytes());
        body.extend(self.m_dPvpPoint.to_le_bytes());
        frame(124, body)
    }

    /// Points this player can still lose today (`TakePvpPoint`, `.c:132783`).
    fn take_pvp_point(&mut self, wanted: f64) -> f64 {
        let d = &mut self.m_PvpDay;
        let taken = wanted.min((d.m_dLimitPoint - d.m_dUsePoint).max(0.0));
        d.m_dUsePoint += taken;
        taken
    }
}

impl CMainThread {
    fn pvp_send(slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(Self::frame_for_slot(slot, frame));
    }

    pub(crate) fn send_order_view(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        Self::pvp_send(slot, self.players[usize::from(slot)].order_view(), out);
    }

    /// Native: `CPlayer::AlterPvPPoint` (`.c:55880` area): never below 0, `[11, 10]` with the total
    /// and `[13, 124]`.
    /// `IsOverOneDay` (`.c:50909`): a month or more away costs a fifth of the PvP points.
    pub(crate) fn long_absence(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let (last, points) = (p.m_dwLastConnUnix, p.m_dPvpPoint);
        let now = zs_db::current_unix_u32();
        if last == 0 || points <= 0.0 || !LocalTime::month_apart(last, now) {
            return;
        }
        let lost = points * 0.2;
        self.alter_pvp_point(slot, -lost, out);
        let frame = race_battle_point_inform(1, lost as i32);
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    pub(crate) fn alter_pvp_point(&mut self, slot: u16, add: f64, out: &mut Vec<ClientGateCommand>) {
        let add = if add > 0.0 { add * self.play_time_rate(slot) } else { add };
        let p = &mut self.players[usize::from(slot)];
        let new = (p.m_dPvpPoint + add).max(0.0);
        if new == p.m_dPvpPoint {
            return;
        }
        self.note_war_point_leak(slot, add);
        let p = &mut self.players[usize::from(slot)];
        p.m_dPvpPoint = new;
        p.m_PvpDay.last_change = add;
        p.m_PvpDay.m_dTodayPoint += add;
        let guild = p.m_dwGuildSerial;
        Self::pvp_send(slot, RfFrame::new(11, 10, new.to_le_bytes().to_vec()), out);
        self.send_order_view(slot, out);
        // Every change counts for the week of the guild (`.c:182070-182092`).
        if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&guild) {
            g.m_dWeeklyPoint += add;
            *self.m_Settlement.week_kills.entry(guild).or_default() += add;
        }
    }

    /// Native: `CPlayer::AlterPvPCashBag` (`.c:58720`): level 40 and a first class change are
    /// needed. `[11, 11]`.
    pub(crate) fn alter_pvp_cash(
        &mut self,
        slot: u16,
        add: f64,
        reason: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let new = (p.m_dPvpCash + add).clamp(-MAX_CASH, MAX_CASH);
        if p.m_byLevel < 40 || p.promotions() == 0 || new == p.m_dPvpCash {
            return;
        }
        p.m_dPvpCash = new;
        let mut body = new.to_le_bytes().to_vec();
        body.push(reason);
        Self::pvp_send(slot, RfFrame::new(11, 11, body), out);
        if add > 0.0 {
            self.count_for_war(slot, add, 0, out);
        }
    }

    /// `[11, 15]`.
    fn alter_temp_cash(&mut self, slot: u16, add: f64, out: &mut Vec<ClientGateCommand>) {
        let add = if add > 0.0 { add * self.play_time_rate(slot) } else { add };
        let d = &mut self.players[usize::from(slot)].m_PvpDay;
        d.m_dTempCash = (d.m_dTempCash + add).clamp(-MAX_CASH, MAX_CASH);
        Self::pvp_send(slot, RfFrame::new(11, 15, d.m_dTempCash.to_le_bytes().to_vec()), out);
    }

    /// A player died at the hands of `killer`: the player itself or the master of an animus, a tower
    /// or a trap (`Corpse`, `.c:52020-52120`, then `RecvKillMessage`, `.c:53353`).
    pub(crate) fn player_killed_by(
        &mut self,
        dier: u16,
        killer: &Unit,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(slot) = killer.owner.filter(|k| *k != dier) else { return };
        let (idx, dead) = (usize::from(slot), usize::from(dier));
        if !self.players[idx].m_bLoad {
            return;
        }
        let race = self.players[dead].race_index();
        let code = race.to_string();
        if !self.quest_event(slot, zs_data::quest_tables::EVENT_KILL_OTHER_RACE, &code, out) {
            self.quest_act(slot, crate::quest::ACT_KILL_PLAYER, &code, 1, false, out);
        }
        self.calc_pvp(slot, dier, out);
        self.calc_pvp_temp_cash(slot, dier, out);
        self.count_for_war(slot, 0.0, 1, out);

        let (killer, dead_serial) =
            (self.players[idx].m_dwAvatorSerial, self.players[dead].m_dwAvatorSerial);
        self.players[idx].m_PvpDay.m_nKill += 1;
        self.players[dead].m_PvpDay.m_nDeath += 1;
        for (slot, other, won) in [(slot, dead_serial, true), (dier, killer, false)] {
            self.send_order_view(slot, out);
            let change = &mut self.players[usize::from(slot)].m_PvpDay.last_change;
            if (*change > 0.0) == won && *change != 0.0 {
                let mut body = other.to_le_bytes().to_vec();
                body.extend(std::mem::take(change).to_le_bytes());
                Self::pvp_send(slot, frame(126, body), out);
            }
        }
    }

    /// Native: `CPlayer::CalcPvP` (`.c:56909`).
    fn calc_pvp(&mut self, slot: u16, dier: u16, out: &mut Vec<ClientGateCommand>) {
        let (me, him) = (&self.players[usize::from(slot)], &self.players[usize::from(dier)]);
        let same_race = me.race_index() == him.race_index();
        if same_race && (self.is_chaos(slot) || self.is_punished(dier, 1)) {
            return;
        }
        let in_battle = him.m_bInGuildBattle;
        let degree = |s: u16| self.users[usize::from(s)].m_byUserDgr;
        let mut points = 1.0;
        if him.m_dPvpPoint > 0.0 && degree(slot) == degree(dier) {
            points = (him.m_dPvpPoint + 10_000.0) / (me.m_dPvpPoint + 10_000.0) * 500.0 + 0.5;
            points = points.clamp(1.0, 1.0e8).min(him.m_dPvpPoint);
            if self.at_own_stone_in_war(slot) {
                points *= 3.0;
            }
            if !in_battle {
                points = self.players[usize::from(dier)].take_pvp_point(points);
                if points <= 0.0 {
                    return;
                }
                self.alter_pvp_point(dier, -points, out);
            }
        }
        if in_battle {
            return;
        }
        points = (points * 0.5).max(1.0);
        let mut gains = vec![(slot, points)];
        if self.players[usize::from(slot)].m_wPartyIndex.is_some() && points != 1.0 {
            let members: Vec<u16> =
                self.party_in_circle(slot).into_iter().filter(|m| *m != slot).collect();
            if !members.is_empty() && members.len() as f64 <= points {
                let level = |m: &u16| f64::from(self.players[usize::from(*m)].m_byLevel);
                let total: f64 = members.iter().map(level).sum();
                gains = vec![(slot, points * 0.7)];
                gains.extend(members.iter().map(|m| (*m, points * 0.3 * level(m) / total)));
            }
        }
        for (member, gain) in gains {
            if gain >= 1.0 {
                self.alter_pvp_point(member, gain, out);
            }
        }
    }

    /// Native: `CPlayer::CalPvpTempCash` (`.c:56757`) with the checks of `CPvpCashPoint`.
    fn calc_pvp_temp_cash(&mut self, slot: u16, dier: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.clone() else { return };
        let rules = &tables.pvp_cash_ini;
        let (me, him) = (&self.players[usize::from(slot)], &self.players[usize::from(dier)]);
        if me.m_bInGuildBattle || him.m_bInGuildBattle {
            return;
        }
        let same_race = me.race_index() == him.race_index();
        let marked = |s: u16| self.is_chaos(s) || self.is_punished(s, 1);
        if same_race && (marked(slot) || marked(dier)) {
            return;
        }
        let gap = i32::from(him.m_byLevel) - i32::from(me.m_byLevel) + 30;
        let class = i32::from(rules.class_value(&me.m_szClassCode));
        let cash = f64::from((class * gap).max(0));
        let old_temp = him.m_PvpDay.m_dTempCash;
        let (most, least) = (rules.most(me.m_byLevel, self.in_pc_room(slot)), -rules.most(him.m_byLevel, false));
        let pvp_map = self
            .maps
            .get(usize::from(me.m_wMapIndex))
            .is_some_and(|m| m.m_pMapSet.m_nRacePvpUsable[usize::from(me.race_index())] != 0);
        let killed_before = him.m_PvpDay.m_Killers.contains(&me.m_dwAvatorSerial);
        let error = |code: u8| RfFrame::new(59, 5, vec![code]);
        if !pvp_map {
            Self::pvp_send(dier, error(ERR_NOT_A_PVP_MAP), out);
            Self::pvp_send(slot, error(ERR_NOT_A_PVP_MAP), out);
            return;
        }
        if killed_before {
            Self::pvp_send(dier, error(ERR_KILLED_BEFORE), out);
            Self::pvp_send(slot, error(ERR_KILLED_THIS_ONE_BEFORE), out);
            return;
        }
        if same_race || cash == 0.0 {
            return;
        }
        let (my_temp, his_cash, serial) =
            (me.m_PvpDay.m_dTempCash, him.m_dPvpCash, me.m_dwAvatorSerial);
        let loses = my_temp < most;
        if loses {
            self.alter_temp_cash(dier, (-cash).max(least - old_temp), out);
        }
        let wins = loses && least < old_temp && 10.0 * least <= his_cash;
        if wins {
            let room = f64::from(self.room_rate(slot, |r| r.PremiumPvpPointRate, 1.0));
            self.alter_temp_cash(slot, (cash * room).min(most - my_temp), out);
        }
        if loses {
            let killers = &mut self.players[usize::from(dier)].m_PvpDay.m_Killers;
            if killers.len() >= MAX_KILLERS {
                killers.remove(0);
            }
            killers.push(serial);
        }
    }

    /// Somebody hit another player: both are in the PvP state for three minutes.
    pub(crate) fn note_pvp_hit(&mut self, attacker: u16, victim: u16) {
        if self.is_chaos(attacker) {
            return;
        }
        let now = self.now_ms();
        self.players[usize::from(attacker)].m_PvpDay.fights[0] = Some(now);
        self.players[usize::from(victim)].m_PvpDay.fights[1] = Some(now);
    }

    /// `[13, 125]` when a PvP state ends (`CPvpOrderView::Loop`, `.c:448004`).
    pub(crate) fn tick_pvp_state(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for p in self.players.iter_mut().filter(|p| p.m_bLoad) {
            let slot = p.m_wSlotIndex;
            for fight in &mut p.m_PvpDay.fights {
                if fight.is_some_and(|t| t + PVP_STATE_MS <= now) {
                    *fight = None;
                    Self::pvp_send(slot, frame(125, vec![0]), out);
                }
            }
        }
    }

    /// `[12, 19]` -> `[12, 20]`: what each talic gives back (`.c:447087`).
    pub(crate) fn pc_TalikRecoverList(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.as_deref() else { return };
        let talics = &tables.pvp_cash_ini.talics;
        let mut body = vec![talics.len().min(14) as u8];
        for i in 0..14 {
            body.extend(talics.get(i).map_or(0, |t| t.1).to_le_bytes());
        }
        Self::pvp_send(slot, RfFrame::new(12, 20, body), out);
    }

    /// `[12, 21]` -> `[12, 22]`: talics pay back a negative cash bag (`.c:115001`).
    pub(crate) fn pc_PvpCashRecover(
        &mut self,
        slot: u16,
        serial: u16,
        count: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        let Some(tables) = self.data_tables.clone().filter(|_| p.is_free_to_act()) else { return };
        let item = p.m_dbInven.GetPtrFromSerial(serial).filter(|i| {
            i.m_byTableCode == 18 && i.m_dwDur >= u64::from(count) && !i.m_bLock
        });
        let talic = item.and_then(|i| {
            let code = tables.item_code(18, i.m_wItemIndex)?;
            let talics = &tables.pvp_cash_ini.talics;
            Some((i.m_byStorageIndex, talics.iter().find(|t| t.0 == code)?.1))
        });
        let (code, points) = match talic {
            None => (1, 0),
            Some((_, points)) if p.m_dPvpCash >= 0.0 => (2, points),
            Some((_, points)) => (0, points),
        };
        let mut body = vec![code];
        body.extend(points.to_le_bytes());
        Self::pvp_send(slot, RfFrame::new(12, 22, body), out);
        let Some((at, _)) = talic.filter(|_| code == 0 && points > 0) else { return };
        let debt = -p.m_dPvpCash;
        let needed = (debt / f64::from(points)).ceil().min(f64::from(count));
        // Below level 40 nothing would be paid back.
        let before = p.m_dPvpCash;
        let gain = (needed * f64::from(points)).min(debt);
        self.alter_pvp_cash(slot, gain, CASH_REWARD, out);
        if self.players[usize::from(slot)].m_dPvpCash != before {
            self.spend_from_bag(slot, at, needed as u32, out);
        }
    }
}
