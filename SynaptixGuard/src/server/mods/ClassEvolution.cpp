#include "mods/ClassEvolution.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "hooks/Patches.h"
#include <stdio.h>
#include <windows.h>

void Twk_Class::Install(uintptr_t baseAddr) {
  // =========================================================
  // 3rd Class Job Unlock Patch (ZoneServer-side)
  // =========================================================
  // Function: CPlayer::pc_CanSelectClassRequest
  // Logic: if (byHistoryRecordNum > 1u) return 3;
  //
  // We change the comparison from 1u to 2u to allow 3rd class.
  // Address (File Offset): 0x65C63
  // Address (RVA): 0x66863
  // Original Byte: 0x01 (cmp ebx, 1)
  // New Byte:      0x02 (cmp ebx, 2)
  // =========================================================

  uintptr_t CLASS_LIMIT_RVA = 0x66863;
  unsigned char newLimit = 0x02;

  SynaptixPatcher::WriteByte(baseAddr + CLASS_LIMIT_RVA, newLimit);

  if (SynaptixCore::IsDebugMode()) {
    char msg[256];
    sprintf_s(msg,
              "[Extension] Twk_Class | 3rd Class Job Unlocked (Limit: 1 -> %d)",
              newLimit);
    SynaptixLog(msg);
  }
}
