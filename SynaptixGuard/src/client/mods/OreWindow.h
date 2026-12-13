#pragma once
#include <cstdint>

namespace Mods { namespace OreWindow {
// These operations must run on the native game/UI thread. No window pointers
// are retained across calls, so character changes and relog are safe.
bool ReadVisible(bool& visible);
bool Toggle();
// Called on the UI thread from the verified QuestProgress draw hook.
bool Install();
void Shutdown();
bool EnsureShortcut(void* window);
bool ShortcutRect(float& x, float& y, float& w, float& h, bool& hover);
uintptr_t ShortcutObject();
void NoteProgress();
bool Tooltip(char (&label)[16], float& x, float& y, float& w, float& h);
void ClearTooltip();
} }
