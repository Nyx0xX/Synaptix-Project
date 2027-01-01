use super::*;
use serde_json::json;

const FIRST: u16 = 500;

/// A sword (table 6, durability 55) and a stack of 40 potions (table 13).
fn book() -> ItemBook {
    let mut items = ItemBook::default();
    items.receive(1, 6, 10, 55, 0x1111_FFFF);
    items.receive(2, 13, 3, 40, 0x0FFF_FFFF);
    items
}

fn start(trade: &mut Trade, items: &mut ItemBook, answered: bool) {
    let req = if answered { json!({"op": "answer", "asker_index": 4, "asker_serial": 40}) } else { json!({"op": "ask", "net_index": 9}) };
    assert!(trade.request(&req, items).is_some());
    let mut p = Vec::new();
    p.extend_from_slice(&4u16.to_le_bytes());
    p.extend_from_slice(&40u32.to_le_bytes());
    p.push(10);
    p.extend_from_slice(&9u16.to_le_bytes());
    p.extend_from_slice(&90u32.to_le_bytes());
    p.push(10);
    for k in [1u32, 2, 3, 4] {
        p.extend_from_slice(&k.to_le_bytes());
    }
    let (events, _) = trade.event(6, &p, items);
    assert!(matches!(&events[0], TradeEvent::Window { .. }));
}

fn window(trade: &mut Trade, items: &mut ItemBook, sub: u8, p: &[u8]) -> Window {
    match trade.event(sub, p, items).0.pop() {
        Some(TradeEvent::Window { window }) => window,
        other => panic!("no window: {other:?}"),
    }
}

fn other_adds(place: u8, table: u8, index: u16, dur: u64, amount: u8) -> Vec<u8> {
    let mut p = vec![place, table];
    p.extend_from_slice(&index.to_le_bytes());
    p.extend_from_slice(&dur.to_le_bytes());
    p.extend_from_slice(&0x0FFF_FFFFu32.to_le_bytes());
    p.extend_from_slice(&[amount, 9, 0, 0, 0, 0, 0]);
    p
}

#[test]
fn the_peer_is_the_other_one() {
    for (answered, serial) in [(true, 40), (false, 90)] {
        let (mut t, mut items) = (Trade::default(), book());
        start(&mut t, &mut items, answered);
        assert_eq!(t.window.as_ref().unwrap().peer_serial, serial);
    }
}

#[test]
fn a_done_trade_moves_exactly_what_was_in_the_window() {
    let (mut t, mut items) = (Trade::default(), book());
    start(&mut t, &mut items, false);
    // 15 of the 40 potions and the sword go, a shield and 7 potions come
    assert!(t.request(&json!({"op": "put", "place": 1, "bag_serial": 2, "amount": 15}), &items).is_some());
    assert!(t.request(&json!({"op": "put", "place": 0, "bag_serial": 1, "amount": 1}), &items).is_some());
    window(&mut t, &mut items, 14, &[0]);
    window(&mut t, &mut items, 14, &[0]);
    window(&mut t, &mut items, 15, &other_adds(0, 5, 20, 30, 0));
    let w = window(&mut t, &mut items, 15, &other_adds(1, 13, 4, 99, 7));
    assert_eq!(w.own.iter().map(|o| (o.place, o.amount)).collect::<Vec<_>>(), [(0, 55), (1, 15)]);
    assert_eq!(w.other.iter().map(|o| o.amount).collect::<Vec<_>>(), [30, 7]);
    let mut done = vec![0u8; 8];
    done[0] = 200;
    done.extend_from_slice(&FIRST.to_le_bytes());
    done.push(1);
    let (events, changed) = t.event(25, &done, &mut items);
    assert!(changed);
    assert_eq!(events, [TradeEvent::Closed { done: true, code: 0, money: vec![200, 0] }]);
    let mut have: Vec<_> = items.bag.iter().map(|i| (i.serial, i.table_code, i.amount)).collect();
    have.sort_unstable();
    assert_eq!(have, [(2, 13, 25), (FIRST, 5, 30), (FIRST + 1, 13, 7)]);
    assert!(t.window.is_none());
}

#[test]
fn a_closed_window_changes_nothing() {
    let (mut t, mut items) = (Trade::default(), book());
    start(&mut t, &mut items, false);
    t.request(&json!({"op": "put", "place": 0, "bag_serial": 1, "amount": 1}), &items);
    window(&mut t, &mut items, 14, &[0]);
    let before = items.bag.clone();
    let (events, changed) = t.event(26, &[0], &mut items);
    assert!(!changed && items.bag == before);
    assert_eq!(events, [TradeEvent::Closed { done: false, code: CLOSED_BY_SERVER, money: vec![] }]);
    for (sub, code) in [(8, CLOSED_BY_SELF), (9, CLOSED_BY_OTHER)] {
        start(&mut t, &mut items, false);
        assert_eq!(t.event(sub, &[0], &mut items).0, [TradeEvent::Closed { done: false, code, money: vec![] }]);
    }
    // a late "done" without a window does nothing either
    assert!(t.event(25, &[0; 11], &mut items).0.is_empty() && items.bag == before);
}

#[test]
fn nothing_is_sent_that_would_break_the_rules() {
    let (mut t, mut items) = (Trade::default(), book());
    let none = |t: &mut Trade, items: &ItemBook, v: Value| assert!(t.request(&v, items).is_none(), "{v}");
    none(&mut t, &items, json!({"op": "lock"}));
    start(&mut t, &mut items, false);
    none(&mut t, &items, json!({"op": "ok"}));
    none(&mut t, &items, json!({"op": "put", "place": 15, "bag_serial": 1, "amount": 1}));
    none(&mut t, &items, json!({"op": "put", "place": 0, "bag_serial": 7, "amount": 1}));
    none(&mut t, &items, json!({"op": "put", "place": 0, "bag_serial": 2, "amount": 41}));
    none(&mut t, &items, json!({"op": "put", "place": 0, "bag_serial": 2, "amount": 0}));
    assert!(t.request(&json!({"op": "put", "place": 0, "bag_serial": 2, "amount": 5}), &items).is_some());
    none(&mut t, &items, json!({"op": "put", "place": 0, "bag_serial": 1, "amount": 1}));
    none(&mut t, &items, json!({"op": "put", "place": 1, "bag_serial": 2, "amount": 5}));
    window(&mut t, &mut items, 11, &[0]);
    none(&mut t, &items, json!({"op": "money", "unit": 0, "amount": 5}));
    none(&mut t, &items, json!({"op": "take", "place": 0}));
    window(&mut t, &mut items, 12, &[0]);
    assert_eq!(t.request(&json!({"op": "ok"}), &items).unwrap().payload.len(), 16);
}

#[test]
fn the_other_side_can_still_change_after_the_own_lock() {
    let (mut t, mut items) = (Trade::default(), book());
    start(&mut t, &mut items, false);
    window(&mut t, &mut items, 11, &[0]);
    window(&mut t, &mut items, 15, &other_adds(0, 5, 20, 30, 0));
    let w = window(&mut t, &mut items, 18, &[0, 10]);
    assert!(w.own_locked && w.other.is_empty());
    let mut money = vec![1u8];
    money.extend_from_slice(&77u32.to_le_bytes());
    assert_eq!(window(&mut t, &mut items, 21, &money).other_money, [0, 77]);
}

#[test]
fn requests_and_events_round_trip() {
    for request in [
        TradeRequest::Ask { net_index: 1 },
        TradeRequest::Answer { asker_index: 1, asker_serial: 2 },
        TradeRequest::Put { place: 1, bag_serial: 2, amount: 3 },
        TradeRequest::Take { place: 1 },
        TradeRequest::Money { unit: 1, amount: 9 },
        TradeRequest::Lock,
        TradeRequest::Ok,
        TradeRequest::Cancel,
    ] {
        let data = serde_json::to_value(&request).unwrap();
        assert_eq!(TradeRequest::deserialize(&data).unwrap(), request);
    }
    for event in [
        TradeEvent::Asked { asker_index: 1, serial: 2 },
        TradeEvent::Window { window: Window::default() },
        TradeEvent::Closed { done: true, code: 0, money: vec![1, 2] },
        TradeEvent::Refused { op: "ask".into(), code: 2 },
    ] {
        let data = serde_json::to_value(&event).unwrap();
        assert_eq!(serde_json::from_value::<TradeEvent>(data).unwrap(), event);
    }
}
