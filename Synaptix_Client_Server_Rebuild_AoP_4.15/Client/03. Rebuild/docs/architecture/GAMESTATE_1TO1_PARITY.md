# Game State & Boot 1:1 Parity Audit (`WinMain`, `InitApp`, `CGameProgress`)

> **Scope:** `Client\00. OriginalSource (IDA)\RF_Online_415.bin.c` vs `Client\03. Rebuild\src\app\` & `src\core\`.
> **Status:** Audited against IDA decompile; non-breaking parity helpers added to `AppStateMachine.{h,cpp}` and `EngineConfig.{h,cpp}`.

---

## 1. Native Boot & Shutdown Lifecycle (`WinMain` `0x00761A20`, `InitApp` `0x00762F70`)

| Phase | Native IDA (`RF_Online_415.bin.c`) | Rebuild (`03. Rebuild\src\app\` & `src\core\`) | Gap / Disposition |
| :--- | :--- | :--- | :--- |
| **Entry Point** | `WinMain` (`0x00761A20`, `.c:560962`) | `wWinMain` (`Main.cpp:22`) -> `ParseCommandLine` -> `ClientApp::Run` | **MODERNIZE**: CLI flags (`--play`, `--net-probe`, `start`/`/start`, `--self-test`) replace WinMain-only launch. |
| **Nation / Language** | `sub_763F80` (`0x00763F80`, `.c:562116`) reads `R3Engine.ini` `[Setup] Language` -> `sub_764060` (`0x00764060`, `.c:562142`: `Korea=0` .. `Thailand=10`). `sub_761400` (`0x00761400`, `.c:560828`) maps to `DataTable/<lang>`, CRT `setlocale`, font, charset, and loads `NDLanguage.edf` (`sub_5DDF70`). | `core::ReadEngineConfig` (`EngineConfig.cpp:24`) reads `[Setup] Language`; **added** `core::ResolveLanguagePack` (`EngineConfig.cpp:60`) with exact 11-entry native table (`Korea..Thailand`). | **PORTED (helpers)**: `ClientApp` currently logs `config.language`; `LocaleTexts` (`NDLanguage.edf`) is loaded via `data::ParseLocaleTexts` (`0x005DF1A0`). |
| **Launcher Handoff (`DefaultSet.tmp`)** | `sub_7DBAD0` (`0x007DBAD0`, `.c:617180`) reads 93-byte (`0x5D`) XOR-obfuscated `.\System\DefaultSet.tmp`, verifies `nationCode == m_wNationCode`, populates IP/port, account ID/serial, master key, world ID, premium, adult, personal flag. | `net::LoadDefaultSetFile` (`src/net/DefaultSet.cpp`) + `ClientApp.cpp:2409` auto-discovers `System/DefaultSet.tmp` in `launcherMode` (`start`/`/start`). | **PARITY**: `DefaultSet.tmp` binary layout and XOR keys match 1:1. |
| **R3Engine.ini** | Read at boot (`sub_763F80`) and written on `CGP_MainGame::Release` (`sub_53B090`, `.c:307828-307860`: `[Sound] MusicVol/SoundVol/AmbVol`, `[RenderState] Gamma/BBoShasi/DynamicLight/ShadowDetail`). | `core::ReadEngineConfig` (`EngineConfig.cpp:24`) parses `[Setup]`, `[RenderState]` (including `BBoShasi` added), `[Sound]`. | **GAP (minor)**: `03. Rebuild` reads `R3Engine.ini` at startup (`ClientApp.cpp:2416`) but does not write back runtime slider changes to `R3Engine.ini` on exit. |
| **Network & Anti-Cheat** | `FG_CB.ini` `[SETTING] USEFG`, `CreateNetworkMgr` (`sub_762730`), `ConnectToServer` (`sub_7627E0`), optional Cerberus (`sub_86D7A0`). | `LoginClient` + `ZoneSession` in `InteractivePlaySession.cpp` / `ClientApp.cpp`. HackShield/Cerberus intentionally `SKIP_LEGACY` (KC-04). | **INTENTIONAL DIVERGENCE** (`SKIP_LEGACY` for HackShield/Cerberus). |
| **Engine / Audio / App Init** | `InitR3Engine` (`sub_8D5FD0`), `WaveList.spt` (`sub_8A7090`), `BGMList.spt` (`sub_8A6910`), D3D8 device (`sub_8D64D0`), `CMainApp::InitApp` (`0x00762F70`, `.c:561602`: `CoInitialize`, EDF tables `sub_5BCBB0..sub_5BFCD0`, `RF_AVI.dat`, DirectInput `sub_7637B0`, `SetGameProgress(0)`). | `ClientApp::Run` / `RunInteractivePlaySession` initializes `JobSystem`, `Profiler`, `Window`, D3D11 `RenderDevice`, audio lists, EDF tables. | **MODERNIZE**: D3D11 replaces D3D8; no `CoInitialize` / DirectInput needed (Win32 `Window` events). |
| **Main Loop** | `WinMain` `while (Msg.message != WM_QUIT)` (`.c:561143`): network pump (`sub_8928A0`), `PeekMessageA`, idle -> `CMainApp::FrameMove` (`0x00762A00`, `.c:561413`) -> `R3Engine::Flip` (`sub_8D6460`) -> audio (`sub_8AD0B0`). | `RunInteractivePlaySession` / `ClientApp::Run` pumps `Window::PollEvents`, `FrameLimiter`, `AppStateMachine`, `ZoneSession::Tick`, D3D11 render, `Present`. | **PARITY** (loop structure). |
| **Shutdown** | `CMainApp::ReleaseApp` (`0x00763530`, `.c:561775`): releases & deletes active `CGameProgress`, releases DirectInput, audio, tables, `CoUninitialize()`. | RAII destruction in reverse dependency order inside `ClientApp::Run` + `AppStateMachine::Transition(AppState::Shutdown)`. | **MODERNIZE** (RAII). |

---

## 2. `CGameProgress` Lifecycle & State Transitions (`sub_7632F0`)

Native `CGameProgress` (`0x0052CDE0`, `.c:301350`) uses 4 virtual lifecycle slots driven by `CMainApp::FrameMove` (`0x00762A00`, `.c:561413`), `CGameProgress::MainLoop` (`0x0052CF00`, `.c:301401`), and `CMainApp::SetGameProgress` (`0x007632F0`, `.c:561702`):

1. `vtable+8` (slot 2): `Init()` — called once when `!IsInitialized()` (`this[3] == 0`).
2. `vtable+36` (slot 9): `FrameMove()` — called every tick by `MainLoop`; sets `this[1] = 1` (`m_bExit`) and `this[5]` (`m_byNextProgress` via `sub_533520`) to request a state switch.
3. `vtable+28` / `+32` (slots 7–8): `Render()` / `PostRender()` — skipped on the tick `this[1]` becomes `1`.
4. `vtable+12` (slot 3): `Release()` — called by `sub_7632F0` before `delete` when switching to the next `CGameProgress`.

| Native State | Constructor / Size | `Init` | `FrameMove` | `Render` | `Release` | Next States |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`GP0_TITLE`** (`0`) | `CGP_Title` `0x00548CF0` (`0x2C` B, `.c:315198`) | `0x00548E70` (`CcrLogo.dat` -> `ccrinc.avi`) | `0x00549130` (AVI playback, ESC fade, `PlayedNum`/`Play%d`) | `0x00549430` | `0x00549030` | `1` (`GP1_LOGIN`, set in ctor `.c:315208`) |
| **`GP1_LOGIN`** (`1`) | `CGP_LogIn` `0x0052F6D0` (`0x37C` B, `.c:302489`) | `0x0052F990` | `0x0052FB00` (Login, ServerSelect, CharSelect/Create) | `0x0052FE90` (3-char lobby) | `0x0052FA60` | `2` (`GP2_TUTORIAL`) if `!sub_41ED30`, else `3` (`GP3_MAINGAME`) (`.c:304279-304294`) |
| **`GP2_TUTORIAL`** (`2`) | `CGP_Tutorial` `0x00549680` (`0x244C4` B, `.c:315527`) | `0x00549880` | `0x00549D30` / `0x0054AA70` | (inherits `CGP_MainGame`) | `0x00549C90` | `3` (`GP3_MAINGAME`, `.c:316175`) |
| **`GP3_MAINGAME`** (`3`) | `CGP_MainGame` `0x00537120` (`0x24478` B, `.c:306280`) | `0x00537FD0` | `sub_53A790` / `sub_53A280` | `sub_53AB20` | `0x0053B090` | `1` (`GP1_LOGIN` on logout/server-select, `.c:309274`) |

---

## 3. `GP2_TUTORIAL` Skip Flag (`sub_41ED30`) & `AppStateMachine` Gaps

- **Native `sub_41ED30` (`0x0041ED30`, `.c:148307`)**: `return this[4670];` on `CAvatar` (`dword_27BB9A0`).
  - Checked in **two** places:
    1. `CGP_LogIn` (`.c:304279`): if `!sub_41ED30(...)`, sets next progress to `2` (`GP2_TUTORIAL`) instead of sending world-enter packet (`sub_553350(..., 2, 0)`).
    2. `CMainApp::SetGameProgress` (`0x007632F0`, `.c:561721`): `if (a2 == 2 && sub_41ED30((_DWORD *)dword_27BB9A0)) a2 = 3;`
- **Rebuild `AppStateMachine` (`src/app/AppStateMachine.{h,cpp}`)**:
  - `AppState` models `{Boot, Title, Login, Lobby, World, Shutdown}` (splitting `GP1_LOGIN` into `Login` + `Lobby`).
  - **Gap**: `AppState` had no `NativeGameProgress` (`0..3`) mapping and no `sub_41ED30` tutorial-skip resolution. `InteractivePlaySession.cpp:491-492` also transitions `Boot -> Title -> Login` immediately without a `GP0_TITLE` AVI/logo phase, and skips `GP2_TUTORIAL` (`directEnterWorld = true`).
  - **Implemented (non-breaking)**: Added `NativeGameProgress` (`Title=0, Login=1, Tutorial=2, MainGame=3`), `ResolveWorldEntryProgress(bool skipTutorialFlag)`, and `ToNativeGameProgress(AppState, bool skipTutorialFlag)` in `AppStateMachine.{h,cpp}` while keeping `CanTransition(AppState, AppState)` intact for `AppStateMachineTests`.
