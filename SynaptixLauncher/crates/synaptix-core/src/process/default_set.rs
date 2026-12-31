//! `System\DefaultSet.tmp`: the obfuscated hand-off blob the game client reads on start.
//! Layout (little endian, 93 bytes for client 4.15, 55 for 2.2.3.2):
//! `ip^K1:4 | port^K2:2 | id:N | serial^K3:4 | keys[4]^K4..7:16 | world^K8:2 |
//!  altTab(serial^K9):4 | premium(1^K9):4 | adult:4 | nation:2`
use std::net::Ipv4Addr;

pub const XOR_IP: u32 = 0xCB9C_4B3A;
pub const XOR_PORT: u16 = 0x4FB6;
pub const XOR_SERIAL: u32 = 0x6E65_E0AF;
pub const XOR_KEYS: [u32; 4] = [0xCFCF_22E6, 0x5BBC_DE6F, 0xACDF_5EDA, 0xBCCD_1B37];
pub const XOR_WORLD: u16 = 0x4B3A;
pub const XOR_ALT_TAB: u32 = 0xC89C_183A;

pub const LEGACY_VERSION: &str = "2.2.3.2";
pub const ID_LEN_LEGACY: usize = 13;
pub const ID_LEN_CURRENT: usize = 51;

/// Country code → index, then XOR-ed for the file (`GetNationCodeEncrypted`).
pub const NATION_XOR: u16 = 0x32D7;
const NATIONS: [&str; 11] = ["KR", "BR", "CN", "GB", "ID", "JP", "PH", "RU", "TW", "US", "TH"];
const DEFAULT_NATION: u16 = 6; // PH

/// Country code → raw nation index (`0..=10`; default `PH` = `6`).
pub fn nation_index(nation: &str) -> u16 {
    let key = nation.trim().to_ascii_uppercase();
    NATIONS.iter().position(|n| *n == key).map_or(DEFAULT_NATION, |i| i as u16)
}

pub fn nation_code(nation: &str) -> u16 {
    nation_index(nation) ^ NATION_XOR
}

pub struct LaunchData<'a> {
    pub ip: Ipv4Addr,
    pub port: u16,
    pub username: &'a str,
    pub account_serial: u32,
    pub master_keys: [u32; 4],
    pub client_version: &'a str,
    /// Already-encoded value from [`nation_code`].
    pub nation: u16,
}

pub fn id_len(version: &str) -> usize {
    if version == LEGACY_VERSION { ID_LEN_LEGACY } else { ID_LEN_CURRENT }
}

pub fn build(d: &LaunchData) -> Vec<u8> {
    let n = id_len(d.client_version);
    let mut b = Vec::with_capacity(4 + 2 + n + 4 + 16 + 2 + 4 + 4 + 4 + 2);
    b.extend_from_slice(&(u32::from_le_bytes(d.ip.octets()) ^ XOR_IP).to_le_bytes());
    b.extend_from_slice(&(d.port ^ XOR_PORT).to_le_bytes());
    let mut id = vec![0u8; n];
    for (slot, unit) in id.iter_mut().zip(d.username.encode_utf16()) {
        *slot = if unit < 0x80 { unit as u8 } else { b'?' };
    }
    b.extend_from_slice(&id);
    b.extend_from_slice(&(d.account_serial ^ XOR_SERIAL).to_le_bytes());
    for (key, mask) in d.master_keys.iter().zip(XOR_KEYS) {
        b.extend_from_slice(&(key ^ mask).to_le_bytes());
    }
    b.extend_from_slice(&XOR_WORLD.to_le_bytes()); // world id 0
    b.extend_from_slice(&(d.account_serial ^ XOR_ALT_TAB).to_le_bytes());
    b.extend_from_slice(&(1 ^ XOR_ALT_TAB).to_le_bytes()); // premium flag
    b.extend_from_slice(&0u32.to_le_bytes()); // adult flag
    b.extend_from_slice(&d.nation.to_le_bytes());
    b
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(version: &str) -> LaunchData<'_> {
        LaunchData {
            ip: Ipv4Addr::new(127, 0, 0, 1),
            port: 27780,
            username: "tester",
            account_serial: 1234,
            master_keys: [1, 2, 3, 4],
            client_version: version,
            nation: nation_code("PH"),
        }
    }

    #[test]
    fn sizes_match_legacy() {
        assert_eq!(build(&sample("4.15")).len(), 93);
        assert_eq!(build(&sample(LEGACY_VERSION)).len(), 55);
    }

    #[test]
    fn fields_are_xored_at_known_offsets() {
        let b = build(&sample("4.15"));
        assert_eq!(u32::from_le_bytes(b[0..4].try_into().unwrap()), 0x0100_007F ^ XOR_IP);
        assert_eq!(u16::from_le_bytes(b[4..6].try_into().unwrap()), 27780 ^ XOR_PORT);
        assert_eq!(&b[6..12], b"tester");
        assert!(b[12..57].iter().all(|&x| x == 0));
        assert_eq!(u32::from_le_bytes(b[57..61].try_into().unwrap()), 1234 ^ XOR_SERIAL);
        assert_eq!(u32::from_le_bytes(b[61..65].try_into().unwrap()), 1 ^ XOR_KEYS[0]);
        assert_eq!(u32::from_le_bytes(b[73..77].try_into().unwrap()), 4 ^ XOR_KEYS[3]);
        assert_eq!(u16::from_le_bytes(b[77..79].try_into().unwrap()), XOR_WORLD);
        assert_eq!(u32::from_le_bytes(b[79..83].try_into().unwrap()), 1234 ^ XOR_ALT_TAB);
        assert_eq!(u32::from_le_bytes(b[83..87].try_into().unwrap()), 1 ^ XOR_ALT_TAB);
        assert_eq!(u32::from_le_bytes(b[87..91].try_into().unwrap()), 0);
        assert_eq!(u16::from_le_bytes(b[91..93].try_into().unwrap()), 6 ^ NATION_XOR);
    }

    /// Bytes the legacy C# launcher (`GameStarter.FinalLaunchAoP`) writes for `sample("4.15")`,
    /// computed independently from its source: same order, same constants, little endian.
    const LEGACY_GOLDEN: &str = "454b9cca32237465737465720000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007de4656ee722cfcf6ddebc5bd95edfac331bcdbc3a4be81c9cc83b189cc800000000d132";

    #[test]
    fn output_is_byte_identical_to_the_legacy_launcher() {
        let hex: String = build(&sample("4.15")).iter().map(|b| format!("{b:02x}")).collect();
        assert_eq!(hex, LEGACY_GOLDEN);
    }

    #[test]
    fn long_username_is_cut_to_field() {
        let long = "x".repeat(80);
        let mut d = sample(LEGACY_VERSION);
        d.username = &long;
        let b = build(&d);
        assert_eq!(&b[6..19], "x".repeat(13).as_bytes());
        assert_eq!(b.len(), 55);
    }

    #[test]
    fn nation_table() {
        assert_eq!(nation_code("kr"), NATION_XOR);
        assert_eq!(nation_code(" th "), 10 ^ NATION_XOR);
        assert_eq!(nation_code("US"), 9 ^ NATION_XOR);
        assert_eq!(nation_code(""), 6 ^ NATION_XOR);
        assert_eq!(nation_code("zz"), 6 ^ NATION_XOR);
    }
}
