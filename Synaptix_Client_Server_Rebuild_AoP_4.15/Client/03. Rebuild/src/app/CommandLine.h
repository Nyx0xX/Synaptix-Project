#pragma once

#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace synaptix::app
{
struct AppOptions
{
    bool showVersion = false;
    std::optional<std::uint32_t> frames;
    bool d3dDebug = false;
    bool warp = false;
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    bool borderless = false;
    double renderScale = 1.0;
    bool vsync = true;
    bool selfTest = false;
    bool hidden = false;
    std::uint32_t proxyEntities = 0;
    std::optional<double> fpsLimit;
    double cameraDistance = 900.0;
    bool customCameraDistance = false;
    std::optional<std::filesystem::path> reportPath;
    std::optional<std::filesystem::path> screenshotPath;
    std::optional<std::filesystem::path> logPath;
    std::optional<std::filesystem::path> configPath;
    std::optional<std::filesystem::path> assetsPath;
    std::optional<std::string> previewMap;
    std::optional<std::string> previewChar;
    bool netProbe = false;
    std::string probeHost = "127.0.0.1";
    std::uint16_t probePort = 27780;
    std::string probeUser;
    std::string probePass;
    std::uint16_t probeWorld = 0;
    std::uint8_t probeSlot = 0;
    std::optional<std::filesystem::path> probeDefaultSetPath;
    std::uint32_t probeTimeoutMs = 5000;
    std::uint32_t probeHoldMs = 0;
    std::uint32_t probeProtocolVer = 126455;
    bool probeStatUncap = false;
    std::uint32_t probeBots = 0;
    std::uint32_t probeFrames = 300;
    bool launcherMode = false;
    bool explicitWidth = false;
    bool explicitHeight = false;
    bool explicitBorderless = false;
    bool enforceSingleInstance = false;
    bool allowMultiInstance = false;
    bool probeStress = false;
    bool playMode = false;
    bool autoPlay = false;
    std::string preferredAdapter;
    std::optional<std::filesystem::path> minidumpDir;
    std::optional<std::filesystem::path> captureStatesDir;
};

[[nodiscard]] core::Result<AppOptions> ParseCommandLine(const std::vector<std::wstring>& arguments);
[[nodiscard]] std::vector<std::wstring> GetProcessArguments();
} // namespace synaptix::app
