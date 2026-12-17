/**
 * SYNAPTIX CLIENT - CATEGORIZED SYMBOLS
 * Kategori: UI (User Interface)
 */

#pragma once

// Universal Icon Blitters (lowest-level rendering)
// IDA Name: sub_5FF490 — unclipped icon blitter (Inventory, Equip, Tooltips)
#define RVA_ICON_BLIT 0x005FF490
#define RVA_CGUIITEM_DRAW RVA_ICON_BLIT

// IDA Name: sub_5FF630 — clipped icon blitter (Shop, Trunk, Trade, Mail)
#define RVA_ICON_BLIT_CLIPPED 0x005FF630

// IDA Name: sub_5FF9C0 — rotated icon blitter (drag cursor / rotate preview - NOT hooked)
#define RVA_ICON_BLIT_ROTATED 0x005FF9C0

// CGUIItem::Draw overloads
// IDA Name: sub_5F5200 — CGUIItem::Draw(void) -> calls sub_5FF490
#define RVA_CGUIITEM_DRAW_UNCLIPPED 0x005F5200
#define RVA_CGUIITEMSLOT_DRAW RVA_CGUIITEM_DRAW_UNCLIPPED

// IDA Name: sub_5F53D0 — CGUIItem::Draw(RECT&) -> calls sub_5FF630
#define RVA_CGUIITEM_DRAW_CLIPPED 0x005F53D0

// Universal Seeds & Binders
// IDA Name: sub_40A820 — CItem::SetVisual(CItem* this, CGUIItem* visual)
// Primary universal binder for Inventory, Equip, Belt, Trade, Tooltips
#define RVA_CITEM_SET_VISUAL 0x0040A820

// IDA Name: sub_6477B0 — CGUIItem::SetGrade(CGUIItem* this, BYTE grade)
// Native grade setter for Shop (sub_66AFF0), Mail (sub_7230A0/sub_725010), Ore (sub_71AE60/sub_71B510)
#define RVA_CGUIITEM_SET_GRADE 0x006477B0

// IDA Name: sub_672860 — CGUITrunkItemBoard::SetSlot (Trunk / Bank slot populator)
#define RVA_TRUNK_SET_SLOT 0x00672860

// IDA Name: sub_67D420 — CGUIVendingMachineWindow::UpdateItemInfo (NPC Store slot populator)
#define RVA_STORE_UPDATE_ITEM 0x0067D420

// sub_5F5CA0: CGUISocket::SetItem(CGUIItem* template)
// Attaches child CGUIItem to a CGUISocket frame (Shop/Trunk/Trade slots)
#define RVA_CGUIITEMSLOT_SET_FROM_TEMPLATE 0x005F5CA0

// IDA Name: sub_5F48E0 — CGUIItem::SetData(CGUIItem* src)
// Field-by-field copy between CGUIItem instances (propagates grade at +108)
#define RVA_CGUIITEMSLOT_SETITEM 0x005F48E0

// Clears a slot widget (empties it). IDA Name: sub_5F5590 — sets model (+88) and icon (+92) = -1.
#define RVA_CGUIITEMSLOT_CLEAR 0x005F5590

// [Aether] CGUIItem::~CGUIItem (IDA sub_5F45D0 @ RF_Online_415.bin.c:399100).
//          Called whenever a CGUIItem is destroyed (heap delete or container teardown).
#define RVA_CGUIITEM_DTOR 0x005F45D0

// Legacy: CItem::GetVisual — IDA sub_40A850: int __thiscall(this=CItem) { return this[149]; }
#define RVA_CITEM_GET_VISUAL 0x0040A850

// Renderer Dasar (DirectX Wrapper)
#define RVA_DRAW_SPRITE_4V_INTERNAL 0x008BB4E0
#define RVA_GRADE_COLOR_SETTER 0x005FB5D0

// Fungsi inisialisasi visual sebelum tooltip ditampilkan
// #define RVA_TOOLTIP_TOGGLE          0x0060C3B0
#define RVA_TOOLTIP_IS_ACTIVE 0x0060C7B0
#define RVA_TOOLTIP_PREPARER 0x00628100

// Universal tooltip content dispatcher. IDA Name: sub_4241E0 —
// signature: void __cdecl(a1=item, a2=windowIndex, a3=withComparison).
// ONE call builds the content for EVERY tooltip window (main + comparison) and
// for EVERY item type, routing to per-type builders (sub_628100, sub_62D650, …)
// which each call sub_625100(N) to select the engine window index and then
// GetGradeColor to set that window's name color. Scoping our grade capture
// around THIS function therefore covers all windows/types in one place — the
// only correct place (the individual preparers are too narrow; the comparison
// window uses different builders).
#define RVA_TOOLTIP_CONTENT_DISPATCH 0x004241E0

// Engine's per-window tooltip index (IDA byte_27C0CFC). A per-type builder sets
// this via sub_625100(N) to the window it's building, then GetGradeColor stores
// that window's color/grade — the SAME source the (always-correct) item-name
// color uses. Reading this BYTE while inside the content dispatch lets us key
// captured grade by the engine's own window index → no fast-hover drift.
#define ADDR_TOOLTIP_WINDOW_INDEX 0x027C0CFC

// Loop per-frame penggambaran tooltip
// IDA Name: sub_60C8B0
#define RVA_TOOLTIP_RENDER_LOOP 0x0060C8B0

// [Aether] sub_60C3B0 is CGUITooltip::SetTalicSockets (NOT tooltip show/hide).
//          Actual hide/clear-all function is sub_60C700 (RF_Online_415.bin.c:411290),
//          and per-window buffer reset is sub_625100 (RF_Online_415.bin.c:423516).
#define RVA_TOOLTIP_TOGGLE 0x0060C3B0
#define RVA_TOOLTIP_CLEAR_ALL 0x0060C700
#define RVA_TOOLTIP_INIT_BUFFER 0x00625100

// Prosedur penggambaran label "Wearing/Equipped" di tooltip komparasi
// IDA Name: sub_60DAA0
#define RVA_EQUIPPED_LABEL_PROC 0x0060DAA0

// CRecord::GetGrade — native grade reader (sub_4205D0)
// Returns the grade BYTE from record[152] (matching sub_5F6680 palette 0..10)
#define RVA_RECORD_GET_GRADE 0x004205D0

// CItemData::GetEquipLevel — usable level requirement (sub_462D30, previously misnamed GET_GRADE)
#define RVA_CITEMDATA_GET_EQUIP_LEVEL 0x00462D30
#define RVA_CITEMDATA_GET_GRADE 0x00462D30 // Deprecated alias kept for backwards compatibility

// CItemData::GetModel — returns the packed model from CItemData (sub_4154E0)
// Called RIGHT before sub_5F46B0 stores model at visual[92].
// Hooking this gives exact model → grade matching for shop items.
#define RVA_CITEMDATA_GET_MODEL 0x004154E0

// Native grade color resolver
// IDA Name: sub_5F6680
#define RVA_GET_GRADE_COLOR 0x005F6680

// Native board item grade reader & set-item grade matchers (RF_Online_415.bin)
// IDA Name: sub_462B50 — char __thiscall CBoardItem::GetItemGrade(this)
#define RVA_GET_BOARD_ITEM_GRADE 0x00462B50

// IDA Name: sub_462B90 — BOOL __thiscall CBoardItem::IsSetItemGrade(this)
#define RVA_IS_SET_ITEM_GRADE 0x00462B90

// IDA Name: sub_443F00 — int __thiscall SetEffect::MatchRace(this, unsigned char race)
#define RVA_SET_EFFECT_MATCH_RACE 0x00443F00

// IDA Name: sub_443EA0 — BOOL __thiscall SetEffect::MatchRaceAndGrade(this, unsigned char race, char grade)
#define RVA_SET_EFFECT_MATCH_GRADE 0x00443EA0

// Fungsi primitive render kotak (D3D/Engine)
// IDA Name: sub_8B9700
#define RVA_DRAW_RECT 0x008B9700

// Fungsi primitive render teks (D3D/Engine)
// IDA Name: sub_8AE590
#define RVA_TEXT_OUT_PROC 0x008AE590

// Setter warna bingkai jendela UI
// IDA Name: sub_632800
#define RVA_SET_BORDER_COLOR 0x00632800

// Native UI Z-order container & cursor draw boundaries (RF_Online_415.bin.c)
// IDA Name: sub_5E6A20 — int __thiscall CGUIContainer::Draw(void* this, int a2)
#define RVA_CGUICONTAINER_DRAW 0x005E6A20

// IDA Name: sub_5E6AB0 — int __thiscall CGUIContainer::Draw(void* this, RECT* pClip, int a3)
#define RVA_CGUICONTAINER_DRAW_CLIPPED 0x005E6AB0

// IDA Name: sub_5FC650 — int __thiscall CGUIMouse::Draw(void* this, int a2)
#define RVA_CGUIMOUSE_DRAW 0x005FC650

// NPC dialogue button action dispatcher (sub_4613A0) & CGUINpcSelectWindow* global
#define RVA_NPC_SELECT_ACTION 0x004613A0
#define ADDR_NPC_SELECT_WINDOW 0x027BBA78

// Client slash-command chat dispatcher (sub_438CE0: int __thiscall(void* this, char* Str))
#define RVA_CHAT_COMMAND_DISPATCH 0x00438CE0
