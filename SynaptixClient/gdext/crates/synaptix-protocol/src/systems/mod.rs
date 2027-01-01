//! One file per game system. A system owns its message type, turns server messages into JSON events and JSON
//! requests into messages. Adding one: a file here, and its lines in the three functions below. A system that
//! must remember something is a field of `Systems`.

use crate::frame::WireMessage;
use crate::items::ItemBook;
use serde::Deserialize;
use serde_json::Value;

pub mod friends;
pub mod skills;
pub mod trade;

/// True when a system file reads this message.
pub fn owns(msg_type: u8, sub_type: u8) -> bool {
    matches!(msg_type, friends::MSG_TYPE | trade::MSG_TYPE) || (msg_type == skills::MSG_TYPE && skills::handles(sub_type))
}

/// Whether the text of a request can be read at all (not whether it can be sent now).
pub fn parses(system: &str, data: &Value) -> bool {
    match system {
        skills::NAME => skills::SkillRequest::deserialize(data).is_ok(),
        friends::NAME => friends::FriendRequest::deserialize(data).is_ok(),
        trade::NAME => trade::TradeRequest::deserialize(data).is_ok(),
        _ => false,
    }
}

#[derive(Debug, Default)]
pub struct Systems {
    trade: trade::Trade,
    skills: skills::Skills,
}

impl Systems {
    /// `(system name, event)` for a server message, and true when the item book changed.
    pub fn event(&mut self, msg: &WireMessage, items: &mut ItemBook) -> (Vec<(&'static str, Value)>, bool) {
        match msg.msg_type {
            friends::MSG_TYPE => {
                let event = friends::event(msg.sub_type, &msg.payload);
                (event.into_iter().map(|e| (friends::NAME, e)).collect(), false)
            }
            trade::MSG_TYPE => {
                let (events, changed) = self.trade.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (trade::NAME, e)).collect(), changed)
            }
            skills::MSG_TYPE => {
                let event = self.skills.event(msg.sub_type, &msg.payload);
                let event = event.and_then(|e| serde_json::to_value(e).ok());
                (event.into_iter().map(|e| (skills::NAME, e)).collect(), false)
            }
            _ => (Vec::new(), false),
        }
    }

    /// The message for a request. `None` for an unknown system or a request that cannot go out now.
    pub fn request(&mut self, system: &str, data: &Value, items: &ItemBook) -> Option<WireMessage> {
        match system {
            skills::NAME => self.skills.request(data),
            friends::NAME => friends::request(data),
            trade::NAME => self.trade.request(data, items),
            _ => None,
        }
    }
}
