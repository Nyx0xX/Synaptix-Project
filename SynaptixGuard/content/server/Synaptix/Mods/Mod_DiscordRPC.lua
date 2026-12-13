-- =========================================================
-- MOD CONFIG: DiscordRPC
-- =========================================================
-- Enables Discord Rich Presence for the ZoneServer.
-- Shows server status, player count, and uptime on
-- the host's Discord profile.
--
-- Requirements:
--   1. Discord app registered at discord.com/developers
--   2. Application ID from the Discord Developer Portal
--   3. Discord client running on the same machine
-- =========================================================

Mod_DiscordRPC = {
    -- Master toggle
    Enabled = true,

    -- Discord Application ID (from Developer Portal)
    -- Create an app at: https://discord.com/developers/applications
    ApplicationId = "1336038725578395668",

    -- Server name shown in Discord presence
    ServerName = "RF Online by Synaptix",
}

-- Populate Discord RPC config cache (sent to client via control plane)
-- This makes the ApplicationId available to the client DLL without hardcoding.
if Mod_DiscordRPC.Enabled and Mod_DiscordRPC.ApplicationId then
    set_discord_rpc_config(Mod_DiscordRPC.ApplicationId)
end
