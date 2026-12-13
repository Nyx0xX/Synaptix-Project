-- ============================================================================
-- Mod_ItemLock.lua
-- Synaptix Mod: Item Lock / Seal System Configuration
-- ============================================================================
-- NOTE: Master enable/disable switch is configured in Config/ModConfig.lua:
--       _G.ModConfig.ItemLock = { mode = "enable", type = 2 }
--
-- Default Unlock Delay: 0 seconds (Instant Unseal)
-- Official CCR Value: 259200 seconds (72 hours / 3 days)
-- Can be configured to any duration in seconds (0 = instant, >0 = countdown delay).

ItemLockConfig = {
    UnlockDelaySeconds = 0,     -- Delay in seconds before a sealed item unseals (0: instant unseal, default: 0)
    AllowEquipToggle   = true,  -- Allow equipping / unequipping locked items freely
    LogOperations      = false, -- Server console logging on lock / unlock requests
}

return ItemLockConfig
