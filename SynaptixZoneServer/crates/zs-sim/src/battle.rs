//! Characters as attackers and targets, target selection and `SetDamage`.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CAttack::AttackGen` (`.c:159415`), `AttackForce` (`.c:159713`), `AttackSkill` (`.c:161185`)
//! - target rules of `AreaDamageProc` (`.c:160497-160712`), the same in the two cone functions
//! - `CPlayer::GetDefFC` (`.c:58999`), `GetAvoidRate` (`.c:60207`), `CalcDefTol` (`.c:52341`)
//! - `CPlayer::SetDamage` (`.c:57956-58373`), `_check_dst_param_after_attack` (`.c:74920`)
//! - `CMapData::GetRaceTown` (`.c:169949`)
//!
//! Monsters, animus, towers, traps and players all attack through [`CMainThread::resolve_attack`].

#![allow(non_snake_case)]

use zs_data::GameDataTables;
use zs_protocol::chipwar_wire::{OBJ_ID_KEEPER, OBJ_ID_STONE};
use zs_protocol::combat_wire::{_alter_hp_inform_zocl, _stun_inform_zocl};
use zs_protocol::frame::RfFrame;
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::stat_uncap::_attack_dam_list_t_32;
use crate::personal_automine::OBJ_ID_AUTOMINE;
use zs_protocol::summon_wire::{OBJ_ID_ANIMUS, OBJ_ID_TOWER, OBJ_ID_TRAP};
use zs_protocol::MAX_PLAYER;

use crate::monster_ai::Provocation;
use crate::attack::{
    average_damage, random_part, AttackParam, Defender, PartDefence, ShieldDefence, Splash,
    DAMAGE_BLOCK, DAMAGE_COUNTER, PART_GRAVITY, PART_SHIELD,
};
use crate::chipwar::{HolyScene, NO_WAR_QUEST};
use crate::effect_param::{have, plus, rate, state};
use crate::mastery::{
    mastery_cum_after_attack, passes_mastery_level_gap, MASTERY_DEFENCE, MASTERY_SHIELD,
    MASTERY_SPECIAL, MASTERY_WEAPON,
};
use crate::monster::CMonster;
use crate::race_vote::PUNISH_FREE_TARGET;
use crate::{CMainThread, CPlayer, ClientGateCommand};

pub const OBJ_ID_PLAYER: u8 = 0;
/// `GetObjRace` of everything that belongs to no race.
pub const NO_RACE: u8 = 255;
/// Native `CAttack::AreaDamageProc` height limit.
const MAX_HEIGHT_GAP: f32 = 350.0;
/// `m_byDefMatCount`: at most two hits per second raise defence or shield mastery.
const DEFENCE_MASTERY_PER_SECOND: u8 = 2;

pub(crate) fn dist_3d(a: [f32; 3], b: [f32; 3]) -> f32 {
    let d: f32 = a.iter().zip(b).map(|(p, q)| (p - q) * (p - q)).sum();
    d.sqrt()
}

/// Native `GetSqrt`: distance on the ground plane.
pub(crate) fn dist_flat(a: [f32; 3], b: [f32; 3]) -> f32 {
    let (dx, dz) = (a[0] - b[0], a[2] - b[2]);
    (dx * dx + dz * dz).sqrt()
}

/// A character in the world, whatever its kind.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) struct Unit {
    pub id: u8,
    pub index: u16,
    pub serial: u32,
    pub race: u8,
    pub map: u16,
    pub layer: u16,
    pub pos: [f32; 3],
    pub old_pos: [f32; 3],
    pub width: f32,
    pub level: i32,
    /// `GetAttackDP`.
    pub attack_dp: i32,
    pub hp: u32,
    pub max_hp: u32,
    /// The player behind it: itself, or the master of an animus, tower or trap.
    pub owner: Option<u16>,
}

impl Unit {
    pub fn key(&self) -> (u8, u16) {
        (self.id, self.index)
    }

    /// On the same map and the same layer of it.
    pub fn is_with(&self, other: &Unit) -> bool {
        self.map == other.map && self.layer == other.layer
    }
}

/// One entry of `m_DamList`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) struct Hit {
    pub dst: Unit,
    pub part: usize,
    /// Damage, 0 for a miss, or [`DAMAGE_BLOCK`] / [`DAMAGE_COUNTER`].
    pub damage: i32,
    /// Extra damage of the weapon effect (`m_bActiveSucc`, `m_nActiveDamage`).
    pub active: Option<i32>,
}

/// Result of one attack (`CAttack` after `CalcAvgDamage`).
#[derive(Debug, Clone, Default)]
pub(crate) struct Swing {
    pub hits: Vec<Hit>,
    pub critical: bool,
    /// `m_bFailure`: nothing was really hit, so no EXP, no mastery, no buff break.
    pub failure: bool,
    /// Effect code and index of a skill; it decides how much a monster minds.
    pub effect: Option<(u8, u16)>,
    /// Targets whose shield did not count.
    pub unshielded: Vec<Unit>,
}

impl Swing {
    /// `bMustMiss` (`.c:154516`).
    pub fn missed(dst: Unit) -> Self {
        Self::new(vec![Hit { dst, part: 0, damage: 0, active: None }], false)
    }

    fn new(hits: Vec<Hit>, critical: bool) -> Self {
        let damages: Vec<i32> = hits.iter().map(|h| h.damage).collect();
        let failure = average_damage(&damages).is_none();
        Self { hits, critical, failure, effect: None, unshielded: Vec::new() }
    }

    pub fn dam_list(&self) -> Vec<_attack_dam_list_t_32> {
        self.hits
            .iter()
            .map(|h| _attack_dam_list_t_32 {
                byDstID: h.dst.id,
                dwDstSerial: h.dst.serial,
                dwDamage: h.damage as u32,
                bActive: u8::from(h.active.is_some_and(|d| d > 0)),
                dwActiveDamage: h.active.unwrap_or(0) as u32,
            })
            .collect()
    }

    pub fn first_part(&self) -> u8 {
        self.hits.first().map_or(0, |h| h.part as u8)
    }
}

/// `true` where a normal attack can be countered (`.c:159440-159490`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum CounterRule {
    /// Skill, force and boss attacks.
    Never,
    /// Normal attack; `near` is a near weapon.
    Normal { near: bool },
}

impl CPlayer {
    pub fn is_riding(&self) -> bool {
        self.m_MountedUnitSlot.is_some()
    }

    /// The MAU that the player drives.
    pub fn using_unit(&self) -> Option<&crate::mau_unit::UnitKeySlot> {
        self.m_UnitSlots.get(usize::from(self.m_MountedUnitSlot?))
    }

    /// Native: `CPlayer::CalcDPRate` (`.c:58777`).
    pub fn dp_rate(&self) -> f32 {
        let part = self.m_dwDP as f32 / self.m_dwMaxDP.max(1) as f32;
        (2.0 * part - 0.4).clamp(0.0, 1.0)
    }

    /// Native `m_fUnitPv_AttFc`, `m_fUnitPv_DefFc` (`.c:78243`, `.c:225018`): only the class with
    /// record 49 that started as record 45 drives a stronger MAU.
    pub(crate) fn unit_passive(&self) -> (f32, f32) {
        if self.m_wClassRecordIndex == 49 && self.m_wClassHistory[0] == 45 {
            (1.1, 1.6)
        } else {
            (1.0, 1.0)
        }
    }

    /// Whether an armour part or the shield protects: worn and usable.
    fn usable_part(&self, tables: &GameDataTables, slot: usize) -> Option<u16> {
        let item = self.m_dbEquip.m_pStorageList.get(slot).filter(|i| i.m_bLoad)?;
        self.is_effectable_equip(tables, item, self.m_EP.have(have::EQUIP_LEVEL))
            .then_some(item.m_wItemIndex)
    }

    /// `m_nTolValue` with the bonuses of `GetFireTol` ... `GetWindTol` (`.c:59292`).
    pub(crate) fn tolerance(&self, tables: Option<&GameDataTables>) -> [f32; 4] {
        let mut sum = [0i32; 4];
        if !self.is_riding() {
            for (item, t) in self.worn_items().filter_map(|i| Some((i, tables?))) {
                if item.m_byTableCode == 6 {
                    continue;
                }
                if let Some(proto) = t.get_item_proto(item.m_byTableCode, item.m_wItemIndex) {
                    for (dst, tol) in sum.iter_mut().zip(proto.elem_tol) {
                        *dst = (*dst as f32 + tol) as i32;
                    }
                }
            }
        }
        let flip = self.m_EP.state(state::TOLERANCE_POSITIVE);
        std::array::from_fn(|i| {
            let bonus = self.m_EP.plus(plus::TOLERANCE + i);
            let tol = ((sum[i] as f32 + bonus) * self.m_EP.rate(25 + i)) as i32;
            let tol = tol.clamp(-100, 100);
            (if flip && tol < 0 { -tol } else { tol }) as f32
        })
    }

    /// `boss`: the player leads the race. `destroyer`: broke the last holy stone.
    pub(crate) fn defender(
        &self,
        tables: Option<&GameDataTables>,
        boss: bool,
        destroyer: bool,
    ) -> Defender {
        let ep = &self.m_EP;
        let mut parts = [PartDefence::default(); 5];
        let mut shield = None;
        let mut def_skill = i32::from(self.m_pmMst.level(MASTERY_DEFENCE, 0));
        let mut def_rate = 1.0;
        let weaken = 1.0 - self.dp_rate();

        if let (Some(unit), Some(t)) = (self.using_unit(), tables) {
            let rows: Vec<_> = (0..6)
                .filter_map(|i| t.unit_part_row(i, unit.m_byPart[i]))
                .collect();
            let def: i32 = rows.iter().map(|r| r.m_nDefFc).sum();
            let frame = t.unit_frame_row(unit.m_byFrame).unwrap_or_default();
            parts = [PartDefence {
                def: def as f32 * self.unit_passive().1,
                gap: frame.m_fDefGap,
                facing: frame.m_fDefFacing,
            }; 5];
            def_skill = (0..2)
                .filter_map(|i| t.unit_part_row(i, unit.m_byPart[i]))
                .map(|r| r.m_nDefMastery)
                .sum();
        } else if let Some(t) = tables {
            for (i, part) in parts.iter_mut().enumerate() {
                let index = self.usable_part(t, i).unwrap_or_else(|| self.default_part(i));
                if let Some(row) = t.dfn_equip_row(i, index) {
                    *part = PartDefence {
                        def: row.m_fDefFc,
                        gap: row.m_fDefGap,
                        facing: row.m_fDefFacing,
                    };
                }
            }
            let two_handed = self
                .weapon_row(t)
                .is_some_and(|w| w.m_nFixPart == 100);
            if let Some(row) = self
                .usable_part(t, PART_SHIELD)
                .filter(|_| !two_handed)
                .and_then(|index| t.dfn_equip_row(PART_SHIELD, index))
            {
                let body: f32 = parts.iter().zip(PART_GRAVITY).map(|(p, g)| p.def * g).sum();
                let mastery = f32::from(self.m_pmMst.level(MASTERY_SHIELD, 0));
                shield = Some(ShieldDefence {
                    block: (mastery / 99.0 * 20.0 + 5.0) as i32
                        + ep.plus(plus::SHIELD_BLOCK) as i32,
                    def: (body + row.m_fDefFc) * ep.rate(17),
                    gap: row.m_fDefGap,
                    facing: row.m_fDefFacing,
                });
            }
            def_rate *= ep.rate(rate::DEFENCE) - ep.m_fTalik_DefencePoint * weaken;
        }
        def_rate *= ep.rate(33);
        if self.m_bSiegeMode {
            def_rate *= ep.rate(24);
        }
        if boss {
            def_rate *= 1.3;
        }
        if destroyer {
            def_rate *= 1.3;
        }
        Defender {
            is_player: true,
            level: i32::from(self.m_byLevel),
            def_skill,
            avoid: ep.plus(plus::AVOID) as i32 - (ep.m_fTalik_AvoidPoint * weaken) as i32,
            parts,
            shield,
            def_rate,
            tol: self.tolerance(tables),
            ep: ep.clone(),
            critical_tol: 0,
            moving: self.m_bMove,
        }
    }

    /// `GetDamageDP`: armour that wears the attacked part down.
    fn damage_dp(&self, tables: Option<&GameDataTables>, part: usize) -> i32 {
        if self.is_riding() {
            return 0;
        }
        tables
            .and_then(|t| t.dfn_equip_row(part, self.armour_index(part)))
            .map_or(0, |row| row.m_nDefence_DP)
    }

    /// `GetDamageLevel`.
    fn damage_level(&self, tables: Option<&GameDataTables>, part: usize) -> i32 {
        let item = self.m_dbEquip.m_pStorageList.get(part).filter(|i| i.m_bLoad);
        match (item, tables) {
            (Some(item), Some(t)) if !self.is_riding() => t
                .dfn_equip_row(part, item.m_wItemIndex)
                .map_or(1, |row| row.m_nLevelLim),
            _ => 1,
        }
    }
}

impl CMonster {
    /// `back`: hit from outside its view, which some monsters are weak against
    /// (`GetViewAngleCap`: 1 defence, 2 critical tolerance, 3 defence skill).
    pub(crate) fn defender(&self, back: bool) -> Defender {
        let row = &self.m_Row;
        let cap = |kind: i32| {
            if back && row.m_nViewAngleCap == kind {
                (100 - row.m_nCapacityValue.clamp(0, 100)) as f32 / 100.0
            } else {
                1.0
            }
        };
        let ep = self.m_EP.as_deref().cloned().unwrap_or_default();
        let gap = PartDefence {
            def: 0.0,
            gap: row.m_fDefGap,
            facing: row.m_fDefFacing,
        };
        let parts = self.m_fDefPart.map(|def| PartDefence { def, ..gap });
        // The monster shield blocks but adds no defence of its own (`.c:146454`).
        let shield = (row.m_nShieldBlock == 1).then_some(ShieldDefence {
            block: row.m_nBlockPer.min(100),
            def: self.m_fDefPart.iter().sum::<f32>() / 5.0,
            gap: row.m_fDefGap,
            facing: row.m_fDefFacing,
        });
        Defender {
            is_player: false,
            level: i32::from(self.m_byLevel),
            def_skill: (row.m_fDefSklUnit * cap(3)) as i32,
            avoid: 0,
            parts,
            shield,
            def_rate: ep.rate(rate::DEFENCE) * cap(1),
            tol: std::array::from_fn(|i| {
                (row.m_fTol[i] + ep.plus(plus::TOLERANCE + i)).clamp(-200.0, 200.0)
            }),
            critical_tol: (row.m_nCriticalTol as f32 * cap(2)) as i32,
            moving: self.m_bMove,
            ep,
        }
    }
}

/// A character whose five parts are all the same.
fn plain_defender(level: i32, def_skill: i32, def: f32, gap: f32, facing: f32, tol: [f32; 4]) -> Defender {
    Defender {
        level,
        def_skill,
        parts: [PartDefence { def, gap, facing }; 5],
        def_rate: 1.0,
        tol,
        ..Defender::default()
    }
}

impl CMainThread {
    /// Milliseconds since the server started, counted in simulation ticks.
    pub(crate) fn now_ms(&self) -> u64 {
        self.tick_count.saturating_mul(self.cfg.tick_interval_ms.max(1))
    }

    /// Native: `CCharacter::GetStealth(bInvisible)` (`.c:163300`) of a player.
    pub(crate) fn is_hidden(&self, slot: u16, invisible: bool) -> bool {
        let p = &self.players[usize::from(slot)];
        self.now_ms() >= p.m_u64RevealedUntilMs && p.m_EP.hidden(invisible)
    }

    /// A player in the world, `dead` ones only when asked for.
    pub(crate) fn player_unit(&self, index: u16, dead: bool) -> Option<Unit> {
        let tables = self.data_tables.as_deref();
        let p = self
            .players
            .get(usize::from(index))
            .filter(|p| p.m_bLoad && p.m_bMapIn && (p.m_bLive || dead))?;
        let width = match (p.using_unit(), tables) {
            (Some(u), Some(t)) => t.unit_frame_row(u.m_byFrame).map(|r| r.m_fWidth),
            (None, Some(t)) => t.player_character_row(p.m_byRaceCode).map(|r| r.m_fWidth),
            _ => None,
        };
        Some(Unit {
            id: OBJ_ID_PLAYER,
            index,
            serial: p.m_dwAvatorSerial,
            race: p.race_index(),
            map: p.m_wMapIndex,
            layer: p.m_wMapLayer,
            pos: p.m_fCurPos,
            old_pos: p.m_fOldPos,
            width: width.unwrap_or(6.0),
            level: i32::from(p.m_byLevel),
            attack_dp: p.attack_dp(tables),
            hp: p.m_dwHP,
            max_hp: p.m_dwMaxHP,
            owner: Some(index),
        })
    }

    /// Looks up a live character by the id and index that the client sends.
    pub(crate) fn unit(&self, id: u8, index: u16) -> Option<Unit> {
        let i = usize::from(index);
        let unit = match id {
            OBJ_ID_PLAYER => return self.player_unit(index, false),
            OBJ_ID_MONSTER => {
                let m = self.monsters.get(i).filter(|m| m.m_bLive)?;
                Unit {
                    id,
                    index,
                    serial: m.m_dwObjSerial,
                    race: NO_RACE,
                    map: m.m_wMapIndex,
                    layer: m.m_wMapLayer,
                    pos: m.m_fCurPos,
                    old_pos: m.m_fOldPos,
                    width: m.m_fWidth,
                    level: i32::from(m.m_byLevel),
                    attack_dp: m.m_Row.m_nAttack_DP,
                    hp: m.m_dwHP,
                    max_hp: m.m_dwMaxHP,
                    owner: None,
                }
            }
            OBJ_ID_ANIMUS => {
                let a = self.animus.get(i).filter(|a| a.m_bLive)?;
                Unit {
                    id,
                    index,
                    serial: a.m_dwObjSerial,
                    race: self.players.get(usize::from(a.m_wMasterSlot))?.race_index(),
                    map: a.m_wMapIndex,
                    layer: self.players[usize::from(a.m_wMasterSlot)].m_wMapLayer,
                    pos: a.m_fCurPos,
                    old_pos: a.m_fCurPos,
                    width: a.m_Row.m_nWidth as f32,
                    level: i32::from(a.m_byLevel),
                    attack_dp: a.m_Row.m_nAttack_DP,
                    hp: a.m_dwHP,
                    max_hp: a.m_dwMaxHP,
                    owner: Some(a.m_wMasterSlot),
                }
            }
            OBJ_ID_TOWER => {
                let g = self.guard_towers.get(i).filter(|g| g.m_bLive)?;
                Unit {
                    id,
                    index,
                    serial: g.m_dwObjSerial,
                    race: g.m_byRaceCode,
                    map: g.m_wMapIndex,
                    layer: g.m_wMapLayer,
                    pos: g.m_fCurPos,
                    old_pos: g.m_fCurPos,
                    width: g.m_Row.m_nWidth as f32,
                    level: g.m_Row.m_nLevel,
                    attack_dp: g.m_Row.m_nAttack_DP,
                    hp: g.m_dwHP,
                    max_hp: g.m_dwMaxHP,
                    owner: self.online_master(g.m_wMasterSlot, g.m_dwMasterSerial),
                }
            }
            OBJ_ID_TRAP => {
                let t = self.traps.get(i).filter(|t| t.m_bLive)?;
                Unit {
                    id,
                    index,
                    serial: t.m_dwObjSerial,
                    race: t.m_byRaceCode,
                    map: t.m_wMapIndex,
                    layer: t.m_wMapLayer,
                    pos: t.m_fCurPos,
                    old_pos: t.m_fCurPos,
                    width: crate::tower_trap::TRAP_WIDTH,
                    level: t.m_Row.m_nLevel,
                    attack_dp: t.m_Row.m_nAttack_DP,
                    hp: t.m_dwHP,
                    max_hp: t.m_Row.m_fMaxHP as u32,
                    owner: self.online_master(t.m_wMasterSlot, t.m_dwMasterSerial),
                }
            }
            OBJ_ID_AUTOMINE => {
                let m = self.personal_machine(index)?;
                Unit {
                    id,
                    index,
                    serial: m.serial,
                    race: self.players[i].race_index(),
                    map: m.map,
                    layer: m.layer,
                    pos: m.pos,
                    old_pos: m.pos,
                    width: 0.0,
                    level: 1,
                    attack_dp: 0,
                    hp: self.machine_hp(index),
                    max_hp: m.row.m_nMaxHP.max(0) as u32,
                    owner: Some(index),
                }
            }
            OBJ_ID_STONE => {
                let s = self.m_HolySys.m_Stones.get(i).filter(|s| s.m_bLive)?;
                Unit {
                    id,
                    index,
                    serial: s.m_dwObjSerial,
                    race: s.m_byRaceCode,
                    map: self.m_HolySys.m_wMapIndex,
                    layer: 0,
                    pos: s.m_fCurPos,
                    old_pos: s.m_fCurPos,
                    width: s.m_Row.m_fWidth,
                    level: s.m_Row.m_fLevel as i32,
                    attack_dp: 0,
                    hp: s.m_dwHP,
                    max_hp: s.m_dwMaxHP,
                    owner: None,
                }
            }
            OBJ_ID_KEEPER if i == 0 => {
                let k = Some(&self.m_HolySys.m_Keeper).filter(|k| k.m_bLive)?;
                Unit {
                    id,
                    index,
                    serial: k.m_dwObjSerial,
                    race: k.m_byMasterRace,
                    map: self.m_HolySys.m_wMapIndex,
                    layer: 0,
                    pos: k.m_fCurPos,
                    old_pos: k.m_fCurPos,
                    width: k.m_Row.m_fWidth,
                    level: k.m_Row.m_fLevel as i32,
                    attack_dp: k.m_Row.m_nAttack_DP,
                    hp: k.m_dwHP,
                    max_hp: k.m_dwMaxHP,
                    owner: None,
                }
            }
            _ => return None,
        };
        Some(unit)
    }

    /// The defence of `dst` against an attack that comes from `from`.
    pub(crate) fn defender_of(&self, dst: &Unit, from: [f32; 3]) -> Defender {
        let i = usize::from(dst.index);
        match dst.id {
            OBJ_ID_PLAYER => {
                let p = &self.players[i];
                p.defender(
                    self.data_tables.as_deref(),
                    self.is_race_boss(p),
                    self.is_stone_destroyer(p),
                )
            }
            OBJ_ID_MONSTER => {
                let m = &self.monsters[i];
                m.defender(!m.sees(from))
            }
            OBJ_ID_ANIMUS => {
                let a = &self.animus[i];
                let r = &a.m_Row;
                let guard = if a.m_byRole == crate::animus::ANIMUS_ROLE_GUARD {
                    self.players[usize::from(a.m_wMasterSlot)].m_EP.rate(30)
                } else {
                    1.0
                };
                plain_defender(
                    dst.level,
                    r.m_nDefSklUnit,
                    (r.m_nStdDefFc as f32 * guard).trunc(),
                    r.m_fDefGap,
                    r.m_fDefFacing,
                    r.m_nTol.map(|t| t as f32),
                )
            }
            OBJ_ID_TOWER => {
                let r = &self.guard_towers[i].m_Row;
                plain_defender(
                    dst.level,
                    r.m_nDefSklUnit,
                    r.m_nDefFc as f32,
                    r.m_fDefGap,
                    r.m_fDefFacing,
                    r.m_nTol.map(|t| t as f32),
                )
            }
            OBJ_ID_TRAP => {
                let r = &self.traps[i].m_Row;
                plain_defender(
                    dst.level,
                    r.m_nDefSklUnit,
                    r.m_nDefFc as f32,
                    r.m_fDefGap,
                    r.m_fDefFacing,
                    r.m_nTol.map(|t| t as f32),
                )
            }
            OBJ_ID_AUTOMINE => {
                let r = &self.players[i].m_APM.row;
                plain_defender(1, 1, r.m_nDefFc as f32, r.m_fDefGap, r.m_fDefFacing, [0.0; 4])
            }
            _ => {
                let r = if dst.id == OBJ_ID_STONE {
                    &self.m_HolySys.m_Stones[i].m_Row
                } else {
                    &self.m_HolySys.m_Keeper.m_Row
                };
                plain_defender(
                    dst.level,
                    r.m_fDefSklUnit as i32,
                    r.m_fStdDefFc.trunc(),
                    r.m_fDefGap,
                    r.m_fDefFacing,
                    r.m_fTol,
                )
            }
        }
    }

    pub(crate) fn is_stone_destroyer(&self, p: &CPlayer) -> bool {
        p.m_dwAvatorSerial != 0
            && (self.m_HolySys.m_dwDestroyerSerial == p.m_dwAvatorSerial
                || self.has_last_att_buff(p))
    }

    /// Native: `CMapData::GetRaceTown` (`.c:169949`): whose town the point is in.
    pub(crate) fn town_at(&self, map: u16, pos: [f32; 3], race: u8) -> Option<u8> {
        let map = self.maps.get(usize::from(map))?;
        let towns = map.m_pExtDummy_Town.as_ref()?;
        let own = Some(race).filter(|r| *r < 3);
        if map.m_pMapSet.m_nMapType == 2 {
            return own;
        }
        let i = (0..towns.mDummy.len()).find(|&i| towns.IsInBBox(i, pos))?;
        let name = towns.mDummy[i].mName.as_bytes();
        match name.first() {
            Some(b'b') => Some(0),
            Some(b'c') => Some(1),
            Some(b'a') => Some(2),
            _ if name.len() >= 4 && name[..4].eq_ignore_ascii_case(b"elan") => Some(3),
            _ => own,
        }
    }

    /// `IsInTown`. Towers and monsters never count as being in town (`.c:138378` area).
    pub(crate) fn in_town(&self, u: &Unit) -> bool {
        matches!(u.id, OBJ_ID_PLAYER | OBJ_ID_ANIMUS)
            && self.town_at(u.map, u.pos, u.race).is_some()
    }

    /// Nobody fights in a town, except with monsters (`IsAttackableInTown`).
    pub(crate) fn town_forbids(&self, att: &Unit, dst: &Unit) -> bool {
        att.id != OBJ_ID_MONSTER
            && dst.id != OBJ_ID_MONSTER
            && (self.in_town(att) || self.in_town(dst))
    }

    /// Whether `dst` is a target for harm (`true`) or for help (`false`); `None`: neither. In a
    /// guild battle the colour decides between players, and nobody outside takes part. A player in
    /// chaos mode fights everybody, and everybody may fight a player whom the race has punished
    /// (`.c:74160`, `.c:74240`, `.c:164343`, `.c:160383`).
    pub(crate) fn side_of(&self, att: &Unit, dst: &Unit) -> Option<bool> {
        let me = matches!(att.id, OBJ_ID_PLAYER | OBJ_ID_ANIMUS).then_some(att.owner).flatten();
        if let (Some(a), OBJ_ID_PLAYER) = (me, dst.id) {
            let (a, d) = (&self.players[usize::from(a)], &self.players[usize::from(dst.index)]);
            if a.m_bInGuildBattle || d.m_bInGuildBattle {
                return (a.m_bInGuildBattle && d.m_bInGuildBattle)
                    .then_some(a.m_byBattleColor != d.m_byBattleColor);
            }
        }
        if att.race == dst.race && att.key() != dst.key() {
            let master = |u: &Unit, id| (u.id == OBJ_ID_PLAYER || u.id == id).then_some(u.owner);
            let chaos = matches!(att.id, OBJ_ID_PLAYER | OBJ_ID_ANIMUS | OBJ_ID_TOWER)
                && att.owner.is_some_and(|o| self.is_chaos(o));
            let target = master(dst, OBJ_ID_ANIMUS).flatten().filter(|o| att.owner != Some(*o));
            if target.is_some_and(|t| chaos || self.is_punished(t, PUNISH_FREE_TARGET)) {
                return Some(true);
            }
        }
        Some(att.race != dst.race)
    }

    /// Native: `CAttack::IsCharInSector` rule of area attacks (`.c:160205`): the carrier of the
    /// stone neither gives nor gets area damage.
    fn area_reaches(&self, att: &Unit, dst: &Unit) -> bool {
        let carries = |u: &Unit| {
            u.id == OBJ_ID_PLAYER && self.players[usize::from(u.index)].m_bCarryingGravityStone
        };
        self.side_of(att, dst) == Some(true)
            && !(dst.id == OBJ_ID_PLAYER && (carries(att) || carries(dst)))
    }

    pub(crate) fn line_is_free(&self, map: u16, from: [f32; 3], to: [f32; 3]) -> bool {
        self.maps
            .get(usize::from(map))
            .is_none_or(|m| !m.m_Bsp.m_bLoaded || m.m_Bsp.CanYouGoThere(from, to))
    }

    /// Native: `IsBeDamagedAble` of each class.
    pub(crate) fn can_be_damaged(&self, dst: &Unit, att: &Unit) -> bool {
        match dst.id {
            OBJ_ID_MONSTER => {
                let race = self.monsters[usize::from(dst.index)].m_Row.m_nRaceCode;
                att.id != OBJ_ID_MONSTER
                    && (race == -1 || (race != 3 && i32::from(att.race) != race))
            }
            OBJ_ID_PLAYER => !self.players[usize::from(dst.index)].m_bNeverDie,
            OBJ_ID_TOWER => {
                matches!(att.id, OBJ_ID_PLAYER | OBJ_ID_ANIMUS)
                    && self.line_is_free(dst.map, att.pos, dst.pos)
            }
            OBJ_ID_STONE => {
                matches!(att.id, OBJ_ID_PLAYER | OBJ_ID_ANIMUS)
                    && self.m_HolySys.m_Scene == HolyScene::Battle
                    && att.owner.is_some_and(|o| {
                        self.players[usize::from(o)].m_War.m_byHSKQuestCode != NO_WAR_QUEST
                    })
                    && self.line_is_free(dst.map, att.pos, dst.pos)
            }
            OBJ_ID_KEEPER => self.m_HolySys.m_Keeper.m_bDamageAble,
            _ => true,
        }
    }

    /// Native: `IsBeAttackedAble(bFirst)`: `first` is a direct target, not one in an area.
    pub(crate) fn can_be_attacked(&self, dst: &Unit, first: bool) -> bool {
        let blocked = |ep: &crate::effect_param::EffectParam| {
            ep.state(state::STUN) || ep.state(state::SLEEP)
        };
        match dst.id {
            OBJ_ID_PLAYER => {
                let p = &self.players[usize::from(dst.index)];
                let ep = &p.m_EP;
                !(p.m_bObserver || blocked(ep) || first && ep.state(state::INVISIBLE))
            }
            OBJ_ID_MONSTER => self.monsters[usize::from(dst.index)]
                .m_EP
                .as_deref()
                .is_none_or(|ep| !blocked(ep)),
            _ => true,
        }
    }

    /// Everyone but the first target that an area attack may reach (`.c:160575-160640`).
    fn area_candidates(&self, att: &Unit, first: Option<(u8, u16)>) -> Vec<Unit> {
        let mut out = Vec::new();
        let mut push = |id: u8, index: u16| {
            if (id, index) == att.key() || Some((id, index)) == first {
                return;
            }
            let Some(dst) = self.unit(id, index).filter(|d| d.is_with(att)) else {
                return;
            };
            let own_animus = id == OBJ_ID_ANIMUS && Some(index) == att.owner;
            let cora_to_animus = att.id == OBJ_ID_PLAYER && att.race == 1 && id == OBJ_ID_ANIMUS;
            if self.area_reaches(att, &dst)
                && !own_animus
                && !cora_to_animus
                && (dst.pos[1] - att.pos[1]).abs() <= MAX_HEIGHT_GAP
                && self.can_be_attacked(&dst, false)
                && self.can_be_damaged(&dst, att)
                && !self.town_forbids(att, &dst)
            {
                out.push(dst);
            }
        };
        if att.id != OBJ_ID_MONSTER {
            for &m in &self.active_monster_slots {
                push(OBJ_ID_MONSTER, m);
            }
        }
        for (i, p) in self.players.iter().enumerate() {
            if p.m_bMapIn && p.m_wMapIndex == att.map {
                push(OBJ_ID_PLAYER, i as u16);
            }
        }
        for &a in &self.active_animus_slots {
            push(OBJ_ID_ANIMUS, a);
        }
        for &t in &self.active_tower_slots {
            push(OBJ_ID_TOWER, t);
        }
        for &t in &self.active_trap_slots {
            push(OBJ_ID_TRAP, t);
        }
        for (slot, p) in (0u16..).zip(&self.players) {
            if p.m_APM.installed {
                push(OBJ_ID_AUTOMINE, slot);
            }
        }
        if att.map == self.m_HolySys.m_wMapIndex {
            (0..3).for_each(|s| push(OBJ_ID_STONE, s));
            push(OBJ_ID_KEEPER, 0);
        }
        out
    }

    /// Runs one attack: counter, miss, damage of the first target and of everyone around it.
    /// Nothing is applied yet.
    pub(crate) fn resolve_attack(
        &mut self,
        att: &Unit,
        param: &AttackParam,
        splash: Splash,
        center: [f32; 3],
        first: Option<Unit>,
        counter: CounterRule,
    ) -> Swing {
        let one = |dst: Unit, part: usize, damage: i32| Hit { dst, part, damage, active: None };
        let first_def = first.map(|dst| (dst, self.defender_of(&dst, att.pos)));
        let mut hits = Vec::new();
        let mut unshielded = Vec::new();
        let matchless = att.id == OBJ_ID_PLAYER
            && self.players[usize::from(att.index)].m_bCheat_Matchless;
        let param = &AttackParam { by_player: att.id == OBJ_ID_PLAYER, ..param.clone() };

        if let Some((dst, def)) = &first_def {
            if matchless {
                // Native: `CAttack` (`.c:154495`, `159521`): matchless sets damage to target's current HP.
                let part = param.part.unwrap_or_else(|| random_part(&mut self.m_CombatRng));
                hits.push(one(*dst, part, dst.hp.min(i32::MAX as u32) as i32));
            } else {
                if let CounterRule::Normal { near } = counter {
                    if let Some(damage) = self.counter_damage(att, dst, def, near) {
                        return Swing::new(vec![one(*dst, 0, damage)], false);
                    }
                }
                let part = param.part.unwrap_or_else(|| random_part(&mut self.m_CombatRng));
                if param.misses(part, def, &mut self.m_CombatRng) {
                    return Swing::new(vec![one(*dst, part, 0)], false);
                }
                hits.push(one(*dst, part, 0));
            }
        }

        let rng = &mut self.m_CombatRng;
        let (point, critical) = if matchless {
            (0, false)
        } else {
            param.total_attack_point(first_def.as_ref().map(|(_, d)| d), rng)
        };
        if !matchless {
            if let (Some((_, def)), Some(hit)) = (&first_def, hits.first_mut()) {
                let (damage, ignored) = param.damage_point_told(point, hit.part, def, rng);
                hit.damage = damage;
                if ignored {
                    unshielded.push(hit.dst);
                }
                if hit.damage == DAMAGE_BLOCK {
                    hit.part = PART_SHIELD;
                }
            }
        }
        if splash != Splash::Single {
            for dst in self.area_candidates(att, first.map(|f| f.key())) {
                if hits.len() >= splash.max_targets() {
                    break;
                }
                let Some(mut share) = splash.share(att.pos, center, dst.pos, dst.width) else {
                    continue;
                };
                if matchless {
                    // Native area/flash/sector variants (`.c:160300-160930`).
                    let part = random_part(&mut self.m_CombatRng);
                    hits.push(one(dst, part, dst.hp.min(i32::MAX as u32) as i32));
                    continue;
                }
                if att.id == OBJ_ID_MONSTER {
                    // `ModifyMonsterAttFc` (`.c:156029`).
                    share = 1.0 - (1.0 - share) * 0.25;
                }
                let def = self.defender_of(&dst, att.pos);
                let rng = &mut self.m_CombatRng;
                let part = random_part(rng);
                let (damage, ignored) = param.damage_point_told(point, part, &def, rng);
                if ignored {
                    unshielded.push(dst);
                }
                if damage == DAMAGE_BLOCK {
                    hits.push(one(dst, PART_SHIELD, damage));
                } else if damage as f32 * share >= 1.0 {
                    hits.push(one(dst, part, (damage as f32 * share) as i32));
                }
            }
        }
        Swing { unshielded, ..Swing::new(hits, critical) }
    }

    /// `Some(-1)` when the target hits back instead, `Some(0)` when it only dodges.
    fn counter_damage(&mut self, att: &Unit, dst: &Unit, def: &Defender, near: bool) -> Option<i32> {
        let chance = def.ep.plus(plus::COUNTER);
        let lucky = chance > 0.0 && chance > self.m_CombatRng.next_range_u32(100) as f32;
        if !def.ep.state(state::COUNTER) && !lucky {
            return None;
        }
        if near && dst.id == OBJ_ID_PLAYER {
            let weapon = self.players[usize::from(dst.index)]
                .weapon_param(self.data_tables.as_deref());
            let range = weapon.range as f32 + att.width / 2.0 + def.ep.plus(plus::GEN_RANGE);
            if weapon.class == 0 && dist_flat(att.pos, dst.pos) <= range {
                return Some(DAMAGE_COUNTER);
            }
        }
        (chance > 0.0).then_some(0)
    }

    /// Applies every hit of a swing (`SetDamage` of each class).
    pub(crate) fn apply_swing(
        &mut self,
        att: &Unit,
        swing: &Swing,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        for dst in &swing.unshielded {
            self.send_attack_act_effect(1, att, dst, gate_out);
        }
        for hit in &swing.hits {
            if hit.damage == DAMAGE_COUNTER {
                self.send_attack_act_effect(0, att, &hit.dst, gate_out);
            }
            self.set_damage(hit, att, swing, gate_out);
        }
    }

    /// Native: `CCharacter::SendMsg_AttackActEffect` (`[5, 24]`, 11 bytes, `.c:164081`).
    /// Code 0: the target hits back. Code 1: the attacker ignored the shield.
    fn send_attack_act_effect(
        &self,
        code: u8,
        att: &Unit,
        dst: &Unit,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut body = vec![code, att.id];
        body.extend(att.serial.to_le_bytes());
        body.push(dst.id);
        body.extend(dst.serial.to_le_bytes());
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.sight_of(att),
            except_slot: None,
            frame: RfFrame::new(5, 24, body),
        });
    }

    fn set_damage(
        &mut self,
        hit: &Hit,
        att: &Unit,
        swing: &Swing,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let critical = swing.critical;
        let index = hit.dst.index;
        let damage = hit.damage + hit.active.unwrap_or(0);
        match hit.dst.id {
            OBJ_ID_PLAYER => {
                self.player_set_damage(index, damage, Some(att), hit.part, gate_out);
            }
            OBJ_ID_MONSTER => {
                let what = match swing.effect {
                    None => Provocation::Normal,
                    Some((code, index)) => {
                        Provocation::Effect { code, index, support: false, temp: false }
                    }
                };
                self.monster_set_damage(index, damage, att, critical, what, gate_out);
            }
            OBJ_ID_ANIMUS => self.animus_set_damage(index, damage, att, critical, gate_out),
            OBJ_ID_TOWER => self.tower_set_damage(index, damage, att, gate_out),
            OBJ_ID_TRAP => self.trap_set_damage(index, damage, gate_out),
            OBJ_ID_AUTOMINE => self.machine_set_damage(index, damage, gate_out),
            OBJ_ID_STONE if damage > 1 => {
                if let Some(owner) = att.owner {
                    self.apply_holy_stone_damage(index, owner, damage as u32, gate_out);
                }
            }
            OBJ_ID_KEEPER if damage > 1 => {
                self.apply_holy_keeper_damage(att, damage as u32, gate_out);
            }
            _ => {}
        }
    }

    /// Damage without an attacker (GM commands, bombs).
    pub fn apply_player_damage(
        &mut self,
        dst_slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let damage = damage.min(i32::MAX as u32) as i32;
        self.player_set_damage(dst_slot, damage, None, 0, gate_out)
    }

    /// Native: `CPlayer::SetDamage` (`.c:57956-58373`). Returns `true` when the player died.
    pub(crate) fn player_set_damage(
        &mut self,
        slot: u16,
        damage: i32,
        att: Option<&Unit>,
        part: usize,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLive {
            return false;
        }
        let rival = att.filter(|a| a.id == OBJ_ID_PLAYER && a.index != slot).copied();
        if let Some(rival) = rival.filter(|_| damage > 0) {
            let ep = &self.players[idx].m_EP;
            let reflect = (damage as f32 * ep.have(have::REFLECT)) as i32;
            let all_back = ep.have(have::REFLECT_ALL) != 0.0;
            if reflect > 0 || all_back {
                let back = if all_back { damage } else { reflect };
                self.player_set_damage(rival.index, back, None, 0, gate_out);
            }
            if all_back {
                return false;
            }
        }

        if let Some(rival) = rival {
            self.note_pvp_hit(rival.index, slot);
        }
        // Any hit ends hiding, flying and the counter stance.
        self.break_stealth(slot);
        self.break_cloak_booster(slot, gate_out);
        self.remove_help_by_state(slot, state::COUNTER, gate_out);

        if let Some(att) = att.filter(|_| !self.players[idx].is_riding()) {
            self.wear_down_defence_point(slot, damage, att, part, gate_out);
        }
        if damage == DAMAGE_COUNTER {
            if let Some(att) = att {
                self.counter_attack(slot, *att, gate_out);
            }
            return false;
        }
        if damage <= 0 {
            if damage == DAMAGE_BLOCK {
                if let Some(att) = att {
                    self.raise_defence_mastery(slot, att, MASTERY_SHIELD, gate_out);
                }
            }
            return false;
        }

        if self.players[idx].is_riding() {
            if !self.players[idx].m_bNeverDie {
                self.apply_mau_damage(slot, damage as u32, gate_out);
            }
        } else {
            self.lose_hit_points(slot, damage, gate_out);
        }
        let (hp, max_hp) = (self.players[idx].m_dwHP, self.players[idx].m_dwMaxHP);
        if let Some(att) = att {
            let heavy = damage as f32 / max_hp.max(1) as f32 >= 0.02;
            if heavy && hp > 0 && part != PART_SHIELD {
                self.raise_defence_mastery(slot, att, MASTERY_DEFENCE, gate_out);
            }
        }
        if hp == 0 {
            self.player_corpse(slot, att, gate_out);
            return true;
        }
        false
    }

    /// HP loss with the FP shield of state 22: twice the damage in FP, half of the rest in HP.
    fn lose_hit_points(&mut self, slot: u16, damage: i32, gate_out: &mut Vec<ClientGateCommand>) {
        let wire_mode = self.cfg.wire_mode;
        let p = &mut self.players[usize::from(slot)];
        let mut to_hp = damage as u32;
        if p.m_dwFP > 0 && p.m_EP.state(state::FP_SHIELD) {
            let to_fp = to_hp.saturating_mul(2);
            to_hp = to_fp.saturating_sub(p.m_dwFP) / 2;
            p.m_dwFP = p.m_dwFP.saturating_sub(to_fp);
            let fp = p.m_dwFP.min(u32::from(u16::MAX)) as u16;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: RfFrame::new(17, 12, fp.to_le_bytes().to_vec()),
            });
        }
        if to_hp > 0 && !p.m_bNeverDie {
            p.m_dwHP = p.m_dwHP.saturating_sub(to_hp);
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _alter_hp_inform_zocl { dwHP: p.m_dwHP }.encode_for_mode(wire_mode),
            });
        }
    }

    /// Defence points that a hit costs (`.c:58090-58150`), a third of it for a miss or block.
    fn wear_down_defence_point(
        &mut self,
        slot: u16,
        damage: i32,
        att: &Unit,
        part: usize,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let tables = self.data_tables.as_deref();
        let p = &self.players[usize::from(slot)];
        let part = part.min(PART_SHIELD);
        let gap = ((att.level - p.damage_level(tables, part) + 23) as f32 / 33.0 + 1.0) as i32;
        let wear = p.damage_dp(tables, part) * att.attack_dp / 2;
        let gap = gap.max(0) as f32;
        let mut loss = if att.id == OBJ_ID_PLAYER {
            ((6 + wear) as f32 * gap * 1.25) as i32
        } else {
            ((12 + wear) as f32 * gap) as i32
        };
        if damage <= 0 {
            loss /= 3;
        }
        if loss > 0 && p.m_dwDP > 0 {
            let p = &mut self.players[usize::from(slot)];
            p.m_dwDP = p.m_dwDP.saturating_sub(loss as u32);
            self.send_dp_inform(slot, gate_out);
        }
    }

    pub(crate) fn send_dp_inform(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let dp = self.players[usize::from(slot)].m_dwDP.min(u32::from(u16::MAX)) as u16;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(17, 114, dp.to_le_bytes().to_vec()),
        });
    }

    fn raise_defence_mastery(
        &mut self,
        slot: u16,
        att: &Unit,
        mastery: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let level = i32::from(self.players[idx].m_byLevel);
        let same_race = att.id == OBJ_ID_PLAYER && att.race == self.players[idx].race_index();
        let me = self.unit(OBJ_ID_PLAYER, slot);
        if same_race
            || !passes_mastery_level_gap(level, att.level)
            || me.is_none_or(|u| self.in_town(&u))
        {
            return;
        }
        let count = self.players[idx].m_byDefMatCount;
        self.players[idx].m_byDefMatCount = count.saturating_add(1);
        if count >= DEFENCE_MASTERY_PER_SECOND {
            return;
        }
        let mut cum = mastery_cum_after_attack(level, att.level);
        if mastery == MASTERY_DEFENCE {
            cum *= self.players[idx].defence_mastery_factor(self.data_tables.as_deref());
        }
        self.alter_stat(slot, mastery, 0, cum, crate::growth::StatReason::Use, gate_out);
        if mastery == MASTERY_DEFENCE {
            self.share_defence_mastery(slot, cum, gate_out);
        }
    }

    /// Shows a stagger. Native: `SendMsg_StunInform` (`[17, 16]`).
    pub(crate) fn send_stun_inform(
        &self,
        id: u8,
        index: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if let Some(u) = self.unit(id, index) {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.sight_of(&u),
                except_slot: None,
                frame: _stun_inform_zocl { byID: id, wIndex: index, dwSerial: u.serial }.encode(),
            });
        }
    }

    /// Effects of a landed player attack on both sides (`.c:74920`).
    pub(crate) fn check_dst_param_after_attack(
        &mut self,
        slot: u16,
        total: i32,
        dst: &Unit,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let gain = |drain: usize, scale: usize| {
            let rate = p.m_EP.rate(drain);
            (rate > 1.0).then(|| (total as f32 * (rate - 1.0) * p.m_EP.rate(scale)) as u32)
        };
        let (fp, hp, sp) = (gain(13, 19), gain(12, 18), gain(40, 20));
        if fp.or(hp).or(sp).is_some() {
            p.m_dwFP = p.m_dwFP.saturating_add(fp.unwrap_or(0)).min(p.m_dwMaxFP);
            p.m_dwHP = p.m_dwHP.saturating_add(hp.unwrap_or(0)).min(p.m_dwMaxHP);
            p.m_dwSP = p.m_dwSP.saturating_add(sp.unwrap_or(0)).min(p.m_dwMaxSP);
        }
        let ep = &self.players[usize::from(slot)].m_EP;
        let chance = ((ep.rate(5) - 1.0) * 100.0) as i32;
        let always = ep.state(state::STUN_ON_HIT);
        if fp.or(hp).or(sp).is_some() {
            self.send_recover(slot, gate_out);
        }
        if always || chance > self.m_CombatRng.next_range_u32(1000) as i32 {
            self.stun_unit(dst.id, dst.index, gate_out);
        }
    }

    /// Native `SetStun(1)`: only `CMonster` has one (`.c:146241`); it is empty for everybody else
    /// (`.c:165271`).
    pub(crate) fn stun_unit(&mut self, id: u8, index: u16, gate_out: &mut Vec<ClientGateCommand>) {
        if id != OBJ_ID_MONSTER {
            return;
        }
        let now = self.now_ms();
        let Some(m) = self.monsters.get_mut(usize::from(index)).filter(|m| m.m_bLive) else {
            return;
        };
        m.m_u64StunUntilMs = now + 1000 + m.m_Row.m_fCrtMoTime.max(0.0) as u64;
        m.m_bMove = false;
        self.send_stun_inform(id, index, gate_out);
    }

    /// `(weapon mastery class, index)` that the held weapon trains.
    pub(crate) fn weapon_mastery(weapon_type: i32, class: usize) -> (u8, usize) {
        if weapon_type == 7 {
            (MASTERY_SPECIAL, 0)
        } else {
            (MASTERY_WEAPON, class)
        }
    }
}
