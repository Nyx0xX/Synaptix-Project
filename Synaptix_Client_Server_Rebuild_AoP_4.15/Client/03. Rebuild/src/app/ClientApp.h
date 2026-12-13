#pragma once

#include "app/CommandLine.h"

namespace synaptix::app
{
// Owns the whole client lifetime. Components are created and destroyed inside Run in dependency order:
// log, job system, profiler, window, render device, scene target, test scene, state machine.
class ClientApp
{
public:
    [[nodiscard]] int Run(const AppOptions& options);
};
} // namespace synaptix::app
