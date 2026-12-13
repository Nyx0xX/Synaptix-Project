#include "nativefix/MapCollisionLimit.h"
#include "core/Globals.h"
#include "core/Core.h"
#include "hooks/Patches.h"
#include <windows.h>
#include <stdio.h>

void Twk_Map::Install(uintptr_t baseAddr) {
    // =========================================================
    // Collision Point Limit Patch (ZoneServer-side)
    // =========================================================
    // CCollLineDraw::InitLine checks: if (m_nPointNum <= 15000)
    // Original value: 15000 (0x3A98)
    // Upgraded value: 30000 (0x7530)
    // This allows maps with more complex collision geometry.
    
    uintptr_t COLL_LIMIT_RVA = 0x13A7F6;
    int32_t newLimit = 30000;
    
    SynaptixPatcher::WriteInt32(baseAddr + COLL_LIMIT_RVA, newLimit);
    
    if (SynaptixCore::IsDebugMode()) {
        char msg[256];
        sprintf_s(msg, "[Extension] Twk_Map | Collision Point Limit: 15000 -> %d", newLimit);
        SynaptixLog(msg);
    }
}
