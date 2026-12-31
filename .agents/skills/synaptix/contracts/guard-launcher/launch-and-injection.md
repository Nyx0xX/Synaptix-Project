---
owner: auth-launcher
status: verified
last_verified_commit: cabb83d
last_verified_date: 2027-01-01
source_paths:
  - SynaptixLauncher/src-tauri/src/launch
  - SynaptixLauncher/src-tauri/src/commands/launch_cmd.rs
  - SynaptixLauncher/crates/synaptix-core/src/process/default_set.rs
  - SynaptixLauncher/crates/synaptix-core/src/process/nextgen_handoff.rs
  - SynaptixLauncher/crates/synaptix-core/src/process/client_manifest.rs
  - SynaptixLauncher/src-tauri/launcher.manifest
  - SynaptixGuard/src/client/app/Exports.def
---

# Guard ↔ Launcher ↔ Client Rebuild Launch & Injection Contract

## Elevation, `DefaultSet.tmp`, and Binary Discovery (Verified Across Tracks 1, 2 & 5)

- **Elevation:** `SynaptixLauncher.exe` embeds `requireAdministrator` + `longPathAware=true` ONLY on `PROFILE=release` + `custom-protocol` (`src-tauri/build.rs`, `launcher.manifest`).
- **`DefaultSet.tmp` (`default_set.rs`, `launch_cmd.rs`):** Written atomically with protected DACL (`SYSTEM`/`Admins`/`Owner`) to `<game_dir>\System\DefaultSet.tmp` as a 93B LE XOR blob for `"4.15"`, paired with a `120s` server handover TTL (`reaper.rs`).
  - **Minor mismatch (`CTR-012`, non-blocking for `[1,1]` Zone login):** `03. Rebuild/src/net/DefaultSet.cpp` XORs offset `87` (`adult`, 4B) with `0xD29C283Bu`, whereas Launcher `default_set.rs` writes plain `0u32`.
- **Binary discovery (`discover_bins`):** Enumerates PE `*.bin` (`0x014C` x86 / `0x8664` x64), returning `launch.chooseBin` if `> 1` without `preferred_bin`.

## 32-Bit Injection vs. 64-Bit Direct Spawn (`launch/mod.rs`, `launch_cmd.rs`)

- **x86 (`RF_Online.bin`, PE `0x014C`):** Verifies `Synaptix\Synaptix.dll` + 32-bit launcher → INI sync → `DefaultSet.tmp` → `ensure_laa` (one-time `.bak`, sets `0x0020`) → `CREATE_SUSPENDED` (`"<exe>" start`) → `CreateRemoteThread(LoadLibraryW)` (`10s` timeout) → `ResumeThread` (`TerminateProcess` on error).
- **x64 (`ClientEngine::NextGenX64` / `SynaptixClient.exe` / `Reforged Faith Online.bin`, PE `0x8664`):** Phase S5 (`cabb83d`) replaces `DefaultSet.tmp` with a zero-disk **stdin handoff**: `nextgen_handoff.rs` spawns `<exe> --stdin-handoff start` with piped UTF-8 JSON `NextGenHandoff` (`schema: "synaptix.launch_handoff"`, `version: 1`, `ttl_sec: 45`, `BCryptGenRandom` 16-byte nonce, raw un-XORed `nation` index, `<= 4096` bytes), flushes, and closes stdin EOF (`DefaultSet.tmp` is NOT written for `NextGenX64`). Before spawn, `preflight_nextgen` runs `client_manifest.rs` Ed25519 verification on `client_manifest.json` + `.sig` (domain separator `b"SYNAPTIX-CLIENT-MANIFEST-V1\n"`, multi-key `kid`, `safe_fs` reparse check, open-handle SHA-256). Track 7 still needs to wire `--stdin-handoff` reader (`synaptix_shield::handoff::read_and_validate_handoff`) and publish `<kid>:<64-hex>` for `src-tauri/client_manifest_pubkey.hex`.
- **Frozen `Synaptix.dll` client exports (`Exports.def`):** `SynaptixInit`, `SynaptixVersion`, `SynaptixConfig`, `SynAPI_{SetHost,Login,GetServers,Launch}`. (`Synaptix_Wakeup` is `SynaptixBoot.dll`'s server export.)
