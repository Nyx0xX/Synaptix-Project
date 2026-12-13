-- System_Mod_ServerRates.lua
-- Implements the logic for calculating dynamic server rates based on Config/ServerRates.lua

local Config = require("Synaptix.Config.ServerRates")

-- Helper: Get Rate Table for Level
local function GetBracket(level)
    -- 1. Search in defined brackets
    for _, bracket in ipairs(Config) do
        if level <= bracket.MaxLevel then
            return bracket
        end
    end
    
    -- 2. Fallback: If level > MaxLevel, use Default table
    -- We wrap Config.Default in a structure that matches { Normal, Premium }
    return { 
        Normal = Config.Default, 
        Premium = Config.Default 
    }
end

-- Helper: Pattern Scan Global Rates
local ffi = require("ffi")

if not Synaptix then Synaptix = {} end
Synaptix.RateGlobals = {}

local RVA_SetServerRate = 0x18F480
local RATE_NAMES = {
    "ItemRoot",         "MineSpeed",         "Force",          "Mastery",
    "Animus",           "PlayerExp",         "DarkHole",       "LostExp",
    "UnitHit",          "Prem_Mining",       "Prem_PlayerExp", "Prem_Animus",
    "Prem_BaseMastery", "Prem_ForceMastery", "Prem_ItemDrop",  "Prem_Pvp",
    "Prem_LostExp"
}

-- Resolve Global Addresses via Pattern Scanning (Bypassing dormant C++ resolver)
local function ResolveGlobalRates()
    if Synaptix.DebugMode then
        print("[Synaptix] Lua: Resolving Global Rates via FFI Pattern Scan...")
    end
    
    local base = ffi.cast("uintptr_t", ffi.C.GetModuleHandleA(nil))
    local funcStart = base + RVA_SetServerRate
    local pScan = ffi.cast("uint8_t*", funcStart + 0x10) -- Skip prologue
    
    local resolvedCount = 0
    for _, name in ipairs(RATE_NAMES) do
        local found = false
        for j = 0, 63 do -- Scan 64 bytes
             -- Pattern: F3 0F 11 05 (movss [rip+offset], xmm0)
            if pScan[0] == 0xF3 and pScan[1] == 0x0F and pScan[2] == 0x11 and pScan[3] == 0x05 then
                local offset = ffi.cast("int32_t*", pScan + 4)[0]
                local nextInstr = ffi.cast("uintptr_t", pScan) + 8
                local targetAddr = nextInstr + offset
                
                Synaptix.RateGlobals[name] = ffi.cast("float*", targetAddr)
                pScan = pScan + 8
                found = true
                resolvedCount = resolvedCount + 1
                break
            end
            pScan = pScan + 1
        end
        if not found and Synaptix.DebugMode then print(" >> [ERROR] Could not resolve rate: " .. name) end
    end
    if Synaptix.DebugMode then
        print(string.format("[Synaptix] Resolved %d global rates addresses.", resolvedCount))
    end
end

-- Override SynaptixPlayer.SetGlobalRate to use resolved addresses
function SynaptixPlayer.SetGlobalRate(key, value)
    if not key or not value then return end

    -- Ensure Resolved
    if not Synaptix.RateGlobals or not next(Synaptix.RateGlobals) then
        ResolveGlobalRates()
    end

    local pRate = Synaptix.RateGlobals[key]
    if pRate then
        pRate[0] = value
        -- print(string.format("[Rate] Set %s -> %.2f", key, value))
    else
        print(string.format("[Rate] Error: Unknown Rate Type '%s'", key))
    end
end

-- [NEW] Force Native Globals to prevent Double Calculation
-- 1. For Hooked Systems (Exp, Animus, Mastery): Set Native to 1.0 (Lua handles Multiplier)
-- 2. For Unhooked Systems (Drop, Mine): Set Native to Config Value (Native handles Multiplier)

if SynaptixPlayer.SetGlobalRate then
    
    -- A. Hooked Systems -> Force 1.0
    SynaptixPlayer.SetGlobalRate("PlayerExp", 1.0)
    SynaptixPlayer.SetGlobalRate("Prem_PlayerExp", 1.0)
    
    SynaptixPlayer.SetGlobalRate("Animus", 1.0)
    SynaptixPlayer.SetGlobalRate("Prem_Animus", 1.0)
    
    SynaptixPlayer.SetGlobalRate("Mastery", 1.0)
    SynaptixPlayer.SetGlobalRate("Prem_BaseMastery", 1.0)
    
    SynaptixPlayer.SetGlobalRate("Force", 1.0)
    SynaptixPlayer.SetGlobalRate("Prem_ForceMastery", 1.0)
    
    SynaptixPlayer.SetGlobalRate("LostExp", 1.0)
    SynaptixPlayer.SetGlobalRate("Prem_LostExp", 1.0)
    SynaptixPlayer.SetGlobalRate("Prem_Pvp", 1.0)
    
    -- B. Unhooked Systems -> Set Desired Value
    local G = Config.Globals
    if G then
        -- Drop
        SynaptixPlayer.SetGlobalRate("ItemRoot", G.Drop.Normal)
        SynaptixPlayer.SetGlobalRate("Prem_ItemDrop", G.Drop.Premium)
        
        -- Mine
        SynaptixPlayer.SetGlobalRate("MineSpeed", G.Mine.Normal)
        SynaptixPlayer.SetGlobalRate("Prem_Mining", G.Mine.Premium)
        
        -- Misc
        SynaptixPlayer.SetGlobalRate("DarkHole", G.DarkHoleReward)
        SynaptixPlayer.SetGlobalRate("UnitHit", G.UnitHitExp)
    end
end

-- Global Function called by C++ Hook
-- Global Function called by C++ Hook
-- Returns: Multiplier (number)
function GetServerRate(player, type)
    if not player then return 1.0 end
    
    -- Using SynaptixPlayer::GetLevel() (RVA 0x48F00)
    local level = player:GetLevel()
    
    -- [NEW] If calculating Animus Rate, use Animus Level for bracket lookup!
    if type == "Animus" then
        local animusLv = player:GetAnimusLevel()
        if animusLv and animusLv > 0 then
            level = animusLv
            -- print(string.format("[Logic] Using Animus Level: %d", level))
        end
    end

    -- Safety
    if not level then level = 1 end

    local isPremium = false
    if player.IsPremium then
        isPremium = player:IsPremium()
    end
    
    local bracket = GetBracket(level)
    local rates = isPremium and bracket.Premium or bracket.Normal
    
    local multiplier = rates[type] or 1.0
    
    -- Debug Print
    -- print(string.format("[Rate] Lvl:%d IsPrem:%s Type:%s -> x%.1f", level, tostring(isPremium), type, multiplier))
    
    return multiplier
end
