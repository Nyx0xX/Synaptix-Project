//! Milestone 9 (`M9`) Post / Mail System (`CPostData` @ `0x14028B780`, `CPlayer::pc_Post*` @
//! `0x14008E260..0x14008EA30`, Major `58`).
//!
//! Each character owns a box of 50 fixed places. The client knows a mail only by its place
//! (`0..=49`), never by a global serial. Mail carries one item and gold; there is no Dalant
//! in the 4.15 mail packets.
//!
//! Differences from native, both on purpose:
//! - Receiver faults (`9`, `10`, `13`) are answered at once in `[58, 2]` and nothing is taken.
//!   Native takes the item and gold first, then sends the mail back with `[58, 13]`.
//! - The receiver must be online, because the simulation has no name lookup for offline
//!   characters. The mailbox lives in memory only and is lost when the server stops.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::HashMap;

use zs_protocol::economy_social_wire::{
    _post_content_zocl, _post_delete_zocl, _post_delivery_zocl, _post_item_gold_zocl,
    _post_item_part, _post_request_clzo, _post_return_confirm_zocl, _post_send_reply_zocl,
    _post_serial_request_clzo,
};
use zs_protocol::item_wire::_reward_add_item_zocl;
use zs_protocol::MAX_PLAYER;
use zs_data::m4_tables::IsOverLapItem;

use crate::inventory::{INVALID_ITEM_SERIAL, STORAGE_POS_INVEN, _STORAGE_LIST_db_con};
use crate::store_and_trunk::{MAX_DALANT, MAX_GOLD};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Places in one mailbox (`CPostStorage::m_PostData[50]`).
pub const MAX_POST_STORAGE: usize = 50;
/// Gold fee of one mail (`CPostSystemManager::CheckRegister`, `.exe.c:345015`).
pub const POST_SEND_FEE_GOLD: u32 = 5;

const STATE_NEW: u8 = 0;
const STATE_READ: u8 = 1;
const STATE_DELIVERED: u8 = 2;

const ERR_NOT_EXCHANGEABLE: u8 = 2;
const ERR_ITEM: u8 = 3;
const ERR_GOLD: u8 = 4;
const ERR_AMOUNT: u8 = 5;
const ERR_LOCKED: u8 = 6;
const ERR_FAIL: u8 = 8;
const ERR_NO_RECEIVER: u8 = 9;
const ERR_BOX_FULL: u8 = 10;
const ERR_NO_MAIL: u8 = 11;
const ERR_NOTHING_ATTACHED: u8 = 12;
const ERR_RACE: u8 = 13;
const ERR_BAG_FULL: u8 = 14;
const ERR_MAX_GOLD: u8 = 15;

/// `[11, 9]` reason for an item taken from a mail.
const REWARD_REASON_POST: u8 = 5;

/// Native: `class CPostData` (`0x14028B780`).
#[derive(Debug, Clone)]
pub struct CPostData {
    /// Order of the mail in the box; closes up when an earlier mail is deleted.
    pub m_nNumber: u8,
    pub m_dwSenderSerial: u32,
    pub m_wszSendName: String,
    pub m_wszTitle: String,
    pub m_wszContent: String,
    pub m_Item: Option<_STORAGE_LIST_db_con>,
    pub m_dwGold: u32,
    /// `0` = new, `1` = read, `2` = delivered but not read.
    pub m_byState: u8,
}

/// Native: `class CPostStorage`: the mailbox of one character.
#[derive(Debug, Clone)]
pub struct CPostStorage {
    pub m_PostData: Vec<Option<CPostData>>,
}

impl Default for CPostStorage {
    fn default() -> Self {
        Self {
            m_PostData: vec![None; MAX_POST_STORAGE],
        }
    }
}

impl CPostStorage {
    pub fn GetSize(&self) -> usize {
        self.m_PostData.iter().flatten().count()
    }

    /// Native: `CPostStorage::AddNewPost` (`.exe.c:343883`). `None` when the box is full.
    pub fn AddNewPost(&mut self, mut post: CPostData) -> Option<usize> {
        let size = self.GetSize();
        let place = self.m_PostData.iter().position(Option::is_none)?;
        post.m_nNumber = size as u8;
        self.m_PostData[place] = Some(post);
        Some(place)
    }

    pub fn GetPostDataFromInx(&mut self, dwIndex: u32) -> Option<&mut CPostData> {
        self.m_PostData
            .get_mut(usize::try_from(dwIndex).ok()?)?
            .as_mut()
    }

    /// Native: `CPostStorage::DelPostData` then `CPlayer::SortPost` (`.exe.c:97408`).
    pub fn DelPostData(&mut self, dwIndex: u32) -> Option<CPostData> {
        let gone = self
            .m_PostData
            .get_mut(usize::try_from(dwIndex).ok()?)?
            .take()?;
        for post in self.m_PostData.iter_mut().flatten() {
            if post.m_nNumber > gone.m_nNumber {
                post.m_nNumber -= 1;
            }
        }
        Some(gone)
    }
}

#[derive(Debug, Clone, Default)]
pub struct CPostSystem {
    /// Mailboxes by avatar serial.
    pub m_Storage: HashMap<u32, CPostStorage>,
    /// Dalant owed to an offline avatar (auction sales), paid at the next login.
    pub m_PendingDalant: HashMap<u32, u64>,
}

impl CPostSystem {
    pub fn new() -> Self {
        Self::default()
    }
}

fn delivery_packet(place: usize, post: &CPostData, byState: u8) -> _post_delivery_zocl {
    _post_delivery_zocl {
        byIndex: post.m_nNumber,
        dwPostSerial: place as u32,
        wszSendName: post.m_wszSendName.clone(),
        wszTitle: post.m_wszTitle.clone(),
        bItem: post.m_Item.is_some(),
        bGold: post.m_dwGold != 0,
        byState,
    }
}

impl CMainThread {
    fn push_frame(
        gate_out: &mut Vec<ClientGateCommand>,
        slot: u16,
        frame: zs_protocol::frame::RfFrame,
    ) {
        gate_out.push(Self::frame_for_slot(slot, frame));
    }

    /// Puts a mail in the box of `receiver_serial` and shows it when the receiver is online and
    /// has already asked for the list. `false` when the box is full.
    fn deliver_post(
        &mut self,
        receiver_serial: u32,
        mut post: CPostData,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let online = self
            .players
            .iter()
            .position(|p| p.m_bLoad && p.m_dwAvatorSerial == receiver_serial && p.m_bPostLoad);
        post.m_byState = if online.is_some() {
            STATE_DELIVERED
        } else {
            STATE_NEW
        };
        let storage = self.m_PostMgr.m_Storage.entry(receiver_serial).or_default();
        let Some(place) = storage.AddNewPost(post) else {
            return false;
        };
        if let (Some(idx), Some(post)) = (online, storage.m_PostData[place].as_ref()) {
            Self::push_frame(
                gate_out,
                idx as u16,
                delivery_packet(place, post, STATE_NEW).encode(),
            );
        }
        true
    }

    /// Credits an auction sale to a seller who is offline. The Dalant waits for the next login;
    /// the mail only tells the seller about it, since a 4.15 mail cannot carry Dalant.
    pub fn credit_offline_seller(
        &mut self,
        seller_serial: u32,
        dalant: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let owed = self
            .m_PostMgr
            .m_PendingDalant
            .entry(seller_serial)
            .or_insert(0);
        *owed = owed.saturating_add(u64::from(dalant));
        self.deliver_post(
            seller_serial,
            CPostData {
                m_nNumber: 0,
                m_dwSenderSerial: 0,
                m_wszSendName: "System".to_string(),
                m_wszTitle: "Auction Sold".to_string(),
                m_wszContent: format!("Your item was sold. You received {dalant} Dalant."),
                m_Item: None,
                m_dwGold: 0,
                m_byState: STATE_NEW,
            },
            gate_out,
        );
    }

    /// Pays Dalant owed from auction sales. Called right after `CPlayer::Load`, before the
    /// character data goes to the client, so no money packet is needed.
    pub fn pay_pending_dalant(&mut self, slot: u16) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let Some(owed) = self
            .m_PostMgr
            .m_PendingDalant
            .get_mut(&player.m_dwAvatorSerial)
        else {
            return;
        };
        let room = u64::from(MAX_DALANT.saturating_sub(player.m_dwDalant));
        let paid = room.min(*owed);
        player.m_dwDalant += paid as u32;
        *owed -= paid;
        if *owed == 0 {
            self.m_PostMgr
                .m_PendingDalant
                .remove(&player.m_dwAvatorSerial);
        }
    }

    /// Native: `CPostSystemManager::CheckRegister` (`.exe.c:344999`), returns the bag place of
    /// the attached item.
    fn check_post_register(
        &self,
        player: &CPlayer,
        req: &_post_request_clzo,
    ) -> Result<Option<usize>, u8> {
        let cost = u64::from(req.dwGold) + u64::from(POST_SEND_FEE_GOLD);
        if cost > u64::from(MAX_GOLD) || cost > u64::from(player.m_dwGold) {
            return Err(ERR_GOLD);
        }
        if req.byStorageCode != STORAGE_POS_INVEN {
            return Err(ERR_ITEM);
        }
        if req.wItemSerial == INVALID_ITEM_SERIAL {
            return Ok(None);
        }
        let place = player
            .m_dbInven
            .find_by_serial(req.wItemSerial)
            .ok_or(ERR_ITEM)?;
        let item = &player.m_dbInven.m_pStorageList[place];
        if item.m_byTableCode == 19 || item.m_bLock || item.m_byCsMethod != 0 {
            return Err(ERR_LOCKED);
        }
        if self
            .data_tables
            .as_deref()
            .is_some_and(|t| !t.IsExchangeItem(item.m_byTableCode, item.m_wItemIndex))
        {
            return Err(ERR_NOT_EXCHANGEABLE);
        }
        // Native lets an amount of 0 through and mails an empty stack.
        if IsOverLapItem(item.m_byTableCode)
            && (req.byNum == 0 || u64::from(req.byNum) > item.m_dwDur)
        {
            return Err(ERR_AMOUNT);
        }
        Ok(Some(place))
    }

    fn post_send(
        &mut self,
        idx: usize,
        req: &_post_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let player = &self.players[idx];
        // Closed while the trade window is open: its item list is held by value.
        if !player.m_bMapIn || !player.m_bLive || player.m_DTrade.m_bTrading {
            return Err(ERR_FAIL);
        }
        let place = self.check_post_register(player, req)?;
        let receiver_name = req.wszRecvName.trim();
        if receiver_name.is_empty() || req.wszTitle.is_empty() {
            return Err(ERR_FAIL);
        }
        let receiver = self
            .players
            .iter()
            .find(|p| p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(receiver_name))
            .ok_or(ERR_NO_RECEIVER)?;
        if receiver.race_index() != player.race_index() {
            return Err(ERR_RACE);
        }
        let receiver_serial = receiver.m_dwAvatorSerial;
        if self
            .m_PostMgr
            .m_Storage
            .get(&receiver_serial)
            .is_some_and(|s| s.GetSize() >= MAX_POST_STORAGE)
        {
            return Err(ERR_BOX_FULL);
        }

        // Every check passed: take the item and the gold, then deliver.
        let player = &mut self.players[idx];
        let item = place.map(|place| {
            let slot = &mut player.m_dbInven.m_pStorageList[place];
            let mut item = slot.clone();
            if IsOverLapItem(item.m_byTableCode) {
                item.m_dwDur = u64::from(req.byNum);
                slot.m_dwDur -= item.m_dwDur;
                if slot.m_dwDur == 0 {
                    slot.clear_preserving_index();
                }
            } else {
                slot.clear_preserving_index();
            }
            item
        });
        player.m_dwGold -= req.dwGold + POST_SEND_FEE_GOLD;
        let post = CPostData {
            m_nNumber: 0,
            m_dwSenderSerial: player.m_dwAvatorSerial,
            m_wszSendName: player.m_wszAvatorName.clone(),
            m_wszTitle: req.wszTitle.clone(),
            // Native: an empty text is stored as one space.
            m_wszContent: if req.wszContent.is_empty() {
                " ".to_string()
            } else {
                req.wszContent.clone()
            },
            m_Item: item,
            m_dwGold: req.dwGold,
            m_byState: STATE_NEW,
        };
        self.deliver_post(receiver_serial, post, gate_out);
        Ok(())
    }

    /// Native: `CPostSystemManager::PostSendRequest` (`.exe.c:344792`, `[58, 1]` -> `[58, 2]`).
    pub fn pc_PostSendRequest(
        &mut self,
        slot: u16,
        req: &_post_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let err = self.post_send(idx, req, gate_out).err().unwrap_or(0);
        Self::push_frame(
            gate_out,
            slot,
            _post_send_reply_zocl {
                byErrCode: err,
                dwGold: self.players[idx].m_dwGold,
            }
            .encode(),
        );
    }

    /// Native: `CPlayer::pc_PostListRequest` (`.exe.c:97018`) and its result handler
    /// (`.exe.c:186800`): one `[58, 4]` for each mail. The client adds a row for each packet, so
    /// a second request in the same login is ignored.
    pub fn pc_PostListRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        if !player.m_bLoad || player.m_bPostLoad {
            return;
        }
        player.m_bPostLoad = true;
        let Some(storage) = self.m_PostMgr.m_Storage.get_mut(&player.m_dwAvatorSerial) else {
            return;
        };
        for (place, post) in storage.m_PostData.iter_mut().enumerate() {
            let Some(post) = post else { continue };
            Self::push_frame(
                gate_out,
                slot,
                delivery_packet(place, post, post.m_byState).encode(),
            );
            if post.m_byState == STATE_NEW {
                post.m_byState = STATE_DELIVERED;
            }
        }
    }

    fn post_of(&mut self, slot: u16, dwIndex: u32) -> Option<&mut CPostData> {
        let player = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad)?;
        self.m_PostMgr
            .m_Storage
            .get_mut(&player.m_dwAvatorSerial)?
            .GetPostDataFromInx(dwIndex)
    }

    /// Native: `CPlayer::pc_PostContentRequest` (`.exe.c:97038`, `[58, 5]` -> `[58, 6]`; a bad
    /// index is answered with `[58, 10]` code 11).
    pub fn pc_PostContentRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(post) = self.post_of(slot, req.dwPostSerial) else {
            Self::push_frame(
                gate_out,
                slot,
                _post_item_gold_zocl {
                    byErrCode: ERR_NO_MAIL,
                }
                .encode(),
            );
            return;
        };
        post.m_byState = STATE_READ;
        let frame = _post_content_zocl {
            byErrCode: 0,
            dwPostSerial: req.dwPostSerial,
            wszContent: post.m_wszContent.clone(),
            Item: post
                .m_Item
                .as_ref()
                .map_or(_post_item_part::NONE, |it| _post_item_part {
                    byTableCode: it.m_byTableCode,
                    wItemIndex: it.m_wItemIndex,
                    dwDur: it.m_dwDur,
                    dwLv: it.m_dwLv,
                }),
            dwGold: post.m_dwGold,
        }
        .encode();
        Self::push_frame(gate_out, slot, frame);
    }

    fn post_claim(
        &mut self,
        slot: u16,
        dwIndex: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        let idx = usize::from(slot);
        let post = self.post_of(slot, dwIndex).ok_or(ERR_NO_MAIL)?;
        let (has_item, gold) = (post.m_Item.is_some(), post.m_dwGold);
        let player = &self.players[idx];
        if has_item
            && player
                .m_dbInven
                .GetIndexEmptyCon(player.active_inven_capacity())
                .is_none()
        {
            return Err(ERR_BAG_FULL);
        }
        if u64::from(gold) + u64::from(player.m_dwGold) > u64::from(MAX_GOLD) {
            return Err(ERR_MAX_GOLD);
        }
        if !has_item && gold == 0 {
            return Err(ERR_NOTHING_ATTACHED);
        }
        let item = self.post_of(slot, dwIndex).and_then(|post| {
            post.m_dwGold = 0;
            post.m_Item.take()
        });
        let player = &mut self.players[idx];
        if let Some(mut item) = item {
            item.m_bLock = false;
            item.m_wSerial = player.GetNewItemSerial();
            let frame = _reward_add_item_zocl {
                byTableCode: item.m_byTableCode,
                wItemIndex: item.m_wItemIndex,
                dwDur: item.m_dwDur,
                dwLv: item.m_dwLv,
                wItemSerial: item.m_wSerial,
                byReason: REWARD_REASON_POST,
                byCsMethod: item.m_byCsMethod,
                dwT: item.m_dwT,
            }
            .encode();
            // The free place was checked above.
            player.Emb_AddInven(item);
            Self::push_frame(gate_out, slot, frame);
        }
        if gold != 0 {
            player.m_dwGold += gold;
            self.SendMsg_AlterMoneyInform(slot, 0, gate_out);
        }
        Ok(())
    }

    /// Native: `CPlayer::pc_PostItemGoldRequest` (`.exe.c:97092`, `[58, 9]` -> `[58, 10]`).
    pub fn pc_PostItemGoldRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let byErrCode = self
            .post_claim(slot, req.dwPostSerial, gate_out)
            .err()
            .unwrap_or(0);
        Self::push_frame(gate_out, slot, _post_item_gold_zocl { byErrCode }.encode());
    }

    /// Native: `CPlayer::pc_PostDeleteRequest` (`.exe.c:97199`, `[58, 11]` -> `[58, 12]`).
    /// Native deletes a mail that still holds an item or gold, and so do we.
    pub fn pc_PostDeleteRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return;
        };
        let avator_serial = player.m_dwAvatorSerial;
        let gone = self
            .m_PostMgr
            .m_Storage
            .get_mut(&avator_serial)
            .and_then(|s| s.DelPostData(req.dwPostSerial));
        if let Some(post) = &gone {
            if post.m_Item.is_some() || post.m_dwGold != 0 {
                tracing::info!(
                    avator_serial,
                    sender = post.m_dwSenderSerial,
                    gold = post.m_dwGold,
                    item = ?post.m_Item.as_ref().map(|i| (i.m_byTableCode, i.m_wItemIndex, i.m_dwDur)),
                    "mail deleted with its attachment"
                );
            }
        }
        Self::push_frame(
            gate_out,
            slot,
            _post_delete_zocl {
                dwPostSerial: req.dwPostSerial,
                byErrCode: if gone.is_some() { 0 } else { ERR_NO_MAIL },
            }
            .encode(),
        );
    }

    /// Native: `CPlayer::pc_PostReturnConfirmRequest` (`.exe.c:97237`, `[58, 14]` -> `[58, 15]`).
    /// This server never sends a mail back (see the module notes), so no serial is known.
    pub fn pc_PostReturnConfirmRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if req.dwPostSerial == 0 {
            return;
        }
        Self::push_frame(
            gate_out,
            slot,
            _post_return_confirm_zocl {
                byErrCode: ERR_NO_MAIL,
                dwPostSerial: req.dwPostSerial,
            }
            .encode(),
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    fn make_world() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, name, gold) in
            [(0usize, 300u32, "Sender", 200u32), (1, 301, "Receiver", 0)]
        {
            let p = &mut sim.players[slot];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_bPostLoad = true;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_dwGold = gold;
        }
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 20,
            m_wItemIndex: 7,
            m_dwDur: 12,
            m_wSerial: 88,
            ..Default::default()
        };
        sim
    }

    fn mail(num: u8, gold: u32) -> _post_request_clzo {
        // Through the wire form, as the real client sends it.
        let frame = _post_request_clzo {
            wszRecvName: "Receiver".to_string(),
            wszTitle: "Supplies".to_string(),
            wszContent: "Here is your loot.".to_string(),
            byStorageCode: 0,
            wItemSerial: if num == 0 { 0xFFFF } else { 88 },
            byNum: num,
            dwGold: gold,
        }
        .encode();
        assert_eq!(frame.payload.len(), 247);
        _post_request_clzo::decode(&frame.payload).unwrap()
    }

    fn frames(out: &mut Vec<ClientGateCommand>) -> Vec<(u16, (u8, u8), Vec<u8>)> {
        out.drain(..)
            .filter_map(|c| match c {
                ClientGateCommand::SendFrame { slot, frame } => {
                    Some((slot, (frame.type0, frame.type1), frame.payload.to_vec()))
                }
                _ => None,
            })
            .collect()
    }

    const FIRST: _post_serial_request_clzo = _post_serial_request_clzo { dwPostSerial: 0 };

    #[test]
    fn mail_packets_match_native_bytes_from_send_to_delete() {
        let mut sim = make_world();
        let mut out = Vec::new();
        sim.pc_PostSendRequest(0, &mail(5, 50), &mut out);
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur, 7);
        assert_eq!(sim.players[0].m_dwGold, 145, "50 gold and the fee of 5");

        let got = frames(&mut out);
        let (slot, op, row) = &got[0];
        assert_eq!((*slot, *op, row.len()), (1, (58, 4), 46));
        assert_eq!(&row[..5], &[0, 0, 0, 0, 0], "number and place");
        assert_eq!(&row[5..12], b"Sender\0");
        assert_eq!(&row[22..31], b"Supplies\0");
        assert_eq!(&row[43..], &[1, 1, 0], "item, gold, new");
        assert_eq!(got[1], (0, (58, 2), vec![0, 145, 0, 0, 0]));

        sim.pc_PostContentRequest(1, &FIRST, &mut out);
        let got = frames(&mut out);
        let body = &got[0].2;
        assert_eq!((got[0].1, body.len()), ((58, 6), 225));
        assert_eq!(&body[5..24], b"Here is your loot.\0");
        assert_eq!(&body[206..217], &[20, 7, 0, 5, 0, 0, 0, 0, 0, 0, 0]);
        assert_eq!(&body[221..], &[50, 0, 0, 0]);

        sim.pc_PostItemGoldRequest(1, &FIRST, &mut out);
        let got = frames(&mut out);
        let ops: Vec<_> = got.iter().map(|g| (g.1, g.2.len())).collect();
        assert_eq!(ops, [((11, 9), 23), ((11, 19), 9), ((58, 10), 1)]);
        assert_eq!(got[2].2, [0]);
        assert_eq!(sim.players[1].m_dwGold, 50);
        assert_eq!(sim.players[1].m_dbInven.m_pStorageList[0].m_dwDur, 5);

        // A second claim finds nothing and duplicates nothing.
        sim.pc_PostItemGoldRequest(1, &FIRST, &mut out);
        assert_eq!(frames(&mut out), [(1, (58, 10), vec![12])]);
        assert_eq!(sim.players[1].m_dwGold, 50);

        sim.pc_PostDeleteRequest(1, &FIRST, &mut out);
        assert_eq!(frames(&mut out), [(1, (58, 12), vec![0, 0, 0, 0, 0])]);
        sim.pc_PostDeleteRequest(1, &FIRST, &mut out);
        assert_eq!(frames(&mut out), [(1, (58, 12), vec![0, 0, 0, 0, 11])]);
    }

    #[test]
    fn a_mail_with_an_attachment_can_be_deleted_and_numbers_close_up() {
        let mut sim = make_world();
        let mut out = Vec::new();
        for _ in 0..3 {
            sim.pc_PostSendRequest(0, &mail(0, 1), &mut out);
        }
        sim.pc_PostDeleteRequest(1, &FIRST, &mut out);
        let numbers = |sim: &CMainThread| -> Vec<Option<u8>> {
            sim.m_PostMgr.m_Storage[&301].m_PostData[..3]
                .iter()
                .map(|p| p.as_ref().map(|p| p.m_nNumber))
                .collect()
        };
        assert_eq!(numbers(&sim), [None, Some(0), Some(1)]);
        // The free place is used again and the new mail is last in order.
        sim.pc_PostSendRequest(0, &mail(0, 1), &mut out);
        assert_eq!(numbers(&sim), [Some(2), Some(0), Some(1)]);
    }

    #[test]
    fn refused_mail_takes_nothing_from_the_sender() {
        let mut sim = make_world();
        let mut out = Vec::new();
        let mut check = |sim: &mut CMainThread, req: _post_request_clzo, code: u8| {
            sim.pc_PostSendRequest(0, &req, &mut out);
            let got = frames(&mut out);
            assert_eq!(got, [(0, (58, 2), vec![code, 200, 0, 0, 0])]);
            assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur, 12);
        };
        check(&mut sim, mail(1, 196), ERR_GOLD);
        check(&mut sim, mail(1, u32::MAX), ERR_GOLD);
        check(&mut sim, mail(13, 0), ERR_AMOUNT);
        let mut unknown = mail(1, 0);
        unknown.wszRecvName = "Nobody".to_string();
        check(&mut sim, unknown, ERR_NO_RECEIVER);
        sim.players[0].m_dbInven.m_pStorageList[0].m_bLock = true;
        check(&mut sim, mail(1, 0), ERR_LOCKED);
        sim.players[0].m_dbInven.m_pStorageList[0].m_bLock = false;
        sim.players[1].m_byRaceCode = 2;
        check(&mut sim, mail(1, 0), ERR_RACE);
        sim.players[1].m_byRaceCode = 0;
        for _ in 0..MAX_POST_STORAGE {
            sim.credit_offline_seller(301, 0, &mut Vec::new());
        }
        check(&mut sim, mail(1, 0), ERR_BOX_FULL);
    }

    #[test]
    fn list_is_sent_once_and_offline_sale_is_paid_at_login() {
        let mut sim = make_world();
        let mut out = Vec::new();
        sim.players[1].m_bLoad = false;
        sim.players[1].m_bPostLoad = false;
        sim.credit_offline_seller(301, 7_000, &mut out);
        assert!(out.is_empty());

        sim.players[1].m_bLoad = true;
        sim.pay_pending_dalant(1);
        sim.pay_pending_dalant(1);
        assert_eq!(sim.players[1].m_dwDalant, 7_000, "paid once only");
        sim.pc_PostListRequest(1, &mut out);
        let got = frames(&mut out);
        assert_eq!((got.len(), got[0].1, got[0].2.len()), (1, (58, 4), 46));
        sim.pc_PostListRequest(1, &mut out);
        assert!(out.is_empty(), "a repeat would show every mail twice");
    }
}
