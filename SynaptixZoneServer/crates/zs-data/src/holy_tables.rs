//! Everything the war for the holy stones reads: `Initialize/NewHolySystem.ini` (`LoadIni`,
//! `.c:268525`), `script/schedule.dat` (`.c:446100`), `script/HolyStoneKeepperQuest.dat`
//! (`.c:268556`) and `Initialize/EventLooting.ini`.

use crate::ini::IniDocument;
use crate::quest_tables::{quest_row, rows, QuestRow};
use crate::CaseSafeFs;

/// `EVENT_CODE` of a row of `schedule.dat` that belongs to the war.
const SCHEDULE_HOLY: i32 = 1;

/// The names in the order of the scene time index (`c_TempPair`, `.c:31814`).
const TERM_KEYS: [&str; 7] = [
    "HSS_SCENE_CHANGE_TERM",
    "HSS_SCENE_BATTLE_TERM",
    "HSS_SCENE_ATTACKABLE_KEEPER_TERM",
    "HSS_SCENE_DESATTACKABLE_KEEPER_TERM",
    "HSS_SCENE_CHAOS_KEEPER_TERM",
    "HSS_SCENE_BASE_MINIE_TERM",
    "HSS_SCENE_TOUCH_DOWN_ADD_TERM",
];
const TERM_DEFAULT: [u32; 7] =
    [600_000, 7_200_000, 1_800_000, 10_800_000, 3_000_000, 10_800_000, 3_600_000];
/// The values of the shipped `WorldInfo.ini`, for a server without that folder.
const STONE_HP_TIMES: [f32; 3] = [5.0, 8.0, 11.0];
const WEEKDAYS: [&str; 7] = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"];
/// Results in the order of `CRaceBuffByHolyQuest`: won with the ticket, won without, failed, lost.
const BUFF_KEYS: [&str; 4] = ["WinGetScaner", "WinEmptyScaner", "Fail", "Lose"];

/// `event_code` 0 of `schedule.dat`: the transport ships land or leave (`.c:446360`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ShipTime {
    /// Minute of the day.
    pub minute: u16,
    pub direct: u8,
    pub anchor: bool,
    /// Minutes from the landing until who stays aboard has to go.
    pub hurry_minutes: u32,
}

pub fn ship_times(vfs: &CaseSafeFs) -> Vec<ShipTime> {
    let mut out: Vec<ShipTime> = rows(vfs, "script/schedule.dat", 92, |row| {
        let at = |o: usize| crate::quest_tables::i32_at(row, o);
        (at(76) == 0).then(|| ShipTime {
            minute: (at(68) * 60 + at(72)).clamp(0, 1_439) as u16,
            direct: (at(80) & 1) as u8,
            anchor: at(84) != 0,
            hurry_minutes: at(88).max(0) as u32,
        })
    })
    .into_iter()
    .flatten()
    .collect();
    out.sort_by_key(|t| t.minute);
    out
}

/// One start or announcement of `schedule.dat`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct WarTime {
    pub hour: u8,
    pub minute: u8,
    /// `false`: the announcement one hour before.
    pub start: bool,
    /// 1 to 3.
    pub number: u8,
}

/// A line of `EventLooting.ini`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EventLoot {
    pub code: String,
    pub times: i32,
    pub range: u32,
    pub at_once: usize,
    pub delay_ms: u64,
}

impl Default for EventLoot {
    /// What the original uses for a code without a line (`.c:140577`).
    fn default() -> Self {
        Self { code: String::new(), times: 1, range: 400, at_once: 0xFFFF, delay_ms: 0 }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StonePlace {
    pub map: String,
    pub dummy: String,
    pub monster: String,
    pub race: u8,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HolyTables {
    /// Milliseconds of each part, per war of the day.
    pub terms: Vec<[u32; 7]>,
    pub times: Vec<WarTime>,
    pub free_mining: bool,
    /// The quest counts without the ticket item.
    pub mental_pass: bool,
    pub keeper_map: String,
    pub keeper_place: String,
    pub keeper_area: String,
    pub keeper_monster: String,
    pub first_keeper_hp_rate: u32,
    pub keeper_hp_rate: u32,
    pub mental_item: String,
    pub stones: Vec<StonePlace>,
    /// `[streak][result]`: skill code and level.
    pub race_buffs: Vec<[(String, u8); 4]>,
    pub portals: [String; 3],
    /// `[result][ticket]` for a win, a failure and a defeat; index 0 is with the ticket.
    pub points: [[i32; 2]; 3],
    pub ore_set: u32,
    pub ore_least: u32,
    /// Percent by weekday (0 = Sunday) and war.
    pub ore_percent: [[u32; 3]; 7],
    /// `CrystalHPMultiple_1` to `_3` of `WorldInfo.ini`: factor of the stones per war.
    pub stone_hp_times: [f32; 3],
    /// By race of the attacker.
    pub quests: Vec<QuestRow>,
    pub event_loot: Vec<EventLoot>,
}

impl Default for HolyTables {
    fn default() -> Self {
        Self::from_ini(&IniDocument::default())
    }
}

impl HolyTables {
    pub fn load(vfs: &CaseSafeFs) -> Self {
        let Ok(doc) = IniDocument::from_vfs(vfs, "Initialize/NewHolySystem.ini") else {
            tracing::warn!("NewHolySystem.ini could not be read: the war for the stones is off");
            return Self::default();
        };
        let mut out = Self::from_ini(&doc);
        out.times = rows(vfs, "script/schedule.dat", 92, |row| {
            let at = |o: usize| crate::quest_tables::i32_at(row, o);
            (at(76) == SCHEDULE_HOLY).then(|| WarTime {
                hour: at(68) as u8,
                minute: at(72) as u8,
                start: at(80) == 1,
                number: at(84) as u8,
            })
        })
        .into_iter()
        .flatten()
        .filter(|t| t.hour < 24 && t.minute < 60)
        .collect();
        // `..\\WorldInfo\\WorldInfo.ini` beside the data folder (`.c:266058`).
        let world = vfs.root().parent().map(|p| p.join("WorldInfo/WorldInfo.ini"));
        if let Some(raw) = world.and_then(|p| std::fs::read(p).ok()) {
            let world = IniDocument::parse(&String::from_utf8_lossy(&raw));
            let base = world.get_f32("Rule", "CrystalHPMultiple", 1.0);
            out.stone_hp_times = std::array::from_fn(|i| {
                let own = world.get_f32("Rule", &format!("CrystalHPMultiple_{}", i + 1), 0.0);
                [own, base, 1.0].into_iter().find(|v| *v > 0.0).unwrap_or(1.0)
            });
        }
        out.quests = rows(vfs, "script/HolyStoneKeepperQuest.dat", 2408, quest_row);
        out.event_loot = vfs
            .read_bytes("Initialize/EventLooting.ini")
            .map(|raw| String::from_utf8_lossy(&raw).lines().filter_map(event_loot).collect())
            .unwrap_or_default();
        out
    }

    fn from_ini(doc: &IniDocument) -> Self {
        let holy = |key: &str| doc.get_str("HolySystem", key).unwrap_or_default().to_string();
        let point = |key: &str, default| doc.get_i32("RaceBattlePoint", key, default);
        let wars = doc.get_i32("total_schedule_count", "schedule_count", 1).clamp(1, 24);
        Self {
            terms: (0..wars)
                .map(|i| {
                    let section = format!("Schedule_{i}");
                    std::array::from_fn(|k| doc.get_u32(&section, TERM_KEYS[k], TERM_DEFAULT[k]))
                })
                .collect(),
            times: Vec::new(),
            free_mining: doc.get_bool("HolyWarFreeMining", "FreeMining", false),
            mental_pass: doc.get_bool("HolySystem", "MentalPass", false),
            keeper_map: holy("KeeperCreateMap"),
            keeper_place: holy("KeeperCreateDummy"),
            keeper_area: holy("KeeperActiveDummy"),
            keeper_monster: holy("KeeperMonsterCode"),
            first_keeper_hp_rate: doc.get_u32("HolySystem", "FirstKeeperHPRate", 5),
            keeper_hp_rate: doc.get_u32("HolySystem", "KeeperHPRate", 20),
            mental_item: holy("HolyMental"),
            stones: (0..doc.get_i32("HolySystem", "StoneNum", 0).clamp(0, 3))
                .map(|i| StonePlace {
                    map: holy(&format!("StoneCreateMap{i}")),
                    dummy: holy(&format!("StoneCreateDummy{i}")),
                    monster: holy(&format!("StoneMonsterCode{i}")),
                    race: doc.get_i32("HolySystem", &format!("StoneMasterRace{i}"), i) as u8,
                })
                .collect(),
            race_buffs: (0..doc.get_i32("RaceBuff", "thCnt", 0).clamp(0, 8))
                .map(|i| {
                    BUFF_KEYS.map(|key| {
                        let line = doc.get_str("RaceBuff", &format!("{key}{i}"));
                        let mut words = line.unwrap_or_default().split_whitespace();
                        let code = words.next().unwrap_or_default().to_string();
                        (code, words.next().and_then(|w| w.parse().ok()).unwrap_or(1))
                    })
                })
                .collect(),
            portals: ["BellaDummyName", "CoraDummyName", "AccDummyName"].map(|key| {
                doc.get_str("PortalDummyName", key).unwrap_or_default().to_string()
            }),
            points: [
                // The key of the first value is misspelt in the original file and never read.
                [0, point("WinEmptyScaner", 3000)],
                [point("FailGetScaner", -1000), point("FailEmptyScaner", -2500)],
                [point("LoseGetScaner", -2000), point("LoseEmptyScaner", -5000)],
            ],
            ore_set: doc.get_u32("OreTotalAmount", "Set", 1),
            ore_least: doc.get_u32("OreTotalAmount", "Minset", 20),
            ore_percent: WEEKDAYS.map(|day| {
                std::array::from_fn(|i| {
                    doc.get_u32("OreTotalAmount", &format!("{day}_{}", i + 1), 100)
                })
            }),
            stone_hp_times: STONE_HP_TIMES,
            quests: Vec::new(),
            event_loot: Vec::new(),
        }
    }

    pub fn loot_of(&self, monster: &str) -> EventLoot {
        self.event_loot
            .iter()
            .find(|l| l.code.eq_ignore_ascii_case(monster))
            .cloned()
            .unwrap_or_default()
    }

    pub fn terms_of(&self, war: u8) -> [u32; 7] {
        let i = usize::from(war.saturating_sub(1));
        self.terms.get(i).or(self.terms.first()).copied().unwrap_or(TERM_DEFAULT)
    }
}

fn event_loot(line: &str) -> Option<EventLoot> {
    let mut words = line.split(';').next()?.split_whitespace();
    let code = words.next()?.to_string();
    let mut number = || words.next()?.parse::<u32>().ok();
    Some(EventLoot {
        code,
        times: number()? as i32,
        range: number()?.max(1),
        at_once: number()? as usize,
        delay_ms: u64::from(number()?),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn native_war_files_load() {
        let root = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .ancestors()
            .nth(3)
            .map(|p| p.join("RFO_AoP_415/Server/Zoneserver/RF_Bin"));
        let Some(vfs) = root.and_then(|r| CaseSafeFs::build(r).ok()) else { return };
        let t = HolyTables::load(&vfs);
        let starts: Vec<(u8, u8)> =
            t.times.iter().filter(|w| w.start).map(|w| (w.hour, w.number)).collect();
        assert_eq!(starts, [(6, 1), (14, 2), (22, 3)]);
        assert_eq!(t.times.len(), 6);
        assert_eq!(t.terms, [TERM_DEFAULT; 3]);
        assert_eq!(t.stones.len(), 3);
        assert_eq!(t.stones[2].dummy, "dh003");
        assert_eq!(t.race_buffs[2][0], ("AF1F3".to_string(), 3));
        assert_eq!(t.points, [[0, 0], [3000, 0], [1000, 0]]);
        assert_eq!(t.ore_percent[6], [100, 100, 500]);
        assert_eq!(t.loot_of("04B01").times, 2);
        assert_eq!(t.stone_hp_times, STONE_HP_TIMES);
        assert_eq!(t.quests[0].m_nConsContribution, 5000);
        assert!(t.mental_pass && !t.free_mining);
    }
}
