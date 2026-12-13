#pragma once

namespace UI {
void RenderMenu();
void RenderWatermark();
void RenderCredits();
void ClearCredits();
void ApplyTheme();
} // namespace UI

// Compatibility alias for legacy SynaptixUI namespace
namespace SynaptixUI = UI;
