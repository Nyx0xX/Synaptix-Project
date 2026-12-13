# Combat Core, Targeting & Batched VFX Engine (GM-5)

## 1. Wire Protocol (`src/net/`)
Verified against `RF_Online_415.bin.c`, `StatUncapProtocol.h`, and `WarSimulationBots.cpp`:
- **C2S Attack Requests (`kTypeAttack = 5`)**:
  - `[5, 1]` `AttackGenRequestClzo` (`8 B`)
  - `[5, 2]` `AttackSkillRequestClzo` (`20 B`)
  - `[5, 3]` `AttackForceRequestClzo` (`17 B`)
  - `[5, 4]` `AttackUnitRequestClzo` (`4 B`)
- **S2C Attack Results (`kTypeAttack = 5`)**:
  - `[5, 7]` `DecodeAttackGenResult` (`11 B` header + `byListNum * 10/14 B`)
  - `[5, 8]` `DecodeAttackSkillResult` (`19 B` header + `byListNum * 10/14 B`)
  - `[5, 9]` `DecodeAttackForceResult` (`15 B` header + `byListNum * 10/14 B`)
  - Shared `DecodeAttackDamageList` helper auto-detects `10 B` (`AttackDamListVanilla`) vs `14 B` (`_attack_dam_list_t_32`).
- **Death & Continuous Buffs**:
  - `[3, 23]` `DecodePlayerDie` (`PlayerDieZocl`, `6 B` -> `ActorDieEvent`) marks `EntityFlag::Corpse` and `animState = 3`.
  - `[17, 10]` `DecodeAssistInsert` (`25 B`) and `[17, 11]` `DecodeAssistDelete` (`6 B`) manage active buff timers.

## 2. World Combat & Significance-Budgeted VFX (`src/world/CombatSystem.{h,cpp}`)
- **3D Ray Picking (`PickTargetByRay`) & Tab Targeting (`CycleTabTarget`)**: Excludes `EntityFlag::Corpse` and `EntityFlag::LocalAvatar`; Tab cycling prioritizes targets in the distance-scaled forward cone (`max(5°, 90° * 0.75^floor(dist/5))`) and tracks the last 10 cycled targets.
- **Castbar, Cooldowns & Buffs**: Tracks active skill/force cast progress, per-ability cooldowns, auto-attack toggle, and active buff durations.
- **Significance Filter & Budget Caps (`VfxBudgetConfig`)**:
  - Classifies every incoming combat event as `CriticalLocalOrTarget`, `NearCamera` (`<= 140`), `MidRange` (`<= 340`), or `Culled`.
  - Enforces hard pre-reserved caps (`maxProjectiles=256`, `maxBursts=512`, `maxGroundLights=24`, `maxDamagePopups=64`, `maxSpawnsPerFrame=32`) with critical-priority eviction of `MidRange` slots.

## 3. Instanced Batched VFX Renderer (`src/render/BatchedVfxRenderer.{h,cpp}`)
- Uploads up to `kMaxBatchedVfxInstances` (`2048`) `VfxQuadInstance` (`48 B`) records to a dynamic `StructuredBuffer` and renders all projectiles, hit bursts, ground combat lights, and area rings in **1 `DrawIndexedInstanced` draw call per frame** with additive blending (`SRC_ALPHA, ONE`), depth-read-only, and full `IDeviceResource` device-loss recovery.
