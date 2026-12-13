#pragma once

#include "render/RenderDevice.h"
#include "render/SceneTarget.h"

#include <memory>

namespace synaptix::render
{
// Checker background plus an animated colour-interpolated triangle, drawn into a SceneTarget that is already
// bound by SceneTarget::Begin. Exists to exercise the pipeline under the debug layer.
class TestScene final : public IDeviceResource
{
public:
    explicit TestScene(RenderDevice& device);
    ~TestScene() override;
    TestScene(const TestScene&) = delete;
    TestScene& operator=(const TestScene&) = delete;

    [[nodiscard]] core::Result<void> Initialize();
    void Draw(const SceneTarget& target, double timeSeconds);

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;

private:
    struct Gpu;

    RenderDevice& device_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Gpu> gpu_;
};
} // namespace synaptix::render
