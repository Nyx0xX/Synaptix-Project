-- ============================================================================
-- Mod_ItemCollection.lua
-- Synaptix Mod: Item Collection System (RF 4.55 Codex -> AoP 4.15)
-- ============================================================================
-- NOTE: Master enable/disable switch is configured in Config/ModConfig.lua:
--       _G.ModConfig.ItemCollection = { mode = "enable", type = 2 }

ItemCollectionConfig = {
    -- Persistence & progression scope:
    --   "character"    -> per-character progress (default, zero cross-char race conflicts)
    --   "account_race" -> shared across characters of the same account & race
    Scope                = "character",

    -- Path to deterministic binary catalog compiled by Tools/build_item_collection_catalog.py
    CatalogPath          = "Synaptix/Data/ItemCollection.bin",

    -- Upgrade validation policy for slots with TTLL requirements (0001 / 0003 / 0005):
    --   Official RF 4.55 behavior: RequireExactUpgrade = false, AllowHigherUpgrade = true (>= minLv)
    RequireExactUpgrade  = false,
    AllowHigherUpgrade   = true,

    -- Timed Event collection expiry (period_type = 0, e.g. 30-day Mid-Autumn / Halloween)
    EnablePeriodExpiry   = true,

    -- Allow opening the UI via NPC Button ID 158 (in addition to Ctrl+J and /collection)
    EnableNpcButton      = true,

    -- Parity & catalog filtering toggles:
    --   AllowInactiveRows: keep false in production (hides 976 RF 4.55 test/unreleased rows)
    --   AllowMismatch0002500: collection 0002500 (iwsta35 Blue Wand grade 0 vs 9); safe to enable
    AllowInactiveRows    = false,
    AllowMismatch0002500 = true,

    -- Global multiplier applied to all passive stat effects (1.0 = official 4.55 values)
    GlobalStatScale      = 1.0,

    -- Rate limit (minimum milliseconds between registration requests per player)
    RegisterCooldownMs   = 250,

    -- Console diagnostics for registration, completion, reward grants, and expiry
    LogOperations        = false,

    -- Optional per-effect tuning overrides keyed by RF 4.55 effect code (1..62):
    --   enabled = true/false (disables that stat globally if false)
    --   scale   = float multiplier (e.g. 0.5 halves all collection bonuses for that stat)
    --   cap     = float maximum cumulative bonus in native units (0 = uncapped)
    --             (Rate/Have % codes use fractions: 0.50 = +50%; Flat/Plus use raw points)
    EffectOverrides = {
        -- Example: cap MAU frame repair discount (code 57) at 90%
        [57] = { enabled = true, scale = 1.0, cap = 0.90 },
        -- Example: cap Shop Buy Discount (code 61) at 50%
        [61] = { enabled = true, scale = 1.0, cap = 0.50 },
    },
}

return ItemCollectionConfig
