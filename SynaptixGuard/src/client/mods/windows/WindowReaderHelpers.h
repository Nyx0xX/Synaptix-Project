#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/ChromePrimitives.h"
#include "addresses/RecreateWindowChrome.h"
#include "core/SafeRead.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Mods { namespace Windows {

template <typename T>
inline T Read(uintptr_t addr) {
    if (!SafeRead::Readable(addr, sizeof(T))) return T{};
    return *reinterpret_cast<const T*>(addr);
}

inline bool Readable(uintptr_t addr, size_t size) {
    return SafeRead::Readable(addr, size);
}

bool ReadRect(uintptr_t obj, UI::Windows::Rect& out);
bool ReadArtRect(uintptr_t obj, UI::Windows::Rect& out);
void HideAlpha(const ReadContext& ctx, uintptr_t obj);
void ReadButton(const ReadContext& ctx, uintptr_t btn, UI::Windows::Button& out, bool hideArt = true);
bool ReadScrollbar(const ReadContext& ctx, uintptr_t scroll, UI::Windows::Scrollbar& out);

template <typename F>
unsigned WalkList(uintptr_t listAddr, F&& visit) {
    const uintptr_t head = Read<uintptr_t>(listAddr + 4);
    const unsigned size = Read<unsigned>(listAddr + 8);
    if (!head || size > 256) return 0;
    uintptr_t node = Read<uintptr_t>(head);
    unsigned i = 0;
    for (; i < size && i < 256 && node && node != head; ++i) {
        visit(i, Read<uintptr_t>(node + 8));
        node = Read<uintptr_t>(node);
    }
    return i;
}

struct ChromeOptions {
    bool detectButtons = true;
    bool detectSlots = false;
    bool preserveObjectSprites = false;
    bool hideButtonArt = true;
    bool hideIconButtonArt = false;
    int maxDepth = 3;
    float minW = 24.0f;
    float minH = 20.0f;
};

void AddGauge(UI::Windows::StandardChrome& out, const ReadContext& ctx, uintptr_t gaugeObj,
              float fullTrackW, ImU32 fillCol);

float FindGaugeTrackWidth(uintptr_t parent, const ReadContext& ctx, uintptr_t gaugeObj, float fallbackW);

template <typename ParamsT, bool (*ReadFnPtr)(uintptr_t, const ReadContext&, ParamsT&),
          void (*BackdropFnPtr)(ImDrawList*, const ParamsT&),
          void (*FrameFnPtr)(ImDrawList*, const ParamsT&, ImFont*)>
struct ModuleBinder {
    static bool Read(uintptr_t window, const ReadContext& ctx, void* scratch, size_t scratchSize) {
        static_assert(sizeof(ParamsT) <= 4096, "Module Params exceeds 4096-byte scratch buffer");
        if (!scratch || scratchSize < sizeof(ParamsT)) return false;
        return ReadFnPtr(window, ctx, *static_cast<ParamsT*>(scratch));
    }
    static void Backdrop(ImDrawList* draw, const void* scratch, ImFont*) {
        BackdropFnPtr(draw, *static_cast<const ParamsT*>(scratch));
    }
    static void Frame(ImDrawList* draw, const void* scratch, ImFont* textFont) {
        FrameFnPtr(draw, *static_cast<const ParamsT*>(scratch), textFont);
    }
};

/// Reads common window chrome (window rect, title strip, close/help chips, boards, buttons, tabs,
/// inputs, checks, scrollbars, and optional item slots) without touching custom icons or text.
bool ReadStandardChrome(uintptr_t window, const ReadContext& ctx, UI::Windows::StandardChrome& out,
                        const ChromeOptions& opts = ChromeOptions{});

inline bool ReadStandardChrome(uintptr_t window, const ReadContext& ctx, UI::Windows::StandardChrome& out,
                               bool detectButtons, bool detectSlots, int maxDepth = 2) {
    ChromeOptions opts{};
    opts.detectButtons = detectButtons;
    opts.detectSlots = detectSlots;
    opts.maxDepth = maxDepth;
    return ReadStandardChrome(window, ctx, out, opts);
}

} }
