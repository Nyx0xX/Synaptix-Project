#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::ui
{
// Rich-text <font color=#RRGGBB>...</font> span (RF_Online_415.bin.c sub_62F560).
struct TooltipColorSpan
{
    std::string text;
    float r = 0.92f;
    float g = 0.94f;
    float b = 0.98f;
    float a = 1.0f;
};

struct SkillForceTooltipInput
{
    std::uint16_t abilityId = 0;
    std::string name;
    std::uint8_t masteryTier = 1;
    std::uint8_t level = 1;
    std::uint16_t fpCost = 0;
    std::uint16_t spCost = 0;
    float castTimeSec = 0.0f;
    float cooldownSec = 0.0f;
    float rangeMeters = 0.0f;
    std::string effectSummary;
};

struct MauUnitTooltipInput
{
    std::string frameName;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 1;
    std::uint32_t attack = 0;
    std::uint32_t defense = 0;
    std::uint32_t ammo = 0;
    std::uint32_t maxAmmo = 1;
    float boosterSec = 0.0f;
    std::uint32_t repairFeeDalant = 0;
};

struct AnimusTowerTooltipInput
{
    std::uint8_t kind = 0; // 0=Animus, 1=GuardTower, 2=Trap
    std::string name;
    std::uint8_t level = 1;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 1;
    std::uint32_t fp = 0;
    std::uint32_t maxFp = 1;
    std::uint32_t attack = 0;
    std::string deployReq;
};

// CGUIAuxiliaryEquipmentBoard (sub_63A140) HUD charm/amulet strip slot.
struct AuxiliaryEquipSlotUi
{
    std::uint8_t slotIndex = 0;
    std::uint16_t itemId = 0;
    std::uint32_t iconIndex = 0;
    float remainingSec = 0.0f;
    std::string label;
    bool active = false;
};

// CGUISkillForceQueue (sub_6901E0 / sub_68E0D0 / sub_68EB00 / sub_68F660 / sub_68FDB0).
struct SkillForceQueueEntryUi
{
    std::uint8_t slotIndex = 0;
    std::uint16_t abilityId = 0;
    std::uint32_t iconIndex = 0;
    float remainingSec = 0.0f;
    float totalSec = 1.0f;
    bool isDebuff = false;
    std::string name;
};

// CGUIInventoryWindow::RestoreBagWindowPositions (sub_64B9D0).
struct BagWindowSavedPosUi
{
    bool valid = false;
    std::uint32_t dwInven = 0;
    std::array<std::uint32_t, 5> dwInvenWindow{};
    std::array<bool, 5> bagOpen{};
    std::array<float, 5> bagX{};
    std::array<float, 5> bagY{};
};

// CGUIItemCombineResultWindow (sub_683300 / sub_684160).
struct CombineCandidateSlotUi
{
    std::uint8_t index = 0;
    std::string itemName;
    std::uint32_t feeDalant = 0;
    float successPct = 100.0f;
};

// CGUIAutoTakeItemWindow (sub_735290).
struct AutoTakeFilterUi
{
    bool normal = true;
    bool rare = true;
    bool unique = true;
    bool ore = true;
    bool potion = true;
    bool ammo = true;
};

// CGUICashSetPlusEventWindow (sub_65AA40 / sub_659980).
struct CashSetPlusEventUi
{
    bool active = false;
    std::string eventTitle;
    std::uint8_t tierCount = 3;
    std::uint8_t selectedTier = 0;
    bool claimable = false;
    std::string rewardSummary;
};

// CGUIUnitStoreWindow / CGUIUnitTuningWindow (sub_6F0DC0 / sub_6F3F40 / sub_6F38E0).
struct UnitStoreFrameUi
{
    std::uint16_t frameId = 0;
    std::string name;
    std::uint32_t priceDalant = 0;
    std::string partName;
};

// CGUIVendingItemWindow / CGUIVendingMachineWindow (sub_6777B0 / sub_67C9B0).
struct VendingItemSlotUi
{
    std::uint8_t slot = 0;
    std::string itemName;
    std::uint64_t priceDalant = 0;
};

// Patriarch* containers (sub_717DC0 / sub_719BE0 / sub_728330 / sub_72F360 / sub_727740 / sub_7270A0).
struct PatriarchConsoleUi
{
    std::array<std::uint8_t, 5> taxTiers{20u, 20u, 20u, 20u, 20u};
    std::string shoutDraft;
    std::string sanctionTarget;
    std::string nomineeName;
    std::string guildSearchQuery;
    std::uint32_t regFeeDalant = 100000u;
};

// CGUIBattleScene / CGUIMissionStateWin (sub_6EC9D0 / sub_6EBB20 / sub_6ECE40).
struct BattleMissionHudUi
{
    bool bannerActive = false;
    std::string bannerTitle;
    float bannerAlpha = 1.0f;
    bool missionActive = false;
    std::string missionTitle;
    std::uint32_t kills = 0;
    std::uint32_t targetKills = 10;
    std::uint32_t remainingSec = 0;
    std::uint16_t waveNumber = 1;
};

// CGUIQuestPanel reward preview (sub_6FD7C0).
struct QuestRewardPreviewUi
{
    bool valid = false;
    std::string questTitle;
    std::uint32_t dalantReward = 0;
    std::uint32_t goldReward = 0;
    float expPct = 0.0f;
    std::uint32_t pvpReward = 0;
    std::array<std::string, 6> rewardItems{};
};

// CGUIDailyToolIndexWindow (sub_750E10 / sub_750B60).
struct DailyToolBoxUi
{
    std::uint8_t dayIndex = 0;
    bool claimed = false;
    std::string rewardName;
    std::uint32_t iconIndex = 0;
};

struct Wave8HudSnapshotExt
{
    std::span<const AuxiliaryEquipSlotUi> auxSlots;
    std::span<const SkillForceQueueEntryUi> skillForceQueue;
    BagWindowSavedPosUi savedBagPos{};
    std::span<const CombineCandidateSlotUi> combineCandidates;
    AutoTakeFilterUi autoTakeFilter{};
    CashSetPlusEventUi cashSetPlus{};
    std::span<const UnitStoreFrameUi> unitStoreFrames;
    std::span<const VendingItemSlotUi> vendingSlots;
    PatriarchConsoleUi patriarchConsole{};
    BattleMissionHudUi battleMission{};
    QuestRewardPreviewUi questReward{};
    std::span<const DailyToolBoxUi> dailyToolBoxes;
};
} // namespace synaptix::ui
