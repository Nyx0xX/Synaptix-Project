-- ============================================================================
-- Mod_CameraUnlock.lua
-- Synaptix Mod: Camera Max Zoom-Out Configuration
-- ============================================================================
-- NOTE: Master enable/disable switch is configured in Config/ModConfig.lua:
--       _G.ModConfig.CameraUnlock = { mode = "enable", type = 2 }
--
-- Controls the maximum zoom-out distance for client third-person camera.
-- Server authoritative: Streamed to client via ControlPlane (Opcode 1001).
--
-- Reference Values:
--   250.0 - 290.0 : Default Vanilla RF Online (Very close)
--   450.0 - 550.0 : Recommended Sweet Spot (2x field of view, crisp & fog-free)
--   600.0 - 750.0 : Ultra-Wide PvP / Chip War (High awareness, 2K/4K displays)
--   > 800.0       : Extreme (Approaching map FarPlane / fog boundary)

CameraConfig = {
    MaxDistance = 600.0, -- Maximum zoom-out distance (Default: 500.0)
}

return CameraConfig
