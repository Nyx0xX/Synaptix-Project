-- =========================================================
-- MOD CONFIG: ZoneEngine
-- =========================================================
-- User-facing subsystem toggles for the Synaptix ZoneEngine
-- (Rust x64 staticlib + C++ MinHook native accelerator inside Synaptix-core.dll).
-- Every subsystem falls back safely to the native ZoneServer routine if disabled.
-- =========================================================

Mod_ZoneEngine = {
    -- Master switch (must also have ZoneEngine = "enable" in Config/ModConfig.lua)
    Enabled = true,

    -- Phase 1: Encrypt broadcast packets once with hardware AES-NI and fan out to recipients
    EnableBatchBroadcast = true,

    -- Phase 1: Accelerate unicast CNetProcess::LoadSendMsg with hardware AES-NI
    EnableUnicastAESNI = true,

    -- Phase 1b: Pre-filter CUserDB::UpdateContUserSave timers before 75 KB /RTCs stack fill
    EnableUserSaveFilter = true,

    -- Phase 2: Flat spatial player mirror + active-sector bitset skip for CircleReport
    EnableSpatialMirror = true,

    -- Phase 3: Active-socket send loop (skips idle ring buffers locklessly before SendLoop)
    EnableActiveSendLoop = true,

    -- Phase 3: Quantised BSP terrain height memoization for CLevel::GetNextYposForServer
    EnableBspHeightCache = true,

    -- QA / Staging verification: compare Rust spatial query against native CObjectList traversal
    SpatialParityAudit = false,

    -- Periodic metrics log interval in seconds (0 disables periodic logging)
    StatsIntervalSeconds = 60,
}
