-- =========================================================
-- System_Mod: ClassEvolution (Engine Logic)
-- =========================================================
-- Internal handler for Class Evolution expansion.
-- This file manages system-level defaults and initialization.

System_Mod_ClassEvolution = System_Mod_ClassEvolution or {}

function System_Mod_ClassEvolution.Init()
    -- Ensure user mod is enabled (unified config: read .mode)
    local def = _G.ModConfig and _G.ModConfig.ClassEvolution
    local mode = (type(def) == "table") and def.mode or def
    if mode == "enable" then
        if Synaptix.DebugMode then
            print("[System::ClassEvolution] Active (Bypassing level 100 limit)")
        end
    end
end
