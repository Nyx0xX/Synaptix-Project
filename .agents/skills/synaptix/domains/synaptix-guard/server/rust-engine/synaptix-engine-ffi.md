---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/rust/synaptix_engine/Cargo.toml
  - SynaptixGuard/rust/synaptix_engine/src/abi.rs
  - SynaptixGuard/src/server/nativefix/ZoneEngineABI.h
---

# Rust `synaptix_engine` Staticlib and FFI

## Crate & Build (`SynaptixGuard/rust/synaptix_engine/`)

- Version `0.1.0`, Rust edition `2021`, `crate-type = ["staticlib"]`, target triple **`x86_64-pc-windows-msvc`**.
- Release profile: `opt-level = 3`, `lto = "fat"`, `codegen-units = 1`, `panic = "abort"`, `strip = "symbols"`.
- Modules: `abi.rs`, `bsp_cache.rs`, `crypto.rs`, `lib.rs`, `ringbuf.rs`, `spatial.rs`, `stats.rs` (26 `extern "C"` symbols matching `ZoneEngineABI.h`).
- Test command: `cargo test --manifest-path SynaptixGuard\rust\synaptix_engine\Cargo.toml --target x86_64-pc-windows-msvc`.
- `Build-Solution.ps1` builds Rust on `-Platform x64` and stages `--release` `synaptix_engine.lib` into `build/rust/x64/<Configuration>/` (even for `-Configuration Debug`).

## Critical FFI & Concurrency NO-GOs

- **`panic = "abort"`:** Every `catch_unwind` in Rust FFI is a **no-op in Release** — any panic kills `ZoneServer`.
- **Lock order (`ringbuf.rs`, `ZoneEngine.cpp`):** Always lock `m_csPop` **before** `m_csPush`.
- **Lifecycle:** `synaptix_engine_init` intentionally leaks `Box::into_raw` (`lib.rs`) — never re-init in a loop.
- **ABI version guard:** Runtime check `SYNAPTIX_ENGINE_ABI_VERSION = 1` (`abi.rs` ↔ `ZoneEngineABI.h`, returns `-2` on mismatch/`max_sockets==0`, `-1` on null). Verified sizes: `InitConfig = 112B`, `Stats = 88B`, `PlayerBitset = 320B` / `align 64` (compile-time asserts not yet added; C-mode `ZoneEngineABI.h` currently has `constexpr` outside `#ifdef __cplusplus` and omits `align(64)`).
