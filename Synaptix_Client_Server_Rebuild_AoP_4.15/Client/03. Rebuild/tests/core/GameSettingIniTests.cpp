#include "TestHarness.h"

#include "core/GameSettingIni.h"

#include <filesystem>

SYN_TEST(GameSettingIni, RoundTripPersistenceAndChatTabFilters)
{
    namespace fs = std::filesystem;
    const fs::path tempPath = fs::temp_directory_path() / "synaptix_wave7_gamesetting_test.ini";
    std::error_code ec;
    fs::remove(tempPath, ec);

    synaptix::core::GameSettingIni cfg{};
    cfg.autoVisualFieldAdjustment = true;
    cfg.visualFieldAdjustmentLevel = 3;
    cfg.cameraMode = 2;
    cfg.autoTargetMode = 1;
    cfg.bellatoAutoTargetFlag = 9;
    cfg.autoRebirth = true;
    cfg.autoRebirthTimeMin = 5;
    cfg.showHint = false;
    cfg.musicVolume = 0.6f;
    cfg.soundVolume = 0.7f;
    cfg.ambientVolume = 0.4f;
    cfg.gamma = 1.2f;
    cfg.bboShasi = true;
    cfg.dynamicLight = false;
    cfg.shadowDetail = 2;
    cfg.blockWhisper = true;
    cfg.blockTrade = true;
    cfg.weatherLod = 2;
    cfg.fogLod = 0;
    cfg.uiScale = 1.25f;
    cfg.activeChatTab = 2;
    cfg.SetChatChannelEnabled(2, 5, true);
    cfg.SetChatChannelEnabled(2, 2, false);

    SYN_REQUIRE(synaptix::core::WriteGameSettingIniFile(tempPath, cfg).Ok());
    auto loadedRes = synaptix::core::LoadGameSettingIniFile(tempPath);
    SYN_REQUIRE(loadedRes.Ok());
    const synaptix::core::GameSettingIni& loaded = loadedRes.Value();

    SYN_CHECK(loaded.autoVisualFieldAdjustment);
    SYN_CHECK_EQ(loaded.visualFieldAdjustmentLevel, 3);
    SYN_CHECK_EQ(loaded.cameraMode, 2u);
    SYN_CHECK_EQ(loaded.autoTargetMode, 1u);
    SYN_CHECK_EQ(loaded.bellatoAutoTargetFlag, 9u);
    SYN_CHECK(loaded.autoRebirth);
    SYN_CHECK_EQ(loaded.autoRebirthTimeMin, 5u);
    SYN_CHECK(!loaded.showHint);
    SYN_CHECK(loaded.bboShasi);
    SYN_CHECK(!loaded.dynamicLight);
    SYN_CHECK_EQ(loaded.shadowDetail, 2);
    SYN_CHECK(loaded.blockWhisper);
    SYN_CHECK(loaded.blockTrade);
    SYN_CHECK_EQ(loaded.weatherLod, 2);
    SYN_CHECK_EQ(loaded.fogLod, 0);
    SYN_CHECK_EQ(loaded.activeChatTab, 2u);
    SYN_CHECK(loaded.IsChatChannelEnabled(2, 5));
    SYN_CHECK(!loaded.IsChatChannelEnabled(2, 2));

    fs::remove(tempPath, ec);
}
