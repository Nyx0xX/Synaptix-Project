#include "core/EngineConfig.h"

#include "core/Text.h"

#include <windows.h>

#include <algorithm>
#include <format>
#include <limits>

namespace synaptix::core
{
namespace
{
int GetIntClamped(const IniFile& ini, std::string_view section, std::string_view key, int fallback)
{
    const std::int64_t value = ini.GetInt(section, key, fallback);
    return static_cast<int>(
        std::clamp<std::int64_t>(value, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
}

double GetUnitInterval(const IniFile& ini, std::string_view section, std::string_view key, double fallback)
{
    const double value = ini.GetFloat(section, key, fallback);
    return value == value ? std::clamp(value, 0.0, 1.0) : fallback;
}
} // namespace

EngineConfig ReadEngineConfig(const IniFile& ini)
{
    EngineConfig config;
    config.language = ini.GetString("Setup", "Language", config.language);

    constexpr std::string_view render = "RenderState";
    const int width = GetIntClamped(ini, render, "ScreenXSize", 0);
    const int height = GetIntClamped(ini, render, "ScreenYSize", 0);
    if (ini.Find(render, "ScreenXSize").has_value() && ini.Find(render, "ScreenYSize").has_value() && width > 0 &&
        height > 0)
    {
        config.screenWidth = width;
        config.screenHeight = height;
    }
    config.renderBits = GetIntClamped(ini, render, "RenderBits", config.renderBits);
    config.fullScreen = ini.GetBool(render, "bFullScreen", config.fullScreen);
    config.gamma = ini.GetFloat(render, "Gamma", config.gamma);
    config.dynamicLight = GetIntClamped(ini, render, "DynamicLight", config.dynamicLight);
    config.shadowDetail = GetIntClamped(ini, render, "ShadowDetail", config.shadowDetail);
    config.seeDistance = GetIntClamped(ini, render, "SeeDistance", config.seeDistance);
    config.textureDetail = GetIntClamped(ini, render, "TextureDetail", config.textureDetail);
    config.mouseAcceleration = ini.GetBool(render, "bMouseAccelation", config.mouseAcceleration);
    config.detailTexture = ini.GetBool(render, "bDetailTexture", config.detailTexture);
    config.bboShasi = ini.GetBool(render, "BBoShasi", config.bboShasi);
    config.adapter = ini.GetString(render, "Adapter", config.adapter);
    std::replace(config.adapter.begin(), config.adapter.end(), '%', ' ');

    constexpr std::string_view sound = "Sound";
    config.soundEnabled = ini.GetBool(sound, "Sound", config.soundEnabled);
    config.musicEnabled = ini.GetBool(sound, "music", config.musicEnabled);
    config.musicVolume = GetUnitInterval(ini, sound, "MusicVol", config.musicVolume);
    config.soundVolume = GetUnitInterval(ini, sound, "SoundVol", config.soundVolume);
    config.ambientVolume = GetUnitInterval(ini, sound, "AmbVol", config.ambientVolume);
    return config;
}

Result<void> WriteEngineConfig(const std::filesystem::path& path, const EngineConfig& config)
{
    std::error_code ec;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    const std::wstring iniPath = path.native();
    const auto writeKey = [&](const wchar_t* section, const wchar_t* key, std::string_view value) -> bool
    {
        const std::wstring wval = Utf8ToWide(value);
        return WritePrivateProfileStringW(section, key, wval.c_str(), iniPath.c_str()) != FALSE;
    };

    const double musicVol = std::clamp(config.musicVolume, 0.0, 1.0);
    const double soundVol = std::clamp(config.soundVolume, 0.0, 1.0);
    const double ambVol = std::clamp(config.ambientVolume, 0.0, 1.0);

    bool ok = true;
    ok = ok && writeKey(L"Sound", L"MusicVol", std::format("{:.1f}", musicVol));
    ok = ok && writeKey(L"Sound", L"SoundVol", std::format("{:.1f}", soundVol));
    ok = ok && writeKey(L"Sound", L"AmbVol", std::format("{:.1f}", ambVol));
    ok = ok && writeKey(L"RenderState", L"Gamma", std::format("{:.1f}", config.gamma));
    ok = ok && writeKey(L"RenderState", L"BBoShasi", config.bboShasi ? "1" : "0");
    ok = ok && writeKey(L"RenderState", L"DynamicLight", std::format("{}", config.dynamicLight));
    ok = ok && writeKey(L"RenderState", L"ShadowDetail", std::format("{}", config.shadowDetail));
    if (!ok)
    {
        return MakeError(std::format("failed to write engine config '{}'", WideToUtf8(iniPath)));
    }
    return {};
}

std::optional<LanguagePackInfo> ResolveLanguagePack(std::string_view setupLanguage) noexcept
{
    static constexpr LanguagePackInfo kTable[] = {
        {0, "Korea", "ko-kr", "Korean_Korea", "Gulim", 129},
        {1, "Brazil", "pt-br", "Portuguese_Brazil", "Arial", 1},
        {2, "China", "zh-cn", "Chinese_China", "SimSun", 134},
        {3, "Europe", "en-gb", "English_United Kingdom", "Arial", 1},
        {4, "Indonesia", "en-id", "English_Indonesia", "Arial", 1},
        {5, "Japan", "ja-jp", "Japanese_Japan", "MS Gothic", 128},
        {6, "Philippines", "en-ph", "English_Philippines", "Tahoma", 1},
        {7, "Russia", "ru-ru", "Russian_Russia", "Lucida Console", 204},
        {8, "Taiwan", "zh-tw", "Chinese_Taiwan", "MingLiU", 136},
        {9, "USA", "en-us", "English_United Kingdom", "Arial", 1},
        {10, "Thailand", "th-th", "Thai_Thailand", "Tahoma", 222},
    };
    for (const LanguagePackInfo& entry : kTable)
    {
        if (entry.setupLanguage == setupLanguage)
        {
            return entry;
        }
    }
    return std::nullopt;
}
} // namespace synaptix::core
