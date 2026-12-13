#pragma once

#include "core/Result.h"

#include <cstdint>
#include <string_view>

namespace synaptix::app
{
enum class AppState : std::uint8_t
{
    Boot,
    Title,
    Login,
    Lobby,
    World,
    Shutdown
};

// Native CGameProgress IDs used by CMainApp::SetGameProgress (sub_7632F0, RF_Online_415.bin.c:561702).
enum class NativeGameProgress : std::uint8_t
{
    Title = 0,    // GP0_TITLE (CGP_Title, sub_548CF0)
    Login = 1,    // GP1_LOGIN (CGP_LogIn, sub_52F6D0)
    Tutorial = 2, // GP2_TUTORIAL (CGP_Tutorial, sub_549680)
    MainGame = 3  // GP3_MAINGAME (CGP_MainGame, sub_537120)
};

[[nodiscard]] std::string_view AppStateName(AppState state) noexcept;
[[nodiscard]] bool CanTransition(AppState from, AppState to) noexcept;
[[nodiscard]] NativeGameProgress ToNativeGameProgress(AppState state, bool skipTutorialFlag = true) noexcept;
[[nodiscard]] NativeGameProgress ResolveWorldEntryProgress(bool skipTutorialFlag) noexcept;

class AppStateMachine
{
public:
    [[nodiscard]] AppState Current() const noexcept { return current_; }
    [[nodiscard]] NativeGameProgress CurrentNativeProgress(bool skipTutorialFlag = true) const noexcept
    {
        return ToNativeGameProgress(current_, skipTutorialFlag);
    }
    [[nodiscard]] core::Result<void> Transition(AppState to);

private:
    AppState current_ = AppState::Boot;
};
} // namespace synaptix::app
