# Jet Ski (Mount) — Combination & Acquisition Guide

> **Sumber Data:**
> 1. Live Server Tables: [`RFO_AoP_415/Server/Zoneserver/RF_Bin/script`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/script) (`CombineTable2.dat`, `BoxItemOut.dat`, `LinkedStuff.dat`, `*_str.dat`)
> 2. Referensi `455.db`: [`gamedata_rf455.db`](file:///D:/Coding%20Zone/Synaptix_Project/Materials/rf455-v0.6.0/rf455-v0.6.0/db/gamedata_rf455.db)
> 3. Referensi Eksternal: [RF Online Wiki — Jet Ski Combination](https://wiki.rfdatabase.net/combination/jetski) (diakses 9 Desember 2026)

---

## 1. Status di Server Kita & `gamedata_rf455.db`

| Komponen | Server AoP 4.15 | `gamedata_rf455.db` | Keterangan |
|---|---|---|---|
| **Parts, Tickets & Vouchers** | **Ada (`10/10`)** | **Ada (`10/10`)** | `iyjun08`–`iyjun13`, `iytpe48`, `iytpe49`, `iyfev02`, `iyfev03` |
| **Boxes (`BoxItemOut.dat`)** | **Ada (`5/5`)** | **Ada (`5/5`)** | `bxevj01` (Cash), `bxevj07`, `bxevj13`, `bxevj16`, `bxevj19` |
| **Resep `CombineTable2.dat`** | **Ada (`12` kode)** | **Ada (`58` baris ref)** | Seluruh resep tukar parts, breakdown, recycle, upgrade, & top grade sudah ada |
| **Mount Items (`iveva/b/c*`)** | **BELUM ADA (Gap)** | *Vehicle/Mount* | Kode Mount `iveva03..15`, `ivevb03..15`, `ivevc03..15` belum ada di script AoP 4.15, dan grup `LLabc10` di `LinkedStuff.dat` masih bernilai `['-1', ...]` |
| **Cash Shop / Drop (`StoreList`/`Looting`)** | **0** | **0** | Di official berasal dari **Cash Shop** (`bxevj01`) & event terbatas |

> **Lokasi Combine:** **Hero NPC (HQ) → Menu Combination** (`0` biaya Race Currency).

---

## 2. Jalur 2022: `Parts of The Jet Ski` (`iyjun08`) & Option Change

### Sumber Bahan
- **`Summer Rain Package [Cash]` (`bxevj01`):** Dibeli dari Cash Shop. Berisi `1× Parts of The Jet Ski` (`iyjun08`) + `1× Summer Rain Box` (`bxevj07`).

### A. Tukar `Parts of The Jet Ski` (`iyjun08`) (**100% Sukses**)
| Jumlah `iyjun08` | Hasil |
|---|---|
| **8×** | `1× Jet Ski Option Change Ticket [Low]` (`iyjun10`) *(24× → 3, 40× → 5, 80× → 10)* |
| **20×** | `1× Jet Ski (30 Days)` (`Attack +3%`, Speed `11.00`) |
| **70×** | `1× Jet Ski Option Change Ticket [Intermediate]` (`iyjun11`) *(210× → 3, 350× → 5, 700× → 10)* |
| **200×** | `1× Common Jet Ski (Permanent, Random Option)` (`iveva04` / `b04` / `c04`) |

### B. Recycle & Upgrade / Option Change (2022)
| Bahan 1 | Bahan 2 | Hasil & Success Rate |
|---|---|---|
| `1× Common Jet Ski` | `—` | `70× Parts of The Jet Ski` (`iyjun08`) (**100%**) |
| `1× Middle Jet Ski` | `—` | `100× Parts of The Jet Ski` (`iyjun08`) (**100%**) |
| `1× High Class Jet Ski` | `—` | `1× Torn Jet Ski Advanced Option Change Ticket` (`iyjun13`) (**100%**) |
| `2× Torn Advanced Ticket` (`iyjun13`) | `—` | `1× Jet Ski Option Change Ticket [Advanced]` (`iyjun12`) (**100%**) |
| `1× Common Jet Ski` | `1× Option Change [Low]` (`iyjun10`) | **90%** `Common (Random)` / **10%** naik ke `Middle Class (Random)` |
| `1× Middle Class Jet Ski` | `1× Option Change [Mid]` (`iyjun11`) | **95%** `Middle (Random)` / **5%** naik ke `High Class (Random)` |

---

## 3. Jalur 2024–2025: Summer Festival & `Jet Ski [Top Grade / Supreme]`

### A. `Summer Jet Ski Lucky Chest` (`bxevj01` Cash Shop)
- **`bxevj13` (`Jet Ski Lower Box`)** — **80.5%** *(berisi random 25% `[ATK] / [DEF] / [HP] / [CRI]` Common)*
- **`bxevj16` (`Jet Ski Intermediate Box`)** — **15%** *(berisi random 25% `[ATK] / [DEF] / [HP] / [CRI]` Middle)*
- **`bxevj19` (`Jet Ski Advanced Box`)** — **4%** *(berisi random 25% `[ATK] / [DEF] / [HP] / [CRI]` High)*
- **`iytpe49` (`Jet Ski [High] Select Ticket`)** — **0.5%** *(pilih bebas 1 High Class option)*

### B. Upgrade Box, Breakdown, & `Top Grade / Supreme`
1. **Upgrade Box *(jika gagal, seluruh bahan hilang!)*:**
   - `4× Jet Ski Lower Box` (`bxevj13`) → **50%** → `Jetski Intermediate Option` (`iyfev02`) *(pilih 1 Middle Class)*
   - `4× Jet Ski Intermediate Box` (`bxevj16`) → **30%** → `Jet Ski Advanced Option` (`iyfev03`) *(pilih 1 High Class)*
   - `1× Jet Ski Advanced Option` (`iyfev03`) → **100%** → pilih 1 `High Class Jet Ski` (`ATK / DEF / HP / CRI`)
2. **Breakdown ke `Jet Ski Parts [Summer Festival]` (`iytpe48`, **100% Sukses**):**
   - `1× Common/Lower` → **`5× iytpe48`** | `1× Middle` → **`15× iytpe48`** | `1× High` → **`30× iytpe48`**
3. **Recycle `iytpe48` (**100% Sukses**):**
   - `10× iytpe48` → **`1× Summer Jet Ski Lucky Chest` (`bxevj01`)**
   - `250× iytpe48` → **`1× High Class Jet Ski (Random option)`**
4. **Craft `Jet Ski [Top Grade / Supreme]` (`iveva15` / `ivevb15` / `ivevc15`, **100% Sukses**):**
   - Bahan: `1× High Class [ATK]` + `1× High Class [DEF]` + `1× High Class [HP]` + `1× High Class [CRI]`
   - Hasil: **`1× Jet Ski [Top Grade / Supreme]`** *(Lv Req 1, Tradable, Speed `12.50`)*

---

## 4. Tabel Stats Mount Jet Ski per Tier
| Tier | Kode Ikon (A / B / C) | Efek Tambahan (Max / Gabungan) | Speed |
|---|---|---|---|
| **Rental (30 Hari)** | `iveva03` / `ivevb03` / `ivevc03` | `Attack +3%` | `11.00` |
| **Common Class** | `iveva04` / `ivevb04` / `ivevc04` | `ATK +3%`, `DEF +5%`, `HP/FP +2%`, `Crit +3%` *(atau 1 stat khusus di box 2024+)* | `12.00` |
| **Middle Class** | `iveva08` / `ivevb08` / `ivevc08` | `ATK +5%`, `DEF +7%`, `HP/FP +4%`, `Crit +7%` | `12.50` |
| **High Class** | `iveva12` / `ivevb12` / `ivevc12` | `ATK +10%`, `DEF +15%`, `HP/FP +7%`, `Crit +15%` | `12.50` |
| **Supreme / Top Grade** | `iveva15` / `ivevb15` / `ivevc15` | **`ATK +20%`, `DEF +30%`, `HP/FP +20%`, `Crit +20%`** | `12.50` |
