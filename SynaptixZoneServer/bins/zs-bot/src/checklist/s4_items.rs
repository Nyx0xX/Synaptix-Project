//! Section 4: equipment, set items, upgrade, crafting and consumables.

use zs_data::craft_tables::{code_str, Code};
use zs_sim::effect_param::plus;
use zs_sim::inventory::CLOAK_PART;
use zs_sim::mount::RIDE_MOUNT_SKILL_INDEX;
use zs_sim::upgrade_and_loot::GetItemUpgedLv;

use super::world::{b, Body, Bytes, Res, World, A, B};
use super::{ensure, eyes, run, Check, Test};

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Armour changes defence at once, another race is refused", equip),
        run("Set setwc01: 6 pieces off, 7 pieces on, on again after a relog", armour_set),
        run("Set setem01 at level 75 gives 3 effects (bug 4)", accessory_set),
        run("A third amulet is refused", third_amulet),
        run("Talic upgrade without a tool, kept after a relog, downgrade", upgrade),
        run("Make an armour: class, tool and exact materials", make),
        run("Combine 5x iyxma01 into the box bxchr01, open the box", combine_and_box),
        run("Hero NPC combination waits for its answer, also after a relog", hero_npc),
        run("Stack of 200: throw, take, throw 10, 190 are left", stack),
        run("Fire cracker is seen by both players", fire_cracker),
        run("Mount slot: beside the cloak, Ride Mount, relog, take off", mount),
        eyes("Tooltip, glow and fire works look right", "set tooltip (bug 4), glow of +1..+7, fire works"),
    ]
}

fn equip(w: &mut World) -> Check {
    w.set_class(B, "CWB0")?;
    w.grow(B, 50)?;
    w.empty_bag(B);
    let before = w.p(B).m_dwMaxDP;
    w.wear(B, "ihcwc50")?;
    ensure(w.p(B).m_dwMaxDP > before, || format!("DP stays {before}"))?;
    let foreign = w.item(B, "ihbwb45")?;
    let no = w.ask(B, (7, 9), b().pos(0, foreign, 1), (7, 10))?;
    ensure(no.b(0) == 7, || format!("Bellato helmet: code {}", no.b(0)))?;
    Ok(format!("DP {before} -> {}; armour of Bellato: code 7", w.p(B).m_dwMaxDP))
}

/// `[7, 45]`: the client asks to switch a set on.
fn set_on(w: &mut World, who: usize, code: &str, pieces: u8, effects: u8) -> Res<Vec<u8>> {
    let index = (0..w.tables.set_item_eff_count())
        .find(|&i| w.tables.decode_set_item_eff(i).is_some_and(|s| s.m_strCode == code))
        .ok_or("no such set")?;
    w.ask(who, (7, 45), b().u8(1).u32(index as u32).u8(pieces).u8(effects), (7, 46))
}

fn armour_set(w: &mut World) -> Check {
    // setwc02 of the old checklist is armour for guild masters only (grade limit 8).
    let leader = w.item(B, "iucwc45")?;
    let no = w.ask(B, (7, 9), b().pos(0, leader, 1), (7, 10))?;
    ensure(no.b(0) == 7, || format!("armour of a guild master: code {}", no.b(0)))?;
    let rule = (0..w.tables.set_item_eff_count())
        .find_map(|i| w.tables.decode_set_item_eff(i).filter(|s| s.m_strCode == "setwc01"))
        .map(|s| s.eff_rule)
        .unwrap_or_default();
    let digits = |at: usize| rule.get(at..at + 2).and_then(|t| t.parse::<u8>().ok()).unwrap_or(0);
    let last = rule.len().saturating_sub(4);
    let (pieces, effects) = (digits(last), digits(last + 2));
    for code in ["iucwc50", "ilcwc50", "iscwc50", "igcwc50"] {
        w.wear(B, code)?;
    }
    w.wear_small(B, "iacda01")?;
    let few = set_on(w, B, "setwc01", pieces, effects)?;
    ensure(few.b(0) != 0, || "on with six pieces".to_string())?;
    w.wear_small(B, "iacda01")?;
    let before = (w.p(B).m_dwMaxHP, w.p(B).m_EP.clone());
    let all = set_on(w, B, "setwc01", pieces, effects)?;
    ensure(all.b(0) == 0 && all.b(5) == effects, || format!("rule {rule}, all pieces: {all:?}"))?;
    ensure(w.p(B).m_EP != before.1, || "the set changes nothing".to_string())?;
    w.relog(B)?;
    let again = set_on(w, B, "setwc01", pieces, effects)?;
    ensure(again.b(0) == 0, || format!("after the relog: {again:?}"))?;
    Ok(format!("rule {rule}; max HP {} -> {}; setwc02 is for guild masters (code 7)", before.0, w.p(B).m_dwMaxHP))
}

fn accessory_set(w: &mut World) -> Check {
    w.gm("%lv 75")?;
    w.empty_bag(A);
    for code in ["iieam01", "iieam02", "iaeam01", "iaeam02"] {
        w.wear_small(A, code)?;
    }
    let got = set_on(w, A, "setem01", 4, 3)?;
    ensure(got == [0, 0x3C, 0x05, 0, 0, 3], || format!("answer {got:?}"))?;
    Ok("set 1340 on, 3 effects".to_string())
}

fn third_amulet(w: &mut World) -> Check {
    let third = w.item(A, "iaeam01")?;
    let no = w.ask(A, (7, 11), b().pos(0, third, 1).u16(0xFFFF), (7, 12))?;
    ensure(no.b(0) != 0, || "a third amulet is on".to_string())?;
    Ok(format!("code {}", no.b(0)))
}

fn upgrade(w: &mut World) -> Check {
    w.gm("%100succ")?;
    w.empty_bag(A);
    // A weapon with sockets that takes this talic.
    let sword = (0..2_000u16)
        .find_map(|i| {
            let p = w.tables.get_item_proto(6, i)?;
            (p.exist && p.max_upgrade_sockets >= 3 && p.allows_race_sex(2)).then_some(p.code)
        })
        .ok_or("no weapon with sockets")?;
    let weapon = w.item(A, &sword)?;
    let talic = w.item(A, "irtal01")?;
    let body = b().pos(0, weapon, 1).pos(0, talic, 1).pos(0, 0xFFFF, 0).u8(0).zeros(16);
    w.ask_code(A, (7, 17), body, (7, 18), 0).map_err(|e| format!("{sword}: {e}"))?;
    w.relog(A)?;
    let level = |w: &World| {
        let list = &w.p(A).m_dbInven.m_pStorageList;
        let item = list.iter().find(|i| i.m_bLoad && i.m_byTableCode == 6);
        item.map(|i| (i.m_wSerial, GetItemUpgedLv(i.m_dwLv)))
    };
    let (weapon, now) = level(w).ok_or("the weapon is lost")?;
    ensure(now == 1, || format!("+{now} after the relog"))?;
    w.empty_talics(A);
    let stone = w.item(A, "irtal14")?;
    let tool = w.item(A, "immmm01")?;
    let body = b().pos(0, weapon, 1).pos(0, stone, 1).pos(0, tool, 1);
    w.ask_code(A, (7, 19), body, (7, 20), 0)?;
    let back = w.count(A, "irtal01");
    ensure(level(w).is_some_and(|l| l.1 == 0), || "the level did not go down".to_string())?;
    ensure(back == 1, || format!("{back} talics came back"))?;
    w.gm("%100succ")?;
    Ok(format!("{sword} +1, downgrade gives the talic back"))
}

impl World {
    fn empty_talics(&mut self, who: usize) {
        for item in &mut self.pm(who).m_dbInven.m_pStorageList {
            if item.m_byTableCode == 18 {
                *item = Default::default();
            }
        }
    }

    /// The materials of a recipe, as positions in the bag, and how many.
    fn materials(&mut self, who: usize, cells: &[(Code, i32)]) -> Res<(Body, u8)> {
        let mut body = b();
        let mut kinds = 0;
        for (code, need) in cells.iter().filter(|c| c.1 > 0) {
            let serial = self.give(who, code_str(code), *need as u64)?;
            body = body.pos(0, serial, *need as u8);
            kinds += 1;
        }
        Ok((body, kinds))
    }

    fn known(&self, code: &str) -> bool {
        self.tables.get_item_proto_by_code(code).is_some_and(|p| p.exist)
    }
}

fn make(w: &mut World) -> Check {
    let race = w.p(B).m_byRaceCode;
    let class = (0..200u16)
        .find_map(|i| {
            let code = w.tables.m_tblClass.GetRecord(usize::from(i))?.get(4..8)?.to_vec();
            let code = String::from_utf8(code).ok()?;
            let fits = code.starts_with('C') && w.tables.class_row(i)?.m_bMKToolUsable[1] != 0;
            fits.then_some(code)
        })
        .ok_or("no Cora class makes armour")?;
    let number = (0..2_387u16)
        .find(|i| {
            w.tables.make_recipe(*i).is_some_and(|r| {
                let armour = w.tables.get_item_proto_by_code(&r.code).is_some_and(|p| p.table_code < 5);
                armour
                    && r.allows(race)
                    && r.m_nMakeMastery <= 1
                    && r.m_listMaterial.iter().all(|(c, n)| *n <= 0 || w.known(code_str(c)))
            })
        })
        .ok_or("no easy recipe")?;
    let recipe = w.tables.make_recipe(number).ok_or("no recipe")?;
    w.set_class(B, "CFB0")?;
    w.empty_bag(B);
    let tool = w.item(B, "immmm01")?;
    let (list, kinds) = w.materials(B, &recipe.m_listMaterial)?;
    let mut body = b().pos(0, tool, 1).u16(number).u8(kinds);
    body.0.extend(list.0);
    body.0.resize(407, 0);
    let no = w.ask(B, (7, 15), body.clone(), (7, 16))?;
    ensure(no.b(0) == 7, || format!("a class that cannot craft: code {}", no.b(0)))?;
    w.set_class(B, &class)?;
    // The class of the bot changed with a relog; the serials are new.
    w.empty_bag(B);
    let tool = w.item(B, "immmm01")?;
    let (list, kinds) = w.materials(B, &recipe.m_listMaterial)?;
    let mut body = b().pos(0, tool, 1).u16(number).u8(kinds);
    body.0.extend(list.0);
    body.0.resize(407, 0);
    let slot = usize::from(w.slot(B));
    w.sim.players[slot].m_bCheat_100SuccMake = true;
    let got = w.ask(B, (7, 15), body, (7, 16))?;
    w.pm(B).m_bCheat_100SuccMake = false;
    ensure(got.b(0) == 0, || format!("{class}, {}: code {}", recipe.code, got.b(0)))?;
    let left: u64 = recipe.m_listMaterial.iter().filter(|c| c.1 > 0).map(|c| w.count(B, code_str(&c.0))).sum();
    ensure(w.count(B, &recipe.code) > 0 && left == 0, || format!("{left} materials left"))?;
    Ok(format!("{class} made {}; other class: code 7", recipe.code))
}

fn combine_and_box(w: &mut World) -> Check {
    w.empty_bag(B);
    let number = (0..500u16)
        .find(|i| w.tables.combine_recipe(*i).is_some_and(|r| r.code == "bxchr01" && r.m_dwFee == 50_000))
        .ok_or("no recipe for bxchr01")?;
    let recipe = w.tables.combine_recipe(number).ok_or("no recipe")?;
    w.pm(B).m_dwDalant = 100_000;
    let (list, kinds) = w.materials(B, &recipe.m_Material)?;
    let mut body = b().u16(number).u16(0xFFFF).u8(kinds);
    body.0.extend(list.0);
    body.0.resize(405, 0);
    w.ask_code(B, (7, 28), body, (7, 29), 0)?;
    ensure(w.p(B).m_dwDalant == 50_000, || format!("{} Dalant left", w.p(B).m_dwDalant))?;
    ensure(w.count(B, "bxchr01") == 1, || "no box".to_string())?;
    let kind = w.tables.get_item_proto_by_code("bxchr01").ok_or("no box item")?;
    let list = &w.p(B).m_dbInven.m_pStorageList;
    let same = |i: &&zs_sim::inventory::_STORAGE_LIST_db_con| {
        i.m_bLoad && (i.m_byTableCode, i.m_wItemIndex) == (kind.table_code, kind.item_index)
    };
    let serial = list.iter().find(same).map(|i| i.m_wSerial).ok_or("no box")?;
    let number = (0..2_686u16)
        .find(|i| w.tables.box_recipe(*i).is_some_and(|r| r.code == "bxchr01"))
        .ok_or("the box has no content")?;
    w.send(B, (7, 30), b().u16(number).u16(serial))?;
    let got = w.got(B, (7, 31)).or_else(|| w.got(B, (7, 62))).ok_or("no answer to the box")?;
    ensure(got.b(0) == 0, || format!("box: code {}", got.b(0)))?;
    ensure(w.count(B, "bxchr01") == 0, || "the box is still there".to_string())?;
    let item = w.tables.item_code(got.b(1), got.w(2)).unwrap_or_default();
    Ok(format!("50,000 Dalant, the box gave {item}"))
}

fn hero_npc(w: &mut World) -> Check {
    let race = w.p(B).m_byRaceCode;
    let tables = w.tables.clone();
    let list = &tables.craft.combine_ex;
    let (number, recipe) = list
        .iter()
        .enumerate()
        .find(|(_, r)| {
            r.m_bCombineExist
                && r.allows(race)
                && !r.m_bSelectItem
                && r.m_nOperationCount == 1
                && r.m_dwCommit <= 100_000_000
                && r.m_listOutput.iter().map(|o| o.m_dwPdProp).sum::<u32>() == 10_000
                && r.m_listOutput.iter().all(|o| w.known(code_str(&o.code)))
                && r.m_Material.iter().all(|m| m.m_nDur <= 0 || w.known(code_str(&m.code)))
                && r.m_Material.iter().all(|m| m.m_nDur < 100)
        })
        .ok_or("no sure combination")?;
    w.empty_bag(B);
    w.pm(B).m_dwDalant = recipe.m_dwCommit;
    let mut cells = b();
    let mut count = 0;
    for cell in recipe.m_Material.iter().filter(|m| m.m_nDur > 0) {
        let serial = w.give(B, code_str(&cell.code), cell.m_nDur as u64)?;
        if cell.m_dwUpt != u32::MAX {
            let list = &mut w.pm(B).m_dbInven.m_pStorageList;
            if let Some(item) = list.iter_mut().find(|i| i.m_wSerial == serial) {
                item.m_dwLv = cell.m_dwUpt;
            }
        }
        cells = cells.pos(0, serial, cell.m_nDur as u8);
        count += 1;
    }
    let mut body = b().u32(number as u32).u8(count);
    body.0.extend(cells.0);
    body.0.resize(25, 0);
    let got = w.ask_code(B, (7, 32), body.u32(1).u32(5).u32(0), (7, 33), 0)?;
    let key = got.d(6);
    let before = w.p(B).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    w.relog(B)?;
    let again = w.need(B, (7, 33)).map_err(|_| "the window does not come back after the relog")?;
    ensure(again.d(6) == key, || "another result after the relog".to_string())?;
    let take = b().u8(1).u32(key).zeros(25);
    w.ask_code(B, (7, 35), take.clone(), (7, 36), 0)?;
    let after = w.p(B).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    ensure(after > before, || "no item arrived".to_string())?;
    let twice = w.ask(B, (7, 35), take, (7, 36))?;
    ensure(twice.b(0) == 14, || format!("taken twice: code {}", twice.b(0)))?;
    Ok("the window comes back, the result can be taken once".to_string())
}

fn stack(w: &mut World) -> Check {
    w.empty_bag(B);
    let potion = w.give(B, "ipchp01", 200)?;
    w.ask_code(B, (7, 5), b().pos(0, potion, 200), (7, 6), 0)?;
    ensure(w.count(B, "ipchp01") == 0, || "still in the bag".to_string())?;
    let owner = w.bots[B].serial;
    let found = w.sim.m_ItemBoxes.iter().rfind(|x| x.m_bLive && x.m_Item.m_dwDur == 200);
    let index = found.map(|x| x.m_wBoxIndex).ok_or_else(|| format!("no box of {owner} with 200"))?;
    w.skip(3_000);
    w.ask_code(B, (7, 2), b().u16(index).u16(0xFFFF), (7, 3), 0)?;
    ensure(w.count(B, "ipchp01") == 200, || format!("{} after taking", w.count(B, "ipchp01")))?;
    let list = &w.p(B).m_dbInven.m_pStorageList;
    let potion = list.iter().find(|i| i.m_bLoad).map(|i| i.m_wSerial).ok_or("empty bag")?;
    w.ask_code(B, (7, 5), b().pos(0, potion, 10), (7, 6), 0)?;
    ensure(w.count(B, "ipchp01") == 190, || format!("{} left", w.count(B, "ipchp01")))?;
    Ok(String::new())
}

fn fire_cracker(w: &mut World) -> Check {
    let code = w.tables.item_code(32, 0).ok_or("no fire cracker")?;
    w.meet(A, B)?;
    let serial = w.item(B, &code)?;
    w.ask_code(B, (7, 37), b().u16(serial), (7, 38), 0)?;
    for who in [A, B] {
        w.need(who, (7, 39))?;
    }
    Ok(code)
}

fn mount(w: &mut World) -> Check {
    w.set_class(B, "CWB0")?;
    w.grow(B, 50)?;
    w.empty_bag(B);
    let race = w.p(B).m_byRaceCode;
    let cloak = (0..2_000u16)
        .find_map(|i| {
            let p = w.tables.get_item_proto(7, i)?;
            (p.exist && p.allows_race_sex(race) && !w.tables.is_mount_item(7, i)).then_some(p.code)
        })
        .ok_or("no cloak for this race")?;
    w.wear(B, &cloak)?;
    let worn_cloak = |w: &World| {
        let c = &w.p(B).m_dbEquip.m_pStorageList[usize::from(CLOAK_PART)];
        c.m_bLoad.then_some(c.m_wItemIndex)
    };
    let before = worn_cloak(w);
    ensure(w.skill(B, false, RIDE_MOUNT_SKILL_INDEX, B)? == 22, || "rides without a mount".into())?;
    w.wear(B, "ivevc01")?;
    ensure(worn_cloak(w) == before, || "the mount pushed the cloak out".into())?;
    let speed = |w: &World| w.p(B).m_EP.plus(plus::MOVE_SPEED);
    let on_foot = speed(w);
    w.heal(B);
    let code = w.skill(B, false, RIDE_MOUNT_SKILL_INDEX, B)?;
    ensure(code == 0, || format!("Ride Mount: code {code}"))?;
    let riding = speed(w);
    ensure(riding > on_foot, || format!("speed stays {riding}"))?;
    w.relog(B)?;
    ensure(w.p(B).ride_effect_slot().is_none(), || "the ride came back after the relog".into())?;
    let state = w.all(B, (250, 16));
    let serial = w.p(B).m_Mount.as_ref().map(|m| m.m_wSerial).ok_or("the mount is lost")?;
    ensure(state.len() == 1 && state[0].get(6) == Some(&1), || format!("[250, 16]: {state:?}"))?;
    ensure(worn_cloak(w) == before, || "the cloak is gone after the relog".into())?;
    let off = w.ask(B, (7, 13), b().pos(1, serial, 1), (7, 14))?;
    ensure(off.b(0) == 0 && w.p(B).m_Mount.is_none(), || format!("take off: {off:?}"))?;
    ensure(w.in_bag(B, serial).is_some(), || "the mount is not in the bag".into())?;
    w.clear();
    w.relog(A)?;
    ensure(w.all(A, (250, 16)).is_empty(), || "[250, 16] without a mount".into())?;
    Ok(format!("cloak {cloak} stays; speed {on_foot} -> {riding}"))
}
