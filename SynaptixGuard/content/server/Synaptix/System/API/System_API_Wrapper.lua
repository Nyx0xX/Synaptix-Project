-- =============================================================
-- SYNAPTIX GAMEGUARD WRAPPER DEFINITION
-- =============================================================
-- This file serves as the OFFICIAL REFERENCE for the Synaptix API.
-- It documents all methods exposed by the C++ Engine.
-- Use this file to see what functions are available for 'player'.
-- =============================================================

---@class SynaptixPlayer
---@field m_address number The memory address of the player object


-- =============================================================
-- 1. ATTRIBUTES (Getters/Setters)
-- =============================================================

local ffi = require("ffi")



----------------------------------------------------------------
-- FFI OPTIMIZATIONS (Level 2)
----------------------------------------------------------------

function SynaptixPlayer:GetMoney()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        -- SWITCH: Using Embedded Struct because Native Call (RVA 0xF710) is returning garbage.
        return tonumber(ptr.m_kDB.m_dwDalant), tonumber(ptr.m_kDB.m_dwGold)
    end
    return 0, 0
end

function SynaptixPlayer:GetRace()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return tonumber(ptr.m_kDB.m_byRace)
    end
    return 0
end

function SynaptixPlayer:GetPvpPoint() -- legacy capitalization check
    return self:GetPvPPoint()
end

function SynaptixPlayer:GetContributionPoint()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return tonumber(ptr.m_kDB.m_dContributionPoint), tonumber(ptr.m_kDB.m_dPvPCash)
    end
    return 0, 0
end

-- Alias for legacy
function SynaptixPlayer:GetPvPPoint() return self:GetContributionPoint() end

function SynaptixPlayer:GetExp()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return tonumber(ptr.m_kDB.m_fExp), tonumber(ptr.m_kDB.m_dLossExp)
    end
    return 0, 0
end

function SynaptixPlayer:GetName()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return ffi.string(ptr.m_kDB.m_szName)
    end
    return ""
end

function SynaptixPlayer:GetMapCode()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return tonumber(ptr.m_kDB.m_byMapCode)
    end
    return 0
end

function SynaptixPlayer:HasBoxOfAMP()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return (ptr.m_kDB.m_bBoxOfAMP == 1)
    end
    return false 
end

function SynaptixPlayer:GetStorageInfo()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return tonumber(ptr.m_kDB.m_byBagNum), tonumber(ptr.m_kDB.m_byTrunkSlot), tonumber(ptr.m_kDB.m_byExtTrunkSlot)
    end
    return 0, 0, 0
end

function SynaptixPlayer:GetClassInGuild() 
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        return tonumber(ptr.m_kDB.m_byClassInGuild)
    end
    return 0 
end

-- Skipping GetDP, GetPvPPoint, etc. unless we have Native Functions mapped.

--- Returns the current Level of the character (1-66).
---@return number level
function SynaptixPlayer:GetLevel() 
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        if Synaptix.FFI.fn_GetLevel then
            return Synaptix.FFI.fn_GetLevel(ptr)
        end
    end
    return 1
end

-- [FFI OPTIMIZATON]
-- These functions override the C-Binding for maximum speed.
-- [FFI NATIVE CALLS]
-- Using RVAs from SynaptixAddresses.h for speed + correctness
function SynaptixPlayer:GetHP()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        if Synaptix.FFI.fn_GetHP then
            return Synaptix.FFI.fn_GetHP(ptr)
        end
    end
    return 0
end

function SynaptixPlayer:GetFP()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        if Synaptix.FFI.fn_GetFP then
            return Synaptix.FFI.fn_GetFP(ptr)
        end
    end
    return 0
end

function SynaptixPlayer:GetSP()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        if Synaptix.FFI.fn_GetSP then
            return Synaptix.FFI.fn_GetSP(ptr)
        end
    end
    return 0
end

function SynaptixPlayer:GetDP()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        local ptr = ffi.cast("CPlayer*", addr)
        if Synaptix.FFI.fn_GetDP then
            return Synaptix.FFI.fn_GetDP(ptr)
        end
    end
    return 0
end


function SynaptixPlayer:GetPosition()
    local addr = self:GetAddress()
    if addr and addr > 0 then
        -- Position is in CGameObject (Base).
        -- Verified via Dump: 0x28 (X), 0x2C (Y), 0x30 (Z)
        local ptr = ffi.cast("char*", addr) 
        local fPos = ffi.cast("float*", ptr + 0x28)
        return tonumber(fPos[0]), tonumber(fPos[1]), tonumber(fPos[2])
    end
    return 0, 0, 0
end





-- Alias for Consistency
-- ALIAS: GetDefense -> GetDP (FFI)
function SynaptixPlayer:GetDefense() return self:GetDP() end

-- [NATIVE BINDINGS]
-- The following functions are implemented in C++.
-- Do NOT define empty stubs for them, or they will overwrite the native functions!

-- function SynaptixPlayer:GetAddress() end
-- function SynaptixPlayer:IsPremium() end
-- function SynaptixPlayer:GetAddress() end
-- function SynaptixPlayer:IsPremium() end
-- function SynaptixPlayer:SetGlobalRate(key, value) end
-- function SynaptixPlayer:SendSystemMessage(message) end
-- function SynaptixPlayer:HasEffect(effect_id) end
-- function SynaptixPlayer:AutoLoot() end
-- function SynaptixPlayer:Debug_DumpStats() end
-- function SynaptixPlayer:GetLevel() end

return SynaptixPlayer
