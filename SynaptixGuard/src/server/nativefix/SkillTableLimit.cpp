#include "nativefix/SkillTableLimit.h"
#include "core/Globals.h"
#include "core/Core.h"
#include "hooks/Patches.h"
#include <windows.h>
#include <stdio.h>

void Twk_SkillLimit::Install(uintptr_t baseAddr) {
    // =========================================================
    // Skill.dat Record Count Limit Break (ZoneServer-side)
    // =========================================================
    // CMainThread::check_loaded_data (RVA 0x18D2B0) checks:
    //   if (m_tblEffectData[0].ReadRecordNum() > 77) -> Error!
    //
    // Disassembly at RVA 0x18D393:
    //   83 F8 4D    cmp eax, 0x4D   (77 = 48 basic + 1 item + 4 race + 12 aura + 12 monster)
    //   7E 1A       jle +0x1A
    //
    // In CCR 4.55, max_item_skill_num was expanded from 1 (AF1F1 Booster) to 2+
    // (AF1F1 Booster at Index 48 + AF1F2 Ride Mount at Index 49+).
    // Upgrading 0x4D (77) -> 0x7F (127) at RVA 0x18D395 allows Skill.dat to hold
    // up to 127 records without shifting AF1F1 out of Index 48.

    constexpr uintptr_t SKILL_LIMIT_IMM_RVA = 0x18D395;
    unsigned char newLimit = 0x7F; // 127 records max

    SynaptixPatcher::WriteByte(baseAddr + SKILL_LIMIT_IMM_RVA, newLimit);

    if (SynaptixCore::IsDebugMode()) {
        char msg[256];
        sprintf_s(msg, "[Extension] Twk_SkillLimit | Skill.dat Record Limit: 77 -> %d", (int)newLimit);
        SynaptixLog(msg);
    }
}
