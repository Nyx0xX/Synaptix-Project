-- =========================================================
-- SYSTEM MOD: The Great GM Command Registry (COMPLETE)
-- =========================================================
-- This file is the "Brain" of the GM system based on IDA Pro.

System_Mod_GMCommand = {
    CalculateNativeMask = function(minGrade)
        local mask = 0
        for i = minGrade, 7 do mask = mask + math.floor(2 ^ i) end
        return mask
    end,

    -- Master Database (Full IDA Discovery)
    NativeRegistry = {
        -- [ 01 - 20: ECONOMY & TELEPORT ]
        [1]   = { name = "show me the dalant",   rva = 0x20FF70 },
        [2]   = { name = "show me the gold",     rva = 0x210010 },
        [3]   = { name = "beggar",               rva = 0x20F350 },
        [4]   = { name = "no beggar",            rva = 0x20F3A0 },
        [5]   = { name = "*",                    rva = 0x210150 },
        [6]   = { name = "respawn start",        rva = 0x20E400 },
        [7]   = { name = "respawn stop",         rva = 0x20E540 },
        [8]   = { name = "xyz",                  rva = 0x20E8F0 },
        [9]   = { name = "altexp",               rva = 0x20E9C0 },
        [10]  = { name = "jump",                 rva = 0x20EAF0 },
        [11]  = { name = "gotochar",             rva = 0x214960 },
        [12]  = { name = "gotomon",              rva = 0x214C00 },
        [13]  = { name = "gotonpc",              rva = 0x215430 },
        [14]  = { name = "charcall",             rva = 0x20F580 },
        [15]  = { name = "moncall",              rva = 0x20F5E0 },
        [16]  = { name = "port",                 rva = 0x20EFE0 },
        [17]  = { name = "eder",                 rva = 0x20F050 },
        [18]  = { name = "goto mine",            rva = 0x20F6C0 },
        [19]  = { name = "goto stone",           rva = 0x20F290 },
        [20]  = { name = "goto ship",            rva = 0x20F0C0 },

        -- [ 21 - 40: CHARACTER & STATS ]
        [21]  = { name = "lv",                   rva = 0x20FAD0 },
        [22]  = { name = "allskill",             rva = 0x20FCE0 },
        [23]  = { name = "allskillpt",           rva = 0x211340 },
        [24]  = { name = "recallexp",            rva = 0x20FEB0 },
        [25]  = { name = "recalllv",             rva = 0x214AF0 },
        [26]  = { name = "recallattack",         rva = 0x211220 },
        [27]  = { name = "mastery",              rva = 0x20E720 },
        [28]  = { name = "neverdie",             rva = 0x20F9E0 },
        [29]  = { name = "no neverdie",          rva = 0x20FA30 },
        [30]  = { name = "matchless",            rva = 0x20EF40 },
        [31]  = { name = "no matchless",         rva = 0x20EF90 },
        [32]  = { name = "miracle",              rva = 0x20F8D0 },
        [33]  = { name = "fullmiracle",          rva = 0x20F920 },
        [34]  = { name = "sethp",                rva = 0x2193E0 },
        [35]  = { name = "hfs full",             rva = 0x2194A0 },
        [36]  = { name = "kick",                 rva = 0x20F4A0 },
        [37]  = { name = "die",                  rva = 0x20F880 },
        [38]  = { name = "resurrect",            rva = 0x211860 },
        [39]  = { name = "AniPow",               rva = 0x214B50 },
        [40]  = { name = "transparent",          rva = 0x20EDB0 },

        -- [ 41 - 60: WAR & GUILD ]
        [41]  = { name = "war",                  rva = 0x2139A0 },
        [42]  = { name = "stone",                rva = 0x20F160 },
        [43]  = { name = "stone bye",            rva = 0x20F1D0 },
        [44]  = { name = "servant",              rva = 0x20F220 },
        [45]  = { name = "takeholymental",      rva = 0x213670 },
        [46]  = { name = "regenstone",           rva = 0x211F10 },
        [47]  = { name = "destroystone",         rva = 0x212080 },
        [48]  = { name = "takestone",            rva = 0x2120E0 },
        [49]  = { name = "getstone",             rva = 0x212150 },
        [50]  = { name = "dropstone",            rva = 0x2121B0 },
        [51]  = { name = "BossMe",               rva = 0x214120 },
        [52]  = { name = "MasterMe",             rva = 0x213E60 },
        [53]  = { name = "Set Settle Owner Guild", rva = 0x214490 },
        [54]  = { name = "Clear Settle Owner Guild", rva = 0x214650 },
        [55]  = { name = "manageguild",          rva = 0x215910 },
        [56]  = { name = "masterelect",          rva = 0x215B80 },
        [57]  = { name = "createfield",          rva = 0x211E70 },
        [58]  = { name = "destroyfield",         rva = 0x211EC0 },
        [59]  = { name = "OneHourAfter",         rva = 0x214410 },
        [60]  = { name = "altlv",               rva = 0x213F10 },

        -- [ 61 - 80: SYSTEM & RATES ]
        [61]  = { name = "servertime",           rva = 0x213050 },
        [62]  = { name = "serverrate",           rva = 0x216120 },
        [63]  = { name = "premiumrate",          rva = 0x2162F0 },
        [64]  = { name = "setexprate",           rva = 0x215320 },
        [65]  = { name = "set_ore_amount",       rva = 0x215D80 },
        [66]  = { name = "query_remain_ore",     rva = 0x215E50 },
        [67]  = { name = "itemloot",             rva = 0x2170B0 },
        [68]  = { name = "minespeed",            rva = 0x217150 },
        [69]  = { name = "sfmastery",            rva = 0x2171F0 },
        [70]  = { name = "basemastery",          rva = 0x217290 },
        [71]  = { name = "animuexp",             rva = 0x217330 },
        [72]  = { name = "playerexp",            rva = 0x2173D0 },
        [73]  = { name = "darkholereward",       rva = 0x217470 },
        [74]  = { name = "pcitemloot",           rva = 0x217510 },
        [75]  = { name = "pcminespeed",          rva = 0x2175B0 },
        [76]  = { name = "pcsfmastery",          rva = 0x217650 },
        [77]  = { name = "pcbasemastery",        rva = 0x2176F0 },
        [78]  = { name = "pcanimuexp",           rva = 0x217790 },
        [79]  = { name = "pcplayerexp",          rva = 0x217830 },
        [80]  = { name = "mepcbang",             rva = 0x2178D0 },

        -- [ 81 - 100: ADDITIONAL CONTROLS ]
        [81]  = { name = "pcbangitemget",        rva = 0x2179A0 },
        [82]  = { name = "expirepcbang",         rva = 0x217BF0 },
        [83]  = { name = "voteenable",           rva = 0x217C60 },
        [84]  = { name = "elect_set_player",     rva = 0x217CC0 },
        [85]  = { name = "elect_set_env",        rva = 0x217D90 },
        [86]  = { name = "elect_info_player",    rva = 0x217E30 },
        [87]  = { name = "timeset",              rva = 0x218250 },
        [88]  = { name = "tlinfoset",            rva = 0x218470 },
        [89]  = { name = "tlinfo",               rva = 0x218630 },
        [90]  = { name = "tlsysset",             rva = 0x218990 },
        [91]  = { name = "actpset",              rva = 0x218BF0 },
        [92]  = { name = "Win_RaceWar",          rva = 0x218E00 },
        [93]  = { name = "eventst",             rva = 0x218E70 },
        [94]  = { name = "setevent",            rva = 0x219050 },
        [95]  = { name = "getboxcnt",           rva = 0x219200 },
        [96]  = { name = "exception",           rva = 0x215C60 },
        [97]  = { name = "premium",             rva = 0x2166A0 },
        [98]  = { name = "npcquest",            rva = 0x2155C0 },
        [99]  = { name = "delquest",            rva = 0x215690 },
        [100] = { name = "conevent",            rva = 0x217B10 },

        -- [ 101 - 120: MISC & HIDDEN ]
        [101] = { name = "god hand",             rva = 0x210380 },
        [102] = { name = "chicken hand",         rva = 0x2103D0 },
        [103] = { name = "effect time",          rva = 0x210420 },
        [104] = { name = "effect clear",         rva = 0x210490 },
        [105] = { name = "circle",               rva = 0x210660 },
        [106] = { name = "BossSmsCancel",        rva = 0x210960 },
        [107] = { name = "dfgrace",              rva = 0x211080 },
        [108] = { name = "recalltime",           rva = 0x20FE30 },
        [109] = { name = "upforce",              rva = 0x20FC70 },
        [110] = { name = "upskill",              rva = 0x20FBB0 },
        [111] = { name = "upfcitem",             rva = 0x20FB40 },
        [112] = { name = "copy",                 rva = 0x20F710 },
        [113] = { name = "total",                rva = 0x20F770 },
        [114] = { name = "pass quest",           rva = 0x20F530 },
        [115] = { name = "clear inven",          rva = 0x210330 },
        [116] = { name = "mastery",              rva = 0x20E720 },
        [117] = { name = "allmuzi",              rva = 0x20E870 },
        [118] = { name = "xyz",                  rva = 0x20E8F0 },
        [119] = { name = "altexp",               rva = 0x20E9C0 },
        [120] = { name = "jump",                 rva = 0x20EAF0 },
    },

    ActiveAliases = {}
}

-- [BOOTSTRAP]
function System_Mod_GMCommand.Init()
    if not Mod_GMCommand or not Mod_GMCommand.Cheats then return end

    for _, entry in ipairs(Mod_GMCommand.Cheats) do
        local mapping = System_Mod_GMCommand.NativeRegistry[entry.ID]
        if mapping then
            local nativeUseDeg = System_Mod_GMCommand.CalculateNativeMask(entry.grade or 2)
            Synaptix.AddNativeGMCommand(mapping.name, mapping.rva, nativeUseDeg, 7)
            if entry.alias then
                System_Mod_GMCommand.ActiveAliases[entry.alias] = { 
                    native = mapping.name, 
                    grade = entry.grade or 2 
                }
            end
        end
    end
end

-- [DISPATCHER]
function Server_OnCommand(player, msg)
    local prefix = Mod_GMCommand.SystemPrefix or "%"
    if string.sub(msg, 1, 1) ~= prefix then return false end

    local fullCmd = string.sub(msg, 2)
    local spaceIdx = string.find(fullCmd, " ")
    local cmdName = spaceIdx and string.sub(fullCmd, 1, spaceIdx - 1) or fullCmd
    local args = spaceIdx and string.sub(fullCmd, spaceIdx + 1) or ""

    local mapping = System_Mod_GMCommand.ActiveAliases[cmdName]
    if mapping then
        if player:GetGrade() < mapping.grade then
            player:SendSystemMessage("[Synaptix] Permission Denied.")
            return true
        end

        Synaptix.ExecuteNative(player, mapping.native .. (args ~= "" and (" " .. args) or ""), fullCmd)
        return true
    end

    return false
end

-- Initialization is deferred to the master Init.lua sequence
-- after all User Mods have finished loading overriding configs.
