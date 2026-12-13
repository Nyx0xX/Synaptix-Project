-- =========================================================
-- Mod: Master Skill & Force Bypass (Universal)
-- =========================================================
-- This mod allows Grade 3 characters to use Master Tier skills
-- without having the hardcoded PT Mastery requirements.
-- 
-- [Logic]
-- 1. Bypasses server-side mastery checks.
-- 2. Redirects cooldowns to virtual slots to avoid collisions.
-- 3. Synchronizes character Grade context.
-- =========================================================

Mod_MasterSkillForce = Mod_MasterSkillForce or {}

-- [Level Configuration]
-- Set the minimum level required to use Master Skills.
-- If set to 'nil' or commented out, it will automatically follow 
-- the 'Mod_ClassEvolution.MinLevel_3rdClass' setting.
Mod_MasterSkillForce.MinLevel = nil 

if Synaptix.DebugMode then 
    print("[Mod::MasterSkillForce] User Configuration Loaded.")
end
