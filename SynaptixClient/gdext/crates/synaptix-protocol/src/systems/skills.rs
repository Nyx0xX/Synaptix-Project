//! Skills, class skills and forces cast as buffs: `[17, 1|4|7]` with their answers, and `[17, 110]` cancel.
//! The request carries a number (`byAttackSerial`) that the answer repeats, so an answer is matched to its request.

use crate::frame::WireMessage;
use crate::packets::{build_effect_cancel_request, build_force_buff_request, build_skill_buff_request};
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "skills";
pub const MSG_TYPE: u8 = 17;

/// The other `[17, x]` messages (buff times, HP) have their own readers.
pub fn handles(sub_type: u8) -> bool {
    matches!(sub_type, 2 | 3 | 5 | 6 | 8 | 9)
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Ref {
    pub kind: u8,
    pub net_index: u16,
    pub serial: u32,
}

#[derive(Debug, Clone, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum SkillRequest {
    UseSkill { index: u16, target: Ref },
    UseClassSkill { index: u16, target: Ref },
    UseForce { force_serial: u16, target: Ref },
    Cancel { code: u16 },
}

#[derive(Debug, Clone, PartialEq, Serialize)]
pub enum SkillEvent {
    /// `err` 0: done. `index` is the skill number, or the force box serial for a force.
    Answered { source: &'static str, index: u16, err: u8, reason: &'static str, target: Ref },
    /// Somebody else's cast.
    Seen { source: &'static str, index: u16, level: u8, performer: Ref, target: Ref, ok: bool },
}

/// The server's refusal numbers. 7, 13 and 21 are used twice; the name says both.
pub fn reason(code: u8) -> &'static str {
    match code {
        0 => "",
        1 => "no_force",
        2 => "no_target",
        3 => "mastery",
        4 => "race",
        5 => "target",
        6 => "gauge",
        7 => "sealed_or_too_many_curses",
        8 => "no_effect",
        9 => "delay",
        10 => "immune",
        11 => "weaker",
        12 => "running",
        13 => "not_receivable_or_combat_mode",
        14 => "riding",
        15 => "class_skill",
        16 => "class",
        17 => "locked",
        18 => "town",
        21 => "potion_effect_or_disabled",
        22 => "no_cloak",
        24 => "stunned",
        25 => "invisible",
        26 => "self_destruct",
        28 => "flying",
        29..=31 => "resists",
        34 => "grade",
        243 => "same_effect",
        255 => "failed",
        _ => "other",
    }
}

#[derive(Debug, Default)]
pub struct Skills {
    number: u8,
    /// `(number, source, index, target)` of the requests without an answer.
    sent: Vec<(u8, &'static str, u16, Ref)>,
}

/// Older ones never get an answer.
const REMEMBERED: usize = 16;

impl Skills {
    pub fn request(&mut self, data: &Value) -> Option<WireMessage> {
        let (source, index, target) = match SkillRequest::deserialize(data).ok()? {
            SkillRequest::Cancel { code } => return Some(build_effect_cancel_request(0, code)),
            SkillRequest::UseSkill { index, target } => ("skill", index, target),
            SkillRequest::UseClassSkill { index, target } => ("class_skill", index, target),
            SkillRequest::UseForce { force_serial, target } => ("force", force_serial, target),
        };
        self.number = self.number % 255 + 1;
        let mut msg = match source {
            "force" => build_force_buff_request(index, target.kind, target.net_index, target.serial),
            "skill" => build_skill_buff_request(4, index, target.kind, target.net_index, target.serial),
            _ => build_skill_buff_request(7, index, target.kind, target.net_index, target.serial),
        };
        // byAttackSerial. [17, 4] has a one byte skill number (15 bytes).
        msg.payload[9] = self.number;
        if source == "skill" {
            msg.payload.remove(1);
        }
        if self.sent.len() >= REMEMBERED {
            self.sent.remove(0);
        }
        self.sent.push((self.number, source, index, target));
        Some(msg)
    }

    pub fn event(&mut self, sub_type: u8, p: &[u8]) -> Option<SkillEvent> {
        match sub_type {
            2 | 5 | 8 => {
                let (err, number) = match (sub_type, p.len()) {
                    (2, 6) => (p[0], p[5]),
                    (5 | 8, 2) => (p[0], p[1]),
                    _ => return None,
                };
                let at = self.sent.iter().position(|s| s.0 == number)?;
                let (_, source, index, target) = self.sent.remove(at);
                Some(SkillEvent::Answered { source, index, err, reason: reason(err), target })
            }
            3 | 6 | 9 if p.len() >= 18 => {
                let who = |at: usize| Ref {
                    kind: p[at],
                    net_index: u16::from_le_bytes([p[at + 1], p[at + 2]]),
                    serial: u32::from_le_bytes([p[at + 3], p[at + 4], p[at + 5], p[at + 6]]),
                };
                // A force has its effect in front of the two names, the others behind them.
                let (names, effect) = if sub_type == 3 { (3, 1) } else { (1, 15) };
                let (source, index, level) = match sub_type {
                    3 => ("force", u16::from(p[effect]), p[effect + 1]),
                    6 => ("skill", u16::from(p[effect]), p[effect + 1]),
                    _ => ("class_skill", u16::from_le_bytes([p[effect], p[effect + 1]]), 0),
                };
                let (performer, target) = (who(names), who(names + 7));
                Some(SkillEvent::Seen { source, index, level, performer, target, ok: p[0] == 0 })
            }
            _ => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn use_skill(s: &mut Skills, op: &str) -> WireMessage {
        let target = json!({"kind": 0, "net_index": 3, "serial": 77});
        let data = match op {
            "use_force" => json!({"op": op, "force_serial": 5, "target": target}),
            _ => json!({"op": op, "index": 12, "target": target}),
        };
        s.request(&data).expect("packet")
    }

    #[test]
    fn requests_have_the_server_sizes_and_numbers() {
        let mut s = Skills::default();
        let force = use_skill(&mut s, "use_force");
        assert_eq!((force.sub_type, force.payload.len(), force.payload[9]), (1, 16, 1));
        assert_eq!(force.payload[..9], [5, 0, 0, 3, 0, 77, 0, 0, 0]);
        let skill = use_skill(&mut s, "use_skill");
        assert_eq!((skill.sub_type, skill.payload.len(), skill.payload[8]), (4, 15, 2));
        assert_eq!(skill.payload[..8], [12, 0, 3, 0, 77, 0, 0, 0]);
        let class = use_skill(&mut s, "use_class_skill");
        assert_eq!((class.sub_type, class.payload.len(), class.payload[9]), (7, 16, 3));
        let cancel = s.request(&json!({"op": "cancel", "code": 0x1002})).expect("packet");
        assert_eq!((cancel.sub_type, cancel.payload), (110, vec![0, 0, 2, 0x10, 0, 0, 0, 0]));
    }

    #[test]
    fn an_answer_finds_its_request_once() {
        let mut s = Skills::default();
        use_skill(&mut s, "use_force");
        use_skill(&mut s, "use_skill");
        let target = Ref { kind: 0, net_index: 3, serial: 77 };
        let done = SkillEvent::Answered { source: "skill", index: 12, err: 0, reason: "", target };
        assert_eq!(s.event(5, &[0, 2]), Some(done));
        assert_eq!(s.event(5, &[0, 2]), None);
        let refused = SkillEvent::Answered { source: "force", index: 5, err: 6, reason: "gauge", target };
        assert_eq!(s.event(2, &[6, 0, 0, 0, 0, 1]), Some(refused));
        // The class change notice has the same number and six bytes.
        assert_eq!(s.event(8, &[0, 0, 0, 0, 1, 0]), None);
    }

    #[test]
    fn a_seen_cast_has_both_layouts() {
        let mut s = Skills::default();
        let a = [0, 3, 0, 9, 0, 0, 0];
        let b = [1, 4, 0, 8, 0, 0, 0];
        let performer = Ref { kind: 0, net_index: 3, serial: 9 };
        let target = Ref { kind: 1, net_index: 4, serial: 8 };
        let force = [&[0, 21, 2][..], &a, &b, &[0]].concat();
        let seen = SkillEvent::Seen { source: "force", index: 21, level: 2, performer, target, ok: true };
        assert_eq!(s.event(3, &force), Some(seen));
        let class = [&[0][..], &a, &b, &[44, 1], &[0]].concat();
        let seen = SkillEvent::Seen { source: "class_skill", index: 300, level: 0, performer, target, ok: true };
        assert_eq!(s.event(9, &class), Some(seen));
    }
}
