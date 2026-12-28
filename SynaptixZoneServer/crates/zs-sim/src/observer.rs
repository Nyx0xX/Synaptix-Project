//! The observing game master (`m_bObserver`): nobody but another game master sees it, and nothing
//! can attack it.

#![allow(non_snake_case)]

use zs_protocol::init_wire::{_other_new_view_zocl, _player_destroy_zocl, float_to_short3};
use zs_world::PlayerBitset;

use crate::{CMainThread, ClientGateCommand};

/// From this grade on, a game master hides in the village of another race by itself.
const HIDES_ABROAD_DGR: u8 = 2;
const VILLAGES: i32 = 3;

impl CMainThread {
    /// `CGameObject::CircleReport` (`.c:165731`): who of `near` gets what `slot` does.
    pub(crate) fn audience(&self, slot: u16, near: PlayerBitset) -> PlayerBitset {
        if !self.players[usize::from(slot)].m_bObserver {
            return near;
        }
        let mut left = PlayerBitset::EMPTY;
        near.iter_slots().filter(|s| self.may_see(*s, slot)).for_each(|s| left.insert(s));
        left
    }

    /// `.c:101816`, `.c:101986`: `!m_bObserver || pDst->m_byUserDgr`.
    pub(crate) fn may_see(&self, viewer: u16, other: u16) -> bool {
        viewer == other
            || !self.players[usize::from(other)].m_bObserver
            || self.users[usize::from(viewer)].m_byUserDgr != 0
    }

    /// Whether monsters, traps, towers and animus overlook the player: `m_bObserver` or
    /// `GetStealth(1)` (`.c:135033`, `.c:137656`, `.c:144839`).
    pub(crate) fn is_unseen(&self, slot: u16) -> bool {
        self.players[usize::from(slot)].m_bObserver || self.is_hidden(slot, true)
    }

    /// Native: `CPlayer::mgr_tracing` (`.c:90959`).
    pub(crate) fn trace_as_observer(
        &mut self,
        slot: u16,
        on: bool,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if self.players[idx].m_bObserver == on {
            return false;
        }
        self.animus_return(slot, crate::animus::RETURN_BEATEN, out);
        let p = &self.players[idx];
        let gone = _player_destroy_zocl {
            wIndex: slot,
            dwSerial: p.m_dwAvatorSerial,
            byState: 0,
        };
        let recipients = self.current_aoi_for_slot(slot);
        out.push(ClientGateCommand::CircleReport { recipients, except_slot: Some(slot), frame: gone.encode() });
        self.players[idx].m_bObserver = on;
        self.SenseState(slot, out);
        let p = &self.players[idx];
        let view = _other_new_view_zocl {
            wIndex: slot,
            dwSerial: p.m_dwAvatorSerial,
            wEquipVer: p.m_wEquipVer,
            zPos: float_to_short3(p.m_fCurPos),
            byRaceCode: p.m_byRaceCode,
            byViewType: 0,
            dwStateFlag: p.m_dwLastState,
            dwStateFlagEx: self.player_state_flag_ex(p),
            wLastEffectCode: 0xFFFF,
            byColor: p.m_byBattleColor,
        };
        let recipients = self.current_aoi_for_slot(slot);
        out.push(ClientGateCommand::CircleReport { recipients, except_slot: Some(slot), frame: view.encode() });
        true
    }

    fn is_foreign_village(&self, slot: u16, map: u16) -> bool {
        let p = &self.players[usize::from(slot)];
        let village = self.maps.get(usize::from(map)).map_or(VILLAGES, |m| m.m_pMapSet.m_nRaceVillageCode);
        self.users[usize::from(slot)].m_byUserDgr >= HIDES_ABROAD_DGR
            && !p.m_bInGuildBattle
            && village < VILLAGES
            && i32::from(p.race_index()) != village
    }

    /// `CPlayer::OutOfMap` (`.c:52239`): on the way into the village of another race.
    pub(crate) fn hide_abroad(&mut self, slot: u16, map: u16, out: &mut Vec<ClientGateCommand>) {
        if map != self.players[usize::from(slot)].m_wMapIndex && self.is_foreign_village(slot, map) {
            self.trace_as_observer(slot, true, out);
        }
    }

    /// `.c:50340`: the same for a login there, before anybody saw the player.
    pub(crate) fn hide_abroad_at_login(&mut self, slot: u16) {
        if self.is_foreign_village(slot, self.players[usize::from(slot)].m_wMapIndex) {
            self.players[usize::from(slot)].m_bObserver = true;
        }
    }
}
