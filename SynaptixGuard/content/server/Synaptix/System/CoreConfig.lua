-- =========================================================
-- SYNAPTIX GAMEGUARD - CORE SYSTEM CONFIGURATION
-- =========================================================
-- This file is part of the protected 'System' folder.
-- Changing these settings is NOT recommended for end-users.

Synaptix = Synaptix or {}

-- [CoreMode]
-- 1: Released (Minimalist logs, professional branding)
-- 2: Dev (Verbose logs, detailed hook installation info)
Synaptix.CoreMode = 1

Synaptix.DebugMode = (Synaptix.CoreMode == 2)

-- [INTERNAL]
Synaptix.Version = "1.0"
Synaptix.Codename = "Synaptix GameGuard"
Synaptix.Discord = "Nyx_0xX"
if Synaptix.CoreMode == 2 then print("[BIOS] Synaptix Config: Master Config Applied.") end
