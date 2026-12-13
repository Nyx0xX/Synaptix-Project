#pragma once
#include "core/IClientMod.h"
namespace Mods {
class NativeFont final : public IClientMod {
public:
    static NativeFont& Get();
    // Install before the engine builds its native font cache, not from Render.
    static void InstallEarly();
    const char* Name() const override;
    void Init() override;
    void SetEnabled(bool enabled) override;
};
}
