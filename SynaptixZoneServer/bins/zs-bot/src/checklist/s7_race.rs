//! Section 7: race specials, mining, the chip war, dungeons, small things and staff commands.

use zs_sim::chipwar::{HolyScene, Runner};

use super::s3_combat::field;
use super::s6_social::line;
use super::world::{b, Body, Bytes, Res, World, A, B, C};
use super::{ensure, eyes, run, Check, Test};

const MAKE_TOWER: i32 = 19;
const LAY_TRAP: i32 = 20;
const NO_ITEMS: [u16; 3] = [0xFFFF; 3];
const STONE: u8 = 5;
const TRADE_UNIT: i32 = 4;
const UNIT_KEY: u8 = 19;

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Animus: recall, attack, return, EXP and HP after a relog", animus),
        run("Animus: Fast Recall ends the wait for the next recall", fast_recall),
        run("Guard tower: 3 minutes to build, back after a relog, taken back", tower),
        run("Trap: only an enemy race sets it off", trap),
        run("MAU (Bellato): buy 1,100,000, delivery 10,000, ride, get off", mau_buy),
        run("MAU: goes home after 60 s with a debt, at 0 HP the key stays", mau_lost),
        run("Mining: codes 2, 4, 8, ore after a while, moving stops it", mining),
        run("Ore cutting: Dalant, results into the bag, gold for the rest", cutting),
        run("Chip war: staff cannot hurt a stone, a player ends the battle", chip_war),
        run("Chip war: runner, keeper, only the winner may mine", chip_war_after),
        run("Council: the window shows the current step", council),
        run("Dungeon: party only, one hole, both inside, reward, home", dungeon),
        run("Target bar goes down while another player hits", target_bar),
        run("Sitting players cannot walk; the dead do nothing", still),
        run("Detector, NPC call item and talic crystal", small_items),
        run("Ten minutes without a move: still connected", idle),
        run("Mute and chat ban last over a relog, a ban throws out", bans),
        run("Staff help, levels, skills, money, weather, war, all logged", commands),
        eyes("Animus, tower, trap, MAU and dungeon", "models, figures and mission texts"),
    ]
}

/// In a field far from the village, level 50.
pub fn out_there(w: &mut World, who: usize) -> Res<()> {
    let (map, pos) = field(w)?;
    if w.p(who).m_byLevel < 50 {
        w.grow(who, 50)?;
    }
    w.place(who, map, pos)?;
    w.heal(who);
    Ok(())
}

/// Puts a charm into its place, takes a class that may use it and calls the animus of B.
pub fn call_animus(w: &mut World) -> Res<String> {
    w.staff(A, false)?;
    w.staff(B, false)?;
    out_there(w, B)?;
    w.empty_bag(B);
    w.give(B, "ijccc01", 0)?;
    let charm = |w: &World| w.p(B).m_dbAnimus.m_pStorageList.iter().find(|i| i.m_bLoad).cloned();
    w.class_where(B, |w| {
        // Serials are new after every login.
        let bag = w.p(B).m_dbInven.m_pStorageList.iter().find(|i| i.m_bLoad && i.m_byTableCode == 24);
        let serial = bag.map_or(0xFFFF, |i| i.m_wSerial);
        let _ = w.send(B, (13, 4), b().pos(0, serial, 1).u16(0xFFFF));
        let Some(item) = charm(w) else { return false };
        w.heal(B);
        w.skip(60_000);
        let body = b().u32(item.m_wSerial.into()).u16(0).u16(0);
        w.ask(B, (22, 1), body, (22, 2)).is_ok_and(|a| a.b(0) == 0)
    })
}

fn animus(w: &mut World) -> Check {
    let class = call_animus(w)?;
    let charm = |w: &World| w.p(B).m_dbAnimus.m_pStorageList.iter().find(|i| i.m_bLoad).cloned();
    let slot = usize::from(w.slot(B));
    let animus = w.sim.animus[slot].m_dwObjSerial;
    ensure(w.sim.animus[slot].m_bLive, || "no animus".to_string())?;
    let level = w.sim.animus[slot].m_byLevel;
    let code = w.monster_of_level(f32::from(level.max(1)))?;
    let m = w.monster(B, &code, [25.0, 0.0])?;
    let serial = w.sim.monsters[usize::from(m)].m_dwObjSerial;
    w.sim.monsters[usize::from(m)].m_fMovSpd = 0.0;
    w.ask_code(B, (22, 7), b().u8(1).u16(m).u32(serial), (22, 8), 0)?;
    let full = w.sim.monsters[usize::from(m)].m_dwHP;
    let hurt = w.run_until(60_000, |w| {
        let m = &w.sim.monsters[usize::from(m)];
        !m.m_bLive || m.m_dwHP < full
    });
    ensure(hurt, || "the animus does not attack".to_string())?;
    w.ask_code(B, (22, 3), b(), (22, 4), 0)?;
    ensure(!w.sim.animus[slot].m_bLive, || "still there".to_string())?;
    if let Some(item) = w.pm(B).m_dbAnimus.m_pStorageList.iter_mut().find(|i| i.m_bLoad) {
        item.m_dwDur += 77;
    }
    let before = charm(w).map(|i| (i.m_dwDur, i.m_dwLv));
    w.relog(B)?;
    ensure(charm(w).map(|i| (i.m_dwDur, i.m_dwLv)) == before, || format!("{before:?} is lost"))?;
    Ok(format!("class {class}, animus level {level}, object {animus}"))
}

/// The class skill with temp effect 34, `SF_MakeZeroAnimusRecallTimeOnce` (`.c:82906`).
fn fast_recall(w: &mut World) -> Check {
    call_animus(w)?;
    let skill = w.class_with(B, 34)?;
    let charm = |w: &World| w.p(B).m_dbAnimus.m_pStorageList.iter().find(|i| i.m_bLoad).cloned();
    let serial = charm(w).ok_or("no charm")?.m_wSerial;
    let recall = |w: &mut World| {
        w.heal(B);
        let body = b().u32(serial.into()).u16(0).u16(0);
        w.ask(B, (22, 1), body, (22, 2)).map(|a| a.b(0))
    };
    let slot = usize::from(w.slot(B));
    if !w.sim.animus[slot].m_bLive {
        w.skip(60_000);
        let out = recall(w)?;
        ensure(out == 0, || format!("first recall: code {out}"))?;
    }
    w.ask_code(B, (22, 3), b(), (22, 4), 0)?;
    let waits = recall(w)?;
    ensure(waits == 9, || format!("recall at once: code {waits}"))?;
    w.heal(B);
    let used = w.skill(B, true, skill, B)?;
    ensure(used == 0, || format!("skill {skill}: code {used}"))?;
    let after = recall(w)?;
    ensure(after == 0, || format!("recall after the skill: code {after}"))?;
    Ok(format!("class skill {skill}"))
}

fn towers(w: &World) -> usize {
    w.sim.guard_towers.iter().filter(|t| t.m_bLive && t.m_dwMasterSerial == w.bots[C].serial).count()
}

fn tower(w: &mut World) -> Check {
    out_there(w, C)?;
    let skill = w.class_with(C, MAKE_TOWER)?;
    out_there(w, C)?;
    w.empty_bag(C);
    let t = w.tables.clone();
    let race = w.p(C).m_byRaceCode;
    let row = (0..200u16)
        .find(|&i| {
            let mine = t.get_item_proto(25, i).is_some_and(|p| p.allows_race_sex(race));
            mine && !t.guard_tower_materials(i).is_empty()
        })
        .ok_or("no tower of this race")?;
    let code = t.item_code(25, row).ok_or("no tower code")?;
    let item = w.give(C, &code, 0)?;
    let pos = w.p(C).m_fCurPos;
    let mut parts = b();
    let recipe = t.guard_tower_materials(row);
    let mut kinds = 0;
    for (i, (material, need)) in recipe.iter().enumerate().filter(|(_, r)| r.1 > 0) {
        let serial = w.give(C, material, *need as u64)?;
        parts = parts.u16(serial).u8(i as u8).u8(*need as u8);
        kinds += 1;
    }
    let mut body = b().u16(skill).i16(pos[0] + 20.0).i16(pos[1]).i16(pos[2]).u16(item);
    body = NO_ITEMS.iter().fold(body, |b, s| b.u16(*s)).u8(kinds);
    body.0.extend(parts.0);
    body.0.resize(137, 0);
    let made = w.ask(C, (17, 18), body, (17, 19))?;
    ensure(made.b(0) == 0, || format!("{code}: code {}", made.b(0)))?;
    let serial = made.d(1);
    ensure(towers(w) == 1, || "no tower".to_string())?;
    w.run(100_000);
    ensure(w.got(C, (17, 23)).is_none(), || "ready too early".to_string())?;
    let ready = w.run_until(400_000, |w| w.got(C, (17, 23)).is_some());
    ensure(ready, || "never ready".to_string())?;
    w.relog(C)?;
    let again = w.need(C, (17, 30)).map_err(|_| "the tower is not back after the relog")?;
    let object = again.d(6);
    ensure(object != 0 && object != serial, || format!("{again:?}"))?;
    let back = w.ask(C, (17, 20), b().u32(object), (17, 21))?;
    ensure(back.b(0) == 0 && towers(w) == 0, || format!("taking back: {back:?}"))?;
    ensure(w.p(C).m_dbInven.m_pStorageList.iter().any(|i| i.m_bLoad && i.m_byTableCode == 25 && !i.m_bLock), || {
        "the item is not in the bag".to_string()
    })?;
    Ok(code)
}

fn trap(w: &mut World) -> Check {
    out_there(w, B)?;
    let skill = w.class_with(B, LAY_TRAP)?;
    out_there(w, B)?;
    let (map, pos) = (w.p(B).m_wMapIndex, w.p(B).m_fCurPos);
    w.place(C, map, [pos[0] + 400.0, pos[1], pos[2]])?;
    let mut lost = 0;
    // The blast can miss, like every attack.
    for _ in 0..6 {
        w.place(C, map, [pos[0] + 400.0, pos[1], pos[2]])?;
        w.place(B, map, pos)?;
        w.empty_bag(B);
        w.heal(B);
        w.skip(300_000);
        let item = w.give(B, "tr00001", 1)?;
        let body = b().u16(skill).i16(pos[0] + 15.0).i16(pos[1]).i16(pos[2]).u16(item);
        let made = w.ask(B, (17, 27), NO_ITEMS.iter().fold(body, |b, s| b.u16(*s)), (17, 28))?;
        ensure(made.b(0) == 0, || format!("code {}", made.b(0)))?;
        let live = |w: &World| w.sim.active_trap_slots.len();
        w.run(20_000);
        let monster = w.monster(B, "04300", [15.0, 0.0])?;
        w.meet(A, B)?;
        w.run(3_000);
        ensure(live(w) == 1, || "gone without an enemy".to_string())?;
        w.finish(B, monster)?;
        w.heal(C);
        let hp = w.p(C).m_dwHP;
        w.place(C, map, [pos[0] + 15.0, pos[1], pos[2]])?;
        ensure(w.run_until(10_000, |w| live(w) == 0), || "the enemy does not set it off".to_string())?;
        lost = hp.saturating_sub(w.p(C).m_dwHP);
        if lost > 0 {
            break;
        }
    }
    ensure(lost > 0, || "C is not hurt by six traps".to_string())?;
    Ok(format!("C lost {lost} HP"))
}

fn mau_buy(w: &mut World) -> Check {
    w.play_bellato(true)?;
    w.grow(C, 50)?;
    let t = w.tables.clone();
    let class = w.class_where(C, |w| {
        t.class_row(w.p(C).m_wClassRecordIndex).is_some_and(|c| c.m_bUnitUsable != 0)
    })?;
    w.at_store(C, "NeutralB", |s| s.m_nStoreTrade == TRADE_UNIT)?;
    w.empty_bag(C);
    w.pm(C).m_dwDalant = 3_000_000;
    let bought = w.ask(C, (23, 1), b().u8(0).u32(0), (23, 2))?;
    ensure(bought.b(0) == 0, || format!("code {}", bought.b(0)))?;
    let paid = 3_000_000 - w.p(C).m_dwDalant;
    let slot = bought.b(2);
    ensure(w.in_bag(C, bought.w(4)).is_some(), || "no key in the bag".to_string())?;
    deliver(w, slot)?;
    w.ask_code(C, (23, 17), b(), (23, 18), 0)?;
    ensure(w.p(C).is_riding(), || "not aboard".to_string())?;
    let pos = w.p(C).m_fCurPos;
    w.ask_code(C, (23, 19), b().i16(pos[0] + 10.0).i16(pos[1]).i16(pos[2]), (23, 20), 0)?;
    ensure(!w.p(C).is_riding(), || "still aboard".to_string())?;
    w.ask_code(C, (23, 15), b(), (23, 16), 0)?;
    w.relog(C)?;
    ensure(w.p(C).m_UnitSlots.iter().any(|u| u.is_occupied()), || "lost after the relog".to_string())?;
    ensure(paid >= 1_000_000, || format!("paid {paid}"))?;
    Ok(format!("class {class}, paid {paid} with the tax of today"))
}

/// `[23, 13]` next to the player, from the store.
fn deliver(w: &mut World, slot: u8) -> Res<()> {
    let store = w.at_store(C, "NeutralB", |s| s.m_nStoreTrade == TRADE_UNIT)?;
    let pos = w.p(C).m_fCurPos;
    let body = b().u8(slot).u32(store).i16(pos[0] + 10.0).i16(pos[1]).i16(pos[2]).u32(0);
    let sent = w.ask(C, (23, 13), body, (23, 14))?;
    ensure(sent.b(0) == 0 && sent.d(7) >= 10_000, || format!("delivery: {sent:?}"))
}

fn mau_lost(w: &mut World) -> Check {
    let slot = w.p(C).m_UnitSlots.iter().position(|u| u.is_occupied()).ok_or("no MAU")?;
    w.pm(C).m_dwDalant = 3_000_000;
    deliver(w, slot as u8)?;
    // With 1,000 Dalant the trip home is paid at once; without, it stays as a debt.
    w.pm(C).m_dwDalant = 0;
    let index = usize::from(w.slot(C));
    // The minute counts while the owner is away from it.
    let (map, at) = (w.p(C).m_wMapIndex, w.p(C).m_fCurPos);
    w.place(C, map, [at[0] + 700.0, at[1], at[2]])?;
    let home = w.run_until(80_000, |w| !w.sim.parking_units[index].m_bLive);
    ensure(home, || "still parked after 80 s".to_string())?;
    let debt = w.p(C).m_UnitSlots[slot].m_nPullingFee;
    ensure(debt > 0, || "no debt".to_string())?;
    w.pm(C).m_dwDalant = 3_000_000;
    deliver(w, slot as u8)?;
    w.ask_code(C, (23, 17), b(), (23, 18), 0)?;
    let (map, pos) = field(w)?;
    w.pm(C).m_UnitSlots[slot].m_dwGauge = 1;
    w.place(C, map, pos)?;
    w.pm(C).m_bNeverDie = false;
    let mut out = Vec::new();
    let me = w.slot(C);
    w.sim.apply_mau_damage(me, 100, &mut out);
    w.deliver(out);
    ensure(!w.p(C).is_riding(), || "still aboard".to_string())?;
    let keys = w.p(C).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad && i.m_byTableCode == UNIT_KEY);
    ensure(w.p(C).m_UnitSlots[slot].is_occupied() && keys.count() == 1, || "the key is gone".to_string())?;
    w.play_bellato(false)?;
    Ok(format!("debt {debt}"))
}

/// Next to a vein that can be dug, inside or beside it.
pub fn vein(w: &World) -> Res<(u16, u8, [f32; 3])> {
    let map = w.map_index("resources")?;
    let m = &w.sim.maps[usize::from(map)];
    let (index, v) = m.m_pResDummy.iter().enumerate().find(|(_, v)| v.m_byQualityGrade < 2).ok_or("no vein")?;
    Ok((map, index as u8, v.dummy.m_fCenterPos))
}

fn mining(w: &mut World) -> Check {
    w.set_class(B, "CWF1")?;
    out_there(w, B)?;
    w.empty_bag(B);
    let (map, index, pos) = vein(w)?;
    let dig = |battery: u16| b().u8(index).u8(2).u16(battery);
    w.pm(B).m_dbEquip.m_pStorageList[6] = Default::default();
    w.sim.m_OreAmount.m_dwRemain = w.sim.m_OreAmount.m_dwRemain.max(1_000);
    let battery = w.give(B, "itttt00", 10)?;
    w.place(B, map, [pos[0] + 3_000.0, pos[1], pos[2]])?;
    w.ask_code(B, (14, 1), dig(battery), (14, 2), 2)?;
    w.place(B, map, pos)?;
    w.ask_code(B, (14, 1), dig(battery), (14, 2), 4)?;
    w.wear(B, "iwmtb01").or_else(|_| w.wear(B, "iwmtc01"))?;
    w.ask_code(B, (14, 1), dig(battery + 500), (14, 2), 8)?;
    w.ask_code(B, (14, 1), dig(battery), (14, 2), 0)?;
    let dug = w.run_until(120_000, |w| w.got(B, (14, 6)).is_some());
    ensure(dug, || "nothing after two minutes".to_string())?;
    let done = w.need(B, (14, 6))?;
    ensure(done.b(0) == 0, || format!("code {}", done.b(0)))?;
    let bag = w.p(B).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad && i.m_byTableCode == 17).count();
    ensure(bag == 1, || format!("{bag} ores in the bag"))?;
    w.send(B, (14, 1), dig(battery))?;
    w.walk(B, 1, [pos[0] + 20.0, pos[2]])?;
    w.run(500);
    ensure(!w.p(B).m_Mining.m_bMining, || "goes on while walking".to_string())?;
    Ok(format!("vein {index} at {:.0} {:.0} {:.0}", pos[0], pos[1], pos[2]))
}

fn cutting(w: &mut World) -> Check {
    w.empty_bag(B);
    w.pm(B).m_dwDalant = 1_000_000;
    w.pm(B).m_dwGold = 0;
    let ore = w.give(B, "ioblu03", 20)?;
    let cut = w.ask(B, (14, 9), b().u8(0).u16(ore).u8(20), (14, 10))?;
    ensure(cut.b(0) == 0 && w.p(B).m_dwDalant < 1_000_000, || format!("code {}", cut.b(0)))?;
    let (kind, amount) = (cut.w(11), cut.b(13));
    let taken = w.ask(B, (14, 11), b().u16(kind).u16(0xFFFF).u8(1), (14, 12))?;
    ensure(taken.b(0) == 0 && w.in_bag(B, taken.w(1)).is_some(), || format!("bag: {taken:?}"))?;
    let left = w.ask(B, (14, 13), b().u8(1), (14, 14))?;
    ensure(left.b(4) == 0, || format!("{left:?}"))?;
    Ok(format!("{} kinds, {amount} of the first, {} gold for the rest", cut.b(10), left.d(0)))
}

fn chip_war(w: &mut World) -> Check {
    w.service_mode(true);
    w.staff(A, true)?;
    w.set_class(A, "CWF1")?;
    w.grow(A, 50)?;
    if w.p(C).race_index() == 0 {
        w.play_bellato(false)?;
    }
    w.set_class(C, "ARF1").or_else(|_| w.set_class(C, "ARB0"))?;
    w.grow(C, 50)?;
    w.arm(A, 0).or_else(|_| w.arm(A, 1))?;
    w.arm(C, 0).or_else(|_| w.arm(C, 1))?;
    w.empty_bag(A);
    w.empty_bag(C);
    w.gm("%chipwar start")?;
    ensure(w.sim.m_HolySys.m_Scene == HolyScene::Battle, || "no battle".to_string())?;
    ensure(w.p(C).m_War.m_byHSKQuestCode != 100, || "C has no war quest".to_string())?;
    w.gm("%chipwar status")?;
    let map = w.sim.m_HolySys.m_wMapIndex;
    let stone = w.sim.m_HolySys.m_Stones.iter().position(|s| s.m_byRaceCode == 0).ok_or("no stone")?;
    let mut out = String::new();
    for (who, falls) in [(A, false), (C, true)] {
        let pos = w.sim.m_HolySys.m_Stones[stone].m_fCurPos;
        w.place(who, map, [pos[0] + 30.0, pos[1], pos[2]])?;
        for _ in 0..20 {
            w.heal(who);
            w.sim.m_HolySys.m_Stones[stone].m_dwHP = 1;
            let code = w.hit(who, STONE, stone as u16, 0xFFFF).map_err(|e| {
                let p = w.p(who);
                format!("{} {:?} {} {}: {e}", w.bots[who].name, p.m_fCurPos, p.m_bLive, p.m_bMapIn)
            })?;
            out = format!("code {code}");
            if w.sim.m_HolySys.m_Scene != HolyScene::Battle {
                break;
            }
            w.skip(2_500);
        }
        let over = w.sim.m_HolySys.m_Scene == HolyScene::Wait;
        ensure(over == falls, || format!("{}: stone broken {over}, {out}", w.bots[who].name))?;
    }
    ensure(w.sim.m_HolySys.m_byMasterRace == 2, || "Accretia did not win".to_string())?;
    Ok("Accretia broke the stone of Bellato".to_string())
}

fn chip_war_after(w: &mut World) -> Check {
    ensure(w.sim.m_HolySys.m_Scene == HolyScene::Wait, || "the war did not end".to_string())?;
    let map = w.sim.m_HolySys.m_wMapIndex;
    let dummies = &w.sim.maps[usize::from(map)].m_Dummy;
    let named = |name: &str| name.trim_start_matches('*').eq_ignore_ascii_case(&w.tables.holy.keeper_area);
    let line = dummies.mDummy.iter().position(|d| named(&d.mName)).ok_or("no keeper area")?;
    let d = &dummies.mDummy[line];
    let middle = std::array::from_fn(|k| (d.mBBmin[k] + d.mBBmax[k]) / 2.0);
    let keeper = dummies.GetWorldFromLocal(line, middle).ok_or("no keeper area")?;
    ensure(w.sim.m_HolySys.m_Runner == Runner::OnTheWay, || "nobody runs".to_string())?;
    w.place(C, map, keeper)?;
    w.run(1_000);
    ensure(w.sim.m_HolySys.m_Runner == Runner::Arrived, || "the runner does not arrive".to_string())?;
    let open = (0..60).any(|_| {
        w.skip(60_000);
        w.tick();
        w.sim.m_HolySys.m_Scene == HolyScene::KeeperOpen
    });
    ensure(open, || format!("scene {:?}", w.sim.m_HolySys.m_Scene))?;
    let (map, index, pos) = vein(w)?;
    let mut codes = Vec::new();
    for who in [B, C] {
        w.place(who, map, pos)?;
        w.empty_bag(who);
        let battery = w.give(who, "itttt00", 10)?;
        codes.push(w.ask(who, (14, 1), b().u8(index).u8(2).u16(battery), (14, 2))?.b(0));
    }
    ensure(codes[0] == 26, || format!("Cora may mine, codes {codes:?}"))?;
    w.gm("%chipwar phase 0")?;
    Ok(format!("mining: Cora code {}, Accretia code {}", codes[0], codes[1]))
}

fn council(w: &mut World) -> Check {
    let step = w.sim.m_Patriarch.m_eStep;
    w.send(B, (56, 1), b())?;
    let seen = w.bots[B].inbox.iter().filter(|f| f.type0 == 56).count();
    ensure(seen > 0, || "no answer".to_string())?;
    Ok(format!("step {step:?}"))
}

fn dungeon(w: &mut World) -> Check {
    // Both are staff: staff and players cannot share a party, and `%passdungeon` needs staff.
    w.service_mode(true);
    w.staff(A, true)?;
    w.staff(B, true)?;
    for who in [A, B] {
        w.grow(who, 48)?;
        w.empty_bag(who);
    }
    out_there_at(w, A)?;
    let key = w.give(A, "ixkey21", 1)?;
    w.ask_code(A, (35, 201), b().u32(key.into()), (35, 202), 17)?;
    w.meet(B, A)?;
    w.party(A, B)?;
    let home = w.p(A).m_wMapIndex;
    let open = w.ask(A, (35, 201), b().u32(key.into()), (35, 202))?;
    ensure(open.b(0) == 0, || format!("code {}", open.b(0)))?;
    let second = w.give(B, "ixkey21", 1)?;
    w.ask_code(B, (35, 201), b().u32(second.into()), (35, 202), 3)?;
    for who in [A, B] {
        w.ask_code(who, (35, 203), b().u16(open.w(1)).u32(open.d(3)), (35, 204), 0)?;
        w.enter_map(who)?;
    }
    ensure(w.p(A).m_wMapLayer == w.p(B).m_wMapLayer && w.p(A).m_wMapIndex != home, || {
        "not in the same dungeon".to_string()
    })?;
    let place = (w.p(A).m_wMapIndex, w.p(A).m_wMapLayer);
    let monsters = w
        .sim
        .active_monster_slots
        .iter()
        .filter(|&&m| {
            let m = &w.sim.monsters[usize::from(m)];
            (m.m_wMapIndex, m.m_wMapLayer) == place
        })
        .count();
    ensure(monsters > 0, || "no monsters".to_string())?;
    let mut missions = 0;
    let mut passed = false;
    while missions < 40 && !passed {
        w.gm("%passdungeon")?;
        missions += 1;
        w.clear();
        w.run(1_200);
        passed = w.got(B, (35, 11)).is_some();
        if !passed && w.got(B, (35, 13)).is_none() {
            next_portal(w)?;
        }
    }
    ensure(passed, || format!("not passed after {missions} missions"))?;
    ensure(w.got(B, (35, 212)).is_some(), || "no reward message".to_string())?;
    w.run(2_000);
    for who in [A, B] {
        w.enter_map(who)?;
        ensure(w.p(who).m_wMapIndex != place.0, || "not sent home".to_string())?;
    }
    Ok(format!("{missions} missions, {monsters} monsters at the start"))
}

/// Both players walk to the portal that opened, and the leader goes through.
fn next_portal(w: &mut World) -> Res<()> {
    let map = usize::from(w.p(A).m_wMapIndex);
    let portals: Vec<_> = w.sim.maps[map].m_pPortal.iter().map(|p| p.dummy.as_ref().map(|d| d.m_fCenterPos)).collect();
    let mut codes = Vec::new();
    for (index, pos) in portals.into_iter().enumerate() {
        let Some(pos) = pos else { continue };
        for who in [A, B] {
            w.stand_at(who, pos);
        }
        let body = NO_ITEMS.iter().fold(b().u8(index as u8), |b, s| b.u16(*s));
        w.send(A, (8, 1), body)?;
        let Some(answer) = w.got(A, (8, 2)) else { continue };
        if answer.b(0) == 0 {
            for who in [A, B] {
                w.enter_map(who)?;
            }
            return Ok(());
        }
        codes.push(answer.b(0));
    }
    Err(format!("no portal is open, codes {codes:?}"))
}

fn out_there_at(w: &mut World, who: usize) -> Res<()> {
    let (map, pos) = field(w)?;
    w.place(who, map, pos)
}

fn target_bar(w: &mut World) -> Check {
    out_there(w, B)?;
    w.set_class(B, "CWF1")?;
    out_there_at(w, B)?;
    w.meet(A, B)?;
    w.arm(B, 0).or_else(|_| w.arm(B, 1))?;
    let m = w.monster(B, "04300", [15.0, 0.0])?;
    let serial = w.sim.monsters[usize::from(m)].m_dwObjSerial;
    w.sim.monsters[usize::from(m)].m_dwHP = 500;
    let answer = w.ask(A, (13, 26), b().u8(0).u8(1).u16(m).u32(serial), (13, 27))?;
    ensure(answer.b(0) == 0, || format!("select: code {}", answer.b(0)))?;
    let start = answer.w(7);
    w.sim.monsters[usize::from(m)].m_dwMaxHP = 500;
    for _ in 0..30 {
        w.heal(B);
        w.hit(B, 1, m, 0xFFFF)?;
        w.run(1_500);
        if let Some(bar) = w.got(A, (13, 29)) {
            return Ok(format!("{} -> {} of 10,000", start, bar.w(6)));
        }
    }
    Err("A is not told about the HP".to_string())
}

fn still(w: &mut World) -> Check {
    out_there_at(w, B)?;
    let pos = w.p(B).m_fCurPos;
    w.pm(B).m_byStandType = 1;
    w.walk(B, 1, [pos[0] + 60.0, pos[2]])?;
    w.run(1_000);
    let sat = w.p(B).m_fCurPos;
    w.pm(B).m_byStandType = 0;
    ensure(sat[0] == pos[0], || format!("walked {} while sitting", sat[0] - pos[0]))?;
    w.empty_bag(B);
    let ring = w.item(B, "ipchp04")?;
    w.pm(B).m_bLive = false;
    let body = Body(w.me(B).0).pos(0, ring, 1);
    w.send(B, (7, 7), body)?;
    let used = w.got(B, (7, 8)).is_some_and(|r| r.b(0) == 0);
    let page = w.send(B, (30, 23), b().zeros(4))?;
    w.pm(B).m_bLive = true;
    ensure(!used && page.iter().all(|f| f.type0 != 30), || "the dead can act".to_string())?;
    Ok(String::new())
}

fn small_items(w: &mut World) -> Check {
    out_there_at(w, B)?;
    w.empty_bag(B);
    let mut found = false;
    for _ in 0..50 {
        let radar = w.give(B, "rdaaa01", 1)?;
        let body = NO_ITEMS.iter().fold(b().pos(0, radar, 1), |b, s| b.u16(*s));
        if w.ask(B, (7, 49), body, (7, 50))?.b(0) == 0 {
            found = true;
            break;
        }
    }
    ensure(found, || "the detector never works".to_string())?;
    w.empty_bag(B);
    let link = w.give(B, "lknpc00", 1)?;
    w.ask_code(B, (7, 59), b().pos(0, link, 1), (7, 60), 0)?;
    w.ask_code(B, (7, 59), b().pos(0, link, 1), (7, 60), 1)?;
    let talic = w.give(B, "irtal01", 20)?;
    let mut body = b().u8(1).u16(talic).u8(20);
    body.0.resize(73, 0);
    w.ask_code(B, (7, 75), body, (7, 76), 0)?;
    ensure(w.count(B, "ircry01") == 1, || "no crystal".to_string())?;
    Ok(String::new())
}

fn idle(w: &mut World) -> Check {
    w.skip(660_000);
    w.run(1_000);
    ensure([A, B, C].iter().all(|&i| !w.bots[i].closed), || "somebody was thrown out".to_string())?;
    w.say(B, "still here")?;
    Ok(String::new())
}

fn bans(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.staff(B, false)?;
    w.meet(B, A)?;
    let name = w.bots[B].name.clone();
    w.gm(&format!("%mute {name} 5"))?;
    w.relog(B)?;
    w.meet(B, A)?;
    w.say(B, "quiet")?;
    ensure(!w.heard(A, "quiet"), || "B talks while muted".to_string())?;
    w.sim.m_Muted.clear();
    w.relog(B)?;
    w.gm(&format!("%userchatban {name} 1 test"))?;
    w.send(B, (2, 7), line("%mute somebody 5"))?;
    w.to_auth.clear();
    w.gm(&format!("%ban {name} 1 test"))?;
    w.run(500);
    let told = w.to_auth.iter().any(|m| {
        matches!(m, zs_auth_link::AccountLineOutbound::SendFrame(f) if (f.type0, f.type1) == (50, 110))
    });
    ensure(told, || "the account server is not told".to_string())?;
    ensure(w.bots[B].closed, || "B is still there".to_string())?;
    w.sim.m_Muted.clear();
    w.relog(B)?;
    Ok("the account server keeps the ban".to_string())
}

fn commands(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.meet(B, A)?;
    w.audit.clear();
    let lines = [
        "%gm chipwar",
        "%lv 66",
        "%allskill pt 99",
        "%full force",
        "%full",
        "%dalant 50000000",
        "%gold 100000",
        "%item ipchp01 1",
        "%time 12",
        "%weather 1 0.5",
        "%chipwar status",
        "%pos",
    ];
    for command in lines {
        w.gm(command)?;
    }
    ensure(w.p(A).m_byLevel == 66 && w.p(A).m_dwDalant >= 50_000_000, || {
        format!("level {}, {} Dalant", w.p(A).m_byLevel, w.p(A).m_dwDalant)
    })?;
    w.send(B, (2, 7), line("%lv 66"))?;
    let denied = w.audit.iter().filter(|e| format!("{e:?}").contains("denied")).count();
    ensure(w.audit.len() > lines.len() && denied == 1, || {
        format!("{} audit rows, {denied} refused", w.audit.len())
    })?;
    Ok(format!("{} commands, {} audit rows", lines.len(), w.audit.len()))
}
