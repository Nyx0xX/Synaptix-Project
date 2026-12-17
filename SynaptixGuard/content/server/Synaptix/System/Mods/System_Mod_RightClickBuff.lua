-- =========================================================
-- SYSTEM MOD: RIGHT-CLICK REMOVE BUFF BOOTSTRAPPER
-- =========================================================
-- This file acts as the regulator for Right-Click Buff Cancellation.
-- It merges User Configurations, enforces rate limits, unions deny lists,
-- and calls the C++ engine snapshot via apply_right_click_buff_policy().

System_Mod_RightClickBuff = {
    HARD_MAX_RATE = 20,

    Config = {
        Enabled         = true,
        AllowHelp       = true,
        AllowHarmful    = false,
        DefaultAllow    = true,
        RateLimitPerSec = 5,
        LogRemoved      = true,
        LogDenied       = false,
        Override        = {},
        DenyEffectCode  = {},
        DenySkillIndex  = {}
    },

    Init = function()
        -- 1. Check if mod is enabled in ModConfig.lua
        local def = _G.ModConfig and _G.ModConfig.RightClickBuff
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            System_Mod_RightClickBuff.Config.Enabled = false
            if apply_right_click_buff_policy then
                apply_right_click_buff_policy()
            end
            return
        end

        local user = _G.Mod_RightClickBuff or {}

        -- 2. Merge user flags
        System_Mod_RightClickBuff.Config.Enabled = (user.Enabled ~= false)
        System_Mod_RightClickBuff.Config.AllowHelp = (user.AllowHelp ~= false)
        System_Mod_RightClickBuff.Config.AllowHarmful = (user.AllowHarmful ~= false)
        System_Mod_RightClickBuff.Config.DefaultAllow = (user.DefaultAllow ~= false)

        -- Clamp RateLimitPerSec
        local rate = math.floor(user.RateLimitPerSec or 5)
        System_Mod_RightClickBuff.Config.RateLimitPerSec = math.max(1, math.min(rate, System_Mod_RightClickBuff.HARD_MAX_RATE))

        System_Mod_RightClickBuff.Config.LogRemoved = (user.LogRemoved ~= false)
        System_Mod_RightClickBuff.Config.LogDenied = (user.LogDenied == true)

        -- Shallow copy / clone tables
        System_Mod_RightClickBuff.Config.Override = {}
        if type(user.Override) == "table" then
            for k, v in pairs(user.Override) do
                System_Mod_RightClickBuff.Config.Override[tonumber(k) or k] = v
            end
        end

        System_Mod_RightClickBuff.Config.DenyEffectCode = {}
        if type(user.DenyEffectCode) == "table" then
            for k, v in pairs(user.DenyEffectCode) do
                if v then
                    System_Mod_RightClickBuff.Config.DenyEffectCode[tonumber(k) or k] = true
                end
            end
        end

        System_Mod_RightClickBuff.Config.DenySkillIndex = {}
        if type(user.DenySkillIndex) == "table" then
            for k, v in pairs(user.DenySkillIndex) do
                if v then
                    System_Mod_RightClickBuff.Config.DenySkillIndex[tonumber(k) or k] = true
                end
            end
        end

        -- 3. Union UnremoveableList from BuffExtension (preferred) with fallback to legacy ContEffect
        local unremoveable = (_G.System_Mod_BuffExtension and _G.System_Mod_BuffExtension.Config and _G.System_Mod_BuffExtension.Config.UnremoveableList)
                          or (_G.Mod_BuffExtension and _G.Mod_BuffExtension.UnremoveableList)
                          or (_G.System_Mod_ContEffect and _G.System_Mod_ContEffect.Config and _G.System_Mod_ContEffect.Config.UnremoveableList)
                          or (_G.Mod_ContEffect and _G.Mod_ContEffect.UnremoveableList)
                          or {}
        for k, v in pairs(unremoveable) do
            local numId = (v == true) and tonumber(k) or tonumber(v)
            if numId then
                System_Mod_RightClickBuff.Config.DenySkillIndex[numId] = true
            end
        end

        -- 4. Apply snapshot to C++ Engine
        if apply_right_click_buff_policy then
            apply_right_click_buff_policy()
        end

        if Synaptix.DebugMode then
            print("[Synaptix::RightClickBuff] Policy active: Help=" .. tostring(System_Mod_RightClickBuff.Config.AllowHelp) ..
                  ", Harmful=" .. tostring(System_Mod_RightClickBuff.Config.AllowHarmful) ..
                  ", RateLimit=" .. System_Mod_RightClickBuff.Config.RateLimitPerSec .. "/s")
        end
    end
}

return System_Mod_RightClickBuff
