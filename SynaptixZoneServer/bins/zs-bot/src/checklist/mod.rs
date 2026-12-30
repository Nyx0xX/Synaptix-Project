//! Plays `docs/audit/PLAYTEST_CHECKLIST_E2E.md` with three accounts and shows the result live.
//!
//! `cargo run --release --manifest-path bins/zs-bot/Cargo.toml -- checklist`

mod report;
mod s1_lobby;
mod s2_movement;
mod s3_combat;
mod s4_items;
mod s5_economy;
mod s6_social;
mod s7_race;
mod s8_rest;
mod tools;
pub mod world;

use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::PathBuf;
use std::time::Instant;

use world::{Options, World};

/// What one check found out.
pub enum Outcome {
    Pass(String),
    Fail(String),
    /// Not done, with the reason.
    Skip(String),
}

pub type Check = Result<String, String>;

pub enum Test {
    Run(fn(&mut World) -> Check),
    /// Only a person in front of the real client can see this.
    Eyes(&'static str),
}

pub struct Item {
    pub section: usize,
    pub name: &'static str,
    pub test: Test,
}

pub struct Row {
    pub section: usize,
    pub name: &'static str,
    pub outcome: Outcome,
    pub ms: u128,
}

pub const SECTIONS: [&str; 9] = [
    "",
    "Login, lobby, spawn and saved interface",
    "Movement, booster, collision and portals",
    "Combat, force, skill, buffs and progression",
    "Equipment, set items, upgrade and consumables",
    "Economy: shop, bank, trade, mail and auction",
    "Social: chat, party, buddy, guild and quests",
    "Race specials, mining, war and staff",
    "Stage 7: everything that was still missing",
];

pub fn run(name: &'static str, f: fn(&mut World) -> Check) -> (&'static str, Test) {
    (name, Test::Run(f))
}

pub fn eyes(name: &'static str, why: &'static str) -> (&'static str, Test) {
    (name, Test::Eyes(why))
}

/// Turns a condition into a check with a reason.
pub fn ensure(good: bool, why: impl FnOnce() -> String) -> Result<(), String> {
    if good {
        Ok(())
    } else {
        Err(why())
    }
}

fn items() -> Vec<Item> {
    let all = [s1_lobby::items(), s2_movement::items(), s3_combat::items(), s4_items::items(), s5_economy::items(), s6_social::items(), s7_race::items(), s8_rest::items()];
    let numbered = all.into_iter().enumerate();
    numbered
        .flat_map(|(i, list)| {
            list.into_iter().map(move |(name, test)| Item { section: i + 1, name, test })
        })
        .collect()
}

pub struct Settings {
    pub world: Options,
    pub report: PathBuf,
    /// Only this section; the logins of section 1 always run.
    pub section: Option<usize>,
}

/// Runs the checklist; `true` when nothing failed.
pub fn play(set: &Settings) -> Result<bool, String> {
    println!("Loading tables and maps ...");
    let start = Instant::now();
    let mut world = World::open(&set.world)?;
    println!("Server ready in {:.1} s", start.elapsed().as_secs_f32());
    let list: Vec<Item> = items()
        .into_iter()
        .filter(|i| i.section == 1 || set.section.is_none_or(|s| s == i.section))
        .collect();
    let total = list.len();
    let mut rows = Vec::with_capacity(total);
    let mut section = 0;
    // A panic is a failed check; the text goes into the report, not between the lines.
    let old_hook = std::panic::take_hook();
    std::panic::set_hook(Box::new(|_| {}));
    for (at, item) in list.into_iter().enumerate() {
        if item.section != section {
            section = item.section;
            println!("\n== {section}. {} ==", SECTIONS[section]);
        }
        let begin = Instant::now();
        let outcome = match item.test {
            Test::Eyes(why) => Outcome::Skip(format!("needs eyes: {why}")),
            Test::Run(f) => match catch_unwind(AssertUnwindSafe(|| f(&mut world))) {
                Ok(Ok(note)) => Outcome::Pass(note),
                Ok(Err(why)) => match why.strip_prefix("skip: ") {
                    Some(why) => Outcome::Skip(why.to_string()),
                    None => Outcome::Fail(why),
                },
                Err(panic) => {
                    let text = panic
                        .downcast_ref::<String>()
                        .cloned()
                        .or_else(|| panic.downcast_ref::<&str>().map(|s| s.to_string()));
                    Outcome::Fail(format!("panic: {}", text.unwrap_or_default()))
                }
            },
        };
        let row = Row { section, name: item.name, outcome, ms: begin.elapsed().as_millis() };
        report::line(at + 1, total, &row);
        rows.push(row);
    }
    std::panic::set_hook(old_hook);
    report::summary(&rows, start.elapsed(), &world);
    report::write(&set.report, &rows, start.elapsed(), &world, set.section)?;
    println!("Report: {}", set.report.display());
    Ok(!rows.iter().any(|r| matches!(r.outcome, Outcome::Fail(_))))
}
