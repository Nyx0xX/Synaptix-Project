# Synaptix Protocol Specification (Port 10005)

- **Transport:** TCP stream
- **Default Port:** `10005`
- **Wire Magic:** `0x5359` (`'SY'`)
- **Header Alignment:** 1-byte packed, exactly 8 bytes total
- **Direction:** Clean Control Plane channel, independent of game packet structure

---

## 1. Packet Header (`SynPacketHeader`)

```c
#pragma pack(push, 1)
struct SynPacketHeader {
    uint16_t magic;  // 0x5359 (SYN_PACKET_MAGIC)
    uint16_t opcode; // Opcode numeric value
    uint32_t length; // Body payload length in bytes (excluding header)
};
#pragma pack(pop)
```

`static_assert(sizeof(SynPacketHeader) == 8)`

---

## 2. Opcode Registry

| Opcode | Enum Name | Direction | Request Body | Response Body | Description |
|---|---|---|---|---|---|
| `100` | `AuthRequest` | Client -> Server | empty (0 bytes) | — | Initial handshake / login ping |
| `101` | `AuthSuccess` | Server -> Client | — | empty (0 bytes) | Authentication accepted |
| `102` | `AuthFailure` | Server -> Client | — | `char reason[64]` | Authentication rejected |
| `103` | `SessionAuthRequest` | Client -> Server | `char token[64]` | — | Validate session token passed from launcher |
| `104` | `SessionAuthSuccess` | Server -> Client | — | `char accountID[32]`, `int32_t grade` | Session validated |
| `200` | `Heartbeat` | Client -> Server | empty | empty | Watchdog keep-alive ping |
| `300` | `CreditsRequest` | Client -> Server | empty | — | Request credits list |
| `301` | `CreditsReply` | Server -> Client | — | Serialized credit list | Shipped developer credits |
| `400` | `StringsRequest` | Client -> Server | empty | — | Request localized string overrides |
| `401` | `StringsReply` | Server -> Client | — | Serialized string map (`[count:int][id:int, len:short, text:char[]]...`) | Server-driven string tables |
| `500` | `MapCountRequest` | Client -> Server | empty | — | Request server map count |
| `501` | `MapCountReply` | Server -> Client | — | `int32_t mapCount` | Dynamic map limit sync |
| `600` | `AnimusRankRequest` | Client -> Server | empty | — | Request animus rank table |
| `601` | `AnimusRankReply` | Server -> Client | — | Serialized animus rank data | Animus level requirements |
| `700` | `ClientConfigRequest` | Client -> Server | empty | — | Request active client mod toggles |
| `701` | `ClientConfigReply` | Server -> Client | — | `int32_t count`, array of `{ char name[32], uint8_t enabled }` | Dynamic mod activation from `ModConfig.lua` |
| `800` | `HideLootNameRequest` | Client -> Server | empty | — | Request loot name replacement text |
| `801` | `HideLootNameReply` | Server -> Client | — | `char replacement[null-terminated]` | Loot item obfuscation string |
| `900` | `DiscordRpcRequest` | Client -> Server | empty | — | Request Discord application ID |
| `901` | `DiscordRpcReply` | Server -> Client | — | `char discordAppId[null-terminated]` | Discord Rich Presence configuration |

---

## 3. Convention

- Every request `<Topic>Request` uses an even opcode.
- Every response `<Topic>Reply` uses `Request + 1`.
- Wire contract is frozen and backwards-compatible.

---

## 4. In-Band Game Protocol Additions (RF Online Channel)

In addition to the Out-of-Band Control Plane (port 10005), Synaptix registers custom in-band opcodes handled via `CNetworkEX::ClientLineAnalysis` (RVA `0x16EE90`):

| Type Header | Struct Name | Direction | Wire Size | Description |
|---|---|---|---|---|
| `[17, 110]` | `_effect_cancel_request_zocl` | Client -> ZoneServer | 12 bytes | Right-click buff cancel request (`byContType`, `wEffectCode`, `dwRawCode`) |

