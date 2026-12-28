//! Gifts of a PC room: the starter set of the class (`CPcBangFavor`, `.c:458612-458940`) and the
//! exchange event (`CExchangeEvent`, `.c:346518-346990`). Both are switched off in the shipped
//! `WorldSystem.ini`.

#![allow(non_snake_case)]

use zs_protocol::frame::RfFrame;
use zs_protocol::notice_wire::_pc_room_reward_info_clzo;

use zs_data::m4_tables::IsOverLapItem;

use crate::inventory::{STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_INVEN};
use crate::{CMainThread, ClientGateCommand};

/// Where an item in the reward packet `[11, 9]` comes from.
const FROM_EVENT: u8 = 7;
const FROM_PC_ROOM: u8 = 9;
const MAX_GIFTS: usize = 50;

/// `(table, item, serial)` of a gift that goes back when the player leaves.
pub type Gift = (u8, u16, u16);

fn event_msg(code: u8) -> RfFrame {
    RfFrame::new(59, 2, vec![code])
}

fn favor_error(code: u8) -> RfFrame {
    RfFrame::new(11, 34, vec![code])
}

impl CMainThread {
    /// The PC room part of `CPlayer::CreateComplete` (`.c:50832-50890`).
    pub(crate) fn pc_room_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        self.take_event_items(slot, out);
        let Some(tables) = self.data_tables.clone() else { return };
        let premium = self.in_pc_room(slot);
        let gifts = &tables.pc_room;
        if gifts.event && premium {
            self.give_event_item(slot, &gifts.event_items[0], out);
        }
        self.take_favor_items(slot, out);
        self.players[usize::from(slot)].m_PcRoomOffer = None;
        if gifts.favor && premium {
            let code = self.favor_code(slot);
            if let Some(row) = gifts.rows.iter().position(|r| r.code == code) {
                self.players[usize::from(slot)].m_PcRoomOffer = Some(row as u32);
                Self::send_to(out, slot, RfFrame::new(11, 32, (row as u32).to_le_bytes().to_vec()));
            }
        }
    }

    pub(crate) fn pc_room_logout(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        self.take_event_items(slot, out);
        self.take_favor_items(slot, out);
    }

    /// `ClassCodePasing` (`.c:458686`).
    fn favor_code(&self, slot: u16) -> String {
        let p = &self.players[usize::from(slot)];
        let class = p.m_szClassCode.to_ascii_lowercase();
        let raw = class.as_bytes();
        let launcher = p.race_index() == 2 && raw.get(1) == Some(&b'r') && raw.get(3) == Some(&b'1');
        let len = if launcher { 1 } else { 2 };
        let letters: String = class.chars().take(len).collect();
        format!("{letters}{}{:02}", if launcher { "f" } else { "" }, p.m_byLevel)
    }

    fn give_event_item(&mut self, slot: u16, code: &str, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.clone() else { return };
        if self.players[usize::from(slot)].bag_full() {
            return Self::send_to(out, slot, event_msg(1));
        }
        let Some((table, index)) = tables.resolve_item_code(code) else { return };
        let item = self.new_item(&tables, table, index);
        if let Some(item) = self.store_item(slot, item) {
            Self::send_reward_item(slot, &item, FROM_EVENT, out);
            Self::send_to(out, slot, event_msg(0));
        }
    }

    /// `DeleteExchangeEventItem` (`.c:346623`).
    fn take_event_items(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.clone() else { return };
        let gifts = &tables.pc_room;
        if !gifts.event && !gifts.event_delete {
            return;
        }
        let goods: Vec<_> = gifts.event_items.iter().filter_map(|c| tables.resolve_item_code(c)).collect();
        let bag = &self.players[usize::from(slot)].m_dbInven.m_pStorageList;
        let found = bag.iter().filter(|i| i.m_bLoad && goods.contains(&(i.m_byTableCode, i.m_wItemIndex)));
        for (at, serial) in found.map(|i| (i.m_byStorageIndex, i.m_wSerial)).collect::<Vec<_>>() {
            self.take_item(slot, (STORAGE_POS_INVEN, at, serial), out);
            Self::send_to(out, slot, event_msg(2));
        }
    }

    /// `PcBangDeleteItem` (`.c:458871`). The odd lines of the original that give a level 1
    /// character a fortune during a war are left out on purpose.
    fn take_favor_items(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let gifts = std::mem::take(&mut self.players[usize::from(slot)].m_PcRoomItems);
        if gifts.is_empty() {
            return;
        }
        let p = &self.players[usize::from(slot)];
        let places = [&p.m_dbInven, &p.m_dbEquip, &p.m_dbEmbellish];
        let mut found = Vec::new();
        for (code, list) in [STORAGE_POS_INVEN, STORAGE_POS_EQUIP, STORAGE_POS_EMBELLISH].iter().zip(places) {
            for i in list.m_pStorageList.iter().filter(|i| i.m_bLoad) {
                if gifts.contains(&(i.m_byTableCode, i.m_wItemIndex, i.m_wSerial)) {
                    found.push((*code, i.m_byStorageIndex, i.m_wSerial));
                }
            }
        }
        let worn = found.iter().any(|f| f.0 != STORAGE_POS_INVEN);
        for place in found {
            self.take_item(slot, place, out);
        }
        if worn {
            self.refresh_vitals_after_equip_change(slot, out);
        }
    }

    fn take_item(&mut self, slot: u16, place: (u8, u8, u16), out: &mut Vec<ClientGateCommand>) {
        let (code, at, serial) = place;
        let mut body = vec![code];
        body.extend(serial.to_le_bytes());
        Self::send_to(out, slot, RfFrame::new(7, 23, body));
        self.players[usize::from(slot)].Emb_DelStorage(code, at);
    }

    /// `[11, 33]` -> `[11, 34]` (`PcBangGiveItem`, `.c:458738`). The original also accepts a set
    /// that was never offered, any number of times; here only the offered one, once.
    pub(crate) fn pc_room_choice(
        &mut self,
        slot: u16,
        req: &_pc_room_reward_info_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let at = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else { return };
        if !self.players[at].m_bLoad || self.players[at].m_PcRoomOffer != Some(req.dwPcRoomIndex) {
            return;
        }
        let Some(row) = tables.pc_room.rows.get(req.dwPcRoomIndex as usize) else { return };
        let chosen = row.choice.iter().zip(req.bySelect_ItemIndex).filter_map(|((codes, number), pick)| {
            Some((codes.get(usize::from(pick))?, *number))
        });
        let fixed = row.fixed.iter().map(|(code, number)| (code, *number));
        let wanted: Vec<_> = chosen
            .chain(fixed)
            .filter(|(_, number)| *number >= 0)
            .filter_map(|(code, number)| Some((tables.resolve_item_code(code)?, number)))
            .collect();
        if wanted.is_empty() {
            return;
        }
        let p = &self.players[at];
        let bag = usize::from(p.m_byBagNum) * 20;
        let free = p.m_dbInven.m_pStorageList.iter().take(bag).filter(|i| !i.m_bLoad).count();
        // The original wants one free place more than there are gifts, and drops the offer first.
        if wanted.len() >= free {
            return Self::send_to(out, slot, favor_error(1));
        }
        self.players[at].m_PcRoomOffer = None;
        for ((table, index), number) in wanted {
            let mut item = self.new_item(&tables, table, index);
            if IsOverLapItem(table) {
                item.m_dwDur = number as u64;
            }
            let Some(item) = self.store_item(slot, item) else { continue };
            Self::send_reward_item(slot, &item, FROM_PC_ROOM, out);
            let gifts = &mut self.players[at].m_PcRoomItems;
            if gifts.len() < MAX_GIFTS {
                gifts.push((table, index, item.m_wSerial));
            }
        }
        Self::send_to(out, slot, favor_error(0));
    }
}
