# Combat, target, death

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Combat, target, death | revive | N 202609 | `[3,37]` pc_Revival growth.rs:760 | bridge revive_player; used by death_window.gd; answers: [3,38] wired | native death window; ours: target_frame, death_window | skill and force icons | live | none | - |
| Combat, target, death | attack with weapon | N 202666 | `[5,1]` pc_PlayAttack_Gen player_attack.rs:689 | bridge send_attack_gen; used by combat_director.gd; answers: [5,7] wired | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | live | none | - |
| Combat, target, death | attack with skill | N 202669 | `[5,2]` pc_PlayAttack_Skill player_attack.rs:1028 | bridge send_attack_skill; used by combat_director.gd; answers: [5,8] wired | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | live | none | - |
| Combat, target, death | attack with force | N 202672 | `[5,3]` pc_PlayAttack_Force player_attack.rs:1231 | bridge send_attack_force; used by combat_director.gd; answers: [5,9] wired | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | live | none | - |
| Combat, target, death | attack with MAU | N 202675 | `[5,4]` pc_PlayAttack_Unit player_attack.rs:1527 | none; answers: [5,10] missing | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | missing | none | - |
| Combat, target, death | attack test | N 202678 | `[5,5]` attack_test notices.rs:395 | none; answers: [5,6] wired, [5,12] missing | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | missing | none | - |
| Combat, target, death | siege attack | N 202681 | `[5,55]` pc_PlayAttack_Siege player_attack.rs:1375 | none; answers: [5,122] missing | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | missing | none | - |
| Combat, target, death | select a target | N 202890 | `[13,26]` pc_SetTargetObjectRequest target.rs:180 | none; answers: [13,27] missing | native CGUISelectedCharWin CGUISelectedMobInfoWin; ours: target_frame, death_window | skill and force icons; main; main, common | missing | none | - |
| Combat, target, death | release the target | N 202893 | `[13,28]` (inline) lobby_and_spawn.rs:702 | none | native CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | missing | none | - |
| Combat, target, death | throw a skill bullet | N 203145 | `[17,99]` pc_ThrowSkillRequest throwing.rs:37 | none; answers: [17,100] missing, [17,101] missing | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | missing | none | - |
| Combat, target, death | throw a unit bullet | N 203148 | `[17,102]` pc_ThrowUnitRequest throwing.rs:50 | none; answers: [17,103] missing, [17,104] missing | native CGUIGaugeExpWindow CGUISelectedCharWin; ours: target_frame, death_window | skill and force icons; main | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,16]` monster create | N 147252 | monster.rs:272 | actors.rs:53 | wired |
| `[3,17]` npc create | N 141119 | store_and_trunk.rs:82 | actors.rs:54 | wired |
| `[3,23]` player die | N 101968 | growth.rs:710 | adapter.rs:1243 PlayerDied | wired |
| `[3,24]` storage refresh inform | N 102588 | monster.rs:310 | actors.rs:85 | wired |
| `[3,24]` monster destroy | N 147430 | monster.rs:310 | actors.rs:85 | wired |
| `[3,25]` npc destroy | N 141140 | store_and_trunk.rs:101 | actors.rs:86 | wired |
| `[3,40]` player resurrect | N 102124 | effects.rs:1586 | - | missing |
| `[3,48]` player resurrect inform | N 102145 | effects.rs:1578 | adapter.rs:1248 PlayerStoodUp | wired |
| `[3,58]` inform revival jade effect | N 110909 | growth.rs:716 | - | missing |
| `[5,11]` attack count result | N 101602 | player_attack.rs:814 | - | missing |
| `[5,15]` attack tower inform | N 137885 | tower_trap.rs:809 | - | missing |
| `[5,19]` breakdown equip item | N 104879 | site not found | - | server does not send |
| `[5,20]` shield equip dur dec | N 101734 | site not found | - | server does not send |
| `[5,21]` alter weapon bullet inform | N 106228 | player_attack.rs:564 | - | missing |
| `[5,22]` alter unit bullet inform | N 106253 | notices.rs:430 | - | missing |
| `[5,23]` alter unit hp inform | N 104623 | mau_unit.rs:1219 | - | missing |
| `[5,24]` count succ inform | N 164102 | battle.rs:956 | - | missing |
| `[5,25]` attack selfdestruction result | N 101638 | player_attack.rs:1670 | - | missing |
| `[5,151]` attack keeper inform | N 139595 | chipwar.rs:1167 | - | missing |
| `[5,152]` attack trap inform | N 143618 | tower_trap.rs:1160 | - | missing |
| `[13,29]` target object hp inform | N 108098 | target.rs:243 | - | missing |
| `[13,99]` target monster aggro inform | N 109490 | monster_think.rs:275 | - | missing |
| `[13,100]` target monster contsf allinform | N 109553 | site not found | - | missing |
| `[13,112]` target player damage contsf allinform | N 109609 | site not found | - | missing |
