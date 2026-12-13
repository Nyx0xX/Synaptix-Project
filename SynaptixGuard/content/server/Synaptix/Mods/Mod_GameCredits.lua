-- Mod_GameCredits.lua
-- Synaptix Client Mod (User Custom)
-- Sent from Server, loaded by Client
--
-- TAG HIERARCHY (Colors & Typography styled automatically by Client Engine):
--   #3 = Grand Title       (Radiant Champagne Gold + Ornamental Diamond Divider)
--   #2 = Section Header    (Luminous Ice Cyan + Flanking Rules)
--   #1 = Role / Callout    (Two-Column Role | Name, or Solo Gold Callout if Name == "")
--   #0 = Lore Epigraph     (Poetic Narrative / Quote in Soft Ivory-Silver)

Mod_GameCredits = Mod_GameCredits or {}

function Mod_GameCredits.Init()
    if type(add_credit) == "function" then
        -- =========================================================
        -- ACT I: REFORGED FAITH ONLINE — A COVENANT ABOVE NOVUS
        -- =========================================================
        add_credit("#3REFORGED FAITH ONLINE", "")
        add_credit("#2Episode 1: Ether of Heaven", "")
        add_credit("#0Across the frozen reaches of Ether, a final ember endured.", "")
        add_credit("#0Under the sacred covenant with Decem, the legacy of Novus lives on.", "")
        add_credit("", "")

        -- =========================================================
        -- CORE TEAM
        -- =========================================================
        add_credit("#2CORE TEAM", "")
        add_credit("#1Lead Developer", "Nyx")
        add_credit("#1GM [1]", "Aether")
        add_credit("#1Staff [1]", "Bee")
        add_credit("", "")
    end
end
