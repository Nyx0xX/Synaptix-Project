#include "core/Core.h"
#include "core/Extension.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Context.h"
#include "core/Globals.h"
#include "core/LicenseManager.h"
#include "hooks/Hooks.h"
#include "mods/AuctionHouse.h"
#include "mods/AutoLoot.h"
#include "mods/BuffExtension.h"
#include "mods/ItemCollection.h"
#include "mods/ItemLock.h"
#include "mods/MountItem455Bridge.h"
#include "mods/MountSystem.h"
#include "mods/PartySizeExpansion.h"
#include "lua/LuaManager.h"
#include "net/Network.h"
#include "lua/Player.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <map>
#include <mutex>
#include <odbcinst.h>
#include <sql.h>
#include <sqlext.h>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>
#pragma comment(lib, "odbc32.lib")
// Function pointer for ODBC
typedef BOOL(WINAPI *tSQLConfigDataSourceA)(HWND, WORD, LPCSTR, LPCSTR);

// Forward declarations
extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

// Global State
std::map<std::string, float *> g_RateGlobals;
std::map<std::string, float> g_RateCache;
std::vector<void *> SynaptixCore::g_PlayerList;
std::string g_DbDSN = "RF_WORLD";
std::string g_DbServer = "localhost";
std::string g_DbUser;
std::string g_DbPass;
std::mutex g_DbCredMutex;
bool g_bDebugMode = false;

namespace {
std::atomic<uint32_t> g_TickUnixTime{0};
std::atomic<SynaptixCore::NetLoopOverrideFn> g_NetLoopOverride{nullptr};

constexpr size_t kAsyncDbQueueCapacity = 4096;
Synaptix::BoundedMpscQueue<SynaptixCore::AsyncDbTaskFn, kAsyncDbQueueCapacity> g_AsyncDbQueue;
std::mutex g_AsyncDbWorkerMutex;
std::mutex g_AsyncDbWakeMutex;
std::condition_variable g_AsyncDbWakeCv;
std::atomic<bool> g_AsyncDbRunning{false};
std::thread g_AsyncDbThread;

SQLHENV g_AsyncDbEnv = SQL_NULL_HENV;
SQLHDBC g_AsyncDbDbc = SQL_NULL_HDBC;
uint64_t g_AsyncDbNextReconnectTick = 0;
uint32_t g_AsyncDbBackoffMs = 2000;

bool CopyWorldDbFieldsSeh(uintptr_t mainWorldDbAddr, char (&dsn)[33],
                            char (&user)[33], char (&pass)[33]) {
  __try {
    void *const *ppWorldDb =
        reinterpret_cast<void *const *>(mainWorldDbAddr);
    const char *pWorldDb =
        ppWorldDb ? reinterpret_cast<const char *>(*ppWorldDb) : nullptr;
    if (!pWorldDb)
      return false;

    size_t dsnLen = strnlen(pWorldDb + 0x311, 32);
    size_t userLen = strnlen(pWorldDb + 0x331, 32);
    size_t passLen = strnlen(pWorldDb + 0x351, 32);
    memcpy(dsn, pWorldDb + 0x311, dsnLen);
    dsn[dsnLen] = '\0';
    memcpy(user, pWorldDb + 0x331, userLen);
    user[userLen] = '\0';
    memcpy(pass, pWorldDb + 0x351, passLen);
    pass[passLen] = '\0';
    return dsnLen > 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool ReadWorldDbCredentialsSafe(std::string &outDsn, std::string &outUser,
                                std::string &outPass) {
  outDsn.clear();
  outUser.clear();
  outPass.clear();
  uintptr_t base = SynaptixCore::GetExeBase();
  if (!base)
    return false;

  char dsn[33]{};
  char user[33]{};
  char pass[33]{};
  if (!CopyWorldDbFieldsSeh(base + RVA::g_Main + 0x8F6B0, dsn, user, pass)) {
    return false;
  }
  outDsn = dsn;
  outUser = user;
  outPass = pass;
  return !outDsn.empty();
}

void DisconnectAsyncDbInternal() {
  if (g_AsyncDbDbc != SQL_NULL_HDBC) {
    SQLDisconnect(g_AsyncDbDbc);
    SQLFreeHandle(SQL_HANDLE_DBC, g_AsyncDbDbc);
    g_AsyncDbDbc = SQL_NULL_HDBC;
  }
}

bool EnsureAsyncDbConnected() {
  if (g_AsyncDbDbc != SQL_NULL_HDBC) {
    SQLUINTEGER isDead = SQL_CD_FALSE;
    SQLRETURN attrRet = SQLGetConnectAttrA(
        g_AsyncDbDbc, SQL_ATTR_CONNECTION_DEAD, &isDead, 0, nullptr);
    if (SQL_SUCCEEDED(attrRet) && isDead == SQL_CD_FALSE) {
      return true;
    }
    SynaptixLog("[Synaptix::AsyncDB] Persistent ODBC connection stale; reconnecting...");
    DisconnectAsyncDbInternal();
  }

  uint64_t nowMs = GetTickCount64();
  if (g_AsyncDbNextReconnectTick != 0 && nowMs < g_AsyncDbNextReconnectTick) {
    return false;
  }

  if (g_AsyncDbEnv == SQL_NULL_HENV) {
    if (!SQL_SUCCEEDED(
            SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &g_AsyncDbEnv))) {
      g_AsyncDbNextReconnectTick = nowMs + g_AsyncDbBackoffMs;
      g_AsyncDbBackoffMs = (std::min)(g_AsyncDbBackoffMs * 2u, 30000u);
      return false;
    }
    SQLSetEnvAttr(g_AsyncDbEnv, SQL_ATTR_ODBC_VERSION,
                  (SQLPOINTER)SQL_OV_ODBC3, 0);
  }

  if (!SQL_SUCCEEDED(
          SQLAllocHandle(SQL_HANDLE_DBC, g_AsyncDbEnv, &g_AsyncDbDbc))) {
    g_AsyncDbNextReconnectTick = nowMs + g_AsyncDbBackoffMs;
    g_AsyncDbBackoffMs = (std::min)(g_AsyncDbBackoffMs * 2u, 30000u);
    return false;
  }

  SQLSetConnectAttrA(g_AsyncDbDbc, SQL_ATTR_LOGIN_TIMEOUT, (SQLPOINTER)3, 0);

  std::string dsn, user, pass;
  if (!ReadWorldDbCredentialsSafe(dsn, user, pass)) {
    std::lock_guard<std::mutex> lock(g_DbCredMutex);
    dsn = g_DbDSN;
    user = g_DbUser;
    pass = g_DbPass;
  }
  if (dsn.empty()) {
    dsn = "RF_WORLD";
  }

  SQLRETURN ret = SQL_ERROR;
  if (!user.empty()) {
    ret = SQLConnectA(
        g_AsyncDbDbc,
        reinterpret_cast<SQLCHAR *>(const_cast<char *>(dsn.c_str())), SQL_NTS,
        reinterpret_cast<SQLCHAR *>(const_cast<char *>(user.c_str())), SQL_NTS,
        reinterpret_cast<SQLCHAR *>(const_cast<char *>(pass.c_str())), SQL_NTS);
  }
  if (!SQL_SUCCEEDED(ret)) {
    SQLCHAR outConn[512]{};
    SQLSMALLINT outLen = 0;
    std::string trustedConn = "DSN=" + dsn + ";Trusted_Connection=Yes;";
    ret = SQLDriverConnectA(
        g_AsyncDbDbc, nullptr,
        reinterpret_cast<SQLCHAR *>(const_cast<char *>(trustedConn.c_str())),
        SQL_NTS, outConn, sizeof(outConn), &outLen, SQL_DRIVER_NOPROMPT);
    if (!SQL_SUCCEEDED(ret)) {
      std::string bareConn = "DSN=" + dsn + ";";
      ret = SQLDriverConnectA(
          g_AsyncDbDbc, nullptr,
          reinterpret_cast<SQLCHAR *>(const_cast<char *>(bareConn.c_str())),
          SQL_NTS, outConn, sizeof(outConn), &outLen, SQL_DRIVER_NOPROMPT);
    }
  }

  if (!SQL_SUCCEEDED(ret)) {
    SQLFreeHandle(SQL_HANDLE_DBC, g_AsyncDbDbc);
    g_AsyncDbDbc = SQL_NULL_HDBC;
    g_AsyncDbNextReconnectTick = nowMs + g_AsyncDbBackoffMs;
    g_AsyncDbBackoffMs = (std::min)(g_AsyncDbBackoffMs * 2u, 30000u);
    return false;
  }

  g_AsyncDbNextReconnectTick = 0;
  g_AsyncDbBackoffMs = 2000;
  return true;
}

void AsyncDbWorkerLoop() {
  std::vector<SynaptixCore::AsyncDbTaskFn> batch;
  batch.reserve(64);
  while (g_AsyncDbRunning.load(std::memory_order_acquire) ||
         !g_AsyncDbQueue.Empty()) {
    batch.clear();
    g_AsyncDbQueue.Drain(batch, 64);
    if (batch.empty()) {
      std::unique_lock<std::mutex> wakeLock(g_AsyncDbWakeMutex);
      g_AsyncDbWakeCv.wait_for(wakeLock, std::chrono::milliseconds(50), [] {
        return !g_AsyncDbRunning.load(std::memory_order_acquire) ||
               !g_AsyncDbQueue.Empty();
      });
      continue;
    }

    for (auto &task : batch) {
      if (!task)
        continue;
      SQLHDBC hdbc = EnsureAsyncDbConnected() ? g_AsyncDbDbc : SQL_NULL_HDBC;
      try {
        task(static_cast<void *>(hdbc));
      } catch (...) {
        SynaptixLog("[Synaptix::AsyncDB] Exception caught in async DB task.");
      }
    }
  }

  DisconnectAsyncDbInternal();
  if (g_AsyncDbEnv != SQL_NULL_HENV) {
    SQLFreeHandle(SQL_HANDLE_ENV, g_AsyncDbEnv);
    g_AsyncDbEnv = SQL_NULL_HENV;
  }
}

struct AsyncDbLifecycleGuard {
  ~AsyncDbLifecycleGuard() { SynaptixCore::ShutdownAsyncDbWorker(); }
};
AsyncDbLifecycleGuard g_AsyncDbLifecycleGuard;
} // namespace

// Native RVA helpers
uintptr_t SynaptixCore::GetExeBase() {
  static uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  return base;
}

uintptr_t SynaptixCore::GetExeEnd() {
  static uintptr_t end = 0;
  if (end == 0) {
    uintptr_t base = GetExeBase();
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    end = base + nt->OptionalHeader.SizeOfImage;
  }
  return end;
}

bool SynaptixCore::IsDebugMode() { return g_bDebugMode; }

void SynaptixCore::SetDebugMode(bool enable) { g_bDebugMode = enable; }

int SynaptixCore::GetCoreMode() { return g_bDebugMode ? 2 : 1; }

void SynaptixCore::DeployDatabaseConfig() {
  printf("[Synaptix::Database] Connected to \"%s\" data source.\n",
         g_DbDSN.c_str());
}

float *ResolveMovSS(uintptr_t addr) {
  // Pattern: F3 0F 11 05 [Offset]
  int32_t offset = *(int32_t *)(addr + 4);
  return (float *)(addr + 8 + offset);
}

void SynaptixCore::ResolveRates() {
  uintptr_t base = SynaptixCore::GetExeBase();
  if (base == 0)
    return;

  // Verified offsets for 4.15 ZoneServer
  g_RateGlobals["ItemRoot"] = (float *)(base + 0x835400);
  g_RateGlobals["MineSpeed"] = (float *)(base + 0x835404);
  g_RateGlobals["Force"] = (float *)(base + 0x835408);
  g_RateGlobals["Mastery"] = (float *)(base + 0x83540C);
  g_RateGlobals["Animus"] = (float *)(base + 0x835410);
  g_RateGlobals["PlayerExp"] = (float *)(base + 0x835414);
  g_RateGlobals["DarkHole"] = (float *)(base + 0x835418);
  g_RateGlobals["LostExp"] = (float *)(base + 0x83541C);
  g_RateGlobals["UnitHit"] = (float *)(base + 0x835420);

  // Premium Rates
  g_RateGlobals["Prem_Mining"] = (float *)(base + 0x835424);
  g_RateGlobals["Prem_PlayerExp"] = (float *)(base + 0x835428);
  g_RateGlobals["Prem_Animus"] = (float *)(base + 0x83542C);
  g_RateGlobals["Prem_BaseMastery"] = (float *)(base + 0x835430);
  g_RateGlobals["Prem_ForceMastery"] = (float *)(base + 0x835434);
  g_RateGlobals["Prem_ItemDrop"] = (float *)(base + 0x835438);
  g_RateGlobals["Prem_Pvp"] = (float *)(base + 0x83543C);
  g_RateGlobals["Prem_LostExp"] = (float *)(base + 0x835440);
}

void SynaptixCore::SetGlobalRate(const char *type, float value) {
  g_RateCache[type] = value;
  auto it = g_RateGlobals.find(type);
  if (it != g_RateGlobals.end() && it->second)
    *(it->second) = value;
}

static std::atomic<int> g_CachedMinLevel3rdClass{50};
static std::atomic<int> g_CachedMinLevelMasterSkill{50};
static std::atomic<bool> g_MinLevelsCached{false};

void SynaptixCore::ReapplyRates() {
  if (L_Main) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    lua_getglobal(L_Main, "ServerRates");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "Globals");
      if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "Drop");
        if (lua_istable(L_Main, -1)) {
          lua_getfield(L_Main, -1, "Normal");
          SynaptixCore::SetGlobalRate("ItemRoot",
                                      (float)lua_tonumber(L_Main, -1));
          lua_pop(L_Main, 1);
          lua_getfield(L_Main, -1, "Premium");
          SynaptixCore::SetGlobalRate("Prem_ItemDrop",
                                      (float)lua_tonumber(L_Main, -1));
          lua_pop(L_Main, 1);
        }
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "Mine");
        if (lua_istable(L_Main, -1)) {
          lua_getfield(L_Main, -1, "Normal");
          SynaptixCore::SetGlobalRate("MineSpeed",
                                      (float)lua_tonumber(L_Main, -1));
          lua_pop(L_Main, 1);
          lua_getfield(L_Main, -1, "Premium");
          SynaptixCore::SetGlobalRate("Prem_Mining",
                                      (float)lua_tonumber(L_Main, -1));
          lua_pop(L_Main, 1);
        }
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "DarkHoleReward");
        SynaptixCore::SetGlobalRate("DarkHole",
                                    (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "UnitHitExp");
        SynaptixCore::SetGlobalRate("UnitHit", (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
      }
      lua_pop(L_Main, 1);
      lua_getfield(L_Main, -1, "Default");
      if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "Exp");
        SynaptixCore::SetGlobalRate("PlayerExp",
                                    (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "Animus");
        SynaptixCore::SetGlobalRate("Animus", (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "Mastery");
        SynaptixCore::SetGlobalRate("Mastery", (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "ForceLiver");
        SynaptixCore::SetGlobalRate("Force", (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "DieLoss");
        SynaptixCore::SetGlobalRate("LostExp", (float)lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);
      }
      lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);

    int min3rd = 50;
    lua_getglobal(L_Main, "Mod_ClassEvolution");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "MinLevel_3rdClass");
      if (lua_isnumber(L_Main, -1))
        min3rd = (int)lua_tonumber(L_Main, -1);
      lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);
    g_CachedMinLevel3rdClass.store(min3rd, std::memory_order_relaxed);

    int minMaster = 50;
    lua_getglobal(L_Main, "Mod_MasterSkillForce");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "Status");
      const char *status = lua_tostring(L_Main, -1);
      if (status && strcmp(status, "disable") == 0) {
        minMaster = 999;
      } else {
        lua_getfield(L_Main, -2, "MinLevel");
        if (lua_isnumber(L_Main, -1))
          minMaster = (int)lua_tonumber(L_Main, -1);
        lua_pop(L_Main, 1);
      }
      lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);
    g_CachedMinLevelMasterSkill.store(minMaster, std::memory_order_relaxed);
    g_MinLevelsCached.store(true, std::memory_order_release);
  }
  SynaptixHooks::RefreshCachedRates();
  Mods::AutoLoot::ReloadConfig();
  Mods::PartySizeExpansion::ReloadConfig();
}

// Player tracking
void SynaptixCore::AddPlayer(void *p) { g_PlayerList.push_back(p); }
void SynaptixCore::RemovePlayer(void *p) {
  for (std::vector<void *>::iterator it = SynaptixCore::g_PlayerList.begin();
       it != SynaptixCore::g_PlayerList.end(); ++it) {
    if (*it == p) {
      SynaptixCore::g_PlayerList.erase(it);
      break;
    }
  }
}

// Hook Helpers
int SynaptixCore::Native_GetLevel(void *pParam) {
  if (!pParam)
    return 0;
  return *(int *)((uintptr_t)pParam + 0x18);
}

int SynaptixCore::GetMinLevel_3rdClass() {
  if (g_MinLevelsCached.load(std::memory_order_acquire)) {
    return g_CachedMinLevel3rdClass.load(std::memory_order_relaxed);
  }
  int level = 50;
  if (L_Main) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    lua_getglobal(L_Main, "Mod_ClassEvolution");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "MinLevel_3rdClass");
      if (lua_isnumber(L_Main, -1))
        level = (int)lua_tonumber(L_Main, -1);
      lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);
  }
  g_CachedMinLevel3rdClass.store(level, std::memory_order_relaxed);
  return level;
}

int SynaptixCore::GetMinLevel_MasterSkill() {
  if (g_MinLevelsCached.load(std::memory_order_acquire)) {
    return g_CachedMinLevelMasterSkill.load(std::memory_order_relaxed);
  }
  int level = 50;
  if (L_Main) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    lua_getglobal(L_Main, "Mod_MasterSkillForce");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "Status");
      const char *status = lua_tostring(L_Main, -1);
      if (status && strcmp(status, "disable") == 0) {
        lua_pop(L_Main, 1);
        lua_pop(L_Main, 1);
        g_CachedMinLevelMasterSkill.store(999, std::memory_order_relaxed);
        return 999;
      }
      lua_pop(L_Main, 1);
      lua_getfield(L_Main, -1, "MinLevel");
      if (lua_isnumber(L_Main, -1))
        level = (int)lua_tonumber(L_Main, -1);
      lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);
  }
  g_CachedMinLevelMasterSkill.store(level, std::memory_order_relaxed);
  return level;
}

// Core Startup Logic
typedef char(__fastcall *tCMainThread_Init)(void *pThis);
tCMainThread_Init OriginalCMainThread_Init = NULL;

char __fastcall hkCMainThread_Init(void *pThis) {
  // Stage 1: Initializing Logs (Only once at the start of Native Init)
  printf(
      "[Synaptix::Core]     Initializing ZoneServer (Protected by Synaptix)\n");
  printf("[Synaptix::Network]  Establishing Core Network Engine...\n");

  // Call Native Init
  char res = OriginalCMainThread_Init(pThis);

  // Stage 2: Finalize
  if (res == 1) {
    SynaptixCore::Start();
  }
  return res;
}

typedef void(__fastcall *tOnLoop)(void *pThis);
tOnLoop OriginalOnLoop = NULL;

void __fastcall hkOnLoop(void *pThis) {
  uintptr_t base = SynaptixCore::GetExeBase();
  void *pPrimaryNet = base ? *reinterpret_cast<void **>(base + RVA::g_NetProcess)
                           : nullptr;
  if (!pPrimaryNet || pThis == pPrimaryNet) {
    SynaptixCore::OnMainLoopTick();
  }
  auto overrideFn = g_NetLoopOverride.load(std::memory_order_acquire);
  if (overrideFn) {
    overrideFn(pThis, OriginalOnLoop);
    return;
  }
  OriginalOnLoop(pThis);
}

void SynaptixCore::StartAsyncDbWorker() {
  std::lock_guard<std::mutex> lock(g_AsyncDbWorkerMutex);
  if (g_AsyncDbRunning.load(std::memory_order_acquire)) {
    return;
  }
  g_AsyncDbRunning.store(true, std::memory_order_release);
  g_AsyncDbThread = std::thread(AsyncDbWorkerLoop);
}

void SynaptixCore::ShutdownAsyncDbWorker() {
  std::lock_guard<std::mutex> lock(g_AsyncDbWorkerMutex);
  if (!g_AsyncDbRunning.exchange(false, std::memory_order_acq_rel)) {
    if (g_AsyncDbThread.joinable()) {
      g_AsyncDbThread.join();
    }
    return;
  }
  g_AsyncDbWakeCv.notify_all();
  if (g_AsyncDbThread.joinable()) {
    g_AsyncDbThread.join();
  }
}

bool SynaptixCore::SubmitAsyncDbTask(AsyncDbTaskFn task) {
  if (!task)
    return false;
  if (!g_AsyncDbRunning.load(std::memory_order_acquire)) {
    StartAsyncDbWorker();
  }
  bool wasEmpty = g_AsyncDbQueue.Empty();
  if (!g_AsyncDbQueue.TryPush(std::move(task))) {
    return false;
  }
  if (wasEmpty) {
    g_AsyncDbWakeCv.notify_one();
  }
  return true;
}

uint64_t SynaptixCore::GetAsyncDbOverflowCount() {
  return g_AsyncDbQueue.OverflowCount();
}

void SynaptixCore::ResetAsyncDbConnection() {
  DisconnectAsyncDbInternal();
}

void SynaptixCore::OnMainLoopTick() {
  SetTickUnixTime(static_cast<uint32_t>(time(nullptr)));
  MountSystem::OnMainLoopTick();
  Mods::ItemLock::OnMainLoopTick();
  Mods::BuffExtension::OnMainLoopTick();
  Mods::ItemCollection::OnMainLoopTick();
  Mods::AuctionHouse::OnMainLoopTick();
}

uint32_t SynaptixCore::GetTickUnixTime() {
  uint32_t t = g_TickUnixTime.load(std::memory_order_relaxed);
  return t ? t : static_cast<uint32_t>(time(nullptr));
}

void SynaptixCore::SetTickUnixTime(uint32_t nowSec) {
  g_TickUnixTime.store(nowSec, std::memory_order_relaxed);
}

void SynaptixCore::SetNetLoopOverride(NetLoopOverrideFn fn) {
  g_NetLoopOverride.store(fn, std::memory_order_release);
}

void SynaptixCore::Start() {
  // Engine Setup (License, Rates, and Hooks)
  SynaptixCore::SetTickUnixTime(static_cast<uint32_t>(time(nullptr)));

  // Initial license verification runs strictly here (outside DllMain loader
  // lock) before installing hooks or server extensions.
  const bool licensed = Synaptix::LicenseManager::InitializeAndVerify();
  if (!licensed) {
    printf(
        "[Synaptix::License] "
        "\033[1;31m--------------------------------------------------\033[0m\n");
    printf("[Synaptix::License] \033[1;31m License denied or guard_server "
           "disabled (fail-closed).\033[0m\n");
    printf("[Synaptix::License] \033[1;31m Skipping SynaptixHooks and server "
           "extensions; client mods disabled.\033[0m\n");
    printf(
        "[Synaptix::License] "
        "\033[1;31m--------------------------------------------------\033[0m\n\n");
    return;
  }

  SynaptixCore::StartAsyncDbWorker();
  SynaptixCore::ResolveRates();
  SynaptixHooks::Install();
  SynaptixNetwork::InstallHooks(); // [NETWORK ACCELERATION] TCP_NODELAY + 64KB Buffers
  SynaptixExtension::InstallAll(); // Restore Money Limit and other extensions
  SynaptixCore::ReapplyRates();

  // Success Banner
  printf(
      "[Synaptix::Core]     "
      "\033[1;32m--------------------------------------------------\033[0m\n");
  printf("[Synaptix::Core]     \033[1;32m SynaptixGameGuard is Ready, Server "
         "now is online.\033[0m\n");
  printf("[Synaptix::Core]     "
         "\033[1;32m--------------------------------------------------\033["
         "0m\n\n");
}

typedef bool(__fastcall *tDatabaseInit)(void *pThis);
tDatabaseInit OriginalDatabaseInit = NULL;

bool __fastcall hkDatabaseInit(void *pThis) {
  bool autoDeploy = false;
  std::string luaDB = "RF_User";
  if (L_Main) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    int top = lua_gettop(L_Main);
    lua_getglobal(L_Main, "SynaptixConfig");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "Database");
      if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "AutoDeploy");
        if (lua_isboolean(L_Main, -1))
          autoDeploy = lua_toboolean(L_Main, -1);
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "DSN");
        if (lua_isstring(L_Main, -1)) {
          std::lock_guard<std::mutex> lock(g_DbCredMutex);
          g_DbDSN = lua_tostring(L_Main, -1);
        }
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "User");
        if (lua_isstring(L_Main, -1)) {
          std::lock_guard<std::mutex> lock(g_DbCredMutex);
          g_DbUser = lua_tostring(L_Main, -1);
        }
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "Pass");
        if (lua_isstring(L_Main, -1)) {
          std::lock_guard<std::mutex> lock(g_DbCredMutex);
          g_DbPass = lua_tostring(L_Main, -1);
        }
        lua_pop(L_Main, 1);
        lua_getfield(L_Main, -1, "Database");
        if (lua_isstring(L_Main, -1))
          luaDB = lua_tostring(L_Main, -1);
        lua_pop(L_Main, 1);
      }
    }
    lua_settop(L_Main, top);
  }
  if (autoDeploy) {
    HMODULE hOdbc = LoadLibraryA("odbccp32.dll");
    if (hOdbc) {
      tSQLConfigDataSourceA fnConfig =
          (tSQLConfigDataSourceA)GetProcAddress(hOdbc, "SQLConfigDataSource");
      if (fnConfig) {
        char szAttr[512] = {0};
        int len = sprintf_s(szAttr,
                            "DSN=%s|Server=%s|Database=%s|Description=Synaptix "
                            "Auto Deployed DSN|",
                            g_DbDSN.c_str(), g_DbServer.c_str(), luaDB.c_str());
        for (int i = 0; i < len; i++) {
          if (szAttr[i] == '|')
            szAttr[i] = '\0';
        }
        fnConfig(NULL, ODBC_ADD_SYS_DSN, "SQL Server", szAttr);
      }
      FreeLibrary(hOdbc);
    }
  }
  return OriginalDatabaseInit(pThis);
}

void SynaptixCore::SetupTriggerHook() {
  Mods::MountItem455Bridge::InstallEarly();
  uintptr_t base = SynaptixCore::GetExeBase();
  // 1. Hook CMainThread::Init (0x176A30) - Main Entry Point
  MH_CreateHook((LPVOID)(base + 0x176A30), &hkCMainThread_Init,
                (LPVOID *)&OriginalCMainThread_Init);
  MH_EnableHook((LPVOID)(base + 0x176A30));

  // 2. Hook OnLoop - Used for the final Readiness check
  MH_CreateHook((LPVOID)(base + RVA::OnLoop), &hkOnLoop,
                (LPVOID *)&OriginalOnLoop);
  MH_EnableHook((LPVOID)(base + RVA::OnLoop));
}

void SynaptixCore::Install() {
  uintptr_t base = SynaptixCore::GetExeBase();
  if (MH_CreateHook((LPVOID)(base + RVA::DatabaseInit), &hkDatabaseInit,
                    (LPVOID *)&OriginalDatabaseInit) == MH_OK) {
    MH_EnableHook((LPVOID)(base + RVA::DatabaseInit));
  }
}

std::string SynaptixCore::GetAbsoluteFilePath(const std::string &relativePath) {
  char exePath[MAX_PATH] = {0};
  GetModuleFileNameA(NULL, exePath, MAX_PATH);
  char *lastSlash = strrchr(exePath, '\\');
  if (!lastSlash)
    lastSlash = strrchr(exePath, '/');
  if (lastSlash) {
    *(lastSlash + 1) = '\0';
  }
  return std::string(exePath) + relativePath;
}
