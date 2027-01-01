# Skills, forces, buffs

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Skills, forces, buffs | cast a force as buff | N 203109 | `[17,1]` pc_ForceRequest effects.rs:995 | system skills use_force (p2h); answers [17,2], [17,3] read | native CGUISkillWindow CGUIForceWindow CGUISFWindow; ours: skill_force_window, quickbar_window | skill and force icons; skillwindow (43,*); forcewindow (44,0,*) | tested | local server 1 Jan, scenario_cast | - |
| Skills, forces, buffs | cast a skill as buff | N 203112 | `[17,4]` pc_SkillRequest effects.rs:1121 | system skills use_skill (p2h); answers [17,5], [17,6] read | native CGUISkillWindow CGUIForceWindow CGUISFWindow; ours: skill_force_window, quickbar_window | skill and force icons; skillwindow (43,*); forcewindow (44,0,*) | tested | local server 1 Jan, scenario_cast | - |
| Skills, forces, buffs | cast a class skill | N 203115 | `[17,7]` pc_SkillRequest effects.rs:1121 | system skills use_class_skill (p2h); answers [17,8], [17,9] read | native CGUISkillWindow CGUIForceWindow CGUISFWindow; ours: skill_force_window, quickbar_window | skill and force icons; skillwindow (43,*); forcewindow (44,0,*) | wired | Rust test only; no success on the server yet | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[17,10]` effect add inform | N 107161 | effects.rs:460 | adapter.rs:1506 BuffUpdated | decoded |
| `[17,11]` effect remove inform | N 107190 | effects.rs:529 | adapter.rs:1511 BuffUpdated | decoded |
| `[17,12]` set fp inform | N 106870 | battle.rs:1096 | - | missing |
| `[17,13]` set hp inform | N 106891 | effects.rs:1317 | - | missing |
| `[17,14]` set sp inform | N 106912 | effects.rs:1318 | - | missing |
| `[17,15]` insert item inform | N 106962 | crafting.rs:826 | items.rs:121 | wired |
| `[17,16]` stun inform | N 164054 | battle.rs:1189 | - | missing |
| `[17,17]` alter grade inform | N 106379 | effects.rs:681 | - | missing |
| `[17,17]` last effect change inform | N 164077 | effects.rs:681 | - | missing |
| `[17,22]` alter tower hp | N 107061 | tower_trap.rs:591 | - | missing |
| `[17,23]` tower complete inform | N 137942 | tower_trap.rs:755 | - | missing |
| `[17,24]` alter cont effect time | N 107106 | effects.rs:1649 | - | missing |
| `[17,25]` effect start inform | N 107129 | effects.rs:471 | adapter.rs:1516 | decoded |
| `[17,31]` robed hp inform | N 164885 | effects.rs:1847 | - | missing |
| `[17,36]` notify set race buff by holy quest | N 415066 | chipwar_wire.rs:477 | - | missing |
| `[17,37]` notify release race buff by holy quest | N 167535 | chipwar_wire.rs:482 | - | missing |
| `[17,45]` newmovepotion stone result | N 111557 | site not found | - | missing |
| `[17,114]` set dp inform | N 106933 | battle.rs:1142 | - | missing |
| `[17,231]` trap complete inform | N 143678 | tower_trap.rs:1188 | - | missing |
