#ifndef SYNAPTIX_PLAYER_H
#define SYNAPTIX_PLAYER_H

#include "core/Globals.h"
#include <iostream>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// =========================================================
// REVERSED STRUCTURES
// =========================================================

// 1. CGameObject (Base) - Size 0xC0
// Verified Offsets: m_bLive (0x18 is 01, Verified), m_fCurPos (0x30 is Float,
// Verified)
struct CGameObject {
  void *vtbl;                 // 0x00
  void *m_pRecordSet;         // 0x08
  char m_ObjID[4];            // 0x10
  unsigned int m_dwObjSerial; // 0x14
  bool m_bLive;               // 0x18 (Hex: 01)
  char pad_1[23];             // 0x19 - 0x2F (Length 23 bytes to reach 0x30)
  float m_fCurPos[3];         // 0x30 (Hex: 23 81 AD C5 = -5552.1)
  char pad_2[132];            // 0x3C - 0xC0 (Padding to end)
};

// 2. CItemBox (Derived) - Size 0x180
struct CItemBox : public CGameObject {
  // 0xC0 starts here
  unsigned int m_dwOwnerSerial;   // 0xC0
  unsigned __int16 m_wOwnerIndex; // 0xC4
  char pad_align[2];              // 0xC6 -> 0xC8
  char pad_rest[0x180 - 0xC8];    // 0xB8 (Fill to 0x180)
};

// 3. CPlayer Stub
class CPlayer : public CGameObject {
public:
  // 0xC0 starts here (Inherited from CGameObject)
  // We need to verify if CPlayer actually follows CGameObject layout at 0x00.
  // Based on usage in CItemBox and generic game object lists, likely yes.
  // Padding adjusted: 0x1000 total size minus 0xC0 base.
  char unknown_pad[0x1000 - 0xC0];
};

// =========================================================
// SYNAPTIX WRAPPER CLASS
// =========================================================

class SynaptixPlayer {
public:
  static const char *className;
  static void Register(lua_State *L);
  static void OnGameLoop(void *pPlayer);
  static CPlayer* GetNative(int idx);
  void Debug_DumpMemory(int offset, int size);
  static SynaptixPlayer *Check(lua_State *L, int n);

  // Factory
  static int Get(lua_State *L);

  static int Debug_DumpStats(lua_State *L);

  CPlayer *m_pPlayer; // Typed pointer

  SynaptixPlayer(void *ptr);

  // Lua Methods
  static int HasEffect(lua_State *L);
  static int AutoLoot(lua_State *L);
  static int GetName(lua_State *L);
  static int GetSerial(lua_State *L);          // Object Serial (0x14)
  static int GetCharacterSerial(lua_State *L); // DB Serial (0x7A0)

  // New Methods
  static int GetPosition(lua_State *L);
  static int GetMoney(lua_State *L);
  static int SetMoney(lua_State *L);
  static int SetGrade(lua_State *L);
  static int SendSystemMessage(lua_State *L);
  static int GetAddress(lua_State *L);

  // New Bindings (Requested)
  static int GetLevel(lua_State *L);
  static int GetHP(lua_State *L);
  static int GetFP(lua_State *L);
  static int GetSP(lua_State *L);
  static int GetDefense(lua_State *L);
  static int GetAnimusLevel(lua_State *L);
  static int GetMaxHP(lua_State *L);
  static int GetMaxFP(lua_State *L);
  static int GetMaxSP(lua_State *L);
  static int IsPremium(lua_State *L);
  static int IsGM(lua_State *L);
  static int GetGrade(lua_State *L);
  static int Debug_AnalyzePlayer(lua_State *L);
  static int Lua_DumpMemory(lua_State *L);
};

#endif // SYNAPTIX_PLAYER_H
