# render

Responsibility: Direct3D 11 only: device, resources, draw systems (world, characters, effects). No window or game logic.

Allowed dependencies (R3): render, core, assets

Vendored Layer-1 renderer includes (`renderer/...`) are allowed only in this module (R2).
R4: Direct3D 11, DXGI, D3DCompiler, D2D and DWrite headers are allowed here and only here.
R6: platform headers (windows.h, winsock2.h, ...) are allowed in this module.

Contents:
- RenderDevice: device, flip-model swap chain, resize, device recreation, debug-layer message draining, back-buffer capture; DeviceResourceRegistry for resources that outlive or are recreated with the device
- SceneTarget (render-scale colour + depth target), TestScene, InstancedProxyRenderer (one instanced draw), GpuTimer (timestamp ring)
- PresentDiagnostics (present pacing measurements), PngWriter, shader compilation helper
- Vendored files used: GpuBuffer, GpuSurface, D3D11StateCache (see vendor\SynaptixGuard\SYNC.md)

render must not include world; app converts world data into ProxyInstance arrays.

Status: device layer and proxy pipeline implemented (GM-1)
