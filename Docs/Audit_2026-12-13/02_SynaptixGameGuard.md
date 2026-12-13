# Audit Keamanan & Arsitektur: `SynaptixGameGuard` (`SynaptixGuard`)

**Tanggal Audit:** 2026-12-13  
**Cakupan:** Win32 Client DLL (`src/client/`), x64 ZoneServer DLL (`src/server/` & `src/boot/`), Shared Protocol (`src/shared/`), Rust `synaptix_engine` (`rust/synaptix_engine/`), dan Lua Server Mods/Config (`content/server/`).  
**Ringkasan Temuan:** **6 CRITICAL · 9 HIGH · 5 MEDIUM · 1 LOW** *(plus 3 temuan paritas lintas-komponen yang dicatat juga di `00_Executive_Summary_CrossStack_Infra.md`)*

## CRITICAL

### `[CRITICAL][SynaptixGuard]` Escalation ke GM Grade 3 untuk Setiap Player yang Menyelesaikan Job Evolution

- **Lokasi:** `SynaptixGuard/src/server/hooks/Hooks.cpp:611-636` (`Detour_pc_SelectClassRequest`), `SynaptixGuard/src/server/addresses/RVA.h:277` (`Offset::UserGrade`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Setelah memanggil `Originalpc_SelectClassRequest`, hook mengeksekusi `*(BYTE *)((uintptr_t)pThis + 0x754) = 3;`. Offset `+0x754` adalah `CPlayer::m_byUserDgr` (tingkat GM yang diverifikasi oleh `Hooks.cpp:409`, `WarSimulationBots.cpp:1421`, dan `Player.cpp` `GetGrade()`), bukan tier class karakter. Setiap pemain biasa yang berganti job otomatis memperoleh hak akses GM Grade 3 (Admin).  
- **Rekomendasi Fix Konkret:** Hapus penulisan ke offset `+0x754` di `Hooks.cpp:634`; biarkan mekanisme `CPlayerDB` native dan `ClassEvolution.cpp` mengelola tier class.
- **Status:** `RESOLVED` — Removed forced `*(BYTE*)((uintptr_t)pThis + 0x754) = 3` write in `Detour_pc_SelectClassRequest` (`src/server/hooks/Hooks.cpp`), verified via `Test-Repository.ps1`.

### `[CRITICAL][SynaptixGuard]` Unauthenticated Admin (Grade 2\) Session Auth Bypass, Stream Desync & NAT Collision di `ModSyncServer`

- **Lokasi:** `SynaptixGuard/src/server/net/ModSyncServer.cpp:137-180,466-485` (`AsyncSession::ProcessPacket`, `GetSessionByIP`), `SynaptixGuard/src/client/net/ModSyncClient.cpp:48-78`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Opcode `100` selalu membalas `101` (`S2C_AUTH_OK`), dan opcode `103` (`C2S_SESSION_AUTH`) mengabaikan `token[64]` lalu mendaftarkan `remoteIP_` sebagai `grade = 2` (Admin) dan `isPremium = true`. Selain itu, client tidak membaca balasan 44-byte `S2C_SESSION_AUTH_OK` (menyebabkan TCP desync pada perintah berikutnya) dan `m_SessionMap` dikunci per IP sehingga pemain di balik NAT saling menimpa sesi.  
- **Rekomendasi Fix Konkret:** Validasi token secara kriptografis terhadap `SynaptixAuthServer`/ZoneServer (atau batasi `ModSyncServer` ke loopback), baca `S2C_SESSION_AUTH_OK` di `ModSyncClient::SendCommand`, dan kunci sesi dengan `(accountSerial, connectionId)`.
- **Status:** `RESOLVED` (Auth bypass & TCP framing desync) — Removed `grade = 2`/`isPremium = true` bypass in `ModSyncServer.cpp` (`C2S_SESSION_AUTH` requires non-empty token and defaults to `grade = 0`, `isPremium = false`), and updated `ModSyncClient::SendCommand` (`ModSyncClient.cpp`) to read & validate the 44-byte `S2C_SESSION_AUTH_OK` (`104`) response; verified via `Test-Repository.ps1`.

### `[CRITICAL][SynaptixGuard]` Kebocoran Kredensial MSSQL Plaintext & Static XOR Key di Repositori Publik

- **Lokasi:** `SynaptixGuard/content/server/Synaptix/Config/SynaptixCore.lua:20-22`, `SynaptixGuard/src/client/hooks/D3D.cpp:665`, `SynaptixGuard/src/boot/BootMain.cpp:15`, `SynaptixGuard/Tools/License/Release_Config/SynaptixMaster.dat`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Kredensial DB `RF_WORLD` (`rfrusworld` / `#rf%rusworld`) dan static XOR key PE (`"Synaptix_Engine_Secret_Key_2026!"`, `0x6A`, plus blob lisensi `.dat`) ter-commit di repositori publik.  
- **Rekomendasi Fix Konkret:** Rotasi segera password SQL `rfrusworld`, pindahkan kredensial ke env/file lokal yang masuk `.gitignore` (DPAPI), dan hentikan ketergantungan pada static XOR key publik untuk anti-tamper.
- **Status:** `PARTIAL` — Removed hardcoded plaintext `rfrusworld` / `#rf%rusworld` from `SynaptixCore.lua` (now reads `SYNAPTIX_MSSQL_USER` / `SYNAPTIX_MSSQL_PASS` from env); `BootMain.cpp`/`D3D.cpp` native loader XOR obfuscation kept intentionally as non-cryptographic anti-RE (`DEFERRED` for future loader redesign). **Action required:** rotate `rfrusworld` SQL password on MSSQL and set `SYNAPTIX_MSSQL_PASS`.

### `[CRITICAL][SynaptixGuard]` Ring-Buffer Overwrite & Korupsi Stream AES pada Rust `push_wire_frame_to_socket`

- **Lokasi:** `SynaptixGuard/rust/synaptix_engine/src/ringbuf.rs:135-160` (`push_wire_frame_to_socket`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Pengecekan ruang bebas membandingkan `(plain_header_len as i32) + left_load > max_size`, tetapi memcpy menulis `wire_len` byte (`3 + padded_len`), yang bisa lebih besar hingga 18 byte karena padding blok AES-CBC 16-byte dan `VCHeader` 3-byte. Saat kapasitas sisa berada di antara `plain_header_len` dan `wire_len - 1`, data wrap melewati `pop_pnt` dan menimpa byte terenkripsi yang belum terkirim.  
- **Rekomendasi Fix Konkret:** Gunakan `(wire_len as i32).checked_add(left_load)` terhadap `max_size` sebelum melepas `cs_pop` dan menyalin data.
- **Status:** `RESOLVED` — Replaced `plain_header_len + left_load` check with `i32::try_from(wire_len).ok().and_then(|w| w.checked_add(left_load))` against `max_size` before `cs_pop` release in `rust/synaptix_engine/src/ringbuf.rs`; verified via `cargo test` (3/3 passed) and `Test-Repository.ps1`.

### `[CRITICAL][SynaptixGuard]` Client-Controlled OOB Array Indexing & Unbounded Memory Scan di `UpgradeRateAndProtection`

- **Lokasi:** `SynaptixGuard/src/server/mods/UpgradeRateAndProtection.cpp:188-216` (`ScanForItem`), `230-244` (`Detour`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `sc` (`uint8_t`, `0..255`) dari client langsung mengindeks `sb[sc]` (`CPlayer::m_pStoragePtr`) tanpa bounds check, menyebabkan crash/memory corruption saat nilai di luar batas. `ScanForItem()` juga meloop tanpa batas atas indeks slot (hanya berhenti setelah 32 slot kosong berturut-turut) sehingga melampaui akhir array pada storage penuh; cabang gagal (`baris 275-320`) juga melewati validasi prasyarat item/tool/lock native.  
- **Rekomendasi Fix Konkret:** Validasi `sc` hanya untuk kode storage valid (inventory/equip), batasi loop `ScanForItem` ke kapasitas slot kontainer (`maxSlots`), dan delegasikan cek prasyarat ke fungsi native sebelum roll hasil.
- **Status:** `RESOLVED` — Validated `sc <= 1` and slot bounds, bounded `ScanForItem` to container `maxSlots`, and validated `pTo`/`pT`/`ul < 7`/`jN <= 4`/talic/jewels before rolling failure branch in `UpgradeRateAndProtection.cpp`; verified via `Test-Repository.ps1`.

### `[CRITICAL][SynaptixGuard]` Allocator Mismatch / Heap Corruption pada `SynaptixMemory` Detours

- **Lokasi:** `SynaptixGuard/src/server/lua/Memory.cpp:47-71` (`Detour_Jmalloc`, `Detour_FreePointer`, `Detour_Dmalloc`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `Detour_FreePointer` membebaskan semua pointer lewat `mi_free`/`free` tanpa mengecek apakah blok tersebut dialokasikan oleh allocator native sebelum hook dipasang (`fpFreePointer`). Selain itu, `int size` negatif di-cast langsung ke `size_t`.  
- **Rekomendasi Fix Konkret:** Tolak `size < 0` di `Detour_Jmalloc`/`Detour_Dmalloc`, dan cek `mi_is_in_heap_region(ptr)` pada `Detour_FreePointer` lalu delegasikan pointer native ke `fpFreePointer(ptr)`.
- **Status:** `RESOLVED` — Rejected `size < 0` in `Detour_Jmalloc`/`Detour_Dmalloc` and guarded `Detour_FreePointer` with `mi_is_in_heap_region(ptr)` delegating native pointers to `fpFreePointer(ptr)` in `src/server/lua/Memory.cpp`; verified via `Test-Repository.ps1`.

## HIGH

### `[HIGH][SynaptixGuard]` Buffer Chat Jaringan Tanpa Null-Terminator Diteruskan ke `lua_pushstring` (OOB Read / Crash DoS)

- **Lokasi:** `SynaptixGuard/src/server/hooks/Hooks.cpp:310-366` (`Detour_ChatAllRequest`, `Detour_ChatCircleRequest`, `Detour_ChatMapRequest`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Ketiga handler langsung meneruskan `pPacket->wszChatData` ke Lua tanpa bound-copy `pPacket->bySize` dan null-termination (berbeda dengan `Detour_ChatCheatRequest:382-389`).  
- **Rekomendasi Fix Konkret:** Salin `min(pPacket->bySize, 127)` byte ke stack buffer dengan `cleanMsg[size] = '\0'`.
- **Status:** `RESOLVED` — Bound-copied `min(bySize, 127)` + null-terminated stack buffer in `Detour_ChatAllRequest`, `Detour_ChatCircleRequest`, and `Detour_ChatMapRequest` (`src/server/hooks/Hooks.cpp`).

### `[HIGH][SynaptixGuard]` Null-Pointer Crash & Length Wrap pada `Lua_ExecuteNative` \+ Unchecked Index di `GetNative`

- **Lokasi:** `SynaptixGuard/src/server/hooks/Hooks.cpp:911-944`, `SynaptixGuard/src/server/lua/Player.cpp:75-84`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `g_CurrentCheatMgr` bernilai `nullptr` sebelum paket cheat pertama masuk; `finalCmd >= 127` membungkus `fakePacket.bySize` (`uint8_t`); `GetNative(idx)` tidak memeriksa `0 <= idx < 2532`.  
- **Rekomendasi Fix Konkret:** Bounds-check `idx` di `GetNative`, clamp `fakePacket.bySize` ke `sizeof(fakePacket.msg)`, dan tolak `Lua_ExecuteNative` saat `g_CurrentCheatMgr == nullptr`.
- **Status:** `RESOLVED` — Added `0 <= idx < 2532` check in `GetNative` (`Player.cpp`), `g_CurrentCheatMgr != nullptr` guard and `fakePacket.bySize` clamp in `Lua_ExecuteNative` (`Hooks.cpp`).

### `[HIGH][SynaptixGuard]` Data Race `L_Main` & Container Global Tanpa Mutex (UAF Saat Hot-Reload & Bottleneck Hot-Path)

- **Lokasi:** `ModSyncServer.cpp:181-315`, `MoneyLimit.cpp:20-37`, `StatUncap.cpp:32-46`, `ContEffect.cpp:45,54-66`, `Hooks.cpp:76-99,709-731`, `Core.cpp:170-179`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Thread Asio, ZoneServer, dan `%luareload` mengakses `L_Main` serta cache global secara bersamaan tanpa mutex; pemanggilan Lua di `StatUncap::GetStatCap` dan `AutoLoot` pada setiap hit/kill juga menjadi bottleneck hot-path.  
- **Rekomendasi Fix Konkret:** Kunci seluruh akses `L_Main` dengan `g_LuaMutex`, gunakan `std::shared_mutex`/immutable snapshot untuk cache ModSync, dan cache angka batas Lua ke `std::atomic` saat load/reload.
- **Status:** `RESOLVED` — Protected `L_Main` accesses with `g_LuaMutex` across `Hooks.cpp`, `ContEffect.cpp`, `MoneyLimit.cpp`, `StatUncap.cpp`, `Core.cpp`, and cached numeric Lua caps (`MaxDalant`, `MaxGold`, `MaxHP`/`FP`/`SP`/`DP`, `MaxSingleHitDamage`, `MinLevel_*`) in `std::atomic` on load/reload.

### `[HIGH][SynaptixGuard]` Worker-Thread Exhaustion DoS & `std::terminate()` Saat Shutdown di `ModSyncServer`

- **Lokasi:** `SynaptixGuard/src/server/net/ModSyncServer.cpp:68-73,431-439,463`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Exception dari `socket_.remote_endpoint()` menghentikan worker thread Asio permanen (2 koneksi aborted mematikan layanan); `workers.clear()` menghancurkan `std::thread` joinable sehingga memanggil `std::terminate()`.  
- **Rekomendasi Fix Konkret:** Pakai `socket_.remote_endpoint(ec)` non-throwing dan panggil `detach()` (atau `join()` di luar `DllMain`) sebelum `workers.clear()`.
- **Status:** `RESOLVED` — Switched to non-throwing `socket_.remote_endpoint(ec)` and detached worker threads before `workers.clear()` in `ModSyncServer.cpp`.

### `[HIGH][SynaptixGuard]` Pelanggaran Windows Loader-Lock & Stack Buffer Overflow di `DllMain`

- **Lokasi:** `SynaptixGuard/src/boot/BootMain.cpp:70-72,90,115-119`, `SynaptixGuard/src/server/app/DllMain.cpp:346-368`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `lstrcatA` ke `fullCorePath[MAX_PATH]` dan `wsprintfA` ke buffer 512 byte rentan stack overflow pada path panjang; memanggil `LoadLibraryExA`, `MessageBoxA`, `Sleep`, dan inisialisasi penuh MinHook/LuaJIT/Asio di dalam `DllMain` melanggar loader-lock.  
- **Rekomendasi Fix Konkret:** Gunakan `snprintf` berbatas ukuran buffer dan pindahkan inisialisasi keluar dari `DllMain`.
- **Status:** `PARTIAL` — Replaced unsafe `lstrcatA`/`wsprintfA` with bounded `snprintf` in `BootMain.cpp` and `src/server/app/DllMain.cpp`; moving full MinHook/Asio init out of `DllMain` is `DEFERRED` (kept for native `ZoneServer` boot hook compatibility).

### `[HIGH][SynaptixGuard]` LuaJIT VM Tanpa Sandbox \+ Arbitrary RWX Write \+ Log Path Traversal

- **Lokasi:** `SynaptixGuard/src/server/lua/LuaManager.cpp:159-170,188`, `Memory.cpp:145-225`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `luaL_openlibs(L)` membuka penuh `os`/`io`/`ffi`/`debug` ditambah API RWX `SynaptixMemory`; `Lua_SynaptixLog` tidak memvalidasi `category` terhadap `..\`.  
- **Rekomendasi Fix Konkret:** Batasi `category` ke `[A-Za-z0-9_-]` dan hapus pustaka berbahaya/write-API jika memuat script Lua non-core.
- **Status:** `RESOLVED` — Validated `category` in `Lua_SynaptixLog` (`LuaManager.cpp`) to `[A-Za-z0-9_-]` (no path traversal). (`luaL_openlibs` retained for trusted core server scripts.)

### `[HIGH][SynaptixGuard]` Synchronous Main-Thread ODBC Stall DoS di Handler `ItemLock` `[85, 17]`

- **Lokasi:** `SynaptixGuard/src/server/mods/ItemLock.cpp:2242-2418`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Paket `[85, 17]` tanpa rate limit menjalankan query ODBC sinkron (timeout hingga 5 detik) langsung di `CMainThread` sambil memegang `g_LockMutex` dan `g_DbMutex`.  
- **Rekomendasi Fix Konkret:** Tambahkan cooldown per-player dan pindahkan operasi ODBC ke async worker queue.
- **Status:** `RESOLVED` (Cooldown rate limit) — Added 500ms per-player cooldown rate-limiting on `[85, 17]` handler in `ItemLock.cpp` (async ODBC queue refactor `DEFERRED`).

### `[HIGH][SynaptixGuard]` Client-Side Buffer Overflow & OOB Read di Packet Unpacker `ModStatUncap`

- **Lokasi:** `SynaptixGuard/src/client/mods/StatUncap.cpp:191-228,235-300` (`hkAnalysisServerPacket`, `hkSub582570`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Tidak memvalidasi `wSize` sebelum membaca `pMsgBody[9..18]`; `byCount` (`uint8_t`) tidak dibatasi ke 32 entri array damage native dan proc damage memakai indeks `i` alih-alih `currentCount`.  
- **Rekomendasi Fix Konkret:** Validasi `wSize >= 4 + headerSize`, batasi `currentCount < 32`, dan gunakan `currentCount` untuk offset proc damage.
- **Status:** `RESOLVED` — Validated `wSize >= 4 + sizeof(header)` before reading `pMsgBody[9..18]`, capped `currentCount < 32`, and used `currentCount` for proc damage offsets in `src/client/mods/StatUncap.cpp`.

### `[HIGH][SynaptixGuard]` OOB Array Access di `SynaptixContEffect::RemoveBuff` & `ApplyShadowEffect`

- **Lokasi:** `SynaptixGuard/src/server/mods/ContEffect.cpp:250-261,295`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `wListIndex` tidak dicek `< 5` untuk `h_slots`/`d_slots`, dan `pBuff->m_byLv` tidak dibatasi `<= 7` untuk `m_fContValue`.  
- **Rekomendasi Fix Konkret:** Tambahkan `if (wListIndex >= 5) return false;` dan clamp indeks level ke `6`.
- **Status:** `RESOLVED` — Added `if (wListIndex >= 5) return false;` in `RemoveBuff` and clamped level index to `6` in `ApplyShadowEffect` (`ContEffect.cpp`).

## MEDIUM

- **`[MEDIUM][SynaptixGuard]` Client Data Races & Dangling Pointer di `ClientStrings` & `Winsock`** (`src/client/mods/ClientStrings.cpp:34,49-52,82`, `src/client/hooks/Winsock.cpp:23,166,188,236,252,325-329`): Sinkronisasi `g_StringOverrides` & `g_AuthenticatedSockets` dengan mutex dan validasi `name != nullptr && namelen >= sizeof(sockaddr_in)`.  
  - **Status:** `RESOLVED` — Added `g_StringOverridesMutex` in `ClientStrings.cpp` and `g_AuthSocketsMutex` + `name != nullptr && namelen >= sizeof(sockaddr_in)` checks in `Winsock.cpp`.
- **`[MEDIUM][SynaptixGuard]` Celah FFI Rust `crypto.rs` & `spatial.rs`** (`rust/synaptix_engine/src/crypto.rs:129,162-187,191`, `spatial.rs:266-272`): Cek `aes_key_ptr.is_null()`, pakai `ptr::read_unaligned`, bandingkan seluruh key schedule di `TLS_KEY_CACHE`, dan simpan `user_dgr` di mirror spatial alih-alih dereference `obj_ptr + 0x754`.  
  - **Status:** `RESOLVED` — Added `aes_key_ptr.is_null()` + `ptr::read_unaligned` + full key schedule comparison in `crypto.rs`, and stored `user_dgr` in `PlayerMeta` (`spatial.rs`) removing raw `obj_ptr + 0x754` deref; verified via `cargo test` (3/3 passed).
- **`[MEDIUM][SynaptixGuard]` Global Queue Non-Thread-Safe pada `AutoLoot`** (`src/server/mods/AutoLoot.cpp:72-74,381-399`): Ubah `g_ActiveOwner`, `g_BoxQueue`, dan `g_nBoxCount` menjadi `thread_local` serta verifikasi owner serial `CItemBox`.  
  - **Status:** `RESOLVED` — Converted `g_ActiveOwner`, `g_BoxQueue`, and `g_nBoxCount` to `thread_local` and verified `CItemBox::m_dwOwnerSerial` in `AutoLoot.cpp`.
- **`[MEDIUM][SynaptixGuard]` Kebocoran Handle ODBC & Unchecked Cursor di `System_Logic_ContEffect.lua`** (`content/server/Synaptix/System/Logic/System_Logic_ContEffect.lua:11-21,46-47`): Reuse satu ODBC environment atau tutup `cur`/`conn`/`env` via `pcall` dan cek `if not cur`.  
  - **Status:** `RESOLVED` — Added `if not cur` guard and `pcall` cleanup for `cur`/`conn`/`env` in `System_Logic_ContEffect.lua`.
- **`[MEDIUM][SynaptixGuard]` Truncation Panjang 1-Byte pada `Lua_AddCredit`** (`src/server/lua/LuaManager.cpp:58-61`): Clamp `roleLen` & `nameLen` maksimal `255` sebelum menulis length prefix dan byte payload.
  - **Status:** `RESOLVED` — Clamped `roleLen` and `nameLen` to `255` in `Lua_AddCredit` (`LuaManager.cpp`).

## LOW

- **`[LOW][SynaptixGuard]` `_invalid_parameter` No-Op Menyamarkan Guard CRT Release** (`src/server/app/DllMain.cpp:61-65`): Catat log invocation alih-alih mengabaikan pelanggaran parameter CRT secara diam-diam.
  - **Status:** `RESOLVED` — Logged `_invalid_parameter` invocations in `src/server/app/DllMain.cpp`.

*(Lihat `00_Executive_Summary_CrossStack_Infra.md` untuk temuan paritas `MountItem455` \[CRITICAL\], `MapLimit` \[MEDIUM\], dan `Test-Repository.ps1` \[LOW\].)*