#include "mods/windows/CGUIChatInputWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIChatInputWindow.h"
#include "addresses/RecreateWindowChrome.h"

namespace Mods { namespace Windows { namespace CGUIChatInputWindow {
namespace A = Addresses::Windows::CGUIChatInputWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIChatInputWindow::Params& out) {
    out = {};
    namespace C = Addresses::RecreateWindowChrome;
    if (!Readable(window, A::InputPointer + sizeof(uintptr_t))) return false;
    const uintptr_t input = Mods::Windows::Read<uintptr_t>(window + A::InputPointer);
    if (!Readable(input, C::Visible + sizeof(int)) ||
        Mods::Windows::Read<uintptr_t>(input) != ctx.base + C::InputVtableRva ||
        !Mods::Windows::Read<int>(input + C::Visible)) return false;
    const uintptr_t table = Mods::Windows::Read<uintptr_t>(input);
    if (Mods::Windows::Read<uintptr_t>(table + 80) != ctx.base + A::InputFocusRva) return false;
    using FocusFn = BOOL(__thiscall*)(void*);
    if (!reinterpret_cast<FocusFn>(ctx.base + A::InputFocusRva)(reinterpret_cast<void*>(input))) return false;
    UI::Windows::Rect rect{};
    if (!ReadRect(window, rect) || rect.w < 80 || rect.w > 1024 ||
        rect.h < 14 || rect.h > 64) return false;
    out.chrome.x = rect.x; out.chrome.y = rect.y;
    out.chrome.w = rect.w; out.chrome.h = rect.h;
    out.chrome.shown = true;
    out.chrome.compact = true;
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIChatInputWindow::Params, &Read,
                            &UI::Windows::CGUIChatInputWindow::DrawBackdrop,
                            &UI::Windows::CGUIChatInputWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIChatInputWindow",
    A::kVtables,
    sizeof(A::kVtables) / sizeof(A::kVtables[0]),
    &Binder::Read,
    &Binder::Backdrop,
    &Binder::Frame,
};
}

const ModuleDescriptor& Descriptor() {
    return kDescriptor;
}

} } }
