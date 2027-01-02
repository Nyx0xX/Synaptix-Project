# Client contract for waves F1 and F2

Owner of this file and of the code behind it: **[T7-4]**. Version 1, 1 January 2027.
**Only add to it.** Nothing is renamed or removed; additions get a line in the change list at the end.

Used by [T7-2] (effects, sound), [T7-3] (windows, HUD), [T7-5] (bodies). Replaces the proposal in `SYSTEM_MATRIX.md`.

## 0. Rules

* Everything is on the autoload `ClientSession`. Windows and effects read state and connect signals; they never
  build packets and never call the bridge directly.
* A request function returns `false` when it cannot be sent (not in the field). **Nothing changes until the answer.**
* Positions are Godot space (`Vector3`). Times left are **milliseconds**; `ends_at_ms` is on the `Time.get_ticks_msec()` clock.
* `kind` of a thing in the world: 0 player, 1 monster, 2 NPC, 3 animus, 4 tower, 5 holy stone, 6 holy keeper, 7 trap,
  11 mining machine (the server's object numbers). A "ref" is `{kind, serial, net_index}`.
* **Record numbers** (`rec_index`) are row numbers of the original table of that kind.
* The column "Pkg" says which package of `_claude_core_drop/wave6/` delivers it. **Until that package is installed the
  signal or field does not exist**: guard with `ClientSession.has_signal("...")`.

## 1. Combat and casts (T7-2)

| Signal | Dictionary | Pkg |
|---|---|---|
| `combat_resolved(result)` (exists) | `kind` = `"Normal"`, `{"Skill": {effect_code, skill_index, skill_level}}` or `{"Force": {force_index, force_level}}` (exist); `attacker_id` (kind), `attacker_serial`, `attack_part`, `critical`, `wp_active`, `targets[] {dst_id, dst_serial, damage, active, active_damage}` (exist) | live |
| added to it | `targets[].outcome`: `"hit"`, `"miss"` (damage 0), `"block"` (shield), `"counter"`; for block and counter `damage` is 0. `weapon {table_code, item_index, upgrade}` of the attacker when known (self and seen players), else `{}` | 2e |
| `cast_seen(cast)` (new): somebody else, or you, casts a skill or force **without a damage list** (`[17, 3]`, `[17, 6]`, `[17, 9]`) | `source` = `"force"`, `"skill"` or `"class_skill"`; `index` (force record, skill record, or class skill record), `level` (0 for class skill), `performer` ref, `target` ref, `ok: bool` | 2e |
| `attack_failed(code)` (exists) | server codes; -3 range, -5 too soon, -6 target | live |

## 2. Buffs

| Signal / state | Content | Pkg |
|---|---|---|
| `buffs_changed(buffs)`; `ClientSession.buffs` (own) | `[{code, group, index, level, ends_at_ms, caster_serial, caster_name}]`. `code` is the server's 16 bit effect code, `group = code >> 12`, `index = code & 0x0FFF`; group 0 is the skill table, 1 the force table, others as the server says | 2c |
| `buff_added(target_serial, buff)` / `buff_removed(target_serial, code)` | own buffs from `[17, 10]`, `[17, 11]`, `[17, 24]`, `[17, 25]`; party members from `[16, 19]`, `[16, 26]`. A party member's buff has **no time** (`ends_at_ms = 0`) | 2c, 2d |
| `target_effects(ref, codes: PackedInt32Array)` | effects on the selected monster or player (`[13, 100]`, `[13, 112]`); no time, no level | 2e |
| `buff_updated(buff)` (old, kept) | `{active, effect_index, title, left_sec}` as today | live |

## 3. Character

| Signal / state | Content | Pkg |
|---|---|---|
| `level_changed(level)` (exists, own) | also `leveled_up(serial, level)` for any player seen | 2c |
| `exp_changed(fraction)`, `currency_changed(dalant, gold)`, `vitals_changed(...)` (exist) | filled from the server's values | live / 2c |
| `class_changed(serial, class_index)` | `[17, 8]` (6 bytes) for others, own `[11, 7]` | 2c |
| `class_change_offered(current_class_index)` | `[11, 5]` | 2c |
| `ClientSession.stats`; `stats_changed(stats)` | `{weapon_mastery: [2], defence, shield, skill: [48], force: [24], make: [3], special}` raw counts from `[3, 8]`, updated by `[3, 43]` (`by index`) | 2c |
| `potion_delays_changed(delays)` | `{class_index: ends_at_ms}` from `[3, 60]` and `[7, 8]` | 2c |

## 4. Items

`bag_items` and `equipment_items` (exist) and their signals `bag_changed(count, items)`, `equipment_changed(items)`.

| Field | Bag | Worn | Pkg |
|---|---|---|---|
| `serial, table_code, item_index, amount, upgrade` | yes | yes | live |
| `slot` (bag place) | yes | - | live |
| `part` (0 upper, 1 lower, 2 gloves, 3 shoes, 4 helmet, 5 shield, 6 weapon, 7 cloak, 8 ring, 9 amulet, 10 ammunition, 15 mount, as the server says) | - | yes | live |

`upgrade` is the server's 32 bit value: bits 28..31 number of sockets, then four bits per socket from bit 0 (talic
number, 15 = empty). Helper `ClientSession.upgrade_level(upgrade) -> int` and `talics(upgrade) -> PackedInt32Array` (2c).

| Request (all answer with `item_request_result(op, code)`, exists) | Pkg |
|---|---|
| `equip_item(serial, replace_serial = -1)`, `unequip_item(serial)`, `drop_item(serial, amount)`, `use_potion(serial)` (exist) | live |
| `move_item(serial, slot)`, `split_item(serial, amount)`, `merge_items(from_serial, to_serial, amount)` | 2c |
| `upgrade_item(serial, talic_serial, tool_serial, jewel_serials: Array)` | 2e |

| Signal | Content | Pkg |
|---|---|---|
| `item_upgraded(result)` | `{serial, code, success, destroyed, upgrade_before, upgrade}`. Codes: 0 success, 100 failed, 101 failed and sockets reset, 102 item destroyed, other = refused. **The server sends no new value**: the client works it out from the code, as the original does | 2e |
| `item_gained(item, reason)` | every item that comes in (`[7, 3]`, `[7, 4]`, `[11, 9]`, `[17, 15]`) | 2c |

## 5. Things in the world (T7-2, T7-5)

Already there: `actor_appeared(info)` for monsters and NPCs with `kind`, `rec_index`, `net_index`, `serial`, `pos`,
`code`, `name`, `fresh`; `actor_gone(info)` with `reason`; `actor_died(serial)`; `loot_appeared(info)`, `loot_gone(box_index)`.

| Signal | Content | Pkg |
|---|---|---|
| `summon_appeared(info)` | `{kind: 3/4/7/11, rec_index, net_index, serial, pos, level (animus), master_serial, race_code (trap)}` from `[3, 18]`, `[3, 19]`, `[3, 213]` | 2e |
| `summon_gone(info)` | `{kind, serial, reason}` from `[3, 26]`, `[3, 27]`, `[3, 208]` | 2e |
| `unit_appeared(info)` / `unit_gone(info)` (parked MAU) | `{net_index, serial, frame, parts[6], owner_serial, pos, reason}` from `[3, 21]`, `[3, 29]` | 2e |
| `loot_appeared` | adds `table_code, item_index, amount, owner_serial, state, dumper {kind, serial}, thrower_race` | 2e |
| `loot_freed(box_index)` | `[7, 1]`: anybody may take it now | 2e |

## 6. Other players (T7-5, T7-3)

`ClientSession.players`: `{serial -> player}`. The client asks `[3, 30]` by itself for a new serial or equip version.

| Field | From | |
|---|---|---|
| `serial, net_index, race_code, equip_ver, state_bits (int), pos, color` | `[4, 9]`, `[4, 21]`, `[3, 36]` | at once |
| `name, guild_serial, face, hair, record_index, user_grade, honor_rank` | `[3, 31]` | after the answer; `name` is `""` before |
| `parts`: 8 x `{part_index, level}`: armour and weapon rows as the server orders them (0 upper, 1 lower, 2 gloves, 3 shoes, 4 helmet, 5 shield, 6 weapon, 7 cloak); `part_index 65535` = nothing; `level` is the upgrade level | `[3, 31]`, `[3, 32]`, `[3, 34]` | |
| `unit_parts`: 6 | `[3, 31]` | MAU parts |
| `class_code`, `level` | **missing fact**: no message of the server carries them for a stranger. Party members have `level` from `[16, 19]` | |

| Signal | Pkg |
|---|---|
| `player_seen(player)`: first message of a serial, before the name | 2b |
| `player_changed(player)`: name arrived, gear changed, renamed | 2b |
| `player_gone(serial, reason)` (`[3, 22]`, `[3, 39]`) | 2b |
| `remote_actor_moved(...)` (exists) keeps moving them | live |

Own look: `equipment_items`. Own `upgrade` value is per item; others only have the upgrade **level**.

## 7. Party (T7-3)

State: `ClientSession.party_members` (exists, now from the server only), `party_loot_mode`, `party_locked`,
`party_max` (8, or 12 in the wide wire mode).

Member: `{serial, net_index, name, is_leader, is_self, level, hp_ratio, fp_ratio, sp_ratio, map_index, pos (Vector2 xz, Godot), effects}`.
Without a party the list holds only yourself.

| Signal | Content |
|---|---|
| `party_updated(members)` (exists) | after every change |
| `party_invited(info)` | `{leader_index, leader_serial, leader_name ("" if unknown), by_name: bool}` |
| `party_applied(info)` | `{applicant_index, applicant_serial, name}` |
| `party_notice(code, info)` | `"joined", "left", "kicked", "disbanded", "leader", "locked", "loot_mode", "refused", "level_gap", "loot_taken"` with the serial, value or item |

| Request | Note |
|---|---|
| `send_party_invite(net_index)` (exists) | |
| `answer_party_invite(accept: bool)` | refusing sends nothing (there is no refuse packet), except for an invitation by name |
| `invite_by_name(name)`, `apply_to_party(leader_net_index)`, `answer_application(accept)` | |
| `send_party_leave()` (exists), `kick_member(serial)`, `disband_party()`, `hand_over_party(serial)`, `lock_party(locked)`, `set_loot_mode(mode 0..2)` | leader only |

All party items: package 2d. **The loot mode has no effect on the server today** (`REQUESTS_TRACK_8.md`): show the
setting, do not promise its effect.

## 8. Chat and target

| Item | Content | Pkg |
|---|---|---|
| `chat_received(channel, sender, text, is_system)` (exists) | channels `NORMAL, PARTY, GUILD, RACE, MAP, TRADE, WHISPER, SYSTEM, GM` | 2a |
| `target_changed(info)` (exists) | empty when the target is gone, dead or left behind by a map change | 2a |

## Change list

* Version 1: first publication.
* Addition 1 (package 2c written):
  * `move_item` will **not** come: the server has no message that moves an item inside the bag (missing fact).
  * `split_item(serial, amount)` and `merge_items(from, to, amount)` work on resource stacks; they answer with
    `item_request_result("split" | "merge", code)`.
  * `buffs[].caster_serial` is 0 for now; `caster_name` is filled when the server sends it.
  * `class_changed(serial, class_index)` for the own character comes from `[11, 7]`.
  * A potion does not report its new delay; `potion_delays` is what the server sends at login.
* Addition 2 (1 January 2027; 2b installed, 2c and 2d written; 2d tested with three players on a local server):
  * **Other players:** the target info carries `has_level` and `has_hp`; both are false for a stranger (the server
    sends neither). Do not show the numbers then.
  * **Party:** up to 12 (`party_max` from `[251, 11]`: 12 in wire mode `stat_uncap32`, else 8; lists are never cut).
    `party_members[0]` is always the own entry; its name has no "(YOU)" any more, use `is_self`.
    New notice code `invite_sent` (an invitation by name went out). `refused` carries `{op, code}`, `op` one of
    `leave, kick, disband, leader, lock, loot_mode, invite_by_name`; `code` is -1 when the server gives none.
  * **Loot buttons** (original title bar): values 0, 1, 2 = `set_loot_mode`, packet `[16, 28]`, answered `[16, 29]`.
    Leader only. Native meaning: 0 killer's box, party may take it; 1 leader's; 2 members in turn. The server stores
    the value and does not apply it yet.
  * **Lock button:** `lock_party(bool)`, `[16, 17]` -> `[16, 18]`, leader only. Locked: no invitation, no invitation
    by name, no application and no acceptance goes through. A change of leader opens the lock.
  * **Members' effects** are sent to the party: a list in `[16, 19]` and changes in `[16, 26]`; no end time
    (`ends_at_ms` 0). HP, FP, SP as ratios; level, map and place too.
  * **Apply to a party** needs the target to be in a party already. A game master and a player cannot party (native).
  * **Names of things (2c):** `const DataText = preload("res://scripts/core/data_text.gd")`;
    `DataText.text(table, record_id, field, locale = "en")`, `DataText.record_id(table, number)`,
    `DataText.item_text(table_code, item_index, field = "name")`. The server's item number is the tables'
    `legacy_index`, not the RecordId. Missing gives `""`. The first use of a table takes up to 0.5 s. An export build
    needs `data/text/*` in the include filter.
  * **Text rules:** signals give codes and values. Player and server text (chat, names, GM message) passes unchanged;
    never read it as a key or markup. English sentences still built in the bridge: the chat refusals in
    `packets.rs` (`[2, 4]`, `[2, 12]`, `[2, 100]`); they become codes with the chat store.
  * **Chat encoding:** client and server use UTF-8 on this wire (the server reads it with replacement characters);
    the classic program used code page 1252 for en-ph, so a classic client would show other letters wrongly.
    Limit: 253 bytes, not letters; the client cuts at a whole character. The input field should show the limit.
  * **Names today** (`zs-sim/src/lobby_and_spawn.rs:109`): character 1 to 16 **bytes**; no space, control or
    `' " * % ; \ / , `` `; no `--`; no leading `GM` for players. Unique ignoring ASCII case only; "Il" and "lI" are
    different names. Guild (`guild.rs:351`): under 17 bytes, letters and digits of any alphabet. Letters of other
    alphabets are accepted in both, so look-alike names are possible today: `REQUESTS_TRACK_8.md` 5.
* Addition 3 (1 January 2027; 2c installed, RunId 20270101_090644, tested on a local server):
  * **Correction of Addition 1: the server does store the place of a bag item.** Each item has `client_index`, sent with
    the character at login; `[13, 16]` (list of item serial and place, below 100) changes it, no answer
    (`zs-sim/src/inventory.rs:1057`). The client does not send it yet. Until it does, keep the order on the client,
    **but not by serial: after a login every serial is renumbered to its server slot** (seen).
  * `split_item` takes 1 to amount-1 and needs a free bag place; refused codes 2 (amount) and 3 (no place).
    `merge_items` moves `amount` from the first stack into the second.
  * Talics: index 0 is a real talic (`irtal01`); `talics()` stops only at 15.
  * A refused `use_potion` is not reported yet (`[7, 8]` errors are not turned into `item_request_result`), and the
    count of talics in the bag is not updated by an upgrade. Both come with later packages.
* Addition 4 (1 January 2027; 2d installed, RunId 20270101_092820; package p2d1 written, waiting for the check):
  * `item_request_result("potion", code)` also for a refused potion (0 = used; 25 = refused at full health, seen).
  * `item_request_result("upgrade", code)`: 0 success, 100 nothing happened, 101 the talics are lost, 102 the item is
    destroyed, anything else: nothing was spent. The bag (talic and jewel counts, talics on the item) is updated by
    the client itself, as the server sends only the code.
  * `local_level` follows a level-up. Another player's name plate facts carry `enemy`.
  * `DataText.preload_tables()` is called when a character is chosen; names can be read at any time.
* Addition 5 (1 January 2027; package p2d2, waiting for the check):
  * `ClientSession.send_whisper(name, text) -> bool`: true only if it left the client (name 1 to 16 bytes, in the
    game). `send_chat_message` never sends a line that starts with "/" (system line only); a typed
    `/w name text` is parsed in one place, `ui/chat_guard.gd`, which calls `send_whisper`.
  * `whisper_received(peer, text, outgoing)` comes before the matching `chat_received("WHISPER", ...)`. For the own
    line `peer` is the receiver and `chat_received` shows the sender as "→ name". A game master's whisper too.
  * `whisper_refused(code)`: 0 nobody of that name is in the game, 1 they do not take whispers. Without a listener
    the session writes an English system line. A whisper to the other race arrives at the server's receiver with
    its text removed (the client drops the empty line): the server sends no refusal for it.
  * `answer_party_invite(accept, leader_serial = 0)`, `answer_application(accept, applicant_serial = 0)`: 0 is the
    newest open one. The server keeps only its newest invitation per player; answering an older one does nothing
    there. Open ones are dropped on joining a party, logout and return to the lobby, not on a map change.

## Addition 6 (1 January 2027): social contract, part 1: friends

State: **contract only, no code yet** (the session will not have these members until the friends package is installed;
check with `has_signal` / `has_method`). Server rules read in `zs-sim/src/buddy.rs` (not yet tried live).

* `friends: Array[Dictionary]`: `{serial, name, online: bool, map_index: int, region: int}`. Offline or unknown:
  `map_index` -1. `region` is the map's region number, 255 outside every region. `friends_max: int` = 50.
* `signal friends_updated(list: Array)`.
* `signal friend_requested(info: Dictionary)` `{serial, name}`.
* `signal friend_notice(code: String, info: Dictionary)`, codes and values only: `added {serial, name}`, `declined
  {serial, name}` (to the asker), `removed {serial, name}`, `online {serial, name}`, `offline {serial, name}`,
  `renamed {serial, name, old_name}`, `refused {op: "add"|"answer"|"remove", code: int, name}`.
  Codes: 1 your list is full, 2 already a friend, 3 not found or not in the game (also yourself), 4 their list is
  full, 5 they did not ask (old request), 6 not in your list, 7 other race.
* `add_friend(name: String) -> bool`: true when the request left the client. By name, so no net index is needed; the
  name must match letter case. **The server sends nothing back for a request that went out**: write "request sent"
  only as the client's own word.
* `answer_friend_request(accept: bool, serial: int = 0)`: 0 is the newest open request.
* `remove_friend(serial: int) -> bool`.
* The list is fetched by the core when the character enters the world. Server facts to show honestly: news of online,
  offline and place comes only while both have each other; after a removal the other side keeps the entry and sees it
  as offline; the local test server forgets the lists when it restarts.

## Addition 7 (1 January 2027): social contract, part 2: trade, view equipment, block, mail, guild

State of all: **contract only, no session code yet** (use `has_signal` / `has_method`). Server rules are read from its
source, none tried live. The gdext module has request functions for trade, mail, guild and the block switches, but
their decoders are unproven (the friend list decoder turned out wrong), so the core checks each against the server
before its package. Signals give codes and values only; money and item names come from the existing stores.

### Trade (server: `dtrade.rs`, complete direct trade)
* `trade: Dictionary`, empty without a window: `{peer_serial, peer_name, own: Array, other: Array,
  own_money: {dalant, gold}, other_money: {dalant, gold}, own_locked, other_locked, own_ok, other_ok}`.
  Item entries: `{place, table_code, item_index, amount, upgrade}`.
* `signal trade_requested(info {serial, name, net_index})`, `signal trade_updated()`,
  `signal trade_closed(done: bool, code: int)`, `signal trade_refused(op: String, code: int)`.
* `ask_trade(net_index)`, `answer_trade(accept, serial = 0)`, `trade_put(bag_serial, amount, place)`,
  `trade_take(place)`, `trade_money(unit, amount)` (0 Dalant, 1 gold), `trade_lock()`, `trade_ok()`, `trade_cancel()`.
* Server rules to show: at most 100 units apart on the same map; both must lock before OK; any refused step closes
  the window for both; at most 15 places a side; only the bag and the force box can be offered (no worn items, no bank), unit keys not.
  Ask codes: 1 busy, 2 too far, 3 not possible (here, or this player), 23 own play time, 24 the other's.

### View equipment
* **The server has no such request.** It sends only what everyone sees (`[3,30]`: eight worn model parts with their
  upgrade level, and the face). The wrong face is a known fault (REQUESTS_TRACK_8 section 8). No item names, stats or talics of another player. A window can show looks and upgrade
  levels at most; `view_equipment(net_index)` and `equipment_seen(info)` come only with the players work, and the
  menu entry stays hidden until then.

### Block
* **No block list by name** on the server. Only switches for a whole kind: whisper `[13,31]`, party invite `[13,30]`,
  trade `[13,32]`, guild battle messages `[13,35]`; the server keeps them with the character.
* `blocks: Dictionary {whisper, party, trade, guild_battle: bool}`, `set_block(kind: String, on: bool)`,
  `signal blocks_updated()`. Window words: "Block all whispers", not "Block <player>". The server sends no
  confirmation; whether it sends the stored switches at login is not yet checked (seen in `movement.rs`). The
  trade switch is stored, but the trade ask check does not read it.
* A per-name ignore could only be client-side (hiding lines): owner's choice, not part of this contract.

### Mail (server: `post.rs`)
* `mail: Array` `{place (0..49), from, title, state (0 new, 1 read, 2 delivered), has_item, gold}`,
  `signal mail_updated()`, `signal mail_text(place, info {text, item, gold})`, `signal mail_result(op, code)`.
* `send_mail(name, title, text, bag_serial, amount, gold)`, `open_mail(place)`, `take_mail(place)`,
  `delete_mail(place)`. The core asks for the list once per login; the server ignores a second request.
* 50 places; fee 5 gold per mail; gold and one item, no Dalant; the receiver may be offline. Deleting a mail that
  still holds an item or gold destroys them (ask first). Codes: 2 not exchangeable, 3 item, 4 gold, 5 amount,
  6 locked item, 8 not now, 9 no such receiver, 10 their box is full, 11 no such mail, 12 nothing attached,
  13 other race, 14 bag full, 15 gold limit, 17 play time. There is no send-back of mail.

### Guild (server: `guild.rs`, the fullest part; several windows)
* `guild: Dictionary` (empty without one), `guild_members: Array`, `signal guild_updated()`,
  `signal guild_invited` does not exist: **players apply to a guild, the leaders accept**; there is no invite.
* First window set: `guild_list(page)` (server gives it to the race leader only: do not offer it to others),
  `apply_guild(name)`, `cancel_guild_apply()`, `accept_guild(serial, accept)`, `leave_guild()`,
  `found_guild(name)`, `give_guild_money(dalant, gold)`.
* Server rules: only a party leader founds a guild, with the party as founders (2 members, 8 in release mode; codes
  from `guild_founders`), and it costs 24,000,000 Dalant; 50 members; 32 open applications; 3 committee members. Votes
  (master election), master orders, honour guilds, ranks and guild battle are later parts of this contract.

## Addition 8 (1 January 2027): package B (wave F3): NPC shop, exchange, bank, auction

State: **contract only** (use `has_signal` / `has_method`). **Full Tier-1 verified wire, Rust `systems/*`, store/layer, testworld, and server-gap specification:** see [CONTRACT_ECONOMY_SHOP_BANK_AH.md](./CONTRACT_ECONOMY_SHOP_BANK_AH.md) (verified `2027-01-02` against live `zs-sim` / `zs-protocol`; supersedes the high-level sketch below where they differ). Server rules read in `item_store.rs`, `store_and_trunk.rs`, `trunk.rs`, `auction.rs`; none tried live. Signals give codes and values; item names come from `DataText`, prices from the shop data. The server checks that the player stands within 100 units of the NPC.

Also, by the lead's decision: **Ignore** (a per-name list, client side only, saved on this PC for each character,
hides that player's chat lines, whispers and invitations) is [T7-3]'s; the core adds nothing, the names come with the
existing signals. It is not the server's "block".

### NPC shop and exchange
* `shop: Dictionary` (empty when closed): `{npc_serial, goods: Array of {table_code, item_index}, limited: Dictionary
  key "table:index" -> left}`, `signal shop_updated()`, `signal shop_result(op, code)` with op `buy`, `sell`, `exchange`.
* `open_shop(npc_serial)`, `close_shop()`, `buy(list: Array of {table_code, item_index, amount})`,
  `sell(list: Array of {bag_serial, amount})`, `exchange(to_gold: bool, amount)`.
* Money limits: 2,000,000,000 Dalant, 500,000 gold. The bag and money change only by the server's answer.

### Bank (account bank, with its own password)
* `bank: Dictionary` (empty until opened): `{items: Array {place, table_code, item_index, amount, upgrade}, dalant,
  gold, pages}`, `bank_state: int` (0 opening is free, 1 must pay, 2 has a bank), `signal bank_updated()`,
  `signal bank_result(op, code)`.
* `ask_bank_state()`, `create_bank(password, hint, hint_answer)`, `open_bank(password)`, `close_bank()`,
  `bank_deposit(bag_serial, amount, place)`, `bank_withdraw(place, amount)`, `bank_move(from, to)`,
  `bank_money(dalant, gold, deposit: bool)`, `extend_bank()`, `change_bank_password(old, new)`,
  `ask_bank_hint()`, `answer_bank_hint(answer)`.
* **The client never stores or logs a bank password**; the window keeps it only while the field is open.
* Costs: opening 100,000 Dalant (when not free), one extension 500,000. Codes: 1 password, 2 no bank, 3 password
  length, 4 full size, 5 already exists, 6 money, 7 amount, 8 no room, 9 no item, 10 locked, 11 not a stack, 12 other
  item, 13 too far, 14 not open, 15 hint answer, 17 race, 18 cannot be stored, 19 character limit, 20 bank limit,
  21 money input, 23 expired, 44 worn item (take it off first).

### Auction (unmanned trader)
* `auction: Dictionary`: `{page, pages, rows: Array (10 a page) {serial, table_code, item_index, amount, upgrade,
  price, seller, hours_left}, own: Array, tax_rate}`, `signal auction_updated()`, `signal auction_result(op, code)`,
  `signal auction_sold(info)`.
* `auction_search(query: Dictionary, page)`, `auction_list(bag_serial, amount, price)`,
  `auction_set_price(serial, price)`, `auction_withdraw(serial)`, `auction_buy(serial)`, `auction_relist(serial, price)`.
  The query's fields are fixed with the package, after its packet is checked.
* Rules: an offer runs 72 hours; price up to 2,000,000,000; a listed item **stays in the seller's bag, locked**, and
  leaves it when sold (at the next login if the seller is away). Codes (first set): 2 too far, 3 not tradeable,
  6 your list is full, 8 not found, 15 locked item, 22 price, 39 own offer, 40 already sold, 42 bag full, 43 not
  enough money.

## Addition 9 (2027-01-01, package p2f): friends and block switches as built

* Addition 6 is built as written. The members now live in `core/layers/friends_layer.gd`; callers still use `ClientSession`.
* The server keeps the four block switches with the character but never tells them. The client keeps its own copy per
  character (`user://blocks.cfg`) and sends it again on entering the world. A switch set on another PC is not shown.
* The trade switch has no effect on our server (REQUESTS_TRACK_8 §9); guild battle is not yet provable.

## Addition 10 (2027-01-01, package p2g): trade as built (installed 20270101_145109)

* Addition 7's names. `trade.own` entries also have `bag_serial`. `trade_requested(info {serial, name, net_index})`.
* `trade_closed(done, code)`: done = true, code 0. Not done: 0 you cancelled, 1 the other cancelled (also logout or map
  change), 2 the server closed it (a refused step; it sends no reason).
* A request the rules forbid (place taken, item offered twice, change after own lock, OK before both locked) is not
  sent; `trade_put` and friends may still return true for it. The window only changes with the server's answer.

## Addition 11 (2027-01-01): package C, part 1: skills, forces, buffs (planned, package p2h)

Own system `skills` (one file each: `systems/skills.rs`, `skills_store.gd`, `skills_layer.gd`). Nothing changes on
screen until the server answers.

**What the character has.** Level and EXP as today; `ClientSession.stats.skill[48] / force[24] / weapon_mastery` (use
counts); forces are the items of the force box (`bag_items` of storage 3, with their `serial`); skills and class skills
come from the data tables, and the server refuses what mastery, class, race or grade do not allow.

**Requests** (false when not sent): `use_skill(index, target_ref = self)`, `use_class_skill(index, target_ref = self)`,
`use_force(force_serial, target_ref = self)`, `cancel_buff(code)`. A ref is `{kind, serial, net_index}`. The server has
no cast on a ground place. Attacking skills and forces stay on the attack requests that exist.

**Signals**
* `cast_answered({source, index, err, reason, target})`: source "skill" | "class_skill" | "force". `err` 0 = done.
  `reason` (a code, the words are the window's): no_force, no_target, mastery, race, target, gauge, sealed, no_effect,
  delay, immune, weaker, running, not_receivable, riding, class_skill, class, locked, town, potion_effect, no_cloak,
  stunned, invisible, self_destruct, flying, grade, same_effect, failed, other. (The server uses 7, 13 and 21 twice:
  sealed also = too many curses; not_receivable also = combat mode; potion_effect also = skill disabled.)
* `cast_seen({source, index, level, performer, target, ok})`: another player's cast (`[17, 3/6/9]`).
* `buffs_changed(buffs)`, `ClientSession.buffs`: `{code, level, ends_at_ms}` from `[17, 10/11/24/25]`.
* `cancel_buff` has no answer of its own: the buff's removal is the answer, none means refused.
* HP, FP, SP after a cast come from the server (`vitals_changed`).

**Cooldown and cost** are not sent by the server. The delay and the gauge cost come from the data tables and are only
for the display (grey button, numbers); the server decides, and `delay` or `gauge` is its answer.

**For [T7-2] (effects):** start = `cast_answered` with err 0 (own) or `cast_seen` (others): which (source + index +
level), who, on whom. There is no separate hit time: for a buff or heal it is the same moment (play the flight from
the data or a fixed time); damage of attacking skills arrives in `combat_resolved` as today.
**For [T7-3] (window, bar):** the lists above, `reason` for the text, `buffs` with `ends_at_ms`.

## Addition 12 (2027-01-01, package p2h): as built (not installed yet)

* Addition 11's requests and signals. While a cast has no answer, the same one is not sent again (3 seconds).
* `reason` of the numbers the server uses twice: `sealed_or_too_many_curses`, `not_receivable_or_combat_mode`,
  `potion_effect_or_disabled`. 29 to 31: `resists`.
* Buffs: the server sends the running ones again at every world entry (login, map change); at death it drops all
  without a message, so the client clears them then.
* A player (no GM grade from the server) in the world: no sample slots 3, 5, 7, 8; `%` lines only go to the server;
  no local spawns, animus, crowd test or upgrade preview. `ClientSession.may_show_local()` is the test for it.
  `is_gm_account()` now trusts only the server's grade, not a `!` in the account name.
