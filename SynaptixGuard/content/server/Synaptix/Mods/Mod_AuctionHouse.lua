-- ============================================================================
-- Mod_AuctionHouse.lua
-- Synaptix Mod: Cross-Race Auction House Configuration
-- ============================================================================
-- NOTE: Master enable/disable switch is configured in Config/ModConfig.lua:
--       _G.ModConfig.AuctionHouse = { mode = "enable", type = 2 }
--
-- CURRENCY MODES:
--   "gold"   (RECOMMENDED) Universal character Gold (m_dwGold / tbl_base.Gold).
--            100% atomic on ZoneServer main thread with zero external DB deps.
--   "racial" Native racial currency (Dalant / Disena / CP via m_dwDalant).
--   "cash"   Legacy MSSQL RF_BILLING.dbo.tbl_UserStatus.Cash via BillingDSN.
--            IMPORTANT DEPLOYMENT CAVEAT:
--              SynaptixAuthServer v2 + SynaptixWebsite store Cash balances in
--              PostgreSQL (account_billing.cash_balance), NOT MSSQL RF_BILLING.
--              Enabling "cash" against an unpopulated RF_BILLING DB would cause
--              split-brain balances. The server FAILS CLOSED on startup if
--              Currency = "cash" and BillingDSN is empty or cannot probe
--              tbl_UserStatus. Keep Currency = "gold" unless MSSQL RF_BILLING
--              is your authoritative live Cash ledger.

AuctionHouseConfig = {
    CrossRace      = true,       -- true = all 3 races share listings; false = native per-race partition
    Currency       = "gold",     -- "gold" | "racial" | "cash"
    CurrencyLabel  = "",         -- Optional UI override (empty = auto: "Gold" / "Cash" / native racial)
    ZeroTax        = true,       -- true = 0% sale tax and zero patriarch/guild vault deposits
    TaxRatePercent = 0,          -- Sale tax percentage (0..20) used only when ZeroTax = false
    FlatRegFee     = 0,          -- Optional flat registration deposit (0 = free if ZeroTax, else native price/1000)
    AllowPortable  = true,       -- Allow Ctrl+H, /ah, and NPC Button ID 157 portable access (bypass store range)
    NpcButtonId    = 157,        -- Custom NPC dialog button ID (Contract Freeze v1: 157)
    MaxPrice       = 2000000000, -- Authoritative price cap (<= 2,000,000,000)

    -- Optional Billing ODBC DSN (used ONLY when Currency = "cash")
    BillingDSN     = "",         -- e.g. "RF_BILLING" (empty = fail-closed when Currency = "cash")
    BillingUser    = os.getenv("SYNAPTIX_BILLING_USER") or "",
    BillingPass    = os.getenv("SYNAPTIX_BILLING_PASS") or "",

    LogOperations  = false,      -- Verbose server console audit logging
}

return AuctionHouseConfig
