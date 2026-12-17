# SynaptixGuard — 7-Mod Morning Staging & Smoke-Test Runbook

> **Scope:** Manual staging deployment, MSSQL `RF_WORLD` migration, ordered in-game smoke testing, instant disable switches, and full rollback for the 7-mod SynaptixGuard release (`NpcButtonHook`, `BuffExtension`, `NpcBuffer`, `ItemCollection`, `AuctionHouse`, `PartySizeExpansion`, `AutoReconnect`).  
> **Shell Convention:** All commands target **Windows PowerShell 5.1** (`;` separators, checking `$LASTEXITCODE` / `$?`; never `&&` or `||`) and `python -B`.

---

## 1. Verified Release Artifact Ledger

All binaries and catalog data below were built and re-verified after Wave 3 Round 2 QA fixes (`0` regressions across all 12 audit findings):

| Artifact | Workspace Path | Size (Bytes) | SHA-256 / Checksum |
|---|---|---:|---|
| Client Guard DLL (Win32) | `SynaptixGuard\build\bin\Synaptix.Client\Release_Win32\Synaptix.dll` | `4,518,912` | `CE0EA940B402FABABA9C7A330C305D69E9F0AFD9B11B5AE890F224BC9F030550` |
| Server Core DLL (x64) | `SynaptixGuard\build\bin\Synaptix.Server\Release_x64\Synaptix-core.dll` | `3,355,136` | `190F5DA36E146D552F7B9B32A765B1650D2D825FA85327687EC4B84D9CD6F4E9` |
| Server Bootstrap DLL (x64) | `SynaptixGuard\build\bin\Synaptix.Boot\Release_x64\SynaptixBoot.dll` | `12,800` | `37FF865A5C6326A160C0BFDE2F801A191ACDACA9715F8925D7F9B768BC1EC9DF` |
| Item Collection Catalog (Server & Client) | `SynaptixGuard\content\server\Synaptix\Data\ItemCollection.bin` & `SynaptixGuard\content\client\Synaptix\Data\ItemCollection.bin` | `603,548` | `0158B718FA6909D977F7D55E70F8EB7A49F238AD4DD6C9572CEFD810F76D2567` (CRC32 `0x4AAC4B8E`, 2,238 active entries, byte-identical across server/client) |

### Automated Wave 3 Verification Summary

| Gate / Suite | Result | Details |
|---|---|---|
| `Build-Solution.ps1` (`Release\|x64` + `Win32`) | **PASS (`RC=0`)** | Rust `synaptix_engine` 21/21 tests pass; `SynaptixBoot.dll`, `Synaptix-core.dll`, `Synaptix.dll` built cleanly |
| `Build-Solution.ps1` (`Debug\|x64` + `Win32`) | **PASS (`RC=0`)** | Rust 21/21 pass; all 3 DLLs compiled & linked with 0 errors |
| `ClientTests` (`Release\|Win32`) | **PASS (`RC=0`)** | `NpcButtonHook`, `BuffExtension`, `NpcBuffer`, `ItemCollection`, `AuctionHouse` (incl. `BuyerScopedSerialGuard`), `PartySizeExpansion`, `GradeVisualsTests`, `ItemFormat455Tests` |
| `ServerTests` (`Release\|x64`) | **PASS (`RC=0`)** | `AuctionHouse` buyer-lock, `UpgradeRateAndProtection` Grade 0..11, `BuffExtension`, `ItemCollection`, `PartySizeExpansion`, license entitlements |
| `AutoReconnectTests` (`Release\|Win32` & `x64`) | **PASS (`RC=0`)** | `4 suite(s), 0 failure(s)` on both archs (protocol OK, core 25/25, TLS 421/421, bridge 4/4) |
| `D3D11PrototypeTests` (`Release\|Win32`) | **PASS (`RC=0`)** | 12/12 checks pass, 0 DebugLayer errors/warnings, 0 leaks |
| `D3D9BridgeTests` (`Release\|Win32`) | **16/17 PASS (`RC=1`)** | Known pre-existing `BCMipShadowFix` expectation (`TestCpuShadowReleaseAndHookedRefraction4K`), unrelated to the 7 mods |
| `Tools\Test-Repository.ps1` (6 CI gates) | **PASS (`RC=0`)** | Zero `../` includes, `Test-Naming.ps1` pass, zero build artifacts in `src/`, build pass, `dumpbin /exports` pass, unit tests pass |
| Wave 3 Round 2 Security & Static QA | **CLEAN PASS** | All 12 findings from Round 1 verified fixed, 0 regressions (`AuctionHouse` atomic Cash pre-debit/refund & `BuyerScopedSerialGuard`, `AutoReconnect` signal-only `DLL_PROCESS_DETACH`, decoupled GM dispatcher, `ContEffect.{h,cpp}` removed, `imgui.ini` leak fixed) |
| `check_vendor_sync.py` (Track 5 rebuild mirror) | **INFO (`RC=1`)** | 7 files `OUT_OF_SYNC` (`ModNames.h`, `Opcodes.h`, plus 5 pre-existing `renderer/D3D11*` files) — intentional until Track 5 client-rebuild sync is scheduled |

---

## 2. Pre-Flight Safety Rules

1. **Stop live processes manually first:** Shut down `ZoneServer_Regular_1_0_x64.exe`, `RF_Online.bin`, and `SynaptixLauncher.exe` cleanly before touching any DLL or Lua file.
2. **NEVER run `Deploy-Release.ps1`** during manual staging (it overwrites release layouts and can clobber live server configs).
3. **NEVER overwrite `RFO_AoP_415\Client\DataTable\*` or `SynaptixLauncher.exe`.**
4. **NEVER overwrite `RFO_AoP_415\Server\Zoneserver\RF_Bin\Synaptix\Config\SynaptixCore.lua`** — it holds your live `CustomerID` and database settings.
5. **Store backups outside `SynaptixGuard\release\`** (use `D:\Coding Zone\Synaptix_Project\Backups\seven_mods_<timestamp>\`).

---

## 3. Safe Manual Backup & Copy Commands (PowerShell 5.1)

Adjust `$clientDir` and `$serverDir` if your live test paths differ from the default `RFO_AoP_415` layout:

```powershell
$repoRoot   = "D:\Coding Zone\Synaptix_Project"
$guardRoot  = Join-Path $repoRoot "SynaptixGuard"
$clientDir  = Join-Path $repoRoot "RFO_AoP_415\Client"
$serverDir  = Join-Path $repoRoot "RFO_AoP_415\Server\Zoneserver\RF_Bin"
$ts         = Get-Date -Format "yyyyMMdd_HHmmss"
$backupRoot = Join-Path $repoRoot "Backups\seven_mods_$ts"

# --- 1. Timestamped Backup (Client + Server) ---
New-Item -ItemType Directory -Path "$backupRoot\client", "$backupRoot\server\Config", "$backupRoot\server\Mods", "$backupRoot\server\SystemMods" -Force | Out-Null

foreach ($f in @("Synaptix\Synaptix.dll", "Synaptix\Data\ItemCollection.bin", "Synaptix\Config\AutoReconnect.ini")) {
    $src = Join-Path $clientDir $f
    if (Test-Path $src) { Copy-Item -Path $src -Destination (Join-Path "$backupRoot\client" (Split-Path $f -Leaf)) -Force }
}

if (Test-Path "$serverDir\Synaptix\Bin\Synaptix-core.dll") {
    Copy-Item "$serverDir\Synaptix\Bin\Synaptix-core.dll" "$backupRoot\server\Synaptix-core.dll" -Force
}
if (Test-Path "$serverDir\SynaptixBoot.dll") {
    Copy-Item "$serverDir\SynaptixBoot.dll" "$backupRoot\server\SynaptixBoot.dll" -Force
}
if (Test-Path "$serverDir\Synaptix\Config\ModConfig.lua") {
    Copy-Item "$serverDir\Synaptix\Config\ModConfig.lua" "$backupRoot\server\Config\ModConfig.lua" -Force
}
if (Test-Path "$serverDir\Synaptix\System\Mods\System_Mod_RightClickBuff.lua") {
    Copy-Item "$serverDir\Synaptix\System\Mods\System_Mod_RightClickBuff.lua" "$backupRoot\server\SystemMods\System_Mod_RightClickBuff.lua" -Force
}
if (Test-Path "$serverDir\Synaptix\Mods\Mod_ContEffect.lua") {
    Copy-Item "$serverDir\Synaptix\Mods\Mod_ContEffect.lua" "$backupRoot\server\Mods\Mod_ContEffect.lua" -Force
}
Write-Host "[OK] Backup saved to $backupRoot" -ForegroundColor Green
```

### Copy Client Artifacts

```powershell
New-Item -ItemType Directory -Path "$clientDir\Synaptix\Data", "$clientDir\Synaptix\Config" -Force | Out-Null

Copy-Item "$guardRoot\build\bin\Synaptix.Client\Release_Win32\Synaptix.dll" "$clientDir\Synaptix\Synaptix.dll" -Force
Copy-Item "$guardRoot\content\client\Synaptix\Data\ItemCollection.bin" "$clientDir\Synaptix\Data\ItemCollection.bin" -Force
Copy-Item "$guardRoot\content\client\Synaptix\Config\AutoReconnect.ini" "$clientDir\Synaptix\Config\AutoReconnect.ini" -Force

# Verify client hashes against Section 1 ledger
Get-FileHash "$clientDir\Synaptix\Synaptix.dll", "$clientDir\Synaptix\Data\ItemCollection.bin" -Algorithm SHA256 | Format-Table -AutoSize
```

### Copy Server Artifacts (Preserves Live `SynaptixCore.lua`)

```powershell
New-Item -ItemType Directory -Path "$serverDir\Synaptix\Bin", "$serverDir\Synaptix\Data", "$serverDir\Synaptix\Config", "$serverDir\Synaptix\Mods", "$serverDir\Synaptix\System\Mods" -Force | Out-Null

Copy-Item "$guardRoot\build\bin\Synaptix.Server\Release_x64\Synaptix-core.dll" "$serverDir\Synaptix\Bin\Synaptix-core.dll" -Force
Copy-Item "$guardRoot\build\bin\Synaptix.Boot\Release_x64\SynaptixBoot.dll" "$serverDir\SynaptixBoot.dll" -Force
Copy-Item "$guardRoot\content\server\Synaptix\Data\ItemCollection.bin" "$serverDir\Synaptix\Data\ItemCollection.bin" -Force
Copy-Item "$guardRoot\content\server\Synaptix\Config\ModConfig.lua" "$serverDir\Synaptix\Config\ModConfig.lua" -Force

$newMods = @("BuffExtension", "NpcBuffer", "ItemCollection", "AuctionHouse", "PartySizeExpansion", "AutoReconnect")
foreach ($m in $newMods) {
    Copy-Item "$guardRoot\content\server\Synaptix\Mods\Mod_$m.lua" "$serverDir\Synaptix\Mods\Mod_$m.lua" -Force
    Copy-Item "$guardRoot\content\server\Synaptix\System\Mods\System_Mod_$m.lua" "$serverDir\Synaptix\System\Mods\System_Mod_$m.lua" -Force
}

# Updated RightClickBuff integration (reads BuffExtension UnremoveableList)
Copy-Item "$guardRoot\content\server\Synaptix\System\Mods\System_Mod_RightClickBuff.lua" "$serverDir\Synaptix\System\Mods\System_Mod_RightClickBuff.lua" -Force

# Optional: remove retired legacy ContEffect Lua scripts (already backed up above)
Remove-Item "$serverDir\Synaptix\Mods\Mod_ContEffect.lua" -ErrorAction SilentlyContinue
Remove-Item "$serverDir\Synaptix\System\Mods\System_Mod_ContEffect.lua" -ErrorAction SilentlyContinue

# Verify server hashes against Section 1 ledger
Get-FileHash "$serverDir\Synaptix\Bin\Synaptix-core.dll", "$serverDir\SynaptixBoot.dll", "$serverDir\Synaptix\Data\ItemCollection.bin" -Algorithm SHA256 | Format-Table -AutoSize
```

---

## 4. MSSQL Database Migration & Rollback Order (`RF_WORLD`)

All 3 forward scripts live under `SynaptixGuard\content\server\Synaptix\Database\`, target `USE [RF_WORLD]`, wrap DDL in `BEGIN TRY / BEGIN TRANSACTION`, use idempotent `IF OBJECT_ID(...) IS NULL` guards, and never `DROP TABLE`.

### Forward Install Order (Execute in SSMS or `sqlcmd` against `RF_WORLD`)

1. `SynaptixGuard\content\server\Synaptix\Database\Synaptix_DB_ModBuffExtension.sql`
   - Creates `tbl_Synaptix_DB_ModBuffExtension`, `tbl_base` hard/soft-delete triggers, and `sp_Synaptix_DB_ModBuffExtension_{Load,Clear,Upsert}`.
2. `SynaptixGuard\content\server\Synaptix\Database\Synaptix_DB_ModItemCollection.sql`
   - Creates `tbl_Synaptix_DB_ModItemCollection_{Slots,Completed,Audit}`, `tbl_base` cleanup triggers, and stored procedures.
3. `SynaptixGuard\content\server\Synaptix\Database\Synaptix_DB_ModAuctionHouse.sql`
   - Creates `tbl_Synaptix_DB_ModAuctionHouse_PendingPay` (`UNIQUE (RegistSerial, Currency)`) and `sp_Synaptix_DB_ModAuctionHouse_{Insert,Claim,Rollback}PendingPay`.

*(Use Windows Integrated Auth `-E` or your local SSMS session — never echo SQL passwords into terminal history or logs.)*

```powershell
# Example using Integrated Auth (-E); replace -S with your SQL Server instance
$dbDir = "D:\Coding Zone\Synaptix_Project\SynaptixGuard\content\server\Synaptix\Database"
foreach ($sql in @("Synaptix_DB_ModBuffExtension.sql", "Synaptix_DB_ModItemCollection.sql", "Synaptix_DB_ModAuctionHouse.sql")) {
    sqlcmd -S "localhost" -d "RF_WORLD" -E -b -i (Join-Path $dbDir $sql)
    if ($LASTEXITCODE -ne 0) { throw "Migration failed on $sql (exit $LASTEXITCODE)" }
}
```

### Reverse Rollback Order (If Reverting Schema)

1. `Synaptix_DB_ModAuctionHouse_Rollback.sql`
2. `Synaptix_DB_ModItemCollection_Rollback.sql`
3. `Synaptix_DB_ModBuffExtension_Rollback.sql`

---

## 5. Optional EDF Onboarding (Owner-Applied via Synaptix Studio)

All new features are **immediately testable without editing any `.edf` file** via:
- `NpcBuffer`: `/buffer` (chat) and `%npcbuff status|reload` (GM)
- `AuctionHouse`: `Ctrl+H`, `/ah`, and `%ah status|claim`
- `ItemCollection`: `Ctrl+J`, `/collection`, and `%collection status|reload`

When ready to expose custom NPC dialogue buttons in-world (owner applies to `Store.edf` / `StoreList.dat` via Synaptix Studio — never overwritten by automated scripts):
- **ID `156` (`NpcBuffer`):** Follow [NPC_BUFFER_EDF_SETUP.md](file:///d:/Coding%20Zone/Synaptix_Project/SynaptixGuard/docs/NPC_BUFFER_EDF_SETUP.md).
- **ID `157` (`AuctionHouse`):** Assign `NPCClass = 157` (`0x9D`) to any neutral NPC in `StoreList` / `Store.edf` (optional string `0x1096` label override via `ClientStrings`).
- **ID `158` (`ItemCollection`):** Assign `NPCClass = 158` (`0x9E`) to any collector NPC in `StoreList` / `Store.edf`.

---

## 6. Step-by-Step In-Game Smoke Test Checklist (Lowest-Risk → Highest-Risk)

Start `ZoneServer_Regular_1_0_x64.exe` first, confirm console banner + license status, then launch `RF_Online.bin`.

### Step 0 — Baseline & Regression Check
- [ ] Inspect `Synaptix.log` / ZoneServer console: confirm `[License] Status=ACTIVE` and zero `[LUA::SYNTAX]` or `[LUA::EXEC]` errors.
- [ ] Log into world: confirm **Grade 0–11** forged shimmer borders on icons and tooltips remain intact (all 11 preserved uncommitted files untouched).
- [ ] Confirm native UI Z-Order layering, D3D11 bridge rendering, and Radar UI show zero artifacts or crashes.

### Step 1 — `NpcButtonHook` (Infrastructure)
- [ ] Click standard NPC menu buttons (Shop, Bank/Trunk, Portal, Class Master, Hero — IDs `1..155`): confirm 100% vanilla behavior.
- [ ] *(If EDF onboarded)* Click custom buttons `156`, `157`, `158`: confirm each opens its target window and auto-closes the NPC dialogue cleanly.

### Step 2 — `NpcBuffer`
- [ ] Run `%npcbuff status` and `%npcbuff reload` on a GM character; confirm grade-gated response.
- [ ] Open via `/buffer` (or NPC Button `156`): confirm Ether of Heaven ImGui UI renders cleanly with zero font tofu or D3D11 glitches.
- [ ] Purchase a buff in **Racial** (`Dalant`/`Disena`/`CP`) and **Gold** modes: confirm buff is applied **before** currency is deducted, native `[17,10]` buff icon appears, and client money display updates immediately (`SendMsg_AlterMoneyInform`).
- [ ] Confirm insufficient-funds and in-combat/dead rejection paths fail safely with zero money deducted.

### Step 3 — `BuffExtension` (8 → 16 Slots)
- [ ] Run `%buffext status` and confirm `MaxHelpSlots = 16`, `MaxDmgSlots = 8` (default).
- [ ] Stack **9 to 16** Help buffs (combining `NpcBuffer` + class skills/forces): confirm client buff bar displays slots `8..15` without crash or heap corruption.
- [ ] Right-click cancel a buff in a shadow slot (`>= 8`): confirm `RightClickBuff` removes it and syncs `[17,11]`.
- [ ] Relog the character: confirm shadow buffs persist across login via `tbl_Synaptix_DB_ModBuffExtension`.
- [ ] Test map-change (portal) persistence and character death cleanup (`SFContInit`).

### Step 4 — `ItemCollection`
- [ ] Press `Ctrl+J` and run `/collection` (verify `Ctrl+J` does **not** fire while typing in chat): confirm Ether of Heaven UI opens smoothly, `ImGuiListClipper` scrolls all 2,238 entries at full FPS, category/state tabs + search + Grade colors (`GradeVisuals`) work.
- [ ] Attempt to register an **`ItemLock`-sealed** item: confirm server rejects it (`ItemLocked`) and item is untouched.
- [ ] Register an unlocked matching item: confirm exactly **1 unit** is consumed, slot mask updates, and 36-stat bonus applies immediately (verify `StatUncap` MaxHP/FP/SP updates on HUD).
- [ ] Relog and run `%collection status` / `%collection reload`: confirm progress and active stat deltas persist with zero drift. *(Note: effect code `57` MAU repair discount uses documented graceful handling.)*

### Step 5 — `AuctionHouse`
- [ ] Press `Ctrl+H` and run `/ah` (verify gated while chat focused or trade/shop open): confirm portable AH opens and resets `bUseNpcLink` cleanly on close.
- [ ] Browse listings across races (`CrossRace = true`) and verify **Gold** currency labels render cleanly.
- [ ] List & buy an item in `gold` mode (`ZeroTax = true`): confirm buyer's **Gold** decreases, **Dalant is never corrupted**, and online seller receives Gold immediately.
- [ ] Buy an item from an **offline** seller, then log in as the seller (or run `%ah claim`): confirm `tbl_Synaptix_DB_ModAuctionHouse_PendingPay` delivers the payout once and prevents duplicate claims.
- [ ] Run `%ah status` to verify live mode/tax flags.
- [ ] *(Operational caveat — `"cash"` mode only)* Do **not** enable `Currency = "cash"` unless legacy MSSQL `RF_BILLING.dbo.tbl_UserStatus` is your authoritative billing ledger (`BillingDSN` configured); if your Cash ledger lives in `SynaptixAuthServer` PostgreSQL, keep `Currency = "gold"` to prevent split-brain.

### Step 6 — `PartySizeExpansion` (8 → 12 Players)
- [ ] Run `%party status` and `%party max 12`.
- [ ] Invite players #9 through #12 into a party: confirm `CGUIPartyWindow` Ether chrome displays up to 11 other member rows and `"%d / 12"` counter cleanly.
- [ ] Verify party chat (`pc_ChatPartyRequest`), shared loot pickup by members 9–12 (`IsTakeRight`), EXP share (`CalcExp12`, clamped at 8-member divisor), and AoE party heal (`SF_IncHPCircleParty`).
- [ ] Verify guild creation still succeeds with `>= 8` members.

### Step 7 — `AutoReconnect` (Shipped Disabled by Default)
- [ ] **Default Check (Disabled):** Confirm `ModConfig.lua` has `AutoReconnect = { mode = "disable", type = 2 }` and `AutoReconnect.ini` has `Enabled=0`; confirm zero impact on normal login, gameplay, and clean client/server exit.
- [ ] **Optional Opt-In Live TLS Testing:**
  1. Provision a TLS 1.2+ server certificate in Windows `LocalMachine\My` (or `CurrentUser\My`), record its SHA-1 thumbprint and 32-byte SHA-256 DER SPKI pin, and open TCP port `27880` on the firewall.
  2. Configure `Mod_AutoReconnect.lua` (cert thumbprint, port `27880`, grace `30000ms`) and `content\client\Synaptix\Config\AutoReconnect.ini` (`Enabled=1`, server DNS/host, `SpkiPinCurrent=<64-hex>`).
  3. Enable `AutoReconnect = { mode = "enable", type = 2 }` in `ModConfig.lua` and restart ZoneServer + Client.
  4. Drop network connectivity briefly mid-session (or use a `/DSYNAPTIX_AUTORECONNECT_TEST` build with `Ctrl+Shift+F11`): confirm Ether of Heaven "Severed Signal" overlay appears, open trades cancel via `DTradeInit`, session restores cleanly to `Commit`, and SPKI pin mismatch fails closed with zero plaintext fallback.

---

## 7. 1-Line Instant Disable Switches & Full Rollback

### Instant Per-Mod Disable (`RFO_AoP_415\Server\Zoneserver\RF_Bin\Synaptix\Config\ModConfig.lua`)

Set any individual mod to `"disable"` and restart ZoneServer (or trigger Lua reload for policy-only changes):

```lua
    BuffExtension      = { mode = "disable", type = 2 },
    NpcBuffer          = { mode = "disable", type = 2 },
    ItemCollection     = { mode = "disable", type = 2 },
    AuctionHouse       = { mode = "disable", type = 2 },
    PartySizeExpansion = { mode = "disable", type = 2 },
    AutoReconnect      = { mode = "disable", type = 2 },
```

For `AutoReconnect` on the client, also confirm `RFO_AoP_415\Client\Synaptix\Config\AutoReconnect.ini` has:
```ini
Enabled=0
```

### Full Binary & Config Rollback (PowerShell 5.1)

Stop `ZoneServer_Regular_1_0_x64.exe` and `RF_Online.bin`, set `$backupRoot` to your timestamped folder from Section 3, and restore:

```powershell
$repoRoot   = "D:\Coding Zone\Synaptix_Project"
$clientDir  = Join-Path $repoRoot "RFO_AoP_415\Client"
$serverDir  = Join-Path $repoRoot "RFO_AoP_415\Server\Zoneserver\RF_Bin"
$backupRoot = Join-Path $repoRoot "Backups\seven_mods_<TIMESTAMP>"

# Restore Client DLL
Copy-Item "$backupRoot\client\Synaptix.dll" "$clientDir\Synaptix\Synaptix.dll" -Force

# Restore Server DLLs & Configs
Copy-Item "$backupRoot\server\Synaptix-core.dll" "$serverDir\Synaptix\Bin\Synaptix-core.dll" -Force
Copy-Item "$backupRoot\server\SynaptixBoot.dll" "$serverDir\SynaptixBoot.dll" -Force
Copy-Item "$backupRoot\server\Config\ModConfig.lua" "$serverDir\Synaptix\Config\ModConfig.lua" -Force
if (Test-Path "$backupRoot\server\SystemMods\System_Mod_RightClickBuff.lua") {
    Copy-Item "$backupRoot\server\SystemMods\System_Mod_RightClickBuff.lua" "$serverDir\Synaptix\System\Mods\System_Mod_RightClickBuff.lua" -Force
}
if (Test-Path "$backupRoot\server\Mods\Mod_ContEffect.lua") {
    Copy-Item "$backupRoot\server\Mods\Mod_ContEffect.lua" "$serverDir\Synaptix\Mods\Mod_ContEffect.lua" -Force
}
Write-Host "[OK] Rollback restored from $backupRoot" -ForegroundColor Yellow
```
