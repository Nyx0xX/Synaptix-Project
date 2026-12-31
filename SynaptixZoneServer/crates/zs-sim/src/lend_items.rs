//! Items that run out: `LendItemMng` / `LendItemSheet`, and charms that only work at some hours
//! of the day: `TimeLimitJadeMng`.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `LendItemSheet::CheckTime` (`.c:332201`), called from `CPlayer::Loop` (`.c:53661`)
//! - `CPlayer::SendMsg_LendItemTimeExpired` (`.c:111188`), `[7, 71]`
//! - `TimeItem::FindTimeRec` (`.c:332669`), table `TimerItem.dat`
//! - `m_byCsMethod` 1 counts only while the character is online: the database keeps the rest
//!   (`.c:184330`, `.c:122029`). Method 2 is a fixed end.
//! - `TimeLimitJade::CheckStartTime` / `CheckEndTime` (`.c:449117-449240`)

use zs_data::GameDataTables;
use zs_protocol::frame::RfFrame;

use crate::inventory::{
    CLOAK_PART, STORAGE_POS_ANIMUS, STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_FORCE,
    STORAGE_POS_INVEN, STORAGE_POS_EXT_TRUNK, STORAGE_POS_TRUNK, _STORAGE_LIST_db_con,
};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Runs out only while the character is online.
pub const LEND_ONLINE: u8 = 1;

/// Stored rests are play time, far below any end time. Rows written before the rest was stored
/// hold the end time itself.
const OLDEST_END_TIME: u32 = 1_000_000_000;

/// `(m_byCsMethod, m_dwT)` of a new item.
pub(crate) fn new_limit(tables: Option<&GameDataTables>, table: u8, index: u16) -> (u8, u32) {
    tables.and_then(|t| t.item_time_limit(table, index)).map_or((0, 0), |(method, seconds)| {
        (method, zs_db::current_unix_u32().saturating_add(seconds))
    })
}

/// What the database keeps for an item.
pub(crate) fn stored_time(method: u8, until: u32, now: u32) -> u32 {
    if method == LEND_ONLINE { until.saturating_sub(now) } else { until }
}

/// The end time of an item that comes from the database.
pub(crate) fn loaded_time(method: u8, stored: u32, now: u32) -> u32 {
    if method == LEND_ONLINE && stored < OLDEST_END_TIME { now.saturating_add(stored) } else { stored }
}

/// Whether a charm with a start hour works now. The span may go past midnight.
pub fn charm_hours_active(start_hour: i32, minutes: i32, second_of_day: u32) -> bool {
    if start_hour < 0 {
        return true;
    }
    let day = 24 * 3600;
    let since = (second_of_day as i32 - start_hour * 3600).rem_euclid(day);
    since < minutes.saturating_mul(60)
}

impl CPlayer {
    /// The first item that ran out: storage, slot and serial.
    fn expired_item(&self, now: u32) -> Option<(u8, u8, u16)> {
        let over = |it: &&_STORAGE_LIST_db_con| it.m_bLoad && it.m_byCsMethod != 0 && it.m_dwT <= now;
        [
            (STORAGE_POS_INVEN, &self.m_dbInven),
            (STORAGE_POS_EQUIP, &self.m_dbEquip),
            (STORAGE_POS_EMBELLISH, &self.m_dbEmbellish),
            (STORAGE_POS_FORCE, &self.m_dbForce),
            (STORAGE_POS_ANIMUS, &self.m_dbAnimus),
            (STORAGE_POS_TRUNK, &self.m_Trunk.m_dbTrunk),
            (STORAGE_POS_EXT_TRUNK, &self.m_Trunk.m_dbExtTrunk),
        ]
        .into_iter()
        .find_map(|(code, list)| {
            let it = list.m_pStorageList.iter().find(over)?;
            Some((code, it.m_byStorageIndex, it.m_wSerial))
        })
    }
}

impl CMainThread {
    /// Deletes every item that ran out, and follows the hours of timed charms. Once per second.
    pub(crate) fn tick_lend_items(&mut self, now: u32, hour: u8, out: &mut Vec<ClientGateCommand>) {
        let new_hour = std::mem::replace(&mut self.m_byCharmHour, hour) != hour;
        for slot in 0..self.players.len() as u16 {
            let idx = usize::from(slot);
            if !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
                continue;
            }
            let mut changed = new_hour;
            let mount = self.players[idx].m_Mount.as_ref();
            if mount.is_some_and(|m| m.m_byCsMethod != 0 && m.m_dwT <= now) {
                self.dismount(slot, out);
                self.players[idx].m_Mount = None;
                self.send_mount_state(slot, out);
                tracing::info!(slot, "time limited mount ran out");
                changed = true;
            }
            while let Some((code, at, serial)) = self.players[idx].expired_item(now) {
                let mut body = vec![code];
                body.extend(serial.to_le_bytes());
                out.push(Self::frame_for_slot(slot, RfFrame::new(7, 71, body)));
                if code == STORAGE_POS_ANIMUS && self.animus[idx].m_wItemSerial == serial {
                    self.animus_return(slot, crate::animus::RETURN_ORDERED, out);
                }
                if self.players[idx].Emb_DelStorage(code, at).is_none() {
                    break;
                }
                tracing::info!(slot, code, serial, "time limited item ran out");
                changed = true;
                if code == STORAGE_POS_EQUIP {
                    let p = &mut self.players[idx];
                    p.m_wEquipVer = p.m_wEquipVer.wrapping_add(1).max(1);
                    self.SendMsg_EquipPartChange(slot, at, out);
                    if at == CLOAK_PART {
                        self.break_cloak_booster(slot, out);
                    }
                }
            }
            if changed {
                self.refresh_vitals_after_equip_change(slot, out);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use zs_protocol::WireMode;

    use super::*;
    use crate::test_support::{bodies, fighter, flat_world, live_tables};

    #[test]
    fn play_time_is_kept_as_a_rest() {
        assert_eq!(stored_time(1, 1_700_000_500, 1_700_000_000), 500);
        assert_eq!(loaded_time(1, 500, 1_800_000_000), 1_800_000_500);
        assert_eq!(loaded_time(1, 1_700_000_500, 1_800_000_000), 1_700_000_500);
        assert_eq!(stored_time(2, 1_700_000_500, 1_700_000_000), 1_700_000_500);
        assert_eq!(loaded_time(2, 1_700_000_500, 1_800_000_000), 1_700_000_500);
    }

    #[test]
    fn evening_charm_works_past_midnight() {
        let at = |h: u32, m: u32| charm_hours_active(18, 420, h * 3600 + m * 60);
        assert!(!at(17, 59));
        assert!(at(18, 0) && at(23, 59) && at(0, 59));
        assert!(!at(1, 0));
        assert!(charm_hours_active(-1, -1, 0));
    }

    #[test]
    fn worn_and_bag_items_disappear_when_their_time_is_over() {
        let mut sim = flat_world(WireMode::Vanilla415, live_tables());
        fighter(&mut sim, 0, 0, 1000, [0.0; 3]);
        let item = |table, serial, until| _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: table,
            m_wSerial: serial,
            m_dwDur: 1,
            m_byCsMethod: 2,
            m_dwT: until,
            ..Default::default()
        };
        let p = &mut sim.players[0];
        p.m_dbEquip.m_pStorageList[4] = _STORAGE_LIST_db_con { m_byStorageIndex: 4, ..item(4, 11, 100) };
        p.Emb_AddInven(item(18, 12, 101));
        p.Emb_AddInven(item(18, 13, 500));
        let mut out = Vec::new();
        sim.tick_lend_items(101, 0, &mut out);
        assert_eq!(bodies(&out, 0, (7, 71)), [vec![0, 12, 0], vec![1, 11, 0]]);
        let p = &sim.players[0];
        assert!(!p.m_dbEquip.m_pStorageList[4].m_bLoad);
        let left: Vec<u16> =
            p.m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).map(|i| i.m_wSerial).collect();
        assert_eq!(left, [13]);
    }

    #[test]
    fn new_items_with_a_timer_row_get_their_end_time() {
        let Some(tables) = live_tables() else { return };
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables));
        fighter(&mut sim, 0, 0, 1000, [0.0; 3]);
        sim.players[0].m_byBagNum = 5;
        let now = zs_db::current_unix_u32();
        assert_eq!(sim.dev_loot_item(0, "ircsa29", 1, None, 0, &mut Vec::new()), 1);
        let limit = sim.data_tables.as_ref().and_then(|t| t.craft.time_limit("ircsa29"));
        let item = &sim.players[0].m_dbInven.m_pStorageList[0];
        match limit {
            Some((method, seconds)) => {
                assert_eq!(item.m_byCsMethod, method);
                assert!(item.m_dwT.abs_diff(now + seconds) < 5);
            }
            None => assert_eq!((item.m_byCsMethod, item.m_dwT), (0, 0)),
        }
    }
}
