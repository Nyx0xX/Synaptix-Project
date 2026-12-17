# Absolut Zero Hero Asset Handoff Specification (SynaptixWebsite — Track 3)

This folder is the **single reference bundle** for exporting the **Absolut Zero** hero set (Cora Female Grazier/Spiritualist) + full 3D locomotion & jump animations for the Reforged Faith Online 4K web sanctuary (`applications/web-platform/src/engine-3d/ether-stage/`).

## 1. Included Live Reference Files (in this folder)
Inspect these working production `.glb` files directly in Blender / SynaptixStudio to match bone naming, orientation, material setup, and `EXT_texture_webp` encoding:

| Reference File | Size | Local BBox Span (`X, Y, Z`) | Embedded Clips | Engine Runtime Handling (`heroAndAnimus.ts`) |
|---|---:|---|---|---|
| `cora_character_dimensional.glb` | `6,445.4 KB` | `[10.452, 21.253, 5.125]` | `StaffStand` (`1.367s`), `SummonCast` (`1.467s`), `PeaceStand` (`1.667s`) | Auto-scaled to `1.74 m` (`fitToHeight`) and grounded at `Y = 0` (`standOnOrigin`). Facing `+Z` (Y-up). |
| `cora_staff.glb` | `904.6 KB` | `[1.033, 13.863, 23.482]` | None | `heroAndAnimus.ts` currently rotates `+90°` on X (`local -Z → +Y`), scales to `2.06 m`, and aligns via Two-Handed Palm IK (`Bip01 R Hand` → `Bip01 L Hand`). Report your exported weapon's primary shaft axis (`+Y` or `-Z`) and right-hand grip ratio (`0..1`). |
| `cora_wings.glb` | `1,801.5 KB` | `[2.558, 3.014, 2.827]` | `WingDefault` (`2.000s`) | Auto-scaled to `1.04 m` vertical span, centered, and attached to `Bip01 Spine1` at `(0, 1.27, 0.19)`. |

---

## 2. Target Output Directory (Drop Finished `.glb` Exports Here)
`D:\Coding Zone\Synaptix_Project\SynaptixWebsite\Reforged Faith Online\applications\web-platform\public\models\absolut-zero\`

### Required Deliverables
1. **`cora_character_absolut_zero.glb`** *(Required)*
   - Cora Female + full **Absolut Zero Armor Set** (`Helmet`, `Upper`, `Lower`, `Gloves`, `Shoes`, plus `Face`/`Hair` if open-face), skinned to the unified RF Online `Bip01` skeleton.
   - **Must preserve these exact `Bip01` bone names** (38-joint hierarchy matching `cora_character_dimensional.glb`):
     - `Bip01`, `Bip01 Footsteps`, `Bip01 Pelvis`, `Bip01 Spine`, `Bip01 Spine1` *(wing mount)*, `Bip01 Neck`, `Bip01 Head` *(cursor look)*
     - `Bip01 R Clavicle`, `Bip01 R UpperArm`, `Bip01 R Forearm`, `Bip01 R Hand`, `Bip01 R Finger0`, `Bip01 R Finger1` *(staff IK)*
     - `Bip01 L Clavicle`, `Bip01 L UpperArm`, `Bip01 L Forearm`, `Bip01 L Hand`, `Bip01 L Finger0`, `Bip01 L Finger1` *(staff IK)*
     - Full `L/R Thigh → Calf → Foot → Toe0`, `Ponytail`, and `skirt` bones.
2. **`cora_weapon_absolut_zero.glb`** *(Required)*
   - Absolut Zero Staff / Weapon replacing `cora_staff.glb`. Non-skinned (or with optional looping crystal/energy part animation).
3. **`cora_wings_absolut_zero.glb`** *(Optional)*
   - Only if Absolut Zero has a dedicated matching Wing / Cloak / Booster set. Include `WingDefault` (idle flap loop) + optional `WingHover` (airborne/jump flap loop). Skip if keeping `cora_wings.glb`.

---

## 3. Required Embedded Animation Clips (in `cora_character_absolut_zero.glb`)

| Clip Name | Type | Purpose in `SynaptixWebsite` | Notes |
|---|---|---|---|
| `StaffStand` | Seamless Loop | Showcase & Explore idle (armed) | Frame 0 must NOT be T-pose |
| `PeaceStand` | Seamless Loop | Relaxed idle fallback | Optional if `StaffStand` covers all idle states |
| `SummonCast` | 1-Shot | Animus summon & cast choreography | Clean return to `StaffStand` pose |
| `StaffWalk` | Seamless Loop | Explore 3D walking (`WASD` slow/cruise) | **STRICTLY IN-PLACE (`X=0, Z=0`)** |
| `StaffRun` | Seamless Loop | Explore 3D running (`WASD` full speed) | **STRICTLY IN-PLACE (`X=0, Z=0`)** |
| `JumpStart` | 1-Shot (~0.25–0.35s) | `Space` takeoff crouch → upward launch | **STRICTLY IN-PLACE (`X=0, Z=0`)** |
| `JumpLoop` | Seamless Loop | Mid-air apex / `Space` Wing Hover pose | **STRICTLY IN-PLACE (`X=0, Z=0`)** |
| `JumpLand` | 1-Shot (~0.25–0.35s) | Soft knee-bend landing recovery | **STRICTLY IN-PLACE (`X=0, Z=0`)** |
| `Dash` *(Optional)* | 1-Shot / Loop | `Shift` Ether Dash forward burst | **STRICTLY IN-PLACE (`X=0, Z=0`)** |
| `NovaCast` *(Optional)* | 1-Shot | `LMB` / `F` Ether Nova AoE cast | Clean blend back to `StaffStand` / `StaffRun` |

> **Jump Clip Note:** Check authentic RF Online AoP 4.15 `.ani` clips first (e.g., jump / booster fly / hover / airborne / landing). If RF 4.15 does not ship native jump `.ani` clips for Cora Female, please author clean, natural Blender keyframe clips (`JumpStart`, `JumpLoop`, `JumpLand` — or at minimum `Jump` + `Hover`) on the exact same `Bip01` rig.
>
> **Root-Motion Invariant:** All movement & airborne clips MUST keep `Bip01` / `Bip01 Footsteps` horizontal translation locked at `X = 0, Z = 0` (natural vertical pelvis bob `Y` is fine). Horizontal velocity and parabolic jump arc are driven by `sanctuaryController.ts`.

---

## 4. Technical glTF 2.0 / Three.js `0.187.0` Rules
- **Coordinate system:** Standard glTF 2.0 **Y-up**, character facing **`+Z`**, feet resting on **`Y = 0`** in `StaffStand`.
- **Textures:** Embed as **`EXT_texture_webp`** (`image/webp`, `1024×1024` or `2048×2048` hero textures; sRGB for albedo/emissive, linear for normal/roughness/metallic).
- **Emissive / Frost Accents:** Preserve proper `emissiveTexture` / `emissiveFactor` (or clear material names) on glowing Absolut Zero frost crystals/runes so our `AgX` + mipmap bloom (`threshold: 1.20`) pipeline picks them up cleanly without clipping.
- **Compression:** Do **NOT** use Draco or KTX2 (`DRACOLoader` / `KTX2Loader` are not enabled). Uncompressed buffers + `EXT_texture_webp` (or optional `EXT_meshopt_compression` since `MeshoptDecoder` is wired) are supported. Target `<= 6–8 MB` character `.glb` and `<= 2 MB` weapon `.glb`.
- **Git hygiene:** `*.glb` is Git LFS tracked — do **not** run `git commit` or `git push` without owner approval.
