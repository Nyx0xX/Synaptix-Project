#pragma once
#include <cstddef>
#include <cstdint>

struct ImDrawList;
struct ImFont;

namespace Mods { namespace Windows {

struct VtableEntry {
    uintptr_t vtableRva = 0;
    uintptr_t expectedRva = 0;
};

struct ReadContext {
    uintptr_t base = 0;
    uintptr_t vtableRva = 0;
    float time = 0;
    bool cursorValid = false;
    float cursorX = 0, cursorY = 0;
    void (*addHidden)(uintptr_t address, bool byte) = nullptr;
    void (*addColorOverride)(uintptr_t address, unsigned color) = nullptr;
    void (*addIntOverride)(uintptr_t address, int replacement) = nullptr;
};

using ReadFn = bool(*)(uintptr_t window, const ReadContext& ctx, void* scratch, size_t scratchSize);
using DrawFn = void(*)(ImDrawList* draw, const void* scratch, ImFont* textFont);

/// Descriptor for a modular window renderer registered with the Ether Chrome engine.
struct ModuleDescriptor {
    const char* name = nullptr;
    const VtableEntry* vtables = nullptr;
    size_t vtableCount = 0;
    ReadFn read = nullptr;
    DrawFn drawBackdrop = nullptr;
    DrawFn drawFrame = nullptr;
};

} }
