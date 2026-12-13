-- =========================================================
-- SYSTEM MOD: UpgradeRateAndProtection BOOTSTRAPPER
-- =========================================================
-- Reads user config from Mod_UpgradeRateAndProtection.lua
-- and propagates the values to C++ via
-- System_Mod_UpgradeRateAndProtection.Config table.
--
-- Flow:
--   1. Check ModConfig.UpgradeRateAndProtection.mode == "enable"
--   2. Load Mod_UpgradeRateAndProtection (user configuration)
--   3. Apply values to System_Mod_UpgradeRateAndProtection.Config
--   4. C++ Install() reads Config table and patches memory
-- =========================================================

System_Mod_UpgradeRateAndProtection = {
    Config = {
        Enabled     = false,
        Grades      = {},
        Protection  = { Enabled = false },
    },

    Init = function()
        -- 1. Check master switch
        local cfg = ModConfig.UpgradeRateAndProtection
        if not cfg or cfg.mode ~= "enable" then
            if Synaptix.DebugMode then
                print("[System_Mod_UpgradeRateAndProtection] Disabled by ModConfig")
            end
            return
        end

        -- 2. Read user config
        if not Mod_UpgradeRateAndProtection or not Mod_UpgradeRateAndProtection.Enabled then
            if Synaptix.DebugMode then
                print("[System_Mod_UpgradeRateAndProtection] Disabled by Mod_UpgradeRateAndProtection.Enabled")
            end
            return
        end

        -- 3. Populate Config
        System_Mod_UpgradeRateAndProtection.Config.Enabled = true

        if Mod_UpgradeRateAndProtection.Grades then
            System_Mod_UpgradeRateAndProtection.Config.Grades = Mod_UpgradeRateAndProtection.Grades
        end

        if Mod_UpgradeRateAndProtection.Protection then
            System_Mod_UpgradeRateAndProtection.Config.Protection = Mod_UpgradeRateAndProtection.Protection
        end

        if Synaptix.DebugMode then
            print("[System_Mod_UpgradeRateAndProtection] Initialized successfully.")
        end
    end
}

System_Mod_UpgradeRateAndProtection.Init()
