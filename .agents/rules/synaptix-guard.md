---
trigger: glob
description: "SynaptixGuard (Track 1) build, deploy, naming, and renderer guardrails."
globs: "SynaptixGuard/**"
---

# Track 1 — SynaptixGuard Rules

- **Skill router (load only needed leaves):** `.agents/skills/synaptix/domains/synaptix-guard/INDEX.md`
- **Naming & includes:** PascalCase only, zero category prefixes (`Mod_`, `Fix_`, `Opt_`, `Features_`, `Twk_`), zero `../` cross-includes. Preserve frozen DLL names and `>= 7` client exports (`Exports.def`).
- **Build trap:** Never pass `-Platform x86` to `Tools/Build-Solution.ps1` (skips Rust -> link fail). Use default `-Platform x64` (builds Rust + all 3 C++ DLLs).
- **Deploy hazards:** `Deploy-Release.ps1` has NO `DataTable\*` skip (15 `.edf` files in `content/client/DataTable/`), wipes `release\backup\` even on dry-run, and does not check `SynaptixLauncher.exe` lock.
- **Hard NO-GOs:** Never re-hook the 8 unhooked FX RVAs (`818c7be`), never call `RVA::LoadSendMsg` (`0x3CA0B0`), remember `panic = "abort"` in `synaptix_engine`, lock `m_csPop` before `m_csPush`, keep `ImGui_ImplDX9_Init` for `RadarUI`. Report any `src/shared/` edit in `SKILL DELTA`.
- **Cache hygiene:** After verified builds/milestones, proactively clean unused Rust `target/` and MSVC intermediate build caches (`obj/`, `*.ipch`, `*.tlog`, stale scratch `*.tmp`) inside `SynaptixGuard/`; keep `content/`, `prebuilt/`, `release/`, and `Backups/`.
