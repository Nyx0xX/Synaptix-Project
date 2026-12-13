-- ============================================================================
-- Mod_MaxStackSize.lua
-- Synaptix Mod: Max Stack Size Configuration
-- ============================================================================
-- Default: 200 (Matches RF Online 4.55 official server standard)
-- Physical Architecture Ceiling: 255 (Tier 1: Unsigned 8-bit wire protocol)
-- Values greater than 255 will be safely clamped to 255 with a warning log.

MaxStackSizeConfig = {
    MaxStack = 200, -- Maximum items per stack (Potions, Ores, Resources, Taliks, etc.)
}
