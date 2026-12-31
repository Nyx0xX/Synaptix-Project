//! The server sends 32-bit vitals in `stat_uncap32`; the length tells which layout came.
use synaptix_protocol::frame::WireMessage;
use synaptix_protocol::packets::{decode_alter_hp, decode_max_hfsp, WireMode};

#[test]
fn max_vitals_are_read_by_length() {
    let mut wide = Vec::new();
    for v in [70_000u32, 300, 200] {
        wide.extend_from_slice(&v.to_le_bytes());
    }
    let got = decode_max_hfsp(&WireMessage::new(11, 3, wide), WireMode::Vanilla415).unwrap();
    assert_eq!((got.max_hp, got.max_fp, got.max_sp), (70_000, 300, 200));

    let narrow = vec![100, 0, 50, 0, 40, 0];
    let got = decode_max_hfsp(&WireMessage::new(11, 3, narrow), WireMode::Vanilla415).unwrap();
    assert_eq!((got.max_hp, got.max_fp, got.max_sp), (100, 50, 40));
}

#[test]
fn hp_is_read_by_length() {
    let wide = 70_000u32.to_le_bytes().to_vec();
    assert_eq!(decode_alter_hp(&WireMessage::new(11, 14, wide), WireMode::Vanilla415).unwrap(), 70_000);
    assert_eq!(decode_alter_hp(&WireMessage::new(11, 14, vec![9, 1]), WireMode::Vanilla415).unwrap(), 265);
}
