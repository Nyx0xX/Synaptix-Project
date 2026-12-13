#pragma once

#include <cstdint>

namespace NativeFix {
namespace WarRenderOptimizer {

struct RfPhaseCounters {
    uint64_t rfFrameTotalCycles = 0;
    uint64_t netCycles = 0;
    uint64_t moveCycles = 0;
    uint64_t visCycles = 0;
    uint64_t animCycles = 0;
    uint64_t effUpdCycles = 0;
    uint64_t mapDrawCycles = 0;
    uint64_t actDrawCycles = 0;
    uint64_t defOpCycles = 0;
    uint64_t defAlCycles = 0;
    uint64_t effDraw1Cycles = 0;
    uint64_t effDraw2Cycles = 0;
    uint64_t platesCycles = 0;
    uint64_t plates1Cycles = 0;
    uint64_t plates2Cycles = 0;
    uint64_t uiAllCycles = 0;
    uint64_t bonesCycles = 0;
    uint64_t boneUpCycles = 0;
    uint64_t partDrawCycles = 0;
    uint64_t matCycles = 0;
    uint64_t boneCopyCycles = 0;
    uint64_t playerProcAnimCycles = 0;
    uint64_t playerPreAnimCycles = 0;
    uint64_t meshDrawCycles = 0;
    uint64_t glowQueueCycles = 0;
    uint64_t effSlotUpdCycles = 0;
    uint64_t effProjUpdCycles = 0;
    uint64_t targetUiCycles = 0;

    uint64_t actorsSeen = 0;
    uint64_t actorsRendered = 0;
    uint64_t boneEvalRun = 0;
    uint64_t boneEvalSkip = 0;
    uint64_t boneUpCalls = 0;
    uint64_t partDrawCalls = 0;
    uint64_t skillEffCalls = 0;
    uint64_t matCacheHit = 0;
    uint64_t matCacheMiss = 0;
    uint64_t mat9122Dedup = 0;
    uint64_t playerAnimSkip = 0;
    uint64_t glowQueueCalls = 0;
    uint64_t findActorCalls = 0;
    uint64_t findActorHits = 0;
    uint64_t effEvtSkip = 0;
    uint64_t pass2Skip = 0;
    uint64_t losSkip = 0;
    uint64_t platesDrawn = 0;
    uint64_t visSkip = 0;
    uint64_t animFullSkip = 0;
    uint64_t safeReadQueries = 0;
    uint64_t safeReadEvictions = 0;
};

void Init();
void Shutdown();
void OnPresent();
void SetProfileCaptureActive(bool active);
void QueryPhaseCounters(RfPhaseCounters& out);
float GetRecommendedSceneRenderScale();

} // namespace WarRenderOptimizer
} // namespace NativeFix
