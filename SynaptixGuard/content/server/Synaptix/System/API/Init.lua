-- =========================================================
-- SYNAPTIX API INITIALIZATION
-- =========================================================

if Synaptix.DebugMode then print("[Init] Loading API Modules...") end

dofile("Synaptix/System/API/System_API_Wrapper.lua")
dofile("Synaptix/System/API/System_API_FFI.lua")

-- [Bridge Compatibility]
if type(add_credit) == "nil" and type(Server_AddCredit) == "function" then
    if Synaptix.DebugMode then print("[Init] Alias 'add_credit' linked.") end
    add_credit = Server_AddCredit
end
