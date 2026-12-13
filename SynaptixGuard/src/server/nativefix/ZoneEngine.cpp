#include "nativefix/ZoneEngine.h"
#include "nativefix/ZoneEngineABI.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/Logger.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

extern lua_State* L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace {

// ---------------------------------------------------------------------------
// Verified ZoneServer Structure Offsets (ZoneServer_Regular_1_0_x64)
// ---------------------------------------------------------------------------
constexpr uint32_t MAX_PLAYERS = 2532;
constexpr uintptr_t OFF_CNetProcess_NetSocketArr = 0x20;    // m_NetSocket + 0x18
constexpr uintptr_t OFF_CNetProcess_SocketMax    = 0x35A;   // m_Type.m_wSocketMaxNum
constexpr uintptr_t OFF_CNetProcess_SendSleep    = 0x399;   // m_Type.m_bySendSleepTime
constexpr uintptr_t OFF_CNetProcess_SendBufArr   = 0x10750; // m_pSendBuffer
constexpr uintptr_t OFF_CNetProcess_FpsSend      = 0x113C0; // m_fpsSendThread
constexpr uintptr_t OFF_CNetProcess_CryptorPtr   = 0x11568; // m_Cryptor

constexpr uintptr_t OFF_Socket_Stride            = 0x98;
constexpr uintptr_t OFF_Socket_Accept            = 0x35;
constexpr uintptr_t OFF_Socket_Sendable          = 0x36;
constexpr uintptr_t OFF_Socket_SendBlockTime     = 0x60;

constexpr uintptr_t OFF_NB_Stride                = 0x78;
constexpr uintptr_t OFF_NB_PopRot                = 0x08;
constexpr uintptr_t OFF_NB_PopPnt                = 0x0C;
constexpr uintptr_t OFF_NB_PushRot               = 0x10;
constexpr uintptr_t OFF_NB_PushPnt               = 0x14;

constexpr uintptr_t OFF_GameObj_Kind             = 0x10;
constexpr uintptr_t OFF_GameObj_ID               = 0x11;
constexpr uintptr_t OFF_GameObj_Index            = 0x12;
constexpr uintptr_t OFF_GameObj_Serial           = 0x14;
constexpr uintptr_t OFF_GameObj_CurMap           = 0x58;
constexpr uintptr_t OFF_GameObj_MapLayer         = 0x68;
constexpr uintptr_t OFF_GameObj_CircleList       = 0xB0;
constexpr uintptr_t OFF_GameObj_Observer         = 0xB8;
constexpr uintptr_t OFF_GameObj_CurSec           = 0xBC;
constexpr uintptr_t OFF_Player_UserDgr           = 0x754;

constexpr uintptr_t OFF_Map_MapSetPtr            = 0x2E8;
constexpr uintptr_t OFF_MapSet_Radius            = 0x98;
constexpr uintptr_t OFF_Map_SecInfo              = 0x5B4; // _sec_info { int W, H, Num }

constexpr uintptr_t OFF_UserDB_DBWaitState       = 0x1361B;
constexpr uintptr_t OFF_UserDB_DataUpdate        = 0x13660;
constexpr uintptr_t OFF_UserDB_TermContSaveTime  = 0x13664;
constexpr uintptr_t OFF_UserDB_LastContSaveTime  = 0x13668;

// ---------------------------------------------------------------------------
// Runtime Configuration & Original Function Pointers
// ---------------------------------------------------------------------------
struct ZoneEngineConfig {
    bool Enabled              = false;
    bool EnableBatchBroadcast = true;
    bool EnableUnicastAESNI   = true;
    bool EnableUserSaveFilter = true;
    bool EnableSpatialMirror  = false;
    bool EnableActiveSendLoop = false;
    bool EnableBspHeightCache = false;
    bool SpatialParityAudit   = false;
    int  StatsIntervalSeconds = 60;
};

static ZoneEngineConfig g_Config = {};
static uintptr_t        g_BaseExe = 0;
static bool             g_CryptoVerified = false;
static bool             g_SpatialHooksActive = false;
static ULONGLONG        g_LastStatsTick = 0;

typedef void(__fastcall* tCircleReport5)(void* pThis, uint8_t* pbyType, char* szMsg, int nMsgSize, bool bToOne);
typedef void(__fastcall* tCircleReport6)(void* pThis, uint8_t* pbyType, char* szMsg, int nMsgSize, uint32_t dwPassObjSerial, bool bToOne);
typedef int(__fastcall* tLoadSendMsgRaw)(void* pThis, uint32_t dwClientIndex, uint8_t* pbyType, char* szMsg, uint16_t nLen);
typedef bool(__fastcall* tUpdateContUserSave)(void* pThis, bool bDirect);
typedef void(__fastcall* tMapEnterExit)(void* pMap, void* pObj, uint32_t dwSecIndex);
typedef bool(__fastcall* tMapUpdateSector)(void* pMap, void* pObj, uint32_t dwOldSec, uint32_t dwNewSec);
typedef void*(__fastcall* tGetSectorListPlayer)(void* pMap, uint16_t wLayerIndex, uint32_t dwSecIndex);
typedef void(__fastcall* tSendThread)(void* pv);
typedef void(__fastcall* tSendLoop)(void* pNetProc, uint32_t n);
typedef void(__fastcall* tCalcFrameRate)(void* pFps);
typedef int(__fastcall* tGetNextYposForServer)(void* pLevel, float* pfCur, float* pfOutY);
typedef uint8_t*(__fastcall* tVcaesEncrypt)(void* pVcaes, uint8_t* ptrPlain, uint32_t uiPlainSize, uint8_t* ptrEnc, uint32_t uiEncSize);

static tCircleReport5        Original_CircleReport5       = nullptr;
static tCircleReport6        Original_CircleReport6       = nullptr;
static tLoadSendMsgRaw       Original_LoadSendMsgRaw      = nullptr;
static tUpdateContUserSave   Original_UpdateContUserSave  = nullptr;
static tMapEnterExit         Original_EnterMap            = nullptr;
static tMapEnterExit         Original_ExitMap             = nullptr;
static tMapUpdateSector      Original_UpdateSecterList    = nullptr;
static tGetSectorListPlayer  Native_GetSectorListPlayer   = nullptr;
static tSendThread           Original_SendThread          = nullptr;
static tSendLoop             Native_SendLoop              = nullptr;
static tCalcFrameRate        Native_CalcFrameRate         = nullptr;
static tGetNextYposForServer Original_GetNextYpos         = nullptr;

// ---------------------------------------------------------------------------
// Configuration Loading (3-Tier Lua)
// ---------------------------------------------------------------------------
static void ReadBoolField(lua_State* L, const char* key, bool& outVal) {
    lua_getfield(L, -1, key);
    if (lua_isboolean(L, -1)) {
        outVal = (lua_toboolean(L, -1) != 0);
    }
    lua_pop(L, 1);
}

static void LoadZoneEngineConfig() {
    g_Config = ZoneEngineConfig{};
    if (!L_Main) {
        return;
    }

    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    int top = lua_gettop(L_Main);

    // Check master toggle in _G.ModConfig.ZoneEngine
    bool modConfigEnabled = false;
    lua_getglobal(L_Main, "ModConfig");
    if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "ZoneEngine");
        if (lua_istable(L_Main, -1)) {
            lua_getfield(L_Main, -1, "mode");
            if (lua_isstring(L_Main, -1)) {
                const char* mode = lua_tostring(L_Main, -1);
                modConfigEnabled = (mode && strcmp(mode, "enable") == 0);
            }
            lua_pop(L_Main, 1); // mode
        } else if (lua_isstring(L_Main, -1)) {
            const char* mode = lua_tostring(L_Main, -1);
            modConfigEnabled = (mode && strcmp(mode, "enable") == 0);
        }
        lua_pop(L_Main, 1); // ZoneEngine
    }
    lua_pop(L_Main, 1); // ModConfig

    if (!modConfigEnabled) {
        lua_settop(L_Main, top);
        return;
    }

    g_Config.Enabled = true;
    lua_getglobal(L_Main, "System_Mod_ZoneEngine");
    if (lua_istable(L_Main, -1)) {
        lua_getfield(L_Main, -1, "Config");
        if (lua_istable(L_Main, -1)) {
            ReadBoolField(L_Main, "Enabled", g_Config.Enabled);
            ReadBoolField(L_Main, "EnableBatchBroadcast", g_Config.EnableBatchBroadcast);
            ReadBoolField(L_Main, "EnableUnicastAESNI", g_Config.EnableUnicastAESNI);
            ReadBoolField(L_Main, "EnableUserSaveFilter", g_Config.EnableUserSaveFilter);
            ReadBoolField(L_Main, "EnableSpatialMirror", g_Config.EnableSpatialMirror);
            ReadBoolField(L_Main, "EnableActiveSendLoop", g_Config.EnableActiveSendLoop);
            ReadBoolField(L_Main, "EnableBspHeightCache", g_Config.EnableBspHeightCache);
            ReadBoolField(L_Main, "SpatialParityAudit", g_Config.SpatialParityAudit);

            lua_getfield(L_Main, -1, "StatsIntervalSeconds");
            if (lua_isnumber(L_Main, -1)) {
                g_Config.StatsIntervalSeconds = (int)lua_tointeger(L_Main, -1);
            }
            lua_pop(L_Main, 1);
        }
    }

    lua_settop(L_Main, top);
}

// ---------------------------------------------------------------------------
// Startup Cryptographic Parity Self-Test (Native VCAES::Encrypt vs Rust AES-NI)
// ---------------------------------------------------------------------------
static bool ValidateAesNiParity(void* pNetProcess) {
    if (!pNetProcess) {
        return false;
    }

    void* pCryptor = *reinterpret_cast<void**>(static_cast<uint8_t*>(pNetProcess) + OFF_CNetProcess_CryptorPtr);
    if (!pCryptor) {
        return false;
    }

    uintptr_t* vtable = *reinterpret_cast<uintptr_t**>(pCryptor);
    if (!vtable || !vtable[1]) {
        return false;
    }
    auto fnNativeEncrypt = reinterpret_cast<tVcaesEncrypt>(vtable[1]);
    const uint8_t* aesKeyPtr = static_cast<const uint8_t*>(pCryptor) + 8;

    static const uint32_t kTestLengths[] = { 1, 4, 11, 12, 13, 15, 16, 17, 32, 257 };
    uint8_t plainBuf[300];
    uint8_t nativeOut[320];
    uint8_t rustOut[320];

    for (uint32_t i = 0; i < sizeof(plainBuf); ++i) {
        plainBuf[i] = static_cast<uint8_t>((i * 41 + 7) & 0xFF);
    }

    for (uint32_t len : kTestLengths) {
        memset(nativeOut, 0xAA, sizeof(nativeOut));
        memset(rustOut, 0x55, sizeof(rustOut));

        uint8_t* natRes = fnNativeEncrypt(pCryptor, plainBuf, len, nativeOut, sizeof(nativeOut));
        int32_t rustLen = synaptix_engine_self_test_encrypt(aesKeyPtr, plainBuf, len, rustOut, sizeof(rustOut));

        uint32_t rem = len & 15u;
        uint32_t expectedLen = len + (rem == 0 ? 0 : 16u - rem);

        if (!natRes || rustLen != static_cast<int32_t>(expectedLen) || memcmp(nativeOut, rustOut, expectedLen) != 0) {
            char msg[192];
            sprintf_s(msg, "[ZoneEngine][CRITICAL] AES-NI parity mismatch at len=%u (rustLen=%d); keeping native VCAES.", len, rustLen);
            SynaptixLog(msg);
            return false;
        }
    }

    return true;
}

// ---------------------------------------------------------------------------
// Native Linked-List Collector (Used for Phase 1 & SpatialParityAudit)
// ---------------------------------------------------------------------------
static uint32_t CollectNativeSectorRecipients(
    uint8_t* pSelfObj,
    uint8_t* pMap,
    uint16_t wLayer,
    int32_t  startX,
    int32_t  startY,
    int32_t  endX,
    int32_t  endY,
    int32_t  secW,
    bool     hasPassSerial,
    uint32_t passSerial,
    bool     observerOnly,
    uint16_t* outIndices,
    uint32_t maxOut
) {
    if (!Native_GetSectorListPlayer || !outIndices || maxOut == 0) {
        return 0;
    }

    uint32_t count = 0;
    for (int32_t h = startY; h <= endY; ++h) {
        for (int32_t w = startX; w <= endX; ++w) {
            uint32_t secNum = static_cast<uint32_t>(secW * h + w);
            auto* pList = static_cast<uint8_t*>(Native_GetSectorListPlayer(pMap, wLayer, secNum));
            if (!pList) {
                continue;
            }

            auto* pPoint = *reinterpret_cast<uint8_t**>(pList + 0x10); // m_Head.m_pNext
            const uint8_t* pTail = pList + 0x20;                      // &m_Tail
            while (pPoint && pPoint != pTail) {
                uint8_t* pObj = *reinterpret_cast<uint8_t**>(pPoint + 0x00); // m_pItem
                pPoint = *reinterpret_cast<uint8_t**>(pPoint + 0x08);        // m_pNext
                if (!pObj || pObj == pSelfObj) {
                    continue;
                }
                if (hasPassSerial && *reinterpret_cast<uint32_t*>(pObj + OFF_GameObj_Serial) == passSerial) {
                    continue;
                }
                if (observerOnly && *(pObj + OFF_Player_UserDgr) == 0) {
                    continue;
                }
                if (count < maxOut) {
                    outIndices[count++] = *reinterpret_cast<uint16_t*>(pObj + OFF_GameObj_Index);
                }
            }
        }
    }
    return count;
}

static bool VerifySpatialParity(
    const uint16_t* rustList,
    uint32_t rustCount,
    const uint16_t* nativeList,
    uint32_t nativeCount
) {
    if (rustCount != nativeCount) {
        return false;
    }
    std::vector<uint16_t> a(rustList, rustList + rustCount);
    std::vector<uint16_t> b(nativeList, nativeList + nativeCount);
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

// ---------------------------------------------------------------------------
// Detours: CircleReport (5-arg & 6-arg Shared Helper)
// ---------------------------------------------------------------------------
static void HandleCircleReport(
    void*    pThis,
    uint8_t* pbyType,
    char*    szMsg,
    int      nMsgSize,
    bool     hasPassSerial,
    uint32_t passSerial,
    bool     bToOne
) {
    void* pNetProc = *reinterpret_cast<void**>(g_BaseExe + RVA::g_NetProcess);
    if (!pThis || !pNetProc || !pbyType || nMsgSize < 0 || nMsgSize > 65535) {
        if (hasPassSerial) {
            if (Original_CircleReport6) Original_CircleReport6(pThis, pbyType, szMsg, nMsgSize, passSerial, bToOne);
        } else {
            if (Original_CircleReport5) Original_CircleReport5(pThis, pbyType, szMsg, nMsgSize, bToOne);
        }
        return;
    }

    auto* obj = static_cast<uint8_t*>(pThis);
    uint16_t msgLen = static_cast<uint16_t>(nMsgSize);

    uint16_t recipients[MAX_PLAYERS];
    uint32_t recipCount = 0;

    auto* circleList = *reinterpret_cast<uint8_t**>(obj + OFF_GameObj_CircleList);
    if (circleList) {
        for (uint32_t i = 0; i < MAX_PLAYERS; ++i) {
            if (circleList[i] != 0) {
                recipients[recipCount++] = static_cast<uint16_t>(i);
            }
        }
    } else {
        uint8_t  byKind = *(obj + OFF_GameObj_Kind);
        uint8_t  byID   = *(obj + OFF_GameObj_ID);
        uint16_t wIndex = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_Index);
        if (bToOne && byKind == 0 && byID == 0 && wIndex < MAX_PLAYERS) {
            recipients[recipCount++] = wIndex;
        }

        auto*    pMap     = *reinterpret_cast<uint8_t**>(obj + OFF_GameObj_CurMap);
        uint32_t dwCurSec = *reinterpret_cast<uint32_t*>(obj + OFF_GameObj_CurSec);
        if (pMap && dwCurSec != 0xFFFFFFFFu) {
            int32_t secW   = *reinterpret_cast<int32_t*>(pMap + OFF_Map_SecInfo + 0x00);
            int32_t secH   = *reinterpret_cast<int32_t*>(pMap + OFF_Map_SecInfo + 0x04);
            int32_t secNum = *reinterpret_cast<int32_t*>(pMap + OFF_Map_SecInfo + 0x08);
            auto*   pSet   = *reinterpret_cast<uint8_t**>(pMap + OFF_Map_MapSetPtr);
            int32_t range  = pSet ? *reinterpret_cast<int32_t*>(pSet + OFF_MapSet_Radius) : 0;

            if (secW > 0 && secH > 0 && static_cast<int32_t>(dwCurSec) < secNum) {
                int32_t secX = static_cast<int32_t>(dwCurSec) % secW;
                int32_t secY = static_cast<int32_t>(dwCurSec) / secW;
                int32_t startX = (secX - range < 0) ? 0 : (secX - range);
                int32_t startY = (secY - range < 0) ? 0 : (secY - range);
                int32_t endX   = (secX + range >= secW) ? (secW - 1) : (secX + range);
                int32_t endY   = (secY + range >= secH) ? (secH - 1) : (secY + range);

                uint16_t wLayer       = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_MapLayer);
                bool     observerOnly = (*(obj + OFF_GameObj_Observer) != 0);
                int32_t  selfIdx      = (byKind == 0 && byID == 0) ? static_cast<int32_t>(wIndex) : -1;

                uint32_t spaceLeft = MAX_PLAYERS - recipCount;
                if (g_SpatialHooksActive && g_Config.EnableSpatialMirror) {
                    uint32_t qCount = synaptix_engine_query_rect_players(
                        reinterpret_cast<uintptr_t>(pMap),
                        wLayer,
                        startX,
                        startY,
                        endX,
                        endY,
                        secW,
                        selfIdx,
                        hasPassSerial ? passSerial : 0u,
                        observerOnly ? 1u : 0u,
                        recipients + recipCount,
                        spaceLeft
                    );

                    if (g_Config.SpatialParityAudit) {
                        uint16_t nativeRecip[MAX_PLAYERS];
                        uint32_t nCount = CollectNativeSectorRecipients(
                            obj, pMap, wLayer, startX, startY, endX, endY, secW,
                            hasPassSerial, passSerial, observerOnly, nativeRecip, spaceLeft
                        );
                        if (!VerifySpatialParity(recipients + recipCount, qCount, nativeRecip, nCount)) {
                            char msg[192];
                            sprintf_s(msg, "[ZoneEngine][AUDIT] SpatialParity mismatch: rust=%u native=%u map=%p sec=%u -> using native list",
                                      qCount, nCount, pMap, dwCurSec);
                            SynaptixLog(msg);
                            memcpy(recipients + recipCount, nativeRecip, nCount * sizeof(uint16_t));
                            qCount = nCount;
                        }
                    }

                    recipCount += qCount;
                } else {
                    recipCount += CollectNativeSectorRecipients(
                        obj, pMap, wLayer, startX, startY, endX, endY, secW,
                        hasPassSerial, passSerial, observerOnly,
                        recipients + recipCount, spaceLeft
                    );
                }
            }
        }
    }

    if (recipCount == 0) {
        return;
    }

    uint16_t overflowIndices[MAX_PLAYERS];
    uint32_t overflowCount = 0;
    int32_t batchRes = synaptix_engine_broadcast_batch(
        pNetProc,
        pbyType,
        reinterpret_cast<const uint8_t*>(szMsg),
        msgLen,
        recipients,
        recipCount,
        overflowIndices,
        &overflowCount
    );

    if (batchRes < 0) {
        // Fallback: dispatch each recipient through native LoadSendMsg
        for (uint32_t i = 0; i < recipCount; ++i) {
            Original_LoadSendMsgRaw(pNetProc, recipients[i], pbyType, szMsg, msgLen);
        }
        return;
    }

    // Preserve native ExpulsionSocket & CLogFile behavior for overflow sockets
    for (uint32_t i = 0; i < overflowCount; ++i) {
        Original_LoadSendMsgRaw(pNetProc, overflowIndices[i], pbyType, szMsg, msgLen);
    }
}

static void __fastcall Detour_CircleReport5(
    void* pThis, uint8_t* pbyType, char* szMsg, int nMsgSize, bool bToOne
) {
    HandleCircleReport(pThis, pbyType, szMsg, nMsgSize, false, 0, bToOne);
}

static void __fastcall Detour_CircleReport6(
    void* pThis, uint8_t* pbyType, char* szMsg, int nMsgSize, uint32_t dwPassObjSerial, bool bToOne
) {
    HandleCircleReport(pThis, pbyType, szMsg, nMsgSize, true, dwPassObjSerial, bToOne);
}

// ---------------------------------------------------------------------------
// Detour: Unicast LoadSendMsg
// ---------------------------------------------------------------------------
static int __fastcall Detour_LoadSendMsgRaw(
    void* pThis, uint32_t dwClientIndex, uint8_t* pbyType, char* szMsg, uint16_t nLen
) {
    int32_t res = synaptix_engine_load_send_msg(
        pThis,
        dwClientIndex,
        pbyType,
        reinterpret_cast<const uint8_t*>(szMsg),
        nLen
    );
    if (res >= 0) {
        return res;
    }
    return Original_LoadSendMsgRaw(pThis, dwClientIndex, pbyType, szMsg, nLen);
}

// ---------------------------------------------------------------------------
// Detour: CUserDB::UpdateContUserSave (75 KB /RTCs Stack Pre-Filter)
// ---------------------------------------------------------------------------
static bool __fastcall Detour_UpdateContUserSave(void* pUserDB, bool bDirect) {
    ZoneEngine::LogPeriodicStatsIfDue();

    if (!bDirect && pUserDB) {
        auto* base = static_cast<uint8_t*>(pUserDB);
        if (*(base + OFF_UserDB_DBWaitState) != 0) {
            return false;
        }
        uint32_t dwCurTime = timeGetTime();
        uint32_t dwTermTime = *reinterpret_cast<uint32_t*>(base + OFF_UserDB_TermContSaveTime);
        if (dwCurTime - dwTermTime < 0x493E0u) { // 300,000 ms
            return false;
        }
        *reinterpret_cast<uint32_t*>(base + OFF_UserDB_TermContSaveTime) = dwCurTime;

        uint8_t  bDataUpdate = *(base + OFF_UserDB_DataUpdate);
        uint32_t dwLastSave  = *reinterpret_cast<uint32_t*>(base + OFF_UserDB_LastContSaveTime);
        if (bDataUpdate == 0 && (dwCurTime - dwLastSave) < 0x927C0u) { // 600,000 ms
            return false;
        }
    }

    return Original_UpdateContUserSave(pUserDB, bDirect);
}

// ---------------------------------------------------------------------------
// Detours: Spatial Mirror Synchronization (Phase 2)
// ---------------------------------------------------------------------------
static inline bool IsPlayerObject(const uint8_t* obj) {
    return obj && *(obj + OFF_GameObj_Kind) == 0 && *(obj + OFF_GameObj_ID) == 0;
}

static void __fastcall Detour_EnterMap(void* pMap, void* pObj, uint32_t dwSecIndex) {
    Original_EnterMap(pMap, pObj, dwSecIndex);
    auto* obj = static_cast<uint8_t*>(pObj);
    if (pMap && IsPlayerObject(obj)) {
        uint32_t secNum = *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pMap) + OFF_Map_SecInfo + 0x08);
        if (dwSecIndex < secNum) {
            uint16_t layer  = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_MapLayer);
            uint16_t idx    = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_Index);
            uint32_t serial = *reinterpret_cast<uint32_t*>(obj + OFF_GameObj_Serial);
            synaptix_engine_sector_enter(
                reinterpret_cast<uintptr_t>(pMap), layer, dwSecIndex, idx,
                reinterpret_cast<uintptr_t>(pObj), serial
            );
        }
    }
}

static void __fastcall Detour_ExitMap(void* pMap, void* pObj, uint32_t dwSecIndex) {
    auto* obj = static_cast<uint8_t*>(pObj);
    if (pMap && IsPlayerObject(obj)) {
        uint32_t secNum = *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pMap) + OFF_Map_SecInfo + 0x08);
        if (dwSecIndex < secNum) {
            uint16_t layer = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_MapLayer);
            uint16_t idx   = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_Index);
            synaptix_engine_sector_exit(reinterpret_cast<uintptr_t>(pMap), layer, dwSecIndex, idx);
        }
    }
    Original_ExitMap(pMap, pObj, dwSecIndex);
}

static bool __fastcall Detour_UpdateSecterList(void* pMap, void* pObj, uint32_t dwOldSec, uint32_t dwNewSec) {
    bool res = Original_UpdateSecterList(pMap, pObj, dwOldSec, dwNewSec);
    auto* obj = static_cast<uint8_t*>(pObj);
    if (res && pMap && IsPlayerObject(obj)) {
        uint16_t layer  = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_MapLayer);
        uint16_t idx    = *reinterpret_cast<uint16_t*>(obj + OFF_GameObj_Index);
        uint32_t serial = *reinterpret_cast<uint32_t*>(obj + OFF_GameObj_Serial);
        synaptix_engine_sector_move(
            reinterpret_cast<uintptr_t>(pMap), layer, dwOldSec, dwNewSec, idx,
            reinterpret_cast<uintptr_t>(pObj), serial
        );
    }
    return res;
}

// ---------------------------------------------------------------------------
// Detours: Phase 3 Active-Socket Send Loop & Single-Point BSP Cache
// ---------------------------------------------------------------------------
static void __fastcall Detour_SendThread(void* pv) {
    if (!pv) return;
    auto* pbStart  = static_cast<volatile int*>(pv);
    auto* pProcess = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(pv) + 8);
    if (!pProcess || !Native_SendLoop || !Native_CalcFrameRate) {
        Original_SendThread(pv);
        return;
    }

    auto* pSockets = *reinterpret_cast<uint8_t**>(pProcess + OFF_CNetProcess_NetSocketArr);
    auto* pSendBuf = *reinterpret_cast<uint8_t**>(pProcess + OFF_CNetProcess_SendBufArr);
    int nSleepTimer = 0;

    while (*pbStart) {
        Native_CalcFrameRate(pProcess + OFF_CNetProcess_FpsSend);
        uint32_t dwCurTime = timeGetTime();
        uint16_t maxSock   = *reinterpret_cast<uint16_t*>(pProcess + OFF_CNetProcess_SocketMax);
        uint8_t  sleepLim  = *(pProcess + OFF_CNetProcess_SendSleep);
        uint32_t sentBurst = 0;

        for (uint32_t i = 0; i < maxSock; ++i) {
            uint8_t* pSocket = pSockets + static_cast<size_t>(i) * OFF_Socket_Stride;
            if (*(pSocket + OFF_Socket_Accept) == 0) {
                continue;
            }
            if (*(pSocket + OFF_Socket_Sendable) == 0) {
                uint32_t blockTime = *reinterpret_cast<uint32_t*>(pSocket + OFF_Socket_SendBlockTime);
                if (dwCurTime - blockTime <= 0x3E8u) {
                    continue;
                }
                *(pSocket + OFF_Socket_Sendable) = 1;
            }

            // Skip empty ring buffers without taking CRITICAL_SECTIONs or /RTCs zero-fill
            uint8_t* pNB = pSendBuf + static_cast<size_t>(i) * OFF_NB_Stride;
            uint64_t popPair  = *reinterpret_cast<volatile uint64_t*>(pNB + OFF_NB_PopRot);
            uint64_t pushPair = *reinterpret_cast<volatile uint64_t*>(pNB + OFF_NB_PushRot);
            if (popPair == pushPair) {
                continue;
            }

            Native_SendLoop(pProcess, i);
            if ((++sentBurst % 100u) == 0) {
                Sleep(0);
            }
        }

        if (++nSleepTimer > static_cast<int>(sleepLim)) {
            Sleep(1);
            nSleepTimer = 0;
        }
    }

    // Hand off to Original_SendThread with *pbStart == 0 so ZoneServer's own CRT calls _endthreadex(0)
    Original_SendThread(pv);
}

static int __fastcall Detour_GetNextYposForServer(void* pLevel, float* pfCur, float* pfOutY) {
    if (pLevel && pfCur && pfOutY) {
        float cachedY = 0.0f;
        if (synaptix_engine_bsp_lookup(reinterpret_cast<uintptr_t>(pLevel), pfCur[0], pfCur[1], pfCur[2], &cachedY) != 0) {
            if (fabsf(cachedY - pfCur[1]) <= 2.0f) {
                *pfOutY = cachedY;
                return 1;
            }
        }
        int ret = Original_GetNextYpos(pLevel, pfCur, pfOutY);
        if (ret != 0) {
            synaptix_engine_bsp_store(reinterpret_cast<uintptr_t>(pLevel), pfCur[0], pfCur[1], pfCur[2], *pfOutY);
        }
        return ret;
    }
    return Original_GetNextYpos(pLevel, pfCur, pfOutY);
}

static bool HookAndEnable(uintptr_t addr, void* detour, void** orig, const char* label) {
    if (MH_CreateHook(reinterpret_cast<LPVOID>(addr), detour, orig) != MH_OK) {
        char buf[160];
        sprintf_s(buf, "[ZoneEngine] MH_CreateHook failed for %s (0x%llX)", label, static_cast<unsigned long long>(addr));
        SynaptixLog(buf);
        return false;
    }
    if (MH_EnableHook(reinterpret_cast<LPVOID>(addr)) != MH_OK) {
        char buf[160];
        sprintf_s(buf, "[ZoneEngine] MH_EnableHook failed for %s (0x%llX)", label, static_cast<unsigned long long>(addr));
        SynaptixLog(buf);
        return false;
    }
    return true;
}

} // namespace

void ZoneEngine::Install(uintptr_t baseAddr) {
    g_BaseExe = baseAddr;
    LoadZoneEngineConfig();

    if (!g_Config.Enabled) {
        if (SynaptixCore::IsDebugMode()) {
            SynaptixLog("[ZoneEngine] Disabled via Lua config; using 100% native paths.");
        }
        return;
    }

    void* pNetProc = *reinterpret_cast<void**>(baseAddr + RVA::g_NetProcess);
    if (!pNetProc) {
        SynaptixLog("[ZoneEngine] g_NetProcess is null; skipping network acceleration hooks.");
    }

    Native_GetSectorListPlayer = reinterpret_cast<tGetSectorListPlayer>(baseAddr + RVA::CMapData_GetSectorListPlayer);
    Native_SendLoop            = reinterpret_cast<tSendLoop>(baseAddr + RVA::SendLoop);
    Native_CalcFrameRate       = reinterpret_cast<tCalcFrameRate>(baseAddr + RVA::NetFrameRate_CalcFrameRate);

    SynaptixEngineInitConfig abiCfg{};
    abiCfg.abi_version          = SYNAPTIX_ENGINE_ABI_VERSION;
    abiCfg.flags                = SYNAPTIX_FLAG_AES_NI
                                | (g_Config.EnableSpatialMirror ? SYNAPTIX_FLAG_SPATIAL_MIRROR : 0u)
                                | (g_Config.SpatialParityAudit  ? SYNAPTIX_FLAG_PARITY_AUDIT   : 0u)
                                | (g_Config.EnableBspHeightCache ? SYNAPTIX_FLAG_BSP_CACHE     : 0u);
    abiCfg.max_sockets          = MAX_PLAYERS;
    abiCfg.p_net_process        = pNetProc;
    abiCfg.off_net_socket_arr   = static_cast<uint32_t>(OFF_CNetProcess_NetSocketArr);
    abiCfg.off_socket_stride    = static_cast<uint32_t>(OFF_Socket_Stride);
    abiCfg.off_sock_accept      = static_cast<uint32_t>(OFF_Socket_Accept);
    abiCfg.off_sock_sendable    = static_cast<uint32_t>(OFF_Socket_Sendable);
    abiCfg.off_sock_last_send   = 0x90;
    abiCfg.off_send_safe        = 0x374;
    abiCfg.off_send_safe_size   = 0x378;
    abiCfg.off_passable_table   = 0x44C;
    abiCfg.off_send_buf_arr     = static_cast<uint32_t>(OFF_CNetProcess_SendBufArr);
    abiCfg.off_send_buf_stride  = static_cast<uint32_t>(OFF_NB_Stride);
    abiCfg.off_cur_time         = 0x11560;
    abiCfg.off_cryptor_ptr      = static_cast<uint32_t>(OFF_CNetProcess_CryptorPtr);
    abiCfg.off_use_crypt        = 0x11588;
    abiCfg.off_nb_max_size      = 0x00;
    abiCfg.off_nb_etr_size      = 0x04;
    abiCfg.off_nb_pop_rot       = static_cast<uint32_t>(OFF_NB_PopRot);
    abiCfg.off_nb_pop_pnt       = static_cast<uint32_t>(OFF_NB_PopPnt);
    abiCfg.off_nb_push_rot      = static_cast<uint32_t>(OFF_NB_PushRot);
    abiCfg.off_nb_push_pnt      = static_cast<uint32_t>(OFF_NB_PushPnt);
    abiCfg.off_nb_main_buf      = 0x18;
    abiCfg.off_nb_cs_push       = 0x20;
    abiCfg.off_nb_cs_pop        = 0x48;

    int32_t initRes = synaptix_engine_init(&abiCfg);
    if (initRes != 0) {
        char buf[128];
        sprintf_s(buf, "[ZoneEngine] synaptix_engine_init failed (%d); keeping native paths.", initRes);
        SynaptixLog(buf);
        return;
    }

    SynaptixEngineStats stats{};
    synaptix_engine_get_stats(&stats);

    if (pNetProc && stats.aes_ni_available != 0) {
        g_CryptoVerified = ValidateAesNiParity(pNetProc);
    }

    // Install Phase 2 spatial hooks before hooking CircleReport
    if (g_Config.EnableSpatialMirror) {
        bool okEnter = HookAndEnable(baseAddr + RVA::CMapData_EnterMap, &Detour_EnterMap, reinterpret_cast<void**>(&Original_EnterMap), "CMapData::EnterMap");
        bool okExit  = HookAndEnable(baseAddr + RVA::CMapData_ExitMap, &Detour_ExitMap, reinterpret_cast<void**>(&Original_ExitMap), "CMapData::ExitMap");
        bool okMove  = HookAndEnable(baseAddr + RVA::CMapData_UpdateSecterList, &Detour_UpdateSecterList, reinterpret_cast<void**>(&Original_UpdateSecterList), "CMapData::UpdateSecterList");
        g_SpatialHooksActive = (okEnter && okExit && okMove);
    }

    // Install Phase 1 crypto hooks only after parity validation passes
    bool batchActive = false;
    bool unicastActive = false;
    if (g_CryptoVerified) {
        if (g_Config.EnableUnicastAESNI) {
            unicastActive = HookAndEnable(baseAddr + RVA::LoadSendMsg_Raw, &Detour_LoadSendMsgRaw, reinterpret_cast<void**>(&Original_LoadSendMsgRaw), "CNetProcess::LoadSendMsg");
        } else {
            Original_LoadSendMsgRaw = reinterpret_cast<tLoadSendMsgRaw>(baseAddr + RVA::LoadSendMsg_Raw);
        }

        if (g_Config.EnableBatchBroadcast && Original_LoadSendMsgRaw) {
            bool ok5 = HookAndEnable(baseAddr + RVA::CircleReport_5Arg, &Detour_CircleReport5, reinterpret_cast<void**>(&Original_CircleReport5), "CGameObject::CircleReport(5)");
            bool ok6 = HookAndEnable(baseAddr + RVA::CircleReport_6Arg, &Detour_CircleReport6, reinterpret_cast<void**>(&Original_CircleReport6), "CGameObject::CircleReport(6)");
            batchActive = (ok5 && ok6);
        }
    }

    // Install Phase 1b continuous save pre-filter
    bool saveFilterActive = false;
    if (g_Config.EnableUserSaveFilter) {
        saveFilterActive = HookAndEnable(baseAddr + RVA::UpdateContUserSave, &Detour_UpdateContUserSave, reinterpret_cast<void**>(&Original_UpdateContUserSave), "CUserDB::UpdateContUserSave");
    }

    // Install Phase 3 hooks if explicitly enabled
    bool activeSendActive = false;
    if (g_Config.EnableActiveSendLoop) {
        activeSendActive = HookAndEnable(baseAddr + RVA::SendThread, &Detour_SendThread, reinterpret_cast<void**>(&Original_SendThread), "CNetProcess::SendThread");
    }

    bool bspCacheActive = false;
    if (g_Config.EnableBspHeightCache) {
        bspCacheActive = HookAndEnable(baseAddr + RVA::CLevel_GetNextYposForServer, &Detour_GetNextYposForServer, reinterpret_cast<void**>(&Original_GetNextYpos), "CLevel::GetNextYposForServer");
    }

    g_LastStatsTick = GetTickCount64();

    char banner[256];
    sprintf_s(
        banner,
        "ZoneEngine Active (AES-NI=%s, Batch=%s, Unicast=%s, SaveFilter=%s, Spatial=%s, ActiveSend=%s, BspCache=%s)",
        g_CryptoVerified ? "OK" : "OFF",
        batchActive      ? "ON" : "OFF",
        unicastActive    ? "ON" : "OFF",
        saveFilterActive ? "ON" : "OFF",
        g_SpatialHooksActive ? "ON" : "OFF",
        activeSendActive ? "ON" : "OFF",
        bspCacheActive   ? "ON" : "OFF"
    );
    printf("%-20s %s\n", "[Synaptix::Engine]", banner);
}

void ZoneEngine::LogPeriodicStatsIfDue() {
    if (!g_Config.Enabled || g_Config.StatsIntervalSeconds <= 0) {
        return;
    }
    ULONGLONG now = GetTickCount64();
    ULONGLONG intervalMs = static_cast<ULONGLONG>(g_Config.StatsIntervalSeconds) * 1000ULL;
    if (now - g_LastStatsTick < intervalMs) {
        return;
    }
    g_LastStatsTick = now;

    if (!SynaptixCore::IsDebugMode()) {
        return;
    }

    SynaptixEngineStats st{};
    synaptix_engine_get_stats(&st);

    char msg[256];
    sprintf_s(
        msg,
        "[ZoneEngine::Stats] batches=%llu enqueued=%llu unicast=%llu fb=(%llu/%llu) spatial=(q=%llu scan=%llu skip=%llu) bsp=(%llu/%llu)",
        st.broadcast_batches,
        st.broadcast_packets_enqueued,
        st.unicast_fast_enqueued,
        st.broadcast_fallbacks,
        st.unicast_fallbacks,
        st.spatial_queries,
        st.spatial_sectors_scanned,
        st.spatial_sectors_skipped,
        st.bsp_cache_hits,
        st.bsp_cache_misses
    );
    SynaptixLog(msg);
}
