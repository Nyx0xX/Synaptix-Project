---
trigger: glob
description: "SynaptixStudio (Track 4) schema embedding, sprite save asymmetry, and fixture guardrails."
globs: "SynaptixStudio/**"
---

# Track 4 — Synaptix Studio Rules

- **Skill router (load only needed leaves):** `.agents/skills/synaptix/domains/studio/INDEX.md`
- **UI/UX tasks (`egui`):** Read `.agents/skills/synaptix/governance/ui-craft/INDEX.md` (`core-craft-and-anti-slop.md`, `desktop-and-tool-ergonomics.md`, and `themes/synaptix-tools.md`).
- **Tracked compile-time assets:** Never ignore or delete `crates/synaptix-parser/schemas/links/aop.json` (`build.rs`) or `docs/{CASHSHOP_REFERENCE,POTION_EFFECTS_REFERENCE}.md` (`docs_view.rs` `include_str!`). Never delete `SynaptixStudio/dist/` (~5 GB working datasets & `item_sheets`).
- **Save asymmetry:** Parser (`doc.rs`) saves atomically with `.synaptix-backup/`; **Sprite (`format.rs`, `SpriteDocument::save_to`) overwrites directly via `fs::write` with NO backup**. Never run save tests against `RFO_AoP_415/Client/DataTable/*`.
- **NO-GOs:** Never run the 11 one-off `examples/*.rs` blindly against live `RFO_AoP_415`; never echo plaintext unlock strings or machine HWIDs.
- **Cache hygiene:** After verified builds/milestones, proactively clean unused Rust `SynaptixStudio/target/` artifacts and stale temp files to save disk space; **never** delete `SynaptixStudio/dist/` (~5 GB working datasets & `item_sheets`) or `SynaptixData/masters/`.
