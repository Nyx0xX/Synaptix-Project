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
    User = "rfrusworld",
    Pass = "#rf%rusworld",
    Driver = "ODBC Driver 18 for SQL Server" -- Ultra modern default (18/17)
}
