//! Small messages that keep the client's windows right: skill delays that are still running after
//! a new login, element tolerance, speed of the worn items, items above the level, party loot and
//! the mark of the race council.

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::frame::RfFrame;

use crate::{CMainThread, CPlayer, ClientGateCommand, _STORAGE_LIST_db_con};

/// Field of `[11, 35]` for the item tables 0-7 (`.c:111122-111180`).
const LEVEL_LIMIT_FIELD: [usize; 8] = [1, 2, 7, 4, 0, 6, 3, 5];

impl CPlayer {
    /// `m_fEquipSpeed` (`.c:54805-54850`).
    pub(crate) fn equip_speed(&self, tables: &zs_data::GameDataTables) -> f32 {
        self.m_dbEquip
            .m_pStorageList
            .iter()
            .take(7)
            .filter(|i| i.m_bLoad && i.m_byTableCode <= 6)
            .filter_map(|i| tables.equip_speed(i.m_byTableCode, i.m_wItemIndex))
            .product()
    }
}

impl CMainThread {
    fn send_inform(slot: u16, kind: (u8, u8), body: Vec<u8>, out: &mut Vec<ClientGateCommand>) {
        out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(kind.0, kind.1, body) });
    }

    /// `[3, 56]`, `[11, 20]` and `[3, 47]` when the player enters the world (`.c:50181`,
    /// `.c:50547`, `.c:50609`).
    pub(crate) fn informs_at_login(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let p = &mut self.players[usize::from(slot)];
        if let Some(saved) = p.m_SavedDelays.take() {
            p.m_AttDelay.restore(now, &saved);
        }
        Self::send_inform(slot, (3, 56), p.m_AttDelay.download(now), out);
        p.m_LastInforms = None;
        self.class_change_inform(slot, out);
        self.changed_informs(slot, out);
    }

    /// Every second (`.c:53735-53747`, `.c:54850`): tolerance, speed and the mark of the council
    /// (`.c:347940-347975`), when they changed.
    pub(crate) fn changed_informs(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        self.players[usize::from(slot)].m_AttDelay.clock = now;
        let tables = self.data_tables.as_deref();
        let p = &self.players[usize::from(slot)];
        let tol = p.tolerance(tables).map(|t| t as i16);
        let speed = tables.map_or(1.0, |t| p.equip_speed(t));
        let first = p.m_LastInforms.is_none();
        let (old_tol, old_speed, old_top) = p.m_LastInforms.unwrap_or(([0; 4], 1.0, false));
        if first || old_tol != tol {
            let body = tol.iter().flat_map(|t| t.to_le_bytes()).collect();
            Self::send_inform(slot, (11, 20), body, out);
        }
        if old_speed != speed {
            Self::send_inform(slot, (11, 13), speed.to_le_bytes().to_vec(), out);
        }
        let top = self.boss_type(&self.players[usize::from(slot)]).is_some();
        if old_top != top {
            Self::send_inform(slot, (3, 47), vec![u8::from(top)], out);
        }
        self.players[usize::from(slot)].m_LastInforms = Some((tol, speed, top));
    }

    /// Native: `SendMsg_EquipItemLevelLimit` (`.c:111122`): which worn items are too low now.
    pub(crate) fn equip_level_limit(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.as_deref() else { return };
        let p = &self.players[usize::from(slot)];
        let mut body = vec![0u8; 8];
        for item in p.m_dbEquip.m_pStorageList.iter().take(8).filter(|i| i.m_bLoad) {
            let limit = tables
                .equip_requirement(item.m_byTableCode, item.m_wItemIndex)
                .map_or(0, |r| r.m_nUpLevelLim);
            if limit > 0 && i32::from(p.m_byLevel) > limit {
                if let Some(field) = LEVEL_LIMIT_FIELD.get(usize::from(item.m_byTableCode)) {
                    body[*field] = 1;
                }
            }
        }
        Self::send_inform(slot, (11, 35), body, out);
    }

    /// `[16, 30]` to the whole party: who picked up what (`.c:105979`), when the box belongs to
    /// one of the party (native compares the party leader of the box, `.c:89682`).
    pub(crate) fn party_loot_inform(
        &self,
        slot: u16,
        owner: u32,
        item: &_STORAGE_LIST_db_con,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let members = self.party_members(slot);
        let ours = |m: &u16| self.players[usize::from(*m)].m_dwAvatorSerial == owner;
        if !members.iter().any(ours) {
            return;
        }
        let count = if IsOverLapItem(item.m_byTableCode) { item.m_dwDur as u8 } else { 1 };
        let mut body = self.players[usize::from(slot)].m_dwAvatorSerial.to_le_bytes().to_vec();
        body.push(item.m_byTableCode);
        body.extend(item.m_wItemIndex.to_le_bytes());
        body.push(count);
        for member in members {
            Self::send_inform(member, (16, 30), body.clone(), out);
        }
    }
}

#[cfg(test)]
mod tests {
    use crate::test_support::{bodies, fighter, flat_world, live_tables};
    use zs_protocol::WireMode;

    #[test]
    fn delays_survive_a_new_login_and_windows_follow_the_equipment() {
        let Some(tables) = live_tables() else { return };
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables));
        fighter(&mut sim, 0, 0, 1001, [10.0, 0.0, 20.0]);
        let mut out = Vec::new();
        sim.informs_at_login(0, &mut out);
        let empty = &bodies(&out, 0, (3, 56))[0];
        assert_eq!((empty.len(), empty[0], empty[70]), (130, 255, 255));
        assert_eq!(bodies(&out, 0, (11, 20))[0].len(), 8);
        assert!(bodies(&out, 0, (3, 47)).is_empty());

        assert!(sim.effect_delay_ok(0, 0, 7, 3));
        sim.set_attack_delay(0, 9_000.0);
        sim.changed_informs(0, &mut out);
        let extra = sim.players[0].extra_for_db();
        assert_eq!(extra.skill_delays, [(0, 7, 9_000)]);
        sim.players[0].m_AttDelay = Default::default();
        sim.players[0].load_extra(&extra);
        out.clear();
        sim.informs_at_login(0, &mut out);
        let body = &bodies(&out, 0, (3, 56))[0];
        assert_eq!(body[..7], [0, 7, 0, 0x28, 0x23, 0, 0]);
        assert_eq!(body[70..76], [0, 3, 0x28, 0x23, 0, 0]);
        assert!(!sim.effect_delay_ok(0, 0, 7, 3), "still running");

        out.clear();
        sim.equip_level_limit(0, &mut out);
        assert_eq!(bodies(&out, 0, (11, 35))[0].len(), 8);
        sim.players[0].m_LastInforms = Some(([5; 4], 0.5, true));
        out.clear();
        sim.changed_informs(0, &mut out);
        assert_eq!(bodies(&out, 0, (11, 13))[0].len(), 4);
        assert_eq!(bodies(&out, 0, (3, 47))[0][..], [0]);
    }
}
