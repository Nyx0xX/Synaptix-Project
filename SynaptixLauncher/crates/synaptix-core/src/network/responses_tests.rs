use super::*;

#[test]
fn a_refused_world_list_reports_its_code() {
    let real = [0x14, 0, 0x15, 0x06, 0, 0x0d, 0, 1, 1, 9, b'R', b'F', b' ', b'N', b'O', b'V', b'U', 0, 0, 0];
    assert_eq!(world_list_status(&real), None);
    let mut denied = real;
    denied[4] = 31;
    assert_eq!(world_list_status(&denied), Some(31));
    assert_eq!(world_list_status(&[7, 0, 0x15, 0x06, 1, 9, 0]), None);
}

#[test]
fn crypt_key_parses_and_rejects() {
    let k = parse_crypt_key(&[7, 0, 0x15, 0x0D, 0x10, 0x34, 0x12]).unwrap();
    assert_eq!(k, CryptKey { plus: 0x10, xor: 0x1234 });
    assert!(parse_crypt_key(&[7, 0, 0x15, 0x0E, 0, 0, 0]).is_err());
    assert!(parse_crypt_key(&[6, 0, 0x15, 0x0D, 0, 0]).is_err());
}

#[test]
fn login_success_reads_fields() {
    let mut p = vec![0u8; 18];
    p[2] = 0x15;
    p[3] = 0x04;
    p[5..9].copy_from_slice(&0xAABBCCDDu32.to_le_bytes());
    p[10..14].copy_from_slice(&2u32.to_le_bytes());
    p[17] = 1;
    let ok = parse_login(&p).unwrap();
    assert_eq!(ok, LoginOk { account_serial: 0xAABBCCDD, billing_type: 2, is_adult: true });
    p[4] = 6;
    assert!(parse_login(&p).is_ok());
}

#[test]
fn login_short_success_defaults() {
    let ok = parse_login(&[5, 0, 0x15, 0x04, 0]).unwrap();
    assert_eq!(ok.account_serial, 0);
}

#[test]
fn login_failure_maps_message() {
    let err = parse_login(&[5, 0, 0x15, 0x04, 3]).unwrap_err();
    assert!(matches!(err, NetError::Rejected(3)));
    assert_eq!(rejection_message(&err).unwrap().1, "Wrong Password input.");
    assert!(parse_login(&[4, 0, 0x15, 0x04]).is_err());
}

fn world_frame(entries: &[(u8, &str, u8)]) -> Vec<u8> {
    let mut p = vec![0, 0, 0x15, 0x06, 0, 0, 0, entries.len() as u8];
    for (open, name, kind) in entries {
        p.push(*open);
        p.push(name.len() as u8);
        p.extend_from_slice(name.as_bytes());
        p.push(*kind);
    }
    p
}

#[test]
fn world_list_parses_entries() {
    let w = parse_world_list(&world_frame(&[(1, "Ether\0", 0), (0, "Rift\0", 3)]));
    assert_eq!(
        w,
        vec![
            World { code: 0, open: true, name: "Ether".into(), kind: 0 },
            World { code: 1, open: false, name: "Rift".into(), kind: 3 }
        ]
    );
}

#[test]
fn world_list_stops_at_truncation_and_wrong_opcode() {
    let mut p = world_frame(&[(1, "Ether", 0), (1, "Rift", 0)]);
    p.truncate(p.len() - 3);
    assert_eq!(parse_world_list(&p).len(), 1);
    p[3] = 0x07;
    assert!(parse_world_list(&p).is_empty());
}

#[test]
fn world_list_short_layout() {
    // 7 bytes: short layout, count@4=1, entry at 5 = [id=9][len=2] but no name bytes left.
    assert!(parse_world_list(&[7, 0, 0x15, 0x06, 1, 9, 2]).is_empty());
    // 8 bytes: long layout, count@7=0.
    assert!(parse_world_list(&[8, 0, 0x15, 0x06, 1, 2, 3, 0]).is_empty());
    // 7 bytes: short layout with an empty-name world.
    let w = parse_world_list(&[7, 0, 0x15, 0x06, 1, 9, 0]);
    assert_eq!(w, vec![World { code: 0, open: true, name: String::new(), kind: 0 }]);
}

#[test]
fn enter_world_parses_endpoint() {
    let mut p = vec![0u8; 27];
    p[2] = 0x15;
    p[3] = 0x08;
    p[5..9].copy_from_slice(&[127, 0, 0, 1]);
    p[9..11].copy_from_slice(&27015u16.to_le_bytes());
    for (i, k) in [1u32, 2, 3, 0xFFFF_FFFF].iter().enumerate() {
        p[11 + i * 4..15 + i * 4].copy_from_slice(&k.to_le_bytes());
    }
    let e = parse_enter_world(&p).unwrap();
    assert_eq!((e.ip, e.port), ([127, 0, 0, 1], 27015));
    assert_eq!(e.master_keys, [1, 2, 3, 0xFFFF_FFFF]);
    p[4] = 1;
    assert!(parse_enter_world(&p).is_err());
    assert!(parse_enter_world(&p[..26]).is_err());
}
