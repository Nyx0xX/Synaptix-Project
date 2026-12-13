# Social Systems, Race Specials & Chip War Endgame Spec (GM-8)

## 1. Wire Protocol (`src/net/`)
Verified against `RF_Online_415.bin.c` (`CNetMsgProcessor_Party`, `CNetMsgProcessor_Guild`, `CNetMsgProcessor_Vote`, `CNetMsgProcessor_Unit`, `CNetMsgProcessor_Summon`, `CNetMsgProcessor_Siege`, `CNetMsgProcessor_Resource`, `CNetMsgProcessor_HSKQuest`, `CNetMsgProcessor_Nuclear`):
- **Social (`NET-P07`)**:
  - Party (`kTypeParty = 16`): `[16, 1]` invite (`2 B`), `[16, 9]` leave (`0 B`), `[16, 19..27]` `PartyMemberUpdateZocl` (`17 B`: `serial`, `hp/fp/sp * 10000`, `lv`, `map`, `x/z`).
  - Guild (`kTypeGuild = 27`): `[27, 1]` establish (`17 B`), `[27, 25]` emblem (`5 B`).
  - Patriarch Vote (`kTypeVote = 26`): `[26, 5]` cast vote (`5 B`).
- **Race Specials & Chip War (`NET-P08`)**:
  - Bellato MAU (`kTypeUnit = 23`): `[23, 1]` mount (`5 B`), `[23, 3]` dismount (`5 B`).
  - Cora Animus (`kTypeAnimus = 22`): `[22, 1]` summon (`8 B`), `[22, 3]` recall (`0 B`), `[22, 7]` target (`7 B`).
  - Accretia Siege (`kTypeSiege = 28`): `[28, 1]` enter (`2 B`), `[28, 4]` exit (`1 B`).
  - Guard Tower (`[13, 26]`, `8 B`), Mining (`kTypeResource = 14`, `[14, 1]` `4 B`), Chip War (`kTypeHolySys = 25`, `[25, 1]` `7 B` `HolyChipHpZocl`), and Nuclear (`kTypeNuclear = 60`, `[60, 2]` `12 B`).

## 2. World Endgame State Machine (`src/world/EndgameSystems.{h,cpp}`)
- **Social**: `kMaxPartyMembers = 8` with leader auto-promotion, Guild + GvG + emblem, Patriarch tax/vote, Friends (`max 50`), and Mail inbox.
- **Race Specials**: Bellato MAU (`4` hangar slots, mount/dismount, ammo, durability/fuel repair), Cora Animus (`Paimon`/`Hecate`/`Inanna`/`Isis`, `Follow`/`Attack`/`Hold` AI stances), Accretia Siege Kit (deploy/pack + transition timer), Guard Tower cap (`6`), and Crag Mine ore extraction + battery drain.
- **Chip War & HSK**: 3-race Control Chip HP (`0..100%`), `Peace`/`WarActive`/`MiningPeriod` transitions, HSK active state, and per-race Nuclear Missile alert.

## 3. UI Integration (`src/ui/UiSystem.{h,cpp}`)
- `UI-12` & `UI-13`: Top-center 3-race Chip War HUD + HSK timer and left-side Party roster rendered in the single-pass `UiQuadInstance` buffer (**`81.55 FPS`** at 507 live entities, `0.087 ms` UI build, `0` D3D11 debug errors/warnings).
