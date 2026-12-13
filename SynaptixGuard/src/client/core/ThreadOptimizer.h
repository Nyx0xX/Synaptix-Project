#pragma once
#include <windows.h>

namespace Core {
namespace ThreadOptimizer {

// Must be called at earliest DLL_PROCESS_ATTACH before any HWND or D3D device creation.
void EnableDpiAwareness();

// Records the game's main thread ID (called on DllMain attach and D3D main loop).
void CaptureMainThreadId(DWORD threadId);
DWORD GetMainThreadId();

// Initializes OS runtime tuning: timeBeginPeriod(1) and Low Fragmentation Heap (LFH).
void InitOsRuntime();

// Applies or removes main-thread-only affinity & ABOVE_NORMAL priority (no process-wide mask).
void Apply(bool bEnable);

// Returns true if thread optimization is currently active.
bool IsActive();

// Returns the single-core mask assigned to the RF main thread (0 if not pinned).
DWORD_PTR GetMainThreadAffinityMask();

// Returns the complement mask (~mainCoreMask & systemMask) for background worker threads.
DWORD_PTR GetWorkerAffinityMask();

// Reverts timer period & main thread settings cleanly on shutdown.
void Shutdown();

} // namespace ThreadOptimizer
} // namespace Core
