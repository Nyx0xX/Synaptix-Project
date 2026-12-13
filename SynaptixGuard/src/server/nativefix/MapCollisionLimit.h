#pragma once
#include "core/Extension.h"

// =========================================================
// MAP TWEAKS: Configure Total Map Limits Dynamically
// =========================================================

class Twk_Map : public ISynaptixExtension {
public:
    const char* GetName() override { return "Map Tweaks"; }
    void Install(uintptr_t baseAddr) override;
};
