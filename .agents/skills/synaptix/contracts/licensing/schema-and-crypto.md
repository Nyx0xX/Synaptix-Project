---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# SynaptixLicense v1 — Cryptographic & JSON Contract

## Hosting & Trust Model (100% GitHub, Zero Backend)

- **Repository:** Dedicated public GitHub repo `https://github.com/Nyx0xX/synaptix-licenses`, served via **GitHub Pages** at `https://nyx0xx.github.io/synaptix-licenses/v1/...`.
- **Never embed a GitHub PAT** in any client or server binary. Privacy comes from salted SHA-256 hashes; integrity comes from Ed25519 signatures.
- **Dedicated keypair:** Master offline signing key `%USERPROFILE%\.synaptix-keys\license-master.key` (64-hex 32-byte seed, never committed); products embed only the 32-byte public key (`license_pubkey.hex`). Strictly separate from per-VPS `launcher_ed25519.key`.
- **Detached signature:** `<file>.sig` holds lowercase hex Ed25519 signature over the **exact raw bytes** of `<file>.json`. License repo `.gitattributes` MUST set `*.json -text` and `*.sig -text`.
- **HTTP fetch policy:** HTTPS-only (`max_redirects(0)`, `5s` timeout, `256 KiB` body cap; loopback HTTP permitted strictly in `#[cfg(debug_assertions)]` / unit tests).

## Canonical HWID & Salted Hashing

- **HWID source (Windows):** Query `Win32_BaseBoard.SerialNumber` on a fresh MTA thread → fallback `HKLM\SOFTWARE\Microsoft\Cryptography\MachineGuid`. Normalize with `trim().to_ascii_uppercase()`.
- **Salted hash formula:** `hex_lower(SHA256("SYNAPTIX-LIC-V1|" + salt + "|" + normalized_value))` where `salt` is a per-entry/per-customer 16+ hex random string. Never publish raw license keys or raw HWIDs to GitHub.

## Anti-Rollback & Offline Grace Cache

- Every signed JSON carries monotonic `revision: u64`, `generated_at: u64` (Unix seconds), and `offline_grace_hours: u32`.
- Clients persist verified `(json, sig)` plus `fetched_at` and monotonic `revision` floor (`license.rev`) locally.
- On startup: fetch remote → verify Ed25519 → enforce `revision >= floor` → update cache & floor → validate status/expiry/match.
- If network fails: re-verify cached `(json, sig)` with embedded pubkey → check `now - cached_fetched_at <= offline_grace_hours * 3600` (`72h` Studio/AuthServer/Guard; `24h` Launcher) → still enforce `expires_at` (`0` = lifetime). Tampered, expired, or absent cache fails closed.

## Frozen JSON Schemas (`schema: 1`)

- **Studio Tool Registry (`v1/studio/licenses.json`):**
  `{ schema: 1, product: "studio", revision: u64, generated_at: u64, offline_grace_hours: 72, entries: [{ id, label, status: "active"|"revoked"|"suspended", tier, salt, key_hash, hwid_hash, expires_at: u64, features: string[] }] }`
- **Customer Deployment License (`v1/customers/<customer_id>.json`):**
  `{ schema: 1, customer_id, display_name, status: "active"|"revoked"|"suspended", revision: u64, generated_at: u64, expires_at: u64, offline_grace_hours: 24, salt, server_hwid_hashes: string[], products: { launcher: { enabled, message }, auth_server: { enabled, max_users }, guard_server: { enabled, allowed_mods: string[] }, website: { enabled } } }`
- Unknown JSON fields MUST be ignored by consumers (forward-compatible evolution); unknown `schema != 1` MUST be rejected.
