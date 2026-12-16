#![allow(clippy::missing_safety_doc)]

mod abi;
mod bsp_cache;
mod crypto;
mod license;
mod ringbuf;
mod spatial;
mod stats;

pub use license::{
    synaptix_engine_get_hwid, synaptix_engine_verify_license,
    synaptix_engine_verify_license_bytes,
};

use core::ffi::c_void;
use core::sync::atomic::{AtomicPtr, Ordering};
use std::panic::{catch_unwind, AssertUnwindSafe};

use abi::{
    SynaptixEngineInitConfig, SynaptixEngineStats, SynaptixPlayerBitset,
    SYNAPTIX_ENGINE_ABI_VERSION, SYNAPTIX_FLAG_AES_NI, SYNAPTIX_FLAG_BSP_CACHE,
    SYNAPTIX_FLAG_SPATIAL_MIRROR,
};

/// Lock-free immutable config pointer published on `synaptix_engine_init`.
/// Leaked for `'static` lifetime so hot-path readers perform a single Acquire load
/// with zero `RwLock` overhead and zero UAF risk across `shutdown`/re-init.
static ENGINE_CONFIG_PTR: AtomicPtr<SynaptixEngineInitConfig> =
    AtomicPtr::new(core::ptr::null_mut());

#[inline(always)]
pub(crate) fn load_config() -> Option<&'static SynaptixEngineInitConfig> {
    let ptr = ENGINE_CONFIG_PTR.load(Ordering::Acquire);
    if ptr.is_null() {
        None
    } else {
        // SAFETY: Any non-null pointer stored in ENGINE_CONFIG_PTR comes from Box::into_raw
        // and is never freed during the process lifetime.
        Some(unsafe { &*ptr })
    }
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_init(cfg: *const SynaptixEngineInitConfig) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if cfg.is_null() {
            return -1;
        }
        let c = *cfg;
        if c.abi_version != SYNAPTIX_ENGINE_ABI_VERSION || c.max_sockets == 0 {
            return -2;
        }

        let has_aes = crypto::cpu_has_aesni() && ((c.flags & SYNAPTIX_FLAG_AES_NI) != 0);
        stats::AES_NI_AVAILABLE.store(has_aes, Ordering::Relaxed);
        stats::reset_stats();

        if (c.flags & SYNAPTIX_FLAG_SPATIAL_MIRROR) != 0 {
            spatial::init_mirror();
        } else {
            spatial::shutdown_mirror();
        }

        if (c.flags & SYNAPTIX_FLAG_BSP_CACHE) != 0 {
            bsp_cache::init_bsp_cache();
        } else {
            bsp_cache::shutdown_bsp_cache();
        }

        let leaked = Box::into_raw(Box::new(c));
        ENGINE_CONFIG_PTR.store(leaked, Ordering::Release);

        0
    }));

    res.unwrap_or(-99)
}

#[no_mangle]
pub extern "C" fn synaptix_engine_shutdown() {
    let _ = catch_unwind(|| {
        ENGINE_CONFIG_PTR.store(core::ptr::null_mut(), Ordering::Release);
        spatial::shutdown_mirror();
        bsp_cache::shutdown_bsp_cache();
        stats::AES_NI_AVAILABLE.store(false, Ordering::Relaxed);
    });
}

/// Cryptographic self-test helper for `ZoneEngine::Install`.
/// Encrypts `plain[0..plain_len]` with hardware AES-NI using `aes_key_ptr`
/// (pointer to ZoneServer `AES_KEY` at `VCAES + 0x08`) into `out_enc[0..out_cap]`.
/// Returns ciphertext byte length on success, or negative error code.
#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_self_test_encrypt(
    aes_key_ptr: *const u8,
    plain: *const u8,
    plain_len: u32,
    out_enc: *mut u8,
    out_cap: u32,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if aes_key_ptr.is_null() || plain.is_null() || out_enc.is_null() || plain_len == 0 {
            return -1;
        }
        if !crypto::cpu_has_aesni() {
            return -2;
        }
        let slice = core::slice::from_raw_parts(plain, plain_len as usize);
        match crypto::encrypt_raw_vcaes_aesni(aes_key_ptr, slice, out_enc, out_cap as usize) {
            Some(len) => len as i32,
            None => -3,
        }
    }));

    res.unwrap_or(-99)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_broadcast_batch(
    net_process: *mut c_void,
    msg_type: *const u8,
    payload: *const u8,
    payload_len: u16,
    recipients: *const u16,
    recipient_count: u32,
    out_overflow_indices: *mut u16,
    out_overflow_count: *mut u32,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if net_process.is_null()
            || msg_type.is_null()
            || out_overflow_indices.is_null()
            || out_overflow_count.is_null()
        {
            return -1;
        }
        if recipient_count == 0 || recipients.is_null() {
            *out_overflow_count = 0;
            return 0;
        }
        if payload_len > 0 && payload.is_null() {
            return -1;
        }

        let Some(cfg) = load_config() else {
            return -1;
        };

        let type_arr = [*msg_type, *msg_type.add(1)];
        let payload_slice = if payload_len == 0 {
            &[]
        } else {
            core::slice::from_raw_parts(payload, payload_len as usize)
        };
        let recip_slice = core::slice::from_raw_parts(recipients, recipient_count as usize);
        let ov_slice = core::slice::from_raw_parts_mut(out_overflow_indices, recipient_count as usize);

        ringbuf::broadcast_batch_impl(
            cfg,
            net_process as *mut u8,
            type_arr,
            payload_slice,
            recip_slice,
            ov_slice,
            &mut *out_overflow_count,
        )
    }));

    res.unwrap_or(-1)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_load_send_msg(
    net_process: *mut c_void,
    client_index: u32,
    msg_type: *const u8,
    payload: *const u8,
    payload_len: u16,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if net_process.is_null() || msg_type.is_null() {
            return -1;
        }
        if payload_len > 0 && payload.is_null() {
            return -1;
        }

        let Some(cfg) = load_config() else {
            return -1;
        };

        let type_arr = [*msg_type, *msg_type.add(1)];
        let payload_slice = if payload_len == 0 {
            &[]
        } else {
            core::slice::from_raw_parts(payload, payload_len as usize)
        };

        ringbuf::load_send_msg_impl(cfg, net_process as *mut u8, client_index, type_arr, payload_slice)
    }));

    res.unwrap_or(-1)
}

#[no_mangle]
pub extern "C" fn synaptix_engine_sector_enter(
    map_ptr: usize,
    layer: u16,
    sector: u32,
    player_index: u16,
    obj_ptr: usize,
    obj_serial: u32,
) {
    let _ = catch_unwind(|| {
        spatial::sector_enter(map_ptr, layer, sector, player_index, obj_ptr, obj_serial);
    });
}

#[no_mangle]
pub extern "C" fn synaptix_engine_sector_exit(
    map_ptr: usize,
    layer: u16,
    sector: u32,
    player_index: u16,
) {
    let _ = catch_unwind(|| {
        spatial::sector_exit(map_ptr, layer, sector, player_index);
    });
}

#[no_mangle]
pub extern "C" fn synaptix_engine_sector_move(
    map_ptr: usize,
    layer: u16,
    old_sector: u32,
    new_sector: u32,
    player_index: u16,
    obj_ptr: usize,
    obj_serial: u32,
) {
    let _ = catch_unwind(|| {
        spatial::sector_move(map_ptr, layer, old_sector, new_sector, player_index, obj_ptr, obj_serial);
    });
}

#[no_mangle]
pub extern "C" fn synaptix_engine_set_player_user_dgr(player_index: u16, user_dgr: u8) {
    let _ = catch_unwind(|| {
        spatial::set_player_user_dgr(player_index, user_dgr);
    });
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_query_rect_players(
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
    let res = catch_unwind(AssertUnwindSafe(|| {
        spatial::query_rect_players(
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
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_query_rect_bitset(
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
    out_bitset: *mut SynaptixPlayerBitset,
) -> u32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        spatial::query_rect_bitset(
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
            out_bitset,
        )
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_bsp_lookup(
    level_ptr: usize,
    x: f32,
    y: f32,
    z: f32,
    out_y: *mut f32,
) -> i32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if out_y.is_null() {
            return 0;
        }
        if let Some(cached) = bsp_cache::lookup(level_ptr, x, y, z) {
            *out_y = cached;
            1
        } else {
            0
        }
    }));
    res.unwrap_or(0)
}

#[no_mangle]
pub extern "C" fn synaptix_engine_bsp_store(
    level_ptr: usize,
    x: f32,
    y: f32,
    z: f32,
    result_y: f32,
) {
    let _ = catch_unwind(|| {
        bsp_cache::store(level_ptr, x, y, z, result_y);
    });
}

#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_get_stats(out_stats: *mut SynaptixEngineStats) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !out_stats.is_null() {
            *out_stats = stats::snapshot_stats();
        }
    }));
}

#[cfg(test)]
pub(crate) static TEST_GLOBAL_LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lock_free_config_init_shutdown_and_stats_ffi() {
        let _guard = TEST_GLOBAL_LOCK.lock().unwrap();
        unsafe {
            assert!(load_config().is_none());
            assert_eq!(synaptix_engine_init(core::ptr::null()), -1);

            let cfg = SynaptixEngineInitConfig {
                abi_version: SYNAPTIX_ENGINE_ABI_VERSION,
                flags: SYNAPTIX_FLAG_SPATIAL_MIRROR | SYNAPTIX_FLAG_BSP_CACHE,
                max_sockets: 64,
                reserved: 0,
                p_net_process: core::ptr::null_mut(),
                off_net_socket_arr: 0,
                off_socket_stride: 0,
                off_sock_accept: 0,
                off_sock_sendable: 0,
                off_sock_last_send: 0,
                off_send_safe: 0,
                off_send_safe_size: 0,
                off_passable_table: 0,
                off_send_buf_arr: 0,
                off_send_buf_stride: 0,
                off_cur_time: 0,
                off_cryptor_ptr: 0,
                off_use_crypt: 0,
                off_nb_max_size: 0,
                off_nb_etr_size: 0,
                off_nb_pop_rot: 0,
                off_nb_pop_pnt: 0,
                off_nb_push_rot: 0,
                off_nb_push_pnt: 0,
                off_nb_main_buf: 0,
                off_nb_cs_push: 0,
                off_nb_cs_pop: 0,
            };

            assert_eq!(synaptix_engine_init(&cfg), 0);
            assert_eq!(load_config().unwrap().max_sockets, 64);

            synaptix_engine_sector_enter(0x2000, 0, 10, 5, 0, 555);
            let mut bs = SynaptixPlayerBitset::default();
            let n = synaptix_engine_query_rect_bitset(0x2000, 0, 0, 0, 15, 15, 16, -1, 0, 0, &mut bs);
            assert_eq!(n, 1);
            assert!(bs.test(5));

            let mut st = SynaptixEngineStats::default();
            synaptix_engine_get_stats(&mut st);
            assert!(st.spatial_queries >= 1);

            synaptix_engine_shutdown();
            assert!(load_config().is_none());
        }
    }
}
