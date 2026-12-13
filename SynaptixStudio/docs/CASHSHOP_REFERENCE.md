# Synaptix CashShop Technical Reference

Direct reference for configuring the **RF Online AoP 4.15** Cash Shop across `ZoneServer` and `Client`.
Every offset, flag bit, and behavioral rule below is verified against live `CashShop.dat`, `CashShop_str.dat`, `itemcash.edf`, `NDItemCash.edf`, and `RF_Online_415.bin.c`.

---

## 1. Required Files & Parity Rules

All four files below are **index-coupled (`0..999`)**. Row `N` on the server must describe the exact same item at row `N` on the client:

| Side | File | Record Size | Key Fields |
|---|---|---:|---|
| Server | `Script\CashShop.dat` | 240 B | `Code`, `CashCode`, `CsPrice`, `IsView`, `ItemPart`, `Discount`, `Event1..8` |
| Server | `Script\CashShop_str.dat` | 104 B | `Value1..9` regional prices (`kor, bra, chn, gbn, ina, jpn, phi, rus, tpe`) |
| Client | `DataTable\itemcash.edf` | 64 B | `CodeKey`, `ItemKind`, `CashCode` (`clcode`), `IsView`, `ItemPartBits`, `Discount`, `Event1..8` |
| Client | `DataTable\<locale>\NDItemCash.edf` | 4 B | `uint32` display price (`en-ph`, `ru-ru`) — must match `CsPrice` |

**Critical rule:** The target item (`CashCode`) must have `m_bIsCash == 1` in both `Item.edf` and the corresponding server `<Type>Item.dat`. Otherwise, the client skips the entry (`-- Not CashItem --`).

---

## 2. `ItemPart` Flags (`ne/be/hi/gm/li`) & `ItemPartBits`

- **Server (`CashShop.dat`):** 5 slash-separated tokens `seg0/seg1/seg2/seg3/seg4`. Use `0` to disable a slot.
- **Client (`itemcash.edf`):** 5-bit bitmask stored in `ItemPartBits`.

| Segment | Active Token | Inactive | Client Bit | Decimal | Hex | UI Badge / Filter Behavior |
|---|---|---|---|---:|---|---|
| `seg0` | `ne` | `0` | Bit 4 (`1 << 4`) | `16` | `0x10` | **New** — Shown with `NEW` badge & New filter |
| `seg1` | `be` | `0` | Bit 3 (`1 << 3`) | `8` | `0x08` | **Best** — Shown with `BEST` badge |
| `seg2` | `hi` | `0` | Bit 2 (`1 << 2`) | `4` | `0x04` | **Hit** — Shown with `HIT` badge |
| `seg3` | `gm` | `0` | Bit 1 (`1 << 1`) | `2` | `0x02` | **GM Pick** — Shown with `GM` badge |
| `seg4` | `li` | `0` | Bit 0 (`1 << 0`) | `1` | `0x01` | **Limited** — Shown with `LIMITED` badge |

Formula: `ItemPartBits = (ne ? 0x10 : 0) | (be ? 0x08 : 0) | (hi ? 0x04 : 0) | (gm ? 0x02 : 0) | (li ? 0x01 : 0)`

### Observed Combinations in Live AoP 4.15

| Server `ItemPart` | Client `ItemPartBits` | Hex | Binary | Meaning |
|---|---:|---|---|---|
| `0/0/0/0/0` | 0 | `0x00` | `00000` | Normal (no badge) |
| `ne/0/0/0/0` | 16 | `0x10` | `10000` | New |
| `0/0/hi/0/0` | 4 | `0x04` | `00100` | Hit |
| `ne/0/hi/0/0` | 20 | `0x14` | `10100` | New + Hit |
| `0/0/hi/gm/0` | 6 | `0x06` | `00110` | Hit + GM |
| `0/be/hi/0/0` | 12 | `0x0C` | `01100` | Best + Hit |
| `0/be/hi/0/li` | 13 | `0x0D` | `01101` | Best + Hit + Limited |
| `0/be/hi/gm/0` | 14 | `0x0E` | `01110` | Best + Hit + GM |
| `ne/0/0/0/li` | 17 | `0x11` | `10001` | New + Limited |
| `ne/0/0/gm/0` | 18 | `0x12` | `10010` | New + GM |

---

## 3. Slots, `IsView`, `Discount`, & `Event1..8`

- **`Index 0..8` (`cash001..cash009`):** Reserved for the **3 top featured banner slots** (`sub_4A56A0`: `Src[4] < 9`).
- **`Index >= 9` (`cash010..cash1000`):** Standard Cash Shop catalog, sorted into category tabs by `ItemKind` (e.g. `22 = iq` TownItem).
- **Available placeholders in live AoP 4.15:** `554..999` (`iyhaa02`, `CsPrice=999999`, `IsView=0`).
- **`IsView`:** `0` = hidden in client UI; `1` = visible (if `m_bIsCash == 1`).
- **`Discount`:** `-1` = no discount (live default).
- **`Event1` (`m_nCsEvent[0]`):** `1`, `2`, or `3` places the item in the Set Plus Event slot `1..3`; `0` = disabled.
- **`Event2` (`m_nCsEvent[1]`):** `1` adds the item to the **Event category tab (16)**; `0` = disabled.
- **`Event3..Event8`:** Always `0` in live AoP 4.15.
