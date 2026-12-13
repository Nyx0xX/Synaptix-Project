-- SYNAPTIX UI CONTENT CONFIGURATION
-- Text/content only. Layout, colors, fonts and effects belong to the C++ UI.
-- Feature enable/disable remains in ModConfig.lua.
-- Requires matching UIConfig-capable client/server DLLs.
-- After editing: reload server Lua (or restart server), then restart the game client.
-- Use UTF-8 text. An empty Tagline intentionally hides that optional line.
-- Button labels change presentation only, never the native action.

_G.UIConfig = {
    RecreateLobby = {
        Title = "Reforged Faith Online",
        Subtitle = "Episode 1: Ether of Heaven",
        Tagline = "A covenant above Novus.",
        Buttons = {
            Start = "START",
            Credits = "CREDITS",
            Exit = "EXIT",
        },
    },
    -- Add future UI feature sections here using their registered feature names.
}
