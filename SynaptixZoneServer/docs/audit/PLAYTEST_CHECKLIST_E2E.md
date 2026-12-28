# Comprehensive End-to-End Live Playtest Checklist (`play.reforgedfaith.id:27780`)

Target: Post-Stage 7 verification of `SynaptixZoneServer` (`synaptix-zoned`) on `reforged-faith-id-01`.
*(Living checklist — Dev Claude should append/update exact `%item` codes, expected values, and Stage 3–6 test steps as each stage is completed.)*

---

## 0. Test Account Setup

Prepare at least **2 accounts** (plus 1 opposing-race account for PvP / Chip War):

| Account | Role / Grade | Example Character | Purpose |
|---|---|---|---|
| **Account A** | Owner / GM (`user_dgr = 4`) | Cora Male (`test-cora`) | GM commands, spawn, Chip War, item grants, bank/set/force |
| **Account B** | Normal Player (`user_dgr = 0`) | Cora Female (`test-cora2`) | Non-GM security checks, Trade, Party, Buddy, Guild, Mail, AH |
| **Account C** *(optional)* | Opposing-Race Player (`user_dgr = 0`) | Bellato / Accretia | PvP damage, Race War, Chip War, enemy-race loot/sell |

---

## 1. Login, Lobby, Spawn & UI Persistence

- [ ] **Login & Lobby CRUD (Account B):**
  - Create character, delete character, recreate with the exact same name (verify soft-delete does not lock names).
  - Enter world (`0` Pit Boss login spam, `0` billing `0(year) 0(month) 0(day)` notice).
- [ ] **LinkBoard / Item Belt (`10×5` = 50 slots):**
  - Place mixed entries: Potion (`%item ipphp01 50`), Force (`Velocity`), Skill (`AF1F1` Booster), Equip -> **Relog** -> all 50 slots persist identically.
- [ ] **Macro & Window Settings:**
  - Create 1 macro + move chat/window -> **Relog** -> persists in PostgreSQL 17.
- [ ] **Peace ↔ Combat Mode & Sit/Stand:**
  - Toggle Peace/Combat (`[13, 21]`) & Sit/Stand -> state flag syncs to Account B nearby.

---

## 2. Movement, Booster, Collision & Portals

- [ ] **Normal Walk & Run:** Smooth movement in HQ and fields (no blinking/rubberbanding).
- [ ] **Booster Cloak (`AF1F1`):**
  - Equip Booster Cloak (`%item ikbb001`) -> cast Booster skill -> icon appears in buff list, character enters fly mode with booster speed (`booster_speed * 100`).
  - Test flight exit: right-click cancel / unequip cloak / take damage / switch move mode -> exits flight cleanly.
- [ ] **Portals & Crag Mine Collision:**
  - Warp HQ -> Sette / Crag Mine -> back (`2×` warp without stuck state).
  - A portal only works while you **stand in it**. GMs are exempt, so test this with Account B.
  - Walk through all **10 Crag Mine gates** (`wall_edits.rs`) and across the **Crag Mine bridge** (`SectorRMPlug`) -> no snagging, no fall-through.

---

## 3. Combat, Force, Skill, Buffs & Progression

- [ ] **Target & Monster HP Bar:**
  - Click full-HP monster -> HP bar renders `100%` (`10,000` bps). Click NPC -> no `"Character targetting has failed"`.
- [ ] **Basic Attack, Skill & Force (Range & Cooldown):**
  - Equip weapon + force armor -> attack monsters at normal range and on stairs/slopes -> hits land consistently, damage precedes death, cooldowns in ms.
  - Cast **Area Force** (groups 4 & 6) into a mob cluster -> hits all mobs in radius.
- [ ] **Force Buffs & Right-Click Cancel (`[17, 110]`):**
  - Cast **Velocity** (`GM` Lv `7`, `1080s`) -> real speed increase; cast **Celerity** -> applies Celerity (no `+1` shift).
  - Right-click buff icon -> buff removed & speed reverts; immediate recast succeeds.
  - Let a short buff expire naturally -> immediate recast succeeds.
- [ ] **EXP, PT, Level-Up & Death/Revive:**
  - Kill 10 field mobs -> EXP & PT increase, realistic loot drops (`~5–6` items/kill, not 100% every row).
  - Die to monster -> revive prompt (`1%` EXP loss) -> revive cleanly at bind point.

---

- [ ] **New in stage 3 (all numbers now come from the original server):**
  - Damage, defence, HP, FP, SP, EXP and PT look different from before. That is expected. Note anything absurd, with class, level, weapon and monster.
  - Stand still and sit after losing HP: HP, FP and SP come back every 2 seconds, faster while sitting. Running slowly costs SP outside your own town.
  - Kill a monster: it drops **items only, no Dalant**. EXP arrives in two parts: with each hit, then 30% with the kill. A monster more than 3 levels below you, or more than 10 above, gives none.
  - PT grows only with a hit that takes at least 1% of the target's HP.
  - Cast a force with a weapon that is not a staff -> refused. After a skill, a normal attack waits 1 second.
  - Heal, revive, taunt and remove-buff skills now work (Holy healing force on Account B; revive skill on a dead player).
  - Hide (stealth) and attack -> you are visible for 30 seconds, then hidden again if the buff still runs.
  - Shield user: some hits are blocked. Armour defence points (DP) go down while you are hit and come back slowly.
- [ ] **Level limit:** a new character stops at level **50** until a level quest raises the limit (as in the original). `%lv 75` raises it for a GM.
- [ ] **Siege mode:** launcher user with a fitting siege kit (`table 27`) in the bag -> opens in 2 seconds, longer range. Without the kit -> refused.

## 4. Equipment, Set Items, Upgrade & Consumables

- [ ] **Equip & Stat Effects:**
  - Equip/unequip armor, weapon, rings, amulets -> Max HP/FP/SP, Attack, Defense, Resist update immediately.
- [ ] **Set Item Effects (`SetItemEff.dat`):**
  - **Cora Armor Set (`setwc02`, 5 pieces -> `+150% Defense`, `+10% Max HP & FP`):**
    - `%item ihcwc45` / `iucwc45` / `ilcwc45` / `iscwc45` / `igcwc45`
    - Verify 4 pieces (inactive) vs 5 pieces (active) + persists after portal warp.
  - **Accessory Set (`setem01`, 4 pieces -> 3 effects):**
    - `%item iaeam01` / `iaeam02` / `iieam01` / `iieam02`
    - These pieces need **level 75**. Do `%lv 75` first, below that the server refuses them (as the original does).
    - If the tooltip is still blank: send the server log line `[7, 45] set effect request` (`reply_ret`, `matched_pieces`). The server side is proven by a test; the cause in the client is not known yet.
  - Two rings, two amulets and three bullet stacks at most. A third amulet -> refused.
  - *(Alternate Cora Lv 50 `setwc01`: `ihcwc50`, `iucwc50`, `ilcwc50`, `iscwc50`, `igcwc50`, `iacda01`, `iacda01`.)*
- [ ] **Talic Upgrade (`+1..+7`):**
  - `%item irtal01` and a weapon with sockets -> upgrade (normal & `%100succ`). **No tool is needed** (as in the original). Glow & stat boost persist across relog.
  - Downgrade: needs a make tool (`%item immmm01`) and a restoration talic (`%item irtal14`) -> level goes down by one and **the last talic comes back** to the bag.
- [ ] **Make, combine, boxes:**
  - Make: a crafting class, a make tool (`immmm01`) and the exact materials. Example `iubwa04` (Bellato): 2x `iyyyy12` + 1x `iyyyy01`. A class that cannot craft -> code 7.
  - Combine at the NPC: 5x `iyxma01` -> `bxchr01` for 50,000 Dalant. 7x `iytwe01` + 7x `iytwe02` -> `bxlow01` for 500.
  - Open box `bxchr01` -> one item of the box, the box is gone.
  - Hero NPC combine: the result window must be accepted. Relog before accepting -> the window comes back.
- [ ] **Stack `200` & FireCracker:**
  - Buy potion stack `200` -> drop `200` -> pick up **`200`** -> partial drop `10` -> `190` left.
  - Use FireCracker (`table 32`) -> firework VFX visible to self & Account B.
- [ ] **Mount Item (`iv*`):**
  - `%item ivev001` (or `iv*` code from `MountItem.dat`) -> enters inventory as Mount (table `7`), not Bag (`12`).

---

## 5. Economy: NPC Store, Bank/Trunk, P2P Trade, Mail & AH

- [ ] **NPC Store Buy & Sell (`10%` Tax):**
  - Buy base `50,000` item (e.g., Celerity) -> deducts **`55,000`** (`+10%`).
  - Drag to **Sell** tab -> preview shows **`22,500`** (`50% - 10%`), confirm sell -> credits `22,500`.
  - Sell enemy-race drop (`m_bSell = 1`) -> succeeds.
  - Buy **Gold Point** item at `0` GP -> rejected (not free).
- [ ] **Bank / Storage Trunk (near Bank NPC):**
  - New character (Account B): **Set-up storage** creates bank cleanly.
  - Existing bank (Account A): **Storage** button is enabled (NOT stuck on `"Set-up storage"` / `"Storage is already open"`).
  - Deposit Portal item + weapon -> close & relog -> re-open -> items remain identical and withdrawable in own-race HQ.
- [ ] **P2P Trade (Account A ↔ Account B):**
  - Place item + Dalant (`[18, 13]` 7B) -> Lock -> OK -> exact conservation (`0` dupe, `0` loss).
  - Disconnect mid-trade -> Account A items unlocked and intact.
- [ ] **Mailbox (Account A -> Account B):**
  - Send mail + item attachment (`5` Gold fee) -> Account B opens mail (clean text) -> claims -> deletes.
  - Restart server -> unclaimed mail persists in PostgreSQL 17.
- [ ] **Dalant ↔ Gold (bank NPC only):**
  - 10,000 Dalant -> **5 gold**, 11,000 Dalant are taken (rate 2,000 + 10%). 5 gold -> **9,000** Dalant. Far from the bank -> refused (code 13).
- [ ] **Auction House / Unmanned Trader (use two normal accounts, `dgr = 0`; staff cannot sell, code 21):**
  - Account B lists an item near the NPC -> it stays in the bag but is **locked**. Fee 0.1%.
  - Account C / second normal account searches & buys -> the seller gets the price minus 5-20% tax, also when offline (told at next login).
  - Change the price, take it back -> unlocked. Sixth offer -> refused (5 at most, 10 for the third class).
- [ ] **Cash Shop:**
  - Open -> the real balance is shown. Buy -> balance goes down by the price of the table, items in the bag.
  - Full bag -> refused (code 16), nothing is paid. Coupons: section 8.

---

## 6. Social: Chat, Party, Buddy, Guild & Quests

- [ ] **Chat & Non-GM Security (Account B `dgr = 0` vs Account A `dgr = 4`):**
  - Account B attempts system chat / GM notice / `%lv 66` -> rejected and logged to `world_security_audit_log`.
  - Test channels: Local, Whisper (`A ↔ B`), Party, Map, Trade (`1,000` Dalant/line), Guild.
- [ ] **Party (Account A + Account B):**
  - Invite -> Accept -> verify HP bar updates on damage -> loot share -> auto-leave on return to lobby.
- [ ] **Buddy (Account A + Account B):**
  - Add -> Accept -> relog -> buddy list intact.
- [ ] **Guild & GuildRoom:**
  - The original needs a **party of 8 normal accounts** of one race, each with a class, and 24,000,000 Dalant. For a test with 2 accounts set `[world] release_service_mode = false` and use staff accounts.
  - The new guild has no master: vote one in the guild window.
  - Account B applies & joins -> put money in the guild bank -> restart server -> everything is still there (after stage 5).
  - Emblem: 3,000,000 Dalant and guild grade 2. Rooms: 5 or 20 million, grade 2 or 3.
  - Guild battle: 5,000 gold each side, always the next day.
- [ ] **Quests (real `Quest.dat`):**
  - Quests start at an **NPC**, at a class promotion and at the level limit. Reaching a level does not start one (as in the original with these files).
  - Accept an NPC quest -> do the objective -> choose the reward -> relog in the middle: progress is still there.
  - Give up a quest that cannot be repeated -> the NPC does not offer it again (original rule).
  - **Level limit:** a new character stops at level 50. The level quest comes from the race NPC: Bellato `Q004502`, Cora `Q034502`, Accretia `Q064503` -> limit 56. At 56: `Q004869` / `Q034869` / `Q064869` -> limit 80.
- [ ] **Potions:**
  - `%item ipchp04 50` (Cora HP 1000). Use at full HP -> refused, the potion stays. Use when hurt -> +1000 HP. Again at once -> short delay for potions of the same kind.
- [ ] **Recall (2 accounts):** use a party recall -> the other player gets the question -> **Yes comes, No stays** (it was reversed before).
- [ ] **Database:** put money in a guild bank, register an auction item, send a mail with an item, accept a quest -> **restart the server** -> all four are still there and nothing is doubled.

---

## 7. Race Specials, Mining, Chip War & GM/Owner Audit

- [ ] **Cora Animus / Bellato MAU / Tower & Trap:**
  - Animus did not work at all before. Give the charm item (table `24`), put it in the animus storage, recall it -> it follows, attacks, gets EXP -> return -> relog: HP, FP and EXP are still in the charm.
  - Guard Tower: needs the class skill, a tower item and its materials. Building takes **3 minutes or more**. It then shoots monsters that fight and enemy race players. Take it back -> item returns to the bag. A destroyed tower is lost. There is no 10-minute limit any more.
  - Trap: only an **enemy race player** sets it off (needs Account C), not a monster.
  - *(Bellato)* MAU frame costs **1,000,000 Dalant + 10%**, delivery 10,000. The key goes into the bag. A parked MAU left alone for 60 seconds goes back by itself and leaves a debt.
  - MAU at `0` HP throws the pilot out; the key stays (`mau_key_destroy_on_zero_hp = false`) and it can be repaired.
- [ ] **Mining & Ore Cutting:**
  - `%item iwmtb01` (or `iwmta01` / `iwmtc01`, mining tool for the hand) and `%item itttt00` (battery).
  - Stand **inside a vein of Crag Mine** -> dig 10-30 s -> 1 ore. Moving cancels. Beside a vein -> code 2, no tool -> code 4, no battery -> code 8.
  - Process ore at the NPC (costs Dalant) -> put the results in the bag. Close the window with leftovers -> you get gold for them.
- [ ] **Chip War:**
  - Wars start by the server clock at **6:00, 14:00 and 22:00**, with a notice one hour before. `%chipwar start` starts one at once.
  - Destroy an enemy stone -> the runner takes the chip to the mine -> the keeper opens for 30 minutes. **GM accounts cannot damage a stone** while `release_service_mode = true`: use normal accounts.
  - Players of level 25 and more get the war quest. After the war only the winning race with a ticket can mine.
  - Note your PvP points before and after. Losers with few points lose them all (a rule of the original).
- [ ] **Council:** registration Tuesday to Saturday 18:00 (10,000,000 Dalant, PvP grade 3), vote until Sunday 22:00, office on Monday. A voter needs level 50, a second class and 10 hours of play. Tonight: only check that the window opens and shows the current step.
- [ ] **Dungeon (dark hole), Accounts A + B in one party:**
  - `%lv 48`, `%item ixkey21` (Dungeon00, level 46-49), use it -> a hole opens for **15 seconds** -> both enter.
  - Both see the same monsters, nobody outside sees them. The mission and the time are shown. `%passdungeon` finishes a mission.
  - After the last mission: reward, then everybody goes home after about a second (as in the original).
  - Without a party -> refused. Second hole at the same time -> refused. Leaving -> no way back in.
  - Other keys: `ixkey01` (level 15-20), `ixkey25` (level 45-49, Dungeon01), `ixins01` (level 48-51). Alone: `ixbde25`, `ixbde35`, `ixbde40`.
- [ ] **New in stage 6 (small things, any order):**
  - Select a monster: its HP bar goes down while others hit it. Select a holy stone, a keeper or a trap -> it can be selected.
  - Hold, sleep, sit, siege or an open trade window -> you **cannot walk** (before, you could).
  - Attack a target that is out of range while walking -> the figure stops. Click again to walk.
  - Start running outside your own town -> SP goes down a little at once.
  - Return gate: a party member far away cannot enter; standing in it works.
  - Build a tower, relog within 5 minutes -> the tower is back. Use a skill with a long delay and relog -> the delay is still there.
  - Account B in siege mode -> Account A sees the pose. A loot box that belongs to B becomes free for A after a while.
  - Party with loot share: the others read who got an item.
  - Dead, or with an open trade window: buy, sell, equip and cast do nothing.
  - Detector `%item rdaaa01`, NPC call item `%item lknpc00`, crystal exchange with 20 talics (`%item irtal01 20`) -> `ircry01`.
  - Leave the client open for 10 minutes without a move -> no disconnect.
- [ ] **Ban and mute (Account A on Account B):**
  - `%mute <name> 5` -> B cannot chat, also after a relog. `%ban <name> 1 test` -> B is thrown out and cannot log in for 1 hour. `%userchatban <name> 1 test` -> chat locked for 1 hour.
  - A normal account uses them -> refused. Staff cannot ban staff of the same or a higher grade.
- [ ] **GM / Owner Commands (`user_dgr = 4`, Account A):**
  - `%gm` & `%gm chipwar` -> categorized help (`<= 200B` chunks).
  - `%lv 66`, `%allskill pt 99`, `%full force`, `%full`, `%dalant 50000000`, `%gold 100000`, `%item ...`, `%spawn ...`, `%chipwar status` / `%chipwar start`, `%time 12`, `%weather 1 0.5`.
  - Verify PostgreSQL `world_security_audit_log` records both allowed GM executions and denied non-GM attempts.

---

## 8. Stage 7: everything that was still missing

Back up the database first: the server adds one column (`world_account_trunk.ext_slot_num`) and more saved world state.
**A GM of grade 2 or more now turns invisible in the HQ of another race.** `%show` ends it, `%hide` starts it.

- [ ] **Monsters:** walk past an aggressive monster -> it notices you, calls its family, walks around walls, uses skills, gives up when far away. Kill it -> normal loot and EXP.
- [ ] **Animus:** walk around a rock -> it does not walk through. Master dies -> the animus stays 5 seconds. `%item ibbnn01` in a bullet slot and a bonus on force attack -> the animus hits harder and uses one per hit.
- [ ] **Items with an end:** `%item ikqsa01` lasts 10 minutes, then it is gone (also after a relog). Longer ones: `ihemy01`, `iwkho55` 4 hours, `ircsa13` 6 hours, `ircsa05` 1 day.
- [ ] **Rename:** `%item ipche01`, use it, choose a name -> new name for you and Account B, also after a relog. A name in use -> refused, potion stays.
- [ ] **Extended bank:** `%item ipsav01`, use it, open the bank -> new slots; put an item in, relog -> still there.
- [ ] **Cash shop:** `%cashevent discount 600` -> lower prices for 10 minutes, `%cashevent stop` ends it. Also `set`, `oneone`, `limited`, `conditional`. Coupons: `%item cucou00` (500 off), `cucou02` (5%), `cucou19` (80%) -> used up with the order.
- [ ] **Action points and golden box:** `%event hunt start 10`, kill monsters -> points go up. `%points 1 500` sets them. `%event goldenbox start 10`. `%event hunt stop`.
- [ ] **Transport ship (level 35 or more):**
  - Buy a ticket at the ship store of your HQ: `%item tibpb01` (Bellato), `ticpb01` (Cora), `tiapb01` (Accretia). Way back: `tipbb01`, `tipcb01`, `tipab01`.
  - Every 30 minutes: minute 00 leaves the base, 05 lands at Platform 01, 15 leaves, 20 lands at the base. `%ship step` does the next step at once, `%ship ride` puts you aboard.
  - Without a ticket -> refused (20). Below level 35 -> refused. Staying aboard after landing -> put ashore after 5 minutes.
- [ ] **Personal mining machine:** machine `%item umbb000` (Bellato; Cora `umcc000`), battery `%item itcsa01 1000`. Stand on a vein, set it up -> it digs while you do something else. Account C attacks it -> you are told. Relog -> it is back in the bag with its battery.
- [ ] **Guild mining machine:** `%settlement set 0 <guild>`, the guild master opens the machine, gives it gold and starts it -> ore after an hour. Another player -> refused. `%settlement clear` takes it away.
- [ ] **Play time limit:** only accounts with an age limit. `%timelimit 1`, `%fatigue 60` -> half EXP; `%fatigue 100` -> no trade, loot or EXP. **End with `%timelimit 0`.**
- [ ] **PC room:** `%pcroom` -> better rates and the gift window (gifts are off in `WorldSystem.ini`).
- [ ] **Leaders:** party leader marks a target or a place -> the party sees the mark, it goes away by itself. Guild and race leader too. A greeting of the race leader is shown at the next login.
- [ ] **Shield:** Account A hits Account C, who wears a shield -> now and then "ignored".
- [ ] **Guild battle:** recall or teleport between two fighters -> refused.
- [ ] **Hidden GM:** Account A `%hide` near Account B -> B sees A vanish, monsters ignore A. `%show` -> back. Account A walks into another HQ -> hidden by itself.
- [ ] **Being thrown out:** `%kick` on Account B -> B sees a reason, not just a lost connection.
- [ ] **Region:** walk through a map -> the name of the area changes; the buddy and guild list show it.
- [ ] **Economy:** the day after a day with trade, compare tax and rate of exchange. Few players (10 or fewer per race) -> nothing changes.
