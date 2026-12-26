# SynaptixZoneServer (`synaptix-zoned`) — M10 Security Hardening & Production Release Checklist

**Track:** 8 (`SynaptixZoneServer/`) · **Milestone:** M10 (Final Parity Hardening & Production Readiness)  
**Target Binary:** `synaptix-zoned` (`x86_64-unknown-linux-gnu` primary VPS, `x86_64-pc-windows-msvc` dev/QA)  
**Safety Guarantee:** Workspace-wide `#![forbid(unsafe_code)]`, `0` `.unwrap()`/`.expect()` outside `#[cfg(test)]`, zero blocking I/O on `CMainThread::OnRun`.

---

## 1. Security & Anti-Dupe Hardening Audit Matrix

| Control Domain | Implementation & Verified Guardrails | Status |
|---|---|---|
| **Memory & Panic Safety** | Workspace `[workspace.lints.rust] unsafe_code = "forbid"` enforced across all 10 crates. Zero `.unwrap()` / `.expect()` in production paths; all arena indices bounds-checked against `MAX_PLAYER (2532)`, `MAX_MONSTER`, `MAX_ITEMBOX (5064)`, `MAX_GUARD_TOWERS`, `MAX_TRAPS`. | **PASS** |
| **Packet Length & Framing Validation** | `zs-protocol` enforces `check_exact_len` / `check_min_len` on every C→S decoder before field extraction; `zs-net` bounds inbound frames (`max_packets_per_tick = 20`) and rejects malformed AES envelopes / invalid `byMoveType > 2` with `CloseSlot`. | **PASS** |
| **Integer Overflow / Underflow Protection** | All currency (`m_dwDalant`, `m_dwGold`), HP/FP/SP/DP, EXP, stack counts, upgrade bitpacks, tax calculations, and tick counters use `saturating_add` / `saturating_sub` / `u64` widening + checked `clamp` before casting to wire widths (`u16` / `u32`). | **PASS** |
| **Session-State Authorization Gates** | M10 hardened entry guards across `dtrade.rs`, `auction.rs`, `post.rs`, `upgrade_and_loot.rs`, `combat.rs`, `movement.rs`, `tower_trap.rs`, and `animus.rs`: operations require `m_bLoad && m_bMapIn && m_bLive`, and economy/upgrade mutations (`pc_ATradeRegItemRequest`, `pc_PostSendRequest`, `pc_UpgradeItem`) explicitly reject when `m_DTrade.m_bTrading == true` or `item.m_bLock == true`. | **PASS** |
| **Anti-Dupe Escrow & Disconnect Rollback** | P2P Trade (`CDTradeState`) locks staged items (`m_bLock = true`), validates two-phase capacity + currency before atomic swap, and runs `pc_DTradeCancleRequest` + `pc_PartyLeaveSelfRequest` inside `handle_client_disconnect` *before* async DB character save. Auction House and Post/Mail move items into server escrow atomically before listing/sending and roll back on bag-full claim failures. | **PASS** |
| **GM Privilege & Backdoor Neutralization** | All `%*` cheat commands (`ProcessCheatCommand`), GM system notices (`[2, 1]`), and GM movement bypasses strictly gate on `users[idx].m_byUserDgr > 0`. Hardcoded CCR whisper crash backdoor (`"ccrvmfhrmfoatkfkaemf"`) is permanently removed. | **PASS** |
| **ModSync `CTR-009` Strict Session Auth** | `zs-modsync` (`:10005`, `SynPacketHeader` `0x5359`) validates `SessionAuthRequest (103)` tokens against the server-side `ModSyncState` token registry (`strict_session_auth = true` by default) and returns `AuthFailure (102)` + closes socket on unknown/empty tokens; never grants `grade > 0` without a verified active session. | **PASS** |
| **Atmosphere `[251, 1..=4]` Client Gating** | Locked Decision #1: `gate_atmosphere_sync_to_modern_clients = true` ensures stock `RF_Online_415.bin` never receives opcode `251`; only `SynaptixClient` (`WireMode::StatUncap32` or `[251, 10]` opt-in) receives weather/Chip War sync. | **PASS** |
| **Dense-Sector Soft AOI Culling** | Locked Decision #2: Sectors with `>= 120` players apply `200 ms` movement coalescing and nearest-`150` peer capping in `NextPoint` (`gather_dense_move_aoi_for_slot`), while combat, HP, death, skill, and Chip War `CircleReport` broadcasts stay full-priority (`current_aoi_for_slot`). | **PASS** |
| **PostgreSQL 17 ACID & Security Audit Log** | CashShop debits (`pg_debit_cash_coins_acid`) execute inside explicit `BEGIN ... SELECT FOR UPDATE ... COMMIT` transactions sharing `account_billing.cash_balance` with `SynaptixAuthServer`. M10 adds idempotent `world_security_audit_log` (`zs-db::m10_security_audit`) bootstrapped automatically at startup. Production `run_mode = 1` fails closed if PostgreSQL is unreachable (`allow_in_memory_fallback = false`). | **PASS** |
| **Pure-Rust TLS & Licensing Gate** | `synaptix-license-core` uses pure-Rust `rustls` (`aws-lc-rs`, zero `libssl-dev` runtime dependency on Linux), Ed25519 signature verification, 72-hour offline grace cache, 6-hour background refresh, and fail-closed startup before opening TCP `:27780`. | **PASS** |

---

## 2. 2,532-Bot Crag Mine Chip War Soak Methodology

Implemented in `crates/zs-sim/src/soak_m10.rs` (`run_crag_mine_2532_soak`):

1. **Population & Spatial Distribution:** Spawns all `MAX_PLAYER = 2,532` (`0x9E4`) concurrent bots (`844` Bellato, `844` Cora, `844` Accretia) inside Crag Mine (`DEFAULT_CRAG_MINE_MAP_INDEX = 3`). `300` bots pack into the central ultra-dense sector (`> 120` threshold) to trigger M10 soft AOI culling (`150`-peer cap + `200 ms` move coalescing), while `2,232` bots distribute across 24 sectors around the 3 race Control Chips.
2. **Active World Entities:** Runs during `ChipWarScene::Battle` with `3` live `CHolyStone` Control Chips, `48` active monsters, `32` Cora Animus, `24` Guard Towers, `32` Stealth Traps, and `64` active `SFCont` timed buffs/debuffs.
3. **Per-Tick Load:** Each `CMainThread::OnRun` tick drains `24` encrypted `[4, 1]` movement packets (half inside the 300-player dense sector), `16` cross-faction `[5, 1]` general attacks, periodic `CHolyStone` siege damage, and full AI/timer/atmosphere sweeps.
4. **Verified Invariants:**
   - Zero panics across all ticks.
   - `avg / p95 / p99 / max` `CMainThread::OnRun` tick latency measured via `last_tick_duration` (release target: **`< 5.0 ms` p99**).
   - Zero opcode `[251, *]` leakage to stock `RF_Online_415.bin` bots (`m_bSupportsAtmosphereSync == false`).
   - Exact Dalant & Gold conservation (`initial_total_dalant == final_total_dalant`).

---

## 3. Linux VPS (`x86_64-unknown-linux-gnu`) Production Deployment Checklist

### 3.1 Single-Door Deploy Law & Zero Secrets Policy
- **Deploy Path:** All production binary releases MUST flow through `SynaptixGuard/deploy.bat` (Single-Door Deploy Law). Never ad-hoc copy unverified dev builds directly over production.
- **Secrets Hygiene:** Never commit `zoneserver.toml`, PostgreSQL credentials, `.env`, or `license_cache/` to Git. Store production `zoneserver.toml` at `/etc/synaptix/zoneserver.toml` with `chmod 600` owned by the `synaptix` service user.

### 3.2 Firewall & Network Port Matrix (`ufw` / `nftables`)

| Port | Protocol | Bind Address | Exposure | Purpose |
|---:|---|---|---|---|
| `27780` | TCP | `0.0.0.0:27780` | **PUBLIC** | Zone Gate client connections (`RF_Online_415.bin` + `SynaptixClient`) |
| `10005` | TCP | `127.0.0.1:10005` or private LAN | **PRIVATE / RESTRICTED** | Hardened `ModSyncServer` (`CTR-009` `strict_session_auth = true`) |
| `29000` | TCP (outbound) | `127.0.0.1:29000` | **PRIVATE ONLY** | S2S `AccountLine` link to `SynaptixAuthServer` (`synaptix-authd`) |
| `28180` | TCP (HTTP) | `127.0.0.1:28180` | **LOCALHOST ONLY** | `/healthz` & Prometheus `/metrics` scrape endpoint |
| `5432` | TCP (outbound) | `127.0.0.1:5432` | **LOCALHOST / VPC ONLY** | Unified PostgreSQL 17 database (`synaptix_auth` + `world_*` tables) |

### 3.3 `zoneserver.toml` Production Pre-Flight Checklist
- [ ] `[world] run_mode = 1` (Release Service Mode)
- [ ] `[world] max_users = 2532` (clamped at runtime to `min(2532, license.max_users)`)
- [ ] `[world] aoi_dense_sector_threshold = 120`, `aoi_dense_sector_peer_cap = 150`, `aoi_dense_move_coalesce_ms = 200`
- [ ] `[world] mau_key_destroy_on_zero_hp = false` (or `true` if classic server ruleset)
- [ ] `[wire] gate_atmosphere_sync_to_modern_clients = true`
- [ ] `[network] gate_public_ipv4` set to the VPS public IPv4 (never `127.0.0.1` in production)
- [ ] `[network] enable_speed_hack_check = true`, `max_packets_per_tick = 20`
- [ ] `[modsync] strict_session_auth = true`
- [ ] `[database] allow_in_memory_fallback = false`, strong password in `url` (never `CHANGE_ME_IN_LOCAL_TOML`)
- [ ] `[license] dev_mock_bypass = false`, valid `customer_id`, writable `cache_dir`
- [ ] `[observability] http_bind = "127.0.0.1:28180"`, `json_logs = true`
- [ ] Pre-flight dry run passes: `./synaptix-zoned --config /etc/synaptix/zoneserver.toml --check-config`

### 3.4 Production `systemd` Unit Sample (`/etc/systemd/system/synaptix-zoned.service`)

```ini
[Unit]
Description=SynaptixZoneServer (RF Online AoP 4.15 Clean-Room Rust ZoneServer)
After=network-online.target postgresql.service synaptix-authd.service
Wants=network-online.target

[Service]
Type=simple
User=synaptix
Group=synaptix
WorkingDirectory=/opt/synaptix/zoneserver
ExecStartPre=/opt/synaptix/zoneserver/synaptix-zoned --config /etc/synaptix/zoneserver.toml --check-config
ExecStart=/opt/synaptix/zoneserver/synaptix-zoned --config /etc/synaptix/zoneserver.toml
Restart=on-failure
RestartSec=5s
LimitNOFILE=65536
NoNewPrivileges=true
PrivateTmp=true
ProtectSystem=strict
ReadWritePaths=/opt/synaptix/zoneserver/license_cache /var/log/synaptix
StandardOutput=journal
StandardError=journal
SyslogIdentifier=synaptix-zoned

[Install]
WantedBy=multi-user.target
```

---

## 4. S6-RC Production Hardening, Observability & `reforged-faith-id-01` Deploy Runbook

### 4.1 S6 Static Security Review (Verified across all `77` `.rs` files)
- **`unsafe` blocks:** `0` (`[workspace.lints.rust] unsafe_code = "forbid"` enforced across all crates + standalone `bins/zs-bot`).
- **Production `.unwrap()` / `.expect()`:** `0` outside `#[cfg(test)]`, `bins/zs-bot`, and `soak_m10.rs`.
- **SQL injection / string concatenation:** `0` (`sqlx::query` parameterized bindings exclusively).
- **Hardcoded secrets / credentials:** `0`.
- **Legacy publisher brand leakage:** `0` across both `SynaptixZoneServer/` and `SynaptixClient/gdext/`.
- **Linux case-sensitivity safety:** `CaseSafeFs` active (`33` references across `zs-data`, `zs-world`, `synaptix-zoned`).
- **State-mutating packet gating:** Verified `m_bLoad && m_bMapIn && m_bLive` + trade/escrow locks (`m_DTrade.m_bTrading`, `item.m_bLock`) across combat, loot, trade, auction, mail, upgrade, guild, dark hole, and voting handlers.

### 4.2 `/healthz` & `/metrics` Observability Reference (`http_bind = "127.0.0.1:28180"`)
- **`GET /healthz` (JSON):**
  - `status`: `"ok"` (license valid) or `"license_blocked"` (grace expired / denied).
  - `world_name`: Configured world name (e.g. `"ReforgedFaith"`).
  - `world_open` / `world_service`: Live `CMainThread` world admission flags.
  - `active_users`: Current connected & in-world player count.
  - `loaded_maps` / `loaded_tables`: Loaded `Map_Data.spt` maps and `RF_Bin/script/*.dat` tables.
  - `tick_count` / `last_tick_micros`: Monotonic `CMainThread::OnRun` tick counter and last frame latency in microseconds (`~188 us` baseline on `reforged-faith-id-01`).
  - `license_allowed` / `license_outcome`: Current `SynaptixLicense v1` gate status.
- **`GET /metrics` (Prometheus text exposition):**
  - `synaptix_zone_active_users` (gauge)
  - `synaptix_zone_tick_total` (counter)
  - `synaptix_zone_last_tick_microseconds` (gauge)
  - `synaptix_zone_loaded_maps` (gauge)
  - `synaptix_zone_loaded_tables` (gauge)
  - `synaptix_zone_license_max_users` (gauge)

### 4.3 Log Rotation & Retention
- **Built-in Size-Capped Rotation (`TeeMakeWriter`):** `bins/synaptix-zoned/src/main.rs` enforces a `50 MiB` (`LOG_FILE_MAX_BYTES`) cap on `observability.log_file`, automatically rotating `<log_file>` -> `<log_file>.1` before opening a fresh file (with cross-platform Windows fallback).
- **Recommended Linux `logrotate` (`/etc/logrotate.d/synaptix-zoned`):**
```conf
/opt/reforged-faith/zone/logs/synaptix-zoned.log {
    daily
    rotate 14
    compress
    delaycompress
    missingok
    notifempty
    copytruncate
}
```

### 4.4 Graceful Shutdown & Crash-Recovery Checklist
1. **Graceful Drain Order (`SIGINT` / `SIGTERM`):** `wait_for_shutdown_signal()` flips the `watch` shutdown channel -> drains `AccountLine` (`auth_task`), `ClientLine` (`gate_task`), `ModSync` (`modsync_task`), async PostgreSQL `DQS` (`dqs_task`, flushing pending character/trunk/auction saves), HTTP `/healthz` (`http_task`), and joins `CMainThread::RuleThread` cleanly before process exit.
2. **Disconnect Rollback:** Every disconnected session cancels active P2P trades (`pc_DTradeCancleRequest`, unlocking escrowed items) and leaves parties before enqueueing final `DqsRequest::SaveCharacter`.
3. **Crash Recovery:** On unexpected restart (`Restart=on-failure`, `RestartSec=5s`), `systemd` re-runs `--check-config` first, reconnects PostgreSQL 17 (ACID transactions protect CashShop/Auction/Mail), re-verifies `SynaptixLicense` (72h offline grace cache if licensing API is transiently unreachable), and re-opens `:27780` only after `DataFileInit` + `Map_Data.spt` load cleanly.

### 4.5 `reforged-faith-id-01` (`/opt/reforged-faith/zone/`) CI Deploy & Rollback Runbook
> Builds run on GitHub Actions (`zoneserver-linux-release.yml`, `x86_64-unknown-linux-gnu`) — **never** compile Rust on the `e2-medium` production VM. Always preserve `/opt/reforged-faith/zone/zoneserver.toml` (`dev_mock_bypass = false`, real `SynaptixLicense v1`).

**Deploy Steps (on `reforged-faith-id-01`):**
```bash
# 1. Stage CI release artifact + SHA-256 checksum into /tmp
cd /tmp
sha256sum -c synaptix-zoned-linux-x86_64.sha256

# 2. Backup current live binary for instant rollback
sudo cp /opt/reforged-faith/zone/synaptix-zoned /opt/reforged-faith/zone/synaptix-zoned.prev

# 3. Validate new binary against live zoneserver.toml BEFORE stopping service
chmod +x /tmp/synaptix-zoned-linux-x86_64
sudo -u synaptix /tmp/synaptix-zoned-linux-x86_64 --config /opt/reforged-faith/zone/zoneserver.toml --check-config

# 4. Atomic swap & restart
sudo systemctl stop synaptix-zoned
sudo install -o synaptix -g synaptix -m 0755 /tmp/synaptix-zoned-linux-x86_64 /opt/reforged-faith/zone/synaptix-zoned
sudo systemctl start synaptix-zoned

# 5. Verify live health, tick latency, and real license gate
sleep 3
curl -sf 127.0.0.1:28180/healthz | jq .
sudo systemctl status synaptix-zoned --no-pager -n 20
```

**Instant Rollback (if `/healthz` fails or error rate spikes):**
```bash
sudo systemctl stop synaptix-zoned
sudo install -o synaptix -g synaptix -m 0755 /opt/reforged-faith/zone/synaptix-zoned.prev /opt/reforged-faith/zone/synaptix-zoned
sudo systemctl start synaptix-zoned
curl -sf 127.0.0.1:28180/healthz | jq .
```
