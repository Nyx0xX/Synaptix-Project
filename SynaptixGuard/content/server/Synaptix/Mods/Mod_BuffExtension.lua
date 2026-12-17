-- =========================================================
-- SYNAPTIX MOD: BUFF EXTENSION (UP TO 16 SLOTS)
-- =========================================================
-- Expands continuous effect (buff/debuff) capacity beyond
-- vanilla 8 slots using out-of-line server shadow slots and
-- dynamic client CSFCont/CGUISkillForceQueue scaling.
--
-- IMPORTANT:
--   * Changing MaxHelpSlots / MaxDmgSlots takes effect on
--     new client connections (client capacity is patched once
--     before entering world).
--   * MaxDmgSlots defaults to 8 because native dispel/cleanse
--     skills scan only native slots 0..7. Raise above 8 only
--     if your server accepts shadow debuffs expiring by timer.

_G.Mod_BuffExtension = {
    Enabled         = true,

    -- Help buff slot limit (8..16, default 16)
    MaxHelpSlots    = 16,

    -- Harmful debuff slot limit (8..16, default 8)
    MaxDmgSlots     = 8,

    -- Minimum player level required to use shadow slots 8..15
    MinPlayerLevel  = 1,

    -- Persist active shadow buffs across logout/relog via async ODBC
    -- Table: dbo.tbl_Synaptix_DB_ModBuffExtension (RF_WORLD)
    Persist         = true,

    -- Skill/Force indices that RightClickBuff must not cancel
    -- Format: [EffectIndex] = true,
    UnremoveableList = {
        -- [123] = true,
    },

    -- Diagnostic console logging for shadow add/refresh/evict/remove
    LogExpansion    = false,
}

return _G.Mod_BuffExtension
