# Laporan serah terima: pekerjaan Claude di SynaptixClient

Diperbarui 1 Januari 2027. Semua path relatif terhadap folder `SynaptixClient/`.

## Ringkasan
Ada tujuh puluh dua perubahan. Semuanya **sudah terpasang di klien live**. Kode nomor 1 sampai 25 ada di git sejak commit `7cec25c`; nomor 26 sampai 32 sejak `9bb76b7`; nomor 33 sampai 39 sejak `072da5d`, dan perubahan converter sejak `45a2761`. Nomor 40 sampai 42 sejak `353e715`, dan `security/` sejak `2a7c321`. Nomor 43 sampai 72 **belum di-commit**. Aset tidak dilacak git. Nomor 10 juga mengubah `SynaptixZoneServer`.

| # | Perubahan | Folder | Terpasang (WIB) | RunId untuk rollback |
|---|---|---|---|---|
| 1 | Langit dinamis, waktu, cahaya, cuaca, langit Chip War | `_claude_sky_system_drop/` | 23 Des, 08:39 | `20261223_013929` |
| 2 | Warna asli senjata dan cahaya Talic (versi 2) | `_claude_weapon_color_drop/` | 24 Des, 00:36 | `20261223_173017` |
| 3 | Perbaikan normal terbalik pada 1.189 model | `_claude_normals_fix_drop/` | 24 Des, 00:56 | `20261223_175611` |
| 4 | Air, lava, jejak pemain, riak hujan, uap, kabut, debu | `_claude_world_surface_polish_drop/` | 25 Des, 01:14 | `20261224_181427` |
| 5 | Remaster Crag Mine (`resources`) | `_claude_map_remaster_resources_drop/` | 25 Des, 10:16 | `20261225_031624` |
| 6 | Tiga tema UI (v0, v1, v2) | `_claude_ui_redesign_concept_drop/phase0_theme/` | 25 Des, 10:48 | `20261225_034856` |
| 7 | Kaca buram, salju, abu, lava, dan level efek UI | `_claude_ui_redesign_concept_drop/phase0b_glass/` | 25 Des, 11:15 | `20261225_041504` |
| 8 | Panel F11: titik periksa dan koordinat | `_claude_map_remaster_resources_drop/f11_spots/` | 25 Des, 10:51 | `20261225_035143` |
| 9 | HUD dan semua jendela baru | `_claude_ui_redesign_concept_drop/phase1_windows/` | 25 Des, 13:25 | `20261225_062508` |
| 10 | 10 tembok gerbang Crag Mine, klien dan ZoneServer | `_claude_map_remaster_resources_drop/walls/` | 25 Des, 13:34 | `20261225_063041` |
| 11 | Link Board, quickbar, dan tombol baru | `_claude_ui_redesign_concept_drop/phase2_link_board/` | 25 Des, 14:02 | `20261225_070240` |
| 12 | Jendela login tanpa pilihan versi lama | `_claude_ui_redesign_concept_drop/phase2b_login_cleanup/` | 25 Des, 14:11 | `20261225_071105` |
| 13 | Satu teks status login | `_claude_ui_redesign_concept_drop/phase2c_status_text/` | 25 Des, 14:17 | `20261225_071744` |
| 14 | Aura archon dan dewan, skill ras (baru bisa lewat demo) | `_claude_vfx_remaster_drop/` | 25 Des, 16:20 | `20261225_092044` |
| 15 | UI ronde 3 | `_claude_ui_redesign_concept_drop/phase3_upgrade/` | 25 Des, 16:31 | `20261225_093156` |
| 16 | Tebing Crag Mine, aula kering, zoom jauh | `_claude_map_remaster_resources_drop/cliffs/` | 25 Des, 16:40 | `20261225_094044` |
| 17 | Kamera tidak menembus batu, pemain tidak tersangkut di tembok tak terlihat | `_claude_map_remaster_resources_drop/camera_stuck/` | 25 Des, 17:18 | `20261225_101839` |
| 18 | Perekam adegan dan pembuat video tanpa UI | `_claude_scene_recorder_drop/` | 25 Des, 17:34 | `20261225_103449` |
| 19 | Bola cahaya putih (orb) saat MSAA dihilangkan | `_claude_orb_fix_drop/` | 25 Des, 18:35 | `20261225_113459` |
| 20 | Efek Chain Lightning dan Meteor Swarm | `_claude_vfx_forces_drop/` | 25 Des, 18:53 | `20261225_115359` |
| 21 | Ras, map dari server, dan portal (dunia asli, langkah 1) | `_claude_real_world_drop/stage1/` | 25 Des, 19:58 | `20261225_125835` |
| 22 | `gdext`: klien bisa masuk ke server game | `_claude_real_world_drop/gdext_fix/` | 25 Des, 20:33 | `20261225_133312` |
| 23 | Monster dan NPC dari server, dengan model dan nama | `_claude_real_world_drop/actors/` | 25 Des, 21:40 | `20261225_144025` |
| 24 | Efek Frost Nova dan Sand Storm | `_claude_vfx_forces2_drop/` | 26 Des, 06:09 | `20261225_230932` |
| 25 | Efek Blaze Pearl, Raging Wave, Venom, Wind Blast | `_claude_vfx_forces3_drop/` | 26 Des, 06:11 | `20261225_231104` |
| 26 | Sambungan ke server: `gdext` dan inti klien, gelombang 1 | `_claude_core_drop/wave1/` | 31 Des, 19:33 | `20261231_123336` |
| 27 | Layar karakter dan alamat server login | `_claude_ui_lobby_drop/wave1/` | 31 Des, 19:37 | `20261231_123743` |
| 28 | 36 suara di dalam proyek | `_claude_audio_drop/wave1/` | 31 Des, 19:39 | `20261231_123958` |
| 29 | Peta dan gambar hujan tampil di versi rilis | `_claude_map_fixes_drop/wave1/` (set `maps`) | 31 Des, 19:46 | `20261231_194602` |
| 30 | Nomor portal dari tabel server | `_claude_map_fixes_drop/wave1/` (set `portals`) | 31 Des, 19:46 | `20261231_194604` |
| 31 | Monster `bloodvaferrex` dan `bloodkingtweezer` | `_claude_release_drop/monsters3/` | 31 Des, 19:49 | `20261231_194909` |
| 32 | Masuk dari launcher, log jaringan, dan perbaikan kapsul | `_claude_core_drop/wave1b/` | 31 Des, 21:28 | `20261231_142835` |
| 33 | Serangan otomatis, mati dan bangkit, perintah GM, kembali ke layar karakter | `_claude_core_drop/wave1c/` | 1 Jan, 00:23 | `20261231_172306` |
| 34 | Data skill dan force sebagai JSON di dalam paket | `_claude_core_drop/wave1d/` | 1 Jan, 00:23 | `20261231_172357` |
| 35 | UI gelombang 2: teks tajam, menu 7 + 7, Exit, panel GM | `_claude_ui_lobby_drop/wave2/` | 1 Jan, 00:25 | `20261231_172506` |
| 36 | Portal di lantai, satu portal banyak tujuan | `_claude_map_fixes_drop/wave2/` | 1 Jan, 00:25 | `20270101_002535` |
| 37 | Loot di tanah dan memungutnya | `_claude_core_drop/wave1e/` | 1 Jan, 00:52 | `20261231_175241` |
| 38 | Efek portal, efek mati, dan langit lebih tenang | `_claude_vfx_wave2_drop/` | 1 Jan, 00:59 | `20261231_175916` |
| 39 | Tombol `%matchless`, badan mati tidak miring | `_claude_core_drop/wave1f/` | 1 Jan, 01:45 | `20261231_184526` |
| 40 | Login lewat JSON dari launcher, mendekat sebelum menyerang, slot mount, kubus loot lebih kecil | `_claude_core_drop/wave4/package/` | 1 Jan, 09:28 | `20270101_022819` |
| 41 | Jendela karakter 16 slot | `_claude_ui_lobby_drop/wave3/` | 1 Jan, 09:35 | `20270101_023517` |
| 42 | Map besar, nama dan warna NPC, layar mati gelap, loot `X` | `_claude_ui_lobby_drop/wave4/` | 1 Jan, 09:35 | `20270101_023545` |
| 43 | Pindah map lebih mulus | `_claude_release_drop/map_transition/review/` | 1 Jan, 12:27 | `20270101_122731` |
| 44 | Serangan tanpa pukulan kosong, ambil loot dari dekat, tahan `X` dan `Space` | `_claude_core_drop/wave5/package/` | 1 Jan, 12:53 | `20270101_055328` |
| 45 | Peta setengah ukuran dengan legenda, ikon radar, HP di bar target | `_claude_ui_lobby_drop/wave5/` | 1 Jan, 12:58 | `20270101_055843` |
| 46 | Dasar UI: tema per folder, daftar jendela, layanan teks (English) | `_claude_ui_lobby_drop/wave6_base/` | 1 Jan, 13:46 | `20270101_064610` |
| 47 | Nomor chat yang benar, `[2, 11]` dibaca, skill hotbar, frame target | `_claude_core_drop/wave6/p2a/package/` | 1 Jan, 13:59 | `20270101_065937` |
| 48 | Font Fira Sans, hak jendela GM di satu tempat | `_claude_ui_lobby_drop/wave6_font/` | 1 Jan, 14:19 | `20270101_071907` |
| 49 | Level dan HP yang tidak dikirim server disembunyikan, batas 253 byte di chat | `_claude_ui_lobby_drop/wave6_unknown/` | 1 Jan, 14:23 | `20270101_072318` |
| 50 | Slot item dan tooltip dengan data asli, font judul Chakra Petch | `_claude_ui_lobby_drop/wave7/` | 1 Jan, 14:51 | `20270101_075104` |
| 51 | Armor asli untuk karakter sendiri dan pemain lain | `_claude_release_drop/players/` | 1 Jan, 14:52 | `20270101_145213` |
| 52 | Data pemain lain dari server: nama, bangsa, guild, perlengkapan (9 file, termasuk DLL) | `_claude_core_drop/wave6/p2b/package/` | 1 Jan, 14:46 (sebelum 50 dan 51, file tidak bertumpuk) | `20270101_074651` |
| 53 | Jendela tas dan perlengkapan dengan item server, tooltip dengan nilai upgrade | `_claude_ui_lobby_drop/wave8/` | 1 Jan, 15:01 | `20270101_080106` |
| 54 | Tooltip item muncul di game (di 50 dan 53 hanya kotak kosong), special effect, bonus set | `_claude_ui_lobby_drop/wave9/` | 1 Jan, 15:48 | `20270101_084812` |
| 55 | Petunjuk chat Race dan Trade, teks efek item yang singkat | `_claude_ui_lobby_drop/wave10/` | 1 Jan, 16:05 | `20270101_090532` |
| 56 | Pecah dan gabung item, buff, stat, vital, naik level, teks data asli (68 file, termasuk DLL) | `_claude_core_drop/wave6/p2c/package/` | 1 Jan, 16:06 | `20270101_090644` |
| 57 | Jendela party untuk 12 orang | `_claude_ui_lobby_drop/wave11/` | 1 Jan | `20270101_092616` |
| 58 | Data dan permintaan party, 21 dari 21 tes di server lokal (9 file, termasuk DLL) | `_claude_core_drop/wave6/p2d/package/` | 1 Jan, 16:28 | `20270101_092820` |
| 59 | Kartu undangan party di samping, menu klik kanan pemain (7 file) | `_claude_ui_lobby_drop/wave12/` | 1 Jan, 16:35 | `20270101_093522` |
| 60 | Perbaikan satu baris di `party_frame.gd` (pesan error saat start) | `_claude_ui_lobby_drop/wave12b/` | 1 Jan, 16:39 | `20270101_093901` |
| 61 | Baris chat yang diawali `/` tidak lagi terkirim ke chat umum (whisper salah kirim) | `_claude_ui_lobby_drop/wave12c/` | 1 Jan, 17:26 | `20270101_102602` |
| 62 | Blokir yang sama untuk langkah chat di macro, satu aturan di `chat_guard.gd` | `_claude_ui_lobby_drop/wave12d/` | 1 Jan, 17:33 | `20270101_103352` |
| 63 | Bola bantu di badan karakter disembunyikan (2 file) | `_claude_release_drop/body_fix/` | 1 Jan, 16:31 | `20270101_163130` |
| 64 | Rambut dan wajah di bawah helm terbuka (2 file) | `_claude_release_drop/heads_fix/` | 1 Jan, 18:06 | `20270101_180601` |
| 65 | `worn()` dan `weapon_dressed`: data senjata yang dipegang (2 file) | `_claude_release_drop/worn_handover/` | 1 Jan, 18:06 | `20270101_180614` |
| 66 | Level sendiri, talic setelah upgrade, tanda musuh, teks dimuat di belakang (7 file, termasuk DLL) | `_claude_core_drop/wave6/p2d1/package/` | 1 Jan, 18:15 | `20270101_111500` |
| 67 | Whisper, jawaban party per undangan (5 file, termasuk DLL) | `_claude_core_drop/wave6/p2d2/package/` | 1 Jan, 18:27 | `20270101_112713` |
| 68 | Tempat ramai lebih ringan: permukaan digabung, animasi berhenti di luar layar (2 file) | `_claude_release_drop/crowd_lighter/` | 1 Jan, 18:50 | `20270101_185041` |
| 69 | Jendela bantuan, dialog seragam, nama party utuh (8 file, dipasang oleh Synaptix Master) | `_claude_ui_lobby_drop/wave13/` | 1 Jan, 20:11 | `20270101_131144` |
| 70 | Data teman, tombol blokir, kode inti dibagi per sistem (13 file, termasuk DLL) | `_claude_core_drop/wave6/p2f/package/` | 1 Jan, 20:35 | `20270101_133533` |
| 71 | Jendela teman, whisper, Ignore, tombol blokir; jendela berisi data contoh hanya untuk GM (14 file) | `_claude_ui_lobby_drop/wave14/` | 1 Jan, 21:02 | `20270101_140235` |
| 72 | Data trade dua pemain, uang karakter dari server (sebelumnya angka contoh), animus lokal mati untuk pemain (13 file, termasuk DLL) | `_claude_core_drop/wave6/p2g/package/` | 1 Jan, 21:51 | `20270101_145109` |
| 73 | Skill, force, dan buff lewat server (`systems/skills.rs`, `skills_store.gd`, `skills_layer.gd`), `may_show_local()` untuk aksi lokal GM/offline (11 file, termasuk DLL) | `_claude_core_drop/wave6/p2h/package/` | 1 Jan, 22:41 | `20270101_154101` |
| 74 | Jendela trade dua pemain (`trade_window.gd`), ignore list cache, menu pemain (5 file) | `_claude_ui_lobby_drop/wave15/` | 1 Jan, 22:45 | `20270101_154511` |

RunId memakai jam UTC, kecuali nomor 29 sampai 31, 36, dan 43 (WIB). Nomor 3 dan 5 sampai 17 dikerjakan di sesi Claude terpisah. Untuk nomor 6 sampai 16, yang diperiksa ulang adalah hash dan cadangannya; nomor 6, 7, dan 9 juga dilihat sekali di klien live.

## Urutan baca
1. Dokumen ini.
2. `_claude_sky_system_drop/REPORT.md`: rincian langit, hasil tes, biaya GPU, batasan. Gambar di `_claude_sky_system_drop/qa/index.html`.
3. `_claude_weapon_color_drop/REPORT.md`: gambar di `qa/before_after.jpg` dan `qa/mirrored_weapon.jpg`.
4. `_claude_normals_fix_drop/REPORT.md`: gambar di `qa/before_after.jpg`, dan di klien: `_claude_weapon_color_drop/qa/normals_in_client.jpg`.
5. `_claude_sky_system_drop/PLAN_DYNAMIC_SKY.md`: rancangan awal. Bila berbeda dengan `REPORT.md`, yang berlaku `REPORT.md`.
6. `_claude_world_surface_polish_drop/REPORT.md`: rincian nomor 4 dan biaya GPU. Gambar di `qa/after_w2/` dan `qa/after_w5/`.
7. `_claude_map_remaster_resources_drop/REPORT.md`: rincian nomor 5, kecepatan, dan memori. Gambar di `qa/r4/`. Baca juga `COLLISION_DELTA.md` dan `WALL_AUDIT.md`.
8. `_claude_ui_redesign_concept_drop/PLAN_UI_REDESIGN.md`: rancangan UI, bagian 7 untuk nomor 6 dan 7. Mockup di `mockup/index.html`.
9. `_claude_map_remaster_resources_drop/f11_spots/README.md`: cara memakai nomor 8.
10. `_claude_ui_redesign_concept_drop/phase1_windows/STATUS.md`: rincian nomor 9. Gambar di `_claude_ui_redesign_concept_drop/phase1_windows/qa/`.

Daftar file lengkap dengan SHA-256 ada di `APPLY_MANIFEST.json` tiap folder. Untuk model GLB: `_claude_normals_fix_drop/repair/glb_repair_manifest.json`.

## 1. Langit dinamis (44 file: 25 baru, 19 diubah)
**Hasilnya:** langit prosedural dengan siklus siang-malam 100 menit, awan volumetrik, 12 keadaan cuaca, petir, permukaan basah dan salju, langit perang di Crag Mine, serta pemandangan khusus per bioma. Langit Classic RF 4.15 tetap ada lewat `F8`.

**File baru**
| Lokasi | Isi |
|---|---|
| `godot/scripts/world/atmosphere/` (10 file) | Inti sistem. Titik masuknya `atmosphere_director.gd` |
| `godot/scripts/audio/atmosphere_audio.gd` | Suara cuaca dan guntur |
| `godot/scripts/ui/atmosphere_drawer.gd` | Panel langit |
| `godot/shaders/atmosphere/` (7 file) | Shader langit, awan, atap, aurora |
| `godot/shaders/rf_flake.gdshader`, `rf_rain_splash.gdshader` | Salju, debu, abu, cipratan |
| `godot/assets/atmosphere/` (4 file `.res`) | Tekstur noise, hamburan cahaya, dan cuaca |

**File lama yang diubah**
- `godot/project.godot` (hanya shader globals)
- `godot/scripts/core/`: `main_client.gd`, `client_session.gd`, `graphics_settings.gd`
- `godot/scripts/audio/audio_director.gd`
- `godot/scripts/ui/graphics_settings_panel.gd`
- `godot/scripts/world/map/`: `entity_spawner.gd`, `sky_controller.gd`, `weather_controller.gd`
- `godot/shaders/`: `rf_dust_puff`, `rf_foliage_wind`, `rf_lava_surface`, `rf_map_lightmap_detail`, `rf_map_lightmap_detail_clamp`, `rf_map_lightmap_detail_double`, `rf_rain_streak`, `rf_realistic_water`, `rf_terrain_splat`, `rf_water_ripple`

**Kontrol**
| Input | Fungsi |
|---|---|
| `F8` / `Shift+F8` | Ganti langit / buka panel langit |
| `F5` | Di Crag Mine juga memutar gladi langit perang |
| `%sky`, `%time`, `%tod`, `%weather` | Perintah chat, hanya lokal |

**Pintu masuk untuk server** (di `atmosphere_director.gd`, grup `atmosphere`)
- `apply_server_snapshot(snapshot)`: waktu, cuaca, dan perang sekaligus. Tabel field ada di `REPORT.md`, bagian "Server snapshot".
- `set_world_time(day_fraction, day_length_sec, slew)`
- `set_weather_state(state_id, intensity, transition_sec)`
- `set_chip_war_phase(phase, progress, winner_faction)`

Saat sistem prosedural aktif, hanya `atmosphere_director.gd` yang menulis nilai matahari, environment, dan shader atmosfer. Jangan menulis nilai itu dari skrip lain.

## 2. Warna senjata (3 file)
**Hasilnya:** senjata memakai material RF asli di semua level Talic. Mulai +4, cahaya tepi digambar di atasnya, termasuk di tangan kiri. Game mulai dari +0, bukan +6.

- `godot/scripts/core/main_client.gd`
- `godot/scripts/core/client_session.gd`
- `godot/shaders/rf_talic_glow_overlay.gdshader` (baru)

`_gemini_converter_perfection_drop/PATCH_NOTES_MAIN_CLIENT.md` sudah tercakup di sini dengan cara lain. **Jangan diterapkan lagi**, walaupun `REPORT.md` langit masih menyebutnya sebagai langkah berikutnya.

## 3. Normal terbalik (3 file alat, 1.189 GLB)
**Hasilnya:** cahaya jatuh di sisi yang benar pada senjata, armor, mount, booster, monster, dan lainnya.

- `tools/rf_asset_pipeline/binary_readers.py`: normal dibuat searah segitiga
- `tools/rf_asset_pipeline/gltf_writer.py`: bagian cermin dua sisi dipindah ke dalam mesh
- `tools/test_normals.py` (baru): gagal bila ada normal terbalik
- 1.189 GLB diperbaiki di tempat, dan hash dua model di `manifest.json` ikut diperbarui

## 4. Permukaan dunia (18 file: 6 baru, 12 diubah)
**Hasilnya:** air dan lava baru, jejak di belakang pemain yang hilang saat naik ke darat, riak hujan hanya di tempat yang kehujanan, serta uap, kabut, dan debu di titik emitter RF asli. Langit dan pepohonan digambar lebih hemat.

**File baru**
- `godot/scripts/world/atmosphere/fog_vents.gd`
- `godot/shaders/atmosphere/`: `rf_steam_card.gdshader`, `rf_vent_fog.gdshader`, `rf_vent_shape.gdshaderinc`
- `godot/assets/atmosphere/`: `water_waves.res`, `lava_crust.res`

**File lama yang diubah**
- `godot/scripts/world/atmosphere/`: `atmosphere_director.gd`, `atmosphere_presets.gd`, `biome_profiles.gd`
- `godot/scripts/world/map/map_loader.gd`
- `godot/shaders/`: `rf_realistic_water`, `rf_lava_surface`, `rf_water_ripple`, `rf_map_lightmap_detail_double`, `rf_foliage_wind`
- `godot/shaders/atmosphere/`: `rf_atmosphere`, `rf_sky_body`, `rf_wonders`

**Baca ulang file di atas dari disk sebelum menyuntingnya.** Jangan pasang lagi `map_loader.gd`, `rf_realistic_water`, `rf_water_ripple`, atau `rf_map_lightmap_detail_double` dari `_gemini_3fix_drop` dan `_gemini_5fix_drop`, karena akan menghapus pekerjaan ini.

Batas uap: LOW 0, MEDIUM 4, HIGH 8, ULTRA 12, EXTREME 16. Mati di Classic dan Smart Mode. Empat pintu masuk server di atas tidak berubah.

## 5. Remaster Crag Mine (36 file: 34 baru, 2 diubah, 715 MB)
**Hasilnya:** permukaan tebing, tanah, aula inti, gerbang ras, dan terowongan lebih tajam. Bentuk peta tetap. Bila berkas kit hilang atau rusak, klien memakai peta lama.

**File baru**
- `godot/assets/custom_4k/maps/resources/`: tekstur per level, lightmap, `resources.scn`, `remaster.json`
- `godot/scripts/world/map/map_remaster.gd`
- `godot/shaders/`: `rf_map_remaster*`, `rf_map_glow.gdshader`, `rf_map_pebbles.gdshader`

**File lama yang diubah**
- `godot/scripts/world/map/map_loader.gd` (di atas versi nomor 4)
- `godot/scripts/core/graphics_settings.gd`: SSAO mati di HIGH untuk peta remaster, dan mati di semua peta saat Smart Mode aktif dalam Chip War

**Kebutuhan ZoneServer:** satu lantai tak terlihat di bawah jembatan, koordinatnya di `COLLISION_DELTA.md`. Belum ditambahkan di server.

**Belum diputuskan:** ambang gerbang yang menghentikan pemain dan pagar grup C di terowongan. Jangan diubah dulu. Sepuluh tembok gerbang sudah diratakan oleh nomor 10. Isi `walls/README.md` mengoreksi `WALL_AUDIT.md`.

Jangan mengubah atau mengimpor ulang `resources.glb` dan `resources_environment.json`: kit ini dibuat untuk versi yang sekarang.

Memori video di Crag Mine: LOW 444 ke 458 MB, HIGH 577 ke 870 MB, ULTRA 724 ke 1.629 MB, EXTREME 1.257 ke 2.162 MB.

## 6 dan 7. Tema UI, kaca, dan hiasan (1 file, lalu 15 file: 13 baru, 2 diubah)
**Hasilnya:** `F10` berputar dari v0 (perak) ke v1 (salju) ke v2 (abu dan lava). Susunan jendela dan HUD diganti oleh nomor 9.

**File baru**
- `godot/scripts/ui/`: `rf_panel_box.gd`, `ui_blur_effect.gd`, `ui_motes.gd`
- `godot/shaders/`: `ui_panel_glass.gdshader`, `ui_motes.gdshader`
- `godot/assets/ui_fx/`: 8 tekstur `.res`

**File lama yang diubah**
- `godot/scripts/ui/theme_manager.gd` (nomor 6, lalu nomor 7)
- `godot/scripts/ui/graphics_settings_panel.gd` (di atas versi nomor 1): pilihan level efek

**Aturan warna yang berbeda dari standar:** `themes/v0-default-upgraded.md` baris 18 mewarnai sorotan aktif dan badge HUD dengan warna ras. Sekarang warna ras hanya untuk tanda identitas pemain, karena HUD Bellato menjadi penuh emas. Pemilik proyek yang mengeluhkan emasnya. File standar itu belum diubah.

**Emas:** pakai `value_gold` untuk uang, VIP, dan badge tier. Nama lama `accent_gold` sekarang mengikuti warna antarmuka, jadi di v0 hasilnya perak.

**Biaya:** satu blur per frame untuk semua panel, tanpa `hint_screen_texture` per panel. Menurut laporan sesi UI di iGPU AMD, dibanding Low: Medium +0,35 ms, High +0,40 ms, Extreme +0,79 ms. Ultra belum diukur.

## 8. Panel F11 (2 file: 1 baru, 1 diubah)
**Hasilnya:** `F11` punya 40 titik periksa di Crag Mine dan kotak koordinat untuk semua peta. `Shift+F11` pindah ke titik berikutnya. Hanya aktif di build debug.

- Baru: `godot/scripts/world/map/map_spots.gd`
- Diubah: `godot/scripts/world/map/portal_manager.gd`

Saat terhubung ke server, akun tanpa hak GM ditarik balik setelah lompatan lebih dari 10 m.

## 9. HUD dan jendela baru (40 file: 17 baru, 23 diubah)
**Hasilnya:** HUD dan semua jendela mengikuti mockup, dengan bentuk yang sama di v0, v1, dan v2. Jendela Character (`C`) baru. Bar menu bawah diganti 16 tombol kecil. Angka FPS dan jaringan pindah ke Settings, Interface, Developer panel.

**File baru**
- `godot/scripts/ui/kit/`: `rf_kit.gd`, `rf_slot.gd`, `rf_bar.gd`, `rf_switch.gd`. Buat jendela baru dengan `rf_kit.gd`.
- `godot/scripts/ui/windows/`: `character_window.gd`, `animus_frame.gd`, `radar_frame.gd`
- `godot/assets/ui_kit/`: ikon, gambar ras, dan font

**File lama yang diubah**
- `godot/scripts/ui/`: `atmosphere_drawer`, `gameplay_windows`, `graphics_settings_panel`, `hud_shell`, `login_lobby_overlay`, `radar_canvas`, `rf_panel_box`, `theme_manager`
- `godot/scripts/ui/windows/`: 14 jendela yang sudah ada
- `godot/scripts/world/map/portal_manager.gd` (di atas versi nomor 8): tampilannya saja

**Data dari server yang belum diterima klien:** EXP, Attack, Defense, isi tas, surat, dan guild. Bagian itu kosong atau ditandai sebagai contoh.

**Belum termasuk:** Link Board, Gear Set, Premium, dan hotkey baru.

## 10. Tembok gerbang Crag Mine (5 file: 2 baru, 3 diubah)
**Hasilnya:** 10 ujung tembok tak terlihat di gerbang aula diratakan ke rangka gerbang. Klien dan server harus memakai perubahan ini bersama-sama; kalau hanya klien, server menarik pemain balik.

- Klien: `godot/scripts/world/map/wall_edits.gd` (baru) dan `map_loader.gd` (di atas versi nomor 5)
- ZoneServer: `crates/zs-world/src/wall_edits.rs` (baru), `lib.rs`, dan `map_oper.rs`. `synaptix-zoned.exe` dibangun ulang pada 25 Des, 13:34.

Saat dipasang, dua tes di `tools/test_pipeline.py` gagal karena masih mencari kode HUD lama. Sesi UI sudah memperbaruinya dan melaporkan 37 dari 37 lolos. File tes lama ada di `phase1_windows/_backups/test_pipeline/`; kembalikan juga bila nomor 9 dibatalkan.

## 11, 12, dan 13. Link Board, tombol baru, dan login (14, 2, dan 1 file)
**Hasilnya:** 50 link di Link Board (`K`). Quickbar menampilkan baris pertamanya. Susunannya disimpan per karakter di `user://link_board.cfg`, belum di server.

- Baru: `godot/scripts/ui/link_store.gd`, `godot/scripts/ui/windows/link_board_window.gd`
- Diubah: `client_session.gd` dan `main_client.gd` di `core/`, serta 10 file di `godot/scripts/ui/`. Daftarnya di `APPLY_MANIFEST.json`.
- Tombol: `1` sampai `0` baris 1, `F1` sampai `F10` baris 2, `Alt+1` sampai `Alt+0` baris 3. Fungsi lama `F2` sampai `F10` pindah ke `Ctrl+Shift`.
- Login: pilihan versi 100644 dihapus. Klien selalu mengirim 126455. Tugas lanjutannya untuk dev utama ada di `_claude_ui_redesign_concept_drop/phase2b_login_cleanup/PROMPT_DEV_UTAMA.md`.

Masalah buff yang meminta target musuh sudah diperbaiki oleh nomor 15.

## 14. Aura dan skill ras (18 file: 15 baru, 3 diubah)
**Hasilnya:** aura archon dan dewan serta enam skill ras digambar ulang, dengan lima level mutu.

- Baru: `godot/scripts/vfx/` (`rf_effect_player.gd`, `vfx_budget.gd`, `rf_vfx_parts.gd`, `rf_vfx_demo.gd`), `godot/shaders/vfx/`, `godot/assets/custom_4k/vfx/`
- Diubah: `core/graphics_settings.gd`, `core/main_client.gd`, `world/combat_director.gd`
- **Belum tampil dari data server.** Di build debug bisa dilihat lewat chat: `%vfx aura archon`, `%vfx aura war`, `%vfx aura off`.

## 15. UI ronde 3 (29 file: 5 baru, 21 diubah, 3 isinya sama)
**Hasilnya:** perbaikan skill, force, potion, party, chat, dan animus. Rinciannya di `phase3_upgrade/STATUS.md`.

- Potion, buff, dan heal baru berlaku di komputer sendiri. Bridge klien hanya mengirim serangan `[5, x]`, belum permintaan force `[6, 1]`.

## 16. Tebing Crag Mine (10 file: 4 baru, 6 diubah)
**Hasilnya:** bentuk batu baru, aula tetap kering saat badai, dan zoom sampai 1.200 m di build debug (28 m di build rilis). Rinciannya di `cliffs/README.md`.

- Diubah: `resources.scn`, `remaster.json`, `map_remaster.gd`, `rf_map_remaster.gdshaderinc`, `sky_exposure_probe.gd`, `rf_camera_rig.gd`
- Waktu gambar menurut sesi map di iGPU AMD: HIGH naik dari 22–26 ke 28–31 ms, LOW dari 5,5–6,7 ke 7,3–8,8 ms. Diukur sebelum nomor 14 dan 15 terpasang.

## 17. Kamera dan tembok tak terlihat (3 file diubah)
**Hasilnya:** kamera menabrak batu di semua jarak, dan pemain tidak bisa lagi masuk ke kotak tertutup di gerbang inti Crag Mine. Rinciannya di `camera_stuck/README.md`.

- Diubah: `rf_camera_rig.gd`, `map_loader.gd`, `ledge_controller.gd`

## 18. Perekam adegan (8 file: 3 baru, 5 diubah)
**Hasilnya:** `Ctrl+Shift+R` merekam adegan sebagai data. `tools/render_scene.ps1` menggambarnya lagi menjadi MP4 tanpa UI. Rinciannya di `_claude_scene_recorder_drop/README.md`.

- Baru: `godot/scripts/world/scene_tape/` (`scene_tape.gd`, `scene_replay.gd`), `tools/render_scene.ps1`
- Diubah: `core/main_client.gd`, `audio/audio_director.gd`, dan di `vfx/`: `combat_vfx_pool.gd`, `traversal_vfx_pool.gd`, `rf_effect_player.gd`. Semuanya hanya ditambah baris.
- **Efek baru harus memanggil `taped.emit(...)`** seperti fungsi lain di file itu. Tanpa itu, efeknya tidak muncul di video.
- `D:\Apps\SynaptixVideos\_render_project` berisi link ke klien live. Jangan dihapus secara rekursif; lepas link-nya dulu dengan `cmd /c rmdir`.
- Biaya saat merekam: 0,4 sampai 0,7 ms per frame dengan 5 model.

## 19. Bola cahaya putih saat MSAA (2 file diubah)
**Hasilnya:** bola putih di tebing dan tepi tanah Crag Mine hilang pada MSAA 2x dan 4x (EXTREME memakai 4x).

- Penyebab: pada MSAA, nilai antar titik sudut bisa sedikit di bawah nol di tepi segitiga. `pow()` lalu menghasilkan NaN, dan Glow melebarkannya. Baris itu datang bersama tebing (nomor 16).
- Diubah: `godot/shaders/rf_map_remaster.gdshaderinc`, `godot/shaders/atmosphere/rf_vent_shape.gdshaderinc`
- **Shader baru:** batasi dulu nilai varying sebelum masuk `pow()`, `sqrt()`, `log()`, atau pembagian.

## 20. Chain Lightning dan Meteor Swarm (13 file: 8 baru, 5 diubah)
**Hasilnya:** dua force (`9509` dan `920B`) punya efek baru saat dipakai dari hotbar. Efek dasarnya dari `_astra_vfx_drop/`. Rinciannya di `_claude_vfx_forces_drop/REPORT.md`.

- Diubah: `core/main_client.gd`, `world/combat_director.gd`, dan di `vfx/`: `rf_effect_player.gd`, `vfx_budget.gd`, `rf_vfx_demo.gd`
- Damage, jarak, cooldown, dan waktu tidak diubah.
- Saat bermain selalu tampil level 1, karena level force belum sampai ke klien. Level lain: `%vfx force bolt|meteor 1-7`.
- **Perlu keputusan dev:** hotbar selalu mengirim `force_id` 7. Pemain lain baru melihat force yang benar bila klien mengirim baris `Force.dat` yang asli, tetapi itu juga mengubah damage dan cooldown di server.

## 21. Ras, map dari server, dan portal (5 file: 1 baru, 4 diubah)
**Hasilnya:** ras karakter terbaca benar. Setelah masuk lewat server, klien membuka map yang disebut server dan menaruh karakter di posisinya, tanpa boneka latihan. Saat online, portal menunggu jawaban server. Tanpa server tidak ada perubahan. Rinciannya di `_claude_real_world_drop/stage1/README.md`, rencana lengkapnya di `_claude_real_world_drop/PLAN.md`.

- Baru: `godot/scripts/world/map/server_map_table.gd`
- Diubah: `core/client_session.gd`, `core/main_client.gd`, `ui/login_lobby_overlay.gd`, `world/map/portal_manager.gd`
- Diuji di salinan dengan server tiruan: 21 dari 21. Belum dicoba dengan server asli dan belum dilihat di layar.
- **Perlu dev utama (`gdext`):** setelah portal, server menunggu `[3,1]` lagi, dan bridge belum mengirimnya. Sampai itu ada, gerak dan portal berikutnya akan ditolak setelah portal pertama saat online.

## 22. `gdext`: klien bisa masuk ke server game (3 file sumber + DLL)
**Untuk dev utama, karena `gdext/` bagian Anda.** Dua bug ditemukan saat tes dengan server asli:
1. Setelah pilih world, socket ZoneServer tidak pernah dibuka: `take_pending_connect` hanya dijalankan setelah perintah dari game, tidak setelah balasan `[21,8]`. `[1,1]` terkirim ke server login.
2. Tiga slot karakter kosong (`slot_index 0xFF`) ditampilkan sebagai karakter.

- Diubah: `gdext/crates/synaptix-protocol/src/adapter.rs`, `packets.rs`. Baru: `tests/follow_inbound_connect.rs`. DLL debug diganti; DLL release **belum** di-build ulang.
- Diuji: 23 tes lama dan 2 tes baru lolos. Di server asli (mode lisensi dev), dua karakter masuk dunia di posisi dari server. Belum dicoba: jalan kaki dan portal online.
- Masih kurang: klien belum bisa membuat karakter (`[1,10]`), dan `[3,1]` setelah portal. Rinciannya di `gdext_fix/README.md`.

## 23. Monster dan NPC dari server (9 file: 4 baru, 5 diubah)

Klien sekarang membaca pesan monster dan NPC (`[3,16]`, `[3,17]`, `[4,11]`, `[4,12]`, `[4,22]`, `[3,24]`, `[3,25]`) dan memunculkannya dengan model, nama, dan level dari tabel asli (`godot/assets/generated/actor_index.json`, dibuat oleh `tools/build_actor_index.py`). Paling banyak 48 yang terdekat diberi model. `gdext` ditambah di atas perbaikan portal `[3,1]` milik dev server.

Diuji: 31 tes Rust, dan uji Godot dengan pesan tiruan di peta Cora HQ. **Belum diuji dengan server asli.** HP monster masih angka maksimum tabel; ukuran monster belum dibandingkan dengan klien asli.

## 24 dan 25. Enam force elite lagi (10 dan 14 file)
**Hasilnya:** Frost Nova (`9309`), Sand Storm (`9409`), Blaze Pearl (`9208`), Raging Wave (`9308`), Venom (`9408`), dan Wind Blast (`9508`) punya efek baru dari hotbar. Rinciannya di `REPORT.md` tiap folder.

- Diubah: `vfx/forces/force_stage.gd`, `vfx/rf_effect_player.gd`, `vfx/rf_vfx_demo.gd`; nomor 25 juga `world/combat_director.gd`.
- Damage, jarak, cooldown, dan pesan ke server tidak diubah. Belum dites dengan server asli.
- Batasannya sama dengan nomor 20: hotbar selalu mengirim `force_id` 7, dan yang tampil selalu level 1.
- Perintah debug: `%vfx force ice|sand|pearl|wave|venom|wind 1-7`.

## 26, 27, dan 28. Gelombang 1 Track 7 (16, 5, dan 37 file)
Rincian, tes, dan batasannya ada di `REPORT.md` tiap folder. Rencana tim: `_claude_team_hq/END_TO_END_PLAN.md`.
- **26:** isi paket ke server diperbaiki, `[3, 1]` dikirim setelah map dimuat, tas, perlengkapan, force, dan EXP asli dibaca, cuaca server tersambung ke langit. DLL tidak lagi butuh runtime Visual C++. Daftar sinyal untuk UI: `EVENTS_FOR_UI.md`.
- **27:** membuat, menghapus, dan memilih karakter. `PUBLIC_HOST` di `server_address.gd` masih kosong dan harus diisi sebelum rilis.
- **28:** `godot/assets/audio/`, 74 MB. Folder `Snd` asli hanya cadangan di versi debug.
- **Belum diuji:** server sungguhan untuk nomor 26 dan 27, speaker sungguhan untuk nomor 28.

## 29, 30, dan 31. Peta, portal, dan dua monster (2, 1, dan 11 file)
- **29:** nama file peta dicari dengan huruf besar-kecil yang tepat di dalam paket rilis, dan gambar hujan dimuat sebagai aset. Lima peta sudah dicoba di hasil export.
- **30:** 95 dari 98 portal memakai nomor dari tabel server; tiga di `Dungeon00` ditolak dengan pesan. Butuh nomor 26.
- **31:** `mutant` tidak ikut karena kaki depannya terpuntir, dan tidak ada monster server yang memakai modelnya. Papan nama Blood Vafer Rex ada di dalam badan model, sama seperti Vafer Rex asli.
- **Belum diuji:** pindah ke map lain dan monster ini dengan server sungguhan.

## 32. Masuk dari launcher, log jaringan, dan perbaikan kapsul (7 file)
- Dengan argumen `start` dari launcher, klien berhenti di layar karakter. Hanya `--auto-enter` yang masuk sendiri. Masalah pada `DefaultSet.tmp` atau sesi ditampilkan sebagai pesan.
- Log: `user://logs/synaptix_net.log`, tanpa nama akun, password, dan kunci.
- Server mengirim balik gerakan pemain sendiri; dulu itu digambar sebagai kapsul di badan pemain. Sekarang dilewati di `adapter.rs`.
- **Sudah diuji di server live (31 Desember, lewat launcher, sebelum perbaikan kapsul):** login, daftar karakter, membuat dan menghapus karakter, masuk, jalan, dua portal di map yang sama, cuaca, sekitar 7 menit tersambung.
- **Belum diuji di server live:** serangan, loot, pindah ke map lain, dan perbaikan kapsul (baru dengan server tiruan).

## 33 sampai 38. Gelombang 2 Track 7 (11, 6, 20, 2, 2, 8 file)
- **33:** serangan biasa berulang, SP dan HP hanya mengikuti server, pemain mati dan bangkit, daftar perintah GM, kembali ke layar karakter, keluar. Ganti ras dan gender ditutup untuk pemain.
- **34:** `skill_force.json` (65 skill, 88 force) menggantikan pembacaan `SkillForce.edf`. Folder `DataTable` tidak dibaca lagi. Paket ini menambah satu skrip baru, `tools/build_skill_force_data.py`; tidak ada file `tools/` lama yang diubah.
- **35:** UI digambar 1:1 (dulu diperkecil 93,4%). Tombol bawaan ada di dalam klien, jadi `KeyMap*.dat` tidak perlu. Panel GM, cuaca, Travel map, dan Asset browser hanya untuk GM. `R` radar, `M` radar besar, `N` jalan/lari, `Ctrl+N` surat.
- **36:** 58 dari 98 portal dulu melayang. Syarat level dibaca dari tabel server. `Dungeon00` belum punya portal.
- **37:** klik atau `Ctrl+X`. Nama barang dari `item_names_server.json`.
- **38:** kedip langit di LOW, MEDIUM, dan HIGH turun sekitar sepertiga, belum hilang. ULTRA dan EXTREME tidak diubah.
- **Sudah diuji:** server tiruan dan klien live tanpa error. **Belum diuji:** server live dan hasil export.
- **Converter (dipasang dev utama, 1 Januari):** pelindung file remaster, animasi mati di lima badan, `item_names_server.json` (72.846 nama), dan tes menu; 37 dari 37 lolos. Lima badan lama: `_backups_converter_handover/20270101_old_chars/`. Impor Godot sudah dilakukan; cadangannya di `_claude_release_drop/test_build/import_backup_20270101_013834/`.

## 39. Tombol `%matchless` (2 file)
- `%matchless` (dengan konfirmasi) dan `%nomatchless` di panel GM, untuk akun grade 1. Butuh server dari commit `fb9aafa`.
- Karakter yang mati saat berlari atau melompat tidak lagi miring. Diuji dengan server tiruan, belum di server live.

## 40, 41, dan 42. Perbaikan dari tes live keempat (22, 2, dan 44 file)
- **40:** menggantikan `wave2_handover` dan `wave3_gear`; keduanya jangan dipasang. `gdext` sekarang memakai `SynaptixClient/security/`, jadi folder itu harus masuk git sebelum atau bersama nomor 40, tanpa `target/` dan tanpa kunci rahasia. Login JSON baru terpakai setelah launcher diubah; sebelum itu klien tetap membaca file. Mount butuh server dari commit `94b1308`.
- **41:** 5 armor, senjata, perisai, 2 amulet, 2 cincin, 2 peluru, 1 peluru khusus, 1 mount, dan jubah sesuai tata letak A.
- **42:** `M` membuka Map besar di tengah (34 file peta di `assets/generated/maps_native/`), `X` memungut loot (`Ctrl+X` saat mode chat menyala). Ini mengganti tombol di nomor 35 dan 37.
- **Sudah diuji di klien live:** `cargo test` 54 lolos, tes slot 41 lolos, tes UI 10 lolos, tes repo lolos, Godot tanpa jendela tanpa error skrip.
- **Belum diuji:** server live, launcher asli, dan hasil export.
- **Belum selesai:** isi tas masih data contoh, pemain lain tampil sebagai `COLONIST #nomor`, warna musuh dan GM belum aktif, dan skill yang dipilih ke hotbar masih mengirim `skill_id` lama.

## 43. Pindah map lebih mulus (9 file)
- Versi dev utama sebagai dasar, ditambah perbaikan [T7-1]. Karakter ditahan sampai map siap. Dua bug versi dev terbukti dan diperbaiki: karakter tertahan setelah koneksi putus, dan layar hitam dengan input terkunci.
- **Crag Mine, masuk pertama (MEDIUM, median 3 kali):** macet terlama turun dari 5,1 ke sekitar 1 detik, tetapi waktu muat naik dari 7,9 ke 17,4 detik. Tabel lengkap di `REPORT.md` folder itu.
- **Sudah diuji:** tabrakan di tiga map, screenshot MEDIUM dan ULTRA, putus koneksi, dan mati lalu hidup lagi. **Belum diuji:** server live, hasil export, map lain, dan map yang gagal dimuat.

## 44 dan 45. Perbaikan dari tes live kelima (6 dan 6 file)
- **44:** gerakan dan suara pukulan menunggu jawaban server. Loot diambil dari jarak 0,6 m (server mengizinkan 10 m). **45:** 24 ikon; yang datanya belum ada tidak tampil di legenda.
- **Sudah diuji:** 45 cek inti; 19, 41, dan 10 cek UI; 22 cek gabungan di salinan; klien live tanpa error skrip. **Belum diuji:** server live dan hasil export.

## 46. Dasar UI (12 file)
- Tema ada di `scripts/ui/themes/<tema>/theme.json`, teks di `scripts/ui/lang/<bahasa>/lang.json`, jendela didaftarkan di `window_register.gd`. Tampilan pemain tidak berubah.
- **Sudah diuji:** 12 cek teks, 8 cek tema, 22 cek jendela di empat tema, 19 tes repo, klien live tanpa error skrip. **Belum diuji:** server live dan hasil export.

## 47. Chat, hotbar, dan frame target (7 file, termasuk DLL)
- Party memakai 5, guild `[2, 99]`, trade `[2, 20]`. Nomor masuk mengikuti `CHAT_TYPE_*` dan `ANNOUNCE_TYPE_*` di `zs-sim`. `skill_id` mengikuti slot hotbar.
- **Sudah diuji:** 56 tes protokol, 28 cek tanpa jendela, undo di salinan. **Belum diuji:** server mana pun.

## 48. Font Fira Sans (7 file)
- Mengganti Space Grotesk dan font angka dari Windows. Lisensi SIL OFL 1.1, teksnya di `assets/ui_kit/OFL-FiraSans.txt`. Pemasangan pertama (`20270101_071002`) gagal di satu tes repo, dikembalikan, lalu dipasang ulang.
- **Sudah diuji:** teks 14, tema 8, jendela 23, 19 tes repo, klien live tanpa error. **Belum diuji:** hasil export dan server live.

## Hasil pengujian
| Pemeriksaan | Hasil |
|---|---|
| Hash file live | Warna senjata 3 dari 3. Alat normal 3 dari 3. GLB 1.189 dari 1.189 (dicek 24 Des). Tembok 5 dari 5. Remaster 35 dari 36, karena `map_loader.gd` diubah lagi oleh nomor 10. Permukaan dunia 17 dari 18, karena `map_loader.gd` diubah lagi oleh nomor 5 dan 10. Langit 28 dari 44 (dicek sebelum nomor 11). HUD dan jendela 30 dari 40, karena 10 file diubah lagi oleh nomor 11 dan 12. Link Board 12 dari 14, karena sisanya diubah lagi oleh nomor 12 dan 13. Teks status 1 dari 1. Tema UI 0 dari 1, kaca UI 12 dari 15, dan panel F11 1 dari 2, karena sisanya diubah lagi oleh nomor 7 dan 9. Angka-angka ini dari sebelum nomor 14 sampai 16 |
| Nomor 14, 15, dan 16: hash tepat setelah dipasang | 18 dari 18, 29 dari 29, dan 10 dari 10. Semua cadangan cocok |
| Nomor 14, 15, dan 16: klien live | Gambar dari klien sudah dilihat dan tampil benar, termasuk aura di depan tebing. Tanpa error skrip atau shader (laporan ketiga sesi) |
| Nomor 17: hash | 3 dari 3. Hasil tesnya dari laporan sesi map |
| Nomor 18: setelah dipasang | Hash 8 dari 8, cadangan 5 dari 5, klien mulai tanpa error skrip, dan satu potongan rekaman berhasil menjadi MP4 dari klien live |
| Nomor 19 | Rekaman pemilik digambar ulang di salinan, 1080p. EXTREME: 110 dari 126 gambar menjadi 0 dari 126, dan 0 dari 440 saat dicek lebih rapat. HIGH dengan MSAA 2x: 25 dari 126 menjadi 0 dari 126. Setelah dipasang: hash 2 dari 2, cadangan 2 dari 2, klien mulai tanpa error (headless) |
| Nomor 20: setelah dipasang | Hash 13 dari 13, cadangan 5 dari 5, tanpa error skrip atau shader di log. Gambar dari klien live ada di `qa/live.jpg` |
| Tes proyek `tools/test_*.py` | 16 dari 16 lolos |
| Tes runtime langit | 633 dari 633 lolos |
| Tes statis langit | 21 dari 22. `test_live_baseline` gagal karena file yang diubah lagi oleh nomor lain, dan itu wajar |
| 53 map dibuka di jendela Forward+ | Tanpa error skrip atau shader (dites sebelum nomor 2 dan 3 dipasang) |
| Nomor 4: 53 map dimuat dan dibongkar tanpa jendela, di salinan | 0 gagal |
| Nomor 4: klien live setelah dipasang | Mulai tanpa error. Shader air, lava, riak, uap, kabut, dan daun digambar di GPU tanpa error |
| Nomor 5: klien live setelah dipasang | Crag Mine termuat di LOW, HIGH, dan ULTRA tanpa error, dan 8 tes proyek lolos |
| Nomor 5: karakter asli berlari 35 km di 60 rute, di salinan | Tidak pernah jatuh. Rutenya melewati sekitar 45% area yang bisa dijalani |
| Nomor 6 dan 7: klien live setelah dipasang | Ketiga tema tampil di 1600x900 dengan blur menyala, tanpa error skrip atau shader |
| Nomor 9: klien live setelah dipasang | HUD dan 5 jendela dilihat di 1600x900 dalam ketiga tema, tanpa error. Quickbar dan chat tidak tertutup lagi |
| Nomor 9: sekitar 1.240 klik tombol di tiga ras dan tiga rasio layar, di salinan | Tanpa error (laporan sesi UI) |
| Senjata dan model di salinan klien live, dengan GPU | Tampil benar, tanpa error skrip atau shader |

## Belum selesai atau belum diuji
1. **Server:** paket cuaca `[251, 1..4]`, sinyal di `gdext`, dan kelas `AtmosphereSyncBridge` sudah ada, tetapi tidak ada skrip atau scene yang membuat node itu. Jadi cuaca server belum sampai ke langit. `apply_server_snapshot` baru diuji dengan data buatan.
2. **Suara:** campuran suara cuaca belum pernah didengarkan orang.
3. **GPU khusus:** ULTRA dan EXTREME belum diukur di GPU dedicated. Di iGPU AMD, ULTRA menambah sekitar 10 sampai 15 ms.
4. **Target performa:** batas "HIGH ke bawah tidak lebih berat dari Classic" belum tercapai. Diukur dengan nomor 4 di iGPU AMD: HIGH lebih berat 1,7 sampai 3,3 ms di empat adegan. Beban terbesar adalah tanaman dan SSAO.
5. **Posisi matahari** di 16 map diatur manual. Daftarnya di `REPORT.md` langit.
6. **Nomor 4:** belum dicoba bermain dengan server, belum diukur di GPU dedicated, dan tampilan EXTREME belum dilihat.
7. **Nomor 5:** belum dicoba bermain dengan server atau di GPU lain. Kecepatan MEDIUM dan EXTREME belum diukur. Setelah mengganti level grafis, tekstur peta baru berganti saat peta dimuat lagi.
8. **500 pemain berarmor penuh** tidak bisa dimainkan di laptop uji: lebih dari 1 detik per frame, di peta lama juga. Bebannya dari model karakter.
9. **Model:** sekitar 230 bagian kecil punya normal campuran bawaan aset RF dan dibiarkan.
10. **Nomor 9:** login, daftar world dan karakter, tombol Travel, serta preset Ultra dan Extreme belum diuji. Ganti tema dengan `F10` bisa tersendat sekitar 0,2 detik.
11. **Nomor 6 sampai 20:** belum dicoba bermain dengan server atau di GPU lain.
12. **Nomor 14:** belum diuji di tangga dan lereng. Belum ada data server yang menyalakan aura.
13. **Nomor 16:** MEDIUM, EXTREME, dan build rilis belum diuji. Kecepatan setelah nomor 14 sampai 16 terpasang bersama belum diukur.
14. **Efek force dan skill:** 85 dari 88 force asli sudah lengkap dikonversi, tetapi baru delapan yang diremaster dan tampil saat bermain (nomor 20, 24, dan 25). Folder kerjanya `_astra_vfx_drop/`, daftarnya `_astra_vfx_drop/EFFECT_LIST.md`.
15. **Nomor 18:** pemain lain dan keramaian `F5` belum terekam. 4K baru diuji dengan potongan 0,25 detik. Suara ada di video, tetapi belum didengarkan orang.
16. **Nomor 19:** map lain, MEDIUM dengan MSAA, dan FPS saat bermain belum diuji.
17. **Nomor 20:** server asli, dua klien sungguhan, dan beban di Crag Mine atau di level selain HIGH belum diuji.

## Rollback
Tutup Godot dulu. Jalankan dari folder `SynaptixClient`. Nomor 3 tidak bergantung pada nomor 1 dan 2.

**Bila semuanya dibatalkan, urutan amannya: 72, 71, 70, 69, 68, 67, 66, 65, 64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47, 46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 31, 30, 29, 28, 27, 26, 25, 24, 23, 21, 20, 19, 18, 17, 15, 14, 13, 12, 11, 9, 8, 7, 6, 16, 10, 5, 4, 2, 1.** Nomor 32, 30, dan 27 harus dibatalkan sebelum 26, dan 26 sebelum 23. Nomor 28 tidak bergantung pada 26 dan 27. Nomor 3 berdiri sendiri. Nomor 14 dan 16 harus dibatalkan sebelum remaster (5). Nomor 11 sampai 15 harus dibatalkan sebelum warna senjata (2). Nomor 16, 15, dan 14 sebelum langit (1). Nomor 18 harus dibatalkan sebelum 14, 11, 2, dan 1. Nomor 17 sebelum 16, 10, 5, dan 4. Nomor 19 sebelum 16, 5, 4, dan 1. Nomor 20 sebelum 18, 15, 14, 11, 2, dan 1. Nomor 21 harus dibatalkan paling dulu, karena berbagi file dengan paket-paket UI, efek, dan langit. Nomor 22 hanya bisa dibatalkan sesudah 26 (tutup Godot dulu): `_claude_real_world_drop\gdext_fix\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_133312`.

**Peta: tebing (16) dan tembok (10), remaster (5), permukaan dunia (4), warna senjata (2), lalu langit (1).** Nomor 10, 5, dan 4 mengubah `map_loader.gd` yang sama, dan rollback langit menimpa file yang diubah nomor 2, 4, 5, 7, dan 9.

**UI: ronde 3 (15), aura (14), teks status (13), login (12), Link Board (11), jendela (9), kaca (7), lalu tema (6).** Tiap lapisan mengubah file dari lapisan di bawahnya. Nomor 11 sampai 13 juga harus dibatalkan sebelum langit (1). Nomor 9 dan 7 juga harus dibatalkan sebelum langit (1), dan nomor 9 sebelum panel F11 (8).

Bila file sudah disunting orang lain, skrip nomor 5, 8, 10, 14, 16, 17, 18, 19, dan 20 berhenti dan nomor 3 melewatinya, tetapi nomor 1, 2, 4, 6, 7, 9, 11, 12, 13, dan 15 langsung menimpanya.

Tutup game dan `synaptix-zoned` sebelum membatalkan nomor 10. Skripnya juga mengembalikan server versi 13:28, jadi baca `walls/README.md` dulu bila server sudah diubah lagi.

Nomor 74 sampai 33, dari yang terbaru:

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave15\VERIFY_AND_APPLY_ND.ps1 -Rollback -RunId 20270101_154511
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2h\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_154101
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2g\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_145109
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave14\VERIFY_AND_APPLY_ND.ps1 -Rollback -RunId 20270101_140235
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2f\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_133533
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave13\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_131144
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_release_drop\crowd_lighter\INSTALL.ps1 -Rollback 20270101_185041
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2d2\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_112713
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2d1\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_111500
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_release_drop\worn_handover\INSTALL.ps1 -Rollback 20270101_180614
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_release_drop\heads_fix\INSTALL.ps1 -Rollback 20270101_180601
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_release_drop\body_fix\INSTALL.ps1 -Rollback 20270101_163130
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave12d\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_103352
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave12c\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_102602
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave12b\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_093901
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave12\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_093522
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2d\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_092820
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave11\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_092616
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2c\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_090644
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave10\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_090532
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave9\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_084812
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave8\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_080106
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2b\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_074651
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_release_drop\players\INSTALL.ps1 -Rollback 20270101_145213
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave7\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_075104
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave6_unknown\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_072318
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave6_font\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_071907
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2a\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_065937
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave6_base\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_064610
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave5\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_055843
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave5\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_055328
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_release_drop\map_transition\review\INSTALL.ps1 -Rollback 20270101_122731
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave4\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_023545
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave3\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_023517
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave4\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_022819
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave1f\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261231_184526
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_vfx_wave2_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261231_175916
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave1e\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261231_175241
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_map_fixes_drop\wave2\INSTALL.ps1 -Rollback 20270101_002535
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave2\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261231_172506
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave1d\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261231_172357
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave1c\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261231_172306
```

Nomor 32 sampai 26: jalankan skrip di folder masing-masing dengan RunId dari tabel di atas (`VERIFY_AND_APPLY.ps1 -Rollback -RunId <id>`; nomor 29 sampai 31: `INSTALL.ps1 -Rollback <id>`).

Nomor 25 ke bawah:

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_vfx_forces3_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_231104
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_vfx_forces2_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_230932
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_real_world_drop\stage1\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_125835
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_vfx_forces_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_115359
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_orb_fix_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_113459
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_scene_recorder_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_103449
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_map_remaster_resources_drop\camera_stuck\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_101839
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_map_remaster_resources_drop\cliffs\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_094044
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_map_remaster_resources_drop\walls\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_063041
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_map_remaster_resources_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_031624
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_world_surface_polish_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261224_181427
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_weapon_color_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261223_173017
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_sky_system_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261223_013929
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_normals_fix_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261223_175611
```

UI, aura, dan panel F11:

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase3_upgrade\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_093156
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_vfx_remaster_drop\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_092044
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase2c_status_text\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_071744
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase2b_login_cleanup\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_071105
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase2_link_board\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_070240
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase1_windows\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_062508
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase0b_glass\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_041504
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_redesign_concept_drop\phase0_theme\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_034856
```
```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_map_remaster_resources_drop\f11_spots\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20261225_035143
```

- Rollback nomor 1, 2, 4, 6, 7, 9, 11, 12, 13, dan 15 juga menghapus suntingan orang lain yang dibuat sesudahnya di file yang sama. Simpan salinannya dulu.
- Setelah rollback nomor 3, buka editor Godot supaya model diimpor ulang.

## Yang harus dijaga
- **Jangan hapus folder `_backups/`** di semua drop, termasuk di subfolder `phase0_theme`, `phase0b_glass`, `phase1_windows`, ketiga folder `phase2*`, `phase3_upgrade`, `f11_spots`, `walls`, `cliffs`, dan `camera_stuck`. Tanpa git, itu satu-satunya jalan kembali.
- **Jangan pasang atau batalkan `_astra_perfect_pipeline_drop`** tanpa menggabungkan `gltf_writer.py` lebih dulu. File itu akan tertimpa.

## Memasang di komputer lain
Skrip hanya mau memasang bila file di sana sama persis dengan versi sebelum perubahan.

1. **Langit:** `VERIFY_AND_APPLY.ps1 -DryRun`, lalu `-Apply`.
2. **Warna senjata:** skripnya **akan berhenti**, karena versi 2 disiapkan untuk menimpa versi 1. Setelah langit terpasang dan kedua skrip di `core/` belum disunting, salin tiga file dari `_claude_weapon_color_drop/godot/` ke `godot/`.
3. **Normal:** `-DryRun`, lalu `-Apply -Import`. Perlu sekitar 0,5 GB untuk cadangan.
4. **Permukaan dunia:** setelah nomor 1, `-DryRun`, lalu `-Apply`.
5. **Remaster Crag Mine:** setelah nomor 4, `-DryRun`, lalu `-Apply`. Perlu sekitar 1,8 GB ruang kosong.
6. **UI:** setelah nomor 1, pasang `phase0_theme`, lalu `phase0b_glass`.
7. **Panel F11:** setelah nomor 5.
8. **HUD dan jendela:** `phase1_windows`, setelah `phase0b_glass` dan panel F11.
9. **Link Board dan login:** `phase2_link_board`, `phase2b_login_cleanup`, lalu `phase2c_status_text`.
10. **Aura:** `_claude_vfx_remaster_drop`, setelah nomor 9 di daftar ini dan remaster Crag Mine.
11. **UI ronde 3:** `phase3_upgrade`, setelah aura.
12. **Tebing:** `cliffs`, setelah remaster Crag Mine.
13. **Kamera:** `camera_stuck`, setelah tebing.
14. **Perekam adegan:** `_claude_scene_recorder_drop`.
15. **Dunia asli langkah 1:** `_claude_real_world_drop/stage1`, terakhir. Orb dan efek force (nomor 19 dan 20) dipasang sebelumnya.
16. **Monster dan NPC (nomor 23):** `_claude_real_world_drop/actors`, sesudah nomor 21 dan 22.

Lokasi Godot bawaan skrip adalah `D:\Apps\Godot\Godot_v4.8-stable_win64_console.exe`. Ganti dengan `-GodotExe`. Pemasangan di komputer lain belum pernah dicoba.
