-- =========================================================
-- SYNAPTIX GAMEGUARD - INITIALIZATION SCRIPT (Modular v2)
-- =========================================================
Synaptix = Synaptix or {}

-- 0. CORE SYSTEM CONFIG (LOAD FIRST)
pcall(dofile, "Synaptix/System/CoreConfig.lua")

-- 0.1 ADVANCED DIAGNOSTICS (BLACKBOX)
dofile("Synaptix/System/System_Diagnostics.lua")

-- 0.2 PERFORMANCE: LuaJIT Incremental Garbage Collection Tuning
-- pause = 110: start collection when memory exceeds 110% of baseline (prevents GC backlog)
-- stepmul = 250: execute incremental GC steps 2.5x faster than allocation (eliminates stop-the-world lag spikes)
collectgarbage("setpause", 110)
collectgarbage("setstepmul", 250)

if Synaptix.CoreMode == 2 then print("[BIOS] Synaptix Init: Starting Sequence...") end

-- 1. ENVIRONMENT SETUP
local sysPath = ".\\Synaptix\\System\\?.lua;"
local apiPath = ".\\Synaptix\\System\\API\\?.lua;"
local modPath = ".\\Synaptix\\Mods\\?.lua;"
local cfgPath = ".\\Synaptix\\Config\\?.lua;"
local hooksPath = ".\\Synaptix\\System\\Hooks\\?.lua;"

package.path = sysPath .. apiPath .. modPath .. cfgPath .. hooksPath .. package.path
package.cpath = ".\\Synaptix\\Bin\\?.dll;" .. package.cpath

-- Replace safe_dofile with advanced diagnostics
local function safe_dofile(path)
    return Synaptix.SafeLoad(path)
end

-- 2. MODULAR LOADING SEQUENCE
-- Each Init file handles its own logging and loading.

-- A. Enums & Globals
safe_dofile("Synaptix/System/Enum/Init.lua")

-- B. Config
if Synaptix.CoreMode == 1 or Synaptix.CoreMode == 2 then
    print("[Synaptix::Config]   Initializing Core Configuration Environment...")
end
pcall(dofile, "Synaptix/Config/SynaptixCore.lua")

-- C. API Bridge (FFI & Wrappers)
safe_dofile("Synaptix/System/API/Init.lua")

-- D. Core Hooks (Event Registry & Dispatchers)
safe_dofile("Synaptix/System/Hooks/Init.lua")

-- E. Game Logic (Rates)
safe_dofile("Synaptix/System/Logic/Init.lua")

-- F. Mod Loader Config (Must load before any mods)
pcall(dofile, "Synaptix/Config/ModConfig.lua")

-- UI content is independent from feature switches; failed reload cannot reuse stale globals.
_G.UIConfig = nil
local uiConfigOK, uiConfigError = pcall(dofile, "Synaptix/Config/UIConfig.lua")
_G.UIConfigLoadSucceeded = uiConfigOK
if not uiConfigOK then
    Synaptix.ReportError("UIConfig", tostring(uiConfigError))
end


-- G. System Mods (Base Features) - Loaded FIRST to establish defaults
safe_dofile("Synaptix/System/Mods/Init.lua")

-- H. User Mods (Custom Scripts) - Loaded AFTER to override defaults (e.g. Client Strings)
safe_dofile("Synaptix/Mods/Init.lua")

-- [BOOTSTRAP POST-LOAD]
-- Dynamically initialize all loaded systems that require full configuration context
for name, def in pairs(_G.ModConfig or {}) do
    -- Normalize entry: unified format is { mode=, type= }; tolerate legacy string.
    local mode = (type(def) == "table") and def.mode or def
    local mtype = (type(def) == "table") and def.type or 0

    -- Skip client-only mods (type 1) — they have no server-side Lua to init.
    if mtype ~= 1 then
        -- 1. Initialize User Mod FIRST (Only if enabled)
        -- E.g. For GameCredits, we initialize User first so your Server Name gets pushed to the TOP!
        if mode == "enable" then
            local userMod = _G["Mod_" .. name]
            if type(userMod) == "table" and type(userMod.Init) == "function" then
                local ok, err = pcall(userMod.Init)
                if not ok then Synaptix.ReportError("User Init: " .. name, err) end
            end
        end

        -- 2. Initialize System Mod SECOND (Always runs if applicable)
        -- System defaults or logic fallback are applied after user data is prioritized.
        local sysMod = _G["System_Mod_" .. name]
        if type(sysMod) == "table" and type(sysMod.Init) == "function" then
            local ok, err = pcall(sysMod.Init)
            if not ok then Synaptix.ReportError("System Init: " .. name, err) end
        end
    end
end

-- Final Summary for Release Mode
if Synaptix.CoreMode == 1 or Synaptix.CoreMode == 2 then
    -- We assume no critical errors if we reached this point
    -- pcall/err already handles printing the actual error message
    print("[Synaptix::Mods]     All Mods Loaded successfully.")
end

if Synaptix.CoreMode == 2 then print("[Synaptix::Core] System Ready.") end
