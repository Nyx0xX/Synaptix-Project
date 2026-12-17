-- ============================================================================
-- System_Mod_PartySizeExpansion.lua
-- System Logic Loader for Party Size Expansion (8 -> 12 Members)
-- ============================================================================

System_Mod_PartySizeExpansion = System_Mod_PartySizeExpansion or {}

function System_Mod_PartySizeExpansion.Init()
    local def = _G.ModConfig and _G.ModConfig.PartySizeExpansion
    local mode = (type(def) == "table") and def.mode or def
    if mode ~= "enable" then
        System_Mod_PartySizeExpansion.Config = {
            Enabled          = false,
            MaxPartySize     = 8,
            RequireClientCap = true,
            LogOperations    = false,
        }
        return
    end

    if type(_G.PartySizeExpansionConfig) ~= "table" then
        pcall(dofile, "Synaptix/Mods/Mod_PartySizeExpansion.lua")
    end

    local cfg = _G.PartySizeExpansionConfig or {}
    local maxSize = math.floor(tonumber(cfg.MaxPartySize) or 12)
    if maxSize < 8 then maxSize = 8 end
    if maxSize > 12 then maxSize = 12 end

    System_Mod_PartySizeExpansion.Config = {
        Enabled          = (cfg.Enabled ~= false),
        MaxPartySize     = maxSize,
        RequireClientCap = (cfg.RequireClientCap ~= false),
        LogOperations    = (cfg.LogOperations == true),
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format(
            "[Synaptix::PartySizeExpansion] Configured: Enabled=%s MaxPartySize=%d RequireClientCap=%s",
            tostring(System_Mod_PartySizeExpansion.Config.Enabled),
            System_Mod_PartySizeExpansion.Config.MaxPartySize,
            tostring(System_Mod_PartySizeExpansion.Config.RequireClientCap)
        ))
    end
end

System_Mod_PartySizeExpansion.Init()

return System_Mod_PartySizeExpansion
