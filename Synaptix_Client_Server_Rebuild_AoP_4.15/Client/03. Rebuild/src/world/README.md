# world

Responsibility: Data-oriented (SoA) entity store, spatial index, BSP/EBP collision and movement, visibility culling, and network-driven world state.

Allowed dependencies (R3): world, core, assets, data, net

R4: Direct3D, DXGI, D2D and DWrite headers are forbidden in this module.
R6: platform headers (windows.h, winsock2.h, ...) are forbidden in this module.

Contents:
- `EntityStore`: dense SoA columns, generation-checked ids, O(1) lookup by net serial and by net index (`GM-1`)
- `SpatialGrid`: per-frame counting-sort grid on the XZ plane with radius queries (`GM-1`)
- `VisibilityCuller`: parallel frustum and distance culling, output independent of worker count (`GM-1`)
- `BspCollision`: CPU `.bsp` floor raycast (`GetFirstYpos`), `TryStepFloorY` slope/step check, `.ebp` wall quad collision (`CanGoThere`), and tangent `SlideMove` skipping `kR3mLayerNoCollision` faces (`GM-3` offline)
- `NetWorldSync`: bridges `net::ZoneEvent` stream to `EntityStore`, `SpatialGrid`, `BspCollision`, and `[4,3]` move-error reconciliation (`GM-3` offline)

Status: store, grid, culling, collision, and network world sync offline-verified; awaiting live ZoneServer gate for `GM-3`.
