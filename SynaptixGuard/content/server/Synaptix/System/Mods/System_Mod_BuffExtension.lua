-- =========================================================
-- SYSTEM MOD: BUFF EXTENSION BOOTSTRAPPER
-- =========================================================
-- Enforces hard slot limits (8..16), merges Mod_BuffExtension
-- user config, and pushes the policy snapshot to C++ via
-- apply_buff_extension_policy().

System_Mod_BuffExtension = {
    HARD_MIN_SLOTS = 8,
    HARD_MAX_SLOTS = 16,

    Config = {
        Enabled          = false,
        MaxHelpSlots     = 8,
        MaxDmgSlots      = 8,
        MinPlayerLevel   = 1,
        Persist          = true,
        LogExpansion     = false,
        UnremoveableList = {},
    },

    Init = function()
        local def = _G.ModConfig and _G.ModConfig.BuffExtension
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            System_Mod_BuffExtension.Config.Enabled = false
            System_Mod_BuffExtension.Config.MaxHelpSlots = 8
            System_Mod_BuffExtension.Config.MaxDmgSlots = 8
            if apply_buff_extension_policy then
                apply_buff_extension_policy()
            end
            return
        end

        local user = _G.Mod_BuffExtension
        if type(user) ~= "table" then
            print("[Synaptix::BuffExtension] Warning: Mod_BuffExtension user config not found; using defaults (16h/8d).")
            user = {}
        end

        local cfg = System_Mod_BuffExtension.Config
        cfg.Enabled = (user.Enabled ~= false)

        local helpSlots = math.floor(tonumber(user.MaxHelpSlots) or 16)
        cfg.MaxHelpSlots = math.max(System_Mod_BuffExtension.HARD_MIN_SLOTS,
                           math.min(helpSlots, System_Mod_BuffExtension.HARD_MAX_SLOTS))

        local dmgSlots = math.floor(tonumber(user.MaxDmgSlots) or 8)
        cfg.MaxDmgSlots = math.max(System_Mod_BuffExtension.HARD_MIN_SLOTS,
                          math.min(dmgSlots, System_Mod_BuffExtension.HARD_MAX_SLOTS))

        local minLv = math.floor(tonumber(user.MinPlayerLevel) or 1)
        cfg.MinPlayerLevel = math.max(1, minLv)

        cfg.Persist = (user.Persist ~= false)
        cfg.LogExpansion = (user.LogExpansion == true)

        cfg.UnremoveableList = {}
        if type(user.UnremoveableList) == "table" then
            for k, v in pairs(user.UnremoveableList) do
                if v then
                    local numId = tonumber(k)
                    if numId then
                        cfg.UnremoveableList[numId] = true
                    end
                end
            end
        end

        if apply_buff_extension_policy then
            apply_buff_extension_policy()
        end

        if Synaptix and (Synaptix.DebugMode or (Synaptix.CoreMode and Synaptix.CoreMode >= 1)) then
            print("[Synaptix::BuffExtension] Configured: enabled=" .. tostring(cfg.Enabled) ..
                  " help=" .. tostring(cfg.MaxHelpSlots) ..
                  " dmg=" .. tostring(cfg.MaxDmgSlots) ..
                  " persist=" .. tostring(cfg.Persist))
        end
    end
}

return System_Mod_BuffExtension
