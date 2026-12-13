#include "app/AppStateMachine.h"

#include <format>

namespace synaptix::app
{
std::string_view AppStateName(AppState state) noexcept
{
    switch (state)
    {
    case AppState::Boot:
        return "Boot";
    case AppState::Title:
        return "Title";
    case AppState::Login:
        return "Login";
    case AppState::Lobby:
        return "Lobby";
    case AppState::World:
        return "World";
    case AppState::Shutdown:
        return "Shutdown";
    }
    return "?";
}

bool CanTransition(AppState from, AppState to) noexcept
{
    if (to == AppState::Shutdown)
    {
        return true;
    }
    switch (from)
    {
    case AppState::Boot:
        return to == AppState::Title;
    case AppState::Title:
        return to == AppState::Login;
    case AppState::Login:
        return to == AppState::Lobby;
    case AppState::Lobby:
        return to == AppState::World || to == AppState::Login;
    case AppState::World:
        return to == AppState::Lobby;
    case AppState::Shutdown:
        return false;
    }
    return false;
}

NativeGameProgress ResolveWorldEntryProgress(bool skipTutorialFlag) noexcept
{
    // Native sub_7632F0 (.c:561721) and CGP_LogIn (.c:304279):
    // if (a2 == 2 && sub_41ED30(g_pAvatar)) a2 = 3;
    return skipTutorialFlag ? NativeGameProgress::MainGame : NativeGameProgress::Tutorial;
}

NativeGameProgress ToNativeGameProgress(AppState state, bool skipTutorialFlag) noexcept
{
    switch (state)
    {
    case AppState::Boot:
    case AppState::Title:
        return NativeGameProgress::Title;
    case AppState::Login:
    case AppState::Lobby:
        return NativeGameProgress::Login;
    case AppState::World:
        return ResolveWorldEntryProgress(skipTutorialFlag);
    case AppState::Shutdown:
        return NativeGameProgress::Title;
    }
    return NativeGameProgress::Title;
}

core::Result<void> AppStateMachine::Transition(AppState to)
{
    if (!CanTransition(current_, to))
    {
        return core::MakeError(std::format("illegal state transition {} -> {}", AppStateName(current_), AppStateName(to)));
    }
    current_ = to;
    return {};
}
} // namespace synaptix::app
