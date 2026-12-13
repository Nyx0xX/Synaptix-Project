# app

Responsibility: Entry point, Win32 window, input, top-level state machine (Title -> Login -> Lobby -> World), frame loop orchestration.

Allowed dependencies (R3): core, assets, data, net, world, render, ui, audio (all)

R4: Direct3D, DXGI, D2D and DWrite headers are forbidden in this module.
R6: platform headers (windows.h, winsock2.h, ...) are allowed in this module.

Contents:
- Main (wWinMain), CommandLine (AppOptions), Window (Win32, borderless toggle, DPI aware)
- AppStateMachine (transition table only; no behaviour behind the states yet)
- ClientApp (frame loop, self-test script, JSON report, frame pacing decision)
- CrowdSim (deterministic stand-in crowd: world update, visibility, extraction into proxy instances)

Status: shell with window, loop and self-test implemented (GM-1); no gameplay states yet
