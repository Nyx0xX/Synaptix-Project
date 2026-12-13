#include "nativefix/LogBypass.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include "core/Core.h"
#include <windows.h>
#include <stdio.h>

typedef void(__fastcall *tLogInternal)(void *pThis, const char *szFileName, const char *szLog, int iLen);
static tLogInternal Original_LogInternal = nullptr;

typedef void(__fastcall *tCLogFile_Write)(void *pThis, const char *fmt, ...);
static tCLogFile_Write Original_CLogFile_Write = nullptr;


void __fastcall Opt_LogBypass::Detour_LogInternal(void *pThis, const char *szFileName, const char *szLog, int iLen) {
    // 1. Send to Modern Logger (Backend Hook)
    SynaptixLogger::AsyncLog(szLog, szFileName); // Pass FileName if available
    // 2. Return VOID (Skip Native Logic)
}

void __fastcall Opt_LogBypass::Detour_CLogFile_Write(void *pThis, const char *fmt, ...) {
    if (!pThis) return;

    // 1. Read FileName from Offset 0 (CLogFile->m_szFileName)
    char *originalFileName = (char *)pThis;
    if (!originalFileName || originalFileName[0] == '\0') return;

    // 2. Format Message
    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    // 3. Send to Async Logger
    SynaptixLogger::AsyncLog(buffer, originalFileName);
    // 4. Bypass Native 
}

void Opt_LogBypass::Install(uintptr_t baseAddr) {
    // 0. Initialize Multi-File Worker Thread
    SynaptixLogger::Init();

    if (RVA::AsyncLogger_LogInternal == 0) {
        SynaptixLog("[Extension] SKIPPED: 'Async Log Bypass' missing RVA for AsyncLogger.");
    } else {
        if (MH_CreateHook((LPVOID)(baseAddr + RVA::AsyncLogger_LogInternal), &Detour_LogInternal, (LPVOID *)&Original_LogInternal) == MH_OK) {
            MH_EnableHook((LPVOID)(baseAddr + RVA::AsyncLogger_LogInternal));
        }
    }

    if (RVA::CLogFile_Write == 0) {
        SynaptixLog("[Extension] SKIPPED: 'Async Log Bypass' missing RVA for CLogFile.");
    } else {
        if (MH_CreateHook((LPVOID)(baseAddr + RVA::CLogFile_Write), &Detour_CLogFile_Write, (LPVOID *)&Original_CLogFile_Write) == MH_OK) {
            MH_EnableHook((LPVOID)(baseAddr + RVA::CLogFile_Write));
        }
    }

    if (SynaptixCore::IsDebugMode()) {
        SynaptixLog("[Extension] Async Log Bypass | Enabled.");
    }
}
