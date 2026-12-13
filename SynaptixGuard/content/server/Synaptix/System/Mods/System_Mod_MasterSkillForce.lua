-- =========================================================
-- System_Mod: MasterSkillForce (Engine Logic)
-- =========================================================
-- Internal handler for Master Skill & Force Bypass.
-- This file manages system-level initialization for the bypass mod.

System_Mod_MasterSkillForce = System_Mod_MasterSkillForce or {}

function System_Mod_MasterSkillForce.Init()
    -- Ensure user mod is enabled (unified config: read .mode)
    local def = _G.ModConfig and _G.ModConfig.MasterSkillForce
    local mode = (type(def) == "table") and def.mode or def
    if mode == "enable" then
        if Synaptix.DebugMode then
            print("[System::MasterSkillForce] Active (Bypassing server-side mastery lock)")
        end
    end
end

-- Execute Initialization
System_Mod_MasterSkillForce.Init()
