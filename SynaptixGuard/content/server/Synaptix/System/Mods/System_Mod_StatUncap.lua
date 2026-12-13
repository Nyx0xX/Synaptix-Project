-- ============================================================================
-- System_Mod_StatUncap.lua
-- System Logic Loader for Stat Uncap Mod
-- ============================================================================

System_Mod_StatUncap = System_Mod_StatUncap or {}

function System_Mod_StatUncap.Init()
    local INT_MAX = 2147483647
    local DEFAULT_STAT_CAP = 2000000000
    local DEFAULT_DMG_CAP  = 65535

    -- 1. Load User Config from Mods folder
    local configPath = "Synaptix/Mods/Mod_StatUncap.lua"
    pcall(dofile, configPath)

    local cfg = _G.StatUncapConfig or {}

    local function sanitize(val, defaultVal, maxVal)
        local n = tonumber(val) or defaultVal
        if n > maxVal then n = maxVal end
        if n < 1 then n = 1 end
        return n
    end

    _G.StatUncapConfig = {
        MaxHP              = sanitize(cfg.MaxHP, DEFAULT_STAT_CAP, INT_MAX),
        MaxFP              = sanitize(cfg.MaxFP, DEFAULT_STAT_CAP, INT_MAX),
        MaxSP              = sanitize(cfg.MaxSP, DEFAULT_STAT_CAP, INT_MAX),
        MaxDP              = sanitize(cfg.MaxDP, DEFAULT_STAT_CAP, INT_MAX),
        MaxDefense         = sanitize(cfg.MaxDefense, DEFAULT_STAT_CAP, INT_MAX),
        MaxPhysicalAttack  = sanitize(cfg.MaxPhysicalAttack, DEFAULT_STAT_CAP, INT_MAX),
        MaxForceAttack     = sanitize(cfg.MaxForceAttack, DEFAULT_STAT_CAP, INT_MAX),
        MaxSingleHitDamage = sanitize(cfg.MaxSingleHitDamage, DEFAULT_DMG_CAP, INT_MAX),
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format("[Synaptix::StatUncap] Initialized: MaxHP=%d, MaxFP=%d, MaxSP=%d, MaxDP=%d",
            _G.StatUncapConfig.MaxHP, _G.StatUncapConfig.MaxFP, _G.StatUncapConfig.MaxSP, _G.StatUncapConfig.MaxDP))
    end
end

return System_Mod_StatUncap
