//! Cora animus: recall, follow and attack logic, healing, growth and return.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CPlayer::pc_AnimusRecallRequest` (`.c:99751`), `pc_AnimusReturnRequest` (`.c:99986`),
//!   `pc_AnimusCommandRequest` (`.c:100009`), `pc_AnimusTargetRequest` (`.c:100033`),
//!   `_AnimusReturn` (`.c:100231`), `pc_AnimusInvenChange` (`.c:117241`)
//! - `CAnimus::AIInit` (`.c:133043`), `AlterExp` (`.c:133220`), `Attack` (`.c:133342`),
//!   `CalcDefExp` (`.c:133434`), `CalcAttExpForPlayer` (`.c:133623`), `Heal` (`.c:133805`),
//!   `Action` (`.c:133922`), `GetMoveTarget` (`.c:134086`), `Process` (`.c:134216`),
//!   `Loop` (`.c:134408`), `ChangeTarget_MasterCommand` (`.c:134482`), `SetDamage` (`.c:134682`),
//!   `make_gen_attack_param` (`.c:135401`), `SKILL::Init` (`.c:136077`), `GetDmg` (`.c:136161`)
//!
//! A charm is a normal item of table 24 in storage 4: `m_dwDur` is its EXP and `m_dwLv` its HP
//! (low word) and FP (high word).

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::native_rows::AnimusRow;
use zs_data::GameDataTables;
use zs_protocol::combat_wire::{_alter_hp_inform_zocl, _attack_gen_result_zocl};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::summon_wire::{
    OBJ_ID_ANIMUS, _animus_command_inform_zocl, _animus_command_request_clzo, _animus_create_zocl,
    _animus_destroy_zocl, _animus_exp_inform_zocl, _animus_fixpositon_zocl, _animus_fp_inform_zocl, _animus_hp_inform_zocl,
    _animus_move_zocl, _animus_recall_request_clzo, _animus_recall_result_zocl,
    _animus_return_result_zocl, _animus_target_request_clzo, _animus_target_result_zocl,
};
use zs_protocol::world_special_wire::{
    _storage_inven_change_request_clzo, _storage_inven_change_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::player_attack::Ammo;
const TABLE_BULLET: u8 = 10;
use crate::attack::{AttackParam, DAMAGE_BLOCK, HitRule, Splash};
use crate::battle::{dist_3d, dist_flat, CounterRule, Swing, Unit, OBJ_ID_PLAYER};
use crate::combat::CombatRng;
use crate::effect_param::{plus, rate};
use crate::growth::{ExpSource, StatReason, PARTY_KILL_EXP};
use crate::inventory::{_STORAGE_LIST_db_con, STORAGE_POS_ANIMUS, STORAGE_POS_INVEN};
use crate::mastery::MASTERY_SPECIAL;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `m_dbAnimus` slots.
pub const MAX_ANIMUS_PER_PLAYER: usize = 4;
/// Item table of the animus charms.
pub const ANIMUS_TABLE: u8 = 24;
pub const ANIMUS_SERIAL_BASE: u32 = 0x3000_0001;

/// `m_byRoleCode`: near fighter that levels by being hit.
pub const ANIMUS_ROLE_GUARD: u8 = 1;
/// Hits everybody around its target.
pub const ANIMUS_ROLE_AREA: u8 = 2;
pub const ANIMUS_ROLE_HEALER: u8 = 3;
pub const ANIMUS_ROLE_ATTACKER: u8 = 4;

/// `m_dwAIMode`: acts on its target, or walks along with the master.
const MODE_ACT: u8 = 0;
/// Drops everything and goes back until the master is in attack range.
const MODE_BACK: u8 = 1;

/// `byReturnType` of `_AnimusReturn`.
pub(crate) const RETURN_ORDERED: u8 = 0;
/// Defeated, or idle for a minute.
pub(crate) const RETURN_BEATEN: u8 = 1;
/// The master died, hid or left.
pub(crate) const RETURN_FORCED: u8 = 2;
/// `s_AnimusReturnDelay` (`.c:71015`).
const MASTER_DIED_MS: u64 = 5_000;
/// Too far away or another map: the next recall of the same charm is free.
pub(crate) const RETURN_TOO_FAR: u8 = 3;

const RECALL_FP: u32 = 60;
const RECALL_WAIT_MS: u64 = 30_000;
const MAX_MASTER_DISTANCE: f32 = 300.0;
const MAX_TARGET_DISTANCE: f32 = 400.0;
const IDLE_RETURN_MS: u64 = 60_000;
const THINK_MS: u64 = 100;
/// Fire, water, soil and wind do not matter for an animus.
const NO_ELEMENT: i32 = -1;

/// HP and FP of a charm, packed like `_ANIMUS_DB_BASE::_animus_param`.
pub fn pack_animus_param(hp: u32, fp: u32) -> u32 {
    hp.min(0xFFFF) | (fp.min(0xFFFF) << 16)
}

/// Native: `GetMaxParamFromExp` (`.c:135587`): the full HP and FP of a new charm.
pub fn new_charm_gauges(tables: &GameDataTables, item_index: u16) -> u32 {
    let row = tables.animus_row(item_index, 0).unwrap_or_default();
    pack_animus_param(row.m_nMaxHP.max(0) as u32, row.m_nMaxFP.max(0) as u32)
}

/// Swaps the contents of two storage cells; each cell keeps its place in its list.
pub(crate) fn exchange(a: &mut _STORAGE_LIST_db_con, b: &mut _STORAGE_LIST_db_con) {
    std::mem::swap(a, b);
    std::mem::swap(&mut a.m_byStorageIndex, &mut b.m_byStorageIndex);
    a.m_byClientIndex = a.m_byStorageIndex;
    b.m_byClientIndex = b.m_byStorageIndex;
}

/// Native `SKILL::Init`: the attack points are rolled once, when the animus appears.
fn roll_attack_points(std: i32, rng: &mut CombatRng) -> (i32, i32) {
    let half = (std as f32 * 0.9) as i32;
    let min = if std > half {
        half + rng.next_range_u32((std - half) as u32) as i32
    } else {
        0
    };
    (min, 2 * std - min)
}

/// A summoned animus. The slot in `CMainThread::animus` is the slot of its master.
#[derive(Debug, Clone)]
pub struct CAnimus {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wMasterSlot: u16,
    pub m_dwMasterSerial: u32,
    /// Slot of the charm in `m_dbAnimus`.
    pub m_byItemSlot: u8,
    pub m_wItemSerial: u16,
    /// Record of the charm, `m_byClassCode`.
    pub m_wRecIndex: u16,
    pub m_byRole: u8,
    pub m_Row: AnimusRow,
    pub m_byLevel: u8,
    pub m_dwExp: u64,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_dwFP: u32,
    pub m_dwMaxFP: u32,
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
    pub m_fTarPos: [f32; 3],
    pub m_bMove: bool,
    pub m_fMoveSpeed: f32,
    m_byMode: u8,
    /// Object id, index and serial.
    m_Target: Option<(u8, u16, u32)>,
    /// `m_Skill[0]`: smallest and largest attack points.
    m_AttackPoint: (i32, i32),
    m_u64ReadyMs: u64,
    m_u64ThinkMs: u64,
    m_u64StunUntilMs: u64,
    m_u64IdleSinceMs: u64,
    m_u64NextEatFpMs: u64,
    /// `m_byNextRecallReturn`: the animus asks to go back.
    m_byAskReturn: Option<u8>,
    /// The master died: it goes home at this time.
    m_MasterDied: Option<u64>,
}

impl CAnimus {
    pub(crate) fn walks_to(&self) -> Option<[f32; 3]> {
        self.m_bMove.then_some(self.m_fTarPos)
    }

    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wMasterSlot: slot,
            m_dwMasterSerial: 0,
            m_byItemSlot: 0xFF,
            m_wItemSerial: 0xFFFF,
            m_wRecIndex: 0,
            m_byRole: 0,
            m_Row: AnimusRow::default(),
            m_byLevel: 1,
            m_dwExp: 0,
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_dwFP: 0,
            m_dwMaxFP: 0,
            m_wMapIndex: 0,
            m_fCurPos: [0.0; 3],
            m_fTarPos: [0.0; 3],
            m_bMove: false,
            m_fMoveSpeed: 0.0,
            m_byMode: MODE_BACK,
            m_Target: None,
            m_AttackPoint: (0, 0),
            m_u64ReadyMs: 0,
            m_u64ThinkMs: 0,
            m_u64StunUntilMs: 0,
            m_u64IdleSinceMs: 0,
            m_u64NextEatFpMs: 0,
            m_byAskReturn: None,
            m_MasterDied: None,
        }
    }

    pub fn clear(&mut self) {
        *self = Self::empty(self.m_wIndex);
    }

    fn apply_row(&mut self, row: AnimusRow) {
        self.m_byLevel = row.m_nLevel.clamp(1, 255) as u8;
        self.m_dwMaxHP = row.m_nMaxHP.max(1) as u32;
        self.m_dwMaxFP = row.m_nMaxFP.max(1) as u32;
        self.m_Row = row;
    }

    fn stop(&mut self) {
        self.m_bMove = false;
        self.m_fTarPos = self.m_fCurPos;
    }

    /// Native: `SKILL::GetDmg` with a rate, the heal of an Inanna.
    fn roll_heal(&self, rate: f32, rng: &mut CombatRng) -> u32 {
        let std = (self.m_Row.m_nAttFcStd as f32 * rate) as i32;
        let (min, max) = roll_attack_points(std, rng);
        if std <= min || max <= std {
            return 0;
        }
        let roll = rng.next_range_u32(100) as i32;
        let low = self.m_Row.m_nMinAFSelProb;
        let value = if roll <= low {
            min + rng.next_range_u32((std - min) as u32) as i32
        } else if roll <= low + self.m_Row.m_nMaxAFSelProb {
            std + rng.next_range_u32((max - std) as u32) as i32
        } else {
            let max = max as f32;
            (max * (max + 125.0) / (max + 50.0) + 0.5) as i32
        };
        value.max(0) as u32
    }
}

impl CPlayer {
    /// Whether the classes of the character may use a charm (`.c:99826-99856`, `.c:117338-117369`).
    fn animus_class_ok(&self, tables: &GameDataTables, item_index: u16) -> bool {
        let Some(item) = tables.animus_item_row(item_index) else {
            return false;
        };
        if item.m_nAnimusType == 1 {
            let summoner = |c: u16| tables.class_row(c).is_some_and(|r| r.m_nClass == 3);
            return summoner(self.m_wClassHistory[0]) && summoner(self.m_wClassRecordIndex);
        }
        self.class_chain()
            .filter_map(|c| tables.class_row(c))
            .any(|r| r.m_bAnimusUsable != 0)
    }

    /// Native: `CPlayer::AutoRecover_Animus` (`.c:54694`), without the summoned one.
    fn recover_charms(&mut self, tables: &GameDataTables, full: bool, summoned: Option<u8>) -> bool {
        let mut changed = false;
        for (i, item) in self.m_dbAnimus.m_pStorageList.iter_mut().enumerate() {
            if !item.m_bLoad || summoned == Some(i as u8) {
                continue;
            }
            let Some(row) = tables.animus_row(item.m_wItemIndex, item.m_dwDur) else {
                continue;
            };
            let grow = |now: u32, unit: i32, max: i32| {
                let max = max.max(0) as u32;
                let next = if full { max } else { now.saturating_add(unit.max(0) as u32) };
                if now < max { next.min(max) } else { now }
            };
            let old = item.m_dwLv;
            item.m_dwLv = pack_animus_param(
                grow(old & 0xFFFF, row.m_nHPRecUnit, row.m_nMaxHP),
                grow(old >> 16, row.m_nFPRecUnit, row.m_nMaxFP),
            );
            changed |= old != item.m_dwLv;
        }
        changed
    }
}

impl CMainThread {
    pub(crate) fn has_animus(&self, slot: u16) -> bool {
        self.animus.get(usize::from(slot)).is_some_and(|a| a.m_bLive)
    }

    fn summoned_charm(&self, slot: u16) -> Option<u8> {
        let a = &self.animus[usize::from(slot)];
        a.m_bLive.then_some(a.m_byItemSlot)
    }

    pub(crate) fn recover_stored_animus(&mut self, slot: u16) {
        let summoned = self.summoned_charm(slot);
        if let Some(tables) = self.data_tables.clone() {
            self.players[usize::from(slot)].recover_charms(&tables, false, summoned);
        }
    }

    /// Effect 33: every stored charm gets full HP and FP. `false` when nothing changed.
    pub(crate) fn restore_stored_animus(&mut self, slot: u16) -> bool {
        let summoned = self.summoned_charm(slot);
        self.data_tables.clone().is_some_and(|tables| {
            self.players[usize::from(slot)].recover_charms(&tables, true, summoned)
        })
    }

    /// Writes EXP, HP and FP back to the charm.
    fn store_animus_state(&mut self, slot: u16) {
        let idx = usize::from(slot);
        let a = &self.animus[idx];
        let list = &mut self.players[idx].m_dbAnimus.m_pStorageList;
        if let Some(item) = list
            .get_mut(usize::from(a.m_byItemSlot))
            .filter(|i| i.m_bLoad && i.m_wSerial == a.m_wItemSerial)
        {
            item.m_dwDur = a.m_dwExp;
            item.m_dwLv = pack_animus_param(a.m_dwHP, a.m_dwFP);
        }
    }

    /// The charms the developer cheats change. The summoned one is locked and stays as it is.
    /// Place, record, serial and EXP of each.
    fn cheat_charms(&self, slot: u16) -> Vec<(usize, u16, u16, u64)> {
        let list = &self.players[usize::from(slot)].m_dbAnimus.m_pStorageList;
        list.iter()
            .enumerate()
            .filter(|(_, c)| c.m_bLoad && !c.m_bLock)
            .map(|(at, c)| (at, c.m_wItemIndex, c.m_wSerial, c.m_dwDur))
            .collect()
    }

    fn send_charm_exp(slot: u16, serial: u16, exp: u64, gate_out: &mut Vec<ClientGateCommand>) {
        let inform = _animus_exp_inform_zocl { wAnimusItemSerial: serial, dwExp: exp };
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: inform.encode() });
    }

    fn send_charm_gauges(
        &self,
        slot: u16,
        serial: u16,
        hp: u32,
        fp: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let mode = self.cfg.wire_mode;
        let hp = _animus_hp_inform_zocl { wAnimusItemSerial: serial, dwLeftHP: hp };
        out.push(ClientGateCommand::SendFrame { slot, frame: hp.encode_for_mode(mode) });
        let fp = _animus_fp_inform_zocl { wAnimusItemSerial: serial, dwLeftFP: fp };
        out.push(ClientGateCommand::SendFrame { slot, frame: fp.encode_for_mode(mode) });
    }

    /// Native: `dev_set_animus_lv` (`.c:94230`). Every charm gets the level, with full HP and FP.
    pub(crate) fn dev_set_animus_lv(
        &mut self,
        slot: u16,
        level: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if level <= 0 || level > i32::from(self.players[idx].m_byMaxLevel) {
            return false;
        }
        let Some(tables) = self.data_tables.clone() else { return false };
        for (at, record, serial, _) in self.cheat_charms(slot) {
            let Some(row) = tables.animus_row_of_level(record, level) else {
                return false;
            };
            // One EXP past the level below.
            let exp = if level == 1 {
                0
            } else {
                let Some(below) = tables.animus_row_of_level(record, level - 1) else {
                    return false;
                };
                below.m_nForLvUpExp.saturating_add(1)
            };
            let hp = row.m_nMaxHP.max(0) as u32;
            let fp = row.m_nMaxFP.max(0) as u32;
            let item = &mut self.players[idx].m_dbAnimus.m_pStorageList[at];
            item.m_dwDur = exp;
            item.m_dwLv = pack_animus_param(hp, fp);
            Self::send_charm_exp(slot, serial, exp, gate_out);
            self.send_charm_gauges(slot, serial, hp, fp, gate_out);
        }
        true
    }

    /// Native: `dev_set_animus_exp` (`.c:92764`).
    pub(crate) fn dev_set_animus_exp(
        &mut self,
        slot: u16,
        exp: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        for (at, _, serial, dur) in self.cheat_charms(slot) {
            if dur != exp {
                self.players[usize::from(slot)].m_dbAnimus.m_pStorageList[at].m_dwDur = exp;
                Self::send_charm_exp(slot, serial, exp, gate_out);
            }
        }
    }

    /// Native: `dev_full_animus_gauge` (`.c:94310`).
    pub(crate) fn dev_full_animus_gauge(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some(tables) = self.data_tables.clone() else { return false };
        for (at, record, serial, dur) in self.cheat_charms(slot) {
            let Some(row) = tables.animus_row(record, dur) else {
                return false;
            };
            let (hp, fp) = (row.m_nMaxHP.max(0) as u32, row.m_nMaxFP.max(0) as u32);
            self.players[usize::from(slot)].m_dbAnimus.m_pStorageList[at].m_dwLv =
                pack_animus_param(hp, fp);
            self.send_charm_gauges(slot, serial, hp, fp, gate_out);
        }
        true
    }

    /// The checks of `[22, 1]`. Returns the charm slot, its row, HP, FP and whether it is free.
    fn check_animus_recall(
        &mut self,
        slot: u16,
        req: &_animus_recall_request_clzo,
        tables: &GameDataTables,
    ) -> Result<(u8, AnimusRow, u32, u32, bool), u8> {
        let now = self.now_ms();
        let idx = usize::from(slot);
        let out = !self.players[idx].m_bMapIn;
        let live = self.has_animus(slot);
        let p = &mut self.players[idx];
        if p.m_bObserver {
            return Err(13);
        }
        if p.m_bCarryingGravityStone {
            return Err(14);
        }
        if p.race_index() != 1 {
            return Err(10);
        }
        if out {
            return Err(6);
        }
        if live {
            return Err(1);
        }
        let serial = u16::try_from(req.dwAnimusItemSerial).map_err(|_| 2u8)?;
        let at = p.m_dbAnimus.find_by_serial(serial).ok_or(2u8)?;
        let item = p.m_dbAnimus.m_pStorageList[at].clone();
        if item.m_bLock {
            return Err(13);
        }
        if tables.animus_item_row(item.m_wItemIndex).is_none() {
            return Err(8);
        }
        if !p.animus_class_ok(tables, item.m_wItemIndex) {
            return Err(12);
        }
        let free = p.m_wTimeFreeRecallSerial == item.m_wSerial;
        if p.m_bFreeRecallWaitTime {
            p.m_bFreeRecallWaitTime = false;
        } else if !free && p.m_u64LastRecallMs.is_some_and(|t| now < t + RECALL_WAIT_MS) {
            return Err(9);
        }
        let row = tables.animus_row(item.m_wItemIndex, item.m_dwDur).ok_or(8u8)?;
        let (mut hp, mut fp) = (item.m_dwLv & 0xFFFF, item.m_dwLv >> 16);
        if !free {
            // A client value that is almost right wins.
            let client = (u32::from(req.wAnimusClientHP), u32::from(req.wAnimusClientFP));
            if hp.abs_diff(client.0) <= 4 {
                hp = client.0;
            }
            if fp.abs_diff(client.1) <= 4 {
                fp = client.1;
            }
            if (hp as f32) < row.m_nMaxHP as f32 * 0.3 {
                return Err(3);
            }
            let mastery = i32::from(p.m_pmMst.level(MASTERY_SPECIAL, 0));
            let skilled = if row.m_nLevel < 50 {
                mastery >= (row.m_nLevel - 5).pow(2) / 20
            } else {
                mastery >= 99
                    && (row.m_nLevel <= 50 || row.m_nLevel <= i32::from(p.m_byLevel) + 1)
            };
            if !skilled {
                return Err(11);
            }
            if p.m_dwFP < RECALL_FP {
                return Err(4);
            }
        }
        Ok((at as u8, row, hp, fp, free))
    }

    /// `[22, 1]` -> `[22, 2]` and `[3, 18]`.
    pub fn pc_AnimusRecallRequest(
        &mut self,
        slot: u16,
        req: &_animus_recall_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else {
            return;
        };
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !self.players[idx].m_bLive {
            return;
        }
        let wire_mode = self.cfg.wire_mode;
        let (at, row, hp, fp, free) = match self.check_animus_recall(slot, req, &tables) {
            Ok(found) => found,
            Err(code) => {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _animus_recall_result_zocl {
                        byResultCode: code,
                        dwLeftFP: self.players[idx].m_dwFP,
                        ..Default::default()
                    }
                    .encode_for_mode(wire_mode),
                });
                return;
            }
        };
        let now = self.now_ms();
        let serial = self.next_animus_serial;
        self.next_animus_serial = serial.wrapping_add(1).max(ANIMUS_SERIAL_BASE);
        let points = roll_attack_points(row.m_nAttFcStd, &mut self.m_CombatRng);

        let p = &mut self.players[idx];
        if !free {
            p.m_dwFP = p.m_dwFP.saturating_sub(RECALL_FP);
        }
        p.m_wTimeFreeRecallSerial = u16::MAX;
        let item = &mut p.m_dbAnimus.m_pStorageList[usize::from(at)];
        item.m_bLock = true;
        let role = tables
            .animus_item_row(item.m_wItemIndex)
            .map_or(0, |r| r.m_nAnimusClass.clamp(0, 255) as u8);
        let mut a = CAnimus {
            m_bLive: true,
            m_dwObjSerial: serial,
            m_dwMasterSerial: p.m_dwAvatorSerial,
            m_byItemSlot: at,
            m_wItemSerial: item.m_wSerial,
            m_wRecIndex: item.m_wItemIndex,
            m_byRole: role,
            m_dwExp: item.m_dwDur,
            m_dwHP: hp,
            m_dwFP: fp,
            m_wMapIndex: p.m_wMapIndex,
            m_fCurPos: p.m_fCurPos,
            m_fTarPos: p.m_fCurPos,
            m_AttackPoint: points,
            m_u64IdleSinceMs: now,
            m_u64NextEatFpMs: now + 1000,
            ..CAnimus::empty(slot)
        };
        a.apply_row(row);
        let created = _animus_create_zocl {
            wIndex: slot,
            wRecIndex: a.m_wRecIndex,
            dwSerial: serial,
            zPos: float_to_short3(a.m_fCurPos),
            byLv: a.m_byLevel,
            dwMasterSerial: a.m_dwMasterSerial,
        };
        let result = _animus_recall_result_zocl {
            byResultCode: 0,
            dwAnimusSerial: serial,
            dwAnimusHP: hp,
            dwAnimusFP: fp,
            dwAnimusExp: a.m_dwExp,
            dwLeftFP: p.m_dwFP,
        };
        let (map, pos) = (a.m_wMapIndex, a.m_fCurPos);
        self.animus[idx] = a;
        if !self.active_animus_slots.contains(&slot) {
            self.active_animus_slots.push(slot);
        }
        self.store_animus_state(slot);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(map, pos, Some(slot)),
            except_slot: None,
            frame: created.encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: result.encode_for_mode(wire_mode),
        });
    }

    /// `[22, 3]` -> `[22, 4]`.
    pub fn pc_AnimusReturnRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        if self.has_animus(slot) {
            self.animus_return(slot, RETURN_ORDERED, gate_out);
        } else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_return_result_zocl {
                    byResultCode: 7,
                    wAnimusItemSerial: u16::MAX,
                    byReturnType: 0,
                }
                .encode(),
            });
        }
    }

    /// Native: `CPlayer::_AnimusReturn`: `[3, 26]` to everybody around, `[22, 4]` to the master.
    pub(crate) fn animus_return(
        &mut self,
        slot: u16,
        return_type: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.has_animus(slot) {
            return;
        }
        self.store_animus_state(slot);
        let idx = usize::from(slot);
        let now = self.now_ms();
        let a = std::mem::replace(&mut self.animus[idx], CAnimus::empty(slot));
        self.active_animus_slots.retain(|&s| s != slot);
        let p = &mut self.players[idx];
        if let Some(item) = p.m_dbAnimus.GetPtrFromSerialMut(a.m_wItemSerial) {
            item.m_bLock = false;
        }
        p.m_wTimeFreeRecallSerial = if return_type == RETURN_TOO_FAR {
            a.m_wItemSerial
        } else {
            u16::MAX
        };
        p.m_u64LastRecallMs = Some(now);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(a.m_wMapIndex, a.m_fCurPos, Some(slot)),
            except_slot: None,
            frame: _animus_destroy_zocl {
                wIndex: slot,
                dwSerial: a.m_dwObjSerial,
                byDestroyCode: u8::from(a.m_dwHP == 0),
            }
            .encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_return_result_zocl {
                byResultCode: 0,
                wAnimusItemSerial: a.m_wItemSerial,
                byReturnType: return_type,
            }
            .encode(),
        });
    }

    /// The animus of a dead master stays for five seconds (`.c:52127`).
    pub(crate) fn animus_master_died(&mut self, slot: u16) {
        if self.has_animus(slot) {
            let now = self.now_ms();
            self.animus[usize::from(slot)].m_MasterDied.get_or_insert(now + MASTER_DIED_MS);
        }
    }

    fn set_animus_mode(&mut self, slot: u16, mode: u8, gate_out: &mut Vec<ClientGateCommand>) {
        let a = &mut self.animus[usize::from(slot)];
        if a.m_byMode != mode {
            a.m_byMode = mode;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_command_inform_zocl { byStateCode: mode }.encode(),
            });
        }
    }

    /// `[22, 5]` -> `[22, 6]`, only when the mode changes.
    pub fn pc_AnimusCommandRequest(
        &mut self,
        slot: u16,
        req: &_animus_command_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        // The original stores any number; other modes would only freeze the animus.
        if self.has_animus(slot) && req.byCommandCode <= MODE_BACK {
            self.set_animus_mode(slot, req.byCommandCode, gate_out);
        }
    }

    /// `[22, 7]` -> `[22, 8]`: 7 no animus, 8 not a valid target.
    pub fn pc_AnimusTargetRequest(
        &mut self,
        slot: u16,
        req: &_animus_target_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if usize::from(slot) >= MAX_PLAYER {
            return;
        }
        let code = match self.unit(OBJ_ID_ANIMUS, slot) {
            None => 7,
            Some(me) => {
                let dst = self.unit(req.byObjectID, req.wObjectIndex).filter(|d| {
                    d.is_with(&me)
                        && dist_flat(me.pos, d.pos) <= MAX_TARGET_DISTANCE
                        && self.animus_may_target(&me, d)
                });
                match dst {
                    Some(dst) => {
                        self.set_animus_mode(slot, MODE_ACT, gate_out);
                        self.animus[usize::from(slot)].m_Target =
                            Some((dst.id, dst.index, dst.serial));
                        0
                    }
                    None => 8,
                }
            }
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_target_result_zocl { byResultCode: code }.encode(),
        });
    }

    /// Native: `ChangeTarget_MasterCommand`.
    fn animus_may_target(&self, me: &Unit, dst: &Unit) -> bool {
        if self.animus[usize::from(me.index)].m_byRole == ANIMUS_ROLE_HEALER {
            return dst.id == OBJ_ID_PLAYER && self.side_of(me, dst) == Some(false);
        }
        self.side_of(me, dst) == Some(true)
            && !self.in_town(me)
            && !self.town_forbids(me, dst)
            && self.can_be_damaged(dst, me)
    }

    /// Native: `MasterAttack_MasterInform` and `MasterBeAttacked_MasterInform`: an animus without
    /// a target takes the one of its master.
    pub(crate) fn animus_help_master(&mut self, slot: u16, dst: &Unit) {
        if let Some(a) = self.animus.get_mut(usize::from(slot)).filter(|a| a.m_bLive) {
            a.m_Target.get_or_insert((dst.id, dst.index, dst.serial));
        }
    }

    /// `[13, 4]` -> `[13, 5]`: moves a charm between the bag and the animus window.
    pub fn pc_AnimusInvenChangeRequest(
        &mut self,
        slot: u16,
        req: &_storage_inven_change_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bLoad
            || self.players[idx].m_DTrade.m_bTrading
            || !matches!(req.byStorageCode, STORAGE_POS_INVEN | STORAGE_POS_ANIMUS)
        {
            return;
        }
        let code = self.swap_charm(slot, req).err().unwrap_or(0);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _storage_inven_change_result_zocl { byErrCode: code }.encode(5),
        });
    }

    fn swap_charm(&mut self, slot: u16, req: &_storage_inven_change_request_clzo) -> Result<(), u8> {
        let idx = usize::from(slot);
        let tables = self.data_tables.clone().ok_or(8u8)?;
        let sealed_map = self
            .maps
            .get(usize::from(self.players[idx].m_wMapIndex))
            .is_some_and(|m| m.m_pMapSet.m_nMapType == 1);
        let p = &mut self.players[idx];
        let from_bag = req.byStorageCode == STORAGE_POS_INVEN;
        let bag_size = p.active_inven_capacity();
        let (src, dst, dst_size) = if from_bag {
            (&p.m_dbInven, &p.m_dbAnimus, MAX_ANIMUS_PER_PLAYER)
        } else {
            (&p.m_dbAnimus, &p.m_dbInven, bag_size)
        };
        let at = src.find_by_serial(req.wItemSerial).ok_or(1u8)?;
        let item = src.m_pStorageList[at].clone();
        if item.m_byTableCode != ANIMUS_TABLE {
            return Err(1);
        }
        // A summoned charm is always locked, so native code 6 never shows.
        if item.m_bLock {
            return Err(11);
        }
        if sealed_map {
            return Err(12);
        }
        let to = if req.wReplaceSerial == u16::MAX {
            let to = dst.GetIndexEmptyCon(dst_size).ok_or(5u8)?;
            if from_bag {
                if tables.animus_item_row(item.m_wItemIndex).is_none() {
                    return Err(8);
                }
                if !p.animus_class_ok(&tables, item.m_wItemIndex) {
                    return Err(7);
                }
                let same = |i: &_STORAGE_LIST_db_con| i.m_bLoad && i.m_wItemIndex == item.m_wItemIndex;
                if dst.m_pStorageList.iter().any(same) {
                    return Err(4);
                }
            }
            usize::from(to)
        } else {
            let to = dst.find_by_serial(req.wReplaceSerial).ok_or(2u8)?;
            let other = &dst.m_pStorageList[to];
            if other.m_byTableCode != ANIMUS_TABLE {
                return Err(2);
            }
            if other.m_bLock {
                return Err(11);
            }
            if other.m_wItemIndex != item.m_wItemIndex {
                return Err(3);
            }
            to
        };
        let (src, dst) = if from_bag {
            (&mut p.m_dbInven, &mut p.m_dbAnimus)
        } else {
            (&mut p.m_dbAnimus, &mut p.m_dbInven)
        };
        exchange(&mut src.m_pStorageList[at], &mut dst.m_pStorageList[to]);
        Ok(())
    }

    /// Native: `CAnimus::AlterExp`.
    pub(crate) fn animus_alter_exp(
        &mut self,
        slot: u16,
        amount: i64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(tables) = self.data_tables.clone().filter(|_| self.has_animus(slot)) else {
            return;
        };
        let a = &self.animus[idx];
        if a.m_byLevel >= self.players[idx].m_byMaxLevel {
            return;
        }
        let amount = amount as f32;
        let rate = self.room_rate(slot, |r| r.PremiumAnimusExp, tables.server_rate_ini.AnimusExpRate);
        let gain = f64::from(amount + amount * (rate - 1.0)) * self.play_time_rate(slot);
        let gain = gain as i64;
        let room = a.m_Row.m_nForLvUpExp.saturating_sub(a.m_dwExp).min(i64::MAX as u64) as i64;
        let mut gain = gain.min(room);
        if gain == 0 {
            return;
        }
        let mut exp = a.m_dwExp.saturating_add_signed(gain);
        let mut level_up = None;
        if let Some(row) = tables.animus_row(a.m_wRecIndex, exp) {
            if row.m_dwIndex != a.m_Row.m_dwIndex {
                let master = i32::from(self.players[idx].m_byLevel);
                if (master >= 50 || row.m_nLevel > 50) && row.m_nLevel > master + 1 {
                    // Stays one point below the next level until the master grows.
                    exp = exp.saturating_sub(1);
                    gain -= 1;
                } else {
                    level_up = Some(row);
                }
            }
        }
        self.animus[idx].m_dwExp = exp;
        if gain > 0 {
            let trained = gain.min(i64::from(i32::MAX)) as i32;
            self.alter_stat(slot, MASTERY_SPECIAL, 0, trained, StatReason::Use, gate_out);
        }
        let a = &mut self.animus[idx];
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_exp_inform_zocl { wAnimusItemSerial: a.m_wItemSerial, dwExp: exp }.encode(),
        });
        if let Some(row) = level_up {
            a.apply_row(row);
            // `SendMsg_LevelUp` (`.c:135226`).
            let mut body = a.m_wIndex.to_le_bytes().to_vec();
            body.extend_from_slice(&a.m_dwObjSerial.to_le_bytes());
            body.push(a.m_byLevel);
            let (map, pos) = (a.m_wMapIndex, a.m_fCurPos);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.gather_entity_aoi(map, pos, Some(slot)),
                except_slot: None,
                frame: RfFrame::new(22, 12, body),
            });
        }
        self.store_animus_state(slot);
    }

    fn send_animus_hp(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.store_animus_state(slot);
        let a = &self.animus[usize::from(slot)];
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_hp_inform_zocl { wAnimusItemSerial: a.m_wItemSerial, dwLeftHP: a.m_dwHP }
                .encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Native: `CAnimus::SetDamage`.
    pub(crate) fn animus_set_damage(
        &mut self,
        slot: u16,
        damage: i32,
        att: &Unit,
        critical: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(me) = self.unit(OBJ_ID_ANIMUS, slot) else {
            return;
        };
        if self.animus[idx].m_byRole == ANIMUS_ROLE_GUARD {
            self.guard_animus_exp(slot, &me, att, damage, gate_out);
        }
        if damage <= 1 {
            return;
        }
        let now = self.now_ms();
        let a = &mut self.animus[idx];
        a.m_dwHP = a.m_dwHP.saturating_sub(damage as u32);
        if critical {
            a.m_u64StunUntilMs = now + a.m_Row.m_nCrtMoTime.max(0) as u64 + 1000;
            a.stop();
        }
        if a.m_dwHP == 0 {
            a.m_byAskReturn = Some(RETURN_BEATEN);
        }
        let penalty = -(a.m_Row.m_fPenalty as i64);
        let beaten = a.m_dwHP == 0;
        self.send_animus_hp(slot, gate_out);
        if beaten {
            self.animus_alter_exp(slot, penalty, gate_out);
        }
    }

    /// Native: `CAnimus::CalcDefExp`: a guard animus grows by taking hits of monsters.
    fn guard_animus_exp(
        &mut self,
        slot: u16,
        me: &Unit,
        att: &Unit,
        damage: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let master = i32::from(self.players[usize::from(slot)].m_byLevel);
        let fits = if master < 50 { me.level <= 50 } else { me.level <= master + 1 };
        if att.id == OBJ_ID_MONSTER
            && damage > 1
            && fits
            && (me.level - att.level).abs() <= 10
            && !self.in_town(me)
        {
            self.animus_alter_exp(slot, i64::from(damage) * 4, gate_out);
        }
    }

    /// Native: `CAnimus::CalcAttExpForPlayer`: EXP of an attack for the animus, its master and the
    /// party. Runs before the damage counts.
    fn animus_attack_exp(
        &mut self,
        slot: u16,
        me: &Unit,
        swing: &Swing,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let master_level = i32::from(self.players[usize::from(slot)].m_byLevel);
        // Once an area hit reaches a monster out of the level range, the rest gives nothing.
        let mut feeds = !(me.level > 50 && master_level < me.level - 1);
        for hit in &swing.hits {
            let (mon, damage) = (&hit.dst, hit.damage);
            let pays = self.exp_level_gap_ok(slot, mon.level);
            feeds &= (me.level - mon.level).abs() <= 10;
            if !(pays || feeds) || mon.id != OBJ_ID_MONSTER || damage <= 1 || self.in_town(me) {
                continue;
            }
            let row = &self.monsters[usize::from(mon.index)].m_Row;
            let part = (damage as u32).min(mon.hp) as f32 / row.m_fMaxHP.max(1.0);
            let exp = row.m_fExt * 0.7 * part;
            let animus_gain = |exp: f32, scale: f32| (exp / scale + mon.level as f32) as i64;
            if feeds {
                self.animus_alter_exp(slot, animus_gain(exp, 500.0), gate_out);
            }
            if (damage as u32) < mon.hp {
                continue;
            }
            let mut exp = self.kill_exp(mon);
            if self.players[usize::from(slot)].m_wPartyIndex.is_none() {
                if feeds {
                    self.animus_alter_exp(slot, animus_gain(exp, 500.0), gate_out);
                }
                if pays {
                    self.alter_exp(slot, f64::from(exp), ExpSource::Hunt, gate_out);
                }
                continue;
            }
            let members = self.party_in_circle(slot);
            if members.is_empty() {
                continue;
            }
            exp *= PARTY_KILL_EXP[members.len().min(8) - 1];
            let weight = |m: &u16| f32::from(self.players[usize::from(*m)].m_byLevel).powi(3);
            let weights: Vec<f32> = members.iter().map(weight).collect();
            let total: f32 = weights.iter().sum();
            for (member, weight) in members.into_iter().zip(weights) {
                let share = exp * weight / total.max(1.0);
                if member == slot {
                    if feeds {
                        self.animus_alter_exp(slot, animus_gain(share, 500.0), gate_out);
                    }
                    // The master is paid here and again with the members below, like the original.
                    if pays {
                        self.alter_exp(slot, f64::from(share), ExpSource::Hunt, gate_out);
                    }
                }
                if pays {
                    self.alter_exp(member, f64::from(share), ExpSource::Hunt, gate_out);
                }
                if self.players[usize::from(member)].is_riding() {
                    if pays {
                        self.train_pilot(member, share, mon.level, gate_out);
                    }
                } else if member != slot {
                    self.animus_alter_exp(member, animus_gain(share, 5000.0), gate_out);
                }
            }
        }
    }

    /// The target, if the animus may still act on it (`CAnimus::IsValidTarget`).
    fn animus_target(&self, me: &Unit) -> Option<Unit> {
        let a = &self.animus[usize::from(me.index)];
        let (id, index, serial) = a.m_Target?;
        let dst = self.unit(id, index).filter(|d| d.serial == serial && d.is_with(me))?;
        if a.m_byRole == ANIMUS_ROLE_HEALER {
            return Some(dst);
        }
        let hidden = id == OBJ_ID_PLAYER && self.is_unseen(index);
        (!hidden && self.can_be_attacked(&dst, true) && !self.town_forbids(me, &dst)).then_some(dst)
    }

    /// Native: `CAnimus::Action`: attack or heal when the target is in reach.
    fn animus_act(&mut self, me: &Unit, dst: &Unit, gate_out: &mut Vec<ClientGateCommand>) {
        let slot = me.index;
        let idx = usize::from(slot);
        let now = self.now_ms();
        let a = &self.animus[idx];
        if now < a.m_u64ReadyMs || !a.in_reach(dst) {
            return;
        }
        // `m_BefTime` starts the attack delay even when the attack fails.
        let (delay, motion) = (a.m_Row.m_nAttSpd.max(0) as u64, a.m_Row.m_nAttMoTime1.max(0) as u64);
        self.animus[idx].m_u64ReadyMs = now + delay;
        let done = match self.animus[idx].m_byRole {
            ANIMUS_ROLE_GUARD | ANIMUS_ROLE_AREA | ANIMUS_ROLE_ATTACKER => {
                self.animus_attack(me, dst, gate_out)
            }
            ANIMUS_ROLE_HEALER => self.animus_heal(me, dst, gate_out),
            _ => true,
        };
        if done {
            let a = &mut self.animus[idx];
            a.m_u64ReadyMs = now + delay.max(motion);
            a.m_u64ThinkMs = now + motion;
            a.stop();
        }
    }

    fn animus_attack(&mut self, me: &Unit, dst: &Unit, gate_out: &mut Vec<ClientGateCommand>) -> bool {
        let slot = me.index;
        let idx = usize::from(slot);
        if !self.line_is_free(me.map, dst.pos, me.pos) || dst.race == me.race {
            self.animus[idx].m_Target = None;
            return false;
        }
        let a = &self.animus[idx];
        let master = &self.players[idx].m_EP;
        let mut param = AttackParam {
            tol: NO_ELEMENT,
            min_af: a.m_AttackPoint.0,
            max_af: a.m_AttackPoint.1,
            min_sel: a.m_Row.m_nMinAFSelProb,
            max_sel: a.m_Row.m_nMaxAFSelProb,
            hit: HitRule::Summon { skill: a.m_Row.m_nAttSklUnit, level_scale: 1 },
            weapon_gap: a.m_Row.m_fAttGap,
            ..AttackParam::default()
        };
        let role = a.m_byRole;
        let mut splash = Splash::Single;
        if role == ANIMUS_ROLE_ATTACKER {
            param.max_af = (param.max_af as f32 * master.rate(22)) as i32;
        }
        if role == ANIMUS_ROLE_AREA {
            param.max_sel = (param.max_sel as f32 - master.plus(plus::ANIMUS_CRITICAL)) as i32;
            splash = Splash::Area { radius: 15 };
        }
        let communion = self.communion_bullet(slot);
        if let Some(b) = &communion {
            param.add_point += self.communion_power(slot, b.row.m_fGAAF);
        }
        let counter = CounterRule::Normal { near: role == ANIMUS_ROLE_GUARD };
        let swing = self.resolve_attack(me, &param, splash, dst.pos, Some(*dst), counter);
        // A miss or a counter ends the attack before the bullet is used.
        if let Some(b) = communion.filter(|_| swing.hits.first().is_some_and(|h| h.damage > 0 || h.damage == DAMAGE_BLOCK)) {
            self.use_ammo(slot, &b, 1, gate_out);
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, me.pos, Some(slot)),
            except_slot: None,
            frame: _attack_gen_result_zocl {
                byAtterID: OBJ_ID_ANIMUS,
                dwAtterSerial: me.serial,
                byAttackPart: swing.first_part(),
                wBulletIndex: 0xFFFF,
                bCritical: swing.critical,
                bWPActive: false,
                DamList: swing.dam_list(),
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
        if !swing.failure && role != ANIMUS_ROLE_GUARD {
            self.animus_attack_exp(slot, me, &swing, gate_out);
        }
        self.apply_swing(me, &swing, gate_out);
        true
    }

    /// The first bullet of type `Q` in the embellishment slots (`.c:159594-159630`).
    pub(crate) fn communion_bullet(&self, slot: u16) -> Option<Ammo> {
        let tables = self.data_tables.as_deref()?;
        let worn = self.players[usize::from(slot)].m_dbEmbellish.m_pStorageList.iter().take(7);
        worn.enumerate().filter(|(_, i)| i.m_bLoad && i.m_byTableCode == TABLE_BULLET).find_map(|(at, i)| {
            let row = tables.bullet_row(i.m_wItemIndex)?;
            (row.m_strBulletType.trim_end_matches('\0') == "Q").then_some(Ammo {
                storage_index: at as u8,
                serial: i.m_wSerial,
                item_index: i.m_wItemIndex,
                left: i.m_dwDur,
                row,
            })
        })
    }

    /// What the master adds to the attack of the animus through it: `GetAttackFC(2, near)` times
    /// twice the force attack bonus (`.c:159633`, `.c:161068`).
    pub(crate) fn communion_power(&self, slot: u16, factor: f32) -> i32 {
        let p = &self.players[usize::from(slot)];
        let weapon = p.weapon_param(self.data_tables.as_deref());
        if !p.m_dbEquip.m_pStorageList[6].m_bLoad {
            return 0;
        }
        let force = weapon.ma[1] as f32 * p.m_EP.rate(rate::WEAPON_ATTACK_POINT)
            + f32::from(p.m_pmMst.m_mtyStaff);
        (force * (p.m_EP.rate(rate::FORCE_ATTACK) - 1.0) * 2.0 * factor) as i32
    }

    /// Native: `CAnimus::Heal`. Healing costs the animus a tenth of it in HP.
    fn animus_heal(&mut self, me: &Unit, dst: &Unit, gate_out: &mut Vec<ClientGateCommand>) -> bool {
        let slot = me.index;
        let idx = usize::from(slot);
        let patient = if dst.id == OBJ_ID_PLAYER && self.side_of(me, dst) == Some(false) { dst.index } else { slot };
        let master_unit = (OBJ_ID_PLAYER, slot, self.players[idx].m_dwAvatorSerial);
        self.animus[idx].m_Target = Some(master_unit);
        let p = &self.players[usize::from(patient)];
        if p.m_dwHP == 0 || p.m_dwHP >= p.m_dwMaxHP {
            return false;
        }
        let rate = self.players[idx].m_EP.rate(31);
        let heal = self.animus[idx].roll_heal(rate, &mut self.m_CombatRng);
        if heal == 0 {
            return false;
        }
        let p = &mut self.players[usize::from(patient)];
        p.m_dwHP = p.m_dwHP.saturating_add(heal).min(p.m_dwMaxHP);
        let (hp, serial) = (p.m_dwHP, p.m_dwAvatorSerial);
        let mut body = me.serial.to_le_bytes().to_vec();
        body.extend_from_slice(&serial.to_le_bytes());
        body.extend_from_slice(&(heal.min(0xFFFF) as u16).to_le_bytes());
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, me.pos, Some(slot)),
            except_slot: None,
            frame: RfFrame::new(22, 14, body),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: patient,
            frame: _alter_hp_inform_zocl { dwHP: hp }.encode_for_mode(self.cfg.wire_mode),
        });
        let master_level = i32::from(self.players[idx].m_byLevel);
        if !self.in_town(me) && (me.level <= 50 || master_level >= me.level - 1) {
            self.animus_alter_exp(slot, 2 * i64::from(heal), gate_out);
        }
        if heal / 10 > 0 {
            let a = &mut self.animus[idx];
            a.m_dwHP = a.m_dwHP.saturating_sub(heal / 10);
            if a.m_dwHP == 0 {
                a.m_byAskReturn = Some(RETURN_BEATEN);
                self.store_animus_state(slot);
            } else {
                self.send_animus_hp(slot, gate_out);
            }
        }
        true
    }

    /// Native: `CAnimus::GetMoveTarget`: walks to a point just before `to`.
    fn animus_walk(
        &mut self,
        me: &Unit,
        to: &Unit,
        speed: f32,
        back: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let slot = me.index;
        let now = self.now_ms();
        if now < self.animus[usize::from(slot)].m_u64ThinkMs {
            return;
        }
        let a = &mut self.animus[usize::from(slot)];
        a.m_u64ThinkMs = now + THINK_MS;
        let is_master = to.id == OBJ_ID_PLAYER && to.index == slot;
        let mut goal = to.pos;
        if to.id == OBJ_ID_PLAYER {
            let p = &self.players[usize::from(to.index)];
            // Meets a moving player where it is going, unless that player comes closer.
            let ahead = |t: [f32; 3]| {
                (t[0] - to.pos[0]) * (to.pos[0] - me.pos[0])
                    + (t[2] - to.pos[2]) * (to.pos[2] - me.pos[2])
                    > 0.0
            };
            if p.m_bMove && ((is_master && !back) || ahead(p.m_fTarPos)) {
                goal = p.m_fTarPos;
            }
        }
        let spare = if is_master { 25.0 } else { a.m_Row.m_nAttExt as f32 * 0.8 };
        let gap = dist_flat(me.pos, goal);
        let mut near = goal;
        if gap > 0.0 {
            near[0] += (me.pos[0] - goal[0]) / gap * spare;
            near[2] += (me.pos[2] - goal[2]) / gap * spare;
        }
        if !back && (dist_3d(me.pos, near) >= dist_3d(me.pos, goal) || (!is_master && a.in_reach(to))) {
            return;
        }
        if dist_3d(a.m_fTarPos, near) < 25.0 {
            if !a.m_bMove || a.m_fMoveSpeed == speed {
                return;
            }
        } else {
            // On the way back it stops at the wall (`CCharacter::SetTarPos`, `CanYouGoThere`).
            if back && !self.line_is_free(me.map, me.pos, near) {
                let Some(map) = self.maps.get(usize::from(me.map)) else { return };
                let wall = map.m_Bsp.path_cross(me.pos, near, 0, 0).pos;
                near = [wall[0], me.pos[1], wall[2]];
                if dist_flat(me.pos, near) < 1.0 {
                    return;
                }
            }
            let a = &mut self.animus[usize::from(slot)];
            a.m_fTarPos = near;
            a.m_bMove = true;
        }
        let a = &mut self.animus[usize::from(slot)];
        a.m_fMoveSpeed = speed;
        let frame = _animus_move_zocl {
            dwSerial: a.m_dwObjSerial,
            zCur: float_to_short3(a.m_fCurPos),
            zTar: [a.m_fTarPos[0] as i16, a.m_fTarPos[2] as i16],
            fSpeed: speed,
        }
        .encode();
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(me.map, me.pos, Some(slot)),
            except_slot: None,
            frame,
        });
    }

    /// Native: `CAnimus::Process`.
    fn animus_process(&mut self, me: &Unit, master: &Unit, gate_out: &mut Vec<ClientGateCommand>) {
        let slot = me.index;
        let idx = usize::from(slot);
        let master_speed = self.players[idx].move_speed(self.data_tables.as_deref());
        let a = &self.animus[idx];
        let healer = a.m_byRole == ANIMUS_ROLE_HEALER;
        let speed = if healer { master_speed } else { a.m_Row.m_nMovSpd as f32 };
        let (mode, view, reach) = (a.m_byMode, a.m_Row.m_nViewExt as f32, a.m_Row.m_nAttExt as f32);
        if mode == MODE_BACK {
            if !healer {
                self.animus[idx].m_Target = None;
            }
            self.animus_walk(me, master, speed, true, gate_out);
            if dist_3d(me.pos, master.pos) < reach {
                self.set_animus_mode(slot, MODE_ACT, gate_out);
            }
            return;
        }
        let axis = |b: [f32; 3]| (me.pos[0] - b[0]).abs().max((me.pos[2] - b[2]).abs()).trunc();
        let away = axis(master.pos);
        if away >= MAX_MASTER_DISTANCE {
            self.animus[idx].m_Target = None;
            self.animus[idx].m_byAskReturn = Some(RETURN_TOO_FAR);
        } else if healer {
            let me_target = (OBJ_ID_PLAYER, slot, master.serial);
            self.animus[idx].m_Target.get_or_insert(me_target);
        } else if away >= view {
            self.animus[idx].m_Target = None;
            self.set_animus_mode(slot, MODE_BACK, gate_out);
        }
        match self.animus_target(me) {
            Some(dst) if healer || axis(dst.pos) < view => {
                self.animus_act(me, &dst, gate_out);
                self.animus_walk(me, &dst, speed, false, gate_out);
            }
            gone => {
                self.animus[idx].m_Target = None;
                if gone.is_some() {
                    self.set_animus_mode(slot, MODE_BACK, gate_out);
                }
                self.animus_walk(me, master, master_speed, false, gate_out);
            }
        }
    }

    /// Native: `CAnimus::Loop`, once per tick for every summoned animus.
    pub fn tick_active_animus(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let step_sec = self.cfg.tick_interval_ms as f32 / 1000.0;
        for slot in self.active_animus_slots.clone() {
            let idx = usize::from(slot);
            let Some(me) = self.unit(OBJ_ID_ANIMUS, slot) else {
                continue;
            };
            if let Some(until) = self.animus[idx].m_MasterDied {
                if now >= until {
                    self.animus_return(slot, RETURN_FORCED, gate_out);
                    continue;
                }
            }
            let master = self.unit(OBJ_ID_PLAYER, slot).filter(|m| m.is_with(&me));
            let Some(master) = master.filter(|_| !self.is_hidden(slot, true)) else {
                if self.animus[idx].m_MasterDied.is_some() {
                    continue;
                }
                self.animus_return(slot, RETURN_FORCED, gate_out);
                continue;
            };
            if now >= self.animus[idx].m_u64StunUntilMs {
                self.animus_process(&me, &master, gate_out);
                let a = &mut self.animus[idx];
                if a.m_Target.is_some() || a.m_bMove {
                    a.m_u64IdleSinceMs = now;
                } else if now >= a.m_u64IdleSinceMs + IDLE_RETURN_MS {
                    a.m_byAskReturn = Some(RETURN_BEATEN);
                }
                a.advance(step_sec);
            }
            let eats = self.animus[idx].m_Row.m_nUseFP.max(0) as u32;
            if eats > 0 && now >= self.animus[idx].m_u64NextEatFpMs {
                self.animus[idx].m_u64NextEatFpMs = now + 1000;
                self.players[idx].m_dwFP = self.players[idx].m_dwFP.saturating_sub(eats);
                self.send_recover(slot, gate_out);
                if self.players[idx].m_dwFP == 0 {
                    self.animus[idx].m_byAskReturn = Some(RETURN_ORDERED);
                }
            }
            if let Some(kind) = self.animus[idx].m_byAskReturn.take() {
                self.animus_return(slot, kind, gate_out);
            }
        }
    }

    /// `[4, 13]` for every animus around a player that enters a map.
    pub fn send_aoi_animus_to_player(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(me) = self.unit(OBJ_ID_PLAYER, slot) else {
            return;
        };
        for &other in &self.active_animus_slots {
            let a = &self.animus[usize::from(other)];
            if !a.m_bLive || a.m_wMapIndex != me.map || dist_flat(a.m_fCurPos, me.pos) > 450.0 {
                continue;
            }
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_fixpositon_zocl {
                    wRecIndex: a.m_wRecIndex,
                    wIndex: a.m_wIndex,
                    dwSerial: a.m_dwObjSerial,
                    zCur: float_to_short3(a.m_fCurPos),
                    byLv: a.m_byLevel,
                    wLastEffectCode: 0xFFFF,
                    dwMasterSerial: a.m_dwMasterSerial,
                }
                .encode(),
            });
        }
    }

    /// Everybody who sees the character, its owner included.
    pub(crate) fn sight_of(&self, u: &Unit) -> zs_world::PlayerBitset {
        let mut aoi = self.gather_map_aoi(u.map, u.layer, u.pos);
        if let Some(owner) = u.owner.filter(|o| usize::from(*o) < MAX_PLAYER) {
            aoi.insert(owner);
        }
        if u.id == OBJ_ID_PLAYER { self.audience(u.index, aoi) } else { aoi }
    }

    /// Shared AOI helper for world entities that belong to a player.
    pub(crate) fn gather_entity_aoi(
        &self,
        map_idx: u16,
        pos: [f32; 3],
        owner_slot: Option<u16>,
    ) -> zs_world::PlayerBitset {
        let mut aoi = zs_world::PlayerBitset::EMPTY;
        if let Some(map) = self.maps.get(usize::from(map_idx)) {
            if let Some((sx, sy, _)) = map.GetSectorIndex(pos[0], pos[2]) {
                aoi = map.gather_aoi_players(sx, sy);
            }
        }
        if let Some(s) = owner_slot {
            aoi = self.keep_layer(usize::from(map_idx), self.players[usize::from(s)].m_wMapLayer, aoi);
            aoi.insert(s);
        }
        aoi
    }
}

impl CAnimus {
    /// `dDist <= nAddLen + m_Len`: a standing animus reaches 25 units further.
    fn in_reach(&self, dst: &Unit) -> bool {
        let extra = if self.m_bMove { 0 } else { 25 };
        dist_3d(self.m_fCurPos, dst.pos) as i32 <= self.m_Row.m_nAttExt + extra
    }

    /// Native: `CCharacter::Move`: 15 units per second and speed point.
    fn advance(&mut self, seconds: f32) {
        if !self.m_bMove {
            return;
        }
        let step = self.m_fMoveSpeed * 15.0 * seconds;
        let left = dist_flat(self.m_fCurPos, self.m_fTarPos);
        if left <= step || step <= 0.0 {
            self.m_fCurPos = self.m_fTarPos;
            self.m_bMove = false;
            return;
        }
        for i in 0..3 {
            self.m_fCurPos[i] += (self.m_fTarPos[i] - self.m_fCurPos[i]) * step / left;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;
    use std::sync::Arc;
    use zs_data::CRecordData;

    /// Two levels of one guard animus; the first ends at 1000 EXP.
    fn tables() -> GameDataTables {
        let level = |index: u32, level: i32, limit: u64, hp: i32| {
            let mut row = vec![0u8; AnimusRow::SIZE];
            row[0..4].copy_from_slice(&index.to_le_bytes());
            let mut put = |off: usize, v: i32| row[off..off + 4].copy_from_slice(&v.to_le_bytes());
            put(68, level);
            put(96, 100);
            put(100, 30);
            put(104, 50);
            put(368, hp);
            put(376, 5);
            put(380, 50);
            put(392, 2000);
            put(408, 340);
            put(416, 45);
            put(420, 6);
            row[72..80].copy_from_slice(&limit.to_le_bytes());
            row[88..92].copy_from_slice(&1.0f32.to_le_bytes());
            row
        };
        let table = |rows: Vec<Vec<u8>>| {
            let mut file = Vec::new();
            for v in [rows.len() as i32, 1, rows[0].len() as i32] {
                file.extend_from_slice(&v.to_le_bytes());
            }
            rows.iter().for_each(|r| file.extend_from_slice(r));
            CRecordData::LoadRecordData_FromBytes("test.dat", &file, Some(rows[0].len())).unwrap()
        };
        let mut charm = vec![0u8; 392];
        charm[264..268].copy_from_slice(&1i32.to_le_bytes());
        let mut class = vec![0u8; 2256];
        class[1440..1444].copy_from_slice(&1i32.to_le_bytes());
        let mut t = GameDataTables {
            m_tblAnimusGrowth: vec![table(vec![level(0, 1, 1000, 100), level(1, 2, 9000, 140)])],
            m_tblClass: table(vec![class]),
            ..GameDataTables::default()
        };
        t.m_tblItemData[24] = table(vec![charm]);
        t
    }

    fn world() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        let tables = tables();
        let (dur, lv) = (0, new_charm_gauges(&tables, 0));
        assert_eq!((dur, lv), (0, 100 | (50 << 16)));
        sim.data_tables = Some(Arc::new(tables));
        let p = &mut sim.players[0];
        p.m_bLoad = true;
        p.m_bLive = true;
        p.m_bMapIn = true;
        p.m_byRaceCode = 2;
        p.m_byLevel = 10;
        p.m_wClassRecordIndex = 0;
        p.m_dwAvatorSerial = 1001;
        p.m_dwFP = 500;
        p.m_dwMaxFP = 500;
        p.m_dbInven.m_pStorageList[3] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 3,
            m_byTableCode: ANIMUS_TABLE,
            m_wItemIndex: 0,
            m_dwDur: dur,
            m_dwLv: lv,
            m_wSerial: 77,
            ..Default::default()
        };
        sim
    }

    fn body(out: &[ClientGateCommand], kind: (u8, u8)) -> Option<Vec<u8>> {
        out.iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == kind)
            .map(|f| f.payload.to_vec())
    }

    fn summon(sim: &mut CMainThread, out: &mut Vec<ClientGateCommand>) {
        equip(sim, out);
        recall(sim, out);
    }

    /// Moves the charm from the bag to the animus window.
    fn equip(sim: &mut CMainThread, out: &mut Vec<ClientGateCommand>) {
        let change = _storage_inven_change_request_clzo {
            byStorageCode: 0,
            wItemSerial: 77,
            byNum: 1,
            wReplaceSerial: u16::MAX,
        };
        sim.pc_AnimusInvenChangeRequest(0, &change, out);
        assert_eq!(body(out, (13, 5)), Some(vec![0]));
    }

    fn recall(sim: &mut CMainThread, out: &mut Vec<ClientGateCommand>) {
        let recall = _animus_recall_request_clzo {
            dwAnimusItemSerial: 77,
            wAnimusClientHP: 100,
            wAnimusClientFP: 50,
        };
        sim.pc_AnimusRecallRequest(0, &recall, out);
    }

    #[test]
    fn a_charm_moves_to_the_animus_window_and_is_summoned_for_sixty_fp() {
        let (mut sim, mut out) = (world(), Vec::new());
        summon(&mut sim, &mut out);
        assert!(!sim.players[0].m_dbInven.m_pStorageList[3].m_bLoad);
        assert!(sim.has_animus(0));
        assert_eq!(sim.players[0].m_dwFP, 440);
        let result = body(&out, (22, 2)).unwrap();
        assert_eq!((result[0], result.len()), (0, 19));
        assert!(body(&out, (3, 18)).is_some());

        out.clear();
        sim.pc_AnimusReturnRequest(0, &mut out);
        assert_eq!(body(&out, (22, 4)), Some(vec![0, 77, 0, 0]));
        // Thirty seconds must pass before the next recall.
        let again = _animus_recall_request_clzo {
            dwAnimusItemSerial: 77,
            wAnimusClientHP: 100,
            wAnimusClientFP: 50,
        };
        sim.pc_AnimusRecallRequest(0, &again, &mut out);
        assert_eq!(body(&out, (22, 2)).unwrap()[0], 9);
    }

    #[test]
    fn the_cheats_change_the_charm_that_is_not_summoned() {
        let (mut sim, mut out) = (world(), Vec::new());
        equip(&mut sim, &mut out);
        out.clear();
        assert!(!sim.dev_set_animus_lv(0, 0, &mut out));
        let max = i32::from(sim.players[0].m_byMaxLevel);
        assert!(!sim.dev_set_animus_lv(0, max + 1, &mut out));
        assert!(sim.dev_set_animus_lv(0, 2, &mut out));
        // One past the 1000 that ends level 1.
        assert_eq!(sim.players[0].m_dbAnimus.m_pStorageList[0].m_dwDur, 1001);
        assert_eq!(body(&out, (22, 11)).unwrap().len(), 10);
        assert!(body(&out, (22, 9)).is_some() && body(&out, (22, 10)).is_some());

        recall(&mut sim, &mut out);
        assert_eq!(sim.animus[0].m_byLevel, 2);
        out.clear();
        assert!(sim.dev_set_animus_lv(0, 1, &mut out));
        sim.dev_set_animus_exp(0, 5, &mut out);
        assert!(sim.dev_full_animus_gauge(0, &mut out));
        assert!(out.is_empty(), "the summoned charm is locked");
    }

    #[test]
    fn one_gain_never_passes_more_than_one_level() {
        let (mut sim, mut out) = (world(), Vec::new());
        summon(&mut sim, &mut out);
        out.clear();
        sim.animus_alter_exp(0, 5_000, &mut out);
        assert_eq!((sim.animus[0].m_byLevel, sim.animus[0].m_dwExp), (2, 1000));
        assert_eq!(sim.animus[0].m_dwMaxHP, 140);
        assert_eq!(sim.players[0].m_dbAnimus.m_pStorageList[0].m_dwDur, 1000);
        assert_eq!(body(&out, (22, 12)).unwrap()[6], 2);
    }

    #[test]
    fn a_beaten_animus_goes_home_and_recovers_there() {
        let (mut sim, mut out) = (world(), Vec::new());
        summon(&mut sim, &mut out);
        let foe = Unit { id: OBJ_ID_MONSTER, ..sim.unit(OBJ_ID_ANIMUS, 0).unwrap() };
        sim.animus_set_damage(0, 1_000, &foe, false, &mut out);
        assert_eq!(body(&out, (22, 9)), Some(vec![77, 0, 0, 0]));
        out.clear();
        sim.tick_active_animus(&mut out);
        assert!(!sim.has_animus(0));
        assert_eq!(*body(&out, (3, 26)).unwrap().last().unwrap(), 1);
        assert_eq!(*body(&out, (22, 4)).unwrap().last().unwrap(), RETURN_BEATEN);
        sim.recover_stored_animus(0);
        assert_eq!(sim.players[0].m_dbAnimus.m_pStorageList[0].m_dwLv & 0xFFFF, 5);
    }

    #[test]
    fn the_animus_of_a_dead_master_stays_five_seconds() {
        let (mut sim, mut out) = (world(), Vec::new());
        summon(&mut sim, &mut out);
        sim.player_corpse(0, None, &mut out);
        assert!(!sim.players[0].m_bLive && sim.has_animus(0));
        out.clear();
        let mut ticks = 0;
        while sim.has_animus(0) && ticks < 1_000 {
            sim.tick_count += 1;
            ticks += 1;
            sim.tick_active_animus(&mut out);
        }
        assert_eq!(u64::from(ticks as u32) * sim.cfg.tick_interval_ms, 5_000);
        assert_eq!(*body(&out, (22, 4)).unwrap().last().unwrap(), RETURN_FORCED);
    }

    #[test]
    fn an_animus_follows_its_master() {
        let (mut sim, mut out) = (world(), Vec::new());
        summon(&mut sim, &mut out);
        sim.players[0].m_fCurPos = [200.0, 0.0, 0.0];
        out.clear();
        for _ in 0..60 {
            sim.tick_count += 1;
            sim.tick_active_animus(&mut out);
        }
        assert!(sim.animus[0].m_fCurPos[0] > 150.0, "{:?}", sim.animus[0].m_fCurPos);
        assert!(body(&out, (4, 7)).is_some());
    }
}
