-- ============================================================================
-- System_Mod_MaxStackSize.lua
-- System Logic Loader for Max Stack Size
-- ============================================================================

System_Mod_MaxStackSize = System_Mod_MaxStackSize or {}

function System_Mod_MaxStackSize.Init()
    local NATIVE_CAP   = 99
    local VERSION_455  = 200
    local PHYSICAL_MAX = 255

    -- Load User Config from Mods folder
    local configPath = "Synaptix/Mods/Mod_MaxStackSize.lua"
    pcall(dofile, configPath)

    local cfg = _G.MaxStackSizeConfig or {}
    local rawVal = tonumber(cfg.MaxStack) or VERSION_455

    if rawVal > PHYSICAL_MAX then
        print(string.format("[Synaptix::MaxStack] ERROR: MaxStack (%d) exceeds physical Tier 1 ceiling (255)! Clamped to 255.", rawVal))
        rawVal = PHYSICAL_MAX
    elseif rawVal < 1 then
        print(string.format("[Synaptix::MaxStack] ERROR: Invalid MaxStack (%d)! Fallback to 99.", rawVal))
        rawVal = NATIVE_CAP
    end

    -- Global state consumed by C++ Synaptix-core
    _G.MaxStackConfig = {
        MaxStack = rawVal
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format("[Synaptix::MaxStack] Configured Max Stack Size: %d (Physical Cap: 255)", rawVal))
    end
end

return System_Mod_MaxStackSize
