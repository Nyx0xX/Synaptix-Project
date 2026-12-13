#include "TestHarness.h"

#include "app/AppStateMachine.h"

using synaptix::app::AppState;
using synaptix::app::AppStateMachine;
using synaptix::app::CanTransition;

SYN_TEST(AppStateMachine, AllowedTransitionsAreExactlyTheTable)
{
    constexpr AppState all[] = {AppState::Boot,  AppState::Title, AppState::Login,
                                AppState::Lobby, AppState::World, AppState::Shutdown};
    const struct
    {
        AppState from;
        AppState to;
    } allowed[] = {{AppState::Boot, AppState::Title},  {AppState::Title, AppState::Login},
                   {AppState::Login, AppState::Lobby}, {AppState::Lobby, AppState::World},
                   {AppState::World, AppState::Lobby}, {AppState::Lobby, AppState::Login}};

    for (const AppState from : all)
    {
        for (const AppState to : all)
        {
            bool expected = to == AppState::Shutdown;
            for (const auto& pair : allowed)
            {
                expected = expected || (pair.from == from && pair.to == to);
            }
            SYN_CHECK_EQ(CanTransition(from, to), expected);
        }
    }
}

SYN_TEST(AppStateMachine, WalksTheNormalPath)
{
    AppStateMachine machine;
    SYN_CHECK(machine.Current() == AppState::Boot);
    SYN_CHECK(machine.Transition(AppState::Title).Ok());
    SYN_CHECK(machine.Transition(AppState::Login).Ok());
    SYN_CHECK(machine.Transition(AppState::Lobby).Ok());
    SYN_CHECK(machine.Transition(AppState::World).Ok());
    SYN_CHECK(machine.Transition(AppState::Lobby).Ok());
    SYN_CHECK(machine.Transition(AppState::Login).Ok());
    SYN_CHECK(machine.Transition(AppState::Shutdown).Ok());
    SYN_CHECK(machine.Current() == AppState::Shutdown);
}

SYN_TEST(AppStateMachine, ForbiddenTransitionsFailAndKeepState)
{
    AppStateMachine machine;
    const auto skip = machine.Transition(AppState::World);
    SYN_REQUIRE(!skip);
    SYN_CHECK(skip.GetError().message.find("Boot") != std::string::npos);
    SYN_CHECK(skip.GetError().message.find("World") != std::string::npos);
    SYN_CHECK(machine.Current() == AppState::Boot);
    SYN_CHECK(!machine.Transition(AppState::Login).Ok());
    SYN_CHECK(!machine.Transition(AppState::Boot).Ok());
    SYN_CHECK(machine.Transition(AppState::Title).Ok());
    SYN_CHECK(!machine.Transition(AppState::Boot).Ok());
    SYN_CHECK(!machine.Transition(AppState::Lobby).Ok());
}

SYN_TEST(AppStateMachine, ShutdownIsTerminal)
{
    AppStateMachine machine;
    SYN_CHECK(machine.Transition(AppState::Shutdown).Ok());
    SYN_CHECK(!machine.Transition(AppState::Title).Ok());
    SYN_CHECK(!machine.Transition(AppState::Boot).Ok());
    SYN_CHECK(machine.Current() == AppState::Shutdown);
}

SYN_TEST(AppStateMachine, MapsNativeGameProgressAndTutorialSkipFlag)
{
    using synaptix::app::NativeGameProgress;
    using synaptix::app::ResolveWorldEntryProgress;
    using synaptix::app::ToNativeGameProgress;

    SYN_CHECK(ResolveWorldEntryProgress(false) == NativeGameProgress::Tutorial);
    SYN_CHECK(ResolveWorldEntryProgress(true) == NativeGameProgress::MainGame);
    SYN_CHECK(ToNativeGameProgress(AppState::Title) == NativeGameProgress::Title);
    SYN_CHECK(ToNativeGameProgress(AppState::Login) == NativeGameProgress::Login);
    SYN_CHECK(ToNativeGameProgress(AppState::Lobby) == NativeGameProgress::Login);
    SYN_CHECK(ToNativeGameProgress(AppState::World, false) == NativeGameProgress::Tutorial);
    SYN_CHECK(ToNativeGameProgress(AppState::World, true) == NativeGameProgress::MainGame);
}
