#include "TestHarness.h"

#include "app/CommandLine.h"
#include "app/RuntimeHardening.h"
#include "app/Window.h"
#include "core/File.h"
#include "render/RenderDevice.h"

#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

using synaptix::app::CrashHandler;
using synaptix::app::InputEvent;
using synaptix::app::InputEventKind;
using synaptix::app::NormalizeAdapterName;
using synaptix::app::ParseCommandLine;
using synaptix::app::ProcessMemoryStats;
using synaptix::app::SingleInstanceGuard;
using synaptix::app::Window;
using synaptix::app::WindowDesc;

SYN_TEST(ProductionHardening, SingleInstanceGuardBlocksDuplicateAndReleases)
{
    const wchar_t* kMutex = L"Local\\SynaptixClient_UnitTest_SingleInstance_GM10";
    SingleInstanceGuard first;
    SingleInstanceGuard second;
    SYN_REQUIRE(first.TryAcquire(kMutex));
    SYN_CHECK(first.IsAcquired());
    SYN_CHECK(!second.TryAcquire(kMutex));
    SYN_CHECK(!second.IsAcquired());
    first.Release();
    SYN_CHECK(!first.IsAcquired());
    SYN_CHECK(second.TryAcquire(kMutex));
    SYN_CHECK(second.IsAcquired());
}

SYN_TEST(ProductionHardening, CrashHandlerWritesValidMdmpAndMemoryStats)
{
    const std::filesystem::path dumpDir = ctx.TempDir() / "crashdumps";
    const std::filesystem::path dumpPath = dumpDir / "self_test.dmp";
    CrashHandler::Install(dumpDir, "test-build");
    const auto written = CrashHandler::WriteSelfMiniDump(dumpPath);
    CrashHandler::Uninstall();

    SYN_REQUIRE(written);
    SYN_CHECK(written.Value() > 64);

    const auto bytes = synaptix::core::ReadFile(dumpPath);
    SYN_REQUIRE(bytes);
    SYN_REQUIRE(bytes.Value().size() >= 4);
    SYN_CHECK_EQ(bytes.Value()[0], static_cast<std::uint8_t>('M'));
    SYN_CHECK_EQ(bytes.Value()[1], static_cast<std::uint8_t>('D'));
    SYN_CHECK_EQ(bytes.Value()[2], static_cast<std::uint8_t>('M'));
    SYN_CHECK_EQ(bytes.Value()[3], static_cast<std::uint8_t>('P'));

    std::error_code ec;
    std::filesystem::remove(dumpPath, ec);

    const ProcessMemoryStats mem = synaptix::app::CaptureProcessMemoryStats();
    SYN_CHECK(mem.workingSetBytes > 0);
    SYN_CHECK(mem.handleCount > 0);
}

SYN_TEST(ProductionHardening, AdapterNormalizationAndDxgiEnumeration)
{
    SYN_CHECK_EQ(NormalizeAdapterName("AMD%Radeon(TM)%Graphics"), std::string("AMD Radeon(TM) Graphics"));
    SYN_CHECK_EQ(NormalizeAdapterName("NVIDIA GeForce RTX"), std::string("NVIDIA GeForce RTX"));

    const auto adapters = synaptix::render::RenderDevice::EnumerateAdapters();
    SYN_CHECK(!adapters.empty());
    bool foundNonEmptyName = false;
    for (const auto& ad : adapters)
    {
        if (!ad.description.empty())
        {
            foundNonEmptyName = true;
        }
    }
    SYN_CHECK(foundNonEmptyName);
}

SYN_TEST(ProductionHardening, LauncherStartCliAndWindowInputRouting)
{
    const auto parsed = ParseCommandLine(
        {L"start", L"--adapter", L"Radeon", L"--probe-stress", L"--minidump-dir", L"C:\\dumps"});
    SYN_REQUIRE(parsed);
    SYN_CHECK(parsed.Value().launcherMode);
    SYN_CHECK(parsed.Value().enforceSingleInstance);
    SYN_CHECK(parsed.Value().probeStress);
    SYN_CHECK_EQ(parsed.Value().preferredAdapter, std::string("Radeon"));
    SYN_REQUIRE(parsed.Value().minidumpDir.has_value());

    WindowDesc desc;
    desc.hidden = true;
    desc.clientWidth = 640;
    desc.clientHeight = 480;
    auto winRes = Window::Create(desc);
    SYN_REQUIRE(winRes);
    std::unique_ptr<Window> win = std::move(winRes).TakeValue();
    HWND hwnd = static_cast<HWND>(win->NativeHandle());
    SYN_REQUIRE(hwnd != nullptr);

    SendMessageW(hwnd, WM_ACTIVATEAPP, TRUE, 0);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(120, 240));
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(120, 240));
    SendMessageW(hwnd, WM_CHAR, L'A', 0);
    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(120, 240));

    std::vector<InputEvent> events;
    win->DrainInputEvents(events);
    SYN_REQUIRE(events.size() >= 5);
    SYN_CHECK_EQ(static_cast<int>(events[0].kind), static_cast<int>(InputEventKind::ActivateApp));
    SYN_CHECK(events[0].active);
    SYN_CHECK_EQ(win->CursorX(), 120);
    SYN_CHECK_EQ(win->CursorY(), 240);

    bool sawChar = false;
    bool sawWheel = false;
    for (const InputEvent& ev : events)
    {
        if (ev.kind == InputEventKind::CharUtf16 && ev.code == L'A')
        {
            sawChar = true;
        }
        if (ev.kind == InputEventKind::MouseWheel && ev.delta == WHEEL_DELTA)
        {
            sawWheel = true;
        }
    }
    SYN_CHECK(sawChar);
    SYN_CHECK(sawWheel);
}
