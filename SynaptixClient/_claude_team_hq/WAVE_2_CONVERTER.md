# Wave 2: follow-up of the converter audit by Astra

By [T7-0], 31 December 2026. Source: `_claude_converter_audit/AUDIT_REPORT.md` (7 domains, two Godot sessions).
The owner asked for verified fixes in steps, each with before and after evidence. **A finding is a claim until its owner has checked it against the present code.** Installs still need the owner's yes.

## Rules for all
- **Changes to `tools/` go to the main dev of the Synaptix client first** (owner, 1 January 2027). We prepare and test them; the main dev reviews, applies and runs the conversion, without touching the remastered files. Handover: `PROMPT_FOR_MAIN_DEV_CONVERTER.md`.
- A fault in generated data is fixed in the converter, never by hand in the output.
- Never overwrite `resources.glb` or `resources_environment.json`. Keep the normals fix. No batch export, no Blender.
- Verdict per finding, in your report: `CONFIRMED`, `ALREADY FIXED`, `POTENTIAL` (what is missing for a verdict), `FALSE`, `IMPROVEMENT`.
- One package per topic, with a regression test that fails before the fix. At most 1 GB of temporary files; stop below 8 GB free on D:.
- **Visual quality of ULTRA and EXTREME is not negotiable.** They are for dedicated graphics cards. The audit's laptop has integrated graphics and counts as low-end reference. No lower render scale, no removed effect, no downgraded preset there. Allowed: the same picture for less work (redundant work, sharing, culling, batching, caching). Cheaper pictures only in LOW and MEDIUM, or as an option that the player chooses.

## Order
| Step | Prio | Owner | Task (section of the audit) |
|---|---|---|---|
| 1 | P0 | [T7-5] | Guard for the two protected files in every writing path, above all the portal-only mode; test that the bytes stay the same (7) |
| 2 | P0 | [T7-5] | Name file by server table and row for all 72,846 items, potions included; the model indexes stay as they are (2) |
| 3 | P1 | [T7-4], then [T7-3] | Bag, loot and tooltips use the new name file; sample data leaves the bag |
| 4 | P1 | [T7-1] | One resolver for fluids: explicit "not a fluid" is not the same as "missing"; waterfalls must not become wading zones (1) |
| 5 | P1 | [T7-5], then [T7-1] | Separate motion file per map, material and layer; then the shader uses direction and speed of the original (1) |
| 6 | P1 | [T7-2] | Particle and entity slots of `.EFF` are looked up in one table by bare number: check one of each kind, then fix (5) |
| 7 | P1 | [T7-5] | One texture error ends the whole loop in `vfx_attacks.py`; resume keys without dependencies; alpha choice with recorded reason (4, 5, 7) |
| 8 | P1 | [T7-2], then [T7-5] | List of sounds a release really needs; only those are packed (6). 1,874 missing references are not 1,874 missing sounds |
| 9 | P1 | [T7-1] | Rendering cost with the same picture: broad water, then anti-aliasing and SSAO. Resolution scaling only in lower profiles or by choice (session 2) |
| 10 | P2 | [T7-5] | Shifted columns in the gate data (found by [T7-1]), portal helpers, sprite limit, color key, dry run, record bounds (5, 7) |

## Not a task now
- `mutant` stays out: no binding and no skeleton in the original data (3).
- PBR values per material family: compare first; no global change (4).
- The bright bands on the waterfall from the first session came from a test without the atmosphere; they did not come back in the second.
