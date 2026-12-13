-- =========================================================
-- Mod: ClassEvolution Awakening (Rare Mod)
-- =========================================================
-- This mod expands the 3rd Class Job selection capabilities.
-- 
-- [WARNING]
-- This mod only controls the level requirement threshold for the 3rd Class 
-- selection UI and the final confirmation packet. 
-- All class definitions (.dat), skill logic, and database requirements 
-- remain handled by the native RF Online game engine.
-- =========================================================

Mod_ClassEvolution = Mod_ClassEvolution or {}

-- [Level Configuration]
-- Set the minimum level required to trigger the 3rd Class selection window.
Mod_ClassEvolution.MinLevel_3rdClass = 65

if Synaptix.DebugMode then 
    print("[Mod::ClassEvolution] User Configuration Loaded.")
end
