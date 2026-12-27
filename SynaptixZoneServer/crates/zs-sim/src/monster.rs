//! Milestone 6 (`M6`) Monster Slab Arena (`g_Monster[30000]`), Active-Index Simulation Loop,
//! Player-vs-Monster & Monster-vs-Player Combat, EXP/PT Rewards, and `ItemLooting.dat` -> `CItemBox` Drops.
//!
//! Native authorities (`ImageBase = 0x140000000`):
//! - `CMonster::Create` @ `0x1400F1960` (RVA `0xF1960`)
//! - `CMonster::Destroy` @ `0x1400F2200` (RVA `0xF2200`)
//! - `CMonster::SetDamage` @ `0x1400F6060` (RVA `0xF6060`)
//! - `CMonster::Loop` @ `0x1400F7A20` (RVA `0xF7A20`)
//! - `CMonster::SendMsg_Create` @ `0x1400F8110` (`[3, 16]`, `17B`)
//! - `CMonster::SendMsg_Destroy` @ `0x1400F8760` (`[3, 24]`, `7B`)
//! - `CMonster::SendMsg_Move` @ `0x1400F8800` (`[4, 5]`, `14B`)
//! - `CMonster::SendMsg_FixPosition` @ `0x1400F8220` (`[4, 11]`, `19B`)
//! - `CMonster::SendMsg_RealMovePoint` @ `0x1400F8350` (`[4, 22]`, `22B`)
//! - `CMonster::SendMsg_Change_MonsterState` @ `0x1400F8490` (`[11, 151]`, `6B`)
//! - `CMonster::SendMsg_Change_MonsterTarget` @ `0x1400F85B0` (`[11, 153]`, `8B`)
//! - `CMonster::SendMsg_Attack_Gen` @ `0x1400FC2E0` (`[5, 7]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m6_tables::ItemLootingSummary;
use zs_data::native_rows::MonsterCombatRow;
use zs_data::{GameDataTables, MonsterSetIni};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::item_wire::_CHRID;
use zs_protocol::monster_wire::{
    _monster_change_state_zocl, _monster_change_target_player_zocl, _monster_create_zocl,
    _monster_destroy_zocl, _monster_fixpositon_zocl, _monster_move_zocl, _monster_real_move_zocl,
    build_monster_attack_gen_frame, build_pit_boss_announce_frame, MONSTER_DESTROY_DIE,
    MONSTER_DESTROY_RESPAWN,
    OBJ_ID_MONSTER,
};
use zs_protocol::MAX_PLAYER;
use zs_world::PlayerBitset;

use crate::attack::{AttackParam, HitRule, Splash};
use crate::battle::{dist_flat, CounterRule, Swing, Unit, OBJ_ID_PLAYER};
use crate::combat::{CombatRng, _sf_continous};
use crate::effect_param::{state, EffectParam};
use crate::inventory::_STORAGE_LIST_db_con;
use crate::monster_ai::{
    AggroKey, CMonsterAggroMgr, CLootingMgr, MonsterAiState, DEFAULT_AGGRO_EXPIRE_TICKS,
};
use crate::{CMainThread, ClientGateCommand};

/// Native hard monster arena capacity (`g_Monster[30000]`).
pub const MAX_MONSTER: usize = 30_000;

/// Base serial namespace for monsters so monster serials never collide with player serials.
pub const MONSTER_SERIAL_BASE: u32 = 0x1000_0000;

/// Native: `class CMonster` (`g_Monster[30000]`, `Create` @ `0x1400F1960`, `Loop` @ `0x1400F7A20`).
#[derive(Debug, Clone)]
pub struct CMonster {
    pub m_wIndex: u16,
    pub m_dwObjSerial: u32,
    pub m_wRecIndex: u16,
    pub m_strCode: String,
    pub m_strName: String,
    pub m_bLive: bool,
    pub m_bOper: bool,
    pub m_bMove: bool,
    pub m_nMobGrade: i32,
    pub m_byLevel: u8,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_Row: MonsterCombatRow,
    /// Defence per body part (`SetDefPart`, `.c:144693`).
    pub m_fDefPart: [f32; 5],
    /// `CMonsterSkill::m_MinDmg`, `m_MaxDmg` of the normal attack, rolled once (`.c:152365`).
    pub m_nGenAF: [i32; 2],
    /// Only there while the monster has or had an effect.
    pub m_EP: Option<Box<EffectParam>>,
    pub m_SFCont: Option<Box<[[_sf_continous; 8]; 2]>>,
    pub m_u64StunUntilMs: u64,
    m_u64NextRecoverMs: u64,
    pub m_fViewExt: f32,
    pub m_fAttExt: f32,
    /// Body width; native attack range adds half of it.
    pub m_fWidth: f32,
    pub m_bMonsterCondition: i32,
    pub m_nUpLooting: i32,
    pub m_fMovSpd: f32,
    pub m_fWarMovSpd: f32,
    pub m_fMaxMoveArea: f32,
    pub m_bAggressive: bool,
    pub m_wMapIndex: u16,
    pub m_wMapLayer: u16,
    pub m_fSpawnPos: [f32; 3],
    pub m_fCurPos: [f32; 3],
    /// Position before the last step; native range checks accept either one.
    pub m_fOldPos: [f32; 3],
    pub m_fTarPos: [f32; 3],
    pub m_byYAngle: u8,
    pub m_wStateInfo: u16,
    pub m_wLastContEffect: u16,
    pub m_aiState: MonsterAiState,
    pub m_Target: Option<AggroKey>,
    pub m_u64NextActionTick: u64,
    pub m_u64NextAttackMs: u64,
    pub m_u64LastMoveBroadcastTick: u64,
    pub m_spawnerIndex: Option<usize>,
    pub m_bossScheduleIndex: Option<usize>,
    pub m_aggro: CMonsterAggroMgr,
    pub m_looting: CLootingMgr,
    /// `m_eventItem`: what a dungeon gave it to carry.
    pub m_EventItems: Vec<(u8, u16)>,
    /// `m_dwDestroyNextTime`: it only misses now (`m_bApparition`) and vanishes then.
    pub m_u64VanishMs: Option<u64>,
}

impl CMonster {
    pub fn empty(index: u16) -> Self {
        Self {
            m_wIndex: index,
            m_dwObjSerial: 0,
            m_wRecIndex: 0,
            m_strCode: String::new(),
            m_strName: String::new(),
            m_bLive: false,
            m_bOper: false,
            m_bMove: false,
            m_nMobGrade: 0,
            m_byLevel: 1,
            m_dwHP: 0,
            m_dwMaxHP: 100,
            m_Row: MonsterCombatRow::default(),
            m_fDefPart: [0.0; 5],
            m_nGenAF: [0; 2],
            m_EP: None,
            m_SFCont: None,
            m_u64StunUntilMs: 0,
            m_u64NextRecoverMs: 0,
            m_fViewExt: 120.0,
            m_fAttExt: 45.0,
            m_fWidth: 0.0,
            m_bMonsterCondition: 0,
            m_nUpLooting: 0,
            m_fMovSpd: 2.0,
            m_fWarMovSpd: 3.5,
            m_fMaxMoveArea: 320.0,
            m_bAggressive: false,
            m_wMapIndex: 0,
            m_wMapLayer: 0,
            m_fSpawnPos: [0.0; 3],
            m_fCurPos: [0.0; 3],
            m_fOldPos: [0.0; 3],
            m_fTarPos: [0.0; 3],
            m_byYAngle: 0,
            m_wStateInfo: 0,
            m_wLastContEffect: 0xFFFF,
            m_aiState: MonsterAiState::Idle,
            m_Target: None,
            m_u64NextActionTick: 0,
            m_u64NextAttackMs: 0,
            m_u64LastMoveBroadcastTick: 0,
            m_spawnerIndex: None,
            m_bossScheduleIndex: None,
            m_aggro: CMonsterAggroMgr::default(),
            m_looting: CLootingMgr::default(),
            m_EventItems: Vec::new(),
            m_u64VanishMs: None,
        }
    }

    #[inline]
    pub fn is_pit_boss(&self) -> bool {
        self.m_nMobGrade >= 3
    }

    fn effect_state(&self, index: usize) -> bool {
        self.m_EP.as_deref().is_some_and(|ep| ep.state(index))
    }

    /// Native `CheckMonsterStateData` (`.c:145021`): bit 0 runs, bit 1 effect state 7, bit 6 fights
    /// (always set while running, `GetCombatState`).
    fn state_info(&self) -> u16 {
        let runs = u16::from(self.m_aiState.runs());
        runs | u16::from(self.effect_state(state::NO_RUN)) << 1 | runs << 6
    }

    /// Attack distance of the normal attack (`.c:151300`): flat, at most 200 up or down.
    fn reaches(&self, dst: &Unit) -> bool {
        (self.m_fCurPos[1] - dst.pos[1]).abs() <= 200.0
            && dist_flat(self.m_fCurPos, dst.pos) <= self.m_fAttExt
    }

    /// Native: `CMonster::GetMoveSpeed` (`.c:144771`).
    fn move_speed(&self) -> f32 {
        if self.m_aiState.runs() && !self.effect_state(state::NO_RUN) {
            self.m_fWarMovSpd
        } else {
            self.m_fMovSpd
        }
    }

    #[inline]
    pub fn to_create_packet(&self) -> _monster_create_zocl {
        _monster_create_zocl {
            wRecIndex: self.m_wRecIndex,
            wIndex: self.m_wIndex,
            dwSerial: self.m_dwObjSerial,
            zPos: float_to_short3(self.m_fCurPos),
            bYAngle: self.m_byYAngle,
            wStateInfo: self.m_wStateInfo,
        }
    }

    #[inline]
    pub fn to_fix_position_packet(&self) -> _monster_fixpositon_zocl {
        _monster_fixpositon_zocl {
            wRecIndex: self.m_wRecIndex,
            wIndex: self.m_wIndex,
            dwSerial: self.m_dwObjSerial,
            wLastEffectCode: self.m_wLastContEffect,
            zCur: float_to_short3(self.m_fCurPos),
            bYAngle: self.m_byYAngle,
            wStateInfo: self.m_wStateInfo,
        }
    }

    #[inline]
    pub fn to_real_move_packet(&self) -> _monster_real_move_zocl {
        _monster_real_move_zocl {
            wRecIndex: self.m_wRecIndex,
            wIndex: self.m_wIndex,
            dwSerial: self.m_dwObjSerial,
            wLastEffectCode: self.m_wLastContEffect,
            zCur: float_to_short3(self.m_fCurPos),
            zTar: [self.m_fTarPos[0] as i16, self.m_fTarPos[2] as i16],
            wStateInfo: self.m_wStateInfo,
        }
    }

    #[inline]
    pub fn to_destroy_packet(&self, byDestroyCode: u8) -> _monster_destroy_zocl {
        _monster_destroy_zocl {
            wIndex: self.m_wIndex,
            dwSerial: self.m_dwObjSerial,
            byDestroyCode,
        }
    }
}

pub(crate) use crate::battle::dist_3d;

/// Native: `CMonster::SetDefPart` (`.c:144693`): one weak part, the others up to 19 % stronger.
fn roll_def_parts(row: &MonsterCombatRow, rng: &mut CombatRng) -> [f32; 5] {
    let def = row.m_fStdDefFc;
    match (row.m_fWeakPart + 1.0) as i32 {
        weak @ 1..=6 => std::array::from_fn(|i| {
            let more = rng.next_range_u32(20) as f32;
            if i as i32 == weak - 1 { def } else { def * (1.0 + more / 100.0) }
        }),
        _ => [def; 5],
    }
}

/// Native: `CMonsterSkill::SetGen` (`.c:152365`).
fn roll_gen_attack(row: &MonsterCombatRow, rng: &mut CombatRng) -> [i32; 2] {
    let std = row.m_fAttFcStd as i32;
    let half = (std as f32 * 0.9) as i32;
    let min = match std - half {
        gap if gap > 0 => rng.next_range_u32(gap as u32) as i32 + half,
        _ => 0,
    };
    [min, 2 * std - min]
}

#[inline]
fn yaw_byte_toward(from: [f32; 3], to: [f32; 3]) -> u8 {
    let dx = to[0] - from[0];
    let dz = to[2] - from[2];
    let angle = dz.atan2(dx);
    let norm = (angle + std::f32::consts::PI) / std::f32::consts::TAU;
    (norm.clamp(0.0, 1.0) * 255.0).round() as u8
}

/// `tbl_code_unitkey`: native `GetItemKindCode` puts it outside both lootable kinds.
const TBL_CODE_UNIT_KEY: u8 = 19;

pub(crate) struct LootDrop {
    pub table_code: u8,
    pub item_index: u16,
    pub dur: u32,
    pub sockets: u8,
}

/// Native loot roll: `(rand() << 16) + rand()` (`.c:145494`), so the top value is `0x7FFF_7FFF`.
/// `ItemLooting.dat` rates are on this scale, not percent and not per ten thousand.
#[inline]
fn native_loot_roll(rng: &mut CombatRng) -> u32 {
    let high = rng.next_u32() & 0x7FFF;
    let low = rng.next_u32() & 0x7FFF;
    (high << 16) + low
}

/// One roll for a loot row: `rate` decides whether anything falls, then the original gives up after
/// ten picks that hit an unknown item code.
fn pick_loot(
    tables: &GameDataTables,
    loot: &ItemLootingSummary,
    rate: u32,
    rng: &mut CombatRng,
) -> Option<LootDrop> {
    if native_loot_roll(rng) >= rate {
        return None;
    }
    let (table_code, item_index) = (0..10).find_map(|_| {
        let pick = rng.next_range_u32(loot.item_codes.len() as u32);
        tables.resolve_item_code(loot.item_codes.get(pick as usize)?)
    })?;
    // Native `MakeLoot` (`.c:216230`) has no item for the unit-key kind.
    if table_code == TBL_CODE_UNIT_KEY {
        return None;
    }
    let most = tables.get_item_proto(table_code, item_index).map_or(0, |p| p.max_upgrade_sockets);
    let sockets = if most == 0 { 0 } else { rng.next_range_u32(u32::from(most)) as u8 + 1 };
    let dur = tables.GetItemDurPoint(table_code, item_index);
    Some(LootDrop { table_code, item_index, dur, sockets })
}

/// Loot of a holy stone or the keeper: the plain rate of the row, single items (`.c:140655`).
pub(crate) fn roll_loot(
    tables: &GameDataTables,
    loot: &ItemLootingSummary,
    rng: &mut CombatRng,
) -> Option<LootDrop> {
    let mut drop = pick_loot(tables, loot, loot.m_nLootRate as u32, rng)?;
    if zs_data::m4_tables::IsOverLapItem(drop.table_code) {
        drop.dur = 1;
    }
    Some(drop)
}

pub(crate) fn loot_item(tables: Option<&GameDataTables>, drop: &LootDrop) -> _STORAGE_LIST_db_con {
    _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byStorageIndex: 0xFF,
        m_byTableCode: drop.table_code,
        m_wItemIndex: drop.item_index,
        m_dwDur: u64::from(drop.dur),
        m_dwLv: crate::inventory::new_item_lv(
            tables,
            drop.table_code,
            drop.item_index,
            drop.sockets,
        ),
        m_wSerial: 0xFFFF,
        m_bLock: false,
        m_byClientIndex: 0,
        m_byCsMethod: 0,
        m_dwT: 0,
    }
}

/// Native drop count (`.c:145485`): operations times item rate, rounded on the first decimal.
/// Zero operations means the row is switched off.
/// Open: player loot effects (Have 8/73/74/75, Rate 36) and the play-time penalty.
#[inline]
fn monster_loot_roll_count(operation_count: i32, item_prof: f32) -> i32 {
    let scaled = operation_count.max(0) as f32 * item_prof;
    let first_decimal = (scaled * 10.0) as i32 % 10;
    scaled as i32 + i32::from(first_decimal >= 5)
}

/// Native level-gap adjustment (`.c:145506-145541`). `m_nUpLooting` of `-1` or `0` turns it off.
#[inline]
fn monster_loot_rate(loot_rate: u32, level_gap: i32, up_looting: i32, ini: &MonsterSetIni) -> u32 {
    if up_looting == -1 || up_looting == 0 {
        return loot_rate;
    }
    let percent = ini.GetMonsterDropRate(level_gap - up_looting).max(1);
    percent.wrapping_mul(loot_rate / 100)
}

impl CMainThread {
    /// Returns the number of currently live monsters (`O(1)` via active-index tracking).
    #[inline]
    pub fn active_monster_count(&self) -> usize {
        self.active_monster_slots.len()
    }

    /// Gathers all map-in players within AOI radius of `pos` on one layer of the map.
    pub fn gather_map_aoi(&self, map_index: u16, layer: u16, pos: [f32; 3]) -> PlayerBitset {
        if let Some(map) = self.maps.get(usize::from(map_index)) {
            if let Some((sx, sy, _)) = map.GetSectorIndex(pos[0], pos[2]) {
                return self.keep_layer(
                    usize::from(map_index),
                    layer,
                    map.gather_aoi_players(sx, sy),
                );
            }
        }
        PlayerBitset::EMPTY
    }

    /// Broadcasts a Pit Boss lifecycle announcement (`[2, 14]` `_trans_gm_msg_inform_zocl`)
    /// to all currently active map-in players.
    pub fn broadcast_pit_boss_announcement(
        &self,
        message: impl Into<String>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut all_players = PlayerBitset::EMPTY;
        for (i, p) in self.players.iter().enumerate() {
            if p.m_bLoad && p.m_bMapIn {
                all_players.insert(i as u16);
            }
        }
        if all_players.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: all_players,
                except_slot: None,
                frame: build_pit_boss_announce_frame(message),
            });
        }
    }

    /// Native: `CMonster::Create` @ `0x1400F1960` + `CMonster::SendMsg_Create` @ `0x1400F8110`.
    /// Allocates a monster slot in `O(1)` from `free_monster_slots`, hydrates stats from
    /// `MonsterCharacter.dat` (when loaded), registers in `active_monster_slots`, and broadcasts
    /// `[3, 16]` `_monster_create_zocl` to AOI players.
    #[allow(clippy::too_many_arguments)]
    pub fn spawn_monster(
        &mut self,
        map_index: u16,
        rec_index: u16,
        pos: [f32; 3],
        spawner_index: Option<usize>,
        boss_schedule_index: Option<usize>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        self.spawn_on_layer(map_index, 0, rec_index, pos, spawner_index, boss_schedule_index, gate_out)
    }

    /// [`Self::spawn_monster`] on a layer of the map (`m_nLayerIndex`).
    #[allow(clippy::too_many_arguments)]
    pub(crate) fn spawn_on_layer(
        &mut self,
        map_index: u16,
        layer: u16,
        rec_index: u16,
        pos: [f32; 3],
        spawner_index: Option<usize>,
        boss_schedule_index: Option<usize>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Option<u16> {
        let slot = self.free_monster_slots.pop()?;
        let serial = self.next_monster_serial;
        self.next_monster_serial = self
            .next_monster_serial
            .wrapping_add(1)
            .max(MONSTER_SERIAL_BASE);

        let combat_row = self
            .data_tables
            .as_deref()
            .and_then(|t| t.monster_combat_row(usize::from(rec_index)));
        let rec = self
            .data_tables
            .as_deref()
            .and_then(|t| t.decode_monster_record(usize::from(rec_index)));

        let mut spawn_pos = pos;
        if let Some(map) = self.maps.get(usize::from(map_index)) {
            if map.m_Bsp.m_bLoaded {
                if let Some(snapped_y) = map.m_Bsp.GetNextYposForServer(spawn_pos, spawn_pos) {
                    spawn_pos[1] = snapped_y;
                }
            }
        }

        let mon = &mut self.monsters[usize::from(slot)];
        *mon = CMonster::empty(slot);
        mon.m_dwObjSerial = serial;
        mon.m_wRecIndex = rec_index;
        mon.m_bLive = true;
        mon.m_bOper = true;
        mon.m_wMapIndex = map_index;
        mon.m_wMapLayer = layer;
        mon.m_fSpawnPos = spawn_pos;
        mon.m_fCurPos = spawn_pos;
        mon.m_fOldPos = spawn_pos;
        mon.m_fTarPos = spawn_pos;
        mon.m_spawnerIndex = spawner_index;
        mon.m_bossScheduleIndex = boss_schedule_index;
        mon.m_u64NextActionTick = self.tick_count.saturating_add(40);

        if let Some(r) = rec {
            mon.m_strCode = r.m_strCode.clone();
            mon.m_strName = if r.m_strName.is_empty() {
                r.m_strCode.clone()
            } else {
                r.m_strName.clone()
            };
            mon.m_nMobGrade = r.m_nMobGrade;
            mon.m_byLevel = (r.m_fLevel.round().clamp(1.0, 255.0)) as u8;
            let max_hp = r.m_fMaxHP.max(1.0) as u32;
            mon.m_dwMaxHP = max_hp;
            mon.m_dwHP = max_hp;
            mon.m_Row = combat_row.unwrap_or_default();
            // `SearchNearPlayer` looks no further than 300 (`.c:153370`).
            mon.m_fViewExt = r.m_fViewExt.min(300.0);
            mon.m_fAttExt = r.m_fAttExt;
            mon.m_fWidth = r.m_fWidth.max(0.0);
            mon.m_bMonsterCondition = r.m_bMonsterCondition;
            mon.m_nUpLooting = r.m_nUpLooting;
            mon.m_fMovSpd = r.m_fMovSpd;
            mon.m_fWarMovSpd = r.m_fWarMovSpd;
            mon.m_fMaxMoveArea = (r.m_nMaxMoveArea as f32).clamp(120.0, 900.0);
            mon.m_bAggressive = r.is_aggressive();
        } else {
            mon.m_strCode = format!("mon_{rec_index}");
            mon.m_strName = format!("Monster #{rec_index}");
            if boss_schedule_index.is_some()
                || spawner_index
                    .and_then(|i| self.m_Spawners.get(i))
                    .is_some_and(|s| s.is_pit_boss)
            {
                mon.m_nMobGrade = 3;
            }
            mon.m_dwMaxHP = 250;
            mon.m_dwHP = 250;
            // Only without data files (tests).
            mon.m_Row = MonsterCombatRow {
                m_nRaceCode: -1,
                m_fLevel: 1.0,
                m_fExt: 75.0,
                m_fAttFcStd: 35.0,
                m_nProperty: -1,
                m_fAttGap: 0.5,
                m_fMinAFSelProb: 30.0,
                m_fMaxAFSelProb: 60.0,
                m_fStdDefFc: 12.0,
                m_fDefGap: 0.5,
                m_fDefFacing: 0.5,
                m_fMaxHP: 250.0,
                m_fAttSpd: 1500.0,
                m_fViewExt: 120.0,
                m_fAttExt: 45.0,
                ..MonsterCombatRow::default()
            };
        }
        mon.m_fDefPart = roll_def_parts(&mon.m_Row, &mut self.m_CombatRng);
        mon.m_nGenAF = roll_gen_attack(&mon.m_Row, &mut self.m_CombatRng);

        let is_boss = mon.is_pit_boss();
        let boss_name = mon.m_strName.clone();
        let create_frame = mon.to_create_packet().encode();

        self.active_monster_slots.push(slot);

        let aoi = self.gather_map_aoi(map_index, layer, spawn_pos);
        if aoi.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: create_frame,
            });
        }

        // P0-3: Only announce true scheduled Pit Boss spawns (`CBossSchedule` @ 0x14035EFB0),
        // never static `_mon_block` map wake-ups that would spam ~23 notices on first login.
        if is_boss && boss_schedule_index.is_some() {
            self.broadcast_pit_boss_announcement(
                format!("[Pit Boss] {boss_name} has appeared!"),
                gate_out,
            );
        }

        Some(slot)
    }

    /// Native: `CMonster::Destroy` @ `0x1400F2200` + `CMonster::SendMsg_Destroy` @ `0x1400F8760`.
    pub fn despawn_monster(
        &mut self,
        mon_slot: u16,
        byDestroyCode: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(mon_slot);
        if idx >= MAX_MONSTER || !self.monsters[idx].m_bLive {
            return;
        }

        let map_index = self.monsters[idx].m_wMapIndex;
        let layer = self.monsters[idx].m_wMapLayer;
        let pos = self.monsters[idx].m_fCurPos;
        let spawner_idx = self.monsters[idx].m_spawnerIndex;
        let boss_sched_idx = self.monsters[idx].m_bossScheduleIndex;
        let destroy_frame = self.monsters[idx].to_destroy_packet(byDestroyCode).encode();

        self.monsters[idx].m_bLive = false;
        self.monsters[idx].m_bOper = false;
        self.monsters[idx].m_bMove = false;
        self.monsters[idx].m_aggro.ResetAggro();
        self.monsters[idx].m_looting.Init();

        if let Some(pos_in_active) = self.active_monster_slots.iter().position(|&s| s == mon_slot) {
            self.active_monster_slots.swap_remove(pos_in_active);
        }
        self.free_monster_slots.push(mon_slot);

        if let Some(sp_i) = spawner_idx {
            if let Some(sp) = self.m_Spawners.get_mut(sp_i) {
                sp.current_live = sp.current_live.saturating_sub(1);
                sp.next_respawn_tick = self.tick_count.saturating_add(sp.regen_ticks);
            }
        }
        if let Some(bs_i) = boss_sched_idx {
            if let Some(bs) = self.m_BossSchedule.get_mut(bs_i) {
                bs.active_monster_slot = None;
                bs.despawn_at_tick = None;
                bs.next_spawn_tick = self.tick_count.saturating_add(bs.interval_ticks);
            }
        }

        let aoi = self.gather_map_aoi(map_index, layer, pos);
        if aoi.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: destroy_frame,
            });
        }
    }

    /// Sends `[4, 11]` `_monster_fixpositon_zocl` / `[4, 22]` `_monster_real_move_zocl`
    /// for all active monsters on the player's map within the native 2D sector AOI rectangle (`pc_NewPosStart`).
    pub fn send_aoi_monsters_to_player(
        &self,
        player_slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p_idx = usize::from(player_slot);
        if p_idx >= MAX_PLAYER || !self.players[p_idx].m_bMapIn || self.active_monster_slots.is_empty()
        {
            return;
        }
        let map_index = self.players[p_idx].m_wMapIndex;
        let layer = self.players[p_idx].m_wMapLayer;
        let p_pos = self.players[p_idx].m_fCurPos;
        let map_opt = self.maps.get(usize::from(map_index));
        let player_sec = map_opt.and_then(|m| m.GetSectorIndex(p_pos[0], p_pos[2]));
        let radius = map_opt
            .map(|m| m.m_pMapSet.m_nRadius.max(1) as usize)
            .unwrap_or(5);

        for &mon_slot in &self.active_monster_slots {
            let mon = &self.monsters[usize::from(mon_slot)];
            if !mon.m_bLive || (mon.m_wMapIndex, mon.m_wMapLayer) != (map_index, layer) {
                continue;
            }
            let visible = match (map_opt, player_sec) {
                (Some(map), Some((p_sx, p_sy, _))) => map
                    .GetSectorIndex(mon.m_fCurPos[0], mon.m_fCurPos[2])
                    .is_some_and(|(m_sx, m_sy, _)| {
                        m_sx.abs_diff(p_sx) <= radius && m_sy.abs_diff(p_sy) <= radius
                    }),
                _ => dist_3d(p_pos, mon.m_fCurPos) <= 500.0,
            };
            if visible {
                let frame = if mon.m_bMove {
                    mon.to_real_move_packet().encode()
                } else {
                    mon.to_fix_position_packet().encode()
                };
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: player_slot,
                    frame,
                });
            }
        }
    }

    /// Streams incremental monster AOI enter (`[4, 11]`/`[4, 22]`) and exit (`[3, 24]`) frames
    /// to `player_slot` whenever the player crosses a `100.0` RF-unit sector boundary.
    pub fn stream_monster_aoi_diff_for_player(
        &self,
        player_slot: u16,
        map_idx: usize,
        old_sec: Option<(usize, usize)>,
        new_sec: (usize, usize),
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if self.active_monster_slots.is_empty() {
            return;
        }
        let Some(map) = self.maps.get(map_idx) else {
            return;
        };
        let radius = map.m_pMapSet.m_nRadius.max(1) as usize;
        let map_u16 = map_idx as u16;
        let layer = self.players[usize::from(player_slot)].m_wMapLayer;

        for &mon_slot in &self.active_monster_slots {
            let mon = &self.monsters[usize::from(mon_slot)];
            if !mon.m_bLive || (mon.m_wMapIndex, mon.m_wMapLayer) != (map_u16, layer) {
                continue;
            }
            let Some((m_sx, m_sy, _)) = map.GetSectorIndex(mon.m_fCurPos[0], mon.m_fCurPos[2]) else {
                continue;
            };
            let was_vis = old_sec.is_some_and(|(ox, oy)| {
                m_sx.abs_diff(ox) <= radius && m_sy.abs_diff(oy) <= radius
            });
            let now_vis = m_sx.abs_diff(new_sec.0) <= radius && m_sy.abs_diff(new_sec.1) <= radius;
            if !was_vis && now_vis {
                let frame = if mon.m_bMove {
                    mon.to_real_move_packet().encode()
                } else {
                    mon.to_fix_position_packet().encode()
                };
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: player_slot,
                    frame,
                });
            } else if was_vis && !now_vis {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: player_slot,
                    frame: _monster_destroy_zocl {
                        wIndex: mon.m_wIndex,
                        dwSerial: mon.m_dwObjSerial,
                        byDestroyCode: MONSTER_DESTROY_RESPAWN,
                    }
                    .encode(),
                });
            }
        }
    }

    /// Damage of a player without an attack (GM commands). Returns `true` when the monster died.
    pub fn apply_monster_damage(
        &mut self,
        mon_slot: u16,
        attacker_slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some(att) = self.unit(OBJ_ID_PLAYER, attacker_slot) else {
            return false;
        };
        let damage = damage.min(i32::MAX as u32) as i32;
        self.monster_set_damage(mon_slot, damage, &att, false, gate_out)
    }

    /// Native: `CMonster::SetDamage` (`.c:146305`). EXP is given per hit elsewhere
    /// (`_CheckExpAfterAttack`), and monsters drop no money. Returns `true` when it died.
    pub(crate) fn monster_set_damage(
        &mut self,
        mon_slot: u16,
        damage: i32,
        att: &Unit,
        critical: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let m_idx = usize::from(mon_slot);
        if !self.monsters.get(m_idx).is_some_and(|m| m.m_bLive) {
            return false;
        }
        let cur_tick = self.tick_count;
        // Animus and towers draw the monster to themselves, but the loot is for their master.
        let looter = att.owner.map(|o| (o, self.players[usize::from(o)].m_dwAvatorSerial));
        let mon = &mut self.monsters[m_idx];
        if damage >= 0 {
            if let Some((slot, serial)) = looter {
                mon.m_looting.PushDamage(slot, serial, damage as u32);
                mon.m_aggro
                    .SetAggro((att.id, att.index, att.serial), damage as u32, 1.0, cur_tick);
            }
        }
        if damage > 0 {
            mon.m_dwHP = mon.m_dwHP.saturating_sub(damage as u32);
        }
        if mon.m_dwHP == 0 {
            self.monster_dies(mon_slot, looter, gate_out);
            return true;
        }
        let top = mon.m_aggro.GetTopAggroCharacter();
        if top.is_some() && matches!(mon.m_aiState, MonsterAiState::Idle | MonsterAiState::Patrol) {
            mon.m_aiState = MonsterAiState::Chase;
        }
        let staggers = critical && mon.m_Row.m_bMonsterCondition == 0;
        self.set_monster_target(mon_slot, top, gate_out);
        if staggers {
            self.stun_unit(OBJ_ID_MONSTER, mon_slot, gate_out);
        }
        false
    }

    /// Tells the clients whom the monster hunts now: `[11, 153]` (`.c:147355`), -1 for an animus or
    /// a tower.
    fn set_monster_target(
        &mut self,
        mon_slot: u16,
        target: Option<AggroKey>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mon = &mut self.monsters[usize::from(mon_slot)];
        if mon.m_Target == target {
            return;
        }
        mon.m_Target = target;
        let frame = _monster_change_target_player_zocl {
            dwSerial: mon.m_dwObjSerial,
            dwTargetSerial: target
                .filter(|t| t.0 == OBJ_ID_PLAYER)
                .map_or(u32::MAX, |t| t.2),
        }
        .encode();
        self.report_monster(mon_slot, frame, gate_out);
    }

    /// Sends a frame to everybody who sees the monster.
    fn report_monster(&self, mon_slot: u16, frame: RfFrame, gate_out: &mut Vec<ClientGateCommand>) {
        let mon = &self.monsters[usize::from(mon_slot)];
        let recipients = self.gather_map_aoi(mon.m_wMapIndex, mon.m_wMapLayer, mon.m_fCurPos);
        if recipients.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport { recipients, except_slot: None, frame });
        }
    }

    fn monster_dies(
        &mut self,
        mon_slot: u16,
        last_hit: Option<(u16, u32)>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mon = &self.monsters[usize::from(mon_slot)];
        let (serial, map, pos) = (mon.m_dwObjSerial, mon.m_wMapIndex, mon.m_fCurPos);
        let (code, name) = (mon.m_strCode.clone(), mon.m_strName.clone());
        let is_boss = mon.is_pit_boss();
        // Every kill of the last attacker counts for hunting quests (`RecvKillMessage`, `.c:53411`).
        if let Some((slot, _)) = last_hit {
            let hunted = crate::dungeon::DungeonEvent::Hunt(mon.m_wRecIndex, pos);
            if !self.dungeon_event(slot, &hunted, gate_out) {
                self.quest_act_with_party(slot, crate::quest::ACT_HUNT, &code, gate_out);
            }
        }
        self.drop_event_items(mon_slot, gate_out);
        let mon = &self.monsters[usize::from(mon_slot)];
        if let Some((slot, looter)) = mon.m_looting.GetLooter().or(last_hit) {
            self.spawn_monster_loot_boxes(mon_slot, serial, &code, map, pos, slot, looter, gate_out);
            if is_boss {
                let killer = &self.players[usize::from(slot)].m_wszAvatorName;
                let killer = if killer.is_empty() { "Unknown" } else { killer };
                let text = format!("[Pit Boss] {name} has been defeated by {killer}!");
                self.broadcast_pit_boss_announcement(text, gate_out);
            }
        }
        self.despawn_monster(mon_slot, MONSTER_DESTROY_DIE, gate_out);
    }

    /// Resolves `ItemLooting.dat` entries for `monster_code` and spawns ground `CItemBox` items
    /// into M4's 5,064-slot `m_ItemBoxes` arena.
    #[allow(clippy::too_many_arguments)]
    fn spawn_monster_loot_boxes(
        &mut self,
        mon_slot: u16,
        mon_serial: u32,
        monster_code: &str,
        map_index: u16,
        pos: [f32; 3],
        looter_slot: u16,
        looter_serial: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut drops: Vec<LootDrop> = Vec::new();
        if let Some(tables) = self.data_tables.as_deref() {
            let is_boss = self.monsters[usize::from(mon_slot)].m_bMonsterCondition == 1;
            let up_looting = self.monsters[usize::from(mon_slot)].m_nUpLooting;
            let level_gap = i32::from(self.monsters[usize::from(mon_slot)].m_byLevel)
                - i32::from(self.players[usize::from(looter_slot)].m_byLevel);
            let item_prof = tables.server_rate_ini.ItemRootRate;
            for loot in tables.find_all_item_looting_by_code(monster_code) {
                let rate = monster_loot_rate(
                    loot.m_nLootRate as u32,
                    level_gap,
                    up_looting,
                    &tables.monster_set_ini,
                );
                for _ in 0..monster_loot_roll_count(loot.m_nOperationCount, item_prof) {
                    let Some(drop) = pick_loot(tables, &loot, rate, &mut self.m_CombatRng) else {
                        continue;
                    };
                    if drop.dur == 0 && zs_data::m4_tables::IsOverLapItem(drop.table_code) {
                        continue;
                    }
                    drops.push(drop);
                }
            }
            tracing::debug!(
                monster = monster_code,
                is_boss,
                level_gap,
                drops = drops.len(),
                "monster loot rolled"
            );
        } else {
            // Deterministic fallback booty drop when running lightweight unit tests without RF_Bin
            drops.push(LootDrop {
                table_code: 20, // tbl_code_booty
                item_index: 0,
                dur: 1,
                sockets: 0,
            });
        }

        let thrower = _CHRID {
            byID: OBJ_ID_MONSTER,
            wIndex: mon_slot,
            dwSerial: mon_serial,
        };
        for drop in drops {
            let drop_pos = self.rand_pos_in_range(map_index, pos, 10);
            let item = loot_item(self.data_tables.as_deref(), &drop);
            let _ = self.CreateItemBox(
                item,
                Some(looter_slot),
                Some(looter_serial),
                thrower,
                0xFF,
                0, // native passes create code 0 for monster loot (`.c:145575`)
                map_index,
                drop_pos,
                false,
                gate_out,
            );
        }
    }

    /// Native: `CMapData::GetRandPosInRange` (`.c:169806`): up to 51 whole-unit offsets inside
    /// `range`, taking the first one that can be reached. Falls back to `std_pos`.
    pub(crate) fn rand_pos_in_range(&mut self, map_index: u16, std_pos: [f32; 3], range: u32) -> [f32; 3] {
        let half = (range / 2) as f32;
        for _ in 0..=50 {
            let new_pos = [
                std_pos[0] - half + self.m_CombatRng.next_range_u32(range) as f32,
                std_pos[1],
                std_pos[2] - half + self.m_CombatRng.next_range_u32(range) as f32,
            ];
            let reachable = self.maps.get(usize::from(map_index)).is_none_or(|map| {
                !map.m_Bsp.m_bLoaded || map.m_Bsp.CanYouGoThere(std_pos, new_pos)
            });
            if reachable {
                return new_pos;
            }
        }
        std_pos
    }

    /// Native: `CMonster::Loop` @ `0x1400F7A20` (RVA `0xF7A20`).
    /// Steps ONLY `active_monster_slots` on maps that currently have `>= 1` player
    /// (`occupied_sector_count() > 0`), hibernating monsters on empty maps so idle worlds stay `< 1 ms`.
    pub fn tick_active_monsters(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        if self.active_monster_slots.is_empty() {
            return;
        }

        let mut map_has_players = [false; 256];
        let mut any_map_active = false;
        for (m_idx, map) in self.maps.iter().enumerate() {
            if m_idx < map_has_players.len() && map.occupied_sector_count() > 0 {
                map_has_players[m_idx] = true;
                any_map_active = true;
            }
        }
        if !any_map_active {
            return;
        }

        let cur_tick = self.tick_count;
        let active_snapshot: Vec<u16> = self.active_monster_slots.clone();

        for mon_slot in active_snapshot {
            let m_idx = usize::from(mon_slot);
            if !self.monsters[m_idx].m_bLive || !self.monsters[m_idx].m_bOper {
                continue;
            }
            let mon_map = usize::from(self.monsters[m_idx].m_wMapIndex);
            if mon_map < map_has_players.len()
                && !map_has_players[mon_map]
                && self.monsters[m_idx].m_aggro.is_empty()
            {
                continue;
            }

            if self.monsters[m_idx].m_u64VanishMs.is_some_and(|at| self.now_ms() > at) {
                self.despawn_monster(mon_slot, 1, gate_out);
                continue;
            }

            // Periodic aggro decay every 20 ticks (1s)
            if cur_tick % 20 == 0 && !self.monsters[m_idx].m_aggro.is_empty() {
                self.monsters[m_idx]
                    .m_aggro
                    .Process(cur_tick, 2.0, DEFAULT_AGGRO_EXPIRE_TICKS);
            }

            self.recover_monster(mon_slot);
            if self.now_ms() < self.monsters[m_idx].m_u64StunUntilMs
                || self.monsters[m_idx].effect_state(state::STUN)
            {
                continue;
            }
            match self.monsters[m_idx].m_aiState {
                MonsterAiState::Idle => self.step_monster_idle(mon_slot, cur_tick, gate_out),
                MonsterAiState::Patrol => self.step_monster_patrol(mon_slot, cur_tick, gate_out),
                MonsterAiState::Chase => self.step_monster_chase(mon_slot, cur_tick, gate_out),
                MonsterAiState::Attack => self.step_monster_attack(mon_slot, gate_out),
                MonsterAiState::Return | MonsterAiState::Evade => {
                    self.step_monster_return(mon_slot, cur_tick, gate_out)
                }
            }
            self.sync_monster_state(mon_slot, gate_out);
        }
    }

    /// `[11, 151]` when the walk, run or fight state changed since the last loop.
    fn sync_monster_state(&mut self, mon_slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let mon = &mut self.monsters[usize::from(mon_slot)];
        let info = mon.state_info();
        if !mon.m_bLive || mon.m_wStateInfo == info {
            return;
        }
        mon.m_wStateInfo = info;
        let frame = _monster_change_state_zocl {
            dwSerial: mon.m_dwObjSerial,
            wMonsterState: info,
        }
        .encode();
        self.report_monster(mon_slot, frame, gate_out);
    }

    /// Native: `CheckAutoRecoverHP` (`.c:144960`), bosses only, and `AutoRecover` (`.c:146822`):
    /// effect 32 heals or poisons, but never below a tenth of the HP.
    fn recover_monster(&mut self, mon_slot: u16) {
        let now = self.now_ms();
        let mon = &mut self.monsters[usize::from(mon_slot)];
        let row = &mon.m_Row;
        let mut hp = mon.m_dwHP as f32;
        if row.m_bMonsterCondition == 1
            && row.m_fHPRecDelay > 0.0
            && row.m_fHPRecUnit > 0.0
            && mon.m_dwHP < mon.m_dwMaxHP
            && now >= mon.m_u64NextRecoverMs
        {
            hp += row.m_fHPRecUnit;
            mon.m_u64NextRecoverMs = now + (row.m_fHPRecDelay * 1000.0) as u64;
        }
        if now / 1000 != now.saturating_sub(self.cfg.tick_interval_ms) / 1000 {
            let alter = mon.m_EP.as_deref().map_or(0.0, |ep| ep.plus(32)).trunc();
            if alter > 0.0 || hp + alter > (mon.m_dwMaxHP / 10) as f32 {
                hp += alter;
            }
        }
        mon.m_dwHP = (hp as u32).clamp(1, mon.m_dwMaxHP.max(1));
    }

    fn move_monster_toward(
        &mut self,
        mon_slot: u16,
        target_pos: [f32; 3],
        speed: f32,
        cur_tick: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let m_idx = usize::from(mon_slot);
        let cur = self.monsters[m_idx].m_fCurPos;
        let dx = target_pos[0] - cur[0];
        let dz = target_pos[2] - cur[2];
        let dist_xz = (dx * dx + dz * dz).sqrt();
        if dist_xz <= 1.0 {
            self.monsters[m_idx].m_bMove = false;
            return true;
        }

        // Native `CCharacter::Move` (`.c:162334`): `R3GetLoopTime() * 15 * speed` units per frame.
        // The client moves the monster with the same formula, so both must agree.
        let step = (speed * 15.0 * self.cfg.tick_interval_ms as f32 / 1000.0).min(dist_xz);
        let mut next = [
            cur[0] + (dx / dist_xz) * step,
            cur[1],
            cur[2] + (dz / dist_xz) * step,
        ];

        let map_index = self.monsters[m_idx].m_wMapIndex;
        if let Some(map) = self.maps.get(usize::from(map_index)) {
            if map.m_Bsp.m_bLoadedEbp && !map.m_Bsp.CanYouGoThere(cur, next) {
                self.monsters[m_idx].m_bMove = false;
                return false;
            }
            if map.m_Bsp.m_bLoaded {
                if let Some(snapped_y) = map.m_Bsp.GetNextYposForServer(cur, next) {
                    next[1] = snapped_y;
                }
            }
        }

        self.monsters[m_idx].m_fOldPos = cur;
        self.monsters[m_idx].m_fCurPos = next;
        self.monsters[m_idx].m_fTarPos = target_pos;
        self.monsters[m_idx].m_byYAngle = yaw_byte_toward(cur, next);
        self.monsters[m_idx].m_bMove = true;

        // Coalesce monster move broadcasts to at most every 5 ticks (250ms)
        if cur_tick.saturating_sub(self.monsters[m_idx].m_u64LastMoveBroadcastTick) >= 5 {
            self.monsters[m_idx].m_u64LastMoveBroadcastTick = cur_tick;
            let serial = self.monsters[m_idx].m_dwObjSerial;
            let aoi = self.gather_map_aoi(map_index, self.monsters[m_idx].m_wMapLayer, next);
            if aoi.count() > 0 {
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: _monster_move_zocl {
                        dwSerial: serial,
                        zCur: float_to_short3(next),
                        zTar: [target_pos[0] as i16, target_pos[2] as i16],
                    }
                    .encode(),
                });
            }
        }
        false
    }

    fn step_monster_idle(
        &mut self,
        mon_slot: u16,
        cur_tick: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let m_idx = usize::from(mon_slot);
        // If already has aggro, chase immediately
        if let Some(top) = self.monsters[m_idx].m_aggro.GetTopAggroCharacter() {
            self.set_monster_target(mon_slot, Some(top), gate_out);
            self.monsters[m_idx].m_aiState = MonsterAiState::Chase;
            return;
        }

        // Aggressive monster proximity scan
        if self.monsters[m_idx].m_bAggressive {
            if let Some(u) = self.nearest_prey(mon_slot) {
                let key = (u.id, u.index, u.serial);
                self.monsters[m_idx].m_aggro.SetAggro(key, 1, 1.0, cur_tick);
                self.monsters[m_idx].m_aiState = MonsterAiState::Chase;
                self.set_monster_target(mon_slot, Some(key), gate_out);
                return;
            }
        }

        // Otherwise wander/patrol around spawn point when action timer expires
        if cur_tick >= self.monsters[m_idx].m_u64NextActionTick {
            let rx = (self.m_CombatRng.next_f32() * 2.0 - 1.0) * 40.0;
            let rz = (self.m_CombatRng.next_f32() * 2.0 - 1.0) * 40.0;
            let sp = self.monsters[m_idx].m_fSpawnPos;
            self.monsters[m_idx].m_fTarPos = [sp[0] + rx, sp[1], sp[2] + rz];
            self.monsters[m_idx].m_u64NextActionTick = cur_tick.saturating_add(100);
            self.monsters[m_idx].m_aiState = MonsterAiState::Patrol;
        }
    }

    fn step_monster_patrol(
        &mut self,
        mon_slot: u16,
        cur_tick: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let m_idx = usize::from(mon_slot);
        if self.monsters[m_idx].m_aggro.GetTopAggroCharacter().is_some() {
            self.monsters[m_idx].m_aiState = MonsterAiState::Chase;
            return;
        }
        let tar = self.monsters[m_idx].m_fTarPos;
        let spd = self.monsters[m_idx].move_speed();
        let arrived = self.move_monster_toward(mon_slot, tar, spd, cur_tick, gate_out);
        if arrived || cur_tick >= self.monsters[m_idx].m_u64NextActionTick {
            self.monsters[m_idx].m_bMove = false;
            self.monsters[m_idx].m_u64NextActionTick = cur_tick.saturating_add(60);
            self.monsters[m_idx].m_aiState = MonsterAiState::Idle;
        }
    }

    /// Native: `CMonsterHelper::SearchNearPlayer` (`.c:153370`).
    fn nearest_prey(&self, mon_slot: u16) -> Option<Unit> {
        let mon = &self.monsters[usize::from(mon_slot)];
        let near = self.gather_map_aoi(mon.m_wMapIndex, mon.m_wMapLayer, mon.m_fCurPos);
        near.iter_slots()
            .filter_map(|s| self.unit(OBJ_ID_PLAYER, s))
            .filter(|u| {
                (u.map, u.layer) == (mon.m_wMapIndex, mon.m_wMapLayer)
                    && i32::from(u.race) != mon.m_Row.m_nRaceCode
                    && dist_flat(mon.m_fCurPos, u.pos) <= mon.m_fViewExt
                    && mon.sees(u.pos, None)
                    && !self.is_hidden(u.index, true)
                    && self.can_be_attacked(u, true)
                    && self.line_is_free(u.map, mon.m_fCurPos, u.pos)
            })
            .min_by(|a, b| {
                dist_flat(mon.m_fCurPos, a.pos).total_cmp(&dist_flat(mon.m_fCurPos, b.pos))
            })
    }

    /// The top of the threat list while it can still be hunted.
    fn hunted(&mut self, mon_slot: u16) -> Option<Unit> {
        loop {
            let mon = &self.monsters[usize::from(mon_slot)];
            let key = mon.m_aggro.GetTopAggroCharacter()?;
            let there = self
                .unit(key.0, key.1)
                .filter(|u| u.serial == key.2 && (u.map, u.layer) == (mon.m_wMapIndex, mon.m_wMapLayer))
                .filter(|u| u.id != OBJ_ID_PLAYER || !self.is_hidden(u.index, true));
            if there.is_some() {
                return there;
            }
            self.monsters[usize::from(mon_slot)].m_aggro.remove(key);
        }
    }

    fn step_monster_chase(
        &mut self,
        mon_slot: u16,
        cur_tick: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let m_idx = usize::from(mon_slot);
        let mon = &mut self.monsters[m_idx];
        if dist_3d(mon.m_fCurPos, mon.m_fSpawnPos) > mon.m_fMaxMoveArea {
            mon.m_aggro.ResetAggro();
        }
        let Some(dst) = self.hunted(mon_slot) else {
            self.set_monster_target(mon_slot, None, gate_out);
            self.monsters[m_idx].m_aiState = MonsterAiState::Return;
            return;
        };
        self.set_monster_target(mon_slot, Some((dst.id, dst.index, dst.serial)), gate_out);
        let mon = &mut self.monsters[m_idx];
        if mon.reaches(&dst) {
            mon.m_bMove = false;
            mon.m_aiState = MonsterAiState::Attack;
            return;
        }
        let speed = mon.move_speed();
        self.move_monster_toward(mon_slot, dst.pos, speed, cur_tick, gate_out);
    }

    fn step_monster_attack(&mut self, mon_slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let m_idx = usize::from(mon_slot);
        let now = self.now_ms();
        let Some(dst) = self.hunted(mon_slot).filter(|d| self.monsters[m_idx].reaches(d)) else {
            self.monsters[m_idx].m_aiState = MonsterAiState::Chase;
            return;
        };
        if now < self.monsters[m_idx].m_u64NextAttackMs || !self.can_be_attacked(&dst, true) {
            return;
        }
        let Some(me) = self.unit(OBJ_ID_MONSTER, mon_slot) else {
            return;
        };
        let mon = &mut self.monsters[m_idx];
        mon.m_u64NextAttackMs = now + mon.m_Row.m_fAttSpd.max(0.0) as u64;
        let row = &mon.m_Row;
        let param = AttackParam {
            tol: row.m_nProperty,
            min_af: mon.m_nGenAF[0],
            max_af: mon.m_nGenAF[1],
            min_sel: row.m_fMinAFSelProb as i32,
            max_sel: row.m_fMaxAFSelProb as i32,
            hit: HitRule::Monster { skill: row.m_fAttSklUnit as i32 },
            weapon_gap: row.m_fAttGap,
            ep: mon.m_EP.as_deref().cloned().unwrap_or_default(),
            ..AttackParam::default()
        };
        // `make_gen_attack_param` (`.c:149051`).
        let splash = if row.m_nAttType > 2 {
            Splash::Area { radius: 90 }
        } else {
            Splash::Single
        };
        let counter = if row.m_bMonsterCondition == 1 {
            CounterRule::Never
        } else {
            CounterRule::Normal { near: row.m_bAttRangeType == 0 }
        };
        let swing = if self.monsters[m_idx].m_u64VanishMs.is_some() {
            Swing::missed(dst)
        } else {
            self.resolve_attack(&me, &param, splash, dst.pos, Some(dst), counter)
        };
        let frame = build_monster_attack_gen_frame(
            me.serial,
            swing.first_part(),
            swing.critical,
            swing.dam_list(),
            self.cfg.wire_mode,
        );
        self.report_monster(mon_slot, frame, gate_out);
        self.apply_swing(&me, &swing, gate_out);
    }

    /// Native gives no HP back on the way home.
    fn step_monster_return(
        &mut self,
        mon_slot: u16,
        cur_tick: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let m_idx = usize::from(mon_slot);
        let home = self.monsters[m_idx].m_fSpawnPos;
        let speed = self.monsters[m_idx].move_speed();
        if self.move_monster_toward(mon_slot, home, speed, cur_tick, gate_out) {
            let mon = &mut self.monsters[m_idx];
            mon.m_bMove = false;
            mon.m_aggro.ResetAggro();
            mon.m_u64NextActionTick = cur_tick.saturating_add(40);
            mon.m_aiState = MonsterAiState::Idle;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::spawner::{CBossScheduleEntry, MonsterSpawnerEntry};
    use crate::SimConfig;
    use zs_data::_map_fld;
    use zs_protocol::combat_wire::_attack_gen_request_clzo;
    use zs_protocol::WireMode;
    use zs_world::{CBsp, CMapData};

    fn make_monster_world(wire_mode: WireMode) -> CMainThread {
        let cfg = SimConfig {
            wire_mode,
            ..Default::default()
        };
        let fld = _map_fld {
            m_dwIndex: 0,
            m_strCode: "NeutralA".to_string(),
            m_strFileName: "NeutralA".to_string(),
            ..Default::default()
        };
        let bsp = CBsp {
            bb_min: [-500, -500, -500],
            bb_max: [500, 500, 500],
            ..Default::default()
        };
        let map = CMapData::OpenMap(fld, bsp);
        let mut sim = CMainThread::new(cfg, vec![map]);
        sim.m_CombatRng = CombatRng::new(777);
        sim
    }

    fn spawn_player(sim: &mut CMainThread, slot: u16, serial: u32, pos: [f32; 3]) {
        let p = &mut sim.players[usize::from(slot)];
        p.m_bLoad = true;
        p.m_bLive = true;
        p.m_bMapIn = true;
        p.m_byRaceCode = 0;
        p.m_dwAvatorSerial = serial;
        p.m_wszAvatorName = format!("Hero{slot}");
        p.m_byLevel = 45;
        p.m_dwHP = 50_000;
        p.m_dwMaxHP = 50_000;
        p.m_dwFP = 5_000;
        p.m_dwMaxFP = 5_000;
        p.m_dwSP = 5_000;
        p.m_dwMaxSP = 5_000;
        p.m_wMapIndex = 0;
        p.m_fCurPos = pos;
        p.m_fOldPos = pos;
        if let Some((_, _, flat)) = sim.maps[0].GetSectorIndex(pos[0], pos[2]) {
            sim.maps[0].insert_player_in_sector(flat, slot);
            sim.players[usize::from(slot)].m_curSectorFlat = Some(flat);
        }
    }

    #[test]
    fn monster_slab_prealloc_and_spawner_respawn_cycle() {
        let mut sim = make_monster_world(WireMode::Vanilla415);
        assert_eq!(sim.monsters.len(), MAX_MONSTER);
        assert_eq!(sim.active_monster_count(), 0);
        spawn_player(&mut sim, 0, 1001, [0.0, 0.0, 0.0]);

        sim.m_Spawners.push(MonsterSpawnerEntry {
            map_index: 0,
            monster_code: "00001".to_string(),
            monster_rec_index: 1,
            spawn_pos: [20.0, 0.0, 10.0],
            spawn_dummies: Vec::new(),
            spawn_cursor: 0,
            max_live: 1,
            current_live: 0,
            regen_ticks: 50,
            next_respawn_tick: 0,
            is_pit_boss: false,
        });

        let mut out = Vec::new();
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 1);
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 16))));

        let mon_slot = sim.active_monster_slots[0];
        out.clear();
        sim.despawn_monster(mon_slot, MONSTER_DESTROY_DIE, &mut out);
        assert_eq!(sim.active_monster_count(), 0);
        assert_eq!(sim.m_Spawners[0].current_live, 0);

        // Before regen_ticks elapses, should not respawn
        sim.tick_count = 30;
        out.clear();
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 0);

        // Once regen_ticks elapses, respawns cleanly
        sim.tick_count = 60;
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 1);
    }

    #[test]
    fn monster_aggro_ranking_and_ai_fsm_transitions() {
        let mut sim = make_monster_world(WireMode::Vanilla415);
        spawn_player(&mut sim, 0, 1001, [10.0, 0.0, 0.0]);
        spawn_player(&mut sim, 1, 1002, [15.0, 0.0, 0.0]);

        let mut out = Vec::new();
        let mon_slot = sim
            .spawn_monster(0, 1, [0.0, 0.0, 0.0], None, None, &mut out)
            .unwrap();
        sim.monsters[usize::from(mon_slot)].m_dwHP = 10_000;
        sim.monsters[usize::from(mon_slot)].m_dwMaxHP = 10_000;

        // Player 0 hits first, Player 1 hits harder -> aggro target switches to Player 1
        out.clear();
        sim.apply_monster_damage(mon_slot, 0, 100, &mut out);
        assert_eq!(sim.monsters[usize::from(mon_slot)].m_Target.map(|t| t.1), Some(0));
        assert_eq!(
            sim.monsters[usize::from(mon_slot)].m_aiState,
            MonsterAiState::Chase
        );

        out.clear();
        sim.apply_monster_damage(mon_slot, 1, 500, &mut out);
        assert_eq!(sim.monsters[usize::from(mon_slot)].m_Target.map(|t| t.1), Some(1));
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (11, 153))));

        // Tick transitions Chase -> Attack since target is within m_fAttExt (45.0)
        sim.tick_active_monsters(&mut out);
        assert_eq!(
            sim.monsters[usize::from(mon_slot)].m_aiState,
            MonsterAiState::Attack
        );

        // Move monster beyond leash distance -> transitions to Return
        sim.monsters[usize::from(mon_slot)].m_fCurPos = [400.0, 0.0, 0.0];
        sim.monsters[usize::from(mon_slot)].m_aiState = MonsterAiState::Chase;
        sim.tick_active_monsters(&mut out);
        assert_eq!(
            sim.monsters[usize::from(mon_slot)].m_aiState,
            MonsterAiState::Return
        );
    }

    #[test]
    fn player_vs_monster_combat_kill_exp_and_itembox_drop() {
        let mut sim = make_monster_world(WireMode::Vanilla415);
        spawn_player(&mut sim, 0, 2001, [0.0, 0.0, 0.0]);

        let mut out = Vec::new();
        let mon_slot = sim
            .spawn_monster(0, 1, [20.0, 0.0, 0.0], None, None, &mut out)
            .unwrap();
        sim.monsters[usize::from(mon_slot)].m_dwHP = 1;
        sim.monsters[usize::from(mon_slot)].m_Row.m_fExt = 1000.0;

        out.clear();
        let req = _attack_gen_request_clzo {
            byID: OBJ_ID_MONSTER,
            wIndex: mon_slot,
            byAttPart: 0,
            wBulletSerial: 0xFFFF,
            wEffBulletSerial: 0xFFFF,
        };
        for _ in 0..50 {
            sim.tick_count += 200;
            sim.pc_PlayAttack_Gen(0, &req, &mut out);
        }

        assert_eq!(sim.active_monster_count(), 0);
        assert!(
            sim.players[0].m_byLevel >= 2 || sim.players[0].m_dExp >= 250.0,
            "250 EXP kill must either level up player (lv={}) or retain >=250 EXP (exp={})",
            sim.players[0].m_byLevel,
            sim.players[0].m_dExp
        );
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (5, 7))));
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 24))));
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 20))));
        assert!(sim.m_ItemBoxes.iter().any(|b| b.m_bLive && b.m_dwOwnerSerial == 2001));
    }

    #[test]
    fn loot_roll_count_follows_native_rounding_and_zero_disables_the_row() {
        assert_eq!(monster_loot_roll_count(0, 1.0), 0);
        assert_eq!(monster_loot_roll_count(-1, 1.0), 0);
        assert_eq!(monster_loot_roll_count(1, 1.0), 1);
        assert_eq!(monster_loot_roll_count(50, 1.0), 50);
        assert_eq!(monster_loot_roll_count(1, 1.5), 2);
        assert_eq!(monster_loot_roll_count(1, 1.4), 1);
        assert_eq!(monster_loot_roll_count(1, 0.4), 0);
    }

    #[test]
    fn loot_rate_uses_the_native_level_gap_table() {
        let mut ini = MonsterSetIni::default();
        ini.m_iMonsterLootingRateUp[9] = 20;
        ini.m_iMonsterLootingRateDown[3] = 60;
        ini.m_iMonsterLootingRateDown[9] = 0;
        // -1 and 0 switch the adjustment off.
        assert_eq!(monster_loot_rate(5_000_000, 60, -1, &ini), 5_000_000);
        assert_eq!(monster_loot_rate(5_000_000, 60, 0, &ini), 5_000_000);
        // Gap 2 minus m_nUpLooting 2 = same level.
        assert_eq!(monster_loot_rate(5_000_000, 2, 2, &ini), 5_000_000);
        assert_eq!(monster_loot_rate(5_000_000, 40, 2, &ini), 1_000_000);
        assert_eq!(monster_loot_rate(5_000_000, -2, 2, &ini), 3_000_000);
        // A zero percentage still leaves one percent.
        assert_eq!(monster_loot_rate(5_000_000, -60, 2, &ini), 50_000);
    }

    /// Regression for the "every monster drops everything" playtest bug, on the real tables.
    #[test]
    fn live_rf_bin_loot_drops_match_native_expectation_if_present() {
        let Some(tables) = crate::test_support::live_tables() else {
            return;
        };
        let mut sim = make_monster_world(WireMode::Vanilla415).with_data_tables(Some(tables.clone()));
        spawn_player(&mut sim, 0, 1001, [0.0, 0.0, 0.0]);

        // Every fifth monster that has loot rows, each killed 100 times at the player's level.
        let mut seen = std::collections::BTreeSet::new();
        let codes: Vec<String> = (0..tables.m_tblItemLoot.record_count())
            .filter_map(|i| tables.decode_item_looting(i))
            .filter(|row| seen.insert(row.m_strCode.clone()))
            .map(|row| row.m_strCode)
            .step_by(5)
            .collect();
        assert!(codes.len() > 100);

        const KILLS: u32 = 100;
        let (mut expected, mut old_expected, mut dropped) = (0.0f64, 0.0f64, 0u64);
        let mut out = Vec::new();
        for code in &codes {
            for row in tables.find_all_item_looting_by_code(code) {
                let usable = row
                    .item_codes
                    .iter()
                    .filter(|c| {
                        tables.resolve_item_code(c).is_some_and(|(t, i)| {
                            t != TBL_CODE_UNIT_KEY
                                && !(tables.GetItemDurPoint(t, i) == 0
                                    && zs_data::m4_tables::IsOverLapItem(t))
                        })
                    })
                    .count() as f64
                    / row.item_codes.len() as f64;
                let found = 1.0 - (1.0 - usable).powi(10);
                let chance = (f64::from(row.m_nLootRate as u32) / f64::from(0x7FFF_7FFFu32)).min(1.0);
                expected += f64::from(row.m_nOperationCount) * chance * found;
                old_expected += f64::from(row.m_nOperationCount.clamp(1, 5))
                    * (f64::from(row.m_nLootRate.clamp(0, 10_000)) / 10_000.0)
                    * found;
            }
            sim.monsters[0].m_nUpLooting = -1;
            for _ in 0..KILLS {
                sim.spawn_monster_loot_boxes(0, 1, code, 0, [0.0; 3], 0, 1001, &mut out);
                dropped += sim.m_ItemBoxes.iter_mut().fold(0, |n, b| {
                    let live = u64::from(b.m_bLive);
                    if b.m_bLive {
                        assert_eq!(b.m_byCreateCode, 0);
                        assert!(b.m_fCurPos[0].abs() <= 5.0 && b.m_fCurPos[2].abs() <= 5.0);
                        b.m_bLive = false;
                    }
                    n + live
                });
                out.clear();
            }
        }
        let expected = expected * f64::from(KILLS);
        let old_expected = old_expected * f64::from(KILLS);
        let ratio = dropped as f64 / expected;
        println!(
            "monsters={} native={:.3}/kill measured={:.3}/kill before_fix={:.3}/kill",
            codes.len(),
            expected / f64::from(KILLS) / codes.len() as f64,
            dropped as f64 / f64::from(KILLS) / codes.len() as f64,
            old_expected / f64::from(KILLS) / codes.len() as f64,
        );
        assert!((0.95..1.05).contains(&ratio), "dropped {dropped}, native expects {expected:.0}");
    }

    #[test]
    fn monster_speed_is_fifteen_units_per_second_per_speed_point_at_any_tick_rate() {
        for tick_ms in [50, 100] {
            let mut sim = make_monster_world(WireMode::Vanilla415);
            sim.cfg.tick_interval_ms = tick_ms;
            let mut out = Vec::new();
            let mon = sim
                .spawn_monster(0, 1, [0.0; 3], None, None, &mut out)
                .unwrap();
            for tick in 0..1000 / tick_ms {
                sim.move_monster_toward(mon, [400.0, 0.0, 0.0], 4.0, tick, &mut out);
            }
            let m = &sim.monsters[usize::from(mon)];
            assert!((m.m_fCurPos[0] - 60.0).abs() < 0.01, "{:?}", m.m_fCurPos);
            assert!(m.m_fOldPos[0] < m.m_fCurPos[0]);
        }
    }

    #[test]
    fn monster_attack_player_vanilla_and_stat_uncap32() {
        for mode in [WireMode::Vanilla415, WireMode::StatUncap32] {
            let mut sim = make_monster_world(mode);
            spawn_player(&mut sim, 0, 3001, [10.0, 0.0, 0.0]);

            let mut out = Vec::new();
            let mon_slot = sim
                .spawn_monster(0, 1, [0.0, 0.0, 0.0], None, None, &mut out)
                .unwrap();
            let m = &mut sim.monsters[usize::from(mon_slot)];
            m.m_nGenAF = [500; 2];
            m.m_aggro.SetAggro((0, 0, 3001), 100, 1.0, 0);
            m.m_aiState = MonsterAiState::Attack;

            out.clear();
            let hp_before = sim.players[0].m_dwHP;
            sim.tick_active_monsters(&mut out);

            assert!(sim.players[0].m_dwHP < hp_before);
            let atk_frame = out
                .iter()
                .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (5, 7)))
                .expect("monster [5, 7] attack frame expected");
            assert_eq!(atk_frame.payload[0], OBJ_ID_MONSTER);
        }
    }

    #[test]
    fn pit_boss_schedule_spawn_despawn_and_kill_announcements() {
        let mut sim = make_monster_world(WireMode::Vanilla415);
        spawn_player(&mut sim, 0, 4001, [0.0, 0.0, 0.0]);

        sim.register_boss_schedule(CBossScheduleEntry {
            map_index: 0,
            monster_rec_index: 99,
            boss_name: "Belphegor".to_string(),
            spawn_pos: [30.0, 0.0, 0.0],
            interval_ticks: 1000,
            next_spawn_tick: 10,
            max_lifetime_ticks: Some(200),
            active_monster_slot: None,
            despawn_at_tick: None,
        });

        sim.tick_count = 10;
        let mut out = Vec::new();
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 1);
        let boss_slot = sim.m_BossSchedule[0].active_monster_slot.unwrap();
        sim.monsters[usize::from(boss_slot)].m_nMobGrade = 3;
        sim.monsters[usize::from(boss_slot)].m_strName = "Belphegor".to_string();

        // Advance past max_lifetime_ticks -> Pit Boss despawns with [2, 14] notice
        sim.tick_count = 215;
        out.clear();
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 0);
        assert!(sim.m_BossSchedule[0].active_monster_slot.is_none());
        assert!(out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (2, 14))));
    }

    #[test]
    fn monster_and_npc_sector_transition_aoi_diff_and_multi_dummy_wakeup() {
        let mut sim = make_monster_world(WireMode::Vanilla415);
        // Set AOI radius = 1 sector (100 RF units) so moving from x=-400 to x=300 crosses in/out.
        sim.maps[0].m_pMapSet.m_nRadius = 1;
        spawn_player(&mut sim, 0, 5001, [-400.0, 0.0, 0.0]);
        sim.users[0].m_bActive = true;

        // Spawner with 2 distinct `*dm` dummies and max_live=2 -> initial wake-up burst fills both
        // across both dummy positions instead of stacking on dummy[0].
        sim.m_Spawners.push(MonsterSpawnerEntry {
            map_index: 0,
            monster_code: "00001".to_string(),
            monster_rec_index: 1,
            spawn_pos: [300.0, 0.0, 0.0],
            spawn_dummies: vec![[300.0, 0.0, 0.0], [340.0, 0.0, 20.0]],
            spawn_cursor: 0,
            max_live: 2,
            current_live: 0,
            regen_ticks: 100,
            next_respawn_tick: 0,
            is_pit_boss: false,
        });

        // Add a CMerchant NPC at [310.0, 0.0, 0.0] (out of AOI while player is at -400.0).
        sim.m_Npcs.push(crate::store_and_trunk::CMerchant {
            m_wSlotIndex: 0,
            m_dwSerial: crate::store_and_trunk::NPC_SERIAL_BASE,
            m_wRecIndex: 7,
            m_dwStoreIndex: 1,
            m_wMapIndex: 0,
            m_fCurPos: [310.0, 0.0, 0.0],
            m_strNpcCode: "03000".to_string(),
            m_bLive: true,
        });

        let mut out = Vec::new();
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 2);
        assert!(sim.m_woken_maps[0]);
        let m0 = sim.monsters[usize::from(sim.active_monster_slots[0])].m_fCurPos;
        let m1 = sim.monsters[usize::from(sim.active_monster_slots[1])].m_fCurPos;
        assert_ne!(m0, m1, "spawner must distribute monsters across block dummies");
        // Player at x=-400 did NOT receive [3, 16] because monsters spawned at x=300..340.
        assert!(!out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 16))));

        // Stream AOI diff as player moves into sector of x=300 -> receives [4, 11] monsters and [4, 12] NPC.
        let old_sec = sim.maps[0].GetSectorIndex(-400.0, 0.0).map(|(x, y, _)| (x, y));
        let (new_sx, new_sy, _) = sim.maps[0].GetSectorIndex(300.0, 0.0).unwrap();
        out.clear();
        sim.stream_monster_aoi_diff_for_player(0, 0, old_sec, (new_sx, new_sy), &mut out);
        sim.stream_npc_aoi_diff_for_player(0, 0, old_sec, (new_sx, new_sy), &mut out);
        let mon_enter_count = out
            .iter()
            .filter(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (4, 11)))
            .count();
        let npc_enter_count = out
            .iter()
            .filter(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (4, 12)))
            .count();
        assert_eq!(mon_enter_count, 2);
        assert_eq!(npc_enter_count, 1);

        // Stream AOI diff as player leaves back to x=-400 -> receives [3, 24] monsters and [3, 25] NPC.
        let (back_sx, back_sy, _) = sim.maps[0].GetSectorIndex(-400.0, 0.0).unwrap();
        out.clear();
        sim.stream_monster_aoi_diff_for_player(0, 0, Some((new_sx, new_sy)), (back_sx, back_sy), &mut out);
        sim.stream_npc_aoi_diff_for_player(0, 0, Some((new_sx, new_sy)), (back_sx, back_sy), &mut out);
        let mon_exit_count = out
            .iter()
            .filter(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 24)))
            .count();
        let npc_exit_count = out
            .iter()
            .filter(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 25)))
            .count();
        assert_eq!(mon_exit_count, 2);
        assert_eq!(npc_exit_count, 1);

        // Verify newly wired [4, 32], [13, 25], and [13, 28] dispatch cleanly in ClientLineAnalysis.
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();
        out.clear();
        let f_move_info = zs_protocol::frame::RfFrame::new(4, 32, bytes::Bytes::from_static(&[0, 0, 0, 0]));
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_move_info, &mut out, &mut auth_out, &mut dqs_out);

        let f_win = zs_protocol::chat_wire::_alter_window_info_request_clzo {
            dwSkill: [11, 22],
            dwForce: [33, 44],
            dwCharacter: [55, 66],
            dwAnimus: [77, 88],
            dwInven: 99,
            dwInvenBag: [1, 2, 3, 4, 5],
        }
        .encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_win, &mut out, &mut auth_out, &mut dqs_out);
        assert_eq!(sim.players[0].m_WindowInfo[0], 11);
        assert_eq!(sim.players[0].m_WindowInfo[8], 99);
        assert_eq!(sim.players[0].m_WindowInfo[13], 5);

        let f_rel = zs_protocol::chat_wire::_release_target_object_request_clzo { sDum: 0 }.encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_rel, &mut out, &mut auth_out, &mut dqs_out);
        assert!(out.is_empty());
    }

    #[test]
    fn map_wakeup_mon_block_pit_boss_emits_zero_announcements() {
        let mut sim = make_monster_world(WireMode::Vanilla415);
        spawn_player(&mut sim, 0, 6001, [0.0, 0.0, 0.0]);
        sim.users[0].m_bActive = true;

        // 1. Static `_mon_block` Pit Boss spawner waking up on map entry must NOT emit [2, 14] spam.
        sim.m_Spawners.push(MonsterSpawnerEntry {
            map_index: 0,
            monster_code: "pb_wakeup".to_string(),
            monster_rec_index: 77,
            spawn_pos: [25.0, 0.0, 0.0],
            spawn_dummies: Vec::new(),
            spawn_cursor: 0,
            max_live: 1,
            current_live: 0,
            regen_ticks: 500,
            next_respawn_tick: 0,
            is_pit_boss: true,
        });

        let mut out = Vec::new();
        sim.tick_spawners_and_bosses(&mut out);
        assert_eq!(sim.active_monster_count(), 1);
        let wakeup_slot = sim.active_monster_slots[0];
        assert!(sim.monsters[usize::from(wakeup_slot)].is_pit_boss());
        let wakeup_notices = out
            .iter()
            .filter(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (2, 14)))
            .count();
        assert_eq!(
            wakeup_notices, 0,
            "P0-3: _mon_block Pit Boss wake-up must emit 0 [2, 14] login announcements"
        );

        // 2. True scheduled `CBossSchedule` Pit Boss spawn MUST emit exactly 1 [2, 14] announcement.
        sim.register_boss_schedule(CBossScheduleEntry {
            map_index: 0,
            monster_rec_index: 88,
            boss_name: "Rockjaw".to_string(),
            spawn_pos: [40.0, 0.0, 0.0],
            interval_ticks: 1000,
            next_spawn_tick: 15,
            max_lifetime_ticks: Some(200),
            active_monster_slot: None,
            despawn_at_tick: None,
        });
        sim.tick_count = 15;
        out.clear();
        sim.tick_spawners_and_bosses(&mut out);
        let sched_notices = out
            .iter()
            .filter(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (2, 14)))
            .count();
        assert_eq!(
            sched_notices, 1,
            "P0-3: scheduled CBossSchedule Pit Boss spawn must emit 1 [2, 14] announcement"
        );
    }
}
