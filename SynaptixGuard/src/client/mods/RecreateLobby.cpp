#include "core/Globals.h"
#include "core/SafeRead.h"
#include "diagnostics/EngineReferenceProbe.h"
#include "mods/RecreateLobby.h"
#include "addresses/RecreateLobby.h"
#include "ui/RecreateLobby.h"
#include "net/UIConfig.h"
#include "mods/GameCredits.h"
#include "mods/RecreateCharacterSelection.h"
#include "protocol/ModNames.h"
#include "MinHook.h"
#include <atomic>
#include <array>
#include <cstdio>
#include <mutex>
#include <cstring>

namespace Mods {
namespace {
namespace A = Addresses::RecreateLobby;
using InitFn = int(__thiscall*)(void*);
using TickFn = BOOL(__thiscall*)(void*);
using EventFn = void(__thiscall*)(void*,const void*);
using StateFn = void*(__thiscall*)(void*,short);
using DrawFn = int(__thiscall*)(void*,uint32_t,int);
using ClipFn = int(__thiscall*)(void*,const int*,int);
using TitleFn = int(__cdecl*)(int,int,int,int,int,void*);
using PlainFn = int(__thiscall*)(void*,int);
using DestroyFn = void(__thiscall*)(void*);
InitFn originalInit = nullptr; TickFn originalTick = nullptr; EventFn originalEvent = nullptr;
StateFn originalState = nullptr; DrawFn originalDraw = nullptr; ClipFn originalClip = nullptr;
TitleFn originalTitle = nullptr; DestroyFn originalDestroy = nullptr; PlainFn originalPlain = nullptr;
uintptr_t base = 0;
std::atomic<bool> requested{true}, device{false}, hooksReady{false}, postResetWatch{false};
std::atomic<unsigned> width{0},height{0};
RecreateLobby::LifecycleEpochs epochs;
DWORD ownerThread = 0;
bool valid = false, active = false, fault = false, suppressed = false, released = false;
bool returningFromGameplay = false;
unsigned committedEpoch = 0, generation = 0, acknowledgedInputEpoch = 0;
ULONGLONG activatedAt = 0;
RecreateLobby::PressLease press;
RecreateLobby::RearmGate rearm;
RecreateLobby::RoutingGate routing;
UI::RecreateLobby::Presentation presentation;
UIConfigProtocol::LobbyText content;
struct Saved { UI::RecreateLobby::Rect rect; uintptr_t observer = 0; };
std::array<Saved,3> saved{};
std::mutex probeMutex;
unsigned records = 0;
void Probe(const char* kind, uintptr_t receiver, unsigned value = 0) {
    (void)kind; (void)receiver; (void)value;
    return;
    // Deliberately bounded, dedicated diagnostics for the forwarding-only test build.
    std::lock_guard<std::mutex> lock(probeMutex);
    if (records++ >= 512) return;
    char line[256]; const int n = snprintf(line,sizeof(line),"%llu [RecreateLobby] %s receiver=0x%08lX value=%u thread=%lu pid=%lu\r\n",
        GetTickCount64(),kind,static_cast<unsigned long>(receiver),value,GetCurrentThreadId(),GetCurrentProcessId());
    OutputDebugStringA(line);
    if(!g_bEnableLog) return;
    // One handle for the session: reopening per record stalled the first lobby frames.
    static HANDLE file = CreateFileW(L"Synaptix\\RecreateLobby-probe.log",FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE) { DWORD written=0; WriteFile(file,line,static_cast<DWORD>(n>0?n:0),&written,nullptr); }
}
// Hundreds of field reads per frame: the region lookup is cached for the rest of the frame (core/SafeRead.h, FinishFrame advances it).
using SafeRead::Readable;
template<typename T> T Read(uintptr_t address) { T value{}; if(Readable(address,sizeof(T))) memcpy(&value,reinterpret_cast<void*>(address),sizeof(T)); return value; }
uintptr_t Lobby() { return base+A::LobbyRva; }
uintptr_t Button(size_t i) { return Lobby()+412+300*i; }
bool IsLobby(const void* pointer) { return base && reinterpret_cast<uintptr_t>(pointer)==Lobby(); }
int ButtonIndex(const void* pointer) {
    const auto address=reinterpret_cast<uintptr_t>(pointer);
    for(int i=0;i<3;++i) if(address==Button(static_cast<size_t>(i))) return i;
    return -1;
}
bool Owner() {
    const DWORD current=GetCurrentThreadId();
    if(!ownerThread) ownerThread=current;
    if(ownerThread!=current) { if(!fault) Probe("fallback-thread",Lobby()); fault=true; return false; }
    return true;
}
bool NativeInputStorageReady() {
    static const bool ready=[] {
        MEMORY_BASIC_INFORMATION region{};
        const uintptr_t first=base+A::PressedOwnerRva, last=base+A::DoubleClickOwnerRva+sizeof(uintptr_t);
        if(!VirtualQuery(reinterpret_cast<void*>(first),&region,sizeof(region))) return false;
        const DWORD protection=region.Protect&0xFF;
        return region.State==MEM_COMMIT && !(region.Protect&PAGE_GUARD) &&
            (protection==PAGE_READWRITE || protection==PAGE_EXECUTE_READWRITE ||
             protection==PAGE_WRITECOPY || protection==PAGE_EXECUTE_WRITECOPY) &&
            last<=reinterpret_cast<uintptr_t>(region.BaseAddress)+region.RegionSize;
    }();
    return ready;
}
bool Identify() {
    if(!NativeInputStorageReady() || !Readable(Lobby(),1424) || Read<uintptr_t>(Lobby())!=base+A::PrimaryVtableRva ||
        Read<uintptr_t>(Lobby()+128)!=base+A::MouseVtableRva) return false;
    for(size_t i=0;i<3;++i) if(Read<uintptr_t>(Button(i))!=base+A::ButtonVtableRva) return false;
    return true;
}
void Capture() {
    if(!Identify()) return;
    for(size_t i=0;i<3;++i) {
        const uintptr_t b=Button(i);
        saved[i].rect={Read<int>(b+4),Read<int>(b+8),Read<int>(b+12),Read<int>(b+16)};
        saved[i].observer=Read<uintptr_t>(b+60);
        if(saved[i].rect.w<=0 || saved[i].rect.h<=0 || saved[i].observer!=Lobby()+128) return;
        Probe("button-identity",b,Read<unsigned short>(b+36));
    }
    valid=true; Probe("identity-ready",Lobby());
}
void SetRect(uintptr_t b,const UI::RecreateLobby::Rect& r) {
    using Set = void(__thiscall*)(void*,int,int);
    auto table=Read<uintptr_t>(b);
    reinterpret_cast<Set>(Read<uintptr_t>(table+12))(reinterpret_cast<void*>(b),r.w,r.h);
    reinterpret_cast<Set>(Read<uintptr_t>(table+4))(reinterpret_cast<void*>(b),r.x,r.y);
}
void BindObservers(bool detach) {
    for(size_t i=0;i<3;++i) {
        const uintptr_t b=Button(i);
        using Bind=void*(__thiscall*)(void*,uintptr_t);
        reinterpret_cast<Bind>(base+0x1E8850)(reinterpret_cast<void*>(b),detach?0:saved[i].observer);
    }
}
bool NativePressClean() {
    if(ButtonIndex(reinterpret_cast<void*>(Read<uintptr_t>(base+A::PressedOwnerRva)))>=0) return false;
    for(size_t i=0;i<3;++i) if(Read<unsigned short>(Button(i)+36)&2) return false;
    return true;
}
void Cancel(bool detach) {
    press.Cancel(); released=false; rearm.Reset();
    // Clearing only button flags strands sub_5FFD40's owner: another control
    // releases that owner only while its pressed bit is still set. Scope both
    // ownership resets to the exact three lobby buttons, never another window.
    for(const auto rva : {A::PressedOwnerRva,A::DoubleClickOwnerRva}) {
        if(Readable(base+rva,sizeof(uintptr_t))) {
            auto& owner=*reinterpret_cast<uintptr_t*>(base+rva);
            if(RecreateLobby::ReleaseOwnedPress(owner,Button(0))) Probe("cancel-native-owner",base+rva);
        }
    }
    for(size_t i=0;i<3;++i) {
        const uintptr_t b=Button(i);
        originalState(reinterpret_cast<void*>(b),static_cast<short>(Read<unsigned short>(b+36)&~3));
    }
    BindObservers(detach);
}
void Restore() {
    if(!active || !valid || !Identify()) { active=false; return; }
    Cancel(false);
    for(size_t i=0;i<3;++i) SetRect(Button(i),saved[i].rect);
    active=false; suppressed=false; Probe("ownership-native",Lobby(),generation);
}
bool LobbyVisible(int state) {
    return state==9 && Read<int>(Lobby()+40)!=0 && !GameCredits::IsOpen();
}
bool Visible() {
    return valid && Identify() && LobbyVisible(Read<int>(base+0xBEF950));
}
bool Dimensions() {
    RECT client{}; if(!g_hGameWindow || !GetClientRect(g_hGameWindow,&client)) return false;
    return width.load()>0 && height.load()>0 && client.right==static_cast<LONG>(width.load()) && client.bottom==static_cast<LONG>(height.load()) &&
        Read<int>(Lobby()+12)==static_cast<int>(width.load()) && Read<int>(Lobby()+16)==static_cast<int>(height.load());
}
void SyncRootBounds() {
    if(!valid || !Identify() || !device.load() || !hooksReady.load()) return;
    RECT client{};
    if(!g_hGameWindow || !GetClientRect(g_hGameWindow,&client)) return;
    const unsigned curW=width.load(), curH=height.load();
    if(curW==0 || curH==0) return;
    if(client.right!=static_cast<LONG>(curW) || client.bottom!=static_cast<LONG>(curH)) return;
    if(Read<int>(Lobby()+12)==static_cast<int>(curW) && Read<int>(Lobby()+16)==static_cast<int>(curH)) return;
    const uintptr_t table=Read<uintptr_t>(Lobby());
    if(table!=base+A::PrimaryVtableRva) return;
    const uintptr_t setSize=Read<uintptr_t>(table+12);
    if(!setSize || !Readable(setSize,1)) return;
    // CGUILobbyMenu::vtable[3] (+12 = sub_632210): updates +12/+16 and hit bounds (+280..292) when Reset skips UI root resize.
    using SetSizeFn=void(__thiscall*)(void*,int,int);
    reinterpret_cast<SetSizeFn>(setSize)(reinterpret_cast<void*>(Lobby()),static_cast<int>(curW),static_cast<int>(curH));
}
bool NativeGuardClear() {
    using App = void*(__cdecl*)(); using Guard=BOOL(__thiscall*)(void*);
    return reinterpret_cast<Guard>(base+0x12C090)(reinterpret_cast<App>(base+0xF1830)())==FALSE;
}
unsigned InputBlockedReasons() {
    unsigned mask = 0;
    if (!active) mask |= 1;
    if (fault) mask |= 2;
    if (!routing.Ready()) mask |= 4;
    if (!requested.load()) mask |= 8;
    if (!device.load()) mask |= 16;
    if (committedEpoch != epochs.Layout()) mask |= 32;
    if (acknowledgedInputEpoch != epochs.Input()) mask |= 64;
    if (!Visible()) mask |= 128;
    if (!Dimensions()) mask |= 256;
    if (GetForegroundWindow() != g_hGameWindow) mask |= 512;
    // Buttons stay inert while the intro still hides them; the timeout keeps input alive if presentation stalls.
    if(!UI::RecreateLobby::ControlsRevealed(generation) && GetTickCount64()-activatedAt<10000) mask |= 1024;
    if (!NativeGuardClear()) mask |= 2048;
    return mask;
}
bool InputEligible() { return InputBlockedReasons() == 0; }
// Separate from the render probe budget: clicks may occur long after startup.
void InputDiagnostic(const char* stage, uintptr_t sender, unsigned reasons, unsigned extra = 0) {
    (void)stage; (void)sender; (void)reasons; (void)extra;
}
void ObservePostResetGate(int state, bool routingReady, bool prepareTried, bool prepareOk) {
    static unsigned resetBudget = 0, lastMask = ~0u;
    if (postResetWatch.exchange(false)) {
        resetBudget = 8;
        lastMask = ~0u;
    }
    if (resetBudget == 0 || state != 9 || !Diagnostics::EngineReference::IsCaptureActive()) return;
    const bool idOk = Identify(), dimsOk = Dimensions(), visOk = LobbyVisible(state);
    const unsigned curW = width.load(), curH = height.load();
    const bool calcOk = UI::RecreateLobby::CalculateLayout(static_cast<int>(curW), static_cast<int>(curH)).valid;
    const bool fontsOk = UI::RecreateLobby::Ready();
    const unsigned gateMask =
        (valid ? 1u : 0u) | (idOk ? 2u : 0u) | (dimsOk ? 4u : 0u) | (hooksReady.load() ? 8u : 0u) |
        (device.load() ? 16u : 0u) | (requested.load() ? 32u : 0u) | (fault ? 64u : 0u) |
        (visOk ? 128u : 0u) | (routingReady ? 256u : 0u) | (calcOk ? 512u : 0u) |
        (fontsOk ? 1024u : 0u) | (active ? 2048u : 0u) | (prepareTried ? 4096u : 0u) |
        (prepareOk ? 8192u : 0u);
    if (gateMask == lastMask && !active) return;
    lastMask = gateMask;
    --resetBudget;
    RECT client{};
    if (!g_hGameWindow || !GetClientRect(g_hGameWindow, &client)) client = {};
    Diagnostics::EngineReference::LogFormatted(
        "lobby-post-reset mask=0x%X active=%u valid=%u id=%u dims=%u dev=%u hooks=%u req=%u fault=%u vis=%u routing=%u samples=%u layout=%u fonts=%u prep=%u/%u client=%ldx%ld bb=%ux%u root=%dx%d gen=%u epochs=%u/%u/%u",
        gateMask, active ? 1u : 0u, valid ? 1u : 0u, idOk ? 1u : 0u, dimsOk ? 1u : 0u,
        device.load() ? 1u : 0u, hooksReady.load() ? 1u : 0u, requested.load() ? 1u : 0u,
        fault ? 1u : 0u, visOk ? 1u : 0u, routingReady ? 1u : 0u, routing.Samples(),
        calcOk ? 1u : 0u, fontsOk ? 1u : 0u, prepareTried ? 1u : 0u, prepareOk ? 1u : 0u,
        client.right, client.bottom, curW, curH, Read<int>(Lobby() + 12), Read<int>(Lobby() + 16),
        generation, committedEpoch, epochs.Layout(), epochs.Input());
    if (active) resetBudget = 0;
}
int __fastcall HookInit(void* self,void*) {
    const int result=originalInit(self);
    if(IsLobby(self)) { Probe("init",reinterpret_cast<uintptr_t>(self)); if(Owner()) {valid=false;Capture();} }
    return result;
}
BOOL __fastcall HookTick(void* self,void*) {
    // Skip lobby overlay state checks completely while in active gameplay (CMainApp+619436 == CGP_MainGame).
    if(base && Read<uint8_t>(base+0x0249BA2Cu)==3u) {
        return originalTick ? originalTick(self) : TRUE;
    }
    if(IsLobby(self) && Owner()) {
        const int state=Read<int>(base+0xBEF950);
        static unsigned ticks=0; if(state==9 && ticks++<16) {
            Probe("update",Lobby(),ticks);
            Probe("native-size",static_cast<uintptr_t>(Read<int>(Lobby()+12)),static_cast<unsigned>(Read<int>(Lobby()+16)));
        }
        if(!valid) Capture();
        SyncRootBounds();
        const bool layoutReady = valid && Identify() && Dimensions() && hooksReady.load() && device.load();
        const bool frameEligible = layoutReady && LobbyVisible(state);
        const bool routingReady = routing.Ready();
        bool prepareTried = false, prepareOk = false;
        routing.Begin(frameEligible);
        if constexpr(A::NativeRoutingReviewed) {
            // Credits can close during EndScene with the mouse still held. Keep the verified layout
            // so the next native draw is suppressed even before routing and input rearm.
            if(active && (!RecreateLobby::CanRetainLayout(state,layoutReady) || !requested.load() || committedEpoch!=epochs.Layout())) Restore();
            if(!active && !fault && routingReady && requested.load() && frameEligible &&
                !(GetAsyncKeyState(VK_LBUTTON)&0x8000)) {
                const auto layout=UI::RecreateLobby::CalculateLayout(static_cast<int>(width.load()),static_cast<int>(height.load()));
                prepareTried = true;
                prepareOk = UI::RecreateLobby::Prepare(layout,content);
                if(prepareOk) {
                    Cancel(false); presentation.layout=layout;
                    for(size_t i=0;i<3;++i) SetRect(Button(i),layout.buttons[i]);
                    committedEpoch=epochs.Layout(); ++generation; active=true; Probe("ownership-custom",Lobby(),generation);
                    presentation.generation=generation; activatedAt=GetTickCount64();
                }
            }
            ObservePostResetGate(state, routingReady, prepareTried, prepareOk);
            if(active && acknowledgedInputEpoch!=epochs.Input()) {
                Cancel(true);
                acknowledgedInputEpoch=epochs.Input();
            }
            const unsigned blocked = active ? InputBlockedReasons() : 0;
            static unsigned previousBlocked = ~0u;
            if (active && blocked != previousBlocked) { previousBlocked = blocked; InputDiagnostic("gate", 0, blocked); }
            if(active && blocked) Cancel(true);
            else if(active && !released) BindObservers(true);
        }
    }
    const BOOL result=originalTick(self);
    // Native polling still runs with observers detached and can create a press
    // during the intro. Inspect AFTER that poll, cancel its ownership as well,
    // then require a complete clean update before restoring callbacks.
    if(IsLobby(self) && ownerThread==GetCurrentThreadId() && active && !released) {
        const bool eligible=InputEligible();
        const bool physicalUp=!(GetAsyncKeyState(VK_LBUTTON)&0x8000);
        const bool clean=NativePressClean();
        if(rearm.Observe(eligible,physicalUp,clean)) {
            BindObservers(false); released=true;
            InputDiagnostic("rearmed-v2",Button(0),0);
        } else if(!eligible || !physicalUp || !clean) Cancel(true);
    }
    return result;
}
void* __fastcall HookState(void* self,void*,short flags) {
    const int index=ButtonIndex(self);
    if(index>=0 && valid && Owner()) {
        const auto old=Read<unsigned short>(reinterpret_cast<uintptr_t>(self)+36);
        if((flags&2) && !(old&2)) {
            Probe("pressed-rise",reinterpret_cast<uintptr_t>(self),static_cast<unsigned short>(flags));
            InputDiagnostic("press", reinterpret_cast<uintptr_t>(self), InputBlockedReasons(), static_cast<unsigned short>(flags));
            if(active && released) press.Arm(reinterpret_cast<uintptr_t>(self),generation,epochs.Input(),InputEligible() && !(flags&4));
        }
    }
    return originalState(self,flags);
}
void __fastcall HookEvent(void* self,void*,const void* event) {
    if(base && reinterpret_cast<uintptr_t>(self)==Lobby()+128 && Readable(reinterpret_cast<uintptr_t>(event),8) && Owner()) {
        const auto address=reinterpret_cast<uintptr_t>(event);
        const auto sender=Read<uintptr_t>(address); const auto kind=Read<unsigned short>(address+4);
        const int index=ButtonIndex(reinterpret_cast<void*>(sender));
        if(index>=0) {
            if (kind==1 || kind==3 || kind==4) Probe("event",sender,kind);
            if(active && kind==4) {
                const auto& r=presentation.layout.buttons[static_cast<size_t>(index)];
                // Use the same native cursor source used by native hit testing.
                using Cursor=int(__cdecl*)();
                const int x=reinterpret_cast<Cursor>(base+0x1E58E0)(), y=reinterpret_cast<Cursor>(base+0x1E5900)();
                const bool eligible=InputEligible() && !(Read<unsigned short>(sender+36)&4) &&
                    x>=r.x && y>=r.y && x<r.x+r.w && y<r.y+r.h;
                const bool allow=press.Consume(sender,generation,epochs.Input(),eligible);
                InputDiagnostic(allow ? "click-allowed" : "click-rejected", sender, InputBlockedReasons(), kind);
                if(!allow) return;
            }
        }
    }
    originalEvent(self,event);
}
int __fastcall HookDraw(void* self,void*,uint32_t argument,int mode) {
    if(IsLobby(self) && Owner()) {
        static unsigned draws=0;if(draws++<12)Probe("draw",Lobby(),draws);
        if(active && Visible() && device.load() && committedEpoch==epochs.Layout()) {suppressed=true;return 1;}
    }
    return originalDraw(self,argument,mode);
}
int __fastcall HookClip(void* self,void*,const int* rect,int mode) {
    if(IsLobby(self) && Owner()) {
        static unsigned draws=0;if(draws++<12)Probe("clipped",Lobby(),draws);
        if(active && Visible() && device.load() && committedEpoch==epochs.Layout()) {suppressed=true;return 1;}
    }
    return originalClip(self,rect,mode);
}
int __cdecl HookTitle(int l,int t,int r,int b,int color,void* texture) {
    if(base && texture && reinterpret_cast<uintptr_t>(texture)==Read<uintptr_t>(base+0xBEF998)) {
        routing.Title();
        static unsigned titles=0;if(titles++<12)Probe("title",reinterpret_cast<uintptr_t>(texture),titles);
        if(active && Read<int>(base+0xBEF950)==9 && device.load() && committedEpoch==epochs.Layout()) return 1;
    }
    return originalTitle(l,t,r,b,color,texture);
}
int __fastcall HookPlain(void* self,void*,int argument) {
    if(IsLobby(self) && Owner()) {
        routing.Plain();
        static unsigned draws=0; if(Read<int>(base+0xBEF950)==9 && draws++<16) Probe("plain-draw",Lobby(),draws);
        if(active && Visible() && device.load() && committedEpoch==epochs.Layout()) {
            suppressed=true;
            // Preserve separately owned child/modal windows after suppressing only the menu's ordinary children.
            if(argument) {
                using Children = BOOL(__thiscall*)(void*);
                reinterpret_cast<Children>(base+0x233BD0)(self);
            }
            return 1;
        }
    }
    return originalPlain(self,argument);
}
void __fastcall HookDestroy(void* self,void*) {
    if(IsLobby(self)) {Probe("destroy",Lobby()); valid=false;active=false;press.Cancel();suppressed=false;}
    originalDestroy(self);
}
}
RecreateLobby& RecreateLobby::Get() {static RecreateLobby module;return module;}
const char* RecreateLobby::Name() const {return ModNames::RecreateLobby;}
void RecreateLobby::SetEnabled(bool value) {requested.store(value);IClientMod::SetEnabled(value);InvalidateInput();}
void RecreateLobby::Init() {
    base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    content=Core::Network::UIConfig::Acquire();
    Probe("routing-gated-candidate",base,A::NativeRoutingReviewed?1:0);
    const void* detours[]={reinterpret_cast<void*>(HookInit),reinterpret_cast<void*>(HookTick),reinterpret_cast<void*>(HookEvent),reinterpret_cast<void*>(HookState),
        reinterpret_cast<void*>(HookDraw),reinterpret_cast<void*>(HookClip),reinterpret_cast<void*>(HookTitle),reinterpret_cast<void*>(HookDestroy),reinterpret_cast<void*>(HookPlain)};
    void** originals[]={reinterpret_cast<void**>(&originalInit),reinterpret_cast<void**>(&originalTick),reinterpret_cast<void**>(&originalEvent),reinterpret_cast<void**>(&originalState),
        reinterpret_cast<void**>(&originalDraw),reinterpret_cast<void**>(&originalClip),reinterpret_cast<void**>(&originalTitle),reinterpret_cast<void**>(&originalDestroy),reinterpret_cast<void**>(&originalPlain)};
    for(size_t i=0;i<A::Targets.size();++i) {
        const auto address=base+A::Targets[i].rva;
        if(!Readable(address,16) || memcmp(reinterpret_cast<void*>(address),A::Targets[i].bytes.data(),16)) {
            Probe("fallback-signature",address);fault=true;return;
        }
    }
    size_t created=0;
    for(;created<A::Targets.size();++created) {
        const auto address=base+A::Targets[created].rva;
        const auto status=MH_CreateHook(reinterpret_cast<void*>(address),const_cast<void*>(detours[created]),originals[created]);
        Probe(A::Targets[created].name,address,static_cast<unsigned>(status));
        if(status!=MH_OK) break;
    }
    if(created!=A::Targets.size()) {
        for(size_t i=0;i<created;++i) MH_RemoveHook(reinterpret_cast<void*>(base+A::Targets[i].rva));
        fault=true;return;
    }
    for(size_t i=0;i<A::Targets.size();++i) {
        const auto address=base+A::Targets[i].rva;
        const auto status=MH_EnableHook(reinterpret_cast<void*>(address));Probe("hook-enabled",address,static_cast<unsigned>(status));
        if(status!=MH_OK) { fault=true;return; }
    }
    hooksReady.store(true);
}
void RecreateLobby::Update(int /*state*/) {}
void RecreateLobby::Render(int state) {
    static int observed=-1, coveredState=-1;
    if(state!=observed) { Probe("game-state",static_cast<uintptr_t>(observed),static_cast<unsigned>(state)); observed=state; }
    if(state==20) { returningFromGameplay=true; coveredState=-1; }
    // Native lobby ticks can pause under Credits. Invalidate any armed press
    // before the overlay handles Back or Esc, even if it closes this frame.
    if(active && released && (state==10 || GameCredits::IsOpen()) && acknowledgedInputEpoch==epochs.Input() && Owner()) InvalidateInput();
    if(active && suppressed && Visible() && device.load() && committedEpoch==epochs.Layout() && Owner()) {
        for(size_t i=0;i<3;++i) {
            const auto flags=Read<unsigned short>(Button(i)+36);
            presentation.states[i]=(flags&4)?3:(!(flags&1)?0:((flags&2)?2:1));
        }
        presentation.modal=!NativeGuardClear();
        presentation.hold=RecreateCharacterSelection::IsReturning();
        UI::RecreateLobby::Render(presentation);
        returningFromGameplay=false;
    } else if(A::NativeRoutingReviewed && !active && !fault && requested.load() && hooksReady.load() && device.load()) {
        // 6/7 is the native "Waiting for server response" front end that follows the loading screen and precedes lobby 9.
        // Cover the wait and routing warm-up on first entry and on return from gameplay.
        const bool waiting=state==6 || state==7;
        if((waiting || state==9) && !GameCredits::IsOpen() && Owner()) {
            if(UI::RecreateLobby::Veil(static_cast<int>(width.load()),static_cast<int>(height.load()),waiting,returningFromGameplay) &&
                returningFromGameplay && coveredState!=state) {
                Probe("relog-veil",Lobby(),static_cast<unsigned>(state)); coveredState=state;
            }
        }
    }
}
void RecreateLobby::Shutdown() {requested.store(false);InvalidateInput();}
void RecreateLobby::InvalidateInput() {epochs.FocusLost();}
void RecreateLobby::InvalidateLayout() {epochs.LayoutChanged();}
void RecreateLobby::DeviceReady(bool ready) {device.store(ready);InvalidateLayout();if(ready)postResetWatch.store(true);}
void RecreateLobby::ObserveEndScene(unsigned w,unsigned h) {
    const unsigned oldWidth=width.exchange(w), oldHeight=height.exchange(h);
    if(oldWidth!=w || oldHeight!=h) InvalidateLayout();
    routing.End();
    if(hooksReady.load() && valid && Read<int>(base+0xBEF950)==9) {
        static unsigned samplesLogged=0;
        if(samplesLogged<6) { Probe("routing-frame",Lobby(),routing.Samples()); ++samplesLogged; }
    }
    if(hooksReady.load() && valid && Read<int>(base+0xBEF950)==9) {static unsigned frames=0;if(frames++<16){Probe("end-scene",Lobby(),frames);Probe("backbuffer-size",w,h);}}
}
void RecreateLobby::FinishFrame() {SafeRead::AdvanceFrame();suppressed=false;}
}
