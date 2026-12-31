//! Attacks that a player starts: normal, skill, force, siege, MAU and self-destruction.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `pc_PlayAttack_Gen` (`.c:71669`), `_Skill` (`.c:71935`), `_Force` (`.c:72277`),
//!   `_Unit` (`.c:72573`), `_Siege` (`.c:72785`), `_SelfDestruction` (`.c:73227`)
//! - `_pre_check_normal_attack` (`.c:73049`), `_skill_` (`.c:73348`), `_force_` (`.c:73639`),
//!   `_unit_` (`.c:73819`), `_siege_` (`.c:73909`)
//! - `make_gen_attack_param` (`.c:74385`), `make_skill_` (`.c:74465`), `make_force_`
//!   (`.c:74668`), `make_unit_` (`.c:74738`), `make_siege_` (`.c:74780`)
//! - `WeaponSFActive` (`.c:75173`), `_ATTACK_DELAY_CHECKER` (`.c:75773-76040`),
//!   `_WEAPON_PARAM` (`.c:67351`, `.c:69178`)

#![allow(non_snake_case)]

use zs_data::m5_tables::{ForceEffectSummary, SkillEffectSummary};
use zs_data::native_rows::{BulletRow, SiegeKitRow, WeaponRow};
use zs_data::GameDataTables;
use zs_protocol::combat_wire::{
    _attack_force_request_clzo, _attack_force_result_zocl, _attack_gen_request_clzo,
    _attack_gen_result_zocl, _attack_selfdestruction_result_zocl, _attack_siege_request_clzo,
    _attack_siege_result_zocl, _attack_skill_request_clzo, _attack_skill_result_zocl,
};
use zs_protocol::combat_wire::{_set_hp_inform_zocl, _set_sp_inform_zocl};
use zs_protocol::frame::RfFrame;
use zs_protocol::summon_wire::{
    _attack_unit_request_clzo, _attack_unit_result_zocl, OBJ_ID_ANIMUS,
};

use crate::race_vote::PUNISH_FREE_TARGET;
use crate::attack::{effect_scale, mastery_attack_bonus, AttackParam, HitRule, Splash};
use crate::attack::AREA_LIMIT_RADIUS;
use crate::battle::{dist_3d, CounterRule, Hit, Swing, Unit, OBJ_ID_PLAYER};
use crate::combat::GetSFLevel;
use crate::effect_param::{plus, rate, state};
use crate::growth::StatReason;
use crate::mastery::{
    mastery_cum_after_attack, passes_mastery_level_gap, MASTERY_FORCE, MASTERY_SKILL,
    MASTERY_SPECIAL, MASTERY_WEAPON,
};
use crate::sf_rules::{EFFECT_BULLET, EFFECT_CLASS_SKILL, EFFECT_FORCE, EFFECT_SKILL};
use crate::upgrade_and_loot::{GetItemUpgedLv, GetTalikFromSocket};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `sFailureCode` of `_attack_error_result_zocl` (`[5, 7]`).
pub mod error {
    pub const RANGE: i8 = -3;
    pub const DELAY: i8 = -5;
    pub const TARGET: i8 = -6;
    pub const WEAPON: i8 = -9;
    pub const MASTERY: i8 = -14;
    pub const CLASS_SKILL: i8 = -15;
    pub const NO_FORCE: i8 = -16;
    pub const NO_BULLET: i8 = -17;
    pub const RIDING: i8 = -21;
    pub const CLASS: i8 = -24;
    pub const GAUGE: i8 = -25;
    pub const SIEGE_BULLET: i8 = -26;
    pub const LAUNCHER: i8 = -27;
    pub const BULLET_LOCKED: i8 = -29;
    pub const FORCE_LOCKED: i8 = -30;
    pub const TOWN: i8 = -31;
    pub const SIEGE_KIT: i8 = -33;
    pub const NOT_IN_SIEGE: i8 = -34;
    pub const SIEGE_KIT_EMPTY: i8 = -35;
    pub const OUTSIDE_MAP: i8 = -36;
    pub const ACTOR_STATE: i8 = -37;
    pub const INVISIBLE: i8 = -38;
    pub const FLYING: i8 = -41;
    pub const OWN_ANIMUS: i8 = -42;
    pub const NOT_ATTACKABLE: i8 = -50;
    pub const SIEGE_ACTING: i8 = -60;
    pub const EFFECT_BULLET: i8 = -63;
}

/// `nExtentRange` of every weapon attack.
const GEN_EXTENT: i32 = 20;
/// `CAttack::AttackGen` opens a normal cone by 90 degrees (`.c:159650`).
const GEN_CONE_ANGLE: f32 = 90.0;
/// `s_nLimitAngle`: the cone of a skill or force (`.c:31427`).
const EFFECT_CONE_ANGLE: f32 = 180.0;
/// `m_nAttConstant` is divided by this (`.c:161430`).
pub(crate) const SKILL_CONSTANT_BASE: f32 = 788.0;
/// Fewer damage than this part of the target's HP trains nothing.
const MASTERY_DAMAGE: f32 = 0.01;
const MASTERY_DAMAGE_SIEGE: f32 = 0.03;
const NO_ITEM: u16 = 0xFFFF;

/// `_ATTACK_DELAY_CHECKER`. Times are milliseconds of the simulation clock.
#[derive(Debug, Clone, Default)]
pub struct AttackDelayChecker {
    next_gen: u64,
    next_effect: u64,
    last_gen: Option<u64>,
    last_effect: Option<u64>,
    /// How early the accepted attack came; the next delay is counted from its due time.
    early: u64,
    checked: Option<DelayKind>,
    /// `EFF[10]`: `(effect code, index, due time)`.
    effects: Vec<(u8, u16, u64)>,
    /// `MAS[10]`: `(effect code, mastery, due time)`.
    masteries: Vec<(u8, u8, u64)>,
    /// Time of the last second, for what is saved with the character.
    pub(crate) clock: u64,
}

/// Remaining time of skills and of masteries: `(effect code, index or mastery, ms)`.
pub type SavedDelays = (Vec<(u8, u16, u32)>, Vec<(u8, u8, u32)>);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DelayKind {
    Normal,
    /// `mastery` 255 is none.
    Effect { code: u8, index: u16, mastery: u8 },
}

impl AttackDelayChecker {
    /// Time that skills and normal attacks keep from each other.
    const SHARED_DELAY: u64 = 1000;
    const LIST_LEN: usize = 10;

    /// What is left of each delay (`dbSFDelay`).
    pub fn remaining(&self, now: u64) -> SavedDelays {
        let left = |due: u64| due.saturating_sub(now) as u32;
        (
            self.effects.iter().map(|e| (e.0, e.1, left(e.2))).filter(|e| e.2 > 0).collect(),
            self.masteries.iter().map(|m| (m.0, m.1, left(m.2))).filter(|m| m.2 > 0).collect(),
        )
    }

    pub fn restore(&mut self, now: u64, saved: &SavedDelays) {
        let due = |left: u32| now + u64::from(left);
        self.effects = saved.0.iter().take(Self::LIST_LEN).map(|e| (e.0, e.1, due(e.2))).collect();
        self.masteries =
            saved.1.iter().take(Self::LIST_LEN).map(|m| (m.0, m.1, due(m.2))).collect();
    }

    /// `_sf_delay_download_result_zocl` (130B, `.c:110602`).
    pub fn download(&self, now: u64) -> Vec<u8> {
        let (effects, masteries) = self.remaining(now);
        let mut body = Vec::with_capacity(130);
        for i in 0..Self::LIST_LEN {
            let (code, index, left) = effects.get(i).copied().unwrap_or((u8::MAX, 0, 0));
            body.push(code);
            body.extend(index.to_le_bytes());
            body.extend(left.to_le_bytes());
        }
        for i in 0..Self::LIST_LEN {
            let (code, mastery, left) = masteries.get(i).copied().unwrap_or((u8::MAX, 0, 0));
            body.extend([code, mastery]);
            body.extend(left.to_le_bytes());
        }
        body
    }

    /// Native: `IsDelay` (`.c:75893`): `true` when the attack may start. It may come up to
    /// `spare` milliseconds early.
    pub fn check(&mut self, now: u64, spare: u64, kind: DelayKind) -> bool {
        self.early = 0;
        self.checked = Some(kind);
        let after = |last: Option<u64>| last.map_or(0, |t| t + Self::SHARED_DELAY);
        let mut due = Vec::with_capacity(4);
        match kind {
            DelayKind::Normal => due.extend([after(self.last_effect), self.next_gen]),
            DelayKind::Effect { code, index, mastery } => {
                due.extend([after(self.last_gen), self.next_effect]);
                due.extend(
                    self.masteries
                        .iter()
                        .filter(|m| (m.0, m.1) == (code, mastery))
                        .map(|m| m.2),
                );
                due.extend(
                    self.effects.iter().filter(|e| (e.0, e.1) == (code, index)).map(|e| e.2),
                );
            }
        }
        let early = due.into_iter().map(|t| t.saturating_sub(now)).max().unwrap_or(0);
        if early > spare {
            return false;
        }
        self.early = early;
        true
    }

    /// Native: `SetDelay` (`.c:75773`), for the attack that [`Self::check`] accepted last.
    pub fn set(&mut self, now: u64, delay: i32) {
        let start = now + self.early;
        let due = start.saturating_add(delay.max(0) as u64);
        match self.checked {
            Some(DelayKind::Effect { code, index, mastery }) => {
                Self::store(&mut self.effects, (code, index, due), start);
                if code != EFFECT_CLASS_SKILL && mastery != u8::MAX {
                    Self::store(&mut self.masteries, (code, mastery, due), start);
                }
                self.next_effect = start + Self::SHARED_DELAY;
                self.last_effect = Some(start);
            }
            _ => {
                self.next_gen = due;
                self.last_gen = Some(start);
            }
        }
    }

    fn store<K: PartialEq>(list: &mut Vec<(u8, K, u64)>, entry: (u8, K, u64), now: u64) {
        list.retain(|e| e.2 >= now && !(e.0 == entry.0 && e.1 == entry.1));
        if list.len() < Self::LIST_LEN {
            list.push(entry);
        }
    }
}

/// `_WEAPON_PARAM` of the held weapon.
#[derive(Debug, Clone, PartialEq)]
pub struct WeaponParam {
    pub ga: [i32; 2],
    pub ma: [i32; 2],
    pub ga_sel: [i32; 2],
    pub ma_sel: [i32; 2],
    pub tol: i32,
    /// 0 near, 1 far.
    pub class: usize,
    pub kind: i32,
    pub range: i32,
    pub gap: f32,
    /// `false`: bare hands (`GetAttackToolType`).
    pub armed: bool,
    pub active_type: i32,
    pub active_code: String,
    pub active_level: u8,
    pub active_percent: i32,
}

impl Default for WeaponParam {
    /// Native: `_WEAPON_PARAM::Init` (`.c:67351`).
    fn default() -> Self {
        Self {
            ga: [1, 2],
            ma: [1, 2],
            ga_sel: [35, 60],
            ma_sel: [35, 60],
            tol: -1,
            class: 0,
            kind: 0,
            range: 40,
            gap: 0.0,
            armed: false,
            active_type: -1,
            active_code: String::new(),
            active_level: 0,
            active_percent: 0,
        }
    }
}

/// A bullet or effect bullet in the embellishment slots.
#[derive(Debug, Clone)]
pub(crate) struct Ammo {
    pub(crate) storage_index: u8,
    pub(crate) serial: u16,
    pub(crate) item_index: u16,
    pub(crate) left: u64,
    pub(crate) row: BulletRow,
}

impl CPlayer {
    pub(crate) fn weapon_row(&self, tables: &GameDataTables) -> Option<WeaponRow> {
        let item = self.m_dbEquip.m_pStorageList.get(6).filter(|i| i.m_bLoad)?;
        tables.weapon_row(item.m_wItemIndex)
    }

    /// Native: `_WEAPON_PARAM::FixWeapon` (`.c:69178`), `GetWeaponTolType` (`.c:69226`) and
    /// `GetWeaponClass` (`.c:46491`).
    pub fn weapon_param(&self, tables: Option<&GameDataTables>) -> WeaponParam {
        let Some(row) = tables.and_then(|t| self.weapon_row(t)).filter(|r| r.m_nType != 10) else {
            return WeaponParam::default();
        };
        let upgrades = self.m_dbEquip.m_pStorageList[6].m_dwLv;
        let talic = (0..GetItemUpgedLv(upgrades))
            .map(|socket| GetTalikFromSocket(upgrades, socket))
            .take_while(|t| *t != 15)
            .find(|t| (7..=10).contains(t));
        WeaponParam {
            ga: [row.m_fGAMinAF as i32, row.m_fGAMaxAF as i32],
            ma: [row.m_fMAMinAF as i32, row.m_fMAMaxAF as i32],
            ga_sel: [row.m_nGAMinSelProb, row.m_nGAMaxSelProb],
            ma_sel: [row.m_nMAMinSelProb, row.m_nMAMaxSelProb],
            tol: talic.map_or(row.m_nProperty, |t| i32::from(t) - 7),
            class: usize::from(matches!(row.m_nType, 5..=8 | 11)),
            kind: row.m_nType,
            range: (row.m_fGADst + 40.0) as i32,
            gap: row.m_fAttGap,
            armed: true,
            active_type: row.m_nActiveType,
            active_code: row.m_strActiveCode_key,
            active_level: row.m_nActiveEffLvl.clamp(0, 255) as u8,
            active_percent: (row.m_fActiveProba * 100.0) as i32,
        }
    }

    /// Native: `GetAttackDP` (`.c:60320`).
    pub(crate) fn attack_dp(&self, tables: Option<&GameDataTables>) -> i32 {
        let Some(t) = tables else { return 0 };
        match self.using_unit() {
            Some(u) => t.unit_part_row(3, u.m_byPart[3]).map_or(0, |r| r.m_nAttack_DP),
            None => self.weapon_row(t).map_or(0, |r| r.m_nAttack_DP),
        }
    }

    pub(crate) fn siege_kit(&self, tables: Option<&GameDataTables>) -> Option<SiegeKitRow> {
        let item = self.m_dbInven.GetPtrFromSerial(self.m_wSiegeKitSerial)?;
        (self.m_bSiegeMode && item.m_byTableCode == 27)
            .then(|| tables?.siege_kit_row(item.m_wItemIndex))?
    }

    /// Native: `CalcEquipAttackDelay` (`.c:54898`): weight of the armour, weapon and shield.
    pub(crate) fn equip_attack_delay(&self, tables: Option<&GameDataTables>) -> i32 {
        let Some(t) = tables else { return 0 };
        let parts: i32 = self
            .m_dbEquip
            .m_pStorageList
            .iter()
            .enumerate()
            .take(7)
            .filter(|(_, item)| item.m_bLoad)
            .filter_map(|(i, item)| match i {
                6 => t.weapon_row(item.m_wItemIndex).map(|r| r.m_nGASpd),
                _ => t.dfn_equip_row(i, item.m_wItemIndex).map(|r| r.m_nGASpd),
            })
            .sum();
        parts + self.siege_kit(tables).map_or(0, |k| k.m_nGACorSpd)
    }

    fn weapon_mastery_level(&self, weapon: &WeaponParam) -> u8 {
        let (class, index) = CMainThread::weapon_mastery(weapon.kind, weapon.class);
        self.m_pmMst.level(class, index)
    }

    /// `m_nHitRate` of a weapon attack (`.c:59580`).
    fn weapon_hit(&self, weapon: &WeaponParam) -> HitRule {
        let mastery = if weapon.kind == 9 {
            10
        } else {
            i32::from(self.m_pmMst.level(MASTERY_WEAPON, weapon.class))
        };
        let own = if weapon.kind == 7 { 2 } else { weapon.class };
        HitRule::Player {
            skill: i32::from(self.m_byLevel) + mastery,
            bonus: self.m_EP.plus(own) + self.m_EP.plus(plus::ALL_HIT),
        }
    }

    /// Range bonus of a normal attack.
    fn gen_range_bonus(&self, weapon: &WeaponParam) -> f32 {
        self.m_EP.plus(if weapon.kind == 7 {
            plus::LAUNCHER_RANGE
        } else {
            plus::GEN_RANGE + weapon.class
        })
    }

    fn gen_rate(&self, weapon: &WeaponParam, first: usize) -> f32 {
        self.m_EP.rate(if weapon.kind == 7 {
            rate::LAUNCHER_ATTACK
        } else {
            first + weapon.class
        })
    }

    /// Checks that every attack on foot shares.
    fn foot_state_error(&self) -> Option<i8> {
        let ep = &self.m_EP;
        if self.is_riding() {
            Some(error::RIDING)
        } else if ep.state(state::STUN) || ep.state(state::SLEEP) {
            Some(error::ACTOR_STATE)
        } else if ep.state(state::INVISIBLE) {
            Some(error::INVISIBLE)
        } else {
            (self.m_byMoveType == 2).then_some(error::FLYING)
        }
    }
}

/// `m_strBulletType`: one letter per bullet kind that fits the weapon.
pub(crate) fn bullet_fits(weapon_types: &str, bullet_types: &str) -> bool {
    weapon_types.starts_with("-1") || bullet_types.chars().any(|c| weapon_types.contains(c))
}

fn effect_bullet_fits(weapon_types: &str, bullet_types: &str) -> bool {
    match weapon_types {
        t if t.is_empty() || t.starts_with("-1") => false,
        t if t.starts_with('D') => !bullet_types.starts_with("-1"),
        t => bullet_types.chars().any(|c| t.contains(c)),
    }
}

fn gen_splash(group: i32) -> Option<Splash> {
    match group {
        0..=2 => Some(Splash::Single),
        5 => Some(Splash::Flash { limit: GEN_EXTENT, angle: GEN_CONE_ANGLE }),
        6 => Some(Splash::Area { radius: GEN_EXTENT }),
        _ => None,
    }
}

fn effect_radius(lv: i32) -> i32 {
    AREA_LIMIT_RADIUS[lv.clamp(0, 3) as usize]
}

pub(crate) fn skill_splash(att_type: i32, lv: i32, shots: usize) -> Splash {
    let limit = effect_radius(lv);
    match att_type {
        4 | 6 => Splash::Area { radius: limit },
        5 => Splash::Flash { limit, angle: EFFECT_CONE_ANGLE },
        7 => Splash::Sector { range: GEN_EXTENT, angle: EFFECT_CONE_ANGLE, shots },
        _ => Splash::Single,
    }
}

pub(crate) fn force_splash(group: i32, lv: i32) -> Option<Splash> {
    let limit = effect_radius(lv);
    match group {
        0..=2 => Some(Splash::Single),
        4 | 6 => Some(Splash::Area { radius: limit }),
        5 => Some(Splash::Flash { limit, angle: EFFECT_CONE_ANGLE }),
        _ => None,
    }
}

fn body_part(requested: u8) -> Option<usize> {
    Some(usize::from(requested)).filter(|p| *p < 5)
}

impl CMainThread {
    /// Refuses an attack. Native also stops a moving player.
    fn refuse_attack(&mut self, slot: u16, code: i8, gate_out: &mut Vec<ClientGateCommand>) {
        self.emit_attack_error(slot, code, gate_out);
        if self.players[usize::from(slot)].m_bMove {
            self.stop_player(slot, gate_out);
        }
    }

    /// The target checks that all attacks have in common.
    fn attack_target(&self, att: &Unit, id: u8, index: u16) -> Result<Unit, i8> {
        let dst = self
            .unit(id, index)
            .filter(|d| d.is_with(att) && d.key() != att.key())
            .ok_or(error::TARGET)?;
        if id == OBJ_ID_ANIMUS && dst.owner == Some(att.index) {
            return Err(error::OWN_ANIMUS);
        }
        if self.side_of(att, &dst) != Some(true) {
            return Err(error::TARGET);
        }
        if self.town_forbids(att, &dst) {
            return Err(error::TOWN);
        }
        if !self.can_be_damaged(&dst, att) || !self.can_be_attacked(&dst, true) {
            return Err(error::TARGET);
        }
        Ok(dst)
    }

    /// The player as an attacker, if in the world and alive.
    fn attacking_player(&self, slot: u16) -> Option<Unit> {
        self.unit(OBJ_ID_PLAYER, slot)
    }

    fn delay_ok(&mut self, slot: u16, kind: DelayKind) -> bool {
        let now = self.now_ms();
        let spare = self
            .data_tables
            .as_deref()
            .map_or(0, |t| u64::from(t.world_system_ini.AttackSpareDelay));
        self.players[usize::from(slot)].m_AttDelay.check(now, spare, kind)
    }

    pub(crate) fn set_attack_delay(&mut self, slot: u16, delay: f32) {
        let now = self.now_ms();
        self.players[usize::from(slot)].m_AttDelay.set(now, delay as i32);
    }

    pub(crate) fn normal_delay_ok(&mut self, slot: u16) -> bool {
        self.delay_ok(slot, DelayKind::Normal)
    }

    pub(crate) fn effect_delay_ok(&mut self, slot: u16, code: u8, index: u16, mastery: u8) -> bool {
        self.delay_ok(slot, DelayKind::Effect { code, index, mastery })
    }

    /// Finds a bullet and tells the client when it no longer has it (`.c:73180`).
    pub(crate) fn find_ammo(
        &self,
        slot: u16,
        serial: u16,
        weapon: &WeaponParam,
        effect: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<Option<Ammo>, i8> {
        if serial == NO_ITEM {
            let must_have = !effect && matches!(weapon.kind, 5..=7 | 11);
            return if must_have { Err(error::NO_BULLET) } else { Ok(None) };
        }
        let p = &self.players[usize::from(slot)];
        let found = self.data_tables.as_deref().and_then(|t| {
            let list = &p.m_dbEmbellish.m_pStorageList;
            let i = list
                .iter()
                .position(|it| it.m_bLoad && it.m_wSerial == serial && it.m_byTableCode == 10)?;
            let row = t.bullet_row(list[i].m_wItemIndex)?;
            let own = p.weapon_row(t)?;
            let fits = if effect {
                effect_bullet_fits(&own.m_strEffBulletType, &row.m_strEffBulletType)
            } else {
                bullet_fits(&own.m_strBulletType, &row.m_strBulletType)
            };
            let ammo = Ammo {
                storage_index: i as u8,
                serial,
                item_index: list[i].m_wItemIndex,
                left: list[i].m_dwDur,
                row,
            };
            fits.then_some((ammo, list[i].m_bLock))
        });
        match found {
            Some((_, true)) => Err(error::BULLET_LOCKED),
            Some((ammo, false)) => Ok(Some(ammo)),
            None => {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: zs_protocol::item_wire::_adjust_amount_inform_zocl {
                        byStorageCode: crate::inventory::STORAGE_POS_EMBELLISH,
                        wSerial: serial,
                        dwNewDur: 0,
                    }
                    .encode(),
                });
                Err(if effect { error::EFFECT_BULLET } else { error::NO_BULLET })
            }
        }
    }

    pub(crate) fn use_ammo(
        &mut self,
        slot: u16,
        ammo: &Ammo,
        shots: i64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if shots <= 0 {
            return;
        }
        let left = self.players[usize::from(slot)].Emb_AlterDurPoint(
            crate::inventory::STORAGE_POS_EMBELLISH,
            ammo.storage_index,
            -shots,
        );
        // Native sends nothing when the last one is gone; the client removes it by itself.
        if let Some((_, left)) = left.filter(|(_, left)| *left > 0) {
            let mut body = ammo.serial.to_le_bytes().to_vec();
            body.extend((left.min(u64::from(u16::MAX)) as u16).to_le_bytes());
            gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(5, 21, body) });
        }
    }

    fn use_siege_kit(&mut self, slot: u16) {
        let p = &mut self.players[usize::from(slot)];
        let serial = p.m_wSiegeKitSerial;
        let index = p
            .m_dbInven
            .m_pStorageList
            .iter()
            .position(|i| i.m_bLoad && i.m_wSerial == serial);
        if let Some(index) = index {
            p.Emb_AlterDurPoint(crate::inventory::STORAGE_POS_INVEN, index as u8, -1);
        }
    }

    /// Final multiplier of the race leader and of the holy stone breaker (`.c:159560-159600`).
    fn leader_rate(&self, slot: u16) -> f32 {
        let p = &self.players[usize::from(slot)];
        let leader = if self.is_race_boss(p) { 1.3 } else { 1.0 };
        leader * if self.is_stone_destroyer(p) { 1.3 } else { 1.0 }
    }

    fn out_of_range(att: &Unit, dst: &Unit, range: f32) -> bool {
        dist_3d(dst.pos, att.pos) > range && dist_3d(dst.old_pos, att.pos) > range
    }

    /// Sends an attack result around the attacker and to every player that was hit.
    fn report_attack(
        &self,
        att: &Unit,
        swing: &Swing,
        frame: RfFrame,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut recipients = self.sight_of(att);
        for hit in swing.hits.iter().filter(|h| h.dst.id == OBJ_ID_PLAYER) {
            recipients.insert(hit.dst.index);
        }
        gate_out.push(ClientGateCommand::CircleReport { recipients, except_slot: None, frame });
    }

    /// Average mastery counter of the targets that were really hurt (`.c:71870-71905`).
    fn trained_mastery(&self, slot: u16, swing: &Swing, least: f32) -> i32 {
        let level = i32::from(self.players[usize::from(slot)].m_byLevel);
        let in_town = self.unit(OBJ_ID_PLAYER, slot).is_none_or(|u| self.in_town(&u));
        if swing.failure || in_town {
            return 0;
        }
        // Nothing is learned from hitting the own race in chaos mode or a punished player.
        let race = self.players[usize::from(slot)].race_index();
        let chaos = self.is_chaos(slot);
        let own_race = |u: &Unit| {
            u.race == race
                && (chaos
                    || u.id == OBJ_ID_PLAYER && self.is_punished(u.index, PUNISH_FREE_TARGET))
        };
        let gains: Vec<i32> = swing
            .hits
            .iter()
            .filter(|h| !own_race(&h.dst))
            .filter(|h| h.damage as f32 / h.dst.max_hp.max(1) as f32 >= least)
            .filter(|h| passes_mastery_level_gap(level, h.dst.level))
            .map(|h| mastery_cum_after_attack(level, h.dst.level))
            .collect();
        gains.iter().sum::<i32>() / (gains.len().max(1) as i32)
    }

    /// EXP and drain effects, before the result is sent and the damage counts.
    fn reward_swing(
        &mut self,
        slot: u16,
        swing: &Swing,
        first: Option<&Unit>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if swing.failure {
            return;
        }
        let total = self.check_exp_after_attack(slot, swing, gate_out);
        if let Some(dst) = first.filter(|_| total > 0) {
            self.check_dst_param_after_attack(slot, total, dst, gate_out);
        }
    }

    /// The animus and the towers of the attacker join in.
    fn call_helpers(&mut self, slot: u16, first: Option<Unit>) {
        if let Some(dst) = first.and_then(|f| self.unit(f.id, f.index)) {
            self.animus_help_master(slot, &dst);
            self.towers_help_master(slot, &dst);
        }
    }

    fn gen_attack_param(
        &self,
        slot: u16,
        weapon: &WeaponParam,
        part: Option<usize>,
        bullet: Option<&Ammo>,
        effect_bullet: Option<&Ammo>,
    ) -> AttackParam {
        let p = &self.players[usize::from(slot)];
        let bullets = bullet.map_or(1.0, |b| b.row.m_fGAAF)
            * effect_bullet.map_or(1.0, |b| b.row.m_fGAAF);
        let bonus = mastery_attack_bonus(p.weapon_mastery_level(weapon));
        let af = weapon
            .ga
            .map(|af| (af as f32 * p.m_EP.rate(rate::WEAPON_ATTACK_POINT) * bullets + bonus) as i32);
        AttackParam {
            part,
            tol: bullet.map_or(weapon.tol, |b| b.row.m_nProperty),
            min_af: af[0],
            max_af: af[1],
            min_sel: weapon.ga_sel[0],
            max_sel: weapon.ga_sel[1],
            rate: self.leader_rate(slot) * p.gen_rate(weapon, rate::GEN_ATTACK),
            hit: p.weapon_hit(weapon),
            weapon_gap: weapon.gap,
            ep: p.m_EP.clone(),
            ..AttackParam::default()
        }
    }

    /// Native: `pc_PlayAttack_Gen` (`[5, 1]` -> `[5, 8]`).
    pub fn pc_PlayAttack_Gen(
        &mut self,
        slot: u16,
        req: &_attack_gen_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        if let Err(code) = self.normal_attack(&att, req, false, gate_out) {
            self.refuse_attack(slot, code, gate_out);
        }
    }

    /// The answer of a target that countered (`bCount`): a normal attack without delay or bullets.
    /// It cannot be countered again here, so two such players never hit back without end.
    pub(crate) fn counter_attack(
        &mut self,
        slot: u16,
        dst: Unit,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        let req = _attack_gen_request_clzo {
            byID: dst.id,
            wIndex: dst.index,
            byAttPart: u8::MAX,
            wBulletSerial: NO_ITEM,
            wEffBulletSerial: NO_ITEM,
        };
        if let Err(code) = self.normal_attack(&att, &req, true, gate_out) {
            tracing::debug!(slot, code, "counter attack not possible");
        }
    }

    fn normal_attack(
        &mut self,
        att: &Unit,
        req: &_attack_gen_request_clzo,
        counter: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), i8> {
        let slot = att.index;
        let idx = usize::from(slot);
        if !counter && !self.delay_ok(slot, DelayKind::Normal) {
            return Err(error::DELAY);
        }
        if self.siege_acting(slot) {
            return Err(error::SIEGE_ACTING);
        }
        let dst = self.attack_target(att, req.byID, req.wIndex)?;
        let weapon = self.players[idx].weapon_param(self.data_tables.as_deref());
        self.check_launcher(slot, &weapon)?;
        if matches!(weapon.kind, 10 | 11) {
            return Err(error::WEAPON);
        }
        if let Some(code) = self.players[idx].foot_state_error() {
            return Err(code);
        }
        let (bullet, effect_bullet) = if counter {
            (None, None)
        } else {
            (
                self.find_ammo(slot, req.wBulletSerial, &weapon, false, gate_out)?,
                self.find_ammo(slot, req.wEffBulletSerial, &weapon, true, gate_out)?,
            )
        };
        let range = weapon.range as f32 + dst.width / 2.0 + self.players[idx].gen_range_bonus(&weapon);
        if Self::out_of_range(att, &dst, range) {
            return Err(error::RANGE);
        }

        self.break_stealth(slot);
        let param = self.gen_attack_param(
            slot,
            &weapon,
            body_part(req.byAttPart),
            bullet.as_ref(),
            effect_bullet.as_ref(),
        );
        let rule = if counter {
            CounterRule::Never
        } else {
            CounterRule::Normal { near: weapon.class == 0 }
        };
        let group = bullet.as_ref().map_or(0, |b| b.row.m_nEffectGroup);
        let mut swing = self.resolve_attack(
            att,
            &param,
            gen_splash(group).unwrap_or(Splash::Single),
            dst.pos,
            Some(dst),
            rule,
        );
        let mut shots = i64::from(bullet.is_some());
        let active =
            self.weapon_effect(att, &weapon, bullet.as_ref(), &mut swing, &mut shots, gate_out);
        if !counter {
            let p = &self.players[idx];
            let bonus = p.m_EP.plus(if weapon.kind == 7 {
                plus::LAUNCHER_DELAY
            } else {
                plus::GEN_DELAY + weapon.class
            });
            let delay = 1000 + p.equip_attack_delay(self.data_tables.as_deref()) + bonus as i32;
            self.set_attack_delay(slot, delay as f32);
        }
        self.remove_help_by_state(slot, state::COUNTER, gate_out);
        self.reward_swing(slot, &swing, Some(&dst), gate_out);

        let frame = _attack_gen_result_zocl {
            byAtterID: OBJ_ID_PLAYER,
            dwAtterSerial: att.serial,
            byAttackPart: swing.first_part(),
            wBulletIndex: bullet.as_ref().map_or(NO_ITEM, |b| b.item_index),
            bCritical: swing.critical,
            bWPActive: active,
            DamList: swing.dam_list(),
        }
        .encode_for_mode(self.cfg.wire_mode);
        // Hitting back has its own message, without kind of attacker and bullet (`.c:101569`).
        let frame = if counter {
            let gen = &frame.payload;
            RfFrame::new(5, 11, [&gen[1..6], &gen[8..]].concat())
        } else {
            frame
        };
        self.report_attack(att, &swing, frame, gate_out);
        let trained = self.trained_mastery(slot, &swing, MASTERY_DAMAGE);
        self.apply_swing(att, &swing, gate_out);
        if trained > 0 {
            let (class, index) = Self::weapon_mastery(weapon.kind, weapon.class);
            self.alter_stat(slot, class, index, trained, StatReason::Use, gate_out);
        }
        self.call_helpers(slot, Some(dst));
        if let Some(b) = &bullet {
            self.use_ammo(slot, b, shots, gate_out);
        }
        if let Some(b) = &effect_bullet {
            self.use_ammo(slot, b, 1, gate_out);
        }
        Ok(())
    }

    /// Launchers belong to some classes only (`.c:73130-73150`).
    fn check_launcher(&self, slot: u16, weapon: &WeaponParam) -> Result<(), i8> {
        let Some(tables) = self.data_tables.as_deref().filter(|_| weapon.kind == 7) else {
            return Ok(());
        };
        self.players[usize::from(slot)]
            .class_chain()
            .any(|c| tables.class_row(c).is_some_and(|r| r.m_bLauncherUsable != 0))
            .then_some(())
            .ok_or(error::LAUNCHER)
    }

    /// Native: `WeaponSFActive` (`.c:75173`): the effect that a weapon sometimes adds to a hit.
    fn weapon_effect(
        &mut self,
        att: &Unit,
        weapon: &WeaponParam,
        bullet: Option<&Ammo>,
        swing: &mut Swing,
        shots: &mut i64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let slot = att.index;
        let Some(first) = swing.hits.first().filter(|h| h.damage > 0).map(|h| h.dst) else {
            return false;
        };
        let code = match weapon.active_type {
            0 => EFFECT_SKILL,
            1 => EFFECT_FORCE,
            2 => EFFECT_CLASS_SKILL,
            _ => return false,
        };
        if self.m_CombatRng.next_range_u32(100) as i32 >= weapon.active_percent {
            return false;
        }
        let Some(tables) = self.data_tables.clone() else {
            return false;
        };
        let Some(index) = tables.m_tblEffectData[usize::from(code)]
            .GetRecordByCode(&weapon.active_code)
            .and_then(|(i, _)| u16::try_from(i).ok())
        else {
            return false;
        };
        let on_foot = {
            let p = &self.players[usize::from(slot)];
            !p.m_bSiegeMode && !p.is_riding()
        };
        let level = weapon.active_level;
        let sure = HitRule::Effect { base: i32::MAX / 2 };
        let plan = if code == EFFECT_FORCE {
            tables
                .decode_force_effect(usize::from(index))
                .filter(|f| f.m_bAttackable)
                .map(|f| {
                    let param = self.force_attack_param(slot, weapon, &f, level, None);
                    (param, force_splash(f.m_nEffectGroup, f.m_nLv))
                })
        } else {
            tables
                .decode_skill_effect(code, usize::from(index))
                .filter(|s| s.m_nAttackable > 0)
                .map(|s| {
                    let kind = s.m_nAttType[if code == EFFECT_SKILL {
                        usize::from(level.clamp(1, 7)) - 1
                    } else {
                        0
                    }];
                    let used = i64::from(s.m_nAttNeedBt).min(bullet.map_or(0, |b| b.left as i64));
                    *shots += used;
                    let param = self.skill_attack_param(slot, weapon, code, &s, level, kind, bullet, None);
                    (param, Some(skill_splash(kind, s.m_nLv, used as usize)))
                })
        };
        let Some((mut param, splash)) = plan else {
            return self.assist_struck_targets(slot, code, index, level, swing, gate_out);
        };
        let Some(splash) = splash.filter(|_| on_foot) else {
            return false;
        };
        param.hit = sure;
        let extra =
            self.resolve_attack(att, &param, splash, first.pos, Some(first), CounterRule::Never);
        for hit in extra.hits {
            match swing.hits.iter().position(|h| h.dst.key() == hit.dst.key()) {
                Some(known) => swing.hits[known].active = Some(hit.damage),
                None if swing.hits.len() < crate::attack::MAX_TARGETS => {
                    swing.hits.push(Hit { damage: 0, active: Some(hit.damage), ..hit });
                }
                None => {}
            }
        }
        true
    }

    #[allow(clippy::too_many_arguments)]
    fn skill_attack_param(
        &self,
        slot: u16,
        weapon: &WeaponParam,
        code: u8,
        skill: &SkillEffectSummary,
        level: u8,
        att_type: i32,
        bullet: Option<&Ammo>,
        effect_bullet: Option<&Ammo>,
    ) -> AttackParam {
        let p = &self.players[usize::from(slot)];
        let kit = p.siege_kit(self.data_tables.as_deref());
        let siege = kit.map_or(1.0, |k| k.m_fGAAF * p.m_EP.rate(23));
        let bullets = bullet.map_or(1.0, |b| b.row.m_fGAAF)
            * effect_bullet.map_or(1.0, |b| b.row.m_fGAAF);
        let bonus = f32::from(p.weapon_mastery_level(weapon));
        let af = weapon.ga.map(|af| {
            let point = af as f32 * p.m_EP.rate(rate::WEAPON_ATTACK_POINT) * bullets;
            ((point + bonus) * siege) as i32
        });
        let (level, mastery) = match (code, usize::try_from(skill.m_nMastIndex)) {
            (EFFECT_SKILL, Ok(i)) => (level.clamp(1, 7), p.m_pmMst.level(MASTERY_SKILL, i)),
            _ => (1, 99),
        };
        let constant =
            skill.m_nAttConstant[usize::from(level) - 1] as f32 / SKILL_CONSTANT_BASE;
        AttackParam {
            tol: bullet.map_or(weapon.tol, |b| b.row.m_nProperty),
            min_af: af[0],
            max_af: af[1],
            min_sel: weapon.ga_sel[0],
            max_sel: weapon.ga_sel[1],
            add_point: if att_type == 3 { (p.m_dwHP as f32 * 0.9) as i32 } else { 0 },
            effect_scale: Some(
                effect_scale(level, mastery, skill.m_fAttFormulaConstant) * constant,
            ),
            rate: self.leader_rate(slot) * p.gen_rate(weapon, rate::SKILL_ATTACK),
            hit: HitRule::Effect {
                base: 100 + (p.m_EP.plus(plus::SKILL_HIT) + p.m_EP.plus(plus::ALL_HIT)) as i32,
            },
            weapon_gap: weapon.gap,
            ep: p.m_EP.clone(),
            ..AttackParam::default()
        }
    }

    fn force_attack_param(
        &self,
        slot: u16,
        weapon: &WeaponParam,
        force: &ForceEffectSummary,
        level: u8,
        effect_bullet: Option<&Ammo>,
    ) -> AttackParam {
        let p = &self.players[usize::from(slot)];
        let bullets = effect_bullet.map_or(1.0, |b| b.row.m_fGAAF);
        let staff = f32::from(p.m_pmMst.m_mtyStaff);
        let af = weapon
            .ma
            .map(|af| (af as f32 * p.m_EP.rate(rate::WEAPON_ATTACK_POINT) * bullets + staff) as i32);
        let mastery = usize::try_from(force.m_nMastIndex)
            .map_or(1, |i| p.m_pmMst.level(MASTERY_FORCE, i));
        AttackParam {
            tol: force.m_nProperty,
            min_af: af[0],
            max_af: af[1],
            min_sel: weapon.ma_sel[0],
            max_sel: weapon.ma_sel[1],
            effect_scale: Some(effect_scale(level, mastery, force.m_fAttFormulaConstant)),
            rate: self.leader_rate(slot) * p.m_EP.rate(rate::FORCE_ATTACK),
            hit: HitRule::Effect {
                base: 100 + (p.m_EP.plus(plus::FORCE_HIT) + p.m_EP.plus(plus::ALL_HIT)) as i32,
            },
            weapon_gap: weapon.gap,
            ep: p.m_EP.clone(),
            ..AttackParam::default()
        }
    }

    /// A point on the ground that the client picked, at the attacker's height.
    fn ground_point(att: &Unit, pos: [i16; 2]) -> [f32; 3] {
        [f32::from(pos[0]), att.pos[1], f32::from(pos[1])]
    }

    pub(crate) fn spend_gauges(&mut self, slot: u16, need: [u32; 3], gate_out: &mut Vec<ClientGateCommand>) {
        if need == [0; 3] {
            return;
        }
        let p = &mut self.players[usize::from(slot)];
        p.m_dwHP = p.m_dwHP.saturating_sub(need[0]);
        p.m_dwFP = p.m_dwFP.saturating_sub(need[1]);
        p.m_dwSP = p.m_dwSP.saturating_sub(need[2]);
        self.send_recover(slot, gate_out);
    }

    /// Native: `pc_PlayAttack_Skill` (`[5, 2]` -> `[5, 9]`).
    pub fn pc_PlayAttack_Skill(
        &mut self,
        slot: u16,
        req: &_attack_skill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        if let Err(code) = self.skill_attack(&att, req, gate_out) {
            self.refuse_attack(slot, code, gate_out);
        }
    }

    fn skill_attack(
        &mut self,
        att: &Unit,
        req: &_attack_skill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), i8> {
        let slot = att.index;
        let idx = usize::from(slot);
        let (code, index) = (req.byEffectCode, req.wSkillIndex);
        let tables = self.data_tables.clone().ok_or(error::NOT_ATTACKABLE)?;
        let skill = [EFFECT_SKILL, EFFECT_CLASS_SKILL, EFFECT_BULLET]
            .contains(&code)
            .then(|| tables.decode_skill_effect(code, usize::from(index)))
            .flatten()
            .filter(|s| s.m_nAttackable > 0)
            .ok_or(error::NOT_ATTACKABLE)?;
        let row = tables.sf_use_row(code, index).ok_or(error::NOT_ATTACKABLE)?;

        let p = &self.players[idx];
        let weapon = p.weapon_param(Some(&tables));
        let skill_lv = p.m_pmMst.m_lvSkill.get(usize::from(index)).copied().unwrap_or(1);
        let level = if code == EFFECT_SKILL {
            (i32::from(skill_lv) + p.m_EP.plus(plus::SKILL_LEVEL) as i32).clamp(1, 7) as u8
        } else {
            1
        };
        let att_type = skill.m_nAttType[usize::from(level) - 1];

        if matches!(weapon.kind, 10 | 11) {
            return Err(error::WEAPON);
        }
        if self.siege_acting(slot) {
            return Err(error::SIEGE_ACTING);
        }
        // Type 4 works around the attacker, whatever the client aims at.
        let dst = match att_type {
            4 => None,
            _ if req.byID == u8::MAX => None,
            _ => Some(self.attack_target(att, req.byID, req.wIndex)?),
        };
        if dst.is_none() && !matches!(att_type, 4 | 6) {
            return Err(error::TARGET);
        }
        if dst.is_none() && self.in_town(att) {
            return Err(error::TOWN);
        }
        let need = self.players[idx].sf_gauge(&row).ok_or(error::GAUGE)?;
        let bullet = self.find_ammo(slot, req.wBulletSerial, &weapon, false, gate_out)?;
        let effect_bullet = self.find_ammo(slot, req.wEffBulletSerial, &weapon, true, gate_out)?;
        let p = &self.players[idx];
        let mastery_key = match code {
            EFFECT_CLASS_SKILL => {
                let grade = p.class_skill_grade(&tables, &skill.m_strCode);
                grade.ok_or(error::CLASS_SKILL)? as u8
            }
            EFFECT_BULLET => {
                let ammo = bullet.as_ref().ok_or(error::NO_BULLET)?;
                if ammo.row.m_strEffectIndex != skill.m_strCode {
                    return Err(error::CLASS_SKILL);
                }
                u8::MAX
            }
            _ => {
                if !p.sf_mastery_ok(&tables, code, row.m_nMastIndex) {
                    return Err(error::MASTERY);
                }
                if !p.sf_class_ok(&tables, code, &row) {
                    return Err(error::CLASS);
                }
                row.m_nMastIndex as u8
            }
        };
        if !self.effect_delay_ok(slot, code, index, mastery_key) {
            return Err(error::DELAY);
        }
        let p = &self.players[idx];
        if p.is_riding() {
            return Err(error::RIDING);
        }
        if p.m_EP.state(state::NO_SKILL) {
            return Err(error::NOT_ATTACKABLE);
        }
        if let Some(code) = p.foot_state_error() {
            return Err(code);
        }
        let hands = row.m_strFixWeapon.as_bytes();
        let weapon_ok = if weapon.armed {
            hands.get(weapon.kind.max(0) as usize) == Some(&b'1')
        } else {
            !hands.contains(&b'1')
        };
        if !weapon_ok {
            return Err(error::WEAPON);
        }
        let kit = p.siege_kit(Some(&tables));
        let range = weapon.range as f32
            + p.gen_range_bonus(&weapon)
            + p.m_EP.plus(plus::SKILL_RANGE + weapon.class)
            + skill.m_nBonusDistance as f32
            + kit.as_ref().map_or(0.0, |k| k.m_fMaxDst);
        let least = kit.as_ref().map_or(0.0, |k| k.m_fMinDst);
        let center = match &dst {
            Some(d) => {
                if Self::out_of_range(att, d, range + d.width / 2.0) || dist_3d(d.pos, att.pos) < least {
                    return Err(error::RANGE);
                }
                d.pos
            }
            None if att_type == 4 => att.pos,
            None => {
                let point = Self::ground_point(att, req.zAreaPos);
                let dist = dist_3d(point, att.pos);
                if dist > range || dist < least {
                    return Err(error::RANGE);
                }
                point
            }
        };

        self.break_stealth(slot);
        let shots = bullet
            .as_ref()
            .map_or(0, |b| i64::from(skill.m_nAttNeedBt).min(b.left as i64));
        let param = self.skill_attack_param(
            slot,
            &weapon,
            code,
            &skill,
            level,
            att_type,
            bullet.as_ref(),
            effect_bullet.as_ref(),
        );
        let splash = skill_splash(att_type, skill.m_nLv, shots.max(0) as usize);
        let mut swing = self.resolve_attack(att, &param, splash, center, dst, CounterRule::Never);
        let mut shots = shots;
        let active =
            self.weapon_effect(att, &weapon, bullet.as_ref(), &mut swing, &mut shots, gate_out);
        let delay = skill.m_fActDelay + self.players[idx].m_EP.plus(plus::SKILL_DELAY);
        self.set_attack_delay(slot, delay);
        self.remove_help_by_state(slot, state::COUNTER, gate_out);
        self.spend_gauges(slot, need, gate_out);
        self.reward_swing(slot, &swing, dst.as_ref(), gate_out);
        if let Some(b) = &bullet {
            self.use_ammo(slot, b, shots, gate_out);
        }
        if let Some(b) = &effect_bullet {
            self.use_ammo(slot, b, 1, gate_out);
        }

        let frame = _attack_skill_result_zocl {
            byAtterID: OBJ_ID_PLAYER,
            dwAtterSerial: att.serial,
            byEffectCode: code,
            wSkillIndex: index,
            bySkillLv: level,
            byAttackPart: swing.first_part(),
            wBulletIndex: bullet.as_ref().map_or(NO_ITEM, |b| b.item_index),
            bCritical: swing.critical,
            zAttackPos: [center[0] as i16, center[2] as i16],
            bWPActive: active,
            DamList: swing.dam_list(),
        }
        .encode_for_mode(self.cfg.wire_mode);
        self.report_attack(att, &swing, frame, gate_out);
        // `m_nAttackable == 2` counts as a critical hit for the target only (`.c:72160`).
        swing.critical |= skill.m_nAttackable == 2;
        swing.effect = Some((code, index));
        let trained = if code == EFFECT_SKILL && (0..8).contains(&row.m_nMastIndex) {
            let twice = if row.m_nClass == 1 { 2 } else { 1 };
            self.trained_mastery(slot, &swing, MASTERY_DAMAGE) * twice
        } else {
            0
        };
        self.apply_swing(att, &swing, gate_out);
        if trained > 0 {
            let skill_slot = usize::from(index);
            self.alter_stat(slot, MASTERY_SKILL, skill_slot, trained, StatReason::Use, gate_out);
            let (class, i) = Self::weapon_mastery(weapon.kind, weapon.class);
            self.alter_stat(slot, class, i, 1, StatReason::Use, gate_out);
        }
        self.call_helpers(slot, dst);
        if kit.is_some() {
            self.use_siege_kit(slot);
        }
        Ok(())
    }

    /// Native: `pc_PlayAttack_Force` (`[5, 3]` -> `[5, 11]`).
    pub fn pc_PlayAttack_Force(
        &mut self,
        slot: u16,
        req: &_attack_force_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        if let Err(code) = self.force_attack(&att, req, gate_out) {
            self.refuse_attack(slot, code, gate_out);
        }
    }

    fn force_attack(
        &mut self,
        att: &Unit,
        req: &_attack_force_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), i8> {
        let slot = att.index;
        let idx = usize::from(slot);
        let p = &self.players[idx];
        if let Some(code) = p.foot_state_error() {
            return Err(code);
        }
        let tables = self.data_tables.clone().ok_or(error::NO_FORCE)?;
        let item = p.m_dbForce.GetPtrFromSerial(req.wForceSerial).ok_or(error::NO_FORCE)?;
        if item.m_bLock {
            return Err(error::FORCE_LOCKED);
        }
        let hits = item.m_dwDur.min(u64::from(u32::MAX)) as u32;
        let index = tables
            .resolve_force_effect_index_from_item(item.m_wItemIndex)
            .ok_or(error::NO_FORCE)?;
        let force = tables.decode_force_effect(usize::from(index)).ok_or(error::NO_FORCE)?;
        let row = tables.sf_use_row(EFFECT_FORCE, index).ok_or(error::NO_FORCE)?;
        if !self.effect_delay_ok(slot, EFFECT_FORCE, index, row.m_nMastIndex as u8) {
            return Err(error::DELAY);
        }
        let weapon = self.players[idx].weapon_param(Some(&tables));
        if matches!(weapon.kind, 10 | 11) {
            return Err(error::WEAPON);
        }
        if self.siege_acting(slot) {
            return Err(error::SIEGE_ACTING);
        }
        let group = force.m_nEffectGroup;
        let area = matches!(group, 4 | 6);
        let dst = if area || req.byID == u8::MAX {
            None
        } else {
            Some(self.attack_target(att, req.byID, req.wIndex)?)
        };
        if dst.is_none() && self.in_town(att) {
            return Err(error::TOWN);
        }
        if dst.is_none() && !area {
            return Err(error::TARGET);
        }
        let p = &self.players[idx];
        let need = p.sf_gauge(&row).ok_or(error::GAUGE)?;
        if !p.sf_mastery_ok(&tables, EFFECT_FORCE, row.m_nMastIndex) {
            return Err(error::MASTERY);
        }
        if !p.sf_class_ok(&tables, EFFECT_FORCE, &row) || !p.sf_race_ok(&row) {
            return Err(error::CLASS);
        }
        if p.m_EP.state(state::NO_FORCE) {
            return Err(error::NOT_ATTACKABLE);
        }
        if weapon.kind != 9 {
            return Err(error::WEAPON);
        }
        let splash = force_splash(group, force.m_nLv)
            .filter(|_| force.m_bAttackable)
            .ok_or(error::NOT_ATTACKABLE)?;
        let range = force.m_nActDistance as f32 + 40.0 + p.m_EP.plus(plus::FORCE_RANGE);
        let range = range.trunc();
        let center = match &dst {
            Some(d) => {
                if Self::out_of_range(att, d, range + d.width / 2.0) {
                    return Err(error::RANGE);
                }
                d.pos
            }
            None if group == 4 => att.pos,
            None => {
                let point = Self::ground_point(att, req.zAreaPos);
                let inside = self
                    .maps
                    .get(usize::from(att.map))
                    .is_none_or(|m| m.GetSectorIndex(point[0], point[2]).is_some());
                if !inside {
                    return Err(error::NOT_ATTACKABLE);
                }
                if dist_3d(point, att.pos) > range && dist_3d(point, att.old_pos) > range {
                    return Err(error::RANGE);
                }
                point
            }
        };
        let effect_bullet = self.find_ammo(slot, req.wEffBulletSerial, &weapon, true, gate_out)?;

        self.break_stealth(slot);
        let level = GetSFLevel(row.m_nLv, hits);
        let param =
            self.force_attack_param(slot, &weapon, &force, level, effect_bullet.as_ref());
        let mut swing = self.resolve_attack(att, &param, splash, center, dst, CounterRule::Never);
        swing.effect = Some((EFFECT_FORCE, index));
        let active = self.weapon_effect(att, &weapon, None, &mut swing, &mut 0, gate_out);
        let delay = force.m_fActDelay + self.players[idx].m_EP.plus(plus::FORCE_DELAY);
        self.set_attack_delay(slot, delay);
        self.remove_help_by_state(slot, state::COUNTER, gate_out);
        self.spend_gauges(slot, need, gate_out);
        self.reward_swing(slot, &swing, dst.as_ref(), gate_out);
        if let Some(b) = &effect_bullet {
            self.use_ammo(slot, b, 1, gate_out);
        }

        let frame = _attack_force_result_zocl {
            byAtterID: OBJ_ID_PLAYER,
            dwAtterSerial: att.serial,
            byForceIndex: index as u8,
            byForceLv: level,
            zAreaPos: [center[0] as i16, center[2] as i16],
            byAttackPart: swing.first_part(),
            bCritical: swing.critical,
            bWPActive: active,
            DamList: swing.dam_list(),
        }
        .encode_for_mode(self.cfg.wire_mode);
        self.report_attack(att, &swing, frame, gate_out);
        let trained = self.trained_mastery(slot, &swing, MASTERY_DAMAGE);
        self.apply_swing(att, &swing, gate_out);
        if let Some(mastery) = usize::try_from(row.m_nMastIndex).ok().filter(|_| trained > 0) {
            self.alter_stat(slot, MASTERY_FORCE, mastery, trained, StatReason::Use, gate_out);
            self.train_force_item(slot, req.wForceSerial, trained, 5, gate_out);
        }
        self.call_helpers(slot, dst);
        Ok(())
    }

    /// Native: `pc_PlayAttack_Siege` (`[5, 55]` -> `[5, 122]`).
    pub fn pc_PlayAttack_Siege(
        &mut self,
        slot: u16,
        req: &_attack_siege_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        if let Err(code) = self.siege_attack(&att, req, gate_out) {
            self.refuse_attack(slot, code, gate_out);
        }
    }

    fn siege_attack(
        &mut self,
        att: &Unit,
        req: &_attack_siege_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), i8> {
        let slot = att.index;
        let idx = usize::from(slot);
        if !self.delay_ok(slot, DelayKind::Normal) {
            return Err(error::DELAY);
        }
        let p = &self.players[idx];
        if !p.m_bSiegeMode || self.siege_acting(slot) {
            return Err(error::NOT_IN_SIEGE);
        }
        if p.m_byMoveType == 2 {
            return Err(error::FLYING);
        }
        let tables = self.data_tables.clone().ok_or(error::SIEGE_KIT)?;
        let left = p.m_dbInven.GetPtrFromSerial(p.m_wSiegeKitSerial).map_or(0, |i| i.m_dwDur);
        if left == 0 {
            return Err(error::SIEGE_KIT_EMPTY);
        }
        let kit = p.siege_kit(Some(&tables)).ok_or(error::SIEGE_KIT)?;
        let weapon = p.weapon_param(Some(&tables));
        if kit.m_nUsableTyoe != weapon.kind {
            return Err(error::SIEGE_KIT);
        }
        self.check_launcher(slot, &weapon)?;
        if matches!(weapon.kind, 10 | 11) {
            return Err(error::WEAPON);
        }
        if weapon.class == 1 && req.wBulletSerial == NO_ITEM {
            return Err(error::SIEGE_BULLET);
        }
        let bullet = self.find_ammo(slot, req.wBulletSerial, &weapon, false, gate_out)?;
        let effect_bullet = self.find_ammo(slot, req.wEffBulletSerial, &weapon, true, gate_out)?;
        let group = bullet.as_ref().map_or(0, |b| b.row.m_nEffectGroup);

        let p = &self.players[idx];
        let class_range = p.m_EP.plus(plus::GEN_RANGE + weapon.class);
        let base = weapon.range as f32 + kit.m_fMaxDst;
        let dst = if req.byID == u8::MAX {
            None
        } else {
            Some(self.attack_target(att, req.byID, req.wIndex)?)
        };
        let center = match &dst {
            Some(d) => {
                // A launcher gets no range bonus here in the original.
                let bonus = if weapon.kind == 7 { 0.0 } else { class_range };
                let range = base + d.width / 2.0 + bonus;
                if Self::out_of_range(att, d, range) || dist_3d(d.pos, att.pos) < kit.m_fMinDst {
                    return Err(error::RANGE);
                }
                d.pos
            }
            None => {
                if !matches!(group, 4 | 6) {
                    return Err(error::TARGET);
                }
                if self.in_town(att) {
                    return Err(error::TOWN);
                }
                let point = Self::ground_point(att, req.zAttackPos);
                let inside = self
                    .maps
                    .get(usize::from(att.map))
                    .is_none_or(|m| m.GetSectorIndex(point[0], point[2]).is_some());
                if !inside {
                    return Err(error::OUTSIDE_MAP);
                }
                let dist = dist_3d(point, att.pos);
                let range = base + self.players[idx].gen_range_bonus(&weapon);
                if dist > range || dist < kit.m_fMinDst {
                    return Err(error::RANGE);
                }
                point
            }
        };

        self.break_stealth(slot);
        let mut param = self.gen_attack_param(
            slot,
            &weapon,
            body_part(req.byAttPart),
            bullet.as_ref(),
            effect_bullet.as_ref(),
        );
        let siege = kit.m_fGAAF * self.players[idx].m_EP.rate(23);
        param.min_af = (param.min_af as f32 * siege) as i32;
        param.max_af = (param.max_af as f32 * siege) as i32;
        let splash = gen_splash(group).unwrap_or(Splash::Single);
        let rule = CounterRule::Normal { near: weapon.class == 0 };
        let mut swing = self.resolve_attack(att, &param, splash, center, dst, rule);
        for hit in swing.hits.iter_mut().filter(|h| h.damage > 0) {
            hit.damage = (hit.damage as f32 * 1.25) as i32;
        }
        let p = &self.players[idx];
        let bonus = p.m_EP.plus(if weapon.kind == 7 {
            plus::LAUNCHER_DELAY
        } else {
            plus::GEN_DELAY + weapon.class
        });
        let delay = 1000 + p.equip_attack_delay(Some(&tables)) + bonus as i32;
        self.set_attack_delay(slot, delay as f32);
        self.remove_help_by_state(slot, state::COUNTER, gate_out);
        self.reward_swing(slot, &swing, dst.as_ref(), gate_out);

        let frame = _attack_siege_result_zocl {
            byAtterID: OBJ_ID_PLAYER,
            dwAtterSerial: att.serial,
            byAttackPart: swing.first_part(),
            wBulletIndex: bullet.as_ref().map_or(NO_ITEM, |b| b.item_index),
            bCritical: swing.critical,
            zTar: [center[0] as i16, center[2] as i16],
            DamList: swing.dam_list(),
        }
        .encode();
        self.report_attack(att, &swing, frame, gate_out);
        let trained = self.trained_mastery(slot, &swing, MASTERY_DAMAGE_SIEGE);
        self.apply_swing(att, &swing, gate_out);
        if trained > 0 {
            let (class, index) = Self::weapon_mastery(weapon.kind, weapon.class);
            self.alter_stat(slot, class, index, trained, StatReason::Use, gate_out);
        }
        self.call_helpers(slot, dst);
        if let Some(b) = &bullet {
            self.use_ammo(slot, b, 1, gate_out);
        }
        self.use_siege_kit(slot);
        if let Some(b) = &effect_bullet {
            self.use_ammo(slot, b, 1, gate_out);
        }
        Ok(())
    }

    /// Native: `pc_PlayAttack_Unit` (`[5, 4]` -> `[5, 10]`).
    pub fn pc_PlayAttack_Unit(
        &mut self,
        slot: u16,
        req: &_attack_unit_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        if let Err(code) = self.unit_attack(&att, req, gate_out) {
            self.refuse_attack(slot, code, gate_out);
        }
    }

    fn unit_attack(
        &mut self,
        att: &Unit,
        req: &_attack_unit_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), i8> {
        let slot = att.index;
        let idx = usize::from(slot);
        if !self.delay_ok(slot, DelayKind::Normal) {
            return Err(error::DELAY);
        }
        let dst = self.unit(req.byID, req.wIndex).ok_or(error::TARGET)?;
        let p = &self.players[idx];
        let unit = p.using_unit().ok_or(error::RIDING)?;
        if p.m_byMoveType == 2 {
            return Err(error::FLYING);
        }
        if p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP) {
            return Err(error::ACTOR_STATE);
        }
        let arm = usize::from(req.byWeaponPart.min(1));
        // `_unit_bullet_param`: item index in the low half, bullets left in the high half.
        let (bullet_index, left) = split_unit_bullet(unit.m_dwBullet[arm]);
        if left == 0 || left == NO_ITEM {
            return Err(error::NO_BULLET);
        }
        let tables = self.data_tables.clone().ok_or(error::SIEGE_ACTING)?;
        let ammo = tables.unit_bullet_row(bullet_index).ok_or(error::SIEGE_ACTING)?;
        let part_index = unit.m_byPart[3 + arm];
        let gun = tables.unit_part_row(3 + arm, part_index).ok_or(error::SIEGE_ACTING)?;
        self.attack_target(att, req.byID, req.wIndex)?;
        if Self::out_of_range(att, &dst, gun.m_fAttackRange + 40.0) {
            return Err(error::RANGE);
        }

        let passive = p.unit_passive().0;
        let mastery = f32::from(p.m_pmMst.level(MASTERY_SPECIAL, 0));
        let param = AttackParam {
            min_af: (gun.m_nGAMinAF as f32 * ammo.m_fGAAF * passive) as i32,
            max_af: ((gun.m_nGAMaxAF as f32 * ammo.m_fGAAF + mastery) * passive) as i32,
            min_sel: gun.m_nGAMinSelProb,
            max_sel: gun.m_nGAMaxSelProb,
            rate: self.leader_rate(slot),
            hit: HitRule::Player {
                skill: i32::from(p.m_byLevel) + gun.m_nAttMastery,
                bonus: 0.0,
            },
            weapon_gap: gun.m_fAttGap,
            ep: p.m_EP.clone(),
            ..AttackParam::default()
        };
        let splash = match gun.m_nEffectGroup {
            5 => Splash::Flash { limit: gun.m_fAttackRange as i32, angle: GEN_CONE_ANGLE },
            4 | 6 => Splash::Area { radius: gun.m_fAttackRange as i32 },
            _ => Splash::Single,
        };
        let rule = CounterRule::Normal { near: gun.m_nWPType == 0 };
        let swing = self.resolve_attack(att, &param, splash, dst.pos, Some(dst), rule);
        self.set_attack_delay(slot, gun.m_nAttackDel as f32);
        self.reward_swing(slot, &swing, None, gate_out);

        let left = left.saturating_sub(gun.m_nNeedBt.clamp(0, i32::from(u16::MAX)) as u16);
        if let Some(slot_index) = self.players[idx].m_MountedUnitSlot {
            self.players[idx].m_UnitSlots[usize::from(slot_index)].m_dwBullet[arm] = if left == 0 {
                u32::MAX
            } else {
                join_unit_bullet(bullet_index, left)
            };
        }
        let mut body = vec![req.byWeaponPart];
        body.extend(left.to_le_bytes());
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(5, 22, body) });

        let frame = _attack_unit_result_zocl {
            dwAtterSerial: att.serial,
            byWeaponPart: req.byWeaponPart,
            wWeaponIndex: u16::from(part_index),
            wBulletIndex: bullet_index,
            byAttackPart: swing.first_part(),
            bCritical: swing.critical,
            DamList: swing.dam_list(),
        }
        .encode();
        self.report_attack(att, &swing, frame, gate_out);
        self.apply_swing(att, &swing, gate_out);
        Ok(())
    }

    /// Native: `pc_PlayAttack_SelfDestruction` (`[5, 25]`), five seconds after the class skill.
    pub(crate) fn self_destruct(
        &mut self,
        slot: u16,
        damage: f32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(att) = self.attacking_player(slot) else {
            return;
        };
        let p = &self.players[idx];
        let weapon = p.weapon_param(self.data_tables.as_deref());
        // The last failed check wins in the original.
        let code = p.foot_state_error().or_else(|| {
            matches!(weapon.kind, 10 | 11)
                .then_some(error::WEAPON)
                .or_else(|| self.in_town(&att).then_some(error::TOWN))
        });
        if let Some(code) = code {
            self.refuse_attack(slot, code, gate_out);
            return;
        }
        let power =
            p.m_EP.rate(rate::WEAPON_ATTACK_POINT) * p.m_EP.rate(rate::LAUNCHER_ATTACK) * damage;
        let af = weapon.ga.map(|af| (af as f32 * power) as i32);
        let param = AttackParam {
            min_af: af[0],
            max_af: af[1],
            min_sel: 30,
            max_sel: 50,
            rate: self.leader_rate(slot) * p.m_EP.rate(rate::GEN_ATTACK + 1),
            weapon_gap: weapon.gap,
            ep: p.m_EP.clone(),
            ..AttackParam::default()
        };
        self.break_stealth(slot);
        let splash = Splash::Area { radius: 110 };
        let swing = self.resolve_attack(&att, &param, splash, att.pos, None, CounterRule::Never);
        self.remove_help_by_state(slot, state::COUNTER, gate_out);
        self.reward_swing(slot, &swing, None, gate_out);
        let frame = _attack_selfdestruction_result_zocl {
            byAtterID: OBJ_ID_PLAYER,
            dwAtterSerial: att.serial,
            byAttackPart: swing.first_part(),
            wBulletIndex: NO_ITEM,
            bCritical: swing.critical,
            DamList: swing.dam_list(),
        }
        .encode_for_mode(self.cfg.wire_mode);
        self.report_attack(&att, &swing, frame, gate_out);
        self.apply_swing(&att, &swing, gate_out);

        let p = &mut self.players[idx];
        p.m_byMoveType = 0;
        (p.m_dwHP, p.m_dwFP, p.m_dwSP) = (1, 1, 1);
        self.SenseState(slot, gate_out);
        let mode = self.cfg.wire_mode;
        for frame in [
            _set_hp_inform_zocl { dwHP: 1 }.encode_for_mode(mode),
            RfFrame::new(17, 12, 1u16.to_le_bytes().to_vec()),
            _set_sp_inform_zocl { dwSP: 1 }.encode_for_mode(mode),
        ] {
            gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        }
    }
}

/// `(wBulletIndex, wLeftNum)` of `_unit_bullet_param`.
pub(crate) fn split_unit_bullet(raw: u32) -> (u16, u16) {
    (raw as u16, (raw >> 16) as u16)
}

pub(crate) fn join_unit_bullet(index: u16, left: u16) -> u32 {
    u32::from(index) | u32::from(left) << 16
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normal_attacks_and_skills_wait_for_each_other() {
        let mut c = AttackDelayChecker::default();
        let skill = DelayKind::Effect { code: 0, index: 3, mastery: 1 };
        assert!(c.check(0, 0, DelayKind::Normal));
        c.set(0, 1500);
        assert!(!c.check(1400, 0, DelayKind::Normal));
        // A skill only waits one second after a normal attack.
        assert!(c.check(1000, 0, skill));
        c.set(1000, 5000);
        assert!(!c.check(1999, 0, DelayKind::Normal));
        assert!(c.check(2000, 0, DelayKind::Normal));
        // Another skill of the same mastery waits for the whole delay, other skills one second.
        let same_mastery = DelayKind::Effect { code: 0, index: 4, mastery: 1 };
        let other = DelayKind::Effect { code: 0, index: 9, mastery: 2 };
        assert!(!c.check(5999, 0, same_mastery));
        assert!(c.check(2000, 0, other));
        assert!(c.check(6000, 0, same_mastery));
    }

    #[test]
    fn an_early_attack_does_not_shorten_the_next_delay() {
        let mut c = AttackDelayChecker::default();
        assert!(c.check(0, 200, DelayKind::Normal));
        c.set(0, 1000);
        assert!(!c.check(799, 200, DelayKind::Normal));
        assert!(c.check(800, 200, DelayKind::Normal));
        c.set(800, 1000);
        assert!(!c.check(1799, 200, DelayKind::Normal));
        assert!(c.check(1800, 200, DelayKind::Normal));
    }

    #[test]
    fn bullets_fit_by_letter() {
        assert!(bullet_fits("-1", "A"));
        assert!(bullet_fits("AB", "B"));
        assert!(!bullet_fits("AB", "C"));
        assert!(!effect_bullet_fits("-1", "A"));
        assert!(effect_bullet_fits("D", "A"));
        assert!(!effect_bullet_fits("D", "-1"));
    }

    #[test]
    fn unit_bullets_pack_like_the_native_struct() {
        assert_eq!(split_unit_bullet(join_unit_bullet(7, 500)), (7, 500));
    }
}
