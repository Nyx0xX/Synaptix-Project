#include "nativefix/LogBypass.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <windows.h>

namespace {

typedef void(__fastcall *tLogInternal)(void *pThis, const char *szFileName,
                                       const char *szLog, int iLen);
static tLogInternal Original_LogInternal = nullptr;

typedef void(__cdecl *tCLogFile_Write)(void *pThis, const char *fmt, ...);
static tCLogFile_Write Original_CLogFile_Write = nullptr;

typedef void(__fastcall *tCLogFile_WriteFromArgA)(void *pThis, const char *fmt,
                                                  va_list arg);
static tCLogFile_WriteFromArgA Original_CLogFile_WriteFromArgA = nullptr;

typedef void(__fastcall *tCLogFile_WriteFromArgW)(void *pThis,
                                                  const wchar_t *lpcwFmt,
                                                  va_list arg);
static tCLogFile_WriteFromArgW Original_CLogFile_WriteFromArgW = nullptr;

// Lock-free cached 1-second formatted date/time matching native _strdate_s + _strtime_s
static void GetCachedDateTime(char outDate[16], char outTime[16]) {
  static std::atomic<uint64_t> s_cachedSec{0};
  static char s_date[16] = "01/01/70";
  static char s_time[16] = "00:00:00";
  static SRWLOCK s_lock = SRWLOCK_INIT;

  const uint64_t nowSec = static_cast<uint64_t>(_time64(nullptr));
  if (s_cachedSec.load(std::memory_order_acquire) != nowSec) {
    AcquireSRWLockExclusive(&s_lock);
    if (s_cachedSec.load(std::memory_order_relaxed) != nowSec) {
      SYSTEMTIME st{};
      GetLocalTime(&st);
      sprintf_s(s_date, sizeof(s_date), "%02u/%02u/%02u", st.wMonth, st.wDay,
                st.wYear % 100u);
      sprintf_s(s_time, sizeof(s_time), "%02u:%02u:%02u", st.wHour, st.wMinute,
                st.wSecond);
      s_cachedSec.store(nowSec, std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&s_lock);
  }

  AcquireSRWLockShared(&s_lock);
  memcpy(outDate, s_date, 16);
  memcpy(outTime, s_time, 16);
  ReleaseSRWLockShared(&s_lock);
}

static void FormatAndEnqueueAnsi(void *pLogFile, const char *fmt, va_list arg) {
  if (!pLogFile || !fmt) {
    return;
  }

  auto *base = static_cast<uint8_t *>(pLogFile);
  if (*(base + RVA::OFF_CLOGFILE_INIT) == 0 ||
      *reinterpret_cast<const int32_t *>(base + RVA::OFF_CLOGFILE_WRITEABLE) == 0) {
    return;
  }

  const char *fileName = reinterpret_cast<const char *>(base + RVA::OFF_CLOGFILE_FILENAME);
  if (!fileName || fileName[0] == '\0') {
    return;
  }

  char msg[2048];
  int nMsg = vsnprintf(msg, sizeof(msg), fmt, arg);
  if (nMsg < 0) {
    return;
  }
  if (nMsg >= static_cast<int>(sizeof(msg))) {
    msg[sizeof(msg) - 1] = '\0';
  }

  const bool addCount = (*(base + RVA::OFF_CLOGFILE_ADDCOUNT) != 0);
  const bool addDate = (*(base + RVA::OFF_CLOGFILE_DATE) != 0);

  char out[2304];
  int totalLen = 0;

  if (addCount) {
    const LONG seq = InterlockedIncrement(
                         reinterpret_cast<volatile LONG *>(base + RVA::OFF_CLOGFILE_LOGCOUNT)) -
                     1;
    if (addDate) {
      char szDate[16], szTime[16];
      GetCachedDateTime(szDate, szTime);
      totalLen = sprintf_s(out, sizeof(out), "%ld %s %s : %s\r\n", seq, szDate,
                           szTime, msg);
    } else {
      totalLen = sprintf_s(out, sizeof(out), "%ld : %s\r\n", seq, msg);
    }
  } else if (addDate) {
    char szDate[16], szTime[16];
    GetCachedDateTime(szDate, szTime);
    totalLen = sprintf_s(out, sizeof(out), "%s %s %s\r\n", szDate, szTime, msg);
  } else {
    totalLen = sprintf_s(out, sizeof(out), "%s\r\n", msg);
  }

  if (totalLen > 0) {
    SynaptixLogger::AsyncLogRaw(fileName, out, static_cast<size_t>(totalLen));
  }
}

} // namespace

void __fastcall Opt_LogBypass::Detour_LogInternal(void *pThis,
                                                  const char *szFileName,
                                                  const char *szLog, int iLen) {
  (void)pThis;
  (void)iLen;
  SynaptixLogger::AsyncLog(szLog, szFileName);
}

void __cdecl Opt_LogBypass::Detour_CLogFile_Write(void *pThis, const char *fmt,
                                                  ...) {
  if (!pThis || !fmt) {
    return;
  }
  va_list args;
  va_start(args, fmt);
  FormatAndEnqueueAnsi(pThis, fmt, args);
  va_end(args);
}

void __fastcall Opt_LogBypass::Detour_CLogFile_WriteFromArgA(void *pThis,
                                                             const char *fmt,
                                                             va_list arg) {
  FormatAndEnqueueAnsi(pThis, fmt, arg);
}

void __fastcall Opt_LogBypass::Detour_CLogFile_WriteFromArgW(
    void *pThis, const wchar_t *lpcwFmt, va_list arg) {
  if (!pThis || !lpcwFmt) {
    return;
  }

  auto *base = static_cast<uint8_t *>(pThis);
  if (*(base + RVA::OFF_CLOGFILE_INIT) == 0 ||
      *reinterpret_cast<const int32_t *>(base + RVA::OFF_CLOGFILE_WRITEABLE) == 0) {
    return;
  }

  const char *fileName = reinterpret_cast<const char *>(base + RVA::OFF_CLOGFILE_FILENAME);
  if (!fileName || fileName[0] == '\0') {
    return;
  }

  wchar_t wmsg[1536];
  int nw = _vsnwprintf_s(wmsg, _countof(wmsg), _TRUNCATE, lpcwFmt, arg);
  if (nw < 0) {
    wmsg[_countof(wmsg) - 1] = L'\0';
  }

  const bool addCount = (*(base + RVA::OFF_CLOGFILE_ADDCOUNT) != 0);
  const bool addDate = (*(base + RVA::OFF_CLOGFILE_DATE) != 0);

  wchar_t wout[1792];
  int wlen = 0;
  uint32_t countVal = 0;
  if (addCount) {
    countVal = static_cast<uint32_t>(InterlockedIncrement(
        reinterpret_cast<volatile LONG *>(base + RVA::OFF_CLOGFILE_LOGCOUNT)));
    const uint32_t prev = countVal - 1;
    if (addDate) {
      char szDate[16], szTime[16];
      GetCachedDateTime(szDate, szTime);
      wchar_t wzDate[16]{}, wzTime[16]{};
      for (int k = 0; k < 15 && szDate[k]; ++k) wzDate[k] = static_cast<wchar_t>(szDate[k]);
      for (int k = 0; k < 15 && szTime[k]; ++k) wzTime[k] = static_cast<wchar_t>(szTime[k]);
      wlen = swprintf_s(wout, _countof(wout), L"%u %ls %ls : %ls\r\n", prev,
                        wzDate, wzTime, wmsg);
    } else {
      wlen = swprintf_s(wout, _countof(wout), L"%u : %ls\r\n", prev, wmsg);
    }
  } else if (addDate) {
    char szDate[16], szTime[16];
    GetCachedDateTime(szDate, szTime);
    wchar_t wzDate[16]{}, wzTime[16]{};
    for (int k = 0; k < 15 && szDate[k]; ++k) wzDate[k] = static_cast<wchar_t>(szDate[k]);
    for (int k = 0; k < 15 && szTime[k]; ++k) wzTime[k] = static_cast<wchar_t>(szTime[k]);
    wlen = swprintf_s(wout, _countof(wout), L"%ls %ls %ls\r\n", wzDate, wzTime,
                      wmsg);
  } else {
    wlen = swprintf_s(wout, _countof(wout), L"%ls\r\n", wmsg);
  }

  if (wlen <= 0) {
    return;
  }

  // Match native CLogFile::WriteFromArg(wchar_t*) UTF-16LE format (with BOM on count == 1)
  if (countVal == 1) {
    const uint16_t bom = 0xFEFF;
    SynaptixLogger::AsyncLogRaw(fileName, reinterpret_cast<const char *>(&bom),
                                sizeof(bom));
  }
  SynaptixLogger::AsyncLogRaw(fileName, reinterpret_cast<const char *>(wout),
                              static_cast<size_t>(wlen) * sizeof(wchar_t));
}

void Opt_LogBypass::Install(uintptr_t baseAddr) {
  SynaptixLogger::Init();

  auto installHook = [&](uintptr_t rva, void *detour, void **orig,
                         const char *label) {
    if (rva == 0) return;
    LPVOID target = reinterpret_cast<LPVOID>(baseAddr + rva);
    if (MH_CreateHook(target, detour, orig) == MH_OK) {
      MH_EnableHook(target);
    } else if (SynaptixCore::IsDebugMode()) {
      char msg[128];
      sprintf_s(msg, "[LogBypass] Failed to hook %s (0x%llX)", label,
                static_cast<unsigned long long>(rva));
      SynaptixLog(msg);
    }
  };

  installHook(RVA::AsyncLogger_LogInternal,
              reinterpret_cast<void *>(&Detour_LogInternal),
              reinterpret_cast<void **>(&Original_LogInternal),
              "CAsyncLogger::LogInternal");
  installHook(RVA::CLogFile_Write,
              reinterpret_cast<void *>(&Detour_CLogFile_Write),
              reinterpret_cast<void **>(&Original_CLogFile_Write),
              "CLogFile::Write");
  installHook(RVA::CLogFile_WriteFromArg_A,
              reinterpret_cast<void *>(&Detour_CLogFile_WriteFromArgA),
              reinterpret_cast<void **>(&Original_CLogFile_WriteFromArgA),
              "CLogFile::WriteFromArg(char)");
  installHook(RVA::CLogFile_WriteFromArg_W,
              reinterpret_cast<void *>(&Detour_CLogFile_WriteFromArgW),
              reinterpret_cast<void **>(&Original_CLogFile_WriteFromArgW),
              "CLogFile::WriteFromArg(wchar_t)");

  if (SynaptixCore::IsDebugMode()) {
    SynaptixLog("[Extension] Async Log Bypass (16K Bounded Persistent Handles) | Enabled.");
  }
}
