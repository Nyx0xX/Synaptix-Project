#pragma once

namespace Mods {
namespace MasterSkills {
    // Install the binary patches and hooks for Master Skill activation
    void Install();

    // Hook Detour
    char __fastcall Detour_IsSFUsableSFMastery(void *pThis, unsigned char byMasteryCode, int nMasteryIndex);
}
}
