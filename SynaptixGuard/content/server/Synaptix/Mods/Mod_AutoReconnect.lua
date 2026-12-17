-- ============================================================================
-- Mod_AutoReconnect.lua
-- Synaptix Mod: In-Process Resumable TLS Transport (AutoReconnect) Policy
-- ============================================================================
-- Master enable/disable switch lives in Config/ModConfig.lua:
--   _G.ModConfig.AutoReconnect = { mode = "disable", type = 2 }
--
-- SECURITY NOTICE:
--   * Never ship a PFX or private key file in content/.
--   * Install the server TLS certificate + private key in Windows Certificate
--     Store (LocalMachine\My) with read permission for the ZoneServer service
--     account, and set CertThumbprint to its 40-hex SHA-1 thumbprint below.
--   * AllowEphemeralDevCert MUST stay false in production; it exists strictly
--     for local development/testing with in-memory ephemeral certificates.

AutoReconnectConfig = {
    -- Dedicated Schannel TLS 1.2+ listener (must be distinct from NativeBackendPort)
    TlsListenHost         = "0.0.0.0",
    TlsListenPort         = 27880,

    -- Fixed local ZoneServer native game gate (host is ALWAYS 127.0.0.1 in C++)
    NativeBackendPort     = 27780,

    -- Windows Certificate Store lookup (store selection only; clients verify chain + SPKI pin)
    CertStoreLocation     = "LocalMachine", -- "LocalMachine" or "CurrentUser"
    CertStoreName         = "My",
    CertThumbprint        = "",             -- 40-hex SHA-1 thumbprint (required in production)
    AllowEphemeralDevCert = false,          -- Dev/QA ONLY; never enable in production
    DevCertDnsName        = "localhost",

    -- Recovery grace window (clamped to 30000..45000 ms; fixed monotonic deadline per episode)
    GraceMs               = 30000,
    AdmissionTtlMs        = 5000,

    -- Bounded memory and provisional admission caps (fail-closed -> BufferLimit / AdmissionLimit)
    MaxRecordBytes        = 65535,
    PerSessionS2CBytes    = 8 * 1024 * 1024,   -- 8 MiB
    PerSessionC2SBytes    = 1 * 1024 * 1024,   -- 1 MiB
    PerSessionHardBytes   = 16 * 1024 * 1024,  -- 16 MiB including staging
    AggregateServerBytes  = 256 * 1024 * 1024, -- 256 MiB across all sessions
    MaxProvisionalGlobal  = 100,
    MaxProvisionalPerIp   = 4,

    -- Optional 64-hex build profile digest allowlist (empty = default v1 digest)
    ExpectedBuildDigestHex = "",

    -- Operational logging (never logs secrets or resume tokens)
    LogEvents             = false,
}

return AutoReconnectConfig
