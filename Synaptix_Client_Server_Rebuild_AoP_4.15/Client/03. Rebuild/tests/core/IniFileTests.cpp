#include "TestHarness.h"

#include "core/EngineConfig.h"
#include "core/IniFile.h"
#include "core/MacroConfig.h"

#include <string>
#include <string_view>

using namespace synaptix::core;

SYN_TEST(IniFile, LookupIsCaseInsensitive)
{
    const IniFile ini = IniFile::Parse("[RenderState]\nScreenXSize=1024\n");
    SYN_CHECK(ini.Find("renderstate", "screenxsize").has_value());
    SYN_CHECK(ini.Find("RENDERSTATE", "SCREENXSIZE").has_value());
    SYN_CHECK_EQ(ini.GetInt("rEnDeRsTaTe", "ScreenXSize", 0), std::int64_t(1024));
    SYN_CHECK(!ini.Find("RenderState", "Missing").has_value());
    SYN_CHECK(!ini.Find("Other", "ScreenXSize").has_value());
}

SYN_TEST(IniFile, CommentsAndMalformedLines)
{
    const IniFile ini = IniFile::Parse("; comment\n# another\n[S]\n;A=1\n#B=2\nC=3\nnot a pair\n=novalue\n[broken\nD=4\n");
    SYN_CHECK(!ini.Find("S", "A").has_value());
    SYN_CHECK(!ini.Find("S", "B").has_value());
    SYN_CHECK_EQ(ini.GetInt("S", "C", -1), std::int64_t(3));
    SYN_CHECK_EQ(ini.GetInt("S", "D", -1), std::int64_t(4));
    SYN_CHECK(!ini.Find("S", "").has_value());
}

SYN_TEST(IniFile, WhitespaceAndInnerSemicolons)
{
    const IniFile ini = IniFile::Parse("  [ Sec ]  \r\n  Key  =  some value ; not a comment  \r\nOther=x=y\r\n");
    SYN_CHECK_EQ(ini.GetString("Sec", "Key", ""), std::string("some value ; not a comment"));
    SYN_CHECK_EQ(ini.GetString("sec", "Other", ""), std::string("x=y"));
}

SYN_TEST(IniFile, FirstDuplicateWins)
{
    const IniFile ini = IniFile::Parse("[S]\nA=first\nA=second\n[s]\nA=third\n");
    SYN_CHECK_EQ(ini.GetString("S", "A", ""), std::string("first"));
}

SYN_TEST(IniFile, KeysBeforeSectionBelongToEmptySection)
{
    const IniFile ini = IniFile::Parse("Top=1\n[S]\nTop=2\n");
    SYN_CHECK_EQ(ini.GetInt("", "Top", 0), std::int64_t(1));
    SYN_CHECK_EQ(ini.GetInt("S", "Top", 0), std::int64_t(2));
}

SYN_TEST(IniFile, BomAndLineEndings)
{
    const IniFile bom = IniFile::Parse("\xEF\xBB\xBF[S]\nA=1\n");
    SYN_CHECK_EQ(bom.GetInt("S", "A", 0), std::int64_t(1));
    const IniFile crlf = IniFile::Parse("[S]\r\nA=1\r\nB=2\r\n");
    SYN_CHECK_EQ(crlf.GetInt("S", "A", 0), std::int64_t(1));
    SYN_CHECK_EQ(crlf.GetString("S", "B", ""), std::string("2"));
    const IniFile noTrailingNewline = IniFile::Parse("[S]\nA=7");
    SYN_CHECK_EQ(noTrailingNewline.GetInt("S", "A", 0), std::int64_t(7));
}

SYN_TEST(IniFile, TypedGetters)
{
    const IniFile ini = IniFile::Parse(
        "[S]\nI=-12\nP=+5\nBad=12x\nF=0.75\nBadF=abc\nT1=TRUE\nT2=1\nT3=Yes\nT4=on\nF1=false\nF2=0\nF3=NO\nF4=Off\nOdd=maybe\n");
    SYN_CHECK_EQ(ini.GetInt("S", "I", 0), std::int64_t(-12));
    SYN_CHECK_EQ(ini.GetInt("S", "P", 0), std::int64_t(5));
    SYN_CHECK_EQ(ini.GetInt("S", "Bad", 77), std::int64_t(77));
    SYN_CHECK_EQ(ini.GetInt("S", "Missing", 78), std::int64_t(78));
    SYN_CHECK_EQ(ini.GetFloat("S", "F", 0.0), 0.75);
    SYN_CHECK_EQ(ini.GetFloat("S", "BadF", 2.5), 2.5);
    for (const char* key : {"T1", "T2", "T3", "T4"})
    {
        SYN_CHECK(ini.GetBool("S", key, false));
    }
    for (const char* key : {"F1", "F2", "F3", "F4"})
    {
        SYN_CHECK(!ini.GetBool("S", key, true));
    }
    SYN_CHECK(ini.GetBool("S", "Odd", true));
    SYN_CHECK(!ini.GetBool("S", "Odd", false));
    SYN_CHECK(ini.GetBool("S", "Missing", true));
    SYN_CHECK_EQ(ini.GetString("S", "Missing", "fb"), std::string("fb"));
}

SYN_TEST(IniFile, LoadMissingFileFails)
{
    const auto loaded = IniFile::Load(ctx.TempDir() / "nope.ini");
    SYN_CHECK(!loaded);
}

namespace
{
constexpr std::string_view kSampleIni =
    "[Setup]\r\nLanguage=Philippines\r\n\r\n"
    "[RenderState]\r\nScreenXSize=1600\r\nScreenYSize=900\r\nRenderBits=32\r\nbFullScreen=FALSE\r\nGamma=1.2\r\n"
    "DynamicLight=2\r\nShadowDetail=1\r\nSeeDistance=3\r\nTextureDetail=2\r\nbMouseAccelation=TRUE\r\n"
    "bDetailTexture=FALSE\r\nAdapter=AMD%Radeon(TM)%Graphics\r\n\r\n"
    "[Sound]\r\nSound=TRUE\r\nmusic=FALSE\r\nMusicVol=0.5\r\nSoundVol=1.5\r\nAmbVol=-3\r\n";
}

SYN_TEST(EngineConfig, ParsesRealisticFile)
{
    const EngineConfig config = ReadEngineConfig(IniFile::Parse(kSampleIni));
    SYN_CHECK_EQ(config.language, std::string("Philippines"));
    SYN_CHECK_EQ(config.screenWidth, 1600);
    SYN_CHECK_EQ(config.screenHeight, 900);
    SYN_CHECK_EQ(config.renderBits, 32);
    SYN_CHECK(!config.fullScreen);
    SYN_CHECK_EQ(config.gamma, 1.2);
    SYN_CHECK_EQ(config.dynamicLight, 2);
    SYN_CHECK_EQ(config.shadowDetail, 1);
    SYN_CHECK_EQ(config.seeDistance, 3);
    SYN_CHECK_EQ(config.textureDetail, 2);
    SYN_CHECK(config.mouseAcceleration);
    SYN_CHECK(!config.detailTexture);
    SYN_CHECK_EQ(config.adapter, std::string("AMD Radeon(TM) Graphics"));
    SYN_CHECK(config.soundEnabled);
    SYN_CHECK(!config.musicEnabled);
    SYN_CHECK_EQ(config.musicVolume, 0.5);
    SYN_CHECK_EQ(config.soundVolume, 1.0);
    SYN_CHECK_EQ(config.ambientVolume, 0.0);
}

SYN_TEST(EngineConfig, EmptyIniGivesDefaults)
{
    const EngineConfig config = ReadEngineConfig(IniFile::Parse(""));
    const EngineConfig defaults;
    SYN_CHECK_EQ(config.language, defaults.language);
    SYN_CHECK_EQ(config.screenWidth, 1280);
    SYN_CHECK_EQ(config.screenHeight, 720);
    SYN_CHECK_EQ(config.renderBits, 32);
    SYN_CHECK(!config.fullScreen);
    SYN_CHECK_EQ(config.gamma, 1.0);
    SYN_CHECK_EQ(config.dynamicLight, 3);
    SYN_CHECK(config.mouseAcceleration);
    SYN_CHECK(config.detailTexture);
    SYN_CHECK(config.adapter.empty());
    SYN_CHECK(config.soundEnabled);
    SYN_CHECK(config.musicEnabled);
    SYN_CHECK_EQ(config.musicVolume, 0.7);
    SYN_CHECK_EQ(config.soundVolume, 0.8);
    SYN_CHECK_EQ(config.ambientVolume, 0.7);
}

SYN_TEST(EngineConfig, WriteEngineConfigRoundTripsNativeKeys)
{
    const std::filesystem::path iniPath = ctx.TempDir() / "R3Engine_roundtrip.ini";
    EngineConfig out{};
    out.musicVolume = 0.4;
    out.soundVolume = 0.9;
    out.ambientVolume = 0.6;
    out.gamma = 1.5;
    out.bboShasi = true;
    out.dynamicLight = 2;
    out.shadowDetail = 1;
    SYN_REQUIRE(WriteEngineConfig(iniPath, out));

    const auto loadedIni = IniFile::Load(iniPath);
    SYN_REQUIRE(loadedIni);
    const EngineConfig in = ReadEngineConfig(loadedIni.Value());
    SYN_CHECK_EQ(in.musicVolume, 0.4);
    SYN_CHECK_EQ(in.soundVolume, 0.9);
    SYN_CHECK_EQ(in.ambientVolume, 0.6);
    SYN_CHECK_EQ(in.gamma, 1.5);
    SYN_CHECK(in.bboShasi);
    SYN_CHECK_EQ(in.dynamicLight, 2);
    SYN_CHECK_EQ(in.shadowDetail, 1);

    const auto lang = ResolveLanguagePack("Philippines");
    SYN_REQUIRE(lang.has_value());
    SYN_CHECK_EQ(lang->nationCode, std::uint16_t(6));
    SYN_CHECK_EQ(lang->folderTag, std::string_view("en-ph"));
}

SYN_TEST(MacroConfig, WriteAndLoadMacroConfigRoundTripsSlotsAndAutoPotion)
{
    const std::filesystem::path macroPath = ctx.TempDir() / "System" / "MacroConfig.ini";
    MacroConfig out{};
    out.autoPotion.enabled = true;
    out.autoPotion.hpThresholdPct = 65;
    out.autoPotion.fpThresholdPct = 40;
    out.autoPotion.spThresholdPct = 25;
    out.slots[0] = MacroSlotConfig{MacroSlotKind::SkillOrBuff, 101u, 15u, ""};
    out.slots[1] = MacroSlotConfig{MacroSlotKind::Chat, 0u, 30u, "/sell Ore"};
    out.slots[9] = MacroSlotConfig{MacroSlotKind::Potion, 7u, 2u, ""};

    SYN_REQUIRE(WriteMacroConfigFile(macroPath, out));
    const auto loaded = LoadMacroConfigFile(macroPath);
    SYN_REQUIRE(loaded);
    const MacroConfig& in = loaded.Value();
    SYN_CHECK(in.autoPotion.enabled);
    SYN_CHECK_EQ(in.autoPotion.hpThresholdPct, std::uint8_t(65));
    SYN_CHECK_EQ(in.autoPotion.fpThresholdPct, std::uint8_t(40));
    SYN_CHECK_EQ(in.autoPotion.spThresholdPct, std::uint8_t(25));
    SYN_CHECK(in.slots[0].kind == MacroSlotKind::SkillOrBuff);
    SYN_CHECK_EQ(in.slots[0].abilityId, std::uint16_t(101));
    SYN_CHECK_EQ(in.slots[0].intervalSec, std::uint8_t(15));
    SYN_CHECK(in.slots[1].kind == MacroSlotKind::Chat);
    SYN_CHECK_EQ(in.slots[1].chatCommand, std::string("/sell Ore"));
    SYN_CHECK(in.slots[9].kind == MacroSlotKind::Potion);
    SYN_CHECK_EQ(in.slots[9].abilityId, std::uint16_t(7));
}

SYN_TEST(EngineConfig, ScreenSizeAppliesOnlyWhenBothPositive)
{
    const EngineConfig zero = ReadEngineConfig(IniFile::Parse("[RenderState]\nScreenXSize=800\nScreenYSize=0\n"));
    SYN_CHECK_EQ(zero.screenWidth, 1280);
    SYN_CHECK_EQ(zero.screenHeight, 720);
    const EngineConfig negative = ReadEngineConfig(IniFile::Parse("[RenderState]\nScreenXSize=-5\nScreenYSize=600\n"));
    SYN_CHECK_EQ(negative.screenWidth, 1280);
    SYN_CHECK_EQ(negative.screenHeight, 720);
    const EngineConfig onlyOne = ReadEngineConfig(IniFile::Parse("[RenderState]\nScreenXSize=800\n"));
    SYN_CHECK_EQ(onlyOne.screenWidth, 1280);
    SYN_CHECK_EQ(onlyOne.screenHeight, 720);
    const EngineConfig onlyY = ReadEngineConfig(IniFile::Parse("[RenderState]\nScreenYSize=600\n"));
    SYN_CHECK_EQ(onlyY.screenWidth, 1280);
    SYN_CHECK_EQ(onlyY.screenHeight, 720);
    const EngineConfig both = ReadEngineConfig(IniFile::Parse("[RenderState]\nScreenXSize=800\nScreenYSize=600\n"));
    SYN_CHECK_EQ(both.screenWidth, 800);
    SYN_CHECK_EQ(both.screenHeight, 600);
}

SYN_TEST(EngineConfig, LiveR3EngineIniInvariants)
{
    SYN_REQUIRE_ASSETS(ctx);
    const auto ini = IniFile::Load(*ctx.AssetRoot() / "R3Engine.ini");
    SYN_REQUIRE(ini);
    const EngineConfig config = ReadEngineConfig(ini.Value());
    SYN_CHECK(config.screenWidth > 0 && config.screenHeight > 0);
    SYN_CHECK(config.musicVolume >= 0.0 && config.musicVolume <= 1.0);
    SYN_CHECK(config.soundVolume >= 0.0 && config.soundVolume <= 1.0);
    SYN_CHECK(config.ambientVolume >= 0.0 && config.ambientVolume <= 1.0);
    SYN_CHECK(!config.language.empty());
}
