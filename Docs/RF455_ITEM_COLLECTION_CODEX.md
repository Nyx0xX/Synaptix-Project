# RF Online 4.55 — Item Collection Codex & Audit Paritas AoP 4.15

Dokumen ini adalah referensi lengkap sistem **Item Collection** dari RF Online versi 4.55 (`gamedata_rf455.db` & `ItemCollection.edf`), mencakup struktur data, mekanika kategori/ras/periode/upgrade, tabel lengkap 37 kode efek dan bonus kumulatifnya, serta hasil audit paritas kode item terhadap server **AoP 4.15** (`RFO_AoP_415`).

> **Data Lengkap (3.214 baris):** Lihat [RF455_ITEM_COLLECTION_CODEX_FULL.csv](file:///D:/Coding%20Zone/Synaptix_Project/Docs/RF455_ITEM_COLLECTION_CODEX_FULL.csv) untuk seluruh 3.214 baris koleksi beserta nama item bahasa Inggris, resolusi efek, syarat upgrade, dan status paritas per slot.

---

## 1. Gambaran Umum & Struktur File

Sistem Item Collection pada RF Online 4.55 didefinisikan oleh tiga sumber utama yang saling cocok 1:1 (masing-masing tepat **3.214 baris**):

| Sumber | Path | Ukuran / Skema | Keterangan |
| :--- | :--- | :--- | :--- |
| **SQLite DB (4.55)** | `Materials/rf455-v0.6.0/rf455-v0.6.0/db/gamedata_rf455.db` | Tabel `itemcollection`, 3.214 baris × 44 kolom | Sumber utama konfigurasi koleksi, slot item, upgrade, efek, dan reward |
| **Client DataTable (4.55)** | `D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable\ItemCollection.edf` | 3.214 record × 744 byte | Data biner client untuk UI & logika koleksi |
| **Client Localization (TW)** | `D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable\zh-tw\NDItemCollection.edf` | 3.214 record × 64 byte (CP950) | Nama tampilan koleksi (Traditional Chinese), cross-check terhadap `m_strName` (Korea) di DB |
| **Effect String & Client Func** | `zh-tw/NDLanguage.edf` & `RF_Online_455.bin.c` (`sub_7784F0`) | 37 kode efek (36 stat + 1 sentinel `999`) | Pemetaan `m_nEffCode` → format string & flag persentase |

### Status Aktivasi (`m_bUse`)
* **Aktif (`m_bUse = 1`):** **2.238** koleksi — aktif di game dan dapat diselesaikan pemain.
* **Nonaktif (`m_bUse = 0`):** **976** koleksi — berisi template/test row (`ANY NAME 01`–`15`, baris uji `0000001`–`0000024`), event lama yang dimatikan, serta 76 koleksi aksesori high-tier (`iyia*`, `iyib*`, `iyic*`) yang item-nya belum pernah dirilis ke tabel item.

---

## 2. Mekanika Kategori, Ras, Periode, & Upgrade

### A. Kategori (`m_nCategory`)
| ID | Nama Kategori | Total Baris | Aktif (`m_bUse=1`) | Nonaktif (`m_bUse=0`) | Reward Item | Keterangan |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | Normal / Equipment | 3.165 | 2.194 | 971 | 6 | Koleksi armor, helm, perisai, senjata, aksesori standar |
| `1` | Special | 34 | 31 | 3 | 8 | Koleksi tutorial, Ether battle (`격전의 이더`), seasonal/awakening |
| `2` | Event | 14 | 13 | 1 | 0 | Koleksi event terbatas (Mid-Autumn / 中秋節, Halloween / 萬聖節) |
| `99` | Test / Sentinel | 1 | 0 | 1 | 1 | Baris uji `0120017` (`ANY NAME 08`, reward `9999999`) |

### B. Ras & Tipe Reward (`m_nApplyRace` & `m_nRewardType`)
* **`m_nRewardType = 0` (Effect):** **3.199** baris — memberikan bonus stat pasif (hingga 3 slot efek: `m_nEffCode`, `m_fEffValue`). Semua baris bertipe efek memiliki `m_nApplyRace = 0` (berlaku untuk karakter/ras yang bersangkutan).
* **`m_nRewardType = 1` (Item):** **15** baris — memberikan item hadiah (`m_strRewardItem`), terdiri dari 5 koleksi aktif (`0103192`–`0103196`, seri *Ether* `iytpe62`–`iytpe66`) dan 10 baris test/nonaktif (`bxsry04`, `iwevo77`, `iyabd04`, `iheaw22`, `ihear13`, `iieen11`, `9999999`). Semua 15 baris reward item tercatat dengan `m_nApplyRace = 1`.

### C. Tipe Periode (`m_nPeriodType`)
| ID | Tipe Periode | Total | Aktif | Nonaktif | Keterangan |
| :---: | :--- | :---: | :---: | :---: | :--- |
| `-1` | Permanent | 3.195 | 2.232 | 963 | Bonus berlaku permanen setelah koleksi lengkap |
| `0` | DurationFromCompletionSeconds | 12 | 6 | 6 | Durasi dihitung dalam detik sejak selesai (mis. `2592000` = 30 hari pada event Mid-Autumn & Halloween; `86400` = 1 hari pada baris uji) |
| `1` | FixedExpirationYYMMDDHHMM | 6 | 0 | 6 | Tanggal kedaluwarsa tetap format `YYMMDDHHMM` (mis. `2212310000`, `2206310000` — hanya di baris test nonaktif) |
| `99` | Test / Sentinel | 1 | 0 | 1 | Nilai sentinel `999` pada baris uji `0120017` |

### D. Syarat Upgrade (`m_strItemUpgrade`)
Setiap koleksi memiliki 6 slot item (`m_strItemCode`..`m_strItemCode_6`) dengan kolom syarat upgrade masing-masing (`-1` jika slot kosong atau tidak butuh upgrade):
* **`-1` (4.734 slot):** Tidak membutuhkan upgrade (+0 / bebas).
* **`0001` (1.911 slot):** Membutuhkan upgrade **+1** (digunakan pada koleksi aktif seri `+1`, mis. `0001045`).
* **`0003` (1.911 slot):** Membutuhkan upgrade **+3** (digunakan pada koleksi aktif seri `+3`, mis. `0001525`).
* **`0005` (1.913 slot):** Membutuhkan upgrade **+5** (2 baris test nonaktif + 1.911 slot koleksi aktif seri `+5`).
* **`0105` (3 slot), `0603` (3 slot), `0605` (5 slot), `9999` (6 slot):** Hanya muncul pada baris test/nonaktif (`0000002`, `0000006`, `0010003`, `0120017`, dll.).

---

## 3. Tabel Kode Efek Lengkap & Bonus Kumulatif

Dari hasil resolusi `NDLanguage.edf` dan fungsi client `sub_7784F0` (`RF_Online_455.bin.c`), terdapat **37 kode efek** unik (36 efek stat aktif/terdefinisi + 1 sentinel `999`). Nilai pada tabel di bawah menunjukkan **jumlah kemunculan** dan **total akumulasi bonus** jika seluruh koleksi diselesaikan:

| Kode | Nama Efek (Stat) | Tipe | Format TW (`NDLanguage.edf`) | Aktif (`m_bUse=1`) Count | Akumulasi Aktif | Total Semua Baris | Akumulasi Semua |
| :---: | :--- | :---: | :--- | :---: | :---: | :---: | :---: |
| `1` | Max SP +% | `%` | `最大SP +%.2f%%` | 16 | **+25.00%** | 17 | +35.00% |
| `3` | Accuracy + | Flat | `命中率+%d` | 1 | **+30** | 2 | +40 |
| `4` | Dodge/Evasion + | Flat | `迴避率+%d` | 0 | 0 | 1 | +10 |
| `6` | Attack Power +% | `%` | `攻擊力+%.2f%%` | 13 | **+96.00%** | 14 | +106.00% |
| `7` | Defense Power +% | `%` | `防禦力+%.2f%%` | 16 | **+35.00%** | 17 | +45.00% |
| `16` | Max FP +% | `%` | `最大FP +%.2f%%` | 16 | **+25.00%** | 17 | +35.00% |
| `17` | HP Absorb (Damage to HP) % | `%` | `攻擊傷害的%.2f%%恢復到HP` | 8 | **+12.40%** | 11 | +23.00% |
| `18` | FP Absorb (Damage to FP) % | `%` | `攻擊傷害的%.2f%%恢復到FP` | 10 | **+12.00%** | 13 | +25.00% |
| `19` | Critical + | Flat | `致命攻擊+%.1f` | 4 | **+75.0** | 5 | +175.0 |
| `27` | Critical Defense + | Flat | `致命攻擊防禦+%.1f` | 0 | 0 | 1 | +100.0 |
| `28` | Shield Block Success Rate +% | `%` | `盾牌防禦成功率+%.2f%%` | 0 | 0 | 1 | +10.00% |
| `29` | All Elemental Resistances + | Flat | `所有屬性耐性+%d` | 1 | **+3** | 2 | +103 |
| `30` | Max HP +% | `%` | `最大HP +%.2f%%` | 11 | **+49.50%** | 13 | +69.50% |
| `32` | Ignore Shield +% | `%` | `無視盾牌+%.2f%%` | 0 | 0 | 1 | +10.00% |
| `37` | Max SP + | Flat | `最大SP +%.1f` | 90 | **+1,410.0** | 91 | +2,410.0 |
| `40` | Attack Power + | Flat | `攻擊力+%.1f` | 537 | **+35,210.0** | 545 | +45,441.0 |
| `41` | Defense Power + | Flat | `防禦力+%.1f` | 670 | **+63,709.0** | 686 | +74,303.0 |
| `43` | Max FP + | Flat | `最大FP +%.1f` | 129 | **+4,998.0** | 135 | +6,148.0 |
| `45` | HP Recovery + | Flat | `HP恢復量+%d` | 88 | **+4,480** | 90 | +5,515 |
| `46` | Max HP + | Flat | `最大HP +%.1f` | 276 | **+22,492.0** | 289 | +33,558.0 |
| `47` | SP Absorb (Damage to SP) % | `%` | `攻擊傷害的%.2f%%恢復到SP` | 11 | **+13.50%** | 13 | +25.00% |
| `48` | HP Recovery on Attack + | Flat | `攻擊時HP恢復+%.1f` | 13 | **+810.0** | 17 | +1,904.0 |
| `49` | FP Recovery on Attack + | Flat | `攻擊時FP恢復+%.1f` | 25 | **+604.0** | 26 | +1,608.0 |
| `50` | SP Recovery on Attack + | Flat | `攻擊時SP恢復+%.1f` | 14 | **+200.0** | 15 | +1,204.0 |
| `51` | Block Rate +% | `%` | `格檔率+%.2f%%` | 0 | 0 | 1 | +10.00% |
| `52` | SP Recovery + | Flat | `SP恢復量+%d` | 14 | **+600** | 15 | +1,600 |
| `53` | FP Recovery + | Flat | `FP恢復量+%d` | 38 | **+1,800** | 39 | +2,800 |
| `54` | HP Potion Recovery +% | `%` | `HP藥水恢復量+%.2f%%` | 8 | **+10.00%** | 9 | +60.00% |
| `55` | SP Potion Recovery +% | `%` | `SP藥水恢復量+%.2f%%` | 6 | **+20.00%** | 7 | +70.00% |
| `56` | FP Potion Recovery +% | `%` | `FP藥水恢復量+%.2f%%` | 6 | **+20.00%** | 7 | +70.00% |
| `57` | Armor Repair Discount +% | `%` | `裝甲修理費折扣+%.2f%%` | 15 | **+45.00%** | 18 | +100.00% |
| `58` | Item Drop Rate +% | `%` | `道具掉落率+%.2f%%` | 25 | **+94.00%** | 29 | +300.00% |
| `59` | EXP Gain +% | `%` | `獲得經驗值+%.2f%%` | 81 | **+484.25%** | 89 | +700.00% |
| `60` | Mining Speed +% | `%` | `採礦速度+%.2f%%` | 78 | **+282.00%** | 87 | +700.00% |
| `61` | Shop Buy Price -% | `%` | `商店購買價-%.2f%%` | 4 | **-4.50%** | 6 | -55.00% |
| `62` | Shop Sell Price +% | `%` | `商店販售價+%.2f%%` | 9 | **+9.00%** | 14 | +60.00% |
| `999` | Test / Sentinel | — | *(kosong)* | 0 | 0 | 3 | 2,997.0 |

---

## 4. Audit Paritas Kode Item: RF 4.55 vs AoP 4.15

Audit dilakukan terhadap seluruh **4.528 kode item unik** yang direferensikan oleh `itemcollection` (`m_strItemCode`..`m_strItemCode_6` dan `m_strRewardItem`) di `gamedata_rf455.db` dengan membandingkannya terhadap:
1. Tabel definisi item di `gamedata_rf455.db`
2. Live server `.dat` di `RFO_AoP_415/Server/Zoneserver/RF_Bin/script/*.dat`
3. Client localization `RFO_AoP_415/Client/DataTable/en-ph/NDItem.edf`

### A. Ringkasan Statistik Paritas
* **Berdasarkan Kode Item Unik (4.528 kode):**
  * **`MATCH`:** **4.306** kode (**95.10%**) — 4.244 identik penuh, 62 hanya berbeda lokalisasi nama atau padding 3-karakter `'000'` pada `m_strCivil` (sama `m_dwIndex`, tabel, level, dan 5-bit race mask).
  * **`MISMATCH/COLLISION`:** **6** kode (**0.13%**) — item, index, tabel, level, dan ras sama persis, hanya berbeda pada 1 atribut sekunder (`m_nFixPart`, `m_nKindClt`, atau `m_nItemGrade`).
  * **`MISSING_IN_SERVER`:** **216** kode (**4.77%**) — tidak ada di server `.dat` AoP 4.15, dan **seluruh 216 kode ini juga tidak ada di tabel item `gamedata_rf455.db`**.
* **Berdasarkan Baris Koleksi (3.214 baris):**
  * **Koleksi Aktif (`m_bUse = 1`, 2.238 baris):** **2.237** `ALL_MATCH`, **1** `HAS_MISMATCH` (`0002500`), **0** `HAS_MISSING`. Artinya **99.96% koleksi aktif siap pakai tanpa item yang hilang**.
  * **Koleksi Nonaktif (`m_bUse = 0`, 976 baris):** **882** `ALL_MATCH`, **18** `HAS_MISMATCH`, **76** `HAS_MISSING`.

### B. Verifikasi Khusus: `ihawa16`
* **Status:** **`MATCH`** (0 perbedaan atribut).
* **Tabel / File:** `helmetitem` / `HelmetItem.dat` (`m_dwIndex = 600`).
* **Detail RF 4.55 & AoP 4.15:** `m_strName = "Normal Head"`, `NDItem.edf = "Normal Head"`, `m_strCivil = "00001"` (Accretia), `m_nLevelLim = 16`, `m_nUpLevelLim = -1`, `m_nItemGrade = 0`, `m_nHelmetClass = 0`, `m_nKindClt = 0`, `m_nFixPart = 0`.
* **Referensi di Koleksi:** `0000025` (`아크레시아 투구 1(16레벨/아크레시아/투구/N/0강)`).

### C. Daftar Lengkap 6 Mismatch / Collision
| Kode Item | Tabel (`m_dwIndex`) | Nama (EN / AoP 4.15) | Perbedaan Atribut (4.55 vs 4.15) | Ref di Koleksi | Status Koleksi |
| :--- | :--- | :--- | :--- | :---: | :--- |
| `iheaf13` | `helmetitem` (`8188`) | Fire [Launcher] | `m_nFixPart`: `0` vs `5` | 5 | Semua Nonaktif |
| `ihear13` | `helmetitem` (`8187`) | Agility Gold Snowman Hat [Patrol] | `m_nFixPart`: `0` vs `5` | 6 | Semua Nonaktif |
| `iheaw22` | `helmetitem` (`8333`) | Power [Warrior 30] | `m_nFixPart`: `0` vs `5` | 2 | Semua Nonaktif |
| `ihecr12` | `helmetitem` (`8175`) | Agility Red Snowman Hat [Patrol] | `m_nFixPart`: `0` vs `5` | 3 | Semua Nonaktif |
| `iwevo78` | `weaponitem` (`10996`) | Beam Sword | `m_nKindClt`: `103` vs `101` | 7 | Semua Nonaktif |
| `iwsta35` | `weaponitem` (`936`) | Blue Wand | `m_nItemGrade`: `0` vs `9` | 4 | **1 Aktif (`0002500` / idx `2499`)** + 3 Nonaktif |

### D. Daftar Kode Item Hilang (`MISSING_IN_SERVER` — 216 Kode)
Seluruh **216 kode** yang hilang berasal dari item yang juga tidak ada di tabel item `gamedata_rf455.db`, dan **100% hanya direferensikan oleh 76 koleksi nonaktif (`m_bUse = 0`)**:
* **`iyia*` (76 kode):** `iyiaa01`..`iyia*` — Koleksi Amulet/Ring Accretia high-tier yang belum dirilis.
* **`iyib*` (70 kode):** `iyiba01`..`iyib*` — Koleksi Amulet/Ring Bellato high-tier yang belum dirilis (`0003019` dst.).
* **`iyic*` (69 kode):** `iyica01`..`iyic*` — Koleksi Amulet/Ring Cora high-tier yang belum dirilis.
* **`9999999` (1 kode):** Sentinel item pada baris uji `0120017` (`ANY NAME 08`).

---

## 5. Ringkasan Katalog per Kategori & Tier

1. **Normal / Equipment (`category = 0`, 3.165 baris — 2.194 aktif):**
   * Mencakup set Armor/Helm/Perisai berdasarkan ras (Accretia, Bellato, Cora) & kelas (Warrior, Ranger, Force/Mage, Launcher), serta set Senjata & Aksesori (Amulet, Ring).
   * Tersedia dalam tingkatan upgrade **+0 (`-1`)**, **+1 (`0001`)**, **+3 (`0003`)**, dan **+5 (`0005`)** yang memberikan bonus stat flat progresif (Attack Power, Defense Power, Max HP/FP/SP, HP/FP/SP Recovery, Mining Speed, EXP Gain).
2. **Special (`category = 1`, 34 baris — 31 aktif):**
   * Mencakup koleksi tutorial (`0103171`), seri *Ether* (`0103185`–`0103196`, sebagian berhadiah item `iytpe62`–`iytpe66`), serta koleksi tematik permanen (*Summer Festival*, *Awakening*, *Autumn Collection* `0103203`–`0103214`).
3. **Event (`category = 2`, 14 baris — 13 aktif):**
   * Mencakup koleksi event berbatas waktu (`DurationFromCompletionSeconds = 2592000` / 30 hari): *Mid-Autumn Festival* (`0103172`–`0103177`) dan *Halloween Party* (`0103178`–`0103184`).
4. **Test / Sentinel (`category = 99`, 1 baris — 0 aktif):**
   * Baris `0120017` (`ANY NAME 08`) sebagai placeholder/sentinel QA.

Untuk menelusuri, menyaring, atau mengimpor seluruh 3.214 baris koleksi secara penuh, buka file CSV lengkap:
* [RF455_ITEM_COLLECTION_CODEX_FULL.csv](file:///D:/Coding%20Zone/Synaptix_Project/Docs/RF455_ITEM_COLLECTION_CODEX_FULL.csv)
