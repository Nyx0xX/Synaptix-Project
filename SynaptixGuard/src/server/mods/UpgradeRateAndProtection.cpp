#include "mods/UpgradeRateAndProtection.h"
#include "core/Core.h"
#include "lua/LuaManager.h"
#include "MinHook.h"
#include <cstdio>
#include <cstring>
#include <mutex>
#include <stdlib.h>
#include <windows.h>

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace UpgradeRateAndProtection {

typedef void(__fastcall *tOrig)(void *, void *, void *, void *, unsigned char,
                                void *);
static tOrig g_Orig = nullptr;
static bool gHooked = false;
static bool gGetItemGradeHooked = false;

static float gS[kUpgradeGradeCount][7], gD[kUpgradeGradeCount][7],
    gU[kUpgradeGradeCount][7];
static bool gReady = false;

// Protection config (read from Lua)
static bool gPrtEnabled = false;
static bool gConsumeItem = false;
static bool gPrtD = false;
static bool gPrtU = false;
static unsigned char gPrtDTC = 0;
static unsigned short gPrtDWI = 0;
static unsigned char gPrtUTC = 0;
static unsigned short gPrtUWI = 0;

typedef void(__fastcall *FEU)(void *, unsigned char, unsigned char,
                              unsigned char, unsigned int);
typedef char(__fastcall *FED)(void *, unsigned char, unsigned char, char, char,
                              const char *);
typedef uint32_t(__fastcall *FEA)(void *, unsigned char, unsigned char, int,
                                  unsigned char, unsigned char);
typedef void(__fastcall *FSM)(void *, unsigned char);
typedef uint32_t(__fastcall *FBS)(unsigned char);
typedef void *(__fastcall *FGS)(void *, unsigned short);
typedef char(__fastcall *FGG)(int, int);
typedef unsigned char(__fastcall *FGL)(unsigned int);
typedef __int64(__fastcall *tGITC)(const char *);
typedef void *(__fastcall *tGRBH)(void *, const char *, int, int);
typedef void(__fastcall *tFAA)(void *, unsigned char, unsigned short,
                               unsigned int);
static FEU fEU = 0;
static FED fED = 0;
static FEA fEA = 0;
static FSM fSM = 0;
static FBS fBS = 0;
static FGS fGS = 0;
static FGG fGG = 0;
static FGG g_OrigGetItemGrade = nullptr;
static thread_local int t_nativeUpgradeDepth = 0;

struct NativeUpgradeGradeGuard {
  NativeUpgradeGradeGuard() { ++t_nativeUpgradeDepth; }
  ~NativeUpgradeGradeGuard() { --t_nativeUpgradeDepth; }
};

static char __fastcall hkGetItemGrade(int tc, int wi) {
  char g = g_OrigGetItemGrade ? g_OrigGetItemGrade(tc, wi) : 0;
  if (t_nativeUpgradeDepth > 0) {
    return ClampNativeUpgradeGrade(g);
  }
  return g;
}

static void CallOriginalUpgradeSafe(void *pP, void *pT, void *pTo, void *pU,
                                    unsigned char jN, void *pJ) {
  if (!g_Orig)
    return;
  NativeUpgradeGradeGuard guard;
  g_Orig(pP, pT, pTo, pU, jN, pJ);
}
static FGL fGL = 0;
static tGITC fGITC = 0;
static tGRBH fGRBH = 0;
static tFAA fFAA = 0;

// Resolve item code string → {tc, wi}.
// Uses confirmed offsets from IDA:
//   g_Main at RVA 0xEF3370, m_tblItemData at offset 0x388EB6A0
//   sizeof(CRecordData) = 0xB0
static bool ResolveCode(const char *code, unsigned char *outTC,
                        unsigned short *outWI) {
  if (!fGITC || !fGRBH)
    return false;
  __int64 tc = fGITC(code);
  if (tc < 0 || tc > 36)
    return false;
  uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
  void *pTable = (void *)(B + 0xEF3370 + 0x388EB6A0 + tc * 0xB0);
  __try {
    void *pRec = fGRBH(pTable, code, 2, 5);
    if (pRec) {
      *outTC = (unsigned char)tc;
      *outWI = *(unsigned short *)pRec;
      return true;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return false;
}

// Read string from Lua field, resolve via ResolveCode().
static void ReadProtectionItem(const char *field, bool *outOk,
                               unsigned char *outTC, unsigned short *outWI) {
  *outOk = false;
  lua_getfield(L_Main, -1, field);
  if (lua_isstring(L_Main, -1)) {
    const char *code = lua_tostring(L_Main, -1);
    *outOk = ResolveCode(code, outTC, outWI);
  }
  lua_pop(L_Main, 1);
}

static void Resolve() {
  if (fEU)
    return;
  uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
  fEU = (FEU)(B + 0x30A40);
  fED = (FED)(B + 0x2FBF0);
  fEA = (FEA)(B + 0x303F0);
  fSM = (FSM)(B + 0x9BE00);
  fBS = (FBS)(B + 0x18F00);
  fGS = (FGS)(B + 0xC75E0);
  fGG = (FGG)(B + 0x19400);
  fGL = (FGL)(B + 0x18C90);
  fGITC = (tGITC)(B + 0x10D40);
  fGRBH = (tGRBH)(B + 0x5F3C0);
  fFAA = (tFAA)(B + 0x9FD50);
}

static void LC() {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  gReady = false;
  gPrtD = false;
  gPrtU = false;
  if (!L_Main)
    return;
  for (int g = 0; g < kUpgradeGradeCount; g++)
    for (int l = 0; l < 7; l++)
      gS[g][l] = gD[g][l] = gU[g][l] = -1.0f;
  lua_getglobal(L_Main, "System_Mod_UpgradeRateAndProtection");
  if (!lua_istable(L_Main, -1)) {
    lua_pop(L_Main, 1);
    return;
  }
  lua_getfield(L_Main, -1, "Config");
  if (!lua_istable(L_Main, -1)) {
    lua_pop(L_Main, 2);
    return;
  }
  lua_getfield(L_Main, -1, "Enabled");
  if (!(lua_isboolean(L_Main, -1) && lua_toboolean(L_Main, -1))) {
    lua_pop(L_Main, 3);
    return;
  }
  lua_pop(L_Main, 1);
  lua_getfield(L_Main, -1, "Grades");
  if (lua_istable(L_Main, -1)) {
    for (int g = 0; g < kUpgradeGradeCount; g++) {
      lua_pushinteger(L_Main, g);
      lua_gettable(L_Main, -2);
      if (lua_istable(L_Main, -1)) {
        for (int l = 0; l < 7; l++) {
          lua_pushinteger(L_Main, l + 1);
          lua_gettable(L_Main, -2);
          if (lua_istable(L_Main, -1)) {
            lua_rawgeti(L_Main, -1, 1);
            gS[g][l] = (float)lua_tonumber(L_Main, -1);
            lua_pop(L_Main, 1);
            lua_rawgeti(L_Main, -1, 2);
            gD[g][l] = (float)lua_tonumber(L_Main, -1);
            lua_pop(L_Main, 1);
            lua_rawgeti(L_Main, -1, 3);
            gU[g][l] = (float)lua_tonumber(L_Main, -1);
            lua_pop(L_Main, 1);
            gReady = true;
          }
          lua_pop(L_Main, 1);
        }
      }
      lua_pop(L_Main, 1);
    }
  }
  lua_pop(L_Main, 1);
  lua_getfield(L_Main, -1, "Protection");
  if (lua_istable(L_Main, -1)) {
    lua_getfield(L_Main, -1, "Enabled");
    gPrtEnabled = lua_isboolean(L_Main, -1) && lua_toboolean(L_Main, -1);
    lua_pop(L_Main, 1);
    if (gPrtEnabled) {
      lua_getfield(L_Main, -1, "ConsumeItem");
      gConsumeItem = lua_isboolean(L_Main, -1) && lua_toboolean(L_Main, -1);
      lua_pop(L_Main, 1);
      ReadProtectionItem("AntiDestroy", &gPrtD, &gPrtDTC, &gPrtDWI);
      ReadProtectionItem("AntiDowngrade", &gPrtU, &gPrtUTC, &gPrtUWI);
    }
  }
  lua_pop(L_Main, 3);
}

// Scan storage list for an item matching targetTC/targetWI.
// If consume=true, remove 1 from the stack and notify client.
static bool ScanForItem(void *pP, void *lst, unsigned char targetTC,
                        unsigned short targetWI, bool consume, int maxSlots) {
  if (!lst || maxSlots <= 0)
    return false;
  uintptr_t base = (uintptr_t)lst + 0x14;
  int emptyCount = 0;
  for (int i = 0; i < maxSlots && emptyCount < 32; i++) {
    uintptr_t entry = base + i * 0x32;
    unsigned char load = *(unsigned char *)entry;
    if (!load) {
      emptyCount++;
      continue;
    }
    emptyCount = 0;
    unsigned char etc = *(unsigned char *)(entry + 1);
    unsigned short ewi = *(unsigned short *)(entry + 3);
    if (etc == targetTC && ewi == targetWI) {
      if (consume) {
        unsigned char esdx = *(unsigned char *)(entry + 0x31);
        unsigned short wSerial = *(unsigned short *)(entry + 0x11);
        unsigned int newDur = (unsigned int)fEA(pP, 0, esdx, -1, 0, 0);
        if (fFAA)
          fFAA(pP, 0, wSerial, newDur);
      }
      return true;
    }
  }
  return false;
}

static void __fastcall Detour(void *pP, void *pT, void *pTo, void *pU,
                              unsigned char jN, void *pJ) {
  if (!g_Orig)
    return;

  Resolve();
  LC();
  if (!gReady) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }

  unsigned char sc = *(unsigned char *)pU;
  unsigned short si = *(unsigned short *)((uintptr_t)pU + 1);

  if (sc > 1) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }

  int maxSlots = (sc == 0) ? 100 : 16;
  if (si >= maxSlots) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }

  void **sb = (void **)((uintptr_t)pP + 0x4CF0);
  void *lst = sb[sc];
  if (!lst) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }

  void *item = fGS(lst, si);
  if (!item) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }

  unsigned char tc = *(unsigned char *)((uintptr_t)item + 1);
  unsigned short wi = *(unsigned short *)((uintptr_t)item + 3);
  unsigned int lv = *(unsigned int *)((uintptr_t)item + 0x0D);
  unsigned char sdx = *(unsigned char *)((uintptr_t)item + 0x31);

  int gr = g_OrigGetItemGrade ? g_OrigGetItemGrade(tc, wi)
                              : (fGG ? fGG(tc, wi) : 0);
  unsigned char ul = fGL(lv);
  if (!pTo || !pT || ul >= 7 || jN > 4) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }

  void *inv = (void *)((uintptr_t)pP + 0x80B);
  unsigned short ts = *(unsigned short *)((uintptr_t)pT + 1);
  void *talik = fGS(inv, ts);
  if (!talik) {
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    return;
  }
  for (unsigned char i = 0; i < jN; i++) {
    if (!pJ) {
      CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
      return;
    }
    unsigned short js = *(unsigned short *)((uintptr_t)pJ + i * 4 + 1);
    if (!fGS(inv, js)) {
      CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
      return;
    }
  }

  int g = ClampUpgradeTableGrade(gr);
  int l = (int)ul;

  float sp = gS[g][l];
  if (sp < 0)
    sp = 25.0f;
  float dp = gD[g][l];
  if (dp < 0)
    dp = 100.0f;
  float up = gU[g][l];
  if (up < 0)
    up = 0.0f;

  if ((rand() % 100) < (int)sp) {
    // SUCCESS: cheat flag → call original under native grade clamp guard
    unsigned char *pch = (unsigned char *)((uintptr_t)pP + 0xB8F0);
    unsigned char old = *pch;
    *pch = 1;
    CallOriginalUpgradeSafe(pP, pT, pTo, pU, jN, pJ);
    *pch = old;
  } else {
    // FAILURE: consume talik + jewels, then handle destroy/downgrade
    unsigned char tsdx = *(unsigned char *)((uintptr_t)talik + 0x31);
    fEA(pP, 0, tsdx, -1, 0, 0);
    for (unsigned char i = 0; i < jN && i < 4; i++) {
      unsigned short js = *(unsigned short *)((uintptr_t)pJ + i * 4 + 1);
      void *jewel = fGS(inv, js);
      if (jewel) {
        unsigned char jsdx = *(unsigned char *)((uintptr_t)jewel + 0x31);
        fEA(pP, 0, jsdx, -1, 0, 0);
      }
    }

    unsigned char err = 0;
    int roll = rand() % 100;

    if (roll < (int)dp) {
      // DESTROY path
      if (gPrtEnabled && gPrtD &&
          ScanForItem(pP, lst, gPrtDTC, gPrtDWI, gConsumeItem, maxSlots)) {
        err = 100; // protected
      } else {
        fED(pP, sc, sdx, 0, 1, "UpgradeRate");
        err = 102;
      }
    } else if (roll < (int)(dp + up)) {
      // DOWNGRADE path
      bool prot = gPrtEnabled && gPrtU &&
                  ScanForItem(pP, lst, gPrtUTC, gPrtUWI, gConsumeItem, maxSlots);
      if (prot || ul == 0) {
        err = 100; // protected or can't downgrade +0
      } else {
        fEU(pP, 2, sc, sdx, fBS(0));
        err = 101;
      }
    } else {
      err = 100; // fallback safe
    }
    fSM(pP, err);
  }
}

void Install() {
  if (gHooked)
    return;
  uintptr_t b = (uintptr_t)GetModuleHandle(NULL);
  if (!b)
    return;
  if (!gGetItemGradeHooked) {
    if (MH_CreateHook((void *)(b + 0x19400), &hkGetItemGrade,
                      (void **)&g_OrigGetItemGrade) == MH_OK) {
      MH_EnableHook((void *)(b + 0x19400));
      gGetItemGradeHooked = true;
    } else {
      printf("[UpgradeRateAndProtection] GetItemGrade Hook FAILED\n");
    }
  }
  if (MH_CreateHook((void *)(b + 0x7BA10), &Detour, (void **)&g_Orig) ==
      MH_OK) {
    MH_EnableHook((void *)(b + 0x7BA10));
    gHooked = true;
  } else {
    printf("[UpgradeRateAndProtection] Hook FAILED\n");
  }
}

} // namespace UpgradeRateAndProtection
} // namespace Mods
