#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/RecreateCharacterSelection.h"
#include "mods/RecreateLobby.h"
#include "addresses/RecreateCharacterSelection.h"
#include "protocol/ModNames.h"
#include "ui/RecreateCharacterSelection.h"
#include "MinHook.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace Mods {
namespace {
namespace A = Addresses::RecreateCharacterSelection;
using EventFn = void(__thiscall*)(void*,const void*);
using StateFn = int(__thiscall*)(void*,short);
using AlphaFn = int(__thiscall*)(void*,uint32_t,int);
using ClipFn = int(__thiscall*)(void*,const int*,int);
using PlainFn = int(__thiscall*)(void*,int);
using KeyFn = int(__thiscall*)(void*,int,int,int,int);
using SlideFn = void*(__cdecl*)(int,int);
using LobbyFn = BOOL(__cdecl*)();
using SoundFn = void(__cdecl*)(uint32_t,float,float);
using FindFn = int(__thiscall*)(void*,const char*);
using PlayFn = unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned,unsigned);
EventFn originalEvent = nullptr; StateFn originalState = nullptr; KeyFn originalKey = nullptr;
std::array<uintptr_t,3> slotTargets{};
uintptr_t base = 0;
std::atomic<bool> requested{true}, device{false}, hooksReady{false}, slotsPatched{false}, callsReady{false}, returning{false};
std::atomic<ULONGLONG> returnAt{0};
constexpr ULONGLONG ReturnLimit = 5000;
std::atomic<unsigned> width{0}, height{0};
RecreateLobby::LifecycleEpochs epochs;
DWORD ownerThread = 0;
bool threadFault = false;

// Probe build: every record is bounded, per topic and in total, so a long session cannot grow the log.
enum class Topic : size_t { State, Identity, Slots, Dock, Event, Press, Modal, Data, Return, Suppress, Own, Count };
constexpr std::array<unsigned,static_cast<size_t>(Topic::Count)> limits{{32, 42, 96, 100, 64, 40, 32, 60, 80, 60, 80}};
std::array<unsigned,static_cast<size_t>(Topic::Count)> spent{};
std::mutex probeMutex;
unsigned records = 0;
void Probe(const char* format, ...) {
    (void)format;
    return;
    std::lock_guard<std::mutex> lock(probeMutex);
    if (records >= 800) return;
    ++records;
    char line[320];
    int n = snprintf(line, sizeof(line), "%llu [RecreateCharacterSelection] ", GetTickCount64());
    if (n < 0) return;
    va_list args; va_start(args, format);
    const int body = vsnprintf(line + n, sizeof(line) - n - 2, format, args);
    va_end(args);
    n += body < 0 ? 0 : (std::min)(body, static_cast<int>(sizeof(line)) - n - 3);
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    OutputDebugStringA(line);
    if (!g_bEnableLog) return;
    static HANDLE file = CreateFileW(L"Synaptix\\RecreateCharacterSelection-probe.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) { DWORD written = 0; WriteFile(file, line, static_cast<DWORD>(n), &written, nullptr); }
}
bool Budget(Topic topic) {
    auto& used = spent[static_cast<size_t>(topic)];
    if (used >= limits[static_cast<size_t>(topic)]) return false;
    ++used; return true;
}
// Hundreds of field reads per frame: the region lookup is cached for the rest of the frame (core/SafeRead.h, FinishFrame advances it).
using SafeRead::Readable;
template<typename T> T Read(uintptr_t address) { T value{}; if (Readable(address, sizeof(T))) memcpy(&value, reinterpret_cast<void*>(address), sizeof(T)); return value; }
template<typename T> void Write(uintptr_t address, T value) { *reinterpret_cast<volatile T*>(address) = value; }
uintptr_t Object() { return base + A::ObjectRva; }
uintptr_t Control(size_t i) { return Object() + A::Controls[i]; }
bool IsObject(const void* pointer) { return base && reinterpret_cast<uintptr_t>(pointer) == Object(); }
// 0..5 for Prev, Next, Create, Delete, Enter, End; 6 for the not-arranged toggle.
int ControlIndex(uintptr_t address) {
    if (!base) return -1;
    for (size_t i = 0; i < A::Controls.size(); ++i) if (address == Control(i)) return static_cast<int>(i);
    return address == Object() + A::NotArrangedButton ? 6 : -1;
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
bool Same(const Box& a, const Box& b) { return !memcmp(&a, &b, sizeof(Box)); }
// The sub-window list (+188) is a std::list {allocator, head, size}; nodes are {next, prev, window}.
void Children(unsigned& size, unsigned& visible) {
    const uintptr_t list = Object() + A::Children;
    size = Read<unsigned>(list + 8); visible = 0;
    const uintptr_t head = Read<uintptr_t>(list + 4);
    uintptr_t node = head ? Read<uintptr_t>(head) : 0;
    for (int i = 0; node && node != head && i < 16; ++i, node = Read<uintptr_t>(node)) {
        const uintptr_t window = Read<uintptr_t>(node + 8);
        if (window && Read<int>(window + A::Visible)) ++visible;
    }
}
unsigned NameLength(uintptr_t record) {
    if (!Readable(record + A::AvatarName, 32)) return 99;
    const char* name = reinterpret_cast<const char*>(record + A::AvatarName);
    unsigned n = 0; while (n < 32 && name[n]) ++n;
    return n;
}

// Draw calls of the current frame, cleared by FinishFrame.
struct Calls { unsigned alpha = 0, clipped = 0, plain = 0; uint32_t alphaArg = 0; int alphaMode = 0, clipMode = 0, plainArg = 0; std::array<int,4> clip{}; };
Calls calls;
// Suppression (game thread only). Render decides `armed` for the next frame and FinishFrame hands it over, so a frame whose
// Render did not run is never suppressed. `drawn`: this frame's native draw ran with both panels hidden.
bool suppress = false, armed = false, drawn = false;
// Ownership (P3, game thread only). `committed`: the six controls sit on the custom rectangles and the bottom panel's hit test covers
// them. `fallback`: this entry could not commit, so the plates stay on the native rectangles and clicks pass natively, as in P2.
// `entry` counts the window's appearances in state 12; each one plays the entrance.
bool committed = false, fallback = false, clearing = false, wasPresent = false, healLogged = false;
unsigned generation = 0, committedEpoch = 0, acknowledgedInput = 0, entry = 0;
ULONGLONG committedAt = 0, entryAt = 0;
RecreateLobby::PressLease press;
bool InputEligible();
bool Click(int index, uintptr_t sender);
int __fastcall WrapAlpha(void* self, void*, uint32_t alpha, int mode) {
    if (requested.load() && IsObject(self) && Owner()) { ++calls.alpha; calls.alphaArg = alpha; calls.alphaMode = mode; }
    return reinterpret_cast<AlphaFn>(slotTargets[0])(self, alpha, mode);
}
int __fastcall WrapClipped(void* self, void*, const int* rect, int mode) {
    if (requested.load() && IsObject(self) && Owner()) {
        ++calls.clipped; calls.clipMode = mode;
        if (Readable(reinterpret_cast<uintptr_t>(rect), sizeof(calls.clip))) memcpy(calls.clip.data(), rect, sizeof(calls.clip));
    }
    return reinterpret_cast<ClipFn>(slotTargets[1])(self, rect, mode);
}
// Slot 10 draws the whole window once per frame. The two panel subtrees (crest, plates, texts and all six controls) are hidden
// for the duration of this draw only; the sub-window list (message boxes) and the not-arranged windows still draw, and input
// never runs inside a draw, so the controls keep their native hit tests.
int __fastcall WrapPlain(void* self, void*, int argument) {
    const auto original = reinterpret_cast<PlainFn>(slotTargets[2]);
    if (!requested.load() || !IsObject(self) || !Owner()) return original(self, argument);
    ++calls.plain; calls.plainArg = argument;
    if (!suppress || !Read<int>(Object() + A::Visible)) return original(self, argument);
    const uintptr_t top = Object() + A::PanelTop + A::Visible, bottom = Object() + A::PanelBottom + A::Visible;
    const int savedTop = Read<int>(top), savedBottom = Read<int>(bottom);
    Write<int>(top, 0); Write<int>(bottom, 0);
    const int result = original(self, argument);
    Write<int>(top, savedTop); Write<int>(bottom, savedBottom);
    drawn = true;
    return result;
}
std::array<uintptr_t,3> Wrappers() {
    return {{reinterpret_cast<uintptr_t>(&WrapAlpha), reinterpret_cast<uintptr_t>(&WrapClipped), reinterpret_cast<uintptr_t>(&WrapPlain)}};
}
// The slots are contiguous in .rdata; one protection change covers all three.
bool Protect(DWORD protection, DWORD& previous) {
    const uintptr_t first = base + A::Slots.front().rva, last = base + A::Slots.back().rva;
    return VirtualProtect(reinterpret_cast<void*>(first), last - first + sizeof(uintptr_t), protection, &previous) != FALSE;
}
bool PatchSlots() {
    for (size_t i = 0; i < A::Slots.size(); ++i) {
        const uintptr_t slot = base + A::Slots[i].rva;
        if (!Readable(slot, sizeof(uintptr_t)) || Read<uintptr_t>(slot) != base + A::Slots[i].expected) {
            Probe("fallback-slot index=%u value=0x%08lX", static_cast<unsigned>(i), static_cast<unsigned long>(Read<uintptr_t>(slot)));
            return false;
        }
    }
    DWORD previous = 0;
    if (!Protect(PAGE_READWRITE, previous)) { Probe("fallback-protect error=%lu", GetLastError()); return false; }
    const auto wrappers = Wrappers();
    for (size_t i = 0; i < A::Slots.size(); ++i) {
        slotTargets[i] = base + A::Slots[i].expected;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(base + A::Slots[i].rva), static_cast<LONG>(wrappers[i]));
    }
    DWORD ignored = 0; Protect(previous, ignored);
    return true;
}
// Only slots that still hold our wrapper are restored.
void UnpatchSlots() {
    if (!slotsPatched.exchange(false)) return;
    DWORD previous = 0;
    if (!Protect(PAGE_READWRITE, previous)) return;
    const auto wrappers = Wrappers();
    for (size_t i = 0; i < A::Slots.size(); ++i)
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(base + A::Slots[i].rva), static_cast<LONG>(slotTargets[i]), static_cast<LONG>(wrappers[i]));
    DWORD ignored = 0; Protect(previous, ignored);
}

// Back to the Lobby: the native START sequence run backwards (research_lobby_return.md section 4). Go = done, Wait = swallow
// the input for now, Native = let the original handler run (the exit confirmation).
enum class Gate { Go, Wait, Native };
struct Flight { int id = -1; unsigned from = 0, to = 0; ULONGLONG at = 0, sampled = 0; const char* source = ""; };
Flight flight;
uintptr_t Call(size_t i) { return base + A::ReturnCalls[i].rva; }
uintptr_t Camera() { return base + A::CameraPlayerRva; }
void CameraProbe(const char* label) {
    const uintptr_t cam = Camera();
    if (Budget(Topic::Return))
        Probe("%s camera=%d id=%d frames=%u->%u stop=%d time=%.3f variant=%d row=%d", label, Read<int>(base + A::CameraRva), Read<int>(cam + A::CamId),
            Read<unsigned>(cam + A::CamStart), Read<unsigned>(cam + A::CamEnd), Read<int>(cam + A::CamStop), static_cast<double>(Read<float>(cam + A::CamTime)),
            Read<int>(base + A::SceneVariantRva), Read<int>(base + A::CameraRowRva));
}
Gate Back(const char* source) {
    const auto refuse = [source](Gate gate, const char* reason) {
        if (Budget(Topic::Return)) Probe("back-refused source=%s reason=%s action=%s", source, reason, gate == Gate::Wait ? "ignored" : "native");
        return gate;
    };
    if (!callsReady.load()) return refuse(Gate::Native, "signature");
    if (Read<uintptr_t>(Object()) != base + A::PrimaryVtableRva || Read<uintptr_t>(Object() + A::Observer) != base + A::ObserverVtableRva ||
        Read<uintptr_t>(Control(A::EndIndex)) != base + A::ButtonExVtableRva) return refuse(Gate::Native, "identity");
    if (returning.load()) return refuse(Gate::Wait, "returning");
    if (Read<int>(base + A::StateRva) != 12 || !Read<int>(Object() + A::Visible)) return refuse(Gate::Wait, "state");
    if (Read<int>(base + A::CameraRva) || Read<int>(base + A::SlideScreenRva) != A::SlideIdle) return refuse(Gate::Wait, "moving");
    if (Read<unsigned>(Object() + A::Children + A::ListSize) || Read<int>(base + A::PendingCreateRva) || Read<int>(base + A::PendingIntroRva))
        return refuse(Gate::Wait, "busy");
    // The flight START played for this slot, read from the native table.
    const int slot = Read<int>(base + A::SelectedRva), variant = Read<int>(base + A::SceneVariantRva) ? 1 : 0;
    if (slot < 0 || slot > 2) return refuse(Gate::Native, "slot");
    const uintptr_t row = base + A::AnimRowsRva + A::AnimRowStride * (static_cast<uintptr_t>(slot) + (variant ? A::AlternateRows : 0));
    const int nameIndex = Read<int>(row); const unsigned start = Read<unsigned>(row + 4), end = Read<unsigned>(row + 8);
    const uintptr_t pointer = nameIndex >= 0 && nameIndex < 64 ? Read<uintptr_t>(base + A::AnimNamesRva + 4 * static_cast<uintptr_t>(nameIndex)) : 0;
    char name[16] = {};
    if (Readable(pointer, sizeof(name))) memcpy(name, reinterpret_cast<const void*>(pointer), sizeof(name) - 1);
    const char expected[] = {'c', '_', '0', variant ? '5' : '1', '_', '0', static_cast<char>('1' + slot), 0};
    if (_stricmp(name, expected) || start != 0 || end == 0 || end > 300) return refuse(Gate::Native, "table");
    const unsigned count = Read<unsigned>(Camera() + A::CamCount);
    const int id = count ? reinterpret_cast<FindFn>(Call(A::FindAnim))(reinterpret_cast<void*>(Camera()), name) : -1;
    if (id < 0 || static_cast<unsigned>(id) >= count) return refuse(Gate::Native, "animation");
    CameraProbe("back-camera-before");
    reinterpret_cast<SoundFn>(Call(A::Sound))(A::WhooshSound, 0.0f, 1.0f);
    // CharSelect slides out and hides itself when the slide ends, in any state.
    reinterpret_cast<SlideFn>(Call(A::Slide))(0, 0);
    Write<int>(base + A::CameraRva, 1);
    Write<int>(base + A::CameraRowRva, A::ArrivalRow);
    reinterpret_cast<PlayFn>(Call(A::PlayAnim))(reinterpret_cast<void*>(Camera()), static_cast<unsigned>(id), end, start, 1);
    // State 9 and the Lobby window, as the UI Lock close does.
    reinterpret_cast<LobbyFn>(Call(A::BackToLobby))();
    const ULONGLONG now = GetTickCount64();
    flight = {id, end, start, now, now, source};
    returnAt.store(now); returning.store(true);
    if (Budget(Topic::Return))
        Probe("back source=%s slot=%d variant=%d anim=%s id=%d frames=%u->%u count=%u state=%d", source, slot, variant, name, id, end, start, count,
            Read<int>(base + A::StateRva));
    return Gate::Go;
}
// Follows the flight each frame until the camera stops on frame 0; the camera then rests there, as after Credits.
void Follow(int state) {
    const ULONGLONG now = GetTickCount64(), elapsed = now - flight.at;
    const uintptr_t cam = Camera();
    const int camera = Read<int>(base + A::CameraRva);
    const char* end = nullptr;
    if (state != 9) end = "return-left";
    else if (Read<int>(cam + A::CamId) != flight.id || Read<int>(cam + A::CamStop) != 1) end = "return-replaced";
    else if (!camera) end = "return-arrived";
    else if (elapsed >= ReturnLimit) end = "return-timeout";
    if (!end && now - flight.sampled < 250) return;
    flight.sampled = now;
    if (Budget(Topic::Return))
        Probe("%s elapsed=%llu state=%d camera=%d id=%d frames=%u->%u time=%.3f charSelectShown=%d slide=%d", end ? end : "return-flight", elapsed, state,
            camera, Read<int>(cam + A::CamId), Read<unsigned>(cam + A::CamStart), Read<unsigned>(cam + A::CamEnd),
            static_cast<double>(Read<float>(cam + A::CamTime)), Read<int>(Object() + A::Visible), Read<int>(base + A::SlideScreenRva));
    if (end) returning.store(false);
}

// A press on a committed control arms the lease when it is eligible (R13); `clearing` marks our own hover/press resets.
int __fastcall HookState(void* self, void*, short flags) {
    const int index = ControlIndex(reinterpret_cast<uintptr_t>(self));
    if (index >= 0 && index < 6 && !clearing && requested.load() && Owner()) {
        const auto old = Read<unsigned short>(reinterpret_cast<uintptr_t>(self) + A::Flags);
        if ((flags & 2) && !(old & 2)) {
            const bool eligible = committed && InputEligible() && !(flags & 4);
            if (committed) press.Arm(reinterpret_cast<uintptr_t>(self), generation, epochs.Input(), eligible);
            if (Budget(Topic::Press))
                Probe("pressed-rise control=%d flags=0x%X old=0x%X committed=%d eligible=%d", index, static_cast<unsigned>(static_cast<unsigned short>(flags)),
                    static_cast<unsigned>(old), committed ? 1 : 0, eligible ? 1 : 0);
        }
    }
    return originalState(self, flags);
}
void __fastcall HookEvent(void* self, void*, const void* event) {
    if (base && requested.load() && reinterpret_cast<uintptr_t>(self) == Object() + A::Observer && Readable(reinterpret_cast<uintptr_t>(event), 8) && Owner()) {
        const auto address = reinterpret_cast<uintptr_t>(event);
        const auto sender = Read<uintptr_t>(address); const auto kind = Read<unsigned short>(address + 4);
        static unsigned others = 0;
        if ((kind == 4 || others++ < 12) && Budget(Topic::Event)) {
            const int index = ControlIndex(sender);
            Probe("event sender=%d offset=%ld kind=%u flags=0x%X guardClear=%d", index, static_cast<long>(sender - Object()), static_cast<unsigned>(kind),
                index >= 0 ? static_cast<unsigned>(Read<unsigned short>(sender + A::Flags)) : 0u, NativeGuardClear() ? 1 : 0);
        }
        const int index = ControlIndex(sender);
        if (kind == 4 && index >= 0 && index < 6 && !Click(index, sender)) return;
        if (kind == 4 && sender == Control(A::EndIndex) && Back("end") != Gate::Native) return;
    }
    originalEvent(self, event);
}
// Esc with no dialog open would open the exit confirmation; with a dialog open the native handler forwards it there.
int __fastcall HookKey(void* self, void*, int window, int message, int key, int extra) {
    if (message == WM_KEYDOWN && key == VK_ESCAPE && IsObject(self) && requested.load() && Owner() &&
        !Read<unsigned>(Object() + A::Children + A::ListSize) && Read<int>(Object() + A::WindowEnabled) && Back("esc") != Gate::Native) return 1;
    return originalKey(self, window, message, key, extra);
}
// Back stays off (End and Esc native) unless every called function matches; Esc also needs its hook.
void InitReturn() {
    for (const auto& call : A::ReturnCalls) {
        const auto address = base + call.rva;
        if (!Readable(address, 16) || memcmp(reinterpret_cast<void*>(address), call.bytes.data(), 16)) {
            Probe("fallback-signature %s address=0x%08lX", call.name, static_cast<unsigned long>(address)); return;
        }
    }
    callsReady.store(true);
    const auto address = base + A::Key.rva;
    if (!Readable(address, 16) || memcmp(reinterpret_cast<void*>(address), A::Key.bytes.data(), 16)) {
        Probe("fallback-signature %s address=0x%08lX", A::Key.name, static_cast<unsigned long>(address)); return;
    }
    auto status = MH_CreateHook(reinterpret_cast<void*>(address), reinterpret_cast<void*>(HookKey), reinterpret_cast<void**>(&originalKey));
    if (status == MH_OK && (status = MH_EnableHook(reinterpret_cast<void*>(address))) != MH_OK) MH_RemoveHook(reinterpret_cast<void*>(address));
    Probe("hook-key status=%d", static_cast<int>(status));
}

// Dock progress of the native panels (design section 3.4): 0 hidden or off-screen, 1 at rest. Rest means the native rows, top y 10
// and bottom y H-169 with H from the window itself, held for 12 frames with the camera still. The slide only moves the panels
// vertically, so x is logged when it differs from the centring formula but doesn't block rest.
float Unit(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
struct Dock { Box top, bottom; float pT = 0, pB = 0; bool shown = false, formula = false, centred = false; };
Dock MeasureDock() {
    Dock m{ReadBox(Object() + A::PanelTop), ReadBox(Object() + A::PanelBottom)};
    m.shown = Read<int>(Object() + A::Visible) != 0;
    const int W = Read<int>(Object() + 12), H = Read<int>(Object() + 16);
    if (!m.shown || W <= 0 || H <= 169) return m;
    m.pB = Unit(static_cast<float>(H - m.bottom.y) / 169.0f);
    m.pT = m.top.h > 0 ? Unit(static_cast<float>(m.top.y + m.top.h) / static_cast<float>(10 + m.top.h)) : 0;
    m.formula = m.top.y == 10 && m.bottom.y == H - 169;
    m.centred = m.top.x == (W - 588) / 2 && m.bottom.x == (W - 471) / 2;
    return m;
}

// Per-entry observation state for state 12.
Dock lastDock;
Box lastPanel, lastToggle;
unsigned entryFrames = 0, restFrames = 0, stillFrames = 0, slideFrames = 0, lastChildren = 0, lastVisibleChildren = 0, lastOccupancy = 0, lastPacked = ~0u;
int lastSelected = -2;
bool modalKnown = false, lastGuard = true, dataKnown = false, toggleKnown = false, missLogged = false;
void TrackDock(const Dock& m, int camera) {
    const bool same = Same(m.top, lastDock.top) && Same(m.bottom, lastDock.bottom);
    if (m.shown != lastDock.shown && Budget(Topic::Dock))
        Probe("dock-%s frame=%u top=%d,%d bottom=%d,%d pT=%.3f pB=%.3f camera=%d", m.shown ? "shown" : "hidden", entryFrames, m.top.x, m.top.y,
            m.bottom.x, m.bottom.y, static_cast<double>(m.pT), static_cast<double>(m.pB), camera);
    if (m.shown && camera == 0 && m.formula && same) {
        if (++restFrames == 12 && Budget(Topic::Dock))
            Probe("dock-rest frame=%u top=%d,%d bottom=%d,%d centred=%d", entryFrames, m.top.x, m.top.y, m.bottom.x, m.bottom.y, m.centred ? 1 : 0);
    } else {
        if (restFrames >= 12 && Budget(Topic::Dock))
            Probe("dock-leave frame=%u camera=%d shown=%d top=%d,%d bottom=%d,%d", entryFrames, camera, m.shown ? 1 : 0, m.top.x, m.top.y, m.bottom.x, m.bottom.y);
        restFrames = 0;
    }
    stillFrames = m.shown && same ? stillFrames + 1 : 0;
    // Slides are sampled every 8th frame; P1's record per change ran out during the first slide.
    if (m.shown && !same) {
        if (slideFrames++ % 8 == 0 && Budget(Topic::Dock))
            Probe("dock-move frame=%u pT=%.3f pB=%.3f topY=%d bottomY=%d camera=%d", entryFrames, static_cast<double>(m.pT), static_cast<double>(m.pB),
                m.top.y, m.bottom.y, camera);
    } else slideFrames = 0;
    lastDock = m;
}
void Enter() {
    entryFrames = 0; restFrames = stillFrames = slideFrames = 0; modalKnown = dataKnown = toggleKnown = missLogged = false;
    unsigned mask = 0;
    if (Read<uintptr_t>(Object()) == base + A::PrimaryVtableRva) mask |= 1;
    if (Read<uintptr_t>(Object() + A::Observer) == base + A::ObserverVtableRva) mask |= 2;
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const uintptr_t table = base + (i == A::EnterIndex ? A::ButtonVtableRva : A::ButtonExVtableRva);
        if (Read<uintptr_t>(Control(i)) == table) mask |= 4u << i;
        if (Read<uintptr_t>(Control(i) + A::ButtonObserver) == Object() + A::Observer) mask |= 0x100u << i;
    }
    if (Budget(Topic::Identity))
        Probe("identity mask=0x%X expected=0x3FFF wrapped=%d,%d,%d native=%dx%d screen=%ux%u", mask,
            Read<uintptr_t>(base + A::Slots[0].rva) == Wrappers()[0] ? 1 : 0, Read<uintptr_t>(base + A::Slots[1].rva) == Wrappers()[1] ? 1 : 0,
            Read<uintptr_t>(base + A::Slots[2].rva) == Wrappers()[2] ? 1 : 0, Read<int>(Object() + 12), Read<int>(Object() + 16), width.load(), height.load());
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const Box b = ReadBox(Control(i));
        if (Budget(Topic::Identity))
            Probe("control index=%u rect=%d,%d %dx%d visible=%d flags=0x%X", static_cast<unsigned>(i), b.x, b.y, b.w, b.h, b.visible,
                static_cast<unsigned>(Read<unsigned short>(Control(i) + A::Flags)));
    }
}
void ObserveCharacterSelection() {
    const bool guard = NativeGuardClear(); unsigned children = 0, visible = 0; Children(children, visible);
    if (!modalKnown || guard != lastGuard || children != lastChildren || visible != lastVisibleChildren) {
        if (Budget(Topic::Modal)) Probe("modal frame=%u guardClear=%d children=%u visible=%u", entryFrames, guard ? 1 : 0, children, visible);
        lastGuard = guard; lastChildren = children; lastVisibleChildren = visible; modalKnown = true;
    }

    const int selected = Read<int>(base + A::SelectedRva);
    unsigned occupancy = 0;
    for (unsigned i = 0; i < 3; ++i) if (Read<int>(base + A::OccupiedRva + 4 * i)) occupancy |= 1u << i;
    if (!dataKnown || selected != lastSelected || occupancy != lastOccupancy) {
        if (Budget(Topic::Data)) Probe("selection frame=%u selected=%d occupied=0x%X", entryFrames, selected, occupancy);
        const uintptr_t avatars = Read<uintptr_t>(base + A::AvatarBaseRva);
        for (int i = 0; i < 3 && avatars; ++i) {
            if (dataKnown && i != selected) continue;
            const uintptr_t record = avatars + A::AvatarStride * static_cast<uintptr_t>(i);
            if (Budget(Topic::Data))
                Probe("avatar slot=%d occupied=%d nameLength=%u raceSex=%u level=%u", i, static_cast<int>((occupancy >> i) & 1), NameLength(record),
                    static_cast<unsigned>(Read<uint8_t>(record + A::AvatarRaceSex)), Read<unsigned>(record + A::AvatarLevel));
        }
        lastSelected = selected; lastOccupancy = occupancy; dataKnown = true;
    }

    const Box panel = ReadBox(Object() + A::NotArrangedPanel), toggle = ReadBox(Object() + A::NotArrangedButton);
    if (!toggleKnown || !Same(panel, lastPanel) || !Same(toggle, lastToggle)) {
        if (Budget(Topic::Data))
            Probe("not-arranged frame=%u panel=%d,%d %dx%d v%d toggle=%d,%d %dx%d v%d", entryFrames, panel.x, panel.y, panel.w, panel.h, panel.visible,
                toggle.x, toggle.y, toggle.w, toggle.h, toggle.visible);
        lastPanel = panel; lastToggle = toggle; toggleKnown = true;
    }
}

// P2: the restyled screen drawn over the suppressed panels, with the controls left on their native rectangles.
namespace Ui = UI::RecreateCharacterSelection;
// Design section 3.1, checked every frame while the screen is ours.
bool Identified() {
    if (Read<uintptr_t>(Object()) != base + A::PrimaryVtableRva || Read<uintptr_t>(Object() + A::Observer) != base + A::ObserverVtableRva) return false;
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const uintptr_t control = Control(i);
        if (Read<uintptr_t>(control) != base + (i == A::EnterIndex ? A::ButtonVtableRva : A::ButtonExVtableRva) ||
            Read<uintptr_t>(control + A::ButtonObserver) != Object() + A::Observer || Read<int>(control + 12) <= 0 || Read<int>(control + 16) <= 0) return false;
    }
    return true;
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
// CP_ACP to UTF-8, keeping at most `cap` characters.
std::string Utf8(const char* text, size_t length, int cap) {
    wchar_t wide[64];
    const int n = length ? MultiByteToWideChar(CP_ACP, 0, text, static_cast<int>(length), wide, 64) : 0;
    if (n <= 0) return {};
    char out[256];
    const int m = WideCharToMultiByte(CP_UTF8, 0, wide, (std::min)(n, cap), out, sizeof(out), nullptr, nullptr);
    return m > 0 ? std::string(out, static_cast<size_t>(m)) : std::string{};
}
// A currency or gold label from the native string table (`sub_5DE430`): the part before ':' or '%', upper case, with its words
// joined by single spaces. A short form spelled with spaced letters is closed up: Accretia's 4-byte "C  P" became "C   P" on the card.
std::string NativeLabel(unsigned id) {
    const uintptr_t table = base + A::StringsRva, entries = Read<uintptr_t>(table);
    if (!entries || Read<unsigned>(table + 8) < id) return {};
    char text[48];
    size_t n = CopyString(Read<uintptr_t>(entries + 12 * static_cast<uintptr_t>(id) + 8), text, sizeof(text));
    for (size_t i = 0; i < n; ++i) if (text[i] == ':' || text[i] == '%') { n = i; break; }
    if (Budget(Topic::Data)) {
        char hex[3 * 16 + 1] = {}; int h = 0;
        for (size_t i = 0; i < n && i < 16; ++i) h += snprintf(hex + h, sizeof(hex) - h, "%02X ", static_cast<unsigned>(static_cast<uint8_t>(text[i])));
        Probe("label id=0x%X bytes=%u raw=%s", id, static_cast<unsigned>(n), hex);
    }
    auto space = [](char c) { return static_cast<uint8_t>(c) <= 0x20 || static_cast<uint8_t>(c) == 0xA0; };
    bool letters = true; unsigned words = 0;
    for (size_t i = 0; i < n;) {
        while (i < n && space(text[i])) ++i;
        size_t j = i; while (j < n && !space(text[j])) ++j;
        if (j > i) { ++words; if (j - i != 1) letters = false; }
        i = j;
    }
    char out[48]; size_t o = 0;
    for (size_t i = 0; i < n;) {
        while (i < n && space(text[i])) ++i;
        size_t j = i; while (j < n && !space(text[j])) ++j;
        if (j > i) {
            if (o && !(letters && words > 1)) out[o++] = ' ';
            for (; i < j; ++i) out[o++] = text[i] >= 'a' && text[i] <= 'z' ? static_cast<char>(text[i] - 32) : text[i];
        }
        i = j;
    }
    return Utf8(out, o, 24);
}
// Raw record fields of the selected slot, compared each frame; conversion only runs when something changed.
struct Raw { unsigned occupied = 0, raceSex = 0, level = 0, gold = 0, currency = 0; int selected = 0; char name[33] = {}; };
bool Equal(const Raw& a, const Raw& b) {
    return a.occupied == b.occupied && a.raceSex == b.raceSex && a.level == b.level && a.gold == b.gold && a.currency == b.currency &&
        a.selected == b.selected && !strcmp(a.name, b.name);
}
Raw ReadRaw() {
    Raw r;
    for (unsigned i = 0; i < 3; ++i) if (Read<int>(base + A::OccupiedRva + 4 * i)) r.occupied |= 1u << i;
    r.selected = (std::clamp)(Read<int>(base + A::SelectedRva), 0, 2);
    const uintptr_t avatars = Read<uintptr_t>(base + A::AvatarBaseRva);
    if (!avatars) return r;
    const uintptr_t record = avatars + A::AvatarStride * static_cast<uintptr_t>(r.selected);
    CopyString(record + A::AvatarName, r.name, sizeof(r.name));
    r.raceSex = Read<uint8_t>(record + A::AvatarRaceSex); r.level = Read<unsigned>(record + A::AvatarLevel);
    r.gold = Read<unsigned>(record + A::AvatarGold); r.currency = Read<unsigned>(record + A::AvatarCurrency);
    return r;
}
Raw latched;
bool latchKnown = false;
Ui::Snapshot snapshot;
std::array<std::string,3> currencyNames, goldNames;
// Design section 4: the shown data changes only while the panels are in and the camera is still, or while the window is hidden.
// The native code switches `selected` in the click frame, at the start of the slide-out, so a slide keeps the old data (R15).
void Latch(const Dock& m, int camera) {
    const Raw raw = ReadRaw();
    if (latchKnown && Equal(raw, latched)) return;
    if (latchKnown && m.shown && !((std::min)(m.pT, m.pB) >= .98f && camera == 0)) return;
    latched = raw; latchKnown = true;
    Ui::Snapshot next;
    for (size_t i = 0; i < 3; ++i) next.slots[i].occupied = ((raw.occupied >> i) & 1) != 0;
    next.selected = raw.selected;
    if (raw.raceSex <= 4) { next.race = static_cast<int>(raw.raceSex / 2); next.sex = raw.raceSex < 4 ? static_cast<int>(raw.raceSex & 1) : -1; }
    next.level = raw.level; next.gold = raw.gold; next.currency = raw.currency;
    next.name = Utf8(raw.name, strlen(raw.name), 16);
    if (next.race >= 0) {
        // Bellato and Cora name their currency with strings 10/11 and gold with 0x4BF; Accretia uses 0x505 and 0x4BE.
        const size_t race = static_cast<size_t>(next.race);
        if (currencyNames[race].empty()) currencyNames[race] = NativeLabel(race == 2 ? 0x505u : 10u + static_cast<unsigned>(race));
        if (goldNames[race].empty()) goldNames[race] = NativeLabel(race == 2 ? 0x4BEu : 0x4BFu);
        next.currencyLabel = currencyNames[race]; next.goldLabel = goldNames[race];
    }
    next.serial = snapshot.serial + 1;
    snapshot = std::move(next);
    if (Budget(Topic::Data))
        Probe("latch serial=%u selected=%d occupied=0x%X race=%d sex=%d level=%u nameBytes=%u labels=%u,%u shown=%d pT=%.3f pB=%.3f camera=%d",
            snapshot.serial, snapshot.selected, raw.occupied, snapshot.race, snapshot.sex, snapshot.level, static_cast<unsigned>(snapshot.name.size()),
            static_cast<unsigned>(snapshot.currencyLabel.size()), static_cast<unsigned>(snapshot.goldLabel.size()), m.shown ? 1 : 0,
            static_cast<double>(m.pT), static_cast<double>(m.pB), camera);
}
Ui::Layout layout;
unsigned layoutEpoch = ~0u, lastFailed = ~0u;
bool prepared = false, preparedReady = false, owned = false;
ULONGLONG ownedAt = 0;
int lastOwnedState = -1;

// P3 ownership (design section 3.3). The six controls move to the custom rectangles once the panels rest, and the bottom panel's
// hit test is widened to cover them. Restore puts each control back at its captured native rectangle shifted by how far the panel
// moved since the capture: children move by the parent's delta (`sub_5E6700`), so this is exact at any point of a slide.
std::array<Box,6> nativeRects{};
std::array<Ui::Rect,6> committedRects{};
Box capturedPanel;
std::array<uintptr_t,A::ContainerSlots + 1> panelTable{};
uintptr_t Panel() { return Object() + A::PanelBottom; }
uintptr_t PanelTable() { return reinterpret_cast<uintptr_t>(&panelTable[1]); }
using HitFn = int(__thiscall*)(void*,int,int);
// Slot 15 of the extended panel: the native test, or any visible control of the six (edges inclusive, as `sub_6005F0`). It runs on
// every input pass; the controls live in the singleton's static storage, so they are read directly.
int __fastcall PanelHit(void* self, void*, int x, int y) {
    if (reinterpret_cast<HitFn>(base + A::HitTestRva)(self, x, y)) return 1;
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const int* r = reinterpret_cast<const int*>(Control(i));
        if (r[A::Visible / 4] && x >= r[1] && x <= r[1] + r[3] && y >= r[2] && y <= r[2] + r[4]) return 1;
    }
    return 0;
}
// The panel's own vtable pointer moves to a copy (RTTI locator first) whose slot 15 is PanelHit; the shared CGUIContainer
// vtable is never written.
bool ExtendPanel() {
    const uintptr_t table = base + A::ContainerVtableRva, current = Read<uintptr_t>(Panel());
    if (current == PanelTable()) return true;
    if (current != table || !Readable(table - sizeof(uintptr_t), panelTable.size() * sizeof(uintptr_t)) ||
        Read<uintptr_t>(table + sizeof(uintptr_t) * A::HitSlot) != base + A::HitTestRva ||
        Read<uintptr_t>(table + sizeof(uintptr_t) * A::InputSlot) != base + A::ContainerInputRva) {
        if (Budget(Topic::Own))
            Probe("fallback-panel vtable=0x%08lX hit=0x%08lX input=0x%08lX", static_cast<unsigned long>(current - base),
                static_cast<unsigned long>(Read<uintptr_t>(table + sizeof(uintptr_t) * A::HitSlot) - base),
                static_cast<unsigned long>(Read<uintptr_t>(table + sizeof(uintptr_t) * A::InputSlot) - base));
        return false;
    }
    memcpy(panelTable.data(), reinterpret_cast<const void*>(table - sizeof(uintptr_t)), panelTable.size() * sizeof(uintptr_t));
    panelTable[1 + A::HitSlot] = reinterpret_cast<uintptr_t>(&PanelHit);
    return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(Panel()), static_cast<LONG>(PanelTable()), static_cast<LONG>(table)) ==
        static_cast<LONG>(table);
}
void RestorePanel() {
    if (base) InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(Panel()), static_cast<LONG>(base + A::ContainerVtableRva), static_cast<LONG>(PanelTable()));
}
bool Controlled(size_t i) { return Read<uintptr_t>(Control(i)) == base + (i == A::EnterIndex ? A::ButtonVtableRva : A::ButtonExVtableRva); }
// Size (+12) first, then position (+4), each through the control's own vtable.
void SetRect(size_t i, int x, int y, int w, int h) {
    using Set = void(__thiscall*)(void*,int,int);
    const uintptr_t control = Control(i), table = Read<uintptr_t>(control);
    reinterpret_cast<Set>(Read<uintptr_t>(table + 12))(reinterpret_cast<void*>(control), w, h);
    reinterpret_cast<Set>(Read<uintptr_t>(table + 4))(reinterpret_cast<void*>(control), x, y);
}
// Cancels the lease and clears hover and press (bits 1|2) through each control's state setter (+112).
void Release() {
    press.Cancel();
    using SetState = int(__thiscall*)(void*,short);
    clearing = true;
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const uintptr_t control = Control(i);
        const auto flags = Read<unsigned short>(control + A::Flags);
        if (Controlled(i) && (flags & 3))
            reinterpret_cast<SetState>(Read<uintptr_t>(Read<uintptr_t>(control) + 112))(reinterpret_cast<void*>(control), static_cast<short>(flags & ~3));
    }
    clearing = false;
}
void Restore(const char* reason) {
    if (!committed) return;
    Release();
    const Box panel = ReadBox(Panel());
    const int dx = panel.x - capturedPanel.x, dy = panel.y - capturedPanel.y;
    unsigned moved = 0;
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        if (!Controlled(i)) continue;
        SetRect(i, nativeRects[i].x + dx, nativeRects[i].y + dy, nativeRects[i].w, nativeRects[i].h);
        moved |= 1u << i;
    }
    RestorePanel();
    committed = false;
    if (Budget(Topic::Own)) Probe("ownership-native reason=%s generation=%u delta=%d,%d moved=0x%X", reason, generation, dx, dy, moved);
}
void Commit(const Dock& m, ULONGLONG now) {
    if (!ExtendPanel()) { fallback = true; if (Budget(Topic::Own)) Probe("fallback reason=panel entry=%u", entry); return; }
    capturedPanel = m.bottom;
    for (size_t i = 0; i < A::Controls.size(); ++i) nativeRects[i] = ReadBox(Control(i));
    Release();
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const auto& r = layout.controls[i];
        SetRect(i, r.x, r.y, r.w, r.h);
    }
    committedRects = layout.controls;
    committed = true; committedEpoch = epochs.Layout(); ++generation; committedAt = now; acknowledgedInput = epochs.Input(); healLogged = false;
    const auto& e = committedRects[A::EnterIndex]; const auto& b = committedRects[A::EndIndex];
    if (Budget(Topic::Own))
        Probe("ownership-custom generation=%u entry=%u panel=%d,%d enter=%d,%d %dx%d back=%d,%d %dx%d", generation, entry, m.bottom.x, m.bottom.y,
            e.x, e.y, e.w, e.h, b.x, b.y, b.w, b.h);
}
// At rest the controls sit on the committed rectangles; anything the native code moved is put back (logged once per commit).
void SelfHeal() {
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const Box b = ReadBox(Control(i)); const auto& r = committedRects[i];
        if (b.x == r.x && b.y == r.y && b.w == r.w && b.h == r.h) continue;
        if (!healLogged && Budget(Topic::Own)) Probe("self-heal control=%u rect=%d,%d %dx%d", static_cast<unsigned>(i), b.x, b.y, b.w, b.h);
        healLogged = true;
        SetRect(i, r.x, r.y, r.w, r.h);
    }
}
// R13: a committed click counts only at rest, after the entrance revealed the controls (or 3 s), with no dialog open and the game
// in the foreground.
bool InputEligible() {
    if (!committed || committedEpoch != epochs.Layout() || acknowledgedInput != epochs.Input() || !requested.load() || !device.load()) return false;
    if (Read<int>(base + A::StateRva) != 12 || !Read<int>(Object() + A::Visible) || restFrames < 12 || Read<int>(base + A::CameraRva)) return false;
    if (!Ui::ControlsRevealed(entry) && GetTickCount64() - (std::max)(entryAt, committedAt) < 3000) return false;
    unsigned children = 0, visible = 0; Children(children, visible);
    return !visible && NativeGuardClear() && GetForegroundWindow() == g_hGameWindow;
}
// The click gate for the six controls (design section 3.3 table). The native screen passes; a committed click needs the lease.
bool Click(int index, uintptr_t sender) {
    if (!suppress) return true;
    bool allow = fallback;
    int x = 0, y = 0;
    if (committed) {
        using Cursor = int(__cdecl*)();
        x = reinterpret_cast<Cursor>(base + A::CursorXRva)(); y = reinterpret_cast<Cursor>(base + A::CursorYRva)();
        const auto& r = committedRects[static_cast<size_t>(index)];
        const bool inside = x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
        const bool eligible = InputEligible() && !(Read<unsigned short>(sender + A::Flags) & 4) && inside;
        allow = press.Consume(sender, generation, epochs.Input(), eligible);
    }
    if (Budget(Topic::Own))
        Probe("click control=%d committed=%d fallback=%d cursor=%d,%d rest=%u allow=%d", index, committed ? 1 : 0, fallback ? 1 : 0, x, y, restFrames,
            allow ? 1 : 0);
    return allow;
}

void SyncRootBounds() {
    if (!hooksReady.load() || !slotsPatched.load() || !device.load() || !Identified()) return;
    RECT client{};
    if (!g_hGameWindow || !GetClientRect(g_hGameWindow, &client)) return;
    const unsigned curW = width.load(), curH = height.load();
    if (curW == 0 || curH == 0) return;
    if (client.right != static_cast<LONG>(curW) || client.bottom != static_cast<LONG>(curH)) return;
    const int targetW = static_cast<int>(curW), targetH = static_cast<int>(curH);
    const int prevH = Read<int>(Object() + 16);
    if (Read<int>(Object() + 12) != targetW || prevH != targetH) {
        const uintptr_t table = Read<uintptr_t>(Object());
        if (table != base + A::PrimaryVtableRva) return;
        const uintptr_t setSize = Read<uintptr_t>(table + 12);
        if (!setSize || !Readable(setSize, 1)) return;
        // CGUISelectCharacter::vtable[3] (+12 = sub_632210): updates +12/+16 when Reset skips UI root resize.
        using SetSizeFn = void(__thiscall*)(void*, int, int);
        reinterpret_cast<SetSizeFn>(setSize)(reinterpret_cast<void*>(Object()), targetW, targetH);
    }
    if (!committed && Read<int>(Object() + A::Visible) && Read<int>(base + A::CameraRva) == 0 &&
        Read<int>(base + A::SlideScreenRva) == A::SlideIdle) {
        const Box top = ReadBox(Object() + A::PanelTop), bottom = ReadBox(Object() + A::PanelBottom);
        const int wantTopX = (targetW - top.w) / 2;
        const int wantBotX = (targetW - bottom.w) / 2, wantBotY = targetH - bottom.h - 10;
        if (top.visible && top.w > 0 && top.h > 0 && top.y == 10 && top.x != wantTopX) {
            const uintptr_t topPanel = Object() + A::PanelTop;
            const uintptr_t setPos = Read<uintptr_t>(Read<uintptr_t>(topPanel) + 4);
            if (setPos && Readable(setPos, 1)) {
                using SetPosFn = void(__thiscall*)(void*, int, int);
                reinterpret_cast<SetPosFn>(setPos)(reinterpret_cast<void*>(topPanel), wantTopX, 10);
            }
        }
        if (bottom.visible && bottom.w > 0 && bottom.h > 0 && (bottom.x != wantBotX || bottom.y != wantBotY) &&
            bottom.y > 0 && bottom.y < (std::max)(targetH, prevH)) {
            const uintptr_t botPanel = Object() + A::PanelBottom;
            const uintptr_t setPos = Read<uintptr_t>(Read<uintptr_t>(botPanel) + 4);
            if (setPos && Readable(setPos, 1)) {
                using SetPosFn = void(__thiscall*)(void*, int, int);
                reinterpret_cast<SetPosFn>(setPos)(reinterpret_cast<void*>(botPanel), wantBotX, wantBotY);
            }
        }
    }
}

void Present(int state) {
    const ULONGLONG now = GetTickCount64();
    const bool shown = Read<int>(Object() + A::Visible) != 0;
    // Ownership never outlives state 12 (into Creation, the world or back to the Lobby).
    if (committed && state != 12) Restore("state");
    // Each appearance of the window in state 12 is an entry: Prev/Next hide and show it again.
    const bool present = shown && state == 12;
    if (present && !wasPresent) {
        ++entry; entryAt = now; fallback = false;
        if (Budget(Topic::Own)) Probe("entry %u committed=%d", entry, committed ? 1 : 0);
    }
    wasPresent = present;
    // The screen stays ours while the window is still visible after state 12: the slide-out back to the Lobby, into Character
    // Creation (state 13 starts in the same frame as its slide-out) or into the world. Bounded to 3 s.
    if (state == 12) { owned = true; ownedAt = now; }
    else if (owned && (!shown || now - ownedAt > 3000)) owned = false;
    if (state != 9 && state != 12 && state != 13 && !owned) return;
    // Fonts and layout are prepared on the front end, ahead of the first visible frame (R16).
    const int W = static_cast<int>(width.load()), H = static_cast<int>(height.load());
    const bool ready = Ui::Ready();
    if (layoutEpoch != epochs.Layout() || layout.width != W || layout.height != H || (ready && !preparedReady)) {
        if (committed) Restore("layout");
        layout = Ui::CalculateLayout(W, H);
        prepared = ready && layout.valid && Ui::Prepare(layout);
        layoutEpoch = epochs.Layout(); preparedReady = ready;
        const auto& e = layout.controls[A::EnterIndex];
        if (Budget(Topic::Suppress))
            Probe("layout screen=%dx%d valid=%d ready=%d prepared=%d card=%d,%d %dx%d enter=%d,%d %dx%d", W, H, layout.valid ? 1 : 0, ready ? 1 : 0,
                prepared ? 1 : 0, layout.card.x, layout.card.y, layout.card.w, layout.card.h, e.x, e.y, e.w, e.h);
    }
    if (state != 12 && !owned) { lastOwnedState = state; return; }
    if (state == 12) SyncRootBounds();
    const int camera = Read<int>(base + A::CameraRva);
    if (state != lastOwnedState && state != 12 && Budget(Topic::Suppress)) Probe("owned-after state=%d shown=%d camera=%d", state, shown ? 1 : 0, camera);
    lastOwnedState = state;
    // Bits: 1 slots, 2 device, 4 fonts, 8 layout, 16 prepare, 32 window size differs from the backbuffer, 64 identity.
    unsigned failed = 0;
    if (!slotsPatched.load()) failed |= 1;
    if (!device.load()) failed |= 2;
    if (!ready) failed |= 4;
    if (!layout.valid) failed |= 8;
    if (!prepared) failed |= 16;
    if (Read<int>(Object() + 12) != W || Read<int>(Object() + 16) != H) failed |= 32;
    if (!Identified()) failed |= 64;
    if (failed != lastFailed && Budget(Topic::Suppress)) Probe("armed=%d failed=0x%X state=%d", failed ? 0 : 1, failed, state);
    lastFailed = failed;
    armed = !failed;
    if (committed && failed) Restore("failed");
    const Dock dock = MeasureDock();
    TrackDock(dock, camera);
    Latch(dock, camera);
    if (state == 12 && armed && shown) {
        if (committed) {
            if (acknowledgedInput != epochs.Input()) { Release(); acknowledgedInput = epochs.Input(); }
            if (restFrames >= 12) SelfHeal();
        } else if (!fallback) {
            // Fail open: panels that hold still for 1.5 s off the rest rows keep the native rectangles for this entry.
            if (restFrames >= 12 && camera == 0 && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) Commit(dock, now);
            else if (restFrames == 0 && stillFrames >= 90) {
                fallback = true;
                if (Budget(Topic::Own))
                    Probe("fallback reason=rest entry=%u top=%d,%d bottom=%d,%d camera=%d", entry, dock.top.x, dock.top.y, dock.bottom.x, dock.bottom.y, camera);
            }
        }
    }
    // Draw only when this frame's native draw was suppressed, so a frame never shows both screens or neither (R16).
    if (!drawn) {
        if (suppress && shown && !missLogged && Budget(Topic::Suppress)) { missLogged = true; Probe("draw-missed state=%d", state); }
        return;
    }
    static Ui::Presentation p;
    p.layout = layout; p.data = snapshot; p.top = dock.pT; p.bottom = dock.pB; p.entry = entry; p.custom = !fallback;
    // Before the commit (and after a restore) the native controls still sit on their own rectangles, so their hover means nothing
    // on the custom plates; they show idle until input is eligible.
    const bool live = fallback || (committed && InputEligible());
    const bool panel = dock.bottom.visible != 0;
    for (size_t i = 0; i < A::Controls.size(); ++i) {
        const Box b = ReadBox(Control(i));
        const auto flags = Read<unsigned short>(Control(i) + A::Flags);
        p.native[i] = {b.x, b.y, b.w, b.h};
        p.states[i] = (flags & 4) ? 3 : (!live || !(flags & 1) ? 0 : ((flags & 2) ? 2 : 1));
        p.shown[i] = panel && b.visible && b.w > 0 && b.h > 0;
    }
    unsigned children = 0, visible = 0; Children(children, visible);
    p.modal = visible > 0 || !NativeGuardClear();
    Ui::Render(p);
}
}
RecreateCharacterSelection& RecreateCharacterSelection::Get() { static RecreateCharacterSelection module; return module; }
const char* RecreateCharacterSelection::Name() const { return ModNames::RecreateCharacterSelection; }
void RecreateCharacterSelection::SetEnabled(bool value) { requested.store(value); if (!value) returning.store(false); IClientMod::SetEnabled(value); InvalidateInput(); }
void RecreateCharacterSelection::Init() {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    Probe("probe-build phase=V2 base=0x%08lX log=%d", static_cast<unsigned long>(base), g_bEnableLog ? 1 : 0);
    const void* detours[] = {reinterpret_cast<void*>(HookEvent), reinterpret_cast<void*>(HookState)};
    void** originals[] = {reinterpret_cast<void**>(&originalEvent), reinterpret_cast<void**>(&originalState)};
    for (const auto& target : A::Targets) {
        const auto address = base + target.rva;
        if (!Readable(address, 16) || memcmp(reinterpret_cast<void*>(address), target.bytes.data(), 16)) {
            Probe("fallback-signature %s address=0x%08lX", target.name, static_cast<unsigned long>(address)); return;
        }
    }
    size_t created = 0;
    for (; created < A::Targets.size(); ++created) {
        const auto address = base + A::Targets[created].rva;
        const auto status = MH_CreateHook(reinterpret_cast<void*>(address), const_cast<void*>(detours[created]), originals[created]);
        Probe("hook-created %s status=%d", A::Targets[created].name, static_cast<int>(status));
        if (status != MH_OK) break;
    }
    if (created != A::Targets.size()) {
        for (size_t i = 0; i < created; ++i) MH_RemoveHook(reinterpret_cast<void*>(base + A::Targets[i].rva));
        return;
    }
    for (const auto& target : A::Targets) {
        const auto status = MH_EnableHook(reinterpret_cast<void*>(base + target.rva));
        Probe("hook-enabled %s status=%d", target.name, static_cast<int>(status));
        if (status != MH_OK) return;
    }
    hooksReady.store(true);
    slotsPatched.store(PatchSlots());
    Probe("slots-patched %d", slotsPatched.load() ? 1 : 0);
    InitReturn();
}
void RecreateCharacterSelection::Update(int /*state*/) {}
void RecreateCharacterSelection::Render(int state) {
    if (!hooksReady.load() || !requested.load() || !Owner()) return;
    static int observed = -1;
    static ULONGLONG lobbySample = 0;
    if (state != observed) {
        if (Budget(Topic::State)) Probe("game-state from=%d to=%d device=%d layoutEpoch=%u", observed, state, device.load() ? 1 : 0, epochs.Layout());
        if (state == 12) Enter();
        // The Lobby camera before START and on the way into CharSelect, to compare with the pose the return flight ends on.
        if (state == 9) { CameraProbe("lobby-camera-enter"); lobbySample = GetTickCount64() + 1500; }
        if (state == 12 && observed == 9) CameraProbe("start-camera");
        observed = state;
    }
    if (state == 9 && lobbySample && GetTickCount64() >= lobbySample) { CameraProbe("lobby-camera-idle"); lobbySample = 0; }
    if (returning.load()) Follow(state);
    const Calls frame = calls;
    const unsigned packed = (std::min)(frame.alpha, 255u) | (std::min)(frame.clipped, 255u) << 8 | (std::min)(frame.plain, 255u) << 16;
    if ((state == 12 || packed) && (packed != lastPacked || (state == 12 && entryFrames < 6)) && Budget(Topic::Slots)) {
        float alpha = 0; memcpy(&alpha, &frame.alphaArg, sizeof(alpha));
        Probe("slots state=%d frame=%u alpha=%u clipped=%u plain=%u alphaArg=%.3f alphaMode=%d clip=%d,%d,%d,%d clipMode=%d plainArg=%d", state, entryFrames,
            frame.alpha, frame.clipped, frame.plain, static_cast<double>(alpha), frame.alphaMode, frame.clip[0], frame.clip[1], frame.clip[2], frame.clip[3],
            frame.clipMode, frame.plainArg);
    }
    lastPacked = packed;
    Present(state);
    if (state != 12) return;
    ObserveCharacterSelection();
    ++entryFrames;
}
// Called on another thread at exit: only the panel's vtable pointer is put back (a CAS); the controls stay where they are.
void RecreateCharacterSelection::Shutdown() { requested.store(false); UnpatchSlots(); RestorePanel(); InvalidateInput(); }
void RecreateCharacterSelection::InvalidateInput() { epochs.FocusLost(); }
void RecreateCharacterSelection::InvalidateLayout() { epochs.LayoutChanged(); }
void RecreateCharacterSelection::DeviceReady(bool ready) { device.store(ready); InvalidateLayout(); }
void RecreateCharacterSelection::ObserveEndScene(unsigned w, unsigned h) {
    const unsigned oldWidth = width.exchange(w), oldHeight = height.exchange(h);
    if (oldWidth != w || oldHeight != h) InvalidateLayout();
}
// The registry stops calling Render once the mod is disabled (or crashed), so the restore for that case runs here.
void RecreateCharacterSelection::FinishFrame() {
    SafeRead::AdvanceFrame();
    if (committed && !requested.load() && Owner()) Restore("disabled");
    calls = Calls{}; drawn = false; suppress = armed && requested.load(); armed = false;
}
bool RecreateCharacterSelection::IsReturning() { return returning.load() && GetTickCount64() - returnAt.load() < ReturnLimit; }
}
