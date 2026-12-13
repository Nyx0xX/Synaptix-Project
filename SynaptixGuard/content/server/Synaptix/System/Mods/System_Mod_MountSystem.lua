-- System_Mod_MountSystem.lua
-- Bootstrap: Load config and initialize MountSystem mod

System_Mod_MountSystem = System_Mod_MountSystem or {}

function System_Mod_MountSystem.Init()
    if _G.Mod_MountSystem and _G.Mod_MountSystem.Init then
        _G.Mod_MountSystem.Init()
    end
end
