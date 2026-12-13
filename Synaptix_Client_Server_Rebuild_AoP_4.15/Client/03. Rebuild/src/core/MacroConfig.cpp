#include "core/MacroConfig.h"

#include "core/Text.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <system_error>

namespace synaptix::core
{
namespace
{
std::uint8_t ClampU8(std::int64_t value, std::uint8_t lo, std::uint8_t hi) noexcept
{
    return static_cast<std::uint8_t>(std::clamp<std::int64_t>(value, lo, hi));
}
} // namespace

MacroConfig ReadMacroConfig(const IniFile& ini)
{
    MacroConfig config{};
    config.autoPotion.enabled = ini.GetBool("AutoPotion", "Enabled", config.autoPotion.enabled);
    config.autoPotion.hpThresholdPct =
        ClampU8(ini.GetInt("AutoPotion", "HpPct", config.autoPotion.hpThresholdPct), 0u, 100u);
    config.autoPotion.fpThresholdPct =
        ClampU8(ini.GetInt("AutoPotion", "FpPct", config.autoPotion.fpThresholdPct), 0u, 100u);
    config.autoPotion.spThresholdPct =
        ClampU8(ini.GetInt("AutoPotion", "SpPct", config.autoPotion.spThresholdPct), 0u, 100u);

    for (std::size_t i = 0; i < kMacroSlotCount; ++i)
    {
        const std::string section = std::format("Macro{}", i);
        const std::int64_t kindVal = ini.GetInt(section, "Kind", 0);
        if (kindVal >= 0 && kindVal <= 3)
        {
            config.slots[i].kind = static_cast<MacroSlotKind>(kindVal);
        }
        const std::int64_t abilVal = ini.GetInt(section, "AbilityId", 0);
        config.slots[i].abilityId = static_cast<std::uint16_t>(std::clamp<std::int64_t>(abilVal, 0, 65535));
        config.slots[i].intervalSec = ClampU8(ini.GetInt(section, "IntervalSec", 0), 0u, 255u);
        config.slots[i].chatCommand = ini.GetString(section, "Chat", "");
    }
    return config;
}

Result<MacroConfig> LoadMacroConfigFile(const std::filesystem::path& path)
{
    Result<IniFile> ini = IniFile::Load(path);
    if (!ini)
    {
        return ini.GetError();
    }
    return ReadMacroConfig(ini.Value());
}

Result<void> WriteMacroConfigFile(const std::filesystem::path& path, const MacroConfig& config)
{
    std::error_code ec;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    std::string text;
    text.reserve(1024);
    text += "[AutoPotion]\n";
    text += std::format("Enabled={}\n", config.autoPotion.enabled ? "TRUE" : "FALSE");
    text += std::format("HpPct={}\n", config.autoPotion.hpThresholdPct);
    text += std::format("FpPct={}\n", config.autoPotion.fpThresholdPct);
    text += std::format("SpPct={}\n\n", config.autoPotion.spThresholdPct);

    for (std::size_t i = 0; i < kMacroSlotCount; ++i)
    {
        const MacroSlotConfig& slot = config.slots[i];
        text += std::format("[Macro{}]\n", i);
        text += std::format("Kind={}\n", static_cast<unsigned>(slot.kind));
        text += std::format("AbilityId={}\n", slot.abilityId);
        text += std::format("IntervalSec={}\n", slot.intervalSec);
        text += std::format("Chat={}\n\n", slot.chatCommand);
    }

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    if (!stream)
    {
        return MakeError(std::format("cannot write macro config '{}'", WideToUtf8(path.native())));
    }
    return {};
}
} // namespace synaptix::core
