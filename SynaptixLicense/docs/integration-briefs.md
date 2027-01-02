# SynaptixLicense v1 — Product Integration Dev Briefs

Copy-paste-ready Dev Briefs for integrating `SynaptixLicense v1` across Tracks 1–4 and Track 7 (`SynaptixClient/gdext`).

## Cross-Target Compilation Contract (`synaptix-license-core`)

| Consumer Target | Features | TLS Backend | HWID Source |
|---|---|---|---|
| `x86_64-pc-windows-msvc` (`SynaptixStudio`, `SynaptixGuard`, `SynaptixAuthServer` Win) | `["hwid", "fetch"]` | `native-tls` (Windows SChannel, zero NASM) | `Win32_BaseBoard.SerialNumber` (MTA) → `MachineGuid` (`KEY_WOW64_64KEY`) |
| `i686-pc-windows-msvc` (`SynaptixLauncher` 32-bit) | `default-features = false, features = ["fetch"]` | `native-tls` (Windows SChannel, zero NASM) | Disabled (`server_hwid = None`) |
| `x86_64-unknown-linux-gnu` (`SynaptixAuthServer` / `SynaptixZoneServer`) | `["hwid", "fetch"]` | `rustls` + `WebPki` (zero OpenSSL dev headers) | `/etc/machine-id` → `/var/lib/dbus/machine-id` |
| `x86_64-pc-windows-msvc` (`SynaptixClient/gdext` offline gate) | `default-features = false` | **Compiled out** (zero outbound HTTP) | Disabled (`server_hwid = None`) |

## Shared Cryptographic & Hosting Constants

| Constant | Value |
|---|---|
| **Embedded Ed25519 Public Key (64-hex)** | `fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501` |
| **Public Key SHA-256 Fingerprint (raw 32 bytes)** | `58aa000a9e0e64b168a6c9fc58f0a0cd9f861a33cb702ac2acfbf491e9eb34eb` (`58aa000a9e0e64b1`) |
| **Public Key Source File** | `SynaptixLicense/license_pubkey.hex` |
| **GitHub Pages Base URL** | `https://nyx0xx.github.io/synaptix-licenses/v1` |
| **Studio Registry Endpoint** | `https://nyx0xx.github.io/synaptix-licenses/v1/studio/licenses.json` (+ `.sig`) |
| **Customer License Endpoint** | `https://nyx0xx.github.io/synaptix-licenses/v1/customers/<customer_id>.json` (+ `.sig`) |
| **Schema Version** | `1` (unknown JSON fields MUST be ignored; `schema != 1` MUST be rejected) |
| **Salted Hash Formula** | `hex_lower(SHA256("SYNAPTIX-LIC-V1\|" + salt + "\|" + value.trim().to_ascii_uppercase()))` |
| **HTTP Policy** | HTTPS-only, `max_redirects(0)`, `5s` timeout, `256 KiB` JSON cap, **zero embedded GitHub PATs** |

---

## Brief 1 — Track 4 (`SynaptixStudio`, Phase 1)

```text
TASK: Integrate SynaptixLicense v1 into SynaptixStudio (Phase 1)
TRACK: Track 4 (SynaptixStudio)
LOAD ONLY:
- .agents/skills/synaptix/contracts/licensing/schema-and-crypto.md
- .agents/skills/synaptix/contracts/licensing/product-integration-matrix.md
- SynaptixLicense/crates/synaptix-license-core/src/lib.rs

OBJECTIVE:
Replace the legacy `nyx-dev.my.id` licensing backend in `SynaptixStudio/crates/synaptix-core/src/license.rs`
with `synaptix-license-core` (`schema: 1`, GitHub Pages `v1/studio/licenses.json`, 72h offline grace cache).

EMBEDDED PUBLIC KEY (64-hex, from `SynaptixLicense/license_pubkey.hex`):
`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

CARGO DEPENDENCY (`SynaptixStudio/crates/synaptix-core/Cargo.toml`):
```toml
synaptix-license-core = { path = "../../../SynaptixLicense/crates/synaptix-license-core", features = ["hwid", "fetch"] }
```

EXACT RUST API USAGE:
```rust
use synaptix_license_core::{
    default_studio_registry_url, get_canonical_hwid, verify_studio_online, SignedCache,
    StudioVerifyResult, VerifyOutcome, DEFAULT_STUDIO_GRACE_HOURS,
};

pub const SYNAPTIX_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

pub fn verify_studio_seat(license_key: &str, cache_dir: &std::path::Path) -> StudioVerifyResult {
    let hwid = get_canonical_hwid();
    let cache = SignedCache::new(cache_dir, "studio-license");
    verify_studio_online(
        &default_studio_registry_url(),
        SYNAPTIX_LICENSE_PUBKEY_HEX,
        license_key,
        &hwid,
        Some(&cache),
        Some(DEFAULT_STUDIO_GRACE_HOURS), // 72h
    )
}
```

CONSTRAINTS:
- Remove all references and HTTP calls to `nyx-dev.my.id`.
- Never embed any GitHub PAT or private key.
- Persist the signed cache (`SignedCache`) under the Studio app data directory (e.g. `%APPDATA%\SynaptixStudio\license`).
- Expose `get_canonical_hwid()` in the Studio License UI with a 1-click "Copy HWID" button so buyers can send their HWID for provisioning.
- Fail closed on `SignatureInvalid`, `RollbackDetected`, `SchemaUnsupported`, `Revoked`, `Suspended`, `Expired`, `HwidMismatch`, `InvalidKey`, and `UnreachableNoCache`.
- Display `result.message` cleanly in the Studio activation modal; show offline grace status when `result.outcome == VerifyOutcome::ValidCached`.

ACCEPTANCE CRITERIA:
1. Zero references to `nyx-dev.my.id` remain in `SynaptixStudio/`.
2. Unit tests cover: online valid seat, 72h offline `ValidCached`, >72h grace expiry, HWID mismatch, revoked seat superseding cached active seat, and tampered cache failing closed.
3. `cargo test` and `cargo build` pass cleanly on `x86_64-pc-windows-msvc`.
4. End report with `SKILL DELTA`.
```

---

## Brief 2 — Track 2 (`SynaptixLauncher` `i686`, Phase 1)

```text
TASK: Add SynaptixLicense v1 Customer Gate to SynaptixLauncher (Phase 1, 32-bit i686)
TRACK: Track 2 (SynaptixLauncher)
LOAD ONLY:
- .agents/skills/synaptix/contracts/licensing/schema-and-crypto.md
- .agents/skills/synaptix/contracts/licensing/product-integration-matrix.md
- SynaptixLicense/crates/synaptix-license-core/src/lib.rs

OBJECTIVE:
Add a self-contained license verification module (`<= 200` LOC) to `SynaptixLauncher` (`i686-pc-windows-msvc`)
checking the server operator's customer deployment entitlement at `v1/customers/<customer_id>.json`
with a 24h signed offline grace cache.

EMBEDDED PUBLIC KEY (64-hex, from `SynaptixLicense/license_pubkey.hex`):
`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

CARGO DEPENDENCY (`SynaptixLauncher/Cargo.toml` — adjust relative path if inside a workspace member):
```toml
synaptix-license-core = { path = "../SynaptixLicense/crates/synaptix-license-core", default-features = false, features = ["fetch"] }
```

EXACT RUST API USAGE:
```rust
use synaptix_license_core::{
    default_customer_license_url, verify_customer_online, CustomerVerifyResult, SignedCache,
    DEFAULT_LAUNCHER_GRACE_HOURS,
};

pub const SYNAPTIX_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

pub fn check_launcher_license(customer_id: &str, cache_dir: &std::path::Path) -> Result<(), String> {
    let url = default_customer_license_url(customer_id);
    let cache = SignedCache::new(cache_dir, "launcher-license");
    let res: CustomerVerifyResult = verify_customer_online(
        &url,
        SYNAPTIX_LICENSE_PUBKEY_HEX,
        Some(customer_id),
        None, // NEVER gate individual players on HWID
        Some(&cache),
        Some(DEFAULT_LAUNCHER_GRACE_HOURS), // 24h
    );

    if !res.is_allowed() {
        let msg = res
            .license
            .as_ref()
            .map(|l| l.products.launcher.message.trim())
            .filter(|m| !m.is_empty())
            .unwrap_or(&res.message)
            .to_string();
        return Err(msg);
    }

    if let Some(lic) = res.license {
        if !lic.products.launcher.enabled {
            let msg = if lic.products.launcher.message.trim().is_empty() {
                "Server launcher access is currently disabled by license policy.".to_string()
            } else {
                lic.products.launcher.message
            };
            return Err(msg);
        }
    }

    Ok(())
}
```

CONSTRAINTS:
- Keep the new launcher license module `<= 200` LOC.
- `default-features = false, features = ["fetch"]` ONLY — do NOT enable `hwid` in the player-facing Launcher.
- NEVER collect or verify individual player HWIDs (always pass `server_hwid: None`).
- When verification fails or `products.launcher.enabled == false`, disable/block the "Start Game" action and display `products.launcher.message` (falling back to `res.message` if empty).
- Must compile cleanly for `--target i686-pc-windows-msvc` with zero new panics and zero embedded GitHub PATs.

ACCEPTANCE CRITERIA:
1. New license module is `<= 200` LOC and compiles on `i686-pc-windows-msvc`.
2. Start button is blocked and displays `products.launcher.message` when license is revoked, suspended, expired, or `products.launcher.enabled == false`.
3. Offline launch succeeds within 24h via `SignedCache` and fails closed after 24h or on cache tampering.
4. `cargo check --target i686-pc-windows-msvc` and `cargo test` pass cleanly.
5. End report with `SKILL DELTA`.
```

---

## Brief 3 — Track 2 (`SynaptixAuthServer`, Phase 2)

```text
TASK: Integrate SynaptixLicense v1 into SynaptixAuthServer (Phase 2)
TRACK: Track 2 (SynaptixAuthServer)
LOAD ONLY:
- .agents/skills/synaptix/contracts/licensing/schema-and-crypto.md
- .agents/skills/synaptix/contracts/licensing/product-integration-matrix.md
- SynaptixLicense/crates/synaptix-license-core/src/lib.rs

OBJECTIVE:
Enforce customer deployment licensing + VPS server HWID verification in `SynaptixAuthServer` at startup
and every 6 hours, clamp `max_users <= min(2532, license.products.auth_server.max_users)`, and surface
a 14-day expiry warning banner in the Admin Panel.

EMBEDDED PUBLIC KEY (64-hex, from `SynaptixLicense/license_pubkey.hex`):
`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

CARGO DEPENDENCY (`SynaptixAuthServer/Cargo.toml`):
```toml
synaptix-license-core = { path = "../SynaptixLicense/crates/synaptix-license-core", features = ["hwid", "fetch"] }
```

EXACT RUST API USAGE:
```rust
use synaptix_license_core::{
    default_customer_license_url, get_canonical_hwid, now_unix, verify_customer_online,
    CustomerVerifyResult, SignedCache, DEFAULT_SERVER_GRACE_HOURS, MAX_AUTH_SERVER_USERS,
};

pub const SYNAPTIX_LICENSE_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";
pub const EXPIRY_BANNER_WINDOW_SECS: u64 = 14 * 24 * 3600;

pub struct AuthLicenseState {
    pub allowed: bool,
    pub effective_max_users: u32,
    pub expires_at: u64,
    pub expiry_warning: bool,
    pub message: String,
}

pub fn evaluate_auth_license(
    customer_id: &str,
    configured_max_users: u32,
    cache_dir: &std::path::Path,
) -> AuthLicenseState {
    let hwid = get_canonical_hwid();
    let url = default_customer_license_url(customer_id);
    let cache = SignedCache::new(cache_dir, "auth-license");
    let res: CustomerVerifyResult = verify_customer_online(
        &url,
        SYNAPTIX_LICENSE_PUBKEY_HEX,
        Some(customer_id),
        Some(&hwid),
        Some(&cache),
        Some(DEFAULT_SERVER_GRACE_HOURS), // 72h
    );

    if let Some(lic) = res.license {
        let allowed = res.is_allowed() && lic.products.auth_server.enabled;
        let cap = lic.products.auth_server.max_users.min(MAX_AUTH_SERVER_USERS);
        let effective_max_users = configured_max_users.min(cap);
        let now = now_unix();
        let expiry_warning = lic.expires_at > 0
            && lic.expires_at > now
            && (lic.expires_at - now) <= EXPIRY_BANNER_WINDOW_SECS;

        return AuthLicenseState {
            allowed,
            effective_max_users,
            expires_at: lic.expires_at,
            expiry_warning,
            message: res.message,
        };
    }

    AuthLicenseState {
        allowed: false,
        effective_max_users: 0,
        expires_at: 0,
        expiry_warning: false,
        message: res.message,
    }
}
```

CONSTRAINTS:
- Run verification on startup (abort/refuse client logins if `!allowed`) and schedule a background refresh every 6 hours (`21_600s`).
- Always enforce `effective_max_users <= min(2532, license.products.auth_server.max_users)` — never exceed RF Online AoP 4.15's 2,532 ceiling.
- Expose `expiry_warning` and `expires_at` to the AuthServer Admin Panel API to display a clear 14-day expiry warning banner.
- Never log or commit `authserver.toml` secrets or GitHub PATs; log only masked HWID (`synaptix_license_core::mask_hwid(&hwid)`).

ACCEPTANCE CRITERIA:
1. Startup verification blocks service activation on invalid/revoked/expired/HWID-mismatched licenses.
2. 6-hour background refresh updates `AuthLicenseState` and revokes active access if the remote manifest changes to `revoked` or `suspended`.
3. `max_users` clamping is unit-tested against `2532` and lower license caps.
4. Admin Panel renders the 14-day expiry banner when `0 < expires_at - now <= 14 days`.
5. `cargo test` passes cleanly. End report with `SKILL DELTA`.
```

---

## Brief 4 — Track 1 (`SynaptixGuard` Server, Phase 2)

```text
TASK: Integrate SynaptixLicense v1 into SynaptixGuard Server & Retire SynaptixMaster.dat (Phase 2)
TRACK: Track 1 (SynaptixGuard)
LOAD ONLY:
- .agents/skills/synaptix/contracts/licensing/schema-and-crypto.md
- .agents/skills/synaptix/contracts/licensing/product-integration-matrix.md
- SynaptixLicense/crates/synaptix-license-core/src/lib.rs

OBJECTIVE:
Integrate `synaptix-license-core` into `SynaptixGuard/rust/synaptix_engine` (`panic = "abort"` safe,
72h offline grace cache, VPS server HWID check), export the license status over `ZoneEngineABI.h`
(called strictly outside `DllMain`), propagate entitlement status to clients via `ModSyncServer`
(zero outbound HTTP from client `Synaptix.dll`), and retire legacy `SynaptixMaster.dat`.

EMBEDDED PUBLIC KEY (64-hex, from `SynaptixLicense/license_pubkey.hex`):
`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

CARGO DEPENDENCY (`SynaptixGuard/rust/synaptix_engine/Cargo.toml`):
```toml
synaptix-license-core = { path = "../../../SynaptixLicense/crates/synaptix-license-core", features = ["hwid", "fetch"] }
```

EXACT RUST + C ABI PATTERN:
- Inside `rust/synaptix_engine`, wrap `verify_customer_online(&default_customer_license_url(customer_id), SYNAPTIX_LICENSE_PUBKEY_HEX, Some(customer_id), Some(&get_canonical_hwid()), Some(&SignedCache::new(cache_dir, "guard-license")), Some(DEFAULT_SERVER_GRACE_HOURS))`.
- Export a C-ABI function in `ZoneEngineABI.h` (e.g. `int32_t synaptix_engine_verify_license(const char* customer_id, const char* cache_dir, SynaptixLicenseStatus* out_status);`) returning status code, `guard_server.enabled`, and `allowed_mods` mask/list.
- **CRITICAL:** Never invoke `synaptix_engine_verify_license` (WMI COM or HTTPS fetch) inside `DllMain`! Call it strictly from the ZoneServer post-init worker thread after loader lock release.
- Propagate verified license status and `products.guard_server.allowed_mods` from `SynaptixGuardServer` to connected clients via `ModSyncServer`. Client `Synaptix.dll` MUST make zero outbound GitHub/HTTP requests.

LEGACY RETIREMENT:
- Remove runtime dependency on static XOR `SynaptixMaster.dat` and deprecate/retire `SynaptixGuard/Tools/License/{Configs_Templates,Release_Config}/*.dat` once `ZoneEngineABI` verification is active.

CONSTRAINTS:
- Maintain `panic = "abort"` safety across all FFI boundaries (zero panics, validate all C pointers/UTF-8).
- Never embed GitHub PATs or private keys; never commit real customer HWIDs.
- Preserve Track 5 client zero-outbound-HTTP invariant.

ACCEPTANCE CRITERIA:
1. `rust/synaptix_engine` builds cleanly with `panic = "abort"` and `synaptix-license-core`.
2. `ZoneEngineABI.h` exports the license check and is invoked strictly outside `DllMain`.
3. `ModSyncServer` propagates license/mod policy to clients without any client HTTP calls.
4. Legacy `SynaptixMaster.dat` verification path is retired.
5. Rust + C++ tests/builds pass cleanly. End report with `SKILL DELTA`.
```

---

## Brief 5 — Track 3 (`SynaptixWebsite`, Phase 2 Optional)

```text
TASK: Integrate SynaptixLicense v1 Startup Check into SynaptixWebsite platform-api (Phase 2, Optional)
TRACK: Track 3 (SynaptixWebsite)
LOAD ONLY:
- .agents/skills/synaptix/contracts/licensing/schema-and-crypto.md
- .agents/skills/synaptix/contracts/licensing/product-integration-matrix.md
- SynaptixLicense/examples/node-verify-v1.mjs

OBJECTIVE:
Integrate the zero-dependency Node.js v22+ Ed25519 reference verifier (`SynaptixLicense/examples/node-verify-v1.mjs`)
into `SynaptixWebsite` `platform-api` startup to verify `v1/customers/<customer_id>.json` + `.sig`
and enforce `products.website.enabled === true` with a 72h signed offline grace cache.

EMBEDDED PUBLIC KEY (64-hex, from `SynaptixLicense/license_pubkey.hex`):
`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

EXACT NODE.JS API USAGE (ESM, zero new npm dependencies):
Copy or import `verifyWebsiteLicenseOnline` from `SynaptixLicense/examples/node-verify-v1.mjs`:
```js
import { verifyWebsiteLicenseOnline } from "./license/node-verify-v1.mjs";

const SYNAPTIX_LICENSE_PUBKEY_HEX =
  "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

export async function assertWebsiteLicensed() {
  const customerId = process.env.SYNAPTIX_CUSTOMER_ID;
  const cacheDir = process.env.SYNAPTIX_LICENSE_CACHE_DIR || "./.license-cache";
  const result = await verifyWebsiteLicenseOnline({
    customerId,
    pubkeyHex: SYNAPTIX_LICENSE_PUBKEY_HEX,
    cacheDir,
    graceHours: 72,
  });

  if (!result.allowed) {
    throw new Error(`[SynaptixLicense] Startup blocked (${result.outcome}): ${result.message}`);
  }
  return result;
}
```

CONSTRAINTS:
- Zero new `package.json` dependencies (uses built-in `node:crypto`, `node:fs`, and Node v22+ `fetch`).
- Never embed a GitHub PAT or private key; never commit `.env` or real buyer data.
- Reject `schema !== 1`, tampered payloads, revision rollbacks, and expired offline caches (>72h).

ACCEPTANCE CRITERIA:
1. `package.json` adds zero new runtime dependencies.
2. `node SynaptixLicense\examples\node-verify-v1.mjs --self-test` passes (exit 0).
3. `platform-api` startup checks `assertWebsiteLicensed()` and refuses boot (or enters maintenance lock) when `!result.allowed`.
4. End report with `SKILL DELTA`.
```

---

## Brief 6 — Track 7 (`SynaptixClient/gdext`, Offline Client Release Gate)

```text
TASK: Wire Non-Mock SynaptixLicense v1 Offline Gate in SynaptixClient/gdext
TRACK: Track 7 (SynaptixClient / Godot 4.8 gdext)
LOAD ONLY:
- .agents/skills/synaptix/contracts/licensing/schema-and-crypto.md
- .agents/skills/synaptix/contracts/licensing/product-integration-matrix.md
- SynaptixLicense/crates/synaptix-license-core/src/lib.rs

OBJECTIVE:
Enforce real (non-mock) offline `SynaptixLicense v1` verification in `SynaptixClient/gdext`
against the signed `SynaptixLauncher` cache (`launcher-license.{json,sig,meta,rev}`) with
ZERO outbound HTTP from the game client.

EMBEDDED PUBLIC KEY (64-hex, from `SynaptixLicense/license_pubkey.hex`):
`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`

CARGO DEPENDENCY (`SynaptixClient/gdext/Cargo.toml`):
```toml
synaptix-license-core = { path = "../../SynaptixLicense/crates/synaptix-license-core", default-features = false }
```

CONTRACT & CACHE ALIGNMENT:
- **Zero outbound HTTP:** `default-features = false` compiles out `ureq` (`fetch`) and `wmi`/`windows-sys` (`hwid`).
- **Product gate:** Check `res.is_allowed() && lic.products.launcher.enabled` on `CustomerLicenseV1` (`schema: 1`, `server_hwid = None`).
- **SignedCache layout:** Stem `"launcher-license"` (`launcher-license.{json,sig,meta,rev}`) in `%LOCALAPPDATA%\SynaptixLauncher\license` or `<exe_dir>\Synaptix\Launcher\license`, `DEFAULT_LAUNCHER_GRACE_HOURS = 24`, monotonic `.rev` floor, reject NTFS reparse points / symlinks.
- **Entry points:** `resolve_customer_license_at(None, OFFICIAL_LICENSE_PUBKEY_HEX, expected_customer_id, None, Some(&cache), Some(DEFAULT_LAUNCHER_GRACE_HOURS), now_unix())` and `verify_customer_bytes_at(...)`.
- **Canonical `VerifyOutcome` codes:** `Valid`, `ValidCached`, `Expired`, `Revoked`, `Suspended`, `HwidMismatch`, `InvalidKey`, `SignatureInvalid`, `RollbackDetected`, `SchemaUnsupported`, `UnreachableNoCache`.
- **Release gate:** Production / `--enforce-license` builds MUST fail closed when unconfigured or when no valid signed cache exists (no mock bypass in release).
```
