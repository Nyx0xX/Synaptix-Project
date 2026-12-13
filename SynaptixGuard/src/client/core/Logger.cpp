#define _CRT_SECURE_NO_WARNINGS
#include "Logger.h"
#include "Globals.h"
#include <cstdio>
#include <ctime>
#include <iostream>


namespace Core {

static const char* LOG_PATH = "Synaptix\\Synaptix_Client.log";

// Truncate (clear) the log file. Called lazily on the first Log() of a session
// so each game launch starts with a fresh Synaptix_Client.log.
static void ResetLogOnce() {
  static bool s_reset = false;
  if (s_reset) return;
  s_reset = true;
  FILE* f = fopen(LOG_PATH, "w");  // "w" truncates to empty
  if (f) fclose(f);
}

void Log(const char *fmt, ...) {
  // Gated by the diagnostic master switch. In normal use this is false, so the
  // client produces no console/file output at all — log only when we need it.
  if (!g_bEnableLog) return;

  // Fresh log per session: clear the file on the first logged line.
  ResetLogOnce();

  char buffer[1024];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  // Timestamp
  time_t now = time(nullptr);
  struct tm *t = localtime(&now);
  char timeStr[32];
  if (t)
    strftime(timeStr, sizeof(timeStr), "[%H:%M:%S]", t);
  else
    strcpy(timeStr, "[ERR]");

  OutputDebugStringA(buffer);
  printf("%s [Synaptix] %s\n", timeStr, buffer);

  // Write to file for Antigravity to read
  FILE* f = fopen(LOG_PATH, "a");
  if (f) {
      fprintf(f, "%s [Synaptix] %s\n", timeStr, buffer);
      fclose(f);
  }
}
} // namespace Core
