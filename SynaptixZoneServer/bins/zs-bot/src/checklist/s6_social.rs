//! Section 6: chat, party, buddy, guild, quests, potions, recall and the database.

use super::s5_economy::{offer, send_mail, GOODS, HOME, TRADE_BANK};
use super::world::{b, Body, Bytes, Res, World, A, B, C};
use super::{ensure, eyes, run, Check, Test};

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Staff commands of a normal player are refused and logged", security),
        run("Chat: near, whisper, map, trade (1,000 Dalant), other race", chat),
        run("Party: invite, HP on damage, chat, leaves with the player", party),
        run("Buddy: add, accept, still there after a relog", buddy),
        run("Guild: found, elect a master, apply, join, pay", guild),
        run("Guild chat, member list and bank after a server restart", guild_restart),
        run("NPC quest: list, take, still there after a relog, give up", npc_quest),
        run("Level limit quest Q034502 at level 50 opens level 56", limit_quest),
        run("HP potion: refused at full HP, +1000 when hurt, then a delay", potion),
        run("Recall: No stays, Yes comes", recall),
        run("Restart: guild bank, auction, mail and quest exactly once", database),
        eyes("Party window, quest window and guild window", "names, bars and lists in the real client"),
    ]
}

pub fn line(text: &str) -> Body {
    b().u8(text.len() as u8 + 1).text(text, 256)
}

fn security(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.staff(C, false)?;
    w.audit.clear();
    let level = w.p(B).m_byLevel;
    // As normal chat the line is only a chat line; as a command `[2, 7]` it is refused and logged.
    w.say(B, "%lv 66")?;
    w.send(B, (2, 7), line("%lv 66"))?;
    ensure(w.p(B).m_byLevel == level, || "B changed the level".to_string())?;
    w.send(B, (2, 105), line("notice of B"))?;
    ensure(!w.heard(C, "notice of B"), || "B sent a staff notice".to_string())?;
    let rows = w.audit.len();
    ensure(rows > 0, || "nothing in the audit log".to_string())?;
    w.gm("%notice hello everybody")?;
    let notice = w.need(C, (2, 14))?;
    ensure(String::from_utf8_lossy(&notice).contains("hello everybody"), || "C does not see the notice".to_string())?;
    ensure(w.audit.len() > rows, || "the use by A is not logged".to_string())?;
    Ok(format!("{} rows for world_security_audit_log", w.audit.len()))
}

fn chat(w: &mut World) -> Check {
    w.staff(A, false)?;
    let map = w.map_index(HOME)?;
    let start = zs_world::CMapOperation::GetPosStartMap(&w.sim.maps, 1, w.bots[A].serial).ok_or("no start")?;
    ensure(start.0 == map, || "wrong start map".to_string())?;
    w.place(A, start.0, start.1)?;
    w.meet(B, A)?;
    w.say(A, "near")?;
    ensure(w.heard(B, "near") && !w.heard(C, "near"), || "near chat".to_string())?;
    let name = w.bots[B].name.clone();
    let mut whisper = b().text(&name, 17);
    whisper.0.extend(line("secret").0);
    w.send(A, (2, 3), whisper)?;
    ensure(w.heard(B, "secret") && !w.heard(C, "secret"), || "whisper".to_string())?;
    w.send(A, (2, 11), line("map wide"))?;
    ensure(w.heard(B, "map wide"), || "map chat".to_string())?;
    w.pm(A).m_dwDalant = 5_000;
    let mut trade = b().u8(0);
    trade.0.extend(line("selling").0);
    w.send(A, (2, 20), trade)?;
    ensure(w.heard(B, "selling") && !w.heard(C, "selling"), || "trade chat".to_string())?;
    ensure(w.p(A).m_dwDalant == 4_000, || format!("{} Dalant left", w.p(A).m_dwDalant))?;
    Ok(String::new())
}

fn party(w: &mut World) -> Check {
    // Not more than ten levels between the members.
    let level = w.p(B).m_byLevel;
    w.grow(A, level)?;
    w.meet(B, A)?;
    w.party(A, B)?;
    w.pm(B).m_dwHP = w.p(B).m_dwMaxHP / 2;
    w.clear();
    // The bars are told once per real second.
    w.second();
    let bar = w.need(A, (16, 20)).map_err(|_| "A does not see the HP of B")?;
    ensure((4_900..=7_000).contains(&bar.w(4)), || format!("HP rate {}", bar.w(4)))?;
    w.send(A, (2, 5), line("to the party"))?;
    ensure(w.heard(B, "to the party"), || "party chat".to_string())?;
    w.send(A, (16, 28), b().u8(2))?;
    w.need(B, (16, 29))?;
    w.clear();
    w.logout(B)?;
    w.need(A, (16, 10)).or_else(|_| w.need(A, (16, 14))).map_err(|_| "A is not told that B left")?;
    ensure(w.p(A).m_wPartyIndex.is_none(), || "a party of one is left".to_string())?;
    w.login(B)?;
    Ok(format!("HP rate of B: {}", bar.w(4)))
}

fn buddy(w: &mut World) -> Check {
    let name = w.bots[B].name.clone();
    w.send(A, (31, 8), b().u16(0xFFFF).u32(u32::MAX).text(&name, 17))?;
    let ask = w.need(B, (31, 11))?;
    w.send(B, (31, 12), b().u8(1).u16(ask.w(0)).u32(ask.d(2)))?;
    let done = w.need(A, (31, 13))?;
    ensure(done.b(0) == 0 && done.b(1) == 1, || format!("{done:?}"))?;
    w.relog(A)?;
    // The bot asks for the list while it enters the world, like the client.
    let list = w.need(A, (31, 4))?;
    ensure(list.b(2) == 1, || format!("{} buddies", list.b(2)))?;
    ensure(String::from_utf8_lossy(&list).contains(&name), || "another name".to_string())?;
    Ok(String::new())
}

/// Votes for a master: `[27, 19]`, then `[27, 25]` of both members.
fn elect(w: &mut World) -> Res<()> {
    let serial = w.bots[A].serial;
    let mut body = b().u8(6).u32(serial).zeros(12).u8(3).text("hi", 65);
    body.0.resize(83, 0);
    w.ask_code(A, (27, 19), body, (27, 20), 0)?;
    let vote = w.need(A, (27, 24))?;
    for who in [A, B] {
        w.send(who, (27, 25), b().u32(vote.d(18)).u8(0))?;
    }
    // Votes are counted once per real second.
    w.second();
    let guild = w.p(A).m_dwGuildSerial;
    let master = w.sim.m_GuildMgr.m_Guilds.get(&guild).and_then(|g| g.master());
    ensure(master.is_some_and(|m| m.m_dwCharSerial == serial), || "nobody was elected".to_string())
}

const DEPOSIT: (u32, u32) = (500, 1_000);

pub fn guild(w: &mut World) -> Check {
    // As on a test server: two staff accounts are enough.
    w.service_mode(false);
    w.staff(A, true)?;
    w.staff(B, true)?;
    w.set_class(A, "CWF1")?;
    w.set_class(B, "CWF1")?;
    w.meet(B, A)?;
    w.party(A, B)?;
    let name = format!("G{}", &w.bots[A].name[5..]);
    w.pm(A).m_dwDalant = 25_000_000;
    w.pm(A).m_dwGold = 1_000;
    w.send(A, (27, 1), b().text(&name, 17))?;
    if let Some(no) = w.got(A, (27, 2)) {
        return Err(format!("not founded, code {}", no.b(0)));
    }
    let guild = w.p(A).m_dwGuildSerial;
    ensure(guild != 0 && w.p(B).m_dwGuildSerial == guild, || "no guild".to_string())?;
    ensure(w.p(A).m_dwDalant == 1_000_000, || format!("{} Dalant left", w.p(A).m_dwDalant))?;
    elect(w)?;
    // B leaves, applies again and is taken in by the master.
    w.ask_code(B, (27, 16), b().u8(0), (27, 17), 0)?;
    w.pm(B).m_dwGuildSerial = 0;
    let apply = w.ask(B, (27, 6), b().text(&name, 17), (27, 7))?;
    ensure(apply.b(0) == 0, || format!("apply: code {}, wait {}", apply.b(0), apply.d(1)))?;
    w.need(A, (27, 8))?;
    let serial = w.bots[B].serial;
    w.send(A, (27, 13), b().u8(1).u32(serial))?;
    w.need(A, (27, 15))?;
    w.need(B, (27, 3))?;
    ensure(w.p(B).m_dwGuildSerial == guild, || "B is not in".to_string())?;
    w.ask_code(A, (27, 35), b().u32(DEPOSIT.0).u32(DEPOSIT.1), (27, 36), 0)?;
    Ok(format!("{name}: 24,000,000 Dalant"))
}

fn guild_restart(w: &mut World) -> Check {
    let guild = w.p(A).m_dwGuildSerial;
    ensure(guild != 0, || "no guild".to_string())?;
    w.restart();
    w.login(A)?;
    w.login(B)?;
    let g = w.sim.m_GuildMgr.m_Guilds.get(&guild).ok_or("the guild is lost")?;
    let bank = (g.m_dTotalGold, g.m_dTotalDalant);
    ensure(bank == (500.0, 1_000.0), || format!("bank {bank:?}"))?;
    ensure(g.m_Members.len() == 2, || format!("{} members", g.m_Members.len()))?;
    ensure(g.master().map(|m| m.m_dwCharSerial) == Some(w.bots[A].serial), || "no master".to_string())?;
    let mut talk = b().u32(u32::MAX);
    talk.0.extend(line("guild talk").0);
    w.send(A, (2, 99), talk)?;
    ensure(w.heard(B, "guild talk"), || "guild chat".to_string())?;
    Ok("bank 500 gold and 1,000 Dalant".to_string())
}

fn running(w: &World, who: usize) -> Vec<(u8, u16)> {
    let list = w.p(who).m_QuestMgr.m_List.iter().enumerate();
    list.filter(|(_, q)| q.byQuestType != 0xFF).map(|(i, q)| (i as u8, q.wIndex)).collect()
}

/// Walks from NPC to NPC until one has a quest and takes it. Gives place and row of the quest.
fn take_quest(w: &mut World) -> Res<(u8, u16)> {
    let race = w.p(B).race_index();
    let npcs: Vec<_> = w
        .sim
        .m_Stores
        .iter()
        .filter(|s| [0xFF, race].contains(&s.m_byNpcRaceCode))
        .map(|s| (s.m_dwStoreIndex, s.m_wMapIndex, s.m_fCenterPos))
        .collect();
    for (store, map, pos) in npcs {
        w.place(B, map, pos)?;
        w.send(B, (24, 20), b().u32(store))?;
        let Some(list) = w.got(B, (24, 21)) else { continue };
        for n in 0..usize::from(list.b(0)) {
            let quest = list.d(1 + 4 * n);
            w.send(B, (24, 17), b().u32(store).u32(quest))?;
            if w.got(B, (24, 18)).is_some_and(|r| r.b(0) == 1) {
                let list = running(w, B);
                return list.last().copied().ok_or("taken but not in the list".to_string());
            }
        }
    }
    Err("no NPC has a quest".to_string())
}

fn quest_code(w: &World, index: u16) -> String {
    w.tables.quests.quest(index).map(|q| q.m_strCode.clone()).unwrap_or_default()
}

fn npc_quest(w: &mut World) -> Check {
    w.staff(B, false).or_else(|_| w.relog(B))?;
    w.grow(B, 50)?;
    w.set_class(B, "CWF1")?;
    let (place, index) = take_quest(w)?;
    let code = quest_code(w, index);
    w.relog(B)?;
    ensure(running(w, B).contains(&(place, index)), || format!("{code} is lost after the relog"))?;
    let gone = w.ask(B, (24, 49), b().u8(place), (24, 50))?;
    // Quests of a level stay: only a quest of an NPC can be given up.
    let left = running(w, B).contains(&(place, index));
    ensure(gone.b(0) == place && !left, || format!("give up: {gone:?}"))?;
    Ok(code)
}

fn limit_quest(w: &mut World) -> Check {
    w.set_class(B, "CWF1")?;
    let p = w.pm(B);
    (p.m_byLevel, p.m_byMaxLevel) = (49, 50);
    w.relog(B)?;
    let (map, pos) = super::s3_combat::field(w)?;
    w.place(B, map, pos)?;
    w.pm(B).m_bNeverDie = true;
    let limit = w.tables.exp_limit(49).ok_or("no EXP table")?;
    w.arm(B, 0).or_else(|_| w.arm(B, 1))?;
    let code = w.monster_of_level(50.0)?;
    for _ in 0..40 {
        w.pm(B).m_dExp = limit - 1.0;
        let m = w.monster(B, &code, [15.0, 0.0])?;
        w.finish(B, m)?;
        if w.p(B).m_byLevel == 50 {
            break;
        }
    }
    ensure(w.p(B).m_byLevel == 50, || format!("still level {}", w.p(B).m_byLevel))?;
    let list = running(w, B);
    let quest = list.iter().find(|q| quest_code(w, q.1) == "Q034502");
    let place = quest.map(|q| q.0).ok_or_else(|| format!("no Q034502 at level 50: {list:?}"))?;
    let npc = w.sim.m_Npcs.iter().find(|n| n.m_strNpcCode == "040F0").ok_or("NPC 040F0 is nowhere")?;
    let (store, map, pos) = (npc.m_dwStoreIndex, npc.m_wMapIndex, npc.m_fCurPos);
    w.place(B, map, pos)?;
    w.empty_bag(B);
    w.send(B, (24, 10), b().u32(store))?;
    if w.got(B, (24, 8)).is_some() {
        w.send(B, (24, 9), b().u8(place).u8(0).u8(0xFF))?;
    }
    ensure(w.p(B).m_byMaxLevel == 56, || format!("limit {}", w.p(B).m_byMaxLevel))?;
    let map = w.sim.maps[usize::from(map)].m_pMapSet.m_strCode.clone();
    Ok(format!("talk to NPC 040F0 in {map} at {:.0} {:.0} {:.0}", pos[0], pos[1], pos[2]))
}

fn potion(w: &mut World) -> Check {
    w.empty_bag(B);
    w.skip(120_000);
    w.heal(B);
    let serial = w.give(B, "ipchp04", 50)?;
    let drink = |w: &mut World| {
        let body = Body(w.me(B).0).pos(0, serial, 1);
        w.ask(B, (7, 7), body, (7, 8))
    };
    let full = drink(w)?;
    ensure(full.b(0) != 0 && w.count(B, "ipchp04") == 50, || "used at full HP".to_string())?;
    w.pm(B).m_dwHP = 1_000;
    let hurt = drink(w)?;
    ensure(hurt.b(0) == 0 && w.p(B).m_dwHP == 2_000, || format!("code {}, HP {}", hurt.b(0), w.p(B).m_dwHP))?;
    let again = drink(w)?;
    ensure(again.b(0) != 0, || "no delay".to_string())?;
    ensure(w.count(B, "ipchp04") == 49, || format!("{} left", w.count(B, "ipchp04")))?;
    Ok(format!("full HP: code {}, too early: code {}", full.b(0), again.b(0)))
}

/// A potion that calls another member of the party.
pub fn recall_potion(w: &World) -> Res<String> {
    let tables = w.tables.clone();
    let level = i32::from(w.p(B).m_byLevel);
    (0..2_000u16)
        .find_map(|i| {
            let row = tables.potion_row(i)?;
            let effect = tables.potion_effect_row(tables.potion_effect_index(&row.m_strEffCode)?)?;
            let level_ok = row.m_nLevelLim <= level && (row.m_nUpLevelLim <= 0 || row.m_nUpLevelLim >= level);
            let mine = tables.get_item_proto(13, i)?.allows_race_sex(3);
            (effect.m_nTempEffectType == 48 && row.m_nUseRange < 0 && level_ok && mine && row.m_nUsePCCash == 0)
                .then(|| tables.item_code(13, i))?
        })
        .ok_or("no recall potion".to_string())
}

fn recall(w: &mut World) -> Check {
    let code = recall_potion(w)?;
    w.staff(A, false)?;
    let level = w.p(B).m_byLevel;
    if w.p(A).m_byLevel.abs_diff(level) > 10 {
        w.grow(A, level)?;
    }
    let (map, pos) = super::s3_combat::field(w)?;
    w.meet(B, A)?;
    w.party(B, A)?;
    w.place(B, map, pos)?;
    w.empty_bag(B);
    let serial = w.give(B, &code, 5)?;
    let mut far = Vec::new();
    for yes in [false, true] {
        // The waiting time of potions counts in real time.
        w.pm(B).m_dwNextUseTime.fill(0);
        let to = w.me(A);
        let used = w.ask(B, (7, 7), Body(to.0).pos(0, serial, 1), (7, 8))?;
        ensure(used.b(0) == 0, || format!("{code}: code {}", used.b(0)))?;
        let question = w.need(A, (17, 33))?;
        w.send(A, (17, 34), b().u16(question.w(0)).u8(if yes { 0 } else { 1 }))?;
        far.push(w.p(A).m_wMapIndex != map);
    }
    ensure(far == [true, false], || format!("away after No and Yes: {far:?}"))?;
    w.enter_map(A)?;
    w.send(B, (16, 13), b())?;
    Ok(code)
}

fn database(w: &mut World) -> Check {
    w.empty_bag(A);
    w.empty_bag(B);
    w.at_store(B, HOME, |s| s.m_nStoreTrade == TRADE_BANK)?;
    (w.pm(A).m_dwDalant, w.pm(A).m_dwGold) = (1_000_000, 1_000);
    w.pm(B).m_dwDalant = 1_000_000;
    w.ask_code(A, (27, 35), b().u32(100).u32(0), (27, 36), 0)?;
    let serial = w.give(B, GOODS, 1)?;
    let number = offer(w, B, GOODS, serial, 1, 70_000)?.map_err(|c| format!("auction: code {c}"))?;
    let potions = w.give(A, "ipchp01", 12)?;
    ensure(send_mail(w, (potions, 5), 0)?.b(0) == 0, || "mail refused".to_string())?;
    let (_, quest) = take_quest(w)?;
    let guild = w.p(A).m_dwGuildSerial;
    for _ in 0..2 {
        w.restart();
        w.login(A)?;
        w.login(B)?;
        let gold = w.sim.m_GuildMgr.m_Guilds.get(&guild).map(|g| g.m_dTotalGold);
        ensure(gold == Some(600.0), || format!("guild bank {gold:?}"))?;
        let listed = w.sim.m_AuctionMgr.m_Listings.values().filter(|l| l.m_dwRegistSerial == number).count();
        ensure(listed == 1 && w.count(B, GOODS) == 1, || format!("{listed} offers"))?;
        let mails = w.all(B, (58, 4)).len();
        ensure(mails == 1, || format!("{mails} mails"))?;
        let quests = running(w, B).iter().filter(|q| q.1 == quest).count();
        ensure(quests == 1, || format!("{quests} times the quest"))?;
    }
    ensure(w.count(A, "ipchp01") == 7, || format!("A has {}", w.count(A, "ipchp01")))?;
    Ok("the same after two restarts".to_string())
}
