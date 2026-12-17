#include "mods/BorderGradeIcon.h"
#include "core/FlatDwordMap.h"
#include "core/SafeRead.h"
#include "mods/BorderGradeTooltip.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include "addresses/Logic.h"
#include "addresses/UI.h"
#include "addresses/Window.h"
#include "hooks/UI.h"
#include "mods/GradeVisuals.h"
#include <windows.h>

namespace Mods {
namespace BorderGradeIcon {

typedef int(__thiscall* tGetBoard)(void* pMgr, unsigned char idx);
typedef int(__thiscall* tGetBoardItem)(void* pBoard, unsigned char bag, unsigned char slot);
typedef char(__thiscall* tGetItemGrade)(void* pThis);

// ── Grade Store & Data Types ──────────────────────────────────────────────
struct GradeEntry {
    BYTE  grade; // 0..11
    DWORD model; // snapshot of visual+88
    DWORD icon;  // snapshot of visual+92
};

static Core::FlatDwordMap<GradeEntry> g_visualGrade(1024); // visual (CGUIItem*) -> GradeEntry
static Core::FlatDwordMap<DWORD>      g_visualItem(1024);  // visual (CGUIItem*) -> item (CItem*)
static Core::FlatDwordMap<DWORD>      g_itemVisual(1024);  // item (CItem*) -> visual
static constexpr size_t kMaxEntries    = 16384;
static constexpr bool   kDrawGradeZero = true; // Equipment grade 0 (polos) gets blue-lavender border (0xFFC8D9FF)

// Extract equipment grade from live CItem* or CBoardObject*:
// In RF Online 4.15:
// - If obj is CBoardObject (vtable 0x00A9D00C): *(void**)(obj + 584) is CItem*.
// - In CItem (vtable 0x00A9A260 etc.): *(void**)(citem + 16) is CRecord* (sub_404B70 / sub_41EFB0).
// - In CRecord: *(BYTE*)(pRecord + 152) is the native grade (sub_4205D0).
// Returns 1..11 for graded equipment (Type-B, Type-C, Relic, Leon, Infernal, Mythic, etc.), or 0 otherwise.
// [Aether] Distinguish a destroyed/dangling CItem (returns false) from a valid
// live item with Grade 0 (returns true, outGrade = 0). Prevents temporary stack
// CBoardObjects (e.g. Auction/Search 0x0040A820) from shadowing g_visualGrade.
// Caller callbacks in hooks/UI.cpp already wrap execution in SEH; avoid redundant inner __try/__except.
static bool TryGetEquipmentGrade(void* item, BYTE& outGrade) {
    outGrade = 0;
    if (!item) return false;
    if (SafeRead::IsBad(item, 20)) return false;

    DWORD vt = *(DWORD*)item;
    // Destroyed CResObject (0x00A99FBC set by sub_75EB10 during ~CItemObject)
    if (vt == 0x00A99FBC) return false;

    // If the object itself is CSFItem (Skill/Force item, 0x00A9A034), it has no equipment grade!
    if (vt == VT_CSFITEM) return true;

    void* pCItem = item;

    // CBoardObject wrapper (vtable 0x00A9D00C / 0x00A9A1CC). Its real CItem* is at +584.
    if (!SafeRead::IsBad(item, 588)) {
        if (vt == VT_BOARD_OBJECT || vt == 0x00A9A1CC) {
            pCItem = *(void**)((BYTE*)item + 584);
            // Destroyed CItemObject zeroes +584 in sub_46D530
            if (!pCItem) return false;
        }
    }

    // Fallback: If pCItem + 16 is not a valid CRecord, but item + 584 points to a valid CItem
    if (!pCItem || SafeRead::IsBad(pCItem, 20)) return false;
    if (*(DWORD*)pCItem == VT_CSFITEM) return true;

    void* pRecord = *(void**)((BYTE*)pCItem + 16);
    if ((!pRecord || SafeRead::IsBad(pRecord, 153)) && !SafeRead::IsBad(item, 588)) {
        void* inner = *(void**)((BYTE*)item + 584);
        if (inner && !SafeRead::IsBad(inner, 20)) {
            pCItem = inner;
            if (*(DWORD*)pCItem == VT_CSFITEM) return true;
            pRecord = *(void**)((BYTE*)pCItem + 16);
        }
    }

    if (!pRecord || SafeRead::IsBad(pRecord, 153)) return false;

    // Native 4.15 Equipment Check (IDA sub_4632C0):
    // In Item.edf, only tables 1..10 are equipment:
    // 1..5: Armor, 6: Weapon, 7: Shield, 8: Cloak, 9: Ring, 10: Amulet.
    // Non-equipment items (11: Bullet, 13: Potion, 16: Ore, etc.) never have equipment grades and must return 0.
    BYTE tableCode = *(BYTE*)((BYTE*)pRecord + 88);
    if (tableCode < 1 || tableCode > 10) {
        return true;
    }

    // Native 4.15 Grade getter: sub_4205D0 -> pRecord[152]
    BYTE g = *(BYTE*)((BYTE*)pRecord + 152);
    outGrade = Mods::GradeVisuals::IsValidDisplayGrade(g) ? g : 0;
    return true;
}

static int GetEquipmentGrade(void* item) {
    BYTE g = 0;
    return TryGetEquipmentGrade(item, g) ? (int)g : 0;
}

// Check if widget 'w' belongs to Skill / Force UI.
// In RF Online 4.15, Skill and Force skills are non-equipment abilities and must
// ALWAYS render with Grade 0 border (blue-lavender 0xFFC8D9FF), never picking up
// equipment grades (1..11).
static bool IsSkillOrForceWidget(void* w) {
    if (!w) return false;
    __try {
        if (SafeRead::IsBad(w, 4)) return false;

        // 1. Skill / Force row list item:
        // In CGUISkillForceBoard, each row object (vtable 0x00AB43EC = VT_SF_ROW)
        // embeds its CGUIItem icon widget at offset +228.
        if (!SafeRead::IsBad((BYTE*)w - 228, 4)) {
            DWORD rowVt = *(DWORD*)((BYTE*)w - 228);
            if (rowVt == VT_SF_ROW) {
                return true;
            }
        }

        // 2. Top Queue / Quick slots in CGUISkillForceQueue:
        // CGUISkillForceQueue has vtables: 0x00AB42D4, 0x00AB42B0, 0x00AB42B8, 0x00AB42C0, 0x00AB42C8.
        // The 5 fixed slots are at queue + 592, 1712, 3136, 4256, 5376.
        static const int kQueueOffsets[] = { 592, 1712, 3136, 4256, 5376 };
        for (int off : kQueueOffsets) {
            BYTE* pQ = (BYTE*)w - off;
            if (!SafeRead::IsBad(pQ, 4)) {
                DWORD qVt = *(DWORD*)pQ;
                if (qVt == VT_SKILL_FORCE_QUEUE || qVt == 0x00AB42B0 || qVt == 0x00AB42B8 ||
                    qVt == 0x00AB42C0 || qVt == 0x00AB42C8) {
                    return true;
                }
            }
        }

        return false;
    } __except (1) {
        return false;
    }
}

// [Aether] Pure SEH helper (no C++ objects) so callers with iterators stay clean under MSVC.
static bool IsVisualSlotPopulated(void* vis) {
    if (!vis) return false;
    __try {
        if (SafeRead::IsBad(vis, 112)) return false;
        return *(DWORD*)vis == VT_GUI_ITEM && *(DWORD*)((BYTE*)vis + 92) != 0xFFFFFFFF;
    } __except (1) {
        return false;
    }
}

static void UnlinkVisualItem(DWORD visualKey) {
    DWORD itemPtr = 0;
    if (g_visualItem.TryGet(visualKey, itemPtr)) {
        DWORD revVis = 0;
        if (g_itemVisual.TryGet(itemPtr, revVis) && revVis == visualKey) {
            g_itemVisual.Erase(itemPtr);
        }
        g_visualItem.Erase(visualKey);
    }
}

static void EraseVisual(void* visual) {
    if (visual) {
        DWORD v = (DWORD)visual;
        g_visualGrade.Erase(v);
        // [Aether] Bugfix Visual Cache Pointer Reuse:
        // Also clear reverse item->visual entry when it still points to this slot.
        UnlinkVisualItem(v);
    }
}

static void StoreEntry(void* visual, BYTE g) {
    if (!visual) return;
    DWORD v = (DWORD)visual;
    if (g > Mods::GradeVisuals::kMaxDisplayGrade) {
        EraseVisual(visual);
        return;
    }
    if (g_visualGrade.Size() >= kMaxEntries) {
        // [Aether] Only reset snapshot cache on overflow; keep live g_visualItem/g_itemVisual intact.
        g_visualGrade.Clear();
    }
    if (!SafeRead::IsBad(visual, 112)) {
        DWORD m = *(DWORD*)((BYTE*)visual + 88);
        DWORD i = *(DWORD*)((BYTE*)visual + 92);
        g_visualGrade.InsertOrAssign(v, GradeEntry{ g, m, i });
        // [Aether] Bugfix Reverse Mapping Overhead: remove native visual+108 memory mutation
    }
}

// ── Draw-Time Validation (design §9.3) ─────────────────────────────────────
// Invoked from Hooks::UI::IconBlit which already wraps callbacks in SEH.
static bool ResolveGrade(void* w, BYTE& outGrade) {
    if (!w) return false;
    if (SafeRead::IsBad(w, 112)) return false;
    if (*(DWORD*)w != VT_GUI_ITEM) return false; // 0x00AAD774: must be CGUIItem

    // [Aether] Bugfix Empty Slot Detection:
    // Engine CGUIItem::IsEmpty (sub_504A20) checks only +92 (icon == -1).
    // Shops (sub_66AFF0) leave +88 (model) as -1, and valid skills/first items can have icon == 0.
    DWORD model = *(DWORD*)((BYTE*)w + 88);
    DWORD icon  = *(DWORD*)((BYTE*)w + 92);
    if (icon == 0xFFFFFFFF) return false;

    // 0. Tooltip Internal Icon Check
    // Menjamin preview icon di dalam tooltip window 0 (hover) maupun 1 (comparison)
    // terwarnai sinkron dengan grade tooltip window tersebut, kecuali 7 slot talic kecil.
    if (Mods::BorderGradeTooltip::g_InTooltipScope) {
        if (Mods::BorderGradeTooltip::IsTooltipTalicSlotWidget(w))
            return false;
        unsigned char tipGrade = Mods::BorderGradeTooltip::GetActiveTooltipGrade();
        if (tipGrade <= Mods::GradeVisuals::kMaxDisplayGrade) {
            outGrade = tipGrade;
            return true;
        }
    }

    // Stage G Rev4: Check g_visualGrade BEFORE TryGetEquipmentGrade (saves 4-6 SafeRead probes per icon blit).
    // Strict model + icon check guarantees recycled slot pointers cannot serve stale grades.
    if (const GradeEntry* e = g_visualGrade.Find((DWORD)w)) {
        if (e->model == model && e->icon == icon) {
            outGrade = Mods::GradeVisuals::IsValidDisplayGrade(e->grade) ? e->grade : 0;
            return true;
        }
    }

    // 2. Fallback: Live CItem* inspection when g_visualGrade missed or model/icon changed.
    DWORD liveItemPtr = 0;
    if (g_visualItem.TryGet((DWORD)w, liveItemPtr) && liveItemPtr) {
        BYTE liveGrade = 0;
        if (TryGetEquipmentGrade((void*)liveItemPtr, liveGrade)) {
            if (g_visualGrade.Size() < kMaxEntries) {
                g_visualGrade.InsertOrAssign((DWORD)w, GradeEntry{ liveGrade, model, icon });
            }
            outGrade = liveGrade;
            return true;
        }
        // [Aether] Drop dead/destroyed CItem* (e.g. temporary stack CBoardObject)
        UnlinkVisualItem((DWORD)w);
    }

    // 3. Harga Mati: Item grade 0, non grade (Potion, Tambang, Ore), non item (Skill, Force, Buff, Debuff, Potion buff/debuff)
    // Semuanya otomatis menggunakan Grade 0 (biru lavender 0xFFC8D9FF).
    outGrade = 0;
    return true;
}

// ── Callbacks ─────────────────────────────────────────────────────────────

// 1. Universal Binder Seed: CItem::SetVisual (0x0040A820)
// Inventory, Equipment, Belt, Trade (own & partner), Tooltip preview
static void OnSetVisual(void* item, void* visual) {
    if (!item) return;
    DWORD itemPtr = (DWORD)item;
    DWORD prevVisual = 0;
    g_itemVisual.TryGet(itemPtr, prevVisual);

    // [Aether] Bugfix Visual Cache Pointer Reuse + CLinkBoard compatibility:
    // Purge old visual slot binding only if the previous widget is now empty or unreadable.
    // CLinkBoard::Add (sub_4EEC50) re-calls CItem::SetVisual(invItem, beltSlot) while invSlot still displays it.
    if (prevVisual && prevVisual != (DWORD)visual && !IsVisualSlotPopulated((void*)prevVisual)) {
        EraseVisual((void*)prevVisual);
    }

    if (!visual) {
        g_itemVisual.Erase(itemPtr);
    } else {
        if (IsSkillOrForceWidget(visual)) {
            g_visualItem.Erase((DWORD)visual);
            g_itemVisual.Erase(itemPtr);
            StoreEntry(visual, 0);
            return;
        }

        g_itemVisual.InsertOrAssign(itemPtr, (DWORD)visual);
        g_visualItem.InsertOrAssign((DWORD)visual, itemPtr);

        int g = GetEquipmentGrade(item);
        if (g >= 1 && g <= static_cast<int>(Mods::GradeVisuals::kMaxDisplayGrade)) {
            StoreEntry(visual, static_cast<BYTE>(g));
        } else {
            StoreEntry(visual, 0);
        }
    }
}

// 2. Native Setter Seed: CGUIItem::SetGrade (0x006477B0)
// Shop (sub_66AFF0), Mail (sub_7230A0/sub_725010), Ore/Miner (sub_71AE60/sub_71B510)
static void OnNativeSetGrade(void* visual, unsigned char grade) {
    if (IsSkillOrForceWidget(visual)) {
        g_visualItem.Erase((DWORD)visual);
        StoreEntry(visual, 0);
        return;
    }
    if (Mods::GradeVisuals::IsValidDisplayGrade(grade)) {
        StoreEntry(visual, grade);
    } else {
        StoreEntry(visual, 0);
    }
}

// 3. Trunk Adaptor Hook: CGUITrunkItemBoard::SetSlot (0x00672860)
// Mirrors 4.55 sub_6A07B0: seeds trunk visual from Board 5
// Invoked from Hooks::UI::TrunkSetSlot which already wraps callbacks in SEH.
static void OnTrunkSetSlot(void* board, unsigned char tab, unsigned char slot, unsigned int model, unsigned int icon, unsigned char count, int flag) {
    if (!board) return;
    // Compute visual address inside CGUITrunkItemBoard (stride 1092, tab stride 21840, base 1976)
    void* visual = (void*)((BYTE*)board + 21840 * tab + 1092 * slot + 1976);
    void* pBoardMgr = (void*)ADDR_BOARD_MANAGER;
    if (!pBoardMgr || SafeRead::IsBad(pBoardMgr, 4)) return;

    tGetBoard fnGetBoard = (tGetBoard)RVA_GET_BOARD;
    tGetBoardItem fnGetBoardItem = (tGetBoardItem)RVA_BOARD_GET_ITEM;

    void* pBoard5 = (void*)fnGetBoard(pBoardMgr, 5); // Trunk Board = 5
    if (!pBoard5 || SafeRead::IsBad(pBoard5, 4)) return;

    void* citem = (void*)fnGetBoardItem(pBoard5, tab, slot);
    if (citem) {
        int g = GetEquipmentGrade(citem);
        if (g >= 1 && g <= static_cast<int>(Mods::GradeVisuals::kMaxDisplayGrade)) {
            StoreEntry(visual, static_cast<BYTE>(g));
        } else {
            StoreEntry(visual, 0);
        }
        g_visualItem.InsertOrAssign((DWORD)visual, (DWORD)citem);
    } else {
        EraseVisual(visual);
    }
}

// 4. Store Adaptor Hook: CGUIVendingMachineWindow::UpdateItemInfo (0x0067D420)
// NPC Store / Vending Machine slot populator
static void OnStoreUpdateSlot(void* visual, unsigned char grade) {
    if (Mods::GradeVisuals::IsValidDisplayGrade(grade)) {
        StoreEntry(visual, grade);
    } else {
        StoreEntry(visual, 0);
    }
}

// 5. Propagate: CGUIItem::SetData (0x005F48E0)
// Clones / copies visual from src to dest
static void OnSetData(void* dest, void* src) {
    if (!dest) return;
    if (IsSkillOrForceWidget(dest)) {
        g_visualItem.Erase((DWORD)dest);
        StoreEntry(dest, 0);
        return;
    }
    BYTE grade = 0;
    bool hasItem = false;
    if (src) {
        DWORD srcItem = 0;
        if (g_visualItem.TryGet((DWORD)src, srcItem) && srcItem) {
            g_visualItem.InsertOrAssign((DWORD)dest, srcItem);
            hasItem = true;
            int g = GetEquipmentGrade((void*)srcItem);
            grade = (g >= 1 && g <= static_cast<int>(Mods::GradeVisuals::kMaxDisplayGrade))
                        ? static_cast<BYTE>(g)
                        : 0;
        } else if (const GradeEntry* ge = g_visualGrade.Find((DWORD)src)) {
            grade = ge->grade;
        }
    }
    // [Aether] Bugfix Visual Cache Pointer Reuse:
    // Purge stale g_visualItem mapping on dest if overwritten by non-item src/null.
    if (!hasItem) {
        g_visualItem.Erase((DWORD)dest);
    }
    StoreEntry(dest, grade);
}

// 5. Erase: CGUIItem::Clear (0x005F5590)
static void OnClear(void* slot) {
    EraseVisual(slot);
}

// 6. Map Change cleanup (sub_4FA1A0)
// [Aether] sub_4FA1A0 fires on login arrival (Scene:ArrivedMap -> sub_556110), resurrect,
// recall, and portal, and only closes popup windows — Inventory/Equip/Belt stay alive.
// Prune only dead/empty slots instead of wiping all live persistent bindings to Grade 0.
static void OnMapChange(int, int) {
    g_visualGrade.EraseIf([](uint32_t visKey, const GradeEntry&) {
        if (!IsVisualSlotPopulated((void*)visKey)) {
            UnlinkVisualItem(visKey);
            return true;
        }
        return false;
    });

    g_visualItem.EraseIf([](uint32_t visKey, DWORD itemPtr) {
        BYTE dummyGrade = 0;
        if (!IsVisualSlotPopulated((void*)visKey) ||
            !TryGetEquipmentGrade((void*)itemPtr, dummyGrade)) {
            DWORD revVis = 0;
            if (g_itemVisual.TryGet(itemPtr, revVis) && revVis == visKey) {
                g_itemVisual.Erase(itemPtr);
            }
            return true;
        }
        return false;
    });
}

// 7. Draw: IconBlit (0x005FF490 and 0x005FF630)
static void OnIconBlit(void* widget, const RECT* pClippedRect, bool isClipped) {
    // [Aether] Bugfix ControlPlane Shadowing / Dynamic Toggle:
    // Gate rendering on live ::g_bEnableBorderGradeIcon so runtime ModConfig updates take effect immediately.
    if (!g_bEnableBorderGradeIcon || !widget) return;
    if (SafeRead::IsBad(widget, 20)) return;

    const RECT* clipRect = nullptr;
    if (isClipped && pClippedRect) {
        if (pClippedRect->right <= pClippedRect->left ||
            pClippedRect->bottom <= pClippedRect->top) {
            return;
        }
        clipRect = pClippedRect;
    }

    // Always read full widget bounds (+4, +8 = x, y; +12, +16 = WIDTH, HEIGHT)
    // so GradeVisuals performs true CPU quad clipping against clipRect without fake cut edges.
    const int x = *(int*)((BYTE*)widget + 4);
    const int y = *(int*)((BYTE*)widget + 8);
    const int w = *(int*)((BYTE*)widget + 12);
    const int h = *(int*)((BYTE*)widget + 16);

    // Filter slot ukuran valid (mengizinkan icon mini 16x16 seperti Buff/Debuff & Potion Buff)
    if (w <= 1 || h <= 1) return;

    BYTE g = 0;
    if (!ResolveGrade(widget, g)) return;

    Mods::GradeVisuals::Get().QueueBorder(x, y, w, h, g, clipRect);
}

// ── Public Interface ──────────────────────────────────────────────────────

void OnEndScene() {
    Mods::GradeVisuals::Get().FlushBorders();
}

void Init() {
    Hooks::UI::CItemSetVisual::Subscribe(OnSetVisual);
    Hooks::UI::NativeSetGrade::Subscribe(OnNativeSetGrade);
    Hooks::UI::TrunkSetSlot::Subscribe(OnTrunkSetSlot);
    Hooks::UI::StoreUpdateSlot::Subscribe(OnStoreUpdateSlot);
    Hooks::UI::SetSlotItem::Subscribe(OnSetData);
    Hooks::UI::ClearSlot::Subscribe(OnClear);
    // [Aether] Bugfix Visual Cache Pointer Reuse: purge freed CGUIItem* entries on destructor
    Hooks::UI::DestroySlot::Subscribe(OnClear);
    Hooks::UI::MapChange::Subscribe(OnMapChange);
    Hooks::UI::IconBlit::Subscribe(OnIconBlit);
    Hooks::UI::LayerFlush::Subscribe([]() { Mods::GradeVisuals::Get().FlushBorders(); });

    // Core::Log("[BorderGradeIcon] Initialized 4.55-style universal grade border system.\n");
}

void RecordTooltipSlot(void* pSlot, int windowIndex) {
    // Tooltip previews are now automatically seeded via CItem::SetVisual (0x40A820)
}

void FlushTooltipBorders(bool paint) {
    if (paint) {
        Mods::GradeVisuals::Get().FlushBorders();
    }
}

} // namespace BorderGradeIcon
} // namespace Mods
