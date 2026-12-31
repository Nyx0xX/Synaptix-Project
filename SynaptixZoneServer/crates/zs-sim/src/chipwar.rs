//! The war for the holy stones: `CHolyStoneSystem`, `CHolyStone`, `CHolyKeeper`, the war quest, the
//! tickets and the war effects. Line numbers point into the AoP 4.15 server source.
//!
//! Three wars per day start at the hours of `schedule.dat` (`AlterSchedule`, `.c:265046`), one hour
//! after an announcement. The race whose player breaks a foreign stone gets the mine: first alone
//! with the keeper asleep, then with the keeper open to attack, then as the only race that may dig,
//! until the keeper goes wild at the end.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::HashMap;

use zs_data::holy_tables::HolyTables;
use zs_data::native_rows::MonsterCombatRow;
use zs_db::PersistedHoly;
use zs_protocol::atmosphere_wire::{
    WAR_PHASE_AFTERMATH, WAR_PHASE_CLIMAX, WAR_PHASE_NONE, WAR_PHASE_OMEN, WAR_PHASE_WAR,
};
use zs_protocol::chipwar_wire::{
    _attack_keeper_inform_zocl, _create_holy_master_zocl, _holystone_alter_oper_circle_inform_zocl,
    _keeper_create_zocl, _keeper_destroy_zocl, _keeper_enter_inform_zocl, _keeper_fixpositon_zocl,
    _notice_end_quest_inform_zocl, _stone_destroy_zocl,
    _stone_enter_inform_zocl, _stone_exit_inform_zocl, _stone_fixpositon_zocl,
    destroyer_arrived_inform, hsk_quest_act_cum, hsk_quest_result, keeper_chaos_inform,
    keeper_wait_inform, mine_kept_inform, next_war_inform, race_battle_point_inform, race_buff_released,
    race_buff_set, race_buff_start, recv_hsk_quest_inform, stone_fell_inform, stone_hp_inform,
    stone_map_move_inform, stone_wait_inform, war_started_inform, OBJ_ID_KEEPER,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::item_wire::_CHRID;
use zs_protocol::world_special_wire::_move_to_own_stonemap_result_zocl;
use zs_protocol::MAX_PLAYER;

use crate::attack::{AttackParam, HitRule, Splash};
use crate::battle::{CounterRule, Unit, OBJ_ID_PLAYER};
use crate::clock::LocalTime;
use crate::effect_param::{cont_params_at_level, state, ContParam};
use crate::inventory::_STORAGE_LIST_db_con;
use crate::personal_automine::OBJ_ID_AUTOMINE;
use crate::{current_unix_u32, CMainThread, CPlayer, ClientGateCommand};

/// No race, no scene owner.
pub const NO_RACE: u8 = 0xFF;
/// `m_byHSKQuestCode` without a quest.
pub const NO_WAR_QUEST: u8 = 100;
/// Level from which the war concerns a player.
const WAR_LEVEL: u8 = 25;
const NOTICE_MS: u64 = 3_600_000;
const STONE_HEAL: u32 = 1_000;
const STONE_HEAL_MS: u64 = 3_000;
/// Codes of the item boxes of a stone and of the keeper.
pub const BOX_OF_STONE: u8 = 4;
pub const BOX_OF_KEEPER: u8 = 6;
/// After this many keepers in a row the ore that was carried over is gone (`.c:268278`).
const MAX_ORE_TRANSFERS: u8 = 10;
const RACE_WAR_CASH: u8 = 2;
/// The keeper is created this far away while it can be attacked (`.c:138786`).
const FIRST_KEEPER_SHIFT: f32 = 300.0;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, PartialOrd, Ord)]
#[repr(u8)]
pub enum HolyScene {
    #[default]
    Peace = 0,
    Battle = 1,
    /// The stones are off; the one who broke a stone runs to the mine.
    Wait = 2,
    KeeperOpen = 3,
    KeeperGuards = 4,
    KeeperDead = 5,
    KeeperWild = 6,
}

impl HolyScene {
    pub(crate) fn from_code(code: u8) -> Self {
        match code {
            1 => Self::Battle,
            2 => Self::Wait,
            3 => Self::KeeperOpen,
            4 => Self::KeeperGuards,
            5 => Self::KeeperDead,
            6 => Self::KeeperWild,
            _ => Self::Peace,
        }
    }

    /// The table at `.c:25969`: which check time ends the scene, and the next one.
    fn next(self) -> Option<(usize, Self)> {
        Some(match self {
            Self::Peace => return None,
            Self::Battle => (1, Self::Wait),
            Self::Wait => (2, Self::KeeperOpen),
            Self::KeeperOpen => (3, Self::KeeperGuards),
            Self::KeeperGuards | Self::KeeperDead => (5, Self::KeeperWild),
            Self::KeeperWild => (6, Self::Peace),
        })
    }
}

/// `m_eDestroyerState`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(u8)]
pub enum Runner {
    Failed = 0,
    Arrived = 1,
    OnTheWay = 2,
    #[default]
    None = 3,
}

/// The start of a war: day, hour and number. A ticket is worth something only during its war.
pub type WarKey = (i32, u8, u8);

/// What one player has to do with the war.
#[derive(Debug, Clone, PartialEq)]
pub struct PlayerWar {
    /// 0 or 1; [`NO_WAR_QUEST`] without one.
    pub m_byHSKQuestCode: u8,
    pub m_nHSKPvpPoint: i32,
    pub m_wKillPoint: u16,
    /// 1: the move to the stones is on offer, 2: it was used.
    pub m_byStoneMapMoveInfo: u8,
    /// Won by picking up the war item.
    pub m_MentalTicket: Option<WarKey>,
    /// Won with the war; needed for mining.
    pub m_MiningTicket: Option<WarKey>,
    /// PvP points gained or lost in the mine during the battle.
    pub m_dPvpPointLeak: f64,
    pub m_Buff: Option<RaceBuff>,
    /// War whose effect the player ended with a potion (`m_dwRaceBuffClearKey`).
    pub m_BuffCleared: Option<WarKey>,
}

impl Default for PlayerWar {
    fn default() -> Self {
        Self {
            m_byHSKQuestCode: NO_WAR_QUEST,
            m_nHSKPvpPoint: 0,
            m_wKillPoint: 0,
            m_byStoneMapMoveInfo: 0,
            m_MentalTicket: None,
            m_MiningTicket: None,
            m_dPvpPointLeak: 0.0,
            m_Buff: None,
            m_BuffCleared: None,
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct RaceBuff {
    pub index: u16,
    pub level: u8,
    pub params: Vec<ContParam>,
}

/// `CRaceBuffHolyQuestResultInfo`: won, failed and lost race of this war and the last one.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RaceResult {
    pub shown: bool,
    pub now: [u8; 3],
    pub last: [u8; 3],
    pub streak: [u8; 3],
}

impl Default for RaceResult {
    fn default() -> Self {
        Self { shown: false, now: [NO_RACE; 3], last: [NO_RACE; 3], streak: [0; 3] }
    }
}

#[derive(Debug, Clone)]
pub struct CHolyStone {
    pub m_byRaceCode: u8,
    pub m_wIndex: u16,
    pub m_wRecIndex: u16,
    pub m_dwObjSerial: u32,
    pub m_bLive: bool,
    pub m_Row: MonsterCombatRow,
    pub m_strCode: String,
    /// The war is on.
    pub m_bOper: bool,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_fCurPos: [f32; 3],
    told_hp: u32,
}

impl CHolyStone {
    fn new(race: u8) -> Self {
        Self {
            m_byRaceCode: race,
            m_wIndex: u16::from(race),
            m_wRecIndex: 0,
            m_dwObjSerial: 0x7000_0001 + u32::from(race),
            m_bLive: false,
            m_Row: MonsterCombatRow::default(),
            m_strCode: String::new(),
            m_bOper: false,
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_fCurPos: [0.0; 3],
            told_hp: 0,
        }
    }

    /// `CalcCurHPRate`: in 1/10,000.
    pub fn hp_rate(&self) -> u16 {
        hp_rate(self.m_dwHP, self.m_dwMaxHP)
    }
}

fn hp_rate(hp: u32, max: u32) -> u16 {
    (u64::from(hp) * 10_000 / u64::from(max.max(1))).min(10_000) as u16
}

#[derive(Debug, Clone)]
pub struct CHolyKeeper {
    pub m_wIndex: u16,
    pub m_wRecIndex: u16,
    pub m_dwObjSerial: u32,
    pub m_bLive: bool,
    pub m_Row: MonsterCombatRow,
    pub m_strCode: String,
    pub m_bChaos: bool,
    pub m_bDamageAble: bool,
    pub m_byMasterRace: u8,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_fCurPos: [f32; 3],
    /// Where it stands, and the line of the area it guards in the map script.
    home: [f32; 3],
    area: Option<usize>,
    /// Half of the longer side of the area: the reach of the attack.
    reach: f32,
    next_attack_ms: u64,
}

impl Default for CHolyKeeper {
    fn default() -> Self {
        Self {
            m_wIndex: 0,
            m_wRecIndex: 0,
            m_dwObjSerial: 0x7100_0000,
            m_bLive: false,
            m_Row: MonsterCombatRow::default(),
            m_strCode: String::new(),
            m_bChaos: false,
            m_bDamageAble: false,
            m_byMasterRace: NO_RACE,
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_fCurPos: [0.0; 3],
            home: [0.0; 3],
            area: None,
            reach: 0.0,
            next_attack_ms: 0,
        }
    }
}

/// Items that a stone or the keeper throws out bit by bit.
#[derive(Debug, Clone)]
struct DropJob {
    code: u8,
    from: [f32; 3],
    range: u32,
    /// Nothing falls closer than this.
    free: f32,
    at_once: usize,
    delay_ms: u64,
    next_ms: u64,
    items: Vec<_STORAGE_LIST_db_con>,
}

#[derive(Debug, Clone)]
pub struct CHolyStoneSystem {
    pub m_wMapIndex: u16,
    pub m_Scene: HolyScene,
    /// Number of the war of the day, 1 to 3.
    pub m_byNumOfTime: u8,
    /// `m_dwCheckTime`: when the parts of the war begin or end.
    check: [u64; 7],
    /// `m_dwTerm`: the quiet part and the part that depends on the winner's own stone.
    term: [u64; 2],
    pub m_WarKey: WarKey,
    pub m_u64WarSequence: u64,
    pub m_byMasterRace: u8,
    pub m_byDestroyStoneRace: u8,
    /// Race that killed the keeper.
    pub m_byKeeperDestroyRace: u8,
    /// 0 is nobody.
    pub m_dwDestroyerSerial: u32,
    pub m_wszDestroyerName: String,
    /// The members share the strength of the one who broke the stone; 0 is no guild.
    pub m_dwDestroyerGuild: u32,
    pub m_Runner: Runner,
    /// `m_bScheduleCodePre` and the time of the next war.
    pub m_bSchedulePre: bool,
    next_start_ms: u64,
    pub m_Result: RaceResult,
    pub m_Stones: [CHolyStone; 3],
    pub m_Keeper: CHolyKeeper,
    start_stone_hp: u32,
    stone_hp_buffer: [u32; 3],
    online: (u64, u64),
    next_online_ms: u64,
    next_heal_ms: u64,
    /// Minute of the last look at the schedule.
    last_minute: Option<u32>,
    drops: Vec<DropJob>,
    /// Quest of players who left during the battle, and who already used the move.
    left_quests: HashMap<u32, (u8, i32, u16)>,
    left_moves: HashMap<u32, u8>,
}

impl Default for CHolyStoneSystem {
    fn default() -> Self {
        Self {
            m_wMapIndex: u16::MAX,
            m_Scene: HolyScene::Peace,
            m_byNumOfTime: 1,
            check: [0; 7],
            term: [0; 2],
            m_WarKey: (0, 0, 0),
            m_u64WarSequence: 0,
            m_byMasterRace: NO_RACE,
            m_byDestroyStoneRace: NO_RACE,
            m_byKeeperDestroyRace: NO_RACE,
            m_dwDestroyerSerial: 0,
            m_wszDestroyerName: String::new(),
            m_dwDestroyerGuild: 0,
            m_Runner: Runner::None,
            m_bSchedulePre: false,
            next_start_ms: 0,
            m_Result: RaceResult::default(),
            m_Stones: [0, 1, 2].map(CHolyStone::new),
            m_Keeper: CHolyKeeper::default(),
            start_stone_hp: 0,
            stone_hp_buffer: [0; 3],
            online: (0, 0),
            next_online_ms: 0,
            next_heal_ms: 0,
            last_minute: None,
            drops: Vec::new(),
            left_quests: HashMap::new(),
            left_moves: HashMap::new(),
        }
    }
}

impl CHolyStoneSystem {
    pub fn atmosphere_phase(&self) -> u8 {
        match self.m_Scene {
            HolyScene::Peace if self.m_bSchedulePre => WAR_PHASE_OMEN,
            HolyScene::Peace => WAR_PHASE_NONE,
            HolyScene::Battle => WAR_PHASE_WAR,
            HolyScene::Wait | HolyScene::KeeperOpen => WAR_PHASE_CLIMAX,
            _ => WAR_PHASE_AFTERMATH,
        }
    }

    /// How much of the present scene is over, 0 to 1.
    pub fn scene_progress(&self, now_ms: u64) -> f32 {
        let (start, end) = match self.m_Scene.next() {
            Some((end, _)) => (self.scene_start(), self.check[end]),
            None if self.m_bSchedulePre => {
                (self.next_start_ms.saturating_sub(NOTICE_MS), self.next_start_ms)
            }
            None => return 0.0,
        };
        let total = end.saturating_sub(start).max(1) as f32;
        (now_ms.saturating_sub(start) as f32 / total).clamp(0.0, 1.0)
    }

    fn scene_start(&self) -> u64 {
        self.check[usize::from((self.m_Scene as u8).saturating_sub(1))]
    }

    pub fn winner_faction_i8(&self) -> i8 {
        if self.m_byMasterRace <= 2 { self.m_byMasterRace as i8 } else { -1 }
    }

    pub fn has_master(&self) -> bool {
        self.m_byMasterRace <= 2
    }

    /// Native: `SetScene` (`.c:265233`) without the handlers. `pass` is the time already spent.
    fn set_times(&mut self, scene: HolyScene, now: u64, t: &[u32; 7]) {
        let t = t.map(u64::from);
        let c = &mut self.check;
        let total = t[4] + t[6] + t[3] + t[5];
        let quiet = |spent: u64| t[5].saturating_sub(t[2] + t[0] + spent);
        match scene {
            HolyScene::Peace => {}
            HolyScene::Battle => {
                self.term = [quiet(t[1]), t[3]];
                c[0] = now;
                c[1] = now + t[1];
                c[2] = c[1] + t[0];
                c[3] = c[2] + t[2];
                c[5] = c[3] + self.term[0] + self.term[1];
                c[6] = now + total;
            }
            HolyScene::Wait => {
                c[1] = now;
                c[2] = now + t[0];
                if self.m_byMasterRace > 2 {
                    c[3] = c[2];
                    c[5] = c[3];
                    self.term[0] = quiet(now.saturating_sub(c[0]));
                } else {
                    c[3] = c[2] + t[2];
                    c[5] = c[3] + self.term[0] + self.term[1];
                }
                c[6] = c[0] + total;
            }
            HolyScene::KeeperOpen => {
                c[2] = now;
                if self.m_byMasterRace > 2 {
                    c[3] = now;
                    c[5] = now;
                } else {
                    c[3] = now + t[2];
                    c[5] = c[3] + self.term[0] + self.term[1];
                }
            }
            HolyScene::KeeperGuards => {
                c[3] = now;
                c[5] = now;
                if self.m_byMasterRace <= 2 {
                    c[5] += self.term[0] + self.term[1];
                }
            }
            HolyScene::KeeperDead => {
                c[4] = now;
                c[5] = c[6].saturating_sub(t[4]);
            }
            HolyScene::KeeperWild => c[5] = now,
        }
    }

    /// `byHolyMasterState` of `[3, 4]`: the master race, 100 nobody, 0xFF while a war runs
    /// (`.c:103424`).
    pub(crate) fn holy_master_state(&self) -> u8 {
        match self.m_byMasterRace {
            race @ 0..=2 => race,
            _ if self.m_Scene == HolyScene::Battle => 0xFF,
            _ => 100,
        }
    }

    /// Native: `SetResultSubProcSetRace` (`.c:416013`): `winner` broke the stone of `loser`.
    fn set_result(&mut self, winner: u8, loser: u8, longest: u8) {
        let r = &mut self.m_Result;
        if winner > 2 || loser > 2 || winner == loser {
            r.now = [NO_RACE; 3];
            return;
        }
        r.now = [winner, 3 - winner - loser, loser];
        for i in 0..3 {
            r.streak[i] = if r.now[i] == r.last[i] { (r.streak[i] + 1).min(longest) } else { 0 };
        }
    }
}

impl CPlayer {
    fn war_act(&self) -> RfFrame {
        let w = &self.m_War;
        hsk_quest_act_cum(w.m_nHSKPvpPoint, w.m_wKillPoint, u8::from(w.m_MentalTicket.is_some()))
    }
}

/// Seconds as the signed 16-bit field of the packets.
fn sec(ms: i64) -> i16 {
    (ms / 1000).clamp(i64::from(i16::MIN), i64::from(i16::MAX)) as i16
}

fn left(until: u64, now: u64) -> i64 {
    until as i64 - now as i64
}

impl CMainThread {
    /// The clock of the war starts ten days in, so that a war loaded from the database can have begun
    /// before this server did.
    pub(crate) fn war_ms(&self) -> u64 {
        self.now_ms() + 864_000_000
    }

    fn holy_send(slot: u16, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(Self::frame_for_slot(slot, frame));
    }

    pub(crate) fn broadcast_all_online(&self, frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        let mut all = zs_world::PlayerBitset::EMPTY;
        for slot in 0..MAX_PLAYER as u16 {
            if self.players[usize::from(slot)].m_bMapIn {
                all.insert(slot);
            }
        }
        if all.count() > 0 {
            out.push(ClientGateCommand::CircleReport { recipients: all, except_slot: None, frame });
        }
    }

    fn holy_circle(&self, pos: [f32; 3], frame: RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.extend(self.circle_report_for_map_pos(self.m_HolySys.m_wMapIndex, 0, pos, None, frame));
    }

    fn holy_tables(&self) -> std::sync::Arc<HolyTables> {
        self.data_tables.as_ref().map(|t| t.holy.clone()).unwrap_or_default()
    }

    /// Players in the world.
    fn war_slots(&self) -> Vec<u16> {
        let live = self.players.iter().filter(|p| p.m_bLoad && p.m_bMapIn);
        live.map(|p| p.m_wSlotIndex).collect()
    }

    /// Finds the mine, the stones and the keeper (`LoadIni`, `.c:268525`). The stones always stand
    /// there; only the war makes them vulnerable.
    pub(crate) fn init_holy_system(&mut self) {
        let Some(tables) = self.data_tables.clone() else { return };
        let holy = &tables.holy;
        let Some(map_index) = self
            .maps
            .iter()
            .position(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(&holy.keeper_map))
        else {
            return;
        };
        let map = &self.maps[map_index];
        let sys = &mut self.m_HolySys;
        sys.m_wMapIndex = map_index as u16;
        let place = |name: &str| {
            let i = map.m_Dummy.mDummy.iter().position(|d| {
                d.mName.trim_start_matches('*').eq_ignore_ascii_case(name)
            })?;
            let d = &map.m_Dummy.mDummy[i];
            let middle = std::array::from_fn(|k| (d.mBBmin[k] + d.mBBmax[k]) / 2.0);
            Some((i, map.m_Dummy.GetWorldFromLocal(i, middle)?))
        };
        for cfg in &holy.stones {
            let Some(stone) = sys.m_Stones.get_mut(usize::from(cfg.race)) else { continue };
            let row = tables.monster_combat_row_by_code(&cfg.monster);
            let (Some((_, pos)), Some(row)) = (place(&cfg.dummy), row) else {
                tracing::warn!(dummy = cfg.dummy, monster = cfg.monster, "holy stone not found");
                continue;
            };
            stone.m_wRecIndex = tables.monster_index(&cfg.monster).unwrap_or(0);
            stone.m_strCode = cfg.monster.clone();
            stone.m_fCurPos = pos;
            stone.m_Row = row;
            stone.m_bLive = true;
        }
        let keeper = &mut sys.m_Keeper;
        if let (Some((_, home)), Some(row)) =
            (place(&holy.keeper_place), tables.monster_combat_row_by_code(&holy.keeper_monster))
        {
            keeper.home = home;
            keeper.m_wRecIndex = tables.monster_index(&holy.keeper_monster).unwrap_or(0);
            keeper.m_strCode = holy.keeper_monster.clone();
            keeper.m_Row = row;
        }
        if let Some((line, _)) = place(&holy.keeper_area) {
            // The world box of the area, as the original measures it.
            let d = &map.m_Dummy.mDummy[line];
            let (mut min, mut max) = ([f32::MAX; 2], [f32::MIN; 2]);
            for corner in 0..8u8 {
                let at = |k: usize| if corner >> k & 1 == 0 { d.mBBmin[k] } else { d.mBBmax[k] };
                if let Some(w) = map.m_Dummy.GetWorldFromLocal(line, [at(0), at(1), at(2)]) {
                    for (i, k) in [0, 2].into_iter().enumerate() {
                        min[i] = min[i].min(w[k]);
                        max[i] = max[i].max(w[k]);
                    }
                }
            }
            keeper.area = Some(line);
            keeper.reach = (max[0] - min[0]).max(max[1] - min[1]) / 2.0;
        }
        self.reset_stone_hp(1);
    }

    /// Native: `CreateHolyStone` (`.c:266027`): more players make stronger stones.
    fn reset_stone_hp(&mut self, war: u8) {
        let holy = self.holy_tables();
        let sys = &mut self.m_HolySys;
        let average = sys.online.0 as f32 / sys.online.1.max(1) as f32;
        let times = holy.stone_hp_times[usize::from(war.saturating_sub(1)).min(2)];
        let rate = (average / 1500.0).clamp(0.5, 2.0) * times;
        for s in &mut sys.m_Stones {
            s.m_dwMaxHP = (s.m_Row.m_fMaxHP * rate).max(1.0) as u32;
            s.m_dwHP = s.m_dwMaxHP;
        }
        sys.start_stone_hp = sys.m_Stones[0].m_dwHP;
        sys.online = (0, 0);
    }

    fn set_stones_on(&mut self, on: bool, out: &mut Vec<ClientGateCommand>) {
        for i in 0..3 {
            let s = &mut self.m_HolySys.m_Stones[i];
            if s.m_bLive {
                s.m_bOper = on;
                let inform = _holystone_alter_oper_circle_inform_zocl {
                    dwSerial: s.m_dwObjSerial,
                    bOper: on,
                    wCurHPRate: s.hp_rate(),
                };
                let pos = s.m_fCurPos;
                self.holy_circle(pos, inform.encode(), out);
            }
        }
    }

    // ---------------------------------------------------------------- time

    /// `AlterSchedule` code 0: the war starts in one hour (`.c:265046`).
    pub(crate) fn announce_war(&mut self, out: &mut Vec<ClientGateCommand>) {
        self.m_HolySys.m_bSchedulePre = true;
        self.m_HolySys.left_moves.clear();
        self.m_HolySys.next_start_ms = self.war_ms() + NOTICE_MS;
        for slot in self.war_slots() {
            let p = &mut self.players[usize::from(slot)];
            p.m_War.m_byStoneMapMoveInfo = u8::from(p.m_byLevel >= WAR_LEVEL);
            if p.m_byLevel >= WAR_LEVEL {
                Self::holy_send(slot, next_war_inform((NOTICE_MS / 1000) as u16, 1), out);
            }
        }
        self.broadcast_chipwar_phase_sync(out);
    }

    /// `AlterSchedule` code 1: the war begins. The race that held the mine starts with the hit
    /// points its stone had left plus a fifth of the full ones.
    pub fn start_war(&mut self, number: u8, out: &mut Vec<ClientGateCommand>) {
        let sys = &mut self.m_HolySys;
        let (master, backup) = (usize::from(sys.m_byMasterRace), sys.stone_hp_buffer);
        sys.m_bSchedulePre = false;
        sys.m_byNumOfTime = number.clamp(1, 24);
        let now = LocalTime::at(current_unix_u32());
        sys.m_WarKey = (now.day_number, now.hour, number);
        sys.m_u64WarSequence += 1;
        self.set_scene(HolyScene::Battle, out);
        let sys = &mut self.m_HolySys;
        if let Some(stone) = sys.m_Stones.get_mut(master) {
            let hp = u64::from(backup[master]) + u64::from(sys.start_stone_hp) / 5;
            stone.m_dwHP = hp.min(u64::from(stone.m_dwMaxHP)) as u32;
        }
    }

    /// Native: `SetScene` (`.c:265233`) with the handler of the new scene.
    pub(crate) fn set_scene(&mut self, scene: HolyScene, out: &mut Vec<ClientGateCommand>) {
        let holy = self.holy_tables();
        let terms = holy.terms_of(self.m_HolySys.m_byNumOfTime);
        let now = self.war_ms();
        // The battle forgets the old master before the times are set.
        if scene == HolyScene::Battle {
            self.m_HolySys.m_byMasterRace = NO_RACE;
        }
        self.m_HolySys.m_Scene = scene;
        self.m_HolySys.set_times(scene, now, &terms);
        match scene {
            // The original has no handler here: the wild keeper stays until the next war.
            HolyScene::Peace => {}
            HolyScene::Battle => self.on_battle(out),
            HolyScene::Wait => self.on_wait(out),
            HolyScene::KeeperOpen => self.on_keeper_open(out),
            HolyScene::KeeperGuards => self.on_keeper_guards(&holy, out),
            HolyScene::KeeperDead => {
                self.broadcast_all_online(mine_kept_inform(false), out);
                let master = self.m_HolySys.m_byMasterRace;
                self.broadcast_all_online(keeper_wait_inform(master, 1), out);
            }
            HolyScene::KeeperWild => {
                self.create_keeper(true, out);
                let k = &mut self.m_HolySys.m_Keeper;
                (k.m_bChaos, k.m_byMasterRace, k.m_bDamageAble) = (true, NO_RACE, false);
                let serial = k.m_dwObjSerial;
                self.broadcast_all_online(keeper_chaos_inform(serial, NO_RACE), out);
            }
        }
        self.broadcast_chipwar_phase_sync(out);
    }

    /// `.c:265429`.
    fn on_battle(&mut self, out: &mut Vec<ClientGateCommand>) {
        self.destroy_keeper(1, out);
        self.evacuate_elan();
        // One box for the race leader after each war (`.c:265470`).
        self.m_EventPoints.leader_box |= self.m_EventPoints.golden_runs();
        let number = self.m_HolySys.m_byNumOfTime;
        let sys = &mut self.m_HolySys;
        sys.m_byDestroyStoneRace = NO_RACE;
        sys.m_dwDestroyerSerial = 0;
        sys.m_wszDestroyerName.clear();
        sys.m_dwDestroyerGuild = 0;
        sys.m_Runner = Runner::None;
        // Release the war effects; the old result stays for the streak (`ClearResult`).
        sys.m_Result.shown = false;
        sys.m_Result.last = sys.m_Result.now;
        sys.m_Result.now = [NO_RACE; 3];
        self.release_race_buffs(out);
        self.reset_stone_hp(number);
        self.set_stones_on(true, out);
        for slot in self.war_slots() {
            let frame = self.stone_enter_frame(true);
            Self::holy_send(slot, frame, out);
            Self::holy_send(slot, war_started_inform(0), out);
        }
        self.give_war_quests(out);
        self.tell_council_stone_hp(out);
    }

    /// `.c:265491`: the battle is over.
    fn on_wait(&mut self, out: &mut Vec<ClientGateCommand>) {
        self.set_stones_on(false, out);
        self.m_HolySys.left_quests.clear();
        if !self.m_HolySys.has_master() {
            self.broadcast_all_online(_stone_exit_inform_zocl { byMasterRace: NO_RACE }.encode(), out);
            let nobody = _notice_end_quest_inform_zocl { byWinRace: NO_RACE, byLoseRace: NO_RACE };
            self.broadcast_all_online(nobody.encode(), out);
            (0..3).for_each(|race| self.pay_war_points(race, 1, out));
            self.count_battle(None, out);
        }
        for slot in self.council_slots() {
            Self::holy_send(slot, stone_fell_inform(0), out);
        }
    }

    /// `.c:265537`.
    fn on_keeper_open(&mut self, out: &mut Vec<ClientGateCommand>) {
        if self.m_HolySys.m_Runner == Runner::OnTheWay {
            self.runner_failed(out);
        }
        if self.m_HolySys.has_master() {
            self.m_HolySys.m_byKeeperDestroyRace = NO_RACE;
            self.create_keeper(false, out);
            self.m_HolySys.m_Keeper.m_bDamageAble = true;
            self.clear_machines_at_keeper(out);
            let frame = self.keeper_enter_frame(true);
            self.broadcast_all_online(frame, out);
        }
    }

    /// `.c:265568`: the mine is safe; its ore is renewed.
    fn on_keeper_guards(&mut self, holy: &HolyTables, out: &mut Vec<ClientGateCommand>) {
        self.broadcast_all_online(mine_kept_inform(true), out);
        if self.m_HolySys.has_master() {
            self.create_keeper(true, out);
            self.m_HolySys.m_Keeper.m_bDamageAble = false;
            let frame = self.keeper_enter_frame(true);
            self.broadcast_all_online(frame, out);
        }
        self.refill_ore(holy);
        let ore = &mut self.m_OreAmount;
        ore.m_dwRemain = ore.m_dwRemain.saturating_add(ore.m_dwTransfer);
        (ore.m_dwTransfer, ore.m_byTransferCount) = (0, 0);
        self.m_HolySys.m_Result.shown = true;
        for slot in self.war_slots() {
            if let Some(buff) = self.race_buff_of(slot) {
                let p = &self.players[usize::from(slot)];
                let (map, layer, pos) = (p.m_wMapIndex, p.m_wMapLayer, p.m_fCurPos);
                let frame = race_buff_set(buff.level, buff.index, p.m_dwAvatorSerial);
                out.extend(self.circle_report_for_map_pos(map, layer, pos, None, frame));
                self.set_race_buff(slot, Some(buff));
            }
        }
    }

    /// `InitRemainOreAmount` (`.c:448735`) with the rate of the weekday.
    pub(crate) fn refill_ore(&mut self, holy: &HolyTables) {
        let day = LocalTime::at(current_unix_u32()).day_number.rem_euclid(7) as usize;
        let war = usize::from(self.m_HolySys.m_byNumOfTime.clamp(1, 3) - 1);
        let online = self.war_slots().len() as u32;
        let full = self.m_HolySys.m_Runner != Runner::Failed;
        let percent = holy.ore_percent[day][war];
        self.m_OreAmount.refill(holy.ore_set, holy.ore_least, online, percent, full);
    }

    /// Everything that runs on: `OnLoop` (`.c:265092`), the stones and the keeper.
    pub fn tick_holy_stone_system(&mut self, out: &mut Vec<ClientGateCommand>) {
        if self.m_HolySys.m_wMapIndex == u16::MAX {
            return;
        }
        let now = self.war_ms();
        self.watch_war_schedule(out);
        if let Some((until, next)) = self.m_HolySys.m_Scene.next() {
            if now >= self.m_HolySys.check[until] {
                self.set_scene(next, out);
            }
        }
        if now >= self.m_HolySys.next_online_ms {
            self.m_HolySys.next_online_ms = now + 60_000;
            let players = self.war_slots().len() as u64;
            self.m_HolySys.online.0 += players;
            self.m_HolySys.online.1 += 1;
        }
        if now >= self.m_HolySys.next_heal_ms {
            self.m_HolySys.next_heal_ms = now + STONE_HEAL_MS;
            for s in self.m_HolySys.m_Stones.iter_mut().filter(|s| s.m_dwHP > 0) {
                s.m_dwHP = (s.m_dwHP + STONE_HEAL).min(s.m_dwMaxHP);
            }
        }
        for i in 0..3 {
            if self.m_HolySys.m_Stones[i].m_bOper {
                self.m_HolySys.stone_hp_buffer[i] = self.m_HolySys.m_Stones[i].m_dwHP;
            }
        }
        match self.m_HolySys.m_Scene {
            HolyScene::Battle => {
                if self.m_HolySys.m_Stones.iter().any(|s| s.told_hp != s.m_dwHP) {
                    self.m_HolySys.m_Stones.iter_mut().for_each(|s| s.told_hp = s.m_dwHP);
                    self.tell_council_stone_hp(out);
                }
            }
            HolyScene::Wait => self.watch_runner(out),
            _ => {}
        }
        if self.m_HolySys.m_Scene != HolyScene::KeeperOpen {
            self.keeper_attack(now, out);
        }
        self.throw_war_items(now, out);
    }

    fn watch_war_schedule(&mut self, out: &mut Vec<ClientGateCommand>) {
        let unix = current_unix_u32();
        let minute = unix / 60;
        let last = self.m_HolySys.last_minute.replace(minute);
        if last.is_none_or(|last| last == minute) {
            return;
        }
        let at = LocalTime::at(unix);
        let due = |t: &&zs_data::holy_tables::WarTime| (t.hour, t.minute) == (at.hour, at.minute);
        match self.holy_tables().times.iter().find(due) {
            Some(t) if t.start => self.start_war(t.number, out),
            Some(_) => self.announce_war(out),
            None => {}
        }
    }

    /// Native: `CheckDestroyerIsArriveMine` (`.c:265885`).
    fn watch_runner(&mut self, out: &mut Vec<ClientGateCommand>) {
        let sys = &self.m_HolySys;
        if sys.m_Runner != Runner::OnTheWay {
            return;
        }
        let Some(runner) = self
            .players
            .iter()
            .find(|p| p.m_bLoad && p.m_bMapIn && p.m_dwAvatorSerial == sys.m_dwDestroyerSerial)
        else {
            return;
        };
        if !runner.m_bLive {
            self.runner_failed(out);
        } else if runner.m_wMapIndex == sys.m_wMapIndex && self.in_keeper_area(runner.m_fCurPos) {
            let extra = u64::from(self.holy_tables().terms_of(sys.m_byNumOfTime)[6]);
            let sys = &mut self.m_HolySys;
            sys.term[1] += extra;
            sys.check[5] = sys.check[3] + sys.term[0] + sys.term[1];
            sys.m_Runner = Runner::Arrived;
            self.tell_runner(true, out);
        }
    }

    fn runner_failed(&mut self, out: &mut Vec<ClientGateCommand>) {
        self.m_HolySys.m_Runner = Runner::Failed;
        self.tell_runner(false, out);
        self.m_HolySys.m_dwDestroyerSerial = 0;
        self.m_HolySys.m_dwDestroyerGuild = 0;
    }

    fn tell_runner(&self, arrived: bool, out: &mut Vec<ClientGateCommand>) {
        let sys = &self.m_HolySys;
        let (race, name) = (sys.m_byMasterRace, sys.m_wszDestroyerName.as_str());
        let frame = destroyer_arrived_inform(arrived, race, name, sys.m_dwDestroyerSerial);
        self.broadcast_all_online(frame, out);
    }

    pub(crate) fn in_keeper_area(&self, pos: [f32; 3]) -> bool {
        let map = self.maps.get(usize::from(self.m_HolySys.m_wMapIndex));
        map.zip(self.m_HolySys.m_Keeper.area).is_some_and(|(m, line)| m.m_Dummy.IsInBBox(line, pos))
    }

    // -------------------------------------------------------------- stones

    /// Native: `CHolyStone::SetDamage` (`.c:140326`). Returns whether the stone fell.
    pub fn apply_holy_stone_damage(
        &mut self,
        stone: u16,
        attacker: u16,
        damage: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let staff = self.users[usize::from(attacker)].m_byUserDgr != 0;
        let matchless = self.players[usize::from(attacker)].m_bCheat_Matchless;
        // Native `CHolyStone::SetDamage` (`.c:140414`): matchless attacker counts as no attacker in release service mode.
        if self.m_HolySys.m_Scene != HolyScene::Battle
            || (self.cfg.release_service_mode && (staff || matchless))
        {
            return false;
        }
        let Some(s) = self.m_HolySys.m_Stones.get_mut(usize::from(stone)).filter(|s| s.m_bOper)
        else {
            return false;
        };
        s.m_dwHP = s.m_dwHP.saturating_sub(damage);
        if s.m_dwHP > 0 {
            return false;
        }
        s.m_bOper = false;
        let (serial, race, pos, code) =
            (s.m_dwObjSerial, s.m_byRaceCode, s.m_fCurPos, s.m_strCode.clone());
        let killer = self.players[usize::from(attacker)].m_dwAvatorSerial;
        let destroy =
            _stone_destroy_zocl { dwSerial: serial, byDestroyCode: 0, dwDestroyerSerial: killer };
        self.holy_circle(pos, destroy.encode(), out);
        let fighters = self
            .war_slots()
            .into_iter()
            .filter(|s| {
                self.players[usize::from(*s)].m_War.m_byHSKQuestCode != NO_WAR_QUEST
            })
            .count() as i32;
        let more = if fighters >= 3 { fighters / 3 } else { fighters };
        self.queue_war_items(BOX_OF_STONE, &code, pos, more);
        self.stone_fell(attacker, race, out);
        true
    }

    /// Native: `CheckHolyMaster` (`.c:266232`): the race of `slot` wins the mine.
    fn stone_fell(&mut self, slot: u16, loser: u8, out: &mut Vec<ClientGateCommand>) {
        let holy = self.holy_tables();
        let terms = holy.terms_of(self.m_HolySys.m_byNumOfTime);
        let hero = &self.players[usize::from(slot)];
        let (winner, serial, guild, name) = (
            hero.race_index(),
            hero.m_dwAvatorSerial,
            hero.m_dwGuildSerial,
            hero.m_wszAvatorName.clone(),
        );
        let now = self.war_ms();
        let sys = &mut self.m_HolySys;
        sys.m_byMasterRace = winner;
        sys.m_byDestroyStoneRace = loser;
        sys.set_result(winner, loser, holy.race_buffs.len().saturating_sub(1) as u8);
        let t = terms.map(u64::from);
        sys.term[0] = t[5].saturating_sub(t[2] + t[0] + now.saturating_sub(sys.check[0]));
        let own = sys.m_Stones[usize::from(winner)].m_dwHP as f32 / sys.start_stone_hp.max(1) as f32;
        sys.term[1] = (t[3] as f32 * own.min(1.0)) as u64;
        sys.m_dwDestroyerSerial = serial;
        sys.m_wszDestroyerName = name.clone();
        sys.m_Runner = Runner::OnTheWay;
        let control = (sys.term[0] + sys.term[1] + t[0]) / 1000;
        self.set_scene(HolyScene::Wait, out);
        self.count_battle(Some(winner), out);
        self.pay_war_points(loser, 2, out);
        self.pay_war_points(3 - winner - loser, 1, out);

        for member in self.war_slots() {
            let p = &mut self.players[usize::from(member)];
            let leak = std::mem::take(&mut p.m_War.m_dPvpPointLeak);
            let fought = p.m_War.m_byHSKQuestCode != NO_WAR_QUEST;
            if leak < 0.0 && fought && p.race_index() == winner {
                self.alter_pvp_point(member, -leak, out);
            }
            if fought || member == slot {
                self.end_war_quest(member, winner, &holy, out);
            }
        }
        let master = _create_holy_master_zocl {
            // The original puts the winner in both places (`.c:266748`).
            byHolyStoneRaceCode: winner,
            byPlayerRaceCode: winner,
            wszName: name,
            nControlSec: control as i32,
            dwObjSerial: serial,
        };
        self.broadcast_all_online(master.encode(), out);
        self.m_HolySys.m_dwDestroyerGuild = guild;
        let end = _notice_end_quest_inform_zocl { byWinRace: winner, byLoseRace: loser };
        self.broadcast_all_online(end.encode(), out);
        self.broadcast_all_online(_stone_exit_inform_zocl { byMasterRace: winner }.encode(), out);
        self.pay_war_cash(out);
    }

    fn council_slots(&self) -> Vec<u16> {
        let mut slots = self.war_slots();
        slots.retain(|s| self.boss_type(&self.players[usize::from(*s)]).is_some());
        slots
    }

    fn tell_council_stone_hp(&self, out: &mut Vec<ClientGateCommand>) {
        let rates = self.m_HolySys.m_Stones.each_ref().map(CHolyStone::hp_rate);
        for slot in self.council_slots() {
            Self::holy_send(slot, stone_hp_inform(rates), out);
        }
    }

    // -------------------------------------------------------------- keeper

    /// Native: `CreateHolyKeeper` (`.c:266111`): weak and moved away while it can be attacked.
    fn create_keeper(&mut self, strong: bool, out: &mut Vec<ClientGateCommand>) {
        self.destroy_keeper(1, out);
        let holy = self.holy_tables();
        let now = self.war_ms();
        let sys = &mut self.m_HolySys;
        let full = u64::from(sys.start_stone_hp);
        let part = |hp: u64, rate: u32| (hp * u64::from(rate) / 100) as u32;
        let (max, hp) = if strong {
            (sys.start_stone_hp, sys.start_stone_hp)
        } else {
            let max = part(full, holy.keeper_hp_rate);
            let own = sys.stone_hp_buffer.get(usize::from(sys.m_byMasterRace));
            let hp = own.map_or(max, |own| {
                part(u64::from(*own), holy.keeper_hp_rate) + part(full, holy.first_keeper_hp_rate)
            });
            (max, hp.min(max))
        };
        let k = &mut sys.m_Keeper;
        if k.m_strCode.is_empty() {
            return;
        }
        k.m_dwObjSerial += 1;
        k.m_bLive = true;
        k.m_bChaos = false;
        k.m_byMasterRace = sys.m_byMasterRace;
        (k.m_dwMaxHP, k.m_dwHP) = (max.max(1), hp.max(1));
        k.m_fCurPos = k.home;
        if !strong {
            k.m_fCurPos[2] -= FIRST_KEEPER_SHIFT;
        }
        k.next_attack_ms = now;
        let create = _keeper_create_zocl {
            wRecIndex: k.m_wRecIndex,
            wIndex: k.m_wIndex,
            dwSerial: k.m_dwObjSerial,
            zPos: float_to_short3(k.m_fCurPos),
        };
        let pos = k.m_fCurPos;
        self.holy_circle(pos, create.encode(), out);
    }

    fn destroy_keeper(&mut self, code: u8, out: &mut Vec<ClientGateCommand>) {
        let k = &mut self.m_HolySys.m_Keeper;
        if std::mem::take(&mut k.m_bLive) {
            let gone = _keeper_destroy_zocl { dwSerial: k.m_dwObjSerial, byDestroyCode: code };
            let pos = k.m_fCurPos;
            self.holy_circle(pos, gone.encode(), out);
        }
    }

    /// Native: `CHolyKeeper::SetDamage` (`.c:139393`) and `ReceiveDestroyKeeper` (`.c:265816`): the
    /// ore of the winner is lost to the next war. Returns whether it died.
    pub(crate) fn apply_holy_keeper_damage(
        &mut self,
        attacker: &Unit,
        damage: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let sys = &mut self.m_HolySys;
        if sys.m_Scene != HolyScene::KeeperOpen
            || !sys.m_Keeper.m_bLive
            || attacker.race == sys.m_byMasterRace
        {
            return false;
        }
        let k = &mut sys.m_Keeper;
        k.m_dwHP = k.m_dwHP.saturating_sub(damage);
        if k.m_dwHP > 0 {
            return false;
        }
        let (code, pos) = (k.m_strCode.clone(), k.m_fCurPos);
        self.destroy_keeper(0, out);
        self.queue_war_items(BOX_OF_KEEPER, &code, pos, 0);
        self.set_scene(HolyScene::KeeperDead, out);
        self.m_HolySys.m_byKeeperDestroyRace = attacker.race;
        let holy = self.holy_tables();
        self.refill_ore(&holy);
        let ore = &mut self.m_OreAmount;
        if ore.m_byTransferCount >= MAX_ORE_TRANSFERS {
            (ore.m_dwTransfer, ore.m_byTransferCount) = (0, 0);
        } else {
            ore.m_dwTransfer = ore.m_dwTransfer.saturating_add(ore.m_dwRemain);
            ore.m_byTransferCount += 1;
        }
        ore.m_dwRemain = 0;
        true
    }

    /// Native: `CHolyKeeper::CheckAttack` (`.c:138990`): it never walks.
    fn keeper_attack(&mut self, now: u64, out: &mut Vec<ClientGateCommand>) {
        let k = &self.m_HolySys.m_Keeper;
        if !k.m_bLive || now < k.next_attack_ms {
            return;
        }
        let slower = if k.m_bChaos { 4.0 } else { 2.0 };
        let pause = (k.m_Row.m_fAttSpd * slower).max(100.0) as u64;
        let (far, reach) = (k.reach * 4.0 / 7.0, if k.m_bChaos { k.reach / 2.0 } else { k.reach });
        let master = k.m_byMasterRace;
        let turn = self.m_CombatRng.next_range_u32(8);
        self.m_HolySys.m_Keeper.next_attack_ms = now + pause;
        let k = &self.m_HolySys.m_Keeper;
        // `2 pi / (rand() % 8)`: with 0 the original looks nowhere and finds nobody.
        if turn == 0 {
            return;
        }
        let angle = std::f32::consts::TAU / turn as f32;
        let pivot =
            [k.m_fCurPos[0] + angle.cos() * far, k.m_fCurPos[1], k.m_fCurPos[2] + angle.sin() * far];
        let map = self.m_HolySys.m_wMapIndex;
        let near: Vec<u16> = self
            .players
            .iter()
            .filter(|p| p.m_bMapIn && p.m_bLive && p.m_wMapIndex == map)
            .filter(|p| p.race_index() != master && !p.m_bNeverDie)
            .filter(|p| {
                let gap: [f32; 3] = std::array::from_fn(|i| (p.m_fCurPos[i] - pivot[i]).abs());
                gap[1] <= 200.0 && gap[0].max(gap[2]) <= reach && self.in_keeper_area(p.m_fCurPos)
            })
            .filter(|p| {
                let staff = self.users[usize::from(p.m_wSlotIndex)].m_byUserDgr == 2;
                !(staff && self.cfg.release_service_mode || self.is_unseen(p.m_wSlotIndex))
            })
            .map(|p| p.m_wSlotIndex)
            .collect();
        // Mining machines, but not those of a winner with a ticket (`.c:139200`).
        let machines = (0u16..).zip(&self.players).filter(|(slot, p)| {
            let gap: [f32; 3] = std::array::from_fn(|i| (p.m_APM.pos[i] - pivot[i]).abs());
            p.m_APM.installed
                && p.m_APM.map == map
                && !(p.race_index() == master && self.may_mine(*slot))
                && gap[1] <= 200.0
                && gap[0].max(gap[2]) <= reach
        });
        let near: Vec<(u8, u16)> = machines
            .map(|(slot, _)| (OBJ_ID_AUTOMINE, slot))
            .chain(near.into_iter().map(|slot| (OBJ_ID_PLAYER, slot)))
            .collect();
        if near.is_empty() {
            return;
        }
        let pick = near[self.m_CombatRng.next_range_u32(near.len() as u32) as usize];
        let (Some(me), Some(dst)) = (self.unit(OBJ_ID_KEEPER, 0), self.unit(pick.0, pick.1)) else {
            return;
        };
        let row = &self.m_HolySys.m_Keeper.m_Row;
        let std = row.m_fAttFcStd;
        let half = (std * 0.75) as i32;
        let spread = (std - half as f32) as i32;
        let min_af = if spread > 0 {
            half + self.m_CombatRng.next_range_u32(spread as u32) as i32
        } else {
            0
        };
        let param = AttackParam {
            min_af,
            max_af: (std * 2.0) as i32 - min_af,
            min_sel: row.m_fMinAFSelProb as i32,
            max_sel: row.m_fMaxAFSelProb as i32,
            hit: HitRule::Monster { skill: row.m_fAttSklUnit as i32 },
            weapon_gap: row.m_fAttGap,
            ..AttackParam::default()
        };
        let splash = Splash::Area { radius: 100 };
        let swing = self.resolve_attack(&me, &param, splash, dst.pos, Some(dst), CounterRule::Never);
        let inform = _attack_keeper_inform_zocl {
            dwAtterSerial: me.serial,
            bCritical: swing.critical,
            DamList: swing.dam_list(),
        };
        self.holy_circle(me.pos, inform.encode(), out);
        self.apply_swing(&me, &swing, out);
    }

    // --------------------------------------------------------------- items

    /// Rolls what falls out (`SetDropItem`, `.c:140560`; keeper `.c:139690`).
    fn queue_war_items(&mut self, code: u8, monster: &str, from: [f32; 3], more: i32) {
        let Some(tables) = self.data_tables.clone() else { return };
        let rule = tables.holy.loot_of(monster);
        let stone = code == BOX_OF_STONE;
        let mut items = Vec::new();
        for loot in tables.find_all_item_looting_by_code(monster) {
            for _ in 0..loot.m_nOperationCount * rule.times + more {
                let Some(drop) = crate::monster::roll_loot(&tables, &loot, &mut self.m_CombatRng)
                else {
                    continue;
                };
                items.push(crate::monster::loot_item(Some(&tables), &drop));
            }
        }
        self.m_HolySys.drops.push(DropJob {
            code,
            from,
            range: if stone && rule.range <= 100 { 400 } else { rule.range },
            free: if stone { 50.0 } else { 0.0 },
            at_once: rule.at_once.max(1),
            delay_ms: rule.delay_ms,
            next_ms: self.war_ms(),
            items,
        });
    }

    fn throw_war_items(&mut self, now: u64, out: &mut Vec<ClientGateCommand>) {
        let mut jobs = std::mem::take(&mut self.m_HolySys.drops);
        let map = self.m_HolySys.m_wMapIndex;
        for job in jobs.iter_mut().filter(|j| now >= j.next_ms) {
            job.next_ms = now + job.delay_ms;
            for item in job.items.drain(..job.at_once.min(job.items.len())) {
                if let Some(pos) = self.war_item_pos(map, job.from, job.range, job.free) {
                    let nobody = _CHRID { byID: 0xFF, wIndex: u16::MAX, dwSerial: u32::MAX };
                    self.CreateItemBox(item, None, None, nobody, 0xFF, job.code, map, pos, false, out);
                }
            }
        }
        jobs.retain(|j| !j.items.is_empty());
        self.m_HolySys.drops = jobs;
    }

    /// Native: `GetRandPosVirtualDumExcludeStdRange` (`.c:169860` area).
    fn war_item_pos(&mut self, map: u16, from: [f32; 3], range: u32, free: f32) -> Option<[f32; 3]> {
        let half = (range / 2) as f32;
        for _ in 0..50 {
            let mut roll = || self.m_CombatRng.next_range_u32(range) as f32 - half;
            let (dx, dz) = (roll(), roll());
            if dx.abs() <= free && dz.abs() <= free && free > 0.0 {
                continue;
            }
            let map = self.maps.get(usize::from(map))?;
            let flat = [from[0] + dx, from[1], from[2] + dz];
            if !map.m_Bsp.m_bLoaded {
                return Some(flat);
            }
            if let Some(pos) = map.floor_at(flat).filter(|p| map.m_Bsp.CanYouGoThere(from, *p)) {
                return Some(pos);
            }
        }
        None
    }

    /// Native: `IsItemLootAuthority` (`.c:267559`): only the race that won it, from level 25.
    pub(crate) fn may_take_war_item(&self, slot: u16, code: u8) -> bool {
        let p = &self.players[usize::from(slot)];
        let race = match code {
            BOX_OF_STONE => self.m_HolySys.m_byMasterRace,
            _ => self.m_HolySys.m_byKeeperDestroyRace,
        };
        p.race_index() == race && p.m_byLevel >= WAR_LEVEL
    }

    // ---------------------------------------------------- quest and tickets

    fn give_war_quest(&mut self, slot: u16, quest: (u8, i32, u16), out: &mut Vec<ClientGateCommand>) {
        let w = &mut self.players[usize::from(slot)].m_War;
        (w.m_byHSKQuestCode, w.m_nHSKPvpPoint, w.m_wKillPoint) = quest;
        if quest.0 != NO_WAR_QUEST {
            let mental = u8::from(w.m_MentalTicket == Some(self.m_HolySys.m_WarKey));
            Self::holy_send(slot, recv_hsk_quest_inform(quest.0, quest.1, quest.2, mental), out);
        }
    }

    /// Native: `GiveHSKQuest` (`.c:265958`): a party of one race shares the quest.
    fn give_war_quests(&mut self, out: &mut Vec<ClientGateCommand>) {
        self.m_HolySys.left_quests.clear();
        let slots = self.war_slots();
        for slot in &slots {
            self.give_war_quest(*slot, (NO_WAR_QUEST, 0, 0), out);
        }
        let mut r = self.m_CombatRng.next_range_u32(0x8000);
        for slot in slots {
            r += 1;
            let p = &self.players[usize::from(slot)];
            if p.m_War.m_byHSKQuestCode != NO_WAR_QUEST || p.m_byLevel < WAR_LEVEL {
                continue;
            }
            let race = p.race_index();
            let mut takers = self.party_members(slot);
            if takers.is_empty() {
                takers.push(slot);
            }
            for t in takers {
                let p = &self.players[usize::from(t)];
                if p.race_index() == race && p.m_War.m_byHSKQuestCode == NO_WAR_QUEST {
                    self.give_war_quest(t, ((r % 2) as u8, 0, 0), out);
                }
            }
        }
    }

    /// Native: `HSKQuestEnd_Att` (`.c:98707`).
    fn end_war_quest(
        &mut self,
        slot: u16,
        winner: u8,
        holy: &HolyTables,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let key = self.m_HolySys.m_WarKey;
        let p = &mut self.players[usize::from(slot)];
        let race = p.race_index();
        let quest = holy.quests.get(usize::from(race)).filter(|_| {
            race == winner && (p.m_War.m_MentalTicket == Some(key) || holy.mental_pass)
        });
        let tables = self.data_tables.clone();
        if let Some((quest, tables)) = quest.zip(tables) {
            p.m_War.m_MiningTicket = Some(key);
            self.reward_quest(slot, &tables, quest, None, out);
            Self::holy_send(slot, hsk_quest_result(true), out);
            if quest.m_nConsContribution > 0 {
                Self::holy_send(slot, race_battle_point_inform(0, quest.m_nConsContribution), out);
            }
        } else {
            if race == winner {
                let points = holy.points[0][1];
                self.alter_pvp_point(slot, points.into(), out);
                Self::holy_send(slot, race_battle_point_inform(0, points), out);
            }
            Self::holy_send(slot, hsk_quest_result(false), out);
        }
        self.players[usize::from(slot)].m_War.m_byHSKQuestCode = NO_WAR_QUEST;
    }

    /// `PeneltyLoseRace` (`.c:267376`, result 2) and `PeneltyFailRace` (`.c:267445`, result 1).
    /// As in the original, whoever owns less than the amount loses everything, even where the
    /// amount in the file is a reward.
    fn pay_war_points(&mut self, race: u8, result: usize, out: &mut Vec<ClientGateCommand>) {
        let holy = self.holy_tables();
        let key = self.m_HolySys.m_WarKey;
        for slot in self.war_slots() {
            let p = &self.players[usize::from(slot)];
            if p.race_index() != race || p.m_War.m_byHSKQuestCode == NO_WAR_QUEST {
                continue;
            }
            let ticket = p.m_War.m_MentalTicket == Some(key);
            let mut points = holy.points[result][usize::from(!ticket)];
            if f64::from(points.abs()) > p.m_dPvpPoint {
                points = -(p.m_dPvpPoint as i32);
            }
            self.alter_pvp_point(slot, points.into(), out);
            Self::holy_send(slot, race_battle_point_inform(0, points), out);
        }
    }

    /// `RecoverPvpCash` (`.c:267509`), `RewardRaceWarPvpCash` (`.c:54345`): once a day.
    fn pay_war_cash(&mut self, out: &mut Vec<ClientGateCommand>) {
        let key = self.m_HolySys.m_WarKey;
        for slot in self.war_slots() {
            let p = &mut self.players[usize::from(slot)];
            // The quest already ended for everybody who had one (`.c:98802`), so this pays nobody
            // unless a player joined in between.
            if p.m_War.m_byHSKQuestCode != NO_WAR_QUEST
                && p.m_War.m_MentalTicket == Some(key)
                && !std::mem::replace(&mut p.m_PvpDay.m_bRaceWarRecvr, true)
            {
                let cash = 5.0 * f64::from(p.m_byLevel);
                let cash = cash * self.play_time_rate(slot);
                self.alter_pvp_cash(slot, cash, RACE_WAR_CASH, out);
            }
        }
    }

    /// `CheckMentalTakeAndUpdateLastMetalTicket` (`.c:99257`).
    pub(crate) fn took_war_item(&mut self, slot: u16, code: &str, out: &mut Vec<ClientGateCommand>) {
        if self.holy_tables().mental_item != code {
            return;
        }
        let key = self.m_HolySys.m_WarKey;
        let p = &mut self.players[usize::from(slot)];
        if p.m_War.m_MentalTicket != Some(key) {
            p.m_War.m_MentalTicket = Some(key);
            Self::holy_send(slot, p.war_act(), out);
        }
    }

    /// Own stone on, and the player on its map (`.c:58850`).
    pub(crate) fn at_own_stone_in_war(&self, slot: u16) -> bool {
        let p = &self.players[usize::from(slot)];
        let stone = self.m_HolySys.m_Stones.get(usize::from(p.race_index()));
        stone.is_some_and(|s| s.m_bOper) && p.m_wMapIndex == self.m_HolySys.m_wMapIndex
    }

    /// PvP cash and kills that count for the war quest (`.c:58863`, `.c:58889`).
    pub(crate) fn count_for_war(
        &mut self,
        slot: u16,
        cash: f64,
        kills: u16,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let at_stone = self.at_own_stone_in_war(slot);
        let p = &mut self.players[usize::from(slot)];
        if at_stone && p.m_War.m_byHSKQuestCode != NO_WAR_QUEST {
            p.m_War.m_nHSKPvpPoint = (f64::from(p.m_War.m_nHSKPvpPoint) + cash) as i32;
            p.m_War.m_wKillPoint = p.m_War.m_wKillPoint.saturating_add(kills);
            Self::holy_send(slot, p.war_act(), out);
        }
    }

    /// Points lost in the mine during the battle come back with a victory (`.c:58674`).
    pub(crate) fn note_war_point_leak(&mut self, slot: u16, change: f64) {
        let here = self.players[usize::from(slot)].m_wMapIndex == self.m_HolySys.m_wMapIndex;
        if here && self.m_HolySys.m_Scene == HolyScene::Battle {
            self.players[usize::from(slot)].m_War.m_dPvpPointLeak += change;
        }
    }

    /// Native: `IsMiningByMinigTicket` (`.c:99370`): from the opening of the keeper to the end only
    /// winners with the ticket of this war may dig.
    pub(crate) fn may_mine(&self, slot: u16) -> bool {
        self.m_HolySys.m_Scene < HolyScene::KeeperOpen || self.has_mining_ticket(slot)
    }

    fn has_mining_ticket(&self, slot: u16) -> bool {
        self.players[usize::from(slot)].m_War.m_MiningTicket == Some(self.m_HolySys.m_WarKey)
    }

    // --------------------------------------------------------- war effects

    /// `GetResultType` (`.c:415736`) with the streak as level.
    /// Place of the race in the last war and how often in a row it had that place.
    fn race_result(&self, slot: u16) -> Option<(usize, u8)> {
        let result = &self.m_HolySys.m_Result;
        let race = self.players[usize::from(slot)].race_index();
        let place = result.now.iter().position(|r| *r == race).filter(|_| result.shown)?;
        Some((place, result.streak[place]))
    }

    /// `GetRaceBuffLevel`, if the potion can still lower it.
    pub(crate) fn race_buff_level(&self, slot: u16) -> Option<u8> {
        self.race_result(slot).map(|(_, streak)| streak).filter(|streak| *streak <= 2)
    }

    /// Potions 55 and 56 (`.c:167496`). They work once per war, and are used up even when the
    /// effect is of another kind or too strong; `[17, 37]` then carries the error.
    pub(crate) fn release_race_buff(
        &mut self,
        slot: u16,
        place: usize,
        level: u8,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let key = Some(self.m_HolySys.m_WarKey);
        if self.players[usize::from(slot)].m_War.m_BuffCleared == key {
            return false;
        }
        let error = match self.race_result(slot) {
            None => -2,
            Some((p, _)) if p != place => -3,
            Some((_, streak)) if streak > level => -4,
            Some(_) => 0,
        };
        if error == 0 {
            self.set_race_buff(slot, None);
        }
        Self::holy_send(slot, race_buff_released(error), out);
        self.players[usize::from(slot)].m_War.m_BuffCleared = key;
        true
    }

    fn race_buff_of(&self, slot: u16) -> Option<RaceBuff> {
        let tables = self.data_tables.as_deref()?;
        if self.players[usize::from(slot)].m_War.m_BuffCleared == Some(self.m_HolySys.m_WarKey) {
            return None;
        }
        let (place, streak) = self.race_result(slot)?;
        let kind = match place {
            0 if self.has_mining_ticket(slot) => 0,
            place => place + 1,
        };
        let group = tables.holy.race_buffs.get(usize::from(streak))?;
        let (code, level) = &group[kind];
        let index = tables.skill_index(code)?;
        let params = cont_params_at_level(Some(tables), 0, index, *level);
        Some(RaceBuff { index, level: *level, params })
    }

    fn set_race_buff(&mut self, slot: u16, buff: Option<RaceBuff>) {
        let tables = self.data_tables.clone();
        let p = &mut self.players[usize::from(slot)];
        p.m_War.m_Buff = buff;
        p.recalc_max_vitals(tables.as_deref());
    }

    fn release_race_buffs(&mut self, out: &mut Vec<ClientGateCommand>) {
        for slot in self.war_slots() {
            if self.players[usize::from(slot)].m_War.m_Buff.is_some() {
                self.set_race_buff(slot, None);
                Self::holy_send(slot, race_buff_released(0), out);
            }
        }
    }

    /// `IsLastAttBuff`: a member of the guild of the one who broke the stone.
    pub(crate) fn has_last_att_buff(&self, p: &CPlayer) -> bool {
        let sys = &self.m_HolySys;
        p.m_dwGuildSerial != 0
            && p.m_dwGuildSerial == sys.m_dwDestroyerGuild
            && p.m_dwAvatorSerial != sys.m_dwDestroyerSerial
    }

    // ------------------------------------------------------ login and move

    fn stone_enter_frame(&self, now_starts: bool) -> RfFrame {
        let (now, sys) = (self.war_ms(), &self.m_HolySys);
        let change = u64::from(self.holy_tables().terms_of(sys.m_byNumOfTime)[0]);
        _stone_enter_inform_zocl {
            bNow: now_starts,
            wTotalSecTime: ((sys.check[1] - sys.check[0]) / 1000) as u16,
            zHurrySecTime: sec(left(sys.check[1], now) - change as i64),
            zExitSecTime: sec(left(sys.check[1], now)),
            wElapseTime: (now.saturating_sub(sys.check[0]) / 1000) as u16,
        }
        .encode()
    }

    fn keeper_enter_frame(&self, now_starts: bool) -> RfFrame {
        let (now, sys) = (self.war_ms(), &self.m_HolySys);
        let change = u64::from(self.holy_tables().terms_of(sys.m_byNumOfTime)[0]);
        _keeper_enter_inform_zocl {
            bNow: now_starts,
            wTotalSecTime: (sys.check[6].saturating_sub(sys.check[2]) / 1000) as u16,
            zHurrySecTime: sec(left(sys.check[6], now) - change as i64),
            zExitSecTime: sec(left(sys.check[6], now)),
            byMasterRace: sys.m_byMasterRace,
            bChaos: sys.m_Scene == HolyScene::KeeperWild,
            byAttackAbleType: u8::from(sys.m_Scene == HolyScene::KeeperOpen),
        }
        .encode()
    }

    /// What a player hears about the war at the first map-in (`.c:50300-50367`, `.c:50650-50790`).
    pub(crate) fn war_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if self.m_HolySys.m_wMapIndex == u16::MAX {
            return;
        }
        let holy = self.holy_tables();
        let sys = &self.m_HolySys;
        let master = sys.m_byMasterRace;
        let frame = match sys.m_Scene {
            HolyScene::Peace => stone_wait_inform(),
            HolyScene::Battle => self.stone_enter_frame(false),
            HolyScene::Wait => keeper_wait_inform(master, 0),
            HolyScene::KeeperDead => keeper_wait_inform(master, 1),
            _ => self.keeper_enter_frame(false),
        };
        Self::holy_send(slot, frame, out);
        let p = &self.players[usize::from(slot)];
        let (serial, level) = (p.m_dwAvatorSerial, p.m_byLevel);
        if sys.m_Scene == HolyScene::Battle {
            if self.boss_type(p).is_some() {
                let rates = sys.m_Stones.each_ref().map(CHolyStone::hp_rate);
                Self::holy_send(slot, stone_hp_inform(rates), out);
            }
            let left = self.m_HolySys.left_quests.remove(&serial);
            let new = (level >= WAR_LEVEL)
                .then(|| ((self.m_CombatRng.next_range_u32(2)) as u8, 0, 0));
            if let Some(quest) = left.or(new) {
                self.give_war_quest(slot, quest, out);
            }
        }
        if level >= WAR_LEVEL {
            let now = self.war_ms();
            let sys = &mut self.m_HolySys;
            let offer = sys.left_moves.remove(&serial).unwrap_or(1);
            let mut info = 0;
            if sys.m_bSchedulePre {
                info = offer;
                let left = sys.next_start_ms.saturating_sub(now);
                Self::holy_send(slot, next_war_inform((left / 1000) as u16, offer), out);
            } else if sys.m_Scene == HolyScene::Battle {
                info = offer;
                Self::holy_send(slot, stone_map_move_inform(offer), out);
            }
            let key = sys.m_WarKey;
            let w = &mut self.players[usize::from(slot)].m_War;
            w.m_byStoneMapMoveInfo = info;
            if holy.free_mining && holy.mental_pass {
                w.m_MiningTicket = Some(key);
            }
        }
        if let Some(buff) = self.race_buff_of(slot) {
            Self::holy_send(slot, race_buff_start(buff.level, buff.index), out);
            self.set_race_buff(slot, Some(buff));
        }
    }

    /// A player leaves: the quest and the used move wait for the return.
    pub(crate) fn war_logout(&mut self, slot: u16) {
        let p = &self.players[usize::from(slot)];
        let (serial, w) = (p.m_dwAvatorSerial, &p.m_War);
        let sys = &mut self.m_HolySys;
        if sys.m_Scene == HolyScene::Battle && w.m_byHSKQuestCode != NO_WAR_QUEST {
            let quest = (w.m_byHSKQuestCode, w.m_nHSKPvpPoint, w.m_wKillPoint);
            sys.left_quests.insert(serial, quest);
        }
        if w.m_byStoneMapMoveInfo != 0 {
            sys.left_moves.insert(serial, w.m_byStoneMapMoveInfo);
        }
    }

    /// `[25, 24]` -> `[25, 25]` (`.c:99430`).
    pub fn pc_MoveToOwnStoneMapRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(p) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else { return };
        let special = self
            .maps
            .get(usize::from(p.m_wMapIndex))
            .is_some_and(|m| m.m_pMapSet.m_nMapType != 0);
        let dst = self.maps.get(usize::from(self.m_HolySys.m_wMapIndex));
        let portal = self.holy_tables().portals.get(usize::from(p.race_index())).cloned();
        let dummy = dst.zip(portal).and_then(|(m, code)| m.GetPortal(&code)?.dummy.clone());
        let mut go = None;
        let code = if p.m_War.m_byStoneMapMoveInfo != 1 {
            1
        } else if !p.m_bMapIn {
            2
        } else if p.is_riding() {
            3
        } else if p.m_byStandType == 1 {
            4
        } else if p.m_DTrade.m_bTrading {
            5
        } else if p.m_bSiegeMode {
            6
        } else if !p.m_bLive {
            7
        } else if p.m_bInGuildBattle {
            11
        } else if special || p.m_EP.state(state::STUN) || p.m_EP.state(state::SLEEP) {
            12
        } else {
            go = dst.zip(dummy);
            if go.is_some() { 50 } else { 9 }
        };
        let mut result = _move_to_own_stonemap_result_zocl { byRetCode: code, ..Default::default() };
        if let Some((map, dummy)) = go {
            let mut half = || self.m_CombatRng.next_range_u32(1000) as f32 / 1000.0;
            let (a, b) = (half(), half());
            let pos = map.rand_pos_in(&dummy, a, b);
            let index = self.m_HolySys.m_wMapIndex;
            self.change_map(slot, index, 0, pos, 3, out);
            self.players[usize::from(slot)].m_War.m_byStoneMapMoveInfo = 2;
            result.byMapIndex = (index & 0xFF) as u8;
            result.sNewPos = float_to_short3(pos);
        }
        Self::holy_send(slot, result.encode(), out);
    }

    pub fn send_aoi_chipwar_to_player(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let sys = &self.m_HolySys;
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bMapIn
            || self.players[idx].m_wMapIndex != sys.m_wMapIndex
        {
            return;
        }
        let control = if sys.has_master() || sys.m_Scene == HolyScene::Peace {
            0
        } else {
            left(sys.check[1], self.war_ms()).max(0) / 1000
        };
        for s in sys.m_Stones.iter().filter(|s| s.m_bLive) {
            let fix = _stone_fixpositon_zocl {
                wRecIndex: s.m_wRecIndex,
                wIndex: s.m_wIndex,
                dwSerial: s.m_dwObjSerial,
                zCur: float_to_short3(s.m_fCurPos),
                byMasterRace: s.m_byRaceCode,
                bOper: s.m_bOper,
                bChip: s.m_dwHP > 0,
                nControlLeftSec: control as i32,
            };
            Self::holy_send(slot, fix.encode(), out);
        }
        let k = &sys.m_Keeper;
        if k.m_bLive {
            let fix = _keeper_fixpositon_zocl {
                wRecIndex: k.m_wRecIndex,
                wIndex: k.m_wIndex,
                dwSerial: k.m_dwObjSerial,
                zCur: float_to_short3(k.m_fCurPos),
            };
            Self::holy_send(slot, fix.encode(), out);
        }
    }

    // ------------------------------------------------------------ database

    /// `HolyState.ini` of the original. Times are kept as distances, because a war does not go on
    /// while the server is off.
    pub(crate) fn holy_for_db(&self) -> PersistedHoly {
        let (now, sys) = (self.war_ms(), &self.m_HolySys);
        let steps = |t: u64| left(t, now) / 10_000 * 10;
        PersistedHoly {
            scene: sys.m_Scene as u8,
            war_number: sys.m_byNumOfTime,
            check_left_sec: sys.check.map(steps),
            term_ms: sys.term,
            war_key: sys.m_WarKey,
            master_race: sys.m_byMasterRace,
            destroy_stone_race: sys.m_byDestroyStoneRace,
            keeper_destroy_race: sys.m_byKeeperDestroyRace,
            destroyer_serial: sys.m_dwDestroyerSerial,
            destroyer_name: sys.m_wszDestroyerName.clone(),
            destroyer_guild: sys.m_dwDestroyerGuild,
            runner: sys.m_Runner as u8,
            start_stone_hp: sys.start_stone_hp,
            stone_hp: sys.m_Stones.each_ref().map(|s| rough_hp(s.m_dwHP)),
            keeper_hp: rough_hp(sys.m_Keeper.m_dwHP),
            buffs_shown: sys.m_Result.shown,
            result_now: sys.m_Result.now,
            result_last: sys.m_Result.last,
            streak: sys.m_Result.streak,
        }
    }

    pub(crate) fn load_holy(&mut self, h: &PersistedHoly) {
        let now = self.war_ms();
        let sys = &mut self.m_HolySys;
        sys.m_byNumOfTime = h.war_number.max(1);
        sys.check = h.check_left_sec.map(|s| (now as i64 + s * 1000).max(0) as u64);
        sys.term = h.term_ms;
        sys.m_WarKey = h.war_key;
        sys.m_byMasterRace = h.master_race;
        sys.m_byDestroyStoneRace = h.destroy_stone_race;
        sys.m_byKeeperDestroyRace = h.keeper_destroy_race;
        sys.m_dwDestroyerSerial = h.destroyer_serial;
        sys.m_wszDestroyerName = h.destroyer_name.clone();
        sys.m_dwDestroyerGuild = h.destroyer_guild;
        sys.m_Runner = match h.runner {
            0 => Runner::Failed,
            1 => Runner::Arrived,
            2 => Runner::OnTheWay,
            _ => Runner::None,
        };
        sys.m_Result = RaceResult {
            shown: h.buffs_shown,
            now: h.result_now,
            last: h.result_last,
            streak: h.streak,
        };
        sys.m_Scene = HolyScene::from_code(h.scene);
        let scene = sys.m_Scene;
        if h.start_stone_hp > 0 {
            sys.start_stone_hp = h.start_stone_hp;
            sys.stone_hp_buffer = h.stone_hp;
            for (s, hp) in sys.m_Stones.iter_mut().zip(h.stone_hp) {
                s.m_dwMaxHP = h.start_stone_hp;
                s.m_dwHP = hp.min(s.m_dwMaxHP);
                s.m_bOper = s.m_bLive && scene == HolyScene::Battle;
            }
        }
        // `load_holy` runs before anybody is in the world, so nobody hears of the new keeper.
        let mut silent = Vec::new();
        let has_keeper = match scene {
            HolyScene::KeeperOpen | HolyScene::KeeperGuards => self.m_HolySys.has_master(),
            scene => scene == HolyScene::KeeperWild,
        };
        if has_keeper {
            self.create_keeper(scene != HolyScene::KeeperOpen, &mut silent);
            let k = &mut self.m_HolySys.m_Keeper;
            k.m_bDamageAble = scene == HolyScene::KeeperOpen;
            if h.keeper_hp > 0 {
                k.m_dwHP = h.keeper_hp.min(k.m_dwMaxHP);
            }
            if scene == HolyScene::KeeperWild {
                (k.m_bChaos, k.m_byMasterRace) = (true, NO_RACE);
            }
        }
    }
}

/// Stored in steps, so that the slow healing does not cause a database write each time.
fn rough_hp(hp: u32) -> u32 {
    if hp < 100_000 { hp } else { hp / 100_000 * 100_000 }
}

#[cfg(test)]
#[path = "chipwar_tests.rs"]
mod tests;
