# R-NET-01 — Native transport, login gates and live-test procedure (research notes)

> **Status: RESEARCH NOTES, 2026-11-22 (Track 01, GM-0).** Input for `GM-3`. Nothing here is `VERIFIED`
> until a live connect against the native ZoneServer passes.
> Legend: **[M]** measured in this track (script or file read by the lead) · **[R]** reported by a
> read-only code review of a decompile (re-check the citation before relying on it) · **[H]** hypothesis.
> `.c:N` = `RF_Online_415.bin.c` (32-bit client). `ZS .c:N` = `ZoneServer_Regular_1_0_x64 (Default).exe.c` (x64).
> `L\` = `Client\99. Legacy_Archive\03. Rebuild_legacy\`.

## 1. Wire format (client <-> zone/gate server)

Inner message, built by client `sub_8953C0` (`.c:709575-709609`) **[R]**:

| Offset | Field | Value |
| ---: | :--- | :--- |
| 0-1 | `wSize` | payload length + 4 (total, header included) |
| 2 | `byType` | |
| 3 | `bySubType` | |
| 4.. | payload | packed structs (`#pragma pack(1)`) |

`wMsgID = byType | (bySubType << 8)` (e.g. 257 = `[1,1]`, 354 = `[98,1]`, 614 = `[102,2]`, 870 = `[102,3]`).

Encrypted envelope, the only form used on the client line **[R]** (`.c:709592-709624` send, `.c:711374-711404` receive; server side `ZS .c:208789-208837`):

| Offset | Field | Value |
| ---: | :--- | :--- |
| 0-1 | `wEncSize` | inner size + pad + 3 (total) |
| 2 | `byPad` | `16 - (len % 16)`, or 0 when already aligned |
| 3.. | ciphertext | AES of the **whole inner frame including its 4-byte header** |

- Cipher: **AES-192, CBC, IV = 0**, 12 rounds. Class `VCAES` (`.c:61676`), key expansion `sub_893CE0` (`.c:708435`).
- Tail rule: the last partial block is XORed with the previous ciphertext block and **padded with
  previous-ciphertext bytes** (`sub_893800`, `.c:708262-708274`) — not PKCS#7, not zeros.
- Decrypt input is `frame+3`; plaintext length is `frameSize - byPad` (`.c:711389-711404`).
- Account/Web/Billing server lines are plain (no envelope); not relevant to the client.

### Keys — static tables, same pair on both sides **[M]**

| Direction | Client table (in `RF_Online.bin`) | Server table (`ZS .c`) |
| :--- | :--- | :--- |
| client -> server | encrypt schedule at VA `0x00BB0038` (`unk_BB0038`), rounds `dword_BB0030 = 12` | `ClientDecKey_RDKey[60]` (`:31693`) |
| server -> client | decrypt schedule at VA `0x00BAFF40` (`unk_BAFF40`), rounds `dword_BAFE4C = 12` | `ServerEncKey_RDKey[60]` (`:31630`) |

Measured with `05. Dev_Tracks\01. Devin_2026-11-22\evidence\GM-0\audit\check_live_client_binary.py`
against the live `RFO_AoP_415\Client\RF_Online.bin`:
client ENC words `[0..3]` = `1015115992, 1564720655, 1318513003, 1852446952` = server `ClientDecKey[48..51]`;
client DEC words `[48..51]` = `1015116712, 1564720863, 1251733099, 1852446952` = server `ServerEncKey[0..3]`.
The two directions use **different** keys. The legacy `L\src\crypto\VCAES.cpp` tables are the server pair,
so the legacy client derived the right keys. Keys are **not** per-connection: the client attaches the
schedules at start-up (`.c:320711-320717`), the server installs them in `NetworkInit`
(`ZS .c:208789-208791`); `VCAESParam::CreateEncKey(seed)` exists (`ZS .c:15688`) but is not called there **[R]**.

### Optional layers that are dead in this configuration **[R]**
- "Lingo" per-message encryption table (`nProtectEncrypt.ini`, `sub_5BC6D0`, `.c:320407`): gated by a
  nation-actor slot; the ini file is absent from the install.

## 2. Client connection model **[R]**
- `CNetworkMgr` (global `dword_27BB994`) wraps shared-netlib connection objects (`sub_553C40` send, `.c:321172`).
- Non-blocking socket, `WSAEventSelect(s, ev, FD_READ|FD_WRITE|FD_CLOSE)` (`.c:712409`), receive worker
  threads (`.c:711274-711298`), frames popped by `sub_894B30` inside the pump `sub_897B40` (`.c:711343`).
- Dispatch: `byType <= 100` -> `sub_553FA0` -> inline dispatcher `sub_554000` (`.c:321263`);
  `byType > 100` -> `sub_896FE0` (netlib level). SynaptixGuard's server mods also use types > 100
  (e.g. `[250,16]`), so the new client must tolerate them.
- Idle keepalive: every 2500 ms without traffic the netlib sends a 1-byte message (`sub_8957C0`, `.c:709660`);
  the message id bytes live at `byte_BD41B0` (not yet dumped).
- The binary also contains the **server half** of the netlib (it imports bind/listen/accept); user-indexed
  code paths are server-side and never run in the client.

## 3. What the native ZoneServer expects, in order **[R]**
1. TCP connect to the client line, port **27780** (`ZS .c:208783`). The server sends **nothing** on accept
   (`AcceptClientCheck`, `ZS .c:201957-202012`).
2. Every frame must be inside the AES envelope (`SetCryptUsage(0,1)`, `ZS .c:208837`).
3. "Certify" gate (`ExpulsionSocket`, `ZS .c:202088-202179`): any message other than `[1,1]` on a socket
   that has not passed `[1,1]` is closed with reason 1 (`Certify None`) — unless the anti-cheat module
   consumes it first (type 98; that branch is not in the decompile). Staying silent longer than
   `m_dwKeyCheckTerm` (default 120000 ms, `ZS .c:217778`) closes with reason 2 (`Certify Delay`).
4. `[1,1]` EnterWorldRequest, `wSize` must be 62. Payload `_enter_world_request_zone` (58 bytes):

   | Offset | Size | Field | Source on the client |
   | ---: | ---: | :--- | :--- |
   | 0 | 4 | `dwAccountSerial` | `DefaultSet.tmp` @57 |
   | 4 | 16 | `dwMasterKey[4]` | `DefaultSet.tmp` @61..76, passed through `CalcCodeKey` (`sub_896220`) |
   | 20 | 1 | `bFullMode` | client flag (`dword_27B987C == 0`) |
   | 21 | 4 | `dwProtocolVer` | literal in `sub_55A800` |
   | 25 | 33 | `szClientVerCheckKey` | 32 hex chars + NUL, literal |

   Server checks (`EnterWorldRequest` `ZS .c:197338-197422`, `Enter_Account` `ZS .c:124276-124435`):
   nation/anti-cheat gate `CheckEnterWorldRequest` (body not in decompile); key string length 32 and, only
   if `WorldSystem.ini [VersionCheck] Ver_CheckKey` is set, equality (else result `0xF2` then close);
   wait-enter record with the same serial **and** the same four master-key dwords must exist
   (`ZS .c:124325-124346`), otherwise close; `dwProtocolVer` must equal the build's constant for accounts
   with `m_byUserDgr == 0` (`ZS .c:124353`); no duplicate login; billing state.
   Success: `[1,2] {byResult=0, byUserGrade, bySvrType}` (3 bytes) and the speed-hack check starts.
5. Speed-hack challenge (enabled on the client line, `ZS .c:208784`): server sends `[102,2]
   {dwSrcKey[4]}`; client must answer `[102,3] {CalcCodeKey(dwSrcKey)[4]}` (20-byte frame). Verification
   ladder reported from the server code: wrong key -> close; answers that come faster than about 4500 ms
   after the ask are suspicious (close after repeated violations), 4700 ms or later is accepted, the window
   is 5000 ms; no answer -> close with reason 0. Numbers also in `KNOWN_ISSUES.md` KG-04.
   **[H]** In the client the netlib stores an incoming `[102,2]` (`sub_896FE0`, `.c:710846-710855`) and a
   timer routine sends message 870 = `[102,3]` for stored challenges older than 5000 ms (`sub_896D10`,
   `.c:710644-710689`). Read together, the client's obligation is: answer each `[102,2]` about 5000 ms after
   receiving it. The legacy rebuild had no `[102,x]` handling at all.

### Protocol version — it depends on which server build runs **[M]**
`check_live_zoneserver_variants.py` over `RFO_AoP_415\Server\Zoneserver\RF_Bin\`:

| Server executable | Version constant compared | Note |
| :--- | :--- | :--- |
| `ZoneServer_Regular_1_0_x64 (Default).exe` (2019-05-02, the decompiled one) | 126455 | |
| `ZoneServer_Regular_1_0_x64.exe` (2026-04-03) | 126455 | differs from Default in 12 header bytes only |
| `ZoneServer_Regular_1_0_x64 (4GAMEID).exe` (2026-04-19) | **100644** | same immediate at file offset `0xC7FC0` |

The live **client** binary sends `100644` and `4ec74e3e8d40705eaf389410eb131999` (literals in `sub_55A800`;
`126455` and the key `75a32d4a…` quoted in legacy notes do not occur in it). The version-key check is
disabled in the live `WorldSystem.ini`. `run.bat` in that folder starts `ZoneServerUD_x64.exe`, which does
not exist there — the launch method actually used is unknown. **Open:** which executable the owner runs.
Both values must stay overridable on the command line.

## 4. First message: `[98,1]` or `[1,1]`? **[H]**
- `[98,1]` sender `sub_55A7B0` (`.c:324863`) exists, but no caller was found in the searchable part of the
  decompile. The receive chain exists: `[98,2]` -> send `[98,3]` (402 bytes, `sub_583FC0`, `.c:349140`);
  `[98,4]` -> if value 102 then send `[1,1]` (`sub_584060`, `.c:349156`).
- The nation-specific "HackShieldAction" object's slot +4 calls the `[1,1]` builder `sub_55A800` directly,
  for the PH build (`sub_7D9BE0`) and identically for every other nation (`KNOWN_ISSUES.md` KC-04c,
  `.asm:1743197` / `:1751308`).
- On the server, type 98 goes to `CHackShieldExSystem::RecvClientLine` (`ZS .c:13319`); the server folder
  ships `AntiCpSvr.dll`, `AntiCpXSvr.dll` (replaced 2026-06-01, a `.bak` sits next to it) and
  `HackShield.crc`. Whether that module answers, ignores or kicks on `[98,1]` is not readable.
- Working assumption for the first live test: **send `[1,1]` first** (legacy flag `bDirectEnterWorld`,
  `L\src\network\GateSession.cpp:56-61`). The 2026-08-16 legacy failure happened after sending `[98,1]`.
  If `[1,1]`-first is closed too, the next discriminator is whether the close is immediate (framing) or
  follows a `[1,2]` error result (session/version).

## 5. Packet obfuscation of movement messages **[R]**
- `sub_553F30` (`.c:321230`): per byte `b += a3; b ^= a4`.
- `sub_553EB0` (`.c:321209`): per byte `b += a3 + 23; b ^= a4 + 32`.
- Server decrypts with `DeCrypt_Move(buf, n, byPlusKey+1, wXorKey+k)`: `[4,1]` n=22, k=1
  (`ZS .c:195841`); `[4,2]` n=16, k=2 (`:195912`); `[4,19]` n=16, k=19 (`:195967`).
  Keys arrive in the `[3,4]` base download (bytes 54/55 per `SYMBOL_MAP.md` §6.33).
- The client sends 26 bytes for `[4,1]` (struct is 22; trailing 4 bytes unread by the server).
- `dwSerial` in move messages is a client-side counter that must increase; the server only logs jumps > 100.

## 6. Getting a valid session without the original client (launcher flow) **[R]**
The launcher is Rust/Tauri (`Synaptix Launcher\crates\synaptix-core`, `src-tauri`). It talks to the
LoginServer on **TCP 10001** with plain 4-byte-header frames, one connection for the whole sequence:

| Step | Request | Reply |
| :--- | :--- | :--- |
| crypt key | `05 00 15 0C 00` = `[21,12]` | `[21,13]`: plus key @4 (u8), xor key @5 (u16) |
| login | `[21,3]`, 57 bytes: `encUser[13] encPass[13] plainUser[13] plainPass[13] 00` | `[21,4]`: ret @4 (0 or 6 = ok), account serial @5, billing @10, adult @17 |
| world list | `08 00 15 05 00 00 00 00` = `[21,5]` | `[21,6]`: count @7, entries `[open][len][name NUL][type]` from @8 |
| enter world | `06 00 15 07 <index> 00` = `[21,7]` | `[21,8]` (>= 27 bytes): ret @4, gate ip @5, port @9, `master_keys[4]` @11/15/19/23 |

Credential obfuscation: each of the 13 bytes `(b + (plus+1)) ^ ((xor+3) & 0xFF)`.
The launcher then writes `System\DefaultSet.tmp`, starts `RF_Online.bin start` suspended and injects
`Synaptix\Synaptix.dll`. Shipped endpoints: login `127.0.0.1:10001`, gate override `127.0.0.1:27780`, nation PH.

`DefaultSet.tmp` (93 bytes, read by `sub_7DBAD0`, `.c:617180-617250`; little-endian, per-field XOR):

| Offset | Size | Field | XOR |
| ---: | ---: | :--- | :--- |
| 0 | 4 | gate IP | `0xCB9C4B3A` |
| 4 | 2 | gate port | `0x4FB6` |
| 6 | 51 | account id (no XOR) | — |
| 57 | 4 | account serial | `0x6E65E0AF` |
| 61 | 16 | master key [0..3] | `0xCFCF22E6`, `0x5BBCDE6F`, `0xACDF5EDA`, `0xBCCD1B37` |
| 77 | 2 | world id | `0x4B3A` |
| 79 | 4 | account serial echo ("personal" flag) | `0xC89C183A` |
| 83 | 4 | premium | `0xC89C183A` |
| 87 | 4 | adult | `0xD29C283B` |
| 91 | 2 | nation code (must equal the client's own: 6 = PH) | `0x32D7` |

Token facts: the "wait-enter" record is created on the ZoneServer when the AccountServer forwards the
login, lives about 120 s, and is consumed by the **first** `[1,1]` with matching serial and keys. The
shipped launcher always starts the original client, which would consume it.

**Recommended test path (option b):** a small login tool in our own tree performs the four LoginServer
exchanges above and hands serial + master keys + gate address straight to the new client (and can also
write a `DefaultSet.tmp` inside `Client\`). It needs only the account credentials, supplied by the
operator at run time (never stored in the repository). Nothing under `RFO_AoP_415\` is touched and the
original client never runs.

Ports: LoginServer 10001 · AccountServer 27000 (login line), 29000 (world line to ZoneServer), 28000
(control) · ZoneServer gate 27780 · SynaptixGuard control plane 10005. For a zone login SQL Server,
AccountServer, LoginServer **and** a ZoneServer must be running.

The SynaptixGuard client DLL opens the control plane on 10005 but fails open; it gates nothing about zone
entry. See `R-NET-02`.

## 7. Legacy implementation versus the original client

| Legacy (`L\src`) | Original | Verdict |
| :--- | :--- | :--- |
| `CryptFrame`: 3-byte head + AES body | same layout on send and receive | matches |
| `VCAES`: AES-192-CBC, zero IV, previous-ciphertext tail padding | same | matches |
| Key tables from the ZoneServer binary | same two keys in the live client binary | matches **[M]** |
| Default first message `[98,1]`; `[1,1]`-first only behind a flag | nation hook calls `[1,1]` directly | legacy default likely wrong **[H]** |
| No `[102,x]` handling | server requires `[102,3]` answers | missing |
| `CryptString` (`b += a3; b ^= a4`) | `sub_553F30` identical; `sub_553EB0` uses +23 / +32 | check per call site |
| `[2,10]`, `[2,14]` handlers | — | legacy has an out-of-bounds read; fix when porting |

## 8. Open questions
1. Which ZoneServer executable is live, and how it is started.
2. Does the native server accept `[1,1]` as the first message from a PH client; what does it do with `[98,1]`.
3. Exact `[102,2]` cadence and the client's answer timing (verify live; do not answer instantly).
4. The 1-byte idle keepalive message id (`byte_BD41B0`).
5. Where the server mods change standard packet layouts on this server (see `R-NET-02`, StatUncap).
6. Whether test accounts have a staff grade (which bypasses the version check).
