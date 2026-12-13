-- =========================================================
-- SYSTEM LOGIC: CONTINUOUS EFFECT ENGINE (NATIVE PERSISTENCE)
-- =========================================================
-- Version: 4.0 (Async Persistent-ODBC C++ Bridge, Zero CMainThread Stall)
-- Table: tbl_Synaptix_DB_ModContEffect
-- =========================================================

local Logic = {}

-- [BITWISE DECODER]
-- Matches native _SFCONT_DB_BASE::_LIST::SetKey formula
function Logic.UnpackKey(dwKey)
    if not dwKey or dwKey == 0 then return nil end
    local bit = require("bit")

    return {
        dur   = bit.band(dwKey, 0xFFF),                  -- Bits 0-11
        lv    = bit.band(bit.rshift(dwKey, 12), 0xF),    -- Bits 12-15
        idx   = bit.band(bit.rshift(dwKey, 16), 0x3FF),  -- Bits 16-25
        code  = bit.band(bit.rshift(dwKey, 26), 0x3),    -- Bits 26-27
        order = bit.band(bit.rshift(dwKey, 28), 0xF)     -- Bits 28-31
    }
end

-- [MAIN-THREAD TICK CALLBACK: APPLY LOADED BUFFS]
function Logic.ApplyLoaded(player, h8, h9, h10, h11, h12, d8, d9, d10, d11, d12)
    if not player then return end
    if not (Synaptix and Synaptix.ContEffect and Synaptix.ContEffect.Add) then return end

    local hcf = { h8, h9, h10, h11, h12 }
    local dcf = { d8, d9, d10, d11, d12 }

    -- Process HCF (Help Skills 8-12) | byContCode = 1
    for i = 1, 5 do
        local key = tonumber(hcf[i]) or 0
        if key > 0 then
            local ok, data = pcall(Logic.UnpackKey, key)
            if ok and data and data.code > 0 then
                pcall(Synaptix.ContEffect.Add, player, 1, data.code, data.idx, data.lv, data.dur)
            end
        end
    end

    -- Process DCF (Harmful Skills 8-12) | byContCode = 0
    for i = 1, 5 do
        local key = tonumber(dcf[i]) or 0
        if key > 0 then
            local ok, data = pcall(Logic.UnpackKey, key)
            if ok and data and data.code > 0 then
                pcall(Synaptix.ContEffect.Add, player, 0, data.code, data.idx, data.lv, data.dur)
            end
        end
    end
end

_G.Synaptix_ContEffect_ApplyLoaded = Logic.ApplyLoaded

-- [EVENT: ON_LOGIN] (Offloaded onto C++ persistent-ODBC async DB worker)
function Logic.OnLogin(player)
    if not player then return end
    if Synaptix and Synaptix.ContEffectAsyncLoad then
        local ok, queued = pcall(Synaptix.ContEffectAsyncLoad, player)
        if not ok then
            print("[Synaptix::ContEffect] AsyncLoad error: " .. tostring(queued))
        elseif not queued then
            print("[Synaptix::ContEffect] WARNING: AsyncLoad queue full for player.")
        end
    end
end

-- [EVENT: ON_LOGOUT] (Offloaded onto C++ persistent-ODBC async DB worker)
function Logic.OnLogout(player)
    if not player then return end
    local okSer, serial = pcall(function() return player:GetSerial() end)
    if not okSer or not serial or serial == 0 then return end

    local sets = {}
    for i = 8, 12 do
        sets["HCF" .. i] = 0
        sets["DCF" .. i] = 0
    end

    if Synaptix and Synaptix.ContEffect and Synaptix.ContEffect.GetList then
        local okList, buffs = pcall(Synaptix.ContEffect.GetList, player)
        if okList and type(buffs) == "table" then
            for _, b in ipairs(buffs) do
                if type(b) == "table" and b.dwKey then
                    local okUnpack, data = pcall(Logic.UnpackKey, b.dwKey)
                    if okUnpack and data and data.order >= 8 and data.order <= 12 then
                        local prefix = (b.contCode == 0) and "DCF" or "HCF"
                        sets[prefix .. data.order] = b.dwKey
                    end
                end
            end
        end
    end

    if Synaptix and Synaptix.ContEffectAsyncSave then
        local ok, queued = pcall(
            Synaptix.ContEffectAsyncSave,
            serial,
            sets.HCF8, sets.HCF9, sets.HCF10, sets.HCF11, sets.HCF12,
            sets.DCF8, sets.DCF9, sets.DCF10, sets.DCF11, sets.DCF12
        )
        if not ok then
            print("[Synaptix::ContEffect] AsyncSave error: " .. tostring(queued))
        elseif not queued then
            print("[Synaptix::ContEffect] WARNING: AsyncSave queue full for serial=" .. tostring(serial))
        end
    end
end

-- [HOOK REGISTRATION]
function Logic.Init()
    if Synaptix and Synaptix.Events and Synaptix.Events.Register then
        pcall(Synaptix.Events.Register, "OnPlayerLogin", Logic.OnLogin)
        pcall(Synaptix.Events.Register, "OnPlayerLogout", Logic.OnLogout)
    end

    if Synaptix and Synaptix.CoreMode == 2 then
        print("[Synaptix::ContEffect] Native Persistence Engine v4.0 (Async ODBC) Loaded.")
    end
end

return Logic
