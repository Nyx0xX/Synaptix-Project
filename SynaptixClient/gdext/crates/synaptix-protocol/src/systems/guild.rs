//! Guild System `[27, *]` (server: `zs-sim/src/guild.rs`, `zs-protocol/src/guild_wire.rs`).
//!
//! Covers founding, race guild list, join apply/accept, leave, master manage orders (expel,
//! payout, emblem, committee), member roster/online state, guild bank money IO, and votes.

use crate::frame::WireMessage;
use crate::items::ItemBook;
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "guild";
pub const MSG_TYPE: u8 = msg_type::GUILD;
pub const GUILD_NAME_LEN: usize = 17;
pub const GUILD_COMMENT_LEN: usize = 64;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum GuildRequest {
    Establish { name: String },
    List { page: u8 },
    Apply { name: String },
    CancelApply,
    AcceptApplier { accept: bool, applier_serial: u32 },
    Leave,
    QueryInfo { guild_serial: u32 },
    PushMoney { gold: u32, dalant: u32 },
    /// `[27, 123]` master orders: 1=expel, 2=payout(member, dalant, gold), 3=emblem(0, back, mark), 4=committee(member, appoint).
    Manage {
        kind: u8,
        dst: u32,
        #[serde(default)]
        obj1: u32,
        #[serde(default)]
        obj2: u32,
        #[serde(default)]
        obj3: u32,
    },
    OfferVote {
        matter_type: u8,
        dst: u32,
        #[serde(default)]
        obj: [u32; 3],
        #[serde(default)]
        comment: String,
    },
    CancelVote { syn_key: u32 },
    Vote { syn_key: u32, code: u8 },
    HonorList { ui: u8 },
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GuildMember {
    pub name: String,
    pub serial: u32,
    pub level: u8,
    pub pvp_point: u32,
    pub class: u8,
    pub rank: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GuildApplier {
    pub serial: u32,
    pub name: String,
    pub level: u8,
    pub pvp_point: u32,
    pub apply_time: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GuildListEntry {
    pub grade: u8,
    pub name: String,
    pub master_name: String,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum GuildEvent {
    ActionResult {
        sub: u8,
        code: u8,
    },
    Download {
        down_type: u8,
        guild_serial: u32,
        grade: u8,
        emblem_back: u32,
        emblem_mark: u32,
        dalant: f64,
        gold: f64,
        room_type: u8,
        room_rest_time: i32,
        cur_tax: u8,
        tot_win: u32,
        tot_draw: u32,
        tot_lose: u32,
        can_elect_master: bool,
        name: String,
        members: Vec<GuildMember>,
    },
    Appliers {
        appliers: Vec<GuildApplier>,
    },
    ApplierAdded {
        applier: GuildApplier,
    },
    ApplierRemoved {
        serial: u32,
        del_code: u8,
    },
    ApplyResult {
        ret: u8,
        remaining_time: u32,
        guild_serial: u32,
        guild_name: String,
    },
    MemberJoined {
        accepter_serial: u32,
        member: GuildMember,
    },
    MemberLeft {
        is_self: bool,
        punished: bool,
        serial: u32,
    },
    MemberLogin {
        serial: u32,
        map_code: u16,
        region_index: u8,
    },
    MemberLogoff {
        serial: u32,
    },
    PushMoneyResult {
        ret: u8,
        left_dalant: u32,
        left_gold: u32,
    },
    MoneyIo {
        actor_serial: u32,
        kind: u8,
        is_deposit: bool,
        io_dalant: f64,
        io_gold: f64,
        total_dalant: f64,
        total_gold: f64,
    },
    GuildList {
        page: u8,
        max_page: u8,
        guilds: Vec<GuildListEntry>,
    },
    InfoUpdated {
        guild_serial: u32,
        grade: u8,
        emblem_back: u32,
        emblem_mark: u32,
        tot_win: u32,
        tot_draw: u32,
        tot_lose: u32,
    },
    VoteResult {
        syn_key: u32,
        ret: u8,
    },
}

#[derive(Debug, Default)]
pub struct Guild;

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn i32_at(p: &[u8], o: usize) -> i32 {
    i32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn f64_at(p: &[u8], o: usize) -> f64 {
    f64::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3], p[o + 4], p[o + 5], p[o + 6], p[o + 7]])
}
fn encode_cstr<const N: usize>(s: &str) -> [u8; N] {
    let mut out = [0u8; N];
    let b = s.as_bytes();
    let n = b.len().min(N.saturating_sub(1));
    out[..n].copy_from_slice(&b[..n]);
    out
}
fn decode_cstr(b: &[u8]) -> String {
    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    String::from_utf8_lossy(&b[..end]).into_owned()
}
fn read_short_name(p: &[u8], at: &mut usize) -> Option<String> {
    let len = usize::from(*p.get(*at)?);
    *at += 1;
    let slice = p.get(*at..*at + len)?;
    *at += len;
    Some(String::from_utf8_lossy(slice).into_owned())
}

impl Guild {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = GuildRequest::deserialize(data).ok()?;
        match req {
            GuildRequest::Establish { name } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 1,
                payload: encode_cstr::<GUILD_NAME_LEN>(&name).to_vec(),
            }),
            GuildRequest::List { page } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 115,
                payload: vec![page],
            }),
            GuildRequest::Apply { name } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 6,
                payload: encode_cstr::<GUILD_NAME_LEN>(&name).to_vec(),
            }),
            GuildRequest::CancelApply => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 10,
                payload: Vec::new(),
            }),
            GuildRequest::AcceptApplier {
                accept,
                applier_serial,
            } => {
                let mut p = Vec::with_capacity(5);
                p.push(u8::from(accept));
                p.extend_from_slice(&applier_serial.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 13,
                    payload: p,
                })
            }
            GuildRequest::Leave => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 16,
                payload: Vec::new(),
            }),
            GuildRequest::QueryInfo { guild_serial } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 33,
                payload: guild_serial.to_le_bytes().to_vec(),
            }),
            GuildRequest::PushMoney { gold, dalant } => {
                // [27, 35]: gold FIRST, then dalant!
                let mut p = Vec::with_capacity(8);
                p.extend_from_slice(&gold.to_le_bytes());
                p.extend_from_slice(&dalant.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 35,
                    payload: p,
                })
            }
            GuildRequest::Manage {
                kind,
                dst,
                obj1,
                obj2,
                obj3,
            } => {
                let mut p = Vec::with_capacity(17);
                p.push(kind);
                p.extend_from_slice(&dst.to_le_bytes());
                p.extend_from_slice(&obj1.to_le_bytes());
                p.extend_from_slice(&obj2.to_le_bytes());
                p.extend_from_slice(&obj3.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 123,
                    payload: p,
                })
            }
            GuildRequest::OfferVote {
                matter_type,
                dst,
                obj,
                comment,
            } => {
                let mut p = Vec::with_capacity(83);
                p.push(matter_type);
                p.extend_from_slice(&dst.to_le_bytes());
                for v in obj {
                    p.extend_from_slice(&v.to_le_bytes());
                }
                let clen = comment.len().min(GUILD_COMMENT_LEN) as u8;
                p.push(clen);
                p.extend_from_slice(&encode_cstr::<65>(&comment));
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 19,
                    payload: p,
                })
            }
            GuildRequest::CancelVote { syn_key } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 21,
                payload: syn_key.to_le_bytes().to_vec(),
            }),
            GuildRequest::Vote { syn_key, code } => {
                let mut p = Vec::with_capacity(5);
                p.extend_from_slice(&syn_key.to_le_bytes());
                p.push(code);
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 25,
                    payload: p,
                })
            }
            GuildRequest::HonorList { ui } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 111,
                payload: vec![ui],
            }),
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], _items: &mut ItemBook) -> (Vec<GuildEvent>, bool) {
        match sub {
            // Single-byte result packets: establish(2), cancel_apply(11), leave(17), vote(20/22), manage(124)
            2 | 11 | 12 | 17 | 20 | 22 | 124 if !p.is_empty() => {
                (vec![GuildEvent::ActionResult { sub, code: p[0] }], false)
            }
            // [27, 3] _guild_member_download_zocl (head 50B + u16 data_size + data)
            3 if p.len() >= 52 => {
                let down_type = p[0];
                let guild_serial = u32_at(p, 1);
                let grade = p[5];
                let emblem_back = u32_at(p, 6);
                let emblem_mark = u32_at(p, 10);
                let dalant = f64_at(p, 14);
                let gold = f64_at(p, 22);
                let room_type = p[30];
                let room_rest_time = i32_at(p, 31);
                let cur_tax = p[35];
                let tot_win = u32_at(p, 36);
                let tot_draw = u32_at(p, 40);
                let tot_lose = u32_at(p, 44);
                let can_elect_master = p[48] != 0;
                let data_size = usize::from(u16_at(p, 49));
                let data_end = (51 + data_size).min(p.len());
                let data = &p[51..data_end];
                let mut at = 0usize;
                let name = read_short_name(data, &mut at).unwrap_or_default();
                let count = usize::from(data.get(at).copied().unwrap_or(0));
                at += 1;
                let mut members = Vec::with_capacity(count);
                for _ in 0..count {
                    let Some(mname) = read_short_name(data, &mut at) else {
                        break;
                    };
                    if at + 11 > data.len() {
                        break;
                    }
                    members.push(GuildMember {
                        name: mname,
                        serial: u32_at(data, at),
                        level: data[at + 4],
                        pvp_point: u32_at(data, at + 5),
                        class: data[at + 9],
                        rank: data[at + 10],
                    });
                    at += 11;
                }
                (
                    vec![GuildEvent::Download {
                        down_type,
                        guild_serial,
                        grade,
                        emblem_back,
                        emblem_mark,
                        dalant,
                        gold,
                        room_type,
                        room_rest_time,
                        cur_tax,
                        tot_win,
                        tot_draw,
                        tot_lose,
                        can_elect_master,
                        name,
                        members,
                    }],
                    false,
                )
            }
            // [27, 4] guild_applier_download (u16 data_size + count + entries)
            4 if p.len() >= 3 => {
                let data_size = usize::from(u16_at(p, 0));
                let data_end = (2 + data_size).min(p.len());
                let data = &p[2..data_end];
                let count = usize::from(data.first().copied().unwrap_or(0));
                let mut at = 1usize;
                let mut appliers = Vec::with_capacity(count);
                for _ in 0..count {
                    let Some(name) = read_short_name(data, &mut at) else {
                        break;
                    };
                    if at + 13 > data.len() {
                        break;
                    }
                    appliers.push(GuildApplier {
                        name,
                        serial: u32_at(data, at),
                        level: data[at + 4],
                        pvp_point: u32_at(data, at + 5),
                        apply_time: u32_at(data, at + 9),
                    });
                    at += 13;
                }
                (vec![GuildEvent::Appliers { appliers }], false)
            }
            // [27, 7] _guild_join_apply_result_zocl (26B)
            7 if p.len() >= 26 => (
                vec![GuildEvent::ApplyResult {
                    ret: p[0],
                    remaining_time: u32_at(p, 1),
                    guild_serial: u32_at(p, 5),
                    guild_name: decode_cstr(&p[9..26]),
                }],
                false,
            ),
            // [27, 8] _guild_add_join_applier_inform_zocl (30B)
            8 if p.len() >= 30 => (
                vec![GuildEvent::ApplierAdded {
                    applier: GuildApplier {
                        serial: u32_at(p, 0),
                        name: decode_cstr(&p[4..21]),
                        level: p[21],
                        pvp_point: u32_at(p, 22),
                        apply_time: u32_at(p, 26),
                    },
                }],
                false,
            ),
            // [27, 9] _guild_del_join_applier_inform_zocl (5B)
            9 if p.len() >= 5 => (
                vec![GuildEvent::ApplierRemoved {
                    serial: u32_at(p, 0),
                    del_code: p[4],
                }],
                false,
            ),
            // [27, 15] _guild_join_accept_inform_zocl (32B)
            15 if p.len() >= 32 => (
                vec![GuildEvent::MemberJoined {
                    accepter_serial: u32_at(p, 0),
                    member: GuildMember {
                        serial: u32_at(p, 4),
                        name: decode_cstr(&p[8..25]),
                        class: p[25],
                        level: p[26],
                        pvp_point: u32_at(p, 27),
                        rank: p[31],
                    },
                }],
                false,
            ),
            // [27, 18] _guild_leave_inform_zocl (6B)
            18 if p.len() >= 6 => (
                vec![GuildEvent::MemberLeft {
                    is_self: p[0] != 0,
                    punished: p[1] != 0,
                    serial: u32_at(p, 2),
                }],
                false,
            ),
            // [27, 26] _guild_vote_result_zocl (5B)
            26 if p.len() >= 5 => (
                vec![GuildEvent::VoteResult {
                    syn_key: u32_at(p, 0),
                    ret: p[4],
                }],
                false,
            ),
            // [27, 36] _guild_push_money_result_zocl (9B)
            36 if p.len() >= 9 => (
                vec![GuildEvent::PushMoneyResult {
                    ret: p[0],
                    left_dalant: u32_at(p, 1),
                    left_gold: u32_at(p, 5),
                }],
                false,
            ),
            // [27, 37] _guild_io_money_inform_zocl (42B)
            37 if p.len() >= 38 => (
                vec![GuildEvent::MoneyIo {
                    actor_serial: u32_at(p, 0),
                    kind: p[4],
                    is_deposit: p[5] != 0,
                    io_dalant: f64_at(p, 6),
                    io_gold: f64_at(p, 14),
                    total_dalant: f64_at(p, 22),
                    total_gold: f64_at(p, 30),
                }],
                false,
            ),
            // [27, 40] _guild_info_update_inform_zocl (25B)
            40 if p.len() >= 25 => (
                vec![GuildEvent::InfoUpdated {
                    guild_serial: u32_at(p, 0),
                    grade: p[4],
                    emblem_back: u32_at(p, 5),
                    emblem_mark: u32_at(p, 9),
                    tot_win: u32_at(p, 13),
                    tot_draw: u32_at(p, 17),
                    tot_lose: u32_at(p, 21),
                }],
                false,
            ),
            // [27, 44] _guild_member_login_inform_zocl (7B)
            44 if p.len() >= 7 => (
                vec![GuildEvent::MemberLogin {
                    serial: u32_at(p, 0),
                    map_code: u16_at(p, 4),
                    region_index: p[6],
                }],
                false,
            ),
            // [27, 45] _guild_member_logoff_inform_zocl (4B)
            45 if p.len() >= 4 => (vec![GuildEvent::MemberLogoff { serial: u32_at(p, 0) }], false),
            // [27, 116] _guild_list_result_zocl (3 + 35N B)
            116 if p.len() >= 3 => {
                let page = p[0];
                let max_page = p[1];
                let count = usize::from(p[2]);
                let mut guilds = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 3 + i * 35;
                    if o + 35 > p.len() {
                        break;
                    }
                    guilds.push(GuildListEntry {
                        grade: p[o],
                        name: decode_cstr(&p[o + 1..o + 18]),
                        master_name: decode_cstr(&p[o + 18..o + 35]),
                    });
                }
                (vec![GuildEvent::GuildList { page, max_page, guilds }], false)
            }
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn guild_requests_and_downloads_match_wire_spec() {
        let mut g = Guild;
        let mut items = ItemBook::default();

        let est = g.request(&json!({"op": "establish", "name": "Synaptix"}), &items).unwrap();
        assert_eq!((est.msg_type, est.sub_type, est.payload.len()), (27, 1, 17));
        assert_eq!(&est.payload[0..9], b"Synaptix\0");

        let push = g.request(&json!({"op": "push_money", "gold": 5, "dalant": 1000}), &items).unwrap();
        assert_eq!((push.msg_type, push.sub_type, push.payload.len()), (27, 35, 8));
        assert_eq!(u32_at(&push.payload, 0), 5); // gold first!
        assert_eq!(u32_at(&push.payload, 4), 1000);

        let mng = g.request(&json!({"op": "manage", "kind": 1, "dst": 99}), &items).unwrap();
        assert_eq!((mng.msg_type, mng.sub_type, mng.payload.len()), (27, 123, 17));
        assert_eq!(mng.payload[0], 1);
        assert_eq!(u32_at(&mng.payload, 1), 99);

        // [27, 116] guild list page
        let mut gl = vec![0u8; 3 + 35];
        gl[0] = 0;
        gl[1] = 1;
        gl[2] = 1;
        gl[3] = 2; // grade
        gl[4..12].copy_from_slice(b"Synaptix");
        gl[21..28].copy_from_slice(b"Testone");
        let (evs, _) = g.event(116, &gl, &mut items);
        match &evs[0] {
            GuildEvent::GuildList { guilds, .. } => {
                assert_eq!(guilds.len(), 1);
                assert_eq!(guilds[0].name, "Synaptix");
                assert_eq!(guilds[0].master_name, "Testone");
            }
            other => panic!("unexpected: {other:?}"),
        }
    }
}
