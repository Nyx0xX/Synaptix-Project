#include "TestHarness.h"

#include "app/CommandLine.h"

#include <string>
#include <vector>

using synaptix::app::AppOptions;
using synaptix::app::ParseCommandLine;

namespace
{
std::vector<std::wstring> Args(std::initializer_list<const wchar_t*> values)
{
    std::vector<std::wstring> result;
    for (const wchar_t* value : values)
    {
        result.emplace_back(value);
    }
    return result;
}
} // namespace

SYN_TEST(CommandLine, DefaultsWhenEmpty)
{
    const auto parsed = ParseCommandLine({});
    SYN_REQUIRE(parsed);
    const AppOptions& options = parsed.Value();
    SYN_CHECK(!options.showVersion);
    SYN_CHECK(!options.frames.has_value());
    SYN_CHECK(!options.d3dDebug);
    SYN_CHECK(!options.warp);
    SYN_CHECK_EQ(options.width, 1280u);
    SYN_CHECK_EQ(options.height, 720u);
    SYN_CHECK(!options.borderless);
    SYN_CHECK_EQ(options.renderScale, 1.0);
    SYN_CHECK(options.vsync);
    SYN_CHECK(!options.selfTest);
    SYN_CHECK(!options.hidden);
    SYN_CHECK(!options.reportPath.has_value());
    SYN_CHECK(!options.screenshotPath.has_value());
    SYN_CHECK(!options.logPath.has_value());
    SYN_CHECK(!options.configPath.has_value());
}

SYN_TEST(CommandLine, ParsesEveryOption)
{
    const auto parsed = ParseCommandLine(Args({L"--version", L"--frames", L"300", L"--d3d-debug", L"--warp", L"--width",
                                               L"1600", L"--height", L"900", L"--borderless", L"--render-scale",
                                               L"0.75", L"--vsync", L"0", L"--self-test", L"--hidden", L"--report",
                                               L"C:\\out dir\\report.json", L"--screenshot", L"shot.png", L"--log",
                                               L"run.log", L"--config", L"R3Engine.ini"}));
    SYN_REQUIRE(parsed);
    const AppOptions& options = parsed.Value();
    SYN_CHECK(options.showVersion);
    SYN_REQUIRE(options.frames.has_value());
    SYN_CHECK_EQ(*options.frames, 300u);
    SYN_CHECK(options.d3dDebug);
    SYN_CHECK(options.warp);
    SYN_CHECK_EQ(options.width, 1600u);
    SYN_CHECK_EQ(options.height, 900u);
    SYN_CHECK(options.borderless);
    SYN_CHECK_EQ(options.renderScale, 0.75);
    SYN_CHECK(!options.vsync);
    SYN_CHECK(options.selfTest);
    SYN_CHECK(options.hidden);
    SYN_REQUIRE(options.reportPath.has_value());
    SYN_CHECK(*options.reportPath == std::filesystem::path(L"C:\\out dir\\report.json"));
    SYN_CHECK(options.screenshotPath.value_or("") == std::filesystem::path(L"shot.png"));
    SYN_CHECK(options.logPath.value_or("") == std::filesystem::path(L"run.log"));
    SYN_CHECK(options.configPath.value_or("") == std::filesystem::path(L"R3Engine.ini"));
}

SYN_TEST(CommandLine, CrowdAndPacingOptions)
{
    const auto defaults = ParseCommandLine({});
    SYN_REQUIRE(defaults);
    SYN_CHECK_EQ(defaults.Value().proxyEntities, 0u);
    SYN_CHECK(!defaults.Value().fpsLimit.has_value());
    SYN_CHECK_EQ(defaults.Value().cameraDistance, 900.0);

    const auto parsed = ParseCommandLine(
        Args({L"--proxy-entities", L"2500", L"--fps-limit", L"144.5", L"--camera-distance", L"1200"}));
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().proxyEntities, 2500u);
    SYN_REQUIRE(parsed.Value().fpsLimit.has_value());
    SYN_CHECK_EQ(*parsed.Value().fpsLimit, 144.5);
    SYN_CHECK_EQ(parsed.Value().cameraDistance, 1200.0);

    const auto explicitZero = ParseCommandLine(Args({L"--fps-limit", L"0"}));
    SYN_REQUIRE(explicitZero);
    SYN_REQUIRE(explicitZero.Value().fpsLimit.has_value());
    SYN_CHECK_EQ(*explicitZero.Value().fpsLimit, 0.0);

    SYN_CHECK(!ParseCommandLine(Args({L"--proxy-entities", L"-1"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--proxy-entities", L"many"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--proxy-entities", L"99999999"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--fps-limit", L"-5"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--fps-limit", L"fast"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--camera-distance", L"0"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--camera-distance", L"far"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--proxy-entities"})));
}

SYN_TEST(CommandLine, VsyncOne)
{
    const auto parsed = ParseCommandLine(Args({L"--vsync", L"1"}));
    SYN_REQUIRE(parsed);
    SYN_CHECK(parsed.Value().vsync);
}

SYN_TEST(CommandLine, UnknownOptionIsReported)
{
    const auto parsed = ParseCommandLine(Args({L"--frames", L"5", L"--bogus"}));
    SYN_REQUIRE(!parsed);
    SYN_CHECK(parsed.GetError().message.find("--bogus") != std::string::npos);
    const auto positional = ParseCommandLine(Args({L"stray"}));
    SYN_CHECK(!positional);
}

SYN_TEST(CommandLine, MalformedNumbersAreReported)
{
    for (const wchar_t* bad : {L"abc", L"-1", L"0", L"", L"12x", L"99999999999999"})
    {
        const auto parsed = ParseCommandLine(Args({L"--frames", bad}));
        SYN_CHECK(!parsed);
    }
    SYN_CHECK(!ParseCommandLine(Args({L"--width", L"0"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--width", L"20000"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--height", L"x"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--render-scale", L"fast"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--render-scale", L"0"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--render-scale", L"-0.5"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--vsync", L"2"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--vsync", L"yes"})));
    const auto parsed = ParseCommandLine(Args({L"--width", L"wide"}));
    SYN_REQUIRE(!parsed);
    SYN_CHECK(parsed.GetError().message.find("--width") != std::string::npos);
    SYN_CHECK(parsed.GetError().message.find("wide") != std::string::npos);
}

SYN_TEST(CommandLine, MissingValueIsReported)
{
    for (const wchar_t* option :
         {L"--frames", L"--width", L"--height", L"--render-scale", L"--vsync", L"--report", L"--screenshot", L"--log",
          L"--config", L"--assets", L"--preview-map", L"--preview-char"})
    {
        const auto parsed = ParseCommandLine(Args({option}));
        SYN_CHECK(!parsed);
    }
    const auto preview = ParseCommandLine(
        Args({L"--assets", L"D:\\Client", L"--preview-map", L"lobby", L"--preview-char", L"BelMale"}));
    SYN_REQUIRE(preview);
    SYN_CHECK(preview.Value().assetsPath == std::filesystem::path(L"D:\\Client"));
    SYN_CHECK_EQ(preview.Value().previewMap.value_or(""), std::string("lobby"));
    SYN_CHECK_EQ(preview.Value().previewChar.value_or(""), std::string("BelMale"));
    SYN_CHECK(!preview.Value().customCameraDistance);
}

SYN_TEST(CommandLine, NetProbeOptions)
{
    const auto parsed = ParseCommandLine(
        Args({L"--net-probe", L"--probe-host", L"127.0.0.1", L"--probe-port", L"27780", L"--probe-user", L"tester",
              L"--probe-pass", L"secret", L"--probe-world", L"1", L"--probe-slot", L"2", L"--probe-timeout-ms",
              L"8000", L"--probe-hold-ms", L"6500", L"--probe-proto-ver", L"100644", L"--probe-uncap",
              L"--probe-defaultset", L"DefaultSet.tmp"}));
    SYN_REQUIRE(parsed);
    const AppOptions& opts = parsed.Value();
    SYN_CHECK(opts.netProbe);
    SYN_CHECK_EQ(opts.probeHost, std::string("127.0.0.1"));
    SYN_CHECK_EQ(opts.probePort, static_cast<std::uint16_t>(27780));
    SYN_CHECK_EQ(opts.probeUser, std::string("tester"));
    SYN_CHECK_EQ(opts.probePass, std::string("secret"));
    SYN_CHECK_EQ(opts.probeWorld, static_cast<std::uint16_t>(1));
    SYN_CHECK_EQ(opts.probeSlot, static_cast<std::uint8_t>(2));
    SYN_CHECK_EQ(opts.probeTimeoutMs, 8000u);
    SYN_CHECK_EQ(opts.probeHoldMs, 6500u);
    SYN_CHECK_EQ(opts.probeProtocolVer, 100644u);
    SYN_CHECK(opts.probeStatUncap);
    SYN_CHECK(opts.probeDefaultSetPath.value_or("") == std::filesystem::path(L"DefaultSet.tmp"));

    SYN_CHECK(!ParseCommandLine(Args({L"--probe-port", L"0"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--probe-port", L"70000"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--probe-slot", L"3"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--probe-timeout-ms", L"0"})));
    SYN_CHECK(!ParseCommandLine(Args({L"--probe-host"})));
}
