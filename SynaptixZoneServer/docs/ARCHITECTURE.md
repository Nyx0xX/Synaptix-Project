# SynaptixZoneServer (`synaptix-zoned`) — Clean-Room Systems Architecture Blueprint (M0–M10 Complete)

**Track:** 8 (`SynaptixZoneServer/`) · **Target Binary:** `synaptix-zoned` · **Status:** **M0–M10 Complete** (Full AoP 4.15 Parity, Hardening & 2,532-Bot Soak)  
**Reference Binary:** `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`)  
**C Dump SHA-256:** `b1f8274dc0bb7b18811cd6f08ecdfadcc9abfffa66453dff433f04d703423ad7`  
**Header Dump SHA-256:** `4878ce83b94bef16ad76e6fc83a28350e47e6b99963fdc2eb3a49d181b76357f`  
**Supported Targets:** `x86_64-unknown-linux-gnu` (primary production VPS) & `x86_64-pc-windows-msvc` (local dev/QA)

---

## 1. Executive Summary & Clean-Room Mandate

`SynaptixZoneServer` (`synaptix-zoned`) is a **100% clean-room, cross-platform Rust rebuild** of the RF Online Age of Patron 4.15 ZoneServer. It permanently retires the legacy Windows-only C++ rebuild (`Synaptix_Client_Server_Rebuild_AoP_4.15/Server/Synaptix-ZoneServer/`, which suffered from Win32/IOCP/ODBC coupling and 43+ map/collision parity defects) while maintaining **1:1 wire protocol, framing, game formula, and spatial collision parity** with:

1. **Legacy Native Client:** `RF_Online_415.bin` (`ImageBase = 0x00400000`) + `SynaptixGuard` (`Synaptix.dll`).
2. **Next-Gen Track 7 Client:** `SynaptixClient` (`ReforgedFaithOnline.exe`, Godot 4.8 + Rust `gdext` `AoP415Adapter`).
3. **Production Account/Login Authority:** `SynaptixAuthServer` (`synaptix-authd` S2S listener on TCP `:29000`).
4. **Entitlement & Capacity Authority:** `SynaptixLicense v1` (`synaptix-license-core`, Ed25519 verification, 72-hour signed offline grace cache, 6-hour background refresh, `max_users <= min(2532, license.max_users)`).

---

## 2. Verified Native Binary Census (`zoneserver_index.sqlite`)

Direct read-only census of `Tools/ZoneServer_RE_MCP/zoneserver_index.sqlite` (`built_at_utc = 2026-12-18T17:14:01Z`):

- **Decompiled Functions:** `23,564` (`19,582` directly cross-linked to assembly procedures)
- **Assembly Procedures:** `31,159`
- **Header Types:** `16,794` (`10,395` `struct`, `5,138` `typedef`, `1,073` `enum`, `188` `union`)
- **Indexed Globals:** `1,957` (including `g_Main` `.c:33427`, `g_Player[2532]` `.c:33432`, `g_MapOper` `.c:33376`, `ServerEncKey_RDKey` `.c:31630`, `ClientDecKey_RDKey` `.c:31693`)
- **Static Call-Graph Edges:** `35,620`

### 2.1 Native Subsystem Footprint

| Native Domain Subsystem | Matched Classes | Functions | Decompiled C Lines | Target Rust Crate(s) |
|---|---:|---:|---:|---|
| Player & Character Core (`CPlayer`, `CUserDB`, `CPlayerDB`) | 10 | 1,280 | 68,122 | `zs-sim`, `zs-db` |
| Main Loop & DB/DQS (`CMainThread`, `CRFWorldDatabase`) | 8 | 759 | 51,237 | `zs-sim`, `zs-db`, `synaptix-zoned` |
| Trade & UnmannedTrader (`CUnmannedTrader*`, `TRC_AutoTrade`) | 85 | 482 | 19,100 | `zs-sim`, `zs-db` |
| Network, Gate & Packets (`CNetworkEX`, `CNetWorking`, `CNetProcess`, `VCAES`) | 10 | 416 | 17,653 | `zs-crypto`, `zs-protocol`, `zs-net`, `zs-auth-link` |
| Monsters, AI & Spawns (`CMonster`, `CMonsterAI`, `_mon_block`) | 27 | 361 | 13,944 | `zs-sim`, `zs-world`, `zs-data` |
| Guild, GuildBattle & Alliance (`CGuild`, `GUILD_BATTLE::*`) | 14 | 253 | 9,134 | `zs-sim`, `zs-db` |
| World, Map & Spatial (`CMapOperation`, `CMapData`, `CBsp`, `CGameObject`) | 14 | 220 | 16,789 | `zs-world`, `zs-data` |
| Animus, MAU, GuardTower & Trap (`CAnimus`, `CGuardTower`, `CTrap`) | 10 | 213 | 6,108 | `zs-sim` |
| CashShop, Billing & Premium (`CashItemRemoteStore`, `CBillingManager`) | 43 | 166 | 4,275 | `zs-db`, `zs-sim` |
| Chip War, HolyStone & Patriarch (`CHolyStoneSystem`, `PatriarchElectProcessor`) | 6 | 161 | 5,936 | `zs-sim` |
| Items, Storage & Upgrade (`_STORAGE_LIST`, `CRecordData`, `CMgrAvatorItemHistory`) | 11 | 76 | 3,267 | `zs-data`, `zs-sim` |
| Quests, NPCs & Events (`CQuestMgr`, `CItemStoreManager`) | 4 | 55 | 2,293 | `zs-data`, `zs-sim` |
| Party & Raid (`CPartyPlayer`) | 3 | 31 | 815 | `zs-sim` |

### 2.2 Top Native Game Classes by Method Count

| Native Class | Methods | C Lines | Role in Native Binary |
|---|---:|---:|---|
| `CPlayer` | 1,038 | 60,961 | Player entity, combat, skills/forces (`SFCont`), inventory, packet handlers (`pc_*`), `SendMsg_*` |
| `CRFWorldDatabase` | 339 | 24,206 | Legacy blocking ODBC SQL queries (replaced by async PostgreSQL 17 `sqlx` in `zs-db`) |
| `CNetworkEX` | 319 | 13,390 | Top-level packet router (`DataAnalysis`, `ClientLineAnalysis`, `AccountLineAnalysis`) |
| `CMainThread` | 249 | 20,036 | World lifecycle, INI/DAT bootstrap, `OnRun` simulation loop, DQS orchestration, AccountServer link |
| `CMonster` | 138 | 4,506 | Monster state machine, FSM transitions, aggro table, regen & drop dispatch |
| `CUserDB` | 125 | 5,407 | Per-slot session state (`g_UserDB[2532]`), lobby character list, dirty-diff DB staging |
| `CGameObject` | 107 | 1,657 | Base spatial actor (`m_pCurMap`, `m_fCurPos[3]`, sector registration, `CircleReport` AOI fan-out) |
| `CashItemRemoteStore` | 106 | 5,428 | In-game Cash Shop catalog & purchase execution |
| `CGuild` | 98 | 3,881 | Guild roster, rank permissions, emblem, bank money & GvG state |
| `CBsp` | 93 | 10,922 | BSP v39 floor raycasts (`GetYposInLeaf*`), EBP v20 3D vertical wall quads (`GetPathCrossPoint`) |
| `CHolyStoneSystem` | 92 | 3,322 | 3x daily Chip War state machine, Control Terminals, Holy Stone Keeper & mining rights |
| `CUnmannedTraderUserInfo` | 81 | 5,293 | Unmanned Trader (Auction House) listing, search, settlement & tax |
| `CAnimus` | 74 | 2,462 | Cora Animus summon entities (`Paimon`, `Hecate`, `Inanna`, `Isis`), recall AI & leveling |

---

## 3. Cargo Workspace Architecture & Dependency DAG

```text
                       +-----------------------+
                       |  bins/synaptix-zoned  |
                       | (CLI, Config, License |
                       |  /healthz, /metrics)  |
                       +-----------+-----------+
                                   |
        +--------------+-----------+-----------+---------------+
        |              |                       |               |
        v              v                       v               v
+-------+------+ +-----+--------+      +-------+------+ +------+-------+
|    zs-net    | | zs-auth-link |      |  zs-modsync  | |    zs-sim    |
| (TCP :27780) | | (TCP :29000) |      | (TCP :10005) | | (CMainThread |
+-------+------+ +-----+--------+      +-------+------+ |  OnRun Tick) |
        |              |                       |        +------+-------+
        |              |                       |               |
        |              |                       |     +---------+---------+
        |              |                       |     |         |         |
        v              v                       v     v         v         v
+-------+--------------+-----------------------+--+ +--+----+ +--+----+ +--+----+
|                   zs-protocol                   | |zs-data| |zs-world| | zs-db |
| (_MSG_HEADER, AesEnvelope, Gate & StatUncap32)  | |(VFS,  | |(CBsp, | |(sqlx  |
+----------------------+--------------------------+ | .dat, | | Sector| | PG17) |
                       |                            | .spt) | | AOI)  | +-------+
                       v                            +-------+ +-------+
               +-------+-------+
               |   zs-crypto   |
               | (VCAES, Move, |
               |  CalcCodeKey, |
               |  HashVerify)  |
               +---------------+
```

### 3.1 Crate Responsibilities

1. **`zs-crypto`**: Zero-I/O cryptographic primitives — `VCAES` (`0x1403D5040`, 12-round zero-IV AES-192-CBC with exact `ivec[n]` tail-copy rule using `ServerEncKey_RDKey` `.c:31630` and `ClientDecKey_RDKey` `.c:31693`), `CalcCodeKey` (`0x1403CCE20`, multiplier `0x12AB34CC`), `EnCrypt_Move` (`0x140398740`) / `DeCrypt_Move` (`0x1403987E0`), `EnCryptString` (`0x140398600`) / `DeCryptString` (`0x1403986A0`), and `AccountSystem.bin` AES-128-CBC + SHA-256 `g_cbHashVerify` (`HASH_VERIFY`).
2. **`zs-protocol`**: Zero-padding little-endian wire codecs — `_MSG_HEADER` (`4B`, `.h:30483`), `_CLID` (`6B`, `.h:17184`), `_GLBID` (`8B`, `.h:17034`), `_SYSTEMTIME` (`16B`), `_EQUIPKEY` (`2B`, `.h:19278`), 3-byte `VCAES` encrypted outer envelope (`[wEncSize: u16][byPad: u8]`), `tokio_util` & streaming decoders, Keepalive `[101, 0]`, Anti-SpeedHack `[102, 2..3]`, Gate `:27780` packets, `StatUncap32` (`WireMode`), and `SynaptixGuard` extensions (`[17, 110]`, `[85, 17]`, `[250, 16]`).
3. **`zs-auth-link`**: Full S2S wire protocol & resilient `tokio` TCP client for `SynaptixAuthServer` port `:29000` (`[1, x]`, `[20, 1]`, `[50, x]`, `12,000 ms` reconnect backoff matching `0x2EE0` in `CMainThread::CheckAccountLineState` @ `0x14018B010`, `10,000 ms` `[20, 1]` heartbeat, and `2,500 ms` `[101, 0]` idle frame).
4. **`zs-data`**: Deterministic cross-platform case-safe `RF_Bin/` virtual filesystem (`CaseSafeFs`) resolving mixed-case filenames on Linux (`baTteryItem.dat`, `cloaKItem.dat`, `shielDItem_str.dat`, `MAPDATA.DAT`, `Map_Data.spt`), `CRecordData` (`0x14001C460`, 12-byte `_record_bin_header` + `_base_fld` `68B`), `ClassRecordSummary` (`script/Class.dat` `2256B` stride), and `Map_Data.spt` (`_map_fld` `180B` out-of-order token-4 `m_nMapClass` parser).
5. **`zs-world`**: Spatial world engine — `CMapData` (`OpenMap` @ `0x140124BA0`) sparse `HashMap<u32, Vec<u16>>` `100.0` RF-unit 2D sector grid (`< 1 MiB` idle across `4,886,442` logical sectors, `40` unique SHA-256 `.bsp`/`.ebp`/`.r3m` across `77` maps), `*ds`/`*bd` start & bind dummies (`GetStartMap` / `GetPosStartMap`), `[u64; 40]` (`2,560`-bit) AOI player visibility bitsets, and `CBsp` (`LoadBsp` @ `0x140442E50`, `LoadExtBsp` @ `0x140444600`, `GetNextYposForServer` @ `0x140425D70` strict `±23.0` window with `+0.01` `CheckEdgeNormal`, and `+16.0` eye-height 3D vertical EBP quad collision).
6. **`zs-db`**: Async PostgreSQL 17 (`sqlx`) persistence pool eliminating legacy blocking `CRFWorldDatabase` / `DQSThread` (`0x140183220`) and unifying `CashCoin` against `SynaptixAuthServer`'s ACID `account_billing.cash_balance` + `cash_transactions` ledger.
7. **`zs-sim`**: Deterministic single-threaded (or shard-stepped) world tick engine modeling `CMainThread::OnRun` (`0x1401897E0`), pre-allocated `MAX_PLAYER = 2532` (`0x9E4`) `CPlayer` / `CUserDB` / `_WAIT_ENTER_ACCOUNT` slab arenas, `CUserDB::Enter_Account` (`0x1400C89F0`) handover verification, and gameplay subsystems (`CPartyPlayer`, combat, `SFCont`, monsters). Never blocks on network, disk, or SQL I/O.
8. **`zs-net`**: Async `tokio` TCP `:27780` Game Gate (`CMainThread::NetworkInit` @ `0x14017FC20`), per-socket `VCAES` stream decryption, SpeedHack `[102, 2..3]` RTT gate (`< 4500 ms` kick, `4500..4700 ms` warn), and **encrypt-once `CircleReport` fan-out** (a broadcast packet is `VCAES`-encrypted once per tick and `Bytes`-cloned across all recipient write queues).
9. **`zs-modsync`**: Async `tokio` TCP `:10005` `SynaptixGuard` control-plane server (`SynPacketHeader` magic `0x5359`, opcodes `100..1801`) resolving security finding `CTR-009` by binding `SessionAuthRequest (103)` against verified active `CUserDB` session tokens rather than trusting client-supplied strings.
10. **`synaptix-zoned`**: Production daemon binary wiring CLI flags, TOML configuration, `SynaptixLicense v1` startup gate + 6-hour background refresh, async I/O planes, deterministic `CMainThread::OnRun` tick thread, `/healthz` + `/metrics`, and graceful shutdown drain.

---

## 4. Critical Runtime Contracts & Parity Invariants

### 4.1 Network I/O Plane vs. Deterministic Tick Plane

Native `ZoneServer` spawns `CMainThread::RuleThread` (`0x140183140`), which loops over `CMainThread::OnRun` (`0x1401897E0`, `.c:213341-213492`), while `CNetProcess` worker threads (`RecvThread` @ `0x1403C9F60`, `SendThread` @ `0x1403CA8F0`) and `CMainThread::DQSThread` (`0x140183220`) communicate through ring buffers.

In `synaptix-zoned`, this boundary is enforced via bounded lock-free `flume` channels:
- **`NetToSim` (`flume::Receiver<SimInbound>`)**: Drained up to `max_packets_per_tick` (`20` per socket, matching `m_dwProcessMsgNumPerLoop = 20` at `.c:208788`) at the start of each tick (`CNetWorking::OnLoop` phase).
- **`AuthToSim` / `SimToAuth`**: Delivers `[1, 8]` `_trans_account_inform_acwr` (`216B` handover keys) into `m_WaitEnterAccount[2532]` and emits `[1, 9]`, `[1, 10]`, `[1, 5]`, `[20, 1]`, `[50, 100]`.
- **`SimToDb` / `DbToSim`**: Replaces `CMainThread::PushDQSData` (`0x140189680`) and `CMainThread::DQSCompleteProcess` (`0x140186A80`) with typed async PostgreSQL 17 tasks executed on the `tokio` `sqlx` pool.
- **Target Budget:** `< 5.0 ms` p99 tick duration at `2,532` (`0x9E4`) concurrent active players.

### 4.2 Wire Encryption (`VCAES` 12-Round Zero-IV Tail-Copy Rule)

Verified directly in `VCAES::Encrypt` (`0x1403D1B50`, `.c:524861-524925`) and `VCAES::Decrypt` (`0x1403D2650`, `.c:525003-525097`):
- Outer TCP `:27780` envelope is `3 + 16k` bytes: `[wEncSize: u16 LE][byPad: u8][ciphertext: 16k]`, where `wEncSize = 3 + ciphertext.len()` and `byPad = (16 - (inner.len() % 16)) % 16`.
- `VCAES` uses **AES-192-CBC (12 rounds)** with a **fresh zero IV (`[0u8; 16]`) on every frame**.
- **Non-Standard Tail Rule (`.c:524908-524915`):** When the final plaintext block has `1 <= rem < 16` bytes:
  - Bytes `0..rem` are `iv[n] ^ in[n]`.
  - Bytes `rem..16` are **`iv[n]` unchanged (`iv[n] ^ 0`)** — NOT PKCS#7 and NOT zero-filled after XOR!
- **Asymmetric Round Schedules (`.c:208790-208791`):**
  - S2C Encrypt: `ServerEncKey_RDKey[0..52]` (`.c:31630-31692`, `ServerEncKey_Rounds = 12` `.c:31628`).
  - C2S Decrypt: `ClientDecKey_RDKey[0..52]` (`.c:31693-31755`, `ClientDecKey_Rounds = 12` `.c:31629`).

### 4.3 Movement Obfuscation (`EnCrypt_Move` / `DeCrypt_Move`)

Verified at `EnCrypt_Move` (`0x140398740`, `.c:494256-494272`) and `DeCrypt_Move` (`0x1403987E0`, `.c:494273-494289`):
- In `[3, 4]` `_base_download_result_zocl` (`274B`, `.h:40570-40601`), the server sends `byPlusKey` (`u8` @ offset `54`) and `wXorKey` (`u16` @ offset `55`).
- When invoking `DeCrypt_Move(payload, len, byPlus, wCryptKey)` on C2S `[4, 1]`, `[4, 2]`, and `[4, 19]`, native callers pass `byPlus = byPlusKey.wrapping_add(1)` and `wCryptKey = wXorKey.wrapping_add(bySubType as u16)`:
  - `DeCrypt_Move`: `b = (b ^ ((wCryptKey + 32) as u8)).wrapping_sub(byPlus.wrapping_add(23))` (equivalently `byPlusKey + 24` and `((wXorKey + subType) & 0xFF) + 32`).

### 4.4 Linux Case-Safe `RF_Bin/` & Spatial `CBsp` Parity

Live disk inspection of `RFO_AoP_415/Server/Zoneserver/RF_Bin/` confirms inconsistent mixed-case filenames that break naive POSIX `open(2)` calls on Linux:
- `RF_Bin/script/`: `baTteryItem.dat`, `cloaKItem.dat`, `shielDItem_str.dat`, `TOWNItem.dat`, `UNmannedminer.dat`, `bagItem.dat`, `schedule.dat`.
- `RF_Bin/Map/`: `MAPDATA.DAT` vs `Map_Data.spt`; directories `accretia`, `bellato`, `Cora`, `AccGSD`, `Forrest03A`, `Medicallab`.
- `zs-data::CaseSafeFs` builds an in-memory lowercase-normalized directory index rooted at `rf_bin_dir`, guaranteeing deterministic `O(1)` case-insensitive path resolution across `ext4`/`xfs` (Linux) and `NTFS` (Windows).

For spatial collision (`zs-world`):
- **Player Ground Snap (`GetNextYposForServer` @ `0x140425D70`, `.c:555837`):** Probes `GetLeafNum(x, y - 23.0, z)` and `GetLeafNum(x, y + 23.0, z)` with ray span `y ± 9999.0`, strict `able = 23.0` window, and `CBsp::GetYposInLeafUseEdgeNormal` (`0x140429C90`, `+0.01` outward seam tolerance) — never `FarProgress` on player packets.
- **3D Vertical EBP Quads (`CBsp::GetPathCrossPoint` @ `0x1404519D0`, `.c:582596`):** Shifts segment endpoints to eye height (`+16.0` Y) and clips against all 4 3D edges of `[P_start, P_start + (0, height, 0), P_end + (0, height, 0), P_end]`, preventing under-bridge/overpass false wall hits on multi-floor maps (`Dungeon06`, `neutralC`, `Platform01`, `Sette`).

### 4.5 Unified PostgreSQL 17 Schema (Zero Split-Brain Billing)

`SynaptixZoneServer` shares the PostgreSQL 17 instance with `SynaptixAuthServer`:
- **Shared Auth/Billing Tables (owned by `auth-db` migrations):** `accounts`, `account_billing` (`cash_balance BIGINT CHECK (cash_balance >= 0)`), `cash_transactions`, `account_bans`, `account_uilock`, `world_servers`, `population_logs`.
- **Zone World Tables (owned by `zs-db` migrations, `world_*` namespace):** `world_characters`, `world_character_general`, `world_character_inventory`, `world_character_equipment`, `world_account_trunk`, `world_character_units`, `world_character_quests`, `world_character_sfcont`, `world_character_buddies`, `world_guilds`, `world_guild_members`, `world_unmanned_trader`, `world_post_storage`, `world_economy_history`, `world_item_serial_seq`.
- Cash Shop purchases execute a single ACID PostgreSQL transaction debiting `account_billing.cash_balance`, inserting an immutable `cash_transactions` audit row, and inserting the purchased item into `world_character_inventory` — permanently eliminating the legacy MSSQL `RF_BILLING` vs PostgreSQL `synaptix_auth` split-brain.

---

## 5. Verified M1 Native Method & Type Checklist (Exact VAs, RVAs & Line Ranges)

Every M1 target method and wire/data structure below has been verified directly against `Tools/ZoneServer_RE_MCP/zoneserver_index.sqlite`:

### 5.1 M1 Native Functions Checklist

| Milestone Slice | Native PDB Symbol | VA | RVA | `.c` Line Range | Verified Role & M1 Implementation Target |
|---|---|---|---|---|---|
| Boot & Config | `CMainThread::CMainThread` | `0x140173BC0` | `0x173BC0` | `204097-204242` | Construct `g_Main` (`zs-sim::CMainThread::new`) |
| Boot & Config | `CMainThread::Init` | `0x140176A30` | `0x176A30` | `204745-205468` | Top-level initialization sequence & timers (`10s` state, `60s` web) |
| Boot & Config | `CMainThread::LoadINI` | `0x1401790A0` | `0x1790A0` | `205934-205986` | Load runtime configuration (`zoneserver.toml` + `Initialize/*.ini`) |
| Boot & Config | `CMainThread::LoadWorldSystemINI` | `0x140179200` | `0x179200` | `205987-206014` | Parse `[Formula]`, `[Schedule]`, `[Economy]` rules |
| Boot & Config | `CMainThread::LoadWorldInfoINI` | `0x140179310` | `0x179310` | `206015-206166` | World name, AccountServer IP, Gate IP, client check key |
| Boot & Config | `CMainThread::LoadServerRateINIFile` | `0x14018ECD0` | `0x18ECD0` | `215641-215780` | EXP / Animus / PT / Drop / Mining rate multipliers |
| Boot & Config | `CMainThread::IsReleaseServiceMode` | `0x140005E50` | `0x005E50` | `37315-37320` | Release service mode flag (`run_mode == 1`) |
| `RF_Bin` `.dat` | `CMainThread::DataFileInit` | `0x140178260` | `0x178260` | `205469-205933` | Master `RF_Bin/script/*.dat` table loading pipeline (`zs-data`) |
| `RF_Bin` `.dat` | `CRecordData::LoadRecordData` | `0x14001C460` | `0x01C460` | `48413-48461` | 12B `_record_bin_header` + `m_nRecordNum * m_nRecordSize` reader |
| `RF_Bin` `.dat` | `CMainThread::check_loaded_data` | `0x14018D2B0` | `0x18D2B0` | `214956-215307` | Cross-table FK integrity validation after `.dat` load |
| Map / `CBsp` | `CMapOperation::Init` | `0x140136B30` | `0x136B30` | `176611-176744` | Parse `Map/Map_Data.spt` (`CMapDataTable::ReadScript` `.c:177414`) & open maps |
| Map / `CBsp` | `CMapOperation::LoadMaps` | `0x140136F80` | `0x136F80` | `176745-176830` | Load all active maps + `Map/MAPDATA.DAT` (`LoadRegionData` `.c:171177`) |
| Map / `CBsp` | `CMapData::OpenMap` | `0x140124BA0` | `0x124BA0` | `167856-168060` | Load `.bsp`, `.ebp`, `<map>.spt`, `<map>EXT.spt`, `-[PORTAL].dat`, `-[BLOCK].dat` |
| Map / `CBsp` | `CBsp::LoadBsp` | `0x140442E50` | `0x442E50` | `573351-573608` | Parse BSP v39 nodes (`24B`), leaves (`25B`), collision faces (`24B`), edge normals |
| Map / `CBsp` | `CBsp::LoadExtBsp` | `0x140444600` | `0x444600` | `574281-574487` | Parse EBP v20 3D vertical collision quads (`CFVertex`, `CFLine`, `CFLeaf`) |
| Map / `CBsp` | `CLevel::GetNextYposForServer` | `0x140425D70` | `0x425D70` | `555837-555902` | Server player `±23.0` leaf probe -> `CBsp::GetYposInLeafUseEdgeNormal` (`0x140429C90`) |
| Map / `CBsp` | `CBsp::CanYouGoThere` | `0x14042C3A0` | `0x42C3A0` | `559854-559859` | Single-ray EBP wall obstruction check (`GetPathCrossPoint` @ `0x1404519D0`) |
| Map / `CBsp` | `CGameObject::CircleReport` | `0x140120C50` | `0x120C50` | `165671-165740` | Sector-radius AOI packet broadcast (`m_nRadius` cells, encrypt-once fan-out) |
| Net & Crypto | `CMainThread::NetworkInit` | `0x14017FC20` | `0x17FC20` | `208755-208841` | Configure `ClientLine` (`:27780`, `2532` sockets, `VCAES`) & `AccountLine` (`:29000`) |
| Net & Crypto | `VCAES::Encrypt` / `VCAES::Decrypt` | `0x1403D1B50` / `0x1403D2650` | `0x3D1B50` / `0x3D2650` | `524861-525097` | 12-round zero-IV AES-192-CBC with tail-copy `ivec[n]` rule (`zs-crypto`) |
| Net & Crypto | `CalcCodeKey` | `0x1403CCE20` | `0x3CCE20` | `522430-522450` | 128-bit master & SpeedHack key mixer (`* 0x12AB34CC`) |
| Net & Crypto | `EnCrypt_Move` / `DeCrypt_Move` | `0x140398740` / `0x1403987E0` | `0x398740` / `0x3987E0` | `494256-494289` | Per-byte movement coordinate obfuscation (`[4, 1]`, `[4, 2]`, `[4, 19]`) |
| Net & Crypto | `CNetworkEX::DataAnalysis` | `0x14016EA80` | `0x16EA80` | `202234-202269` | Line multiplexer (`0` -> `ClientLineAnalysis`, `1` -> `AccountLineAnalysis`) |
| Auth `:29000` | `CMainThread::CheckAccountLineState` | `0x14018B010` | `0x18B010` | `214095-214131` | Connect `:29000` (`0x7148`) every `12,000 ms` (`0x2EE0`) or emit `[20, 1]` ping |
| Auth `:29000` | `CMainThread::AccountServerLogin` | `0x14018CC50` | `0x18CC50` | `214773-214805` | Send `[1, 1]` `_open_world_request_wrac` (`70B` with `g_cbHashVerify`) + `[1, 31]` |
| Auth `:29000` | `CNetworkEX::AccountLineAnalysis` | `0x14016EB50` | `0x16EB50` | `202270-202371` | Dispatch inbound `[1, x]` & `[50, x]` frames from `SynaptixAuthServer` |
| Auth `:29000` | `CMainThread::pc_OpenWorldSuccessResult` | `0x14018A020` | `0x18A020` | `213591-213628` | Record `m_byWorldCode`, initialize DB (`DatabaseInit` @ `0x140181B90`), start service |
| Auth `:29000` | `CMainThread::SerivceSelfStart` | `0x14018CDB0` | `0x18CDB0` | `214806-214838` | Set `m_bWorldService = 1` & send `[1, 3]` `_start_world_request_wrac` (`6B`) |
| Auth `:29000` | `CMainThread::PingToAccount` | `0x14018CFE0` | `0x18CFE0` | `214871-214895` | Send `[20, 1]` `_world_account_ping_wrac` (`1B` payload / `5B` frame) |
| Auth `:29000` | `CMainThread::pc_TransIPKeyInform` | `0x14018A1F0` | `0x18A1F0` | `213646-213778` | Stage `[1, 8]` `_trans_account_inform_acwr` (`216B`) in `m_WaitEnterAccount[2532]` |
| Simulation | `CMainThread::ObjectInit` | `0x14017FFB0` | `0x17FFB0` | `208842-209289` | Pre-allocate `g_Player[2532]`, `g_UserDB[2532]`, `g_Monster[30000]`, towers, items |
| Simulation | `CMainThread::RuleThread` / `OnRun` | `0x140183140` / `0x1401897E0` | `0x183140` / `0x1897E0` | `210216` / `213341-213492` | Deterministic fixed-timestep world tick loop |

### 5.2 M1/M2 Verified Native Wire & Data Structs Checklist

| Native Struct Symbol | `.h` Line Range | Exact Wire/Record Size | Subsystem / Wire Opcode |
|---|---|---:|---|
| `_MSG_HEADER` | `30483-30489` | `4 B` | Universal inner RF frame header (`m_wSize: u16`, `m_byType: [u8; 2]`) |
| `_CLID` | `17184-17188` | `6 B` | Local slot ID (`wIndex: u16`, `dwSerial: u32`) |
| `_GLBID` | `17034-17040` | `8 B` | Global session ID (`dwIndex: u32`, `dwSerial: u32`) |
| `_EQUIPKEY` | `19278-19281` | `2 B` | Equipment item table index (`zItemIndex: i16`) |
| `_record_bin_header` | `17229-17236` | `12 B` | `RF_Bin/script/*.dat` header (`m_nRecordNum`, `m_nFieldNum`, `m_nRecordSize`) |
| `_base_fld` | `17350-17356` | `68 B` | Base `.dat` row prefix (`m_dwIndex: u32`, `m_strCode: [u8; 64]`) |
| `_map_fld` | `20833-20848` | `180 B` | `Map/Map_Data.spt` parsed map descriptor |
| `_open_world_request_wrac` | `88376-88382` | `70 B` (`74 B` frame) | `:29000` `[1, 1]` Zone→Auth world registration + 32B `byHash` |
| `_open_world_success_acwr` | `88523-88531` | `51 B` (`55 B` frame) | `:29000` `[1, 2]` Auth→Zone world code & DB assignment |
| `_open_world_failure_acwr` | `88506-88511` | `64 B` (`68 B` frame) | `:29000` `[1, 22]` Auth→Zone registration rejection reason |
| `_start_world_request_wrac` | `88292-88296` | `6 B` (`10 B` frame) | `:29000` `[1, 3]` Zone→Auth game gate `dwGateIP` + `wGatePort` |
| `_stop_world_request_wrac` | `88491-88495` | `1 B` (`5 B` frame) | `:29000` `[1, 4]` Zone→Auth service offline notification |
| `_logout_account_request_wrac` | `88305-88310` | `8 B` (`12 B` frame) | `:29000` `[1, 5]` Zone→Auth session logout notification |
| `_force_close_command_acwr` | `88384-88392` | `12 B` (`16 B` frame) | `:29000` `[1, 7]` Auth→Zone duplicate-login / ban kick |
| `_trans_account_inform_acwr` | `88458-88490` | `216 B` (`220 B` frame) | `:29000` `[1, 8]` Auth→Zone handover session + `CalcCodeKey` master key |
| `_trans_account_report_wrac` | `88275-88279` | `9 B` (`13 B` frame) | `:29000` `[1, 9]` Zone→Auth handover staging ACK |
| `_enter_world_request_wrac` | `88579-88584` | `18 B` (`22 B` frame) | `:29000` `[1, 10]` Zone→Auth confirm client connected to gate |
| `_enter_world_result_acwr` | `88299-88303` | `7 B` (`11 B` frame) | `:29000` `[1, 11]` Auth→Zone world entry error response |
| `_select_avator_report_wrac` | `88358-88364` | `30 B` (`34 B` frame) | `:29000` `[1, 12]` Zone→Auth active character name/serial/level |
| `_enter_lobby_report_wrac` | `88512-88517` | `8 B` (`12 B` frame) | `:29000` `[1, 13]` Zone→Auth return-to-lobby report |
| `_world_account_ping_wrac` | `88518-88522` | `1 B` (`5 B` frame) | `:29000` `[20, 1]` Zone→Auth world liveness heartbeat |
| `_user_num_report_wrac` | `88553-88559` | `37 B` (`41 B` frame) | `:29000` `[50, 100]` Zone→Auth population metrics per race |
| `_enter_world_request_zone` | `41804-41811` | `58 B` (`62 B` inner) | `:27780` `[1, 1]` C→S world entry + `dwMasterKey[4]` + `szClientVerCheckKey[33]` |
| `_enter_world_result_zone` | `36232-36239` | `3 B` (`7 B` inner) | `:27780` `[1, 2]` S→C entry result (`0` = OK, `0xF2` / `-14` = key error) |
| `_reged_char_request_zone` | `38027-38031` | `0 B` (`4 B` inner) | `:27780` `[1, 8]` C→S request 3-slot lobby character list |
| `_REGED_AVATOR_DB` | `19284-19298` | `69 B` | Per-slot lobby character descriptor inside `_reged_char_result_zone` |
| `_reged_char_result_zone` | `36283-36289` | `221 B` (`225 B` inner) | `:27780` `[1, 9]` S→C `byRetCode`, `byCharNum`, `iLockType[3]`, `RegedList[3]` |
| `_sel_char_request_zone` | `35987-35992` | `1 B` (`5 B` inner) | `:27780` `[1, 14]` C→S select character slot (`0..=2`) |
| `_sel_char_result_zone` | `36973-36980` | `14 B` (`18 B` inner) | `:27780` `[1, 15]` S→C world serial + initial `Dalant` & `Gold` |
| `_base_download_result_zocl` | `40570-40601` | `274 B` (`278 B` inner) | `:27780` `[3, 4]` S→C vitals, `byPlusKey` @54, `wXorKey` @55, map/pos, equip |
| `_inven_download_result_zocl` | `37805-37813` | `3 + 21*N B` | `:27780` `[3, 6]` S→C bag count & active inventory slots (`::size()` @ `0x1400AD650`) |
| `_cum_download_result_zocl` | `35056-35062` | `322 + 2*R B` | `:27780` `[3, 8]` S→C `80 x u32` `_STAT_DB_BASE` PT/Mastery cumulation (`0x1400AD750`) |
| `_force_download_result_zocl` | `34942-34949` | `2 + 11*N B` | `:27780` `[3, 10]` S→C Force reaver slots (`::size()` @ `0x1400AD7D0`) |
| `_quest_download_result_zocl` / `_history` | `42151` / `32892` | `2 + 14*N` / `1 + 9*H B` | `:27780` `[3, 12]` + `[3, 57]` S→C active quests & quest history (`0x14009CFC0`) |
| `_unit_download_result_zocl` / `_animus` | `38729` / `42035` | `1 + 63*U` / `1 + 18*A B` | `:27780` `[3, 14]` Bellato MAU or `[3, 15]` Cora/Accretia Animus (`0x14009D2F0`) |
| `_personal_automine_download_zocl` | `41416-41423` | `2 + 5*C B` | `:27780` `[3, 55]` S→C Personal Automine battery/ore state (`0x14009CAA0`) |
| `_linkboard_download_result_zocl` | `106752-106763` | `157 B` (`0x9D`) | `:27780` `[3, 45]` S→C 50-slot hotbar & belt lock state (`0x14009DAC0`) |
| `_player_macro_result_zocl` | `108064-108071` | `954 B` (`0x3BA`) | `:27780` `[3, 50]` S→C auto-potion, action & 10x81B chat macros (`0x1400A8900`) |
| `_new_pos_start_request_clzo` / `_result` | `105037` / `106947` | `1 B` (`5 B` inner) | `:27780` `[3, 1]` C→S & `[3, 2]` S→C finalize field spawn (`pc_NewPosStart` @ `0x14008A920`) |
| `_other_new_view_zocl` / `_player_fixpositon_zocl` | `106340` / `106414` | `35 B` / `34 B` | `:27780` `[3, 36]` AOI enter broadcast & `[4, 9]` initial peer fixposition (`0x140099240`) |
| `_other_shape_all_zocl` / `_part` / `_failure` | `18740` / `18771` / `106392` | `68 B` / `42 B` / `3 B` | `:27780` `[3, 30]` C→S -> `[3, 31..33]` S→C character equipment/name sync (`0x1401605D0`) |
| `_move_request_clzo` / `_real_movpos` / `_stop_clzo` | `104756-104769` | `22/26 B`, `16 B`, `16 B` | `:27780` `[4, 1]`, `[4, 2]`, `[4, 19]` C→S `DeCrypt_Move` (`+1`, `+1/+2/+19`) (`0x1401634E0..0x140163A20`) |
| `_move_error_result_zocl` / `_player_move_zocl` / `_stop_zocl` | `102039-102194` | `13 B`, `17 B`, `10 B` | `:27780` `[4, 3]` rubberband/BSP snapback, `[4, 4]` & `[4, 20]` encrypt-once `CircleReport` (`0x1400995C0..0x140099B40`) |
| `_player_real_move_zocl` / `_state_inform_zocl` | `102003` / `102391` | `41 B` (`0x29`), `12 B` | `:27780` `[4, 21]` moving AOI sector entry (`0x1400993D0`) & `[4, 25]` walk/run/fly state (`0x14009A1F0`) |
| `_move_potal_request_clzo` / `_result_zocl` | `195282` / `103850` | `1..7 B` / `15 B` (`0xF`) | `:27780` `[8, 1]` C→S -> `[8, 5]` + `[8, 2]` S→C portal teleportation (`pc_MovePortal` @ `0x14008B350`, `OutOfMap` @ `0x1400274D0`) |
| `_chat_circle_request_clzo` / `_far_request_clzo` | `40665` / `41716` | `257 B` / `19..274 B` | `:27780` `[2, 1..20, 99, 105]` dual-client multi-channel chat, whisper & `%*` GM cheats (`ProcessCheatCommand` @ `0x14020DB80`) |
| `_chat_message_receipt_udp` / `_trans_gm_msg_inform_zocl` | `105256` / `213941` | `26 + N B` / `2 + N B` | `:27780` `[2, 10]` filtered/unfiltered chat receipt (`0x1400A03B0`) & `[2, 14]` world GM notice (`0x14018AB50`) |
| `_check_speed_hack_ask` / `_ans` | `35508` / `41855` | `16 B` (`20 B` inner) | `:27780` `[102, 2]` S→C challenge & `[102, 3]` C→S `CalcCodeKey` reply |

---

## 6. Eliminated Native Vulnerabilities & Legacy Crash Backdoors

1. **CCR Hardcoded Whisper Crash Backdoor Neutralized (`CPlayer::pc_ChatFarRequest` @ `0x140061130`, `.c:76971-76975`):**
   In stock `ZoneServer_Regular_1_0_x64 (Default).exe`, whispering the literal string `"ccrvmfhrmfoatkfkaemf"` triggers an intentional developer kill-switch (`CPlayerDB::GetRaceCode((CPlayerDB *)0x7A0)`) that crashes the entire ZoneServer via invalid memory dereference. In `#![forbid(unsafe_code)]` `SynaptixZoneServer`, this backdoor is permanently removed and covered by regression testing.
2. **`ModSyncServer` `CTR-009` Session Auth Hardening (`:10005`):**
   `SessionAuthRequest (103)` rejects arbitrary client-supplied privilege elevation strings unless cryptographically bound to an active `CUserDB` session.
