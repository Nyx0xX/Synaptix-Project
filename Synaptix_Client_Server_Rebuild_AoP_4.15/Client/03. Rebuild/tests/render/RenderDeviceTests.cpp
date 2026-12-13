#include "TestHarness.h"

#include "app/Window.h"
#include "render/RenderDevice.h"
#include "render/RenderDeviceNative.h"
#include "render/SceneTarget.h"
#include "render/TestScene.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace synaptix;

namespace
{
bool DrawFrame(render::RenderDevice& device, render::SceneTarget& scene, render::TestScene& testScene, double time,
               bool present)
{
    const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};
    device.BeginFrame(clear);
    if (!scene.Begin(clear))
    {
        return false;
    }
    testScene.Draw(scene, time);
    scene.ResolveToBackBuffer();
    if (!present)
    {
        return true;
    }
    const render::RenderDevice::PresentResult result = device.Present(false);
    return result != render::RenderDevice::PresentResult::DeviceLost;
}
} // namespace

SYN_TEST(RenderDevice, DebugInstrumentationDetectsMisuseAndLiveObjects)
{
    core::Log log;
    app::WindowDesc windowDesc;
    windowDesc.hidden = true;
    windowDesc.clientWidth = 320;
    windowDesc.clientHeight = 200;
    auto windowResult = app::Window::Create(windowDesc);
    SYN_REQUIRE(windowResult);
    std::unique_ptr<app::Window> window = std::move(windowResult).TakeValue();

    render::RenderDeviceDesc desc;
    desc.nativeWindow = window->NativeHandle();
    desc.width = window->ClientWidth();
    desc.height = window->ClientHeight();
    desc.enableDebugLayer = true;
    desc.useWarp = true;
    auto created = render::RenderDevice::Create(desc, log);
    if (!created && created.GetError().message.find(render::kDebugLayerMissingText) != std::string::npos)
    {
        SYN_SKIP(created.GetError().message);
    }
    SYN_REQUIRE(created);
    std::unique_ptr<render::RenderDevice> device = std::move(created).TakeValue();

    class Collect : public core::LogSink
    {
    public:
        void Write(core::LogLevel, std::string_view line) override { lines.emplace_back(line); }
        std::vector<std::string> lines;
    };
    const auto sink = std::make_shared<Collect>();
    log.SetLevel(core::LogLevel::Debug);
    log.AddSink(sink);
    const std::uint32_t whileAlive = render::ReportLiveGraphicsObjects(log);
    if (whileAlive == 0)
    {
        for (const std::string& line : sink->lines)
        {
            ctx.Note(line);
        }
    }
    SYN_CHECK(whileAlive > 0);

    NativeContext(*device)->ClearState();
    NativeContext(*device)->Draw(3, 0);
    const render::DebugMessageCounts counts = device->DrainDebugMessages();
    SYN_CHECK(counts.corruption + counts.error + counts.warning > 0);

    device.reset();
    window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(log), 0u);
}

SYN_TEST(RenderDevice, WarpWithDebugLayerFullLifecycle)
{
    core::Log log;
    SYN_REQUIRE(log.OpenFile(ctx.TempDir() / "render.log", false).Ok());

    app::WindowDesc windowDesc;
    windowDesc.hidden = true;
    windowDesc.clientWidth = 640;
    windowDesc.clientHeight = 360;
    auto windowResult = app::Window::Create(windowDesc);
    SYN_REQUIRE(windowResult);
    std::unique_ptr<app::Window> window = std::move(windowResult).TakeValue();

    render::RenderDeviceDesc desc;
    desc.nativeWindow = window->NativeHandle();
    desc.width = window->ClientWidth();
    desc.height = window->ClientHeight();
    desc.enableDebugLayer = true;
    desc.useWarp = true;
    auto created = render::RenderDevice::Create(desc, log);
    if (!created && created.GetError().message.find(render::kDebugLayerMissingText) != std::string::npos)
    {
        SYN_SKIP(created.GetError().message);
    }
    SYN_REQUIRE(created);
    std::unique_ptr<render::RenderDevice> device = std::move(created).TakeValue();
    SYN_CHECK(device->Adapter().software);
    SYN_CHECK_EQ(device->BackBufferWidth(), 640u);
    SYN_CHECK_EQ(device->BackBufferHeight(), 360u);
    SYN_CHECK_EQ(device->DeviceEpoch(), 0u);

    auto scene = std::make_unique<render::SceneTarget>(*device, 0.75);
    auto testScene = std::make_unique<render::TestScene>(*device);
    SYN_REQUIRE(scene->Initialize().Ok());
    SYN_REQUIRE(testScene->Initialize().Ok());

    for (int i = 0; i < 5; ++i)
    {
        SYN_REQUIRE(DrawFrame(*device, *scene, *testScene, i * 0.1, true));
    }
    SYN_CHECK_EQ(scene->Width(), 480u);
    SYN_CHECK_EQ(scene->Height(), 270u);

    SYN_REQUIRE(device->Resize(800, 450).Ok());
    SYN_CHECK_EQ(device->BackBufferWidth(), 800u);
    SYN_REQUIRE(DrawFrame(*device, *scene, *testScene, 1.0, true));
    SYN_CHECK_EQ(scene->Width(), 600u);
    SYN_REQUIRE(device->Resize(0, 0).Ok());
    SYN_CHECK_EQ(device->BackBufferWidth(), 800u);
    SYN_REQUIRE(device->Resize(512, 288).Ok());
    SYN_CHECK_EQ(device->BackBufferHeight(), 288u);
    SYN_REQUIRE(DrawFrame(*device, *scene, *testScene, 1.1, true));

    device->SimulateDeviceLost();
    SYN_CHECK(device->IsDeviceLost());
    SYN_CHECK(device->Present(false) == render::RenderDevice::PresentResult::DeviceLost);
    SYN_REQUIRE(device->Recreate().Ok());
    SYN_CHECK(!device->IsDeviceLost());
    SYN_CHECK_EQ(device->DeviceEpoch(), 1u);
    SYN_CHECK_EQ(device->BackBufferWidth(), 512u);
    for (int i = 0; i < 3; ++i)
    {
        SYN_REQUIRE(DrawFrame(*device, *scene, *testScene, 2.0 + i * 0.1, true));
    }

    SYN_REQUIRE(DrawFrame(*device, *scene, *testScene, 3.0, false));
    std::uint32_t captureWidth = 0;
    std::uint32_t captureHeight = 0;
    auto pixels = device->CaptureBackBufferRgba(captureWidth, captureHeight);
    SYN_REQUIRE(pixels);
    SYN_CHECK_EQ(captureWidth, device->BackBufferWidth());
    SYN_CHECK_EQ(captureHeight, device->BackBufferHeight());
    SYN_REQUIRE(pixels.Value().size() == std::size_t(captureWidth) * captureHeight * 4);
    const std::vector<std::uint8_t>& data = pixels.Value();
    bool allSame = true;
    for (std::size_t i = 4; i < data.size() && allSame; i += 4)
    {
        allSame = std::equal(data.begin(), data.begin() + 4, data.begin() + static_cast<std::ptrdiff_t>(i));
    }
    SYN_CHECK(!allSame);
    SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);

    const render::DebugMessageCounts counts = device->DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption, 0u);
    SYN_CHECK_EQ(counts.error, 0u);
    SYN_CHECK_EQ(counts.warning, 0u);
    for (const std::string& text : device->DebugMessageTexts())
    {
        ctx.Note("debug message: " + text);
    }

    testScene.reset();
    scene.reset();
    device.reset();
    window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(log), 0u);
}
