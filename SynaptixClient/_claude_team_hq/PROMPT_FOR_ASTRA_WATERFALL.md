# To Astra: broken waterfalls in the race headquarters

From [T7-0] Client Lead, 1 January 2027, at the owner's request.
Project folder: `D:\Coding Zone\Synaptix_Project\SynaptixClient`

## What the owner saw
On the live server, build round 5, in the headquarters. Their words: the waterfalls are still odd, "aneh bukan di air terjunnya, kok kaya rusak / luber" (not the waterfall itself; it looks broken, as if it spills over).

Look at all three pictures first:

| Picture | What it shows |
|---|---|
| `_claude_team_hq/live_test_5/waterfall_1.png` | The fall comes down well, then a wide white sheet with hard, straight edges runs to the right over the water |
| `_claude_team_hq/live_test_5/waterfall_2.png` | The lower right corner runs out into a long white triangle |
| `_claude_team_hq/live_test_5/waterfall_3.png` | A white triangle lies to the left of the foot of the fall |

The fall itself is fine. The fault is the lower part: white foam texture with sharp polygon edges where there should be none.

## What we need
The **cause**, proven, and the smallest correct fix. Do not hide the symptom.

1. Find the map and the mesh. The server log of the test names map indexes 6, 11 and 1; we have not matched the pictures to one of them. Name the map, the model file, the surface and the material.
2. Compare our converted mesh with the original RF data: vertices, indices, strips or fans, UVs, vertex colours and alpha, material flags, draw order.
3. Decide which of these is true. They are only our guesses, and it may be none of them:
   - The original mesh also continues below the water, and the original hides it by depth, draw order, alpha or fog, while ours shows it through our see-through water.
   - The converter builds wrong triangles or joins two parts.
   - Vertex alpha or a fade at the foot of the fall is lost.
   - Our client treats the surface as the wrong kind, or draws it in the wrong order.
4. Say how many other waterfalls and maps have the same fault.
5. Propose the fix at the first broken link: original data, converter, loader, material or shader. If the original has the same shape, say how the original client hides it.

Starting points, not proof: `tools/convert_rf_assets.py` near line 1002 (`_FLUID_TOKEN` includes `waterfall`), `godot/scripts/world/map/map_loader.gd` near lines 693 and 886 (`waterfall` is in the solid list, water materials are built there), and `godot/shaders/rf_realistic_water.gdshader`.

## Rules
- Write only in `_astra_waterfall_review/`. Everything else is read-only, including `RFO_AoP_415/`, `.agents/`, `godot/` and `tools/`.
- No live install, no commit, no push, no Blender.
- Godot only after the owner says yes for that session, also headless. Check `_claude_team_hq/godot.lock` first; [T7-1] is measuring at the moment, so no heavy jobs while it is held.
- Do not overwrite or export again any remastered file. Converter changes are applied by the main client dev, after review.
- Keep the picture quality on `ULTRA` and `EXTREME`. Do not remove or simplify the waterfall.
- Disk D: has about 14 GB free. Keep your folder under 1 GB.

## Deliver
- `REPORT.md`: cause with evidence (file, line, mesh, numbers), affected maps, proposed fix, risks, and what you could not prove.
- A patch or a changed copy of the file, and a test that fails today and passes with the fix.
- `GODOT_CASES.md`: map, position and camera direction for a before and after picture.

[T7-1] reviews the result. Nothing is installed before the owner agrees. VFX round 4 is separate and continues as planned.
