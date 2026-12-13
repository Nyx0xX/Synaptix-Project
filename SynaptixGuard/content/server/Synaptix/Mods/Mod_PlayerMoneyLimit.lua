-- Mod_PlayerMoneyLimit.lua
-- User Configuration for Player Inventory Currency Limits
-- Note: Max possible value is 4294967295 (Unsigned 32-bit)

PlayerMoneyLimitConfig = {
    -- Default is 4.29B (Engine Physical Max)
    -- You can lower this if you want to restrict players (e.g. 50,000,000 for Gold)
    
    MaxDalant = 4000000000, -- Default: 4.2B (Dalant/Disena/CP)
    MaxGold   = 1000000000, -- Default: 4.2B (Capped at 4.2B for safe storage)
    
}
