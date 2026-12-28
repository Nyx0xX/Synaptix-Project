//! A new character name by potion.
//!
//! Native: `CPlayer::pc_CharacterRenameCash` (`.c:90503-90740`), `DE_Potion_CharReName`
//! (`.c:167256`) and `CPotionMgr::Complete_RenameChar_DB_Update` (`.c:404700`).
//!
//! `[7, 66]` comes twice: first the client asks whether the name is free, then it confirms.

use zs_db::{DqsRequest, DB_RET_OK};
use zs_protocol::frame::RfFrame;
use zs_protocol::_CLID;

use crate::inventory::STORAGE_POS_INVEN;
use crate::lobby_and_spawn::is_valid_avator_name;
use crate::{CMainThread, ClientGateCommand};

mod code {
    pub const NO_ITEM: u8 = 1;
    pub const DEAD: u8 = 2;
    pub const BAD_NAME: u8 = 5;
    pub const GUILD_MASTER: u8 = 7;
    pub const COUNCIL: u8 = 8;
    pub const NOT_RENAME_POTION: u8 = 9;
    pub const NAME_TAKEN: u8 = 10;
    pub const DATABASE: u8 = 26;
    pub const NO_NAME: u8 = 48;
}

/// `m_nTempEffectType` of the potion.
const RENAME_EFFECT: i32 = 47;

/// `_RENAME_POTION_USE_INFO`: the potion and the free name.
#[derive(Debug, Clone, Default)]
pub struct RenameInfo {
    serial: u16,
    name: String,
    /// The database works on it: place, waiting type and next use of the potion.
    running: Option<(u8, usize, u64)>,
}

impl CMainThread {
    fn rename_result(slot: u16, change: bool, code: u8, out: &mut Vec<ClientGateCommand>) {
        out.push(Self::frame_for_slot(slot, RfFrame::new(7, 67, vec![u8::from(change), code])));
    }

    /// `[7, 66]`: change u8, storage u8, item serial u16, name 17 bytes.
    pub fn pc_CharacterRenameCash(
        &mut self,
        slot: u16,
        body: &[u8],
        out: &mut Vec<ClientGateCommand>,
    ) {
        let [change, storage, low, high, name @ ..] = body else { return };
        let (change, idx) = (*change != 0, usize::from(slot));
        if name.len() != 17 || !change && *storage != STORAGE_POS_INVEN {
            return;
        }
        if self.players[idx].m_Rename.running.is_some() {
            return;
        }
        if !change {
            let end = name.iter().position(|b| *b == 0).unwrap_or(16).min(16);
            let name = String::from_utf8_lossy(&name[..end]).into_owned();
            let serial = u16::from_le_bytes([*low, *high]);
            let code = match self.check_rename(slot, serial).and_then(|()| self.check_name(slot, &name)) {
                Ok(()) => {
                    self.players[idx].m_Rename = RenameInfo { serial, name, running: None };
                    0
                }
                Err(code) => code,
            };
            Self::rename_result(slot, false, code, out);
            return;
        }
        if let Err(code) = self.start_rename(slot, out) {
            self.players[idx].m_Rename = RenameInfo::default();
            Self::rename_result(slot, true, code, out);
        }
    }

    /// `pc_RenameItemNConditionCheck` (`.c:90690`).
    fn check_rename(&self, slot: u16, serial: u16) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        let item = p.m_dbInven.GetPtrFromSerial(serial).ok_or(code::NO_ITEM)?;
        if p.m_dwHP == 0 {
            return Err(code::DEAD);
        }
        if item.m_byTableCode != 13 {
            return Err(code::NOT_RENAME_POTION);
        }
        if self.is_guild_master(slot) {
            return Err(code::GUILD_MASTER);
        }
        if self.boss_type(p).is_some() {
            return Err(code::COUNCIL);
        }
        Ok(())
    }

    fn check_name(&self, slot: u16, name: &str) -> Result<(), u8> {
        let dgr = self.users[usize::from(slot)].m_byUserDgr;
        // `!` and `*` begin commands and operator names.
        if name.starts_with(['*', '!']) || !is_valid_avator_name(name, dgr) {
            return Err(code::BAD_NAME);
        }
        if self.m_World.find_character(name).is_some() {
            return Err(code::NAME_TAKEN);
        }
        Ok(())
    }

    /// The potion is used as any other, but only the database completes it.
    fn start_rename(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) -> Result<(), u8> {
        let idx = usize::from(slot);
        let RenameInfo { serial, name, .. } = self.players[idx].m_Rename.clone();
        self.check_rename(slot, serial)?;
        if name.is_empty() {
            return Err(code::NO_NAME);
        }
        self.check_name(slot, &name)?;
        let tables = self.data_tables.clone().ok_or(code::NOT_RENAME_POTION)?;
        let effect = self.players[idx]
            .m_dbInven
            .GetPtrFromSerial(serial)
            .and_then(|item| tables.potion_row(item.m_wItemIndex))
            .and_then(|potion| tables.potion_effect_index(&potion.m_strEffCode))
            .and_then(|index| tables.potion_effect_row(index));
        if effect.is_none_or(|e| e.m_nTempEffectType != RENAME_EFFECT) {
            return Err(code::NOT_RENAME_POTION);
        }
        let used = self.try_potion(&tables, slot, slot, serial, out)?;
        let p = &mut self.players[idx];
        p.m_dbInven.m_pStorageList[usize::from(used.0)].m_bLock = true;
        p.m_Rename.running = Some(used);
        let user = &self.users[idx];
        self.m_DqsQueue.push(DqsRequest::RenameAvator {
            id_world: user.m_idWorld,
            account_serial: user.m_dwAccountSerial,
            avator_serial: self.players[idx].m_dwAvatorSerial,
            name,
        });
        Ok(())
    }

    /// Whether the potion with this effect works now: only on the way of `[7, 66]`.
    pub(crate) fn rename_is_ready(&self, slot: u16) -> bool {
        !self.players[usize::from(slot)].m_Rename.name.is_empty()
    }

    /// `Complete_RenameChar_DB_Update` (`.c:404700`).
    pub(crate) fn rename_done(
        &mut self,
        id_world: _CLID,
        avator_serial: u32,
        name: &str,
        ret_code: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if ret_code == DB_RET_OK {
            self.m_World.rename_character(avator_serial, name);
        }
        let slot = id_world.wIndex;
        let idx = usize::from(slot);
        let here = self.users.get(idx).is_some_and(|u| u.m_idWorld == id_world)
            && self.players[idx].m_dwAvatorSerial == avator_serial;
        if !here {
            return;
        }
        let p = &mut self.players[idx];
        let info = std::mem::take(&mut p.m_Rename);
        let Some((at, delay_type, delay)) = info.running else { return };
        p.m_dbInven.m_pStorageList[usize::from(at)].m_bLock = false;
        if ret_code != DB_RET_OK {
            Self::rename_result(slot, true, code::DATABASE, out);
            return;
        }
        let left = p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at, -1).map_or(0, |(_, left)| left);
        if let Some(next) = p.m_dwNextUseTime.get_mut(delay_type) {
            *next = delay;
        }
        p.m_wszAvatorName = name.to_string();
        out.push(Self::frame_for_slot(
            slot,
            zs_protocol::item_wire::_adjust_amount_inform_zocl {
                byStorageCode: STORAGE_POS_INVEN,
                wSerial: info.serial,
                dwNewDur: left as u32,
            }
            .encode(),
        ));
        // `[3, 61]`: index, serial and name to those around.
        let p = &self.players[idx];
        let mut body = slot.to_le_bytes().to_vec();
        body.extend(avator_serial.to_le_bytes());
        body.extend(name.bytes().take(16));
        body.resize(23, 0);
        out.extend(self.circle_report_for_map_pos(
            p.m_wMapIndex,
            p.m_wMapLayer,
            p.m_fCurPos,
            None,
            RfFrame::new(3, 61, body),
        ));
        // Party and guild know the old name, so the character leaves both.
        if self.is_party_mode(slot) {
            self.pc_PartyLeaveSelfRequest(slot, false, out);
        }
        if self.guild_of(slot).is_some() {
            self.pc_GuildSelfLeaveRequest(slot, out);
        }
        self.tell_buddies_the_name(slot, out);
        Self::rename_result(slot, true, 0, out);
    }
}
