# R-NET-02 — SynaptixGuard: custom protocol, server mods, 500-bot test, Layer-1 renderer (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Read-only survey of the sibling project
> `D:\Coding Zone\Synaptix_Project\SynaptixGuard\` (`G\` below). Every item is **reported by code review**;
> re-check the cited file before relying on it. Never modify `G\`.
> Addresses marked *client* are in the **32-bit** `RF_Online.bin`; *server* are in the **x64** ZoneServer.

## 1. Two channels
1. **Control plane — separate TCP connection, port 10005** (`G\docs\protocol.md`, `G\src\client\net\ControlPlaneClient.cpp:19-20`).
   Header (`G\src\shared\protocol\Protocol.h:8-16`, packed): `u16 magic = 0x5359`, `u16 opcode`,
   `u32 length` (body only) = 8 bytes. Handshake `AuthRequest(100)` -> `AuthSuccess(101)`;
   request opcodes are even, reply = request + 1. Opcodes (`Opcodes.h`): Heartbeat 200, Credits 300,
   Strings 400, MapCount 500, AnimusRank 600, ClientConfig 700, HideLootName 800, DiscordRpc 900,
   CameraConfig 1000, MaxStackConfig 1100, UIConfig 1200. The client side fails open: it is optional for
   login and only delivers mod configuration.
2. **In-band additions on the game connection**, using the normal `[type, subtype]` frames.

## 2. Packet registry (custom or changed)

| Mod | Message | Dir | Size | Layout |
| :--- | :--- | :--- | ---: | :--- |
| RightClickBuff | `[17,110]` effect cancel | C->S | 8 | `u8 contType, u8 reserved, u16 effectCode, u32 rawCode` |
| ItemLock | `[85,17]` sub 1/2/3/6 action | C->S | 7 | `u8 subOpcode, u8 storageType, u8 slotIndex, u32 itemSerial` |
| ItemLock | `[85,17]` sub 4 state | S->C | 3 + 11n | `u8 sub, u16 count` + `{u8 storage, u8 slot, u8 state, u32 remainingSec, u32 itemSerial}` |
| ItemLock | `[85,17]` sub 5 error | S->C | 5 | `u8 sub, u32 stringId` |
| MountSystem | `[250,16]` state | S->C | 29 | `u32 charSerial, u16 zoneIndex, u8 equipped, u8 tableCode, u16 itemIndex, u16 itemSerial, u64 durability, u32 upgrade, u8 cashMethod, u32 itemTime` |
| UIConfig | opcodes 1200/1201 | control plane | 4 / 12 + 36n + strings | `UIConfigProtocol.h` |
| **StatUncap** | `[11,2]` 16 B, `[11,3]` 12 B, `[11,12]`, `[11,14]`, `[11,133]`, `[17,13]`, `[17,14]` 4 B each | S->C | — | fields widened from u16 to **u32** (`StatUncapProtocol.h:13-57`) |
| **StatUncap** | attack results `[5,7]` hdr 11 B, `[5,8]` 19 B, `[5,9]` 15 B, `[5,25]` 10 B; damage-list element 14 B (native 10 B) | S->C | — | u32 serials and damage (`StatUncapProtocol.h:64-124`) |

**Consequence:** with StatUncap active the server rewrites *standard* HP/FP/SP and attack-result packets.
The client must parse the layout the live server sends, which is not the stock layout in the generated
protocol header. Confirm on the live server which mods are enabled before trusting either layout.

Mods without custom packets but with visible effects: MaxStackSize (stacks up to 255; value delivered by
control-plane reply 1101), MoneyLimit (Dalant up to 2,000,000,000), ItemLock (injects standard error
results for drop/sell/trade/upgrade), ClassEvolution, UpgradeRateAndProtection, MasterSkillForce, AutoLoot,
ContEffect.

## 3. WarSimulationBots — the 500-bot test procedure
Source: `G\src\server\mods\WarSimulationBots.cpp`; config `RFO_AoP_415\Server\Zoneserver\RF_Bin\Synaptix\Mods\Mod_WarSimulationBots.lua`.

- Commands are chat cheat commands starting with `%bot`; required GM grade `m_byUserDgr >= 2`.
- `%bot spawn <0|1|2|all> <1..2532> [warrior|tank|ranger|mage|launcher] [scatter_m]` (0 Bellato, 1 Cora, 2 Accretia).
- `%bot action start|stop` · `%bot visibility all|caster` · `%bot move x y z` · `%bot gather` ·
  `%bot radius <m>` · `%bot clear [all|0|1|2]` · `%bot status`.
- **Default visibility is caster-only**: only the GM who spawned the bots receives their packets. To observe
  from another client run `%bot visibility all`.
- Config defaults: MovementUpdateHz 5, MoveSpeed 5.5 m/s, CombatIntervalMs 1400, InfiniteHp true,
  AutoResurrect 10 s, keepalive 4000 ms, per-observer byte budget 4096 per tick.
- What an observer receives (all standard packets): appear `[3,36]` (35 B) · destroy `[3,22]` (7 B) ·
  die `[3,23]` (6 B) · move `[4,21]` (41 B, 5 Hz) · stop `[4,20]` (10 B) · keepalive `[4,10]` (8 B, about
  every 4 s per bot) · combat `[5,7]` / `[5,8]` / `[5,9]` + one damage-list element every 1400 ms per bot ·
  on the client's `[3,30]` shape request the server answers `[3,31]` (62 B) or `[3,32]` (36 B).
- Bot identity: `wIndex = 0x7000 + slot`, `dwSerial = 0x7F000000 | (generation << 12) | slot`; names
  `[Synaptix]Bel/Cor/Acc<N>`.
- Smoke ladder: `%bot spawn all 500` -> `%bot visibility all` -> `%bot action start` -> `%bot status` -> `%bot clear all`.

## 4. Verified client addresses worth knowing (32-bit `RF_Online.bin`)

| Name | Address | Source |
| :--- | :--- | :--- |
| Game state (6 in game, 9 lobby, 16/17 char create) | `0x00FEF950` | `G\src\client\addresses\Global.h:14` |
| GUI manager pointer | `0x027BB9AC` | `Global.h:10` |
| Local player | `0x027BB9A0` | `Logic.h:29` |
| `CNetworkMgr` instance | `0x027BB994` | `mods\ItemLock.cpp:1463` |
| Send message `sub_553C40` | `0x00553C40` | `ItemLock.cpp:33-35` |
| Receive dispatch (type <= 100) `sub_553FA0` | `0x00553FA0` | `ItemLock.cpp:50-52` |
| GetString (NDLanguage) | `0x005DE430` | `Global.h:18` |
| Character data manager (Item.edf tables) | `0x027BB9D0` | `Logic.h:129` |
| Lobby object and vtables, window vtables | see `addresses\Recreate*.h`, `Window.h` | layout reference for the UI |

Server (x64) facts in `G\src\server\addresses\RVA.h`: player array, `CGameObject` offsets, `LoadSendMsg_Raw`,
`ClientLineAnalysis` (the C->S dispatcher), `m_byUserDgr` at +0x754.

Performance findings in `G\src\client\nativefix\WarRenderOptimizer.cpp` (which original functions cost
the frame): actor draw `sub_514E30`, deferred lists `sub_918DB0/918E40`, nameplates `sub_515200/5156C0`,
bones `sub_905650` / `sub_90BF70`, per-submesh materials `sub_90F560…9122A0`; effective mitigations there:
SSE2 matrix copies, an O(1) actor hash replacing the linear scan in `sub_512FC0`, glow/nameplate/light caps.

`G\src\client\mods\Recreate*.cpp` are ImGui re-implementations of the lobby, character select/create, HUD
gauges and window chrome that read the native structures — layout and behaviour reference for `GM-6`.

## 5. Layer-1 renderer evaluation (`G\src\shared\renderer\`, 13 files)

| File | Lines | Role |
| :--- | ---: | :--- |
| `D3D11Types.h` | 580 | POD types: pixel formats, vertex layout, state descs, init params, counters |
| `D3D11Formats.{h,cpp}` | 40 / 305 | pixel format -> DXGI, block-compression math, unpack legacy formats to BGRA8 |
| `D3D11Resources.{h,cpp}` | 249 / 913 | `GpuBuffer`, `GpuTexture`, `GpuSurface`, shaders, queries, input-layout builder |
| `D3D11StateCache.{h,cpp}` | 51 / 440 | hashed raster/depth/blend/sampler state objects + last-bound dedup |
| `D3D11FixedFunction.{h,cpp}` | 271 / 1633 | D3D9 fixed-function -> generated HLSL, constant-buffer pools |
| `D3D11Renderer.{h,cpp}` | 413 / 3147 | device/swap-chain owner, D3D9-style `Draw*Primitive*` API, device-loss simulation |
| `D3D11Core.{h,cpp}` | 244 / 751 | separate minimal quad renderer used by the prototype tests (owns its own device) |

- Isolation verified: includes are `"renderer/…"` plus D3D11/DXGI/d3dcompiler/WRL only; no `d3d9.h`, no `../`.
- Include closure of the generic subset: `Types` <- `Formats` <- `Resources`; `StateCache` needs `Types` only.
- Language standard C++17, namespace `Synaptix::Renderer`, Allman braces, 120 columns.

Capability matrix for this client's needs:

| Need | Status |
| :--- | :--- |
| Custom HLSL shaders | supported (constants passed as float register arrays) |
| Hardware instancing | **absent** (no `DrawIndexedInstanced`, no per-instance element rate) |
| Structured buffers / bone palettes | partial (constant buffers only) |
| Dynamic buffers with DISCARD / NO_OVERWRITE, ring allocators | supported |
| Off-screen render and depth targets (render scale) | supported |
| Legacy and BC texture formats | supported |
| Mip generation, MSAA | absent |
| Flip-model swap chain, tearing, resize, device-removed, info-queue pump | supported |

Decision taken in the audit (ADR-T01-002): vendor `Types`, `Formats`, `Resources`, `StateCache` unmodified;
write the device and draw layers for this client, using `D3D11Renderer.cpp` as the reference for the
swap-chain ladder (`:231-297`), device loss (`:3036-3046`), scratch ring buffers (`:1195-1256`) and
constant-buffer offsetting.
