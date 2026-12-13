#pragma once

#include "core/Result.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace synaptix::app
{
enum class InputEventKind : std::uint8_t
{
    KeyDown = 0,
    KeyUp,
    CharUtf16,
    MouseMove,
    MouseButtonDown,
    MouseButtonUp,
    MouseWheel,
    ActivateApp
};

struct InputEvent
{
    InputEventKind kind = InputEventKind::KeyDown;
    std::uint32_t code = 0; // VK code, UTF-16 code unit, or mouse button (0=L, 1=R, 2=M)
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t delta = 0;
    bool active = false;
};

struct WindowDesc
{
    std::wstring title = L"Synaptix";
    std::uint32_t clientWidth = 1280;
    std::uint32_t clientHeight = 720;
    bool hidden = false;
    bool borderless = false;
    bool escapeClosesWindow = true;
};

// Win32 window. Escape closes, Alt+Enter and F11 toggle borderless; there is no exclusive fullscreen.
// A hidden window never becomes visible: Minimize/Restore only change the reported state.
class Window
{
public:
    [[nodiscard]] static core::Result<std::unique_ptr<Window>> Create(const WindowDesc& desc);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    [[nodiscard]] bool PumpMessages();
    [[nodiscard]] void* NativeHandle() const noexcept;
    [[nodiscard]] std::uint32_t ClientWidth() const noexcept;
    [[nodiscard]] std::uint32_t ClientHeight() const noexcept;
    [[nodiscard]] bool IsMinimized() const noexcept;
    [[nodiscard]] bool HasFocus() const noexcept;
    [[nodiscard]] bool ConsumeResized() noexcept;
    [[nodiscard]] bool IsBorderless() const noexcept;
    void DrainInputEvents(std::vector<InputEvent>& out) noexcept;
    [[nodiscard]] std::int32_t CursorX() const noexcept;
    [[nodiscard]] std::int32_t CursorY() const noexcept;
    void SetBorderless(bool borderless);
    void SetClientSize(std::uint32_t width, std::uint32_t height);
    void Minimize();
    void Restore();

private:
    struct Impl;
    Window();

    std::unique_ptr<Impl> impl_;
};
} // namespace synaptix::app
