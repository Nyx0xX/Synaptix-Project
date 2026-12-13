//! Faction online counts from the race-online endpoint. Any failure yields zeros, never an
//! error, because this only decorates the UI.
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct FactionCounts {
    #[serde(default)]
    pub bellato: u32,
    #[serde(default)]
    pub cora: u32,
    #[serde(default)]
    pub accretia: u32,
}

/// Case-insensitive keys; unknown fields are ignored; negatives and non-numbers count as 0.
pub fn parse_counts(text: &str) -> FactionCounts {
    let Ok(serde_json::Value::Object(map)) = serde_json::from_str::<serde_json::Value>(text) else {
        return FactionCounts::default();
    };
    let pick = |name: &str| {
        map.iter()
            .find(|(k, _)| k.eq_ignore_ascii_case(name))
            .and_then(|(_, v)| v.as_u64())
            .map_or(0, |n| u32::try_from(n).unwrap_or(u32::MAX))
    };
    FactionCounts { bellato: pick("bellato"), cora: pick("cora"), accretia: pick("accretia") }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_the_three_counts() {
        let c = parse_counts(r#"{"Bellato":134,"cora":97,"ACCRETIA":181,"extra":1}"#);
        assert_eq!(c, FactionCounts { bellato: 134, cora: 97, accretia: 181 });
    }

    #[test]
    fn garbage_missing_and_negative_values_are_zero() {
        assert_eq!(parse_counts("not json"), FactionCounts::default());
        assert_eq!(parse_counts("[1,2,3]"), FactionCounts::default());
        let c = parse_counts(r#"{"bellato":-5,"cora":"x"}"#);
        assert_eq!(c, FactionCounts::default());
    }
}
