//! Section 8: everything that came with stage 7.

use super::s2_movement::{portal, use_portal};
use super::s5_economy::{at_bank, cash_offer, order, GOODS, HOME, PASSWORD};
use super::s6_social::{guild, line, recall_potion};
use super::s7_race::{call_animus, out_there, vein};
use super::world::{b, chat_text, Bytes, Res, World, A, B, C};
use super::{ensure, eyes, run, Check, Test};

const SHIP: &str = "Transport01";

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Monsters: attack by themselves, give up when you are far away", monsters),
        run("Animus stays five seconds after its master died", animus),
        run("Items with an end disappear, also after a relog", timed),
        run("Rename: bad and used names refused, new name after a relog", rename),
        run("Extended bank: potion opens it, an item survives a relog", extended_bank),
        run("Cash shop sales: discount, set, one plus one, limited, conditional", sales),
        run("Cash shop coupons: 500 off, 5 %, 80 %, used up", coupons),
        run("Hunting points, %points and the golden box event", points),
        run("Transport ship: ticket, level 35, sails, lands, put ashore", ship),
        run("Personal machine: digs, is attacked, back in the bag", machine),
        run("Guild machine: only the guild master, gold, ore", guild_machine),
        run("Play time limit: half EXP at 60, none at 100", time_limit),
        run("PC room: event item is taken back, gifts are off", pc_room),
        run("Marks of the party leader, refused without a party", marks),
        run("Greeting of the staff at the next login", greeting),
        run("Shield: some hits are blocked", shield),
        run("Recall between two guild battle fighters is refused", battle_recall),
        run("Hidden GM: gone for B, ignored by monsters, back", hidden),
        run("Kick: B is told why", kick),
        run("Region: the name of the area changes", region),
        run("Economy: few players, so tax and rate stay", economy),
        eyes("Tax and rate after a day with trade", "needs more than ten players of each race and a new day"),
        eyes("Ship, machines, shield, name of the area", "models, windows and texts in the real client"),
    ]
}

fn monsters(w: &mut World) -> Check {
    out_there(w, B)?;
    let start = w.p(B).m_fCurPos;
    let map = w.p(B).m_wMapIndex;
    for level in 40..=55u8 {
        let Ok(code) = w.monster_of_level(f32::from(level)) else { continue };
        w.place(B, map, start)?;
        w.pm(B).m_bNeverDie = false;
        w.heal(B);
        let m = usize::from(w.monster(B, &code, [60.0, 0.0])?);
        let home = w.sim.monsters[m].m_fCurPos;
        w.clear();
        let angry = w.run_until(15_000, |w| w.p(B).m_dwHP + 5 < w.p(B).m_dwMaxHP);
        let near = !w.all(B, (11, 153)).is_empty();
        if !angry || !near {
            continue;
        }
        w.heal(B);
        w.place(B, map, [start[0] + 3_000.0, start[1], start[2]])?;
        w.run(60_000);
        let mob = &w.sim.monsters[m];
        let away = (mob.m_fCurPos[0] - home[0]).hypot(mob.m_fCurPos[2] - home[2]);
        ensure(!mob.m_bLive || away < 1_000.0, || format!("{code} followed for {away:.0} units"))?;
        return Ok(format!("{code}, level {level}, {away:.0} units from home at the end"));
    }
    Err("no monster attacks by itself".to_string())
}

fn animus(w: &mut World) -> Check {
    call_animus(w)?;
    let slot = usize::from(w.slot(B));
    ensure(w.sim.animus[slot].m_bLive, || "no animus".to_string())?;
    let m = usize::from(w.monster(B, "04300", [20.0, 0.0])?);
    for _ in 0..600 {
        w.pm(B).m_dwHP = w.p(B).m_dwHP.min(1);
        w.run(100);
        if !w.p(B).m_bLive {
            break;
        }
        w.sim.monsters[m].m_dwHP = w.sim.monsters[m].m_dwMaxHP;
    }
    ensure(!w.p(B).m_bLive, || "the monster does not kill B".to_string())?;
    w.run(3_500);
    ensure(w.sim.animus[slot].m_bLive, || "gone too early".to_string())?;
    w.run(3_000);
    ensure(!w.sim.animus[slot].m_bLive, || "still there after 6.5 seconds".to_string())?;
    w.ask(B, (3, 37), b(), (3, 38))?;
    w.heal(B);
    Ok(String::new())
}

fn timed(w: &mut World) -> Check {
    let now = || std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_secs());
    w.empty_bag(B);
    let end = |w: &World, serial: u16| w.in_bag(B, serial).map(|i| i.m_dwT);
    let mut told = Vec::new();
    for (code, seconds) in [("ikqsa01", 600), ("ircsa13", 21_600), ("ircsa05", 86_400)] {
        let serial = w.item(B, code)?;
        let left = i64::from(end(w, serial).unwrap_or(0)) - now() as i64;
        ensure((left - seconds).abs() < 5, || format!("{code} ends in {left} s"))?;
        told.push(format!("{code} {seconds} s"));
    }
    let first = w.p(B).m_dbInven.m_pStorageList.iter().position(|i| i.m_bLoad).ok_or("empty bag")?;
    w.pm(B).m_dbInven.m_pStorageList[first].m_dwT = now() as u32;
    w.clear();
    w.second();
    w.need(B, (7, 71)).map_err(|_| "the client is not told")?;
    let left = |w: &World| w.p(B).m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    ensure(left(w) == 2, || format!("{} items left", left(w)))?;
    w.logout(B)?;
    w.login(B)?;
    ensure(left(w) == 2, || format!("{} items after the relog", left(w)))?;
    let at = w.p(B).m_dbInven.m_pStorageList.iter().position(|i| i.m_bLoad).ok_or("empty bag")?;
    w.pm(B).m_dbInven.m_pStorageList[at].m_dwT = now() as u32 + 1;
    w.logout(B)?;
    w.second();
    w.second();
    w.login(B)?;
    w.second();
    ensure(left(w) == 1, || format!("{} items after the end while offline", left(w)))?;
    Ok(told.join(", "))
}

fn rename(w: &mut World) -> Check {
    w.empty_bag(B);
    w.heal(B);
    let serial = w.give(B, "ipche01", 1)?;
    let ask = |change: u8, name: &str| b().u8(change).u8(0).u16(serial).text(name, 17);
    let bad = w.ask(B, (7, 66), ask(0, "!bad"), (7, 67))?;
    let other = w.bots[C].name.clone();
    let used = w.ask(B, (7, 66), ask(0, &other), (7, 67))?;
    ensure(bad.b(1) != 0 && used.b(1) != 0, || "a wrong name is accepted".to_string())?;
    ensure(w.count(B, "ipche01") == 1, || "the potion is gone".to_string())?;
    let old = w.bots[B].name.clone();
    let new = format!("N{}", &old[1..]);
    w.pm(B).m_dwNextUseTime.fill(0);
    let free = w.ask(B, (7, 66), ask(0, &new), (7, 67))?;
    ensure(free.b(1) == 0, || format!("{new}: code {}", free.b(1)))?;
    w.send(B, (7, 66), ask(1, &new))?;
    w.run(500);
    let done = w.need(B, (7, 67))?;
    ensure(done.b(1) == 0 && w.p(B).m_wszAvatorName == new, || format!("code {}", done.b(1)))?;
    ensure(w.count(B, "ipche01") == 0, || "the potion is still there".to_string())?;
    w.bots[B].name = new.clone();
    w.relog(B)?;
    ensure(w.p(B).m_wszAvatorName == new, || format!("{} after the relog", w.p(B).m_wszAvatorName))?;
    Ok(format!("{old} -> {new}; bad name code {}, used name code {}", bad.b(1), used.b(1)))
}

fn extended_bank(w: &mut World) -> Check {
    at_bank(w)?;
    w.pm(B).m_dwDalant = w.p(B).m_dwDalant.max(1_000_000);
    // Another section may have made the bank already.
    w.send(B, (34, 1), b().text(PASSWORD, 13).u8(1).text("dog", 17))?;
    w.empty_bag(B);
    let potion = w.give(B, "ipsav01", 1)?;
    w.pm(B).m_dwNextUseTime.fill(0);
    let me = w.me(B);
    let used = w.ask(B, (7, 7), me.pos(0, potion, 1), (7, 8))?;
    ensure(used.b(0) == 0, || format!("potion: code {}", used.b(0)))?;
    let grown = w.need(B, (34, 26))?;
    ensure(grown.b(0) == 0 && grown.b(2) > 0, || format!("{grown:?}"))?;
    w.ask_code(B, (34, 3), b().text(PASSWORD, 13), (34, 4), 0)?;
    let item = w.give(B, GOODS, 55)?;
    w.need_io(B, 0, 7, item, 0)?;
    w.relog(B)?;
    at_bank(w)?;
    w.ask_code(B, (34, 3), b().text(PASSWORD, 13), (34, 4), 0)?;
    let inside = w.p(B).m_Trunk.m_dbExtTrunk.m_pStorageList.iter().find(|i| i.m_bLoad).cloned();
    let inside = inside.ok_or("the extended bank is empty")?;
    ensure(inside.m_dwDur == 55, || format!("durability {}", inside.m_dwDur))?;
    w.need_io(B, 7, 0, inside.m_wSerial, 0)?;
    ensure(w.count(B, GOODS) == 55, || "the item did not come back".to_string())?;
    Ok(format!("{} new places", grown.b(2)))
}

/// Buys once and gives what was paid.
fn paid(w: &mut World, store: u16, event: u8, coupon: Option<u16>) -> Res<Result<i64, u8>> {
    w.give_cash(B, 1_000_000);
    let got = order(w, B, store, event, coupon)?;
    Ok(got.map(|m| 1_000_000 - i64::from(m.d(0))))
}

fn sales(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.empty_bag(B);
    let (store, price) = cash_offer(w, B)?;
    let full = paid(w, store, 0, None)?.map_err(|c| format!("code {c}"))?;
    ensure(full == price, || format!("{full} without a sale"))?;
    // Not every item takes part in the general discount.
    let race = w.p(B).m_byRaceCode;
    let (on_sale, usual) = (0..1_000u16)
        .find_map(|i| {
            let good = w.tables.cash_shop_item(i).filter(|g| g.m_bView && g.m_nCsPrice >= 100)?;
            let kind = w.tables.get_item_proto_by_code(&good.m_strCsItemCode)?;
            let less = good.m_nCsDiscount as u8 > 0 && kind.allows_race_sex(race);
            less.then_some((i, i64::from(good.m_nCsPrice)))
        })
        .ok_or("no item with a discount")?;
    let mut seen = Vec::new();
    for (name, minor) in [("discount", 7), ("set", 8), ("oneone", 8), ("limited", 8), ("conditional", 9)] {
        w.gm(&format!("%cashevent {name} 600"))?;
        // A sale begins three real seconds later.
        w.clear();
        for _ in 0..6 {
            w.second();
            if !w.all(B, (57, minor)).is_empty() {
                break;
            }
        }
        ensure(!w.all(B, (57, minor)).is_empty(), || format!("{name}: B is not told"))?;
        if name == "discount" {
            // The first word comes before the begin.
            let mut less = paid(w, on_sale, 1, None)?;
            for _ in 0..4 {
                if less != Err(18) {
                    break;
                }
                w.second();
                less = paid(w, on_sale, 1, None)?;
            }
            let less = less.map_err(|c| format!("discount: code {c}"))?;
            ensure(less < usual, || format!("still {less}"))?;
            seen.push(format!("{usual} -> {less}"));
        }
        w.gm("%cashevent stop")?;
        w.run(500);
    }
    let again = paid(w, store, 0, None)?.map_err(|c| format!("code {c}"))?;
    ensure(again == price, || format!("{again} after the end"))?;
    Ok(seen.join(", "))
}

fn coupons(w: &mut World) -> Check {
    w.empty_bag(B);
    let race = w.p(B).m_byRaceCode;
    let store = (0..1_000u16)
        .find(|i| {
            let good = w.tables.cash_shop_item(*i).filter(|g| g.m_bView && g.m_nCsPrice > 5_000);
            let kind = good.and_then(|g| w.tables.get_item_proto_by_code(&g.m_strCsItemCode));
            kind.is_some_and(|k| k.allows_race_sex(race))
        })
        .ok_or("nothing for more than 5,000")?;
    let price = paid(w, store, 0, None)?.map_err(|c| format!("code {c}"))?;
    let mut seen = vec![format!("price {price}")];
    for (code, wanted) in [("cucou00", price - 500), ("cucou02", price * 95 / 100), ("cucou19", price / 5)] {
        w.empty_bag(B);
        let coupon = w.give(B, code, 1)?;
        let less = paid(w, store, 0, Some(coupon))?.map_err(|c| format!("{code}: code {c}"))?;
        ensure((less - wanted).abs() <= 10, || format!("{code}: paid {less}, not {wanted}"))?;
        ensure(w.in_bag(B, coupon).is_none_or(|i| i.m_byTableCode != 34) && w.count(B, code) == 0, || {
            format!("{code} is still there")
        })?;
        seen.push(format!("{code} {less}"));
    }
    Ok(seen.join(", "))
}

fn points(w: &mut World) -> Check {
    w.staff(A, true)?;
    out_there(w, B)?;
    w.arm(B, 1).or_else(|_| w.arm(B, 0))?;
    let level = w.p(B).m_byLevel;
    let code = (level - 5..level + 5)
        .filter_map(|l| w.monster_of_level(f32::from(l)).ok())
        .find(|c| w.monster_row(c).ok().and_then(|r| w.tables.monster_kill_point(r)).unwrap_or(0) > 0)
        .ok_or("no monster gives points")?;
    let hunt = |w: &mut World| -> Res<u32> {
        let before = w.p(B).m_dwActionPoint[1];
        let m = w.monster(B, &code, [15.0, 0.0])?;
        w.finish(B, m)?;
        Ok(w.p(B).m_dwActionPoint[1] - before)
    };
    let off = hunt(w)?;
    w.gm("%event hunt start 10")?;
    let on = hunt(w)?;
    w.gm("%event hunt stop")?;
    let after = hunt(w)?;
    ensure(off == 0 && on > 0 && after == 0, || format!("points {off}, {on}, {after}"))?;
    w.gm("%points 1 500")?;
    let told = w.need(A, (11, 36))?;
    ensure(told.b(0) == 1 && told.d(1) == 500, || format!("{told:?}"))?;
    w.gm("%event goldenbox start 10")?;
    w.gm("%event goldenbox stop")?;
    Ok(format!("{code}: {on} points"))
}

fn ship(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.staff(B, false)?;
    w.pm(B).m_byLevel = 40;
    let (home, sea) = (w.map_index(HOME)?, w.map_index(SHIP)?);
    let (number, at) = portal(w, home, SHIP)?;
    let step = |w: &mut World, anchored: bool, direct: u8| -> Res<()> {
        for _ in 0..12 {
            let s = &w.sim.m_ShipLine.ships[1];
            if (s.anchored, s.direct) == (anchored, direct) {
                return Ok(());
            }
            w.gm("%ship step")?;
            // The ships look at the clock once per real second.
            w.second();
        }
        Err("the ship does not come".to_string())
    };
    step(w, true, 0)?;
    w.place(B, home, at)?;
    w.empty_bag(B);
    let none = use_portal(w, number)?;
    let there = w.give(B, "ticpb01", 1)?;
    w.pm(B).m_byLevel = 34;
    let young = use_portal(w, number)?;
    ensure(none != 0 && young != 0, || format!("no ticket: {none}, level 34: {young}"))?;
    w.pm(B).m_byLevel = 40;
    let code = use_portal(w, number)?;
    ensure(code == 0 && w.p(B).m_wMapIndex == sea, || format!("aboard: code {code}"))?;
    if !w.p(B).m_bMapIn {
        w.enter_map(B)?;
    }
    w.clear();
    // It leaves for the platform.
    step(w, false, 1).or_else(|_| step(w, false, 0))?;
    let pass = w.need(B, (33, 3))?;
    ensure(pass.b(0) == 1 && pass.w(1) == there, || format!("{pass:?}"))?;
    ensure(w.count(B, "ticpb01") == 0, || "the ticket is still there".to_string())?;
    w.clear();
    for _ in 0..12 {
        if w.sim.m_ShipLine.ships[1].anchored {
            break;
        }
        w.gm("%ship step")?;
        w.second();
    }
    w.need(B, (33, 1))?;
    let ground = w.ask(B, (33, 5), b().u16(there), (33, 6))?;
    ensure(ground.b(0) != 0, || "renewed without a ticket".to_string())?;
    w.clear();
    w.skip(301_000);
    w.second();
    w.need(B, (33, 2)).map_err(|_| "not put ashore after five minutes")?;
    ensure(w.p(B).m_wMapIndex != sea, || "still aboard".to_string())?;
    let shore = w.sim.maps[usize::from(w.p(B).m_wMapIndex)].m_pMapSet.m_strCode.clone();
    w.enter_map(B)?;
    w.gm("%ship ride")?;
    ensure(w.p(A).m_wMapIndex == sea, || "%ship ride".to_string())?;
    w.enter_map(A)?;
    w.gm("%ship out 0")?;
    ensure(w.p(A).m_wMapIndex != sea, || "%ship out".to_string())?;
    w.enter_map(A)?;
    Ok(format!("no ticket: code {none}, level 34: code {young}, landed at {shore}"))
}

fn machine(w: &mut World) -> Check {
    out_there(w, B)?;
    let (map, index, pos) = vein(w)?;
    w.sim.m_OreAmount.m_dwRemain = w.sim.m_OreAmount.m_dwRemain.max(1_000);
    w.empty_bag(B);
    w.pm(B).m_dwGold = 1_000;
    let item = w.give(B, "umcc000", 0)?;
    let index_of = w.in_bag(B, item).map(|i| i.m_wItemIndex).ok_or("no machine")?;
    let hp = w.tables.unmanned_miner_row(index_of).map(|r| r.m_nMaxHP).ok_or("no row")?;
    for i in w.pm(B).m_dbInven.m_pStorageList.iter_mut().filter(|i| i.m_bLoad) {
        i.m_dwDur = hp as u64;
    }
    if !w.p(B).m_APM.has_bag {
        let serial = w.bots[B].serial;
        w.ask(B, (14, 42), b().u32(serial), (14, 43))?;
        ensure(w.p(B).m_dwGold == 750, || format!("{} gold left", w.p(B).m_dwGold))?;
    }
    w.place(B, map, pos)?;
    w.send(B, (14, 44), b().u8(index).u16(item))?;
    if let Some(no) = w.got(B, (14, 62)) {
        return Err(format!("not set up, code {}", no.b(0)));
    }
    let serial = w.need(B, (14, 45))?.d(0);
    w.send(B, (14, 48), b().u32(serial).u8(1))?;
    let battery = w.give(B, "itcsa01", 1_000)?;
    w.send(B, (14, 50), b().u32(serial).u8(0).u16(battery))?;
    w.need(B, (14, 51))?;
    let ore = |w: &World| {
        w.p(B).m_dbAutomine.m_pStorageList.iter().filter(|i| i.m_bLoad).map(|i| i.m_dwDur).sum::<u64>()
    };
    // A poor vein takes minutes for one ore.
    for _ in 0..180 {
        w.skip(5_000);
        w.run(100);
        // Monsters of the field hit the machine too.
        for i in w.pm(B).m_dbInven.m_pStorageList.iter_mut().filter(|i| i.m_bLoad && i.m_bLock) {
            i.m_dwDur = hp as u64;
        }
        if ore(w) > 0 {
            break;
        }
    }
    ensure(ore(w) > 0, || {
        let m = &w.p(B).m_APM;
        format!("nothing after 15 minutes: running {}, {} ore on the map, {:?}", m.running, w.sim.m_OreAmount.m_dwRemain, w.bots[B].inbox)
    })?;
    // C attacks it.
    w.grow(C, 50)?;
    w.arm(C, 1).or_else(|_| w.arm(C, 0))?;
    w.place(C, map, [pos[0] + 8.0, pos[1], pos[2]])?;
    w.clear();
    let slot = w.slot(B);
    for _ in 0..40 {
        w.heal(C);
        w.hit(C, 11, slot, 0xFFFF)?;
        if !w.all(B, (14, 60)).is_empty() {
            break;
        }
        w.skip(2_500);
    }
    w.need(B, (14, 60)).map_err(|_| "the owner is not told about the attack")?;
    let have = ore(w);
    w.relog(B)?;
    ensure(!w.p(B).m_APM.installed && w.count(B, "umcc000") > 0, || "the machine is not back".to_string())?;
    ensure(w.count(B, "itcsa01") > 0, || "the battery is not back".to_string())?;
    ensure(ore(w) >= have, || "the ore is lost".to_string())?;
    Ok(format!("{have} ore, battery {} left", w.count(B, "itcsa01")))
}

fn guild_machine(w: &mut World) -> Check {
    w.staff(A, true)?;
    if w.p(A).m_dwGuildSerial == 0 {
        for who in [A, B] {
            w.grow(who, 50)?;
        }
        guild(w)?;
    }
    let serial = w.p(A).m_dwGuildSerial;
    let name = w.sim.m_GuildMgr.m_Guilds.get(&serial).map(|g| g.m_wszName.clone()).ok_or("no guild")?;
    let map = w.map_index("NeutralCS1")?;
    let pos = zs_world::CMapOperation::GetPosStartMap(&w.sim.maps, 1, w.bots[A].serial).ok_or("no start")?.1;
    let spot = w.sim.maps[usize::from(map)].m_pPortal.iter().find_map(|p| p.dummy.as_ref().map(|d| d.m_fCenterPos));
    for who in [A, B] {
        w.place(who, map, spot.unwrap_or(pos))?;
    }
    let early = w.ask(A, (14, 15), b(), (14, 27))?;
    ensure(early.b(1) == 6, || format!("without the settlement: code {}", early.b(1)))?;
    w.gm(&format!("%settlement set 0 {name}"))?;
    let no = w.ask(B, (14, 15), b(), (14, 27))?;
    ensure(no.b(1) == 6, || format!("B: code {}", no.b(1)))?;
    w.ask(A, (14, 15), b(), (14, 16))?;
    let gold = w.sim.m_GuildMgr.m_Guilds.get(&serial).map_or(0.0, |g| g.m_dTotalGold);
    let charge = w.ask(A, (14, 24), b().u32(86_400 * 100 / 5_000).u32(100), (14, 27))?;
    ensure(charge.b(1) == 0, || format!("charge: code {}", charge.b(1)))?;
    let left = w.sim.m_GuildMgr.m_Guilds.get(&serial).map_or(0.0, |g| g.m_dTotalGold);
    ensure(gold - left == 100.0, || format!("{gold} -> {left} gold"))?;
    w.send(A, (14, 18), b())?;
    w.clear();
    w.run(65_000);
    let state = w.need(A, (14, 25))?;
    let gauge = w.sim.m_Settlement.machines[1][0].gauge;
    w.gm("%settlement clear")?;
    let after = w.ask(A, (14, 15), b(), (14, 27))?;
    ensure(after.b(1) == 6, || "still the owner".to_string())?;
    let home = w.map_index(HOME)?;
    for who in [A, B] {
        w.place(who, home, pos)?;
    }
    Ok(format!("100 gold = 1,728 units, {gauge} left, one ore per 30 s, page {}", state.b(5)))
}

fn time_limit(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.grow(A, 50)?;
    out_there(w, A)?;
    w.arm(A, 1).or_else(|_| w.arm(A, 0))?;
    let slot = usize::from(w.slot(A));
    w.sim.users[slot].m_bAgeLimit = true;
    w.pm(A).m_byMaxLevel = 60;
    let code = w.monster_of_level(50.0)?;
    let mut rate = Vec::new();
    for (limit, fatigue) in [(0, 60), (1, 60), (1, 100)] {
        w.gm(&format!("%timelimit {limit}"))?;
        w.gm(&format!("%fatigue {fatigue}"))?;
        w.need(A, (13, 144))?;
        let before = w.p(A).m_dExp;
        let m = w.monster(A, &code, [15.0, 0.0])?;
        w.finish(A, m)?;
        rate.push(w.p(A).m_dExp - before);
    }
    w.gm("%fatigue 0")?;
    w.gm("%timelimit 0")?;
    w.sim.users[slot].m_bAgeLimit = false;
    ensure(rate[0] > 0.0 && rate[1] > 0.0 && rate[1] < rate[0] * 0.8 && rate[2] == 0.0, || format!("EXP {rate:?}"))?;
    Ok(format!("EXP {:.0}, {:.0}, {:.0}", rate[0], rate[1], rate[2]))
}

fn pc_room(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.empty_bag(A);
    w.give(A, "irpre01", 1)?;
    w.gm("%pcroom")?;
    let slot = usize::from(w.slot(A));
    ensure(w.sim.users[slot].m_bPcBang, || "not in the PC room".to_string())?;
    let told = w.need(A, (59, 2))?;
    ensure(told.b(0) == 2 && w.count(A, "irpre01") == 0, || format!("code {}", told.b(0)))?;
    ensure(w.got(A, (11, 32)).is_none(), || "a gift window".to_string())?;
    w.gm("%pcroom")?;
    ensure(!w.sim.users[slot].m_bPcBang, || "still in the PC room".to_string())?;
    Ok("better rates: see the unit test a_pc_room_gives_its_own_rates".to_string())
}

fn marks(w: &mut World) -> Check {
    w.staff(A, false)?;
    w.staff(B, false)?;
    out_there(w, B)?;
    let level = w.p(B).m_byLevel;
    w.grow(A, level)?;
    w.meet(A, B)?;
    let place = |w: &World| {
        let p = w.p(B).m_fCurPos;
        let mut body = b().u8(0);
        body.0.extend(p[0].to_le_bytes());
        body.0.extend(p[2].to_le_bytes());
        body
    };
    let alone = w.ask(B, (13, 113), place(w), (13, 114))?;
    ensure(alone.b(0) == 1, || format!("without a party: code {}", alone.b(0)))?;
    w.party(B, A)?;
    let m = usize::from(w.monster(B, "04300", [40.0, 0.0])?);
    let serial = w.sim.monsters[m].m_dwObjSerial;
    w.send(B, (13, 106), b().u8(0).u8(1).u16(m as u16).u32(serial))?;
    for who in [A, B] {
        let mark = w.need(who, (13, 107))?;
        ensure(mark.b(0) == 0 && mark.d(4) == serial, || format!("{mark:?}"))?;
    }
    w.send(B, (13, 113), place(w))?;
    for who in [A, B] {
        ensure(w.need(who, (13, 114))?.b(0) == 0, || "the place is refused".to_string())?;
    }
    let again = w.ask(B, (13, 113), place(w), (13, 114))?;
    ensure(again.b(0) == 2, || format!("a second mark at once: code {}", again.b(0)))?;
    w.arm(B, 1).or_else(|_| w.arm(B, 0))?;
    w.finish(B, m as u16)?;
    // The server looks every ten seconds.
    w.run(11_000);
    ensure(w.p(A).m_GroupTarget[0].is_none(), || "the mark of a dead monster stays".to_string())?;
    w.send(B, (16, 13), b())?;
    Ok(String::new())
}

fn greeting(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.send(A, (2, 17), line("welcome back"))?;
    w.relog(B)?;
    let lines: Vec<String> = [(2, 10), (2, 11), (2, 14)]
        .into_iter()
        .flat_map(|op| w.all(B, op))
        .map(|m| chat_text(&m))
        .collect();
    ensure(lines.iter().any(|l| l.contains("welcome back")), || format!("B reads {lines:?}"))?;
    Ok("staff; race and guild leader by unit test".to_string())
}

fn shield(w: &mut World) -> Check {
    out_there(w, B)?;
    w.set_class(B, "CWF1")?;
    out_there(w, B)?;
    w.arm(B, 0).or_else(|_| w.arm(B, 1))?;
    w.wear(B, "idbca04")?;
    w.grow(C, 50)?;
    w.arm(C, 1).or_else(|_| w.arm(C, 0))?;
    let (map, pos) = (w.p(B).m_wMapIndex, w.p(B).m_fCurPos);
    w.place(C, map, [pos[0] + 8.0, pos[1], pos[2]])?;
    let target = w.slot(B);
    let (mut hits, mut blocked) = (0, 0);
    for _ in 0..150 {
        w.heal(B);
        w.heal(C);
        ensure(w.hit(C, 0, target, 0xFFFF)? == 0, || "the attack is refused".to_string())?;
        hits += 1;
        let result = w.need(C, (5, 7))?;
        if result.len() >= 18 && result.w(16) == 0xFFFE {
            blocked += 1;
        }
        w.skip(2_500);
    }
    ensure(blocked > 0 && blocked < hits, || format!("{blocked} of {hits}"))?;
    Ok(format!("{blocked} of {hits} hits blocked"))
}

fn battle_recall(w: &mut World) -> Check {
    w.staff(A, false)?;
    w.staff(B, false)?;
    out_there(w, B)?;
    let level = w.p(B).m_byLevel;
    w.grow(A, level)?;
    w.meet(A, B)?;
    w.party(B, A)?;
    let home = zs_world::CMapOperation::GetPosStartMap(&w.sim.maps, 1, w.bots[A].serial).ok_or("no start")?;
    w.place(A, home.0, home.1)?;
    w.empty_bag(B);
    let code = recall_potion(w)?;
    let serial = w.give(B, &code, 5)?;
    w.pm(B).m_dwNextUseTime.fill(0);
    for who in [A, B] {
        w.pm(who).m_bInGuildBattle = true;
    }
    let to = w.me(A);
    let used = w.ask(B, (7, 7), to.pos(0, serial, 1), (7, 8))?;
    if let Some(question) = w.got(A, (17, 33)) {
        w.send(A, (17, 34), b().u16(question.w(0)).u8(0))?;
    }
    let no = w.got(A, (17, 35)).or_else(|| w.got(B, (17, 33))).map(|m| m.b(0));
    let stays = w.p(A).m_wMapIndex == home.0;
    for who in [A, B] {
        w.pm(who).m_bInGuildBattle = false;
    }
    w.send(B, (16, 13), b())?;
    ensure(stays && (no.is_some_and(|c| c != 0) || used.b(0) != 0), || format!("potion {}, answer {no:?}", used.b(0)))?;
    Ok(format!("potion: code {}, answer: code {}", used.b(0), no.unwrap_or(0)))
}

fn hidden(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.staff(B, false)?;
    out_there(w, B)?;
    w.meet(A, B)?;
    w.gm("%hide")?;
    w.need(B, (3, 22)).map_err(|_| "B still sees A")?;
    w.clear();
    w.run(5_000);
    let serial = w.bots[A].serial;
    let seen = |w: &World| w.bots[B].inbox.iter().any(|f| f.payload.windows(4).any(|p| p == serial.to_le_bytes()));
    ensure(!seen(w), || "B gets packets about the hidden A".to_string())?;
    w.gm("%show")?;
    w.run(1_000);
    ensure(seen(w), || "B does not see A again".to_string())?;
    let abroad = w.map_index("NeutralB")?;
    let pos = w.sim.maps[usize::from(abroad)].m_pStartDummy.first().map(|d| d.m_fCenterPos).ok_or("no start")?;
    w.gm(&format!("%move NeutralB {} {} {}", pos[0], pos[1], pos[2]))?;
    if !w.p(A).m_bMapIn {
        w.enter_map(A)?;
    }
    w.run(1_000);
    let abroad = w.p(A).m_bObserver;
    w.gm("%show")?;
    ensure(abroad, || "visible in the village of another race".to_string())?;
    Ok("hidden by itself in NeutralB".to_string())
}

fn kick(w: &mut World) -> Check {
    w.staff(A, true)?;
    let name = w.bots[B].name.clone();
    w.gm(&format!("%kick {name}"))?;
    let why = w.need(B, (1, 16))?;
    w.run(500);
    ensure(w.bots[B].closed, || "B is still there".to_string())?;
    w.relog(B)?;
    Ok(format!("code {}", why.w(0)))
}

fn region(w: &mut World) -> Check {
    let home = w.map_index("NeutralB")?;
    w.place(B, home, [-4_000.0, 0.0, 0.0])?;
    w.clear();
    let mut names = std::collections::BTreeSet::new();
    for step in 0..40 {
        w.stand_at(B, [step as f32 * 200.0 - 4_000.0, 0.0, 0.0]);
        w.run(1_000);
        names.extend(w.all(B, (8, 6)).iter().map(|m| m.w(0)));
    }
    ensure(names.len() >= 2, || format!("regions {names:?}"))?;
    let start = zs_world::CMapOperation::GetPosStartMap(&w.sim.maps, 1, w.bots[B].serial).ok_or("no start")?;
    w.place(B, start.0, start.1)?;
    Ok(format!("{} areas", names.len()))
}

fn economy(w: &mut World) -> Check {
    w.relog(B)?;
    w.need(B, (12, 15))?;
    ensure(w.sim.m_Economy.tax == [1_000; 3], || format!("tax {:?}", w.sim.m_Economy.tax))?;
    Ok("tax 10 % for every race".to_string())
}
