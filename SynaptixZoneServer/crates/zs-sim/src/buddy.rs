//! Buddy list (`_BUDDY_LIST`, `CPlayer::pc_Buddy*`, `.exe.c:76144-76470`, Major `31`).
//!
//! The position code is the region of the map (`notices.rs`), `0xFF` outside of every region.

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::init_wire::_buddy_download_result_zocl;
use zs_protocol::social_wire::{
    _buddy_add_answer_clzo, _buddy_add_ask_zocl, _buddy_add_fail_zocl, _buddy_add_request_clzo,
    _buddy_add_result_zocl, _buddy_del_request_clzo, _buddy_del_result_zocl,
    _buddy_pos_inform_zocl, buddy_logoff_inform,
};
use zs_protocol::_CLID;

use crate::{CMainThread, CPlayer, ClientGateCommand};

const MAX_BUDDY: usize = 50;
/// `_BUDDY_LIST::PushLastApplyTemp` keeps the last 8 requests (`.exe.c:76494`).
const MAX_LAST_APPLY: usize = 8;

const MINOR_LOGIN: u8 = 1;
const MINOR_POS: u8 = 5;

const ERR_LIST_FULL: u8 = 1;
const ERR_ALREADY: u8 = 2;
const ERR_NOT_FOUND: u8 = 3;
const ERR_OTHER_LIST_FULL: u8 = 4;
const ERR_NOT_ASKED: u8 = 5;
const ERR_NOT_IN_LIST: u8 = 6;
const ERR_OTHER_RACE: u8 = 7;

impl CPlayer {
    fn is_buddy(&self, serial: u32) -> bool {
        self.m_Buddies.iter().any(|(s, _)| *s == serial)
    }

    fn has_buddy_room(&self) -> bool {
        self.m_Buddies.len() < MAX_BUDDY
    }

    fn push_buddy(&mut self, serial: u32, name: &str) {
        if let Some(b) = self.m_Buddies.iter_mut().find(|(s, _)| *s == serial) {
            b.1 = name.to_string();
        } else if self.has_buddy_room() {
            self.m_Buddies.push((serial, name.to_string()));
        }
    }

    fn buddy_pos(&self) -> _buddy_pos_inform_zocl {
        _buddy_pos_inform_zocl {
            dwSerial: self.m_dwAvatorSerial,
            byMapIndex: self.m_wMapIndex as u8,
            byPositionCode: self.region_code(),
        }
    }
}

impl CMainThread {
    /// The slot of `serial` when online and holding `me` as a buddy too (`__list::ON`).
    fn online_buddy(&self, me: u32, serial: u32) -> Option<u16> {
        let i = self.players.iter().position(|p| {
            // Dead players are online too: `m_bLive` is not `m_bCorpse` (`.c:52146`).
            p.m_bLoad && p.m_dwAvatorSerial == serial && p.is_buddy(me)
        })?;
        u16::try_from(i).ok()
    }

    fn online_buddies(&self, slot: u16) -> Vec<u16> {
        let Some(me) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return Vec::new();
        };
        me.m_Buddies
            .iter()
            .filter_map(|(s, _)| self.online_buddy(me.m_dwAvatorSerial, *s))
            .collect()
    }

    /// `[31, 1]` to every online buddy when `slot` enters the world (`.exe.c:50694`).
    pub fn buddy_login(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        for b in self.online_buddies(slot) {
            let me = &self.players[usize::from(slot)];
            let (serial, name) = (me.m_dwAvatorSerial, me.m_wszAvatorName.clone());
            Self::send_to(gate_out, b, me.buddy_pos().encode(MINOR_LOGIN));
            self.players[usize::from(b)].push_buddy(serial, &name);
        }
    }

    /// `[31, 17]`: everybody of the race who has `slot` in the list learns the new name
    /// (`.c:63890`).
    pub(crate) fn tell_buddies_the_name(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let me = &self.players[usize::from(slot)];
        let (serial, name) = (me.m_dwAvatorSerial, me.m_wszAvatorName.clone());
        let mut body = serial.to_le_bytes().to_vec();
        body.extend(name.bytes().take(16));
        body.resize(21, 0);
        for (i, p) in self.players.iter_mut().enumerate().filter(|(_, p)| p.m_bLive) {
            if let Some(b) = p.m_Buddies.iter_mut().find(|b| b.0 == serial && b.1 != name) {
                b.1.clone_from(&name);
                Self::send_to(gate_out, i as u16, zs_protocol::frame::RfFrame::new(31, 17, body.clone()));
            }
        }
    }

    /// `[31, 2]` to every online buddy when `slot` leaves the world (`.exe.c:51275`).
    pub fn buddy_logoff(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        for b in self.online_buddies(slot) {
            let serial = self.players[usize::from(slot)].m_dwAvatorSerial;
            Self::send_to(gate_out, b, buddy_logoff_inform(serial));
        }
    }

    /// `[31, 5]` to every online buddy when `slot` changes the map or the region (`.exe.c:96988`).
    pub fn buddy_pos_inform(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        for b in self.online_buddies(slot) {
            // Under a jade that hides the player nobody is told of (`.c:96988`).
            if self.players[usize::from(b)].m_EP.have(crate::effect_param::have::STATE_44) > 0.0 {
                continue;
            }
            let pos = self.players[usize::from(slot)].buddy_pos();
            Self::send_to(gate_out, b, pos.encode(MINOR_POS));
        }
    }

    fn check_buddy_add(&self, idx: usize, req: &_buddy_add_request_clzo) -> Result<u16, u8> {
        let me = &self.players[idx];
        if !me.has_buddy_room() {
            return Err(ERR_LIST_FULL);
        }
        // Without an index the name decides (`wDstIndex == 0xFFFF`).
        let dst = if req.wDstIndex == u16::MAX {
            self.players
                .iter()
                .position(|p| p.m_bLoad && p.m_wszAvatorName == req.wszDstName)
                .ok_or(ERR_NOT_FOUND)?
        } else {
            usize::from(req.wDstIndex)
        };
        let target = self
            .players
            .get(dst)
            .filter(|p| p.m_bLoad)
            .filter(|p| req.wDstIndex == u16::MAX || p.m_dwAvatorSerial == req.dwDstSerial)
            .ok_or(ERR_NOT_FOUND)?;
        // The original compares the index here instead of the serial, so it never finds a double.
        if me.is_buddy(target.m_dwAvatorSerial) {
            return Err(ERR_ALREADY);
        }
        if target.race_index() != me.race_index() {
            return Err(ERR_OTHER_RACE);
        }
        if dst == idx {
            return Err(ERR_NOT_FOUND);
        }
        if !target.has_buddy_room() && !target.is_buddy(me.m_dwAvatorSerial) {
            return Err(ERR_OTHER_LIST_FULL);
        }
        u16::try_from(dst).map_err(|_| ERR_NOT_FOUND)
    }

    /// `[31, 8]` -> `[31, 11]` to the other player, or `[31, 10]` back (`.exe.c:76144`).
    pub fn pc_BuddyAddRequest(
        &mut self,
        slot: u16,
        req: &_buddy_add_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if !self.players.get(idx).is_some_and(|p| p.m_bLoad) {
            return;
        }
        let dst = match self.check_buddy_add(idx, req) {
            Ok(dst) => dst,
            Err(byRetCode) => {
                let fail = _buddy_add_fail_zocl {
                    byRetCode,
                    wszDstName: req.wszDstName.clone(),
                };
                Self::send_to(gate_out, slot, fail.encode());
                return;
            }
        };
        let serial = self.players[usize::from(dst)].m_dwAvatorSerial;
        let me = &mut self.players[idx];
        if !me.m_BuddyLastApply.contains(&serial) {
            if me.m_BuddyLastApply.len() >= MAX_LAST_APPLY {
                me.m_BuddyLastApply.remove(0);
            }
            me.m_BuddyLastApply.push(serial);
        }
        let ask = _buddy_add_ask_zocl {
            idAsker: me.clid(slot),
            wszAskerName: me.m_wszAvatorName.clone(),
        };
        Self::send_to(gate_out, dst, ask.encode());
    }

    /// `Err` carries the code and whether the asker is told as well.
    fn check_buddy_answer(
        &self,
        idx: usize,
        req: &_buddy_add_answer_clzo,
    ) -> Result<(), (u8, bool)> {
        let me = &self.players[idx];
        if req.bAccept && !me.has_buddy_room() && !me.is_buddy(req.dwAskerSerial) {
            return Err((ERR_LIST_FULL, false));
        }
        let asker = self
            .players
            .get(usize::from(req.wAskerIndex))
            .filter(|p| p.m_bLoad && p.m_dwAvatorSerial == req.dwAskerSerial)
            .ok_or((ERR_NOT_FOUND, false))?;
        if !asker.m_BuddyLastApply.contains(&me.m_dwAvatorSerial) {
            return Err((ERR_NOT_ASKED, false));
        }
        if asker.race_index() != me.race_index() || usize::from(req.wAskerIndex) == idx {
            return Err((ERR_NOT_FOUND, true));
        }
        if req.bAccept && !asker.has_buddy_room() && !asker.is_buddy(me.m_dwAvatorSerial) {
            return Err((ERR_OTHER_LIST_FULL, true));
        }
        Ok(())
    }

    /// `[31, 12]` -> `[31, 13]` and `[31, 5]` to both (`.exe.c:76241`).
    pub fn pc_BuddyAddAnswer(
        &mut self,
        slot: u16,
        req: &_buddy_add_answer_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if !self.players.get(idx).is_some_and(|p| p.m_bLoad) {
            return;
        }
        let asker = req.wAskerIndex;
        if let Err((byRetCode, both)) = self.check_buddy_answer(idx, req) {
            let fail = _buddy_add_result_zocl {
                byRetCode,
                bAccept: req.bAccept,
                dwAskerSerial: req.dwAskerSerial,
                idAdder: _CLID {
                    wIndex: u16::MAX,
                    dwSerial: u32::MAX,
                },
                wszAdderName: String::new(),
            }
            .encode();
            Self::send_to(gate_out, slot, fail.clone());
            if both {
                Self::send_to(gate_out, asker, fail);
            }
            return;
        }
        for (to, other) in [(slot, asker), (asker, slot)] {
            let o = &self.players[usize::from(other)];
            let (serial, name) = (o.m_dwAvatorSerial, o.m_wszAvatorName.clone());
            let pos = o.buddy_pos().encode(MINOR_POS);
            let result = _buddy_add_result_zocl {
                byRetCode: 0,
                bAccept: req.bAccept,
                dwAskerSerial: req.dwAskerSerial,
                idAdder: o.clid(other),
                wszAdderName: name.clone(),
            };
            Self::send_to(gate_out, to, result.encode());
            Self::send_to(gate_out, to, pos);
            if req.bAccept {
                self.players[usize::from(to)].push_buddy(serial, &name);
            }
        }
        let my_serial = self.players[idx].m_dwAvatorSerial;
        self.players[usize::from(asker)]
            .m_BuddyLastApply
            .retain(|s| *s != my_serial);
    }

    /// `[31, 15]` -> `[31, 16]`; the other side only sees `slot` go offline (`.exe.c:76371`).
    pub fn pc_BuddyDelRequest(
        &mut self,
        slot: u16,
        req: &_buddy_del_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return;
        };
        let my_serial = me.m_dwAvatorSerial;
        let mut byRetCode = ERR_NOT_IN_LIST;
        if me.is_buddy(req.dwSerial) {
            byRetCode = 0;
            if let Some(b) = self.online_buddy(my_serial, req.dwSerial) {
                Self::send_to(gate_out, b, buddy_logoff_inform(my_serial));
            }
            self.players[usize::from(slot)]
                .m_Buddies
                .retain(|(s, _)| *s != req.dwSerial);
        }
        let result = _buddy_del_result_zocl {
            byRetCode,
            dwSerial: req.dwSerial,
        };
        Self::send_to(gate_out, slot, result.encode());
    }

    /// `[31, 3]` -> `[31, 4]` (`.exe.c:76400`): a count, then for each buddy the name length, the
    /// name, the serial, an online flag and, when online, map and region.
    pub fn pc_BuddyDownloadRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if !self
            .players
            .get(idx)
            .is_some_and(|p| p.m_bLoad && !p.m_bBuddyListDownload)
        {
            return;
        }
        self.players[idx].m_bBuddyListDownload = true;
        let me = &self.players[idx];
        let count = me.m_Buddies.len().min(MAX_BUDDY);
        let mut sData = vec![count as u8];
        for (serial, name) in me.m_Buddies.iter().take(count) {
            let name = &name.as_bytes()[..name.len().min(16)];
            sData.push(name.len() as u8);
            sData.extend_from_slice(name);
            sData.extend_from_slice(&serial.to_le_bytes());
            let online = self.online_buddy(me.m_dwAvatorSerial, *serial);
            sData.push(u8::from(online.is_some()));
            if let Some(b) = online {
                sData.push(self.players[usize::from(b)].m_wMapIndex as u8);
                sData.push(self.players[usize::from(b)].region_code());
            }
        }
        Self::send_to(
            gate_out,
            slot,
            _buddy_download_result_zocl { sData }.encode(),
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dtrade::tests::frames;
    use crate::SimConfig;

    fn world() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for i in 0..3usize {
            let p = &mut sim.players[i];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_dwAvatorSerial = 100 + i as u32;
            p.m_wszAvatorName = format!("Bud{i}");
            p.m_wMapIndex = i as u16;
        }
        sim
    }

    fn ask(name: &str) -> _buddy_add_request_clzo {
        _buddy_add_request_clzo {
            wDstIndex: u16::MAX,
            dwDstSerial: u32::MAX,
            wszDstName: name.to_string(),
        }
    }

    #[test]
    fn add_list_and_remove_use_the_native_packets() {
        let mut sim = world();
        let mut out = Vec::new();
        sim.pc_BuddyAddRequest(0, &ask("Nobody"), &mut out);
        sim.pc_BuddyAddRequest(0, &ask("Bud1"), &mut out);
        let yes = _buddy_add_answer_clzo {
            bAccept: true,
            wAskerIndex: 0,
            dwAskerSerial: 100,
        };
        // Nobody asked player 2.
        sim.pc_BuddyAddAnswer(2, &yes, &mut out);
        sim.pc_BuddyAddAnswer(1, &yes, &mut out);
        let sent = frames(out);
        let shape: Vec<_> = sent.iter().map(|f| (f.0, f.1, f.2.len())).collect();
        assert_eq!(
            shape,
            vec![
                (0, 10, 18),
                (1, 11, 23),
                (2, 13, 29),
                (1, 13, 29),
                (1, 5, 6),
                (0, 13, 29),
                (0, 5, 6)
            ]
        );
        assert_eq!((sent[0].2[0], sent[2].2[0]), (ERR_NOT_FOUND, ERR_NOT_ASKED));

        let mut out = Vec::new();
        sim.pc_BuddyDownloadRequest(0, &mut out);
        let list = [&[1u8, 4][..], b"Bud1", &101u32.to_le_bytes(), &[1, 1, 0xFF]].concat();
        let sized = [&(list.len() as u16).to_le_bytes()[..], &list].concat();
        assert_eq!(frames(out), vec![(0, 4, sized)]);

        let mut out = Vec::new();
        sim.buddy_logoff(1, &mut out);
        sim.buddy_login(1, &mut out);
        let kinds: Vec<_> = frames(out).iter().map(|f| (f.0, f.1)).collect();
        assert_eq!(kinds, vec![(0, 2), (0, 1)]);

        let mut out = Vec::new();
        let del = _buddy_del_request_clzo { dwSerial: 101 };
        sim.pc_BuddyDelRequest(0, &del, &mut out);
        sim.pc_BuddyDelRequest(0, &del, &mut out);
        let sent = frames(out);
        assert_eq!((sent[0].0, sent[0].1), (1, 2));
        assert_eq!((sent[1].2[0], sent[2].2[0]), (0, ERR_NOT_IN_LIST));
        // Player 1 keeps the entry, but it is offline now.
        assert!(sim.players[1].is_buddy(100));
        assert!(sim.online_buddies(1).is_empty());
    }
}
