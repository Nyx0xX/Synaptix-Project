# SynaptixZoneServer (`synaptix-zoned`) — Open Questions & Native Deviations

This file tracks every confirmed deviation from native RF Online AoP 4.15 (`ZoneServer_Regular_1_0_x64 (Default).exe`), every modern-server alternative proposal, and every feature absent from the original 4.15 binary. **One owner decision per item; gameplay is never silently altered.**

---

## 1. Confirmed Absent Features in Native AoP 4.15

### OQ-01: Relic / Item Collection Screen (Section 6.15)
- **Finding:** `ZoneServer_Regular_1_0_x64 (Default).exe.{c,h}` has **0** handlers, structs, or `.dat` tables for a Relic / Item Collection system (that system was introduced in later post-4.15 CCR updates).
- **Native Behaviour:** Does not exist in AoP 4.15.
- **Options for Owner:**
  - **A (Native 4.15):** Hide or mark the Relic Collection UI in `SynaptixClient/godot/` as disabled/coming-soon.
  - **B (Synaptix Extension `[251, x]`):** Design a clean Synaptix-native collection table + `[251, x]` wire contract in S5/S6.

---

## 2. Protocol & Client Compatibility Decisions

### OQ-02: Protocol Version `100644` Retention (Section 1 / Owner Decision #1)
- **Status:** **S6-RC OWNER DECISION REQUIRED (Recommended: Keep `100644` during initial dual-client rollout; drop after `SynaptixClient` GA).**
- **Detail:** `PROTOCOL_VER_NATIVE_CLIENT_415 = 100_644` (`accepted_protocol_versions = [126455, 100644]`) remained enabled across S0–S6 so `synaptix-zoned` can be live-tested and run side-by-side against both `SynaptixClient` (`126455`) and stock `RF_Online_415.bin` (`100644`). Removing `100644` from `zoneserver.toml` `[wire] accepted_protocol_versions` is a zero-code config flip once `SynaptixClient` reaches GA and stock `RF_Online_415.bin` is sunset.

### OQ-03: Legacy / Internal Appendix 1 Handlers (29 entries)
- **Status:** **DECIDED (`WONT_IMPLEMENT`).**
- **Detail:** Legacy billing callbacks (`Billing*`, `ChinaBilling*`, `TaiwanBilling*`), dead Korean PC-cafe hooks (`PcBangPrimiumCouponRequest`, `SelectPcBangRewardRequest`, `ConEventTotalSalesCheck`), and old Win32 Control/WebAgent sockets are documented as `WONT_IMPLEMENT` in `docs/audit/STATUS_MATRIX.md`.

### OQ-04: `[251, 1..=4, 10]` Atmosphere Sync & Future Synaptix Capability Handshake (Section 10)
- **Native Behaviour:** Stock `RF_Online_415.bin` has no opcode `251` and disconnects if sent one.
- **Current Behaviour:** Strictly gated behind `wire.gate_atmosphere_sync_to_modern_clients = true` (only emitted to sessions that send `[251, 10]` or run in `WireMode::StatUncap32`).
- **Proposal for S1:** Add `[251, 11]` `ServerCapabilities` pushed immediately after `[251, 10]` (reporting `protocol_contract_version`, `wire_mode`, `max_party_size`, `stat_uncap32`, `relic_collection`) so `SynaptixClient` auto-enables features without hardcoding.

---

## 3. Gameplay & Balance Deviations (Native vs. Modern Alternative)

### OQ-05: Bellato MAU 0-HP Key Policy (`world.mau_key_destroy_on_zero_hp`)
- **Native AoP 4.15 Behaviour:** Configurable; AoP 4.15 defaults to NPC-repairable (`false`), whereas classic RF Online destroyed the MAU key at 0 HP (`true`).
- **Current Default:** `false` (NPC-repairable) in `zoneserver.sample.toml` and `zoneserver.dev.toml`. Confirm whether launch world keeps `false`.

### OQ-06: UILock / Fireguard Modal (`wire.require_uilock`)
- **Native Behaviour:** Prompts PIN creation/verification (`[13, 127/129/131/134]`).
- **Current Default:** `false` (auto-promotes accounts without a PIN to `byUILock = 2` so `SynaptixClient` and `RF_Online_415.bin` enter without modal deadlock). Confirm whether production launch enables `require_uilock = true` once Godot UILock modal is built.

### OQ-07: Party Size (`8` Stock vs. `12` `PartySizeExpansion`)
- **Native Behaviour:** `8` members (`Vanilla415`).
- **Current Behaviour:** `8` in `Vanilla415`, up to `12` in `StatUncap32`. Confirm desired launch cap.

### OQ-08: Currency Exchange Tax (`CPlayer::pc_ExchangeGoldForDalant` / `pc_ExchangeDalantForGold`)
- **Native Behaviour:** `10%` tax on both Dalant→Gold (`.c:113666`) and Gold→Dalant (`.c:113766`) for non-KR/TW nation codes.
- **Current Behaviour:** Restored to native `10%` on both directions in `crates/zs-sim/src/store_and_trunk.rs`. Confirm whether to expose both rates in `zoneserver.toml` `[rates]`.

### OQ-09: Pit Boss World Announcements (P0-3)
- **Native Behaviour:** `CBossSchedule` (`0x14035EFB0..0x14035F380`) announces only true scheduled Pit Boss spawns, never initial `_mon_block` map wake-up bursts.
- **Current Behaviour:** Fixed in S0 so only `boss_schedule_idx.is_some()` emits `[2, 14]` Pit Boss announcements. Confirm whether GM-spawned Pit Bosses (`%spawn`) should also announce or stay silent.

---

## 4. Explicitly Deferred Post-Launch Handlers (S6-RC Audit of Remaining `30` `MISSING` Rows)

### OQ-10: Disposition of the `30` Remaining `MISSING` Rows in `docs/audit/STATUS_MATRIX.md`
- **Status:** **EXPLICITLY DEFERRED (Post-Launch / Optional Secondary Features).**
- **Audit Result:** Across all `309` native AoP 4.15 `ClientLineAnalysis` / Appendix 1 rows, **`250`** are implemented (`91` `DONE` + `159` `PARTIAL`), **`29`** are `WONT_IMPLEMENT` (`OQ-03`), and **`30`** remain `MISSING`. None of the `30` block core gameplay, combat, economy, social, Chip War, Dark Hole, or production launch:
  1. **Novelty / Event Consumables & Cash Rename (9 rows):** `(7, 30)` `ExchangeItemRequest`, `(7, 37)` `UseFireCrackerItemRequest`, `(7, 45)` `SetItemCheckRequest`, `(7, 46)` `UseSoccerBallItemRequest`, `(7, 49)` `UseRadarItemRequest`, `(7, 59)` `NPCLinkCheckItemRequest`, `(7, 63)` `UseRecallTeleportItemRequest`, `(7, 66)` `CharacterRenameCash`, `(7, 75)` `TalikCrystalExchangeRequest`.
  2. **Talik Recovery, Class Pre-Check & PvP/SMS Utility (7 rows):** `(11, 28)` `CanSelectClassRequest`, `(12, 19)` `TalikRecorverList`, `(12, 21)` `PvpCashRecorverWithTalik`, `(13, 18)` `PvpRankListRequest`, `(13, 103)` `SetRaceBossCryMsgRequest`, `(13, 113)` `SetGroupMapPointRequest`, `(52, 1)` `BossSMSMsgRequest`.
  3. **Patriarch Election Sub-Queries (6 rows):** `(56, 3)` `_eRegCandidate`, `(56, 8)` `_eQryAppoint`, `(56, 10)` `_eReqAppoint`, `(56, 12)` `_eRespAppoint`, `(56, 15)` `_eReqDischarge`, `(56, 16)` `_eReqPatriarchInform` *(core Patriarch vote/propose/punishment flows `(56, 4/5/14)` are already `DONE` in S5)*.
  4. **Transport Ship & Diagnostic Utility (3 rows):** `(13, 145)` `RequestTLLogoutTime`, `(20, 1)` `ObjectServerPosRequest`, `(33, 5)` `TransShipRenewTicketRequest`.
  5. **Unmapped Appendix 1 Legacy Entries (5 rows):** `CancelRaceBossSMSMsg`, `ConnectionStatusRequest`, `DisconnectGuildWarCharacterRequest`, `ExchangeGoldForPvPRequest`, `ZoneAliveCheckRequest` *(superseded by standard `[101, 0]` keepalive, `[102, 2/3]` anti-SH, and S4 guild battle/disconnect lifecycle)*.
- **Follow-Up:** Implement selectively post-launch only if `SynaptixClient` adds UI for a specific feature (e.g., `CharacterRenameCash` or `PvpRankListRequest`).
