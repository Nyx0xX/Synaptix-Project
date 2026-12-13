#pragma once
#include "core/Extension.h"
#include <cstdarg>

// =========================================================
// DISK I/O OPTIMIZER: Async Log Bypass (ZS.9, ZS.16, ZS.18)
// =========================================================
// Replaces synchronous CLogFile::Write / WriteFromArg (22-43 KB /RTCs
// stack poisoning + CreateFileA/WriteFile/CloseHandle per log line)
// with persistent-handle bounded async logging.

class Opt_LogBypass : public ISynaptixExtension {
public:
  const char *GetName() override { return "Async Log Bypass"; }
  void Install(uintptr_t baseAddr) override;

private:
  static void __fastcall Detour_LogInternal(void *pThis, const char *szFileName,
                                            const char *szLog, int iLen);
  static void __cdecl Detour_CLogFile_Write(void *pThis, const char *fmt, ...);
  static void __fastcall Detour_CLogFile_WriteFromArgA(void *pThis,
                                                       const char *fmt,
                                                       va_list arg);
  static void __fastcall Detour_CLogFile_WriteFromArgW(void *pThis,
                                                       const wchar_t *lpcwFmt,
                                                       va_list arg);
};
