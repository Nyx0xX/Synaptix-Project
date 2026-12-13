-- =========================================================
-- SYNAPTIX GAME LOGIC INITIALIZATION
-- =========================================================

if Synaptix.DebugMode then print("[Init] Loading Game Logic...") end

-- Server Rates System
local status, err = pcall(dofile, "Synaptix/System/Logic/System_Logic_ServerRates.lua")
if not status then
    print("[Error] Failed to load Server Rates Logic: " .. tostring(err))
end

-- Buff Expansion Logic
status, err = pcall(dofile, "Synaptix/System/Logic/System_Logic_ContEffect.lua")
if not status then
    print("[Error] Failed to load Buff Expansion Logic: " .. tostring(err))
end
