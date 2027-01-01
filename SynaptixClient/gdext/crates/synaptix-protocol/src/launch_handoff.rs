//! The launcher's session over the child's standard input: JSON `synaptix.launch_handoff` v1
//! (`security/docs/LAUNCHER_HANDOFF_CONTRACT_V1.md`), ended by closing the pipe. The schema,
//! lifetime and nonce checks are `synaptix-shield`'s. Nothing here may print or log the message.
use std::net::Ipv4Addr;

use synaptix_shield::handoff::read_and_validate_handoff;
use synaptix_shield::ShieldError;

use crate::default_set::DefaultSetHandoff;

pub use synaptix_shield::handoff::MAX_HANDOFF_BYTES;

/// A fixed text per kind of refusal: the library's own texts can quote the input.
fn refusal(error: ShieldError) -> &'static str {
    match error {
        ShieldError::Json(_) => "not a launcher message",
        ShieldError::IntegrityFailed { reason, .. } if reason.starts_with("handoff expired") => "the sign-in has expired",
        ShieldError::IntegrityFailed { reason, .. } if reason.starts_with("handoff issued") => "the computer's clock is wrong",
        ShieldError::IntegrityFailed { reason, .. } if reason.starts_with("unsupported") => "unknown message version",
        _ => "incomplete message",
    }
}

pub fn decode_launch_handoff(message: &[u8], now_unix_sec: u64) -> Result<DefaultSetHandoff, &'static str> {
    let h = read_and_validate_handoff(message, now_unix_sec).map_err(refusal)?;
    Ok(DefaultSetHandoff {
        gate_ip: h.zone_ip.parse::<Ipv4Addr>().map_err(|_| "incomplete message")?,
        gate_port: h.zone_port,
        account_id: h.username.clone(),
        account_serial: h.account_serial,
        master_keys: h.master_keys,
        world_id: h.world_id,
        personal_serial_echo: h.account_serial,
        premium: u32::from(h.premium),
        is_adult: h.adult,
        nation_index: h.nation,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    const NOW: u64 = 1_800_000_000;

    /// Made-up session, in the field order the launcher writes.
    fn message(issued: u64) -> String {
        format!(
            r#"{{"schema":"synaptix.launch_handoff","version":1,"issued_unix_sec":{issued},"ttl_sec":45,"launch_nonce_hex":"00112233445566778899aabbccddeeff","zone_ip":"127.0.0.1","zone_port":27780,"username":"tester","account_serial":1234,"master_keys":[1,2,3,4],"world_id":0,"premium":true,"adult":false,"nation":6}}"#
        )
    }

    #[test]
    fn the_launchers_message_gives_the_session() {
        let h = decode_launch_handoff(message(NOW).as_bytes(), NOW + 10).unwrap();
        assert_eq!((h.gate_ip.to_string().as_str(), h.gate_port), ("127.0.0.1", 27780));
        assert_eq!((h.account_id.as_str(), h.account_serial, h.master_keys), ("tester", 1234, [1, 2, 3, 4]));
        assert_eq!((h.premium, h.is_adult, h.nation_index), (1, false, 6));
    }

    #[test]
    fn refusals_have_fixed_texts() {
        let good = message(NOW);
        let cases = [
            (message(NOW - 100), "the sign-in has expired"),
            (message(NOW + 100), "the computer's clock is wrong"),
            (good.replace(r#""version":1"#, r#""version":2"#), "unknown message version"),
            (good.replace("[1,2,3,4]", "[0,0,0,0]"), "incomplete message"),
            (good.replace("127.0.0.1", "nowhere"), "incomplete message"),
            (good[..good.len() - 5].to_string(), "not a launcher message"),
            ("SXHO".to_string(), "not a launcher message"),
        ];
        for (text, reason) in cases {
            assert_eq!(decode_launch_handoff(text.as_bytes(), NOW).err(), Some(reason));
        }
    }
}
