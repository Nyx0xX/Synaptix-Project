# Panduan Struktur Lengkap & End-to-End Pipeline: `Item.edf` & `NDItem.edf` (Referensi: Parser Web PHP)

Dokumen ini menjelaskan alur pembuatan secara menyeluruh (*end-to-end pipeline*), struktur biner, dan referensi skema tabel berdasarkan kode source **Parser Web (PHP)**.

---
## 1. Alur Kerja End-to-End (Referensi Parser Web)
Parser web PHP bekerja dengan mengonversi file teks terenkripsi menggunakan modul enkripsi EDF dan memprosesnya secara dinamis berbasis schema teks.

* **Skema Dinamis (Baris Pertama)**: Parser web **tidak menggunakan hardcoded structs** seperti pada Rust. Parser web membaca tipe data kolom secara dinamis dari **Baris Pertama** file teks input (misal: `clcode\tstring[64]\txeh\tdword\tstb...`).
* **Unpacker Berbasis `.strs`**: File `itemtotxt.php` membaca file deskripsi struktur `Item2.strs` untuk memotong dan mengurai biner `Item.dat` menjadi file teks kembali.

---
## 2. Struktur Wadah Kontainer EDF (`.edf` Header & Enkripsi)
Setiap file `.edf` (seperti `Item.edf` dan `NDItem.edf`) dibungkus oleh header enkripsi OdinTeam sepanjang **289 Bytes** sebelum payload data biner asli (`.dat`) ditulis.

### Struktur Header EDF (289 Bytes):
| Offset (Bytes) | Ukuran (Bytes) | Tipe Data | Deskripsi / Nilai |
| :--- | :--- | :--- | :--- |
| `0x00` s/d `0x1C` | 29 | `byte[]` | **Magic Header**: Karakter string `b"RF Online by OdinTeam s(\x5eO\x5e)z"` |
| `0x1D` s/d `0x20` | 4 | `uint32` (LE) | **Uncompressed Size**: Ukuran asli biner payload `.dat` setelah didekripsi. |
| `0x21` s/d `0x120` | 256 | `byte[256]` | **XOR Key**: 256 bytes kunci acak yang digunakan untuk mengenkripsi payload. |
| `0x121` s/d Akhir | N | `byte[]` | **Encrypted Payload**: Data biner `.dat` asli yang di-XOR byte-by-byte menggunakan kunci 256 bytes (`payload[i] ^ key[i & 0xFF]`). |

---
## 3. Visualisasi Detil Baris Per Baris Biner: `Item.dat` (Isi `Item.edf`)
Di bawah ini adalah gambaran baris demi baris dari data biner asli `Item.dat` untuk semua subclass (0 s/d 45) serta Make Item (Tipe 47).

### BLOCK SUBCLASS 0 (00_FaceItem)
```text
[ 00 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 0
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 1 (01_UpperItem)
```text
[ 01 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 1
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 2 (02_LowerItem)
```text
[ 02 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 2
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 3 (03_GauntletItem)
```text
[ 03 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 3
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 4 (04_ShoeItem)
```text
[ 04 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 4
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 5 (05_HelmetItem)
```text
[ 05 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 5
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 6 (06_WeaponItem)
```text
[ 06 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 6
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 7 (07_ShieldItem)
```text
[ 07 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 7
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 8 (08_CloakItem)
```text
[ 08 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 8
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 9 (09_RingItem)
```text
[ 09 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 9
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 10 (10_AmuletItem)
```text
[ 10 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 10
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 11 (11_BulletItem)
```text
[ 11 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 11
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 12 (12_MakeToolItem)
```text
[ 12 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 12
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 13 (13_PotionItem)
```text
[ 13 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 13
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 14 (14_BagItem)
```text
[ 14 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 14
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 15 (15_BatteryItem)
```text
[ 15 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 15
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 16 (16_OreItem)
```text
[ 16 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 16
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 18 (17_ResourceItem)
```text
[ 18 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 18
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 19 (18_ForceItem)
```text
[ 19 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 19
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 20 (19_UnitKeyItem)
```text
[ 20 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 20
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 22 (20_BootyItem)
```text
[ 22 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 22
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 23 (21_MapItem)
```text
[ 23 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 23
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 24 (22_TownItem)
```text
[ 24 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 24
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 25 (23_BattleDungeonItem)
```text
[ 25 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 25
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 26 (24_AnimusItem)
```text
[ 26 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 26
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 27 (25_GuardTowerItem)
```text
[ 27 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 27
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 28 (26_TrapItem)
```text
[ 28 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 28
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 29 (27_SiegeKitItem)
```text
[ 29 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 29
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 30 (28_TicketItem)
```text
[ 30 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 30
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 31 (29_EventItem)
```text
[ 31 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 31
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 32 (30_RecoveryItem)
```text
[ 32 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 32
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 33 (31_BoxItem)
```text
[ 33 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 33
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 34 (32_Firecracker)
```text
[ 34 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 34
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 35 (33_Unmannedminer)
```text
[ 35 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 35
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 36 (34_RadarItem)
```text
[ 36 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 36
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 37 (35_NPCLinkItem)
```text
[ 37 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 37
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 38 (36_CouponItem)
```text
[ 38 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 38
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 39 (37_UnitHead)
```text
[ 39 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 39
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 40 (38_UnitUpper)
```text
[ 40 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 40
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 41 (39_UnitLower)
```text
[ 41 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 41
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 42 (40_UnitArms)
```text
[ 42 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 42
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 43 (41_UnitShoulder)
```text
[ 43 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 43
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 44 (42_UnitBack)
```text
[ 44 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 44
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 45 (43_UnitBullet)
```text
[ 45 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 45
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 46 (44_ItemMakeData)
```text
[ 46 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 46
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 47 (45_ItemCombineData)
```text
[ 47 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 47
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK SUBCLASS 48 (46_Unk)
```text
[ 48 ] [ F1 ] [ BlockSize ] [ Offset ]  <-- Header Block Subclass 48
[ 2 ] [ RecordSize ]                    <-- Metadata (2 Record, ukuran RecordSize)
Index    Data Fields...
[ 0 ]    [ Code_0 ] [ Model_0 ] [ IconID_0 ] [ ...field lainnya sesuai skema... ]
[ 1 ]    [ Code_1 ] [ Model_1 ] [ IconID_1 ] [ ...field lainnya sesuai skema... ]
```

### BLOCK MAKE ITEM (BLOCK PENUTUP TIPE 47)
```text
[ 47 ] [ F1 ] [ 368 ] [ Offset ]  <-- Header Block Make Item
[ Offset Shield ] [ Offset Head ] ... (Category Offsets Array)
[ Count Shield ] [ Count Head ] ... (Category Counts Array)
[ 00 00 00 ... ] (264 Bytes Padding Kosong)
```

---
## 4. Visualisasi Detil Baris Per Baris Biner: `NDItem.dat` (Isi `NDItem.edf`)
Di bawah ini adalah susunan biner baris per baris lengkap untuk ketiga bagian `NDItem.dat`.

### BAGIAN 1: TABEL NAMA ITEM (Subclass 0 s/d 43)

#### Subclass 0 (00_FaceItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 0
"Nama Item 0 A\0\0\0..." (64 Bytes)
"Nama Item 0 B\0\0\0..." (64 Bytes)
```

#### Subclass 1 (01_UpperItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 1
"Nama Item 1 A\0\0\0..." (64 Bytes)
"Nama Item 1 B\0\0\0..." (64 Bytes)
```

#### Subclass 2 (02_LowerItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 2
"Nama Item 2 A\0\0\0..." (64 Bytes)
"Nama Item 2 B\0\0\0..." (64 Bytes)
```

#### Subclass 3 (03_GauntletItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 3
"Nama Item 3 A\0\0\0..." (64 Bytes)
"Nama Item 3 B\0\0\0..." (64 Bytes)
```

#### Subclass 4 (04_ShoeItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 4
"Nama Item 4 A\0\0\0..." (64 Bytes)
"Nama Item 4 B\0\0\0..." (64 Bytes)
```

#### Subclass 5 (05_HelmetItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 5
"Nama Item 5 A\0\0\0..." (64 Bytes)
"Nama Item 5 B\0\0\0..." (64 Bytes)
```

#### Subclass 6 (06_WeaponItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 6
"Nama Item 6 A\0\0\0..." (64 Bytes)
"Nama Item 6 B\0\0\0..." (64 Bytes)
```

#### Subclass 7 (07_ShieldItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 7
"Nama Item 7 A\0\0\0..." (64 Bytes)
"Nama Item 7 B\0\0\0..." (64 Bytes)
```

#### Subclass 8 (08_CloakItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 8
"Nama Item 8 A\0\0\0..." (64 Bytes)
"Nama Item 8 B\0\0\0..." (64 Bytes)
```

#### Subclass 9 (09_RingItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 9
"Nama Item 9 A\0\0\0..." (64 Bytes)
"Nama Item 9 B\0\0\0..." (64 Bytes)
```

#### Subclass 10 (10_AmuletItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 10
"Nama Item 10 A\0\0\0..." (64 Bytes)
"Nama Item 10 B\0\0\0..." (64 Bytes)
```

#### Subclass 11 (11_BulletItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 11
"Nama Item 11 A\0\0\0..." (64 Bytes)
"Nama Item 11 B\0\0\0..." (64 Bytes)
```

#### Subclass 12 (12_MakeToolItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 12
"Nama Item 12 A\0\0\0..." (64 Bytes)
"Nama Item 12 B\0\0\0..." (64 Bytes)
```

#### Subclass 13 (13_PotionItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 13
"Nama Item 13 A\0\0\0..." (64 Bytes)
"Nama Item 13 B\0\0\0..." (64 Bytes)
```

#### Subclass 14 (14_BagItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 14
"Nama Item 14 A\0\0\0..." (64 Bytes)
"Nama Item 14 B\0\0\0..." (64 Bytes)
```

#### Subclass 15 (15_BatteryItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 15
"Nama Item 15 A\0\0\0..." (64 Bytes)
"Nama Item 15 B\0\0\0..." (64 Bytes)
```

#### Subclass 16 (16_OreItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 16
"Nama Item 16 A\0\0\0..." (64 Bytes)
"Nama Item 16 B\0\0\0..." (64 Bytes)
```

#### Subclass 18 (17_ResourceItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 18
"Nama Item 18 A\0\0\0..." (64 Bytes)
"Nama Item 18 B\0\0\0..." (64 Bytes)
```

#### Subclass 19 (18_ForceItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 19
"Nama Item 19 A\0\0\0..." (64 Bytes)
"Nama Item 19 B\0\0\0..." (64 Bytes)
```

#### Subclass 20 (19_UnitKeyItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 20
"Nama Item 20 A\0\0\0..." (64 Bytes)
"Nama Item 20 B\0\0\0..." (64 Bytes)
```

#### Subclass 22 (20_BootyItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 22
"Nama Item 22 A\0\0\0..." (64 Bytes)
"Nama Item 22 B\0\0\0..." (64 Bytes)
```

#### Subclass 23 (21_MapItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 23
"Nama Item 23 A\0\0\0..." (64 Bytes)
"Nama Item 23 B\0\0\0..." (64 Bytes)
```

#### Subclass 24 (22_TownItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 24
"Nama Item 24 A\0\0\0..." (64 Bytes)
"Nama Item 24 B\0\0\0..." (64 Bytes)
```

#### Subclass 25 (23_BattleDungeonItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 25
"Nama Item 25 A\0\0\0..." (64 Bytes)
"Nama Item 25 B\0\0\0..." (64 Bytes)
```

#### Subclass 26 (24_AnimusItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 26
"Nama Item 26 A\0\0\0..." (64 Bytes)
"Nama Item 26 B\0\0\0..." (64 Bytes)
```

#### Subclass 27 (25_GuardTowerItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 27
"Nama Item 27 A\0\0\0..." (64 Bytes)
"Nama Item 27 B\0\0\0..." (64 Bytes)
```

#### Subclass 28 (26_TrapItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 28
"Nama Item 28 A\0\0\0..." (64 Bytes)
"Nama Item 28 B\0\0\0..." (64 Bytes)
```

#### Subclass 29 (27_SiegeKitItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 29
"Nama Item 29 A\0\0\0..." (64 Bytes)
"Nama Item 29 B\0\0\0..." (64 Bytes)
```

#### Subclass 30 (28_TicketItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 30
"Nama Item 30 A\0\0\0..." (64 Bytes)
"Nama Item 30 B\0\0\0..." (64 Bytes)
```

#### Subclass 31 (29_EventItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 31
"Nama Item 31 A\0\0\0..." (64 Bytes)
"Nama Item 31 B\0\0\0..." (64 Bytes)
```

#### Subclass 32 (30_RecoveryItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 32
"Nama Item 32 A\0\0\0..." (64 Bytes)
"Nama Item 32 B\0\0\0..." (64 Bytes)
```

#### Subclass 33 (31_BoxItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 33
"Nama Item 33 A\0\0\0..." (64 Bytes)
"Nama Item 33 B\0\0\0..." (64 Bytes)
```

#### Subclass 34 (32_Firecracker)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 34
"Nama Item 34 A\0\0\0..." (64 Bytes)
"Nama Item 34 B\0\0\0..." (64 Bytes)
```

#### Subclass 35 (33_Unmannedminer)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 35
"Nama Item 35 A\0\0\0..." (64 Bytes)
"Nama Item 35 B\0\0\0..." (64 Bytes)
```

#### Subclass 36 (34_RadarItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 36
"Nama Item 36 A\0\0\0..." (64 Bytes)
"Nama Item 36 B\0\0\0..." (64 Bytes)
```

#### Subclass 37 (35_NPCLinkItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 37
"Nama Item 37 A\0\0\0..." (64 Bytes)
"Nama Item 37 B\0\0\0..." (64 Bytes)
```

#### Subclass 38 (36_CouponItem)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 38
"Nama Item 38 A\0\0\0..." (64 Bytes)
"Nama Item 38 B\0\0\0..." (64 Bytes)
```

#### Subclass 39 (37_UnitHead)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 39
"Nama Item 39 A\0\0\0..." (64 Bytes)
"Nama Item 39 B\0\0\0..." (64 Bytes)
```

#### Subclass 40 (38_UnitUpper)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 40
"Nama Item 40 A\0\0\0..." (64 Bytes)
"Nama Item 40 B\0\0\0..." (64 Bytes)
```

#### Subclass 41 (39_UnitLower)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 41
"Nama Item 41 A\0\0\0..." (64 Bytes)
"Nama Item 41 B\0\0\0..." (64 Bytes)
```

#### Subclass 42 (40_UnitArms)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 42
"Nama Item 42 A\0\0\0..." (64 Bytes)
"Nama Item 42 B\0\0\0..." (64 Bytes)
```

#### Subclass 43 (41_UnitShoulder)
```text
[ 2 ]  <-- Jumlah record Nama Subclass 43
"Nama Item 43 A\0\0\0..." (64 Bytes)
"Nama Item 43 B\0\0\0..." (64 Bytes)
```

### BAGIAN 2: TABEL DESKRIPSI ITEM (Subclass 0 s/d 45)

#### Subclass 0 (00_FaceItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 0
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 00_FaceItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 00_FaceItem B...\0"
```

#### Subclass 1 (01_UpperItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 1
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 01_UpperItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 01_UpperItem B...\0"
```

#### Subclass 2 (02_LowerItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 2
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 02_LowerItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 02_LowerItem B...\0"
```

#### Subclass 3 (03_GauntletItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 3
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 03_GauntletItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 03_GauntletItem B...\0"
```

#### Subclass 4 (04_ShoeItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 4
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 04_ShoeItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 04_ShoeItem B...\0"
```

#### Subclass 5 (05_HelmetItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 5
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 05_HelmetItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 05_HelmetItem B...\0"
```

#### Subclass 6 (06_WeaponItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 6
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 06_WeaponItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 06_WeaponItem B...\0"
```

#### Subclass 7 (07_ShieldItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 7
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 07_ShieldItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 07_ShieldItem B...\0"
```

#### Subclass 8 (08_CloakItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 8
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 08_CloakItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 08_CloakItem B...\0"
```

#### Subclass 9 (09_RingItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 9
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 09_RingItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 09_RingItem B...\0"
```

#### Subclass 10 (10_AmuletItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 10
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 10_AmuletItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 10_AmuletItem B...\0"
```

#### Subclass 11 (11_BulletItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 11
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 11_BulletItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 11_BulletItem B...\0"
```

#### Subclass 12 (12_MakeToolItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 12
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 12_MakeToolItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 12_MakeToolItem B...\0"
```

#### Subclass 13 (13_PotionItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 13
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 13_PotionItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 13_PotionItem B...\0"
```

#### Subclass 14 (14_BagItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 14
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 14_BagItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 14_BagItem B...\0"
```

#### Subclass 15 (15_BatteryItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 15
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 15_BatteryItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 15_BatteryItem B...\0"
```

#### Subclass 16 (16_OreItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 16
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 16_OreItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 16_OreItem B...\0"
```

#### Subclass 18 (17_ResourceItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 18
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 17_ResourceItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 17_ResourceItem B...\0"
```

#### Subclass 19 (18_ForceItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 19
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 18_ForceItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 18_ForceItem B...\0"
```

#### Subclass 20 (19_UnitKeyItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 20
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 19_UnitKeyItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 19_UnitKeyItem B...\0"
```

#### Subclass 22 (20_BootyItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 22
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 20_BootyItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 20_BootyItem B...\0"
```

#### Subclass 23 (21_MapItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 23
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 21_MapItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 21_MapItem B...\0"
```

#### Subclass 24 (22_TownItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 24
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 22_TownItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 22_TownItem B...\0"
```

#### Subclass 25 (23_BattleDungeonItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 25
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 23_BattleDungeonItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 23_BattleDungeonItem B...\0"
```

#### Subclass 26 (24_AnimusItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 26
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 24_AnimusItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 24_AnimusItem B...\0"
```

#### Subclass 27 (25_GuardTowerItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 27
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 25_GuardTowerItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 25_GuardTowerItem B...\0"
```

#### Subclass 28 (26_TrapItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 28
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 26_TrapItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 26_TrapItem B...\0"
```

#### Subclass 29 (27_SiegeKitItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 29
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 27_SiegeKitItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 27_SiegeKitItem B...\0"
```

#### Subclass 30 (28_TicketItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 30
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 28_TicketItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 28_TicketItem B...\0"
```

#### Subclass 31 (29_EventItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 31
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 29_EventItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 29_EventItem B...\0"
```

#### Subclass 32 (30_RecoveryItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 32
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 30_RecoveryItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 30_RecoveryItem B...\0"
```

#### Subclass 33 (31_BoxItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 33
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 31_BoxItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 31_BoxItem B...\0"
```

#### Subclass 34 (32_Firecracker)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 34
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 32_Firecracker A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 32_Firecracker B...\0"
```

#### Subclass 35 (33_Unmannedminer)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 35
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 33_Unmannedminer A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 33_Unmannedminer B...\0"
```

#### Subclass 36 (34_RadarItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 36
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 34_RadarItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 34_RadarItem B...\0"
```

#### Subclass 37 (35_NPCLinkItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 37
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 35_NPCLinkItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 35_NPCLinkItem B...\0"
```

#### Subclass 38 (36_CouponItem)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 38
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 36_CouponItem A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 36_CouponItem B...\0"
```

#### Subclass 39 (37_UnitHead)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 39
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 37_UnitHead A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 37_UnitHead B...\0"
```

#### Subclass 40 (38_UnitUpper)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 40
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 38_UnitUpper A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 38_UnitUpper B...\0"
```

#### Subclass 41 (39_UnitLower)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 41
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 39_UnitLower A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 39_UnitLower B...\0"
```

#### Subclass 42 (40_UnitArms)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 42
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 40_UnitArms A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 40_UnitArms B...\0"
```

#### Subclass 43 (41_UnitShoulder)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 43
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 41_UnitShoulder A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 41_UnitShoulder B...\0"
```

#### Subclass 44 (42_UnitBack)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 44
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 42_UnitBack A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 42_UnitBack B...\0"
```

#### Subclass 45 (43_UnitBullet)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 45
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 43_UnitBullet A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 43_UnitBullet B...\0"
```

#### Subclass 46 (44_ItemMakeData)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 46
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 44_ItemMakeData A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 44_ItemMakeData B...\0"
```

#### Subclass 47 (45_ItemCombineData)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 47
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 45_ItemCombineData A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 45_ItemCombineData B...\0"
```

#### Subclass 48 (46_Unk)
```text
[ 2 ]  <-- Jumlah record Deskripsi Subclass 48
Index    Padding   Panjang String     Teks Deskripsi
[ 0 ]    [  0  ]   [     20     ]     "Deskripsi 46_Unk A...\0"
[ 1 ]    [  0  ]   [     20     ]     "Deskripsi 46_Unk B...\0"
```

### BAGIAN 3: TABEL DUNGEON (PENUTUP FILE)
```text
[ 2 ]  <-- Jumlah record Dungeon
Index    Kode Dungeon (64 Bytes)                      Panjang Nama   Nama Dungeon
[ 0 ]    "dun0000\0\0\0..."                           [     16     ] "Gate Cora...\0"
[ 1 ]    "dun0001\0\0\0..."                           [     16     ] "Gate Acc...\0"
```

---
## 5. Skema Kolom dan Tipe Data Per Subclass (00 s/d 45)

### Subclass 00_FaceItem (0decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	Gold	Proc	Kill	StorePr	Exch	Sell	Gro	Store	Desc	IsExist	IsCash	IsTime	UpLvLim	hz
```

---
### Subclass 01_UpperItem (1decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	59
```

---
### Subclass 02_LowerItem (2decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	59
```

---
### Subclass 03_GauntletItem (3decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	59
```

---
### Subclass 04_ShoeItem (4decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	59
```

---
### Subclass 05_HelmetItem (5decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	59
```

---
### Subclass 06_WeaponItem (6decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	dword	stb4	float	dword	dword	dword	dword	byte	bulltype	dword	xeh	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	9	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Description	IsExist	IsCash	IsTime	UpLevelLim	Grade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	AttEffType	ClassGradeLim	Type	SubType	ClassLim	GADst	GAMinAF	GAMaxAF	MAMinAF	MAMaxAF	Property	BulletType	ActiveType	ActiveCodeKey	68	68
```

---
### Subclass 07_ShieldItem (7decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	59
```

---
### Subclass 08_CloakItem (8decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	long	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	dword	word	word	word	word	float	float	float	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StoragePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	ItemGrade	25	Upgrade	27	DurUnit	LevelLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	none	GASpd	EffNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	DefEffType	ClassGradeLim	DefFc	FireTol	WaterTol	SoilTol	WindTol	DefGap	DefFacing	BoostSpd	60
```

---
### Subclass 09_RingItem (9decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	dword	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	word	word	word	word	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLvLim	ItemGrade	25	none	27	none	LvLim	none	none	none	none	none	none	none	none	EffNum	EffCode1	EffCode2	EffCode3	EffCode4	none	none	none	EffUnit1	EffUnit2	EffUnit3	EffUnit4	none	ClassGradeLim	fire	water	soil	wind	none
```

---
### Subclass 10_AmuletItem (10decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	dword	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	word	word	word	word	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLvLim	ItemGrade	25	none	27	none	LvLim	none	none	none	none	none	none	none	none	EffNum	EffCode1	EffCode2	EffCode3	EffCode4	none	none	none	EffUnit1	EffUnit2	EffUnit3	EffUnit4	none	ClassGradeLim	fire	water	soil	wind	none
```

---
### Subclass 11_BulletItem (11decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	byte	byte	byte	byte	float	dword	bttype	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	xeh	dword	effbttype	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Description	IsExist	IsCash	IsTime	UpLvLim	Property	none	none	none	GAAF	DurUnit	BulletType	none	none	none	none	none	none	none	none	none	none	none	EffectIndex	UsePCCash	EffBulletType	none
```

---
### Subclass 12_MakeToolItem (12decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLvLim	none
```

---
### Subclass 13_PotionItem (13decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	stb	dword	dword	dword	xeh	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	IconID	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descripton	IsExist	IsCash	IsTime	UpLevelLim	LevelLim	ActDelay	UseState	ActTarget	TargetEff	DelayType	UseRange	EffCode	EffArea	EffAreaVal	UsePCCash	unkn
```

---
### Subclass 14_BagItem (14decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	hz
```

---
### Subclass 15_BatteryItem (15decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	DurUnit	hz
```

---
### Subclass 16_OreItem (16decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	byte	word	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	MinCRandom	MaxCRandom	none	ProcessPrice	OreList	hz
```

---
### Subclass 17_ResourceItem (17decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	byte	word	float	float	byte	byte	word	float	float	byte	byte	word	float	float	byte	byte	word	float	float	byte	byte	word	float	float	res	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	AncStdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	EffNum	Eff1	none	none	Val1	ValMax1	Eff2	none	none	Val2	ValMax2	Eff3	none	none	Val3	ValMax3	Eff4	none	none	Val4	ValMax4	Eff5	none	none	Val5	ValMax5	resmodule	Efftype1	UIPrint	ItemUiTip	UsePCCash	ItemSerise	hz
```

---
### Subclass 18_ForceItem (18decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	xeh	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	ForceKey	hz
```

---
### Subclass 19_UnitKeyItem (19decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	float	float	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FRAType	MoveRateSpeed	MoveRateSpeed	Height	Width	none	Unit_HP	RepPrice	Head	Upper	Lower	Arms	Shoulders	Back	BulletArms	BulletSho	IsDestroy	IsRepair	hz
```

---
### Subclass 20_BootyItem (20decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Dwscrypt	IsExist	IsCash	IsTime	UpLvLim	hz
```

---
### Subclass 21_MapItem (21decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	string[36]	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	MapCode
```

---
### Subclass 22_TownItem (22decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	string[32]	string[32]	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	MapCode	DummyName	Lv	UsePCCash	hz
```

---
### Subclass 23_BattleDungeonItem (23decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	xeh	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	ISCash	IsTime	UpLvLim	IsQualification	TerminateTime	EndIF	MobID	MobCount	Unk	Dalant	Gold	hz	hz
```

---
### Subclass 24_AnimusItem (24decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descrypt	IsExist	IsCash	IsTime	UpLvLim	hz
```

---
### Subclass 25_GuardTowerItem (25decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	xeh	dword	dword	float	dword	dword	dword	dword	byte	byte	word	dword	dword	xeh	dword	byte	byte	byte	byte	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	dword	hex	hex	hex	xeh	xeh	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	Storeprice	IsExchage	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	Level	MeshID	HitPoint	LvLim	Radius	StartTime	hz	hz	hz	Height	Width	none	AttMin	AttMax	hz	DeFc	fire	water	soil	wind	Speed	NumItem	ItemType1	ItemType2	ItemType3	ItemType4	ItemType5	none	ItemIndex1	ItemIndex2	ItemIndex3	ItemIndex4	ItemIndex5	ItemCode1	ItemCode2	ItemCode3	ItemCode4	ItemCode5	NeedItem1	NeedItem2	NeedItem3	NeedItem4	NeedItem5	AttEff	DefEff	hz
```

---
### Subclass 26_TrapItem (26decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	xeh	dword	byte	byte	word	float	dword	dword	dword	xeh	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	Lv	Mesh	MaxHP	LvLim	ExpertLim	none	GADst	ExpTimeSec	hz	IsUseEffect	EffCode	hz
```

---
### Subclass 27_SiegeKitItem (27decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	byte	byte	dword	byte	byte	byte	byte	byte	byte	byte	byte	float	float	float	float	dword	dword	byte	byte	word	float	float	float	long	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	Grade	hz	Upgrade	hz	DurUnit	LvLim	ExpID1	ExpID2	ExpLim1	ExpLim2	none	none	none	hz	AbilityNum	Eff1Code	Eff2Code	Eff3Code	Eff4Code	none	none	none	Eff1Unit	Eff2Unit	Eff3Unit	Eff4Unit	AttEffType	hz	UsableType	SubType	none	MinDst	MaxDst	GAAF	GACorSpd	hz
```

---
### Subclass 28_TicketItem (28decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	long	byte	string[32]	string[39]	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	LvLim	MapCode	DummyName
```

---
### Subclass 29_EventItem (29decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	hz
```

---
### Subclass 30_RecoveryItem (30decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	MinRec	MaxRec	LvLim	hz
```

---
### Subclass 31_BoxItem (31decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	LvLim	ClassGradeLim	IsUsePCCash	hz
```

---
### Subclass 32_Firecracker (32decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	hz
```

---
### Subclass 33_Unmannedminer (33decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	xeh	byte	byte	word	dword	dword	dword	dword	byte	byte	byte	byte	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	Mesh	Level	LvLim	none	MaxHp	hz	hz	DefFc	Fire	Water	Soil	Wind	DefEffType	hz
```

---
### Subclass 34_RadarItem (34decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	float	dword	dword	float	dword	dword	byte	byte	byte	byte	xeh	xeh	xeh	byte	byte	byte	byte	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	ActDealy	LvLim	IsAbr	EquipSpeed	SuccProb	Duration	NeedItemNum	Item1ID	Item2ID	Item3ID	Item1Code	Item2Code	Item3Code	Need1Num	Need2Num	Need3Num	none	hz
```

---
### Subclass 35_NPCLinkItem (35decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	xeh	byte	byte	byte	byte	byte	byte	byte	byte	byte	byte	word	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	Lv	NPCCode	NPCClass1	NPCClass2	NPCClass3	NPCClass4	NPCClass5	NPCClass6	NPCClass7	NPCClass8	NPCClass9	NPCClass10	none	StoragePart	hz
```

---
### Subclass 36_CouponItem (36decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	CoupItemPart	Discount	Point	StoragePart	Lv	hz
```

---
### Subclass 37_UnitHead (37decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	hz
```

---
### Subclass 38_UnitUpper (38decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	hz
```

---
### Subclass 39_UnitLower (39decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	hz
```

---
### Subclass 40_UnitArms (40decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	float	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	AttackRange	AttackDelay	EffectGroup	GAMinAF	GAMaxAF	WPType	NeedBullet	BackSlt	hz
```

---
### Subclass 41_UnitShoulder (41decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	float	dword	dword	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	AttackRange	AttackDelay	EffectGroup	GAMinAF	GAMaxAF	WPType	NeedBullet	BackSlt	hz
```

---
### Subclass 42_UnitBack (42decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	byte	byte	word	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	GoldPoint	ProcPoint	KillPoint	StorePrice	IsExchange	IsSell	IsGround	IsStore	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	BstCha	BstSpd	BackSlt	none	hz
```

---
### Subclass 43_UnitBullet (43decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
clcode	string[64]	xeh	dword	stb	byte	byte	word	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	byte	stb	byte	word	dword	word	word	word	word	byte	byte	word	dword	dword	dword	dword	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	dword	dword	xeh	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	Model	Icon	Civil	ListID	Money	none	StdPrice	StdPoint	Gold	Proc	Kill	Store	Excha	sell	ground	store	Descript	IsExist	IsCash	IsTime	UpLvLim	FixPart	DefFrame	none	none	DefFc	Fire	Water	Soil	Wind	AttMastery	DefMastery	none	hz	hz	hz	hz	hz	LvLim	ExpertID1	ExpertID2	ExpertLim1	ExpertLim2	none	none	RepPrice	AttEffType	DefEffType	DurUnit	WPType	IsAbr	EffectIndex	hz
```

---
### Subclass 44_ItemMakeData (44decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
dword	dword	clcode	xeh	dword	byte	stb	byte	byte	byte	byte	byte	byte	byte	dword	dword	dword	dword	dword	hex	hex	hex	hex	hex	dword	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
newType	bewIndex	Code	NewModel	Exp	MakeMastery	Civil	NeedNum	NeedType1	NeedType2	NeedType3	NeedType4	NeedType5	none	NeedIndex1	NeedIndex2	NeedIndex3	NeedIndex4	NeedIndex5	NeedCode1	NeedCode2	NeedCode3	NeedCode4	NeedCode5	NeedNum1	NeedNum2	NeedNum3	NeedNum4	NeedNum5	hz
```

---
### Subclass 44_ItemMakeData (ItemMakeData.txt)

**Tipe Kolom (Baris 1)**:
```text
string[64]	dword	string[64]	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	MakeMastery	Civil	Mat1	Dur1	Mat2	Dur2	Mat3	Dur3	Mat4	Dur4	Mat5	Dur5	ItemOut1	PdProp1	ItemOut2	PdProp2	ItemOut3	PdProp3	ItemOut4	PdProp4	ItemOut5	PdProp5	ItemOut6	PdProp6	ItemOut7	PdProp7	ItemOut8	PdProp8	ItemOut9	PdProp9	ItemOut10	PdProp10	ItemOut11	PdProp11	ItemOut12	PdProp12	ItemOut13	PdProp13	ItemOut14	PdProp14	ItemOut15	PdProp15	ItemOut16	PdProp16	ItemOut17	PdProp17	ItemOut18	PdProp18	ItemOut19	PdProp19	ItemOut20	PdProp20	ItemOut21	PdProp21	ItemOut22	PdProp22	ItemOut23	PdProp23	ItemOut24	PdProp24	ItemOut25	PdProp25	ItemOut26	PdProp26	ItemOut27	PdProp27	ItemOut28	PdProp28	ItemOut29	PdProp29	ItemOut30	PdProp30
```

---
### Subclass 45_ItemCombineData (45decrypt.txt)

**Tipe Kolom (Baris 1)**:
```text
dword	dword	dword	clcode	dword	stb	byte	byte	word	dword	byte	byte	byte	byte	byte	byte	word	dword	dword	dword	dword	dword	hex	hex	hex	hex	hex	dword	dword	dword	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
CombineIdx	rtype	rindex	Code	dwFee	Civil	TradeValue	none	none	dwTradeMoney	Num	ID1	ID2	ID3	ID4	ID5	none	Index1	Index2	Index3	Index4	Index5	Code1	Code2	Code3	Code4	Code5	Need1	Need2	Need3	Need4	Need5
```

---
### Subclass 45_ItemCombineData (ItemCombine.txt)

**Tipe Kolom (Baris 1)**:
```text
string[64]	dword	dword	string[64]	dword	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	string[8]	dword	END
```

**Nama Kolom (Baris 2)**:
```text
Code	CombineIdx	dwFee	Civil	TradeValue	dwTradeMoney	Mat1	Dur1	Mat2	Dur2	Mat3	Dur3	Mat4	Dur4	Mat5	Dur5
```

---
## 6. Skema Kolom dan Tipe Data untuk Tabel Tambahan (Extra Tables)

### Tabel Tambahan: 17_ResourceItem/ItemUpgrade.txt

**Tipe Kolom (Baris 1)**:
```text
string[64]	string[64]	dword	float	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	float	float	float	float	float	float	float	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Name	JewelType	JewelValue	Upper	Lower	Gauntlet	Shoes	Helmet	Shield	Meele	Missile	Unit	Cloack	DataEffect	EffUnit	1	2	3	4	5	6	7
```

---
### Tabel Tambahan: 31_BoxItem/BoxItemOut.txt

**Tipe Kolom (Baris 1)**:
```text
string[64]	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	string[8]	dword	dword	END
```

**Nama Kolom (Baris 2)**:
```text
1	2	3	4	5	6	7	8	9	10	11	12	13	14	15	16	17	18	19	20	21	22	23	24	25	26	27	28	29	30	31	32	33	34	35	36	37	38	39	40	41	42	43	44	45	46	47	48	49	50	51	52	53	54	55	56	57	58	59	60	61	62	63	64	65	66	67	68	69	70	71	72	73	74	75	76	77	78	79	80	81	82	83	84	85	86	87	88	89	90	91	92	93	94	95	96	97	98	99	100	101	102	103	104	105	106	107	108	109	110	111	112	113	114	115	116	117	118	119	120	121	122	123	124	125	126	127	128	129	130	131	132	133	134	135	136	137	138	139	140	141	142	143	144	145	146	147	148	149	150	151	152	153	154	155	156	157	158	159	160	161	162	163	164	165	166	167	168	169	170	171	172	173	174	175	176	177	178	179	180	181	182	183	184
```

---
### Tabel Tambahan: 19_UnitKeyItem/UnitFrame.txt

**Tipe Kolom (Baris 1)**:
```text
string[64]	dword	dword	float	float	float	float	float	dword	dword	dword	dword	dword	dword	dword	dword	dword	dword	string[64]	string[64]	string[64]	string[64]	string[64]	string[64]	string[64]	string[64]	END
```

**Nama Kolom (Baris 2)**:
```text
Code	FRAType	Unit_HP	DefGap	DefFacing	MoveRateSpeed	Height	Width	Money	StdPrice	StdPoint	GoldPoint	KillPoint	ProcPoint	StorePrice	RepPrice	IsDestroy	IsRepair	Head	Upper	Lower	Arms	Shoulder	Back	BullaetArms	BulletShould
```

---
### Tabel Tambahan: dungeon.txt

**Tipe Kolom (Baris 1)**:
```text
string[64]	text	END
```

**Nama Kolom (Baris 2)**:
```text
Code	Desc
```

---

## 7. Algoritma Packing Tipe Data Khusus (Odin Engine)

Untuk membuat binary generator yang valid, developer wajib memahami cara mengonversi string khusus (seperti kode item) ke representasi biner 4-byte atau 8-byte. Berikut adalah logikanya:

### A. Client Code Packing (`clcode` - 4 Bytes)
Digunakan untuk mengodekan string seperti `"iwup01"` menjadi biner 4-byte.
1. **Ekstraksi RegEx**: Pisahkan string menggunakan regex `([a-z]+)([0-9]+)` (misal: bagian huruf `"iwup"` dan angka `"01"`).
2. **Karakter Terjemahan**:
   * Map Indeks Karakter (`$array`): `'a'=>0, 'b'=>1, ... 'z'=>25`.
   * Map Pengali Tipe (`$arrays`): `'a'=>4, 'b'=>5, ... 'l'=>15, 'm'=>0, ... 'z'=>13`.
3. **Kalkulasi Byte**:
   * Byte pertama (`out[0]`): `16 * arrays[huruf_pertama] + array[huruf_ketiga]`.
   * Byte kedua (`out[1]`): `array[huruf_keempat]`.
   * Byte ketiga (`out[2]`): Nilai decimal dari hex angka terakhir (misal `"01"` -> `1`).
   * Byte keempat (`out[3]`): Nilai akhir/sisa.
4. **Output**: Di-pack secara little endian `[out[3], out[2], out[1], out[0]]`.

### B. Extended Client Code Packing (`exclcode` - 8 Bytes)
Sama dengan `clcode`, tetapi diawali dengan ID Subclass (tipe item) sepanjang 4 bytes.
* `exclcode = [Subclass ID (int32)] + [clcode (4 bytes)]`.

### C. Hex Packing (`xeh` - 4 Bytes)
Mengubah string hex (misal `"ffffffff"` atau `"ff00"`) menjadi byte.
* Jika string adalah `"-1"`, di-pack sebagai `0xFFFFFFFF`.
* String hex dibalik per byte (Little Endian) sebelum ditulis ke file.

### D. Parameter Parameter Packing (`stb` - 8 Bytes)
Mengonversi string digit parameter (misal `"120"`) ke representasi biner.
* Setiap karakter digit di-padding byte `0x00` di depannya, lalu di-padding null hingga panjang total 8 bytes.
