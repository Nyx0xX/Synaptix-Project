# assets

Responsibility: Pure binary/text parsers for the original game files. No GPU, no global state, safe on untrusted input, callable from worker threads.

Allowed dependencies (R3): assets, core

R4: Direct3D, DXGI, D2D and DWrite headers are forbidden in this module.
R6: platform headers (windows.h, winsock2.h, ...) are forbidden in this module.

Status: GM-2 complete (`RfsArchive`, `DdsFile`, `ModelFiles`, `MapFiles`, `MiscAssets`). See `03. Rebuild/docs/assets/FORMATS.md`.
