# Requests to Track 8 (ZoneServer), from the client team

Written by [T7-4], 1 January 2027. The client team edits nothing in `SynaptixZoneServer/`.
Paths below are under `SynaptixZoneServer/crates/`. Line numbers are as read that day.
"Seen" = observed on a local server; "Read" = found in code, not run.

## 1. Party loot rule is stored but not used (Read)

**Where.** The mode is kept by `zs-sim/src/party.rs` `pc_AlterPartyLootShareRequest` (about line 592) in
`m_byLootShareMode` (`zs-sim/src/lib.rs:289`). No drop code reads it. The box owner is the top damage dealer
(`zs-sim/src/monster.rs:1034`, `monster_ai.rs:625`, `spawn_monster_loot_boxes` `monster.rs:1053`), and
`CItemBox::IsTakeRight` (`upgrade_and_loot.rs:211`) checks only state, owner serial and unlock tick, so party
members are refused (`pc_TakeGroundingItem`, line 528, code 5).

**Native behaviour** (`Materials/RF ONLINE - EXE (REFF)/Server/ZoneServer/ZoneServer_Regular_1_0_x64 (Default).exe.c`):
`CPartyPlayer::SetLootShareMode` 48998; `GetLootAuthor` 49019; `SetNextLootAuthor` 49059 (called at 145359);
use in monster loot creation near 145441, passed to `CreateItemBox` near 145572.

| Mode | Box owner | Others in the party |
|---|---|---|
| 0 | the killer (`GetLootAuthor` returns null, `bPartyShare = 1`) | may take it |
| 1 | the party leader | per `IsTakeRight` with `m_bPartyShare` |
| 2 | members in turn, starting with the leader (`m_pLootAuthor`) | as above |

**Expected test** (two players in one party, one monster): mode 0, the other member picks the box up at once;
mode 1, the box belongs to the leader; mode 2, two kills give the two members one box each.

Not checked: whether native gives EXP to a member who did not hit. The server side is `zs-sim/src/growth.rs`
(`PARTY_KILL_EXP` line 43, `party_in_circle` 393, `calc_exp` 461, `party_share_rate` 1223).

## 2. A player who teleports in is not seen by players already there (Seen, cause not proven)

A game master on map 1 used `%move 0 x y z` to arrive beside another player, then sent "map ready" and walked.
The other player received no sighting of them in about 15 s. The same GM logging in on map 0 is seen at once.
`%goto <player>` showed the same. Test: two clients, one teleports next to the other, the other must get `[3, 36]`.
The cause may be the server's sector update or the client's ready step after a teleport; please check the server side first.

## 3. Party size setting of the mod is not read (Read)

`zs-sim/src/party.rs:118` gives 12 in wire mode `stat_uncap32`, else 8. `SynaptixGuard/content/server/Synaptix/Mods/
Mod_PartySizeExpansion.lua` offers `MaxPartySize` 8 to 12 (default 12); a value of 9, 10 or 11 has no effect on the
Rust server. `zs-sim/src/atmosphere.rs:113` reports the same fixed number to the client.
Expected: the limit comes from one setting, and `[251, 11]` reports that number.

## 4. Smaller items (Read)

| Item | Fact | Wanted when |
|---|---|---|
| `[12, 23]` (PC room coupon) | not handled | only if a player needs it |
| `[16, 25]` | never sent | low |
| Item move inside the bag | no message exists; the client can only split and merge | bag sorting window |
| Class and level of other players | never sent with sighting or shape | target frame and nameplates show no level |
| Chat | the client gets no answer when race chat (not in the council) or trade chat (under 1000 Dalant) is dropped (Seen); native does the same | low, the UI can warn by itself |

## 5. Names may mix alphabets, so one name can imitate another (Read)

Owner rule (1 January 2027): no look-alike letters in any language.
`zs-sim/src/lobby_and_spawn.rs:109` `is_valid_avator_name` rejects only some ASCII characters, so every byte of a
non-Latin UTF-8 letter passes; `zs-sim/src/guild.rs:351` `is_guild_name` uses `char::is_alphanumeric`, which accepts
all alphabets. Uniqueness (`zs-db/src/lib.rs` about 1580 and 1658) ignores ASCII case only. So "Аnna" with a Cyrillic
first letter can be made beside "Anna".

Wanted, for new names only (existing names stay): one script per name, and no new name that looks the same as an
existing one (compare by a confusables skeleton, Unicode TR39). Until other alphabets are wanted, plain ASCII letters
and digits would be enough. Test: create "Anna", then try the Cyrillic spelling and "ANNA"; both must be refused.

## 6. The GM command `%lv` does not send the new maximum values (Seen)

`zs-sim/src/chat_and_gm.rs:1402` recalculates the maxima and sends `[11,3]`-less level and recovery frames, so the
client shows for example 538 of 171 HP until the next login. A real level-up sends `[11,3]` (`growth.rs:127`).
Wanted: send `_max_hfsp_zocl` before the recovery, as `%full` does (`chat_and_gm.rs:1505`). Test: `%lv 40`, then
the shown maximum equals the current HP.

## 7. A full party is answered as "locked", and only at the end (Seen, 1 January 2027, 13 clients)

With 12 members, a 13th player can still be invited by name and can still send an application, which reaches the
leader. When they answer, the leader gets code 7 (`party.rs:731`, `Ok(()) => AWAY_LOCKED`), which the client can only
show as "The party is locked". Wanted: refuse at the first step (`check_away_party`, and the application) when the
party is full, with its own code or the original's; check what 4.15 sends. Test: party of 12, invite a 13th.

## 8. Other players get the wrong face (reported by [T7-5], 1 January 2027; not checked by [T7-4])

`[3,31]` sends face = base_shape bits 16-19 (the helmet or hair choice) and hair = bits 0-3 (upper clothes). The
character's face choice (bits 20-23) is never sent, so others see a different face. Wanted: send what the original
sends in these two fields; check 4.15. Test: two characters with different face and hair choices look at each other.

## 9. The trade block switch has no effect (Seen, 1 January 2027, by reading)

`[13,32]` sets `m_bBlockTrade` and it is saved, but `check_dtrade_ask` (`dtrade.rs`) never reads it, so a blocked
player still gets trade requests. The party switch is read (`party.rs:635`). Wanted: refuse the ask as the original does.

## 2027-01-01 [T7-4] Trade with a full bag refuses even a one-for-one swap (observation)

Seen live on the test server: the receiver's bag is full, both sides offer one item each; the first OK is answered by a
close and nothing moves. The server counts free places before the own items leave. Please compare with the original; if
the original allows the swap, count the places that the own offer frees.

## 2027-01-01 [T7-4] Buffs at death: no removal is sent (observation)

`clear_effects_on_death` drops both lists and sends only `[17, 17]` to the people around; the dying player gets no
`[17, 11]`. The client clears its buffs at its own death. If the original keeps some effects over death, or informs the
player, please say which.
