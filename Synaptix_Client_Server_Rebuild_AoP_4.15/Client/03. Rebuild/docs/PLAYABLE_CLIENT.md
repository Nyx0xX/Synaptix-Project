# PLAYABLE_CLIENT.md — Interactive Playable Client Guide (Phase 2)

> **Status:** **🟢 VERIFIED** (2026-11-24) · **Entry:** `SynaptixClient.exe --play` or `SynaptixClient.exe start`

---

## 1. Launch Modes
- **Launcher Drop-In (`RF_Online.bin` replacement):**
  ```powershell
  SynaptixClient.exe start --assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client"
  ```
  Automatically enforces single-instance mutex (`Local\SynaptixClient_SingleInstance`), installs `CrashHandler` (`MiniDumpWriteDump`), loads `R3Engine.ini` + `System\DefaultSet.tmp`, and enters interactive playable mode.
- **Direct Interactive Mode:**
  ```powershell
  SynaptixClient.exe --play --assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client" --probe-host 127.0.0.1 --probe-port 10001
  ```
- **Automated Playable Smoke (`--auto-play`):**
  ```powershell
  SynaptixClient.exe --play --auto-play --probe-host 127.0.0.1 --probe-port 10001 --probe-user "<user>" --probe-pass "<pass>" --probe-slot 0 --probe-uncap --frames 180 --vsync 0 --assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client"
  ```

---

## 2. Interactive Controls

| Screen / Context | Input | Action |
| :--- | :--- | :--- |
| **Login** | `Tab` / `Enter` / Text | Switch Username/Password field, submit `[21, 3]` login |
| **Server Select** | `Up`/`Down` / `1..9` / `Enter` | Choose World & send `[21, 7]` (`LoginClient::SelectWorld`) |
| **Character Select** | `1..3` / `Up`/`Down` / `Enter` / `N` / `Del` | Select slot & enter world, open Char Create (`N`), or delete (`Del`) |
| **Character Create** | Text / `Tab` / `Enter` / `Esc` | Type name, cycle race (`0..4`), send `[1, 10]` create, or return |
| **In-World Movement** | `W`/`A`/`S`/`D`, `Arrows`, Left-Click ground | Camera-relative WASD + `BspCollision` slide move + `[4, 1]`/`[4, 7]` net sync |
| **Camera** | Right-Mouse Drag, Mouse Wheel | Smooth 3D orbit (`yaw`/`pitch`) & zoom (`45..cameraMaxDistance`) |
| **Combat & Targeting** | Left-Click entity / `Tab` / `F1..F10` / `Space` / `Esc` | 3D Ray pick, Tab cone target cycle, hotbar/gen-attack, clear target |
| **Chat & Panels** | `Enter`, `%cheat`, `I`, `Q`, `P`, `C`, `M`, `H`, `F11` | Toggle live chat draft, send map chat or `%` GM cheat, toggle HUD panels, Borderless |

---

## 3. Verification Summary (2026-11-24)
- **Unit Tests:** `229/229` passed (`failed=0, skipped=0`) in both `Release_x64` and `Debug_x64` (including `PlayableClientTests.cpp`).
- **Live Login Screen (`--play --frames 30 --d3d-debug`):** `playable_login.png` — `0` D3D11 errors/warnings, `liveObjectsAtExit=0`, `passed=true`.
- **Live Playable In-World (`--play --auto-play --d3d-debug`, `180` world frames @ 1920x1080):** `playable_ingame.png` — logged into `Synaptix[C]` on `mapIndex=38`, sent live `[4, 1]` movement (`moveErrors=0`), rendered BSP map + 3D character + batched HUD + chat, `0` D3D11 errors/warnings, `liveObjectsAtExit=0`, `passed=true`.
