//! Request bytes against the layouts in SynaptixZoneServer/docs/contract (PACKETS.md, guide section 6).
use synaptix_protocol::frame::{calc_code_key, WireMessage};
use synaptix_protocol::packets::*;

fn check(msg: WireMessage, id: (u8, u8), payload: &[u8]) {
    assert_eq!((msg.msg_type, msg.sub_type), id);
    assert_eq!(msg.payload.as_slice(), payload, "[{}, {}]", id.0, id.1);
}

#[test]
fn item_class_and_gesture_requests() {
    check(
        build_combine_item_request(0x0102, 0xFFFF, &[(0, 0x0304, 2)]),
        (7, 28),
        &[0x02, 0x01, 0xFF, 0xFF, 1, 0, 0x04, 0x03, 2],
    );
    check(build_select_class_request(0x0201, 7), (11, 6), &[0x01, 0x02, 7]);
    check(build_init_class_request(0), (11, 24), &[0]);
    check(build_gesture_request(3), (13, 22), &[3]);
    check(build_quest_select_waited_request(2), (24, 3), &[2]);
}

#[test]
fn direct_trade_requests() {
    check(build_dtrade_add_request(4, 0, 0x0A0B0C0D, 5), (18, 13), &[0, 0x0D, 0x0C, 0x0B, 0x0A, 4, 5]);
    let keys = [11, 22, 33, 44];
    let expected: Vec<u8> = calc_code_key(&keys).iter().flat_map(|w| w.to_le_bytes()).collect();
    check(build_dtrade_ok_request(&keys), (18, 22), &expected);
}

#[test]
fn long_texts_keep_up_to_1279_bytes() {
    let text = "a".repeat(2000);
    let vote = build_propose_vote_request(1, &text);
    assert_eq!(vote.payload.len(), 3 + 1279);
    assert_eq!(&vote.payload[1..3], &1279u16.to_le_bytes());
    let punish = build_patriarch_punishment_request(1, "Bob", &text);
    assert_eq!(punish.payload.len(), 20 + 1279);
}

#[test]
fn guild_requests() {
    check(build_guild_download_request(), (27, 5), &[0]);
    check(build_guild_leave_request(), (27, 16), &[0]);
    check(build_guild_join_accept_request(0x01020304, true), (27, 13), &[1, 4, 3, 2, 1]);
    check(build_guild_battle_join_request(), (27, 56), &[]);
    check(
        build_guild_battle_suggest_request(2, 20, 1, 0),
        (27, 123),
        &[0, 2, 0, 0, 0, 20, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0],
    );
    check(build_guild_battle_goal_request(3), (27, 73), &[3, 0, 0, 0]);
}

#[test]
fn auction_requests() {
    let q = AuctionQuery { store_index: 1, division: 2, class: 3, sub_class: 4, sort_type: 5 };
    check(build_atrade_clear_item_request(1, 0x0203, 9), (30, 11), &[1, 0x03, 0x02, 9, 0, 0, 0]);
    check(
        build_atrade_search_list_request(&q, 7, 2),
        (30, 32),
        &[1, 2, 3, 4, 5, 7, 0, 0, 0, 2, 0, 0, 0, 0],
    );
    let buy = build_atrade_buy_item_request(&q, 7, &[(1, 50_000)]);
    assert_eq!(buy.payload.len(), 93);
    assert_eq!(&buy.payload[..17], &[2, 3, 4, 7, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0x50, 0xC3, 0, 0]);
    assert!(buy.payload[17..].iter().all(|&b| b == 0));
}

#[test]
fn mail_lobby_recall_and_keepalive() {
    let mail = build_post_send_request("Bob", "Hi", "Text", 0x0102, 3, 0x0A0B0C0D);
    assert_eq!(mail.payload.len(), 247);
    assert_eq!(&mail.payload[239..], &[0, 0x02, 0x01, 3, 0x0D, 0x0C, 0x0B, 0x0A]);
    check(build_move_lobby_request(), (1, 6), &[0]);
    check(build_decide_recall_request(5, true), (17, 34), &[5, 0, 0]);
    check(build_decide_recall_request(5, false), (17, 34), &[5, 0, 1]);
    check(WireMessage::heartbeat(), (101, 1), &[0]);
}
