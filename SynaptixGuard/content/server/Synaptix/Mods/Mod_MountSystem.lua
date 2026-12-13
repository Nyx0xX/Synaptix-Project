-- =========================================================
-- MOD: MountSystem
-- =========================================================
-- Manages mount equipment redirection, mobility, and speed.

_G.Mod_MountSystem = _G.Mod_MountSystem or {}

_G.Mod_MountSystem.Enabled = true

function _G.Mod_MountSystem.Init()
    if Synaptix.DebugMode then
        print("[Synaptix::Mods] MountSystem initialized.")
    end
end
