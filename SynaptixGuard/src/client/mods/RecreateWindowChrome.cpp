#include "core/Globals.h"
#include "core/SafeRead.h"
#include "mods/RecreateWindowChrome.h"
#include "mods/GradeVisuals.h"
#include "mods/OreWindow.h"
#include "mods/windows/WindowModule.h"
#include "mods/windows/WindowRegistry.h"
#include "MinHook.h"
#include "hooks/D3D.h"
#include "addresses/RecreateWindowChrome.h"
#include "addresses/windows/CGUIEventNoticeWindows.h"
#include "ui/windows/CGUIEventNoticeWindows.h"
#include "protocol/ModNames.h"
#include "ui/RecreateWindowChrome.h"
#include "ui/RadarMarkerGeometry.h"
#include "ui/RadarMapRegistry.h"
#include "ui/ChatCopy.h"
#include "ui/ChatEmotes.h"
#include "backends/imgui_impl_dx9.h"
#include "imgui.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <fstream>
#include <vector>
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace Mods {
namespace {
namespace A = Addresses::RecreateWindowChrome;
namespace Ui = UI::RecreateWindowChrome;
using PlainFn = int(__thiscall*)(void*, int);
constexpr int InGameState = 20;
// Flag files in the client's Synaptix folder: the first keeps every window native, `window_chrome_<name>_native.flag` keeps one window native,
// `window_chrome_survey.flag` adds the numbered survey overlay of spike S5a. All are polled twice a second, no rebuild needed.
constexpr wchar_t FlagPath[] = L"Synaptix\\window_chrome_native.flag";
constexpr wchar_t SurveyFlagPath[] = L"Synaptix\\window_chrome_survey.flag";

uintptr_t base = 0;
std::atomic<bool> requested{true}, native{false}, fault{false}, surveyOverlay{false};
std::atomic<int> gameState{0};
std::atomic<int> chatCopyX{0},chatCopyY{0},chatBoardX{0},chatBoardY{0},chatBoardW{0},chatBoardH{0};
std::atomic<bool> chatCopyPending{false},chatBoardReady{false},chatInputFocused{false};
std::atomic<bool> chatHidden{false},chatTogglePending{false},chatHideReady{false},chatMouseCaptured{false};
std::atomic<bool> chatEditReady{false},chatEscapePending{false};
std::atomic<bool> chatImeComposing{false};
std::atomic<int> chatInsertPending{0};
std::atomic<bool> chatEmotePicker{false},chatCompactEmoteReady{false};
std::atomic<bool> eventHubReady{false},eventHubOpen{false},eventHubMouseCaptured{false};
std::atomic<bool> eventHubOccluded{false},eventHubRadarDrawn{false},eventHubPanelReady{false};
std::atomic<int> eventHubX{0},eventHubY{0},eventHubCount{0};
std::atomic<int> eventPanelX{0},eventPanelY{0},eventPanelW{0},eventPanelH{0};
std::atomic<int> eventInfoX{0},eventInfoY{0},eventInfoW{0},eventInfoH{0};
constexpr int EventHubButtonSize = 16;
uintptr_t eventHubOwner=0;
std::atomic<int> chatEmoteX{0},chatEmoteY{0};
bool chatEmotesInstalled=false;
constexpr uintptr_t ChatBoardRva=0x21BBD0,ChatRowRva=0x21BD50,ChatTextRva=0x4AE590;
using ChatBoardFn=int(__thiscall*)(void*,int);
using ChatRowFn=int(__thiscall*)(void*,uint16_t,int,int,uint8_t);
using ChatTextFn=int(__cdecl*)(int,int,char*,int,int,float);
ChatBoardFn originalChatBoard=nullptr;
ChatRowFn originalChatRow=nullptr;
ChatTextFn originalChatText=nullptr;
thread_local bool drawChatEmotes=false;
IDirect3DTexture9* chatEmoteTexture=nullptr;
IDirect3DDevice9* chatEmoteTexDevice=nullptr;
int chatEmoteAtlasW=768,chatEmoteAtlasH=256;
ULONGLONG chatEmoteTexRetry=0;
std::atomic<int> chatHideX{0},chatHideY{0},chatRestoreX{0},chatRestoreY{0};
constexpr int ChatLauncherSize=20;
constexpr uintptr_t ChatGlobalRva=0x23BBA38,ChatCompactVtableRva=0x6BAB6C,ChatCompactDrawRva=0x30D4F0;
constexpr uintptr_t ChatEditOffset=5768,ChatCompactOffset=11264;
bool chatRestoreFull=false;
constexpr wchar_t ViewRangeDotsCfgPath[] = L"Synaptix\\view_range_dots.cfg";
constexpr wchar_t UpgradeSkipAnimCfgPath[] = L"Synaptix\\upgrade_skip_anim.cfg";
std::atomic<int> viewRangeDotsPref{-1};
std::atomic<bool> optionDotsReady{false}, optionMouseCaptured{false};
std::atomic<int> optionDotsX{0}, optionDotsY{0}, optionDotsW{0}, optionDotsH{0};
std::atomic<uint64_t> optionDotsStampMs{0};
std::atomic<bool> upgradeSkipAnim{false}, upgradeSkipReady{false}, upgradeMouseCaptured{false};
std::atomic<int> upgradeSkipX{0}, upgradeSkipY{0}, upgradeSkipW{0}, upgradeSkipH{0};
std::atomic<uint64_t> upgradeSkipStampMs{0};
bool viewRangeHooksInstalled = false;
using ViewRangeSceneFn = void(__thiscall*)(void*);
using DrawRangeDotsFn = void(__cdecl*)(float*, float, int, uint8_t);
ViewRangeSceneFn originalViewRangeScene = nullptr;
DrawRangeDotsFn originalDrawRangeDots = nullptr;
thread_local bool inViewRangeScene = false;
thread_local bool gmViewRangeDrawn = false;
DWORD ownerThread = 0;
bool threadFault = false;

// Probe build: records are bounded, per topic and in total.
enum class Topic : size_t { Init, State, Gate, Open, Survey, Stats, Fault, Chrome, Count };
constexpr unsigned limits[static_cast<size_t>(Topic::Count)] = {24, 40, 40, 40, 700, 8, 8, 60};
unsigned spent[static_cast<size_t>(Topic::Count)] = {};
std::mutex probeMutex;
constexpr bool kProbeEnabled = false;
unsigned records = 0;
void Probe(const char* format, ...) {
    (void)format;
    return;
    std::lock_guard<std::mutex> lock(probeMutex);
    if (records >= 900) return;
    ++records;
    char line[400];
    int n = snprintf(line, sizeof(line), "%llu [RecreateWindowChrome] ", GetTickCount64());
    if (n < 0) return;
    va_list args; va_start(args, format);
    const int body = vsnprintf(line + n, sizeof(line) - n - 2, format, args);
    va_end(args);
    n += body < 0 ? 0 : (std::min)(body, static_cast<int>(sizeof(line)) - n - 3);
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    OutputDebugStringA(line);
    if (!g_bEnableLog) return;
    static HANDLE file = CreateFileW(L"Synaptix\\RecreateWindowChrome-probe.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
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
// Stage G: Direct read ONLY for addresses mathematically dominated by an enclosing Readable(base, N) check.
template<typename T> __forceinline T UnsafeRead(uintptr_t address) noexcept {
    T value{};
    memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
    return value;
}
bool Owner() {
    const DWORD current = SafeRead::FastCurrentThreadId();
    if (!ownerThread) ownerThread = current;
    if (ownerThread != current) { if (!threadFault) Probe("fallback-thread owner=%lu current=%lu", ownerThread, current); threadFault = true; return false; }
    return true;
}
// Uncached cursor query for exact click hit-testing in HandleWndProc.
bool CursorInGameUncached(float& cx, float& cy) {
    if (!g_hGameWindow || GetForegroundWindow() != g_hGameWindow) return false;
    POINT point{}; RECT client{};
    if (!GetCursorPos(&point) || !ScreenToClient(g_hGameWindow, &point) || !GetClientRect(g_hGameWindow, &client)) return false;
    if (point.x < 0 || point.y < 0 || point.x >= client.right || point.y >= client.bottom) return false;
    cx = static_cast<float>(point.x); cy = static_cast<float>(point.y);
    return true;
}
// Cursor in game pixels, cached once per frame (keyed on SafeRead::CurrentFrameGen()) to avoid 48-64 USER32 syscalls/frame.
bool CursorInGame(float& cx, float& cy) {
    thread_local uint32_t s_cachedGen = 0u;
    thread_local bool s_cachedInside = false;
    thread_local float s_cachedX = 0.0f, s_cachedY = 0.0f;
    const uint32_t gen = SafeRead::CurrentFrameGen();
    if (s_cachedGen != gen) {
        s_cachedGen = gen;
        s_cachedInside = CursorInGameUncached(s_cachedX, s_cachedY);
    }
    if (!s_cachedInside) return false;
    cx = s_cachedX; cy = s_cachedY;
    return true;
}

struct Target {
    const char* name; uintptr_t vtableRva, expectedRva;
    const Windows::ModuleDescriptor* mod = nullptr;
    bool patched = false, wasVisible = false, skipLogged = false;
    unsigned opens = 0, visibleFrames = 0, surveys = 0, calls = 0, chromed = 0; int firstArgument = -1;
    std::atomic<bool> nativeFlag{false};
    wchar_t flagPath[96] = {};
};
Target targets[] = {
    {"Skill", A::SkillVtableRva, A::PlainExpectedRva}, {"Force", A::ForceVtableRva, A::PlainExpectedRva},
    {"Journal", A::JournalVtableRva, A::PlainExpectedRva}, {"Mailbox", A::MailboxVtableRva, A::PlainExpectedRva},
    {"MailboxRead", A::MailboxReadVtableRva, A::PlainExpectedRva}, {"MailboxWrite", A::MailboxWriteVtableRva, A::PlainExpectedRva},
    {"Option", A::OptionVtableRva, A::PlainExpectedRva}, {"Macro", A::MacroVtableRva, A::PlainExpectedRva},
    {"Summoner", A::RecallWindowVtableRva, A::PlainExpectedRva},
    {"MobControl", A::MobControlVtableRva, A::PlainExpectedRva},
    {"Buddy", A::BuddyVtableRva, A::BuddyPlainExpectedRva},
    {"Shop", A::ShopVtableRva, A::PlainExpectedRva},
    {"Combine", A::CombineVtableRva, A::PlainExpectedRva},
    {"CombineResult", A::CombineResultVtableRva, A::PlainExpectedRva},
    {"Upgrade", A::UpgradeVtableRva, A::PlainExpectedRva},
    {"CharInfo", A::CharInfoVtableRva, A::PlainExpectedRva},
    {"Help", A::HelpVtableRva, A::PlainExpectedRva},
    {"NpcSelect", A::NpcSelectVtableRva, A::PlainExpectedRva},
    {"NpcQuestJournal", A::NpcQuestJournalVtableRva, A::PlainExpectedRva},
    {"Briefing", A::BriefingVtableRva, A::PlainExpectedRva},
    {"SmallBriefing", A::SmallBriefingVtableRva, A::PlainExpectedRva},
    {"QuestReward", A::QuestRewardVtableRva, A::PlainExpectedRva},
    {"Inventory", A::InventoryVtableRva, A::PlainExpectedRva}, {"Equipment", A::EquipmentVtableRva, A::PlainExpectedRva},
    {"Bag", A::BagVtableRva, A::PlainExpectedRva},
    {"QuestProgress", A::QuestProgressVtableRva, A::PlainExpectedRva},
    {"Chat", A::ChatVtableRva, A::PlainExpectedRva},
    {"Ore", A::OreVtableRva, A::PlainExpectedRva}, {"OreRvr", A::OreRvrVtableRva, A::PlainExpectedRva},
    {"Radar", A::RadarVtableRva, A::PlainExpectedRva},
    {"DialogInput", A::DialogInputVtableRva, A::PlainExpectedRva},
    {"DialogMsg", A::DialogMessageVtableRva, A::PlainExpectedRva},
    {"DialogNum", A::DialogNumInputVtableRva, A::PlainExpectedRva},
};
constexpr size_t TargetCount = sizeof(targets) / sizeof(targets[0]);
constexpr size_t ModTargetMax = 96;
Target modTargets[ModTargetMax] = {};
size_t modTargetCount = 0;
Target* Find(uintptr_t window) {
    const uintptr_t vtable = Read<uintptr_t>(window);
    for (Target& t : targets) if (t.patched && vtable == base + t.vtableRva) return &t;
    for (size_t i = 0; i < modTargetCount; ++i)
        if (modTargets[i].patched && vtable == base + modTargets[i].vtableRva) return &modTargets[i];
    return nullptr;
}
bool NativeOverride(uintptr_t vtableRva) {
    for (const auto& target : targets)
        if (target.vtableRva == vtableRva) return target.nativeFlag.load();
    for (size_t i = 0; i < modTargetCount; ++i)
        if (modTargets[i].vtableRva == vtableRva) return modTargets[i].nativeFlag.load();
    return false;
}
bool ChatNativeOverride() { return NativeOverride(A::ChatVtableRva); }

// std::list walk: head = sentinel node, node = {next, prev, value @ +8}. The size and the step count are bounded.
template<typename F> unsigned WalkList(uintptr_t list, F&& visit) {
    const uintptr_t head = Read<uintptr_t>(list + A::ListHead);
    const unsigned size = Read<unsigned>(list + A::ListSize);
    if (!head || size > 256) return 0;
    uintptr_t node = Read<uintptr_t>(head);
    unsigned i = 0;
    for (; i < size && i < 256 && node && node != head; ++i) {
        visit(i, Read<uintptr_t>(node + A::NodeValue));
        node = Read<uintptr_t>(node);
    }
    return i;
}

// One line per child: the data a later slice needs to tell the frame, title, close button and content apart.
void LogSurvey(uintptr_t window, const Target& t) {
    Probe("survey win=%s open=%u frame=%u rect=%d,%d,%d,%d vis=%d col=%08lX tex=%04X/%04X kids=%u subs=%u", t.name, t.opens, t.visibleFrames,
        Read<int>(window + A::X), Read<int>(window + A::Y), Read<int>(window + A::W), Read<int>(window + A::H), Read<int>(window + A::Visible),
        static_cast<unsigned long>(Read<unsigned>(window + A::Color)), Read<unsigned short>(window + A::TextureA), Read<unsigned short>(window + A::TextureB),
        Read<unsigned>(window + A::KidsList + A::ListSize), Read<unsigned>(window + A::SubsList + A::ListSize));
    WalkList(window + A::KidsList, [&](unsigned i, uintptr_t kid) {
        if (!kid || !Budget(Topic::Survey)) return;
        const uintptr_t vtable = Read<uintptr_t>(kid);
        const bool container = vtable == base + A::ContainerVtableRva;
        Probe("kid win=%s i=%u p=%08lX vt=%06lX%s rect=%d,%d,%d,%d vis=%d col=%08lX tex=%04X/%04X kids=%u", t.name, i, static_cast<unsigned long>(kid),
            static_cast<unsigned long>(vtable - base), container ? "(box)" : "", Read<int>(kid + A::X), Read<int>(kid + A::Y), Read<int>(kid + A::W), Read<int>(kid + A::H),
            Read<int>(kid + A::Visible), static_cast<unsigned long>(Read<unsigned>(kid + A::Color)), Read<unsigned short>(kid + A::TextureA), Read<unsigned short>(kid + A::TextureB),
            container ? Read<unsigned>(kid + A::KidsList + A::ListSize) : 0u);
    });
    WalkList(window + A::SubsList, [&](unsigned i, uintptr_t sub) {
        if (!sub || !Budget(Topic::Survey)) return;
        Probe("sub win=%s i=%u p=%08lX vt=%06lX rect=%d,%d,%d,%d vis=%d", t.name, i, static_cast<unsigned long>(sub), static_cast<unsigned long>(Read<uintptr_t>(sub) - base),
            Read<int>(sub + A::X), Read<int>(sub + A::Y), Read<int>(sub + A::W), Read<int>(sub + A::H), Read<int>(sub + A::Visible));
    });
}

// Native art that the Ether chrome replaces is hidden around the native call: a child's visibility dword (+40) or the alpha byte of the window's own colour.
struct Hidden { uintptr_t address; unsigned value; bool byte; unsigned replacement; };
constexpr int HiddenMax = 384;
// A parent window may draw another chromed window during its native pass.
// Keep each pass's snapshot separate until its own __finally restores it.
constexpr unsigned RenderDepthMax = 8;
thread_local unsigned renderDepth = 0;
thread_local Hidden hiddenFrames[RenderDepthMax][HiddenMax];
thread_local int hiddenCounts[RenderDepthMax] = {};
#define hidden (hiddenFrames[renderDepth])
#define hiddenCount (hiddenCounts[renderDepth])
void AddHidden(uintptr_t address, bool byte) {
    if (hiddenCount >= HiddenMax) return;
    hidden[hiddenCount++] = {address, byte ? static_cast<unsigned>(Read<unsigned char>(address)) : Read<unsigned>(address), byte, 0};
}
void AddColorOverride(uintptr_t address, unsigned color) {
    if (hiddenCount >= HiddenMax || !Readable(address,sizeof(unsigned))) return;
    hidden[hiddenCount++] = {address, Read<unsigned>(address), false, color};
}
void AddIntOverride(uintptr_t address, int replacement) {
    if (hiddenCount >= HiddenMax || !Readable(address, sizeof(int))) return;
    hidden[hiddenCount++] = {address, Read<unsigned>(address), false, static_cast<unsigned>(replacement)};
}
void LoadViewRangeDotsPref() {
    const HANDLE file = CreateFileW(ViewRangeDotsCfgPath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char value = 0;
    DWORD read = 0;
    if (ReadFile(file, &value, 1, &read, nullptr) && read == 1) {
        if (value == '0') viewRangeDotsPref.store(0);
        else if (value == '1') viewRangeDotsPref.store(1);
    }
    CloseHandle(file);
}
void SetViewRangeDots(bool enabled) {
    viewRangeDotsPref.store(enabled ? 1 : 0);
    const HANDLE file = CreateFileW(ViewRangeDotsCfgPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        const char value = enabled ? '1' : '0';
        DWORD written = 0;
        WriteFile(file, &value, 1, &written, nullptr);
        CloseHandle(file);
    }
}
void LoadUpgradeSkipPref() {
    const HANDLE file = CreateFileW(UpgradeSkipAnimCfgPath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char value = 0;
    DWORD read = 0;
    if (ReadFile(file, &value, 1, &read, nullptr) && read == 1) {
        upgradeSkipAnim.store(value == '1');
    }
    CloseHandle(file);
}
void SaveUpgradeSkipPref(bool enabled) {
    upgradeSkipAnim.store(enabled);
    const HANDLE file = CreateFileW(UpgradeSkipAnimCfgPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        const char value = enabled ? '1' : '0';
        DWORD written = 0;
        WriteFile(file, &value, 1, &written, nullptr);
        CloseHandle(file);
    }
}
bool EffectiveViewRangeDots() {
    const int pref = viewRangeDotsPref.load();
    if (pref >= 0) return pref != 0;
    const uintptr_t mgr = Readable(base + A::AvatarMgrGlobalRva, sizeof(uintptr_t)) ? Read<uintptr_t>(base + A::AvatarMgrGlobalRva) : 0;
    return mgr && Readable(mgr + A::AvatarGmOffset, sizeof(int)) && Read<int>(mgr + A::AvatarGmOffset) >= 1;
}
bool ApplyHidden() {
    __try {
        for (int i = 0; i < hiddenCount; ++i) {
            if (hidden[i].byte) *reinterpret_cast<unsigned char*>(hidden[i].address) = static_cast<unsigned char>(hidden[i].replacement);
            else *reinterpret_cast<unsigned*>(hidden[i].address) = hidden[i].replacement;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void RestoreHidden() {
    __try {
        for (int i = hiddenCount - 1; i >= 0; --i) {
            if (hidden[i].byte) *reinterpret_cast<unsigned char*>(hidden[i].address) = static_cast<unsigned char>(hidden[i].value);
            else *reinterpret_cast<unsigned*>(hidden[i].address) = hidden[i].value;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { fault.store(true); }
    hiddenCount = 0;
}

void ReadPotionControls(uintptr_t group, Ui::ChromeParams::MacroGroup& out) {
    const uintptr_t slider=group+A::MacroPotionSlider,spin=group+A::MacroPotionSpin,item=group+A::MacroPotionItem,slot=group+A::MacroPotionSlot;
    if(!Readable(slider,504) || !Readable(spin,916) || !Readable(item,1092) || !Readable(slot,88) ||
       Read<uintptr_t>(slider)!=base+A::SliderVtableRva || Read<uintptr_t>(spin)!=base+A::SpinVtableRva ||
       Read<uintptr_t>(item)!=base+A::ItemVtableRva || Read<uintptr_t>(slot)!=base+A::ObjectVtableRva ||
       Read<uint8_t>(slot+48)!=40 || Read<uint16_t>(slot+A::TextureA)!=2 || Read<uint16_t>(slot+A::TextureB)!=12) return;
    Ui::ChromeParams::PotionControls p;
    const auto rect=[&](uintptr_t object,Ui::ChromeParams::Well& r) {
        if(!Readable(object,60) || !Read<int>(object+A::Visible)) return false;
        r={static_cast<float>(Read<int>(object+A::X)),static_cast<float>(Read<int>(object+A::Y)),
           static_cast<float>(Read<int>(object+A::W)),static_cast<float>(Read<int>(object+A::H))};
        return r.w>=3 && r.h>=3 && r.x>=out.x+1 && r.y>=out.y+19 && r.x+r.w<=out.x+out.w-1 && r.y+r.h<=out.y+out.h-1;
    };
    if(!rect(slider,p.track) || !rect(slider+A::SliderThumb,p.thumb) || !rect(spin,p.spin) ||
       !rect(spin+A::SpinInput,p.input) || !rect(slot,p.slot)) return;
    const uintptr_t sliderArt[]={slider+A::SliderThumb,slider+A::SliderLeft,slider+A::SliderRight,slider+A::SliderFill};
    for(const auto object:sliderArt) if(Read<uintptr_t>(object)!=base+A::ObjectVtableRva || Read<uint8_t>(object+48)!=1 || Read<uint16_t>(object+A::TextureA)!=10) return;
    for(unsigned i=0;i<2;++i) {
        const uintptr_t arrow=spin+(i?A::SpinRight:A::SpinLeft);
        if(Read<uintptr_t>(arrow)!=base+A::ButtonVtableRva || !rect(arrow,p.arrows[i].rect)) return;
        const auto flags=Read<uint16_t>(arrow+36);
        p.arrows[i].hover=(flags&1)!=0;p.arrows[i].pressed=(flags&2)!=0;p.arrows[i].disabled=(flags&4)!=0;
    }
    const int minimum=Read<int>(slider+140),maximum=Read<int>(slider+144);
    if(maximum<=minimum || p.thumb.x<p.track.x || p.thumb.x+p.thumb.w>p.track.x+p.track.w ||
       p.input.x<p.spin.x || p.input.x+p.input.w>p.spin.x+p.spin.w) return;
    const auto flags=Read<uint16_t>(slider+36);
    p.hover=(flags&1)!=0;p.pressed=(flags&2)!=0;p.disabled=(flags&4)!=0;p.shown=true;
    out.potion=p;
    // Only draw-time alpha/decoration is replaced; observers, visibility of
    // interactive controls, numeric text/caret, item icon and quantity survive.
    AddHidden(slider+A::ColorAlphaByte,true);
    for(const auto object:sliderArt) AddHidden(object+A::ColorAlphaByte,true);
    AddHidden(spin+A::ColorAlphaByte,true);
    AddHidden(spin+A::SpinLeft+A::ColorAlphaByte,true);
    AddHidden(spin+A::SpinRight+A::ColorAlphaByte,true);
    AddHidden(slot+A::Visible,false);
}

void ReadMacroPageControls(uintptr_t group,unsigned selected,unsigned ordinal,Ui::ChromeParams::MacroGroup& out) {
    const auto rect=[&](uintptr_t object,Ui::ChromeParams::Well& r) {
        if(!Readable(object,60) || !Read<int>(object+A::Visible)) return false;
        r={static_cast<float>(Read<int>(object+A::X)),static_cast<float>(Read<int>(object+A::Y)),
           static_cast<float>(Read<int>(object+A::W)),static_cast<float>(Read<int>(object+A::H))};
        return r.w>=8 && r.h>=8 && r.x>=out.x+1 && r.y>=out.y+19 && r.x+r.w<=out.x+out.w-1 && r.y+r.h<=out.y+out.h-1;
    };
    const auto sprite=[&](uintptr_t object,unsigned frame) {
        return Readable(object,88) && Read<uintptr_t>(object)==base+A::ObjectVtableRva &&
            Read<uint8_t>(object+48)==40 && Read<uint16_t>(object+A::TextureA)==0 && Read<uint16_t>(object+A::TextureB)==frame;
    };
    if(selected==1) {
        Ui::ChromeParams::ActionCell cells[10]{};
        for(unsigned i=0;i<10;++i) {
            const uintptr_t item=group+A::MacroActionItems+A::MacroActionStride*i;
            if(!Readable(item,1092) || Read<uintptr_t>(item)!=base+A::ItemVtableRva || !rect(item,cells[i].rect)) return;
            // sub_504A20: index DWORD +92 == -1 is empty. Never clear or replace the item.
            cells[i].occupied=Read<int>(item+92)!=-1;cells[i].hover=(Read<uint16_t>(item+36)&1)!=0;
        }
        for(unsigned i=0;i<2;++i) if(!sprite(group+A::MacroActionBacking[i],i+1)) return;
        memcpy(out.actions,cells,sizeof(cells));out.actionCount=10;
        for(const auto offset:A::MacroActionBacking) AddHidden(group+offset+A::Visible,false);
    } else if(selected==2) {
        Ui::ChromeParams::ChatField fields[5]{};
        if(!sprite(group+A::MacroChatNumbers,3)) return;
        for(unsigned i=0;i<5;++i) {
            const uintptr_t input=group+A::MacroChatInputs+A::MacroChatStride*i;
            if(!Readable(input,448) || Read<uintptr_t>(input)!=base+A::InputVtableRva || !rect(input,fields[i].rect)) return;
            using Focus=BOOL(__thiscall*)(void*);
            fields[i].focused=reinterpret_cast<Focus>(base+0x1EA1D0)(reinterpret_cast<void*>(input))!=FALSE;
            const auto flags=Read<uint16_t>(input+36);fields[i].hover=(flags&1)!=0;fields[i].disabled=(flags&4)!=0;
        }
        memcpy(out.chat,fields,sizeof(fields));out.chatCount=5;
        AddHidden(group+A::MacroChatNumbers+A::Visible,false);
        for(unsigned i=0;i<5;++i) {
            const uintptr_t input=group+A::MacroChatInputs+A::MacroChatStride*i;
            // sub_5EAC50 draws the sprite then independent text/selection/caret.
            // Zero sprite alpha and the explicit border colour (+440), leaving
            // text colour (+136), content, focus and IME state untouched.
            AddHidden(input+A::ColorAlphaByte,true);AddHidden(input+440,false);
        }
    }
    const uintptr_t automatic=Read<uintptr_t>(group+A::MacroAutoVisual);
    if(Readable(automatic,1092) && Read<uintptr_t>(automatic)==base+A::ItemVtableRva && rect(automatic,out.autoButton.rect)) {
        out.hasAuto=true;out.autoOrdinal=static_cast<int>(ordinal)+1;
        const auto flags=Read<uint16_t>(automatic+36);
        out.autoButton.hover=(flags&1)!=0;out.autoButton.pressed=(flags&2)!=0;out.autoButton.disabled=(flags&4)!=0;
    }
}

void ReadMacroGroups(uintptr_t window, Ui::ChromeParams& p) {
    const unsigned selected=Read<uint8_t>(window+A::MacroSelectedTab);
    if(selected>=3) return;
    unsigned seenGroups=0;
    WalkList(window+A::KidsList,[&](unsigned,uintptr_t page) {
        if(Read<uintptr_t>(page)!=base+A::MacroPageVtables[selected] || !Read<int>(page+A::Visible)) return;
        WalkList(page+A::KidsList,[&](unsigned,uintptr_t group) {
            const unsigned ordinal=seenGroups++;
            if(p.macroGroupCount>=3 || ordinal>=3 || !Readable(group,720) || Read<uintptr_t>(group)!=base+A::MacroGroupVtables[selected] || !Read<int>(group+A::Visible)) return;
            const int x=Read<int>(group+A::X),y=Read<int>(group+A::Y),w=Read<int>(group+A::W),h=Read<int>(group+A::H);
            if(w<100 || h<18 || x<p.x || y<p.y+60 || x+w>p.x+p.w || y+h>p.y+p.h) return;
            const uintptr_t header=group+A::MacroGroupHeader;
            if(Read<uintptr_t>(header)!=base+A::MacroTabVtableRva || Read<uint8_t>(header+48)!=1 || Read<uint16_t>(header+A::TextureA)!=12) return;
            const uintptr_t artOffsets[]={A::MacroGroupLeft,A::MacroGroupRight,A::MacroGroupBody};
            for(const auto off:artOffsets) if(Read<uintptr_t>(group+off)!=base+A::ObjectVtableRva || Read<uint8_t>(group+off+48)!=1 || Read<uint16_t>(group+off+A::TextureA)!=12) return;
            auto& out=p.macroGroups[p.macroGroupCount++];
            out.x=static_cast<float>(x);out.y=static_cast<float>(y);out.w=static_cast<float>(w);out.h=static_cast<float>(h);
            out.expanded=Read<int>(group+A::MacroGroupExpanded)!=0;out.hover=(Read<uint16_t>(header+36)&1)!=0;
            out.accent=selected==0?static_cast<int>(ordinal):selected==1?3:4;
            const auto well=[&](uintptr_t object) {
                if(out.wellCount>=12 || !Readable(object,44) || !Read<int>(object+A::Visible)) return;
                const int kx=Read<int>(object+A::X),ky=Read<int>(object+A::Y),kw=Read<int>(object+A::W),kh=Read<int>(object+A::H);
                if(kw<5 || kh<5 || kx<x+1 || ky<y+19 || kx+kw>x+w-1 || ky+kh>y+h-1) return;
                out.wells[out.wellCount++]={static_cast<float>(kx),static_cast<float>(ky),static_cast<float>(kw),static_cast<float>(kh)};
            };
            if(out.expanded) {
                if(selected==0) { well(group+A::MacroPotionSlider);well(group+A::MacroPotionSpin);well(group+A::MacroPotionItem); }
                else if(selected==1) for(unsigned j=0;j<10;++j) well(group+A::MacroActionItems+A::MacroActionStride*j);
                else for(unsigned j=0;j<5;++j) well(group+A::MacroChatInputs+A::MacroChatStride*j);
                if(selected!=0) well(Read<uintptr_t>(group+A::MacroAutoVisual));
                if(selected==0) ReadPotionControls(group,out);
                else ReadMacroPageControls(group,selected,ordinal,out);
            }
            // Decoration only. Keep the header's visibility/observer and its native
            // text child, so title clicks, collapse/expand, localization and font survive.
            AddHidden(header+A::ColorAlphaByte,true);
            for(const auto off:artOffsets) AddHidden(group+off+A::Visible,false);
            AddHidden(group+A::ColorAlphaByte,true);
        });
    });
}

bool UnsafeReadArtRect(uintptr_t object,Ui::ChromeParams::Well& r) noexcept {
    r={static_cast<float>(UnsafeRead<int>(object+A::X)),static_cast<float>(UnsafeRead<int>(object+A::Y)),
       static_cast<float>(UnsafeRead<int>(object+A::W)),static_cast<float>(UnsafeRead<int>(object+A::H))};
    return r.w>0 && r.h>0 && r.w<=4096 && r.h<=4096 && r.x>-32768 && r.x<32768 && r.y>-32768 && r.y<32768;
}
bool ReadArtRect(uintptr_t object,Ui::ChromeParams::Well& r) {
    if(!Readable(object,60)) return false;
    return UnsafeReadArtRect(object,r);
}
bool Intersects(const Ui::ChromeParams::Well& a,const Ui::ChromeParams::Well& b) {
    return a.x<b.x+b.w && a.x+a.w>b.x && a.y<b.y+b.h && a.y+a.h>b.y;
}
bool ReadQuestProgress(uintptr_t window,Ui::ChromeParams& p) {
    if(!Readable(window,2436) || Read<uintptr_t>(window+324)!=base+A::ContainerVtableRva)return false;
    auto& q=p.progress;if(!ReadArtRect(window+324,q.strip) || q.strip.w<60 || q.strip.h<10 || q.strip.h>80)return false;
    const unsigned selected=Read<uint8_t>(window+1244);
    const uintptr_t bar=window+324,close=window+1248;
    WalkList(bar+A::KidsList,[&](unsigned,uintptr_t child) {
        if(child==close && Read<uintptr_t>(child)==base+A::ButtonVtableRva && ReadArtRect(child,q.close)) {
            q.hasClose=true;const auto flags=Read<uint16_t>(child+36);q.closeHover=(flags&1)!=0;q.closePressed=(flags&2)!=0;return;
        }
        if(child<window+452 || child>=window+452+8*88 || (child-(window+452))%88 || q.count>=8 ||
           Read<uintptr_t>(child)!=base+A::ObjectVtableRva || !Read<int>(child+A::Visible) || Read<uint8_t>(child+48)!=35 || Read<uint16_t>(child+A::TextureA)!=2)return;
        Ui::ChromeParams::Well rect;if(!ReadArtRect(child,rect) || rect.w<8 || rect.w>48 || rect.h<8 || rect.h>48 || !Intersects(rect,q.strip))return;
        auto& icon=q.icons[q.count++];icon.rect=rect;icon.selected=(child-(window+452))/88==selected;icon.hover=(Read<uint16_t>(child+36)&1)!=0;
    });
    if(q.count<6 || !q.hasClose)return false;
    q.hasOre=OreWindow::ShortcutRect(q.ore.x,q.ore.y,q.ore.w,q.ore.h,q.oreHover) && OreWindow::ReadVisible(q.oreVisible);
    if(selected<8) {
        const uintptr_t detail=window+1408+128*selected;
        bool attached=false;WalkList(window+A::KidsList,[&](unsigned,uintptr_t child){if(child==detail)attached=true;});
        if(attached && Read<uintptr_t>(detail)==base+A::ContainerVtableRva && Read<int>(detail+A::Visible) && ReadArtRect(detail,q.detail) && q.detail.w<=800 && q.detail.h<=800)q.hasDetail=true;
        const uintptr_t highlight=window+1156;
        if(Read<uintptr_t>(highlight)==base+A::ObjectVtableRva && Read<uint8_t>(highlight+48)==35 && Read<uint16_t>(highlight+A::TextureA)==2 && Read<uint16_t>(highlight+A::TextureB)==0)
            AddHidden(highlight+A::ColorAlphaByte,true);
    }
    q.shown=true;return true;
}
struct TerrainCache {
    IDirect3DTexture9* texture=nullptr;IDirect3DDevice9* device=nullptr;
    unsigned map=256,w=0,h=0,rw=0,rh=0;ULONGLONG retry=0;
} baseTerrainCache,detailTerrainCache[2],highTerrainCache;
struct TerrainMeta {unsigned map=256,w[2]={},h[2]={};} terrainMeta;
void ReleaseTerrainCache(TerrainCache& cache) {if(cache.texture)cache.texture->Release();cache=TerrainCache{};}
void ReleaseTerrain() {ReleaseTerrainCache(baseTerrainCache);for(auto& cache:detailTerrainCache)ReleaseTerrainCache(cache);ReleaseTerrainCache(highTerrainCache);}
bool LoadTerrain(unsigned map,const char* path,unsigned group=0,unsigned frame=0) {
    auto* device=Hooks::D3D::g_pd3dDevice;if(!device)return false;
    if(group && frame>=2)return false;
    TerrainCache& terrainCache=group?detailTerrainCache[frame]:baseTerrainCache;
    const unsigned key=map+group*256+frame*65536;
    if(terrainCache.map==key && terrainCache.device==device && terrainCache.texture)return true;
    if(terrainCache.map==key && GetTickCount64()<terrainCache.retry)return false;
    ReleaseTerrainCache(terrainCache);terrainCache.map=key;terrainCache.device=device;terrainCache.retry=GetTickCount64()+5000;
    std::ifstream file(path,std::ios::binary|std::ios::ate);if(!file)return false;
    const auto length=file.tellg();if(length<36 || length>32*1024*1024)return false;
    file.seekg(0);std::vector<unsigned char> bytes(static_cast<size_t>(length));if(!file.read(reinterpret_cast<char*>(bytes.data()),length))return false;
    auto u32=[&](size_t off){uint32_t value=0;if(off+4<=bytes.size())memcpy(&value,bytes.data()+off,4);return value;};
    if(!u32(4)||u32(4)>256 || group>=u32(4))return false;
    terrainMeta=TerrainMeta{};terrainMeta.map=map;
    size_t scan=8;
    for(unsigned g=0;g<u32(4);++g){if(scan+4>bytes.size())return false;const unsigned count=u32(scan);scan+=4;if(count>4096)return false;
        for(unsigned f=0;f<count;++f){if(scan+24>bytes.size())return false;const unsigned size=u32(scan+20);if(size>bytes.size()-scan-24)return false;
            if(g==1 && f<2){terrainMeta.w[f]=u32(scan+4);terrainMeta.h[f]=u32(scan+8);}scan+=24+size;}}
    size_t pos=8,chosen=0;
    for(unsigned g=0;g<=group;++g){if(pos+4>bytes.size())return false;const unsigned count=u32(pos);pos+=4;if(!count || count>4096)return false;
        for(unsigned f=0;f<count;++f){if(pos+24>bytes.size())return false;const unsigned size=u32(pos+20);if(size>bytes.size()-pos-24)return false;
            if(g==group && f==frame){chosen=pos;break;}pos+=24+size;}
        if(chosen)break;
    }
    if(!chosen)return false;
    const unsigned rw=u32(chosen+4),rh=u32(chosen+8),w=u32(chosen+12),h=u32(chosen+16),size=u32(chosen+20);
    D3DFORMAT format=D3DFMT_UNKNOWN;unsigned block=0;
    if(!memcmp(bytes.data()+chosen,"DXT1",4)){format=D3DFMT_DXT1;block=8;}
    else if(!memcmp(bytes.data()+chosen,"DXT3",4)){format=D3DFMT_DXT3;block=16;}
    else if(!memcmp(bytes.data()+chosen,"DXT5",4)){format=D3DFMT_DXT5;block=16;}
    if(!block || !w || !h || w>4096 || h>4096 || !rw || !rh || rw>w || rh>h)return false;
    const size_t pitch=((w+3)/4)*block,rows=(h+3)/4;
    if(size<pitch*rows || size>bytes.size()-chosen-24)return false;
    IDirect3DTexture9* texture=nullptr;
    if(FAILED(device->CreateTexture(w,h,1,0,format,D3DPOOL_MANAGED,&texture,nullptr)))return false;
    D3DLOCKED_RECT lock{};if(FAILED(texture->LockRect(0,&lock,nullptr,0))){texture->Release();return false;}
    if(lock.Pitch<static_cast<int>(pitch)){texture->UnlockRect(0);texture->Release();return false;}
    for(size_t y=0;y<rows;++y)memcpy(static_cast<unsigned char*>(lock.pBits)+y*lock.Pitch,bytes.data()+chosen+24+y*pitch,pitch);
    texture->UnlockRect(0);terrainCache.texture=texture;terrainCache.w=w;terrainCache.h=h;terrainCache.rw=rw;terrainCache.rh=rh;
    Probe("radar terrain-loaded map=%u group=%u frame=%u size=%u,%u logical=%u,%u path=%s",map,group,frame,w,h,rw,rh,path);
    return true;
}
// High-detail assets are selected by map identity and verified world bounds.
// Missing, ambiguous or invalid registry entries preserve the native terrain.
bool LoadHighTerrain(unsigned map,const std::string& name,UI::RadarMapRegistry::Bounds bounds) {
    auto* device=Hooks::D3D::g_pd3dDevice;if(!device)return false;
    auto& cache=highTerrainCache;
    if(cache.map==map && cache.device==device && cache.texture)return true;
    if(cache.map==map && cache.device==device && GetTickCount64()<cache.retry)return false;
    ReleaseTerrainCache(cache);cache.map=map;cache.device=device;cache.retry=GetTickCount64()+5000;
    std::ifstream index("Synaptix/Maps/radar.index");
    std::string asset=index?UI::RadarMapRegistry::Select(index,name,bounds):std::string{};
    if(asset.empty() && map==1 && bounds.left==-13570 && bounds.top==-11420 && bounds.right==14006 && bounds.bottom==18866)asset="neutralC-radar.spr";
    if(asset.empty())return false;
    std::ifstream file(std::string("Synaptix/Maps/")+asset,std::ios::binary|std::ios::ate);
    if(!file)return false;const auto length=file.tellg();if(length<36 || length>32*1024*1024)return false;
    file.seekg(0);unsigned char header[36]={};if(!file.read(reinterpret_cast<char*>(header),sizeof(header)))return false;
    const auto u32=[&](size_t off){uint32_t x=0;memcpy(&x,header+off,4);return x;};
    const unsigned rw=u32(16),rh=u32(20),w=u32(24),h=u32(28),size=u32(32);
    if(u32(4)!=1 || u32(8)!=1 || memcmp(header+12,"DXT5",4) || w<128 || w>4096 || h<128 || h>4096 ||
       (w&(w-1)) || (h&(h-1)) || !rw || !rh || rw>w || rh>h || size!=w*h || length!=static_cast<std::streamoff>(36u+size))return false;
    std::vector<unsigned char> bytes(size);if(!file.read(reinterpret_cast<char*>(bytes.data()),size))return false;
    IDirect3DTexture9* texture=nullptr;if(FAILED(device->CreateTexture(w,h,1,0,D3DFMT_DXT5,D3DPOOL_MANAGED,&texture,nullptr)))return false;
    D3DLOCKED_RECT lock{};if(FAILED(texture->LockRect(0,&lock,nullptr,0))){texture->Release();return false;}
    const size_t pitch=(w/4u)*16u,rows=h/4u;if(lock.Pitch<static_cast<int>(pitch)){texture->UnlockRect(0);texture->Release();return false;}
    for(size_t y=0;y<rows;++y)memcpy(static_cast<unsigned char*>(lock.pBits)+y*lock.Pitch,bytes.data()+y*pitch,pitch);
    texture->UnlockRect(0);cache.texture=texture;cache.w=w;cache.h=h;cache.rw=rw;cache.rh=rh;
    Probe("radar high-detail loaded map=%u name=%s asset=%s logical=%ux%u",map,name.c_str(),asset.c_str(),rw,rh);return true;
}
bool ReadRadarTerrain(uintptr_t window,Ui::ChromeParams& p) {
    const uintptr_t mini=Read<uintptr_t>(base+0x23BBA98);
    if(!mini || !Readable(mini,2908) || UnsafeRead<uintptr_t>(mini)!=base+0x6B7BA4)return false;
    const unsigned map=UnsafeRead<uint8_t>(mini+2788);if(map==255)return false;
    using MapPath=const char*(__cdecl*)(unsigned char);
    const char* path=reinterpret_cast<MapPath>(base+0x35D540)(static_cast<unsigned char>(map));
    if(!path)return false;
    char safePath[260]={};unsigned n=0;
    for(;n+1<sizeof(safePath);++n){if(!Readable(reinterpret_cast<uintptr_t>(path+n),1))return false;safePath[n]=path[n];if(!safePath[n])break;}
    if(n==0 || n+1==sizeof(safePath) || strstr(safePath,"..") || !strstr(safePath,".spr"))return false;
    // Use the exact current map path supplied by the native map table, while
    // keeping our own texture so opening the large map cannot replace it.
    // Dominated by Readable(mini,2908) above and Readable(window,2896) in caller ReadRadar().
    const float left=static_cast<float>(UnsafeRead<int>(mini+2748)),top=static_cast<float>(UnsafeRead<int>(mini+2752));
    const float right=static_cast<float>(UnsafeRead<int>(mini+2756)),bottom=static_cast<float>(UnsafeRead<int>(mini+2760));
    const float sx=UnsafeRead<float>(window+564),sy=UnsafeRead<float>(window+568),px=UnsafeRead<float>(window+692),pz=UnsafeRead<float>(window+700);
    if(!(right>left && bottom>top && sx>0 && sy>0) || !std::isfinite(px) || !std::isfinite(pz) || px<left || px>right || pz<top || pz>bottom)return false;
    const float mx=UnsafeRead<float>(mini+2780),my=UnsafeRead<float>(mini+2784),vw=static_cast<float>(UnsafeRead<int>(mini+2632)),vh=static_cast<float>(UnsafeRead<int>(mini+2636));
    if(!(mx>0 && my>0 && vw>0 && vh>0) || !std::isfinite(mx) || !std::isfinite(my))return false;
    const float ox=static_cast<float>(UnsafeRead<int>(mini+2772)),oy=static_cast<float>(UnsafeRead<int>(mini+2776));
    if(!LoadTerrain(map,safePath,0,0))return false;
    struct Detail { bool valid=false; float x=0,y=0,scale=1; } details[2];
    const uintptr_t mapRecord=reinterpret_cast<uintptr_t>(path)-228;
    if(terrainMeta.map==map && Readable(mapRecord,460)) {
        unsigned detail=0;
        for(unsigned i=0;i<2;++i){const uintptr_t entry=mapRecord+384+20*i;const float z=UnsafeRead<float>(entry);if(z==0)continue;
            if(!std::isfinite(z)||z<=0 || detail>=2)break;
            const int ix=UnsafeRead<int>(entry+4),iy=UnsafeRead<int>(entry+8);if(ix < -1000000 || ix>1000000 || iy < -1000000 || iy>1000000)break;
            if(terrainMeta.w[detail] && terrainMeta.h[detail])details[detail]={true,static_cast<float>(ix),static_cast<float>(iy),z};
            ++detail;
        }
    }
    if(Readable(mini,3856))for(unsigned i=0;i<(std::min)(2u,static_cast<unsigned>(UnsafeRead<uint8_t>(mini+3316)));++i){
        if(details[i].valid)continue;
        const uintptr_t sub=mini+268*i;const float z=UnsafeRead<float>(sub+3584),x=static_cast<float>(UnsafeRead<int>(sub+3576)),y=static_cast<float>(UnsafeRead<int>(sub+3580));
        const int w=UnsafeRead<int>(sub+3500),h=UnsafeRead<int>(sub+3504);
        if(std::isfinite(z) && z>0 && w>0 && h>0)details[i]={true,x,y,z};
    }
    for(unsigned i=0;i<2;++i)if(details[i].valid && !LoadTerrain(map,safePath,1,i))details[i].valid=false;
    // The map loader (sub_75A510) uses the BSP filename at record+100;
    // this remains stable even when multiple map IDs share a terrain.
    std::string mapName;
    if(Readable(mapRecord+100,128))for(unsigned i=0;i<128;++i){char ch=UnsafeRead<char>(mapRecord+100+i);if(!ch)break;mapName.push_back(ch);}
    const auto slash=mapName.find_last_of("/\\");if(slash!=std::string::npos)mapName.erase(0,slash+1);
    const auto dot=mapName.find_last_of('.');if(dot!=std::string::npos)mapName.erase(dot);
    if(!UI::RadarMapRegistry::SafeName(mapName))mapName.clear();
    const UI::RadarMapRegistry::Bounds worldBounds{static_cast<int>(left),static_cast<int>(top),static_cast<int>(right),static_cast<int>(bottom)};
    const bool haveHigh=LoadHighTerrain(map,mapName,worldBounds);
    const auto& b=p.radar.board;const float angle=p.radar.angle*0.01745329252f,c=std::cos(angle),s=std::sin(angle);
    const float corners[4][2]={{-.5f,-.5f},{.5f,-.5f},{.5f,.5f},{-.5f,.5f}};
    for(int i=0;i<4;++i){const float dx=corners[i][0]*b.w,dy=corners[i][1]*b.h;
        const float wx=px+(c*dx+s*dy)/sx,wz=pz+(s*dx-c*dy)/sy;
        p.radar.terrainUv[i]={(ox+(wx-left)*mx)/vw*baseTerrainCache.rw/baseTerrainCache.w,(oy+(bottom-wz)*my)/vh*baseTerrainCache.rh/baseTerrainCache.h};
        if(haveHigh)p.radar.terrainHighUv[i]={(wx-left)/(right-left)*highTerrainCache.rw/highTerrainCache.w,(bottom-wz)/(bottom-top)*highTerrainCache.rh/highTerrainCache.h};
        for(unsigned j=0;j<2;++j)if(details[j].valid){const auto& cache=detailTerrainCache[j];const auto& d=details[j];
            p.radar.terrainDetailUv[j][i]={((wx-left)*mx-d.x)*d.scale/cache.w,((bottom-wz)*my-d.y)*d.scale/cache.h};}
        if(!std::isfinite(p.radar.terrainUv[i].x) || !std::isfinite(p.radar.terrainUv[i].y))return false;
    }
    // Bounded diagnostics for verifying native zoom and the actual texel footprint.
    static float lastSx=-1,lastSy=-1;static unsigned lastMap=256,logs=0;
    if(logs<32 && (map!=lastMap || std::fabs(sx-lastSx)>.0001f || std::fabs(sy-lastSy)>.0001f)){
        lastMap=map;lastSx=sx;lastSy=sy;++logs;
        const float bx=std::hypot(p.radar.terrainUv[1].x-p.radar.terrainUv[0].x,p.radar.terrainUv[1].y-p.radar.terrainUv[0].y)*baseTerrainCache.w;
        const float by=std::hypot(p.radar.terrainUv[3].x-p.radar.terrainUv[0].x,p.radar.terrainUv[3].y-p.radar.terrainUv[0].y)*baseTerrainCache.h;
        Probe("radar footprint map=%u zoom=%.5f,%.5f board=%.0f,%.0f base-texels=%.2f,%.2f player=%.1f,%.1f bounds=%.1f,%.1f,%.1f,%.1f map-scale=%.5f,%.5f viewport=%.0f,%.0f details=%u,%u",map,sx,sy,b.w,b.h,bx,by,px,pz,left,top,right,bottom,mx,my,vw,vh,details[0].valid?1:0,details[1].valid?1:0);
        for(unsigned j=0;j<2;++j)if(details[j].valid){const auto& cache=detailTerrainCache[j];
            const float dx=std::hypot(p.radar.terrainDetailUv[j][1].x-p.radar.terrainDetailUv[j][0].x,p.radar.terrainDetailUv[j][1].y-p.radar.terrainDetailUv[j][0].y)*cache.w;
            const float dy=std::hypot(p.radar.terrainDetailUv[j][3].x-p.radar.terrainDetailUv[j][0].x,p.radar.terrainDetailUv[j][3].y-p.radar.terrainDetailUv[j][0].y)*cache.h;
            Probe("radar detail-footprint frame=%u texels=%.2f,%.2f scale=%.5f origin=%.1f,%.1f",j,dx,dy,details[j].scale,details[j].x,details[j].y);}
    }
    p.radar.terrainMax={static_cast<float>(baseTerrainCache.rw)/baseTerrainCache.w,static_cast<float>(baseTerrainCache.rh)/baseTerrainCache.h};
    p.radar.terrain=(ImTextureID)(uintptr_t)baseTerrainCache.texture;
    if(haveHigh){p.radar.terrainHigh=(ImTextureID)(uintptr_t)highTerrainCache.texture;p.radar.terrainHighMax={static_cast<float>(highTerrainCache.rw)/highTerrainCache.w,static_cast<float>(highTerrainCache.rh)/highTerrainCache.h};}
    for(unsigned i=0;i<2;++i)if(details[i].valid){const auto& cache=detailTerrainCache[i];
        p.radar.terrainDetailMax[i]={static_cast<float>(cache.rw)/cache.w,static_cast<float>(cache.rh)/cache.h};p.radar.terrainDetail[i]=(ImTextureID)(uintptr_t)cache.texture;}
    return true;
}
struct RadarLayoutState {
    uintptr_t owner=0;bool captured=false;int dx[13]={},dy[13]={};bool valid[13]={};int mailW=0,mailH=0;
} radarLayout;
constexpr uintptr_t RadarLayoutOffsets[13]={1320,1808,2388,2548,812,920,1172,324,452,584,1696,2256,2712};
constexpr int RadarLayoutX[13]={127,121,86,104,1,1,5,24,26,26,0,4,66};
constexpr int RadarLayoutY[13]={2,137,143,143,1,1,16,32,34,34,4,146,143};
bool RadarLayoutIdentity(uintptr_t object,int index) {
    const uintptr_t kind=Read<uintptr_t>(object);
    if(index==12)return kind==base+A::SpriteVtableRva;
    return index<4?kind==base+A::ButtonVtableRva:index<6?kind==base+A::ObjectExVtableRva:index==6||index==11?kind==base+A::ImageTextVtableRva:index==7?kind==base+A::ContainerVtableRva:index<10?kind==base+A::ObjectExVtableRva:kind==base+0x6AEEC4;
}
void MoveRadarObject(uintptr_t object,int x,int y) {
    const uintptr_t table=Read<uintptr_t>(object),fn=Read<uintptr_t>(table+4);
    if(fn && Readable(fn,1))reinterpret_cast<void(__thiscall*)(void*,int,int)>(fn)(reinterpret_cast<void*>(object),x,y);
}
// Native marker visibility is circular. Reconcile only validated live radar instances,
// retaining the native marker objects, height limit, rotation and object lifecycle.
using RadarMarkerFn=int(__thiscall*)(void*,void*);
RadarMarkerFn originalRadarMarker=nullptr;bool radarMarkerInstalled=false;
// Stage F (zero-risk): cache validated marker readability per generation + vtable fn + nativeInside fast-path.
struct RadarMarkerValidEntry {
    uintptr_t marker = 0;
    unsigned gen = 0;
};
RadarMarkerValidEntry g_radarMarkerMemo[4096]{};
unsigned g_radarMarkerMemoGen = 1u;
uintptr_t g_radarMoveArrowFn = 0;
void InvalidateRadarMarkerMemo() {
    if (++g_radarMarkerMemoGen == 0u) {
        std::memset(g_radarMarkerMemo, 0, sizeof(g_radarMarkerMemo));
        g_radarMarkerMemoGen = 1u;
    }
}
constexpr uintptr_t RadarMarkerRva=0x2E1170;
int __fastcall HookRadarMarker(void* self,void*,void* item) {
    // Stage E/G: Hoist all window-invariant radar checks/reads once per frame + UnsafeRead on proven Readable spans.
    const uintptr_t window=reinterpret_cast<uintptr_t>(self),marker=reinterpret_cast<uintptr_t>(item);
    if(!requested.load(std::memory_order_relaxed) || native.load(std::memory_order_relaxed) || fault.load(std::memory_order_relaxed) ||
       gameState.load(std::memory_order_relaxed)!=InGameState || !ownerThread || ownerThread!=SafeRead::FastCurrentThreadId() ||
       radarLayout.owner!=window || !radarLayout.captured)return originalRadarMarker(self,item);

    struct RadarFrameCache {
        uint32_t frameGen = 0u;
        uintptr_t window = 0;
        bool valid = false;
        uintptr_t board = 0;
        uintptr_t dirParent = 0;
        uintptr_t addFn = 0;
        uintptr_t removeFn = 0;
        float cx = 0.f;
        float cy = 0.f;
        float avatarY = 0.f;
        float heightLimit = 0.f;
    };
    static RadarFrameCache s_rfc{};
    const uint32_t curGen = SafeRead::CurrentFrameGen();
    if(s_rfc.frameGen != curGen || s_rfc.window != window) {
        s_rfc.frameGen = curGen;
        s_rfc.window = window;
        s_rfc.valid = false;
        if(Readable(window,2896) && UnsafeRead<uintptr_t>(window)==base+A::RadarVtableRva && Read<uintptr_t>(base+0x23BBA94)==window) {
            Target* target=Find(window);
            if(target && !target->nativeFlag.load(std::memory_order_relaxed)) {
                // board [window+324..+452) and dirParent [window+1480..+1608) are strictly inside Readable(window,2896).
                const uintptr_t board=window+324,dirParent=window+1480;
                if(UnsafeRead<uintptr_t>(board)==base+A::ContainerVtableRva) {
                    const int bx=UnsafeRead<int>(board+A::X),by=UnsafeRead<int>(board+A::Y),bw=UnsafeRead<int>(board+A::W),bh=UnsafeRead<int>(board+A::H);
                    const float avatarY=UnsafeRead<float>(window+696),heightLimit=UnsafeRead<float>(window+720);
                    if(bw>=50 && bw<=180 && bh>=50 && bh<=180 && std::isfinite(avatarY) && std::isfinite(heightLimit) && heightLimit>=0.f) {
                        const uintptr_t boardVt=UnsafeRead<uintptr_t>(board),dirVt=UnsafeRead<uintptr_t>(dirParent);
                        // Separate vtable pointer derefs stay safe Read<uintptr_t>.
                        const uintptr_t add=Read<uintptr_t>(boardVt+124),remove=Read<uintptr_t>(dirVt+136);
                        s_rfc.board = board;
                        s_rfc.dirParent = dirParent;
                        s_rfc.addFn = Readable(add,1) ? add : 0;
                        s_rfc.removeFn = Readable(remove,1) ? remove : 0;
                        s_rfc.cx = static_cast<float>(bx+bw/2);
                        s_rfc.cy = static_cast<float>(by+bh/2);
                        s_rfc.avatarY = avatarY;
                        s_rfc.heightLimit = heightLimit;
                        s_rfc.valid = true;
                    }
                }
            }
        }
    }
    if(!s_rfc.valid)return originalRadarMarker(self,item);
    const uint32_t mSlot=(static_cast<uint32_t>(marker>>4u)*2654435761u)&4095u;
    RadarMarkerValidEntry& memo=g_radarMarkerMemo[mSlot];
    if(!(memo.gen==g_radarMarkerMemoGen && memo.marker==marker)) {
        if(!Readable(marker,304))return originalRadarMarker(self,item);
        memo={marker,g_radarMarkerMemoGen};
    }
    // Readable(marker,304) guarantees dot [marker+20..+80), marker+12, marker+292, and arrow [marker+184..+244) are readable.
    const uintptr_t dot=marker+20,arrow=marker+184;
    const int x=UnsafeRead<int>(dot+A::X),y=UnsafeRead<int>(dot+A::Y),w=UnsafeRead<int>(dot+A::W),h=UnsafeRead<int>(dot+A::H);
    if(w<1 || w>32 || h<1 || h>32)return originalRadarMarker(self,item);
    const float itemY=UnsafeRead<float>(marker+12);
    if(!std::isfinite(itemY))return originalRadarMarker(self,item);
    const float dx=x+w*0.5f-s_rfc.cx,dy=y+h*0.5f-s_rfc.cy;
    const bool heightOk=std::fabs(s_rfc.avatarY-itemY)<=s_rfc.heightLimit;
    const bool nativeInside=dx*dx+dy*dy<=2116.f;
    // Stage F fast-path: skip RadarMarkerGeometry::Classify() when already inside native circle.
    if(nativeInside && heightOk) {
        return originalRadarMarker(self,item);
    }
    const auto bounds=UI::RadarMarkerGeometry::Classify(dx,dy,137,117,w*.5f+1,h*.5f+1);
    if(!bounds.valid)return originalRadarMarker(self,item);
    if(bounds.inside && heightOk) {
        if(!s_rfc.addFn || !s_rfc.removeFn)return originalRadarMarker(self,item);
        using ChildFn=int(__thiscall*)(void*,void*);
        reinterpret_cast<ChildFn>(s_rfc.addFn)(reinterpret_cast<void*>(s_rfc.board),reinterpret_cast<void*>(dot));
        return reinterpret_cast<ChildFn>(s_rfc.removeFn)(reinterpret_cast<void*>(s_rfc.dirParent),reinterpret_cast<void*>(arrow));
    }
    const int result=originalRadarMarker(self,item);
    if(UnsafeRead<int>(marker+292) && (dx!=0 || dy!=0)) {
        // Each native direction sprite is a 93x93 transparent square with an
        // 11x7 arrow centred 43 pixels above its centre before rotation.
        if(UnsafeRead<int>(arrow+A::W)==93 && UnsafeRead<int>(arrow+A::H)==93) {
            const auto edge=UI::RadarMarkerGeometry::Classify(dx,dy,137,117,6,6);
            const float length=std::hypot(dx,dy);
            if(edge.valid && length>0) {
                const int nx=static_cast<int>(std::lround(s_rfc.cx+edge.edgeX-dx/length*43.f-46.5f));
                const int ny=static_cast<int>(std::lround(s_rfc.cy+edge.edgeY-dy/length*43.f-46.5f));
                if(UnsafeRead<int>(arrow+A::X)!=nx || UnsafeRead<int>(arrow+A::Y)!=ny) {
                    if(!g_radarMoveArrowFn) {
                        const uintptr_t arrowVt=UnsafeRead<uintptr_t>(arrow);
                        const uintptr_t fn=Read<uintptr_t>(arrowVt+4);
                        if(fn && Readable(fn,1)) g_radarMoveArrowFn=fn;
                    }
                    if(g_radarMoveArrowFn) {
                        reinterpret_cast<void(__thiscall*)(void*,int,int)>(g_radarMoveArrowFn)(reinterpret_cast<void*>(arrow),nx,ny);
                    } else {
                        MoveRadarObject(arrow,nx,ny);
                    }
                }
            }
        }
    }
    return result;
}
bool InstallRadarMarkerHook() {
    const uintptr_t fn=base+RadarMarkerRva;const unsigned char expected[]={0x55,0x8b,0xec,0x81,0xec,0x98,0,0,0};
    if(!Readable(fn,sizeof(expected)) || memcmp(reinterpret_cast<const void*>(fn),expected,sizeof(expected)))return false;
    if(MH_CreateHook(reinterpret_cast<void*>(fn),&HookRadarMarker,reinterpret_cast<void**>(&originalRadarMarker))!=MH_OK)return false;
    if(MH_EnableHook(reinterpret_cast<void*>(fn))!=MH_OK){MH_RemoveHook(reinterpret_cast<void*>(fn));originalRadarMarker=nullptr;return false;}
    radarMarkerInstalled=true;return true;
}
void RemoveRadarMarkerHook() {
    if(!radarMarkerInstalled)return;void* fn=reinterpret_cast<void*>(base+RadarMarkerRva);
    MH_DisableHook(fn);MH_RemoveHook(fn);radarMarkerInstalled=false;originalRadarMarker=nullptr;
}
void RestoreNativeRadarMarkers(uintptr_t window) {
    InvalidateRadarMarkerMemo();
    if(!originalRadarMarker || !window || !Readable(window,740) || Read<uintptr_t>(window)!=base+A::RadarVtableRva)return;
    const uintptr_t board=window+324;const int bx=Read<int>(board+A::X),by=Read<int>(board+A::Y),bw=Read<int>(board+A::W),bh=Read<int>(board+A::H);
    if(bw<50 || bw>180 || bh<50 || bh>180)return;
    WalkList(window+704,[&](unsigned,uintptr_t marker){
        if(!Readable(marker,304))return;
        originalRadarMarker(reinterpret_cast<void*>(window),reinterpret_cast<void*>(marker));
        const uintptr_t arrow=marker+184;const int w=Read<int>(arrow+A::W),h=Read<int>(arrow+A::H);
        if(w==93 && h==93)MoveRadarObject(arrow,bx+(bw-w)/2,by+(bh-h)/2);
    });
}
void RestoreRadarLayout(uintptr_t window) {
    if(!radarLayout.captured || radarLayout.owner!=window)return;
    if(Read<uintptr_t>(window)==base+A::RadarVtableRva) {
        const int x=Read<int>(window+A::X),y=Read<int>(window+A::Y);
        for(int i=0;i<13;++i)if(radarLayout.valid[i] && RadarLayoutIdentity(window+RadarLayoutOffsets[i],i))
            MoveRadarObject(window+RadarLayoutOffsets[i],x+radarLayout.dx[i],y+radarLayout.dy[i]);
        if(radarLayout.valid[12] && radarLayout.mailW>0 && radarLayout.mailH>0 && RadarLayoutIdentity(window+2712,12)) {
            const uintptr_t fn=Read<uintptr_t>(Read<uintptr_t>(window+2712)+12);
            if(fn && Readable(fn,1))reinterpret_cast<void(__thiscall*)(void*,int,int)>(fn)(reinterpret_cast<void*>(window+2712),radarLayout.mailW,radarLayout.mailH);
        }
    }
    RestoreNativeRadarMarkers(window);
    radarLayout=RadarLayoutState{};
}
void PositionRadarControls(uintptr_t window,int x,int y) {
    if(radarLayout.owner!=window)radarLayout=RadarLayoutState{};
    if(!radarLayout.captured) {
        radarLayout.owner=window;
        for(int i=0;i<13;++i) {
            const uintptr_t object=window+RadarLayoutOffsets[i];
            if(!RadarLayoutIdentity(object,i) || !Readable(object,60))continue;
            const int dx=Read<int>(object+A::X)-x,dy=Read<int>(object+A::Y)-y;
            if(dx < -32 || dx > 180 || dy < -32 || dy > 190)continue;
            radarLayout.valid[i]=true;radarLayout.dx[i]=dx;radarLayout.dy[i]=dy;
            if(i==12){radarLayout.mailW=Read<int>(object+A::W);radarLayout.mailH=Read<int>(object+A::H);if(radarLayout.mailW<8 || radarLayout.mailW>48 || radarLayout.mailH<8 || radarLayout.mailH>48)radarLayout.valid[i]=false;}
        }
        radarLayout.captured=true;
    }
    for(int i=0;i<13;++i)if(radarLayout.valid[i] && RadarLayoutIdentity(window+RadarLayoutOffsets[i],i)) {
        const uintptr_t object=window+RadarLayoutOffsets[i];
        const int titleWidth = i == 10 ? Read<int>(object+A::W) : 0;
        const int titleX = eventHubReady.load() && titleWidth > 0 && titleWidth <= 107
            ? 20 + (107 - titleWidth) / 2 : (127 - titleWidth) / 2;
        const int nx=x+(i==10?titleX:RadarLayoutX[i]),ny=y+RadarLayoutY[i];
        if(Read<int>(object+A::X)!=nx || Read<int>(object+A::Y)!=ny)MoveRadarObject(object,nx,ny);
        if(i==12 && (Read<int>(object+A::W)!=16 || Read<int>(object+A::H)!=16)) {
            const uintptr_t fn=Read<uintptr_t>(Read<uintptr_t>(object)+12);
            if(fn && Readable(fn,1))reinterpret_cast<void(__thiscall*)(void*,int,int)>(fn)(reinterpret_cast<void*>(object),16,16);
        }
    }
}
bool ReadRadar(uintptr_t window,Ui::ChromeParams& p) {
    if(!Readable(window,2896))return false;
    bool expanded=false,collapsed=false;
    WalkList(window+A::KidsList,[&](unsigned,uintptr_t child){if(child==window+1480)expanded=true;if(child==window+1608)collapsed=true;});
    if(expanded==collapsed)return false;
    auto& r=p.radar;r.collapsed=collapsed;
    if(collapsed) {
        const uintptr_t button=window+1608;
        if(UnsafeRead<uintptr_t>(button)!=base+A::ObjectVtableRva || !UnsafeRead<int>(button+A::Visible) || !UnsafeReadArtRect(button,r.button) ||
           r.button.w<12 || r.button.w>64 || r.button.h<12 || r.button.h>64)return false;
        AddHidden(button+A::ColorAlphaByte,true);
    } else {
        const uintptr_t board=window+324,compass=window+452;
        if(UnsafeRead<uintptr_t>(board)!=base+A::ContainerVtableRva || !UnsafeReadArtRect(board,r.board) ||
           r.board.w<50 || r.board.w>180 || r.board.h<50 || r.board.h>180 ||
           r.board.x<p.x || r.board.y<p.y || r.board.x+r.board.w>p.x+p.w+2 || r.board.y+r.board.h>p.y+p.h+2 ||
           UnsafeRead<uintptr_t>(compass)!=base+A::ObjectExVtableRva || UnsafeRead<uint8_t>(compass+48)!=4 ||
           UnsafeRead<uint16_t>(compass+A::TextureA)!=3 || UnsafeRead<uint16_t>(compass+A::TextureB)!=1)return false;
        const float angle=UnsafeRead<float>(window+572);if(!std::isfinite(angle) || std::abs(angle)>100000)return false;
        r.angle=angle;r.heading=UnsafeRead<float>(window+688);if(!std::isfinite(r.heading))return false;
        PositionRadarControls(window,static_cast<int>(p.x),static_cast<int>(p.y));
        // Keep the native board, cone and marker hitboxes at their original
        // center and scale. Expand only the visible field around that center.
        Ui::ChromeParams::Well nativeBoard;if(!UnsafeReadArtRect(board,nativeBoard))return false;
        const float cx=nativeBoard.x+nativeBoard.w*.5f,cy=nativeBoard.y+nativeBoard.h*.5f;
        r.board={cx-68.5f,cy-58.5f,137,117};
        ReadRadarTerrain(window,p);
        for(const uintptr_t off:{812u,920u,1040u,1172u})AddHidden(window+off+A::ColorAlphaByte,true);
        AddHidden(window+584+A::ColorAlphaByte,true);
        const uintptr_t offsets[4]={1320,1808,2388,2548};
        for(int i=0;i<4;++i) {
            const uintptr_t control=window+offsets[i];Ui::ChromeParams::Well rect;
            if(UnsafeRead<uintptr_t>(control)!=base+A::ButtonVtableRva || !UnsafeRead<int>(control+A::Visible) || !UnsafeReadArtRect(control,rect) ||
               rect.w<10 || rect.w>32 || rect.h<10 || rect.h>32 || rect.x<p.x || rect.y<p.y || rect.x+rect.w>p.x+p.w+2 || rect.y+rect.h>p.y+p.h+2)continue;
            auto& out=r.controls[r.buttonCount];out.rect=rect;const auto flags=UnsafeRead<uint16_t>(control+36);out.hover=(flags&1)!=0;out.pressed=(flags&2)!=0;
            r.kinds[r.buttonCount++]=i;
        }
        const uintptr_t mail=window+2712;bool mailAttached=false;
        WalkList(window+1480+A::KidsList,[&](unsigned,uintptr_t child){if(child==mail)mailAttached=true;});
        Ui::ChromeParams::Well mailRect;
        if(mailAttached && radarLayout.valid[12] && RadarLayoutIdentity(mail,12) && UnsafeRead<int>(mail+A::Visible) && UnsafeReadArtRect(mail,mailRect) &&
           mailRect.w==16 && mailRect.h==16 && mailRect.x>=p.x && mailRect.y>=p.y && mailRect.x+mailRect.w<=p.x+p.w && mailRect.y+mailRect.h<=p.y+p.h) {
            auto& out=r.controls[r.buttonCount];out.rect=mailRect;const auto flags=UnsafeRead<uint16_t>(mail+36);out.hover=(flags&1)!=0;out.pressed=(flags&2)!=0;
            r.kinds[r.buttonCount++]=4;r.mailUnread=UnsafeRead<int>(mail+116)==0;
            AddHidden(mail+A::ColorAlphaByte,true);
        }
        AddHidden(window+A::ColorAlphaByte,true);
        AddHidden(compass+A::ColorAlphaByte,true);
    }
    r.shown=true;return true;
}
void RestoreEventHubPosition() {
    namespace Event = Addresses::Windows::CGUIEventNoticeWindows;
    const uintptr_t manager = Read<uintptr_t>(base + 0x7EA3E8);
    if (eventHubOwner && manager && eventHubOwner == manager + 20 &&
        Read<uintptr_t>(eventHubOwner) == base + Event::EventVtableRva) {
        using NativePosition = int(__thiscall*)(void*);
        reinterpret_cast<NativePosition>(base + 0x2BFF80)(reinterpret_cast<void*>(eventHubOwner));
    }
    eventHubOwner = 0;
    eventHubReady.store(false);
    eventHubPanelReady.store(false);
    eventHubRadarDrawn.store(false);
}
void ServiceEventHub(int state) {
    namespace Event = Addresses::Windows::CGUIEventNoticeWindows;
    if (state != InGameState) {
        RestoreEventHubPosition();
        eventHubOpen.store(false);
        eventHubReady.store(false);
        eventHubMouseCaptured.store(false);
        return;
    }
    if (!requested.load() || native.load() || fault.load() || NativeOverride(Event::EventVtableRva) || NativeOverride(A::RadarVtableRva)) {
        RestoreEventHubPosition();
        return;
    }
    const uintptr_t manager = Read<uintptr_t>(base + 0x7EA3E8);
    const uintptr_t event = manager ? manager + 20 : 0;
    const uintptr_t radar = Read<uintptr_t>(base + 0x23BBA94);
    Target* target = Find(event);
    if (!Readable(event, Event::EventQueueSize + sizeof(int)) ||
        Read<uintptr_t>(event) != base + Event::EventVtableRva || !target ||
        !Readable(radar, 44) || Read<uintptr_t>(radar) != base + A::RadarVtableRva ||
        !Read<int>(radar + A::Visible)) {
        RestoreEventHubPosition();
        return;
    }
    const int count = Read<int>(event + Event::EventQueueSize);
    const int rx = Read<int>(radar + A::X), ry = Read<int>(radar + A::Y);
    if (count < 0 || count > 1000 || rx < 24 || ry < 0 || rx > 8192 || ry > 8192) {
        RestoreEventHubPosition();
        return;
    }
    if (eventHubOwner != event && count > 0 && Read<int>(event + A::Visible)) {
        RestoreEventHubPosition();
        eventHubOwner = event;
    }
    bool expanded = false, collapsed = false;
    WalkList(radar + A::KidsList, [&](unsigned, uintptr_t child) {
        if (child == radar + 1480) expanded = true;
        if (child == radar + 1608) collapsed = true;
    });
    if (expanded == collapsed) {
        RestoreEventHubPosition();
        return;
    }
    // The expanded header has a dedicated left inset. On the minimized
    // radar, keep the bell alongside the map button rather than over it.
    const int bx = expanded ? rx + 2 : rx - EventHubButtonSize - 2;
    const int by = ry + 2;
    const int oldCount = eventHubCount.exchange(count);
    if (oldCount > 0 && count == 0) {
        eventHubOpen.store(false);
        eventHubPanelReady.store(false);
    }
    eventHubX.store(bx); eventHubY.store(by);
    eventHubReady.store(true);
    if (count > 0 && Read<int>(event + A::Visible)) {
        const int x = eventHubOpen.load() ? bx - 48 : -2048;
        const int y = eventHubOpen.load() ? by + EventHubButtonSize + 4 : -2048;
        if (Read<int>(event + A::X) != x || Read<int>(event + A::Y) != y)
            MoveRadarObject(event, x, y);
    }
}
void ServiceEventHubGuarded(int state) {
    __try { ServiceEventHub(state); }
    __except(EXCEPTION_EXECUTE_HANDLER) {
        __try { RestoreEventHubPosition(); }
        __except(EXCEPTION_EXECUTE_HANDLER) { eventHubOwner = 0; eventHubReady.store(false); }
    }
}
void DrawEventHub(ImDrawList* d) {
    if (!d || !eventHubReady.load() || !ImGui::GetCurrentContext()) return;
    const int x = eventHubX.load(), y = eventHubY.load(), count = eventHubCount.load();
    float mx = 0, my = 0;
    const bool hover = CursorInGame(mx, my) && mx >= x && mx < x + EventHubButtonSize && my >= y && my < y + EventHubButtonSize;
    const ImU32 edge = hover || eventHubOpen.load() ? IM_COL32(225,191,123,255) : IM_COL32(90,115,144,230);
    const ImU32 icon = count ? IM_COL32(240,215,160,255) : IM_COL32(160,179,202,220);
    d->AddRectFilled({float(x),float(y)}, {float(x+EventHubButtonSize),float(y+EventHubButtonSize)}, IM_COL32(7,12,21,240), 2);
    d->AddRect({x+0.5f,y+0.5f}, {x+15.5f,y+15.5f}, edge, 2);
    const ImVec2 bell[] = {{x+4.0f,y+10.5f},{x+5.0f,y+9.0f},{x+5.0f,y+6.5f},
        {x+6.5f,y+4.5f},{x+9.5f,y+4.5f},{x+11.0f,y+6.5f},{x+11.0f,y+9.0f},{x+12.0f,y+10.5f}};
    d->AddPolyline(bell, 8, icon, 0, 1.2f);
    d->AddLine({x+4.0f,y+10.5f},{x+12.0f,y+10.5f},icon);
    d->AddCircleFilled({x+8.0f,y+12.5f},0.9f,icon,8);
    if (count > 0) d->AddCircleFilled({x+13.0f,y+3.0f},2.0f,IM_COL32(240,188,80,255),10);
    if (hover) {
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        Ui::DrawShortcutTooltip(d, "Notifications", mx, my, screen.x, screen.y);
    }
    if (eventHubOpen.load() && count == 0) {
        ImFont* font = ImGui::GetFont();
        const float right = float(x - 3), left = (std::max)(2.0f, right - 260.0f);
        const float top = float(y + EventHubButtonSize + 4), bottom = top + 70.0f;
        d->AddRectFilled({left,top}, {right,bottom}, IM_COL32(7,12,21,240), 3);
        d->AddRectFilled({left+1,top+1}, {right-1,top+24}, IM_COL32(16,26,43,210), 2);
        d->AddRect({left+0.5f,top+0.5f}, {right-0.5f,bottom-0.5f}, edge, 3);
        d->AddLine({left+6,top+1},{right-6,top+1},IM_COL32(216,176,101,200));
        d->AddLine({left+8,top+25},{right-8,top+25},IM_COL32(90,115,144,130));
        d->AddText(font,11.0f,{left+10,top+7},IM_COL32(238,245,253,255),"NOTIFICATIONS");
        d->AddText(font,11.0f,{left+10,top+40},IM_COL32(160,179,202,220),"No notifications");
    }
}
bool ReadOreNumber(uintptr_t text,bool fraction,unsigned& value) {
    if(Read<uintptr_t>(text)!=base+A::ImageTextVtableRva || !Readable(text,114))return false;
    const unsigned count=Read<uint16_t>(text+112);const uintptr_t glyphs=Read<uintptr_t>(text+108);
    if(count<2 || count>8 || !Readable(glyphs,count))return false;
    unsigned number=0,i=0;
    for(;i<count;++i){const unsigned c=Read<uint8_t>(glyphs+i);if(c>9)break;number=number*10+c;if(number>255)return false;}
    if(!i || i>=count)return false;
    if(fraction){if(Read<uint8_t>(glyphs+i)!=12 || count!=i+3 || Read<uint8_t>(glyphs+i+1)!=1 || Read<uint8_t>(glyphs+i+2)!=0)return false;}
    else if(Read<uint8_t>(glyphs+i)!=10 || count!=i+1)return false;
    value=number;return true;
}
bool ReadOre(uintptr_t window,uintptr_t kind,Ui::ChromeParams& p) {
    const bool rvr=kind==A::OreRvrVtableRva;
    const uintptr_t percent=window+(rvr?548:436),monster=window+(rvr?988:876);
    unsigned a=0,b=0;
    if(p.w<120 || p.w>400 || p.h<50 || p.h>160 || !ReadOreNumber(percent,false,a) || !ReadOreNumber(monster,true,b))return false;
    // Every child is hidden only during the original draw, restored in the
    // existing finally block. If decoding fails, the entire native view stays.
    WalkList(window+A::KidsList,[&](unsigned,uintptr_t child){if(child && Read<int>(child+A::Visible))AddHidden(child+A::Visible,false);});
    AddHidden(window+A::ColorAlphaByte,true);
    p.ore.shown=true;p.ore.percent=a;p.ore.monsters=b;return true;
}
void ReadJournalPager(uintptr_t pager, const Ui::ChromeParams& p, Ui::ChromeParams::Journal& j) {
    if (!Readable(pager, 692) || Read<uintptr_t>(pager) != base + A::JournalPagerVtableRva || !Read<int>(pager + A::Visible)) return;
    const unsigned count = Read<uint16_t>(pager + 676), current = Read<uint16_t>(pager + 128), total = Read<uint16_t>(pager + 130), start = Read<uint16_t>(pager + 684);
    const uintptr_t buttons = Read<uintptr_t>(pager + 680);
    if (count < 2 || count > 12 || !Readable(buttons, static_cast<size_t>(count) * 300)) return;
    for (unsigned i = 0; i < count; ++i) {
        const uintptr_t button = buttons + 300 * i;
        Ui::ChromeParams::Well r;
        if (Read<uintptr_t>(button) != base + A::MacroTabVtableRva || !Read<int>(button + A::Visible) || !ReadArtRect(button, r) ||
            r.w < 5 || r.w > 60 || r.h < 7 || r.h > 24 || r.x < p.x || r.x + r.w > p.x + p.w || r.y < p.y || r.y + r.h > p.y + p.h) continue;
        const unsigned number = i == 0 ? 1 : (i + 1 == Read<uint16_t>(pager + 686) ? total : i + start);
        auto& out = j.pages[j.pageCount++];
        out.rect = r; out.selected = total && number == current + 1; out.hover = (Read<uint16_t>(button + 36) & 1) != 0;
    }
}
void ReadJournalRows(uintptr_t page, const Ui::ChromeParams::Well& viewport, Ui::ChromeParams::Journal& j) {
    const unsigned count = Read<uint8_t>(page + 136);
    const uintptr_t rows = Read<uintptr_t>(page + 140);
    if (count > 24 || (count && !Readable(rows, static_cast<size_t>(count) * 756))) return;
    // Only attached rows are visible in the current page/detail state. Their
    // root is a decorative sprite container; text, checkbox and observers are children.
    WalkList(page + A::KidsList, [&](unsigned, uintptr_t child) {
        if (j.rowCount >= 24 || child < rows || (child - rows) % 756 || (child - rows) / 756 >= count ||
            Read<uintptr_t>(child) != base + A::ContainerVtableRva || Read<uint8_t>(child + 48) != 35 || Read<uint16_t>(child + A::TextureA) != 1 ||
            Read<int>(child + 128) == -1 || !Read<int>(child + A::Visible)) return;
        Ui::ChromeParams::Well rect;
        if (!ReadArtRect(child, rect) || !Intersects(rect, viewport) || rect.w < 80 || rect.h < 12 || rect.h > 40) return;
        auto& row = j.rows[j.rowCount++];
        row.rect = rect; row.hover = (Read<uint16_t>(child + 36) & 1) != 0;
        AddHidden(child + A::ColorAlphaByte, true);
    });
}
void ReadJournal(uintptr_t window,Ui::ChromeParams& p) {
    if(!Readable(window,2588))return;
    const unsigned selected=Read<uint8_t>(window+920);
    if(selected>=5)return;
    auto& j=p.journal;j.shown=true;
    for(unsigned i=0;i<5;++i) {
        const uintptr_t tab=window+924+88*i;Ui::ChromeParams::Well rect;
        if(Read<uintptr_t>(tab)!=base+A::ObjectVtableRva || Read<uint8_t>(tab+48)!=35 || Read<uint16_t>(tab+A::TextureA)!=1 ||
           !Read<int>(tab+A::Visible) || !ReadArtRect(tab,rect) || rect.x<p.x || rect.x+rect.w>p.x+p.w || rect.y<p.y+28 || rect.y+rect.h>p.y+84) continue;
        auto& t=j.tabs[j.tabCount++];t.rect=rect;t.selected=i==selected;t.hover=(Read<uint16_t>(tab+36)&1)!=0;
    }
    const uintptr_t highlight=window+1364;
    if(j.tabCount==5 && Read<uintptr_t>(highlight)==base+A::SpriteVtableRva)AddHidden(highlight+A::Visible,false);
    if(Read<uintptr_t>(window+1660)==base+A::ContainerVtableRva && ReadArtRect(window+1660,j.footer) &&
       j.footer.x>=p.x && j.footer.x+j.footer.w<=p.x+p.w && j.footer.y>=p.y+p.h-45 && j.footer.y+j.footer.h<=p.y+p.h)j.hasFooter=true;
    const uintptr_t active=window+2388;const unsigned frame=Read<uint16_t>(active+A::TextureB);
    if(j.hasFooter && Read<uintptr_t>(active)==base+A::ObjectVtableRva && Read<uint8_t>(active+48)==35 && Read<uint16_t>(active+A::TextureA)==1 &&
       (frame==3 || frame==4) && Read<int>(active+A::Visible) && ReadArtRect(active,j.active) &&
       j.active.w>=7 && j.active.w<=24 && j.active.h>=7 && j.active.h<=24 &&
       j.active.x>=j.footer.x && j.active.y>=j.footer.y && j.active.x+j.active.w<=j.footer.x+j.footer.w && j.active.y+j.active.h<=j.footer.y+j.footer.h) {
        j.hasActive=true;j.activeChecked=frame==4;j.activeHover=(Read<uint16_t>(active+36)&1)!=0;
        AddHidden(active+A::ColorAlphaByte,true);
    }
    const uintptr_t page=Read<uintptr_t>(window+1640+selected*4);
    const auto vt=Read<uintptr_t>(page);
    if((vt!=base+0x6B9764 && vt!=base+0x6B998C) || !Read<int>(page+A::Visible) || !Readable(page,148))return;
    Ui::ChromeParams::Well viewport;if(!ReadArtRect(page,viewport))return;
    // Native PageListBoard: current/total at +128/+130; a bounded array of
    // ButtonEx controls at +680, laid out and labelled by sub_6695C0.
    ReadJournalPager(page + (selected == 4 ? 13832 : 13140), p, j);
    // Prog. and Aim containers include variable-length content, not fixed
    // headers. Leave their native background and layout entirely untouched.
    ReadJournalRows(page, viewport, j);
}
void ReadInventorySlots(uintptr_t window,Ui::ChromeParams& p,uintptr_t kind) {
    const auto add=[&](uintptr_t item) {
        Ui::ChromeParams::Well r;
        if(p.inventorySlotCount>=20 || Read<uintptr_t>(item)!=base+A::ItemVtableRva || !ReadArtRect(item,r) ||
           r.w<20 || r.h<20 || r.w>72 || r.h>72 || r.x<p.x || r.y<p.y || r.x+r.w>p.x+p.w || r.y+r.h>p.y+p.h) return;
        for(int i=0;i<p.inventorySlotCount;++i)if(p.inventorySlots[i].x==r.x && p.inventorySlots[i].y==r.y)return;
        p.inventorySlots[p.inventorySlotCount++]=r;
    };
    if(kind==A::BagVtableRva) {
        for(unsigned i=0;i<A::BagCount;++i)add(window+A::BagItems+A::ItemStride*i);
    } else if(kind==A::EquipmentVtableRva) {
        for(unsigned i=0;i<A::EquipmentCount;++i) {
            const uintptr_t item=window+A::EquipmentItems+A::ItemStride*i;
            // Keep the native placeholder sprites for all 15 slots, exactly as
            // MountSystem keeps the separately allocated sixteenth placeholder.
            add(item);
        }
        // MountSystem attaches the sixteenth heap item to the same child list.
        // Read its actual rectangle without treating it as an inline array item.
        WalkList(window+A::KidsList,[&](unsigned,uintptr_t child){if(Read<uintptr_t>(child)==base+A::ItemVtableRva)add(child);});
    } else if(kind==A::InventoryVtableRva) {
        // The two native currency labels are CGUIText children. Anchor the
        // backing to their live positions and leave the native amounts/text
        // and the separate money button untouched.
        const uintptr_t disena=window+1148,gold=window+1260;
        Ui::ChromeParams::Well first,second;
        if(Read<uintptr_t>(disena)==base+0x6AEEC4 && Read<uintptr_t>(gold)==base+0x6AEEC4 &&
           Read<int>(disena+A::Visible) && Read<int>(gold+A::Visible) &&
           ReadArtRect(disena,first) && ReadArtRect(gold,second) &&
           first.y>=p.y+270 && second.y>=first.y && second.y+second.h<p.y+p.h &&
           first.x>=p.x+40 && second.x>=p.x+40 &&
           first.x+first.w<=p.x+p.w && second.x+second.w<=p.x+p.w) {
            const float top=first.y-2,bottom=second.y+second.h+2;
            if(bottom-top>=16 && bottom-top<=55 && bottom<=p.y+p.h-32) {
                p.inventoryCurrency.shown=true;
                p.inventoryCurrency.panel={p.x+40,top,p.w-52,bottom-top};
            }
        }
        for(unsigned i=0;i<5;++i) {
            const uintptr_t tab=window+1392+A::SpriteStride*i;Ui::ChromeParams::Well r;
            if(p.inventorySlotCount<20 && Read<uintptr_t>(tab)==base+A::ObjectVtableRva && ReadArtRect(tab,r) && r.w>=20 && r.h>=20 && r.x>=p.x && r.y>=p.y && r.x+r.w<=p.x+p.w && r.y+r.h<=p.y+p.h) {
                const uintptr_t bag=Read<uintptr_t>(window+1372+4*i);
                const int index=p.inventorySlotCount++;
                p.inventorySlots[index]=r;
                // sub_64AE00: open means that bag board exists and is visible.
                p.inventoryActive[index]=Read<uintptr_t>(bag)==base+A::BagVtableRva && Read<int>(bag+A::Visible)!=0;
            }
        }
    }
}
void ReadBuddy(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, 14864)) return;
    const auto inWindow = [&](const Ui::ChromeParams::Well& r) {
        return r.w > 0 && r.h > 0 && r.x >= p.x && r.y >= p.y && r.x + r.w <= p.x + p.w && r.y + r.h <= p.y + p.h;
    };
    const auto readButton = [&](uintptr_t obj, Ui::ChromeParams::ButtonArt& out) {
        if (Read<uintptr_t>(obj) != base + A::ButtonExVtableRva || !Read<int>(obj + A::Visible) ||
            !ReadArtRect(obj, out.rect) || !inWindow(out.rect)) {
            return false;
        }
        const auto flags = Read<uint16_t>(obj + A::ButtonState);
        out.hover = (flags & 1) != 0;
        out.pressed = (flags & 2) != 0;
        out.disabled = (flags & 4) != 0;
        return true;
    };

    const unsigned tab = Read<uint8_t>(window + A::BuddySelectedTab);
    if (tab >= 3) return;

    Ui::ChromeParams::Buddy b{};
    b.blockTab = (tab == 2);
    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t tabObj = window + A::BuddyTabs + i * A::BuddyTabStride;
        Ui::ChromeParams::ButtonArt btn{};
        if (!readButton(tabObj, btn)) return;
        auto& t = b.tabs[b.tabCount++];
        t.rect = btn.rect;
        t.selected = (i == tab);
        t.hover = (!t.selected && btn.hover);
    }

    const uintptr_t activeContainer = window + (b.blockTab ? A::BuddyBlockContainer : A::BuddyListContainer);
    if (Read<uintptr_t>(activeContainer) != base + A::ContainerVtableRva || !Read<int>(activeContainer + A::Visible)) return;

    for (unsigned i = 0; i < 3; ++i) {
        AddHidden(window + A::BuddyTabs + i * A::BuddyTabStride + A::ColorAlphaByte, true);
    }
    b.shown = true;

    bool hasSortArrow = false;
    float arrowCx = 0.0f, arrowCy = 0.0f;
    const uintptr_t sortArrow = window + A::BuddySortArrow;
    Ui::ChromeParams::Well arrowRect{};
    if (Read<uintptr_t>(sortArrow) == base + A::ObjectVtableRva && Read<int>(sortArrow + A::Visible) &&
        ReadArtRect(sortArrow, arrowRect) && inWindow(arrowRect)) {
        hasSortArrow = true;
        arrowCx = arrowRect.x + arrowRect.w * 0.5f;
        arrowCy = arrowRect.y + arrowRect.h * 0.5f;
    }

    const unsigned headerCount = b.blockTab ? 3u : 2u;
    const uintptr_t headerBase = b.blockTab ? A::BuddyBlockHeaders : A::BuddyListHeaders;
    const uintptr_t headerStride = b.blockTab ? A::BuddyBlockHeaderStride : A::BuddyListHeaderStride;
    for (unsigned i = 0; i < headerCount; ++i) {
        const uintptr_t hdr = window + headerBase + i * headerStride;
        Ui::ChromeParams::Well rect{};
        if (Read<uintptr_t>(hdr) != base + A::BackgroundVtableRva || !Read<int>(hdr + A::Visible) ||
            !ReadArtRect(hdr, rect) || !inWindow(rect)) {
            continue;
        }
        const int idx = b.headerCount++;
        auto& h = b.headers[idx];
        h.rect = rect;
        h.hover = (Read<uint16_t>(hdr + A::ButtonState) & 1) != 0;
        if (hasSortArrow && arrowCx >= rect.x && arrowCx <= rect.x + rect.w &&
            arrowCy >= rect.y && arrowCy <= rect.y + rect.h) {
            b.sortColumn = static_cast<int>(i);
        }
        AddHidden(hdr + A::ColorAlphaByte, true);
        AddHidden(hdr + A::OutlineBorderAlphaByte, true);
    }

    const unsigned selectedRow = Read<uint8_t>(window + A::BuddySelectedRow);
    for (unsigned j = 0; j < 10; ++j) {
        const uintptr_t outer = window + A::BuddyRowsOuter + j * A::BuddyRowBoxStride;
        const uintptr_t inner = window + A::BuddyRowsInner + j * A::BuddyRowBoxStride;
        Ui::ChromeParams::Well rect{};
        if (Read<uintptr_t>(outer) != base + A::ObjectVtableRva || Read<uintptr_t>(inner) != base + A::ObjectVtableRva ||
            !Read<int>(outer + A::Visible) || !ReadArtRect(outer, rect) || !inWindow(rect)) {
            continue;
        }
        auto& row = b.rows[b.rowCount++];
        row.rect = rect;
        row.selected = (j == selectedRow);
        row.hover = ((Read<uint16_t>(outer + A::ButtonState) & 1) != 0) ||
                    ((Read<uint16_t>(inner + A::ButtonState) & 1) != 0);
        AddHidden(outer + A::Visible, false);
        if (Read<int>(inner + A::Visible)) AddHidden(inner + A::Visible, false);

        if (!b.blockTab) {
            const uintptr_t content = window + A::BuddyListRows + j * A::BuddyListRowStride;
            if (Read<uintptr_t>(content) == base + A::TextVtableRva) {
                row.occupied = Read<int>(content + A::W) > 0;
            }
            const uintptr_t online = content + A::BuddyListOnline;
            if (Read<uintptr_t>(online) == base + A::SpriteVtableRva && Read<int>(online + A::Visible) &&
                Read<uint8_t>(online + 48) != 0xFF && ReadArtRect(online, row.onlineIcon) && inWindow(row.onlineIcon)) {
                row.online = true;
            }
        } else {
            const uintptr_t content = window + A::BuddyBlockRows + j * A::BuddyBlockRowStride;
            if (Read<uintptr_t>(content) == base + A::TextVtableRva) {
                row.occupied = Read<int>(content + A::W) > 0;
            }
            const auto readCheck = [&](uintptr_t cb, Ui::ChromeParams::Well& checkRect, bool& checked, bool& hover) {
                if (Read<uintptr_t>(cb) != base + A::ObjectVtableRva || !Read<int>(cb + A::Visible) ||
                    !ReadArtRect(cb, checkRect) || !inWindow(checkRect)) {
                    return;
                }
                checked = (Read<uint8_t>(cb + 48) == 1 && Read<uint16_t>(cb + A::TextureA) == 9 &&
                           Read<uint16_t>(cb + A::TextureB) == 3);
                hover = (Read<uint16_t>(cb + A::ButtonState) & 1) != 0;
                AddHidden(cb + A::Visible, false);
            };
            readCheck(content + A::BuddyBlockWhisper, row.whisperCheck, row.whisperBlocked, row.whisperHover);
            readCheck(content + A::BuddyBlockChat, row.chatCheck, row.chatBlocked, row.chatHover);
        }
    }

    const uintptr_t pager = window + A::BuddyPager;
    if (Read<uintptr_t>(pager) == base + A::PageBoardVtableRva && Read<int>(pager + A::Visible)) {
        const uintptr_t pageBg = pager + A::PageBoardTextBg;
        if (Read<uintptr_t>(pageBg) == base + A::ObjectVtableRva && Read<int>(pageBg + A::Visible) &&
            ReadArtRect(pageBg, b.pageBg) && inWindow(b.pageBg)) {
            b.hasPageBg = true;
            AddHidden(pageBg + A::Visible, false);
        }
        const auto readPagerButton = [&](uintptr_t btnObj, bool isLeft, Ui::ChromeParams::BuddyButton& out, bool& has) {
            if (!readButton(btnObj, out.button)) return;
            has = true;
            out.chevronLeft = isLeft;
            const uintptr_t label = btnObj + A::ButtonTextOffset;
            Ui::ChromeParams::Well textRect{};
            if (Read<uintptr_t>(label) == base + A::TextVtableRva && Read<int>(label + A::Visible) &&
                ReadArtRect(label, textRect) && inWindow(textRect)) {
                out.hasChevron = true;
                out.chevronLeftLimit = textRect.x - 2.0f;
                out.chevronRightLimit = textRect.x + textRect.w + 2.0f;
            }
            AddHidden(btnObj + A::ColorAlphaByte, true);
        };
        readPagerButton(pager + A::PageBoardBack, true, b.back, b.hasBack);
        readPagerButton(pager + A::PageBoardNext, false, b.next, b.hasNext);
    }

    const unsigned buttonCount = b.blockTab ? 2u : 3u;
    const uintptr_t buttonBase = b.blockTab ? A::BuddyBlockButtons : A::BuddyListButtons;
    const uintptr_t buttonStride = b.blockTab ? A::BuddyBlockButtonStride : A::BuddyListButtonStride;
    for (unsigned k = 0; k < buttonCount; ++k) {
        const uintptr_t btnObj = window + buttonBase + k * buttonStride;
        if (readButton(btnObj, b.buttons[b.buttonCount])) {
            ++b.buttonCount;
            AddHidden(btnObj + A::ColorAlphaByte, true);
        }
    }

    p.buddy = b;
}

void ReadOption(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::OptionMiscChecks + A::OptionMiscCheckCount * A::OptionCheckStride)) return;
    const auto inWindow = [&](const Ui::ChromeParams::Well& r) {
        return r.w > 0 && r.h > 0 && r.x >= p.x && r.y >= p.y && r.x + r.w <= p.x + p.w + 2.0f && r.y + r.h <= p.y + p.h + 2.0f;
    };
    const auto isAttached = [&](uintptr_t target) {
        bool found = false;
        WalkList(window + A::KidsList, [&](unsigned, uintptr_t child) {
            if (child == target) found = true;
        });
        return found;
    };
    const auto readButton = [&](uintptr_t obj, uintptr_t expectedVt, Ui::ChromeParams::ButtonArt& out) {
        if (Read<uintptr_t>(obj) != base + expectedVt || !Read<int>(obj + A::Visible) ||
            !ReadArtRect(obj, out.rect) || out.rect.w < 4.0f || out.rect.h < 4.0f || !inWindow(out.rect)) {
            return false;
        }
        const auto flags = Read<uint16_t>(obj + A::ButtonState);
        out.hover = (flags & 1) != 0;
        out.pressed = (flags & 2) != 0;
        out.disabled = (flags & 4) != 0;
        return true;
    };

    Ui::ChromeParams::Option opt{};
    float headTop[4] = {};
    int headFound = 0;
    const uintptr_t headings[4] = {A::OptionSoundHeading, A::OptionGfxHeading, A::OptionAutoHeading, A::OptionMiscHeading};
    for (const uintptr_t off : headings) {
        const uintptr_t hObj = window + off;
        Ui::ChromeParams::Well r{};
        if (isAttached(hObj) && Read<uintptr_t>(hObj) == base + A::TextVtableRva &&
            Read<int>(hObj + A::Visible) && ReadArtRect(hObj, r) && inWindow(r)) {
            headTop[headFound++] = r.y;
        }
    }
    if (headFound == 4 && headTop[0] < headTop[1] && headTop[1] < headTop[2] && headTop[2] < headTop[3]) {
        const float cardX = p.x + 7.0f, cardW = p.w - 14.0f;
        for (int i = 0; i < 4; ++i) {
            const float top = (std::max)(p.y + 30.0f, headTop[i] - 4.0f);
            const float bottom = i < 3 ? headTop[i + 1] - 6.0f : p.y + p.h - 9.0f;
            if (cardW > 20.0f && bottom > top + 20.0f) {
                opt.sections[opt.sectionCount++] = {cardX, top, cardW, bottom - top};
            }
        }
    }

    for (const uintptr_t off : A::OptionButtons) {
        const uintptr_t btn = window + off;
        if (isAttached(btn) && opt.buttonCount < 3 && readButton(btn, A::ButtonExVtableRva, opt.buttons[opt.buttonCount])) {
            ++opt.buttonCount;
            AddHidden(btn + A::ColorAlphaByte, true);
        }
    }

    const auto readSliders = [&](uintptr_t arrayOff, unsigned count) {
        for (unsigned i = 0; i < count && opt.sliderCount < 9; ++i) {
            const uintptr_t sl = window + arrayOff + i * A::OptionSliderStride;
            Ui::ChromeParams::OptionSlider out{};
            if (!isAttached(sl) || Read<uintptr_t>(sl) != base + A::ScrollVtableRva ||
                !Read<int>(sl + A::Visible) || !ReadArtRect(sl, out.rect) || !inWindow(out.rect)) {
                continue;
            }
            if (!readButton(sl + A::ScrollUp, A::ButtonVtableRva, out.minus) ||
                !readButton(sl + A::ScrollDown, A::ButtonVtableRva, out.plus)) {
                continue;
            }
            AddHidden(sl + A::ColorAlphaByte, true);
            AddHidden(sl + A::ScrollUp + A::ColorAlphaByte, true);
            AddHidden(sl + A::ScrollDown + A::ColorAlphaByte, true);
            const uintptr_t thumb = sl + A::ScrollThumb;
            if (Read<uintptr_t>(thumb) == base + A::ScrollThumbVtableRva && Read<int>(thumb + A::Visible) &&
                ReadArtRect(thumb, out.thumb) && inWindow(out.thumb)) {
                const auto tFlags = Read<uint16_t>(thumb + A::ButtonState);
                out.thumbHover = (tFlags & 1) != 0;
                out.thumbPressed = (tFlags & 2) != 0;
                AddHidden(thumb + A::ColorAlphaByte, true);
                for (unsigned j = 0; j < 3; ++j) {
                    const uintptr_t child = thumb + 128 + 88 * j;
                    if (Read<uintptr_t>(child) == base + A::ObjectVtableRva) {
                        AddHidden(child + A::ColorAlphaByte, true);
                    }
                }
            }
            opt.sliders[opt.sliderCount++] = out;
        }
    };
    readSliders(A::OptionSoundSliders, A::OptionSoundSliderCount);
    readSliders(A::OptionGfxSliders, A::OptionGfxSliderCount);

    const auto readRadios = [&](uintptr_t arrayOff, unsigned count, uintptr_t selectedOff, bool cameraDigits) {
        const unsigned selectedByte = Read<uint8_t>(window + selectedOff);
        for (unsigned i = 0; i < count && opt.radioCount < 11; ++i) {
            const uintptr_t obj = window + arrayOff + i * A::OptionRadioStride;
            Ui::ChromeParams::OptionRadio out{};
            if (!isAttached(obj) || Read<uintptr_t>(obj) != base + A::ObjectVtableRva ||
                !Read<int>(obj + A::Visible) || !ReadArtRect(obj, out.rect) || !inWindow(out.rect)) {
                continue;
            }
            const auto frame = Read<uint16_t>(obj + A::TextureB);
            out.selected = cameraDigits ? (frame == 9 + i || selectedByte == i) : (frame == 19 || selectedByte == i);
            out.hover = (Read<uint16_t>(obj + A::ButtonState) & 1) != 0;
            if (cameraDigits) {
                out.label[0] = static_cast<char>('1' + i);
                out.label[1] = 0;
            }
            AddHidden(obj + A::ColorAlphaByte, true);
            opt.radios[opt.radioCount++] = out;
        }
    };
    readRadios(A::OptionEaxRadios, 2, A::OptionEaxSelected, false);
    readRadios(A::OptionSpecialRadios, 2, A::OptionSpecialSelected, false);
    readRadios(A::OptionAutoModeRadios, 2, A::OptionAutoModeSelected, false);
    readRadios(A::OptionCameraRadios, A::OptionCameraCount, A::OptionCameraSelected, true);

    const auto readChecks = [&](uintptr_t arrayOff, unsigned count) {
        for (unsigned i = 0; i < count && opt.checkCount < 12; ++i) {
            const uintptr_t obj = window + arrayOff + i * A::OptionCheckStride;
            Ui::ChromeParams::OptionCheck out{};
            if (!isAttached(obj) || Read<uintptr_t>(obj) != base + A::ObjectVtableRva ||
                !Read<int>(obj + A::Visible) || !ReadArtRect(obj, out.rect) || !inWindow(out.rect)) {
                continue;
            }
            out.checked = Read<uint16_t>(obj + A::TextureB) == 0;
            out.hover = (Read<uint16_t>(obj + A::ButtonState) & 1) != 0;
            AddHidden(obj + A::ColorAlphaByte, true);
            opt.checks[opt.checkCount++] = out;
        }
    };
    readChecks(A::OptionAutoChecks, A::OptionAutoCheckCount);
    readChecks(A::OptionMiscChecks, A::OptionMiscCheckCount);

    const uintptr_t vrLbl = window + A::OptionViewRangeText;
    const int vrRight = (isAttached(vrLbl) && Read<uintptr_t>(vrLbl) == base + A::TextVtableRva && Read<int>(vrLbl + A::Visible))
        ? (std::min)(static_cast<int>(p.x + p.w) - 14, Read<int>(vrLbl + A::X) + Read<int>(vrLbl + A::W))
        : static_cast<int>(p.x + p.w) - 16;
    const uintptr_t gfxLabels[3] = {A::OptionViewRangeText, 6600, A::OptionEnvText};
    for (const uintptr_t off : gfxLabels) {
        const uintptr_t lbl = window + off;
        if (!isAttached(lbl) || Read<uintptr_t>(lbl) != base + A::TextVtableRva || !Read<int>(lbl + A::Visible)) continue;
        const int lx = Read<int>(lbl + A::X);
        const int lw = (std::max)(Read<int>(lbl + A::W), off == A::OptionEnvText ? 134 : 0);
        if (lw > 0 && lw < 300 && lx + lw > vrRight) {
            AddIntOverride(lbl + A::X, (std::max)(static_cast<int>(p.x) + 14, vrRight - lw));
        }
    }

    const uintptr_t vrSlider = window + A::OptionGfxSliders + 3 * A::OptionSliderStride;
    Ui::ChromeParams::Well vrRect{};
    if (isAttached(vrSlider) && Read<uintptr_t>(vrSlider) == base + A::ScrollVtableRva &&
        Read<int>(vrSlider + A::Visible) && ReadArtRect(vrSlider, vrRect) && inWindow(vrRect) &&
        vrRect.y >= p.y + 38.0f) {
        const float vrLabelX = isAttached(window + A::OptionViewRangeText)
            ? static_cast<float>(Read<int>(window + A::OptionViewRangeText + A::X))
            : vrRect.x + vrRect.w;
        const float availW = (std::min)(vrRect.w, vrLabelX - vrRect.x - 8.0f);
        if (availW >= 42.0f) {
            opt.hasDotsCheck = true;
            opt.dotsChecked = EffectiveViewRangeDots();
            opt.dotsCheck = {vrRect.x, vrRect.y - 14.0f, 11.0f, 11.0f};
            opt.dotsHit = {vrRect.x - 2.0f, vrRect.y - 16.0f, (std::min)(availW, 82.0f), 15.0f};
        }
    }

    opt.shown = opt.sectionCount > 0 || opt.sliderCount > 0 || opt.buttonCount > 0;
    p.option = opt;
}

bool RectInChrome(const Ui::ChromeParams& p, const Ui::ChromeParams::Well& r) {
    return r.w > 0 && r.h > 0 && r.x >= p.x && r.y >= p.y && r.x + r.w <= p.x + p.w + 2.0f && r.y + r.h <= p.y + p.h + 2.0f;
}

bool IsChildInList(uintptr_t window, uintptr_t target) {
    bool found = false;
    WalkList(window + A::KidsList, [&](unsigned, uintptr_t child) {
        if (child == target) found = true;
    });
    return found;
}

bool ReadChromeButton(uintptr_t obj, uintptr_t expectedVt, const Ui::ChromeParams& p, Ui::ChromeParams::ButtonArt& out) {
    if (Read<uintptr_t>(obj) != base + expectedVt || !Read<int>(obj + A::Visible) ||
        !ReadArtRect(obj, out.rect) || out.rect.w < 4.0f || out.rect.h < 4.0f || !RectInChrome(p, out.rect)) {
        return false;
    }
    const auto flags = Read<uint16_t>(obj + A::ButtonState);
    out.hover = (flags & 1) != 0;
    out.pressed = (flags & 2) != 0;
    out.disabled = (flags & 4) != 0;
    return true;
}

bool ReadChromeInput(uintptr_t input, const Ui::ChromeParams& p, Ui::ChromeParams::ChatField& out) {
    if (!Readable(input, 448) || Read<uintptr_t>(input) != base + A::InputVtableRva ||
        !Read<int>(input + A::Visible) || !ReadArtRect(input, out.rect) || !RectInChrome(p, out.rect)) {
        return false;
    }
    using Focus = BOOL(__thiscall*)(void*);
    out.focused = reinterpret_cast<Focus>(base + 0x1EA1D0)(reinterpret_cast<void*>(input)) != FALSE;
    const auto flags = Read<uint16_t>(input + A::ButtonState);
    out.hover = (flags & 1) != 0;
    out.disabled = (flags & 4) != 0;
    return true;
}

bool ReadDialog(uintptr_t window, uintptr_t kind, Ui::ChromeParams& p) {
    const size_t need = kind == A::DialogMessageVtableRva ? 2376u : (kind == A::DialogNumInputVtableRva ? 1972u : 1368u);
    if (!Readable(window, need)) return false;

    Ui::ChromeParams::Dialog dlg{};
    if (kind == A::DialogInputVtableRva || kind == A::DialogMessageVtableRva) {
        const uintptr_t bg = window + A::DialogBackground;
        if (Read<uintptr_t>(bg) != base + A::BackgroundVtableRva) return false;
        if (Read<int>(bg + A::Visible)) {
            AddHidden(bg + A::ColorAlphaByte, true);
            AddHidden(bg + A::OutlineBorderAlphaByte, true);
        }
    }

    for (const uintptr_t off : {A::DialogOkButton, A::DialogCancelButton}) {
        const uintptr_t btn = window + off;
        if (IsChildInList(window, btn) && dlg.buttonCount < 2 &&
            ReadChromeButton(btn, A::ButtonExVtableRva, p, dlg.buttons[dlg.buttonCount])) {
            ++dlg.buttonCount;
            AddHidden(btn + A::ColorAlphaByte, true);
        }
    }

    if (kind == A::DialogInputVtableRva) {
        const unsigned count = Read<uint8_t>(window + A::DialogInputCount);
        const uintptr_t arr = Read<uintptr_t>(window + A::DialogInputArray);
        if (count > 0 && count <= 8 && arr && Readable(arr, count * A::DialogInputStride)) {
            for (unsigned i = 0; i < count; ++i) {
                const uintptr_t input = arr + i * A::DialogInputStride;
                if (ReadChromeInput(input, p, dlg.inputs[dlg.inputCount])) {
                    ++dlg.inputCount;
                    AddHidden(input + A::ColorAlphaByte, true);
                    AddHidden(input + 440, false);
                }
            }
        }
    } else if (kind == A::DialogMessageVtableRva) {
        const uintptr_t scroll = window + A::DialogMessageScroll;
        if (IsChildInList(window, scroll) && Read<uintptr_t>(scroll) == base + A::ScrollVtableRva &&
            Read<int>(scroll + A::Visible) && ReadArtRect(scroll, dlg.scroll) && RectInChrome(p, dlg.scroll)) {
            Ui::ChromeParams::ButtonArt btns[2]{};
            if (ReadChromeButton(scroll + A::ScrollUp, A::ButtonVtableRva, p, btns[0]) &&
                ReadChromeButton(scroll + A::ScrollDown, A::ButtonVtableRva, p, btns[1])) {
                dlg.hasScroll = true;
                dlg.scrollButtons[0] = btns[0];
                dlg.scrollButtons[1] = btns[1];
                AddHidden(scroll + A::ColorAlphaByte, true);
                AddHidden(scroll + A::ScrollUp + A::ColorAlphaByte, true);
                AddHidden(scroll + A::ScrollDown + A::ColorAlphaByte, true);
                const uintptr_t thumb = scroll + A::ScrollThumb;
                if (Read<uintptr_t>(thumb) == base + A::ScrollThumbVtableRva && Read<int>(thumb + A::Visible) &&
                    ReadArtRect(thumb, dlg.thumb.rect) && RectInChrome(p, dlg.thumb.rect)) {
                    bool ok = true;
                    for (unsigned i = 0; i < 3; ++i) {
                        if (Read<uintptr_t>(thumb + 128 + 88 * i) != base + A::ObjectVtableRva) { ok = false; break; }
                    }
                    if (ok) {
                        dlg.hasThumb = true;
                        const auto flags = Read<uint16_t>(thumb + A::ButtonState);
                        dlg.thumb.hover = (flags & 1) != 0;
                        dlg.thumb.pressed = (flags & 2) != 0;
                        dlg.thumb.disabled = (flags & 4) != 0;
                        AddHidden(thumb + A::ColorAlphaByte, true);
                        for (unsigned i = 0; i < 3; ++i) AddHidden(thumb + 128 + 88 * i + A::ColorAlphaByte, true);
                    }
                }
            }
        }
    } else if (kind == A::DialogNumInputVtableRva) {
        const uintptr_t input = window + A::DialogBackground;
        if (ReadChromeInput(input, p, dlg.inputs[dlg.inputCount])) {
            ++dlg.inputCount;
            AddHidden(input + A::ColorAlphaByte, true);
            AddHidden(input + 440, false);
        }
        const uintptr_t backing = window + A::DialogNumBacking;
        if (Read<uintptr_t>(backing) == base + A::ObjectVtableRva && Read<int>(backing + A::Visible)) {
            AddHidden(backing + A::Visible, false);
        }
        for (const uintptr_t off : {A::DialogNumUp, A::DialogNumDown}) {
            const uintptr_t spin = window + off;
            if (IsChildInList(window, spin) && dlg.spinCount < 2 &&
                ReadChromeButton(spin, A::ButtonVtableRva, p, dlg.spinButtons[dlg.spinCount])) {
                ++dlg.spinCount;
                AddHidden(spin + A::ColorAlphaByte, true);
            }
        }
    }

    AddHidden(window + A::ColorAlphaByte, true);
    dlg.shown = true;
    p.dialog = dlg;
    return true;
}

void ReadMailboxItemSlot(uintptr_t window, uintptr_t itemOff, const uintptr_t (&backing)[4],
                         const Ui::ChromeParams& p, Ui::ChromeParams::Mailbox& mb) {
    const uintptr_t item = window + itemOff;
    Ui::ChromeParams::Well itemRect{};
    if (IsChildInList(window, item) && ReadArtRect(item, itemRect) && RectInChrome(p, itemRect)) {
        mb.hasItemSlot = true;
        mb.itemSlot = {itemRect.x - 1.0f, itemRect.y - 1.0f, itemRect.w + 2.0f, itemRect.h + 2.0f};
    }
    for (const uintptr_t off : backing) {
        const uintptr_t spr = window + off;
        if (Read<uintptr_t>(spr) == base + A::ObjectVtableRva && Read<int>(spr + A::Visible)) {
            AddHidden(spr + A::ColorAlphaByte, true);
        }
    }
}

void ReadMailbox(uintptr_t window, uintptr_t kind, Ui::ChromeParams& p) {
    Ui::ChromeParams::Mailbox mb{};
    if (kind == A::MailboxVtableRva) {
        if (!Readable(window, A::MailListPager + 700)) return;
        mb.isList = true;
        for (uintptr_t i = 0; i < A::MailListHeaderCount && mb.headerCount < 4; ++i) {
            const uintptr_t btn = window + A::MailListHeaders + i * A::MailListHeaderStride;
            if (IsChildInList(window, btn) && ReadChromeButton(btn, A::ButtonExVtableRva, p, mb.headers[mb.headerCount])) {
                ++mb.headerCount;
                AddHidden(btn + A::ColorAlphaByte, true);
            }
        }
        const uintptr_t checkAll = window + A::MailListCheckAll;
        if (IsChildInList(window, checkAll) && Read<int>(checkAll + A::Visible) &&
            ReadArtRect(checkAll, mb.checkAllRect) && RectInChrome(p, mb.checkAllRect)) {
            mb.hasCheckAll = true;
            mb.checkAllChecked = Read<int>(window + 2048) != 0;
            mb.checkAllHover = (Read<uint16_t>(checkAll + A::ButtonState) & 1) != 0;
            AddHidden(checkAll + A::ColorAlphaByte, true);
        }
        for (uintptr_t i = 0; i < 3 && mb.buttonCount < 4; ++i) {
            const uintptr_t btn = window + A::MailListButtons + i * A::MailListButtonStride;
            if (IsChildInList(window, btn) && ReadChromeButton(btn, A::ButtonExVtableRva, p, mb.buttons[mb.buttonCount])) {
                ++mb.buttonCount;
                AddHidden(btn + A::ColorAlphaByte, true);
            }
        }
        float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
        for (uintptr_t i = 0; i < A::MailListRowCount && mb.rowCount < 10; ++i) {
            const uintptr_t row = window + A::MailListRows + i * A::MailListRowStride;
            if (Read<uintptr_t>(row) != base + A::MailboxItemContVtableRva) continue;
            auto& mr = mb.rows[mb.rowCount];
            if (!ReadArtRect(row, mr.rect) || !RectInChrome(p, mr.rect)) continue;
            mr.visible = Read<int>(row + A::Visible) != 0;
            minX = (std::min)(minX, mr.rect.x);
            minY = (std::min)(minY, mr.rect.y);
            maxX = (std::max)(maxX, mr.rect.x + mr.rect.w);
            maxY = (std::max)(maxY, mr.rect.y + mr.rect.h);
            if (mr.visible) {
                mr.selected = Read<int>(row + A::MailRowSelectFlag) != 0;
                mr.hover = (Read<uint16_t>(row + A::ButtonState) & 1) != 0;
                AddHidden(row + A::ColorAlphaByte, true);
                const uintptr_t selSpr = row + A::MailRowSelectSprite;
                if (Read<int>(selSpr + A::Visible)) AddHidden(selSpr + A::ColorAlphaByte, true);
                const uintptr_t chk = row + A::MailRowCheck;
                if (Read<int>(chk + A::Visible) && ReadArtRect(chk, mr.check) && RectInChrome(p, mr.check)) {
                    mr.checked = Read<int>(row + 648) != 0;
                    mr.checkHover = (Read<uint16_t>(chk + A::ButtonState) & 1) != 0;
                    AddHidden(chk + A::ColorAlphaByte, true);
                }
            }
            ++mb.rowCount;
        }
        if (mb.rowCount > 0 && maxX > minX && maxY > minY) {
            mb.listBoard = {minX - 2.0f, minY - 2.0f, maxX - minX + 4.0f, maxY - minY + 4.0f};
        }
        const uintptr_t pager = window + A::MailListPager;
        if (IsChildInList(window, pager) && Read<uintptr_t>(pager) == base + A::PageListBoardVtableRva &&
            Read<int>(pager + A::Visible)) {
            AddHidden(pager + A::ColorAlphaByte, true);
            if (ReadChromeButton(pager + A::PageListPrev, A::ButtonVtableRva, p, mb.pagePrev)) {
                AddHidden(pager + A::PageListPrev + A::ColorAlphaByte, true);
            }
            if (ReadChromeButton(pager + A::PageListNext, A::ButtonVtableRva, p, mb.pageNext)) {
                AddHidden(pager + A::PageListNext + A::ColorAlphaByte, true);
            }
            const unsigned count = Read<uint16_t>(pager + A::PageListCount);
            const uintptr_t arr = Read<uintptr_t>(pager + A::PageListArray);
            if (count > 0 && count <= 16 && arr && Readable(arr, count * A::MailListButtonStride)) {
                for (unsigned i = 0; i < count && mb.pageNumCount < 8; ++i) {
                    const uintptr_t btn = arr + i * A::MailListButtonStride;
                    auto& pg = mb.pageNums[mb.pageNumCount];
                    if (ReadChromeButton(btn, A::ButtonExVtableRva, p, pg.btn)) {
                        pg.active = pg.btn.disabled;
                        pg.btn.disabled = false;
                        ++mb.pageNumCount;
                        AddHidden(btn + A::ColorAlphaByte, true);
                    }
                }
            }
        }
    } else if (kind == A::MailboxReadVtableRva) {
        if (!Readable(window, 4420)) return;
        for (uintptr_t i = 0; i < A::MailReadButtonCount && mb.buttonCount < 4; ++i) {
            const uintptr_t btn = window + A::MailReadButtons + i * A::MailReadButtonStride;
            if (IsChildInList(window, btn) && ReadChromeButton(btn, A::ButtonExVtableRva, p, mb.buttons[mb.buttonCount])) {
                ++mb.buttonCount;
                AddHidden(btn + A::ColorAlphaByte, true);
            }
        }
        const auto addReadField = [&](uintptr_t off, bool multiline, bool dalantAlign) {
            if (mb.fieldCount >= 4) return;
            const uintptr_t obj = window + off;
            Ui::ChromeParams::Well r{};
            if (!IsChildInList(window, obj) || !Read<int>(obj + A::Visible) || !ReadArtRect(obj, r) || !RectInChrome(p, r)) return;
            auto& f = mb.fields[mb.fieldCount++];
            f.multiline = multiline;
            if (multiline) {
                f.rect = r;
            } else if (dalantAlign) {
                const float left = (std::min)(r.x - 4.0f, p.x + 107.0f);
                const float right = r.x + r.w + 4.0f;
                f.rect = {left, r.y - 4.0f, (std::max)(right - left, r.w + 8.0f), (std::max)(r.h + 8.0f, 19.0f)};
            } else {
                f.rect = {r.x - 4.0f, r.y - 4.0f, r.w + 8.0f, (std::max)(r.h + 8.0f, 19.0f)};
            }
        };
        addReadField(A::MailReadSender, false, false);
        addReadField(A::MailReadTitle, false, false);
        addReadField(A::MailReadBody, true, false);
        addReadField(A::MailReadDalant, false, true);
        ReadMailboxItemSlot(window, A::MailReadItem, A::MailReadItemBacking, p, mb);
    } else if (kind == A::MailboxWriteVtableRva) {
        if (!Readable(window, 5460)) return;
        for (uintptr_t i = 0; i < A::MailWriteButtonCount && mb.buttonCount < 4; ++i) {
            const uintptr_t btn = window + A::MailWriteButtons + i * A::MailWriteButtonStride;
            if (IsChildInList(window, btn) && ReadChromeButton(btn, A::ButtonExVtableRva, p, mb.buttons[mb.buttonCount])) {
                ++mb.buttonCount;
                AddHidden(btn + A::ColorAlphaByte, true);
            }
        }
        for (uintptr_t i = 0; i < A::MailWriteInputCount && mb.fieldCount < 4; ++i) {
            const uintptr_t input = window + A::MailWriteInputs + i * A::MailWriteInputStride;
            Ui::ChromeParams::ChatField cf{};
            if (IsChildInList(window, input) && ReadChromeInput(input, p, cf)) {
                mb.fields[mb.fieldCount++] = {cf.rect, cf.focused, cf.rect.h >= 40.0f};
                AddHidden(input + A::ColorAlphaByte, true);
                AddHidden(input + 440, false);
            }
        }
        ReadMailboxItemSlot(window, A::MailWriteItem, A::MailWriteItemBacking, p, mb);
    }
    mb.shown = mb.headerCount > 0 || mb.rowCount > 0 || mb.buttonCount > 0 || mb.fieldCount > 0 || mb.hasItemSlot;
    p.mailbox = mb;
}

bool ReadChromeScrollbar(uintptr_t scroll, float minY, const Ui::ChromeParams& p,
                         Ui::ChromeParams::Well& outRect, Ui::ChromeParams::ButtonArt (&outButtons)[2],
                         bool& outHasThumb, Ui::ChromeParams::ButtonArt& outThumb) {
    if (Read<uintptr_t>(scroll) != base + A::ScrollVtableRva || !Read<int>(scroll + A::Visible) ||
        !ReadArtRect(scroll, outRect) || outRect.w > 32 || outRect.x < p.x || outRect.x + outRect.w > p.x + p.w ||
        outRect.y < minY || outRect.y + outRect.h > p.y + p.h) {
        return false;
    }
    Ui::ChromeParams::ButtonArt buttons[2];
    for (unsigned i = 0; i < 2; ++i) {
        const uintptr_t button = scroll + (i ? A::ScrollDown : A::ScrollUp);
        if (Read<uintptr_t>(button) != base + A::ButtonVtableRva || !ReadArtRect(button, buttons[i].rect)) return false;
        const auto flags = Read<uint16_t>(button + 36);
        buttons[i].hover = (flags & 1) != 0;
        buttons[i].pressed = (flags & 2) != 0;
        buttons[i].disabled = (flags & 4) != 0;
    }
    memcpy(outButtons, buttons, sizeof(buttons));
    AddHidden(scroll + A::ColorAlphaByte, true);
    AddHidden(scroll + A::ScrollUp + A::ColorAlphaByte, true);
    AddHidden(scroll + A::ScrollDown + A::ColorAlphaByte, true);
    const uintptr_t thumb = scroll + A::ScrollThumb;
    if (Read<uintptr_t>(thumb) == base + A::ScrollThumbVtableRva && Read<int>(thumb + A::Visible) &&
        ReadArtRect(thumb, outThumb.rect)) {
        bool known = true;
        for (unsigned i = 0; i < 3; ++i) if (Read<uintptr_t>(thumb + 128 + 88 * i) != base + A::ObjectVtableRva) known = false;
        if (known) {
            outHasThumb = true;
            const auto flags = Read<uint16_t>(thumb + 36);
            outThumb.hover = (flags & 1) != 0;
            outThumb.pressed = (flags & 2) != 0;
            outThumb.disabled = (flags & 4) != 0;
            AddHidden(thumb + A::ColorAlphaByte, true);
            for (unsigned i = 0; i < 3; ++i) AddHidden(thumb + 128 + 88 * i + A::ColorAlphaByte, true);
        }
    }
    return true;
}

void ReadSkillForce(uintptr_t window,Ui::ChromeParams& p) {
    auto& sf=p.skillForce;
    const unsigned count=Read<uint8_t>(window+A::SfTabCount),selected=Read<uint8_t>(window+A::SfSelected);
    const uintptr_t tabs=Read<uintptr_t>(window+A::SfTabs),boards=Read<uintptr_t>(window+A::SfBoards);
    if(!count || count>8 || selected>=count || !Readable(tabs,88*count) || !Readable(boards,A::SfBoardStride*count)) return;
    const uintptr_t board=boards+A::SfBoardStride*selected,viewport=board+A::SfViewport;
    // board+140 is the scrolling content, whose origin moves above the window.
    // Clip against the fixed board rectangle instead, excluding its scrollbar.
    if(Read<uintptr_t>(board)!=base+A::SfBoardVtableRva || !Read<int>(board+A::Visible) || !ReadArtRect(board,sf.viewport)) return;
    const uintptr_t scrollArea=board+A::SfScroll;
    Ui::ChromeParams::Well scrollRect;
    if(Read<uintptr_t>(scrollArea)==base+A::ScrollVtableRva && ReadArtRect(scrollArea,scrollRect) &&
       scrollRect.x>sf.viewport.x && scrollRect.x<sf.viewport.x+sf.viewport.w) sf.viewport.w=scrollRect.x-sf.viewport.x;
    if(sf.viewport.x<p.x+1 || sf.viewport.y<p.y+60 || sf.viewport.x+sf.viewport.w>p.x+p.w-1 || sf.viewport.y+sf.viewport.h>p.y+p.h-1) return;
    sf.force=Read<uintptr_t>(window)==base+A::ForceVtableRva;sf.shown=true;
    for(unsigned i=0;i<count;++i) {
        const uintptr_t tab=tabs+88*i;Ui::ChromeParams::Well r;
        if(Read<uintptr_t>(tab)!=base+A::ObjectVtableRva || !Read<int>(tab+A::Visible) || !ReadArtRect(tab,r) ||
           r.w<16 || r.h<16 || r.x<p.x || r.x+r.w>p.x+p.w || r.y<p.y+28 || r.y+r.h>sf.viewport.y) continue;
        auto& out=sf.tabs[sf.tabCount++];out.rect=r;out.selected=i==selected;out.hover=(Read<uint16_t>(tab+36)&1)!=0;
    }
    if(Read<uintptr_t>(window+A::SfHighlight)==base+A::SpriteVtableRva) AddHidden(window+A::SfHighlight+A::Visible,false);
    const uintptr_t footer=window+A::SfFooter;
    if(Read<uintptr_t>(footer)==base+A::ObjectVtableRva && Read<int>(footer+A::Visible) && ReadArtRect(footer,sf.footer) &&
       sf.footer.x>=p.x && sf.footer.x+sf.footer.w<=p.x+p.w && sf.footer.y>=sf.viewport.y+sf.viewport.h && sf.footer.y+sf.footer.h<=p.y+p.h) {
        sf.hasFooter=true;AddHidden(footer+A::ColorAlphaByte,true);
    }
    AddHidden(board+A::ColorAlphaByte,true);AddHidden(viewport+A::ColorAlphaByte,true);
    const unsigned groups=Read<uint8_t>(board+A::SfGroupCount);const uintptr_t storage=Read<uintptr_t>(board+A::SfGroups);
    if(groups>8 || !Readable(storage,A::SfGroupStride*groups)) return;
    for(unsigned i=0;i<groups;++i) {
        const uintptr_t group=storage+A::SfGroupStride*i,header=group+A::SfHeader,body=group+A::SfBody;
        Ui::ChromeParams::Well headerRect;
        if(!Read<int>(group+A::Visible) || Read<uintptr_t>(header)!=base+A::ObjectVtableRva ||
           Read<uint8_t>(header+48)!=1 || Read<uint16_t>(header+A::TextureA)!=5 || !ReadArtRect(header,headerRect)) continue;
        bool expanded=false;WalkList(group+A::KidsList,[&](unsigned,uintptr_t child){if(child==body)expanded=true;});
        if(Intersects(headerRect,sf.viewport) && sf.sectionCount<8) {
            auto& out=sf.sections[sf.sectionCount++];out.rect=headerRect;out.expanded=expanded;out.hover=(Read<uint16_t>(header+36)&1)!=0;
            AddHidden(header+A::ColorAlphaByte,true);
        }
        if(!expanded || !Read<int>(body+A::Visible)) continue;
        WalkList(body+A::KidsList,[&](unsigned,uintptr_t row) {
            Ui::ChromeParams::SfRow out;
            if(sf.rowCount>=48 || !Readable(row,2048) || Read<uintptr_t>(row)!=base+A::SfRowVtableRva ||
               !Read<int>(row+A::Visible) || !ReadArtRect(row,out.rect) || !Intersects(out.rect,sf.viewport) ||
               out.rect.w>sf.viewport.w || out.rect.h<32 || out.rect.h>80) return;
            const uintptr_t icon=row+A::SfIcon,backing=row+A::SfIconBacking;
            if(Read<uintptr_t>(icon)!=base+A::ItemVtableRva || Read<uintptr_t>(backing)!=base+A::ObjectVtableRva || !ReadArtRect(backing,out.icon)) return;
            const auto insideRow=[&](const Ui::ChromeParams::Well& r) {
                return r.x>=out.rect.x && r.y>=out.rect.y && r.x+r.w<=out.rect.x+out.rect.w && r.y+r.h<=out.rect.y+out.rect.h;
            };
            if(!insideRow(out.icon)) return;
            out.hover=(Read<uint16_t>(icon+36)&1)!=0;
            bool trackAttached=false,fillAttached=false,textAttached=false;
            WalkList(row+A::KidsList,[&](unsigned,uintptr_t child) {
                if(child==row+A::SfExpTrack)trackAttached=true;
                if(child==row+A::SfExpFill)fillAttached=true;
                if(child==row+A::SfExpText)textAttached=true;
            });
            const uintptr_t track=row+A::SfExpTrack,fill=row+A::SfExpFill,text=row+A::SfExpText;
            if(trackAttached && fillAttached && textAttached && Read<int>(track+A::Visible) && Read<int>(text+A::Visible) &&
               Read<uintptr_t>(track)==base+A::ObjectVtableRva && Read<uintptr_t>(fill)==base+A::ObjectExVtableRva &&
               Read<uintptr_t>(text)==base+A::ImageTextVtableRva && ReadArtRect(track,out.track) && ReadArtRect(text,out.expText) &&
               out.track.w>=5 && out.track.h>=5 && insideRow(out.track) && insideRow(out.expText)) {
                const auto length=Read<uint16_t>(text+112);const auto glyphs=Read<uintptr_t>(text+108);
                if(length<=7 && Readable(glyphs,length) && A::DecodeSkillForceExp(reinterpret_cast<const uint8_t*>(glyphs),length,out.percent,out.progress)) {
                    out.hasExp=true;
                    AddHidden(track+A::Visible,false);AddHidden(fill+A::Visible,false);AddHidden(text+A::Visible,false);
                }
            }
            sf.rows[sf.rowCount++]=out;
            AddHidden(row+A::ColorAlphaByte,true);AddHidden(backing+A::ColorAlphaByte,true);
            if(Read<uintptr_t>(row+A::SfSeparator)==base+A::ObjectVtableRva) AddHidden(row+A::SfSeparator+A::Visible,false);
        });
    }
    sf.hasScroll = ReadChromeScrollbar(board + A::SfScroll, p.y + 60, p, sf.scroll, sf.scrollButtons, sf.hasThumb, sf.thumb);
}

void ReadRecallRatioImgText(uintptr_t txt, char (&out)[24], float& prog) {
    if (Read<uintptr_t>(txt) != base + A::ImageTextVtableRva) return;
    const auto len = Read<uint16_t>(txt + 112);
    const auto glyphs = Read<uintptr_t>(txt + 108);
    float parsed = prog;
    if (len > 0 && len <= 24 && Readable(glyphs, len) &&
        A::DecodeRecallRatioText(reinterpret_cast<const uint8_t*>(glyphs), len, out, parsed)) {
        prog = parsed;
    }
    if (Read<int>(txt + A::Visible)) AddHidden(txt + A::Visible, false);
}

void ReadRecallExpImgText(uintptr_t txt, char (&out)[8], float& prog) {
    if (Read<uintptr_t>(txt) != base + A::ImageTextVtableRva) return;
    const auto len = Read<uint16_t>(txt + 112);
    const auto glyphs = Read<uintptr_t>(txt + 108);
    float parsed = prog;
    if (len <= 7 && Readable(glyphs, len) &&
        A::DecodeSkillForceExp(reinterpret_cast<const uint8_t*>(glyphs), len, out, parsed)) {
        prog = parsed;
    }
    if (Read<int>(txt + A::Visible)) AddHidden(txt + A::Visible, false);
}

void ReadSummoner(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, 1980)) return;
    auto& s = p.summoner;
    const uintptr_t outline = window + A::RecallOutline;
    if (IsChildInList(window, outline) && Read<int>(outline + A::Visible)) {
        AddHidden(outline + A::ColorAlphaByte, true);
        AddHidden(outline + A::OutlineBorderAlphaByte, true);
    }
    const uintptr_t dock = window + A::RecallDockButton;
    if (!p.hasOrnament && IsChildInList(window, dock) && ReadChromeButton(dock, A::ButtonVtableRva, p, s.dock)) {
        s.hasDock = true;
        AddHidden(dock + A::ColorAlphaByte, true);
    }
    const uintptr_t viewport = window + A::RecallViewport;
    const uintptr_t board = window + A::RecallBoard;
    const uintptr_t scroll = window + A::RecallScroll;
    if (!Read<int>(viewport + A::Visible) || !ReadArtRect(viewport, s.viewport)) return;
    Ui::ChromeParams::Well scrollRect{};
    if (Read<uintptr_t>(scroll) == base + A::ScrollVtableRva && ReadArtRect(scroll, scrollRect) &&
        scrollRect.x > s.viewport.x && scrollRect.x < s.viewport.x + s.viewport.w) {
        s.viewport.w = scrollRect.x - s.viewport.x;
    }
    if (s.viewport.x < p.x + 1 || s.viewport.y < p.y + 28 ||
        s.viewport.x + s.viewport.w > p.x + p.w - 1 || s.viewport.y + s.viewport.h > p.y + p.h - 1) return;

    const uintptr_t footer = window + A::RecallFooter;
    if (IsChildInList(window, footer) &&
        (Read<uintptr_t>(footer) == base + A::ObjectVtableRva || Read<uintptr_t>(footer) == base + A::ButtonVtableRva) &&
        Read<int>(footer + A::Visible) && ReadArtRect(footer, s.footer) &&
        s.footer.x >= p.x && s.footer.x + s.footer.w <= p.x + p.w &&
        s.footer.y >= s.viewport.y + s.viewport.h && s.footer.y + s.footer.h <= p.y + p.h) {
        s.hasFooter = true;
        AddHidden(footer + A::ColorAlphaByte, true);
    }
    AddHidden(viewport + A::ColorAlphaByte, true);
    AddHidden(board + A::ColorAlphaByte, true);
    s.shown = true;

    WalkList(board + A::KidsList, [&](unsigned, uintptr_t unit) {
        if (s.unitCount >= 16 || !Readable(unit, 2524) ||
            Read<uintptr_t>(unit) != base + A::RecallUnitVtableRva ||
            !Read<int>(unit + A::Visible)) return;
        Ui::ChromeParams::SummonUnit u{};
        if (!ReadArtRect(unit, u.rect) || !Intersects(u.rect, s.viewport) || u.rect.w > s.viewport.w + 4.0f) return;
        u.state = Read<int>(unit + A::RecallUnitState);
        const uintptr_t icon = unit + A::RecallUnitIcon;
        if (Read<uintptr_t>(icon) == base + A::ItemVtableRva) ReadArtRect(icon, u.icon);
        u.hover = (Read<uint16_t>(icon + A::ButtonState) & 1) != 0 || (Read<uint16_t>(unit + A::ButtonState) & 1) != 0;

        Ui::ChromeParams::Well lblRect{};
        const uintptr_t lbl = unit + A::RecallUnitLabel;
        if (Read<uintptr_t>(lbl) == base + A::ObjectVtableRva && ReadArtRect(lbl, lblRect)) {
            const float capX = (std::max)(u.rect.x + 45.0f, u.icon.x + u.icon.w + 4.0f);
            const float bx = capX + 22.0f;
            const float gx1 = u.rect.x + u.rect.w - 6.0f;
            const float barW = (std::max)(24.0f, gx1 - bx);
            const float hpY = (std::max)(u.rect.y + 20.0f, lblRect.y - 1.0f);
            const float fpY = hpY + 12.0f;
            const float expY = fpY + 13.0f;
            const float expRight = (std::max)(bx + 24.0f, gx1 - 36.0f);
            u.hpBar = {bx, hpY, barW, 10.0f};
            u.fpBar = {bx, fpY, barW, 10.0f};
            u.expBar = {bx, expY, expRight - bx, 6.0f};

            const auto readBarRatio = [&](uintptr_t off, float maxW) {
                const uintptr_t bar = unit + off;
                if (Read<uintptr_t>(bar) != base + A::ObjectExVtableRva) return 0.0f;
                if (Read<int>(bar + A::Visible)) AddHidden(bar + A::Visible, false);
                return (std::clamp)(static_cast<float>(Read<int>(bar + A::W)) / maxW, 0.0f, 1.0f);
            };
            u.hpProgress = readBarRatio(A::RecallUnitHpBar, A::RecallHpFpBarMaxW);
            u.fpProgress = readBarRatio(A::RecallUnitFpBar, A::RecallHpFpBarMaxW);
            u.expProgress = readBarRatio(A::RecallUnitExpBar, A::RecallExpBarMaxW);

            ReadRecallRatioImgText(unit + A::RecallUnitHpText, u.hpText, u.hpProgress);
            ReadRecallRatioImgText(unit + A::RecallUnitFpText, u.fpText, u.fpProgress);

            const uintptr_t expBg = unit + A::RecallUnitExpTextBg;
            if (Read<uintptr_t>(expBg) == base + A::ObjectVtableRva && Read<int>(expBg + A::Visible)) {
                AddHidden(expBg + A::Visible, false);
            }
            ReadRecallExpImgText(unit + A::RecallUnitExpText, u.expText, u.expProgress);
            if (Read<int>(lbl + A::Visible)) AddHidden(lbl + A::Visible, false);
            u.hasBars = true;
        }

        AddHidden(unit + A::ColorAlphaByte, true);
        if (Read<uintptr_t>(unit + A::RecallUnitSeparator) == base + A::ObjectVtableRva) {
            AddHidden(unit + A::RecallUnitSeparator + A::ColorAlphaByte, true);
        }
        if (Read<uintptr_t>(unit + A::RecallUnitTint) == base + A::ObjectVtableRva) {
            AddHidden(unit + A::RecallUnitTint + A::ColorAlphaByte, true);
        }
        s.units[s.unitCount++] = u;
    });

    s.hasScroll = ReadChromeScrollbar(scroll, s.viewport.y, p, s.scroll, s.scrollButtons, s.hasThumb, s.thumb);
}

bool ReadMobControl(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::MobTrayOpen + 4) || p.w < 160.0f || p.h < 50.0f) return false;
    auto& mc = p.mobControl;
    const uintptr_t hpObj = window + A::MobHpBar, fpObj = window + A::MobFpBar, expObj = window + A::MobExpBar;
    if (Read<uintptr_t>(hpObj) != base + A::ObjectExVtableRva ||
        Read<uintptr_t>(fpObj) != base + A::ObjectExVtableRva ||
        Read<uintptr_t>(expObj) != base + A::ObjectExVtableRva) return false;

    Ui::ChromeParams::Well hpRect{}, fpRect{}, expRect{};
    if (!ReadArtRect(hpObj, hpRect)) hpRect = {p.x + 26.0f, p.y + 17.0f, 0.0f, 11.0f};
    if (!ReadArtRect(fpObj, fpRect)) fpRect = {p.x + 26.0f, p.y + 31.0f, 0.0f, 11.0f};
    if (!ReadArtRect(expObj, expRect)) expRect = {p.x + 26.0f, p.y + 50.0f, 0.0f, 6.0f};

    const float bx = hpRect.x > p.x + 12.0f && hpRect.x < p.x + p.w - 30.0f ? hpRect.x : p.x + 26.0f;
    const float barW = (std::min)(A::MobHpFpBarMaxW, (std::max)(24.0f, p.x + p.w - 42.0f - bx));
    mc.hpBar = {bx, hpRect.y, barW, 10.0f};
    mc.fpBar = {bx, fpRect.y, barW, 10.0f};
    mc.hpProgress = (std::clamp)(static_cast<float>(Read<int>(hpObj + A::W)) / A::MobHpFpBarMaxW, 0.0f, 1.0f);
    mc.fpProgress = (std::clamp)(static_cast<float>(Read<int>(fpObj + A::W)) / A::MobHpFpBarMaxW, 0.0f, 1.0f);
    ReadRecallRatioImgText(window + A::MobHpText, mc.hpText, mc.hpProgress);
    ReadRecallRatioImgText(window + A::MobFpText, mc.fpText, mc.fpProgress);
    if (Read<int>(hpObj + A::Visible)) AddHidden(hpObj + A::Visible, false);
    if (Read<int>(fpObj + A::Visible)) AddHidden(fpObj + A::Visible, false);

    const float expW = (std::max)(24.0f, barW - 38.0f);
    mc.expBar = {bx, expRect.y, expW, 6.0f};
    mc.expProgress = (std::clamp)(static_cast<float>(Read<int>(expObj + A::W)) / expW, 0.0f, 1.0f);
    ReadRecallExpImgText(window + A::MobExpText, mc.expText, mc.expProgress);
    if (Read<int>(expObj + A::Visible)) AddHidden(expObj + A::Visible, false);
    const uintptr_t expSub = window + A::MobExpSub;
    if (Read<uintptr_t>(expSub) == base + A::ObjectVtableRva && Read<int>(expSub + A::Visible)) {
        AddHidden(expSub + A::Visible, false);
    }

    if (Read<uintptr_t>(window + A::MobLevel) == base + A::ImageTextVtableRva) {
        mc.hasLevel = true;
        mc.levelBox = {p.x + 4.0f, mc.expBar.y - 3.0f, (std::max)(18.0f, bx - p.x - 7.0f), 14.0f};
    }
    const uintptr_t icon = window + A::MobTimerIcon;
    if (Read<uintptr_t>(icon) == base + A::ObjectVtableRva && Read<int>(icon + A::Visible) && ReadArtRect(icon, mc.actionIcon)) {
        mc.hasActionIcon = true;
    }
    const uintptr_t tab = window + A::MobTabBtn;
    if (Read<uintptr_t>(tab) == base + A::ObjectVtableRva && ReadArtRect(tab, mc.tab)) {
        mc.hasTab = true;
        mc.tabHover = (Read<uint16_t>(tab + A::ButtonState) & 1) != 0;
        AddHidden(tab + A::ColorAlphaByte, true);
    }

    AddHidden(window + A::ColorAlphaByte, true);
    if (Read<uintptr_t>(window + A::MobBgObject) == base + A::ObjectVtableRva) {
        AddHidden(window + A::MobBgObject + A::ColorAlphaByte, true);
    }
    const uintptr_t trayFrame = window + A::MobTrayFrame;
    if (Read<uintptr_t>(trayFrame) == base + A::ObjectVtableRva) AddHidden(trayFrame + A::ColorAlphaByte, true);

    const uintptr_t tray = window + A::MobTray;
    const uintptr_t trayBg = window + A::MobTrayBg;
    if (Read<uintptr_t>(tray) == base + A::ContainerVtableRva) AddHidden(tray + A::ColorAlphaByte, true);
    if (Read<uintptr_t>(trayBg) == base + A::ObjectVtableRva) AddHidden(trayBg + A::ColorAlphaByte, true);

    const bool trayVisible = Read<uintptr_t>(tray) == base + A::ContainerVtableRva && Read<int>(tray + A::Visible) != 0;
    if (trayVisible && Read<uintptr_t>(trayBg) == base + A::ObjectVtableRva &&
        ReadArtRect(trayBg, mc.tray) && mc.tray.w > 2.0f && mc.tray.x + mc.tray.w > p.x + p.w + 1.0f) {
        mc.hasTray = true;
        for (int i = 0; i < 3; ++i) {
            const uintptr_t cmd = window + A::MobCmdButtons + static_cast<uintptr_t>(i) * A::MobCmdStride;
            Ui::ChromeParams::ButtonArt btn{};
            if (Read<uintptr_t>(cmd) == base + A::ButtonVtableRva && Read<int>(cmd + A::Visible) && ReadArtRect(cmd, btn.rect)) {
                const uint16_t st = Read<uint16_t>(cmd + A::ButtonState);
                btn.hover = (st & 1) != 0;
                btn.pressed = (st & 2) != 0;
                mc.cmds[mc.cmdCount++] = btn;
            }
        }
    }
    mc.trayOpen = Read<int>(window + A::MobTrayOpen) != 0 || mc.hasTray;
    mc.shown = true;
    return true;
}

void ReadShop(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, 6092)) return;
    Ui::ChromeParams::Shop s{};
    const unsigned selected = Read<uint32_t>(window + A::ShopSelectedTab);
    for (unsigned i = 0; i < A::ShopTabCount; ++i) {
        const uintptr_t tab = window + A::ShopTabs + i * A::ShopTabStride;
        Ui::ChromeParams::Well rect{};
        if (!IsChildInList(window, tab) || Read<uintptr_t>(tab) != base + A::ButtonExVtableRva ||
            !Read<int>(tab + A::Visible) || !ReadArtRect(tab, rect) || !RectInChrome(p, rect)) {
            continue;
        }
        auto& out = s.tabs[s.tabCount++];
        out.rect = rect;
        out.selected = (i == selected);
        out.hover = (Read<uint16_t>(tab + A::ButtonState) & 1) != 0;
        AddHidden(tab + A::ColorAlphaByte, true);
    }

    for (unsigned i = 0; i < A::ShopSocketCount; ++i) {
        const uintptr_t sock = window + A::ShopSockets + i * A::ShopSocketStride;
        Ui::ChromeParams::Well rect{};
        if (Read<uintptr_t>(sock) != base + A::SocketVtableRva || !Read<int>(sock + A::Visible) ||
            !ReadArtRect(sock, rect) || !RectInChrome(p, rect)) {
            continue;
        }
        s.slots[s.slotCount] = rect;
        s.slotOccupied[s.slotCount] = Read<uintptr_t>(sock + A::SocketItem) != 0;
        ++s.slotCount;
        AddHidden(sock + A::ColorAlphaByte, true);
    }

    const uintptr_t pager = window + A::ShopPager;
    if (Read<uintptr_t>(pager) == base + A::PageBoardVtableRva && Read<int>(pager + A::Visible)) {
        const uintptr_t pageBg = pager + A::PageBoardTextBg;
        if (Read<uintptr_t>(pageBg) == base + A::ObjectVtableRva && Read<int>(pageBg + A::Visible) &&
            ReadArtRect(pageBg, s.pageBg) && RectInChrome(p, s.pageBg)) {
            s.hasPageBg = true;
            AddHidden(pageBg + A::Visible, false);
        }
        const auto readPagerButton = [&](uintptr_t btnObj, bool isLeft, Ui::ChromeParams::BuddyButton& out, bool& has) {
            if (!ReadChromeButton(btnObj, A::ButtonExVtableRva, p, out.button)) return;
            has = true;
            out.chevronLeft = isLeft;
            const uintptr_t label = btnObj + A::ButtonTextOffset;
            Ui::ChromeParams::Well textRect{};
            if (Read<uintptr_t>(label) == base + A::TextVtableRva && Read<int>(label + A::Visible) &&
                ReadArtRect(label, textRect) && RectInChrome(p, textRect)) {
                out.hasChevron = true;
                out.chevronLeftLimit = textRect.x - 2.0f;
                out.chevronRightLimit = textRect.x + textRect.w + 2.0f;
            }
            AddHidden(btnObj + A::ColorAlphaByte, true);
        };
        readPagerButton(pager + A::PageBoardBack, true, s.back, s.hasBack);
        readPagerButton(pager + A::PageBoardNext, false, s.next, s.hasNext);
    }

    const uintptr_t totalHdr = window + A::ShopTotalLabel;
    if (Read<uintptr_t>(totalHdr) == base + A::TextVtableRva && Read<int>(totalHdr + A::Visible) &&
        ReadArtRect(totalHdr, s.totalHeader) && RectInChrome(p, s.totalHeader)) {
        s.hasTotalHeader = true;
    }

    for (unsigned i = 0; i < 4; ++i) {
        const uintptr_t val = window + A::ShopCurrencyValues[i];
        const uintptr_t lbl = window + A::ShopCurrencyLabels[i];
        Ui::ChromeParams::Well vr{}, lr{};
        if (Read<uintptr_t>(val) == base + A::TextVtableRva && Read<int>(val + A::Visible) &&
            ReadArtRect(val, vr) && RectInChrome(p, vr) &&
            Read<uintptr_t>(lbl) == base + A::TextVtableRva && Read<int>(lbl + A::Visible) &&
            ReadArtRect(lbl, lr) && RectInChrome(p, lr)) {
            s.currencyValues[s.currencyCount] = {p.x + 30.0f, vr.y - 1.0f, 106.0f, 16.0f};
            s.currencyLabels[s.currencyCount] = {p.x + 148.0f, lr.y - 1.0f, 57.0f, 17.0f};
            ++s.currencyCount;
        }
    }

    const uintptr_t okBtn = window + A::ShopOkButton;
    if (ReadChromeButton(okBtn, A::ButtonExVtableRva, p, s.ok)) {
        s.hasOk = true;
        AddHidden(okBtn + A::ColorAlphaByte, true);
    }

    s.shown = s.slotCount > 0 || s.hasOk;
    p.shop = s;
}

void ReadCombine(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, 7336)) return;
    Ui::ChromeParams::Combine c{};
    for (const uintptr_t off : {A::CombineAnimRing, A::CombineAnimCore}) {
        const uintptr_t obj = window + off;
        if (Readable(obj, 60) && Read<int>(obj + A::Visible)) {
            AddHidden(obj + A::Visible, false);
        }
    }
    for (unsigned i = 0; i < A::CombineSocketCount; ++i) {
        const uintptr_t sock = window + A::CombineSockets + i * A::CombineSocketStride;
        Ui::ChromeParams::Well rect{};
        if (Read<uintptr_t>(sock) != base + A::SocketVtableRva || !Read<int>(sock + A::Visible) ||
            !ReadArtRect(sock, rect) || !RectInChrome(p, rect)) {
            continue;
        }
        c.slots[c.slotCount] = rect;
        c.slotOccupied[c.slotCount] = Read<uintptr_t>(sock + A::SocketItem) != 0;
        ++c.slotCount;
        AddHidden(sock + A::ColorAlphaByte, true);
    }
    const uintptr_t btn = window + A::CombineButton;
    if (ReadChromeButton(btn, A::ButtonVtableRva, p, c.button)) {
        c.hasButton = true;
        AddHidden(btn + A::ColorAlphaByte, true);
    }
    c.pending = Read<uint32_t>(window + A::CombinePending) != 0;
    c.animating = Read<uint32_t>(window + A::CombineAnimating) != 0;
    c.shown = c.slotCount > 0 || c.hasButton;
    p.combine = c;
}

bool ReadCombineResult(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::CombineResultSelected + 4)) return false;
    AddHidden(window + A::ColorAlphaByte, true);
    Ui::ChromeParams::CombineResult cr{};
    const int selectedIdx = Read<int8_t>(window + A::CombineResultSelected);
    for (unsigned i = 0; i < A::CombineResultSocketCount; ++i) {
        const uintptr_t sock = window + A::CombineResultSockets + i * A::CombineResultSocketStride;
        Ui::ChromeParams::Well rect{};
        if (Read<uintptr_t>(sock) != base + A::SocketVtableRva || !Read<int>(sock + A::Visible) ||
            !ReadArtRect(sock, rect) || !RectInChrome(p, rect)) {
            continue;
        }
        const int slotIdx = cr.slotCount;
        cr.slots[slotIdx] = rect;
        cr.slotOccupied[slotIdx] = Read<uintptr_t>(sock + A::SocketItem) != 0;
        const uintptr_t selBox = window + A::CombineResultSelectBoxes + i * A::CombineResultSocketStride;
        const bool boxVis = Readable(selBox, 60) && Read<int>(selBox + A::Visible) != 0;
        if (boxVis) AddHidden(selBox + A::Visible, false);
        cr.slotSelected[slotIdx] = boxVis || selectedIdx == static_cast<int>(i);
        ++cr.slotCount;
        AddHidden(sock + A::ColorAlphaByte, true);
    }
    const uintptr_t pager = window + A::CombineResultPager;
    if (Read<uintptr_t>(pager) == base + A::PageBoardVtableRva && Read<int>(pager + A::Visible)) {
        const uintptr_t pageBg = pager + A::PageBoardTextBg;
        if (Read<uintptr_t>(pageBg) == base + A::ObjectVtableRva && Read<int>(pageBg + A::Visible) &&
            ReadArtRect(pageBg, cr.pageBg) && RectInChrome(p, cr.pageBg)) {
            cr.hasPageBg = true;
            AddHidden(pageBg + A::Visible, false);
        }
        const auto readPagerButton = [&](uintptr_t btnObj, bool isLeft, Ui::ChromeParams::BuddyButton& out, bool& has) {
            if (!ReadChromeButton(btnObj, A::ButtonExVtableRva, p, out.button)) return;
            has = true;
            out.chevronLeft = isLeft;
            const uintptr_t label = btnObj + A::ButtonTextOffset;
            Ui::ChromeParams::Well textRect{};
            if (Read<uintptr_t>(label) == base + A::TextVtableRva && Read<int>(label + A::Visible) &&
                ReadArtRect(label, textRect) && RectInChrome(p, textRect)) {
                out.hasChevron = true;
                out.chevronLeftLimit = textRect.x - 2.0f;
                out.chevronRightLimit = textRect.x + textRect.w + 2.0f;
            }
            AddHidden(btnObj + A::ColorAlphaByte, true);
        };
        readPagerButton(pager + A::PageBoardBack, true, cr.back, cr.hasBack);
        readPagerButton(pager + A::PageBoardNext, false, cr.next, cr.hasNext);
    }
    for (const uintptr_t off : {A::CombineResultContinue, A::CombineResultOk}) {
        const uintptr_t btn = window + off;
        if (cr.buttonCount < 2 && ReadChromeButton(btn, A::ButtonExVtableRva, p, cr.buttons[cr.buttonCount])) {
            ++cr.buttonCount;
            AddHidden(btn + A::ColorAlphaByte, true);
        }
    }
    cr.shown = cr.slotCount > 0 || cr.buttonCount > 0;
    if (!cr.shown) return false;
    p.combineResult = cr;
    return true;
}

bool upgradeChargeActive = false;
uintptr_t upgradeChargeWindow = 0;
double upgradeChargeStart = 0.0, upgradeChargeEnd = 0.0, upgradeSurgeUntil = 0.0;
bool upgradeEventPatched = false;

void ReadUpgrade(uintptr_t window, Ui::ChromeParams& p, double now) {
    if (!Readable(window, A::UpgradeButton + 300)) return;
    Ui::ChromeParams::Upgrade u{};
    for (unsigned i = 0; i < A::UpgradeItemCount; ++i) {
        const uintptr_t item = window + A::UpgradeItems + i * A::ItemStride;
        Ui::ChromeParams::Well rect{};
        if (Read<uintptr_t>(item) != base + A::ItemVtableRva || !Read<int>(item + A::Visible) ||
            !ReadArtRect(item, rect) || !RectInChrome(p, rect)) {
            continue;
        }
        u.slots[u.slotCount] = rect;
        u.slotOccupied[u.slotCount] = Read<int>(item + 92) != -1;
        ++u.slotCount;
        const uintptr_t backing = window + A::UpgradeBackings + i * A::SpriteStride;
        if (Read<uintptr_t>(backing) == base + A::ObjectVtableRva && Read<int>(backing + A::Visible)) {
            AddHidden(backing + A::Visible, false);
        }
    }
    const uintptr_t btn = window + A::UpgradeButton;
    if (ReadChromeButton(btn, A::ButtonExVtableRva, p, u.button)) {
        u.hasButton = true;
        AddHidden(btn + A::ColorAlphaByte, true);
    }
    u.rateTier = Read<uint8_t>(window + A::UpgradeRateTier);
    u.charging = upgradeChargeActive && upgradeChargeWindow == window && upgradeChargeEnd > upgradeChargeStart;
    if (u.charging) {
        u.charge = static_cast<float>((std::max)(0.0, (std::min)(1.0, (now - upgradeChargeStart) / (upgradeChargeEnd - upgradeChargeStart))));
    }
    u.surge = u.charging || (u.hasButton && u.button.pressed) || now < upgradeSurgeUntil;
    if (now < upgradeSurgeUntil) {
        u.surgeProgress = static_cast<float>((std::max)(0.0, (std::min)(1.0, (upgradeSurgeUntil - now) / 900000.0)));
    } else if (u.charging) {
        u.surgeProgress = u.charge;
    } else if (u.hasButton && u.button.pressed) {
        u.surgeProgress = 0.45f;
    }
    const float btnTop = u.hasButton ? u.button.rect.y : (p.y + 363.0f);
    const float rowMidY = std::floor((p.y + 340.0f + btnTop) * 0.5f);
    const float boxX = std::floor(p.x + (p.w - 92.0f) * 0.5f);
    const float boxY = rowMidY - 6.0f;
    u.hasSkipCheck = boxY > p.y + 28.0f && boxY + 12.0f < btnTop;
    u.skipCheck = {boxX, boxY, 12.0f, 12.0f};
    u.skipHit = {boxX - 2.0f, boxY - 2.0f, 96.0f, 16.0f};
    u.skipAnim = upgradeSkipAnim.load();
    u.shown = u.slotCount > 0 || u.hasButton;
    p.upgrade = u;
}

void ReadCharPtRow(uintptr_t plate, uintptr_t text, uintptr_t bar, uintptr_t pct,
                   const Ui::ChromeParams::Well& viewport, Ui::ChromeParams::CharInfo& c) {
    if (c.ptCount >= 9 || Read<uintptr_t>(plate) != base + A::ObjectVtableRva || !Read<int>(plate + A::Visible)) return;
    Ui::ChromeParams::CharPtRow out{};
    if (!ReadArtRect(plate, out.plate) || !Intersects(out.plate, viewport) || out.plate.w < 120.0f) return;
    AddHidden(plate + A::ColorAlphaByte, true);
    if (Read<uintptr_t>(bar) == base + A::ObjectExVtableRva) {
        if (Read<int>(bar + A::Visible)) AddHidden(bar + A::Visible, false);
    }
    Ui::ChromeParams::Well textRect{};
    if (Read<uintptr_t>(text) == base + A::TextVtableRva && ReadArtRect(text, textRect)) {
        out.gm = (textRect.x >= out.plate.x + 155.0f);
    }
    if (Read<uintptr_t>(pct) == base + A::ImageTextVtableRva) {
        const auto len = Read<uint16_t>(pct + 112);
        const auto glyphs = Read<uintptr_t>(pct + 108);
        if (len <= 7 && Readable(glyphs, len) &&
            A::DecodeSkillForceExp(reinterpret_cast<const uint8_t*>(glyphs), len, out.percent, out.progress)) {
            out.hasExp = true;
        }
        if (Read<int>(pct + A::Visible)) AddHidden(pct + A::Visible, false);
    }
    if (out.gm && !out.hasExp) {
        out.hasExp = true;
        out.progress = 1.0f;
        memcpy(out.percent, "MAX", 4);
    }
    c.ptRows[c.ptCount++] = out;
}

void ReadCharInfo(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, 18944)) return;
    auto& c = p.charInfo;
    const uintptr_t outline = window + A::CharInfoOutline;
    if (IsChildInList(window, outline) && Read<int>(outline + A::Visible)) {
        AddHidden(outline + A::ColorAlphaByte, true);
        AddHidden(outline + A::OutlineBorderAlphaByte, true);
    }
    uint8_t selected = 2;
    uintptr_t board = window + A::CharAuxBoard;
    uintptr_t boardVt = A::CharAuxBoardVtableRva;
    if (IsChildInList(window, window + A::CharInfoBoard)) {
        selected = 0;
        board = window + A::CharInfoBoard;
        boardVt = A::CharInfoBoardVtableRva;
    } else if (IsChildInList(window, window + A::CharActionBoard)) {
        selected = 1;
        board = window + A::CharActionBoard;
        boardVt = A::CharActionBoardVtableRva;
    }
    if (Read<uintptr_t>(board) != base + boardVt || !Read<int>(board + A::Visible) || !ReadArtRect(board, c.viewport)) return;
    const uintptr_t scrollArea = board + A::SfScroll;
    Ui::ChromeParams::Well scrollRect{};
    if (Read<uintptr_t>(scrollArea) == base + A::ScrollVtableRva && ReadArtRect(scrollArea, scrollRect) &&
        scrollRect.x > c.viewport.x && scrollRect.x < c.viewport.x + c.viewport.w) {
        c.viewport.w = scrollRect.x - c.viewport.x;
    }
    if (c.viewport.x < p.x + 1 || c.viewport.y < p.y + 45 ||
        c.viewport.x + c.viewport.w > p.x + p.w - 1 || c.viewport.y + c.viewport.h > p.y + p.h - 1) return;

    c.activeTab = selected;
    c.shown = true;
    for (unsigned i = 0; i < A::CharInfoTabCount; ++i) {
        const uintptr_t tab = window + A::CharInfoTabs + A::CharInfoTabStride * i;
        Ui::ChromeParams::Well r{};
        if (Read<uintptr_t>(tab) != base + A::ObjectVtableRva || !Read<int>(tab + A::Visible) || !ReadArtRect(tab, r) ||
            r.w < 16 || r.h < 16 || r.x < p.x || r.x + r.w > p.x + p.w || r.y < p.y + 26 || r.y + r.h > c.viewport.y) continue;
        auto& out = c.tabs[c.tabCount++];
        out.rect = r;
        out.selected = (i == selected);
        out.hover = (Read<uint16_t>(tab + 36) & 1) != 0;
    }
    if (Read<uintptr_t>(window + A::CharInfoHighlight) == base + A::SpriteVtableRva) {
        AddHidden(window + A::CharInfoHighlight + A::Visible, false);
    }
    const uintptr_t resize = window + A::CharInfoResizeBar;
    if (Read<uintptr_t>(resize) == base + A::ObjectVtableRva && Read<int>(resize + A::Visible) &&
        ReadArtRect(resize, c.resizeBar) && c.resizeBar.y >= c.viewport.y + c.viewport.h - 2) {
        c.hasResize = true;
        c.resizeHover = (Read<uint16_t>(resize + 36) & 1) != 0;
        AddHidden(resize + A::ColorAlphaByte, true);
    }

    AddHidden(board + A::ColorAlphaByte, true);
    AddHidden(board + A::SfViewport + A::ColorAlphaByte, true);
    const unsigned groups = Read<uint8_t>(board + A::SfGroupCount);
    const uintptr_t storage = Read<uintptr_t>(board + A::SfGroups);
    if (groups > 8 || !Readable(storage, A::SfGroupStride * groups)) return;

    for (unsigned i = 0; i < groups; ++i) {
        const uintptr_t group = storage + A::SfGroupStride * i;
        const uintptr_t header = group + A::SfHeader;
        const uintptr_t body = group + A::SfBody;
        Ui::ChromeParams::Well headerRect{};
        if (!Read<int>(group + A::Visible) || Read<uintptr_t>(header) != base + A::ObjectVtableRva ||
            Read<uint8_t>(header + 48) != 1 || Read<uint16_t>(header + A::TextureA) != 5 || !ReadArtRect(header, headerRect)) continue;
        const bool expanded = IsChildInList(group, body);
        if (Intersects(headerRect, c.viewport) && c.sectionCount < 8) {
            auto& sec = c.sections[c.sectionCount++];
            sec.rect = headerRect;
            sec.expanded = expanded;
            sec.hover = (Read<uint16_t>(header + 36) & 1) != 0;
            AddHidden(header + A::ColorAlphaByte, true);
        }
        if (!expanded || !Read<int>(body + A::Visible)) continue;

        if (selected == 0) {
            if (i == 0 || i == 1) {
                const unsigned start = (i == 0) ? 0u : 9u, end = (i == 0) ? 9u : 23u;
                for (unsigned r = start; r < end && c.statRowCount < 32; ++r) {
                    const uintptr_t lbl = board + A::CharStatLabels + A::CharStatStride * r;
                    Ui::ChromeParams::Well rr{};
                    if (Read<uintptr_t>(lbl) == base + A::TextVtableRva && Read<int>(lbl + A::Visible) &&
                        ReadArtRect(lbl, rr) && rr.h >= 6.0f && Intersects(rr, c.viewport)) {
                        c.statRows[c.statRowCount++] = rr;
                    }
                }
            } else if (i == 2) {
                for (uintptr_t sp : {board + A::CharPtSub1Sprite, board + A::CharPtSub2Sprite}) {
                    Ui::ChromeParams::Well sr{};
                    if (c.subHeaderCount < 2 && Read<uintptr_t>(sp) == base + A::ObjectVtableRva && Read<int>(sp + A::Visible) &&
                        ReadArtRect(sp, sr) && sr.w > 20.0f && Intersects(sr, c.viewport)) {
                        c.subHeaders[c.subHeaderCount++] = sr;
                        AddHidden(sp + A::ColorAlphaByte, true);
                    }
                }
                for (unsigned r = 0; r < 6; ++r) {
                    const uintptr_t plate = board + A::CharPtPlates + 88 * r;
                    if (!IsChildInList(body, plate)) continue;
                    ReadCharPtRow(plate, board + A::CharPtTexts + 112 * r, board + A::CharPtBars + 108 * r,
                                  board + A::CharPtPcts + 132 * r, c.viewport, c);
                }
                for (unsigned r = 0; r < 3; ++r) {
                    const uintptr_t plate = board + A::CharPt2Plates + 88 * r;
                    if (!IsChildInList(body, plate)) continue;
                    ReadCharPtRow(plate, board + A::CharPt2Texts + 112 * r, board + A::CharPt2Bars + 108 * r,
                                  board + A::CharPt2Pcts + 132 * r, c.viewport, c);
                }
            } else if (i == 3) {
                for (unsigned r = 0; r < 4 && c.elemCount < 4; ++r) {
                    const uintptr_t plate = board + A::CharElemPlates + 88 * r;
                    const uintptr_t bar = board + A::CharElemBars + 108 * r;
                    if (!IsChildInList(body, plate) || Read<uintptr_t>(plate) != base + A::ObjectVtableRva ||
                        !Read<int>(plate + A::Visible)) continue;
                    Ui::ChromeParams::CharElemRow er{};
                    er.elem = static_cast<uint8_t>(r);
                    if (!ReadArtRect(plate, er.row) || !Intersects(er.row, c.viewport)) continue;
                    AddHidden(plate + A::ColorAlphaByte, true);
                    if (Read<uintptr_t>(bar) == base + A::ObjectExVtableRva) {
                        ReadArtRect(bar, er.bar);
                        if (Read<int>(bar + A::Visible)) AddHidden(bar + A::Visible, false);
                    }
                    c.elemRows[c.elemCount++] = er;
                }
            } else if (i == 4) {
                for (unsigned r = 0; r < 7 && c.statRowCount < 32; ++r) {
                    const uintptr_t lbl = board + A::CharHonorLabels + A::CharStatStride * r;
                    Ui::ChromeParams::Well rr{};
                    if (Read<uintptr_t>(lbl) == base + A::TextVtableRva && Read<int>(lbl + A::Visible) &&
                        ReadArtRect(lbl, rr) && rr.h >= 6.0f && Intersects(rr, c.viewport)) {
                        c.statRows[c.statRowCount++] = rr;
                    }
                }
            }
        } else if (selected == 1) {
            WalkList(body + A::KidsList, [&](unsigned, uintptr_t item) {
                if (c.actionCount >= 48 || !item || Read<uintptr_t>(item) != base + A::ItemVtableRva ||
                    !Read<int>(item + A::Visible)) return;
                Ui::ChromeParams::Well ir{};
                if (!ReadArtRect(item, ir) || ir.w < 20.0f || ir.h < 20.0f || !Intersects(ir, c.viewport)) return;
                auto& out = c.actionSlots[c.actionCount++];
                out.rect = ir;
                out.hover = (Read<uint16_t>(item + 36) & 1) != 0;
            });
        } else {
            WalkList(body + A::KidsList, [&](unsigned, uintptr_t row) {
                if (c.auxCount >= 24 || !row || Read<uintptr_t>(row) != base + A::ContainerVtableRva ||
                    !Read<int>(row + A::Visible)) return;
                Ui::ChromeParams::CharAuxRow out{};
                if (!ReadArtRect(row, out.rect) || out.rect.h < 32.0f || out.rect.h > 88.0f ||
                    !Intersects(out.rect, c.viewport)) return;
                uintptr_t backing = 0, icon = 0, sep = 0;
                WalkList(row + A::KidsList, [&](unsigned idx, uintptr_t child) {
                    if (!child) return;
                    const uintptr_t cvt = Read<uintptr_t>(child) - base;
                    if (idx == 0 && cvt == A::ObjectVtableRva) backing = child;
                    else if (cvt == A::ItemVtableRva && !icon) icon = child;
                    else if (idx >= 3 && cvt == A::ObjectVtableRva) sep = child;
                });
                if (!backing || !icon || !ReadArtRect(backing, out.icon)) return;
                out.hover = (Read<uint16_t>(icon + 36) & 1) != 0;
                c.auxRows[c.auxCount++] = out;
                AddHidden(backing + A::ColorAlphaByte, true);
                if (sep && Read<int>(sep + A::Visible)) AddHidden(sep + A::Visible, false);
            });
        }
    }
    c.hasScroll = ReadChromeScrollbar(board + A::SfScroll, p.y + 45.0f, p, c.scroll, c.scrollButtons, c.hasThumb, c.thumb);
}

void ReadHelp(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, 1120)) return;
    auto& h = p.help;
    const uintptr_t outline = window + A::HelpOutline;
    if (IsChildInList(window, outline) && Read<int>(outline + A::Visible)) {
        AddHidden(outline + A::ColorAlphaByte, true);
        AddHidden(outline + A::OutlineBorderAlphaByte, true);
    }
    const uintptr_t board = window + A::HelpBoard;
    Ui::ChromeParams::Well br{};
    if (Read<uintptr_t>(board) == base + A::HelpBoardVtableRva && Read<int>(board + A::Visible) && ReadArtRect(board, br) && br.h > 4.0f) {
        const float x0 = (std::max)(p.x + 8.0f, br.x - 8.0f);
        const float y0 = (std::max)(p.y + 32.0f, br.y - 6.0f);
        const float x1 = (std::min)(p.x + p.w - 8.0f, br.x + br.w + 8.0f);
        const float y1 = (std::min)(p.y + p.h - 8.0f, br.y + br.h + 6.0f);
        if (x1 - x0 > 20.0f && y1 - y0 > 12.0f) h.board = {x0, y0, x1 - x0, y1 - y0};
    } else if (p.w > 28.0f && p.h > 46.0f) {
        h.board = {p.x + 10.0f, p.y + 34.0f, p.w - 20.0f, p.h - 44.0f};
    }
    h.shown = true;
}

void ReadNpcSelect(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::NpcSelectOptions + A::NpcSelectOptionStride * A::NpcSelectOptionMax)) return;
    auto& n = p.npcSelect;
    const uintptr_t outline = window + A::NpcSelectOutline;
    if (IsChildInList(window, outline) && Read<int>(outline + A::Visible)) {
        AddHidden(outline + A::ColorAlphaByte, true);
        AddHidden(outline + A::OutlineBorderAlphaByte, true);
    }
    const uintptr_t scroll = window + A::NpcSelectScroll;
    if (IsChildInList(window, scroll)) {
        n.hasScroll = ReadChromeScrollbar(scroll, p.y + 30.0f, p, n.scroll, n.scrollButtons, n.hasThumb, n.thumb);
    }
    const uintptr_t board = window + A::NpcSelectBoard;
    Ui::ChromeParams::Well br{};
    if (IsChildInList(window, board) && Read<uintptr_t>(board) == base + A::HelpBoardVtableRva &&
        Read<int>(board + A::Visible) && ReadArtRect(board, br) && br.h > 4.0f) {
        AddHidden(board + A::ColorAlphaByte, true);
        const float x0 = (std::max)(p.x + 8.0f, br.x - 4.0f);
        const float y0 = (std::max)(p.y + 32.0f, br.y - 4.0f);
        const float maxX1 = n.hasScroll ? (std::min)(p.x + p.w - 8.0f, n.scroll.x - 2.0f) : (p.x + p.w - 8.0f);
        const float x1 = (std::min)(maxX1, br.x + br.w + 4.0f);
        const float y1 = (std::min)(p.y + p.h - 8.0f, br.y + br.h + 4.0f);
        if (x1 - x0 > 20.0f && y1 - y0 > 12.0f) n.board = {x0, y0, x1 - x0, y1 - y0};
    }
    const unsigned count = (std::min)(static_cast<unsigned>(Read<uint8_t>(window + A::NpcSelectOptionCount)),
                                      static_cast<unsigned>(A::NpcSelectOptionMax));
    for (unsigned i = 0; i < count; ++i) {
        const uintptr_t btn = window + A::NpcSelectOptions + i * A::NpcSelectOptionStride;
        if (!IsChildInList(window, btn)) continue;
        if (n.optionCount < 10 && ReadChromeButton(btn, A::ButtonExVtableRva, p, n.options[n.optionCount])) {
            ++n.optionCount;
            AddHidden(btn + A::ColorAlphaByte, true);
        }
    }
    n.shown = n.board.w > 0.0f || n.optionCount > 0;
}

void ReadNpcQuestJournal(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::NpcQuestScroll + 700)) return;
    auto& q = p.npcQuest;
    const uintptr_t intro = window + A::NpcQuestBoard;
    Ui::ChromeParams::Well br{};
    if (IsChildInList(window, intro) && Read<uintptr_t>(intro) == base + A::HelpBoardVtableRva &&
        Read<int>(intro + A::Visible) && ReadArtRect(intro, br) && br.h > 4.0f) {
        AddHidden(intro + A::ColorAlphaByte, true);
        const float x0 = (std::max)(p.x + 8.0f, br.x - 4.0f);
        const float y0 = (std::max)(p.y + 30.0f, br.y - 4.0f);
        const float x1 = (std::min)(p.x + p.w - 8.0f, br.x + br.w + 4.0f);
        const float y1 = (std::min)(p.y + p.h - 10.0f, br.y + br.h + 4.0f);
        if (x1 - x0 > 20.0f && y1 - y0 > 12.0f) q.introBoard = {x0, y0, x1 - x0, y1 - y0};
    }
    const uintptr_t introScroll = window + A::NpcQuestScroll;
    if (IsChildInList(window, introScroll)) {
        q.hasIntroScroll = ReadChromeScrollbar(introScroll, p.y + 30.0f, p, q.introScroll,
                                               q.introScrollButtons, q.introThumbShown, q.introThumb);
    }
    const uintptr_t panel = Read<uintptr_t>(window + A::NpcQuestPanelPtr);
    if (panel && Readable(panel, A::NpcQuestAcceptButton + 300) &&
        Read<uintptr_t>(panel) == base + A::NpcQuestPanelVtableRva && Read<int>(panel + A::Visible)) {
        Ui::ChromeParams::Well viewport{};
        if (ReadArtRect(panel, viewport)) {
            const uintptr_t detail = panel + A::NpcQuestDetail;
            if (IsChildInList(panel, detail) && Read<int>(detail + A::Visible)) {
                const uintptr_t detailText = panel + A::NpcQuestDetailText;
                Ui::ChromeParams::Well dbr{};
                if (IsChildInList(detail, detailText) && Read<uintptr_t>(detailText) == base + A::HelpBoardVtableRva &&
                    Read<int>(detailText + A::Visible) && ReadArtRect(detailText, dbr) && dbr.h > 4.0f) {
                    AddHidden(detailText + A::ColorAlphaByte, true);
                    const float x0 = (std::max)(p.x + 8.0f, dbr.x - 4.0f);
                    const float y0 = (std::max)(p.y + 30.0f, dbr.y - 4.0f);
                    const float x1 = (std::min)(p.x + p.w - 8.0f, dbr.x + dbr.w + 4.0f);
                    const float y1 = (std::min)(p.y + p.h - 8.0f, dbr.y + dbr.h + 4.0f);
                    if (x1 - x0 > 20.0f && y1 - y0 > 12.0f) q.detailBoard = {x0, y0, x1 - x0, y1 - y0};
                }
                const uintptr_t detailScroll = panel + A::NpcQuestDetailScroll;
                if (IsChildInList(detailText, detailScroll) || IsChildInList(detail, detailScroll) || IsChildInList(panel, detailScroll)) {
                    q.hasDetailScroll = ReadChromeScrollbar(detailScroll, p.y + 30.0f, p, q.detailScroll,
                                                            q.detailScrollButtons, q.detailThumbShown, q.detailThumb);
                }
                const uintptr_t acceptBtn = panel + A::NpcQuestAcceptButton;
                if ((IsChildInList(panel, acceptBtn) || IsChildInList(detail, acceptBtn)) &&
                    ReadChromeButton(acceptBtn, A::ButtonExVtableRva, p, q.accept)) {
                    q.hasAccept = true;
                    AddHidden(acceptBtn + A::ColorAlphaByte, true);
                }
            } else {
                auto& j = p.journal;
                j.shown = true;
                ReadJournalPager(panel + A::NpcQuestPager, p, j);
                ReadJournalRows(panel, viewport, j);
            }
        }
    }
    q.shown = q.introBoard.w > 0.0f || q.detailBoard.w > 0.0f || q.hasAccept || p.journal.shown;
}

void HideBriefingBoard(uintptr_t board) {
    if (!Readable(board, 320)) return;
    AddHidden(board + A::ColorAlphaByte, true);
    AddHidden(board + A::BriefingBoardTopLine, true);
    AddHidden(board + A::BriefingBoardBotLine, true);
    for (const uintptr_t sub : {board + A::BriefingBoardOut1, board + A::BriefingBoardOut2}) {
        if (Read<uintptr_t>(sub) == base + A::BackgroundVtableRva) {
            AddHidden(sub + A::ColorAlphaByte, true);
            AddHidden(sub + A::OutlineBorderAlphaByte, true);
        }
    }
}

bool ReadBriefing(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::BriefingNextButton + 300)) return false;
    const uintptr_t board = window + A::BriefingBoard;
    if (Read<uintptr_t>(board) != base + A::BriefingBoardVtableRva || !Read<int>(board + A::Visible)) return false;
    auto& b = p.briefing;
    if (!ReadArtRect(board, b.mainBoard) || b.mainBoard.w < 80.0f || b.mainBoard.h < 60.0f) return false;
    HideBriefingBoard(board);
    const uintptr_t ext = window + A::BriefingRewardExt;
    if (IsChildInList(window, ext) && Read<int>(ext + A::Visible) && ReadArtRect(ext, b.ext) && b.ext.w > 12.0f) {
        b.hasExt = true;
        AddHidden(ext + A::ColorAlphaByte, true);
        AddHidden(ext + A::OutlineBorderAlphaByte, true);
    }
    const uintptr_t portrait = window + A::BriefingPortrait;
    if (IsChildInList(window, portrait) && Read<int>(portrait + A::Visible) && ReadArtRect(portrait, b.portrait) && b.portrait.w > 20.0f) {
        b.hasPortrait = true;
        AddHidden(portrait + A::ColorAlphaByte, true);
        AddHidden(portrait + A::OutlineBorderAlphaByte, true);
        const uintptr_t portraitBg = window + A::BriefingPortraitBg;
        if (Read<uintptr_t>(portraitBg) == base + A::ObjectExVtableRva) AddHidden(portraitBg + A::ColorAlphaByte, true);
    }
    const uintptr_t closeBtn = window + A::BriefingCloseButton;
    Ui::ChromeParams::ButtonArt closeArt{};
    if (IsChildInList(board, closeBtn) && ReadChromeButton(closeBtn, A::ButtonVtableRva, p, closeArt)) {
        p.hasClose = true;
        p.closeX = closeArt.rect.x; p.closeY = closeArt.rect.y; p.closeW = closeArt.rect.w; p.closeH = closeArt.rect.h;
        p.closePressed = closeArt.pressed; p.closeDisabled = closeArt.disabled;
        float cx = 0, cy = 0;
        p.closeHover = CursorInGame(cx, cy) && cx >= p.closeX && cx < p.closeX + p.closeW && cy >= p.closeY && cy < p.closeY + p.closeH;
        AddHidden(closeBtn + A::ColorAlphaByte, true);
    }
    const uintptr_t nextBtn = window + A::BriefingNextButton;
    if (IsChildInList(board, nextBtn) && ReadChromeButton(nextBtn, A::ButtonExVtableRva, p, b.next)) {
        b.hasNext = true;
        AddHidden(nextBtn + A::ColorAlphaByte, true);
    }
    b.shown = true;
    return true;
}

bool ReadSmallBriefing(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::SmallBriefingSprite + 96)) return false;
    const uintptr_t sprite = window + A::SmallBriefingSprite;
    if (Read<uintptr_t>(sprite) == base + A::ObjectVtableRva && Read<int>(sprite + A::Visible)) {
        AddHidden(sprite + A::ColorAlphaByte, true);
    }
    p.briefing.shown = true;
    p.briefing.compact = true;
    return true;
}

bool ReadQuestReward(uintptr_t window, Ui::ChromeParams& p) {
    if (!Readable(window, A::QuestRewardOkButton + 300)) return false;
    const uintptr_t board = window + A::QuestRewardBoard;
    if (Read<uintptr_t>(board) != base + A::BriefingBoardVtableRva || !Read<int>(board + A::Visible)) return false;
    HideBriefingBoard(board);
    auto& r = p.questReward;
    const int selectedIdx = Read<int8_t>(window + A::QuestRewardSelected);
    const uintptr_t itemContainer = window + A::QuestRewardItemContainer;
    if (IsChildInList(window, itemContainer) && Read<int>(itemContainer + A::Visible)) {
        for (unsigned i = 0; i < A::QuestRewardSocketCount; ++i) {
            const uintptr_t sock = window + A::QuestRewardSockets + i * A::QuestRewardSocketStride;
            if (!IsChildInList(itemContainer, sock) || Read<uintptr_t>(sock) != base + A::SocketVtableRva ||
                !Read<int>(sock + A::Visible) || !ReadArtRect(sock, r.slots[r.slotCount])) continue;
            r.slotOccupied[r.slotCount] = Read<uintptr_t>(sock + A::SocketItem) != 0;
            r.slotSelected[r.slotCount] = selectedIdx >= 0 && static_cast<unsigned>(selectedIdx) == i;
            AddHidden(sock + A::ColorAlphaByte, true);
            const uintptr_t selBox = window + A::QuestRewardSelectBoxes + i * A::QuestRewardSocketStride;
            if (IsChildInList(itemContainer, selBox) && Read<int>(selBox + A::Visible)) {
                AddHidden(selBox + A::ColorAlphaByte, true);
            }
            ++r.slotCount;
        }
    }
    const uintptr_t okBtn = window + A::QuestRewardOkButton;
    if (IsChildInList(window, okBtn) && ReadChromeButton(okBtn, A::ButtonExVtableRva, p, r.ok)) {
        r.hasOk = true;
        AddHidden(okBtn + A::ColorAlphaByte, true);
    }
    r.shown = true;
    return true;
}

// Reads the live rectangles of one window. The title strip is mandatory: a window without it keeps its native look.
struct Found { bool title = false, close = false, background = false; };
bool ReadChrome(uintptr_t window, Ui::ChromeParams& p, Found& found, double now) {
    hiddenCount = 0;
    const int wx = Read<int>(window + A::X), wy = Read<int>(window + A::Y), ww = Read<int>(window + A::W), wh = Read<int>(window + A::H);
    const uintptr_t earlyKind=Read<uintptr_t>(window)-base;
    const bool isDialog = earlyKind == A::DialogInputVtableRva || earlyKind == A::DialogMessageVtableRva || earlyKind == A::DialogNumInputVtableRva;
    const bool compactHeight = isDialog || earlyKind == A::MobControlVtableRva;
    if (ww < (earlyKind==A::RadarVtableRva?12:60) || wh < ((earlyKind==A::QuestProgressVtableRva || earlyKind==A::RadarVtableRva)?10:(compactHeight?40:60)) || ww > 7680 || wh > 4320) return false;
    p = Ui::ChromeParams{};
    p.x = static_cast<float>(wx); p.y = static_cast<float>(wy); p.w = static_cast<float>(ww); p.h = static_cast<float>(wh);
    p.time = static_cast<float>(fmod(now * 1.0e-6, 3600.0));
    found = Found{};
    const uintptr_t kind=Read<uintptr_t>(window)-base;
    if (isDialog) {
        if (!ReadDialog(window, kind, p)) return false;
        found.title = true;
        return true;
    }
    if (kind == A::CombineResultVtableRva) {
        if (!ReadCombineResult(window, p)) return false;
        found.title = true;
        return true;
    }
    if (kind == A::BriefingVtableRva) {
        if (!ReadBriefing(window, p)) return false;
        found.title = true;
        return true;
    }
    if (kind == A::SmallBriefingVtableRva) {
        if (!ReadSmallBriefing(window, p)) return false;
        found.title = true;
        return true;
    }
    if (kind == A::QuestRewardVtableRva) {
        if (!ReadQuestReward(window, p)) return false;
        found.title = true;
        return true;
    }
    if (kind == A::MobControlVtableRva) {
        if (!ReadMobControl(window, p)) return false;
        found.title = true;
        return true;
    }
    if(kind==A::RadarVtableRva) {if(!ReadRadar(window,p)){RestoreRadarLayout(window);return false;}found.title=true;return true;}
    if(kind==A::OreVtableRva || kind==A::OreRvrVtableRva) {
        if(!ReadOre(window,kind,p))return false;found.title=true;return true;
    }
    if(kind==A::QuestProgressVtableRva) {
        const bool extension=OreWindow::EnsureShortcut(reinterpret_cast<void*>(window));
        if(!ReadQuestProgress(window,p))return false;
        OreWindow::NoteProgress();
        static int last=-1,records=0;
        const int state=(extension?1:0)+(p.progress.hasOre?2:0)+(p.progress.oreVisible?4:0)+p.progress.count*8;
        if(state!=last && records<24){last=state;++records;Probe("quest-progress icons=%d extension=%d ore=%d visible=%d",p.progress.count,extension?1:0,p.progress.hasOre?1:0,p.progress.oreVisible?1:0);}
        found.title=true;return true;
    }
    if(kind==A::ChatVtableRva) {
        chatBoardReady.store(false);
        chatHideReady.store(false);
        if(!Readable(window,11264))return false;
        auto& chat=p.chat;
        const uintptr_t input=window+A::ChatInputBoard;
        if(Read<uintptr_t>(input)==base+A::BackgroundVtableRva && Read<int>(input+A::Visible) &&
           ReadArtRect(input,chat.input) && chat.input.x>=p.x && chat.input.y>=p.y &&
           chat.input.x+chat.input.w<=p.x+p.w+2 && chat.input.y+chat.input.h<=p.y+p.h+2) {
            chat.hasInput=true;
            // OutlineBoard paints its four native edges from +136; only tint
            // the edges, keeping the input child and its caret fully native.
            AddColorOverride(input+136,0xB05A7390);
        }
        const unsigned selected=Read<uint8_t>(window+A::ChatSelected);
        for(unsigned i=0;i<4;++i) {
            const uintptr_t tab=window+A::ChatTabs+i*A::ChatTabStride;
            Ui::ChromeParams::Well rect;
            if(Read<uintptr_t>(tab)!=base+A::MacroTabVtableRva || !Read<int>(tab+A::Visible) ||
               !ReadArtRect(tab,rect) || rect.x<p.x || rect.y<p.y ||
               rect.x+rect.w>p.x+p.w+2 || rect.y+rect.h>p.y+p.h+2)continue;
            auto& item=chat.tabs[chat.tabCount++];item.rect=rect;item.selected=selected==i;
            item.hover=(Read<uint16_t>(tab+36)&1)!=0;
            AddHidden(tab+A::ColorAlphaByte,true);
        }
        if(!chat.hasInput || chat.tabCount<1)return false;
        const auto readButton=[&](uintptr_t button,uintptr_t vtable,Ui::ChromeParams::ButtonArt& out) {
            if(Read<uintptr_t>(button)!=base+vtable || !Read<int>(button+A::Visible) ||
               !ReadArtRect(button,out.rect))return;
            const unsigned flags=Read<uint16_t>(button+36);
            out.hover=(flags&1)!=0;out.pressed=(flags&2)!=0;out.disabled=(flags&4)!=0;
            AddHidden(button+A::ColorAlphaByte,true);
        };
        for(const uintptr_t group:{window+324,window+700}) {
            if(Read<uintptr_t>(group)==base+A::ContainerVtableRva)AddHidden(group+A::ColorAlphaByte,true);
        }
        readButton(window+452,A::ButtonVtableRva,chat.rail[0]);
        readButton(window+612,A::ObjectVtableRva,chat.rail[2]);
        readButton(window+828,A::ButtonVtableRva,chat.rail[3]);
        readButton(window+988,A::ButtonVtableRva,chat.rail[1]);
        WalkList(window+A::KidsList,[&](unsigned,uintptr_t scroll) {
            if(Read<uintptr_t>(scroll)!=base+A::ScrollVtableRva || !Read<int>(scroll+A::Visible) ||
               !ReadArtRect(scroll,chat.scroll))return;
            AddHidden(scroll+A::ColorAlphaByte,true);
            readButton(scroll+A::ScrollUp,A::ButtonVtableRva,chat.rail[4]);
            readButton(scroll+A::ScrollDown,A::ButtonVtableRva,chat.rail[5]);
            const uintptr_t thumb=scroll+A::ScrollThumb;
            if(Read<uintptr_t>(thumb)!=base+A::ScrollThumbVtableRva || !Read<int>(thumb+A::Visible))return;
            for(unsigned i=0;i<3;++i)
                if(Read<uintptr_t>(thumb+128+88*i)!=base+A::ObjectVtableRva)return;
            if(!ReadArtRect(thumb,chat.thumb))return;
            AddHidden(thumb+A::ColorAlphaByte,true);
            for(unsigned i=0;i<3;++i)AddHidden(thumb+128+88*i+A::ColorAlphaByte,true);
        });
        chat.hide={p.x+p.w-22,p.y+3,16,16};
        chatEmoteX.store(static_cast<int>(chat.input.x+chat.input.w)-(UI::ChatEmotes::TriggerSize+3));
        chatEmoteY.store(static_cast<int>(chat.input.y+(chat.input.h-UI::ChatEmotes::TriggerSize)/2));
        chatHideX.store(static_cast<int>(chat.hide.x));chatHideY.store(static_cast<int>(chat.hide.y));
        chatHideReady.store(true);
        const uintptr_t board=window+1148+208*selected;
        Ui::ChromeParams::Well boardRect;
        if(selected<4 && Read<uintptr_t>(board)==base+0x6AF144 && Read<int>(board+A::Visible) &&
           ReadArtRect(board,boardRect) && boardRect.x>=p.x && boardRect.y>=p.y &&
           boardRect.x+boardRect.w<=p.x+p.w+2 && boardRect.y+boardRect.h<=p.y+p.h+2 &&
           Read<uintptr_t>(window+5768)==base+A::InputVtableRva) {
            using FocusFn=BOOL(__thiscall*)(void*);
            chatInputFocused.store(reinterpret_cast<FocusFn>(base+0x1EA1D0)(reinterpret_cast<void*>(window+5768))!=FALSE);
            chatBoardX.store(static_cast<int>(boardRect.x));chatBoardY.store(static_cast<int>(boardRect.y));
            chatBoardW.store(static_cast<int>(boardRect.w));chatBoardH.store(static_cast<int>(boardRect.h));
            chatBoardReady.store(true);
        }
        const uintptr_t filter=window+A::ChatFilter;
        bool filterAttached=false;
        WalkList(window+A::KidsList,[&](unsigned,uintptr_t child){if(child==filter)filterAttached=true;});
        if(filterAttached && Read<uintptr_t>(filter)==base+A::ContainerVtableRva && Read<int>(filter+A::Visible) &&
           ReadArtRect(filter,chat.filter) && chat.filter.w>=200 && chat.filter.w<=350 &&
           chat.filter.h>=100 && chat.filter.h<=240 && chat.filter.x>=p.x && chat.filter.y>=p.y &&
           chat.filter.x+chat.filter.w<=p.x+p.w+2 && chat.filter.y+chat.filter.h<=p.y+p.h+2) {
            chat.hasFilter=true;
            chatBoardReady.store(false);
            chatEmotePicker.store(false);
            // Keep the background in the native draw order, above chat text
            // and below the filter labels/checkboxes, then restore its color.
            AddColorOverride(filter+A::Color,0xF0101A2B);
            for(unsigned i=0;i<14;++i) {
                const uintptr_t box=window+A::ChatFilterChecks+i*A::ChatFilterCheckStride;
                bool attached=false;
                WalkList(filter+A::KidsList,[&](unsigned,uintptr_t child){if(child==box)attached=true;});
                if(!attached)continue;
                Ui::ChromeParams::Well rect;const auto frame=Read<uint16_t>(box+A::TextureB);
                if(Read<uintptr_t>(box)!=base+A::ObjectVtableRva || !Read<int>(box+A::Visible) ||
                   Read<uint8_t>(box+48)!=1 || Read<uint16_t>(box+A::TextureA)!=9 ||
                   (frame!=2 && frame!=3) || !ReadArtRect(box,rect) ||
                   rect.w<8 || rect.h<8 || rect.w>24 || rect.h>24 ||
                   rect.x<chat.filter.x || rect.y<chat.filter.y ||
                   rect.x+rect.w>chat.filter.x+chat.filter.w || rect.y+rect.h>chat.filter.y+chat.filter.h)continue;
                auto& out=chat.checks[chat.checkCount++];out.rect=rect;out.checked=frame==3;
                out.hover=(Read<uint16_t>(box+36)&1)!=0;
                AddHidden(box+A::ColorAlphaByte,true);
            }
        }
        AddHidden(window+A::ColorAlphaByte,true);
        chat.shown=true;found.title=true;return true;
    }
    if(kind==A::EquipmentVtableRva) {
        if(!Readable(window,21088)) return false;
        p.contentOnly=true;ReadInventorySlots(window,p,kind);
        if(p.inventorySlotCount<15)return false;
        AddHidden(window+A::ColorAlphaByte,true);found.title=true;return true;
    }
    uintptr_t titleKid = 0, backgroundKid = 0;
    int closeX = -1;
    WalkList(window + A::KidsList, [&](unsigned, uintptr_t kid) {
        if (!kid) return;
        const uintptr_t vtable = Read<uintptr_t>(kid) - base;
        const int kx = Read<int>(kid + A::X), ky = Read<int>(kid + A::Y), kw = Read<int>(kid + A::W), kh = Read<int>(kid + A::H);
        // Inset 5 (most windows) or 6 (Macro): the strip is centred, so its width is the window width minus twice the inset.
        const bool skillForce=kind==A::SkillVtableRva || kind==A::ForceVtableRva || kind==A::InventoryVtableRva;
        const bool narrowTitle=skillForce || kind==A::RecallWindowVtableRva || kind==A::ShopVtableRva || kind==A::CombineVtableRva || kind==A::UpgradeVtableRva || kind==A::CharInfoVtableRva || kind==A::HelpVtableRva || kind==A::NpcSelectVtableRva;
        if (vtable == A::SpriteVtableRva && !titleKid && A::TitleMatches(narrowTitle,kx,ky,kw,kh,wx,wy,ww)) {
            titleKid = kid;
            p.titleX = static_cast<float>(kx); p.titleY = static_cast<float>(ky); p.titleW = static_cast<float>(kw); p.titleH = static_cast<float>(kh);
        } else if (vtable == A::BackgroundVtableRva && !backgroundKid && kx == wx && ky == wy && kw == ww && kh == wh) {
            backgroundKid = kid;
        } else if (vtable == A::ButtonVtableRva && ky == wy + A::CloseInsetY && kh == A::CloseHeight && kw == A::CloseWidth && kx + kw >= wx + ww - 14 && kx > closeX) {
            closeX = kx;
            p.hasClose = true;
            p.closeX = static_cast<float>(kx); p.closeY = static_cast<float>(ky); p.closeW = static_cast<float>(kw); p.closeH = static_cast<float>(kh);
            const auto flags=Read<uint16_t>(kid+36);p.closePressed=(flags&2)!=0;p.closeDisabled=(flags&4)!=0;
        } else if (vtable == A::ButtonVtableRva && ky == wy + A::CloseInsetY && kh == A::CloseHeight && kw == A::CloseWidth && kx == wx + A::OrnamentInsetX) {
            p.hasOrnament = true;
            p.ornamentX = static_cast<float>(kx); p.ornamentY = static_cast<float>(ky); p.ornamentW = static_cast<float>(kw); p.ornamentH = static_cast<float>(kh);
            p.ornamentIsHelp=skillForce || kind==A::JournalVtableRva || kind==A::OptionVtableRva || kind==A::RecallWindowVtableRva || kind==A::ShopVtableRva || kind==A::CombineVtableRva || kind==A::UpgradeVtableRva || kind==A::CharInfoVtableRva;p.ornamentPressed=(Read<uint16_t>(kid+36)&2)!=0;
        }
    });
    found.title = titleKid != 0; found.close = p.hasClose; found.background = backgroundKid != 0;
    if(kind==A::BagVtableRva && !titleKid && Readable(window+A::BagClose,160) && Read<uintptr_t>(window+A::BagClose)==base+A::ButtonVtableRva) {
        Ui::ChromeParams::Well close;
        if(ReadArtRect(window+A::BagClose,close) && close.x>=p.x && close.x+close.w<=p.x+p.w && close.y>=p.y && close.y+close.h<=p.y+24) {
            p.titleX=p.x+3;p.titleY=p.y+2;p.titleW=p.w-6;p.titleH=20;
            p.hasClose=true;p.closeX=close.x;p.closeY=close.y;p.closeW=close.w;p.closeH=close.h;
            const auto flags=Read<uint16_t>(window+A::BagClose+36);p.closePressed=(flags&2)!=0;p.closeDisabled=(flags&4)!=0;
            found.title=found.close=true;
        }
    }
    if (!found.title) return false;
    // Macro's native tabs are ButtonEx controls at +760/1060/1360;
    // selection byte +1660 is set by sub_711FD0. Restyle their exact rectangles only.
    if (Read<uintptr_t>(window) == base + A::MacroVtableRva) {
        const unsigned selected = Read<uint8_t>(window + A::MacroSelectedTab);
        if (selected < 3) {
            static char labels[3][48] = {};
            static bool labelsReady = false;
            if (!labelsReady) {
                using Lookup = const char*(__thiscall*)(void*, unsigned);
                const uintptr_t table = base + A::MacroStringsRva;
                for (unsigned i=0;i<3;++i) {
                    const char* text = reinterpret_cast<Lookup>(base+A::MacroGetStringRva)(reinterpret_cast<void*>(table),A::MacroFirstTabString+i);
                    if (text) for (unsigned j=0;j<47;++j) {
                        if (!Readable(reinterpret_cast<uintptr_t>(text+j),1)) break;
                        labels[i][j]=text[j]; if (!text[j]) break;
                    }
                }
                labelsReady = true;
            }
            for (unsigned i=0;i<3;++i) {
                const uintptr_t tab=window+A::MacroTabFirst+A::MacroTabStride*i;
                if (Read<uintptr_t>(tab)!=base+A::MacroTabVtableRva || !Read<int>(tab+A::Visible) || !labels[i][0]) continue;
                const int x=Read<int>(tab+A::X),y=Read<int>(tab+A::Y),w=Read<int>(tab+A::W),h=Read<int>(tab+A::H);
                if (w<40 || h<16 || x<wx || y<wy+28 || x+w>wx+ww || y+h>wy+wh) continue;
                auto& out=p.macroTabs[i];out.shown=true;out.active=i==selected;
                out.x=static_cast<float>(x);out.y=static_cast<float>(y);out.w=static_cast<float>(w);out.h=static_cast<float>(h);
                const auto flags=Read<uint16_t>(tab+36);out.hover=(flags&1)!=0;out.disabled=(flags&4)!=0;
                memcpy(out.label,labels[i],sizeof(out.label));
            }
        }
    }
    float cx = 0, cy = 0;
    p.closeHover = p.hasClose && CursorInGame(cx, cy) && cx >= p.closeX && cx < p.closeX + p.closeW && cy >= p.closeY && cy < p.closeY + p.closeH;
    p.ornamentHover = p.hasOrnament && CursorInGame(cx,cy) && cx>=p.ornamentX && cx<p.ornamentX+p.ornamentW && cy>=p.ornamentY && cy<p.ornamentY+p.ornamentH;
    if (titleKid && Read<int>(titleKid + A::Visible)) AddHidden(titleKid + A::Visible, false);
    if (backgroundKid && Read<int>(backgroundKid + A::Visible)) AddHidden(backgroundKid + A::Visible, false);
    AddHidden(window + A::ColorAlphaByte, true);
    if(kind==A::BagVtableRva || kind==A::InventoryVtableRva) ReadInventorySlots(window,p,kind);
    if(kind==A::JournalVtableRva) ReadJournal(window,p);
    if(Read<uintptr_t>(window)==base+A::MacroVtableRva) ReadMacroGroups(window,p);
    if(Read<uintptr_t>(window)==base+A::SkillVtableRva || Read<uintptr_t>(window)==base+A::ForceVtableRva) ReadSkillForce(window,p);
    if(kind==A::BuddyVtableRva) ReadBuddy(window,p);
    if(kind==A::OptionVtableRva) ReadOption(window,p);
    if(kind==A::MailboxVtableRva || kind==A::MailboxReadVtableRva || kind==A::MailboxWriteVtableRva) ReadMailbox(window,kind,p);
    if(kind==A::RecallWindowVtableRva) ReadSummoner(window,p);
    if(kind==A::ShopVtableRva) ReadShop(window,p);
    if(kind==A::CombineVtableRva) ReadCombine(window,p);
    if(kind==A::UpgradeVtableRva) ReadUpgrade(window,p,now);
    if(kind==A::CharInfoVtableRva) ReadCharInfo(window,p);
    if(kind==A::HelpVtableRva) ReadHelp(window,p);
    if(kind==A::NpcSelectVtableRva) ReadNpcSelect(window,p);
    if(kind==A::NpcQuestJournalVtableRva) ReadNpcQuestJournal(window,p);
    return true;
}

thread_local ImDrawList* lists[RenderDepthMax] = {};
thread_local ImDrawData drawData[RenderDepthMax];
thread_local Ui::SurveyParams surveys[RenderDepthMax];
thread_local Ui::ChromeParams chromes[RenderDepthMax];
thread_local Found findings[RenderDepthMax];
thread_local bool nestedModalActive = false;
thread_local ImVec4 nestedModalRect{};
#define list (lists[renderDepth])
#define data (drawData[renderDepth])
#define survey (surveys[renderDepth])
#define chrome (chromes[renderDepth])
#define found (findings[renderDepth])
thread_local alignas(16) uint8_t modScratch[RenderDepthMax][4096] = {};
enum class Pass { Backdrop, Frame, Survey };
bool Present(Pass pass, uintptr_t window, double now, const Target* target) {
    if (!ImGui::GetCurrentContext()) return false;
    ImGuiIO& io = ImGui::GetIO();
    if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f || !io.Fonts || io.Fonts->TexRef._TexData == nullptr) return false;
    const bool isMod = (target && target->mod && target->mod->read && target->mod->drawBackdrop && target->mod->drawFrame);
    if (pass == Pass::Backdrop) {
        if (isMod) {
            float cx = 0, cy = 0;
            const bool hasCursor = CursorInGame(cx, cy);
            const float time = static_cast<float>(fmod(now * 1.0e-6, 3600.0));
            const Windows::ReadContext ctx{
                base, target->vtableRva, time, hasCursor, cx, cy,
                &AddHidden, &AddColorOverride, &AddIntOverride
            };
            if (!target->mod->read(window, ctx, modScratch[renderDepth], sizeof(modScratch[renderDepth]))) return false;
            if (target->vtableRva == Addresses::Windows::CGUIEventNoticeWindows::EventVtableRva && eventHubOpen.load() && eventHubOwner == window) {
                const auto& p = *reinterpret_cast<const UI::Windows::CGUIEventNoticeWindows::Params*>(modScratch[renderDepth]);
                const auto r = UI::Windows::CGUIEventNoticeWindows::EventPanelBounds(p);
                eventPanelX.store(static_cast<int>(r.x)); eventPanelY.store(static_cast<int>(r.y));
                eventPanelW.store(static_cast<int>(r.w + 1)); eventPanelH.store(static_cast<int>(r.h + 1));
                eventInfoX.store(static_cast<int>(p.info.x)); eventInfoY.store(static_cast<int>(p.info.y));
                eventInfoW.store(p.hasInfo ? static_cast<int>(p.info.w + 1) : 0);
                eventInfoH.store(p.hasInfo ? static_cast<int>(p.info.h + 1) : 0);
                eventHubPanelReady.store(r.w > 0 && r.h > 0);
            }
        } else {
            if (!ReadChrome(window, chrome, found, now)) return false;
            if (renderDepth > 0 && (chrome.dialog.shown || chrome.combineResult.shown || chrome.help.shown)) {
                nestedModalActive = true;
                nestedModalRect = ImVec4(chrome.x - 1.0f, chrome.y - 1.0f, chrome.x + chrome.w + 1.0f, chrome.y + chrome.h + 1.0f);
            }
        }
    }
    else if (pass == Pass::Survey) {
        survey = Ui::SurveyParams{};
        survey.x = static_cast<float>(Read<int>(window + A::X)); survey.y = static_cast<float>(Read<int>(window + A::Y));
        survey.w = static_cast<float>(Read<int>(window + A::W)); survey.h = static_cast<float>(Read<int>(window + A::H));
        survey.time = static_cast<float>(fmod(now * 1.0e-6, 3600.0));
        WalkList(window + A::KidsList, [&](unsigned i, uintptr_t kid) {
            if (!kid || survey.count >= Ui::SurveyMax || !Read<int>(kid + A::Visible)) return;
            const int w = Read<int>(kid + A::W), h = Read<int>(kid + A::H);
            if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
            Ui::SurveyBox& b = survey.boxes[survey.count++];
            b.x = static_cast<float>(Read<int>(kid + A::X)); b.y = static_cast<float>(Read<int>(kid + A::Y));
            b.w = static_cast<float>(w); b.h = static_cast<float>(h); b.index = static_cast<int>(i);
            b.container = Read<uintptr_t>(kid) == base + A::ContainerVtableRva;
        });
    }
    if (!list) list = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
    list->_ResetForNewFrame();
    list->PushTexture(io.Fonts->TexRef);
    list->PushClipRect(ImVec2(0.0f, 0.0f), io.DisplaySize, false);
    if (pass == Pass::Backdrop) {
        if (isMod) target->mod->drawBackdrop(list, modScratch[renderDepth], Ui::TextFont());
        else Ui::DrawBackdrop(list, chrome);
    }
    else if (pass == Pass::Frame) {
        if (isMod) {
            if (renderDepth == 0 && nestedModalActive) {
                const ImVec2 ds = io.DisplaySize;
                const ImVec4 m = nestedModalRect;
                const ImVec4 bands[4] = {
                    {0.0f, 0.0f, ds.x, (std::max)(0.0f, m.y)},
                    {0.0f, (std::min)(ds.y, m.w), ds.x, ds.y},
                    {0.0f, (std::max)(0.0f, m.y), (std::max)(0.0f, m.x), (std::min)(ds.y, m.w)},
                    {(std::min)(ds.x, m.z), (std::max)(0.0f, m.y), ds.x, (std::min)(ds.y, m.w)}
                };
                for (const auto& b : bands) {
                    if (b.z <= b.x || b.w <= b.y) continue;
                    list->PushClipRect({b.x, b.y}, {b.z, b.w}, true);
                    target->mod->drawFrame(list, modScratch[renderDepth], Ui::TextFont());
                    list->PopClipRect();
                }
                nestedModalActive = false;
            } else {
                target->mod->drawFrame(list, modScratch[renderDepth], Ui::TextFont());
            }
        } else {
            // The close mark follows the cursor, so the hover is read again right before the frame.
            float cx = 0, cy = 0;
            const bool hasCursor = CursorInGame(cx, cy);
            chrome.closeHover = hasCursor && chrome.hasClose && cx >= chrome.closeX && cx < chrome.closeX + chrome.closeW && cy >= chrome.closeY && cy < chrome.closeY + chrome.closeH;
            if (chrome.option.shown && chrome.option.hasDotsCheck) {
                const auto& h = chrome.option.dotsHit;
                chrome.option.dotsHover = hasCursor && cx >= h.x && cx < h.x + h.w && cy >= h.y && cy < h.y + h.h;
                optionDotsX.store(static_cast<int>(h.x));
                optionDotsY.store(static_cast<int>(h.y));
                optionDotsW.store(static_cast<int>(h.w));
                optionDotsH.store(static_cast<int>(h.h));
                optionDotsStampMs.store(GetTickCount64());
                optionDotsReady.store(true);
            } else if (chrome.option.shown) {
                optionDotsReady.store(false);
            }
            if (chrome.upgrade.shown && chrome.upgrade.hasSkipCheck) {
                const auto& h = chrome.upgrade.skipHit;
                chrome.upgrade.skipHover = hasCursor && cx >= h.x && cx < h.x + h.w && cy >= h.y && cy < h.y + h.h;
                upgradeSkipX.store(static_cast<int>(h.x));
                upgradeSkipY.store(static_cast<int>(h.y));
                upgradeSkipW.store(static_cast<int>(h.w));
                upgradeSkipH.store(static_cast<int>(h.h));
                upgradeSkipStampMs.store(GetTickCount64());
                upgradeSkipReady.store(true);
            } else if (chrome.upgrade.shown) {
                upgradeSkipReady.store(false);
            }
            if (renderDepth == 0 && nestedModalActive) {
                const ImVec2 ds = io.DisplaySize;
                const ImVec4 m = nestedModalRect;
                const ImVec4 bands[4] = {
                    {0.0f, 0.0f, ds.x, (std::max)(0.0f, m.y)},
                    {0.0f, (std::min)(ds.y, m.w), ds.x, ds.y},
                    {0.0f, (std::max)(0.0f, m.y), (std::max)(0.0f, m.x), (std::min)(ds.y, m.w)},
                    {(std::min)(ds.x, m.z), (std::max)(0.0f, m.y), ds.x, (std::min)(ds.y, m.w)}
                };
                for (const auto& b : bands) {
                    if (b.z <= b.x || b.w <= b.y) continue;
                    list->PushClipRect({b.x, b.y}, {b.z, b.w}, true);
                    Ui::DrawFrame(list, chrome);
                    if (target && target->vtableRva == A::RadarVtableRva) DrawEventHub(list);
                    list->PopClipRect();
                }
                nestedModalActive = false;
            } else {
                Ui::DrawFrame(list, chrome);
                if (target && target->vtableRva == A::RadarVtableRva) DrawEventHub(list);
            }
        }
    }
    else Ui::DrawSurvey(list, survey);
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
    Hooks::D3D::RenderImGuiDrawData(&data);
    data.Clear();
    return true;
}
#undef data
DWORD faultCode = 0; void* faultAddress = nullptr;
int CaptureFault(EXCEPTION_POINTERS* info) {
    faultCode = info->ExceptionRecord->ExceptionCode; faultAddress = info->ExceptionRecord->ExceptionAddress;
    return EXCEPTION_EXECUTE_HANDLER;
}
bool PresentGuarded(Pass pass, uintptr_t window, double now, const Target* target) {
    bool ok = false;
    __try { ok = Present(pass, window, now, target); }
    __except (CaptureFault(GetExceptionInformation())) { ok = false; fault.store(true); }
    return ok;
}

// Copy one visible native text-board line on an explicit Ctrl+C gesture.
// All native access occurs on the game render thread; no message is logged.
struct ChatBoardLayout {
    int total=0;
    int cap=0;
    int first=0;
    int count=0;
    int fontH=12;
    int xLeft=0;
    int rowTop[256]{};
    int rowH[256]{};
    bool rowVisible[256]{};
};
bool ChatBoardRowHasEmote(uintptr_t board,unsigned short index) {
    using Boundary=int(__thiscall*)(void*,unsigned short,unsigned short*,unsigned short*);
    unsigned short startSegment=0,startOffset=0,endSegment=0,endOffset=0;
    if(!reinterpret_cast<Boundary>(base+0x21B970)(reinterpret_cast<void*>(board),index,&startSegment,&startOffset) ||
       !reinterpret_cast<Boundary>(base+0x21B9F0)(reinterpret_cast<void*>(board),index,&endSegment,&endOffset) ||
       endSegment<startSegment || endSegment-startSegment>=64)return false;
    using SegmentPtr=const char*(__thiscall*)(void*,unsigned short);
    using SegmentSize=unsigned short(__thiscall*)(void*,unsigned short);
    for(unsigned short part=startSegment;part<=endSegment;++part) {
        const char* segText=reinterpret_cast<SegmentPtr>(base+0x21BAE0)(reinterpret_cast<void*>(board),part);
        const size_t segLen=reinterpret_cast<SegmentSize>(base+0x21BB30)(reinterpret_cast<void*>(board),part);
        if(!segText || !segLen || segLen>2048 || !Readable(reinterpret_cast<uintptr_t>(segText),segLen))continue;
        const size_t from=part==startSegment?(std::min)(static_cast<size_t>(startOffset),segLen):0;
        const size_t to=part==endSegment?(std::min)(static_cast<size_t>(endOffset)+1,segLen):segLen;
        if(from<to && UI::ChatEmotes::ContainsToken(segText+from,to-from))return true;
    }
    return false;
}
bool ComputeChatBoardLayout(uintptr_t board,ChatBoardLayout& out) {
    using BoardInt=int(__thiscall*)(void*);
    out.total=reinterpret_cast<BoardInt>(base+0x21A4C0)(reinterpret_cast<void*>(board));
    out.cap=reinterpret_cast<BoardInt>(base+0x21B910)(reinterpret_cast<void*>(board));
    out.fontH=reinterpret_cast<int(__cdecl*)()>(base+0x3491C0)();
    const int spacing=Read<uint16_t>(board+176);
    const int lineHeight=out.fontH+spacing;
    out.first=Read<uint16_t>(board+196);
    if(out.total<=0 || out.total>10000 || out.cap<=0 || out.cap>256 || lineHeight<5 || lineHeight>80 || out.first>=out.total)
        return false;
    out.count=(std::min)(out.cap,out.total-out.first);
    if(out.count<=0 || out.count>256)return false;
    const int padY=Read<int>(board+184);
    const int yTop=Read<int>(board+A::Y)+padY;
    const int boardH=Read<int>(board+A::H)-2*padY;
    out.xLeft=Read<int>(board+A::X)+Read<int>(board+180);
    bool hasEmote[256]{};
    for(int i=0;i<out.count;++i)
        hasEmote[i]=ChatBoardRowHasEmote(board,static_cast<unsigned short>(out.first+i));
    const bool bottomAnchor=Read<int>(board+192)!=0;
    const bool atBottom=bottomAnchor && (out.total<=out.cap || out.first+out.cap>=out.total);
    UI::ChatEmotes::LayoutRows(yTop,boardH,out.fontH,spacing,UI::ChatEmotes::InlineSize,
                               bottomAnchor,atBottom,hasEmote,out.count,out.rowTop,out.rowH,out.rowVisible);
    return true;
}
void CopyChatLine(uintptr_t window,int mouseY) {
    if(Read<uintptr_t>(window)!=base+A::ChatVtableRva || !Read<int>(window+A::Visible))return;
    const unsigned tab=Read<uint8_t>(window+A::ChatSelected);if(tab>=4)return;
    const uintptr_t board=window+1148+208*tab;
    if(!Readable(board,208) || Read<uintptr_t>(board)!=base+0x6AF144 || !Read<int>(board+A::Visible))return;
    const uintptr_t input=window+5768;
    if(Read<uintptr_t>(input)!=base+A::InputVtableRva)return;
    using FocusFn=BOOL(__thiscall*)(void*);
    if(reinterpret_cast<FocusFn>(base+0x1EA1D0)(reinterpret_cast<void*>(input)))return;
    ChatBoardLayout layout{};
    if(!ComputeChatBoardLayout(board,layout))return;
    int hit=-1;
    for(int i=0;i<layout.count;++i) {
        if(layout.rowVisible[i] && mouseY>=layout.rowTop[i] && mouseY<layout.rowTop[i]+layout.rowH[i]) {
            hit=i;break;
        }
    }
    if(hit<0)return;
    using Boundary=int(__thiscall*)(void*,unsigned short,unsigned short*,unsigned short*);
    unsigned short startSegment=0,startOffset=0,endSegment=0,endOffset=0;
    const unsigned short index=static_cast<unsigned short>(layout.first+hit);
    if(!reinterpret_cast<Boundary>(base+0x21B970)(reinterpret_cast<void*>(board),index,&startSegment,&startOffset) ||
       !reinterpret_cast<Boundary>(base+0x21B9F0)(reinterpret_cast<void*>(board),index,&endSegment,&endOffset) ||
       endSegment<startSegment || endSegment-startSegment>=64)return;
    using SegmentPtr=const char*(__thiscall*)(void*,unsigned short);
    using SegmentSize=unsigned short(__thiscall*)(void*,unsigned short);
    UI::ChatCopy::Segment segments[64]{};const unsigned count=endSegment-startSegment+1;
    for(unsigned i=0;i<count;++i) {
        const auto part=static_cast<unsigned short>(startSegment+i);
        const char* segmentText=reinterpret_cast<SegmentPtr>(base+0x21BAE0)(reinterpret_cast<void*>(board),part);
        const size_t length=reinterpret_cast<SegmentSize>(base+0x21BB30)(reinterpret_cast<void*>(board),part);
        if(!segmentText || !length || length>2048 || !Readable(reinterpret_cast<uintptr_t>(segmentText),length))return;
        segments[i]={segmentText,length};
    }
    std::string line;
    if(!UI::ChatCopy::Compose(segments,count,startOffset,endOffset,line))return;
    const int countWide=MultiByteToWideChar(CP_ACP,0,line.c_str(),static_cast<int>(line.size()),nullptr,0);
    if(countWide<=0 || countWide>2048)return;
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,(countWide+1)*sizeof(wchar_t));if(!memory)return;
    auto* text=static_cast<wchar_t*>(GlobalLock(memory));
    if(!text){GlobalFree(memory);return;}
    const int written=MultiByteToWideChar(CP_ACP,0,line.c_str(),static_cast<int>(line.size()),text,countWide);
    if(written!=countWide){GlobalUnlock(memory);GlobalFree(memory);return;}
    text[countWide]=0;GlobalUnlock(memory);
    if(!OpenClipboard(g_hGameWindow)){GlobalFree(memory);return;}
    if(!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT,memory))GlobalFree(memory);
    CloseClipboard();
}
void CopyChatLineGuarded(uintptr_t window,int mouseY) {
    __try { CopyChatLine(window,mouseY); } __except(EXCEPTION_EXECUTE_HANDLER) { chatCopyPending.store(false); }
}
void ReleaseChatEmotes() {
    if(chatEmoteTexture){chatEmoteTexture->Release();chatEmoteTexture=nullptr;}
    chatEmoteTexDevice=nullptr;
    chatEmoteTexRetry=0;
}
IDirect3DTexture9* EnsureChatEmoteTexture() {
    IDirect3DDevice9* dev=Hooks::D3D::g_pd3dDevice;
    if(!dev)return nullptr;
    if(chatEmoteTexture && chatEmoteTexDevice==dev)return chatEmoteTexture;
    if(chatEmoteTexture)ReleaseChatEmotes();
    const ULONGLONG now=GetTickCount64();
    if(now<chatEmoteTexRetry)return nullptr;
    chatEmoteTexRetry=now+5000;
    const HRESULT initialized=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    IWICImagingFactory* factory=nullptr;
    IWICBitmapDecoder* decoder=nullptr;
    IWICBitmapFrameDecode* frame=nullptr;
    IWICFormatConverter* converter=nullptr;
    UINT w=0,h=0;
    std::vector<uint32_t> pixels;
    HRESULT result=CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
    if(SUCCEEDED(result))result=factory->CreateDecoderFromFilename(
        L"Synaptix\\Chat\\emotes-concept-v1.png",nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder);
    if(SUCCEEDED(result))result=decoder->GetFrame(0,&frame);
    if(SUCCEEDED(result))result=frame->GetSize(&w,&h);
    if(SUCCEEDED(result) && (!w || !h || w>4096 || h>4096))result=E_FAIL;
    if(SUCCEEDED(result))result=factory->CreateFormatConverter(&converter);
    if(SUCCEEDED(result))result=converter->Initialize(frame,GUID_WICPixelFormat32bppBGRA,
        WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom);
    if(SUCCEEDED(result)) {
        pixels.resize(static_cast<size_t>(w)*h);
        result=converter->CopyPixels(nullptr,w*4,static_cast<UINT>(pixels.size()*4),reinterpret_cast<BYTE*>(pixels.data()));
    }
    if(SUCCEEDED(result)) {
        IDirect3DTexture9* tex=nullptr;
        result=dev->CreateTexture(w,h,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&tex,nullptr);
        if(SUCCEEDED(result) && tex) {
            D3DLOCKED_RECT locked{};
            if(SUCCEEDED(tex->LockRect(0,&locked,nullptr,0))) {
                auto* dst=static_cast<uint8_t*>(locked.pBits);
                for(UINT row=0;row<h;++row)
                    std::memcpy(dst+static_cast<size_t>(row)*locked.Pitch,
                                pixels.data()+static_cast<size_t>(row)*w,w*4);
                tex->UnlockRect(0);
                chatEmoteTexture=tex;
                chatEmoteTexDevice=dev;
                chatEmoteAtlasW=static_cast<int>(w);
                chatEmoteAtlasH=static_cast<int>(h);
            } else {
                tex->Release();
            }
        }
    }
    if(converter)converter->Release();
    if(frame)frame->Release();
    if(decoder)decoder->Release();
    if(factory)factory->Release();
    if(SUCCEEDED(initialized))CoUninitialize();
    return chatEmoteTexture;
}
struct EmoteVertex { float x,y,z,rhw; D3DCOLOR color; float u,v; };
thread_local std::vector<EmoteVertex> queuedEmoteVerts;

bool FlushChatEmoteQuads() {
    if(queuedEmoteVerts.empty())return true;
    IDirect3DTexture9* tex=EnsureChatEmoteTexture();
    IDirect3DDevice9* dev=Hooks::D3D::g_pd3dDevice;
    if(!tex || !dev) { queuedEmoteVerts.clear(); return false; }

    IDirect3DBaseTexture9* prevTex=nullptr;
    IDirect3DVertexShader9* prevVs=nullptr;
    IDirect3DPixelShader9* prevPs=nullptr;
    IDirect3DVertexBuffer9* prevVb=nullptr;
    UINT prevOffset=0,prevStride=0;
    DWORD prevFvf=0,zEnable=0,alphaBlend=0,srcBlend=0,destBlend=0,sepAlpha=0;
    DWORD alphaTest=0,cullMode=0,lighting=0,fogEnable=0;
    DWORD cOp0=0,cArg1=0,cArg2=0,aOp0=0,aArg1=0,aArg2=0,cOp1=0,aOp1=0,texIdx0=0,texXform0=0;
    DWORD minF=0,magF=0,mipF=0,addrU=0,addrV=0;
    dev->GetTexture(0,&prevTex);
    dev->GetVertexShader(&prevVs);
    dev->GetPixelShader(&prevPs);
    dev->GetStreamSource(0,&prevVb,&prevOffset,&prevStride);
    dev->GetFVF(&prevFvf);
    dev->GetRenderState(D3DRS_ZENABLE,&zEnable);
    dev->GetRenderState(D3DRS_ALPHABLENDENABLE,&alphaBlend);
    dev->GetRenderState(D3DRS_SRCBLEND,&srcBlend);
    dev->GetRenderState(D3DRS_DESTBLEND,&destBlend);
    dev->GetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,&sepAlpha);
    dev->GetRenderState(D3DRS_ALPHATESTENABLE,&alphaTest);
    dev->GetRenderState(D3DRS_CULLMODE,&cullMode);
    dev->GetRenderState(D3DRS_LIGHTING,&lighting);
    dev->GetRenderState(D3DRS_FOGENABLE,&fogEnable);
    dev->GetTextureStageState(0,D3DTSS_COLOROP,&cOp0);
    dev->GetTextureStageState(0,D3DTSS_COLORARG1,&cArg1);
    dev->GetTextureStageState(0,D3DTSS_COLORARG2,&cArg2);
    dev->GetTextureStageState(0,D3DTSS_ALPHAOP,&aOp0);
    dev->GetTextureStageState(0,D3DTSS_ALPHAARG1,&aArg1);
    dev->GetTextureStageState(0,D3DTSS_ALPHAARG2,&aArg2);
    dev->GetTextureStageState(0,D3DTSS_TEXCOORDINDEX,&texIdx0);
    dev->GetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,&texXform0);
    dev->GetTextureStageState(1,D3DTSS_COLOROP,&cOp1);
    dev->GetTextureStageState(1,D3DTSS_ALPHAOP,&aOp1);
    dev->GetSamplerState(0,D3DSAMP_MINFILTER,&minF);
    dev->GetSamplerState(0,D3DSAMP_MAGFILTER,&magF);
    dev->GetSamplerState(0,D3DSAMP_MIPFILTER,&mipF);
    dev->GetSamplerState(0,D3DSAMP_ADDRESSU,&addrU);
    dev->GetSamplerState(0,D3DSAMP_ADDRESSV,&addrV);

    dev->SetVertexShader(nullptr);
    dev->SetPixelShader(nullptr);
    dev->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    dev->SetTexture(0,tex);
    dev->SetRenderState(D3DRS_ZENABLE,FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    dev->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    dev->SetRenderState(D3DRS_LIGHTING,FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE,FALSE);
    dev->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE);
    dev->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
    dev->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
    dev->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_MODULATE);
    dev->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
    dev->SetTextureStageState(0,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
    dev->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0);
    dev->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
    dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    dev->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    dev->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    dev->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    dev->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
    dev->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);

    const UINT primCount=static_cast<UINT>(queuedEmoteVerts.size()/3);
    const HRESULT hr=dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,primCount,queuedEmoteVerts.data(),sizeof(EmoteVertex));
    queuedEmoteVerts.clear();

    dev->SetSamplerState(0,D3DSAMP_ADDRESSV,addrV);
    dev->SetSamplerState(0,D3DSAMP_ADDRESSU,addrU);
    dev->SetSamplerState(0,D3DSAMP_MIPFILTER,mipF);
    dev->SetSamplerState(0,D3DSAMP_MAGFILTER,magF);
    dev->SetSamplerState(0,D3DSAMP_MINFILTER,minF);
    dev->SetTextureStageState(1,D3DTSS_ALPHAOP,aOp1);
    dev->SetTextureStageState(1,D3DTSS_COLOROP,cOp1);
    dev->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,texXform0);
    dev->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,texIdx0);
    dev->SetTextureStageState(0,D3DTSS_ALPHAARG2,aArg2);
    dev->SetTextureStageState(0,D3DTSS_ALPHAARG1,aArg1);
    dev->SetTextureStageState(0,D3DTSS_ALPHAOP,aOp0);
    dev->SetTextureStageState(0,D3DTSS_COLORARG2,cArg2);
    dev->SetTextureStageState(0,D3DTSS_COLORARG1,cArg1);
    dev->SetTextureStageState(0,D3DTSS_COLOROP,cOp0);
    dev->SetRenderState(D3DRS_FOGENABLE,fogEnable);
    dev->SetRenderState(D3DRS_LIGHTING,lighting);
    dev->SetRenderState(D3DRS_CULLMODE,cullMode);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE,alphaTest);
    dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,sepAlpha);
    dev->SetRenderState(D3DRS_DESTBLEND,destBlend);
    dev->SetRenderState(D3DRS_SRCBLEND,srcBlend);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE,alphaBlend);
    dev->SetRenderState(D3DRS_ZENABLE,zEnable);
    dev->SetStreamSource(0,prevVb,prevOffset,prevStride);
    dev->SetTexture(0,prevTex);
    dev->SetFVF(prevFvf);
    dev->SetVertexShader(prevVs);
    dev->SetPixelShader(prevPs);
    if(prevVb)prevVb->Release();
    if(prevTex)prevTex->Release();
    if(prevVs)prevVs->Release();
    if(prevPs)prevPs->Release();
    return SUCCEEDED(hr);
}
bool DrawChatEmoteQuad(int id,int x,int y,int size,uint8_t alpha) {
    IDirect3DTexture9* tex=EnsureChatEmoteTexture();
    IDirect3DDevice9* dev=Hooks::D3D::g_pd3dDevice;
    if(!tex || !dev || size<=0)return false;
    float u0=0,v0=0,u1=1,v1=1;
    UI::ChatEmotes::AtlasUv(id,chatEmoteAtlasW,chatEmoteAtlasH,u0,v0,u1,v1);
    const D3DCOLOR col=(static_cast<D3DCOLOR>(alpha)<<24)|0x00ffffffu;
    const float x0=static_cast<float>(x)-0.5f,y0=static_cast<float>(y)-0.5f;
    const float x1=x0+static_cast<float>(size),y1=y0+static_cast<float>(size);
    const EmoteVertex tl{x0,y0,0.f,1.f,col,u0,v0};
    const EmoteVertex tr{x1,y0,0.f,1.f,col,u1,v0};
    const EmoteVertex bl{x0,y1,0.f,1.f,col,u0,v1};
    const EmoteVertex br{x1,y1,0.f,1.f,col,u1,v1};
    queuedEmoteVerts.push_back(tl);
    queuedEmoteVerts.push_back(tr);
    queuedEmoteVerts.push_back(bl);
    queuedEmoteVerts.push_back(tr);
    queuedEmoteVerts.push_back(br);
    queuedEmoteVerts.push_back(bl);
    return true;
}
int __fastcall HookChatBoard(void* self,void*,int a2) {
    if(!requested.load() || native.load() || fault.load() || gameState.load()!=InGameState || ChatNativeOverride())
        return originalChatBoard(self,a2);
    const uintptr_t full=Read<uintptr_t>(base+ChatGlobalRva);
    const uintptr_t board=reinterpret_cast<uintptr_t>(self);
    if(Read<uintptr_t>(full)!=base+A::ChatVtableRva || board<full+1148 || board>full+1148+3*208 ||
       (board-full-1148)%208!=0)return originalChatBoard(self,a2);
    if(!reinterpret_cast<int(__thiscall*)(void*,int)>(base+0x1E6A20)(self,a2))return 0;
    if(reinterpret_cast<bool(__thiscall*)(void*)>(base+0x21E950)(reinterpret_cast<void*>(board+132)))return 1;
    ChatBoardLayout layout{};
    if(!ComputeChatBoardLayout(board,layout))return 1;
    const bool previous=drawChatEmotes;
    drawChatEmotes=true;
    __try {
        for(int i=0;i<layout.count;++i) {
            if(!layout.rowVisible[i])continue;
            const int textY=layout.rowTop[i]+(layout.rowH[i]-layout.fontH)/2;
            originalChatRow(self,static_cast<uint16_t>(layout.first+i),layout.xLeft,textY,0xff);
        }
    }
    __finally {
        drawChatEmotes=previous;
        if(!previous) FlushChatEmoteQuads();
    }
    return 1;
}
int __fastcall HookChatRow(void* self,void*,uint16_t row,int x,int y,uint8_t alpha) {
    if(!requested.load() || native.load() || fault.load() || gameState.load()!=InGameState || ChatNativeOverride())
        return originalChatRow(self,row,x,y,alpha);
    const uintptr_t full=Read<uintptr_t>(base+ChatGlobalRva);
    const uintptr_t board=reinterpret_cast<uintptr_t>(self);
    if(Read<uintptr_t>(full)!=base+A::ChatVtableRva || board<full+1148 || board>full+1148+3*208 ||
       (board-full-1148)%208!=0)return originalChatRow(self,row,x,y,alpha);
    const bool previous=drawChatEmotes;
    drawChatEmotes=true;
    int result=0;
    __try { result=originalChatRow(self,row,x,y,alpha); }
    __finally {
        drawChatEmotes=previous;
        if(!previous) FlushChatEmoteQuads();
    }
    return result;
}
void LogEmoteProbe(const char* kind,int id,const char* token,size_t tokenLen,size_t lineLen) {
    static unsigned count=0;
    static char lastKey[48]={};
    if(count>=24 || !token)return;
    char current[48]={};
    const size_t copyLen=(std::min)(tokenLen,size_t(24));
    char tok[25]={};memcpy(tok,token,copyLen);
    snprintf(current,sizeof(current),"%s:%d:%s:%zu",kind,id,tok,lineLen);
    if(strcmp(lastKey,current)==0)return;
    ++count;
    memcpy(lastKey,current,sizeof(lastKey));
    Probe("emote-probe kind=%s id=%d tok=%s len=%zu",kind,id,tok,lineLen);
}
int __cdecl HookChatText(int x,int y,char* source,int argb,int flags,float scale) {
    if(!drawChatEmotes || !source || scale!=1.f)
        return originalChatText(x,y,source,argb,flags,scale);
    constexpr size_t capacity=512;
    const size_t length=strnlen_s(source,capacity);
    if(length==capacity || !memchr(source,':',length))return originalChatText(x,y,source,argb,flags,scale);
    using MeasureFn=LONG(__cdecl*)(char*,uint16_t);
    using FillFn=int(__cdecl*)(int,int,int,int,int);
    const auto measure=reinterpret_cast<MeasureFn>(base+0x349040);
    const auto fill=reinterpret_cast<FillFn>(base+0x4B9700);
    const int height=reinterpret_cast<int(__cdecl*)()>(base+0x3491C0)();
    const uint8_t alphaByte=static_cast<uint8_t>((static_cast<uint32_t>(argb)>>24)&0xffu);
    size_t begin=0;
    int extraX=0;
    for(size_t pos=0;pos<length;++pos) {
        int id=0;size_t tokenLen=0;
        if(source[pos]!=':' || !UI::ChatEmotes::MatchToken(source+pos,length-pos,id,tokenLen))continue;
        if(begin<pos) {
            char segment[capacity]={};
            memcpy(segment,source+begin,pos-begin);
            originalChatText(x+measure(source,static_cast<uint16_t>(begin))+extraX,y,segment,argb,flags,scale);
        }
        const int left=measure(source,static_cast<uint16_t>(pos));
        const int right=measure(source,static_cast<uint16_t>(pos+tokenLen));
        const int tokenW=right-left;
        const int icon=UI::ChatEmotes::InlineSize;
        const int slotW=(std::max)(tokenW,icon+4);
        const int iconX=x+left+extraX+(slotW-icon)/2;
        const int iconY=y+(height-icon)/2;
        if(!DrawChatEmoteQuad(id,iconX,iconY,icon,alphaByte))
            fill(iconX+4,iconY+4,iconX+icon-4,iconY+icon-4,(static_cast<uint32_t>(alphaByte)<<24)|0x57B2FFu);
        LogEmoteProbe("chat",id,source+pos,tokenLen,length);
        extraX+=slotW-tokenW;
        begin=pos+tokenLen;
        pos=begin-1;
    }
    if(!begin)return originalChatText(x,y,source,argb,flags,scale);
    if(begin<length)return originalChatText(x+measure(source,static_cast<uint16_t>(begin))+extraX,y,source+begin,argb,flags,scale);
    return 1;
}
int __cdecl HookCharacterChatText(float* position,char* source,int argb,int flags,float scale) {
    using DrawFn=int(__cdecl*)(float*,char*,int,int,float);
    using MeasureFn=int(__cdecl*)(const char*,int*,int,int);
    using FillFn=int(__cdecl*)(int,int,int,int,int);
    const auto original=reinterpret_cast<DrawFn>(base+0x4AE690);
    if(!requested.load() || native.load() || fault.load() || ChatNativeOverride() ||
       gameState.load()!=InGameState || !position || !source || scale<=0.f)
        return original(position,source,argb,flags,scale);
    constexpr size_t capacity=256;
    const size_t length=strnlen_s(source,capacity);
    if(length==capacity || !memchr(source,':',length))return original(position,source,argb,flags,scale);
    const auto measure=reinterpret_cast<MeasureFn>(base+0x4AE8F0);
    const auto fill=reinterpret_cast<FillFn>(base+0x4B9700);
    const uint8_t alphaByte=static_cast<uint8_t>((static_cast<uint32_t>(argb)>>24)&0xffu);
    size_t begin=0;
    float extraX=0.f;
    const auto width=[&](size_t count) {
        if(!count)return 0;
        char prefix[capacity]={};memcpy(prefix,source,count);
        int size[2]={};measure(prefix,size,-1,flags);
        return size[0];
    };
    const auto drawSegment=[&](size_t first,size_t last) {
        if(first>=last)return;
        char segment[capacity]={};memcpy(segment,source+first,last-first);
        float point[4]={position[0]+width(first)*scale+extraX,position[1],position[2],position[3]};
        original(point,segment,argb,flags,scale);
    };
    for(size_t pos=0;pos<length;++pos) {
        int id=0;size_t tokenLength=0;
        if(source[pos]!=':' || !UI::ChatEmotes::MatchToken(source+pos,length-pos,id,tokenLength))continue;
        drawSegment(begin,pos);
        const int left=width(pos),right=width(pos+tokenLength);
        const float tokenW=static_cast<float>(right-left)*scale;
        const int icon=(std::max)(18,static_cast<int>(std::lround(UI::ChatEmotes::BubbleSize*scale)));
        const float slotW=(std::max)(tokenW,static_cast<float>(icon+4));
        const int iconX=static_cast<int>(std::lround(position[0]+static_cast<float>(left)*scale+extraX+(slotW-static_cast<float>(icon))*0.5f));
        const int iconY=static_cast<int>(std::lround(position[1]))+(12-icon)/2;
        if(!DrawChatEmoteQuad(id,iconX,iconY,icon,alphaByte))
            fill(iconX+4,iconY+4,iconX+icon-4,iconY+icon-4,(static_cast<uint32_t>(alphaByte)<<24)|0x57B2FFu);
        LogEmoteProbe("char",id,source+pos,tokenLength,length);
        extraX+=slotW-tokenW;
        begin=pos+tokenLength;pos=begin-1;
    }
    if(!begin)return original(position,source,argb,flags,scale);
    drawSegment(begin,length);
    FlushChatEmoteQuads();
    return 1;
}
bool InstallChatEmotes() {
    auto* boardFn=reinterpret_cast<void*>(base+ChatBoardRva);
    const uint8_t boardCode[]={0x55,0x8b,0xec,0x83,0xec,0x60,0x53,0x56,0x57,0x89,0x4d,0xfc,0x8b,0x45,0x08,0x50};
    if(!Readable(base+ChatBoardRva,sizeof(boardCode)) || memcmp(boardFn,boardCode,sizeof(boardCode))!=0)return false;
    auto* row=reinterpret_cast<void*>(base+ChatRowRva);
    const uint8_t rowCode[]={0x55,0x8b,0xec,0x83,0xec,0x4c,0x53,0x56,0x57,0x89,0x4d,0xfc};
    if(!Readable(base+ChatRowRva,sizeof(rowCode)) || memcmp(row,rowCode,sizeof(rowCode))!=0)return false;
    constexpr uintptr_t calls[]={0x21bef7,0x21bfc5,0x4ce04};
    for(auto offset:calls) {
        const uintptr_t address=base+offset;
        const uintptr_t target=base+(offset==0x4ce04?0x4AE690:ChatTextRva);
        if(!Readable(address,5) || Read<uint8_t>(address)!=0xe8 ||
           address+5+Read<int32_t>(address+1)!=target)return false;
    }
    if(MH_CreateHook(boardFn,&HookChatBoard,reinterpret_cast<void**>(&originalChatBoard))!=MH_OK)return false;
    if(MH_CreateHook(row,&HookChatRow,reinterpret_cast<void**>(&originalChatRow))!=MH_OK) {
        MH_RemoveHook(boardFn);return false;
    }
    originalChatText=reinterpret_cast<ChatTextFn>(base+ChatTextRva);
    unsigned patched=0;
    for(auto offset:calls) {
        const uintptr_t address=base+offset;
        DWORD old=0;
        if(!VirtualProtect(reinterpret_cast<void*>(address),5,PAGE_EXECUTE_READWRITE,&old))break;
        const uintptr_t hook=offset==0x4ce04?reinterpret_cast<uintptr_t>(&HookCharacterChatText):reinterpret_cast<uintptr_t>(&HookChatText);
        *reinterpret_cast<int32_t*>(address+1)=static_cast<int32_t>(hook-(address+5));
        FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(address),5);
        DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(address),5,old,&ignored);
        ++patched;
    }
    if(patched==3 && MH_EnableHook(boardFn)==MH_OK && MH_EnableHook(row)==MH_OK)return true;
    for(unsigned i=0;i<patched;++i) {
        const uintptr_t address=base+calls[i];DWORD old=0;
        if(VirtualProtect(reinterpret_cast<void*>(address),5,PAGE_EXECUTE_READWRITE,&old)) {
            *reinterpret_cast<int32_t*>(address+1)=static_cast<int32_t>(base+(calls[i]==0x4ce04?0x4AE690:ChatTextRva)-(address+5));
            FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(address),5);
            DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(address),5,old,&ignored);
        }
    }
    MH_RemoveHook(boardFn);MH_RemoveHook(row);return false;
}
void __cdecl HookDrawRangeDots(float* pos, float radius, int color, uint8_t count) {
    if (inViewRangeScene && color == -24832 && count == 0x18u) {
        gmViewRangeDrawn = true;
        if (requested.load() && !native.load() && !fault.load() && gameState.load() == InGameState &&
            !NativeOverride(A::OptionVtableRva) && !EffectiveViewRangeDots()) {
            return;
        }
    }
    originalDrawRangeDots(pos, radius, color, count);
}
void __fastcall HookViewRangeScene(void* self, void*) {
    const bool prevScene = inViewRangeScene;
    const bool prevDrawn = gmViewRangeDrawn;
    inViewRangeScene = true;
    gmViewRangeDrawn = false;
    __try {
        originalViewRangeScene(self);
    } __finally {
        const bool drawn = gmViewRangeDrawn;
        inViewRangeScene = prevScene;
        gmViewRangeDrawn = prevDrawn;
        if (!drawn && requested.load() && !native.load() && !fault.load() && gameState.load() == InGameState &&
            !NativeOverride(A::OptionVtableRva) && EffectiveViewRangeDots() && self) {
            const uintptr_t scene = reinterpret_cast<uintptr_t>(self);
            const uintptr_t player = Readable(scene + 4, sizeof(uintptr_t)) ? Read<uintptr_t>(scene + 4) : 0;
            const float seeDist = Readable(scene + A::AvatarSeeDistOffset, sizeof(float))
                ? Read<float>(scene + A::AvatarSeeDistOffset) : 0.0f;
            if (player && Readable(player, 0x60) && std::isfinite(seeDist) && seeDist > 0.0f && seeDist < 10000.0f) {
                float pos[3] = {};
                reinterpret_cast<void(__thiscall*)(void*, float*)>(base + A::GetAvatarPosRva)(reinterpret_cast<void*>(player), pos);
                originalDrawRangeDots(pos, seeDist, -24832, 0x18u);
            }
        }
    }
}
void RemoveViewRangeHooks() {
    auto* scene = reinterpret_cast<void*>(base + A::ViewRangeSceneRva);
    auto* dots = reinterpret_cast<void*>(base + A::DrawRangeDotsRva);
    if (originalViewRangeScene) { MH_DisableHook(scene); MH_RemoveHook(scene); originalViewRangeScene = nullptr; }
    if (originalDrawRangeDots) { MH_DisableHook(dots); MH_RemoveHook(dots); originalDrawRangeDots = nullptr; }
    viewRangeHooksInstalled = false;
}
bool InstallViewRangeHooks() {
    auto* scene = reinterpret_cast<void*>(base + A::ViewRangeSceneRva);
    auto* dots = reinterpret_cast<void*>(base + A::DrawRangeDotsRva);
    const uint8_t sceneCode[] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x50, 0x53, 0x56, 0x57, 0x89, 0x4d, 0xfc};
    const uint8_t dotsCode[] = {0x55, 0x8b, 0xec, 0x81, 0xec, 0x84, 0x00, 0x00, 0x00, 0x53, 0x56, 0x57};
    if (!Readable(base + A::ViewRangeSceneRva, sizeof(sceneCode)) ||
        !Readable(base + A::DrawRangeDotsRva, sizeof(dotsCode)) ||
        memcmp(scene, sceneCode, sizeof(sceneCode)) != 0 ||
        memcmp(dots, dotsCode, sizeof(dotsCode)) != 0) {
        return false;
    }
    if (MH_CreateHook(dots, &HookDrawRangeDots, reinterpret_cast<void**>(&originalDrawRangeDots)) != MH_OK) return false;
    if (MH_CreateHook(scene, &HookViewRangeScene, reinterpret_cast<void**>(&originalViewRangeScene)) != MH_OK) {
        RemoveViewRangeHooks();
        return false;
    }
    if (MH_EnableHook(dots) == MH_OK && MH_EnableHook(scene) == MH_OK) return true;
    RemoveViewRangeHooks();
    return false;
}
uintptr_t ChatEdit(uintptr_t full,uintptr_t compact) {
    const uintptr_t edit=full+ChatEditOffset;
    if(!Readable(edit,448) || Read<uintptr_t>(edit)!=base+A::InputVtableRva)return 0;
    if(!Read<int>(full+A::Visible) &&
       (!compact || !Read<int>(compact+A::Visible) || Read<uintptr_t>(compact+328)!=edit))return 0;
    using FocusFn=BOOL(__thiscall*)(void*);
    return reinterpret_cast<FocusFn>(base+0x1EA1D0)(reinterpret_cast<void*>(edit))?edit:0;
}
void InsertChatText(uintptr_t edit,const char* token) {
    char draft[256]={},insert[128]={};
    const auto* current=reinterpret_cast<const char*>(edit+144);
    const size_t length=strnlen_s(current,sizeof(draft));
    const unsigned limit=(std::min)(127u,static_cast<unsigned>(Read<uint16_t>(edit+424)));
    if(length>=limit)return;
    const size_t available=limit-length;
    size_t inserted=0;
    if(token) {
        inserted=strlen(token);
        if(inserted>available)return;
        memcpy(insert,token,inserted);
    } else {
        if(!OpenClipboard(g_hGameWindow))return;
        const HANDLE handle=GetClipboardData(CF_UNICODETEXT);
        const auto* clip=handle?static_cast<const wchar_t*>(GlobalLock(handle)):nullptr;
        if(clip) {
            const size_t count=GlobalSize(handle)/sizeof(wchar_t);
            for(size_t i=0;i<count && clip[i] && inserted<available;++i) {
                wchar_t ch=clip[i];
                if(ch<32 || ch==127)ch=L' ';
                if(ch>=0xD800 && ch<=0xDFFF)break;
                char encoded[8]={};
                BOOL substituted=FALSE;
                const bool utf8=GetACP()==CP_UTF8;
                const int bytes=WideCharToMultiByte(CP_ACP,utf8?0:WC_NO_BEST_FIT_CHARS,&ch,1,encoded,
                    sizeof(encoded),nullptr,utf8?nullptr:&substituted);
                if(bytes<=0 || substituted || inserted+bytes>available)break;
                memcpy(insert+inserted,encoded,bytes);
                inserted+=bytes;
            }
            GlobalUnlock(handle);
        }
        CloseClipboard();
    }
    if(!inserted)return;
    using IndexFn=int(__cdecl*)(const char*,int);
    const int offset=std::clamp(reinterpret_cast<IndexFn>(base+0x349200)(current,Read<int>(edit+432)),
                               0,static_cast<int>(length));
    memcpy(draft,current,offset);
    memcpy(draft+offset,insert,inserted);
    memcpy(draft+offset+inserted,current+offset,length-offset);
    using EditFn=int(__thiscall*)(void*,char*);
    using CaretFn=LONG(__thiscall*)(void*,int);
    reinterpret_cast<EditFn>(base+0x1EAA30)(reinterpret_cast<void*>(edit),draft);
    reinterpret_cast<CaretFn>(base+0x1EAB00)(reinterpret_cast<void*>(edit),offset+static_cast<int>(inserted));
}
void ServiceChatInput() {
    const bool escape=chatEscapePending.exchange(false);
    const int insert=chatInsertPending.exchange(0);
    const uintptr_t full=Read<uintptr_t>(base+ChatGlobalRva);
    const uintptr_t compact=Read<uintptr_t>(full+ChatCompactOffset);
    if(Read<uintptr_t>(full)!=base+A::ChatVtableRva || Read<uintptr_t>(compact)!=base+ChatCompactVtableRva) {
        chatEditReady.store(false);chatCompactEmoteReady.store(false);return;
    }
    uintptr_t edit=ChatEdit(full,compact);
    if(escape && chatHidden.load()) {
        using Action=void(__thiscall*)(void*);
        if(Read<int>(full+A::Visible))reinterpret_cast<Action>(base+0x30B310)(reinterpret_cast<void*>(full));
        if(edit)reinterpret_cast<Action>(base+0x1EA320)(reinterpret_cast<void*>(edit));
        if(Read<int>(compact+A::Visible))reinterpret_cast<Action>(base+0x231A20)(reinterpret_cast<void*>(compact));
        edit=0;
    }
    const bool fullVisible=Read<int>(full+A::Visible)!=0;
    const bool compactVisible=Read<int>(compact+A::Visible)!=0;
    if(!fullVisible)chatHideReady.store(false);
    if(GetForegroundWindow()==g_hGameWindow && !chatImeComposing.load()) {
        if(edit && insert==-1)InsertChatText(edit,nullptr);
        if(insert>0 && insert<=UI::ChatEmotes::Count &&
           (fullVisible || (compactVisible && edit && Read<uintptr_t>(compact+328)==full+ChatEditOffset))) {
            const uintptr_t input=full+ChatEditOffset;
            if(!edit && fullVisible && Read<uintptr_t>(input)==base+A::InputVtableRva) {
                using FocusFn=int(__thiscall*)(void*);
                reinterpret_cast<FocusFn>(base+0x1EA220)(reinterpret_cast<void*>(input));
                edit=ChatEdit(full,compact);
            }
            if(edit)InsertChatText(edit,UI::ChatEmotes::Tokens[insert-1]);
        }
    }
    bool compactReady=false;
    if(!fullVisible && compactVisible && edit && Read<uintptr_t>(compact+328)==edit) {
        Ui::ChromeParams::Well compactRect{};
        if(ReadArtRect(compact,compactRect) && compactRect.w>=40.0f && compactRect.h>=12.0f && compactRect.h<=80.0f) {
            chatEmoteX.store(static_cast<int>(compactRect.x+compactRect.w)-(UI::ChatEmotes::TriggerSize+3));
            chatEmoteY.store(static_cast<int>(compactRect.y+(compactRect.h-UI::ChatEmotes::TriggerSize)*0.5f));
            compactReady=true;
        }
    }
    chatCompactEmoteReady.store(compactReady);
    chatEditReady.store(edit!=0);
}
void ServiceChatInputGuarded() {
    __try { ServiceChatInput(); }
    __except(EXCEPTION_EXECUTE_HANDLER) { chatEditReady.store(false);chatCompactEmoteReady.store(false); }
}
void ToggleChatVisibility() {
    const uintptr_t full=Read<uintptr_t>(base+0x23BBA38);
    if(!Readable(full,11268) || Read<uintptr_t>(full)!=base+A::ChatVtableRva)return;
    const uintptr_t compact=Read<uintptr_t>(full+11264);
    if(!Readable(compact,344) || Read<uintptr_t>(compact)!=base+0x6BAB6C)return;
    const uintptr_t fullVt=Read<uintptr_t>(full),compactVt=Read<uintptr_t>(compact);
    if(Read<uintptr_t>(fullVt+168)!=base+0x30B1B0 || Read<uintptr_t>(fullVt+172)!=base+0x30B310 ||
       Read<uintptr_t>(compactVt+168)!=base+0x231990 || Read<uintptr_t>(compactVt+172)!=base+0x231A20)return;
    using NativeWindowAction=int(__thiscall*)(void*);
    if(!chatHidden.load()) {
        chatRestoreFull=Read<int>(full+A::Visible)!=0;
        if(!chatRestoreFull && !Read<int>(compact+A::Visible))return;
        if(chatRestoreFull)
            reinterpret_cast<NativeWindowAction>(base+0x30B310)(reinterpret_cast<void*>(full));
        if(Read<int>(compact+A::Visible)) {
            const uintptr_t edit=Read<uintptr_t>(compact+328);
            if(Read<uintptr_t>(edit)==base+A::InputVtableRva) {
                using FocusFn=BOOL(__thiscall*)(void*);
                if(reinterpret_cast<FocusFn>(base+0x1EA1D0)(reinterpret_cast<void*>(edit))) {
                    const uintptr_t vt=Read<uintptr_t>(edit),blur=Read<uintptr_t>(vt+96);
                    if(Readable(blur,1))reinterpret_cast<NativeWindowAction>(blur)(reinterpret_cast<void*>(edit));
                }
            }
            reinterpret_cast<NativeWindowAction>(base+0x231A20)(reinterpret_cast<void*>(compact));
        }
        if(!Read<int>(full+A::Visible) && !Read<int>(compact+A::Visible)) {
            chatHidden.store(true);chatBoardReady.store(false);chatHideReady.store(false);
        }
    } else {
        const uintptr_t action=chatRestoreFull?base+0x30B1B0:base+0x231990;
        const uintptr_t target=chatRestoreFull?full:compact;
        reinterpret_cast<NativeWindowAction>(action)(reinterpret_cast<void*>(target));
        if(Read<int>(target+A::Visible))chatHidden.store(false);
    }
}
int __fastcall HookCompactChat(void* self,void*,int argument) {
    if(chatHidden.load() && requested.load() && !native.load() && !fault.load() &&
       gameState.load()==InGameState && !ChatNativeOverride()) {
        const uintptr_t full=Read<uintptr_t>(base+ChatGlobalRva);
        if(Read<uintptr_t>(full)==base+A::ChatVtableRva &&
           Read<uintptr_t>(full+ChatCompactOffset)==reinterpret_cast<uintptr_t>(self) &&
           !ChatEdit(full,reinterpret_cast<uintptr_t>(self)))return 0;
    }
    return reinterpret_cast<PlainFn>(base+ChatCompactDrawRva)(self,argument);
}
bool PatchCompactChat(bool install) {
    const uintptr_t slot=base+ChatCompactVtableRva+A::PlainSlot;
    if(!Readable(slot,sizeof(uintptr_t)))return false;
    const uintptr_t original=base+ChatCompactDrawRva,hook=reinterpret_cast<uintptr_t>(&HookCompactChat);
    const uintptr_t expected=install?original:hook,replacement=install?hook:original;
    if(Read<uintptr_t>(slot)!=expected)return false;
    DWORD protection=0;
    if(!VirtualProtect(reinterpret_cast<void*>(slot),sizeof(uintptr_t),PAGE_READWRITE,&protection))return false;
    const auto prior=InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(slot),
        static_cast<LONG>(replacement),static_cast<LONG>(expected));
    DWORD ignored=0;
    VirtualProtect(reinterpret_cast<void*>(slot),sizeof(uintptr_t),protection,&ignored);
    return static_cast<uintptr_t>(prior)==expected;
}
bool ChatEmoteUiActive() {
    return chatEmotesInstalled && requested.load() && !native.load() && !fault.load() &&
           gameState.load()==InGameState && !ChatNativeOverride() &&
           ((chatHideReady.load() && !chatHidden.load()) || chatCompactEmoteReady.load());
}
void ChatEmotePickerOrigin(int px,int py,int viewW,int viewH,int& left,int& top) {
    constexpr int w=UI::ChatEmotes::Columns*UI::ChatEmotes::PickerCell;
    constexpr int h=UI::ChatEmotes::Rows*UI::ChatEmotes::PickerCell;
    left=px+UI::ChatEmotes::TriggerSize-w;
    top=py-h-6;
    if(top<6)top=py+UI::ChatEmotes::TriggerSize+6;
    if(viewW>w+8)left=(std::max)(4,(std::min)(left,viewW-w-4));
    if(viewH>h+8)top=(std::max)(4,(std::min)(top,viewH-h-4));
}
void DrawChatEmotePicker() {
    const int x=chatEmoteX.load(),y=chatEmoteY.load();
    if(!ChatEmoteUiActive()) {
        chatEmotePicker.store(false);
        return;
    }
    auto* draw=ImGui::GetForegroundDrawList();
    const ImVec2 screen=ImGui::GetIO().DisplaySize;
    float mx=0,my=0;
    const bool inGame=CursorInGame(mx,my);
    IDirect3DTexture9* tex=EnsureChatEmoteTexture();
    const auto button=[&](int id,int px,int py,int size,int iconSize,const char* label) {
        const bool hover=inGame && mx>=px && mx<px+size && my>=py && my<py+size;
        draw->AddRectFilled({float(px),float(py)},{float(px+size),float(py+size)},
                            hover?IM_COL32(20,33,52,248):IM_COL32(11,19,31,245),3);
        draw->AddRect({px+.5f,py+.5f},{px+size-.5f,py+size-.5f},
                      hover?IM_COL32(221,182,107,255):IM_COL32(78,103,133,235),3);
        const int inset=(size-iconSize)/2;
        if(tex) {
            float u0=0,v0=0,u1=1,v1=1;
            UI::ChatEmotes::AtlasUv(id,chatEmoteAtlasW,chatEmoteAtlasH,u0,v0,u1,v1);
            draw->AddImage(ImTextureRef(tex),
                           {float(px+inset),float(py+inset)},
                           {float(px+inset+iconSize),float(py+inset+iconSize)},
                           {u0,v0},{u1,v1},IM_COL32(255,255,255,255));
        } else {
            draw->AddCircleFilled({px+size*.5f,py+size*.5f},iconSize*.35f,IM_COL32(87,178,255,230));
        }
        if(hover)Ui::DrawShortcutTooltip(draw,label,mx,my,screen.x,screen.y);
    };
    button(0,x,y,UI::ChatEmotes::TriggerSize,UI::ChatEmotes::TriggerSize-2,"Emotes");
    if(chatEmotePicker.load()) {
        constexpr int cols=UI::ChatEmotes::Columns;
        constexpr int rows=UI::ChatEmotes::Rows;
        constexpr int cell=UI::ChatEmotes::PickerCell;
        const int w=cols*cell,h=rows*cell;
        int left=0,top=0;
        ChatEmotePickerOrigin(x,y,static_cast<int>(screen.x),static_cast<int>(screen.y),left,top);
        draw->AddRectFilled({float(left-4),float(top-4)},{float(left+w+4),float(top+h+4)},IM_COL32(8,14,24,248),5);
        draw->AddRect({left-3.5f,top-3.5f},{left+w+3.5f,top+h+3.5f},IM_COL32(184,151,88,220),5);
        for(int i=0;i<UI::ChatEmotes::Count;++i)
            button(i,left+(i%cols)*cell,top+(i/cols)*cell,cell,UI::ChatEmotes::PickerIcon,UI::ChatEmotes::Names[i]);
    }
}
void ToggleChatVisibilityGuarded() {
    __try { ToggleChatVisibility(); } __except(EXCEPTION_EXECUTE_HANDLER) { chatTogglePending.store(false); }
}
double QpcMicros() {
    static const double scale = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return 1.0e6 / static_cast<double>(f.QuadPart); }();
    LARGE_INTEGER t{}; QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * scale;
}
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
struct Stats { unsigned submits = 0, rejected = 0; double total = 0, worst = 0; } stats;

// One detour for every class: the window's own table tells which original to call. Anything not clearly safe draws the native window.
// Order inside the window's draw: Ether backdrop, native draw with the replaced art hidden, art restored, Ether frame and close mark on top.
int __fastcall HookChrome(void* self, void*, int argument) {
    const uintptr_t window = reinterpret_cast<uintptr_t>(self);
    Target* t = Find(window);
    const PlainFn original = reinterpret_cast<PlainFn>(base + (t ? t->expectedRva : A::PlainExpectedRva));
    if (!t) return original(self, argument);
    // Overflow is forwarded without touching any outer pass's state.
    if (renderDepth >= RenderDepthMax) return original(self, argument);
    ++t->calls;
    if (!requested.load() || native.load() || fault.load() || gameState.load() != InGameState || !Owner()) {
        if(t->vtableRva==A::ChatVtableRva){chatBoardReady.store(false);chatHideReady.store(false);}
        if(t->vtableRva==A::OptionVtableRva)optionDotsReady.store(false);
        if(t->vtableRva==A::UpgradeVtableRva)upgradeSkipReady.store(false);
        if(t->vtableRva==A::RadarVtableRva && (!ownerThread || ownerThread==GetCurrentThreadId()))RestoreRadarLayout(window);
        return original(self, argument);
    }
    // The compact chat module shares its native draw slot with the hide mode.
    // Keep the input available while focused, then suppress the compact
    // history again once the temporary input loses focus.
    if (t->vtableRva == ChatCompactVtableRva && chatHidden.load() && !ChatNativeOverride()) {
        const uintptr_t full = Read<uintptr_t>(base + ChatGlobalRva);
        if (Read<uintptr_t>(full) == base + A::ChatVtableRva &&
            Read<uintptr_t>(full + ChatCompactOffset) == window &&
            !ChatEdit(full, window)) return 0;
    }
    if(t->vtableRva==A::RadarVtableRva && t->nativeFlag.load())RestoreRadarLayout(window);
    if(t->vtableRva==A::ChatVtableRva && t->nativeFlag.load()){chatBoardReady.store(false);chatHideReady.store(false);}
    if(t->vtableRva==A::OptionVtableRva && t->nativeFlag.load())optionDotsReady.store(false);
    if(t->vtableRva==A::UpgradeVtableRva && t->nativeFlag.load())upgradeSkipReady.store(false);
    if (!Read<int>(window + A::Visible)) { if(t->vtableRva==A::ChatVtableRva){chatBoardReady.store(false);chatHideReady.store(false);} if(t->vtableRva==A::OptionVtableRva)optionDotsReady.store(false); if(t->vtableRva==A::UpgradeVtableRva)upgradeSkipReady.store(false); t->wasVisible = false; return original(self, argument); }
    if (!t->wasVisible) {
        t->wasVisible = true; t->visibleFrames = 0; t->surveys = 0; t->skipLogged = false; ++t->opens;
        if (t->firstArgument < 0) t->firstArgument = argument;
        if (Budget(Topic::Open)) Probe("open win=%s open=%u arg=%d self=0x%08lX", t->name, t->opens, argument, static_cast<unsigned long>(window));
    }
    ++t->visibleFrames;
    if (t->surveys < 2 && (t->visibleFrames == 1 || t->visibleFrames == 90)) { ++t->surveys; LogSurvey(window, *t); }
    const double start = kProbeEnabled ? QpcMicros() : FrameTimeMicros();
    bool chromed = false;
    if (!t->nativeFlag.load()) {
        Mods::GradeVisuals::Get().FlushBorders();
        if (PresentGuarded(Pass::Backdrop, window, start, t)) {
            chromed = ApplyHidden();
            if (!chromed) RestoreHidden();
            if (t->visibleFrames == 1 && Budget(Topic::Chrome))
                Probe("chrome win=%s title=%d close=%d background=%d hidden=%d", t->name, found.title ? 1 : 0, found.close ? 1 : 0, found.background ? 1 : 0, hiddenCount);
            if(t->vtableRva==A::MacroVtableRva) {
                static unsigned last=~0u,logs=0;
                unsigned potions=0,actions=0,chats=0,autos=0;
                for(const auto& group:chrome.macroGroups){if(group.potion.shown)++potions;actions+=group.actionCount;chats+=group.chatCount;if(group.hasAuto)++autos;}
                const unsigned tab=Read<uint8_t>(window+A::MacroSelectedTab),key=tab*4+static_cast<unsigned>(chrome.macroGroupCount)+potions*16+actions*64+chats*2048+autos*32768;
                if(key!=last && logs<12) { last=key;++logs;Probe("macro-interior tab=%u groups=%d potions=%u actions=%u chats=%u autos=%u hidden=%d",tab,chrome.macroGroupCount,potions,actions,chats,autos,hiddenCount); }
            }
            if(t->vtableRva==A::SkillVtableRva || t->vtableRva==A::ForceVtableRva) {
                static unsigned last[2]={~0u,~0u},logs=0;
                const auto& sf=chrome.skillForce;unsigned exp=0;for(int i=0;i<sf.rowCount;++i)if(sf.rows[i].hasExp)++exp;
                const unsigned tab=Read<uint8_t>(window+A::SfSelected),index=t->vtableRva==A::ForceVtableRva?1:0;
                const unsigned key=tab+sf.rowCount*16+sf.sectionCount*1024+exp*16384+(sf.shown?1048576:0)+(sf.hasScroll?2097152:0);
                if(key!=last[index] && logs<32){last[index]=key;++logs;Probe("skill-force win=%s ready=%d tab=%u tabs=%d sections=%d rows=%d exp=%u scroll=%d thumb=%d hidden=%d",t->name,sf.shown?1:0,tab,sf.tabCount,sf.sectionCount,sf.rowCount,exp,sf.hasScroll?1:0,sf.hasThumb?1:0,hiddenCount);}
            }
            if(t->vtableRva==A::InventoryVtableRva || t->vtableRva==A::EquipmentVtableRva || t->vtableRva==A::BagVtableRva) {
                if(t->visibleFrames==1 && Budget(Topic::Chrome)) Probe("inventory win=%s slots=%d content=%d hidden=%d depth=%u",t->name,chrome.inventorySlotCount,chrome.contentOnly?1:0,hiddenCount,renderDepth);
            }
            if(t->vtableRva==A::RadarVtableRva) {
                static int previous=-1,logs=0;const auto& r=chrome.radar;
                const int key=(r.collapsed?1:0)+r.buttonCount*2+(r.terrain?16:0);
                if(key!=previous && logs<16){previous=key;++logs;Probe("radar ready=%d collapsed=%d controls=%d terrain=%d board=%.0f,%.0f,%.0f,%.0f",r.shown?1:0,r.collapsed?1:0,r.buttonCount,r.terrain?1:0,r.board.x,r.board.y,r.board.w,r.board.h);}
            }
            if(t->vtableRva==A::JournalVtableRva) {
                static unsigned previous=~0u,logs=0;
                const auto& j=chrome.journal;const unsigned tab=Read<uint8_t>(window+920);
                const unsigned key=tab+static_cast<unsigned>(j.rowCount)*8+static_cast<unsigned>(j.tabCount)*256+(j.hasActive?4096:0)+(j.activeChecked?8192:0);
                if(key!=previous && logs<32){previous=key;++logs;Probe("journal tab=%u tabs=%d rows=%d active=%d checked=%d hidden=%d",tab,j.tabCount,j.rowCount,j.hasActive?1:0,j.activeChecked?1:0,hiddenCount);}
            }
        } else {
            hiddenCount = 0;
            if (!t->skipLogged && Budget(Topic::Chrome)) { t->skipLogged = true; Probe("chrome-skip win=%s title=%d close=%d", t->name, found.title ? 1 : 0, found.close ? 1 : 0); }
        }
    }
    int result=0;
    if (renderDepth == 0) nestedModalActive = false;
    ++renderDepth;
    __try { result=original(self,argument); }
    __finally { --renderDepth; if(chromed) RestoreHidden(); }
    if(t->vtableRva==A::ChatVtableRva && chromed && chatCopyPending.exchange(false))
        CopyChatLineGuarded(window,chatCopyY.load());
    if (chromed) {
        if (t->vtableRva == A::RadarVtableRva) { eventHubOccluded.store(false); eventHubRadarDrawn.store(true); }
        Mods::GradeVisuals::Get().FlushBorders();
        if (PresentGuarded(Pass::Frame, window, start, t)) ++t->chromed;
    }
    if (eventHubRadarDrawn.load() && t->vtableRva != A::RadarVtableRva && window != eventHubOwner && renderDepth == 0) {
        const int x = Read<int>(window + A::X), y = Read<int>(window + A::Y);
        const int w = Read<int>(window + A::W), h = Read<int>(window + A::H);
        const int bx = eventHubX.load() + EventHubButtonSize / 2, by = eventHubY.load() + EventHubButtonSize / 2;
        if (w > 0 && h > 0 && w < 4096 && h < 4096 && bx >= x && bx < x + w && by >= y && by < y + h)
            eventHubOccluded.store(true);
    }
    if (surveyOverlay.load()) PresentGuarded(Pass::Survey, window, start, t);
    if constexpr (kProbeEnabled) {
        const double micros = QpcMicros() - start;
        if (chromed) { ++stats.submits; stats.total += micros; stats.worst = (std::max)(stats.worst, micros); } else ++stats.rejected;
    }
    return result;
}

int __fastcall HookUpgradeEvent(void* self, void*, int argument) {
    using EventFn = int(__thiscall*)(void*, int);
    const EventFn original = reinterpret_cast<EventFn>(base + A::UpgradeEventExpectedRva);
    const uintptr_t window = reinterpret_cast<uintptr_t>(self) - A::UpgradeEventSelfOffset;
    if (!Owner() || !Readable(argument, 8) || !Readable(window, A::UpgradeButton + 300)) {
        return original(self, argument);
    }
    const uint16_t evType = Read<uint16_t>(argument + 4);
    const uintptr_t evSender = Read<uintptr_t>(argument);
    if (upgradeChargeActive && upgradeChargeWindow == window) {
        if (evType == 4 && (evSender == window + A::UpgradeCloseButton || evSender == window + A::UpgradeHelpButton)) {
            upgradeChargeActive = false;
            return original(self, argument);
        }
        if (evType == 1 || (evType == 4 && evSender == window + A::UpgradeButton)) {
            return 0;
        }
    } else if (evType == 4 && evSender == window + A::UpgradeButton && !upgradeSkipAnim.load() &&
               requested.load() && !native.load() && !fault.load() && !NativeOverride(A::UpgradeVtableRva)) {
        const uintptr_t item0 = window + A::UpgradeItems;
        const uintptr_t item1 = window + A::UpgradeItems + A::ItemStride;
        const bool hasEquip = Read<uintptr_t>(item0) == base + A::ItemVtableRva && Read<int>(item0 + 92) != -1;
        const bool hasTalic = Read<uintptr_t>(item1) == base + A::ItemVtableRva && Read<int>(item1 + 92) != -1;
        if (hasEquip && hasTalic) {
            upgradeChargeActive = true;
            upgradeChargeWindow = window;
            upgradeChargeStart = QpcMicros();
            upgradeChargeEnd = upgradeChargeStart + 2000000.0;
            return 0;
        }
    }
    return original(self, argument);
}

void PostUpgradeGuarded(uintptr_t window) {
    using PostFn = BOOL(__thiscall*)(void*, UINT, LPARAM);
    const PostFn post = reinterpret_cast<PostFn>(base + A::UpgradePostMessageRva);
    __try {
        post(reinterpret_cast<void*>(window), A::UpgradeSendMsgId, 0);
    } __except (CaptureFault(GetExceptionInformation())) {
        fault.store(true);
    }
}

void ServiceUpgradeCharge(int state) {
    if (!upgradeChargeActive) return;
    if (state != InGameState || !Owner() || native.load() || fault.load() || NativeOverride(A::UpgradeVtableRva) ||
        !Readable(upgradeChargeWindow, A::UpgradeButton + 300) ||
        !Read<int>(upgradeChargeWindow + A::Visible)) {
        upgradeChargeActive = false;
        return;
    }
    const uintptr_t item0 = upgradeChargeWindow + A::UpgradeItems;
    const uintptr_t item1 = upgradeChargeWindow + A::UpgradeItems + A::ItemStride;
    if (Read<uintptr_t>(item0) != base + A::ItemVtableRva || Read<int>(item0 + 92) == -1 ||
        Read<uintptr_t>(item1) != base + A::ItemVtableRva || Read<int>(item1 + 92) == -1) {
        upgradeChargeActive = false;
        return;
    }
    const double now = QpcMicros();
    if (now >= upgradeChargeEnd) {
        const uintptr_t target = upgradeChargeWindow;
        upgradeChargeActive = false;
        upgradeSurgeUntil = now + 900000.0;
        PostUpgradeGuarded(target);
    }
}

bool PatchOneTarget(Target& t) {
    if (!t.vtableRva || !t.expectedRva) return false;
    const uintptr_t slot = base + t.vtableRva + A::PlainSlot;
    if (!Readable(slot, sizeof(uintptr_t)) || Read<uintptr_t>(slot) != base + t.expectedRva) {
        Probe("fallback-slot win=%s rva=0x%08lX value=0x%08lX expected=0x%08lX", t.name, static_cast<unsigned long>(t.vtableRva + A::PlainSlot),
            static_cast<unsigned long>(Read<uintptr_t>(slot)), static_cast<unsigned long>(base + t.expectedRva));
        return false;
    }
    DWORD before = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &before)) { Probe("fallback-protect win=%s error=%lu", t.name, GetLastError()); return false; }
    t.patched = true;
    InterlockedExchange(reinterpret_cast<volatile LONG*>(slot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookChrome)));
    DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), before, &again);
    return true;
}

void UnpatchOneTarget(Target& t) {
    if (!t.patched) return;
    const uintptr_t slot = base + t.vtableRva + A::PlainSlot; DWORD before = 0;
    if (VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(slot), static_cast<LONG>(base + t.expectedRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookChrome)));
        DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), before, &again);
    }
    t.patched = false;
}

bool PatchSlots() {
    unsigned count = 0;
    for (Target& t : targets) if (PatchOneTarget(t)) ++count;
    for (size_t i = 0; i < modTargetCount; ++i) if (PatchOneTarget(modTargets[i])) ++count;
    const uintptr_t upgSlot = base + A::UpgradeEventVtableRva;
    if (Readable(upgSlot, sizeof(uintptr_t)) && Read<uintptr_t>(upgSlot) == base + A::UpgradeEventExpectedRva) {
        DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(upgSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            upgradeEventPatched = true;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(upgSlot), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookUpgradeEvent)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(upgSlot), sizeof(uintptr_t), before, &again);
        }
    }
    return count > 0;
}
// Only slots that still hold our detour are restored.
void UnpatchSlots() {
    if (upgradeEventPatched) {
        const uintptr_t upgSlot = base + A::UpgradeEventVtableRva;
        DWORD before = 0;
        if (VirtualProtect(reinterpret_cast<void*>(upgSlot), sizeof(uintptr_t), PAGE_READWRITE, &before)) {
            InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(upgSlot), static_cast<LONG>(base + A::UpgradeEventExpectedRva), static_cast<LONG>(reinterpret_cast<uintptr_t>(&HookUpgradeEvent)));
            DWORD again = 0; VirtualProtect(reinterpret_cast<void*>(upgSlot), sizeof(uintptr_t), before, &again);
        }
    }
    for (Target& t : targets) UnpatchOneTarget(t);
    for (size_t i = 0; i < modTargetCount; ++i) UnpatchOneTarget(modTargets[i]);
}
}

RecreateWindowChrome& RecreateWindowChrome::Get() { static RecreateWindowChrome module; return module; }
const char* RecreateWindowChrome::Name() const { return ModNames::RecreateWindowChrome; }
void RecreateWindowChrome::SetEnabled(bool value) { requested.store(value); IClientMod::SetEnabled(value); }
void RecreateWindowChrome::Init() {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const bool oreInstalled=OreWindow::Install();
    const bool markerInstalled=InstallRadarMarkerHook();
    Probe("radar-marker-square hook=%d",markerInstalled?1:0);
    Probe("ore-shortcut hooks=%d",oreInstalled?1:0);
    Probe("probe-build phase=S5b-Journal-v1 (tabs, quest rows and footer; native events) base=0x%08lX log=%d", static_cast<unsigned long>(base), g_bEnableLog ? 1 : 0);
    auto initFlag = [](Target& t) {
        wchar_t lower[32] = {};
        for (size_t i = 0; t.name && t.name[i] && i < 31; ++i)
            lower[i] = static_cast<wchar_t>(t.name[i] >= 'A' && t.name[i] <= 'Z' ? t.name[i] + 32 : t.name[i]);
        swprintf(t.flagPath, sizeof(t.flagPath) / sizeof(wchar_t), L"Synaptix\\window_chrome_%ls_native.flag", lower);
    };
    for (Target& t : targets) initFlag(t);
    modTargetCount = 0;
    size_t modCount = 0;
    const auto* const* mods = Windows::AllModules(modCount);
    for (size_t i = 0; i < modCount && mods; ++i) {
        const auto* m = mods[i];
        if (!m || !m->vtables || !m->read || !m->drawBackdrop || !m->drawFrame) continue;
        for (size_t j = 0; j < m->vtableCount && modTargetCount < ModTargetMax; ++j) {
            const auto& v = m->vtables[j];
            if (!v.vtableRva || !v.expectedRva) continue;
            Target& mt = modTargets[modTargetCount++];
            mt.name = m->name;
            mt.vtableRva = v.vtableRva;
            mt.expectedRva = v.expectedRva;
            mt.mod = m;
            initFlag(mt);
        }
    }
    // Stage G: Read .flag files once at Init() instead of polling ~35 files synchronously on the render thread.
    native.store(GetFileAttributesW(FlagPath) != INVALID_FILE_ATTRIBUTES);
    surveyOverlay.store(GetFileAttributesW(SurveyFlagPath) != INVALID_FILE_ATTRIBUTES);
    for (Target& t : targets) {
        t.nativeFlag.store(GetFileAttributesW(t.flagPath) != INVALID_FILE_ATTRIBUTES);
    }
    for (size_t i = 0; i < modTargetCount; ++i) {
        Target& t = modTargets[i];
        t.nativeFlag.store(GetFileAttributesW(t.flagPath) != INVALID_FILE_ATTRIBUTES);
    }
    const bool ok = PatchSlots();
    LoadViewRangeDotsPref();
    LoadUpgradeSkipPref();
    viewRangeHooksInstalled = InstallViewRangeHooks();
    Probe("view-range-dots hooks=%d pref=%d", viewRangeHooksInstalled ? 1 : 0, viewRangeDotsPref.load());
    chatEmotesInstalled=InstallChatEmotes();
    Probe("chat emotes=%d",chatEmotesInstalled?1:0);
    Probe("chat compact draw=%d",PatchCompactChat(true)?1:0);
    unsigned count = 0;
    for (const Target& t : targets) if (t.patched) ++count;
    unsigned modPatched = 0;
    for (size_t i = 0; i < modTargetCount; ++i) if (modTargets[i].patched) ++modPatched;
    Probe("slot-patched %d count=%u/%u mod=%u/%u", ok ? 1 : 0, count, static_cast<unsigned>(TargetCount),
          modPatched, static_cast<unsigned>(modTargetCount));
}
void RecreateWindowChrome::Render(int state) {
    static int observed = -1;
    static unsigned frame = 0;
    gameState.store(state);
    if (state != InGameState || Owner()) ServiceEventHubGuarded(state);
    ServiceUpgradeCharge(state);
    if(state!=InGameState) {
        chatBoardReady.store(false);chatCopyPending.store(false);chatTogglePending.store(false);
        chatHideReady.store(false);chatHidden.store(false);chatMouseCaptured.store(false);
        chatEditReady.store(false);chatEscapePending.store(false);chatInsertPending.store(0);chatImeComposing.store(false);
        chatEmotePicker.store(false);chatCompactEmoteReady.store(false);
        optionDotsReady.store(false);optionMouseCaptured.store(false);
        upgradeSkipReady.store(false);upgradeMouseCaptured.store(false);
    }
    if (state == InGameState) Ui::Prewarm();
    const bool customChat=requested.load() && !native.load() && !fault.load() && !ChatNativeOverride();
    if(!customChat)chatCompactEmoteReady.store(false);
    if(state==InGameState && chatTogglePending.exchange(false) && customChat && Owner())ToggleChatVisibilityGuarded();
    if(state==InGameState && customChat && Owner())ServiceChatInputGuarded();
    if(state==InGameState && chatHidden.load() && !customChat && Owner())ToggleChatVisibilityGuarded();
    if(state==InGameState && requested.load() && !native.load() && !fault.load() && ImGui::GetCurrentContext()) {
        DrawChatEmotePicker();
        if(customChat && chatHidden.load() && !chatEditReady.load() && !chatHideReady.load()) {
            const ImVec2 size=ImGui::GetIO().DisplaySize;
            const float x=8,y=(std::max)(0.0f,size.y-94.0f),w=ChatLauncherSize,h=ChatLauncherSize;
            chatRestoreX.store(static_cast<int>(x));chatRestoreY.store(static_cast<int>(y));
            auto* d=ImGui::GetForegroundDrawList();
            float mx=0,my=0;
            const bool hover=CursorInGame(mx,my) && mx>=x && mx<x+w && my>=y && my<y+h;
            d->AddRectFilled({x,y},{x+w,y+h},IM_COL32(7,12,21,230),2);
            const ImU32 edge=hover?IM_COL32(225,191,123,255):IM_COL32(90,115,144,220);
            d->AddRect({x+.5f,y+.5f},{x+w-.5f,y+h-.5f},edge,2);
            d->AddRect({x+4,y+5},{x+16,y+13},edge,2);
            d->AddLine({x+7,y+13},{x+6,y+16},edge);
            for(float offset:{7.f,10.f,13.f})d->AddCircleFilled({x+offset,y+9},.8f,edge);
            if(hover)Ui::DrawShortcutTooltip(d,"Chat",mx,my,size.x,size.y);
        }
        float chatX=0,chatY=0;
        if(chatBoardReady.load() && !chatInputFocused.load() &&
           CursorInGame(chatX,chatY) && chatX>=chatBoardX.load() && chatY>=chatBoardY.load() &&
           chatX<chatBoardX.load()+chatBoardW.load() && chatY<chatBoardY.load()+chatBoardH.load()) {
            static bool s_ctrlDown = false;
            if ((frame & 3u) == 0u) s_ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            if (s_ctrlDown) {
                const ImVec2 display=ImGui::GetIO().DisplaySize;
                Ui::DrawShortcutTooltip(ImGui::GetForegroundDrawList(),"Ctrl+C: copy line",chatX,chatY,display.x,display.y);
            }
        }
        char label[16]={};float x=0,y=0,w=0,h=0,cx=0,cy=0;
        if(OreWindow::Tooltip(label,x,y,w,h)) {
            if(CursorInGame(cx,cy) && cx>=x && cx<x+w && cy>=y && cy<y+h) {
                const ImVec2 display=ImGui::GetIO().DisplaySize;
                Ui::DrawShortcutTooltip(ImGui::GetForegroundDrawList(),label,cx,cy,display.x,display.y);
            } else OreWindow::ClearTooltip();
        } else OreWindow::ClearTooltip();
    } else OreWindow::ClearTooltip();
    if (state != observed) {
        if(state!=InGameState){ReleaseTerrain();ReleaseChatEmotes();}
        if (Budget(Topic::State)) Probe("game-state from=%d to=%d native=%d fault=%d", observed, state, native.load() ? 1 : 0, fault.load() ? 1 : 0);
        observed = state;
    }
    ++frame;
    if (fault.load() && Budget(Topic::Fault)) Probe("fault code=0x%08lX address=0x%08lX", faultCode, static_cast<unsigned long>(reinterpret_cast<uintptr_t>(faultAddress)));
    if (state == InGameState && frame % 600 == 0 && Budget(Topic::Stats)) {
        char line[300]; int n = 0;
        for (const Target& t : targets) {
            if(n>=static_cast<int>(sizeof(line))-1) break;
            const int written=snprintf(line+n,sizeof(line)-n,"%s=%u/%u ",t.name,t.chromed,t.calls);
            if(written<0) break;
            n+=(std::min)(written,static_cast<int>(sizeof(line))-n-1);
        }
        Probe("stats chromed/calls %s chromed_total=%u plain=%u avg_us=%.1f worst_us=%.1f", line, stats.submits, stats.rejected, stats.submits ? stats.total / stats.submits : 0.0, stats.worst);
        stats = Stats{};
    }
}
bool RecreateWindowChrome::HandleWndProc(HWND hWnd,UINT message,WPARAM wParam,LPARAM lParam) {
    if(hWnd!=g_hGameWindow)return false;
    if(message==WM_IME_STARTCOMPOSITION)chatImeComposing.store(true);
    if(message==WM_IME_ENDCOMPOSITION)chatImeComposing.store(false);
    if(message==WM_KILLFOCUS || (message==WM_ACTIVATEAPP && !wParam)) {
        chatMouseCaptured.store(false);chatImeComposing.store(false);
        optionMouseCaptured.store(false);optionDotsReady.store(false);
        upgradeMouseCaptured.store(false);upgradeSkipReady.store(false);
        eventHubMouseCaptured.store(false);
    }
    if(gameState.load()!=InGameState || !requested.load() || native.load() || fault.load())return false;
    if(message==WM_LBUTTONUP && eventHubMouseCaptured.exchange(false))return true;
    if(message==WM_LBUTTONDOWN && eventHubReady.load() && GetForegroundWindow()==hWnd) {
        float x=0,y=0;
        if(CursorInGameUncached(x,y)) {
            const int bx=eventHubX.load(), by=eventHubY.load();
            if(!eventHubOccluded.load() && x>=bx && x<bx+EventHubButtonSize && y>=by && y<by+EventHubButtonSize) {
                eventHubOpen.store(!eventHubOpen.load());
                eventHubPanelReady.store(false);
                eventHubMouseCaptured.store(true);
                return true;
            }
            if(eventHubOpen.load()) {
                const auto inside = [x,y](int rx,int ry,int rw,int rh) { return rw>0 && rh>0 && x>=rx && x<rx+rw && y>=ry && y<ry+rh; };
                bool ready=eventHubPanelReady.load(), contained=false;
                if(eventHubCount.load()==0) {
                    const int right=bx-3, left=(std::max)(2,right-260), top=by+EventHubButtonSize+4;
                    ready=true; contained=inside(left,top,right-left,70);
                } else if(ready) {
                    contained=inside(eventPanelX.load(),eventPanelY.load(),eventPanelW.load(),eventPanelH.load()) ||
                        inside(eventInfoX.load(),eventInfoY.load(),eventInfoW.load(),eventInfoH.load());
                }
                if(ready && !contained) { eventHubOpen.store(false); eventHubPanelReady.store(false); }
            }
        }
    }
    if(message==WM_LBUTTONUP && optionMouseCaptured.exchange(false))return true;
    if(message==WM_LBUTTONUP && upgradeMouseCaptured.exchange(false))return true;
    if(message==WM_LBUTTONDOWN && !NativeOverride(A::UpgradeVtableRva) && upgradeSkipReady.load() &&
       GetTickCount64()-upgradeSkipStampMs.load()<200) {
        float ux=0,uy=0;
        if(CursorInGameUncached(ux,uy)) {
            const int sx=upgradeSkipX.load(),sy=upgradeSkipY.load(),sw=upgradeSkipW.load(),sh=upgradeSkipH.load();
            if(ux>=sx && ux<sx+sw && uy>=sy && uy<sy+sh) {
                SaveUpgradeSkipPref(!upgradeSkipAnim.load());
                upgradeMouseCaptured.store(true);
                return true;
            }
        }
    }
    if(message==WM_LBUTTONDOWN && !NativeOverride(A::OptionVtableRva) && optionDotsReady.load() &&
       GetTickCount64()-optionDotsStampMs.load()<200) {
        float ox=0,oy=0;
        if(CursorInGameUncached(ox,oy)) {
            const int dx=optionDotsX.load(),dy=optionDotsY.load(),dw=optionDotsW.load(),dh=optionDotsH.load();
            if(ox>=dx && ox<dx+dw && oy>=dy && oy<dy+dh) {
                SetViewRangeDots(!EffectiveViewRangeDots());
                optionMouseCaptured.store(true);
                return true;
            }
        }
    }
    if(ChatNativeOverride())return false;
    if(message==WM_KEYDOWN && !chatImeComposing.load() && GetForegroundWindow()==hWnd) {
        if(wParam==VK_ESCAPE && chatHidden.load() && (chatEditReady.load() || chatHideReady.load())) {
            chatEscapePending.store(true);return true;
        }
        if(wParam=='V' && chatEditReady.load() && (GetAsyncKeyState(VK_CONTROL)&0x8000) &&
           !(GetAsyncKeyState(VK_MENU)&0x8000)) {
            if(!(lParam&(1L<<30)))chatInsertPending.store(-1);
            return true;
        }
    }
    if(message==WM_CHAR && wParam==22 && chatEditReady.load() &&
       (GetAsyncKeyState(VK_CONTROL)&0x8000))return true;
    if(message==WM_KEYDOWN && wParam==VK_ESCAPE && chatEmotePicker.exchange(false))return true;
    if(message==WM_KEYDOWN && (wParam=='H' || wParam=='h') && !(lParam&(1L<<30)) &&
       (GetAsyncKeyState(VK_CONTROL)&0x8000) && (GetAsyncKeyState(VK_SHIFT)&0x8000) &&
       GetForegroundWindow()==hWnd) {
        chatTogglePending.store(true);return true;
    }
    if(message==WM_LBUTTONUP && chatMouseCaptured.exchange(false))return true;
    if(message==WM_LBUTTONDOWN) {
        float x=0,y=0;if(!CursorInGameUncached(x,y))return false;
        const bool hideHit=!chatHidden.load() && chatHideReady.load() &&
            x>=chatHideX.load() && x<chatHideX.load()+16 && y>=chatHideY.load() && y<chatHideY.load()+16;
        const bool restoreHit=chatHidden.load() && !chatEditReady.load() && !chatHideReady.load() &&
            x>=chatRestoreX.load() && x<chatRestoreX.load()+ChatLauncherSize &&
            y>=chatRestoreY.load() && y<chatRestoreY.load()+ChatLauncherSize;
        if(hideHit || restoreHit){chatMouseCaptured.store(true);chatTogglePending.store(true);return true;}
        if(ChatEmoteUiActive()) {
            const int px=chatEmoteX.load(),py=chatEmoteY.load();
            constexpr int trig=UI::ChatEmotes::TriggerSize;
            if(x>=px && x<px+trig && y>=py && y<py+trig) {
                chatEmotePicker.store(!chatEmotePicker.load());
                chatMouseCaptured.store(true);
                return true;
            }
            if(chatEmotePicker.exchange(false)) {
                constexpr int cols=UI::ChatEmotes::Columns;
                constexpr int rows=UI::ChatEmotes::Rows;
                constexpr int cell=UI::ChatEmotes::PickerCell;
                RECT client{};
                const int vw=GetClientRect(g_hGameWindow,&client)?client.right:0;
                const int vh=client.bottom;
                int left=0,top=0;
                ChatEmotePickerOrigin(px,py,vw,vh,left,top);
                if(x>=left && x<left+cols*cell && y>=top && y<top+rows*cell) {
                    chatInsertPending.store(1+static_cast<int>(x-left)/cell+cols*(static_cast<int>(y-top)/cell));
                    chatMouseCaptured.store(true);
                    return true;
                }
            }
        }
    }
    if(message!=WM_KEYDOWN || (wParam!='C' && wParam!='c') || (lParam&(1L<<30)) ||
       !(GetAsyncKeyState(VK_CONTROL)&0x8000) ||
       !chatBoardReady.load() || chatInputFocused.load())return false;
    float x=0,y=0;if(!CursorInGameUncached(x,y))return false;
    const int bx=chatBoardX.load(),by=chatBoardY.load(),bw=chatBoardW.load(),bh=chatBoardH.load();
    if(x<bx || x>=bx+bw || y<by || y>=by+bh)return false;
    chatCopyX.store(static_cast<int>(x));chatCopyY.store(static_cast<int>(y));chatCopyPending.store(true);
    return true;
}
void RecreateWindowChrome::Shutdown() {
    requested.store(false);
    if (!ownerThread || ownerThread == GetCurrentThreadId()) RestoreEventHubPosition();
    chatCompactEmoteReady.store(false);chatEmotePicker.store(false);
    optionDotsReady.store(false);optionMouseCaptured.store(false);
    if(radarLayout.owner && (!ownerThread || ownerThread==GetCurrentThreadId()))RestoreRadarLayout(radarLayout.owner);
    RemoveRadarMarkerHook();
    if(viewRangeHooksInstalled)RemoveViewRangeHooks();
    if(chatEmotesInstalled) {
        MH_RemoveHook(reinterpret_cast<void*>(base+ChatBoardRva));
        MH_RemoveHook(reinterpret_cast<void*>(base+ChatRowRva));
        for(auto offset:{uintptr_t(0x21bef7),uintptr_t(0x21bfc5),uintptr_t(0x4ce04)}) {
            const uintptr_t address=base+offset;
            const uintptr_t hook=offset==0x4ce04?reinterpret_cast<uintptr_t>(&HookCharacterChatText):reinterpret_cast<uintptr_t>(&HookChatText);
            if(Read<uint8_t>(address)!=0xe8 || address+5+Read<int32_t>(address+1)!=hook)continue;
            DWORD old=0;
            if(VirtualProtect(reinterpret_cast<void*>(address),5,PAGE_EXECUTE_READWRITE,&old)) {
                *reinterpret_cast<int32_t*>(address+1)=static_cast<int32_t>(base+(offset==0x4ce04?0x4AE690:ChatTextRva)-(address+5));
                FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(address),5);
                DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(address),5,old,&ignored);
            }
        }
        chatEmotesInstalled=false;
    }
    PatchCompactChat(false);
    UnpatchSlots();
    OreWindow::Shutdown();
    ReleaseTerrain();
    ReleaseChatEmotes();
}
}
