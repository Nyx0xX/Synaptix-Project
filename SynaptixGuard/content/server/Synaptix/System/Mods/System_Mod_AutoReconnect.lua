-- ============================================================================
-- System_Mod_AutoReconnect.lua
-- System Logic Loader & Policy Validator for AutoReconnect
-- ============================================================================

System_Mod_AutoReconnect = System_Mod_AutoReconnect or {}

local function clampInt(v, lo, hi, fallback)
    local n = tonumber(v)
    if not n then
        return fallback
    end
    n = math.floor(n)
    if n < lo then return lo end
    if n > hi then return hi end
    return n
end

local function cleanHex(s)
    if type(s) ~= "string" then
        return ""
    end
    return (s:gsub("[%s:%-]", ""):lower())
end

local function isHexOfLen(s, expectedLen)
    return type(s) == "string" and #s == expectedLen and s:match("^[0-9a-f]+$") ~= nil
end

function System_Mod_AutoReconnect.Init()
    local def = _G.ModConfig and _G.ModConfig.AutoReconnect
    local mode = (type(def) == "table") and def.mode or def

    if mode ~= "enable" then
        System_Mod_AutoReconnect.Config = {
            Enabled                = false,
            TlsListenHost          = "0.0.0.0",
            TlsListenPort          = 27880,
            NativeBackendPort      = 27780,
            CertStoreLocation      = "LocalMachine",
            CertStoreName          = "My",
            CertThumbprint         = "",
            AllowEphemeralDevCert  = false,
            DevCertDnsName         = "localhost",
            GraceMs                = 30000,
            AdmissionTtlMs         = 5000,
            MaxRecordBytes         = 65535,
            PerSessionS2CBytes     = 8 * 1024 * 1024,
            PerSessionC2SBytes     = 1 * 1024 * 1024,
            PerSessionHardBytes    = 16 * 1024 * 1024,
            AggregateServerBytes   = 256 * 1024 * 1024,
            MaxProvisionalGlobal   = 100,
            MaxProvisionalPerIp    = 4,
            ExpectedBuildDigestHex = "",
            LogEvents              = false,
        }
        if apply_auto_reconnect_policy then
            apply_auto_reconnect_policy()
        end
        return
    end

    local configPath = "Synaptix/Mods/Mod_AutoReconnect.lua"
    pcall(dofile, configPath)
    local cfg = _G.AutoReconnectConfig or {}

    local tlsPort    = clampInt(cfg.TlsListenPort, 1, 65535, 27880)
    local nativePort = clampInt(cfg.NativeBackendPort, 1, 65535, 27780)
    local graceMs    = clampInt(cfg.GraceMs, 30000, 45000, 30000)
    local admitTtl   = clampInt(cfg.AdmissionTtlMs, 1000, 15000, 5000)
    local maxRec     = clampInt(cfg.MaxRecordBytes, 4096, 65535, 65535)
    local s2cCap     = clampInt(cfg.PerSessionS2CBytes, 65536, 16 * 1024 * 1024, 8 * 1024 * 1024)
    local c2sCap     = clampInt(cfg.PerSessionC2SBytes, 65536, 4 * 1024 * 1024, 1 * 1024 * 1024)
    local hardCap    = clampInt(cfg.PerSessionHardBytes, s2cCap + c2sCap, 32 * 1024 * 1024, 16 * 1024 * 1024)
    local aggCap     = clampInt(cfg.AggregateServerBytes, hardCap, 1024 * 1024 * 1024, 256 * 1024 * 1024)
    local provGlobal = clampInt(cfg.MaxProvisionalGlobal, 1, 1024, 100)
    local provPerIp  = clampInt(cfg.MaxProvisionalPerIp, 1, 64, 4)

    local storeLoc = (cfg.CertStoreLocation == "CurrentUser") and "CurrentUser" or "LocalMachine"
    local storeName = (type(cfg.CertStoreName) == "string" and #cfg.CertStoreName > 0) and cfg.CertStoreName or "My"
    local thumbprint = cleanHex(cfg.CertThumbprint)
    local allowDevCert = (cfg.AllowEphemeralDevCert == true)
    local devDns = (type(cfg.DevCertDnsName) == "string" and #cfg.DevCertDnsName > 0) and cfg.DevCertDnsName or "localhost"
    local listenHost = (type(cfg.TlsListenHost) == "string" and #cfg.TlsListenHost > 0) and cfg.TlsListenHost or "0.0.0.0"
    local buildDigest = cleanHex(cfg.ExpectedBuildDigestHex)
    if buildDigest ~= "" and not isHexOfLen(buildDigest, 64) then
        print("[AutoReconnect] Invalid ExpectedBuildDigestHex (must be 64 hex chars); disabling fail-closed.")
        buildDigest = ""
        mode = "disable"
    end

    local valid = (mode == "enable")
    if tlsPort == nativePort then
        print("[AutoReconnect] TlsListenPort must be distinct from NativeBackendPort; disabling fail-closed.")
        valid = false
    end
    if not allowDevCert and not isHexOfLen(thumbprint, 40) then
        print("[AutoReconnect] Missing/invalid 40-hex CertThumbprint and AllowEphemeralDevCert=false; disabling fail-closed.")
        valid = false
    end

    System_Mod_AutoReconnect.Config = {
        Enabled                = valid,
        TlsListenHost          = listenHost,
        TlsListenPort          = tlsPort,
        NativeBackendPort      = nativePort,
        CertStoreLocation      = storeLoc,
        CertStoreName          = storeName,
        CertThumbprint         = thumbprint,
        AllowEphemeralDevCert  = allowDevCert,
        DevCertDnsName         = devDns,
        GraceMs                = graceMs,
        AdmissionTtlMs         = admitTtl,
        MaxRecordBytes         = maxRec,
        PerSessionS2CBytes     = s2cCap,
        PerSessionC2SBytes     = c2sCap,
        PerSessionHardBytes    = hardCap,
        AggregateServerBytes   = aggCap,
        MaxProvisionalGlobal   = provGlobal,
        MaxProvisionalPerIp    = provPerIp,
        ExpectedBuildDigestHex = buildDigest,
        LogEvents              = (cfg.LogEvents == true),
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format("[AutoReconnect] Policy loaded: enabled=%s tls=%s:%d -> native=127.0.0.1:%d grace=%dms",
            tostring(valid), listenHost, tlsPort, nativePort, graceMs))
    end

    if apply_auto_reconnect_policy then
        apply_auto_reconnect_policy()
    end
end

System_Mod_AutoReconnect.Init()

return System_Mod_AutoReconnect
