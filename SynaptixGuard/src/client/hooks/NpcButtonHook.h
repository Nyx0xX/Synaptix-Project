#pragma once
/**
 * SYNAPTIX - NpcButtonHook (always-on client infrastructure)
 *
 * Single MinHook detour on the native NPC dialogue button dispatcher
 *   sub_4613A0 @ 0x004613A0 : int __thiscall (CNpc* this, uint8_t buttonIndex)
 * and a small registry that routes custom NPCClass ids 156..255 to feature
 * modules (NpcBuffer = 156, AuctionHouse = 157, ItemCollection = 158).
 *
 * Contract (verified against RF_Online_415.bin):
 *   - Official CCR ids 1..155 are ALWAYS forwarded to the native function.
 *   - A custom id with a registered handler that returns true -> detour returns 1;
 *     the native caller (sub_4F87A0 / loc_4F8AAD) then closes CGUINpcSelectWindow
 *     through vtable[43]. Handler absent / returned false / threw -> detour returns 0
 *     (dialogue stays open, no side effects).
 *   - Handlers run synchronously on the game's main (UI) thread.
 *   - There is NO ModName and NO runtime toggle: a MinHook detour cannot be safely
 *     disabled at runtime. Each consumer owns its own IClientMod enable switch and
 *     should simply not register (or should unregister) its handler when disabled.
 *   - Zero network traffic. Consumers send their own packets.
 */

#include "core/Globals.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

namespace Hooks {
namespace NpcButtonHook {

// ── Button id partition (NPCClass1..10 is read as a single byte by the client) ──
constexpr uint32_t CcrMaxButtonId     = 155; // 1..155 = official CCR, frozen
constexpr uint32_t CustomMinButtonId  = 156;
constexpr uint32_t CustomMaxButtonId  = 255; // 8-bit storage budget

// ── Allocated custom ids (Contract Freeze v1) ──
constexpr uint32_t ButtonIdNpcBuffer      = 156;
constexpr uint32_t ButtonIdAuctionHouse   = 157;
constexpr uint32_t ButtonIdItemCollection = 158;

// Everything a handler may need about the click. Pointers are raw engine
// pointers valid ONLY for the duration of the callback; never store them.
struct NpcButtonContext {
    void*    npcEntity        = nullptr; // sub_4613A0 `this` = CNpc* (returned by sub_5131A0)
    void*    storeRecord      = nullptr; // *(void**)(npc + 0x11C8); NPCClass[10] at +0x71C
    void*    npcSelectWindow  = nullptr; // *(void**)0x027BBA78 = CGUINpcSelectWindow* (may be null)
    uint32_t npcSerial        = 0;       // *(DWORD*)(npc + 0x08)  (a3 / world object serial)
    uint32_t npcStoreId       = 0;       // *(DWORD*)(npc + 0x248) (store/table id used by native cases)
    uint8_t  buttonIndex      = 0;       // clicked slot 0..9
    uint32_t buttonId         = 0;       // NPCClass value 156..255
};

// Return true  = action handled -> native auto-closes the NPC dialogue.
// Return false = keep dialogue open (nothing happened).
using Callback = std::function<bool(const NpcButtonContext&)>;

// ── Lifecycle (call from DllMain [INFRASTRUCTURE], after MH_Initialize) ──
bool Init();              // false = hook not installed (fail-safe, vanilla behaviour kept)
void Shutdown();          // removes the detour and clears all handlers
bool IsInstalled();

// ── Registry (thread-safe; may be called before or after Init) ──
// Returns false for ids outside 156..255 or an empty callback. Re-registering an
// id replaces the previous handler.
bool RegisterHandler(uint32_t buttonId, Callback callback);
void UnregisterHandler(uint32_t buttonId);

// ── Pure routing logic (header-only so it is unit-testable without the game) ──
namespace Detail {

enum class RouteResult {
    ForwardNative, // id 1..155 (or 0): run the original sub_4613A0
    Handled,       // custom handler ran and returned true  -> return 1
    Ignored        // unregistered / failed / out of range  -> return 0
};

// SEH isolation. This function must stay free of objects that need C++ unwinding
// (MSVC C2712). It only forwards to the callable and swallows any exception.
inline bool InvokeGuarded(const Callback& cb, const NpcButtonContext& ctx) {
    __try {
        return cb(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

class ButtonRouter {
public:
    ButtonRouter() { InitializeSRWLock(&m_lock); }
    ButtonRouter(const ButtonRouter&) = delete;
    ButtonRouter& operator=(const ButtonRouter&) = delete;

    bool Register(uint32_t buttonId, Callback cb) {
        if (buttonId < CustomMinButtonId || buttonId > CustomMaxButtonId || !cb) return false;
        auto shared = std::make_shared<const Callback>(std::move(cb));
        AcquireSRWLockExclusive(&m_lock);
        m_handlers[buttonId] = std::move(shared);
        ReleaseSRWLockExclusive(&m_lock);
        return true;
    }

    void Unregister(uint32_t buttonId) {
        AcquireSRWLockExclusive(&m_lock);
        m_handlers.erase(buttonId);
        ReleaseSRWLockExclusive(&m_lock);
    }

    void Clear() {
        AcquireSRWLockExclusive(&m_lock);
        m_handlers.clear();
        ReleaseSRWLockExclusive(&m_lock);
    }

    // Looks the handler up under the lock, copies the shared_ptr out and invokes
    // it OUTSIDE the lock, so a handler may (un)register handlers re-entrantly.
    RouteResult Dispatch(const NpcButtonContext& ctx) const {
        if (ctx.buttonId <= CcrMaxButtonId) return RouteResult::ForwardNative;
        if (ctx.buttonId > CustomMaxButtonId) return RouteResult::Ignored;
        std::shared_ptr<const Callback> cb;
        AcquireSRWLockShared(&m_lock);
        auto it = m_handlers.find(ctx.buttonId);
        if (it != m_handlers.end()) cb = it->second;
        ReleaseSRWLockShared(&m_lock);
        if (!cb) return RouteResult::Ignored;
        return InvokeGuarded(*cb, ctx) ? RouteResult::Handled : RouteResult::Ignored;
    }

private:
    mutable SRWLOCK m_lock;
    std::unordered_map<uint32_t, std::shared_ptr<const Callback>> m_handlers;
};

} // namespace Detail
} // namespace NpcButtonHook
} // namespace Hooks
