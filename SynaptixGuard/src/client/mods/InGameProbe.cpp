#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/InGameProbe.h"
#include "addresses/InGameProbe.h"
#include "protocol/ModNames.h"
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mmsystem.h>
#include <mutex>

#pragma comment(lib, "winmm.lib")

namespace Mods {
namespace {
namespace A = Addresses::InGameProbe;
constexpr size_t MemberCount = A::Members.size();
constexpr size_t GaugeWords = A::GaugeSize / 4;
uintptr_t base = 0;
DWORD ownerThread = 0;
bool threadFault = false;
bool probeEnabled = false;

// Probe build: every record is bounded, per topic and in total, so a long session cannot grow the log.
enum class Topic : size_t { State, Program, Table, Child, Change, Tip, Mouse, Gauge, Layout, Cost, Count };
constexpr std::array<unsigned,static_cast<size_t>(Topic::Count)> limits{{40, 24, 140, 340, 300, 160, 100, 100, 16, 6}};
std::array<unsigned,static_cast<size_t>(Topic::Count)> spent{};
std::mutex probeMutex;
unsigned records = 0;
void Probe(const char* format, ...) {
    (void)format;
    return;
    std::lock_guard<std::mutex> lock(probeMutex);
    if (records >= 2200) return;
    ++records;
    char line[400];
    int n = snprintf(line, sizeof(line), "%llu [InGameProbe] ", GetTickCount64());
    if (n < 0) return;
    va_list args; va_start(args, format);
    const int body = vsnprintf(line + n, sizeof(line) - n - 2, format, args);
    va_end(args);
    n += body < 0 ? 0 : (std::min)(body, static_cast<int>(sizeof(line)) - n - 3);
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    OutputDebugStringA(line);
    if (!g_bEnableLog) return;
    static HANDLE file = CreateFileW(L"Synaptix\\InGameProbe-probe.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) { DWORD written = 0; WriteFile(file, line, static_cast<DWORD>(n), &written, nullptr); }
}
bool Budget(Topic topic) {
    auto& used = spent[static_cast<size_t>(topic)];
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
// Offset inside the main image, or 0 when the pointer does not point into it (a vtable pointer always does).
uintptr_t ImageRva(uintptr_t pointer) {
    const auto& image = SafeRead::Image();
    for (size_t i = 0; i < image.count; ++i)
        if (pointer - image.range[i].low < image.range[i].size) return pointer - base;
    return 0;
}

struct Box { int x = 0, y = 0, w = 0, h = 0, visible = 0; unsigned flags = 0, alpha = 0; };
Box ReadBox(uintptr_t window) {
    return {Read<int>(window + A::X), Read<int>(window + A::Y), Read<int>(window + A::W), Read<int>(window + A::H),
        Read<int>(window + A::Visible), Read<unsigned>(window + A::Flags), Read<unsigned>(window + A::Alpha)};
}
bool Same(const Box& a, const Box& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.visible == b.visible; }
bool Intersects(const Box& a, int x, int y, int w, int h) { return a.w > 0 && a.h > 0 && w > 0 && h > 0 && a.x < x + w && x < a.x + a.w && a.y < y + h && y < a.y + a.h; }

struct Session {
    uintptr_t program = 0, host = 0;
    ULONGLONG started = 0, tableAt = 0, secondAt = 0, gaugeAt = 0;
    int dumps = 0;
    bool baseline = false, gaugeBaseline = false;
    std::array<Box,MemberCount> shadow{};
    std::array<ULONGLONG,MemberCount> lastLogged{};
    std::array<unsigned,GaugeWords> gauge{};
    std::array<unsigned char,GaugeWords> gaugeChanges{};
    std::array<bool,A::TipStates> tipActive{};
    std::array<ULONGLONG,A::TipStates> tipSince{};
    bool mouseDown = false, heldLogged = false;
    ULONGLONG mouseSince = 0;
    unsigned width = 0, height = 0;
    // Windows registered in the root (tooltip host) window's child list, followed by pointer.
    static constexpr size_t RootMax = 160;
    size_t rootCount = 0;
    std::array<uintptr_t,RootMax> rootPtr{};
    std::array<Box,RootMax> rootBox{};
    std::array<ULONGLONG,RootMax> rootLast{};
    int carrying = -1;
};
Session s;
unsigned costFrames = 0;
double costTotal = 0, costMax = 0;

uintptr_t Manager() { return base + A::ManagerRva; }
void LogVtable(const char* what, uintptr_t object, uintptr_t expected) {
    const uintptr_t vt = Read<uintptr_t>(object);
    const uintptr_t rva = ImageRva(vt);
    Probe("identity %s object=0x%08lX vtable=%s0x%lX expected=0x%lX match=%d", what, static_cast<unsigned long>(object),
        rva ? "rva+" : "bad:", static_cast<unsigned long>(rva ? rva : vt), static_cast<unsigned long>(expected), rva == expected ? 1 : 0);
}
void LogMember(const char* tag, size_t i, uintptr_t object) {
    const Box b = ReadBox(object);
    const uintptr_t vt = Read<uintptr_t>(object);
    const uintptr_t rva = ImageRva(vt);
    Probe("%s +%u %s vt=%s0x%lX rect=(%d,%d,%d,%d) vis=%d flags=0x%X a=%u", tag, A::Members[i].offset, A::Members[i].label,
        rva ? "rva+" : "bad:", static_cast<unsigned long>(rva ? rva : vt), b.x, b.y, b.w, b.h, b.visible, b.flags, b.alpha);
}
void LogAppSize(const char* tag) {
    const unsigned w = Read<unsigned>(Manager() + A::AppWidthOffset), h = Read<unsigned>(Manager() + A::AppHeightOffset);
    if (Budget(Topic::Layout)) Probe("%s app=%ux%u", tag, w, h);
    s.width = w; s.height = h;
}
void LogRaw(const char* tag, uintptr_t object) {
    unsigned w[16]{};
    for (unsigned i = 0; i < 16; ++i) w[i] = Read<unsigned>(object + i * 4);
    Probe("%s raw %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X", tag,
        w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], w[12], w[13], w[14], w[15]);
}
// Child lists are std::list {allocator, head, size}; nodes are {next, prev, window}. The root window (the tooltip host, full screen)
// keeps its children in the list at +88 (CGUIContainer layout, as the draw loop sub_5E6C40 iterates it).
size_t WalkList(uintptr_t list, uintptr_t* out, size_t max, unsigned& size) {
    size = Read<unsigned>(list + 8);
    const uintptr_t head = Read<uintptr_t>(list + 4);
    size_t n = 0;
    if (!head || size > 256) return 0;
    uintptr_t node = Read<uintptr_t>(head);
    for (int guard = 0; node && node != head && n < max && guard < 300; ++guard, node = Read<uintptr_t>(node)) {
        const uintptr_t window = Read<uintptr_t>(node + 8);
        if (window) out[n++] = window;
    }
    return n;
}
const char* MemberLabel(uintptr_t window, long* offset) {
    *offset = -1;
    if (window < s.program || window - s.program >= A::MainGameSize) return "heap";
    *offset = static_cast<long>(window - s.program);
    for (const auto& m : A::Members) if (m.offset == *offset) return m.label;
    return "member";
}
void LogChild(const char* tag, size_t i, uintptr_t window) {
    const Box b = ReadBox(window);
    const uintptr_t rva = ImageRva(Read<uintptr_t>(window));
    long offset = 0;
    const char* where = MemberLabel(window, &offset);
    if (Budget(Topic::Child))
        Probe("%s[%u] window=0x%08lX %s%+ld vt=rva+0x%lX rect=(%d,%d,%d,%d) vis=%d flags=0x%X", tag, static_cast<unsigned>(i), static_cast<unsigned long>(window),
            where, offset, static_cast<unsigned long>(rva), b.x, b.y, b.w, b.h, b.visible, b.flags);
}
void DumpChildren(const char* tag) {
    uintptr_t list[Session::RootMax];
    unsigned size = 0;
    const size_t n = WalkList(s.host + 88, list, Session::RootMax, size);
    if (Budget(Topic::Child)) Probe("%s root children size=%u walked=%u", tag, size, static_cast<unsigned>(n));
    for (size_t i = 0; i < n; ++i) LogChild(tag, i, list[i]);
    unsigned programSize = 0; uintptr_t other[8];
    const size_t m = WalkList(s.program + 88, other, 8, programSize);
    if (Budget(Topic::Child)) Probe("%s program list +88 size=%u walked=%u", tag, programSize, static_cast<unsigned>(m));
}
void DumpTable(const char* tag) {
    ++s.dumps;
    if (Budget(Topic::Table)) Probe("table %s begin program=0x%08lX members=%u", tag, static_cast<unsigned long>(s.program), static_cast<unsigned>(MemberCount));
    for (size_t i = 0; i < MemberCount; ++i)
        if (Budget(Topic::Table)) LogMember(tag, i, s.program + A::Members[i].offset);
    LogAppSize(tag);
    if (s.host) {
        LogVtable("tooltip-host", s.host, A::TooltipVtableRva);
        const Box hb = ReadBox(s.host);
        Probe("tooltip-host rect=(%d,%d,%d,%d) vis=%d flags=0x%X", hb.x, hb.y, hb.w, hb.h, hb.visible, hb.flags);
        const uintptr_t mouse = s.host + A::MouseOffset;
        LogVtable("mouse", mouse, A::MouseVtableRva);
        const Box mb = ReadBox(mouse);
        Probe("mouse rect=(%d,%d,%d,%d) vis=%d flags=0x%X", mb.x, mb.y, mb.w, mb.h, mb.visible, mb.flags);
        LogRaw("mouse-idle", mouse);
    }
    DumpChildren(tag);
}

void ResetSession() {
    s = Session{};
}

void ScanMembers(ULONGLONG now) {
    for (size_t i = 0; i < MemberCount; ++i) {
        const uintptr_t object = s.program + A::Members[i].offset;
        if (!Readable(object, 64)) continue;
        const Box b = ReadBox(object);
        if (!s.baseline) { s.shadow[i] = b; continue; }
        if (Same(b, s.shadow[i]) || now - s.lastLogged[i] < 400) continue;
        // Only the settled state of a moving window is logged: the shadow moves when a record is written, at most every 400 ms.
        if (Budget(Topic::Change))
            Probe("change +%u %s rect=(%d,%d,%d,%d) vis=%d was=(%d,%d,%d,%d) vis=%d", A::Members[i].offset, A::Members[i].label,
                b.x, b.y, b.w, b.h, b.visible, s.shadow[i].x, s.shadow[i].y, s.shadow[i].w, s.shadow[i].h, s.shadow[i].visible);
        s.shadow[i] = b; s.lastLogged[i] = now;
    }
    s.baseline = true;
}

// Follows the root window's children by pointer: additions, removals and settled rectangle or visibility changes. Windows created on
// demand (Skill, Force, Journal, Mailbox, Macro) show up here when they are first opened.
void ScanRoot(ULONGLONG now) {
    if (!s.host) return;
    uintptr_t list[Session::RootMax];
    unsigned size = 0;
    const size_t n = WalkList(s.host + 88, list, Session::RootMax, size);
    for (size_t i = 0; i < n; ++i) {
        size_t k = 0;
        while (k < s.rootCount && s.rootPtr[k] != list[i]) ++k;
        const Box b = ReadBox(list[i]);
        if (k == s.rootCount) {
            if (k >= Session::RootMax) continue;
            s.rootPtr[k] = list[i]; s.rootBox[k] = b; s.rootLast[k] = now; ++s.rootCount;
            if (s.dumps > 0) LogChild("root-add", i, list[i]);
            continue;
        }
        if (Same(b, s.rootBox[k]) || now - s.rootLast[k] < 400) continue;
        long offset = 0;
        const char* where = MemberLabel(list[i], &offset);
        if (Budget(Topic::Change))
            Probe("root-change pos=%u/%u window=0x%08lX %s%+ld rect=(%d,%d,%d,%d) vis=%d was=(%d,%d,%d,%d) vis=%d", static_cast<unsigned>(i), static_cast<unsigned>(n), static_cast<unsigned long>(list[i]), where, offset,
                b.x, b.y, b.w, b.h, b.visible, s.rootBox[k].x, s.rootBox[k].y, s.rootBox[k].w, s.rootBox[k].h, s.rootBox[k].visible);
        s.rootBox[k] = b; s.rootLast[k] = now;
    }
    for (size_t k = 0; k < s.rootCount;) {
        bool present = false;
        for (size_t i = 0; i < n && !present; ++i) present = list[i] == s.rootPtr[k];
        if (present) { ++k; continue; }
        if (s.dumps > 0 && Budget(Topic::Child)) Probe("root-remove window=0x%08lX", static_cast<unsigned long>(s.rootPtr[k]));
        for (size_t j = k + 1; j < s.rootCount; ++j) { s.rootPtr[j - 1] = s.rootPtr[j]; s.rootBox[j - 1] = s.rootBox[j]; s.rootLast[j - 1] = s.rootLast[j]; }
        --s.rootCount;
    }
}

bool TipActive(uintptr_t host, unsigned i) {
    const uintptr_t block = host + A::TipStride * i;
    const bool lines = Read<unsigned char>(block + A::TipLines) || Read<unsigned char>(block + A::TipExtraLines);
    if (!lines) return false;
    if (i == 0) return static_cast<DWORD>(timeGetTime() - Read<DWORD>(host + A::TipTick)) > Read<DWORD>(host + A::TipDelay);
    return Read<unsigned>(host + A::TipComparison) != 0;
}
void ScanTooltip(ULONGLONG now) {
    if (!s.host) return;
    for (unsigned i = 0; i < A::TipStates; ++i) {
        const bool active = TipActive(s.host, i);
        if (active == s.tipActive[i]) continue;
        s.tipActive[i] = active;
        if (!active) { if (Budget(Topic::Tip)) Probe("tip[%u] off after %llums", i, now - s.tipSince[i]); continue; }
        s.tipSince[i] = now;
        const uintptr_t block = s.host + A::TipStride * i;
        const int x = Read<int>(block + A::TipBox), y = Read<int>(block + A::TipBox + 4), w = Read<int>(block + A::TipBox + 8), h = Read<int>(block + A::TipBox + 12);
        const Box mouse = ReadBox(s.host + A::MouseOffset);
        char over[160] = {};
        size_t used = 0; unsigned hits = 0;
        for (size_t m = 0; m < MemberCount; ++m) {
            const Box b = ReadBox(s.program + A::Members[m].offset);
            if (!b.visible || !Intersects(b, x, y, w, h)) continue;
            ++hits;
            const int n = snprintf(over + used, sizeof(over) - used, "%s%s", used ? "," : "", A::Members[m].label);
            if (n > 0 && used + n < sizeof(over)) used += n;
        }
        if (Budget(Topic::Tip))
            Probe("tip[%u] on box=(%d,%d,%d,%d) lines=%u extra=%u cursor=(%d,%d) carry=%d overlaps=%u [%s]", i, x, y, w, h,
                Read<unsigned char>(block + A::TipLines), Read<unsigned char>(block + A::TipExtraLines), mouse.x, mouse.y, mouse.visible ? 0 : 1, hits, over);
    }
}
void ScanMouse(ULONGLONG now) {
    if (!s.host) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
    const uintptr_t mouse = s.host + A::MouseOffset;
    // The native cursor hides while an item is carried on it, so its visibility is the "item in hand" signal.
    const int carrying = Read<int>(mouse + A::Visible) ? 0 : 1;
    if (carrying != s.carrying) {
        if (s.carrying >= 0 && Budget(Topic::Mouse)) Probe("carry %s cursor=(%d,%d)", carrying ? "on" : "off", Read<int>(mouse + A::X), Read<int>(mouse + A::Y));
        s.carrying = carrying;
    }
    if (down && !s.mouseDown) {
        s.mouseDown = true; s.heldLogged = false; s.mouseSince = now;
        const Box b = ReadBox(mouse);
        if (Budget(Topic::Mouse)) Probe("mouse press rect=(%d,%d,%d,%d) vis=%d flags=0x%X", b.x, b.y, b.w, b.h, b.visible, b.flags);
    } else if (down && !s.heldLogged && now - s.mouseSince >= 350) {
        s.heldLogged = true;
        const Box b = ReadBox(mouse);
        if (Budget(Topic::Mouse)) { Probe("mouse held rect=(%d,%d,%d,%d) vis=%d flags=0x%X", b.x, b.y, b.w, b.h, b.visible, b.flags); LogRaw("mouse-held", mouse); }
    } else if (!down && s.mouseDown) {
        s.mouseDown = false;
        const Box b = ReadBox(mouse);
        if (s.heldLogged && Budget(Topic::Mouse)) { Probe("mouse release after %llums rect=(%d,%d,%d,%d) vis=%d flags=0x%X", now - s.mouseSince, b.x, b.y, b.w, b.h, b.visible, b.flags); LogRaw("mouse-release", mouse); }
    }
}
// Value fields of the gauge window are not known: sample its words and log the first changes per offset, so standing still, then taking
// damage or using a skill shows which offsets carry HP, FP, SP and EXP.
void ScanGauge(ULONGLONG now) {
    if (now < s.gaugeAt) return;
    s.gaugeAt = now + 250;
    const uintptr_t object = s.program + A::GaugeOffset;
    if (!Readable(object, A::GaugeSize)) return;
    const auto* words = reinterpret_cast<const unsigned*>(object);
    if (!s.gaugeBaseline) { for (size_t i = 0; i < GaugeWords; ++i) s.gauge[i] = words[i]; s.gaugeBaseline = true; return; }
    for (size_t i = 0; i < GaugeWords; ++i) {
        const unsigned value = words[i];
        if (value == s.gauge[i]) continue;
        if (s.gaugeChanges[i] < 4 && Budget(Topic::Gauge))
            Probe("gauge +0x%04X %u -> %u (0x%08X)", static_cast<unsigned>(i * 4), s.gauge[i], value, value);
        if (s.gaugeChanges[i] < 255) ++s.gaugeChanges[i];
        s.gauge[i] = value;
    }
}

void Frame(int state) {
    static int observed = -1;
    if (state != observed) {
        if (Budget(Topic::State)) Probe("game-state from=%d to=%d", observed, state);
        observed = state;
        ResetSession();
    }
    if (state != 20) return;
    const ULONGLONG now = GetTickCount64();
    const uintptr_t manager = Manager();
    const uintptr_t program = Read<uintptr_t>(manager + A::ProgramOffset);
    const unsigned char type = Read<unsigned char>(manager + A::ProgramTypeOffset);
    if (program != s.program) {
        ResetSession();
        s.program = program; s.started = now; s.tableAt = now + 3000; s.secondAt = now + 60000;
        s.host = Read<uintptr_t>(manager + A::TooltipHostOffset);
        if (Budget(Topic::Program)) {
            Probe("program ptr=0x%08lX type=%u host=0x%08lX", static_cast<unsigned long>(program), type, static_cast<unsigned long>(s.host));
            if (program) LogVtable("program", program, A::MainGameVtableRva);
        }
    }
    if (!program || (type != A::TypeMainGame && type != A::TypeTutorial) || !Readable(program, A::MainGameSize)) return;
    ScanMembers(now);
    ScanRoot(now);
    ScanTooltip(now);
    ScanMouse(now);
    if (s.dumps == 0 && now >= s.tableAt) { DumpTable("t0"); }
    else if (s.dumps == 1 && now >= s.secondAt) { DumpTable("t1"); }
    if (s.dumps > 0) ScanGauge(now);
    const unsigned w = Read<unsigned>(manager + A::AppWidthOffset), h = Read<unsigned>(manager + A::AppHeightOffset);
    if (s.dumps > 0 && (w != s.width || h != s.height)) LogAppSize("resize");
}
}

InGameProbe& InGameProbe::Get() { static InGameProbe module; return module; }
const char* InGameProbe::Name() const { return ModNames::InGameProbe; }
void InGameProbe::Init() {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    probeEnabled = g_bEnableLog || (GetFileAttributesW(L"Synaptix\\ingame_probe.flag") != INVALID_FILE_ATTRIBUTES);
    Probe("probe-build phase=S0c base=0x%08lX log=%d members=%u", static_cast<unsigned long>(base), g_bEnableLog ? 1 : 0, static_cast<unsigned>(MemberCount));
}
void InGameProbe::Update(int /*state*/) {}
void InGameProbe::Render(int state) {
    if (!probeEnabled || !base || !Owner()) return;
    LARGE_INTEGER start, stop, frequency;
    QueryPerformanceCounter(&start);
    Frame(state);
    QueryPerformanceCounter(&stop);
    QueryPerformanceFrequency(&frequency);
    if (state != 20) return;
    const double micro = (stop.QuadPart - start.QuadPart) * 1e6 / static_cast<double>(frequency.QuadPart);
    costTotal += micro; costMax = (std::max)(costMax, micro);
    if (++costFrames >= 1200) {
        if (Budget(Topic::Cost)) Probe("cost frames=%u avg=%.1fus max=%.1fus", costFrames, costTotal / costFrames, costMax);
        costFrames = 0; costTotal = 0; costMax = 0;
    }
}
void InGameProbe::Shutdown() { Probe("shutdown records=%u", records); }
}
