-- =========================================================
-- SYSTEM LOGIC: CONTINUOUS EFFECT ENGINE (NATIVE PERSISTENCE)
-- =========================================================
-- Version: 3.0 (True Native Horizontal Bit-Packing)
-- Table: tbl_Synaptix_DB_ModContEffect
-- =========================================================

local Logic = {}

-- [DATABASE INITIALIZATION]
function Logic.GetConnection()
    local db = SynaptixConfig.Database
    local luasql = require("luasql.odbc")
    local env = luasql.odbc()
    local conn, err = env:connect(db.DSN, db.User, db.Pass)
    if not conn then
        print("[Synaptix::ContEffect] ERROR: Could not connect to Database (" .. db.DSN .. "): " .. tostring(err))
        if env then pcall(function() env:close() end) end
        return nil, nil
    end
    return conn, env
end

-- [BITWISE DECODER]
-- Matches native _SFCONT_DB_BASE::_LIST::SetKey formula
function Logic.UnpackKey(dwKey)
    if not dwKey or dwKey == 0 then return nil end
    local bit = require("bit")
    
    return {
        dur   = bit.band(dwKey, 0xFFF),             -- Bits 0-11
        lv    = bit.band(bit.rshift(dwKey, 12), 0xF),    -- Bits 12-15
        idx   = bit.band(bit.rshift(dwKey, 16), 0x3FF),  -- Bits 16-25
        code  = bit.band(bit.rshift(dwKey, 26), 0x3),    -- Bits 26-27
        order = bit.band(bit.rshift(dwKey, 28), 0xF)     -- Bits 28-31
    }
end

-- [EVENT: ON_LOGIN]
function Logic.OnLogin(player)
    local serial = player:GetSerial()
    local conn, env = Logic.GetConnection()
    if not conn then return end

    -- Fetch horizontal row
    local query = string.format("SELECT * FROM tbl_Synaptix_DB_ModContEffect WHERE Serial = %d", serial)
    local cur = conn:execute(query)
    if not cur then
        pcall(function() conn:close() end)
        if env then pcall(function() env:close() end) end
        return
    end
    local row = cur:fetch({}, "a")
    
    if row then
        -- Process HCF (Help Skills 8-12) | byContCode = 1
        for i = 8, 12 do
            local val = row["HCF" .. i]
            local key = val and tonumber(val) or 0
            local data = Logic.UnpackKey(key)
            if data and data.code > 0 then
                Synaptix.ContEffect.Add(player, 1, data.code, data.idx, data.lv, data.dur)
            end
        end
        -- Process DCF (Harmful Skills 8-12) | byContCode = 0
        for i = 8, 12 do
            local val = row["DCF" .. i]
            local key = val and tonumber(val) or 0
            local data = Logic.UnpackKey(key)
            if data and data.code > 0 then
                Synaptix.ContEffect.Add(player, 0, data.code, data.idx, data.lv, data.dur)
            end
        end
    end

    pcall(function() cur:close() end)
    pcall(function() conn:close() end)
    if env then pcall(function() env:close() end) end
end

-- [EVENT: ON_LOGOUT]
function Logic.OnLogout(player)
    local serial = player:GetSerial()
    local conn, env = Logic.GetConnection()
    if not conn then return end

    -- Fetch current shadow buffs from Native API
    local buffs = Synaptix.ContEffect.GetList(player)
    local sets = {}
    
    -- Initialize all to 0
    for i = 8, 12 do
        sets["HCF" .. i] = 0
        sets["DCF" .. i] = 0
    end

    -- Map buffs to HCF/DCF based on m_byContCode (Verified)
    if buffs then
        for _, b in ipairs(buffs) do
            local data = Logic.UnpackKey(b.dwKey)
            if data then
                local prefix = (b.contCode == 0) and "DCF" or "HCF"
                if data.order >= 8 and data.order <= 12 then
                    sets[prefix .. data.order] = b.dwKey
                end
            end
        end
    end

    -- Single Horizontal Update
    local query = string.format([[
        IF EXISTS (SELECT 1 FROM tbl_Synaptix_DB_ModContEffect WHERE Serial = %d)
            UPDATE tbl_Synaptix_DB_ModContEffect SET 
                HCF8=%d, HCF9=%d, HCF10=%d, HCF11=%d, HCF12=%d,
                DCF8=%d, DCF9=%d, DCF10=%d, DCF11=%d, DCF12=%d,
                UpdateDate=GETDATE()
            WHERE Serial=%d
        ELSE
            INSERT INTO tbl_Synaptix_DB_ModContEffect (Serial, HCF8, HCF9, HCF10, HCF11, HCF12, DCF8, DCF9, DCF10, DCF11, DCF12)
            VALUES (%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d)
    ]], 
    serial, 
    sets.HCF8, sets.HCF9, sets.HCF10, sets.HCF11, sets.HCF12,
    sets.DCF8, sets.DCF9, sets.DCF10, sets.DCF11, sets.DCF12,
    serial,
    serial,
    sets.HCF8, sets.HCF9, sets.HCF10, sets.HCF11, sets.HCF12,
    sets.DCF8, sets.DCF9, sets.DCF10, sets.DCF11, sets.DCF12)

    conn:execute(query)
    pcall(function() conn:close() end)
    if env then pcall(function() env:close() end) end
end

-- [HOOK REGISTRATION]
function Logic.Init()
    -- Integration with Synaptix Event System
    Synaptix.Events.Register("OnPlayerLogin", Logic.OnLogin)
    Synaptix.Events.Register("OnPlayerLogout", Logic.OnLogout)
    
    if Synaptix.CoreMode == 2 then
        print("[Synaptix::ContEffect] Native Persistence Engine v3.0 Loaded.")
    end
end

return Logic
