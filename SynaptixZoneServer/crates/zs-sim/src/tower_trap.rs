//! Guard towers (`CGuardTower`) and stealth traps (`CTrap`).
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CPlayer::pc_MakeTowerRequest` (`.c:80880`), `pc_BackTowerRequest` (`.c:81140`),
//!   `_TowerReturn` (`.c:83440`), `_TowerDestroy` (`.c:83277`), `_TowerAllReturn` (`.c:83480`)
//! - `CGuardTower::Attack` (`.c:137393`), `Loop` (`.c:137500`), `SetDamage` (`.c:137573`),
//!   `IsValidTarget` (`.c:137620`), `SearchNearEnemy` (`.c:137940`),
//!   `NotifyOwnerAttackInform` (`.c:138136`), `IsOtherTowerNear` (`.c:138317`)
//! - `CPlayer::pc_MakeTrapRequest` (`.c:81205`), `pc_BackTrapRequest` (`.c:81410`),
//!   `_TrapReturn` (`.c:83333`)
//! - `CTrap::Attack` (`.c:143204`), `Loop` (`.c:143312`), `SetDamage` (`.c:143365`),
//!   `SearchNearEnemy` (`.c:143690`), `IsOtherInvalidObjNear` (`.c:143871`)
//!
//! A tower stays in the bag as a locked item whose `m_dwDur` is its HP. Towers and traps look for
//! enemy players; a tower fights a monster only after its master attacked that monster.

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m4_tables::IsOverLapItem;
use zs_data::native_rows::{GuardTowerRow, TrapRow};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::item_wire::{_reward_add_item_zocl, _CHRID};
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::summon_wire::{
    OBJ_ID_ANIMUS, OBJ_ID_TOWER, OBJ_ID_TRAP, TOWER_DESTROY_BACK, TOWER_DESTROY_DIE, TOWER_DESTROY_LOGOUT,
    TRAP_DESTROY_BACK, TRAP_DESTROY_DIE,
    TRAP_DESTROY_EXPIRE, TRAP_DESTROY_TRIGGER, _alter_tower_hp_zocl, _attack_tower_inform_zocl,
    _attack_trap_inform_zocl, _back_tower_request_clzo, _back_tower_result_zocl,
    _back_trap_request_clzo, _back_trap_result_zocl, _made_trap_num_inform_zocl,
    _make_tower_request_clzo, _make_tower_result_zocl, _make_trap_request_clzo,
    _make_trap_result_zocl, _tower_complete_inform_zocl, _tower_create_zocl, _tower_destroy_zocl,
    _tower_fixpositon_zocl, _trap_alter_transpar_inform_zocl, _trap_complete_inform_zocl,
    _trap_create_zocl, _trap_destroy_zocl, _trap_fixpositon_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::attack::{AttackParam, HitRule, Splash};
use crate::battle::{dist_3d, dist_flat, CounterRule, Unit, OBJ_ID_PLAYER};
use crate::effect_param::{plus, rate};
use crate::inventory::{_STORAGE_LIST_db_con, INVALID_ITEM_SERIAL, STORAGE_POS_INVEN};
use crate::quest::ACT_BUILD;
use crate::sf_rules::EFFECT_CLASS_SKILL;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Pre-allocated Guard Tower pool capacity.
pub const MAX_GUARD_TOWERS: usize = 1024;
/// Pre-allocated Trap pool capacity.
pub const MAX_TRAPS: usize = 2048;
/// `_TOWER_PARAM::m_List`.
pub const MAX_TOWERS_PER_PLAYER: usize = 6;

pub const TOWER_SERIAL_BASE: u32 = 0x5000_0001;
pub const TRAP_SERIAL_BASE: u32 = 0x6000_0001;

pub const TOWER_TABLE: u8 = 25;
pub const TRAP_TABLE: u8 = 26;
/// `CTrap::GetWidth` (`.c:143983`).
pub(crate) const TRAP_WIDTH: f32 = 5.0;

/// `m_nTempEffectType` of the class skills that place a tower or a trap.
const EFFECT_MAKE_TOWER: i32 = 19;
const EFFECT_LAY_TRAP: i32 = 20;
const PLACE_DISTANCE: f32 = 40.0;
const TRAP_TAKE_BACK_DISTANCE: f32 = 150.0;
/// A hidden trap that was hit stays visible for this long (`.c:165216`).
const TRAP_REVEAL_MS: u64 = 30_000;
/// Candidates that a tower or trap looks at (`pPlayer[10]`, `pMon[10]`).
const MAX_CANDIDATES: usize = 10;

/// `byErrCode` of `[17, 19]`, `[17, 28]` and `[17, 39]`.
mod error {
    pub const NO_ROOM: u8 = 1;
    pub const NO_ITEM: u8 = 2;
    pub const WRONG_TABLE: u8 = 3;
    pub const SAME_MATERIAL: u8 = 4;
    pub const NO_MATERIAL: u8 = 5;
    pub const WRONG_MATERIAL: u8 = 6;
    pub const MATERIAL_AMOUNT: u8 = 7;
    pub const MATERIAL_COUNT: u8 = 8;
    pub const DISTANCE: u8 = 9;
    pub const TOO_MANY: u8 = 11;
    pub const WRONG_SKILL: u8 = 12;
    /// Flying, or the class does not know the skill.
    pub const CLASS_SKILL: u8 = 13;
    pub const FP: u8 = 14;
    pub const OTHER_NEAR: u8 = 15;
    pub const TOWN: u8 = 16;
    pub const LOCKED: u8 = 17;
    /// Still on delay; for traps also: an enemy stands inside the blast.
    pub const DELAY: u8 = 18;
    pub const TRAP_CLASS: u8 = 19;
    pub const TOO_FAR_TO_TAKE: u8 = 22;
}

/// A tower that comes back when its master logs in again soon (`__TEMP_WAIT_TOWER`,
/// `.c:83505-83525`, `.c:50560-50600`).
#[derive(Debug, Clone)]
pub(crate) struct TowerToRestore {
    m_dwMasterSerial: u32,
    /// Place in the bag: serials are new after every login (`byItemIndex`, `.c:50565`).
    m_byItemIndex: u8,
    m_wMapIndex: u16,
    m_wMapLayer: u16,
    m_fCurPos: [f32; 3],
    m_bComplete: bool,
    m_u64PushMs: u64,
}

/// `.c:138295`.
const RESTORE_MS: u64 = 300_000;

/// Native: `class CGuardTower`.
#[derive(Debug, Clone)]
pub struct CGuardTower {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wMasterSlot: u16,
    pub m_dwMasterSerial: u32,
    pub m_byRaceCode: u8,
    pub m_wItemSerial: u16,
    pub m_wRecIndex: u16,
    pub m_Row: GuardTowerRow,
    pub m_wMapIndex: u16,
    pub m_wMapLayer: u16,
    pub m_fCurPos: [f32; 3],
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_bComplete: bool,
    m_u64StartMakeMs: u64,
    m_u64NextAttackMs: u64,
    /// Object id, index and serial.
    m_Target: Option<(u8, u16, u32)>,
    m_MasterSetTarget: Option<(u8, u16, u32)>,
}

impl CGuardTower {
    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wMasterSlot: u16::MAX,
            m_dwMasterSerial: 0,
            m_byRaceCode: 0,
            m_wItemSerial: 0xFFFF,
            m_wRecIndex: 0,
            m_Row: GuardTowerRow::default(),
            m_wMapIndex: 0,
            m_wMapLayer: 0,
            m_fCurPos: [0.0; 3],
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_bComplete: false,
            m_u64StartMakeMs: 0,
            m_u64NextAttackMs: 0,
            m_Target: None,
            m_MasterSetTarget: None,
        }
    }

    fn build_ms(&self) -> u64 {
        self.m_Row.m_nExpTime.max(0) as u64 * 1000
    }

    fn reaches(&self, dst: &Unit) -> bool {
        dist_flat(self.m_fCurPos, dst.pos) <= self.m_Row.m_nGADst as f32 + dst.width / 2.0
    }
}

/// Native: `class CTrap`.
#[derive(Debug, Clone)]
pub struct CTrap {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wMasterSlot: u16,
    pub m_dwMasterSerial: u32,
    pub m_byRaceCode: u8,
    pub m_wRecIndex: u16,
    pub m_Row: TrapRow,
    pub m_wMapIndex: u16,
    pub m_wMapLayer: u16,
    pub m_fCurPos: [f32; 3],
    pub m_dwHP: u32,
    pub m_bComplete: bool,
    m_u64StartMakeMs: u64,
    /// `m_bBreakTranspar`: enemies see the trap until then.
    m_u64RevealedUntilMs: u64,
    /// The state that the clients were told (`m_bBreakTransparBuffer`).
    m_bShownRevealed: bool,
}

impl CTrap {
    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wMasterSlot: u16::MAX,
            m_dwMasterSerial: 0,
            m_byRaceCode: 0,
            m_wRecIndex: 0,
            m_Row: TrapRow::default(),
            m_wMapIndex: 0,
            m_wMapLayer: 0,
            m_fCurPos: [0.0; 3],
            m_dwHP: 0,
            m_bComplete: false,
            m_u64StartMakeMs: 0,
            m_u64RevealedUntilMs: 0,
            m_bShownRevealed: false,
        }
    }
}

/// What both placing requests need after their shared checks.
struct Placing {
    need: [u32; 3],
    delay: f32,
}

impl CPlayer {
    /// `CPlayerDB::m_nMakeTrapMaxNum`: the best limit of all classes so far.
    fn max_traps(&self, tables: &zs_data::GameDataTables) -> usize {
        self.class_chain()
            .filter_map(|c| tables.class_row(c))
            .map(|r| r.m_nMakeTrapMaxNum.max(0) as usize)
            .max()
            .unwrap_or(0)
    }

    fn fp16(&self) -> u16 {
        self.m_dwFP.min(u32::from(u16::MAX)) as u16
    }
}

impl CMainThread {
    fn towers_of(&self, slot: u16) -> Vec<u16> {
        let master = self.players[usize::from(slot)].m_dwAvatorSerial;
        let owned = |t: &&u16| self.guard_towers[usize::from(**t)].m_dwMasterSerial == master;
        self.active_tower_slots.iter().filter(owned).copied().collect()
    }

    fn traps_of(&self, slot: u16) -> Vec<u16> {
        let master = self.players[usize::from(slot)].m_dwAvatorSerial;
        let owned = |t: &&u16| self.traps[usize::from(**t)].m_dwMasterSerial == master;
        self.active_trap_slots.iter().filter(owned).copied().collect()
    }

    /// The master of a tower or trap, while online.
    pub(crate) fn online_master(&self, slot: u16, serial: u32) -> Option<u16> {
        let p = self.players.get(usize::from(slot))?;
        (p.m_bLoad && p.m_dwAvatorSerial == serial).then_some(slot)
    }

    /// The checks that both requests share, in the native order.
    fn check_placing(
        &mut self,
        me: &Unit,
        skill: u16,
        pos: [f32; 3],
        full: bool,
        temp_effect: i32,
    ) -> Result<Placing, u8> {
        let slot = me.index;
        let tables = self.data_tables.clone().ok_or(error::NO_ROOM)?;
        if self.in_town(me) {
            return Err(error::TOWN);
        }
        let none_free = if temp_effect == EFFECT_MAKE_TOWER {
            self.free_tower_slots.is_empty()
        } else {
            self.free_trap_slots.is_empty()
        };
        if none_free {
            return Err(error::NO_ROOM);
        }
        let p = &self.players[usize::from(slot)];
        if p.m_byMoveType == 2 {
            return Err(error::CLASS_SKILL);
        }
        if full {
            return Err(error::TOO_MANY);
        }
        let name = tables.effect_code_name(EFFECT_CLASS_SKILL, skill).ok_or(error::CLASS_SKILL)?;
        let grade = p.class_skill_grade(&tables, &name).ok_or(error::CLASS_SKILL)?;
        let row = tables.sf_use_row(EFFECT_CLASS_SKILL, skill).ok_or(error::CLASS_SKILL)?;
        let effect = tables.effect_row(EFFECT_CLASS_SKILL, skill).ok_or(error::CLASS_SKILL)?;
        if !self.effect_delay_ok(slot, EFFECT_CLASS_SKILL, skill, grade as u8) {
            return Err(error::DELAY);
        }
        // Code 20 needs a skill with consumed items; no row has any.
        if dist_3d(me.pos, pos) > PLACE_DISTANCE {
            return Err(error::DISTANCE);
        }
        if effect.m_nTempEffectType != temp_effect {
            return Err(error::WRONG_SKILL);
        }
        let p = &self.players[usize::from(slot)];
        let fp = (row.m_nNeedFP as f32 * p.m_EP.rate(rate::USE_FP)) as i32;
        Ok(Placing {
            need: [0, fp.max(0) as u32, 0],
            delay: row.m_fActDelay + p.m_EP.plus(plus::SKILL_DELAY),
        })
    }

    /// A finished tower or trap counts for a quest (`.c:137565`, `.c:143358`).
    fn quest_built(&mut self, slot: u16, table: u8, row: u16, out: &mut Vec<ClientGateCommand>) {
        let code = self.data_tables.as_deref().and_then(|t| t.item_code(table, row));
        if let Some(code) = code {
            self.quest_act(slot, ACT_BUILD, &code, 1, false, out);
        }
    }

    /// `[17, 18]` -> `[17, 19]` and `[3, 19]`.
    pub fn pc_MakeTowerRequest(
        &mut self,
        slot: u16,
        req: &_make_tower_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return;
        };
        let (code, serial) = match self.make_tower(&me, req, gate_out) {
            Ok(serial) => (0, serial),
            Err(code) => (code, u32::MAX),
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _make_tower_result_zocl {
                byErrCode: code,
                dwTowerObjSerial: serial,
                wLeftFP: self.players[usize::from(slot)].fp16(),
            }
            .encode(),
        });
    }

    /// Native: `IsOtherTowerNear` (`.c:138317`).
    fn tower_near(&self, map: u16, layer: u16, pos: [f32; 3]) -> bool {
        self.active_tower_slots.iter().any(|&t| {
            let t = &self.guard_towers[usize::from(t)];
            (t.m_wMapIndex, t.m_wMapLayer) == (map, layer)
                && (t.m_fCurPos[1] - pos[1]).abs() <= 100.0
                && dist_flat(t.m_fCurPos, pos) < t.m_Row.m_nGADst as f32
        })
    }

    /// Native: `CreateGuardTower` (`.c:138169`): the tower stands and its item is locked.
    #[allow(clippy::too_many_arguments)]
    fn put_tower(
        &mut self,
        me: &Unit,
        item_serial: u16,
        rec_index: u16,
        row: GuardTowerRow,
        pos: [f32; 3],
        hp: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        let slot = me.index;
        let max_hp = row.m_nMaxHP.max(1) as u32;
        let t_slot = self.free_tower_slots.pop()?;
        let serial = self.next_tower_serial;
        self.next_tower_serial = serial.wrapping_add(1).max(TOWER_SERIAL_BASE);
        let now = self.now_ms();
        let bag = &mut self.players[usize::from(slot)].m_dbInven;
        if let Some(item) = bag.GetPtrFromSerialMut(item_serial) {
            item.m_bLock = true;
            item.m_dwDur = u64::from(hp);
        }
        self.guard_towers[usize::from(t_slot)] = CGuardTower {
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wMasterSlot: slot,
            m_dwMasterSerial: me.serial,
            m_byRaceCode: me.race,
            m_wItemSerial: item_serial,
            m_wRecIndex: rec_index,
            m_Row: row,
            m_wMapIndex: me.map,
            m_wMapLayer: me.layer,
            m_fCurPos: pos,
            m_dwHP: hp,
            m_dwMaxHP: max_hp,
            m_u64StartMakeMs: now,
            ..CGuardTower::empty(t_slot)
        };
        self.active_tower_slots.push(t_slot);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, pos, Some(slot)),
            except_slot: None,
            frame: _tower_create_zocl {
                wIndex: t_slot,
                wRecIndex: rec_index,
                dwSerial: serial,
                zPos: float_to_short3(pos),
                dwMasterSerial: me.serial,
            }
            .encode(),
        });
        Some(t_slot)
    }

    fn make_tower(
        &mut self,
        me: &Unit,
        req: &_make_tower_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<u32, u8> {
        let slot = me.index;
        let idx = usize::from(slot);
        let pos = req.zPos.map(f32::from);
        let full = self.towers_of(slot).len() >= MAX_TOWERS_PER_PLAYER;
        let placing = self.check_placing(me, req.wSkillIndex, pos, full, EFFECT_MAKE_TOWER)?;
        if self.tower_near(me.map, me.layer, pos) {
            return Err(error::OTHER_NEAR);
        }
        let tables = self.data_tables.clone().ok_or(error::NO_ROOM)?;
        let p = &self.players[idx];
        if p.m_dwFP < placing.need[1] {
            return Err(error::FP);
        }
        let item = p.m_dbInven.GetPtrFromSerial(req.wTowerItemSerial).ok_or(error::NO_ITEM)?;
        if item.m_byTableCode != TOWER_TABLE {
            return Err(error::WRONG_TABLE);
        }
        if item.m_bLock {
            return Err(error::LOCKED);
        }
        let row = tables.guard_tower_row(item.m_wItemIndex).ok_or(error::NO_ITEM)?;
        let recipe = tables.guard_tower_materials(item.m_wItemIndex);
        let mut given = vec![0i32; recipe.len()];
        for (i, m) in req.Material.iter().enumerate() {
            if req.Material[..i].iter().any(|n| n.wItemSerial == m.wItemSerial) {
                return Err(error::SAME_MATERIAL);
            }
            let item = p.m_dbInven.GetPtrFromSerial(m.wItemSerial).ok_or(error::NO_MATERIAL)?;
            let part = usize::from(m.byMaterSlotIndex);
            let code = tables
                .get_item_proto(item.m_byTableCode, item.m_wItemIndex)
                .map(|proto| proto.code)
                .unwrap_or_default();
            // `strncmp(.., 7)`.
            let same = recipe.get(part).is_some_and(|(wanted, _)| {
                code.bytes().take(7).eq(wanted.bytes().take(7))
            });
            if !same {
                return Err(error::WRONG_MATERIAL);
            }
            if u64::from(m.byAmount) > item.m_dwDur {
                return Err(error::MATERIAL_AMOUNT);
            }
            given[part] += i32::from(m.byAmount);
        }
        if recipe.iter().zip(&given).any(|((_, need), given)| need != given) {
            return Err(error::MATERIAL_COUNT);
        }

        let (rec_index, saved_hp) = (item.m_wItemIndex, item.m_dwDur);
        let max_hp = row.m_nMaxHP.max(1) as u32;
        // Towers from before the real item data were stored with a counter of 0 or 1.
        let hp = if saved_hp <= 1 { max_hp } else { saved_hp.min(u64::from(max_hp)) as u32 };
        if self.free_tower_slots.is_empty() {
            return Err(error::NO_ROOM);
        }

        self.spend_gauges(slot, placing.need, gate_out);
        let p = &mut self.players[idx];
        for m in &req.Material {
            if let Some(at) = p.m_dbInven.find_by_serial(m.wItemSerial) {
                p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at as u8, -i64::from(m.byAmount));
            }
        }
        let t_slot = self
            .put_tower(me, req.wTowerItemSerial, rec_index, row, pos, hp, gate_out)
            .ok_or(error::NO_ROOM)?;
        self.set_attack_delay(slot, placing.delay);
        Ok(self.guard_towers[usize::from(t_slot)].m_dwObjSerial)
    }

    /// `[17, 20]` -> `[17, 21]` and `[3, 27]`.
    pub fn pc_BackTowerRequest(
        &mut self,
        slot: u16,
        req: &_back_tower_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let mine = self.towers_of(slot).into_iter().find(|t| {
            self.guard_towers[usize::from(*t)].m_dwObjSerial == req.dwTowerObjSerial
        });
        let result = match mine {
            Some(t) => {
                let (serial, hp) = {
                    let t = &self.guard_towers[usize::from(t)];
                    (t.m_wItemSerial, t.m_dwHP)
                };
                self.destroy_tower(t, TOWER_DESTROY_BACK, gate_out);
                _back_tower_result_zocl { byErrCode: 0, wItemSerial: serial, dwLeftHP: hp }
            }
            None => _back_tower_result_zocl {
                byErrCode: error::WRONG_TABLE,
                wItemSerial: u16::MAX,
                dwLeftHP: 0,
            },
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: result.encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// `_TowerAllReturn`: at logout and at a class reset.
    pub(crate) fn return_all_towers(
        &mut self,
        slot: u16,
        code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        for t in self.towers_of(slot) {
            let bag = &self.players[usize::from(slot)].m_dbInven;
            let item = bag.find_by_serial(self.guard_towers[usize::from(t)].m_wItemSerial);
            if let Some(at) = item.filter(|_| code == TOWER_DESTROY_LOGOUT) {
                let t = &self.guard_towers[usize::from(t)];
                self.m_TowersToRestore.push(TowerToRestore {
                    m_dwMasterSerial: t.m_dwMasterSerial,
                    m_byItemIndex: at as u8,
                    m_wMapIndex: t.m_wMapIndex,
                    m_wMapLayer: t.m_wMapLayer,
                    m_fCurPos: t.m_fCurPos,
                    m_bComplete: t.m_bComplete,
                    m_u64PushMs: self.now_ms(),
                });
            }
            self.destroy_tower(t, code, gate_out);
        }
    }

    /// The towers of the last visit stand again when the player is back within five minutes
    /// (`.c:50560-50600`): `[17, 30]` for each.
    pub(crate) fn restore_towers(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        self.m_TowersToRestore.retain(|t| now.saturating_sub(t.m_u64PushMs) <= RESTORE_MS);
        let Some(tables) = self.data_tables.clone() else { return };
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else { return };
        let mine = |t: &TowerToRestore| t.m_dwMasterSerial == me.serial;
        let (back, rest) = std::mem::take(&mut self.m_TowersToRestore).into_iter().partition(mine);
        self.m_TowersToRestore = rest;
        let back: Vec<TowerToRestore> = back;
        for old in back {
            if self.tower_near(old.m_wMapIndex, old.m_wMapLayer, old.m_fCurPos) {
                continue;
            }
            let bag = &self.players[usize::from(slot)].m_dbInven;
            let Some((serial, index, hp)) = bag
                .m_pStorageList
                .get(usize::from(old.m_byItemIndex))
                .filter(|i| i.m_bLoad && i.m_byTableCode == TOWER_TABLE && !i.m_bLock)
                .map(|i| (i.m_wSerial, i.m_wItemIndex, i.m_dwDur as u32))
            else {
                continue;
            };
            let Some(row) = tables.guard_tower_row(index) else { continue };
            let place = Unit { map: old.m_wMapIndex, layer: old.m_wMapLayer, ..me };
            let Some(t_slot) =
                self.put_tower(&place, serial, index, row, old.m_fCurPos, hp, gate_out)
            else {
                continue;
            };
            let t = &mut self.guard_towers[usize::from(t_slot)];
            t.m_bComplete = old.m_bComplete;
            let mut body = serial.to_le_bytes().to_vec();
            body.extend(t.m_wRecIndex.to_le_bytes());
            body.extend(t_slot.to_le_bytes());
            body.extend(t.m_dwObjSerial.to_le_bytes());
            gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(17, 30, body) });
        }
    }

    fn send_tower_hp(&self, tower: &CGuardTower, hp: u32, gate_out: &mut Vec<ClientGateCommand>) {
        if let Some(slot) = self.online_master(tower.m_wMasterSlot, tower.m_dwMasterSerial) {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _alter_tower_hp_zocl { wItemSerial: tower.m_wItemSerial, dwLeftHP: hp }
                    .encode_for_mode(self.cfg.wire_mode),
            });
        }
    }

    /// Native: `CGuardTower::SetDamage`: also shoots back at an attacker out of its range.
    pub(crate) fn tower_set_damage(
        &mut self,
        tower_slot: u16,
        damage: i32,
        att: &Unit,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let i = usize::from(tower_slot);
        let Some(t) = self.guard_towers.get_mut(i).filter(|t| t.m_bLive) else {
            return;
        };
        if damage > 1 {
            t.m_dwHP = t.m_dwHP.saturating_sub(damage as u32);
        }
        if t.m_dwHP == 0 {
            self.destroy_tower(tower_slot, TOWER_DESTROY_DIE, gate_out);
            return;
        }
        let far = dist_flat(t.m_fCurPos, att.pos) > t.m_Row.m_nGADst as f32;
        let old = t.m_Target;
        let t = self.guard_towers[i].clone();
        self.send_tower_hp(&t, t.m_dwHP, gate_out);
        if far {
            let weaker = old
                .and_then(|(id, index, _)| self.unit(id, index))
                .is_none_or(|old| att.level < old.level);
            if weaker {
                self.guard_towers[i].m_Target = Some((att.id, att.index, att.serial));
            }
        }
    }

    /// Native: `CGuardTower::Destroy` (`[3, 27]`). The item comes back with the HP that are left;
    /// a destroyed tower is lost.
    pub fn destroy_tower(
        &mut self,
        tower_slot: u16,
        destroy_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let i = usize::from(tower_slot);
        if !self.guard_towers.get(i).is_some_and(|t| t.m_bLive) {
            return;
        }
        let t = std::mem::replace(&mut self.guard_towers[i], CGuardTower::empty(tower_slot));
        self.active_tower_slots.retain(|&s| s != tower_slot);
        self.free_tower_slots.push(tower_slot);

        let master = self.online_master(t.m_wMasterSlot, t.m_dwMasterSerial);
        if let Some(master) = master {
            let lost = destroy_code == TOWER_DESTROY_DIE;
            if lost {
                self.send_tower_hp(&t, 0, gate_out);
            }
            let bag = &mut self.players[usize::from(master)].m_dbInven;
            if let Some(item) = bag.GetPtrFromSerialMut(t.m_wItemSerial) {
                if lost {
                    item.clear_preserving_index();
                } else {
                    item.m_bLock = false;
                    item.m_dwDur = u64::from(t.m_dwHP);
                }
            }
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(t.m_wMapIndex, t.m_fCurPos, master),
            except_slot: None,
            frame: _tower_destroy_zocl {
                wIndex: tower_slot,
                dwSerial: t.m_dwObjSerial,
                byDestroyCode: destroy_code,
                dwMasterSerial: t.m_dwMasterSerial,
            }
            .encode(),
        });
    }

    /// Native: `NotifyOwnerAttackInform`: the towers turn to what their master attacks.
    pub(crate) fn towers_help_master(&mut self, slot: u16, dst: &Unit) {
        let target = Some((dst.id, dst.index, dst.serial));
        for t in self.towers_of(slot) {
            let t = &mut self.guard_towers[usize::from(t)];
            if (t.m_wMapIndex, t.m_wMapLayer) == (dst.map, dst.layer)
                && t.m_MasterSetTarget != target
                && (dst.pos[1] - t.m_fCurPos[1]).abs() <= 400.0
                && t.reaches(dst)
            {
                t.m_MasterSetTarget = target;
                t.m_Target = None;
            }
        }
    }

    /// Native: `CGuardTower::IsValidTarget`.
    fn tower_target(&self, me: &Unit, target: (u8, u16, u32)) -> Option<Unit> {
        let t = &self.guard_towers[usize::from(me.index)];
        let dst = self
            .unit(target.0, target.1)
            .filter(|d| d.serial == target.2 && d.is_with(me))?;
        let hidden = dst.id == OBJ_ID_PLAYER && self.is_unseen(dst.index);
        if hidden
            || !self.can_be_attacked(&dst, true)
            || !t.reaches(&dst)
            || self.side_of(me, &dst) != Some(true)
            || (dst.id != OBJ_ID_MONSTER && self.in_town(&dst))
        {
            return None;
        }
        if dst.id == OBJ_ID_MONSTER {
            let (id, index, _) = self.monsters[usize::from(dst.index)].m_Target?;
            let victim = self.unit(id, index)?;
            if t.m_MasterSetTarget != Some(target) && victim.race == me.race {
                return None;
            }
        }
        Some(dst)
    }

    /// Native: `SearchNearEnemy` of towers (players and animus) and traps (players only): a random
    /// one of the first ten with a free line.
    fn near_enemy(&mut self, me: &Unit, range: f32, height: f32, animus: bool) -> Option<Unit> {
        let players = (0..MAX_PLAYER as u16).map(|s| (OBJ_ID_PLAYER, s));
        let summoned = self.active_animus_slots.iter().map(|&s| (OBJ_ID_ANIMUS, s));
        let found: Vec<Unit> = players
            .chain(summoned.filter(|_| animus))
            .filter_map(|(id, s)| self.unit(id, s))
            .filter(|d| {
                d.is_with(me)
                    && d.race != me.race
                    && (d.pos[1] - me.pos[1]).abs() <= height
                    && dist_flat(d.pos, me.pos) <= range + d.width / 2.0
                    && !self.in_town(d)
                    && !(d.id == OBJ_ID_PLAYER && self.is_unseen(d.index))
                    && self.can_be_attacked(d, true)
            })
            .take(MAX_CANDIDATES)
            .collect();
        let start = self.m_CombatRng.next_range_u32(found.len() as u32) as usize;
        let mut order = found[start.min(found.len())..].iter().chain(&found[..start]);
        order.find(|d| self.line_is_free(me.map, me.pos, d.pos)).copied()
    }

    /// Native: `CGuardTower::Loop`.
    pub fn tick_active_towers(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for t_slot in self.active_tower_slots.clone() {
            let i = usize::from(t_slot);
            let Some(me) = self.unit(OBJ_ID_TOWER, t_slot) else {
                continue;
            };
            let t = &self.guard_towers[i];
            if !t.m_bComplete {
                if now > t.m_u64StartMakeMs + t.build_ms() {
                    self.guard_towers[i].m_bComplete = true;
                    gate_out.push(ClientGateCommand::CircleReport {
                        recipients: self.gather_entity_aoi(me.map, me.pos, me.owner),
                        except_slot: None,
                        frame: _tower_complete_inform_zocl {
                            dwTowerObjSerial: me.serial,
                            dwMasterSerial: self.guard_towers[i].m_dwMasterSerial,
                        }
                        .encode(),
                    });
                    let (master, row) =
                        (self.guard_towers[i].m_wMasterSlot, self.guard_towers[i].m_wRecIndex);
                    self.quest_built(master, TOWER_TABLE, row, gate_out);
                }
                continue;
            }
            let range = t.m_Row.m_nGADst as f32;
            let target = match t.m_Target.or(t.m_MasterSetTarget) {
                Some(target) => Some(target),
                None => self
                    .near_enemy(&me, range, 400.0, true)
                    .map(|d| (d.id, d.index, d.serial)),
            };
            let dst = target.and_then(|target| self.tower_target(&me, target));
            let t = &mut self.guard_towers[i];
            t.m_Target = dst.map(|d| (d.id, d.index, d.serial));
            let Some(dst) = dst else {
                t.m_MasterSetTarget = None;
                continue;
            };
            if now > t.m_u64NextAttackMs {
                t.m_u64NextAttackMs = now + t.m_Row.m_nGASpd.max(0) as u64;
                self.tower_attack(&me, dst, gate_out);
            }
        }
    }

    fn tower_attack(&mut self, me: &Unit, dst: Unit, gate_out: &mut Vec<ClientGateCommand>) {
        if !self.line_is_free(me.map, dst.pos, me.pos) {
            return;
        }
        let r = &self.guard_towers[usize::from(me.index)].m_Row;
        let param = AttackParam {
            tol: r.m_nProperty,
            min_af: r.m_nGAMinAF,
            max_af: r.m_nGAMaxAF,
            min_sel: r.m_nGAMinSelProb,
            max_sel: r.m_nGAMaxSelProb,
            hit: HitRule::Summon { skill: r.m_nAttSklUnit, level_scale: 10 },
            weapon_gap: r.m_fAttGap,
            ..AttackParam::default()
        };
        let counter = CounterRule::Normal { near: false };
        let swing = self.resolve_attack(me, &param, Splash::Single, dst.pos, Some(dst), counter);
        let damage = swing.hits.first().map_or(0, |h| h.damage);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, me.pos, me.owner),
            except_slot: None,
            frame: _attack_tower_inform_zocl {
                dwAtterSerial: me.serial,
                byAttackPart: swing.first_part(),
                bCritical: swing.critical,
                byDstID: dst.id,
                dwDstSerial: dst.serial,
                dwDamage: damage as u32,
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
        self.apply_swing(me, &swing, gate_out);
    }

    /// `[17, 27]` -> `[17, 28]`, `[17, 29]` and `[3, 213]`.
    pub fn pc_MakeTrapRequest(
        &mut self,
        slot: u16,
        req: &_make_trap_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return;
        };
        let (code, serial) = match self.make_trap(&me, req, gate_out) {
            Ok(serial) => (0, serial),
            Err(code) => (code, u32::MAX),
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _make_trap_result_zocl {
                byErrCode: code,
                dwTrapObjSerial: serial,
                wLeftFP: self.players[usize::from(slot)].fp16(),
            }
            .encode(),
        });
    }

    fn make_trap(
        &mut self,
        me: &Unit,
        req: &_make_trap_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<u32, u8> {
        let slot = me.index;
        let idx = usize::from(slot);
        let tables = self.data_tables.clone().ok_or(error::NO_ROOM)?;
        let pos = req.zPos.map(f32::from);
        let full = self.traps_of(slot).len() >= self.players[idx].max_traps(&tables);
        let placing = self.check_placing(me, req.wSkillIndex, pos, full, EFFECT_LAY_TRAP)?;
        let p = &self.players[idx];
        let at = p.m_dbInven.find_by_serial(req.wTrapItemSerial).ok_or(error::NO_ITEM)?;
        let item = &p.m_dbInven.m_pStorageList[at];
        if item.m_byTableCode != TRAP_TABLE {
            return Err(error::WRONG_TABLE);
        }
        let rec_index = item.m_wItemIndex;
        let row = tables.trap_row(rec_index).ok_or(error::NO_ITEM)?;
        let crowded = self.active_trap_slots.iter().any(|&t| {
            let t = &self.traps[usize::from(t)];
            (t.m_wMapIndex, t.m_wMapLayer) == (me.map, me.layer)
                && (t.m_fCurPos[1] - pos[1]).abs() <= 100.0
                && dist_flat(t.m_fCurPos, pos) < t.m_Row.m_fReactionDst.trunc()
        });
        if crowded {
            return Err(error::OTHER_NEAR);
        }
        let enemy_inside = (0..MAX_PLAYER as u16).any(|s| {
            self.unit(OBJ_ID_PLAYER, s).is_some_and(|u| {
                u.is_with(me) && u.race != me.race && row.m_fGADst > dist_flat(u.pos, pos)
            })
        });
        if enemy_inside {
            return Err(error::DELAY);
        }
        if p.m_dwFP < placing.need[1] {
            return Err(error::FP);
        }
        let level = tables
            .get_item_proto(TRAP_TABLE, rec_index)
            .map_or(0, |proto| proto.level_lim);
        let ranger = |c: u16| tables.class_row(c).is_some_and(|r| r.m_nClass == 1);
        if level >= 40 && !p.m_wClassHistory[..2].iter().all(|&c| ranger(c)) {
            return Err(error::TRAP_CLASS);
        }

        let t_slot = self.free_trap_slots.pop().ok_or(error::NO_ROOM)?;
        let serial = self.next_trap_serial;
        self.next_trap_serial = serial.wrapping_add(1).max(TRAP_SERIAL_BASE);
        self.spend_gauges(slot, placing.need, gate_out);
        let p = &mut self.players[idx];
        if IsOverLapItem(TRAP_TABLE) {
            let left = p
                .Emb_AlterDurPoint(STORAGE_POS_INVEN, at as u8, -1)
                .map_or(0, |(_, left)| left);
            Self::send_adjust_amount(slot, req.wTrapItemSerial, left, gate_out);
        } else {
            p.Emb_DelStorage(STORAGE_POS_INVEN, at as u8);
        }
        self.traps[usize::from(t_slot)] = CTrap {
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wMasterSlot: slot,
            m_dwMasterSerial: me.serial,
            m_byRaceCode: me.race,
            m_wRecIndex: rec_index,
            m_dwHP: row.m_fMaxHP.max(1.0) as u32,
            m_Row: row,
            m_wMapIndex: me.map,
            m_wMapLayer: me.layer,
            m_fCurPos: pos,
            m_u64StartMakeMs: self.now_ms(),
            ..CTrap::empty(t_slot)
        };
        self.active_trap_slots.push(t_slot);
        self.set_attack_delay(slot, placing.delay);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, pos, Some(slot)),
            except_slot: None,
            frame: _trap_create_zocl {
                wRecIndex: rec_index,
                wIndex: t_slot,
                dwSerial: serial,
                zPos: req.zPos,
                dwMasterSerial: me.serial,
                byRaceCode: me.race,
            }
            .encode(),
        });
        self.send_trap_count(slot, gate_out);
        Ok(serial)
    }

    /// `SendMsg_AdjustAmountInform` (`[20, 3]`): the amount of a bag item that is left.
    pub(crate) fn send_adjust_amount(
        slot: u16,
        serial: u16,
        left: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut body = vec![STORAGE_POS_INVEN];
        body.extend_from_slice(&serial.to_le_bytes());
        body.extend_from_slice(&(left.min(u64::from(u32::MAX)) as u32).to_le_bytes());
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(20, 3, body) });
    }

    fn send_trap_count(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let byNum = self.traps_of(slot).len().min(255) as u8;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _made_trap_num_inform_zocl { byNum }.encode(),
        });
    }

    /// `[17, 38]` -> `[17, 39]` and `[3, 208]`.
    pub fn pc_BackTrapRequest(
        &mut self,
        slot: u16,
        req: &_back_trap_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let mine = self
            .traps_of(slot)
            .into_iter()
            .find(|t| self.traps[usize::from(*t)].m_dwObjSerial == req.dwTrapObjSerial);
        let code = match mine {
            None => error::NO_ITEM,
            Some(t) => {
                let trap = &self.traps[usize::from(t)];
                let away = dist_flat(self.players[idx].m_fCurPos, trap.m_fCurPos);
                if trap.m_wMapIndex != self.players[idx].m_wMapIndex
                    || away > TRAP_TAKE_BACK_DISTANCE
                {
                    error::TOO_FAR_TO_TAKE
                } else {
                    let rec_index = trap.m_wRecIndex;
                    self.take_trap_back(slot, rec_index, req.wAddSerial, gate_out);
                    self.destroy_trap(t, TRAP_DESTROY_BACK, gate_out);
                    0
                }
            }
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _back_trap_result_zocl { byErrCode: code }.encode(),
        });
    }

    /// Native: `CPlayer::_TrapReturn`: onto the stack that the client names, else as a new item.
    fn take_trap_back(
        &mut self,
        slot: u16,
        rec_index: u16,
        add_serial: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        if add_serial != u16::MAX {
            let left = match p.m_dbInven.GetPtrFromSerialMut(add_serial) {
                Some(item) => {
                    if !item.m_bLock
                        && item.m_byTableCode == TRAP_TABLE
                        && item.m_wItemIndex == rec_index
                    {
                        item.m_dwDur = (item.m_dwDur + 1).min(99.max(item.m_dwDur));
                    }
                    item.m_dwDur
                }
                None => 0,
            };
            Self::send_adjust_amount(slot, add_serial, left, gate_out);
            return;
        }
        let mut item = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: TRAP_TABLE,
            m_wItemIndex: rec_index,
            m_dwDur: 1,
            m_wSerial: INVALID_ITEM_SERIAL,
            ..Default::default()
        };
        if p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_none() {
            let (map, pos) = (p.m_wMapIndex, p.m_fCurPos);
            let thrower = _CHRID { byID: OBJ_ID_PLAYER, wIndex: slot, dwSerial: p.m_dwAvatorSerial };
            let race = p.race_index();
            self.CreateItemBox(item, Some(slot), None, thrower, race, 1, map, pos, false, gate_out);
            return;
        }
        item.m_wSerial = p.GetNewItemSerial();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _reward_add_item_zocl {
                byTableCode: TRAP_TABLE,
                wItemIndex: rec_index,
                dwDur: 1,
                dwLv: item.m_dwLv,
                wItemSerial: item.m_wSerial,
                byReason: 6,
                byCsMethod: 0,
                dwT: 0,
            }
            .encode(),
        });
        p.Emb_AddInven(item);
    }

    pub(crate) fn destroy_all_traps(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.destroy_traps_with(slot, TRAP_DESTROY_BACK, gate_out);
    }

    pub(crate) fn destroy_traps_with(
        &mut self,
        slot: u16,
        code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        for t in self.traps_of(slot) {
            self.destroy_trap(t, code, gate_out);
        }
    }

    /// The towers of a closing dungeon go back to their masters (`.c:258575`).
    pub(crate) fn return_towers_of_layer(
        &mut self,
        map: u16,
        layer: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        for t in self.active_tower_slots.clone() {
            let tower = &self.guard_towers[usize::from(t)];
            if (tower.m_wMapIndex, tower.m_wMapLayer) == (map, layer) {
                self.destroy_tower(t, TOWER_DESTROY_BACK, gate_out);
            }
        }
    }

    /// Native: `CTrap::Destroy` (`[3, 208]`).
    pub fn destroy_trap(
        &mut self,
        trap_slot: u16,
        destroy_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let i = usize::from(trap_slot);
        if !self.traps.get(i).is_some_and(|t| t.m_bLive) {
            return;
        }
        let t = std::mem::replace(&mut self.traps[i], CTrap::empty(trap_slot));
        self.active_trap_slots.retain(|&s| s != trap_slot);
        self.free_trap_slots.push(trap_slot);
        let master = self.online_master(t.m_wMasterSlot, t.m_dwMasterSerial);
        if let Some(master) = master {
            self.send_trap_count(master, gate_out);
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(t.m_wMapIndex, t.m_fCurPos, master),
            except_slot: None,
            frame: _trap_destroy_zocl { dwSerial: t.m_dwObjSerial, byDestroyCode: destroy_code }
                .encode(),
        });
    }

    /// Native: `CTrap::SetDamage`: a hit trap shows itself, a destroyed one goes off.
    pub(crate) fn trap_set_damage(
        &mut self,
        trap_slot: u16,
        damage: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let now = self.now_ms();
        let Some(t) = self.traps.get_mut(usize::from(trap_slot)).filter(|t| t.m_bLive) else {
            return;
        };
        if damage > 1 {
            t.m_dwHP = t.m_dwHP.saturating_sub(damage as u32);
        }
        if t.m_dwHP > 0 {
            t.m_u64RevealedUntilMs = now + TRAP_REVEAL_MS;
            return;
        }
        self.trap_attack(trap_slot, gate_out);
        self.destroy_trap(trap_slot, TRAP_DESTROY_DIE, gate_out);
    }

    fn trap_attack(&mut self, trap_slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(me) = self.unit(OBJ_ID_TRAP, trap_slot) else {
            return;
        };
        let r = &self.traps[usize::from(trap_slot)].m_Row;
        let param = AttackParam {
            tol: r.m_nProperty,
            min_af: r.m_nGAMinAF,
            max_af: r.m_nGAMaxAF,
            min_sel: r.m_nGAMinSelProb,
            max_sel: r.m_nGAMaxSelProb,
            hit: HitRule::Summon { skill: r.m_nAttSklUnit, level_scale: 10 },
            weapon_gap: 1.0,
            ..AttackParam::default()
        };
        let splash = Splash::Area { radius: r.m_fGADst as i32 };
        let swing = self.resolve_attack(&me, &param, splash, me.pos, None, CounterRule::Never);
        if swing.hits.is_empty() {
            return;
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, me.pos, me.owner),
            except_slot: None,
            frame: _attack_trap_inform_zocl {
                dwAtterSerial: me.serial,
                bCritical: swing.critical,
                DamList: swing.dam_list(),
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
        // Gone from the lists first, so that two traps never set each other off for ever.
        self.traps[usize::from(trap_slot)].m_dwHP = 0;
        self.apply_swing(&me, &swing, gate_out);
    }

    /// Native: `CTrap::Loop`.
    pub fn tick_active_traps(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        for t_slot in self.active_trap_slots.clone() {
            let i = usize::from(t_slot);
            let Some(me) = self.unit(OBJ_ID_TRAP, t_slot) else {
                continue;
            };
            let t = &self.traps[i];
            let age = now.saturating_sub(t.m_u64StartMakeMs);
            if !t.m_bComplete {
                if age > t.m_Row.m_nExpTimeSec.max(0) as u64 * 1000 {
                    self.traps[i].m_bComplete = true;
                    gate_out.push(ClientGateCommand::CircleReport {
                        recipients: self.gather_entity_aoi(me.map, me.pos, me.owner),
                        except_slot: None,
                        frame: _trap_complete_inform_zocl { dwTrapObjSerial: me.serial }.encode(),
                    });
                    let (master, row) = (self.traps[i].m_wMasterSlot, self.traps[i].m_wRecIndex);
                    self.quest_built(master, TRAP_TABLE, row, gate_out);
                }
            } else if age > t.m_Row.m_nUpkeepTimeMin.max(0) as u64 * 60_000 {
                self.destroy_trap(t_slot, TRAP_DESTROY_EXPIRE, gate_out);
                continue;
            } else {
                let range = t.m_Row.m_fReactionDst.trunc();
                if self.near_enemy(&me, range, 100.0, false).is_some() {
                    self.trap_attack(t_slot, gate_out);
                    self.destroy_trap(t_slot, TRAP_DESTROY_TRIGGER, gate_out);
                    continue;
                }
            }
            let revealed = now < self.traps[i].m_u64RevealedUntilMs;
            if revealed != self.traps[i].m_bShownRevealed {
                self.traps[i].m_bShownRevealed = revealed;
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: self.gather_entity_aoi(me.map, me.pos, me.owner),
                    except_slot: None,
                    frame: _trap_alter_transpar_inform_zocl {
                        dwTrapSerial: me.serial,
                        bTranspar: !revealed,
                    }
                    .encode(),
                });
            }
        }
    }

    /// `[4, 14]` and `[4, 168]` for a player that enters a map. `wCompLeftSec` is really the time
    /// since the start of the building, like in the original (`.c:137870`).
    pub fn send_aoi_towers_and_traps_to_player(
        &self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return;
        };
        let now = self.now_ms();
        let seconds = |complete: bool, start: u64| {
            let age = now.saturating_sub(start) / 1000;
            if complete { 0 } else { age.min(u64::from(u16::MAX)) as u16 }
        };
        for &t in &self.active_tower_slots {
            let t = &self.guard_towers[usize::from(t)];
            if (t.m_wMapIndex, t.m_wMapLayer) != (me.map, me.layer) {
                continue;
            }
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _tower_fixpositon_zocl {
                    wRecIndex: t.m_wRecIndex,
                    wIndex: t.m_wIndex,
                    dwSerial: t.m_dwObjSerial,
                    zCur: float_to_short3(t.m_fCurPos),
                    wCompLeftSec: seconds(t.m_bComplete, t.m_u64StartMakeMs),
                    dwMasterSerial: t.m_dwMasterSerial,
                }
                .encode(),
            });
        }
        for &t in &self.active_trap_slots {
            let t = &self.traps[usize::from(t)];
            if (t.m_wMapIndex, t.m_wMapLayer) != (me.map, me.layer) {
                continue;
            }
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _trap_fixpositon_zocl {
                    wRecIndex: t.m_wRecIndex,
                    wIndex: t.m_wIndex,
                    dwSerial: t.m_dwObjSerial,
                    zCur: float_to_short3(t.m_fCurPos),
                    wCompLeftSec: seconds(t.m_bComplete, t.m_u64StartMakeMs),
                    dwMasterSerial: t.m_dwMasterSerial,
                    bTranspar: !t.m_bShownRevealed,
                    byRaceCode: t.m_byRaceCode,
                }
                .encode(),
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::inventory::_STORAGE_LIST_db_con;
    use crate::test_support::{bodies, fighter, flat_world, live_tables};
    use zs_protocol::summon_wire::_make_tower_material;
    use zs_protocol::WireMode;

    /// A player whose class can use the class skill that makes towers or traps.
    fn builder(temp_effect: i32) -> Option<(CMainThread, u16)> {
        let tables = live_tables()?;
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
        fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
        let skills = (0..tables.m_tblEffectData[2].record_count() as u16).filter(|s| {
            tables.effect_row(2, *s).is_some_and(|e| e.m_nTempEffectType == temp_effect)
        });
        for skill in skills {
            let name = tables.effect_code_name(2, skill).unwrap();
            for class in 0..tables.m_tblClass.record_count() as u16 {
                let p = &mut sim.players[0];
                p.m_wClassRecordIndex = class;
                if p.class_skill_grade(&tables, &name).is_some() {
                    p.m_byRaceCode = match tables.class_row(class).unwrap().m_nRaceCode {
                        0 => 0,
                        1 => 2,
                        _ => 4,
                    };
                    return Some((sim, skill));
                }
            }
        }
        panic!("no class can use effect {temp_effect}");
    }

    fn put(sim: &mut CMainThread, at: usize, table: u8, index: u16, dur: u64) -> u16 {
        let serial = 100 + at as u16;
        sim.players[0].m_dbInven.m_pStorageList[at] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: at as u8,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_dwDur: dur,
            m_wSerial: serial,
            ..Default::default()
        };
        serial
    }

    fn run(sim: &mut CMainThread, ms: u64, out: &mut Vec<ClientGateCommand>) {
        for _ in 0..ms / 50 {
            sim.tick_count += 1;
            sim.tick_active_towers(out);
            sim.tick_active_traps(out);
        }
    }

    #[test]
    fn live_rf_bin_tower_uses_materials_shoots_and_comes_back_if_present() {
        let Some((mut sim, skill)) = builder(EFFECT_MAKE_TOWER) else { return };
        let tables = sim.data_tables.clone().unwrap();
        let index = (0..tables.m_tblItemData[25].record_count() as u16)
            .find(|i| !tables.guard_tower_materials(*i).is_empty())
            .unwrap();
        let row = tables.guard_tower_row(index).unwrap();
        let tower_serial = put(&mut sim, 0, 25, index, u64::from(row.m_nMaxHP as u32));
        let mut material = Vec::new();
        for (part, (code, need)) in tables.guard_tower_materials(index).iter().enumerate() {
            let (table, item) = tables.resolve_item_code(code).unwrap();
            let serial = put(&mut sim, part + 1, table, item, 99);
            material.push(_make_tower_material {
                wItemSerial: serial,
                byMaterSlotIndex: part as u8,
                byAmount: *need as u8,
            });
        }
        let mut req = _make_tower_request_clzo {
            wSkillIndex: skill,
            zPos: [10, 0, 0],
            wTowerItemSerial: tower_serial,
            wConsumeItemSerial: [0xFFFF; 3],
            Material: Vec::new(),
        };
        let mut out = Vec::new();
        sim.pc_MakeTowerRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (17, 19))[0][0], error::MATERIAL_COUNT);
        let need = u64::from(material[0].byAmount);
        req.Material = material;
        out.clear();
        sim.pc_MakeTowerRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (17, 19))[0][0], 0);
        let bag = &sim.players[0].m_dbInven.m_pStorageList;
        assert!(bag[0].m_bLock);
        assert_eq!(bag[1].m_dwDur, 99 - need);

        // An enemy player in range is shot once the tower stands.
        let enemy_race = if sim.players[0].race_index() == 0 { 2 } else { 0 };
        fighter(&mut sim, 1, enemy_race, 2002, [40.0, 0.0, 0.0]);
        sim.players[1].m_dwMaxHP = 1_000_000_000;
        sim.players[1].m_dwHP = 1_000_000_000;
        let built = sim.guard_towers[usize::from(sim.active_tower_slots[0])].build_ms();
        run(&mut sim, built, &mut out);
        assert_eq!(sim.players[1].m_dwHP, 1_000_000_000);
        run(&mut sim, 20_000, &mut out);
        assert!(sim.players[1].m_dwHP < 1_000_000_000);

        // A quick relog brings it back, finished and with its health.
        let tower = sim.active_tower_slots[0];
        sim.guard_towers[usize::from(tower)].m_dwHP = 77;
        sim.return_all_towers(0, TOWER_DESTROY_LOGOUT, &mut out);
        assert!(sim.active_tower_slots.is_empty());
        out.clear();
        // The login numbers the items again; the tower knows its place in the bag.
        sim.players[0].m_dbInven.m_pStorageList[0].m_wSerial = 900;
        sim.restore_towers(0, &mut out);
        let told = &bodies(&out, 0, (17, 30))[0];
        assert_eq!((told.len(), &told[..2]), (10, &900u16.to_le_bytes()[..]));
        let tower = sim.active_tower_slots[0];
        let t = &sim.guard_towers[usize::from(tower)];
        assert_eq!((t.m_dwHP, t.m_bComplete), (77, true));
        assert!(sim.players[0].m_dbInven.m_pStorageList[0].m_bLock);
        let req = _back_tower_request_clzo {
            dwTowerObjSerial: sim.guard_towers[usize::from(tower)].m_dwObjSerial,
        };
        sim.pc_BackTowerRequest(0, &req, &mut out);
        let item = &sim.players[0].m_dbInven.m_pStorageList[0];
        assert_eq!((item.m_dwDur, item.m_bLock), (77, false));
        assert!(sim.active_tower_slots.is_empty());
    }

    #[test]
    fn live_rf_bin_trap_waits_hidden_for_an_enemy_player_if_present() {
        let Some((mut sim, skill)) = builder(EFFECT_LAY_TRAP) else { return };
        let tables = sim.data_tables.clone().unwrap();
        let index = (0..tables.m_tblItemData[26].record_count() as u16)
            .find(|i| tables.get_item_proto(26, *i).is_some_and(|r| r.level_lim <= 30))
            .unwrap();
        let item = put(&mut sim, 0, 26, index, 1);
        let req = _make_trap_request_clzo {
            wSkillIndex: skill,
            zPos: [10, 0, 0],
            wTrapItemSerial: item,
            wConsumeItemSerial: [0xFFFF; 3],
        };
        let mut out = Vec::new();
        sim.pc_MakeTrapRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (17, 28))[0][0], 0);
        run(&mut sim, 60_000, &mut out);
        assert_eq!(sim.active_trap_slots.len(), 1);

        // A monster does not set it off, an enemy player does.
        sim.spawn_monster(0, 1, [10.0, 0.0, 0.0], None, None, &mut out).unwrap();
        run(&mut sim, 5_000, &mut out);
        assert_eq!(sim.active_trap_slots.len(), 1);
        let enemy_race = if sim.players[0].race_index() == 0 { 2 } else { 0 };
        fighter(&mut sim, 1, enemy_race, 2002, [12.0, 0.0, 0.0]);
        run(&mut sim, 5_000, &mut out);
        assert!(sim.active_trap_slots.is_empty());
    }
}
