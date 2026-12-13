#pragma once

#include "core/MathTypes.h"
#include "render/RenderDevice.h"

#include <cstdint>
#include <memory>
#include <span>

namespace synaptix::render
{
struct ProxyInstance
{
    float x, y, z, scale;
    float yaw;
    std::uint32_t colorRgba;
};
static_assert(sizeof(ProxyInstance) == 24, "ProxyInstance is uploaded as-is");

// Unit boxes (centred on the instance position) drawn with exactly one DrawIndexedInstanced call. The instance
// buffer is dynamic (MAP_WRITE_DISCARD) and grows by doubling. Expects a depth buffer bound by the caller.
class InstancedProxyRenderer final : public IDeviceResource
{
public:
    InstancedProxyRenderer();
    ~InstancedProxyRenderer() override;
    InstancedProxyRenderer(const InstancedProxyRenderer&) = delete;
    InstancedProxyRenderer& operator=(const InstancedProxyRenderer&) = delete;

    [[nodiscard]] core::Result<void> Initialize(RenderDevice& device);
    void Draw(std::span<const ProxyInstance> instances, const core::Mat4& viewProjection);
    [[nodiscard]] std::uint32_t LastInstanceCount() const noexcept { return lastInstanceCount_; }

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;

private:
    struct Gpu;

    [[nodiscard]] core::Result<void> CreateGpu();
    [[nodiscard]] bool EnsureInstanceCapacity(std::uint32_t count);

    RenderDevice* device_ = nullptr;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Gpu> gpu_;
    std::uint32_t instanceCapacity_ = 0;
    std::uint32_t lastInstanceCount_ = 0;
};
} // namespace synaptix::render
