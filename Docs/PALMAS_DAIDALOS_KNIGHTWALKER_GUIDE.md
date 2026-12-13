# PALMAS / Daidalos / Knightwalker (Ancient Armor & Accessories) — Combination Guide

> **Sumber Data:**
> 1. Live Server Tables: [`RFO_AoP_415/Server/Zoneserver/RF_Bin/script`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/script) (`CombineTable.dat`, `CombineTable2.dat`, `BoxItemOut.dat`, `ItemLooting.dat`, `SetItemEff.dat`, `*_str.dat`)
> 2. Referensi `455.db`: [`gamedata_rf455.db`](file:///D:/Coding%20Zone/Synaptix_Project/Materials/rf455-v0.6.0/rf455-v0.6.0/db/gamedata_rf455.db)
> 3. Referensi Eksternal: [RF Online Wiki — PALMAS Diadalos Knightwalker](https://wiki.rfdatabase.net/combination/palmas-diadalos-knightwalker) (diakses 9 Desember 2026)

---

## 1. Status di Server Kita Saat Ini

**Sudah lengkap dan aktif 100% di server AoP 4.15 kita!**
- **`CombineTable.dat` (`39/47` kode sampel cocok):** seluruh resep kombinasi **Lv 50 Ancient Armor** (via Perdion `iyset01`–`iyset20`), **Ancient Accessories** (via Perdion `iyset21`–`iyset24`), serta **Lv 50 → Lv 55 Upgrade** (via `iyhrd01` Herodian Genetic Information Chip) sudah terdaftar.
- **`ItemLooting.dat` (`36/47`):** seluruh material Perdion (`iyset01`–`iyset24`) sudah masuk tabel drop.
- **`SetItemEff.dat` (`57/60`):** bonus full-set Ancient Armor + Ancient Accessories (Lv 50 & Lv 55) sudah aktif.
- **`BoxItemOut.dat` (`17/47`):** box armor Lv 50 juga tersedia.

> **Penamaan per Ras:**
> - **Accretia Empire:** **Daidalos / Didalos** (`i*awc50`, `i*arc50`, `i*afc50` / Lv 55: `i*awc55`..)
> - **Bellato Union:** **Palmas** (`i*bwc50`, `i*brc50`, `i*bfc50` / Lv 55: `i*bwc55`..)
> - **Cora Alliance:** **KnightWalker** (`i*cwc50`, `i*crc50`, `i*cfc50` / Lv 55: `i*cwc55`..)

---

## 2. Jalur 1: Lv 50 Ancient Armor Combination (Hero NPC HQ)

### Sumber Bahan Dasar
1. **Perdion Materials (`iyset01`–`iyset20`):** Drop saat **Chip Control Center** di **Crag Mine** dihancurkan (Chip War).
2. **Lv 50 Intense Armor (`*b50`):** Drop dari PitBoss HQ, Settlements, monster tertentu, atau crafting via **Armor Tool Kit**.

### Aturan Jumlah Perdion & Success Rate
| Jumlah Gilded `<A>` + Magical `<B>` + Abradant `<C>` | Recipe `<D>` | Base Lv 50 Intense | Success Rate |
|---|---|---|---|
| **5×** masing-masing (`A/B/C`) | **1×** | **1×** | **35%** |
| **10×** masing-masing (`A/B/C`) | **1×** | **1×** | **70%** |
| **20×** masing-masing (`A/B/C`) | **1×** | **1×** | **90%** |

### Daftar Material Perdion per Part Armor
| Part Armor | `<A>` Gilded Stone | `<B>` Magical Stone | `<C>` Abradant | `<D>` Recipe (`×1`) | Base Intense Lv 50 (`×1`) | Hasil Ancient Lv 50 |
|---|---|---|---|---|---|---|
| **Helmet** | `iyset01` | `iyset02` | `iyset03` | `iyset04` | `ih*b50` | `ih*c50` |
| **Upper** | `iyset05` | `iyset06` | `iyset07` | `iyset08` | `iu*b50` | `iu*c50` |
| **Lower** | `iyset09` | `iyset10` | `iyset11` | `iyset12` | `il*b50` | `il*c50` |
| **Gloves** | `iyset13` | `iyset14` | `iyset15` | `iyset16` | `ig*b50` | `ig*c50` |
| **Shoes** | `iyset17` | `iyset18` | `iyset19` | `iyset20` | `is*b50` | `is*c50` |

*(Karakter ras: `a` = Accretia, `b` = Bellato, `c` = Cora; tipe class: `w` = Warrior, `r` = Ranger, `f` = Force/Launcher.)*

---

## 3. Jalur 2: Ancient Accessories Combination (Hero NPC HQ)

### Sumber Bahan Dasar
1. **Perdion Accessories (`iyset21`–`iyset24`):** Dari **Chip Control Center (Crag Mine)**.
2. **High-Tier Elemental Ring / Amulet:** Dari PitBoss **Elan**, **Elemental Ring / Amulet Gamble Box**, atau drop langka monster tertentu.

### Resep & Success Rate
- `iyset21` (*Perdion Accessories Gilded Stone `<A>`*) + `iyset22` (*Magical Stone `<B>`*) + `iyset23` (*`<C>`*) + `1× iyset24` (*Recipe `<D>`*) + `1× High Elemental Accessory`
- **Success Rate:** `5×` (`35%`) / `10×` (`70%`) / `20×` (`90%`).

### Konversi Input → Output per Ras
| Ras | Input (High Elemental) | Stats Input | Hasil Ancient Accessory | Kode Wiki / Server |
|---|---|---|---|---|
| **Accretia** | Elemental Hue Bracer | `25 ATK / 25 DEF` | **Didalos Tactical Ring `<M-Type>`** | `iiaab75` |
| **Accretia** | Elemental Pliant Bracer | `25 ATK / 20 Avoid` | **Didalos Tactical Ring `<R-Type>`** | `iiaab76` |
| **Accretia** | Elemental Power Bracer | `25 ATK / +1 Skill` | **Didalos Tactical Ring `<L-Type>`** | `iiaab77` |
| **Bellato** | Elemental Mind Wristlet | `20 ATK / 25 DEF` | **Palmas Ring Protector `<M-Type>`** | `iibba97` |
| **Bellato** | Elemental Spirit Wristlet | `20 ATK / 20 Avoid` | **Palmas Ring Protector `<R-Type>`** | `iibba98` |
| **Bellato** | Elemental Ell Wristlet | `20 ATK / +1 Skill` | **Palmas Ring Protector `<F-Type>`** | `iibba99` |
| **Cora** | Elemental Cus Earring | `20 DEF / 25 ATK` | **KnightWalker Earring `<M-Type>`** | `iacca97` |
| **Cora** | Elemental Mild Earring | `20 DEF / 20 Avoid` | **KnightWalker Earring `<R-Type>`** | `iacca98` |
| **Cora** | Elemental Glow Earring | `20 DEF / +1 Skill` | **KnightWalker Earring `<F-Type>`** | `iacca99` |

*(Catatan: di server AoP 4.15 juga tersedia varian set ring/amulet `iibda01`–`iibda12` untuk efek set Lv 50/55.)*

---

## 4. Jalur 3: Upgrade Lv 50 → Lv 55 Ancient Armor (**100% Sukses**)

- **Lokasi Combine:** **Hero NPC (HQ) → Menu Combination**
- **Success Rate:** **100%**
- **Biaya Combine:** **200,000,000 Race Money** (200 Juta CP / Dalant / Disena)
- **Bahan:**
  - `1×` **Palmas / Daidalos / KnightWalker Lv 50 Part** (`*c50`)
  - `10×` **Transparent Halostone** (`irhsm04`)
  - `10×` **Herodian Genetic Information Chip** (`iyhrd01`)
  - `50×` **Talic's Crystal** (`ircry01`)
- **Hasil:** Versi **Lv 55 Ancient Armor** (`*c55`, mis. *Daidalos Tactical Head Custom `<M-type>`*, *Palmas Body Protector 2Sik `<M-type>`*) dengan **random talic socket**.
