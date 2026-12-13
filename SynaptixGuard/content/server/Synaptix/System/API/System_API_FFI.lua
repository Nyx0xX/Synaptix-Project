-- =========================================================
-- SYNAPTIX FFI STRUCTS DEFINITION
-- =========================================================
-- Purpose: Direct Memory Access for High-Performance Loops
-- Warning: Do NOT modify offsets unless you verified them in IDA.
-- =========================================================

local ffi = require("ffi")

ffi.cdef[[
    // ---------------------------------------------------------
    // BASIC TYPES
    // ---------------------------------------------------------
    typedef unsigned char   BYTE;
    typedef unsigned short  WORD;
    typedef unsigned int    DWORD;
    typedef int             BOOL;
    typedef float           FLOAT;
    typedef void*           PVOID;

    // ---------------------------------------------------------
    // DATA CONTAINERS
    // ---------------------------------------------------------
    
    // [_obj_id] - Identity Struct (Size: 12 bytes usually)
    // Located inside CCharacter
    typedef struct {
        DWORD dwSerial;
        DWORD dwIndex;
        DWORD dwKind; // 0=Player, 1=Monster, etc
    } _obj_id;

    // [CCharacter] - Base Entity
    // We only map fields we are 100% sure of. Padding handles the rest.
    typedef struct {
        PVOID vtable;               // 0x0000
        
        // ... Padding to Reach known offsets ...
        // Note: Real layout requires full RE. This is a template.
        BYTE _pad_base[0x100];      // Placeholder
        
        // Example: m_fCurPos (x,y,z) usually around 0x100-0x200
        // FLOAT x, y, z; 
        
    } CCharacter;

    // [CPlayerDB] - Database Record (HP, FP, SP, Exp, Money, etc)
    // Structure Verified via Assembly: Offset 0x17 (HP), 0x1B (FP)
    // Alignment: 1 Byte Packed (Based on Odd Offsets)
    typedef struct __attribute__((packed)) {
        BYTE _pad_start[0x16];      // 0x00 - 0x15
        BYTE m_byRace;              // 0x16 (GetRaceCode)
        DWORD m_nHP;                // 0x17 (GetHP)
        DWORD m_nFP;                // 0x1B (GetFP)
        DWORD m_nSP;                // 0x1F (GetSP)
        DWORD m_nDP;                // 0x23 (GetDP - Confirmed)
        double m_fExp;              // 0x27 (GetExp)
        double m_dLossExp;          // 0x2F (GetLossExp - Confirmed)
        
        // GAP [0x37 -> 0x3D] (6 Bytes)
        // Calculated: 0x3D (PvP) - (0x2F + 8) = 6 bytes
        BYTE _pad_gap1[6];
        
        double m_dContributionPoint; // 0x3D (GetPvPPoint/Contribution)
        double m_dPvPCash;          // 0x45 (GetPvPCashBag - Confirmed)
        BYTE m_byLevel;             // 0x4D (GetLevel)
        DWORD m_dwDalant;           // 0x4E (GetDalant)
        DWORD m_dwGold;             // 0x52 (GetGold)
        BYTE m_byMapCode;           // 0x56 (SetMapCode - Confirmed)
        float m_fPos[3];            // 0x57 (SetCurPos - Confirmed)
        BYTE _pad_pos[0x69 - 0x63]; // 0x63 - 0x68
        BYTE m_byBagNum;            // 0x69 (GetBagNum)
        BYTE m_byMaxLevel;          // 0x6A (GetMaxLevel)
        
        // Deep Padding [0x6B -> 0x9767]
        BYTE _pad_deep1[0x9768 - 0x6B]; 
        
        BYTE m_bBoxOfAMP;           // 0x9768 (BeHaveBoxOfAMP) - 1 Byte enforced
        BYTE _pad_deep2[0xA1C8 - 0x9769]; // Assuming 1 byte size
        
        BYTE m_byClassInGuild;      // 0xA1C8 (GetClassInGuild)
        BYTE _pad_deep3[0xA1F8 - 0xA1C9];
        
        BYTE m_byTrunkSlot;         // 0xA1F8 (GetTrunkSlotNum)
        BYTE _pad_deep4[0xA20B - 0xA1F9];
        
        BYTE m_byExtTrunkSlot;      // 0xA20B (GetExtTrunkSlotNum)
        BYTE _pad_deep5[0xA232 - 0xA20C];
        
        WORD m_wItemSerial;         // 0xA232 (GetCurItemSerial)
        BYTE _pad_deep6[0xA240 - 0xA234];
        
        char m_szName[17];          // 0xA240 (GetCharNameA)
        
        BYTE _pad_end[4];
    } CPlayerDB;

    // [CPlayer] - Player Entity (Inherits CCharacter?)
    // Total Size: 0xC6E0 (Based on IDA)
    // [CPlayer] - Player Entity
    // Structure Verified via Assembly:
    // - Base + 0x00: vtable
    // - Base + 0x7A0: Data Block (CPlayerDB) -- Embedded, not pointer!
    typedef struct {
        PVOID vtable;                   // 0x0000
        
        // Padding to reach Embedded Struct at 0x7A0
        // Size = 0x7A0 - 0x08 (Assuming vtable is 8 bytes on x64)
        BYTE _pad_to_db[0x7A0 - 0x08]; 
        
        // Embedded Database Record
        CPlayerDB m_kDB;                // Starts at 0x07A0
        
        // Remaining Padding to full size (Optional, just enough to cover DB)
        // sizeof(CPlayerDB) is roughly 0xA240+ bytes.
        // Total size 0xC6E0.
    } CPlayer;



    // [CItemBox] - Ground Item
    // Base: 0xEA4130 (Array of 5064)
    // Size: 0x180
    typedef struct {
        // Inherits CGameObject (0x0...0xC0)
        PVOID vtable;           // 0x00 (8 bytes)
        PVOID m_pRecordSet;     // 0x08 (8 bytes)
        DWORD m_dwObjSerial;    // 0x10 (Offset 16)
        BYTE m_bLive;           // 0x14 (Offset 20)
        
        // Offset 0x15 to 0x30
        BYTE _pad_base[0x30 - 0x15];
        
        float m_fCurPos[3];     // 0x30 (x, y, z)
        BYTE _pad_mid[0xC0 - 0x3C];
        
        // CItemBox Specific
        DWORD m_dwOwnerSerial;  // 0xC0
        WORD m_wOwnerIndex;     // 0xC4
        
        BYTE _pad_end[0x180 - 0xC6];
    } CItemBox;

    // ---------------------------------------------------------
    // NATIVE FUNCTIONS (FastCall)
    // ---------------------------------------------------------
    // We can call these directly from Lua!
    typedef void (__fastcall *tTakeItem)(CPlayer* pPlayer, CItemBox* pBox, WORD wSerial);
    typedef int  (__fastcall *tGetHP)(CPlayer* pPlayer); 
    typedef int  (__fastcall *tGetFP)(CPlayer* pPlayer);
    typedef int  (__fastcall *tGetFP)(CPlayer* pPlayer);
    typedef int  (__fastcall *tGetSP)(CPlayer* pPlayer);
    
    // Server Rate Manager (CMainThread) -> Handled via C++ Native Binding now.


    // KERNEL32
    void* GetModuleHandleA(const char* lpModuleName);
]]

-- =========================================================
-- CONSTANTS & ADDRESSES
-- =========================================================
local base = ffi.cast("uintptr_t", ffi.C.GetModuleHandleA(nil))

-- Global FFI Registry (Exposed to SynaptixWrapper)
if not Synaptix then Synaptix = {} end
if not Synaptix.FFI then Synaptix.FFI = {} end

-- Pointers to Native Functions (Using RVAs from SynaptixAddresses.h)
-- Note: Cast pointer to 'void*' then number to add offset, then cast back.
Synaptix.FFI.fn_TakeItem = ffi.cast("tTakeItem", base + 0x7D7E0)

-- Core Stats (CPlayer Methods)
Synaptix.FFI.fn_GetHP     = ffi.cast("tGetHP",    base + 0x48EA0)
Synaptix.FFI.fn_GetFP     = ffi.cast("tGetFP",    base + 0x4FAA0)
Synaptix.FFI.fn_GetSP     = ffi.cast("tGetSP",    base + 0x4FAE0)
Synaptix.FFI.fn_GetDP     = ffi.cast("tGetSP",    base + 0x4FB20) -- Wait, GetDP RVA is 0x4FB20, cast to tGetSP signature (int(CPlayer*))
Synaptix.FFI.fn_GetLevel  = ffi.cast("tGetHP",    base + 0x48F00) -- Signature matches tGetHP (int(CPlayer*))
Synaptix.FFI.fn_IsPremium = ffi.cast("tGetHP",    base + 0x41010) -- Returns bool/int, same sig

-- Money (Warning: RVA 0xF710 is CPlayerDB method, not CPlayer!)
-- DO NOT USE THIS NATIVE CALL directly on Player Pointer.
-- Synaptix.FFI.fn_GetDalant = ffi.cast("unsigned long long (__fastcall*)(void*)", base + 0xF710) 

-- Global Arrays
Synaptix.FFI.ptr_ItemBox = ffi.cast("CItemBox**", base + 0xEA4130)

if Synaptix.DebugMode then print("[FFI] Structs & Native Functions Linked.") end

if Synaptix.DebugMode then print("[System] FFI Structs Definitions Loaded (Hybrid Mode Active).") end
