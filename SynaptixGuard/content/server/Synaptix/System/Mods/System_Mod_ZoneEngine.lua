-- =========================================================
-- SYSTEM MOD: ZoneEngine BOOTSTRAPPER
-- =========================================================
-- Reads user config from Mod_ZoneEngine.lua and exposes validated
-- flags to ZoneEngine.cpp (statically linked to synaptix_engine.lib).
-- =========================================================

System_Mod_ZoneEngine = {
    Config = {
        Enabled              = false,
        EnableBatchBroadcast = true,
        EnableUnicastAESNI   = true,
        EnableUserSaveFilter = true,
        EnableSpatialMirror  = false,
        EnableActiveSendLoop = false,
        EnableBspHeightCache = false,
        SpatialParityAudit   = false,
        StatsIntervalSeconds = 60,
    },

    Init = function()
        local def = _G.ModConfig and _G.ModConfig.ZoneEngine
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            System_Mod_ZoneEngine.Config.Enabled = false
            return
        end

        local cfg = _G.Mod_ZoneEngine
        if type(cfg) ~= "table" then
            System_Mod_ZoneEngine.Config.Enabled = true
            return
        end

        System_Mod_ZoneEngine.Config.Enabled              = (cfg.Enabled ~= false)
        System_Mod_ZoneEngine.Config.EnableBatchBroadcast = (cfg.EnableBatchBroadcast ~= false)
        System_Mod_ZoneEngine.Config.EnableUnicastAESNI   = (cfg.EnableUnicastAESNI ~= false)
        System_Mod_ZoneEngine.Config.EnableUserSaveFilter = (cfg.EnableUserSaveFilter ~= false)
        System_Mod_ZoneEngine.Config.EnableSpatialMirror  = (cfg.EnableSpatialMirror == true)
        System_Mod_ZoneEngine.Config.EnableActiveSendLoop = (cfg.EnableActiveSendLoop == true)
        System_Mod_ZoneEngine.Config.EnableBspHeightCache = (cfg.EnableBspHeightCache == true)
        System_Mod_ZoneEngine.Config.SpatialParityAudit   = (cfg.SpatialParityAudit == true)
        System_Mod_ZoneEngine.Config.StatsIntervalSeconds = tonumber(cfg.StatsIntervalSeconds) or 60

        if Synaptix and Synaptix.DebugMode then
            print(string.format(
                "[Synaptix::ZoneEngine] Configured: BatchBroadcast=%s | UnicastAESNI=%s | SaveFilter=%s | SpatialMirror=%s | ActiveSend=%s | BspCache=%s | Audit=%s",
                tostring(System_Mod_ZoneEngine.Config.EnableBatchBroadcast),
                tostring(System_Mod_ZoneEngine.Config.EnableUnicastAESNI),
                tostring(System_Mod_ZoneEngine.Config.EnableUserSaveFilter),
                tostring(System_Mod_ZoneEngine.Config.EnableSpatialMirror),
                tostring(System_Mod_ZoneEngine.Config.EnableActiveSendLoop),
                tostring(System_Mod_ZoneEngine.Config.EnableBspHeightCache),
                tostring(System_Mod_ZoneEngine.Config.SpatialParityAudit)
            ))
        end
    end
}

return System_Mod_ZoneEngine
