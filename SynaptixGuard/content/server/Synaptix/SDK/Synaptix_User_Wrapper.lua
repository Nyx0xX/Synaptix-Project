-- =============================================================
-- SYNAPTIX USER WRAPPER (SDK)
-- =============================================================
-- User-facing wrapper for custom gameplay logic.
-- =============================================================

---@class SynaptixPlayer
---@field m_address number Player object memory address
local SynaptixPlayer = {}

-- =============================================================

--- Returns the character name.
---@return string name
function SynaptixPlayer:GetName() end

--- Returns the current character level.
---@return number level
function SynaptixPlayer:GetLevel() end

--- Returns current HP.
---@return number hp
function SynaptixPlayer:GetHP() end

--- Returns current FP.
---@return number fp
function SynaptixPlayer:GetFP() end

--- Returns current SP.
---@return number sp
function SynaptixPlayer:GetSP() end

--- Returns current defense.
---@return number defense
function SynaptixPlayer:GetDefense() end

--- Returns the Animus level.
---@return number level
function SynaptixPlayer:GetAnimusLevel() end

--- Returns current currency.
---@return number money
function SynaptixPlayer:GetMoney() end

--- Sets the current currency value.
---@param amount number
function SynaptixPlayer:SetMoney(amount) end

--- Returns the character position.
---@return number x
---@return number y
---@return number z
function SynaptixPlayer:GetPosition() end

--- Returns the `CPlayer` memory address.
---@return number address
function SynaptixPlayer:GetAddress() end

--- Returns premium status.
---@return boolean is_premium
function SynaptixPlayer:IsPremium() end

--- Sets a global server rate.
---@param key string
---@param value number
function SynaptixPlayer:SetGlobalRate(key, value) end

--- Sends a system message to the player.
---@param message string
function SynaptixPlayer:SendSystemMessage(message) end

--- Checks whether the player has a specific effect.
---@param effect_id number
---@return boolean has_effect
function SynaptixPlayer:HasEffect(effect_id) end

--- Internal AutoLoot helper.
function SynaptixPlayer:AutoLoot() end

--- Dumps player stats to the server console.
function SynaptixPlayer:Debug_DumpStats() end

return SynaptixPlayer
