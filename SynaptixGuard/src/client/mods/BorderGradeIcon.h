#ifndef FEATURES_BORDER_GRADE_ICON_H
#define FEATURES_BORDER_GRADE_ICON_H

// ═══════════════════════════════════════════════════════════════════════════════
// Features::BorderGradeIcon — 4.55-Style Universal Grade Border System
// ═══════════════════════════════════════════════════════════════════════════════
//
// ARCHITECTURE (4.55 Parity for 4.15)
// ─────────────────────────────────────────────────────────────────────────────
//   Grade is a property bound to the item's visual object (CGUIItem).
//   The visual item renders its own border at the lowest-level icon blitters.
//   No per-window code. No layout heuristics. Zero game memory modification.
//
// SEEDS
//   1. CItemSetVisual (0x0040A820) — CItem::SetVisual
//      Universal binder for Inventory, Equipment, Belt, Trade (own + partner), Tooltips.
//   2. NativeSetGrade (0x006477B0) — CGUIItem::SetGrade
//      Native grade setter for NPC Shop, Mail (PostRead/PostWrite), Ore/Miner.
//   3. TrunkSetSlot (0x00672860) — CGUITrunkItemBoard::SetSlot
//      Adaptor hook mirroring 4.55 sub_6A07B0 to seed Trunk / Bank visuals from Board 5.
//
// PROPAGATION & LIFECYCLE
//   - SetData (0x005F48E0): CGUIItem::SetData copies grade between visual instances.
//   - ClearSlot (0x005F5590): CGUIItem::Clear erases side-table entries.
//
// RENDERING
//   - IconBlit (0x005FF490 unclipped, 0x005FF630 clipped) funnels icon draws.
//   - QueueBorder: Batches quads during frame.
//   - OnEndScene: Flushes all borders in 1 D3D StateBlock per frame.
// ═══════════════════════════════════════════════════════════════════════════════

namespace Mods {
namespace BorderGradeIcon {
    // Initialize all hooks and subscriptions. Called once at DLL attach.
    void Init();

    // Per-frame rebuild of the equipped-item map (g_equip).
    // Called from D3D EndScene hook. Populates (model, icon) -> grade for
    // GetCItem(0..9), GetEquipCItem(8..14), inventory board, and belt items.
    void OnEndScene();

    // Tooltip-icon border deferral: record a tooltip preview slot during the
    // tooltip render pass, then paint after render completes (grade finalized).
    void RecordTooltipSlot(void* pSlot, int windowIndex);
    void FlushTooltipBorders(bool paint);
}
}

namespace Features {
namespace BorderGradeIcon = Mods::BorderGradeIcon;
}

#endif