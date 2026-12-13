-- =========================================================
-- SYNAPTIX CORE HOOKS (System Logic)
-- =========================================================

if Synaptix.DebugMode then print("[Init] Loading Core Hooks...") end

-- 1. EVENT REGISTRY
Hooks = {
    OnChat = {},
    OnLoop = {},
    OnCheck = {},
    OnLogin = {},
    OnLogout = {}
}

function RegisterHook(event, callback)
    if Hooks[event] then
        table.insert(Hooks[event], callback)
        if Synaptix.DebugMode then print("[System] Hook Registered for: " .. event) end
    else
        print("[System] Error: Invalid Hook Event '" .. event .. "'")
    end
end

-- 2. EVENT DISPATCHERS

local lastTime = 0
function OnLoop(player)
    -- System Heartbeat Throttling (Every 5 seconds)
    local curTime = os.time()
    if curTime > lastTime + 5 then lastTime = curTime end
    
    -- Dispatch to Mods
    for _, func in ipairs(Hooks.OnLoop) do 
        pcall(func, player) 
    end
end

function OnChat(player, message)
    -- A. System Commands (Hardcoded Diagnostics)
    if message == "%scan" and Scanner then 
        Scanner.Scan(player) 
        return false 
    end
    
    if message == "%check" then 
        print(string.format(" [Check] %s > LV:%d", player:GetName(), player:GetLevel())) 
        return false 
    end

    -- B. Dispatch to Mods
    for _, func in ipairs(Hooks.OnChat) do
        local status, result = pcall(func, player, message)
        -- If Mod returns false, BLOCK the chat
        if status and result == false then return false end
    end
    
    return true
end

function OnCheck()
    -- F6 Debug Key
    if SynaptixPlayer and SynaptixPlayer.Debug_DumpStats then 
        SynaptixPlayer.Debug_DumpStats() 
    end
    
    -- Dispatch
    for _, func in ipairs(Hooks.OnCheck) do pcall(func) end
end
