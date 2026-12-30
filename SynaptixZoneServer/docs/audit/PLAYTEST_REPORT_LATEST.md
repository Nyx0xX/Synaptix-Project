# Automated playtest report

Written by `zs-bot checklist` on 2026-12-30 at 23:25. Do not edit: every run replaces it.

| | |
|---|---|
| Result | **103 PASS, 0 FAIL, 9 SKIP** of 112 |
| Time | 171.6 s |
| Database | PostgreSQL test database |
| Packets | 5437 sent, 27288 received, 0 lost |

Three accounts (A game master, B normal Cora, C normal Accretia) play against the real server code with the shipped tables and maps, through a local TCP connection with VCAES. Long waits are skipped by moving the clock of the server, and some starting conditions (level, items, money, place) are set directly. **This does not test the original client**: what it draws or refuses to send is not seen here.

## 1. Login, lobby, spawn and saved interface

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Login of A, B and C, empty lobby, no paid-time message | 45 | ticket, [1, 1], [1, 8] for all three |
| PASS | Create, name in use, delete, same name again | 46 | name in use = 25, the deleted name is free again |
| PASS | Enter the world: all lists arrive, no staff spam | 241 | B stands on map 1 with 100 HP |
| PASS | New character gets its start items once (bug 1) | 134 | kinds in the bag A, B, C: 7 of 9, 6 of 9, 5 of 9; starter quests Q083000, Q082000, Q091010 |
| PASS | Server time [1, 26] in the original 37-byte form | 6 | 23:23, year 2026 |
| PASS | Link board: 50 places survive a relog | 95 | 31 filled places, the others empty |
| PASS | Macro and window places survive a relog | 92 |  |
| PASS | Peace, combat, sit and stand are seen by others | 37 | state bits [3, 2001, 1] |
| SKIP | Boxes, icons and windows look right | 0 | needs eyes: link board, macro window and character list |

## 2. Movement, booster, collision and portals

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Run in the HQ: the other player sees it, no correction | 87 | 120 units; a jump of 300 units is put back |
| PASS | Booster cloak flies and is seen as an effect | 283 | speed bonus 0 -> 800 |
| PASS | Booster ends: cancel, cloak off, change of move type | 257 |  |
| PASS | Portal: outside refused, HQ -> field -> HQ twice | 351 | NeutralC <-> resources; outside the portal: code 7 |
| PASS | Crag Mine: %move to the 10 gates and the bridge | 401 | 11 places |
| PASS | Crag Mine: a normal account runs through all 10 gates | 6719 | 10 gates in both directions |
| PASS | Crag Mine: across the bridge without falling | 312 | lowest point -1555 |
| PASS | Sitting stops a move | 36 |  |
| SKIP | Walk, run and flight look smooth | 0 | needs eyes: blinking and rubber-banding, also at the gates |

## 3. Combat, force, skill, buffs and progression

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Target: a healthy monster shows 100 %, an NPC is accepted | 255 | monster 10,000 of 10,000; NPC rate 10000 |
| PASS | Normal attack: every hit lands, damage before death | 112 | dead after 1 attacks |
| PASS | Attack force; without a staff it is refused | 217 | without a staff: code -5 |
| PASS | Area forces (groups 4 and 6) hit several monsters | 328 | Fire Wall: 6 targets, Flash Beam: 5 targets |
| PASS | Velocity: faster, right-click cancel, cast again (bug 3) | 5061 | level 7, 1080 s, cancelled and cast again |
| PASS | Celerity gives Celerity, a short effect ends by itself | 1199 |  |
| PASS | Aura and cancel by the class skill list | 404 | other class: code 15 |
| PASS | 10 monsters: EXP, mastery and loot | 2289 | EXP +1765596023, 243 boxes from 10 of 04104 |
| PASS | Loot: a box is taken from the ground once | 44 |  |
| PASS | HP, FP and SP come back, faster while sitting | 3620 | HP in 10 s: standing 20, sitting 30 |
| PASS | Killed by a monster, back at the start point | 146 | EXP lost: 5500, full HP in NeutralC |
| PASS | Revival force on a dead player | 438 | A is back with 100 HP |
| PASS | Level limit 50 holds, %lv 75 lifts it for staff | 266 | limit 50 of a new character |
| PASS | Siege mode: refused without a kit, opens in 2 s, shoots | 974 | iwlua30 + sklu001 + ibfir08; without a kit: code 1 |
| SKIP | Icons, damage numbers and effects look right | 0 | needs eyes: buff icons, HP bar, death animation |

## 4. Equipment, set items, upgrade and consumables

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Armour changes defence at once, another race is refused | 446 | DP 119 -> 264; armour of Bellato: code 7 |
| PASS | Set setwc01: 6 pieces off, 7 pieces on, on again after a relog | 368 | rule 0301050306040708; max HP 10988 -> 12086; setwc02 is for guild masters (code 7) |
| PASS | Set setem01 at level 75 gives 3 effects (bug 4) | 142 | set 1340 on, 3 effects |
| PASS | A third amulet is refused | 18 | code 5 |
| PASS | Talic upgrade without a tool, kept after a relog, downgrade | 179 | iwkna10 +1, downgrade gives the talic back |
| PASS | Make an armour: class, tool and exact materials | 232 | CSB0 made ihcwa04; other class: code 7 |
| PASS | Combine 5x iyxma01 into the box bxchr01, open the box | 25 | 50,000 Dalant, the box gave ipeex02 |
| PASS | Hero NPC combination waits for its answer, also after a relog | 196 | the window comes back, the result can be taken once |
| PASS | Stack of 200: throw, take, throw 10, 190 are left | 129 |  |
| PASS | Fire cracker is seen by both players | 63 | fiaaa01 |
| PASS | %item ivevc01 is a mount (table 7) | 18 |  |
| SKIP | Tooltip, glow and fire works look right | 0 | needs eyes: set tooltip (bug 4), glow of +1..+7, fire works |

## 5. Economy: shop, bank, trade, mail and auction

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Shop: buy for the price + 10 %, sell for half - 10 % | 201 | idbca07 for 1390: paid 1529, sold for 625 |
| PASS | Shop: a Gold Point item with 0 points is refused | 40 | iwpvp01 costs 180000 points: code 21 |
| PASS | Shop: loot of another race can be sold | 82 | iubwb04 for 307 |
| PASS | Bank: new storage, item and money survive a relog | 255 | weapon and 50,000 Dalant |
| PASS | Trade: item against money, nothing lost or doubled | 154 | 20 of 50 potions for 300,000 |
| PASS | Trade: a lost connection gives the item back | 152 |  |
| PASS | Mail with item and gold survives a server restart | 827 | 5 potions and 50 gold, fee 5 gold |
| PASS | Dalant and gold are exchanged at the bank only | 60 | 10,000 -> 5 gold for 11,000; 5 gold -> 9,000 |
| PASS | Auction: sell, search, buy; the seller is online | 21 | sold for 100,000, B got 95000 |
| PASS | Auction: the seller is offline and is paid at login | 113 | B got 95000 at login |
| PASS | Auction: change the price, take back, five offers at most | 118 | sixth offer: code 6 |
| PASS | Auction: a staff account cannot sell | 71 | code 21 |
| PASS | Cash shop: balance, price, full bag | 53 | 1200 - 400; full bag: code 16 |
| SKIP | Bank button, sell preview and shop windows | 0 | needs eyes: storage button, preview of the price, cash shop |

## 6. Social: chat, party, buddy, guild and quests

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Staff commands of a normal player are refused and logged | 76 | 2 rows for world_security_audit_log |
| PASS | Chat: near, whisper, map, trade (1,000 Dalant), other race | 121 |  |
| PASS | Party: invite, HP on damage, chat, leaves with the player | 1503 | HP rate of B: 4999 |
| PASS | Buddy: add, accept, still there after a relog | 191 |  |
| PASS | Guild: found, elect a master, apply, join, pay | 1776 | Giplzj: 24,000,000 Dalant |
| PASS | Guild chat, member list and bank after a server restart | 794 | bank 500 gold and 1,000 Dalant |
| PASS | NPC quest: list, take, still there after a relog, give up | 337 | Q334375 |
| PASS | Level limit quest Q034502 at level 50 opens level 56 | 284 | talk to NPC 040F0 in NeutralC at 9017 -141 -1197 |
| PASS | HP potion: refused at full HP, +1000 when hurt, then a delay | 110 | full HP: code 25, too early: code 9 |
| PASS | Recall: No stays, Yes comes | 310 | ipcal01 |
| PASS | Restart: guild bank, auction, mail and quest exactly once | 1633 | the same after two restarts |
| SKIP | Party window, quest window and guild window | 0 | needs eyes: names, bars and lists in the real client |

## 7. Race specials, mining, war and staff

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Animus: recall, attack, return, EXP and HP after a relog | 3150 | class CFF2, animus level 1, object 805306369 |
| PASS | Guard tower: 3 minutes to build, back after a relog, taken back | 12032 | gtbb000 |
| PASS | Trap: only an enemy race sets it off | 2987 | C lost 1002 HP |
| PASS | MAU (Bellato): buy 1,100,000, delivery 10,000, ride, get off | 4623 | class BSF2, paid 1100000 with the tax of today |
| PASS | MAU: goes home after 60 s with a debt, at 0 HP the key stays | 6630 | debt 1000 |
| PASS | Mining: codes 2, 4, 8, ore after a while, moving stops it | 1476 | vein 0 at -532 -2424 1789 |
| PASS | Ore cutting: Dalant, results into the bag, gold for the rest | 20 | 5 kinds, 32 of the first, 42 gold for the rest |
| PASS | Chip war: staff cannot hurt a stone, a player ends the battle | 1040 | Accretia broke the stone of Bellato |
| PASS | Chip war: runner, keeper, only the winner may mine | 404 | mining: Cora code 26, Accretia code 5 |
| PASS | Council: the window shows the current step | 7 | step Register |
| PASS | Dungeon: party only, one hole, both inside, reward, home | 537 | 1 missions, 321 monsters at the start |
| PASS | Target bar goes down while another player hits | 417 | 2172 -> 180 of 10,000 |
| PASS | Sitting players cannot walk; the dead do nothing | 107 |  |
| PASS | Detector, NPC call item and talic crystal | 43 |  |
| PASS | Ten minutes without a move: still connected | 86 |  |
| PASS | Mute and chat ban last over a relog, a ban throws out | 396 | the account server keeps the ban |
| PASS | Staff help, levels, skills, money, weather, war, all logged | 105 | 12 commands, 13 audit rows |
| SKIP | Animus, tower, trap, MAU and dungeon | 0 | needs eyes: models, figures and mission texts |

## 8. Stage 7: everything that was still missing

| Status | Check | ms | Detail |
|---|---|---|---|
| PASS | Monsters: attack by themselves, give up when you are far away | 6522 | 01604, level 43, 208 units from home at the end |
| PASS | Animus stays five seconds after its master died | 5225 |  |
| PASS | Items with an end disappear, also after a relog | 4863 | ikqsa01 600 s, ircsa13 21600 s, ircsa05 86400 s |
| PASS | Rename: bad and used names refused, new name after a relog | 185 | Betaiplzj -> Netaiplzj; bad name code 5, used name code 10 |
| PASS | Extended bank: potion opens it, an item survives a relog | 192 | 4 new places |
| PASS | Cash shop sales: discount, set, one plus one, limited, conditional | 16058 | 400 -> 280 |
| PASS | Cash shop coupons: 500 off, 5 %, 80 %, used up | 124 | price 10000, cucou00 9500, cucou02 9500, cucou19 2000 |
| PASS | Hunting points, %points and the golden box event | 243 | 01A04: 630 points |
| PASS | Transport ship: ticket, level 35, sails, lands, put ashore | 3804 | no ticket: code 12, level 34: code 14, landed at Platform01 |
| PASS | Personal machine: digs, is attacked, back in the bag | 968 | 1 ore, battery 975 left |
| PASS | Guild machine: only the guild master, gold, ore | 6202 | 100 gold = 1,728 units, 1668 left, one ore per 30 s, page 0 |
| PASS | Play time limit: half EXP at 60, none at 100 | 673 | EXP 882798012, 441399006, 0 |
| PASS | PC room: event item is taken back, gifts are off | 44 | better rates: see the unit test a_pc_room_gives_its_own_rates |
| PASS | Marks of the party leader, refused without a party | 1235 |  |
| PASS | Greeting of the staff at the next login | 222 | staff; race and guild leader by unit test |
| PASS | Shield: some hits are blocked | 3853 | 31 of 150 hits blocked |
| PASS | Recall between two guild battle fighters is refused | 503 | potion: code 0, answer: code 10 |
| PASS | Hidden GM: gone for B, ignored by monsters, back | 743 | hidden by itself in NeutralB |
| PASS | Kick: B is told why | 171 | code 0 |
| PASS | Region: the name of the area changes | 4235 | 2 areas |
| PASS | Economy: few players, so tax and rate stay | 125 | tax 10 % for every race |
| SKIP | Tax and rate after a day with trade | 0 | needs eyes: needs more than ten players of each race and a new day |
| SKIP | Ship, machines, shield, name of the area | 0 | needs eyes: models, windows and texts in the real client |

## Still needs eyes in the real client

- **1. Boxes, icons and windows look right**: link board, macro window and character list
- **2. Walk, run and flight look smooth**: blinking and rubber-banding, also at the gates
- **3. Icons, damage numbers and effects look right**: buff icons, HP bar, death animation
- **4. Tooltip, glow and fire works look right**: set tooltip (bug 4), glow of +1..+7, fire works
- **5. Bank button, sell preview and shop windows**: storage button, preview of the price, cash shop
- **6. Party window, quest window and guild window**: names, bars and lists in the real client
- **7. Animus, tower, trap, MAU and dungeon**: models, figures and mission texts
- **8. Tax and rate after a day with trade**: needs more than ten players of each race and a new day
- **8. Ship, machines, shield, name of the area**: models, windows and texts in the real client
