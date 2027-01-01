# Cross-Track Server Contract — Client Attestation & Server Identity Pinning (Track 7 ↔ Track 8)

**Status:** **LOCKED & AGREED** (Track 7 ↔ Track 8, 2027-01-01) — Ready for post-parity Track 8 milestone  
**Transport:** TCP **`:27780`** (`zs-protocol`, `MSG_TYPE_ATMOSPHERE = 251`, `0xFB`) — NOT `:10005` (`zs-modsync`).  
**Client Reference Implementation:** `SynaptixClient/security/crates/synaptix-shield/src/{integrity.rs, server_pin.rs, watchdog.rs}`  
**Strict Wire Gating Rule (Track 8 Verified):** Because legacy `RF_Online_415.bin` + `Synaptix.dll` ALSO uses `WireMode::StatUncap32`, the server MUST emit `[251, 21]` / `[251, 22]` **ONLY** to sessions that explicitly opt in by sending **`[251, 20]`** (`ServerIdentityChallenge`) — NEVER blindly to all `StatUncap32` sessions.

---

## 1. Opcode Allocation (Type `251` — Synaptix Extended Namespace)

Type `251` already hosts Atmosphere Sync (`[251, 1..=4, 10]`) and Wire Mode (`[251, 11]`). Client Security Attestation & Server Identity Pinning reserve sub-opcodes **`20..=23`**:

| Opcode | Direction | Purpose |
|---|---|---|
| `[251, 20]` | **C2S** | `ServerIdentityChallenge` — Client sends fresh 32-byte `client_nonce` before entering world |
| `[251, 21]` | **S2C** | `ServerIdentityProof` — Server returns Ed25519 signature proving it is an official Synaptix server (prevents rival servers from hijacking our 4K Godot client) |
| `[251, 22]` | **S2C** | `AttestationChallenge` — Server sends random 32-byte `nonce` + `server_epoch_sec` at join and periodically every 60–120s |
| `[251, 23]` | **C2S** | `AttestationResponse` — Client returns bound SHA-256 proof + `ShieldFlags` bitmask + monotonic `liveness_counter` + `manifest_sha256` + `code_section_sha256` + `hwid_digest` |

---

## 2. Exact Wire Layouts (Little-Endian, Unpadded)

### `[251, 20]` `ServerIdentityChallenge` (C2S — `32` bytes)
| Offset | Type | Field |
|---:|---|---|
| `0` | `[u8; 32]` | `client_nonce` (OS CSPRNG) |

### `[251, 21]` `ServerIdentityProof` (S2C — variable `<= 256` bytes)
Signed message: `"SYNAPTIX-SERVER-ID-V1\n" || client_nonce[32] || (server_id.len() as u16 LE) || server_id_utf8 || server_unix_sec_u64_le`

| Offset | Type | Field |
|---:|---|---|
| `0` | `u8` | `kid_len` (`<= 32`) |
| `1` | `[u8; kid_len]` | `kid` (UTF-8 key ID, e.g. `"srv-2027"`) |
| `..` | `u8` | `server_id_len` (`<= 128`) |
| `..` | `[u8; server_id_len]` | `server_id` (UTF-8, e.g. `"synaptix-main-01"`) |
| `..` | `u64 LE` | `server_unix_sec` (max skew `<= 300s`) |
| `..` | `[u8; 64]` | Ed25519 signature bytes |

### `[251, 22]` `AttestationChallenge` (S2C — `40` bytes)
| Offset | Type | Field |
|---:|---|---|
| `0` | `[u8; 32]` | `nonce` (OS CSPRNG, single-use per challenge) |
| `32` | `u64 LE` | `server_epoch_sec` |

### `[251, 23]` `AttestationResponse` (C2S — `141` bytes)
Proof formula: `SHA-256("SYNAPTIX-ATTEST-V1\n" || nonce[32] || server_epoch_sec_le[8] || flags_le[4] || liveness_counter_le[8] || manifest_sha256[32] || code_section_sha256[32] || hwid_digest[32])`

| Offset | Type | Field |
|---:|---|---|
| `0` | `u8` | `protocol_version` (`1`) |
| `1` | `u32 LE` | `flags` (`ShieldFlags` bitmask) |
| `5` | `u64 LE` | `liveness_counter` (must strictly increase between consecutive challenges!) |
| `13` | `[u8; 32]` | `manifest_sha256` (compared against server's allowlisted active client manifest hashes) |
| `45` | `[u8; 32]` | `code_section_sha256` (baseline `.text` hash of client module) |
| `77` | `[u8; 32]` | `hwid_digest` (salted SHA-256 machine fingerprint) |
| `109` | `[u8; 32]` | `proof_sha256` |

---

## 3. Lifecycle, Key Rotation & Progressive Enforcement

- **Session Lifecycle (`[251, 20..=23]`):** Bound **per TCP session** on `:27780`.
  - On every new TCP connection (including reconnects), `SynaptixClient` sends `[251, 20]` right after handshake to opt in and verify server identity (`[251, 21]`).
  - Once opted in, the server sends `[251, 22]` at world join and periodically every `60–120s` for the lifetime of that TCP session. Intra-server map transfers / portal warps do **not** reset the monotonic `liveness_counter` or require re-pinning.
- **Key Rotation (`[251, 21]`):** `kid` (UTF-8, `<= 32 B`) selects the verifying key from the client's embedded multi-key `TrustedKeyRing` (up to 2 active keys simultaneously during rotation windows).
- **Phase S7 Sequencing:** Per-session AEAD transport crypto (retiring stock public RF 4.15 VCAES keys for `SynaptixClient`) will negotiate cleanly **after** `[251, 20..=21]` is live, without affecting `RF_Online_415.bin`.
- **Enforcement Stages (`world_security_audit_log` + `close_slot_with_reason`):**
  1. **Staging / Closed Beta (`observe` mode):** Log all `ShieldFlags` and invalid proofs to `world_security_audit_log` without kicking, to verify `0` false positives.
  2. **Production (`strict` mode):**
     - **Hard Reject (Immediate Disconnect):** Invalid `proof_sha256` or missing response within `15s`; frozen `liveness_counter <= prev_liveness_counter`; unknown `manifest_sha256`; `CODE_SECTION_TAMPERED` (`1 << 7`); `MANIFEST_INTEGRITY_FAILED` (`1 << 8`).
     - **Soft Kick + Audit Log:** `DEBUGGER_ATTACHED` (`1 << 0`), `PROXY_DLL_DETECTED` (`1 << 2`), `GRAPHICS_RIPPER_DETECTED` (`1 << 3`), `API_HOOK_DETECTED` (`1 << 4`), `CLOCK_SPEEDHACK_DRIFT` (`1 << 6`).
     - **Observe / GM Flag First (Never Blind Ban):** `FOREIGN_MODULE_DETECTED` (`1 << 1`), `CHEAT_TOOL_DETECTED` (`1 << 5`), `SYNTHETIC_INPUT_ANOMALY` (`1 << 10`), `VM_ENVIRONMENT_OBSERVED` (`1 << 11`).
