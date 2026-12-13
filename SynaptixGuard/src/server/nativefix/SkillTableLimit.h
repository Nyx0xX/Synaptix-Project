#pragma once
#include "core/Extension.h"

// =========================================================
// SKILL TABLE LIMIT BREAK: Allow >77 Records in Skill.dat
// =========================================================

class Twk_SkillLimit : public ISynaptixExtension {
public:
    const char* GetName() override { return "Skill Table Limit Break"; }
    void Install(uintptr_t baseAddr) override;
};
