# Native parity audit: synaptix-zoned against RF Online AoP 4.15

Status: **6 of 6 Complete**, 2026-12-27. Stage 1 (the first five playtest bugs) is commit `a80026e`; its
sections come first and keep the line numbers of that commit. Stages 2 to 6 start at "Stage n of 6". Line numbers of
our own files are those of the day the section was written.
"Complete" means that every domain was compared with the source. It does not mean that every feature exists: each stage
ends with its deviations and open points. Stages 3 to 6 were **not** played with a real client yet.

## How to read this

- **N 12345** is a line in the native server source
  `Materials/RF ONLINE - EXE (REFF)/Server/ZoneServer/ZoneServer_Regular_1_0_x64 (Default).exe.c`.
- **H 12345** is a line in the `.h` file beside it.
- **C 12345** is a line in the native client source
  `Materials/RF ONLINE - EXE (REFF)/Client/RF_Online_415.bin.c`.
- "Unknown" means the original does not settle the question. Nothing is guessed.

## Executive summary of stage 1

| # | Playtest bug | Cause | State |
|---|---|---|---|
| 1 | Everything drops, every time | Rates are on a scale of 0 to `0x7FFF7FFF`; we read them as per 10,000. Disabled rows were also rolled. | Fixed, tested on real data |
| 2 | Attacks on monsters fail or need point-blank range | Skill and force delays were 500 times too long; monsters ran 33% faster on the server than on the client; a line-of-sight test that native does not have; area forces were rejected | Fixed, tested on real data |
| 3 | Booster cloak does not fly, skill icon is dead | The cast never set the fly state, and the client never received its own state at spawn | Fixed, tested on real data |
| 4 | "Infernal Dragonborn" shows no set effect | The data has no such set. Separately, our `[7, 46]` answers were wrong | Answered; answers fixed; `setwc02` proven on real data |
| 5 | NPC Sell tab shows 0 | The client starts with a 100% tax and waits for `[12, 15]`, which we never sent | Fixed, tested on real data |

**Not tested with a real client.** All proof is source reading plus automated tests, some of them on
the real `RF_Bin` tables.

## Domain 13: monsters and loot (partly audited)

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Loot rate scale | Roll on 0 to `0x7FFF7FFF` (N 145425-145610) | Roll per 10,000, so almost every rate passed | Critical | `monster.rs:232` `native_loot_roll` | Fewer `[3, 20]` boxes. `SynaptixData` must keep the raw rate |
| Operation count 0 | Row disabled (4,449 of 10,864 rows) | Forced to at least 1 | Critical | `monster.rs:242` | None |
| Level gap rate | `[DROPRATE]` in `MonsterSet.ini` (N 155175) | Missing | High | `zs-data/ini.rs:452`, `monster.rs:250` | Needs the `[DROPRATE]` values |
| Loot code list | Ends at the first `"0"` | Scanned all 200 slots | High | `zs-data/m6_tables.rs:255` | Same rule for importers |
| Item durability and sockets | `MakeLoot` (N 216230) | Fixed values | Medium | `monster.rs:718` | None |
| Drop position | `GetRandPosInRange` (N 169806) | Fixed offsets | Low | `monster.rs:836` | None |
| Monster speed | `speed * 15 * seconds` (`CCharacter::Move`, N 162334) | 33% too fast at the 50 ms tick | High | `monster.rs:960` | Server and client positions agree again |

Measured on 154 real monsters: native expectation **5.623** items per kill, ours now **5.628**, before
**14.992**.

Still missing: player loot effects, the play-time penalty, `m_bLootFree`, expiry of timed items, the
party owner of a drop, and event and quest loot.

## Domain 5: combat (attack requests only)

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Skill and force delay | `m_fActDelay` is in milliseconds | Read as seconds: a 6 s force locked for 50 minutes | Critical | `combat.rs:959`, `combat.rs:966` | None |
| Line of sight | Not tested for an attack | Tested, with false blocks on stairs and slopes | High | Removed from `combat.rs:825` | A client must not hide an attack because of a wall |
| Attack range | 3D distance, plus half the target's width, retried with its previous position | Flat distance | High | `combat.rs:825` | None |
| Extra range of 25 | Does not exist | Added earlier for movement delay | Low | Kept on purpose, marked in the code | Decide in stage 3 |
| Area forces, groups 4 and 6 | Scan around the area centre | Rejected without a target | High | `combat.rs:935`, `combat.rs:1400` | None |
| `[5, 6]` codes | -3 range, -5 delay, -6 target, -16 no force, -25 cost, -37 state, -41 flying (N 73049, N 73639) | -1, -2, -4, -5 | Medium | `combat.rs:101` | **Changed.** The Godot bridge forwards the number unchanged, so UI text that depends on it must use the new codes |
| Order of packets | Result, then damage | Damage first, so a kill removed the target before its hit was shown | Medium | `combat.rs:1428` | Hits arrive before the death |
| `[17, 3]`, `[17, 6]`, `[17, 9]` | A successful cast is shown to players nearby (N 106669) | Never sent | Medium | `combat.rs:1885` | The bridge does not decode these yet: it reports a harmless `ProtocolWarning` |

Open for stage 3: delay of the basic attack, the global 1000 ms delays, weapon type checks (code -9),
the cone groups 5 and 7, area damage to players, and the damage formulas, which contain constants with
no native source.

## Domain 3: booster flight (movement partly audited)

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Booster cast `[17, 4]`, `Skill.dat` row 47 (`AF1F1`) | Sets move type 2 and sends `[4, 25]` with bit 26 (N 130752) | Only added a buff | Critical | `combat.rs:1753` | Bit 26 of `[4, 25]` means flying (C 175966) |
| Own state at spawn | `CPlayer::Create` clears the cached state and calls `SenseState` (N 50120, N 50364) | Cached without sending | Critical | `lobby_and_spawn.rs:2649` | The native client enables the skill icon only from this packet (`sub_48F650`, C 210257) |
| Cast checks | 9 delay, 22 no cloak, 13 combat mode, 28 already flying, 6 cost (N 80554) | Delay and cloak not checked | High | `combat.rs:2142` area | None |
| End of flight | Expiry, cloak removed, damage, other move mode, mounting a MAU (N 60775, N 55460, N 58076, N 96765, N 121058) | No link between buff and flight | High | `combat.rs:1847`, `inventory.rs:595`, `inventory.rs:663`, `movement.rs:610`, `mau_unit.rs:740` | None |
| Flight speed | Only with move type 2 **and** the booster effect (N 60742) | With move type 2 and a cloak | Medium | `combat.rs:510` | None |

Row 48 (`AF1F2`, Ride Mount) stays a plain buff. SynaptixGuard checks its own mount slot 15 for it, and
this server does not have that slot.

Unknown: whether this icon is the same thing as the "right-side 8-slot bar" of the playtest report.

## Domain 8: set items

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[7, 46]` result | 0 on, 1 off, 2 no such set, 3 pieces missing, 4 wrong tier, 6 was not on, 8 tier changed, 9 refused (N 90011, N 313382) | 0 or 1. Switching a set **off** answered 0, "on" | High | `combat.rs:2381` | The client acts only on 0, 1 and 8 (C 332765) |
| Embellishment slots | 7 (N 313659) | 4 | Medium | `combat.rs:449` | None |
| Grade check | `IsEquipAbleGrade` (N 55055) | Missing | Low | Not fixed: this server has no PvP grade yet | None |

**Must the server send `[7, 46]` by itself? No.** The native client counts the pieces and sends
`[7, 45]` after each equip change (C 192874) and once when it enters the world (C 145123).

**Infernal Dragon.** The armour "Infernal Dragon [Rare M]" is `i?c?m75` for Cora, with equivalents for
the other races. None of these codes is in any of the 1,373 rows of `SetItemEff.dat`. Only its amulets
(`iaeam01`, `iaeam02`) and rings (`iieam01`, `iieam02`) are, in `setem01`, which gives 3 effects for 4
pieces. So the armour has **no** set bonus in this data, on the original server as well. A bonus would
need a new row in the server and client tables: a content decision, not a bug fix.

**`setwc02`** works on the real tables. Four pieces give nothing. The fifth adds both effects (code 7:
defence rate, code 5: maximum HP and FP), and `[7, 45]` answers 0 with two effects.

## Domain 11: NPC stores

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[12, 14]`, `[12, 15]` | Sent when the character is created (N 50290, N 102801, N 102830) | Never sent | Critical | `lobby_and_spawn.rs:2649`, `trunk_and_cash_wire.rs` | Not decoded by the bridge yet. It needs `fTexRate` to show correct prices |
| Buy price | Price plus tax (N 256123) | No tax | High | `store_and_trunk.rs:589` | Show `price * (1 + tax)` |
| Sell price | Half price, less wear, less tax for items of the seller's race (N 256275) | Half price | High | `store_and_trunk.rs:803` area | Show the same formula |
| Gold items | Paid in gold | Paid in Dalant at the gold number | High | `store_and_trunk.rs:803` area | None |

**Why the Sell tab showed 0.** The client constructor sets its tax to 1.0, which is 100% (`sub_402110`,
float 5665). The Sell tab shows `half price * (10000 - tax * 10000) / 10000` (`sub_463F20`, C 185570),
which is 0 at 100%. Only `[12, 15]` changes that value (C 342380). For the same reason the Buy tab showed
twice the price that the server charged.

**This changes prices.** The tax without trade is 10%, so buying costs 10% more and selling an item of
your own race pays 10% less than before. The base is the constant `e_nTaxDft = 10` (N 31846, used at
N 288082), and the result is limited to 1% to 30% (N 287893).

**Two keys in `WorldSystem.ini` have no effect on native.** `_ReadEconomyIniFile` (N 288166) reads only
`Default_OreVal`. `Default_TaxVal = 33` and `Default_MgrVal = 1000` are never read, and neither key name
occurs in the native server exe. The manage value is the constant `e_nMgrDft = 1000` (N 31845). This
server parses both keys but does not use them. An earlier version of this document wrongly gave the tax
as 30%, taken from `Default_TaxVal`.

Simplified: native moves tax, ore rate and exchange rate with the trade volume of each race
(N 288035). This server has no trade history, so it sends the values native has without trade. The
exchange rate is the exception: we keep 1,000 Dalant per gold, and native without trade computes 2,000.
That is open for stage 4, as are the premium discount effects and point currencies.

Items that can still show 0 for a normal reason: a base price of 0 or 1, and items priced in points,
because the Sell tab has no visible field for them.

## Stage 2 of 6 (2026-12-27, on top of commit `a80026e`)

Covers the five bugs of the live playtest of `a80026e`, then Domain 16 (social), Domain 12 (bank) and
Domain 2 (lobby and spawn). **Nothing in stage 2 was tested with a real client.** The proof is source
reading plus tests that send the native-size packets.

### Stage 2 summary

| # | Playtest bug | Cause | State |
|---|---|---|---|
| 1 | Mailbox garbled, mail cannot be deleted | Every `[58, x]` layout was invented | Fixed. Mail is still lost at a server restart, see "Critical" below |
| 2 | `setem01` effect not in the tooltip | The client asks again after it enters the world, and we refused the repeat with code 9, so it showed the set as off | Fixed |
| 3 | Booster cloak: no icon, no flight | `[17, 4]` is 15 bytes and we demanded 16, so **every** normal skill buff was dropped | Fixed |
| 4 | Force and skill range too short | Range bonuses of items and buffs were missing | Fixed |
| 5 | Item belt (50 slots) scrambled after relog | The belt was saved without the kind of link and the storage place | Fixed, tested for all 50 slots |

### Still open: Critical

| What | Effect | Where |
|---|---|---|
| Mail, auction listings and unpaid auction money live only in memory | Items and money in them are **lost when the server restarts**. `world_post_mail` and `world_auction_listings` exist but nothing reads them | `post.rs`, `auction.rs`, `zs-db/m9_social_economy.rs` |
| Guilds live only in memory | Every guild is gone after a restart | `guild.rs`, `world_guilds` |
| Auction house packets are not native | Search, buy, price change and the seller's list do not work with the original client. Do not let players register items there yet | Table in Domain 16 |
| Quest data is not loaded | Goals and rewards are placeholders and no kill counts for a quest | `quest.rs` |

## The five bugs in detail

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[17, 4]` skill request | 15 bytes, the skill index is **one** byte (H 105385) | 16 bytes, two-byte index | Critical | `combat_wire.rs:308` | The Godot 16-byte form is still accepted. Move it to 15 bytes |
| `[7, 46]` for a set that is already on | 9, refused | 9 | High | `combat.rs:2466` answers 0 (a deviation, so that the tooltip stays on) | None |
| Cast and attack range | Weapon and force range plus item effect 26 and the range buffs (for example `AF002`, `AF00F`, `8F0C7`) | Base range only | High | `combat.rs:551`, `combat.rs:864` | A client range check must add the same bonuses |
| Item belt `[13, 17]`, `[3, 45]` | A key holds the kind of link and the index; items use their storage place | Kind lost, serial numbers saved | High | `link_board.rs:26` | `link_board_raw` now holds packed keys. A board saved before shows wrong until the slots are set again |
| Mail `[58, 1]` to `[58, 15]` | 247 / 5 / 46 / 225 / 1 / 5 / 5 bytes (H 104091) | Invented | Critical | `post.rs:353`-`558`, `economy_social_wire.rs:587` | **Changed.** `build_post_send_request`, `decode_post_list`, `decode_post_content`, `decode_post_result` must follow |

Mail rules now native: sending costs 5 gold, a mail carries gold but no Dalant, and a mail that still
holds an attachment can be deleted. Deviations: receiver errors (9, 10, 13) are answered at once and
take nothing, the receiver must be online, an amount of 0 is refused.

Open for range: the siege mode range, and the half widths, which the tolerance of 25 covers.

## Domain 12: account bank

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[34, 4]` download, every byte | Header and item rows (H 41660, N 108289), rows carry their serial | **Matches byte for byte** | - | `trunk.rs:265` | `decode_trunk_download` stays valid |
| `[34, 2]` success | Followed by `[34, 4]` (N 115319) | Not sent | High | `trunk.rs:239` | Expect `[34, 4]` after a new bank |
| `[34, 5]` new password | 44 bytes | 26 | High | `bank_wire.rs:523` | Not built by the bridge |
| `[34, 8]` extension result | 10 bytes | 3 | High | `bank_wire.rs:194` | Not decoded |
| `[34, 9]` place of an item | 6 bytes, one item | Other layout | Medium | `bank_wire.rs:566` | None |
| `[34, 10]` to `[34, 13]` split | 7-byte request, 9-byte result | 5 and 7 | High | `bank_wire.rs:594` | None |
| `[34, 25]` | 2 has a bank, 1 must pay, 0 free (N 117004, C 338076) | Reversed | High | `trunk.rs:190` | Use these values |
| Fee | Paid when an item is taken **out** (N 115806) | Paid when it is put in | High | `trunk.rs:145`, `trunk.rs:422` | Show the fee on taking out |
| Place | Needs the bank NPC nearby (N 256696) and the home map of the race (N 115824) | Not checked | High | `trunk.rs:101`, `trunk.rs:165` | None |
| Money limits | 1,000,000,000 Dalant (N 116850), 500,000 gold | Other limits | Medium | `trunk.rs:720` | Show the same limits |
| What may be stored | `IsExchangeItem`, `IsTrunkIOAble` | Not checked | High | `trunk.rs:131`, `m4_tables.rs` | `SynaptixData` needs both flags |

Deviations: a swap checks the race in both directions, and a split into the same stack is refused.
The extended bank came in stage 7. Open: moving worn items (code 44).

## Domain 16: social

### Trade, party, buddy

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[18, 13]` offer an item | 7 bytes: storage, `u32` serial, place, amount | 5 bytes, so no item could be offered | Critical | `dtrade.rs:452` | **Changed.** `build_dtrade_add_request` sends 5 bytes and is refused |
| Trade key `[18, 6]`, `[18, 22]` | Both clients must answer the key they were given | Never sent, never checked | High | `dtrade.rs:334`, `dtrade.rs:578` | **Changed.** `build_dtrade_ok_request` must return the calculated key, not zeros |
| Notices `[18, 3/15/18/21/25]` | 6 / 23 / 2 / 5 / 11 bytes | A 2-byte status | High | `economy_social_wire.rs:103` | Not decoded yet |
| Offered amount and new serials | Part of a stack; `[18, 25]` tells the first new serial | Whole stacks, serials unknown to the client | High | `dtrade.rs:635` | None |
| Error during a trade | Both windows close with `[18, 26]` | Window stayed open | Medium | `dtrade.rs:217` | None |
| `[16, 19]` member state | 17 bytes plus 3 for each effect, rates 0 to 10,000 (N 105571) | 20 bytes of raw values, and **never sent** | High | `party.rs:72` | `decode_party_member_update` already expects this and works now |
| `[16, 20]` to `[16, 26]` | HP/FP/SP rate after a change of more than 500 (N 118505), level, place, effects | Missing | High | `party.rs:751`-`774` | Not decoded yet |
| Order of members and new leader | The new leader moves to the front (N 95060) | Two members swapped places | Medium | `party.rs:496` | None |
| Party of two | A leave or a kick ends the party (N 48773) | A party of one stayed | High | `party.rs:381` | None |
| Party number | - | A leader who left and founded again wiped the old party | High | `party.rs:224` | None |
| Level gap | 10 levels, else `[16, 66]` (N 49099) | Not checked | Medium | `party.rs:162` | None |
| `[16, 32]`, `[16, 33]` | 1 byte to the asker, 23 bytes to the invited player | Swapped | High | `party.rs:592` | None |
| `[16, 29]` | 1 byte | 2 bytes, the client always read mode 0 | High | `party.rs:542` | None |
| `[13, 107]` party target | 20 bytes with map and place, set by the leader (N 117919) | 8 invented bytes, by anybody | Medium | `party.rs:678` | None |
| Back to the lobby | Leaves the party and the trade, buddies see it | Only a disconnect did | High | `lobby_and_spawn.rs:190` | None |
| `[31, 4]` buddy list | Name length, name, serial, online flag, map and region when online (N 76400) | Serial and a fixed name: garbled | High | `buddy.rs:288` | **Changed.** `decode_buddy_download` must follow |
| `[31, 8]` add | `[31, 11]` asks the other player, `[31, 10]` refuses | Other numbers and sizes | High | `buddy.rs:142` | New packets |
| `[31, 12]`, `[31, 15]` | `[31, 13]` 29 bytes to both, `[31, 16]` 5 bytes | Invented | High | `buddy.rs:206`, `buddy.rs:259` | New packets |
| `[31, 1]`, `[31, 2]`, `[31, 5]` | Buddy online, offline, moved | Missing | Medium | `buddy.rs:80`-`98` | New packets |

The cost of a party invitation by name is off on the original server too. `ItemConsume.ini` says `true`,
and native compares with `TRUE` in capitals (N 206190). The same is true for "all" chat.

Done in stage 7: the level bonus effect `0x35`, the loot author, regions. Open then: guild and
race targets of `[13, 107]`, the time limit manager and stealth in a trade.

### Chat

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Race, guild, trade and "all" chat | `[2, 11]` `_announ_message_receipt_udp`, types 4, 7, 8, 11, 14, 19 (N 77116-77800) | `[2, 10]` with other type numbers | High | `chat_and_gm.rs:665` | **Changed.** The bridge does not decode `[2, 11]`: these channels stay silent in Godot until it does |
| Map chat | `[2, 10]` type 9, own race, can be switched off | Type 10, switch ignored | Medium | `chat_and_gm.rs:629` | Type is 9 |
| Party chat | To the whole party | Only heard when the party's founder spoke | High | `chat_and_gm.rs:594` | None |
| Whisper echo | Names the receiver (N 77012) | Named the sender | Low | `chat_and_gm.rs:525` | Show "to name" |
| `[2, 1]`, `[2, 8]`, `[2, 17]` | Operators only, no effect, stored greeting | **Any player could send a system message to everybody** | High | `chat_and_gm.rs:276` area | None |
| `[2, 13]` | Guild master and committee | Shown to the whole race as trade chat | High | `chat_and_gm.rs:793` | Godot uses 13 for trade. Trade is `[2, 20]` |
| Trade chat `[2, 20]` | 1,000 Dalant a line, own race | Free | Medium | `chat_and_gm.rs:730` | Show the cost |
| Race chat `[2, 6]` | Only the race leaders (N 77216) | Everybody | Medium | `chat_and_gm.rs:718` | With no elected leader nobody can use it |
| `[2, 101]` | Up to 4 receivers, `[2, 102]`, `[2, 103]` | Sent back to the speaker | Medium | `chat_and_gm.rs:817` | New packets |

`client_session.gd:825` maps the type numbers wrongly: party is 3, not 1; guild is 7 on `[2, 11]`, not 2;
a system line is 0, not 7.

### Quest

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[24, 1]` new quest | 14 bytes (N 107821) | A 5-byte progress packet, read by the client as a new quest | High | `quest.rs:63` | New layout |
| `[24, 5]` done, `[24, 6]` progress | 1 and 4 bytes | `[24, 2]` 14 bytes, `[24, 1]` 5 bytes | High | `quest.rs:128`, `quest.rs:161` | New numbers |
| `[24, 18]`, `[24, 50]` | 1 byte each, `0xFF` = refused give-up | 6 and 2 bytes | High | `quest.rs:63`, `quest.rs:200` | New layout |
| `[24, 3]` select | Only for a waiting quest | Gave any index as a quest | High | Ignored now, nothing is ever offered | None |
| `[24, 12]` | Does not exist | Sent | Low | Removed | None |
| NPC distance | 60 to talk, 80 for the list (N 98473, N 98589) | 100 | Low | `quest.rs:233`, `quest.rs:267` | None |
| Quest data, goals, rewards | `Quest.dat` and the event tables | Placeholders | **Critical** | **Open** | `SynaptixData` needs `Quest.dat`, 2,408 bytes a row |

### Auction house and guild

Stage 2 found these packets wrong and left them open. Stage 4 replaced them all, see below.

## Domain 2: lobby and spawn

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[3, 4]` base download | 274 bytes, 33 fields (H, N 103300-103470) | Same order and sizes | - | None needed | None |
| `[3, 6]`, `[3, 8]`, `[3, 10]`, `[3, 12]`, `[3, 14]`, `[3, 15]`, `[3, 55]`, `[3, 57]` | Rows of 21, 2, 11, 14, 63, 18, 5, 9 bytes; the statistics block is 320 | Same order and sizes | - | None needed | None |
| `[3, 31]`, `[3, 32]` | 68 and 42 bytes | Same | - | None needed | None |
| `[3, 45]` / `[3, 50]` | 157 / 954 bytes | Same layout; the contents of `[3, 45]` were wrong | High | `link_board.rs:26` | See bug 5 |
| `[3, 16]` to `[3, 36]` objects | 6 to 35 bytes | Same sizes | - | None needed | None |
| Item serials, 0-based | Equip, embellish, bag, force, animus, amine, bank, extended bank (N 122507) | Same order for what we store | - | None needed | When animus or amine items are loaded from the database one day, they must take their serials between force and bank |
| `[1, 23]` answer to `[1, 22]` (restore a character) | 74 bytes with the character | 5 bytes with a time and "success" | Medium | Stage 7 | None |
| `[3, 24]` | Two meanings: monster removed, and 202 bytes of item storage refresh (N 102588) | Only the first | Low | None needed: the original never calls the second | None |
| `[3, 40]` revive offer, `[3, 44]`, `[3, 47]`, `[3, 56]` skill delays (130), `[3, 58]`, `[3, 60]` potion delays (156), `[3, 61]` | Sent | Never sent | Medium | Open: the client does not show delays that are still running after a relog | New packets |

Checked by layout and size, not by a capture of the original server.

## Contract changes of stage 2

`docs/contract/protocol.json`, `PROTOCOL.md` and `bridge.md` follow this table. `SynaptixClient` was not
touched. It needs changes for: `[17, 4]` (still works), `[58, x]`, `[18, 13]`, `[18, 22]`, `[31, 4]`,
`[2, 11]`, `[2, 20]` and the quest packets. `SynaptixData` needs `Quest.dat`, the two bank flags, and the
packed keys of the item belt.

## Stage 3 of 6 (2026-12-27, on top of commit `50b502c`)

Covers Domain 4 (vitals), 5 (combat), 6 (buffs), 7 (experience, mastery, class), the combat part of 13
(monsters) and 14 (animus, MAU, tower, trap, siege). **Nothing in stage 3 was tested with a real client.**
The proof is source reading plus tests, many of them on the real `RF_Bin` tables.

The damage, hit, defence, HP, EXP and mastery numbers that ran before had no native source at all. They
were replaced, not adjusted. File names below are in `crates/zs-sim/src`.

### Combat

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Attack points of a normal hit, skill and force | N 159936, N 161430, N 160067 | Invented constants | Critical | `attack.rs:185` | Damage numbers change everywhere |
| Damage after defence, body part, shield block | N 162226, part weights N 31354 | Invented | Critical | `attack.rs:239` | Damage `-2` in a hit is a block, `-1` a counter, `0` a miss |
| Element resistance | Each element is weak against one other (N 162511) | Invented | High | `attack.rs:307` | None |
| Hit and dodge | Per part, 5 to 95 % range by N 59580, monsters N 146617 | Invented | High | `attack.rs:106` | None |
| Critical hit | 125 / 50 curve in the attack roll (N 159936) | Invented | High | `attack.rs:290` | None |
| Area, cone and line attacks | N 160497, N 160728, N 160227; groups 4 to 7 | Groups 5 and 7 did nothing | High | `attack.rs:334`, `battle.rs:708` | None |
| Delay of the normal attack | Weight of armour, weapon and shield (N 54898) | Fixed value | High | `player_attack.rs:275` | The client already computes the same |
| Shared delay | 1000 ms between a skill and a normal attack (N 75773-76040) | Missing | High | `player_attack.rs:117` | `[5, 6]` code -5 |
| Weapon type | Force needs a staff, bow needs arrows, launcher needs class and siege kit; code -9 (N 73049-73909) | Not checked | High | `player_attack.rs:775` | Show code -9 |
| Range tolerance of 25 | Does not exist | 25 | Low | Removed. Half widths of both sides count instead (N 73049) | None |
| Counter attack | The target hits back at once (N 159440), `[5, 24]` code 0 (N 164081) | Missing | Medium | `battle.rs:819`, `battle.rs:853` | New packet, 11 bytes |
| Weapon effect on a hit | N 75173 | Missing | Medium | `player_attack.rs:787` | None |
| Defence points | A hit wears the armour down (N 58090), at 0 the defence drops (N 58777) | Missing, wrong maximum | High | `battle.rs:1009` | `[17, 114]`, `[11, 133]` |
| Reflect | Effects 54 and 42 (N 58062) | Missing | Low | `battle.rs:914` | None |
| Siege mode `[28, 1]` | Needs a kit (table 27) that fits the launcher; 11 result codes (N 112664) | Always allowed | High | `dark_hole.rs:528` | A client must send the serial of a real kit |

### Vitals, EXP, mastery, class

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Maximum HP, FP, SP | N 57578-57720 with class points (N 60795) | Invented | Critical | `mastery.rs:300` | Values change for every character |
| Recovery | Each 2 s: walking, standing, sitting; running costs SP (N 54411) | **Did not exist** | Critical | `growth.rs:183` | None |
| EXP of a hit and a kill | 70 % by damage, 30 % for the kill, level gap -10 to +3 (N 56347, N 69855) | Invented | Critical | `growth.rs:413` | None |
| EXP to level | `Exp.dat` (N 57072) | Invented curve | Critical | `growth.rs:524` | `SynaptixData` needs the text limits of `Exp.dat` |
| `[11, 4]` EXP | `u32` rate (N 106015) | `[11, 13]`, two bytes, which the original client does not use for EXP | High | `growth.rs:578` | **Changed.** The bridge only decodes `[11, 13]`: the EXP bar stands still until it reads `[11, 4]` |
| EXP lost at death | N 51965-52030, recovery item N 51569 | Fixed share | Medium | `growth.rs:651` | None |
| Party EXP | N 57825, N 31353 | Invented | High | `growth.rs:413` | None |
| Mastery (PT) | Counters, tiers and limits per class (N 46873, N 61074) | Invented | Critical | `mastery.rs:50`, `growth.rs:244` | PT needs a hit of at least 1 % of the target's HP |
| Class change `[11, 5]` to `[11, 9]` | Level, reward items and mastery (N 78110-78500) | Partly | High | `growth.rs:808` | `[11, 5]`, `[17, 8]` are new |
| Class reset `[11, 24]` | Gold first, counter rises even on failure (N 79013-79092) | Other order | Medium | `growth.rs:1024` | None |
| Town or field | `[4, 34]`, 1 byte, 255 is no town (N 60863) | Never sent | Low | `growth.rs:164` | New packet |

### Skills, forces, lasting effects

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Lasting effects | 8 helpful and 8 harmful places, replace and expire rules (N 162779-163149) | Partly | High | `effects.rs:309` | None |
| Newest effect | `[17, 17]` 7 bytes to everybody near (N 164058) | Never sent | Medium | `effects.rs:589` | New packet: the effect shown on others |
| One-time effects (heal, revive, taunt, drain, dispel ...) | 37 functions (N 81479-82940) | Did not exist | Critical | `effects.rs:1235` | `[17, 24]`, `[17, 31]` 16 bytes, `[3, 40]` 9 bytes, `[3, 48]` |
| Auras | N 80824, N 84168 | Missing | High | `effects.rs:690` | None |
| Who may be a target | N 164531 | Partly | High | `effects.rs:237` | None |
| Hiding | An attack shows the player for 30 s, the effect stays (N 163342, N 165216) | Effect removed | Medium | `effects.rs:551` | None |

### Monsters

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| HP, attack, defence, speed, range | `MonsterCharacter.dat` (N 144693, N 152365, N 151290) | By level | Critical | `monster.rs:353` | `SynaptixData` must keep these columns |
| `wStateInfo` | Bits: 0 runs, 1 effect, 6 fights (N 145021) | A number from 0 to 5 | High | `monster.rs:168` | **Changed.** Read bits, not a number |
| Money from a kill | None: native monsters drop items only | `level * 25` Dalant | High | Removed | Income drops. No `[11, 19]` after a kill |
| Healing on the way home | Only bosses recover (N 144960) | Full HP | Medium | `monster.rs:979` | None |
| Targets | Players, animus and towers (N 153370) | Players | Medium | `monster.rs:1127` | None |

### Race specials

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Animus charms | Items of storage 4; HP, FP and EXP are in the item (N 99751, N 135587) | A separate list that was **never filled**: no Cora could own one | Critical | `animus.rs:379` | `[22, 12]` 7 bytes, `[22, 14]` 10 bytes |
| Animus growth, attack, heal | N 133220-133922 | Invented | High | `animus.rs:706`-`998` | None |
| MAU price and HP | `UnitFrame.dat`: 1,000,000 Dalant plus tax; HP 363,000 / 176,000 / 110,000 (N 119567) | Invented | High | `mau_unit.rs:313` | None |
| MAU delivery, debt, parts, bullets | N 119783-121340 | Partly | High | `mau_unit.rs:384`-`978` | `[23, 21]` 5 bytes, `[5, 23]` 5 bytes |
| MAU at 0 HP | Frame destroyed (N 58190) | Kept | - | Owner decision: kept, `mau_key_destroy_on_zero_hp = false` | None |
| Guard tower | Class skill, materials, building time 180 s and more; the tower comes back as an item (N 80880-83480) | Free, instant, 10 minutes | High | `tower_trap.rs` | `[4, 14]` tells the seconds built, not the seconds left |
| Trap | Only enemy players set it off (N 143204-143690) | Monsters too | High | `tower_trap.rs` | None |
| Rings, amulets, bullets `[7, 11]` | Any of 7 places, at most 2 rings, 2 amulets, 3 bullets, level and race checked (N 87371, N 118592) | Fixed places, nothing checked | Medium | `inventory.rs:587` | Codes 4, 5, 6, 8 |

### Two follow-ups of the playtest of `50b502c`

| Report | Cause | State |
|---|---|---|
| The bank offers "Set-up storage" on an existing bank | The client reads the number of open bank places from byte 264 of `[3, 4]` (`byUseTrunkSlotNum`). We sent 0 | Fixed, needs a look in the client |
| `setem01` shows nothing | On the server the four pieces are found and the answer is `[7, 46]` {0, 1340, 3}, the same bytes as for `setwc02`. Cause in the client: **unknown** | Open. The log line `[7, 45] set effect request` holds `reply_ret` and `matched_pieces`; please send it after equipping the four pieces |

### Deviations and open points of stage 3

- A counter attack cannot be countered again. A monster that never turned counts as seeing its target.
- Monster emotions and skills, `[5, 24]` code 1, the "Q" bullet and the play time limit came in stage 7.
- The level limit belongs to the character, as in the original: 50 at first (N 128004), raised by quests
  (N 98855) up to 80 (`Exp.dat`, N 123503). A character that is already higher keeps its level. `%lv`
  raises the limit too. Column `world_characters.max_level` is new.
- The pieces of `setem01` need **level 75**. Below that the server now refuses them with code 4, as
  native does (N 118592). Test with `%lv 75`.
- Existing characters keep their stored EXP and PT counters, so their percent and PT
  look different after this update.

## Stage 4 of 6 (2026-12-27, on top of commit `50b502c`)

Trade by auction, guilds, guild battles, crafting, mining, money exchange and the cash shop. The wire
formats that stage 2 listed as wrong under "Auction house and guild: open" are all replaced.
**Not tested with a real client.** The proof is source reading plus tests on the real `RF_Bin` tables.

### Auction house (unmanned trader)

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Where the item is | It stays **locked in the seller's bag** until it is sold or taken back (N 366439, N 370949) | Taken out of the bag; a restart lost it | Critical | `auction.rs:329` | Show a locked bag item |
| Register `[30, 4]` | 25 bytes; answer `[30, 28]` 25 bytes or `[30, 29]` 7 bytes (N 368975, N 368943). Order of the checks N 370857 | Invented 9-byte answer | Critical | `auction.rs:329` | New layouts |
| New price `[30, 9]` | Answer `[30, 10]` 20 bytes (N 371212, N 367764) | 8-byte request, invented answer | High | `auction.rs:455` | New layouts |
| Take back `[30, 11]` | Answer `[30, 12]` 7 bytes (N 371369, N 367868) | Invented | High | `auction.rs:501` | New layouts |
| Search `[30, 32]` | `[30, 33]` 499 bytes, 10 rows a page (N 371565, N 369186-369270); groups from `UnmendTrader.xml` (10 divisions, 220 classes); a version number per group (N 401360) | A short invented list | High | `auction.rs:541` | New layout |
| Buy `[30, 30]` | 93 bytes, up to 10 items; answer `[30, 31]` (N 371528, N 366205); the seller gets `[30, 9]` 14 bytes (N 369156) | One item, 8 bytes | Critical | `auction.rs:641` | New layouts |
| Register again `[30, 34]` | 152 bytes; the original always answers 99 in `[30, 37]` (N 371652) and the item comes back | Other struct | Medium | `auction.rs:826` | New layout |
| Limits | 72 hours (N 26222), 5 offers, 10 for the third class (N 366946-366973), price limit N 370912, fee N 370907 | Other numbers | High | `auction.rs` | None |
| Tax | 5 to 20 % from the seller, set by the race leader (N 309487-309585); shares for guilds N 367625, N 375408 | Fixed | Medium | `auction.rs:525` | `[30, 24]` 26 bytes, `[13, 102]` 25 bytes, `[13, 119]` |
| At login | `[30, 25]` own offers, `[30, 26]` sold while away, `[30, 38]`, `[30, 39]` (N 366978, N 370271, N 370443, N 370561, N 309365) | Never sent | High | `auction.rs` | Four new packets |
| Staff accounts | Cannot register (21) and cannot buy from players (35) (N 365607) | Allowed | Medium | `auction.rs` | Test with normal accounts |

Our deviations: an offer that is still running cannot be registered again (203, it stays locked); the price
limit is also checked for a new price; a payment that would pass the money limit of the seller waits
(the original deletes it, N 366640); the answers come in the same tick because the database works behind.

### Guild

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Found a guild | A party of 8 of one race, each with a class and a level; codes N 84591-84876. The new guild has **no master**, the members vote one (matter 6, N 251320) | One person, invented fee | High | `guild.rs:370` | New layouts |
| Service mode | `ReleaseType = Release` (N 206040-206090): staff accounts cannot found or join. In internal mode a small party of staff can | Missing | Medium | Config `[world] release_service_mode`, default true | None |
| Download `[27, 5]` | Members, applicants, money history; order N 251840 | One invented packet | Critical | `guild.rs:502` | New layouts |
| Join, cancel, accept, leave, expel | N 84880-85144, N 85799-85935; 50 members, 32 applicants | Partly | High | `guild.rs:565`, `guild.rs:635`, `guild.rs:720` | New packets |
| Proposals and votes | N 85222, N 85298, N 85335, N 251405, loop N 250976 | Never sent | High | `guild.rs:834`, `guild.rs:906` | New packets |
| Guild money | Limits 1,000,000,000 Dalant and 500,000 gold (N 85418, N 355520) | None | High | `guild.rs:953` | `[27, 37]` 42 bytes |
| Manage | Expel N 253453, pay N 253486, emblem N 253539, committee N 253652 (at most 3), battle N 253595 and N 253959 | Partly | High | `guild.rs:994` | New layouts |
| Grade and ranking | Daily at 23:40, power = levels + points / 10,000 (N 207016-207030, N 254801, N 250700) | Missing | Medium | `clock.rs` | `[27, 31]`, `[27, 32]`, `[27, 115]`, `[13, 37]` to `[13, 41]` (N 302760, N 303560) |
| Bonus of the master | Grades 3 to 8: 3, 6, 9, 12, 16, 20 % attack and defence (N 446523-446790) | Missing | High | `guild.rs` | `[27, 120]` |
| Honour guilds | N 254941-255710, mark `[27, 122]` | Invented | Medium | `guild.rs:1187` | New layouts |
| Rooms | 5 or 20 million Dalant, 7 or 30 days, grade 2 or 3, 100 people; success is code **10** (N 316969-317110, N 86385-86740) | Missing | High | `guild_room.rs:79`, `guild_room.rs:143` | `[27, 103]`, `[27, 105]`, `[27, 107]`, `[27, 110]` |

Open: vote stop sends the real key (the original has a bug there, N 251186); the second answer "2" after leaving
a room (N 86692) is not copied; the region number in `[27, 44]` and `[27, 46]` came in stage 7; the guild that
wins the week does not own the settlement tax (around N 304000).

### Guild battle

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Booking | Guild matter of the leader, the other guild accepts, next day only; codes N 253595-253650, N 252800-252850, N 253959-254035 | Three invented packets | High | `guild_battle.rs` | New layouts |
| Course | 10, 5 and 1 minute notices, 30 minutes of battle, result, way home (N 440190, N 438560, N 443204, N 444785, N 444920) | Missing | High | `guild_battle.rs` | `[27, 55]`, `[27, 65]`, `[27, 76]` to `[27, 79]`, `[27, 87]` to `[27, 89]` |
| Gravity stone and goals | N 442948, N 157480-157790, N 440071, N 136370 | Missing | High | `guild_battle.rs:930`, `guild_battle.rs:1074` | `[3, 51]` to `[3, 53]`, `[4, 171]` to `[4, 175]` |
| Rules of attack | Only the other side; the carrier gives and gets no area damage (N 74124-74175, N 160205-160230); no loss of points or EXP (N 55927, N 57029) | Missing | High | `guild_battle.rs`, `battle.rs` | State bits 23 and 24, `byColor` is the side |
| Points | 200 for the winner, 50 each for a draw, 10 for the loser (N 440809-440900) | Missing | Medium | `guild_battle.rs` | None |

Unknown: the order of equal ranks (it is in stored procedures we do not have). Open: portals and recalls inside
a battle (N 82984-83020) are not blocked yet.

### Upgrade, making, combining, boxes

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Upgrade `[7, 17]` | The tool is **never checked**; order of the errors, up to 4 jewels, item kind must fit the talic (N 88725-89210, N 46664) | A tool was needed, other order | High | `crafting.rs:450` | Codes 1 to 13, 100 to 102 |
| Downgrade `[7, 19]` | Gives the last talic **back** (N 89211-89410) | The talic was lost | High | `crafting.rs:524` | None |
| Make `[7, 15]` | Class, tool, mastery and the exact materials; success rate; a specialist picks better items (N 87640-88008) | Made anything from any list | Critical | `crafting.rs:668` | Up to 100 materials |
| Combine `[7, 28]` | Fee and materials from `ItemCombine.dat` (N 88010-88341) | Materials not compared | Critical | `crafting.rs:779` | The request starts with recipe u16 and stack serial u16; answers `[7, 29]` 22 bytes, `[7, 61]` 29 bytes |
| Hero NPC `[7, 32]`, `[7, 35]` | `CombineTable.dat`; the result waits until the player takes it, also after a relog (N 290440-291530) | Given at once, invented rates | Critical | `crafting.rs:952`, `crafting.rs:1217` | 37 → 308 bytes, 30 bytes → `[7, 36]` |
| Boxes `[7, 30]` | `BoxItemOut.dat` with level limits (N 88385-88724) | Missing | High | `crafting.rs:869` | New: `[7, 31]` 14 bytes, `[7, 62]` 21 bytes |
| Fanfare `[7, 58]` | 31 bytes for upgrades, made items, boxes and loot (N 110188-110270, N 89585) | Never sent | Low | `crafting.rs:274` | New packet |

Our deviations: a jewel without a row answers 7 (the original says nothing); when a specialist's item is of another
kind the item of the recipe is made (the original uses the row number in the wrong table, N 87951); a waiting
Hero NPC result always blocks the next one (the clock of the original can wrap and lose it).
Each chance is an own random number, not the shuffled table of the original. Same rates.

### Mining and ore

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Where | Inside a real vein of the map, three rings with own ore grades that change every 30 minutes (N 170543, N 170690, N 168808) | Anywhere on the map | Critical | `mine.rs:51` | None |
| Needs | A mining tool in the hand and a battery; codes N 100397 | Not checked | High | `mining.rs:165` | `[14, 2]` codes 1, 2, 4, 5, 7, 8, 9, 12, 26, 27, 28 |
| Time | 10 to 30 s, 300 s on a poor vein; the battery loses the same number (N 101225-101260) | Fixed 5 s | High | `mining.rs:317` | `[14, 6]` ends one dig; ask again for the next |
| Stock of the world | 297 × players × percent (N 448564-449073); empty = code 27 | None | Medium | `mining.rs:66` | `[14, 68]`, `[14, 69]`, also at login |
| Processing | Fee from the ore, results by `OreCutting.dat` (N 100828, N 100955, N 101324) | Invented fee and results | Critical | `mining.rs:359` | None |
| Leftovers | Sold for half their gold value when the window closes (N 101141) | Lost without an answer | High | `mining.rs:511` | New: `[14, 14]` 5 bytes |

Open until stage 5: the mining ticket after a war, and the refill of the stock when a war starts. Stage 7 added
personal machines and premium speed.

### Money exchange and cash shop

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Rate | 1000 to 3000 by the trade of the race; equal trade gives **2000** (N 287925, N 288130) | 1000 | High | `store_and_trunk.rs:111` | `[12, 14]`, `[12, 15]` tell the rate |
| Exchange `[12, 10]`, `[12, 11]` | 10 % tax both ways, only at the bank, else 13 (N 113585-113833) | Anywhere, no tax on the way to gold | High | `store_and_trunk.rs:849` | Codes 1, 2, 3, 13 |
| Cash shop price | Price, item, kind and discount must be those of the table (N 322555, prices N 237888) | **The price of the client was believed: any item for 1 cash** | Critical | `store_and_trunk.rs:933` | Send the shown price. `CashShop_str.dat`, column RU |
| Error `[57, 0]` | 1 byte (N 331828) | Silence | Medium | `bank_wire.rs:461` | New packet |
| Balance `[57, 2]` | Real balance (N 326176) | Always 0 | High | `store_and_trunk.rs:1087` | None |
| Paid but not delivered | Everything is paid back (N 320537) | Cash lost | Critical | `store_and_trunk.rs:1028` | Code 15 |

The rates, sales and coupons came in stage 7. All sales are off in `cash_discount.ini`.
An order that costs nothing is refused (4).

## Stage 5 of 6 (2026-12-27, on top of commit `50b502c`)

Quests, PvP points, chip war, council, nuclear bomb, potions, recall, dungeons, portals and the database.
**Not tested with a real client or a live database.** The proof is source reading plus tests, most of
them on the real `RF_Bin` tables.

### Quests

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Quest data | `script/Quest.dat` (2,790 rows of 2,408 bytes) and nine event tables of 2,184 bytes (N 270355-270470) | A few invented quests | Critical | `quest_tables.rs:99` | `SynaptixData` must import these tables; the old rows in the database are deleted once |
| Quests of an NPC `[24, 11]`, `[24, 14]` | List N 98589, N 269539; take N 98437, N 98148; conditions N 269693-270056 | Invented | Critical | `quest.rs:341`, `quest.rs:378` | New layouts |
| Progress | Hunt, bring, talk, watch, brief, level and race kill (N 97783, N 97858, N 270126-270280) | Hunt only | Critical | `quest.rs:585` | `[24, 4]` |
| Reward | N 98803-99030: EXP, money, items, mastery, PvP points; a chosen item N 98255 | Invented | Critical | `quest.rs:778` | `[24, 7]`, `[24, 8]`; answer the choice with `[24, 3]` |
| Time limit | Checked every 10 s (N 269345, N 270664) | Missing | High | `quest.rs:899` | None |
| Lists at login | `[3, 12]` and `[3, 57]` (N 103643, N 103682) | Empty | High | `quest.rs:941` | Both lists are filled |
| Level limit | 50 until a level quest is done, then 56 and 80 (N 270282) | 80 for everybody | High | `quest.rs:877` | Show that EXP stops at the limit |

Facts of the shipped data (corrected 2026-12-29): the level-up quests and their class conditions do not match
because our copy of `QuestLvUpEvent.dat` is damaged ("00001", "0000C"), not because of the original (N 270337,
N 48479 is an exact compare). The 2021 copy has "1" and "CWB0" and works. The race kill rows ("00100") are the
same in every copy we know and never match. NPC quests, class promotion and the level limit are not affected.
A given-up quest that cannot be repeated is closed for ever (N 98531). The level limit quests are:

| Race | At level 50 | At level 56 |
|---|---|---|
| Bellato | `Q004502` (NPC `030F0`) | `Q004869` |
| Cora | `Q034502` (NPC `040F0`) | `Q034869` |
| Accretia | `Q064503` | `Q064869` |

Simplified, because no row of the data uses it: area, dummy, skill and force conditions, and fail conditions
other than time. A failed quest event is not queued.

### PvP points

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Points of a kill | N 56909; 3 % loss limit a day (N 132706-132985) | Fixed amount | High | `pvp.rs:226` | `[11, 10]` f64 |
| PvP cash | Collected in the day, paid the next day, level 40 and a class needed (N 56757-56905, N 447757) | Missing | High | `pvp.rs:272` | `[11, 11]` 9 bytes, `[11, 15]` |
| Order view | `[13, 124]`, `[13, 125]`, `[13, 126]` (N 50512, N 448004, N 448095) | Missing | Medium | `pvp.rs:123` | New packets |
| Long absence | A calendar month away costs 20 % (N 50909-50985) | Missing | Medium | `pvp.rs:130` | `[25, 28]` type 1 |
| Talic recovery | `[12, 19]`, `[12, 21]` (N 115001-115080) | Missing | Medium | `pvp.rs:363` | `[12, 20]`, `[12, 22]` |
| Chaos | N 74160-74380, N 56795-56835; no mastery from the own race | Partly | High | `pvp.rs:190` | State bits 27 and 28 |
| Ranking | N 347820-348610, grade from `Grade.dat` (N 122595) | Invented | High | `ranking.rs:151` | `[13, 19]`, `[13, 20]` |

### Chip war and holy stone

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Schedule | `schedule.dat`: 6:00, 14:00, 22:00 with a notice one hour before (N 446100-446400) | Fixed interval | Critical | `chipwar.rs:819` | `[25, x]` scenes; `[251, 3]` still works |
| Scenes | Battle, wait, keeper open, keeper guard, keeper die (table N 25969, N 265233-265635) | Four invented phases | Critical | `chipwar.rs:651` | Use the scene codes |
| Stone HP | Base x 5, 8 or 11 by war (N 266058) x online / 1500, limits 0.5 and 2 (N 266027) | Fixed | High | `chipwar.rs:585` | Rate x 10000 |
| Winner and runner | N 266232-266400; the runner must reach the mine N 265885 | First kill wins | Critical | `chipwar.rs:924`, `chipwar.rs:836` | New `[25, x]` |
| Keeper | N 138749-139455; killing it N 265816 | Invented | High | `chipwar.rs:994`, `chipwar.rs:1083` | Object kind 6 |
| War items | N 140560-140740, N 139690-139815; who may take N 267559 | Missing | High | `chipwar.rs:1183` | `[3, 20]` box code |
| War quest and points | N 265958, N 98629, N 267376, N 267445 | Missing | High | `chipwar.rs:1232`, `chipwar.rs:1305` | `[25, 22]` to `[25, 28]` |
| Mining right | Ticket of the won war (N 99370-99700) | Race only | High | `chipwar.rs:1387` | Mining code |
| Race buff | N 415675-416280 | Missing | Medium | `chipwar.rs:1455` | `[17, 25]`, `[17, 36]`, `[17, 37]` |

**An error of the original that we keep:** at the end of a war N 267376 takes *all* points from a player who
owns fewer points than the amount, also when the amount is a reward. Owners of enough points gain.

Stage 7 added the race win rate, golden box and personal machines, and says why the rest is not needed.

### Council: patriarch, vote, tax, punishment, nuclear bomb

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Weekly steps | Register Tuesday to Saturday 18:00, vote to Sunday 22:00, office on Monday (N 296132, N 296249) | On demand | Critical | `patriarch.rs:331` | `[56, 1..17, 255]` |
| Candidate | 10,000,000 Dalant and PvP grade 3 (N 294225-294460); eight go on (N 292815); refund N 296339 | Missing | High | `patriarch.rs:596` | Codes in the table of `[56, x]` |
| Vote | Level 50, second class, 10 h of play since the last vote (N 297959-298110) | Everybody | High | `patriarch.rs:640` | None |
| Appoint and discharge | N 294900-295388 | Missing | High | `patriarch.rs:745` | `[13, 101]` 222 bytes |
| Tax | Set by the first appointed seat (N 119120-119210); valid from the next day (N 309487) | By the patriarch, at once | High | `patriarch.rs:890` | `[13, 119]` |
| Punishment | A race vote, 4,320 minutes (N 119051, N 201010, N 62231) | At once | High | `race_vote.rs:256` | `[26, x]` |
| Race vote | N 291990-292297, N 121560-121680 | Invented | High | `race_vote.rs:114` | `[26, 2/3/4/6/7/33]` |
| Nuclear bomb | N 141427-142880 | Missing | High | `nuclear.rs:166` | Result is `[60, 0]` (was `[60, 3]`); `[60, 3..10]` |

Our deviations: a new server waits for the next step of the week; when the server was off on Sunday the
votes are counted at the next start; the bomb item must come from the trap table.

### Potions, recall and portals

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Potion `[7, 7]` | Checks N 403764-404090, effect N 404093-404482, delay for each kind | Invented amounts | Critical | `potion.rs:128` | `[7, 8]` codes, 25 = refused, potion stays |
| Time potions | N 404980-405165 | Missing | High | `potion.rs:534` | `[3, 60]` 156 bytes, `[7, 109]`, `[7, 110]` |
| Recall answer `[17, 34]` | **0 is yes, 1 is no** (N 248892) | Reversed | Critical | `recall.rs:203` | Send 0 for yes |
| Recall request | N 248418, 60 s (N 248576) | Partly | High | `recall.rs:118` | `[17, 32]` 18 bytes, `[17, 33]`, `[17, 35]` |
| Teleport to a player | N 82945-83095 | Partly | High | `recall.rs:285` | `[17, 43]`, `[17, 45]` |
| Portal `[8, 1]` | Order of the checks N 95700-96055: 19, 1, 2, 3, 4, 5, 6, 7, 8, 21, 20, 23. The player must **stand in the portal** (7); GMs need not. Tickets N 95600. A random place in the target portal | Race and level only, fixed place | High | `movement.rs:881` | The client must walk into the portal before `[8, 1]` |

The ship codes and the kinds 47, 54, 57 came in stage 7. Kinds 58 to 64 and 76 have no function in the original (25).

### Dark hole (dungeons)

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Scripts | `Quest/Index.ini` and 45 text files (parser N 261377-261860, N 262155) | None | Critical | `dungeon_tables.rs:613` | All 45 load and fit their maps (test) |
| Open `[35, 201]` | Only with a dungeon item; codes 28, 3, 16, 20, 13, 2, 1, 100, 17, 19, 4 (N 79175). **One hole on the whole server** (N 157434) | Any item number | Critical | `dungeon.rs:293` | `[35, 202]`; the hole is `[35, 101..104]`, not `[3, 202]` |
| The hole | Open for 15 s (N 157084) | No limit | High | `dungeon.rs:884` | None |
| Enter `[35, 203]` | N 79329, N 259658; no way back in (N 259590) | Invented | High | `dungeon.rs:428` | `[35, 204]`, `[35, 206]`, `[35, 208]` |
| Own copy of the map | A layer for each dungeon | Everybody saw everybody | Critical | `battle.rs:83`, `dungeon.rs:657` | None |
| Missions | Jobs, new monsters, changes, areas, time (N 258040-259485) | One kill count | Critical | `dungeon.rs:941`, `dungeon.rs:1002` | `[35, 5..13]`, `[35, 16..19]` (N 260011-260710) |
| Reward | N 258634, N 99050-99265 | Invented | High | `dungeon.rs:1181` | `[35, 212]` (N 110393) |
| Portals inside | Only when the mission opened them (N 95700-96055) | None | High | `dungeon.rs:1259` | `[8, 2]` codes 15 to 18 |
| Monsters of dungeon maps | Never from the normal respawner (N 177009) | Spawned outside a dungeon | Medium | `spawner.rs` | Dungeon maps are empty without a dungeon |

We follow two odd points of the original: the members go home at the first loop after the last mission, about
one second later (N 258040), so there is almost no time to loot; monsters that come back in the **first**
mission never do (N 258519). Ours alone: items left on a closed layer vanish without a message, and a broken
script closes only its own dungeon. The time limit (code 28) came in stage 7.
The GM command `%passdungeon` finishes the current mission (`pass dungeon`, N 225983).

### Atmosphere sync `[251, 1..4, 10, 11]`

Our own extension; the native client and server have no major 251, so there is no native line. Checked: stock
clients never get it (`atmosphere.rs:57`). Two faults fixed: the day clock assumed
50 ms ticks whatever the setting (`atmosphere.rs:247`), and `[251, 11]` always said a party
has 8 places, also in the 12 place mode (`atmosphere.rs:104`).

### Database

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Guilds, auctions, mail, council, war, ore, rooms | Stored | **Lost at every restart** | Critical | `persist.rs:401`, `persist.rs:423` | None |
| Items and money of a trade | One transaction with the characters | Separate | Critical | `persist.rs:575` | None |
| Autosave of players | Every 5 minutes (N 125548-125618) | Only at logout | Critical | `persist.rs:569` | None |
| MAU units, PvP day, tickets, potion delays, quests | Stored | Lost | High | `persist.rs:268` | None |

Changes of the world are stored once per second. Tests stop a server and start a new one with the same rows:
guilds, an auction, a mail, the war and the council come back. The SQL itself was **not** run against a real
PostgreSQL. A guild battle that is running when the server stops is dropped.

## Stage 6 of 6 (2026-12-27, on top of commit `50b502c`)

Encryption, connection, account link, mod sync, staff commands, state gates, the opcodes that were still
missing, and the contract. **Not tested with a real client or a live auth server.**

### Domain 1: encryption and connection

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Frame encryption (VCAES) | AES-192-CBC, empty start block, rest copied (N 524862-525175), keys N 208789 | Same | - | None needed | None |
| `CalcCodeKey` | N 522431, factor `0x12AB34CC` (N 32241) | Same | - | None needed | None |
| `EnCrypt_Move` for `[4, 1]`, `[4, 2]`, `[4, 19]` | N 494257-494289; keys N 195841, N 195912, N 195967; the serial must rise | Same | - | None needed | None |
| First packet | Must be `[1, 1]`, else close (N 521282) | Same | - | None needed | None |
| Keepalive | `[101, 1]` after 2.5 s without sending (N 521748), answer `[101, 2]` (N 522048) | Answer missing | Medium | `lib.rs:130` in `zs-net` | Send `[101, 1]` with 1 byte, answer with `[101, 2]` |
| Speed check `[102, 2]`, `[102, 3]` | Repeats for ever; early or wrong answer closes (N 522030-522110); no answer for 180 s (N 522228-522260) | Checked once | High | `lib.rs:269` in `zs-net` | Keep answering after more than 5 s |
| Unfinished packet | Close after 5 s (N 521333) | Waited for ever | Medium | `lib.rs:233` in `zs-net` | None |

### Account link `:29000` and mod sync `:10005`

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Messages from the account server | N 202271-202372 | Layouts same | - | None needed | None |
| Force close | Checks the login serial (N 189834, N 213802) | Slot only: **a late close could hit another player** | High | `lib.rs:1788` in `zs-sim` | None |
| World message and chat lock | N 189962, N 213889, N 213989 | Not used | Medium | `chat_and_gm.rs:1011` | `[2, 12]` |
| Mod sync | Our own service | No limits on size, count or time | High | `lib.rs:29` in `zs-modsync` | None. At most 64 KiB per request, 10 s, 5,064 connections |

Nothing calls `register_token`, so every mod sync client has grade 0 today.

### Domain 17: staff commands and state gates

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `%ban` | Account server block, type 0 (N 93958, H 88425) | **Only a disconnect; the player could come back** | High | `chat_and_gm.rs:1032` | None |
| `%userchatban` | N 281470, N 227107 | Missing | Medium | `chat_and_gm.rs:1032` | `[2, 12]` 1 B (N 124231, N 124756) |
| Mute | Belongs to the account | **Gone after a relog** | High | `chat_and_gm.rs:1011` | Show the lock |
| Ban or mute of staff | Unknown | Any grade could hit any other | High | `chat_and_gm.rs:1032` | None. Only a lower grade can be hit (our rule) |
| Log of staff commands | A text file | In the database | - | `chat_and_gm.rs:962`; allowed and refused commands | None |
| Requests while trading or dead | Dropped by each handler (N 189000-203800) | Mostly accepted | High | `lobby_and_spawn.rs:145` | No answer comes; do not wait for one |

### Movement and combat gaps

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[4, 1]` refused | Trading, dead, siege, sitting, loading, held, stone (N 96090-96150) | **Held and sleeping players could walk** | High | `movement.rs:353` | `[4, 3]` codes 1, 2, 3, 7, 8, 10, 12, 13 |
| SP at the start of a run | N 96182-96192, N 106299 | Missing | Medium | `movement.rs:353` | `[11, 12]` u16 |
| Jump too far | N 54476-54512 | Missing | High | `growth.rs:194` | `[4, 29]` type 4 |
| Refused attack while moving | The attacker stops (N 71756-71763, N 165333) | Went on | Medium | `combat.rs:240` | `[4, 30]` 11 B for the others |
| Effect bullets `[17, 99]`, `[17, 102]` | N 80100-80351, N 80360-80552, N 106751-106850 | **Invented, with damage** | Critical | `throwing.rs:37`, `throwing.rs:50` | `[17, 100]`, `[17, 101]`, `[17, 103]`, `[17, 104]` |
| Counter attack | `[5, 11]` (N 101569) | Not told | Low | `player_attack.rs` | New |
| Siege pose | `[28, 3]`, `[28, 6]` (N 108960-109011) | Not told | Low | `dark_hole.rs` | 9 B, 6 B |

### Gates, towers, items, login

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Return gate `[8, 9]` | N 249509-250100, N 159010-159310 | **Anybody could enter from anywhere** | High | `return_gate.rs:153` | `[8, 7]`, `[8, 8]`, `[4, 170]`, `[8, 10]` |
| Tower after a relog | N 83505-83525, N 50560-50600, N 138295 | Lost | Medium | `tower_trap.rs:545` | `[17, 30]` |
| Thrown out of a MAU | N 121241 | Not told | Low | `mau_unit.rs:947` | `[23, 27]` 5 B |
| Loot box is free for all | N 158406, N 158118 | Not told | Low | `upgrade_and_loot.rs` | `[7, 1]` 7 B |
| Values at login and after changes | `[3, 56]` N 110602, `[11, 20]` N 53735, `[11, 13]` N 54850, `[11, 35]` N 111122, `[16, 30]` N 105979, `[3, 47]` N 106449 | Not sent, or EXP in `[11, 13]` | Medium | `informs.rs:33`, `informs.rs:47` | `[11, 13]` is a speed (f32), not EXP |
| Class can be chosen | N 54102, N 50510, N 106123 | Not told | Medium | `growth.rs:652` | `[11, 5]` 2 B |

### Every opcode compared

The list of every packet with its bytes is `docs/contract/PACKETS.md`; the state of every handler is in `STATUS_MATRIX.md`.

- **Client to server** (N 202373-203707): 298 opcodes, 268 handled. The other 30: the personal and the common automine
  machine (18), greetings of GM, race leader and guild `[2, 17..19]` (3), and `[4, 33]`, `[5, 5]`, `[7, 46]`, `[7, 66]`, `[11, 33]`,
  `[12, 23]`, `[13, 145]`, `[33, 5]`, `[52, 1]`.
- **Server to client**: 669 messages, 549 sent. The other 120 belong to things that are not built (automine machines,
  golden box, events and coupons of the cash shop, action points, play time limit, PC room, billing, transport ship,
  moving merchants, renaming, text messages), to test tools of the original, or are never called by the original itself.
- **Sizes**: 653 places where the original names a fixed size agree with the layouts. Of the packets that our server
  built in its tests, 386 opcodes have the native size and every difference is explained (client requests, the 32 bit mode,
  our own extensions). About 150 more messages are sent by the code but no test builds them.

### Deviations and open points of stage 6

- An unknown packet does not close the connection; the original closes it (N 521307).
- More than five early speed answers always close the connection; the original sometimes stops asking instead.
- `[3, 39]` on leaving a map came in stage 7.
- The return gate also checks the map. Thrown bullets name only the main target in the list.
- `%` commands that the account server sends as a world message are not run.
- All systems that were missing here came in stage 7.

## Stage 7 (2026-12-28, on top of commit `ee70f58`)

Everything that stages 1 to 6 left open. **Not tested with a real client.** `STATUS_MATRIX.md` has the count: 297 of 298
client requests handled, 620 of 669 server messages sent, each of the other 49 with its reason.

### New systems

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| Time-limited items | N 332201, N 111188, N 449117-449240, N 145462-145536 | Never ended | High | `lend_items.rs` | `[7, 71]`: the item is gone; show the time left |
| Monster senses, choice of attack, skills, families, emotions, way finding | N 155218-155860, N 149718-151850, N 154245-154700, N 152849-153290, N 163462-163556 | Simple chase | High | `monster_think.rs`, `monster_skill.rs`, `monster_family.rs`, `path_find.rs` | Monsters cast (`[17, x]`, `[5, x]`) and call others |
| Extended bank, slots 100 to 139 | N 117023-117066, N 108289-108455, N 115673-115880 | Refused | Medium | `trunk.rs` | `[34, 26]`, storage 7 |
| Animus after the death of its master, walls | N 71015, N 134086-134187, N 559854 | Left at once, walked through | Medium | `animus.rs` | None |
| Cash shop sales and coupons | N 322555-327290, N 331940-332170 | Code 19 | High | `cash_shop.rs` | `[57, 7..10]`; coupon list in the order |
| Tax, exchange and ore rates by trade | N 287500-288215 | Fixed | Medium | `economy.rs` | `[12, 14]`, `[12, 15]` can change at midnight |
| Action points, golden box | N 459954-461850, N 111355, N 265470 | None | Medium | `event_points.rs` | `[11, 36]`, `[11, 37]` |
| Limited goods of a store | N 112909-113583, N 255880-256680, N 362770 | Unlimited | Medium | `item_store.rs` | The number left in the goods list |
| Rename potion `[7, 66]` | N 90503-90740, N 167256, N 404661-404815 | None | Medium | `rename.rs` | `[7, 67]`, `[3, 61]` for others |
| Settlement and the mining machine of a guild | N 303400-306850, N 308160-309000, SQL N 539560-539640 | None | High | `settlement.rs`, `automine.rs` | `[14, 15..41]` |
| Personal mining machine | N 309946-311300, N 311894-312900 | None | High | `personal_automine.rs` | `[14, 42..67]`; object kind 11 |
| Play time limit, PC room rates | N 459001-459830, N 53858-53955, N 111202-111300 | None | Medium | `time_limit.rs` | `[13, 143..149]` |
| Transport ship | N 256783-257720, N 446100-446500, N 95822-95905, N 96784 | None | High | `transport_ship.rs` | `[33, 1..6]`, portal codes 9, 11, 12, 14, 20, 21 |
| Greetings of the staff, the race leader, the guild | N 50764, N 192330, N 253394, N 187296 | None | Low | `notices.rs` | `[2, 17..19]` ask, `[2, 11]` types 15 to 17 |
| Region of the map | N 96941 | Always `0xFF` | Low | `notices.rs`, `regions.rs` | `[8, 6]`; `[31, 5]`, `[27, 46]` |
| Shine of a player, special part | N 60642, N 54982, N 60960 | None | Low | `notices.rs` | `[4, 41]`, end of `[3, 31]`, `[3, 32]` |
| Soccer ball | N 90118, N 194996 | None | Low | `notices.rs` | `[7, 46]` request, `[7, 47]`, `[7, 48]`, state bit 25 |
| Marks of party, guild and race leader | N 117919-118735 | None | Low | `party.rs`, `target.rs` | `[13, 107]`, `[13, 109..111]` |
| PC room gifts and exchange | N 458612-458940, N 346518-346990 | None | Low | `pc_room.rs` | `[11, 32..34]`, `[59, 2]` |
| Record of the race leaders, Elan | N 247900-248420, N 265468, N 407060-407435 | None | Medium | `war_extras.rs` | `[13, 123]`, `[59, 1]` |
| Reason before the connection closes | N 124196 | None | Medium | `lobby_and_spawn.rs` | `[1, 16]`: 0 staff, 1 account server, 2 world exit, 8 lock |
| Leaving a map | N 52258 | `[3, 22]` only | Low | `movement.rs` | `[3, 39]` |
| Observing game master | N 90959, N 50340, N 52239, N 165731, N 101816 | None | Medium | `observer.rs` | State bit 9. Other staff see the figure, players do not |
| Restore a character `[1, 22]` | N 197661, N 128849-129063 | "Success", 5 bytes | Medium | `lobby_and_spawn.rs` | `[1, 23]` is 74 bytes. Always refused (50, 57): only a merge of servers fills the list |
| Shield ignored | N 59104-59124 | Bonus only, for everybody | Medium | `attack.rs`, `battle.rs` | `[5, 24]` code 1. A player ignores the shield of a player at least once in 100 |
| Bullet of type `Q` | N 159594-159640, N 161068 | None | Low | `animus.rs` | The animus uses it up, `[5, 21]` |
| State bits 29 to 31, 41, 43 | N 60558-60607 | Missing | Low | `movement.rs` | Two potions, snow man, sickness of the bomb, running aura |
| Auras of an outlaw | N 84222 | Went on | Low | `effects.rs` | None |
| Cure of the latest harmful effect | N 81882, N 81901 | Also took the bomb sickness | Low | `effects.rs` | None |
| Teleport and party recall between two fighters of a guild battle | N 82990, N 248497, N 249023 | Allowed | Low | `recall.rs` | Code 9. The original means to allow it, but its test never does |

### Our deviations

- Worn items and the bank: refused with 44. Coupons are locked while an order runs. The conditional sale starts only by GM.
- Changes in `.ini` files need a restart of the server.
- The guild machine refuses to give more ore than it has. A personal machine keeps its battery when the bag is full.
- Ship: when the server starts during a row of the war, the last row of the ship counts. `%ship step` moves only the ships.
- PC room: only the offered set, once; the mark of a gift is lost when the server crashes.
- `[3, 31]` and `[3, 32]` always have the special part (68 and 42 bytes); the original leaves it out when there is none (N 111683).
- `[5, 24]` code 1 comes just after the attack, not just before it.
- An observer stays hidden after it leaves the foreign village, as in the original. `%show` ends it.

### Not applicable

- `[12, 23]` coupons of nation 410; this server is nation TH.
- Billing and text message services, the web agent: they need partners that no longer exist.
- `m_dwRaceBattleRecord` (N 50803): login only applies it from stored procedures (N 549930) that nobody has, and the
  shipped factors "Empty" are 0, so the result is always 0. Tournament grades (N 60615) are only read from such a table.
- The 202 byte form of `[3, 24]` (N 102557) is never called.
- 177 test commands of the original staff (N 225000-227500): only those that a running server needs are built.

## Live playtest of `2d89b1c` (2026-12-29)

N = line in the native server source. The bots of `bins/zs-bot` (command `checklist`) found the last five.

| Point | Native | Before | Change |
|---|---|---|---|
| Start items of a new character | N 128705-128847 | None | `first_setting_data`: given at the first login of a new character. Characters that already played do not get them |
| Start quest | N 50610-50614, N 270337 | None | The server is right, the data is not: `QuestLvUpEvent.dat` of `RFO_AoP_415` is damaged since 2025-12-25 ("00001" instead of "1", "0000C" instead of "CWB0"); the good file is `Synaptix_Client_Server_Rebuild_AoP_4.15/Server/Synaptix-ZoneServer/bin/Release_x64/script/QuestLvUpEvent.dat`. All 834 fields that differ are these codes. The log warns now |
| `%item ipphp01` | - | "no such item" | The code does not exist in the item tables. Correct: `ipchp01`, `ipahp01`, `ipbhp01` |
| Cancel a buff `[17, 110]` | - | Works on the server | Request, codes and answers match and the bot proves it. Whether the client DLL sends the request is not proven: look for `RightClickBuff [17,110] received` in the log |
| Blank set tooltip | N 101772 | Data and `[7, 46]` were right | The player now also gets the own `[3, 34]`. The cause of the blank text is **unknown** |
| `[1, 27]` local time | `_notify_local_time_result_zocl` | 4 bytes | 37 bytes |
| Bridge floor `SectorRMPlug` | - (our map fix) | Wrong unit, so no floor | In server units |
| Window places | N 103980-103985 | Saved, never sent back | Sent in `[3, 45]` |
| Guard tower after a relog | N 50560-50605 | Never came back: it was looked up by the serial, and serials are new after a login | Looked up by its place in the bag (`byItemIndex`) |
| Packets that wait for one client | N 208796, N 521543 | 128; more in one tick were lost without a word (a crowded map, many drops) | 2,048 and a warning in the log. The original keeps 40,000 bytes and closes the connection when they are full |
| Dead players: notices, chat, buddies | N 213970, N 52146 | A dead player read nothing and looked offline | `m_bLive` stays set for a corpse, so they count |

## Logging

Rejected attacks, skills, set requests, store trades and an early end of flight write a
`tracing::debug!` line with the player slot and the code. They run only on a rejection, never on an idle
tick. The idle tick time was not measured again.
