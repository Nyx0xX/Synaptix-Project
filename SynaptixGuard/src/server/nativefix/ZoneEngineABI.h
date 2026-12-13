#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t SYNAPTIX_ENGINE_ABI_VERSION = 1;

constexpr uint32_t SYNAPTIX_FLAG_AES_NI         = (1u << 0);
constexpr uint32_t SYNAPTIX_FLAG_SPATIAL_MIRROR = (1u << 1);
constexpr uint32_t SYNAPTIX_FLAG_PARITY_AUDIT   = (1u << 2);
constexpr uint32_t SYNAPTIX_FLAG_BSP_CACHE      = (1u << 3);

struct SynaptixEngineInitConfig {
    uint32_t abi_version;
    uint32_t flags;
    uint32_t max_sockets;
    uint32_t reserved;
    void*    p_net_process;

    // Verified CNetProcess offsets
    uint32_t off_net_socket_arr;  // 0x20 (m_NetSocket + 0x18)
    uint32_t off_socket_stride;   // 0x98
    uint32_t off_sock_accept;     // 0x35
    uint32_t off_sock_sendable;   // 0x36
    uint32_t off_sock_last_send;  // 0x90
    uint32_t off_send_safe;       // 0x374
    uint32_t off_send_safe_size;  // 0x378
    uint32_t off_passable_table;  // 0x44C
    uint32_t off_send_buf_arr;    // 0x10750
    uint32_t off_send_buf_stride; // 0x78
    uint32_t off_cur_time;        // 0x11560
    uint32_t off_cryptor_ptr;     // 0x11568
    uint32_t off_use_crypt;       // 0x11588

    // Verified _NET_BUFFER offsets
    uint32_t off_nb_max_size;     // 0x00
    uint32_t off_nb_etr_size;     // 0x04
    uint32_t off_nb_pop_rot;      // 0x08
    uint32_t off_nb_pop_pnt;      // 0x0C
    uint32_t off_nb_push_rot;     // 0x10
    uint32_t off_nb_push_pnt;     // 0x14
    uint32_t off_nb_main_buf;     // 0x18
    uint32_t off_nb_cs_push;      // 0x20
    uint32_t off_nb_cs_pop;       // 0x48
};

struct SynaptixEngineStats {
    uint32_t aes_ni_available;
    uint64_t broadcast_batches;
    uint64_t broadcast_packets_enqueued;
    uint64_t broadcast_fallbacks;
    uint64_t unicast_fast_enqueued;
    uint64_t unicast_fallbacks;
    uint64_t spatial_queries;
    uint64_t spatial_sectors_scanned;
    uint64_t spatial_sectors_skipped;
    uint64_t bsp_cache_hits;
    uint64_t bsp_cache_misses;
};

constexpr uint32_t SYNAPTIX_BITSET_WORDS = 40; // 40 * 64 = 2,560 bits (>= 2,532 players)

#ifdef __cplusplus
struct alignas(64) SynaptixPlayerBitset {
    uint64_t words[SYNAPTIX_BITSET_WORDS];
};
#else
typedef struct SynaptixPlayerBitset {
    uint64_t words[40];
} SynaptixPlayerBitset;
#endif

int32_t synaptix_engine_init(const SynaptixEngineInitConfig* cfg);
void    synaptix_engine_shutdown(void);

int32_t synaptix_engine_self_test_encrypt(
    const uint8_t* aes_key_ptr,
    const uint8_t* plain,
    uint32_t plain_len,
    uint8_t* out_enc,
    uint32_t out_cap
);

int32_t synaptix_engine_broadcast_batch(
    void*          net_process,
    const uint8_t* msg_type,
    const uint8_t* payload,
    uint16_t       payload_len,
    const uint16_t* recipients,
    uint32_t       recipient_count,
    uint16_t*      out_overflow_indices,
    uint32_t*      out_overflow_count
);

uint32_t synaptix_broadcast_encrypted(
    void*           p_net_process,
    const uint8_t*  p_type2,
    const uint8_t*  p_payload,
    uint16_t        payload_len,
    const uint16_t* p_recipients,
    uint32_t        recipient_count
);

int32_t synaptix_engine_load_send_msg(
    void*          net_process,
    uint32_t       client_index,
    const uint8_t* msg_type,
    const uint8_t* payload,
    uint16_t       payload_len
);

void synaptix_engine_sector_enter(
    uintptr_t map_ptr,
    uint16_t  layer,
    uint32_t  sector,
    uint16_t  player_index,
    uintptr_t obj_ptr,
    uint32_t  obj_serial
);

void synaptix_engine_sector_exit(
    uintptr_t map_ptr,
    uint16_t  layer,
    uint32_t  sector,
    uint16_t  player_index
);

void synaptix_engine_sector_move(
    uintptr_t map_ptr,
    uint16_t  layer,
    uint32_t  old_sector,
    uint32_t  new_sector,
    uint16_t  player_index,
    uintptr_t obj_ptr,
    uint32_t  obj_serial
);

void synaptix_engine_set_player_user_dgr(
    uint16_t player_index,
    uint8_t  user_dgr
);

uint32_t synaptix_engine_query_rect_players(
    uintptr_t map_ptr,
    uint16_t  layer,
    int32_t   start_x,
    int32_t   start_y,
    int32_t   end_x,
    int32_t   end_y,
    int32_t   sec_width,
    int32_t   self_player_index,
    uint32_t  pass_serial,
    uint8_t   observer_only,
    uint16_t* out_indices,
    uint32_t  max_out
);

uint32_t synaptix_engine_query_rect_bitset(
    uintptr_t             map_ptr,
    uint16_t              layer,
    int32_t               start_x,
    int32_t               start_y,
    int32_t               end_x,
    int32_t               end_y,
    int32_t               sec_width,
    int32_t               self_player_index,
    uint32_t              pass_serial,
    uint8_t               observer_only,
    SynaptixPlayerBitset* out_bitset
);

void    synaptix_bitset_reset(SynaptixPlayerBitset* bs);
void    synaptix_bitset_set(SynaptixPlayerBitset* bs, uint16_t player_index);
void    synaptix_bitset_clear(SynaptixPlayerBitset* bs, uint16_t player_index);
int32_t synaptix_bitset_test(const SynaptixPlayerBitset* bs, uint16_t player_index);

uint32_t synaptix_bitset_diff_entered(
    const SynaptixPlayerBitset* new_bs,
    const SynaptixPlayerBitset* old_bs,
    uint16_t*                   out_indices,
    uint32_t                    max_out
);

uint32_t synaptix_bitset_diff_exited(
    const SynaptixPlayerBitset* new_bs,
    const SynaptixPlayerBitset* old_bs,
    uint16_t*                   out_indices,
    uint32_t                    max_out
);

uint32_t synaptix_bitset_collect_all(
    const SynaptixPlayerBitset* bs,
    uint16_t*                   out_indices,
    uint32_t                    max_out
);

int32_t synaptix_engine_bsp_lookup(
    uintptr_t level_ptr,
    float     x,
    float     y,
    float     z,
    float*    out_y
);

void synaptix_engine_bsp_store(
    uintptr_t level_ptr,
    float     x,
    float     y,
    float     z,
    float     result_y
);

int32_t synaptix_bsp_ypos_lookup(
    uint32_t map_id,
    float    x,
    float    z,
    float*   out_y
);

void synaptix_bsp_ypos_insert(
    uint32_t map_id,
    float    x,
    float    z,
    float    y
);

int32_t synaptix_bsp_los_lookup(
    uint32_t map_id,
    float    sx,
    float    sz,
    float    dx,
    float    dz,
    uint8_t* out_can_go
);

void synaptix_bsp_los_insert(
    uint32_t map_id,
    float    sx,
    float    sz,
    float    dx,
    float    dz,
    uint8_t  can_go
);

void synaptix_engine_get_stats(SynaptixEngineStats* out_stats);

#ifdef __cplusplus
}
#endif
