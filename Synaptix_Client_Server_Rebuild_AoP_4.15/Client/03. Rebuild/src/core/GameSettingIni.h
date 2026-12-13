#pragma once

#include "core/IniFile.h"
#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace synaptix::core
{
inline constexpr std::size_t kChatWindowTabCount = 4;
inline constexpr std::size_t kChatChannelCount = 14;
inline constexpr std::uint16_t kAllChatChannelsMask = static_cast<std::uint16_t>((1u << kChatChannelCount) - 1u);

// Persistent client settings stored in ./DataTable/GameSetting.ini
// (RF_Online_415.bin.c:307659, :307790) + CGUIChatWindow 4-tab/14-channel filters & CGUIOptionWindow flags.
struct GameSettingIni
{
    // [Performance]
    bool autoVisualFieldAdjustment = false;
    std::int32_t visualFieldAdjustmentLevel = 5;

    // [Camera]
    std::uint8_t cameraMode = 1; // 0..4

    // [AutoTarget]
    std::uint8_t autoTargetMode = 0;
    std::uint8_t bellatoAutoTargetFlag = 13;
    std::uint8_t coraAutoTargetFlag = 11;
    std::uint8_t accretiaAutoTargetFlag = 7;

    // [Play]
    bool autoRebirth = false;
    std::uint32_t autoRebirthTimeMin = 0;

    // [UI]
    bool showHint = true;

    // [Sound]
    float musicVolume = 0.8f;
    float soundVolume = 0.9f;
    float ambientVolume = 0.7f;

    // [RenderState]
    float gamma = 1.0f;
    bool bboShasi = false;
    bool dynamicLight = true;
    std::int32_t shadowDetail = 1;

    // [Option] (CGUIOptionWindow)
    bool blockWhisper = false;
    bool blockTrade = false;
    bool blockParty = false;
    bool blockGuild = false;
    std::int32_t weatherLod = 1;
    std::int32_t fogLod = 1;
    float uiScale = 1.0f;

    // [ChatFilter] (CGUIChatWindow 4 tabs x 14 channels)
    std::uint8_t activeChatTab = 0;
    std::array<std::uint16_t, kChatWindowTabCount> chatTabMasks{
        kAllChatChannelsMask, 0x0003u, 0x000Cu, 0x0030u};

    [[nodiscard]] bool IsChatChannelEnabled(std::uint8_t tabIndex, std::uint8_t channel) const noexcept;
    void SetChatChannelEnabled(std::uint8_t tabIndex, std::uint8_t channel, bool enabled) noexcept;
};

[[nodiscard]] GameSettingIni ReadGameSettingIni(const IniFile& ini);
[[nodiscard]] Result<GameSettingIni> LoadGameSettingIniFile(const std::filesystem::path& path);
[[nodiscard]] Result<void> WriteGameSettingIniFile(const std::filesystem::path& path, const GameSettingIni& settings);
} // namespace synaptix::core
