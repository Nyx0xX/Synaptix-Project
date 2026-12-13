#pragma once

#include "render/RenderDevice.h"

#include <string>

namespace synaptix::render
{
struct PresentSyncDiagnostics
{
    bool outputAvailable = false;
    std::string outputDeviceName;
    std::string desktopRect;
    bool attachedToDesktop = false;
    std::string outputAdapter;
    std::string deviceAdapter;
    bool sameAdapter = false;
    double refreshHz = 0.0;
    bool dwmCompositionEnabled = false;
    double dwmFlushAverageMs = -1.0;
    double waitForVBlankAverageMs = -1.0;
    long waitForVBlankResult = 0;
    long frameStatisticsResult = 0;
    double presentAverageMs = -1.0;
    std::uint32_t presentSamples = 0;
    bool full = false;
};

// Measures how the display path paces Present(1). Clears and presents the back buffer, so call it before the
// scene is drawn. With full=false only the Present(1) interval and the monitor refresh rate are measured.
[[nodiscard]] PresentSyncDiagnostics MeasurePresentSync(RenderDevice& device, bool full);
[[nodiscard]] std::string PresentSyncToJson(const PresentSyncDiagnostics& diagnostics, int indent);
} // namespace synaptix::render
