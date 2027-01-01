# Full game plan: every native system playable in the new client

Written by [T7-0] Client Lead, 1 January 2027. **Status: approved.** On 1 January 2027 the owner answered "Ya, boleh" to the permissions in section 3.

This plan follows `END_TO_END_PLAN.md` (team, file ownership) and Milestone B of `Docs/PROJECT_ROADMAP_100_PLAYABLE.md`. Where they differ, this file wins for the client team.

## 1. Goal

**The owner's words:** "aku mau kamu mengontrol dan handle semuanya, termasuk buat rencananya, agar gamenya beneran full end to end, sesuai native", "super lengkap", "UI windownya, Vfx, aset, itu pakai data asli", and "aku tes kalau sudah 100% diimplementasikan".

So a player can do in the new client everything that the live server supports, with original data, icons and rules, and our own modern look.

**100% means:** every row of the system matrix (section 4) is either *tested*, or carries a written reason why it waits for the owner, Track 8, Track 2 or Astra. Nothing is left out silently. It does not mean "proven on the live server"; only the owner's test can show that.

## 2. What we start from

- **The server is ahead.** Track 8 reports 297 of 298 client requests handled and 620 of 669 server messages, with party, guild, trade, bank, mail, auction, crafting, quests, MAU, animus, towers, dungeons and Chip War in `SynaptixZoneServer/crates/zs-sim/src/`.
- **The client core works live:** login, characters, walking, gates, basic combat, loot, death, revival, radar, map, NPC names.
- **The client lacks the rest:** the bag still shows sample data, other players are `COLONIST #n`, there are no item pictures, and most windows are missing or not connected.
- **Assets are converted,** but 0 of 3,994 converted effect models are played in the game today. 12,467 effect slots are ready; 70 wait for Astra.

## 3. What the owner approved ("Ya, boleh", 1 January 2027)

While the owner is away, the team may do this **without asking each time**:

| # | Allowed | Limits |
|---|---|---|
| A | Install client packages into `SynaptixClient/` on the owner's PC | Only after tests in a copy, one at a time, with backup, RunId and rehearsed undo. All are listed for the owner |
| B | Run a **local** server and login service on this PC for tests | Only on `127.0.0.1`, with a separate test database, generated test accounts and `--dev-mock-license`. Never the live server, never the owner's account or password |
| C | Start and stop our own Godot and test clients | One at a time, with the lock. Never close a program of the owner |
| D | Delete our own test copies and test databases when a test is finished | Never a `_backups` folder, never files of others |
| E | Decide details of look and behaviour by the original, then by our existing style | Written down in section 7 for the owner to change later |
| F | Download fonts for further languages (owner: "gapapa unduh saja", 1 January 2027) | Only fonts with an open licence that allows shipping them in a game, from the official source of the font. Font files only, no installers. Note name, version, source, size, SHA-256 and licence; the licence text goes into the package |

**Still not allowed, and it waits for the owner:** commit, push or anything that restarts the live server; live databases; edits in `SynaptixZoneServer/` (exception since 1 January 2027, owner: "gas aja": Track 8 works on `REQUESTS_TRACK_8.md` in its own worktree, no commit, push or deploy), `RFO_AoP_415/` or `.agents/`; overwriting remastered files; installing the corrected effect conversion before Astra's review; changes to `tools/` (main client dev); weaker picture quality on `ULTRA` or `EXTREME`; new paid services; opening `DefaultSet.tmp`; the launcher.

## 4. System matrix

The matrix lives in `SYSTEM_MATRIX.md` and is the only progress measure. One row per player action, not per window, for example "leader changes the loot rule". Columns:

`System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for`

States: `missing`, `decoded`, `wired`, `tested` (local server), `live` (owner). A row is `tested` only when all seven points hold:

1. The request and every answer, including each refusal code, are handled, with the field widths of the server code.
2. The window uses real data. No sample data, no dead button.
3. Names, icons, numbers and rules come from the original data.
4. It works by mouse and keyboard, in all three themes, from 1280x720 to 4K.
5. A refusal shows the player a clear reason.
6. It survives a map change, death, a lost connection and a new login.
7. A test against the local server proves it. With two or three clients where other players are involved.

## 5. Waves

Each wave ends with an install, a combined test, an updated matrix and a list for the owner. A later wave may start early if its files are free.

### F0. Foundation
| Work | Owner |
|---|---|
| Matrix for all server requests and messages, grouped by system | T7-4 |
| Inventory of all native windows, HUD parts, tooltips and item border effects, with their sprites | T7-3 |
| Inventory of effects by trigger: weapon, skill, force, buff, item, monster, NPC, place | T7-2 |
| Inventory of bodies: armour, weapons, mounts, MAU, animus, towers, traps | T7-5 |
| Local test world: server, test database, 3 test accounts, scripted second and third player | T7-4, T7-5 |
| Shared parts that every window uses: item icon, item slot with its border effect, **item tooltip**, amount dialog, yes/no dialog, drag and drop, error messages | T7-3 |

### F1. My character and my items
Real bag (all pages), equip and unequip from the bag, weapon and armour rules by race, class and level, jewels, ammunition, mount, item tooltip with upgrades and talics, potions and cooldowns, split, move, drop and delete, money, EXP, level up, mastery (PT), stats, skill and force lists with the correct `skill_id` in the hotbar, buffs with time left, saved hotbars.

### F2. Other players
Other players in their real race, face, armour and weapon, with names, guild, title and name colours by relation. Race, enemy, GM and AFK marks on radar and map as soon as the data exists. Look at another player.

**Party in full:** invite, accept, refuse, leave, remove, hand over the leader, disband; **loot rules, drop owner, who may pick up and when it becomes free**; shared EXP; health, level and place of members on HUD, radar and map; party chat; what happens on logout, death and map change.

Chat channels and rules, whisper, block, buddies, guild (found, join, ranks, notice, members, bank, emblem), mail with items and money, direct trade with both confirmations.

### F3. NPCs and economy
NPC talk, shop (buy, sell, buy back if native), repair, bank and shared bank, quests (take, progress, hand in, rewards, marks on the map), crafting and combining, upgrade with talics, socket and item options, mining by hand and machine, auction house, cash shop.
Spending Cash Coin is tested only on the local server.

### F4. Race, class and fighting
All skills and forces with range, cost, cooldown and target rules; class change at the race leader; Cora animus; Bellato MAU; Accretia siege mode and launchers; guard towers and traps; critical, block, miss and damage numbers; PvP, contribution points and ranks; Archon and council functions.

### F5. War and world
Chip War (time, chips, Holy Keeper, scores, rewards, sky), dungeons and party entrances, guild battle, transport ship, world events, pit bosses, time limits. Large battles by the crowd renderer.

### F6. Full look and sound
- Effect player for the converted effects: weapon hits, then skills, forces, buffs, item and monster glow, places. Built with the files that are live today. The corrected files from VFX round 4 replace them after Astra's review, without code changes.
- Animations for every action, sounds for every event, item glow by upgrade level.
- Waterfall: waits for Astra, as the owner decided.
- Speed: same picture, less work. Presets as today.

### F7. Proof
1. Every row in the matrix is `tested` or has its written reason.
2. Full play-through on the local server by script, for each race: new character to class change, party, trade, guild, war.
3. Four hours with three clients: no crash, no lost connection, no growing memory.
4. No sample data, no English developer text, no dead button, no name of the engine.
5. Exported build on a clean folder without the old client files.
6. `LIVE_TEST.md` for the owner, in simple Indonesian, sorted by system.

## 6. How we work meanwhile

- At most three sessions work at once; one Godot at a time. [T7-0] hands out tasks and keeps the matrix.
- Same file ownership as in `END_TO_END_PLAN.md`. Shared contracts first (fields, signals, item parts), then parallel work.
- **Source order:** live server code → original data and client → our client → documents. Nothing is invented. A missing fact is a row with "missing fact", not a guess.
- Every package: own folder, tests, undo, report. Every wave: one combined test of all packages.
- A server fault becomes a request for Track 8 in `REQUESTS_TRACK_8.md`, with packet, expected and actual result. A converter fault goes to `REQUESTS_MAIN_DEV.md`. They are collected for the owner to pass on.
- If a session is blocked, it takes the next free row. If two attempts fail, it writes down the cause and goes on.
- D: stop below 10 GB free.
- If the usage limit or a restart stops the work, it continues from the matrix.

## 7. Decisions taken while the owner was away

| Date | Question | Chosen | Why | Easy to change? |
|---|---|---|---|---|
| 1 Jan 2027 | The 8 remastered forces: keep them, or show the original effects? | Keep the remastered ones | The owner approved them; one switch changes it | Yes |
| 1 Jan 2027 | Build round 6 now? | No, after the first finished waves | The owner tests when everything is done | Yes |
| 1 Jan 2027 | 92 missing native windows: one by one, or merged? | Merged into about 24 (list: `UI_INVENTORY.md` section 7) | One window per job of the player; every function stays reachable, and NPC functions still need the NPC | Yes, per window |
| 1 Jan 2027 | Second language | Indonesian, as a draft; GM and developer tools stay English | Proof that the system works | Yes |

## 7b. Modern, not copied (owner, 1 January 2027)

The owner's words: "untuk modernisasi... misalkan cara lama aku ngebuat mod untuk BorderGradeIcon dan BorderGradeTooltip, nah itu bisa kamu cari cara cerdasnya aja.... Namanya juga game aslinya jadul".

- **Keep:** what a feature does, its rules, numbers, rights and data, and everything the server decides.
- **Free to improve:** how it is built, drawn and operated. The old mods had to hook into a closed client; ours is our own. Example: one item slot part knows the grade and draws icon, border, lock and cooldown itself, and bag, shop, bank, trade, mail and tooltip all use it.
- Fewer clicks, clear feedback, search, comparison and sorting are welcome when the server allows them. Nothing may give an advantage that the server does not grant.
- Every visible change from the original gets a line in section 7.

## 7c. Built for the long term, themes as plug-ins (owner, 1 January 2027)

The owner's words: "pastikan... ini dibangun flexible untuk jangka panjang.... misal nambahin fitur" and "jangan lupa kita ada plug in theme kan, harus cerdas itu ke semua UI". These are acceptance rules for every package.

**Adding a feature**
1. One system, one folder or file of its own, with a clear entry. `main_client.gd`, `client_session.gd` and `gameplay_windows.gd` only register it; they do not grow with every feature.
2. Windows register themselves with id, title, key, menu place and rights. A new window needs no edits in other windows.
3. Data flows one way: packet -> decoder -> state store per system -> signal -> window. Windows never read packets. Names and fields: `CONTRACT_F1_F2.md` and its successors, which are only added to.
4. Lists and limits come from data or the server, not from code: party size, bag pages, equipment slots, grades, item types, chat channels. Unknown values from a newer server show a neutral fallback and never crash.
5. Text for players goes through one text table, so that languages can be added.
6. Each system has its own tests, which run without the whole game.
7. No framework for its own sake: a shared part is made when two real users need it.

**Themes**
1. A theme is a plug-in: one folder with its tokens, textures, ornaments and optional shaders, found at start. Adding a theme changes no window and no manager code. A missing value falls back to `v0`.
2. Every window, tooltip, dialog, item slot, HUD part, lobby screen and world text takes colour, font, spacing, frame and motion from tokens by **meaning** (danger, money, grade 10, own party), never by fixed value.
3. Changing the theme while playing updates everything that is open at once, without a restart.
4. Meaning stays readable in every theme: grades, races, health and warnings keep their distinct colours, with enough contrast, and never rely on colour alone.
5. A test opens every registered window in every installed theme and fails on fixed colours, missing tokens and unreadable text. A new window or theme is included automatically.

## 7d. Localisation (owner, 1 January 2027)

The owner's words: "sistem lokalisasi itu gimana? harus dipikirkan juga ini" and "Default lokalisasi adalah English, karena gampang ditranslate ke bahasa lain".

1. **English is the default and the source of every text.** Other languages are translated from it. A missing translation shows the English text, never a key or an empty field.
2. **A language is a plug-in,** like a theme: one folder with texts, and a font if its letters need one. Adding it changes no code. It is found at start and appears in the options by itself.
3. **Two kinds of text, one way to ask for both:**
   - Our interface text: stable keys by meaning, for example `party.invite.received`, never the English sentence as key.
   - Game data text (items, skills, monsters, NPCs, quests, maps): by table and record number from the canonical data, which already has the layout `strings/<locale>/<Table>`. Not by name, and not copied into windows.
4. **The server sends numbers and codes;** the client turns them into text. Text that the server or a player writes (chat, names, guild notice, GM message) is shown unchanged and is never treated as a key or as markup.
5. Sentences use named placeholders and plural forms (`{player}`, `{count}`). No sentence is glued together from pieces, because word order differs.
6. Numbers, money, dates and time left go through one formatter per language.
7. Windows cope with text about 40% longer and with other alphabets. Right-to-left comes later, but nothing may block it. No text inside pictures; original sprites with text get a text label instead.
8. The language can be changed while playing, and everything open updates at once. It is one setting, which the launcher can also pass on later.
9. Typing and showing other alphabets works in chat, search and mail. Name rules stay with the server.
10. Tests: a pseudo-language with long, accented text opens every registered window in every theme; the test fails on fixed player text in code, missing keys, wrong placeholders and cut-off text.

**Fonts.** The owner's words: "jenis font di semua lokalisasi pakai yang sesuai, gaming, nostalgic, jelas, dan hindari "l" dan "I" itu mirip".

- The same character in every language: fitting for a game, a little nostalgic (early 2000s science-fantasy MMO), and clear. A fallback font must not look like a foreign body beside the main font.
- **`I`, `l`, `1` and `|` must be told apart at a glance,** as must `O` and `0`, in every font that shows names, chat, items, numbers or codes. The same for look-alikes in other alphabets, as far as the script allows.
- **Look-alikes in every language** (owner: "beberapa huruf di beberapa bahasa mirip.... itu jangan sampai begitu"). Two cases:
  - *Within one script*, the font must keep them apart. Test sets to start from: Latin `I l 1 | ! i j`, `O 0 Q D`, `rn m`, `vv w`, `5 S`, `8 B`, `2 Z`, accents such as `i ı í ì`; Cyrillic `И Й`, `Ш Щ`, `Ь Ъ Ы`, `З 3 Э`, `л п`; Thai `ก ภ ถ`, `ค ด ต`, `ช ซ`, `ฎ ฏ`, `บ ป`, `พ ฟ ผ ฝ`; Japanese `シ ツ`, `ソ ン`, `ロ 口`, `ー 一`; Chinese `己 已 巳`, `未 末`, `土 士`; Korean `ㅐ ㅔ`, `ㅁ ㅇ`. A reader of each language should check its set later.
  - *Between scripts*, some letters have the same shape by nature (Latin `A a c e o p x`, Cyrillic `А а с е о р х`). No font solves that. Names must therefore not mix scripts, and two names that look the same must not both exist. The server decides this; the client shows the reason.
- Ornament only in titles. Body text, chat, names and numbers use the clear font, also at the smallest size at 720p. Numbers have equal width.
- A theme may choose its own fonts, but the same rules apply to it.
- The theme and language test also draws `Il1| O0 rn m` at the smallest size for each font and compares the shapes.

GM and developer tools may stay English only. First languages: **English**, then Indonesian as the first real proof. Translations that we write ourselves are marked as drafts until a person has read them.

## 8. References: read these first

The owner keeps original references in `.aether/Specs/UI/UI Reference/`. **Look there before asking the owner for a picture or calling a fact missing.** Read-only for client sessions; open exact files, do not walk the whole folder.

| Need | File |
|---|---|
| Start | `README.md`, then the matching file in `ui_window_semantics/` (01 to 08) |
| Tooltip, normal and compared with the worn, upgraded item | `Visual Reference/Inventory/2026-11-08-inventory-equipment-tooltip-pre-mount-original.jpg`, `ui_input_tooltips_and_dragdrop.md` |
| Item borders | `Visual Reference/NPC Shop/2026-10-31-purchase-original.png`, and the rules in `SynaptixGuard/src/client/mods/` (`BorderGradeIcon`, `BorderGradeTooltip`, `GradeVisuals`) |
| Party, MAU, Animus, Chip War | `Visual Reference/Party`, `MAU`, `Animus`, `Chip War` (added 1 January 2027) |
| Sprites | `ui_sprite_semantic_map.md`, `ui_sprite_catalog.md` |

**Owner, 1 January 2027: "Tapi ini kan ui ui asli, kita tetep harus pakai theme kita".** The originals decide content, functions and rules. Colours, frames, type and layout follow our own themes. Do not copy the original frames.

**Our own rebuilt UI for the classic client** is in `SynaptixGuard/src/client/ui/`, with its glue in `src/client/mods/`. Read-only. It is C++ for the old client, so port the rules and the look, not the code.

| Need | File |
|---|---|
| Which icon belongs to which item, skill, force or unit part | `NativeIconProvider.h/.cpp`: sheet and tile rules, overflow, item table numbers of server and client |
| Look of frames, colours and motion | `EtherKit.h`, `EtherAtlas.h/.cpp`, `RecreateWindowChrome`, `RecreateHudGauges` |
| Finished windows with function | `ItemCollectionWindow`, `NpcBufferWindow`, `ChatEmotes.h`, `windows/CGUIVendingWindows`, `windows/CGUIPartyWindow` (up to 11 further members) |
| Only frame and title, no function | most other files in `windows/` |
| Designs and notes | `.aether/Specs/UI/UI Features/` and the skill file `domains/synaptix-guard/client/mods-hooks/imgui-and-recreate-ui.md` |

Still without a picture: the MAU HUD and guild windows. Use the semantics files and the client code for those.

## Decisions by [T7-0] while the owner is away

- 1 January 2027: weapon upgrade particles go in front of the blade (path, colour and size original, depth offset in data, 0 = as the original). Test copy only; show the owner both versions.
- 1 January 2027: the server has no block list by name, so "Ignore" becomes a client-side list (chat, whispers, invitations), saved per character on this PC.
- 1 January 2027, 18:40: 43 of 298 player actions proven (18 live, 25 on the local server). Work goes on in packages: A social, B economy, C skills, quests and crafting, D mining, animus, MAU, siege and towers, E PvP, war, dungeons and events.
- 1 January 2027: nothing may show a success that the server did not give. Sample skills, local buffs, "%" demo words, F4, F5, local animus and sample windows are for GM and offline only; GM comes from the server's own sign.
- 1 January 2027: order after trade: real skills, forces and buffs (package C, first part), then mail and guild.
