-- =========================================================
-- SYSTEM MOD: WAR SIMULATION BOTS BOOTSTRAPPER
-- =========================================================
-- Merges User Configurations from Mods/Mod_WarSimulationBots.lua, derives
-- StatUncap wire parity from ModConfig.StatUncap, pushes the policy snapshot
-- to C++, and idempotently chains Server_OnCommand for %bot dispatch.

local function ClampNumber(val, minVal, maxVal, fallback)
    local num = tonumber(val)
    if not num then return fallback end
    if num < minVal then return minVal end
    if num > maxVal then return maxVal end
    return num
end

local function CopyNameList(src, dst)
    if type(src) ~= "table" then return end
    for _, entry in ipairs(src) do
        if type(entry) == "string" and entry ~= "" then
            table.insert(dst, string.sub(entry, 1, 16))
        end
    end
end

System_Mod_WarSimulationBots = {
    HARD_MAX_BOTS = 2532,

    Config = {
        Enabled                  = true,
        MaxBots                  = 2532,
        RequiredGrade            = 2,
        MovementUpdateHz         = 5,
        MoveSpeedMetersPerSec    = 5.5,
        CombatIntervalMs         = 1400,
        InfiniteHp               = false,
        BotMaxHp                 = 120000,
        DamageGenMin             = 7500,
        DamageGenMax             = 13500,
        DamageSkillMin           = 13000,
        DamageSkillMax           = 22000,
        DamageForceMin           = 15000,
        DamageForceMax           = 26000,
        CritChancePct            = 20,
        CritMultiplier           = 1.5,
        AutoResurrectDelaySec    = 10,
        KeepaliveIntervalMs      = 4000,   -- [4,10] RealFix heartbeat (prevents 10s client idle hide)
        ScatterRadiusMin         = 10.0,
        ScatterRadiusMax         = 30.0,
        DefaultSpawnScatterSmall = 80.0,
        DefaultSpawnScatterMass  = 900.0,
        DefaultViewRadius        = 0.0,   -- 0.0 = unlimited AOI (stress benchmark default)
        ObserverBufferWatermark  = 8000,
        ObserverSpawnWatermark   = 16000,
        TickByteBudgetPerObserver = 4096,
        UseStatUncapDamage       = false,
        Names = {
            Bellato  = {},
            Cora     = {},
            Accretia = {}
        }
    },

    _WrappedCommandFn = nil,

    InstallCommandChain = function()
        local prev = _G.Server_OnCommand
        if prev == System_Mod_WarSimulationBots._WrappedCommandFn then
            return
        end

        local function wrappedOnCommand(player, msg)
            local prefix = (type(_G.Mod_GMCommand) == "table" and _G.Mod_GMCommand.SystemPrefix) or "%"
            if type(msg) == "string" and string.sub(msg, 1, 1) == prefix then
                local body = string.sub(msg, 2)
                local head = string.lower(string.sub(body, 1, 4))
                if head == "bot" or head == "bot " then
                    if not System_Mod_WarSimulationBots.Config.Enabled then
                        if player and player.SendSystemMessage then
                            player:SendSystemMessage("[WarSimulationBots] Mod is disabled.")
                        end
                        return true
                    end
                    if synaptix_bot_command then
                        return synaptix_bot_command(player, body) == true
                    end
                end
            end

            if type(prev) == "function" then
                return prev(player, msg)
            end
            return false
        end

        System_Mod_WarSimulationBots._WrappedCommandFn = wrappedOnCommand
        _G.Server_OnCommand = wrappedOnCommand
    end,

    Init = function()
        local cfg = System_Mod_WarSimulationBots.Config

        -- 1. Check ModConfig master toggle
        local def = _G.ModConfig and _G.ModConfig.WarSimulationBots
        local mode = (type(def) == "table") and def.mode or def
        if mode ~= "enable" then
            cfg.Enabled = false
            if apply_war_simulation_bots_policy then
                apply_war_simulation_bots_policy()
            end
            return
        end

        -- 2. Derive StatUncap wire parity dynamically from ModConfig.StatUncap
        local uncapDef = _G.ModConfig and _G.ModConfig.StatUncap
        local uncapMode = (type(uncapDef) == "table") and uncapDef.mode or uncapDef
        cfg.UseStatUncapDamage = (uncapMode == "enable")

        -- 3. Merge operator overrides from Mod_WarSimulationBots
        local user = _G.Mod_WarSimulationBots or {}
        cfg.Enabled = (user.Enabled ~= false)
        cfg.MaxBots = math.floor(ClampNumber(user.MaxBots, 1, System_Mod_WarSimulationBots.HARD_MAX_BOTS, 2532))
        cfg.RequiredGrade = math.floor(ClampNumber(user.RequiredGrade, 0, 10, 2))
        cfg.MovementUpdateHz = math.floor(ClampNumber(user.MovementUpdateHz, 1, 20, 5))
        cfg.MoveSpeedMetersPerSec = ClampNumber(user.MoveSpeedMetersPerSec, 1.0, 20.0, 5.5)
        cfg.CombatIntervalMs = math.floor(ClampNumber(user.CombatIntervalMs, 400, 10000, 1400))
        local rawHp = tonumber(user.BotMaxHp)
        cfg.InfiniteHp = (user.InfiniteHp == true) or (rawHp ~= nil and rawHp <= 0)
        if cfg.InfiniteHp and (rawHp == nil or rawHp <= 0) then
            cfg.BotMaxHp = 120000
        else
            cfg.BotMaxHp = math.floor(ClampNumber(rawHp, 1000, 2000000000, 120000))
        end

        cfg.DamageGenMin   = math.floor(ClampNumber(user.DamageGenMin,   1, 100000000, 7500))
        cfg.DamageGenMax   = math.floor(ClampNumber(user.DamageGenMax,   cfg.DamageGenMin, 100000000, math.max(cfg.DamageGenMin, 13500)))
        cfg.DamageSkillMin = math.floor(ClampNumber(user.DamageSkillMin, 1, 100000000, 13000))
        cfg.DamageSkillMax = math.floor(ClampNumber(user.DamageSkillMax, cfg.DamageSkillMin, 100000000, math.max(cfg.DamageSkillMin, 22000)))
        cfg.DamageForceMin = math.floor(ClampNumber(user.DamageForceMin, 1, 100000000, 15000))
        cfg.DamageForceMax = math.floor(ClampNumber(user.DamageForceMax, cfg.DamageForceMin, 100000000, math.max(cfg.DamageForceMin, 26000)))

        cfg.CritChancePct = math.floor(ClampNumber(user.CritChancePct, 0, 100, 20))
        cfg.CritMultiplier = ClampNumber(user.CritMultiplier, 1.0, 5.0, 1.5)
        cfg.AutoResurrectDelaySec = math.floor(ClampNumber(user.AutoResurrectDelaySec, 1, 120, 10))
        cfg.KeepaliveIntervalMs = math.floor(ClampNumber(user.KeepaliveIntervalMs, 1000, 8000, 4000))
        cfg.ScatterRadiusMin = ClampNumber(user.ScatterRadiusMin, 0.0, 200.0, 10.0)
        cfg.ScatterRadiusMax = ClampNumber(user.ScatterRadiusMax, cfg.ScatterRadiusMin, 900.0, math.max(cfg.ScatterRadiusMin, 30.0))
        cfg.DefaultSpawnScatterSmall = ClampNumber(user.DefaultSpawnScatterSmall, 2.0, 2000.0, 80.0)
        cfg.DefaultSpawnScatterMass  = ClampNumber(user.DefaultSpawnScatterMass,  2.0, 2000.0, 900.0)
        cfg.DefaultViewRadius = ClampNumber(user.DefaultViewRadius, 0.0, 2000.0, 0.0)

        cfg.ObserverBufferWatermark  = math.floor(ClampNumber(user.ObserverBufferWatermark,  0, 35000, 8000))
        cfg.ObserverSpawnWatermark   = math.floor(ClampNumber(user.ObserverSpawnWatermark,   0, 38000, 16000))
        cfg.TickByteBudgetPerObserver = math.floor(ClampNumber(user.TickByteBudgetPerObserver, 256, 32768, 4096))

        cfg.Names = { Bellato = {}, Cora = {}, Accretia = {} }
        if type(user.Names) == "table" then
            CopyNameList(user.Names.Bellato,  cfg.Names.Bellato)
            CopyNameList(user.Names.Cora,     cfg.Names.Cora)
            CopyNameList(user.Names.Accretia, cfg.Names.Accretia)
        end

        -- 4. Push snapshot to C++ Engine
        if apply_war_simulation_bots_policy then
            apply_war_simulation_bots_policy()
        end

        -- 5. Chain Server_OnCommand safely after all mods loaded
        System_Mod_WarSimulationBots.InstallCommandChain()

        if Synaptix and Synaptix.DebugMode then
            print(string.format(
                "[Synaptix::WarSimulationBots] Active: MaxBots=%d ViewRadius=%.1fm HP=%d StatUncap=%s",
                cfg.MaxBots, cfg.DefaultViewRadius, cfg.BotMaxHp, tostring(cfg.UseStatUncapDamage)
            ))
        end
    end
}

return System_Mod_WarSimulationBots
