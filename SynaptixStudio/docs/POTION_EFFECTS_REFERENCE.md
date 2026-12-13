# PotionItem & EffectParameter Reference (RF Online AoP 4.15+)

## 1. Architecture (`PotionItem.dat` -> `PotionItemEffect.dat`)

- **`PotionItem.dat`** (`712` rows, paired with `Item.edf` `13_PotionItem`) defines the item metadata, level limits, price, cooldown (`ActDelay`, `DelayType`), target (`ActTarget`), and links to **`PotionItemEffect.dat`** (`711` rows) via `EffCode` (`string[64]`) -> `Code`.
- Each **`PotionItemEffect.dat`** row can trigger:
  1. **Instant Effect**: `TempEffectType`, `TempParamCode`, `TempValue1..7`
  2. **Continuous Buff / Debuff (up to 5 simultaneous slots)**: `ContParamCode1..5`, `ContParamIndex1..5`, `ContValue1..5_1..7`, and duration `ContEffSec1..7` (in seconds).

### Key Field Values

| Field | Values | Meaning |
|---|---|---|
| `UseState` | `0`, `1`, `3` | `0` = Alive / Normal, `1` = Dead (Revival), `3` = Special / Any |
| `ActTarget` | Bitmask string | `10000` / `10000000` = Self, `01000` / `01000000` = Friendly/Party, `00100` / `00100000` = Enemy, `11000` = Self + Friendly, `00110` = Enemy/Mob |
| `EffArea` | `0`, `1`, `4` | `0` = Single target, `1` = Radius (`EffAreaVal`), `4` = Party / Wide |
| `ContEffectType` | `-1`, `0`, `1` | `-1` = None (Instant only), `0` = Debuff, `1` = Buff |
| `ContParamCode` | `0`, `1`, `2`, `(Have)` | `0` = `EP.Rate` (Multiplier, e.g. `0.2` = `+20%`), `1` = `EP.Plus` (Flat bonus, e.g. `15.0` = `+15`), `2` = `EP.State` (Status/Boolean), `EP.Have` = Passive/Inventory Jade & Charm flags |

---

## 2. Instant Potion Effects (`TempEffectType` in `PotionItemEffect.dat`)

| Type | Param | Value Meaning | Example Item (`EffCode`) | Behavior |
|---:|---:|---|---|---|
| `27` | `1` | Amount (`5000.0`) | Convert Rune (`iprun06` / `120`) | Drains/converts vitality from enemy; 20m Rune lock |
| `28` | `-1` | `-1.0` | DNA Capsule of Disjoint (`ipqsa16` / `16E`) | Removes all active skill/force buffs |
| `30` | `-1` | `-1.0` | Escape Rune (`iprun08` / `122`) | Instant warp to safe place; Rune lock |
| `31` | `1` | Gauge (`150` / `200`) | DefenseGauge Recovery Potion (`ipgag01` / `11A`) | Restores Defense Gauge by `TempValue1` |
| `35` | `1` | Radius/Scale (`4.0`) | Destruction Rune (`iprun02` / `11C`) | Mutual self-destruct AoE; Rune lock |
| `37` | `1` | HP Amount (`100`..`5000`) | Bless HP Potion (`ipbhp01` / `1`) | Instant HP recovery |
| `38` | `1` | FP Amount (`50`+) | Aid FP Potion (`ipbfp01` / `19`) | Instant FP recovery |
| `39` | `1` | SP Amount (`100`+) | Care Stamina Potion (`ipbsp01` / `31`) | Instant SP recovery |
| `40` | `2` | `1.0` | Cure Potion (`ipbcu00` / `49`) | Decreases remaining debuff duration by half |
| `43` | `-1` | `0.0` | Chaos Potion (`ipcha01` / `94`) | Enter Chaos state (attack same race) |
| `44` | `-1` | `0.0` | Chaos Cure Potion (`ipcha04` / `97`) | Revert from Chaos state |
| `45` | `2` | `1.0` | Class Redefine Capsule (`ipcsa73` / `F1`) | Reset character back to base class |
| `46` | `2` | `1.0` | AfterEffect Recovery Capsule (`ipncl01` / `FB`) | Cure nuclear radiation aftermath debuff |
| `47` | `2` | `1.0` | NameChange Potion (`ipche01` / `115`) | Open character rename dialog |
| `48` | `1` | Range/Mode (`4.0`) | Summon Potion (`ipcal01` / `116`) | Recall target player to your position |
| `49` | `-1` | `0.0` | Teleport Potion (`ipwhp01` / `117`) | Teleport to target player's position |
| `50` | `1` | `% EXP` (`1.0` = 1%, `0.01`) | Gain 1% EXP Potion (`ipexp01` / `118`) | Grant percentage of next level's EXP |
| `51` | `1` | Flat EXP (`100000000.0`) | Gain 100M EXP Potion (`ipexp02` / `119`) | Grant flat EXP amount |
| `52` | `2` | `1.0` | Original Place Revival Potion (`ipcsa74` / `139`) | Revive on the spot where you died |
| `53` | `2` | `1.0` | PotionBuff Expansion Capsule (`ipdou01` / `13A`) | Allow 2 different Buff Potions simultaneously |
| `54` | `2` | `1.0` | Warehouse Expansion Capsule (`ipsav01` / `15A`) | Expand storage capacity |
| `55` | `2` | Max Lv (`1.0`, `2.0`) | Favored Cure Potion (`ipcsa94` / `15B`) | Cure Scar of Defeat up to `TempValue1` level |
| `56` | `2` | Max Lv (`1.0`, `2.0`) | Favored Freedom Potion (`ipcsa97` / `15E`) | Free from Stigma of Disgrace up to `TempValue1` level |
| `57` | `1` | Gold Points (`1.0`+) | Gold Capsule (`ipgld01` / `17B`) | Grant Gold Points (`TempValue1`) |
| `58` | `-1` | `-1.0` | Proximity PT Release (`ipmas01` / `21E`) | Release Close-Range (Melee) PT restriction |
| `59` | `-1` | `-1.0` | Long Range PT Release (`ipmas02` / `21F`) | Release Long-Range PT restriction |
| `60` | `-1` | `-1.0` | Defense PT Release (`ipmas03` / `220`) | Release Defense PT restriction |
| `61` | `-1` | `-1.0` | Force PT Release (`ipmas04` / `221`) | Release Force PT restriction |
| `62` | `-1` | `-1.0` | Shield PT Release (`ipmas05` / `222`) | Release Shield PT restriction |
| `63` | `-1` | `-1.0` | Race Spec PT Release (`ipmas06` / `223`) | Release Race Specialization PT restriction |
| `64` | `-1` | `-1.0` | All PT Release (`ipmas07` / `224`) | Release all PT restrictions |
| `70` | `1` | `4.0` | Instant Insuperable Summon (`ipcal02` / `22B`) | Recall target + 10s invincibility |
| `71` | `-1` | `0.0` | Instant Insuperable Movement (`ipwhp02` / `22C`) | Teleport + 10s invincibility |
| `72` | `2` | `1.0` | Quick Revival Potion (`ipcsb19` / `230`) | Revive with immediate skill readiness |
| `73` | `-1` | `-1.0` | Full Recovery Potion (`ipfhp01` / `236`) | Restore 100% HP, FP, and SP |
| `74` | `-1` | `-1.0` | Neutralizing Potion (`ipcur01` / `237`) | Remove all debuff effects |
| `75` | `1` | `4.0` | Battle Summon Potion (`ipcal03` / `233`) | Recall target while in combat |
| `76` | `1` | `4.0` | Wedding Ring (`ipwed01` / `235`) | Recall spouse/target to your position |

---

## 3. Continuous & Passive `EffectParameter` Reference

Source: `SynaptixGuard/content/server/Synaptix/System/Enum/EffectParameter.lua` (Complete AoP 2016+ Version).

### `EP.Rate` (`ContParamCode = 0` — Multipliers)

| Index | Enum Name | Meaning & Live Example |
|---:|---|---|
| `0` | `GE_AttFc_` | General Attack Power multiplier |
| `1` | `GA1` | General Attack Power multiplier (alt) |
| `2` | `SK_AttFc_` | Skill Attack Power multiplier |
| `3` | `SA1` | Skill Attack Power multiplier (alt) |
| `4` | `FC_AttFc` | Force Attack Power multiplier |
| `5` | `GE_Stun` | Stun probability multiplier |
| `6` | `DefFc` | Defense Power multiplier (`ipdrw02` Berserker's Vial `-0.3`) |
| `7` | `FP_Consum` | FP consumption multiplier |
| `8` | `FC_CtDm_Tm` | Force cast time multiplier |
| `9` | `HP_Mx` | Max HP multiplier (`ipcsa22` BuildUp Potion `+0.2` / 180s) |
| `10` | `FP_Mx` | Max FP multiplier |
| `11` | `SP_Mx` | Max SP multiplier |
| `12` | `HP_Absorb` | HP drain / absorb multiplier |
| `13` | `FP_Absorb` | FP drain / absorb multiplier |
| `14` | `HP_Rev` | HP recovery multiplier (`ipqsa01` Queen Crook Leg Food, `ipqsa07`) |
| `15` | `FP_Rev` | FP recovery multiplier (`ipqsa01` Queen Crook Leg Food) |
| `16` | `SP_Rev` | SP recovery multiplier (`ipqsa01` Queen Crook Leg Food) |
| `17` | `Shield_Def` | Shield Defense multiplier |
| `18` | `HP_Potion_Rev` | HP Potion recovery multiplier |
| `19` | `FP_Potion_Rev` | FP Potion recovery multiplier |
| `20` | `SP_Potion_Rev` | SP Potion recovery multiplier |
| `21` | `Fg_Unit` | Bonus damage vs MAU/Unit |
| `22` | `Fg_Animus` | Bonus damage vs Animus |
| `23` | `FC_SiegeMode` | Siege Mode attack multiplier |
| `24` | `DEF_SiegeMode` | Siege Mode defense multiplier |
| `25` | `Part_Tol_` | Elemental Resistance multiplier |
| `26` | `PT1` | Elemental Resistance (Fire/Water/Earth/Wind slot 1) |
| `27` | `PT2` | Elemental Resistance (slot 2) |
| `28` | `PT3` | Elemental Resistance (slot 3) |
| `29` | `Fg_Lcr` | Launcher attack multiplier |
| `30` | `Fg_Def` | Defense multiplier (Fg) |
| `31` | `Fg_Rev` | Recovery multiplier (Fg) |
| `32` | `Potion_Inc_Fc` | Potion All Attack Power multiplier (`ipbad00` Adrenalin `+0.2`) |
| `33` | `Potion_Dec_Def` | Potion Defense multiplier (`ipbad00` Adrenalin `-0.1`) |
| `34` | `Potion_Exp_Rate` | Potion EXP Gain multiplier (`ipcsb01` `+0.5`, `ipcsb02` `+1.0`) |
| `35` | `Potion_Mastery_Rate` | Potion PT / Mastery Gain multiplier (`ipcsb03` `1.0`, `ipcsb04` `2.0`) |
| `36` | `Potion_Item_Drop_Rate` | Potion Item Drop Rate multiplier (`ipcsb06` `+0.5`, `ipcsb07` `+1.0`) |
| `37` | `Potion_Mine_Speed_Rate` | Potion Mining Speed multiplier (`ipcsb08` `2.0`, `ipcsb09` `4.0`) |
| `38` | `Skill_Exp_Rate` | Skill EXP Gain multiplier |
| `40` | `SP_Absorb` | SP drain / absorb multiplier |
| `41` | `Unit_AttFc_byMst_Close_Fc` | MAU Melee Attack by Mastery |
| `42` | `Unit_AttFc_byMst_Long_Fc` | MAU Ranged Attack by Mastery |
| `43` | `Unit_AttFc_byMst_FC` | MAU Force Attack by Mastery |
| `44` | `Unit_AttFc_byMst_Def_Fc` | MAU Defense by Mastery |
| `57` | `Animus_AttFc_ByMst_FC` | Animus Force Attack by Mastery |
| `58` | `Animus_AttFc_ByMst_GE` | Animus General Attack by Mastery |
| `59` | `Animus_AttFc_ByMst_SK` | Animus Skill Attack by Mastery |
| `60` | `Animus_AttFc_ByMst_GA1` | Animus General Attack (alt) by Mastery |
| `61` | `Animus_AttFc_ByMst_SA1` | Animus Skill Attack (alt) by Mastery |
| `62` | `Unit_Enchant_AttFc_byMst_Close_Fc` | AoP 2016 MAU Enchant Melee Attack |
| `63` | `Unit_Enchant_AttFc_byMst_Long_Fc` | AoP 2016 MAU Enchant Ranged Attack |
| `64` | `Unit_Enchant_AttFc_byMst_FC` | AoP 2016 MAU Enchant Force Attack |
| `65` | `Unit_Enchant_AttFc_byMst_Def_Fc` | AoP 2016 MAU Enchant Defense |

### `EP.Plus` (`ContParamCode = 1` — Flat Additive Bonuses)

| Index | Enum Name | Meaning & Live Example |
|---:|---|---|
| `0` | `GE_Hit_` | General Accuracy / Hit Rate |
| `1` | `GH1` | General Accuracy (alt) |
| `2` | `Lcr_Hit` | Launcher Accuracy |
| `3` | `GE_Avd` | Dodge / Evasion (`ipcsa31` Smart Potion `+10.0`) |
| `4` | `GE_Att_Dist_` | General Attack Range |
| `5` | `GAD1` | General Attack Range (alt) |
| `6` | `SK_Att_Dist_` | Skill Attack Range |
| `7` | `SAD1` | Skill Attack Range (alt) |
| `8` | `FC_Att_Dist` | Force Attack Range |
| `9` | `GE_Att_Spd_` | General Attack Speed |
| `10` | `GAS1` | General Attack Speed (alt) |
| `11` | `Lcr_Att_Spd` | Launcher Attack Speed |
| `12` | `SK_Spd` | Skill Cooldown / Delay (`ipcsa25` QuickSkill Potion `-3000.0`) |
| `13` | `FC_Spd` | Force Cast Speed |
| `14` | `GE_CrtExt` | Critical Rate (`ipcsa19` Critical Potion `+15.0`) |
| `15` | `Part_Tol_` | Elemental Resistance flat |
| `16` | `PT1` | Elemental Resistance flat (slot 1) |
| `17` | `PT2` | Elemental Resistance flat (slot 2) |
| `18` | `PT3` | Elemental Resistance flat (slot 3) |
| `19` | `SK_LvUp` | All Skill Levels +N |
| `20` | `Move_Run_Spd` | Movement / Run Speed (`iprun07` Swift Rune `+3.0`, `ipevn03` `+2.0`) |
| `21` | `Transparency` | Stealth / Transparency level |
| `22` | `Detect` | Stealth Detection level |
| `23` | `Anti_CtDm` | Anti-cast-interruption |
| `24` | `Know_WeakPoint` | Weakness / Critical penetration |
| `25` | `FP_Rev_Add` | Flat FP recovery bonus |
| `26` | `View_Circle` | Sight / Radar view radius |
| `27` | `Avoid_Con` | Debuff resistance / avoid rate |
| `28` | `Dst_Shd` | Shield block penetration |
| `29` | `DEF_ShdDefRate` | Shield block rate (`ipqsa13` DNA Capsule of Iron Armor `+5.0`) |
| `30` | `SK_HitRate` | Skill Hit Rate |
| `31` | `FC_HitRate` | Force Hit Rate |
| `32` | `HP_Per2Sec` | HP Regen per 2 sec (`ipdrw01` Poison `+700`, `ipqsa09` BloodSucker `+600`) |
| `33` | `FP_Per2Sec` | FP Regen per 2 sec |
| `34` | `SP_Per2Sec` | SP Regen per 2 sec (`ipqsa09` BloodSucker `+600`) |
| `35` | `DP_Max` | Max Defense Gauge |
| `36` | `Lcr_Att_Dist` | Launcher Attack Range |
| `37` | `All_AvdCrt` | Critical Evasion (all) |
| `38` | `Con_Eff_CancelRate` | Debuff cancel rate |
| `39` | `Fg_Crt` | Critical Rate (Fg) |
| `40` | `Potion_Inc_All_Hit` | Potion All Accuracy (`ipbco01` Composed Potion `+15.0`) |
| `41` | `Potion_Inc_Ignore_Sheild` | Potion Ignore Shield Block |

### `EP.State` (`ContParamCode = 2` — Status Effects)

| Index | Enum Name | Meaning & Live Example |
|---:|---|---|
| `0` | `SK_Att_Lck` | Skill Attack Lock (`iprun04` Restraint Rune) |
| `1` | `FC_Att_Lck` | Force Attack Lock (`iprun03` Oblivion Rune) |
| `2` | `SK_CtHp_Lck` | Healing Skill Lock |
| `3` | `FC_CtHp_Lck` | Healing Force Lock |
| `4` | `FC_CtDm_Lck` | Offensive Force Lock |
| `5` | `Stealth` | Stealth (`ipcsa28` Stealth Potion) |
| `6` | `Move_Lck` | Root / Immobilize (`ipdrw03` Cast Net) |
| `7` | `Run_Lck` | Slow / Disable Sprint |
| `8` | `Abs_Avd` | Absolute Avoid (100% dodge) |
| `9` | `Abs_Crt` | Absolute Critical (100% crit) |
| `10` | `Rev_Lck` | Heal Lock |
| `11` | `Dst_No_Shd` | Ignore Shield |
| `12` | `Dst_No_Def` | Ignore Defense |
| `13` | `Dst_Make_Stun` | Stun |
| `14` | `Res_Att` | Reflect Attack |
| `15` | `HP_Rcv_Lck` | HP Recovery Lock |
| `16` | `FP_Rcv_Lck` | FP Recovery Lock |
| `17` | `SP_Rcv_Lck` | SP Recovery Lock |
| `18` | `View_Lck` | Blind (`iprun05` Darkness Rune) |
| `19` | `Tol_Minus` | Tolerance Debuff |
| `20` | `Stone_Lck` | Petrify (`iprun01` Exile Rune, `iprun09` Defense Rune) |
| `21` | `Suspend_Lck` | Freeze |
| `22` | `Force_Shield` | Force Shield |
| `23` | `Find_Trap` | Trap Detector (`ipftr01`, `ipftr02`) |
| `24` | `Solitude` | Solitude / Lone Wolf (`ipwem01`) |
| `25` | `Remove_CtDm_Lck` | Remove Offensive Cast Lock |
| `26` | `Invisible` | Invisible (`ipcsb16` Invisible Potion) |
| `28` | `Invincible` | Invincible (`ipsup01` Insuperable Movement Potion) |

### `EP.Have` (Passive / Inventory Flags — Jades, Charms, Event Items)

Indices `0..91` from `EffectParameter.lua` (`_EFF_HAVE`):
- `0..11`: `Gamble_Prof`, `Trade_Prof`, `Exp_Prof`, `Chat_All_Race`, `Equip_Lv_Up`, `Exp_Prof_Event_Item1`, `Mastery_Prof`, `Mining_Speed_Prof`, `Item_Drop_Prof`, `Exp_Prof_Event_Item2`, `Trade_Buy_Prof`, `Trade_Sell_Prof`
- `12..27`: `HP_Auto_Recover`, `FP_Auto_Recover`, `SP_Auto_Recover`, `HP_Max_Inc`, `FP_Max_Inc`, `SP_Max_Inc`, `All_Fc_Inc`, `Near_GE_Fc`, `Near_SK_Fc`, `Far_GE_Fc`, `Far_SK_Fc`, `FC_Att_Fc`, `All_Def_Fc`, `Att_Dam_To_HP`, `Att_Dam_To_FP`, `Att_Dam_To_SP`
- `28..37`: `AP_Rate`, `Near_AttFc_Add_Unit`, `Far_AttFc_Add_Unit`, `FC_AttFc_Add_Unit`, `Def_Fc_Add_Unit`, `Animus_AttFc`, `Animus_Near_GE_AttFc`, `Animus_Near_SK_AttFc`, `Animus_Far_AttFc`, `Animus_Far_SK_AttFc`
- `38..58`: `GE_AttFc_Inc_Cont`, `SK_Dist_Inc_Cont`, `Anti_CtDm_Cont`, `Move_Spd_Inc_Cont`, `Avd_Att_Ret_Dam`, `Near_Hit_Rate`, `Far_Hit_Rate`, `FC_Hit_Rate`, `SK_Hit_Rate`, `Extend_Crt_Zone`, `All_Hit_Rate`, `All_Avd_Rate`, `Name_Hide`, `Resurrect_Of_Recvr`, `Mob_Lv_Lmt_Extend`, `Party_Mk_Lv_Extend`, `Return_Dam_Cont`, `Scroll_Lmt_Cancel`, `All_Att_Avd`, `Def_Block_Inc`, `No_Delay_Potion`
- `59..65`: `Close_Mast_Inc`, `Long_Mast_Inc`, `FC_Mast_Inc`, `Def_Mast_Inc`, `Shld_Mast_Inc`, `Animus_Mast_Inc`, `Unit_Mast_Inc`
- `71..83`: `Exp_Prof_Event_Item3`, `Exp_Prof_Event_Item4`, `Drop_Prof_Item1`, `Drop_Prof_Item2`, `Drop_Prof_Item3`, `Detect_Jade`, `Cont_Dem_Time_Dec`, `Dst_No_Shd_Rate`, `Mugi_Talic_Eff`, `Grace_Talic_Eff`, `Magnetic_Jade`, `Mastery_Prof_OverLap`, `AUTO_LOOT_JADE`
- `88..91`: `Near_Enchant_Unit`, `Far_Enchant_Unit`, `FC_Enchant_Unit`, `Def_Enchant_Unit`
