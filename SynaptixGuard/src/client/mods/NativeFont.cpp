#include "core/Globals.h"
#include "core/SafeRead.h"
#include "core/Logger.h"
#include "mods/NativeFont.h"
#include "addresses/NativeFont.h"
#include "protocol/ModNames.h"
#include "MinHook.h"
#include <atomic>
#include <cstring>
#include <cwchar>

namespace Mods {
namespace {
namespace A = Addresses::NativeFont;
using FaceFn = char*(__thiscall*)(void*,const char*);
FaceFn originalFace = nullptr;
uintptr_t base = 0;
std::atomic<bool> enabled{true};
bool installed = false, fontReady = false, legacy = false;
char replacement[] = "Bahnschrift";

bool PrepareFont() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(path,L'\\');
    if (!slash) return false;
    const size_t available = MAX_PATH-static_cast<size_t>(slash+1-path);
    if (wcscpy_s(slash+1,available,L"Synaptix\\native_font_legacy.flag")) return false;
    const DWORD attributes = GetFileAttributesW(path);
    legacy = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    if (legacy) { return false; }
    if (wcscpy_s(slash+1,available,L"Synaptix\\Fonts\\bahnschrift.ttf")) return false;
    // Private to this game process; no system font installation or file replacement.
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) AddFontResourceExW(path,FR_PRIVATE,nullptr);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    HFONT font = CreateFontW(-12,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_TT_ONLY_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Bahnschrift");
    bool exact = false;
    if (font) {
        HGDIOBJ previous = SelectObject(dc,font);
        if (previous && previous != HGDI_ERROR) {
            wchar_t actual[LF_FACESIZE]{};
            exact = GetTextFaceW(dc,LF_FACESIZE,actual) > 0 && _wcsicmp(actual,L"Bahnschrift") == 0;
            SelectObject(dc,previous);
        }
        DeleteObject(font);
    }
    DeleteDC(dc);
    return exact;
}
char* __fastcall HookFace(void* self,void*,const char* source) {
    char original[32]{};
    if (source) for (size_t i=0;i<sizeof(original)-1;++i) {
        if (!SafeRead::Readable(reinterpret_cast<uintptr_t>(source+i),1)) break;
        original[i]=source[i]; if (!source[i]) break;
    }
    unsigned charset = 0;
    if (SafeRead::Readable(base+A::CharsetRva,sizeof(charset))) memcpy(&charset,reinterpret_cast<void*>(base+A::CharsetRva),sizeof(charset));
    const bool use = A::UseReplacement(reinterpret_cast<uintptr_t>(self),base,charset,original,
        enabled.load() && fontReady && !legacy);
    return originalFace(self,use?replacement:source);
}
}
NativeFont& NativeFont::Get() { static NativeFont mod; return mod; }
const char* NativeFont::Name() const { return ModNames::NativeFont; }
void NativeFont::SetEnabled(bool value) { enabled.store(value); IClientMod::SetEnabled(value); }
void NativeFont::Init() {}
void NativeFont::InstallEarly() {
    if (installed) return;
    base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const uintptr_t target=base+A::FaceSetterRva;
    if (!SafeRead::Readable(target,A::FaceSetterBytes.size()) || memcmp(reinterpret_cast<void*>(target),A::FaceSetterBytes.data(),A::FaceSetterBytes.size())) {
        return;
    }
    fontReady=PrepareFont();
    if (!fontReady) return;
    const MH_STATUS create=MH_CreateHook(reinterpret_cast<void*>(target),reinterpret_cast<void*>(&HookFace),reinterpret_cast<void**>(&originalFace));
    if (create!=MH_OK) { return; }
    const MH_STATUS enable=MH_EnableHook(reinterpret_cast<void*>(target));
    if (enable!=MH_OK) { MH_RemoveHook(reinterpret_cast<void*>(target)); originalFace=nullptr; return; }
    installed=true;
}
}
