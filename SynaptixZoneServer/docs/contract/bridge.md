# Synaptix GDExtension Bridge Contract (`synaptix-gdext`)

> **Scope:** Godot 4.8 GDScript <-> Rust `SynaptixNetworkBridge` (`SynaptixClient/gdext/`)
> **Milestone:** S5 (Full S0–S5: Lobby, Field Download, Movement, AOI, Portals, Combat, Skills/Forces/SFCont, Loot, EXP/PT/Level-Up, Economy, Social/Guild/GvG, Quests, Animus, MAU, Tower, Trap, Mining, Chip War, Patriarch/Vote, Dark Hole `F-DH`, Siege Mode, Return Gate, Recall & Atmosphere Sync)
> **Transport:** Off-thread TCP worker (`AoP415Adapter`) — zero main-thread blocking.

---

## 1. Commands (`#[func]` on `SynaptixNetworkBridge`)

### Connection & Auth
- `start_worker() -> bool` — starts or restarts the background `AoP415Adapter` network thread.
- `shutdown_worker()` — disconnects and joins the worker thread.
- `connect_login(host_ip: String, port: int, username: String, password: String) -> bool` — initiates LoginServer (`:10001`) handshake (`[21, 12] -> [21, 13] -> [21, 3] -> [21, 5]`).
- `select_world(world_index: int) -> bool` — sends `[21, 7]`; on `[21, 8]` automatically opens TCP to ZoneServer (`:27780`) and sends `[1, 1]` with `VCAES` encryption.
- `connect_zone_from_default_set(path_str: String, use_native_client_415_ver: bool) -> Dictionary` — connects directly to ZoneServer using a 93-byte `DefaultSet.tmp` (`use_native_client_415_ver = true` -> protocol `100644`).
- `set_stat_uncap_mode(enabled: bool) -> bool` — switches between `Vanilla415` (`0`) and `StatUncap32` (`1`) combat/vitals wire decoding.
- `get_active_phase() -> String` — returns current `SessionPhase` slug (`"disconnected"`, `"zone_lobby_ready"`, `"in_world_active"`, etc.).

### Character Lobby (S1)
- `create_character(slot_index: int, char_name: String, race_sex_code: int, class_code: String, base_shape: int) -> bool`
  - Sends `[1, 10]` `_add_char_request_zone` (`slot_index` in `0..=2`, `race_sex_code` `0..=4`, `class_code` e.g. `"BWB0"`, `"CWB0"`, `"AWB0"`).
  - On `[1, 11]` with `ret_code == 0`, the adapter automatically requests `[1, 8]` to refresh `CharacterListReceived`.
- `delete_character(slot_index: int) -> bool`
  - Sends `[1, 12]` `_del_char_request_zone`. On `[1, 13]` with `ret_code == 0`, automatically refreshes `[1, 8]`.
- `select_character(slot_index: int) -> bool`
  - Sends `[1, 14]`; on `[1, 15]` automatically fires the 10-packet `[3, x]` field download burst including `[3, 1]` (`byMapInMode = 0`).
- `return_to_lobby() -> bool`
  - Sends `[1, 6]` `_move_lobby_request_zone`; on `[1, 7]` (`ret_code == 0`) transitions to `zone_lobby_ready` and refreshes `[1, 8]`.
- `logout_world() -> bool`
  - Sends `[3, 41]` `_exit_save_data_request_clzo` (persists character state) and transitions to `disconnected`.

### World Movement, Portals, Combat, Chat, Party & Atmosphere
- `send_move(move_type: int, cur_pos: Vector3, tar_x: int, tar_z: int, direct: int, add_speed: float) -> bool` — obfuscated `[4, 1]`.
- `send_real_move(cur_pos: Vector3) -> bool` — obfuscated `[4, 2]` (`> 500 ms` heartbeat while moving).
- `send_stop(cur_pos: Vector3) -> bool` — obfuscated `[4, 19]`.
- `send_portal_move(portal_index: int) -> bool` — sends `[8, 1]`. On `[8, 2]` (`err_code == 0`), the adapter **automatically sends `[3, 1]` (`byMapInMode = 1`)** per P0-4 so ZoneServer completes map re-entry and AOI streaming.
- `send_attack_gen(dst_id, dst_index, att_part, bullet_serial) -> bool` — `[5, 1]`.
- `send_attack_skill(dst_id, dst_index, effect_code, skill_index, area_x, area_z) -> bool` — `[5, 2]`.
- `send_attack_force(dst_id, dst_index, force_serial, area_x, area_z) -> bool` — `[5, 3]`. **`force_serial` MUST be `Force.dat` `m_dwIndex` (`0..N` from `skills_forces.json`), NEVER hardcoded `7`.**
- `cast_force(force_index, dst_id, dst_index, dst_serial) -> bool` — `[17, 1]` (`force_index` = `Force.dat` `m_dwIndex`, never hardcoded `7`).
- `cast_skill(skill_index, dst_id, dst_index, dst_serial) -> bool` — `[17, 4]`.
- `cast_class_skill(skill_index, dst_id, dst_index, dst_serial) -> bool` — `[17, 7]`.
- `cancel_buff(effect_code, sf_index) -> bool` — `[17, 110]`.
- `revive_player(revive_mode) -> bool` — `[3, 37]`.
- `pickup_item_box(box_index, add_item_serial) -> bool` — `[7, 2]`.
- `select_class(class_code: String) -> bool` — `[11, 6]`.
- `init_class() -> bool` / `request_init_class_cost() -> bool` — `[11, 24]` / `[11, 26]`.
- `send_chat(channel_sub_type: int, text: String) -> bool` — `[2, sub_type]` (leading `%` auto-routes to `[2, 7]`).
- `send_whisper(target_name: String, text: String) -> bool` — `[2, 3]` `ChatFarRequest` (21B+ native).
- `send_guild_chat(dst_serial: int, text: String) -> bool` — `[2, 99]` `ChatGuildRequest`.
- `send_party_invite(dst_index: int) -> bool` / `send_party_invite_answer(boss_index: int, boss_serial: int) -> bool` — `[16, 1]` / `[16, 3]`.
- `send_party_leave() -> bool` / `send_party_kick(target_serial: int) -> bool` / `send_party_disjoint() -> bool` — `[16, 9]` / `[16, 11]` / `[16, 13]`.
- `send_party_succession(successor_serial: int) -> bool` / `send_party_lock(locked: bool) -> bool` / `send_party_loot_share(mode: int) -> bool` / `send_away_party_invite(char_name: String) -> bool` — `[16, 15]` / `[16, 17]` / `[16, 28]` / `[16, 31]`.
- `request_atmosphere_sync(map_id: String) -> bool` — sends `[251, 10]`; modern `synaptix-zoned` replies with `[251, 4]` (`AtmosphereSnapshotReceived`) AND `[251, 11]` (`ServerCapabilitiesReceived`).

### Bridge changes that stage 2 of the native parity audit needs (2026-12-27)

The server follows the native layouts now. These exports or decoders are out of date until the bridge
is changed. Details: `docs/audit/NATIVE_PARITY_AUDIT.md`, "Contract changes of stage 2".

- `cast_skill`: `[17, 4]` is 15B with a `u8` index. The 16B form is still accepted.
- `dtrade_add`: `[18, 13]` is 7B (`u8` storage, `u32` serial, `u8` slot, `u8` amount). The 5B form is refused.
- `dtrade_ok`: `dwKey[4]` must be calculated from the key in `[18, 6]`. Zeros are refused.
- `post_*`: `[58, 1]` is 247B and has no Dalant. Read, claim and delete use the place in the mailbox.
- `buddy_download`: `[31, 4]` rows are name length, name, serial, online flag, then map and region when online.
- Chat: decode `[2, 11]` for race, guild, trade and "all". Send trade chat as `[2, 20]`, not `[2, 13]`.
- Quests: `[24, 1]` is "added" (14B), `[24, 6]` progress, `[24, 5]` finished.

### Bridge changes that stages 3 to 6 need (2026-12-27)

`GODOT_CLIENT_GUIDE.md` has the full list: section 6 for requests with wrong bytes, section 7 for answers. The functions
below keep their names; their arguments change.

| Export | Change |
|---|---|
| `auction_register` | Same bytes. The item stays in the bag and is locked |
| `auction_buy(regist_serial, expected_price)` | Needs division, class, subclass and the version of the last search; up to 10 offers |
| `auction_search(table_code, page)` | `(division, class, subclass, sort, version, page)` |
| `auction_clear` | Also store and item serial |
| `guild_join_accept` | First yes/no, then the serial |
| `guild_battle_suggest` | A guild suggestion `[27, 19]`; `[27, 56]` without data means "I join the battle" |
| `guild_battle_goal(x, y, z)` | `(portal_index)` |
| `guild_download`, `guild_leave`, `send_move_lobby` | One byte |
| `quest_select_waited(event_code, event_index)` | `(list_place)` |
| `combine_item` | Recipe index and stack serial first |
| `select_class` | Also the reward item |
| `init_class` | Type byte |
| `send_gesture` | `u8` |
| `decide_recall(request_id, agree)` | 0 is yes, 1 is no |
| `cast_force` and the force attack | Item serial of the force, not its row number |
| Keepalive | `[101, 1]` with one byte; answer `[101, 1]` with `[101, 2]` |

New exports to add: `make_item`, `combine_ex_accept`, `cash_shop_list`, `cash_shop_buy`, `quest_npc_list`, `council_*`, `nuclear_*`,
`use_recall_item`, `select_target`, `throw_bullet`.

### Economy, Inventory, Trunk, Direct Trade, Auction & Post (S3 — 26 Exports)
- **Inventory & Upgrade:** `equip_item(storage_code, item_serial)`, `unequip_item(storage_code, item_serial)`, `drop_item(storage_code, item_serial, amount)`, `upgrade_item(upg_storage, upg_serial, talik_serial, tool_serial)` (`[7, 5/13/15/17]`).
- **NPC Store & Currency Exchange:** `store_buy(store_index, good_serial, amount)`, `store_sell(store_index, storage_code, item_serial, amount)`, `exchange_dalant_for_gold(dalant)`, `exchange_gold_for_dalant(gold)` (`[12, 1/4/10/11]`, native 10% tax).
- **Account Trunk:** `trunk_establish(password, hint_index, hint_answer)`, `trunk_download(password)`, `trunk_move_item(src_storage, dst_storage, item_serial, client_slot)`, `trunk_money(case, dalant, gold)` (`[34, 1/3/14/18]`).
- **Direct Trade (P2P):** `dtrade_ask(dst_index)`, `dtrade_answer(asker_index, asker_serial)`, `dtrade_cancel()`, `dtrade_lock()`, `dtrade_add(slot_index, storage_code, item_serial, amount)`, `dtrade_bet(money_unit, amount)`, `dtrade_ok(key_code)` (`[18, 1/4/7/10/13/19/22]`, 16B `dwKey[4]` on `[18, 22]`).
- **Auction House:** `auction_register(store_index, item_serial, amount, table_code, item_index, price)` (16B `[30, 3]`), `auction_buy(regist_serial, expected_price)` (`[30, 30]`), `auction_search(table_code, page)` (14B native `[30, 32]`).
- **Post Mail:** `post_send(recv_name, title, content, item_serial, item_amount, dalant, gold)`, `post_list()`, `post_claim(post_serial)`, `post_delete(post_serial)` (`[58, 1/3/9/11]`).

### Guild, GuildBattle, Buddy, Quests, Gesture & Settings (S4)
- **Guild & GuildBattle:** `guild_establish(guild_name)` (`[27, 1]`), `guild_download()` (`[27, 5]`), `guild_join_apply(guild_name)` (`[27, 6]`), `guild_join_accept(applier_serial, accept)` (`[27, 13]`), `guild_leave()` (`[27, 16]`), `guild_push_money(gold, dalant)` (`[27, 35]`), `guild_battle_suggest(dest_guild_serial, map_idx)` (`[27, 56]`), `guild_battle_take_gravity_stone(portal_inx)` (`[27, 70]`), `guild_battle_get_gravity_stone(portal_inx)` (`[27, 71]`), `guild_battle_goal(x, y, z)` (`[27, 73]`), `guild_list(page)` (`[27, 115]`).
- **Buddy:** `buddy_download()` (`[31, 3]`), `buddy_add(dst_index, dst_serial, dst_name)` (`[31, 8]`), `buddy_add_answer(asker_index, asker_serial, accept)` (`[31, 12]`), `buddy_del(buddy_serial)` (`[31, 15]`).
- **Quests:** `quest_select_waited(event_code, event_index)` (`[24, 3]`), `quest_select_reward(quest_slot, reward_item_slot, link_quest_index)` (`[24, 9]`), `quest_npc_dialog(store_index)` (`[24, 10]`), `quest_npc_accept(store_index, quest_index)` (`[24, 17]`), `quest_give_up(quest_slot)` (`[24, 49]`).
- **Gesture & Social Block Settings:** `send_gesture(gesture_index)` (`[13, 22]`), `set_block_flag(sub_type, block)` (`[13, 30..=35]`).

### Animus, MAU, Tower, Trap, Mining, Chip War, Patriarch/Vote, Dark Hole & Siege (S5)
- **Cora Animus (`[22, *]`):** `animus_recall(item_serial, client_hp, client_fp)`, `animus_return()`, `animus_command(command_code)`, `animus_target(obj_id, obj_index, obj_serial)`.
- **Bellato MAU (`[23, *]`):** `unit_frame_buy(frame_code, use_npc_link)`, `unit_sell(slot_index, use_npc_link)`, `unit_repair(slot_index, use_npc_link, repair_out)`, `unit_delivery(slot_index, store_index, x, y, z, use_npc_link)`, `unit_leave(x, y, z)`.
- **Guard Tower & Trap (`[17, 18/20/27/38]`):** `make_tower(skill_index, x, y, z, tower_item_serial)`, `back_tower(tower_serial)`, `make_trap(skill_index, x, y, z, trap_item_serial)`, `back_trap(trap_serial, add_serial)`.
- **Mining & Ore Processing (`[14, 1/3/9/11]`):** `mine_start(mine_index, ore_index, battery_serial)`, `mine_cancel()`, `ore_cutting(cutting_house, ore_serial, process_num)`, `ore_into_bag(res_index, serial, amount)`.
- **Chip War, Patriarch & Race Vote (`[25, 24]`, `[26, 1/5]`, `[56, 4]`, `[13, 115/120]`):** `move_to_own_stone_map()`, `propose_vote(lim_grade, content)`, `cast_vote(vote_serial, vote_code)`, `patriarch_vote(rank, candidate_name)`, `patriarch_tax_change(next_tax)`, `patriarch_punishment(punish_type, char_name, content)`.
- **Dark Hole (`F-DH`, `[35, 201/203/205/210]`):** `darkhole_open(item_serial)`, `darkhole_enter(hole_index, hole_serial)`, `darkhole_exit()`, `darkhole_reenter_answer(enter, channel_index, channel_serial)`.
- **Siege Mode, Return Gate & Recall (`[28, 1/4]`, `[8, 9]`, `[17, 34/40..42]`):** `siege_transform(item_serial)`, `siege_release()`, `enter_return_gate(gate_index)`, `recall_teleport(sub_type, index_or_serial, recall_name)`, `decide_recall(request_id, agree)`.
- **S5 Event:** `WorldSpecialUpdated { event: { msg_type, sub_type, ret_code, serial, extra } }` emitted for S5 S2C responses (`[14, *]`, `[22, *]`, `[23, *]`, `[25, *]`, `[26, *]`, `[28, *]`, `[35, *]`, `[56, *]`, `[60, *]`, `[8, 10]`, `[13, 3/5/116/121]`, `[17, 19/21/22/23/28/29/33/35/39]`).

---

## 2. Signals & Event Polling

Call `poll_events_json(max_events: int) -> String` once per `_process` frame. It returns a JSON array of `NetworkEvent` objects (`"[]"` when idle with zero allocations) and emits these typed Godot signals automatically:
- `atmosphere_snapshot_received(snapshot_json: String)`
- `world_time_synced(day_fraction: float, day_length_sec: float, slew: bool)`
- `weather_state_synced(state_id: String, intensity: float, transition_sec: float)`
- `chip_war_phase_synced(phase: int, progress: float, winner_faction: int)`

---

## 3. `NetworkEvent` JSON Schema Examples (S1)

All events serialize via `serde_json` externally tagged enum format (`{"VariantName": { ... }}`).

### Lobby Events
```json
{"CharacterCreated": {"ret_code": 0, "slot_index": 0}}
```
```json
{"CharacterDeleted": {"ret_code": 0, "slot_index": 2}}
```
```json
{"ReturnedToLobby": {"ret_code": 0}}
```
```json
{
  "CharacterListReceived": {
    "characters": [
      {
        "slot_index": 0,
        "name": "BelHero",
        "record_num": 1001,
        "race_sex_code": 0,
        "class_code": "BWB0",
        "level": 1,
        "dalant": 0,
        "gold": 0,
        "base_shape": 0,
        "equip_item_indices": [-1, -1, -1, -1, -1, -1, -1, -1],
        "equip_levels": [0, 0, 0, 0, 0, 0, 0, 0],
        "lock_type": 0
      }
    ]
  }
}
```

### Field Download & Capabilities Events
```json
{
  "EnteredField": {
    "world_serial": 1001,
    "base": {
      "ret_code": 0,
      "zone_index": 0,
      "exp_rate": 0,
      "hp": 120,
      "sp": 80,
      "fp": 60,
      "max_hp": 120,
      "max_sp": 80,
      "max_fp": 60,
      "dp": 0,
      "max_dp": 0,
      "pvp_point": 0.0,
      "move_plus_key": 7,
      "move_xor_key": 1024,
      "map_index": 0,
      "position": [100.0, 12.0, -250.0]
    }
  }
}
```
```json
{
  "InventoryDownloaded": {
    "inventory": {
      "ret_code": 0,
      "bag_num": 5,
      "items": [
        {
          "table_code": 6,
          "item_index": 42,
          "dur_point": 100,
          "client_index": 0,
          "upt_info": 0,
          "cs_method": 0,
          "t": 0
        }
      ]
    }
  }
}
```
```json
{
  "ServerCapabilitiesReceived": {
    "capabilities": {
      "contract_version": 1,
      "wire_mode": 0,
      "max_party_size": 8,
      "flags": 4,
      "protocol_version": 100644
    }
  }
}
```
> `flags` bitmask: `0x0001` = `stat_uncap32`, `0x0002` = `relic_collection` (currently `false`), `0x0004` = `atmosphere_sync`.

### AOI & Portal Events
```json
{
  "ActorAppeared": {
    "actor": {
      "npc": false,
      "rec_index": 7,
      "net_index": 42,
      "serial": 268435461,
      "pos": [-5260.0, 551.0, 5244.0],
      "yaw": 128,
      "target_xz": null,
      "fresh": true
    }
  }
}
```
```json
{"ActorGone": {"actor": {"npc": false, "net_index": 42, "serial": 268435461, "reason": 1}}}
```
```json
{"PlayerGone": {"player": {"net_index": 3, "serial": 1002, "state": 1}}}
```
```json
{
  "ItemBoxAppeared": {
    "item_box": {
      "item_table_code": 20,
      "item_rec_index": 7,
      "amount": 5,
      "box_index": 99,
      "owner_serial": 1001,
      "dumper_id": 1,
      "dumper_index": 42,
      "dumper_serial": 268435461,
      "state": 0,
      "pos": [-120.0, 45.0, 310.0],
      "thrower_race": 0
    }
  }
}
```
```json
{"ItemBoxGone": {"box_index": 99}}
```
```json
{
  "MapPortalMoved": {
    "portal": {
      "err_code": 0,
      "map_index": 4,
      "target_pos": [100.0, 10.0, -200.0]
    }
  }
}
```

### S2 Combat, Buff, Loot, Level-Up & Class Events
- `AttackError` (`[5, 6]`: `-3` out-of-range, `-5` cooldown, `-6` invalid target, `-16` no such force, `-25` insufficient cost, `-37` blocked by a state, `-41` flying)
- `PlayerDied` (`[3, 23]`) / `PlayerRevived` (`[3, 38]`)
- `ItemBoxTaken` (`[7, 3]`: `0` OK, `11` `BAG_FULL`) / `ItemBoxTakeOther` (`[7, 4]`)
- `LevelUp` (`[11, 1]`), `MaxVitalAltered` (`[11, 3]`), `ClassSelected` (`[11, 7]`), `ExpAltered` (`[11, 13]`), `StatAltered` (`[11, 14]`), `MoneyAltered` (`[11, 19]`)

### Protocol Diagnostics (Never Silently Dropped)
Any unknown or malformed S2C frame emits:
```json
{"ProtocolWarning": {"message": "Unhandled or malformed S2C frame [99, 1] (4B)"}}
```
