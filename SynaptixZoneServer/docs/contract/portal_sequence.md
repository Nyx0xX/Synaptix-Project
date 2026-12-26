# Portal Transition Contract (`[8, 1]` -> `[8, 2]` -> `[3, 1]` -> `[3, 2]`)

**Milestone:** S0 (P0-4 & P0-5)  
**Native Authority:**
- `CNetworkEX::MovePortalRequest` @ `0x140162730` -> `CPlayer::pc_MovePortal` @ `0x14008B350`
- `CPlayer::OutOfMap` @ `0x1400274D0` (`.c:52217-52266`)
- `CPlayer::pc_NewPosStart` @ `0x14008A920` (`[3, 1]` -> `[3, 2]`)

---

## 1. Exact Portal Handshake Sequence (P0-4)

When a player walks into or activates a map portal, the server executes native `OutOfMap`, which **removes the player from the source map (`m_bMapIn = false`)** and updates `m_wMapIndex` + `m_fCurPos` to the destination coordinates. The player **cannot** move, attack, or interact on the destination map until the client sends `[3, 1]` `_new_pos_start_request_clzo`!

```
Client (`SynaptixClient` / `RF_Online_415.bin`)          Server (`synaptix-zoned`)
───────────────────────────────────────────────          ─────────────────────────
1. C->S  [8, 1] _move_potal_request_clzo (7B)   ───────> MovePortalRequest()
         - byPotalIndex: u8 (0-based per-map)            - validates m_bMapIn & m_bLive
         - wConsumeSerial: [u16; 3] (0xFFFF)             - validates portal index, race, level
                                                         - calls OutOfMap(slot, target_map, target_pos):
                                                           * removes player from old map AOI (m_bMapIn = false)
                                                           * broadcasts [3, 22] destroy to old AOI peers
                                                           * updates m_wMapIndex & m_fCurPos

2. S->C  [8, 5] _map_env_code_inform_zocl (9B)  <─────── Sent before [8, 2] on success
         - byMapCode: u8
         - dwEnvCode: u32
         - long_time: u32

3. S->C  [8, 2] _move_potal_result_zocl (15B)   <─────── Portal warp result
         - byRet: u8 (0 = OK, non-zero = error)
         - byMapIndex: u8 (destination map index)
         - fStartPos: [f32; 3] (destination XYZ)
         - byZoneCode: u8 (0)

   [On byRet == 0, client loads/switches to byMapIndex at fStartPos,
    then MUST immediately send [3, 1] to re-enter AOI!]

4. C->S  [3, 1] _new_pos_start_request_clzo (1B) ──────> pc_NewPosStart()
         - byMapInMode: u8                               - validates byMapInMode < 9
           * 0 = initial login spawn                     - sets m_bMapIn = true
           * 1 = portal map transition                   - inserts player into destination map sector

5. S->C  [3, 2] _new_pos_start_result_zocl (1B) <─────── Confirms map entry (byMapInMode)
         + AOI burst: [3, 36] to peers, [4, 9] peers,
           [3, 16]/[4, 11] monsters, [3, 17]/[4, 12] NPCs
```

### `SynaptixClient/gdext` Bridge Behaviour (Fixed in S0)
- In `SynaptixClient/gdext/crates/synaptix-protocol/src/adapter.rs` (`(msg_type::MAP, 2)`):
  - When `decode_move_portal_result(&msg)` returns `portal.ret_code == 0`, the adapter emits `NetworkEvent::MapPortalMoved { portal }` **and** immediately queues `WireMessage::new(msg_type::INIT, 1, vec![1])` (`_new_pos_start_request_clzo` with `byMapInMode = 1`).
  - When `portal.ret_code != 0`, the player remains on the source map (`m_bMapIn` stays `true`), so `[3, 1]` is NOT sent.

---

## 2. Per-Map Portal Index Semantics (P0-5)

`[8, 1]` `_move_potal_request_clzo::byPotalIndex` is a **0-based index into the current map's `CMapData::m_pPortal` vector** (`crates/zs-sim/src/movement.rs:758-761`), NOT a global `PORTAL.DAT` row ID!

### How `CMapData::m_pPortal` is Populated
1. For each map row in `RF_Bin/Map/Map_Data.spt`, `CMapData` parses `<MapCode>PORTAL.spt` (or `<MapCode>.spt` `*pt` portal dummies).
2. Each portal entry links a source bounding box (`m_fMin`, `m_fMax`) on the current map to its matching `PORTAL.DAT` record (`m_strCode`, `m_strUseRace`, `m_nNeedChrLevel`, `m_nUpLevelLim`, `m_strLinkMapCode`, `m_strLinkPortalCode`).
3. `byPotalIndex` = `0..cur_map.m_pPortal.len()` in exact file load order.
4. Deliverable B (`--export-client-data <dir>` in S1) will export `maps.json` / `portals.json` containing each map's exact `0..N` `byPotalIndex`, source AABB, target map index, destination coordinates, race mask, and level range.

### `[8, 2]` `_move_potal_result_zocl::byRet` Error Codes

| `byRet` | Constant | Meaning |
|---:|---|---|
| `0` | `OK` | Portal transition accepted (`OutOfMap` executed; client must send `[3, 1]`). |
| `1` | `PORTAL_ERR_NOT_IN_MAP` | Player is not currently in a valid map (`!m_bMapIn` or `!m_bLive`). |
| `2` | `PORTAL_ERR_INVALID_INDEX` | `byPotalIndex >= cur_map.m_pPortal.len()`. |
| `3` | `PORTAL_ERR_DENIED_RACE_OR_MAP` | Player's race is disallowed by `m_strUseRace` or destination map is unavailable. |
| `4` | `PORTAL_ERR_LEVEL_LIMIT` | Player level is outside `[m_nNeedChrLevel, m_nUpLevelLim)`. |
