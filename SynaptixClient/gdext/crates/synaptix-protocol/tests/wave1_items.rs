//! Serial numbers and list changes of the item book.
use synaptix_protocol::frame::WireMessage;
use synaptix_protocol::items::{ItemBook, ItemRequest};

/// `[3, 4]` with one worn part (part 2) and one jewel.
fn base() -> WireMessage {
    let mut p = vec![0u8; 274];
    for part in 0..8 {
        p[83 + part * 12] = 0xFF;
    }
    for i in 0..7 {
        p[179 + i * 11] = 0xFF;
    }
    p[83 + 2 * 12] = 2;
    p[83 + 2 * 12 + 1] = 40;
    p[179] = 9;
    WireMessage::new(3, 4, p)
}

fn bag(items: &[(u8, u16, u64, u8)]) -> WireMessage {
    let mut p = vec![0u8, 1, items.len() as u8];
    for &(table, index, amount, slot) in items {
        p.push(table);
        p.extend_from_slice(&index.to_le_bytes());
        p.extend_from_slice(&amount.to_le_bytes());
        p.push(slot);
        p.extend_from_slice(&[0; 9]);
    }
    WireMessage::new(3, 6, p)
}

fn forces(indices: &[u16]) -> WireMessage {
    let mut p = vec![0u8, indices.len() as u8];
    for i in indices {
        p.extend_from_slice(&i.to_le_bytes());
        p.extend_from_slice(&[0; 9]);
    }
    WireMessage::new(3, 10, p)
}

fn book() -> ItemBook {
    let mut book = ItemBook::default();
    assert!(book.apply(&base()));
    assert!(book.apply(&bag(&[(2, 41, 100, 0), (13, 5, 20, 1)])));
    assert!(book.apply(&forces(&[7, 8])));
    book
}

#[test]
fn serials_follow_equipment_jewels_bag_forces() {
    let b = book();
    assert_eq!(b.equipment.iter().map(|w| (w.serial, w.part)).collect::<Vec<_>>(), [(0, 2), (1, 8)]);
    assert_eq!(b.bag.iter().map(|i| i.serial).collect::<Vec<_>>(), [2, 3]);
    assert_eq!(b.forces.iter().map(|f| (f.serial, f.force_index)).collect::<Vec<_>>(), [(4, 7), (5, 8)]);
}

#[test]
fn equip_swaps_only_after_a_good_answer() {
    let mut b = book();
    b.expect(ItemRequest::Equip(2));
    assert!(!b.apply(&WireMessage::new(7, 10, vec![7])));
    assert_eq!(b.bag[0].serial, 2);
    b.expect(ItemRequest::Equip(2));
    assert!(b.apply(&WireMessage::new(7, 10, vec![0])));
    assert!(b.equipment.iter().any(|w| w.serial == 2 && w.part == 2));
    assert!(b.bag.iter().any(|i| i.serial == 0 && i.slot == 0));
}

#[test]
fn amounts_and_removal() {
    let mut b = book();
    assert!(b.apply(&WireMessage::new(20, 3, vec![0, 3, 0, 9, 0, 0, 0])));
    assert_eq!(b.bag[1].amount, 9);
    assert!(b.apply(&WireMessage::new(7, 23, vec![0, 3, 0])));
    assert_eq!(b.bag.len(), 1);
}

#[test]
fn a_jewel_goes_on_only_after_a_good_answer_and_can_replace_one() {
    let mut b = book();
    // Bag serial 3 is from table 13; make it a jewel like the worn one.
    let table = b.equipment.iter().find(|w| w.serial == 1).unwrap().table_code;
    assert!((8..=10).contains(&table));
    b.bag[1].table_code = table;
    b.expect(ItemRequest::Embellish(3, None));
    assert!(!b.apply(&WireMessage::new(7, 12, vec![5])));
    assert_eq!(b.equipment.len(), 2);
    b.expect(ItemRequest::Embellish(3, Some(1)));
    assert!(b.apply(&WireMessage::new(7, 12, vec![0])));
    assert!(b.equipment.iter().any(|w| w.serial == 3 && w.part == 8));
    assert!(!b.equipment.iter().any(|w| w.serial == 1));
    assert!(b.bag.iter().any(|i| i.serial == 1));
    b.expect(ItemRequest::Embellish(1, None));
    assert!(b.apply(&WireMessage::new(7, 12, vec![0])));
    assert!(b.equipment.iter().any(|w| w.serial == 1 && w.part == 9));
}

#[test]
fn embellish_request_is_six_bytes() {
    let m = synaptix_protocol::packets::build_embellish_request(0, 0x0102, 0xFFFF);
    assert_eq!((m.msg_type, m.sub_type, m.payload.as_slice()), (7, 11, &[0u8, 2, 1, 0, 0xFF, 0xFF][..]));
}
