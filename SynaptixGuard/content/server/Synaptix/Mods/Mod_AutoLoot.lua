-- =========================================================
-- MOD CONFIG: AutoLoot
-- =========================================================
-- User-facing configuration for the AutoLoot system.
-- Routes monster loot directly into player inventory
-- when the AUTO_LOOT_JADE (effect 83) is active.
--
-- All options are consumed by System_Mod_AutoLoot.lua
-- at server startup and on every %lua reload.
-- =========================================================

Mod_AutoLoot = {
    -- Master toggle
    Enabled = true,

    -- Requires HAVE effect ID 83 (AUTO_LOOT_JADE)
    -- Players WITHOUT this effect will NOT auto-loot.
    RequireJade = true,

    -- Maximum distance from loot point (game units).
    -- 300 = default range. Set 0 for unlimited.
    MaxDistance = 300,

    -- Skip boss monsters (m_bMonsterCondition ~= 0)
    NoBoss = false,

    -- Skip when party mode is active
    NoParty = false,

    -- Require at least one free inventory slot
    NeedFreeSlot = true,

    -- Skip when riding a MAU (Mount)
    NoMAU = false,

    -- Skip when an Animus is summoned
    NoAnimus = false,

    -- Skip during Siege Mode
    NoSiegeMode = false,

    -- Skip when towers are deployed
    NoTowers = false,

    -- Skip when player is dead (corpse state)
    NoDead = true,
}
