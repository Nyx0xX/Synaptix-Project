# SYNAPTIX RF ONLINE — DEVELOPER & AI ONBOARDING MASTER BRIEFING

> **Tujuan Dokumen:**  
> Dokumen ini adalah panduan orientasi komprehensif (*onboarding prompt & briefing*) bagi developer baru atau asisten AI yang akan bekerja pada repositori **Synaptix RF Online Project**. Dokumen ini memetakan seluruh versi game, letak file reverse-engineering IDA, arsitektur modul C++, spesifikasi `.aether/Specs`, dan alur kompilasi/deployment.

---

## 1. Identitas Proyek & Versi RF Online

| Properti | Nilai / Spesifikasi | Catatan Teknis |
|---|---|---|
| **Nama Proyek** | **Synaptix Guard & Engine** | Custom security, modern QoL mods, and high-performance server/client extensions. |
| **Versi Target RF** | **RF Online 4.15 (Age of Patron / AoP)** | Protocol `2.2.3.2` / Binary `4.15`. |
| **Arsitektur Client** | **Win32 (x86 32-bit)** | Native DirectX 9 (D3D9), Win32 GDI, `__thiscall` member functions. |
| **Arsitektur Server** | **Windows x64 (64-bit)** | Native ZoneServer 64-bit, `__fastcall` ABI, MinHook detours, LuaJIT 2.1 embedded. |
| **Database Engine** | **Microsoft SQL Server** | Database: `RF_User`, `RF_World`, `RF_Zone`, data source ODBC: `"Synaptix"`. |

---

## 2. Peta Bahan Reverse Engineering & Decompile IDA (`Materials/`)

Jika Anda perlu mencari offset memori baru, menganalisis struktur data game, atau meneliti fungsi internal CCR, gunakan file master decompile berikut:

### A. Client Executables & IDA Dumps
📂 **Lokasi:** `Materials/RF ONLINE - EXE (REFF)/Client/`

* **`RF_Online_415.bin.c` (MASTER REFERENSI KITA — 27 MB):**
  * Decompile C lengkap dari executable client 4.15 yang kita gunakan.
  * *Gunakan file ini untuk mencari vtable GUI, handler paket RX/TX, offset `CPlayer`, fungsi render D3D9, dan `CGUISkillForceQueue`.*
* **`RF_Online_415.bin.asm` (523 MB):** Assembly disassembly lengkap client 4.15.
* **`RF_Online_415.bin.i64`:** Database IDA Pro 64/32-bit client 4.15.
* **`RF_Online_455.bin.c` & `RF_Online_455.bin.i64` (Referensi 4.55):**
  * Binary RF Online 4.55. Digunakan sebagai pembanding bila ingin melihat bagaimana CCR mengimplementasikan fitur pada patch versi di atasnya.
* **`RF_Online_TWbuild.bin.c` & `.i64` (Referensi Taiwan Build):**
  * Binary RF Taiwan build untuk pembanding patch regional.

### B. Server Executables & IDA Dumps (Dengan PDB Symbols!)
📂 **Lokasi:** `Materials/RF ONLINE - EXE (REFF)/Server/ZoneServer/`

* **`ZoneServer_Regular_1_0_x64 (Default).exe.c` (MASTER SERVER — 30 MB):**
  * Decompile C lengkap ZoneServer 64-bit.
* **`ZoneServer_Regular_1_0_x64.pdb` (27 MB):**
  * **File PDB Asli.** Berisi nama simbol fungsi, class, dan tipe data C++ asli dari ZoneServer.
* **`ZoneServer_Regular_1_0_x64 (Default).exe.i64`:** Database IDA Pro x64 ZoneServer.

### C. Library Pihak Ketiga & Tools
📂 **Lokasi:** `Materials/`
* `LuaJIT-2.1/`: Header & library LuaJIT yang di-embed pada ZoneServer dan Client.
* `MinHook_134_lib/`: Library hooking memory x86 & x64.
* `mimalloc-main/`: High-performance memory allocator (dipakai untuk offload dynamic memory di server).
* `edf_converter.py`: Tool ekstraksi/packing tabel EDF client.

---

## 3. Peta Repositori Utama (`SynaptixGuard/`)

Proyek C++ utama berada di dalam folder `SynaptixGuard/` yang dibuka melalui solution file `Synaptix.sln`.

```
SynaptixGuard/
├── Synaptix.sln                     # Visual Studio 2022 Solution
├── src/
│   ├── boot/                        # SynaptixBoot.dll (x64 Server Bootstrapper)
│   ├── client/                      # Synaptix.dll (Win32 x86 Client Mod & Hook)
│   │   ├── hooks/                   # D3D9, Input (WndProc), Winsock, UI hooks
│   │   ├── mods/                    # Fitur Client (Ping, FPS, RightClickBuff, BorderGrade, dll)
│   │   ├── ui/                      # ImGui render layer & overlay
│   │   └── core/                    # ModRegistry, MemoryModule, Logger
│   ├── server/                      # Synaptix-core.dll (x64 ZoneServer Engine Hook)
│   │   ├── hooks/                   # Detour ClientLineAnalysis, DQS, ContEffect, dll
│   │   ├── mods/                    # Fitur Server (AutoLoot, RateUpgrade, RightClickBuff, dll)
│   │   ├── lua/                     # LuaManager, Player, Account, Memory Lua bindings
│   │   ├── nativefix/               # DQSPerformance budget, LogBypass async I/O
│   │   └── addresses/               # RVA.h (Daftar RVA ZoneServer terverifikasi)
│   └── shared/                      # Header Protokol Bersama (x86 & x64)
│       └── protocol/
│           ├── Protocol.h           # Struct paket in-band [17, 110], Control Plane, dll
│           └── ModNames.h           # Konstanta nama modul
├── content/server/                  # Master File Runtime Server (Lua Scripts)
│   └── Synaptix/
│       ├── Mods/                    # Konfigurasi User Lua (e.g. Mod_RightClickBuff.lua)
│       └── System/                  # Engine Bootstrapper Lua (e.g. System_Mod_*.lua)
└── docs/
    ├── features_matrix.html         # DASHBOARD UTAMA: Matriks 39 modul fitur & skor teknis
    ├── protocol.md                  # Spesifikasi paket Control Plane (10005) & In-Band Game
    ├── conventions.md               # Standar penulisan C++, ABI, dan memory alignment
    └── baseline.md                  # Catatan arsitektur & state project
```

---

## 4. Master Spesifikasi Arsitektur (`.aether/Specs/`)

Setiap fitur besar di repositori ini didesain menggunakan **Aether Specification Framework** di folder `.aether/Specs/`.

### Struktur Folder Status Fitur:
1. **`Done - <FeatureName>/` (Fitur Selesai & Live di Server/Client):**
   * `Done - AutoLoot/`: Sistem autoloot langsung ke tas player via packet interception.
   * `Done - Discord RPC Integration/`: Rich Presence status aktif player ke Discord.
   * `Done - Rate Upgrade & Protection/`: Kalkulasi tempa server-side & anti pecah talic via Lua.
   * `Done - Right-Click Remove Buff/`: Pembatalan buff klik-kanan via paket native `[17, 110]`.
2. **`Half Implemented - <FeatureName>/` (Sedang Dikerjakan):**
   * `Half Implemented - BorderGradeIcon/`: Visualisasi grade item D3D9.
3. **`Planned - <FeatureName>/` (Roadmap Masa Depan):**
   * `Planned - Mount System/`, `Planned - Auction House/`, `Planned - BattlePass/`, `Planned - War Simulation Bots/`, dll.

### Format Standar File dalam Setiap Spec:
Bila ingin memahami *kenapa* kode ditulis demikian, baca file-file ini:
* `requirements.md`: User story, use case, dan acceptance criteria.
* `research_reverse_engineering.md`: Bukti riset IDA, alamat RVA, ukuran struct, dan bukti disassembly.
* `design.md`: Arsitektur data, alur paket, state machine, dan diagram interaksi.
* `implementation_plan.md`: Tahapan eksekusi per fase.
* `tasks.md`: Checklist detail task yang telah dikerjakan / tersisa.

---

## 5. Alur Build & Deployment Runtime

### A. Environment Kompilasi
* **IDE / Compiler:** Visual Studio 2022 Community (v143 toolset), MSVC C++17.
* **MSBuild Path:** `D:\Apps\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe`

### B. Perintah Build Terminal (PowerShell)
```powershell
# 1. Compile Client DLL (Win32 x86)
& "D:\Apps\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" "d:\Coding Zone\Synaptix_Project\SynaptixGuard\src\client\Synaptix.Client.vcxproj" /p:Configuration=Release /p:Platform=Win32

# 2. Compile Server DLL (x64)
& "D:\Apps\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" "d:\Coding Zone\Synaptix_Project\SynaptixGuard\src\server\Synaptix.Server.vcxproj" /p:Configuration=Release /p:Platform=x64
```

### C. Lokasi Runtime Game (`RFO_AoP_415/`)
Setelah kompilasi, file DLL di-copy ke folder runtime berikut:
* **Client Target:**  
  `D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\Synaptix\Synaptix.dll`
* **Server Target:**  
  `D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\Synaptix\Bin\Synaptix-core.dll`  
  *(juga di-copy ke `RF_Bin\Synaptix-core.dll` sebagai fallback bootstrap)*
* **Server Lua Scripts:**  
  Master script di `SynaptixGuard\content\server\Synaptix\` di-copy ke:  
  `D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\Synaptix\`

---

## 6. Golden Rules & Perangkap Kritis Reverse Engineering

Saat menambahkan fitur baru atau mengedit kode, developer **WAJIB** mengingat pelajaran arsitektural berikut:

1. **Alignment Memori Struct Paket (`#pragma pack(push, 1)`):**
   * Seluruh struct network packet game CCR dan Control Plane WAJIB menggunakan packing 1-byte. Jika tidak, compiler MSVC akan menyisipkan padding 4-byte/8-byte yang menyebabkan packet corruption dan disconnect.
2. **Perangkap Koordinat GUI Client (`CGUISkillForceQueue` & `CGUIListBoard`):**
   * Dalam client RF Online, icon buff yang tampil di layar dikelola oleh linked-list `CGUIListBoard`.
   * **JANGAN PERNAH** menghitung koordinat icon dengan rumus linear `y + 32 * slot_array`! Ketika ada buff di tengah yang hilang, board akan menggeser (*compact*) sisa buff ke atas.
   * **Gunakan fungsi native:** Panggil `fnGetChild(board, row)` di address `0x005E6560` untuk mendapatkan kontroler icon aktual pada baris `row`.
3. **Siklus Klik Kanan Input WndProc (`WM_RBUTTONDOWN` vs `WM_RBUTTONUP`):**
   * Di RF Online, menahan klik kanan di dunia game memutar kamera (*camera drag*).
   * Bila membuat interaksi klik kanan pada elemen UI (seperti cancel buff), Anda **WAJIB mencegat `WM_RBUTTONDOWN`** dan men-swallow-nya (`return true`), lalu mengeksekusi aksi pada `WM_RBUTTONUP` disertai `ReleaseCapture()`.
   * *Jika hanya mencegat `WM_RBUTTONUP`, engine game sudah terlanjur mengaktifkan mode putar kamera dan kamera akan nyangkut berputar selamanya.*
4. **Server-Authoritative Validation:**
   * Client tidak boleh mengubah status game secara lokal tanpa konfirmasi server.
   * Client hanya mengirim request (misal: opcode `[17, 110]` dengan code buff). Server memvalidasi hak player, rate-limit, lalu memanggil fungsi native server `RemoveSFContEffect` (RVA `0x11B350`), yang secara otomatis akan mengirim paket `[17, 11]` untuk menghapus icon di client dan menyimpan perubahan ke SQL database (`tbl_userinterface`).
5. **Konfigurasi Hot-Reload via Lua:**
   * Semua aturan game (Rate Tempa, Allow Help/Harmful Buff, Rate Limit, Whitelist/Blacklist) tidak boleh di-hardcode di C++.
   * Selalu binding ke Lua state (`LuaManager.cpp`) dan sediakan file konfigurasi di `content/server/Synaptix/Mods/` agar admin server bisa mengubah konfigurasi secara live tanpa mematikan ZoneServer.

---

## 7. Cara Memulai Bekerja (Quickstart Prompt untuk AI / Dev Baru)

Jika Anda meminta AI atau developer lain melanjutkan pengerjaan proyek ini, Anda cukup menyalin instruksi berikut:

> *"Halo! Kamu akan bekerja pada proyek **Synaptix RF Online 4.15 (Age of Patron)**.*  
> *Sebelum menulis kode, silakan baca **`ONBOARDING_DEVELOPER_PROMPT.md`** dan buka **`SynaptixGuard/docs/features_matrix.html`** untuk melihat arsitektur 39 modul yang sudah terpasang.*  
> *Untuk referensi binary & IDA decompile RF 4.15, periksa folder **`Materials/RF ONLINE - EXE (REFF)/`**.*  
> *Bila ingin mengimplementasikan fitur baru, rujuk spesifikasi di **`.aether/Specs/`** dan ikuti arsitektur hooking yang sudah ada di **`SynaptixGuard/src/`**."*
