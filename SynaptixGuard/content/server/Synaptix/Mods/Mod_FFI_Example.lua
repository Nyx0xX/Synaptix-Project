-- =========================================================
-- SYNAPTIX FFI EXAMPLE MODULE
-- =========================================================
-- This module demonstrates the High-Performance API usage.

local function OnChatFFI(player, msg)
    -- Command: %stats (FFI)
    if msg == "%stats" then
        
        -- 1. Standard Calls (Turbocharged by FFI)
        local hp = player:GetHP()
        local fp = player:GetFP()
        local sp = player:GetSP()




        local dp = player:GetDefense() -- Or GetDP()
        local dalant, gold = player:GetMoney()
        local cp, pvp_cash = player:GetContributionPoint()
        local race = player:GetRace()
        local name = player:GetName()
        local level = player:GetLevel() -- Native Call
        local exp, loss_exp = player:GetExp()
        
        -- Extended Info
        local bag, trunk, ext_trunk = player:GetStorageInfo()
        local class_in_guild = player:GetClassInGuild()
        local map_code = player:GetMapCode()
        local x, y, z = player:GetPosition()
        local has_amp = player:HasBoxOfAMP()

        -- Logic: Race & Gender
        local race_name = "Unknown"
        local gender = "M"
        if race == 0 then race_name = "Bellato"; gender = "M" end
        if race == 1 then race_name = "Bellato"; gender = "F" end
        if race == 2 then race_name = "Cora"; gender = "M" end
        if race == 3 then race_name = "Cora"; gender = "F" end
        if race == 4 then race_name = "Accretia"; gender = "N/A" end

        -- Output Formatting (User Requested Style)
        print("==================================================")
        print(" GENERAL INFO:")
        print(string.format(" Name: %s", name))
        print(string.format(" Race: %s Alliance", race_name))
        print(string.format(" Gender: %s", gender))
        print(string.format(" Level: %d", level))
        print(string.format(" Initial Class: (Not Mapped)"))
        print(string.format(" Class: (Not Mapped)"))
        print(string.format(" Race Rank: (Not Mapped)"))
        print(string.format(" Contrb. Pt: %.0f", cp))
        print(string.format(" Guild: (Not Mapped)"))
        
        print("\n STATUS INFO:")
        print(string.format(" HP: %d / %d", hp, hp)) -- Max HP not mapped yet
        print(string.format(" FP: %d / %d", fp, fp))
        print(string.format(" SP: %d / %d", sp, sp))
        print(string.format(" Def. Gauge: %d", dp))
        print(string.format(" Exp. Points: %.4f %%", exp))
        print(string.format(" Money: %d Dalant, %d Gold", dalant, gold))
        
        -- Placeholders for deep fields
        print("\n ABILITY INFO (Partial):")
        print(" Melee/Range/Summon/Force/Shield: (Requires Deep Struct RE)")
        print(" Elem. Resist: (Requires Deep Struct RE)")

        print("\n POINT INFORMATION:")
        print(string.format(" PVP Cash: %.0f", pvp_cash))
        print(" Temporary/Certain/Slaughter/Hunting/Gold: (Requires Deep Struct RE)")
        
        print("\n PHYSICAL LOCATION:")
        print(string.format(" Map: %d", map_code))
        print(string.format(" Pos: %.1f, %.1f, %.1f", x, y, z))
        print(string.format(" BoxOfAMP: %s", tostring(has_amp)))
        print(string.format(" Storage: Bag(%d) Trunk(%d) Ext(%d)", bag, trunk, ext_trunk))
        print("==================================================")
        
        -- [DEBUG 2] Position Scanner (Find X, Y, Z) (Removed)
        
        return false -- Block native chat
    end

    return true
end

-- Register Hook Automatically
if RegisterHook then
    RegisterHook("OnChat", OnChatFFI)
end
