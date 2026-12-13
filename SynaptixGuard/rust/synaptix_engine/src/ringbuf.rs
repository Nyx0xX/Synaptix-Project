use core::ffi::c_void;
use core::mem::MaybeUninit;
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
pub(crate) unsafe fn push_wire_frame_to_socket(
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
/// directly into uninitialized `out_frame`, returning `Some(wire_len)` with `out_frame[..wire_len]`
/// fully initialized, or `None` if native fallback is required.
///
/// # Safety
/// `out_frame` must point to at least `MAX_WIRE_FRAME` writable bytes.
pub(crate) unsafe fn build_wire_frame_for_process(
    cfg: &SynaptixEngineInitConfig,
    net_proc: *mut u8,
    msg_type: [u8; 2],
    payload: &[u8],
    out_frame: *mut u8,
) -> Option<usize> {
    let cryptor_ptr = read_ptr(net_proc, cfg.off_cryptor_ptr);
    let use_crypt = read_u8(net_proc, cfg.off_use_crypt);

    if !cryptor_ptr.is_null() && use_crypt != 0 {
        if (cfg.flags & SYNAPTIX_FLAG_AES_NI) == 0 || !AES_NI_AVAILABLE.load(Ordering::Relaxed) {
            return None;
        }
        // AES_KEY lives at VCAES + 0x08 (right past vtable)
        let aes_key_ptr = cryptor_ptr.add(8) as *const u8;
        build_encrypted_wire_frame(aes_key_ptr, msg_type, payload, out_frame)
    } else {
        let plain_len = 4usize.checked_add(payload.len())?;
        if plain_len > MAX_WIRE_FRAME {
            return None;
        }
        let len_le = (plain_len as u16).to_le_bytes();
        *out_frame.add(0) = len_le[0];
        *out_frame.add(1) = len_le[1];
        *out_frame.add(2) = msg_type[0];
        *out_frame.add(3) = msg_type[1];
        if !payload.is_empty() {
            ptr::copy_nonoverlapping(payload.as_ptr(), out_frame.add(4), payload.len());
        }
        Some(plain_len)
    }
}

/// Fans out a pre-built (and pre-encrypted) wire frame into all recipient `_NET_BUFFER` rings.
/// If `out_overflow_indices` is `Some`, overflow socket indices are recorded up to slice capacity;
/// returning `Err(())` only if that overflow buffer itself runs out of space.
///
/// # Safety
/// `cfg` and `net_proc` must be valid, and `wire_frame` must be a valid sealed frame.
pub(crate) unsafe fn enqueue_prebuilt_frame(
    cfg: &SynaptixEngineInitConfig,
    net_proc: *mut u8,
    msg_type: [u8; 2],
    plain_header_len: u16,
    wire_frame: &[u8],
    recipients: &[u16],
    mut out_overflow_indices: Option<&mut [u16]>,
) -> Result<(i32, u32), ()> {
    let mut enqueued = 0i32;
    let mut overflow_n = 0usize;

    for &idx in recipients {
        match push_wire_frame_to_socket(
            cfg,
            net_proc,
            idx as u32,
            msg_type,
            plain_header_len,
            wire_frame,
        ) {
            RingPushResult::Enqueued => {
                enqueued += 1;
            }
            RingPushResult::Skipped => {}
            RingPushResult::OverflowFallback => {
                if let Some(ref mut ov_buf) = out_overflow_indices {
                    if overflow_n < ov_buf.len() {
                        ov_buf[overflow_n] = idx;
                        overflow_n += 1;
                    } else {
                        return Err(());
                    }
                } else {
                    overflow_n += 1;
                }
            }
        }
    }

    Ok((enqueued, overflow_n as u32))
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

    let mut frame = MaybeUninit::<[u8; MAX_WIRE_FRAME]>::uninit();
    let frame_ptr = frame.as_mut_ptr() as *mut u8;
    let wire_len = match build_wire_frame_for_process(cfg, net_proc, msg_type, payload, frame_ptr) {
        Some(len) => len,
        None => {
            BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return -1;
        }
    };

    let wire_slice = core::slice::from_raw_parts(frame_ptr as *const u8, wire_len);
    let (enqueued, overflow_n) = match enqueue_prebuilt_frame(
        cfg,
        net_proc,
        msg_type,
        plain_header_len,
        wire_slice,
        recipients,
        Some(out_overflow_indices),
    ) {
        Ok(res) => res,
        Err(()) => {
            *out_overflow_count = 0;
            BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return -1;
        }
    };

    *out_overflow_count = overflow_n;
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

    let mut frame = MaybeUninit::<[u8; MAX_WIRE_FRAME]>::uninit();
    let frame_ptr = frame.as_mut_ptr() as *mut u8;
    let wire_len = match build_wire_frame_for_process(cfg, net_proc, msg_type, payload, frame_ptr) {
        Some(len) => len,
        None => {
            UNICAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return -1;
        }
    };

    let wire_slice = core::slice::from_raw_parts(frame_ptr as *const u8, wire_len);
    match push_wire_frame_to_socket(
        cfg,
        net_proc,
        client_index,
        msg_type,
        plain_header_len,
        wire_slice,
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

    #[link(name = "kernel32")]
    extern "system" {
        fn InitializeCriticalSection(lpCriticalSection: *mut c_void);
        fn DeleteCriticalSection(lpCriticalSection: *mut c_void);
    }

    #[repr(C)]
    struct MockNetBuffer {
        max_size: u32,
        etr_size: u32,
        pop_rot: u32,
        pop_pnt: u32,
        push_rot: u32,
        push_pnt: u32,
        main_buf: *mut u8,
        cs_push: [u8; 40],
        cs_pop: [u8; 40],
    }

    struct MockProcess {
        net_proc: Vec<u8>,
        sockets: Vec<u8>,
        send_bufs: Vec<MockNetBuffer>,
        ring_mem: Vec<Vec<u8>>,
        cfg: SynaptixEngineInitConfig,
    }

    impl MockProcess {
        unsafe fn new(max_sockets: usize, max_size: u32, etr_size: u32) -> Self {
            let mut net_proc = vec![0u8; 0x12000];
            let socket_stride = 0x98usize;
            let mut sockets = vec![0u8; max_sockets * socket_stride];
            let mut send_bufs = Vec::with_capacity(max_sockets);
            let mut ring_mem = Vec::with_capacity(max_sockets);

            for i in 0..max_sockets {
                let mut ring = vec![0u8; (max_size + etr_size) as usize];
                let mut nb = MockNetBuffer {
                    max_size,
                    etr_size,
                    pop_rot: 0,
                    pop_pnt: 0,
                    push_rot: 0,
                    push_pnt: 0,
                    main_buf: ring.as_mut_ptr(),
                    cs_push: [0u8; 40],
                    cs_pop: [0u8; 40],
                };
                InitializeCriticalSection(nb.cs_push.as_mut_ptr() as *mut c_void);
                InitializeCriticalSection(nb.cs_pop.as_mut_ptr() as *mut c_void);
                send_bufs.push(nb);
                ring_mem.push(ring);
                // Mark socket accepted and sendable
                sockets[i * socket_stride + 0x35] = 1;
                sockets[i * socket_stride + 0x36] = 1;
            }

            let sock_ptr = sockets.as_mut_ptr();
            let buf_ptr = send_bufs.as_mut_ptr() as *mut u8;
            ptr::write(net_proc.as_mut_ptr().add(0x20) as *mut *mut u8, sock_ptr);
            ptr::write(net_proc.as_mut_ptr().add(0x10750) as *mut *mut u8, buf_ptr);
            ptr::write(net_proc.as_mut_ptr().add(0x11560) as *mut u32, 12345u32);

            let cfg = SynaptixEngineInitConfig {
                abi_version: crate::abi::SYNAPTIX_ENGINE_ABI_VERSION,
                flags: 0,
                max_sockets: max_sockets as u32,
                reserved: 0,
                p_net_process: net_proc.as_mut_ptr() as *mut c_void,
                off_net_socket_arr: 0x20,
                off_socket_stride: socket_stride as u32,
                off_sock_accept: 0x35,
                off_sock_sendable: 0x36,
                off_sock_last_send: 0x90,
                off_send_safe: 0x374,
                off_send_safe_size: 0x378,
                off_passable_table: 0x44C,
                off_send_buf_arr: 0x10750,
                off_send_buf_stride: core::mem::size_of::<MockNetBuffer>() as u32,
                off_cur_time: 0x11560,
                off_cryptor_ptr: 0x11568,
                off_use_crypt: 0x11588,
                off_nb_max_size: 0x00,
                off_nb_etr_size: 0x04,
                off_nb_pop_rot: 0x08,
                off_nb_pop_pnt: 0x0C,
                off_nb_push_rot: 0x10,
                off_nb_push_pnt: 0x14,
                off_nb_main_buf: 0x18,
                off_nb_cs_push: 0x20,
                off_nb_cs_pop: 0x20 + 40,
            };

            Self {
                net_proc,
                sockets,
                send_bufs,
                ring_mem,
                cfg,
            }
        }
    }

    impl Drop for MockProcess {
        fn drop(&mut self) {
            unsafe {
                for nb in &mut self.send_bufs {
                    DeleteCriticalSection(nb.cs_push.as_mut_ptr() as *mut c_void);
                    DeleteCriticalSection(nb.cs_pop.as_mut_ptr() as *mut c_void);
                }
            }
        }
    }

    #[test]
    fn left_load_size_matches_native_formula() {
        assert_eq!(calc_left_load_size(65536, 0, 100, 0, 250), 150);
        assert_eq!(calc_left_load_size(65536, 4, 65000, 5, 100), 636);
        assert_eq!(calc_left_load_size(65536, 3, 300, 3, 300), 0);
    }

    #[test]
    fn wire_len_wrap_boundary_and_overflow_protection() {
        unsafe {
            let mut mock = MockProcess::new(4, 128, 32);
            // Case 1: Wrap boundary where plain_header_len (5) fits in left_load,
            // AND wire_len (19) wraps across max_size=128 using etr_size=32.
            mock.send_bufs[0].pop_rot = 0;
            mock.send_bufs[0].pop_pnt = 120;
            mock.send_bufs[0].push_rot = 0;
            mock.send_bufs[0].push_pnt = 120;
            let frame: Vec<u8> = (0..19u8).map(|i| 0xA0 + i).collect();

            let res = push_wire_frame_to_socket(
                &mock.cfg,
                mock.net_proc.as_mut_ptr(),
                0,
                [1, 2],
                5,
                &frame,
            );
            assert_eq!(res, RingPushResult::Enqueued);
            assert_eq!(mock.send_bufs[0].push_rot, 1);
            assert_eq!(mock.send_bufs[0].push_pnt, 11); // (120 + 19) % 128 = 11
            assert_eq!(&mock.ring_mem[0][120..128], &frame[0..8]);
            assert_eq!(&mock.ring_mem[0][0..11], &frame[8..19]);

            // Case 2: Overflow protection when plain_header_len (5) + left_load (115) <= 128,
            // but wire_len (19) + left_load (115) = 134 > 128! Must return OverflowFallback.
            mock.send_bufs[1].pop_rot = 0;
            mock.send_bufs[1].pop_pnt = 5;
            mock.send_bufs[1].push_rot = 0;
            mock.send_bufs[1].push_pnt = 120; // left_load = 115
            let res_ov = push_wire_frame_to_socket(
                &mock.cfg,
                mock.net_proc.as_mut_ptr(),
                1,
                [1, 2],
                5,
                &frame,
            );
            assert_eq!(res_ov, RingPushResult::OverflowFallback);
            assert_eq!(mock.send_bufs[1].push_pnt, 120);
        }
    }

    #[test]
    fn enqueue_prebuilt_frame_fans_out_and_handles_skips() {
        unsafe {
            let mut mock = MockProcess::new(4, 256, 64);
            // Socket 2 is not accepted -> Skipped
            mock.sockets[2 * 0x98 + 0x35] = 0;
            // Socket 3 is nearly full -> OverflowFallback
            mock.send_bufs[3].pop_rot = 0;
            mock.send_bufs[3].pop_pnt = 0;
            mock.send_bufs[3].push_rot = 0;
            mock.send_bufs[3].push_pnt = 250;

            let frame = [19u8, 0, 5, 7, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15];
            let recips = [0u16, 1, 2, 3];
            let mut ov = [0u16; 4];

            let (enq, ov_count) = enqueue_prebuilt_frame(
                &mock.cfg,
                mock.net_proc.as_mut_ptr(),
                [5, 7],
                8,
                &frame,
                &recips,
                Some(&mut ov),
            )
            .expect("fanout succeeded");

            assert_eq!(enq, 2);
            assert_eq!(ov_count, 1);
            assert_eq!(ov[0], 3);
            assert_eq!(&mock.ring_mem[0][..frame.len()], &frame);
            assert_eq!(&mock.ring_mem[1][..frame.len()], &frame);
        }
    }
}
