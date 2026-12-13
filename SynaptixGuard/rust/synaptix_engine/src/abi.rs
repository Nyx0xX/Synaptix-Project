use core::ffi::c_void;

pub const SYNAPTIX_ENGINE_ABI_VERSION: u32 = 1;

pub const SYNAPTIX_FLAG_AES_NI: u32 = 1 << 0;
pub const SYNAPTIX_FLAG_SPATIAL_MIRROR: u32 = 1 << 1;
#[allow(dead_code)]
pub const SYNAPTIX_FLAG_PARITY_AUDIT: u32 = 1 << 2;
pub const SYNAPTIX_FLAG_BSP_CACHE: u32 = 1 << 3;

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct SynaptixEngineInitConfig {
    pub abi_version: u32,
    pub flags: u32,
    pub max_sockets: u32,
    pub reserved: u32,
    pub p_net_process: *mut c_void,

    // Verified CNetProcess offsets
    pub off_net_socket_arr: u32,  // 0x08 + 0x18 = 0x20 (m_NetSocket.m_Socket)
    pub off_socket_stride: u32,   // 0x98
    pub off_sock_accept: u32,     // 0x35
    pub off_sock_sendable: u32,   // 0x36
    pub off_sock_last_send: u32,  // 0x90
    pub off_send_safe: u32,       // 0x374
    pub off_send_safe_size: u32,  // 0x378
    pub off_passable_table: u32,  // 0x44C
    pub off_send_buf_arr: u32,    // 0x10750
    pub off_send_buf_stride: u32, // 0x78
    pub off_cur_time: u32,        // 0x11560
    pub off_cryptor_ptr: u32,     // 0x11568
    pub off_use_crypt: u32,       // 0x11588

    // Verified _NET_BUFFER offsets
    pub off_nb_max_size: u32,     // 0x00
    pub off_nb_etr_size: u32,     // 0x04
    pub off_nb_pop_rot: u32,      // 0x08
    pub off_nb_pop_pnt: u32,      // 0x0C
    pub off_nb_push_rot: u32,     // 0x10
    pub off_nb_push_pnt: u32,     // 0x14
    pub off_nb_main_buf: u32,     // 0x18
    pub off_nb_cs_push: u32,      // 0x20
    pub off_nb_cs_pop: u32,       // 0x48
}

unsafe impl Send for SynaptixEngineInitConfig {}
unsafe impl Sync for SynaptixEngineInitConfig {}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct SynaptixEngineStats {
    pub aes_ni_available: u32,
    pub broadcast_batches: u64,
    pub broadcast_packets_enqueued: u64,
    pub broadcast_fallbacks: u64,
    pub unicast_fast_enqueued: u64,
    pub unicast_fallbacks: u64,
    pub spatial_queries: u64,
    pub spatial_sectors_scanned: u64,
    pub spatial_sectors_skipped: u64,
    pub bsp_cache_hits: u64,
    pub bsp_cache_misses: u64,
}

pub const SYNAPTIX_BITSET_WORDS: usize = 40;

#[repr(C, align(64))]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SynaptixPlayerBitset {
    pub words: [u64; SYNAPTIX_BITSET_WORDS],
}

impl Default for SynaptixPlayerBitset {
    fn default() -> Self {
        Self {
            words: [0u64; SYNAPTIX_BITSET_WORDS],
        }
    }
}
