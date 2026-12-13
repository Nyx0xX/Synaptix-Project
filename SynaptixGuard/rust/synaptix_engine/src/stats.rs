use core::sync::atomic::{AtomicBool, AtomicU64, Ordering};

use crate::abi::SynaptixEngineStats;

pub static AES_NI_AVAILABLE: AtomicBool = AtomicBool::new(false);
pub static BROADCAST_BATCHES: AtomicU64 = AtomicU64::new(0);
pub static BROADCAST_PACKETS_ENQUEUED: AtomicU64 = AtomicU64::new(0);
pub static BROADCAST_FALLBACKS: AtomicU64 = AtomicU64::new(0);
pub static UNICAST_FAST_ENQUEUED: AtomicU64 = AtomicU64::new(0);
pub static UNICAST_FALLBACKS: AtomicU64 = AtomicU64::new(0);
pub static SPATIAL_QUERIES: AtomicU64 = AtomicU64::new(0);
pub static SPATIAL_SECTORS_SCANNED: AtomicU64 = AtomicU64::new(0);
pub static SPATIAL_SECTORS_SKIPPED: AtomicU64 = AtomicU64::new(0);
pub static BSP_CACHE_HITS: AtomicU64 = AtomicU64::new(0);
pub static BSP_CACHE_MISSES: AtomicU64 = AtomicU64::new(0);

#[inline]
pub fn reset_stats() {
    BROADCAST_BATCHES.store(0, Ordering::Relaxed);
    BROADCAST_PACKETS_ENQUEUED.store(0, Ordering::Relaxed);
    BROADCAST_FALLBACKS.store(0, Ordering::Relaxed);
    UNICAST_FAST_ENQUEUED.store(0, Ordering::Relaxed);
    UNICAST_FALLBACKS.store(0, Ordering::Relaxed);
    SPATIAL_QUERIES.store(0, Ordering::Relaxed);
    SPATIAL_SECTORS_SCANNED.store(0, Ordering::Relaxed);
    SPATIAL_SECTORS_SKIPPED.store(0, Ordering::Relaxed);
    BSP_CACHE_HITS.store(0, Ordering::Relaxed);
    BSP_CACHE_MISSES.store(0, Ordering::Relaxed);
}

#[inline]
pub fn snapshot_stats() -> SynaptixEngineStats {
    SynaptixEngineStats {
        aes_ni_available: u32::from(AES_NI_AVAILABLE.load(Ordering::Relaxed)),
        broadcast_batches: BROADCAST_BATCHES.load(Ordering::Relaxed),
        broadcast_packets_enqueued: BROADCAST_PACKETS_ENQUEUED.load(Ordering::Relaxed),
        broadcast_fallbacks: BROADCAST_FALLBACKS.load(Ordering::Relaxed),
        unicast_fast_enqueued: UNICAST_FAST_ENQUEUED.load(Ordering::Relaxed),
        unicast_fallbacks: UNICAST_FALLBACKS.load(Ordering::Relaxed),
        spatial_queries: SPATIAL_QUERIES.load(Ordering::Relaxed),
        spatial_sectors_scanned: SPATIAL_SECTORS_SCANNED.load(Ordering::Relaxed),
        spatial_sectors_skipped: SPATIAL_SECTORS_SKIPPED.load(Ordering::Relaxed),
        bsp_cache_hits: BSP_CACHE_HITS.load(Ordering::Relaxed),
        bsp_cache_misses: BSP_CACHE_MISSES.load(Ordering::Relaxed),
    }
}
