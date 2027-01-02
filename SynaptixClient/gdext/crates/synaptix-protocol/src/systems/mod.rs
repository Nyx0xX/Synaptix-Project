//! One file per game system. A system owns its message type, turns server messages into JSON events and JSON
//! requests into messages. Adding one: a file here, and its lines in the three functions below. A system that
//! must remember something is a field of `Systems`.

use crate::frame::WireMessage;
use crate::items::ItemBook;
use serde::Deserialize;
use serde_json::Value;

pub mod animus;
pub mod auction;
pub mod friends;
pub mod guild;
pub mod mau;
pub mod mining;
pub mod post;
pub mod quest;
pub mod skills;
pub mod store;
pub mod tower_trap;
pub mod trade;
pub mod trunk;

/// True when a system file reads this message.
pub fn owns(msg_type: u8, sub_type: u8) -> bool {
    matches!(
        msg_type,
        animus::MSG_TYPE
            | auction::MSG_TYPE
            | friends::MSG_TYPE
            | guild::MSG_TYPE
            | mau::MSG_TYPE
            | mining::MSG_TYPE
            | post::MSG_TYPE
            | quest::MSG_TYPE
            | trade::MSG_TYPE
            | store::MSG_TYPE
            | trunk::MSG_TYPE
    ) || (msg_type == skills::MSG_TYPE && skills::handles(sub_type))
        || (msg_type == tower_trap::MSG_TYPE && tower_trap::handles(sub_type))
}

/// Whether the text of a request can be read at all (not whether it can be sent now).
pub fn parses(system: &str, data: &Value) -> bool {
    match system {
        animus::NAME => animus::AnimusRequest::deserialize(data).is_ok(),
        auction::NAME => auction::AuctionRequest::deserialize(data).is_ok(),
        guild::NAME => guild::GuildRequest::deserialize(data).is_ok(),
        mau::NAME => mau::MauRequest::deserialize(data).is_ok(),
        mining::NAME => mining::MiningRequest::deserialize(data).is_ok(),
        post::NAME => post::PostRequest::deserialize(data).is_ok(),
        quest::NAME => quest::QuestRequest::deserialize(data).is_ok(),
        skills::NAME => skills::SkillRequest::deserialize(data).is_ok(),
        friends::NAME => friends::FriendRequest::deserialize(data).is_ok(),
        tower_trap::NAME => tower_trap::TowerTrapRequest::deserialize(data).is_ok(),
        trade::NAME => trade::TradeRequest::deserialize(data).is_ok(),
        store::NAME => store::StoreRequest::deserialize(data).is_ok(),
        trunk::NAME => trunk::TrunkRequest::deserialize(data).is_ok(),
        _ => false,
    }
}

#[derive(Debug, Default)]
pub struct Systems {
    animus: animus::Animus,
    auction: auction::Auction,
    guild: guild::Guild,
    mau: mau::Mau,
    mining: mining::Mining,
    post: post::Post,
    quest: quest::Quest,
    trade: trade::Trade,
    skills: skills::Skills,
    store: store::Store,
    tower_trap: tower_trap::TowerTrap,
    trunk: trunk::Trunk,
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
            tower_trap::MSG_TYPE if tower_trap::handles(msg.sub_type) => {
                let (events, changed) = self.tower_trap.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (tower_trap::NAME, e)).collect(), changed)
            }
            skills::MSG_TYPE if skills::handles(msg.sub_type) => {
                let event = self.skills.event(msg.sub_type, &msg.payload);
                let event = event.and_then(|e| serde_json::to_value(e).ok());
                (event.into_iter().map(|e| (skills::NAME, e)).collect(), false)
            }
            store::MSG_TYPE => {
                let (events, changed) = self.store.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (store::NAME, e)).collect(), changed)
            }
            trunk::MSG_TYPE => {
                let (events, changed) = self.trunk.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (trunk::NAME, e)).collect(), changed)
            }
            auction::MSG_TYPE => {
                let (events, changed) = self.auction.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (auction::NAME, e)).collect(), changed)
            }
            post::MSG_TYPE => {
                let (events, changed) = self.post.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (post::NAME, e)).collect(), changed)
            }
            guild::MSG_TYPE => {
                let (events, changed) = self.guild.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (guild::NAME, e)).collect(), changed)
            }
            quest::MSG_TYPE => {
                let (events, changed) = self.quest.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (quest::NAME, e)).collect(), changed)
            }
            mau::MSG_TYPE => {
                let (events, changed) = self.mau.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (mau::NAME, e)).collect(), changed)
            }
            animus::MSG_TYPE => {
                let (events, changed) = self.animus.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (animus::NAME, e)).collect(), changed)
            }
            mining::MSG_TYPE => {
                let (events, changed) = self.mining.event(msg.sub_type, &msg.payload, items);
                let events = events.iter().filter_map(|e| serde_json::to_value(e).ok());
                (events.map(|e| (mining::NAME, e)).collect(), changed)
            }
            _ => (Vec::new(), false),
        }
    }

    /// Login downloads and world spawn/destroy informs carried on `MSG_TYPE = 3` (`INIT`).
    pub fn init_event(&mut self, sub: u8, payload: &[u8]) -> Vec<(&'static str, Value)> {
        let mut out = Vec::new();
        if let Some(ev) = self.quest.init_event(sub, payload).and_then(|e| serde_json::to_value(e).ok()) {
            out.push((quest::NAME, ev));
        }
        if let Some(ev) = self.mau.init_event(sub, payload).and_then(|e| serde_json::to_value(e).ok()) {
            out.push((mau::NAME, ev));
        }
        if let Some(ev) = self.animus.init_event(sub, payload).and_then(|e| serde_json::to_value(e).ok()) {
            out.push((animus::NAME, ev));
        }
        if let Some(ev) = self.tower_trap.init_event(sub, payload).and_then(|e| serde_json::to_value(e).ok()) {
            out.push((tower_trap::NAME, ev));
        }
        out
    }

    /// The message for a request. `None` for an unknown system or a request that cannot go out now.
    pub fn request(&mut self, system: &str, data: &Value, items: &ItemBook) -> Option<WireMessage> {
        match system {
            animus::NAME => self.animus.request(data, items),
            auction::NAME => self.auction.request(data, items),
            guild::NAME => self.guild.request(data, items),
            mau::NAME => self.mau.request(data, items),
            mining::NAME => self.mining.request(data, items),
            post::NAME => self.post.request(data, items),
            quest::NAME => self.quest.request(data, items),
            skills::NAME => self.skills.request(data),
            friends::NAME => friends::request(data),
            tower_trap::NAME => self.tower_trap.request(data, items),
            trade::NAME => self.trade.request(data, items),
            store::NAME => self.store.request(data, items),
            trunk::NAME => self.trunk.request(data, items),
            _ => None,
        }
    }
}
