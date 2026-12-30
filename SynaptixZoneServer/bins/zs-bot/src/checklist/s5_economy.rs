//! Section 5: shop, bank, trade, mail, money exchange, auction and cash shop.

use zs_crypto::CalcCodeKey;
use zs_sim::inventory::_STORAGE_LIST_db_con;
use zs_sim::store_and_trunk::StoreOfferItem;

use super::world::{b, Bytes, Res, World, A, B};
use super::{ensure, eyes, run, Check, Test};

pub const HOME: &str = "NeutralC";
pub const TRADE_BANK: i32 = 10;

pub fn items() -> Vec<(&'static str, Test)> {
    vec![
        run("Shop: buy for the price + 10 %, sell for half - 10 %", shop),
        run("Shop: a Gold Point item with 0 points is refused", gold_point),
        run("Shop: loot of another race can be sold", foreign_loot),
        run("Bank: new storage, item and money survive a relog", bank),
        run("Trade: item against money, nothing lost or doubled", trade),
        run("Trade: a lost connection gives the item back", trade_broken),
        run("Mail with item and gold survives a server restart", mail),
        run("Dalant and gold are exchanged at the bank only", exchange),
        run("Auction: sell, search, buy; the seller is online", auction),
        run("Auction: the seller is offline and is paid at login", auction_offline),
        run("Auction: change the price, take back, five offers at most", auction_limits),
        run("Auction: a staff account cannot sell", auction_staff),
        run("Cash shop: balance, price, full bag", cash_shop),
        eyes("Bank button, sell preview and shop windows", "storage button, preview of the price, cash shop"),
    ]
}

/// `[12, 1]`: one kind of goods. Gives the refusal, 0 when it was sold.
fn buy(w: &mut World, who: usize, store: u32, good: usize, amount: u8) -> Res<u8> {
    let mut body = b().u32(store).u8(1).u32(0).u8(0).u32(good as u32).u8(amount);
    body.0.resize(609, 0);
    w.send(who, (12, 1), body)?;
    match w.got(who, (12, 3)) {
        Some(no) => Ok(no.b(28).max(1)),
        None => w.need(who, (12, 2)).map(|_| 0),
    }
}

fn sell(w: &mut World, who: usize, store: u32, serial: u16) -> Res<Vec<u8>> {
    let mut body = b().u32(store).u8(1).u32(0).u8(0).u16(serial).u8(1);
    body.0.resize(409, 0);
    w.ask(who, (12, 4), body, (12, 5))
}

fn first_item(w: &World, who: usize) -> Res<_STORAGE_LIST_db_con> {
    w.p(who).m_dbInven.m_pStorageList.iter().find(|i| i.m_bLoad).cloned().ok_or("empty bag".to_string())
}

/// The place of the first good of a store that `fits`.
fn good_of(w: &World, store: u32, fits: impl Fn(&StoreOfferItem) -> bool) -> Option<(usize, StoreOfferItem)> {
    let store = w.sim.m_Stores.iter().find(|s| s.m_dwStoreIndex == store)?;
    let goods = store.m_items.iter().enumerate();
    goods.filter_map(|(i, g)| Some((i, g.clone()?))).find(|(_, g)| fits(g))
}

fn shop(w: &mut World) -> Check {
    w.staff(A, false)?;
    w.empty_bag(B);
    let tables = w.tables.clone();
    let race = w.p(B).m_byRaceCode;
    let plain = move |g: &StoreOfferItem| {
        g.money_type == 0
            && g.table_code < 6
            && g.dalant_price >= 1_000
            && tables.get_item_proto(g.table_code, g.item_index).is_some_and(|p| {
                p.is_sellable && p.allows_race_sex(race) && p.std_price == g.dalant_price
            })
    };
    let of = plain.clone();
    let store = w.at_store(B, HOME, move |s| s.m_items.iter().flatten().any(&of))?;
    let (good, offer) = good_of(w, store, plain).ok_or("nothing to buy")?;
    w.pm(B).m_dwDalant = 50_000_000;
    let code = buy(w, B, store, good, 1)?;
    ensure(code == 0, || format!("buy {}: code {code}", offer.item_code))?;
    let paid = 50_000_000 - w.p(B).m_dwDalant;
    let price = offer.dalant_price;
    ensure(paid == price + price / 10, || format!("{price} cost {paid}"))?;
    let item = first_item(w, B)?;
    let sold = sell(w, B, store, item.m_wSerial)?;
    let got = sold.d(9);
    ensure(sold.b(0) == 1 && got == price / 2 * 9 / 10, || format!("sold for {got}, code {}", sold.b(18)))?;
    ensure(w.p(B).m_dwDalant == 50_000_000 - paid + got, || "the money does not add up".to_string())?;
    Ok(format!("{} for {price}: paid {paid}, sold for {got}", offer.item_code))
}

fn gold_point(w: &mut World) -> Check {
    let race = w.p(B).race_index();
    let wanted = |g: &StoreOfferItem| g.money_type == 2 && g.point_price > 0;
    let found = w.sim.m_Stores.iter().find(|s| {
        (s.m_byNpcRaceCode == race || s.m_byNpcRaceCode == 0xFF) && s.m_items.iter().flatten().any(wanted)
    });
    let (store, map, pos) =
        found.map(|s| (s.m_dwStoreIndex, s.m_wMapIndex, s.m_fCenterPos)).ok_or("no store takes Gold Points")?;
    w.place(B, map, pos)?;
    w.empty_bag(B);
    let (good, offer) = good_of(w, store, wanted).ok_or("no offer")?;
    let code = buy(w, B, store, good, 1)?;
    ensure(code != 0, || format!("{} was free", offer.item_code))?;
    ensure(first_item(w, B).is_err(), || "an item came".to_string())?;
    Ok(format!("{} costs {} points: code {code}", offer.item_code, offer.point_price))
}

fn foreign_loot(w: &mut World) -> Check {
    let store = w.at_store(B, HOME, |s| s.m_nStoreTrade != TRADE_BANK && !s.m_items.is_empty())?;
    let code = (0..600u16)
        .find_map(|i| {
            let p = w.tables.get_item_proto(0, i)?;
            let fits = p.exist && p.is_sellable && p.std_price >= 100 && !p.allows_race_sex(3);
            (fits && p.money_type == 0).then_some(p.code)
        })
        .ok_or("no armour of another race")?;
    let serial = w.give(B, &code, 1)?;
    let sold = sell(w, B, store, serial)?;
    ensure(sold.b(0) == 1 && sold.d(9) > 0, || format!("{code}: code {}", sold.b(18)))?;
    Ok(format!("{code} for {}", sold.d(9)))
}

pub const PASSWORD: &str = "1234";

pub fn at_bank(w: &mut World) -> Res<u32> {
    w.at_store(B, HOME, |s| s.m_nStoreTrade == TRADE_BANK)
}

fn bank(w: &mut World) -> Check {
    at_bank(w)?;
    w.empty_bag(B);
    w.pm(B).m_dwDalant = 10_000_000;
    w.ask_code(B, (34, 1), b().text(PASSWORD, 13).u8(1).text("dog", 17), (34, 2), 0)?;
    w.ask_code(B, (34, 3), b().text(PASSWORD, 13), (34, 4), 0)?;
    let weapon = w.give(B, "iwkna10", 77)?;
    w.need_io(B, 0, 5, weapon, 3)?;
    let put = w.ask(B, (34, 18), b().u8(0).u32(50_000).u32(0), (34, 19))?;
    ensure(put.b(0) == 0 && put.f64(1) == 50_000.0, || format!("money: code {}", put.b(0)))?;
    w.relog(B)?;
    at_bank(w)?;
    let wrong = w.ask(B, (34, 3), b().text("9999", 13), (34, 4))?;
    ensure(wrong.b(0) != 0, || "a wrong password opens the bank".to_string())?;
    let open = w.ask_code(B, (34, 3), b().text(PASSWORD, 13), (34, 4), 0)?;
    ensure(open.f64(1) == 50_000.0 && open.b(17) == 1, || format!("{} items, {}", open.b(17), open.f64(1)))?;
    let inside = w.p(B).m_Trunk.m_dbTrunk.m_pStorageList.iter().find(|i| i.m_bLoad).cloned();
    let inside = inside.ok_or("the bank is empty")?;
    ensure(inside.m_dwDur == 77, || format!("durability {}", inside.m_dwDur))?;
    w.need_io(B, 5, 0, inside.m_wSerial, 0)?;
    ensure(w.count(B, "iwkna10") == 77, || "the weapon did not come back".to_string())?;
    Ok("weapon and 50,000 Dalant".to_string())
}

impl World {
    /// `[34, 14]`: an item between bag (0) and bank (5) or extended bank (7).
    pub fn need_io(&mut self, who: usize, from: u8, to: u8, serial: u16, place: u8) -> Res<()> {
        let got = self.ask(who, (34, 14), b().u8(from).u8(to).u16(serial).u8(place), (34, 17))?;
        ensure(got.b(1) == 0, || format!("bank {from} -> {to}: code {}", got.b(1)))
    }

    /// Opens a trade window between two bots and gives both keys, as the client sends them back.
    pub fn open_trade(&mut self, from: usize, to: usize) -> Res<[[u32; 4]; 2]> {
        let other = self.slot(to);
        self.ask_code(from, (18, 1), b().u16(other), (18, 2), 0)?;
        let asked = self.need(to, (18, 3))?;
        let mut body = b();
        body.0.extend(asked);
        self.send(to, (18, 4), body)?;
        if let Some(no) = self.got(to, (18, 5)) {
            return Err(format!("trade refused, code {}", no.b(0)));
        }
        let key = |w: &World, who| -> Res<[u32; 4]> {
            let start = w.need(who, (18, 6))?;
            Ok(CalcCodeKey(&std::array::from_fn(|i| start.d(14 + i * 4))))
        };
        Ok([key(self, from)?, key(self, to)?])
    }
}

fn trade(w: &mut World) -> Check {
    w.empty_bag(A);
    w.empty_bag(B);
    w.meet(A, B)?;
    (w.pm(A).m_dwDalant, w.pm(B).m_dwDalant) = (1_000_000, 1_000_000);
    let potions = w.give(B, "ipchp01", 50)?;
    let keys = w.open_trade(B, A)?;
    w.ask_code(B, (18, 13), b().u8(0).u32(potions.into()).u8(0).u8(20), (18, 14), 0)?;
    w.need(A, (18, 15))?;
    w.send(A, (18, 19), b().u8(0).u32(300_000))?;
    w.need(B, (18, 21))?;
    for who in [A, B] {
        w.ask_code(who, (18, 10), b(), (18, 11), 0)?;
    }
    for (who, key) in [(B, keys[0]), (A, keys[1])] {
        let body = key.iter().fold(b(), |b, k| b.u32(*k));
        w.send(who, (18, 22), body)?;
    }
    let done = w.need(A, (18, 25))?;
    ensure(done.b(10) == 1, || "the trade failed".to_string())?;
    let potions = (w.count(A, "ipchp01"), w.count(B, "ipchp01"));
    let money = (w.p(A).m_dwDalant, w.p(B).m_dwDalant);
    ensure(potions == (20, 30), || format!("potions {potions:?}"))?;
    ensure(money == (700_000, 1_300_000), || format!("money {money:?}"))?;
    Ok("20 of 50 potions for 300,000".to_string())
}

fn trade_broken(w: &mut World) -> Check {
    w.empty_bag(B);
    let potions = w.give(B, "ipchp01", 50)?;
    w.open_trade(B, A)?;
    w.ask_code(B, (18, 13), b().u8(0).u32(potions.into()).u8(0).u8(50), (18, 14), 0)?;
    ensure(first_item(w, B)?.m_bLock, || "the item is not locked".to_string())?;
    w.clear();
    w.drop_connection(A)?;
    let item = first_item(w, B)?;
    ensure(!item.m_bLock && item.m_dwDur == 50, || format!("lock {}, {} left", item.m_bLock, item.m_dwDur))?;
    ensure(!w.p(B).m_DTrade.m_bTrading, || "B still trades".to_string())?;
    w.login(A)?;
    Ok(String::new())
}

pub fn send_mail(w: &mut World, item: (u16, u8), gold: u32) -> Res<Vec<u8>> {
    let to = w.bots[B].name.clone();
    let body = b()
        .text(&to, 17)
        .text("Supplies", 21)
        .text("Here is your loot.", 201)
        .pos(0, item.0, item.1)
        .u32(gold);
    w.ask(A, (58, 1), body, (58, 2))
}

fn mail(w: &mut World) -> Check {
    w.empty_bag(A);
    w.empty_bag(B);
    (w.pm(A).m_dwGold, w.pm(B).m_dwGold) = (100, 0);
    let potions = w.give(A, "ipchp01", 12)?;
    let sent = send_mail(w, (potions, 5), 50)?;
    ensure(sent.b(0) == 0 && sent.d(1) == 45, || format!("code {}, {} gold left", sent.b(0), sent.d(1)))?;
    w.need(B, (58, 4))?;
    w.restart();
    w.login(A)?;
    w.login(B)?;
    let row = w.need(B, (58, 4)).map_err(|_| "the mail is lost after the restart")?;
    let id = row.d(1);
    let read = w.ask_code(B, (58, 5), b().u32(id), (58, 6), 0)?;
    ensure(read.get(5..23) == Some(b"Here is your loot."), || "wrong text".to_string())?;
    w.ask_code(B, (58, 9), b().u32(id), (58, 10), 0)?;
    ensure(w.count(B, "ipchp01") == 5 && w.p(B).m_dwGold == 50, || "item or gold is wrong".to_string())?;
    let twice = w.ask(B, (58, 9), b().u32(id), (58, 10))?;
    ensure(twice.b(0) != 0 && w.p(B).m_dwGold == 50, || "taken twice".to_string())?;
    let gone = w.ask(B, (58, 11), b().u32(id), (58, 12))?;
    ensure(gone.b(4) == 0, || format!("delete: code {}", gone.b(4)))?;
    ensure(w.count(A, "ipchp01") == 7, || format!("A has {} left", w.count(A, "ipchp01")))?;
    Ok("5 potions and 50 gold, fee 5 gold".to_string())
}

fn exchange(w: &mut World) -> Check {
    let (map, pos) = super::s3_combat::field(w)?;
    w.place(B, map, pos)?;
    (w.pm(B).m_dwDalant, w.pm(B).m_dwGold) = (100_000, 0);
    let far = w.ask(B, (12, 10), b().u32(10_000), (12, 13))?;
    ensure(far.b(0) == 13, || format!("far from the bank: code {}", far.b(0)))?;
    w.at_store(B, HOME, |s| s.m_nStoreTrade == TRADE_BANK)?;
    w.ask_code(B, (12, 10), b().u32(10_000), (12, 13), 0)?;
    let now = (w.p(B).m_dwDalant, w.p(B).m_dwGold);
    ensure(now == (89_000, 5), || format!("{now:?}"))?;
    w.ask_code(B, (12, 11), b().u32(5), (12, 13), 0)?;
    let now = (w.p(B).m_dwDalant, w.p(B).m_dwGold);
    ensure(now == (98_000, 0), || format!("{now:?}"))?;
    Ok("10,000 -> 5 gold for 11,000; 5 gold -> 9,000".to_string())
}

pub const GOODS: &str = "iwkna10";

/// `[30, 3]`: offers an item and gives its number at the auction.
pub fn offer(w: &mut World, who: usize, code: &str, serial: u16, amount: u8, price: u32) -> Res<Result<u32, u8>> {
    let kind = w.tables.get_item_proto_by_code(code).ok_or("no such item")?;
    let body = b()
        .u8(0)
        .u16(serial)
        .u8(amount)
        .u8(kind.table_code)
        .u16(kind.item_index)
        .u32(price)
        .u8(0)
        .u32(1);
    w.send(who, (30, 3), body)?;
    match w.got(who, (30, 29)) {
        Some(no) => Ok(Err(no.b(0))),
        None => Ok(Ok(w.need(who, (30, 28))?.d(6))),
    }
}

/// Searches the page of an item and buys one offer. Gives the result of that line.
fn search_and_buy(w: &mut World, who: usize, code: &str, number: u32, price: u32) -> Res<u8> {
    let kind = w.tables.get_item_proto_by_code(code).ok_or("no such item")?;
    let group = w
        .tables
        .trader_groups
        .group_of(&w.tables, kind.table_code, kind.item_index)
        .ok_or("the trader does not take it")?;
    let page = b().u8(0).u8(group.division).u8(group.class).u8(group.sub_class).u8(0);
    let list = w.ask_code(who, (30, 32), page.u32(u32::MAX).u8(0).u32(1), (30, 33), 0)?;
    ensure(list.b(18) > 0, || "the page is empty".to_string())?;
    let mut body = b()
        .u8(group.division)
        .u8(group.class)
        .u8(group.sub_class)
        .u32(list.d(9))
        .u8(0)
        .u8(1)
        .u32(number)
        .u32(price);
    body.0.resize(89, 0);
    let got = w.ask(who, (30, 30), body.u32(1), (30, 31))?;
    Ok(if got.b(0) == 0 { got.b(10) } else { got.b(0) })
}

fn auction(w: &mut World) -> Check {
    w.empty_bag(A);
    w.empty_bag(B);
    (w.pm(A).m_dwDalant, w.pm(B).m_dwDalant) = (1_000_000, 1_000_000);
    let serial = w.give(B, GOODS, 1)?;
    let number = offer(w, B, GOODS, serial, 1, 100_000)?.map_err(|c| format!("offer: code {c}"))?;
    ensure(w.p(B).m_dwDalant == 999_900, || format!("fee {}", 1_000_000 - w.p(B).m_dwDalant))?;
    ensure(first_item(w, B)?.m_bLock, || "the item is not locked".to_string())?;
    let code = search_and_buy(w, A, GOODS, number, 100_000)?;
    ensure(code == 0, || format!("buy: code {code}"))?;
    w.need(B, (30, 9))?;
    let money = (w.p(A).m_dwDalant, w.p(B).m_dwDalant);
    ensure(money.0 == 900_000 && (1_079_900..=1_094_900).contains(&money.1), || format!("{money:?}"))?;
    ensure(w.count(A, GOODS) == 1 && w.count(B, GOODS) == 0, || "the item is in the wrong bag".to_string())?;
    Ok(format!("sold for 100,000, B got {}", money.1 - 999_900))
}

fn auction_offline(w: &mut World) -> Check {
    w.empty_bag(A);
    w.empty_bag(B);
    w.pm(B).m_dwDalant = 1_000_000;
    let serial = w.give(B, GOODS, 1)?;
    let number = offer(w, B, GOODS, serial, 1, 100_000)?.map_err(|c| format!("offer: code {c}"))?;
    w.logout(B)?;
    let code = search_and_buy(w, A, GOODS, number, 100_000)?;
    ensure(code == 0, || format!("buy: code {code}"))?;
    w.login(B)?;
    w.need(B, (30, 26)).map_err(|_| "B is not told at login")?;
    let money = w.p(B).m_dwDalant;
    ensure(money > 1_050_000 && w.count(B, GOODS) == 0, || format!("{money} Dalant"))?;
    ensure(w.count(A, GOODS) == 1, || "the buyer has no item".to_string())?;
    Ok(format!("B got {} at login", money - 999_900))
}

fn auction_limits(w: &mut World) -> Check {
    // Ten offers for the third class, five for the others.
    w.set_class(B, "CWF1")?;
    w.empty_bag(B);
    let mut last = (0, 0);
    for n in 0..5 {
        let serial = w.give(B, GOODS, 1)?;
        let number = offer(w, B, GOODS, serial, 1, 50_000)?.map_err(|c| format!("offer {n}: code {c}"))?;
        last = (serial, number);
    }
    let serial = w.give(B, GOODS, 1)?;
    let no = offer(w, B, GOODS, serial, 1, 50_000)?;
    ensure(no.is_err(), || "a sixth offer".to_string())?;
    let body = b().u8(0).u16(last.0).u32(60_000).u32(last.1).u8(0);
    w.ask_code(B, (30, 9), body, (30, 10), 0)?;
    w.ask_code(B, (30, 11), b().u8(0).u16(last.0).u32(last.1), (30, 12), 0)?;
    let free = w.in_bag(B, last.0).is_some_and(|i| !i.m_bLock);
    ensure(free, || "still locked after taking it back".to_string())?;
    Ok(format!("sixth offer: code {}", no.err().unwrap_or(0)))
}

fn auction_staff(w: &mut World) -> Check {
    w.staff(A, true)?;
    w.empty_bag(A);
    let serial = w.give(A, GOODS, 1)?;
    let no = offer(w, A, GOODS, serial, 1, 50_000)?;
    ensure(no == Err(21), || format!("{no:?}"))?;
    Ok("code 21".to_string())
}

/// `[57, 3]` with one line. Gives the answer, or the error of `[57, 0]`.
pub fn order(w: &mut World, who: usize, store: u16, event: u8, coupon: Option<u16>) -> Res<Result<Vec<u8>, u8>> {
    let good = w.tables.cash_shop_item(store).ok_or("no such offer")?;
    let kind = w.tables.get_item_proto_by_code(&good.m_strCsItemCode).ok_or("no such item")?;
    let mut body = b().u8(1).u8(0).u8(coupon.is_some().into());
    body = body.pos(0, coupon.unwrap_or(0xFFFF), 1).zeros(8);
    body = body.u32(good.m_nCsPrice as u32).u8(good.m_nCsDiscount as u8).u8(kind.table_code);
    body = body.u16(kind.item_index).u16(store).u8(1);
    body = good.m_nCsEvent.iter().fold(body, |b, e| b.u32(*e as u32));
    let mut body = body.u8(event);
    body.0.resize(895, 0);
    w.send(who, (57, 3), body)?;
    match w.got(who, (57, 0)) {
        Some(no) => Ok(Err(no.b(0))),
        None => Ok(Ok(w.need(who, (57, 4))?)),
    }
}

/// An offer of the cash shop that a character may buy, with its price.
pub fn cash_offer(w: &World, who: usize) -> Res<(u16, i64)> {
    let race = w.p(who).m_byRaceCode;
    (0..1_000u16)
        .find_map(|i| {
            let good = w.tables.cash_shop_item(i).filter(|g| g.m_bView && g.m_nCsPrice >= 100)?;
            let kind = w.tables.get_item_proto_by_code(&good.m_strCsItemCode)?;
            kind.allows_race_sex(race).then_some((i, i64::from(good.m_nCsPrice)))
        })
        .ok_or("the cash shop is empty".to_string())
}

fn cash_shop(w: &mut World) -> Check {
    w.empty_bag(B);
    let (store, price) = cash_offer(w, B)?;
    let start = price * 3;
    w.give_cash(B, start);
    let shown = w.ask(B, (57, 1), b(), (57, 2))?;
    ensure(i64::from(shown.d(0)) == start, || format!("balance {} instead of {start}", shown.d(0)))?;
    let got = order(w, B, store, 0, None)?.map_err(|c| format!("order: code {c}"))?;
    ensure(i64::from(got.d(0)) == start - price, || format!("{} left", got.d(0)))?;
    ensure(first_item(w, B).is_ok(), || "no item came".to_string())?;
    while w.give(B, GOODS, 1).is_ok() {}
    let full = order(w, B, store, 0, None)?;
    ensure(full == Err(16), || format!("full bag: {full:?}"))?;
    let after = w.ask(B, (57, 1), b(), (57, 2))?;
    ensure(i64::from(after.d(0)) == start - price, || "the refused order was paid".to_string())?;
    Ok(format!("{start} - {price}; full bag: code 16"))
}
