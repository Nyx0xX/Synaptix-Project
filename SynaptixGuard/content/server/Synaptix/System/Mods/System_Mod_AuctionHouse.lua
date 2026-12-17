-- ============================================================================
-- System_Mod_AuctionHouse.lua
-- System Logic Loader for Cross-Race Auction House
-- ============================================================================

System_Mod_AuctionHouse = System_Mod_AuctionHouse or {}

function System_Mod_AuctionHouse.Init()
    -- 1. Check master switch in Config/ModConfig.lua
    local def = _G.ModConfig and _G.ModConfig.AuctionHouse
    local mode = (type(def) == "table") and def.mode or def
    if mode ~= "enable" then
        System_Mod_AuctionHouse.Config = {
            Enabled        = false,
            CrossRace      = false,
            Currency       = "racial",
            CurrencyLabel  = "",
            ZeroTax        = false,
            TaxRatePercent = 5,
            FlatRegFee     = 0,
            AllowPortable  = false,
            NpcButtonId    = 157,
            MaxPrice       = 2000000000,
            BillingDSN     = "",
            BillingUser    = "",
            BillingPass    = "",
            LogOperations  = false,
        }
        if apply_auction_house_policy then
            apply_auction_house_policy()
        end
        return
    end

    -- 2. Load user configuration
    local configPath = "Synaptix/Mods/Mod_AuctionHouse.lua"
    pcall(dofile, configPath)

    local cfg = _G.AuctionHouseConfig or {}
    local currency = tostring(cfg.Currency or "gold"):lower()
    if currency ~= "gold" and currency ~= "racial" and currency ~= "dalant" and currency ~= "cash" and currency ~= "cashcoin" then
        print("[Synaptix::AuctionHouse] WARNING: Invalid Currency '" .. currency .. "'; defaulting to 'gold'.")
        currency = "gold"
    end

    local taxRate = tonumber(cfg.TaxRatePercent) or 0
    if taxRate < 0 then taxRate = 0 end
    if taxRate > 20 then taxRate = 20 end

    local flatFee = tonumber(cfg.FlatRegFee) or 0
    if flatFee < 0 then flatFee = 0 end

    local maxPrice = tonumber(cfg.MaxPrice) or 2000000000
    if maxPrice < 1 then maxPrice = 1 end
    if maxPrice > 2000000000 then maxPrice = 2000000000 end

    local npcBtnId = tonumber(cfg.NpcButtonId) or 157
    if npcBtnId < 156 or npcBtnId > 255 then npcBtnId = 157 end

    System_Mod_AuctionHouse.Config = {
        Enabled        = true,
        CrossRace      = (cfg.CrossRace ~= false),
        Currency       = currency,
        CurrencyLabel  = tostring(cfg.CurrencyLabel or ""),
        ZeroTax        = (cfg.ZeroTax ~= false),
        TaxRatePercent = math.floor(taxRate),
        FlatRegFee     = math.floor(flatFee),
        AllowPortable  = (cfg.AllowPortable ~= false),
        NpcButtonId    = math.floor(npcBtnId),
        MaxPrice       = math.floor(maxPrice),
        BillingDSN     = tostring(cfg.BillingDSN or ""),
        BillingUser    = tostring(cfg.BillingUser or ""),
        BillingPass    = tostring(cfg.BillingPass or ""),
        LogOperations  = (cfg.LogOperations == true),
    }

    if Synaptix and (Synaptix.DebugMode or Synaptix.CoreMode == 2) then
        print(string.format(
            "[Synaptix::AuctionHouse] Configured: CrossRace=%s Currency=%s ZeroTax=%s Portable=%s NpcBtn=%d",
            tostring(System_Mod_AuctionHouse.Config.CrossRace),
            System_Mod_AuctionHouse.Config.Currency,
            tostring(System_Mod_AuctionHouse.Config.ZeroTax),
            tostring(System_Mod_AuctionHouse.Config.AllowPortable),
            System_Mod_AuctionHouse.Config.NpcButtonId
        ))
    end

    if apply_auction_house_policy then
        apply_auction_house_policy()
    end
end

-- Execute initialization
System_Mod_AuctionHouse.Init()

return System_Mod_AuctionHouse
