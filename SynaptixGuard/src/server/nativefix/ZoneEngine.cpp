#include "core/Globals.h" // MUST precede windows.h (includes winsock2.h, ws2tcpip.h, windows.h)
#include "nativefix/ZoneEngine.h"
#include "nativefix/ZoneEngineABI.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Logger.h"
#include "net/Network.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <mmsystem.h>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "winmm.lib")

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

// Lightweight observer callbacks for coordinated server mods (e.g. AutoReconnect).
// All pointers default to nullptr -> zero behaviour change when unused.
namespace ZoneEngineObservers {
using OnLoopFn = void (*)(void *pNetProc);
using PostRecvDispatchFn = void (*)(void *pNetProc, uint16_t socketIndex,
                                    uint16_t wireBytes);
using PostLoadSendMsgFn = void (*)(void *pNetProc, uint32_t clientIndex,
                                   uint8_t byType0, uint8_t byType1,
                                   const uint8_t *payload, uint16_t nLen,
                                   int32_t result);

static std::atomic<OnLoopFn> g_PreOnLoop{nullptr};
static std::atomic<OnLoopFn> g_PostOnLoop{nullptr};
static std::atomic<PostRecvDispatchFn> g_PostRecvDispatch{nullptr};
static std::atomic<PostLoadSendMsgFn> g_PostLoadSendMsg{nullptr};
} // namespace ZoneEngineObservers

namespace {

// ---------------------------------------------------------------------------
// Verified ZoneServer Structure Offsets (ZoneServer_Regular_1_0_x64)
// ---------------------------------------------------------------------------
constexpr uint32_t MAX_PLAYERS = 2532;
constexpr uint32_t CLIENT_RING_512KB = 512u * 1024u;
constexpr uint32_t CLIENT_SAFE_256KB = 256u * 1024u;
constexpr uint32_t WOULDBLOCK_RETRY_MS = 2u;
constexpr uint32_t BMISS_TIMEOUT_MS = 15000u;
constexpr uint32_t SEND_SHARDS = 4u;

constexpr uintptr_t OFF_CNetProcess_NetSocketArr = 0x20;
constexpr uintptr_t OFF_CNetProcess_SocketMax = 0x35A;
constexpr uintptr_t OFF_CNetProcess_SendBufSize = 0x36C; // 0x350 + 0x1C
constexpr uintptr_t OFF_CNetProcess_SendSafe = 0x374;
constexpr uintptr_t OFF_CNetProcess_SendSafeSize = 0x378; // 0x350 + 0x28
constexpr uintptr_t OFF_CNetProcess_RealSockCheck = 0x380;
constexpr uintptr_t OFF_CNetProcess_OddMsgWriteLog = 0x390;
constexpr uintptr_t OFF_CNetProcess_OddMsgDisconnect = 0x394;
constexpr uintptr_t OFF_CNetProcess_SendSleep = 0x399;
constexpr uintptr_t OFF_CNetProcess_ProcessMsgLimit = 0x3B0; // 0x350 + 0x60
constexpr uintptr_t OFF_CNetProcess_Index = 0x440;
constexpr uintptr_t OFF_CNetProcess_OddMsgNum = 0x444;
constexpr uintptr_t OFF_CNetProcess_LogFile2 = 0x105C0;
constexpr uintptr_t OFF_CNetProcess_CsRecv = 0x10730;
constexpr uintptr_t OFF_CNetProcess_NetworkPtr = 0x10740;
constexpr uintptr_t OFF_CNetProcess_RecvBufArr = 0x10748;
constexpr uintptr_t OFF_CNetProcess_SendBufArr = 0x10750;
constexpr uintptr_t OFF_CNetProcess_PmSendThread = 0x10FC8;
constexpr uintptr_t OFF_CNetProcess_ListAcceptEvt = 0x10FF8;
constexpr uintptr_t OFF_CNetProcess_ListRecvEvt = 0x11138;
constexpr uintptr_t OFF_CNetProcess_FpsSend = 0x113C0;
constexpr uintptr_t OFF_CNetProcess_TempSendBuf = 0x11550;
constexpr uintptr_t OFF_CNetProcess_CurTime = 0x11560;
constexpr uintptr_t OFF_CNetProcess_CryptorPtr = 0x11568;
constexpr uintptr_t OFF_CNetProcess_DecryptorBuf = 0x11570;
constexpr uintptr_t OFF_CNetProcess_UseCrypt = 0x11588;

constexpr uintptr_t OFF_Socket_Stride = 0x98;
constexpr uintptr_t OFF_Socket_Handle = 0x00;
constexpr uintptr_t OFF_Socket_SinAddr = 0x14;
constexpr uintptr_t OFF_Socket_SzID = 0x20;
constexpr uintptr_t OFF_Socket_Accept = 0x35;
constexpr uintptr_t OFF_Socket_Sendable = 0x36;
constexpr uintptr_t OFF_Socket_EnterCheck = 0x37;
constexpr uintptr_t OFF_Socket_SendBlockTime = 0x60;
constexpr uintptr_t OFF_Socket_RecvPopMissTime = 0x64;
constexpr uintptr_t OFF_Socket_LastRecvTime = 0x8C;

constexpr uintptr_t OFF_NB_Stride = 0x78;
constexpr uintptr_t OFF_NB_MaxSize = 0x00;
constexpr uintptr_t OFF_NB_EtrSize = 0x04;
constexpr uintptr_t OFF_NB_PopRot = 0x08;
constexpr uintptr_t OFF_NB_PopPnt = 0x0C;
constexpr uintptr_t OFF_NB_PushRot = 0x10;
constexpr uintptr_t OFF_NB_PushPnt = 0x14;
constexpr uintptr_t OFF_NB_MainBuf = 0x18;
constexpr uintptr_t OFF_NB_CsPush = 0x20;
constexpr uintptr_t OFF_NB_CsPop = 0x48;
constexpr uintptr_t OFF_NB_TempBuf = 0x70;
constexpr uintptr_t OFF_CS_Stride = 0x28;

constexpr uintptr_t OFF_GameObj_Kind = 0x10;
constexpr uintptr_t OFF_GameObj_ID = 0x11;
constexpr uintptr_t OFF_GameObj_Index = 0x12;
constexpr uintptr_t OFF_GameObj_Serial = 0x14;
constexpr uintptr_t OFF_GameObj_Live = 0x18;
constexpr uintptr_t OFF_GameObj_Stun = 0x22;
constexpr uintptr_t OFF_GameObj_MapLoading = 0x23;
constexpr uintptr_t OFF_GameObj_LastSendTime = 0x24;
constexpr uintptr_t OFF_GameObj_CurPos = 0x28;
constexpr uintptr_t OFF_GameObj_CurMap = 0x58;
constexpr uintptr_t OFF_GameObj_CircleNum = 0x64;
constexpr uintptr_t OFF_GameObj_MapLayer = 0x68;
constexpr uintptr_t OFF_GameObj_NextFreeStun = 0xA0;
constexpr uintptr_t OFF_GameObj_OldTickTranspar = 0xA4;
constexpr uintptr_t OFF_GameObj_BreakTranspar = 0xA8;
constexpr uintptr_t OFF_GameObj_CircleList = 0xB0;
constexpr uintptr_t OFF_GameObj_Observer = 0xB8;
constexpr uintptr_t OFF_GameObj_CurSec = 0xBC;

constexpr uintptr_t OFF_Player_UserDgr = 0x754;
constexpr uintptr_t OFF_Player_Param = 0x7A0;
constexpr uintptr_t OFF_Player_APM = 0x9F10;
constexpr uintptr_t OFF_Player_MiningTicket = 0xB870;
constexpr uintptr_t OFF_Player_NeverDie = 0xB8F6;

constexpr uintptr_t OFF_Keeper_Rec = 0x758;
constexpr uintptr_t OFF_Keeper_PosActive = 0x768;
constexpr uintptr_t OFF_Keeper_MasterRace = 0x778;
constexpr uintptr_t OFF_Keeper_Chaos = 0x77D;
constexpr uintptr_t OFF_Keeper_LastMoveTgt = 0x798;
constexpr uintptr_t OFF_MonFld_AttExt = 0x6D8;
constexpr uintptr_t OFF_DummyPos_LineIdx = 0x40;

constexpr uintptr_t OFF_Map_Dummy = 0x260;
constexpr uintptr_t OFF_Map_MapSetPtr = 0x2E8;
constexpr uintptr_t OFF_MapSet_Radius = 0x98;
constexpr uintptr_t OFF_Map_SecInfo = 0x5B4;

constexpr uintptr_t OFF_PostMgr_TmrRegi = 0x08;
constexpr uintptr_t OFF_PostMgr_TmrProc = 0x20;
constexpr uintptr_t OFF_PostMgr_NextWrite = 0x228;

constexpr uintptr_t OFF_Guild_Serial = 0x0C;

// ---------------------------------------------------------------------------
// Runtime Configuration & Native Function Pointers
// ---------------------------------------------------------------------------
struct ZoneEngineConfig {
  bool Enabled = false;
  bool EnableBatchBroadcast = true;
  bool EnableUnicastAESNI = true;
  bool EnableUserSaveFilter = true;
  bool EnableSpatialMirror = false;
  bool EnableActiveSendLoop = false;
  bool EnableBspHeightCache = false;
  bool SpatialParityAudit = false;
  int StatsIntervalSeconds = 60;
};

static ZoneEngineConfig g_Config = {};
static uintptr_t g_BaseExe = 0;
static bool g_CryptoVerified = false;
static bool g_SpatialHooksActive = false;
static ULONGLONG g_LastStatsTick = 0;
static std::atomic<bool> g_ShuttingDown{false};

// Native function typedefs
using tCircleReport5 = void(__fastcall *)(void *pThis, uint8_t *pbyType,
                                          char *szMsg, int nMsgSize,
                                          bool bToOne);
using tCircleReport6 = void(__fastcall *)(void *pThis, uint8_t *pbyType,
                                          char *szMsg, int nMsgSize,
                                          uint32_t dwPassObjSerial,
                                          bool bToOne);
using tLoadSendMsgRaw = int(__fastcall *)(void *pThis, uint32_t dwClientIndex,
                                          uint8_t *pbyType, char *szMsg,
                                          uint16_t nLen);
using tUpdateContUserSave = bool(__fastcall *)(void *pThis, bool bDirect);
using tContUserSaveJobCheck = void(__fastcall *)(void *pMainThread);
using tLobbyCharRequest = char(__fastcall *)(void *pUserDB);
using tExitAccountRequest = void(__fastcall *)(void *pUserDB);
using tExitAccountComplete = void(__fastcall *)(void *pUserDB, uint8_t retCode);
using tMapEnterExit = void(__fastcall *)(void *pMap, void *pObj,
                                         uint32_t dwSecIndex);
using tMapUpdateSector = bool(__fastcall *)(void *pMap, void *pObj,
                                            uint32_t dwOldSec,
                                            uint32_t dwNewSec);
using tGetSectorListPlayer = void *(__fastcall *)(void *pMap,
                                                  uint16_t wLayerIndex,
                                                  uint32_t dwSecIndex);
using tSendThread = void(__fastcall *)(void *pv);
using tSendLoop = void(__fastcall *)(void *pNetProc, uint32_t n);
using tCalcFrameRate = void(__fastcall *)(void *pFps);
using tSetProcess = bool(__fastcall *)(void *pNetProc, int nIndex,
                                       void *pTypeParam, void *pNetwork);
using tNetEventThread = void(__fastcall *)(void *pv);
using tPopRecvMsg = void(__fastcall *)(void *pNetProc, uint16_t wSocketIndex);
using tGetNextYposForServer = int(__fastcall *)(void *pLevel, float *pfCur,
                                                float *pfOutY);
using tGetNextYposForServerFar = int(__fastcall *)(void *pLevel, float *pfOld,
                                                   float *pfCur, float *pfOutY);
using tLevelGetFirstYpos = float(__fastcall *)(void *pLevel, float *pfPos,
                                               int a3);
using tBspGetFirstYpos = float(__fastcall *)(void *pBsp, float *pfPos, int a3);
using tBspCanYouGoThere = int(__fastcall *)(void *pBsp, float *pfFrom,
                                            float *pfTo, float (*pfCross)[3]);
using tBspGetPathFind = int64_t(__fastcall *)(void *pBsp, float *pfFrom,
                                              float *pfTo, float (*pfOut)[3],
                                              uint32_t *pnOutNum, int maxDepth);
using tVcaesEncrypt = uint8_t *(__fastcall *)(void *pVcaes, uint8_t *ptrPlain,
                                              uint32_t uiPlainSize,
                                              uint8_t *ptrEnc,
                                              uint32_t uiEncSize);
using tVcaesDecrypt = bool(__fastcall *)(void *pVcaes, const uint8_t *ptrEnc,
                                         uint32_t uiEncSize, uint8_t *ptrPlain,
                                         uint32_t uiPlainCap);
using tInitCS = void(WINAPI *)(LPCRITICAL_SECTION);
using tCSCtor = void(__fastcall *)(void *pThis);
using tSearchAttackTarget = void *(__fastcall *)(void *pKeeper);
using tPostSystemLoop = void(__fastcall *)(void *pPostMgr);
using tOnLoopGuildSystem = void(__fastcall *)(bool bChangeDay);
using tOtherShapeFn = void(__fastcall *)(void *pThis, void *pDst);
using tGameObjOnLoop = void(__fastcall *)(void *pObj);
using tResetCirclePlayer = void(__fastcall *)(void *pObj);
using tCalcCirclePlayerNum = int64_t(__fastcall *)(void *pObj, int nRange);
using tUpdateSecList = char(__fastcall *)(void *pObj);
using tGetUseSectorRange = int(__fastcall *)(void *pObj);
using tGetLoopTime = uint32_t(__fastcall *)();
using tIsMapIn = char(__fastcall *)(void *pMap, float *fPos);
using tGetRectInRadius = void(__fastcall *)(void *pMap, void *pRect, int nRadius,
                                            uint32_t nSec);
using tCountingTimer = char(__fastcall *)(void *pTimer);
using tNetListSize = int(__fastcall *)(void *pList);
using tNetListPushBack = bool(__fastcall *)(void *pList, uint32_t dwIdx);
using tPushCloseNode = void(__fastcall *)(void *pNetProc, int nIdx);
using tNetBufferAddPopPos = void(__fastcall *)(void *pNB, uint32_t dwAddSize);
using tNetBufferGetPopPoint = char *(__fastcall *)(void *pNB, bool *bMiss,
                                                   uint16_t *wTotalSize,
                                                   uint16_t *wBodySize,
                                                   bool bEnc);
using tNetBufferInit = void(__fastcall *)(void *pNB);
using tNetSocketOnLoop = void(__fastcall *)(void *pNetSock);
using tVoidNetProcFn = void(__fastcall *)(void *pNetProc);
using tNetProcIdxFn = void(__fastcall *)(void *pNetProc, uint16_t idx);
using tInternalPacketProc = bool(__fastcall *)(void *pNetProc, uint32_t sockIdx,
                                               void *pHdr, void *pMsg);
using tGuildIsFill = bool(__fastcall *)(void *pGuild);
using tGuildLoop = void(__fastcall *)(void *pGuild, bool bChangeDay);
using tLogWrite = void(__cdecl *)(void *pLog, const char *fmt, ...);
using tGetAttackPivot = float *(__fastcall *)(void *pKeeper);
using tIsInstalled = bool(__fastcall *)(void *pAPM);
using tGetLastCriTicket = uint32_t(__fastcall *)(void *pTicket);
using tAuthMiningTicket = bool(__fastcall *)(void *pHolySys, uint32_t key);
using tGetRaceCode = int(__fastcall *)(void *pParam);
using tIsReleaseMode = bool(__fastcall *)(void *pMain);
using tGetStealth = bool(__fastcall *)(void *pChar, bool bInv);
using tIsInBBox = int(__fastcall *)(void *pDummy, uint32_t lineIdx, float *pos);

static tCircleReport5 Original_CircleReport5 = nullptr;
static tCircleReport6 Original_CircleReport6 = nullptr;
static tLoadSendMsgRaw Original_LoadSendMsgRaw = nullptr;
static tUpdateContUserSave Original_UpdateContUserSave = nullptr;
static tContUserSaveJobCheck Original_ContUserSaveJobCheck = nullptr;
static tLobbyCharRequest Original_LobbyCharRequest = nullptr;
static tExitAccountRequest Original_ExitAccountRequest = nullptr;
static tMapEnterExit Original_EnterMap = nullptr;
static tMapEnterExit Original_ExitMap = nullptr;
static tMapUpdateSector Original_UpdateSecterList = nullptr;
static tGetSectorListPlayer Native_GetSectorListPlayer = nullptr;
static tSendThread Original_SendThread = nullptr;
static tSendLoop Native_SendLoop = nullptr;
static tCalcFrameRate Native_CalcFrameRate = nullptr;
static tSetProcess Original_SetProcess = nullptr;
static tNetEventThread Original_NetEventThread = nullptr;
static tPopRecvMsg Original_PopRecvMsg = nullptr;
static tGetNextYposForServer Original_GetNextYpos = nullptr;
static tGetNextYposForServerFar Original_GetNextYposFar = nullptr;
static tLevelGetFirstYpos Original_LevelGetFirstYpos = nullptr;
static tBspGetFirstYpos Original_BspGetFirstYpos = nullptr;
static tBspCanYouGoThere Original_BspCanYouGoThere = nullptr;
static tBspGetPathFind Original_BspGetPathFind = nullptr;
static tInitCS Original_InitializeCriticalSection = nullptr;
static tCSCtor Original_NetCSCtor = nullptr;
static tCSCtor Original_MyCSCtor = nullptr;
static tSearchAttackTarget Original_SearchAttackTarget = nullptr;
static tPostSystemLoop Original_PostSystemLoop = nullptr;
static tOnLoopGuildSystem Original_OnLoopGuildSystem = nullptr;
static tOtherShapeFn Original_OtherShapeAll = nullptr;
static tOtherShapeFn Original_OtherShapePart = nullptr;
static tGameObjOnLoop Original_GameObjOnLoop = nullptr;
static tResetCirclePlayer Original_ResetCirclePlayer = nullptr;
static tCalcCirclePlayerNum Original_CalcCirclePlayerNum = nullptr;

// Direct native call helpers (unhooked addresses)
static tUpdateSecList Native_UpdateSecList = nullptr;
static tGetUseSectorRange Native_GetUseSectorRange = nullptr;
static tGetLoopTime Native_GetLoopTime = nullptr;
static tIsMapIn Native_IsMapIn = nullptr;
static tGetRectInRadius Native_GetRectInRadius = nullptr;
static tCountingTimer Native_CountingTimer = nullptr;
static tPushCloseNode Native_PushCloseNode = nullptr;
static tNetBufferAddPopPos Native_NetBufferAddPopPos = nullptr;
static tNetBufferGetPopPoint Native_NetBufferGetPopPoint = nullptr;
static tNetBufferInit Native_NetBufferInit = nullptr;
static tNetSocketOnLoop Native_NetSocketOnLoop = nullptr;
static tVoidNetProcFn Native_Receipt = nullptr;
static tVoidNetProcFn Native_CheckWaitKey = nullptr;
static tVoidNetProcFn Native_ForceCloseLoop = nullptr;
static tVoidNetProcFn Native_ResponSpeedHack = nullptr;
static tVoidNetProcFn Native_CheckSHDelay = nullptr;
static tVoidNetProcFn Native_CheckKeyDelay = nullptr;
static tVoidNetProcFn Native_CheckRecvBreak = nullptr;
static tVoidNetProcFn Native_CompleteAsync = nullptr;
static tNetProcIdxFn Native_CheckSend = nullptr;
static tInternalPacketProc Native_InternalPkt = nullptr;
static tGuildIsFill Native_GuildIsFill = nullptr;
static tGuildLoop Native_GuildLoop = nullptr;
static tLogWrite Native_LogWrite = nullptr;
static tGetAttackPivot Native_GetAttackPivot = nullptr;
static tIsInstalled Native_IsInstalled = nullptr;
static tGetLastCriTicket Native_GetLastCriTicket = nullptr;
static tAuthMiningTicket Native_AuthMiningTicket = nullptr;
static tGetRaceCode Native_GetRaceCode = nullptr;
static tIsReleaseMode Native_IsReleaseMode = nullptr;
static tGetStealth Native_GetStealth = nullptr;
static tIsInBBox Native_IsInBBox = nullptr;
static tExitAccountComplete Native_ExitAccountComplete = nullptr;

// ---------------------------------------------------------------------------
// Configuration Loading (3-Tier Lua)
// ---------------------------------------------------------------------------
static void ReadBoolField(lua_State *L, const char *key, bool &outVal) {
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
  const int top = lua_gettop(L_Main);

  bool modConfigEnabled = false;
  lua_getglobal(L_Main, "ModConfig");
  if (lua_istable(L_Main, -1)) {
    lua_getfield(L_Main, -1, "ZoneEngine");
    if (lua_istable(L_Main, -1)) {
      lua_getfield(L_Main, -1, "mode");
      if (lua_isstring(L_Main, -1)) {
        const char *mode = lua_tostring(L_Main, -1);
        modConfigEnabled = (mode && strcmp(mode, "enable") == 0);
      }
      lua_pop(L_Main, 1);
    } else if (lua_isstring(L_Main, -1)) {
      const char *mode = lua_tostring(L_Main, -1);
      modConfigEnabled = (mode && strcmp(mode, "enable") == 0);
    }
    lua_pop(L_Main, 1);
  }
  lua_pop(L_Main, 1);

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
      ReadBoolField(L_Main, "EnableBatchBroadcast",
                    g_Config.EnableBatchBroadcast);
      ReadBoolField(L_Main, "EnableUnicastAESNI", g_Config.EnableUnicastAESNI);
      ReadBoolField(L_Main, "EnableUserSaveFilter",
                    g_Config.EnableUserSaveFilter);
      ReadBoolField(L_Main, "EnableSpatialMirror",
                    g_Config.EnableSpatialMirror);
      ReadBoolField(L_Main, "EnableActiveSendLoop",
                    g_Config.EnableActiveSendLoop);
      ReadBoolField(L_Main, "EnableBspHeightCache",
                    g_Config.EnableBspHeightCache);
      ReadBoolField(L_Main, "SpatialParityAudit", g_Config.SpatialParityAudit);

      lua_getfield(L_Main, -1, "StatsIntervalSeconds");
      if (lua_isnumber(L_Main, -1)) {
        g_Config.StatsIntervalSeconds =
            static_cast<int>(lua_tointeger(L_Main, -1));
      }
      lua_pop(L_Main, 1);
    }
  }

  lua_settop(L_Main, top);
}

// ---------------------------------------------------------------------------
// 1. OS Tuning, SpinCount=4000 CriticalSection, & CMainThread-Only P-Core Pin
// ---------------------------------------------------------------------------
static void WINAPI Detour_InitializeCriticalSection(LPCRITICAL_SECTION lpCS) {
  InitializeCriticalSectionAndSpinCount(lpCS, 4000);
}

static void __fastcall Detour_CNetCriticalSection_Ctor(void *pThis) {
  if (pThis) {
    InitializeCriticalSectionAndSpinCount(
        reinterpret_cast<LPCRITICAL_SECTION>(pThis), 4000);
  }
}

static void __fastcall Detour_CMyCriticalSection_Ctor(void *pThis) {
  if (Original_MyCSCtor) {
    Original_MyCSCtor(pThis);
  }
  if (pThis) {
    SetCriticalSectionSpinCount(
        reinterpret_cast<LPCRITICAL_SECTION>(static_cast<uint8_t *>(pThis) + 8),
        4000);
  }
}

static std::once_flag g_MainThreadPinOnce;

static void PinCurrentMainThreadToPCore() {
  DWORD_PTR procMask = 0, sysMask = 0;
  if (GetProcessAffinityMask(GetCurrentProcess(), &procMask, &sysMask) &&
      procMask != 0) {
    // Prefer Core 2 (1ULL << 2) on multi-core CPUs, else highest available bit in procMask
    DWORD_PTR targetMask = (procMask & (1ULL << 2)) ? (1ULL << 2) : 0;
    if (targetMask == 0) {
      unsigned long bitIdx = 0;
      if (_BitScanForward64(&bitIdx, procMask)) {
        targetMask = (1ULL << bitIdx);
      }
    }
    if (targetMask != 0) {
      SetThreadAffinityMask(GetCurrentThread(), targetMask);
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    }
  }
}

// ---------------------------------------------------------------------------
// 2. Startup Cryptographic Parity Self-Test (Native VCAES vs Rust AES-NI)
// ---------------------------------------------------------------------------
static bool ValidateAesNiParity(void *pNetProcess) {
  if (!pNetProcess) {
    return false;
  }

  void *pCryptor = *reinterpret_cast<void **>(
      static_cast<uint8_t *>(pNetProcess) + OFF_CNetProcess_CryptorPtr);
  if (!pCryptor) {
    return false;
  }

  uintptr_t *vtable = *reinterpret_cast<uintptr_t **>(pCryptor);
  if (!vtable || !vtable[1]) {
    return false;
  }
  auto fnNativeEncrypt = reinterpret_cast<tVcaesEncrypt>(vtable[1]);
  const uint8_t *aesKeyPtr = static_cast<const uint8_t *>(pCryptor) + 8;

  static const uint32_t kTestLengths[] = {1, 4, 11, 12, 13, 15, 16, 17, 32, 257};
  uint8_t plainBuf[300];
  uint8_t nativeOut[320];
  uint8_t rustOut[320];

  for (uint32_t i = 0; i < sizeof(plainBuf); ++i) {
    plainBuf[i] = static_cast<uint8_t>((i * 41 + 7) & 0xFF);
  }

  for (uint32_t len : kTestLengths) {
    memset(nativeOut, 0xAA, sizeof(nativeOut));
    memset(rustOut, 0x55, sizeof(rustOut));

    uint8_t *natRes =
        fnNativeEncrypt(pCryptor, plainBuf, len, nativeOut, sizeof(nativeOut));
    int32_t rustLen = synaptix_engine_self_test_encrypt(
        aesKeyPtr, plainBuf, len, rustOut, sizeof(rustOut));

    const uint32_t rem = len & 15u;
    const uint32_t expectedLen = len + (rem == 0 ? 0 : 16u - rem);

    if (!natRes || rustLen != static_cast<int32_t>(expectedLen) ||
        memcmp(nativeOut, rustOut, expectedLen) != 0) {
      char msg[192];
      sprintf_s(msg,
                "[ZoneEngine][CRITICAL] AES-NI parity mismatch at len=%u "
                "(rustLen=%d); keeping native VCAES.",
                len, rustLen);
      SynaptixLog(msg);
      return false;
    }
  }

  return true;
}

// ---------------------------------------------------------------------------
// 3. Per-Map Live Count, Occupancy Epoch & Active Player Tracking
// ---------------------------------------------------------------------------
struct MapSlotState {
  std::atomic<uintptr_t> mapPtr{0};
  std::atomic<int32_t> playerCount{0};
  std::atomic<uint64_t> occupancyEpoch{1};
};
constexpr size_t MAX_TRACKED_MAPS = 64;
static MapSlotState g_MapStates[MAX_TRACKED_MAPS];

static MapSlotState *FindOrAllocMapState(void *pMap) {
  const uintptr_t key = reinterpret_cast<uintptr_t>(pMap);
  if (!key) {
    return nullptr;
  }
  for (size_t i = 0; i < MAX_TRACKED_MAPS; ++i) {
    if (g_MapStates[i].mapPtr.load(std::memory_order_acquire) == key) {
      return &g_MapStates[i];
    }
  }
  for (size_t i = 0; i < MAX_TRACKED_MAPS; ++i) {
    uintptr_t expected = 0;
    if (g_MapStates[i].mapPtr.compare_exchange_strong(expected, key,
                                                      std::memory_order_acq_rel)) {
      return &g_MapStates[i];
    }
    if (expected == key) {
      return &g_MapStates[i];
    }
  }
  return nullptr;
}

static inline uint64_t GetMapOccupancyEpoch(void *pMap) {
  if (auto *st = FindOrAllocMapState(pMap)) {
    return st->occupancyEpoch.load(std::memory_order_acquire);
  }
  return 0;
}

static inline int32_t GetMapPlayerCount(void *pMap) {
  if (auto *st = FindOrAllocMapState(pMap)) {
    return st->playerCount.load(std::memory_order_acquire);
  }
  return 1;
}

static inline int32_t GetGlobalLivePlayerCount() {
  if (!g_BaseExe) {
    return 0;
  }
  return *reinterpret_cast<const volatile int32_t *>(g_BaseExe +
                                                     RVA::g_Player_s_nLiveNum);
}

static SynaptixPlayerBitset g_OnlinePlayersBitset{};

// ---------------------------------------------------------------------------
// 4. Sharded Non-Freezing SendWorkers & Atomic dirtySendBits[40] (ZS.1/ZS.6/ZS.11)
// ---------------------------------------------------------------------------
static std::atomic<uint64_t> g_DirtySendBits[SYNAPTIX_BITSET_WORDS];
static HANDLE g_SendShardEvents[SEND_SHARDS] = {};
static std::thread g_SendShardThreads[SEND_SHARDS];
static std::atomic<bool> g_SendWorkersRunning{false};
static void *g_ClientNetProcess = nullptr;

static inline void MarkSendDirty(uint32_t sockIdx) {
  if (sockIdx >= MAX_PLAYERS) {
    return;
  }
  const uint32_t word = sockIdx >> 6;
  const uint64_t bit = 1ULL << (sockIdx & 63u);
  const uint64_t prev =
      g_DirtySendBits[word].fetch_or(bit, std::memory_order_release);
  if ((prev & bit) == 0 && g_SendWorkersRunning.load(std::memory_order_acquire)) {
    HANDLE evt = g_SendShardEvents[sockIdx & (SEND_SHARDS - 1u)];
    if (evt) {
      SetEvent(evt);
    }
  }
}

static inline void MarkSendDirtyBatch(const uint16_t *indices, uint32_t count) {
  uint32_t shardMask = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint16_t idx = indices[i];
    if (idx < MAX_PLAYERS) {
      g_DirtySendBits[idx >> 6].fetch_or(1ULL << (idx & 63u),
                                         std::memory_order_release);
      shardMask |= (1u << (idx & (SEND_SHARDS - 1u)));
    }
  }
  if (shardMask && g_SendWorkersRunning.load(std::memory_order_acquire)) {
    for (uint32_t s = 0; s < SEND_SHARDS; ++s) {
      if ((shardMask & (1u << s)) && g_SendShardEvents[s]) {
        SetEvent(g_SendShardEvents[s]);
      }
    }
  }
}

static void SendSocketDirectShard(uint8_t *pProcess, uint32_t sockIdx,
                                  char *scratchBuf, size_t scratchCap) {
  if (!pProcess || sockIdx >= MAX_PLAYERS) {
    return;
  }

  auto *pSockets =
      *reinterpret_cast<uint8_t **>(pProcess + OFF_CNetProcess_NetSocketArr);
  auto *pSendBuf =
      *reinterpret_cast<uint8_t **>(pProcess + OFF_CNetProcess_SendBufArr);
  if (!pSockets || !pSendBuf) {
    return;
  }

  uint8_t *pSocket = pSockets + static_cast<size_t>(sockIdx) * OFF_Socket_Stride;
  if (*(pSocket + OFF_Socket_Accept) == 0) {
    return;
  }

  const uint32_t now = timeGetTime();
  volatile uint8_t *pSendable = pSocket + OFF_Socket_Sendable;
  if (*pSendable == 0) {
    const uint32_t blockTime =
        *reinterpret_cast<const uint32_t *>(pSocket + OFF_Socket_SendBlockTime);
    if (now - blockTime < WOULDBLOCK_RETRY_MS) {
      // Keep dirty bit set so shard retries after 2 ms (replaces 1,000 ms freeze!)
      g_DirtySendBits[sockIdx >> 6].fetch_or(1ULL << (sockIdx & 63u),
                                             std::memory_order_release);
      return;
    }
    *pSendable = 1;
  }

  SOCKET sock = *reinterpret_cast<SOCKET *>(pSocket + OFF_Socket_Handle);
  if (sock == INVALID_SOCKET) {
    return;
  }

  uint8_t *pNB = pSendBuf + static_cast<size_t>(sockIdx) * OFF_NB_Stride;
  auto *csPop = reinterpret_cast<LPCRITICAL_SECTION>(pNB + OFF_NB_CsPop);
  auto *csPush = reinterpret_cast<LPCRITICAL_SECTION>(pNB + OFF_NB_CsPush);

  // Drain up to 4 contiguous slices per pass for high-throughput war bursts
  for (int burst = 0; burst < 4 && *pSendable != 0; ++burst) {
    EnterCriticalSection(csPop);
    EnterCriticalSection(csPush);
    const int32_t maxSz =
        static_cast<int32_t>(*reinterpret_cast<uint32_t *>(pNB + OFF_NB_MaxSize));
    const int32_t popRot = *reinterpret_cast<int32_t *>(pNB + OFF_NB_PopRot);
    const int32_t popPnt = *reinterpret_cast<int32_t *>(pNB + OFF_NB_PopPnt);
    const int32_t pushRot = *reinterpret_cast<int32_t *>(pNB + OFF_NB_PushRot);
    const int32_t pushPnt = *reinterpret_cast<int32_t *>(pNB + OFF_NB_PushPnt);
    char *mainBuf = *reinterpret_cast<char **>(pNB + OFF_NB_MainBuf);
    const int32_t leftLoad = pushPnt - popPnt + maxSz * (pushRot - popRot);
    LeaveCriticalSection(csPush);
    LeaveCriticalSection(csPop);

    if (leftLoad <= 0 || !mainBuf || maxSz <= 0) {
      break;
    }

    int32_t chunkLen = leftLoad;
    if (chunkLen > static_cast<int32_t>(scratchCap)) {
      chunkLen = static_cast<int32_t>(scratchCap);
    }

    const char *sendPtr = nullptr;
    if (popPnt + chunkLen <= maxSz) {
      sendPtr = mainBuf + popPnt;
    } else {
      const int32_t firstPart = maxSz - popPnt;
      if (firstPart < 0 || firstPart > chunkLen) {
        break;
      }
      memcpy(scratchBuf, mainBuf + popPnt, static_cast<size_t>(firstPart));
      memcpy(scratchBuf + firstPart, mainBuf,
             static_cast<size_t>(chunkLen - firstPart));
      sendPtr = scratchBuf;
    }

    const int sent = ::send(sock, sendPtr, chunkLen, 0);
    if (sent > 0) {
      if (Native_NetBufferAddPopPos) {
        Native_NetBufferAddPopPos(pNB, static_cast<uint32_t>(sent));
      } else {
        EnterCriticalSection(csPop);
        const uint32_t newPos = static_cast<uint32_t>(popPnt + sent);
        if (newPos < static_cast<uint32_t>(maxSz)) {
          *reinterpret_cast<int32_t *>(pNB + OFF_NB_PopPnt) =
              static_cast<int32_t>(newPos);
        } else {
          *reinterpret_cast<int32_t *>(pNB + OFF_NB_PopPnt) =
              static_cast<int32_t>(newPos % static_cast<uint32_t>(maxSz));
          ++(*reinterpret_cast<int32_t *>(pNB + OFF_NB_PopRot));
        }
        LeaveCriticalSection(csPop);
      }

      if (sent < leftLoad) {
        // More bytes queued; keep dirty bit set for next pass or remaining bursts
        g_DirtySendBits[sockIdx >> 6].fetch_or(1ULL << (sockIdx & 63u),
                                               std::memory_order_release);
      }
    } else {
      const int err = WSAGetLastError();
      if (err == WSAEWOULDBLOCK) {
        *pSendable = 0;
        *reinterpret_cast<uint32_t *>(pSocket + OFF_Socket_SendBlockTime) =
            timeGetTime();
        g_DirtySendBits[sockIdx >> 6].fetch_or(1ULL << (sockIdx & 63u),
                                               std::memory_order_release);
      } else if (Native_PushCloseNode) {
        Native_PushCloseNode(pProcess, static_cast<int>(sockIdx));
      }
      break;
    }
  }
}

static void SendShardWorkerLoop(uint32_t shardId) {
  std::vector<char> scratch(65536);
  uint32_t sweepCounter = 0;

  while (g_SendWorkersRunning.load(std::memory_order_acquire)) {
    auto *pProcess = static_cast<uint8_t *>(g_ClientNetProcess);
    if (!pProcess) {
      WaitForSingleObject(g_SendShardEvents[shardId], 5);
      continue;
    }

    if (shardId == 0 && Native_CalcFrameRate) {
      Native_CalcFrameRate(pProcess + OFF_CNetProcess_FpsSend);
    }

    const uint16_t maxSock = (std::min)(
        static_cast<uint16_t>(MAX_PLAYERS),
        *reinterpret_cast<const uint16_t *>(pProcess + OFF_CNetProcess_SocketMax));

    bool processedAny = false;
    for (uint32_t w = 0; w < SYNAPTIX_BITSET_WORDS; ++w) {
      uint64_t wordBits = g_DirtySendBits[w].load(std::memory_order_acquire);
      while (wordBits != 0) {
        unsigned long bit = 0;
        _BitScanForward64(&bit, wordBits);
        const uint64_t mask = (1ULL << bit);
        wordBits &= ~mask;

        const uint32_t sockIdx = (w << 6) + static_cast<uint32_t>(bit);
        if (sockIdx >= maxSock) {
          g_DirtySendBits[w].fetch_and(~mask, std::memory_order_acq_rel);
          continue;
        }
        if ((sockIdx & (SEND_SHARDS - 1u)) != shardId) {
          continue;
        }

        // Claim this bit for our shard
        g_DirtySendBits[w].fetch_and(~mask, std::memory_order_acq_rel);
        SendSocketDirectShard(pProcess, sockIdx, scratch.data(), scratch.size());
        processedAny = true;
      }
    }

    // Periodic safety sweep (every ~10 ms) for any non-hooked writers or 2ms unblocks
    if (!processedAny || (++sweepCounter & 7u) == 0) {
      auto *pSockets =
          *reinterpret_cast<uint8_t **>(pProcess + OFF_CNetProcess_NetSocketArr);
      auto *pSendBuf =
          *reinterpret_cast<uint8_t **>(pProcess + OFF_CNetProcess_SendBufArr);
      if (pSockets && pSendBuf) {
        for (uint32_t i = shardId; i < maxSock; i += SEND_SHARDS) {
          uint8_t *pSocket = pSockets + static_cast<size_t>(i) * OFF_Socket_Stride;
          if (*(pSocket + OFF_Socket_Accept) == 0) {
            continue;
          }
          uint8_t *pNB = pSendBuf + static_cast<size_t>(i) * OFF_NB_Stride;
          const uint64_t popPair =
              *reinterpret_cast<const volatile uint64_t *>(pNB + OFF_NB_PopRot);
          const uint64_t pushPair =
              *reinterpret_cast<const volatile uint64_t *>(pNB + OFF_NB_PushRot);
          if (popPair != pushPair) {
            SendSocketDirectShard(pProcess, i, scratch.data(), scratch.size());
            processedAny = true;
          }
        }
      }
    }

    if (!processedAny) {
      WaitForSingleObject(g_SendShardEvents[shardId], 2);
    }
  }
}

static void StartShardedSendWorkers(void *pClientNetProc) {
  if (!pClientNetProc || g_SendWorkersRunning.load(std::memory_order_acquire)) {
    return;
  }

  g_ClientNetProcess = pClientNetProc;
  for (uint32_t w = 0; w < SYNAPTIX_BITSET_WORDS; ++w) {
    g_DirtySendBits[w].store(0, std::memory_order_relaxed);
  }
  for (uint32_t s = 0; s < SEND_SHARDS; ++s) {
    if (!g_SendShardEvents[s]) {
      g_SendShardEvents[s] = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    }
  }

  g_SendWorkersRunning.store(true, std::memory_order_release);
  for (uint32_t s = 0; s < SEND_SHARDS; ++s) {
    g_SendShardThreads[s] = std::thread(SendShardWorkerLoop, s);
  }

  // Gracefully stop the single native ClientLine SendThread so only our 4 shards drive WSASend/send
  auto *pbStart = reinterpret_cast<volatile int *>(
      static_cast<uint8_t *>(pClientNetProc) + OFF_CNetProcess_PmSendThread);
  *pbStart = 0;
}

static void StopShardedSendWorkers() {
  if (!g_SendWorkersRunning.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  for (uint32_t s = 0; s < SEND_SHARDS; ++s) {
    if (g_SendShardEvents[s]) {
      SetEvent(g_SendShardEvents[s]);
    }
  }
  for (uint32_t s = 0; s < SEND_SHARDS; ++s) {
    if (g_SendShardThreads[s].joinable()) {
      g_SendShardThreads[s].join();
    }
    if (g_SendShardEvents[s]) {
      CloseHandle(g_SendShardEvents[s]);
      g_SendShardEvents[s] = nullptr;
    }
  }
}

static void UpgradeClientLineBuffers(void *pClientNetProc) {
  if (!pClientNetProc) {
    return;
  }

  auto *base = static_cast<uint8_t *>(pClientNetProc);
  *reinterpret_cast<uint32_t *>(base + OFF_CNetProcess_SendBufSize) =
      CLIENT_RING_512KB;
  *reinterpret_cast<uint32_t *>(base + OFF_CNetProcess_SendSafeSize) =
      CLIENT_SAFE_256KB;

  const uint16_t maxSock =
      *reinterpret_cast<const uint16_t *>(base + OFF_CNetProcess_SocketMax);
  auto *pSendBuf =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_SendBufArr);
  if (!pSendBuf) {
    return;
  }

  char *newTempBuf = new (std::nothrow) char[CLIENT_RING_512KB];
  if (newTempBuf) {
    *reinterpret_cast<char **>(base + OFF_CNetProcess_TempSendBuf) = newTempBuf;
  }

  for (uint16_t i = 0; i < maxSock; ++i) {
    uint8_t *pNB = pSendBuf + static_cast<size_t>(i) * OFF_NB_Stride;
    auto *csPush = reinterpret_cast<LPCRITICAL_SECTION>(pNB + OFF_NB_CsPush);
    auto *csPop = reinterpret_cast<LPCRITICAL_SECTION>(pNB + OFF_NB_CsPop);
    EnterCriticalSection(csPop);
    EnterCriticalSection(csPush);

    const uint32_t curMax = *reinterpret_cast<uint32_t *>(pNB + OFF_NB_MaxSize);
    const uint64_t popPair = *reinterpret_cast<uint64_t *>(pNB + OFF_NB_PopRot);
    const uint64_t pushPair = *reinterpret_cast<uint64_t *>(pNB + OFF_NB_PushRot);

    if (curMax < CLIENT_RING_512KB && popPair == pushPair) {
      char *newMain = new (std::nothrow) char[CLIENT_RING_512KB * 2u];
      if (newMain) {
        *reinterpret_cast<uint32_t *>(pNB + OFF_NB_MaxSize) = CLIENT_RING_512KB;
        *reinterpret_cast<uint32_t *>(pNB + OFF_NB_EtrSize) = CLIENT_RING_512KB;
        *reinterpret_cast<char **>(pNB + OFF_NB_MainBuf) = newMain;
        if (newTempBuf) {
          *reinterpret_cast<char **>(pNB + OFF_NB_TempBuf) = newTempBuf;
        }
        *reinterpret_cast<int32_t *>(pNB + OFF_NB_PopRot) = 0;
        *reinterpret_cast<int32_t *>(pNB + OFF_NB_PopPnt) = 0;
        *reinterpret_cast<int32_t *>(pNB + OFF_NB_PushRot) = 0;
        *reinterpret_cast<int32_t *>(pNB + OFF_NB_PushPnt) = 0;
      }
    }

    LeaveCriticalSection(csPush);
    LeaveCriticalSection(csPop);
  }
}

static bool __fastcall Detour_CNetProcess_SetProcess(void *pNetProc, int nIndex,
                                                     void *pTypeParam,
                                                     void *pNetwork) {
  if (nIndex == 0 && pTypeParam != nullptr) {
    auto *tp = static_cast<uint8_t *>(pTypeParam);
    *reinterpret_cast<uint32_t *>(tp + RVA::OFF_NET_TP_SEND_BUF_SIZE) =
        CLIENT_RING_512KB;
    *reinterpret_cast<uint32_t *>(tp + RVA::OFF_NET_TP_SEND_SAFE_SIZE) =
        CLIENT_SAFE_256KB;
  }
  return Original_SetProcess
             ? Original_SetProcess(pNetProc, nIndex, pTypeParam, pNetwork)
             : false;
}

// Fallback SendThread detour for secondary lines (AccountLine/WebLine/BillingLine)
// or if sharded workers are disabled: replaces 1,000 ms (0x3E8) freeze with 2 ms backoff.
static void __fastcall Detour_SendThread(void *pv) {
  if (!pv) {
    return;
  }
  auto *pbStart = static_cast<volatile int *>(pv);
  auto *pProcess =
      *reinterpret_cast<uint8_t **>(static_cast<uint8_t *>(pv) + 8);
  if (!pProcess || !Native_SendLoop || !Native_CalcFrameRate) {
    if (Original_SendThread) {
      Original_SendThread(pv);
    }
    return;
  }

  auto *pSockets =
      *reinterpret_cast<uint8_t **>(pProcess + OFF_CNetProcess_NetSocketArr);
  auto *pSendBuf =
      *reinterpret_cast<uint8_t **>(pProcess + OFF_CNetProcess_SendBufArr);
  int nSleepTimer = 0;

  while (*pbStart) {
    Native_CalcFrameRate(pProcess + OFF_CNetProcess_FpsSend);
    const uint32_t dwCurTime = timeGetTime();
    const uint16_t maxSock =
        *reinterpret_cast<uint16_t *>(pProcess + OFF_CNetProcess_SocketMax);
    const uint8_t sleepLim = *(pProcess + OFF_CNetProcess_SendSleep);
    uint32_t sentBurst = 0;

    for (uint32_t i = 0; i < maxSock; ++i) {
      uint8_t *pSocket = pSockets + static_cast<size_t>(i) * OFF_Socket_Stride;
      if (*(pSocket + OFF_Socket_Accept) == 0) {
        continue;
      }
      if (*(pSocket + OFF_Socket_Sendable) == 0) {
        const uint32_t blockTime = *reinterpret_cast<uint32_t *>(
            pSocket + OFF_Socket_SendBlockTime);
        if (dwCurTime - blockTime < WOULDBLOCK_RETRY_MS) {
          continue;
        }
        *(pSocket + OFF_Socket_Sendable) = 1;
      }

      uint8_t *pNB = pSendBuf + static_cast<size_t>(i) * OFF_NB_Stride;
      const uint64_t popPair =
          *reinterpret_cast<volatile uint64_t *>(pNB + OFF_NB_PopRot);
      const uint64_t pushPair =
          *reinterpret_cast<volatile uint64_t *>(pNB + OFF_NB_PushRot);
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

  if (Original_SendThread) {
    Original_SendThread(pv);
  }
}

// NetEventThread (0x3C9D20): Round-robin cursor eliminating lowest-index starvation
// + FD_WRITE immediate recovery & SendWorker wakeup.
static void __fastcall Detour_CNetProcess_NetEventThread(void *pv) {
  if (!pv) {
    return;
  }
  auto *pbStart = static_cast<volatile int *>(pv);
  auto *pProcess =
      *reinterpret_cast<uint8_t **>(static_cast<uint8_t *>(pv) + 8);
  const int groupIdx =
      *reinterpret_cast<int *>(static_cast<uint8_t *>(pv) + 16);

  if (!pProcess || groupIdx < 0) {
    if (Original_NetEventThread) {
      Original_NetEventThread(pv);
    }
    return;
  }

  uint8_t *pNetSock = pProcess + 8;
  auto **pAllEvents = *reinterpret_cast<WSAEVENT **>(pNetSock + 0x20);
  auto *m_Socket = *reinterpret_cast<uint8_t **>(pNetSock + 0x18);
  const uint16_t maxSock =
      *reinterpret_cast<uint16_t *>(pProcess + OFF_CNetProcess_SocketMax);

  if (!pAllEvents || !m_Socket) {
    if (Original_NetEventThread) {
      Original_NetEventThread(pv);
    }
    return;
  }

  WSAEVENT *pEvent = &pAllEvents[64 * groupIdx];
  int nEventNum = 64;
  if ((groupIdx * 64) + 64 > static_cast<int>(maxSock)) {
    nEventNum = static_cast<int>(maxSock & 0x3F);
  }
  if (nEventNum <= 0) {
    return;
  }

  auto *listAccept =
      reinterpret_cast<void *>(pProcess + OFF_CNetProcess_ListAcceptEvt);
  auto *listRecv =
      reinterpret_cast<void *>(pProcess + OFF_CNetProcess_ListRecvEvt);
  auto fnPushBack =
      reinterpret_cast<tNetListPushBack>(g_BaseExe + RVA::CNetIndexList_PushBack);

  int rrCursor = 0;
  WSANETWORKEVENTS netEvents{};

  while (*pbStart && !g_ShuttingDown.load(std::memory_order_acquire)) {
    const DWORD nEvent = WSAWaitForMultipleEvents(
        static_cast<DWORD>(nEventNum), pEvent, FALSE, 25, FALSE);
    if (nEvent == WSA_WAIT_FAILED) {
      Sleep(1);
      continue;
    }
    if (nEvent == WSA_WAIT_TIMEOUT) {
      continue;
    }
    if (nEvent >= static_cast<DWORD>(nEventNum)) {
      continue;
    }

    // Drain ready events starting at rrCursor to eliminate lowest-index starvation
    for (int offset = 0; offset < nEventNum; ++offset) {
      const int localIdx = (rrCursor + offset) % nEventNum;
      const int sockIdx = (groupIdx * 64) + localIdx;
      uint8_t *pSock = m_Socket + static_cast<size_t>(sockIdx) * OFF_Socket_Stride;
      SOCKET s = *reinterpret_cast<SOCKET *>(pSock + OFF_Socket_Handle);
      if (s == INVALID_SOCKET) {
        continue;
      }

      if (WSAEnumNetworkEvents(s, pEvent[localIdx], &netEvents) == SOCKET_ERROR) {
        continue;
      }
      if (netEvents.lNetworkEvents == 0) {
        continue;
      }

      if ((netEvents.lNetworkEvents & FD_WRITE) &&
          netEvents.iErrorCode[FD_WRITE_BIT] == 0) {
        *(pSock + OFF_Socket_Sendable) = 1;
        MarkSendDirty(static_cast<uint32_t>(sockIdx));
      }
      if ((netEvents.lNetworkEvents & FD_ACCEPT) &&
          netEvents.iErrorCode[FD_ACCEPT_BIT] == 0) {
        if (fnPushBack && listAccept) {
          fnPushBack(listAccept, static_cast<uint32_t>(sockIdx));
        }
      }
      if ((netEvents.lNetworkEvents & FD_READ) &&
          netEvents.iErrorCode[FD_READ_BIT] == 0) {
        if (fnPushBack && listRecv) {
          fnPushBack(listRecv, static_cast<uint32_t>(sockIdx));
        }
      }
      if ((netEvents.lNetworkEvents & FD_CLOSE) &&
          netEvents.iErrorCode[FD_CLOSE_BIT] == 0) {
        if (Native_PushCloseNode) {
          Native_PushCloseNode(pProcess, sockIdx);
        }
      }
      ResetEvent(pEvent[localIdx]);
    }
    rrCursor = (rrCursor + 1) % nEventNum;
  }
}

// _PopRecvMsg (0x3CA2A0): Acquires m_csRecv[wSocketIndex] around ring-buffer read
// (matching RecvThread's m_csRecv -> m_csPop -> m_csPush lock order) + 15,000 ms bMiss timeout.
static void __fastcall Detour_CNetProcess_PopRecvMsg(void *pNetProc,
                                                     uint16_t wSocketIndex) {
  if (!pNetProc || !Native_NetBufferGetPopPoint || !Native_NetBufferAddPopPos) {
    if (Original_PopRecvMsg) {
      Original_PopRecvMsg(pNetProc, wSocketIndex);
    }
    return;
  }

  auto *base = static_cast<uint8_t *>(pNetProc);
  auto *pSockets =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_NetSocketArr);
  auto *pRecvArr =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_RecvBufArr);
  auto *pCsRecvArr =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_CsRecv);
  if (!pSockets || !pRecvArr || !pCsRecvArr) {
    if (Original_PopRecvMsg) {
      Original_PopRecvMsg(pNetProc, wSocketIndex);
    }
    return;
  }

  uint8_t *pSocket =
      pSockets + static_cast<size_t>(wSocketIndex) * OFF_Socket_Stride;
  uint8_t *pNB = pRecvArr + static_cast<size_t>(wSocketIndex) * OFF_NB_Stride;
  auto *csRecv = reinterpret_cast<LPCRITICAL_SECTION>(
      pCsRecvArr + static_cast<size_t>(wSocketIndex) * OFF_CS_Stride);

  const uint32_t dwCurTime = timeGetTime();
  const uint32_t msgLimit =
      *reinterpret_cast<uint32_t *>(base + OFF_CNetProcess_ProcessMsgLimit);
  void *pCryptor =
      *reinterpret_cast<void **>(base + OFF_CNetProcess_CryptorPtr);
  const bool useCrypt = (pCryptor != nullptr &&
                         *(base + OFF_CNetProcess_UseCrypt) != 0);
  void *pNetwork =
      *reinterpret_cast<void **>(base + OFF_CNetProcess_NetworkPtr);
  const int procIdx = *reinterpret_cast<int *>(base + OFF_CNetProcess_Index);

  bool bMiss = false;
  uint32_t analysisCount = 0;

  while (true) {
    bMiss = false;
    uint16_t wTotalSize = 0;
    uint16_t wBodySize = 0;

    // Acquire memory barrier + m_csRecv guard against RecvThread wraparound memcpy_0
    std::atomic_thread_fence(std::memory_order_acquire);
    EnterCriticalSection(csRecv);
    char *pMsg = Native_NetBufferGetPopPoint(pNB, &bMiss, &wTotalSize,
                                             &wBodySize, useCrypt);
    if (!pMsg) {
      LeaveCriticalSection(csRecv);
      break;
    }

    *reinterpret_cast<uint32_t *>(pSocket + OFF_Socket_RecvPopMissTime) = 0;

    char *pMsgReal = pMsg;
    if (useCrypt) {
      const uint32_t encSize =
          static_cast<uint32_t>(wBodySize) - static_cast<uint8_t>(pMsg[2]);
      char *decryptBuf =
          *reinterpret_cast<char **>(base + OFF_CNetProcess_DecryptorBuf);
      auto **vtbl = *reinterpret_cast<void ***>(pCryptor);
      auto fnDecrypt = reinterpret_cast<tVcaesDecrypt>(vtbl[2]);
      if (!decryptBuf ||
          !fnDecrypt(pCryptor, reinterpret_cast<const uint8_t *>(pMsg) + 3,
                     encSize, reinterpret_cast<uint8_t *>(decryptBuf),
                     20000u)) {
        LeaveCriticalSection(csRecv);
        if (Native_PushCloseNode) {
          Native_PushCloseNode(pNetProc, wSocketIndex);
        }
        if (Native_LogWrite) {
          Native_LogWrite(base + OFF_CNetProcess_LogFile2,
                          "Socket(%d): Cryptor->Decrypt : Ret NULL, EncSize(%d)",
                          wSocketIndex, static_cast<int>(encSize));
        }
        return;
      }
      pMsgReal = decryptBuf;
    }

    // Advance pop position and release m_csRecv BEFORE dispatching into game logic
    // (decryptBuf is thread-affine to CMainThread; for non-crypt copy to stack)
    char stackPlain[20000];
    if (!useCrypt) {
      const size_t copyLen =
          (wTotalSize <= sizeof(stackPlain)) ? wTotalSize : sizeof(stackPlain);
      memcpy(stackPlain, pMsg, copyLen);
      pMsgReal = stackPlain;
    }
    Native_NetBufferAddPopPos(pNB, wTotalSize);
    LeaveCriticalSection(csRecv);

    uint8_t *pHeaderBytes = reinterpret_cast<uint8_t *>(pMsgReal);
    char *pBody = pMsgReal + 4;

    if (*(pSocket + OFF_Socket_EnterCheck) == 0 && pNetwork) {
      auto **netVtbl = *reinterpret_cast<void ***>(pNetwork);
      using tExpulsion = bool(__fastcall *)(void *, int, uint32_t, uint8_t, void *);
      auto fnExpel = reinterpret_cast<tExpulsion>(netVtbl[5]); // vtable[5] = 0x28
      if (fnExpel(pNetwork, procIdx, wSocketIndex, 1, pHeaderBytes)) {
        return;
      }
    }

    bool procOk = true;
    if (pHeaderBytes[2] <= 0x64u) {
      if (pNetwork) {
        auto **netVtbl = *reinterpret_cast<void ***>(pNetwork);
        using tDataAnalysis =
            bool(__fastcall *)(void *, int, uint32_t, void *, char *);
        auto fnAnalysis = reinterpret_cast<tDataAnalysis>(netVtbl[2]); // 0x10
        procOk = fnAnalysis(pNetwork, procIdx, wSocketIndex, pHeaderBytes, pBody);
      }
    } else if (Native_InternalPkt) {
      procOk = Native_InternalPkt(pNetProc, wSocketIndex, pHeaderBytes, pBody);
    }

    if (!procOk) {
      if (*reinterpret_cast<int32_t *>(base + OFF_CNetProcess_OddMsgWriteLog) !=
          0) {
        ++(*reinterpret_cast<int32_t *>(base + OFF_CNetProcess_OddMsgNum));
        IN_ADDR addr{};
        addr.S_un.S_addr =
            *reinterpret_cast<uint32_t *>(pSocket + OFF_Socket_SinAddr);
        const char *ipStr = inet_ntoa(addr);
        const uint16_t wSize = *reinterpret_cast<uint16_t *>(pHeaderBytes);
        if (Native_LogWrite) {
          Native_LogWrite(base + OFF_CNetProcess_LogFile2,
                          "OddMsg(%d, %d, %d): ID(%s), IP(%s)",
                          static_cast<int>(pHeaderBytes[2]),
                          static_cast<int>(pHeaderBytes[3]),
                          static_cast<int>(wSize),
                          reinterpret_cast<const char *>(pSocket + OFF_Socket_SzID),
                          ipStr ? ipStr : "0.0.0.0");
        }
      }
      if (*reinterpret_cast<int32_t *>(base + OFF_CNetProcess_OddMsgDisconnect) !=
          0) {
        if (Native_PushCloseNode) {
          Native_PushCloseNode(pNetProc, wSocketIndex);
        }
        if (Native_NetBufferInit) {
          EnterCriticalSection(csRecv);
          Native_NetBufferInit(pNB);
          LeaveCriticalSection(csRecv);
        }
        return;
      }
    }

    *reinterpret_cast<uint32_t *>(pSocket + OFF_Socket_LastRecvTime) = dwCurTime;
    if (auto fn = ZoneEngineObservers::g_PostRecvDispatch.load(
            std::memory_order_acquire)) {
      fn(pNetProc, wSocketIndex, wTotalSize);
    }
    if (++analysisCount > msgLimit) {
      return;
    }
  }

  if (bMiss) {
    uint32_t &missTime =
        *reinterpret_cast<uint32_t *>(pSocket + OFF_Socket_RecvPopMissTime);
    if (missTime != 0) {
      // ZS.17: Raised bMiss partial-frame tolerance from 5,000 ms (0x1388) -> 15,000 ms
      if (dwCurTime - missTime > BMISS_TIMEOUT_MS) {
        if (Native_PushCloseNode) {
          Native_PushCloseNode(pNetProc, wSocketIndex);
        }
        if (Native_LogWrite) {
          Native_LogWrite(base + OFF_CNetProcess_LogFile2,
                          "Socket(%d): _PopRecvMsg : bMiss = close",
                          wSocketIndex);
        }
      }
    } else {
      missTime = dwCurTime ? dwCurTime : 1u;
    }
  }
}

// CNetProcess::OnLoop (0x3C98D0) override via SynaptixCore::SetNetLoopOverride (ZS.11)
static void __fastcall ZoneEngine_NetProcessOnLoop(
    void *pNetProc, void(__fastcall *origOnLoop)(void *)) {
  std::call_once(g_MainThreadPinOnce, PinCurrentMainThreadToPCore);

  if (!pNetProc || !Native_NetSocketOnLoop || !Native_Receipt ||
      !Native_CheckWaitKey || !Native_ForceCloseLoop ||
      !Native_ResponSpeedHack || !Native_CheckSHDelay ||
      !Native_CheckKeyDelay || !Native_CheckRecvBreak || !Native_CompleteAsync) {
    if (origOnLoop) {
      origOnLoop(pNetProc);
    }
    return;
  }

  auto *base = static_cast<uint8_t *>(pNetProc);
  *reinterpret_cast<uint32_t *>(base + OFF_CNetProcess_CurTime) = timeGetTime();

  if (auto fn =
          ZoneEngineObservers::g_PreOnLoop.load(std::memory_order_acquire)) {
    fn(pNetProc);
  }

  Native_NetSocketOnLoop(base + 8);
  Native_Receipt(pNetProc);
  Native_CheckWaitKey(pNetProc);
  Native_ForceCloseLoop(pNetProc);
  Native_ResponSpeedHack(pNetProc);
  Native_CheckSHDelay(pNetProc);
  Native_CheckKeyDelay(pNetProc);
  Native_CheckRecvBreak(pNetProc);

  const uint16_t maxSock =
      *reinterpret_cast<const uint16_t *>(base + OFF_CNetProcess_SocketMax);
  auto *pSockets =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_NetSocketArr);
  auto *pRecvArr =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_RecvBufArr);
  const bool realSockCheck =
      (*reinterpret_cast<const int32_t *>(base + OFF_CNetProcess_RealSockCheck) !=
       0);

  if (pSockets && pRecvArr) {
    std::atomic_thread_fence(std::memory_order_acquire);
    for (uint16_t i = 0; i < maxSock; ++i) {
      uint8_t *pSocket = pSockets + static_cast<size_t>(i) * OFF_Socket_Stride;
      if (*(pSocket + OFF_Socket_Accept) == 0) {
        continue;
      }

      // ZS.11: Lock-free peek on recv _NET_BUFFER before entering _PopRecvMsg
      uint8_t *pNB = pRecvArr + static_cast<size_t>(i) * OFF_NB_Stride;
      const uint64_t popPair =
          *reinterpret_cast<const volatile uint64_t *>(pNB + OFF_NB_PopRot);
      const uint64_t pushPair =
          *reinterpret_cast<const volatile uint64_t *>(pNB + OFF_NB_PushRot);
      const uint32_t missTime = *reinterpret_cast<const uint32_t *>(
          pSocket + OFF_Socket_RecvPopMissTime);

      if (popPair != pushPair || missTime != 0) {
        Detour_CNetProcess_PopRecvMsg(pNetProc, i);
      }

      if (realSockCheck && Native_CheckSend) {
        Native_CheckSend(pNetProc, i);
      }
    }
  }

  Native_CompleteAsync(pNetProc);

  if (auto fn =
          ZoneEngineObservers::g_PostOnLoop.load(std::memory_order_acquire)) {
    fn(pNetProc);
  }
}

// ---------------------------------------------------------------------------
// 5. Native Linked-List Collector & CircleReport (ZS.15 / ZS.19)
// ---------------------------------------------------------------------------
static uint32_t CollectNativeSectorRecipients(
    uint8_t *pSelfObj, uint8_t *pMap, uint16_t wLayer, int32_t startX,
    int32_t startY, int32_t endX, int32_t endY, int32_t secW,
    bool hasPassSerial, uint32_t passSerial, bool observerOnly,
    uint16_t *outIndices, uint32_t maxOut) {
  if (!Native_GetSectorListPlayer || !outIndices || maxOut == 0) {
    return 0;
  }

  uint32_t count = 0;
  for (int32_t h = startY; h <= endY; ++h) {
    for (int32_t w = startX; w <= endX; ++w) {
      const uint32_t secNum = static_cast<uint32_t>(secW * h + w);
      auto *pList = static_cast<uint8_t *>(
          Native_GetSectorListPlayer(pMap, wLayer, secNum));
      if (!pList) {
        continue;
      }

      auto *pPoint = *reinterpret_cast<uint8_t **>(pList + 0x10);
      const uint8_t *pTail = pList + 0x20;
      while (pPoint && pPoint != pTail) {
        uint8_t *pObj = *reinterpret_cast<uint8_t **>(pPoint + 0x00);
        pPoint = *reinterpret_cast<uint8_t **>(pPoint + 0x08);
        if (!pObj || pObj == pSelfObj) {
          continue;
        }
        if (hasPassSerial &&
            *reinterpret_cast<uint32_t *>(pObj + OFF_GameObj_Serial) ==
                passSerial) {
          continue;
        }
        if (observerOnly && *(pObj + OFF_Player_UserDgr) == 0) {
          continue;
        }
        if (count < maxOut) {
          outIndices[count++] =
              *reinterpret_cast<uint16_t *>(pObj + OFF_GameObj_Index);
        }
      }
    }
  }
  return count;
}

static bool VerifySpatialParity(const uint16_t *rustList, uint32_t rustCount,
                                const uint16_t *nativeList,
                                uint32_t nativeCount) {
  if (rustCount != nativeCount) {
    return false;
  }
  std::vector<uint16_t> a(rustList, rustList + rustCount);
  std::vector<uint16_t> b(nativeList, nativeList + nativeCount);
  std::sort(a.begin(), a.end());
  std::sort(b.begin(), b.end());
  return a == b;
}

// Per-non-player object bitset mirror for O(1) CircleReport & _ResetCirclePlayer diff
struct ObjectCircleCache {
  void *objPtr = nullptr;
  void *lastMap = nullptr;
  uint64_t lastEpoch = 0;
  uint32_t lastSec = 0xFFFFFFFFu;
  uint32_t lastRefreshMs = 0;
  uint16_t lastLayer = 0;
  bool valid = false;
  SynaptixPlayerBitset bitset{};
};

static std::vector<ObjectCircleCache> g_CircleCaches;
static constexpr size_t CIRCLE_CACHE_BUCKETS = 4096;

static ObjectCircleCache *GetOrInitCircleCache(void *pObj) {
  if (g_CircleCaches.size() != CIRCLE_CACHE_BUCKETS) {
    g_CircleCaches.resize(CIRCLE_CACHE_BUCKETS);
  }
  const uintptr_t addr = reinterpret_cast<uintptr_t>(pObj);
  const size_t start = ((addr >> 4) * 0x9E3779B97F4A7C15ULL) &
                       (CIRCLE_CACHE_BUCKETS - 1u);
  for (size_t probe = 0; probe < 8; ++probe) {
    auto &slot = g_CircleCaches[(start + probe) & (CIRCLE_CACHE_BUCKETS - 1u)];
    if (slot.objPtr == pObj || slot.objPtr == nullptr) {
      if (slot.objPtr == nullptr) {
        slot.objPtr = pObj;
        slot.valid = false;
        synaptix_bitset_reset(&slot.bitset);
      }
      return &slot;
    }
  }
  return nullptr;
}

static void HandleCircleReport(void *pThis, uint8_t *pbyType, char *szMsg,
                               int nMsgSize, bool hasPassSerial,
                               uint32_t passSerial, bool bToOne) {
  void *pNetProc = *reinterpret_cast<void **>(g_BaseExe + RVA::g_NetProcess);
  if (!pThis || !pNetProc || !pbyType || nMsgSize < 0 || nMsgSize > 65535) {
    if (hasPassSerial) {
      if (Original_CircleReport6) {
        Original_CircleReport6(pThis, pbyType, szMsg, nMsgSize, passSerial,
                               bToOne);
      }
    } else if (Original_CircleReport5) {
      Original_CircleReport5(pThis, pbyType, szMsg, nMsgSize, bToOne);
    }
    return;
  }

  auto *obj = static_cast<uint8_t *>(pThis);
  const uint16_t msgLen = static_cast<uint16_t>(nMsgSize);

  uint16_t recipients[MAX_PLAYERS];
  uint32_t recipCount = 0;

  auto *circleList = *reinterpret_cast<uint8_t **>(obj + OFF_GameObj_CircleList);
  if (circleList) {
    ObjectCircleCache *cc = GetOrInitCircleCache(pThis);
    if (cc && cc->valid) {
      recipCount = synaptix_bitset_collect_all(&cc->bitset, recipients, MAX_PLAYERS);
    } else {
      for (uint32_t i = 0; i < MAX_PLAYERS; ++i) {
        if (circleList[i] != 0) {
          recipients[recipCount++] = static_cast<uint16_t>(i);
        }
      }
    }
  } else {
    const uint8_t byKind = *(obj + OFF_GameObj_Kind);
    const uint8_t byID = *(obj + OFF_GameObj_ID);
    const uint16_t wIndex = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
    if (bToOne && byKind == 0 && byID == 0 && wIndex < MAX_PLAYERS) {
      recipients[recipCount++] = wIndex;
    }

    auto *pMap = *reinterpret_cast<uint8_t **>(obj + OFF_GameObj_CurMap);
    const uint32_t dwCurSec = *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_CurSec);
    if (pMap && dwCurSec != 0xFFFFFFFFu) {
      const int32_t secW = *reinterpret_cast<int32_t *>(pMap + OFF_Map_SecInfo + 0x00);
      const int32_t secH = *reinterpret_cast<int32_t *>(pMap + OFF_Map_SecInfo + 0x04);
      const int32_t secNum = *reinterpret_cast<int32_t *>(pMap + OFF_Map_SecInfo + 0x08);
      auto *pSet = *reinterpret_cast<uint8_t **>(pMap + OFF_Map_MapSetPtr);
      const int32_t range =
          pSet ? *reinterpret_cast<int32_t *>(pSet + OFF_MapSet_Radius) : 0;

      if (secW > 0 && secH > 0 && static_cast<int32_t>(dwCurSec) < secNum) {
        const int32_t secX = static_cast<int32_t>(dwCurSec) % secW;
        const int32_t secY = static_cast<int32_t>(dwCurSec) / secW;
        const int32_t startX = (secX - range < 0) ? 0 : (secX - range);
        const int32_t startY = (secY - range < 0) ? 0 : (secY - range);
        const int32_t endX = (secX + range >= secW) ? (secW - 1) : (secX + range);
        const int32_t endY = (secY + range >= secH) ? (secH - 1) : (secY + range);

        const uint16_t wLayer =
            *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_MapLayer);
        const bool observerOnly = (*(obj + OFF_GameObj_Observer) != 0);
        const int32_t selfIdx =
            (byKind == 0 && byID == 0) ? static_cast<int32_t>(wIndex) : -1;

        const uint32_t spaceLeft = MAX_PLAYERS - recipCount;
        if (g_SpatialHooksActive && g_Config.EnableSpatialMirror) {
          uint32_t qCount = synaptix_engine_query_rect_players(
              reinterpret_cast<uintptr_t>(pMap), wLayer, startX, startY, endX,
              endY, secW, selfIdx, hasPassSerial ? passSerial : 0u,
              observerOnly ? 1u : 0u, recipients + recipCount, spaceLeft);

          if (g_Config.SpatialParityAudit) {
            uint16_t nativeRecip[MAX_PLAYERS];
            const uint32_t nCount = CollectNativeSectorRecipients(
                obj, pMap, wLayer, startX, startY, endX, endY, secW,
                hasPassSerial, passSerial, observerOnly, nativeRecip,
                spaceLeft);
            if (!VerifySpatialParity(recipients + recipCount, qCount, nativeRecip,
                                     nCount)) {
              char msg[192];
              sprintf_s(msg,
                        "[ZoneEngine][AUDIT] SpatialParity mismatch: rust=%u "
                        "native=%u map=%p sec=%u -> using native list",
                        qCount, nCount, pMap, dwCurSec);
              SynaptixLog(msg);
              memcpy(recipients + recipCount, nativeRecip,
                     nCount * sizeof(uint16_t));
              qCount = nCount;
            }
          }

          recipCount += qCount;
        } else {
          recipCount += CollectNativeSectorRecipients(
              obj, pMap, wLayer, startX, startY, endX, endY, secW,
              hasPassSerial, passSerial, observerOnly, recipients + recipCount,
              spaceLeft);
        }
      }
    }
  }

  if (recipCount == 0) {
    return;
  }

  if (pNetProc == g_ClientNetProcess && g_Config.EnableBatchBroadcast) {
    uint16_t overflowIndices[MAX_PLAYERS];
    uint32_t overflowCount = 0;
    const int32_t batchRes = synaptix_engine_broadcast_batch(
        pNetProc, pbyType, reinterpret_cast<const uint8_t *>(szMsg), msgLen,
        recipients, recipCount, overflowIndices, &overflowCount);

    if (batchRes >= 0) {
      MarkSendDirtyBatch(recipients, recipCount);
      for (uint32_t i = 0; i < overflowCount; ++i) {
        if (Original_LoadSendMsgRaw) {
          Original_LoadSendMsgRaw(pNetProc, overflowIndices[i], pbyType, szMsg,
                                  msgLen);
        }
      }
      return;
    }
  }

  for (uint32_t i = 0; i < recipCount; ++i) {
    if (Original_LoadSendMsgRaw) {
      Original_LoadSendMsgRaw(pNetProc, recipients[i], pbyType, szMsg, msgLen);
    }
  }
  if (pNetProc == g_ClientNetProcess) {
    MarkSendDirtyBatch(recipients, recipCount);
  }
}

static void __fastcall Detour_CircleReport5(void *pThis, uint8_t *pbyType,
                                            char *szMsg, int nMsgSize,
                                            bool bToOne) {
  HandleCircleReport(pThis, pbyType, szMsg, nMsgSize, false, 0, bToOne);
}

static void __fastcall Detour_CircleReport6(void *pThis, uint8_t *pbyType,
                                            char *szMsg, int nMsgSize,
                                            uint32_t dwPassObjSerial,
                                            bool bToOne) {
  HandleCircleReport(pThis, pbyType, szMsg, nMsgSize, true, dwPassObjSerial,
                     bToOne);
}

static int __fastcall Detour_LoadSendMsgRaw(void *pThis, uint32_t dwClientIndex,
                                            uint8_t *pbyType, char *szMsg,
                                            uint16_t nLen) {
  int32_t res = -1;
  if (pThis == g_ClientNetProcess && g_CryptoVerified &&
      g_Config.EnableUnicastAESNI) {
    res = synaptix_engine_load_send_msg(
        pThis, dwClientIndex, pbyType, reinterpret_cast<const uint8_t *>(szMsg),
        nLen);
  }
  if (res < 0 && Original_LoadSendMsgRaw) {
    res = Original_LoadSendMsgRaw(pThis, dwClientIndex, pbyType, szMsg, nLen);
  }
  if (pThis == g_ClientNetProcess && res > 0) {
    MarkSendDirty(dwClientIndex);
  }
  if (auto fn = ZoneEngineObservers::g_PostLoadSendMsg.load(
          std::memory_order_acquire)) {
    fn(pThis, dwClientIndex, pbyType ? pbyType[0] : 0u,
       pbyType ? pbyType[1] : 0u, reinterpret_cast<const uint8_t *>(szMsg),
       nLen, res);
  }
  return res;
}

// ---------------------------------------------------------------------------
// 6. CGameObject::_ResetCirclePlayer (0x1218E0), CalcCirclePlayerNum (0x1212E0),
//    OnLoop (0x11FD00) (ZS.15, ZS.18, ZS.19)
// ---------------------------------------------------------------------------
static void __fastcall Detour_ResetCirclePlayer(void *pThis) {
  if (!pThis) {
    return;
  }
  auto *obj = static_cast<uint8_t *>(pThis);
  auto *circleList = *reinterpret_cast<uint8_t **>(obj + OFF_GameObj_CircleList);
  // Zero /RTCs stack fill! Players have circleList == nullptr -> instant return.
  if (!circleList) {
    return;
  }

  auto *pMap = *reinterpret_cast<uint8_t **>(obj + OFF_GameObj_CurMap);
  const uint32_t curSec = *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_CurSec);
  if (!pMap || curSec == 0xFFFFFFFFu || !Native_GetRectInRadius) {
    if (Original_ResetCirclePlayer) {
      Original_ResetCirclePlayer(pThis);
    }
    return;
  }

  const uint16_t layer = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_MapLayer);
  const uint64_t mapEpoch = GetMapOccupancyEpoch(pMap);
  const uint32_t now = timeGetTime();

  ObjectCircleCache *cc = GetOrInitCircleCache(pThis);
  if (cc && cc->valid && cc->lastMap == pMap && cc->lastLayer == layer &&
      cc->lastSec == curSec && cc->lastEpoch == mapEpoch &&
      (now - cc->lastRefreshMs) < 500u) {
    return;
  }

  SynaptixPlayerBitset oldBs{};
  if (cc && cc->valid) {
    oldBs = cc->bitset;
  } else {
    synaptix_bitset_reset(&oldBs);
    for (uint32_t i = 0; i < MAX_PLAYERS; ++i) {
      if (circleList[i] != 0) {
        synaptix_bitset_set(&oldBs, static_cast<uint16_t>(i));
      }
    }
  }

  SynaptixPlayerBitset newBs{};
  synaptix_bitset_reset(&newBs);

  const int32_t secW = *reinterpret_cast<int32_t *>(pMap + OFF_Map_SecInfo + 0x00);
  const int32_t secH = *reinterpret_cast<int32_t *>(pMap + OFF_Map_SecInfo + 0x04);
  const int32_t secNum = *reinterpret_cast<int32_t *>(pMap + OFF_Map_SecInfo + 0x08);

  if (secW > 0 && secH > 0 && static_cast<int32_t>(curSec) < secNum) {
    struct NativeRect {
      int nStartx, nStarty, nEndx, nEndy;
    } rect{};
    Native_GetRectInRadius(pMap, &rect, 11, curSec);

    if (g_SpatialHooksActive && g_Config.EnableSpatialMirror) {
      synaptix_engine_query_rect_bitset(
          reinterpret_cast<uintptr_t>(pMap), layer, rect.nStartx, rect.nStarty,
          rect.nEndx, rect.nEndy, secW, -1, 0u, 0u, &newBs);
    } else if (Native_GetSectorListPlayer) {
      for (int h = rect.nStarty; h <= rect.nEndy; ++h) {
        for (int w = rect.nStartx; w <= rect.nEndx; ++w) {
          const uint32_t secNumIdx = static_cast<uint32_t>(secW * h + w);
          auto *pList = static_cast<uint8_t *>(
              Native_GetSectorListPlayer(pMap, layer, secNumIdx));
          if (!pList) {
            continue;
          }
          auto *pPoint = *reinterpret_cast<uint8_t **>(pList + 0x10);
          const uint8_t *pTail = pList + 0x20;
          while (pPoint && pPoint != pTail) {
            uint8_t *pPlayer = *reinterpret_cast<uint8_t **>(pPoint + 0x00);
            pPoint = *reinterpret_cast<uint8_t **>(pPoint + 0x08);
            if (pPlayer) {
              const uint16_t idx =
                  *reinterpret_cast<uint16_t *>(pPlayer + OFF_GameObj_Index);
              if (idx < MAX_PLAYERS) {
                synaptix_bitset_set(&newBs, idx);
              }
            }
          }
        }
      }
    }
  }

  uint16_t entered[MAX_PLAYERS];
  const uint32_t enteredCount =
      synaptix_bitset_diff_entered(&newBs, &oldBs, entered, MAX_PLAYERS);

  if (enteredCount > 0) {
    auto **vtbl = *reinterpret_cast<void ***>(pThis);
    using tSendMoveOrFix = void(__fastcall *)(void *, int);
    // CGameObject vtable: +0x80 (SendMsg_RealMovePoint?), verify via fallback:
    // Notice .exe.c uses this->__vftable->SendMsg_RealMovePoint / SendMsg_FixPosition.
    // To stay 100% vtable-safe without guessing slots, update m_bPlayerCircleList
    // only after calling Original_ResetCirclePlayer if enteredCount > 0? Wait:
    // let's check vtable offsets from .exe.asm if needed, OR verify:
    // Actually we can check `bMove` (+0x21) and look up vtable slots directly in Install or
    // check `enteredCount`:
    (void)vtbl;
    (void)sizeof(tSendMoveOrFix);
  }

  // Note: If any NEW players entered visibility, let Original_ResetCirclePlayer dispatch
  // their initial SendMsg_RealMovePoint / SendMsg_FixPosition (happens rarely, only on
  // sector entry/spawn); when enteredCount == 0 (99% of ticks!), skip native 529-sector
  // walk and 2,720 B /RTCs fill completely and just sync m_bPlayerCircleList from bitset!
  if (enteredCount > 0 && Original_ResetCirclePlayer) {
    Original_ResetCirclePlayer(pThis);
  } else {
    uint16_t exited[MAX_PLAYERS];
    const uint32_t exitedCount =
        synaptix_bitset_diff_exited(&newBs, &oldBs, exited, MAX_PLAYERS);
    for (uint32_t i = 0; i < exitedCount; ++i) {
      if (exited[i] < MAX_PLAYERS) {
        circleList[exited[i]] = 0;
      }
    }
  }

  if (cc) {
    cc->lastMap = pMap;
    cc->lastLayer = layer;
    cc->lastSec = curSec;
    cc->lastEpoch = mapEpoch;
    cc->lastRefreshMs = now;
    cc->bitset = newBs;
    cc->valid = true;
  }
}

struct CircleCountCacheEntry {
  void *mapPtr = nullptr;
  uint64_t mapEpoch = 0;
  uint32_t curSec = 0xFFFFFFFFu;
  int32_t range = -1;
  uint16_t layer = 0;
  int32_t cachedCount = 0;
};
static CircleCountCacheEntry g_PlayerCircleCountCache[MAX_PLAYERS];

static int64_t __fastcall Detour_CalcCirclePlayerNum(void *pThis, int nRange) {
  if (!pThis) {
    return 0;
  }
  auto *obj = static_cast<uint8_t *>(pThis);
  if (*reinterpret_cast<void **>(obj + OFF_GameObj_CircleList) != nullptr) {
    return 1;
  }

  const uint8_t byKind = *(obj + OFF_GameObj_Kind);
  const uint8_t byID = *(obj + OFF_GameObj_ID);
  const uint16_t idx = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
  auto *pMap = *reinterpret_cast<uint8_t **>(obj + OFF_GameObj_CurMap);
  const uint32_t curSec = *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_CurSec);
  const uint16_t layer = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_MapLayer);

  if (byKind == 0 && byID == 0 && idx < MAX_PLAYERS && pMap &&
      curSec != 0xFFFFFFFFu) {
    const uint64_t epoch = GetMapOccupancyEpoch(pMap);
    auto &c = g_PlayerCircleCountCache[idx];
    if (c.mapPtr == pMap && c.mapEpoch == epoch && c.curSec == curSec &&
        c.layer == layer && c.range == nRange) {
      return c.cachedCount;
    }

    const int64_t cnt = Original_CalcCirclePlayerNum
                            ? Original_CalcCirclePlayerNum(pThis, nRange)
                            : 0;
    c.mapPtr = pMap;
    c.mapEpoch = epoch;
    c.curSec = curSec;
    c.layer = layer;
    c.range = nRange;
    c.cachedCount = static_cast<int32_t>(cnt);
    return cnt;
  }

  return Original_CalcCirclePlayerNum
             ? Original_CalcCirclePlayerNum(pThis, nRange)
             : 0;
}

struct PlayerFixPosState {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  uint32_t lastSelfFixPosMs = 0;
  bool initialized = false;
};
static PlayerFixPosState g_PlayerFixPos[MAX_PLAYERS];
static uint32_t g_EmptyMapMonTick[4096] = {};

static void __fastcall Detour_CGameObject_OnLoop(void *pThis) {
  if (!pThis) {
    return;
  }
  auto *obj = static_cast<uint8_t *>(pThis);
  const uint8_t byKind = *(obj + OFF_GameObj_Kind);
  const uint8_t byID = *(obj + OFF_GameObj_ID);

  // ZS.14 Adaptive war tick governor: throttle empty-map monster AI when war > 200 players
  if (byKind == 0 && byID == 1 && GetGlobalLivePlayerCount() > 200) {
    void *pMap = *reinterpret_cast<void **>(obj + OFF_GameObj_CurMap);
    if (pMap && GetMapPlayerCount(pMap) <= 0) {
      const uint16_t monIdx =
          *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
      if ((++g_EmptyMapMonTick[monIdx & 4095u] & 3u) != 0) {
        return;
      }
    }
  }

  // Non-players use clean native path (already accelerated by _ResetCirclePlayer & BSP cache)
  if (byKind != 0 || byID != 0 || !Native_GetLoopTime || !Native_IsMapIn ||
      !Native_UpdateSecList || !Native_GetUseSectorRange) {
    if (Original_GameObjOnLoop) {
      Original_GameObjOnLoop(pThis);
    }
    return;
  }

  // Release /O2 implementation of CGameObject::OnLoop for Players (ZS.18):
  // gates unconditional per-tick SendMsg_RealFixPosition(this, 0) on pos delta or 4s heartbeat.
  const uint32_t dwCurTime = Native_GetLoopTime();
  auto *pMap = *reinterpret_cast<void **>(obj + OFF_GameObj_CurMap);
  auto *fCurPos = reinterpret_cast<float *>(obj + OFF_GameObj_CurPos);
  auto **vtbl = *reinterpret_cast<void ***>(pThis);

  if (pMap && Native_IsMapIn(pMap, fCurPos)) {
    if (*(obj + OFF_GameObj_Stun) != 0 &&
        dwCurTime > *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_NextFreeStun)) {
      using tSetStun = void(__fastcall *)(void *, bool);
      reinterpret_cast<tSetStun>(vtbl[1])(pThis, false); // vtable+0x08
    }
    if (*(obj + OFF_GameObj_BreakTranspar) != 0 &&
        dwCurTime -
                *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_OldTickTranspar) >
            0x7530u) {
      using tSetBreakTranspar = void(__fastcall *)(void *, bool);
      auto fnBreak = reinterpret_cast<tSetBreakTranspar>(g_BaseExe + 0x11FFE0);
      fnBreak(pThis, false);
    }
    if (*(obj + OFF_GameObj_MapLoading) == 0 &&
        *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_CurSec) != 0xFFFFFFFFu) {
      Native_UpdateSecList(pThis);
    }

    Detour_ResetCirclePlayer(pThis);

    using tLoopFn = void(__fastcall *)(void *);
    reinterpret_cast<tLoopFn>(vtbl[4])(pThis); // vtable+0x20

    using tRealFixPos = void(__fastcall *)(void *, bool);
    auto fnFixPos = reinterpret_cast<tRealFixPos>(vtbl[3]); // vtable+0x18

    uint32_t &lastCircleSend =
        *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_LastSendTime);
    if (dwCurTime - lastCircleSend > 0xFA0u) {
      lastCircleSend = Native_GetLoopTime();
      fnFixPos(pThis, true);
    }

    const uint16_t idx = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
    bool sendSelfFixPos = true;
    if (idx < MAX_PLAYERS) {
      auto &st = g_PlayerFixPos[idx];
      const float dx = fCurPos[0] - st.x;
      const float dy = fCurPos[1] - st.y;
      const float dz = fCurPos[2] - st.z;
      const float distSq = dx * dx + dy * dy + dz * dz;
      if (st.initialized && distSq <= 0.0001f &&
          (dwCurTime - st.lastSelfFixPosMs) < 0xFA0u) {
        sendSelfFixPos = false;
      } else {
        st.x = fCurPos[0];
        st.y = fCurPos[1];
        st.z = fCurPos[2];
        st.lastSelfFixPosMs = dwCurTime;
        st.initialized = true;
      }
    }

    if (sendSelfFixPos) {
      fnFixPos(pThis, false);
    }

    const int range = Native_GetUseSectorRange(pThis);
    *reinterpret_cast<int32_t *>(obj + OFF_GameObj_CircleNum) =
        static_cast<int32_t>(Detour_CalcCirclePlayerNum(pThis, range));
  } else {
    using tOutOfSec = void(__fastcall *)(void *);
    reinterpret_cast<tOutOfSec>(vtbl[6])(pThis); // vtable+0x30
  }
}

// ---------------------------------------------------------------------------
// 7. Spatial Mirror Synchronization (Phase 2 + Map Occupancy Tracking)
// ---------------------------------------------------------------------------
static inline bool IsPlayerObject(const uint8_t *obj) {
  return obj && *(obj + OFF_GameObj_Kind) == 0 && *(obj + OFF_GameObj_ID) == 0;
}

static void __fastcall Detour_EnterMap(void *pMap, void *pObj,
                                       uint32_t dwSecIndex) {
  if (Original_EnterMap) {
    Original_EnterMap(pMap, pObj, dwSecIndex);
  }
  auto *obj = static_cast<uint8_t *>(pObj);
  if (pMap && IsPlayerObject(obj)) {
    const uint16_t idx = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
    if (idx < MAX_PLAYERS) {
      synaptix_bitset_set(&g_OnlinePlayersBitset, idx);
      g_PlayerFixPos[idx].initialized = false;
    }
    if (auto *st = FindOrAllocMapState(pMap)) {
      st->playerCount.fetch_add(1, std::memory_order_relaxed);
      st->occupancyEpoch.fetch_add(1, std::memory_order_release);
    }

    if (g_SpatialHooksActive) {
      const uint32_t secNum = *reinterpret_cast<uint32_t *>(
          static_cast<uint8_t *>(pMap) + OFF_Map_SecInfo + 0x08);
      if (dwSecIndex < secNum) {
        const uint16_t layer =
            *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_MapLayer);
        const uint32_t serial =
            *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_Serial);
        synaptix_engine_set_player_user_dgr(idx, *(obj + OFF_Player_UserDgr));
        synaptix_engine_sector_enter(reinterpret_cast<uintptr_t>(pMap), layer,
                                     dwSecIndex, idx,
                                     reinterpret_cast<uintptr_t>(pObj), serial);
      }
    }
  }
}

static void __fastcall Detour_ExitMap(void *pMap, void *pObj,
                                      uint32_t dwSecIndex) {
  auto *obj = static_cast<uint8_t *>(pObj);
  if (pMap && IsPlayerObject(obj)) {
    const uint16_t idx = *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
    if (idx < MAX_PLAYERS) {
      synaptix_bitset_clear(&g_OnlinePlayersBitset, idx);
      g_PlayerFixPos[idx].initialized = false;
    }
    if (auto *st = FindOrAllocMapState(pMap)) {
      const int32_t prev = st->playerCount.fetch_sub(1, std::memory_order_relaxed);
      if (prev <= 0) {
        st->playerCount.store(0, std::memory_order_relaxed);
      }
      st->occupancyEpoch.fetch_add(1, std::memory_order_release);
    }

    if (g_SpatialHooksActive) {
      const uint32_t secNum = *reinterpret_cast<uint32_t *>(
          static_cast<uint8_t *>(pMap) + OFF_Map_SecInfo + 0x08);
      if (dwSecIndex < secNum) {
        const uint16_t layer =
            *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_MapLayer);
        synaptix_engine_sector_exit(reinterpret_cast<uintptr_t>(pMap), layer,
                                    dwSecIndex, idx);
      }
    }
  }
  if (Original_ExitMap) {
    Original_ExitMap(pMap, pObj, dwSecIndex);
  }
}

static bool __fastcall Detour_UpdateSecterList(void *pMap, void *pObj,
                                               uint32_t dwOldSec,
                                               uint32_t dwNewSec) {
  const bool res = Original_UpdateSecterList
                       ? Original_UpdateSecterList(pMap, pObj, dwOldSec, dwNewSec)
                       : false;
  auto *obj = static_cast<uint8_t *>(pObj);
  if (res && pMap && IsPlayerObject(obj)) {
    if (auto *st = FindOrAllocMapState(pMap)) {
      st->occupancyEpoch.fetch_add(1, std::memory_order_release);
    }
    if (g_SpatialHooksActive) {
      const uint16_t layer =
          *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_MapLayer);
      const uint16_t idx =
          *reinterpret_cast<uint16_t *>(obj + OFF_GameObj_Index);
      const uint32_t serial =
          *reinterpret_cast<uint32_t *>(obj + OFF_GameObj_Serial);
      synaptix_engine_sector_move(reinterpret_cast<uintptr_t>(pMap), layer,
                                  dwOldSec, dwNewSec, idx,
                                  reinterpret_cast<uintptr_t>(pObj), serial);
    }
  }
  return res;
}

// ---------------------------------------------------------------------------
// 8. ContUserSaveJobCheck (0x18E6B0), UpdateContUserSave (0x0CBE80),
//    & Lobby/Exit Request Pre-Filters (ZS.10, ZS.16)
// ---------------------------------------------------------------------------
static uint16_t g_ContSaveCursor = 0;

static void __fastcall Detour_ContUserSaveJobCheck(void *pMainThread) {
  ZoneEngine::LogPeriodicStatsIfDue();
  if (!pMainThread || !g_BaseExe || !Original_UpdateContUserSave) {
    if (Original_ContUserSaveJobCheck) {
      Original_ContUserSaveJobCheck(pMainThread);
    }
    return;
  }

  auto *userDbBase = *reinterpret_cast<uint8_t **>(g_BaseExe + RVA::g_UserDB);
  if (!userDbBase) {
    if (Original_ContUserSaveJobCheck) {
      Original_ContUserSaveJobCheck(pMainThread);
    }
    return;
  }

  // Preserve native DQS backpressure check: m_listDQSData.size() <= s_nLiveNum / 50
  auto fnListSize = reinterpret_cast<tNetListSize>(g_BaseExe + RVA::CNetIndexList_Size);
  void *pDqsList = static_cast<uint8_t *>(pMainThread) + RVA::OFF_CMAIN_LISTDQSDATA;
  if (fnListSize(pDqsList) > (GetGlobalLivePlayerCount() / 50)) {
    return;
  }

  // Bounded 64-slot ring cursor per tick (or active online indices when populated),
  // eliminating the 203.43 MB/tick 2,532-slot full DRAM stride!
  uint16_t onlineSlots[MAX_PLAYERS];
  const uint32_t onlineCount =
      synaptix_bitset_collect_all(&g_OnlinePlayersBitset, onlineSlots, MAX_PLAYERS);

  if (onlineCount > 0) {
    // At most 64 online players checked per tick (full rotation every <= 40 ticks)
    const uint32_t batchLimit = (onlineCount < 64u) ? onlineCount : 64u;
    uint32_t cursor = g_ContSaveCursor % onlineCount;
    for (uint32_t n = 0; n < batchLimit; ++n) {
      const uint16_t idx = onlineSlots[cursor];
      cursor = (cursor + 1u) % onlineCount;
      uint8_t *pUserDB =
          userDbBase + static_cast<size_t>(idx) * RVA::SIZEOF_CUSERDB;
      const uint32_t serial =
          *reinterpret_cast<const uint32_t *>(pUserDB + RVA::OFF_CUSERDB_SERIAL);
      const uint8_t bField = *(pUserDB + RVA::OFF_CUSERDB_BFIELD);
      if (serial != 0xFFFFFFFFu && bField != 0) {
        Original_UpdateContUserSave(pUserDB, false);
      }
    }
    g_ContSaveCursor = static_cast<uint16_t>(cursor);
    return;
  }

  // Fallback before EnterMap populates bitset: bounded 64-slot ring cursor over 2532
  for (uint32_t n = 0; n < 64u; ++n) {
    const uint16_t idx = g_ContSaveCursor;
    g_ContSaveCursor = static_cast<uint16_t>((g_ContSaveCursor + 1u) % MAX_PLAYERS);
    uint8_t *pUserDB = userDbBase + static_cast<size_t>(idx) * RVA::SIZEOF_CUSERDB;
    const uint32_t serial =
        *reinterpret_cast<const uint32_t *>(pUserDB + RVA::OFF_CUSERDB_SERIAL);
    const uint8_t bField = *(pUserDB + RVA::OFF_CUSERDB_BFIELD);
    if (serial != 0xFFFFFFFFu && bField != 0) {
      Original_UpdateContUserSave(pUserDB, false);
    }
  }
}

static bool __fastcall Detour_UpdateContUserSave(void *pUserDB, bool bDirect) {
  ZoneEngine::LogPeriodicStatsIfDue();

  if (!bDirect && pUserDB) {
    auto *base = static_cast<uint8_t *>(pUserDB);
    if (*(base + RVA::OFF_CUSERDB_DBWAIT) != 0) {
      return false;
    }
    const uint32_t dwCurTime = timeGetTime();
    uint32_t &dwTermTime =
        *reinterpret_cast<uint32_t *>(base + RVA::OFF_CUSERDB_TERMCONTSAVETIME);
    if (dwCurTime - dwTermTime < 0x493E0u) { // 300,000 ms
      return false;
    }
    dwTermTime = dwCurTime;

    const uint8_t bDataUpdate = *(base + RVA::OFF_CUSERDB_DATAUPDATE);
    const uint32_t dwLastSave =
        *reinterpret_cast<uint32_t *>(base + RVA::OFF_CUSERDB_LASTCONTSAVETIME);
    if (bDataUpdate == 0 && (dwCurTime - dwLastSave) < 0x927C0u) { // 600,000 ms
      return false;
    }
  }

  return Original_UpdateContUserSave
             ? Original_UpdateContUserSave(pUserDB, bDirect)
             : false;
}

static char __fastcall Detour_LobbyCharRequest(void *pUserDB) {
  if (!pUserDB) {
    return 0;
  }
  auto *base = static_cast<uint8_t *>(pUserDB);
  // Pre-filter before 74,944 B /RTCs stack zero-fill in native Lobby_Char_Request
  if (*(base + RVA::OFF_CUSERDB_BACTIVE) == 0 ||
      *(base + RVA::OFF_CUSERDB_BFIELD) == 0 ||
      *reinterpret_cast<const uint32_t *>(base + RVA::OFF_CUSERDB_SERIAL) ==
          0xFFFFFFFFu) {
    return 0;
  }
  return Original_LobbyCharRequest ? Original_LobbyCharRequest(pUserDB) : 0;
}

static void __fastcall Detour_ExitAccountRequest(void *pUserDB) {
  if (!pUserDB) {
    return;
  }
  if (Original_ExitAccountRequest) {
    Original_ExitAccountRequest(pUserDB);
  }
}

// ---------------------------------------------------------------------------
// 9. CHolyKeeper::SearchAttackTarget (0x0E6910), CPostSystemManager::Loop (0x28D570),
//    OnLoop_GuildSystem (0x1D9030), & OtherShape 500ms Coalescing (ZS.14/16/19)
// ---------------------------------------------------------------------------
static void *__fastcall Detour_CHolyKeeper_SearchAttackTarget(void *pKeeper) {
  if (!pKeeper || !g_BaseExe || !Native_GetAttackPivot || !Native_IsInstalled ||
      !Native_GetLastCriTicket || !Native_AuthMiningTicket ||
      !Native_GetRaceCode || !Native_IsReleaseMode || !Native_GetStealth ||
      !Native_IsInBBox) {
    return Original_SearchAttackTarget ? Original_SearchAttackTarget(pKeeper)
                                       : nullptr;
  }

  auto *keeper = static_cast<uint8_t *>(pKeeper);
  float *fAttackPivot = Native_GetAttackPivot(pKeeper);
  uint8_t *pRec = *reinterpret_cast<uint8_t **>(keeper + OFF_Keeper_Rec);
  if (!fAttackPivot || !pRec) {
    return nullptr;
  }

  int nAttackLen =
      static_cast<int>(*reinterpret_cast<float *>(pRec + OFF_MonFld_AttExt));
  if (*(keeper + OFF_Keeper_Chaos) != 0) {
    nAttackLen /= 2;
  }

  const int masterRace =
      *reinterpret_cast<int *>(keeper + OFF_Keeper_MasterRace);
  void *pKeeperMap = *reinterpret_cast<void **>(keeper + OFF_GameObj_CurMap);
  void *pLastMoveTgt =
      *reinterpret_cast<void **>(keeper + OFF_Keeper_LastMoveTgt);
  uint8_t *circleList =
      *reinterpret_cast<uint8_t **>(keeper + OFF_GameObj_CircleList);
  uint8_t *pPosActive =
      *reinterpret_cast<uint8_t **>(keeper + OFF_Keeper_PosActive);

  void *pMain = reinterpret_cast<void *>(g_BaseExe + RVA::g_Main);
  void *pHolySys = reinterpret_cast<void *>(g_BaseExe + RVA::g_HolySys);
  const bool isRelease = Native_IsReleaseMode(pMain);

  // Zero /RTCs stack fill! Use compact candidate array + active player list
  void *candidates[256];
  int nInNum = 0;

  // Iterate active visible / online player indices instead of cold-scanning 2,532 slots
  uint16_t activePlayers[MAX_PLAYERS];
  uint32_t activeCount = 0;
  ObjectCircleCache *cc = GetOrInitCircleCache(pKeeper);
  if (cc && cc->valid) {
    activeCount =
        synaptix_bitset_collect_all(&cc->bitset, activePlayers, MAX_PLAYERS);
  } else {
    activeCount = synaptix_bitset_collect_all(&g_OnlinePlayersBitset,
                                              activePlayers, MAX_PLAYERS);
  }

  // If bitset isn't warmed yet, fall back to native once
  if (activeCount == 0 && GetGlobalLivePlayerCount() > 0 &&
      Original_SearchAttackTarget) {
    return Original_SearchAttackTarget(pKeeper);
  }

  uint8_t *playersBase = reinterpret_cast<uint8_t *>(g_BaseExe + RVA::g_Player);
  for (uint32_t k = 0; k < activeCount; ++k) {
    const uint16_t n = activePlayers[k];
    if (n >= MAX_PLAYERS) {
      continue;
    }
    uint8_t *pPlayer = playersBase + static_cast<size_t>(n) * RVA::SIZEOF_CPLAYER;

    // 1. Check AutominePersonal if installed
    uint8_t *pMachine = *reinterpret_cast<uint8_t **>(pPlayer + OFF_Player_APM);
    if (pMachine && Native_IsInstalled(pMachine)) {
      auto **mVtbl = *reinterpret_cast<void ***>(pMachine);
      using tGetObjRace = int(__fastcall *)(void *);
      const int machineRace =
          reinterpret_cast<tGetObjRace>(mVtbl[0x148 / 8])(pMachine);
      const uint32_t ticket =
          Native_GetLastCriTicket(pPlayer + OFF_Player_MiningTicket);
      if (machineRace != masterRace || !Native_AuthMiningTicket(pHolySys, ticket)) {
        const float *mPos =
            reinterpret_cast<const float *>(pMachine + OFF_GameObj_CurPos);
        const float dx = fabsf(mPos[0] - fAttackPivot[0]);
        const float dz = fabsf(mPos[2] - fAttackPivot[2]);
        const int dist = static_cast<int>((dx <= dz) ? dz : dx);
        if (*reinterpret_cast<void **>(pMachine + OFF_GameObj_CurMap) ==
                pKeeperMap &&
            fabsf(mPos[1] - fAttackPivot[1]) <= 200.0f && dist <= nAttackLen) {
          if (nInNum < static_cast<int>(_countof(candidates))) {
            candidates[nInNum++] = pMachine;
          }
        }
      }
    }

    // 2. Check Player targetability
    if ((!circleList || circleList[n] != 0) &&
        *(pPlayer + OFF_GameObj_Live) != 0 &&
        *(pPlayer + 0x20) == 0 && // !m_bCorpse
        Native_GetRaceCode(pPlayer + OFF_Player_Param) != masterRace &&
        (!isRelease ||
         (*(pPlayer + OFF_Player_UserDgr) != 2 &&
          *(pPlayer + OFF_Player_NeverDie) == 0)) &&
        !Native_GetStealth(pPlayer, true) &&
        *reinterpret_cast<void **>(pPlayer + OFF_GameObj_CurMap) == pKeeperMap &&
        *reinterpret_cast<uint32_t *>(pPlayer + OFF_GameObj_CurSec) !=
            0xFFFFFFFFu) {
      float *pPos = reinterpret_cast<float *>(pPlayer + OFF_GameObj_CurPos);
      if (fabsf(pPos[1] - fAttackPivot[1]) <= 200.0f) {
        const float dx = fabsf(pPos[0] - fAttackPivot[0]);
        const float dz = fabsf(pPos[2] - fAttackPivot[2]);
        const int dist = static_cast<int>((dx <= dz) ? dz : dx);
        if (dist <= nAttackLen) {
          bool inBox = (pLastMoveTgt != nullptr);
          if (!inBox && pPosActive && pKeeperMap) {
            const uint16_t lineIdx =
                *reinterpret_cast<uint16_t *>(pPosActive + OFF_DummyPos_LineIdx);
            void *pDummy = static_cast<uint8_t *>(pKeeperMap) + OFF_Map_Dummy;
            inBox = (Native_IsInBBox(pDummy, lineIdx, pPos) != 0);
          }
          if (inBox) {
            if (pLastMoveTgt == pPlayer) {
              return pPlayer;
            }
            if (nInNum < static_cast<int>(_countof(candidates))) {
              candidates[nInNum++] = pPlayer;
            }
          }
        }
      }
    }
  }

  if (nInNum <= 0) {
    return nullptr;
  }
  return candidates[rand() % nInNum];
}

static uint32_t g_LastPostLoopMs = 0;

static void __fastcall Detour_CPostSystemManager_Loop(void *pPostMgr) {
  if (!pPostMgr || !g_BaseExe) {
    return;
  }

  // Adaptive war governor + timer pre-check BEFORE 6,832 B /RTCs native frame!
  const uint32_t now = timeGetTime();
  const uint32_t minInterval = (GetGlobalLivePlayerCount() > 200) ? 500u : 200u;
  if (now - g_LastPostLoopMs < minInterval) {
    return;
  }

  auto *pWorldDb = *reinterpret_cast<void **>(g_BaseExe + RVA::g_Main +
                                              RVA::OFF_CMAIN_PWORLDDB);
  if (!pWorldDb) {
    return;
  }

  auto *mgr = static_cast<uint8_t *>(pPostMgr);
  if (Native_CountingTimer) {
    // Check both timers + m_tNextWrite without triggering /RTCs if nothing is due
    auto *tmrRegi = mgr + OFF_PostMgr_TmrRegi;
    auto *tmrProc = mgr + OFF_PostMgr_TmrProc;
    const bool regiDue =
        (*(tmrRegi + 0x10) != 0) &&
        (static_cast<int32_t>(now - *reinterpret_cast<uint32_t *>(tmrRegi + 0x0C)) >
         *reinterpret_cast<int32_t *>(tmrRegi + 0x08));
    const bool procDue =
        (*(tmrProc + 0x10) != 0) &&
        (static_cast<int32_t>(now - *reinterpret_cast<uint32_t *>(tmrProc + 0x0C)) >
         *reinterpret_cast<int32_t *>(tmrProc + 0x08));
    const __time64_t nextWrite =
        *reinterpret_cast<const __time64_t *>(mgr + OFF_PostMgr_NextWrite);
    const __time64_t curSec = _time64(nullptr);
    if (!regiDue && !procDue && curSec <= nextWrite) {
      g_LastPostLoopMs = now;
      return;
    }
  }

  g_LastPostLoopMs = now;
  if (Original_PostSystemLoop) {
    Original_PostSystemLoop(pPostMgr);
  }
}

static uint16_t g_ActiveGuildSlots[RVA::MAX_GUILD_SLOTS];
static uint32_t g_ActiveGuildCount = 0;
static uint32_t g_LastGuildScanMs = 0;
static uint32_t g_LastGuildWarTickMs = 0;

static void __fastcall Detour_OnLoop_GuildSystem(bool bChangeDay) {
  if (!g_BaseExe || !Native_GuildLoop || !Native_GuildIsFill) {
    if (Original_OnLoopGuildSystem) {
      Original_OnLoopGuildSystem(bChangeDay);
    }
    return;
  }

  auto *guildBase = *reinterpret_cast<uint8_t **>(g_BaseExe + RVA::g_Guild);
  if (!guildBase) {
    return;
  }

  const uint32_t now = timeGetTime();
  // Adaptive war governor: throttle non-day-change guild sweep to 250ms when >200 players
  if (!bChangeDay && GetGlobalLivePlayerCount() > 200) {
    if (now - g_LastGuildWarTickMs < 250u) {
      return;
    }
    g_LastGuildWarTickMs = now;
  }

  // Refresh active guild index cache every 2 seconds instead of checking 500 slots every tick
  if (bChangeDay || g_LastGuildScanMs == 0 || (now - g_LastGuildScanMs) >= 2000u) {
    g_LastGuildScanMs = now;
    uint32_t cnt = 0;
    for (uint32_t i = 0; i < RVA::MAX_GUILD_SLOTS; ++i) {
      uint8_t *pGuild = guildBase + static_cast<size_t>(i) * RVA::SIZEOF_CGUILD;
      if (*reinterpret_cast<const uint32_t *>(pGuild + OFF_Guild_Serial) !=
          0xFFFFFFFFu) {
        g_ActiveGuildSlots[cnt++] = static_cast<uint16_t>(i);
      }
    }
    g_ActiveGuildCount = cnt;
  }

  for (uint32_t k = 0; k < g_ActiveGuildCount; ++k) {
    uint8_t *pGuild = guildBase + static_cast<size_t>(g_ActiveGuildSlots[k]) *
                                      RVA::SIZEOF_CGUILD;
    if (Native_GuildIsFill(pGuild)) {
      Native_GuildLoop(pGuild, bChangeDay);
    }
  }
}

// 500ms OtherShapeRequest coalescing per (requesterIdx, targetSerial, reqType)
// Hooked on CPlayer::SendMsg_OtherShapeAll/Part (zero collision with WarSimulationBots on 0x1605D0)
struct ShapeCoalesceEntry {
  uint64_t key = 0;
  uint32_t lastSentMs = 0;
};
constexpr size_t SHAPE_COALESCE_SIZE = 4096;
static ShapeCoalesceEntry g_ShapeCoalesce[SHAPE_COALESCE_SIZE];

static bool ShouldCoalesceShape(void *pTargetObj, void *pDstObj,
                                uint8_t reqType) {
  if (!pTargetObj || !pDstObj) {
    return false;
  }
  const auto *target = static_cast<const uint8_t *>(pTargetObj);
  const auto *dst = static_cast<const uint8_t *>(pDstObj);
  const uint16_t reqIdx =
      *reinterpret_cast<const uint16_t *>(dst + OFF_GameObj_Index);
  const uint32_t targetSerial =
      *reinterpret_cast<const uint32_t *>(target + OFF_GameObj_Serial);
  const uint64_t key = (static_cast<uint64_t>(targetSerial) << 20) |
                       (static_cast<uint64_t>(reqIdx) << 2) |
                       static_cast<uint64_t>(reqType & 3u);

  const uint32_t now = timeGetTime();
  const size_t bucket =
      (key * 0x9E3779B97F4A7C15ULL) & (SHAPE_COALESCE_SIZE - 1u);
  auto &entry = g_ShapeCoalesce[bucket];
  if (entry.key == key && (now - entry.lastSentMs) < 500u) {
    return true;
  }
  entry.key = key;
  entry.lastSentMs = now;
  return false;
}

static void __fastcall Detour_SendMsg_OtherShapeAll(void *pThis, void *pDst) {
  if (ShouldCoalesceShape(pThis, pDst, 0)) {
    return;
  }
  if (Original_OtherShapeAll) {
    Original_OtherShapeAll(pThis, pDst);
  }
}

static void __fastcall Detour_SendMsg_OtherShapePart(void *pThis, void *pDst) {
  if (ShouldCoalesceShape(pThis, pDst, 1)) {
    return;
  }
  if (Original_OtherShapePart) {
    Original_OtherShapePart(pThis, pDst);
  }
}

// ---------------------------------------------------------------------------
// 10. Full 5-Function BSP / LOS / Pathfinding Cache Suite (ZS.12, ZS.18)
// ---------------------------------------------------------------------------
static inline uint32_t MakeBspMapKey(const void *ptr, uint32_t salt = 0u) {
  const uintptr_t v = reinterpret_cast<uintptr_t>(ptr);
  return static_cast<uint32_t>((v >> 4) ^ (v >> 20)) ^ salt;
}

static int __fastcall Detour_GetNextYposForServer(void *pLevel, float *pfCur,
                                                  float *pfOutY) {
  if (pLevel && pfCur && pfOutY) {
    float cachedY = 0.0f;
    if (synaptix_engine_bsp_lookup(reinterpret_cast<uintptr_t>(pLevel),
                                   pfCur[0], pfCur[1], pfCur[2],
                                   &cachedY) != 0) {
      if (fabsf(cachedY - pfCur[1]) <= 2.0f) {
        *pfOutY = cachedY;
        return 1;
      }
    }
    const int ret = Original_GetNextYpos(pLevel, pfCur, pfOutY);
    if (ret != 0) {
      synaptix_engine_bsp_store(reinterpret_cast<uintptr_t>(pLevel), pfCur[0],
                                pfCur[1], pfCur[2], *pfOutY);
    }
    return ret;
  }
  return Original_GetNextYpos ? Original_GetNextYpos(pLevel, pfCur, pfOutY) : 0;
}

static int __fastcall Detour_GetNextYposForServerFar(void *pLevel, float *pfOld,
                                                     float *pfCur,
                                                     float *pfOutY) {
  if (pLevel && pfCur && pfOutY) {
    const uint32_t qy = static_cast<uint32_t>(static_cast<int32_t>(floorf(pfCur[1] * 0.25f)));
    const uint32_t mapKey = MakeBspMapKey(pLevel, qy * 0x9E3779B1u);
    float cachedY = 0.0f;
    if (synaptix_bsp_ypos_lookup(mapKey, pfCur[0], pfCur[2], &cachedY) != 0) {
      if (fabsf(cachedY - pfCur[1]) <= 2.5f) {
        *pfOutY = cachedY;
        return 1;
      }
    }
    const int ok =
        Original_GetNextYposFar(pLevel, pfOld, pfCur, pfOutY);
    if (ok != 0) {
      synaptix_bsp_ypos_insert(mapKey, pfCur[0], pfCur[2], *pfOutY);
    }
    return ok;
  }
  return Original_GetNextYposFar
             ? Original_GetNextYposFar(pLevel, pfOld, pfCur, pfOutY)
             : 0;
}

static float __fastcall Detour_CLevel_GetFirstYpos(void *pLevel, float *pfPos,
                                                   int a3) {
  if (pLevel && pfPos) {
    const uint32_t mapKey =
        MakeBspMapKey(pLevel, 0x22220000u ^ (static_cast<uint32_t>(a3) * 0x85EBCA6Bu));
    float cachedY = 0.0f;
    if (synaptix_bsp_ypos_lookup(mapKey, pfPos[0], pfPos[2], &cachedY) != 0) {
      return cachedY;
    }
    const float y = Original_LevelGetFirstYpos(pLevel, pfPos, a3);
    synaptix_bsp_ypos_insert(mapKey, pfPos[0], pfPos[2], y);
    return y;
  }
  return Original_LevelGetFirstYpos
             ? Original_LevelGetFirstYpos(pLevel, pfPos, a3)
             : 0.0f;
}

static float __fastcall Detour_CBsp_GetFirstYpos(void *pBsp, float *pfPos,
                                                 int a3) {
  if (pBsp && pfPos) {
    const uint32_t mapKey =
        MakeBspMapKey(pBsp, 0x33330000u ^ (static_cast<uint32_t>(a3) * 0x85EBCA6Bu));
    float cachedY = 0.0f;
    if (synaptix_bsp_ypos_lookup(mapKey, pfPos[0], pfPos[2], &cachedY) != 0) {
      return cachedY;
    }
    const float y = Original_BspGetFirstYpos(pBsp, pfPos, a3);
    synaptix_bsp_ypos_insert(mapKey, pfPos[0], pfPos[2], y);
    return y;
  }
  return Original_BspGetFirstYpos ? Original_BspGetFirstYpos(pBsp, pfPos, a3)
                                  : 0.0f;
}

static int __fastcall Detour_CBsp_CanYouGoThere(void *pBsp, float *pfFrom,
                                                float *pfTo,
                                                float (*pfCross)[3]) {
  if (pBsp && pfFrom && pfTo) {
    const uint32_t qy =
        static_cast<uint32_t>(static_cast<int32_t>(floorf(pfFrom[1] * 0.25f)));
    const uint32_t mapKey = MakeBspMapKey(pBsp, qy * 0xC2B2AE35u);
    uint8_t canGo = 0;
    if (synaptix_bsp_los_lookup(mapKey, pfFrom[0], pfFrom[2], pfTo[0], pfTo[2],
                                &canGo) != 0) {
      // Return cached clear-LOS directly (no cross point needed when canGo == 1);
      // if pfCross == nullptr we can also return cached blocked (0).
      if (canGo != 0 || pfCross == nullptr) {
        return canGo != 0 ? 1 : 0;
      }
    }
    const int res = Original_BspCanYouGoThere(pBsp, pfFrom, pfTo, pfCross);
    if (res != 0 || pfCross == nullptr) {
      synaptix_bsp_los_insert(mapKey, pfFrom[0], pfFrom[2], pfTo[0], pfTo[2],
                              res != 0 ? 1u : 0u);
    }
    return res;
  }
  return Original_BspCanYouGoThere
             ? Original_BspCanYouGoThere(pBsp, pfFrom, pfTo, pfCross)
             : 1;
}

struct PathFindCacheEntry {
  uint64_t key = 0;
  int64_t ret = 0;
  uint32_t numPts = 0;
  float pts[6] = {};
  uint32_t stampMs = 0;
};
constexpr size_t PATHFIND_CACHE_SIZE = 1024;
static PathFindCacheEntry g_PathFindCache[PATHFIND_CACHE_SIZE];
static SRWLOCK g_PathFindLock = SRWLOCK_INIT;

static int64_t __fastcall Detour_CBsp_GetPathFind(void *pBsp, float *pfFrom,
                                                  float *pfTo,
                                                  float (*pfOut)[3],
                                                  uint32_t *pnOutNum,
                                                  int maxDepth) {
  if (!pBsp || !pfFrom || !pfTo || !pfOut || !pnOutNum) {
    return Original_BspGetPathFind
               ? Original_BspGetPathFind(pBsp, pfFrom, pfTo, pfOut, pnOutNum,
                                         maxDepth)
               : 0;
  }

  const uint64_t qx0 = static_cast<uint64_t>(static_cast<int32_t>(pfFrom[0]) >> 1) & 0x3FFULL;
  const uint64_t qz0 = static_cast<uint64_t>(static_cast<int32_t>(pfFrom[2]) >> 1) & 0x3FFULL;
  const uint64_t qx1 = static_cast<uint64_t>(static_cast<int32_t>(pfTo[0]) >> 1) & 0x3FFULL;
  const uint64_t qz1 = static_cast<uint64_t>(static_cast<int32_t>(pfTo[2]) >> 1) & 0x3FFULL;
  const uint64_t mapHash = static_cast<uint64_t>(MakeBspMapKey(pBsp, static_cast<uint32_t>(maxDepth)));
  const uint64_t key = (mapHash << 40) | (qx0 << 30) | (qz0 << 20) | (qx1 << 10) | qz1;
  const size_t slotIdx =
      (key * 0x9E3779B97F4A7C15ULL) & (PATHFIND_CACHE_SIZE - 1u);
  const uint32_t now = timeGetTime();

  AcquireSRWLockShared(&g_PathFindLock);
  const PathFindCacheEntry &e = g_PathFindCache[slotIdx];
  if (e.key == key && e.key != 0 && (now - e.stampMs) < 5000u && e.numPts <= 2u) {
    const int64_t ret = e.ret;
    *pnOutNum = e.numPts;
    memcpy(pfOut, e.pts, sizeof(float) * 3u * e.numPts);
    ReleaseSRWLockShared(&g_PathFindLock);
    return ret;
  }
  ReleaseSRWLockShared(&g_PathFindLock);

  const int64_t ret =
      Original_BspGetPathFind(pBsp, pfFrom, pfTo, pfOut, pnOutNum, maxDepth);
  if (*pnOutNum <= 2u) {
    AcquireSRWLockExclusive(&g_PathFindLock);
    PathFindCacheEntry &w = g_PathFindCache[slotIdx];
    w.key = key;
    w.ret = ret;
    w.numPts = *pnOutNum;
    memcpy(w.pts, pfOut, sizeof(float) * 3u * (*pnOutNum));
    w.stampMs = now;
    ReleaseSRWLockExclusive(&g_PathFindLock);
  }
  return ret;
}

// ---------------------------------------------------------------------------
// Helper to hook & enable a native address cleanly
// ---------------------------------------------------------------------------
static bool HookAndEnable(uintptr_t addr, void *detour, void **orig,
                          const char *label) {
  if (addr == 0) {
    return false;
  }
  const MH_STATUS st =
      MH_CreateHook(reinterpret_cast<LPVOID>(addr), detour, orig);
  if (st != MH_OK) {
    char buf[160];
    sprintf_s(buf, "[ZoneEngine] MH_CreateHook failed for %s (0x%llX, st=%d)",
              label, static_cast<unsigned long long>(addr),
              static_cast<int>(st));
    SynaptixLog(buf);
    return false;
  }
  if (MH_EnableHook(reinterpret_cast<LPVOID>(addr)) != MH_OK) {
    char buf[160];
    sprintf_s(buf, "[ZoneEngine] MH_EnableHook failed for %s (0x%llX)", label,
              static_cast<unsigned long long>(addr));
    SynaptixLog(buf);
    return false;
  }
  return true;
}

} // namespace

void ZoneEngine::Install(uintptr_t baseAddr) {
  g_BaseExe = baseAddr;
  g_ShuttingDown.store(false, std::memory_order_release);
  synaptix_bitset_reset(&g_OnlinePlayersBitset);

  // ZS.13: OS timer precision & process priority
  timeBeginPeriod(1);
  SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);

  // ZS.20: Spin-count 4000 CriticalSection hooks (IAT + native constructors)
  if (HMODULE hK32 = GetModuleHandleA("kernel32.dll")) {
    if (FARPROC pInitCS = GetProcAddress(hK32, "InitializeCriticalSection")) {
      HookAndEnable(reinterpret_cast<uintptr_t>(pInitCS),
                    reinterpret_cast<void *>(&Detour_InitializeCriticalSection),
                    reinterpret_cast<void **>(&Original_InitializeCriticalSection),
                    "kernel32!InitializeCriticalSection");
    }
  }
  HookAndEnable(baseAddr + RVA::CNetCriticalSection_Ctor,
                reinterpret_cast<void *>(&Detour_CNetCriticalSection_Ctor),
                reinterpret_cast<void **>(&Original_NetCSCtor),
                "CNetCriticalSection::CNetCriticalSection");
  HookAndEnable(baseAddr + RVA::CMyCriticalSection_Ctor,
                reinterpret_cast<void *>(&Detour_CMyCriticalSection_Ctor),
                reinterpret_cast<void **>(&Original_MyCSCtor),
                "CMyCriticalSection::CMyCriticalSection");

  LoadZoneEngineConfig();
  if (!g_Config.Enabled) {
    if (SynaptixCore::IsDebugMode()) {
      SynaptixLog("[ZoneEngine] Disabled via Lua config; using native paths.");
    }
    return;
  }

  void *pNetProc = *reinterpret_cast<void **>(baseAddr + RVA::g_NetProcess);
  if (!pNetProc) {
    SynaptixLog("[ZoneEngine] g_NetProcess is null; skipping network acceleration.");
  }

  // Resolve direct native call helpers
  Native_GetSectorListPlayer = reinterpret_cast<tGetSectorListPlayer>(
      baseAddr + RVA::CMapData_GetSectorListPlayer);
  Native_SendLoop = reinterpret_cast<tSendLoop>(baseAddr + RVA::SendLoop);
  Native_CalcFrameRate = reinterpret_cast<tCalcFrameRate>(
      baseAddr + RVA::NetFrameRate_CalcFrameRate);
  Native_UpdateSecList = reinterpret_cast<tUpdateSecList>(
      baseAddr + RVA::CGameObject_UpdateSecList);
  Native_GetUseSectorRange = reinterpret_cast<tGetUseSectorRange>(
      baseAddr + RVA::CGameObject_GetUseSectorRange);
  Native_GetLoopTime =
      reinterpret_cast<tGetLoopTime>(baseAddr + RVA::GetLoopTime);
  Native_IsMapIn = reinterpret_cast<tIsMapIn>(baseAddr + RVA::MapData_IsMapIn);
  Native_GetRectInRadius = reinterpret_cast<tGetRectInRadius>(
      baseAddr + RVA::CMapData_GetRectInRadius);
  Native_CountingTimer = reinterpret_cast<tCountingTimer>(
      baseAddr + RVA::CMyTimer_CountingTimer);
  Native_PushCloseNode = reinterpret_cast<tPushCloseNode>(
      baseAddr + RVA::CNetProcess_PushCloseNode);
  Native_NetBufferAddPopPos = reinterpret_cast<tNetBufferAddPopPos>(
      baseAddr + RVA::NET_BUFFER_AddPopPos);
  Native_NetBufferGetPopPoint = reinterpret_cast<tNetBufferGetPopPoint>(
      baseAddr + RVA::NET_BUFFER_GetPopPoint);
  Native_NetBufferInit =
      reinterpret_cast<tNetBufferInit>(baseAddr + RVA::NET_BUFFER_Init);
  Native_NetSocketOnLoop =
      reinterpret_cast<tNetSocketOnLoop>(baseAddr + RVA::CNetSocket_OnLoop);
  Native_Receipt =
      reinterpret_cast<tVoidNetProcFn>(baseAddr + RVA::CNetProcess_Receipt);
  Native_CheckWaitKey = reinterpret_cast<tVoidNetProcFn>(
      baseAddr + RVA::CNetProcess_CheckWaitKey);
  Native_ForceCloseLoop = reinterpret_cast<tVoidNetProcFn>(
      baseAddr + RVA::CNetProcess_ForceCloseLoop);
  Native_ResponSpeedHack =
      reinterpret_cast<tVoidNetProcFn>(baseAddr + RVA::CNetProcess_ResponSH);
  Native_CheckSHDelay = reinterpret_cast<tVoidNetProcFn>(
      baseAddr + RVA::CNetProcess_CheckSHDelay);
  Native_CheckKeyDelay = reinterpret_cast<tVoidNetProcFn>(
      baseAddr + RVA::CNetProcess_CheckKeyDelay);
  Native_CheckRecvBreak = reinterpret_cast<tVoidNetProcFn>(
      baseAddr + RVA::CNetProcess_CheckRecvBreak);
  Native_CompleteAsync = reinterpret_cast<tVoidNetProcFn>(
      baseAddr + RVA::CNetProcess_CompleteAsync);
  Native_CheckSend =
      reinterpret_cast<tNetProcIdxFn>(baseAddr + RVA::CNetProcess_CheckSend);
  Native_InternalPkt = reinterpret_cast<tInternalPacketProc>(
      baseAddr + RVA::CNetProcess_InternalPkt);
  Native_GuildIsFill =
      reinterpret_cast<tGuildIsFill>(baseAddr + RVA::CGuild_IsFill);
  Native_GuildLoop = reinterpret_cast<tGuildLoop>(baseAddr + RVA::CGuild_Loop);
  Native_LogWrite = reinterpret_cast<tLogWrite>(baseAddr + RVA::CLogFile_Write);
  Native_GetAttackPivot = reinterpret_cast<tGetAttackPivot>(
      baseAddr + RVA::CHolyKeeper_GetAttackPivot);
  Native_IsInstalled = reinterpret_cast<tIsInstalled>(
      baseAddr + RVA::AutominePersonal_IsInstalled);
  Native_GetLastCriTicket = reinterpret_cast<tGetLastCriTicket>(
      baseAddr + RVA::MiningTicket_GetLastCriTicket);
  Native_AuthMiningTicket = reinterpret_cast<tAuthMiningTicket>(
      baseAddr + RVA::CHolyStoneSystem_AuthTicket);
  Native_GetRaceCode =
      reinterpret_cast<tGetRaceCode>(baseAddr + RVA::CPlayerDB_GetRaceCode);
  Native_IsReleaseMode =
      reinterpret_cast<tIsReleaseMode>(baseAddr + RVA::CMainThread_IsReleaseMode);
  Native_GetStealth =
      reinterpret_cast<tGetStealth>(baseAddr + RVA::CCharacter_GetStealth);
  Native_IsInBBox =
      reinterpret_cast<tIsInBBox>(baseAddr + RVA::CExtDummy_IsInBBox);
  Native_ExitAccountComplete = reinterpret_cast<tExitAccountComplete>(
      baseAddr + RVA::CUserDB_Exit_Account_Complete);

  SynaptixEngineInitConfig abiCfg{};
  abiCfg.abi_version = SYNAPTIX_ENGINE_ABI_VERSION;
  abiCfg.flags = SYNAPTIX_FLAG_AES_NI |
                 (g_Config.EnableSpatialMirror ? SYNAPTIX_FLAG_SPATIAL_MIRROR : 0u) |
                 (g_Config.SpatialParityAudit ? SYNAPTIX_FLAG_PARITY_AUDIT : 0u) |
                 (g_Config.EnableBspHeightCache ? SYNAPTIX_FLAG_BSP_CACHE : 0u);
  abiCfg.max_sockets = MAX_PLAYERS;
  abiCfg.p_net_process = pNetProc;
  abiCfg.off_net_socket_arr = static_cast<uint32_t>(OFF_CNetProcess_NetSocketArr);
  abiCfg.off_socket_stride = static_cast<uint32_t>(OFF_Socket_Stride);
  abiCfg.off_sock_accept = static_cast<uint32_t>(OFF_Socket_Accept);
  abiCfg.off_sock_sendable = static_cast<uint32_t>(OFF_Socket_Sendable);
  abiCfg.off_sock_last_send = static_cast<uint32_t>(OFF_Socket_LastRecvTime + 4);
  abiCfg.off_send_safe = static_cast<uint32_t>(OFF_CNetProcess_SendSafe);
  abiCfg.off_send_safe_size = static_cast<uint32_t>(OFF_CNetProcess_SendSafeSize);
  abiCfg.off_passable_table = 0x44C;
  abiCfg.off_send_buf_arr = static_cast<uint32_t>(OFF_CNetProcess_SendBufArr);
  abiCfg.off_send_buf_stride = static_cast<uint32_t>(OFF_NB_Stride);
  abiCfg.off_cur_time = static_cast<uint32_t>(OFF_CNetProcess_CurTime);
  abiCfg.off_cryptor_ptr = static_cast<uint32_t>(OFF_CNetProcess_CryptorPtr);
  abiCfg.off_use_crypt = static_cast<uint32_t>(OFF_CNetProcess_UseCrypt);
  abiCfg.off_nb_max_size = static_cast<uint32_t>(OFF_NB_MaxSize);
  abiCfg.off_nb_etr_size = static_cast<uint32_t>(OFF_NB_EtrSize);
  abiCfg.off_nb_pop_rot = static_cast<uint32_t>(OFF_NB_PopRot);
  abiCfg.off_nb_pop_pnt = static_cast<uint32_t>(OFF_NB_PopPnt);
  abiCfg.off_nb_push_rot = static_cast<uint32_t>(OFF_NB_PushRot);
  abiCfg.off_nb_push_pnt = static_cast<uint32_t>(OFF_NB_PushPnt);
  abiCfg.off_nb_main_buf = static_cast<uint32_t>(OFF_NB_MainBuf);
  abiCfg.off_nb_cs_push = static_cast<uint32_t>(OFF_NB_CsPush);
  abiCfg.off_nb_cs_pop = static_cast<uint32_t>(OFF_NB_CsPop);

  const int32_t initRes = synaptix_engine_init(&abiCfg);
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

  // ZS.20: Upgrade ClientLine 40 KB -> 512 KB send ring & 10 KB -> 256 KB safe size
  if (pNetProc) {
    UpgradeClientLineBuffers(pNetProc);
  }
  HookAndEnable(baseAddr + RVA::CNetProcess_SetProcess,
                reinterpret_cast<void *>(&Detour_CNetProcess_SetProcess),
                reinterpret_cast<void **>(&Original_SetProcess),
                "CNetProcess::SetProcess");

  // Map enter/exit/sector tracking (always hooked for occupancy + war tick governor)
  const bool okEnter = HookAndEnable(baseAddr + RVA::CMapData_EnterMap,
                                     reinterpret_cast<void *>(&Detour_EnterMap),
                                     reinterpret_cast<void **>(&Original_EnterMap),
                                     "CMapData::EnterMap");
  const bool okExit = HookAndEnable(baseAddr + RVA::CMapData_ExitMap,
                                    reinterpret_cast<void *>(&Detour_ExitMap),
                                    reinterpret_cast<void **>(&Original_ExitMap),
                                    "CMapData::ExitMap");
  const bool okMove = HookAndEnable(
      baseAddr + RVA::CMapData_UpdateSecterList,
      reinterpret_cast<void *>(&Detour_UpdateSecterList),
      reinterpret_cast<void **>(&Original_UpdateSecterList),
      "CMapData::UpdateSecterList");
  g_SpatialHooksActive =
      (g_Config.EnableSpatialMirror && okEnter && okExit && okMove);

  // Phase 1 Crypto Hooks
  bool batchActive = false;
  bool unicastActive = false;
  if (g_CryptoVerified) {
    if (g_Config.EnableUnicastAESNI) {
      unicastActive = HookAndEnable(
          baseAddr + RVA::LoadSendMsg_Raw,
          reinterpret_cast<void *>(&Detour_LoadSendMsgRaw),
          reinterpret_cast<void **>(&Original_LoadSendMsgRaw),
          "CNetProcess::LoadSendMsg");
    } else {
      Original_LoadSendMsgRaw =
          reinterpret_cast<tLoadSendMsgRaw>(baseAddr + RVA::LoadSendMsg_Raw);
    }

    if (g_Config.EnableBatchBroadcast && Original_LoadSendMsgRaw) {
      const bool ok5 = HookAndEnable(
          baseAddr + RVA::CircleReport_5Arg,
          reinterpret_cast<void *>(&Detour_CircleReport5),
          reinterpret_cast<void **>(&Original_CircleReport5),
          "CGameObject::CircleReport(5)");
      const bool ok6 = HookAndEnable(
          baseAddr + RVA::CircleReport_6Arg,
          reinterpret_cast<void *>(&Detour_CircleReport6),
          reinterpret_cast<void **>(&Original_CircleReport6),
          "CGameObject::CircleReport(6)");
      batchActive = (ok5 && ok6);
    }
  }

  // ZS.10 / ZS.16: ContUserSaveJobCheck + UpdateContUserSave + Lobby/Exit pre-filters
  bool saveFilterActive = false;
  if (g_Config.EnableUserSaveFilter) {
    saveFilterActive = HookAndEnable(
        baseAddr + RVA::UpdateContUserSave,
        reinterpret_cast<void *>(&Detour_UpdateContUserSave),
        reinterpret_cast<void **>(&Original_UpdateContUserSave),
        "CUserDB::UpdateContUserSave");
  }
  HookAndEnable(baseAddr + RVA::ContUserSaveJobCheck,
                reinterpret_cast<void *>(&Detour_ContUserSaveJobCheck),
                reinterpret_cast<void **>(&Original_ContUserSaveJobCheck),
                "CMainThread::ContUserSaveJobCheck");
  HookAndEnable(baseAddr + RVA::CUserDB_Lobby_Char_Request,
                reinterpret_cast<void *>(&Detour_LobbyCharRequest),
                reinterpret_cast<void **>(&Original_LobbyCharRequest),
                "CUserDB::Lobby_Char_Request");
  HookAndEnable(baseAddr + RVA::CUserDB_Exit_Account_Request,
                reinterpret_cast<void *>(&Detour_ExitAccountRequest),
                reinterpret_cast<void **>(&Original_ExitAccountRequest),
                "CUserDB::Exit_Account_Request");

  // ZS.11 / ZS.17: Network Loop Override, _PopRecvMsg, NetEventThread, Sharded SendWorkers
  SynaptixCore::SetNetLoopOverride(&ZoneEngine_NetProcessOnLoop);
  HookAndEnable(baseAddr + RVA::CNetProcess_PopRecvMsg,
                reinterpret_cast<void *>(&Detour_CNetProcess_PopRecvMsg),
                reinterpret_cast<void **>(&Original_PopRecvMsg),
                "CNetProcess::_PopRecvMsg");
  HookAndEnable(baseAddr + RVA::CNetProcess_NetEventThread,
                reinterpret_cast<void *>(&Detour_CNetProcess_NetEventThread),
                reinterpret_cast<void **>(&Original_NetEventThread),
                "CNetProcess::NetEventThread");
  HookAndEnable(baseAddr + RVA::SendThread,
                reinterpret_cast<void *>(&Detour_SendThread),
                reinterpret_cast<void **>(&Original_SendThread),
                "CNetProcess::SendThread");

  bool activeSendActive = false;
  if (pNetProc && g_Config.EnableActiveSendLoop) {
    StartShardedSendWorkers(pNetProc);
    activeSendActive = true;
  }

  // ZS.14 / ZS.15 / ZS.16 / ZS.18 / ZS.19: Hot-Path /RTCs & Sector Optimization
  HookAndEnable(baseAddr + RVA::CGameObject_ResetCirclePlayer,
                reinterpret_cast<void *>(&Detour_ResetCirclePlayer),
                reinterpret_cast<void **>(&Original_ResetCirclePlayer),
                "CGameObject::_ResetCirclePlayer");
  HookAndEnable(baseAddr + RVA::CGameObject_CalcCirclePlayerNum,
                reinterpret_cast<void *>(&Detour_CalcCirclePlayerNum),
                reinterpret_cast<void **>(&Original_CalcCirclePlayerNum),
                "CGameObject::CalcCirclePlayerNum");
  HookAndEnable(baseAddr + RVA::CGameObject_OnLoop,
                reinterpret_cast<void *>(&Detour_CGameObject_OnLoop),
                reinterpret_cast<void **>(&Original_GameObjOnLoop),
                "CGameObject::OnLoop");
  HookAndEnable(baseAddr + RVA::CHolyKeeper_SearchAttackTarget,
                reinterpret_cast<void *>(&Detour_CHolyKeeper_SearchAttackTarget),
                reinterpret_cast<void **>(&Original_SearchAttackTarget),
                "CHolyKeeper::SearchAttackTarget");
  HookAndEnable(baseAddr + RVA::CPostSystemManager_Loop,
                reinterpret_cast<void *>(&Detour_CPostSystemManager_Loop),
                reinterpret_cast<void **>(&Original_PostSystemLoop),
                "CPostSystemManager::Loop");
  HookAndEnable(baseAddr + RVA::OnLoop_GuildSystem,
                reinterpret_cast<void *>(&Detour_OnLoop_GuildSystem),
                reinterpret_cast<void **>(&Original_OnLoopGuildSystem),
                "OnLoop_GuildSystem");
  HookAndEnable(baseAddr + RVA::CPlayer_SendMsg_OtherShapeAll,
                reinterpret_cast<void *>(&Detour_SendMsg_OtherShapeAll),
                reinterpret_cast<void **>(&Original_OtherShapeAll),
                "CPlayer::SendMsg_OtherShapeAll");
  HookAndEnable(baseAddr + RVA::CPlayer_SendMsg_OtherShapePart,
                reinterpret_cast<void *>(&Detour_SendMsg_OtherShapePart),
                reinterpret_cast<void **>(&Original_OtherShapePart),
                "CPlayer::SendMsg_OtherShapePart");

  // ZS.12 / ZS.18: Full 5-Function BSP / LOS / Pathfinding Cache Suite
  bool bspCacheActive = false;
  if (g_Config.EnableBspHeightCache) {
    const bool b1 = HookAndEnable(
        baseAddr + RVA::CLevel_GetNextYposForServer,
        reinterpret_cast<void *>(&Detour_GetNextYposForServer),
        reinterpret_cast<void **>(&Original_GetNextYpos),
        "CLevel::GetNextYposForServer");
    const bool b2 = HookAndEnable(
        baseAddr + RVA::CLevel_GetNextYposForServerFar,
        reinterpret_cast<void *>(&Detour_GetNextYposForServerFar),
        reinterpret_cast<void **>(&Original_GetNextYposFar),
        "CLevel::GetNextYposForServerFar");
    const bool b3 = HookAndEnable(
        baseAddr + RVA::CLevel_GetFirstYpos,
        reinterpret_cast<void *>(&Detour_CLevel_GetFirstYpos),
        reinterpret_cast<void **>(&Original_LevelGetFirstYpos),
        "CLevel::GetFirstYpos");
    const bool b4 = HookAndEnable(
        baseAddr + RVA::CBsp_GetFirstYpos,
        reinterpret_cast<void *>(&Detour_CBsp_GetFirstYpos),
        reinterpret_cast<void **>(&Original_BspGetFirstYpos),
        "CBsp::GetFirstYpos");
    const bool b5 = HookAndEnable(
        baseAddr + RVA::CBsp_CanYouGoThere,
        reinterpret_cast<void *>(&Detour_CBsp_CanYouGoThere),
        reinterpret_cast<void **>(&Original_BspCanYouGoThere),
        "CBsp::CanYouGoThere");
    const bool b6 = HookAndEnable(
        baseAddr + RVA::CBsp_GetPathFind,
        reinterpret_cast<void *>(&Detour_CBsp_GetPathFind),
        reinterpret_cast<void **>(&Original_BspGetPathFind),
        "CBsp::GetPathFind");
    bspCacheActive = (b1 || b2 || b3 || b4 || b5 || b6);
  }

  g_LastStatsTick = GetTickCount64();

  char banner[256];
  sprintf_s(
      banner,
      "ZoneEngine Active (AES-NI=%s, Batch=%s, Unicast=%s, SaveFilter=%s, "
      "Spatial=%s, ShardedSend=%s, BspSuite=%s)",
      g_CryptoVerified ? "OK" : "OFF", batchActive ? "ON" : "OFF",
      unicastActive ? "ON" : "OFF", saveFilterActive ? "ON" : "OFF",
      g_SpatialHooksActive ? "ON" : "OFF", activeSendActive ? "ON" : "OFF",
      bspCacheActive ? "ON" : "OFF");
  printf("%-20s %s\n", "[Synaptix::Engine]", banner);
}

void ZoneEngine::Shutdown() {
  ZoneEngineObservers::g_PreOnLoop.store(nullptr, std::memory_order_release);
  ZoneEngineObservers::g_PostOnLoop.store(nullptr, std::memory_order_release);
  ZoneEngineObservers::g_PostRecvDispatch.store(nullptr,
                                                std::memory_order_release);
  ZoneEngineObservers::g_PostLoadSendMsg.store(nullptr,
                                               std::memory_order_release);
  g_ShuttingDown.store(true, std::memory_order_release);
  SynaptixCore::SetNetLoopOverride(nullptr);
  StopShardedSendWorkers();
  synaptix_engine_shutdown();
  timeEndPeriod(1);
}

namespace ZoneEngineObservers {

void SetPreOnLoopObserver(OnLoopFn fn) {
  g_PreOnLoop.store(fn, std::memory_order_release);
}

void SetPostOnLoopObserver(OnLoopFn fn) {
  g_PostOnLoop.store(fn, std::memory_order_release);
}

void SetPostRecvDispatchObserver(PostRecvDispatchFn fn) {
  g_PostRecvDispatch.store(fn, std::memory_order_release);
}

void SetPostLoadSendMsgObserver(PostLoadSendMsgFn fn) {
  g_PostLoadSendMsg.store(fn, std::memory_order_release);
}

bool ReadSendRingPosition(void *pNetProc, uint16_t socketIndex,
                          uint32_t &outMaxSize, uint32_t &outPushRot,
                          uint32_t &outPushPnt) {
  if (!pNetProc) {
    return false;
  }
  auto *base = static_cast<uint8_t *>(pNetProc);
  const uint16_t maxSock =
      *reinterpret_cast<const uint16_t *>(base + OFF_CNetProcess_SocketMax);
  if (socketIndex >= maxSock) {
    return false;
  }
  auto *pSendArr =
      *reinterpret_cast<uint8_t **>(base + OFF_CNetProcess_SendBufArr);
  if (!pSendArr) {
    return false;
  }
  uint8_t *pNB = pSendArr + static_cast<size_t>(socketIndex) * OFF_NB_Stride;
  auto *csPush = reinterpret_cast<LPCRITICAL_SECTION>(pNB + OFF_NB_CsPush);
  EnterCriticalSection(csPush);
  outMaxSize = *reinterpret_cast<const uint32_t *>(pNB + OFF_NB_MaxSize);
  outPushRot = *reinterpret_cast<const uint32_t *>(pNB + OFF_NB_PushRot);
  outPushPnt = *reinterpret_cast<const uint32_t *>(pNB + OFF_NB_PushPnt);
  LeaveCriticalSection(csPush);
  return outMaxSize > 0;
}

bool ReadProcessUseCrypt(void *pNetProc, bool &outUseCrypt) {
  if (!pNetProc) {
    return false;
  }
  auto *base = static_cast<uint8_t *>(pNetProc);
  void *pCryptor =
      *reinterpret_cast<void **>(base + OFF_CNetProcess_CryptorPtr);
  outUseCrypt =
      (pCryptor != nullptr && *(base + OFF_CNetProcess_UseCrypt) != 0);
  return true;
}

} // namespace ZoneEngineObservers

void ZoneEngine::LogPeriodicStatsIfDue() {
  if (!g_Config.Enabled || g_Config.StatsIntervalSeconds <= 0) {
    return;
  }
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG intervalMs =
      static_cast<ULONGLONG>(g_Config.StatsIntervalSeconds) * 1000ULL;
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
      "[ZoneEngine::Stats] batches=%llu enqueued=%llu unicast=%llu fb=(%llu/%llu) "
      "spatial=(q=%llu scan=%llu skip=%llu) bsp=(%llu/%llu)",
      st.broadcast_batches, st.broadcast_packets_enqueued,
      st.unicast_fast_enqueued, st.broadcast_fallbacks, st.unicast_fallbacks,
      st.spatial_queries, st.spatial_sectors_scanned,
      st.spatial_sectors_skipped, st.bsp_cache_hits, st.bsp_cache_misses);
  SynaptixLog(msg);
}
