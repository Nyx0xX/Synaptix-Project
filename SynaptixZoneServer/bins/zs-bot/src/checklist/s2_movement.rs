//! Section 2: movement, booster, collision and portals.

use zs_world::wall_edits::{CRAG_MINE_BRIDGE_WALK, CRAG_MINE_GATE_WALKS};

use super::world::{b, Bytes, Res, World, A, B};
use super::{ensure, eyes, run, Check, Test};

pub const BOOSTER: u16 = 47;

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Run in the HQ: the other player sees it, no correction", walk),
        run("Booster cloak flies and is seen as an effect", booster),
        run("Booster ends: cancel, cloak off, change of move type", booster_ends),
        run("Portal: outside refused, HQ -> field -> HQ twice", portals),
        run("Crag Mine: %move to the 10 gates and the bridge", staff_move),
        run("Crag Mine: a normal account runs through all 10 gates", gates),
        run("Crag Mine: across the bridge without falling", bridge),
        run("Sitting stops a move", sitting),
        eyes("Walk, run and flight look smooth", "blinking and rubber-banding, also at the gates"),
    ]
}

fn walk(w: &mut World) -> Check {
    w.meet(A, B)?;
    let at = w.p(B).m_fCurPos;
    w.walk(B, 1, [at[0] + 40.0, at[2]])?;
    ensure(w.got(B, (4, 3)).is_none(), || "the move was refused".to_string())?;
    let seen = w.need(A, (4, 4))?;
    ensure(seen.d(0) == w.bots[B].serial, || "[4, 4] is of somebody else".to_string())?;
    w.run_to(B, [at[0] + 120.0, at[2]])?;
    w.need(A, (4, 20)).map_err(|e| format!("the stop is not seen: {e}"))?;
    // A jump over more than 100 units is put back.
    let mut far = w.p(B).m_fCurPos;
    far[0] += 300.0;
    w.walk_from(B, 1, far, [far[0], far[2]])?;
    let no = w.need(B, (4, 3))?;
    ensure(no.b(0) == 11, || format!("a jump gave code {}", no.b(0)))?;
    Ok("120 units; a jump of 300 units is put back".to_string())
}

fn fly(w: &mut World) -> Res<()> {
    // The delay of the booster is three minutes.
    w.skip(181_000);
    let code = w.skill(B, false, BOOSTER, B)?;
    ensure(code == 0, || format!("booster refused, code {code}"))?;
    w.send(B, (4, 31), b().u8(2))?;
    ensure(w.buffs(B).contains(&(0, BOOSTER)), || format!("effects: {:?}", w.buffs(B)))
}

fn booster(w: &mut World) -> Check {
    w.grow(B, 50)?;
    w.meet(A, B)?;
    w.wear(B, "ikcc001")?;
    let plain = w.p(B).calc_add_speed();
    fly(w)?;
    let fast = w.p(B).calc_add_speed();
    ensure(fast > plain && w.p(B).m_byMoveType == 2, || format!("speed {plain} -> {fast}"))?;
    Ok(format!("speed bonus {plain} -> {fast}"))
}

fn landed(w: &World) -> Res<()> {
    let p = w.p(B);
    ensure(!w.buffs(B).contains(&(0, BOOSTER)) && p.m_byMoveType != 2, || {
        format!("still flying: type {}, effects {:?}", p.m_byMoveType, w.buffs(B))
    })
}

fn booster_ends(w: &mut World) -> Check {
    w.send(B, (17, 110), b().u8(1).u8(0).u16(BOOSTER).u32(0xAF1F1))?;
    w.need(B, (17, 11))?;
    landed(w).map_err(|e| format!("cancel: {e}"))?;
    fly(w)?;
    w.send(B, (4, 31), b().u8(1))?;
    landed(w).map_err(|e| format!("move type: {e}"))?;
    fly(w)?;
    let cloak = w.p(B).m_dbEquip.m_pStorageList[7].m_wSerial;
    w.ask_code(B, (7, 13), b().pos(1, cloak, 1), (7, 14), 0)?;
    landed(w).map_err(|e| format!("cloak off: {e}"))?;
    Ok(String::new())
}

/// A portal of `map` to `target` that needs no ticket: its number and place.
pub fn portal(w: &World, map: u16, target: &str) -> Res<(u8, [f32; 3])> {
    let list = &w.sim.maps[usize::from(map)].m_pPortal;
    let found = list.iter().position(|p| p.record.m_strLinkMapCode.eq_ignore_ascii_case(target) && p.dummy.is_some());
    let at = found.ok_or_else(|| format!("no portal from map {map} to {target}"))?;
    let pos = list[at].dummy.as_ref().map(|d| d.m_fCenterPos).unwrap_or_default();
    Ok((at as u8, pos))
}

pub fn use_portal(w: &mut World, number: u8) -> Res<u8> {
    let got = w.ask(B, (8, 1), b().u8(number).none(3), (8, 2))?;
    if got.b(0) == 0 {
        w.enter_map(B)?;
    }
    Ok(got.b(0))
}

fn portals(w: &mut World) -> Check {
    let home = w.map_index("NeutralC")?;
    let field = {
        let list = &w.sim.maps[usize::from(home)].m_pPortal;
        let open = |p: &&zs_world::PortalDummyEntry| p.record.m_bNeedConCheck == 0 && p.dummy.is_some();
        let codes: Vec<String> = list.iter().filter(open).map(|p| p.record.m_strLinkMapCode.clone()).collect();
        let ok = |c: &String| {
            w.map_index(c).is_ok_and(|m| m != home && portal(w, m, "NeutralC").is_ok())
        };
        codes.into_iter().find(ok).ok_or("no field with a way back")?
    };
    let field_index = w.map_index(&field)?;
    let (out, out_pos) = portal(w, home, &field)?;
    let (back, back_pos) = portal(w, field_index, "NeutralC")?;
    let mut far = out_pos;
    far[0] += 400.0;
    w.place(B, home, far)?;
    let refused = use_portal(w, out)?;
    ensure(refused != 0, || "the portal works from far away".to_string())?;
    for _ in 0..2 {
        w.place(B, home, out_pos)?;
        let code = use_portal(w, out)?;
        ensure(code == 0 && w.p(B).m_wMapIndex == field_index, || format!("way out: code {code}"))?;
        w.place(B, field_index, back_pos)?;
        let code = use_portal(w, back)?;
        ensure(code == 0 && w.p(B).m_wMapIndex == home, || format!("way back: code {code}"))?;
    }
    Ok(format!("NeutralC <-> {field}; outside the portal: code {refused}"))
}

fn staff_move(w: &mut World) -> Check {
    let mine = w.map_index("resources")?;
    let bridge = CRAG_MINE_BRIDGE_WALK.0;
    let places = CRAG_MINE_GATE_WALKS.iter().map(|g| g.1).chain([bridge]);
    for at in places {
        w.gm(&format!("%move resources {} {} {}", at[0], at[1], at[2]))?;
        w.enter_map(A)?;
        let p = w.p(A).m_fCurPos;
        let good = w.p(A).m_wMapIndex == mine && (0..3).all(|i| (p[i] - at[i]).abs() < 12.0);
        ensure(good, || format!("{at:?} became {p:?}"))?;
    }
    Ok("11 places".to_string())
}

fn gates(w: &mut World) -> Check {
    let mine = w.map_index("resources")?;
    w.pm(B).m_bNeverDie = true;
    for (name, from, to) in CRAG_MINE_GATE_WALKS {
        for (from, to) in [(from, to), (to, from)] {
            let open = w.sim.maps[usize::from(mine)].m_Bsp.CanYouGoThere(from, to);
            ensure(open, || format!("{name}: a wall is in the way"))?;
            w.place(B, mine, from)?;
            w.heal(B);
            w.run_to(B, [to[0], to[2]]).map_err(|e| format!("{name}: {e}"))?;
            let y = w.p(B).m_fCurPos[1];
            ensure((y - to[1]).abs() < 25.0, || format!("{name}: height {y}, wanted {}", to[1]))?;
        }
    }
    Ok("10 gates in both directions".to_string())
}

fn bridge(w: &mut World) -> Check {
    let mine = w.map_index("resources")?;
    let (from, to) = CRAG_MINE_BRIDGE_WALK;
    w.place(B, mine, from)?;
    w.heal(B);
    let low = w.run_to(B, [to[0], to[2]])?;
    ensure((low - from[1]).abs() < 20.0, || format!("fell to {low}"))?;
    w.pm(B).m_bNeverDie = false;
    Ok(format!("lowest point {low:.0}"))
}

fn sitting(w: &mut World) -> Check {
    w.send(B, (13, 21), b().u8(0).u8(1))?;
    let at = w.p(B).m_fCurPos;
    w.walk(B, 1, [at[0] - 30.0, at[2]])?;
    let no = w.need(B, (4, 3))?;
    ensure(no.b(0) == 10, || format!("code {}", no.b(0)))?;
    w.send(B, (13, 21), b().u8(0).u8(0))?;
    Ok(String::new())
}
