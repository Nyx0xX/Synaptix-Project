#include "app/Window.h"

#include <windows.h>

#include <format>

namespace synaptix::app
{
namespace
{
constexpr wchar_t kWindowClassName[] = L"SynaptixClientWindow";
constexpr DWORD kWindowedStyle = WS_OVERLAPPEDWINDOW;

DWORD ErrorCode() noexcept
{
    return GetLastError();
}

bool RegisterWindowClass(WNDPROC procedure)
{
    WNDCLASSEXW windowClass{};
    if (GetClassInfoExW(GetModuleHandleW(nullptr), kWindowClassName, &windowClass) != 0)
    {
        return true;
    }
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_OWNDC;
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClassName;
    return RegisterClassExW(&windowClass) != 0;
}
} // namespace

struct Window::Impl
{
    HWND handle = nullptr;
    std::uint32_t clientWidth = 0;
    std::uint32_t clientHeight = 0;
    bool minimized = false;
    bool focused = false;
    bool resized = false;
    bool closed = false;
    bool hidden = false;
    bool borderless = false;
    bool escapeClosesWindow = true;
    std::int32_t cursorX = 0;
    std::int32_t cursorY = 0;
    std::vector<InputEvent> inputQueue;
    WINDOWPLACEMENT savedPlacement{};

    void PushInput(const InputEvent& ev)
    {
        constexpr std::size_t kMaxQueuedInputEvents = 256;
        if (inputQueue.size() >= kMaxQueuedInputEvents)
        {
            inputQueue.erase(inputQueue.begin());
        }
        inputQueue.push_back(ev);
    }

    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        Window* self = nullptr;
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            self = static_cast<Window*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self != nullptr)
            {
                self->impl_->handle = window;
            }
        }
        else
        {
            self = reinterpret_cast<Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        }
        if (self == nullptr || self->impl_ == nullptr)
        {
            return DefWindowProcW(window, message, wParam, lParam);
        }
        return self->impl_->Handle(*self, window, message, wParam, lParam);
    }

    LRESULT Handle(Window& owner, HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED)
            {
                minimized = true;
            }
            else
            {
                minimized = false;
                const std::uint32_t width = LOWORD(lParam);
                const std::uint32_t height = HIWORD(lParam);
                if (width != clientWidth || height != clientHeight)
                {
                    clientWidth = width;
                    clientHeight = height;
                    resized = true;
                }
            }
            return 0;
        case WM_SETFOCUS:
            focused = true;
            return 0;
        case WM_KILLFOCUS:
            focused = false;
            return 0;
        case WM_ACTIVATEAPP:
            focused = (wParam != FALSE);
            PushInput(InputEvent{InputEventKind::ActivateApp, 0u, cursorX, cursorY, 0, focused});
            return 0;
        case WM_KEYDOWN:
            PushInput(InputEvent{InputEventKind::KeyDown, static_cast<std::uint32_t>(wParam), cursorX, cursorY, 0, true});
            if (wParam == VK_ESCAPE && escapeClosesWindow)
            {
                PostMessageW(window, WM_CLOSE, 0, 0);
                return 0;
            }
            if (wParam == VK_F11)
            {
                owner.SetBorderless(!borderless);
                return 0;
            }
            break;
        case WM_KEYUP:
            PushInput(InputEvent{InputEventKind::KeyUp, static_cast<std::uint32_t>(wParam), cursorX, cursorY, 0, false});
            return 0;
        case WM_CHAR:
        case WM_IME_CHAR:
            PushInput(InputEvent{InputEventKind::CharUtf16, static_cast<std::uint32_t>(wParam), cursorX, cursorY, 0, true});
            return 0;
        case WM_MOUSEMOVE:
            cursorX = static_cast<std::int32_t>(static_cast<short>(LOWORD(lParam)));
            cursorY = static_cast<std::int32_t>(static_cast<short>(HIWORD(lParam)));
            PushInput(InputEvent{InputEventKind::MouseMove, 0u, cursorX, cursorY, 0, true});
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        {
            cursorX = static_cast<std::int32_t>(static_cast<short>(LOWORD(lParam)));
            cursorY = static_cast<std::int32_t>(static_cast<short>(HIWORD(lParam)));
            const std::uint32_t btn = (message == WM_LBUTTONDOWN) ? 0u : (message == WM_RBUTTONDOWN ? 1u : 2u);
            PushInput(InputEvent{InputEventKind::MouseButtonDown, btn, cursorX, cursorY, 0, true});
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        {
            cursorX = static_cast<std::int32_t>(static_cast<short>(LOWORD(lParam)));
            cursorY = static_cast<std::int32_t>(static_cast<short>(HIWORD(lParam)));
            const std::uint32_t btn = (message == WM_LBUTTONUP) ? 0u : (message == WM_RBUTTONUP ? 1u : 2u);
            PushInput(InputEvent{InputEventKind::MouseButtonUp, btn, cursorX, cursorY, 0, false});
            return 0;
        }
        case WM_MOUSEWHEEL:
            PushInput(InputEvent{InputEventKind::MouseWheel, 0u, cursorX, cursorY,
                                 static_cast<std::int32_t>(static_cast<short>(HIWORD(wParam))), true});
            return 0;
        case WM_SYSKEYDOWN:
            if (wParam == VK_RETURN && (lParam & (1 << 29)) != 0)
            {
                owner.SetBorderless(!borderless);
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_DESTROY:
            closed = true;
            handle = nullptr;
            return 0;
        default:
            break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

Window::Window() : impl_(std::make_unique<Impl>()) {}

Window::~Window()
{
    if (impl_ != nullptr && impl_->handle != nullptr)
    {
        SetWindowLongPtrW(impl_->handle, GWLP_USERDATA, 0);
        DestroyWindow(impl_->handle);
    }
}

core::Result<std::unique_ptr<Window>> Window::Create(const WindowDesc& desc)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (desc.clientWidth == 0 || desc.clientHeight == 0)
    {
        return core::MakeError("window client size must be non-zero");
    }
    if (!RegisterWindowClass(&Impl::Procedure))
    {
        return core::MakeError(std::format("RegisterClassExW failed (Win32 error {})", ErrorCode()));
    }

    std::unique_ptr<Window> window(new Window());
    window->impl_->hidden = desc.hidden;
    window->impl_->escapeClosesWindow = desc.escapeClosesWindow;

    const UINT dpi = GetDpiForSystem();
    RECT rect = {0, 0, static_cast<LONG>(desc.clientWidth), static_cast<LONG>(desc.clientHeight)};
    AdjustWindowRectExForDpi(&rect, kWindowedStyle, FALSE, 0, dpi);
    const HWND handle = CreateWindowExW(0, kWindowClassName, desc.title.c_str(), kWindowedStyle, CW_USEDEFAULT,
                                        CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top, nullptr,
                                        nullptr, GetModuleHandleW(nullptr), window.get());
    if (handle == nullptr)
    {
        return core::MakeError(std::format("CreateWindowExW failed (Win32 error {})", ErrorCode()));
    }
    window->impl_->handle = handle;

    RECT client{};
    GetClientRect(handle, &client);
    window->impl_->clientWidth = static_cast<std::uint32_t>(client.right - client.left);
    window->impl_->clientHeight = static_cast<std::uint32_t>(client.bottom - client.top);
    window->impl_->resized = false;

    if (!desc.hidden)
    {
        ShowWindow(handle, SW_SHOWNORMAL);
        UpdateWindow(handle);
        window->impl_->focused = GetForegroundWindow() == handle;
    }
    if (desc.borderless)
    {
        window->SetBorderless(true);
    }
    return window;
}

bool Window::PumpMessages()
{
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return !impl_->closed;
}

void* Window::NativeHandle() const noexcept
{
    return impl_->handle;
}

std::uint32_t Window::ClientWidth() const noexcept
{
    return impl_->clientWidth;
}

std::uint32_t Window::ClientHeight() const noexcept
{
    return impl_->clientHeight;
}

bool Window::IsMinimized() const noexcept
{
    return impl_->minimized;
}

bool Window::HasFocus() const noexcept
{
    return impl_->focused;
}

bool Window::ConsumeResized() noexcept
{
    const bool value = impl_->resized;
    impl_->resized = false;
    return value;
}

bool Window::IsBorderless() const noexcept
{
    return impl_->borderless;
}

void Window::DrainInputEvents(std::vector<InputEvent>& out) noexcept
{
    out.insert(out.end(), impl_->inputQueue.begin(), impl_->inputQueue.end());
    impl_->inputQueue.clear();
}

std::int32_t Window::CursorX() const noexcept
{
    return impl_->cursorX;
}

std::int32_t Window::CursorY() const noexcept
{
    return impl_->cursorY;
}

void Window::SetBorderless(bool borderless)
{
    Impl& state = *impl_;
    if (state.handle == nullptr || borderless == state.borderless)
    {
        return;
    }
    const DWORD visible = (GetWindowLongW(state.handle, GWL_STYLE) & WS_VISIBLE);
    if (borderless)
    {
        state.savedPlacement.length = sizeof(state.savedPlacement);
        GetWindowPlacement(state.handle, &state.savedPlacement);
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromWindow(state.handle, MONITOR_DEFAULTTONEAREST), &monitor);
        state.borderless = true;
        SetWindowLongW(state.handle, GWL_STYLE, static_cast<LONG>(WS_POPUP | visible));
        SetWindowPos(state.handle, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
                     monitor.rcMonitor.right - monitor.rcMonitor.left, monitor.rcMonitor.bottom - monitor.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
    }
    else
    {
        state.borderless = false;
        SetWindowLongW(state.handle, GWL_STYLE, static_cast<LONG>(kWindowedStyle | visible));
        SetWindowPlacement(state.handle, &state.savedPlacement);
        SetWindowPos(state.handle, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
    }
}

void Window::SetClientSize(std::uint32_t width, std::uint32_t height)
{
    Impl& state = *impl_;
    if (state.handle == nullptr || width == 0 || height == 0 || state.borderless)
    {
        return;
    }
    RECT rect = {0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    AdjustWindowRectExForDpi(&rect, kWindowedStyle, FALSE, 0, GetDpiForWindow(state.handle));
    SetWindowPos(state.handle, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void Window::Minimize()
{
    Impl& state = *impl_;
    if (state.handle == nullptr)
    {
        return;
    }
    if (state.hidden)
    {
        state.minimized = true;
        return;
    }
    ShowWindow(state.handle, SW_MINIMIZE);
}

void Window::Restore()
{
    Impl& state = *impl_;
    if (state.handle == nullptr)
    {
        return;
    }
    if (state.hidden)
    {
        state.minimized = false;
        return;
    }
    ShowWindow(state.handle, SW_RESTORE);
}
} // namespace synaptix::app
