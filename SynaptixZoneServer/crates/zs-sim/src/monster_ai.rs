//! What a monster knows and in which mood it is: `CMonsterAggroMgr` (`.c:155218-155860`), the state
//! table `RF_DEFALUT_MON_AI_TBL` (`CMonsterAI`, `.c:149730-150010`), its skills
//! (`CMonsterSkillPool`, `.c:152313-152850`) and the looting list (`CLootingMgr`).
//! What it does with that is in `monster_think.rs`.

#![allow(non_snake_case, non_camel_case_types)]

use std::sync::{Arc, OnceLock};

use zs_data::native_rows::MonsterMindRow;
use zs_data::{AggroIni, GameDataTables, _dummy_position};

/// `m_AggroPool[10]`.
pub const MAX_AGGRO_NODES: usize = 10;

/// Object id, index and serial of a character that a monster hunts.
pub type AggroKey = (u8, u16, u32);

/// Indexes of [`AggroIni::values`].
pub mod anger {
    pub const GEN: usize = 0;
    pub const FORCE: usize = 1;
    pub const LONG_SKILL: usize = 2;
    pub const SHORT_SKILL: usize = 3;
    pub const CLASS_SKILL: usize = 4;
    pub const CURSE: usize = 5;
    pub const SUPPORT: usize = 6;
    pub const ANIMUS: usize = 7;
    pub const NEAR: usize = 8;
    pub const FIRST: usize = 9;
    pub const KING_POWER: usize = 10;
    pub const MOST_DAMAGE: usize = 11;
    pub const LOW_LEVEL: usize = 12;
    /// The first of the four animus roles.
    pub const ANIMUS_ROLE: usize = 13;
    pub const TOWER: usize = 17;
}

/// `CAggroNode`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CAggroNode {
    pub who: AggroKey,
    pub aggro: i32,
    pub damage: i32,
    /// Its strongest single hit.
    pub king_power: i32,
}

/// What the ranking needs to know about a living character of the list.
#[derive(Debug, Clone, Copy)]
pub struct Rival {
    /// Flat distance within 80 (`GetBonusInAreaAggro`).
    pub near: bool,
    pub is_player: bool,
}

/// Native: `class CMonsterAggroMgr`.
#[derive(Debug, Clone, Default)]
pub struct CMonsterAggroMgr {
    nodes: Vec<CAggroNode>,
    /// The three winners of the last ranking.
    top: Option<AggroKey>,
    top_damage: Option<AggroKey>,
    king_power: Option<AggroKey>,
    last_reset: i64,
    last_rank: i64,
}

impl CMonsterAggroMgr {
    /// `Init`: forgets everybody.
    pub fn Init(&mut self) {
        *self = Self::default();
    }

    /// `ResetAggro`: forgets nobody, but the next ranking is one full round away.
    pub fn ResetAggro(&mut self, now: i64, short_ms: i64) {
        self.last_rank = now + short_ms;
    }

    /// `ShortRankDelay`.
    pub fn ShortRankDelay(&mut self, now: i64, delay_ms: i64) {
        self.last_rank = now + delay_ms;
    }

    #[inline]
    pub fn is_empty(&self) -> bool {
        self.nodes.is_empty()
    }

    pub fn nodes(&self) -> &[CAggroNode] {
        &self.nodes
    }

    /// Milliseconds until the next ranking, for the window of the game masters.
    pub fn next_rank_in(&self, now: i64, short_ms: i64) -> i64 {
        (self.last_rank + short_ms - now).max(0)
    }

    /// `SetAggro` (`.c:155450`) with the points already counted. `more`: `Have` 28 of the
    /// character. The dead (`gone`) make room when the list is full.
    pub fn SetAggro(
        &mut self,
        who: AggroKey,
        damage: i32,
        points: i32,
        first_bonus: i32,
        more: f32,
        gone: impl Fn(AggroKey) -> bool,
    ) {
        let empty = self.nodes.is_empty();
        let at = match self.nodes.iter().position(|n| n.who == who) {
            Some(at) => at,
            None => {
                let fresh = CAggroNode { who, aggro: 0, damage: 0, king_power: 0 };
                if self.nodes.len() < MAX_AGGRO_NODES {
                    self.nodes.push(fresh);
                    self.nodes.len() - 1
                } else if let Some(at) = self.nodes.iter().position(|n| gone(n.who)) {
                    self.nodes[at] = fresh;
                    at
                } else {
                    return;
                }
            }
        };
        let node = &mut self.nodes[at];
        node.king_power = node.king_power.max(damage);
        node.damage = node.damage.saturating_add(damage).max(0);
        node.aggro = node.aggro.saturating_add(points + if empty { first_bonus } else { 0 });
        node.aggro = (node.aggro as f32 + node.aggro as f32 * more) as i32;
    }

    /// `Process` (`.c:155610`). `true`: it is time for [`Self::rank`].
    pub fn Process(&mut self, now: i64, short_ms: i64, reset_ms: i64) -> bool {
        if self.nodes.is_empty() {
            (self.last_rank, self.last_reset) = (now, now);
            return false;
        }
        if now - self.last_reset >= reset_ms {
            self.Init();
            self.last_reset = now;
        }
        if now - self.last_rank < short_ms {
            return false;
        }
        self.last_rank = now;
        true
    }

    /// `_ShortRank` (`.c:155690`): the bonuses of this round and the new winners. `Some` when
    /// somebody else is on top now.
    pub fn rank(
        &mut self,
        values: &[i32; 18],
        rival: impl Fn(AggroKey) -> Option<Rival>,
    ) -> Option<AggroKey> {
        let old_top = self.top;
        self.nodes.retain(|n| rival(n.who).is_some());
        // The first one with the highest value; nobody without any damage.
        let best = |value: fn(&CAggroNode) -> i32| {
            let mut best = (0, None);
            for n in &self.nodes {
                if value(n) > best.0 {
                    best = (value(n), Some(n.who));
                }
            }
            best.1
        };
        self.top_damage = best(|n| n.damage);
        self.king_power = best(|n| n.king_power);
        let any_player = self.nodes.iter().any(|n| n.who.0 == 0);
        let king = self.king_power;
        let mut top = (-1000, None);
        for n in &mut self.nodes {
            if king == Some(n.who) {
                // Both bonuses go to the strongest hitter; the most damage gets nothing.
                n.aggro += values[anger::KING_POWER] + values[anger::MOST_DAMAGE];
            }
            if rival(n.who).is_some_and(|r| r.near) {
                n.aggro += values[anger::NEAR];
            }
            // Meant for the lowest level, but everybody gets it (`.c:155800`).
            if any_player {
                n.aggro += values[anger::LOW_LEVEL];
            }
            if n.aggro > top.0 {
                top = (n.aggro, Some(n.who));
            }
        }
        self.top = top.1;
        self.top.filter(|_| self.top != old_top)
    }

    /// `SetTopAggroCharacter`: until the next ranking.
    pub fn make_top(&mut self, who: AggroKey) {
        self.top = Some(who);
    }

    /// `GetTopAggroCharacter`, dead or alive.
    #[inline]
    pub fn GetTopAggroCharacter(&self) -> Option<AggroKey> {
        self.top
    }

    pub fn GetTopDamageCharacter(&self) -> Option<AggroKey> {
        self.top_damage
    }
}

/// Which attack angers the monster (`nAttackType`, `dwAttackSerial`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Provocation {
    /// `-1`
    Normal,
    /// Effect code 0 skill, 1 force, 2 class skill. `support`: it helped somebody whom the monster
    /// hunts. `temp`: an effect of the moment; only the special ones count.
    Effect { code: u8, index: u16, support: bool, temp: bool },
    /// `-2`
    None,
}

/// `AP.ini` with the effect codes looked up.
#[derive(Debug, Clone, Default)]
pub struct AngerTable {
    pub values: [i32; 18],
    special: Vec<(u8, u16, i32)>,
}

impl AngerTable {
    pub fn new(ini: &AggroIni, tables: Option<&GameDataTables>) -> Self {
        let special = ini.special.iter().filter_map(|(code, kind, value)| {
            let (at, _) = tables?.m_tblEffectData.get(usize::from(*kind))?.GetRecordByCode(code)?;
            Some((*kind, at as u16, *value))
        });
        Self { values: ini.values, special: special.collect() }
    }

    fn special(&self, code: u8, index: u16) -> Option<i32> {
        self.special.iter().find(|s| (s.0, s.1) == (code, index)).map(|s| s.2)
    }

    /// `CAggroNode::SetAggro` (`.c:155240`). `role`: of an animus, 1 to 4.
    pub fn points(
        &self,
        tables: Option<&GameDataTables>,
        by: u8,
        role: u8,
        what: Provocation,
    ) -> i32 {
        let v = &self.values;
        let (code, index, support, temp) = match what {
            Provocation::None => return 0,
            Provocation::Normal => {
                return match by {
                    3 => v[anger::ANIMUS]
                        + match role {
                            1..=4 => v[anger::ANIMUS_ROLE + usize::from(role) - 1],
                            _ => 0,
                        },
                    4 => v[anger::TOWER],
                    _ => v[anger::GEN],
                };
            }
            Provocation::Effect { code, index, support, temp } => (code, index, support, temp),
        };
        if let Some(value) = self.special(code, index) {
            return value;
        }
        if temp {
            return 0;
        }
        let lasting = tables
            .and_then(|t| t.effect_row(code, index))
            .map_or(-1, |row| row.m_nContEffectType);
        match (lasting, code) {
            (0, _) => v[anger::CURSE],
            (1, _) if support => v[anger::SUPPORT],
            (_, 1) => v[anger::FORCE],
            (_, 2) => v[anger::CLASS_SKILL],
            _ => {
                let class = tables.and_then(|t| t.sf_use_row(0, index)).map_or(0, |r| r.m_nClass);
                match class {
                    0 => v[anger::SHORT_SKILL],
                    1 => v[anger::LONG_SKILL],
                    _ => v[anger::FORCE],
                }
            }
        }
    }
}

/// The seven parts of `CMonsterAI`, each with a state and a clock of its own.
pub mod node {
    pub const SEARCH: usize = 1;
    pub const HELP: usize = 2;
    pub const EMOTION: usize = 3;
    pub const CONDITION: usize = 4;
    pub const ASSIST: usize = 5;
    pub const ACTION: usize = 6;
    pub const MOVE: usize = 7;
    pub const COUNT: usize = 8;
}

/// States (`m_dwState`).
pub mod mood {
    pub const SEARCH_ON: u8 = 1;
    pub const SEARCH_OFF: u8 = 2;
    pub const CALM: u8 = 11;
    pub const UPSET: u8 = 12;
    pub const SICK: u8 = 19;
    pub const HELPING: u8 = 22;
    pub const FREE: u8 = 23;
    pub const ALONE: u8 = 24;
    pub const WAIT: u8 = 7;
    pub const PATROL: u8 = 8;
    pub const ATTACK: u8 = 9;
}

/// Messages (`dwMSG`).
pub mod msg {
    pub const SEARCH_ON: u8 = 0x1A;
    pub const SEARCH_OFF: u8 = 0x1B;
    pub const FOUND: u8 = 0x1C;
    pub const LOST: u8 = 0x1D;
    pub const CALL_HELP: u8 = 0x1E;
    pub const NO_HELP: u8 = 0x1F;
    pub const STOP: u8 = 0x21;
    pub const GO: u8 = 0x22;
    pub const MORE_UPSET: u8 = 0x23;
    pub const LESS_UPSET: u8 = 0x24;
    pub const PATROL: u8 = 0x26;
    /// The first of the six conditions, from full health down.
    pub const HEALTH: u8 = 0x27;
    pub const HELP: u8 = 0x2D;
    pub const FREE: u8 = 0x2E;
    pub const ALONE: u8 = 0x2F;
}

/// The state table (`RF_DEFALUT_MON_AI_TBL`): the next state, or `None` when the message means
/// nothing now.
pub fn next_state(at: usize, state: u8, message: u8) -> Option<u8> {
    Some(match (at, state, message) {
        (node::SEARCH, 1, msg::SEARCH_OFF) => 2,
        (node::SEARCH, 2, msg::SEARCH_ON) => 1,
        (node::SEARCH, 1 | 2, msg::LOST | msg::FOUND) => state,
        (node::HELP, 3, msg::NO_HELP) => 4,
        (node::HELP, 4, msg::CALL_HELP) => 3,
        (node::MOVE, 5, msg::GO) => 6,
        (node::MOVE, 6, msg::STOP) => 5,
        (node::ACTION, 7 | 8, msg::FOUND) => mood::ATTACK,
        (node::ACTION, 9, msg::LOST) => mood::WAIT,
        (node::ACTION, 7 | 9, msg::PATROL) => mood::PATROL,
        (node::EMOTION, 11..=14, msg::MORE_UPSET) => state + 1,
        (node::EMOTION, 12..=15, msg::LESS_UPSET) => state - 1,
        (node::CONDITION, _, msg::HEALTH..=0x2C) => 16 + message - msg::HEALTH,
        (node::ASSIST, 23, msg::HELP) => mood::HELPING,
        (node::ASSIST, 22 | 24, msg::FREE) => mood::FREE,
        (node::ASSIST, 22 | 23, msg::ALONE) => mood::ALONE,
        _ => return None,
    })
}

/// Long ago: every clock runs out at once.
pub const NEVER: i64 = -1_000_000_000;

/// The state of `CMonsterAI` of one monster.
#[derive(Debug, Clone)]
pub struct Mind {
    pub state: [u8; node::COUNT],
    pub wait_ms: [u32; node::COUNT],
    pub last: [i64; node::COUNT],
    /// `SF_Timer`: normal attack every 3 seconds, special ones every 2.
    pub last_gen: i64,
    pub last_special: i64,
    /// `m_dwBattleModeTime`.
    pub battle_since: i64,
    /// `m_pAsistMonster`.
    pub helps: Option<AggroKey>,
    /// Points left of a way around a wall.
    pub path: Vec<[f32; 3]>,
    /// `m_EmotionPresentationCheck`: class, text, variant, only for this player.
    pub says: Option<(u8, u16, u16, Option<u16>)>,
}

impl Default for Mind {
    fn default() -> Self {
        Self {
            state: [0, 2, 4, 11, 16, 23, 7, 5],
            wait_ms: [u32::MAX, 2000, 500, 30_000, 10_000, 30_000, 2500, 1000],
            last: [NEVER; node::COUNT],
            last_gen: NEVER,
            last_special: NEVER,
            battle_since: 0,
            helps: None,
            path: Vec::new(),
            says: None,
        }
    }
}

/// How a skill is used (`_Check_SF_UseType`, `.c:152130`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum UseType {
    /// 0
    Attack,
    /// 1 and 2: a lasting effect.
    Lasting,
    /// 3: an effect of the moment.
    Moment,
}

/// One entry of the skill pool: `_monster_sp_fld` with its skill or force.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSkill {
    /// 0 skill, 1 force, 2 class skill.
    pub code: u8,
    pub index: u16,
    pub level: u8,
    pub use_type: Option<UseType>,
    /// `-1` in the table means the normal attack range.
    pub range: f32,
    pub delay_ms: f32,
    pub element: i32,
    pub motive: i32,
    pub motive_value: i32,
    pub except: i32,
    pub except_value: i32,
    /// 0 the target, 1 itself, 2 the monster it helps.
    pub dst: i32,
    pub limit: i32,
    /// Percent.
    pub probability: i32,
}

/// C `atoi`.
fn atoi(text: &str) -> i32 {
    let digits = text.trim_start().bytes().take_while(u8::is_ascii_digit);
    digits.fold(0i32, |n, d| n.wrapping_mul(10).wrapping_add(i32::from(d - b'0')))
}

/// Everything about one row of the monster table that never changes.
#[derive(Debug, Clone, Default)]
pub struct MonsterKind {
    pub row: MonsterMindRow,
    pub skills: Vec<MonsterSkill>,
    pub children: Vec<(u16, i32)>,
    /// Condition, class, text.
    pub emotions: Vec<(u8, u8, u16)>,
}

impl MonsterKind {
    /// Without a table (tests): a calm monster.
    pub fn none() -> Arc<Self> {
        static NONE: OnceLock<Arc<MonsterKind>> = OnceLock::new();
        let row = || MonsterMindRow {
            m_nAPTime: 5,
            m_nAPReset: 35,
            m_nMinMoveDistance: 10,
            m_nMaxMoveDistance: 60,
            m_fEmoType: 1.0,
            m_fEmoImpStdTime: 10_000.0,
            ..MonsterMindRow::default()
        };
        NONE.get_or_init(|| Arc::new(Self { row: row(), ..Self::default() })).clone()
    }

    pub fn load(tables: &GameDataTables, record: u16) -> Option<Self> {
        let (row, lists) = tables.monster_mind_row(usize::from(record))?;
        let combat = tables.monster_combat_row(usize::from(record))?;
        let skills = lists.sp_codes.iter().filter_map(|code| {
            let (at, _) = tables.m_tblMonsterAI.GetRecordByCode(code)?;
            let sp = tables.decode_monster_ai_sp(at)?;
            // `m_nSpecialAttType` 0 skill, 1 force, 2 class skill: the numbers of the effects.
            let code = u8::try_from(sp.m_nSpecialAttType).ok().filter(|c| *c < 3)?;
            let table = tables.m_tblEffectData.get(usize::from(code))?;
            let index = table.GetRecordByCode(&sp.m_strSpecialAttCode)?.0 as u16;
            let effect = tables.effect_row(code, index)?;
            let (attacks, delay, element) = match code {
                1 => {
                    let f = tables.decode_force_effect(usize::from(index))?;
                    (f.m_bAttackable, f.m_fActDelay, f.m_nProperty)
                }
                _ => {
                    let s = tables.decode_skill_effect(code, usize::from(index))?;
                    (s.m_nAttackable == 1, s.m_fActDelay, combat.m_nProperty)
                }
            };
            let use_type = if attacks {
                Some(UseType::Attack)
            } else if effect.m_nContEffectType != -1 {
                Some(UseType::Lasting)
            } else if effect.m_nTempEffectType != -1 {
                Some(UseType::Moment)
            } else {
                None
            };
            Some(MonsterSkill {
                code,
                index,
                level: sp.m_nAttLv.clamp(0, 255) as u8,
                use_type,
                range: if sp.m_fSpecialRange == -1.0 { combat.m_fAttExt } else { sp.m_fSpecialRange },
                delay_ms: delay.max((1000 * sp.m_nMotiveTime) as f32).trunc(),
                element,
                motive: sp.m_nMotiveCondition,
                motive_value: sp.m_nMotiveValue,
                except: sp.m_nMotiveExceptionCondition,
                except_value: sp.m_nMotiveExceptionValue,
                dst: sp.m_nDstType,
                limit: sp.m_nLimitCount,
                probability: sp.m_nProbability,
            })
        });
        let skills = skills.collect();
        // A missing or a boss child ends the list (`.c:152935`).
        let children = lists
            .children
            .iter()
            .map_while(|(code, count)| {
                let index = tables.monster_index(code)?;
                let boss = tables.monster_combat_row(usize::from(index))?.m_bMonsterCondition == 1;
                (!boss).then_some((index, (*count).min(10)))
            })
            .collect();
        let emotions = lists
            .emotions
            .iter()
            .map(|(condition, class, code)| {
                (*condition as u8, *class as u8, atoi(code) as u16)
            })
            .collect();
        Some(Self { row, skills, children, emotions })
    }

    pub fn attacks_first(&self) -> bool {
        self.row.m_fEmoType > 5.0
    }

    pub fn short_rank_ms(&self) -> i64 {
        i64::from(self.row.m_nAPTime) * 1000
    }

    pub fn forget_ms(&self) -> i64 {
        i64::from(self.row.m_nAPReset) * 1000
    }
}

/// `CMonsterSkill`, the part that differs from monster to monster.
#[derive(Debug, Clone, Copy)]
pub struct SkillUse {
    pub last: i64,
    pub count: i32,
    /// `m_MinDmg`, `m_MaxDmg`: rolled once.
    pub af: [i32; 2],
}

/// Where a monster belongs.
#[derive(Debug, Clone, Default)]
pub struct Home {
    /// `m_pDumPosition`.
    pub dummy: Option<Arc<_dummy_position>>,
    /// Index of the dummy in `m_SpawnPlaceLive`.
    pub place: Option<usize>,
    /// `m_bRotateMonster`: stands still and looks this way.
    pub rotates: bool,
}

/// `MonsterSFContDamageToleracne`: the chance that a curse works; it falls with each one.
#[derive(Debug, Clone, Copy, Default)]
pub struct CurseChance {
    pub chance: f32,
    pub most: f32,
    pub last: u64,
}

impl CurseChance {
    pub fn alter(&mut self, by: f32) {
        self.chance = (self.chance + by).min(self.most).max(0.0);
    }
}

/// Damage contribution entry tracked by [`CLootingMgr`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct LootDamageEntry {
    pub player_slot: u16,
    pub player_serial: u32,
    pub total_damage: u32,
}

/// Native: `class CLootingMgr` (`Init` @ `0x1400F9AC0`, `PushDamage` @ `0x1400FA020`,
/// `GetLooter` @ `0x1400FA320`).
#[derive(Debug, Clone, Default)]
pub struct CLootingMgr {
    contributions: Vec<LootDamageEntry>,
}

impl CLootingMgr {
    /// Native: `CLootingMgr::Init` @ `0x1400F9AC0`.
    pub fn Init(&mut self) {
        self.contributions.clear();
    }

    /// Native: `CLootingMgr::PushDamage` @ `0x1400FA020`.
    pub fn PushDamage(&mut self, player_slot: u16, player_serial: u32, damage: u32) {
        if damage == 0 {
            return;
        }
        if let Some(entry) = self
            .contributions
            .iter_mut()
            .find(|c| c.player_slot == player_slot && c.player_serial == player_serial)
        {
            entry.total_damage = entry.total_damage.saturating_add(damage);
        } else if self.contributions.len() < 32 {
            self.contributions.push(LootDamageEntry {
                player_slot,
                player_serial,
                total_damage: damage,
            });
        }
    }

    /// Native: `CLootingMgr::GetLooter` @ `0x1400FA320`.
    /// Returns `(player_slot, player_serial)` of the highest total damage contributor.
    pub fn GetLooter(&self) -> Option<(u16, u32)> {
        self.contributions
            .iter()
            .max_by_key(|c| c.total_damage)
            .map(|c| (c.player_slot, c.player_serial))
    }

    #[inline]
    pub fn entries(&self) -> &[LootDamageEntry] {
        &self.contributions
    }
}
