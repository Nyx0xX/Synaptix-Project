#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::ui
{
// CGUIRadarMap nuclear bomb marker (sub_6D4060 .c:497511).
struct NuclearBombMarkerUi
{
    bool active = false;
    float worldX = 0.0f;
    float worldZ = 0.0f;
    float mapNormX = 0.0f;
    float mapNormY = 0.0f;
    std::string coordLabel; // "%2d %2d"
};

// CUnitItem MAU tuning/store slot display (sub_468C80 / sub_469100 / sub_4687B0).
struct MauTuningSlotUi
{
    std::uint8_t slotIndex = 0; // 0..5 part, 40..41 weapon/ammo
    std::uint32_t iconIndex = 0;
    std::string name;
    std::uint32_t durability = 0;
    std::uint32_t ammoCount = 0;
    std::uint32_t priceDalant = 0;
};

// CCashShopBoard 3-slot coupon deduction (sub_4A6CF0 / sub_4A6F90).
struct CashCouponSlotUi
{
    bool isPercent = false;
    std::uint32_t value = 0; // fixed cash or percent (0..100)
    std::uint8_t lockedBagSlot = 0xFFu;
};

// CGUITransportShipWindow & CGUITransShipRoute (sub_75B350 / sub_6CA9B0).
struct TransportShipRouteUi
{
    std::uint8_t raceCode = 0;
    std::string routeName;
    std::uint32_t departureIntervalMs = 60000u;
};

struct ShipRouteWaypointUi
{
    float x = 0.0f;
    float y = 0.0f;
};

// CObserverModeBoard (sub_4E9700 / sub_4E9450 / sub_4E9640 / sub_4E9570).
struct ObserverEntryUi
{
    std::uint32_t serial = 0;
    std::uint8_t type = 0;
    std::string name;
};

// CEventBoard (sub_497D60 / sub_493B50).
struct EventQueueItemUi
{
    std::uint32_t eventId = 0;
    std::uint8_t flag = 0;
    std::string label;
};

// PatriarchTaxDistributionContainer (sub_730690).
struct PatriarchTaxShareUi
{
    std::uint8_t tier = 0;
    std::string roleName;
    std::uint32_t shareDalant = 0;
};

// Wave 11 Tooltip descriptor (sub_41F150 / sub_424800 / sub_421860 / sub_422240 / sub_4201E0 / sub_4215E0 / sub_4245A0 / sub_41F000).
struct Wave11TooltipInput
{
    std::uint8_t mode = 0; // 0=Buy, 1=Sell, 2=Repair, 3=Cash
    std::string itemName;
    std::string prefixTag;
    std::uint32_t price = 0;
    std::uint32_t durability = 0;
    std::uint32_t maxDurability = 1;
    std::uint32_t ammo = 0;
    std::array<std::int16_t, 4> elemResists{}; // Fire, Water, Terra, Wind
};

struct Wave11HudSnapshotExt
{
    NuclearBombMarkerUi nuclearMarker{};
    std::span<const MauTuningSlotUi> mauTuningSlots;
    std::span<const TransportShipRouteUi> shipRoutes;
    std::span<const ObserverEntryUi> observers;
    std::span<const EventQueueItemUi> eventQueue;
};

// Quest objective map/spawn marker filter (sub_5E1440 .c:389077).
struct QuestMapMarkerEntry
{
    std::uint32_t questId = 0;
    std::uint32_t mapId = 0;
    float worldX = 0.0f;
    float worldZ = 0.0f;
};

[[nodiscard]] std::vector<QuestMapMarkerEntry> FilterQuestMarkersByMap(std::span<const QuestMapMarkerEntry> markers,
                                                                       std::uint32_t mapId);

// CGUITransShipRoute signed bearing angle (-180..180 deg relative to north (0,-1)) (sub_6CBEA0 .c:493930).
[[nodiscard]] double ComputeShipRouteBearingDeg(float x0, float y0, float x1, float y1) noexcept;

// GUI::PatriarchTaxDistributionContainer 5-slot guild tax distribution adder (sub_730470 .c:538060).
struct PatriarchTaxDistState
{
    std::array<std::string, 5> guildNames{};
    std::array<std::uint8_t, 5> rates{};
    std::uint8_t activeSlot = 0;
    std::uint8_t remainingPoolPct = 100;
};

struct PatriarchTaxAddResult
{
    bool added = false;
    std::uint32_t errorCode = 0; // 0xD33 duplicate guild, 0xD32 insufficient pool
};

[[nodiscard]] PatriarchTaxAddResult AddPatriarchTaxDistributionGuild(PatriarchTaxDistState& state,
                                                                     std::string_view guildName);
} // namespace synaptix::ui
