#pragma once

#include "core/IniFile.h"
#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace synaptix::core
{
// Native [Setup] Language -> NationCode / DataTable folder / font / charset mapping
// (RF_Online_415.bin.c:560828 sub_761400, 562142 sub_764060).
struct LanguagePackInfo
{
    std::uint16_t nationCode = 0;
    std::string_view setupLanguage;
    std::string_view folderTag;
    std::string_view localeName;
    std::string_view defaultFont;
    std::uint8_t charset = 1;
};

struct EngineConfig
{
    std::string language = "Philippines";
    int screenWidth = 1280;
    int screenHeight = 720;
    int renderBits = 32;
    bool fullScreen = false;
    double gamma = 1.0;
    int dynamicLight = 3;
    int shadowDetail = 3;
    int seeDistance = 2;
    int textureDetail = 3;
    bool mouseAcceleration = true;
    bool detailTexture = true;
    bool bboShasi = false;
    std::string adapter;
    bool soundEnabled = true;
    bool musicEnabled = true;
    double musicVolume = 0.7;
    double soundVolume = 0.8;
    double ambientVolume = 0.7;
};

[[nodiscard]] EngineConfig ReadEngineConfig(const IniFile& ini);
// Writes [Sound] (MusicVol, SoundVol, AmbVol) and [RenderState] (Gamma, BBoShasi, DynamicLight, ShadowDetail)
// to R3Engine.ini matching native CGP_MainGame::Release (sub_53B090, RF_Online_415.bin.c:307828).
[[nodiscard]] Result<void> WriteEngineConfig(const std::filesystem::path& path, const EngineConfig& config);
[[nodiscard]] std::optional<LanguagePackInfo> ResolveLanguagePack(std::string_view setupLanguage) noexcept;
} // namespace synaptix::core
