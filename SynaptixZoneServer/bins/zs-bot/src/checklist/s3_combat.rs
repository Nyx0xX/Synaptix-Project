//! Section 3: combat, force, skill, buffs and progression.

use zs_world::wall_edits::CRAG_MINE_GATE_WALKS;

use super::world::{b, Bytes, Res, World, A, B, C};
use super::{ensure, eyes, run, Check, Test};

/// Forces by their place in `Force.dat`; these first rows are for Cora.
const CELERITY: u16 = 0;
const VELOCITY: u16 = 5;
const REVIVAL: u16 = 11;
const PRISM: u16 = 24;
const FIRE_WALL: u16 = 25;
const FLASH_BEAM: u16 = 27;
/// `m_nType` of a staff.
pub const STAFF: i32 = 9;

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Target: a healthy monster shows 100 %, an NPC is accepted", target),
        run("Normal attack: every hit lands, damage before death", normal_attack),
        run("Attack force; without a staff it is refused", attack_force),
        run("Area forces (groups 4 and 6) hit several monsters", area_force),
        run("Velocity: faster, right-click cancel, cast again (bug 3)", velocity),
        run("Celerity gives Celerity, a short effect ends by itself", effect_ends),
        run("Aura and cancel by the class skill list", class_skill),
        run("10 monsters: EXP, mastery and loot", hunt),
        run("Loot: a box is taken from the ground once", loot),
        run("HP, FP and SP come back, faster while sitting", recovery),
        run("Killed by a monster, back at the start point", death),
        run("Revival force on a dead player", revival),
        run("Level limit 50 holds, %lv 75 lifts it for staff", level_limit),
        run("Siege mode: refused without a kit, opens in 2 s, shoots", siege),
        eyes("Icons, damage numbers and effects look right", "buff icons, HP bar, death animation"),
    ]
}

/// A place in the field without a town.
pub fn field(w: &World) -> Res<(u16, [f32; 3])> {
    Ok((w.map_index("resources")?, CRAG_MINE_GATE_WALKS[0].1))
}

fn to_field(w: &mut World, who: usize) -> Res<()> {
    let (map, pos) = field(w)?;
    w.pm(who).m_bNeverDie = true;
    w.place(who, map, pos)
}

pub fn select(w: &mut World, who: usize, id: u8, index: u16, serial: u32) -> Res<Vec<u8>> {
    w.ask(who, (13, 26), b().u8(0).u8(id).u16(index).u32(serial), (13, 27))
}

fn target(w: &mut World) -> Check {
    w.grow(B, 50)?;
    to_field(w, B)?;
    let m = w.monster(B, "00200", [30.0, 0.0])?;
    let serial = w.sim.monsters[usize::from(m)].m_dwObjSerial;
    let got = select(w, B, 1, m, serial)?;
    ensure(got.b(0) == 0 && got.w(7) == 10_000, || format!("code {}, HP rate {}", got.b(0), got.w(7)))?;
    let map = w.p(B).m_wMapIndex;
    let npc = w.sim.m_Npcs.iter().position(|n| n.m_wMapIndex == map).ok_or("no NPC on this map")?;
    let (index, serial, pos) = {
        let n = &w.sim.m_Npcs[npc];
        (n.m_wSlotIndex, n.m_dwSerial, n.m_fCurPos)
    };
    w.place(B, map, pos)?;
    let got = select(w, B, 2, index, serial)?;
    ensure(got.b(0) == 0, || format!("NPC: code {}", got.b(0)))?;
    to_field(w, B)?;
    Ok(format!("monster 10,000 of 10,000; NPC rate {}", got.w(7)))
}

fn normal_attack(w: &mut World) -> Check {
    w.empty_bag(B);
    w.arm(B, 0).or_else(|_| w.arm(B, 1))?;
    let m = w.monster(B, "00200", [15.0, 0.0])?;
    let hits = w.slay(B, m, 0xFFFF)?;
    let order: Vec<_> = w.bots[B].inbox.iter().map(|f| (f.type0, f.type1)).collect();
    let at = |op| order.iter().position(|o| *o == op);
    let (hit, gone) = (at((5, 7)), at((3, 24)));
    ensure(hit.is_some() && hit < gone, || format!("order of the packets: {order:?}"))?;
    Ok(format!("dead after {hits} attacks"))
}

/// `[5, 3]`. Gives the refusal, or the number of targets that were hit.
fn cast(w: &mut World, force: u16, m: u16) -> Res<Result<u8, i8>> {
    let serial = w.learn(B, force)?;
    let to = w.sim.monsters[usize::from(m)].m_fCurPos;
    w.heal(B);
    let body = b().u8(1).u16(m).i16(to[0]).i16(to[2]).u16(serial).none(4);
    w.send(B, (5, 3), body)?;
    if let Some(no) = w.got(B, (5, 6)) {
        return Ok(Err(no.b(0) as i8));
    }
    let hit = w.need(B, (5, 9))?;
    w.skip(30_000);
    Ok(Ok(hit.b(14)))
}

fn attack_force(w: &mut World) -> Check {
    let m = w.monster(B, "00200", [20.0, 0.0])?;
    let wrong = cast(w, PRISM, m)?;
    ensure(wrong.is_err(), || "a force works without a staff".to_string())?;
    w.arm(B, STAFF)?;
    w.skip(30_000);
    let hit = cast(w, PRISM, m)?;
    ensure(hit.is_ok(), || format!("with a staff: {hit:?}"))?;
    Ok(format!("without a staff: code {}", wrong.err().unwrap_or(0)))
}

fn area_force(w: &mut World) -> Check {
    let mut note = Vec::new();
    for (name, force) in [("Fire Wall", FIRE_WALL), ("Flash Beam", FLASH_BEAM)] {
        let mut first = 0;
        for i in 0..5u8 {
            first = w.monster(B, "00200", [20.0 + 4.0 * f32::from(i), 0.0])?;
        }
        let hit = cast(w, force, first)?.map_err(|c| format!("{name}: code {c}"))?;
        ensure(hit >= 3, || format!("{name} hit only {hit}"))?;
        note.push(format!("{name}: {hit} targets"));
    }
    Ok(note.join(", "))
}

fn velocity(w: &mut World) -> Check {
    w.meet(A, B)?;
    let before = w.p(B).calc_add_speed();
    for _ in 0..2 {
        w.heal(B);
        w.skip(5_000);
        let code = w.force(B, VELOCITY, B)?;
        ensure(code == 0, || format!("cast refused, code {code}"))?;
        let add = w.need(B, (17, 10))?;
        let fast = w.p(B).calc_add_speed();
        ensure(fast > before, || format!("speed {before} -> {fast}"))?;
        ensure(add.w(3) == 1080, || format!("{} s, expected 1080", add.w(3)))?;
        w.second();
        w.send(B, (17, 110), b().u8(1).u8(0).u16(VELOCITY).u32(0x8005))?;
        let gone = w.need(B, (17, 11))?;
        ensure(gone.w(0) == add.w(1), || format!("code {:#x} added, {:#x} removed", add.w(1), gone.w(0)))?;
        // The others are told once per second.
        w.second();
        w.need(A, (17, 17)).map_err(|_| "A does not see the end")?;
        ensure(w.p(B).calc_add_speed() == before, || "still fast after the cancel".to_string())?;
    }
    Ok("level 7, 1080 s, cancelled and cast again".to_string())
}

fn effect_ends(w: &mut World) -> Check {
    w.heal(B);
    w.skip(5_000);
    let code = w.force(B, CELERITY, B)?;
    ensure(code == 0, || format!("Celerity refused, code {code}"))?;
    let list = w.buffs(B);
    ensure(list.contains(&(1, CELERITY)) && !list.contains(&(1, CELERITY + 1)), || format!("effects {:?}", w.buffs(B)))?;
    let slot = usize::from(w.slot(B));
    for e in w.sim.players[slot].m_SFCont.iter_mut().flatten().filter(|e| e.m_bExist) {
        e.m_dwStartSec -= u32::from(e.m_wDurSec);
    }
    w.second();
    ensure(w.buffs(B).is_empty(), || "the effect did not end".to_string())?;
    w.heal(B);
    let code = w.force(B, CELERITY, B)?;
    ensure(code == 0, || format!("cast again: code {code}"))?;
    Ok(String::new())
}

/// Vision, a class skill of the Cora warrior.
const VISION: u16 = 42;

fn class_skill(w: &mut World) -> Check {
    let refused = w.skill(B, true, VISION, B)?;
    ensure(refused != 0, || "a skill of another class works".to_string())?;
    w.set_class(B, "CWF1")?;
    w.heal(B);
    w.skip(20_000);
    let code = w.skill(B, true, VISION, B)?;
    ensure(code == 0, || format!("own class skill: code {code}"))?;
    ensure(w.buffs(B).contains(&(2, VISION)), || format!("effects {:?}", w.buffs(B)))?;
    w.set_class(B, "CFB0")?;
    Ok(format!("other class: code {refused}"))
}

fn hunt(w: &mut World) -> Check {
    w.set_class(B, "CWB0")?;
    to_field(w, B)?;
    w.arm(B, 0).or_else(|_| w.arm(B, 1))?;
    w.pm(B).m_byMaxLevel = 60;
    w.pm(B).m_StatCum = [1_000; 80];
    let (exp, mastery) = (w.p(B).m_dExp, w.p(B).m_StatCum);
    let code = w.monster_of_level(50.0)?;
    let boxes = |w: &World| w.sim.m_ItemBoxes.iter().filter(|x| x.m_bLive).count();
    let before = boxes(w);
    let mut seen = 0;
    for _ in 0..10 {
        let m = w.monster(B, &code, [15.0, 0.0])?;
        w.finish(B, m)?;
        w.run(500);
        seen = boxes(w);
    }
    ensure(w.p(B).m_dExp > exp, || "no EXP".to_string())?;
    ensure(w.p(B).m_StatCum != mastery, || "no mastery".to_string())?;
    ensure(seen > before, || "no loot from ten monsters".to_string())?;
    Ok(format!("EXP +{:.0}, {} boxes from 10 of {code}", w.p(B).m_dExp - exp, seen - before))
}

fn loot(w: &mut World) -> Check {
    w.empty_bag(B);
    let me = w.bots[B].serial;
    let list = &w.sim.m_ItemBoxes;
    let own = list.iter().find(|x| x.m_bLive && x.m_dwOwnerSerial == me).ok_or("no box of B")?;
    let (index, pos) = (own.m_wBoxIndex, own.m_fCurPos);
    w.stand_at(B, pos);
    let got = w.ask(B, (7, 2), b().u16(index).u16(0xFFFF), (7, 3))?;
    ensure(got.b(0) == 0, || format!("code {}", got.b(0)))?;
    let things = w.p(B).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    w.send(B, (7, 2), b().u16(index).u16(0xFFFF))?;
    let after = w.p(B).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    ensure(things == 1 && after == 1, || format!("{things}, then {after} things in the bag"))?;
    Ok(String::new())
}

fn recovery(w: &mut World) -> Check {
    let home = w.map_index("NeutralC")?;
    let start = zs_world::CMapOperation::GetPosStartMap(&w.sim.maps, 1, w.bots[B].serial).ok_or("no start")?;
    ensure(start.0 == home, || format!("start map {}", start.0))?;
    w.place(B, start.0, start.1)?;
    let mut gain = [0u32; 2];
    for (stand, gain) in [0u8, 1].into_iter().zip(&mut gain) {
        w.send(B, (13, 21), b().u8(0).u8(stand))?;
        let p = w.pm(B);
        (p.m_dwHP, p.m_dwFP, p.m_dwSP) = (100, 10, 10);
        w.run(10_000);
        let p = w.p(B);
        ensure(p.m_dwFP > 10 && p.m_dwSP > 10, || format!("FP {} SP {}", p.m_dwFP, p.m_dwSP))?;
        *gain = p.m_dwHP - 100;
    }
    w.send(B, (13, 21), b().u8(0).u8(0))?;
    ensure(gain[0] > 0 && gain[1] > gain[0], || format!("HP in 10 s: {gain:?}"))?;
    Ok(format!("HP in 10 s: standing {}, sitting {}", gain[0], gain[1]))
}

fn death(w: &mut World) -> Check {
    let (map, pos) = field(w)?;
    w.place(B, map, pos)?;
    w.pm(B).m_bNeverDie = false;
    w.pm(B).m_dExp = 1_000_000.0;
    let code = w.monster_of_level(50.0)?;
    let m = w.monster(B, &code, [20.0, 0.0])?;
    w.hit(B, 1, m, 0xFFFF)?;
    let died = w.run_until(60_000, |w| {
        if w.p(B).m_bLive && w.p(B).m_dwHP > 1 {
            w.pm(B).m_dwHP = 1;
        }
        !w.p(B).m_bLive
    });
    ensure(died, || "the monster never killed B".to_string())?;
    let lost = 1_000_000.0 - w.p(B).m_dExp;
    let back = w.ask(B, (3, 37), b(), (3, 38))?;
    ensure(back.b(0) == 0, || format!("revival code {}", back.b(0)))?;
    w.enter_map(B)?;
    let p = w.p(B);
    ensure(p.m_bLive && p.m_dwHP == p.m_dwMaxHP, || format!("HP {} of {}", p.m_dwHP, p.m_dwMaxHP))?;
    let home = w.map_index("NeutralC")?;
    ensure(w.p(B).m_wMapIndex == home, || format!("map {}", w.p(B).m_wMapIndex))?;
    Ok(format!("EXP lost: {lost:.0}, full HP in NeutralC"))
}

fn revival(w: &mut World) -> Check {
    w.set_class(B, "CFB0")?;
    w.pm(B).m_StatCum = [50_000_000; 80];
    w.relog(B)?;
    w.meet(A, B)?;
    w.pm(A).m_bNeverDie = false;
    let slot = w.slot(A);
    let p = &mut w.sim.players[usize::from(slot)];
    (p.m_bLive, p.m_dwHP) = (false, 0);
    w.heal(B);
    w.skip(30_000);
    let code = w.force(B, REVIVAL, A)?;
    ensure(code == 0, || format!("code {code}"))?;
    ensure(w.p(A).m_bLive && w.p(A).m_dwHP > 0, || "A is still dead".to_string())?;
    Ok(format!("A is back with {} HP", w.p(A).m_dwHP))
}

fn level_limit(w: &mut World) -> Check {
    let max = w.p(C).m_byMaxLevel;
    ensure(max == 50, || format!("a new character may reach level {max}"))?;
    w.gm("%lv 75")?;
    ensure(w.p(A).m_byLevel == 75, || format!("A has level {}", w.p(A).m_byLevel))?;
    w.say(B, "%lv 75")?;
    ensure(w.p(B).m_byLevel == 50, || format!("B has level {}", w.p(B).m_byLevel))?;
    w.relog(A)?;
    ensure(w.p(A).m_byLevel == 75, || "the level of A is lost".to_string())?;
    Ok("limit 50 of a new character".to_string())
}

fn siege(w: &mut World) -> Check {
    w.set_class(C, "ARB0")?;
    w.grow(C, 50)?;
    w.empty_bag(C);
    w.wear(C, "iwlua30")?;
    let shot = w.wear_small(C, "ibfir08")?;
    to_field(w, C)?;
    let none = w.ask(C, (28, 1), b().u16(0), (28, 2))?;
    ensure(none.b(0) != 0, || "opens without a kit".to_string())?;
    let kit = w.item(C, "sklu001")?;
    let row = w.p(C).m_dbEquip.m_pStorageList[6].m_wItemIndex;
    let gun = w.tables.get_item_proto(6, row).map(|p| p.code).unwrap_or_default();
    w.ask_code(C, (28, 1), b().u16(kit), (28, 2), 0).map_err(|e| format!("{gun}: {e}"))?;
    w.run(3_000);
    ensure(w.p(C).m_bSiegeMode, || "the kit did not open".to_string())?;
    let m = w.monster(C, "00200", [150.0, 0.0])?;
    let to = w.sim.monsters[usize::from(m)].m_fCurPos;
    let body = b().u8(1).u16(m).i16(to[0]).i16(to[2]).u8(0).u16(shot).u16(0xFFFF);
    w.send(C, (5, 55), body)?;
    if let Some(no) = w.got(C, (5, 6)) {
        return Err(format!("shot refused, code {}", no.b(0) as i8));
    }
    w.need(C, (5, 122))?;
    w.ask_code(C, (28, 4), b().u8(0), (28, 5), 0)?;
    w.run(3_000);
    ensure(!w.p(C).m_bSiegeMode, || "still in siege mode".to_string())?;
    Ok(format!("{gun} + sklu001 + ibfir08; without a kit: code {}", none.b(0)))
}
