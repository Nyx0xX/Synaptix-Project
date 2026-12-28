//! Action points and the golden box event.
//!
//! Native: `CActionPointSystemMgr` (`.c:459954-460306`) and `CGoldenBoxItemMgr`
//! (`.c:460308-461850`). The end dates in the shipped files are over, so both rest until the files
//! get new dates or an operator starts them.

use zs_data::ini::EventTimes;
use zs_db::PersistedGoldenBox;
use zs_protocol::frame::RfFrame;

use crate::cash_shop::unix_of;
use crate::inventory::_STORAGE_LIST_db_con;
use crate::{CMainThread, ClientGateCommand};

/// The three kinds of action points.
pub(crate) const POINT_PROCESS: usize = 0;
pub(crate) const POINT_HUNT: usize = 1;
pub(crate) const POINT_GOLD: usize = 2;

const RUNS: u8 = 2;
/// `byBoxType` of `[13, 149]`.
pub(crate) const BOX_BOUGHT: u8 = 1;
pub(crate) const BOX_STARTER: u8 = 2;
pub(crate) const BOX_PICKED_UP: u8 = 3;
pub(crate) const BOX_MINED: u8 = 4;
pub(crate) const BOX_COMBINED: u8 = 5;

/// An event with a begin and an end: 0 off, 1 waits, 2 runs, 3 over.
#[derive(Debug, Clone, Copy, Default)]
struct TimedEvent {
    status: u8,
    times: [i64; 2],
}

impl TimedEvent {
    /// `over`: the status after the end (`Check_Load_Event_Status` gives 0, the golden box 3).
    fn new(ini: &EventTimes, now: i64, over: u8) -> Self {
        let (Some(begin), Some(end)) = (unix_of(ini.times[0]), unix_of(ini.times[1])) else {
            return Self::default();
        };
        let status = match now {
            _ if !ini.in_use => 0,
            _ if now >= end => over,
            _ if now < begin => 1,
            _ => RUNS,
        };
        Self { status, times: [begin, end] }
    }

    fn step(&mut self, now: i64) {
        self.status = match self.status {
            1 if now >= self.times[0] => RUNS,
            RUNS if now >= self.times[1] => 3,
            same => same,
        };
    }
}

/// What comes out of one kind of golden ore: item, number left and chance of 10000.
type BoxGoods = Vec<((u8, u16), u16, u32)>;

#[derive(Debug, Clone, Default)]
pub struct EventPoints {
    points: [TimedEvent; 3],
    resets: [bool; 3],
    golden: TimedEvent,
    /// Golden ore: index, how many are left to dig up, and its goods.
    boxes: Vec<(u16, u16, BoxGoods)>,
    /// Gifts for new characters: how many are left, how many come each midnight, and the items.
    starter: (u32, u32, Vec<(u8, u16)>),
    /// `m_bGoldBoxConsumable`: the race leader may buy one box after each war.
    pub(crate) leader_box: bool,
}

impl EventPoints {
    pub(crate) fn golden_runs(&self) -> bool {
        self.golden.status == RUNS
    }

    pub(crate) fn points_run(&self, kind: usize) -> bool {
        self.points[kind].status == RUNS
    }

    pub(crate) fn step(&mut self, now: i64) {
        self.points.iter_mut().for_each(|e| e.step(now));
        self.golden.step(now);
    }

    pub(crate) fn midnight(&mut self) {
        self.starter.0 = self.starter.0.saturating_add(self.starter.1);
    }

    pub(crate) fn for_db(&self) -> PersistedGoldenBox {
        PersistedGoldenBox {
            begin: self.golden.times[0],
            starter: self.starter.0,
            left: self.boxes.iter().map(|b| b.1).collect(),
            goods: self.boxes.iter().map(|b| b.2.iter().map(|g| (g.1, g.2)).collect()).collect(),
            leader_box: self.leader_box,
        }
    }

    pub(crate) fn load(&mut self, db: &PersistedGoldenBox) {
        self.leader_box = db.leader_box;
        // Counts of another event, or of changed lists, are of no use.
        let same = db.begin == self.golden.times[0]
            && db.left.len() == self.boxes.len()
            && db.goods.iter().zip(&self.boxes).all(|(d, b)| d.len() == b.2.len());
        if !same || db.goods.len() != self.boxes.len() {
            return;
        }
        self.starter.0 = db.starter;
        for (own, (left, goods)) in self.boxes.iter_mut().zip(db.left.iter().zip(&db.goods)) {
            own.1 = *left;
            for (good, stored) in own.2.iter_mut().zip(goods) {
                (good.1, good.2) = *stored;
            }
        }
    }

    /// `BoxItemOpen` (`.c:461305`) with `RateCheck`: the chance of goods that ran out is shared by
    /// the others.
    pub(crate) fn open_golden_ore(&mut self, ore: u16, roll: u32) -> Option<(u8, u16)> {
        // An unknown golden ore opens like the first kind (`.c:88503`).
        let at = self.boxes.iter().position(|b| b.0 == ore).unwrap_or(0);
        let goods = &mut self.boxes.get_mut(at)?.2;
        let mut lost = 0;
        for good in goods.iter_mut().filter(|g| g.1 == 0) {
            lost += std::mem::take(&mut good.2);
        }
        let left = goods.iter().filter(|g| g.1 > 0).count() as u32;
        let more = lost.checked_div(left).unwrap_or(0);
        for good in goods.iter_mut().filter(|g| g.2 > 0) {
            good.2 += more;
        }
        let mut sum = 0;
        let hit = goods.iter_mut().find(|good| {
            sum += good.2;
            good.1 > 0 && roll < sum
        })?;
        hit.1 -= 1;
        Some(hit.0)
    }
}

/// `BoxItemOpenEffectType` (`.c:461702`): the picture of an opened box, and whether everybody
/// hears of it.
fn open_effect(used: &str, new: &str) -> u8 {
    match (used, new) {
        ("bxgol01", _) => 9,
        ("bxgol02" | "bxgol05", _) => 10,
        ("bxgol03", _) => 11,
        ("iogld01", "iygld01" | "iygld02") => 8,
        ("iogld02", _) => 12,
        ("bxgol04", "iygld11") => 6,
        ("bxgol04", "iygld12") => 7,
        _ => 0,
    }
}

impl CMainThread {
    pub(crate) fn load_event_points(&mut self, now: u32) {
        let (Some(tables), now) = (self.data_tables.clone(), i64::from(now)) else { return };
        self.m_Economy.ore_base = tables.ore_base_rate;
        let ini = &tables.point_events;
        let find = |code: &String| {
            tables.get_item_proto_by_code(code).map(|p| (p.table_code, p.item_index))
        };
        self.m_EventPoints = EventPoints {
            points: std::array::from_fn(|i| TimedEvent::new(&ini.points[i].0, now, 0)),
            resets: std::array::from_fn(|i| ini.points[i].1),
            golden: TimedEvent::new(&ini.golden, now, 3),
            boxes: ini
                .boxes
                .iter()
                .filter_map(|(code, most, goods)| {
                    let goods = goods.iter().filter_map(|(c, n, r)| Some((find(c)?, *n, *r)));
                    Some((find(code)?.1, *most, goods.collect()))
                })
                .collect(),
            starter: (
                ini.starter,
                if ini.starter <= 2 { ini.starter } else { 0 },
                ini.starter_codes.iter().filter_map(find).collect(),
            ),
            leader_box: false,
        };
    }

    /// `[11, 36]`.
    pub(crate) fn set_action_point(
        &mut self,
        slot: u16,
        kind: usize,
        points: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.players[usize::from(slot)].m_dwActionPoint[kind] = points;
        let mut body = vec![kind as u8];
        body.extend(points.to_le_bytes());
        out.push(Self::frame_for_slot(slot, RfFrame::new(11, 36, body)));
    }

    /// Points for a deed, while the event of the kind runs. `false`: it does not.
    pub(crate) fn add_action_point(
        &mut self,
        slot: u16,
        kind: usize,
        points: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        if !self.m_EventPoints.points_run(kind) {
            return false;
        }
        let now = self.players[usize::from(slot)].m_dwActionPoint[kind];
        self.set_action_point(slot, kind, now.saturating_add(points), out);
        true
    }

    /// `[11, 37]` at login (`.c:50721`).
    pub(crate) fn action_points_at_login(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let points = self.players[usize::from(slot)].m_dwActionPoint;
        let body: Vec<u8> = points.iter().flat_map(|p| p.to_le_bytes()).collect();
        out.push(Self::frame_for_slot(slot, RfFrame::new(11, 37, body)));
    }

    /// Points of an event that is over are taken away when its file says so (`.c:53957`).
    pub(crate) fn reset_action_points(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        for kind in 0..3 {
            let events = &self.m_EventPoints;
            if events.resets[kind]
                && matches!(events.points[kind].status, 0 | 3)
                && self.players[usize::from(slot)].m_dwActionPoint[kind] > 0
            {
                self.set_action_point(slot, kind, 0, out);
            }
        }
    }

    /// `[13, 149]` to everybody: somebody got something golden (`.c:111386`).
    pub(crate) fn tell_golden_box(
        &self,
        slot: u16,
        kind: u8,
        item: &_STORAGE_LIST_db_con,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.broadcast_all_online(self.golden_box_frame(149, slot, kind, item), out);
    }

    fn golden_box_frame(&self, op: u8, slot: u16, kind: u8, item: &_STORAGE_LIST_db_con) -> RfFrame {
        let p = &self.players[usize::from(slot)];
        let mut body = vec![kind, item.m_byTableCode];
        body.extend(item.m_wItemIndex.to_le_bytes());
        body.push(item.m_dwDur as u8);
        body.extend(p.m_dwAvatorSerial.to_le_bytes());
        body.extend(p.m_wszAvatorName.bytes().take(16));
        body.resize(26, 0);
        RfFrame::new(13, op, body)
    }

    /// After a box was opened while the event runs (`.c:88676-88710`): a rare find is told to
    /// everybody, others only to the player.
    pub(crate) fn golden_box_opened(
        &self,
        slot: u16,
        used: &str,
        item: &_STORAGE_LIST_db_con,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(tables) = self.data_tables.as_deref() else { return };
        let Some(new) = tables.item_code(item.m_byTableCode, item.m_wItemIndex) else { return };
        if !self.m_EventPoints.golden_runs() {
            return;
        }
        let kind = open_effect(used, &new);
        if matches!(kind, 6 | 8) {
            self.tell_golden_box(slot, kind, item, out);
        } else {
            let frame = self.golden_box_frame(149, slot, kind, item);
            out.push(Self::frame_for_slot(slot, frame));
        }
    }

    /// `.c:100674-100705`: while the event runs a dig can bring golden ore instead.
    pub(crate) fn dig_golden_ore(&mut self) -> Option<u16> {
        if !self.m_EventPoints.golden_runs() {
            return None;
        }
        let tables = self.data_tables.clone()?;
        for i in 0..self.m_EventPoints.boxes.len() {
            let (ore, left, _) = &self.m_EventPoints.boxes[i];
            let need = tables.ore_probability(*ore)?;
            let roll = self.m_CombatRng.next_range_u32(6_000) + 1;
            if need > 0 && need <= roll && *left > 0 {
                return Some(*ore);
            }
        }
        None
    }

    pub(crate) fn golden_ore_dug(&mut self, ore: u16) {
        if let Some(found) = self.m_EventPoints.boxes.iter_mut().find(|b| b.0 == ore) {
            found.1 = found.1.saturating_sub(1);
        }
    }

    /// A new character gets the starter boxes (`.c:50614-50635`).
    pub(crate) fn give_starter_boxes(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if !self.m_EventPoints.golden_runs() || self.m_EventPoints.starter.0 == 0 {
            return;
        }
        let mut given = false;
        for (table, index) in self.m_EventPoints.starter.2.clone() {
            if !self.has_bag_room(slot) {
                break;
            }
            self.give_full_item(slot, (table, index, 1), 10, crate::crafting::FANFARE_BOX, out);
            let bag = &self.players[usize::from(slot)].m_dbInven;
            let item = bag.m_pStorageList.iter().rev().find(|i| {
                i.m_bLoad && (i.m_byTableCode, i.m_wItemIndex) == (table, index)
            });
            if let Some(item) = item.cloned() {
                self.tell_golden_box(slot, BOX_STARTER, &item, out);
                given = true;
            }
        }
        if given {
            self.m_EventPoints.starter.0 -= 1;
        }
    }

    fn has_bag_room(&self, slot: u16) -> bool {
        let p = &self.players[usize::from(slot)];
        p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity()).is_some()
    }

    /// `%event <process|hunt|gold|goldenbox> <start|stop> [minutes]`.
    pub(crate) fn gm_point_event(&mut self, args: &[&str], now: u32) -> bool {
        let events = &mut self.m_EventPoints;
        let event = match args.first().map(|a| a.to_ascii_lowercase()).as_deref() {
            Some("process") => &mut events.points[POINT_PROCESS],
            Some("hunt") => &mut events.points[POINT_HUNT],
            Some("gold") => &mut events.points[POINT_GOLD],
            Some("goldenbox") => &mut events.golden,
            _ => return false,
        };
        let minutes = args.get(2).and_then(|a| a.parse::<u32>().ok()).unwrap_or(60).clamp(1, 10_080);
        match args.get(1).copied() {
            Some("start") => {
                let now = i64::from(now);
                // The counts in the database belong to the begin in the file.
                *event = TimedEvent { status: RUNS, times: [event.times[0], now + i64::from(minutes) * 60] };
            }
            Some("stop") => event.status = 3,
            _ => return false,
        }
        if event.status == RUNS && args[0].eq_ignore_ascii_case("goldenbox") {
            events.leader_box = true;
        }
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn goods_that_ran_out_give_their_chance_to_the_others() {
        let mut events = EventPoints {
            boxes: vec![(7, 5, vec![((1, 1), 1, 6_000), ((1, 2), 3, 2_000), ((1, 3), 3, 2_000)])],
            ..Default::default()
        };
        assert_eq!(events.open_golden_ore(7, 5_999), Some((1, 1)));
        assert_eq!(events.open_golden_ore(7, 4_999), Some((1, 2)), "2000 + 3000");
        assert_eq!(events.open_golden_ore(7, 5_000), Some((1, 3)));
        assert_eq!(events.boxes[0].2.iter().map(|g| g.1).collect::<Vec<_>>(), [0, 2, 2]);
    }
}
