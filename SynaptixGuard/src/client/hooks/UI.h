#pragma once
/**
 * SYNAPTIX - UIHooks (Shared Hook Dispatcher)
 *
 * Masalah: MinHook tidak bisa hook address yang sama dua kali.
 * Solusi: Satu hook per address, subscriber mendaftar callback.
 *
 * Cara pakai:
 *   Hooks::UI::SlotDraw::Subscribe([](void* pSlot, int a2) { ... });
 *   Hooks::UI::MapChange::Subscribe([]() { ... });
 *
 * Hooks yang tersedia:
 *   SlotDraw  — 0x005F5200 (CGUIItemSlot::Draw, per-frame per slot)
 *   MapChange — 0x0042AB20 (MoveToPortal_Request, saat player masuk portal)
 */

#include "core/Globals.h"
#include <functional>
#include <vector>

namespace Hooks {
namespace UI {

// ── SlotDraw ─────────────────────────────────────────────────────────────────
namespace SlotDraw {
    using Callback = std::function<void(void* pSlot, int a2)>;
    void Subscribe(Callback cb);
    void Init();
    bool IsInSlotDraw();
    void* GetActiveSlot();
}

// ── CItemSetVisual ──────────────────────────────────────────────────────────
// Hook of CItem::SetVisual (sub_40A820). Universal binder for Inventory,
// Equipment, Belt, Trade, Tooltips, Cash Shop.
// Passes (item, visual); visual may be nullptr when unbinding.
namespace CItemSetVisual {
    using Callback = std::function<void(void* pItem, void* pVisual)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── NativeSetGrade ──────────────────────────────────────────────────────────
// Hook of CGUIItem::SetGrade (sub_6477B0). Native grade setter for Shop
// (sub_66AFF0), Mail (sub_7230A0/sub_725010), Ore/Miner (sub_71AE60/sub_71B510).
// Passes (visual, grade).
namespace NativeSetGrade {
    using Callback = std::function<void(void* pVisual, unsigned char grade)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── TrunkSetSlot ────────────────────────────────────────────────────────────
// Hook of CGUITrunkItemBoard::SetSlot (sub_672860). Trunk / Bank slot populator.
// Enables the 4.55-style adaptor hook to seed trunk visuals from Board 5.
// ── StoreUpdateSlot ────────────────────────────────────────────────────────
// Hook of CGUIVendingMachineWindow::UpdateItemInfo (sub_67D420).
// NPC Store item slot populator.
// Passes (visual, grade).
namespace StoreUpdateSlot {
    using Callback = std::function<void(void* pVisual, unsigned char grade)>;
    void Subscribe(Callback cb);
    void Init();
}

namespace TrunkSetSlot {
    using Callback = std::function<void(void* pBoard, unsigned char tab, unsigned char slot, unsigned int model, unsigned int icon, unsigned char count, int flag)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── IconBlit ────────────────────────────────────────────────────────────────
// Hook of universal icon blitters: sub_5FF490 (unclipped) and sub_5FF630 (clipped).
// Called when any item icon is actually rendered on screen.
// pClippedRect is nullptr for unclipped, or pointer to RECT {left,top,right,bottom} for clipped.
namespace IconBlit {
    using Callback = std::function<void(void* pWidget, const RECT* pClippedRect, bool isClipped)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── LayerFlush ──────────────────────────────────────────────────────────────
// Hooks of native UI container and cursor draw boundaries:
//   CGUIContainer::Draw (0x005E6A20, 0x005E6AB0) — flushes before and after original
//   CGUIMouse::Draw (0x005FC650)                 — flushes before original
namespace LayerFlush {
    using Callback = std::function<void()>;
    void Subscribe(Callback cb);
    void Init();
}

// ── SetSlotItem ──────────────────────────────────────────────────────────────
// Fires when a slot widget is populated from another CGUIItem instance (sub_5F48E0 CGUIItem::SetData).
// Propagates grade between CGUIItem instances.
namespace SetSlotItem {
    using Callback = std::function<void(void* pSlot, void* pSrcVisual)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── GetVisual (Legacy) ──────────────────────────────────────────────────────
namespace GetVisual {
    using Callback = std::function<void(void* pCItem, void* pReturnedVisual)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── MapChange ────────────────────────────────────────────────────────────────
namespace MapChange {
    using Callback = std::function<void(int enterMap, int exitMap)>;
    void Subscribe(Callback cb);
    void Init();
}

// ── ClearSlot ────────────────────────────────────────────────────────────────
// Fires when a slot widget is emptied (sub_5F5590 — sets model to -1).
// Subscribers should remove any stale grade binding for this slot pointer.
namespace ClearSlot {
    using Callback = std::function<void(void* pSlot)>;
    void Subscribe(Callback cb);
    void Init();
}

// [Aether] Bugfix Visual Cache Pointer Reuse:
// Fires when a CGUIItem instance is destroyed (sub_5F45D0) so stale heap
// pointers are purged before allocator reuse.
namespace DestroySlot {
    using Callback = std::function<void(void* pSlot)>;
    void Subscribe(Callback cb);
    void Init();
}

// -- ChatCommand -------------------------------------------------------------
// Single shared hook of sub_438CE0 (0x00438CE0: int __thiscall(void*, char*)).
// Subscribers return true if they handled the slash command (swallows chat).
namespace ChatCommand {
    using Callback = std::function<bool(const char* line)>;
    void Subscribe(Callback cb);
    void Init();
}

} // namespace UI
} // namespace Hooks
