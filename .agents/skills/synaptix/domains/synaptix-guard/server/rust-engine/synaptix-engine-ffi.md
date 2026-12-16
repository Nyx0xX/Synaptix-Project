---
owner: synaptix-guard
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/rust/synaptix_engine/Cargo.toml
  - SynaptixGuard/rust/synaptix_engine/src/abi.rs
  - SynaptixGuard/rust/synaptix_engine/src/license.rs
  - SynaptixGuard/src/server/nativefix/ZoneEngineABI.h
---

# Rust `synaptix_engine` Staticlib and FFI

## Crate & Build (`SynaptixGuard/rust/synaptix_engine/`)

- Version `0.1.0`, Rust edition `2021`, `crate-type = ["staticlib"]`, target triple **`x86_64-pc-windows-msvc`**. Depends on `synaptix-license-core` (`features = ["hwid", "fetch"]`; requires no extra Windows `.lib`s in `Synaptix.Server.vcxproj`).
- Release profile: `opt-level = 3`, `lto = "fat"`, `codegen-units = 1`, `panic = "abort"`, `strip = "symbols"`.
- Modules: `abi.rs`, `bsp_cache.rs`, `crypto.rs`, `lib.rs`, `license.rs`, `ringbuf.rs`, `spatial.rs`, `stats.rs` (**29** `extern "C"` symbols matching `ZoneEngineABI.h`, incl. `synaptix_engine_verify_license`, `synaptix_engine_get_hwid`, `synaptix_engine_verify_license_bytes`).
- Test command: `cargo test --manifest-path SynaptixGuard\rust\synaptix_engine\Cargo.toml --target x86_64-pc-windows-msvc`.
- `Build-Solution.ps1` builds Rust on `-Platform x64` and stages `--release` `synaptix_engine.lib` into `build/rust/x64/<Configuration>/` (even for `-Configuration Debug`).

## Critical FFI & Concurrency NO-GOs

- **`panic = "abort"`:** Every `catch_unwind` in Rust FFI is a **no-op in Release** — any panic kills `ZoneServer`. All license FFI code is strictly zero-panic (zero `.unwrap()`/`.expect()`/unchecked indexing).
- **Lock order (`ringbuf.rs`, `ZoneEngine.cpp`):** Always lock `m_csPop` **before** `m_csPush`.
- **Lifecycle:** `synaptix_engine_init` intentionally leaks `Box::into_raw` (`lib.rs`) — never re-init in a loop.
- **ABI version & layout guards:** Runtime check `SYNAPTIX_ENGINE_ABI_VERSION = 1` (`abi.rs` ↔ `ZoneEngineABI.h`, returns `-2` on mismatch/`max_sockets==0`, `-1` on null). `ZoneEngineABI.h` is C/C++ clean with compile-time size/alignment assertions on both sides (`abi.rs:157-169`, `ZoneEngineABI.h:156-165`): `InitConfig=112/8`, `Stats=88/8`, `PlayerBitset=320/64`, `LicenseRequest=56/8`, `LicenseResult=1320/8`.
