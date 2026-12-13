-- =========================================================
-- SYSTEM MOD: ChannelNoDrop BOOTSTRAPPER
-- =========================================================
-- Reads Mod_ChannelNoDrop.lua and populates
-- System_Mod_ChannelNoDrop.Config for C++ (AutoLoot.cpp).
-- =========================================================

System_Mod_ChannelNoDrop = {
    Config = {
        Enabled  = true,
        Suffixes = { "_Ch2", "_Ch3" },
        Maps     = {},
    },

    Init = function()
        local def = _G.ModConfig and _G.ModConfig.ChannelNoDrop
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            System_Mod_ChannelNoDrop.Config.Enabled = false
            return
        end

        if not Mod_ChannelNoDrop then
            print("[Synaptix::ChannelNoDrop] Warning: Mod_ChannelNoDrop user config not found.")
            return
        end

        System_Mod_ChannelNoDrop.Config.Enabled  = Mod_ChannelNoDrop.Enabled ~= false
        System_Mod_ChannelNoDrop.Config.Suffixes = (type(Mod_ChannelNoDrop.Suffixes) == "table")
            and Mod_ChannelNoDrop.Suffixes or { "_Ch2", "_Ch3" }
        System_Mod_ChannelNoDrop.Config.Maps     = (type(Mod_ChannelNoDrop.Maps) == "table")
            and Mod_ChannelNoDrop.Maps or {}

        if Synaptix.DebugMode then
            print("[Synaptix::ChannelNoDrop] Configured: Enabled=" ..
                  tostring(System_Mod_ChannelNoDrop.Config.Enabled))
        end
    end
}

return System_Mod_ChannelNoDrop
