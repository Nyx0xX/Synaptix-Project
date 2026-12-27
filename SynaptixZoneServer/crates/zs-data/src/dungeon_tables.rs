//! Scripts of the battle dungeons: `Quest/Index.ini` and `Quest/*.txt`
//! (`CDarkHoleDungeonQuest::LoadDarkHoleQuest`, `.c:257795`; the commands `.c:262760-264560`).
//!
//! A script is a stream of words. `###` starts the quest, `##` a mission, `#` a job of it, and
//! `*` a command for the last one started. All other words are comments. Codes of monsters and
//! items are looked up here; names of map dummies stay names until the maps are known.

use std::collections::HashMap;

use crate::m4_tables::{GetItemTableCode, IsOverLapItem};
use crate::{CaseSafeFs, GameDataTables};

/// Table of the dungeon entry items (`BattleDungeonItem`).
pub const TABLE_DUNGEON: u8 = 23;
const END_OF_FILE: &str = "[END_OF_FILE]";
/// `TSVR_ADD_DARKHOLE_REWARD_RATE` scale and the top of the native roll (`.c:263103`).
const PROB_SCALE: f32 = 2_147_450_900.0;
const PROB_ALWAYS: u32 = 2_147_450_879;

/// `_react_obj`: what is placed or what is meant.
#[derive(Debug, Clone, PartialEq)]
pub enum DungeonObject {
    Monster(u16),
    /// A `monster_group`: one of them by chance.
    Group(Vec<u16>),
    Item { table: u8, index: u16 },
}

impl DungeonObject {
    pub fn is_monster(&self, index: u16) -> bool {
        match self {
            Self::Monster(m) => *m == index,
            Self::Group(list) => list.contains(&index),
            Self::Item { .. } => false,
        }
    }
}

/// `_react_area`: dummies of the map, one of them by chance. None of them for `-1`.
pub type DungeonArea = Vec<String>;

#[derive(Debug, Clone, PartialEq)]
pub struct DungeonSpawn {
    pub object: DungeonObject,
    pub count: u16,
    pub area: DungeonArea,
}

/// `__respawn_monster`.
#[derive(Debug, Clone, PartialEq)]
pub struct DungeonRespawn {
    pub spawn: DungeonSpawn,
    pub term_ms: u64,
    /// 0 or less: no limit.
    pub limit: i32,
    /// Starts only when an `inner` command calls this name.
    pub called_by: Option<String>,
}

/// What an `inner` or `respond` command does.
#[derive(Debug, Clone, PartialEq)]
pub enum DungeonAction {
    Spawn(DungeonSpawn),
    Message(String),
    CallRespawn(String),
}

/// `__change_monster`.
#[derive(Debug, Clone, PartialEq)]
pub struct DungeonChange {
    pub to: u16,
    pub percent: i32,
    pub description: Option<String>,
    pub complete_msg: Option<String>,
}

/// `_dh_job_setup`.
#[derive(Debug, Clone, PartialEq)]
pub struct DungeonJob {
    /// Hunt instead of take.
    pub hunt: bool,
    /// Item table; 255 for a monster or any item.
    pub table: u8,
    /// Monster or item record, `None` for any.
    pub record: Option<u16>,
    /// -1: every monster of the mission area.
    pub count: i32,
    pub portals: Vec<String>,
    pub description: String,
}

/// `byResultType`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DungeonResult {
    Complete,
    Portal,
    Next(usize),
    /// No `result_type`: the dungeon waits for the next mission.
    Wait,
}

/// `_dh_mission_setup`.
#[derive(Debug, Clone, PartialEq)]
pub struct DungeonMission {
    pub title: String,
    pub area: Option<String>,
    pub start_pos: String,
    pub gates: Vec<String>,
    /// One finished job is enough (`job_order OR`).
    pub any_job: bool,
    pub limit_ms: u64,
    pub result: DungeonResult,
    pub description: String,
    pub complete_msg: String,
    pub add_monsters: Vec<DungeonSpawn>,
    /// Item, amount, and the monsters that carry it (`None`: all).
    pub loot_items: Vec<(u8, u16, u32, DungeonObject)>,
    pub changes: Vec<DungeonChange>,
    pub inner: Vec<(DungeonArea, DungeonAction)>,
    /// Hunted monster and its answer.
    pub responds: Vec<(u16, DungeonAction)>,
    pub respawns: Vec<DungeonRespawn>,
    /// Object, seconds and message.
    pub add_time: Vec<(DungeonObject, i32, Option<String>)>,
    pub jobs: Vec<DungeonJob>,
    result_type: u8,
    next: Option<String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct DungeonItem {
    pub table: u8,
    pub index: u16,
    pub dur: u32,
    /// Of `rand() << 16 + rand()`.
    pub give_percent: u32,
}

/// `_dh_reward_sub_setup`.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct DungeonReward {
    pub items: Vec<DungeonItem>,
    pub exp: f64,
    pub pvp: i32,
    pub dalant: i32,
}

/// `_dh_quest_setup`.
#[derive(Debug, Clone, PartialEq)]
pub struct DungeonQuest {
    pub title: String,
    pub party_only: bool,
    pub max_member: i32,
    pub map: String,
    pub start: usize,
    pub level_min: i32,
    pub level_max: i32,
    pub description: String,
    /// Of the player who opened the dungeon, and of the others.
    pub reward_one: DungeonReward,
    pub reward_other: DungeonReward,
    pub missions: Vec<DungeonMission>,
    start_title: String,
    blocks: HashMap<String, Vec<String>>,
    groups: HashMap<String, Vec<u16>>,
}

/// Splits like `strFILE::word`. The Korean text is only used to compare names, so every byte
/// becomes one character.
struct Words<'a>(std::slice::Split<'a, u8, fn(&u8) -> bool>);

impl<'a> Words<'a> {
    fn new(text: &'a [u8]) -> Self {
        let blank: fn(&u8) -> bool = |b| matches!(b, b' ' | b'\n' | b'\t' | b'\r');
        Self(text.split(blank))
    }

    fn next(&mut self) -> Result<String, String> {
        self.0
            .find(|w| !w.is_empty())
            .map(|w| w.iter().map(|b| char::from(*b)).collect())
            .ok_or_else(|| "unexpected end of file".to_string())
    }

    /// `atoi`.
    fn int(&mut self) -> Result<i32, String> {
        let word = self.next()?;
        let digits = word
            .char_indices()
            .take_while(|(i, c)| c.is_ascii_digit() || (*i == 0 && matches!(c, '-' | '+')))
            .count();
        Ok(word[..digits].parse().unwrap_or(0))
    }

    /// `atof`.
    fn real(&mut self) -> Result<f64, String> {
        let word = self.next()?;
        Ok((0..=word.len())
            .rev()
            .filter_map(|n| word.get(..n))
            .find_map(|s| s.parse().ok())
            .unwrap_or(0.0))
    }
}

fn code16(words: &mut Words<'_>) -> Result<String, String> {
    let word = words.next()?;
    if word.chars().count() > 16 {
        return Err(format!("text code too long: {word}"));
    }
    Ok(word)
}

impl DungeonQuest {
    fn new(title: String) -> Self {
        Self {
            title,
            party_only: false,
            max_member: 8,
            map: String::new(),
            start: 0,
            level_min: 0,
            level_max: 0,
            description: "NO DATA".to_string(),
            reward_one: DungeonReward::default(),
            reward_other: DungeonReward::default(),
            missions: Vec::new(),
            start_title: String::new(),
            blocks: HashMap::new(),
            groups: HashMap::new(),
        }
    }

    fn monster(t: &GameDataTables, code: &str) -> Result<u16, String> {
        t.find_monster_record_by_code(code)
            .map(|m| m.m_dwIndex as u16)
            .ok_or_else(|| format!("no monster {code}"))
    }

    fn item(t: &GameDataTables, code: &str) -> Result<(u8, u16), String> {
        GetItemTableCode(code)
            .and_then(|table| {
                let (_, row) = t.m_tblItemData.get(usize::from(table))?.GetRecordByCode(code)?;
                Some((table, u32::from_le_bytes(row.get(..4)?.try_into().ok()?) as u16))
            })
            .ok_or_else(|| format!("no item {code}"))
    }

    /// `GetReactObject` (`.c:264332`). The event word when it is none of the three kinds.
    fn object(
        &self,
        t: &GameDataTables,
        words: &mut Words<'_>,
    ) -> Result<Result<DungeonObject, String>, String> {
        let kind = words.next()?;
        Ok(Ok(match kind.as_str() {
            "monster:" => DungeonObject::Monster(Self::monster(t, &words.next()?)?),
            "m_group:" => {
                let name = words.next()?;
                let group = self.groups.get(&name).ok_or_else(|| format!("no group {name}"))?;
                DungeonObject::Group(group.clone())
            }
            "item:" => {
                let (table, index) = Self::item(t, &words.next()?)?;
                DungeonObject::Item { table, index }
            }
            _ => return Ok(Err(kind)),
        }))
    }

    /// `GetReactArea` (`.c:264430`).
    fn area(&self, words: &mut Words<'_>, may_be_open: bool) -> Result<DungeonArea, String> {
        let (kind, name) = (words.next()?, words.next()?);
        if name == "-1" && may_be_open {
            return Ok(Vec::new());
        }
        match kind.as_str() {
            "dummy:" => Ok(vec![name]),
            "block:" => {
                self.blocks.get(&name).cloned().ok_or_else(|| format!("no block {name}"))
            }
            _ => Err(format!("unknown area {kind} {name}")),
        }
    }

    fn spawn(&self, t: &GameDataTables, words: &mut Words<'_>) -> Result<DungeonSpawn, String> {
        let object = self.object(t, words)?.map_err(|w| format!("unknown object {w}"))?;
        let count = words.int()? as u16;
        Ok(DungeonSpawn { object, count, area: self.area(words, false)? })
    }

    /// The part that `inner` and `respond` have in common.
    fn action(
        &self,
        t: &GameDataTables,
        words: &mut Words<'_>,
        respond: bool,
    ) -> Result<DungeonAction, String> {
        match self.object(t, words)? {
            Ok(object) => {
                let count = words.int()? as u16;
                let area = self.area(words, respond)?;
                Ok(DungeonAction::Spawn(DungeonSpawn { object, count, area }))
            }
            Err(kind) if kind == "msg:" => {
                Ok(DungeonAction::Message(words.next()?.chars().take(16).collect()))
            }
            Err(kind) if kind == "respawn_monster:" && !respond => {
                Ok(DungeonAction::CallRespawn(words.next()?.chars().take(32).collect()))
            }
            Err(kind) => Err(format!("unknown action {kind}")),
        }
    }

    fn quest_command(
        &mut self,
        t: &GameDataTables,
        key: &str,
        words: &mut Words<'_>,
    ) -> Result<(), String> {
        match key {
            "membership_party" => self.party_only = words.int()? != 0,
            "member_num" => self.max_member = words.int()?,
            "use_map" => self.map = words.next()?,
            "start_mission" => self.start_title = words.next()?,
            "limit_lv_min" => self.level_min = words.int()?,
            "limit_lv_max" => self.level_max = words.int()?,
            "dummy_block" => {
                let (block, dummy) = (words.next()?, words.next()?);
                self.blocks.entry(block).or_default().push(dummy);
            }
            "monster_group" => {
                let (group, code) = (words.next()?, words.next()?);
                let monster = Self::monster(t, &code)?;
                self.groups.entry(group).or_default().push(monster);
            }
            "reward_item" | "reward_exp" | "reward_pvp" | "reward_dalant" => {
                let one = words.next()? == "one";
                let reward = if one { &mut self.reward_one } else { &mut self.reward_other };
                match key {
                    "reward_exp" => reward.exp = words.real()?,
                    "reward_pvp" => reward.pvp = words.int()?,
                    "reward_dalant" => reward.dalant = words.int()?,
                    _ => {
                        let (table, index) = Self::item(t, &words.next()?)?;
                        let count = words.int()?.min(99);
                        let prob = words.real()? as f32;
                        if !(0.0..=1.0).contains(&prob) {
                            return Err(format!("reward chance {prob}"));
                        }
                        let dur = if IsOverLapItem(table) {
                            count as u32
                        } else {
                            t.GetItemDurPoint(table, index)
                        };
                        // The rate only counts when it lifts the chance above 1 (`.c:263099`).
                        let sure = prob * t.server_rate_ini.DarkHoleRewardRate > 1.0;
                        let give_percent =
                            if sure { PROB_ALWAYS } else { (prob * PROB_SCALE) as i32 as u32 };
                        reward.items.push(DungeonItem { table, index, dur, give_percent });
                    }
                }
            }
            "description" => self.description = code16(words)?,
            _ => return Err(format!("unknown quest command {key}")),
        }
        Ok(())
    }

    fn mission_command(
        &self,
        t: &GameDataTables,
        ms: &mut DungeonMission,
        key: &str,
        words: &mut Words<'_>,
    ) -> Result<(), String> {
        match key {
            "area" => ms.area = Some(words.next()?),
            "start_pos" => ms.start_pos = words.next()?,
            "gate_pos" => ms.gates.push(words.next()?),
            "job_order" => {
                ms.any_job = match words.next()?.as_str() {
                    "AND" => false,
                    "OR" => true,
                    other => return Err(format!("job order {other}")),
                }
            }
            "lim_time_sec" => ms.limit_ms = 1000 * words.int()?.max(0) as u64,
            "result_type" => {
                ms.result_type = match words.next()?.as_str() {
                    "COMPLETE" => 0,
                    "PORTAL" => 1,
                    "NEXT" => 2,
                    other => return Err(format!("result type {other}")),
                }
            }
            "result_contents" => ms.next = Some(words.next()?),
            "description" => ms.description = code16(words)?,
            "complete_msg" => ms.complete_msg = code16(words)?,
            "loot_item" => {
                let (table, index) = Self::item(t, &words.next()?)?;
                let count = words.int()?;
                let object = self.object(t, words)?.map_err(|w| format!("unknown object {w}"))?;
                if count <= 0 {
                    return Err("loot item without a number".to_string());
                }
                ms.loot_items.push((table, index, count as u32, object));
            }
            "add_monster" => ms.add_monsters.push(self.spawn(t, words)?),
            "respawn_monster" => {
                let spawn = self.spawn(t, words)?;
                if words.next()? != "term:" {
                    return Err("respawn without term:".to_string());
                }
                let term_ms = 1000 * words.int()?.max(0) as u64;
                if words.next()? != "lim:" {
                    return Err("respawn without lim:".to_string());
                }
                let limit = words.int()?;
                ms.respawns.push(DungeonRespawn { spawn, term_ms, limit, called_by: None });
            }
            "respawn_monster_option" => {
                let (_, _, name) = (words.next()?, words.next()?, words.next()?);
                let last = ms.respawns.last_mut().ok_or("option without respawn_monster")?;
                last.called_by = Some(name);
            }
            "change_monster" => {
                let _from = Self::monster(t, &words.next()?)?;
                let to = Self::monster(t, &words.next()?)?;
                let percent = words.int()?;
                ms.changes.push(DungeonChange {
                    to,
                    percent,
                    description: None,
                    complete_msg: None,
                });
            }
            "if" => {
                let (what, run) = (words.next()?, words.next()?);
                let last = ms.changes.last_mut().filter(|_| what == "change_monster");
                let last = last.ok_or("if without change_monster")?;
                match run.as_str() {
                    "description" => last.description = Some(code16(words)?),
                    "complete_msg" => last.complete_msg = Some(code16(words)?),
                    other => return Err(format!("if {other}")),
                }
            }
            "inner" => {
                let area = self.area(words, false)?;
                ms.inner.push((area, self.action(t, words, false)?));
            }
            "respond" => {
                if words.next()? != "hunt:" {
                    return Err("respond without hunt:".to_string());
                }
                let monster = Self::monster(t, &words.next()?)?;
                ms.responds.push((monster, self.action(t, words, true)?));
            }
            "add_time" => {
                let object = self.object(t, words)?.map_err(|w| format!("unknown object {w}"))?;
                words.next()?;
                let seconds = words.int()?;
                words.next()?;
                let msg = code16(words)?;
                ms.add_time.push((object, seconds, (msg != "-1").then_some(msg)));
            }
            _ => return Err(format!("unknown mission command {key}")),
        }
        Ok(())
    }

    fn job_command(
        t: &GameDataTables,
        job: &mut DungeonJob,
        key: &str,
        words: &mut Words<'_>,
    ) -> Result<(), String> {
        match key {
            "type" => {
                job.hunt = match words.next()?.as_str() {
                    "TAKE" => false,
                    "HUNT" => true,
                    other => return Err(format!("job type {other}")),
                }
            }
            "contents" => {
                let word = words.next()?;
                (job.table, job.record) = match (word.as_str(), job.hunt) {
                    ("ANY", _) => (255, None),
                    (code, true) => (255, Some(Self::monster(t, code)?)),
                    (code, false) => {
                        let (table, index) = Self::item(t, code)?;
                        (table, Some(index))
                    }
                };
            }
            "count" => {
                job.count = words.int()?;
                if job.count < 1 && !(job.count == -1 && job.hunt) {
                    return Err(format!("job count {}", job.count));
                }
            }
            "react_type" => {
                if words.next()? != "PORTAL" {
                    return Err("job react type".to_string());
                }
            }
            "react_contents" => job.portals.push(words.next()?),
            "description" => job.description = code16(words)?,
            _ => return Err(format!("unknown job command {key}")),
        }
        Ok(())
    }

    /// `CDarkHoleDungeonQuestSetup::SetupQuest` (`.c:261377`).
    pub fn parse(t: &GameDataTables, text: &[u8]) -> Result<Self, String> {
        let mut words = Words::new(text);
        let mut quest: Option<Self> = None;
        loop {
            let word = words.next()?;
            if word.starts_with(END_OF_FILE) {
                break;
            }
            match (word.as_str(), quest.as_mut()) {
                ("###", _) => quest = Some(Self::new(words.next()?)),
                ("##", Some(q)) => q.missions.push(DungeonMission::new(words.next()?)),
                ("#", Some(q)) => {
                    words.next()?;
                    let mission = q.missions.last_mut().ok_or("job without a mission")?;
                    mission.jobs.push(DungeonJob {
                        hunt: false,
                        table: 255,
                        record: None,
                        count: 0,
                        portals: Vec::new(),
                        description: "NO DATA".to_string(),
                    });
                }
                ("*", Some(q)) => {
                    let key = words.next()?;
                    match q.missions.pop() {
                        None => q.quest_command(t, &key, &mut words)?,
                        Some(mut ms) => {
                            match ms.jobs.last_mut() {
                                Some(job) => Self::job_command(t, job, &key, &mut words)?,
                                None => q.mission_command(t, &mut ms, &key, &mut words)?,
                            }
                            q.missions.push(ms);
                        }
                    }
                }
                _ => {}
            }
        }
        let mut quest = quest.ok_or("no quest")?;
        quest.finish()?;
        Ok(quest)
    }

    /// `_LastCheckScipt` (`.c:261755`), as far as it needs no map.
    fn finish(&mut self) -> Result<(), String> {
        let titles: Vec<String> = self.missions.iter().map(|m| m.title.clone()).collect();
        let find = |title: &str| {
            titles.iter().position(|t| t == title).ok_or_else(|| "no such mission".to_string())
        };
        self.start = find(&self.start_title).map_err(|_| "no start mission")?;
        for ms in &mut self.missions {
            ms.result = match ms.result_type {
                0 => DungeonResult::Complete,
                1 => DungeonResult::Portal,
                2 => DungeonResult::Next(find(ms.next.as_deref().unwrap_or_default())?),
                _ => DungeonResult::Wait,
            };
            if ms.limit_ms == 0 {
                return Err("mission without a time limit".to_string());
            }
            if ms.start_pos.is_empty() {
                return Err("mission without a start position".to_string());
            }
        }
        Ok(())
    }
}

impl DungeonMission {
    fn new(title: String) -> Self {
        Self {
            title,
            area: None,
            start_pos: String::new(),
            gates: Vec::new(),
            any_job: false,
            limit_ms: 0,
            result: DungeonResult::Wait,
            description: "NO DATA".to_string(),
            complete_msg: "NO DATA".to_string(),
            add_monsters: Vec::new(),
            loot_items: Vec::new(),
            changes: Vec::new(),
            inner: Vec::new(),
            responds: Vec::new(),
            respawns: Vec::new(),
            add_time: Vec::new(),
            jobs: Vec::new(),
            result_type: u8::MAX,
            next: None,
        }
    }
}

/// The dungeon of every record of `BattleDungeonItem.dat`. The original stops when a script is
/// wrong; here that dungeon stays closed and the log says why.
pub fn load_dungeon_quests(vfs: &CaseSafeFs, t: &GameDataTables) -> Vec<Option<DungeonQuest>> {
    let Some(items) = t.m_tblItemData.get(usize::from(TABLE_DUNGEON)) else {
        return Vec::new();
    };
    let Ok(index) = vfs.read_bytes("Quest/Index.ini") else {
        return Vec::new();
    };
    let index = String::from_utf8_lossy(&index).into_owned();
    let script_of = |code: &str| {
        index
            .lines()
            .filter_map(|line| line.split_once('='))
            .find(|(key, _)| key.trim().eq_ignore_ascii_case(code))
            .map_or("default", |(_, name)| name.trim())
    };
    (0..items.record_count())
        .map(|i| {
            let code = t.item_code(TABLE_DUNGEON, i as u16)?;
            let name = script_of(&code);
            let text = vfs.read_bytes(&format!("Quest/{name}.txt")).map_err(|e| e.to_string());
            match text.and_then(|text| DungeonQuest::parse(t, &text)) {
                Ok(quest) => Some(quest),
                Err(error) => {
                    tracing::warn!(item = code, script = name, error, "dungeon stays closed");
                    None
                }
            }
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_script_is_read_word_by_word() {
        let text = b"### Q ;note\n* membership_party 1 : x\n* use_map Dungeon04\n* start_mission M1\n\
            * reward_exp one 12.5 : x\n## M1 text\n;* area dq\n* start_pos dpstart\n\
            * lim_time_sec 60\n* result_type NEXT\n* result_contents M2\n# J\n* type HUNT\n\
            * contents ANY : x\n* count 220\n## M2\n* start_pos dpstart\n* lim_time_sec 30\n\
            * result_type COMPLETE\n* complete_msg a49\n[END_OF_FILE]\t\n";
        let q = DungeonQuest::parse(&GameDataTables::default(), text).unwrap();
        assert!(q.party_only && q.max_member == 8 && q.start == 0);
        assert_eq!((q.map.as_str(), q.reward_one.exp), ("Dungeon04", 12.5));
        assert_eq!(q.missions[0].result, DungeonResult::Next(1));
        assert_eq!((q.missions[0].area.as_ref(), q.missions[0].limit_ms), (None, 60_000));
        assert_eq!((q.missions[0].jobs[0].hunt, q.missions[0].jobs[0].count), (true, 220));
        assert_eq!(q.missions[1].complete_msg, "a49");
        assert!(DungeonQuest::parse(&GameDataTables::default(), b"### Q\n* use_map X").is_err());
    }
}
