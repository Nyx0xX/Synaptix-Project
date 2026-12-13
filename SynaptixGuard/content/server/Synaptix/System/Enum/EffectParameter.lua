-- ============================================================
-- EFFECT PARAMETER ENUMS
-- Synaptix System | Complete AoP 2016+ Version
-- ============================================================
-- EP.Rate  = Attack/Defense multipliers
-- EP.Plus  = Additive bonuses (hit, avoid, speed)
-- EP.Have  = Boolean effects (buffs, abilities)
-- EP.State = Status effects (locks, stuns)
-- EP.Temp  = Instant potion effects (PotionItemEffect TempEffectType)
-- ============================================================

local EP = {}
EP.Rate  = {}
EP.Plus  = {}
EP.Have  = {}
EP.State = {}
EP.Temp  = {}

-- ============================================================
-- RATE (Multipliers)
-- ============================================================

EP.Rate.GE_AttFc_                       = 0
EP.Rate.GA1                             = 1
EP.Rate.SK_AttFc_                       = 2
EP.Rate.SA1                             = 3
EP.Rate.FC_AttFc                        = 4
EP.Rate.GE_Stun                         = 5
EP.Rate.DefFc                           = 6
EP.Rate.FP_Consum                       = 7
EP.Rate.FC_CtDm_Tm                      = 8
EP.Rate.HP_Mx                           = 9
EP.Rate.FP_Mx                           = 10
EP.Rate.SP_Mx                           = 11
EP.Rate.HP_Absorb                       = 12
EP.Rate.FP_Absorb                       = 13
EP.Rate.HP_Rev                          = 14
EP.Rate.FP_Rev                          = 15
EP.Rate.SP_Rev                          = 16
EP.Rate.Shield_Def                      = 17
EP.Rate.HP_Potion_Rev                   = 18
EP.Rate.FP_Potion_Rev                   = 19
EP.Rate.SP_Potion_Rev                   = 20
EP.Rate.Fg_Unit                         = 21
EP.Rate.Fg_Animus                       = 22
EP.Rate.FC_SiegeMode                    = 23
EP.Rate.DEF_SiegeMode                   = 24
EP.Rate.Part_Tol_                       = 25
EP.Rate.PT1                             = 26
EP.Rate.PT2                             = 27
EP.Rate.PT3                             = 28
EP.Rate.Fg_Lcr                          = 29
EP.Rate.Fg_Def                          = 30
EP.Rate.Fg_Rev                          = 31
EP.Rate.Potion_Inc_Fc                   = 32
EP.Rate.Potion_Dec_Def                  = 33
EP.Rate.Potion_Exp_Rate                 = 34
EP.Rate.Potion_Mastery_Rate             = 35
EP.Rate.Potion_Item_Drop_Rate           = 36
EP.Rate.Potion_Mine_Speed_Rate          = 37
EP.Rate.Skill_Exp_Rate                  = 38
EP.Rate.SP_Absorb                       = 40
EP.Rate.Unit_AttFc_byMst_Close_Fc       = 41
EP.Rate.Unit_AttFc_byMst_Long_Fc        = 42
EP.Rate.Unit_AttFc_byMst_FC             = 43
EP.Rate.Unit_AttFc_byMst_Def_Fc         = 44
EP.Rate.Animus_AttFc_ByMst_FC           = 57
EP.Rate.Animus_AttFc_ByMst_GE           = 58
EP.Rate.Animus_AttFc_ByMst_SK           = 59
EP.Rate.Animus_AttFc_ByMst_GA1          = 60
EP.Rate.Animus_AttFc_ByMst_SA1          = 61
-- AoP 2016
EP.Rate.Unit_Enchant_AttFc_byMst_Close_Fc = 62
EP.Rate.Unit_Enchant_AttFc_byMst_Long_Fc  = 63
EP.Rate.Unit_Enchant_AttFc_byMst_FC       = 64
EP.Rate.Unit_Enchant_AttFc_byMst_Def_Fc   = 65

-- ============================================================
-- PLUS (Additive Bonuses)
-- ============================================================

EP.Plus.GE_Hit_                         = 0
EP.Plus.GH1                             = 1
EP.Plus.Lcr_Hit                         = 2
EP.Plus.GE_Avd                          = 3
EP.Plus.GE_Att_Dist_                    = 4
EP.Plus.GAD1                            = 5
EP.Plus.SK_Att_Dist_                    = 6
EP.Plus.SAD1                            = 7
EP.Plus.FC_Att_Dist                     = 8
EP.Plus.GE_Att_Spd_                     = 9
EP.Plus.GAS1                            = 10
EP.Plus.Lcr_Att_Spd                     = 11
EP.Plus.SK_Spd                          = 12
EP.Plus.FC_Spd                          = 13
EP.Plus.GE_CrtExt                       = 14
EP.Plus.Part_Tol_                       = 15
EP.Plus.PT1                             = 16
EP.Plus.PT2                             = 17
EP.Plus.PT3                             = 18
EP.Plus.SK_LvUp                         = 19
EP.Plus.Move_Run_Spd                    = 20
EP.Plus.Transparency                    = 21
EP.Plus.Detect                          = 22
EP.Plus.Anti_CtDm                       = 23
EP.Plus.Know_WeakPoint                  = 24
EP.Plus.FP_Rev_Add                      = 25
EP.Plus.View_Circle                     = 26
EP.Plus.Avoid_Con                       = 27
EP.Plus.Dst_Shd                         = 28
EP.Plus.DEF_ShdDefRate                  = 29
EP.Plus.SK_HitRate                      = 30
EP.Plus.FC_HitRate                      = 31
EP.Plus.HP_Per2Sec                      = 32
EP.Plus.FP_Per2Sec                      = 33
EP.Plus.SP_Per2Sec                      = 34
EP.Plus.DP_Max                          = 35
EP.Plus.Lcr_Att_Dist                    = 36
EP.Plus.All_AvdCrt                      = 37
EP.Plus.Con_Eff_CancelRate              = 38
EP.Plus.Fg_Crt                          = 39
EP.Plus.Potion_Inc_All_Hit              = 40
EP.Plus.Potion_Inc_Ignore_Sheild        = 41

-- ============================================================
-- HAVE (Boolean Effects & Buffs)
-- ============================================================

EP.Have.Gamble_Prof                     = 0
EP.Have.Trade_Prof                      = 1
EP.Have.Exp_Prof                        = 2
EP.Have.Chat_All_Race                   = 3
EP.Have.Equip_Lv_Up                     = 4
EP.Have.Exp_Prof_Event_Item1            = 5
EP.Have.Mastery_Prof                    = 6
EP.Have.Mining_Speed_Prof               = 7
EP.Have.Item_Drop_Prof                  = 8
EP.Have.Exp_Prof_Event_Item2            = 9
EP.Have.Trade_Buy_Prof                  = 10
EP.Have.Trade_Sell_Prof                 = 11
EP.Have.HP_Auto_Recover                 = 12
EP.Have.FP_Auto_Recover                 = 13
EP.Have.SP_Auto_Recover                 = 14
EP.Have.HP_Max_Inc                      = 15
EP.Have.FP_Max_Inc                      = 16
EP.Have.SP_Max_Inc                      = 17
EP.Have.All_Fc_Inc                      = 18
EP.Have.Near_GE_Fc                      = 19
EP.Have.Near_SK_Fc                      = 20
EP.Have.Far_GE_Fc                       = 21
EP.Have.Far_SK_Fc                       = 22
EP.Have.FC_Att_Fc                       = 23
EP.Have.All_Def_Fc                      = 24
EP.Have.Att_Dam_To_HP                   = 25
EP.Have.Att_Dam_To_FP                   = 26
EP.Have.Att_Dam_To_SP                   = 27
EP.Have.AP_Rate                         = 28
EP.Have.Near_AttFc_Add_Unit             = 29
EP.Have.Far_AttFc_Add_Unit              = 30
EP.Have.FC_AttFc_Add_Unit               = 31
EP.Have.Def_Fc_Add_Unit                 = 32
EP.Have.Animus_AttFc                    = 33
EP.Have.Animus_Near_GE_AttFc            = 34
EP.Have.Animus_Near_SK_AttFc            = 35
EP.Have.Animus_Far_AttFc                = 36
EP.Have.Animus_Far_SK_AttFc             = 37
EP.Have.GE_AttFc_Inc_Cont               = 38
EP.Have.SK_Dist_Inc_Cont                = 39
EP.Have.Anti_CtDm_Cont                  = 40
EP.Have.Move_Spd_Inc_Cont               = 41
EP.Have.Avd_Att_Ret_Dam                 = 42
EP.Have.Near_Hit_Rate                   = 43
EP.Have.Far_Hit_Rate                    = 44
EP.Have.FC_Hit_Rate                     = 45
EP.Have.SK_Hit_Rate                     = 46
EP.Have.Extend_Crt_Zone                 = 47
EP.Have.All_Hit_Rate                    = 48
EP.Have.All_Avd_Rate                    = 49
EP.Have.Name_Hide                       = 50
EP.Have.Resurrect_Of_Recvr              = 51
EP.Have.Mob_Lv_Lmt_Extend               = 52
EP.Have.Party_Mk_Lv_Extend              = 53
EP.Have.Return_Dam_Cont                 = 54
EP.Have.Scroll_Lmt_Cancel               = 55
EP.Have.All_Att_Avd                     = 56
EP.Have.Def_Block_Inc                   = 57
EP.Have.No_Delay_Potion                 = 58
EP.Have.Close_Mast_Inc                  = 59
EP.Have.Long_Mast_Inc                   = 60
EP.Have.FC_Mast_Inc                     = 61
EP.Have.Def_Mast_Inc                    = 62
EP.Have.Shld_Mast_Inc                   = 63
EP.Have.Animus_Mast_Inc                 = 64
EP.Have.Unit_Mast_Inc                   = 65
EP.Have.Exp_Prof_Event_Item3            = 71
EP.Have.Exp_Prof_Event_Item4            = 72
EP.Have.Drop_Prof_Item1                 = 73
EP.Have.Drop_Prof_Item2                 = 74
EP.Have.Drop_Prof_Item3                 = 75
EP.Have.Detect_Jade                     = 76
EP.Have.Cont_Dem_Time_Dec               = 77
EP.Have.Dst_No_Shd_Rate                 = 78
EP.Have.Mugi_Talic_Eff                  = 79
EP.Have.Grace_Talic_Eff                 = 80
EP.Have.Magnetic_Jade                   = 81  -- 2232+
EP.Have.Mastery_Prof_OverLap            = 82  -- 2232+
EP.Have.AUTO_LOOT_JADE                  = 83  -- AoP Magnetic Jade
EP.Have.Near_Enchant_Unit               = 88  -- AoP 2016
EP.Have.Far_Enchant_Unit                = 89
EP.Have.FC_Enchant_Unit                 = 90
EP.Have.Def_Enchant_Unit                = 91

-- ============================================================
-- STATE (Status Effects)
-- ============================================================

EP.State.SK_Att_Lck                     = 0
EP.State.FC_Att_Lck                     = 1
EP.State.SK_CtHp_Lck                    = 2
EP.State.FC_CtHp_Lck                    = 3
EP.State.FC_CtDm_Lck                    = 4
EP.State.Stealth                        = 5
EP.State.Move_Lck                       = 6   -- Root
EP.State.Run_Lck                        = 7   -- Slow
EP.State.Abs_Avd                        = 8   -- Absolute Avoid
EP.State.Abs_Crt                        = 9   -- Absolute Critical
EP.State.Rev_Lck                        = 10  -- Heal Lock
EP.State.Dst_No_Shd                     = 11  -- Ignore Shield
EP.State.Dst_No_Def                     = 12  -- Ignore Defense
EP.State.Dst_Make_Stun                  = 13  -- Stun
EP.State.Res_Att                        = 14  -- Reflect Attack
EP.State.HP_Rcv_Lck                     = 15  -- HP Recovery Lock
EP.State.FP_Rcv_Lck                     = 16  -- FP Recovery Lock
EP.State.SP_Rcv_Lck                     = 17  -- SP Recovery Lock
EP.State.View_Lck                       = 18  -- Blind
EP.State.Tol_Minus                      = 19  -- Tolerance Debuff
EP.State.Stone_Lck                      = 20  -- Petrify
EP.State.Suspend_Lck                    = 21  -- Freeze
EP.State.Force_Shield                   = 22
EP.State.Find_Trap                      = 23
EP.State.Solitude                       = 24
EP.State.Remove_CtDm_Lck                = 25
EP.State.Invisible                      = 26
EP.State.Invincible                     = 28

-- ============================================================
-- TEMP (Instant Potion Effects — PotionItemEffect TempEffectType)
-- ============================================================

EP.Temp.Convert_Rune                    = 27
EP.Temp.Disjoint_All_Buff               = 28
EP.Temp.Escape_Rune                     = 30
EP.Temp.Defense_Gauge_Rev               = 31
EP.Temp.Destruction_Rune                = 35
EP.Temp.HP_Rev                          = 37
EP.Temp.FP_Rev                          = 38
EP.Temp.SP_Rev                          = 39
EP.Temp.Cure_Debuff_Half                = 40
EP.Temp.Chaos_State                     = 43
EP.Temp.Chaos_Cure                      = 44
EP.Temp.Class_Redefine                  = 45
EP.Temp.Nuclear_Cure                    = 46
EP.Temp.Name_Change                     = 47
EP.Temp.Summon_Recall                   = 48
EP.Temp.Teleport_To_Player              = 49
EP.Temp.Exp_Gain_Pct                    = 50
EP.Temp.Exp_Gain_Flat                   = 51
EP.Temp.Revive_On_Spot                  = 52
EP.Temp.Potion_Buff_Expand              = 53
EP.Temp.Warehouse_Expand                = 54
EP.Temp.Favored_Cure                    = 55
EP.Temp.Favored_Freedom                 = 56
EP.Temp.Gold_Point                      = 57
EP.Temp.PT_Release_Melee                = 58
EP.Temp.PT_Release_Range                = 59
EP.Temp.PT_Release_Defense              = 60
EP.Temp.PT_Release_Force                = 61
EP.Temp.PT_Release_Shield               = 62
EP.Temp.PT_Release_Special              = 63
EP.Temp.PT_Release_All                  = 64
EP.Temp.Insuperable_Summon              = 70
EP.Temp.Insuperable_Move                = 71
EP.Temp.Quick_Revive                    = 72
EP.Temp.Full_Recovery                   = 73
EP.Temp.Neutralize_Debuffs              = 74
EP.Temp.Battle_Summon                   = 75
EP.Temp.Wedding_Recall                  = 76

-- ============================================================
-- LEGACY GLOBAL (Backward Compatibility)
-- ============================================================

_EFF_HAVE = EP.Have

-- ============================================================

if Synaptix.DebugMode then print("[System] EffectParameter Loaded.") end
return EP
