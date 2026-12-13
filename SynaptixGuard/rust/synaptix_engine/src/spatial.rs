use std::collections::HashMap;
use std::sync::Mutex;
use core::sync::atomic::Ordering;

use crate::stats::{SPATIAL_QUERIES, SPATIAL_SECTORS_SCANNED, SPATIAL_SECTORS_SKIPPED};

pub const MAX_PLAYERS: usize = 2532;

#[derive(Clone, Copy, Default)]
struct PlayerMeta {
    active: bool,
    map_ptr: usize,
    layer: u16,
    sector: u32,
    obj_ptr: usize,
    obj_serial: u32,
    user_dgr: u8,
}

struct LayerGrid {
    sectors: Vec<Vec<u16>>,
    non_empty_bits: Vec<u64>,
}

impl LayerGrid {
    fn new(initial_sectors: usize) -> Self {
        let cap = initial_sectors.max(64);
        let words = (cap + 63) / 64;
        Self {
            sectors: vec![Vec::new(); cap],
            non_empty_bits: vec![0u64; words],
        }
    }

    fn ensure_sector(&mut self, sector: usize) {
        if sector >= self.sectors.len() {
            let new_len = (sector + 1).next_power_of_two().max(64);
            self.sectors.resize_with(new_len, Vec::new);
            let new_words = (new_len + 63) / 64;
            if new_words > self.non_empty_bits.len() {
                self.non_empty_bits.resize(new_words, 0);
            }
        }
    }

    #[inline]
    fn insert(&mut self, sector: usize, player_idx: u16) {
        self.ensure_sector(sector);
        let list = &mut self.sectors[sector];
        if !list.contains(&player_idx) {
            list.push(player_idx);
        }
        self.non_empty_bits[sector >> 6] |= 1u64 << (sector & 63);
    }

    #[inline]
    fn remove(&mut self, sector: usize, player_idx: u16) {
        if sector >= self.sectors.len() {
            return;
        }
        let list = &mut self.sectors[sector];
        if let Some(pos) = list.iter().position(|&id| id == player_idx) {
            list.swap_remove(pos);
        }
        if list.is_empty() {
            self.non_empty_bits[sector >> 6] &= !(1u64 << (sector & 63));
        }
    }
}

struct SpatialMirror {
    players: Vec<PlayerMeta>,
    grids: HashMap<(usize, u16), LayerGrid>,
}

impl SpatialMirror {
    fn new() -> Self {
        Self {
            players: vec![PlayerMeta::default(); MAX_PLAYERS],
            grids: HashMap::with_capacity(64),
        }
    }

    #[inline]
    fn remove_existing(&mut self, idx: usize) {
        let meta = &mut self.players[idx];
        if !meta.active {
            return;
        }
        if let Some(grid) = self.grids.get_mut(&(meta.map_ptr, meta.layer)) {
            grid.remove(meta.sector as usize, idx as u16);
        }
        meta.active = false;
    }

    fn enter(
        &mut self,
        map_ptr: usize,
        layer: u16,
        sector: u32,
        player_idx: u16,
        obj_ptr: usize,
        obj_serial: u32,
    ) {
        let idx = player_idx as usize;
        if idx >= MAX_PLAYERS || map_ptr == 0 || sector == u32::MAX {
            return;
        }

        self.remove_existing(idx);

        let grid = self
            .grids
            .entry((map_ptr, layer))
            .or_insert_with(|| LayerGrid::new((sector as usize + 1).max(512)));
        grid.insert(sector as usize, player_idx);

        self.players[idx] = PlayerMeta {
            active: true,
            map_ptr,
            layer,
            sector,
            obj_ptr,
            obj_serial,
            user_dgr: 0,
        };
    }

    fn exit(&mut self, map_ptr: usize, layer: u16, sector: u32, player_idx: u16) {
        let idx = player_idx as usize;
        if idx >= MAX_PLAYERS {
            return;
        }
        if map_ptr != 0 && sector != u32::MAX {
            if let Some(grid) = self.grids.get_mut(&(map_ptr, layer)) {
                grid.remove(sector as usize, player_idx);
            }
        }
        if self.players[idx].active {
            if let Some(prev_grid) = self
                .grids
                .get_mut(&(self.players[idx].map_ptr, self.players[idx].layer))
            {
                prev_grid.remove(self.players[idx].sector as usize, player_idx);
            }
            self.players[idx].active = false;
        }
    }

    fn move_sector(
        &mut self,
        map_ptr: usize,
        layer: u16,
        old_sector: u32,
        new_sector: u32,
        player_idx: u16,
        obj_ptr: usize,
        obj_serial: u32,
    ) {
        let idx = player_idx as usize;
        if idx >= MAX_PLAYERS || map_ptr == 0 || new_sector == u32::MAX {
            return;
        }

        if let Some(grid) = self.grids.get_mut(&(map_ptr, layer)) {
            if old_sector != u32::MAX {
                grid.remove(old_sector as usize, player_idx);
            }
        }

        let prev = self.players[idx];
        if prev.active && (prev.map_ptr != map_ptr || prev.layer != layer || prev.sector != old_sector)
        {
            if let Some(prev_grid) = self.grids.get_mut(&(prev.map_ptr, prev.layer)) {
                prev_grid.remove(prev.sector as usize, player_idx);
            }
        }

        let grid = self
            .grids
            .entry((map_ptr, layer))
            .or_insert_with(|| LayerGrid::new((new_sector as usize + 1).max(512)));
        grid.insert(new_sector as usize, player_idx);

        self.players[idx] = PlayerMeta {
            active: true,
            map_ptr,
            layer,
            sector: new_sector,
            obj_ptr: if obj_ptr != 0 { obj_ptr } else { prev.obj_ptr },
            obj_serial: if obj_serial != 0 { obj_serial } else { prev.obj_serial },
            user_dgr: prev.user_dgr,
        };
    }

    fn set_user_dgr(&mut self, player_idx: u16, user_dgr: u8) {
        let idx = player_idx as usize;
        if idx < MAX_PLAYERS {
            self.players[idx].user_dgr = user_dgr;
        }
    }

    #[allow(clippy::too_many_arguments)]
    unsafe fn query_rect(
        &self,
        map_ptr: usize,
        layer: u16,
        start_x: i32,
        start_y: i32,
        end_x: i32,
        end_y: i32,
        sec_width: i32,
        self_player_index: i32,
        pass_serial: u32,
        observer_only: u8,
        out_indices: *mut u16,
        max_out: u32,
    ) -> u32 {
        if out_indices.is_null() || max_out == 0 || sec_width <= 0 || start_x > end_x || start_y > end_y {
            return 0;
        }

        let Some(grid) = self.grids.get(&(map_ptr, layer)) else {
            return 0;
        };

        let mut count = 0u32;
        let mut scanned = 0u64;
        let mut skipped = 0u64;
        let max_sectors = grid.sectors.len();

        for h in start_y..=end_y {
            if h < 0 {
                continue;
            }
            let row_start = (h as usize).saturating_mul(sec_width as usize) + (start_x.max(0) as usize);
            let row_end = (h as usize).saturating_mul(sec_width as usize) + (end_x.max(0) as usize);
            if row_start >= max_sectors {
                break;
            }
            let clamped_end = row_end.min(max_sectors - 1);
            let total_in_row = (clamped_end - row_start + 1) as u64;

            let first_word = row_start >> 6;
            let last_word = clamped_end >> 6;
            let mut non_empty_in_row = 0u64;

            for w_idx in first_word..=last_word {
                let mut word = *grid.non_empty_bits.get_unchecked(w_idx);
                if w_idx == first_word {
                    let lo_bit = row_start & 63;
                    word &= !0u64 << lo_bit;
                }
                if w_idx == last_word {
                    let hi_bit = clamped_end & 63;
                    if hi_bit < 63 {
                        word &= (1u64 << (hi_bit + 1)) - 1;
                    }
                }

                while word != 0 {
                    let bit = word.trailing_zeros() as usize;
                    word &= word - 1;
                    non_empty_in_row += 1;

                    let sec_idx = (w_idx << 6) + bit;
                    let list = grid.sectors.get_unchecked(sec_idx);
                    for &p_idx in list {
                        if p_idx as i32 == self_player_index {
                            continue;
                        }
                        let meta = self.players.get_unchecked(p_idx as usize);
                        if pass_serial != 0 && meta.obj_serial == pass_serial {
                            continue;
                        }
                        if observer_only != 0 && meta.user_dgr == 0 {
                            continue;
                        }
                        if count < max_out {
                            *out_indices.add(count as usize) = p_idx;
                            count += 1;
                        }
                    }
                }
            }

            scanned += non_empty_in_row;
            skipped += total_in_row.saturating_sub(non_empty_in_row);
        }

        SPATIAL_QUERIES.fetch_add(1, Ordering::Relaxed);
        SPATIAL_SECTORS_SCANNED.fetch_add(scanned, Ordering::Relaxed);
        SPATIAL_SECTORS_SKIPPED.fetch_add(skipped, Ordering::Relaxed);
        count
    }
}

static MIRROR: Mutex<Option<SpatialMirror>> = Mutex::new(None);

pub fn init_mirror() {
    if let Ok(mut guard) = MIRROR.lock() {
        *guard = Some(SpatialMirror::new());
    }
}

pub fn shutdown_mirror() {
    if let Ok(mut guard) = MIRROR.lock() {
        *guard = None;
    }
}

pub fn sector_enter(
    map_ptr: usize,
    layer: u16,
    sector: u32,
    player_idx: u16,
    obj_ptr: usize,
    obj_serial: u32,
) {
    if let Ok(mut guard) = MIRROR.lock() {
        let mirror = guard.get_or_insert_with(SpatialMirror::new);
        mirror.enter(map_ptr, layer, sector, player_idx, obj_ptr, obj_serial);
    }
}

#[allow(dead_code)]
pub fn set_player_user_dgr(player_idx: u16, user_dgr: u8) {
    if let Ok(mut guard) = MIRROR.lock() {
        let mirror = guard.get_or_insert_with(SpatialMirror::new);
        mirror.set_user_dgr(player_idx, user_dgr);
    }
}

pub fn sector_exit(map_ptr: usize, layer: u16, sector: u32, player_idx: u16) {
    if let Ok(mut guard) = MIRROR.lock() {
        if let Some(mirror) = guard.as_mut() {
            mirror.exit(map_ptr, layer, sector, player_idx);
        }
    }
}

pub fn sector_move(
    map_ptr: usize,
    layer: u16,
    old_sector: u32,
    new_sector: u32,
    player_idx: u16,
    obj_ptr: usize,
    obj_serial: u32,
) {
    if let Ok(mut guard) = MIRROR.lock() {
        let mirror = guard.get_or_insert_with(SpatialMirror::new);
        mirror.move_sector(map_ptr, layer, old_sector, new_sector, player_idx, obj_ptr, obj_serial);
    }
}

#[allow(clippy::too_many_arguments)]
pub unsafe fn query_rect_players(
    map_ptr: usize,
    layer: u16,
    start_x: i32,
    start_y: i32,
    end_x: i32,
    end_y: i32,
    sec_width: i32,
    self_player_index: i32,
    pass_serial: u32,
    observer_only: u8,
    out_indices: *mut u16,
    max_out: u32,
) -> u32 {
    if let Ok(guard) = MIRROR.lock() {
        if let Some(mirror) = guard.as_ref() {
            return mirror.query_rect(
                map_ptr,
                layer,
                start_x,
                start_y,
                end_x,
                end_y,
                sec_width,
                self_player_index,
                pass_serial,
                observer_only,
                out_indices,
                max_out,
            );
        }
    }
    0
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bitset_rect_query_filters_and_updates_accurately() {
        let mut m = SpatialMirror::new();
        let map = 0x1000usize;
        m.enter(map, 0, 125, 10, 0, 1001); // (x=5, y=2) on width=60
        m.enter(map, 0, 126, 11, 0, 1002); // (x=6, y=2)
        m.enter(map, 0, 500, 12, 0, 1003); // outside query rect

        let mut out = [0u16; 32];
        let n = unsafe {
            m.query_rect(map, 0, 4, 1, 7, 3, 60, 10, 0, 0, out.as_mut_ptr(), 32)
        };
        assert_eq!(n, 1);
        assert_eq!(out[0], 11);

        // Test pass_serial filtering
        let n2 = unsafe {
            m.query_rect(map, 0, 4, 1, 7, 3, 60, -1, 1002, 0, out.as_mut_ptr(), 32)
        };
        assert_eq!(n2, 1);
        assert_eq!(out[0], 10);

        // Move player 12 into rect
        m.move_sector(map, 0, 500, 185, 12, 0, 1003); // (x=5, y=3)
        let n3 = unsafe {
            m.query_rect(map, 0, 4, 1, 7, 3, 60, -1, 0, 0, out.as_mut_ptr(), 32)
        };
        assert_eq!(n3, 3);

        // Test observer_only filtering via stored user_dgr (no raw obj_ptr deref)
        m.set_user_dgr(11, 1);
        let n4 = unsafe {
            m.query_rect(map, 0, 4, 1, 7, 3, 60, -1, 0, 1, out.as_mut_ptr(), 32)
        };
        assert_eq!(n4, 1);
        assert_eq!(out[0], 11);
    }
}
