-- System_Mod_BankMoneyLimit.lua
-- Synaptix Internal Logic for Bank Limits
-- Reads _G.BankLimitConfig set by the User Mod

System_Mod_BankMoneyLimit = System_Mod_BankMoneyLimit or {}

function System_Mod_BankMoneyLimit.Init()
    local Config = _G.BankLimitConfig or {}

    -- Developer Hard Limits (Safety Cap)
    local DEV_MAX_DALANT = 100000000000.0 -- 100 Billion
    local DEV_MAX_GOLD = 100000000.0      -- 100 Million
    local NATIVE_DALANT = 1000000000.0    -- 1 Billion
    local NATIVE_GOLD = 500000.0          -- 500k

    -- Apply Custom or Native Limits
    local finalDalant = math.min(Config.MaxDalant or NATIVE_DALANT, DEV_MAX_DALANT)
    local finalGold = math.min(Config.MaxGold or NATIVE_GOLD, DEV_MAX_GOLD)

    if Synaptix.DebugMode then
        print("[Synaptix] Bank Limit System: ACTIVE")
        print(string.format(" >> Target: %.0f Dalant / %.0f Gold", finalDalant, finalGold))
    end

    -- Apply Patches using Synaptix.Memory
    local TargetAddresses = {
        -- Gold Limit Constant (0x1405E4330)
        { Addr = 0x1405E4330, Type = "Double", Value = finalGold, Name = "Bank_Gold_Max_Limit" },

        -- Dalant Limit Constant (0x1405E4338)
        { Addr = 0x1405E4338, Type = "Double", Value = finalDalant, Name = "Bank_Dalant_Max_Limit" }
    }

    for _, target in ipairs(TargetAddresses) do
        local success = false
        if Synaptix.Memory.WriteDouble then
            success = Synaptix.Memory.WriteDouble(target.Addr, target.Value)
        else
            print(" >> [Error] Synaptix.Memory.WriteDouble not found! Core outdated.")
        end

        if success then
            if Synaptix.DebugMode then
                print(string.format(" >> [SUCCESS] Patched %s at 0x%X", target.Name, target.Addr))
            end
        end
    end
end
