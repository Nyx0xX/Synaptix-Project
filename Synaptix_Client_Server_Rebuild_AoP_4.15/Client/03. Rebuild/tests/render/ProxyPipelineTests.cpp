#include "TestHarness.h"

#include "app/InteractivePlaySession.h"
#include "app/Window.h"
#include "assets/MapFiles.h"
#include "core/Clock.h"
#include "core/File.h"
#include "core/JobSystem.h"
#include "core/Log.h"
#include "core/Text.h"
#include "render/AssetPreviewScene.h"
#include "render/BatchedVfxRenderer.h"
#include "render/GpuTimer.h"
#include "render/InstancedProxyRenderer.h"
#include "render/ModularCharacterRenderer.h"
#include "render/PngWriter.h"
#include "render/RenderDevice.h"
#include "render/RenderDeviceNative.h"
#include "render/SceneTarget.h"
#include "render/ShaderCompile.h"
#include "render/TestScene.h"
#include "render/UiQuadRenderer.h"
#include "render/Wave7PreviewRenderer.h"
#include "render/Wave8RenderParity.h"
#include "render/Wave9RenderEffects.h"
#include "render/Wave10RenderParity.h"
#include "ui/UiSystem.h"
#include "world/BspCollision.h"
#include "world/EntityStore.h"
#include "world/SpatialGrid.h"
#include "world/Visibility.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>

using namespace synaptix;

namespace
{
struct WarpFixture
{
    core::Log log;
    std::unique_ptr<app::Window> window;
    std::unique_ptr<render::RenderDevice> device;
    std::string skipReason;
    std::string failure;
};

std::unique_ptr<WarpFixture> MakeFixture(std::uint32_t width, std::uint32_t height)
{
    auto fixture = std::make_unique<WarpFixture>();
    app::WindowDesc windowDesc;
    windowDesc.hidden = true;
    windowDesc.clientWidth = width;
    windowDesc.clientHeight = height;
    auto window = app::Window::Create(windowDesc);
    if (!window)
    {
        fixture->failure = window.GetError().message;
        return fixture;
    }
    fixture->window = std::move(window).TakeValue();

    render::RenderDeviceDesc desc;
    desc.nativeWindow = fixture->window->NativeHandle();
    desc.width = width;
    desc.height = height;
    desc.enableDebugLayer = true;
    desc.useWarp = true;
    auto device = render::RenderDevice::Create(desc, fixture->log);
    if (!device)
    {
        const std::string& message = device.GetError().message;
        (message.find(render::kDebugLayerMissingText) != std::string::npos ? fixture->skipReason : fixture->failure) =
            message;
        return fixture;
    }
    fixture->device = std::move(device).TakeValue();
    return fixture;
}

core::Mat4 MakeViewProjection(float aspect)
{
    return core::Multiply(core::LookAtLH({0.0f, 150.0f, -300.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
                          core::PerspectiveFovLH(1.0471976f, aspect, 1.0f, 5000.0f));
}
} // namespace

SYN_TEST(RenderTeardown, DeviceDestroyedBeforeItsResources)
{
    auto fixture = MakeFixture(320, 200);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    SYN_REQUIRE(fixture->device != nullptr);

    auto scene = std::make_unique<render::SceneTarget>(*fixture->device, 0.75);
    auto testScene = std::make_unique<render::TestScene>(*fixture->device);
    auto proxies = std::make_unique<render::InstancedProxyRenderer>();
    auto timer = std::make_unique<render::GpuTimer>(*fixture->device);
    SYN_REQUIRE(scene->Initialize().Ok());
    SYN_REQUIRE(testScene->Initialize().Ok());
    SYN_REQUIRE(proxies->Initialize(*fixture->device).Ok());
    SYN_REQUIRE(timer->Initialize().Ok());

    const float clear[4] = {0, 0, 0.1f, 1};
    fixture->device->BeginFrame(clear);
    SYN_REQUIRE(scene->Begin(clear));
    timer->Begin();
    testScene->Draw(*scene, 0.5);
    const std::vector<render::ProxyInstance> instances(10, render::ProxyInstance{0, 5, 0, 10, 0.3f, 0xFF3030FFu});
    proxies->Draw(instances, MakeViewProjection(1.6f));
    scene->ResolveToBackBuffer();
    timer->End();
    SYN_REQUIRE(fixture->device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);

    fixture->device.reset();
    scene.reset();
    proxies.reset();
    timer.reset();
    testScene.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(InstancedProxyRenderer, DrawsGrowsAndStaysCleanUnderDebugLayer)
{
    auto fixture = MakeFixture(400, 300);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        auto proxies = std::make_unique<render::InstancedProxyRenderer>();
        SYN_REQUIRE(proxies->Initialize(device).Ok());
        const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};

        device.BeginFrame(clear);
        proxies->Draw({}, MakeViewProjection(4.0f / 3.0f));
        SYN_CHECK_EQ(proxies->LastInstanceCount(), 0u);

        std::vector<render::ProxyInstance> big(5000);
        for (std::size_t i = 0; i < big.size(); ++i)
        {
            big[i] = render::ProxyInstance{static_cast<float>(i % 100) * 3.0f - 150.0f, 1.0f,
                                           static_cast<float>(i / 100) * 3.0f - 75.0f, 1.5f, 0.0f, 0xFF40A0FFu};
        }
        proxies->Draw(big, MakeViewProjection(4.0f / 3.0f));
        SYN_CHECK_EQ(proxies->LastInstanceCount(), 5000u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        device.BeginFrame(clear);
        const render::ProxyInstance centre{0.0f, 0.0f, 0.0f, 120.0f, 0.0f, 0xFF1010FFu};
        proxies->Draw(std::span<const render::ProxyInstance>(&centre, 1), MakeViewProjection(4.0f / 3.0f));
        SYN_CHECK_EQ(proxies->LastInstanceCount(), 1u);
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        auto pixels = device.CaptureBackBufferRgba(width, height);
        SYN_REQUIRE(pixels);
        const auto pixelAt = [&](std::uint32_t x, std::uint32_t y)
        {
            const std::uint8_t* p = &pixels.Value()[(static_cast<std::size_t>(y) * width + x) * 4];
            return std::array<int, 3>{p[0], p[1], p[2]};
        };
        const auto middle = pixelAt(width / 2, height / 2 + 20);
        const auto corner = pixelAt(2, 2);
        SYN_CHECK(middle[0] > 80 && middle[1] < 60);
        SYN_CHECK(corner[0] == 0 && corner[2] > 20);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        device.SimulateDeviceLost();
        SYN_REQUIRE(device.Recreate().Ok());
        device.BeginFrame(clear);
        proxies->Draw(std::span<const render::ProxyInstance>(&centre, 1), MakeViewProjection(4.0f / 3.0f));
        SYN_CHECK_EQ(proxies->LastInstanceCount(), 1u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }

    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption, 0u);
    SYN_CHECK_EQ(counts.error, 0u);
    SYN_CHECK_EQ(counts.warning, 0u);
    for (const std::string& text : device.DebugMessageTexts())
    {
        ctx.Note("debug message: " + text);
    }
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(GpuTimer, ProducesAResultOrReportsUnsupported)
{
    auto fixture = MakeFixture(320, 200);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::GpuTimer timer(device);
        const core::Result<void> initialised = timer.Initialize();
        if (!initialised)
        {
            ctx.Note("GPU timestamps unsupported: " + initialised.GetError().message);
        }
        else
        {
            render::SceneTarget scene(device, 1.0);
            render::TestScene testScene(device);
            SYN_REQUIRE(scene.Initialize().Ok());
            SYN_REQUIRE(testScene.Initialize().Ok());
            const float clear[4] = {0, 0, 0.1f, 1};
            int firstResultFrame = -1;
            double value = -1.0;
            for (int frame = 0; frame < 10; ++frame)
            {
                device.BeginFrame(clear);
                SYN_REQUIRE(scene.Begin(clear));
                timer.Begin();
                testScene.Draw(scene, frame * 0.1);
                scene.ResolveToBackBuffer();
                timer.End();
                SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
                if (const auto ms = timer.ConsumeMilliseconds(); ms.has_value() && firstResultFrame < 0)
                {
                    firstResultFrame = frame;
                    value = *ms;
                }
            }
            if (firstResultFrame < 0)
            {
                ctx.Note("GPU timestamp results did not arrive within 10 frames on this device");
            }
            else
            {
                ctx.Note("first GPU timestamp result at frame " + std::to_string(firstResultFrame) + ": " +
                         std::to_string(value) + " ms");
                SYN_CHECK(value >= 0.0 && value < 1000.0);
            }
        }
    }
    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(AssetPreviewScene, DrawsAndRecoversFromDeviceLossUnderDebugLayer)
{
    auto fixture = MakeFixture(320, 200);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget scene(device, 1.0);
        render::AssetPreviewScene preview(device);
        preview.LoadSyntheticTestScene();
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(preview.Initialize().Ok());

        const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        preview.Draw(scene, 0.0);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        device.SimulateDeviceLost();
        SYN_REQUIRE(device.Recreate().Ok());
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        preview.Draw(scene, 0.25);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(ModularCharacterRenderer, Draws500AndRecoversFromDeviceLossUnderDebugLayer)
{
    auto fixture = MakeFixture(640, 360);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget scene(device, 1.0);
        render::ModularCharacterRenderer chars(device);
        for (std::uint8_t r = 0; r < 5; ++r)
        {
            chars.RegisterSyntheticTestRace(r);
        }
        SYN_REQUIRE(scene.Initialize().Ok());
        const core::Result<void> initRes = chars.Initialize();
        if (!initRes)
        {
            ctx.Note("ModularCharacterRenderer::Initialize failed: " + initRes.GetError().message);
        }
        SYN_REQUIRE(initRes.Ok());
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

        core::JobSystem jobs;
        std::vector<render::CharacterRenderInput> inputs(500);
        for (std::uint32_t i = 0; i < 500; ++i)
        {
            inputs[i].x = static_cast<float>(i % 25) * 15.0f;
            inputs[i].z = static_cast<float>(i / 25) * 15.0f;
            inputs[i].raceCode = static_cast<std::uint8_t>(i % 5);
            inputs[i].animState = static_cast<std::uint8_t>(i % 3);
            inputs[i].upgradeLevel = static_cast<std::uint8_t>((i % 7) + 1);
            inputs[i].animTime = static_cast<float>(i) * 0.05f;
            inputs[i].distSq = inputs[i].x * inputs[i].x + inputs[i].z * inputs[i].z;
        }
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH({-100.0f, 150.0f, -100.0f}, {150.0f, 0.0f, 150.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 16.0f / 9.0f, 1.0f, 5000.0f));

        const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        chars.PrepareFrame(jobs, inputs, 0.5f);
        chars.Draw(vp);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        SYN_CHECK_EQ(chars.Stats().charactersSubmitted, 500u);
        SYN_CHECK(chars.Stats().instancedDrawCalls <= 10u);

        device.SimulateDeviceLost();
        SYN_REQUIRE(device.Recreate().Ok());
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        chars.PrepareFrame(jobs, inputs, 0.75f);
        chars.Draw(vp);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(BatchedVfxRenderer, Draws500AndRecoversFromDeviceLossUnderDebugLayer)
{
    auto fixture = MakeFixture(640, 360);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget scene(device, 1.0);
        render::BatchedVfxRenderer vfx;
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        std::vector<render::VfxQuadInstance> instances(512);
        for (std::uint32_t i = 0; i < 512; ++i)
        {
            instances[i].x = static_cast<float>(i % 32) * 10.0f;
            instances[i].y = (i % 4 == 2) ? 0.5f : 10.0f;
            instances[i].z = static_cast<float>(i / 32) * 10.0f;
            instances[i].size = 8.0f;
            instances[i].r = 1.0f;
            instances[i].g = 0.6f;
            instances[i].b = 0.2f;
            instances[i].a = 1.0f;
            instances[i].kind = i % 4u;
            instances[i].progress = 0.25f;
        }

        const core::Mat4 vp = core::Multiply(
            core::LookAtLH({-50.0f, 100.0f, -50.0f}, {150.0f, 0.0f, 80.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 16.0f / 9.0f, 1.0f, 5000.0f));
        const core::Vec3 camRight{1.0f, 0.0f, 0.0f};
        const core::Vec3 camUp{0.0f, 1.0f, 0.0f};

        const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        const auto stats1 = vfx.Draw(device, vp, camRight, camUp, instances);
        SYN_REQUIRE(stats1.Ok());
        SYN_CHECK_EQ(stats1.Value().instancesDrawn, 512u);
        SYN_CHECK_EQ(stats1.Value().drawCalls, 1u);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        device.SimulateDeviceLost();
        SYN_REQUIRE(device.Recreate().Ok());
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        const auto stats2 = vfx.Draw(device, vp, camRight, camUp, instances);
        SYN_REQUIRE(stats2.Ok());
        SYN_CHECK_EQ(stats2.Value().drawCalls, 1u);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(UiQuadRenderer, Draws2000QuadsAndRecoversFromDeviceLossUnderDebugLayer)
{
    auto fixture = MakeFixture(640, 360);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget scene(device, 1.0);
        render::UiQuadRenderer ui;
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(ui.Initialize(device).Ok());

        std::vector<render::UiQuadInstance> quads(2000);
        for (std::uint32_t i = 0; i < 2000; ++i)
        {
            quads[i].x = static_cast<float>((i % 50) * 12);
            quads[i].y = static_cast<float>((i / 50) * 8);
            quads[i].w = 10.0f;
            quads[i].h = 6.0f;
            quads[i].u1 = 0.25f;
            quads[i].v1 = 0.25f;
            quads[i].r = 0.9f;
            quads[i].g = 0.8f;
            quads[i].b = 0.3f;
            quads[i].a = 0.9f;
            quads[i].textured = i % 2u;
        }

        const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        scene.ResolveToBackBuffer();
        const auto s1 = ui.Draw(device, 640, 360, quads);
        SYN_REQUIRE(s1.Ok());
        SYN_CHECK_EQ(s1.Value().quadsDrawn, 2000u);
        SYN_CHECK_EQ(s1.Value().drawCalls, 1u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        device.SimulateDeviceLost();
        SYN_REQUIRE(device.Recreate().Ok());
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        scene.ResolveToBackBuffer();
        const auto s2 = ui.Draw(device, 640, 360, quads);
        SYN_REQUIRE(s2.Ok());
        SYN_CHECK_EQ(s2.Value().drawCalls, 1u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(AssetPreviewScene, LoadsRealNeutralCMapWithEbpPropsFogAndSkybox)
{
    SYN_REQUIRE_ASSETS(ctx);
    auto fixture = MakeFixture(640, 360);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget scene(device, 1.0);
        render::AssetPreviewScene preview(device);
        SYN_REQUIRE(preview.LoadMap(*ctx.AssetRoot(), "Map/NeutralC/NeutralC.bsp").Ok());
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(preview.Initialize().Ok());

        const render::PreviewSceneStats stats = preview.Stats();
        ctx.Note("NeutralC stats: verts=" + std::to_string(stats.mapVertices) +
                 " ebpProps=" + std::to_string(stats.ebpPropsLoaded) +
                 " skyVerts=" + std::to_string(stats.skyboxVertices) +
                 " hasFog=" + std::to_string(stats.hasFog ? 1 : 0));
        SYN_CHECK(stats.mapVertices > 0u);
        SYN_CHECK(stats.ebpPropsLoaded > 0u);
        SYN_CHECK(stats.hasFog);

        const float clear[4] = {0.0f, 0.0f, 0.1f, 1.0f};
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        preview.Draw(scene, 0.0);
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(PerformanceGate, Hardware2532PlayersVfxAndUiExceeds60Fps)
{
    constexpr std::uint32_t kPlayerCount = 2532u;
    constexpr std::uint32_t kFrameCount = 60u;
    constexpr std::uint32_t kWidth = 1920u;
    constexpr std::uint32_t kHeight = 1080u;

    core::Log log;
    app::WindowDesc wdesc{};
    wdesc.hidden = true;
    wdesc.clientWidth = kWidth;
    wdesc.clientHeight = kHeight;
    auto window = app::Window::Create(wdesc);
    SYN_REQUIRE(window.Ok());

    render::RenderDeviceDesc rdesc{};
    rdesc.nativeWindow = window.Value()->NativeHandle();
    rdesc.width = kWidth;
    rdesc.height = kHeight;
    rdesc.enableDebugLayer = true;
    rdesc.useWarp = false;
    auto devRes = render::RenderDevice::Create(rdesc, log);
    if (!devRes)
    {
        if (devRes.GetError().message.find(render::kDebugLayerMissingText) != std::string::npos)
        {
            SYN_SKIP(devRes.GetError().message);
        }
        SYN_REQUIRE(devRes.Ok());
    }
    std::unique_ptr<render::RenderDevice> device = std::move(devRes).TakeValue();

    bool vfxTextured = false;
    std::uint32_t sprIconsLoaded = 0u;
    double avgFrameMs = 0.0;
    double p95FrameMs = 0.0;
    double avgFps = 0.0;

    {
        render::SceneTarget scene(*device, 1.0);
        render::InstancedProxyRenderer proxies;
        render::BatchedVfxRenderer vfx;
        render::UiQuadRenderer uiRenderer;
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(proxies.Initialize(*device).Ok());
        SYN_REQUIRE(vfx.Initialize(*device).Ok());
        SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());

        if (ctx.AssetRoot().has_value())
        {
            const std::filesystem::path ddsPath =
                *ctx.AssetRoot() / "Effect" / "Character_3" / "ranking_reward" / "src" / "circle" /
                "magic_jupiter01.dds";
            if (std::filesystem::exists(ddsPath))
            {
                SYN_CHECK(vfx.LoadParticleTextureFromDds(ddsPath));
                vfxTextured = vfx.HasParticleTexture();
            }
            const std::filesystem::path sprPath = *ctx.AssetRoot() / "SpriteImage" / "item.spr";
            if (std::filesystem::exists(sprPath))
            {
                SYN_CHECK(uiRenderer.LoadIconAtlasFromSpr(sprPath));
                sprIconsLoaded = uiRenderer.LoadedIconCount();
            }
        }

        world::EntityStore store(4096u);
        for (std::uint32_t i = 0; i < kPlayerCount; ++i)
        {
            world::SpawnDesc sd{};
            sd.kind = world::EntityKind::Player;
            sd.netIndex = static_cast<std::uint16_t>(i);
            sd.netSerial = 100000u + i;
            sd.position = {static_cast<float>(i % 64u) * 14.0f - 440.0f, 0.0f,
                           static_cast<float>(i / 64u) * 14.0f - 280.0f};
            sd.yaw = static_cast<float>(i % 16u) * 0.39f;
            sd.raceCode = static_cast<std::uint8_t>(i % 5u);
            sd.flags = world::EntityFlag::Alive | world::EntityFlag::Moving;
            (void)store.Spawn(sd);
        }
        world::SpatialGrid grid(64.0f, 256u);

        std::vector<render::ProxyInstance> proxyInstances(kPlayerCount);
        std::vector<render::VfxQuadInstance> vfxInstances(256u);
        for (std::uint32_t i = 0; i < 256u; ++i)
        {
            vfxInstances[i].x = static_cast<float>(i % 16u) * 24.0f - 180.0f;
            vfxInstances[i].y = 12.0f;
            vfxInstances[i].z = static_cast<float>(i / 16u) * 24.0f - 180.0f;
            vfxInstances[i].size = 8.0f;
            vfxInstances[i].r = 0.95f;
            vfxInstances[i].g = 0.65f;
            vfxInstances[i].b = 0.25f;
            vfxInstances[i].a = 0.90f;
            vfxInstances[i].kind = i % 4u;
            vfxInstances[i].progress = static_cast<float>(i % 10u) * 0.08f;
        }

        ui::UiSystem ui;
        ui.SetScreen(ui::UiScreen::InGameHud);
        ui.Settings().showMinimap = true;
        ui.Settings().showNameplates = true;
        ui.Settings().showInventory = true;
        std::vector<render::UiQuadInstance> uiQuads;
        uiQuads.reserve(4096u);

        std::vector<std::uint32_t> visibleDense(128u);
        for (std::uint32_t i = 0; i < 128u; ++i)
        {
            visibleDense[i] = i;
        }

        const core::Mat4 vp = core::Multiply(
            core::LookAtLH({0.0f, 220.0f, -480.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, static_cast<float>(kWidth) / static_cast<float>(kHeight), 1.0f,
                                   5000.0f));
        const core::Vec3 camRight{1.0f, 0.0f, 0.0f};
        const core::Vec3 camUp{0.0f, 1.0f, 0.0f};
        const float clear[4]{0.02f, 0.04f, 0.08f, 1.0f};

        std::vector<double> frameMs(kFrameCount, 0.0);
        for (std::uint32_t f = 0; f < kFrameCount; ++f)
        {
            const std::uint64_t tStart = core::Clock::NowNanoseconds();
            auto cols = store.Columns();
            for (std::uint32_t i = 0; i < kPlayerCount; ++i)
            {
                cols.yaw[i] += 0.02f;
                proxyInstances[i] = render::ProxyInstance{
                    cols.x[i], cols.y[i] + 9.0f, cols.z[i], 6.0f, cols.yaw[i], 0xFF4090FFu};
            }
            grid.Rebuild(cols.x, cols.z);

            ui::HudSnapshot snap{};
            snap.viewportWidth = kWidth;
            snap.viewportHeight = kHeight;
            snap.viewProj = vp;
            snap.cameraPos = {0.0f, 220.0f, -480.0f};
            snap.localPos = {0.0f, 0.0f, 0.0f};
            snap.characterName = "BenchHero";
            snap.hp = 10000;
            snap.maxHp = 10000;
            snap.fp = 5000;
            snap.maxFp = 5000;
            snap.sp = 3000;
            snap.maxSp = 3000;
            snap.fps = (avgFps > 0.0) ? avgFps : 60.0;
            snap.store = &store;
            snap.visibleDense = visibleDense;
            snap.hasIconAtlas = uiRenderer.HasIconAtlas();
            snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();
            snap.iconAtlasCount = uiRenderer.LoadedIconCount();
            snap.iconGridCols = uiRenderer.IconGridCols();
            snap.iconGridRows = uiRenderer.IconGridRows();
            (void)ui.BuildFrameQuads(snap, uiQuads);

            device->BeginFrame(clear);
            SYN_REQUIRE(scene.Begin(clear));
            proxies.Draw(proxyInstances, vp);
            SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
            scene.ResolveToBackBuffer();
            SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());
            SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
            frameMs[f] = static_cast<double>(core::Clock::NowNanoseconds() - tStart) * 1e-6;
        }

        double sumMs = 0.0;
        for (double ms : frameMs)
        {
            sumMs += ms;
        }
        avgFrameMs = sumMs / static_cast<double>(kFrameCount);
        std::sort(frameMs.begin(), frameMs.end());
        p95FrameMs = frameMs[(kFrameCount * 95u) / 100u];
        avgFps = (avgFrameMs > 0.0) ? (1000.0 / avgFrameMs) : 0.0;
        ctx.Note("GM-16 2532p HW 1080p: avgMs=" + std::to_string(avgFrameMs) +
                 " p95Ms=" + std::to_string(p95FrameMs) + " avgFps=" + std::to_string(avgFps) +
                 " vfxTex=" + std::to_string(vfxTextured ? 1 : 0) +
                 " sprIcons=" + std::to_string(sprIconsLoaded));
    }

    const render::DebugMessageCounts counts = device->DrainDebugMessages();
    const std::uint32_t d3dErrors = counts.corruption + counts.error + counts.warning;
    SYN_CHECK_EQ(d3dErrors, 0u);
    device.reset();
    window.Value().reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(log), 0u);

    char* benchPath = nullptr;
    std::size_t benchLen = 0;
    if (_dupenv_s(&benchPath, &benchLen, "SYNAPTIX_GM16_BENCH_JSON") == 0 && benchPath != nullptr && *benchPath != '\0')
    {
        std::ofstream out(benchPath, std::ios::trunc);
        if (out.is_open())
        {
            out << "{\n"
                << "  \"players\": " << kPlayerCount << ",\n"
                << "  \"frames\": " << kFrameCount << ",\n"
                << "  \"resolution\": \"1920x1080\",\n"
                << "  \"avgFrameMs\": " << avgFrameMs << ",\n"
                << "  \"p95FrameMs\": " << p95FrameMs << ",\n"
                << "  \"avgFps\": " << avgFps << ",\n"
                << "  \"vfxTextured\": " << (vfxTextured ? "true" : "false") << ",\n"
                << "  \"sprIconsLoaded\": " << sprIconsLoaded << ",\n"
                << "  \"d3dDebugErrors\": " << d3dErrors << "\n"
                << "}\n";
        }
    }
    std::free(benchPath);

#ifdef NDEBUG
    SYN_CHECK(avgFps >= 60.0);
#else
    SYN_CHECK(avgFps >= 15.0);
#endif
}

SYN_TEST(PerformanceGate, Hardware2532SkinnedModularCharactersAll10CategoriesExceeds60Fps)
{
    SYN_REQUIRE_ASSETS(ctx);
    constexpr std::uint32_t kActorCount = 2532u;
#ifdef NDEBUG
    constexpr std::uint32_t kFrameCount = 60u;
#else
    constexpr std::uint32_t kFrameCount = 10u;
#endif
    constexpr std::uint32_t kWidth = 1920u;
    constexpr std::uint32_t kHeight = 1080u;

    const core::Vec3 eye{0.0f, 38.0f, -155.0f};
    const core::Mat4 vp = core::Multiply(
        core::LookAtLH(eye, {0.0f, 18.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
        core::PerspectiveFovLH(1.0471976f, static_cast<float>(kWidth) / static_cast<float>(kHeight), 1.0f, 5000.0f));
    const core::Vec3 camRight{1.0f, 0.0f, 0.0f};
    const core::Vec3 camUp{0.0f, 1.0f, 0.0f};
    const float clear[4]{0.06f, 0.09f, 0.14f, 1.0f};

    std::vector<render::VfxQuadInstance> vfxInstances(128u);
    for (std::uint32_t i = 0; i < 128u; ++i)
    {
        vfxInstances[i].x = static_cast<float>(i % 16u) * 20.0f - 150.0f;
        vfxInstances[i].y = 14.0f;
        vfxInstances[i].z = static_cast<float>(i / 16u) * 25.0f - 20.0f;
        vfxInstances[i].size = 7.5f;
        vfxInstances[i].r = 0.35f + 0.55f * static_cast<float>(i % 3u == 0u);
        vfxInstances[i].g = 0.65f;
        vfxInstances[i].b = 0.95f;
        vfxInstances[i].a = 0.85f;
        vfxInstances[i].kind = i % 4u;
        vfxInstances[i].progress = static_cast<float>(i % 10u) * 0.08f;
    }

    world::EntityStore store(4096u);
    for (std::uint32_t i = 0; i < kActorCount; ++i)
    {
        world::SpawnDesc sd{};
        sd.kind = world::EntityKind::Player;
        sd.netIndex = static_cast<std::uint16_t>(i);
        sd.netSerial = 200000u + i;
        sd.position = {static_cast<float>(i % 64u) * 35.0f - 1100.0f, 0.0f,
                       static_cast<float>(i / 64u) * 55.0f - 1100.0f};
        sd.yaw = static_cast<float>(i % 16u) * 0.39f;
        sd.radius = 12.0f;
        sd.raceCode = static_cast<std::uint8_t>(i % render::kMaxActorCategories);
        sd.animState = static_cast<std::uint8_t>(i % 3u);
        sd.upgradeLevel = static_cast<std::uint8_t>(i % 8u);
        sd.animTime = static_cast<float>(i % 16u) * 0.15f;
        sd.flags = world::EntityFlag::Alive | world::EntityFlag::Moving;
        (void)store.Spawn(sd);
    }
    world::VisibilityCuller culler;
    world::CullParams cullParams{};
    cullParams.frustum = core::FrustumFromViewProjection(vp);
    cullParams.cameraPosition = eye;
    cullParams.maxDistance = 1200.0f;
    std::vector<std::uint32_t> visibleDense;
    visibleDense.reserve(kActorCount);
    std::vector<render::CharacterRenderInput> visibleInputs;
    visibleInputs.reserve(kActorCount);

    std::uint32_t registeredCategories = 0u;
    std::uint32_t loadedTextures = 0u;
    std::uint32_t mapVertices = 0u;
    std::uint32_t ebpPropsLoaded = 0u;
    std::uint32_t d3dErrors = 0u;

    // Phase A: Hardware --d3d-debug correctness, 10-category showcase capture & 0-leak check
    {
        core::Log dbgLog;
        app::WindowDesc wdesc{};
        wdesc.hidden = true;
        wdesc.clientWidth = kWidth;
        wdesc.clientHeight = kHeight;
        auto window = app::Window::Create(wdesc);
        SYN_REQUIRE(window.Ok());

        render::RenderDeviceDesc rdesc{};
        rdesc.nativeWindow = window.Value()->NativeHandle();
        rdesc.width = kWidth;
        rdesc.height = kHeight;
        rdesc.enableDebugLayer = true;
        rdesc.useWarp = false;
        auto devRes = render::RenderDevice::Create(rdesc, dbgLog);
        if (!devRes)
        {
            if (devRes.GetError().message.find(render::kDebugLayerMissingText) != std::string::npos)
            {
                SYN_SKIP(devRes.GetError().message);
            }
            SYN_REQUIRE(devRes.Ok());
        }
        std::unique_ptr<render::RenderDevice> device = std::move(devRes).TakeValue();

        {
            core::JobSystem jobs;
            render::SceneTarget scene(*device, 1.0);
            render::AssetPreviewScene mapScene(*device);
            render::ModularCharacterRenderer chars(*device);
            render::BatchedVfxRenderer vfx;
            render::UiQuadRenderer uiRenderer;
            SYN_REQUIRE(mapScene.LoadMap(*ctx.AssetRoot(), "Map/NeutralC/NeutralC.bsp").Ok());
            SYN_REQUIRE(scene.Initialize().Ok());
            SYN_REQUIRE(mapScene.Initialize().Ok());
            SYN_REQUIRE(chars.Initialize().Ok());
            SYN_REQUIRE(vfx.Initialize(*device).Ok());
            SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());

            const render::PreviewSceneStats mStats = mapScene.Stats();
            mapVertices = mStats.mapVertices;
            ebpPropsLoaded = mStats.ebpPropsLoaded;

            std::uint32_t racesLoaded = 0u;
            std::uint32_t partsLoaded = 0u;
            app::LoadModularRacesFromInstall(*ctx.AssetRoot(), chars, racesLoaded, partsLoaded, dbgLog);
            SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());
            registeredCategories = chars.RegisteredRaceCount();
            loadedTextures = chars.LoadedTextureCount();
            SYN_CHECK_EQ(registeredCategories, render::kMaxActorCategories);
            SYN_CHECK(loadedTextures >= 10u);
            for (std::uint8_t c = 0; c < render::kMaxActorCategories; ++c)
            {
                SYN_CHECK(chars.IsRealRaceRegistered(c));
            }

            const std::filesystem::path ddsPath =
                *ctx.AssetRoot() / "Effect" / "Character_3" / "ranking_reward" / "src" / "circle" /
                "magic_jupiter01.dds";
            if (std::filesystem::exists(ddsPath))
            {
                (void)vfx.LoadParticleTextureFromDds(ddsPath);
            }
            const std::filesystem::path sprPath = *ctx.AssetRoot() / "SpriteImage" / "item.spr";
            if (std::filesystem::exists(sprPath))
            {
                (void)uiRenderer.LoadIconAtlasFromSpr(sprPath);
            }
            const std::filesystem::path radarPath =
                *ctx.AssetRoot() / "SpriteImage" / "common" / "Map" / "Cor_Field.spr";
            if (std::filesystem::exists(radarPath))
            {
                (void)uiRenderer.LoadMinimapRadarFromSpr(radarPath);
            }
            chars.SetFogParams(mStats.hasFog, mStats.fogR, mStats.fogG, mStats.fogB, mStats.fogStart, mStats.fogEnd);

            ui::UiSystem ui;
            ui.SetScreen(ui::UiScreen::InGameHud);
            ui.Settings().showMinimap = true;
            std::vector<render::UiQuadInstance> uiQuads;
            uiQuads.reserve(2048u);

            std::vector<render::CharacterRenderInput> showcase;
            showcase.reserve(60u);
            for (std::uint32_t c = 0; c < render::kMaxActorCategories; ++c)
            {
                render::CharacterRenderInput hero{};
                hero.x = (static_cast<float>(c) - 4.5f) * 24.0f;
                hero.y = 0.0f;
                hero.z = -40.0f;
                hero.yaw = 3.14159f;
                hero.scale = 1.0f;
                hero.raceCode = static_cast<std::uint8_t>(c);
                hero.animState = static_cast<std::uint8_t>(c % 3u);
                hero.upgradeLevel = (c < 5u) ? static_cast<std::uint8_t>(4u + (c % 4u)) : 0u;
                hero.animTime = 0.35f * static_cast<float>(c);
                hero.distSq = 100.0f * 100.0f;
                showcase.push_back(hero);
            }
            for (std::uint32_t b = 0; b < 50u; ++b)
            {
                render::CharacterRenderInput crowd{};
                crowd.x = (static_cast<float>(b % 10u) - 4.5f) * 32.0f;
                crowd.y = 0.0f;
                crowd.z = 60.0f + static_cast<float>(b / 10u) * 40.0f;
                crowd.yaw = 3.14159f;
                crowd.scale = 1.0f;
                crowd.raceCode = static_cast<std::uint8_t>(b % render::kMaxActorCategories);
                crowd.animState = static_cast<std::uint8_t>((b + 1u) % 3u);
                crowd.upgradeLevel = static_cast<std::uint8_t>(b % 8u);
                crowd.animTime = 0.2f * static_cast<float>(b);
                crowd.distSq = 250.0f * 250.0f;
                showcase.push_back(crowd);
            }

            ui::HudSnapshot snap{};
            snap.viewportWidth = kWidth;
            snap.viewportHeight = kHeight;
            snap.viewProj = vp;
            snap.cameraPos = eye;
            snap.characterName = "GM17-10CatShowcase";
            snap.hp = 10000;
            snap.maxHp = 10000;
            snap.fp = 5000;
            snap.maxFp = 5000;
            snap.sp = 3000;
            snap.maxSp = 3000;
            snap.fps = 60.0;
            snap.hasIconAtlas = uiRenderer.HasIconAtlas();
            snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();
            snap.iconAtlasCount = uiRenderer.LoadedIconCount();
            snap.iconGridCols = uiRenderer.IconGridCols();
            snap.iconGridRows = uiRenderer.IconGridRows();
            (void)ui.BuildFrameQuads(snap, uiQuads);

            chars.PrepareFrame(jobs, showcase, 0.5f);
            const std::array<render::DynamicPointLight, 2> showcaseLights{{
                {{-40.0f, 24.0f, -40.0f}, 180.0f, {1.0f, 0.72f, 0.35f}, 1.35f},
                {{60.0f, 26.0f, -35.0f}, 180.0f, {0.35f, 0.75f, 1.0f}, 1.25f},
            }};
            mapScene.SetDynamicPointLights(showcaseLights);
            mapScene.SetElapsedSeconds(0.5f);
            chars.SetDynamicPointLights(showcaseLights);
            device->BeginFrame(clear);
            SYN_REQUIRE(scene.Begin(clear));
            mapScene.DrawWithViewProjection(scene, vp, eye);
            chars.Draw(vp, eye);
            mapScene.SetDynamicPointLights({});
            chars.SetDynamicPointLights({});
            SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
            scene.ResolveToBackBuffer();
            SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());

            const auto captureShowcasePng = [&](const char* envName)
            {
                char* shotPath = nullptr;
                std::size_t shotLen = 0;
                if (_dupenv_s(&shotPath, &shotLen, envName) == 0 && shotPath != nullptr && *shotPath != '\0')
                {
                    std::uint32_t cw = 0;
                    std::uint32_t ch = 0;
                    if (auto px = device->CaptureBackBufferRgba(cw, ch); px)
                    {
                        (void)render::WritePng(shotPath, cw, ch, px.Value());
                    }
                }
                std::free(shotPath);
            };
            captureShowcasePng("SYNAPTIX_GM17_SHOWCASE_PATH");
            captureShowcasePng("SYNAPTIX_GM25_SHOWCASE_PATH");
            SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);

            // Also validate 1 full culled 2,532-actor frame under D3D11 debug layer
            culler.Cull(store, cullParams, jobs, visibleDense);
            visibleInputs.clear();
            const auto cols = store.ConstColumns();
            for (const std::uint32_t d : visibleDense)
            {
                render::CharacterRenderInput ci{};
                ci.x = cols.x[d];
                ci.y = cols.y[d];
                ci.z = cols.z[d];
                ci.yaw = cols.yaw[d];
                ci.scale = 1.0f;
                ci.raceCode = cols.raceCode[d];
                ci.animState = cols.animState[d];
                ci.upgradeLevel = cols.upgradeLevel[d];
                ci.animTime = cols.animTime[d];
                const float dx = ci.x - eye.x;
                const float dy = ci.y - eye.y;
                const float dz = ci.z - eye.z;
                ci.distSq = dx * dx + dy * dy + dz * dz;
                visibleInputs.push_back(ci);
            }
            chars.PrepareFrame(jobs, visibleInputs, 0.6f);
            device->BeginFrame(clear);
            SYN_REQUIRE(scene.Begin(clear));
            mapScene.DrawWithViewProjection(scene, vp, eye);
            chars.Draw(vp, eye);
            SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
            scene.ResolveToBackBuffer();
            SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());
            SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        }

        const render::DebugMessageCounts counts = device->DrainDebugMessages();
        d3dErrors = counts.corruption + counts.error + counts.warning;
        SYN_CHECK_EQ(d3dErrors, 0u);
        device.reset();
        window.Value().reset();
        SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(dbgLog), 0u);
    }

    // Phase B: Hardware Release 60-frame 2,532-actor FPS benchmark (no debug layer overhead)
    std::uint32_t visibleActors = 0u;
    std::uint32_t instancedDrawCalls = 0u;
    std::uint32_t totalPartInstances = 0u;
    double avgFrameMs = 0.0;
    double p95FrameMs = 0.0;
    double avgFps = 0.0;
    {
        core::Log benchLog;
        app::WindowDesc wdesc{};
        wdesc.hidden = true;
        wdesc.clientWidth = kWidth;
        wdesc.clientHeight = kHeight;
        auto window = app::Window::Create(wdesc);
        SYN_REQUIRE(window.Ok());

        render::RenderDeviceDesc rdesc{};
        rdesc.nativeWindow = window.Value()->NativeHandle();
        rdesc.width = kWidth;
        rdesc.height = kHeight;
        rdesc.enableDebugLayer = false;
        rdesc.useWarp = false;
        auto devRes = render::RenderDevice::Create(rdesc, benchLog);
        SYN_REQUIRE(devRes.Ok());
        std::unique_ptr<render::RenderDevice> device = std::move(devRes).TakeValue();

        core::JobSystem jobs;
        render::SceneTarget scene(*device, 1.0);
        render::AssetPreviewScene mapScene(*device);
        render::ModularCharacterRenderer chars(*device);
        render::BatchedVfxRenderer vfx;
        render::UiQuadRenderer uiRenderer;
        SYN_REQUIRE(mapScene.LoadMap(*ctx.AssetRoot(), "Map/NeutralC/NeutralC.bsp").Ok());
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(mapScene.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(*device).Ok());
        SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());

        std::uint32_t racesLoaded = 0u;
        std::uint32_t partsLoaded = 0u;
        app::LoadModularRacesFromInstall(*ctx.AssetRoot(), chars, racesLoaded, partsLoaded, benchLog);
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());
        const std::filesystem::path ddsPath =
            *ctx.AssetRoot() / "Effect" / "Character_3" / "ranking_reward" / "src" / "circle" / "magic_jupiter01.dds";
        if (std::filesystem::exists(ddsPath))
        {
            (void)vfx.LoadParticleTextureFromDds(ddsPath);
        }
        const std::filesystem::path sprPath = *ctx.AssetRoot() / "SpriteImage" / "item.spr";
        if (std::filesystem::exists(sprPath))
        {
            (void)uiRenderer.LoadIconAtlasFromSpr(sprPath);
        }
        const render::PreviewSceneStats mStats = mapScene.Stats();
        chars.SetFogParams(mStats.hasFog, mStats.fogR, mStats.fogG, mStats.fogB, mStats.fogStart, mStats.fogEnd);

        ui::UiSystem ui;
        ui.SetScreen(ui::UiScreen::InGameHud);
        ui.Settings().showMinimap = true;
        std::vector<render::UiQuadInstance> uiQuads;
        uiQuads.reserve(2048u);

        std::vector<double> frameMs(kFrameCount, 0.0);
        for (std::uint32_t f = 0; f < kFrameCount; ++f)
        {
            const std::uint64_t tStart = core::Clock::NowNanoseconds();
            const float elapsed = static_cast<float>(f) * (1.0f / 60.0f);
            auto mutCols = store.Columns();
            for (std::uint32_t i = 0; i < kActorCount; ++i)
            {
                mutCols.animTime[i] += 0.016f;
                mutCols.yaw[i] += 0.005f;
            }
            culler.Cull(store, cullParams, jobs, visibleDense);
            visibleInputs.clear();
            const auto cols = store.ConstColumns();
            for (const std::uint32_t d : visibleDense)
            {
                render::CharacterRenderInput ci{};
                ci.x = cols.x[d];
                ci.y = cols.y[d];
                ci.z = cols.z[d];
                ci.yaw = cols.yaw[d];
                ci.scale = 1.0f;
                ci.raceCode = cols.raceCode[d];
                ci.animState = cols.animState[d];
                ci.upgradeLevel = cols.upgradeLevel[d];
                ci.animTime = cols.animTime[d];
                const float dx = ci.x - eye.x;
                const float dy = ci.y - eye.y;
                const float dz = ci.z - eye.z;
                ci.distSq = dx * dx + dy * dy + dz * dz;
                visibleInputs.push_back(ci);
            }
            chars.PrepareFrame(jobs, visibleInputs, elapsed);

            ui::HudSnapshot snap{};
            snap.viewportWidth = kWidth;
            snap.viewportHeight = kHeight;
            snap.viewProj = vp;
            snap.cameraPos = eye;
            snap.characterName = "GM17-2532Skinned";
            snap.hp = 10000;
            snap.maxHp = 10000;
            snap.fp = 5000;
            snap.maxFp = 5000;
            snap.sp = 3000;
            snap.maxSp = 3000;
            snap.fps = (avgFps > 0.0) ? avgFps : 60.0;
            snap.hasIconAtlas = uiRenderer.HasIconAtlas();
            snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();
            snap.iconAtlasCount = uiRenderer.LoadedIconCount();
            snap.iconGridCols = uiRenderer.IconGridCols();
            snap.iconGridRows = uiRenderer.IconGridRows();
            (void)ui.BuildFrameQuads(snap, uiQuads);

            device->BeginFrame(clear);
            SYN_REQUIRE(scene.Begin(clear));
            mapScene.DrawWithViewProjection(scene, vp, eye);
            chars.Draw(vp, eye);
            SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
            scene.ResolveToBackBuffer();
            SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());
            SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
            frameMs[f] = static_cast<double>(core::Clock::NowNanoseconds() - tStart) * 1e-6;
        }

        const render::ModularRenderStats cStats = chars.Stats();
        visibleActors = static_cast<std::uint32_t>(visibleInputs.size());
        instancedDrawCalls = cStats.instancedDrawCalls;
        totalPartInstances = cStats.totalPartInstances;

        double sumMs = 0.0;
        for (double ms : frameMs)
        {
            sumMs += ms;
        }
        avgFrameMs = sumMs / static_cast<double>(kFrameCount);
        std::sort(frameMs.begin(), frameMs.end());
        p95FrameMs = frameMs[(kFrameCount * 95u) / 100u];
        avgFps = (avgFrameMs > 0.0) ? (1000.0 / avgFrameMs) : 0.0;
        ctx.Note("GM-19 NeutralC + 2532 skinned 10-cat HW 1080p: avgMs=" + std::to_string(avgFrameMs) +
                 " p95Ms=" + std::to_string(p95FrameMs) + " avgFps=" + std::to_string(avgFps) +
                 " cats=" + std::to_string(registeredCategories) +
                 " tex=" + std::to_string(loadedTextures) +
                 " mapVerts=" + std::to_string(mapVertices) +
                 " ebpProps=" + std::to_string(ebpPropsLoaded) +
                 " visible=" + std::to_string(visibleActors) +
                 " dcs=" + std::to_string(instancedDrawCalls) +
                 " parts=" + std::to_string(totalPartInstances));
    }

    const auto writeBenchJson = [&](const char* envName)
    {
        char* benchPath = nullptr;
        std::size_t benchLen = 0;
        if (_dupenv_s(&benchPath, &benchLen, envName) == 0 && benchPath != nullptr && *benchPath != '\0')
        {
            std::ofstream out(benchPath, std::ios::trunc);
            if (out.is_open())
            {
                out << "{\n"
                    << "  \"players\": " << kActorCount << ",\n"
                    << "  \"visibleActors\": " << visibleActors << ",\n"
                    << "  \"registeredCategories\": " << registeredCategories << ",\n"
                    << "  \"loadedTextures\": " << loadedTextures << ",\n"
                    << "  \"mapVertices\": " << mapVertices << ",\n"
                    << "  \"ebpPropsLoaded\": " << ebpPropsLoaded << ",\n"
                    << "  \"frames\": " << kFrameCount << ",\n"
                    << "  \"resolution\": \"1920x1080\",\n"
                    << "  \"avgFrameMs\": " << avgFrameMs << ",\n"
                    << "  \"p95FrameMs\": " << p95FrameMs << ",\n"
                    << "  \"avgFps\": " << avgFps << ",\n"
                    << "  \"instancedDrawCalls\": " << instancedDrawCalls << ",\n"
                    << "  \"totalPartInstances\": " << totalPartInstances << ",\n"
                    << "  \"d3dDebugErrors\": " << d3dErrors << "\n"
                    << "}\n";
            }
        }
        std::free(benchPath);
    };
    writeBenchJson("SYNAPTIX_GM17_BENCH_JSON");
    writeBenchJson("SYNAPTIX_GM25_BENCH_JSON");

#ifdef NDEBUG
    SYN_CHECK(avgFps >= 85.0);
#else
    SYN_CHECK(avgFps >= 12.0);
#endif
}

SYN_TEST(ModularCharacterRenderer, Gm24CrossfadeEquipSwapAndDynamicPointLights)
{
    auto fixture = MakeFixture(320, 240);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget scene(device, 1.0);
        render::AssetPreviewScene preview(device);
        render::ModularCharacterRenderer chars(device);
        preview.LoadSyntheticTestScene();
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(preview.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());

        render::ModularRaceAsset race{};
        race.name = "Gm24TestRace";
        assets::Bone root{};
        root.record.name = "Bip01";
        root.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        root.record.worldMatrix = root.record.localMatrix;
        root.parent = -1;
        race.skeleton.bones.push_back(root);

        assets::AnimationTrack idleTrack{};
        idleTrack.name = "Bip01";
        idleTrack.maxTick = 4800;
        idleTrack.position = {{0.0f, 0.0f, 0.0f, 0}, {0.0f, 0.0f, 0.0f, 4800}};
        race.animations[0].tracks.push_back(idleTrack);

        assets::AnimationTrack skillTrack{};
        skillTrack.name = "Bip01";
        skillTrack.maxTick = 4800;
        skillTrack.position = {{0.0f, 8.0f, 0.0f, 0}, {0.0f, 8.0f, 0.0f, 4800}};
        race.animations[3].tracks.push_back(skillTrack);

        auto makeQuadPart = [](std::uint16_t itemId, std::uint8_t slot, std::uint8_t r, std::uint8_t g,
                               std::uint8_t b)
        {
            render::ModularPartAsset part{};
            part.itemId = itemId;
            part.slot = slot;
            part.texWidth = 1;
            part.texHeight = 1;
            part.texDxgiFormat = 28;
            part.texRowPitch = 4;
            part.texRgba8 = {r, g, b, 255};
            assets::MeshObject obj{};
            obj.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            obj.record.worldMatrix = obj.record.localMatrix;
            obj.boneNames.push_back("Bip01");
            const float yOff = (slot == 5u) ? 2.0f : 0.0f;
            obj.vertices = {
                {{-12.0f, yOff, -12.0f}, {0, 1, 0}, 0, 0, {0, 0, 0, 0}, {1, 0, 0, 0}},
                {{12.0f, yOff, -12.0f}, {0, 1, 0}, 1, 0, {0, 0, 0, 0}, {1, 0, 0, 0}},
                {{0.0f, yOff, 12.0f}, {0, 1, 0}, 0.5f, 1, {0, 0, 0, 0}, {1, 0, 0, 0}},
            };
            obj.indices = {0, 1, 2, 0, 2, 1};
            part.mesh.objects.push_back(std::move(obj));
            return part;
        };

        race.parts.push_back(makeQuadPart(101u, 0u, 220u, 220u, 220u));
        race.parts.push_back(makeQuadPart(9001u, 5u, 20u, 60u, 255u));  // blue weapon
        race.parts.push_back(makeQuadPart(9002u, 5u, 255u, 30u, 20u));  // red weapon
        race.defaultPartIndices[0] = 0;
        race.defaultPartIndices[5] = 1;

        chars.RegisterRace(0, std::move(race));
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

        const std::int32_t batchA = chars.ResolvePartForItemId(0, 5, 9001u);
        const std::int32_t batchB = chars.ResolvePartForItemId(0, 5, 9002u);
        SYN_CHECK(batchA >= 0);
        SYN_CHECK(batchB >= 0);
        SYN_CHECK(batchA != batchB);
        SYN_CHECK_EQ(chars.ResolvePartForItemId(99, 0, 101u), -1);
        SYN_CHECK_EQ(chars.ResolvePartForItemId(0, 11, 101u), -1);

        const std::array<render::DynamicPointLight, 2> lights{{
            {{0.0f, 10.0f, 0.0f}, 120.0f, {1.0f, 0.7f, 0.3f}, 1.4f},
            {{25.0f, 12.0f, 10.0f}, 90.0f, {0.3f, 0.8f, 1.0f}, 1.1f},
        }};
        chars.SetDynamicPointLights(lights);
        preview.SetDynamicPointLights(lights);
        preview.SetElapsedSeconds(1.25f);

        const core::Mat4 vp = core::Multiply(
            core::LookAtLH({0.0f, 45.0f, -30.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 320.0f / 240.0f, 1.0f, 5000.0f));
        const float clear[4] = {0.0f, 0.0f, 0.05f, 1.0f};

        core::JobSystem jobs;
        render::CharacterRenderInput hero{};
        hero.x = 0.0f;
        hero.y = 0.0f;
        hero.z = 0.0f;
        hero.raceCode = 0;
        hero.animState = 3; // SkillCast
        hero.prevAnimState = 0; // Idle
        hero.animTime = 0.25f;
        hero.prevAnimTime = 0.10f;
        hero.animBlendAlpha = 0.5f;
        hero.animSpeed = 1.5f;
        hero.distSq = 100.0f;
        hero.equipParts[0] = 101u;
        hero.equipParts[5] = 9001u;

        // Frame 1: crossfade Idle->SkillCast + weapon 9001 (blue) + dynamic point lights
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.25f);
        SYN_CHECK_EQ(chars.Stats().lod0Characters, 1u);
        SYN_CHECK_EQ(chars.Stats().totalPartInstances, 2u);
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        preview.DrawWithViewProjection(scene, vp, {0.0f, 45.0f, -30.0f});
        chars.Draw(vp, {0.0f, 45.0f, -30.0f});
        scene.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto px1 = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(px1.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        // Frame 2: swap weapon 9001 -> 9002 (red) + aliased state 4 (Hit)
        hero.equipParts[5] = 9002u;
        hero.animState = 4;
        hero.animBlendAlpha = 1.0f;
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.5f);
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        preview.DrawWithViewProjection(scene, vp, {0.0f, 45.0f, -30.0f});
        chars.Draw(vp, {0.0f, 45.0f, -30.0f});
        scene.ResolveToBackBuffer();
        std::uint32_t w2 = 0;
        std::uint32_t h2 = 0;
        auto px2 = device.CaptureBackBufferRgba(w2, h2);
        SYN_REQUIRE(px2.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        SYN_CHECK_EQ(w1, w2);
        SYN_CHECK_EQ(h1, h2);
        bool pixelsDiffer = false;
        for (std::size_t i = 0; i < px1.Value().size() && i < px2.Value().size(); ++i)
        {
            if (px1.Value()[i] != px2.Value()[i])
            {
                pixelsDiffer = true;
                break;
            }
        }
        SYN_CHECK(pixelsDiffer);

        // Device-lost recovery with active lights
        device.SimulateDeviceLost();
        SYN_REQUIRE(device.Recreate().Ok());
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.75f);
        device.BeginFrame(clear);
        SYN_REQUIRE(scene.Begin(clear));
        preview.DrawWithViewProjection(scene, vp, {0.0f, 45.0f, -30.0f});
        chars.Draw(vp, {0.0f, 45.0f, -30.0f});
        scene.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }

    const render::DebugMessageCounts counts = device.DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    fixture->device.reset();
    fixture->window.reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(fixture->log), 0u);
}

SYN_TEST(AcceptanceGate, Gm26All48InstallMapsBspCollisionAndRenderAudit)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path mapRoot = *ctx.AssetRoot() / "Map";
    std::error_code ec;
    SYN_REQUIRE(std::filesystem::is_directory(mapRoot, ec));

    std::vector<std::filesystem::path> bspPaths;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             mapRoot, std::filesystem::directory_options::skip_permission_denied, ec))
    {
        if (!entry.is_regular_file(ec))
        {
            continue;
        }
        if (core::EqualsIgnoreCaseAscii(entry.path().extension().string(), ".bsp"))
        {
            bspPaths.push_back(entry.path());
        }
    }
    std::sort(bspPaths.begin(), bspPaths.end());
    SYN_REQUIRE(bspPaths.size() >= 46u);

    std::size_t totalFaces = 0;
    std::size_t totalWalls = 0;
    for (const std::filesystem::path& bspPath : bspPaths)
    {
        auto bspFile = core::MappedFile::Open(bspPath);
        SYN_REQUIRE(bspFile.Ok());
        auto parsedBsp = assets::ParseBsp(bspFile.Value().Bytes());
        SYN_REQUIRE(parsedBsp.Ok());

        const std::filesystem::path dir = bspPath.parent_path();
        const std::string stem = bspPath.stem().string();
        std::optional<assets::EbpFile> parsedEbp;
        std::optional<assets::R3mFile> parsedR3m;
        for (const auto& sib : std::filesystem::directory_iterator(dir, ec))
        {
            if (!sib.is_regular_file(ec))
            {
                continue;
            }
            const std::string sibStem = sib.path().stem().string();
            if (!core::EqualsIgnoreCaseAscii(sibStem, stem))
            {
                continue;
            }
            const std::string sibExt = sib.path().extension().string();
            if (core::EqualsIgnoreCaseAscii(sibExt, ".ebp") && !parsedEbp.has_value())
            {
                if (auto f = core::MappedFile::Open(sib.path()))
                {
                    if (auto e = assets::ParseEbp(f.Value().Bytes()))
                    {
                        parsedEbp = std::move(e).TakeValue();
                    }
                }
            }
            else if (core::EqualsIgnoreCaseAscii(sibExt, ".r3m") && !parsedR3m.has_value())
            {
                if (auto f = core::MappedFile::Open(sib.path()))
                {
                    if (auto m = assets::ParseR3m(f.Value().Bytes()))
                    {
                        parsedR3m = std::move(m).TakeValue();
                    }
                }
            }
        }

        world::BspCollision collision;
        const auto buildRes = collision.Build(parsedBsp.Value(), parsedEbp ? &(*parsedEbp) : nullptr,
                                              parsedR3m ? &(*parsedR3m) : nullptr);
        SYN_CHECK(buildRes.Ok());
        totalFaces += collision.FaceCount();
        totalWalls += collision.WallCount();

        const float yCenter = collision.GetFirstYpos({0.0f, 0.0f, 0.0f}, true);
        const float yOffset = collision.GetFirstYpos({120.0f, 0.0f, -120.0f}, true);
        SYN_CHECK(std::isfinite(yCenter));
        SYN_CHECK(std::isfinite(yOffset));
        float stepY = 0.0f;
        (void)collision.TryStepFloorY({0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 10.0f}, stepY);
        core::Vec3 pushback{};
        (void)collision.CanGoThere({0.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}, pushback);
        const core::Vec3 slid = collision.SlideMove({0.0f, 0.0f, 0.0f}, {15.0f, 0.0f, 15.0f});
        SYN_CHECK(std::isfinite(slid.x) && std::isfinite(slid.y) && std::isfinite(slid.z));
    }

    ctx.Note("GM-26 48-Map BSP+Collision Audit: maps=" + std::to_string(bspPaths.size()) +
             " faces=" + std::to_string(totalFaces) + " walls=" + std::to_string(totalWalls));

    // Hardware D3D11 --d3d-debug render verification across major retail maps
    core::Log log;
    app::WindowDesc wdesc{};
    wdesc.hidden = true;
    wdesc.clientWidth = 640u;
    wdesc.clientHeight = 360u;
    auto window = app::Window::Create(wdesc);
    SYN_REQUIRE(window.Ok());

    render::RenderDeviceDesc rdesc{};
    rdesc.nativeWindow = window.Value()->NativeHandle();
    rdesc.width = 640u;
    rdesc.height = 360u;
    rdesc.enableDebugLayer = true;
    rdesc.useWarp = false;
    auto devRes = render::RenderDevice::Create(rdesc, log);
    if (!devRes)
    {
        if (devRes.GetError().message.find(render::kDebugLayerMissingText) != std::string::npos)
        {
            SYN_SKIP(devRes.GetError().message);
        }
        SYN_REQUIRE(devRes.Ok());
    }
    std::unique_ptr<render::RenderDevice> device = std::move(devRes).TakeValue();

    std::uint32_t mapsRendered = 0u;
    {
        render::SceneTarget scene(*device, 1.0);
        SYN_REQUIRE(scene.Initialize().Ok());

        constexpr std::array<const char*, 8> kMajorStems{
            "lobby", "neutralc", "neutrala", "neutralb", "sette", "resources", "elan", "bellato"};
        const float clear[4]{0.05f, 0.08f, 0.12f, 1.0f};
        for (const char* wantStem : kMajorStems)
        {
            const auto it = std::find_if(bspPaths.begin(), bspPaths.end(), [&](const std::filesystem::path& p)
            {
                return core::EqualsIgnoreCaseAscii(p.stem().string(), wantStem);
            });
            if (it == bspPaths.end())
            {
                continue;
            }
            render::AssetPreviewScene preview(*device);
            SYN_REQUIRE(preview.Initialize().Ok());
            SYN_REQUIRE(preview.LoadMap(*ctx.AssetRoot(), it->string()).Ok());
            const render::PreviewSceneStats stats = preview.Stats();
            SYN_CHECK(stats.hasMap);
            SYN_CHECK(stats.mapVertices > 0u);
            for (int f = 0; f < 2; ++f)
            {
                device->BeginFrame(clear);
                SYN_REQUIRE(scene.Begin(clear));
                preview.Draw(scene, static_cast<double>(f) * 0.25);
                scene.ResolveToBackBuffer();
                SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
            }
            ++mapsRendered;
        }
    }
    SYN_CHECK(mapsRendered >= 6u);

    const render::DebugMessageCounts counts = device->DrainDebugMessages();
    SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    device.reset();
    window.Value().reset();
    SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(log), 0u);
}

SYN_TEST(AcceptanceGate, Gm26Endurance2532Actors300FrameMemoryAndFpsSoak)
{
    SYN_REQUIRE_ASSETS(ctx);
    constexpr std::uint32_t kActorCount = 2532u;
#ifdef NDEBUG
    constexpr std::uint32_t kFrameCount = 300u;
    constexpr bool kSoakDebugLayer = false;
#else
    constexpr std::uint32_t kFrameCount = 15u;
    constexpr bool kSoakDebugLayer = true;
#endif
    constexpr std::uint32_t kWidth = 1920u;
    constexpr std::uint32_t kHeight = 1080u;

    const core::Vec3 eye{0.0f, 38.0f, -155.0f};
    const core::Mat4 vp = core::Multiply(
        core::LookAtLH(eye, {0.0f, 18.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
        core::PerspectiveFovLH(1.0471976f, static_cast<float>(kWidth) / static_cast<float>(kHeight), 1.0f, 5000.0f));
    const core::Vec3 camRight{1.0f, 0.0f, 0.0f};
    const core::Vec3 camUp{0.0f, 1.0f, 0.0f};
    const float clear[4]{0.06f, 0.09f, 0.14f, 1.0f};

    std::vector<render::VfxQuadInstance> vfxInstances(128u);
    for (std::uint32_t i = 0; i < 128u; ++i)
    {
        vfxInstances[i].x = static_cast<float>(i % 16u) * 20.0f - 150.0f;
        vfxInstances[i].y = 14.0f;
        vfxInstances[i].z = static_cast<float>(i / 16u) * 25.0f - 20.0f;
        vfxInstances[i].size = 7.5f;
        vfxInstances[i].r = 0.35f + 0.55f * static_cast<float>(i % 3u == 0u);
        vfxInstances[i].g = 0.65f;
        vfxInstances[i].b = 0.95f;
        vfxInstances[i].a = 0.85f;
        vfxInstances[i].kind = i % 4u;
        vfxInstances[i].progress = static_cast<float>(i % 10u) * 0.08f;
    }

    const std::array<render::DynamicPointLight, 8> pointLights{{
        {{-90.0f, 22.0f, -60.0f}, 160.0f, {1.0f, 0.72f, 0.35f}, 1.35f},
        {{-30.0f, 22.0f, -45.0f}, 160.0f, {0.35f, 0.78f, 1.0f}, 1.25f},
        {{30.0f, 22.0f, -45.0f}, 160.0f, {1.0f, 0.45f, 0.25f}, 1.25f},
        {{90.0f, 22.0f, -60.0f}, 160.0f, {0.55f, 0.95f, 0.45f}, 1.20f},
        {{-60.0f, 24.0f, 60.0f}, 180.0f, {0.95f, 0.65f, 0.25f}, 1.15f},
        {{0.0f, 26.0f, 80.0f}, 180.0f, {0.40f, 0.75f, 1.0f}, 1.20f},
        {{60.0f, 24.0f, 60.0f}, 180.0f, {1.0f, 0.50f, 0.85f}, 1.15f},
        {{0.0f, 30.0f, -110.0f}, 200.0f, {1.0f, 0.90f, 0.70f}, 1.10f},
    }};

    world::EntityStore store(4096u);
    for (std::uint32_t i = 0; i < kActorCount; ++i)
    {
        world::SpawnDesc sd{};
        sd.kind = world::EntityKind::Player;
        sd.netIndex = static_cast<std::uint16_t>(i);
        sd.netSerial = 300000u + i;
        sd.position = {static_cast<float>(i % 64u) * 35.0f - 1100.0f, 0.0f,
                       static_cast<float>(i / 64u) * 55.0f - 1100.0f};
        sd.yaw = static_cast<float>(i % 16u) * 0.39f;
        sd.radius = 12.0f;
        sd.raceCode = static_cast<std::uint8_t>(i % render::kMaxActorCategories);
        sd.animState = static_cast<std::uint8_t>(i % render::kMaxAnimStates);
        sd.upgradeLevel = static_cast<std::uint8_t>(i % 8u);
        sd.animTime = static_cast<float>(i % 16u) * 0.15f;
        sd.flags = world::EntityFlag::Alive | world::EntityFlag::Moving;
        (void)store.Spawn(sd);
    }
    world::VisibilityCuller culler;
    world::CullParams cullParams{};
    cullParams.frustum = core::FrustumFromViewProjection(vp);
    cullParams.cameraPosition = eye;
    cullParams.maxDistance = 1200.0f;
    std::vector<std::uint32_t> visibleDense;
    visibleDense.reserve(kActorCount);
    std::vector<render::CharacterRenderInput> visibleInputs;
    visibleInputs.reserve(kActorCount);

    const std::filesystem::path ddsPath =
        *ctx.AssetRoot() / "Effect" / "Character_3" / "ranking_reward" / "src" / "circle" / "magic_jupiter01.dds";
    const std::filesystem::path sprPath = *ctx.AssetRoot() / "SpriteImage" / "item.spr";

    auto loadUiAndVfxResources = [&](render::BatchedVfxRenderer& vfx,
                                     render::UiQuadRenderer& uiRenderer)
    {
        if (std::filesystem::exists(ddsPath))
        {
            (void)vfx.LoadParticleTextureFromDds(ddsPath);
        }
        if (std::filesystem::exists(sprPath))
        {
            (void)uiRenderer.LoadIconAtlasFromSpr(sprPath);
        }
        SYN_CHECK(uiRenderer.LoadMinimapRadarForMap(*ctx.AssetRoot(), "Cor_Field.spr"));
        SYN_CHECK(uiRenderer.LoadUiSkinFromInstall(*ctx.AssetRoot()));
        SYN_CHECK(uiRenderer.HasUiSkin());
        SYN_CHECK(uiRenderer.LoadedSkinPartCount() >= 6u);
    };

    // Phase A: Hardware --d3d-debug validation, device-lost recovery, and retail showcase PNG capture
    std::uint32_t d3dDebugErrors = 0u;
    std::uint32_t skinPartsLoaded = 0u;
    {
        core::Log dbgLog;
        app::WindowDesc wdesc{};
        wdesc.hidden = true;
        wdesc.clientWidth = kWidth;
        wdesc.clientHeight = kHeight;
        auto window = app::Window::Create(wdesc);
        SYN_REQUIRE(window.Ok());

        render::RenderDeviceDesc rdesc{};
        rdesc.nativeWindow = window.Value()->NativeHandle();
        rdesc.width = kWidth;
        rdesc.height = kHeight;
        rdesc.enableDebugLayer = true;
        rdesc.useWarp = false;
        auto devRes = render::RenderDevice::Create(rdesc, dbgLog);
        if (!devRes)
        {
            if (devRes.GetError().message.find(render::kDebugLayerMissingText) != std::string::npos)
            {
                SYN_SKIP(devRes.GetError().message);
            }
            SYN_REQUIRE(devRes.Ok());
        }
        std::unique_ptr<render::RenderDevice> device = std::move(devRes).TakeValue();

        {
            core::JobSystem jobs;
            render::SceneTarget scene(*device, 1.0);
            render::AssetPreviewScene mapScene(*device);
            render::ModularCharacterRenderer chars(*device);
            render::BatchedVfxRenderer vfx;
            render::UiQuadRenderer uiRenderer;
            SYN_REQUIRE(mapScene.LoadMap(*ctx.AssetRoot(), "Map/NeutralC/NeutralC.bsp").Ok());
            SYN_REQUIRE(scene.Initialize().Ok());
            SYN_REQUIRE(mapScene.Initialize().Ok());
            SYN_REQUIRE(chars.Initialize().Ok());
            SYN_REQUIRE(vfx.Initialize(*device).Ok());
            SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());
            loadUiAndVfxResources(vfx, uiRenderer);
            skinPartsLoaded = uiRenderer.LoadedSkinPartCount();

            std::uint32_t racesLoaded = 0u;
            std::uint32_t partsLoaded = 0u;
            app::LoadModularRacesFromInstall(*ctx.AssetRoot(), chars, racesLoaded, partsLoaded, dbgLog);
            SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

            const render::PreviewSceneStats mStats = mapScene.Stats();
            chars.SetFogParams(mStats.hasFog, mStats.fogR, mStats.fogG, mStats.fogB, mStats.fogStart, mStats.fogEnd);
            chars.SetDynamicPointLights(pointLights);
            mapScene.SetDynamicPointLights(pointLights);
            mapScene.SetElapsedSeconds(0.5f);

            std::vector<render::CharacterRenderInput> showcase;
            showcase.reserve(60u);
            for (std::uint32_t c = 0; c < render::kMaxActorCategories; ++c)
            {
                render::CharacterRenderInput hero{};
                hero.x = (static_cast<float>(c) - 4.5f) * 24.0f;
                hero.y = 0.0f;
                hero.z = -40.0f;
                hero.yaw = 3.14159f;
                hero.scale = 1.0f;
                hero.raceCode = static_cast<std::uint8_t>(c);
                hero.animState = static_cast<std::uint8_t>(c % render::kMaxAnimStates);
                hero.prevAnimState = 0u;
                hero.animBlendAlpha = 0.6f;
                hero.upgradeLevel = (c < 5u) ? static_cast<std::uint8_t>(4u + (c % 4u)) : 0u;
                hero.animTime = 0.35f * static_cast<float>(c);
                hero.distSq = 100.0f * 100.0f;
                showcase.push_back(hero);
            }
            for (std::uint32_t b = 0; b < 50u; ++b)
            {
                render::CharacterRenderInput crowd{};
                crowd.x = (static_cast<float>(b % 10u) - 4.5f) * 32.0f;
                crowd.y = 0.0f;
                crowd.z = 60.0f + static_cast<float>(b / 10u) * 40.0f;
                crowd.yaw = 3.14159f;
                crowd.scale = 1.0f;
                crowd.raceCode = static_cast<std::uint8_t>(b % render::kMaxActorCategories);
                crowd.animState = static_cast<std::uint8_t>((b + 1u) % 3u);
                crowd.upgradeLevel = static_cast<std::uint8_t>(b % 8u);
                crowd.animTime = 0.2f * static_cast<float>(b);
                crowd.distSq = 250.0f * 250.0f;
                showcase.push_back(crowd);
            }

            culler.Cull(store, cullParams, jobs, visibleDense);
            ui::UiSystem ui;
            ui.SetScreen(ui::UiScreen::InGameHud);
            ui.Settings().showMinimap = true;
            std::vector<render::UiQuadInstance> uiQuads;
            uiQuads.reserve(4096u);

            ui::HudSnapshot snap{};
            snap.viewportWidth = kWidth;
            snap.viewportHeight = kHeight;
            snap.viewProj = vp;
            snap.cameraPos = eye;
            snap.localPos = {0.0f, 0.0f, -40.0f};
            snap.characterName = "GM26-RetailShowcase";
            snap.hp = 8500;
            snap.maxHp = 10000;
            snap.fp = 4200;
            snap.maxFp = 5000;
            snap.sp = 2700;
            snap.maxSp = 3000;
            snap.dp = 1800;
            snap.maxDp = 2500;
            snap.fps = 110.0;
            snap.store = &store;
            snap.visibleDense = visibleDense;
            snap.hasIconAtlas = uiRenderer.HasIconAtlas();
            snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();
            snap.iconAtlasCount = uiRenderer.LoadedIconCount();
            snap.iconGridCols = uiRenderer.IconGridCols();
            snap.iconGridRows = uiRenderer.IconGridRows();
            snap.skinAtlas = uiRenderer.SkinAtlas();
            snap.localFacingRad = 0.35f;
            snap.targetUi = {true, 300005u, "Accretia Striker", 0.72f};
            (void)ui.BuildFrameQuads(snap, uiQuads);

            chars.PrepareFrame(jobs, showcase, 0.5f);
            device->BeginFrame(clear);
            SYN_REQUIRE(scene.Begin(clear));
            mapScene.DrawWithViewProjection(scene, vp, eye);
            chars.Draw(vp, eye);
            SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
            scene.ResolveToBackBuffer();
            SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());

            char* shotPath = nullptr;
            std::size_t shotLen = 0;
            if (_dupenv_s(&shotPath, &shotLen, "SYNAPTIX_GM26_FINAL_SHOWCASE_PATH") == 0 && shotPath != nullptr &&
                *shotPath != '\0')
            {
                std::uint32_t cw = 0;
                std::uint32_t ch = 0;
                if (auto px = device->CaptureBackBufferRgba(cw, ch); px)
                {
                    (void)render::WritePng(shotPath, cw, ch, px.Value());
                }
            }
            std::free(shotPath);
            SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);

            // Simulate device loss & verify full pipeline + UI resource reload under debug layer
            device->SimulateDeviceLost();
            SYN_REQUIRE(device->Recreate().Ok());
            vfx.Shutdown();
            uiRenderer.Shutdown();
            SYN_REQUIRE(vfx.Initialize(*device).Ok());
            SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());
            loadUiAndVfxResources(vfx, uiRenderer);
            snap.skinAtlas = uiRenderer.SkinAtlas();
            (void)ui.BuildFrameQuads(snap, uiQuads);

            chars.PrepareFrame(jobs, showcase, 0.75f);
            device->BeginFrame(clear);
            SYN_REQUIRE(scene.Begin(clear));
            mapScene.DrawWithViewProjection(scene, vp, eye);
            chars.Draw(vp, eye);
            SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
            scene.ResolveToBackBuffer();
            SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());
            SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        }

        const render::DebugMessageCounts counts = device->DrainDebugMessages();
        d3dDebugErrors = counts.corruption + counts.error + counts.warning;
        SYN_CHECK_EQ(d3dDebugErrors, 0u);
        device.reset();
        window.Value().reset();
        SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(dbgLog), 0u);
    }

    // Phase B: Sustained 300-frame Release (or 15-frame Debug) 1920x1080 soak with working-set & FPS verification
    std::uint32_t visibleActors = 0u;
    std::uint32_t liveObjectsAtExit = 0u;
    double avgFrameMs = 0.0;
    double p95FrameMs = 0.0;
    double avgFps = 0.0;
    double startWorkingSetMb = 0.0;
    double endWorkingSetMb = 0.0;

    auto readWorkingSetMb = []() -> double
    {
        PROCESS_MEMORY_COUNTERS pmc{};
        pmc.cb = sizeof(pmc);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)) != 0)
        {
            return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
        }
        return 0.0;
    };

    {
        core::Log soakLog;
        app::WindowDesc wdesc{};
        wdesc.hidden = true;
        wdesc.clientWidth = kWidth;
        wdesc.clientHeight = kHeight;
        auto window = app::Window::Create(wdesc);
        SYN_REQUIRE(window.Ok());

        render::RenderDeviceDesc rdesc{};
        rdesc.nativeWindow = window.Value()->NativeHandle();
        rdesc.width = kWidth;
        rdesc.height = kHeight;
        rdesc.enableDebugLayer = kSoakDebugLayer;
        rdesc.useWarp = false;
        auto devRes = render::RenderDevice::Create(rdesc, soakLog);
        SYN_REQUIRE(devRes.Ok());
        std::unique_ptr<render::RenderDevice> device = std::move(devRes).TakeValue();

        {
            core::JobSystem jobs;
            render::SceneTarget scene(*device, 1.0);
            render::AssetPreviewScene mapScene(*device);
            render::ModularCharacterRenderer chars(*device);
            render::BatchedVfxRenderer vfx;
            render::UiQuadRenderer uiRenderer;
            SYN_REQUIRE(mapScene.LoadMap(*ctx.AssetRoot(), "Map/NeutralC/NeutralC.bsp").Ok());
            SYN_REQUIRE(scene.Initialize().Ok());
            SYN_REQUIRE(mapScene.Initialize().Ok());
            SYN_REQUIRE(chars.Initialize().Ok());
            SYN_REQUIRE(vfx.Initialize(*device).Ok());
            SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());
            loadUiAndVfxResources(vfx, uiRenderer);

            std::uint32_t racesLoaded = 0u;
            std::uint32_t partsLoaded = 0u;
            app::LoadModularRacesFromInstall(*ctx.AssetRoot(), chars, racesLoaded, partsLoaded, soakLog);
            SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

            const render::PreviewSceneStats mStats = mapScene.Stats();
            chars.SetFogParams(mStats.hasFog, mStats.fogR, mStats.fogG, mStats.fogB, mStats.fogStart, mStats.fogEnd);
            chars.SetDynamicPointLights(pointLights);
            mapScene.SetDynamicPointLights(pointLights);

            ui::UiSystem ui;
            ui.SetScreen(ui::UiScreen::InGameHud);
            ui.Settings().showMinimap = true;
            std::vector<render::UiQuadInstance> uiQuads;
            uiQuads.reserve(4096u);

            auto runOneFrame = [&](std::uint32_t frameIdx)
            {
                const float elapsed = static_cast<float>(frameIdx) * (1.0f / 60.0f);
                mapScene.SetElapsedSeconds(elapsed);

                auto mutCols = store.Columns();
                for (std::uint32_t i = 0; i < kActorCount; ++i)
                {
                    mutCols.animTime[i] += 0.016f;
                    mutCols.yaw[i] += 0.005f;
                }
                culler.Cull(store, cullParams, jobs, visibleDense);
                visibleInputs.clear();
                const auto cols = store.ConstColumns();
                for (const std::uint32_t d : visibleDense)
                {
                    render::CharacterRenderInput ci{};
                    ci.x = cols.x[d];
                    ci.y = cols.y[d];
                    ci.z = cols.z[d];
                    ci.yaw = cols.yaw[d];
                    ci.scale = 1.0f;
                    ci.raceCode = cols.raceCode[d];
                    ci.animState = cols.animState[d];
                    ci.upgradeLevel = cols.upgradeLevel[d];
                    ci.animTime = cols.animTime[d];
                    const float dx = ci.x - eye.x;
                    const float dy = ci.y - eye.y;
                    const float dz = ci.z - eye.z;
                    ci.distSq = dx * dx + dy * dy + dz * dz;
                    visibleInputs.push_back(ci);
                }
                chars.PrepareFrame(jobs, visibleInputs, elapsed);

                ui::HudSnapshot snap{};
                snap.viewportWidth = kWidth;
                snap.viewportHeight = kHeight;
                snap.viewProj = vp;
                snap.cameraPos = eye;
                snap.localPos = {0.0f, 0.0f, 0.0f};
                snap.characterName = "GM26-Soak2532";
                snap.hp = 10000;
                snap.maxHp = 10000;
                snap.fp = 5000;
                snap.maxFp = 5000;
                snap.sp = 3000;
                snap.maxSp = 3000;
                snap.fps = (avgFps > 0.0) ? avgFps : 60.0;
                snap.store = &store;
                snap.visibleDense = visibleDense;
                snap.hasIconAtlas = uiRenderer.HasIconAtlas();
                snap.hasMinimapRadar = uiRenderer.HasMinimapRadar();
                snap.iconAtlasCount = uiRenderer.LoadedIconCount();
                snap.iconGridCols = uiRenderer.IconGridCols();
                snap.iconGridRows = uiRenderer.IconGridRows();
                snap.skinAtlas = uiRenderer.SkinAtlas();
                snap.localFacingRad = elapsed * 0.25f;
                (void)ui.BuildFrameQuads(snap, uiQuads);

                device->BeginFrame(clear);
                SYN_REQUIRE(scene.Begin(clear));
                mapScene.DrawWithViewProjection(scene, vp, eye);
                chars.Draw(vp, eye);
                SYN_REQUIRE(vfx.Draw(*device, vp, camRight, camUp, vfxInstances).Ok());
                scene.ResolveToBackBuffer();
                SYN_REQUIRE(uiRenderer.Draw(*device, kWidth, kHeight, uiQuads).Ok());
                SYN_REQUIRE(device->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
            };

            // Warmup + simulated device-lost recovery before sampling baseline working set
            runOneFrame(0u);
            device->SimulateDeviceLost();
            SYN_REQUIRE(device->Recreate().Ok());
            vfx.Shutdown();
            uiRenderer.Shutdown();
            SYN_REQUIRE(vfx.Initialize(*device).Ok());
            SYN_REQUIRE(uiRenderer.Initialize(*device).Ok());
            loadUiAndVfxResources(vfx, uiRenderer);
            runOneFrame(1u);
            startWorkingSetMb = readWorkingSetMb();

            std::vector<double> frameMs(kFrameCount, 0.0);
            for (std::uint32_t f = 0; f < kFrameCount; ++f)
            {
                const std::uint64_t tStart = core::Clock::NowNanoseconds();
                runOneFrame(f + 2u);
                frameMs[f] = static_cast<double>(core::Clock::NowNanoseconds() - tStart) * 1e-6;
            }
            endWorkingSetMb = readWorkingSetMb();
            visibleActors = static_cast<std::uint32_t>(visibleInputs.size());

            double sumMs = 0.0;
            for (double ms : frameMs)
            {
                sumMs += ms;
            }
            avgFrameMs = sumMs / static_cast<double>(kFrameCount);
            std::sort(frameMs.begin(), frameMs.end());
            p95FrameMs = frameMs[(kFrameCount * 95u) / 100u];
            avgFps = (avgFrameMs > 0.0) ? (1000.0 / avgFrameMs) : 0.0;

            if (kSoakDebugLayer)
            {
                const render::DebugMessageCounts soakCounts = device->DrainDebugMessages();
                const std::uint32_t soakErr = soakCounts.corruption + soakCounts.error + soakCounts.warning;
                d3dDebugErrors += soakErr;
                SYN_CHECK_EQ(soakErr, 0u);
            }
        }

        device.reset();
        window.Value().reset();
        liveObjectsAtExit = render::ReportLiveGraphicsObjects(soakLog);
        SYN_CHECK_EQ(liveObjectsAtExit, 0u);
    }

    const double workingSetGrowthMb = endWorkingSetMb - startWorkingSetMb;
    ctx.Note("GM-26 Endurance Soak (" + std::to_string(kFrameCount) + " frames @ 1920x1080): avgMs=" +
             std::to_string(avgFrameMs) + " p95Ms=" + std::to_string(p95FrameMs) + " avgFps=" +
             std::to_string(avgFps) + " startWS=" + std::to_string(startWorkingSetMb) + "MB endWS=" +
             std::to_string(endWorkingSetMb) + "MB delta=" + std::to_string(workingSetGrowthMb) +
             "MB skinParts=" + std::to_string(skinPartsLoaded));

    {
        char* soakPath = nullptr;
        std::size_t soakLen = 0;
        if (_dupenv_s(&soakPath, &soakLen, "SYNAPTIX_GM26_SOAK_JSON") == 0 && soakPath != nullptr && *soakPath != '\0')
        {
            std::ofstream out(soakPath, std::ios::trunc);
            if (out.is_open())
            {
                out << "{\n"
                    << "  \"players\": " << kActorCount << ",\n"
                    << "  \"visibleActors\": " << visibleActors << ",\n"
                    << "  \"frames\": " << kFrameCount << ",\n"
                    << "  \"resolution\": \"1920x1080\",\n"
                    << "  \"avgFrameMs\": " << avgFrameMs << ",\n"
                    << "  \"p95FrameMs\": " << p95FrameMs << ",\n"
                    << "  \"avgFps\": " << avgFps << ",\n"
                    << "  \"startWorkingSetMb\": " << startWorkingSetMb << ",\n"
                    << "  \"endWorkingSetMb\": " << endWorkingSetMb << ",\n"
                    << "  \"skinPartsLoaded\": " << skinPartsLoaded << ",\n"
                    << "  \"d3dDebugErrors\": " << d3dDebugErrors << ",\n"
                    << "  \"liveObjectsAtExit\": " << liveObjectsAtExit << "\n"
                    << "}\n";
            }
        }
        std::free(soakPath);
    }

    SYN_CHECK(workingSetGrowthMb <= 32.0);
#ifdef NDEBUG
    SYN_CHECK(avgFps >= 85.0);
#else
    SYN_CHECK(avgFps >= 10.0);
#endif
}

SYN_TEST(RenderParity, R3mUvAnimMultiLayerAndAnimatedR3eObjects)
{
    if (!ctx.AssetRoot().has_value())
    {
        SYN_SKIP("RF asset root unavailable");
    }
    const std::filesystem::path clientRoot = *ctx.AssetRoot();
    if (!std::filesystem::exists(clientRoot / "Map" / "lobby" / "lobby.bsp") ||
        !std::filesystem::exists(clientRoot / "Map" / "neutralA" / "neutralA.bsp"))
    {
        SYN_SKIP("Lobby or neutralA map assets unavailable");
    }

    auto fixture = MakeFixture(320, 240);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene scene(device);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(scene.Initialize().Ok());

        SYN_REQUIRE(scene.LoadMap(clientRoot, "lobby").Ok());
        const render::PreviewSceneStats lobbyStats = scene.Stats();
        SYN_CHECK(lobbyStats.hasMap);
        SYN_CHECK(lobbyStats.animatedMaterialBatches > 0u);
        SYN_CHECK(lobbyStats.multiLayerOverlayBatches > 0u);

        const float clear[4] = {0.02f, 0.03f, 0.06f, 1.0f};
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.Draw(target, 0.0, 0.0f);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto px0 = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(px0.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.Draw(target, 1.75, 0.0f);
        target.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto px1 = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(px1.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        SYN_CHECK_EQ(w0, w1);
        SYN_CHECK_EQ(h0, h1);
        bool diff = false;
        for (std::size_t i = 0; i < px0.Value().size() && i < px1.Value().size(); ++i)
        {
            if (px0.Value()[i] != px1.Value()[i])
            {
                diff = true;
                break;
            }
        }
        SYN_CHECK(diff);

        SYN_REQUIRE(scene.LoadMap(clientRoot, "neutralA").Ok());
        const render::PreviewSceneStats naStats = scene.Stats();
        SYN_CHECK(naStats.hasMap);
        SYN_CHECK(naStats.animatedR3eObjects > 0u);

        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.Draw(target, 0.5, 0.0f);
        target.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
}

SYN_TEST(RenderParity, CamTrackEvaluationOnRealLobbyCam)
{
    if (!ctx.AssetRoot().has_value())
    {
        SYN_SKIP("RF asset root unavailable");
    }
    const std::filesystem::path clientRoot = *ctx.AssetRoot();
    const std::filesystem::path camPath = clientRoot / "Map" / "lobby" / "lobby.cam";
    if (!std::filesystem::exists(camPath) || !std::filesystem::exists(clientRoot / "Map" / "lobby" / "lobby.bsp"))
    {
        SYN_SKIP("lobby.cam or lobby.bsp unavailable");
    }

    auto fixture = MakeFixture(320, 240);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene scene(device);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(scene.LoadMap(clientRoot, "lobby").Ok());
        if (!scene.HasCameraTrack())
        {
            SYN_REQUIRE(scene.LoadCameraTrack(camPath).Ok());
        }

        SYN_CHECK(scene.HasCameraTrack());
        SYN_CHECK(scene.CameraTrackCount() >= 1u);
        SYN_CHECK_EQ(scene.Stats().cameraTrackCount, scene.CameraTrackCount());

        core::Mat4 vp0{};
        core::Mat4 vp1{};
        core::Vec3 eye0{};
        core::Vec3 eye1{};
        SYN_REQUIRE(scene.EvaluateCameraTrack(0.0, 320.0f / 240.0f, vp0, eye0, 0));
        SYN_REQUIRE(scene.EvaluateCameraTrack(3.0, 320.0f / 240.0f, vp1, eye1, 0));
        for (int i = 0; i < 16; ++i)
        {
            SYN_CHECK(std::isfinite(vp0.m[i]));
            SYN_CHECK(std::isfinite(vp1.m[i]));
        }
        const float eyeDeltaSq = (eye1.x - eye0.x) * (eye1.x - eye0.x) +
                                 (eye1.y - eye0.y) * (eye1.y - eye0.y) +
                                 (eye1.z - eye0.z) * (eye1.z - eye0.z);
        SYN_CHECK(eyeDeltaSq > 1.0e-3f);

        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        scene.SetElapsedSeconds(3.0f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.DrawWithViewProjection(target, vp1, eye1);
        target.ResolveToBackBuffer();
        std::uint32_t w = 0;
        std::uint32_t h = 0;
        auto px = device.CaptureBackBufferRgba(w, h);
        SYN_REQUIRE(px.Ok());
        SYN_CHECK_EQ(w, 320u);
        SYN_CHECK_EQ(h, 240u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
    }
}

SYN_TEST(RenderParity, SwordTraceCubicSplineAndAuraPolish)
{
    render::SwordTraceTrail trail;
    SYN_CHECK(!trail.IsActive());
    SYN_CHECK_EQ(trail.SegmentCount(), 0u);
    trail.SetActive(true);
    trail.SetColor(0.25f, 0.65f, 1.0f, 1.0f);
    for (int step = 0; step < 5; ++step)
    {
        const float ang = static_cast<float>(step) * 0.22f;
        const core::Vec3 base{std::cos(ang) * 4.0f, 8.0f, std::sin(ang) * 4.0f};
        const core::Vec3 tip{std::cos(ang) * 18.0f, 12.0f + static_cast<float>(step) * 0.5f, std::sin(ang) * 18.0f};
        trail.PushSample(base, tip, 1.0f / 60.0f);
    }
    SYN_CHECK_EQ(trail.SegmentCount(), 20u);

    std::vector<render::VfxQuadInstance> traceInsts;
    trail.EmitInstances(traceInsts);
    SYN_CHECK_EQ(traceInsts.size(), 20u);
    for (const render::VfxQuadInstance& inst : traceInsts)
    {
        SYN_CHECK_EQ(inst.kind, static_cast<std::uint32_t>(render::VfxVisualKind::SwordTrace));
        SYN_CHECK(std::isfinite(inst.pad0));
        SYN_CHECK(inst.pad1 > 0.001f);
        SYN_CHECK(inst.progress >= 0.0f && inst.progress < 1.0f);
    }

    trail.SetActive(false);
    for (int f = 0; f < 40 && trail.SegmentCount() > 0u; ++f)
    {
        trail.PushSample({0.0f, 8.0f, 0.0f}, {16.0f, 12.0f, 0.0f}, 1.0f / 60.0f);
    }
    SYN_CHECK_EQ(trail.SegmentCount(), 0u);

    trail.SetActive(true);
    trail.PushSample({0.0f, 0.0f, 0.0f}, {0.0f, 10.0f, 0.0f}, 1.0f / 60.0f);
    trail.PushSample({200.0f, 0.0f, 0.0f}, {200.0f, 10.0f, 0.0f}, 1.0f / 60.0f);
    SYN_CHECK_EQ(trail.SegmentCount(), 0u);

    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::ModularCharacterRenderer chars(device);
        render::BatchedVfxRenderer vfx;
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        render::ModularRaceAsset race{};
        race.name = "Wave1AuraRace";
        assets::Bone root{};
        root.record.name = "Bip01";
        root.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        root.record.worldMatrix = root.record.localMatrix;
        root.parent = -1;
        race.skeleton.bones.push_back(root);
        assets::AnimationTrack idleTrack{};
        idleTrack.name = "Bip01";
        idleTrack.maxTick = 4800;
        idleTrack.position = {{0.0f, 0.0f, 0.0f, 0}, {0.0f, 0.0f, 0.0f, 4800}};
        race.animations[0].tracks.push_back(idleTrack);

        render::ModularPartAsset body{};
        body.itemId = 101u;
        body.slot = 0u;
        body.texWidth = 1;
        body.texHeight = 1;
        body.texDxgiFormat = 28;
        body.texRowPitch = 4;
        body.texRgba8 = {180u, 180u, 180u, 255u};
        assets::MeshObject obj{};
        obj.record.localMatrix = root.record.localMatrix;
        obj.record.worldMatrix = root.record.worldMatrix;
        obj.boneNames.push_back("Bip01");
        obj.vertices = {
            {{-10.0f, -10.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 0.0f, 1.0f, {0, 0, 0, 0}, {1, 0, 0, 0}},
            {{0.0f, 10.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 0.5f, 0.0f, {0, 0, 0, 0}, {1, 0, 0, 0}},
            {{10.0f, -10.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 1.0f, 1.0f, {0, 0, 0, 0}, {1, 0, 0, 0}},
        };
        obj.indices = {0, 1, 2, 0, 2, 1};
        body.mesh.objects.push_back(std::move(obj));
        race.parts.push_back(std::move(body));
        race.defaultPartIndices[0] = 0;
        chars.RegisterRace(0, std::move(race));
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

        const core::Vec3 eye{0.0f, 4.0f, -26.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 1000.0f));
        core::JobSystem jobs;
        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        render::CharacterRenderInput hero{};
        hero.raceCode = 0;
        hero.animState = 0;
        hero.distSq = 676.0f;
        hero.upgradeLevel = 0;
        hero.equipParts[0] = 101u;
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.25f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        chars.Draw(vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto pxBase = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(pxBase.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        hero.upgradeLevel = 7u;
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.65f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        chars.Draw(vp, eye);
        const auto vfxRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, traceInsts);
        SYN_REQUIRE(vfxRes.Ok());
        SYN_CHECK_EQ(vfxRes.Value().drawCalls, 1u);
        target.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto pxAura = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(pxAura.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool diff = false;
        for (std::size_t i = 0; i < pxBase.Value().size() && i < pxAura.Value().size(); ++i)
        {
            if (pxBase.Value()[i] != pxAura.Value()[i])
            {
                diff = true;
                break;
            }
        }
        SYN_CHECK(diff);
    }
}

SYN_TEST(RenderParity, MapHelperFogAndInteriorZoneBlending)
{
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::AssetPreviewScene scene(device);
        SYN_REQUIRE(scene.Initialize().Ok());

        assets::MapHelperSpt helpers{};
        assets::MapHelperRecord fogInterior{};
        fogInterior.name = "DungeonEntryFog";
        fogInterior.flags = assets::kMapHelperFogColor | assets::kMapHelperInterior;
        fogInterior.id = 10;
        fogInterior.fogColor = 0xFF1080E0u;
        fogInterior.fogStart = 120.0f;
        fogInterior.fogEnd = 900.0f;
        fogInterior.bbMin = {-40.0f, -40.0f, -40.0f};
        fogInterior.bbMax = {40.0f, 40.0f, 40.0f};
        helpers.records.push_back(fogInterior);

        assets::MapHelperRecord musicOnly{};
        musicOnly.name = "PlazaMusic";
        musicOnly.flags = assets::kMapHelperMusic;
        musicOnly.id = 20;
        musicOnly.fogColor = 0xFFFF0000u;
        musicOnly.fogStart = 10.0f;
        musicOnly.fogEnd = 50.0f;
        musicOnly.bbMin = {100.0f, -10.0f, 100.0f};
        musicOnly.bbMax = {200.0f, 50.0f, 200.0f};
        helpers.records.push_back(musicOnly);

        scene.SetMapHelpers(std::move(helpers));
        SYN_CHECK_EQ(scene.MapHelperCount(), 2u);
        SYN_CHECK_EQ(scene.Stats().mapHelperCount, 2u);
        SYN_CHECK(!scene.IsInsideInteriorZone());

        scene.UpdateMapHelperZone({0.0f, 0.0f, 0.0f}, 0.1f);
        const render::PreviewSceneStats mid = scene.Stats();
        SYN_CHECK(scene.IsInsideInteriorZone());
        SYN_CHECK(mid.inInteriorZone);
        SYN_CHECK(mid.hasFog);
        SYN_CHECK(mid.fogEnd < 4400.0f && mid.fogEnd > 950.0f);
        SYN_CHECK(mid.fogB > 0.78f);

        scene.UpdateMapHelperZone({0.0f, 0.0f, 0.0f}, 0.5f);
        scene.UpdateMapHelperZone({0.0f, 0.0f, 0.0f}, 0.5f);
        const render::PreviewSceneStats settled = scene.Stats();
        SYN_CHECK(std::abs(settled.fogStart - 120.0f) < 1.0e-3f);
        SYN_CHECK(std::abs(settled.fogEnd - 900.0f) < 1.0e-3f);
        SYN_CHECK(std::abs(settled.fogR - (16.0f / 255.0f)) < 0.02f);
        SYN_CHECK(std::abs(settled.fogG - (128.0f / 255.0f)) < 0.02f);
        SYN_CHECK(std::abs(settled.fogB - (224.0f / 255.0f)) < 0.02f);

        scene.UpdateMapHelperZone({150.0f, 10.0f, 150.0f}, 0.5f);
        SYN_CHECK(!scene.IsInsideInteriorZone());
        SYN_CHECK(!scene.Stats().inInteriorZone);

        if (ctx.AssetRoot().has_value())
        {
            const std::filesystem::path ncBsp = *ctx.AssetRoot() / "Map" / "neutralC" / "neutralC.bsp";
            const std::filesystem::path ncSpt = *ctx.AssetRoot() / "Map" / "neutralC" / "NeutralCEXT.spt";
            if (std::filesystem::exists(ncBsp) && std::filesystem::exists(ncSpt))
            {
                SYN_REQUIRE(scene.LoadMap(*ctx.AssetRoot(), "neutralC").Ok());
                SYN_CHECK(scene.MapHelperCount() > 0u);
            }
        }
    }
}

SYN_TEST(RenderParity, DayNightAndWeatherConstantBufferTinting)
{
    render::EnvironmentLightingState env{};
    env.enabled = true;
    env.dayPhase = 0.50f;
    env.weather = render::WeatherKind::Clear;
    const render::EnvironmentTintResult noonTint = render::ComputeEnvironmentTint(env);

    env.dayPhase = 0.25f;
    const render::EnvironmentTintResult dawnTint = render::ComputeEnvironmentTint(env);

    env.dayPhase = 0.04f;
    env.weather = render::WeatherKind::Storm;
    env.weatherIntensity = 0.9f;
    const render::EnvironmentTintResult stormNightTint = render::ComputeEnvironmentTint(env);

    SYN_CHECK(noonTint.sunIntensity > stormNightTint.sunIntensity);
    SYN_CHECK(dawnTint.sunTint.x > dawnTint.sunTint.z);
    SYN_CHECK(stormNightTint.skyTint.x < noonTint.skyTint.x);
    SYN_CHECK(stormNightTint.weatherBlend >= 0.9f);
    for (const render::EnvironmentTintResult& res : {noonTint, dawnTint, stormNightTint})
    {
        SYN_CHECK(std::isfinite(res.sunDir.x));
        SYN_CHECK(std::isfinite(res.sunDir.y));
        SYN_CHECK(std::isfinite(res.sunDir.z));
    }

    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene preview(device);
        render::ModularCharacterRenderer chars(device);
        preview.LoadSyntheticTestScene();
        chars.RegisterSyntheticTestRace(0);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(preview.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

        const core::Vec3 eye{0.0f, 18.0f, -32.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 1000.0f));
        core::JobSystem jobs;
        render::CharacterRenderInput hero{};
        hero.raceCode = 0;
        hero.distSq = 100.0f;
        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        render::EnvironmentLightingState dayEnv{};
        dayEnv.enabled = true;
        dayEnv.dayPhase = 0.50f;
        dayEnv.weather = render::WeatherKind::Clear;
        preview.SetEnvironmentLighting(dayEnv);
        chars.SetEnvironmentLighting(dayEnv);
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.25f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        preview.Draw(target, 0.25);
        chars.Draw(vp, eye);
        SYN_CHECK_EQ(chars.Stats().instancedDrawCalls, 1u);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto pxDay = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(pxDay.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        render::EnvironmentLightingState nightEnv{};
        nightEnv.enabled = true;
        nightEnv.dayPhase = 0.04f;
        nightEnv.weather = render::WeatherKind::Storm;
        nightEnv.weatherIntensity = 0.9f;
        preview.SetEnvironmentLighting(nightEnv);
        chars.SetEnvironmentLighting(nightEnv);
        SYN_CHECK_EQ(chars.EnvironmentLighting().dayPhase, nightEnv.dayPhase);
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.25f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        preview.Draw(target, 0.25);
        chars.Draw(vp, eye);
        SYN_CHECK_EQ(chars.Stats().instancedDrawCalls, 1u);
        target.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto pxNight = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(pxNight.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool diff = false;
        for (std::size_t i = 0; i < pxDay.Value().size() && i < pxNight.Value().size(); ++i)
        {
            if (pxDay.Value()[i] != pxNight.Value()[i])
            {
                diff = true;
                break;
            }
        }
        SYN_CHECK(diff);
    }
}

SYN_TEST(RenderParity, CloakAndShieldSlot67AttachmentAndShading)
{
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::ModularCharacterRenderer chars(device);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());

        render::ModularRaceAsset race{};
        race.name = "Wave2CloakShieldRace";

        assets::Bone bRoot{};
        bRoot.record.name = "Bip01";
        bRoot.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        bRoot.record.worldMatrix = bRoot.record.localMatrix;
        bRoot.parent = -1;

        assets::Bone bSpine{};
        bSpine.record.name = "Bip01 Spine1";
        bSpine.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 12, 0, 1};
        bSpine.record.worldMatrix = bSpine.record.localMatrix;
        bSpine.parent = 0;

        assets::Bone bForearm{};
        bForearm.record.name = "Bip01 L Forearm";
        bForearm.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -10, 10, 0, 1};
        bForearm.record.worldMatrix = bForearm.record.localMatrix;
        bForearm.parent = 0;

        race.skeleton.bones = {bRoot, bSpine, bForearm};

        assets::AnimationTrack rootTrack{};
        rootTrack.name = "Bip01";
        rootTrack.maxTick = 4800;
        rootTrack.position = {{0.0f, 0.0f, 0.0f, 0}, {0.0f, 0.0f, 0.0f, 4800}};
        race.animations[0].tracks.push_back(rootTrack);

        auto makeRigidPart = [](std::uint16_t itemId, std::uint8_t slot, std::uint8_t r, std::uint8_t g,
                                std::uint8_t b, float offsetX)
        {
            render::ModularPartAsset part{};
            part.itemId = itemId;
            part.slot = slot;
            part.texWidth = 1;
            part.texHeight = 1;
            part.texDxgiFormat = 28;
            part.texRowPitch = 4;
            part.texRgba8 = {r, g, b, 255u};
            assets::MeshObject obj{};
            obj.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            obj.record.worldMatrix = obj.record.localMatrix;
            obj.vertices = {
                {{offsetX - 5.0f, 0.0f, -6.0f}, {0.0f, -1.0f, 0.0f}, 0.0f, 0.0f, {0, 0, 0, 0}, {0.0f, 0.0f, 0.0f, 0.0f}},
                {{offsetX, 0.0f, 6.0f}, {0.0f, -1.0f, 0.0f}, 0.5f, 1.0f, {0, 0, 0, 0}, {0.0f, 0.0f, 0.0f, 0.0f}},
                {{offsetX + 5.0f, 0.0f, -6.0f}, {0.0f, -1.0f, 0.0f}, 1.0f, 0.0f, {0, 0, 0, 0}, {0.0f, 0.0f, 0.0f, 0.0f}},
            };
            obj.indices = {0, 1, 2, 0, 2, 1};
            part.mesh.objects.push_back(std::move(obj));
            return part;
        };

        race.parts.push_back(makeRigidPart(101u, 0u, 150u, 150u, 150u, 0.0f));
        race.parts.push_back(makeRigidPart(6001u, 6u, 220u, 40u, 60u, 4.5f));
        race.parts.push_back(makeRigidPart(7001u, 7u, 60u, 180u, 255u, -4.5f));
        race.defaultPartIndices[0] = 0;

        chars.RegisterRace(0, std::move(race));
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

        SYN_CHECK_EQ(chars.ResolveBoneIndexForSlot(0, 6), 1);
        SYN_CHECK_EQ(chars.ResolveBoneIndexForSlot(0, 7), 2);
        SYN_CHECK_EQ(chars.ResolveBoneIndexForSlot(0, 6, "Bip01 L Forearm"), 2);

        const core::Vec3 eye{0.0f, 0.0f, -34.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 1000.0f));
        core::JobSystem jobs;
        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        render::CharacterRenderInput bareHero{};
        bareHero.raceCode = 0;
        bareHero.distSq = 200.0f * 200.0f;
        bareHero.equipParts[0] = 101u;
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&bareHero, 1), 0.5f);
        SYN_CHECK_EQ(chars.Stats().totalPartInstances, 1u);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        chars.Draw(vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto pxBare = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(pxBare.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        render::CharacterRenderInput gearedHero = bareHero;
        gearedHero.equipParts[6] = 6001u;
        gearedHero.equipParts[7] = 7001u;
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&gearedHero, 1), 0.75f);
        SYN_CHECK_EQ(chars.Stats().totalPartInstances, 3u);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        chars.Draw(vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto pxGeared = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(pxGeared.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool diff = false;
        for (std::size_t i = 0; i < pxBare.Value().size() && i < pxGeared.Value().size(); ++i)
        {
            if (pxBare.Value()[i] != pxGeared.Value()[i])
            {
                diff = true;
                break;
            }
        }
        SYN_CHECK(diff);
    }
}

SYN_TEST(RenderParity, FrustumAndBspLeafCullingReducesDrawBatches)
{
    if (!ctx.AssetRoot().has_value())
    {
        SYN_SKIP("RF asset root unavailable");
    }
    const std::filesystem::path clientRoot = *ctx.AssetRoot();
    if (!std::filesystem::exists(clientRoot / "Map" / "neutralA" / "neutralA.bsp"))
    {
        SYN_SKIP("neutralA map assets unavailable");
    }

    auto fixture = MakeFixture(320, 240);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene scene(device);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(scene.Initialize().Ok());
        SYN_REQUIRE(scene.LoadMap(clientRoot, "neutralA").Ok());

        const float clear[4] = {0.02f, 0.03f, 0.06f, 1.0f};
        const core::Vec3 eye{0.0f, 120.0f, 0.0f};
        const core::Mat4 tightVp = core::Multiply(
            core::LookAtLH(eye, {400.0f, 120.0f, 400.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(0.785398f, 4.0f / 3.0f, 2.0f, 6000.0f));

        scene.SetFrustumCullingEnabled(false);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.DrawWithViewProjection(target, tightVp, eye);
        target.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        const render::PreviewSceneStats statsUnculled = scene.Stats();

        scene.SetFrustumCullingEnabled(true);
        SYN_CHECK(scene.IsFrustumCullingEnabled());
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.DrawWithViewProjection(target, tightVp, eye);
        target.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        const render::PreviewSceneStats statsCulled = scene.Stats();

        SYN_CHECK(statsUnculled.visibleDrawBatches > 0u);
        SYN_CHECK_EQ(statsUnculled.culledDrawBatches, 0u);
        SYN_CHECK(statsCulled.culledDrawBatches > 0u);
        SYN_CHECK(statsCulled.visibleDrawBatches < statsUnculled.visibleDrawBatches);
        SYN_CHECK(statsCulled.visibleBspLeaves > 0u);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, R3eAnimatedEffectMeshDrawAndCulling)
{
    auto makeSyntheticR3e = []()
    {
        std::vector<std::uint8_t> buf;
        const auto appendBytes = [&](const void* ptr, std::size_t n)
        {
            const auto* p = static_cast<const std::uint8_t*>(ptr);
            buf.insert(buf.end(), p, p + n);
        };
        const auto appendPod = [&](const auto& val) { appendBytes(&val, sizeof(val)); };

        assets::R3eCompHeader ch{};
        ch.type = 0;
        ch.scale = 1.0f;
        ch.uvMin = 0.0f;
        ch.uvMax = 1.0f;
        const core::Vec3 verts[3] = {{-6.0f, 0.0f, -6.0f}, {0.0f, 0.0f, 8.0f}, {6.0f, 0.0f, -6.0f}};
        const std::uint32_t vcols[3] = {0xFF00FFFFu, 0xFFFF8000u, 0xFFFFFF00u};
        const std::int16_t uvs[6] = {-32767, -32767, 0, 32767, 32767, -32767};
        const assets::BspFace face{3u, 0u};
        const std::uint16_t faceId = 0u;
        const std::uint16_t vertIds[3] = {0u, 1u, 2u};
        assets::R3eMatGroup mg{};
        mg.faceNum = 1u;
        mg.faceStartId = 0u;
        mg.mtlId = -1;
        mg.objectId = 1u;

        const assets::BspPosKey posKeys[2] = {
            {0.0f, {0.0f, 0.0f, 0.0f}},
            {30.0f, {5.0f, 0.0f, 0.0f}},
        };
        assets::BspAniObject obj{};
        obj.flag = 1u;
        obj.parent = 0u;
        obj.frames = 60;
        obj.posCount = 2;
        obj.posOffset = 0u;

        const std::uint32_t secSizes[assets::kR3eDirectoryCount] = {
            sizeof(ch), sizeof(verts), sizeof(vcols), sizeof(uvs), sizeof(face),
            sizeof(faceId), sizeof(vertIds), sizeof(mg), sizeof(obj), sizeof(posKeys),
        };
        appendPod(assets::kR3eVersion);
        appendPod(std::uint32_t{0});
        std::uint32_t offset = static_cast<std::uint32_t>(assets::kR3eHeaderBytes);
        for (std::size_t i = 0; i < assets::kR3eDirectoryCount; ++i)
        {
            const assets::DirectoryEntry de{offset, secSizes[i]};
            appendPod(de);
            offset += secSizes[i];
        }
        appendPod(ch);
        appendBytes(verts, sizeof(verts));
        appendBytes(vcols, sizeof(vcols));
        appendBytes(uvs, sizeof(uvs));
        appendPod(face);
        appendPod(faceId);
        appendBytes(vertIds, sizeof(vertIds));
        appendPod(mg);
        appendPod(obj);
        appendBytes(posKeys, sizeof(posKeys));
        return buf;
    };

    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene scene(device);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(scene.Initialize().Ok());

        const std::vector<std::uint8_t> r3eBytes = makeSyntheticR3e();
        auto regRes = scene.RegisterEffectEntityBytes(r3eBytes);
        SYN_REQUIRE(regRes.Ok());
        const std::uint32_t effectId = regRes.Value();
        SYN_CHECK_EQ(scene.RegisteredEffectEntityCount(), 1u);

        const std::array<render::EffectEntityInstance, 2> instances = {{
            {effectId, {0.0f, 0.0f, 0.0f}, 0.0f, 1.0f},
            {effectId, {0.0f, 0.0f, -500.0f}, 0.0f, 1.0f},
        }};
        scene.SetActiveEffectEntities(instances);
        scene.SetFrustumCullingEnabled(true);

        const core::Vec3 eye{0.0f, 0.0f, -24.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 200.0f));
        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        scene.SetElapsedSeconds(0.0f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.DrawWithViewProjection(target, vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto px0 = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(px0.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        const render::PreviewSceneStats stats0 = scene.Stats();
        SYN_CHECK_EQ(stats0.effectR3eDraws, 1u);
        SYN_CHECK_EQ(stats0.culledDrawBatches, 1u);

        scene.SetElapsedSeconds(1.0f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        scene.DrawWithViewProjection(target, vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto px1 = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(px1.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool moved = false;
        for (std::size_t i = 0; i < px0.Value().size() && i < px1.Value().size(); ++i)
        {
            if (px0.Value()[i] != px1.Value()[i])
            {
                moved = true;
                break;
            }
        }
        SYN_CHECK(moved);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, TargetRingNuclearBlastAndVfxPointLightCb)
{
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene preview(device);
        render::ModularCharacterRenderer chars(device);
        render::BatchedVfxRenderer vfx;
        preview.LoadSyntheticTestScene();
        chars.RegisterSyntheticTestRace(0);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(preview.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        const core::Vec3 eye{0.0f, 16.0f, -34.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        core::JobSystem jobs;
        render::CharacterRenderInput hero{};
        hero.raceCode = 0;
        hero.distSq = 100.0f;
        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        preview.SetDynamicPointLights({});
        chars.SetDynamicPointLights({});
        SYN_CHECK_EQ(preview.ActivePointLightCount(), 0u);
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.25f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        preview.Draw(target, 0.25);
        chars.Draw(vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto pxDark = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(pxDark.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        std::vector<render::VfxQuadInstance> vfxInstances;
        render::AppendTargetSelectionRing(vfxInstances, {0.0f, 0.0f, 0.0f}, 12.0f, 0.2f, 0.9f, 1.0f, 0.25f);
        render::AppendNuclearBlastRings(vfxInstances, {2.0f, 0.0f, 2.0f}, 18.0f, 0.55f, 0.35f, true);
        for (int k = 0; k < 8; ++k)
        {
            render::VfxQuadInstance burst{};
            burst.x = static_cast<float>(k - 4) * 3.0f;
            burst.y = 4.0f;
            burst.z = 2.0f;
            burst.size = 4.0f;
            burst.r = 1.0f;
            burst.g = 0.55f;
            burst.b = 0.15f;
            burst.a = 0.9f;
            burst.kind = static_cast<std::uint32_t>(render::VfxVisualKind::HitBurst);
            burst.progress = 0.2f;
            vfxInstances.push_back(burst);
        }

        std::vector<render::DynamicPointLight> extractedLights;
        render::ExtractDynamicLightsFromVfx(vfxInstances, {}, extractedLights);
        SYN_CHECK_EQ(extractedLights.size(), render::kMaxDynamicPointLights);

        preview.SetDynamicPointLights(extractedLights);
        chars.SetDynamicPointLights(extractedLights);
        SYN_CHECK_EQ(preview.ActivePointLightCount(), static_cast<std::uint32_t>(render::kMaxDynamicPointLights));

        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), 0.35f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        preview.Draw(target, 0.35);
        chars.Draw(vp, eye);
        auto vfxRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, vfxInstances);
        SYN_REQUIRE(vfxRes.Ok());
        SYN_CHECK_EQ(vfxRes.Value().drawCalls, 1u);
        SYN_CHECK_EQ(vfxRes.Value().instancesDrawn, static_cast<std::uint32_t>(vfxInstances.size()));
        target.ResolveToBackBuffer();
        std::uint32_t w1 = 0;
        std::uint32_t h1 = 0;
        auto pxLit = device.CaptureBackBufferRgba(w1, h1);
        SYN_REQUIRE(pxLit.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool diff = false;
        for (std::size_t i = 0; i < pxDark.Value().size() && i < pxLit.Value().size(); ++i)
        {
            if (pxDark.Value()[i] != pxLit.Value()[i])
            {
                diff = true;
                break;
            }
        }
        SYN_CHECK(diff);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave4BatchCoalescingSortedDrawAndFresnelSheen)
{
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::AssetPreviewScene preview(device);
        render::ModularCharacterRenderer chars(device);
        preview.LoadSyntheticTestScene();
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(preview.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());

        // Build a synthetic race with shared textures across upper (slot 0) & lower (slot 1)
        // to exercise UploadRegisteredAssets coalesced LOD batching + metallic sheen shading.
        render::ModularRaceAsset race{};
        race.name = "Wave4Coalesced";
        assets::Bone bRoot{};
        bRoot.record.name = "Bip01";
        bRoot.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        bRoot.record.worldMatrix = bRoot.record.localMatrix;
        bRoot.parent = -1;
        race.skeleton.bones = {bRoot};
        assets::AnimationTrack rootTrack{};
        rootTrack.name = "Bip01";
        rootTrack.maxTick = 4800;
        rootTrack.position = {{0.0f, 0.0f, 0.0f, 0}, {0.0f, 0.0f, 0.0f, 4800}};
        race.animations[0].tracks.push_back(rootTrack);

        auto makeSlotPart = [](std::uint16_t itemId, std::uint8_t slot, float zMin, float zMax, bool withTex)
        {
            render::ModularPartAsset part{};
            part.itemId = itemId;
            part.slot = slot;
            if (withTex)
            {
                part.texWidth = 1;
                part.texHeight = 1;
                part.texDxgiFormat = 28;
                part.texRowPitch = 4;
                part.texRgba8 = {140u, 155u, 175u, 255u};
            }
            assets::MeshObject obj{};
            obj.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            obj.record.worldMatrix = obj.record.localMatrix;
            obj.vertices = {
                {{-4.0f, 0.0f, zMin}, {0.0f, 0.35f, -0.93f}, 0.0f, 0.0f, {0, 0, 0, 0}, {1, 0, 0, 0}},
                {{0.0f, 0.0f, zMax}, {0.0f, 0.35f, -0.93f}, 0.5f, 1.0f, {0, 0, 0, 0}, {1, 0, 0, 0}},
                {{4.0f, 0.0f, zMin}, {0.0f, 0.35f, -0.93f}, 1.0f, 0.0f, {0, 0, 0, 0}, {1, 0, 0, 0}},
            };
            obj.indices = {0, 1, 2};
            part.mesh.objects.push_back(std::move(obj));
            return part;
        };

        race.parts.push_back(makeSlotPart(100u, 0u, 0.0f, 6.0f, false));
        race.parts.push_back(makeSlotPart(101u, 1u, -6.0f, 0.0f, false));
        race.parts.push_back(makeSlotPart(501u, 5u, -2.0f, 4.0f, true));
        race.defaultPartIndices[0] = 0;
        race.defaultPartIndices[1] = 1;
        race.defaultPartIndices[5] = 2;

        chars.RegisterRace(0, std::move(race));
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());

        core::JobSystem jobs;
        const core::Vec3 eye{0.0f, 10.0f, -30.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 1000.0f));
        const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        // 1 LOD-0 hero -> all individual slots drawn (0, 1, 5 => 3 draw calls).
        render::CharacterRenderInput lod0Actor{};
        lod0Actor.raceCode = 0;
        lod0Actor.distSq = 50.0f * 50.0f;
        chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&lod0Actor, 1), 0.25f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        chars.Draw(vp, eye);
        target.ResolveToBackBuffer();
        SYN_CHECK_EQ(chars.Stats().instancedDrawCalls, 3u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        // 80 LOD-1/2 crowd actors -> upper+lower coalesce into 1 batch (+ weapon for LOD-1 = <= 2 draw calls).
        std::vector<render::CharacterRenderInput> crowd(80);
        for (std::size_t i = 0; i < crowd.size(); ++i)
        {
            crowd[i].raceCode = 0;
            crowd[i].x = static_cast<float>(i % 10) * 8.0f - 36.0f;
            crowd[i].distSq = (i < 40) ? (220.0f * 220.0f) : (290.0f * 290.0f);
        }
        chars.PrepareFrame(jobs, crowd, 0.50f);
        device.BeginFrame(clear);
        SYN_REQUIRE(target.Begin(clear));
        preview.DrawWithViewProjection(target, vp, eye);
        chars.Draw(vp, eye);
        target.ResolveToBackBuffer();
        SYN_CHECK(chars.Stats().instancedDrawCalls <= 2u);
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, ContactShadowPortalVortexAndSwordTrailRibbon)
{
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::BatchedVfxRenderer vfx;
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        const core::Vec3 eye{0.0f, 18.0f, -26.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        const float midClear[4] = {0.55f, 0.55f, 0.55f, 1.0f};

        // 1. ContactShadow alone darkens mid-gray ground via alphaBlend (1 draw call).
        std::vector<render::VfxQuadInstance> shadowOnly;
        render::AppendContactShadow(shadowOnly, {0.0f, 0.0f, 0.0f}, 9.0f, 0.72f);
        SYN_REQUIRE(shadowOnly.size() == 1u);

        device.BeginFrame(midClear);
        SYN_REQUIRE(target.Begin(midClear));
        auto shRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, shadowOnly);
        SYN_REQUIRE(shRes.Ok());
        SYN_CHECK_EQ(shRes.Value().drawCalls, 1u);
        SYN_CHECK_EQ(shRes.Value().instancesDrawn, 1u);
        target.ResolveToBackBuffer();
        std::uint32_t w0 = 0;
        std::uint32_t h0 = 0;
        auto pxShadow = device.CaptureBackBufferRgba(w0, h0);
        SYN_REQUIRE(pxShadow.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool darkenedCenter = false;
        for (std::size_t i = 0; i + 3 < pxShadow.Value().size(); i += 4)
        {
            if (pxShadow.Value()[i] < 120u && pxShadow.Value()[i + 1] < 120u)
            {
                darkenedCenter = true;
                break;
            }
        }
        SYN_CHECK(darkenedCenter);

        // 2. Mixed ContactShadow + PortalVortex + AppendSwordTrailRibbon renders across 2 blend passes.
        std::vector<render::VfxQuadInstance> mixed = shadowOnly;
        render::AppendPortalVortex(mixed, {4.0f, 0.0f, 2.0f}, 8.0f, 0.25f, 0.65f, 1.0f, 0.30f);
        render::AppendSwordTrailRibbon(mixed, {-4.0f, 2.0f, 0.0f}, {-2.0f, 7.0f, 1.0f},
                                       {-7.0f, 2.0f, -1.0f}, {-5.0f, 7.0f, 0.0f}, 0.9f, 0.35f, 0.1f, 0.92f, 0.1f);
        std::vector<render::DynamicPointLight> vfxLights;
        render::ExtractDynamicLightsFromVfx(mixed, {}, vfxLights);
        SYN_CHECK_EQ(vfxLights.size(), 2u); // PortalVortex + GroundLight; ContactShadow excluded

        const float darkClear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        device.BeginFrame(darkClear);
        SYN_REQUIRE(target.Begin(darkClear));
        auto mixRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, mixed);
        SYN_REQUIRE(mixRes.Ok());
        SYN_CHECK_EQ(mixRes.Value().drawCalls, 2u);
        SYN_CHECK_EQ(mixRes.Value().instancesDrawn, static_cast<std::uint32_t>(mixed.size()));
        target.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave5StealthHitFlashAndAnimatedSkyWater)
{
    auto makeWaterQuadR3e = []()
    {
        std::vector<std::uint8_t> buf;
        const auto appendBytes = [&](const void* ptr, std::size_t n)
        {
            const auto* p = static_cast<const std::uint8_t*>(ptr);
            buf.insert(buf.end(), p, p + n);
        };
        const auto appendPod = [&](const auto& val) { appendBytes(&val, sizeof(val)); };

        assets::R3eCompHeader ch{};
        ch.type = 0;
        ch.scale = 1.0f;
        ch.uvMin = 0.0f;
        ch.uvMax = 1.0f;
        const core::Vec3 verts[4] = {
            {-14.0f, 0.0f, -14.0f}, {14.0f, 0.0f, -14.0f}, {14.0f, 0.0f, 14.0f}, {-14.0f, 0.0f, 14.0f}};
        const std::uint32_t vcols[4] = {0x993088D8u, 0x993088D8u, 0x993088D8u, 0x993088D8u};
        const std::int16_t uvs[12] = {-32767, -32767, 32767, -32767, 32767, 32767,
                                      -32767, -32767, 32767, 32767, -32767, 32767};
        const assets::BspFace faces[2] = {{3u, 0u}, {3u, 3u}};
        const std::uint16_t faceIds[2] = {0u, 1u};
        const std::uint16_t vertIds[6] = {0u, 1u, 2u, 0u, 2u, 3u};
        assets::R3eMatGroup mg{};
        mg.faceNum = 2u;
        mg.faceStartId = 0u;
        mg.mtlId = -1;
        mg.objectId = 0u;

        const std::uint32_t secSizes[assets::kR3eDirectoryCount] = {
            sizeof(ch), sizeof(verts), sizeof(vcols), sizeof(uvs), sizeof(faces),
            sizeof(faceIds), sizeof(vertIds), sizeof(mg), 0u, 0u};
        appendPod(assets::kR3eVersion);
        appendPod(std::uint32_t{0});
        std::uint32_t offset = static_cast<std::uint32_t>(assets::kR3eHeaderBytes);
        for (std::size_t i = 0; i < assets::kR3eDirectoryCount; ++i)
        {
            const assets::DirectoryEntry de{offset, secSizes[i]};
            appendPod(de);
            offset += secSizes[i];
        }
        appendPod(ch);
        appendBytes(verts, sizeof(verts));
        appendBytes(vcols, sizeof(vcols));
        appendBytes(uvs, sizeof(uvs));
        appendBytes(faces, sizeof(faces));
        appendBytes(faceIds, sizeof(faceIds));
        appendBytes(vertIds, sizeof(vertIds));
        appendPod(mg);
        return buf;
    };

    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::ModularCharacterRenderer chars(device);
        render::AssetPreviewScene waterScene(device);
        chars.RegisterSyntheticTestRace(0);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(chars.Initialize().Ok());
        SYN_REQUIRE(chars.UploadRegisteredAssets().Ok());
        SYN_REQUIRE(waterScene.Initialize().Ok());

        core::JobSystem jobs;
        const core::Vec3 eye{0.0f, 14.0f, -24.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 0.0f, 2.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        const float bg[4] = {0.15f, 0.45f, 0.65f, 1.0f};

        const auto renderHero = [&](float stealthAlpha, float hitFlash, std::uint8_t auraKind, float elapsed,
                                    std::vector<std::uint8_t>& outPx)
        {
            render::CharacterRenderInput hero{};
            hero.raceCode = 0;
            hero.distSq = 100.0f;
            hero.stealthAlpha = stealthAlpha;
            hero.hitFlash = hitFlash;
            hero.auraKind = auraKind;
            chars.PrepareFrame(jobs, std::span<const render::CharacterRenderInput>(&hero, 1), elapsed);
            device.BeginFrame(bg);
            SYN_REQUIRE(target.Begin(bg));
            chars.Draw(vp, eye);
            SYN_CHECK_EQ(chars.Stats().instancedDrawCalls, 1u);
            target.ResolveToBackBuffer();
            std::uint32_t w = 0;
            std::uint32_t h = 0;
            auto px = device.CaptureBackBufferRgba(w, h);
            SYN_REQUIRE(px.Ok());
            SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
            outPx = std::move(px).TakeValue();
        };

        std::vector<std::uint8_t> pxOpaque;
        std::vector<std::uint8_t> pxStealth;
        std::vector<std::uint8_t> pxFlash;
        std::vector<std::uint8_t> pxHeroAura;
        std::vector<std::uint8_t> pxBossAura;
        renderHero(1.0f, 0.0f, 0u, 0.25f, pxOpaque);
        renderHero(0.32f, 0.0f, 0u, 0.25f, pxStealth);
        renderHero(1.0f, 1.0f, 0u, 0.25f, pxFlash);
        renderHero(1.0f, 0.0f, 1u, 0.25f, pxHeroAura);
        renderHero(1.0f, 0.0f, 2u, 0.25f, pxBossAura);

        const auto differs = [](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b)
        {
            for (std::size_t i = 0; i < a.size() && i < b.size(); ++i)
            {
                if (a[i] != b[i]) return true;
            }
            return false;
        };
        SYN_CHECK(differs(pxOpaque, pxStealth));
        SYN_CHECK(differs(pxOpaque, pxFlash));
        SYN_CHECK(differs(pxOpaque, pxHeroAura));
        SYN_CHECK(differs(pxHeroAura, pxBossAura));

        // Animated water shimmer & scroll on horizontal water quad
        const std::vector<std::uint8_t> waterR3e = makeWaterQuadR3e();
        auto regRes = waterScene.RegisterEffectEntityBytes(waterR3e);
        SYN_REQUIRE(regRes.Ok());
        const render::EffectEntityInstance waterInst{regRes.Value(), {0.0f, 0.0f, 0.0f}, 0.0f, 1.0f};
        waterScene.SetActiveEffectEntities(std::span<const render::EffectEntityInstance>(&waterInst, 1));

        const float darkBg[4] = {0.02f, 0.03f, 0.05f, 1.0f};
        waterScene.SetElapsedSeconds(0.0f);
        device.BeginFrame(darkBg);
        SYN_REQUIRE(target.Begin(darkBg));
        waterScene.DrawWithViewProjection(target, vp, eye);
        target.ResolveToBackBuffer();
        std::uint32_t ww = 0;
        std::uint32_t wh = 0;
        auto pxWater0 = device.CaptureBackBufferRgba(ww, wh);
        SYN_REQUIRE(pxWater0.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        SYN_CHECK_EQ(waterScene.Stats().effectR3eDraws, 1u);

        waterScene.SetElapsedSeconds(1.25f);
        device.BeginFrame(darkBg);
        SYN_REQUIRE(target.Begin(darkBg));
        waterScene.DrawWithViewProjection(target, vp, eye);
        target.ResolveToBackBuffer();
        auto pxWater1 = device.CaptureBackBufferRgba(ww, wh);
        SYN_REQUIRE(pxWater1.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        SYN_CHECK(differs(pxWater0.Value(), pxWater1.Value()));

        if (ctx.AssetRoot().has_value() &&
            std::filesystem::exists(*ctx.AssetRoot() / "Map" / "lobby" / "lobby.bsp"))
        {
            render::AssetPreviewScene lobbyScene(device);
            SYN_REQUIRE(lobbyScene.Initialize().Ok());
            SYN_REQUIRE(lobbyScene.LoadMap(*ctx.AssetRoot(), "lobby").Ok());
            device.BeginFrame(darkBg);
            SYN_REQUIRE(target.Begin(darkBg));
            lobbyScene.Draw(target, 0.0, 0.0f);
            target.ResolveToBackBuffer();
            SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
        }

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave6WeatherStreaksPortalBeaconAndMapFiniteness)
{
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::BatchedVfxRenderer vfx;
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        std::vector<render::VfxQuadInstance> clearVfx;
        render::AppendWeatherParticles(clearVfx, {0.0f, 0.0f, 0.0f}, render::WeatherKind::Clear, 1.0f, 0.5f, 32u);
        SYN_CHECK(clearVfx.empty());

        std::vector<render::VfxQuadInstance> weatherAndBeacon;
        render::AppendWeatherParticles(weatherAndBeacon, {0.0f, 0.0f, 0.0f}, render::WeatherKind::Rain, 0.85f, 0.25f,
                                       64u);
        SYN_CHECK(weatherAndBeacon.size() > 30u);
        render::AppendWeatherParticles(weatherAndBeacon, {0.0f, 0.0f, 0.0f}, render::WeatherKind::Snow, 0.50f, 0.50f,
                                       32u);
        const std::size_t beforeBeacon = weatherAndBeacon.size();
        render::AppendPortalBeaconBeam(weatherAndBeacon, {0.0f, 0.0f, 0.0f}, 36.0f, 3.0f, 0.25f, 0.72f, 1.0f, 0.40f);
        SYN_CHECK(weatherAndBeacon.size() >= beforeBeacon + 3u);

        const core::Vec3 eye{0.0f, 16.0f, -38.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 12.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        const float darkBg[4] = {0.0f, 0.0f, 0.0f, 1.0f};

        device.BeginFrame(darkBg);
        SYN_REQUIRE(target.Begin(darkBg));
        auto vfxRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, weatherAndBeacon);
        SYN_REQUIRE(vfxRes.Ok());
        SYN_CHECK_EQ(vfxRes.Value().drawCalls, 1u);
        SYN_CHECK_EQ(vfxRes.Value().instancesDrawn, static_cast<std::uint32_t>(weatherAndBeacon.size()));
        target.ResolveToBackBuffer();
        std::uint32_t w = 0;
        std::uint32_t h = 0;
        auto pxVfx = device.CaptureBackBufferRgba(w, h);
        SYN_REQUIRE(pxVfx.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool anyLit = false;
        for (std::size_t i = 0; i + 3 < pxVfx.Value().size(); i += 4)
        {
            if (pxVfx.Value()[i] > 10u || pxVfx.Value()[i + 1] > 10u || pxVfx.Value()[i + 2] > 10u)
            {
                anyLit = true;
                break;
            }
        }
        SYN_CHECK(anyLit);

        if (ctx.AssetRoot().has_value())
        {
            const std::filesystem::path clientRoot = *ctx.AssetRoot();
            render::AssetPreviewScene mapScene(device);
            SYN_REQUIRE(mapScene.Initialize().Ok());
            for (const std::string_view mapName : {"neutralA", "neutralC", "Elan", "Platform01"})
            {
                if (!std::filesystem::exists(clientRoot / "Map" / mapName / (std::string(mapName) + ".bsp")))
                {
                    continue;
                }
                SYN_REQUIRE(mapScene.LoadMap(clientRoot, mapName).Ok());
                device.BeginFrame(darkBg);
                SYN_REQUIRE(target.Begin(darkBg));
                mapScene.Draw(target, 0.3, 0.0f);
                target.ResolveToBackBuffer();
                SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);
                const render::PreviewSceneStats st = mapScene.Stats();
                SYN_CHECK(st.hasMap);
                SYN_CHECK(std::isfinite(st.fogStart) && std::isfinite(st.fogEnd));
                SYN_CHECK(st.visibleDrawBatches > 0u);
            }
        }

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave7TalicGlowMauThrusterFadeAnd3dPreview)
{
    // 1. Muzzle offset parity (sub_4533C0)
    const core::Vec3 muzzleDefault = render::ComputeForwardMuzzlePoint({10.0f, 2.0f, 20.0f}, 90.0f, 6.0f, 10.0f);
    SYN_CHECK(std::abs(muzzleDefault.x - 16.0f) < 1.0e-3f);
    SYN_CHECK(std::abs(muzzleDefault.y - 12.0f) < 1.0e-3f);
    SYN_CHECK(std::abs(muzzleDefault.z - 20.0f) < 1.0e-3f);
    const core::Vec3 targetPos{10.0f, 2.0f, 50.0f};
    const core::Vec3 muzzleAimed =
        render::ComputeForwardMuzzlePoint({10.0f, 2.0f, 20.0f}, 90.0f, 5.0f, 14.0f, &targetPos);
    SYN_CHECK(std::abs(muzzleAimed.x - 10.0f) < 1.0e-3f);
    SYN_CHECK(std::abs(muzzleAimed.y - 16.0f) < 1.0e-3f);
    SYN_CHECK(std::abs(muzzleAimed.z - 25.0f) < 1.0e-3f);

    // 2. ScreenFadePass ARGB packing parity (sub_89CF40)
    SYN_CHECK_EQ(render::ScreenFadePass::PackFadeArgb(0x11223344u, 0.5f), 0x7F223344u);
    SYN_CHECK_EQ(render::ScreenFadePass::PackFadeArgb(0x00FFAA22u, 1.0f), 0xFFFFAA22u);

    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::BatchedVfxRenderer vfx;
        render::ScreenFadePass fadePass(device);
        render::Offscreen3dPreviewViewport preview3d(device);
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());
        SYN_REQUIRE(fadePass.Initialize().Ok());
        SYN_REQUIRE(preview3d.Initialize(render::PreviewViewportConfig{128u, 128u, 45.0f, 12.0f, 0.0f, true, 0x80402000u})
                        .Ok());

        // 3. Weapon talic glow (sub_454800) + MAU chassis & twin thrusters (sub_457F10)
        std::vector<render::VfxQuadInstance> vfxInstances;
        render::AppendWeaponTalicGlow(vfxInstances, {0.0f, 4.0f, 0.0f}, {0.0f, 9.0f, 0.0f}, 0u, 1u, 0.2f);
        SYN_CHECK(vfxInstances.empty());
        render::AppendWeaponTalicGlow(vfxInstances, {-4.0f, 4.0f, 0.0f}, {-4.0f, 11.0f, 0.0f}, 4u, 2u, 0.35f);
        SYN_CHECK(vfxInstances.size() >= 4u);

        const std::size_t beforeIdleMau = vfxInstances.size();
        render::AppendMauChassisAndThrusterVfx(vfxInstances, {5.0f, 0.0f, 0.0f}, 0.0f, 7u, 3u, false, 0.4f, 8.0f);
        SYN_CHECK_EQ(vfxInstances.size(), beforeIdleMau + 1u); // Stationary MAU emits chassis core only

        const std::size_t beforeMovingMau = vfxInstances.size();
        render::AppendMauChassisAndThrusterVfx(vfxInstances, {5.0f, 0.0f, 2.0f}, 15.0f, 8u, 4u, true, 0.55f, 8.0f);
        SYN_CHECK_EQ(vfxInstances.size(), beforeMovingMau + 3u); // Moving MAU adds twin rear thrusters

        std::vector<render::DynamicPointLight> extractedLights;
        render::ExtractDynamicLightsFromVfx(vfxInstances, {}, extractedLights);
        SYN_CHECK(!extractedLights.empty());

        const core::Vec3 eye{0.0f, 12.0f, -28.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {0.0f, 5.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        const float darkBg[4] = {0.02f, 0.02f, 0.03f, 1.0f};

        device.BeginFrame(darkBg);
        SYN_REQUIRE(target.Begin(darkBg));
        auto vfxRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, vfxInstances);
        SYN_REQUIRE(vfxRes.Ok());
        SYN_CHECK_EQ(vfxRes.Value().drawCalls, 1u);
        SYN_CHECK_EQ(vfxRes.Value().instancesDrawn, static_cast<std::uint32_t>(vfxInstances.size()));
        target.ResolveToBackBuffer();

        std::uint32_t w = 0;
        std::uint32_t h = 0;
        auto preFade = device.CaptureBackBufferRgba(w, h);
        SYN_REQUIRE(preFade.Ok());

        // 4. Fullscreen alpha screen fade pass (sub_89CF40)
        SYN_CHECK(fadePass.DrawFadeScreen(render::ScreenFadeParams{0x00FFB040u, 0.0f, nullptr}));
        SYN_CHECK(fadePass.DrawFadeScreen(render::ScreenFadeParams{0x00FFB040u, 0.65f, nullptr}));
        auto postFade = device.CaptureBackBufferRgba(w, h);
        SYN_REQUIRE(postFade.Ok());
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        bool fadeChangedPixels = false;
        for (std::size_t i = 0; i + 3 < postFade.Value().size(); i += 4)
        {
            if (preFade.Value()[i] != postFade.Value()[i] || preFade.Value()[i + 1] != postFade.Value()[i + 1])
            {
                fadeChangedPixels = true;
                break;
            }
        }
        SYN_CHECK(fadeChangedPixels);

        // 5. Offscreen 3D Preview Viewport (CGUIPrev3DRenderWindow sub_6DD9A0 / sub_6DDD50)
        preview3d.SetSubject(render::PreviewSubjectKind::MauUnit, 1001u, 0.85f, 0.88f, 0.95f);
        preview3d.SetRotationYaw(15.0f);
        SYN_CHECK(preview3d.ShaderResourceView() != nullptr);
        SYN_REQUIRE(preview3d.RenderDefaultPreviewFrame(0.0f));
        std::uint32_t pw = 0;
        std::uint32_t ph = 0;
        auto prev0 = preview3d.CaptureRgba(pw, ph);
        SYN_REQUIRE(prev0.Ok());
        SYN_CHECK_EQ(pw, 128u);
        SYN_CHECK_EQ(ph, 128u);

        bool previewHas3dSubject = false;
        for (std::size_t i = 0; i + 3 < prev0.Value().size(); i += 4)
        {
            if (prev0.Value()[i] > 80u || prev0.Value()[i + 1] > 80u || prev0.Value()[i + 2] > 80u)
            {
                previewHas3dSubject = true;
                break;
            }
        }
        SYN_CHECK(previewHas3dSubject);

        // Mouse drag down + move updates yawDegrees identically to sub_6DD9A0
        SYN_CHECK(preview3d.HandleMouseDrag(1u, 100, 100, 50, 50, 128, 128));
        SYN_CHECK(preview3d.HandleMouseDrag(2u, 52, 100, 50, 50, 128, 128));
        SYN_CHECK(std::abs(preview3d.RotationYaw() - 63.0f) < 1.0e-3f);
        preview3d.HandleMouseDrag(3u, 52, 100, 50, 50, 128, 128);

        SYN_REQUIRE(preview3d.RenderDefaultPreviewFrame(0.25f));
        auto prev1 = preview3d.CaptureRgba(pw, ph);
        SYN_REQUIRE(prev1.Ok());
        bool dragChangedPreview = false;
        for (std::size_t i = 0; i + 3 < prev1.Value().size(); i += 4)
        {
            if (prev0.Value()[i] != prev1.Value()[i] || prev0.Value()[i + 1] != prev1.Value()[i + 1] ||
                prev0.Value()[i + 2] != prev1.Value()[i + 2])
            {
                dragChangedPreview = true;
                break;
            }
        }
        SYN_CHECK(dragChangedPreview);

        SYN_REQUIRE(preview3d.Resize(160u, 160u).Ok());
        preview3d.SetSubject(render::PreviewSubjectKind::EquipmentItem, 2002u, 0.96f, 0.80f, 0.42f);
        SYN_REQUIRE(preview3d.RenderDefaultPreviewFrame(0.5f));

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave8SkyAtmosphereAniDoorsWorldStreamingEntityMultiPassParticleAndSho)
{
    // 1. Encrypted .sho shader XOR decrypt & section splitter (sub_922AA0)
    const std::string plainSho =
        "[vertex shader]\nfloat4 vs_main() : SV_Position { return 0; }\n"
        "[pixel shader]\nfloat4 ps_main() : SV_Target { return 1; }\n"
        "//fx shader//\ntechnique T0 {}";
    const std::vector<std::uint8_t> encrypted =
        render::DecryptShoBytes(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(plainSho.data()), plainSho.size()));
    const std::vector<std::uint8_t> decrypted = render::DecryptShoBytes(encrypted);
    const std::string decryptedText(reinterpret_cast<const char*>(decrypted.data()), decrypted.size());
    SYN_CHECK_EQ(decryptedText, plainSho);
    const render::ShoShaderSplitResult split = render::SplitShoShaderText(decryptedText, true);
    SYN_CHECK(split.decryptedFromSho);
    SYN_CHECK(split.vertexShader.find("vs_main") != std::string::npos);
    SYN_CHECK(split.pixelShader.find("ps_main") != std::string::npos);
    SYN_CHECK(split.fxShader.find("technique T0") != std::string::npos);
    SYN_CHECK_EQ(split.vertexStartLine, 1u);
    SYN_CHECK_EQ(split.pixelStartLine, 3u);

    // 2. CR3Sky Rayleigh/Mie single scattering + 17x17 hemisphere ambient (sub_89AC00 / sub_8B3270 / sub_8B3620)
    const render::SkyAtmosphereParams noonParams{true, 12.0f, 1.0f, 1.0f, 0.72f, 1.65f};
    const render::SkyAtmosphereParams duskParams{true, 18.25f, 1.2f, 1.5f, 0.76f, 1.55f};
    const render::SkyHemisphereResult noonSky = render::ComputeSkyHemisphereAndAmbient(noonParams);
    const render::SkyHemisphereResult duskSky = render::ComputeSkyHemisphereAndAmbient(duskParams);
    SYN_CHECK(noonSky.hemisphereLutArgb[144u] != duskSky.hemisphereLutArgb[144u]);
    SYN_CHECK(noonSky.hemisphereAmbient.z > duskSky.hemisphereAmbient.z);
    SYN_CHECK(std::abs(noonSky.sunDirection.y) > std::abs(duskSky.sunDirection.y));

    // 3. CAniObject 0x2000 event-triggered door/gate/bridge state machine (sub_8E22C0 / sub_8E2370 / sub_8E2470)
    std::vector<render::AniObjectEventState> aniObjs{
        render::AniObjectEventState{1u, 42, 0x2000u, 30, 0.0f, false},
        render::AniObjectEventState{2u, 99, 0x2000u, 30, 0.0f, false},
    };
    SYN_CHECK(render::TriggerAniObjectEvent(aniObjs, 42, 1u, false));
    SYN_CHECK_EQ(aniObjs[0].flags & 0x000Fu, 2u);
    SYN_CHECK_EQ(aniObjs[1].flags & 0x000Fu, 0u);
    render::StepAniObjectEvents(aniObjs, 0.5f);
    SYN_CHECK(std::abs(aniObjs[0].currentFrame - 15.0f) < 1.0e-3f);
    render::StepAniObjectEvents(aniObjs, 1.0f);
    SYN_CHECK_EQ(aniObjs[0].flags & 0x000Fu, 5u); // Opened and frozen at endFrame
    SYN_CHECK(std::abs(aniObjs[0].currentFrame - 29.999f) < 1.0e-2f);
    SYN_CHECK(render::TriggerAniObjectEvent(aniObjs, -1, 3u, true)); // Close all 0x2000 objects (sub_8E2370)
    render::StepAniObjectEvents(aniObjs, 2.0f);
    SYN_CHECK_EQ(aniObjs[0].flags & 0x000Fu, 0u);
    SYN_CHECK(std::abs(aniObjs[0].currentFrame) < 1.0e-4f);

    // 4. 3x3x3 seamless .wld block neighbor streaming (sub_8D5730 / sub_8D4390)
    render::WorldBlockStreamer streamer;
    streamer.Configure(6, 3, 6, 100.0f, 100.0f, 100.0f);
    SYN_CHECK_EQ(streamer.ActiveWindow().size(), 27u);
    SYN_CHECK(streamer.ContainsBlock(0, 0, 0));
    SYN_CHECK_EQ(streamer.ActiveWindow()[0].blockLabel, std::string("0 0 0"));
    SYN_CHECK_EQ(streamer.ActiveWindow()[26].blockLabel, std::string("2 2 2"));
    const render::BlockStreamTransition tCross = streamer.UpdateForWorldPosition({250.0f, 120.0f, 120.0f});
    SYN_CHECK(tCross.shifted);
    SYN_CHECK_EQ(tCross.newlyEntered.size(), 9u);
    SYN_CHECK_EQ(tCross.exited.size(), 9u);
    SYN_CHECK(streamer.ContainsBlock(3, 1, 1));

    // 5. CEntity multi-pass alpha radial fade & bone attach (sub_8CE170)
    const core::Mat4 boneMat{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 12.0f, 4.0f,
                             -5.0f, 1.0f}};
    const core::Mat4 localIdentity{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
                                  0.0f, 1.0f}};
    const core::Mat4 attached =
        render::ComposeEntityBoneWorld(localIdentity, &boneMat, render::kEntityFlagBoneAttach);
    SYN_CHECK(std::abs(attached.m[12] - 12.0f) < 1.0e-3f);
    const std::uint32_t edgeTint = render::ComputeEntityMultiPassTint(
        render::kEntityFlagRadialFade, 0xFF88CCFFu, {0.0f, 0.0f, 0.0f}, {9.0f, 0.0f, 0.0f}, {-10.0f, -10.0f, -10.0f},
        {10.0f, 10.0f, 10.0f});
    SYN_CHECK(((edgeTint >> 24u) & 0xFFu) < 160u);

    // 6. CParticle runtime physics/jitter/bone-attached emitter + D3D11 --d3d-debug render (sub_8F6890 / sub_8F5070)
    render::BoneParticleAttachmentSlot boneSlot{};
    boneSlot.emitterEnabled[0] = true;
    render::ParticleEmitterDesc emDesc{};
    emDesc.maxParticles = 24u;
    emDesc.emitIntervalSec = 0.02f;
    boneSlot.emitters[0].Reset(emDesc);
    std::vector<render::VfxQuadInstance> emittedVfx;
    for (int step = 0; step < 6; ++step)
    {
        (void)render::StepBoneAttachedParticles(boneSlot, 0.04f, {0.0f, 0.0f, 0.0f}, 30.0f, boneMat, emittedVfx);
    }
    SYN_CHECK(boneSlot.emitters[0].ActiveCount() > 0u);
    SYN_CHECK(!emittedVfx.empty());

    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::BatchedVfxRenderer vfx;
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        const core::Vec3 eye{12.0f, 12.0f, -24.0f};
        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(eye, {12.0f, 5.0f, -5.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        const float darkBg[4] = {0.02f, 0.02f, 0.03f, 1.0f};
        device.BeginFrame(darkBg);
        SYN_REQUIRE(target.Begin(darkBg));
        auto drawRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, emittedVfx);
        SYN_REQUIRE(drawRes.Ok());
        SYN_CHECK_EQ(drawRes.Value().drawCalls, 1u);
        target.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave9SwordTraceEdgeNormalGroundDropTalicPartsAndMagicRuntime)
{
    std::vector<render::VfxQuadInstance> wave9Vfx;
    std::vector<render::DynamicPointLight> wave9Lights;

    // 1. CSwordTrace dynamic ribbon trail time-step & vertex emission (sub_8C6270 / sub_8C5E50)
    render::DynamicSwordTraceState traceState{};
    traceState.maxPoints = 16u;
    const core::Vec3 camPos{0.0f, 12.0f, -24.0f};
    for (int step = 0; step < 5; ++step)
    {
        const float angle = static_cast<float>(step) * 0.45f;
        const core::Vec3 tip{std::sin(angle) * 6.0f, 4.0f + static_cast<float>(step) * 0.3f, std::cos(angle) * 6.0f};
        (void)render::StepAndBuildSwordTraceRibbon(traceState, 0.016f, tip, 1.2f, camPos, 0.3f, 0.75f, 1.0f, 0.9f,
                                                   wave9Vfx);
    }
    SYN_CHECK(traceState.activeCount >= 2u);
    SYN_CHECK(traceState.outStripVertices.size() >= 4u);
    SYN_CHECK(!wave9Vfx.empty());

    // 2. MakeEdgeNormal face edge-plane precomputation (sub_8DF2E0)
    const std::array<core::Vec3, 3> triVerts{core::Vec3{0.0f, 0.0f, 0.0f}, core::Vec3{4.0f, 0.0f, 0.0f},
                                             core::Vec3{0.0f, 0.0f, 4.0f}};
    const std::array<render::EdgeNormalPolygon, 1> triFaces{render::EdgeNormalPolygon{{0u, 1u, 2u}}};
    std::vector<render::EdgePlaneNormal> edgePlanes;
    render::ComputeFaceEdgeNormals(triVerts, triFaces, edgePlanes);
    SYN_CHECK_EQ(edgePlanes.size(), 3u);
    for (const render::EdgePlaneNormal& ep : edgePlanes)
    {
        const float nLen = std::sqrt(ep.nx * ep.nx + ep.ny * ep.ny + ep.nz * ep.nz);
        SYN_CHECK(std::abs(nLen - 1.0f) < 1.0e-3f);
    }

    // 3. CGroundItem 3D drop bobbing & loot highlight (sub_46E730)
    float bobPhase = 0.0f;
    const std::array<render::GroundDropVisualInput, 2> drops{
        render::GroundDropVisualInput{1u, 1u, {-5.0f, 0.0f, 2.0f}, 2.0f, 0.0f, 0u, true},
        render::GroundDropVisualInput{3u, 3u, {5.0f, 0.0f, 2.0f}, 2.5f, 45.0f, 1u, false},
    };
    std::vector<render::GroundDropVisualOutput> dropOut;
    render::StepGroundDropVisuals(drops, 0.25f, bobPhase, dropOut, wave9Vfx);
    SYN_CHECK_EQ(dropOut.size(), 2u);
    SYN_CHECK(bobPhase > 0.0f);
    SYN_CHECK_EQ(dropOut[0].lootRingArgb, 0xFFFFC73Du);

    // 4. Equipped-part multi-layer talic/effect shader animator (sub_7532B0)
    float partPhase30 = 0.0f;
    const std::array<render::EquippedPartShaderSlot, 1> partSlots{
        render::EquippedPartShaderSlot{0u, {101u, 102u, 0u}, 10u, {1.5f, 5.0f, 0.0f}, 1.2f, 0.9f, 0xFF66CCFFu, true},
    };
    render::StepEquippedPartShaderEffects(partSlots, 0.1f, {0.0f, 0.0f, 0.0f}, 30.0f, partPhase30, wave9Vfx,
                                          wave9Lights);
    SYN_CHECK(!wave9Lights.empty());

    // 5. Magic/skill/projectile runtime dispatchers (sub_77A640..sub_7731E0)
    const render::MagicCodeResolution resLow =
        render::MagicEffectRuntimeManager::ResolveMagicEffectCodeAndSound(render::MagicEffectKind::Skill, 22u, 3u, 20u,
                                                                          0u, 0u);
    const render::MagicCodeResolution resHigh =
        render::MagicEffectRuntimeManager::ResolveMagicEffectCodeAndSound(render::MagicEffectKind::Skill, 22u, 6u, 55u,
                                                                          4u, 1u);
    SYN_CHECK_EQ(resLow.resolvedSoundId, 261100u);
    SYN_CHECK_EQ(resHigh.resolvedSoundId, 261123u);

    render::MagicEffectRuntimeManager magicMgr;
    render::MagicSpawnRequest req{};
    req.kind = render::MagicEffectKind::Force;
    req.delivery = render::MagicDeliveryMode::ProjectileTrack;
    req.rawCode = 0x50F10002u;
    req.casterPos = {-8.0f, 0.0f, 0.0f};
    req.targetPos = {8.0f, 0.0f, 0.0f};
    req.projectileSpeed = 40.0f;
    req.durationSec = 1.5f;
    const std::uint32_t snd = magicMgr.DispatchSkillOrForceEffect(req);
    SYN_CHECK(snd > 0u);
    SYN_CHECK_EQ(magicMgr.ActiveProjectileCount(), 1u);
    SYN_CHECK_EQ(magicMgr.ActiveMagicMeshCount(), 1u);

    magicMgr.StepAll(0.15f, wave9Vfx, wave9Lights);
    magicMgr.StepGlobalEnvAndLighting(0.1f, true, true, true);
    SYN_CHECK(magicMgr.GlobalEnv().flashIntensity > 0.0f);
    SYN_CHECK(magicMgr.GlobalEnv().currentFovDeg < 60.0f);

    // 6. Verify single-draw-call D3D11 --d3d-debug rendering of all Wave 9 emitted VFX
    auto fixture = MakeFixture(256, 256);
    if (!fixture->skipReason.empty())
    {
        SYN_SKIP(fixture->skipReason);
    }
    SYN_REQUIRE(fixture->failure.empty());
    render::RenderDevice& device = *fixture->device;

    {
        render::SceneTarget target(device, 1.0);
        render::BatchedVfxRenderer vfx;
        SYN_REQUIRE(target.Initialize().Ok());
        SYN_REQUIRE(vfx.Initialize(device).Ok());

        const core::Mat4 vp = core::Multiply(
            core::LookAtLH(camPos, {0.0f, 5.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
            core::PerspectiveFovLH(1.0471976f, 1.0f, 1.0f, 500.0f));
        const float darkBg[4] = {0.02f, 0.02f, 0.03f, 1.0f};
        device.BeginFrame(darkBg);
        SYN_REQUIRE(target.Begin(darkBg));
        auto drawRes = vfx.Draw(device, vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, wave9Vfx);
        SYN_REQUIRE(drawRes.Ok());
        SYN_CHECK_EQ(drawRes.Value().drawCalls, 1u);
        target.ResolveToBackBuffer();
        SYN_REQUIRE(device.Present(false) != render::RenderDevice::PresentResult::DeviceLost);

        const render::DebugMessageCounts counts = device.DrainDebugMessages();
        SYN_CHECK_EQ(counts.corruption + counts.error + counts.warning, 0u);
    }
}

SYN_TEST(RenderParity, Wave10MultiMuzzleArcSubdivisionProfilerAndEquipVisual)
{
    // 1. Multi-muzzle / dual-barrel siege volley (sub_77ECE0 .c:572970 & sub_77F0E0 case 33)
    render::MagicEffectRuntimeManager magicMgr;
    render::SiegeMultiMuzzleRequest siegeReq{};
    siegeReq.effectCode = 0x50FA0011u;
    siegeReq.actorLevel = 55u;
    siegeReq.attackMode = 33u;
    siegeReq.casterPos = {0.0f, 0.0f, 0.0f};
    siegeReq.targetPos = {0.0f, 0.0f, 40.0f};
    siegeReq.durationSec = 1.2f;

    std::array<render::SiegeMultiMuzzleResult, 2> volleyOut{};
    const std::uint32_t dispatchedVolleys = render::DispatchDualMuzzleVolley(magicMgr, siegeReq, &volleyOut);
    SYN_CHECK_EQ(dispatchedVolleys, 2u);
    SYN_CHECK(volleyOut[0].dispatched);
    SYN_CHECK(volleyOut[0].highTierMasked);
    SYN_CHECK(volleyOut[0].secondaryFollowupEmitted);
    SYN_CHECK_EQ(volleyOut[0].impactBurstEffectId, 1345527088u);
    SYN_CHECK_EQ(magicMgr.ActiveProjectileCount(), 2u);
    SYN_CHECK_EQ(magicMgr.ActiveMagicMeshCount(), 6u);

    std::vector<render::VfxQuadInstance> wave10Vfx;
    std::vector<render::DynamicPointLight> wave10Lights;
    magicMgr.StepAll(0.10f, wave10Vfx, wave10Lights);
    SYN_CHECK(!wave10Vfx.empty());
    SYN_CHECK(!wave10Lights.empty());

    // 2. Effect arc subdivision & binormal tangent rotation (sub_785F60 .c:576059)
    const std::array<render::EffectArcSegmentSpec, 2> arcSpecs{
        render::EffectArcSegmentSpec{0.0f, 0.5f, 60.0f},
        render::EffectArcSegmentSpec{0.5f, 1.0f, 40.0f},
    };
    const render::EffectArcSubdivisionResult arcRes = render::EvaluateEffectArcSubdivision(
        {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 100.0f}, {0.0f, 0.0f, 25.0f}, arcSpecs);
    SYN_CHECK(arcRes.valid);
    SYN_CHECK(arcRes.apexPoint.y > 0.0f);
    SYN_CHECK(std::abs(arcRes.chordProgress - 0.25f) < 0.01f);
    SYN_CHECK(std::abs(arcRes.subSegmentProgress - 0.5f) < 0.01f);

    // 3. VFX/Memory profiler overlay formatting (sub_7836C0 .c:575115)
    render::VfxProfilerSnapshot snap{};
    snap.telemetryLevel = 3;
    snap.overlayEnabled = true;
    snap.dmallocCount = 128;
    snap.dmallocSizeBytes = 2048000;
    snap.r3TexCount = 64;
    snap.texNumCount = 32;
    snap.activeMagicCodes = {0x50F10001u, 0x50F20002u};
    snap.activeEffectCodes = {0x50111410u};
    snap.fps = 120.0f;
    snap.renderStages = {{"WorldPass", 2.4f, 28.0f}};
    snap.characterSamples = {{0u, 150}};
    snap.totalCpuTicks = 1000;
    std::vector<render::ProfilerOverlayLine> overlayLines;
    const std::size_t lineCount = render::FormatVfxProfilerOverlay(snap, overlayLines);
    SYN_CHECK(lineCount >= 28u);
    SYN_CHECK(overlayLines.back().text.find("FPS") != std::string::npos);

    // 4. CEquipObject visual update & fade state machine (sub_46FFB0 .c:192297, sub_470280, sub_470400)
    render::EquipObjectVisualState equip{};
    equip.ownerType = 8;
    equip.slotPartId = 0x1234u;
    equip.talicTier = 5u;
    equip.availableClipMask = (1u << 0u) | (1u << 3u) | (1u << 4u);
    equip.ownerYawDeg = 90.0f;
    equip.facingOffsetDeg = 45.0f;
    SYN_CHECK(render::UpdateEquipObjectVisual(equip, 4));
    SYN_CHECK(!equip.hasRenderFlag256);
    SYN_CHECK(equip.pendingTurnReverseFlag);
    SYN_CHECK(render::UpdateEquipObjectVisual(equip, 3));
    SYN_CHECK(equip.hasRenderFlag256);
    SYN_CHECK(!equip.pendingTurnReverseFlag);
    SYN_CHECK(std::abs(equip.ownerYawDeg - 135.0f) < 0.01f);

    render::BeginEquipVisualFade(equip, render::EquipVisualFadeMode::FadeOut, 2u);
    render::StepEquipVisualFade(equip);
    SYN_CHECK(equip.hasFadeFlag4);
    SYN_CHECK(std::abs(equip.alpha - 0.5f) < 0.01f);
    render::StepEquipVisualFade(equip);
    SYN_CHECK(!equip.hasFadeFlag4);
    SYN_CHECK_EQ(static_cast<int>(equip.fadeMode), static_cast<int>(render::EquipVisualFadeMode::Hidden));
    SYN_CHECK(std::abs(equip.alpha) < 0.001f);
}
