-- Synaptix Advanced Server Rates (Release Configuration)
-- This configuration overrides the static ServerRate.ini
-- Rates are applied based on Player Level and Premium Status.
-- Max Level Cap: 81

ServerRates = {
    -- [Level Bracket 1] : 1 - 50 (Early Game - High Rate to catch up)
    [1] = {
        MaxLevel = 50,
        Normal = {
            Exp = 15.0,         
            Animus = 30.0,
            Mastery = 20.0,
            ForceLiver = 20.0,
            Pvp = 1.0,          -- Standard PvP Rate
            DieLoss = 1.0
        },
        Premium = {
            Exp = 30.0,         
            Animus = 60.0,      
            Mastery = 40.0,     
            ForceLiver = 40.0,  
            Pvp = 2.0,          -- 2x PvP Points
            DieLoss = 0.5       
        }
    },

    -- [Level Bracket 2] : 51 - 65 (Mid Game - Medium Rate)
    [2] = {
        MaxLevel = 65,
        Normal = {
            Exp = 10.0,
            Animus = 20.0,
            Mastery = 10.0,
            ForceLiver = 10.0,
            Pvp = 1.0,
            DieLoss = 3.0
        },
        Premium = {
            Exp = 20.0,
            Animus = 40.0,
            Mastery = 20.0,
            ForceLiver = 20.0,
            Pvp = 2.0,
            DieLoss = 1.5
        }
    },

    -- [Level Bracket 3] : 66 - 75 (End Game - Low/Grind Rate)
    [3] = {
        MaxLevel = 75,
        Normal = {
            Exp = 5.0,
            Animus = 10.0,
            Mastery = 5.0,
            ForceLiver = 5.0,
            Pvp = 1.0,
            DieLoss = 5.0
        },
        Premium = {
            Exp = 10.0,
            Animus = 20.0,
            Mastery = 10.0,
            ForceLiver = 10.0,
            Pvp = 2.0,
            DieLoss = 2.5
        }
    },

    -- [Level Bracket 4] : 76 - 81 (Cap Grind - Preserves 2x Premium)
    [4] = {
        MaxLevel = 81,
        Normal = {
            Exp = 2.5,
            Animus = 5.0,
            Mastery = 3.0,
            ForceLiver = 3.0,
            Pvp = 1.0,
            DieLoss = 5.0
        },
        Premium = {
            Exp = 5.0,
            Animus = 10.0,
            Mastery = 6.0,
            ForceLiver = 6.0,
            Pvp = 2.0,
            DieLoss = 2.5
        }
    }
}

-- Global Rates (Applied Server-Wide, handled by Native Engine)
-- These are for systems we have NOT hooked (Drop, Mine, DarkHole).
-- We set the Native Global Variable directly.
ServerRates.Globals = {
    -- Item Drop Rate
    Drop = { Normal = 5.0, Premium = 10.0 }, -- x5 / x10
    
    -- Mining Speed (Higher = Faster?) -> Check Native Logic. Usually Rate > 1.0 is faster.
    Mine = { Normal = 5.0, Premium = 10.0 },
    
    -- Other
    DarkHoleReward = 2.0, -- x2 Reward
    UnitHitExp = 1.0      -- x1 MAU Exp
}

-- Default Fallback (Above Level 81)
ServerRates.Default = {
    Exp = 1.0, 
    Animus = 1.0, 
    Mastery = 1.0, 
    ForceLiver = 1.0, 
    Pvp = 1.0,
    DieLoss = 5.0 
}

return ServerRates
