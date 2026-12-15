---
owner: auth-launcher
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/crates/auth-proto/src/login_wire.rs
  - SynaptixAuthServer/crates/auth-core/src/engine.rs
  - SynaptixAuthServer/crates/auth-api/src/wave3_routes.rs
  - SynaptixLauncher/crates/synaptix-core/src/network/packets.rs
---

# AuthServer ↔ Launcher: World Selection, Framing & 2FA

## Framing & Protocol Invariants

- **Header:** 4-byte `_MSG_HEADER` `[wSize: u16 LE][type0: u8][type1: u8]` (`type0 = 21 / 0x15` for Login; keepalive `[05,00,65,00,00]`).
- **AoP 4.15 login payloads:** `53B` / `27B` payload (`57B` / `31B` total with 4B header). Legacy `2.2.3.2` 13B profile is removed.
- **Version string:** Launcher sends `DEFAULT_VERSION = "4.15"` (`packets.rs`); AuthServer ignores `client_version` in `[21, 5]`.
- **World code:** Launcher MUST send each world's real `World.code` (never sorted array index `0..N-1`), else `select-world` fails with `ret_code = 29`.
- **NO-GO (`login_wire.rs`):** Never emit `login_ret = 6` on `[21, 4]` errors — both Launcher and Client Rebuild treat `0 | 6` as SUCCESS.

## Token Lifetimes & TOTP 2FA

- **HTTP `session_token`:** **Not** single-use — `600s` sliding idle TTL (`LOBBY_IDLE_SECS`), switching to `120s` handover timeout on `/select-world`. Single-use `30s` token is `POST /api/v1/ws/ticket` (for `/ws/v1/live?ticket=`).
- **2FA enforcement:** `auth-api` returns HTTP 401 `code: "login.2fa_required"` (plus `login.invalid_2fa`, `login.2fa_reused`); Launcher checks `login.2fa_required` (`LoginForm.svelte`) and passes optional `totp_code`. Enforced on `/api/v1/client/{login,change-password,reset-pin,2fa/*,email/send-verify,email/change-request,profile/birthday}`. TCP `10001` rejects 2FA accounts (`ret_code = 4`).
