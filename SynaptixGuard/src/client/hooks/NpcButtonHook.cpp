#include "hooks/NpcButtonHook.h"
#include "core/Logger.h"
#include "MinHook.h"
#include <cstring>

namespace Hooks {
namespace NpcButtonHook {
namespace {

// ── Verified against RF_Online_415.bin (ImageBase 0x00400000, no ASLR) and
//    SynaptixGuard/prebuilt/client/RF_Online.bin (identical bytes) ──
constexpr uintptr_t kImageBase           = 0x00400000u;
constexpr uintptr_t kVaNpcSelectAction   = 0x004613A0u; // sub_4613A0 int __thiscall(CNpc*, uint8_t)
constexpr uintptr_t kVaNpcClassRead      = 0x00461442u; // movzx edx,[ebp+8]; movzx eax,[ecx+edx+71Ch]
constexpr uintptr_t kVaNpcSelectWindow   = 0x027BBA78u; // dword_27BBA78 = CGUINpcSelectWindow*

constexpr uintptr_t kOffNpcSerial        = 0x08;   // v67[2]
constexpr uintptr_t kOffNpcStoreId       = 0x248;  // v67[146]
constexpr uintptr_t kOffStoreRecord      = 0x11C8; // v67[1138]
constexpr uintptr_t kOffNpcClassArray    = 0x71C;  // [record + idx + 0x71C] (uint8)
constexpr uint8_t   kMaxButtonIndex      = 9;

// 24-byte prologue of sub_4613A0 (push ebp .. mov [ebp-8],ecx)
const uint8_t kExpectedPrologue[24] = {
    0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x70, 0x02, 0x00, 0x00, 0xA1, 0x90, 0x1D,
    0xBD, 0x00, 0x33, 0xC5, 0x89, 0x45, 0xFC, 0x53, 0x56, 0x57, 0x89, 0x4D};
// NPCClass read site: movzx edx,byte ptr [ebp+8] ; movzx eax,byte ptr [ecx+edx+71Ch]
const uint8_t kExpectedClassRead[12] = {
    0x0F, 0xB6, 0x55, 0x08, 0x0F, 0xB6, 0x84, 0x11, 0x1C, 0x07, 0x00, 0x00};

using tNpcSelectAction = int(__thiscall *)(void *npc, uint8_t buttonIndex);

tNpcSelectAction     g_original  = nullptr;
LPVOID               g_target    = nullptr;
uintptr_t            g_base      = 0;
bool                 g_installed = false;
Detail::ButtonRouter g_router;

// ── SEH-safe raw reads (POD helpers: no C++ unwinding objects, no C2712) ──
bool SafeReadU32(uintptr_t addr, uint32_t *out) {
    __try {
        *out = *reinterpret_cast<const volatile uint32_t *>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeReadU8(uintptr_t addr, uint8_t *out) {
    __try {
        *out = *reinterpret_cast<const volatile uint8_t *>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool MatchesBytes(uintptr_t va, const uint8_t *expected, size_t size) {
    return std::memcmp(reinterpret_cast<const void *>(va), expected, size) == 0;
}

// Native passthrough that never throws away a click: if anything cannot be
// classified we fall back to vanilla behaviour.
int Forward(void *npc, uint8_t buttonIndex) {
    return g_original ? g_original(npc, buttonIndex) : 0;
}

// The native caller pushes a full dword (mov al,[arg]; push eax) whose upper 24 bits are
// garbage, so the argument MUST be declared uint8_t (the native reads it with movzx).
int __fastcall HkNpcSelectAction(void *npc, void * /*edx*/, uint8_t buttonIndex) {
    if (!npc || buttonIndex > kMaxButtonIndex) return Forward(npc, buttonIndex);

    uint32_t record = 0;
    if (!SafeReadU32(reinterpret_cast<uintptr_t>(npc) + kOffStoreRecord, &record) || !record)
        return Forward(npc, buttonIndex);

    uint8_t buttonId = 0;
    if (!SafeReadU8(static_cast<uintptr_t>(record) + buttonIndex + kOffNpcClassArray, &buttonId))
        return Forward(npc, buttonIndex);

    if (buttonId <= CcrMaxButtonId) return Forward(npc, buttonIndex); // official CCR: untouched

    NpcButtonContext ctx;
    ctx.npcEntity   = npc;
    ctx.storeRecord = reinterpret_cast<void *>(static_cast<uintptr_t>(record));
    ctx.buttonIndex = buttonIndex;
    ctx.buttonId    = buttonId;
    SafeReadU32(reinterpret_cast<uintptr_t>(npc) + kOffNpcSerial, &ctx.npcSerial);
    SafeReadU32(reinterpret_cast<uintptr_t>(npc) + kOffNpcStoreId, &ctx.npcStoreId);
    uint32_t wnd = 0;
    if (SafeReadU32(g_base + (kVaNpcSelectWindow - kImageBase), &wnd))
        ctx.npcSelectWindow = reinterpret_cast<void *>(static_cast<uintptr_t>(wnd));

    switch (g_router.Dispatch(ctx)) {
    case Detail::RouteResult::Handled:
        return 1; // native caller closes CGUINpcSelectWindow via vtable[43]
    case Detail::RouteResult::ForwardNative:
        return Forward(npc, buttonIndex);
    default:
        return 0; // unregistered / failed: keep dialogue open, no side effects
    }
}

} // namespace

bool Init() {
    if (g_installed) return true;

    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base) return false;

    const uintptr_t target = g_base + (kVaNpcSelectAction - kImageBase);
    const uintptr_t readSite = g_base + (kVaNpcClassRead - kImageBase);

    // Fail-safe: if the client binary differs, do not hook (vanilla behaviour stays).
    if (!MatchesBytes(target, kExpectedPrologue, sizeof(kExpectedPrologue)) ||
        !MatchesBytes(readSite, kExpectedClassRead, sizeof(kExpectedClassRead))) {
        Core::Log("[NpcButtonHook] Unexpected bytes at sub_4613A0 - hook skipped");
        return false;
    }

    g_target = reinterpret_cast<LPVOID>(target);
    if (MH_CreateHook(g_target, reinterpret_cast<LPVOID>(&HkNpcSelectAction),
                      reinterpret_cast<LPVOID *>(&g_original)) != MH_OK) {
        Core::Log("[NpcButtonHook] MH_CreateHook failed");
        g_target = nullptr;
        g_original = nullptr;
        return false;
    }
    if (MH_EnableHook(g_target) != MH_OK) {
        Core::Log("[NpcButtonHook] MH_EnableHook failed");
        MH_RemoveHook(g_target);
        g_target = nullptr;
        g_original = nullptr;
        return false;
    }

    g_installed = true;
    Core::Log("[NpcButtonHook] Installed at 0x%08X", static_cast<unsigned>(kVaNpcSelectAction));
    return true;
}

void Shutdown() {
    if (g_installed && g_target) {
        MH_DisableHook(g_target);
        MH_RemoveHook(g_target);
    }
    g_installed = false;
    g_target = nullptr;
    g_router.Clear();
}

bool IsInstalled() { return g_installed; }

bool RegisterHandler(uint32_t buttonId, Callback callback) {
    if (!g_router.Register(buttonId, std::move(callback))) {
        Core::Log("[NpcButtonHook] RegisterHandler(%u) rejected (valid range %u..%u)", buttonId,
                  CustomMinButtonId, CustomMaxButtonId);
        return false;
    }
    return true;
}

void UnregisterHandler(uint32_t buttonId) { g_router.Unregister(buttonId); }

} // namespace NpcButtonHook
} // namespace Hooks
