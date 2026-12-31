//! Quick bar (`LinkBoard`, 50 places) of `CPlayer`.
//!
//! Every place is one packed key, native `_LINKKEY::SetData`: `wIndex | (code << 12)`,
//! `0xFFFF` = empty. For an item (code `4`) the client talks in item serials, but serials are
//! given again at each login. The saved form therefore holds the storage position
//! (`storage code << 8 | storage index`), and `m_wQLink` keeps the serial for this login, so a
//! link follows its item when the item moves.

#![allow(non_snake_case)]

use zs_protocol::init_wire::_alter_link_slot_entry;

use crate::inventory::{
    INVALID_ITEM_SERIAL, STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_FORCE,
    STORAGE_POS_INVEN,
};
use crate::mount::MOUNT_LINK_POSITION;
use crate::CPlayer;

pub const LINK_EMPTY: u16 = u16::MAX;
/// `byLinkCode` of an item link.
pub const LINK_CODE_ITEM: u8 = 4;
const LINK_CODE_NONE: u8 = 0xFF;
const LINK_INDEX_MASK: u16 = 0x0FFF;

/// Native: `_LINKKEY::SetData` (`.exe.c:112016`).
pub(crate) const fn link_key(code: u8, index: u16) -> u16 {
    index | ((code as u16) << 12)
}

fn is_item_link(key: u16) -> bool {
    key != LINK_EMPTY && key >> 12 == u16::from(LINK_CODE_ITEM)
}

impl CPlayer {
    /// Storage position of an item serial, packed like native `GetPtrItemStorage` callers do.
    fn link_position_of(&self, serial: u16) -> Option<u16> {
        [
            (STORAGE_POS_INVEN, &self.m_dbInven),
            (STORAGE_POS_EQUIP, &self.m_dbEquip),
            (STORAGE_POS_EMBELLISH, &self.m_dbEmbellish),
            (STORAGE_POS_FORCE, &self.m_dbForce),
        ]
        .into_iter()
        .find_map(|(code, list)| {
            let place = list.find_by_serial(serial)?;
            Some((u16::from(code) << 8) | place as u16)
        })
        .or_else(|| {
            let mount = self.m_Mount.as_ref().filter(|m| m.m_wSerial == serial)?;
            (mount.m_wSerial != INVALID_ITEM_SERIAL).then_some(MOUNT_LINK_POSITION)
        })
    }

    fn link_serial_at(&self, position: u16) -> Option<u16> {
        if position == MOUNT_LINK_POSITION {
            return self.m_Mount.as_ref().map(|m| m.m_wSerial);
        }
        let list = match (position >> 8) as u8 {
            STORAGE_POS_INVEN => &self.m_dbInven,
            STORAGE_POS_EQUIP => &self.m_dbEquip,
            STORAGE_POS_EMBELLISH => &self.m_dbEmbellish,
            STORAGE_POS_FORCE => &self.m_dbForce,
            _ => return None,
        };
        list.m_pStorageList
            .get(usize::from(position & 0xFF))
            .filter(|item| item.m_bLoad)
            .map(|item| item.m_wSerial)
    }

    /// Native: `CPlayer::pc_AlterLinkBoardSlotRequest` (`.exe.c:117722`), one place.
    /// Native keeps the old item serial when a skill replaces an item, and its next
    /// `Emb_EquipLink` puts the item back; here the old link is dropped.
    pub fn set_link(&mut self, entry: &_alter_link_slot_entry) {
        let place = usize::from(entry.bySlotIndex);
        let (Some(key), Some(serial)) = (
            self.m_wLinkBoard.get_mut(place),
            self.m_wQLink.get_mut(place),
        ) else {
            return;
        };
        *serial = INVALID_ITEM_SERIAL;
        *key = match entry.byLinkCode {
            LINK_CODE_NONE => LINK_EMPTY,
            LINK_CODE_ITEM => {
                *serial = entry.wIndex;
                // The position is worked out when the board is saved.
                link_key(LINK_CODE_ITEM, 0)
            }
            code => link_key(code, entry.wIndex & LINK_INDEX_MASK),
        };
    }

    /// Native: the link part of `CPlayerDB::ConvertAvatorDB` (`.exe.c:122409`). Run after the
    /// item serials are assigned. Links to a missing item, and second links to the same item,
    /// become empty.
    pub fn load_link_board(&mut self, saved: [u16; 50]) {
        self.m_wLinkBoard = saved;
        self.m_wQLink = [INVALID_ITEM_SERIAL; 50];
        for (place, key) in saved.into_iter().enumerate() {
            if !is_item_link(key) {
                continue;
            }
            match self.link_serial_at(key & LINK_INDEX_MASK) {
                Some(serial) if !self.m_wQLink.contains(&serial) => self.m_wQLink[place] = serial,
                _ => self.m_wLinkBoard[place] = LINK_EMPTY,
            }
        }
    }

    fn link_board_with(&self, item_index: impl Fn(u16) -> Option<u16>) -> [u16; 50] {
        let mut board = self.m_wLinkBoard;
        for (key, serial) in board.iter_mut().zip(self.m_wQLink) {
            if is_item_link(*key) {
                *key = item_index(serial)
                    .filter(|index| *index <= LINK_INDEX_MASK)
                    .map_or(LINK_EMPTY, |index| link_key(LINK_CODE_ITEM, index));
            }
        }
        board
    }

    /// The board for the database: item links as storage positions (native `Emb_EquipLink`,
    /// `.exe.c:56241`, keeps these up to date after each item move).
    pub fn link_board_for_db(&self) -> [u16; 50] {
        self.link_board_with(|serial| self.link_position_of(serial))
    }

    /// The board for `[3, 45]`: item links as the item serials of this login
    /// (native `SendMsg_LinkBoardDownloadResult`, `.exe.c:103940`).
    pub fn link_board_for_client(&self) -> [u16; 50] {
        self.link_board_with(|serial| self.link_position_of(serial).map(|_| serial))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::inventory::_STORAGE_LIST_db_con;
    use crate::{CMainThread, ClientGateCommand, SimConfig};
    use zs_db::{decode_link_board_raw, encode_link_board_raw};
    use zs_protocol::init_wire::_alter_link_slot_request_clzo;

    fn item(place: u8, table: u8, index: u16, serial: u16) -> _STORAGE_LIST_db_con {
        _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: place,
            m_byClientIndex: place,
            m_byTableCode: table,
            m_wItemIndex: index,
            m_dwDur: 1,
            m_wSerial: serial,
            ..Default::default()
        }
    }

    fn save_links(sim: &mut CMainThread, links: &[(u8, u8, u16)]) {
        // The client sends at most 49 entries in one packet.
        for part in links.chunks(49) {
            let frame = _alter_link_slot_request_clzo {
                byLinkLock: 1,
                list: part
                    .iter()
                    .map(
                        |&(bySlotIndex, byLinkCode, wIndex)| _alter_link_slot_entry {
                            bySlotIndex,
                            byLinkCode,
                            wIndex,
                        },
                    )
                    .collect(),
            }
            .encode();
            sim.handle_alter_link_board_slot_request(0, &frame.payload, &mut Vec::new());
        }
    }

    /// Logout, the database blob, `CPlayer::Load`, then the `[3, 45]` payload.
    fn relog(sim: &mut CMainThread) -> [u16; 50] {
        let mut rec = sim.players[0].to_character_record(1, "acct");
        rec.link_board = decode_link_board_raw(Some(&encode_link_board_raw(&rec.link_board)));
        sim.players[0].Load(&rec, None, &[]);
        let mut out = Vec::new();
        sim.SendMsg_LinkBoardDownloadResult(0, &mut out);
        let Some(ClientGateCommand::SendFrame { frame, .. }) = out.pop() else {
            panic!("[3, 45] expected");
        };
        assert_eq!((frame.type0, frame.type1, frame.payload.len()), (3, 45, 157));
        std::array::from_fn(|i| {
            u16::from_le_bytes([frame.payload[i * 2], frame.payload[i * 2 + 1]])
        })
    }

    #[test]
    fn all_50_places_survive_a_relog() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        let p = &mut sim.players[0];
        p.m_bLoad = true;
        p.m_dwAvatorSerial = 777;
        p.m_szClassCode = "BWB0".to_string();
        // Serials far from the ones the next login will give, with gaps in the bag.
        for i in 0..18u8 {
            p.m_dbInven.m_pStorageList[usize::from(i) * 3] =
                item(i * 3, 13, u16::from(i), 900 - u16::from(i));
        }
        p.m_dbEquip.m_pStorageList[6] = item(6, 6, 40, 500);
        p.m_dbEmbellish.m_pStorageList[1] = item(1, 9, 41, 501);

        // 20 items, 15 forces and 15 skills of codes 0, 2 and 3.
        let mut links: Vec<(u8, u8, u16)> = (0..18).map(|i| (i, 4, 900 - u16::from(i))).collect();
        links.extend([(18, 4, 500), (19, 4, 501)]);
        links.extend((20..35).map(|i| (i, 1, u16::from(i) + 60)));
        links.extend((35..50).map(|i| (i, [0, 2, 3][usize::from(i % 3)], u16::from(i))));
        save_links(&mut sim, &links);

        // An item that moves before the logout keeps its link.
        let p = &mut sim.players[0];
        p.m_dbInven.m_pStorageList.swap(0, 70);
        p.m_dbInven.m_pStorageList[70].m_byStorageIndex = 70;

        for _ in 0..2 {
            let board = relog(&mut sim);
            let p = &sim.players[0];
            for &(place, code, index) in &links {
                let key = board[usize::from(place)];
                assert_eq!(key >> 12, u16::from(code), "code of place {place}");
                if code != LINK_CODE_ITEM {
                    assert_eq!(key & 0xFFF, index, "index of place {place}");
                    continue;
                }
                // The serial is new, so compare the item it points to.
                let serial = key & 0xFFF;
                let found = [&p.m_dbInven, &p.m_dbEquip, &p.m_dbEmbellish]
                    .iter()
                    .find_map(|l| Some(l.m_pStorageList[l.find_by_serial(serial)?].m_wItemIndex));
                let want = match place {
                    18 => 40,
                    19 => 41,
                    _ => u16::from(place),
                };
                assert_eq!(found, Some(want), "item of place {place}");
            }
            assert_eq!(p.m_byLinkLock, 1);
        }
    }

    #[test]
    fn links_to_lost_items_and_cleared_places_become_empty() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        let p = &mut sim.players[0];
        p.m_bLoad = true;
        p.m_szClassCode = "BWB0".to_string();
        p.m_dbInven.m_pStorageList[0] = item(0, 13, 1, 10);
        p.m_dbInven.m_pStorageList[1] = item(1, 13, 2, 11);
        save_links(
            &mut sim,
            &[(0, 4, 10), (1, 4, 11), (2, 4, 4000), (3, 0, 7), (0, 0, 9)],
        );
        save_links(&mut sim, &[(3, 0xFF, 0xFFFF)]);
        sim.players[0].m_dbInven.m_pStorageList[1].clear_preserving_index();
        let board = relog(&mut sim);
        assert_eq!(board[..4], [9, LINK_EMPTY, LINK_EMPTY, LINK_EMPTY]);
    }
}
