# R-WORLD-01 — Collision, movement and server validation (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Input for `GM-3`. Reported by read-only review.
> The algorithms come from the **2.15** engine/client source (`E\` = `01. ClientEngine 2.15\`); their 4.15
> client equivalents were **not** located in the decompile (they hide behind virtual calls), so treat the
> constants as the best available reference until live movement confirms them.
> `ZS .c:N` = x64 ZoneServer decompile. `gen.h` = legacy `L\src\network\ZoneProtocol.gen.h`.

## 1. Collision data
- **Floor / face test** uses BSP leaf face lists: per leaf, `CFaceId` indexes collision faces
  (`u8 Attr, u8 VNum, u32 VStartId, u16 MatGIndex, Vector4f Normal`); attribute `0x40` = no collision,
  `0x80` = not floor, `0x20` = water (`E\R3Engine\R3Engine\1stclass\r3bsp.h:216-226`). Only `0x40` is
  honoured in the collision loops. Whether these faces are stored or derived at load is the open point in
  `R-ASSET-01`.
- **Wall test** uses the `.ebp` collision lines: each `CFLine` is a floor edge (`start_v`, `end_v`) extruded
  upward by `height` into a vertical quad; per-leaf lists via `CFLeaf` / `CFLineId`.

## 2. Floor height
`CBsp::GetYposInLeaf(a, b, able_height, now_height, leaf)` (`...\1stclass\collision.cpp:316-363`): for each
face of the leaf, skip `Attr & 0x40`, intersect the vertical segment with the face plane, test the point
against all edges, keep the highest hit with `now - able < y < now + able`; returns −32000 when nothing hits.

Wrappers in `...\2ndclass\level.cpp`:
- `GetNextYpos` (`:421`): window ± `_ABLE_HEIGHT` (23) around the current height.
- `GetNextYposFar(src, tar)` (`:592-685`): step clamped to 25 units; window
  `max(dist * 1.73, 23)` — the slope rule.
- `GetNextYposFarProgress` (`:687`): prefers the candidate nearest the current level.
- `GetNextYposForServer` / `...Far` (`:531`, `:796`): 30-unit step, ±9999 ray. **The ZoneServer calls
  `CLevel::GetNextYposForServer` in its move handlers (`ZS .c:96125`, `:96280`)** — the server recomputes
  the floor from its own copy of the map and overwrites the client's Y.
- `GetFirstYpos` (`collision.cpp:642-719`): full column scan, 65535 when nothing hits.

## 3. Can I go from A to B
`CBsp::CanYouGoThere(now, target, *out)` (`collision.cpp:1168-1179`) -> `GetPathCrossPoint`
(`cpathfinder.cpp:119-250`): raise both points by 16 (`_EYE_POINT`), collect leaves, test the segment
against the wall quads, take the nearest hit and push it 1.0 unit off the plane. There is no character
radius. The server uses the same function for collision-flagged callers (`CCharacter::SetTarPos`,
`ZS .c:162440-162467`).

Mouse pick: `GetPointFromScreenRay` (`collision.cpp:1183+`), ray length 13660, nearest face hit.
Keyboard: target = position + 60 units along camera yaw, then clamped by `CanYouGoThere`
(`cavatar_behavior.cpp:38-99`). Paths: up to 8 waypoints (`cpath.cpp:54-66`, `cpathfinder.cpp:283+`).

## 4. Per-frame movement (2.15 client)
- `PositionMove` (`ccharacter_etc.cpp:31-47`): `speed = GetRealSpeed()`; arrive when `dist <= speed + 1.0`;
  else advance in a straight line toward the waypoint. No acceleration; rotation set once at move start.
- `GetRealSpeed` (`:472-477`) = `frameTime * (speed[walkMode] + moveSpeedBonus * 15.0) * magnification`.
  Base walk/run speeds come from character data / server.
- Height: `CheckYPos` (`cresobject.cpp:950-1019`).
- Sends: `[4,1]` on click or path change (throttle 200 ms input / 500 ms server); `[4,2]` every > 500 ms
  while moving; `[4,19]` on arrival. The target sent is the **last waypoint**, not the raw click.

## 5. Wire formats

| Message | Struct (`gen.h` line) | Layout |
| :--- | :--- | :--- |
| `[4,1]` move request C->S | `_move_request_clzo` (:6881) | `u8 byMoveType, f32 fCur[3], u32 dwSerial, i16 zTar[2], u8 byDirect` = 22 B; the client obfuscates and sends **26 B** |
| `[4,2]` real position C->S | `_real_movpos_request_clzo` (:10106) | `u32 dwSerial, f32 fCur[3]` = 16 B |
| `[4,19]` stop C->S | `_player_stop_clzo` (:8901) | `u32 dwSerial, f32 fCur[3]` = 16 B |
| `[4,3]` move error S->C | `_move_error_result_zocl` (:6822) | `u8 byErrCode, f32 fCur[3]` = 13 B — forces the avatar back |
| `[4,4]` player move S->C | `_player_move_zocl` (:8811) | `u32 dwSerial, i16 zCur[3], i16 zTar[2], i16 nAddSpeed, u8 byDirect` = 17 B |
| `[4,20]` player stop S->C | `_player_stop_zocl` (:8912) | `u32 dwSerial, i16 zCur[3]` = 10 B |
| `[4,9]` / `[4,21]` fix position / real move | `:8765` 34 B / `:8825` 41 B | index, serial, equip version, race, `zCur[3]`, `zTar[2]`, effect, state flags, add speed, direction |
| monster move / real move / fix | `:6780` 14 B / `:6806` 22 B / `:6764` 19 B | `dwSerial, zCur[3], zTar[2]`, ... |
| `[4,10]` object fix position | `:7667` 8 B | no position; the bot mod uses it as a keepalive |

Own position is float; other actors are int16. `[4,28]` is "go to avatar", `[4,26]` "go to base portal",
`[4,31]` move-type change (`ZS .c:202633-202644`) — not movement.
Obfuscation and the move counter: see `R-NET-01` §5.

## 6. Server validation (`ZS .c`)
`pc_MoveNext` (`:96059-96226`) checks, in order: trade, corpse, siege, sitting, map loading, skill states,
`IsMapIn(map, fCur)`, **floor recomputed from the server's map**, **|dx|, |dz| <= 100.0** against the stored
position, run cost. On error it sends `[4,3]` with the server position. There is no distance-per-time check
in this handler and no wall check; the target is stored raw.
`pc_RealMovPos` (`:96229-96326`): requires moving state, a request-rate limiter
(`CRealMoveRequestDelayChecker`, parameters unread), **|dx|, |dz| <= 200.0**, map and floor checks.
Serial counter: accepted when greater than the stored count; a jump > 100 is only logged (`:195844`).

## 7. Remote actors (2.15 `cnetworkmgr_positionmsg.cpp`)
If the actor was outside the server's visual field: teleport to `zCur` and path to `zTar`. Else if the
distance to `zCur` is >= 100.0: **snap**; otherwise path to `zTar` at the actor's own speed. `nAddSpeed`
sets the bonus as `value / 10.0` (`0xFF` = unchanged). Real-move messages snap first; fix-position sets the
position and stops. NPC fix-position `[4,12]` / `[4,17]` is dropped by the real 4.15 client (`.c:364638`).

## 8. Constants to copy

| Constant | Value | Source |
| :--- | :--- | :--- |
| floor window minimum | 23 | `level.cpp:27` |
| slope factor | 1.73 | `level.cpp:26` |
| floor step (client / server) | 25.0 / 30.0 | `level.cpp:608`, `:810` |
| vertical ray | ±30000 (near), ±9999 (far); no hit −32000 / 65535 | `level.cpp`, `collision.cpp` |
| eye point | 16 | `cpathfinder.cpp:132` |
| plane epsilons, push-off | 0.01, 0.5, 1.0 | `cpathfinder.cpp:8, 20, 22` |
| screen ray length | 13660 | `collision.cpp:1203` |
| keyboard step | 60 | `cavatar_behavior.cpp:88` |
| speed unit | 15.0 | `define.h:210` |
| remote snap distance | 100.0 | `cnetworkmgr_positionmsg.cpp:17` |
| server guards | 100.0 (move), 200.0 (real position), re-broadcast < 10.0 | `ZS .c:96127, 96276, 96203` |
| send intervals | 200 ms / 500 ms; real position every > 500 ms | `cnetworkmgr_positionmsg.cpp:495-505`, `cavatar.cpp:902` |

## 9. Open questions
1. The 4.15 client's own floor and wall functions (the legacy mapping of `sub_5C3200` / `sub_5C3370` /
   `sub_8A1910` is a segment test with endpoints raised by 10, not the floor query).
2. Move counter start value and reset points.
3. `byMoveType` values for walk / run.
4. The server's rate limiter parameters and `IsMapIn` bounds.
