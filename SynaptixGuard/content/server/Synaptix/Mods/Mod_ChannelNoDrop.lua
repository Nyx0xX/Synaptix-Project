-- =========================================================
-- MOD CONFIG: ChannelNoDrop
-- =========================================================
-- Suppresses monster item drops on designated channel maps
-- (e.g., _Ch2 and _Ch3), while keeping EXP gain normal.
--
-- Consumed by System_Mod_ChannelNoDrop.lua and AutoLoot.cpp
-- (hkCheckLootItem) at startup and on every %lua reload.
-- =========================================================

Mod_ChannelNoDrop = {
    -- Master toggle
    Enabled = true,

    -- Any map whose MapCode in Map_Data.spt ends with one of these suffixes
    -- will suppress monster item drops (EXP remains normal).
    Suffixes = { "_Ch2", "_Ch3" },

    -- Optional explicit map codes (beyond Suffixes), e.g. { "Platform02_Event" }
    Maps = {},
}
