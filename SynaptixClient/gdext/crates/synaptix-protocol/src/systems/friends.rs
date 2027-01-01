//! Friend messages `[31, *]` (server: `zs-sim/src/buddy.rs`).

use crate::frame::WireMessage;
use crate::packets::{
    build_buddy_add_answer_request, build_buddy_add_request, build_buddy_del_request, build_buddy_download_request,
    msg_type,
};
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "friends";
pub const MSG_TYPE: u8 = msg_type::BUDDY;
const NAME_LEN: usize = 17;

/// What the client asks. `{"op": "add", "name": "Bob"}`.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum FriendRequest {
    Download,
    Add { name: String },
    Answer { asker_index: u16, asker_serial: u32, accept: bool },
    Remove { serial: u32 },
}

pub fn request(data: &Value) -> Option<WireMessage> {
    Some(match FriendRequest::deserialize(data).ok()? {
        FriendRequest::Download => build_buddy_download_request(),
        // 65535: by name, not by net index.
        FriendRequest::Add { name } => build_buddy_add_request(u16::MAX, 0, &name),
        FriendRequest::Answer { asker_index, asker_serial, accept } => {
            build_buddy_add_answer_request(asker_index, asker_serial, accept)
        }
        FriendRequest::Remove { serial } => build_buddy_del_request(serial),
    })
}

pub fn event(sub_type: u8, payload: &[u8]) -> Option<Value> {
    serde_json::to_value(decode_friend(sub_type, payload)?).ok()
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Friend {
    pub serial: u32,
    pub name: String,
    pub online: bool,
    /// -1 when offline.
    pub map_index: i16,
    /// The map's region, 255 outside every region.
    pub region: u8,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum FriendEvent {
    /// `[31, 4]`
    List { friends: Vec<Friend> },
    /// `[31, 1]`: a friend entered the world.
    Online { serial: u32, map_index: u8, region: u8 },
    /// `[31, 5]`
    Place { serial: u32, map_index: u8, region: u8 },
    /// `[31, 2]`
    Offline { serial: u32 },
    /// `[31, 11]`
    Asked { asker_index: u16, serial: u32, name: String },
    /// `[31, 10]`: the own request was refused.
    Refused { code: u8, name: String },
    /// `[31, 13]`, sent to both sides: `serial` and `name` are the other person's.
    Answered { code: u8, accepted: bool, asker_serial: u32, serial: u32, name: String },
    /// `[31, 16]`
    Removed { code: u8, serial: u32 },
    /// `[31, 17]`
    Renamed { serial: u32, name: String },
}

struct Reader<'a>(&'a [u8], usize);

impl Reader<'_> {
    fn bytes(&mut self, n: usize) -> Option<&[u8]> {
        let v = self.0.get(self.1..self.1 + n)?;
        self.1 += n;
        Some(v)
    }
    fn u8(&mut self) -> Option<u8> {
        Some(self.bytes(1)?[0])
    }
    fn u16(&mut self) -> Option<u16> {
        Some(u16::from_le_bytes(self.bytes(2)?.try_into().ok()?))
    }
    fn u32(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.bytes(4)?.try_into().ok()?))
    }
    fn text(&mut self, n: usize) -> Option<String> {
        let b = self.bytes(n)?;
        let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
        Some(String::from_utf8_lossy(&b[..end]).into_owned())
    }
}

/// A count, then per friend: name length, name, serial, online, and for one who is online map and region.
fn list(r: &mut Reader) -> Option<Vec<Friend>> {
    r.u16()?; // size of what follows
    let count = r.u8()?;
    let mut friends = Vec::with_capacity(usize::from(count));
    for _ in 0..count {
        let len = usize::from(r.u8()?);
        let name = r.text(len)?;
        let serial = r.u32()?;
        let online = r.u8()? != 0;
        let (map_index, region) = if online { (i16::from(r.u8()?), r.u8()?) } else { (-1, 255) };
        friends.push(Friend { serial, name, online, map_index, region });
    }
    Some(friends)
}

/// `None` for a sub type that is not known or a payload that is too short.
pub fn decode_friend(sub_type: u8, payload: &[u8]) -> Option<FriendEvent> {
    let mut r = Reader(payload, 0);
    Some(match sub_type {
        1 => FriendEvent::Online { serial: r.u32()?, map_index: r.u8()?, region: r.u8()? },
        2 => FriendEvent::Offline { serial: r.u32()? },
        4 => FriendEvent::List { friends: list(&mut r)? },
        5 => FriendEvent::Place { serial: r.u32()?, map_index: r.u8()?, region: r.u8()? },
        10 => FriendEvent::Refused { code: r.u8()?, name: r.text(NAME_LEN)? },
        11 => FriendEvent::Asked { asker_index: r.u16()?, serial: r.u32()?, name: r.text(NAME_LEN)? },
        13 => {
            let code = r.u8()?;
            let accepted = r.u8()? != 0;
            let asker_serial = r.u32()?;
            r.u16()?; // net index of the other
            let serial = r.u32()?;
            FriendEvent::Answered { code, accepted, asker_serial, serial, name: r.text(NAME_LEN)? }
        }
        16 => FriendEvent::Removed { code: r.u8()?, serial: r.u32()? },
        17 => FriendEvent::Renamed { serial: r.u32()?, name: r.text(NAME_LEN)? },
        _ => return None,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn list_has_place_only_for_online_friends() {
        let mut data = vec![2, 3, b'A', b'n', b'n', 7, 0, 0, 0, 0, 3, b'B', b'o', b'b', 9, 0, 0, 0, 1, 4, 255];
        let mut payload = (data.len() as u16).to_le_bytes().to_vec();
        payload.append(&mut data);
        let Some(FriendEvent::List { friends }) = decode_friend(4, &payload) else { panic!("list") };
        assert_eq!(friends[0], Friend { serial: 7, name: "Ann".into(), online: false, map_index: -1, region: 255 });
        assert_eq!(friends[1], Friend { serial: 9, name: "Bob".into(), online: true, map_index: 4, region: 255 });
        assert_eq!(decode_friend(4, &payload[..8]), None);
    }

    #[test]
    fn requests_and_events_round_trip() {
        use serde_json::json;
        for request in [
            FriendRequest::Download,
            FriendRequest::Add { name: "Bob".into() },
            FriendRequest::Answer { asker_index: 2, asker_serial: 12, accept: true },
            FriendRequest::Remove { serial: 12 },
        ] {
            let data = serde_json::to_value(&request).unwrap();
            assert_eq!(FriendRequest::deserialize(&data).unwrap(), request);
            assert_eq!(super::request(&data).unwrap().msg_type, MSG_TYPE);
        }
        assert_eq!(super::request(&json!({"op": "add", "name": "Bob"})).unwrap().sub_type, 8);
        assert!(super::request(&json!({"op": "remove", "serial": -1})).is_none());
        assert!(super::request(&json!({"op": "nothing"})).is_none());
        let value = event(2, &7u32.to_le_bytes()).unwrap();
        assert_eq!(value, json!({"Offline": {"serial": 7}}));
        assert_eq!(serde_json::from_value::<FriendEvent>(value).unwrap(), FriendEvent::Offline { serial: 7 });
    }

    #[test]
    fn answer_names_the_other_person() {
        let mut p = vec![0, 1, 5, 0, 0, 0, 2, 0, 6, 0, 0, 0];
        p.extend_from_slice(b"Cy");
        p.resize(29, 0);
        assert_eq!(
            decode_friend(13, &p),
            Some(FriendEvent::Answered { code: 0, accepted: true, asker_serial: 5, serial: 6, name: "Cy".into() })
        );
    }
}
