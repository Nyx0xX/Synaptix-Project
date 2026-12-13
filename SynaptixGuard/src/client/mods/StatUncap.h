#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"
#include <cstdint>

namespace Mods {

class ModStatUncap : public IClientMod {
public:
    const char* Name() const override { return ModNames::StatUncap; }

    void Init() override;
    bool CanDisable() const override { return false; }
};

} // namespace Mods
