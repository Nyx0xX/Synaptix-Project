# Claude — VFX converter round 4

Project root is D:\Coding Zone\Synaptix_Project\SynaptixClient. Please implement and test the fixes below. The owner authorizes reconstruction of all 48 class C slots in isolated preview output and experiments on 16 class D slots. No production installation or change of native classification is authorized.

## Read first

- _astra_vfx_convert_review/round3/REVIEW.md in full. Treat each P0 and P1 as an acceptance item.
- In that same review folder read GODOT_CASES.tsv, probes.py, probes.log, test_install.ps1, install.log, coverage.py, survey.py, additional.py and their evidence. Copy and adapt test paths before execution. Never run a script that writes back into the review folder.
- _claude_vfx_convert_drop/round3/REPORT.md, MATERIAL_RESOLUTION.md, SLOT_RESOLUTION.tsv, census.json, verify3.py, tests_round3.py, install.ps1, patches and src. Reconcile the stale run_all.log with final artifacts.

Write only under _claude_vfx_convert_drop/round4/ including temporary files, backups, caches, logs and mock targets. Use copies. Leave live tools, godot/assets, originals, earlier drops and review evidence untouched. No live install, commit, push, Blender or external sending. Check _claude_team_hq/godot.lock before heavy steps and defer while another session is measuring. Respect team scheduling and stop below 8 GB free on D. Keep working data under 2 GB. 

**No Godot launch by Claude, including headless.** The owner's one-session permission belongs to Astra. Run converter, image, geometry and mock delivery tests now. Deliver ready-to-load previews for Astra's single later session. Mark engine visuals, FPS and memory pending until actually measured.

## Close all four P0s

1. Patch 00, vfx_materials.py. Reject truncated MSTs, unclosed blocks, mismatched declared counts, missing or invalid layer IDs and ambiguous missing map declarations. A malformed definition must never yield ready/textureless. Preserve genuine textureless meshes and valid explicit NULL. Reproduce the cut before map_name on Inanna hands 1Default_0.mst for index 1552. Test fresh, incremental, filtered and prior-good output. Require an actionable diagnostic, failed exit and no publication on corrupt required input.
2. Patch 01, vfx_build.py. Reject localized image damage, including alpha-only changes. Replace the mean-error reuse rule with deterministic byte equality for the same writer or exact decoded RGBA equality with dimensions. Treat encoder migrations separately. Reproduce Astra's 16×16 edit on a 256×256 image and a one-pixel alpha hole. Repair or fail safely, never silently skip. Independently validate the fresh writer's per-primitive material assignments as well as existing outputs. Include equal image sets with swapped assignments.
3. Patch 01, vfx_attacks.py and vfx_build.py. Recover interrupted generations before reading output state, planning filters or taking early exits. Reproduce hands-only → both models → stop after catalog move before journal deletion → hands-only retry twice. Require the restored catalog to contain no rolled-back leg entry, even marked absent. Test actual restart semantics at every file move, journal transition and during recovery. Prove idempotence, coherent indexes, no dangling paths, no stale handoff and preservation of the last good generation on failure.
4. Delivery, install.ps1. Verify all backup bytes against replaces and all expected target files against installed digests before touching anything on undo. Reject missing, altered or corrupt prerequisites without partial writes. Verify restored output. Make install and undo recoverable after process interruption with a durable journal and explicit incomplete-install state. Test corrupt backup, missing target, partial install, interrupted rollback and repeated recovery on disposable targets only.

## Close every P1 and document the evidence

- Delivery scope. Bind handoff to the reviewed manifest digest and the input snapshot taken before comparison, including unchanged live dependencies used by the output. Check canonical unique paths, approved output types and exact run inventory, disjoint roots, containment and reparse points for staging, target, backup and undo. Reject unrelated vfx/old.txt, omissions, stale lists, collisions, altered manifests and changed dependencies. Test safe mock paths entirely inside round4.
- Independent verifier. Enumerate all original EFF rows and nonzero slots first and reconcile omissions, duplicates and extras, including the 255 without GLBs. Verify INDEX, script target, geometry, used material number and actual per-primitive texture bindings against each slot's own source before accepting a shared representative. Include EXT_texture_webp, alpha and assignments. Do not cache proof solely by GLB path. A deliberate 1562/1552 GLB swap must fail even when mesh bytes match. Detect partial coverage, wrong tint, swapped materials and missing groups. Keep lookup, geometry, binding, texture, reconstruction and visual evidence distinct. Document any shared reader or unverified field. Never count the six partial crossbow slots as fully confirmed.
- Reproducibility. Regenerate final census, TSV, verifier results, test logs and report from one versioned input snapshot. Fail the runner on errors and conflicting totals. Record hashes, working directories, correct patch paths and exact commands. Compare full and incremental builds, rerun stability, install/undo on a copy and previous regressions including normals and death clips where testable without Godot. Retain the 27 existing regression tests and add the new failure cases.
- Fidelity. Validate every declared layer and animated frame, including secondary maps and R3T dependencies. Track source completeness, first-layer preview, unsupported playback features and visual approval separately. Audit the 27 multilayer models and 1,681 ready slots with limitations. Preserve flags, tint, UV motion, animation, alpha flicker and unknown type-0 semantics. Document remaining runtime limitations without claiming visual parity. No global blend override, resolution reduction, effect simplification or Ultra/Extreme downgrade.

## Build three isolated outputs

Keep a strict native baseline, a C-only preview and a separate D experiment. Delta overlays are fine with an unambiguous resolver and self-contained paths for Astra. No automatic preview promotion. Key overrides by exact source path and expected material/mesh/texture digests. Require evidence, a reversible switch and a refusal on unexpected input. Never replace every percent sign, append extensions globally or substitute by mesh hash alone. Keep native status and preview status in separate fields.

### C — reconstruct 48 slots across nine participating models

- 24 slots across six new_booster_2018 boost folders. Verify equivalent local MST candidates byte-for-byte. Bind the local Arthus_Sword.dds for each faction. Expected SHA-256 prefixes are AC 5bd814f86b40, BE 58281da3863a and CO 2c70b0d95b51. Preserve all three differences.
- 12 new_buster_a slots. Verify the three local candidates and use local firea.dds e22417c6e151.
- 12 sword_01 and sword_01_l slots. Resolve only the documented extensionless p_tagat_01-1 to local p_tagat_01-1.dds 4cb9c2a19fba.
- The remaining three class C ranking_reward models have zero slots. Keep them documented separately and outside these 48. If any evidence fails, isolate that case and report it.

### D — test 16 candidates without promoting them

- Four TMACHINEGUN_128 rotate_light-02 slots. Compare -01 and -02 mesh, MainMaterial, layer fields and org_file_day 1273819645. Trial the local 4e1b419e_01.dds 3764f6704f60 for the missing circle_ligh_01.dds. Preserve -02 timing, gravity, scale and script settings.
- Twelve elec03 slots in Mob02 folders Abeldigar/485p, FreedomMercenary/501p, NightHunter/502p and TempestGuardian/491p. Verify the local sibling aura.r3e is byte-identical. Trial only that folder's aura.r3m 413df3571e07363e and aa3.dds payload e79bc64c82d87f23 from aura.r3t. Keep original elec03 geometry and script behavior. Record the uncertainty about intended appearance.
- For each case test source integrity, material-to-face mapping, UVs, decoded RGBA and alpha coverage, tint, texture presence, blend metadata and unchanged geometry and script values. Supply native-versus-candidate evidence and explicit confidence. Do not infer native equivalence or visual approval from successful decoding.
- Six crossbow slots remain partial. Provide diagnostic views or group data separating groups 0 and 1. No invented assignment for group 1.

## Accounting and handoff

Reconcile 4,093 EFFs, 12,792 nonzero slots, 12,537 with GLBs, 255 without, 4,521 catalog models and 12,467 baseline ready. Native gaps are 48 unresolved material, 16 missing texture and 6 partial. Class membership is a separate breakdown of the same 70. Explain any drift. Do not add experiments to verified ready.

Deliver REPORT.md with a P0/P1 closure matrix, file and line evidence, reproduction commands, before/after results and residual risks. Include patches, revised source, automated tests, independent verifier, final consistent logs, census, manifests and checksums, reversible override definitions, native and preview packages, mock install/rollback proof and PROMPT_FOR_ASTRA_ROUND4.md.

Provide GODOT_CASES.tsv mapped one-to-one to Astra's 72 input rows using EFF, row, slot and INDEX. Include native and candidate paths, dependencies, expected differences and unresolved flags for 48 C, 16 D trials, 6 crossbow diagnostics and controls 1562/1552. Prepare one isolated, runnable comparison harness or import instructions for Astra covering both views, alpha, animation, regression controls and comparable warmed-up frame time and memory measurements on the iGPU. Do not launch it.

Stop after delivery and report. No live promotion before independent review and owner approval.
