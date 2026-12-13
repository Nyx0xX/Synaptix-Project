-- =========================================================
-- SYNAPTIX USER MODS INITIALIZATION (Auto-Loader)
-- =========================================================
-- Automatically loads custom mods based on Config/ModConfig.lua
-- Convention: Key "GameCredits" -> File "Mod_GameCredits.lua"
-- Only loads custom mods when mode == "enable"

if Synaptix.DebugMode then print("[Init] Loading User Mods...") end

local MC = _G.ModConfig or {}

-- Always load non-paired utilities
pcall(dofile, "Synaptix/Mods/Mod_FFI_Example.lua")

-- Auto-load custom mods from config.
-- Only when enabled, and never for client-only mods (type 1).
for name, def in pairs(MC) do
    local mode = (type(def) == "table") and def.mode or def
    local mtype = (type(def) == "table") and def.type or 0
    if mode == "enable" and mtype ~= 1 then
        local path = "Synaptix/Mods/Mod_" .. name .. ".lua"
        local ok, err = pcall(dofile, path)
        if ok then
            if Synaptix.DebugMode then print("[Synaptix::Mods] Custom Loaded: " .. name) end
        else
            Synaptix.ReportError("User Mod Loading: " .. name, err)
        end
    end
end
