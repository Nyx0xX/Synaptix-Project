/**
 * SYNAPTIX CLIENT - CATEGORIZED SYMBOLS
 * Kategori: LOGIC (Item Data & Logic)
 */

#pragma once

// Konsumsi grade byte untuk menghasilkan D3DCOLOR
// IDA Name: sub_5F6680
#define RVA_GET_GRADE_COLOR 0x005F6680

// Pengolah inisialisasi baris data item pada UI list
// IDA Name: sub_67D420
#define RVA_UPDATE_ITEM_INFO 0x0067D420

// ─────────────────────────────────────────────────────────────────────────────
// CONFIRMED (border-grade-icon RE): item record + equipped-item access.
// Item RECORD layout (offsets verified against the EDF parser .strs):
//   +72  Model (DWORD)     +76  Icon (DWORD)     +88  Type/category (BYTE)
//   +152 Grade (DWORD; valid for category 1..10)  +172 LvLim (NOT grade)
// CItem -> record is at CItem+16.
// ─────────────────────────────────────────────────────────────────────────────

// CPlayer::GetCItem — __thiscall(this=player, slotType) -> CItem* for an
// equipped equipment slot (slotType 0..9). IDA Name: sub_450B80.
#define RVA_PLAYER_GET_CITEM 0x00450B80

// Local player object pointer (CMyCharacter*). Deref once to get the player.
#define ADDR_LOCAL_PLAYER 0x027BB9A0

// Board manager accessor — __thiscall(mgr, idx) -> board. IDA Name: sub_4F8FA0.
// Used with idx=1 to reach the equipped-items board (accessories + bullets).
#define RVA_GET_BOARD 0x004F8FA0

// Equipped-item board slot getter — __thiscall(board, slot) -> CItem*.
// IDA Name: sub_472390. Board slots: 8/9=ring, 10/11=amulet, 12..14=bullet.
#define RVA_GET_EQUIP_CITEM 0x00472390

// Inventory board SetItem — __thiscall(this, page, slot, visual).
// IDA Name: sub_63DA80. Populates a slot widget in the inventory grid.
// Widget pointer = this + 11520*page + 324 + 1092*slot + 600.
// Hooking this gives us (page, slot) → we can read grade from the board and
// bind it to the exact widget pointer that OnSlotDraw will later draw.
#define RVA_INVENTORY_SET_ITEM 0x0063DA80

// Shop page render (sub_66BA10). Called when NPC Shop loads/changes page.
// Iterates 20 shop slots, calls sub_5F5CA0 for each.
// Hooking this lets us read grade per shop slot after population.
#define RVA_SHOP_PAGE_RENDER 0x0066BA10

// Shop add item (sub_66AFF0). Called when an item is added to NPC Shop.
// Parameters: this=shopWindow, a2=itemData (a2[0]=itemCode, a2[4]=model,
// a2[8]=icon) Hooking this lets us capture item code → grade from CItemDataMgr.
#define RVA_SHOP_ADD_ITEM 0x0066AFF0

// Inventory board item accessor — __thiscall(board, bag, slot) -> wrapper*.
// IDA Name: sub_4F6650. Returns a wrapper object; real CItem = wrapper[146]
// (+584).
#define RVA_BOARD_GET_ITEM 0x004F6650

// ─────────────────────────────────────────────────────────────────────────────
// CONFIRMED (border-grade-icon RE): ItemBelt (QuickSlot badge ring) window.
//   ItemBelt window is sub_608490; belt refresh = sub_60BD60
//   (RVA_ITEMBELT_REFRESH). sub_60BD60(_BYTE *this, _BYTE *a2, unsigned __int8
//   a3) — called when a belt badge slot changes; populates ring-item slot
//   widgets via sub_5F48E0. Belt window singleton: dword_27BBA28 (stored at
//   ADDR_ITEMBELT_WINDOW).
#define RVA_ITEMBELT_REFRESH 0x0060BD60
#define ADDR_ITEMBELT_WINDOW 0x0027BBA28

// ─────────────────────────────────────────────────────────────────────────────
// CONFIRMED (border-grade-icon RE): LinkWindow (belt grid / CLinkBoard).
//   CLinkBoard = 50-slot grid (5 rows × 10 cols, 38x38 widgets) for "linking"
//   items to the belt. Item-linked slots draw a ring icon on the minimap badge.
//   CLinkBoard is at dword_27BBA28 (same as ADDR_ITEMBELT_WINDOW, +20 is the
//   contained CGUILinkWindow). CGUILinkWindow primary vtable at +0 = 0x00AB019C
//   (= VT_LINK_WINDOW; 0x00AB017C is its +140 secondary interface vtable).
//
//   SLOT WIDGET LAYOUT (CGUILinkWindow):
//     Widget at (row, col) = CLinkBoard + 20 + 324 + 11520*row + 600 + 1092*col
//                          = CLinkBoard + 944 + 11520*row + 1092*col
//     where CLinkBoard + 20 = CGUILinkWindow (offset 5 in _DWORD*)
//     324 = CGUILinkWindow + 324 = bag/section base
//     600 = slot widget base offset within a bag section
//     1092 = stride per column
//     11520 = stride per row (bag section)
//
//   sub_4FBC60 = CLinkBoard::SetSlot(row, col, CItem*). The 3rd param is a
//   CBoardObject (board wrapper, vtable 0x00A9D00C), NOT a raw CItem. To get
//   the real CItem: CBoardObject + 584 = CItem*. (PROVEN by log — reading
//   citem+16 directly returned NO RECORD because citem was the wrapper.)

// Global board manager instance (passed to RVA_GET_BOARD).
#define ADDR_BOARD_MANAGER 0x028A0128

// Packet handler for character data update (belt items set via sub_450E00).
// IDA Name: sub_557ED0. Called when server sends belt item assignment.
// Case 1 in switch calls sub_450E00(player, slotIndex) to set belt CItem.
#define RVA_CHAR_UPDATE_HANDLER 0x00557ED0

// CLinkBoard::SetSlot — populates a specific belt grid slot (row, col) with
// CItem. IDA Name: sub_4FBC60. __thiscall(this=CLinkBoard, row, col, CItem*).
// 3rd param (citem) is CBoardObject (vtable 0x00A9D00C). Real CItem at +584.
// Hooking this gives us direct access to the real CItem for grade reading.
// Slot widget address = CLinkBoard + 944 + 11520*row + 1092*col
#define RVA_BELT_SET_SLOT 0x004FBC60

// CGUILinkWindow slot accessor — __thiscall(this, row, col) -> slot widget.
// IDA Name: sub_63C450. Returns this + 11520*row + 1092*col + 924.
#define RVA_BELT_SLOT_ACCESSOR 0x0063C450

// CLinkBoard vtable address (for detecting belt grid in hooks).
#define ADDR_CLINKBOARD_VTABLE 0x00A9F72C

// CGUILinkWindow primary vtable address at +0 (ctor sub_63C150 / dtor sub_63C490).
// (0x00AB017C was the +140 secondary interface vtable, not offset +0.)
#define VT_LINK_WINDOW 0x00AB019C

// CBoardObject (board entry wrapper) vtable. Used in trade/shop/belt board
// entries. The real CItem pointer is stored at CBoardObject + 584.
#define VT_BOARD_OBJECT 0x00A9D00C
#define VT_CNORMAL_ITEM 0x00A99EA4
#define VT_CITEM        0x00A9A260
#define VT_CBASE_ITEM   0x00A9A17C
#define VT_CSFITEM      0x00A9A034 // Skill / Force item object (CSFItem)

// CCharacterDataMgr singleton address. Holds Item.edf and Store.edf tables.
// Item type table: *(DWORD*)(ADDR + 12*type) = pointer to array of entries.
#define ADDR_CHARACTER_DATA_MGR 0x027BB9D0

// Get item count from a type table. __thiscall(this=tablePtr) -> int count.
// IDA: sub_438CC0 — returns *(int*)this.
#define RVA_TABLE_GET_COUNT 0x00438CC0

// Get entry pointer from a type table by index.
// __thiscall(this=tablePtr, index) -> void* entry.
// IDA: sub_5CD8C0.
#define RVA_TABLE_GET_ENTRY 0x005CD8C0

// Shop item processor — sub_4B4F70.
// __thiscall(this=shopWindow, a2=row?, a3=col?, a4=CItem*).
// Calls a4->vtable[38] for record, reads grade from record+152.
// RVA: 0x004B4F70
#define RVA_SHOP_ITEM_PROCESSOR 0x004B4F70
#define RVA_SHOP_ITEM_PROCESSOR2 0x004B89E0
