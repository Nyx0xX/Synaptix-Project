#pragma once

#include "net/ControlPlaneCodec.h"
#include "net/PacketCodecs.h"
#include "world/RpgSystems.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::world
{
struct ActiveMountInfo
{
    std::uint32_t characterSerial = 0;
    bool equipped = false;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint64_t durability = 0;
    std::uint32_t upgrade = 0;
    float speedMultiplier = 1.35f;
};

struct ItemLockEntryRuntime
{
    std::uint8_t storageType = 0;
    std::uint8_t slotIndex = 0;
    std::uint8_t lockState = 0; // 0=Unlocked, 1=Locked, 2=Unlocking
    std::uint32_t remainingSec = 0;
    std::uint32_t itemSerial = 0;
};

struct DiscordPresenceState
{
    std::string appId;
    std::string details;
    std::string stateText;
    std::uint16_t mapIndex = 0;
    std::uint8_t level = 1;
    std::uint8_t raceCode = 0;
};

// Unified runtime state for all SynaptixGuard server & client mods (SYN-01..13, SYX-01..08).
class SynaptixMods
{
public:
    SynaptixMods();

    // Control-plane (port 10005) handlers
    void ApplyControlPlaneFrame(const net::ControlPlaneFrame& frame);
    [[nodiscard]] bool IsModEnabled(std::string_view modName, bool defaultValue = true) const;
    [[nodiscard]] std::uint8_t MaxStackSize() const noexcept { return maxStackSize_; }
    [[nodiscard]] std::uint64_t MoneyLimitDalant() const noexcept { return moneyLimitDalant_; }
    [[nodiscard]] float CameraMaxDistance() const noexcept { return cameraMaxDistance_; }
    [[nodiscard]] bool HideLootNames() const noexcept { return hideLootNames_; }
    void SetHideLootNames(bool hide) noexcept { hideLootNames_ = hide; }
    [[nodiscard]] std::int32_t MapCount() const noexcept { return mapCount_; }
    [[nodiscard]] const DiscordPresenceState& DiscordRpc() const noexcept { return discord_; }
    [[nodiscard]] const std::vector<net::CreditEntry>& Credits() const noexcept { return credits_; }
    [[nodiscard]] const std::vector<net::AnimusRankEntry>& AnimusRanks() const noexcept { return animusRanks_; }
    [[nodiscard]] const std::array<std::string, 6>& LobbyTexts() const noexcept { return lobbyTexts_; }

    // In-band mod handlers: MountSystem [250,16], ItemLock [85,17], ClassEvolution, MasterSkillForce
    void ApplyMountState(const net::MountStateEvent& ev, std::uint32_t localSerial);
    [[nodiscard]] const ActiveMountInfo* FindMount(std::uint32_t charSerial) const noexcept;
    [[nodiscard]] bool IsLocalMounted() const noexcept { return localMount_.equipped; }
    [[nodiscard]] const ActiveMountInfo& LocalMount() const noexcept { return localMount_; }

    void ApplyItemLockState(const net::ItemLockStateEvent& ev, RpgSystems* rpg);
    void ApplyItemLockError(const net::ItemLockErrorEvent& ev) noexcept { lastLockErrorId_ = ev.stringId; }
    [[nodiscard]] std::uint32_t LastItemLockErrorId() const noexcept { return lastLockErrorId_; }
    [[nodiscard]] bool IsSlotLocked(std::uint8_t storageType, std::uint8_t slotIndex) const noexcept;
    [[nodiscard]] const std::vector<ItemLockEntryRuntime>& ItemLocks() const noexcept { return itemLocks_; }

    void SetPingMs(std::uint32_t pingMs) noexcept { pingMs_ = pingMs; }
    [[nodiscard]] std::uint32_t PingMs() const noexcept { return pingMs_; }
    void SetDiscordPresenceContext(std::uint16_t mapIndex, std::uint8_t level, std::uint8_t raceCode,
                                    std::string_view mapName);
    void SetWatermark(std::string_view text) { watermark_.assign(text); }
    [[nodiscard]] const std::string& Watermark() const noexcept { return watermark_; }

    void Step(float dtSeconds, RpgSystems* rpg = nullptr);

private:
    std::uint8_t maxStackSize_ = 255;
    std::uint64_t moneyLimitDalant_ = 4000000000ull;
    float cameraMaxDistance_ = 500.0f;
    bool hideLootNames_ = false;
    std::string hideLootReplacement_ = "Loot";
    std::int32_t mapCount_ = 37;
    std::uint32_t pingMs_ = 12;
    std::string watermark_ = "SYNAPTIX x64";
    std::array<std::string, 6> lobbyTexts_{"Reforged Faith Online", "Episode 1: Ether of Heaven",
                                           "A covenant above Novus.", "START", "CREDITS", "EXIT"};
    std::unordered_map<std::string, bool> modToggles_;
    std::vector<net::CreditEntry> credits_;
    std::vector<net::AnimusRankEntry> animusRanks_;
    DiscordPresenceState discord_{};

    std::unordered_map<std::uint32_t, ActiveMountInfo> mountsBySerial_;
    ActiveMountInfo localMount_{};
    std::vector<ItemLockEntryRuntime> itemLocks_;
    std::uint32_t lastLockErrorId_ = 0;
    float lockTickAccumSec_ = 0.0f;
};
} // namespace synaptix::world
