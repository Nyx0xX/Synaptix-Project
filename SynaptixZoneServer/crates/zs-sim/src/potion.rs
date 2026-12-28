//! Potions (`CPlayer::pc_UsePotionItem`, `.c:87091`; `CPotionMgr`, `.c:403599-404980`;
//! `CExtPotionBuf`, `.c:404980-405165`). What a potion does stands in `PotionItemEffect.dat`.
//!
//! Kinds without a function in the original (58-64, 76) are refused there as well (code 25).

#![allow(non_snake_case)]

use zs_data::native_rows::{PotionEffectRow, PotionRow};
use zs_data::GameDataTables;
use zs_db::current_unix_u32;
use zs_protocol::frame::RfFrame;
use zs_protocol::item_wire::{_use_potion_request_clzo, _use_potion_result_zocl, _STORAGE_POS_INDIV};

use crate::battle::{dist_3d, OBJ_ID_PLAYER};
use crate::combat::SF_CONT_CODE_DAMAGE;
use crate::effect_param::{have, plus, potion_params, rate, ContParam};
use crate::growth::ExpSource;
use crate::inventory::STORAGE_POS_INVEN;
use crate::recall::RecallKind;
use crate::{CMainThread, CPlayer, ClientGateCommand};

pub const POTION_TABLE: u8 = 13;
/// `m_dwNextUseTime`: waiting times by `m_nDelayType`.
pub const DELAY_TYPES: usize = 38;
/// `UseBuffPotion`: two potion effects at a time for 30 days.
const EXT_BUF_SEC: u32 = 2_592_000;
/// Row of the "stone" effect after a recall potion (`0x1B8`).
const MOVE_STONE_EFFECT: u16 = 440;

const DELAY_CHAOS_END: i32 = 9;
const DELAY_AFTER_NUCLEAR: i32 = 14;
const DELAY_GAUGE_12: i32 = 12;
const DELAY_NO_RUNNER: i32 = 35;

/// `m_nTempEffectType` of potions.
mod kind {
    pub const RECALL: i32 = 48;
    pub const TELEPORT: i32 = 49;
    pub const RECALL_STONE: i32 = 70;
    pub const TELEPORT_STONE: i32 = 71;
}

mod code {
    pub const NO_ITEM: u8 = 2;
    pub const NOT_POTION: u8 = 3;
    pub const DEAD: u8 = 6;
    pub const RIDING: u8 = 7;
    pub const WAIT: u8 = 9;
    pub const LOCKED: u8 = 11;
    pub const GRAVITY_STONE: u8 = 14;
    pub const STILL_CHAOS: u8 = 17;
    pub const CLASS_RESET: u8 = 18;
    pub const TARGET: u8 = 19;
    pub const TOO_FAR: u8 = 20;
    pub const FULL: u8 = 21;
    pub const NO_AFTER_EFFECT: u8 = 23;
    pub const FAILED: u8 = 25;
    pub const ONLY_BATTLE: u8 = 27;
    pub const ONLY_PEACE: u8 = 28;
    pub const NOT_DEAD: u8 = 29;
    pub const HAS_EXT_BUF: u8 = 30;
    pub const STRONGER_RUNS: u8 = 31;
    pub const NO_RACE_BUFF: u8 = 35;
    pub const RACE_BUFF_TOO_HIGH: u8 = 36;
    pub const MAP: u8 = 37;
    pub const RUNNER: u8 = 45;
    pub const NOTHING_TO_HEAL: u8 = 46;
    pub const NOTHING_TO_CURE: u8 = 47;
}

/// `_ContPotionData`: a running potion effect.
#[derive(Debug, Clone, PartialEq)]
pub struct ContPotion {
    pub m_wIndex: u16,
    pub m_dwStartSec: u32,
    pub m_wDurSec: u32,
    pub m_Params: Vec<ContParam>,
}

/// Waiting times go on while the player is away, so they count in real time.
pub(crate) fn unix_ms() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_millis() as u64)
}

/// Same kind of effect (`m_nEffLimType`, `m_nEffLimType2`), in the order of the original.
fn same_limit(old: &PotionEffectRow, new: &PotionEffectRow) -> bool {
    let (a, a2) = (old.m_nEffLimType, old.m_nEffLimType2);
    let (b, b2) = (new.m_nEffLimType, new.m_nEffLimType2);
    (a != -1 && (a == b || a == b2)) || (a2 != -1 && a != b && a != b2 && (a2 == b || a2 == b2))
}

impl PotionUse<'_> {
    fn is_recall_or_teleport(&self) -> bool {
        use kind::{RECALL, RECALL_STONE, TELEPORT, TELEPORT_STONE};
        matches!(self.effect.m_nTempEffectType, RECALL | TELEPORT | RECALL_STONE | TELEPORT_STONE)
    }
}

struct PotionUse<'a> {
    tables: &'a GameDataTables,
    index: u16,
    potion: &'a PotionRow,
    effect: &'a PotionEffectRow,
}

impl CMainThread {
    /// `[7, 7]` (`UsePotionRequest`, `.c:194320`).
    pub fn pc_UsePotionItem(
        &mut self,
        slot: u16,
        req: _use_potion_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || p.m_DTrade.m_bTrading || req.idDst.byID != OBJ_ID_PLAYER {
            return;
        }
        let dst = req.idDst.wIndex;
        if self.players.get(usize::from(dst)).is_some_and(|d| d.m_bMapIn) {
            self.use_potion(slot, dst, req.Item, out);
        }
    }

    pub(crate) fn use_potion(
        &mut self,
        slot: u16,
        dst: u16,
        item: _STORAGE_POS_INDIV,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else { return };
        if !self.players[idx].m_bMapIn || item.byStorageCode != STORAGE_POS_INVEN {
            return;
        }
        let result = self.try_potion(&tables, slot, dst, item.wItemSerial, out);
        let p = &mut self.players[idx];
        let mut byLeftNum = 0;
        if let Ok((at, delay_type, delay)) = result {
            let left = p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at, -1).map_or(0, |(_, left)| left);
            byLeftNum = left.min(255) as u8;
            if let Some(next) = p.m_dwNextUseTime.get_mut(delay_type) {
                *next = delay;
            }
        }
        let p = &self.players[idx];
        let short = |v: u32| v.min(u32::from(u16::MAX)) as u16;
        let frame = _use_potion_result_zocl {
            byErrCode: result.err().unwrap_or(0),
            wPotionSerial: item.wItemSerial,
            wHP: short(p.m_dwHP),
            wFP: short(p.m_dwFP),
            wSP: short(p.m_dwSP),
            byLeftNum,
        };
        out.push(ClientGateCommand::SendFrame { slot, frame: frame.encode() });
    }

    /// Place in the bag, waiting type and the time from which the type can be used again.
    pub(crate) fn try_potion(
        &mut self,
        tables: &GameDataTables,
        slot: u16,
        dst: u16,
        serial: u16,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(u8, usize, u64), u8> {
        let p = &self.players[usize::from(slot)];
        if p.is_riding() {
            return Err(code::RIDING);
        }
        let item = p.m_dbInven.GetPtrFromSerial(serial).ok_or(code::NO_ITEM)?;
        if item.m_byTableCode != POTION_TABLE {
            return Err(code::NOT_POTION);
        }
        if item.m_bLock {
            return Err(code::LOCKED);
        }
        let (at, index) = (item.m_byStorageIndex, item.m_wItemIndex);
        let potion = tables.potion_row(index).ok_or(code::FAILED)?;
        let effect_index = tables.potion_effect_index(&potion.m_strEffCode).ok_or(code::FAILED)?;
        let effect = tables.potion_effect_row(effect_index).ok_or(code::FAILED)?;
        if potion.m_nUsePCCash != 0 {
            return Err(code::FAILED);
        }
        if potion.m_nUseState != 3 && !p.m_bLive {
            return Err(code::DEAD);
        }
        let level = i32::from(p.m_byLevel);
        if level < potion.m_nLevelLim || potion.m_nUpLevelLim != -1 && level > potion.m_nUpLevelLim {
            return Err(code::FAILED);
        }
        let usage = PotionUse { tables, index, potion: &potion, effect: &effect };
        let dst = self.pre_check_potion(slot, dst, &usage)?;
        self.apply_to_area(slot, dst, &usage, out)?;
        let delay = unix_ms() + potion.m_fActDelay.max(0.0) as u64;
        Ok((at, usize::try_from(potion.m_nDelayType).unwrap_or(usize::MAX), delay))
    }

    /// `PreCheckPotion` (`.c:403764`): who gets the potion, or the reason why it does not work.
    fn pre_check_potion(&self, slot: u16, dst: u16, u: &PotionUse) -> Result<u16, u8> {
        let (potion, effect) = (u.potion, u.effect);
        let p = &self.players[usize::from(slot)];
        let (now, temp) = (self.now_ms(), effect.m_nTempEffectType);
        let ready = usize::try_from(potion.m_nDelayType)
            .ok()
            .and_then(|t| p.m_dwNextUseTime.get(t))
            .is_some_and(|next| *next <= unix_ms());
        if p.m_EP.have(have::STATE_45) == 0.0 && !ready {
            return Err(code::WAIT);
        }
        let (Some(me), Some(target)) =
            (self.player_unit(slot, true), self.player_unit(dst, true))
        else {
            return Err(code::FAILED);
        };
        let flag = |at: usize| effect.m_strActableDst.as_bytes().get(at) == Some(&b'1');
        let friendly = self.side_of(&me, &target) == Some(true);
        let enemy = self.side_of(&target, &me).is_some() && !friendly
            || self.side_of(&me, &target) == Some(true);
        let same_side = me.race == target.race && p.m_bInGuildBattle == target_in_battle(self, dst);
        let allowed = if slot == dst {
            flag(0)
        } else {
            flag(1) && same_side || flag(2) && enemy
        };
        let dst = match (allowed, flag(0)) {
            (true, _) => dst,
            (false, true) => slot,
            (false, false) => return Err(code::TARGET),
        };
        let t = &self.players[usize::from(dst)];
        let moves = u.is_recall_or_teleport();
        if !moves && dst != slot && t.is_riding() {
            return Err(code::TARGET);
        }
        let mover = match temp {
            kind::RECALL | kind::RECALL_STONE => Some(t),
            kind::TELEPORT | kind::TELEPORT_STONE => Some(p),
            _ => None,
        };
        if mover.is_some_and(|m| m.m_bSiegeMode) {
            return Err(code::TARGET);
        }
        if potion.m_nUseRange >= 0
            && slot != dst
            && dist_3d(p.m_fCurPos, t.m_fCurPos) > potion.m_nUseRange as f32
        {
            return Err(code::TOO_FAR);
        }
        let chaos_locked =
            t.m_ChaosUntil.is_some_and(|end| end.saturating_sub(t.m_dwChaosLen / 10) > now);
        if potion.m_nDelayType == DELAY_CHAOS_END && chaos_locked {
            return Err(code::STILL_CHAOS);
        }
        if potion.m_nDelayType == DELAY_AFTER_NUCLEAR && !self.has_after_effect(dst) {
            return Err(code::NO_AFTER_EFFECT);
        }
        if potion.m_nDelayType == DELAY_NO_RUNNER && self.is_war_runner(p) {
            return Err(code::RUNNER);
        }
        let battle_mode = p.m_byModeType == 1;
        if potion.m_nUseState == 1 && battle_mode {
            return Err(code::ONLY_PEACE);
        }
        if potion.m_nUseState == 2 && !battle_mode {
            return Err(code::ONLY_BATTLE);
        }
        if p.m_bInGuildBattle
            && p.m_bCarryingGravityStone
            && (effect.m_nContEffectType != -1 || temp != -1 && temp < 150 && temp != 37)
        {
            return Err(code::GRAVITY_STONE);
        }
        if potion.m_nUseState == 3 && p.m_bLive {
            return Err(code::NOT_DEAD);
        }
        if p.m_dwExtBufUntil > current_unix_u32() {
            if temp == 53 {
                return Err(code::HAS_EXT_BUF);
            }
            self.check_running_potions(p, u)?;
        }
        if matches!(temp, 55 | 56) {
            let level = self.race_buff_level(dst).ok_or(code::NO_RACE_BUFF)?;
            if (level + 1) as f32 > effect.m_fTempValue {
                return Err(code::RACE_BUFF_TOO_HIGH);
            }
        }
        if moves && !self.potion_map_ok(potion, t.m_wMapIndex)
            || !self.potion_map_ok(potion, p.m_wMapIndex)
        {
            return Err(code::MAP);
        }
        let full = (t.m_dwHP, t.m_dwFP, t.m_dwSP) == (t.m_dwMaxHP, t.m_dwMaxFP, t.m_dwMaxSP);
        if temp == 73 && full {
            return Err(code::NOTHING_TO_HEAL);
        }
        if temp == 74 && !t.m_SFCont[SF_CONT_CODE_DAMAGE].iter().any(|e| e.m_bExist) {
            return Err(code::NOTHING_TO_CURE);
        }
        Ok(dst)
    }

    /// With two places a weaker potion of the same kind does not replace a stronger one. The
    /// original reads the row of the running effect from the item table as well; both tables have
    /// the same order.
    fn check_running_potions(&self, p: &CPlayer, u: &PotionUse) -> Result<(), u8> {
        for run in p.m_ContPotion.iter().flatten() {
            let old = u.tables.potion_effect_row(run.m_wIndex);
            let old_item = u.tables.potion_row(run.m_wIndex);
            let (Some(old), Some(old_item)) = (old, old_item) else { continue };
            let weaker = u.potion.m_nPotionCheck < old_item.m_nPotionCheck;
            let same_item = run.m_wIndex == u.index;
            let limited = |k: i32| old.m_nEffLimType == k || old.m_nEffLimType2 == k;
            let special = u.tables.item_code(POTION_TABLE, u.index).as_deref() == Some("ipcsb26")
                && (limited(1) || limited(2));
            if same_item || special || weaker && same_limit(&old, u.effect) {
                return Err(code::STRONGER_RUNS);
            }
        }
        Ok(())
    }

    /// `CheckPotionUsableMap` (`.c:404867`).
    fn potion_map_ok(&self, potion: &PotionRow, map: u16) -> bool {
        let Some(map) = self.maps.get(usize::from(map)).map(|m| &m.m_pMapSet) else { return false };
        let listed = potion.m_nMapCode.contains(&map.m_nPotionLim);
        match potion.m_nPotionLim {
            0 => !listed,
            1 => listed,
            2 => map.m_nMapType != 1,
            3 => map.m_nMapType == 1,
            _ => true,
        }
    }

    /// `UsePotion` with `FindPotionEffectDst` (`.c:404093`). Only two potions of the data reach
    /// more than one player: area 1 is a circle around the target.
    fn apply_to_area(
        &mut self,
        slot: u16,
        dst: u16,
        u: &PotionUse,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let mut list = vec![dst];
        if let (1, Some(center)) = (u.potion.m_nEffArea, self.player_unit(dst, true)) {
            let me = self.player_unit(slot, true);
            let near = |s: &u16| {
                *s != dst
                    && self.player_unit(*s, false).is_some_and(|t| {
                        t.is_with(&center)
                            && dist_3d(t.pos, center.pos) <= u.potion.m_nEffAreaVal as f32
                            && me.as_ref().is_some_and(|me| me.race == t.race)
                    })
            };
            list.extend((0..self.players.len() as u16).filter(near).take(29));
        }
        for (i, &to) in list.iter().enumerate() {
            let done = self.apply_potion(slot, to, u, out);
            if done.is_err() && i == 0 {
                let class_reset = u.effect.m_nTempEffectType == 45;
                return Err(if class_reset {
                    code::CLASS_RESET
                } else if done == Err(code::TARGET) && u.potion.m_nDelayType == DELAY_GAUGE_12 {
                    code::FULL
                } else {
                    code::FAILED
                });
            }
            if done.is_ok() && (u.potion.m_strEffCode == "F0" || to != slot && !u.is_recall_or_teleport())
            {
                self.potion_result_other(slot, to, u.index, out);
            }
        }
        Ok(())
    }

    /// `[7, 108]` to a player who got the potion of somebody else. The performer has index and
    /// serial swapped, as in the original.
    fn potion_result_other(&self, from: u16, to: u16, index: u16, out: &mut Vec<ClientGateCommand>) {
        let (user, p) = (&self.players[usize::from(from)], &self.players[usize::from(to)]);
        let mut body = vec![0, OBJ_ID_PLAYER];
        body.extend((user.m_dwAvatorSerial as u16).to_le_bytes());
        body.extend(u32::from(from).to_le_bytes());
        body.push(OBJ_ID_PLAYER);
        body.extend(to.to_le_bytes());
        body.extend(p.m_dwAvatorSerial.to_le_bytes());
        body.extend(index.to_le_bytes());
        for v in [p.m_dwHP, p.m_dwFP, p.m_dwSP] {
            body.extend((v.min(u32::from(u16::MAX)) as u16).to_le_bytes());
        }
        out.push(ClientGateCommand::SendFrame { slot: to, frame: RfFrame::new(7, 108, body) });
    }

    /// `ApplyPotion` (`.c:404319`): the lasting and the instant part; one of them has to work.
    fn apply_potion(
        &mut self,
        slot: u16,
        to: u16,
        u: &PotionUse,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let usable = u.potion.m_strTargetEff == "-1"
            || u.tables.potion_target_ok(&u.potion.m_strTargetEff, &|code, index| {
                let ep = &self.players[usize::from(to)].m_EP;
                match code {
                    0 => ep.rate(index),
                    1 => ep.plus(index),
                    _ => f32::from(u8::from(ep.state(index))),
                }
            });
        if !usable {
            return Err(code::TARGET);
        }
        let lasting = u.effect.m_nContEffectType != -1;
        if lasting {
            self.start_potion_effect(slot, to, u, out);
        }
        let instant = u.effect.m_nTempEffectType;
        let worked = (0..150).contains(&instant)
            && self.instant_potion(slot, to, instant, u.effect, out);
        if lasting || worked {
            Ok(())
        } else {
            Err(code::FAILED)
        }
    }

    fn start_potion_effect(
        &mut self,
        slot: u16,
        to: u16,
        u: &PotionUse,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let now = current_unix_u32();
        let t = &self.players[usize::from(to)];
        // One place without the 30-day potion, else the one of the same kind, a free or the oldest.
        let place = if t.m_dwExtBufUntil <= now {
            1
        } else {
            let own = &self.players[usize::from(slot)].m_ContPotion;
            let same = own.iter().rposition(|run| {
                run.as_ref().is_some_and(|run| {
                    let old = u.tables.potion_effect_row(run.m_wIndex);
                    let item = u.tables.potion_row(run.m_wIndex);
                    old.is_some_and(|old| same_limit(&old, u.effect))
                        && item.is_some_and(|i| i.m_nPotionCheck <= u.potion.m_nPotionCheck)
                })
            });
            same.or_else(|| t.m_ContPotion.iter().rposition(Option::is_none)).unwrap_or_else(|| {
                let start = |i: usize| t.m_ContPotion[i].as_ref().map_or(0, |r| r.m_dwStartSec);
                usize::from(start(1) < start(0))
            })
        };
        // A single place still counts the older effect of the other one.
        let place = match &t.m_ContPotion {
            [Some(_), None] if t.m_dwExtBufUntil <= now => 0,
            _ => place,
        };
        let Some(index) = u.tables.potion_effect_index(&u.potion.m_strEffCode) else { return };
        self.end_potion_effect(to, place, out);
        self.players[usize::from(to)].m_ContPotion[place] = Some(ContPotion {
            m_wIndex: index,
            m_dwStartSec: now,
            m_wDurSec: u.effect.m_nContEffectSec.max(0) as u32,
            m_Params: potion_params(u.tables, index),
        });
        self.refresh_vitals_after_equip_change(to, out);
    }

    /// `RemovePotionContEffect` with `[7, 109]`.
    fn end_potion_effect(&mut self, slot: u16, place: usize, out: &mut Vec<ClientGateCommand>) {
        if let Some(run) = self.players[usize::from(slot)].m_ContPotion[place].take() {
            self.potion_effect_ended(slot, run.m_wIndex, out);
        }
    }

    fn potion_effect_ended(&mut self, slot: u16, index: u16, out: &mut Vec<ClientGateCommand>) {
        let frame = RfFrame::new(7, 109, index.to_le_bytes().to_vec());
        out.push(ClientGateCommand::SendFrame { slot, frame });
        self.refresh_vitals_after_equip_change(slot, out);
    }

    /// `UpdatePotionContEffect` and `CheckPotionTime`, every second.
    pub(crate) fn tick_potions(&mut self, midnight: bool, out: &mut Vec<ClientGateCommand>) {
        let now = current_unix_u32();
        for slot in 0..self.players.len() as u16 {
            let idx = usize::from(slot);
            if !self.players[idx].m_bMapIn {
                continue;
            }
            for place in 0..2 {
                let over = self.players[idx].m_ContPotion[place]
                    .as_ref()
                    .is_some_and(|r| now.saturating_sub(r.m_dwStartSec) >= r.m_wDurSec);
                if over {
                    self.end_potion_effect(slot, place, out);
                }
            }
            let p = &mut self.players[idx];
            if p.m_dwMoveStoneUntil.is_some_and(|t| now >= t) {
                p.m_dwMoveStoneUntil = None;
                self.potion_effect_ended(slot, MOVE_STONE_EFFECT, out);
            }
            let p = &mut self.players[idx];
            if p.m_ChaosUntil.is_some_and(|end| self.tick_count * self.cfg.tick_interval_ms.max(1) >= end) {
                p.m_ChaosUntil = None;
            }
            if p.m_dwExtBufUntil != 0 {
                if now >= p.m_dwExtBufUntil {
                    p.m_dwExtBufUntil = 0;
                    self.send_ext_buf_time(slot, out);
                    let start = |r: &Option<ContPotion>| r.as_ref().map(|r| r.m_dwStartSec);
                    let [a, b] = self.players[idx].m_ContPotion.each_ref().map(start);
                    if let (Some(a), Some(b)) = (a, b) {
                        self.end_potion_effect(slot, usize::from(b < a), out);
                    }
                } else if midnight {
                    self.send_ext_buf_time(slot, out);
                }
            }
            self.SenseState(slot, out);
        }
    }

    /// `[7, 110]`: how long two potions work at a time.
    fn send_ext_buf_time(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let until = self.players[usize::from(slot)].m_dwExtBufUntil;
        let left = until.saturating_sub(current_unix_u32()) / 60;
        let body = vec![
            u8::from(left > 0),
            (left / 1440) as u8,
            (left / 60 % 24) as u8,
            (left % 60) as u8,
        ];
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(7, 110, body) });
    }

    /// `[3, 60]` and, with the 30-day potion, `[7, 110]` at login (`.c:50183`, `.c:50877`).
    pub(crate) fn potion_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let now = unix_ms();
        let p = &self.players[usize::from(slot)];
        let mut body = (DELAY_TYPES as u32).to_le_bytes().to_vec();
        for next in &p.m_dwNextUseTime {
            body.extend((next.saturating_sub(now) as u32).to_le_bytes());
        }
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(3, 60, body) });
        if p.m_dwExtBufUntil > current_unix_u32() {
            self.send_ext_buf_time(slot, out);
        }
    }

    /// `g_TempEffectFunc` 27-76 as far as potions use them (`.c:31445`, `.c:166700-167650`).
    fn instant_potion(
        &mut self,
        slot: u16,
        to: u16,
        kind: i32,
        effect: &PotionEffectRow,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let (value, i) = (effect.m_fTempValue, usize::from(to));
        let own = slot == to;
        let now = self.now_ms();
        match kind {
            37..=39 => {
                let p = &mut self.players[i];
                let (gauge, max, index) = match kind {
                    37 => (&mut p.m_dwHP, p.m_dwMaxHP, rate::RECOVER_HP),
                    38 => (&mut p.m_dwFP, p.m_dwMaxFP, rate::RECOVER_FP),
                    _ => (&mut p.m_dwSP, p.m_dwMaxSP, rate::RECOVER_SP),
                };
                let old = *gauge;
                let sum = (old as f32 + value * p.m_EP.rate(index)) as u32;
                // Never above the maximum, but an overfull gauge stays as it is.
                *gauge = sum.min(max.max(old));
                *gauge != old
            }
            40 => self.halve_harmful_effects(to, out),
            43 => {
                let len = u64::try_from(effect.m_nContEffectSec).unwrap_or(0) * 1000;
                let p = &mut self.players[i];
                (p.m_ChaosUntil, p.m_dwChaosLen) = (Some(now + len), len);
                self.SenseState(to, out);
                true
            }
            44 => {
                self.players[i].m_ChaosUntil = None;
                self.SenseState(to, out);
                true
            }
            // Only on the way of `[7, 66]`; the database completes it.
            47 if own => self.rename_is_ready(slot),
            // `DE_Potion_Gold_Point` (`.c:167590` area): golden points.
            57 if own => {
                self.add_action_point(to, crate::event_points::POINT_GOLD, value as u32, out)
            }
            45 if own => {
                let ret = self.init_class(to, 0, out).err().unwrap_or(0);
                let frame = RfFrame::new(11, 25, vec![ret]);
                out.push(ClientGateCommand::SendFrame { slot: to, frame });
                ret == 0
            }
            46 => self.remove_after_effect(to, out),
            kind::RECALL | kind::RECALL_STONE | 75 => {
                let stone = kind == kind::RECALL_STONE;
                let kind = RecallKind { party: false, stone, battle_mode: kind == 75 };
                self.request_recall(slot, to, kind, out)
            }
            kind::TELEPORT | kind::TELEPORT_STONE => {
                self.teleport_to_player(slot, to, kind == kind::TELEPORT_STONE, out)
            }
            50 | 51 if own => {
                let limit = self
                    .data_tables
                    .as_deref()
                    .and_then(|t| t.exp_limit(self.players[i].m_byLevel))
                    .unwrap_or(0.0);
                let amount =
                    if kind == 50 { limit * f64::from(value / 100.0) } else { f64::from(value) };
                self.alter_exp(to, amount.max(0.0), ExpSource::Potion, out);
                true
            }
            52 | 72 if own => self.resurrect(to, kind == 72, out),
            53 if own => {
                self.players[i].m_dwExtBufUntil = current_unix_u32() + EXT_BUF_SEC;
                self.send_ext_buf_time(to, out);
                true
            }
            54 if own => {
                self.pc_PotionUseTrunkExtend(to, out);
                true
            }
            55 | 56 if own => {
                self.release_race_buff(to, if kind == 55 { 1 } else { 2 }, value as u8, out)
            }
            73 => {
                let p = &mut self.players[i];
                if !p.m_bLive || p.m_dwHP as f32 / p.m_dwMaxHP.max(1) as f32 > 0.8 {
                    return false;
                }
                p.m_dwHP = p.m_dwMaxHP;
                p.m_dwFP = p.m_dwFP.max(p.m_dwMaxFP);
                p.m_dwSP = p.m_dwSP.max(p.m_dwMaxSP);
                self.send_recover(to, out);
                true
            }
            74 => self.cure_harmful_effects(to, out),
            41 => {
                let resist = self.players[i].m_EP.plus(plus::KEEP_EFFECTS);
                resist <= self.m_CombatRng.next_range_u32(100) as f32
                    && self.old_instant_effect(slot, to, 10, value, out)
            }
            42 => self.old_instant_effect(slot, to, 28, value, out),
            27 | 28 | 30 | 31 | 35 => self.old_instant_effect(slot, to, kind, value, out),
            _ => false,
        }
    }

    /// The effects that potions share with forces and skills.
    fn old_instant_effect(
        &mut self,
        slot: u16,
        to: u16,
        kind: i32,
        value: f32,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let (Some(me), Some(dst)) = (self.player_unit(slot, true), self.player_unit(to, true))
        else {
            return false;
        };
        self.temp_effect(&me, &dst, kind, value, out).unwrap_or(false)
    }
}

fn target_in_battle(sim: &CMainThread, slot: u16) -> bool {
    sim.players.get(usize::from(slot)).is_some_and(|p| p.m_bInGuildBattle)
}

#[cfg(test)]
#[path = "potion_tests.rs"]
mod tests;
