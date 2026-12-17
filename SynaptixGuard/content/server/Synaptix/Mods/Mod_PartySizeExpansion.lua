-- ============================================================================
-- Mod_PartySizeExpansion.lua
-- Synaptix Mod: Party Size Expansion (8 -> 12 Members) Configuration
-- ============================================================================
-- NOTE: Master enable/disable switch can also be controlled in Config/ModConfig.lua:
--       _G.ModConfig.PartySizeExpansion = { mode = "enable", type = 2 }
--
-- MaxPartySize:
--   Valid range: 8 .. 12 (clamped safely on the server).
--   Default: 12.
--
-- RequireClientCap:
--   true  = Only parties where the joiner and all existing members have sent
--           C2S_ClientCapHello ([85, 20]) may grow beyond 8 members. Unpatched
--           clients are safely capped at 8 to prevent UI/packet desync.
--   false = Allow up to MaxPartySize regardless of client capability handshake.
--
-- LogOperations:
--   true  = Emit diagnostic server console logs for config reload, capability
--           handshakes, GM commands, and patch/hook state.

PartySizeExpansionConfig = {
    Enabled          = true,
    MaxPartySize     = 12,
    RequireClientCap = true,
    LogOperations    = false,
}

return PartySizeExpansionConfig
