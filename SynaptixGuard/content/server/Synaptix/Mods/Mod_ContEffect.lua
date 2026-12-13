-- =========================================================
-- SYNAPTIX MOD: CONTINUOUS EFFECT EXPANSION (13 SLOTS)
-- =========================================================
-- This mod expands the server's buff/debuff limit to 13 slots.
-- Use this file to configure user-level limits and behavior.

_G.Mod_ContEffect = {
    Enabled         = true,     -- Master Switch (Requires ZoneServer Restart)
    
    -- Buff Slots (Help Continuous Force)
    -- Target: 8 to 13
    MaxHelpSlots    = 13,       
    
    -- Debuff Slots (Damage Continuous Force)
    -- Target: 8 to 13
    MaxDmgSlots     = 13,       
    
    -- Minimum Player Level required to unlock extra slots
    MinPlayerLevel  = 1,        
    
    -- List of Skill IDs that cannot be removed via Right Click (Cancel)
    -- Formatting: [SkillID] = true,
    UnremoveableList = {
        -- [123] = true, -- Example Skill ID
    },
    
    -- Log configuration
    LogExpansion    = true,     -- Log when a player receives a buff in slot 8-12
}

return _G.Mod_ContEffect
