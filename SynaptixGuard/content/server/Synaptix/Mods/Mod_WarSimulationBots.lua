-- =========================================================
-- USER CONFIGURATION: WAR SIMULATION BOTS MOD
-- =========================================================
-- Hot-reloadable configuration for 1-2,532 autonomous Lv75 Beelzebub (+7)
-- multi-race player simulation bots. Edit and run %luareload to apply live.
--
-- Progressive Stress Ladder (GM Chat or Server Control Console):
--   Stage 1 (Smoke):   %bot spawn 0 5
--   Stage 2 (Skirmish):%bot spawn all 60      -> %bot action start
--   Stage 3 (Medium):  %bot clear all         -> %bot spawn all 500  -> %bot action start
--   Stage 4 (Heavy):   %bot clear all         -> %bot spawn all 1200 -> %bot action start
--   Stage 5 (Max Cap): %bot clear all         -> %bot spawn all 2532 -> %bot action start
--   Diagnostics:       %bot status            (phase us, buffer queued, skips, packets/s)
--   A/B AOI Toggle:    %bot radius 80         vs %bot radius 0 (unlimited default)

Mod_WarSimulationBots = {
    Enabled                  = true,
    MaxBots                  = 2532,   -- Matches ZoneServer MAX_PLAYERS
    RequiredGrade            = 2,      -- Minimum GM grade (in-game %bot); console bypasses

    -- Movement & AI Cadence
    MovementUpdateHz         = 5,      -- Adaptively scales when visible bot count exceeds budget
    MoveSpeedMetersPerSec    = 5.5,

    -- Combat Tuning (~6-12s Lv75 Beelzebub war TTK)
    CombatIntervalMs         = 1400,
    InfiniteHp               = true,   -- Unkillable bots for continuous combat & FPS/benchmark tests (set false for normal 6-12s TTK)
    BotMaxHp                 = 120000,
    DamageGenMin             = 7500,
    DamageGenMax             = 13500,
    DamageSkillMin           = 13000,
    DamageSkillMax           = 22000,
    DamageForceMin           = 15000,
    DamageForceMax           = 26000,
    CritChancePct            = 20,
    CritMultiplier           = 1.5,

    -- Resurrection, Keepalive & Scatter
    AutoResurrectDelaySec    = 10,
    KeepaliveIntervalMs      = 4000,   -- Sends native [4,10] RealFix heartbeat so idle bots never vanish at 10s
    ScatterRadiusMin         = 10.0,
    ScatterRadiusMax         = 30.0,
    DefaultSpawnScatterSmall = 80.0,   -- Default scatter when spawning <= 10 bots
    DefaultSpawnScatterMass  = 900.0,  -- Full-map random scatter up to 900 range when spawning > 10 bots

    -- AOI & Socket Buffer Backpressure
    -- DefaultViewRadius = 0.0 keeps AOI unlimited to expose true CPU/render/socket bottlenecks.
    -- Use %bot radius 80 in-game to compare against radial AOI culling.
    DefaultViewRadius         = 0.0,
    ObserverBufferWatermark   = 8000,  -- Skip non-critical move/combat sends above 8KB queued
    ObserverSpawnWatermark    = 16000, -- Pause spawn/despawn frames above 16KB queued
    TickByteBudgetPerObserver = 4096,  -- Max bot bytes queued per observer per OnRun tick

    -- Character name prefixes per race (RF Online wire packet _other_shape_all_zocl limits names to 16 chars total,
    -- so [Synaptix]Bel / [Synaptix]Cor / [Synaptix]Acc = 13 chars + 1..844 fits all 2,532 multi-race bots cleanly).
    Names = {
        Bellato  = { "[Synaptix]Bel" },
        Cora     = { "[Synaptix]Cor" },
        Accretia = { "[Synaptix]Acc" }
    }
}

return Mod_WarSimulationBots
