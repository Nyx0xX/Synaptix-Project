# Native parity audit: synaptix-zoned against RF Online AoP 4.15

Status: **stage 1 of 6** (the five playtest bugs), 2026-12-27, on top of commit `c407d50`.
The other domains are not audited yet. A domain without a section here has **not** been checked.

## How to read this

- **N 12345** is a line in the native server source
  `Materials/RF ONLINE - EXE (REFF)/Server/ZoneServer/ZoneServer_Regular_1_0_x64 (Default).exe.c`.
- **H 12345** is a line in the `.h` file beside it.
- **C 12345** is a line in the native client source
  `Materials/RF ONLINE - EXE (REFF)/Client/RF_Online_415.bin.c`.
- "Unknown" means the original does not settle the question. Nothing is guessed.

## Executive summary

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

## Logging

Rejected attacks, skills, set requests, store trades and an early end of flight write a
`tracing::debug!` line with the player slot and the code. They run only on a rejection, never on an idle
tick. The idle tick time was not measured again.

## Domains not audited yet

1 crypto and auth link, 2 lobby and spawn (only the packets above), 4 vitals, 6 buffs, 7 experience and
mastery, 9 inventory, 10 upgrades, 12 trunk, 14 race specials, 15 chip war, 16 social, 17 GM commands,
18 database.
