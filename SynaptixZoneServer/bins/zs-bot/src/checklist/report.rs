//! Live lines in the terminal and the Markdown report.

use std::fmt::Write as _;
use std::io::IsTerminal;
use std::path::Path;
use std::time::Duration;

use super::world::World;
use super::{Outcome, Row, SECTIONS};

fn tag(o: &Outcome) -> (&'static str, &'static str, &str) {
    match o {
        Outcome::Pass(note) => ("PASS", "\x1b[32m", note),
        Outcome::Fail(why) => ("FAIL", "\x1b[31m", why),
        Outcome::Skip(why) => ("SKIP", "\x1b[33m", why),
    }
}

pub fn line(at: usize, total: usize, row: &Row) {
    let (tag, color, note) = tag(&row.outcome);
    let (on, off) = if std::io::stdout().is_terminal() { (color, "\x1b[0m") } else { ("", "") };
    println!("[{at:>3}/{total}] {on}[{tag}]{off} {} ({} ms)", row.name, row.ms);
    if !note.is_empty() {
        println!("           {note}");
    }
}

fn count(rows: &[Row]) -> [usize; 3] {
    let mut n = [0; 3];
    for r in rows {
        n[match r.outcome {
            Outcome::Pass(_) => 0,
            Outcome::Fail(_) => 1,
            Outcome::Skip(_) => 2,
        }] += 1;
    }
    n
}

fn by_eye(row: &Row) -> Option<&str> {
    match &row.outcome {
        Outcome::Skip(why) => why.strip_prefix("needs eyes: "),
        _ => None,
    }
}

pub fn summary(rows: &[Row], took: Duration, world: &World) {
    let [pass, fail, skip] = count(rows);
    println!("\n== Summary ==");
    println!("PASS {pass}   FAIL {fail}   SKIP {skip}   total {}   {:.1} s", rows.len(), took.as_secs_f32());
    println!(
        "{} packets sent, {} received, {} lost",
        world.packets_sent, world.packets_received, world.lost_frames
    );
    for r in rows.iter().filter(|r| matches!(r.outcome, Outcome::Fail(_))) {
        println!("  FAIL {}. {}: {}", r.section, r.name, tag(&r.outcome).2);
    }
    if rows.iter().any(|r| by_eye(r).is_some()) {
        println!("Still needs eyes in the real client:");
        for r in rows {
            if let Some(why) = by_eye(r) {
                println!("  {}. {}: {why}", r.section, r.name);
            }
        }
    }
}

pub fn write(
    path: &Path,
    rows: &[Row],
    took: Duration,
    world: &World,
    section: Option<usize>,
) -> Result<(), String> {
    let [pass, fail, skip] = count(rows);
    let now = zs_sim::clock::c_time(zs_db::current_unix_u32()).unwrap_or_default();
    let mut t = String::from("# Automated playtest report\n\n");
    let _ = writeln!(
        t,
        "Written by `zs-bot checklist` on {:04}-{:02}-{:02} at {:02}:{:02}. Do not edit: every run replaces it.\n",
        now[5] + 1900, now[4] + 1, now[3], now[2], now[1]
    );
    if let Some(s) = section {
        let _ = writeln!(t, "**Only sections 1 and {s} were run.**\n");
    }
    let store = if world.uses_postgres() { "PostgreSQL test database" } else { "in memory" };
    let _ = writeln!(t, "| | |\n|---|---|");
    let _ = writeln!(t, "| Result | **{pass} PASS, {fail} FAIL, {skip} SKIP** of {} |", rows.len());
    let _ = writeln!(t, "| Time | {:.1} s |", took.as_secs_f32());
    let _ = writeln!(t, "| Database | {store} |");
    let _ = writeln!(
        t,
        "| Packets | {} sent, {} received, {} lost |\n",
        world.packets_sent, world.packets_received, world.lost_frames
    );
    t.push_str(
        "Three accounts (A game master, B normal Cora, C normal Accretia) play against the real server code \
with the shipped tables and maps, through a local TCP connection with VCAES. Long waits are skipped by moving \
the clock of the server, and some starting conditions (level, items, money, place) are set directly. \
**This does not test the original client**: what it draws or refuses to send is not seen here.\n",
    );
    let mut at = 0;
    for r in rows {
        if r.section != at {
            at = r.section;
            let _ = writeln!(t, "\n## {at}. {}\n\n| Status | Check | ms | Detail |\n|---|---|---|---|", SECTIONS[at]);
        }
        let (tag, _, note) = tag(&r.outcome);
        let note = note.replace('|', "\\|").replace('\n', " ");
        let _ = writeln!(t, "| {tag} | {} | {} | {note} |", r.name, r.ms);
    }
    t.push_str("\n## Still needs eyes in the real client\n\n");
    for r in rows {
        if let Some(why) = by_eye(r) {
            let _ = writeln!(t, "- **{}. {}**: {why}", r.section, r.name);
        }
    }
    std::fs::write(path, t).map_err(|e| format!("{}: {e}", path.display()))
}
