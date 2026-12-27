# Native parity audit: synaptix-zoned against RF Online AoP 4.15

Status: **stage 2 of 6**, 2026-12-27. Stage 1 (the first five playtest bugs) is commit `a80026e`; its
sections come first and keep the line numbers of that commit. Stage 2 starts at "Stage 2 of 6".
The other domains are not audited yet. A domain without a section here has **not** been checked.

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
Open: the extended bank (storage 7, `[34, 26]`), moving worn items (code 44), the fee statistics.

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

Open: the level bonus effect `0x35`, the loot author, regions inside a map (sent as `0xFF`), guild and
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

### Auction house and guild: open

The packets below are wrong and were **not** changed: without storage in the database a correct packet
would only make it easier to lose items. Sizes are in bytes, native against ours.

| Opcode | Native 4.15 | synaptix-zoned now | Severity | Fix | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[30, 9]` new price | 12 | 8 | High | Open | Will change |
| `[30, 11]` take back | 7 | 4 | High | Open | `build_atrade_clear_item_request` will change |
| `[30, 30]` buy | 93, up to 10 items | 8 | Critical | Open | `build_atrade_buy_item_request` will change |
| `[30, 32]` search | 14 | Reads 4 of them | High | Open | None |
| `[30, 34]` register again | 152 | Other struct | High | Open | Will change |
| `[30, 4]` / `[30, 5]` and the replies 9, 10, 12, 25 to 31, 33, 36 to 40 | 25 / 7, 7, 11, 14, 102, 113, 191, 205, 230, 499 and others | One invented 9-byte result, a short list | Critical | Open | The auction decoders will change |
| `[27, 2]` / `[27, 7]` / `[27, 36]` | 1 / 26 / 9 | 6 / 1 / 17 | High | Open | Will change |
| `[27, 3]`, `[27, 4]`, `[27, 41]`, `[27, 43]` guild download | Several packets, up to 10,051 | One invented `[27, 4]` | High | Open | Will change |
| `[27, 8/9/12/15/18]` applicants and members | 30 / 5 / 1 / 32 / 6 | Never sent | High | Open | New packets |
| `[27, 20/22/26]`, votes `[27, 23/24/28/29]` | 1 / 1 / 5, votes 4 to 116 | Invented bodies, votes never sent | Medium | Open | New packets |
| `[27, 34]` guild info | 43 | Invented | Medium | Open | Will change |
| `[27, 37/38/40/42/44/45/46]` money, grade, login | 42 / 4 / 25 / 4 / 7 / 4 / 7 | Never sent | Medium | Open | New packets |
| `[27, 48]` to `[27, 126]` guild battle, rooms, honour | About 40 packets | Three invented ones | Medium | Open, best done with the Chip War stage | Will change |
| Requests `[27, 56]`, `[27, 73]`, `[27, 123]` | 1 / 4 / 17 | 5 / 6 / 9 | High | Open | `[27, 56]` answers a battle call. It is not a suggestion |

## Domain 2: lobby and spawn

| Domain / Formula / Opcode | Native 4.15 | Previous synaptix-zoned | Severity | Fix Applied (File:Line) | Godot Client & SynaptixData Impact |
|---|---|---|---|---|---|
| `[3, 4]` base download | 274 bytes, 33 fields (H, N 103300-103470) | Same order and sizes | - | None needed | None |
| `[3, 6]`, `[3, 8]`, `[3, 10]`, `[3, 12]`, `[3, 14]`, `[3, 15]`, `[3, 55]`, `[3, 57]` | Rows of 21, 2, 11, 14, 63, 18, 5, 9 bytes; the statistics block is 320 | Same order and sizes | - | None needed | None |
| `[3, 31]`, `[3, 32]` | 68 and 42 bytes | Same | - | None needed | None |
| `[3, 45]` / `[3, 50]` | 157 / 954 bytes | Same layout; the contents of `[3, 45]` were wrong | High | `link_board.rs:26` | See bug 5 |
| `[3, 16]` to `[3, 36]` objects | 6 to 35 bytes | Same sizes | - | None needed | None |
| Item serials, 0-based | Equip, embellish, bag, force, animus, amine, bank, extended bank (N 122507) | Same order for what we store | - | None needed | When animus or amine items are loaded from the database one day, they must take their serials between force and bank |
| `[1, 23]` answer to `[1, 22]` (restore a character) | 74 bytes with the character | 5 bytes with a time and "success" | Medium | **Open** | None |
| `[3, 24]` | Two meanings: monster removed, and 202 bytes of item storage refresh (N 102588) | Only the first | Low | Open | None |
| `[3, 40]` revive offer, `[3, 44]`, `[3, 47]`, `[3, 56]` skill delays (130), `[3, 58]`, `[3, 60]` potion delays (156), `[3, 61]` | Sent | Never sent | Medium | Open: the client does not show delays that are still running after a relog | New packets |

Checked by layout and size, not by a capture of the original server.

## Contract changes of stage 2

`docs/contract/protocol.json`, `PROTOCOL.md` and `bridge.md` follow this table. `SynaptixClient` was not
touched. It needs changes for: `[17, 4]` (still works), `[58, x]`, `[18, 13]`, `[18, 22]`, `[31, 4]`,
`[2, 11]`, `[2, 20]` and the quest packets. `SynaptixData` needs `Quest.dat`, the two bank flags, and the
packed keys of the item belt.

## Logging

Rejected attacks, skills, set requests, store trades and an early end of flight write a
`tracing::debug!` line with the player slot and the code. They run only on a rejection, never on an idle
tick. The idle tick time was not measured again.

## Domains not audited yet

1 crypto and auth link, 4 vitals, 6 buffs, 7 experience and mastery, 9 inventory, 10 upgrades, 14 race
specials, 15 chip war, 17 GM commands, 18 database.
