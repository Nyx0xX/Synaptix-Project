# SynaptixGuard Server (`ZoneServer`) Index

| Path | Open when... | Approx. |
|---|---|---|
| [zoneserver/boot-and-core.md](./zoneserver/boot-and-core.md) | Touching `SynaptixBoot.dll`, `Synaptix-core.dll` (`winhttp.lib`), 19 server mod pairs, `RVA.h`, or pitfalls | ~38 lines |
| [zoneserver/lua-and-modsync.md](./zoneserver/lua-and-modsync.md) | Touching LuaJIT bindings, `ModSyncServer` (`1300..1801`), `RF_WORLD` migrations, or `Mod_NpcBuffer.lua` | ~36 lines |
| [rust-engine/synaptix-engine-ffi.md](./rust-engine/synaptix-engine-ffi.md) | Touching `rust/synaptix_engine` staticlib, `ZoneEngineABI.h`, or FFI safety rules | ~30 lines |
