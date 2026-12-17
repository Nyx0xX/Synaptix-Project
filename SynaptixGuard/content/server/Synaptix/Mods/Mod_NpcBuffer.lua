-- =========================================================
-- USER CONFIGURATION: NPC BUFFER MOD
-- =========================================================
-- Hot-reloadable configuration for the Sanctuary NPC Buffer.
-- Modifying this file and running '%luareload' (or '%npcbuff reload')
-- applies changes live without restarting ZoneServer.
--
-- Buff record indices below are verified directly against 4.15:
--   Code = 0 -> Skill.dat
--   Code = 1 -> Force.dat
--   Code = 2 -> ClassSkill.dat
-- Duration is resolved dynamically from m_nContEffectSec[Level - 1] in
-- the server .dat tables (Lv 6 Force buffs = 720s; Nimble Joint = 1080s).

Mod_NpcBuffer = {
    Enabled           = true,
    ButtonID          = 156,     -- Hooks::NpcButtonHook::ButtonIdNpcBuffer (StoreList NPCClass1..10)
    MaxDistance       = 60.0,    -- Maximum player-to-NPC distance in world units
    RateLimitPerSec   = 3,       -- Per-player request ceiling (1..20)
    RequireNpcClass   = true,    -- Verify StoreList m_nNpc_Class[0..9] contains ButtonID (156)
    BlockInCombat     = true,    -- Reject buff purchases while CPlayer::m_byBattleMode != 0
    DefaultLevel      = 6,       -- Default buff mastery level (clamped 1..7)
    LogPurchases      = false,   -- Console audit log on each successful buff grant

    -- Remote slash test command (/buffer on client, %npcbuff for GM).
    -- RequireGmForSlash = true keeps non-GM players bound to real class-156 Buffer NPCs.
    AllowSlashCommand = true,
    RequireGmForSlash = true,
    MinGmGrade        = 2,

    -- Optional extra NPC code whitelist (empty table = accept any NPC with StoreList class 156).
    -- Example: { ["n_buf_bell"] = true, ["n_buf_cora"] = true, ["n_buf_accr"] = true }
    NpcCodes          = {},

    -- Access gating
    Access = {
        Premium  = false, -- Require active PC-Bang / Billing premium account
        MinLevel = 1,     -- Minimum character level (1..99)
    },

    -- Economic policy
    Charge = {
        Enabled  = true,   -- Set false for free buffs
        Currency = "Race", -- "Race" (Dalant/Disena/CP), "Gold", "PvpCash" (Lv40+ & Grade>=1), or "Free"
                           -- Note: "Cash" is rejected with CurrencyUnsupported unless Billing DB is wired.
        Default  = 5000,   -- Fallback cost when a Buffs entry omits Cost
    },

    -- Master Buff Catalog (verified 4.15 Force.dat & ClassSkill.dat indices)
    -- Races: { 0 } = Bellato, { 1 } = Cora, { 2 } = Accretia (omit to derive from .dat usable-race mask)
    Buffs = {
        -- Bellato (Race 0) — Force.dat (Code = 1)
        { Name = "Agility",      Code = 1, Index = 18,  Level = 6, Cost = 5000,  Races = { 0 } }, -- 7106 (720s @ Lv6)
        { Name = "Velocity",     Code = 1, Index = 17,  Level = 6, Cost = 5000,  Races = { 0 } }, -- 7105 (720s @ Lv6)
        { Name = "Aegis",        Code = 1, Index = 19,  Level = 6, Cost = 10000, Races = { 0 } }, -- 7107 (720s @ Lv6)

        -- Cora (Race 1) — Force.dat (Code = 1)
        { Name = "Celerity",     Code = 1, Index = 0,   Level = 6, Cost = 5000,  Races = { 1 } }, -- 8000 (720s @ Lv6)
        { Name = "Velocity",     Code = 1, Index = 5,   Level = 6, Cost = 5000,  Races = { 1 } }, -- 8005 (720s @ Lv6)
        { Name = "Acuity",       Code = 1, Index = 6,   Level = 6, Cost = 10000, Races = { 1 } }, -- 8006 (720s @ Lv6)

        -- Accretia (Race 2) — ClassSkill.dat (Code = 2)
        { Name = "Nimble Joint", Code = 2, Index = 471, Level = 6, Cost = 5000,  Races = { 2 } }, -- 4F1EF (1080s)
    },
}

return Mod_NpcBuffer
