#include "core/GameSettingIni.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <string>

namespace synaptix::core
{
bool GameSettingIni::IsChatChannelEnabled(std::uint8_t tabIndex, std::uint8_t channel) const noexcept
{
    if (tabIndex >= kChatWindowTabCount || channel >= kChatChannelCount)
    {
        return false;
    }
    return (chatTabMasks[tabIndex] & static_cast<std::uint16_t>(1u << channel)) != 0u;
}

void GameSettingIni::SetChatChannelEnabled(std::uint8_t tabIndex, std::uint8_t channel, bool enabled) noexcept
{
    if (tabIndex >= kChatWindowTabCount || channel >= kChatChannelCount)
    {
        return;
    }
    const std::uint16_t bit = static_cast<std::uint16_t>(1u << channel);
    if (enabled)
    {
        chatTabMasks[tabIndex] = static_cast<std::uint16_t>(chatTabMasks[tabIndex] | bit);
    }
    else
    {
        chatTabMasks[tabIndex] = static_cast<std::uint16_t>(chatTabMasks[tabIndex] & ~bit);
    }
}

GameSettingIni ReadGameSettingIni(const IniFile& ini)
{
    GameSettingIni out{};
    out.autoVisualFieldAdjustment = ini.GetBool("Performance", "AutoVisualFieldAdjustment", false);
    out.visualFieldAdjustmentLevel =
        static_cast<std::int32_t>(ini.GetInt("Performance", "VisualFieldAdjustmentLevel", 5));

    const std::int32_t cam = static_cast<std::int32_t>(ini.GetInt("Camera", "Mode", 1));
    out.cameraMode = (cam >= 0 && cam < 5) ? static_cast<std::uint8_t>(cam) : 1u;

    out.autoTargetMode =
        static_cast<std::uint8_t>(std::clamp<std::int64_t>(ini.GetInt("AutoTarget", "Mode", 0), 0, 255));
    out.bellatoAutoTargetFlag =
        static_cast<std::uint8_t>(std::clamp<std::int64_t>(ini.GetInt("AutoTarget", "Bellato_Flag", 13), 0, 255));
    out.coraAutoTargetFlag =
        static_cast<std::uint8_t>(std::clamp<std::int64_t>(ini.GetInt("AutoTarget", "Cora_Flag", 11), 0, 255));
    out.accretiaAutoTargetFlag =
        static_cast<std::uint8_t>(std::clamp<std::int64_t>(ini.GetInt("AutoTarget", "Accretia_Flag", 7), 0, 255));

    out.autoRebirth = ini.GetBool("Play", "AutoRebirth", false);
    out.autoRebirthTimeMin =
        static_cast<std::uint32_t>((std::max<std::int64_t>)(0, ini.GetInt("Play", "AutoRebirthTime", 0)));

    out.showHint = ini.GetBool("UI", "ShowHint", true);

    out.musicVolume = std::clamp(static_cast<float>(ini.GetFloat("Sound", "MusicVol", 0.8)), 0.0f, 1.0f);
    out.soundVolume = std::clamp(static_cast<float>(ini.GetFloat("Sound", "SoundVol", 0.9)), 0.0f, 1.0f);
    out.ambientVolume = std::clamp(static_cast<float>(ini.GetFloat("Sound", "AmbVol", 0.7)), 0.0f, 1.0f);

    out.gamma = std::clamp(static_cast<float>(ini.GetFloat("RenderState", "Gamma", 1.0)), 0.2f, 3.0f);
    out.bboShasi = ini.GetBool("RenderState", "BBoShasi", false);
    out.dynamicLight = ini.GetBool("RenderState", "DynamicLight", true);
    out.shadowDetail =
        static_cast<std::int32_t>(std::clamp<std::int64_t>(ini.GetInt("RenderState", "ShadowDetail", 1), 0, 3));

    out.blockWhisper = ini.GetBool("Option", "BlockWhisper", false);
    out.blockTrade = ini.GetBool("Option", "BlockTrade", false);
    out.blockParty = ini.GetBool("Option", "BlockParty", false);
    out.blockGuild = ini.GetBool("Option", "BlockGuild", false);
    out.weatherLod =
        static_cast<std::int32_t>(std::clamp<std::int64_t>(ini.GetInt("Option", "WeatherLod", 1), 0, 3));
    out.fogLod = static_cast<std::int32_t>(std::clamp<std::int64_t>(ini.GetInt("Option", "FogLod", 1), 0, 3));
    out.uiScale = std::clamp(static_cast<float>(ini.GetFloat("Option", "UiScale", 1.0)), 0.5f, 2.0f);

    const std::int32_t tab = static_cast<std::int32_t>(ini.GetInt("ChatFilter", "ActiveTab", 0));
    out.activeChatTab = static_cast<std::uint8_t>(std::clamp(tab, 0, static_cast<std::int32_t>(kChatWindowTabCount - 1u)));
    for (std::size_t i = 0; i < kChatWindowTabCount; ++i)
    {
        const std::string key = std::format("Tab{}Mask", i);
        const std::int32_t rawMask =
            static_cast<std::int32_t>(ini.GetInt("ChatFilter", key, static_cast<std::int32_t>(out.chatTabMasks[i])));
        out.chatTabMasks[i] = static_cast<std::uint16_t>(rawMask) & kAllChatChannelsMask;
    }
    return out;
}

Result<GameSettingIni> LoadGameSettingIniFile(const std::filesystem::path& path)
{
    auto iniRes = IniFile::Load(path);
    if (!iniRes)
    {
        return iniRes.GetError();
    }
    return ReadGameSettingIni(iniRes.Value());
}

Result<void> WriteGameSettingIniFile(const std::filesystem::path& path, const GameSettingIni& settings)
{
    std::string text;
    text.reserve(1024);
    text += "[Performance]\r\n";
    text += std::format("AutoVisualFieldAdjustment={}\r\n", settings.autoVisualFieldAdjustment ? 1 : 0);
    text += std::format("VisualFieldAdjustmentLevel={}\r\n\r\n", settings.visualFieldAdjustmentLevel);

    text += "[Camera]\r\n";
    text += std::format("Mode={}\r\n\r\n", settings.cameraMode);

    text += "[AutoTarget]\r\n";
    text += std::format("Mode={}\r\n", settings.autoTargetMode);
    text += std::format("Bellato_Flag={}\r\n", settings.bellatoAutoTargetFlag);
    text += std::format("Cora_Flag={}\r\n", settings.coraAutoTargetFlag);
    text += std::format("Accretia_Flag={}\r\n\r\n", settings.accretiaAutoTargetFlag);

    text += "[Play]\r\n";
    text += std::format("AutoRebirth={}\r\n", settings.autoRebirth ? 1 : 0);
    text += std::format("AutoRebirthTime={}\r\n\r\n", settings.autoRebirthTimeMin);

    text += "[UI]\r\n";
    text += std::format("ShowHint={}\r\n\r\n", settings.showHint ? 1 : 0);

    text += "[Sound]\r\n";
    text += std::format("MusicVol={:.1f}\r\n", settings.musicVolume);
    text += std::format("SoundVol={:.1f}\r\n", settings.soundVolume);
    text += std::format("AmbVol={:.1f}\r\n\r\n", settings.ambientVolume);

    text += "[RenderState]\r\n";
    text += std::format("Gamma={:.1f}\r\n", settings.gamma);
    text += std::format("BBoShasi={}\r\n", settings.bboShasi ? 1 : 0);
    text += std::format("DynamicLight={}\r\n", settings.dynamicLight ? 1 : 0);
    text += std::format("ShadowDetail={}\r\n\r\n", settings.shadowDetail);

    text += "[Option]\r\n";
    text += std::format("BlockWhisper={}\r\n", settings.blockWhisper ? 1 : 0);
    text += std::format("BlockTrade={}\r\n", settings.blockTrade ? 1 : 0);
    text += std::format("BlockParty={}\r\n", settings.blockParty ? 1 : 0);
    text += std::format("BlockGuild={}\r\n", settings.blockGuild ? 1 : 0);
    text += std::format("WeatherLod={}\r\n", settings.weatherLod);
    text += std::format("FogLod={}\r\n", settings.fogLod);
    text += std::format("UiScale={:.2f}\r\n\r\n", settings.uiScale);

    text += "[ChatFilter]\r\n";
    text += std::format("ActiveTab={}\r\n", settings.activeChatTab);
    for (std::size_t i = 0; i < kChatWindowTabCount; ++i)
    {
        text += std::format("Tab{}Mask={}\r\n", i, settings.chatTabMasks[i]);
    }
    std::error_code ec;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out)
    {
        return MakeError("failed to write GameSetting.ini");
    }
    return {};
}
} // namespace synaptix::core
