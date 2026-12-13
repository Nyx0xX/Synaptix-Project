-- ============================================================
-- RF GLOBALS - Game Constants and Enumerations
-- Synaptix System | Auto-Generated Clean Version
-- ============================================================

-- ============================================================
-- OBJECT & CHARACTER TYPES
-- ============================================================

OBJ_KIND = {
    char = 0,
    item = 1
}

ID_CHAR = {
    player          = 0,
    monster         = 1,
    npc             = 2,
    animus          = 3,
    tower           = 4,
    holy_stone      = 5,
    holy_keeper     = 6,
    trap            = 7,
    gr_stone_regen  = 8,
    circle_zone     = 9,
    -- 10 = unknown/reserved
    amine_personal  = 11,
    nuclear_bomb    = 12
}

ID_ITEM = {
    itembox         = 0,
    dungeon_gate    = 1,
    parking_unit    = 2,
    return_gate     = 3,
    gravity_stone   = 4
}

-- ============================================================
-- ITEM CATEGORIES (TBL_CODE)
-- ============================================================

TBL_CODE = {
    -- Equipment
    upper       = 0,
    lower       = 1,
    gauntlet    = 2,
    shoe        = 3,
    helmet      = 4,
    shield      = 5,
    weapon      = 6,
    cloak       = 7,
    ring        = 8,
    amulet      = 9,
    
    -- Combat
    bullet      = 10,
    
    -- Crafting & Tools
    maketool    = 11,
    bag         = 12,
    
    -- Consumables
    potion      = 13,
    
    -- Cosmetics
    face        = 14,
    fcitem      = 15,
    
    -- Resources
    battery     = 16,
    ore         = 17,
    res         = 18,
    
    -- Quest & Special
    key         = 19,
    booty       = 20,
    map         = 21,
    town        = 22,
    bdungeon    = 23,
    
    -- Units
    animus      = 24,
    tower       = 25,
    trap        = 26,
    siegekit    = 27,
    
    -- Misc
    ticket      = 28,
    event       = 29,
    recovery    = 30,
    box         = 31,
    firecracker = 32,
    umtool      = 33,
    radar       = 34,
    npclink     = 35,
    coupon      = 36
}

-- ============================================================
-- WEAPON TYPES
-- ============================================================

WPN_TYPE = {
    knife       = 0,
    sword       = 1,
    axe         = 2,
    mace        = 3,
    spear       = 4,
    bow         = 5,
    firearm     = 6,
    launcher    = 7,
    throw       = 8,
    staff       = 9,
    mine        = 10,
    grelauncher = 11
}

WPN_LU_SUB = {
    rocket  = 0,
    flame   = 1,
    faust   = 2
}

ATK_RANGE = {
    short   = 0,
    long    = 1
}

WPN_CLASS = {
    short = 0,  -- ATK_RANGE.short
    long  = 1   -- ATK_RANGE.long
}

-- ============================================================
-- MASTERY CODES
-- ============================================================

MAST_CODE = {
    weapon  = 0,
    defence = 1,
    shield  = 2,
    skill   = 3,
    force   = 4,
    make    = 5,
    special = 6
}

MAKE_ITEM = {
    shield  = 0,
    armor   = 1,
    bullet  = 2
}

-- ============================================================
-- TOLERANCE (ELEMENT) CODES
-- ============================================================

TOL_CODE = {
    fire    = 0,
    water   = 1,
    soil    = 2,
    wind    = 3,
    nothing = 255
}

-- ============================================================
-- STORAGE & INVENTORY
-- ============================================================

STORAGE_POS = {
    inven       = 0,
    equip       = 1,
    embellish   = 2,
    force       = 3,
    animus      = 4,
    trunk       = 5,
    amine       = 6,
    ext_trunk   = 7
}

-- ============================================================
-- EFFECT CODES
-- ============================================================

EFF_CODE = {
    skill   = 0,
    force   = 1,
    class   = 2,
    bullet  = 3
}

-- ============================================================
-- UNIT PARTS (MAU)
-- ============================================================

UNIT_PART = {
    head        = 0,
    upper       = 1,
    lower       = 2,
    arms        = 3,
    shoulder    = 4,
    back        = 5
}

-- ============================================================
-- GAME CONSTANTS
-- ============================================================

MAX_PLAYERS = 2532
PARTY_SIZE  = 8

-- ============================================================

if Synaptix.DebugMode then print("[System] RF_Globals Loaded.") end
