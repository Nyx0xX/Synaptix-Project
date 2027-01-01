# Cross-Track Contract — `SynaptixLauncher` (Track 2) ↔ `SynaptixClient` (Track 7): Phase S5 Zero-Disk Launch Handoff & Manifest Preflight

**Status:** Ready for Track 2 (`SynaptixLauncher`) + Track 7 (`SynaptixClient`) Implementation  
**Client Reference Module:** `SynaptixClient/security/crates/synaptix-shield/src/{handoff.rs, integrity.rs}`

---

## 1. Zero-Disk `NextGenX64` Launch Handoff (Retiring `DefaultSet.tmp` for Godot Client)

- **Legacy Classic 32-bit (`RF_Online.bin`):** Continues using 93-byte `System/DefaultSet.tmp` unchanged.
- **NextGen 64-bit (`SynaptixClient.exe` / `ReforgedFaithOnline.exe`):**
  1. `SynaptixLauncher` spawns `SynaptixClient.exe --stdin-handoff start` with `Stdio::piped()` on `stdin`.
  2. Immediately writes UTF-8 JSON `NextGenHandoff` (`<= 4096` bytes) to child `stdin` and closes the write handle (EOF):
     ```json
     {
       "schema": "synaptix.launch_handoff",
       "version": 1,
       "issued_unix_sec": 1800000000,
       "ttl_sec": 45,
       "launch_nonce_hex": "00112233445566778899aabbccddeeff",
       "zone_ip": "203.0.113.10",
       "zone_port": 27780,
       "username": "player01",
       "account_serial": 12345,
       "master_keys": [111, 222, 333, 444],
       "world_id": 0,
       "premium": true,
       "adult": false,
       "nation": 6
     }
     ```
  3. **Zero disk footprint & zero CLI exposure:** `master_keys` and `username` never touch disk and never appear in process command-line arguments.
  4. `SynaptixClient` validates `ttl_sec` (`1..=60`), clock skew (`<= 30s`), and expiry (`now <= issued + ttl`), then immediately `zeroize()`s the raw buffer and `NextGenHandoff` struct after connecting.
  5. **Transition safety:** While migrating, if `SynaptixClient.exe` falls back to legacy `System/DefaultSet.tmp`, it wipes and deletes the file immediately via `synaptix_shield::secure_wipe_and_delete()`.

---

## 2. Preflight Ed25519 Manifest Check (`preflight_nextgen`)

- Uses a **dedicated Ed25519 client-manifest signing key** (strictly separate from `SynaptixLicense` `SYNAPTIX_LICENSE_PUBKEY_HEX` and `remote_pubkey.hex`).
- Files verified before spawn: `client_manifest.json` + `client_manifest.sig` (domain separator `b"SYNAPTIX-CLIENT-MANIFEST-V1\n"`), checking NTFS reparse points via `safe_fs.rs`.
- Fits cleanly under Track 2's 200-LOC cap (`Tools/Test-FileSize.ps1`) with zero new Cargo dependencies (`ed25519-dalek = "2"` and `sha2 = "0.10"` are already in `SynaptixLauncher`).
