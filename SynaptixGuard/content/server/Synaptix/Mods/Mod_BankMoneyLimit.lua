-- Mod_BankMoneyLimit.lua
-- User Configuration for Bank Limits
-- This file is intended for Server Admins to configure limits.
-- NOTE: System logic is loaded automatically by ModLoader.

-- Define Global Configuration Table
_G.BankLimitConfig = {
    -- Maximum Storage Limits (Native: 1B Dalant / 500k Gold)
    -- WARNING: Display issues may occur if Dalant > 2.1 Billion.
    MaxDalant = 100000000000.0, -- 100 Billion
    MaxGold = 50000000.0        -- 50 Million
}
