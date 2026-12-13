//! Minimal fixed-length hex decoding for hashes, keys and signatures.

/// Decodes exactly `N` bytes from `text` (case-insensitive, no separators).
pub fn decode<const N: usize>(text: &str) -> Option<[u8; N]> {
    let t = text.trim().as_bytes();
    if t.len() != N * 2 {
        return None;
    }
    let mut out = [0u8; N];
    for (slot, pair) in out.iter_mut().zip(t.chunks_exact(2)) {
        *slot = (nibble(pair[0])? << 4) | nibble(pair[1])?;
    }
    Some(out)
}

fn nibble(c: u8) -> Option<u8> {
    match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(c - b'a' + 10),
        b'A'..=b'F' => Some(c - b'A' + 10),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decodes_mixed_case() {
        assert_eq!(decode::<2>("0aFf"), Some([0x0A, 0xFF]));
        assert_eq!(decode::<2>(" 0aff\n"), Some([0x0A, 0xFF]));
    }

    #[test]
    fn rejects_bad_length_and_digits() {
        assert_eq!(decode::<2>("0af"), None);
        assert_eq!(decode::<2>("0aff00"), None);
        assert_eq!(decode::<2>("0agf"), None);
        assert_eq!(decode::<1>("é1"), None);
    }
}
