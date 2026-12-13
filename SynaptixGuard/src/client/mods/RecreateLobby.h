#pragma once
#include "core/IClientMod.h"
#include <cstdint>
#include <atomic>
namespace Mods {
class RecreateLobby final : public IClientMod {
public:
    // Pure state contracts also exercised by the compiled input/routing tests.
    static bool ReleaseOwnedPress(uintptr_t& owner, uintptr_t firstButton) {
        for (unsigned i = 0; i < 3; ++i) {
            if (owner && owner == firstButton + 300 * i) { owner = 0; return true; }
        }
        return false;
    }
    class RearmGate {
        unsigned cleanUpdates_ = 0;
    public:
        void Reset() { cleanUpdates_ = 0; }
        bool Observe(bool eligible, bool physicalUp, bool nativeClean) {
            if (!eligible || !physicalUp || !nativeClean) { Reset(); return false; }
            if (cleanUpdates_ < 2) ++cleanUpdates_;
            return cleanUpdates_ == 2;
        }
    };
    class LifecycleEpochs {
        std::atomic<unsigned> layout_{1}, input_{1};
    public:
        unsigned Layout() const { return layout_.load(); }
        unsigned Input() const { return input_.load(); }
        void FocusLost() { input_.fetch_add(1); }
        void LayoutChanged() { layout_.fetch_add(1); input_.fetch_add(1); }
    };
    class PressLease {
        uintptr_t button_ = 0;
        unsigned generation_ = 0, epoch_ = 0;
    public:
        void Cancel() { button_ = 0; }
        void Arm(uintptr_t button, unsigned generation, unsigned epoch, bool eligible) {
            button_ = eligible ? button : 0; generation_ = generation; epoch_ = epoch;
        }
        bool Consume(uintptr_t button, unsigned generation, unsigned epoch, bool eligible) {
            const bool allow = eligible && button_ && button_ == button && generation_ == generation && epoch_ == epoch;
            Cancel(); return allow;
        }
    };
    class RoutingGate {
        unsigned phase_ = 0, samples_ = 0;
    public:
        void Begin(bool eligible) { phase_ = eligible ? 1u : 0u; if (!eligible) samples_ = 0; }
        void Plain() { if (phase_ == 1) phase_ = 2; }
        void Title() { if (phase_ == 2) phase_ = 3; }
        void End() { samples_ = phase_ == 3 ? (samples_ < 3 ? samples_ + 1 : 3) : 0; phase_ = 0; }
        bool Ready() const { return samples_ >= 3; }
        unsigned Samples() const { return samples_; }
    };
    static bool CanRetainLayout(int state, bool layoutReady) {
        return layoutReady && (state == 9 || state == 10); // Lobby and Credits share the lobby instance.
    }
    static RecreateLobby& Get();
    const char* Name() const override;
    void Init() override;
    void Update(int state) override;
    void Render(int state) override;
    void SetEnabled(bool enabled) override;
    void Shutdown() override;
    static void InvalidateInput();
    static void InvalidateLayout();
    static void DeviceReady(bool ready);
    static void ObserveEndScene(unsigned width, unsigned height);
    static void FinishFrame();
};
}
