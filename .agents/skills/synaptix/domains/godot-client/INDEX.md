# Synaptix Godot Client Domain Index

> Track 7 (`SynaptixClient/`, player name **Reforged Faith Online**, Godot 4.8 + Rust `gdext`). Since 2026-12-31 the client is run by a team of **Claude sessions [T7-0]..[T7-5]**; converter changes go through the **main client dev (`Antigravity Track 7`)**; commits and pushes through **Synaptix Master**. Owner workflow: [../../playbooks/godot-client-owner-playbook.md](../../playbooks/godot-client-owner-playbook.md).

| File | Open when... | Approx. |
|---|---|---|
| **[decision-model.md](./decision-model.md)** | Client-only identity, cause chains, and `godot/assets/` irreversible boundary (links up to `governance/decision-model.md`) | ~33 lines |
| [architecture-and-workflow.md](./architecture-and-workflow.md) | Checking who owns what, stack, atmosphere/world contracts, remastered map kits, UI kit, keys, or GM-only tools | ~76 lines |
| [server-connection.md](./server-connection.md) | Touching login, launcher start, packets, movement, gates, combat, death, loot, or testing against a server | ~59 lines |
| [converter-and-protected-assets.md](./converter-and-protected-assets.md) | Touching `tools/`, converting anything, or copying files into `godot/assets/` | ~53 lines |
| [release-build.md](./release-build.md) | Exporting, packaging, hiding the engine name, or preparing a live test | ~51 lines |
| [build-and-guardrails.md](./build-and-guardrails.md) | Building/testing `gdext` or Godot 4.8, Godot pitfalls, AMD iGPU timings, open gaps, or NO-GOs | ~74 lines |
| [live-drops-and-rollback.md](./live-drops-and-rollback.md) | Before editing, undoing, or re-applying anything: 74 live packages (`1c6f326`), RunIds, undo order | ~88 lines |
