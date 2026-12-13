#include "mods/AutoLoot.h"
#include "mods/MaxStackSize.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Logger.h"
#include "MinHook.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace AutoLoot {

typedef float(__fastcall *tGetEff_Have)(void *pEP, unsigned int nParamIndex);
struct CPlayer;
struct CMonster;
struct CItemBox;
struct CPartyPlayer;
typedef bool(__fastcall *tIsRidingUnit)(void *pPlayer);
typedef bool(__fastcall *tIsSiegeMode)(void *pPlayer);
typedef bool(__fastcall *tIsPartyMode)(void *pPartyMgr);
typedef bool(__fastcall *tIsBossMonster)(void *pMonster);
typedef void(__fastcall *tTakeGroundingItem)(CPlayer *, CItemBox *,
                                             unsigned short);
typedef void(__fastcall *tCheckLootItem)(CMonster *, CPlayer *);
typedef char(__fastcall *tItemBoxCreate)(void *, void *, bool);
typedef void *(__fastcall *tGetPtrFromItemInfo)(void *, unsigned char,
                                                unsigned short);

static tGetEff_Have oGetEff_Have = nullptr;
static tTakeGroundingItem oTakeGroundingItem = nullptr;
static tCheckLootItem oCheckLootItem = nullptr;
static tItemBoxCreate oItemBoxCreate = nullptr;
static tIsRidingUnit oIsRidingUnit = nullptr;
static tIsSiegeMode oIsSiegeMode = nullptr;
static tIsPartyMode oIsPartyMode = nullptr;
static tIsBossMonster oIsBossMonster = nullptr;
static tGetPtrFromItemInfo oGetPtrFromItemInfo = nullptr;

// Offsets verified from IDA Local Types (ZoneServer PDB)
constexpr uintptr_t OFFSET_m_dwObjSerial = 0x14;
constexpr uintptr_t OFFSET_m_bCorpse = 0x20;
constexpr uintptr_t OFFSET_m_fCurPos = 0x28;
constexpr uintptr_t OFFSET_m_pCurMap = 0x58; // CGameObject::m_pCurMap
constexpr uintptr_t OFFSET_m_nMapIndex = 0x0C; // CMapData::m_nMapIndex
constexpr uintptr_t OFFSET_ItemBox_m_fCurPos = 0x28;
constexpr uintptr_t OFFSET_ItemBox_m_dwOwnerSerial = 0xC0;
constexpr uintptr_t OFFSET_EP = 0x708;
constexpr uintptr_t OFFSET_m_pPartyMgr = 0x798;
constexpr uintptr_t OFFSET_m_Param = 0x7A0;
constexpr uintptr_t OFFSET_m_dbInven = 0x80B;
constexpr uintptr_t OFFSET_m_pmTwr = 0xAF58;
constexpr uintptr_t OFFSET_LastTakeTime = 0xBD90;
constexpr uintptr_t OFFSET_m_pRecalledAnimusChar = 0xBE08;
constexpr uintptr_t OFFSET_m_Item = 0x148;
constexpr uintptr_t SCON_TABLECODE = 0x01;
constexpr uintptr_t SCON_ITEMIDX = 0x03;
constexpr uintptr_t SCON_DUR = 0x05;
constexpr uintptr_t SCON_SERIAL = 0x11;

#define MAX_BOXES 64
static thread_local CItemBox *g_BoxQueue[MAX_BOXES];
static thread_local int g_nBoxCount = 0;
static thread_local CPlayer *g_ActiveOwner = nullptr;

struct AutoLootConfig {
  bool Enabled, RequireJade, NoParty, NeedFreeSlot;
  float MaxDistance;
  bool NoBoss, NoMAU, NoAnimus, NoSiegeMode, NoTowers, NoDead;
};
static AutoLootConfig g_Config = {};

// ----------------------------------------------------------------------------
// Channel No-Drop: suppress monster item drops on designated maps (_Ch2/_Ch3)
// ----------------------------------------------------------------------------
constexpr int MAX_CHANNEL_MAPS = 256;
static std::string g_MapCodes[MAX_CHANNEL_MAPS];
static int g_MapCodeCount = 0;
static bool g_MapCodesLoaded = false;
static bool g_NoDropMap[MAX_CHANNEL_MAPS] = {};
static bool g_NoDropEnabled = true;

static void EnsureMapCodesLoaded() {
  if (g_MapCodesLoaded)
    return;
  g_MapCodesLoaded = true;
  FILE *fp = std::fopen(".\\Map\\Map_Data.spt", "rb");
  if (!fp)
    return;
  char line[1024];
  while (std::fgets(line, sizeof(line), fp) && g_MapCodeCount < MAX_CHANNEL_MAPS) {
    if (line[0] != '*')
      continue;
    char *p = line + 1;
    while (*p == '\t' || *p == ' ')
      ++p;
    char *end = p;
    while (*end && *end != '\t' && *end != ' ' && *end != '\r' && *end != '\n')
      ++end;
    if (end > p) {
      g_MapCodes[g_MapCodeCount++] = std::string(p, static_cast<size_t>(end - p));
    }
  }
  std::fclose(fp);
}

static bool EndsWith(const std::string &s, const std::string &suf) {
  if (suf.empty() || s.size() < suf.size())
    return false;
  return s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

static void LoadChannelNoDropConfig() {
  EnsureMapCodesLoaded();
  std::vector<std::string> suffixes = {"_Ch2", "_Ch3"};
  std::vector<std::string> explicitMaps;
  bool enabled = true;

  if (L_Main) {
    lua_getglobal(L_Main, "System_Mod_ChannelNoDrop");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "Config");
      if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "Enabled");
        if (lua_isboolean(L_Main, -1))
          enabled = lua_toboolean(L_Main, -1) != 0;
        lua_pop(L_Main, 1);

        lua_getfield(L_Main, -1, "Suffixes");
        if (lua_istable(L_Main, -1)) {
          suffixes.clear();
          int n = (int)lua_objlen(L_Main, -1);
          for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L_Main, -1, i);
            if (lua_isstring(L_Main, -1))
              suffixes.emplace_back(lua_tostring(L_Main, -1));
            lua_pop(L_Main, 1);
          }
        }
        lua_pop(L_Main, 1);

        lua_getfield(L_Main, -1, "Maps");
        if (lua_istable(L_Main, -1)) {
          int n = (int)lua_objlen(L_Main, -1);
          for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L_Main, -1, i);
            if (lua_isstring(L_Main, -1))
              explicitMaps.emplace_back(lua_tostring(L_Main, -1));
            lua_pop(L_Main, 1);
          }
        }
        lua_pop(L_Main, 1);
      }
      lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);
  }

  g_NoDropEnabled = enabled;
  for (int i = 0; i < MAX_CHANNEL_MAPS; ++i)
    g_NoDropMap[i] = false;
  if (!enabled)
    return;

  for (int i = 0; i < g_MapCodeCount; ++i) {
    const std::string &code = g_MapCodes[i];
    bool hit = false;
    for (const auto &suf : suffixes) {
      if (EndsWith(code, suf)) {
        hit = true;
        break;
      }
    }
    if (!hit) {
      for (const auto &m : explicitMaps) {
        if (code == m) {
          hit = true;
          break;
        }
      }
    }
    g_NoDropMap[i] = hit;
  }
}

static inline bool IsNoDropMap(CMonster *pMonster) {
  if (!g_NoDropEnabled || !pMonster)
    return false;
  void *pCurMap = *(void **)((uintptr_t)pMonster + OFFSET_m_pCurMap);
  if (!pCurMap)
    return false;
  int mapIdx = *(int *)((uintptr_t)pCurMap + OFFSET_m_nMapIndex);
  if (mapIdx < 0 || mapIdx >= g_MapCodeCount)
    return false;
  return g_NoDropMap[mapIdx];
}

static void LoadConfigFromLua() {
  if (!L_Main)
    return;
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  g_Config.Enabled = true;
  g_Config.RequireJade = true;
  g_Config.MaxDistance = 300.0f;
  g_Config.NoBoss = false;
  g_Config.NoParty = false;
  g_Config.NeedFreeSlot = true;
  g_Config.NoMAU = false;
  g_Config.NoAnimus = false;
  g_Config.NoSiegeMode = false;
  g_Config.NoTowers = false;
  g_Config.NoDead = true;
  lua_getglobal(L_Main, "System_Mod_AutoLoot");
  if (!lua_istable(L_Main, -1)) {
    lua_pop(L_Main, 1);
    return;
  }
  lua_getfield(L_Main, -1, "Config");
  if (!lua_istable(L_Main, -1)) {
    lua_pop(L_Main, 2);
    return;
  }
  auto rb = [&](const char *k, bool d) {
    lua_getfield(L_Main, -1, k);
    bool v = lua_isboolean(L_Main, -1) ? lua_toboolean(L_Main, -1) != 0 : d;
    lua_pop(L_Main, 1);
    return v;
  };
  auto rn = [&](const char *k, float d) {
    lua_getfield(L_Main, -1, k);
    float v = lua_isnumber(L_Main, -1) ? (float)lua_tonumber(L_Main, -1) : d;
    lua_pop(L_Main, 1);
    return v;
  };
  g_Config.Enabled = rb("Enabled", true);
  g_Config.RequireJade = rb("RequireJade", true);
  g_Config.MaxDistance = rn("MaxDistance", 300.0f);
  g_Config.NoBoss = rb("NoBoss", false);
  g_Config.NoParty = rb("NoParty", false);
  g_Config.NeedFreeSlot = rb("NeedFreeSlot", true);
  g_Config.NoMAU = rb("NoMAU", false);
  g_Config.NoAnimus = rb("NoAnimus", false);
  g_Config.NoSiegeMode = rb("NoSiegeMode", false);
  g_Config.NoTowers = rb("NoTowers", false);
  g_Config.NoDead = rb("NoDead", true);
  lua_pop(L_Main, 2);
}

static inline bool IsCorpse(void *p) {
  return *(bool *)((uintptr_t)p + OFFSET_m_bCorpse);
}
static inline bool HasAutoLootJade(CPlayer *pP) {
  if (!oGetEff_Have)
    return false;
  void *pEP = (char *)pP + OFFSET_EP;
  bool *pLk = (bool *)((uintptr_t)pEP + 0x08);
  bool b = *pLk;
  *pLk = false;
  float f = oGetEff_Have(pEP, 83);
  *pLk = b;
  return f > 0.0f;
}

static unsigned short FindStackSerial(CPlayer *pOwner, void *pBox) {
  if (!pOwner || !pBox)
    return 0xFFFF;
  unsigned char *bi = (unsigned char *)pBox + OFFSET_m_Item;
  unsigned char tc = bi[SCON_TABLECODE];
  unsigned short wi = *(unsigned short *)(bi + SCON_ITEMIDX);
  uint64_t boxDur = *(uint64_t *)(bi + SCON_DUR);
  if (boxDur == 0)
    boxDur = 1;

  void *pInv = (void *)((uintptr_t)pOwner + OFFSET_m_dbInven);
  int nUsed = *(int *)((uintptr_t)pInv + 0x04);
  uintptr_t pList = *(uintptr_t *)((uintptr_t)pInv + 0x0C);
  uint64_t maxCap = (uint64_t)SynaptixMaxStackSize::GetMaxStack();

  if (pList && nUsed > 0 && nUsed <= 100) {
    for (int i = 0; i < nUsed; ++i) {
      uintptr_t item = pList + (uintptr_t)i * 0x32;
      unsigned char bLoad = *(unsigned char *)(item + 0x00);
      if (!bLoad)
        continue;
      unsigned char itemTc = *(unsigned char *)(item + SCON_TABLECODE);
      unsigned short itemWi = *(unsigned short *)(item + SCON_ITEMIDX);
      if (itemTc == tc && itemWi == wi) {
        bool bLock = *(bool *)(item + 0x13);
        if (bLock)
          continue;
        unsigned __int64 pDur = *(unsigned __int64 *)(item + SCON_DUR);
        unsigned short pSer = *(unsigned short *)(item + SCON_SERIAL);
        if (pDur + boxDur <= maxCap) {
          return pSer;
        }
      }
    }
  } else if (oGetPtrFromItemInfo) {
    void *pFound = oGetPtrFromItemInfo(pInv, tc, wi);
    if (pFound) {
      unsigned char pLoad = *(unsigned char *)((uintptr_t)pFound + 0x00);
      unsigned __int64 pDur = *(unsigned __int64 *)((uintptr_t)pFound + SCON_DUR);
      unsigned short pSer = *(unsigned short *)((uintptr_t)pFound + SCON_SERIAL);
      if (pLoad && pDur + boxDur <= maxCap)
        return pSer;
    }
  }

  return 0xFFFF;
}

static void FlushBoxQueue(CPlayer *pOwner) {
  if (g_nBoxCount == 0 || !pOwner || !oTakeGroundingItem)
    return;
  unsigned int ownerSerial =
      *(unsigned int *)((uintptr_t)pOwner + OFFSET_m_dwObjSerial);
  for (int i = 0; i < g_nBoxCount; i++) {
    CItemBox *pBox = g_BoxQueue[i];
    if (!pBox)
      continue;
    unsigned int boxOwnerSerial =
        *(unsigned int *)((uintptr_t)pBox + OFFSET_ItemBox_m_dwOwnerSerial);
    if (boxOwnerSerial != ownerSerial && boxOwnerSerial != 0xFFFFFFFF)
      continue;
    unsigned short ws = FindStackSerial(pOwner, pBox);
    DWORD now = GetTickCount();
    *(volatile DWORD *)((uintptr_t)pOwner + OFFSET_LastTakeTime) =
        (now > 0x200) ? now - 0x200 : 0;
    float *pp = (float *)((uintptr_t)pOwner + OFFSET_m_fCurPos);
    float *pb = (float *)((uintptr_t)pBox + OFFSET_ItemBox_m_fCurPos);
    pb[0] = pp[0];
    pb[1] = pp[1];
    pb[2] = pp[2];
    oTakeGroundingItem(pOwner, pBox, ws);
  }
  g_nBoxCount = 0;
}

void __fastcall hkCheckLootItem(CMonster *pThis, CPlayer *pOwner) {
  LoadConfigFromLua();
  {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    LoadChannelNoDropConfig();
  }
  if (IsNoDropMap(pThis)) {
    return; // Channel No-Drop: EXP stays normal, monster drops suppressed
  }
  bool bDo = false;
  if (g_Config.Enabled && pOwner) {
    bool pass = true;
    if (pass && g_Config.RequireJade && !HasAutoLootJade(pOwner))
      pass = false;
    if (pass && g_Config.NoDead && IsCorpse(pOwner))
      pass = false;
    if (pass && g_Config.NoMAU && oIsRidingUnit && oIsRidingUnit(pOwner))
      pass = false;
    if (pass && g_Config.NoSiegeMode && oIsSiegeMode && oIsSiegeMode(pOwner))
      pass = false;
    if (pass && g_Config.NoParty && oIsPartyMode) {
      void *pPM = *(void **)((uintptr_t)pOwner + OFFSET_m_pPartyMgr);
      if (pPM && oIsPartyMode(pPM))
        pass = false;
    }
    if (pass && g_Config.NoAnimus) {
      void *pAC = *(void **)((uintptr_t)pOwner + OFFSET_m_pRecalledAnimusChar);
      if (pAC)
        pass = false;
    }
    if (pass && g_Config.NoBoss && oIsBossMonster && oIsBossMonster(pThis))
      pass = false;
    if (pass && g_Config.NoTowers) {
      if (*(int *)((uintptr_t)pOwner + OFFSET_m_pmTwr) > 0)
        pass = false;
    }
    if (pass) {
      bDo = true;
      g_ActiveOwner = pOwner;
      g_nBoxCount = 0;
    }
  }
  oCheckLootItem(pThis, pOwner);
  if (bDo) {
    FlushBoxQueue(pOwner);
    g_ActiveOwner = nullptr;
  }
}

char __fastcall hkItemBoxCreate(void *pBox, void *pParam, bool bHide) {
  char r = oItemBoxCreate(pBox, pParam, bHide);
  if (!r)
    return 0;
  if (g_ActiveOwner && g_nBoxCount < MAX_BOXES) {
    unsigned int ownerSerial =
        *(unsigned int *)((uintptr_t)g_ActiveOwner + OFFSET_m_dwObjSerial);
    unsigned int boxOwnerSerial =
        *(unsigned int *)((uintptr_t)pBox + OFFSET_ItemBox_m_dwOwnerSerial);
    if (boxOwnerSerial == ownerSerial || boxOwnerSerial == 0xFFFFFFFF) {
      g_BoxQueue[g_nBoxCount++] = (CItemBox *)pBox;
    }
  }
  return 1;
}

void Install() {
  uintptr_t b = (uintptr_t)GetModuleHandle(NULL);
  if (!b) {
    printf("[AutoLoot] ERROR: No module base.\n");
    return;
  }
  oGetEff_Have = (tGetEff_Have)(b + RVA::GetEff_Have);
  oTakeGroundingItem = (tTakeGroundingItem)(b + RVA::TakeGroundingItem);
  oIsRidingUnit = (tIsRidingUnit)(b + RVA::IsRidingUnit);
  oIsSiegeMode = (tIsSiegeMode)(b + RVA::IsSiegeMode);
  oCheckLootItem = (tCheckLootItem)(b + 0xF3E30);
  oItemBoxCreate = (tItemBoxCreate)(b + 0x10E670);
  oGetPtrFromItemInfo = (tGetPtrFromItemInfo)(b + 0xC7CD0);
  oIsPartyMode = (tIsPartyMode)(b + 0x1CA50);
  oIsBossMonster = (tIsBossMonster)(b + 0x50850);
  if (!oGetEff_Have || !oTakeGroundingItem || !oCheckLootItem) {
    printf("[AutoLoot] RVA resolution failed.\n");
    return;
  }
  MH_STATUS s;
  s = MH_CreateHook((LPVOID)(b + 0xF3E30), (LPVOID)&hkCheckLootItem,
                    (LPVOID *)&oCheckLootItem);
  if (s != MH_OK) {
    printf("[AutoLoot] CheckLootItem hook fail: %d\n", s);
    return;
  }
  MH_EnableHook((LPVOID)(b + 0xF3E30));
  s = MH_CreateHook((LPVOID)(b + 0x10E670), (LPVOID)&hkItemBoxCreate,
                    (LPVOID *)&oItemBoxCreate);
  if (s != MH_OK) {
    printf("[AutoLoot] CItemBox::Create hook fail: %d\n", s);
    return;
  }
  MH_EnableHook((LPVOID)(b + 0x10E670));
  if (SynaptixCore::IsDebugMode())
    printf("[AutoLoot] AutoLoot module active (11 gates).\n");
}

} // namespace AutoLoot
} // namespace Mods
