#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::ui
{
// CKeyMapMgr default 7-category keymap & KeyMap INI loader (sub_54B510).
struct KeyMapBindingUi
{
    std::uint8_t category = 0; // 0..6 (Move, Combat, Hotbar, Window, Chat, Camera, System)
    std::string actionName;
    std::uint16_t virtualKey = 0;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
};

// UnmannedMiner::OreInventory 0x8311..0x831F & 1282/1283 ore-stack split (sub_5044F0).
struct OreStackSplitResult
{
    bool valid = false;
    std::uint16_t oreCode = 0; // 0x8311..0x831F or 1282/1283
    std::uint16_t splitQty = 0;
    std::uint16_t remainQty = 0;
};

// CGUICashShopBasketWindow (sub_65B630) & CGUICashLimitedEditionWindow (sub_65D0F0).
struct CashShopBasketEntryUi
{
    std::uint32_t productId = 0;
    std::string name;
    std::uint32_t unitCash = 0;
    std::uint16_t quantity = 1;
};

struct CashLimitedEditionUi
{
    std::uint32_t productId = 0;
    std::string name;
    std::uint32_t remainStock = 0;
    std::uint32_t maxStock = 1;
    std::uint32_t unitCash = 0;
    bool soldOut = false;
};

// CGUILinkWindow 5-tab x 10-slot (sub_63CC60).
struct LinkWindowSlotUi
{
    std::uint8_t tab = 0; // 0..4
    std::uint8_t slot = 0; // 0..9
    std::uint32_t packedId = 0;
    std::string label;
};

// CGUICharInfoBoard (sub_6362A0).
struct CharInfoBoardUi
{
    std::string name;
    std::string raceClass;
    std::uint8_t level = 1;
    std::uint32_t minAtk = 0;
    std::uint32_t maxAtk = 0;
    std::uint32_t defense = 0;
    std::uint32_t pvpPoints = 0;
    std::uint32_t contributePoints = 0;
};

// GUI::GuildFindDialogBox (sub_72DFB0).
struct GuildFindEntryUi
{
    std::uint32_t guildSerial = 0;
    std::string guildName;
    std::string masterName;
    std::uint8_t grade = 1;
    std::uint16_t memberCount = 1;
};

// CGUIItemWindow 14-tier stack split (sub_50CE30) & belt/bag item activation (sub_475510).
struct ItemStackSplitTierResult
{
    bool allowed = false;
    std::uint8_t tierIndex = 0; // 0..13
    std::uint16_t splitQty = 0;
    std::uint16_t remainQty = 0;
};

// CTradeBoard lock check (sub_4B2F80).
struct TradeBoardLockStatus
{
    bool canLock = false;
    bool canConfirm = false;
    std::string reason;
};

// CQBI_Processor<QBI_CURSOR_DATA> (sub_426990) & CQBI_Processor<QBI_UI_DATA> (sub_4260C0).
struct QbiProcessorEvalResult
{
    bool completed = false;
    std::uint16_t targetId = 0;
    std::string promptText;
};
} // namespace synaptix::ui
