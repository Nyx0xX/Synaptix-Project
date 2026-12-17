#include "hooks/UI.h"
#include "core/SafeRead.h"
#include "core/Logger.h"
#include "addresses/UI.h"
#include "MinHook.h"
#include <cstring>
#include <mutex>
#include <vector>

namespace Hooks {
namespace UI {

// ─────────────────────────────────────────────────────────────────────────────
// SlotDraw dispatcher — 0x005F5200
// ─────────────────────────────────────────────────────────────────────────────
namespace SlotDraw {

static std::vector<Callback> g_Callbacks;

typedef int(__thiscall* tSlotDraw)(void* pThis, int a2);
static tSlotDraw oSlotDraw = nullptr;

static volatile bool g_InSlotDraw = false;
static void* g_pActiveSlot = nullptr;

bool IsInSlotDraw() {
    return g_InSlotDraw;
}

void* GetActiveSlot() {
    return g_pActiveSlot;
}

static int __fastcall hkSlotDraw(void* pThis, void* edx, int a2) {
    g_InSlotDraw = true;
    g_pActiveSlot = pThis;
    int result = oSlotDraw ? oSlotDraw(pThis, a2) : 0;
    g_pActiveSlot = nullptr;
    g_InSlotDraw = false;
    if (!pThis) return result;

    for (size_t i = 0; i < g_Callbacks.size(); ++i) {
        __try { g_Callbacks[i](pThis, a2); } __except(1) {}
    }
    return result;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CGUIITEMSLOT_DRAW, &hkSlotDraw,
                      (LPVOID*)&oSlotDraw) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUIITEMSLOT_DRAW);
    }
}

} // namespace SlotDraw

// ─────────────────────────────────────────────────────────────────────────────
// CItemSetVisual dispatcher — 0x0040A820
// int* __thiscall sub_40A820(CItem* this, CGUIItem* visual)
// ─────────────────────────────────────────────────────────────────────────────
namespace CItemSetVisual {

static std::vector<Callback> g_Callbacks;

typedef int*(__thiscall* tSetVisual)(void* item, void* visual);
static tSetVisual oSetVisual = nullptr;

static int* __fastcall hkSetVisual(void* item, void* edx, void* visual) {
    static thread_local bool s_inSetVisual = false;
    if (s_inSetVisual) return oSetVisual ? oSetVisual(item, visual) : nullptr;
    s_inSetVisual = true;

    int* ret = oSetVisual ? oSetVisual(item, visual) : nullptr;

    for (size_t i = 0; i < g_Callbacks.size(); ++i) {
        __try { g_Callbacks[i](item, visual); } __except(1) {}
    }

    s_inSetVisual = false;
    return ret;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CITEM_SET_VISUAL, &hkSetVisual,
                      (LPVOID*)&oSetVisual) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CITEM_SET_VISUAL);
    }
}

} // namespace CItemSetVisual

// ─────────────────────────────────────────────────────────────────────────────
// NativeSetGrade dispatcher — 0x006477B0
// int __thiscall sub_6477B0(CGUIItem* this, char grade)
// ─────────────────────────────────────────────────────────────────────────────
namespace NativeSetGrade {

static std::vector<Callback> g_Callbacks;

typedef int(__thiscall* tSetGrade)(void* pThis, char grade);
static tSetGrade oSetGrade = nullptr;

static int __fastcall hkSetGrade(void* pThis, void* edx, char grade) {
    int ret = oSetGrade ? oSetGrade(pThis, grade) : 0;
    if (pThis) {
        for (size_t i = 0; i < g_Callbacks.size(); ++i) {
            __try { g_Callbacks[i](pThis, (unsigned char)grade); } __except(1) {}
        }
    }
    return ret;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CGUIITEM_SET_GRADE, &hkSetGrade,
                      (LPVOID*)&oSetGrade) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUIITEM_SET_GRADE);
    }
}

} // namespace NativeSetGrade

// ─────────────────────────────────────────────────────────────────────────────
// TrunkSetSlot dispatcher — 0x00672860
// unsigned int __thiscall sub_672860(void* this, unsigned __int8 tab, unsigned __int8 slot, int model, int icon, unsigned __int8 count, int flag)
// ─────────────────────────────────────────────────────────────────────────────
namespace TrunkSetSlot {

static std::vector<Callback> g_Callbacks;

typedef unsigned int(__thiscall* tTrunkSetSlot)(void* pThis, unsigned char tab, unsigned char slot, int model, int icon, unsigned char count, int flag);
static tTrunkSetSlot oTrunkSetSlot = nullptr;

static unsigned int __fastcall hkTrunkSetSlot(void* pThis, void* edx, unsigned char tab, unsigned char slot, int model, int icon, unsigned char count, int flag) {
    unsigned int ret = oTrunkSetSlot ? oTrunkSetSlot(pThis, tab, slot, model, icon, count, flag) : 0;
    if (pThis) {
        for (size_t i = 0; i < g_Callbacks.size(); ++i) {
            __try { g_Callbacks[i](pThis, tab, slot, (unsigned int)model, (unsigned int)icon, count, flag); } __except(1) {}
        }
    }
    return ret;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_TRUNK_SET_SLOT, &hkTrunkSetSlot,
                      (LPVOID*)&oTrunkSetSlot) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_TRUNK_SET_SLOT);
    }
}

} // namespace TrunkSetSlot

// ───────────────────────────────────────────────────────────────────────────
// StoreUpdateSlot dispatcher — 0x0067D420
// int __thiscall sub_67D420(CGUIVendingMachineWindow* this, unsigned __int8 slot, void* pItemInfo)
// ───────────────────────────────────────────────────────────────────────────
namespace StoreUpdateSlot {

static std::vector<Callback> g_Callbacks;

typedef int(__thiscall* tStoreUpdateSlot)(void* pThis, unsigned char slot, void* pItemInfo);
static tStoreUpdateSlot oStoreUpdateSlot = nullptr;

static int __fastcall hkStoreUpdateSlot(void* pThis, void* edx, unsigned char slot, void* pItemInfo) {
    int ret = oStoreUpdateSlot ? oStoreUpdateSlot(pThis, slot, pItemInfo) : 0;
    if (pThis && pItemInfo && slot < 10) {
        __try {
            if (!SafeRead::IsBad(pItemInfo, 100)) {
                void* visual = (void*)((BYTE*)pThis + 10156 * slot + 11528);
                unsigned char grade = *(unsigned char*)((BYTE*)pItemInfo + 96);
                for (size_t i = 0; i < g_Callbacks.size(); ++i) {
                    g_Callbacks[i](visual, grade);
                }
            }
        } __except(1) {}
    }
    return ret;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_STORE_UPDATE_ITEM, &hkStoreUpdateSlot,
                      (LPVOID*)&oStoreUpdateSlot) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_STORE_UPDATE_ITEM);
    }
}

} // namespace StoreUpdateSlot

// ─────────────────────────────────────────────────────────────────────────────
// IconBlit dispatcher — sub_5FF490 (unclipped) and sub_5FF630 (clipped)
// ─────────────────────────────────────────────────────────────────────────────
namespace IconBlit {

static std::vector<Callback> g_Callbacks;

typedef int(__thiscall* tIconBlit)(void* pThis, int a2);
static tIconBlit oIconBlit = nullptr;

typedef int(__thiscall* tIconBlitClipped)(void* pThis, int* rect, int a3);
static tIconBlitClipped oIconBlitClipped = nullptr;

static void DispatchIconBlitGuarded(void* pThis, const RECT* rect, bool isClipped) {
    const size_t count = g_Callbacks.size();
    size_t startIdx = 0;
    while (startIdx < count) {
        volatile size_t currentIdx = startIdx;
        __try {
            for (size_t i = startIdx; i < count; ++i) {
                currentIdx = i;
                g_Callbacks[i](pThis, rect, isClipped);
            }
            return;
        } __except(1) {
            startIdx = currentIdx + 1;
        }
    }
}

static int __fastcall hkIconBlitUnclipped(void* pThis, void* edx, int a2) {
    int ret = oIconBlit ? oIconBlit(pThis, a2) : 0;
    if (ret != 0 && pThis && !g_Callbacks.empty()) {
        DispatchIconBlitGuarded(pThis, nullptr, false);
    }
    return ret;
}

static int __fastcall hkIconBlitClipped(void* pThis, void* edx, int* rect, int a3) {
    int ret = oIconBlitClipped ? oIconBlitClipped(pThis, rect, a3) : 0;
    if (ret != 0 && pThis && rect && !g_Callbacks.empty()) {
        DispatchIconBlitGuarded(pThis, (const RECT*)rect, true);
    }
    return ret;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_ICON_BLIT, &hkIconBlitUnclipped,
                      (LPVOID*)&oIconBlit) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_ICON_BLIT);
    }
    if (MH_CreateHook((LPVOID)RVA_ICON_BLIT_CLIPPED, &hkIconBlitClipped,
                      (LPVOID*)&oIconBlitClipped) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_ICON_BLIT_CLIPPED);
    }
}

} // namespace IconBlit

// ─────────────────────────────────────────────────────────────────────────────
// LayerFlush dispatcher — CGUIContainer::Draw (0x005E6A20 / 0x005E6AB0)
// and CGUIMouse::Draw (0x005FC650)
// ─────────────────────────────────────────────────────────────────────────────
namespace LayerFlush {

static std::vector<Callback> g_Callbacks;

typedef int(__thiscall* tContainerDraw)(void* pThis, int a2);
static tContainerDraw oContainerDraw = nullptr;

typedef int(__thiscall* tContainerDrawClipped)(void* pThis, RECT* pClip, int a3);
static tContainerDrawClipped oContainerDrawClipped = nullptr;

typedef int(__thiscall* tMouseDraw)(void* pThis, int a2);
static tMouseDraw oMouseDraw = nullptr;

static void DispatchLayerFlushGuarded() {
    const size_t count = g_Callbacks.size();
    size_t startIdx = 0;
    while (startIdx < count) {
        volatile size_t currentIdx = startIdx;
        __try {
            for (size_t i = startIdx; i < count; ++i) {
                currentIdx = i;
                g_Callbacks[i]();
            }
            return;
        } __except(1) {
            startIdx = currentIdx + 1;
        }
    }
}

static int __fastcall hkContainerDraw(void* pThis, void* edx, int a2) {
    if (!g_Callbacks.empty()) {
        DispatchLayerFlushGuarded();
    }
    int ret = oContainerDraw ? oContainerDraw(pThis, a2) : 0;
    if (!g_Callbacks.empty()) {
        DispatchLayerFlushGuarded();
    }
    return ret;
}

static int __fastcall hkContainerDrawClipped(void* pThis, void* edx, RECT* pClip, int a3) {
    if (!g_Callbacks.empty()) {
        DispatchLayerFlushGuarded();
    }
    int ret = oContainerDrawClipped ? oContainerDrawClipped(pThis, pClip, a3) : 0;
    if (!g_Callbacks.empty()) {
        DispatchLayerFlushGuarded();
    }
    return ret;
}

static int __fastcall hkMouseDraw(void* pThis, void* edx, int a2) {
    if (!g_Callbacks.empty()) {
        DispatchLayerFlushGuarded();
    }
    return oMouseDraw ? oMouseDraw(pThis, a2) : 0;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CGUICONTAINER_DRAW, &hkContainerDraw,
                      (LPVOID*)&oContainerDraw) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUICONTAINER_DRAW);
    }
    if (MH_CreateHook((LPVOID)RVA_CGUICONTAINER_DRAW_CLIPPED, &hkContainerDrawClipped,
                      (LPVOID*)&oContainerDrawClipped) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUICONTAINER_DRAW_CLIPPED);
    }
    if (MH_CreateHook((LPVOID)RVA_CGUIMOUSE_DRAW, &hkMouseDraw,
                      (LPVOID*)&oMouseDraw) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUIMOUSE_DRAW);
    }
}

} // namespace LayerFlush

// ─────────────────────────────────────────────────────────────────────────────
// SetSlotItem dispatcher — 0x005F48E0
// void __thiscall sub_5F48E0(CGUIItem* this, CGUIItem* src)
// Called whenever a slot visual is copied from another CGUIItem.
// ─────────────────────────────────────────────────────────────────────────────
namespace SetSlotItem {

static std::vector<Callback> g_Callbacks;

typedef void(__thiscall* tSetSlotItem)(void* pThis, int a2);
static tSetSlotItem oSetSlotItem = nullptr;

static void __fastcall hkSetSlotItem(void* pThis, void* edx, int a2) {
    // Run the original first so the slot is fully populated, then notify.
    if (oSetSlotItem) oSetSlotItem(pThis, a2);

    if (!pThis) return;
    for (size_t i = 0; i < g_Callbacks.size(); ++i) {
        __try { g_Callbacks[i](pThis, (void*)a2); } __except(1) {}
    }
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CGUIITEMSLOT_SETITEM, &hkSetSlotItem,
                      (LPVOID*)&oSetSlotItem) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUIITEMSLOT_SETITEM);
    }
}

} // namespace SetSlotItem

// ─────────────────────────────────────────────────────────────────────────────
// GetVisual dispatcher — 0x0040A850
// int __thiscall sub_40A850(CItem* this)  { return this[149]; }
// Called right before SetSlotItem in the populate path. We notify subscribers of
// (citem, returnedVisual) so they can pair with the next SetSlotItem(slot,visual).
// ─────────────────────────────────────────────────────────────────────────────
namespace GetVisual {

static std::vector<Callback> g_Callbacks;

typedef int(__thiscall* tGetVisual)(void* pThis);
static tGetVisual oGetVisual = nullptr;

static int __fastcall hkGetVisual(void* pThis, void* edx) {
    int ret = oGetVisual ? oGetVisual(pThis) : 0;
    if (pThis) {
        for (size_t i = 0; i < g_Callbacks.size(); ++i) {
            __try { g_Callbacks[i](pThis, (void*)ret); } __except(1) {}
        }
    }
    return ret;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CITEM_GET_VISUAL, &hkGetVisual,
                      (LPVOID*)&oGetVisual) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CITEM_GET_VISUAL);
    }
}

} // namespace GetVisual

// ─────────────────────────────────────────────────────────────────────────────
// MapChange dispatcher — 0x0042AB20 (MoveToPortal_Request)
// ─────────────────────────────────────────────────────────────────────────────
namespace MapChange {

static std::vector<Callback> g_Callbacks;

// sub_4FA1A0 — universal map change trigger
// Dipanggil dari SEMUA jenis map change: button, portal, scroll
typedef int(__thiscall* tMapChangeTrigger)(void* _this);
static tMapChangeTrigger oMapChangeTrigger = nullptr;

static int __fastcall hkMapChangeTrigger(void* _this, void* edx) {
    for (size_t i = 0; i < g_Callbacks.size(); ++i) {
        __try { g_Callbacks[i](0, 0); } __except(1) {}
    }
    return oMapChangeTrigger ? oMapChangeTrigger(_this) : 0;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)0x004FA1A0, &hkMapChangeTrigger,
                      (LPVOID*)&oMapChangeTrigger) == MH_OK) {
        MH_EnableHook((LPVOID)0x004FA1A0);
    }
}

} // namespace MapChange

// ─────────────────────────────────────────────────────────────────────────────
// ClearSlot dispatcher — 0x005F5590
// int* __thiscall sub_5F5590(int this) — empties a slot widget (sets model = -1).
// Subscribers should clear any stale grade binding keyed by this slot pointer.
// ─────────────────────────────────────────────────────────────────────────────
namespace ClearSlot {

static std::vector<Callback> g_Callbacks;

typedef int*(__thiscall* tClearSlot)(void* pThis);
static tClearSlot oClearSlot = nullptr;

static int* __fastcall hkClearSlot(void* pThis, void* edx) {
    for (size_t i = 0; i < g_Callbacks.size(); ++i) {
        __try { g_Callbacks[i](pThis); } __except(1) {}
    }
    return oClearSlot ? oClearSlot(pThis) : nullptr;
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CGUIITEMSLOT_CLEAR, &hkClearSlot,
                      (LPVOID*)&oClearSlot) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUIITEMSLOT_CLEAR);
    }
}

} // namespace ClearSlot

// [Aether] DestroySlot dispatcher - 0x005F45D0 (CGUIItem::~CGUIItem)
// Fires BEFORE destructor runs so subscribers can purge stale heap pointer entries
// before Windows heap allocator reuses the address.
namespace DestroySlot {

static std::vector<Callback> g_Callbacks;

typedef void(__thiscall* tDestroySlot)(void* pThis);
static tDestroySlot oDestroySlot = nullptr;

static void __fastcall hkDestroySlot(void* pThis, void* edx) {
    for (size_t i = 0; i < g_Callbacks.size(); ++i) {
        __try { g_Callbacks[i](pThis); } __except(1) {}
    }
    if (oDestroySlot) {
        oDestroySlot(pThis);
    }
}

void Subscribe(Callback cb) {
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (MH_CreateHook((LPVOID)RVA_CGUIITEM_DTOR, &hkDestroySlot,
                      (LPVOID*)&oDestroySlot) == MH_OK) {
        MH_EnableHook((LPVOID)RVA_CGUIITEM_DTOR);
    }
}

} // namespace DestroySlot

// ─────────────────────────────────────────────────────────────────────────────
// ChatCommand dispatcher — 0x00438CE0 (sub_438CE0)
// ─────────────────────────────────────────────────────────────────────────────
namespace ChatCommand {

static std::mutex g_Mutex;
static std::vector<Callback> g_Callbacks;
static bool g_Installed = false;

typedef int(__thiscall* tChatCommand)(void* pThis, char* line);
static tChatCommand oChatCommand = nullptr;

// Verified 24B prologue in RF_Online_415.bin & prebuilt/client/RF_Online.bin
static constexpr uint8_t kExpectedPrologue[24] = {
    0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x8C, 0x03, 0x00,
    0x00, 0xA1, 0x90, 0x1D, 0xBD, 0x00, 0x33, 0xC5,
    0x89, 0x45, 0xFC, 0x53, 0x56, 0x57, 0x89, 0x4D
};

static bool InvokeChatCallbackGuarded(const Callback& cb, const char* line) {
    __try {
        return cb(line);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static int __fastcall hkChatCommand(void* pThis, void* /*edx*/, char* line) {
    if (line && line[0] != '\0') {
        std::vector<Callback> snapshot;
        {
            std::lock_guard<std::mutex> lock(g_Mutex);
            snapshot = g_Callbacks;
        }
        for (const auto& cb : snapshot) {
            if (cb && InvokeChatCallbackGuarded(cb, line)) {
                return 1;
            }
        }
    }
    return oChatCommand ? oChatCommand(pThis, line) : 0;
}

void Subscribe(Callback cb) {
    if (!cb) return;
    std::lock_guard<std::mutex> lock(g_Mutex);
    g_Callbacks.push_back(std::move(cb));
}

void Init() {
    if (g_Installed) return;
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    const uintptr_t target = base + (RVA_CHAT_COMMAND_DISPATCH - 0x00400000u);
    if (SafeRead::IsBad(reinterpret_cast<const void*>(target), sizeof(kExpectedPrologue)) ||
        std::memcmp(reinterpret_cast<const void*>(target), kExpectedPrologue, sizeof(kExpectedPrologue)) != 0) {
        Core::Log("[ChatCommand] Unexpected bytes at sub_438CE0 - hook skipped");
        return;
    }
    if (MH_CreateHook(reinterpret_cast<LPVOID>(target), reinterpret_cast<LPVOID>(&hkChatCommand),
                      reinterpret_cast<LPVOID*>(&oChatCommand)) == MH_OK) {
        if (MH_EnableHook(reinterpret_cast<LPVOID>(target)) == MH_OK) {
            g_Installed = true;
        }
    }
}

} // namespace ChatCommand

} // namespace UI
} // namespace Hooks
