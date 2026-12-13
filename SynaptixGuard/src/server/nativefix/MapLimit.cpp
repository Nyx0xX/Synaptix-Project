#include "nativefix/MapLimit.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "MinHook.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

// RF Online wire protocol uses uint8_t for map indices with 0xFF as invalid
// sentinel, so 255 maps (indices 0..254) is the clean protocol ceiling.
constexpr uint32_t MAX_SUPPORTED_MAPS = 255u;
constexpr uint32_t NATIVE_GUI_MAP_CAP = 60u;
constexpr uint32_t NATIVE_AREA_TABLE_CAP = 100u;
constexpr uint32_t NATIVE_STAT_MAP_CAP = 100u;
constexpr uint32_t NATIVE_REGION_DATA_CAP = 100u;

// Verified ZoneServer_Regular_1_0_x64 (Default).exe RVAs & Struct Offsets
constexpr uintptr_t RVA_g_MapOper = 0xE09EB0;
constexpr uintptr_t RVA_g_MapOper_m_nMapNum = 0xE09ED8; // g_MapOper + 0x28

constexpr uintptr_t OFF_MapOper_m_nMapNum = 0x28;
constexpr uintptr_t OFF_MapOper_m_nStdMapNum = 0x2C;
constexpr uintptr_t OFF_MapOper_m_Map = 0x58;
constexpr uintptr_t OFF_MapOper_m_nRegionNum = 0x60;
constexpr uintptr_t OFF_MapOper_m_RegionData = 0x68;
constexpr size_t STRIDE_RegionData = 0x30;

constexpr size_t STRIDE_CMapData = 0x5E0;
constexpr uintptr_t OFF_CMapData_m_Dummy = 0x260;
constexpr uintptr_t OFF_CMapData_m_pMapSet = 0x2E8;
constexpr uintptr_t OFF_MapFld_m_strCode = 0x04;

constexpr uintptr_t OFF_CGameObject_m_fCurPos = 0x28;
constexpr uintptr_t OFF_CGameObject_m_pCurMap = 0x58;
constexpr uintptr_t OFF_CMapDisplay_m_pActMap = 0x1360;
constexpr uintptr_t OFF_CDummyPosTable_m_nNum = 0x10;
constexpr uintptr_t OFF_DummyPosition_m_wLineIdx = 0x40;

// Function RVAs (verified from ZoneServer_Regular_1_0_x64 (Default).exe.c/.asm)
constexpr uintptr_t RVA_LoadRegionData = 0x12CA70;
constexpr uintptr_t RVA_GetRegionName = 0x12D120;
constexpr uintptr_t RVA_GetRegionIndex = 0x12D240;
constexpr uintptr_t RVA_CMapOperation_LoadRegion = 0x137470;
constexpr uintptr_t RVA_CMapOperation_GetMapByPtr = 0x1381E0;
constexpr uintptr_t RVA_CMapOperation_IsInRegion = 0x138480;
constexpr uintptr_t RVA_CMapDisplay_DrawDummy = 0x13F460;
constexpr uintptr_t RVA_CMapDisplay_DrawCollisionLine = 0x13F6F0;

constexpr uintptr_t RVA_CMapData_ConvertLocalToWorldDummy = 0x128E70;
constexpr uintptr_t RVA_CDummyPosTable_Ctor = 0x12BFC0;
constexpr uintptr_t RVA_CDummyPosTable_Dtor = 0x12C000;
constexpr uintptr_t RVA_CDummyPosTable_LoadDummyPosition = 0x12C070;
constexpr uintptr_t RVA_CDummyPosTable_GetRecordByIdx = 0x12C630;
constexpr uintptr_t RVA_CExtDummy_IsInBBox = 0x423ED0;

// Byte-patch RVAs (all verified against PE .text bytes)
// 1. CMapTab::UpdateTab (0xA850) & CMapTab::OnButtonMapchange (0xADA0):
//    CMapTab::m_hMap[60] sits immediately before CTreeCtrl m_trMap.
constexpr uintptr_t RVA_CMapTab_UpdateTab_LoadMapNum = 0xA8D1;
constexpr uintptr_t RVA_CMapTab_OnButtonMapchange_LoadMapNum = 0xAE4F;
// 2. CMapDisplay::InitDummy (0x13D0D0) & CMapDisplay::InitCollLine (0x13DD50):
//    CMapDisplay::{m_nDummyDrawNum, m_DummyDraw, m_CollLineDraw}[60].
constexpr uintptr_t RVA_CMapDisplay_InitDummy_LoadMapNum = 0x13D10A;
constexpr uintptr_t RVA_CMapDisplay_InitCollLine_LoadMapNum = 0x13DD78;
// 3. CMainThread::CheckConnNumLog (0x18B56A):
//    CGameStatistics::_DAY::MaxHourPerMap_Hour[100].
constexpr uintptr_t RVA_CheckConnNumLog_StatMapLoop = 0x18B56A;
// 4. CMapOperation::LoadMaps (0x136F80):
//    mov qword ptr [rsp + rcx*8 + 0x30], rax  (szMapName[i] = pSet->m_strCode)
//    Stack buffer szMapName[100] overflows local `i` and `pSet` at i >= 100.
constexpr uintptr_t RVA_CMapOperation_LoadMaps_SzMapNameStore = 0x137053;

static uintptr_t g_BaseAddr = 0;

// ---------------------------------------------------------------------------
// Function pointer typedefs & originals
// ---------------------------------------------------------------------------
using tLoadRegionData = char(__fastcall *)(int nMapNum, char **ppszMapNameList,
                                           char *pszErrMsg);
using tGetRegionName = char *(__fastcall *)(int nMapIndex, unsigned int x,
                                            unsigned int y, unsigned int dwMaxX,
                                            unsigned int dwMaxY);
using tGetRegionIndex = __int64(__fastcall *)(int nMapIndex, unsigned int x,
                                              unsigned int y,
                                              unsigned int dwMaxX,
                                              unsigned int dwMaxY);
using tDrawDisplayFn = void(__fastcall *)(void *pThis);
using tGetMapByPtr = int(__fastcall *)(void *pMapOper, void *pMap);

using tLoadRegion = char(__fastcall *)(void *pMapOper);
using tIsInRegion = char(__fastcall *)(void *pMapOper, char *pszRegionCode,
                                       void *pObj);

using tDummyTableCtor = void(__fastcall *)(void *pTable);
using tDummyTableDtor = void(__fastcall *)(void *pTable);
using tDummyTableLoad = char(__fastcall *)(void *pTable, char *szTextFileName,
                                           char *szPrefix);
using tDummyTableGetRec = void *(__fastcall *)(void *pTable, int idx);
using tConvertLocalToWorld = char(__fastcall *)(void *pMap, void *pPosTable,
                                                bool bCheckCenter);
using tIsInBBox = int(__fastcall *)(void *pExtDummy, unsigned int lineIdx,
                                    float *pPos);

static tLoadRegionData oLoadRegionData = nullptr;
static tGetRegionName oGetRegionName = nullptr;
static tGetRegionIndex oGetRegionIndex = nullptr;
static tDrawDisplayFn oDrawDummy = nullptr;
static tDrawDisplayFn oDrawCollisionLine = nullptr;
static tGetMapByPtr fnGetMapByPtr = nullptr;

static tLoadRegion oLoadRegion = nullptr;
static tIsInRegion oIsInRegion = nullptr;

// Unbounded backing store for CMapOperation::m_RegionData (native cap = 100)
struct RegionDataEntry {
    char szRegionData[32];
    void *pMap;
    uint16_t wDummyLineIndex;
};
static std::vector<RegionDataEntry> g_Regions;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static uint32_t CountMapsFromScript() {
    FILE *fp = std::fopen(".\\Map\\Map_Data.spt", "rt");
    if (!fp)
        return 0;

    uint32_t count = 0;
    char tok[132] = {};
    while (std::fscanf(fp, "%131s", tok) == 1) {
        if (std::strcmp(tok, "*") == 0) {
            ++count;
            if (count >= MAX_SUPPORTED_MAPS)
                break;
        }
    }
    std::fclose(fp);
    return count;
}

static bool PatchBytesChecked(uintptr_t addr, const uint8_t *expected,
                              const uint8_t *replacement, size_t len) {
    uint8_t *dst = reinterpret_cast<uint8_t *>(addr);
    if (std::memcmp(dst, expected, len) != 0)
        return false;

    DWORD oldProt = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldProt))
        return false;

    std::memcpy(dst, replacement, len);
    VirtualProtect(dst, len, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    return true;
}

static bool PatchLoadMapNumToImm32(uintptr_t baseAddr, uintptr_t rva,
                                   const uint8_t expected[6], uint32_t capVal) {
    const uint8_t replacement[6] = {
        0xB8, // mov eax, imm32
        static_cast<uint8_t>(capVal & 0xFFu),
        static_cast<uint8_t>((capVal >> 8) & 0xFFu),
        static_cast<uint8_t>((capVal >> 16) & 0xFFu),
        static_cast<uint8_t>((capVal >> 24) & 0xFFu),
        0x90, // nop
    };
    return PatchBytesChecked(baseAddr + rva, expected, replacement, 6);
}

static int GetActiveDisplayMapIndex(void *pMapDisplay) {
    if (!pMapDisplay || !fnGetMapByPtr || !g_BaseAddr)
        return -1;
    void *pActMap =
        *reinterpret_cast<void **>(reinterpret_cast<uintptr_t>(pMapDisplay) +
                                   OFF_CMapDisplay_m_pActMap);
    if (!pActMap)
        return -1;
    void *pMapOper = reinterpret_cast<void *>(g_BaseAddr + RVA_g_MapOper);
    return fnGetMapByPtr(pMapOper, pActMap);
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------

// 1. LoadRegionData / GetRegionName / GetRegionIndex:
//    Because we NOP the unsafe stack store `szMapName[i] = pSet->m_strCode` in
//    CMapOperation::LoadMaps (RVA 0x137053), we reconstruct the map-name list
//    directly from g_MapOper.m_Map[0..nMapNum-1] and clamp the count passed to
//    native LoadRegionData to NATIVE_AREA_TABLE_CAP (100) so global
//    AreaList* g_AreaIndexTable[100] (RVA 0xE09B20) is never overflowed.
static char __fastcall hkLoadRegionData(int nMapNum, char **ppszMapNameList,
                                        char *pszErrMsg) {
    (void)ppszMapNameList;
    if (!oLoadRegionData || !g_BaseAddr)
        return 0;

    uintptr_t pMapOper = g_BaseAddr + RVA_g_MapOper;
    uintptr_t pMapArray =
        *reinterpret_cast<uintptr_t *>(pMapOper + OFF_MapOper_m_Map);
    int safeCount = (std::min)(nMapNum, static_cast<int>(NATIVE_AREA_TABLE_CAP));
    if (safeCount < 0)
        safeCount = 0;

    char *mapNames[NATIVE_AREA_TABLE_CAP] = {};
    if (pMapArray) {
        for (int i = 0; i < safeCount; ++i) {
            uintptr_t pMap = pMapArray + static_cast<size_t>(i) * STRIDE_CMapData;
            uintptr_t pMapSet =
                *reinterpret_cast<uintptr_t *>(pMap + OFF_CMapData_m_pMapSet);
            mapNames[i] = pMapSet
                              ? reinterpret_cast<char *>(pMapSet +
                                                         OFF_MapFld_m_strCode)
                              : const_cast<char *>("");
        }
    }

    return oLoadRegionData(safeCount, mapNames, pszErrMsg);
}

static char *__fastcall hkGetRegionName(int nMapIndex, unsigned int x,
                                        unsigned int y, unsigned int dwMaxX,
                                        unsigned int dwMaxY) {
    if (nMapIndex < 0 ||
        nMapIndex >= static_cast<int>(NATIVE_AREA_TABLE_CAP) || !oGetRegionName)
        return nullptr;
    return oGetRegionName(nMapIndex, x, y, dwMaxX, dwMaxY);
}

static __int64 __fastcall hkGetRegionIndex(int nMapIndex, unsigned int x,
                                           unsigned int y, unsigned int dwMaxX,
                                           unsigned int dwMaxY) {
    if (nMapIndex < 0 ||
        nMapIndex >= static_cast<int>(NATIVE_AREA_TABLE_CAP) ||
        !oGetRegionIndex)
        return 0xFFFFFFFFLL;
    return oGetRegionIndex(nMapIndex, x, y, dwMaxX, dwMaxY);
}

// 2. CMapDisplay::DrawDummy & CMapDisplay::DrawCollisionLine:
//    Guard against indexing m_nDummyDrawNum[60], m_DummyDraw[60], and
//    m_CollLineDraw[60] when viewing a map with index >= 60.
static void __fastcall hkDrawDummy(void *pThis) {
    int mapIdx = GetActiveDisplayMapIndex(pThis);
    if (mapIdx < 0 || mapIdx >= static_cast<int>(NATIVE_GUI_MAP_CAP))
        return;
    if (oDrawDummy)
        oDrawDummy(pThis);
}

static void __fastcall hkDrawCollisionLine(void *pThis) {
    int mapIdx = GetActiveDisplayMapIndex(pThis);
    if (mapIdx < 0 || mapIdx >= static_cast<int>(NATIVE_GUI_MAP_CAP))
        return;
    if (oDrawCollisionLine)
        oDrawCollisionLine(pThis);
}

// 3. CMapOperation::LoadRegion & CMapOperation::IsInRegion:
//    Replaces fixed CMapOperation::m_RegionData[100] with unbounded g_Regions
//    so >100 *rg_ region dummies across up to 255 maps never overflow into
//    m_bReSpawnMonster / timers / m_SettlementMapData.
static char __fastcall hkLoadRegion(void *pMapOper) {
    if (!pMapOper || !g_BaseAddr)
        return 0;

    auto fnCtor = reinterpret_cast<tDummyTableCtor>(
        g_BaseAddr + RVA_CDummyPosTable_Ctor);
    auto fnDtor = reinterpret_cast<tDummyTableDtor>(
        g_BaseAddr + RVA_CDummyPosTable_Dtor);
    auto fnLoad = reinterpret_cast<tDummyTableLoad>(
        g_BaseAddr + RVA_CDummyPosTable_LoadDummyPosition);
    auto fnGetRec = reinterpret_cast<tDummyTableGetRec>(
        g_BaseAddr + RVA_CDummyPosTable_GetRecordByIdx);
    auto fnConvert = reinterpret_cast<tConvertLocalToWorld>(
        g_BaseAddr + RVA_CMapData_ConvertLocalToWorldDummy);

    uintptr_t operAddr = reinterpret_cast<uintptr_t>(pMapOper);
    int nStdMapNum =
        *reinterpret_cast<int *>(operAddr + OFF_MapOper_m_nStdMapNum);
    uintptr_t pMapArray =
        *reinterpret_cast<uintptr_t *>(operAddr + OFF_MapOper_m_Map);
    int *pNativeRegionNum =
        reinterpret_cast<int *>(operAddr + OFF_MapOper_m_nRegionNum);

    *pNativeRegionNum = 0;
    g_Regions.clear();

    if (!pMapArray || nStdMapNum <= 0)
        return 1;

    for (int m = 0; m < nStdMapNum; ++m) {
        uintptr_t pMap = pMapArray + static_cast<size_t>(m) * STRIDE_CMapData;
        uintptr_t pMapSet =
            *reinterpret_cast<uintptr_t *>(pMap + OFF_CMapData_m_pMapSet);
        if (!pMapSet)
            return 0;
        const char *strCode =
            reinterpret_cast<const char *>(pMapSet + OFF_MapFld_m_strCode);

        char strFile[260] = {};
        sprintf_s(strFile, ".\\map\\%s\\%s.spt", strCode, strCode);

        alignas(8) uint8_t dumTable[64] = {};
        fnCtor(dumTable);

        if (!fnLoad(dumTable, strFile, const_cast<char *>("*rg_"))) {
            char errMsg[256] = {};
            sprintf_s(errMsg, "CMapOperation::LoadRegion(%s) == false", strCode);
            SynaptixLog(errMsg);
            fnDtor(dumTable);
            return 0;
        }

        if (!fnConvert(reinterpret_cast<void *>(pMap), dumTable, false)) {
            fnDtor(dumTable);
            return 0;
        }

        int nRecNum =
            *reinterpret_cast<int *>(dumTable + OFF_CDummyPosTable_m_nNum);
        for (int r = 0; r < nRecNum; ++r) {
            void *pPos = fnGetRec(dumTable, r);
            if (!pPos)
                continue;

            RegionDataEntry entry = {};
            strncpy_s(entry.szRegionData, sizeof(entry.szRegionData),
                      reinterpret_cast<const char *>(pPos), _TRUNCATE);
            entry.pMap = reinterpret_cast<void *>(pMap);
            entry.wDummyLineIndex = *reinterpret_cast<uint16_t *>(
                reinterpret_cast<uintptr_t>(pPos) +
                OFF_DummyPosition_m_wLineIdx);
            g_Regions.push_back(entry);

            // Mirror first 100 entries into native array for compatibility
            if (*pNativeRegionNum < static_cast<int>(NATIVE_REGION_DATA_CAP)) {
                uintptr_t slot =
                    operAddr + OFF_MapOper_m_RegionData +
                    static_cast<size_t>(*pNativeRegionNum) * STRIDE_RegionData;
                std::memcpy(reinterpret_cast<void *>(slot), entry.szRegionData,
                            sizeof(entry.szRegionData));
                *reinterpret_cast<void **>(slot + 0x20) = entry.pMap;
                *reinterpret_cast<uint16_t *>(slot + 0x28) =
                    entry.wDummyLineIndex;
                (*pNativeRegionNum)++;
            }
        }

        fnDtor(dumTable);
    }

    return 1;
}

static char __fastcall hkIsInRegion(void *pMapOper, char *pszRegionCode,
                                    void *pObj) {
    (void)pMapOper;
    if (!pszRegionCode || !pObj || !g_BaseAddr)
        return 0;

    auto fnIsInBBox =
        reinterpret_cast<tIsInBBox>(g_BaseAddr + RVA_CExtDummy_IsInBBox);
    uintptr_t objAddr = reinterpret_cast<uintptr_t>(pObj);
    void *pCurMap =
        *reinterpret_cast<void **>(objAddr + OFF_CGameObject_m_pCurMap);
    float *pCurPos =
        reinterpret_cast<float *>(objAddr + OFF_CGameObject_m_fCurPos);

    for (const auto &entry : g_Regions) {
        if (entry.pMap == pCurMap &&
            std::strcmp(entry.szRegionData, pszRegionCode) == 0) {
            void *pExtDummy = reinterpret_cast<void *>(
                reinterpret_cast<uintptr_t>(entry.pMap) + OFF_CMapData_m_Dummy);
            if (fnIsInBBox(pExtDummy, entry.wDummyLineIndex, pCurPos))
                return 1;
        }
    }
    return 0;
}

} // namespace

void Twk_MapLimit::Install(uintptr_t baseAddr) {
    g_BaseAddr = baseAddr;
    fnGetMapByPtr = reinterpret_cast<tGetMapByPtr>(
        baseAddr + RVA_CMapOperation_GetMapByPtr);

    const uint32_t mapCount = CountMapsFromScript();
    int patchedSites = 0;

    // -----------------------------------------------------------------------
    // 1. Byte patches clamping fixed-size [60] and [100] loops
    //    Only applied when Map_Data.spt was parsed (mapCount > 0) so we never
    //    overwrite a loop bound with a value larger than the actual m_nMapNum.
    // -----------------------------------------------------------------------
    if (mapCount > 0) {
        const uint32_t guiCap = (std::min)(mapCount, NATIVE_GUI_MAP_CAP);
        const uint32_t statCap = (std::min)(mapCount, NATIVE_STAT_MAP_CAP);

        // CMapTab::UpdateTab (RVA 0xA8D1) & OnButtonMapchange (RVA 0xAE4F)
        const uint8_t expTabUpdate[6] = {0x8B, 0x05, 0x01, 0xF6, 0xDF, 0x00};
        const uint8_t expTabChange[6] = {0x8B, 0x05, 0x83, 0xF0, 0xDF, 0x00};
        if (PatchLoadMapNumToImm32(baseAddr, RVA_CMapTab_UpdateTab_LoadMapNum,
                                   expTabUpdate, guiCap))
            ++patchedSites;
        if (PatchLoadMapNumToImm32(baseAddr,
                                   RVA_CMapTab_OnButtonMapchange_LoadMapNum,
                                   expTabChange, guiCap))
            ++patchedSites;

        // CMapDisplay::InitDummy (0x13D10A) & InitCollLine (0x13DD78)
        const uint8_t expInitDummy[6] = {0x8B, 0x05, 0xC8, 0xCD, 0xCC, 0x00};
        const uint8_t expInitColl[6] = {0x8B, 0x05, 0x5A, 0xC1, 0xCC, 0x00};
        if (PatchLoadMapNumToImm32(
                baseAddr, RVA_CMapDisplay_InitDummy_LoadMapNum, expInitDummy,
                guiCap))
            ++patchedSites;
        if (PatchLoadMapNumToImm32(
                baseAddr, RVA_CMapDisplay_InitCollLine_LoadMapNum, expInitColl,
                guiCap))
            ++patchedSites;

        // CMainThread::CheckConnNumLog MaxHourPerMap_Hour[100] (0x18B56A)
        const uint8_t expStatLoop[6] = {0x8B, 0x05, 0x68, 0xE9, 0xC7, 0x00};
        if (PatchLoadMapNumToImm32(baseAddr, RVA_CheckConnNumLog_StatMapLoop,
                                   expStatLoop, statCap))
            ++patchedSites;
    }

    // -----------------------------------------------------------------------
    // 2. NOP CMapOperation::LoadMaps stack overflow (szMapName[100] store)
    //    RVA 0x137053: 48 89 44 CC 30 -> 90 90 90 90 90
    // -----------------------------------------------------------------------
    const uint8_t expSzMapNameStore[5] = {0x48, 0x89, 0x44, 0xCC, 0x30};
    const uint8_t nop5[5] = {0x90, 0x90, 0x90, 0x90, 0x90};
    const bool loadMapsPatched = PatchBytesChecked(
        baseAddr + RVA_CMapOperation_LoadMaps_SzMapNameStore, expSzMapNameStore,
        nop5, sizeof(nop5));
    if (loadMapsPatched)
        ++patchedSites;

    // -----------------------------------------------------------------------
    // 3. MinHooks for 255-map safe region/area lookup and CMapDisplay guards
    // -----------------------------------------------------------------------
    auto installHook = [&](uintptr_t rva, LPVOID detour, LPVOID *orig) {
        LPVOID target = reinterpret_cast<LPVOID>(baseAddr + rva);
        if (MH_CreateHook(target, detour, orig) == MH_OK) {
            MH_EnableHook(target);
        }
    };

    installHook(RVA_LoadRegionData, reinterpret_cast<LPVOID>(&hkLoadRegionData),
                reinterpret_cast<LPVOID *>(&oLoadRegionData));
    installHook(RVA_GetRegionName, reinterpret_cast<LPVOID>(&hkGetRegionName),
                reinterpret_cast<LPVOID *>(&oGetRegionName));
    installHook(RVA_GetRegionIndex, reinterpret_cast<LPVOID>(&hkGetRegionIndex),
                reinterpret_cast<LPVOID *>(&oGetRegionIndex));
    installHook(RVA_CMapDisplay_DrawDummy,
                reinterpret_cast<LPVOID>(&hkDrawDummy),
                reinterpret_cast<LPVOID *>(&oDrawDummy));
    installHook(RVA_CMapDisplay_DrawCollisionLine,
                reinterpret_cast<LPVOID>(&hkDrawCollisionLine),
                reinterpret_cast<LPVOID *>(&oDrawCollisionLine));
    installHook(RVA_CMapOperation_LoadRegion,
                reinterpret_cast<LPVOID>(&hkLoadRegion),
                reinterpret_cast<LPVOID *>(&oLoadRegion));
    installHook(RVA_CMapOperation_IsInRegion,
                reinterpret_cast<LPVOID>(&hkIsInRegion),
                reinterpret_cast<LPVOID *>(&oIsInRegion));

    if (SynaptixCore::IsDebugMode()) {
        char msg[256];
        sprintf_s(msg,
                  "[Extension] Twk_MapLimit | 255-Map Support Active "
                  "(Map_Data.spt=%u, patches=%d/6, hooks=7)",
                  mapCount, patchedSites);
        SynaptixLog(msg);
    }
}
