#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/RecreateHudGauges.h"
#include "addresses/RecreateHudGauges.h"
#include "hooks/D3D.h"
#include "protocol/ModNames.h"
#include "ui/RecreateHudGauges.h"
#include "backends/imgui_impl_dx9.h"
#include "imgui.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace Mods {
namespace {
namespace A = Addresses::RecreateHudGauges;
using AlphaFn = int(__thiscall*)(void*, float, int);
using PlainFn = int(__thiscall*)(void*, int);
constexpr int InGameState = 20;
constexpr wchar_t FlagPath[] = L"Synaptix\\hud_gauges_native.flag";
// Value mode of the gauge bars: the flag file exists while the percentage mode is on (kept between sessions, same pattern as the native flag).
constexpr wchar_t PercentFlagPath[] = L"Synaptix\\hud_gauges_percent.flag";

// Bottom bar plate: the flag file keeps the native body, sides and wings while the rest of the HUD stays recreated.
constexpr wchar_t BarFlagPath[] = L"Synaptix\\hud_bottom_native.flag";
// Quick slot rows 2-5: same pattern, the flag file keeps the native row frames.
constexpr wchar_t RowsFlagPath[] = L"Synaptix\\hud_rows_native.flag";

uintptr_t base = 0;
AlphaFn originalAlpha = nullptr; PlainFn originalPlain = nullptr;
std::atomic<bool> requested{true}, patched{false}, pvpPatched{false}, pcbangPatched{false}, hotkeyPatched{false}, linkPatched{false}, native{false}, barNative{false}, rowsNative{false}, fault{false}, percentMode{false};
std::atomic<int> gameState{0};
DWORD ownerThread = 0;
bool threadFault = false;

// Probe build: every record is bounded, per topic and in total, so a long session cannot grow the log.
enum class Topic : size_t { Init, State, Gate, Submit, Stats, Fault, Count };
constexpr unsigned limits[static_cast<size_t>(Topic::Count)] = {16, 40, 24, 12, 10, 8};
unsigned spent[static_cast<size_t>(Topic::Count)] = {};
std::mutex probeMutex;
constexpr bool kProbeEnabled = false;
unsigned records = 0;
void Probe(const char* format, ...) {
    (void)format;
    return;
    std::lock_guard<std::mutex> lock(probeMutex);
    if (records >= 200) return;
    ++records;
    char line[320];
    int n = snprintf(line, sizeof(line), "%llu [RecreateHudGauges] ", GetTickCount64());
    if (n < 0) return;
    va_list args; va_start(args, format);
    const int body = vsnprintf(line + n, sizeof(line) - n - 2, format, args);
    va_end(args);
    n += body < 0 ? 0 : (std::min)(body, static_cast<int>(sizeof(line)) - n - 3);
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    OutputDebugStringA(line);
    if (!g_bEnableLog) return;
    static HANDLE file = CreateFileW(L"Synaptix\\RecreateHudGauges-probe.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) { DWORD written = 0; WriteFile(file, line, static_cast<DWORD>(n), &written, nullptr); }
}
bool Budget(Topic topic) {
    unsigned& used = spent[static_cast<size_t>(topic)];
    if (used >= limits[static_cast<size_t>(topic)]) return false;
    ++used; return true;
}
using SafeRead::Readable;
template<typename T> T Read(uintptr_t address) { T value{}; if (Readable(address, sizeof(T))) memcpy(&value, reinterpret_cast<void*>(address), sizeof(T)); return value; }
bool Owner() {
    const DWORD current = GetCurrentThreadId();
    if (!ownerThread) ownerThread = current;
    if (ownerThread != current) { if (!threadFault) Probe("fallback-thread owner=%lu current=%lu", ownerThread, current); threadFault = true; return false; }
    return true;
}

// Per-second cost of the in-pass submit (game thread only; Render folds it into the log).
double QpcMicros() {
    static const double scale = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return 1.0e6 / static_cast<double>(f.QuadPart); }();
    LARGE_INTEGER t{}; QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * scale;
}
// Stage G Rev4: Cache animation timestamp once per frame so multiple HUD submits share a single QPC call.
double FrameTimeMicros() {
    static uint32_t s_gen = 0u;
    static double s_now = 0.0;
    const uint32_t gen = SafeRead::CurrentFrameGen();
    if (s_gen != gen) {
        s_gen = gen;
        s_now = QpcMicros();
    }
    return s_now;
}
struct Stats { unsigned submits = 0; double total = 0, worst = 0; unsigned vtx = 0, idx = 0; } stats;
// Calls of the window since the last stats record: per slot and why a plain call was not turned into the panel.
struct Calls { unsigned bar = 0, exp = 0, pcbang = 0, pvp = 0, pvpSubmits = 0, plain = 0, alpha = 0, native = 0, identity = 0, hidden = 0, rejected = 0; int plainArg = 0, alphaMode = 0; } calls;

namespace Ui = UI::RecreateHudGauges;
bool ReadValues(uintptr_t gauge, Ui::Params& p) {
    const uintptr_t player = Read<uintptr_t>(base + A::PlayerPointerRva);
    if (!player || !Readable(player + A::MaxHp, A::Dp + 4 - A::MaxHp)) return false;
    p.hp = {Read<int>(player + A::Hp), Read<int>(player + A::MaxHp)};
    p.fp = {Read<int>(player + A::Fp), Read<int>(player + A::MaxFp)};
    p.sp = {Read<int>(player + A::Sp), Read<int>(player + A::MaxSp)};
    p.dp = {Read<int>(player + A::Dp), Read<int>(player + A::MaxDp)};
    p.level = Read<uint8_t>(gauge + A::LevelOffset);
    return true;
}

// Cursor in game pixels, only while the game window is the foreground window and the cursor is inside its client area.
// Stage G: Cached once per frame (keyed on SafeRead::CurrentFrameGen()) to avoid redundant USER32 syscalls.
bool CursorInGame(float& cx, float& cy) {
    thread_local uint32_t s_cachedGen = 0u;
    thread_local bool s_cachedInside = false;
    thread_local float s_cachedX = 0.0f, s_cachedY = 0.0f;
    const uint32_t gen = SafeRead::CurrentFrameGen();
    if (s_cachedGen != gen) {
        s_cachedGen = gen;
        s_cachedInside = false;
        if (g_hGameWindow && GetForegroundWindow() == g_hGameWindow) {
            POINT point{}; RECT client{};
            if (GetCursorPos(&point) && ScreenToClient(g_hGameWindow, &point) && GetClientRect(g_hGameWindow, &client) &&
                point.x >= 0 && point.y >= 0 && point.x < client.right && point.y < client.bottom) {
                s_cachedX = static_cast<float>(point.x);
                s_cachedY = static_cast<float>(point.y);
                s_cachedInside = true;
            }
        }
    }
    if (!s_cachedInside) return false;
    cx = s_cachedX; cy = s_cachedY;
    return true;
}
// Value-mode chip: a click that starts on the chip flips the mode and stores it in the flag file. The native gauge sits under the chip
// band without a control of its own, so the click has nothing else to do.
bool UpdateChip(float x, float y) {
    static bool previousDown = false;
    float cx = 0, cy = 0;
    const bool inside = CursorInGame(cx, cy), hover = inside && Ui::ChipContains(x, y, cx, cy);
    // Stage G Rev4: Poll VK_LBUTTON every frame while hovering (crisp clicks), throttle to every 4th frame otherwise.
    bool down = previousDown;
    if (!inside) {
        down = false;
    } else if (hover || (SafeRead::CurrentFrameGen() & 3u) == 0u) {
        down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    }
    if (hover && down && !previousDown) {
        const bool next = !percentMode.load();
        percentMode.store(next);
        if (next) { HANDLE file = CreateFileW(PercentFlagPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (file != INVALID_HANDLE_VALUE) CloseHandle(file); }
        else DeleteFileW(PercentFlagPath);
        if (Budget(Topic::Gate)) Probe("value-mode %s", next ? "percent" : "values");
    }
    previousDown = down;
    return hover;
}

ImDrawList* list = nullptr;
ImDrawData data;
Ui::Motion motion;
double lastSubmit = 0;
// Builds the gauge into the private draw list and submits it with the DX9 backend. Runs inside the native draw, between two native
// windows, so nothing here may touch the ImGui frame (no NewFrame/Begin); only the shared draw-list data and the font atlas are used.
bool ReadPvp(uintptr_t window, Ui::PvpParams& p) {
    int* const fields[A::PvpRows] = {&p.kill, &p.death, &p.temporary, &p.certain, &p.gold};
    for (size_t i = 0; i < A::PvpRows; ++i) {
        // The counters only exist as text: the control holds a pointer to a short decimal string.
        const uintptr_t text = Read<uintptr_t>(window + A::PvpTextBase + A::PvpTextStride * i + A::PvpStringPointer);
        char digits[16] = {};
        if (!text || !Readable(text, sizeof(digits))) { *fields[i] = 0; continue; }
        memcpy(digits, reinterpret_cast<const void*>(text), sizeof(digits) - 1);
        *fields[i] = atoi(digits);
    }
    return true;
}
// Board size, the expanded flag, the detail sprite rectangle and the four text controls (rectangle + string) of the premium window.
void ReadPcBang(uintptr_t window, Ui::PcBangParams& p) {
    p.w = static_cast<float>(Read<int>(window + A::W)); p.h = static_cast<float>(Read<int>(window + A::H));
    if (p.w < 40 || p.w > 400) p.w = 220;
    if (p.h < 16 || p.h > 80) p.h = 31;
    p.expanded = Read<int>(window + A::PcBangExpanded) == 1;
    const uintptr_t detail = window + A::PcBangDetailSprite;
    p.detailX = static_cast<float>(Read<int>(detail + A::X)); p.detailY = static_cast<float>(Read<int>(detail + A::Y));
    p.detailW = static_cast<float>(Read<int>(detail + A::W)); p.detailH = static_cast<float>(Read<int>(detail + A::H));
    if (p.detailW < 8 || p.detailW > 400 || p.detailH < 8 || p.detailH > 200) p.detailW = p.detailH = 0;
    for (size_t i = 0; i < 4; ++i) {
        Ui::PcBangText& t = p.texts[i];
        const uintptr_t control = window + A::PcBangTexts[i];
        t.x = static_cast<float>(Read<int>(control + A::X)); t.y = static_cast<float>(Read<int>(control + A::Y));
        t.w = static_cast<float>(Read<int>(control + A::W)); t.h = static_cast<float>(Read<int>(control + A::H));
        const uintptr_t text = Read<uintptr_t>(control + A::PcBangStringPointer);
        if (!text || !Readable(text, sizeof(t.text) - 1)) continue;
        for (size_t k = 0; k + 1 < sizeof(t.text); ++k) {
            const unsigned char c = *reinterpret_cast<const unsigned char*>(text + k);
            if (!c) break;
            t.text[k] = c < 0x20 || c >= 0x7F ? '?' : static_cast<char>(c);
        }
    }
}
// EXP strip: the native track sprite rectangle and the fraction the native bar is using. Anything implausible keeps the native strip.
Ui::ExpMotion expMotion;
int goldSeen = -1; double goldSeenAt = 0, goldFlashStart = 0;
double expLast = 0; float expTarget = 0;
bool ReadExp(uintptr_t window, Ui::ExpParams& e) {
    const uintptr_t track = window + A::ExpTrack;
    e.x = static_cast<float>(Read<int>(track + A::X)); e.y = static_cast<float>(Read<int>(track + A::Y));
    e.w = static_cast<float>(Read<int>(track + A::W)); e.h = static_cast<float>(Read<int>(track + A::H));
    e.fraction = Read<float>(window + A::ExpFraction);
    ImGuiIO& io = ImGui::GetIO();
    if (!(e.fraction >= 0.0f && e.fraction <= 1.0f)) return false;
    if (e.w < 200 || e.w > 4096 || e.h < 2 || e.h > 40 || e.x < 0 || e.y < 0 || e.x + e.w > io.DisplaySize.x + 1 || e.y + e.h > io.DisplaySize.y + 1) return false;
    expTarget = e.fraction;
    // The native label (text control): only trusted when its rectangle is plausible, otherwise the label stays native.
    const uintptr_t label = window + A::ExpLabel;
    e.labelX = static_cast<float>(Read<int>(label + A::X)); e.labelY = static_cast<float>(Read<int>(label + A::Y));
    e.labelW = static_cast<float>(Read<int>(label + A::W)); e.labelH = static_cast<float>(Read<int>(label + A::H));
    e.hasLabel = e.labelW >= 20 && e.labelW <= 200 && e.labelH >= 6 && e.labelH <= 40 && e.labelX >= 0 && e.labelY >= 0 &&
        e.labelX + e.labelW <= io.DisplaySize.x && e.labelY + e.labelH <= io.DisplaySize.y;
    return true;
}
void StepExp(double now) {
    const double gap = expLast > 0 ? (now - expLast) * 1.0e-6 : 1.0;
    if (gap > 0.5) expMotion.primed = false;
    expLast = now;
    Ui::StepExp(expMotion, expTarget, static_cast<float>(gap));
}
// Bottom bar plate: the window rectangle and the native body rectangle (x relative to the window). Anything implausible keeps the native art.
// Last rectangle of the quick slot window (set by its detour); the slot row's x range backs the plate's tray.
float linkX = 0, linkW = 0;
// Union rectangle of the visible native controls at `offsets` (window-relative child offsets); false when none is usable.
bool ReadGroup(uintptr_t window, const uintptr_t* offsets, size_t count, const Ui::BarParams& b, Ui::BarRect& out) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f; bool any = false;
    for (size_t i = 0; i < count; ++i) {
        const uintptr_t child = window + offsets[i];
        if (!Read<int>(child + A::Visible)) continue;
        const float x = static_cast<float>(Read<int>(child + A::X)), y = static_cast<float>(Read<int>(child + A::Y));
        const float w = static_cast<float>(Read<int>(child + A::W)), h = static_cast<float>(Read<int>(child + A::H));
        if (w < 8 || w > 200 || h < 8 || h > 80 || x < b.x || y < b.y || x + w > b.x + b.w || y + h > b.y + b.h) continue;
        x0 = (std::min)(x0, x); y0 = (std::min)(y0, y); x1 = (std::max)(x1, x + w); y1 = (std::max)(y1, y + h); any = true;
    }
    if (any) out = {x0, y0, x1 - x0, y1 - y0};
    return any;
}
bool ReadBar(uintptr_t window, Ui::BarParams& b) {
    ImGuiIO& io = ImGui::GetIO();
    b.x = static_cast<float>(Read<int>(window + A::X)); b.y = static_cast<float>(Read<int>(window + A::Y));
    b.w = static_cast<float>(Read<int>(window + A::W)); b.h = static_cast<float>(Read<int>(window + A::H));
    const uintptr_t body = window + A::BarBody;
    b.bodyX = static_cast<float>(Read<int>(body + A::X)); b.bodyW = static_cast<float>(Read<int>(body + A::W));
    if (b.w < 600 || b.w > 8192 || b.h < 30 || b.h > 200 || b.x < 0 || b.y < 0 || b.x + b.w > io.DisplaySize.x + 1 || b.y + b.h > io.DisplaySize.y + 1) return false;
    if (b.bodyW < 400 || b.bodyW > b.w + 1 || b.bodyX < b.x - 1 || b.bodyX + b.bodyW > b.x + b.w + 1) return false;
    // Optional extras: control groups that stay native on top, and the slot row.
    const uintptr_t tabs[] = {1872, 1960, 2048}, icons[] = {1164, 1252, 1340}, pair[] = {2652, 2852}, wide[] = {2332};
    Ui::BarRect r;
    if (ReadGroup(window, tabs, 3, b, r)) b.chips[b.chipCount++] = r;
    if (ReadGroup(window, icons, 3, b, r)) b.chips[b.chipCount++] = r;
    if (ReadGroup(window, pair, 2, b, r)) b.chips[b.chipCount++] = r;
    if (ReadGroup(window, wide, 1, b, r)) b.chips[b.chipCount++] = r;
    if (linkW >= 200 && linkW <= 900 && linkX >= b.x && linkX + linkW <= b.x + b.w) { b.hasTray = true; b.trayX = linkX; b.trayW = linkW; }
    return true;
}
// Quick slot rows: live rectangles of the visible row containers (kept for the detour, which hides each row's frame texture around the native draw).
Ui::RowsParams rowsState;
// Only rows whose verified native number strip is suppressed may get custom numbers.
// Set for one HookLink call; unknown sprite identities retain native numbers.
unsigned customNumberRows = 0;
bool ReadRows(uintptr_t window, Ui::RowsParams& r) {
    ImGuiIO& io = ImGui::GetIO();
    r.count = 0; r.scale = Read<float>(window + A::LinkScale);
    if (!(r.scale >= 0.5f && r.scale <= 2.0f)) return false;
    const unsigned active = Read<uint8_t>(window + A::LinkActiveRow);
    const unsigned attached = A::AttachedQuickRows(window, [](uintptr_t at) { return static_cast<uintptr_t>(Read<uint32_t>(at)); });
    for (unsigned i = 0; i < A::LinkRowCount; ++i) {
        const uintptr_t row = window + A::LinkRows + A::LinkRowStride * i;
        if (!(attached & (1u << i)) || !Read<int>(row + A::Visible)) continue;
        Ui::RowParams& out = r.rows[r.count];
        out.index = static_cast<int>(i);
        out.x = static_cast<float>(Read<int>(row + A::X)); out.y = static_cast<float>(Read<int>(row + A::Y));
        out.w = static_cast<float>(Read<int>(row + A::W)); out.h = static_cast<float>(Read<int>(row + A::H));
        out.active = i == active;
        if (out.w < 200 || out.w > 1400 || out.h < 20 || out.h > 120 || out.x < 0 || out.y < 0 || out.x + out.w > io.DisplaySize.x + 1 || out.y + out.h > io.DisplaySize.y + 1) continue;
        ++r.count;
    }
    return r.count > 0;
}
bool ReadQuickControls(uintptr_t window, Ui::QuickControls& controls) {
    Ui::RowsParams rows;
    if (!ReadRows(window, rows)) return false;
    const unsigned active = Read<uint8_t>(window + A::LinkActiveRow);
    if (active >= A::LinkRowCount) return false;
    auto add = [&](uintptr_t object, Ui::QuickGlyph glyph, int number, bool selected, bool button) {
        if (controls.count >= 15 || !Readable(object, 44) || !Read<int>(object + A::Visible)) return;
        Ui::QuickControl c;
        c.x = static_cast<float>(Read<int>(object + A::X)); c.y = static_cast<float>(Read<int>(object + A::Y));
        c.w = static_cast<float>(Read<int>(object + A::W)); c.h = static_cast<float>(Read<int>(object + A::H));
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        if (!(c.w >= 6 && c.w <= 48 && c.h >= 6 && c.h <= 60 && c.x >= 0 && c.y >= 0 && c.x + c.w <= screen.x && c.y + c.h <= screen.y)) return;
        // No selector plate may cover a native item cell, including overlapping collapsed rows.
        for (int i = 0; i < rows.count; ++i) {
            const auto& r = rows.rows[i];
            const float left = r.x + Ui::CellLeft * rows.scale, top = r.y + Ui::CellTop * rows.scale;
            const float right = left + ((Ui::CellCount - 1) * Ui::CellStride + Ui::CellSize) * rows.scale;
            if (c.x < right && c.x + c.w > left && c.y < top + Ui::CellSize * rows.scale && c.y + c.h > top) return;
        }
        c.glyph = glyph; c.number = number; c.active = selected;
        if (button) { const auto flags = Read<uint16_t>(object + A::ButtonFlags); c.hover = (flags & 1) != 0; c.pressed = (flags & 2) != 0; c.disabled = (flags & 4) != 0; }
        controls.controls[controls.count++] = c;
    };
    for (int i = 0; i < rows.count; ++i) {
        const auto& r = rows.rows[i];
        const uintptr_t row = window + A::LinkRows + A::LinkRowStride * static_cast<uintptr_t>(r.index);
        add(row + A::RowToggle, Read<int>(row + A::RowEnabled) ? Ui::QuickGlyph::Collapse : Ui::QuickGlyph::Expand, 0, r.active, true);
        add(row + A::RowNumber, Ui::QuickGlyph::Number, r.index + 1, r.active, false);
        // Native sub_63C4D0 / sub_63CC60: ten CGUIItem visuals per row,
        // starting at +600 with stride 0x444. These are ordinal labels, not key bindings.
        for (int j = 0; j < Ui::CellCount && (customNumberRows & (1u << r.index)); ++j) {
            const uintptr_t cell = row + 600 + 0x444 * static_cast<uintptr_t>(j);
            if (!Readable(cell, 44) || !Read<int>(cell + A::Visible)) continue;
            Ui::SlotLabel s;
            s.x = static_cast<float>(Read<int>(cell + A::X)); s.y = static_cast<float>(Read<int>(cell + A::Y));
            s.w = static_cast<float>(Read<int>(cell + A::W)); s.h = static_cast<float>(Read<int>(cell + A::H));
            if (!(s.w >= 24 && s.w <= 76 && s.h >= 24 && s.h <= 76 && s.x >= r.x && s.y >= r.y && s.x + s.w <= r.x + r.w && s.y + s.h <= r.y + r.h)) continue;
            s.number = j + 1; s.active = r.active;
            if (controls.slotCount < 50) controls.slots[controls.slotCount++] = s;
        }
    }
    if (Read<int>(window + A::LinkPage + A::Visible)) {
        add(window + A::PageExpand, Read<int>(window + A::LinkExpanded) ? Ui::QuickGlyph::Collapse : Ui::QuickGlyph::Expand, 0, false, true);
        add(window + A::PageAll, Ui::QuickGlyph::AllRows, 0, false, true);
        add(window + A::PagePrevious, Ui::QuickGlyph::Previous, 0, false, true);
        add(window + A::PageNext, Ui::QuickGlyph::Next, 0, false, true);
        add(window + A::PageNumber, Ui::QuickGlyph::Number, static_cast<int>(active + 1), true, false);
    }
    return controls.count > 0 || controls.slotCount > 0;
}
bool Submit(uintptr_t gauge, double now, int kind = 0) {
    if (!ImGui::GetCurrentContext()) return false;
    ImGuiIO& io = ImGui::GetIO();
    if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f || !io.Fonts || io.Fonts->TexRef._TexData == nullptr) return false;
    Ui::Params p; Ui::PvpParams pp; Ui::PcBangParams bp; Ui::ExpParams ep; Ui::BarParams bar;
    Ui::QuickControls controls;
    const bool pvp = kind == 1, pcbang = kind == 2, exp = kind == 3, plate = kind == 4, rows = kind == 5, quick = kind == 6;
    const float x = static_cast<float>(Read<int>(gauge + A::X)), y = static_cast<float>(Read<int>(gauge + A::Y)), time = static_cast<float>(fmod(now * 1.0e-6, 3600.0));
    if (pvp) {
        if (!ReadPvp(gauge, pp)) return false;
        pp.x = x; pp.y = y; pp.time = time;
        // Gold gain starts a 0.9 s flash; the first read after a gap (UI hidden, loading) only records the value.
        if (goldSeen >= 0 && pp.gold > goldSeen && now - goldSeenAt < 1.5e6) goldFlashStart = now;
        goldSeen = pp.gold; goldSeenAt = now;
        pp.flash = goldFlashStart > 0 ? static_cast<float>(1.0 - (now - goldFlashStart) / 900000.0) : 0.0f;
        if (pp.flash < 0.0f) pp.flash = 0.0f;
    }
    else if (pcbang) { ReadPcBang(gauge, bp); bp.x = x; bp.y = y; bp.time = time; }
    else if (exp) { if (!ReadExp(gauge, ep)) return false; ep.time = time; StepExp(now); }
    else if (plate) { if (!ReadBar(gauge, bar)) return false; bar.time = time; }
    else if (rows) { if (!ReadRows(gauge, rowsState)) return false; rowsState.time = time; }
    else if (quick) { if (!ReadQuickControls(gauge, controls)) return false; }
    else {
        if (!ReadValues(gauge, p)) return false;
        p.x = x; p.y = y; p.time = time;
        p.hover = UpdateChip(x, y); p.percent = percentMode.load();
        // A gap longer than half a second (UI hidden, loading) restarts the motion so the bars do not slide in from stale values.
        const double gap = lastSubmit > 0 ? (now - lastSubmit) * 1.0e-6 : 1.0;
        if (gap > 0.5) motion.primed = false;
        lastSubmit = now;
        Ui::Step(motion, p, static_cast<float>(gap));
    }
    if (!list) list = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
    list->_ResetForNewFrame();
    list->PushTexture(io.Fonts->TexRef);
    list->PushClipRect(ImVec2(0.0f, 0.0f), io.DisplaySize, false);
    if (pvp) Ui::DrawPvp(list, pp); else if (pcbang) Ui::DrawPcBang(list, bp); else if (exp) Ui::DrawExp(list, ep, expMotion); else if (plate) Ui::DrawBottomBar(list, bar); else if (rows) Ui::DrawQuickRows(list, rowsState); else if (quick) Ui::DrawQuickControls(list, controls); else Ui::Draw(list, p, motion);

    data.Clear();
    data.Valid = true;
    data.DisplayPos = ImVec2(0.0f, 0.0f);
    data.DisplaySize = io.DisplaySize;
    {
        const int vpW = Hooks::D3D::GetViewportWidth();
        const int vpH = Hooks::D3D::GetViewportHeight();
        data.FramebufferScale = (vpW > 0 && vpH > 0 && io.DisplaySize.x > 0.f && io.DisplaySize.y > 0.f)
            ? ImVec2(static_cast<float>(vpW) / io.DisplaySize.x, static_cast<float>(vpH) / io.DisplaySize.y)
            : ImVec2(1.0f, 1.0f);
    }
    data.Textures = nullptr;  // the atlas upload stays with the end-of-scene render
    data.AddDrawList(list);
    stats.vtx = static_cast<unsigned>(data.TotalVtxCount); stats.idx = static_cast<unsigned>(data.TotalIdxCount);
    Hooks::D3D::RenderImGuiDrawData(&data);
    data.Clear();
    return true;
}

DWORD faultCode = 0; void* faultAddress = nullptr;
int CaptureFault(EXCEPTION_POINTERS* info) {
    faultCode = info->ExceptionRecord->ExceptionCode; faultAddress = info->ExceptionRecord->ExceptionAddress;
    return EXCEPTION_EXECUTE_HANDLER;
}
// A fault in the submit (bad native memory, device state) turns the native look back on for the rest of the session.
bool SubmitGuarded(uintptr_t gauge, double now, int kind = 0) {
    bool ok = false;
    __try { ok = Submit(gauge, now, kind); }
    __except (CaptureFault(GetExceptionInformation())) { ok = false; fault.store(true); }
    return ok;
}

// First submits: what the device looked like inside the native pass (open points of the spike: render target, viewport, size).
void LogFirstSubmit(uintptr_t gauge, double micros) {
    if (!Budget(Topic::Submit)) return;
    ImGuiIO& io = ImGui::GetIO();
    D3DVIEWPORT9 vp{};
    IDirect3DDevice9* device = Hooks::D3D::g_pd3dDevice;
    int rtWidth = 0, rtHeight = 0, isBack = -1;
    if (device) {
        device->GetViewport(&vp);
        IDirect3DSurface9 *target = nullptr, *back = nullptr;
        if (SUCCEEDED(device->GetRenderTarget(0, &target)) && target) {
            D3DSURFACE_DESC desc{};
            if (SUCCEEDED(target->GetDesc(&desc))) { rtWidth = static_cast<int>(desc.Width); rtHeight = static_cast<int>(desc.Height); }
            if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && back) { isBack = back == target ? 1 : 0; back->Release(); }
            target->Release();
        }
    }
    Probe("submit self=0x%08lX rect=%d,%d,%d,%d display=%.0fx%.0f target=%dx%d backbuffer=%d viewport=%lu,%lu %lux%lu vtx=%u idx=%u cost_us=%.1f",
        static_cast<unsigned long>(gauge), Read<int>(gauge + A::X), Read<int>(gauge + A::Y), Read<int>(gauge + A::W), Read<int>(gauge + A::H),
        static_cast<double>(io.DisplaySize.x), static_cast<double>(io.DisplaySize.y), rtWidth, rtHeight, isBack,
        vp.X, vp.Y, vp.Width, vp.Height, stats.vtx, stats.idx, micros);
}

// Detour for slot 10 (the plain draw the frame loop uses). Anything that is not clearly safe draws the native gauge.
int __fastcall HookPlain(void* self, void*, int argument) {
    ++calls.plain; calls.plainArg = argument;
    if (!requested.load() || native.load() || fault.load() || gameState.load() != InGameState || !Owner()) { ++calls.native; return originalPlain(self, argument); }
    const uintptr_t gauge = reinterpret_cast<uintptr_t>(self);
    if (Read<uintptr_t>(gauge) != base + A::GaugeVtableRva) { ++calls.identity; return originalPlain(self, argument); }
    if (!Read<int>(gauge + A::Visible)) { ++calls.hidden; return originalPlain(self, argument); }
    const double start = kProbeEnabled ? QpcMicros() : FrameTimeMicros();
    if (!SubmitGuarded(gauge, start)) { ++calls.rejected; return originalPlain(self, argument); }
    if constexpr (kProbeEnabled) {
        const double micros = QpcMicros() - start;
        if (stats.submits == 0 || stats.submits == 120) LogFirstSubmit(gauge, micros);
        ++stats.submits; stats.total += micros; stats.worst = (std::max)(stats.worst, micros);
    }
    return 1;  // native gauge hidden for this frame, the panel is already in the pass
}
// The PVP counters window: same slot, same fallbacks; it is a separate class with its own vtable.
int __fastcall HookPvp(void* self, void*, int argument) {
    ++calls.pvp;
    if (!requested.load() || native.load() || fault.load() || gameState.load() != InGameState || !Owner()) return originalPlain(self, argument);
    const uintptr_t window = reinterpret_cast<uintptr_t>(self);
    if (Read<uintptr_t>(window) != base + A::PvpVtableRva || !Read<int>(window + A::Visible)) return originalPlain(self, argument);
    if (!SubmitGuarded(window, FrameTimeMicros(), 1)) { ++calls.rejected; return originalPlain(self, argument); }
    ++calls.pvpSubmits;
    return 1;
}
// The premium board window: separate class and vtable, same fallbacks. First submits log the window's children so the layout can be checked.
int __fastcall HookPcBang(void* self, void*, int argument) {
    if (!requested.load() || native.load() || fault.load() || gameState.load() != InGameState || !Owner()) return originalPlain(self, argument);
    const uintptr_t window = reinterpret_cast<uintptr_t>(self);
    if (Read<uintptr_t>(window) != base + A::PcBangVtableRva || !Read<int>(window + A::Visible)) return originalPlain(self, argument);
    if (!SubmitGuarded(window, FrameTimeMicros(), 2)) { ++calls.rejected; return originalPlain(self, argument); }
    static unsigned logged = 0; static bool lastExpanded = false;
    const bool expanded = Read<int>(window + A::PcBangExpanded) == 1;
    if ((logged == 0 || expanded != lastExpanded) && logged < 6) {
        ++logged;
        Ui::PcBangParams bp; ReadPcBang(window, bp);
        Probe("pcbang rect=%d,%d,%d,%d expanded=%d detail=%.0f,%.0f,%.0fx%.0f", Read<int>(window + A::X), Read<int>(window + A::Y), Read<int>(window + A::W), Read<int>(window + A::H),
            bp.expanded ? 1 : 0, static_cast<double>(bp.detailX), static_cast<double>(bp.detailY), static_cast<double>(bp.detailW), static_cast<double>(bp.detailH));
        for (int i = 0; i < 4; ++i)
            Probe("pcbang text%d rect=%.0f,%.0f,%.0fx%.0f \"%s\"", i, static_cast<double>(bp.texts[i].x), static_cast<double>(bp.texts[i].y), static_cast<double>(bp.texts[i].w), static_cast<double>(bp.texts[i].h), bp.texts[i].text);
    }
    lastExpanded = expanded;
    ++calls.pcbang;
    return 1;
}
// Bottom Bar spike: draw order of the quick slot window (`CGUILinkWindow`, embedded in `CLinkBoard`) against the bottom bar. Events are
// recorded per frame by the two detours ('h'/'H' bar enter/exit, 'l'/'L' link window enter/exit) and one finished frame is logged now and then.
struct OrderEvent { unsigned frame; char kind; };
OrderEvent orderRing[96]; unsigned orderHead = 0, frameNo = 0, orderDumps = 0;
void Note(char kind) { orderRing[orderHead++ % 96] = {frameNo, kind}; }
void DumpOrder() {
    if (orderDumps >= 4 || frameNo < 2) return;
    char line[128]; size_t n = 0;
    const unsigned wanted = frameNo - 1;
    for (unsigned i = 0; i < 96 && n + 2 < sizeof(line); ++i) {
        const OrderEvent& e = orderRing[(orderHead + i) % 96];
        if (e.frame == wanted && e.kind) line[n++] = e.kind;
    }
    line[n] = 0;
    ++orderDumps;
    Probe("order frame=%u events=%s", wanted, n ? line : "(none)");
}
// The quick slot window: the detour only records the order and calls the native draw; nothing is replaced.
int __fastcall HookLink(void* self, void*, int argument) {
    Note('l');
    {
        const uintptr_t window = reinterpret_cast<uintptr_t>(self);
        linkX = static_cast<float>(Read<int>(window + A::X)); linkW = static_cast<float>(Read<int>(window + A::W));
    }
    // Rows plate first (under the native cells); each drawn row's frame texture is hidden through its alpha byte for the native call only.
    uintptr_t faded[A::LinkRowCount] = {}; uint8_t savedAlpha[A::LinkRowCount] = {}; size_t fadedCount = 0;
    uintptr_t numberStrips[A::LinkRowCount] = {}; int savedNumberVisible[A::LinkRowCount] = {}; size_t numberCount = 0;
    customNumberRows = 0;
    const uintptr_t linkWindow = reinterpret_cast<uintptr_t>(self);
    if (requested.load() && !native.load() && !rowsNative.load() && !fault.load() && gameState.load() == InGameState && Owner() &&
        Read<uintptr_t>(linkWindow) == base + A::LinkVtableRva && Read<int>(linkWindow + A::Visible) && SubmitGuarded(linkWindow, FrameTimeMicros(), 5)) {
        for (int i = 0; i < rowsState.count; ++i) {
            const uintptr_t at = linkWindow + A::LinkRows + A::LinkRowStride * static_cast<uintptr_t>(rowsState.rows[i].index) + A::RowAlphaByte;
            if (!Readable(at, 1)) continue;
            faded[fadedCount] = at; savedAlpha[fadedCount++] = *reinterpret_cast<uint8_t*>(at);
            *reinterpret_cast<uint8_t*>(at) = 0;
        }
        // Hide only the ten-number bitmap, not the item visuals or the row selector.
        // Restore it immediately after native draw, before the custom submit/fallback.
        if (ImGui::GetIO().Fonts && ImGui::GetIO().Fonts->Fonts.Size > 0) {
            for (int i = 0; i < rowsState.count; ++i) {
                const unsigned index = static_cast<unsigned>(rowsState.rows[i].index);
                const uintptr_t strip = linkWindow + A::LinkRows + A::LinkRowStride * index + A::RowNumberStrip;
                if (!Readable(strip, 60) || !A::IsQuickNumberStrip(Read<uintptr_t>(strip), base, Read<uint8_t>(strip + 48), Read<uint16_t>(strip + 50), Read<uint16_t>(strip + 52))) continue;
                const int visible = Read<int>(strip + A::Visible);
                if (!visible) continue; // Native code may intentionally hide column labels.
                numberStrips[numberCount] = strip; savedNumberVisible[numberCount++] = visible;
                *reinterpret_cast<int*>(strip + A::Visible) = 0;
                customNumberRows |= 1u << index;
            }
        }
        static int lastCount = -1; static unsigned rowLogs = 0;
        if (rowsState.count != lastCount && rowLogs < 6) {
            ++rowLogs; lastCount = rowsState.count;
            Probe("qrows scale=%.2f active=%u n=%d faded=%u", static_cast<double>(rowsState.scale), static_cast<unsigned>(Read<uint8_t>(linkWindow + A::LinkActiveRow)), rowsState.count, static_cast<unsigned>(fadedCount));
            for (int i = 0; i < rowsState.count; ++i) {
                const uintptr_t row = linkWindow + A::LinkRows + A::LinkRowStride * static_cast<uintptr_t>(rowsState.rows[i].index);
                Probe("qrow %d rect=%.0f,%.0f,%.0fx%.0f color=0x%08lX vt=rva+0x%X", rowsState.rows[i].index, static_cast<double>(rowsState.rows[i].x), static_cast<double>(rowsState.rows[i].y),
                    static_cast<double>(rowsState.rows[i].w), static_cast<double>(rowsState.rows[i].h), static_cast<unsigned long>(Read<uint32_t>(row + A::RowColor)), static_cast<unsigned>(Read<uintptr_t>(row) - base));
            }
        }
    }
    static unsigned logged = 0;
    if (logged < 3 && gameState.load() == InGameState) {
        ++logged;
        const uintptr_t window = reinterpret_cast<uintptr_t>(self);
        Probe("link self=0x%08lX vt=rva+0x%X rect=%d,%d,%d,%d vis=%d arg=%d", static_cast<unsigned long>(window), static_cast<unsigned>(Read<uintptr_t>(window) - base),
            Read<int>(window + A::X), Read<int>(window + A::Y), Read<int>(window + A::W), Read<int>(window + A::H), Read<int>(window + A::Visible), argument);
    }
    int result = 0;
    __try { result = originalPlain(self, argument); }
    __finally {
        for (size_t i = 0; i < fadedCount; ++i) *reinterpret_cast<uint8_t*>(faded[i]) = savedAlpha[i];
        for (size_t i = 0; i < numberCount; ++i) *reinterpret_cast<int*>(numberStrips[i] + A::Visible) = savedNumberVisible[i];
        if (AbnormalTermination()) customNumberRows = 0;
    }
    bool controlsDrawn = false;
    if (fadedCount && !fault.load()) {
        const double start = kProbeEnabled ? QpcMicros() : 0.0;
        const bool drawn = SubmitGuarded(linkWindow, start, 6);
        controlsDrawn = drawn;
        if constexpr (kProbeEnabled) {
            const double micros = QpcMicros() - start;
            ++stats.submits; stats.total += micros; stats.worst = (std::max)(stats.worst, micros);
        }
        static unsigned lastMask = ~0u, numberLogs = 0;
        if (drawn && customNumberRows != lastMask && numberLogs < 12) {
            lastMask = customNumberRows; ++numberLogs;
            Probe("quick-controls S1-v11 drawn=1 number-strips=%u custom-row-mask=0x%X native-input=1", static_cast<unsigned>(numberCount), customNumberRows);
        }
    }
    // If the replacement submit failed, redraw the restored native strips so
    // native labels remain available even on the first fallback frame.
    if (!controlsDrawn && numberCount) {
        const auto drawSprite = reinterpret_cast<PlainFn>(base + A::SpritePlainRva);
        for (size_t i = 0; i < numberCount; ++i) drawSprite(reinterpret_cast<void*>(numberStrips[i]), argument);
    }
    customNumberRows = 0;
    Note('L');
    return result;
}
// The bottom bar: the native window draws first (slots, body art, label), then the EXP strip is drawn over its own rectangle.
// Native art sprites of the bar (body, side fillers, corner wings): visibility dword +40 as in sub_407A70, which the parent's child walk reads.
constexpr size_t BarArtCount = 1 + A::BarSideCount + A::BarWingCount;
uintptr_t BarArtOffset(size_t i) {
    if (i == 0) return A::BarBody;
    if (i <= A::BarSideCount) return A::BarSideFirst + A::BarSideStride * (i - 1);
    return A::BarWingFirst + A::BarSideStride * (i - 1 - A::BarSideCount);
}
int __fastcall HookHotKey(void* self, void*, int argument) {
    Note('h');
    // Plate first: it is drawn under everything the native draw paints next. The native art is hidden only for the duration of the native call.
    uintptr_t hidden[BarArtCount] = {}; int saved[BarArtCount] = {}; size_t hiddenCount = 0;
    const uintptr_t barWindow = reinterpret_cast<uintptr_t>(self);
    if (requested.load() && !native.load() && !barNative.load() && !fault.load() && gameState.load() == InGameState && Owner() &&
        Read<uintptr_t>(barWindow) == base + A::HotKeyVtableRva && Read<int>(barWindow + A::Visible) && SubmitGuarded(barWindow, FrameTimeMicros(), 4)) {
        for (size_t i = 0; i < BarArtCount; ++i) {
            const uintptr_t at = barWindow + BarArtOffset(i) + A::Visible;
            if (!Readable(at, sizeof(int))) continue;
            const int value = *reinterpret_cast<int*>(at);
            if (!value) continue;
            hidden[hiddenCount] = at; saved[hiddenCount++] = value;
            *reinterpret_cast<int*>(at) = 0;
        }
        static unsigned logged = 0;
        if (logged < 2) { ++logged; Ui::BarParams chipsLogged; ReadBar(barWindow, chipsLogged); Probe("bar-plate chips=%d tray=%.0f,%.0f hidden=%u/%u rect=%d,%d,%d,%d body=%d,%d", chipsLogged.chipCount, static_cast<double>(chipsLogged.trayX), static_cast<double>(chipsLogged.trayW), static_cast<unsigned>(hiddenCount), static_cast<unsigned>(BarArtCount), Read<int>(barWindow + A::X), Read<int>(barWindow + A::Y), Read<int>(barWindow + A::W), Read<int>(barWindow + A::H), Read<int>(barWindow + A::BarBody + A::X), Read<int>(barWindow + A::BarBody + A::W)); }
        ++calls.bar;
    }
    const int result = originalPlain(self, argument);
    for (size_t i = 0; i < hiddenCount; ++i) *reinterpret_cast<int*>(hidden[i]) = saved[i];
    Note('H');
    if (!requested.load() || native.load() || fault.load() || gameState.load() != InGameState || !Owner()) return result;
    const uintptr_t window = reinterpret_cast<uintptr_t>(self);
    if (Read<uintptr_t>(window) != base + A::HotKeyVtableRva || !Read<int>(window + A::Visible)) return result;
    if (!SubmitGuarded(window, FrameTimeMicros(), 3)) { ++calls.rejected; return result; }
    static bool logged = false;
    if (!logged) {
        logged = true;
        Ui::ExpParams e; ReadExp(window, e);
        Probe("hotkey label=%d,%.0f,%.0f,%.0fx%.0f rect=%d,%d,%d,%d exp-track=%.0f,%.0f,%.0fx%.0f fraction=%.4f", e.hasLabel ? 1 : 0, static_cast<double>(e.labelX), static_cast<double>(e.labelY), static_cast<double>(e.labelW), static_cast<double>(e.labelH), Read<int>(window + A::X), Read<int>(window + A::Y), Read<int>(window + A::W), Read<int>(window + A::H),
            static_cast<double>(e.x), static_cast<double>(e.y), static_cast<double>(e.w), static_cast<double>(e.h), static_cast<double>(e.fraction));
    }
    // Bottom Bar research: one dump of every child object the layout function sub_640C30 positions (offset, rectangle, vtable RVA).
    static bool dumped = false;
    if (!dumped && Read<int>(window + A::W) > 0) {
        dumped = true;
        struct Child { uintptr_t offset; const char* name; };
        std::vector<Child> children = {{324, "body"}, {1164, "s1164"}, {1252, "s1252"}, {1340, "s1340"}, {1560, "expLabel"}, {1692, "expFill"}, {1780, "expTrack"},
            {2332, "b2332"}, {2492, "b2492"}, {2652, "b2652"}, {2812, "s2812"}, {2852, "b2852"}, {3012, "s3012"}};
        for (uintptr_t i = 0; i < 6; ++i) children.push_back({452 + 88 * i, "side"});
        for (uintptr_t i = 0; i < 2; ++i) children.push_back({980 + 88 * i, "page"});
        for (uintptr_t i = 0; i < 3; ++i) children.push_back({1872 + 88 * i, "tab"});
        for (const Child& c : children) {
            const uintptr_t at = window + c.offset;
            const uintptr_t vt = Read<uintptr_t>(at);
            Probe("hotkey-child +%u %s vt=rva+0x%X rect=%d,%d,%d,%d", static_cast<unsigned>(c.offset), c.name, static_cast<unsigned>(vt >= base ? vt - base : 0),
                Read<int>(at + A::X), Read<int>(at + A::Y), Read<int>(at + A::W), Read<int>(at + A::H));
        }
        Probe("hotkey-scale=%.4f body-visible=%d", static_cast<double>(Read<float>(window + 1156)), Read<int>(window + 324 + A::Visible));
    }
    ++calls.exp;
    return result;
}
// Slot 8 (alpha draw) is only counted: if it is ever used for the gauge the log shows it.
int __fastcall HookAlpha(void* self, void*, float alpha, int mode) {
    ++calls.alpha; calls.alphaMode = mode;
    return originalAlpha(self, alpha, mode);
}

// The slots are 8 and 10 of one table: one protection change covers 8, 9 and 10.
bool Protect(DWORD protection, DWORD& previous) {
    return VirtualProtect(reinterpret_cast<void*>(base + A::AlphaSlotRva), A::PlainSlotRva + sizeof(uintptr_t) - A::AlphaSlotRva, protection, &previous) != FALSE;
}
bool PatchSlots() {
    const struct { uintptr_t rva, expected; } slots[] = {{A::AlphaSlotRva, A::AlphaExpectedRva}, {A::PlainSlotRva, A::PlainExpectedRva}};
    for (const auto& slot : slots) {
        const uintptr_t address = base + slot.rva;
        if (!Readable(address, sizeof(uintptr_t)) || Read<uintptr_t>(address) != base + slot.expected) {
            Probe("fallback-slot rva=0x%08lX value=0x%08lX expected=0x%08lX", static_cast<unsigned long>(slot.rva), static_cast<unsigned long>(Read<uintptr_t>(address)),
                static_cast<unsigned long>(base + slot.expected));
            return false;
        }
    }
    DWORD previous = 0;
    if (!Protect(PAGE_READWRITE, previous)) { Probe("fallback-protect error=%lu", GetLastError()); return false; }
    originalAlpha = reinterpret_cast<AlphaFn>(base + A::AlphaExpectedRva);
    originalPlain = reinterpret_cast<PlainFn>(base + A::PlainExpectedRva);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(base + A::AlphaSlotRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookAlpha)));
    InterlockedExchange(reinterpret_cast<volatile LONG*>(base + A::PlainSlotRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookPlain)));
    DWORD ignored = 0; Protect(previous, ignored);
    // The PVP window class: one slot in another table.
    const uintptr_t pvpSlot = base + A::PvpPlainSlotRva;
    if (Readable(pvpSlot, sizeof(uintptr_t)) && Read<uintptr_t>(pvpSlot) == base + A::PlainExpectedRva) {
        DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(pvpSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(pvpSlot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookPvp)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(pvpSlot), sizeof(uintptr_t), before, &again);
            pvpPatched.store(true);
        }
    } else Probe("fallback-pvp-slot value=0x%08lX", static_cast<unsigned long>(Read<uintptr_t>(pvpSlot)));
    const uintptr_t pcbangSlot = base + A::PcBangPlainSlotRva;
    if (Readable(pcbangSlot, sizeof(uintptr_t)) && Read<uintptr_t>(pcbangSlot) == base + A::PlainExpectedRva) {
        DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(pcbangSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(pcbangSlot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookPcBang)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(pcbangSlot), sizeof(uintptr_t), before, &again);
            pcbangPatched.store(true);
        }
    } else Probe("fallback-pcbang-slot value=0x%08lX", static_cast<unsigned long>(Read<uintptr_t>(pcbangSlot)));
    const uintptr_t hotkeySlot = base + A::HotKeyPlainSlotRva;
    if (Readable(hotkeySlot, sizeof(uintptr_t)) && Read<uintptr_t>(hotkeySlot) == base + A::PlainExpectedRva) {
        DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(hotkeySlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(hotkeySlot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookHotKey)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(hotkeySlot), sizeof(uintptr_t), before, &again);
            hotkeyPatched.store(true);
        }
    } else Probe("fallback-hotkey-slot value=0x%08lX", static_cast<unsigned long>(Read<uintptr_t>(hotkeySlot)));
    const uintptr_t linkSlot = base + A::LinkPlainSlotRva;
    if (Readable(linkSlot, sizeof(uintptr_t)) && Read<uintptr_t>(linkSlot) == base + A::PlainExpectedRva) {
        DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(linkSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(linkSlot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookLink)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(linkSlot), sizeof(uintptr_t), before, &again);
            linkPatched.store(true);
        }
    } else Probe("fallback-link-slot value=0x%08lX", static_cast<unsigned long>(Read<uintptr_t>(linkSlot)));
    return true;
}
// Only slots that still hold our detours are restored.
void UnpatchSlots() {
    if (!patched.exchange(false)) return;
    DWORD previous = 0;
    if (!Protect(PAGE_READWRITE, previous)) return;
    InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(base + A::AlphaSlotRva), static_cast<LONG>(base + A::AlphaExpectedRva),
        static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookAlpha)));
    InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(base + A::PlainSlotRva), static_cast<LONG>(base + A::PlainExpectedRva),
        static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookPlain)));
    DWORD ignored = 0; Protect(previous, ignored);
    if (pvpPatched.exchange(false)) {
        const uintptr_t pvpSlot = base + A::PvpPlainSlotRva; DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(pvpSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(pvpSlot), static_cast<LONG>(base + A::PlainExpectedRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookPvp)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(pvpSlot), sizeof(uintptr_t), before, &again);
        }
    }
    if (pcbangPatched.exchange(false)) {
        const uintptr_t pcbangSlot = base + A::PcBangPlainSlotRva; DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(pcbangSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(pcbangSlot), static_cast<LONG>(base + A::PlainExpectedRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookPcBang)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(pcbangSlot), sizeof(uintptr_t), before, &again);
        }
    }
    if (linkPatched.exchange(false)) {
        const uintptr_t linkSlot = base + A::LinkPlainSlotRva; DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(linkSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(linkSlot), static_cast<LONG>(base + A::PlainExpectedRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookLink)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(linkSlot), sizeof(uintptr_t), before, &again);
        }
    }
    if (hotkeyPatched.exchange(false)) {
        const uintptr_t hotkeySlot = base + A::HotKeyPlainSlotRva; DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(hotkeySlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(hotkeySlot), static_cast<LONG>(base + A::PlainExpectedRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookHotKey)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(hotkeySlot), sizeof(uintptr_t), before, &again);
        }
    }
}
}

RecreateHudGauges& RecreateHudGauges::Get() { static RecreateHudGauges module; return module; }
const char* RecreateHudGauges::Name() const { return ModNames::RecreateHudGauges; }
void RecreateHudGauges::SetEnabled(bool value) { requested.store(value); IClientMod::SetEnabled(value); }
void RecreateHudGauges::Init() {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    Probe("probe-build phase=S1-v11 (replace verified main.spr 1/1 number strip with Ether labels) base=0x%08lX log=%d", static_cast<unsigned long>(base), g_bEnableLog ? 1 : 0);
    percentMode.store(GetFileAttributesW(PercentFlagPath) != INVALID_FILE_ATTRIBUTES);
    // Stage G: Read native override flags once at init instead of polling disk every 30 frames on the render thread.
    barNative.store(GetFileAttributesW(BarFlagPath) != INVALID_FILE_ATTRIBUTES);
    rowsNative.store(GetFileAttributesW(RowsFlagPath) != INVALID_FILE_ATTRIBUTES);
    native.store(GetFileAttributesW(FlagPath) != INVALID_FILE_ATTRIBUTES);
    patched.store(PatchSlots());
    Probe("slot-patched %d pvp=%d pcbang=%d hotkey=%d link=%d", patched.load() ? 1 : 0, pvpPatched.load() ? 1 : 0, pcbangPatched.load() ? 1 : 0, hotkeyPatched.load() ? 1 : 0, linkPatched.load() ? 1 : 0);
}
void RecreateHudGauges::Render(int state) {
    static int observed = -1;
    static unsigned frame = 0;
    gameState.store(state);
    ++frameNo;
    ++frame;
    static unsigned inGameFrames = 0;
    if (state == InGameState) { ++inGameFrames; if (inGameFrames == 300 || inGameFrames == 301 || inGameFrames == 900 || inGameFrames == 1800) DumpOrder(); }
    if (state == InGameState) UI::RecreateHudGauges::Prewarm();
    if (state != observed) {
        if (Budget(Topic::State)) Probe("game-state from=%d to=%d patched=%d native=%d fault=%d", observed, state, patched.load() ? 1 : 0, native.load() ? 1 : 0, fault.load() ? 1 : 0);
        observed = state;
    }
    if (fault.load() && Budget(Topic::Fault)) Probe("fault code=0x%08lX address=0x%08lX", faultCode, static_cast<unsigned long>(reinterpret_cast<uintptr_t>(faultAddress)));
    if (state == InGameState && frame % 600 == 0 && Budget(Topic::Stats)) {
        Probe("stats bar=%u exp=%u pcbang=%u pvp=%u/%u plain=%u(arg=%d) alpha=%u(mode=%d) submits=%u native=%u identity=%u hidden=%u rejected=%u avg_us=%.1f worst_us=%.1f vtx=%u idx=%u",
            calls.bar, calls.exp, calls.pcbang, calls.pvp, calls.pvpSubmits, calls.plain, calls.plainArg, calls.alpha, calls.alphaMode, stats.submits, calls.native, calls.identity, calls.hidden, calls.rejected,
            stats.submits ? stats.total / stats.submits : 0.0, stats.worst, stats.vtx, stats.idx);
        stats = Stats{}; calls = Calls{};
    }
}
void RecreateHudGauges::Shutdown() { requested.store(false); UnpatchSlots(); }
}
