-- ============================================================================
-- System_Mod_ItemCollection.lua
-- System Logic Loader for Item Collection System
-- ============================================================================

System_Mod_ItemCollection = System_Mod_ItemCollection or {}

function System_Mod_ItemCollection.Init()
    local def = _G.ModConfig and _G.ModConfig.ItemCollection
    local mode = (type(def) == "table") and def.mode or def
    if mode ~= "enable" then
        System_Mod_ItemCollection.Config = {
            Enabled              = false,
            Scope                = "character",
            CatalogPath          = "Synaptix/Data/ItemCollection.bin",
            RequireExactUpgrade  = false,
            AllowHigherUpgrade   = true,
            EnablePeriodExpiry   = true,
            EnableNpcButton      = true,
            AllowInactiveRows    = false,
            AllowMismatch0002500 = true,
            GlobalStatScale      = 1.0,
            RegisterCooldownMs   = 250,
            LogOperations        = false,
            EffectOverrides      = {},
        }
        if apply_item_collection_policy then
            apply_item_collection_policy()
        end
        return
    end

    local configPath = "Synaptix/Mods/Mod_ItemCollection.lua"
    pcall(dofile, configPath)

    local cfg = _G.ItemCollectionConfig or {}
    local scope = tostring(cfg.Scope or "character")
    if scope ~= "character" and scope ~= "account_race" then
        scope = "character"
    end

    local globalScale = tonumber(cfg.GlobalStatScale) or 1.0
    if globalScale < 0.0 then globalScale = 0.0 end
    if globalScale > 10.0 then globalScale = 10.0 end

    local cooldownMs = tonumber(cfg.RegisterCooldownMs) or 250
    if cooldownMs < 50 then cooldownMs = 50 end
    if cooldownMs > 5000 then cooldownMs = 5000 end

    System_Mod_ItemCollection.Config = {
        Enabled              = true,
        Scope                = scope,
        CatalogPath          = tostring(cfg.CatalogPath or "Synaptix/Data/ItemCollection.bin"),
        RequireExactUpgrade  = (cfg.RequireExactUpgrade == true),
        AllowHigherUpgrade   = (cfg.AllowHigherUpgrade ~= false),
        EnablePeriodExpiry   = (cfg.EnablePeriodExpiry ~= false),
        EnableNpcButton      = (cfg.EnableNpcButton ~= false),
        AllowInactiveRows    = (cfg.AllowInactiveRows == true),
        AllowMismatch0002500 = (cfg.AllowMismatch0002500 ~= false),
        GlobalStatScale      = globalScale,
        RegisterCooldownMs   = cooldownMs,
        LogOperations        = (cfg.LogOperations == true),
        EffectOverrides      = (type(cfg.EffectOverrides) == "table") and cfg.EffectOverrides or {},
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format(
            "[Synaptix::ItemCollection] Policy loaded: Scope=%s Scale=%.2f ExactUpg=%s Mismatch2500=%s",
            scope,
            globalScale,
            tostring(System_Mod_ItemCollection.Config.RequireExactUpgrade),
            tostring(System_Mod_ItemCollection.Config.AllowMismatch0002500)
        ))
    end

    if apply_item_collection_policy then
        apply_item_collection_policy()
    end
end

System_Mod_ItemCollection.Init()

return System_Mod_ItemCollection
