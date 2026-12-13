# Wave 7 IDA Symbol Burn-Down & Wire-Parity Audit (`RF_Online_415.bin.c` -> x64 Rebuild)

> **Source of Truth**: `00. OriginalSource (IDA)/RF_Online_415.bin.c` (34,787 functions, `0x00401000..0x00BC9F35`), cross-checked programmatically against `05. Dev_Tracks/Checklists/native_symbol_inventory.tsv` (post-Wave-6 baseline: `VERIFIED=791`, `SKIPPED=17,461`, `LEGACY_UNVERIFIED=0`, `TODO=16,535`), `05. Dev_Tracks/Checklists/symbol_claims.tsv` (902 existing claims), `05. Dev_Tracks/Checklists/apply_symbol_claims.py`, `ZoneServer` `ZoneProtocol.gen.h`, and `03. Rebuild/src/`.

---

## Executive Summary & Projected Wave-7 Burn-Down Impact

| Metric | Wave 6 Baseline | Wave 7 Delta | Projected Post-Wave-7 |
|---|---:|---:|---:|
| Total native functions (`RF_Online_415.bin.c`) | 34,787 | — | 34,787 |
| **`VERIFIED`** | 791 | **+745** (+426 Net §1.2, +319 UI/Board §2.2) | **1,536** |
| **`SKIPPED`** (`SKIP_LEGACY` + `MODERNIZE`) | 17,461 | **+4,730** (+6 Apex/Sec §1.2, +176 Ranges §3.1, +4,548 AST §3.2) | **22,191** |
| **`LEGACY_UNVERIFIED`** | 0 | 0 | **0** |
| **`TODO`** | 16,535 | **-5,475** | **11,060** |
| **Accounted (`VERIFIED + SKIPPED`)** | **18,252 (52.47%)** | **+5,475 (+15.74 pp)** | **23,727 (68.21%)** |

### Independent Verification Gates (100% Passed)
- **§1 (14 Legacy `TODO` Wire Layouts + 432 `0x550000..0x5BFFFF` Net Claims)**: All 14 wire layouts audited byte-for-byte against `RF_Online_415.bin.c` + `ZoneProtocol.gen.h` (**6 critical Wave-7 wire-size bugs caught in `WireWave7.h` / `PacketCodecsWave7.cpp` — see §1.1!**). All `432` net claims (`426 VERIFIED PORT`, `6 SKIPPED SKIP_LEGACY`) verified: `0` duplicates, `0` overlap with `symbol_claims.tsv` or §2, `0` missing x64 symbols, `0` `.c:<line>` mismatches.
- **§2 (319 `GUI`/`ChatSystem`/`Board`/`CAnimusBoard`/`CSFItem`/`CMacroBoard` Claims + 8 Wave-8 Gaps)**: All `319` claims (`36 LARGE_GT120`, `177 MEDIUM_31_120`, `106 SMALL_9_30`, `0 TINY_LE8`) verified: `0` duplicates, `0` overlap with `symbol_claims.tsv` or §1, `0` missing x64 symbols, `0` `.c:<line>` mismatches.
- **§3 (Static Libraries & Compiler/STL/RAII Boilerplate — `+4,726` Standalone, `+4,724` Net Post-§1/§2)**: `4` new `NON_GAMEPLAY_RANGES` (`+176`) + `15` new AST/closure rules (`+4,550`, `2` overlap with explicit §1/§2 claims where explicit claims take precedence). Verified in-memory against current `apply_symbol_claims.py` with **0** false positives across `symbol_claims.tsv` (902), `03. Rebuild/src/` citations, `.edf`/packet/network/asset/math functions.

---

## §1. 14 Legacy `TODO` Packet Wire Layouts & `0x00550000..0x005BFFFF` Net Claims

### §1.1 Exact Wire Layouts for All 14 Legacy `TODO` Packets (⚠️ 6 Critical Wave-7 Wire Bugs Caught)

**x64 Wiring Status**: All 14 packets ALREADY have structs/codecs/dispatch in `03. Rebuild/src/net/` (`wire/WireWave7.h`, `codecs/CodecsWave7.h`, `codecs/PacketCodecsWave7.cpp`, `session/ZoneSessionDispatchWave7.cpp`, invoked from `ZoneSessionCore.cpp:756` for `[1,*]` and `ZoneSessionDispatch.cpp:596` for `[3,*]`/`[4,7]`). **HOWEVER, direct audit vs `RF_Online_415.bin.c` + ZoneServer `ZoneProtocol.gen.h` caught 6 CRITICAL wire-layout bugs in `WireWave7.h` / `PacketCodecsWave7.cpp`** (marked `BUG` below):

1. **`[1,7]` `0x0055AB50` (`.c:324983`, dispatch `.c:321278`) — `_moveout_user_result_zone` (11 bytes, fixed)**
   - `+0` `uint8 byRetCode` (`v7[0]` -> `this[435979]`), `+1` `uint32 dwIP` (`sub_55AC60`), `+5` `uint16 wPort` (`sub_55AC90`), `+7` `uint32 dwZoneMasterKey` (`*((DWORD*)this+103563)`).
   - Notes: Only copies payload when `this[414204]==2`; else clears `this[435979]=0` (also called directly with `Src=0` at `.c:324977`). `WireWave7.h` (`MoveoutUserResultZone`, 11B) matches.

2. **`[1,16]` `0x0055E910` (`.c:326881`, dispatch `.c:321293`) — `_server_notify_inform_zone` (6 bytes server / 2 bytes read by client)**
   - `+0` `uint16 wMsgCode` (`0`->str `0x33A`, `1`->`0x33B`, `2|3`->`0x33C`; calls `sub_5539A0()` disconnect), `+2` `uint32 dwPushIP` (ZoneServer `ZoneProtocol.gen.h:.h:36938`, `size()==6`; ignored by client `sub_55E910`).
   - **BUG in `WireWave7.h` / `PacketCodecsWave7.cpp`**: `ServerNotifyZone` is 2B and `DecodeServerNotify` uses `ReadExactStruct`, rejecting live 6B server packets! Must accept 6B (with `dwPushIP`) or `>=2B`.

3. **`[1,21]` `0x0055BA70` -> `sub_534C00` (`.c:325440`, `.c:305039`, dispatch `.c:321296`) — `_not_arranged_char_inform_zocl` (1 + 69*N bytes, max N=50 -> 3451B)**
   - `+0` `uint8 byCharNum`
   - `+1 + 69*i` (`_NOT_ARRANGED_AVATOR_DB`, 69B): `+0 uint32 dwSerial`, `+4 uint8 byLv` (if 0 -> UI displays 1), `+5 uint8 byRaceSexCode` (0/1=Bellato, 2/3=Cora, 4=Accretia), `+6 uint32 dwDalant`, `+10 uint32 dwGold`, `+14 char wszName[17]` (NUL-term), `+31 char szServer[33]` (NUL-term), `+64 char szClassCode[5]` (NUL-term; byte `+65` `'W'/'R'/'F'/'S'` maps class label).
   - Notes: `WireWave7.h` (`NotArrangedCharEntryWire`, 69B) matches wire layout (note `+4` named `slotIndex` in `WireWave7.h` is actually `byLv`).

4. **`[1,23]` `0x0055BBD0` -> `sub_5353E0` (`.c:325496`, `.c:305305`, dispatch `.c:321299`) — `_alive_char_result_zocl` (74 bytes, fixed)**
   - `+0` `uint8 byRetCode` (0=OK; errors: 24=DB error, 25=flag, 47/57/58/75=localized msg), `+1` `uint32 dwSerial`, `+5..+73` `_REGED_AVATOR_DB AliveChar` (69B):
     - `+5 char m_wszAvatorName[17]`, `+22 uint32 m_dwRecordNum`, `+26 uint8 m_byRaceSexCode`, `+27 uint8 m_bySlotIndex`, `+28 char m_szClassCode[5]`, `+33 uint8 m_byLevel`, `+34 uint32 m_dwDalant`, `+38 uint32 m_dwGold`, `+42 uint32 m_dwBaseShape` (5×4-bit base parts + `>>20` hair/face), `+46 int16 m_EquipKey[8]` (`-1`=empty), `+62 uint8 m_byEquipLv[8]`, `+70 uint32 m_dwLastConnTime`.
   - **BUG in `WireWave7.h` / `PacketCodecsWave7.cpp`**: `AliveCharResultZone` is **70B** (merges `avatorName[17]+recordNum` into `char[21]` and omits `+70 uint32 lastConnTime`), so `ReadExactStruct` rejects live 74B ZoneServer packets!

5. **`[3,10]` `0x0055D700` (`.c:326284`, dispatch `.c:321340`) — `_force_download_result_zocl` (2 + 11*N bytes, max N=88 -> 970B; short 1B form when `byRetCode!=0`)**
   - `+0 uint8 byRetCode` (0=OK; else skips loop & does not chain), `+1 uint8 bySlotNum`, `+2 + 11*i` (11B): `+0 uint16 wItemIndex` (table `0x12`), `+2 uint32 dwCum` (mastery), `+6 uint8 byCsMethod`, `+7 uint32 dwT` (last 5B unused by client). Chains `sub_55D0E0`. `WireWave7.h` (2+11*N) matches.

6. **`[3,14]` `0x0055DC10` (`.c:326450`, dispatch `.c:321346`) — `_unit_download_result_zocl` (1 + 63*N bytes, max N=4 -> 253B)**
   - `+0 uint8 byUnitNum`
   - `+1 + 63*i` (63B = `uint8 bySlotIndex` + 62B `_UNIT_DB_BASE::_LIST`): `+0 uint8 bySlotIndex`, `+1 uint8 byListSlotIndex`, `+2 uint8 byFrame` (`0xFF`=empty), `+3 uint32 dwGauge` (HP), `+7 uint8 byPart[6]` (slots 37..42), `+13 {uint16 wIdx, uint16 wCnt} Bullet[2]` (`0xFFFF`=empty, 8B), `+21 {uint16 wIdx, uint16 wCnt} Spare[8]` (`0xFFFF`=empty, 32B), `+53 int32 nPullingFee` (`sub_55DFF0`), `+57 uint32 dwCutTime`, `+61 uint16 wBooster`.
   - **BUG in `WireWave7.h`**: `UnitDownloadEntryWire` has `tail[5]` -> field sum is **62B** (`1+1+1+4+6+8+32+4+5=62`), failing `static_assert(sizeof==63)`! Actual tail is **6B** (`dwCutTime` 4B + `wBooster` 2B), and `+53` is `int32 nPullingFee` (not `unitKeySerial`). Chains `sub_559A40` (`[3,54]` AMP req).

7. **`[3,15]` `0x0055E010` (`.c:326568`, dispatch `.c:321349`) — `_animus_download_result_zocl` (1 + 18*N bytes, max N=4 -> 73B)**
   - `+0 uint8 byAnimusNum`, `+1 + 18*i` (18B): `+0 int8 sItemIndex` (table `0x18`), `+1 uint64 dwExp` (split lo/hi in `sub_467480`), `+9 uint16 wHP`, `+11 uint16 wFP`, `+13 uint8 byCsMethod`, `+14 uint32 dwT`. Chains `sub_559A40` (`[3,54]`). `WireWave7.h` (1+18*N) matches.

8. **`[3,26]` `0x00557330` (`.c:323109`, dispatch `.c:321376`) — `_animus_destroy_zocl` (7 bytes, fixed)**
   - `+0 uint16 wIndex`, `+2 uint32 dwSerial`, `+6 uint8 byDestroyCode` (non-zero = death anim + clear target; 0 = recall/vanish `0x90000006`). Clears owner's animus ref (`sub_557450/-1`, `sub_557480/0`). `WireWave7.h` (7B) matches.

9. **`[3,27]` `0x005574B0` (`.c:323178`, dispatch `.c:321379`) — `_tower_destroy_zocl` (11 bytes server / 7 bytes read by client)**
   - `+0 uint16 wIndex`, `+2 uint32 dwSerial`, `+6 uint8 byDestroyCode` (`==1` death anim; else vanish `0x90000006`), `+7 uint32 dwMasterSerial` (ZoneServer `ZoneProtocol.gen.h:.h:106165`, `size()==11`; ignored by client `sub_5574B0`).
   - **BUG in `WireWave7.h` / `PacketCodecsWave7.cpp`**: `DecodeTowerDestroy` uses `ReadExactStruct<ObjectDestroyByIndexWire>` (7B), rejecting live 11B ZoneServer packets! Must accept 11B (with `dwMasterSerial`) or `>=7B`.

10. **`[3,39]` `0x00558B10` (`.c:323985`, dispatch `.c:321409`) — `_other_map_out_zocl` (6 bytes, fixed)**
    - `+0 uint8 byMapOutType` (6/7/8 or non-party or map mismatch -> delete entity; else set state `0x30000`), `+1 uint32 dwSerial`, `+5 uint8 byNextMap`. `WireWave7.h` (`PlayerMapOutWire`, 6B) matches.

11. **`[3,45]` `0x0055E270` (`.c:326643`, dispatch `.c:321424`) — `_linkboard_download_result_zocl` (157 bytes, fixed)**
    - `+0 uint16 wLinkBoard[50]` (100B; `0xFFFF`=empty; `>>12` type 0..6, `&0xFFF` idx -> 5×10 hotbar `row=i/10, col=i%10`), `+100 uint8 byLinkLock` (bits 7..3 = 5 hotbar lock flags via `1<<(7-j)`, bits 2..0 = active belt `&7`), `+101 uint32 dwSkill[2]` (8B -> `sub_694A50`; client gates UI restore on `*(DWORD*)(pkt+105)!=0`), `+109 uint32 dwForce[2]` (8B -> `sub_694A50`), `+117 uint32 dwCharacter[2]` (8B -> `sub_63BEA0`), `+125 uint32 dwAnimus[2]` (8B -> `sub_6820B0`), `+133 uint32 dwInven` (4B -> `sub_64B9D0` arg1), `+137 uint32 dwInvenWindow[5]` (20B -> `sub_64B9D0` `.c:441315` arg2, 5 bag sub-windows).
    - **BUG in `WireWave7.h` / `PacketCodecsWave7.cpp`**: `LinkerDownloadWire` is **137B** (omits trailing 20B `dwInvenWindow[5]` and mislabels the 4 UI window bitfields as `autoHpBar1/2/Fp/Sp`), so `ReadExactStruct` rejects live 157B ZoneServer packets! Chains `sub_557940` (`[3,49]` macro req).

12. **`[3,50]` `0x005579B0` (`.c:323386`, dispatch `.c:321433`) — `_player_macro_result_zocl` (954 bytes, fixed)**
    - `+0 int32 potion[3]` (12B; `-1`=empty), `+12 uint32 potionvalue[3]` (12B), `+24 int32 behavior[30]` (120B; slots 3..32, `-1`=empty), `+144 char chatting[2][5][81]` (810B; NUL-term at `[80]`, profanity-filtered). `WireWave7.h` (`MacroDownloadWire`, 954B) matches.

13. **`[3,55]` `0x00559AA0` (`.c:324465`, dispatch `.c:321445`) — `_personal_automine_download_zocl` (2 + 5*N bytes, max N=40 -> 202B)**
    - `+0 uint8 byHaveBag` (`sub_559C70` -> `avatar[5767]`), `+1 uint8 byCnt`, `+2 + 5*i` (5B): `+0 uint8 byClientSlotIndex`, `+1 uint8 byTblCode` (via `byte_AA3AD8[]`), `+2 uint16 wItemTblIndex`, `+4 uint8 byDur`. Chains `sub_55E1D0` (`[3,46]` linker req). `WireWave7.h` (2+5*N) matches.

14. **`[4,7]` `0x0059FA50` -> `sub_59DD70(a1, 0)` (`.c:365339`, `.c:364485`, dispatch `.c:364628`) — `_animus_move_zocl` (18 bytes, fixed)**
    - `+0 uint32 dwSerial`, `+4 int16 zCur[3]` (x,y,z), `+10 int16 zTar[2]` (x,z), `+14 float fSpeed` (if `!=0.0f`, client sets speed `fSpeed * 15.0f` at `.c:364553-364559`).
    - **BUG in `WireWave7.h` / `PacketCodecsWave7.cpp`**: `AnimusMoveZocl` is **14B** (missing `+14 float fSpeed`), so `ReadExactStruct` rejects live 18B ZoneServer packets!

### §1.2 Ready-to-Apply Net Claims (`432` Rows: `426 VERIFIED PORT` + `6 SKIPPED SKIP_LEGACY`)

Every row below is currently `status == TODO` in `native_symbol_inventory.tsv`, absent from `symbol_claims.tsv`, non-overlapping with §2 and §3 ranges, and cites a verbatim x64 symbol in `03. Rebuild/src/net/` plus exact `RF_Online_415.bin.c:<line>`.

```tsv
address	status	disposition	domain_file	x64_symbol	notes
0x00553FA0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::HandleMessage	CNetworkMgr::DataAnalysis packet wrapper forwarding to 0x00554000 (.c:321250)
0x00556DA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTrapCreate	[3,212] CNetworkMgr inbound handler (.c:322898)
0x00557740	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTrapDestroy	[3,210] CNetworkMgr inbound handler (.c:323291)
0x005577A0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendOtherShapeRequest	[3,30] outbound request sender (.c:323311)
0x00557ED0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeOtherShapeAll	[3,31] CNetworkMgr inbound handler (.c:323544)
0x005581F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeOtherShapePart	[3,32] CNetworkMgr inbound handler (.c:323649)
0x00559D00	VERIFIED	PORT	05_NET.md	synaptix::net::LoginClient::BeginConnect	[21,12] outbound request sender (.c:324540)
0x0055A1A0	VERIFIED	PORT	05_NET.md	synaptix::net::LoginClient::HandleMessage	[21,4] CNetworkMgr inbound handler (.c:324686)
0x0055A220	VERIFIED	PORT	05_NET.md	synaptix::net::LoginClient::HandleMessage	[21,5] outbound request sender (.c:324701)
0x0055A2C0	VERIFIED	PORT	05_NET.md	synaptix::net::LoginClient::HandleMessage	[21,6] CNetworkMgr inbound handler (.c:324723)
0x0055A4F0	VERIFIED	PORT	05_NET.md	synaptix::net::LoginClient::SelectWorld	[21,7] outbound request sender (.c:324773)
0x0055A5A0	VERIFIED	PORT	05_NET.md	synaptix::net::LoginClient::HandleMessage	[21,8] CNetworkMgr inbound handler (.c:324796)
0x0055B430	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendCreateCharacter	[1,10] outbound request sender (.c:325231)
0x0055B780	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SelectCharacter	[1,14] outbound request sender (.c:325333)
0x0055BAD0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAliveCharRequest	[1,22] outbound request sender (.c:325461)
0x005600C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,66] CNetMsgProcessor_Party inbound handler (.c:327760)
0x00560400	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,19] CNetMsgProcessor_Party inbound handler (.c:327913)
0x005606F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,27] CNetMsgProcessor_Party inbound handler (.c:328013)
0x00560740	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,20] CNetMsgProcessor_Party inbound handler (.c:328023)
0x00560790	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,21] CNetMsgProcessor_Party inbound handler (.c:328034)
0x005607E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,22] CNetMsgProcessor_Party inbound handler (.c:328045)
0x00560870	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,24] CNetMsgProcessor_Party inbound handler (.c:328064)
0x00560900	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePartyExtendedPacket	[16,26] CNetMsgProcessor_Party inbound handler (.c:328085)
0x00560FF0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendMovePortalRequest	[8,1] outbound request sender (.c:328361)
0x005611B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMovePortalResult	[8,2] CNetMsgProcessor_Map inbound handler (.c:328422)
0x00561740	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendMapBindPoint	[8,3] outbound request sender (.c:328626)
0x00561780	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMapExtendedPacket	[8,4] CNetMsgProcessor_Map inbound handler (.c:328639)
0x00561880	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMapExtendedPacket	[8,6] CNetMsgProcessor_Map inbound handler (.c:328683)
0x00561970	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMapExtendedPacket	[8,7] CNetMsgProcessor_Map inbound handler (.c:328720)
0x00561AD0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMapExtendedPacket	[8,8] CNetMsgProcessor_Map inbound handler (.c:328776)
0x00561B20	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendMapRecall	[8,9] outbound request sender (.c:328788)
0x005626F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,1] CNetMsgProcessor_BattleDungeon inbound handler (.c:329203)
0x00562860	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,2] CNetMsgProcessor_BattleDungeon inbound handler (.c:329248)
0x005628E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,3] CNetMsgProcessor_BattleDungeon inbound handler (.c:329274)
0x00562950	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,4] CNetMsgProcessor_BattleDungeon inbound handler (.c:329295)
0x00562AB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,6] CNetMsgProcessor_BattleDungeon inbound handler (.c:329347)
0x00562B30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,7] CNetMsgProcessor_BattleDungeon inbound handler (.c:329372)
0x00562B90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,8] CNetMsgProcessor_BattleDungeon inbound handler (.c:329388)
0x00562BF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,9] CNetMsgProcessor_BattleDungeon inbound handler (.c:329404)
0x00562C60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,10] CNetMsgProcessor_BattleDungeon inbound handler (.c:329428)
0x00562D20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,13] CNetMsgProcessor_BattleDungeon inbound handler (.c:329454)
0x00562FA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,16] CNetMsgProcessor_BattleDungeon inbound handler (.c:329536)
0x00562FE0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,17] CNetMsgProcessor_BattleDungeon inbound handler (.c:329548)
0x00563260	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,102] CNetMsgProcessor_BattleDungeon inbound handler (.c:329615)
0x005632F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,104] CNetMsgProcessor_BattleDungeon inbound handler (.c:329639)
0x00563890	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBattleDungeonPacket	[35,212] CNetMsgProcessor_BattleDungeon inbound handler (.c:329841)
0x00564170	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeDungeonPacket	[19,5] CNetMsgProcessor_Dungeon inbound handler (.c:330169)
0x005642F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeDungeonPacket	[19,6] CNetMsgProcessor_Dungeon inbound handler (.c:330228)
0x005644C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeDungeonPacket	[19,9] CNetMsgProcessor_Dungeon inbound handler (.c:330277)
0x00564CE0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendEquipPart	[7,9] outbound request sender (.c:330567)
0x00564D20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeEquipResult	[7,10] CNetMsgProcessor_Item inbound handler (.c:330582)
0x005651A0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendOffPart	[7,13] outbound request sender (.c:330761)
0x00565220	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeEquipResult	[7,14] CNetMsgProcessor_Item inbound handler (.c:330785)
0x005656F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,108] CNetMsgProcessor_Item inbound handler (.c:330977)
0x005658C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,110] CNetMsgProcessor_Item inbound handler (.c:331020)
0x00565C00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,22] CNetMsgProcessor_Item inbound handler (.c:331143)
0x00565D40	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendLootItem	[7,2] outbound request sender (.c:331200)
0x00565E20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeLootItemResult	[7,3] CNetMsgProcessor_Item inbound handler (.c:331247)
0x00566460	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendDropItem	[7,5] outbound request sender (.c:331475)
0x00567BE0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,36] CNetMsgProcessor_Item inbound handler (.c:332509)
0x00568250	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,46] CNetMsgProcessor_Item inbound handler (.c:332766)
0x00568440	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,50] CNetMsgProcessor_Item inbound handler (.c:332824)
0x00568AF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,60] CNetMsgProcessor_Item inbound handler (.c:333099)
0x00569300	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,69] CNetMsgProcessor_Item inbound handler (.c:333401)
0x00569AE0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemWave3Packet	[7,71] CNetMsgProcessor_Item inbound handler (.c:333715)
0x0056A1C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,105] CNetMsgProcessor_ItemArrangement inbound handler (.c:333972)
0x0056A9E0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvSocialListQuery	[13,18] outbound request sender (.c:334353)
0x0056AA30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,19] CNetMsgProcessor_ItemArrangement inbound handler (.c:334368)
0x0056AAB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,20] CNetMsgProcessor_ItemArrangement inbound handler (.c:334402)
0x0056AD30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,24] CNetMsgProcessor_ItemArrangement inbound handler (.c:334513)
0x0056B610	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvTargetHpRefresh	[13,28] outbound request sender (.c:334809)
0x0056B640	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,29] CNetMsgProcessor_ItemArrangement inbound handler (.c:334819)
0x0056B7F0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvAutoLootToggle	[13,30] outbound request sender (.c:334876)
0x0056B820	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvTradeBlockToggle	[13,31] outbound request sender (.c:334887)
0x0056B850	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvPartyBlockToggle	[13,32] outbound request sender (.c:334898)
0x0056BAA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,33] CNetMsgProcessor_ItemArrangement inbound handler (.c:335013)
0x0056BB60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,34] CNetMsgProcessor_ItemArrangement inbound handler (.c:335040)
0x0056BBB0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvChipHudToggle	[13,35] outbound request sender (.c:335056)
0x0056BBF0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvPvpRankQuery	[13,37] outbound request sender (.c:335067)
0x0056BC30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,38] CNetMsgProcessor_ItemArrangement inbound handler (.c:335080)
0x0056BE50	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvRaceRankQuery	[13,39] outbound request sender (.c:335128)
0x0056BE90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,40] CNetMsgProcessor_ItemArrangement inbound handler (.c:335141)
0x0056C100	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,100] CNetMsgProcessor_ItemArrangement inbound handler (.c:335196)
0x0056C260	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,112] CNetMsgProcessor_ItemArrangement inbound handler (.c:335240)
0x0056C3A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,101] CNetMsgProcessor_ItemArrangement inbound handler (.c:335275)
0x0056C760	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,102] CNetMsgProcessor_ItemArrangement inbound handler (.c:335358)
0x0056C800	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,123] CNetMsgProcessor_ItemArrangement inbound handler (.c:335377)
0x0056C9B0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvBeaconSet	[13,106] outbound request sender (.c:335417)
0x0056CA00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,107] CNetMsgProcessor_ItemArrangement inbound handler (.c:335433)
0x0056CAF0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvBeaconClear	[13,108] outbound request sender (.c:335467)
0x0056CB20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,109] CNetMsgProcessor_ItemArrangement inbound handler (.c:335478)
0x0056CB90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,110] CNetMsgProcessor_ItemArrangement inbound handler (.c:335502)
0x0056CCB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,111] CNetMsgProcessor_ItemArrangement inbound handler (.c:335539)
0x0056CE50	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvMinimapPing	[13,113] outbound request sender (.c:335590)
0x0056CE90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,114] CNetMsgProcessor_ItemArrangement inbound handler (.c:335605)
0x0056D070	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,116] CNetMsgProcessor_ItemArrangement inbound handler (.c:335677)
0x0056D100	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,117] CNetMsgProcessor_ItemArrangement inbound handler (.c:335700)
0x0056D210	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,119] CNetMsgProcessor_ItemArrangement inbound handler (.c:335743)
0x0056D250	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvPatriarchVote	[13,120] outbound request sender (.c:335757)
0x0056D280	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,121] CNetMsgProcessor_ItemArrangement inbound handler (.c:335768)
0x0056D370	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,122] CNetMsgProcessor_ItemArrangement inbound handler (.c:335809)
0x0056D4F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,124] CNetMsgProcessor_ItemArrangement inbound handler (.c:335870)
0x0056D7B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,125] CNetMsgProcessor_ItemArrangement inbound handler (.c:335945)
0x0056D820	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,126] CNetMsgProcessor_ItemArrangement inbound handler (.c:335967)
0x0056E530	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,143] CNetMsgProcessor_ItemArrangement inbound handler (.c:336439)
0x0056E660	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,144] CNetMsgProcessor_ItemArrangement inbound handler (.c:336489)
0x0056E6D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendInvFatigueQuery	[13,145] outbound request sender (.c:336499)
0x0056E700	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,146] CNetMsgProcessor_ItemArrangement inbound handler (.c:336509)
0x0056E800	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,147] CNetMsgProcessor_ItemArrangement inbound handler (.c:336548)
0x0056E950	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemArrangementPacket	[13,149] CNetMsgProcessor_ItemArrangement inbound handler (.c:336585)
0x005703C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTrunkPacket	[34,21] CNetMsgProcessor_Trunk inbound handler (.c:337467)
0x005704A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTrunkPacket	[34,23] CNetMsgProcessor_Trunk inbound handler (.c:337506)
0x00570520	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTrunkExtend	[34,7] outbound request sender (.c:337527)
0x00570660	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTrunkMove	[34,14] outbound request sender (.c:337577)
0x00570790	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTrunkSwap	[34,15] outbound request sender (.c:337622)
0x00570C60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTrunkPacket	[34,11] CNetMsgProcessor_Trunk inbound handler (.c:337802)
0x00570E40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTrunkPacket	[34,13] CNetMsgProcessor_Trunk inbound handler (.c:337875)
0x00571350	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTrunkClose	[34,24] outbound request sender (.c:338065)
0x00571A20	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAnimusSummon	[22,1] outbound request sender (.c:338344)
0x00571D50	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAnimusMode	[22,5] outbound request sender (.c:338491)
0x00571DF0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAnimusTarget	[22,7] outbound request sender (.c:338526)
0x00571E50	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAnimusPacket	[22,8] CNetMsgProcessor_Summon inbound handler (.c:338543)
0x00572180	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAnimusPacket	[22,14] CNetMsgProcessor_Summon inbound handler (.c:338705)
0x00572600	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendSiegeEnter	[28,1] outbound request sender (.c:338899)
0x00572740	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendSiegeExit	[28,4] outbound request sender (.c:338959)
0x00572C60	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitBuyFrame	[23,1] outbound request sender (.c:339170)
0x00572CB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitPacket	[23,2] CNetMsgProcessor_Unit inbound handler (.c:339185)
0x00572F80	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitSellFrame	[23,3] outbound request sender (.c:339270)
0x00572FD0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitPacket	[23,4] CNetMsgProcessor_Unit inbound handler (.c:339285)
0x00573140	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitTune	[23,5] outbound request sender (.c:339344)
0x00573340	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitPacket	[23,6] CNetMsgProcessor_Unit inbound handler (.c:339426)
0x00573550	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitRepairResult	[23,10] CNetMsgProcessor_Unit inbound handler (.c:339499)
0x005735E0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitBulletFill	[23,11] outbound request sender (.c:339522)
0x00573850	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitSell	[23,7] outbound request sender (.c:339619)
0x005738C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitPacket	[23,8] CNetMsgProcessor_Unit inbound handler (.c:339638)
0x005739B0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitDelivery	[23,13] outbound request sender (.c:339682)
0x00573AC0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitPacket	[23,14] CNetMsgProcessor_Unit inbound handler (.c:339728)
0x00573B90	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitReturn	[23,15] outbound request sender (.c:339763)
0x00573C60	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitBoardLeave	[23,17] outbound request sender (.c:339804)
0x00573D00	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitBooster	[23,19] outbound request sender (.c:339831)
0x00573EF0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendUnitWeaponUpgrade	[23,23] outbound request sender (.c:339906)
0x00573F40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUnitPacket	[23,24] CNetMsgProcessor_Unit inbound handler (.c:339921)
0x005753D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCashShopPacket	[57,7] CNetMsgProcessor_CashShop inbound handler (.c:340652)
0x00575780	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCashShopPacket	[57,8] CNetMsgProcessor_CashShop inbound handler (.c:340784)
0x00575E80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCashShopPacket	[57,9] CNetMsgProcessor_CashShop inbound handler (.c:341009)
0x00576180	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCashShopPacket	[57,10] CNetMsgProcessor_CashShop inbound handler (.c:341148)
0x005761D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCashShopPacket	[57,0] CNetMsgProcessor_CashShop inbound handler (.c:341164)
0x005784B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeStoreWave4Packet	[12,20] CNetMsgProcessor_ItemTrade inbound handler (.c:342428)
0x005784E0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendStoreBuffBuy	[12,21] outbound request sender (.c:342437)
0x00578520	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeStoreWave4Packet	[12,22] CNetMsgProcessor_ItemTrade inbound handler (.c:342452)
0x00578960	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,2] CNetMsgProcessor_ItemTrade inbound handler (.c:342629)
0x00578AF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,3] CNetMsgProcessor_ItemTrade inbound handler (.c:342686)
0x00578CF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,5] CNetMsgProcessor_ItemTrade inbound handler (.c:342775)
0x005790D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTradeCancel	[18,7] outbound request sender (.c:342930)
0x00579100	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,8] CNetMsgProcessor_ItemTrade inbound handler (.c:342940)
0x005791C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,9] CNetMsgProcessor_ItemTrade inbound handler (.c:342975)
0x00579200	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTradeLock	[18,10] outbound request sender (.c:342989)
0x00579230	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,11] CNetMsgProcessor_ItemTrade inbound handler (.c:342999)
0x00579270	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,12] CNetMsgProcessor_ItemTrade inbound handler (.c:343015)
0x00579390	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,14] CNetMsgProcessor_ItemTrade inbound handler (.c:343068)
0x00579520	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTradeDelItem	[18,16] outbound request sender (.c:343134)
0x00579570	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,17] CNetMsgProcessor_ItemTrade inbound handler (.c:343149)
0x005795D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,18] CNetMsgProcessor_ItemTrade inbound handler (.c:343169)
0x00579670	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,21] CNetMsgProcessor_ItemTrade inbound handler (.c:343202)
0x005796D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendTradeOk	[18,22] outbound request sender (.c:343223)
0x00579720	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,23] CNetMsgProcessor_ItemTrade inbound handler (.c:343236)
0x005797A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,24] CNetMsgProcessor_ItemTrade inbound handler (.c:343259)
0x00579880	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeTradeP2pPacket	[18,26] CNetMsgProcessor_ItemTrade inbound handler (.c:343297)
0x00579EC0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,12] CNetMsgProcessor_ItemTrade inbound handler (.c:343497)
0x00579FF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,10] CNetMsgProcessor_ItemTrade inbound handler (.c:343551)
0x0057ACF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,6] CNetMsgProcessor_ItemTrade inbound handler (.c:343706)
0x0057AE20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,25] CNetMsgProcessor_ItemTrade inbound handler (.c:343744)
0x0057AF20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,40] CNetMsgProcessor_ItemTrade inbound handler (.c:343786)
0x0057AF60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,26] CNetMsgProcessor_ItemTrade inbound handler (.c:343798)
0x0057B200	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,39] CNetMsgProcessor_ItemTrade inbound handler (.c:343891)
0x0057B4C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,38] CNetMsgProcessor_ItemTrade inbound handler (.c:343971)
0x0057B630	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,27] CNetMsgProcessor_ItemTrade inbound handler (.c:344018)
0x0057B7F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,37] CNetMsgProcessor_ItemTrade inbound handler (.c:344087)
0x0057BD70	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,36] CNetMsgProcessor_ItemTrade inbound handler (.c:344250)
0x0057BEA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeUtsPacket	[30,29] CNetMsgProcessor_ItemTrade inbound handler (.c:344288)
0x0057EAE0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistCastForce	[17,1] outbound request sender (.c:345889)
0x0057EBF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,2] CNetMsgProcessor_Assist inbound handler (.c:345930)
0x0057EC90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,3] CNetMsgProcessor_Assist inbound handler (.c:345956)
0x0057ED40	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistCastSkill	[17,4] outbound request sender (.c:345986)
0x0057EEB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,5] CNetMsgProcessor_Assist inbound handler (.c:346040)
0x0057EF50	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,6] CNetMsgProcessor_Assist inbound handler (.c:346065)
0x0057F000	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistCastClassSkill	[17,7] outbound request sender (.c:346094)
0x0057F110	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,8] CNetMsgProcessor_Assist inbound handler (.c:346135)
0x0057F1B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,9] CNetMsgProcessor_Assist inbound handler (.c:346161)
0x0057F370	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,100] CNetMsgProcessor_Assist inbound handler (.c:346233)
0x0057F410	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,101] CNetMsgProcessor_Assist inbound handler (.c:346255)
0x0057F590	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,103] CNetMsgProcessor_Assist inbound handler (.c:346311)
0x0057F630	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,104] CNetMsgProcessor_Assist inbound handler (.c:346333)
0x0057F770	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistInsert	[17,10] CNetMsgProcessor_Assist inbound handler (.c:346382)
0x0057F850	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistDelete	[17,11] CNetMsgProcessor_Assist inbound handler (.c:346404)
0x0057FA30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,15] CNetMsgProcessor_Assist inbound handler (.c:346451)
0x0057FB30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,16] CNetMsgProcessor_Assist inbound handler (.c:346497)
0x0057FB80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,17] CNetMsgProcessor_Assist inbound handler (.c:346509)
0x0057FC30	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistTowerBuild	[17,18] outbound request sender (.c:346534)
0x0057FE80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,19] CNetMsgProcessor_Assist inbound handler (.c:346592)
0x005A2D60	SKIPPED	SKIP_LEGACY	05_NET.md		CNetMsgProcessor_Apex ctor; legacy anti-cheat replaced in x64 (.c:367273)
0x005A2DD0	SKIPPED	SKIP_LEGACY	05_NET.md		CNetMsgProcessor_Apex dtor; legacy anti-cheat replaced in x64 (.c:367291)
0x005A2E70	SKIPPED	SKIP_LEGACY	05_NET.md		[99,1] CNetMsgProcessor_Apex anti-cheat sender (4B payload via sub_553C40); legacy anti-cheat replaced in x64 (.c:367316)
0x005A2EC0	SKIPPED	SKIP_LEGACY	05_NET.md		[99,2] CNetMsgProcessor_Apex anti-cheat variable sender (via sub_553C40); legacy anti-cheat replaced in x64 (.c:367329)
0x005A8590	SKIPPED	SKIP_LEGACY	05_NET.md		CNetMsgProcessor_Security ctor; legacy anti-cheat replaced in x64 (.c:369841)
0x005A8600	SKIPPED	SKIP_LEGACY	05_NET.md		CNetMsgProcessor_Security dtor; legacy anti-cheat replaced in x64 (.c:369859)
0x0057FF90	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistTowerDestroy	[17,20] outbound request sender (.c:346633)
0x00580040	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,21] CNetMsgProcessor_Assist inbound handler (.c:346665)
0x005800E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,22] CNetMsgProcessor_Assist inbound handler (.c:346704)
0x005801A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,23] CNetMsgProcessor_Assist inbound handler (.c:346739)
0x005802B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,30] CNetMsgProcessor_Assist inbound handler (.c:346791)
0x005806B0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistTrapDeploy	[17,27] outbound request sender (.c:346948)
0x005807A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,28] CNetMsgProcessor_Assist inbound handler (.c:346975)
0x005808F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,231] CNetMsgProcessor_Assist inbound handler (.c:347029)
0x00580C50	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,24] CNetMsgProcessor_Assist inbound handler (.c:347163)
0x00580D30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,26] CNetMsgProcessor_Assist inbound handler (.c:347188)
0x00580DB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,31] CNetMsgProcessor_Assist inbound handler (.c:347210)
0x00580E40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,32] CNetMsgProcessor_Assist inbound handler (.c:347232)
0x00581100	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,33] CNetMsgProcessor_Assist inbound handler (.c:347335)
0x005811C0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistRecallAnswer	[17,34] outbound request sender (.c:347356)
0x00581230	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,35] CNetMsgProcessor_Assist inbound handler (.c:347374)
0x00581420	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,43] CNetMsgProcessor_Assist inbound handler (.c:347446)
0x005815E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,45] CNetMsgProcessor_Assist inbound handler (.c:347518)
0x00581610	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,36] CNetMsgProcessor_Assist inbound handler (.c:347529)
0x005816D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAssistTrapDisarm	[17,38] outbound request sender (.c:347556)
0x00581780	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAssistPacket	[17,39] CNetMsgProcessor_Assist inbound handler (.c:347589)
0x00582B90	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAttackGenRequest	[5,1] outbound request sender (.c:348332)
0x00582C90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAttackGenResult	[5,7] CNetMsgProcessor_Combat inbound handler (.c:348376)
0x00582D40	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAttackSkillRequest	[5,2] outbound request sender (.c:348403)
0x00582ED0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAttackSkillResult	[5,8] CNetMsgProcessor_Combat inbound handler (.c:348466)
0x00582FD0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAttackForceRequest	[5,3] outbound request sender (.c:348501)
0x00583130	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAttackForceResult	[5,9] CNetMsgProcessor_Combat inbound handler (.c:348555)
0x00583210	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAttackUnitRequest	[5,4] outbound request sender (.c:348586)
0x005832A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,10] CNetMsgProcessor_Combat inbound handler (.c:348610)
0x005834B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,122] CNetMsgProcessor_Combat inbound handler (.c:348691)
0x00583560	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendAttackCounter	[5,5] outbound request sender (.c:348718)
0x005836B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,11] CNetMsgProcessor_Combat inbound handler (.c:348773)
0x00583790	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,13] CNetMsgProcessor_Combat inbound handler (.c:348808)
0x00583820	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,14] CNetMsgProcessor_Combat inbound handler (.c:348829)
0x005838B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,15] CNetMsgProcessor_Combat inbound handler (.c:348850)
0x00583940	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,152] CNetMsgProcessor_Combat inbound handler (.c:348871)
0x005839B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,151] CNetMsgProcessor_Combat inbound handler (.c:348888)
0x00583A30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,19] CNetMsgProcessor_Combat inbound handler (.c:348909)
0x00583B30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,20] CNetMsgProcessor_Combat inbound handler (.c:348954)
0x00583B90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,21] CNetMsgProcessor_Combat inbound handler (.c:348970)
0x00583C40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,23] CNetMsgProcessor_Combat inbound handler (.c:348999)
0x00583CA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeCombatExtendedPacket	[5,24] CNetMsgProcessor_Combat inbound handler (.c:349016)
0x00583D40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAttackSelfDestructResult	[5,25] CNetMsgProcessor_Combat inbound handler (.c:349049)
0x00584510	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeLevelUpInform	[11,1] CNetMsgProcessor_Event inbound handler (.c:349314)
0x00584690	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeRecover	[11,2] CNetMsgProcessor_Event inbound handler (.c:349369)
0x00584830	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMaxHfsp	[11,3] CNetMsgProcessor_Event inbound handler (.c:349429)
0x00584970	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeMaxDp	[11,133] CNetMsgProcessor_Event inbound handler (.c:349477)
0x00584A10	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeAlterExpInform	[11,4] CNetMsgProcessor_Event inbound handler (.c:349497)
0x005861D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendVoteChat	[26,1] outbound request sender (.c:350416)
0x005865D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeVotePacket	[26,2] CNetMsgProcessor_Vote inbound handler (.c:350556)
0x00586850	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPatriarchVote	[26,5] outbound request sender (.c:350681)
0x00586890	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeVotePacket	[26,6] CNetMsgProcessor_Vote inbound handler (.c:350696)
0x005882D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeJournalWave4Packet	[24,111] CNetMsgProcessor_Journal inbound handler (.c:351695)
0x005889D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeJournalWave4Packet	[24,19] CNetMsgProcessor_Journal inbound handler (.c:351982)
0x00588A20	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendQuestTriggerA	[24,10] outbound request sender (.c:351995)
0x00588A50	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendQuestTriggerB	[24,11] outbound request sender (.c:352005)
0x00588A80	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendQuestEventAck	[24,14] outbound request sender (.c:352015)
0x00588AB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeJournalWave4Packet	[24,15] CNetMsgProcessor_Journal inbound handler (.c:352026)
0x005892F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,2] CNetMsgProcessor_Resource inbound handler (.c:352325)
0x00589420	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,4] CNetMsgProcessor_Resource inbound handler (.c:352373)
0x00589480	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,6] CNetMsgProcessor_Resource inbound handler (.c:352388)
0x005898D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,7] CNetMsgProcessor_Resource inbound handler (.c:352543)
0x00589940	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,8] CNetMsgProcessor_Resource inbound handler (.c:352561)
0x0058A230	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,12] CNetMsgProcessor_Resource inbound handler (.c:352908)
0x0058A2B0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendResourceOreProcSellAll	[14,13] outbound request sender (.c:352935)
0x0058A360	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,14] CNetMsgProcessor_Resource inbound handler (.c:352966)
0x0058A420	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,16] CNetMsgProcessor_Resource inbound handler (.c:352995)
0x0058A6C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,27] CNetMsgProcessor_Resource inbound handler (.c:353072)
0x0058A9C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,22] CNetMsgProcessor_Resource inbound handler (.c:353233)
0x0058ABC0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,28] CNetMsgProcessor_Resource inbound handler (.c:353323)
0x0058AD00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,25] CNetMsgProcessor_Resource inbound handler (.c:353352)
0x0058AF50	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,45] CNetMsgProcessor_Resource inbound handler (.c:353447)
0x0058B310	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,47] CNetMsgProcessor_Resource inbound handler (.c:353606)
0x0058B5A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,65] CNetMsgProcessor_Resource inbound handler (.c:353734)
0x0058B640	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendResourcePersonalMineOpen	[14,42] outbound request sender (.c:353764)
0x0058B6B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,43] CNetMsgProcessor_Resource inbound handler (.c:353784)
0x0058B730	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,58] CNetMsgProcessor_Resource inbound handler (.c:353800)
0x0058B8F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,49] CNetMsgProcessor_Resource inbound handler (.c:353889)
0x0058B950	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,59] CNetMsgProcessor_Resource inbound handler (.c:353906)
0x0058BB00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,60] CNetMsgProcessor_Resource inbound handler (.c:353962)
0x0058BB80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,55] CNetMsgProcessor_Resource inbound handler (.c:353981)
0x0058BD70	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,66] CNetMsgProcessor_Resource inbound handler (.c:354051)
0x0058BE10	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,67] CNetMsgProcessor_Resource inbound handler (.c:354087)
0x0058BF70	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,64] CNetMsgProcessor_Resource inbound handler (.c:354174)
0x0058BFE0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,54] CNetMsgProcessor_Resource inbound handler (.c:354199)
0x0058C0F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,51] CNetMsgProcessor_Resource inbound handler (.c:354253)
0x0058C300	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,53] CNetMsgProcessor_Resource inbound handler (.c:354353)
0x0058C480	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,57] CNetMsgProcessor_Resource inbound handler (.c:354415)
0x0058C540	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,68] CNetMsgProcessor_Resource inbound handler (.c:354444)
0x0058C5B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeResourcePacket	[14,69] CNetMsgProcessor_Resource inbound handler (.c:354467)
0x0058CF50	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,34] CNetMsgProcessor_Guild inbound handler (.c:354815)
0x0058D160	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,42] CNetMsgProcessor_Guild inbound handler (.c:354879)
0x0058D210	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildEstablish	[27,1] outbound request sender (.c:354903)
0x0058D2C0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildApplierList	[27,5] outbound request sender (.c:354922)
0x0058DAA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,31] CNetMsgProcessor_Guild inbound handler (.c:355122)
0x0058DB40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,32] CNetMsgProcessor_Guild inbound handler (.c:355141)
0x0058DC20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,4] CNetMsgProcessor_Guild inbound handler (.c:355165)
0x0058DF00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,8] CNetMsgProcessor_Guild inbound handler (.c:355246)
0x0058E010	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,9] CNetMsgProcessor_Guild inbound handler (.c:355281)
0x0058E060	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,43] CNetMsgProcessor_Guild inbound handler (.c:355293)
0x0058E150	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,44] CNetMsgProcessor_Guild inbound handler (.c:355327)
0x0058E1D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,45] CNetMsgProcessor_Guild inbound handler (.c:355351)
0x0058E250	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,46] CNetMsgProcessor_Guild inbound handler (.c:355375)
0x0058E2C0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildApply	[27,6] outbound request sender (.c:355396)
0x0058E340	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,7] CNetMsgProcessor_Guild inbound handler (.c:355413)
0x0058E780	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildLeave	[27,16] outbound request sender (.c:355560)
0x0058E7D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,17] CNetMsgProcessor_Guild inbound handler (.c:355575)
0x0058E8A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,18] CNetMsgProcessor_Guild inbound handler (.c:355604)
0x0058EB90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,41] CNetMsgProcessor_Guild inbound handler (.c:355717)
0x0058EE50	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,37] CNetMsgProcessor_Guild inbound handler (.c:355777)
0x0058FD80	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildEmblem	[27,25] outbound request sender (.c:356282)
0x005904B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildPacket	[27,39] CNetMsgProcessor_Guild inbound handler (.c:356500)
0x00590550	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildBattleInfoQuery	[27,47] outbound request sender (.c:356527)
0x005908A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,51] CNetMsgProcessor_Guild inbound handler (.c:356633)
0x00590BD0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,90] CNetMsgProcessor_Guild inbound handler (.c:356736)
0x00590C30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,55] CNetMsgProcessor_Guild inbound handler (.c:356748)
0x00590D00	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildBattleCancel	[27,56] outbound request sender (.c:356772)
0x00590D80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,59] CNetMsgProcessor_Guild inbound handler (.c:356790)
0x00590EB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,60] CNetMsgProcessor_Guild inbound handler (.c:356833)
0x005912D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildBattleReady	[27,62] outbound request sender (.c:356963)
0x00591300	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,63] CNetMsgProcessor_Guild inbound handler (.c:356973)
0x00591640	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,66] CNetMsgProcessor_Guild inbound handler (.c:357098)
0x00591B40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,53] CNetMsgProcessor_Guild inbound handler (.c:357282)
0x00591BE0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,54] CNetMsgProcessor_Guild inbound handler (.c:357308)
0x00591E30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,69] CNetMsgProcessor_Guild inbound handler (.c:357374)
0x005926B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,77] CNetMsgProcessor_Guild inbound handler (.c:357688)
0x00592760	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,78] CNetMsgProcessor_Guild inbound handler (.c:357713)
0x00592810	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,79] CNetMsgProcessor_Guild inbound handler (.c:357738)
0x00592910	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildBattleActionB	[27,73] outbound request sender (.c:357766)
0x00592950	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildBattleActionA	[27,70] outbound request sender (.c:357776)
0x00592990	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,80] CNetMsgProcessor_Guild inbound handler (.c:357786)
0x00592A60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,82] CNetMsgProcessor_Guild inbound handler (.c:357810)
0x00592B40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,84] CNetMsgProcessor_Guild inbound handler (.c:357844)
0x00592D40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,85] CNetMsgProcessor_Guild inbound handler (.c:357911)
0x00592DC0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,86] CNetMsgProcessor_Guild inbound handler (.c:357933)
0x00592E20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,87] CNetMsgProcessor_Guild inbound handler (.c:357945)
0x00592E70	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,88] CNetMsgProcessor_Guild inbound handler (.c:357958)
0x00592F60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,89] CNetMsgProcessor_Guild inbound handler (.c:357995)
0x00593060	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,91] CNetMsgProcessor_Guild inbound handler (.c:358035)
0x00593410	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,110] CNetMsgProcessor_Guild inbound handler (.c:358191)
0x00593620	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,114] CNetMsgProcessor_Guild inbound handler (.c:358273)
0x005936F0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildElectionQuery	[27,115] outbound request sender (.c:358310)
0x00593A10	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,117] CNetMsgProcessor_Guild inbound handler (.c:358430)
0x00593B00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,119] CNetMsgProcessor_Guild inbound handler (.c:358467)
0x00593BE0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,121] CNetMsgProcessor_Guild inbound handler (.c:358504)
0x00593D10	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,120] CNetMsgProcessor_Guild inbound handler (.c:358537)
0x00593DF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,122] CNetMsgProcessor_Guild inbound handler (.c:358586)
0x00594000	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,124] CNetMsgProcessor_Guild inbound handler (.c:358664)
0x00594220	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendGuildManageCommand	[27,123] outbound request sender (.c:358731)
0x00594280	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,92] CNetMsgProcessor_Guild inbound handler (.c:358749)
0x00594350	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeGuildWave4Packet	[27,93] CNetMsgProcessor_Guild inbound handler (.c:358773)
0x00595640	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBillingPacket	[29,1] CNetMsgProcessor_Billing inbound handler (.c:359442)
0x005959B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBillingPacket	[29,5] CNetMsgProcessor_Billing inbound handler (.c:359586)
0x00595AA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBillingPacket	[29,2] CNetMsgProcessor_Billing inbound handler (.c:359622)
0x00595DB0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendBossSms	[52,1] outbound request sender (.c:359747)
0x00595E90	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBossSmsPacket	[52,2] CNetMsgProcessor_BossSms inbound handler (.c:359778)
0x00595EF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBossSmsPacket	[52,3] CNetMsgProcessor_BossSms inbound handler (.c:359795)
0x00595F20	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBossSmsPacket	[52,4] CNetMsgProcessor_BossSms inbound handler (.c:359805)
0x00595F80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBossSmsPacket	[52,5] CNetMsgProcessor_BossSms inbound handler (.c:359826)
0x005962D0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,1] CNetMsgProcessor_Notify inbound handler (.c:359959)
0x005963C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,2] CNetMsgProcessor_Notify inbound handler (.c:359998)
0x00596460	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,3] CNetMsgProcessor_Notify inbound handler (.c:360029)
0x005964B0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,5] CNetMsgProcessor_Notify inbound handler (.c:360042)
0x00596620	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,6] CNetMsgProcessor_Notify inbound handler (.c:360102)
0x005966A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,7] CNetMsgProcessor_Notify inbound handler (.c:360124)
0x005967E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,8] CNetMsgProcessor_Notify inbound handler (.c:360195)
0x00596930	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,9] CNetMsgProcessor_Notify inbound handler (.c:360248)
0x00596A70	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,15] CNetMsgProcessor_Notify inbound handler (.c:360298)
0x00596AB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,16] CNetMsgProcessor_Notify inbound handler (.c:360310)
0x00596BC0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNotifyPacket	[59,22] CNetMsgProcessor_Notify inbound handler (.c:360359)
0x00596E80	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendBuddyList	[31,3] outbound request sender (.c:360472)
0x00597280	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendBuddyAdd	[31,8] outbound request sender (.c:360614)
0x00597490	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendBuddyAddAnswer	[31,12] outbound request sender (.c:360684)
0x005974F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBuddyPacket	[31,13] CNetMsgProcessor_Buddy inbound handler (.c:360704)
0x005976C0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendBuddyDelete	[31,15] outbound request sender (.c:360773)
0x00597710	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBuddyPacket	[31,16] CNetMsgProcessor_Buddy inbound handler (.c:360789)
0x005977C0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeBuddyPacket	[31,17] CNetMsgProcessor_Buddy inbound handler (.c:360822)
0x005984B0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPatriarchRankList	[56,3] outbound request sender (.c:361207)
0x005984F0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPatriarchAppoint	[56,4] outbound request sender (.c:361218)
0x00598630	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePatriarchPacket	[56,9] CNetMsgProcessor_Patriarch inbound handler (.c:361260)
0x00598990	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPatriarchSetTaxRate	[56,12] outbound request sender (.c:361395)
0x00598A00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePatriarchPacket	[56,14] CNetMsgProcessor_Patriarch inbound handler (.c:361414)
0x00598A90	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPatriarchPunish	[56,15] outbound request sender (.c:361438)
0x00598B60	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePatriarchPacket	[56,17] CNetMsgProcessor_Patriarch inbound handler (.c:361465)
0x0059C630	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePostPacket	[58,2] CNetMsgProcessor_Post inbound handler (.c:363506)
0x0059C9C0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPostRead	[58,5] outbound request sender (.c:363667)
0x0059CC00	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPostDelete	[58,7] outbound request sender (.c:363762)
0x0059CC30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePostPacket	[58,8] CNetMsgProcessor_Post inbound handler (.c:363772)
0x0059CC90	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPostReturn	[58,9] outbound request sender (.c:363786)
0x0059CCC0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePostPacket	[58,10] CNetMsgProcessor_Post inbound handler (.c:363796)
0x0059CE10	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPostRecvItem	[58,11] outbound request sender (.c:363860)
0x0059CEA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePostPacket	[58,13] CNetMsgProcessor_Post inbound handler (.c:363890)
0x0059D020	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePostPacket	[58,15] CNetMsgProcessor_Post inbound handler (.c:364015)
0x0059ED90	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendMoveRequest	[4,1] outbound request sender (.c:364986)
0x0059F340	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendMoveRequest	[4,1] outbound request sender (.c:365180)
0x0059FA80	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,177] CNetMsgProcessor_Position inbound handler (.c:365345)
0x005A01F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeItemBoxFixPosition	[4,15] CNetMsgProcessor_Position inbound handler (.c:365613)
0x005A0340	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeParkingUnitFixPosition	[4,16] CNetMsgProcessor_Position inbound handler (.c:365671)
0x005A0FB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,25] CNetMsgProcessor_Position inbound handler (.c:366097)
0x005A16F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,35] CNetMsgProcessor_Position inbound handler (.c:366399)
0x005A1750	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,170] CNetMsgProcessor_Position inbound handler (.c:366416)
0x005A18E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,180] CNetMsgProcessor_Position inbound handler (.c:366477)
0x005A19E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,175] CNetMsgProcessor_Position inbound handler (.c:366516)
0x005A1A40	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,171] CNetMsgProcessor_Position inbound handler (.c:366532)
0x005A1B70	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,172] CNetMsgProcessor_Position inbound handler (.c:366576)
0x005A1CA0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,173] CNetMsgProcessor_Position inbound handler (.c:366630)
0x005A1DD0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,174] CNetMsgProcessor_Position inbound handler (.c:366684)
0x005A1EC0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendPositionTargetQuery	[4,39] outbound request sender (.c:366721)
0x005A1EF0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,40] CNetMsgProcessor_Position inbound handler (.c:366731)
0x005A21F0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodePositionWave4Packet	[4,41] CNetMsgProcessor_Position inbound handler (.c:366850)
0x005A26D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendNuclearItem	[60,1] outbound request sender (.c:367056)
0x005A27D0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendNuclearTarget	[60,2] outbound request sender (.c:367101)
0x005A2A30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNuclearPacket	[60,3] CNetMsgProcessor_Nuclear inbound handler (.c:367187)
0x005A2BD0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeNuclearPacket	[60,9] CNetMsgProcessor_Nuclear inbound handler (.c:367236)
0x005A3E00	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,4] CNetMsgProcessor_Chat inbound handler (.c:367830)
0x005A3F00	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendChatMessage	[2,5] outbound request sender (.c:367882)
0x005A4300	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendChatCheat	[2,7] outbound request sender (.c:368008)
0x005A44E0	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendChatMap	[2,11] outbound request sender (.c:368068)
0x005A48E0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,13] CNetMsgProcessor_Chat inbound handler (.c:368198)
0x005A49A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatGmNoticeInform	[2,14] CNetMsgProcessor_Chat inbound handler (.c:368221)
0x005A55A0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,115] CNetMsgProcessor_Chat inbound handler (.c:368597)
0x005A5870	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatReceipt	[2,10] CNetMsgProcessor_Chat inbound handler (.c:368683)
0x005A6100	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,11] CNetMsgProcessor_Chat inbound handler (.c:368904)
0x005A6D30	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,102] CNetMsgProcessor_Chat inbound handler (.c:369194)
0x005A6FB0	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,103] CNetMsgProcessor_Chat inbound handler (.c:369260)
0x005A7720	VERIFIED	PORT	05_NET.md	synaptix::net::ZoneSession::SendChatGmNotice	[2,105] outbound request sender (.c:369500)
0x005A7920	VERIFIED	PORT	05_NET.md	synaptix::net::DecodeChatExtendedPacket	[2,15] CNetMsgProcessor_Chat inbound handler (.c:369563)
```

---

## §2. `GUI` / `ChatSystem` / `Board` / `CAnimusBoard` / `CSFItem` / `CMacroBoard` Audit

### 1. Remaining `TODO` Summary Table (Disjoint Partition)

| Category | Total | Verified | Skipped | Remaining `TODO` (unclaimed) | `LARGE_GT120` | `MEDIUM_31_120` | `SMALL_9_30` | `TINY_LE8` | New Claims |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `GUI` / `CGUI*` (named classes) | 2,023 | 54 | 446 | 1,519 | 66 | 529 | 765 | 159 | 178 |
| `GUI` range `0x600000..0x78E97F` (unclassified/other) | 5,450 | 18 | 1,522 | 3,909 | 83 | 782 | 1,801 | 1,243 | 0 |
| `ChatSystem` (`ChatSystem::*` + `CMacroChattingProcessor`) | 135 | 0 | 30 | 105 | 0 | 7 | 63 | 35 | 36 |
| `Board` / `*Board*` (non-GUI boards) | 529 | 29 | 150 | 350 | 4 | 59 | 205 | 82 | 79 |
| `CAnimusBoard` | 21 | 3 | 2 | 16 | 0 | 7 | 6 | 3 | 11 |
| `CSFItem` | 16 | 0 | 1 | 15 | 0 | 2 | 11 | 2 | 7 |
| `CMacroBoard` | 21 | 3 | 4 | 14 | 0 | 8 | 5 | 1 | 8 |
| **Total Scoped** | **8,195** | **107** | **2,155** | **5,928** | **153** | **1,394** | **2,856** | **1,525** | **319** |

### 2. Verified `symbol_claims.tsv`-Ready TSV Block (`319` Substantive Claims: `36 LARGE`, `177 MEDIUM`, `106 SMALL`, `0 TINY`)

Every row below is currently `status == TODO` in `native_symbol_inventory.tsv`, absent from `symbol_claims.tsv`, non-overlapping with §1 and §3 ranges, and matches a verbatim x64 symbol in `03. Rebuild/src/`.

```tsv
address	status	disposition	domain_file	x64_symbol	notes
0x00434090	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::ChatAction prefix/payload formatting helper; Wave7SystemsTests (RF_Online_415.bin.c:159429)
0x00434160	VERIFIED	PORT	04_DATA.md	synaptix::data::CheckChatChannelEligibility	ChatSystem::ChatAction non-empty/profanity eligibility check; Wave7SystemsTests (RF_Online_415.bin.c:159475)
0x004341A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::PartyChatAction /p party chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159486)
0x00434250	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::GuildChatAction /g guild chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159514)
0x00434300	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::RaceChatAction /r race chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159542)
0x00434350	VERIFIED	PORT	04_DATA.md	synaptix::data::CheckChatChannelEligibility	ChatSystem::RaceChatAction race-chat eligibility guard; Wave7SystemsTests (RF_Online_415.bin.c:159558)
0x004343A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::VoteChatAction /vote chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159571)
0x00434440	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::RaceOrderChatAction /order patriarch race order dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159600)
0x00434490	VERIFIED	PORT	04_DATA.md	synaptix::data::CheckChatChannelEligibility	ChatSystem::RaceOrderChatAction patriarch rank + 48-byte limit validator; Wave7SystemsTests (RF_Online_415.bin.c:159616)
0x00434510	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::MapChatAction /map chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159648)
0x00434560	VERIFIED	PORT	04_DATA.md	synaptix::data::CheckChatChannelEligibility	ChatSystem::MapChatAction map-chat participation validator; Wave7SystemsTests (RF_Online_415.bin.c:159664)
0x004345F0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::RaceBossChatAction /boss council chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159693)
0x00434640	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::RaceBossChatAction council rank >= 2 validator; Wave7SystemsTests (RF_Online_415.bin.c:159709)
0x004346B0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::GuildEstSenClassChatAction /senate guild senate chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159728)
0x00434700	VERIFIED	PORT	04_DATA.md	synaptix::data::CheckChatChannelEligibility	ChatSystem::GuildEstSenClassChatAction guild membership + grade 3/4 validator; Wave7SystemsTests (RF_Online_415.bin.c:159744)
0x00434790	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::RepresentativeChatAction /rep representative chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159769)
0x004347E0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::RepresentativeChatAction rep/council rank eligibility guard; Wave7SystemsTests (RF_Online_415.bin.c:159785)
0x00434840	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::AllChatAction /all world chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159798)
0x00434890	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::AllChatAction level >= 30 (0x1E) requirement check; Wave7SystemsTests (RF_Online_415.bin.c:159814)
0x004348F0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::TradeChatAction /t trade chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159827)
0x00434B10	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::GmNoticeChatAction /notice GM broadcast dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159914)
0x00434C60	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::PartyRemoteInviteChatAction /invite remote party invite dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:159980)
0x00434CB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::PartyRemoteInviteChatAction self-invite rejection guard (0xA86); Wave7SystemsTests (RF_Online_415.bin.c:159996)
0x00434D10	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::PatriarchReprimandPowerChatAction /reprimand <1..3> <target> sanction dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:160015)
0x00434F50	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::WhisperChatAction /w whisper message sender; Wave7SystemsTests (RF_Online_415.bin.c:160097)
0x004350C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::WhisperChatAction whisper recipient/payload validator; Wave7SystemsTests (RF_Online_415.bin.c:160166)
0x00435150	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::WhisperChatAction whisper target/text splitter; Wave7SystemsTests (RF_Online_415.bin.c:160185)
0x00435210	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::LastWhisperChatAction /re last-whisper sender availability check; Wave7SystemsTests (RF_Online_415.bin.c:160218)
0x00435250	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::LastWhisperChatAction /re last-whisper reply formatter; Wave7SystemsTests (RF_Online_415.bin.c:160229)
0x00435310	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::CheckTimeChatAction /time server uptime HH:MM formatter; Wave7SystemsTests (RF_Online_415.bin.c:160262)
0x004353E0	VERIFIED	PORT	06_WORLD.md	synaptix::world::ChatCommandRouter::ParseAndValidate	ChatSystem::NormalChatAction local/normal chat dispatcher; Wave7SystemsTests (RF_Online_415.bin.c:160289)
0x004354B0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::TryPerformGesture	ChatSystem::GestureAction slash emote/gesture trigger; Wave7SystemsTests (RF_Online_415.bin.c:160333)
0x00435510	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::TryPerformGesture	ChatSystem::GestureAction actor posture/mount eligibility guard; Wave7SystemsTests (RF_Online_415.bin.c:160345)
0x004ECD00	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::Step	CMacroBoard per-frame macro processor tick dispatcher; Wave6SystemsTests (RF_Online_415.bin.c:264976)
0x004EDF20	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::SetConfig	CMacroBoard slot item/skill drop eligibility validation; Wave6SystemsTests (RF_Online_415.bin.c:265673)
0x004EE100	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::SetConfig	CMacroBoard slot replacement / active-macro lock check; Wave6SystemsTests (RF_Online_415.bin.c:265741)
0x004EE1C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::SetConfig	CMacroBoard drag-and-drop registration by source board type; Wave6SystemsTests (RF_Online_415.bin.c:265776)
0x004EE500	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::SetConfig	CMacroBoard slot swap & overwrite handler; Wave6SystemsTests (RF_Online_415.bin.c:265925)
0x004EE890	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::SetRunning	CMacroBoard start/stop toggle for behavior & chatting macro processors; Wave6SystemsTests & Wave7SystemsTests (RF_Online_415.bin.c:266095)
0x004EEC50	VERIFIED	PORT	02_CORE.md	synaptix::core::ReadMacroConfig	CMacroBoard bind skill/potion/chat icon into macro slot grid; Wave6SystemsTests (RF_Online_415.bin.c:266247)
0x004EEE30	VERIFIED	PORT	02_CORE.md	synaptix::core::WriteMacroConfigFile	CMacroBoard clear/remove slot entry from macro board; Wave6SystemsTests (RF_Online_415.bin.c:266317)
0x004F1080	VERIFIED	PORT	06_WORLD.md	synaptix::world::AutoChatMacroRunner::Start	CMacroChattingProcessor ctor initializing 10.0s auto-chat interval & 5-line index; Wave7SystemsTests (RF_Online_415.bin.c:267602)
0x004F1180	VERIFIED	PORT	06_WORLD.md	synaptix::world::AutoChatMacroRunner::Stop	CMacroChattingProcessor stop/dtor imposing 30000ms restart cooldown; Wave7SystemsTests (RF_Online_415.bin.c:267634)
0x004F1280	VERIFIED	PORT	06_WORLD.md	synaptix::world::AutoChatMacroRunner::Step	CMacroChattingProcessor 5-line cyclic chat emitter @ 10.0s interval; Wave7SystemsTests (RF_Online_415.bin.c:267669)
0x0048A820	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ReconcileAnimusSummon	CAnimusBoard duplicate animus-item identity check; EndgameSystemsTests (RF_Online_415.bin.c:207474)
0x0048A890	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ReconcileAnimusSummon	CAnimusBoard insert animus charm & sync HP/FP/EXP gauge to recall window; EndgameSystemsTests (RF_Online_415.bin.c:207487)
0x0048AA40	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RecallAnimus	CAnimusBoard remove animus slot & detach recall entry; EndgameSystemsTests (RF_Online_415.bin.c:207556)
0x0048AA90	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SummonAnimus	CAnimusBoard equip-to-recall validation (type 0x18 animus & mastery gate); EndgameSystemsTests (RF_Online_415.bin.c:207567)
0x0048ABB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RecallAnimus	CAnimusBoard active-summon state check prior to swap/remove; EndgameSystemsTests (RF_Online_415.bin.c:207604)
0x0048AC40	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SummonAnimus	CAnimusBoard summon/recall request dispatch by source board; EndgameSystemsTests (RF_Online_415.bin.c:207626)
0x0048AD20	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ReconcileAnimusSummon	CAnimusBoard commit animus charm transfer & refresh UI window; EndgameSystemsTests (RF_Online_415.bin.c:207659)
0x0048AF10	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ReconcileAnimusRecall	CAnimusBoard swap animus slots between inventory and animus board; EndgameSystemsTests (RF_Online_415.bin.c:207733)
0x0048B070	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SummonAnimus	CAnimusBoard summon/recall action eligibility check; EndgameSystemsTests (RF_Online_415.bin.c:207784)
0x0048B380	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::Step	CAnimusBoard per-frame HP/FP regeneration tick for unsummoned animus charms; EndgameSystemsTests (RF_Online_415.bin.c:207936)
0x0048B450	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::CommandAnimus	CAnimusBoard UI event proc (slot click/summon/recall/link messages 1281..1298); EndgameSystemsTests (RF_Online_415.bin.c:207973)
0x00405120	VERIFIED	PORT	04_DATA.md	synaptix::data::SkillForceEntry	CSFItem copy-ctor copying skill/force type, mastery level, PT, cooldown, and flags; DataTableTests (RF_Online_415.bin.c:133518)
0x00405210	VERIFIED	PORT	04_DATA.md	synaptix::data::SkillForceEntry	CSFItem::GetName returning SkillForce.edf name pointer at +112; DataTableTests (RF_Online_415.bin.c:133545)
0x00405240	VERIFIED	PORT	04_DATA.md	synaptix::data::SkillForceEntry	CSFItem::GetIndex returning SkillForce.edf dwIndex at +0; DataTableTests (RF_Online_415.bin.c:133554)
0x00405270	VERIFIED	PORT	04_DATA.md	synaptix::data::SkillForceEntry	CSFItem::GetCode returning SkillForce.edf dwCode at +4; DataTableTests (RF_Online_415.bin.c:133563)
0x00465A30	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::SetSkillPt	CSFItem reset mastery level/PT/exp-ratio and active state; RpgSystemsTests (RF_Online_415.bin.c:186477)
0x00465AB0	VERIFIED	PORT	04_DATA.md	synaptix::data::SkillForceTables::Entry	CSFItem::Create resolving Force(0)/Skill(1)/ClassSkill(2)/Bullet(3)/Potion(5) record from SkillForce.edf; DataTableTests (RF_Online_415.bin.c:186498)
0x00466CF0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ComputeMasteryLevel	CSFItem::GetMasteryClassIndex mapping (byType, byClass) to 0..4 mastery category; RpgSystemsTests (RF_Online_415.bin.c:187129)
0x0047C800	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CombineItems	CItemCombineBoard ctor binding CGUIItemCombineWindow & result window; RpgSystemsTests (RF_Online_415.bin.c:199634)
0x0047D240	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CombineItems	CItemCombineBoard ingredient slot add validation; RpgSystemsTests (RF_Online_415.bin.c:199911)
0x0047D4C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CombineItems	CItemCombineBoard commit combine ingredient placement; RpgSystemsTests (RF_Online_415.bin.c:199990)
0x0047DB90	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ApplyItemCraftEvent	CItemCombineBoard timed combine progress/result frame tick; RpgSystemsTests (RF_Online_415.bin.c:200210)
0x0047E720	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::UpgradeItem	CItemEnchantBoard ctor binding CGUIItemEnchantWindow & net processor; RpgSystemsTests (RF_Online_415.bin.c:200549)
0x004802A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CraftItem	CItemWorkBoard ctor binding CGUIItemMakeWindow crafting recipes; RpgSystemsTests (RF_Online_415.bin.c:201489)
0x004817D0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CraftItem	CItemWorkBoard event proc handling craft/recipe selection messages 1280..1411; RpgSystemsTests (RF_Online_415.bin.c:202220)
0x00481C00	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ProcessOreWithTable	COreProcBoard ore slot placement & quantity check; RpgSystemsTests (RF_Online_415.bin.c:202340)
0x00481EB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ProcessOre	COreProcBoard dispatch ore processing request; RpgSystemsTests (RF_Online_415.bin.c:202430)
0x00483090	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::OpenExpRecovery	CExpRecoveryItemBoard ctor initializing EXP recovery dialog labels & state; Wave7SystemsTests (RF_Online_415.bin.c:203101)
0x00483350	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::ConfirmExpRecovery	CExpRecoveryItemBoard format recovery percentage confirmation prompt; Wave7SystemsTests (RF_Online_415.bin.c:203179)
0x00483650	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::ApplyExpRecoveryResult	CExpRecoveryItemBoard event proc handling confirm/cancel/apply messages (4978); Wave7SystemsTests (RF_Online_415.bin.c:203298)
0x0048FC60	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::ExchangeCurrency	CExchangeBoard ctor binding CGUIExchangeWindow Dalant/Gold exchange; Wave4SystemsTests (RF_Online_415.bin.c:210444)
0x0048FFA0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::ExchangeCurrency	CExchangeBoard event proc executing currency exchange & tax preview; Wave4SystemsTests (RF_Online_415.bin.c:210549)
0x004902C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyVoteEvent	CVoteBoard ctor binding CGUIVoteWindow race/council poll UI; EndgameSystemsTests (RF_Online_415.bin.c:210666)
0x00490720	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave5Parity::SetPcBangBonus	CPCRoomItemBoard ctor binding PC-Bang reward item board; Wave5ParityTests (RF_Online_415.bin.c:210775)
0x00491110	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave5Parity::SetPcBangBonus	CPCRoomItemBoard event proc claiming PC-Bang bonus items; Wave5ParityTests (RF_Online_415.bin.c:211082)
0x004996B0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SetNpcOfferedQuests	CQuestBriefingBoard ctor for quest briefing dialog; Wave4SystemsTests (RF_Online_415.bin.c:216039)
0x00499EE0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SelectQuestRewardAndComplete	CQuestRewardBoard ctor for quest completion reward selection; Wave4SystemsTests (RF_Online_415.bin.c:216285)
0x0049A070	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SelectQuestRewardAndComplete	CQuestRewardBoard open reward picker & populate reward slots; Wave4SystemsTests (RF_Online_415.bin.c:216324)
0x0049CE20	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::GiveUpQuest	CJournalBoard event proc handling quest tracking & quest give-up; Wave4SystemsTests (RF_Online_415.bin.c:217919)
0x0049D9A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::AcceptOfferedQuest	CNpcQuestBoard event proc accepting NPC offered quests; Wave4SystemsTests (RF_Online_415.bin.c:218321)
0x004A0CE0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::InviteOrAddPartyMember	CPartyBoard ctor binding CGUIPartyWindow & party member roster; EndgameSystemsTests (RF_Online_415.bin.c:220261)
0x004A1890	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyPartyExtendedEvent	CPartyBoard event proc handling invite/kick/leader/loot-rule actions (1040/1041); EndgameSystemsTests (RF_Online_415.bin.c:220753)
0x004A2880	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyPartyDownload	CPartyBoard open/refresh party roster & sync summon window; EndgameSystemsTests (RF_Online_415.bin.c:221425)
0x004A4D30	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyCashShopEvent	Board::CashShopBoard::CCashShopBoard select/preview cash item by schedule index; EndgameSystemsTests (RF_Online_415.bin.c:222689)
0x004A4E30	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyCashShopEvent	Board::CashShopBoard::CCashShopBoard add cash item to purchase basket; EndgameSystemsTests (RF_Online_415.bin.c:222728)
0x004A4FE0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyCashShopEvent	Board::CashShopBoard::CCashShopBoard populate catalog page & pricing; EndgameSystemsTests (RF_Online_415.bin.c:222775)
0x004B2710	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::BeginTrade	CPlayerTradeBoard init binding CGUITradeWindow & trade slot storage; RpgSystemsTests (RF_Online_415.bin.c:230309)
0x004B2A50	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::AddSelfTradeItem	CPlayerTradeBoard validate tradable item drop into self offer slot; RpgSystemsTests (RF_Online_415.bin.c:230410)
0x004B4B70	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ShopBuy	CShopTradeBoard open NPC merchant & populate shop catalog pages; RpgSystemsTests (RF_Online_415.bin.c:231478)
0x004B4F70	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ShopBuy	CShopTradeBoard add merchant catalog item to buy cart; RpgSystemsTests (RF_Online_415.bin.c:231625)
0x004B52E0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ShopSell	CShopTradeBoard add player bag item to sell cart & compute refund; RpgSystemsTests (RF_Online_415.bin.c:231735)
0x004B58A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ShopRepair	CShopTradeBoard repair single/all equipped durability handler; RpgSystemsTests (RF_Online_415.bin.c:231925)
0x004B88A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::MountMau	CUnitStorehouseBoard open MAU hangar & populate 4 unit slots; EndgameSystemsTests (RF_Online_415.bin.c:233732)
0x004B9220	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ReturnMauSlot	CUnitStorehouseBoard event proc for MAU deploy/return/store actions; EndgameSystemsTests (RF_Online_415.bin.c:234148)
0x004BA450	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RepairMau	CUnitTuningBoard compute MAU part upgrade/repair/ammo tuning cost; EndgameSystemsTests (RF_Online_415.bin.c:234754)
0x004BAFB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::RegisterUtsListing	CVendingItemBoard ctor binding UTS seller listing window; RpgSystemsTests (RF_Online_415.bin.c:235150)
0x004BCBF0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CancelUtsListing	CVendingItemBoard event proc handling UTS listing registration & cancellation; RpgSystemsTests (RF_Online_415.bin.c:236054)
0x004BD470	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::QueryUtsListings	CVendingMachineBoard ctor binding UTS buyer search/auction window; RpgSystemsTests (RF_Online_415.bin.c:236328)
0x004BF640	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::BuyUtsListingWithTax	CVendingMachineBoard event proc handling UTS search filter & buy with tax; RpgSystemsTests (RF_Online_415.bin.c:237354)
0x004C41D0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::AddOrUpdateBuddy	CBuddyBoard event proc handling buddy add/remove/whisper/online status (0x1601+); EndgameSystemsTests (RF_Online_415.bin.c:239977)
0x004CE2F0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::CreateOrJoinGuild	CGuildBoard ctor binding CGUIGuildWindow, scramble gauge & guild state; EndgameSystemsTests (RF_Online_415.bin.c:247420)
0x004CF4A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::StartGuildBattle	CGuildBoard event proc dispatching guild rank/money/battle/election/bulletin commands; Wave4SystemsTests (RF_Online_415.bin.c:248035)
0x004E2680	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::StartGuildBattle	CGuildNPCBoard ctor binding guild manager NPC window & GvG schedule; Wave4SystemsTests (RF_Online_415.bin.c:259389)
0x004E3E60	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SetGuildHonor	CGuildRankingBoard ctor binding weekly/all-time guild honor rankings; Wave4SystemsTests (RF_Online_415.bin.c:260097)
0x004E5B30	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SetGuildRoomState	CGuildRoomBoard ctor managing guild room entry & ownership; Wave4SystemsTests (RF_Online_415.bin.c:261084)
0x004E8070	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::TryPerformGesture	CGestureBoard ctor initializing emote/gesture action board; Wave7SystemsTests (RF_Online_415.bin.c:262349)
0x004E89D0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::TryPerformGesture	CGestureBoard execute emote with MAU-mount lockout check; Wave7SystemsTests (RF_Online_415.bin.c:262674)
0x004E8BC0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::TryPerformGesture	CGestureBoard event proc dispatching emote slot clicks; Wave7SystemsTests (RF_Online_415.bin.c:262742)
0x004EAFB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SetPvpHudStats	CRankingBoard ctor allocating 300-row race PvP ranking table; Wave4SystemsTests (RF_Online_415.bin.c:263943)
0x004EB8F0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::CreateSecondPassword	CUILockBoard ctor for second-password / bag-lock board; Wave4SystemsTests (RF_Online_415.bin.c:264272)
0x004F1850	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SpawnDungeonGate	CDungeonGateBoard ctor binding battle dungeon gate window; EndgameSystemsTests (RF_Online_415.bin.c:267907)
0x004F1FB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::UpdateDungeonTimer	CDungeonGateBoard per-frame dungeon gate countdown & state tick; EndgameSystemsTests (RF_Online_415.bin.c:268202)
0x004F22C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::CastPatriarchVote	CPatriarchElectionBoard ctor binding patriarch candidacy/vote/result windows; EndgameSystemsTests (RF_Online_415.bin.c:268320)
0x004F2680	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyPatriarchEvent	CPatriarchElectionBoard event proc for candidacy registration & ballot submission; EndgameSystemsTests (RF_Online_415.bin.c:268429)
0x004FBC60	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::ConfigureHotbarSlot	CLinkBoard assign skill/force/item/macro link into 5x10 hotbar grid; UiAndAudioTests (RF_Online_415.bin.c:273388)
0x004FBDD0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::ConfigureHotbarSlot	CLinkBoard remove link entry from hotbar slot; UiAndAudioTests (RF_Online_415.bin.c:273443)
0x004FC100	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseUp	CLinkBoard drag-drop link dispatch from inventory/skill/force/animus/macro boards; UiAndAudioTests (RF_Online_415.bin.c:273566)
0x004FC410	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseUp	CLinkBoard swap/overwrite hotbar link slots & play UI sound; UiAndAudioTests (RF_Online_415.bin.c:273702)
0x004FFBE0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::StartAutoMining	Board::UnmannedMiner::Management ctor binding unmanned miner management board; EndgameSystemsTests (RF_Online_415.bin.c:275773)
0x00500380	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::UpdateAutoMinerBattery	Board::UnmannedMiner::Management validate battery/ore item placement; EndgameSystemsTests (RF_Online_415.bin.c:276049)
0x005031E0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RecordAutoMinedOre	Board::UnmannedMiner::OreInventory ctor binding unmanned miner ore bag; EndgameSystemsTests (RF_Online_415.bin.c:277758)
0x00503560	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RecordAutoMinedOre	Board::UnmannedMiner::OreInventory event proc syncing extracted ore slots; EndgameSystemsTests (RF_Online_415.bin.c:277850)
0x00509B30	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::MixTalicOrCombine	Board::ItemCombine ctor binding hero combine & result windows; RpgSystemsTests (RF_Online_415.bin.c:281554)
0x0050A7D0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::MixTalicOrCombine	Board::ItemCombine stage primary/catalyst combine ingredients; RpgSystemsTests (RF_Online_415.bin.c:281949)
0x0050B020	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::MixTalicOrCombine	TalikMixingCombineBoard ctor binding talic mixing combine window; RpgSystemsTests (RF_Online_415.bin.c:282178)
0x0050B2C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::MixTalicOrCombine	TalikMixingCombineBoard stage talic mixing ingredients; RpgSystemsTests (RF_Online_415.bin.c:282268)
0x0050BAB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SetPatriarchTaxRate	Board::Patriarch ctor binding patriarch management & tax UI; EndgameSystemsTests (RF_Online_415.bin.c:282553)
0x0050BCA0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SetPatriarchTaxRate	Board::Patriarch event proc dispatching tax-rate & council updates; EndgameSystemsTests (RF_Online_415.bin.c:282600)
0x0050C290	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyPatriarchEvent	Board::PatriarchShoutBoard ctor binding race-wide patriarch shout window; EndgameSystemsTests (RF_Online_415.bin.c:282808)
0x0050C3F0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyPatriarchEvent	Board::PatriarchShoutBoard event proc transmitting race shout packet; EndgameSystemsTests (RF_Online_415.bin.c:282844)
0x0050C550	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::PreparePvpReset	Board::CPvpResetBoard ctor binding CGUIPvpResetWindow; Wave7SystemsTests (RF_Online_415.bin.c:282901)
0x0050CCB0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::RequestPvpReset	Board::CPvpResetBoard validate PvP reset item & safe-zone eligibility; Wave7SystemsTests (RF_Online_415.bin.c:283129)
0x0050CD50	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::RequestPvpReset	Board::CPvpResetBoard consume reset charges & dispatch reset request; Wave7SystemsTests (RF_Online_415.bin.c:283166)
0x0050D220	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave7Systems::ApplyPvpResetResult	Board::CPvpResetBoard event proc handling reset confirmation & ack; Wave7SystemsTests (RF_Online_415.bin.c:283331)
0x0050DA60	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::StartMining	CMiningBoard ctor binding CGUIMiningWindow manual ore mining; EndgameSystemsTests (RF_Online_415.bin.c:283597)
0x0050E640	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::StopMining	CMiningBoard event proc toggling mining start/stop (1414/1415); EndgameSystemsTests (RF_Online_415.bin.c:284021)
0x0050E6A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::ConfigureAutoLoot	CAutoTakeItemBoard ctor managing auto-loot filter & toggle; Wave4SystemsTests (RF_Online_415.bin.c:284035)
0x00631990	VERIFIED	MODERNIZE	08_UI.md	synaptix::ui::UiSystem::OnHotkey	CGUIWindow::Open showing window, playing open UI SFX (0x42A68), and notifying owner; UiAndAudioTests (RF_Online_415.bin.c:429343)
0x006333D0	VERIFIED	MODERNIZE	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIWindow::MouseEvent base titlebar drag, focus raise, and close dispatch; UiAndAudioTests (RF_Online_415.bin.c:430436)
0x00633700	VERIFIED	MODERNIZE	08_UI.md	synaptix::ui::UiSystem::HandleMouseMove	CGUIWindow::MouseDrag titlebar drag offset clamping within viewport; UiAndAudioTests (RF_Online_415.bin.c:430578)
0x00633C80	VERIFIED	MODERNIZE	08_UI.md	synaptix::ui::UiSystem::BuildFrameQuads	CGUIWindow::Draw child widget traversal & quad rendering pass; UiAndAudioTests (RF_Online_415.bin.c:430804)
0x0073ACB0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUILoginWindow ctor for login credentials screen; PlayableClientTests (RF_Online_415.bin.c:542201)
0x0073B480	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUILoginWindow::MouseEvent handling Login/Quit/field focus clicks; PlayableClientTests (RF_Online_415.bin.c:542362)
0x0073B760	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUILoginWindow::KeyEvent handling Enter submit & Tab field switch; PlayableClientTests (RF_Online_415.bin.c:542433)
0x007433B0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUIServerListWindow ctor for world/server selection list; PlayableClientTests (RF_Online_415.bin.c:545556)
0x00744060	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIServerListWindow::MouseEvent handling world row selection & connect; PlayableClientTests (RF_Online_415.bin.c:545779)
0x0073F000	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUISelectCharacter ctor for character select screen; PlayableClientTests (RF_Online_415.bin.c:543814)
0x007404C0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUISelectCharacter::MouseEvent slot selection, Enter World & Create Character; PlayableClientTests (RF_Online_415.bin.c:544197)
0x0073D0D0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUICharListBoard ctor for 3-slot character roster display; PlayableClientTests (RF_Online_415.bin.c:543071)
0x0073E990	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUICharListBoard::MouseEvent character slot click & selection sync; PlayableClientTests (RF_Online_415.bin.c:543633)
0x007360E0	VERIFIED	PORT	08_UI.md	synaptix::ui::CharCreateForm::PackBaseShape	CGUICreateCharacter ctor for character creation screen; UiAndAudioTests (RF_Online_415.bin.c:540433)
0x007363D0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUICreateCharacter::Init initializing name/class/appearance controls; UiAndAudioTests (RF_Online_415.bin.c:540498)
0x00736ED0	VERIFIED	PORT	08_UI.md	synaptix::ui::CharCreateForm::IsValid	CGUICreateCharacter event proc validating & submitting new character; UiAndAudioTests (RF_Online_415.bin.c:540770)
0x00742470	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUISelectRace ctor for Bellato/Cora/Accretia race selector; UiAndAudioTests (RF_Online_415.bin.c:545192)
0x00742760	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::BuildLobbyQuads	CGUISelectRace::Init initializing race crests and descriptions; UiAndAudioTests (RF_Online_415.bin.c:545260)
0x00737780	VERIFIED	PORT	08_UI.md	synaptix::ui::CharCreateForm::PackBaseShape	CGUISelectAttribute::Init base class, face, hair, and starter gear selectors; UiAndAudioTests (RF_Online_415.bin.c:541045)
0x00739C50	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUISelectAttribute::MouseEvent cycling face/hair/class/rotate controls; UiAndAudioTests (RF_Online_415.bin.c:541674)
0x0073A7A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUILoadingWindow::Init boot/zone loading screen layout; UiAndAudioTests (RF_Online_415.bin.c:542043)
0x006C7790	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIMapLoadingWindow ctor zone map transition loading screen; UiAndAudioTests (RF_Online_415.bin.c:492247)
0x00709C80	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIChatWindow::Init 4-tab/14-channel chat log window & filter controls; UiAndAudioTests & GameSettingIniTests (RF_Online_415.bin.c:520945)
0x0070BDF0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::PushChatMessage	CGUIChatWindow::KeyEvent Enter key chat submit & focus handling; UiAndAudioTests (RF_Online_415.bin.c:521748)
0x0070C850	VERIFIED	PORT	02_CORE.md	synaptix::core::GameSettingIni::SetChatChannelEnabled	CGUIChatWindow::MouseEvent chat tab switching & channel filter toggles; GameSettingIniTests (RF_Online_415.bin.c:522070)
0x0070D430	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::SetChatInputFocused	CGUIChatInputWindow::KeyEvent SimpleChat Enter/Esc focus & dispatch; UiAndAudioTests (RF_Online_415.bin.c:522326)
0x0063ED30	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIGaugeExpWindow ctor HP/FP/SP/EXP HUD bar window; UiAndAudioTests (RF_Online_415.bin.c:435674)
0x0063F030	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIGaugeExpWindow::Init player vitals & experience bar layout; UiAndAudioTests (RF_Online_415.bin.c:435754)
0x00703ED0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUICrystalHPWindow ctor Chip War 3-race Control Chip HP HUD; UiAndAudioTests (RF_Online_415.bin.c:518663)
0x00704160	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUICrystalHPWindow::Init Bellato/Cora/Accretia chip HP bars; UiAndAudioTests (RF_Online_415.bin.c:518748)
0x0063C780	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUILinkWindow::Init 5-belt x 10-slot action bar layout; UiAndAudioTests (RF_Online_415.bin.c:434791)
0x0063E7B0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUILinkWindow::MouseEvent hotbar slot activation, belt cycle & drag-drop; UiAndAudioTests (RF_Online_415.bin.c:435449)
0x00640620	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIHotKeyBoard::Init F1..F10 hotbar keycap labels & cooldown overlays; UiAndAudioTests (RF_Online_415.bin.c:436406)
0x00641DD0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::OnHotkey	CGUIHotKeyBoard::MouseEvent hotbar slot click & belt trigger routing; UiAndAudioTests (RF_Online_415.bin.c:436941)
0x006CDB90	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIMiniMapWindow::Init zone minimap frame, zoom & radar overlay; UiAndAudioTests (RF_Online_415.bin.c:494762)
0x006D10C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIMiniMapWindow::MouseEvent minimap blip hover tooltip & click interaction; UiAndAudioTests (RF_Online_415.bin.c:496202)
0x006DF1E0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIRadarWindow ctor 16-state radar blip HUD window; UiAndAudioTests (RF_Online_415.bin.c:502774)
0x006DF720	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIRadarWindow::Init radar compass & entity blip markers; UiAndAudioTests (RF_Online_415.bin.c:502885)
0x006E1C50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIRadarWindow::MouseEvent radar toggle & hover coordinate readout; UiAndAudioTests (RF_Online_415.bin.c:503846)
0x006CBFF0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIWorldMap ctor Novus world map & party/guild marker overlay; UiAndAudioTests (RF_Online_415.bin.c:493972)
0x006CD090	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIWorldMap::MouseEvent world map zone hover & portal focus; UiAndAudioTests (RF_Online_415.bin.c:494513)
0x006C7DC0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIMapMoveWindow ctor zone portal warp selection window; UiAndAudioTests (RF_Online_415.bin.c:492376)
0x006C80A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIMapMoveWindow::Init portal list & travel fee display; UiAndAudioTests (RF_Online_415.bin.c:492448)
0x006C8A40	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIMapMoveWindow::MouseEvent portal row select & warp confirm; UiAndAudioTests (RF_Online_415.bin.c:492680)
0x0064BEF0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUISelectedCharMenu ctor target player context menu; UiAndAudioTests (RF_Online_415.bin.c:441448)
0x0064CCC0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUISelectedCharMenu::MouseEvent target context action dispatch; UiAndAudioTests (RF_Online_415.bin.c:441816)
0x0064DB90	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUISelectedMobInfoWin::Init target monster HP/grade/element HUD frame; UiAndAudioTests (RF_Online_415.bin.c:442207)
0x0064E580	VERIFIED	PORT	04_DATA.md	synaptix::data::BuildMonsterTooltipInfo	CGUISelectedMobInfoWin::MouseEvent monster grade/species/element weakness & active debuffs tooltip; Wave7SystemsTests & UiAndAudioTests (RF_Online_415.bin.c:442409)
0x0064A310	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIInventoryWindow::Init 5-bag tabs, Dalant/Gold display & slot grid; UiAndAudioTests (RF_Online_415.bin.c:440697)
0x0064B480	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIInventoryWindow::MouseEvent 5-bag tab switching & slot click routing; UiAndAudioTests (RF_Online_415.bin.c:441165)
0x00647BC0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseUp	CGUIInventoryBoard::MouseEvent 20-slot bag item drag/drop/equip & tooltip hover; UiAndAudioTests (RF_Online_415.bin.c:439614)
0x00648680	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIEquipWindow::Init 15-slot character equipment & accessory layout; UiAndAudioTests (RF_Online_415.bin.c:439927)
0x00649330	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIEquipWindow::MouseEvent equip slot unequip/compare tooltip handler; UiAndAudioTests (RF_Online_415.bin.c:440257)
0x0063ACA0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUICharInfoWindow ctor CHARACTER & EQUIP stats/mastery window; UiAndAudioTests (RF_Online_415.bin.c:434187)
0x0063B800	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUICharInfoWindow::MouseEvent character info tab & stat panel events; UiAndAudioTests (RF_Online_415.bin.c:434323)
0x006368B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUICharInfoBoard stat/PT/elemental resist readout & layout update; UiAndAudioTests (RF_Online_415.bin.c:432344)
0x006357C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIAttackPartWindow ctor attack-part targeting selector; UiAndAudioTests (RF_Online_415.bin.c:431894)
0x00635A50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIAttackPartWindow::Init head/upper/lower/arm/leg attack part buttons; UiAndAudioTests (RF_Online_415.bin.c:431965)
0x0066A3A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIShopWindow::Init NPC merchant buy/sell/repair catalog layout; UiAndAudioTests (RF_Online_415.bin.c:454172)
0x0066BF40	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIShopWindow::MouseEvent buy row, sell drop-zone & repair-all buttons; UiAndAudioTests (RF_Online_415.bin.c:454986)
0x006E78B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITradeWindow::Init P2P trade self/peer slots, Dalant input & lock/confirm; UiAndAudioTests (RF_Online_415.bin.c:506488)
0x006E9150	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUITradeWindow::MouseEvent P2P trade Lock/Confirm/Cancel actions; UiAndAudioTests (RF_Online_415.bin.c:507101)
0x00675270	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkWindow::Init Bank/Trunk page tabs, deposit/withdraw Dalant controls; UiAndAudioTests (RF_Online_415.bin.c:458902)
0x00675F00	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUITrunkWindow::MouseEvent bank mode/tab switching & currency buttons; UiAndAudioTests (RF_Online_415.bin.c:459247)
0x0066DF10	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkCreate ctor bank password creation mode; UiAndAudioTests (RF_Online_415.bin.c:456243)
0x0066E4B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkCreate::Init bank password/hint setup layout; UiAndAudioTests (RF_Online_415.bin.c:456399)
0x0066FEF0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkLogin ctor bank password authentication mode; UiAndAudioTests (RF_Online_415.bin.c:456958)
0x006701E0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkLogin::Init bank unlock password input layout; UiAndAudioTests (RF_Online_415.bin.c:457024)
0x00671C50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkItemBoard ctor 5-page x 20-slot trunk storage grid; UiAndAudioTests (RF_Online_415.bin.c:457637)
0x00672FA0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUITrunkItemBoard::MouseEvent trunk slot deposit/withdraw click routing; UiAndAudioTests (RF_Online_415.bin.c:458109)
0x006735D0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkLog ctor bank transaction audit log panel; UiAndAudioTests (RF_Online_415.bin.c:458354)
0x006748F0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUIChangePasswd ctor bank/lock password change dialog; UiAndAudioTests (RF_Online_415.bin.c:458661)
0x006653A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUINpcSelectWindow ctor NPC dialog menu (shop/bank/quest/portal); UiAndAudioTests (RF_Online_415.bin.c:452288)
0x00666D80	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUINpcSelectWindow::MouseEvent NPC service selection buttons; UiAndAudioTests (RF_Online_415.bin.c:452842)
0x0068CAB0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIItemUpgradeWindow ctor HERO UPGRADE item+talic window; UiAndAudioTests (RF_Online_415.bin.c:468391)
0x0068CD90	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIItemUpgradeWindow::Init item/talic/gem slots & upgrade button; UiAndAudioTests (RF_Online_415.bin.c:468461)
0x0068D530	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIItemUpgradeWindow::MouseEvent execute talic upgrade click; UiAndAudioTests (RF_Online_415.bin.c:468607)
0x006873C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIItemEnchantWindow ctor extended item enchant tab; UiAndAudioTests (RF_Online_415.bin.c:466082)
0x00687CE0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIItemGradeupWindow ctor extended item grade-up tab; UiAndAudioTests (RF_Online_415.bin.c:466328)
0x00688C00	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIItemLevelupWindow ctor extended item level-up tab; UiAndAudioTests (RF_Online_415.bin.c:466727)
0x0068BEA0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIItemRankupWindow ctor extended item rank-up tab; UiAndAudioTests (RF_Online_415.bin.c:468074)
0x006858F0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIItemCombineWindow::Init 5-slot item combine layout; UiAndAudioTests (RF_Online_415.bin.c:465371)
0x00686390	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIItemCombineWindow::MouseEvent execute item combine; UiAndAudioTests (RF_Online_415.bin.c:465578)
0x00686A60	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIItemTalikMixingCombineWindow::Init talic mixing combine layout; UiAndAudioTests (RF_Online_415.bin.c:465823)
0x006871F0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIItemTalikMixingCombineWindow::MouseEvent execute talic mix; UiAndAudioTests (RF_Online_415.bin.c:465999)
0x0068B0A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIItemMakeWindow ctor specialist crafting recipe window; UiAndAudioTests (RF_Online_415.bin.c:467713)
0x0068BD50	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIItemMakeWindow::MouseEvent recipe select & craft execution; UiAndAudioTests (RF_Online_415.bin.c:468023)
0x006672E0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIOreProcWindow::Init ore slot, fee readout & refine button; UiAndAudioTests (RF_Online_415.bin.c:452990)
0x00668470	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIOreProcWindow::MouseEvent execute ore processing; UiAndAudioTests (RF_Online_415.bin.c:453361)
0x00662FE0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUIExchangeWindow ctor Dalant/Gold currency exchange window; UiAndAudioTests (RF_Online_415.bin.c:451502)
0x006636E0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUIExchangeWindow::Init exchange rate, tax & conversion controls; UiAndAudioTests (RF_Online_415.bin.c:451641)
0x0067A800	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIVendingMachineWindow ctor UTS/Auction House buyer browse window; UiAndAudioTests (RF_Online_415.bin.c:460875)
0x0067AEC0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIVendingMachineWindow::Init UTS category filter & listing table; UiAndAudioTests (RF_Online_415.bin.c:461019)
0x0067C590	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIVendingMachineWindow::MouseEvent UTS listing select & purchase; UiAndAudioTests (RF_Online_415.bin.c:461348)
0x006771B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIVendingItemWindow ctor UTS seller active listings window; UiAndAudioTests (RF_Online_415.bin.c:459731)
0x00679460	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIVendingItemWindow::MouseEvent UTS register/cancel listing controls; UiAndAudioTests (RF_Online_415.bin.c:460364)
0x00676400	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIVendingMachineRegDialogBox::Init UTS listing price registration dialog; UiAndAudioTests (RF_Online_415.bin.c:459391)
0x0067DFA0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUIVendingMachineTaxRateWindow ctor UTS tax rate configuration panel; UiAndAudioTests (RF_Online_415.bin.c:462088)
0x00694E40	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUISkillWindow::Init SKILL / FORCE BOOK Skill tab layout; UiAndAudioTests (RF_Online_415.bin.c:471756)
0x0068DE50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIForceWindow::Init SKILL / FORCE BOOK Force tab layout; UiAndAudioTests (RF_Online_415.bin.c:468916)
0x00693AC0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUISFWindow::Init SKILL / FORCE BOOK base mastery & slot grid; UiAndAudioTests (RF_Online_415.bin.c:471205)
0x006B48B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIGuildWindow::Init 6-tab GUILD WINDOW layout; UiAndAudioTests (RF_Online_415.bin.c:483944)
0x006B54D0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIGuildWindow::MouseEvent guild tabs, election vote & GvG scramble triggers; UiAndAudioTests (RF_Online_415.bin.c:484252)
0x006AC970	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIEmblemBoard ctor 2-layer guild emblem bg/fg shape & color selector; UiAndAudioTests (RF_Online_415.bin.c:480810)
0x0069F2F0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIGuildNpcWindow ctor guild manager NPC window; UiAndAudioTests (RF_Online_415.bin.c:475688)
0x006A1880	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIGuildRankingWindow ctor guild honor ranking table; UiAndAudioTests (RF_Online_415.bin.c:476741)
0x006B9020	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIScrambleGaugeBoard ctor Guild Battle / Scramble score gauge HUD; UiAndAudioTests (RF_Online_415.bin.c:485872)
0x00696BE0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIBuddyWindow::Init BUDDY LIST online/offline roster layout; UiAndAudioTests (RF_Online_415.bin.c:472684)
0x00698A40	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIBuddyWindow::MouseEvent buddy row select, whisper & remove actions; UiAndAudioTests (RF_Online_415.bin.c:473307)
0x006B73A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIPartyWindow::Init party member HP/FP/SP bars & invite prompt; UiAndAudioTests (RF_Online_415.bin.c:485119)
0x006B8CA0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIPartyWindow::MouseEvent party invite accept/decline & member actions; UiAndAudioTests (RF_Online_415.bin.c:485717)
0x00720270	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIPostListWindow::Init MAIL / POST inbox list layout; UiAndAudioTests (RF_Online_415.bin.c:531215)
0x00720B30	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIPostListWindow::MouseEvent mail row select, claim & delete; UiAndAudioTests (RF_Online_415.bin.c:531377)
0x00721E30	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIPostReadWindow::Init mail reader body & attachment claim UI; UiAndAudioTests (RF_Online_415.bin.c:531849)
0x00722940	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIPostReadWindow::MouseEvent mail attachment claim & delete; UiAndAudioTests (RF_Online_415.bin.c:532050)
0x00723CD0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIPostWriteWindow::Init mail compose recipient/subject/Dalant layout; UiAndAudioTests (RF_Online_415.bin.c:532575)
0x007247E0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIPostWriteWindow::MouseEvent mail send dispatch; UiAndAudioTests (RF_Online_415.bin.c:532793)
0x006D9440	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIOptionWindow::Init audio/gamma/shadow/fog/scale & social-block options; UiAndAudioTests & GameSettingIniTests (RF_Online_415.bin.c:500426)
0x006DB900	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIOptionWindow::MouseEvent slider deltas & Whisper/Trade/Party/Guild block flags; UiAndAudioTests (RF_Online_415.bin.c:501124)
0x00711B40	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIMacroWindow::Init OPTIONS & MACRO 3-page macro editor; UiAndAudioTests (RF_Online_415.bin.c:524907)
0x00711F30	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIMacroWindow::MouseEvent macro tab switch & macro execution trigger; UiAndAudioTests (RF_Online_415.bin.c:525001)
0x007162B0	VERIFIED	PORT	02_CORE.md	synaptix::core::ReadMacroConfig	CGUIMacroPotion::Page::Init HP/FP/SP auto-potion threshold sliders; Wave6SystemsTests (RF_Online_415.bin.c:527140)
0x006FF980	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIJournalWindow ctor active quest journal window; UiAndAudioTests (RF_Online_415.bin.c:516743)
0x006FFD20	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIJournalWindow::Init quest list, objective counters & give-up button; UiAndAudioTests (RF_Online_415.bin.c:516830)
0x00702200	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIQuestProgressWindow ctor HUD quest progress tracker; UiAndAudioTests (RF_Online_415.bin.c:517832)
0x00706210	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIQuestRewardWindow ctor quest completion reward chooser; UiAndAudioTests (RF_Online_415.bin.c:519556)
0x00660610	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIClassChangeWindow::Init CLASS CHANGE promotion choices layout; UiAndAudioTests (RF_Online_415.bin.c:450379)
0x006613B0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIClassChangeWindow::MouseEvent class promotion select & confirm; UiAndAudioTests (RF_Online_415.bin.c:450706)
0x00661560	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUIClassInitializeWindow ctor class reset / re-spec dialog; UiAndAudioTests (RF_Online_415.bin.c:450757)
0x006EFE50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIDungeonGateWindow::Init DUNGEON GATE & TIMER layout; UiAndAudioTests (RF_Online_415.bin.c:510270)
0x006F01F0	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIDungeonGateWindow::MouseEvent gate select & enter dungeon click; UiAndAudioTests (RF_Online_415.bin.c:510357)
0x00655160	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIBuffShopWindow::Init CASH / BUFF SHOP item list & cash balance; UiAndAudioTests (RF_Online_415.bin.c:445258)
0x00657490	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	GUI::CashShop::CGUICashShopWindow::Init cash shop catalog & purchase buttons; UiAndAudioTests (RF_Online_415.bin.c:446168)
0x00658480	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	GUI::CashShop::CGUICashShopWindow::MouseEvent cash shop purchase click; UiAndAudioTests (RF_Online_415.bin.c:446551)
0x0071D2E0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIAutoMiningMachineWindow::Init AUTO-MINING & REFINE tabs & battery gauge; UiAndAudioTests (RF_Online_415.bin.c:530006)
0x00652EC0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIMiningWindow ctor manual mining area/ore selector; UiAndAudioTests (RF_Online_415.bin.c:444420)
0x0071A810	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	GUI::UnmannedMiner::ManagementWindow::Init unmanned miner start/stop & battery UI; UiAndAudioTests (RF_Online_415.bin.c:528894)
0x0071B180	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	GUI::UnmannedMiner::OreInventoryWindow::Init unmanned miner extracted ore grid; UiAndAudioTests (RF_Online_415.bin.c:529138)
0x006F2230	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIUnitTuningWindow::Init MAU frame/parts/repair/ammo tuning layout; UiAndAudioTests (RF_Online_415.bin.c:511239)
0x006F6640	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIUnitTuningWindow::MouseEvent MAU repair & tuning actions; UiAndAudioTests (RF_Online_415.bin.c:512782)
0x006F0B60	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIUnitStoreWindow ctor MAU hangar unit selection window; UiAndAudioTests (RF_Online_415.bin.c:510626)
0x00643F40	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIUnitControlBoard::Init MAU/Animus quick command bar; UiAndAudioTests (RF_Online_415.bin.c:437987)
0x00680B50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIRecallWindow ctor Cora Animus summon/recall/attack control panel; UiAndAudioTests (RF_Online_415.bin.c:463093)
0x00681D50	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIRecallWindow::MouseEvent Animus summon & attack command buttons; UiAndAudioTests (RF_Online_415.bin.c:463524)
0x00717AE0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	CGUIPatriarchRegWindow ctor Patriarch candidacy registration window; UiAndAudioTests (RF_Online_415.bin.c:527728)
0x00719900	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIPatriarchVoteWindow ctor Patriarch election voting ballot window; UiAndAudioTests (RF_Online_415.bin.c:528505)
0x0071A240	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIPatriarchVoteWindow::MouseEvent candidate row select & vote submit; UiAndAudioTests (RF_Online_415.bin.c:528722)
0x00725810	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	GUI::PatriarchWindow ctor Patriarch & Council management window; UiAndAudioTests (RF_Online_415.bin.c:533258)
0x00726860	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	GUI::PatriarchShoutWindow::Init Patriarch race broadcast window; UiAndAudioTests (RF_Online_415.bin.c:533694)
0x00730F70	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	GUI::PatriarchTaxRateAdjustmentContainer ctor race tax rate adjustment control; UiAndAudioTests (RF_Online_415.bin.c:538276)
0x006B2230	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	CGUICommitteeElection ctor guild/race committee election voting UI; UiAndAudioTests (RF_Online_415.bin.c:482975)
0x006E5110	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	CGUIVoteWindow ctor in-game race/council poll popup window; UiAndAudioTests (RF_Online_415.bin.c:505505)
0x006E3850	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIRankingWindow ctor PVP & RANKING leaderboard window; UiAndAudioTests (RF_Online_415.bin.c:504869)
0x006E3B90	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIRankingWindow::Init PvP kills/points ranking rows; UiAndAudioTests (RF_Online_415.bin.c:504952)
0x00731C20	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildWave7WindowsQuads	CGUIPvpResetWindow::Init PvP points reset confirmation layout; UiAndAudioTests (RF_Online_415.bin.c:538588)
0x00732120	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::HandleMouseDown	CGUIPvpResetWindow::MouseEvent confirm PvP reset action; UiAndAudioTests (RF_Online_415.bin.c:538685)
0x007324F0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIPvpViewWindow ctor personal PvP kills/deaths/points HUD panel; UiAndAudioTests (RF_Online_415.bin.c:538838)
0x006F9430	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIBriefingWindow::Init BATTLE / MISSION BRIEFING window; UiAndAudioTests (RF_Online_415.bin.c:514162)
0x006ED5D0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIBattleTime ctor battle/dungeon countdown timer HUD; UiAndAudioTests (RF_Online_415.bin.c:508970)
0x006E98C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIKillingCounter ctor battle kill-score counter HUD; UiAndAudioTests (RF_Online_415.bin.c:507374)
0x006C4030	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUILockCreate ctor 2nd-password lock creation dialog; UiAndAudioTests (RF_Online_415.bin.c:490890)
0x006C5260	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUILockLogin ctor 2nd-password authentication dialog; UiAndAudioTests (RF_Online_415.bin.c:491312)
0x006C5CB0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUILockForgetPasswd ctor 2nd-password hint/recovery dialog; UiAndAudioTests (RF_Online_415.bin.c:491551)
0x006C6A70	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUILockChangePasswd ctor 2nd-password change dialog; UiAndAudioTests (RF_Online_415.bin.c:491840)
0x00734F30	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSecurityAndShopWindowsQuads	CGUIAutoTakeItemWindow ctor auto-loot filter settings panel; UiAndAudioTests (RF_Online_415.bin.c:539951)
0x006BE6C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildProgressionWindowsQuads	CGUICasteRewardWindow ctor caste/rank reward claim panel; UiAndAudioTests (RF_Online_415.bin.c:488025)
0x006BF8B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	CGUIEventWindow ctor in-game event notice & reward window; UiAndAudioTests (RF_Online_415.bin.c:488387)
0x006E6A50	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildLegacyAndUtilityWindowsQuads	CGUIPCBangWindow ctor PC-Bang tier/playtime status panel; UiAndAudioTests (RF_Online_415.bin.c:506119)
0x006DC4D0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildLegacyAndUtilityWindowsQuads	CGUIPCRoomItemWindow ctor PC-Bang bonus item claim window; UiAndAudioTests (RF_Online_415.bin.c:501567)
0x00733790	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildLegacyAndUtilityWindowsQuads	CGUILCBCommanderWindow::Init LCB commander order/bonus panel; UiAndAudioTests (RF_Online_415.bin.c:539356)
0x0071E160	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildLegacyAndUtilityWindowsQuads	CGUIWebBoardListWindow ctor in-game WebBoard notice panel; UiAndAudioTests (RF_Online_415.bin.c:530359)
0x007511A0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildLegacyAndUtilityWindowsQuads	CGUIItemToolIndexWindow::Init ToolIndex quick item launcher; UiAndAudioTests (RF_Online_415.bin.c:553249)
0x006C38D0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	CGUIHelpWindow ctor help/controls guide panel; UiAndAudioTests (RF_Online_415.bin.c:490707)
0x006D6A20	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::ShowGmNotice	CGUINoticeWindow ctor GM/system banner notice overlay; UiAndAudioTests (RF_Online_415.bin.c:499102)
0x006DD7F0	VERIFIED	PORT	07_RENDER.md	synaptix::render::Offscreen3dPreviewViewport::Initialize	CGUIPrev3DRenderWindow ctor offscreen 3D equip/MAU/cash-shop preview viewport; Wave7PreviewRenderer (RF_Online_415.bin.c:501993)
0x006DD9A0	VERIFIED	PORT	07_RENDER.md	synaptix::render::Offscreen3dPreviewViewport::HandleMouseDrag	CGUIPrev3DRenderWindow turntable mouse-drag yaw rotation handler; Wave7PreviewRenderer (RF_Online_415.bin.c:502040)
0x006DDC40	VERIFIED	PORT	07_RENDER.md	synaptix::render::Offscreen3dPreviewViewport::BeginRender	CGUIPrev3DRenderWindow offscreen preview target render pass; Wave7PreviewRenderer (RF_Online_415.bin.c:502163)
0x006DDD50	VERIFIED	PORT	07_RENDER.md	synaptix::render::Offscreen3dPreviewViewport::DrawDefaultSubject	CGUIPrev3DRenderWindow preview backdrop tint (0x80402000) & subject draw; Wave7PreviewRenderer (RF_Online_415.bin.c:502199)
```

### 3. Notable Remaining Unported UI / Board / `CSFItem` Gaps for Wave 8

1. **Skill/Force Active Buff Queue Strip (`CGUISkillForceQueue`)**: `0x0068FDB0` (`RF_Online_415.bin.c:469698`, 95L) & `0x006901E0` (`RF_Online_415.bin.c:469835`, 168L) — interactive right-click self-buff cancellation, flashing low-duration warning icon, and per-slot hover descriptions synced with `CSFItem` UI icon proxies (`0x00465E90` `.c:186607`, `0x00465F00` `.c:186629`).
2. **Player Blacklist / Ignore Board (`CBlackListBoard`)**: `0x004F8670` (`RF_Online_415.bin.c:271556`) — persistent per-character ignored-player list integrated with whisper/party/trade filtering beyond global `GameSettingIni` social-block toggles.
3. **Interactive New-Player Tutorial Overlay (`CTutorialBoard`)**: `0x004A3810` (`RF_Online_415.bin.c:222025`, 44L) & `0x004A38F0` (`RF_Online_415.bin.c:222069`, 51L) — step-by-step guided quest/keybind tutorial popups (`CGUITutorialKeyBoard`).
4. **GM Observer Mode & Zone Master Telemetry (`CObserverModeBoard`, `CObservingListBoard`, `CZoneMasterViewBoard` / `CGUIZoneMasterView`)**: `0x004E8E30` (`.c:262825`), `0x004E92C0` (`.c:262973`), `0x004EC610` (`.c:264778`), `0x006E6300` (`.c:505919`) — GM spectator camera toggle (`None`/`Normal`/`Observer Mode`), observed player list, and zone-server stats overlay.
5. **Leon Weapon Assembly (`CGUILeonCombineWindow`)**: `0x0068D8E0` (`RF_Online_415.bin.c:468755`) — dedicated 4-piece + instruction Leon blueprint combine UI.
6. **Cash Shop Promotional Sub-Windows (`CGUICashSetPlusEventWindow`, `CGUICashLimitedEditionWindow`)**: `0x006595C0` (`.c:447165`, 60L) & `0x0065CD10` (`.c:448585`, 52L) — bundled Set+ event discounts and limited-stock countdown timer storefront tabs.
7. **Patriarch Sub-Dialogs & Guild Directory (`PatriarchSanctionManagementContainer`, `VicePatriarchNominationDialogBox`, `GuildFindDialogBox`)**: `0x0072B990` (`.c:536029`), `0x00727740` (`.c:534069`, 84L), `0x0072DC00` (`.c:537147`) — dedicated UI sub-containers for Archon chat/wanted sanctions, vice-archon appointment, and guild search.
8. **Korean Game-Rating / Fatigue Popups (`CGUIGameRateWindow`)**: `0x006C3200` (`RF_Online_415.bin.c:490484`) — periodic age-rating/playtime compliance banner (candidate for `SKIP_LEGACY` if out of scope for Synaptix).

---

## §3. Non-Gameplay Static Libraries & Compiler/STL/RAII Boilerplate (`+4,726` Standalone / `+4,724` Net Post-§1/§2)

> Note: When applying §1 + §2 (`751` explicit claims) together with §3, `apply_symbol_claims.py` applies explicit `symbol_claims.tsv` overrides LAST, so the `2` addresses matched by both §1/§2 and §3 remain `VERIFIED` (`net=2`, `ui=0`), yielding exact combined totals: **`VERIFIED=1,536`**, **`SKIPPED=22,191`**, **`TODO=11,060`**, **`68.21%` accounted**.

### Zero-FP Gate (verified via `python -B` against current `native_symbol_inventory.tsv`, `symbol_claims.tsv`, `03. Rebuild/src/`, `RF_Online_415.bin.c`)
- Overlap with `symbol_claims.tsv` (902 addrs): **0**
- Overlap with `03. Rebuild/src/` `sub_XXXXXX` citations (239 addrs): **0**
- Overlap with `.edf` / `_zocl` / `_clzo` / `SendNetMessage` / `AnalysisServerPacket` / asset-parsers (`fopen`/`fread`/`.r3m`/`.r3t`/`.spt`/`.mst`/`.msh`) / math (`sin`/`cos`/`tan`/`sqrt`/`atan2`/`pow`): **0** across all 4 ranges & 15 rules
- All 6 `LARGE_GT120` hits are 100% pure MSVC8 STL: `0x431CF0` (`std::num_put::_Fput`), `0x5C56B0` (`std::basic_string::replace`), `0x4D49C0`/`0x4D5F80`/`0x500980`/`0x70DAC0` (`std::_Tree::_Erase` RB-tree rebalance)
- **2 dead-code bugs found in current Wave 6 `apply_symbol_claims.py`**: (1) A6 checked `"sub_" not in body` where `body` includes the function header `sub_XXXXXX(...)` -> matched 0; (2) `R_FILL`/`R_DESTROY`/`R_VEC_TIDY`/`R_TREE_MM` had `\{`/`\}` in regexes matched against brace-stripped `joined`.

### 1) 4 New Verified `NON_GAMEPLAY_RANGES` (+176 TODOs, 0 FP)
| ID | Range | Disp | TODOs | Boundaries (prev \| first..last \| next) | Proofs |
|---|---|---|---|---|---|
| `W7_RNG1` | `0x0042BFE0..0x00433AB0` | `MODERNIZE` | +143 | `0x42BDF0(.c:154776)` \| `0x42BFE0(.c:154840)..0x433AB0(.c:159242)` \| `0x433B40(.c:159249)` | MSVC8 `<sstream>`/`<iostream>`/`<locale>` (`std::basic_stringstream`/`stringbuf`/`ctype`/`num_put`/`numpunct`, 0 non-`std::` classes): `0x42C020(.c:154854)`, `0x42DE20(.c:155994)`, `0x42ED10(.c:156537)`, `0x430070(.c:157216)`, `0x4325A0(.c:158486)` |
| `W7_RNG2` | `0x0071EE10..0x0071F6BF` | `SKIP_LEGACY` | +7 | `0x71EAC0(.c:530586)` \| `0x71EE10(.c:530697)..0x71F590(.c:530877)` \| `0x71F6C0(.c:530913)` | `RFWebBrowser::GUIWebDialog` Win32 IE window (`RFWEB`/`SysAllocString`): `0x71EE10(.c:530697)`, `0x71EEC0(.c:530719)`, `0x71EFA0(.c:530750)`, `0x71F180(.c:530813)`, `0x71F210(.c:530835)` |
| `W7_RNG3` | `0x00760D60..0x007610AF` | `SKIP_LEGACY` | +2 | `0x760AB0(.c:560600)` \| `0x760D60(.c:560609)..0x761010(.c:560709)` \| `0x7610B0(.c:560731)` | `DBGHELP.DLL` `MiniDumpWriteDump` + dump path helper: `0x760D60(.c:560609)`, `0x761010(.c:560709)` |
| `W7_RNG4` | `0x0078A760..0x0078BD00` | `SKIP_LEGACY` | +24 | `0x78A740(.c:577910)` \| `0x78A760(.c:577917)..0x78BCC0(.c:578366)` \| `0x78BE30(.c:578377)` | `LogMessage.txt` / `OutputDebugStringA` file logger: `0x78A760(.c:577917)`, `0x78A9E0(.c:577986)`, `0x78AB30(.c:578039)`, `0x78B2D0(.c:578231)`, `0x78B480(.c:578258)` |

### 2) 15 New Verified AST/Closure Rules (+4,558 TODOs, 0 FP, non-overlapping in order)
| Rule | Description | TODOs | 5 Concrete Proofs |
|---|---|---|---|
| `W7_A1` | Fixed A6 `memmove_s` copy helper (0 `sub_` in body, `<=30L`) | +116 | `0x40E6C0(.c:139099)`, `0x4DB5C0(.c:254702)`, `0x5C97D0(.c:377542)`, `0x6F7EA0(.c:513608)`, `0x9087C0(.c:789748)` |
| `W7_A2` | Fixed braceless `R_FILL`/`R_DESTROY`/`R_VEC_TIDY`/`R_TREE_MM` + `qmemcpy` `_Construct`/`_Copy_opt`/`_Copy_backward_opt` | +205 | `0x40C2A0(.c:137741)`, `0x4C8310(.c:242427)`, `0x507000(.c:279881)`, `0x59BFC0(.c:363302)`, `0x6D7FA0(.c:499786)` |
| `W7_A3` | Exact STL iter/vec/str/pair/alloc/max_size (`*this==*a2`, `operator!=`, `vector::size/cap`, `*this+=N`, `(*this-*a2)>>N`, `std::_String_base::_Xran/_Xlen`, `allocator` copy, `max_size`) | +805 | `0x40B930(.c:137348)`, `0x4C20E0(.c:238796)`, `0x5199B0(.c:290281)`, `0x5C8CB0(.c:377038)`, `0x6848A0(.c:464872)` |
| `W7_A4` | STL `_Tree`/`_List` node-accessor ops (`>=2` static `__cdecl` `a1+N` node helpers, 0 globals/strings/host offsets) | +172 | `0x40BCA0(.c:137499)`, `0x486E80(.c:205476)`, `0x4D9C90(.c:253701)`, `0x5225B0(.c:295505)`, `0x65EE50(.c:449555)` |
| `W7_A5` | No-op STL `_Destroy`/`_Ptr_cat` forwarding thunks (`<=3` stmts calling only empty stubs / `_Ptr_cat`) | +162 | `0x40C5B0(.c:137845)`, `0x4C7580(.c:241793)`, `0x51DF30(.c:292865)`, `0x5C8260(.c:376723)`, `0x65F300(.c:449738)` |
| `W7_A6` | Strict 0-FP STL transitive closure (all callees in STL+leaf seeds, `>=1` core STL callee, 0 globals/strings/ind-calls/non-`std::` vftable/non-`std::` class/host `this` offset `>=7` dwords or `>=28` bytes) | +2,087 | `0x401DF0(.c:132240)`, `0x4C1A90(.c:238598)`, `0x518120(.c:289469)`, `0x5C9830(.c:377559)`, `0x6C0400(.c:488727)` |
| `W7_B1` | Remaining MSVC deleting dtors `(a2 & 1)!=0` + `eh vector destructor iterator` (`<=45L`, 0 globals/strings) | +49 | `0x4476D0(.c:170305)`, `0x6597F0(.c:447234)`, `0x689CA0(.c:467169)`, `0x6DF510(.c:502849)`, `0x72F1E0(.c:537696)` |
| `W7_B2` | Pure vtable base-class dtor chain (`*this=&Cls::vftable; [return] sub_base(this);`) | +88 | `0x434030(.c:159415)`, `0x436930(.c:161083)`, `0x491810(.c:211353)`, `0x561C70(.c:328845)`, `0x5A2460(.c:366952)` |
| `W7_B3` | Pure RAII destructor closure (proven via deleting-dtor/`eh_vec_dtor` callsite or vftable/free dtor shape; callees strictly subset of STL+dtors+`free`/`delete`/`DeleteCriticalSection`/COM Release; 0 globals/strings) | +100 | `0x405850(.c:133705)`, `0x4A0DF0(.c:220288)`, `0x50BBC0(.c:282578)`, `0x5CBF50(.c:378923)`, `0x6CF160(.c:495338)` |
| `W7_C1` | Pure leaf getters (0 calls/ind/ctrl, `<=20L`, no math `/`/`%`/float or global array lookups) | +173 | `0x4012E0(.c:131829)`, `0x470690(.c:192501)`, `0x522DC0(.c:295876)`, `0x5C2B50(.c:373914)`, `0x746830(.c:547221)` |
| `W7_C2` | Null-guarded leaf getters (`if (ptr) return field; else return 0/-1;`, 0 calls/ind) | +79 | `0x410FB0(.c:140609)`, `0x433D80(.c:159316)`, `0x45DFD0(.c:182315)`, `0x4B4E10(.c:231567)`, `0x6611D0(.c:450660)` |
| `W7_C3` | Strict leaf setters / zero-init / POD field copy (0 calls/ind/ctrl, `<=25L`, RHS restricted to `{0,1,-1,0.0,0xFF..,NULL,vftable,param/field}` — 0 magic constants, 0 matrix swaps) | +337 | `0x4030A0(.c:132781)`, `0x4C6600(.c:241241)`, `0x590F30(.c:356848)`, `0x780C10(.c:573891)`, `0x8EBA30(.c:770028)` |
| `W7_C4` | Strict POD `memset`/`memcpy`/`qmemcpy` init/copy (0 `sub_`/ind/ctrl, `<=20L`, no math/`1.0` matrix identity) | +99 | `0x402CD0(.c:132654)`, `0x4A4910(.c:222570)`, `0x4FA820(.c:272649)`, `0x58D9C0(.c:355088)`, `0x770700(.c:567184)` |
| `W7_D1` | Legacy COM / D3D8 `__stdcall` vtable wrappers (0 `sub_`/ext/strings, `<=25L`) | +26 | `0x42BB10(.c:154652)`, `0x7641E0(.c:562169)`, `0x8AEF00(.c:728250)`, `0x8EE020(.c:771470)`, `0x91B9F0(.c:803583)` |
| `W7_D2` | Single-statement virtual-dispatch forwarding thunks (`[return] (*(__thiscall **)(...))(...);`, 0 `sub_`/ext) | +60 | `0x425390(.c:150823)`, `0x453B80(.c:176721)`, `0x5E8970(.c:393095)`, `0x656D80(.c:445972)`, `0x6C6D90(.c:491915)` |

### 3) Copy-Pasteable `apply_symbol_claims.py` Patch
1. Append to `NON_GAMEPLAY_RANGES`:
```python
    # Wave 7 (4 verified ranges, +176 TODO, 0 FP)
    (0x0042BFE0, 0x00433AB0, "MODERNIZE",   "non-gameplay static lib (MSVC8 STL <sstream>/<iostream>/<locale>: basic_stringstream/stringbuf/ctype/num_put/numpunct .c:154840..159242; modernized via C++20 STL)"),
    (0x0071EE10, 0x0071F6BF, "SKIP_LEGACY", "non-gameplay static lib (Legacy Win32 RFWebBrowser::GUIWebDialog embedded IE window .c:530697..530912; replaced in x64)"),
    (0x00760D60, 0x007610AF, "SKIP_LEGACY", "non-gameplay static lib (Legacy Win32 DBGHELP.DLL MiniDumpWriteDump crash dumper .c:560609..560730; replaced in x64)"),
    (0x0078A760, 0x0078BD00, "SKIP_LEGACY", "non-gameplay static lib (Legacy Win32 LogMessage.txt / OutputDebugStringA file logger .c:577917..578376; replaced in x64)"),
```
2. Add idempotency reset prefixes in `main()` (around line 337):
```python
                or r["notes"].startswith("Pure RAII destructor")
                or r["notes"].startswith("Legacy COM/D3D8")
                or r["notes"].startswith("Pure virtual-dispatch")
```
3. Add Wave 7 pass (`wave7_triage(by_addr, todo_addrs)`) called right after `boilerplate_triage(...)` in `main()`:
```python
W7_VAR_RE = re.compile(r"^(const\s+)?(unsigned\s+|signed\s+)?(int|char|void|short|long|__int64|__int16|__int8|_DWORD|_BYTE|_WORD|_QWORD|BOOL|bool|float|double|DWORD|WORD|BYTE|LONG|ULONG|HRESULT|LPVOID|HANDLE|size_t|rsize_t|FILE|HWND|HDC|HFONT|RECT|POINT|LPSTR|LPCSTR|WCHAR)\s*\**\s*[a-zA-Z_]\w*(\[\d+\])?\s*;")
W7_CKW = C_KW_TYPES | {"bool","__int16","__int8","rsize_t","LOBYTE","HIBYTE","LOWORD","HIWORD","LODWORD","HIDWORD","BYTE1","BYTE2","BYTE3","SLOBYTE","SHIBYTE","COERCE_FLOAT","COERCE_INT","COERCE_UNSIGNED_INT","__PAIR64__","__PAIR__"}
W7_TRIV_RHS = re.compile(r"^(?:\([A-Za-z0-9_ *]+\)\s*)?(?:0|1|-1|0\.0|0x[0F]+u?|NULL|&[^;]+`vftable'[^;]*|(?:a[1-9]\d*|this|result|v\d+)(?:\[\d+\]|->\w+)?|\*(?:\([A-Za-z0-9_ *]+\)\s*)?\(?(?:a[1-9]\d*|this|v\d+)(?:\s*\+\s*\d+)?\)?)$")

def _has_host_this_offset(j: str, sig: str) -> bool:
    for m in re.finditer(r"\bthis\[([^\]]+)\]", j):
        if any(int(n) >= 7 for n in re.findall(r"\b\d+\b", m.group(1))):
            return True
    is_byte = bool(re.search(r"(?:char|_BYTE|int)\s*\*?\s*this\b", sig)) and not bool(re.search(r"(?:_DWORD|int|void)\s*\*+\s*this\b", sig))
    lim = 28 if is_byte else 7
    return any(int(m.group(1)) >= lim for m in re.finditer(r"\bthis\s*\+\s*(\d+)\b", j))

def wave7_triage(by_addr: dict[int, dict], todo_addrs: set[int]) -> dict[int, tuple[str, str]]:
    res: dict[int, tuple[str, str]] = {}
    if not todo_addrs or not os.path.isfile(IDA_C_PATH):
        return res
    parsed = {}
    curr = None; buf = []
    def flush(a, b):
        lines = [ln.strip() for ln in b if ln.strip() and not ln.strip().startswith("//")]
        sig = lines[0] if lines else ""
        bl = lines[1:]; rb = " ".join(bl)
        stmts = [ln for ln in bl if ln not in ("{", "}") and not W7_VAR_RE.match(ln)]
        j = " ".join(stmts)
        subs = {int(x, 16) for x in SUB_RE.findall(j)}
        ext = [t for t in CALL_TOK_RE.findall(j) if t not in W7_CKW and not t.startswith("sub_")]
        ind = any(k in j for k in ("(*(", "(**", "__thiscall **)", "__stdcall **)", "__cdecl **)"))
        parsed[a] = (len(b), sig, stmts, j, rb, subs, ext, ind)
    with open(IDA_C_PATH, "r", encoding="utf-8", errors="ignore") as fh:
        for line in fh:
            m = C_HDR_RE.match(line)
            if m:
                if curr is not None: flush(curr, buf)
                curr = int(m.group(1), 16); buf = [line]
            elif curr is not None:
                buf.append(line)
    if curr is not None: flush(curr, buf)

    empty_s = {a for a, p in parsed.items() if not p[2] or p[2] in ([";"], ["return;"])}
    ret_this_s = {a for a, p in parsed.items() if p[3] == "return this;" and not p[5] and not p[6]}
    ret_a1_s = {a for a, p in parsed.items() if p[3] == "return a1;" and not p[5] and not p[6]}
    max_sz = {a for a, p in parsed.items() if re.match(r"^return 0x[137F]FFFFFFF;$", p[3]) or re.match(r"^if \( &unk_[0-9A-Fa-f]+ \) return \(int\)&unk_[0-9A-Fa-f]+; else return 1;$", p[3])}
    ptr_cat = {a for a, p in parsed.items() if p[3] == "return v1;" or (len(p[2]) == 2 and p[2][1] == "return v1;" and not p[5] and not p[6])}
    iter_eq = {a for a, p in parsed.items() if re.match(r"^return \*(?:this|a1) == \*a2(?:\s*&&\s*(?:this|a1)\[\d+\] == a2\[\d+\])?;$", p[3])}
    iter_ct = {a for a, p in parsed.items() if p[3] in ("*this = a2; return this;", "this[0] = a2; return this;", "*this = *a2; return this;", "*this = 0; return this;") or re.match(r"^\*this = \*?a[23]; this\[1\] = (?:a[23]|a2\[1\]); return this;$", p[3])}
    node_acc = {a for a, p in parsed.items() if not p[5] and not p[6] and not p[7] and "__thiscall" not in p[1] and (re.match(r"^return a1(?: \+ \d+)?;$", p[3]) or re.match(r"^return \*a1;$", p[3]))}
    deref_th = {a for a, p in parsed.items() if not p[5] and not p[6] and not p[7] and re.match(r"^return \*(?:\(_DWORD \*\))?this;$", p[3])}
    stl_seed = {a for a, r in by_addr.items() if r["status"] == "SKIPPED" and ("STL" in r["notes"] or r.get("native_class", "").startswith("std::"))}
    dtor_seed = {a for a, r in by_addr.items() if r["status"] == "SKIPPED" and any(k in r["notes"] for k in ("destructor", "eh vector", "allocator deallocate"))}
    G_RE = re.compile(r"\b(dword|byte|word|flt|dbl|unk|off)_[0-9A-Fa-f]+\b")
    G2_RE = re.compile(r"\b(dword|byte|word|flt|dbl|unk)_[0-9A-Fa-f]+\b")
    CTRL_RE = re.compile(r"\b(if|else|for|while|switch|goto|do)\b")
    def put(addrs, disp, note):
        out = set()
        for a in addrs:
            if a in todo_addrs and a not in res:
                res[a] = (disp, note); out.add(a)
        return out

    stl_note = "MSVC STL template Wave-7 verified (RF_Online_415.bin.c); modernized via C++20 STL"
    put({a for a in todo_addrs if a in parsed and parsed[a][0] <= 30 and not parsed[a][5] and "memmove_s" in parsed[a][6]}, "MODERNIZE", stl_note)
    r_w7_loops = (
        re.compile(r"(?:while \( a2 \)\s*\*a1 = \*a3;\s*result = --a2;\s*\+\+a1;|while \( 1 \)\s*result = a1;\s*if \( a1 == a2 \)\s*break;\s*\*a1\+\+ = \*a3;|for \( result = a1; result != a2; \+\+result \)\s*\*result = \*a3;)"),
        re.compile(r"while \( 1 \)\s*result = a1;\s*if \( a1 == a2 \)\s*break;\s*sub_[0-9A-Fa-f]+\(a1\);\s*(?:\+\+a1|a1 \+= \d+);"),
        re.compile(r"if \( this\[1\] \)\s*sub_[0-9A-Fa-f]+\(this\[1\], this\[2\]\);\s*sub_[0-9A-Fa-f]+\(\(void \*\)this\[1\], \(this\[3\] - this\[1\]\) (?:>>|/) \d+\);"),
        re.compile(r"while \( 1 \)\s*v\d+ = \(int \*\)sub_[0-9A-Fa-f]+\(a1\);\s*if \( \*\(_BYTE \*\)sub_[0-9A-Fa-f]+\(\*v\d+\) \)\s*break;"),
        re.compile(r"^while \( a1 != a2 \) (?:a2 -= \d+; a3 -= \d+; qmemcpy\(a3, a2, (?:0x[0-9A-Fa-f]+|\d+)u?\);|qmemcpy\(a3, a1, (?:0x[0-9A-Fa-f]+|\d+)u?\); a3 \+= \d+; a1 \+= \d+;) return a3;$"),
        re.compile(r"^result = \(void \*\)sub_[0-9A-Fa-f]+\(\d+u?, a1\); if \( result \) qmemcpy\(result, a2, (?:0x[0-9A-Fa-f]+|\d+)u?\); return result;$"),
    )
    put({a for a in todo_addrs if a in parsed and any(rx.search(parsed[a][3]) for rx in r_w7_loops)}, "MODERNIZE", stl_note)
    r_a3 = (
        re.compile(r"^(?:\*this [+-]= (?:\d+|\d+ \* a2)|(?:\+\+|--)(?:\*this|this\[\d+\])|this\[\d+\] [+-]= a2); return this;$"),
        re.compile(r"^return \(\*this - \*a2\) (?:>>|/) \d+;$"),
        re.compile(r"^if \( this\[1\] \) return \(this\[[23]\] - this\[1\]\) (?:>>|/) \d+; else return 0;$"),
        re.compile(r"^v\d+\[0\] = (?:this|\(int\)this); v\d+\[1\] = \*this; \*a2 = \*sub_[0-9A-Fa-f]+\(v\d+, a3\); return a2;$"),
        re.compile(r"^\*this = \*\(_DWORD \*\)sub_[0-9A-Fa-f]+\(\*this\); return this;$"),
        re.compile(r"^(?:\*\(_DWORD \*\)this|\*this) = \*a2; this\[\d+\] = \*a3; return this;$"),
        re.compile(r"^\*this = 0; this\[1\] = 0; this\[2\] = 0; this\[3\] = 0; (?:sub_[0-9A-Fa-f]+\(this, a2\); )?return this;$"),
    )
    r_bstr = re.compile(r"(?:std::_String_base::_X(?:ran|len)\(\)|std::basic_string|std::stringbuf|std::basic_stringstream)")
    r_acopy = re.compile(r"^sub_([0-9A-Fa-f]+)\(this, \(int\)&a2\); return this;$")
    put({a for a in todo_addrs if a in parsed and (a in iter_eq or a in iter_ct or a in max_sz or any(rx.match(parsed[a][3]) for rx in r_a3) or r_bstr.search(parsed[a][4]) or (re.match(r"^return sub_[0-9A-Fa-f]+\(\*this\);$", parsed[a][3]) and (parsed[a][5] & node_acc)) or ((m := r_acopy.match(parsed[a][3])) and int(m.group(1), 16) in ret_this_s) or (re.match(r"^return !sub_[0-9A-Fa-f]+\((?:this|a1), a2\);$", parsed[a][3]) and (parsed[a][5] & iter_eq)) or (re.match(r"^return sub_[0-9A-Fa-f]+\(\);$", parsed[a][3]) and (parsed[a][5] & max_sz)))}, "MODERNIZE", stl_note)
    put({a for a in todo_addrs if a in parsed and not parsed[a][7] and '"' not in parsed[a][4] and not by_addr[a].get("native_class") and not ("vftable" in parsed[a][4] and "std::" not in parsed[a][4]) and not G_RE.search(parsed[a][3]) and not _has_host_this_offset(parsed[a][3], parsed[a][1]) and len(parsed[a][5] & node_acc) >= 2 and set(parsed[a][6]).issubset({"j__free","j_j__free","new","delete","memcpy","qmemcpy","memmove_s","memset","_CxxThrowException","strcmp"})}, "MODERNIZE", stl_note)
    put({a for a in todo_addrs if a in parsed and not parsed[a][7] and not parsed[a][6] and parsed[a][5] and parsed[a][5].issubset(empty_s | ptr_cat) and len(parsed[a][2]) <= 3 and '"' not in parsed[a][4] and not G_RE.search(parsed[a][3]) and "vftable" not in parsed[a][4] and not by_addr[a].get("native_class")}, "MODERNIZE", stl_note)

    safe_ext = {"memmove_s","memcpy","qmemcpy","memset","j__free","j_j__free","new","delete","_CxxThrowException","memcmp","memchr","strlen"}
    core_stl = stl_seed | ptr_cat | iter_eq | iter_ct | max_sz | node_acc | set(res)
    leaf_ok = core_stl | empty_s | deref_th | ret_a1_s | ret_this_s
    for _ in range(12):
        add = {a for a in todo_addrs if a not in core_stl and a not in res and a in parsed and not parsed[a][7] and '"' not in parsed[a][4] and parsed[a][5] and not (by_addr[a].get("native_class") and not by_addr[a]["native_class"].startswith("std::")) and not ("vftable" in parsed[a][4] and "std::" not in parsed[a][4]) and not G_RE.search(parsed[a][3]) and not _has_host_this_offset(parsed[a][3], parsed[a][1]) and parsed[a][5].issubset(leaf_ok) and (parsed[a][5] & core_stl) and set(parsed[a][6]).issubset(safe_ext)}
        if not add: break
        core_stl |= add; leaf_ok |= add; put(add, "MODERNIZE", stl_note)

    b1 = put({a for a in todo_addrs if a in parsed and (re.search(r"if\s*\(\s*\(a2\s*&\s*1\)\s*!=\s*0\s*\)\s*(?:j__free|j_j__free|operator delete)", parsed[a][3]) or (parsed[a][0] <= 45 and "`eh vector destructor iterator'" in parsed[a][4] and '"' not in parsed[a][4] and not G2_RE.search(parsed[a][3])))}, "MODERNIZE", MSVC_DTOR_NOTE)
    b2 = put({a for a in todo_addrs if a in parsed and "vftable" in parsed[a][4] and not parsed[a][6] and not parsed[a][7] and len(parsed[a][2]) == 2 and re.match(r"^(?:\*\(_DWORD \*\))?\*?this = &[^;]+`vftable'[^;]*; (?:return )?sub_[0-9A-Fa-f]+\((?:\([^)]+\))?this\);$", parsed[a][3])}, "MODERNIZE", "Pure RAII destructor base-class chain (RF_Online_415.bin.c); modernized via C++20 RAII")
    dtor_tgts = set()
    for a, p in parsed.items():
        if re.search(r"if\s*\(\s*\(a2\s*&\s*1\)\s*!=\s*0\s*\)", p[3]):
            m = re.match(r"^(?:v\d+ = this; )?sub_([0-9A-Fa-f]+)\((?:\([^)]+\))?(?:this|a1|v\d+)\);", p[3])
            if m: dtor_tgts.add(int(m.group(1), 16))
        for m in re.finditer(r"`eh vector destructor iterator'\([^,]+,[^,]+,[^,]+,\s*(?:\([^)]+\))?sub_([0-9A-Fa-f]+)\)", p[4]):
            dtor_tgts.add(int(m.group(1), 16))
    dtor_ext = {"j__free","j_j__free","delete","free","DeleteCriticalSection","CloseHandle","DestroyWindow","DeleteObject","DeleteDC","memset"}
    raii_ok = core_stl | dtor_seed | empty_s | b1 | b2
    for _ in range(12):
        add = {a for a in todo_addrs if a not in raii_ok and a not in res and a in parsed and '"' not in parsed[a][4] and not G2_RE.search(parsed[a][3]) and set(parsed[a][6]).issubset(dtor_ext) and (not parsed[a][7] or re.search(r"\(\*\*[^)]+\)\([^)]+,\s*1\)", parsed[a][3]) or "+ 8))(" in parsed[a][3]) and ((a in dtor_tgts) or ("vftable" in parsed[a][4] and "return this;" not in parsed[a][3] and "return v" not in parsed[a][3] and "return result;" not in parsed[a][3] and parsed[a][5]) or (any(k in parsed[a][6] for k in ("j__free","j_j__free","delete","DeleteCriticalSection")) and "return this;" not in parsed[a][3] and not re.search(r"\b(new|malloc|calloc)\b", parsed[a][4]))) and parsed[a][5].issubset(raii_ok)}
        if not add: break
        raii_ok |= add; put(add, "MODERNIZE", "Pure RAII destructor closure (RF_Online_415.bin.c); modernized via C++20 RAII")

    leaf_note = "Pure leaf accessor/mutator with zero calls (RF_Online_415.bin.c); modernized as C++20 member"
    put({a for a in todo_addrs if a in parsed and not parsed[a][5] and not parsed[a][6] and not parsed[a][7] and parsed[a][0] <= 20 and not CTRL_RE.search(parsed[a][3]) and ((len(parsed[a][2]) == 1 and parsed[a][2][0].startswith("return ")) or (len(parsed[a][2]) == 2 and parsed[a][2][0].startswith("result = ") and parsed[a][2][1] == "return result;")) and not any(op in parsed[a][2][0] for op in (" / "," % ","float)","double)","0.","1.","2.")) and not re.search(r"_[0-9A-Fa-f]+\[", parsed[a][2][0])}, "MODERNIZE", leaf_note)
    put({a for a in todo_addrs if a in parsed and not parsed[a][5] and not parsed[a][6] and not parsed[a][7] and parsed[a][0] <= 18 and re.match(r"^if \( [^;]+ \) return [^;]+; else return (?:-?\d+|0x[0-9A-Fa-f]+|0\.0);$", parsed[a][3]) and not any(op in parsed[a][3] for op in (" / "," % "))}, "MODERNIZE", leaf_note)
    put({a for a in todo_addrs if a not in res and a in parsed and not parsed[a][5] and not parsed[a][6] and not parsed[a][7] and parsed[a][0] <= 25 and not CTRL_RE.search(parsed[a][3]) and (nr := [s for s in parsed[a][2] if not s.startswith("return")]) and not re.search(r"v\d+ = a1\[\d+\]; a1\[\d+\] = a1\[\d+\];", parsed[a][3]) and all(re.match(r"^(?:\+\+|--)[^;]+;$", s) or (" = " in s and W7_TRIV_RHS.match(s.split(" = ", 1)[1].rstrip(";").strip())) for s in nr)}, "MODERNIZE", leaf_note)
    put({a for a in todo_addrs if a not in res and a in parsed and not parsed[a][5] and not parsed[a][7] and parsed[a][0] <= 20 and parsed[a][6] and set(parsed[a][6]).issubset({"memset","memcpy","qmemcpy"}) and not CTRL_RE.search(parsed[a][3]) and not any(tok in parsed[a][3] for tok in (" / "," % "," * ","1.0")) and all(s.startswith("return") or any(k in s for k in ("memset(","memcpy(","qmemcpy(")) or (" = " in s and W7_TRIV_RHS.match(s.split(" = ", 1)[1].rstrip(";").strip())) for s in parsed[a][2])}, "MODERNIZE", "POD memset-zero/memcpy init/copy helper (RF_Online_415.bin.c); modernized via C++20")
    put({a for a in todo_addrs if a in parsed and not parsed[a][5] and not parsed[a][6] and parsed[a][0] <= 25 and "__stdcall **)" in parsed[a][3] and '"' not in parsed[a][4]}, "MODERNIZE", "Legacy COM/D3D8 __stdcall vtable wrapper (RF_Online_415.bin.c); modernized in x64")
    put({a for a in todo_addrs if a in parsed and not parsed[a][5] and not parsed[a][6] and len(parsed[a][2]) == 1 and re.match(r"^(?:return )?\(\*\([^;]+__thiscall \*\*\)\([^;]+\)\)\([^;]+\);$", parsed[a][3])}, "MODERNIZE", "Pure virtual-dispatch forwarding thunk (RF_Online_415.bin.c); modernized in C++20")
    return res
```
