---
trigger: glob
description: "SynaptixLicense (Track 6) GitHub Ed25519 licensing contract and key-isolation guardrails."
globs: "SynaptixLicense/**"
---

# Track 6 — Synaptix Licensing Rules

- **Skill & frozen contract (load only needed leaves):** `.agents/skills/synaptix/domains/licensing/INDEX.md` and `.agents/skills/synaptix/contracts/licensing/INDEX.md`.
- **UI/UX tasks (`license-manager`):** Read `.agents/skills/synaptix/governance/ui-craft/INDEX.md` (`core-craft-and-anti-slop.md`, `desktop-and-tool-ergonomics.md`, and `themes/synaptix-tools.md`).
- **Key & privacy isolation:** Offline private key `%USERPROFILE%\.synaptix-keys\license-master.key` and `%APPDATA%\SynaptixLicenseManager\vault.json` MUST stay outside all Git repos. Never embed a GitHub PAT; publish only salted SHA-256 hashes + Ed25519 `.sig` (`*.json -text`, `*.sig -text`).
- **Cross-target SDK:** `crates/synaptix-license-core` must compile cleanly on both `x86_64-pc-windows-msvc` and `i686-pc-windows-msvc` with zero panics (`panic = "abort"` safe).
- **Cache hygiene:** After verified builds/milestones, proactively clean unused Rust `SynaptixLicense/target/` artifacts to save disk space; **never** touch `%USERPROFILE%\.synaptix-keys\` or `%APPDATA%\SynaptixLicenseManager\`.
