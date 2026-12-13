-- ============================================================================
-- System_Mod_CameraUnlock.lua
-- System Engine Logic for Camera Max Zoom-Out Mod
-- ============================================================================

System_Mod_CameraUnlock = System_Mod_CameraUnlock or {}

function System_Mod_CameraUnlock.Init()
    -- 1. Check master switch in Config/ModConfig.lua
    local def = _G.ModConfig and _G.ModConfig.CameraUnlock
    local mode = (type(def) == "table") and def.mode or def
    if mode ~= "enable" then
        _G.CameraConfig = {
            MaxDistance = 250.0, -- Fallback to native distance if disabled
        }
        return
    end

    local NATIVE_MIN = 12.0
    local SWEET_SPOT = 500.0
    local HARD_CAP   = 1500.0 -- FarPlane boundary to prevent rendering anomalies

    -- 2. Load User Config from Mods folder
    local configPath = "Synaptix/Mods/Mod_CameraUnlock.lua"
    pcall(dofile, configPath)

    local cfg = _G.CameraConfig or {}
    local rawVal = tonumber(cfg.MaxDistance) or SWEET_SPOT

    if rawVal > HARD_CAP then
        print(string.format("[Synaptix::Camera] WARNING: MaxDistance (%.1f) exceeds safe FarPlane limit (%.1f)! Clamped to %.1f.", rawVal, HARD_CAP, HARD_CAP))
        rawVal = HARD_CAP
    elseif rawVal < NATIVE_MIN then
        print(string.format("[Synaptix::Camera] WARNING: MaxDistance (%.1f) is below native minimum (%.1f)! Reset to default.", rawVal, NATIVE_MIN))
        rawVal = SWEET_SPOT
    end

    -- 3. Global state consumed by C++ ControlPlane (Opcode 1000/1001)
    _G.CameraConfig = {
        MaxDistance = rawVal,
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format("[Synaptix::Camera] Camera Unlock Active: MaxDistance = %.1f", rawVal))
    end
end

return System_Mod_CameraUnlock

