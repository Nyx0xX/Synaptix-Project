#pragma once
#include <windows.h>
#include <stdint.h>
#include <vector>

// =========================================================
// ISynaptixExtension (Blueprint)
// =========================================================
// Semua modul fitur, bug fix, dan optimasi WAJIB mewarisi kelas ini.
// Memaksa arsitektur rapi (Clean Code) tanpa spaghetti logic.

class ISynaptixExtension {
public:
    virtual ~ISynaptixExtension() = default;
    
    // Memberikan label nama kepada log konsol
    virtual const char* GetName() = 0;
    
    // Logika Hook/Patch dijalankan di sini
    virtual void Install(uintptr_t baseAddress) = 0;
};

// =========================================================
// Modul Controller Utama (Bootstrapper C++)
// =========================================================
class SynaptixExtension {
public:
    // Mendaftarkan, memuat, dan memasang seluruh Ekstensi yang ada.
    static void InstallAll();
};
