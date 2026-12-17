-- =========================================================
-- SYSTEM MOD: NPC BUFFER BOOTSTRAPPER
-- =========================================================
-- Merges user configuration from Mod_NpcBuffer.lua, enforces bounds,
-- and pushes the authoritative snapshot into C++ via apply_npc_buffer_policy().

System_Mod_NpcBuffer = {
    HARD_MAX_RATE = 20,

    Config = {
        Enabled           = true,
        ButtonID          = 156,
        MaxDistance       = 60.0,
        RateLimitPerSec   = 3,
        RequireNpcClass   = true,
        BlockInCombat     = true,
        DefaultLevel      = 6,
        LogPurchases      = false,
        AllowSlashCommand = false,
        RequireGmForSlash = true,
        MinGmGrade        = 2,
        NpcCodes          = {},
        Access = {
            Premium  = false,
            MinLevel = 1,
        },
        Charge = {
            Enabled  = true,
            Currency = "Race",
            Default  = 5000,
        },
        Buffs = {},
    },

    Init = function()
        local def = _G.ModConfig and _G.ModConfig.NpcBuffer
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            System_Mod_NpcBuffer.Config.Enabled = false
            if apply_npc_buffer_policy then
                apply_npc_buffer_policy()
            end
            return
        end

        local user = _G.Mod_NpcBuffer or {}
        local cfg  = System_Mod_NpcBuffer.Config

        cfg.Enabled           = (user.Enabled ~= false)
        cfg.ButtonID          = math.max(156, math.min(255, math.floor(user.ButtonID or 156)))
        cfg.MaxDistance       = math.max(5.0, math.min(500.0, tonumber(user.MaxDistance) or 60.0))
        cfg.RateLimitPerSec   = math.max(1, math.min(System_Mod_NpcBuffer.HARD_MAX_RATE, math.floor(user.RateLimitPerSec or 3)))
        cfg.RequireNpcClass   = (user.RequireNpcClass ~= false)
        cfg.BlockInCombat     = (user.BlockInCombat ~= false)
        cfg.DefaultLevel      = math.max(1, math.min(7, math.floor(user.DefaultLevel or 6)))
        cfg.LogPurchases      = (user.LogPurchases == true)
        cfg.AllowSlashCommand = (user.AllowSlashCommand == true)
        cfg.RequireGmForSlash = (user.RequireGmForSlash ~= false)
        cfg.MinGmGrade        = math.max(0, math.min(10, math.floor(user.MinGmGrade or 2)))

        -- Access table (with legacy flat fallback)
        local uAcc = (type(user.Access) == "table") and user.Access or {}
        cfg.Access.Premium  = (uAcc.Premium == true) or (user.isPremium == true)
        cfg.Access.MinLevel = math.max(1, math.min(99, math.floor(uAcc.MinLevel or user.MinLevel or 1)))

        -- Charge table (with legacy flat fallback)
        local uChg = (type(user.Charge) == "table") and user.Charge or {}
        if uChg.Enabled ~= nil then
            cfg.Charge.Enabled = (uChg.Enabled ~= false)
        elseif user.isCharged ~= nil then
            cfg.Charge.Enabled = (user.isCharged ~= false)
        else
            cfg.Charge.Enabled = true
        end
        cfg.Charge.Currency = tostring(uChg.Currency or user.ChargeCurrency or "Race")
        cfg.Charge.Default  = math.max(0, math.floor(tonumber(uChg.Default or user.DefaultCost) or 5000))

        -- Clone NpcCodes whitelist
        cfg.NpcCodes = {}
        if type(user.NpcCodes) == "table" then
            for k, v in pairs(user.NpcCodes) do
                if type(k) == "string" and v then
                    cfg.NpcCodes[k] = true
                elseif type(v) == "string" then
                    cfg.NpcCodes[v] = true
                end
            end
        end

        -- Clone Buffs catalog (or legacy BuffList)
        cfg.Buffs = {}
        local srcBuffs = (type(user.Buffs) == "table") and user.Buffs or user.BuffList
        if type(srcBuffs) == "table" then
            for _, row in ipairs(srcBuffs) do
                if type(row) == "table" and row.Index ~= nil then
                    table.insert(cfg.Buffs, {
                        Name  = tostring(row.Name or "Buff"),
                        Code  = math.max(0, math.min(2, math.floor(tonumber(row.Code or row.Type) or 1))),
                        Index = math.floor(tonumber(row.Index) or 0),
                        Level = math.max(1, math.min(7, math.floor(tonumber(row.Level) or cfg.DefaultLevel))),
                        Cost  = math.max(0, math.floor(tonumber(row.Cost) or cfg.Charge.Default)),
                        Races = row.Races,
                    })
                end
            end
        end

        if apply_npc_buffer_policy then
            apply_npc_buffer_policy()
        end

        if Synaptix and Synaptix.DebugMode then
            print("[Synaptix::NpcBuffer] Policy active: Buffs=" .. tostring(#cfg.Buffs) ..
                  ", Charged=" .. tostring(cfg.Charge.Enabled) ..
                  ", Currency=" .. cfg.Charge.Currency ..
                  ", Premium=" .. tostring(cfg.Access.Premium))
        end
    end,
}

return System_Mod_NpcBuffer
