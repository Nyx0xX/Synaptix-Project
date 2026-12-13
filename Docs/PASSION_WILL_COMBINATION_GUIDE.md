# Passion Ring & Will Amulet — Combination & Acquisition Guide

> **Sumber Data:**
> 1. Live Server Tables: [`RFO_AoP_415/Server/Zoneserver/RF_Bin/script`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/script) (`CombineTable2.dat`, `BoxItemOut.dat`, `StoreList.dat`, `ItemLooting.dat`, `*_str.dat`)
> 2. Referensi `455.db`: [`gamedata_rf455.db`](file:///D:/Coding%20Zone/Synaptix_Project/Materials/rf455-v0.6.0/rf455-v0.6.0/db/gamedata_rf455.db)
> 3. Referensi Eksternal: [RF Online Wiki — Passion Ring and Will Amulet](https://wiki.rfdatabase.net/combination/passion-ring-and-will-amulet) (diakses 8 Desember 2026)

---

## 1. Status di Server Kita & `gamedata_rf455.db`

Seluruh **28 kode item** dan **resep kombinasi + box** untuk jalur **Passion Ring (`iispr*`)** & **Will Amulet (`iaspr*`)** **SUDAH TERDAFTAR** baik di [`CombineTable2.dat`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/script/CombineTable2.dat) / [`BoxItemOut.dat`](file:///d:/Coding%20Zone/Synaptix_Project/RFO_AoP_415/Server/Zoneserver/RF_Bin/script/BoxItemOut.dat) server kita maupun di `gamedata_rf455.db`:

| Komponen | Server AoP 4.15 | `gamedata_rf455.db` | Keterangan |
|---|---|---|---|
| **Definisi Item (`28/28`)** | **Ada** | **Ada** | `iyspr03/04/06/07/09/10/43/44/49/50`, `iispr02..06`, `iaspr02..06`, `bxeam05/07`, `bxspp04/05`, `iysjs03`, `iygco01`, `irgef06`, `iruge01` |
| **`CombineTable2.dat`** | **Ada (`24/28` kode)** | **Ada (`72` baris)** | Semua jalur gratis (`iyspr03`), berbayar (`iyspr04`), konversi gem, voucher, T2→T3, serta T3→Rare M sudah tersedia |
| **`BoxItemOut.dat`** | **Ada (`bxeam05/07`, `bxspp04/05`)** | **Ada (`4` box)** | Passion & Will Accessory Lucky Box + Jewelry/Accessories Box sudah ada |
| **`StoreList.dat` / `ItemLooting.dat`** | **0** | **0** | Di official, bahan dasar (`iyspr03`, `iispr06`, `iaspr06`) dijual NPC **Foreign Vendor** (event terbatas) & Lucky Box (`bxeam05/07`) via **Item Mall / Cash Shop** |

> **Biaya Combine Hero NPC:** `0` Race Currency (`需0種族貨幣之手續費`).

---

## 2. Jalur Gratis: Broken Memory Fragment (`iyspr03`)

- **Lokasi Combine:** **Hero NPC (HQ) → Menu Combination**
- **Sumber Bahan Dasar (Official Event):** Beli `Broken Memory Fragment` (`iyspr03`), `Shining Passion` (`iispr06`), dan `Shining Will` (`iaspr06`) dari **Foreign Vendor NPC** memakai Race Money (CP / Dalant / Disena).
- **Success Rate & Penalti Gagal:** Rate tidak dipublikasikan CCR. **Jika gagal, seluruh bahan hilang/hancur.**

### A. Jalur Passion Ring (`iispr06` → `iyspr43`)
| Bahan Input | Hasil |
|---|---|
| `60× Broken Memory Fragment` (`iyspr03`) + `1× Shining Passion` (`iispr06`) | `1× Shining Passion +1` |
| `60× Broken Memory Fragment` + `1× Shining Passion +1` | `1× Shining Passion +2` |
| `60× Broken Memory Fragment` + `1× Shining Passion +2` | `1× Shining Passion +3` |
| `60× Broken Memory Fragment` + `1× Shining Passion +3` | `1× Shining Passion +4` |
| `60× Broken Memory Fragment` + `1× Shining Passion +4` | **`1× Intermediate Passion Accessories Voucher` (`iyspr43`)** |

### B. Jalur Will Amulet (`iaspr06` → `iyspr44`)
| Bahan Input | Hasil |
|---|---|
| `60× Broken Memory Fragment` (`iyspr03`) + `1× Shining Will` (`iaspr06`) | `1× Shining Will +1` |
| `60× Broken Memory Fragment` + `1× Shining Will +1` | `1× Shining Will +2` |
| `60× Broken Memory Fragment` + `1× Shining Will +2` | `1× Shining Will +3` |
| `60× Broken Memory Fragment` + `1× Shining Will +3` | `1× Shining Will +4` |
| `60× Broken Memory Fragment` + `1× Shining Will +4` | **`1× Intermediate Will Amulet Voucher` (`iyspr44`)** |

---

## 3. Jalur Berbayar / Gem: Memory Crystal (`iyspr04`)

### A. Cara Mendapatkan `Memory Crystal` (`iyspr04`, **100% Sukses**)
Combine **T6 / T7 Lucky Gems** (atau Coupon/Exchanger-nya) + **`1× Broken Memory Fragment` (`iyspr03`)** di Hero NPC:

| Bahan Gem / Exchanger | Tambahan | Hasil |
|---|---|---|
| `1×` set **T7 Brilliant Lucky Gem** (`irgef06` Ruby + `irgea06` Crystal + `irget06` Topaz + `irgew06` Obsidian) | `+ 1× iyspr03` | **`18× Memory Crystal` (`iyspr04`)** |
| `5×` set **T7 Brilliant Lucky Gem** | `+ 1× iyspr03` | **`90× Memory Crystal`** |
| `1× Briliant Gem Set Exchanger` (`iysjs03`) | `+ 1× iyspr03` | **`18× Memory Crystal`** |
| `5× Briliant Gem Set Exchanger` (`iysjs03`) | `+ 1× iyspr03` | **`90× Memory Crystal`** |
| `1×` set **T6 Shiny Lucky Gem** (`iruge01` + `iruge02` + `iruge03` + `iruge04`) | `+ 1× iyspr03` | **`4× Memory Crystal`** |
| `5×` set **T6 Shiny Lucky Gem** | `+ 1× iyspr03` | **`20× Memory Crystal`** |
| `1× Shiny Luck Jewel Coupon` (`iygco01`) | `+ 1× iyspr03` | **`4× Memory Crystal`** |
| `5× Shiny Luck Jewel Coupon` (`iygco01`) | `+ 1× iyspr03` | **`20× Memory Crystal`** |

### B. Upgrade Shining Passion / Will dengan `Memory Crystal`
| Tahap Upgrade | Memory Crystal (`iyspr04`) | Base Item | Hasil | Success Rate |
|---|---|---|---|---|
| `+0 → +1` | **1×** | `Shining Passion / Will` | `Shining +1` | **100%** |
| `+1 → +2` | **3×** | `Shining +1` | `Shining +2` | **90%** |
| `+2 → +3` | **5×** | `Shining +2` | `Shining +3` | **60%** |
| `+3 → +4` | **10×** | `Shining +3` | `Shining +4` | **45%** |
| `+4 → Voucher` | **15×** | `Shining +4` | `Intermediate Voucher` (`iyspr43` / `iyspr44`) | **40%** |

---

## 4. Item Mall: Passion & Will Accessory Lucky Box (`bxeam05` / `bxeam07`)

- **Passion Accessory Lucky Box (`bxeam05`)** berisi: `Hard Passion Piece` (`iyspr06`), `Premium Passion Accessories Voucher` (`iyspr09`), atau `Passion Jewelry Box` (`bxspp04`).
- **Will Accessory Lucky Box (`bxeam07`)** berisi: `Hard Piece of Will` (`iyspr07`), `Premium Will Amulet Voucher` (`iyspr10`), atau `Will Accessories Box` (`bxspp05`).

### Konversi Piece → Crystal / Material (**100% Sukses**)
- `10× Hard Passion Piece` (`iyspr06`) → **`3× Memory Crystal` (`iyspr04`)**
- `50× Hard Passion Piece` → **`1× Hard Passion` (`iyspr49`)** *(atau `200×` → `4×`)*
- `10× Hard Piece of Will` (`iyspr07`) → **`3× Memory Crystal` (`iyspr04`)**
- `50× Hard Piece of Will` → **`1× Hard/Strong Will` (`iyspr50`)** *(atau `200×` → `4×`)*

### Combine Hard Passion / Will → Langsung T2 atau T3 (**100% Sukses, Pilih 1**)
- `11× Hard Passion` (`iyspr49`) → **`Fierce Passion` (`iispr02`)** atau **`Steadfast/Strong Passion` (`iispr04`)**
- `20× Hard Passion` (`iyspr49`) → **`Blazing/Burning Passion` (`iispr03`)** atau **`Immortal Passion` (`iispr05`)**
- `11× Hard Will` (`iyspr50`) → **`Fierce Will` (`iaspr02`)** atau **`Steadfast/Strong Will` (`iaspr04`)**
- `20× Hard Will` (`iyspr50`) → **`Blazing/Burning Will` (`iaspr03`)** atau **`Immortal Will` (`iaspr05`)**

*(Catatan: `Premium Passion/Will Voucher` (`iyspr09` / `iyspr10`) dari Lucky Box dapat langsung ditukar menjadi aksesoris **T3**.)*

---

## 5. Tukar Voucher → Tier 2 (`T2`) & Upgrade ke Tier 3 (`T3`)

### A. Intermediate Voucher → Tier 2 (**100% Sukses, Pilih 1**)
- `1× Intermediate Passion Voucher` (`iyspr43`) → **`Fierce Passion` (`iispr02`)** atau **`Steadfast/Strong Passion` (`iispr04`)**
- `1× Intermediate Will Voucher` (`iyspr44`) → **`Fierce Will` (`iaspr02`)** atau **`Steadfast/Strong Will` (`iaspr04`)**

| Item T2 | Kode Server | Stats |
|---|---|---|
| **Strong / Steadfast Passion** (Ring) | `iispr04` | **25 ATK / 25 DEF / 20% MAX HP & FP** |
| **Fierce Passion** (Ring) | `iispr02` | **35 ATK / 30 DEF / 10% MAX HP & FP** |
| **Strong / Steadfast Will** (Amulet) | `iaspr04` | **25 ATK / 25 DEF / 20% MAX HP & FP** |
| **Fierce Will** (Amulet) | `iaspr02` | **35 ATK / 30 DEF / 10% MAX HP & FP** |

### B. Tier 2 → Tier 3 (**100% Sukses, butuh 2× item kembar**)
| Bahan (`2×` Item T2) | Hasil T3 | Kode Server | Stats T3 |
|---|---|---|---|
| `2× Strong/Steadfast Passion` (`iispr04`) | **Immortal Passion** | `iispr05` | **28 ATK / 30 DEF / 24% MAX HP & FP** |
| `2× Fierce Passion` (`iispr02`) | **Blazing / Burning Passion** | `iispr03` | **38 ATK / 35 DEF / 12% MAX HP & FP** |
| `2× Strong/Steadfast Will` (`iaspr04`) | **Immortal Will** | `iaspr05` | **28 ATK / 30 DEF / 24% MAX HP & FP** |
| `2× Fierce Will` (`iaspr02`) | **Blazing / Burning Will** | `iaspr03` | **38 ATK / 35 DEF / 12% MAX HP & FP** |

---

## 6. Lanjutan: Upgrade Tier 3 → Infernal Dragonborn `[Rare M]`
Aksesoris **T3** (`iispr03`, `iispr05`, `iaspr03`, `iaspr05`) dapat di-combine dengan **`50× Dragon’s Holy Water`** (`iydga01` / `02` / `03`) untuk menjadi **Exchange Ticket (`iyeam05` Ring / `iyeam04` Amulet)** → ditukar ke **Infernal Dragonborn Ring / Amulet `[Rare M]`** (`iieam01..02` / `iaeam01..02`).
*(Detail lengkap lihat [INFERNAL_DRAGON_COMBINATION_GUIDE.md](file:///d:/Coding%20Zone/Synaptix_Project/Docs/INFERNAL_DRAGON_COMBINATION_GUIDE.md).)*
