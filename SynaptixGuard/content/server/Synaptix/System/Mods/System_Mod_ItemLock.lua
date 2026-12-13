-- ============================================================================
-- System_Mod_ItemLock.lua
-- System Logic Loader for Item Lock System
-- ============================================================================

System_Mod_ItemLock = System_Mod_ItemLock or {}

function System_Mod_ItemLock.Init()
    -- 1. Check master switch in Config/ModConfig.lua
    local def = _G.ModConfig and _G.ModConfig.ItemLock
    local mode = (type(def) == "table") and def.mode or def
    if mode ~= "enable" then
        System_Mod_ItemLock.Config = {
            Enabled            = false,
            UnlockDelaySeconds = 0,
            AllowEquipToggle   = true,
            LogOperations      = false,
        }
        if apply_item_lock_policy then
            apply_item_lock_policy()
        end
        return
    end

    -- 2. Load user configuration
    local configPath = "Synaptix/Mods/Mod_ItemLock.lua"
    pcall(dofile, configPath)

    local cfg = _G.ItemLockConfig or {}
    local delay = 0
    if cfg.UnlockDelaySeconds ~= nil then
        delay = tonumber(cfg.UnlockDelaySeconds) or 0
    end
    if delay < 0 then
        delay = 0
    end

    System_Mod_ItemLock.Config = {
        Enabled            = true,
        UnlockDelaySeconds = delay,
        AllowEquipToggle   = (cfg.AllowEquipToggle ~= false),
        LogOperations      = (cfg.LogOperations == true),
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format("[Synaptix::ItemLock] Configured Unlock Delay: %d seconds (%d minutes)", delay, math.floor(delay / 60)))
    end

    if apply_item_lock_policy then
        apply_item_lock_policy()
    end
end

-- Execute initialization
System_Mod_ItemLock.Init()

return System_Mod_ItemLock
