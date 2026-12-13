use core::sync::atomic::Ordering;
use std::sync::Mutex;

use crate::stats::{BSP_CACHE_HITS, BSP_CACHE_MISSES};

const CACHE_BUCKETS: usize = 16384; // Power of 2
const CACHE_MASK: usize = CACHE_BUCKETS - 1;
const GRID_SCALE: f32 = 4.0; // 0.25-unit XZ quantization
const Y_BAND_SCALE: f32 = 0.5; // 2.0-unit vertical band separation for bridges/floors

#[derive(Clone, Copy, Default)]
struct BspEntry {
    key_hash: u64,
    level_ptr: usize,
    qx: i32,
    qz: i32,
    q_y_band: i32,
    result_y: f32,
    valid: bool,
}

struct BspCache {
    entries: Vec<BspEntry>,
}

impl BspCache {
    fn new() -> Self {
        Self {
            entries: vec![BspEntry::default(); CACHE_BUCKETS],
        }
    }

    #[inline]
    fn hash_key(level_ptr: usize, qx: i32, qz: i32, q_y_band: i32) -> u64 {
        let mut h = (level_ptr as u64).wrapping_mul(0x9E37_79B9_7F4A_7C15);
        h ^= (qx as i64 as u64).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        h ^= (qz as i64 as u64).wrapping_mul(0x94D0_49BB_1331_11EB);
        h ^= (q_y_band as i64 as u64).wrapping_mul(0xD6E8_FEB8_6659_FD93);
        h ^ (h >> 31)
    }

    #[inline]
    fn quantize(level_ptr: usize, x: f32, y: f32, z: f32) -> (u64, i32, i32, i32) {
        let qx = (x * GRID_SCALE).round() as i32;
        let qz = (z * GRID_SCALE).round() as i32;
        let q_y_band = (y * Y_BAND_SCALE).round() as i32;
        let h = Self::hash_key(level_ptr, qx, qz, q_y_band);
        (h, qx, qz, q_y_band)
    }

    fn lookup(&self, level_ptr: usize, x: f32, y: f32, z: f32) -> Option<f32> {
        let (h, qx, qz, q_y_band) = Self::quantize(level_ptr, x, y, z);
        let e = &self.entries[(h as usize) & CACHE_MASK];
        if e.valid
            && e.key_hash == h
            && e.level_ptr == level_ptr
            && e.qx == qx
            && e.qz == qz
            && e.q_y_band == q_y_band
        {
            Some(e.result_y)
        } else {
            None
        }
    }

    fn insert(&mut self, level_ptr: usize, x: f32, y: f32, z: f32, result_y: f32) {
        let (h, qx, qz, q_y_band) = Self::quantize(level_ptr, x, y, z);
        self.entries[(h as usize) & CACHE_MASK] = BspEntry {
            key_hash: h,
            level_ptr,
            qx,
            qz,
            q_y_band,
            result_y,
            valid: true,
        };
    }
}

static BSP_CACHE: Mutex<Option<BspCache>> = Mutex::new(None);

pub fn init_bsp_cache() {
    if let Ok(mut guard) = BSP_CACHE.lock() {
        *guard = Some(BspCache::new());
    }
}

pub fn shutdown_bsp_cache() {
    if let Ok(mut guard) = BSP_CACHE.lock() {
        *guard = None;
    }
}

pub fn lookup(level_ptr: usize, x: f32, y: f32, z: f32) -> Option<f32> {
    if let Ok(guard) = BSP_CACHE.lock() {
        if let Some(cache) = guard.as_ref() {
            if let Some(res) = cache.lookup(level_ptr, x, y, z) {
                BSP_CACHE_HITS.fetch_add(1, Ordering::Relaxed);
                return Some(res);
            }
        }
    }
    BSP_CACHE_MISSES.fetch_add(1, Ordering::Relaxed);
    None
}

pub fn store(level_ptr: usize, x: f32, y: f32, z: f32, result_y: f32) {
    if let Ok(mut guard) = BSP_CACHE.lock() {
        let cache = guard.get_or_insert_with(BspCache::new);
        cache.insert(level_ptr, x, y, z, result_y);
    }
}
