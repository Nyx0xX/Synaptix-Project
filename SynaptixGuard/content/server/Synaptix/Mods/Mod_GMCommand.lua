-- =========================================================
-- USER MOD: GM Command Configuration (ID-BASED)
-- =========================================================
-- Map your custom aliases to IDs from the Master Registry.

Mod_GMCommand = {
    SystemPrefix = "%",

    -- [GRADE PERMISSIONS]
    -- 1: Junior | 2: Senior | 3: Admin | 4: Developer

    Cheats = {
        -- ID 1 = Dalant, ID 2 = Gold
        { ID = 1, alias = "money", grade = 2 },
        { ID = 2, alias = "gold",   grade = 2 },
    }
}

if Synaptix.DebugMode then
    print("[Synaptix::Mods] Mod_GMCommand Loaded (ID-Based System).")
end
