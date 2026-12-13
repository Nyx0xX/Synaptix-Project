#pragma once

#include "core/IniFile.h"
#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace synaptix::core
{
inline constexpr std::size_t kMacroSlotCount = 10; // F1..F10

enum class MacroSlotKind : std::uint8_t
{
    Empty = 0,
    SkillOrBuff = 1, // CMacroBehaviorProcessor
    Chat = 2,        // CMacroChattingProcessor
    Potion = 3       // CMacroPotionProcessor
};

struct MacroSlotConfig
{
    MacroSlotKind kind = MacroSlotKind::Empty;
    std::uint16_t abilityId = 0;
    std::uint8_t intervalSec = 0;
    std::string chatCommand;
};

struct MacroAutoPotionConfig
{
    bool enabled = false;
    std::uint8_t hpThresholdPct = 50;
    std::uint8_t fpThresholdPct = 30;
    std::uint8_t spThresholdPct = 20;
};

// Persistent macro configuration stored in System/MacroConfig.ini.
struct MacroConfig
{
    std::array<MacroSlotConfig, kMacroSlotCount> slots{};
    MacroAutoPotionConfig autoPotion{};
};

[[nodiscard]] MacroConfig ReadMacroConfig(const IniFile& ini);
[[nodiscard]] Result<MacroConfig> LoadMacroConfigFile(const std::filesystem::path& path);
[[nodiscard]] Result<void> WriteMacroConfigFile(const std::filesystem::path& path, const MacroConfig& config);
} // namespace synaptix::core
