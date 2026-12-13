use core::sync::atomic::{AtomicU16, AtomicU32, AtomicU8, AtomicUsize, Ordering};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::{Mutex, OnceLock, RwLock};

pub use crate::abi::{SynaptixPlayerBitset as PlayerBitset, SYNAPTIX_BITSET_WORDS as BITSET_WORDS};
use crate::stats::{SPATIAL_QUERIES, SPATIAL_SECTORS_SCANNED, SPATIAL_SECTORS_SKIPPED};

pub const MAX_PLAYERS: usize = 2532;
const PLAYER_SHARDS: usize = 64;
const PLAYERS_PER_SHARD: usize = 40; // 64 * 40 = 2560 >= 2532
const MAX_MAP_SLOTS: usize = 512;
const MAP_SLOT_MASK: usize = MAX_MAP_SLOTS - 1;

// ============================================================================
// 2,560-Bit ([u64; 40]) Visibility Diff Engine (ZS.19)
// Replaces CGameObject::_ResetCirclePlayer (0x1218E0) & m_bPlayerCircleList[2532]
// ============================================================================

#[inline(always)]
fn bitset_set_words(words: &mut [u64; BITSET_WORDS], idx: u16) {
    let i = idx as usize;
    if i < BITSET_WORDS * 64 {
        words[i >> 6] |= 1u64 << (i & 63);
    }
}

#[inline(always)]
fn bitset_clear_words(words: &mut [u64; BITSET_WORDS], idx: u16) {
    let i = idx as usize;
    if i < BITSET_WORDS * 64 {
        words[i >> 6] &= !(1u64 << (i & 63));
    }
}

#[inline(always)]
fn bitset_test_words(words: &[u64; BITSET_WORDS], idx: u16) -> bool {
    let i = idx as usize;
    if i < BITSET_WORDS * 64 {
        (words[i >> 6] & (1u64 << (i & 63))) != 0
    } else {
        false
    }
}

#[inline]
fn extract_set_bits<F>(mut word_fn: F, out_indices: &mut [u16]) -> usize
where
    F: FnMut(usize) -> u64,
{
    let mut count = 0usize;
    let cap = out_indices.len();
    for w in 0..BITSET_WORDS {
        let mut bits = word_fn(w);
        let base = (w << 6) as u16;
        while bits != 0 {
            let tz = bits.trailing_zeros() as u16;
            if count < cap {
                out_indices[count] = base + tz;
                count += 1;
            }
            bits &= bits - 1;
        }
    }
    count
}

impl PlayerBitset {
    #[inline(always)]
    pub fn reset(&mut self) {
        self.words = [0u64; BITSET_WORDS];
    }

    #[inline(always)]
    pub fn set(&mut self, idx: u16) {
        bitset_set_words(&mut self.words, idx);
    }

    #[inline(always)]
    pub fn clear(&mut self, idx: u16) {
        bitset_clear_words(&mut self.words, idx);
    }

    #[inline(always)]
    pub fn test(&self, idx: u16) -> bool {
        bitset_test_words(&self.words, idx)
    }

    /// Computes newly entered players (`self & !old`) using `trailing_zeros` / BLSR.
    #[inline]
    pub fn diff_entered(&self, old: &Self, out_indices: &mut [u16]) -> usize {
        extract_set_bits(|w| self.words[w] & !old.words[w], out_indices)
    }

    /// Computes newly exited players (`old & !self`) using `trailing_zeros` / BLSR.
    #[inline]
    pub fn diff_exited(&self, old: &Self, out_indices: &mut [u16]) -> usize {
        extract_set_bits(|w| old.words[w] & !self.words[w], out_indices)
    }

    /// Flattens all set bits into a dense recipient slice.
    #[inline]
    pub fn collect_all(&self, out_indices: &mut [u16]) -> usize {
        extract_set_bits(|w| self.words[w], out_indices)
    }
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_reset(bs: *mut PlayerBitset) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !bs.is_null() {
            let words = &mut *(bs as *mut [u64; BITSET_WORDS]);
            *words = [0u64; BITSET_WORDS];
        }
    }));
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_set(bs: *mut PlayerBitset, player_index: u16) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !bs.is_null() {
            let words = &mut *(bs as *mut [u64; BITSET_WORDS]);
            bitset_set_words(words, player_index);
        }
    }));
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_clear(bs: *mut PlayerBitset, player_index: u16) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !bs.is_null() {
            let words = &mut *(bs as *mut [u64; BITSET_WORDS]);
            bitset_clear_words(words, player_index);
        }
    }));
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_test(
    bs: *const PlayerBitset,
    player_index: u16,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if bs.is_null() {
            return 0;
        }
        let words = &*(bs as *const [u64; BITSET_WORDS]);
        i32::from(bitset_test_words(words, player_index))
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_diff_entered(
    new_bs: *const PlayerBitset,
    old_bs: *const PlayerBitset,
    out_indices: *mut u16,
    max_out: u32,
) -> u32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if new_bs.is_null() || old_bs.is_null() || out_indices.is_null() || max_out == 0 {
            return 0;
        }
        let nw = &*(new_bs as *const [u64; BITSET_WORDS]);
        let ow = &*(old_bs as *const [u64; BITSET_WORDS]);
        let out = core::slice::from_raw_parts_mut(out_indices, max_out as usize);
        extract_set_bits(|w| nw[w] & !ow[w], out) as u32
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_diff_exited(
    new_bs: *const PlayerBitset,
    old_bs: *const PlayerBitset,
    out_indices: *mut u16,
    max_out: u32,
) -> u32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if new_bs.is_null() || old_bs.is_null() || out_indices.is_null() || max_out == 0 {
            return 0;
        }
        let nw = &*(new_bs as *const [u64; BITSET_WORDS]);
        let ow = &*(old_bs as *const [u64; BITSET_WORDS]);
        let out = core::slice::from_raw_parts_mut(out_indices, max_out as usize);
        extract_set_bits(|w| ow[w] & !nw[w], out) as u32
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bitset_collect_all(
    bs: *const PlayerBitset,
    out_indices: *mut u16,
    max_out: u32,
) -> u32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if bs.is_null() || out_indices.is_null() || max_out == 0 {
            return 0;
        }
        let words = &*(bs as *const [u64; BITSET_WORDS]);
        let out = core::slice::from_raw_parts_mut(out_indices, max_out as usize);
        extract_set_bits(|w| words[w], out) as u32
    }));
    res.unwrap_or(0)
}

// ============================================================================
// Sharded / Slot-Indexed Flat Spatial Mirror (ZS.4)
// Zero global Mutex<Option<SpatialMirror>> and zero per-broadcast HashMap lookup!
// ============================================================================

#[derive(Clone, Copy, Default)]
struct PlayerLoc {
    active: bool,
    map_ptr: usize,
    layer: u16,
    sector: u32,
    obj_ptr: usize,
}

#[derive(Default)]
struct PlayerAtomicMeta {
    obj_serial: AtomicU32,
    user_dgr: AtomicU8,
}

struct PlayerLocShard {
    players: [PlayerLoc; PLAYERS_PER_SHARD],
}

impl Default for PlayerLocShard {
    fn default() -> Self {
        Self {
            players: [PlayerLoc::default(); PLAYERS_PER_SHARD],
        }
    }
}

struct LayerGrid {
    sectors: Vec<Vec<u16>>,
    non_empty_bits: Vec<u64>,
}

impl LayerGrid {
    fn new(initial_sectors: usize) -> Self {
        let cap = initial_sectors.max(64);
        let words = cap.div_ceil(64);
        Self {
            sectors: vec![Vec::new(); cap],
            non_empty_bits: vec![0u64; words],
        }
    }

    fn clear(&mut self) {
        for list in &mut self.sectors {
            list.clear();
        }
        self.non_empty_bits.fill(0);
    }

    fn ensure_sector(&mut self, sector: usize) {
        if sector >= self.sectors.len() {
            let new_len = (sector + 1).next_power_of_two().max(64);
            self.sectors.resize_with(new_len, Vec::new);
            let new_words = new_len.div_ceil(64);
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

struct MapLayerSlot {
    key_map: AtomicUsize,
    key_layer: AtomicU16,
    grid: RwLock<LayerGrid>,
}

impl MapLayerSlot {
    fn new() -> Self {
        Self {
            key_map: AtomicUsize::new(0),
            key_layer: AtomicU16::new(0),
            grid: RwLock::new(LayerGrid::new(512)),
        }
    }
}

struct SpatialMirror {
    player_atomics: Vec<PlayerAtomicMeta>,
    player_shards: [Mutex<PlayerLocShard>; PLAYER_SHARDS],
    map_slots: Vec<MapLayerSlot>,
}

impl SpatialMirror {
    fn new() -> Self {
        let mut player_atomics = Vec::with_capacity(MAX_PLAYERS);
        for _ in 0..MAX_PLAYERS {
            player_atomics.push(PlayerAtomicMeta::default());
        }
        let mut map_slots = Vec::with_capacity(MAX_MAP_SLOTS);
        for _ in 0..MAX_MAP_SLOTS {
            map_slots.push(MapLayerSlot::new());
        }
        Self {
            player_atomics,
            player_shards: std::array::from_fn(|_| Mutex::new(PlayerLocShard::default())),
            map_slots,
        }
    }

    fn clear_all(&self) {
        for shard in &self.player_shards {
            if let Ok(mut guard) = shard.lock() {
                guard.players = [PlayerLoc::default(); PLAYERS_PER_SHARD];
            }
        }
        for meta in &self.player_atomics {
            meta.obj_serial.store(0, Ordering::Relaxed);
            meta.user_dgr.store(0, Ordering::Relaxed);
        }
        for slot in &self.map_slots {
            if let Ok(mut grid) = slot.grid.write() {
                slot.key_map.store(0, Ordering::Release);
                slot.key_layer.store(0, Ordering::Relaxed);
                grid.clear();
            }
        }
    }

    #[inline(always)]
    fn slot_hash(map_ptr: usize, layer: u16) -> usize {
        let mut z = (map_ptr as u64).wrapping_mul(0x9E37_79B9_7F4A_7C15)
            ^ (layer as u64).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z ^= z >> 30;
        (z as usize) & MAP_SLOT_MASK
    }

    /// Lock-free flat-array slot lookup (no HashMap, no global lock).
    #[inline]
    fn find_slot(&self, map_ptr: usize, layer: u16) -> Option<&MapLayerSlot> {
        if map_ptr == 0 {
            return None;
        }
        let start = Self::slot_hash(map_ptr, layer);
        for step in 0..MAX_MAP_SLOTS {
            let slot = &self.map_slots[(start + step) & MAP_SLOT_MASK];
            let k_map = slot.key_map.load(Ordering::Acquire);
            if k_map == 0 {
                return None;
            }
            if k_map == map_ptr && slot.key_layer.load(Ordering::Relaxed) == layer {
                return Some(slot);
            }
        }
        None
    }

    /// Finds or claims a flat slot for `(map_ptr, layer)` without a global lock.
    fn get_or_create_slot(&self, map_ptr: usize, layer: u16) -> Option<&MapLayerSlot> {
        if map_ptr == 0 {
            return None;
        }
        let start = Self::slot_hash(map_ptr, layer);
        for step in 0..MAX_MAP_SLOTS {
            let slot = &self.map_slots[(start + step) & MAP_SLOT_MASK];
            let k_map = slot.key_map.load(Ordering::Acquire);
            if k_map == map_ptr && slot.key_layer.load(Ordering::Relaxed) == layer {
                return Some(slot);
            }
            if k_map == 0 {
                if let Ok(mut grid) = slot.grid.write() {
                    let recheck = slot.key_map.load(Ordering::Acquire);
                    if recheck == 0 {
                        grid.clear();
                        slot.key_layer.store(layer, Ordering::Relaxed);
                        slot.key_map.store(map_ptr, Ordering::Release);
                        return Some(slot);
                    }
                    if recheck == map_ptr && slot.key_layer.load(Ordering::Relaxed) == layer {
                        return Some(slot);
                    }
                }
            }
        }
        None
    }

    fn enter(
        &self,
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

        let Ok(mut shard) = self.player_shards[idx & (PLAYER_SHARDS - 1)].lock() else {
            return;
        };
        let slot_idx = idx >> 6;
        let prev = shard.players[slot_idx];

        self.player_atomics[idx]
            .obj_serial
            .store(obj_serial, Ordering::Release);
        self.player_atomics[idx]
            .user_dgr
            .store(0, Ordering::Release);

        if prev.active {
            if let Some(old_slot) = self.find_slot(prev.map_ptr, prev.layer) {
                if let Ok(mut grid) = old_slot.grid.write() {
                    grid.remove(prev.sector as usize, player_idx);
                }
            }
        }

        if let Some(new_slot) = self.get_or_create_slot(map_ptr, layer) {
            if let Ok(mut grid) = new_slot.grid.write() {
                grid.insert(sector as usize, player_idx);
            }
        }

        shard.players[slot_idx] = PlayerLoc {
            active: true,
            map_ptr,
            layer,
            sector,
            obj_ptr,
        };
    }

    fn exit(&self, map_ptr: usize, layer: u16, sector: u32, player_idx: u16) {
        let idx = player_idx as usize;
        if idx >= MAX_PLAYERS {
            return;
        }

        let Ok(mut shard) = self.player_shards[idx & (PLAYER_SHARDS - 1)].lock() else {
            return;
        };
        let slot_idx = idx >> 6;
        let prev = shard.players[slot_idx];

        if map_ptr != 0 && sector != u32::MAX {
            if let Some(slot) = self.find_slot(map_ptr, layer) {
                if let Ok(mut grid) = slot.grid.write() {
                    grid.remove(sector as usize, player_idx);
                }
            }
        }

        if prev.active
            && (prev.map_ptr != map_ptr || prev.layer != layer || prev.sector != sector)
        {
            if let Some(prev_slot) = self.find_slot(prev.map_ptr, prev.layer) {
                if let Ok(mut grid) = prev_slot.grid.write() {
                    grid.remove(prev.sector as usize, player_idx);
                }
            }
        }

        shard.players[slot_idx].active = false;
    }

    #[allow(clippy::too_many_arguments)]
    fn move_sector(
        &self,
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

        let Ok(mut shard) = self.player_shards[idx & (PLAYER_SHARDS - 1)].lock() else {
            return;
        };
        let slot_idx = idx >> 6;
        let prev = shard.players[slot_idx];

        if obj_serial != 0 {
            self.player_atomics[idx]
                .obj_serial
                .store(obj_serial, Ordering::Release);
        }

        if prev.active
            && (prev.map_ptr != map_ptr || prev.layer != layer || prev.sector != old_sector)
        {
            if let Some(prev_slot) = self.find_slot(prev.map_ptr, prev.layer) {
                if let Ok(mut grid) = prev_slot.grid.write() {
                    grid.remove(prev.sector as usize, player_idx);
                }
            }
        }

        if let Some(target_slot) = self.get_or_create_slot(map_ptr, layer) {
            if let Ok(mut grid) = target_slot.grid.write() {
                if old_sector != u32::MAX {
                    grid.remove(old_sector as usize, player_idx);
                }
                grid.insert(new_sector as usize, player_idx);
            }
        }

        shard.players[slot_idx] = PlayerLoc {
            active: true,
            map_ptr,
            layer,
            sector: new_sector,
            obj_ptr: if obj_ptr != 0 { obj_ptr } else { prev.obj_ptr },
        };
    }

    #[inline]
    fn set_user_dgr(&self, player_idx: u16, user_dgr: u8) {
        let idx = player_idx as usize;
        if idx < MAX_PLAYERS {
            self.player_atomics[idx]
                .user_dgr
                .store(user_dgr, Ordering::Release);
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn visit_rect<F>(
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
        mut on_match: F,
    ) where
        F: FnMut(u16),
    {
        if sec_width <= 0 || start_x > end_x || start_y > end_y {
            return;
        }

        let Some(slot) = self.find_slot(map_ptr, layer) else {
            return;
        };
        let Ok(grid) = slot.grid.read() else {
            return;
        };

        let mut scanned = 0u64;
        let mut skipped = 0u64;
        let max_sectors = grid.sectors.len();

        for h in start_y..=end_y {
            if h < 0 {
                continue;
            }
            let row_start =
                (h as usize).saturating_mul(sec_width as usize) + (start_x.max(0) as usize);
            let row_end =
                (h as usize).saturating_mul(sec_width as usize) + (end_x.max(0) as usize);
            if row_start >= max_sectors {
                break;
            }
            let clamped_end = row_end.min(max_sectors - 1);
            let total_in_row = (clamped_end - row_start + 1) as u64;

            let first_word = row_start >> 6;
            let last_word = clamped_end >> 6;
            let mut non_empty_in_row = 0u64;

            for w_idx in first_word..=last_word {
                let mut word = grid.non_empty_bits[w_idx];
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
                    let list = &grid.sectors[sec_idx];
                    for &p_idx in list {
                        if p_idx as i32 == self_player_index {
                            continue;
                        }
                        let meta = &self.player_atomics[p_idx as usize];
                        if pass_serial != 0 && meta.obj_serial.load(Ordering::Relaxed) == pass_serial
                        {
                            continue;
                        }
                        if observer_only != 0 && meta.user_dgr.load(Ordering::Relaxed) == 0 {
                            continue;
                        }
                        on_match(p_idx);
                    }
                }
            }

            scanned += non_empty_in_row;
            skipped += total_in_row.saturating_sub(non_empty_in_row);
        }

        SPATIAL_QUERIES.fetch_add(1, Ordering::Relaxed);
        SPATIAL_SECTORS_SCANNED.fetch_add(scanned, Ordering::Relaxed);
        SPATIAL_SECTORS_SKIPPED.fetch_add(skipped, Ordering::Relaxed);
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
        if out_indices.is_null() || max_out == 0 {
            return 0;
        }
        let mut count = 0u32;
        self.visit_rect(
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
            |p_idx| {
                if count < max_out {
                    *out_indices.add(count as usize) = p_idx;
                    count += 1;
                }
            },
        );
        count
    }

    #[allow(clippy::too_many_arguments)]
    fn query_rect_into_bitset(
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
        out_words: &mut [u64; BITSET_WORDS],
    ) -> u32 {
        *out_words = [0u64; BITSET_WORDS];
        let mut count = 0u32;
        self.visit_rect(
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
            |p_idx| {
                bitset_set_words(out_words, p_idx);
                count += 1;
            },
        );
        count
    }
}

static MIRROR: OnceLock<SpatialMirror> = OnceLock::new();

#[inline(always)]
fn mirror() -> &'static SpatialMirror {
    MIRROR.get_or_init(SpatialMirror::new)
}

pub fn init_mirror() {
    mirror().clear_all();
}

pub fn shutdown_mirror() {
    if let Some(m) = MIRROR.get() {
        m.clear_all();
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
    mirror().enter(map_ptr, layer, sector, player_idx, obj_ptr, obj_serial);
}

pub fn set_player_user_dgr(player_idx: u16, user_dgr: u8) {
    mirror().set_user_dgr(player_idx, user_dgr);
}

pub fn sector_exit(map_ptr: usize, layer: u16, sector: u32, player_idx: u16) {
    if let Some(m) = MIRROR.get() {
        m.exit(map_ptr, layer, sector, player_idx);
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
    mirror().move_sector(
        map_ptr, layer, old_sector, new_sector, player_idx, obj_ptr, obj_serial,
    );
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
    let Some(m) = MIRROR.get() else {
        return 0;
    };
    m.query_rect(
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
    )
}

#[allow(clippy::too_many_arguments)]
pub unsafe fn query_rect_bitset(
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
    out_bitset: *mut PlayerBitset,
) -> u32 {
    if out_bitset.is_null() {
        return 0;
    }
    let out_words = &mut *(out_bitset as *mut [u64; BITSET_WORDS]);
    *out_words = [0u64; BITSET_WORDS];
    let Some(m) = MIRROR.get() else {
        return 0;
    };
    m.query_rect_into_bitset(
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
        out_words,
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bitset_rect_query_filters_and_updates_accurately() {
        let m = SpatialMirror::new();
        let map = 0x1000usize;
        m.enter(map, 0, 125, 10, 0, 1001); // (x=5, y=2) on width=60
        m.enter(map, 0, 126, 11, 0, 1002); // (x=6, y=2)
        m.enter(map, 0, 500, 12, 0, 1003); // outside query rect

        let mut out = [0u16; 32];
        let n = unsafe { m.query_rect(map, 0, 4, 1, 7, 3, 60, 10, 0, 0, out.as_mut_ptr(), 32) };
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

        // Test observer_only filtering via stored user_dgr
        m.set_user_dgr(11, 1);
        let n4 = unsafe {
            m.query_rect(map, 0, 4, 1, 7, 3, 60, -1, 0, 1, out.as_mut_ptr(), 32)
        };
        assert_eq!(n4, 1);
        assert_eq!(out[0], 11);

        // Test query_rect_into_bitset matches query_rect
        let mut bs = PlayerBitset::default();
        let nb = m.query_rect_into_bitset(map, 0, 4, 1, 7, 3, 60, -1, 0, 0, &mut bs.words);
        assert_eq!(nb, 3);
        assert!(bs.test(10));
        assert!(bs.test(11));
        assert!(bs.test(12));
    }

    #[test]
    fn player_bitset_2560_diff_entered_exited_and_ffi() {
        let mut old_bs = PlayerBitset::default();
        let mut new_bs = PlayerBitset::default();

        // Populate across word boundaries including index 0, 63, 64, 2531, 2559
        for &idx in &[0u16, 63, 64, 512, 1999, 2531] {
            old_bs.set(idx);
        }
        for &idx in &[0u16, 64, 127, 128, 2531, 2559] {
            new_bs.set(idx);
        }
        // Out of range (>= 2560) must be safely ignored
        new_bs.set(2560);
        assert!(!new_bs.test(2560));

        let mut entered = [0u16; 16];
        let entered_n = new_bs.diff_entered(&old_bs, &mut entered);
        assert_eq!(entered_n, 3);
        assert_eq!(&entered[..3], &[127, 128, 2559]);

        let mut exited = [0u16; 16];
        let exited_n = new_bs.diff_exited(&old_bs, &mut exited);
        assert_eq!(exited_n, 3);
        assert_eq!(&exited[..3], &[63, 512, 1999]);

        let mut all = [0u16; 16];
        let all_n = new_bs.collect_all(&mut all);
        assert_eq!(all_n, 6);
        assert_eq!(&all[..6], &[0, 64, 127, 128, 2531, 2559]);

        // Verify C FFI functions on the bitsets
        unsafe {
            let mut ffi_bs = PlayerBitset::default();
            synaptix_bitset_set(&mut ffi_bs, 7);
            synaptix_bitset_set(&mut ffi_bs, 2531);
            assert_eq!(synaptix_bitset_test(&ffi_bs, 7), 1);
            assert_eq!(synaptix_bitset_test(&ffi_bs, 2531), 1);
            synaptix_bitset_clear(&mut ffi_bs, 7);
            assert_eq!(synaptix_bitset_test(&ffi_bs, 7), 0);

            let mut ffi_out = [0u16; 8];
            assert_eq!(
                synaptix_bitset_diff_entered(&new_bs, &old_bs, ffi_out.as_mut_ptr(), 8),
                3
            );
            assert_eq!(&ffi_out[..3], &[127, 128, 2559]);
            assert_eq!(
                synaptix_bitset_diff_exited(&new_bs, &old_bs, ffi_out.as_mut_ptr(), 8),
                3
            );
            assert_eq!(&ffi_out[..3], &[63, 512, 1999]);
            assert_eq!(synaptix_bitset_collect_all(&new_bs, ffi_out.as_mut_ptr(), 8), 6);
            synaptix_bitset_reset(&mut ffi_bs);
            assert_eq!(synaptix_bitset_test(&ffi_bs, 2531), 0);
        }
    }

    #[test]
    fn flat_spatial_mirror_handles_concurrent_moves_and_queries() {
        use std::sync::Arc;
        use std::thread;

        let mirror = Arc::new(SpatialMirror::new());
        let map = 0x9000usize;
        for p in 0..64u16 {
            mirror.enter(map, 0, (p as u32) % 100, p, 0, 10_000 + p as u32);
        }

        let mut handles = Vec::new();
        for t in 0..4u16 {
            let m = mirror.clone();
            handles.push(thread::spawn(move || {
                for step in 0..500u32 {
                    let p = t * 16 + (step as u16 % 16);
                    let old_s = step % 100;
                    let new_s = (step + 1) % 100;
                    m.move_sector(map, 0, old_s, new_s, p, 0, 10_000 + p as u32);
                    let mut bs = PlayerBitset::default();
                    let _ = m.query_rect_into_bitset(map, 0, 0, 0, 9, 9, 10, -1, 0, 0, &mut bs.words);
                }
            }));
        }
        for h in handles {
            h.join().unwrap();
        }
    }
}
