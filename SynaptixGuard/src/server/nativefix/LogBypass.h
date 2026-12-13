#pragma once
#include "core/Extension.h"

// =========================================================
// DISK I/O OPTIMIZER: Async Log Bypass
// =========================================================
// Mengalihkan rutinitas Synchronous CLogFile Native yang lambat, 
// memaksanya menggunakan jalur Async Logger Synaptix di background.

class Opt_LogBypass : public ISynaptixExtension {
public:
    const char* GetName() override { return "Async Log Bypass"; }
    void Install(uintptr_t baseAddr) override;

private:
    static void __fastcall Detour_LogInternal(void *pThis, const char *szFileName, const char *szLog, int iLen);
    static void __fastcall Detour_CLogFile_Write(void *pThis, const char *fmt, ...);
};
