# Dev Prompt & Implementation Spec: RF 4.55 `Item.edf`, `NDItem.edf` & `MountItem` Support (`SynaptixGuard` + `ZoneServer`)

> File ini siap dikirim langsung ke Dev sebagai arahan teknis & prompt implementasi.

---

## Prompt Siap Kirim ke Dev

```text
Tolong buatkan Mod/Bridge di SynaptixGuard (dan sinkronisasinya di ZoneServer) agar Client AoP 4.15 (RF_Online.bin) bisa langsung membaca Item.edf dan NDItem.edf format RF 4.55 secara clean, sekaligus menjaga kode item 4.55 tetap asli (termasuk MountItem iveva*/ivevb*/ivevc* seperti Jet Ski) tanpa harus rename kode item.

Referensi codebase & binary sudah lengkap di repo:
1. Reference konversi & struktur biner 4.15 <-> 4.55 yang sudah teruji:
   - Synaptix Studio/crates/synaptix-parser/src/item_version.rs
   - Synaptix Studio/crates/synaptix-parser/src/edf.rs
2. Decompile client & server:
   - Materials/RF ONLINE - EXE (REFF)/Client/RF_Online_415.bin.c
   - Materials/RF ONLINE - EXE (REFF)/Client/RF_Online_455.bin.c
   - Materials/rf455-v0.6.0/rf455-v0.6.0/db/gamedata_rf455.db
3. Sistem Mount & Equipment yang sudah ada di SynaptixGuard:
   - SynaptixGuard/src/client/mods/MountSystem.cpp (Slot 15 Mount)
   - SynaptixGuard/src/client/mods/ItemLock.cpp (CEquipBoard 0..14 + Slot 15)
   - SynaptixGuard/src/client/app/DllMain.cpp

Spesifikasi Teknis yang Harus Diimplementasikan:
A. Client Adapter (SynaptixGuard - ItemFormat455Bridge):
   1. Hook pembacaan/dekripsi EDF untuk `Item.edf` (F1 container) & `NDItem.edf` (stream container).
   2. Deteksi otomatis versi 4.55:
      - `Item.edf`: jumlah tabel F1 >= 47 ATAU tabel index 1 (UpperItem) memiliki row_size == 244.
      - `NDItem.edf`: jumlah tabel stream >= 93.
   3. Untuk `Item.edf` versi 4.55, lakukan transformasi on-the-fly di memori ke layout struct AoP 4.15 sebelum parser asli RF_Online.bin mengalokasi array CItemData (lihat `convert_item_row_455_to_415` di `item_version.rs`):
      - Tabel `1, 2, 3, 4, 5, 7` (Upper, Lower, Gauntlet, Shoe, Helmet, Shield): `244B -> 240B` (buang 4B `Ext455` di akhir).
      - Tabel `8` (CloakItem): `248B -> 244B` (buang 4B `Ext455` di offset 236..240, pertahankan `BoostSpd` & `Reserved#3` di 240..248).
      - Tabel `11` (BulletItem): `240B -> 232B` (buang 8B `Ext455_1..2` di offset 216..224, pertahankan `EffectIndex` & tail di 224..240).
      - Tabel `35` (NPCLinkItem): `212B -> 180B` (`row[..156] + row[160..164] + 10x clamp_u8(u32[164 + k*4]) + 2B pad + row[204..212]`).
      - Tabel `43` (UnitBullet): `252B -> 240B` (buang 12B `Ext455_1..3` di akhir).
      - Tabel ke-47 (`idx == 46`, `0xF12F`, `MountItem`, `204B/row`): JANGAN diteruskan ke loader F1Raw 4.15 — ekstrak ke registry `MountItem` internal `ModMountSystem` di SynaptixGuard, lalu teruskan blok `0xF130` (dipotong max 368B) sebagai `0xF12F` F1Raw milik 4.15.
   4. Untuk `NDItem.edf` versi 4.55:
      - Ekstrak tabel lokal MountItem (`idx >= 92`) ke string map internal `ModMountSystem` (tooltip & nama Mount), dan teruskan 92 tabel standar ke loader `RF_Online.bin`.
   5. Catatan `ItemCombine.edf`: pastikan tetap 124B/row (atau tambahkan adapter `128B -> 124B` jika ingin `ItemCombine.edf` 4.55 mentah juga langsung terbaca).

B. MountItem (`iveva*`, `ivevb*`, `ivevc*`) & ZoneServer Alignment:
   1. Sambungkan registry `MountItem` (`0xF12F`, 204B/row) dari adapter 4.55 ke `ModMountSystem` (Slot 15) agar item `ivev*` (seperti Jet Ski) memakai kode item aslinya tanpa rename ke `ik*`.
   2. Di sisi ZoneServer (4.15): tambahkan loader/tabel `MountItem` (`ivev*`) atau bridge di `SynaptixGuard` server-side agar validasi item, equip Slot 15, `LinkedStuff.dat` (`LLabc10`), `BoxItemOut.dat`, dan `CombineTable2.dat` menerima kode `iveva/b/c*` secara valid.

C. Kriteria Verifikasi:
   1. Client AoP 4.15 + SynaptixGuard bisa boot, login, masuk world, buka NPC/Inventory/Combine memakai `Item.edf` & `NDItem.edf` asli versi 4.55 tanpa crash.
   2. Seluruh armor/weapon/shield/cloak/bullet/NPCLink/UnitBullet 4.55 terbaca dengan ikon, stats, dan deskripsi yang benar.
   3. MountItem (`iveva/b/c*` Jet Ski) bisa di-combine di Hero NPC (resep `CombineTable2.dat`), di-equip ke Slot 15, disinkronkan Lock status-nya (`ItemLock.cpp`), dan berfungsi normal di ZoneServer.
```

---

## Ringkasan Arsitektur (Kenapa Pendekatan Adapter Ini Paling Clean)
1. **Tidak perlu membongkar puluhan hardcoded `sizeof(struct)` di `RF_Online.bin`:** Mengubah `CItemData` 4.15 dari `240B` ke `244B` di semua tempat (`Inventory`, `Equip`, `Shop`, `Trade`, `Bank`, `Auction`, `Craft`, `Tooltip`) sangat rawan bug/offset miss. Dengan **in-memory F1 adapter saat `Item.edf` / `NDItem.edf` di-load**, client tetap memakai struct 4.15 yang 100% stabil sementara file di disk tetap **100% asli versi 4.55**.
2. **Kode Item Tetap Asli (`ivev*`, `*m75`, dll.):** `MountItem` (`0xF12F`) cukup ditangani oleh `ModMountSystem` (`SynaptixGuard`) + `ZoneServer` tanpa mengotori tabel `CloakItem` (`ik*`).
3. **Referensi Konversi Sudah Terbukti 100% Lossless:** `Synaptix Studio/crates/synaptix-parser/src/item_version.rs` (`item_version_test`: 2/2 PASS) sudah memverifikasi seluruh offset byte antara AoP 4.15 dan RF 4.55.
