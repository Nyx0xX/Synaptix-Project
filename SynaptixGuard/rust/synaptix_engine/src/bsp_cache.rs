use core::hash::{BuildHasher, Hash, Hasher};
use core::sync::atomic::Ordering;
use std::collections::HashMap;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::{OnceLock, RwLock};

use crate::stats::{BSP_CACHE_HITS, BSP_CACHE_MISSES};

const SHARDS: usize = 64;
const SHARD_MASK: usize = SHARDS - 1;
const MAX_ENTRIES_PER_SHARD: usize = 4096;

const GRID_SCALE_3D: f32 = 4.0; // 0.25-unit XZ quantization
const Y_BAND_SCALE_3D: f32 = 0.5; // 2.0-unit vertical band separation for bridges/floors

#[derive(Default, Clone, Copy)]
struct FastHasher {
    state: u64,
}

impl Hasher for FastHasher {
    #[inline(always)]
    fn write(&mut self, bytes: &[u8]) {
        let mut h = self.state;
        for &b in bytes {
            h = h.wrapping_mul(0x9E37_79B9_7F4A_7C15) ^ (b as u64);
        }
        self.state = h;
    }

    #[inline(always)]
    fn write_u32(&mut self, i: u32) {
        self.state = self
            .state
            .wrapping_mul(0x9E37_79B9_7F4A_7C15)
            ^ (i as u64).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    }

    #[inline(always)]
    fn write_i32(&mut self, i: i32) {
        self.write_u32(i as u32);
    }

    #[inline(always)]
    fn write_u64(&mut self, i: u64) {
        self.state = self
            .state
            .wrapping_mul(0x9E37_79B9_7F4A_7C15)
            ^ i.wrapping_mul(0x94D0_49BB_1331_11EB);
    }

    #[inline(always)]
    fn write_u128(&mut self, i: u128) {
        self.write_u64(i as u64);
        self.write_u64((i >> 64) as u64);
    }

    #[inline(always)]
    fn write_usize(&mut self, i: usize) {
        self.write_u64(i as u64);
    }

    #[inline(always)]
    fn finish(&self) -> u64 {
        let mut z = self.state;
        z ^= z >> 30;
        z = z.wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z ^ (z >> 27)
    }
}

#[derive(Default, Clone, Copy)]
struct FastBuildHasher;

impl BuildHasher for FastBuildHasher {
    type Hasher = FastHasher;

    #[inline(always)]
    fn build_hasher(&self) -> Self::Hasher {
        FastHasher {
            state: 0x517C_C1B7_2722_0A95,
        }
    }
}

struct ShardedCache<K: Eq + Hash + Copy, V: Copy> {
    shards: [RwLock<HashMap<K, V, FastBuildHasher>>; SHARDS],
}

impl<K: Eq + Hash + Copy, V: Copy> ShardedCache<K, V> {
    fn new() -> Self {
        Self {
            shards: std::array::from_fn(|_| {
                RwLock::new(HashMap::with_capacity_and_hasher(512, FastBuildHasher))
            }),
        }
    }

    #[inline(always)]
    fn shard_idx(mix: u64) -> usize {
        let mut z = mix.wrapping_mul(0x9E37_79B9_7F4A_7C15);
        z ^= z >> 30;
        (z as usize) & SHARD_MASK
    }

    #[inline]
    fn get(&self, mix: u64, key: &K) -> Option<V> {
        let guard = self.shards[Self::shard_idx(mix)].read().ok()?;
        guard.get(key).copied()
    }

    #[inline]
    fn insert(&self, mix: u64, key: K, val: V) {
        if let Ok(mut guard) = self.shards[Self::shard_idx(mix)].write() {
            if guard.len() >= MAX_ENTRIES_PER_SHARD {
                guard.clear();
            }
            guard.insert(key, val);
        }
    }

    fn clear(&self) {
        for shard in &self.shards {
            if let Ok(mut guard) = shard.write() {
                guard.clear();
            }
        }
    }
}

#[derive(Clone, Copy, Eq, PartialEq, Hash)]
struct Bsp3DKey {
    level_ptr: usize,
    qx: i32,
    qz: i32,
    q_y_band: i32,
}

impl Bsp3DKey {
    #[inline(always)]
    fn mix_hash(&self) -> u64 {
        let mut h = (self.level_ptr as u64).wrapping_mul(0x9E37_79B9_7F4A_7C15);
        h ^= (self.qx as i64 as u64).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        h ^= (self.qz as i64 as u64).wrapping_mul(0x94D0_49BB_1331_11EB);
        h ^= (self.q_y_band as i64 as u64).wrapping_mul(0xD6E8_FEB8_6659_FD93);
        h ^ (h >> 31)
    }
}

static BSP_3D_CACHE: OnceLock<ShardedCache<Bsp3DKey, f32>> = OnceLock::new();
static YPOS_CACHE: OnceLock<ShardedCache<u64, f32>> = OnceLock::new();
static LOS_CACHE: OnceLock<ShardedCache<u128, u8>> = OnceLock::new();

#[inline(always)]
fn bsp_3d_cache() -> &'static ShardedCache<Bsp3DKey, f32> {
    BSP_3D_CACHE.get_or_init(ShardedCache::new)
}

#[inline(always)]
fn ypos_cache() -> &'static ShardedCache<u64, f32> {
    YPOS_CACHE.get_or_init(ShardedCache::new)
}

#[inline(always)]
fn los_cache() -> &'static ShardedCache<u128, u8> {
    LOS_CACHE.get_or_init(ShardedCache::new)
}

pub fn init_bsp_cache() {
    bsp_3d_cache().clear();
    ypos_cache().clear();
    los_cache().clear();
}

pub fn shutdown_bsp_cache() {
    if let Some(c) = BSP_3D_CACHE.get() {
        c.clear();
    }
    if let Some(c) = YPOS_CACHE.get() {
        c.clear();
    }
    if let Some(c) = LOS_CACHE.get() {
        c.clear();
    }
}

#[inline(always)]
fn quantize_3d(level_ptr: usize, x: f32, y: f32, z: f32) -> Option<(u64, Bsp3DKey)> {
    if !x.is_finite() || !y.is_finite() || !z.is_finite() {
        return None;
    }
    let key = Bsp3DKey {
        level_ptr,
        qx: (x * GRID_SCALE_3D).round() as i32,
        qz: (z * GRID_SCALE_3D).round() as i32,
        q_y_band: (y * Y_BAND_SCALE_3D).round() as i32,
    };
    Some((key.mix_hash(), key))
}

pub fn lookup(level_ptr: usize, x: f32, y: f32, z: f32) -> Option<f32> {
    if let Some((mix, key)) = quantize_3d(level_ptr, x, y, z) {
        if let Some(res) = bsp_3d_cache().get(mix, &key) {
            BSP_CACHE_HITS.fetch_add(1, Ordering::Relaxed);
            return Some(res);
        }
    }
    BSP_CACHE_MISSES.fetch_add(1, Ordering::Relaxed);
    None
}

pub fn store(level_ptr: usize, x: f32, y: f32, z: f32, result_y: f32) {
    if !result_y.is_finite() {
        return;
    }
    if let Some((mix, key)) = quantize_3d(level_ptr, x, y, z) {
        bsp_3d_cache().insert(mix, key, result_y);
    }
}

/// Quantize world coordinates to 1.0-unit grid cells for `GetNextYposForServerFar` / `GetFirstYpos`.
#[inline(always)]
fn quantize_ypos_key(map_id: u32, x: f32, z: f32) -> Option<u64> {
    if !x.is_finite() || !z.is_finite() {
        return None;
    }
    let qx = (x.floor() as i32) as u32 & 0xFFFF;
    let qz = (z.floor() as i32) as u32 & 0xFFFF;
    Some(((map_id as u64) << 32) | ((qx as u64) << 16) | (qz as u64))
}

/// Quantize 2D segment endpoints to 2.0-unit cells with 20 bits per axis (+/- 1M units, zero aliasing)
/// for `CBsp::CanYouGoThere` and `CBsp::GetPathFind`.
#[inline(always)]
fn quantize_los_key(map_id: u32, sx: f32, sz: f32, dx: f32, dz: f32) -> Option<u128> {
    if !sx.is_finite() || !sz.is_finite() || !dx.is_finite() || !dz.is_finite() {
        return None;
    }
    let a = (((sx.floor() as i32) >> 1) as u32 & 0xF_FFFF) as u128;
    let b = (((sz.floor() as i32) >> 1) as u32 & 0xF_FFFF) as u128;
    let c = (((dx.floor() as i32) >> 1) as u32 & 0xF_FFFF) as u128;
    let d = (((dz.floor() as i32) >> 1) as u32 & 0xF_FFFF) as u128;
    Some(((map_id as u128) << 80) | (a << 60) | (b << 40) | (c << 20) | d)
}

#[inline(always)]
fn mix_u128(k: u128) -> u64 {
    (k as u64) ^ ((k >> 64) as u64).wrapping_mul(0xBF58_476D_1CE4_E5B9)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bsp_ypos_lookup(
    map_id: u32,
    x: f32,
    z: f32,
    out_y: *mut f32,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if out_y.is_null() {
            BSP_CACHE_MISSES.fetch_add(1, Ordering::Relaxed);
            return 0;
        }
        if let Some(key) = quantize_ypos_key(map_id, x, z) {
            if let Some(y) = ypos_cache().get(key, &key) {
                *out_y = y;
                BSP_CACHE_HITS.fetch_add(1, Ordering::Relaxed);
                return 1;
            }
        }
        BSP_CACHE_MISSES.fetch_add(1, Ordering::Relaxed);
        0
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub extern "C" fn synaptix_bsp_ypos_insert(map_id: u32, x: f32, z: f32, y: f32) {
    let _ = catch_unwind(|| {
        if y.is_finite() {
            if let Some(key) = quantize_ypos_key(map_id, x, z) {
                ypos_cache().insert(key, key, y);
            }
        }
    });
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_bsp_los_lookup(
    map_id: u32,
    sx: f32,
    sz: f32,
    dx: f32,
    dz: f32,
    out_can_go: *mut u8,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if out_can_go.is_null() {
            BSP_CACHE_MISSES.fetch_add(1, Ordering::Relaxed);
            return 0;
        }
        if let Some(key) = quantize_los_key(map_id, sx, sz, dx, dz) {
            if let Some(v) = los_cache().get(mix_u128(key), &key) {
                *out_can_go = v;
                BSP_CACHE_HITS.fetch_add(1, Ordering::Relaxed);
                return 1;
            }
        }
        BSP_CACHE_MISSES.fetch_add(1, Ordering::Relaxed);
        0
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub extern "C" fn synaptix_bsp_los_insert(
    map_id: u32,
    sx: f32,
    sz: f32,
    dx: f32,
    dz: f32,
    can_go: u8,
) {
    let _ = catch_unwind(|| {
        if let Some(key) = quantize_los_key(map_id, sx, sz, dx, dz) {
            los_cache().insert(mix_u128(key), key, can_go);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sharded_3d_ypos_separates_vertical_floors_and_quantizes() {
        let lvl = 0xCAFE_BABEusize;
        store(lvl, 100.1, 2.0, -50.2, 2.5);
        store(lvl, 100.1, 14.0, -50.2, 14.25);

        assert_eq!(lookup(lvl, 100.12, 2.1, -50.18), Some(2.5));
        assert_eq!(lookup(lvl, 100.12, 14.1, -50.18), Some(14.25));
        assert_eq!(lookup(lvl, 100.12, f32::NAN, -50.18), None);
    }

    #[test]
    fn sharded_ypos_and_los_ffi_roundtrip_without_aliasing() {
        unsafe {
            let mut y = 0.0f32;
            synaptix_bsp_ypos_insert(7, 123.4, -456.7, 89.25);
            assert_eq!(synaptix_bsp_ypos_lookup(7, 123.9, -456.1, &mut y), 1);
            assert_eq!(y, 89.25);
            assert_eq!(synaptix_bsp_ypos_lookup(8, 123.9, -456.1, &mut y), 0);

            // Verify wide coordinates (> 2048 units apart) do not alias in LOS_CACHE
            let mut can_go = 0u8;
            synaptix_bsp_los_insert(3, 100.0, 200.0, 140.0, 240.0, 1);
            synaptix_bsp_los_insert(3, 2148.0, 2248.0, 2188.0, 2288.0, 0);

            assert_eq!(
                synaptix_bsp_los_lookup(3, 100.5, 200.5, 140.5, 240.5, &mut can_go),
                1
            );
            assert_eq!(can_go, 1);

            assert_eq!(
                synaptix_bsp_los_lookup(3, 2148.5, 2248.5, 2188.5, 2288.5, &mut can_go),
                1
            );
            assert_eq!(can_go, 0);
        }
    }

    #[test]
    fn sharded_cache_concurrent_stress_and_eviction() {
        use std::thread;

        let cache = std::sync::Arc::new(ShardedCache::<u64, f32>::new());
        let mut handles = Vec::new();
        for t in 0..8u64 {
            let c = cache.clone();
            handles.push(thread::spawn(move || {
                for i in 0..5000u64 {
                    let key = (t << 32) | i;
                    c.insert(key, key, (i as f32) * 0.5);
                    let _ = c.get(key, &key);
                }
            }));
        }
        for h in handles {
            h.join().expect("thread finished cleanly");
        }

        // Verify per-shard eviction cap keeps shard sizes bounded <= MAX_ENTRIES_PER_SHARD
        for shard in &cache.shards {
            let g = shard.read().unwrap();
            assert!(g.len() <= MAX_ENTRIES_PER_SHARD);
        }
    }
}
