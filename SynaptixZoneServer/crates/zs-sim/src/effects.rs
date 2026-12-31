//! Skills and forces that are not attacks: lasting effects, one-time effects and auras.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CCharacter::InsertSFContEffect` (`.c:162779`), `RemoveSFContEffect` (`.c:163010`),
//!   `UpdateSFCont` (`.c:163149`), `BreakStealth` (`.c:163360`)
//! - `CCharacter::AssistForce` (`.c:163390`), `AssistSkill` (`.c:163585`),
//!   `_GetAreaEffectMember` (`.c:164245`), `IsEffectableDst` (`.c:164531`)
//! - `CPlayer::pc_ForceRequest` (`.c:79677`), `skill_process` (`.c:80554`),
//!   `skill_process_for_aura` (`.c:80824`), `_pre_check_skill_gradelimit` (`.c:84017`),
//!   `UpdateAuraSFCont` (`.c:84168`)
//! - the one-time effects `CPlayer::SF_*` (`.c:81479-82940`), indexed by `g_TempEffectFunc`
//!   (`.c:31445`)
//!
//! Only area types 0 (one target) and 1 (area) appear in the 4.15 tables; types 2 and 3 give no
//! target in the original either (`.c:164521`).

#![allow(non_snake_case)]

use zs_data::native_rows::{EffectRow, SfUseRow};
use zs_data::GameDataTables;
use zs_protocol::combat_wire::{
    CalcEffectBit, _class_skill_request_clzo, _effect_add_inform_zocl, _effect_remove_inform_zocl,
    _effect_start_inform_zocl, _force_request_clzo, _force_result_one_zocl, _sf_result_other_zocl,
    _skill_result_one_zocl,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::combat_wire::{_CHRID, _set_hp_inform_zocl, _set_sp_inform_zocl};
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::social_wire::_party_member_upd;
use zs_protocol::summon_wire::OBJ_ID_TOWER;
use zs_protocol::MAX_PLAYER;

use crate::mount::{is_ride_effect, RIDE_MOUNT_SKILL_INDEX};
use crate::recall::RecallKind;
use crate::attack::AREA_LIMIT_RADIUS;
use crate::battle::{dist_flat, Swing, Unit, OBJ_ID_PLAYER};
use crate::combat::{
    is_booster_effect, GetSFLevel, _sf_continous, MAX_SF_CONT_SLOTS, SF_CONT_CODE_ASSIST,
    SF_CONT_CODE_DAMAGE,
};
use crate::effect_param::{cont_params_at_level, have, plus, rate, state, EffectParam};
use crate::growth::StatReason;
use crate::monster_ai::Provocation;
use crate::inventory::CLOAK_PART;
use crate::mastery::{MASTERY_FORCE, MASTERY_SKILL};
use crate::sf_rules::{EFFECT_BULLET, EFFECT_CLASS_SKILL, EFFECT_FORCE, EFFECT_SKILL};
use crate::{CMainThread, ClientGateCommand};

/// `m_wLastContEffect` of a character without effects.
pub const NO_EFFECT: u16 = 0xFFFF;
/// `BulletItemEffect.dat` code of the after effect of a nuclear bomb, which nothing removes early.
/// An attack shows a hidden player for this long (`.c:165216`).
const REVEALED_MS: u64 = 30_000;
const AFTER_EFFECT_CODE: &str = "17";
/// The same table: `.c:205549`.
const SNOW_EFFECT_CODE: &str = "16";
const SNOWBALL_EFFECT_CODE: &str = "15";
/// An effect may be cast again in the last tenth of its time.
const RECAST_PART: f32 = 0.1;
const AURA_INTERVAL_MS: u64 = 5000;
const SELF_DESTRUCT_DELAY_MS: u64 = 5000;
const AREA_EFFECT_TARGETS: usize = 30;
const MAX_HEIGHT_GAP: f32 = 350.0;
/// Range of the effects that turn monsters around the caster.
const TURN_MONSTER_RANGE: i32 = 200;
/// Skill classes (`_skill_fld::m_nClass`).
const SKILL_CLASS_FAR: i32 = 1;
const SKILL_CLASS_ITEM: i32 = 2;
const SKILL_CLASS_AURA: i32 = 4;
const SKILL_CLASS_RANK: i32 = 5;

/// `byErrCode` of `[17, 2]`, `[17, 5]` and `[17, 8]`.
pub mod error {
    pub const NO_FORCE: u8 = 1;
    pub const NO_TARGET: u8 = 2;
    pub const MASTERY: u8 = 3;
    pub const RACE: u8 = 4;
    pub const TARGET: u8 = 5;
    pub const GAUGE: u8 = 6;
    pub const SEALED: u8 = 7;
    pub const NO_EFFECT: u8 = 8;
    pub const DELAY: u8 = 9;
    pub const IMMUNE: u8 = 10;
    pub const WEAKER: u8 = 11;
    pub const STILL_RUNNING: u8 = 12;
    pub const NOT_RECEIVABLE: u8 = 13;
    pub const RIDING: u8 = 14;
    pub const CLASS_SKILL: u8 = 15;
    pub const CLASS: u8 = 16;
    pub const LOCKED: u8 = 17;
    pub const TOWN: u8 = 18;
    pub const POTION_EFFECT: u8 = 21;
    pub const NO_CLOAK: u8 = 22;
    pub const STONE_STATE: u8 = 24;
    pub const INVISIBLE: u8 = 25;
    pub const SELF_DESTRUCT: u8 = 26;
    pub const FLYING: u8 = 28;
    pub const GRADE: u8 = 34;
    pub const DISABLED: u8 = 21;
    pub const COMBAT_MODE: u8 = 13;
    pub const TOO_MANY_CURSES: u8 = 7;
    /// 29, 30 or 31: the monster got used to curses a little, more, or a lot.
    pub const RESISTS: u8 = 29;
    /// Same effect at the same level (`-13`).
    pub const SAME_EFFECT: u8 = 243;
    pub const FAILED: u8 = 255;
}

/// An effect that is about to be put on a character.
#[derive(Debug, Clone, Copy)]
struct NewEffect {
    code: u8,
    index: u16,
    level: u8,
    /// Seconds in the table, before any bonus.
    dur: u16,
    /// May be renewed at any time (`m_bCumulType`).
    cumulative: bool,
    aura: bool,
    /// The buff that an aura caster carries: casting again restarts its clock.
    aura_caster: bool,
    /// Index of [`AFTER_EFFECT_CODE`].
    after_effect: Option<u16>,
}

/// What [`place_effect`] decided.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Place {
    Refuse(u8),
    Restart(usize),
    /// `replaces`: a running effect has to go first. `trains`: `pbUpMty`.
    Put { at: usize, replaces: bool, trains: bool, count: i32 },
}

/// Native: the slot choice of `InsertSFContEffect` (`.c:162810-162940`).
fn place_effect(list: &[_sf_continous; MAX_SF_CONT_SLOTS], new: &NewEffect, now_sec: u32) -> Place {
    let left_part = |e: &_sf_continous| {
        let left = i64::from(e.m_wDurSec) - i64::from(now_sec.saturating_sub(e.m_dwStartSec));
        left as f32 / f32::from(new.dur)
    };
    let same = list.iter().position(|e| {
        e.m_bExist && e.m_byEffectCode == new.code && e.m_wEffectIndex == new.index
    });
    if let Some(at) = same {
        let old = &list[at];
        let part = left_part(old);
        if old.m_byLv > new.level {
            return Place::Refuse(error::WEAKER);
        }
        if !new.aura && old.m_byLv == new.level && part > RECAST_PART {
            return Place::Refuse(error::SAME_EFFECT);
        }
        if new.aura_caster {
            return Place::Restart(at);
        }
        if !new.cumulative && old.m_wDurSec > 0 && part > RECAST_PART {
            return Place::Refuse(error::STILL_RUNNING);
        }
        // The removed entry is the first free one only when nothing before it is free.
        let at = list.iter().position(|e| !e.m_bExist).map_or(at, |free| free.min(at));
        return Place::Put { at, replaces: false, trains: true, count: old.m_nCumulCounter + 1 };
    }
    if let Some(at) = list.iter().position(|e| !e.m_bExist) {
        return Place::Put { at, replaces: false, trains: true, count: 1 };
    }
    let is_after = |e: &_sf_continous| {
        e.m_byEffectCode == EFFECT_BULLET && Some(e.m_wEffectIndex) == new.after_effect
    };
    let at = (0..list.len())
        .filter(|&i| !is_after(&list[i]))
        .min_by_key(|&i| list[i].m_dwEffSerial)
        .unwrap_or(0);
    let trains = list[at].m_wDurSec == 0 || left_part(&list[at]) <= RECAST_PART;
    Place::Put { at, replaces: true, trains, count: 1 }
}

/// The effect that was added last: native `m_wLastContEffect`.
fn newest_effect(lists: &[[_sf_continous; MAX_SF_CONT_SLOTS]; 2]) -> u16 {
    lists
        .iter()
        .flatten()
        .filter(|e| e.m_bExist)
        .max_by_key(|e| e.m_dwEffSerial)
        .map_or(NO_EFFECT, |e| CalcEffectBit(u16::from(e.m_byEffectCode), e.m_wEffectIndex))
}

/// Native: `IsUsableTempEffectAtStoneState` (`.c:167366`).
fn works_on_stone(kind: i32) -> bool {
    matches!(kind, 5 | 7..=14 | 28)
}

pub(crate) fn chr_id(u: &Unit) -> _CHRID {
    _CHRID { byID: u.id, wIndex: u.index, dwSerial: u.serial }
}

/// Everything one cast needs from the tables.
pub(crate) struct Cast {
    code: u8,
    index: u16,
    level: u8,
    row: SfUseRow,
    eff: EffectRow,
}

impl Cast {
    pub(crate) fn load(tables: &GameDataTables, code: u8, index: u16) -> Option<Self> {
        let row = tables.sf_use_row(code, index)?;
        let eff = tables.effect_row(code, index)?;
        Some(Self { code, index, level: 1, row, eff })
    }

    pub(crate) fn with_level(self, level: u8) -> Self {
        Self { level, ..self }
    }

    pub(crate) fn harmful(&self) -> bool {
        self.eff.m_nContEffectType == 0
    }

    fn list(&self) -> Option<usize> {
        match self.eff.m_nContEffectType {
            0 => Some(SF_CONT_CODE_DAMAGE),
            1 => Some(SF_CONT_CODE_ASSIST),
            _ => None,
        }
    }

    fn at_level<T: Copy>(&self, values: &[T; 7]) -> T {
        values[usize::from(self.level.clamp(1, 7)) - 1]
    }

    fn is_aura(&self) -> bool {
        self.code == EFFECT_SKILL && self.row.m_nClass == SKILL_CLASS_AURA
    }
}

/// Target flags of `m_strActableDst`.
fn dst_allowed(flags: &str, at: usize) -> bool {
    flags.as_bytes().get(at) == Some(&b'1')
}

impl CMainThread {
    fn after_effect_index(&self) -> Option<u16> {
        self.bullet_effect(AFTER_EFFECT_CODE)
    }

    /// Row of `BulletItemEffect.dat` with this code.
    fn bullet_effect(&self, code: &str) -> Option<u16> {
        let table = self.data_tables.as_deref()?.m_tblEffectData.get(usize::from(EFFECT_BULLET))?;
        table.GetRecordByCode(code).and_then(|(i, _)| u16::try_from(i).ok())
    }

    /// Native: `CCharacter::IsEffectableDst` (`.c:164531`).
    /// Chaos mode and punished players are part of [`Self::side_of`].
    fn effectable_dst(&self, caster: &Unit, flags: &str, dst: &Unit) -> bool {
        let side = self.side_of(caster, dst);
        let carries = dst.id == OBJ_ID_PLAYER
            && self.players[usize::from(dst.index)].m_bCarryingGravityStone;
        let (same_race, enemy) =
            (side == Some(false) && !carries, side == Some(true) && !carries);
        (dst_allowed(flags, 0) && caster.key() == dst.key())
            || (dst_allowed(flags, 1) && same_race)
            || (dst_allowed(flags, 2) && enemy && dst.id != OBJ_ID_MONSTER)
            || (dst_allowed(flags, 3) && dst.id == OBJ_ID_MONSTER)
    }

    fn effects_of(&self, u: &Unit) -> Option<&EffectParam> {
        match u.id {
            OBJ_ID_PLAYER => Some(&self.players[usize::from(u.index)].m_EP),
            OBJ_ID_MONSTER => self.monsters[usize::from(u.index)].m_EP.as_deref(),
            _ => None,
        }
    }

    fn has_state(&self, u: &Unit, index: usize) -> bool {
        self.effects_of(u).is_some_and(|ep| ep.state(index))
    }

    /// `IsRecvableContEffect` (`.c:60165`, `.c:146521`): nothing else takes lasting effects.
    fn takes_lasting_effect(&self, u: &Unit) -> bool {
        let riding =
            u.id == OBJ_ID_PLAYER && self.players[usize::from(u.index)].is_riding();
        matches!(u.id, OBJ_ID_PLAYER | OBJ_ID_MONSTER)
            && !riding
            && !self.has_state(u, state::STUN)
            && !self.has_state(u, state::SLEEP)
    }

    /// Native: `_GetAreaEffectMember` (`.c:164245`): everybody in a circle around `center`, the
    /// first target not included.
    fn area_effect_members(
        &self,
        caster: &Unit,
        center: &Unit,
        flags: &str,
        benefit: bool,
        radius: i32,
    ) -> Vec<Unit> {
        let players = (0..MAX_PLAYER as u16)
            .filter(|&i| {
                let p = &self.players[usize::from(i)];
                p.m_bMapIn && p.m_bLive && p.m_wMapIndex == center.map
            })
            .map(|i| (OBJ_ID_PLAYER, i));
        let monsters = self
            .active_monster_slots
            .iter()
            .filter(|_| dst_allowed(flags, 3))
            .map(|&i| (OBJ_ID_MONSTER, i));
        players
            .chain(monsters)
            .filter(|key| *key != center.key())
            .filter_map(|(id, index)| self.unit(id, index))
            .filter(|d| d.is_with(center) && (d.pos[1] - center.pos[1]).abs() <= MAX_HEIGHT_GAP)
            .filter(|d| (dist_flat(d.pos, center.pos) - d.width / 2.0) as i32 <= radius)
            .filter(|d| self.effectable_dst(caster, flags, d))
            .filter(|d| {
                if benefit {
                    self.side_of(caster, d) == Some(false)
                } else {
                    self.side_of(caster, d) == Some(true)
                        && !self.town_forbids(caster, d)
                        && self.can_be_damaged(d, caster)
                }
            })
            .take(AREA_EFFECT_TARGETS - 1)
            .collect()
    }

    /// The first part of `CMonster::InsertSFContEffect` (`.c:146895-146960`).
    fn monster_resists(&mut self, m: u16, harmful: bool) -> Result<(), u8> {
        let roll = self.m_CombatRng.next_range_u32(100) as i32;
        let mon = &self.monsters[usize::from(m)];
        let curses = mon
            .m_SFCont
            .as_deref()
            .map_or(0, |l| l[SF_CONT_CODE_DAMAGE].iter().filter(|e| e.m_bExist).count());
        if self.data_tables.is_some() && curses >= mon.curse_limit() {
            return Err(error::TOO_MANY_CURSES);
        }
        let chance = mon.m_Curses.chance;
        if !harmful || (chance * 100.0) as i32 > roll {
            return Ok(());
        }
        Err(match chance {
            c if c > 0.7 && c <= 1.0 => error::RESISTS,
            c if c > 0.35 && c <= 0.7 => error::RESISTS + 1,
            _ => error::RESISTS + 2,
        })
    }

    /// Puts a lasting effect on a player or monster. `Ok(trains)` or the error code.
    fn insert_effect(
        &mut self,
        dst: &Unit,
        cast: &Cast,
        caster: Option<u16>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<bool, u8> {
        let list = cast.list().ok_or(error::NO_EFFECT)?;
        let after_effect = self.after_effect_index();
        let ep = self.effects_of(dst).cloned().unwrap_or_default();
        let harmful = list == SF_CONT_CODE_DAMAGE;
        if harmful
            && ep.plus(plus::DEBUFF_IMMUNE) > 0.0
            && cast.code != EFFECT_BULLET
            && Some(cast.index) != after_effect
        {
            return Err(error::IMMUNE);
        }
        let mut dur =
            cast.at_level(&cast.eff.m_nContEffectSec).clamp(0, i32::from(u16::MAX)) as u16;
        let is_monster = dst.id == OBJ_ID_MONSTER;
        if is_monster {
            self.monster_resists(dst.index, harmful)?;
            // Monsters have their own times (`_GetMonsterContTime`).
            if let Some(t) = self.data_tables.as_deref() {
                dur = t.monster_set_ini.monster_effect_secs(cast.code, cast.level);
            }
        }
        let aura = cast.is_aura() && dst.id == OBJ_ID_PLAYER;
        let new = NewEffect {
            code: cast.code,
            index: cast.index,
            level: cast.level,
            dur,
            cumulative: cast.row.m_bCumulType != 0 && !is_monster,
            aura,
            aura_caster: aura && cast.eff.m_strRangeEffCode.starts_with("-1"),
            after_effect,
        };
        let now_sec = zs_db::current_unix_u32();
        let d = usize::from(dst.index);
        let lists = match dst.id {
            OBJ_ID_PLAYER if aura => &mut self.players[d].m_SFContAura,
            OBJ_ID_PLAYER => &mut self.players[d].m_SFCont,
            _ => self.monsters[d].m_SFCont.get_or_insert_with(Default::default),
        };
        let (at, replaces, trains, count) = match place_effect(&lists[list], &new, now_sec) {
            Place::Refuse(code) => return Err(code),
            Place::Restart(at) => {
                lists[list][at].m_dwStartSec = now_sec;
                return Ok(true);
            }
            Place::Put { at, replaces, trains, count } => (at, replaces, trains, count),
        };
        let serial = lists.iter().flatten().map(|e| e.m_dwEffSerial).max().unwrap_or(0);
        let same = lists[list].iter().position(|e| {
            e.m_bExist && e.m_byEffectCode == new.code && e.m_wEffectIndex == new.index
        });
        if let Some(old) = same.or(replaces.then_some(at)) {
            self.remove_effect(dst.id, dst.index, list, old, aura, gate_out);
        }

        let mut time = f32::from(dur);
        if harmful && cast.code == EFFECT_FORCE {
            time *= ep.rate(rate::DEBUFF_TIME);
        }
        time = time.trunc().min(f32::from(dur) * 2.0);
        if harmful {
            time *= 1.0 - ep.have(have::DEBUFF_SHORTER);
        }
        let time = time.clamp(0.0, f32::from(u16::MAX)) as u16;
        let by = caster.map(|c| &self.players[usize::from(c)]);
        let (by_serial, by_name) = by
            .map(|p| (p.m_dwAvatorSerial, p.m_wszAvatorName.clone()))
            .unwrap_or_default();
        let entry = _sf_continous {
            m_bExist: true,
            m_byEffectCode: cast.code,
            m_wEffectIndex: cast.index,
            m_byLv: cast.level.max(1),
            m_dwStartSec: now_sec,
            m_wDurSec: time,
            m_dwEffSerial: serial.wrapping_add(1),
            m_nCumulCounter: count,
            m_dwPlayerSerial: by_serial,
            m_wszPlayerName: by_name,
            m_Params: cont_params_at_level(
                self.data_tables.as_deref(),
                cast.code,
                cast.index,
                cast.level,
            ),
        };
        if dst.id == OBJ_ID_MONSTER {
            let m = &mut self.monsters[d];
            if let Some(lists) = m.m_SFCont.as_mut() {
                lists[list][at] = entry;
            }
            m.rebuild_effects();
            m.m_Curses.alter(-0.05);
            self.monster_says(dst.index, crate::monster_think::say::CURSED, None);
            return Ok(trains);
        }

        let bit = CalcEffectBit(u16::from(cast.code), cast.index);
        gate_out.push(ClientGateCommand::SendFrame {
            slot: dst.index,
            frame: _effect_add_inform_zocl {
                byLv: entry.m_byLv,
                wEffectCode: bit,
                wDurSec: time,
                dwPlayerSerial: entry.m_dwPlayerSerial,
                wszPlayerName: entry.m_wszPlayerName.clone(),
            }
            .encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: dst.index,
            frame: _effect_start_inform_zocl { byLv: entry.m_byLv, wEffectCode: bit, wDurSec: time }
                .encode(),
        });
        let upd = _party_member_upd::Effect(0, bit, entry.m_byLv);
        let p = &mut self.players[d];
        if aura {
            p.m_SFContAura[list][at] = entry;
        } else {
            p.m_SFCont[list][at] = entry;
        }
        self.refresh_vitals_after_equip_change(dst.index, gate_out);
        self.send_party_member_upd(dst.index, upd, gate_out);
        if list == SF_CONT_CODE_ASSIST && is_booster_effect(true, cast.code, cast.index) {
            // Native `CEquipItemSFAgent::SetSFCont(7, effect)` (`.c:130752`).
            self.players[d].m_byMoveType = 2;
            self.SenseState(dst.index, gate_out);
        }
        if list == SF_CONT_CODE_ASSIST && is_ride_effect(cast.code, cast.index) {
            self.resend_move(dst.index, gate_out);
        }
        Ok(trains)
    }

    /// Native: `CCharacter::RemoveSFContEffect` (`.c:163010`).
    pub(crate) fn remove_effect(
        &mut self,
        id: u8,
        index: u16,
        list: usize,
        at: usize,
        aura: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let i = usize::from(index);
        if list >= 2 || at >= MAX_SF_CONT_SLOTS {
            return false;
        }
        if id == OBJ_ID_MONSTER {
            let Some(m) = self.monsters.get_mut(i) else { return false };
            let Some(e) = m.m_SFCont.as_mut().map(|l| &mut l[list][at]).filter(|e| e.m_bExist)
            else {
                return false;
            };
            *e = _sf_continous::default();
            m.rebuild_effects();
            return true;
        }
        let Some(p) = self.players.get_mut(i).filter(|_| id == OBJ_ID_PLAYER) else {
            return false;
        };
        let lists = if aura { &mut p.m_SFContAura } else { &mut p.m_SFCont };
        if !lists[list][at].m_bExist {
            return false;
        }
        let old = std::mem::take(&mut lists[list][at]);
        let bit = CalcEffectBit(u16::from(old.m_byEffectCode), old.m_wEffectIndex);
        gate_out.push(ClientGateCommand::SendFrame {
            slot: index,
            frame: _effect_remove_inform_zocl {
                wEffectCode: bit,
                dwPlayerSerial: p.m_dwAvatorSerial,
            }
            .encode(),
        });
        self.refresh_vitals_after_equip_change(index, gate_out);
        let upd = _party_member_upd::Effect(1, bit, old.m_byLv);
        self.send_party_member_upd(index, upd, gate_out);
        if list == SF_CONT_CODE_ASSIST
            && is_booster_effect(true, old.m_byEffectCode, old.m_wEffectIndex)
        {
            self.end_booster_flight(index, gate_out);
        }
        if list == SF_CONT_CODE_ASSIST && is_ride_effect(old.m_byEffectCode, old.m_wEffectIndex) {
            self.resend_move(index, gate_out);
        }
        true
    }

    /// Removes every running effect that `pick` wants. Returns how many went.
    fn remove_effects_where(
        &mut self,
        u: (u8, u16),
        list: usize,
        pick: impl Fn(&_sf_continous) -> bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> usize {
        let i = usize::from(u.1);
        let lists = match u.0 {
            OBJ_ID_PLAYER => self.players.get(i).map(|p| &p.m_SFCont),
            OBJ_ID_MONSTER => self.monsters.get(i).and_then(|m| m.m_SFCont.as_deref()),
            _ => None,
        };
        let found: Vec<usize> = lists.map_or_else(Vec::new, |l| {
            (0..MAX_SF_CONT_SLOTS).filter(|&k| l[list][k].m_bExist && pick(&l[list][k])).collect()
        });
        for &at in &found {
            self.remove_effect(u.0, u.1, list, at, false, gate_out);
        }
        found.len()
    }

    /// Removes the effect that started last among those that `pick` wants.
    fn remove_latest_effect(
        &mut self,
        u: &Unit,
        list: usize,
        pick: impl Fn(&_sf_continous) -> bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let i = usize::from(u.index);
        let lists = match u.id {
            OBJ_ID_PLAYER => Some(&self.players[i].m_SFCont),
            OBJ_ID_MONSTER => self.monsters[i].m_SFCont.as_deref(),
            _ => None,
        };
        let latest = lists.and_then(|l| {
            (0..MAX_SF_CONT_SLOTS)
                .filter(|&k| l[list][k].m_bExist && pick(&l[list][k]))
                .max_by_key(|&k| (l[list][k].m_dwStartSec, std::cmp::Reverse(k)))
        });
        latest.is_some_and(|at| self.remove_effect(u.id, u.index, list, at, false, gate_out))
    }

    /// Native: `RemoveSFContHelpByEffect(2, state)` (`.c:163078`).
    pub(crate) fn remove_help_by_state(
        &mut self,
        slot: u16,
        state_index: usize,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.players[usize::from(slot)].m_EP.state(state_index) {
            return;
        }
        let gives = |e: &_sf_continous| {
            e.m_Params.iter().any(|p| p.code == 2 && usize::from(p.index) == state_index)
        };
        self.remove_effects_where((OBJ_ID_PLAYER, slot), SF_CONT_CODE_ASSIST, gives, gate_out);
    }

    /// Native: `CPlayer::TakeGravityStone`: every helpful effect ends.
    pub(crate) fn remove_help_effects(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        self.remove_effects_where((OBJ_ID_PLAYER, slot), SF_CONT_CODE_ASSIST, |_| true, gate_out);
    }

    /// Native: `BreakStealth` (`.c:163375`) sets `m_bBreakTranspar`, and the player's loop then
    /// removes the effects that hide (`.c:51280` area).
    pub(crate) fn break_stealth(&mut self, slot: u16) {
        self.players[usize::from(slot)].m_u64RevealedUntilMs = self.now_ms() + REVEALED_MS;
    }

    /// Native: `SFContInit` (`.c:163376`): a dead player loses every effect; the client clears its
    /// own list, so only the people around are told.
    pub(crate) fn clear_effects_on_death(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        let flying = p.booster_effect_slot().is_some();
        p.clear_all_sfcont();
        p.m_wLastContEffect = NO_EFFECT;
        if flying {
            p.m_byMoveType = 1;
        }
        self.players[usize::from(slot)].recalc_max_vitals(self.data_tables.as_deref());
        self.send_last_effect(OBJ_ID_PLAYER, slot, NO_EFFECT, gate_out);
    }

    /// Removes both lists and the auras, for example at a class reset.
    pub(crate) fn remove_all_effects(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        for list in 0..2 {
            for at in 0..MAX_SF_CONT_SLOTS {
                self.remove_effect(OBJ_ID_PLAYER, slot, list, at, false, gate_out);
                self.remove_effect(OBJ_ID_PLAYER, slot, list, at, true, gate_out);
            }
        }
    }

    /// Native: `SendMsg_LastEffectChangeInform` (`[17, 17]`, `.c:164058`): how the people around see
    /// the newest effect of a character.
    fn send_last_effect(
        &self,
        id: u8,
        index: u16,
        effect: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let i = usize::from(index);
        let (serial, recipients) = if id == OBJ_ID_MONSTER {
            let m = &self.monsters[i];
            (m.m_dwObjSerial, self.gather_map_aoi(m.m_wMapIndex, m.m_wMapLayer, m.m_fCurPos))
        } else {
            let p = &self.players[i];
            let seen = self.gather_entity_aoi(p.m_wMapIndex, p.m_fCurPos, Some(index));
            (p.m_dwAvatorSerial, seen)
        };
        let mut body = vec![id];
        body.extend(serial.to_le_bytes());
        body.extend(effect.to_le_bytes());
        gate_out.push(ClientGateCommand::CircleReport {
            recipients,
            except_slot: None,
            frame: RfFrame::new(17, 17, body),
        });
    }

    /// Once per second. Native: `UpdateSFCont` (`.c:163149`) and `UpdateAuraSFCont` (`.c:84168`).
    pub fn UpdateSFCont_AllPlayers(
        &mut self,
        now_sec: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        type Lists = [[_sf_continous; MAX_SF_CONT_SLOTS]; 2];
        let over = |lists: &Lists| -> Vec<(usize, usize)> {
            let mut out = Vec::new();
            for (list, effects) in lists.iter().enumerate() {
                for (at, e) in effects.iter().enumerate() {
                    let gone = now_sec.saturating_sub(e.m_dwStartSec) >= u32::from(e.m_wDurSec);
                    if e.m_bExist && gone {
                        out.push((list, at));
                    }
                }
            }
            out
        };
        for i in 0..self.players.len() {
            let p = &self.players[i];
            if !p.m_bLoad || !p.m_bLive {
                continue;
            }
            let slot = i as u16;
            let (ended, auras) = (over(&p.m_SFCont), over(&p.m_SFContAura));
            for (list, at) in ended {
                self.remove_effect(OBJ_ID_PLAYER, slot, list, at, false, gate_out);
            }
            for (list, at) in auras {
                self.remove_effect(OBJ_ID_PLAYER, slot, list, at, true, gate_out);
            }
            let p = &mut self.players[i];
            let newest = newest_effect(&p.m_SFCont);
            if std::mem::replace(&mut p.m_wLastContEffect, newest) != newest {
                self.send_last_effect(OBJ_ID_PLAYER, slot, newest, gate_out);
            }
        }
        for slot in self.active_monster_slots.clone() {
            let m = &self.monsters[usize::from(slot)];
            let Some(lists) = m.m_SFCont.as_deref() else {
                continue;
            };
            for (list, at) in over(lists) {
                self.remove_effect(OBJ_ID_MONSTER, slot, list, at, false, gate_out);
            }
            let m = &mut self.monsters[usize::from(slot)];
            let newest = m.m_SFCont.as_deref().map_or(NO_EFFECT, newest_effect);
            if newest == NO_EFFECT {
                m.m_SFCont = None;
            }
            if std::mem::replace(&mut m.m_wLastContEffect, newest) != newest {
                self.send_last_effect(OBJ_ID_MONSTER, slot, newest, gate_out);
            }
        }
    }

    /// Timers that need more than a second of precision: auras and self-destruction.
    pub(crate) fn tick_effect_timers(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for i in 0..self.players.len() {
            let p = &mut self.players[i];
            if !p.m_bLoad {
                continue;
            }
            let slot = i as u16;
            if let Some((_, damage)) = p.m_SelfDestruct.filter(|(due, _)| *due <= now) {
                p.m_SelfDestruct = None;
                self.self_destruct(slot, damage, gate_out);
            }
            if self.players[i].m_u64NextAuraMs.is_some_and(|due| due <= now) {
                self.renew_auras(slot, gate_out);
            }
        }
    }

    fn renew_auras(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let i = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else {
            return;
        };
        let running: Vec<(usize, usize, u16)> = self.players[i]
            .m_SFContAura
            .iter()
            .enumerate()
            .flat_map(|(list, l)| l.iter().enumerate().map(move |(at, e)| (list, at, e)))
            .filter(|(_, _, e)| e.m_bExist)
            .map(|(list, at, e)| (list, at, e.m_wEffectIndex))
            .collect();
        // `.c:84222`: chaos and a sentence of the race end every aura.
        let outlaw = self.players[i].m_ChaosUntil.is_some_and(|end| self.now_ms() < end)
            || self.is_punished(slot, crate::race_vote::PUNISH_FREE_TARGET);
        let mut active = false;
        for (list, at, index) in running {
            let Some(cast) = Cast::load(&tables, EFFECT_SKILL, index).filter(Cast::is_aura) else {
                continue;
            };
            let p = &self.players[i];
            let fp_ok = i64::from(p.m_dwMaxFP) >= i64::from(cast.row.m_nNeedFP);
            if !outlaw && fp_ok && self.grade_allows(slot, &cast.row) {
                active = true;
                self.spread_aura(slot, &cast, gate_out);
            } else {
                self.remove_effect(OBJ_ID_PLAYER, slot, list, at, true, gate_out);
            }
        }
        self.players[i].m_u64NextAuraMs = active.then(|| self.now_ms() + AURA_INTERVAL_MS);
    }

    /// Native: `skill_process_for_aura` (`.c:80824`): the range skill of an aura on everybody near.
    fn spread_aura(&mut self, slot: u16, aura: &Cast, gate_out: &mut Vec<ClientGateCommand>) {
        let (Some(tables), Some(me)) =
            (self.data_tables.clone(), self.unit(OBJ_ID_PLAYER, slot))
        else {
            return;
        };
        let range = tables.m_tblEffectData[usize::from(EFFECT_SKILL)]
            .GetRecordByCode(&aura.eff.m_strRangeEffCode)
            .and_then(|(i, _)| Cast::load(&tables, EFFECT_SKILL, u16::try_from(i).ok()?));
        let Some(range) = range.map(|c| Cast { level: 7, ..c }) else {
            return;
        };
        let flags = range.row.m_strActableDst.clone();
        let radius = aura.eff.m_nBonusDistance;
        for dst in self.area_effect_members(&me, &me, &flags, !range.harmful(), radius) {
            let seat = (dst.id == OBJ_ID_PLAYER)
                .then(|| self.boss_type(&self.players[usize::from(dst.index)]))
                .flatten();
            if dst.id == OBJ_ID_PLAYER && !matches!(seat, Some(4 | 8)) {
                let _ = self.assist(&me, &dst, &range, gate_out);
            }
        }
    }

    /// Native: `_pre_check_skill_gradelimit` (`.c:84017`).
    fn grade_allows(&self, slot: u16, row: &SfUseRow) -> bool {
        let p = &self.players[usize::from(slot)];
        let seat = self.boss_type(p);
        let flags = row.m_strGradeLimit.as_bytes();
        flags.iter().take(12).enumerate().filter(|(_, f)| **f == b'1').any(|(i, _)| match i {
            0 => !matches!(row.m_nClass, SKILL_CLASS_AURA | SKILL_CLASS_RANK),
            1 => seat == Some(0),
            2..=9 => seat == Some([1, 5, 2, 6, 3, 7, 4, 8][i - 2]),
            10 => self
                .m_GuildMgr
                .m_Guilds
                .get(&p.m_dwGuildSerial)
                .is_some_and(|g| g.master().is_some_and(|m| m.m_dwCharSerial == p.m_dwAvatorSerial)),
            _ => self.party_members(slot).first() == Some(&slot),
        })
    }

    /// Native: `AssistForce` / `AssistSkill`. `Ok(trains)`: at least one target was reached.
    pub(crate) fn assist(
        &mut self,
        caster: &Unit,
        dst: &Unit,
        cast: &Cast,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<bool, u8> {
        // `FindEffectDst`: any other area type is the target alone. 39 class skills have `-1`.
        // Party and cone areas (2, 3, 10) are in no table.
        let mut targets = vec![*dst];
        if cast.eff.m_nContAreaType == 1 {
            let radius = AREA_LIMIT_RADIUS[cast.row.m_nLv.clamp(0, 3) as usize];
            let flags = &cast.row.m_strActableDst;
            targets.extend(self.area_effect_members(caster, dst, flags, !cast.harmful(), radius));
        }
        let by = (caster.id == OBJ_ID_PLAYER).then_some(caster.index);
        let mut results: Vec<Result<bool, u8>> = Vec::with_capacity(targets.len());
        for t in &targets {
            let lasting = cast.list().is_some();
            let result =
                if lasting { self.insert_effect(t, cast, by, gate_out) } else { Ok(false) };
            if lasting && result.is_ok() {
                self.aggro_after_effect(caster, t, cast, false, gate_out);
            }
            results.push(result);
        }
        let kind = cast.eff.m_nTempEffectType;
        if kind != -1 {
            let value = cast.at_level(&cast.eff.m_fTempValue);
            for (t, result) in targets.iter().zip(results.iter_mut()) {
                let Ok(trains) = result else { continue };
                match self.temp_effect(caster, t, kind, value, gate_out) {
                    Ok(true) => *trains = true,
                    Ok(false) => {}
                    Err(code) => {
                        *result = Err(code);
                        continue;
                    }
                }
                self.aggro_after_effect(caster, t, cast, true, gate_out);
            }
        }
        match results.iter().any(Result::is_ok) {
            true => Ok(results.contains(&Ok(true))),
            false => Err(results[0].err().unwrap_or(0)),
        }
    }

    /// Hurting a monster, or helping somebody it hunts, makes it notice the caster.
    fn aggro_after_effect(
        &mut self,
        caster: &Unit,
        dst: &Unit,
        cast: &Cast,
        temp: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if caster.id != OBJ_ID_PLAYER {
            return;
        }
        let what = |support| Provocation::Effect {
            code: cast.code,
            index: cast.index,
            support,
            temp,
        };
        if dst.id == OBJ_ID_MONSTER {
            if cast.harmful() || temp {
                self.anger_monster(dst.index, caster, 0, what(false), gate_out);
            }
            return;
        }
        if dst.id != OBJ_ID_PLAYER || dst.index == caster.index {
            return;
        }
        // The monster that the helped player has selected, if it hunts somebody.
        let selected = self.players[usize::from(dst.index)].selected_monster();
        if let Some((m, serial)) = selected {
            let mon = &self.monsters[usize::from(m)];
            let helped = (dst.id, dst.index, dst.serial);
            let hunts = mon.m_Target == Some(helped)
                || mon.m_aggro.nodes().iter().any(|n| n.who == helped);
            if mon.m_bLive && mon.m_dwObjSerial == serial && hunts {
                self.anger_monster(m, caster, 0, what(true), gate_out);
            }
        }
    }

    /// Weapon and bullet effects on the characters that an attack hit (`.c:75330-75420`).
    pub(crate) fn assist_struck_targets(
        &mut self,
        slot: u16,
        code: u8,
        index: u16,
        level: u8,
        swing: &Swing,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let (Some(tables), Some(me)) =
            (self.data_tables.clone(), self.unit(OBJ_ID_PLAYER, slot))
        else {
            return false;
        };
        let Some(cast) = Cast::load(&tables, code, index) else {
            return false;
        };
        let cast = Cast { level: level.clamp(1, 7), ..cast };
        let flags = cast.row.m_strActableDst.clone();
        let mut done = false;
        // An effect for the attacker itself is given once.
        let targets: Vec<Unit> = if dst_allowed(&flags, 0) && !cast.harmful() {
            vec![me]
        } else {
            swing.hits.iter().filter(|h| h.damage > 0).map(|h| h.dst).collect()
        };
        for dst in targets {
            if self.effectable_dst(&me, &flags, &dst)
                && (cast.list().is_none() || self.takes_lasting_effect(&dst))
            {
                done |= self.assist(&me, &dst, &cast, gate_out).is_ok();
            }
        }
        done
    }

    /// Checks of the target that forces and skills share, from "cannot receive" on.
    pub(crate) fn target_state_error(&self, cast: &Cast, dst: &Unit) -> Option<u8> {
        let kind = cast.eff.m_nTempEffectType;
        let lasting = cast.eff.m_nContEffectType != -1;
        if kind == -1 && !lasting {
            Some(error::NO_EFFECT)
        } else if lasting && !self.takes_lasting_effect(dst) {
            Some(error::NOT_RECEIVABLE)
        } else if (self.has_state(dst, state::STUN) && !works_on_stone(kind))
            || self.has_state(dst, state::SLEEP)
        {
            Some(error::STONE_STATE)
        } else {
            None
        }
    }

    /// The target, also a dead player for a resurrection.
    pub(crate) fn effect_target(&self, caster: &Unit, cast: &Cast, id: &_CHRID) -> Result<Unit, u8> {
        let revive = cast.eff.m_nTempEffectType == 2;
        let dst = if revive && id.byID == OBJ_ID_PLAYER {
            self.player_unit(id.wIndex, true)
        } else {
            self.unit(id.byID, id.wIndex)
        };
        let dst = dst.filter(|d| d.is_with(caster)).ok_or(error::NO_TARGET)?;
        self.effectable_dst(caster, &cast.row.m_strActableDst, &dst)
            .then_some(dst)
            .ok_or(error::TARGET)
    }

    /// Native: `CPlayer::pc_ForceRequest` (`.c:79677`, `[17, 1]` -> `[17, 2]`).
    pub fn pc_ForceRequest(
        &mut self,
        slot: u16,
        req: &_force_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return;
        };
        let result = self.use_force(&me, req, gate_out);
        let cum = self.players[usize::from(slot)]
            .m_dbForce
            .GetPtrFromSerial(req.wForceSerial)
            .map_or(0, |i| i.m_dwDur.min(u64::from(u32::MAX)) as u32);
        let code = match &result {
            Ok(_) => 0,
            Err(code) => *code,
        };
        if code != 0 {
            tracing::debug!(slot, force = req.wForceSerial, code, "force rejected");
        }
        if let Ok((dst, effect)) = result {
            let kind = _sf_result_other_zocl::FORCE_TYPE1;
            self.report_sf_result(&me, &dst, kind, effect, req.byAttackSerial, gate_out);
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _force_result_one_zocl {
                byErrCode: code,
                dwItemCum: cum,
                byAttackSerial: req.byAttackSerial,
            }
            .encode(),
        });
    }

    fn use_force(
        &mut self,
        me: &Unit,
        req: &_force_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(Unit, [u8; 2]), u8> {
        let slot = me.index;
        let i = usize::from(slot);
        let p = &self.players[i];
        if p.is_riding() {
            return Err(error::RIDING);
        }
        if p.m_byMoveType == 2 {
            return Err(error::FLYING);
        }
        if p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP) {
            return Err(error::STONE_STATE);
        }
        if p.m_EP.state(state::INVISIBLE) {
            return Err(error::INVISIBLE);
        }
        if p.m_SelfDestruct.is_some() {
            return Err(error::SELF_DESTRUCT);
        }
        let item = p.m_dbForce.GetPtrFromSerial(req.wForceSerial).ok_or(error::NO_FORCE)?;
        if item.m_bLock {
            return Err(error::LOCKED);
        }
        let used = item.m_dwDur.min(u64::from(u32::MAX)) as u32;
        let tables = self.data_tables.clone().ok_or(error::NO_FORCE)?;
        let index = tables
            .resolve_force_effect_index_from_item(item.m_wItemIndex)
            .ok_or(error::NO_FORCE)?;
        let cast = Cast::load(&tables, EFFECT_FORCE, index).ok_or(error::NO_FORCE)?;
        if !self.effect_delay_ok(slot, EFFECT_FORCE, index, cast.row.m_nMastIndex as u8) {
            return Err(error::DELAY);
        }
        if cast.eff.m_nTempEffectType >= 150 {
            return Err(error::POTION_EFFECT);
        }
        let dst = self.effect_target(me, &cast, &req.idDst)?;
        let ep = &self.players[i].m_EP;
        let sealed = match cast.list() {
            Some(SF_CONT_CODE_DAMAGE) => ep.state(state::NO_HARMFUL_FORCE),
            Some(_) => ep.state(state::NO_HELPFUL_FORCE),
            None => false,
        };
        if sealed {
            return Err(error::SEALED);
        }
        if cast.harmful() && self.town_forbids(me, &dst) {
            return Err(error::TOWN);
        }
        if let Some(code) = self.target_state_error(&cast, &dst) {
            return Err(code);
        }
        let p = &self.players[i];
        if !p.sf_mastery_ok(&tables, EFFECT_FORCE, cast.row.m_nMastIndex) {
            return Err(error::MASTERY);
        }
        if !p.sf_class_ok(&tables, EFFECT_FORCE, &cast.row) {
            return Err(error::CLASS);
        }
        if !p.sf_race_ok(&cast.row) {
            return Err(error::RACE);
        }
        let need = p.sf_gauge(&cast.row).ok_or(error::GAUGE)?;
        let hidden = self.is_hidden(slot, true);

        let cast = Cast { level: GetSFLevel(cast.row.m_nLv, used), ..cast };
        let trains = self.assist(me, &dst, &cast, gate_out)?;
        // A monster more than three levels below or ten above trains nothing (`.c:79662`).
        let gap_ok = dst.id != OBJ_ID_MONSTER || (-10..=3).contains(&(me.level - dst.level));
        if trains && gap_ok && !self.in_town(me) {
            if let Ok(mastery) = usize::try_from(cast.row.m_nMastIndex) {
                self.alter_stat(slot, MASTERY_FORCE, mastery, 1, StatReason::Use, gate_out);
            }
            self.train_force_item(slot, req.wForceSerial, 1, 1, gate_out);
        }
        self.spend_gauges(slot, need, gate_out);
        let delay = cast.row.m_fActDelay + self.players[i].m_EP.plus(plus::FORCE_DELAY);
        self.set_attack_delay(slot, delay);
        if hidden {
            self.break_stealth(slot);
        }
        Ok((dst, [index as u8, cast.level]))
    }

    /// Native: `pc_SkillRequest` (`[17, 4]` -> `[17, 5]`) and `pc_ClassSkillRequest`
    /// (`[17, 7]` -> `[17, 8]`), both through `skill_process` (`.c:80554`).
    pub fn pc_SkillRequest(
        &mut self,
        slot: u16,
        effect_code: u8,
        req: &_class_skill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return;
        };
        let class_skill = effect_code == EFFECT_CLASS_SKILL;
        let result = self.use_skill(&me, effect_code, req, gate_out);
        let code = match &result {
            Ok(_) => 0,
            Err(code) => *code,
        };
        if is_booster_effect(true, effect_code, req.wSkillIndex) {
            tracing::info!(slot, skill_idx = req.wSkillIndex, err_code = code, "cloak booster cast");
        } else if code != 0 {
            tracing::debug!(slot, effect_code, skill = req.wSkillIndex, code, "skill rejected");
        }
        let (one, other) = if class_skill {
            (_skill_result_one_zocl::CLASS_SKILL_TYPE1, _sf_result_other_zocl::CLASS_SKILL_TYPE1)
        } else {
            (_skill_result_one_zocl::SKILL_TYPE1, _sf_result_other_zocl::SKILL_TYPE1)
        };
        if let Ok((dst, level)) = result {
            let effect = if class_skill {
                req.wSkillIndex.to_le_bytes()
            } else {
                [req.wSkillIndex as u8, level]
            };
            self.report_sf_result(&me, &dst, other, effect, req.byAttackSerial, gate_out);
        }
        let frame = _skill_result_one_zocl { byErrCode: code, byAttackSerial: req.byAttackSerial }
            .encode(one);
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    fn use_skill(
        &mut self,
        me: &Unit,
        code: u8,
        req: &_class_skill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(Unit, u8), u8> {
        let slot = me.index;
        let i = usize::from(slot);
        let index = req.wSkillIndex;
        let tables = self.data_tables.clone().ok_or(error::NO_EFFECT)?;
        let cast = Cast::load(&tables, code, index).ok_or(error::NO_EFFECT)?;
        let item_skill = code == EFFECT_SKILL && cast.row.m_nClass == SKILL_CLASS_ITEM;
        let mastery_key = if code == EFFECT_CLASS_SKILL {
            let name = tables.effect_code_name(code, index).ok_or(error::CLASS_SKILL)?;
            let grade = self.players[i].class_skill_grade(&tables, &name);
            grade.ok_or(error::CLASS_SKILL)? as u8
        } else {
            if cast.row.m_nMastIndex > 8 {
                return Err(error::NO_EFFECT);
            }
            if cast.row.m_bEnable == 0 {
                return Err(error::DISABLED);
            }
            if !self.grade_allows(slot, &cast.row) {
                return Err(error::GRADE);
            }
            if item_skill { u8::MAX } else { cast.row.m_nMastIndex as u8 }
        };
        if !self.effect_delay_ok(slot, code, index, mastery_key) {
            return Err(error::DELAY);
        }
        if cast.eff.m_nTempEffectType >= 150 {
            return Err(error::POTION_EFFECT);
        }
        let p = &self.players[i];
        if cast.list() == Some(SF_CONT_CODE_ASSIST) && p.m_EP.state(state::NO_HELPFUL_SKILL) {
            return Err(error::SEALED);
        }
        if p.is_riding() {
            return Err(error::RIDING);
        }
        if p.race_index() == 2 && self.siege_acting(slot) {
            return Err(error::POTION_EFFECT);
        }
        if p.m_SelfDestruct.is_some() {
            return Err(error::SELF_DESTRUCT);
        }
        let dst = self.effect_target(me, &cast, &req.idDst)?;
        if let Some(code) = self.target_state_error(&cast, &dst) {
            return Err(code);
        }
        let p = &self.players[i];
        if p.m_EP.state(state::INVISIBLE) {
            return Err(error::INVISIBLE);
        }
        if cast.harmful() && self.town_forbids(me, &dst) {
            return Err(error::TOWN);
        }
        if item_skill && index == RIDE_MOUNT_SKILL_INDEX {
            // SynaptixGuard `Detour_EquipSF_IsEnableSkill`: a mount in its slot, in peace mode.
            if p.m_Mount.is_none() {
                return Err(error::NO_CLOAK);
            }
            if p.m_byModeType != 0 {
                return Err(error::COMBAT_MODE);
            }
        } else if item_skill {
            // `m_strFixWeapon[12]`: the skill needs a cloak (`.c:130690`).
            if dst_allowed(&cast.row.m_strFixWeapon, 12) {
                if !p.m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)].m_bLoad {
                    return Err(error::NO_CLOAK);
                }
                if p.m_byModeType != 0 {
                    return Err(error::COMBAT_MODE);
                }
            }
        } else if code == EFFECT_SKILL {
            if !p.sf_mastery_ok(&tables, code, cast.row.m_nMastIndex) {
                return Err(error::MASTERY);
            }
            if !p.sf_class_ok(&tables, code, &cast.row) {
                return Err(error::CLASS);
            }
        }
        if p.m_byMoveType == 2 {
            return Err(error::FLYING);
        }
        if !p.sf_race_ok(&cast.row) {
            return Err(error::RACE);
        }
        let need = p.sf_gauge(&cast.row).ok_or(error::GAUGE)?;
        let level = if code == EFFECT_SKILL {
            let own = p.m_pmMst.m_lvSkill.get(usize::from(index)).copied().unwrap_or(1);
            (i32::from(own) + p.m_EP.plus(plus::SKILL_LEVEL) as i32).clamp(1, 7) as u8
        } else {
            1
        };

        let cast = Cast { level, ..cast };
        let trains = self.assist(me, &dst, &cast, gate_out)?;
        let trainable = code == EFFECT_SKILL
            && !matches!(cast.row.m_nClass, SKILL_CLASS_ITEM | SKILL_CLASS_AURA)
            && (0..8).contains(&cast.row.m_nMastIndex);
        if trains && trainable && !self.in_town(me) {
            let gain = if cast.row.m_nClass == SKILL_CLASS_FAR { 2 } else { 1 };
            let skill = usize::from(index);
            self.alter_stat(slot, MASTERY_SKILL, skill, gain, StatReason::Use, gate_out);
        }
        if cast.is_aura() {
            self.players[i].m_u64NextAuraMs = Some(self.now_ms() + AURA_INTERVAL_MS);
            self.spread_aura(slot, &cast, gate_out);
        }
        self.spend_gauges(slot, need, gate_out);
        let delay = cast.row.m_fActDelay + self.players[i].m_EP.plus(plus::SKILL_DELAY);
        self.set_attack_delay(slot, delay);
        Ok((dst, level))
    }

    /// Tells the players around that a force or skill succeeded, so that they play the cast
    /// animation (`[17, 3]`, `[17, 6]` or `[17, 9]`). The caster gets its own result packet.
    fn report_sf_result(
        &self,
        me: &Unit,
        dst: &Unit,
        type1: u8,
        wEffect: [u8; 2],
        byAttackSerial: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let recipients = self.gather_entity_aoi(me.map, me.pos, Some(me.index));
        if recipients.count() < 2 {
            return;
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients,
            except_slot: Some(me.index),
            frame: _sf_result_other_zocl {
                byRetCode: 0,
                idPerformer: chr_id(me),
                idDster: chr_id(dst),
                wEffect,
                byAttackSerial,
            }
            .encode(type1),
        });
    }

    fn send_gauge(&self, slot: u16, sub: u8, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let mode = self.cfg.wire_mode;
        let frame = match sub {
            // `Synaptix.dll` does not patch the FP reader (client `sub_57F970`): always 16 bit.
            12 => {
                let fp = p.m_dwFP.min(u32::from(u16::MAX)) as u16;
                RfFrame::new(17, 12, fp.to_le_bytes().to_vec())
            }
            13 => _set_hp_inform_zocl { dwHP: p.m_dwHP }.encode_for_mode(mode),
            _ => _set_sp_inform_zocl { dwSP: p.m_dwSP }.encode_for_mode(mode),
        };
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// The one-time effects. `Ok(true)` when it did something, `Ok(false)` when not, `Err` when the
    /// original also gives an error code.
    pub(crate) fn temp_effect(
        &mut self,
        caster: &Unit,
        dst: &Unit,
        kind: i32,
        value: f32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<bool, u8> {
        let d = usize::from(dst.index);
        let on_player = dst.id == OBJ_ID_PLAYER;
        let live = on_player && self.players[d].m_bLive;
        let buffs = SF_CONT_CODE_ASSIST;
        let is_skill = |e: &_sf_continous| e.m_byEffectCode == EFFECT_SKILL;
        let is_force = |e: &_sf_continous| e.m_byEffectCode == EFFECT_FORCE;
        let done = match kind {
            // FP, HP and SP by a part of the maximum.
            0 | 3 | 4 | 6 if live => self.recover_gauge(dst.index, kind, value, gate_out),
            2 if on_player && !live => {
                self.resurrect(dst.index, false, gate_out)
            }
            1 => self.stretch_effects(dst, SF_CONT_CODE_DAMAGE, None, value, gate_out),
            5 => self.stretch_effects(dst, buffs, Some(EFFECT_FORCE), value, gate_out),
            14 => self.stretch_effects(dst, buffs, Some(EFFECT_SKILL), value, gate_out),
            7 => self.remove_latest_effect(dst, buffs, is_skill, gate_out),
            8 => self.remove_latest_effect(dst, buffs, is_force, gate_out),
            9 => {
                // `.c:81882`: not the nuclear after-effect; `.c:81901`: nothing at all while the
                // latest one is a snowball.
                let after = self.after_effect_index();
                let snowball = self.bullet_effect(SNOWBALL_EFFECT_CODE);
                let is = |e: &_sf_continous, index: Option<u16>| {
                    e.m_byEffectCode == EFFECT_BULLET && index == Some(e.m_wEffectIndex)
                };
                let latest = on_player
                    && self.players[usize::from(dst.index)].m_SFCont[SF_CONT_CODE_DAMAGE]
                        .iter()
                        .filter(|e| e.m_bExist && !is(e, after))
                        .rev()
                        .max_by_key(|e| e.m_dwStartSec)
                        .is_some_and(|e| is(e, snowball));
                !latest
                    && self.remove_latest_effect(
                        dst,
                        SF_CONT_CODE_DAMAGE,
                        |e| !on_player || !is(e, after),
                        gate_out,
                    )
            }
            10 => self.remove_effects_where(dst.key(), buffs, is_skill, gate_out) > 0,
            11 => self.remove_effects_where(dst.key(), buffs, is_force, gate_out) > 0,
            12 => {
                self.remove_effects_where(dst.key(), SF_CONT_CODE_DAMAGE, is_force, gate_out) > 0
            }
            13 => {
                let near: Vec<u16> = (0..MAX_PLAYER as u16)
                    .filter(|&s| s != caster.index)
                    .filter(|&s| {
                        self.unit(OBJ_ID_PLAYER, s).is_some_and(|u| {
                            u.is_with(caster)
                                && dist_flat(u.pos, caster.pos) <= value
                        })
                    })
                    .collect();
                let mut count = 0;
                for s in near {
                    count +=
                        self.remove_effects_where((OBJ_ID_PLAYER, s), buffs, |_| true, gate_out);
                    self.break_stealth(s);
                }
                count > 0
            }
            15 | 18 => self.turn_monsters(caster, kind == 15, gate_out),
            16 => self.drain_monsters(caster, value, gate_out),
            22 => {
                let mut healed = false;
                for m in self.party_in_circle(caster.index) {
                    healed |= self.add_hp(m, value, gate_out);
                }
                healed && !self.party_members(caster.index).is_empty()
            }
            23 => {
                self.stun_unit(dst.id, dst.index, gate_out);
                true
            }
            24 | 25 if live => {
                let p = &mut self.players[d];
                let gauge = if kind == 24 { &mut p.m_dwSP } else { &mut p.m_dwFP };
                if *gauge > 0 {
                    *gauge = ((*gauge as f32 * value) as u32).max(1);
                    self.send_recover(dst.index, gate_out);
                }
                true
            }
            26 => {
                if dst.id == OBJ_ID_MONSTER {
                    self.monster_set_damage(dst.index, 0, caster, true, Provocation::Normal, gate_out);
                }
                true
            }
            27 => return self.steal_hp(caster, dst, value, gate_out),
            28 => {
                let after = self.after_effect_index();
                let free = |e: &_sf_continous| {
                    !(e.m_byEffectCode == EFFECT_BULLET && Some(e.m_wEffectIndex) == after)
                };
                on_player
                    && (0..2)
                        .map(|list| self.remove_effects_where(dst.key(), list, free, gate_out))
                        .sum::<usize>()
                        > 0
            }
            29 if on_player => {
                if !self.open_return_gate(dst.index, gate_out) {
                    return Err(error::FAILED);
                }
                true
            }
            30 if live => {
                let (map, pos) = self.bind_place(dst.index);
                self.OutOfMap(dst.index, map, pos, gate_out);
                true
            }
            31 if live => {
                let p = &mut self.players[d];
                let add = (p.m_dwMaxDP as f32 * value) as i32;
                p.m_dwDP = p.m_dwDP.saturating_add_signed(add).min(p.m_dwMaxDP);
                self.send_recover(dst.index, gate_out);
                true
            }
            32 if dst.id == OBJ_ID_MONSTER => {
                self.monsters[d].stand();
                self.turn_monster(dst.index, caster, 5000, gate_out);
                true
            }
            32 => true,
            33 if on_player => self.restore_stored_animus(dst.index),
            34 if on_player => {
                self.players[usize::from(caster.index)].m_bFreeRecallWaitTime = true;
                true
            }
            35 => {
                let due = self.now_ms() + SELF_DESTRUCT_DELAY_MS;
                let hidden = self.is_hidden(caster.index, true);
                let me = &mut self.players[usize::from(caster.index)];
                if hidden {
                    false
                } else {
                    me.m_SelfDestruct = Some((due, value));
                    true
                }
            }
            36 if live && dst.index != caster.index => {
                let kind = RecallKind { party: true, ..RecallKind::default() };
                self.request_recall(caster.index, dst.index, kind, gate_out)
            }
            // 17 does nothing; 19-21 have requests of their own.
            _ => false,
        };
        Ok(done)
    }

    /// Effects 0 (FP), 3 (HP), 4 (SP) and 6 (HP over the maximum), `.c:81479-81755`.
    fn recover_gauge(
        &mut self,
        slot: u16,
        kind: i32,
        value: f32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let p = &mut self.players[usize::from(slot)];
        let (old, max, own_rate, sub) = match kind {
            0 => (p.m_dwFP, p.m_dwMaxFP, 19, 12),
            4 => (p.m_dwSP, p.m_dwMaxSP, 20, 14),
            _ => (p.m_dwHP, p.m_dwMaxHP, 18, 13),
        };
        let add = (max as f32 * value * p.m_EP.rate(own_rate)) as i32;
        let sum = old.saturating_add_signed(add);
        let new = if kind == 6 { sum } else { sum.min(max.max(old)) };
        match kind {
            0 => p.m_dwFP = new,
            4 => p.m_dwSP = new,
            _ => p.m_dwHP = new,
        }
        let worked = match kind {
            4 => new.saturating_sub(old) >= 20,
            6 => new != old,
            _ => old as f32 / max.max(1) as f32 <= 0.8,
        };
        if worked {
            self.send_gauge(slot, sub, gate_out);
        } else if new != old {
            // The original changes the value without telling the client.
            self.send_recover(slot, gate_out);
        }
        worked
    }

    fn add_hp(&mut self, slot: u16, part: f32, gate_out: &mut Vec<ClientGateCommand>) -> bool {
        let p = &mut self.players[usize::from(slot)];
        let old = p.m_dwHP;
        let add = (part * p.m_dwMaxHP as f32) as i32;
        p.m_dwHP = old.saturating_add_signed(add).min(p.m_dwMaxHP.max(old));
        let changed = p.m_dwHP != old;
        if changed {
            self.send_gauge(slot, 13, gate_out);
        }
        changed
    }

    /// Native: `CPlayer::Resurrect`: full vitals on the spot.
    pub(crate) fn resurrect(
        &mut self,
        slot: u16,
        quick: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let i = usize::from(slot);
        let special_map = self
            .maps
            .get(usize::from(self.players[i].m_wMapIndex))
            .is_some_and(|m| m.m_pMapSet.m_nMapType == 1);
        let ret = if self.players[i].m_bLive {
            1
        } else if special_map {
            2
        } else {
            self.players[i].recalc_max_vitals(self.data_tables.as_deref());
            let p = &mut self.players[i];
            p.m_bLive = true;
            p.m_byModeType = 0;
            p.m_byMoveType = 1;
            p.m_dwHP = p.m_dwMaxHP;
            p.m_dwFP = p.m_dwMaxFP;
            p.m_dwSP = p.m_dwMaxSP;
            0
        };
        self.send_resurrect(slot, ret, quick, gate_out);
        ret == 0
    }

    /// `[3, 48]` around a revived player and `[3, 40]` to itself (`.c:102102`).
    fn send_resurrect(
        &self,
        slot: u16,
        ret: u8,
        quick: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &self.players[usize::from(slot)];
        if ret == 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.gather_entity_aoi(p.m_wMapIndex, p.m_fCurPos, Some(slot)),
                except_slot: None,
                frame: RfFrame::new(3, 48, p.m_dwAvatorSerial.to_le_bytes().to_vec()),
            });
        }
        let mut body = vec![ret, p.m_byLevel];
        for v in [p.m_dwFP, p.m_dwHP, p.m_dwSP] {
            body.extend((v.min(u32::from(u16::MAX)) as u16).to_le_bytes());
        }
        body.push(u8::from(quick));
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(3, 40, body) });
    }

    /// Effects 1, 5 and 14: more or less time for running effects, at most twice the normal time.
    fn stretch_effects(
        &mut self,
        dst: &Unit,
        list: usize,
        code: Option<u8>,
        value: f32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some(tables) = self.data_tables.clone() else {
            return false;
        };
        let now_sec = zs_db::current_unix_u32();
        let i = usize::from(dst.index);
        let lists = match dst.id {
            OBJ_ID_PLAYER => Some(&mut self.players[i].m_SFCont),
            OBJ_ID_MONSTER => self.monsters[i].m_SFCont.as_deref_mut(),
            _ => None,
        };
        let Some(lists) = lists else {
            return false;
        };
        let (mut worked, mut touched) = (false, false);
        for e in lists[list].iter_mut().filter(|e| e.m_bExist) {
            if code.is_some_and(|c| c != e.m_byEffectCode) {
                continue;
            }
            let row = tables.effect_row(e.m_byEffectCode, e.m_wEffectIndex);
            let normal = row.map_or(0, |r| {
                r.m_nContEffectSec[usize::from(e.m_byLv.clamp(1, 7)) - 1]
            });
            let left = i32::from(e.m_wDurSec) - now_sec.saturating_sub(e.m_dwStartSec) as i32;
            if left <= 0 {
                continue;
            }
            worked |= normal >= left;
            let time = (left as f32 + normal as f32 * value) as i32;
            e.m_dwStartSec = now_sec;
            e.m_wDurSec = time.min(2 * normal).clamp(0, i32::from(u16::MAX)) as u16;
            touched = true;
        }
        if touched && dst.id == OBJ_ID_PLAYER {
            self.send_effect_times(dst.index, list, gate_out);
        }
        worked
    }

    /// `[17, 24]`: how long the effects of a list still run.
    fn send_effect_times(&self, slot: u16, list: usize, gate_out: &mut Vec<ClientGateCommand>) {
        let now_sec = zs_db::current_unix_u32();
        let running = &self.players[usize::from(slot)].m_SFCont[list];
        let running: Vec<_> = running.iter().filter(|e| e.m_bExist).collect();
        let mut body = vec![running.len() as u8];
        for e in running {
            let bit = CalcEffectBit(u16::from(e.m_byEffectCode), e.m_wEffectIndex);
            let left =
                u32::from(e.m_wDurSec).saturating_sub(now_sec.saturating_sub(e.m_dwStartSec));
            body.extend(bit.to_le_bytes());
            body.extend((left as i16).to_le_bytes());
        }
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(17, 24, body) });
    }

    fn is_after_effect(&self) -> impl Fn(&_sf_continous) -> bool {
        let after = self.after_effect_index();
        move |e| e.m_byEffectCode == EFFECT_BULLET && Some(e.m_wEffectIndex) == after
    }

    /// `_IsXmasSnowEffect` (`.c:53435`): a snowball turned the player into a snow man.
    pub(crate) fn is_snow_man(&self, p: &crate::CPlayer) -> bool {
        let snow = self.bullet_effect(SNOW_EFFECT_CODE);
        let lasting = |e: &_sf_continous| e.m_bExist && e.m_byEffectCode == EFFECT_BULLET && Some(e.m_wEffectIndex) == snow;
        snow.is_some() && p.m_SFCont.iter().flatten().any(lasting)
    }

    /// Whether the player suffers from the nuclear after-effect.
    pub(crate) fn has_after_effect(&self, slot: u16) -> bool {
        let is_after = self.is_after_effect();
        self.players[usize::from(slot)].m_SFCont[SF_CONT_CODE_DAMAGE]
            .iter()
            .any(|e| e.m_bExist && is_after(e))
    }

    pub(crate) fn remove_after_effect(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let is_after = self.is_after_effect();
        let who = (OBJ_ID_PLAYER, slot);
        self.remove_effects_where(who, SF_CONT_CODE_DAMAGE, is_after, gate_out) > 0
    }

    /// Every harmful effect except the nuclear one.
    pub(crate) fn cure_harmful_effects(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let is_after = self.is_after_effect();
        let who = (OBJ_ID_PLAYER, slot);
        self.remove_effects_where(who, SF_CONT_CODE_DAMAGE, |e| !is_after(e), gate_out) > 0
    }

    /// Native: `CPlayer::DecHalfSFContDam` (`.c:83576`).
    pub(crate) fn halve_harmful_effects(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let now = zs_db::current_unix_u32();
        let is_after = self.is_after_effect();
        let over = |e: &_sf_continous| {
            !is_after(e) && now.saturating_sub(e.m_dwStartSec) >= u32::from(e.m_wDurSec / 2)
        };
        let who = (OBJ_ID_PLAYER, slot);
        let ended = self.remove_effects_where(who, SF_CONT_CODE_DAMAGE, over, gate_out);
        let is_after = self.is_after_effect();
        let mut halved = false;
        for e in &mut self.players[usize::from(slot)].m_SFCont[SF_CONT_CODE_DAMAGE] {
            if e.m_bExist && !is_after(e) {
                e.m_wDurSec /= 2;
                halved = true;
            }
        }
        if halved {
            self.send_effect_times(slot, SF_CONT_CODE_DAMAGE, gate_out);
        }
        halved || ended > 0
    }

    fn monsters_near(&self, me: &Unit) -> Vec<u16> {
        self.active_monster_slots
            .iter()
            .copied()
            .filter(|&s| {
                let m = &self.monsters[usize::from(s)];
                m.m_bLive
                    && m.m_wMapIndex == me.map
                    && m.m_wMapLayer == me.layer
                    && dist_flat(me.pos, m.m_fCurPos) as i32 <= TURN_MONSTER_RANGE
            })
            .collect()
    }

    fn turn_monsters(
        &mut self,
        caster: &Unit,
        to_me: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let near = self.monsters_near(caster);
        for &m in &near {
            if to_me {
                self.turn_monster(m, caster, 3000, gate_out);
            } else {
                self.monsters[usize::from(m)].m_Target = None;
            }
        }
        !near.is_empty()
    }

    /// Effect 16 (`.c:82213`): HP from every monster around that has more than 30 % left.
    fn drain_monsters(
        &mut self,
        caster: &Unit,
        value: f32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let i = usize::from(caster.index);
        let mut worked = false;
        for slot in self.monsters_near(caster) {
            let p = &self.players[i];
            if p.m_dwHP >= p.m_dwMaxHP {
                break;
            }
            let m = &self.monsters[usize::from(slot)];
            let amount = (m.m_dwHP as f32 * value) as u32;
            let enough = m.m_dwHP as f32 / m.m_dwMaxHP.max(1) as f32 > 0.3;
            if m.m_Row.m_bMonsterCondition == 1 || !enough || amount == 0 {
                continue;
            }
            let p = &mut self.players[i];
            p.m_dwHP = p.m_dwHP.saturating_add(amount).min(p.m_dwMaxHP);
            self.send_gauge(caster.index, 13, gate_out);
            self.rob_hp(caster, (OBJ_ID_MONSTER, slot), amount, gate_out);
            worked = true;
        }
        worked
    }

    /// Effect 27 (`.c:82519`): never takes the last tenth of the target's HP.
    fn steal_hp(
        &mut self,
        caster: &Unit,
        dst: &Unit,
        value: f32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<bool, u8> {
        if dst.key() == caster.key() || !matches!(dst.id, 0 | 1 | 3 | OBJ_ID_TOWER) {
            return Ok(false);
        }
        if dst.id == OBJ_ID_PLAYER {
            if self.in_town(dst) {
                return Err(error::TOWN);
            }
            if self.side_of(caster, dst) != Some(true) {
                return Ok(false);
            }
        }
        if dst.id == OBJ_ID_MONSTER
            && self.monsters[usize::from(dst.index)].m_Row.m_bMonsterCondition == 1
        {
            return Ok(false);
        }
        let amount = dst.hp.saturating_sub(dst.max_hp / 10).min(value.max(0.0) as u32);
        let p = &mut self.players[usize::from(caster.index)];
        p.m_dwHP = p.m_dwHP.saturating_add(amount).min(p.m_dwMaxHP.max(p.m_dwHP));
        self.send_gauge(caster.index, 13, gate_out);
        self.rob_hp(caster, dst.key(), amount, gate_out);
        Ok(true)
    }

    /// `RobbedHP` of each class: plain damage that never kills.
    fn rob_hp(
        &mut self,
        by: &Unit,
        dst: (u8, u16),
        amount: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(u) = self.unit(dst.0, dst.1).filter(|u| amount < u.hp) else {
            return;
        };
        let damage = amount.min(i32::MAX as u32) as i32;
        match u.id {
            OBJ_ID_PLAYER => {
                self.player_set_damage(u.index, damage, Some(by), 0, gate_out);
            }
            OBJ_ID_MONSTER => {
                self.monster_set_damage(u.index, damage, by, false, Provocation::Normal, gate_out);
            }
            OBJ_ID_TOWER => {
                self.tower_set_damage(u.index, damage, by, gate_out);
            }
            _ => self.animus_set_damage(u.index, damage, by, false, gate_out),
        }
        // `SendMsg_RobedHP` (`.c:164864`).
        let mut body = Vec::with_capacity(16);
        for u in [by, &u] {
            body.push(u.id);
            body.extend(u.index.to_le_bytes());
            body.extend(u.serial.to_le_bytes());
        }
        body.extend((amount.min(u32::from(u16::MAX)) as u16).to_le_bytes());
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.sight_of(&u),
            except_slot: None,
            frame: RfFrame::new(17, 31, body),
        });
    }
}

impl crate::monster::CMonster {
    /// Sums the running effects again.
    pub(crate) fn rebuild_effects(&mut self) {
        let mut ep = EffectParam::default();
        let mut any = false;
        for p in self.m_SFCont.iter().flat_map(|l| l.iter().flatten()).filter(|e| e.m_bExist) {
            any = true;
            p.m_Params.iter().for_each(|v| ep.apply_cont_param(*v));
        }
        self.m_EP = any.then(|| Box::new(ep));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn running(index: u16, level: u8, start: u32, dur: u16, serial: u32) -> _sf_continous {
        _sf_continous {
            m_bExist: true,
            m_wEffectIndex: index,
            m_byLv: level,
            m_dwStartSec: start,
            m_wDurSec: dur,
            m_dwEffSerial: serial,
            m_nCumulCounter: 1,
            ..Default::default()
        }
    }

    fn new_effect(index: u16, level: u8) -> NewEffect {
        NewEffect {
            code: 0,
            index,
            level,
            dur: 100,
            cumulative: false,
            aura: false,
            aura_caster: false,
            after_effect: None,
        }
    }

    #[test]
    fn an_effect_sets_hp_and_sp_wide_only_for_the_dll() {
        use crate::test_support::{bodies, fighter, flat_world};
        use zs_protocol::WireMode;

        for (mode, width) in [(WireMode::Vanilla415, 2), (WireMode::StatUncap32, 4)] {
            let mut sim = flat_world(mode, None);
            fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
            let mut out = Vec::new();
            for sub in [12, 13, 14] {
                sim.send_gauge(0, sub, &mut out);
            }
            assert_eq!(bodies(&out, 0, (17, 12))[0], 10_000u16.to_le_bytes());
            // `fighter` has 100 000 HP: clamped in 16 bit, whole in 32 bit.
            let hp = 100_000u32.min(if width == 2 { u32::from(u16::MAX) } else { u32::MAX });
            assert_eq!(bodies(&out, 0, (17, 13))[0], hp.to_le_bytes()[..width]);
            assert_eq!(bodies(&out, 0, (17, 14))[0], 10_000u32.to_le_bytes()[..width]);
        }
    }

    #[test]
    fn the_same_effect_waits_for_its_last_tenth() {
        let mut list: [_sf_continous; 8] = Default::default();
        list[0] = running(5, 3, 1000, 100, 1);
        let cast = |level, now| place_effect(&list, &new_effect(5, level), now);
        assert_eq!(cast(2, 1050), Place::Refuse(error::WEAKER));
        assert_eq!(cast(3, 1050), Place::Refuse(error::SAME_EFFECT));
        assert_eq!(cast(4, 1050), Place::Refuse(error::STILL_RUNNING));
        assert_eq!(
            cast(3, 1090),
            Place::Put { at: 0, replaces: false, trains: true, count: 2 }
        );
        let caster = NewEffect { aura: true, aura_caster: true, ..new_effect(5, 3) };
        assert_eq!(place_effect(&list, &caster, 1050), Place::Restart(0));
    }

    #[test]
    fn a_full_list_drops_the_oldest_effect_but_not_the_nuclear_one() {
        let mut list: [_sf_continous; 8] =
            std::array::from_fn(|i| running(i as u16, 1, 1000, 100, 10 + i as u32));
        let mut new = new_effect(50, 1);
        assert_eq!(
            place_effect(&list, &new, 1010),
            Place::Put { at: 0, replaces: true, trains: false, count: 1 }
        );
        list[0].m_byEffectCode = EFFECT_BULLET;
        new.after_effect = Some(0);
        assert_eq!(
            place_effect(&list, &new, 1099),
            Place::Put { at: 1, replaces: true, trains: true, count: 1 }
        );
    }

    #[test]
    fn the_newest_effect_is_shown_to_others() {
        let mut lists: [[_sf_continous; 8]; 2] = Default::default();
        assert_eq!(newest_effect(&lists), NO_EFFECT);
        lists[0][3] = running(7, 1, 0, 10, 2);
        lists[1][0] = running(9, 1, 0, 10, 1);
        assert_eq!(newest_effect(&lists), CalcEffectBit(0, 7));
    }
}
