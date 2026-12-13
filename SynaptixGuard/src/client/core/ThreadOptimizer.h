#pragma once

namespace Core {
namespace ThreadOptimizer {

// Applies or removes CPU thread affinity and priority optimizations
// bEnable: true to elevate priority to ABOVE_NORMAL and lock affinity to P-Cores
//          false to revert to system defaults
void Apply(bool bEnable);

// Returns true if thread optimization is currently active
bool IsActive();

} // namespace ThreadOptimizer
} // namespace Core
