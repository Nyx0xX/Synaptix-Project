-- System_Mod_FontOverride.lua
-- Internal system handler for font override

local def = _G.ModConfig and _G.ModConfig.FontOverride
local mode = (type(def) == "table") and def.mode or def
if mode ~= "enable" then return end

local config = _G.Mod_FontOverride or { FontName = "Consolas" }

-- Call the C++ API to set the global font override string
if Synaptix.SetFontOverride then
    Synaptix.SetFontOverride(config.FontName)
    if Synaptix.DebugMode then 
        print("[System] Font Override Applied: " .. config.FontName) 
    end
else
    print("[Error] Synaptix.SetFontOverride API not found!")
end
