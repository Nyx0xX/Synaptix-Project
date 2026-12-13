-- =========================================================
-- MOD: HideLootName
-- =========================================================
-- Replaces visible ground loot item names with a custom string
-- to prevent picker bots from identifying items.
--
-- Config:
--   LootNameReplacement = "Box"  (max 31 chars)

_G.Mod_HideLootName = _G.Mod_HideLootName or {}

-- Default replacement name (admin can change this)
_G.Mod_HideLootName.LootNameReplacement = ""

function _G.Mod_HideLootName.Init()
    local replacement = _G.Mod_HideLootName.LootNameReplacement or ""

    -- Trim whitespace
    replacement = replacement:match("^%s*(.-)%s*$") or ""

    -- Default fallback
    if replacement == "" then
        replacement = "Synaptix"
    end

    -- Truncate to 31 chars
    if #replacement > 31 then
        replacement = replacement:sub(1, 31)
    end

    -- Store in global for ControlPlane access
    _G.HideLootNameConfig = {
        LootNameReplacement = replacement
    }

    if Synaptix.DebugMode then
        print("[Synaptix::Mods] HideLootName: Replacement Name = '" .. replacement .. "'")
    end
end
