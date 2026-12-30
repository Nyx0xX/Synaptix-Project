//! Section 1: login, lobby, spawn and saved interface.

use super::world::{b, Bytes, Res, World, A, B, C};
use super::{ensure, eyes, run, Check, Test};

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Login of A, B and C, empty lobby, no paid-time message", login),
        run("Create, name in use, delete, same name again", create_delete),
        run("Enter the world: all lists arrive, no staff spam", enter),
        run("New character gets its start items once (bug 1)", start_items),
        run("Server time [1, 26] in the original 37-byte form", server_time),
        run("Link board: 50 places survive a relog", link_board),
        run("Macro and window places survive a relog", macros),
        run("Peace, combat, sit and stand are seen by others", modes),
        eyes("Boxes, icons and windows look right", "link board, macro window and character list"),
    ]
}

fn login(w: &mut World) -> Check {
    for who in [A, B, C] {
        let list = w.connect(who)?;
        ensure(list.b(1) == 0, || "a new account has characters".to_string())?;
        ensure(w.all(who, (29, 2)).is_empty(), || "[29, 2] for a free account".to_string())?;
    }
    Ok("ticket, [1, 1], [1, 8] for all three".to_string())
}

fn create_delete(w: &mut World) -> Check {
    let name = w.bots[B].name.clone();
    let made = w.create(B, 0, &name)?;
    ensure(made.b(0) == 0, || format!("create code {}", made.b(0)))?;
    let taken = w.create(A, 0, &name)?;
    ensure(taken.b(0) == 25, || format!("a used name gave {}", taken.b(0)))?;
    w.ask_code(B, (1, 12), b().u8(0), (1, 13), 0)?;
    for who in [A, B, C] {
        let name = w.bots[who].name.clone();
        let made = w.create(who, 0, &name)?;
        ensure(made.b(0) == 0, || format!("{name}: code {}", made.b(0)))?;
    }
    let list = w.ask_code(B, (1, 8), b(), (1, 9), 0)?;
    ensure(list.b(1) == 1, || format!("{} characters in the list", list.b(1)))?;
    Ok("name in use = 25, the deleted name is free again".to_string())
}

fn enter(w: &mut World) -> Check {
    for who in [A, B, C] {
        w.enter_world(who, 0)?;
        for minor in [4, 6, 8, 10, 12, 57, 15, 45, 50, 55, 2] {
            // Bellato gets [3, 14] and the others [3, 15].
            w.need(who, (3, minor))?;
        }
        let spam = w.system_lines(who).into_iter().find(|l| l.contains("Pit Boss"));
        ensure(spam.is_none(), || format!("spam at login: {spam:?}"))?;
    }
    let place = w.p(B);
    Ok(format!("B stands on map {} with {} HP", place.m_wMapIndex, place.m_dwHP))
}

fn bag(w: &World, who: usize) -> Vec<(u8, u16, u64)> {
    let list = w.p(who).m_dbInven.m_pStorageList.iter();
    list.filter(|i| i.m_bLoad).map(|i| (i.m_byTableCode, i.m_wItemIndex, i.m_dwDur)).collect()
}

fn start_items(w: &mut World) -> Check {
    let mut note = Vec::new();
    for who in [A, B, C] {
        let class = usize::from(w.p(who).m_wClassRecordIndex);
        let want = w.tables.class_reward_items(class as u16).len();
        let have = bag(w, who);
        ensure(!have.is_empty(), || format!("{} has an empty bag", w.bots[who].name))?;
        note.push(format!("{} of {want}", have.len()));
    }
    let before = bag(w, B);
    w.relog(B)?;
    ensure(bag(w, B) == before, || "the start items changed with a relog".to_string())?;
    let mut quests = Vec::new();
    for who in [A, B, C] {
        let run = w.p(who).m_QuestMgr.m_List.iter().find(|q| q.byQuestType != 0xFF);
        let quest = run.and_then(|q| w.tables.quests.quest(q.wIndex));
        quests.push(quest.map_or("none".to_string(), |q| q.m_strCode.clone()));
    }
    let quests = if w.tables.quests.level_rows_damaged() {
        "NO STARTER QUEST: QuestLvUpEvent.dat of this server is damaged".to_string()
    } else {
        ensure(!quests.contains(&"none".to_string()), || format!("starter quests {quests:?}"))?;
        format!("starter quests {}", quests.join(", "))
    };
    Ok(format!("kinds in the bag A, B, C: {}; {quests}", note.join(", ")))
}

fn server_time(w: &mut World) -> Check {
    let t = w.ask_code(B, (1, 26), b(), (1, 27), 0)?;
    ensure(t.len() == 37, || format!("{} bytes", t.len()))?;
    ensure((125..200).contains(&t.d(21)), || format!("year {}", t.d(21)))?;
    Ok(format!("{:02}:{:02}, year {}", t.d(9), t.d(5), t.d(21) + 1900))
}

fn link_board(w: &mut World) -> Check {
    let item = w.p(B).m_dbInven.m_pStorageList.iter().find(|i| i.m_bLoad).map(|i| i.m_wSerial);
    let item = item.ok_or("empty bag")?;
    // The original takes at most 49 places in one packet, so the board goes in two parts.
    for part in [0..25u8, 25..50] {
        let mut body = b().u8(1).u8(25);
        for i in part {
            body = match i % 5 {
                0 => body.u8(i).u8(0).u16(u16::from(i)),
                1 => body.u8(i).u8(1).u16(u16::from(i)),
                2 => body.u8(i).u8(2).u16(u16::from(i)),
                3 if i == 3 => body.u8(i).u8(4).u16(item),
                _ => body.u8(i).u8(0xFF).u16(0xFFFF),
            };
        }
        w.send(B, (13, 17), body)?;
    }
    let before = w.p(B).m_wLinkBoard;
    ensure(before.iter().filter(|v| **v != 0xFFFF).count() >= 30, || format!("not stored: {before:?}"))?;
    w.relog(B)?;
    let board = w.need(B, (3, 45))?;
    let after: Vec<u16> = (0..50).map(|i| board.w(i * 2)).collect();
    // The item link is kept as a place in the bag, the others as they are.
    let same = (0..50).all(|i| i == 3 || w.p(B).m_wLinkBoard[i] == before[i]);
    ensure(same && after[3] != 0xFFFF, || format!("the board changed: {after:x?}"))?;
    ensure(board.b(100) == 1, || "the lock of the board is lost".to_string())?;
    let filled = after.iter().filter(|v| **v != 0xFFFF).count();
    ensure(filled >= 30, || format!("only {filled} places in [3, 45]"))?;
    Ok(format!("{filled} filled places, the others empty"))
}

fn macros(w: &mut World) -> Check {
    let mut text = vec![0u8; 954];
    text[144..149].copy_from_slice(b"Hello");
    text[0] = 7;
    w.send(B, (13, 36), super::world::Body(text.clone()))?;
    let window = (0..14u32).fold(b(), |body, i| body.u32(1_000 + i));
    w.send(B, (13, 25), window)?;
    w.relog(B)?;
    let back = w.need(B, (3, 50))?;
    ensure(back == text, || "the macro changed".to_string())?;
    let board = w.need(B, (3, 45))?;
    ensure((0..14).all(|i| board.d(101 + 4 * i) == 1_000 + i as u32), || "window places lost".to_string())?;
    Ok(String::new())
}

fn state_of(w: &World, viewer: usize, serial: u32) -> Res<u64> {
    let all = w.all(viewer, (4, 25));
    let of = all.iter().rev().find(|m| m.d(0) == serial).ok_or("no [4, 25] at the other player")?;
    Ok(u64::from(of.d(4)))
}

fn modes(w: &mut World) -> Check {
    w.meet(B, A)?;
    let serial = w.bots[A].serial;
    w.send(A, (13, 21), b().u8(0).u8(0))?;
    let mut seen = Vec::new();
    for (mode, stand) in [(1, 0), (0, 1), (0, 0)] {
        w.send(A, (13, 21), b().u8(mode).u8(stand))?;
        seen.push(state_of(w, B, serial)?);
    }
    ensure(seen[0] != seen[2] && seen[1] != seen[2], || format!("states {seen:x?}"))?;
    Ok(format!("state bits {seen:x?}"))
}
