-- =========================================================
-- SYSTEM MOD: AutoLoot BOOTSTRAPPER
-- =========================================================
-- Reads user config from Mod_AutoLoot.lua and propagates
-- the values to C++ via global flags (read by hkCheckLootItem).
--
-- Flow:
--   1. Check ModConfig.AutoLoot.mode == "enable"
--   2. Load Mod_AutoLoot (user configuration)
--   3. Apply values to System_Mod_AutoLoot.Config
--   4. C++ hooks read Config table on every monster kill
-- =========================================================

System_Mod_AutoLoot = {
    -- Active Configuration (consumed by C++ detour)
    Config = {
        Enabled         = false,
        RequireJade     = true,
        MaxDistance     = 300,
        NoBoss          = false,
        NoParty         = false,
        NeedFreeSlot    = true,
        NoMAU           = false,
        NoAnimus        = false,
        NoSiegeMode     = false,
        NoTowers        = false,
        NoDead          = true,
    },

    -- [INITIALIZATION]
    -- Called automatically by Synaptix Modular Init
    Init = function()
        -- 1. Verify mod is enabled in ModConfig.lua
        local def = _G.ModConfig and _G.ModConfig.AutoLoot
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            return
        end

        -- 2. Verify user config table exists
        if not Mod_AutoLoot then
            print("[Synaptix::AutoLoot] Warning: Mod_AutoLoot user config not found.")
            return
        end

        -- 3. Apply User Configuration
        System_Mod_AutoLoot.Config.Enabled      = Mod_AutoLoot.Enabled ~= false
        System_Mod_AutoLoot.Config.RequireJade  = Mod_AutoLoot.RequireJade ~= false
        System_Mod_AutoLoot.Config.MaxDistance  = tonumber(Mod_AutoLoot.MaxDistance) or 300
        System_Mod_AutoLoot.Config.NoBoss       = Mod_AutoLoot.NoBoss == true
        System_Mod_AutoLoot.Config.NoParty      = Mod_AutoLoot.NoParty == true
        System_Mod_AutoLoot.Config.NeedFreeSlot = Mod_AutoLoot.NeedFreeSlot ~= false
        System_Mod_AutoLoot.Config.NoMAU        = Mod_AutoLoot.NoMAU == true
        System_Mod_AutoLoot.Config.NoAnimus     = Mod_AutoLoot.NoAnimus == true
        System_Mod_AutoLoot.Config.NoSiegeMode  = Mod_AutoLoot.NoSiegeMode == true
        System_Mod_AutoLoot.Config.NoTowers     = Mod_AutoLoot.NoTowers == true
        System_Mod_AutoLoot.Config.NoDead       = Mod_AutoLoot.NoDead ~= false

        -- 4. Logging (debug mode only)
        if Synaptix.DebugMode then
            print("[Synaptix::AutoLoot] Configured: RequireJade=" ..
                  tostring(System_Mod_AutoLoot.Config.RequireJade) ..
                  " | MaxDistance=" .. System_Mod_AutoLoot.Config.MaxDistance ..
                  " | NoBoss=" .. tostring(System_Mod_AutoLoot.Config.NoBoss) ..
                  " | NeedFreeSlot=" .. tostring(System_Mod_AutoLoot.Config.NeedFreeSlot))
        end
    end
}

return System_Mod_AutoLoot
