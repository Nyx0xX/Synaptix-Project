# Verified Client-ZoneServer Wire Protocol (`GM-3`)

> **Verification basis:** Offline loopback replay (`NetOfflineTests`) + live probe (`SynaptixClient.exe --net-probe --probe-uncap`) against `Synaptix-LoginServerSD` (`127.0.0.1:10001`) and `ZoneServer_Regular_1_0_x64` (`127.0.0.1:27780`).

## 1. Framing & Cryptography
- **LoginServer (`TCP 10001`):** Plain 4-byte `MsgHeader` (`u16 size`, `u8 type`, `u8 subType`) + payload (`BuildPlainFrame`).
- **ZoneServer (`TCP 27780`):** 3-byte `AesEnvelopeHeader` (`u16 encSize`, `u8 padBytes`) + AES-192-CBC (IV=0) ciphertext over `[MsgHeader][payload]` (`BuildEncryptedFrame`).
  - Partial last block preserves trailing `ivec` bytes (`p = 0`, `EncryptCbcZeroIv`).
  - Directional native schedules (`VcAes`):
    - Client C2S encrypt: `MakeEncryptSchedule(kNativeClientDecKey)`
    - Client S2C decrypt: `MakeDecryptSchedule(kNativeServerEncKey)`
- **Key Derivation & Obfuscation:**
  - `CalcCodeKey(in[4])`: `v = (in[0] + in[2] - in[1] - in[3]) * 0x12AB34CCu`, `out[i] = in[i] ^ v`.
  - Login credential cipher (`sub_553F30`): `b = uint8_t(b + plus) ^ xor` with `plus = keyInform[0] + 1`, `xor = (keyInform[1] + 3) & 0xFF`.
  - Movement cipher (`sub_553EB0` for `[4,1]`, `[4,2]`, `[4,19]`): `b = uint8_t(b + plusKey + 24) ^ uint8_t((xorKey + subType) + 32)` using `plusKey`/`xorKey` from `[3,4]`.

## 2. LoginServer Handshake (`[21, x]`)
1. Client sends `[21,12]` (`1 B`: `0x00`).
2. Server replies `[21,13]` (`2 B`: `plusKey`, `xorKey`).
3. Client sends `[21,3]` `LauncherLoginAccountRequest` (`53 B`: `encUser[13]`, `encPass[13]`, `plainUser[13]`, `plainPass[13]`, `0x00`; first 26 B encrypted with `sub_553F30`).
4. Server replies `[21,4]` (`ret == 0 || ret == 6` accepted, `u32 accountSerial` at `+1`).
5. Client sends `[21,5]` (`4 B` zeros) -> server replies `[21,6]` world list.
6. Client sends `[21,7]` (`u16 worldIndex`) -> server replies `[21,8]` (`SelectWorldResult`: `gateIp`, `gatePort`, `masterKey[4]`).

## 3. ZoneServer Session, Burst & Timers
1. **Entry (`[1,1]` direct):** Native PH/Korea client sends `[1,1]` `EnterWorldRequestZone` (`58 B`, `accountSerial`, `CalcCodeKey(masterKey)`, `fullMode=1`, `protocolVer=126455`, `clientVerCheckKey`) immediately on connect. (`[98,1..4]` remains supported when `directEnterWorld=false`).
2. **Auth -> Char Select:** `[1,2]` -> `[1,8]` -> `[1,9]` (`RegedCharResultZone`, up to 3 slots) -> `[1,14]` (`slotIndex`) -> `[1,15]` (`worldSerial`).
3. **Field Download Burst (`[3, x]`):** `[1,15]` triggers the 10-packet sequence: `[3,3]`, `[3,5]`, `[3,9]`, `[3,7]`, `[3,11]`, `[3,13]`, `[3,54]`, `[3,46]` (0 B each), `[3,49]` (`1 B:0`), `[3,1]` (`1 B:0`). `[3,4]` (`BaseDownloadResultVanilla`, 274 B) brings session to `FieldReady`; `[3,2]` confirms `NewPosStart`.
4. **Periodic & Anti-Speedhack:** `[101,1]` keepalive (`1 B:0`) every `> 2500 ms`; `[102,2]` speed challenge answered by `[102,3]` (`CalcCodeKey(srcKey)`) after `>= 4850 ms` (default `5000 ms`).

## 4. Verified Gameplay, Map Transition & SynaptixGuard Codecs
- **Movement (`[4,x]`):** `[4,1]` (`26 B` AoP / `22 B` ZoneServer), `[4,2]` (`16 B`), `[4,19]` (`16 B`), `[4,3]` move error (`13 B`), `[4,4/5/9/11/15/16/20/21/22/125]`.
- **Map Transitions (`[8,1..2]`, `[4,26..29]`, `[3,1..2]`):**
  - `[8,1]` `MovePortalRequestClzo` (`7 B`) -> `[8,2]` `MovePortalResultZocl` (`15 B`), `[4,26]` `GotoBasePortalRequestClzo` (`2 B`) -> `[4,27]` (`8 B`), `[4,28]` `GotoAvatorRequestClzo` (`17 B`) -> `[4,29]` (`15 B`).
  - On `retCode == 0`, client clears remote entities from the previous map, updates `mapIndex` and `BspCollision`, and sends `[3,1]` `NewPosStartRequest` (`mapInMode`), answered by `[3,2]` `NewPosStartResult`.
  - **Live 3-Map + 30-Min Soak Verified:** `visitedMaps=[1,2,3]` (`NeutralC -> resources -> NeutralA`, `moveErrors=0`) and `visitedMaps=[3,2,4]` (`NeutralA -> resources -> NeutralBS1`, `elapsedMs=1,806,715`, `keepAlivesSent=710`, `speedResponsesSent=357`, `moveErrors=0`).
- **World Entity Spawns (`[3,x]`):** `[3,16]` Monster (`17 B`), `[3,18]` Animus, `[3,19]` GuardTower, `[3,20/28]` ItemBox (`25 B` / `2 B`), `[3,21/29]` ParkingUnit (`25 B` / `7 B`), `[3,212/210]` Trap (`19 B` / `5 B`), `[3,22/23/24]` Player/Monster destroy, `[3,31]` `OtherShapeAll` (`62 B` normal when `specialPart==0xFF` / `68 B` MAU), `[3,36]` `OtherNewView` (`35 B`).
- **StatUncap (`WireMode::StatUncap`):** Widened 32-bit layouts (`StatUncapProtocol.h`) for `[11,2]` (`16 B`), `[11,3]` (`12 B`), `[11,12]`/`[11,14]`/`[11,133]` (`4 B`), `[5,7]` (`14 B` damage entries).
- **Custom Guard Extensions:** `[85,17]` `ItemLockProtocol`, `[250,16]` `MountSystemProtocol`, `[2,7]` `ChatCheat` (`bot spawn` / `bot clear` verified live), `[2,10/11/105]` bounds-checked chat.
