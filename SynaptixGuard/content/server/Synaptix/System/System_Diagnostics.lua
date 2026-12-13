-- =========================================================
-- SYNAPTIX GAMEGUARD - DIAGNOSTICS & LOGGING SYSTEM
-- =========================================================
Synaptix = Synaptix or {}

-- Internal logging helper
function Synaptix.Log(msg, category)
    -- This calls the C++ binding Lua_SynaptixLog
    if type(msg) ~= "string" then msg = tostring(msg) end
    
    local timestamp = os.date("%Y-%m-%d %H:%M:%S")
    local line = string.format("[%s] %s", timestamp, msg)
    
    -- Sync with C++ Async Logger
    -- C++ handle adding timestamp again, so we just pass the raw message if needed
    -- but for categorized logs, it's better to be explicit.
    if _G.Synaptix.RawLog then
        _G.Synaptix.RawLog(msg, category)
    end
end

-- Global Error Logger (Categorized)
function Synaptix.ReportError(context, err)
    local traceback = debug.traceback(err, 2)
    -- ANSI Codes: \27[1;31m (Bold Red), \27[0m (Reset)
    local report = string.format("\n\27[1;31m========================================\n[ERROR] Context: %s\nTime: %s\nMessage: %s\n----------------------------------------\nTraceback:\n%s\n========================================\27[0m", 
        context, os.date("%Y-%m-%d %H:%M:%S"), tostring(err), traceback)
    
    -- Print to console (Colored)
    print(report)
    
    -- Save to dedicated Error log (Keep clean of ANSI codes for file readability)
    local cleanReport = string.format("\n========================================\n[ERROR] Context: %s\nTime: %s\nMessage: %s\n----------------------------------------\nTraceback:\n%s\n========================================", 
        context, os.date("%Y-%m-%d %H:%M:%S"), tostring(err), traceback)
    
    Synaptix.Log(cleanReport, "Error")
end

-- Hook for checking syntax before loading
function Synaptix.SafeLoad(path)
    local chunk, err = loadfile(path)
    if not chunk then
        Synaptix.ReportError("Syntax Check: " .. path, err)
        return false
    end
    
    local ok, result = pcall(chunk)
    if not ok then
        Synaptix.ReportError("Execution: " .. path, result)
        return false
    end
    
    return true
end

if Synaptix.CoreMode == 2 then
    print("[Diagnostics] Advanced Logging System Initialized.")
end
