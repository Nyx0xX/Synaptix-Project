-- =========================================================
-- USER CONFIGURATION: RIGHT-CLICK REMOVE BUFF MOD
-- =========================================================
-- Configure buff cancellation rules, axis gates, and deny lists.
-- Modifying this file and running 'LuaManager:Reload()' updates rules live without restart.

Mod_RightClickBuff = {
    -- Master Switch for Right-Click Buff Cancellation
    Enabled          = true,

    -- Axis Gates:
    -- AllowHelp    : Allow cancelling beneficial buffs (contType 1)
    -- AllowHarmful : Allow cancelling harmful debuffs (contType 0)
    AllowHelp        = true,
    AllowHarmful     = false,

    -- Fallback allow policy if no specific deny or override matches
    DefaultAllow     = true,

    -- Override specific CalcEffectBit values:
    -- [packedCode] = true (force allow) or false (force deny)
    -- E.g.: [0x1005] = true
    Override         = {},

    -- Hard Deny Lists (Cannot be cancelled under any circumstance):
    -- DenyEffectCode : Table of byEffectCode to deny, e.g. [1] = true
    -- DenySkillIndex : Table of wEffectIndex to deny, e.g. [105] = true
    DenyEffectCode   = {},
    DenySkillIndex   = {},

    -- Maximum cancel requests allowed per player per second (1 - 20)
    RateLimitPerSec  = 5,

    -- Server Console Logging
    LogRemoved       = true,
    LogDenied        = false
}

return Mod_RightClickBuff
