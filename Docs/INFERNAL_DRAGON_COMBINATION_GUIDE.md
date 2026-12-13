# Infernal Dragon / Dragonborn (`[Rare M]` Lv 75) — Combination & Acquisition Guide

> **Sumber Data:**
> 1. Live Server Tables: [`RFO_AoP_415/Server/Zoneserver/RF_Bin/Script`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/Script) (`CombineTable2.dat`, `BoxItemOut.dat`, `LinkedStuff.dat`, `ItemLooting.dat`, `*_str.dat`)
> 2. Referensi Eksternal: [RF Online Wiki — Dragonborn [Rare M]](https://wiki.rfdatabase.net/combination/dragonborn) (diakses 8 Desember 2026)

---

## 1. Ringkasan & Status di Server Kita Saat Ini

Set **Infernal Dragon / Dragonborn (`[Rare M]`, Lv 75)** adalah tier gear `[Rare M]` yang mencakup Weapon, Shield, Armor Set, Booster (Cloak), dan Accessories (Ring & Amulet). Semua kombinasi dilakukan di **Hero NPC (HQ) → Menu Combination**.

### Cross-Reference Status Server AoP 4.15
| Komponen | Status di Server Kita | Detail |
|---|---|---|
| **Definisi Item (`[Rare M]` Lv 75)** | **Ada (65 item)** | Weapon (`iw*m75`), Armor (`iu/il/ig/is/ih*m75`), Shield (`idaam75`, `idbcm75`), Booster (`ik*m001`), Ring (`iieam01..02`), Amulet (`iaeam01..02`) |
| **Material & Ticket (`BootyItem` / `BoxItem`)** | **Ada** | `iydga01..03` (Dragon's Holy Water), `iydga20..34` (Booster Parts), `bxdgb74..76` (Dragonborn & Booster Boxes), `iyeam04..05` (Exchange Tickets), `iydgc44..46` (Slot Extender `[MLv]`), `iydgd01..03` (Absolute Zero Holy Water) |
| **Resep Combine (`CombineTable2.dat`)** | **Ada** | Mencakup resep `iydga01..03`, `iydga20`, `iyeam04..05`, upgrade `+1`–`+7` (`LLabd37` / `LLabd38`), Slot Extender (`iydgc44..46`), dan `iydgd01..03` |
| **Isi Box (`BoxItemOut.dat`)** | **Ada** | `bxdgb74`, `bxdgb75`, `bxdgb76` sudah terdaftar di `BoxItemOut.dat` |
| **Drop PitBoss (`ItemLooting.dat`)** | **Ada (`1A901` / `1AA01`)** | PitBoss **Infernal Dragon** (`1A901` spawn di `Cauldron_TowerA/B/C`, `1AA01` varian) kini drop **`iydga01`** (`10×` 100% + `5×` 50%), **`bxdgb74`/`bxdgb75`** (30%), serta Gem/Rune PitBoss (20%) |

---

## 2. Bahan Utama: Dragon’s Holy Water & Success Rate

### Sumber Bahan
1. **Dragon’s Holy Water [Normal] (`iydga01`)**
   - Sumber resmi (Wiki): Drop dari PitBoss **Hora Infernal Dragon** (spawn 3× sehari; juga drop kupon weapon/shield/armor `[Rare M]` +0/+2).
   - *Implementasi server kita ([`ItemLooting.dat`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/script/ItemLooting.dat)):* Terpasang pada PitBoss **`1A901`** (spawn di **Dragon Tower**: `Cauldron_TowerA`, `Cauldron_TowerB`, `Cauldron_TowerC`) dan **`1AA01`**:
     - `100%` → **`10× iydga01`** (*Dragon's Holy Water [Normal]*)
     - `50%` → **`+5× iydga01`** (*Dragon's Holy Water [Normal]*)
     - `30%` → **`1× bxdgb74` / `bxdgb75`** (*`+0` / `+2` Dragonborn Armor & Booster Box*)
     - `20%` → **`2×` PitBoss Gems / Runes** (`iychm03/04/06/07`, `iygen01/02/04`)
2. **Shining Dragon’s Holy Water [Advanced] (`iydga02`)**
   - Sumber resmi (Wiki): **Cash Shop** *(seasonal/event)*.
3. **Brilliant Dragon’s Holy Water [Superior] (`iydga03`)**
   - Sumber resmi (Wiki): **Cash Shop** *(seasonal/event)*.

### Tabel Success Rate (Hero NPC Combination)
| Tipe Dragon’s Holy Water | 75 `[Rare D]` +4/+5/+6 Weapon | 75 `[Rare D]` +4/+5/+6 Armor | Accessories |
|---|---|---|---|
| **Normal (`iydga01`)** | ~1% *(CCR unpublished)* | ~1% *(CCR unpublished)* | — |
| **Shining [Advanced] (`iydga02`)** | **2.5%** | **2.5%** | **5%** |
| **Brilliant [Superior] (`iydga03`)** | **6.25%** | **6.25%** | **12.5%** |

*(Tidak ada biaya currency khusus yang tercatat pada panduan Wiki; hanya membutuhkan item input + jumlah Holy Water sesuai tabel di bawah.)*

---

## 3. Resep Combination: Weapon & Shield (`[Rare M]`)

### Syarat Bahan Dasar
- **Lv. 75 `[Rare D]` Weapon (Baalzebub):** Crafting via *Weapon and Shield Tool Kit*, lalu upgrade ke **+4 / +5 / +6 Ignorance Talic**.
- **Lv. 75 `[Rare D]` Shield (Baalzebub, mis. `idbca75`):** Crafting via *Weapon and Shield Tool Kit*, lalu upgrade ke **+4 / +5 / +6 Favor Talic**.

### Resep Hero NPC
| Bahan Input (`[Rare D]` Lv 75) | Dragon’s Holy Water | Hasil (`[Rare M]` Lv 75) |
|---|---|---|
| **+4** Baalzebub Weapon `[Rare D]` | **65×** | **+0** Infernal Dragon Weapon `[Rare M]` (`iw*m75`) |
| **+5** Baalzebub Weapon `[Rare D]` | **95×** | **+2** Infernal Dragon Weapon `[Rare M]` (`iw*m75`) |
| **+6** Baalzebub Weapon `[Rare D]` | **160×** | **+4** Infernal Dragon Weapon `[Rare M]` (`iw*m75`) |
| **+4** Baalzebub Shield `[Rare D]` | **30×** | **+0** Infernal Dragon Shield `[Rare M]` (`idaam75` / `idbcm75`) |
| **+5** Baalzebub Shield `[Rare D]` | **45×** | **+2** Infernal Dragon Shield `[Rare M]` (`idaam75` / `idbcm75`) |
| **+6** Baalzebub Shield `[Rare D]` | **75×** | **+4** Infernal Dragon Shield `[Rare M]` (`idaam75` / `idbcm75`) |

---

## 4. Resep Combination: Armor Set (`[Rare M]`) & Box Booster Parts

### Syarat Bahan Dasar
- **Lv. 75 `[Rare D]` Armor (Baalzebub, mis. `isbfd75`, `iucwd75`):** Crafting via *Armor Tool Kit*, lalu upgrade ke **+4 / +5 / +6 Favor Talic**.
- Semua kombinasi armor menghasilkan **Dragonborn & Booster Parts Box** (`bxdgb74` untuk +0, `bxdgb75` untuk +2 Favor, `bxdgb76` untuk +4 Favor). Saat dibuka, box memberikan **part armor yang sama** + **1 Booster Part**.

### Resep per Part Armor
| Part | Input +4 → Hasil (`bxdgb74` +0 + Part) | Input +5 → Hasil (`bxdgb75` +2 Favor + Part) | Input +6 → Hasil (`bxdgb76` +4 Favor + Part) | Booster Part yang Didapat |
|---|---|---|---|---|
| **Helmet** | +4 Rare D + **15×** Holy Water | +5 Rare D + **20×** Holy Water | +6 Rare D + **35×** Holy Water | **Booster Part I** (`iydga20` / `25` / `30`) |
| **Upper** | +4 Rare D + **15×** Holy Water | +5 Rare D + **20×** Holy Water | +6 Rare D + **35×** Holy Water | **Booster Part II** (`iydga21` / `26` / `31`) |
| **Lower** | +4 Rare D + **15×** Holy Water | +5 Rare D + **20×** Holy Water | +6 Rare D + **35×** Holy Water | **Booster Part III** (`iydga22` / `27` / `32`) |
| **Gloves** | +4 Rare D + **10×** Holy Water | +5 Rare D + **15×** Holy Water | +6 Rare D + **25×** Holy Water | **Booster Part IV** (`iydga23` / `28` / `33`) |
| **Shoes** | +4 Rare D + **10×** Holy Water | +5 Rare D + **15×** Holy Water | +6 Rare D + **25×** Holy Water | **Booster Part V** (`iydga24` / `29` / `34`) |

---

## 5. Resep Combination: Dragonborn Booster (`[Rare M]` Cloak)

Combine di **Hero NPC → Combination** menggunakan 5 part hasil pembukaan box armor:
- `1× [Rare M] Dragonborn Booster Part I` (`iydga20`)
- `1× [Rare M] Dragonborn Booster Part II` (`iydga21`)
- `1× [Rare M] Dragonborn Booster Part III` (`iydga22`)
- `1× [Rare M] Dragonborn Booster Part IV` (`iydga23`)
- `1× [Rare M] Dragonborn Booster Part V` (`iydga24`)

### Hasil per Ras & Efek Spesial
- **Accretia Empire:** Infernal Dragonborn Daedalus Booster `[Rare M]` (`ikam001`)
- **Bellato Union:** Infernal Dragonborn Palmas Booster `[Rare M]` (`ikbm001`)
- **Cora Alliance:** Infernal Dragonborn Nightwalker Booster `[Rare M]` (`ikcm001`)
- **Efek Booster:**
  - `+35%` Increase of All Attack
  - `+1.10` Moving Speed
  - `39%` Decrease of Receiving Critical Attack
  - `+31%` Max HP / FP

---

## 6. Resep Combination: Accessories (Ring & Amulet `[Rare M]`)

Proses terdiri dari 2 tahap di **Hero NPC → Combination**:

### Tahap 1 — Combine ke Exchange Ticket
| Bahan Accessory | Dragon’s Holy Water | Hasil Ticket |
|---|---|---|
| **Burning Passion** (`iispr03`) | **50×** | `Infernal Dragonborn Ring [Rare M] Exchange Ticket` (`iyeam05`) |
| **Immortal Passion** (`iispr05`) | **50×** | `Infernal Dragonborn Ring [Rare M] Exchange Ticket` (`iyeam05`) |
| **Creepy Dagan’s Ring** | **150×** | `Infernal Dragonborn Ring [Rare M] Exchange Ticket` (`iyeam05`) |
| **Creepy Dagnu’s Ring** | **150×** | `Infernal Dragonborn Ring [Rare M] Exchange Ticket` (`iyeam05`) |
| **Burning Will** (`iaspr03`) | **50×** | `Infernal Dragonborn Amulet [Rare M] Exchange Ticket` (`iyeam04`) |
| **Immortal Will** (`iaspr05`) | **50×** | `Infernal Dragonborn Amulet [Rare M] Exchange Ticket` (`iyeam04`) |
| **Creepy Blackblood Brother’s Collar** | **100×** | `Infernal Dragonborn Amulet [Rare M] Exchange Ticket` (`iyeam04`) |
| **Creepy Dagon’s Collar** | **150×** | `Infernal Dragonborn Amulet [Rare M] Exchange Ticket` (`iyeam04`) |

### Tahap 2 — Tukar Exchange Ticket di Hero NPC
- **`iyeam05` (Ring Ticket)** → pilih **Offensive Ring** (`iieam01`) atau **Defensive Ring** (`iieam02`).
- **`iyeam04` (Amulet Ticket)** → pilih **Offensive Amulet** (`iaeam01`) atau **Defensive Amulet** (`iaeam02`).

---

## 7. Resep Lanjutan di `CombineTable2.dat` Server Kita (Slot, Upgrade & Grade)

Setelah memiliki item Infernal Dragon `[Rare M]`, server kita sudah menyediakan resep lanjutan di [`CombineTable2.dat`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/Script/CombineTable2.dat):
1. **Tambah Slot (`Slot Extender [MLv]`):**
   - Weapon (`11` item): `+ iydgc44` (*Weapon Slot Extender [MLv]*)
   - Armor (`45` item): `+ iydgc46` (*Armor Slot Extender [MLv]*)
   - Shield (`2` item): `+ iydgc45` (*Shield [M]*)
2. **Upgrade `+1` s/d `+7` (via `LinkedStuff.dat`):**
   - Weapon (`LLabd37`, baris `39411`–`39417`): `+ iwevd02` (`×2`) + `irtal01` (*Keen Talic*)
   - Armor & Shield (`LLabd38`, baris `39418`–`39424`): `+ ihaev02` (`×2`) + `irtal06` (*Favor Talic*)
3. **Absolute Zero Holy Water (`iydgd01`–`iydgd03`):**
   - Tersedia kombinasi dengan *Absolute Zero Holy Water* `[Normal]` (`iydgd01`), `[High]` (`iydgd02`), dan `[Supreme]` (`iydgd03`) pada 62 item equipment Infernal Dragon.

---

## 8. Daftar Kode Item Lengkap di Server (65 Item)
- **Weapon (`11` item, `LLabd37`):** `iwknm75` (Beam Saber), `iwswm75` (Beam Sword), `iwaxm75` (Axe), `iwmam75` (Light Mace), `iwstm75` (Staff), `iwspm75` (Lance), `iwbom75` (Bow), `iwfim75` (Gatling), `iwlum75` (Fire), `iwgem75` (Grenade Launcher), `iwdam75` (Throwing)
- **Armor (`45` item, `LLabd38`):** `iub*m75`, `iuc*m75`, `iua*m75` (Upper), `il*m75` (Lower), `ig*m75` (Gauntlet), `is*m75` (Shoe), `ih*m75` (Helmet)
- **Shield (`2` item, `LLabd38`):** `idaam75` (Accretia), `idbcm75` (Bellato/Cora)
- **Booster (`3` item):** `ikam001` (Accretia), `ikbm001` (Bellato), `ikcm001` (Cora)
- **Ring & Amulet (`4` item):** `iieam01`, `iieam02` (Ring), `iaeam01`, `iaeam02` (Amulet)
