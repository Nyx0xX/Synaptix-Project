#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::ui
{
// Packed item/skill ID (a2 >> 28) -> .spr icon sheet page & (col, row) resolver (sub_747400).
struct PackedIconCellUi
{
    std::uint8_t sheetPage = 0;
    std::uint8_t col = 0;
    std::uint8_t row = 0;
    std::uint32_t cellIndex = 0;
    bool valid = false;
};

// CChatBubble overhead chat bubble w/ channel-specific ARGB colors (1..0x22) & 6000ms TTL (sub_44CB40).
struct ChatBubbleUi
{
    std::uint32_t entitySerial = 0;
    std::uint8_t channel = 1; // 1..0x22
    std::uint8_t actorState = 0; // 0=stand, 1=combat/sit, 2=mount/unit
    float remainingMs = 6000.0f; // 0x1770
    std::string text;
};

// CTargetBoard target nameplate, HP bar ratio, race/grade icon & buff/debuff icons (sub_523B10).
struct TargetBoardStateUi
{
    bool valid = false;
    std::uint32_t serial = 0;
    std::string name;
    float hpRatio = 1.0f;
    std::uint8_t raceCode = 0;
    std::uint8_t pvpGrade = 0;
    std::vector<std::uint16_t> buffEffectIds;
};

enum class NpcServiceCategory : std::uint8_t
{
    None = 0,
    Shop = 1,
    OreProcessing = 2,
    TrunkBank = 3,
    Guild = 4,
    ClassChange = 5,
    UnitGarage = 6,
    UtsAuction = 7,
    Dungeon = 8,
    Patriarch = 9,
    Quest = 10,
    Portal = 11
};

// CNpc 150+ service action code router (sub_4613A0).
struct NpcServiceRouteResult
{
    bool handled = false;
    NpcServiceCategory category = NpcServiceCategory::None;
    std::uint16_t actionCode = 0;
    std::uint8_t windowAction = 0;
};

// CBoardManager layout & 0x400..0x520 / 0x1200 message router (sub_4F7160 / sub_4F87A0 / sub_5391F0 / sub_5382B0).
struct BoardManagerMsgResult
{
    bool handled = false;
    std::uint16_t msgId = 0;
    std::uint8_t targetBoardId = 0;
    bool openRequested = false;
};

enum class ItemBoardOpKind : std::uint8_t
{
    None = 0,
    MoveInBag = 1,
    EquipFromBag = 2,
    UnequipToBag = 3,
    SplitStack = 4,
    OpenBox = 5,
    TransferToTrunk = 6,
    TransferFromTrunk = 7,
    StageToTrade = 8,
    SellToShop = 9
};

// CItemBoard drag-drop / split / box-open / trunk-transfer router (sub_474630..sub_4761A0).
struct ItemBoardActionResult
{
    bool allowed = false;
    ItemBoardOpKind op = ItemBoardOpKind::None;
    std::uint8_t srcBoard = 0;
    std::uint8_t dstBoard = 0;
    std::uint8_t srcSlot = 0;
    std::uint8_t dstSlot = 0;
    std::uint16_t splitQty = 0;
};

// CGUIItemUpgradeWindow bag scan & eligible material matching (sub_5EF3B0 / sub_5EE8D0).
struct UpgradeMaterialScanResult
{
    bool eligible = false;
    std::vector<std::uint8_t> talicBagSlots;
    std::vector<std::uint8_t> gemBagSlots;
    std::uint32_t feeDalant = 0;
};

// CCashShopBoard purchase cart/gift/currency validation (sub_4A70E0).
struct CashShopCartValidation
{
    bool valid = false;
    std::uint64_t totalCashCost = 0;
    bool isGift = false;
    std::string failReason;
};

// CShopTradeBoard item tooltip/price/tax/currency display & buy/sell cart preview (sub_4B6CB0 / sub_4B75D0).
struct ShopTradeCartPreview
{
    std::uint64_t subtotalDalant = 0;
    std::uint64_t taxDalant = 0;
    std::uint64_t totalDalant = 0;
    std::uint8_t taxRatePct = 0;
    std::string summaryLine;
};

// CVendingMachineBoard vending item detail/tax/seller tooltip formatting (sub_4BF040).
struct VendingBoardTooltipUi
{
    std::string title;
    std::string sellerLine;
    std::string priceTaxLine;
};

// CEventItemCombineBoard multi-slot combine eligibility & output preview (sub_471250).
struct EventCombinePreviewUi
{
    bool eligible = false;
    std::uint32_t requiredSlots = 0;
    std::uint32_t feeDalant = 0;
    std::string outputLabel;
};

// CMacroSystem chat/macro/hotkey command parser (sub_5A4A30: B0, F1, F2, S1..S3, "[%s] %s").
struct MacroCommandParseResult
{
    bool valid = false;
    std::string prefixTag; // "B0", "F1", "F2", "S1".."S3"
    std::uint8_t channel = 1;
    std::string formattedLine;
};

// Network Delay debug HUD (sub_544980).
struct NetworkDelayHudUi
{
    bool visible = false;
    std::uint32_t pingMs = 0;
    std::uint32_t sendBytesPerSec = 0;
    std::uint32_t recvBytesPerSec = 0;
};

// CQBI_Manager UI target resolver (sub_424D20).
struct QbiTargetPointUi
{
    bool found = false;
    std::uint16_t targetId = 0;
    float centerX = 0.0f;
    float centerY = 0.0f;
};

struct Wave9HudSnapshotExt
{
    std::span<const ChatBubbleUi> chatBubbles;
    TargetBoardStateUi targetBoard{};
    NetworkDelayHudUi netDelay{};
    std::uint16_t activeQbiTargetId = 0xFFFFu;
};
} // namespace synaptix::ui
