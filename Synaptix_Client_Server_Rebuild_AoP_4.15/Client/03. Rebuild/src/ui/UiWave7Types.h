#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::ui
{
// 16-state minimap radar taxonomy (RF_Online_415.bin.c sub_453760; state 16 suppresses stealthed blips).
enum class MinimapRadarBlipKind : std::uint8_t
{
    None = 0,
    LocalPlayer = 1,
    AllyPlayer = 2,
    EnemyPlayer = 3,
    PartyMember = 4,
    GuildMember = 5,
    Monster = 6,
    BossMonster = 7,
    Npc = 8,
    MerchantNpc = 9,
    Portal = 10,
    GuardTower = 11,
    Trap = 12,
    UnmannedMiner = 13,
    ControlChip = 14,
    HolyKeeper = 15,
    StealthedSuppressed = 16
};

struct MinimapBlipUi
{
    float worldX = 0.0f;
    float worldZ = 0.0f;
    MinimapRadarBlipKind kind = MinimapRadarBlipKind::AllyPlayer;
    std::string label;
    std::uint32_t serial = 0;
};

struct NameplateStyleArgB
{
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct ActiveBuffIconUi
{
    std::uint16_t effectId = 0;
    std::uint32_t iconIndex = 0;
    float remainingSec = 0.0f;
    bool isDebuff = false;
    std::string name;
};

struct TargetMobDetailUi
{
    std::string raceName;
    std::string gradeName;
    std::string elementalWeakness;
    std::vector<std::string> activeDebuffs;
};

struct GuildEmblemUi
{
    std::uint16_t bgShape = 0;
    std::uint16_t fgShape = 0;
    std::uint32_t bgColor = 0xFF2855A0u;
    std::uint32_t fgColor = 0xFFF5D040u;
    bool valid = false;
};

struct LoadingScreenUi
{
    bool active = false;
    std::string mapTitle;
    float progress01 = 0.0f;
    std::string tipText;
};

struct Wave7OptionsUi
{
    float gamma = 1.0f;
    std::uint8_t shadowDetail = 2;
    std::uint8_t weatherFogLod = 2;
    float uiScale = 1.0f;
    bool blockWhisper = false;
    bool blockTrade = false;
    bool blockParty = false;
    bool blockGuild = false;
};

struct Wave7HudSnapshotExt
{
    std::span<const MinimapBlipUi> minimapBlips;
    std::span<const ActiveBuffIconUi> activeBuffs;
    TargetMobDetailUi targetMobDetail{};
    GuildEmblemUi guildEmblem{};
    std::uint8_t pvpGrade = 0;
    LoadingScreenUi loading{};
    std::span<const std::string> creditsLines;
    bool showCredits = false;
    Wave7OptionsUi optionsExt{};
};
} // namespace synaptix::ui
