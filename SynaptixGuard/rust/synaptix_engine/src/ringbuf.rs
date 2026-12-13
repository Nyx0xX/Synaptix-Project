use core::ffi::c_void;
use core::ptr;
use core::sync::atomic::Ordering;

use crate::abi::{SynaptixEngineInitConfig, SYNAPTIX_FLAG_AES_NI};
use crate::crypto::{build_encrypted_wire_frame, MAX_WIRE_FRAME};
use crate::stats::{
    AES_NI_AVAILABLE, BROADCAST_BATCHES, BROADCAST_FALLBACKS, BROADCAST_PACKETS_ENQUEUED,
    UNICAST_FALLBACKS, UNICAST_FAST_ENQUEUED,
};

#[link(name = "kernel32")]
extern "system" {
    fn EnterCriticalSection(lpCriticalSection: *mut c_void);
    fn LeaveCriticalSection(lpCriticalSection: *mut c_void);
}

#[inline]
unsafe fn read_u8(base: *const u8, off: u32) -> u8 {
    *base.add(off as usize)
}

#[inline]
unsafe fn read_u32(base: *const u8, off: u32) -> u32 {
    ptr::read(base.add(off as usize) as *const u32)
}

#[inline]
unsafe fn write_u32(base: *mut u8, off: u32, val: u32) {
    ptr::write(base.add(off as usize) as *mut u32, val);
}

#[inline]
unsafe fn read_ptr(base: *const u8, off: u32) -> *mut u8 {
    ptr::read(base.add(off as usize) as *const *mut u8)
}

/// Computes `(push_rot - pop_rot) * max_size + (push_pnt - pop_pnt)` identical to `_NET_BUFFER::GetLeftLoadSize`.
#[inline]
pub fn calc_left_load_size(
    max_size: i32,
    pop_rot: u32,
    pop_pnt: u32,
    push_rot: u32,
    push_pnt: u32,
) -> i32 {
    let rot_diff = (push_rot as i32).wrapping_sub(pop_rot as i32);
    let pnt_diff = (push_pnt as i32).wrapping_sub(pop_pnt as i32);
    rot_diff.wrapping_mul(max_size).wrapping_add(pnt_diff)
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum RingPushResult {
    Enqueued,
    Skipped,
    OverflowFallback,
}

/// Thread-safe ring-buffer push matching `CNetProcess::LoadSendMsg @ 0x3CACB0`:
/// 1. Validates socket `m_bAccept`, `m_bSendable`, `m_bPassablePacket`.
/// 2. Acquires `m_csPop` then `m_csPush` (exact native lock order) to check `GetLeftLoadSize`,
///    `m_bSendSafe`, `m_nMaxSize` overflow, and `dwMaxLeftSize` linear headroom.
/// 3. Releases `m_csPop` before copying into `m_sMainBuffer` + wrap-copying tail, then updates
///    `m_dwPushPnt` / `m_dwPushRot` atomically under `m_csPush`.
///
/// # Safety
/// Caller must ensure `cfg` offsets match `net_process`, and `wire_frame` has valid length.
#[inline]
unsafe fn push_wire_frame_to_socket(
    cfg: &SynaptixEngineInitConfig,
    net_proc: *mut u8,
    client_index: u32,
    msg_type: [u8; 2],
    plain_header_len: u16,
    wire_frame: &[u8],
) -> RingPushResult {
    if client_index >= cfg.max_sockets {
        return RingPushResult::Skipped;
    }

    let socket_base = read_ptr(net_proc, cfg.off_net_socket_arr);
    let send_buf_base = read_ptr(net_proc, cfg.off_send_buf_arr);
    if socket_base.is_null() || send_buf_base.is_null() {
        return RingPushResult::OverflowFallback;
    }

    let p_socket = socket_base.add((client_index as usize) * (cfg.off_socket_stride as usize));
    if read_u8(p_socket, cfg.off_sock_accept) == 0 {
        return RingPushResult::Skipped;
    }

    let pass_off = cfg.off_passable_table + (msg_type[0] as u32) * 256 + (msg_type[1] as u32);
    let passable = read_u8(net_proc, pass_off);
    if read_u8(p_socket, cfg.off_sock_sendable) == 0 && passable != 0 {
        return RingPushResult::Skipped;
    }

    let p_nb = send_buf_base.add((client_index as usize) * (cfg.off_send_buf_stride as usize));
    let cs_push = p_nb.add(cfg.off_nb_cs_push as usize) as *mut c_void;
    let cs_pop = p_nb.add(cfg.off_nb_cs_pop as usize) as *mut c_void;

    EnterCriticalSection(cs_pop);
    EnterCriticalSection(cs_push);

    let max_size = read_u32(p_nb, cfg.off_nb_max_size) as i32;
    let etr_size = read_u32(p_nb, cfg.off_nb_etr_size) as i32;
    let pop_rot = read_u32(p_nb, cfg.off_nb_pop_rot);
    let pop_pnt = read_u32(p_nb, cfg.off_nb_pop_pnt);
    let push_rot = read_u32(p_nb, cfg.off_nb_push_rot);
    let push_pnt = read_u32(p_nb, cfg.off_nb_push_pnt);
    let main_buf = read_ptr(p_nb, cfg.off_nb_main_buf);

    if max_size <= 0 || main_buf.is_null() {
        LeaveCriticalSection(cs_push);
        LeaveCriticalSection(cs_pop);
        return RingPushResult::OverflowFallback;
    }

    let left_load = calc_left_load_size(max_size, pop_rot, pop_pnt, push_rot, push_pnt);
    let send_safe = read_u8(net_proc, cfg.off_send_safe);
    let send_safe_size = read_u32(net_proc, cfg.off_send_safe_size);
    if send_safe != 0 && (left_load as u32) > send_safe_size && passable != 0 {
        LeaveCriticalSection(cs_push);
        LeaveCriticalSection(cs_pop);
        return RingPushResult::Skipped;
    }

    let max_left_size = (max_size + etr_size).saturating_sub(push_pnt as i32);
    if (plain_header_len as i32) > max_left_size {
        LeaveCriticalSection(cs_push);
        LeaveCriticalSection(cs_pop);
        return RingPushResult::OverflowFallback;
    }

    let wire_len = wire_frame.len();
    let wire_len_i32 = match i32::try_from(wire_len) {
        Ok(v) => v,
        Err(_) => {
            LeaveCriticalSection(cs_push);
            LeaveCriticalSection(cs_pop);
            return RingPushResult::OverflowFallback;
        }
    };

    if wire_len_i32 > max_left_size {
        LeaveCriticalSection(cs_push);
        LeaveCriticalSection(cs_pop);
        return RingPushResult::OverflowFallback;
    }

    match wire_len_i32.checked_add(left_load) {
        Some(total) if total <= max_size => {}
        _ => {
            // Must delegate to native LoadSendMsg so ExpulsionSocket fires identically.
            LeaveCriticalSection(cs_push);
            LeaveCriticalSection(cs_pop);
            return RingPushResult::OverflowFallback;
        }
    }

    // Release m_csPop before memcpy while holding m_csPush so AddPushPos stays atomic.
    LeaveCriticalSection(cs_pop);

    let max_u = max_size as usize;
    let push_u = push_pnt as usize;
    let left_buf_size = max_u.saturating_sub(push_u);

    ptr::copy_nonoverlapping(wire_frame.as_ptr(), main_buf.add(push_u), wire_len);
    if left_buf_size < wire_len {
        let wrapped = wire_len - left_buf_size;
        ptr::copy_nonoverlapping(main_buf.add(max_u), main_buf, wrapped);
    }

    let next_pnt = push_u + wire_len;
    if next_pnt >= max_u {
        write_u32(p_nb, cfg.off_nb_push_pnt, (next_pnt % max_u) as u32);
        write_u32(p_nb, cfg.off_nb_push_rot, push_rot.wrapping_add(1));
    } else {
        write_u32(p_nb, cfg.off_nb_push_pnt, next_pnt as u32);
    }

    LeaveCriticalSection(cs_push);

    let cur_time = read_u32(net_proc, cfg.off_cur_time);
    write_u32(p_socket, cfg.off_sock_last_send, cur_time);
    RingPushResult::Enqueued
}

/// Prepares the sealed wire frame (encrypted once via AES-NI or plain `_MSG_HEADER` if non-crypt)
/// into `out_frame`, returning `Some(wire_len)` or `None` if native fallback is required.
unsafe fn build_wire_frame_for_process(
    cfg: &SynaptixEngineInitConfig,
    net_proc: *mut u8,
    msg_type: [u8; 2],
    payload: &[u8],
    out_frame: &mut [u8; MAX_WIRE_FRAME],
) -> Option<usize> {
    let cryptor_ptr = read_ptr(net_proc, cfg.off_cryptor_ptr);
    let use_crypt = read_u8(net_proc, cfg.off_use_crypt);

    if !cryptor_ptr.is_null() && use_crypt != 0 {
        if (cfg.flags & SYNAPTIX_FLAG_AES_NI) == 0 || !AES_NI_AVAILABLE.load(Ordering::Relaxed) {
            return None;
        }
        // AES_KEY lives at VCAES + 0x08 (right past vtable)
        let aes_key_ptr = cryptor_ptr.add(8) as *const u8;
        build_encrypted_wire_frame(aes_key_ptr, msg_type, payload, out_frame.as_mut_ptr())
    } else {
        let plain_len = 4usize.checked_add(payload.len())?;
        if plain_len > MAX_WIRE_FRAME {
            return None;
        }
        let len_le = (plain_len as u16).to_le_bytes();
        out_frame[0] = len_le[0];
        out_frame[1] = len_le[1];
        out_frame[2] = msg_type[0];
        out_frame[3] = msg_type[1];
        if !payload.is_empty() {
            out_frame[4..4 + payload.len()].copy_from_slice(payload);
        }
        Some(plain_len)
    }
}

pub unsafe fn broadcast_batch_impl(
    cfg: &SynaptixEngineInitConfig,
    net_proc: *mut u8,
    msg_type: [u8; 2],
    payload: &[u8],
    recipients: &[u16],
    out_overflow_indices: &mut [u16],
    out_overflow_count: &mut u32,
) -> i32 {
    *out_overflow_count = 0;
    if recipients.is_empty() {
        return 0;
    }

    let plain_header_len = match 4u16.checked_add(payload.len() as u16) {
        Some(v) => v,
        None => return -1,
    };

    let mut frame = [0u8; MAX_WIRE_FRAME];
    let wire_len = match build_wire_frame_for_process(cfg, net_proc, msg_type, payload, &mut frame)
    {
        Some(len) => len,
        None => {
            BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return -1;
        }
    };

    let wire_slice = &frame[..wire_len];
    let mut enqueued = 0i32;
    let mut overflow_n = 0usize;

    for &idx in recipients {
        match push_wire_frame_to_socket(
            cfg,
            net_proc,
            idx as u32,
            msg_type,
            plain_header_len,
            wire_slice,
        ) {
            RingPushResult::Enqueued => {
                enqueued += 1;
            }
            RingPushResult::Skipped => {}
            RingPushResult::OverflowFallback => {
                if overflow_n < out_overflow_indices.len() {
                    out_overflow_indices[overflow_n] = idx;
                    overflow_n += 1;
                } else {
                    *out_overflow_count = 0;
                    BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
                    return -1;
                }
            }
        }
    }

    *out_overflow_count = overflow_n as u32;
    BROADCAST_BATCHES.fetch_add(1, Ordering::Relaxed);
    if enqueued > 0 {
        BROADCAST_PACKETS_ENQUEUED.fetch_add(enqueued as u64, Ordering::Relaxed);
    }
    enqueued
}

/// Unicast fast-path for `CNetProcess::LoadSendMsg`:
/// Returns `1` (enqueued), `0` (cleanly skipped by socket flags), or `-1` (caller must invoke native `LoadSendMsg`).
pub unsafe fn load_send_msg_impl(
    cfg: &SynaptixEngineInitConfig,
    net_proc: *mut u8,
    client_index: u32,
    msg_type: [u8; 2],
    payload: &[u8],
) -> i32 {
    if client_index >= cfg.max_sockets {
        return 0;
    }

    let plain_header_len = match 4u16.checked_add(payload.len() as u16) {
        Some(v) => v,
        None => {
            UNICAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return -1;
        }
    };

    let mut frame = [0u8; MAX_WIRE_FRAME];
    let wire_len = match build_wire_frame_for_process(cfg, net_proc, msg_type, payload, &mut frame)
    {
        Some(len) => len,
        None => {
            UNICAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return -1;
        }
    };

    match push_wire_frame_to_socket(
        cfg,
        net_proc,
        client_index,
        msg_type,
        plain_header_len,
        &frame[..wire_len],
    ) {
        RingPushResult::Enqueued => {
            UNICAST_FAST_ENQUEUED.fetch_add(1, Ordering::Relaxed);
            1
        }
        RingPushResult::Skipped => 0,
        RingPushResult::OverflowFallback => {
            UNICAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            -1
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn left_load_size_matches_native_formula() {
        assert_eq!(calc_left_load_size(65536, 0, 100, 0, 250), 150);
        assert_eq!(calc_left_load_size(65536, 4, 65000, 5, 100), 636);
        assert_eq!(calc_left_load_size(65536, 3, 300, 3, 300), 0);
    }
}
