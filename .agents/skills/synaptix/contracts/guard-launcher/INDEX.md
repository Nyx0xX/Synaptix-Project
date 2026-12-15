# Guard ↔ Launcher Contract Index

| File | Open when... | Approx. |
|---|---|---|
| [packaging.md](./packaging.md) | Changing `New-ReleasePackage.ps1`, `New-LauncherPackage.ps1`, `release/` layout, or `Publish-LauncherConfig.ps1` | ~23 lines |
| [runtime-handoff.md](./runtime-handoff.md) | Checking runtime config/flag writer↔reader parity (`Renderer.dat`, `EngineReference.*`, dead writes) | ~32 lines |
| [launch-and-injection.md](./launch-and-injection.md) | Changing `Synaptix.dll` injection, `DefaultSet.tmp`, elevation, or exported entrypoints | ~30 lines |
