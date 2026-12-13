-- =========================================================
-- SYSTEM MOD: CONTINUOUS EFFECT BOOTSTRAPPER
-- =========================================================
-- This file acts as the regulator for the Buff Expansion Mod.
-- It enforces hard limits (8-13) and merges User Configurations.

System_Mod_ContEffect = {
    -- The absolute maximum number of slots allowed by the Shadow Array
    -- Changing this requires a re-patch of the ZoneServer binary.
    HARD_LIMIT = 13,
    
    -- Active Configuration (Merged)
    Config = {
        Enabled         = false,
        MaxHelpSlots    = 8,
        MaxDmgSlots     = 8,
        MinPlayerLevel  = 1,
        UnremoveableList = {}
    },

    -- [INITIALIZATION]
    -- Called automatically by Synaptix Modular Init
    Init = function()
        -- 1. Check if mod is enabled in ModConfig.lua (unified: read .mode)
        local def = _G.ModConfig and _G.ModConfig.ContEffect
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            return 
        end

        -- 2. Verify User Config table exists
        if not Mod_ContEffect then 
            print("[Synaptix::BuffEngine] Warning: Mod_ContEffect user config not found.")
            return 
        end

        -- 3. Apply User Configuration with Hard Limits
        System_Mod_ContEffect.Config.Enabled = Mod_ContEffect.Enabled
        
        -- Cap MaxHelpSlots between 8 and HARD_LIMIT
        local userHelp = math.floor(Mod_ContEffect.MaxHelpSlots or 8)
        System_Mod_ContEffect.Config.MaxHelpSlots = math.max(8, math.min(userHelp, System_Mod_ContEffect.HARD_LIMIT))
        
        -- Cap MaxDmgSlots between 8 and HARD_LIMIT
        local userDmg = math.floor(Mod_ContEffect.MaxDmgSlots or 8)
        System_Mod_ContEffect.Config.MaxDmgSlots = math.max(8, math.min(userDmg, System_Mod_ContEffect.HARD_LIMIT))
        
        System_Mod_ContEffect.Config.MinPlayerLevel = Mod_ContEffect.MinPlayerLevel or 1
        System_Mod_ContEffect.Config.UnremoveableList = type(Mod_ContEffect.UnremoveableList) == "table" and Mod_ContEffect.UnremoveableList or {}

        -- 4. Logging for transparency
        if Synaptix.DebugMode or Synaptix.CoreMode >= 1 then
            print("[Synaptix::BuffEngine] Configured: " .. 
                  System_Mod_ContEffect.Config.MaxHelpSlots .. "h/" .. 
                  System_Mod_ContEffect.Config.MaxDmgSlots .. "d slots enabled.")
        end
    end
}

return System_Mod_ContEffect
