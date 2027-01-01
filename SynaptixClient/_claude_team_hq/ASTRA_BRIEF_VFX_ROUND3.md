# Brief from Astra for round 3 (passed on by the owner, 1 January 2027, unchanged)

Claude, please proceed with VFX Converter Round 3.

Astra has completed the second independent review.
Read the following files completely before making changes:

SynaptixClient/_astra_vfx_convert_review/round2/REVIEW.md
SynaptixClient/_claude_vfx_convert_drop/round2/REPORT.md

Also inspect Astra's reproduction scripts and evidence inside:
SynaptixClient/_astra_vfx_convert_review/round2/

MISSION
Fix ALL P0 findings and resolve the remaining 70 problematic
slots without sacrificing visual fidelity, source accuracy,
performance, or existing working conversions.

Current baseline:
- 12,537 slots with GLB references
- 12,467 ready
- 48 unresolved_material
- 16 missing_texture
- 6 partial
- 4,521 unique catalog models

Do not confuse slot counts with unique model counts.

============================================================
1. FIX ALL P0 FINDINGS — MANDATORY
============================================================

P0-A — GLB validation

The current validator checks image references but does not
prove that textures are actually bound to the correct model
primitives and materials.

Implement validation of the complete binding chain:

primitive -> material -> baseColorTexture -> texture -> image

Include EXT_texture_webp and validate actual image integrity.

Detect:
- Disconnected textures.
- Missing or corrupt images.
- Incorrect material assignments.
- Swapped texture assignments.
- Invalid references.
- Truncated GLB and invalid buffers.

A matching set of image names alone is insufficient.

P0-B — Incorrect ready status

A failed texture conversion must never produce a ready slot.

Fix:
- failed_images handling
- partial material propagation
- model_status
- material_state
- resume eligibility
- incremental reuse eligibility

Distinguish intentionally textureless models from broken
materials.

Never silently downgrade a conversion failure into success.

P0-C — Stale model reuse

The incremental converter currently misses material-only
changes when image references remain unchanged.

Implement persistent source identity covering:
- Mesh content.
- Material definitions.
- Texture content and assignments.
- Tint and alpha.
- Material flags.
- UV animation and relevant layer parameters.
- Animated texture frames.
- Converter/writer version.
- Output integrity digest.

Reject stale cached outputs and legacy entries whose
correctness cannot be established.

Verify that a tint-only change triggers regeneration.

P0-D — Failure containment

A failed conversion must never overwrite a previously
working model or publish inconsistent indexes.

Implement:
- Validation before writing final outputs.
- Isolated temporary generation.
- Atomic publication or safe transactional replacement.
- Preservation of the last successful generation.
- Proper nonzero exit codes.
- No successful handoff manifest after failure.
- Protection against stale files from previous staging runs.

Reproduce Astra's corrupt R3M test and prove the previous
working GLB remains byte-identical after failure.

============================================================
2. RESOLVE ALL 70 PROBLEMATIC SLOTS
============================================================

Investigate individually:

- 48 unresolved_material
- 16 missing_texture
- 6 partial

These correspond to 35 problematic catalog models in
Astra's review.

Use:
_astra_vfx_convert_review/round2/gaps.tsv

Investigate all original sources, including:

- Loose files.
- RPK archive members.
- MainMaterial.mst.
- Individual material MST files.
- R3M and R3T.
- Original native client source and assembly.
- Material numbers and layer assignments.
- Related original assets and duplicate assets.

Pay particular attention to:

- %-% material names.
- %# material names.
- new_booster_2018.
- new_buster_a.
- character_3/ranking_reward.
- Missing circle_ligh_01.dds.
- Missing p_tagat_01-1.
- Partial crossbow material.
- Missing elec03 material definitions.
- Effect models without material definitions.

IMPORTANT:

Do not guess material mappings simply because filenames
look similar.

Do not blindly strip or replace special characters.

Where exact native resolution is unavailable, investigate
whether an evidence-backed reconstruction is possible using
equivalent original assets.

Classify every resolution:

A. Native exact resolution.
B. Proven equivalent original asset.
C. Evidence-backed reconstruction requiring approval.
D. Confirmed missing original source.
E. Still unknown.

Only A and B may automatically qualify as verified ready.

Keep C, D and E explicitly documented and separate.
Do not fake 100% completion by changing status labels,
discarding problematic slots, or assigning arbitrary
textures.

Provide before/after evidence for every affected model
and its associated slots.

============================================================
3. FIX THE REMAINING P1 FINDINGS
============================================================

While revising the converter, also address Astra's P1
findings where they are within converter scope:

- Animated texture identity must include every frame.
- Respect numeric layer IDs.
- Detect duplicate and invalid material numbers.
- Report undefined material groups.
- Prevent stale files entering handoff manifests.
- Validate manifest paths and file digests.
- Preserve unknown blend semantics where native behavior
  is not established.
- Distinguish preview readiness from full material fidelity.
- Investigate the 27 multilayer models.

Do not silently flatten native effects or discard additional
layers without reporting the fidelity limitation.

Do not globally force material type 0 to opaque.

Astra's visual test demonstrated that this can introduce
visible black rectangles around effects.

============================================================
4. REGRESSION TESTS — REQUIRED
============================================================

Add automated tests reproducing all Astra findings.

At minimum:

- Particle INDEX 1562 versus 1552.
- Identical mesh with different textures.
- Identical mesh with different tint.
- Changed geometry with unchanged texture.
- Changed secondary animation frame.
- Disconnected baseColorTexture.
- Swapped material assignments.
- Corrupt DDS.
- Corrupt WebP.
- Corrupt R3M.
- Corrupt R3T.
- Truncated GLB.
- Deleted GLB.
- Invalid buffer.
- Failed conversion over a previously working output.
- Filtered conversion.
- Resume conversion.
- Full versus incremental equivalence.
- Repeated incremental run with zero unnecessary changes.
- Stale staging files.
- Staging inside live output.
- Failed handoff and rollback.
- Missing material groups.
- Intentionally textureless models.

Verify that every previously correct model remains correct.

Do not regress:
- Normals.
- Death animations.
- Material assignments.
- Existing texture deduplication.
- Stable GLB names.
- Existing entity and particle lookup corrections.

============================================================
5. INDEPENDENT VERIFICATION
============================================================

Do not rely exclusively on verification code sharing the
same parsers as the implementation.

Provide an independent verification method for:

- Original EFF binary slot positions.
- Particle and entity INDEX resolution.
- Material selection.
- Actual GLB primitive texture bindings.
- Source and converted visual identity.
- All 12,537 currently resolved model slots.

Report coverage accurately.

A slot having a GLB path does not automatically prove
visual correctness.

Also preserve visibility of the additional 255 slots
without GLB references. Do not silently remove them
from the accounting.

============================================================
6. PERFORMANCE AND VISUAL QUALITY
============================================================

Preserve maximum original visual fidelity.

Do not solve performance problems by:
- Reducing original texture resolution.
- Removing effect layers.
- Disabling animation.
- Simplifying material behavior.
- Reducing Ultra or Extreme visual quality.

Maintain efficient loading, caching and deduplication.

Developer hardware is a low-end laptop without a dedicated
GPU. Ultra and Extreme are intended for powerful dedicated
GPUs.

Keep converter-time validation separate from runtime costs
where possible.

============================================================
7. WORKSPACE AND SAFETY
============================================================

Work only inside:

SynaptixClient/_claude_vfx_convert_drop/round3/

Use copies and isolated staging.

Do not modify:
- Live tools/
- Live godot/assets/
- Existing production converters
- Original RF client assets
- Previous review evidence
- Previous round deliverables

No live installation.
No commit.
No push.
No Blender.

Godot requires explicit owner approval PER SESSION,
including headless sessions.

Do not launch Godot without asking the project owner first.

An available godot.lock is NOT permission to launch Godot.

Respect other developers' measurement sessions and avoid
heavy processing while performance measurements are active.

Keep storage usage efficient.

============================================================
8. REQUIRED DELIVERABLES
============================================================

Write everything inside round3/:

- REPORT.md
- Patches
- Revised source copies
- Automated regression tests
- Independent verification scripts
- Isolated staging output
- P0_REPRODUCTION.md
- SLOT_RESOLUTION.tsv
- MATERIAL_RESOLUTION.md
- BEFORE_AFTER.md
- Remaining risks and limitations
- Safe installation and rollback instructions
- PROMPT_FOR_ASTRA_ROUND3.md

REPORT.md must include:

1. Verdict and evidence for every previous P0/P1 finding.
2. Before/after slot status counts.
3. Before/after unique model counts.
4. Individual resolution of all 70 problematic slots.
5. Classification and evidence for all 35 affected models.
6. Tests passed and failed.
7. Remaining unresolved cases and why.
8. Fidelity limitations.
9. Storage and conversion performance.
10. Exact files proposed for installation.

TARGET

- Zero outstanding P0 findings.
- Zero falsely ready slots.
- Zero incorrect material reuse.
- Zero silent conversion failures.
- Zero regressions in previously correct models.
- Resolve all 70 problematic slots wherever evidence permits.
- No fabricated material assignments.
- No destructive changes to existing working outputs.

Do not claim 100% correctness unless supported by evidence.

When finished, STOP and report.

Astra will perform another independent review before any
production installation is authorized.
