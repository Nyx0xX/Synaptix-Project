#pragma once

// =========================================================
// CLIENT WINDOW INDEXING — VTABLE & LAYOUT REFERENCE
// =========================================================
// Primary vtable addresses for GUI window classes in RF Online AoP 4.15.
// Each window's primary vtable is the FIRST one set in its constructor
// (at offset +0 of the instance). Secondary vtables at +128/+132/+136/+140
// are for sub-interfaces and NOT used for identification.
//
// USAGE: Compare *(DWORD*)instance with these constants to identify
// which window type an instance belongs to.
//
// FORMAT:
//   VT_<ClassName> = primary vtable address
//   Slot layout info in comments where known
// =========================================================

// ── INVENTORY & EQUIPMENT ─────────────────────────────────────────────────────
// CGUIInventoryBoard: Per-bag inventory page (5 bags × 20 slots)
//   Layout: slot[i] = this + 600 + 1092*i (i=0..19)
//   Field +324: bag index (0..4)
//   Board: mgrArr[1] (inventory board index 0)
#define VT_INVENTORY_BOARD      0x00AB0AE4

// CGUIEquipWindow: Equipment window (weapon/armor/shield/accessory slots)
//   Slots are 64x64 (weapon/armor) and 32x32 (accessory/bullet)
//   All slots contiguous at stride 1092
#define VT_EQUIP_WINDOW         0x00AB0B8C

// CGUIInventoryWindow: Parent container for inventory boards + equip
#define VT_INVENTORY_WINDOW     0x00AB0C34

// ── TRADE / NPC SHOP WINDOWS ──────────────────────────────────────────────────
// CGUIShopWindow: NPC item shop (buy/sell interface)
//   20 slots per page, max 10 pages
//   Primary vtable at +0
#define VT_SHOP_WINDOW          0x00AB25C0

// CGUITradeWindow: NPC trade window (weapon/tool/armor/accessory NPCs)
//   20 slots per page, multiple pages
//   Primary vtable at +0
#define VT_TRADE_WINDOW         0x00AB896C

// CGUIExchangeWindow: Player-to-player trade window
#define VT_EXCHANGE_WINDOW      0x00AB2044

// ── STORAGE / TRUNK ───────────────────────────────────────────────────────────
// CGUITrunkWindow: Bank/storage window
#define VT_TRUNK_WINDOW         0x00AB2A14

// ── CASH SHOP ─────────────────────────────────────────────────────────────────
// GUI::CashShop::CGUICashShopWindow: Premium item shop
#define VT_CASH_SHOP_WINDOW     0x00AB19DC

// ── BUFF SHOP ─────────────────────────────────────────────────────────────────
// CGUIBuffShopWindow: Buff item shop
#define VT_BUFF_SHOP_WINDOW     0x00AB16CC

// CGUIBuffGoodsListWindow: Buff goods list
#define VT_BUFF_GOODS_WINDOW    0x00AAFBA0

// ── UNIT (MAU) ────────────────────────────────────────────────────────────────
// CGUIUnitStoreWindow: MAU/Unit purchase window
#define VT_UNIT_STORE_WINDOW    0x00AB92F4

// CGUIUnitControlBoard: MAU control interface
#define VT_UNIT_CONTROL_BOARD   0x00AB0614

// ── CHARACTER INFO ────────────────────────────────────────────────────────────
// CGUICharInfoWindow: Character status/info window
#define VT_CHARINFO_WINDOW      0x00AAFE5C

// CGUIItemWindow: Item detail/info window
#define VT_ITEM_WINDOW          0x00AB0164

// ── HOTKEY / SKILL ────────────────────────────────────────────────────────────
// CGUIHotKeyBoard: Skill/item hotkey bar
#define VT_HOTKEY_BOARD         0x00AB0524

// CGUISkillWindow: Skill list and management window
#define VT_SKILL_WINDOW         0x00AB464C

// CGUIForceWindow: Force skill list and management window
#define VT_FORCE_WINDOW         0x00AB41B4

// CGUISkillForceBoard: Tab and list board for Skills and Forces
#define VT_SKILL_FORCE_BOARD    0x00AB449C

// CGUISkillForceQueue: Top 5 favorite/quick queue slots in Skill/Force window
#define VT_SKILL_FORCE_QUEUE    0x00AB42D4

// CGUISFRow: Row container widget for individual skills/forces in list
#define VT_SF_ROW               0x00AB43EC

// ── MINING / ORE ──────────────────────────────────────────────────────────────
// CGUIMiningWindow: Mining interface
#define VT_MINING_WINDOW        0x00AB0E84

// CGUIOreProcWindow: Ore processing window
#define VT_ORE_PROC_WINDOW      0x00AB2334

// ── MISC WINDOWS ──────────────────────────────────────────────────────────────
// CGUIPopWindow: Popup/notification window
#define VT_POP_WINDOW           0x00AB09DC

// CGUISelectedCharMenu: Right-click player menu
#define VT_SELECTED_CHAR_MENU   0x00AB0CDC

// CGUIClassChangeWindow: Class change interface
#define VT_CLASS_CHANGE_WINDOW  0x00AB1E44

// CGUINpcSelectWindow: NPC interaction menu
#define VT_NPC_SELECT_WINDOW    0x00AB2134

// CGUIWindow: Base window class (generic)
#define VT_GUI_WINDOW           0x00AAFB90

// ── WIDGET VTABLES ────────────────────────────────────────────────────────────
// CGUIItem: Individual item slot widget (32x32 or 64x64 icon)
#define VT_GUI_ITEM             0x00AAD774

// CGUIObject: Base GUI object (all widgets inherit from this)
#define VT_GUI_OBJECT           0x00AADF04

// ── BOARD MANAGER INDICES ─────────────────────────────────────────────────────
// Used with fnGetBoard(g_pBoardMgr, index):
//   Index 0: Base/character board
//   Index 1: Inventory board (bags 0..4, slots 0..19)
//   Index 2: Equipped items board (slots 8..14 = accessories/bullets)
//   Index 3: Race-dependent board (Bellato/Cora/Accretia)
//   Index 5: Unknown (distance-gated)
//   Index 7: Race-dependent board (alt)
//   Index 9: Trade/Shop board (NPC item trade, 20 slots per page)
//   Index 11 (0x0B): Unknown
//   Index 12 (0x0C): Unknown (distance-gated)
//   Index 13 (0x0D): Unknown (distance-gated)
//   Index 18 (0x12): Unknown (distance-gated)
//   Index 27 (0x1B): Unknown (paired with 28)
//   Index 28 (0x1C): Unknown (paired with 27)
//   Index 31 (0x1F): Unknown (distance-gated)
//   Index 33 (0x21): Unknown (distance-gated)
//   Index 36 (0x24): Unknown (distance-gated)
//   Index 37 (0x25): Unknown (distance-gated)
//   Index 43 (0x2B): Login/char select board
//   Index 53 (0x35): Unknown (distance-gated)
//
// Confirmed by runtime:
#define BOARD_IDX_INVENTORY     1
#define BOARD_IDX_EQUIPPED      2
#define BOARD_IDX_TRADE         9

