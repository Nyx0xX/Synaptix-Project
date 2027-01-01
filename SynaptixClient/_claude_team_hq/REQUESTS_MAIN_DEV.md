
## TOP, the owner sees this at once: weapons are held like empty hands ([T7-5], 2027-01-01)

![weapon grip](weapon_grip_no_stances.png)

The client has only unarmed clips (`Idle`, `Walk`, `Run`, `Attack` ...), so rifles, launchers, bows and large melee
weapons hang from the hand. Needed: the per-weapon stance animations of the original (`Character/Player/Ani`,
file names `<body>_<stance>_<action>`) converted into the five body models, with clip names the client can pick
by weapon type. The client side is data and a few lines once the clips exist.

## [T7-5] 1 January 2027: player bodies (evidence: `_claude_release_drop/BODY_INVENTORY.md`)

1. **Player animations.** The 5 body GLBs hold 8 clips (`Idle, Walk, Run, Attack, AttackTop, AttackBottom, Jump, Death`),
   one per label (`tools/convert_rf_assets.py` about lines 1285-1345). `Client/Character/Player/Ani` has 868 to 1007
   names per body and `Aani` 990 skill clips. Needed, in this order: stand/walk/run/attack per weapon type (32),
   mount on/idle/off, corpse and sit, skill and force casts. Keep the same skeleton, so a clip library per body
   (separate GLB per body with all clips, no mesh) would be enough.
2. **MAU attack and death clips.** `mau/*.glb` hold stand and walk only; `Client/Character/Unit/Ani` has
   `*_combat_attack_arms_*` (795 files in all).
3. **Catalog rows missing.** `weapons/wpn_accretia_armor_lshield_001.glb` and `wpn_belcor_armor_lshield_001.glb` exist
   but `weapon_catalog.json` does not list them (the client map works around it by file name).

## [T7-5] 2027-01-01: faults seen in live pictures of worn gear (converter side)

1. **Booster helper objects are merged into the model.** `armor/arm_{belmale,belfemale}_armor_cloak_{000,001}.glb`:
   surfaces 6-9 are `Ball00`-`Ball03` (parent `NULL`, source `BELMALE_ARMOR_CLOAK_000.msh` in `AKM00.RFS`).
   They float around the body as small patterned balls. The client will hide them by data; the converter
   could leave them out or keep them as named nodes.
2. **Alpha channel of some armour textures seems to be a glow or shine mask, not transparency (not proven).**
   `player_parts/plr_belmale_armor_helmet_191.glb`: the black areas of the alpha lie exactly on the painted blue
   lines, the yellow strip and the grey visor plate, and they are cut away, so the face shows through a hole.
   The item icon shows an open helmet frame, so part of this may be right. Please check how the original draws
   the alpha of `B_A_H_M055RB` and of the Cora `CM_H_165`.
3. **44 worn-item files have a material without a texture** (drawn plain white or grey):
   - `armor/arm_accretia_armor_cloak_041.glb`
   - `armor/arm_belfemale_armor_cloak_029.glb`
   - `armor/arm_belfemale_armor_cloak_041.glb`
   - `armor/arm_belmale_armor_cloak_029.glb`
   - `armor/arm_belmale_armor_cloak_041.glb`
   - `armor/arm_corfemale_armor_cloak_029.glb`
   - `armor/arm_corfemale_armor_cloak_041.glb`
   - `armor/arm_cormale_armor_cloak_029.glb`
   - `armor/arm_cormale_armor_cloak_041.glb`
   - `player_parts/plr_accretia_armor_gloves_dimensional.glb`
   - `player_parts/plr_corfemale_armor_lower_000.glb`
   - `player_parts/plr_corfemale_armor_lower_004.glb`
   - `player_parts/plr_corfemale_armor_lower_008.glb`
   - `player_parts/plr_corfemale_armor_upper_148.glb`
   - `player_parts/plr_corfemale_armor_upper_152.glb`
   - `player_parts/plr_cormale_armor_upper_001.glb`
   - `player_parts/plr_cormale_armor_upper_148.glb`
   - `player_parts/plr_cormale_armor_upper_152.glb`
   - `shields/shd_accretia_armor_lshield_174.glb`
   - `shields/shd_accretia_armor_lshield_175.glb`
   - `shields/shd_belcor_armor_lshield_174.glb`
   - `shields/shd_belcor_armor_lshield_175.glb`
   - `weapons/wpn_accretia_weapon_grelauncher_204.glb`
   - `weapons/wpn_accretia_weapon_grelauncher_205.glb`
   - `weapons/wpn_accretia_weapon_tflamethrower_204.glb`
   - `weapons/wpn_accretia_weapon_tflamethrower_205.glb`
   - `weapons/wpn_belcor_weapon_tstaff_204.glb`
   - `weapons/wpn_belcor_weapon_tstaff_205.glb`
   - `weapons/wpn_com_weapon_rknife_204.glb`
   - `weapons/wpn_com_weapon_rknife_205.glb`
   - `weapons/wpn_com_weapon_rknifethrow_204.glb`
   - `weapons/wpn_com_weapon_rknifethrow_205.glb`
   - `weapons/wpn_com_weapon_taxe_204.glb`
   - `weapons/wpn_com_weapon_taxe_205.glb`
   - `weapons/wpn_com_weapon_tbow_204.glb`
   - `weapons/wpn_com_weapon_tbow_205.glb`
   - `weapons/wpn_com_weapon_tmace_204.glb`
   - `weapons/wpn_com_weapon_tmace_205.glb`
   - `weapons/wpn_com_weapon_tmachinegun_204.glb`
   - `weapons/wpn_com_weapon_tmachinegun_205.glb`
   - `weapons/wpn_com_weapon_tspear_204.glb`
   - `weapons/wpn_com_weapon_tspear_205.glb`
   - `weapons/wpn_com_weapon_tsword_204.glb`
   - `weapons/wpn_com_weapon_tsword_205.glb`
4. **Mining tool (`wpn_bellato_weapon_miningtool_000`, not proven).** The source mesh has the drill about 0.9 m away
   from the hand and a small second part at the hand; the client shows both as they are, so a piece floats in front
   of the body. How the original places it (animation?) is not known.

## [T7-2] 2027-01-01: weapon and shield effect points are dropped by the weapon export (converter request)

- `tools/rf_asset_pipeline/gltf_writer.py`, `export_weapon_to_glb`, pass 2, keeps only dummies whose name starts
  with `effect`. The original `.msh` also carry `p01`, `p02`..., `fire1`..`fire03`, `p01_01` and similar points,
  which the original `.EFF` files name to place upgrade particles and muzzle effects.
- Request: keep every vertex-less object of a weapon or shield mesh as a named node (with its parent chain),
  in the same frame and with the same mirror bake as `effect1`/`effect2`. Names only need to stay as in the source.
- No reconvert is asked now, and nothing must go over remastered files. Until then the client takes the points from
  a side table built from the same export code (`_claude_vfx_convert_drop/weapon_fx_w1`).
- Evidence: that folder's `test_weapon_fx.py` (545 models equal a fresh export; points drawn in `points.png`).
