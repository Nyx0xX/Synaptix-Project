# Synaptix 64-bit Client — Architecture Specification

> **Scope:** the tree under `Client\03. Rebuild\`. **State:** skeleton (`GM-0`). Decisions and their reasons:
> [ADR.md](./ADR.md). Milestones: `05. Dev_Tracks\GRAND_MILESTONE_ROADMAP.md`.

## 1. What this program is
A native x64 Windows client for RF Online 4.15 (C++20, Direct3D 11) that loads the original game files
directly, speaks the original wire protocol to the unmodified ZoneServer plus the SynaptixGuard server
mods, and holds 60 FPS with 500+ players on screen.

## 2. The two decompiles — never mix them
| Source | Architecture | Use |
| :--- | :--- | :--- |
| `00. OriginalSource (IDA)\RF_Online_415.bin.c` | **32-bit x86** client (4-byte pointers, `sub_XXXXXX` near `0x400000`, `__thiscall`, `@<ecx>`) | client behaviour, client-side constants |
| `Server\Synaptix-ZoneServer\00. OriginalSource (IDA)\…exe.c` | **x64** ZoneServer | what the server checks and sends |

In-memory offsets from one never apply to the other, and none of them apply to this x64 program. Only
on-wire layouts (packed, shared by both sides) and on-disk layouts are carried over. Every citation names
its file (`.c:N` client, `ZS .c:N` server). The decompile is not always the binary in service: when a
constant matters, read it from the live binary.

## 3. Modules
```text
src\
├── app\      entry point, window, input, top-level state machine, frame loop orchestration
├── core\     logging, configuration, timing, math helpers, arenas, job system, profiling
├── assets\   pure parsers for the original files (no GPU, no globals, safe on untrusted input)
├── data\     client data tables (EDF containers, typed tables, strings)
├── net\      transport, framing and crypto, generated wire structs, session state machine, codecs
├── world\    SoA entity store, spatial index, collision, movement, gameplay state
├── render\   Direct3D 11 only: device, resources, draw systems
├── ui\       the single UI framework: HUD, windows, nameplates, text
└── audio\    sound lists, mixing, BGM, 3D attenuation
```

Dependency matrix (enforced by `tools\check_module_deps.py`):

| Module | May include |
| :--- | :--- |
| `core` | `core` |
| `assets`, `data`, `net`, `audio` | itself, `core` |
| `world` | `world`, `core`, `assets`, `data`, `net` |
| `render` | `render`, `core`, `assets` |
| `ui` | `ui`, `core`, `data`, `world`, `render` |
| `app` | all |

Further rules: root-relative includes only; Direct3D/DXGI headers only in `render`; Win32/Winsock/audio
platform headers only in `app, core, net, render, audio`; Direct3D 9 nowhere; vendored `renderer/…` only
from `render`, vendored `protocol/…` only from `net`.

## 4. Rules that hold everywhere
- **No shared mutable globals, no singletons.** State is owned by an object that is passed in.
- **Untrusted input.** Files and network frames are validated before use: lengths before casts, counts
  before allocation, offsets before reads. A malformed input is an error result, never undefined behaviour.
- **Packed structs** (`#pragma pack(push, 1)`) only in wire-struct headers under `net` and in on-disk
  struct headers under `assets` / `data`, each with a `static_assert` on its size. No pointers or `size_t`
  in them.
- **No outbound HTTP.** The original's billing and analytics calls are not ported.
- **Paths.** Nothing in the code names a developer machine. The asset root comes from configuration.
- **Text.** Game data is single-byte (CP1252 for the PH build; CP949 in vendor comments); source files are
  UTF-8.

## 5. Frame and threading model (target; detailed in the `GM-1` design document)
```text
network thread ── decoded messages ──▶ main thread: apply to world store
main thread: input → world update → visibility + extraction (jobs) → render submission → UI → present
worker pool: culling, animation evaluation, asset decoding, particle updates (parallel jobs, no global locks)
```
The world store is structure-of-arrays, keyed by the server's object index with a serial-to-slot map.
`net` produces messages, `world` applies them, `app` extracts the visible set into render packets,
`render` draws instanced batches.

## 6. Build and test
See `..\..\BUILD.md`. One static library, a client executable and a separate test executable; x64 only;
`/W4 /WX`; outputs under `build\`. Tests that need real files are skipped unless an asset root is given.

## 7. Vendored code
`vendor\SynaptixGuard\shared\` holds unmodified copies of sibling-project files with a sync manifest
(ADR-T01-002). They are never edited here.

## 8. Documentation map
| Where | What |
| :--- | :--- |
| `docs\architecture\` | this file, ADRs, later the threading and render pipeline design |
| `docs\research\` | research notes (inputs, not facts) for transport, formats, tables, collision, audio |
| `docs\<module>\` | verified format catalogues, packet registry, coordinate conventions — added as milestones verify them |
| `Client\SYMBOL_MAP.md`, `KNOWN_ISSUES.md`, … | legacy reverse-engineering knowledge, kept with a status banner |
| `Client\99. Legacy_Archive\` | the archived legacy tree and documents |
| `Client\05. Dev_Tracks\` | governance: roadmap, checklists, the active track's log, status and handoff |
