-- =========================================================
-- SYNAPTIX INTERNAL SYSTEM MODS (Auto-Loader)
-- =========================================================
-- Automatically loads system mods based on Config/ModConfig.lua
-- Convention: Key "GameCredits" -> File "System_Mod_GameCredits.lua"
-- System mods ALWAYS load (both "enable" and "disable"), they are the engine.

if Synaptix.DebugMode then print("[Init] Loading System Mods...") end

local MC = _G.ModConfig or {}

-- Auto-load system mods from config (always load regardless of enable/disable).
-- Skip client-only mods (type 1) — they have no server-side System_Mod_*.lua.
for name, def in pairs(MC) do
    local mtype = (type(def) == "table") and def.type or 0
    if mtype ~= 1 then
        local path = "Synaptix/System/Mods/System_Mod_" .. name .. ".lua"
        local ok, err = pcall(dofile, path)
        if ok then
            if Synaptix.DebugMode then print("[Synaptix::Mods] System Loaded: " .. name) end
        else
            print("[Synaptix::Mods] Error Loading System Mod: " .. path .. " -> " .. tostring(err))
        end
    end
end
