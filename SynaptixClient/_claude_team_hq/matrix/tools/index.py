import json
S=r'D:\Apps\ClaudeTemp\claude\s\161217845111\scratchpad\matrix'
HQ=r'D:\Coding Zone\Synaptix_Project\SynaptixClient\_claude_team_hq'
s=json.load(open(S+r'\sum.json'))
a=s['allS']
idx=f'''# System matrix

[T7-4], 1 January 2027, first complete version. Reading only: nothing was run, installed or connected.
Built from the code at commit 353e715 plus the installed packages (map transition, core wave5, UI wave5 files as
found). Rows are in `matrix/<system>.md`, one file per system. The party rules are at the top of `matrix/party.md`.

## Counts

{s['table']}

* **Actions**: the 298 client requests of the original protocol. 297 have a server handler; `[12, 23]` (PC room coupon) has none.
* **All 676 server messages** by state: wired {a.get('wired',0)}, decoded {a.get('decoded',0)}, missing {a.get('missing',0)}, the server does not send {a.get('server does not send',0)}.
  {s['paired']} of them are the answers of a request and are listed inside its row; the other {676-s['paired']} have their own rows.
* **Tested: 0.** No local server test has been done yet.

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
| `mastery_changed` (new) | `list of {{kind, index, value}}, attack_min, attack_max, defence` | `[3, 8]`, `[11, 7]` |
| `skills_changed` (new) | `{{skill_id, edf_index, name, level, learned, cooldown_ms}}` | mastery + `Skill.dat` |
| `forces_changed` (exists) | `serial, force_index, exp`; add `level, cooldown_ms` | `[3, 10]` |
| `buffs_changed` (new) | `{{kind, effect_code, level, ends_at_ms, source}}` | `[17, x]` |
| `potion_delays_changed` (new) | `{{class, ready_at_ms}}` | `[3, 60]`, `[7, 8]` |
| `links_changed` (new) | `{{board, slot, code, value}}` | `[3, 45]`, `[13, 17]` |
| `refused` (new) | `op: [type, sub], code` → text from one table | every refusal |

### F2: other players

| Event / signal | Fields | From |
|---|---|---|
| `player_appeared` (new) | `serial, net_index, name, race_sex, class_code, level, base_shape, equip[8] {{item_index, upgrade}}, guild_serial, guild_name, title_grade, pvp_grade, state_bits, position` | `[3, 30]` → `[3, 31]` |
| `player_changed` (new) | `serial, part, item_index, upgrade` or `state_bits` | `[3, 32]`, `[3, 34]`-`[3, 36]`, `[3, 61]` |
| `player_left` | `serial` | `[3, 22]`, `[3, 39]` |
| `target_changed` (exists) | add `kind, net_index, serial, hp_ratio, effects` | `[13, 27]`, `[13, 29]`, `[13, 100]` |
| `party_invited` (new) | `leader_index, leader_serial, leader_name, by_name` | `[16, 2]`, `[16, 33]` |
| `party_applied` (new) | `applicant_index, applicant_serial` | `[16, 5]` |
| `party_changed` (new, replaces `party_updated`) | `members[] {{serial, net_index, name, is_leader, level, hp, fp, sp (0..1), map, x, z, buffs[]}}, loot_mode, locked, max_size` | `[16, 7]`-`[16, 29]`, `[251, 11]` |
| `party_loot_taken` (new) | `taker_serial, table_code, item_index, amount` | `[16, 30]` |
| `chat_received` (exists) | add `channel_code, sender_serial, race, pvp_grade` | `[2, x]` |
| `buddies_changed`, `guild_changed`, `trade_changed` (new) | fields per contract file when F2 reaches them | `[31, x]`, `[27, x]`, `[18, x]` |

[T7-3] owns the windows and shared item parts, [T7-5] bodies and looks of other players (input: `player_appeared`),
[T7-4] every decoder, `ClientSession` state and signals. Names of other players need `[3, 31]` decoded first: check its
68 bytes for the name; if it carries none, the source of names is a missing fact to settle before F2.
'''
open(HQ+r'\SYSTEM_MATRIX.md','w',encoding='utf-8').write(idx)

party='''## Party rules, from the server code

Paths: `SynaptixZoneServer/crates/zs-sim/src/`. "Original" is the decompiled 4.15 ZoneServer in `Materials/`.

| Topic | What the server does now | Where | Client today |
|---|---|---|---|
| Size | 8 members, 12 in `stat_uncap32` | party.rs:118 | window says `x / 8` |
| Who can join | same race, GM only with GM, not already in a party, party not locked, level gap at most 10 (a charm widens it) | party.rs:164, 172 | - |
| Invite the target | both on the same map, alive; only the leader (or a player without party) | party.rs:201 | sends; the other side never sees it |
| Answer | must match the pending invitation. There is no refuse packet in `[16, 3]`: not answering is the refusal | party.rs:322 | no dialog |
| Ask to join | to a leader; leader gets `[16, 5]` and answers `[16, 6]`, same map | party.rs:367, 399 | none |
| Invite by name | same race, any map; refusal codes 1 no such name, 2 other race, 3 not able, 4 already in a party, 5 level, 6 blocks invites, 7 locked, 8 not leader, 10 refused | party.rs:28-40, 615, 642, 700 | function only |
| Leave | `[16, 10]`; a party of two dissolves | party.rs:431, 461 | empties its own list without waiting for the answer |
| Remove, hand over, disband, lock | leader only; `0xFF` or serial -1 = refused. Hand-over puts the new leader first and unlocks | party.rs:513-590 | functions, no buttons |
| Loot rule | leader only, values 0 to 2; all members get `[16, 29]` | party.rs:592 | function only |
| **Effect of the loot rule** | **none.** The value is stored and sent, no drop code reads it | only party.rs | - |
| Drop owner | the player (or party member) with the highest total damage on the monster; all boxes of that kill are that player's | monster.rs:1034, monster_ai.rs:625 | - |
| Who may pick up | the owner only, for 20 s (400 ticks); then anyone. A party member is refused with code 5 like a stranger. War chips have their own rule | upgrade_and_loot.rs:29, 211, 528 | click or X, walks to the box |
| When it becomes free | after 20 s the server sends `[7, 1]`; the box is gone after 120 s | upgrade_and_loot.rs:30, 328 | [T7-4] check that `[7, 1]` is shown: it is not decoded |
| Range and pace of pick-up | 10 m, 8 ticks between two takes; codes 4 gone, 5 not yours, 6 too far, 8 not takeable, 9 too fast, 11 bag full, 16 play time | upgrade_and_loot.rs:528-690 | codes partly |
| Loot notice | members get `[16, 30]` when the taker and the owner are in the party | informs.rs:90 | dropped |
| Shared EXP | kill part (30 % of the monster's EXP) times 1.0 / 1.1 / 1.5 / 2.0 / 2.5 / 3.0 / 3.5 / 4.5 by members near (54 m east and north, 10 m height), split by level, +/- 5 % per level against the next best. The damage part (70 %) goes only to who hits. `[11, 30]` tells the share | growth.rs:43, 393, 461, 1223 | - |
| Quests | kill and item counts also go to members near | quest.rs:681 | - |
| Member health, level, place | `[16, 19]` at join; then `[16, 20..22]` when a gauge moves by more than 5 %, `[16, 23]` level, `[16, 24]` place on new sector or map, `[16, 26]` effects | party.rs:59-101, 923-968 | only `[16, 19]`; HP never updates after joining |
| Names | `[16, 7]` gives serial, index and name of the others; `[16, 8]` of a joiner | party.rs:245 | dropped: members show as `MEMBER #serial` |
| Logout or lost connection | removed, others get `[16, 10]` with "left the world"; if the leader, `[16, 16]` names the next | lobby_and_spawn.rs:225, party.rs:461 | dropped |
| Death | stays in the party. A dead player cannot invite, apply or accept | party.rs:126 | - |
| Map change | stays in the party; only the place is sent again | party.rs:938 | - |

### Differences from the original (requests for Track 8)

1. **Loot rule.** Original (`CPartyPlayer::GetLootAuthor`, line 49019; used at 145441): mode 0 = the box belongs to
   the killer **and any party member may take it** (`bPartyShare`), 1 = the leader gets every box, 2 = members in turn
   (`SetNextLootAuthor`, called at 145359). Ours: always mode-less, only the top damage dealer.
2. **Take right.** Original `CItemBox::IsTakeRight` lets a member of the same party take a shared box at once. Ours
   (upgrade_and_loot.rs:211) checks only the owner serial and the timer.
3. Check with Track 8 whether the original also gives kill EXP to members who did not hit (ours does) before
   changing anything there: **not checked here**.

Not checked: whether a refused invitation is told to the leader in the original; the item cost of an invitation by
name (off in the stock settings, party.rs:3).

'''
p=HQ+r'\matrix\party.md'; t=open(p,encoding='utf-8').read()
if '## Party rules' not in t:
    t=t.replace('## Player actions',party+'## Player actions',1); open(p,'w',encoding='utf-8').write(t)
world='''# Local test world on this PC: plan only, nothing was started

[T7-4], 1 January 2027. Needs the owner's yes to section 3 (B) of `FULL_GAME_PLAN.md`.

## What exists

| Part | State |
|---|---|
| Login service `SynaptixAuthServer` (`synaptix-authd`) | source present, **no built program**; has `--mock-db` with built-in test accounts (names in its README) |
| Game server `synaptix-zoned` | source present, **no built program** on this PC |
| `zoneserver.dev.toml` | binds 127.0.0.1 only (27780, 29000, 10005, 28180), tables from `RFO_AoP_415/.../RF_Bin` (read), `dev_mock_bypass`, may fall back to memory if the database is off; wire mode `vanilla415` |
| PostgreSQL 17 | installed in `D:\\Apps\\PostgreSQL\\17`, not running |
| `zs-seed` | resets and seeds `dev_*` accounts: three races, a Bellato party pair, a guild, filled bags; password given at run time |
| `zs-bot` | headless client on our own `synaptix-protocol`; logs in and spawns. `zs-bot checklist` plays three accounts against the server code **without a server or network** |
| `scripts/dev-start.ps1` | starts login and zone server |
| Disk | 38 GB free on D: (a release build of both servers takes several GB) |

## Steps

1. Copy `SynaptixZoneServer/` and `SynaptixAuthServer/` (without `target`) to a test folder outside the repo, so
   nothing is written into Track 8's folders. Build with one job.
2. Own config there: wire mode `stat_uncap32` like live, loopback only, fresh log folder. `synaptix-zoned` runs with
   `--dev-mock-license` (approved per test only: ask).
3. **Phase A, no database:** `synaptix-authd --mock-db` and the in-memory store. Enough for login, movement, combat,
   party, chat, trade. Characters are lost at each stop.
4. **Phase B, database:** own PostgreSQL cluster on another port (for example 5433), database `synaptix_test`, made by
   `initdb` in the test folder; never the existing data folder. Password generated per run, kept only in the
   environment of that run. Then `zs-seed` for the three accounts, and the same accounts on the login service.
5. Client under test: a copy of the client that points at 127.0.0.1:10001 and logs in with a test account (the
   login screen takes the generated password by script, never written to a file).
6. Second and third player: **missing.** `zs-bot` cannot invite, answer, trade or chat on command. Needed: a small
   program in our own folder on `synaptix-protocol` that logs in and takes commands from a script (invite, accept,
   leave, loot rule, walk, attack, pick up, trade, chat) and writes every received packet to a log.
7. Stop both servers and the database after each test; delete the test database folder when done.

## First run, to prove the world

Login → character list → enter → walk → kill → pick up; then two bots: invite → accept → kill → loot → EXP shares →
leave → logout while leader. Compare with `matrix/party.md`.

## Missing or open

* Whether the dev login service and the zone server accept each other with sample settings (world registration, keys):
  **not tried**. Configuration files with secrets were not read or printed.
* Whether `--mock-db` accounts can have GM rights and prepared characters: not checked.
* Data: with the in-memory store the seeded bags do not exist; items must come from GM commands.
'''
open(HQ+r'\TEST_WORLD.md','w',encoding='utf-8').write(world)
