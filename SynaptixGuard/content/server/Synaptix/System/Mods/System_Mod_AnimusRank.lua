-- System_Mod_AnimusRank.lua
-- Synaptix Advanced Animus Rank Engine

System_Mod_AnimusRank = System_Mod_AnimusRank or {}

function System_Mod_AnimusRank.Init()
    -- Initialize with Vanilla Defaults if Mod_AnimusRank doesn't override
    if type(set_animus_rank) == "function" then
        -- Native 2026/AoP Standard
        set_animus_rank(0, 20) -- Rank 0 (Recruit) up to Level 20
        set_animus_rank(1, 40) -- Rank 1 (Veteran) up to Level 40
        set_animus_rank(2, 50) -- Rank 2 (Master)  up to Level 49
        set_animus_rank(3, 60) -- Rank 3 (Ami)     up to Level 59
    end
end
