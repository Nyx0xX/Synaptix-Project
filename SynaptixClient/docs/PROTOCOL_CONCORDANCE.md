# RF Online AoP 4.15 Wire & Binary Protocol Concordance (`Track 7`)

**Revision:** 2026-12-19 · **Authority:** `RF_Online_415.bin` (`ImageBase 0x00400000`), `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase 0x140000000`), `SynaptixAuthServer`, `SynaptixLauncher`, and `SynaptixGuard`.

Every wire structure in `SynaptixClient/gdext/crates/synaptix-protocol` uses explicit little-endian byte serialization (`0` struct alignment padding) cross-verified against both native binaries.

---

## 1. Wire Framing, `VCAES` Cipher & Key Mixing

### 1.1 Inner Message Header (`_MSG_HEADER`, 4 Bytes)
- **Native Builder:** `sub_8953C0` (`RF_Online_415.bin.c:709575-709609`)
- **Rust Implementation:** `synaptix_protocol::frame::{WireMessage, encode_plain_frame}`

| Offset | Size | Native Field | Rust Field / Type | Contract |
|---:|---:|---|---|---|
| `0x00` | `2` | `WORD m_wSize` | `u16` LE | **Total inner frame length in bytes** (`4 + payload.len()`). |
| `0x02` | `1` | `BYTE m_byType` | `msg_type: u8` | Major subsystem category (`1..250`). |
| `0x03` | `1` | `BYTE m_bySubType` | `sub_type: u8` | Minor opcode (`wMsgID = byType \| (bySubType << 8)`). |
| `0x04` | `N` | `payload` | `payload: Vec<u8>` | Packed (`#pragma pack(1)`) little-endian struct bytes. |

### 1.2 Zone Encrypted Envelope (`AesEnvelopeHeader` + `VCAES`, 3 + `16k` Bytes)
- **Native Send / Recv:** `sub_8953C0` (`C:709592-709624`), `sub_897B40` (`C:711374-711404`), `ZS C:208789-208837`
- **Cipher:** `VCAES` AES-192-CBC, **12 rounds**, **zero IV** (`[0u8; 16]` per frame), `sub_893800` (encrypt) / `sub_893A20` (decrypt).
- **Critical Tail-Padding Rule (`sub_893800`):** The final partial 16-byte plaintext block is XORed with the previous ciphertext block (`ivec`), and trailing bytes beyond `rem` preserve `ivec[j]` unchanged (`ivec[j] ^ 0`) — **neither PKCS#7 nor zero-fill after XOR**.
- **Asymmetric Round Schedules (`sub_553030`):**
  - Client C2S Encrypt (`0x00BB0038`, `unk_BB0038`): `MixWord`-transformed inverse of `ZoneServer` `ClientDecKey_RDKey[52]` (`ZS C:31693`).
  - Client S2C Decrypt (`0x00BAFF40`, `unk_BAFF40`): `InvMixWord`-transformed inverse of `ZoneServer` `ServerEncKey_RDKey[52]` (`ZS C:31630`).
- **Rust Implementation:** `synaptix_protocol::vc_aes::VcAes`, `synaptix_protocol::frame::{encode_encrypted_frame, FrameStreamDecoder}`

| Offset | Size | Native Field | Formula / Contract |
|---:|---:|---|---|
| `0x00` | `2` | `WORD wEncSize` | `3 + cipher.len()` (`(wEncSize - 3) % 16 == 0`). |
| `0x02` | `1` | `BYTE byPad` | `(16 - (inner.len() % 16)) % 16` (`0..=15`); `inner_len = cipher.len() - byPad`. |
| `0x03` | `16k` | `ciphertext` | `VCAES` AES-192-CBC over the entire inner frame including its 4-byte `_MSG_HEADER`. |

### 1.3 `CalcCodeKey` Master & Challenge Mixing (`sub_896220`)
- **Native Multiplier:** `0x12AB34CC` (`dword_BD41BC`, `PacketCrypt.h:29`, `auth-crypto/src/code_key.rs`)
- **Rust Implementation:** `synaptix_protocol::frame::calc_code_key`
- **Formula:** `v1 = (k[0].wrapping_add(k[2]).wrapping_sub(k[1]).wrapping_sub(k[3])).wrapping_mul(0x12AB34CC); out[i] = k[i] ^ v1`.

---

## 2. `System\DefaultSet.tmp` Handoff Blob (93 Bytes, `sub_7DBAD0` `0x007DBAD0`)

Written atomically by `SynaptixLauncher` (`default_set.rs`) before direct x64 spawn (`"<exe>" start`), paired with a `120 s` `ZoneServer` wait-enter TTL. Decoded by `synaptix_protocol::default_set::DefaultSetHandoff`.

| Byte Range | Size | Native Field (`sub_7DBAD0`) | Rust Field | XOR Mask (LE) | Notes |
|---|---:|---|---|---|---|
| `0..4` | `4` | `dwServerIP` | `gate_ip: Ipv4Addr` | `0xCB9C4B3A` | IPv4 octets in little-endian u32 order. |
| `4..6` | `2` | `wServerPort` | `gate_port: u16` | `0x4FB6` | Default Zone Gate `27780`. |
| `6..57` | `51` | `szAccountID[51]` | `account_id: String` | None (plain) | NUL-padded ASCII account ID (`4.15` = 51B vs `2.2.3.2` = 13B). |
| `57..61` | `4` | `dwAccountSerial` | `account_serial: u32` | `0x6E65E0AF` | Account serial from LoginServer `[21,4]`. |
| `61..77` | `16` | `dwMasterKey[4]` | `master_keys: [u32; 4]` | `0xCFCF22E6`, `0x5BBCDE6F`, `0xACDF5EDA`, `0xBCCD1B37` | Raw un-mixed 128-bit session keys; mixed via `CalcCodeKey` when building `[1,1]`. |
| `77..79` | `2` | `wWorldID` | `world_id: u16` | `0x4B3A` | Selected world index (`0`-based). |
| `79..83` | `4` | `dwPersonalEcho` | `personal_serial_echo: u32` | `0xC89C183A` | Echoes `account_serial` (alt-tab / personal check). |
| `83..87` | `4` | `dwPremium` | `premium: u32` | `0xC89C183A` | `1` = premium active. |
| `87..91` | `4` | `dwAdult` | `is_adult: bool` | `0xD29C283B` / `0` | **`CTR-012`:** Launcher writes raw `0u32`; native XORs with `0xD29C283B`. Reader accepts both. |
| `91..93` | `2` | `wNationCode` | `nation_index: u16` | `0x32D7` | Index into `["KR","BR","CN","GB","ID","JP","PH","RU","TW","US","TH"]` (`6 = PH`). |

---

## 3. Login Gate (`TCP :10001`, Plain `_MSG_HEADER`, `byType = 21 / 0x15`)

Verified against `SynaptixAuthServer/crates/auth-proto/src/login_wire.rs` and `SynaptixLauncher`.

| `[Type, Sub]` | Dir | Authentic RF Symbol | Payload (Frame) | Rust Builder / Decoder (`synaptix_protocol::packets`) | Critical Wire Contract |
|---|:---:|---|---:|---|---|
| `[21, 12]` | C→S | `_crypty_key_request_cllo` | `1B` (`5B`) | `build_login_crypt_key_request` | Payload `[0x00]`. First frame sent upon TCP `:10001` connect. |
| `[21, 13]` | S→C | `_crypty_key_inform_locl` | `3B` (`7B`) | `decode_login_crypt_key_inform` | `u8 plus`, `u16 xor`. Per-byte credential cipher: `(b.wrapping_add(plus.wrapping_add(1))) ^ (((xor as u32 + 3) & 0xFF) as u8)`. |
| `[21, 3]` | C→S | `_login_account_request_cllo` | `53B` (`57B`) | `build_login_account_request` | `enc_id[13]`, `enc_pw[13]`, `plain_id[13]`, `plain_pw[13]`, `0x00` (Launcher 57B frame; legacy 31B frame also supported by `SynaptixAuthServer`). |
| `[21, 4]` | S→C | `_login_account_result_locl` | `52B` (`56B`) | `decode_login_account_result` | **`ret_code` `0` OR `6` = ACCEPTED** (`login_wire.rs:32`). `account_serial` @1 (`u32`), `billing_type` @6 (`u32`), `is_adult` @13 (`u8`), `block_reason` @20 (`char[32]`). |
| `[21, 5]` | C→S | `_world_list_request_cllo` | `4B` (`8B`) | `build_world_list_request` | `u32 client_version = 0`. |
| `[21, 6]` | S→C | `_world_list_result_locl` | `4B+` (`8B+`) | `decode_world_list_result` | `u8 ret=0`, `u16 data_size`, `u8 count`, then `count * {u8 open, u8 name_len, char[name_len], u8 world_type}`. |
| `[21, 7]` | C→S | `_select_world_request_cllo` | `2B` (`6B`) | `build_select_world_request` | `u16 world_index`. |
| `[21, 8]` | S→C | `_select_world_result_locl` | `24B` (`28B`) | `decode_select_world_result` | `u8 ret`, `u8 gate_ip[4]` @1, `u16 gate_port` @5, **raw un-mixed `u32 master_key[4]`** @7..23, `u8 allow_alt_tab` @23. |

---

## 4. Zone Gate (`TCP :27780`, `VCAES` Encrypted Envelope)

### 4.1 Session Entry, Lobby & Field Bootstrap (`[1, x]`, `[3, x]`, `[98, x]`)

| `[Type, Sub]` | Dir | Authentic RF Symbol / VA | Payload | Rust Type / Codec | Exact Layout & Semantics |
|---|:---:|---|---:|---|---|
| `[1, 1]` | C→S | `_enter_world_request_zone` (`sub_55A800`, `0x0055A800`) | `58B` (`62B` inner) | `build_enter_world_request` | `u32 account_serial` @0, `u32 CalcCodeKey(master_key)[4]` @4, `u8 full_mode` @20, `u32 protocol_ver` @21 (`126455` Default ZS / `100644` `4GAMEID` & PH client), `char ver_key[33]` @25 (`"4ec74e3e8d40705eaf389410eb131999\0"`). Sent directly on connect (`R-NET-01` §4). |
| `[1, 2]` | S→C | `_enter_world_result_zone` (`sub_55A920`) | `3B` | `decode_enter_world_result` | `u8 byResult` (`0` = OK, `0xF2` = version key mismatch), `u8 byUserGrade`, `u8 bySvrType`. |
| `[98, 1..4]` | Both | `SystemMsg_InitHSS` (`sub_55A7B0`, `sub_583FC0`) | `1B` / `402B` | `AhnHsTransBuffer` (documented fallback) | Wire-only HackShield exchange (`[98,2]` -> `[98,3]` 402B -> `[98,4]` `102`); bypassed in native PH flow where nation vtable slot `+4` (`sub_7D9BE0`) calls `sub_55A800` `[1,1]` directly. |
| `[1, 8]` | C→S | `_reged_char_request_zone` | `0B` | `build_reged_char_request` | Requests account's 3 character slots after `[1,2]` `byResult == 0`. |
| `[1, 9]` | S→C | `_reged_char_result_zone` | `221B` | `decode_reged_char_result` | `u8 ret`, `u8 char_num`, `i32 lock_type[3]` @2..14, `RegedAvatorDb[3]` (`3 * 69B` @14..221: `name[17]`, `u32 rec_num`, `u8 race_sex`, `u8 slot`, `class[5]`, `u8 lv`, `u32 dalant`, `u32 gold`, `u32 base_shape`, `i16 equip_idx[8]`, `u8 equip_lv[8]`, `u32 last_conn`). |
| `[1, 14]` | C→S | `_sel_char_request_zone` | `1B` | `build_select_char_request` | `u8 slot_index` (`0..=2`). |
| `[1, 15]` | S→C | `_sel_char_result_zone` | `14B` | `decode_select_char_result` | `u8 ret`, `u8 slot_index`, `u32 world_serial`, `u32 dalant`, `u32 gold`. Triggers 10-packet `[3,x]` burst. |
| `[3, 3/5/9/7/11/13/54/46/49/1]` | C→S | Field Download Burst (`ZoneSessionCore.cpp:147`) | `0B` (`1B` on `49,1`) | `build_field_download_burst` | Ordered 10-packet bootstrap concluding with `[3,1]` `_new_pos_start_request_clzo` (`u8 byMapInMode = 0`). |
| `[3, 4]` | S→C | `_base_download_result_zocl` | `274B` | `decode_base_download_result` | Delivers vitals (`hp/sp/fp` @13..25, `max_hp/sp/fp` @57..69, `max_dp/dp` @265..273), **`byPlusKey` @54 (`u8`)**, **`wXorKey` @55 (`u16`)**, `wMapIndex` @69 (`u16`), `fPos[3]` @71..83 (`f32[3]`), `equipList[8]` (`8*12B`), `embellishList[7]` (`7*11B`). |
| `[3, 2]` | S→C | `_new_pos_start_result_zocl` (`ZS #10332`) | `1B` | `byMapInMode: u8` | Confirms world spawn activation. |

### 4.2 Movement & Actor Visibility (`[4, x]`, `[3, x]`)

**Movement Obfuscation (`sub_553EB0`, `RF_Online_415.bin.c:321209-321223`, `ZS DeCrypt_Move` `:195841`):**  
Applied to C→S `[4, 1]`, `[4, 2]`, and `[4, 19]` payloads using `plusKey` and `xorKey` from `[3, 4]`:
- `add_val = plusKey.wrapping_add(1).wrapping_add(23)` (`plusKey + 24`)
- `xor_val = (((xorKey.wrapping_add(subType as u16)) & 0xFF) as u8).wrapping_add(32)`
- Encrypt: `b = b.wrapping_add(add_val) ^ xor_val` · Decrypt: `b = (b ^ xor_val).wrapping_sub(add_val)`

| `[Type, Sub]` | Dir | Authentic RF Symbol | Payload | Rust Codec | Exact Fields |
|---|:---:|---|---:|---|---|
| `[4, 1]` | C→S | `_move_request_clzo` | `26B` (`22B` base + `4B` AoP `addSpeed`) | `build_move_request` | `u8 move_type`, `f32 cur[3]`, `u32 serial` (monotonic), `i16 tar_xz[2]`, `u8 direct`, `f32 add_speed` (obfuscated). |
| `[4, 2]` | C→S | `_real_movpos_request_clzo` | `16B` | `build_real_movpos_request` | `u32 serial`, `f32 cur[3]` (obfuscated, sent every `> 500 ms` while moving). |
| `[4, 19]` | C→S | `_player_stop_clzo` | `16B` | `build_player_stop_request` | `u32 serial`, `f32 cur[3]` (obfuscated, sent on waypoint arrival). |
| `[4, 3]` | S→C | `_move_error_result_zocl` | `13B` | `decode_move_error_result` | `u8 err_code`, `f32 server_cur[3]` (authoritative rubberband snap). |
| `[4, 4]` | S→C | `_player_move_zocl` | `17B` | `decode_remote_actor_motion` | `u32 serial`, `i16 zCur[3]`, `i16 zTar[2]`, `i16 nAddSpeed`, `u8 byDirect`. |
| `[4, 5]` | S→C | `_monster_move_zocl` | `14B` | `decode_remote_actor_motion` | `u32 serial`, `i16 zCur[3]`, `i16 zTar[2]`. |
| `[4, 9]` | S→C | `_player_fix_positon_zocl` | `34B` | `decode_remote_actor_motion` | `u16 idx`, `u32 serial`, `u16 equip_ver`, `u8 race`, `i16 zCur[3]`, `u16 fx`, `u64 state`, `u64 state_ex`, `u8 color`. |
| `[4, 20]` | S→C | `_player_stop_zocl` | `10B` | `decode_remote_actor_motion` | `u32 serial`, `i16 zCur[3]`. |
| `[4, 21]` | S→C | `_player_real_move_zocl` | `41B` | `decode_remote_actor_motion` | `u16 idx`, `u32 serial`, `u16 equip_ver`, `u8 race`, `i16 zCur[3]`, `i16 zTar[2]`, `u16 fx`, `u64 state`, `u64 state_ex`, `i16 add_spd`, `u8 dir`, `u8 color` (used at 5 Hz by `WarSimulationBots`). |

### 4.3 NetLib Keepalive & Anti-SpeedHack Protocol (`[101, 0]`, `[102, 2..3]`)

| `[Type, Sub]` | Dir | Native Routine (`RF_Online_415.bin`) | Payload | Timing & Kick Thresholds |
|---|:---:|---|---:|---|
| `[101, 0]` | C→S | `sub_8957C0` (`0x008957C0`) | `1B` (`0x00`) | Sent after **`> 2500 ms`** (`0x9C4`) without outbound Zone traffic (`IDLE_KEEPALIVE_INTERVAL_MS = 2500`). |
| `[102, 2]` | S→C | `sub_896FE0` (`0x00896FE0`) | `16B` (`u32 src_key[4]`) | Server records `t_sent = timeGetTime()` and challenges client. |
| `[102, 3]` | C→S | `sub_896D10` (`0x00896D10`) | `16B` (`CalcCodeKey(src_key)[4]`) | Native client waits `> 5000 ms` (`0x1388`). Server `sub_896800` kicks `< 4500 ms` (`SH: XX`) and warns `4500..4700 ms` (`SH: X`). `AoP415Adapter` enforces **`5050 ms`** minimum delay. |

---

## 5. `CNetworkMgr` 36 Sub-Processor Registry (`sub_554000`, `0x00554000`)

Root client packet dispatcher `CNetworkMgr::AnalysisServerPacket` (`0x00554000`) handles types `1, 3, 21, 98` inline (`71` handlers) and delegates `605` handlers across 36 sub-processors at `this + 413876..414016`:

| `byType` | Native Class | Ctor VA | Dispatch VA | Offset | Count | Domain |
|:---:|---|---|---|:---:|:---:|---|
| `2` | `CNetMsgProcessor_Chat` | `0x005A3880` | `0x005A3950` | `+413876` | 11 | Chat, GM broadcast |
| `4` | `CNetMsgProcessor_Position` | `0x0059E070` | `0x0059E130` | `+413880` | 39 | Movement, fixpos, warp, stop |
| `5` | `CNetMsgProcessor_Combat` | `0x005826A0` | `0x00582780` | `+413884` | 21 | Normal/skill/force attack results |
| `7` | `CNetMsgProcessor_Item` | `0x005647F0` | `0x005648F0` | `+413888` | 38 | Equip, drop, pickup, bag slots |
| `8` | `CNetMsgProcessor_Map` | `0x00560E70` | `0x00560F00` | `+413892` | 7 | Portal transitions, weather |
| `11` | `CNetMsgProcessor_Event` | `0x005840D0` | `0x00584170` | `+413896` | 32 | Vitals recover (`[11,2]`), max HFSP (`[11,3]`) |
| `12` | `CNetMsgProcessor_ItemTrade` (NPC) | `0x00577090` | `0x00577120` | `+413900` | 10 | NPC shop buy/sell/repair |
| `13` | `CNetMsgProcessor_ItemArrangement` | `0x00569BE0` | `0x00569CE0` | `+413904` | 47 | Talic upgrade, combine, split |
| `14` | `CNetMsgProcessor_Resource` | `0x00588CA0` | `0x00588D90` | `+413908` | 32 | Crag Mine mining & ore processing |
| `16` | `CNetMsgProcessor_Party` | `0x0055F8A0` | `0x0055F940` | `+413912` | 23 | Party lifecycle & member vitals |
| `17` | `CNetMsgProcessor_Assist` | `0x0057E380` | `0x0057E470` | `+413916` | 39 | Potions, buffs/debuffs, `[17,13..14]` |
| `18` | `CNetMsgProcessor_ItemTrade` (P2P) | `0x00578670` | `0x005786D0` | `+413920` | 18 | Player direct trade (`[18,22]` `CalcCodeKey`) |
| `19` | `CNetMsgProcessor_Dungeon` | `0x00563D50` | `0x00563DE0` | `+413924` | 9 | Battle dungeon gates |
| `22` | `CNetMsgProcessor_Summon` | `0x00571870` | `0x00571900` | `+413928` | 9 | Cora Animus summon/dismiss |
| `23` | `CNetMsgProcessor_Unit` | `0x00572A10` | `0x00572AA0` | `+413932` | 15 | Bellato MAU frame mount/parts |
| `24` | `CNetMsgProcessor_Journal` | `0x00587F10` | `0x00587FA0` | `+413936` | 13 | Quest journal |
| `25` | `CNetMsgProcessor_HSKQuest` | `0x00586AC0` | `0x00586B60` | `+413940` | 19 | Chip War / Holy Stone Keeper |
| `26` | `CNetMsgProcessor_Vote` | `0x00586040` | `0x005860D0` | `+413944` | 6 | Patriarch election voting |
| `27` | `CNetMsgProcessor_Guild` | `0x0058C5A0` | `0x0058C6F0` | `+413948` | 88 | Guild management, emblems, GvG |
| `28` | `CNetMsgProcessor_Siege` | `0x005724C0` | `0x00572550` | `+413952` | 4 | Accretia Siege Kit deployment |
| `29` | `CNetMsgProcessor_Billing` | `0x00595400` | `0x00595490` | `+413956` | 4 | Premium billing notices |
| `30` | `CNetMsgProcessor_ItemTrade` (UTS) | `0x005798F0` | `0x005799A0` | `+413960` | 17 | Unmanned Trader / Auction House |
| `31` | `CNetMsgProcessor_Buddy` | `0x00596CC0` | `0x00596D50` | `+413964` | 9 | Friends & block list |
| `33` | `CNetMsgProcessor_TransportShip` | `0x00561C40` | `0x00561CD0` | `+413968` | 4 | Ether platform transport ship |
| `34` | `CNetMsgProcessor_Trunk` | `0x0056F720` | `0x0056F7B0` | `+413972` | 12 | Bank trunk storage |
| `35` | `CNetMsgProcessor_BattleDungeon` | `0x005622D0` | `0x00562370` | `+413976` | 28 | Dark Hole instances |
| `52` | `CNetMsgProcessor_BossSms` | `0x00595C70` | `0x00595D00` | `+413980` | 4 | Pit Boss alerts |
| `56` | `CNetMsgProcessor_Patriarch` | `0x005979C0` | `0x00597A50` | `+413984` | 10 | Race Archon commands |
| `57` | `CNetMsgProcessor_CashShop` | `0x005746E0` | `0x00574770` | `+413988` | 8 | Cash Shop catalog |
| `58` | `CNetMsgProcessor_Post` | `0x0059C460` | `0x0059C4F0` | `+413992` | 8 | Mail & attachments |
| `59` | `CNetMsgProcessor_Notify` | `0x005960C0` | `0x00596150` | `+413996` | 12 | Server popup notices |
| `60` | `CNetMsgProcessor_Nuclear` | `0x005A2430` | `0x005A24C0` | `+414000` | 9 | Nuclear missile strike warning |
| `96` | `CNetMsgProcessor_Security` | `0x005A85E0` | `0x005A8660` | `+414004` | 0 | Internal security stub |
| `97` | `CNetMsgProcessor_GameGuard` | `0x005A3710` | `0x005A3790` | `+414008` | 0 | GameGuard stub |
| `98` | `CNetMsgProcessor_HackShield` | `0x00583EC0` | `0x00583F50` | `+414012` | 0 | HackShield `[98,1..4]` |
| `99` | `CNetMsgProcessor_Apex` | `0x005A2D70` | `0x005A2E00` | `+414016` | 0 | Apex stub |

---

## 6. `SynaptixGuard` Extensions & `StatUncap` 32-Bit Widening

Verified against `SynaptixGuard/src/shared/protocol/{Protocol.h, Opcodes.h, StatUncapProtocol.h}`:

1. **Control Plane (`TCP :10005`, Fail-Open):**
   - `SynPacketHeader` (8B): `u16 magic = 0x5359` (`'SY'`), `u16 opcode`, `u32 body_length`.
   - Opcodes: `Auth(100/101)`, `SessionAuth(103/104)`, `Heartbeat(200)`, `Credits(300/301)`, `Strings(400/401)`, `MapCount(500/501)`, `AnimusRank(600/601)`, `ClientConfig(700/701)`, `HideLootName(800/801)`, `DiscordRpc(900/901)`, `CameraConfig(1000/1001)`, `MaxStack(1100/1101)`, `UIConfig(1200/1201)`, `ItemCollection(1300/1301)`, `NpcBuffer(1400/1401)`, `AuctionHouse(1500/1501)`, `PartySize(1600/1601)`, `BuffExtension(1700/1701)`, `AutoReconnect(1800/1801)`.
2. **In-Band Custom Game Packets (`TCP :27780`):**
   - `[17, 110]` `_effect_cancel_request_zocl` (C→S, `8B`): `u8 cont_type`, `u8 reserved=0`, `u16 effect_code`, `u32 raw_code`.
   - `[85, 17]` `ItemLock` (`7B` C→S action; `3 + 11n` B S→C state; `5B` S→C error).
   - `[250, 16]` `MountSystem` (S→C, `29B`): `u32 char_serial`, `u16 zone_idx`, `u8 equipped`, `u8 table_code`, `u16 item_idx`, `u16 item_serial`, `u64 dur`, `u32 upg`, `u8 cash`, `u32 time`.
3. **`StatUncapProtocol.h` (`WireMode::StatUncap32` vs `WireMode::Vanilla415`):**
   - `[11, 2]` `_recover_zocl_32`: `16B` (`4 * u32` `HP, FP, ST, DP`) vs Vanilla `8B` (`4 * u16`).
   - `[11, 3]` `_max_hfsp_zocl_32`: `12B` (`3 * u32` `MaxHP, MaxFP, MaxST`) vs Vanilla `6B` (`3 * u16`).
   - `[11, 12]` / `[11, 14]` / `[11, 133]` / `[17, 13]` / `[17, 14]`: `4B` (`u32`) vs Vanilla `2B` (`u16`).
   - `[5, 7]` (`11B` hdr), `[5, 8]` (`19B` hdr), `[5, 9]` (`15B` hdr), `[5, 25]` (`10B` hdr) + `byListNum * 14B` `_attack_dam_list_t_32` (`u8 dst_id`, `u32 dst_serial`, `u32 damage`, `u8 active`, `u32 active_damage`, vs Vanilla `10B`).

---

## 7. Milestone 2 Combat/Chat/Party Codecs & Milestone 3 `SynaptixLicense v1` Gate

### 7.1 Combat, Buff, Chat & Party Wire Codecs (`packets.rs` / `adapter.rs`)

| `[Type, Sub]` | Dir | Authentic RF Symbol (`ZoneServer` `.h`) | Payload | Rust Builder / Decoder | Exact Layout & Semantics |
|---|:---:|---|---:|---|---|
| `[5, 1]` | C→S | `_attack_gen_request_clzo` | `8B` | `build_attack_gen_request` | `u8 byID`, `u16 wIndex`, `u8 byAttPart`, `u16 wBulletSerial` (`0xFFFF` melee), `u16 pad = 0`. |
| `[5, 2]` | C→S | `_attack_skill_request_clzo` | `20B` | `build_attack_skill_request` | `u8 byID`, `u16 wIndex`, `u8 byEffectCode`, `u16 wSkillIndex`, `i16 zAreaPos[2]`, `u16 wBulletSerial`, `u16 wConsumeSerial[3]`, `u32 pad = 0`. |
| `[5, 3]` | C→S | `_attack_force_request_clzo` | `17B` | `build_attack_force_request` | `u8 byID`, `u16 wIndex`, `u16 wForceSerial`, `i16 zAreaPos[2]`, `u16 wConsumeSerial[3]`, `u16 pad = 0`. |
| `[5, 7..9]` | S→C | `_attack_{gen,skill,force}_result_zocl` | `11B / 19B / 15B + N*(10B\|14B)` | `decode_combat_attack_result` | Decodes both `Vanilla415` (`10B` `_dam_list`) and `StatUncap32` (`14B` `_attack_dam_list_t_32`). |
| `[17, 10]` | S→C | `_cont_sf_effect_insert_zocl` | `25B` | `decode_assist_effect_insert` | `u16 wEffectIndex`, `u8 byEffectCode`, `u8 byLv`, `u16 wLeftSec`, `u8[19]` reserved. |
| `[17, 11]` | S→C | `_cont_sf_effect_del_zocl` | `6B` | `decode_assist_effect_delete` | `u16 wEffectIndex`, `u8 byEffectCode`, `u8 byEndType`, `u16 pad`. |
| `[2, 2..14]` | C→S | `_chat_*_request_clzo` | `257B` | `build_chat_request` | `u8 bySize`, `char szChatData[256]`; `%`-prefixed GM commands (`%bot spawn all 500`) route to `[2, 7]`. |
| `[2, 6]` | S→C | `_chat_message_receipt_udp` | `16B..300B` | `decode_chat_receipt` | `u8 byMsgType`, `u32 dwSenderSerial`, `u8 bySize`, `char szMsg[bySize]`. |
| `[16, 1]` | C→S | `_party_join_invitation_clzo` | `2B` | `build_party_invite_request` | `u16 wDstIndex`. |
| `[16, 9]` | C→S | `_party_leave_self_request_clzo` | `0B` | `build_party_leave_request` | Empty inner body (`4B` `_MSG_HEADER`). |
| `[16, 19]` | S→C | `_party_member_info_upd` | `17B` | `decode_party_member_update` | `u32 dwMemSerial`, `u16 wHPRate`, `u16 wFPRate`, `u16 wSTRate`, `u8 byLv`, `i16 zPos[3]`. |

### 7.2 Offline `SynaptixLicense v1` Startup Gate (`license_gate.rs` <-> `SynaptixLauncher`)

- **Rust Implementation:** `synaptix_protocol::license_gate::{verify_startup_license_gate, verify_launcher_signed_cache_at, discover_launcher_license_cache_dirs}` exposed to Godot via `SynaptixNetworkBridge::check_startup_license_gate`.
- **Zero-HTTP Guarantee:** Links `SynaptixLicense/crates/synaptix-license-core` with `default-features = false` (`ureq` excluded at Cargo feature-resolution time).
- **1:1 `SynaptixLauncher` Cache Parity (`SynaptixLauncher/crates/synaptix-core/src/license/cache_dir.rs`):**
  - Cache stem: `LAUNCHER_LICENSE_CACHE_STEM = "launcher-license"` (`launcher-license.{json,sig,meta,rev}`).
  - Candidate directories: `%LOCALAPPDATA%\SynaptixLauncher\license` (primary) and `<exe_dir>\Synaptix\Launcher\license` (portable fallback), rejecting NTFS reparse points / symlinks (`FILE_ATTRIBUTE_REPARSE_POINT = 0x0400`).
  - Verifies Ed25519 signature against official 32-byte public key `fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`, enforces `ProductCode::Launcher` + `DEFAULT_LAUNCHER_GRACE_HOURS = 24` offline grace window, and validates monotonic `.rev` revision floor.
