#include "app/CommandLine.h"

#include "core/Text.h"

#include <windows.h>

#include <shellapi.h>

#include <charconv>
#include <cmath>
#include <format>
#include <system_error>

namespace synaptix::app
{
namespace
{
constexpr std::uint32_t kMaxDimension = 16384;
constexpr std::uint32_t kMaxProxyEntities = 196608;

core::Error ValueError(const std::string& option, const std::string& value)
{
    return core::MakeError(std::format("invalid value '{}' for {}", value, option));
}

std::optional<std::uint32_t> ParseUnsigned(const std::string& text)
{
    std::uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size())
    {
        return std::nullopt;
    }
    return value;
}

std::optional<double> ParseDouble(const std::string& text)
{
    double value = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value))
    {
        return std::nullopt;
    }
    return value;
}
} // namespace

core::Result<AppOptions> ParseCommandLine(const std::vector<std::wstring>& arguments)
{
    AppOptions options;
    for (std::size_t i = 0; i < arguments.size(); ++i)
    {
        const std::string option = core::WideToUtf8(arguments[i]);

        const auto nextValue = [&](std::string& value) -> bool
        {
            if (i + 1 >= arguments.size())
            {
                return false;
            }
            value = core::WideToUtf8(arguments[++i]);
            return true;
        };

        if (option == "--version")
        {
            options.showVersion = true;
        }
        else if (option == "--d3d-debug")
        {
            options.d3dDebug = true;
        }
        else if (option == "--warp")
        {
            options.warp = true;
        }
        else if (core::EqualsIgnoreCaseAscii(option, "start") || core::EqualsIgnoreCaseAscii(option, "/start"))
        {
            options.launcherMode = true;
            if (!options.allowMultiInstance)
            {
                options.enforceSingleInstance = true;
            }
        }
        else if (option == "--single-instance")
        {
            options.enforceSingleInstance = true;
        }
        else if (option == "--allow-multi-instance")
        {
            options.allowMultiInstance = true;
            options.enforceSingleInstance = false;
        }
        else if (option == "--probe-stress")
        {
            options.probeStress = true;
        }
        else if (option == "--play")
        {
            options.playMode = true;
        }
        else if (option == "--auto-play")
        {
            options.autoPlay = true;
            options.playMode = true;
        }
        else if (option == "--borderless")
        {
            options.borderless = true;
            options.explicitBorderless = true;
        }
        else if (option == "--self-test")
        {
            options.selfTest = true;
        }
        else if (option == "--hidden")
        {
            options.hidden = true;
        }
        else if (option == "--net-probe")
        {
            options.netProbe = true;
        }
        else if (option == "--probe-uncap")
        {
            options.probeStatUncap = true;
        }
        else if (option == "--frames" || option == "--width" || option == "--height" || option == "--vsync" ||
                 option == "--render-scale" || option == "--report" || option == "--screenshot" || option == "--log" ||
                 option == "--config" || option == "--proxy-entities" || option == "--fps-limit" ||
                 option == "--camera-distance" || option == "--assets" || option == "--preview-map" ||
                 option == "--preview-char" || option == "--probe-host" || option == "--probe-port" ||
                 option == "--probe-user" || option == "--probe-pass" || option == "--probe-world" ||
                 option == "--probe-slot" || option == "--probe-defaultset" || option == "--probe-timeout-ms" ||
                 option == "--probe-hold-ms" || option == "--probe-proto-ver" ||
                 option == "--probe-bots" || option == "--probe-frames" || option == "--adapter" ||
                 option == "--minidump-dir" || option == "--capture-states")
        {
            std::string value;
            if (!nextValue(value))
            {
                return core::MakeError(std::format("option {} requires a value", option));
            }
            if (option == "--frames")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed == 0)
                {
                    return ValueError(option, value);
                }
                options.frames = *parsed;
            }
            else if (option == "--width" || option == "--height")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed == 0 || *parsed > kMaxDimension)
                {
                    return ValueError(option, value);
                }
                (option == "--width" ? options.width : options.height) = *parsed;
                if (option == "--width")
                {
                    options.explicitWidth = true;
                }
                else
                {
                    options.explicitHeight = true;
                }
            }
            else if (option == "--vsync")
            {
                if (value != "0" && value != "1")
                {
                    return ValueError(option, value);
                }
                options.vsync = value == "1";
            }
            else if (option == "--proxy-entities")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed > kMaxProxyEntities)
                {
                    return ValueError(option, value);
                }
                options.proxyEntities = *parsed;
            }
            else if (option == "--fps-limit")
            {
                const std::optional<double> parsed = ParseDouble(value);
                if (!parsed || *parsed < 0.0 || *parsed > 10000.0)
                {
                    return ValueError(option, value);
                }
                options.fpsLimit = *parsed;
            }
            else if (option == "--camera-distance")
            {
                const std::optional<double> parsed = ParseDouble(value);
                if (!parsed || *parsed <= 0.0)
                {
                    return ValueError(option, value);
                }
                options.cameraDistance = *parsed;
                options.customCameraDistance = true;
            }
            else if (option == "--render-scale")
            {
                const std::optional<double> parsed = ParseDouble(value);
                if (!parsed || *parsed <= 0.0)
                {
                    return ValueError(option, value);
                }
                options.renderScale = *parsed;
            }
            else if (option == "--probe-port")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed == 0 || *parsed > 65535u)
                {
                    return ValueError(option, value);
                }
                options.probePort = static_cast<std::uint16_t>(*parsed);
            }
            else if (option == "--probe-world")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed > 65535u)
                {
                    return ValueError(option, value);
                }
                options.probeWorld = static_cast<std::uint16_t>(*parsed);
            }
            else if (option == "--probe-slot")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed > 2u)
                {
                    return ValueError(option, value);
                }
                options.probeSlot = static_cast<std::uint8_t>(*parsed);
            }
            else if (option == "--probe-timeout-ms")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed == 0 || *parsed > 300000u)
                {
                    return ValueError(option, value);
                }
                options.probeTimeoutMs = *parsed;
            }
            else if (option == "--probe-hold-ms")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed > 3600000u)
                {
                    return ValueError(option, value);
                }
                options.probeHoldMs = *parsed;
            }
            else if (option == "--probe-proto-ver")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed == 0)
                {
                    return ValueError(option, value);
                }
                options.probeProtocolVer = *parsed;
            }
            else if (option == "--probe-bots")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed > 2532u)
                {
                    return ValueError(option, value);
                }
                options.probeBots = *parsed;
            }
            else if (option == "--probe-frames")
            {
                const std::optional<std::uint32_t> parsed = ParseUnsigned(value);
                if (!parsed || *parsed == 0 || *parsed > 100000u)
                {
                    return ValueError(option, value);
                }
                options.probeFrames = *parsed;
            }
            else if (option == "--probe-host")
            {
                options.probeHost = value;
            }
            else if (option == "--probe-user")
            {
                options.probeUser = value;
            }
            else if (option == "--probe-pass")
            {
                options.probePass = value;
            }
            else if (option == "--adapter")
            {
                options.preferredAdapter = value;
            }
            else if (option == "--minidump-dir")
            {
                options.minidumpDir = std::filesystem::path(arguments[i]);
            }
            else
            {
                const std::filesystem::path path(arguments[i]);
                if (option == "--report")
                {
                    options.reportPath = path;
                }
                else if (option == "--screenshot")
                {
                    options.screenshotPath = path;
                }
                else if (option == "--log")
                {
                    options.logPath = path;
                }
                else if (option == "--assets")
                {
                    options.assetsPath = path;
                }
                else if (option == "--preview-map")
                {
                    options.previewMap = value;
                }
                else if (option == "--preview-char")
                {
                    options.previewChar = value;
                }
                else if (option == "--probe-defaultset")
                {
                    options.probeDefaultSetPath = path;
                }
                else if (option == "--capture-states")
                {
                    options.captureStatesDir = path;
                    options.playMode = true;
                }
                else
                {
                    options.configPath = path;
                }
            }
        }
        else
        {
            return core::MakeError(std::format("unknown option '{}'", option));
        }
    }
    return options;
}

std::vector<std::wstring> GetProcessArguments()
{
    std::vector<std::wstring> result;
    int count = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (argv == nullptr)
    {
        return result;
    }
    for (int i = 1; i < count; ++i)
    {
        result.emplace_back(argv[i]);
    }
    LocalFree(argv);
    return result;
}
} // namespace synaptix::app
