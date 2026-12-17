-- =========================================================
-- SYNAPTIX UNIFIED MOD CONFIGURATION
-- =========================================================
-- Single source of truth for ALL mods (server + client).
--
-- Each entry:
--   mode = "enable" / "disable"
--   type = 0  -> Server only   (loads Mod_*.lua / System_Mod_*.lua)
--          1  -> Client only   (sent to client DLL via control plane)
--          2  -> Server + Client (both)
--
-- Server side: key name must match the file suffix.
--   "GameCredits" -> Mod_GameCredits.lua / System_Mod_GameCredits.lua
-- Client side: key name must match the C++ adapter Name().
--   "GameCredits" -> ModCredits::Name() == "GameCredits"
--
-- The flat _G.ClientModConfig table (consumed by the C++ control plane and
-- streamed to the client) is AUTO-GENERATED at the bottom of this file from
-- every entry whose type is 1 or 2. Do not hand-edit it elsewhere.

_G.ModConfig = {
    -- ── Server + Client (type 2) ──────────────────────────────────────────
    GameCredits      = { mode = "enable",  type = 2 }, -- Custom branding credits (server data + client render)
    ClientStrings    = { mode = "disable",  type = 2 }, -- Server-driven UI string overrides
    AnimusRank       = { mode = "enable",  type = 2 }, -- Animus rank scaling (server) + display (client)
    HideLootName       = { mode = "enable", type = 2 }, -- Hide ground loot names (anti-picker bot) — server Init() sets config, client hooks rendering
    MountSystem        = { mode = "enable", type = 2 }, -- Mount Equipment Slot & Mobility System (server + client)
    RightClickBuff     = { mode = "enable", type = 2 }, -- Right-Click Remove Buff (Server-Authoritative Cancel & Client Detection)
    MaxStackSize       = { mode = "enable", type = 2 }, -- Extended Item Stack Size (Server + Client, Default: 200, Max: 255)
    StatUncap          = { mode = "enable", type = 2 }, -- Extended Stat Limits & 32-bit Wire Protocol (HP/FP/SP/DP/Atk/Def)
    ItemLock           = { mode = "enable", type = 2 }, -- Item Lock / Seal System (Server Validation & Client UI)
    CameraUnlock       = { mode = "enable", type = 2 }, -- Camera Max Zoom-Out Unlock (Server-Driven Config & Client CCamera Hook)
    BuffExtension      = { mode = "enable", type = 2 }, -- Extended Continuous Effect Capacity (up to 16 Help / 8..16 Harmful slots)
    NpcBuffer          = { mode = "enable", type = 2 }, -- Sanctuary NPC Buffer (Button 156, native [17,115]/[17,116], Ether of Heaven UI)
    ItemCollection     = { mode = "enable", type = 2 }, -- Item Collection Codex (RF 4.55 -> AoP 4.15, [85,18] + TCP 1300/1301, Ctrl+J / /collection / NPC 158)
    AuctionHouse       = { mode = "enable", type = 2 }, -- Cross-Race Auction House (Gold/Racial/Cash, Zero-Tax, Portable Ctrl+H / /ah / NPC Btn 157)
    PartySizeExpansion = { mode = "enable", type = 2 }, -- 12-Player Party Expansion (Server + Client)
    AutoReconnect      = { mode = "disable", type = 2 }, -- In-Process Resumable TLS Transport (shipped disabled until TLS cert thumbprint & SPKI pin are provisioned)


    -- ── Server only (type 0) ──────────────────────────────────────────────
    BankMoneyLimit   = { mode = "enable",  type = 0 }, -- Custom bank money limits
    FontOverride     = { mode = "enable",  type = 0 }, -- Custom GDI font for server console
    GMCommand        = { mode = "enable",  type = 0 }, -- Native GM command interface
    ClassEvolution   = { mode = "enable",  type = 0 }, -- 3rd Class Level Expansion Mod
    ContEffect       = { mode = "disable", type = 0 }, -- [RETIRED] Superseded by BuffExtension (type 2); kept disabled for Track 5 additive compatibility
    PlayerMoneyLimit = { mode = "enable",  type = 0 }, -- Player Inventory Currency Limit Mod
    MasterSkillForce = { mode = "enable", type = 0 }, -- Master Skill & Force Bypass Mod
    AutoLoot         = { mode = "enable", type = 0 }, -- Auto-loot monster drops to inventory
    ChannelNoDrop    = { mode = "enable", type = 0 }, -- Suppress monster item drops on Ch.2/Ch.3 maps (EXP normal)
    UpgradeRateAndProtection = { mode = "enable", type = 0 }, -- Custom upgrade success/destroy/downgrade rates + protection
    ZoneEngine       = { mode = "enable", type = 0 }, -- Hybrid Rust+C++ ZoneServer acceleration engine (AES-NI broadcast, Save pre-filter, Spatial mirror)
    WarSimulationBots = { mode = "enable", type = 0 }, -- Autonomous 1-2,532 multi-race Lv75 Beelzebub war simulation & stress benchmark

    -- ── Client only (type 1) ──────────────────────────────────────────────
    DiscordRPC         = { mode = "enable", type = 2 }, -- Discord Rich Presence (client-side via named pipe IPC)
    Ping               = { mode = "enable", type = 1 }, -- In-game ping monitor
    FPS                = { mode = "enable", type = 1 }, -- FPS counter
    CooldownTimer      = { mode = "enable", type = 1 }, -- Skill cooldown timer
    GradeVisuals       = { mode = "enable", type = 1 }, -- Item grade 0-11 palette, shimmer borders & Grade 11 set effect parity
    BorderGradeIcon    = { mode = "enable", type = 1 }, -- Item grade border on slot icons
    BorderGradeTooltip = { mode = "enable", type = 1 }, -- Item grade border in tooltips
    MapLimitPatch      = { mode = "enable", type = 1 }, -- Client-side map count limit patch
    ThreadOptimizer    = { mode = "enable", type = 1 }, -- CPU Thread Affinity & P-Core Priority Lock (Anti Micro-Stutter)

    -- ── UI / Presentation (client only, type 1) ────────────────────────────
    -- UI feature switches only. Editable titles, taglines and button labels:
    -- Synaptix/Config/UIConfig.lua. Visual design/layout remains in client C++.
    RecreateLobby      = { mode = "enable", type = 1 }, -- Lobby UI; editable content in Config/UIConfig.lua
    RecreateCharacterSelection = { mode = "enable", type = 1 }, -- Character Selection UI (V2: custom layout and entrance, native controls moved under a press lease; End/Esc return to the Lobby)
    RecreateCharacterCreation = { mode = "enable", type = 1 }, -- Character Creation UI (V1: Race, Attribute, Create and Rotate restyled on the native rectangles; card, class icons and name box stay native; input unchanged)
    RecreateHudGauges  = { mode = "enable", type = 1 }, -- HUD gauges (spike: test panel drawn inside the native pass, native gauge hidden); flag file Synaptix/hud_gauges_native.flag restores the native look; writes Synaptix/RecreateHudGauges-probe.log while logging is on
    RecreateWindowChrome = { mode = "enable", type = 1 }, -- Window chrome (spike S5a: survey of the window family, numbered outlines over the native windows); flag file Synaptix/window_chrome_native.flag turns the overlay off; writes Synaptix/RecreateWindowChrome-probe.log while logging is on
    NativeFont = { mode = "enable", type = 1 }, -- Native Latin UI text: Bahnschrift; restart client to apply. native_font_legacy.flag retains the original face.
    InGameProbe        = { mode = "enable", type = 1 }, -- Passive in-game UI probe (logs only, draws nothing); writes Synaptix/InGameProbe-probe.log while logging is on
    -- Watermark is independent; UIConfig.RecreateLobby does not configure its text.
    Watermark          = { mode = "enable", type = 1 }, -- Protected by: Synaptix (lobby seal)
}

-- ── AUTO-GENERATE _G.ClientModConfig (type 1 & 2 only) ────────────────────
-- Flat { name = "enable"/"disable" } table, exactly the shape the C++
-- ParseClientModConfig() expects. Keeps the wire format unchanged.
_G.ClientModConfig = {}
for name, def in pairs(_G.ModConfig) do
    if type(def) == "table" and (def.type == 1 or def.type == 2) then
        _G.ClientModConfig[name] = def.mode
    end
end
