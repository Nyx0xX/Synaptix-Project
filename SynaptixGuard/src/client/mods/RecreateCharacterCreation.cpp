#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/RecreateCharacterCreation.h"
#include "addresses/RecreateCharacterCreation.h"
#include "hooks/NativeRectGateway.h"
#include "protocol/ModNames.h"
#include "ui/RecreateCharacterCreation.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace Mods {
namespace {
namespace A = Addresses::RecreateCharacterCreation;
namespace Ui = UI::RecreateCharacterCreation;
using DrawFn = int(__thiscall*)(void*,int);
using SubWindowsFn = BOOL(__thiscall*)(void*);
using StringFn = const char*(__thiscall*)(void*,unsigned);
constexpr size_t Count = A::ScreenCount;
// Ink900 at 92 % (design section 3.3).
constexpr uint32_t WellColour = 0xEB04070D;
uintptr_t base = 0;
std::atomic<bool> requested{true}, device{false}, slotsPatched{false}, fillReady{false};
std::atomic<unsigned> width{0}, height{0};
std::array<bool,Count> patched{};
DWORD ownerThread = 0;
bool threadFault = false;

// Probe build: every record is bounded, per topic and in total, so a long session cannot grow the log.
enum class Topic : size_t { State, Identity, Slots, Draw, Data, Fail, Layout, Own, Key, Count };
constexpr std::array<unsigned,static_cast<size_t>(Topic::Count)> limits{{40, 60, 24, 120, 160, 40, 200, 80, 40}};
std::array<unsigned,static_cast<size_t>(Topic::Count)> spent{};
std::mutex probeMutex;
unsigned records = 0;
void Probe(const char* format, ...) {
    (void)format;
    return;
    std::lock_guard<std::mutex> lock(probeMutex);
    if (records >= 900) return;
    ++records;
    char line[320];
    int n = snprintf(line, sizeof(line), "%llu [RecreateCharacterCreation] ", GetTickCount64());
    if (n < 0) return;
    va_list args; va_start(args, format);
    const int body = vsnprintf(line + n, sizeof(line) - n - 2, format, args);
    va_end(args);
    n += body < 0 ? 0 : (std::min)(body, static_cast<int>(sizeof(line)) - n - 3);
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    OutputDebugStringA(line);
    if (!g_bEnableLog) return;
    static HANDLE file = CreateFileW(L"Synaptix\\RecreateCharacterCreation-probe.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) { DWORD written = 0; WriteFile(file, line, static_cast<DWORD>(n), &written, nullptr); }
}
bool Budget(Topic topic) {
    auto& used = spent[static_cast<size_t>(topic)];
    if (used >= limits[static_cast<size_t>(topic)]) return false;
    ++used; return true;
}
// Every field read goes through here, hundreds per frame, so the region lookup is cached for the rest of the frame
// (core/SafeRead.h; FinishFrame advances it). Several regions are kept at once because a frame reads them alternately.
using SafeRead::Readable;
template<typename T> T Read(uintptr_t address) { T value{}; if (Readable(address, sizeof(T))) memcpy(&value, reinterpret_cast<void*>(address), sizeof(T)); return value; }
bool Matches(uintptr_t rva, const std::array<uint8_t,16>& bytes) {
    return Readable(base + rva, bytes.size()) && !memcmp(reinterpret_cast<void*>(base + rva), bytes.data(), bytes.size());
}
uintptr_t Object(size_t w) { return base + A::Windows[w].objectRva; }
int WindowIndex(const void* self) {
    for (size_t w = 0; w < Count; ++w) if (reinterpret_cast<uintptr_t>(self) == Object(w)) return static_cast<int>(w);
    return -1;
}
bool Owner() {
    const DWORD current = GetCurrentThreadId();
    if (!ownerThread) ownerThread = current;
    if (ownerThread != current) { if (!threadFault) Probe("fallback-thread owner=%lu current=%lu", ownerThread, current); threadFault = true; return false; }
    return true;
}
bool NativeGuardClear() {
    using App = void*(__cdecl*)(); using Guard = BOOL(__thiscall*)(void*);
    return reinterpret_cast<Guard>(base + 0x12C090)(reinterpret_cast<App>(base + 0xF1830)()) == FALSE;
}
struct Box { int x = 0, y = 0, w = 0, h = 0, visible = 0; };
Box ReadBox(uintptr_t window) {
    return {Read<int>(window + 4), Read<int>(window + 8), Read<int>(window + 12), Read<int>(window + 16), Read<int>(window + A::Visible)};
}
Ui::Rect RectOf(const Box& b) { return {b.x, b.y, b.w, b.h}; }
// V2-P1 ownership (design section 9.3). Per window, the two buttons that move (Race OK/CANCEL, Attribute OK/Cancel, Create OK/Cancel,
// Rotate L/R) go to the action row and the BACK chip once their parent rests; the parent's hit test is widened to cover them.
// Everything is drawn on the live rectangles, so the drawn rectangle and the hit rectangle are the same at every moment and no click
// gate is needed. Restore puts each control back at its captured native rectangle shifted by the parent's move since the capture:
// children follow the parent's delta, so that is exact at any point of a slide.
struct Plan { uintptr_t parentOffset, vtableRva, inputRva; std::array<uintptr_t,2> controls; };
const std::array<Plan,Count> plans{{
    {A::RaceWindow::Bottom, A::ContainerVtableRva, A::ContainerInputRva, {{A::RaceWindow::Ok, A::RaceWindow::Cancel}}},
    {0, A::Windows[A::Attribute].primaryRva, A::WindowInputRva, {{A::AttributeWindow::Ok, A::AttributeWindow::Cancel}}},
    {0, A::Windows[A::Create].primaryRva, A::WindowInputRva, {{A::CreateWindow::Ok, A::CreateWindow::Cancel}}},
    {0, A::Windows[A::Rotate].primaryRva, A::WindowInputRva, {{A::RotateWindow::Left, A::RotateWindow::Right}}},
}};
struct OwnState {
    bool committed = false, fallback = false, healLogged = false;
    std::array<Box,2> native{}, target{};
    Box captured, last;
    unsigned generation = 0, width = 0, height = 0;
    std::array<uintptr_t,A::CopySlots + 1> table{};
};
std::array<OwnState,Count> own;
uintptr_t Parent(size_t w) { return Object(w) + plans[w].parentOffset; }
uintptr_t TablePtr(size_t w) { return reinterpret_cast<uintptr_t>(&own[w].table[1]); }
uintptr_t Mover(size_t w, size_t i) { return Object(w) + plans[w].controls[i]; }
bool Controlled(size_t w, size_t i) { return Read<uintptr_t>(Mover(w, i)) == base + A::ButtonExVtableRva; }
using HitFn = int(__thiscall*)(void*,int,int);
// Slot 15 of an extended parent: the native test, or any visible moved control (edges inclusive, as sub_6005F0). The controls live in
// the singletons' static storage, so they are read directly.
int __fastcall HitProxy(void* self, void*, int x, int y) {
    if (reinterpret_cast<HitFn>(base + A::HitTestRva)(self, x, y)) return 1;
    for (size_t w = 0; w < Count; ++w) {
        if (!own[w].committed || Parent(w) != reinterpret_cast<uintptr_t>(self)) continue;
        for (size_t i = 0; i < 2; ++i) {
            const int* r = reinterpret_cast<const int*>(Mover(w, i));
            if (r[A::Visible / 4] && x >= r[1] && x <= r[1] + r[3] && y >= r[2] && y <= r[2] + r[4]) return 1;
        }
    }
    return 0;
}
bool Extend(size_t w) {
    const uintptr_t parent = Parent(w), table = base + plans[w].vtableRva, current = Read<uintptr_t>(parent);
    if (current == TablePtr(w)) return true;
    if (current != table || !Readable(table - sizeof(uintptr_t), own[w].table.size() * sizeof(uintptr_t)) ||
        Read<uintptr_t>(table + sizeof(uintptr_t) * A::HitSlot) != base + A::HitTestRva ||
        Read<uintptr_t>(table + sizeof(uintptr_t) * A::InputSlot) != base + plans[w].inputRva) {
        if (Budget(Topic::Own))
            Probe("fallback-parent window=%s vtable=0x%08lX hit=0x%08lX input=0x%08lX", A::Windows[w].name, static_cast<unsigned long>(current - base),
                static_cast<unsigned long>(Read<uintptr_t>(table + sizeof(uintptr_t) * A::HitSlot) - base),
                static_cast<unsigned long>(Read<uintptr_t>(table + sizeof(uintptr_t) * A::InputSlot) - base));
        return false;
    }
    memcpy(own[w].table.data(), reinterpret_cast<const void*>(table - sizeof(uintptr_t)), own[w].table.size() * sizeof(uintptr_t));
    own[w].table[1 + A::HitSlot] = reinterpret_cast<uintptr_t>(&HitProxy);
    return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(parent), static_cast<LONG>(TablePtr(w)), static_cast<LONG>(table)) == static_cast<LONG>(table);
}
void Unextend(size_t w) {
    if (base) InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(Parent(w)), static_cast<LONG>(base + plans[w].vtableRva), static_cast<LONG>(TablePtr(w)));
}
// Size (+12) first, then position (+4), each through the control's own vtable.
bool SetWindowSize(uintptr_t control, int w, int h) {
    const uintptr_t table = Read<uintptr_t>(control);
    if (!table || !Readable(table + 12, sizeof(uintptr_t))) return false;
    const uintptr_t fn = Read<uintptr_t>(table + 12);
    if (!fn || !Readable(fn, 1)) return false;
    using SetFn = void(__thiscall*)(void*, int, int);
    reinterpret_cast<SetFn>(fn)(reinterpret_cast<void*>(control), w, h);
    return true;
}
bool SetWindowPos(uintptr_t control, int x, int y) {
    const uintptr_t table = Read<uintptr_t>(control);
    if (!table || !Readable(table + 4, sizeof(uintptr_t))) return false;
    const uintptr_t fn = Read<uintptr_t>(table + 4);
    if (!fn || !Readable(fn, 1)) return false;
    using SetFn = void(__thiscall*)(void*, int, int);
    reinterpret_cast<SetFn>(fn)(reinterpret_cast<void*>(control), x, y);
    return true;
}
void SetRect(uintptr_t control, const Box& b) {
    SetWindowSize(control, b.w, b.h);
    SetWindowPos(control, b.x, b.y);
}
// Clears hover and press (bits 1|2) through each control's state setter (+112).
void Release(size_t w) {
    using SetState = int(__thiscall*)(void*,short);
    for (size_t i = 0; i < 2; ++i) {
        const uintptr_t control = Mover(w, i);
        const auto flags = Read<unsigned short>(control + A::Flags);
        if (Controlled(w, i) && (flags & 3))
            reinterpret_cast<SetState>(Read<uintptr_t>(Read<uintptr_t>(control) + 112))(reinterpret_cast<void*>(control), static_cast<short>(flags & ~3));
    }
}
void Restore(size_t w, const char* reason) {
    OwnState& o = own[w];
    if (!o.committed) return;
    Release(w);
    const Box p = ReadBox(Parent(w));
    const int dx = p.x - o.captured.x, dy = p.y - o.captured.y;
    unsigned moved = 0;
    for (size_t i = 0; i < 2; ++i) {
        if (!Controlled(w, i)) continue;
        Box b = o.native[i]; b.x += dx; b.y += dy;
        SetRect(Mover(w, i), b);
        moved |= 1u << i;
    }
    Unextend(w);
    o.committed = false;
    if (Budget(Topic::Own)) Probe("ownership-native window=%s reason=%s generation=%u delta=%d,%d moved=0x%X", A::Windows[w].name, reason, o.generation, dx, dy, moved);
}
// The action row of the Lobby and Character Selection (y = H-120s), OK or the rotate pair on it, and the BACK chip top right.
bool Targets(size_t w, const Box& parent, int W, int H, std::array<Box,2>& out) {
    const double s = (std::min)(W / 1366.0, H / 768.0);
    if (s < 0.6) return false;
    const auto px = [s](double v) { return static_cast<int>(std::lround(v * s)); };
    const int m = px(64), row = H - px(120), h = (std::max)(40, px(56));
    const Box ok{W / 2 - px(140), row, px(280), h, 1};
    // Top right, 14 px or more clear of the Attribute window (y 60) so the hover growth never reaches the panel.
    const Box back{W - m - px(132), px(12), px(132), (std::max)(32, px(36)), 1};
    if (row + h + 4 > H) return false;
    if (w == A::Rotate) {
        const int gap = px(16), bw = px(180);
        out[0] = {ok.x - gap - bw, row, bw, h, 1}; out[1] = {ok.x + ok.w + gap, row, bw, h, 1};
        return out[1].x + out[1].w + px(24) <= W - m - px(220);
    }
    out[0] = ok; out[1] = back;
    // The BACK chip must clear the window (Attribute and Create), and the row must clear the native art above it.
    if (w != A::Race && !(back.y + back.h + 12 <= parent.y || back.x + back.w <= parent.x || parent.x + parent.w <= back.x) ) return false;
    if (w == A::Race) { const Box card = ReadBox(Object(w) + A::RaceWindow::Card); return card.y + card.h + 8 <= row; }
    return parent.y + parent.h + 8 <= row;
}
void Own(size_t w, int state, bool ok) {
    OwnState& o = own[w];
    if (!(ok && state == A::StageState[w] && requested.load())) { if (o.committed) Restore(w, ok ? "state" : "failed"); o.fallback = false; return; }
    const Box p = ReadBox(Parent(w));
    const int W = static_cast<int>(width.load()), H = static_cast<int>(height.load());
    if (o.committed) {
        if (static_cast<unsigned>(W) != o.width || static_cast<unsigned>(H) != o.height) { Restore(w, "size"); return; }
        // The slide moves the parent and its children by the same delta; the controls are pinned to the target every frame, so the
        // plates (drawn on the live rectangles) stand on the action row from the first visible frame.
        for (size_t i = 0; i < 2; ++i) {
            const Box b = ReadBox(Mover(w, i));
            if (b.x == o.target[i].x && b.y == o.target[i].y && b.w == o.target[i].w && b.h == o.target[i].h) continue;
            if (!o.healLogged && Budget(Topic::Own)) Probe("pinned window=%s control=%u rect=%d,%d %dx%d parent=%d,%d", A::Windows[w].name, static_cast<unsigned>(i), b.x, b.y, b.w, b.h, p.x, p.y);
            o.healLogged = true;
            SetRect(Mover(w, i), o.target[i]);
        }
        return;
    }
    if (o.fallback && (static_cast<unsigned>(W) != o.width || static_cast<unsigned>(H) != o.height)) o.fallback = false;
    if (o.fallback) return;
    // Commit as soon as the window shows with the camera still: restore is exact at any point of a slide, and the targets don't
    // depend on the parent (the overlap checks use its rest position).
    if (!p.visible || p.w <= 0 || p.h <= 0 || Read<int>(base + A::CameraRva) || (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;
    std::array<Box,2> target{};
    Box rest = p;
    if (w == A::Attribute || w == A::Create) rest.x = W - p.w - 30;
    if (!Targets(w, rest, W, H, target) || !Controlled(w, 0) || !Controlled(w, 1)) {
        o.fallback = true;
        o.width = static_cast<unsigned>(W);
        o.height = static_cast<unsigned>(H);
        if (Budget(Topic::Own)) Probe("fallback-layout window=%s screen=%dx%d parent=%d,%d %dx%d controls=%d%d", A::Windows[w].name, W, H, p.x, p.y, p.w, p.h,
            Controlled(w, 0) ? 1 : 0, Controlled(w, 1) ? 1 : 0);
        return;
    }
    if (!Extend(w)) {
        o.fallback = true;
        o.width = static_cast<unsigned>(W);
        o.height = static_cast<unsigned>(H);
        return;
    }
    o.captured = p;
    for (size_t i = 0; i < 2; ++i) o.native[i] = ReadBox(Mover(w, i));
    Release(w);
    for (size_t i = 0; i < 2; ++i) { o.target[i] = target[i]; SetRect(Mover(w, i), target[i]); }
    o.committed = true; o.healLogged = false; ++o.generation; o.width = static_cast<unsigned>(W); o.height = static_cast<unsigned>(H);
    if (Budget(Topic::Own))
        Probe("ownership-custom window=%s generation=%u parent=%d,%d %dx%d c0=%d,%d %dx%d c1=%d,%d %dx%d", A::Windows[w].name, o.generation, p.x, p.y, p.w, p.h,
            target[0].x, target[0].y, target[0].w, target[0].h, target[1].x, target[1].y, target[1].w, target[1].h);
}

// Identity (design section 3.1): the primary vtable at +0 (or our copy of it, on the windows that are their own parent) and the
// observer at +128.
bool Identified(size_t w) {
    const uintptr_t vtable = Read<uintptr_t>(Object(w));
    const bool primary = vtable == base + A::Windows[w].primaryRva || (w != A::Race && own[w].committed && vtable == TablePtr(w));
    return primary && Read<uintptr_t>(Object(w) + A::Observer) == base + A::Windows[w].observerRva;
}

// The native pieces that stay native: their index (the class icon number for Attribute), or -1.
int Kept(size_t w, uintptr_t child) {
    const uintptr_t o = Object(w);
    if (w == A::Race) return child == o + A::RaceWindow::Card ? 0 : -1;
    if (w == A::Create) return child == o + A::CreateWindow::Edit ? 0 : -1;
    if (w == A::Attribute)
        for (int i = 0; i < 4; ++i) if (child == o + A::AttributeWindow::Icons + A::AttributeWindow::IconStride * static_cast<uintptr_t>(i)) return i;
    return -1;
}
// The well filled under a kept piece, in the native pass: the class icons and the name edit box (the card has none).
bool Well(size_t w, uintptr_t child, Ui::Rect& out) {
    if (w != A::Attribute && w != A::Create) return false;
    const Box b = ReadBox(child);
    if (!b.visible || b.w <= 0 || b.h <= 0) return false;
    out = w == A::Attribute ? Ui::Grow(RectOf(b), Ui::IconWell, Ui::IconWell) : Ui::Grow(RectOf(b), Ui::NameWellX, Ui::NameWellY);
    return true;
}

// Suppression (game thread only). Render decides `armed` for the next frame and FinishFrame hands it over, so a frame whose
// Render did not run is never suppressed. `drawn`: this frame's native draw of the window ran selectively.
std::array<bool,Count> suppress{}, armed{}, drawn{};
// This frame's wrapper calls: count, last argument, child-list length and the kept pieces (bit = Kept index).
struct Calls { unsigned calls = 0, listed = 0, keptMask = 0; int argument = 0; bool broken = false; };
std::array<Calls,Count> frame{};
// Slot 10 of the four windows (sub_633B90): the window sprite, then every child, then the sub-windows. While suppressed, only the
// wells and the kept children draw, in child-list order; the sub-window list (message boxes) still draws, and input never runs
// inside a draw, so every control keeps its native hit test.
int __fastcall WrapDraw(void* self, void*, int argument) {
    const auto original = reinterpret_cast<DrawFn>(base + A::DrawRva);
    const int index = WindowIndex(self);
    if (index < 0 || !requested.load() || !Owner()) return original(self, argument);
    const size_t w = static_cast<size_t>(index);
    Calls& c = frame[w];
    ++c.calls; c.argument = argument;
    if (!suppress[w] || !Read<int>(Object(w) + A::Visible)) return original(self, argument);
    const uintptr_t list = Object(w) + A::ChildList, head = Read<uintptr_t>(list + 4);
    std::array<uintptr_t,8> keep{}; size_t kept = 0; unsigned mask = 0, walked = 0;
    uintptr_t node = head ? Read<uintptr_t>(head) : 0;
    for (; node && node != head && walked < A::ListLimit; ++walked, node = Read<uintptr_t>(node)) {
        const uintptr_t child = Read<uintptr_t>(node + 8);
        const int k = child ? Kept(w, child) : -1;
        if (k >= 0 && kept < keep.size()) { keep[kept++] = child; mask |= 1u << k; }
    }
    // A list longer than the bound, or a broken link: this frame stays native.
    if (node != head) { c.broken = true; return original(self, argument); }
    if (fillReady.load()) {
        for (size_t i = 0; i < kept; ++i) {
            Ui::Rect r;
            if (Well(w, keep[i], r)) Hooks::NativeRect::shared.Fill(
                r.x, r.y, r.x + r.w, r.y + r.h, static_cast<int>(WellColour));
        }
    }
    for (size_t i = 0; i < kept; ++i) {
        const uintptr_t slot = Read<uintptr_t>(keep[i]) ? Read<uintptr_t>(Read<uintptr_t>(keep[i]) + A::DrawSlot) : 0;
        if (slot) reinterpret_cast<DrawFn>(slot)(reinterpret_cast<void*>(keep[i]), 2);
    }
    if (argument) reinterpret_cast<SubWindowsFn>(base + A::SubWindowsRva)(self);
    c.listed = walked; c.keptMask = mask; drawn[w] = true;
    return 1;
}
uintptr_t Slot(size_t w) { return base + A::Windows[w].primaryRva + A::DrawSlot; }
// Each slot is patched on its own after its value check; a slot another patcher holds leaves that window native.
unsigned PatchSlots() {
    unsigned count = 0;
    for (size_t w = 0; w < Count; ++w) {
        const uintptr_t slot = Slot(w);
        if (!Readable(slot, sizeof(uintptr_t)) || Read<uintptr_t>(slot) != base + A::DrawRva) {
            Probe("fallback-slot window=%s value=0x%08lX", A::Windows[w].name, static_cast<unsigned long>(Read<uintptr_t>(slot)));
            continue;
        }
        DWORD previous = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &previous)) {
            Probe("fallback-protect window=%s error=%lu", A::Windows[w].name, GetLastError()); continue;
        }
        InterlockedExchange(reinterpret_cast<volatile LONG*>(slot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&WrapDraw)));
        DWORD ignored = 0; VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), previous, &ignored);
        patched[w] = true; ++count;
    }
    return count;
}
// Only slots that still hold our wrapper are restored.
void UnpatchSlots() {
    if (!slotsPatched.exchange(false)) return;
    for (size_t w = 0; w < Count; ++w) {
        if (!patched[w]) continue;
        const uintptr_t slot = Slot(w);
        DWORD previous = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &previous)) continue;
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(slot), static_cast<LONG>(base + A::DrawRva),
            static_cast<LONG>(reinterpret_cast<uintptr_t>(&WrapDraw)));
        DWORD ignored = 0; VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), previous, &ignored);
        patched[w] = false;
    }
}

// Copies a native string, bounded by `size` and by the memory region it lives in.
size_t CopyString(uintptr_t address, char* out, size_t size) {
    out[0] = 0;
    const size_t room = SafeRead::Room(address);
    if (!room) return 0;
    const char* text = reinterpret_cast<const char*>(address);
    size_t n = 0;
    while (n + 1 < size && n < room && text[n]) { out[n] = text[n]; ++n; }
    out[n] = 0;
    return n;
}
// Design section 3.4: cut at the first control character, trim spaces and a trailing ':', ASCII upper case, CP_ACP to UTF-8.
// The case change runs on the wide text, so a double-byte character is never touched.
std::string Clean(const char* text, size_t length) {
    wchar_t wide[256];
    const int n = length ? MultiByteToWideChar(CP_ACP, 0, text, static_cast<int>((std::min)(length, size_t{255})), wide, 256) : 0;
    if (n <= 0) return {};
    int end = 0; while (end < n && wide[end] >= 0x20) ++end;
    int begin = 0; while (begin < end && wide[begin] == L' ') ++begin;
    while (end > begin && (wide[end - 1] == L' ' || wide[end - 1] == L':')) --end;
    if (end <= begin) return {};
    for (int i = begin; i < end; ++i) if (wide[i] >= L'a' && wide[i] <= L'z') wide[i] = static_cast<wchar_t>(wide[i] - 32);
    char out[768];
    const int m = WideCharToMultiByte(CP_UTF8, 0, wide + begin, end - begin, out, sizeof(out), nullptr, nullptr);
    return m > 0 ? std::string(out, static_cast<size_t>(m)) : std::string{};
}
// Through sub_5DE430's address, so ClientStrings overrides apply. Cached until the next 12 -> 13.
std::map<unsigned,std::string> strings;
const std::string& NativeString(unsigned id) {
    const auto found = strings.find(id);
    if (found != strings.end()) return found->second;
    const char* raw = reinterpret_cast<StringFn>(base + A::GetStringRva)(reinterpret_cast<void*>(base + A::StringsRva), id);
    char text[256];
    const size_t n = CopyString(reinterpret_cast<uintptr_t>(raw), text, sizeof(text));
    std::string& value = strings[id] = Clean(text, n);
    if (Budget(Topic::Data)) Probe("string id=0x%X bytes=%u utf8=%u", id, static_cast<unsigned>(n), static_cast<unsigned>(value.size()));
    return value;
}
// The current item of each Create row (row+552 -> node, node+8 -> char*), converted only when its bytes change.
struct RowText { char raw[64] = {}; size_t n = 0; bool known = false; std::string text; };
std::array<RowText,A::CreateWindow::RowCount> rowTexts;
const std::string& RowItem(size_t j, uintptr_t row) {
    RowText& t = rowTexts[j];
    char raw[64] = {}; size_t n = 0;
    const uintptr_t node = Read<uintptr_t>(row + A::CreateWindow::RowCurrent);
    if (Read<unsigned>(row + A::CreateWindow::RowItems) && node && node != Read<uintptr_t>(row + A::CreateWindow::RowHead))
        n = CopyString(Read<uintptr_t>(node + A::CreateWindow::NodeValue), raw, sizeof(raw));
    if (!t.known || t.n != n || memcmp(t.raw, raw, n)) {
        memcpy(t.raw, raw, sizeof(raw)); t.n = n; t.known = true; t.text = Clean(raw, n);
        if (Budget(Topic::Data)) Probe("row %u bytes=%u utf8=%u", static_cast<unsigned>(j), static_cast<unsigned>(n), static_cast<unsigned>(t.text.size()));
    }
    return t.text;
}

unsigned State(unsigned short flags) { return (flags & 4) ? 3u : (!(flags & 1) ? 0u : ((flags & 2) ? 2u : 1u)); }
Ui::Control ReadControl(uintptr_t window, unsigned id) {
    const Box b = ReadBox(window);
    Ui::Control c;
    c.rect = RectOf(b); c.state = State(Read<unsigned short>(window + A::Flags)); c.shown = b.visible && b.w > 0 && b.h > 0;
    if (id) c.label = NativeString(id);
    return c;
}
Ui::Line ReadLine(uintptr_t window, unsigned id) {
    const Box b = ReadBox(window);
    Ui::Line l;
    l.rect = RectOf(b); l.shown = b.visible != 0;
    if (id) l.text = NativeString(id);
    return l;
}
// Visible sub-windows (+188, a std::list {allocator, head, size}): a native message box over the screen.
unsigned SubWindows(size_t w) {
    const uintptr_t list = Object(w) + 188, head = Read<uintptr_t>(list + 4);
    unsigned visible = 0;
    uintptr_t node = head ? Read<uintptr_t>(head) : 0;
    for (int i = 0; node && node != head && i < 16; ++i, node = Read<uintptr_t>(node)) {
        const uintptr_t window = Read<uintptr_t>(node + 8);
        if (window && Read<int>(window + A::Visible)) ++visible;
    }
    return visible;
}

// Esc is the stage's CANCEL (Race, Attribute, Create): slot 14 of each primary vtable is the key path. The wrapper hands the native
// Cancel handler the event a click on the Cancel control posts, only at a time when that click would be accepted: the stage's own
// state, the window shown, no message box, the game in the foreground, the control shown and enabled. Everything else passes.
using KeyFn = int(__thiscall*)(void*,int,int,int,int);
constexpr size_t KeyCount = 3;
std::array<bool,KeyCount> keyPatched{};
bool EscapeCancel(size_t w) {
    const uintptr_t o = Object(w), cancel = o + A::CancelOffset[w], observer = o + A::Observer;
    const uintptr_t handler = Read<uintptr_t>(Read<uintptr_t>(observer));
    if (Read<int>(base + A::StateRva) != A::StageState[w] || !Read<int>(o + A::Visible) || SubWindows(w) || !NativeGuardClear() ||
        GetForegroundWindow() != g_hGameWindow) return false;
    const unsigned short flags = Read<unsigned short>(cancel + A::Flags);
    if (!Read<int>(cancel + A::Visible) || (flags & 4) || handler != base + A::HandlerRva[w] || Read<uintptr_t>(cancel) != base + A::ButtonExVtableRva) {
        if (Budget(Topic::Key)) Probe("escape-refused window=%s cancelVisible=%d flags=0x%X handler=0x%08lX", A::Windows[w].name, Read<int>(cancel + A::Visible), flags,
            static_cast<unsigned long>(handler - base));
        return false;
    }
    uint8_t event[16] = {};
    const uintptr_t sender = cancel; const unsigned short kind = 4;
    memcpy(event, &sender, sizeof(sender)); memcpy(event + 4, &kind, sizeof(kind));
    if (Budget(Topic::Key)) Probe("escape window=%s state=%d", A::Windows[w].name, Read<int>(base + A::StateRva));
    reinterpret_cast<void(__thiscall*)(void*,const void*)>(handler)(reinterpret_cast<void*>(observer), event);
    return true;
}
template<size_t W> int __fastcall WrapKey(void* self, void*, int window, int message, int key, int extra) {
    if (requested.load() && reinterpret_cast<uintptr_t>(self) == Object(W) && Owner()) {
        static unsigned seen = 0;
        if (message == WM_KEYDOWN && seen++ < 12 && Budget(Topic::Key)) Probe("key window=%s message=%d key=%d", A::Windows[W].name, message, key);
        if (message == WM_KEYDOWN && key == VK_ESCAPE && EscapeCancel(W)) return 1;
    }
    return reinterpret_cast<KeyFn>(base + A::KeyRva[W])(self, window, message, key, extra);
}
const std::array<uintptr_t,KeyCount> keyWrappers{{reinterpret_cast<uintptr_t>(&WrapKey<0>), reinterpret_cast<uintptr_t>(&WrapKey<1>), reinterpret_cast<uintptr_t>(&WrapKey<2>)}};
uintptr_t KeySlotAddress(size_t w) { return base + A::Windows[w].primaryRva + A::KeySlot; }
void PatchKeys() {
    for (size_t w = 0; w < KeyCount; ++w) {
        const uintptr_t slot = KeySlotAddress(w);
        if (!Readable(slot, sizeof(uintptr_t)) || Read<uintptr_t>(slot) != base + A::KeyRva[w]) {
            Probe("fallback-key-slot window=%s value=0x%08lX", A::Windows[w].name, static_cast<unsigned long>(Read<uintptr_t>(slot))); continue;
        }
        DWORD previous = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &previous)) continue;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(slot), static_cast<LONG>(keyWrappers[w]));
        DWORD ignored = 0; VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), previous, &ignored);
        keyPatched[w] = true;
    }
}
void UnpatchKeys() {
    for (size_t w = 0; w < KeyCount; ++w) {
        if (!keyPatched[w]) continue;
        const uintptr_t slot = KeySlotAddress(w);
        DWORD previous = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &previous)) continue;
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(slot), static_cast<LONG>(base + A::KeyRva[w]), static_cast<LONG>(keyWrappers[w]));
        DWORD ignored = 0; VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), previous, &ignored);
        keyPatched[w] = false;
    }
}

void CaptureRace(Ui::RaceScreen& s) {
    namespace R = A::RaceWindow;
    const uintptr_t o = Object(A::Race);
    s.top = RectOf(ReadBox(o + R::Top)); s.bottom = RectOf(ReadBox(o + R::Bottom));
    const Box card = ReadBox(o + R::Card);
    s.card = RectOf(card);
    s.cardShown = card.visible && (frame[A::Race].keptMask & 1);
    const uint32_t colour = Read<uint32_t>(o + R::Card + A::Colour);
    s.cardAlpha = static_cast<float>(colour >> 24) / 255.0f;
    for (size_t i = 0; i < 3; ++i) s.tabs[i] = ReadControl(o + R::Tabs[i], R::TabStrings[i]);
    s.ok = ReadControl(o + R::Ok, R::OkString); s.cancel = ReadControl(o + R::Cancel, R::CancelString);
    const int selected = Read<int>(o + R::Selected);
    s.selected = selected >= 0 && selected < 3 ? selected : -1;
    // Logged on a race change and when the card fade starts or ends (not every fade frame).
    static bool lastOpaque = false; static int lastSelected = -2;
    const bool opaque = (colour >> 24) == 255;
    if ((opaque != lastOpaque || selected != lastSelected) && Budget(Topic::Data))
        Probe("race selected=%d card=%d,%d %dx%d visible=%d colour=0x%08X", selected, card.x, card.y, card.w, card.h, card.visible, colour);
    lastOpaque = opaque; lastSelected = selected;
}
void CaptureAttribute(Ui::AttributeScreen& s) {
    namespace T = A::AttributeWindow;
    const uintptr_t o = Object(A::Attribute);
    s.window = RectOf(ReadBox(o));
    s.title = NativeString(T::TitleString);
    s.heading = ReadLine(o + T::Heading, T::HeadingString);
    for (size_t i = 0; i < 4; ++i) {
        s.icons[i] = ReadControl(o + T::Icons + T::IconStride * i, 0);
        s.icons[i].shown = s.icons[i].shown && (frame[A::Attribute].keptMask & (1u << i));
    }
    const unsigned selected = Read<uint8_t>(o + T::Class), race = Read<uint8_t>(o + T::RaceIndex);
    const bool valid = selected < 4 && race < 3;
    s.selected = selected < 4 ? static_cast<int>(selected) : -1;
    s.name = ReadLine(o + T::NameLine, selected < 4 ? T::NameBase + 2 * selected : 0);
    s.note = ReadLine(o + T::NoteLine, selected < 4 ? T::NameBase + 1 + 2 * selected : 0);
    for (size_t i = 0; i < 3; ++i) s.sections[i] = ReadLine(o + T::Sections + T::SectionStride * i, T::SectionStrings[i]);
    auto bar = [&](Ui::Bar& b, uintptr_t label, unsigned id, uintptr_t track, uintptr_t value) {
        b.label = ReadLine(o + label, id);
        const Box t = ReadBox(o + track);
        b.track = RectOf(t);
        const float v = valid ? Read<float>(o + value) : 0.0f;
        b.value = std::isfinite(v) ? v : 0.0f;
        b.shown = valid && t.visible && t.w > 0 && t.h > 0;
    };
    for (uintptr_t i = 0; i < 3; ++i)
        bar(s.bars[i], T::StatusLabels + T::LabelStride * i, T::StatusStrings[i], T::StatusBars + T::BarStride * i, T::StatusValues + 48 * race + 12 * selected + 4 * i);
    for (uintptr_t k = 0; k < 6; ++k)
        bar(s.bars[3 + k], T::CombatLabels + T::LabelStride * k, k == 2 && race < 3 ? T::CombatRaceStrings[race] : T::CombatStrings[k],
            T::CombatBars + T::BarStride * k, T::CombatValues + 96 * race + 24 * selected + 4 * k);
    for (uintptr_t j = 0; j < 3; ++j)
        bar(s.bars[9 + j], T::CraftLabels + T::LabelStride * j, T::CraftStrings[j], T::CraftBars + T::BarStride * j, T::CraftValues + 48 * race + 12 * selected + 4 * j);
    s.ok = ReadControl(o + T::Ok, T::OkString); s.cancel = ReadControl(o + T::Cancel, T::CancelString);
    static unsigned lastPair = ~0u;
    if ((selected | race << 8) != lastPair && Budget(Topic::Data))
        Probe("attribute class=%u race=%u icons=0x%X window=%d,%d %dx%d", selected, race, frame[A::Attribute].keptMask, s.window.x, s.window.y, s.window.w, s.window.h);
    lastPair = selected | race << 8;
}
void CaptureCreate(Ui::CreateScreen& s) {
    namespace C = A::CreateWindow;
    const uintptr_t o = Object(A::Create);
    s.window = RectOf(ReadBox(o));
    const Box edit = ReadBox(o + C::Edit);
    s.well = Ui::Grow(RectOf(edit), Ui::NameWellX, Ui::NameWellY);
    s.wellShown = edit.visible && edit.w > 0 && edit.h > 0 && (frame[A::Create].keptMask & 1);
    s.title = NativeString(C::TitleString);
    s.heading = ReadLine(o + C::Heading, C::HeadingString);
    s.nameLabel = ReadLine(o + C::NameLabel, C::NameString);
    for (size_t j = 0; j < C::RowCount; ++j) {
        const uintptr_t row = o + C::Rows + C::RowStride * j;
        Ui::CreateRow& r = s.rows[j];
        r.shown = Read<int>(row + A::Visible) != 0;
        r.left = ReadControl(row + C::RowLeft, 0); r.right = ReadControl(row + C::RowRight, 0);
        r.value.rect = RectOf(ReadBox(row + C::RowLabel));
        r.value.text = RowItem(j, row);
        r.value.shown = r.shown;
    }
    s.ok = ReadControl(o + C::Ok, C::OkString); s.cancel = ReadControl(o + C::Cancel, C::CancelString);
}
void CaptureRotate(Ui::RotateScreen& s) {
    namespace T = A::RotateWindow;
    const uintptr_t o = Object(A::Rotate);
    s.bar = RectOf(ReadBox(o + T::Bar));
    s.left = ReadControl(o + T::Left, T::LeftString); s.right = ReadControl(o + T::Right, T::RightString);
}


std::array<unsigned,Count> lastFailed{{~0u, ~0u, ~0u, ~0u}}, lastDraw{};
std::array<bool,Count> wasDrawn{};
Ui::Presentation presentation;
void SyncCreationBounds(int state) {
    if (!slotsPatched.load() || !device.load()) return;
    if (state != 13 && state != 16 && state != 17) return;
    RECT client{};
    if (!g_hGameWindow || !GetClientRect(g_hGameWindow, &client)) return;
    const unsigned curW = width.load(), curH = height.load();
    if (curW == 0 || curH == 0) return;
    if (client.right != static_cast<LONG>(curW) || client.bottom != static_cast<LONG>(curH)) return;
    const int targetW = static_cast<int>(curW), targetH = static_cast<int>(curH);

    for (size_t w = 0; w < Count; ++w) {
        if (own[w].committed && (own[w].width != curW || own[w].height != curH)) {
            Restore(w, "size");
        }
    }

    if (Read<int>(base + A::CameraRva) != 0 || Read<int>(base + A::SlideScreenRva) != A::SlideIdle) return;

    if (state == 13 && !own[A::Race].committed && Identified(A::Race)) {
        const uintptr_t obj = Object(A::Race);
        const Box root = ReadBox(obj);
        if (root.w != targetW || root.h != targetH) {
            SetWindowSize(obj, targetW, targetH);
        }
        if (Read<int>(obj + A::Visible)) {
            const Box top = ReadBox(obj + A::RaceWindow::Top);
            if (top.visible && top.w > 0 && top.h > 0 && top.y == 10) {
                const int wantTopX = (targetW - top.w) / 2;
                if (top.x != wantTopX) {
                    SetWindowPos(obj + A::RaceWindow::Top, wantTopX, 10);
                }
            }
            const Box bot = ReadBox(obj + A::RaceWindow::Bottom);
            if (bot.visible && bot.w > 0 && bot.h > 0 && bot.y > 0) {
                const int wantBotX = (targetW - bot.w) / 2;
                const int wantBotY = targetH - bot.h - 10;
                if (bot.x != wantBotX || bot.y != wantBotY) {
                    SetWindowPos(obj + A::RaceWindow::Bottom, wantBotX, wantBotY);
                }
                const Box card = ReadBox(obj + A::RaceWindow::Card);
                const Box tab0 = ReadBox(obj + A::RaceWindow::Tabs[0]);
                if (card.visible && tab0.w > 0 && tab0.h > 0) {
                    const int availH = wantBotY - tab0.y - tab0.h - 70;
                    const int cardH = (availH < 482 && availH > 64) ? availH : 482;
                    const int cardW = (cardH < 482) ? (cardH * 740 / 482) : 740;
                    if (card.w != cardW || card.h != cardH) {
                        SetWindowSize(obj + A::RaceWindow::Card, cardW, cardH);
                    }
                    const int wantCardX = (targetW - cardW) / 2;
                    const int wantCardY = (targetH - cardH) / 2;
                    if (card.x != wantCardX || card.y != wantCardY) {
                        SetWindowPos(obj + A::RaceWindow::Card, wantCardX, wantCardY);
                    }
                }
            }
        }
    } else if (state == 16 && !own[A::Attribute].committed && Identified(A::Attribute)) {
        const uintptr_t obj = Object(A::Attribute);
        const Box attr = ReadBox(obj);
        if (attr.visible && attr.w > 0 && attr.h > 0) {
            const int wantX = targetW - attr.w - 30;
            const int wantY = static_cast<int>(static_cast<double>(targetH - attr.h) * 0.2);
            if (attr.x != wantX || attr.y != wantY) {
                SetWindowPos(obj, wantX, wantY);
            }
        }
    } else if (state == 17) {
        if (!own[A::Create].committed && Identified(A::Create)) {
            const uintptr_t obj = Object(A::Create);
            const Box cr = ReadBox(obj);
            if (cr.visible && cr.w > 0 && cr.h > 0) {
                const int wantX = targetW - cr.w - 30;
                const int wantY = static_cast<int>(static_cast<double>(targetH - cr.h) * 0.4);
                if (cr.x != wantX || cr.y != wantY) {
                    SetWindowPos(obj, wantX, wantY);
                }
            }
        }
        if (!own[A::Rotate].committed && Identified(A::Rotate)) {
            const uintptr_t obj = Object(A::Rotate);
            const Box rot = ReadBox(obj);
            if (rot.visible && rot.w > 0 && rot.h > 0) {
                const int wantX = (targetW - rot.w) / 2;
                const int wantY = targetH - rot.h - 10;
                if (rot.x != wantX || rot.y != wantY) {
                    SetWindowPos(obj, wantX, wantY);
                }
            }
        }
    }
}

void Present(int state) {
    SyncCreationBounds(state);
    // Bits: 1 slot, 2 device, 4 fonts, 8 identity, 16 state.
    const bool ready = Ui::Ready(), creation = state == 12 || state == 13 || state == 16 || state == 17;
    for (size_t w = 0; w < Count; ++w) {
        unsigned failed = 0;
        if (!patched[w]) failed |= 1;
        if (!device.load()) failed |= 2;
        if (!ready) failed |= 4;
        if (!Identified(w)) failed |= 8;
        if (!creation) failed |= 16;
        if (failed != lastFailed[w] && Budget(Topic::Identity)) Probe("armed window=%s armed=%d failed=0x%X state=%d", A::Windows[w].name, failed ? 0 : 1, failed, state);
        lastFailed[w] = failed;
        armed[w] = !failed;
        Own(w, state, !failed);
        const Calls& c = frame[w];
        // U1/U2: wrapper calls per frame, the argument, the list length and the kept pieces.
        const unsigned packed = (std::min)(c.calls, 15u) | static_cast<unsigned>(c.argument & 15) << 4 | (std::min)(c.listed, 255u) << 8 |
            c.keptMask << 16 | (drawn[w] ? 1u : 0u) << 24 | (c.broken ? 1u : 0u) << 25;
        if (packed != lastDraw[w] && (c.calls || drawn[w]) && Budget(Topic::Draw))
            Probe("draw window=%s state=%d calls=%u argument=%d listed=%u kept=0x%X drawn=%d broken=%d fill=%d", A::Windows[w].name, state, c.calls,
                c.argument, c.listed, c.keptMask, drawn[w] ? 1 : 0, c.broken ? 1 : 0, fillReady.load() ? 1 : 0);
        if (c.calls || drawn[w]) lastDraw[w] = packed;
        if (c.broken && Budget(Topic::Fail)) Probe("fallback-list window=%s state=%d", A::Windows[w].name, state);
        if (suppress[w] && c.calls && !drawn[w] && Read<int>(Object(w) + A::Visible) && Budget(Topic::Fail))
            Probe("draw-missed window=%s state=%d", A::Windows[w].name, state);
        // Each appearance of a window restarts its entrance.
        if (drawn[w] && !wasDrawn[w]) ++presentation.entries[w];
        wasDrawn[w] = drawn[w];
    }
    if (!drawn[A::Race] && !drawn[A::Attribute] && !drawn[A::Create] && !drawn[A::Rotate]) return;
    Ui::Presentation& p = presentation;
    for (size_t w = 0; w < Count; ++w) p.custom[w] = own[w].committed;
    p.race.shown = drawn[A::Race]; p.attribute.shown = drawn[A::Attribute]; p.create.shown = drawn[A::Create]; p.rotate.shown = drawn[A::Rotate];
    if (p.race.shown) CaptureRace(p.race);
    if (p.attribute.shown) CaptureAttribute(p.attribute);
    if (p.create.shown) CaptureCreate(p.create);
    if (p.rotate.shown) CaptureRotate(p.rotate);
    unsigned subWindows = 0;
    for (size_t w = 0; w < Count; ++w) if (drawn[w]) subWindows += SubWindows(w);
    p.modal = subWindows > 0 || !NativeGuardClear();
    static bool lastModal = false;
    if (p.modal != lastModal && Budget(Topic::State)) Probe("modal %d sub-windows=%u state=%d", p.modal ? 1 : 0, subWindows, state);
    lastModal = p.modal;
    p.width = static_cast<int>(width.load()); p.height = static_cast<int>(height.load());
    Ui::Render(p);
}
}
RecreateCharacterCreation& RecreateCharacterCreation::Get() { static RecreateCharacterCreation module; return module; }
const char* RecreateCharacterCreation::Name() const { return ModNames::RecreateCharacterCreation; }
void RecreateCharacterCreation::SetEnabled(bool value) { requested.store(value); IClientMod::SetEnabled(value); }
void RecreateCharacterCreation::Init() {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    Probe("probe-build phase=V2-final base=0x%08lX log=%d", static_cast<unsigned long>(base), g_bEnableLog ? 1 : 0);
    // The wrapper calls the sub-window draw itself, so a changed prologue leaves every window native.
    if (!Matches(A::SubWindowsRva, A::SubWindowsBytes)) {
        Probe("fallback-signature sub-windows address=0x%08lX", static_cast<unsigned long>(base + A::SubWindowsRva)); return;
    }
    // Without the fill the wells stay open (the scene shows through around the kept pieces); everything else still works.
    fillReady.store(Hooks::NativeRect::shared.Ready());
    Probe("fill-ready %d owner=BorderGradeTooltip route=verified-original", fillReady.load() ? 1 : 0);
    const unsigned count = PatchSlots();
    slotsPatched.store(count > 0);
    PatchKeys();
    Probe("slots-patched %u", count);
}
void RecreateCharacterCreation::Update(int /*state*/) {}
void RecreateCharacterCreation::Render(int state) {
    if (!slotsPatched.load() || !requested.load() || !Owner()) return;
    static int observed = -1;
    if (state != observed) {
        if (Budget(Topic::State)) Probe("game-state from=%d to=%d device=%d ready=%d", observed, state, device.load() ? 1 : 0, Ui::Ready() ? 1 : 0);
        // A fresh creation run reads the strings again (ClientStrings overrides may have changed since).
        if (state == 13 && observed == 12) { strings.clear(); for (auto& t : rowTexts) t = RowText{}; }
        observed = state;
    }
    Present(state);
}
// Called on another thread at exit: each slot that still holds the wrapper goes back with a CAS.
void RecreateCharacterCreation::Shutdown() { requested.store(false); UnpatchSlots(); UnpatchKeys(); for (size_t w = 0; w < Count; ++w) Unextend(w); }
void RecreateCharacterCreation::DeviceReady(bool ready) { device.store(ready); }
void RecreateCharacterCreation::ObserveEndScene(unsigned w, unsigned h) { width.store(w); height.store(h); }
// The registry stops calling Render once the mod is disabled (or crashed): nothing is armed, so the next frame draws natively.
void RecreateCharacterCreation::FinishFrame() {
    SafeRead::AdvanceFrame();
    const bool on = requested.load();
    // A disabled mod no longer renders, so the controls go back from here.
    if (!on && Owner()) for (size_t w = 0; w < Count; ++w) Restore(w, "disabled");
    for (size_t w = 0; w < Count; ++w) { suppress[w] = armed[w] && on; armed[w] = false; drawn[w] = false; frame[w] = Calls{}; }
}
}
