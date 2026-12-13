#include <Windows.h>
#include <stdio.h>
#include "mods/MaxStackSize.h"
#include "core/Core.h"
#include "core/Globals.h"

extern lua_State *L_Main;

static uint8_t g_ServerMaxStack = 200; // Default: 200 (Matches RF Online 4.55 standard)

uint8_t SynaptixMaxStackSize::GetMaxStack() {
    return g_ServerMaxStack;
}

// Read configured MaxStack from Lua global state _G.MaxStackConfig.MaxStack
static uint8_t GetMaxStackFromLua(uint8_t defaultCap) {
    if (!L_Main) return defaultCap;

    uint8_t result = defaultCap;
    lua_getglobal(L_Main, "MaxStackConfig");
    if (!lua_istable(L_Main, -1)) {
        lua_pop(L_Main, 1);
        lua_getglobal(L_Main, "MaxStackSizeConfig");
    }
    if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "MaxStack");
        if (lua_isnumber(L_Main, -1)) {
            int val = (int)lua_tonumber(L_Main, -1);
            if (val > 255) val = 255;
            if (val < 1) val = 99;
            result = (uint8_t)val;
        }
        lua_pop(L_Main, 1);
    }
    lua_pop(L_Main, 1);

    return result;
}

static bool PatchMemory(uintptr_t addr, const void* data, size_t size) {
    if (!addr || !data || size == 0) return false;
    DWORD oldProtect;
    if (VirtualProtect((LPVOID)addr, size, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        memcpy((void*)addr, data, size);
        VirtualProtect((LPVOID)addr, size, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), (LPCVOID)addr, size);
        return true;
    }
    return false;
}

// Type 1: 5 bytes [3C <cap> 90 76 <rel>] replaces [83 F8 63 7E <rel>] (unsigned cmp al, cap; jbe rel)
static bool PatchType1(uintptr_t addr, uint8_t cap, uint8_t rel) {
    uint8_t buf[5] = { 0x3C, cap, 0x90, 0x76, rel };
    return PatchMemory(addr, buf, sizeof(buf));
}

// Type 2: 5 bytes [3C <cap> 90 72 <rel>] replaces [83 F8 63 7C <rel>] (unsigned cmp al, cap; jb rel)
static bool PatchType2(uintptr_t addr, uint8_t cap, uint8_t rel) {
    uint8_t buf[5] = { 0x3C, cap, 0x90, 0x72, rel };
    return PatchMemory(addr, buf, sizeof(buf));
}

// Type 2b: 5 bytes [3C <cap> 90 73 <rel>] replaces [83 F8 63 7D <rel>] (unsigned cmp al, cap; jae rel)
static bool PatchType2b(uintptr_t addr, uint8_t cap, uint8_t rel) {
    uint8_t buf[5] = { 0x3C, cap, 0x90, 0x73, rel };
    return PatchMemory(addr, buf, sizeof(buf));
}

// Type 3: 6 bytes [3C <cap> 90 90 76 <rel>] replaces [48 83 F8 63 76 <rel>] (unsigned cmp al, cap; jbe rel)
static bool PatchType3(uintptr_t addr, uint8_t cap, uint8_t rel) {
    uint8_t buf[6] = { 0x3C, cap, 0x90, 0x90, 0x76, rel };
    return PatchMemory(addr, buf, sizeof(buf));
}

// Type 4: 7 bytes [80 78 04 <cap> 90 76 <rel>] replaces [48 83 78 04 63 76 <rel>] (cmp byte ptr [rax+4], cap; jbe rel)
static bool PatchType4(uintptr_t addr, uint8_t cap, uint8_t rel) {
    uint8_t buf[7] = { 0x80, 0x78, 0x04, cap, 0x90, 0x76, rel };
    return PatchMemory(addr, buf, sizeof(buf));
}

// Type 5: 7 bytes [80 78 05 <cap> 90 <j_op> <rel>] replaces [48 83 78 05 63 <j_op> <rel>]
static bool PatchType5(uintptr_t addr, uint8_t cap, uint8_t j_op, uint8_t rel) {
    uint8_t buf[7] = { 0x80, 0x78, 0x05, cap, 0x90, j_op, rel };
    return PatchMemory(addr, buf, sizeof(buf));
}

// Type 6: 4 bytes immediate uint32_t
static bool PatchType6(uintptr_t addr, uint32_t cap32) {
    return PatchMemory(addr, &cap32, sizeof(cap32));
}

// Type 7: 1 byte immediate uint8_t
static bool PatchType7(uintptr_t addr, uint8_t cap) {
    return PatchMemory(addr, &cap, sizeof(cap));
}

void SynaptixMaxStackSize::Install() {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    if (!base) return;

    g_ServerMaxStack = GetMaxStackFromLua(200);
    uint8_t cap = g_ServerMaxStack;
    uint32_t cap32 = (uint32_t)cap;

    int patchCount = 0;

    // 1. Network Inbound Packet Clamps (CNetworkEX)
    if (PatchType1(base + 0x1677B1, cap, 0x38)) patchCount++; // BuyStoreRequest
    if (PatchType1(base + 0x167A35, cap, 0x50)) patchCount++; // SellStoreRequest
    if (PatchType1(base + 0x165CBE, cap, 0x32)) patchCount++; // ResCuttingRequest
    if (PatchType1(base + 0x165DB1, cap, 0x35)) patchCount++; // OreIntoBagRequest
    if (PatchType2b(base + 0x16A3A9, cap, 0x0D)) patchCount++; // TrunkIoMergeRequest
    if (PatchType2(base + 0x16A654, cap, 0x47)) patchCount++; // TrunkResDivisionRequest
    if (PatchType2(base + 0x16A7C4, cap, 0x47)) patchCount++; // TrunkPotionDivisionRequest
    if (PatchType2(base + 0x16AEB1, cap, 0x44)) patchCount++; // ResSeparationRequest
    if (PatchType2(base + 0x16AFB1, cap, 0x44)) patchCount++; // ResDivisionRequest
    if (PatchType1(base + 0x16B0B1, cap, 0x44)) patchCount++; // PotionSocketSeparationRequest
    if (PatchType1(base + 0x16B1B1, cap, 0x44)) patchCount++; // PotionSocketDivisionRequest
    if (PatchType1(base + 0x15AC52, cap, 0x35)) patchCount++; // MakeTowerRequest
    if (PatchType1(base + 0x262360, cap, 0x0A)) patchCount++; // CashItemRemoteStore
    if (PatchType1(base + 0x10FCE8, cap, 0x05)) patchCount++; // ConvertCodeIntoItem (cmp)
    if (PatchType7(base + 0x10FCF1, cap)) patchCount++;       // ConvertCodeIntoItem (mov)

    // 2. Player Logic Clamps (CPlayer)
    if (PatchType3(base + 0x07DB83, cap, 0x2D)) patchCount++; // pc_TakeGroundingItem (loot merge)
    if (PatchType1(base + 0x096FAA, cap, 0x05)) patchCount++; // pc_OreIntoBag
    if (PatchType3(base + 0x0B7178, cap, 0x0F)) patchCount++; // pc_TrunkIoMergeRequest (clamp 1)
    if (PatchType3(base + 0x0B71AD, cap, 0x0F)) patchCount++; // pc_TrunkIoMergeRequest (clamp 2)
    if (PatchType3(base + 0x0B71E2, cap, 0x0F)) patchCount++; // pc_TrunkIoMergeRequest (clamp 3)
    if (PatchType3(base + 0x0B78B0, cap, 0x05)) patchCount++; // pc_TrunkResDivision
    if (PatchType3(base + 0x0B7AF0, cap, 0x05)) patchCount++; // pc_TrunkPotionDivision
    if (PatchType3(base + 0x0B942B, cap, 0x05)) patchCount++; // pc_PotionDivision
    if (PatchType3(base + 0x0B96EB, cap, 0x05)) patchCount++; // pc_ResDivision
    if (PatchType3(base + 0x06FCC0, cap, 0x26)) patchCount++; // _TrapReturn
    if (PatchType5(base + 0x079F47, cap, 0x73, 0x20)) patchCount++; // pc_CombineItem
    if (PatchType5(base + 0x0961B8, cap, 0x72, 0x07)) patchCount++; // pc_MineComplete
    if (PatchType5(base + 0x24CAFF, cap, 0x72, 0x0A)) patchCount++; // AutominePersonal::do_automine

    // 3. Database Validation & Auto-Revise (CUserDB)
    // Prevents ZoneServer from downgrading loaded stacks > 99 back to 99 on login
    if (PatchType4(base + 0x0D0FAE, cap, 0x65)) patchCount++; // DataValidCheckRevise (Inven cmp)
    if (PatchType6(base + 0x0D1000, cap32)) patchCount++;     // DataValidCheckRevise (Inven reset)
    if (PatchType4(base + 0x0D1CC0, cap, 0x71)) patchCount++; // DataValidCheckRevise (Trunk cmp)
    if (PatchType6(base + 0x0D1D1E, cap32)) patchCount++;     // DataValidCheckRevise (Trunk reset)

    if (SynaptixCore::IsDebugMode()) {
        printf("%-20s %s (%d clamps updated across 30 handlers, cap = %u)\n", 
               "[Synaptix::Mods]", "MaxStackSize applied successfully.", patchCount, g_ServerMaxStack);
    }
}
