# Audit Keamanan & Arsitektur: `SynaptixStudio`

**Tanggal Audit:** 2026-12-13  
**Cakupan:** Rust Parser/Editor untuk RF Online 4.15 & 4.55 (`crates/synaptix-parser/`, `crates/synaptix-sprite/`, `crates/synaptix-core/`), FFI C-ABI, codec `.spr`/`.dds`/`.bmp`, serializer `.edf`/`.dat`.  
**Ringkasan Temuan:** **1 CRITICAL · 3 HIGH · 2 MEDIUM · 1 LOW** *(plus temuan paritas `ItemCombine.edf` 4.55 & `MountItem` schema di `00_Executive_Summary_CrossStack_Infra.md`)*

## CRITICAL

### `[CRITICAL][SynaptixStudio]` Unchecked Null-Pointer Dereference & Unbounded Buffer Write di `unsafe extern "C"` FFI

- **Lokasi:** `SynaptixStudio/crates/synaptix-parser/src/ffi.rs:36-41,129-144,162-176,189-196,213-244,277-284` (`put`, `sp_doc_info`, `sp_table_info`, `sp_col_info`, `sp_read_rows`, `sp_undo`, `sp_redo`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:**  
  1. `sp_doc_info`, `sp_table_info`, `sp_col_info`, `sp_undo`, dan `sp_redo` menulis ke `*out` tanpa mengecek `out.is_null()`, memicu UB/crash langsung bila caller mengirim null pointer.  
  2. `sp_read_rows` menghitung `rows.len() * ncols + 1` tanpa `checked_mul`/`checked_add` (berpotensi overflow `usize`) dan membangun `from_raw_parts_mut(offs, ...)` serta `from_raw_parts_mut(dirty, ...)` tanpa menerima kapasitas buffer caller — ketidakcocokan kapasitas memicu heap buffer overflow.  
  3. `put()` (`ffi.rs:40`) dan `sp_read_rows` (`ffi.rs:231,237`) men-cast panjang buffer langsung ke `i32`/`u32` tanpa cek overflow.  
- **Rekomendasi Fix Konkret:** Tambahkan pengecekan `out.is_null()` di setiap entrypoint FFI; tambahkan parameter `offs_cap` & `dirty_cap` pada `sp_read_rows` dengan `checked_mul`/`checked_add`; gunakan `i32::try_from`/`u32::try_from`.
- **Status:** `RESOLVED` — Ditambahkan null-pointer guard (`out.is_null()`), parameter kapasitas `offs_cap`/`dirty_cap` pada `sp_read_rows`, `checked_mul`/`checked_add`, serta `i32::try_from`/`u32::try_from` di `ffi.rs`; terverifikasi lewat `cargo test --workspace` (`ffi_null_out_pointers_return_error`, `sp_read_rows_checks_nulls_and_capacities`) dan `cargo build --release --package synaptix-studio`.

## HIGH

### `[HIGH][SynaptixStudio]` Integer Overflow & Memory Exhaustion DoS di Parser/Codec `.spr`, `.dds`, dan `.bmp`

- **Lokasi:** `SynaptixStudio/crates/synaptix-sprite/src/format.rs:132-141,268-295,403`, `codec.rs:43,125,142,207-218`, `ops.rs:149,190-194` (`expected_payload_len`, `parse_spr_bytes`, `parse_bmp_bytes`, `decode_rgba`, `encode_full`, `patch_subrect_rgba`, `create_blank_sprite`, `export_png`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:**  
  1. Perkalian/penjumlahan dimensi (`width * height * bpp`, `w * h * 4`, `rx + rw`, `pos + data_size`) tidak menggunakan checked arithmetic. File `.spr`/`.dds`/`.bmp` rusak dengan dimensi besar dapat mengalami wrap-around sehingga melewati cek ukuran payload (memicu OOB slice panic/crash di `texpresso`) atau memicu alokasi multi-gigabyte (OOM abort).  
  2. `parse_spr_bytes` (`format.rs:278`) memanggil `Vec::with_capacity(num_images as usize)` hingga 65.535 entri × 1.024 seksi sebelum memverifikasi sisa byte file mencukupi `num_images * 24`.  
- **Rekomendasi Fix Konkret:** Terapkan batas dimensi tekstur maksimum (mis. `16_384 × 16_384`), ganti seluruh aritmetika dimensi dengan `checked_mul`/`checked_add`, dan batasi `Vec::with_capacity` dengan `(bytes.len() - pos) / 24`.
- **Status:** `RESOLVED` — Diterapkan `MAX_TEXTURE_DIM = 16_384`, `checked_mul`/`checked_add` di `format.rs`/`codec.rs`/`ops.rs`, dan validasi `num_images <= (bytes.len() - pos) / 24` sebelum `Vec::with_capacity` di `parse_spr_bytes`; terverifikasi lewat `cargo test --workspace` (`test_corrupt_spr_huge_num_images_and_overflow_dims_rejected`).

### `[HIGH][SynaptixStudio]` Unbounded Allocation (OOM Abort) pada Serialisasi `NDMap.edf` & Unchecked Arithmetic di Parser `.edf`/`.dat`

- **Lokasi:** `SynaptixStudio/crates/synaptix-parser/src/nested.rs:214,364-366` (`check`, `serialize_ndmap`), `layout.rs:97,106,137,202,221`, `doc.rs:514` (`delete_rows`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `nested::check()` menyetel `limit = usize::MAX` untuk titik minimap/detail `NDMap`, lalu `serialize_ndmap` mengalokasikan `vec![Vec::new(); entries]` dengan `entries = parent_of(t, r) + 1` (hingga `u32::MAX + 1`), memicu OOM abort segera bila indeks parent besar atau korup. `layout.rs` dan `doc.rs:514` juga memakai penjumlahan tanpa `checked_add`.  
- **Rekomendasi Fix Konkret:** Batasi indeks parent `NDMap` di `nested::check()` (mis. terhadap `stored` atau batas keras `65_536`) dan gunakan `checked_add` di `serialize_ndmap`, `layout.rs`, serta `doc.rs:514`.
- **Status:** `RESOLVED` — Dibatasi indeks parent `NDMap` di `nested::check()` pada `MAX_NDMAP_ENTRIES = 65_536`, serta diterapkan `checked_add` di `serialize_ndmap`, `layout.rs`, dan `doc.rs::delete_rows`; terverifikasi lewat `cargo test --workspace` (`check_rejects_out_of_range_ndmap_parent`).

### `[HIGH][SynaptixStudio]` Silent Data Corruption Saat Menyimpan `Map.edf` dan `.dds` Bermipmap

- **Lokasi:** `SynaptixStudio/crates/synaptix-parser/src/nested.rs:242-251` (`write_minimap`), `SynaptixStudio/crates/synaptix-sprite/src/format.rs:493-507` (`SpriteDocument::save_to`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:**  
  1. `write_minimap` memperbarui jumlah titik 32-bit (`g.len() as u32`) namun menulis byte count penutup `row[17]` dari data lama tanpa pembaruan serta tanpa cek overflow `g.len() <= u8::MAX` / `data.len() <= u16::MAX`, menghasilkan `Map.edf` yang tidak konsisten.  
  2. `SpriteDocument::save_to` untuk `.dds` berdimensi tetap menempelkan `trailing_mips` lama (mip level 1..N) di belakang mip0 baru yang sudah diedit, sehingga tekstur kembali ke gambar lama saat di-zoom out di dalam game.  
- **Rekomendasi Fix Konkret:** Validasi `g.len() <= u8::MAX` & `data.len() <= u16::MAX` lalu tulis `g.len() as u8` pada `write_minimap`; regenerasi mipmap atau bersihkan `trailing_mips` beserta flag mipmap di header DDS saat `entry.dirty` bernilai true.
- **Status:** `RESOLVED` — `write_minimap` kini memvalidasi `row.len() >= 18`, `data.len() <= u16::MAX`, dan menulis `g.len().min(u8::MAX) as u8` untuk `PointCountByte`; `SpriteDocument::save_to` tidak lagi menempelkan `trailing_mips` saat `entry.dirty == true`; terverifikasi lewat `cargo test --workspace` (`test_dds_save_to_drops_trailing_mips_when_dirty`, `aop_client_49_edfs_open_typed_and_byte_exact`).

## MEDIUM

### `[MEDIUM][SynaptixStudio]` Flag Header DDS Salah untuk Format Uncompressed

- **Lokasi:** `SynaptixStudio/crates/synaptix-sprite/src/ops.rs:20-25` (`build_dds_header`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Cabang `if` dan `else` sama-sama mengisi `0x0008_1007` (`DDSD_LINEARSIZE`), padahal format uncompressed (`A8R8G8B8`, `R8G8B8`, `R5G6B5`, dll.) mensyaratkan `DDSD_PITCH` (`0x0000_100F`) dengan `width * bpp` pada `dwPitchOrLinearSize`.  
- **Rekomendasi Fix Konkret:** Gunakan `0x0000_100F` dan row pitch `width * bpp` saat `format.block_size().is_none()`.
- **Status:** `RESOLVED` — `build_dds_header` kini menyetel `0x0000_100F` (`DDSD_PITCH`) dan `width.checked_mul(bpp)` untuk format uncompressed; terverifikasi lewat `cargo test --workspace` (`test_uncompressed_dds_header_flags_and_pitch`).

### `[MEDIUM][SynaptixStudio]` Unbounded Recursion di Formula Parser & Unchecked `next_power_of_two` di Atlas Patcher

- **Lokasi:** `SynaptixStudio/crates/synaptix-parser/src/formula.rs:228-337`, `SynaptixStudio/crates/synaptix-sprite/src/item_atlas.rs:362-363,397-400` (`patch_item_icons`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `formula::Parser` tanpa batas kedalaman rekursi rentan stack overflow pada ekspresi ber-kurung dalam; `t_slot.y + cell_size` dan `needed_h.next_power_of_two()` di `item_atlas.rs` dapat overflow/panic pada `icon_id` besar.  
- **Rekomendasi Fix Konkret:** Batasi kedalaman rekursi parser (mis. 64); gunakan `checked_add`, `checked_next_power_of_two()`, dan batas tinggi atlas maksimum (mis. `16_384`).
- **Status:** `RESOLVED` — `formula::Parser` dibatasi `MAX_FORMULA_DEPTH = 64` di `cmp()`/`unary()`, dan `item_atlas.rs` memakai `checked_add` serta `checked_next_power_of_two() <= MAX_TEXTURE_DIM`; terverifikasi lewat `cargo test --workspace` (`deeply_nested_formula_returns_err_without_overflow`).

## LOW

- **`[LOW][SynaptixStudio]` Digest Dev-Bypass Lemah (FNV-1a) & Hardcoded Local Dev Path** (`crates/synaptix-core/src/license.rs:11,237-244`, `crates/synaptix-parser/src/item_importer.rs:109-110`): Pindahkan dev bypass ke compile-time feature flag non-release (atau token Ed25519) dan hapus path lokal `D:\Coding Zone\...`.
  - **Status:** `RESOLVED` — `DEV_AUTH_DIGEST` dan cek FNV-1a di `verify_dev_code` digate dengan `#[cfg(debug_assertions)]` (build release selalu mengembalikan `false`), dan `DEFAULT_BASE_ITEM_SPR_FALLBACK` (`D:\Coding Zone\...`) dihapus dari `item_importer.rs`; terverifikasi lewat `cargo test --workspace` & `cargo build --release --package synaptix-studio`.

*(Lihat juga `00_Executive_Summary_CrossStack_Infra.md` untuk temuan paritas RF 4.55 `ItemCombine.edf` \[HIGH\] dan schema `MountItem` \[LOW\].)*