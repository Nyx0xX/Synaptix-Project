---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/nativefix/WarFrameGovernor.h
  - SynaptixGuard/src/client/nativefix/WarRenderOptimizer.cpp
---

# Stages A–G NO-GOs and `WarFrameGovernor`

## Zero-Visual-Sacrifice Invariants (`WarFrameGovernor.h`)

- Never cull `< 600` in-frustum actors, downgrade visual fidelity, or downscale scene rendering (`RecommendedSceneRenderScale = 1.0f`; `1m = 10.0` RF units).
- Keep P5 single-stage crowd capture disabled until a 2-stage `MODULATE2X+EnvMap` CrowdPS exists.

## 8 Permanently Unhooked FX RVAs (`WarRenderOptimizer.cpp`, `818c7be`)

Do **not** re-hook these functions:

- `0x4CEE60` (`DrawParticleEmitter`), `0x4B6600` (`AzirangRefraction`), `0x36C450` (`RenderSkillEffectSlot`)
- `FindActor512FC0` (custom hook missed 495/498 targets), `CleanMagicEff7704E0`, `ShouldSkipVisualEffect77A200`, `DispatchEffectEvent782070`, `ShouldSkipTargetEffect77A260`
- Stage F also unhooked `ShouldRenderPart454450`.

## Proven Dead-Ends (Do Not Retry)

- Never cache-skip bones keyed by `modelA2` alone — monsters (e.g. Young Flym) share `modelA2`.
- Never cull particles using `matrix4x4+12` as world position — particle matrices can be bone-local.
