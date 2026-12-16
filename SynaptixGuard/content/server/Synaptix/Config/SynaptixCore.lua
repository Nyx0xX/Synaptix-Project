-- SynaptixCore.lua
-- Professional Server Configuration
-- Structured using Lua Tables

SynaptixConfig = {}

-- Network Configuration
SynaptixConfig.Network = {
    -- IP Whitelist
    Whitelist = {
        "127.0.0.1"     -- Localhost Only (Development Mode)
    }
}

-- Global Database Configuration
SynaptixConfig.Database = {
    AutoDeploy = true,          -- Automatically create Windows DSN & SQL Logins if they don't exist
    ServerIP = "127.0.0.1",
    Database = "RF_World",
    DSN = "RF_WORLD",
    User = os.getenv("SYNAPTIX_MSSQL_USER") or "",
    Pass = os.getenv("SYNAPTIX_MSSQL_PASS") or "",
    Driver = "ODBC Driver 18 for SQL Server" -- Ultra modern default (18/17)
}

-- SynaptixLicense v1 Configuration (Server-Side Entitlements)
-- Uses Ed25519-signed manifests bound to the VPS HWID with a 72-hour signed
-- offline grace cache. Zero secrets or private keys are stored in this file.
SynaptixConfig.License = {
    CustomerID = os.getenv("SYNAPTIX_CUSTOMER_ID") or "",
    CacheDir = "Synaptix/Cache",    -- Directory for the 72h signed offline grace cache
    LicenseUrl = ""                 -- Optional override; empty = official GitHub Pages v1/customers/<CustomerID>.json
}
