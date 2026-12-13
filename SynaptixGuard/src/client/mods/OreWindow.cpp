#include "mods/OreWindow.h"
#include "core/SafeRead.h"
#include "MinHook.h"
#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace Mods { namespace OreWindow {
namespace {
// 4.15 CBoardMgr is an inline global array. Slot 0x31 holds the ore
// board; the board embeds its native window at +12 (sub_48F930).
constexpr uintptr_t ManagerRva = 0x24A0128;
constexpr uintptr_t BoardIndex = 0x31;
constexpr uintptr_t NormalBoardRva = 0x69E0A8;
constexpr uintptr_t RvrBoardRva = 0x69E0CC;
constexpr uintptr_t NormalWindowRva = 0x6B13B4;
constexpr uintptr_t RvrWindowRva = 0x6B14C4;
constexpr uintptr_t NormalShowRva = 0x253D10;
constexpr uintptr_t RvrShowRva = 0x254520;
constexpr uintptr_t HideRva = 0x231A20;
constexpr uintptr_t ProgressVtableRva = 0x6B9C5C;
constexpr uintptr_t ContainerVtableRva = 0x6AD2D4;
constexpr uintptr_t ObjectVtableRva = 0x6ADF04;
constexpr uintptr_t EventRva = 0x302E20, DestroyRva = 0x302370;
constexpr uintptr_t ObjectCtorRva = 0x1FEE40, ObjectDtorRva = 0x1FEF50;
constexpr uintptr_t BindObserverRva = 0x1E8850, RelayoutRva = 0x302B90;
using EventFn = unsigned char(__thiscall*)(void*, void*);
using DestroyFn = void(__thiscall*)(void*);
EventFn originalEvent = nullptr;
DestroyFn originalDestroy = nullptr;
uintptr_t shortcutOwner = 0, shortcut = 0;
bool installed = false;
uintptr_t tooltipSender=0;
ULONGLONG lastProgress=0;
template<class T> T Read(uintptr_t address) {
    T value{};
    if (SafeRead::Readable(address, sizeof(value))) memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}
uintptr_t Find(uintptr_t& base, uintptr_t& show) {
    base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return 0;
    const uintptr_t board = Read<uintptr_t>(base + ManagerRva + (BoardIndex + 1) * sizeof(uintptr_t));
    if (!board || !SafeRead::Readable(board, 12 + 324)) return 0;
    const uintptr_t boardType = Read<uintptr_t>(board), window = board + 12, type = Read<uintptr_t>(window);
    if (boardType == base + NormalBoardRva && type == base + NormalWindowRva) show = base + NormalShowRva;
    else if (boardType == base + RvrBoardRva && type == base + RvrWindowRva) show = base + RvrShowRva;
    else return 0;
    if (Read<uintptr_t>(type + 168) != show || Read<uintptr_t>(type + 172) != base + HideRva) return 0;
    return window;
}
using SetXY = void(__thiscall*)(void*,int,int);
using SetSize = void(__thiscall*)(void*,int,int);
using SetSprite = void*(__thiscall*)(void*,const void*,int);
using ShowObject = void(__thiscall*)(void*,int);
using ChildFn = void(__thiscall*)(void*,void*);
bool Slot(uintptr_t object, unsigned offset, uintptr_t& fn) {
    const uintptr_t table=Read<uintptr_t>(object);fn=Read<uintptr_t>(table+offset);
    return fn && SafeRead::Readable(fn,1);
}
void Detach(uintptr_t owner) {
    if (!shortcut || owner!=shortcutOwner) return;
    const uintptr_t base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),bar=owner+324;
    uintptr_t remove=0;
    if (Read<uintptr_t>(owner)==base+ProgressVtableRva && Read<uintptr_t>(bar)==base+ContainerVtableRva && Slot(bar,136,remove))
        reinterpret_cast<ChildFn>(remove)(reinterpret_cast<void*>(bar),reinterpret_cast<void*>(shortcut));
    reinterpret_cast<void(__thiscall*)(void*)>(base+ObjectDtorRva)(reinterpret_cast<void*>(shortcut));
    HeapFree(GetProcessHeap(),0,reinterpret_cast<void*>(shortcut));
    shortcut=shortcutOwner=tooltipSender=0;lastProgress=0;
}
unsigned char __fastcall HookEvent(void* self,void*,void* event) {
    const uintptr_t ev=reinterpret_cast<uintptr_t>(event),sender=Read<uintptr_t>(ev);
    const unsigned short kind=Read<unsigned short>(ev+4);
    if (shortcut && reinterpret_cast<uintptr_t>(self)==shortcutOwner+128) {
        if(sender==shortcut && kind==1) {Toggle();return 1;}
        const bool nativeIcon=sender>=shortcutOwner+452 && sender<shortcutOwner+452+8*88 && (sender-shortcutOwner-452)%88==0;
        if(kind==5 && (sender==shortcut || nativeIcon) && GetTickCount64()-lastProgress<500 && SafeRead::Readable(sender+20,16)) {
            tooltipSender=sender;return 1;
        }
    }
    return originalEvent(self,event);
}
void __fastcall HookDestroy(void* self,void*) {
    Detach(reinterpret_cast<uintptr_t>(self));originalDestroy(self);
}
}
bool ReadVisible(bool& visible) {
    uintptr_t base = 0, show = 0; const uintptr_t window = Find(base, show);
    if (!window) return false;
    visible = Read<int>(window + 40) != 0;
    return true;
}
bool Toggle() {
    uintptr_t base = 0, show = 0; const uintptr_t window = Find(base, show);
    if (!window) return false;
    const uintptr_t target = Read<int>(window + 40) ? base + HideRva : show;
    using NativeFn = int(__thiscall*)(void*);
    __try { reinterpret_cast<NativeFn>(target)(reinterpret_cast<void*>(window)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}
bool Install() {
    if(installed)return true;
    const uintptr_t base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(!base || Read<uintptr_t>(base+ProgressVtableRva)!=base+0x302330) return false;
    void* const ev=reinterpret_cast<void*>(base+EventRva);void* const destroy=reinterpret_cast<void*>(base+DestroyRva);
    if(MH_CreateHook(ev,&HookEvent,reinterpret_cast<void**>(&originalEvent))!=MH_OK)return false;
    if(MH_CreateHook(destroy,&HookDestroy,reinterpret_cast<void**>(&originalDestroy))!=MH_OK){MH_RemoveHook(ev);return false;}
    if(MH_EnableHook(ev)!=MH_OK){MH_RemoveHook(destroy);MH_RemoveHook(ev);return false;}
    if(MH_EnableHook(destroy)!=MH_OK){MH_DisableHook(ev);MH_RemoveHook(destroy);MH_RemoveHook(ev);return false;}
    installed=true;return true;
}
void Shutdown() {
    if(!installed)return;
    if(shortcutOwner)Detach(shortcutOwner);
    const uintptr_t base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    MH_DisableHook(reinterpret_cast<void*>(base+EventRva));MH_DisableHook(reinterpret_cast<void*>(base+DestroyRva));
    MH_RemoveHook(reinterpret_cast<void*>(base+EventRva));MH_RemoveHook(reinterpret_cast<void*>(base+DestroyRva));
    installed=false;
}
bool EnsureShortcut(void* value) {
    const uintptr_t owner=reinterpret_cast<uintptr_t>(value),base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const uintptr_t bar=owner+324,first=owner+452,close=owner+1248;
    bool oreVisible=false;
    if(!installed || !ReadVisible(oreVisible) || !SafeRead::Readable(owner,2437) || Read<uintptr_t>(owner)!=base+ProgressVtableRva ||
       Read<uintptr_t>(bar)!=base+ContainerVtableRva || Read<uintptr_t>(first)!=base+ObjectVtableRva) return false;
    if(shortcutOwner && shortcutOwner!=owner)return false;
    const int width=Read<int>(first+12),height=Read<int>(first+16),barW=Read<int>(bar+12),barH=Read<int>(bar+16);
    const int closeW=Read<int>(close+12),closeH=Read<int>(close+16),bx=Read<int>(bar+4),by=Read<int>(bar+8);
    if(width<8 || width>32 || height<8 || height>32 || closeW<8 || closeW>32 || closeH<8 || closeH>32 || barW<90 || barW>300 || barH<10 || barH>40)return false;
    const int closeX=Read<int>(close+4),closeY=Read<int>(close+8);
    if(closeX<bx || closeX+closeW>bx+barW+2 || closeY<by-2 || closeY+closeH>by+barH+2)return false;
    uintptr_t setSize=0,setClose=0,add=0;
    if(!Slot(bar,12,setSize)||!Slot(close,4,setClose)||!Slot(bar,124,add))return false;
    if(!shortcut) {
        shortcut=reinterpret_cast<uintptr_t>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,88));if(!shortcut)return false;
        reinterpret_cast<void(__thiscall*)(void*)>(base+ObjectCtorRva)(reinterpret_cast<void*>(shortcut));
        if(Read<uintptr_t>(shortcut)!=base+ObjectVtableRva){HeapFree(GetProcessHeap(),0,reinterpret_cast<void*>(shortcut));shortcut=0;return false;}
        memcpy(reinterpret_cast<void*>(shortcut+48),reinterpret_cast<const void*>(first+48),8);
        // 4.15 journal.spr group 2: frame 7 (#19_17x17) is 'O' (Ore Remaining);
        // native QuestProgress slot 6 (Battle) originally takes frame 7 instead of frame 8 ('B').
        const uint16_t frame=7;
        memcpy(reinterpret_cast<void*>(shortcut+52),&frame,sizeof(frame));
        reinterpret_cast<void(__thiscall*)(void*,const char*)>(base+0x1FF060)(reinterpret_cast<void*>(shortcut),"Ore Remaining");
        uintptr_t size=0,show=0;
        if(!Slot(shortcut,12,size)||!Slot(shortcut,48,show)){reinterpret_cast<void(__thiscall*)(void*)>(base+ObjectDtorRva)(reinterpret_cast<void*>(shortcut));HeapFree(GetProcessHeap(),0,reinterpret_cast<void*>(shortcut));shortcut=0;return false;}
        reinterpret_cast<SetSize>(size)(reinterpret_cast<void*>(shortcut),width,height);
        reinterpret_cast<void(__thiscall*)(void*,void*)>(base+BindObserverRva)(reinterpret_cast<void*>(shortcut),reinterpret_cast<void*>(owner+128));
        reinterpret_cast<ShowObject>(show)(reinterpret_cast<void*>(shortcut),1);
        shortcutOwner=owner;
        reinterpret_cast<ChildFn>(add)(reinterpret_cast<void*>(bar),reinterpret_cast<void*>(shortcut));
    }
    const uintptr_t battle=owner+452+6*88;
    if(SafeRead::Readable(battle,60) && Read<uintptr_t>(battle)==base+ObjectVtableRva &&
       Read<uint8_t>(battle+48)==35 && Read<uint16_t>(battle+50)==2 && Read<uint16_t>(battle+52)==7) {
        uintptr_t setBattleSprite=0;
        if(Slot(battle,20,setBattleSprite)) {
            uint8_t spriteInfo[8]{};
            memcpy(spriteInfo,reinterpret_cast<const void*>(battle+48),sizeof(spriteInfo));
            const uint16_t battleFrame=8; // #20_17x17 ('B')
            memcpy(spriteInfo+4,&battleFrame,sizeof(battleFrame));
            reinterpret_cast<SetSprite>(setBattleSprite)(reinterpret_cast<void*>(battle),spriteInfo,1);
        }
    }
    int right=-32768,iconY=by,count=0;
    const uintptr_t head=Read<uintptr_t>(bar+92);const unsigned n=Read<unsigned>(bar+96);
    if(!head || n>256)return false;
    uintptr_t node=Read<uintptr_t>(head);
    for(unsigned i=0;i<n && node && node!=head;++i,node=Read<uintptr_t>(node)) {
        const uintptr_t child=Read<uintptr_t>(node+8);
        if(child>=owner+452 && child<owner+452+8*88 && (child-owner-452)%88==0 &&
           Read<uintptr_t>(child)==base+ObjectVtableRva && Read<int>(child+40)) {
            const int x=Read<int>(child+4),y=Read<int>(child+8),w=Read<int>(child+12);
            if(w>=8 && w<=32 && x>=bx && x+w<=bx+barW+2){if(x+w>right){right=x+w;iconY=y;}++count;}
        }
    }
    if(count<6)return false;
    const int sx=Read<int>(shortcut+4),sy=Read<int>(shortcut+8),cx=Read<int>(close+4),cy=Read<int>(close+8),pitch=width+1;
    // The native relayout can rebuild the bar after an active quest changes.
    // A matching adjacent slot means our extension is already accounted for.
    const int wanted=right+1;
    if(sx!=wanted || sy!=iconY || cx<wanted+pitch) {
        uintptr_t setIcon=0;if(!Slot(shortcut,4,setIcon))return false;
        if(cx<bx || cx+closeW>bx+barW+2 || cy<by-2 || cy+closeH>by+barH+2)return false;
        const bool needsRoom=cx<wanted+pitch;
        if(needsRoom)reinterpret_cast<SetSize>(setSize)(reinterpret_cast<void*>(bar),barW+pitch,barH);
        reinterpret_cast<SetXY>(setIcon)(reinterpret_cast<void*>(shortcut),wanted,iconY);
        if(needsRoom){reinterpret_cast<SetXY>(setClose)(reinterpret_cast<void*>(close),cx+pitch,cy);
            reinterpret_cast<void(__thiscall*)(void*)>(base+RelayoutRva)(reinterpret_cast<void*>(owner));}
    }
    return true;
}
bool ShortcutRect(float& x,float& y,float& w,float& h,bool& hover) {
    if(!shortcut || !shortcutOwner || !SafeRead::Readable(shortcut,60))return false;
    x=static_cast<float>(Read<int>(shortcut+4));y=static_cast<float>(Read<int>(shortcut+8));
    w=static_cast<float>(Read<int>(shortcut+12));h=static_cast<float>(Read<int>(shortcut+16));hover=(Read<unsigned short>(shortcut+36)&1)!=0;
    return w>=8 && w<=32 && h>=8 && h<=32;
}
uintptr_t ShortcutObject() {
    return shortcut;
}
void NoteProgress(){lastProgress=GetTickCount64();}
void ClearTooltip(){tooltipSender=0;}
bool Tooltip(char (&label)[16],float& x,float& y,float& w,float& h) {
    if(!tooltipSender || !shortcutOwner || GetTickCount64()-lastProgress>500 || !SafeRead::Readable(tooltipSender,60) || !Read<int>(shortcutOwner+40) || !Read<int>(tooltipSender+40))return false;
    x=static_cast<float>(Read<int>(tooltipSender+4));y=static_cast<float>(Read<int>(tooltipSender+8));w=static_cast<float>(Read<int>(tooltipSender+12));h=static_cast<float>(Read<int>(tooltipSender+16));
    if(w<8 || w>32 || h<8 || h>32)return false;
    memcpy(label,reinterpret_cast<const void*>(tooltipSender+20),15);label[15]=0;
    return label[0]!=0;
}
} }
