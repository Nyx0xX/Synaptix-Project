-- System_Mod_PlayerMoneyLimit.lua
-- System Logic Loader for Player Money Limits

System_Mod_PlayerMoneyLimit = System_Mod_PlayerMoneyLimit or {}

function System_Mod_PlayerMoneyLimit.Init()
    -- Native defaults if config is missing or invalid
    local NATIVE_DALANT = 2000000000
    local NATIVE_GOLD   = 500000
    local PHYSICAL_MAX  = 4294967295

    -- Load User Config from the correct folder (Mods)
    local configPath = "Synaptix/Mods/Mod_PlayerMoneyLimit.lua"
    local status, err = pcall(dofile, configPath)
    
    local config = _G.PlayerMoneyLimitConfig or {}
    
    -- Populate the global state that C++ will read
    _G.PlayerLimitConfig = {
        MaxDalant = math.min(tonumber(config.MaxDalant) or NATIVE_DALANT, PHYSICAL_MAX),
        MaxGold   = math.min(tonumber(config.MaxGold) or NATIVE_GOLD, PHYSICAL_MAX)
    }

    if Synaptix.DebugMode or Synaptix.CoreMode == 2 then
        print("[Synaptix::PlayerLimit] Configured Hybrid Limits:")
        print(string.format(" >> Max Dalant:        %u", _G.PlayerLimitConfig.MaxDalant))
        print(string.format(" >> Max Gold:          %u", _G.PlayerLimitConfig.MaxGold))
    end
end

return System_Mod_PlayerMoneyLimit
