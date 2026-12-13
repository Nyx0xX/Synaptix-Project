-- Mod_AnimusRank.lua
-- Custom Synaptix Animus Rank Configuration

Mod_AnimusRank = Mod_AnimusRank or {}

function Mod_AnimusRank.Init()
    if type(set_animus_rank) == "function" then
        -- We override the system defaults here
        if Synaptix.DebugMode then
            print("[Synaptix::Mods] Applying Advanced Animus Rank Thresholds...")
        end
        
        -- Mapping: set_animus_rank(rankIndex, targetLevel)
        set_animus_rank(0, 20) -- Recruit (1-20)
        set_animus_rank(1, 40) -- Veteran (21-40)
        set_animus_rank(2, 50) -- Master  (41-49)
        set_animus_rank(3, 75) -- Ami     (50-74) -> Extended to 74
        set_animus_rank(4, 82) -- Flare   (75-82) -> Rank 4 triggers at Lv 75!
    end
end
