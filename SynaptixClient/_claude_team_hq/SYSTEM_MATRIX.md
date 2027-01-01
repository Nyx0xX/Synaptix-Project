# System matrix

[T7-4], 1 January 2027, first complete version. Reading only: nothing was run, installed or connected.
Built from the code at commit 353e715 plus the installed packages (map transition, core wave5, UI wave5 files as
found). Rows are in `matrix/<system>.md`, one file per system. The party rules are at the top of `matrix/party.md`.

## Counts

| System | File | Actions | missing | decoded | decoded, WRONG | wired | tested | live | Server-only messages | of which missing |
|---|---|---|---|---|---|---|---|---|---|---|
| Account and character | `matrix/character.md` | 41 | 16 | 11 | 0 | 3 | 2 | 9 | 39 | 14 |
| Movement, maps, recall, ship | `matrix/movement_maps.md` | 17 | 11 | 2 | 0 | 0 | 0 | 4 | 42 | 27 |
| Combat, target, death | `matrix/combat.md` | 11 | 7 | 0 | 0 | 0 | 0 | 4 | 24 | 15 |
| Skills, forces, buffs | `matrix/skills_buffs.md` | 3 | 0 | 0 | 0 | 1 | 2 | 0 | 19 | 15 |
| Loot | `matrix/loot.md` | 1 | 0 | 0 | 0 | 0 | 0 | 1 | 3 | 1 |
| Items | `matrix/items.md` | 18 | 13 | 1 | 0 | 0 | 4 | 0 | 10 | 7 |
| Equipment | `matrix/equipment.md` | 3 | 0 | 1 | 0 | 0 | 2 | 0 | 0 | 0 |
| Upgrade and talics | `matrix/upgrade.md` | 5 | 4 | 0 | 0 | 0 | 1 | 0 | 0 | 0 |
| Crafting | `matrix/crafting.md` | 4 | 3 | 1 | 0 | 0 | 0 | 0 | 3 | 3 |
| NPC shop and exchange | `matrix/npc_shop_bank.md` | 6 | 1 | 5 | 0 | 0 | 0 | 0 | 6 | 3 |
| Bank | `matrix/bank.md` | 14 | 10 | 4 | 0 | 0 | 0 | 0 | 0 | 0 |
| Trade | `matrix/trade.md` | 8 | 0 | 0 | 0 | 1 | 7 | 0 | 5 | 0 |
| Mail | `matrix/mail.md` | 6 | 4 | 2 | 0 | 0 | 0 | 0 | 4 | 0 |
| Auction | `matrix/auction.md` | 7 | 2 | 5 | 0 | 0 | 0 | 0 | 11 | 9 |
| Cash shop | `matrix/cash_shop.md` | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 5 | 5 |
| Chat | `matrix/chat.md` | 23 | 13 | 1 | 2 | 2 | 5 | 0 | 10 | 7 |
| Other players | `matrix/other_players.md` | 1 | 0 | 0 | 0 | 0 | 1 | 0 | 8 | 7 |
| Party | `matrix/party.md` | 15 | 3 | 0 | 0 | 0 | 12 | 0 | 16 | 14 |
| Guild and guild battle | `matrix/guild.md` | 30 | 20 | 10 | 0 | 0 | 0 | 0 | 58 | 0 |
| Buddies | `matrix/buddies.md` | 4 | 0 | 0 | 0 | 1 | 3 | 0 | 6 | 0 |
| Quests | `matrix/quests.md` | 8 | 3 | 5 | 0 | 0 | 0 | 0 | 13 | 0 |
| Mining | `matrix/mining.md` | 23 | 19 | 4 | 0 | 0 | 0 | 0 | 16 | 15 |
| Animus | `matrix/animus.md` | 4 | 0 | 4 | 0 | 0 | 0 | 0 | 8 | 8 |
| MAU | `matrix/mau.md` | 11 | 6 | 5 | 0 | 0 | 0 | 0 | 8 | 7 |
| Siege mode | `matrix/siege.md` | 2 | 0 | 2 | 0 | 0 | 0 | 0 | 2 | 2 |
| Towers and traps | `matrix/towers_traps.md` | 4 | 0 | 4 | 0 | 0 | 0 | 0 | 7 | 7 |
| PvP, ranks, Archon, council, votes | `matrix/pvp_council.md` | 18 | 13 | 5 | 0 | 0 | 0 | 0 | 24 | 21 |
| Chip War and nuclear | `matrix/war.md` | 3 | 2 | 1 | 0 | 0 | 0 | 0 | 35 | 35 |
| Dungeons | `matrix/dungeons.md` | 5 | 1 | 4 | 0 | 0 | 0 | 0 | 23 | 22 |
| Notices and events | `matrix/events.md` | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 21 | 15 |
| **Total** | | **298** | **154** | **77** | **2** | **8** | **39** | **18** | **426** | **259** |

* **Actions**: the 298 client requests of the original protocol. 297 have a server handler; `[12, 23]` (PC room coupon) has none.
* **All 676 server messages** by state: wired 51, decoded 169, missing 405, the server does not send 51.
  247 of them are the answers of a request and are listed inside its row; the other 429 have their own rows.
* **Player actions by state:** live 18, tested 39 (local server), not yet proven 241 (of 298).

## How to read the states, and their limits

| State | Meaning here |
|---|---|
| missing | The client cannot send it (no builder or bridge function) |
| decoded | The bridge can send or read it, but no script uses it, or no answer reaches the screen |
| decoded, WRONG | The screen sends a different packet than the action needs |
| wired | A script sends it and an answer is decoded and handled. **Not proven to work** |
| live | The owner has seen it work (login, characters, walking, gates, basic combat, loot, revival) |

The states were derived by a script from the sources (opcode → server handler → gdext → GDScript), with manual
corrections for chat, login downloads and party. A `wired` row still needs its seven-point test. For server messages
of guild, buddy, quest and trade, "decoded" means a generic event that keeps only a code, no fields.
"Native source" is the line in the decompiled original server named by the contract. The column "Icon, sound,
effect" waits for the inventories of [T7-2], [T7-3] and [T7-5]. "Site not found" means the script did not find the
line that sends it; the contract says the server does send it.

## Requests with a wrong layout

**Rechecked: none of the 127 requests the bridge can build has a wrong field layout.** The list of about 18 in
`GODOT_CLIENT_GUIDE.md` section 6 is out of date: those builders were fixed. What is wrong today is the **packet number
of three chat channels**, plus small points:

| Where | Problem | Must be |
|---|---|---|
| `client_session.gd` send_chat_message, PARTY | sends `[2, 3]` (whisper layout) | `[2, 5]` |
| same, GUILD | sends `[2, 4]` (a server message) | `[2, 99]` with the guild serial (`send_guild_chat` exists) |
| same, TRADE | sends `[2, 13]` (guild recruit shout) | `[2, 20]` (258 B: look at the layout) |
| `build_chat_text_request` | a text of 254 bytes or more is refused or lost | cut at 253 bytes |
| `[4, 1]` | the bridge sends 26 B; the server reads 22 and ignores the rest | works; `stat_uncap` speed byte is not used |
| `[17, 1]` force as buff | always sends "no item to consume" | forces that use an item need the item serials |

Not checked: the layouts against a running server.

## Findings that change the plan

1. **Party loot rules do nothing on the server** (request for Track 8, details in `matrix/party.md`).
2. **The client drops every party message except `[16, 19]`**: an invited player never sees the invitation.
3. The bridge has 142 functions; many have no caller in any script (equip, potion, drop, mail, auction, guild,
   bank, trade, quests, towers, MAU, animus): the work there is screen and event fields, not packets.
4. Guild, buddy, quest and trade answers are reduced to one code. Their fields must be decoded before any window.
5. `send_party_invite` writes developer text with the packet number into the player's chat.
6. `zoneserver.dev.toml` runs wire mode `vanilla415`; the live server uses `stat_uncap32` (party size 12 instead of 8,
   wide HP and damage). Tests must use the live mode.

## The 20 rows that open the most other rows

| # | Row | Why it comes first | Owner |
|---|---|---|---|
| 1 | Bag list `[3, 5]`/`[3, 6]` on screen, with names and icons | equipment, shop, bank, trade, mail, auction, crafting, upgrade, mining | T7-3 (decode exists) |
| 2 | Refusal codes to readable messages (shared table) | point 5 of "tested" for every row | T7-4, T7-3 |
| 3 | Other players' look `[3, 30]` → `[3, 31]`, `[3, 32]` and their names | party, trade, guild, buddies, PvP, whisper | T7-4, T7-5 |
| 4 | Select a target `[13, 26]`/`[13, 27]`, HP `[13, 29]` | party invite, trade, buffs on others, buddy add, attack feedback | T7-4 |
| 5 | Equip from the bag `[7, 9]` → `[7, 10]` | gear, class rules, looks, stats | T7-3 |
| 6 | Use a potion `[7, 7]` → `[7, 8]` with delays `[3, 60]` | every fight | T7-3, T7-4 |
| 7 | Move, split and merge items `[13, 16]`, `[13, 6]`, `[13, 8]` | bag, bank, trade, mail, shop amounts | T7-4, T7-3 |
| 8 | Mastery and stats `[3, 8]`, `[11, x]` | skill unlocks, equip rules, level up | T7-4 |
| 9 | Skill and force list with correct `skill_id` in the hotbar | all skills, buffs, class change | T7-4, T7-3 |
| 10 | Buffs with time left (`[17, x]` informs) | every skill, potion and force | T7-4 |
| 11 | Hotbars saved on the server `[3, 45]`, `[13, 17]` | keeps layout after login | T7-4, T7-3 |
| 12 | NPC talk and shop `[12, 8]`, `[12, 1]`, `[12, 4]` | shop, repair, bank door, quests, class change | T7-3 |
| 13 | Party invite question `[16, 2]` and answer `[16, 3]` | the whole party system | T7-4, T7-3 |
| 14 | Party member list and changes `[16, 7]`-`[16, 24]` | frames, map marks, loot, shared EXP | T7-4, T7-3 |
| 15 | Confirm dialog and amount dialog (shared parts) | trade, bank, mail, shop, drop, guild | T7-3 |
| 16 | Guild download with real fields `[27, 5]` | 30 guild actions | T7-4 |
| 17 | Quest list and updates `[3, 12]`, `[24, x]` fields | journal, NPC marks, rewards | T7-4 |
| 18 | Trade events with fields `[18, x]` | 8 trade actions | T7-4 |
| 19 | Bank open `[34, 3]` with its contents | 14 bank actions | T7-4 |
| 20 | Map-change and login reset of all of the above | point 6 of "tested" | T7-4 |

## Contract proposal for waves F1 and F2

Rules: gdext sends typed events through `poll_events_json`; `ClientSession` keeps the state and emits one signal per
subject; windows only read the state and call `ClientSession`. Nothing changes on screen before the answer.
Field names keep the ones in use (`serial`, `table_code`, `item_index`). New fields are added, none renamed.

### F1: my character and items

| Event / signal | Fields | From |
|---|---|---|
| `bag_changed` (exists) | `serial, table_code, item_index, slot, amount, upgrade`; add `page, locked, expire_at` | `[3, 6]`, `[7, x]`, `[13, 16]` |
| `equipment_changed` (exists) | `serial, part, table_code, item_index, upgrade, amount` | `[3, 4]`, `[7, 10]`, `[7, 14]` |
| `item_request_result` (exists) | add `request, code, serial` for every item request | all item answers |
| `vitals_changed`, `exp_changed`, `level_changed`, `currency_changed` (exist) | add `dp, max_dp, action_points` | `[11, x]` |
| `mastery_changed` (new) | `list of {kind, index, value}, attack_min, attack_max, defence` | `[3, 8]`, `[11, 7]` |
| `skills_changed` (new) | `{skill_id, edf_index, name, level, learned, cooldown_ms}` | mastery + `Skill.dat` |
| `forces_changed` (exists) | `serial, force_index, exp`; add `level, cooldown_ms` | `[3, 10]` |
| `buffs_changed` (new) | `{kind, effect_code, level, ends_at_ms, source}` | `[17, x]` |
| `potion_delays_changed` (new) | `{class, ready_at_ms}` | `[3, 60]`, `[7, 8]` |
| `links_changed` (new) | `{board, slot, code, value}` | `[3, 45]`, `[13, 17]` |
| `refused` (new) | `op: [type, sub], code` → text from one table | every refusal |

### F2: other players

| Event / signal | Fields | From |
|---|---|---|
| `player_seen` (new) | `serial, net_index, race_code, equip_ver, state_bits, position, color` | `[4, 9]`, `[4, 21]`, `[3, 36]` |
| `player_appearance` (new), answer to our `[3, 30]` | `serial, name, guild_serial, face, hair, parts[8] {part_index, level}, unit_parts[6], user_grade, honor_rank` | `[3, 31]` |
| `player_changed` (new) | `serial, part, item_index, upgrade` or `state_bits` | `[3, 32]`, `[3, 34]`-`[3, 36]`, `[3, 61]` |
| `player_left` | `serial` | `[3, 22]`, `[3, 39]` |
| `target_changed` (exists) | add `kind, net_index, serial, hp_ratio, effects` | `[13, 27]`, `[13, 29]`, `[13, 100]` |
| `party_invited` (new) | `leader_index, leader_serial, leader_name, by_name` | `[16, 2]`, `[16, 33]` |
| `party_applied` (new) | `applicant_index, applicant_serial` | `[16, 5]` |
| `party_changed` (new, replaces `party_updated`) | `members[] {serial, net_index, name, is_leader, level, hp, fp, sp (0..1), map, x, z, buffs[]}, loot_mode, locked, max_size` | `[16, 7]`-`[16, 29]`, `[251, 11]` |
| `party_loot_taken` (new) | `taker_serial, table_code, item_index, amount` | `[16, 30]` |
| `chat_received` (exists) | add `channel_code, sender_serial, race, pvp_grade` | `[2, x]` |
| `buddies_changed`, `guild_changed`, `trade_changed` (new) | fields per contract file when F2 reaches them | `[31, x]`, `[27, x]`, `[18, x]` |

[T7-3] owns the windows and shared item parts, [T7-5] bodies and looks of other players (input:
`player_appearance`), [T7-4] every decoder, `ClientSession` state and signals. The client asks `[3, 30]` once for a
serial or a new `equip_ver`. `[3, 31]` carries the name and the guild serial, **no class and no level**: where another
player's class and level come from (target or party messages) is still to be settled.
