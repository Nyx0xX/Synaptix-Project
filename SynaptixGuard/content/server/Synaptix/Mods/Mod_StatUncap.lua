-- ============================================================================
-- Mod_StatUncap.lua
-- Synaptix Mod: Player Attribute Uncap Configuration
-- ============================================================================
-- All values support up to full signed 32-bit INT_MAX (2,147,483,647).
-- Values will be checked and enforced by Synaptix-core during regeneration,
-- level-up, equipment changes, potion healing, and network transmission.

StatUncapConfig = {
    -- Player Stat Ceilings
    MaxHP = 2000000000,
    MaxFP = 2000000000,
    MaxSP = 2000000000,
    MaxDP = 2000000000,
    MaxDefense = 2000000000,
    MaxPhysicalAttack = 2000000000,
    MaxForceAttack = 2000000000,

    -- Single-Hit Combat Damage Ceiling
    -- Default: 2000000000 (Uncapped up to 2 Billion). Set to 65535 for legacy vanilla behavior.
    MaxSingleHitDamage = 2000000000,
}

return StatUncapConfig
