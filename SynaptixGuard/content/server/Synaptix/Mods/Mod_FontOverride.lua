-- =========================================================
-- MOD: Font Override Configuration
-- =========================================================
-- Changes the global font used by the server's GDI windows.

Mod_FontOverride = {
    -- The name of the font to use.
    -- Common options: "Consolas", "Courier New", "Impact", "Arial", "Lucida Console"
    FontName = "Consolas",

    -- Font size is currently fixed by the engine's CreateFontA call parameters,
    -- but we override the face name.
}

if Synaptix.DebugMode then print("[Config] Mod_FontOverride Loaded.") end
