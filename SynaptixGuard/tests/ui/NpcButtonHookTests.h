#pragma once
// Header-only unit tests for the pure routing logic of Hooks::NpcButtonHook.
// No game, no MinHook: exercises Detail::ButtonRouter + InvokeGuarded only.
// Wire: #include "NpcButtonHookTests.h" in ClientTests.cpp and call RunNpcButtonHookTests() from main().
#include "hooks/NpcButtonHook.h"
#include <iostream>
#include <stdexcept>
#include <string>

inline void NpcButtonHookCheck(bool value, const char *message) {
    if (!value) throw std::runtime_error(std::string("NpcButtonHook: ") + message);
}

inline void RunNpcButtonHookTests() {
    using namespace Hooks::NpcButtonHook;
    using Detail::ButtonRouter;
    using Detail::RouteResult;

    auto ctxFor = [](uint32_t id) {
        NpcButtonContext c;
        c.buttonId = id;
        c.buttonIndex = 3;
        return c;
    };

    NpcButtonHookCheck(CcrMaxButtonId == 155 && CustomMinButtonId == 156 && CustomMaxButtonId == 255,
                       "range constants");
    NpcButtonHookCheck(ButtonIdNpcBuffer == 156 && ButtonIdAuctionHouse == 157 && ButtonIdItemCollection == 158,
                       "allocated ids");

    // 1. Registration range rejection: <=155, >255, empty callback.
    ButtonRouter r;
    int calls = 0;
    auto ok = [&](const NpcButtonContext &) { ++calls; return true; };
    for (uint32_t id : {0u, 1u, 77u, 154u, 155u, 256u, 300u, 0xFFFFFFFFu})
        NpcButtonHookCheck(!r.Register(id, ok), "out-of-range register must be rejected");
    NpcButtonHookCheck(!r.Register(156, Callback{}), "empty callback must be rejected");
    NpcButtonHookCheck(r.Register(156, ok) && r.Register(255, ok), "boundary ids 156/255 accepted");

    // 2. Official CCR ids are always forwarded to native and never invoke a handler.
    for (uint32_t id : {0u, 1u, 9u, 55u, 112u, 155u})
        NpcButtonHookCheck(r.Dispatch(ctxFor(id)) == RouteResult::ForwardNative, "<=155 forwards to native");
    NpcButtonHookCheck(calls == 0, "no handler call for CCR ids");

    // 3. Handled -> true path, context is delivered intact.
    NpcButtonContext seen;
    NpcButtonHookCheck(r.Register(157, [&](const NpcButtonContext &c) { seen = c; return true; }), "register 157");
    NpcButtonContext in = ctxFor(157);
    in.npcSerial = 0xABCD;
    in.npcStoreId = 42;
    NpcButtonHookCheck(r.Dispatch(in) == RouteResult::Handled, "handled -> Handled");
    NpcButtonHookCheck(seen.buttonId == 157 && seen.buttonIndex == 3 && seen.npcSerial == 0xABCD &&
                           seen.npcStoreId == 42,
                       "context delivered");

    // 4. Unregistered custom id -> Ignored (detour returns 0); > 255 -> Ignored.
    NpcButtonHookCheck(r.Dispatch(ctxFor(158)) == RouteResult::Ignored, "unregistered -> Ignored");
    NpcButtonHookCheck(r.Dispatch(ctxFor(256)) == RouteResult::Ignored, ">255 -> Ignored");

    // 5. Handler returning false -> Ignored (dialogue stays open).
    r.Register(158, [](const NpcButtonContext &) { return false; });
    NpcButtonHookCheck(r.Dispatch(ctxFor(158)) == RouteResult::Ignored, "false -> Ignored");

    // 6. Handler exceptions (C++ throw and access violation) are contained -> Ignored.
    r.Register(160, [](const NpcButtonContext &) -> bool { throw std::runtime_error("boom"); });
    NpcButtonHookCheck(r.Dispatch(ctxFor(160)) == RouteResult::Ignored, "C++ exception contained");
    r.Register(161, [](const NpcButtonContext &) -> bool {
        *reinterpret_cast<volatile int *>(static_cast<uintptr_t>(0x10)) = 1;
        return true;
    });
    NpcButtonHookCheck(r.Dispatch(ctxFor(161)) == RouteResult::Ignored, "access violation contained");

    // 7. Replace + unregister.
    r.Register(156, [](const NpcButtonContext &) { return false; });
    NpcButtonHookCheck(r.Dispatch(ctxFor(156)) == RouteResult::Ignored, "re-register replaces handler");
    r.Unregister(156);
    NpcButtonHookCheck(r.Dispatch(ctxFor(156)) == RouteResult::Ignored, "unregistered after Unregister");

    // 8. Re-entrancy: handler may register/unregister without deadlock (invoked outside the lock).
    r.Register(170, [&](const NpcButtonContext &) {
        r.Register(171, [](const NpcButtonContext &) { return true; });
        r.Unregister(170);
        return true;
    });
    NpcButtonHookCheck(r.Dispatch(ctxFor(170)) == RouteResult::Handled, "re-entrant handler");
    NpcButtonHookCheck(r.Dispatch(ctxFor(171)) == RouteResult::Handled, "handler registered re-entrantly");
    NpcButtonHookCheck(r.Dispatch(ctxFor(170)) == RouteResult::Ignored, "handler unregistered itself");

    // 9. Clear.
    r.Clear();
    NpcButtonHookCheck(r.Dispatch(ctxFor(157)) == RouteResult::Ignored, "Clear removes handlers");

    std::cout << "PASS NpcButtonHook: router range/forward/handled/ignored/exception/re-entrancy\n";
}
