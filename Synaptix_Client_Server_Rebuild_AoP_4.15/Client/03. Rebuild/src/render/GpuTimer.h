#pragma once

#include "render/RenderDevice.h"

#include <memory>
#include <optional>

namespace synaptix::render
{
// GPU time between Begin() and End() using a ring of four disjoint/timestamp query sets. Results are read without
// blocking, so they arrive a few frames late; disjoint samples are discarded.
class GpuTimer final : public IDeviceResource
{
public:
    explicit GpuTimer(RenderDevice& device);
    ~GpuTimer() override;
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    [[nodiscard]] core::Result<void> Initialize();
    void Begin();
    void End();
    [[nodiscard]] std::optional<double> ConsumeMilliseconds();

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;

private:
    struct Gpu;

    RenderDevice& device_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Gpu> gpu_;
};
} // namespace synaptix::render
