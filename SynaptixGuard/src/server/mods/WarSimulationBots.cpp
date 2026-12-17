#include "mods/WarSimulationBots.h"
#include "mods/AuctionHouse.h"
#include "mods/BuffExtension.h"
#include "mods/ItemCollection.h"
#include "mods/NpcBuffer.h"
#include "mods/PartySizeExpansion.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/LicenseManager.h"
#include "lua/Player.h"
#include "protocol/ModNames.h"
#include "protocol/StatUncapProtocol.h"
#include "MinHook.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

extern lua_State* L_Main;

namespace Mods {
namespace WarSimulationBots {

namespace {

// ============================================================================
// Verified Native ZoneServer Offsets & Capacity Constants
// ============================================================================
constexpr uint16_t kMaxPlayers       = 2532;
constexpr uint16_t kMaxBots          = 2532;
constexpr uint16_t kBotIndexBase     = 0x7000;
constexpr uint32_t kBotSerialBase    = 0x7F000000u;
constexpr uint32_t kBitsetWords      = (kMaxBots + 31u) / 32u; // 80 words = 2560 bits

constexpr size_t   kPlayerStride          = 0xC6E0;
constexpr uintptr_t kOffObjIndex          = 0x12;   // CGameObject::m_ObjID.m_wIndex
constexpr uintptr_t kOffObjSerial         = 0x14;   // CGameObject::m_dwObjSerial
constexpr uintptr_t kOffObjLive           = 0x18;   // CGameObject::m_bLive
constexpr uintptr_t kOffObjCurPos         = 0x28;   // CGameObject::m_fCurPos[3] (verified @ 0x993D0)
constexpr uintptr_t kOffObjCurMap         = 0x58;   // CGameObject::m_pCurMap
constexpr uintptr_t kOffObjMapLayer       = 0x68;   // CGameObject::m_wMapLayerIndex

constexpr uintptr_t kOffMapUse            = 0x08;   // CMapData::m_bUse
constexpr uintptr_t kOffMapLevel          = 0x10;   // CMapData::m_Level

constexpr uintptr_t kOffMapOperNum        = 0x18;   // CMapOperation::m_nMapNum (checked fallback via GetMap)
constexpr uintptr_t kOffNetSocketArr      = 0x20;   // CNetProcess::m_NetSocket
constexpr uintptr_t kOffSocketStride      = 0x98;
constexpr uintptr_t kOffSocketAccept      = 0x35;
constexpr uintptr_t kOffSendBufArr        = 0x10750; // CNetProcess::m_pSendBuffer
constexpr uintptr_t kOffNBStride          = 0x78;
constexpr uintptr_t kOffNBMaxSize         = 0x00;
constexpr uintptr_t kOffNBPopRot          = 0x08;
constexpr uintptr_t kOffNBPopPnt          = 0x0C;
constexpr uintptr_t kOffNBPushRot         = 0x10;
constexpr uintptr_t kOffNBPushPnt         = 0x14;

constexpr int      kGridDim               = 64;
constexpr float    kGridCellSize          = 24.0f;
constexpr float    kPi                    = 3.14159265f;

// ============================================================================
// Exact Wire Structures (#pragma pack(push, 1))
// ============================================================================
#pragma pack(push, 1)

struct WireModelPart {
    uint16_t wPartIndex;
    uint8_t  byLv;
};
static_assert(sizeof(WireModelPart) == 3, "WireModelPart must be 3 bytes");

struct WireOtherNewViewZocl {
    uint16_t wIndex;
    uint32_t dwSerial;
    uint16_t wEquipVer;
    int16_t  zPos[3];
    uint8_t  byRaceCode;
    uint8_t  byViewType;
    uint64_t dwStateFlag;
    uint64_t dwStateFlagEx;
    uint16_t wLastEffectCode;
    uint8_t  byColor;
};
static_assert(sizeof(WireOtherNewViewZocl) == 35, "WireOtherNewViewZocl must be 35 bytes");

struct WireOtherShapeAllZocl {
    uint16_t      wIndex;
    uint32_t      dwSerial;
    uint16_t      wEquipVer;
    uint8_t       byCashChangeStateFlag;
    uint8_t       byRecIndex;
    uint8_t       byFaceIndex;
    uint8_t       byHairIndex;
    WireModelPart ModelPerPart[8];
    uint8_t       byUserGrade;
    uint32_t      dwGuildSerial;
    char          wszName[17];
    uint8_t       byColor;
    uint8_t       byHonorGuildRank;
    uint8_t       bySpecialPart;
    uint8_t       byFrameIndex;
    uint8_t       byUnitPartIndex[6];
};
static_assert(sizeof(WireOtherShapeAllZocl) == 68, "WireOtherShapeAllZocl must be 68 bytes");
static_assert(offsetof(WireOtherShapeAllZocl, bySpecialPart) == 60, "bySpecialPart offset must be 60");
constexpr uint16_t kShapeAllNormalSize = 62; // _other_shape_all_zocl::size when bySpecialPart == 0xFF

struct WireOtherShapePartZocl {
    uint16_t      wIndex;
    uint32_t      dwSerial;
    uint16_t      wEquipVer;
    uint8_t       byCashChangeStateFlag;
    WireModelPart ModelPerPart[8];
    uint8_t       byHonorGuildRank;
    uint8_t       bySpecialPart;
    uint8_t       byFrameIndex;
    uint8_t       byUnitPartIndex[6];
};
static_assert(sizeof(WireOtherShapePartZocl) == 42, "WireOtherShapePartZocl must be 42 bytes");
static_assert(offsetof(WireOtherShapePartZocl, bySpecialPart) == 34, "bySpecialPart offset must be 34");
constexpr uint16_t kShapePartNormalSize = 36; // _other_shape_part_zocl::size when bySpecialPart == 0xFF

struct WireOtherShapeRequestClzo {
    uint16_t wIndex;
    uint8_t  byReqType;
    uint8_t  byCashChangeStateFlag;
};
static_assert(sizeof(WireOtherShapeRequestClzo) == 4, "WireOtherShapeRequestClzo must be 4 bytes");

struct WirePlayerRealMoveZocl {
    uint16_t wIndex;
    uint32_t dwSerial;
    uint16_t dwEquipVer;
    uint8_t  byRaceCode;
    int16_t  zCur[3];
    int16_t  zTar[2];
    uint16_t wLastEffectCode;
    uint64_t dwStateFlag;
    uint64_t dwStateFlagEx;
    int16_t  nAddSpeed;
    uint8_t  byDirect;
    uint8_t  byColor;
};
static_assert(sizeof(WirePlayerRealMoveZocl) == 41, "WirePlayerRealMoveZocl must be 41 bytes");

struct WirePlayerStopZocl {
    uint32_t dwSerial;
    int16_t  zCur[3];
};
static_assert(sizeof(WirePlayerStopZocl) == 10, "WirePlayerStopZocl must be 10 bytes");

struct WirePlayerDieZocl {
    uint16_t wIndex;
    uint32_t dwSerial;
};
static_assert(sizeof(WirePlayerDieZocl) == 6, "WirePlayerDieZocl must be 6 bytes");

struct WirePlayerDestroyZocl {
    uint16_t wIndex;
    uint32_t dwSerial;
    uint8_t  byState;
};
static_assert(sizeof(WirePlayerDestroyZocl) == 7, "WirePlayerDestroyZocl must be 7 bytes");

struct WireAttackDamList16 {
    uint8_t  byDstID;
    uint32_t dwDstSerial;
    uint16_t wDamage;
    uint8_t  bActive;
    uint16_t wActiveDamage;
};
static_assert(sizeof(WireAttackDamList16) == 10, "Native DamList must be 10 bytes");

struct WireObjectRealFixPositionZocl {
    uint8_t  byObjKind;
    uint8_t  byObjID;
    uint16_t wIndex;
    uint32_t dwSerial;
};
static_assert(sizeof(WireObjectRealFixPositionZocl) == 8, "WireObjectRealFixPositionZocl must be 8 bytes");

#pragma pack(pop)

// ============================================================================
// Verified Lv 75 Beelzebub Equipment & Combat Preset Table (script/*.dat)
// ============================================================================
enum class BotClassKind : uint8_t {
    Warrior = 0,
    Tank    = 1,
    Ranger  = 2,
    Mage    = 3,
    Launcher = 4
};

struct BotPreset {
    uint8_t      raceGroup;     // 0=Bellato, 1=Cora, 2=Accretia
    uint8_t      raceCodeMale;  // 0, 2, 4
    uint8_t      raceCodeFem;   // 1, 3, 4
    BotClassKind classKind;
    const char*  className;
    uint16_t     armorIdx;      // Shared across Upper, Lower, Gloves, Shoes
    uint16_t     helmetIdx;
    uint16_t     shieldIdx;     // 0xFFFF if none
    uint16_t     weaponIdx;
    uint16_t     cloakIdx;
    uint16_t     bulletIdx;     // 0xFFFF if melee/staff
    float        attackRange;   // meters
    uint8_t      attackMode;    // 0=Melee(Gen+Skill), 1=Ranged(Gen+Skill), 2=Force
    uint16_t     skills[4];
    uint8_t      skillCount;
};

static const BotPreset kPresets[] = {
    // Bellato (raceGroup = 0, Cloak 74 = ikbb075)
    { 0, 0, 1, BotClassKind::Warrior,  "warrior",  7424, 7757, 0xFFFF, 10388,  74, 0xFFFF,  3.2f, 0, { 0, 1, 6, 12 },    4 },
    { 0, 0, 1, BotClassKind::Tank,     "tank",     7424, 7757,   1833, 10387,  74, 0xFFFF,  3.0f, 0, { 0, 1, 6, 0 },     3 },
    { 0, 0, 1, BotClassKind::Ranger,   "ranger",   7425, 7758, 0xFFFF, 10394,  74,     14, 22.0f, 1, { 24, 30, 36, 0 },  3 },
    { 0, 0, 1, BotClassKind::Mage,     "mage",     7426, 7759, 0xFFFF, 10391,  74, 0xFFFF, 22.0f, 2, { 26, 35, 49, 81 }, 4 },

    // Cora (raceGroup = 1, Cloak 330 = ikcc075)
    { 1, 2, 3, BotClassKind::Warrior,  "warrior",  7427, 7760, 0xFFFF, 10392, 330, 0xFFFF,  3.5f, 0, { 0, 2, 6, 12 },    4 },
    { 1, 2, 3, BotClassKind::Tank,     "tank",     7427, 7760,   1833, 10387, 330, 0xFFFF,  3.0f, 0, { 0, 1, 6, 0 },     3 },
    { 1, 2, 3, BotClassKind::Ranger,   "ranger",   7428, 7761, 0xFFFF, 10393, 330,      0, 24.0f, 1, { 24, 30, 31, 37 }, 4 },
    { 1, 2, 3, BotClassKind::Mage,     "mage",     7429, 7762, 0xFFFF, 10391, 330, 0xFFFF, 22.0f, 2, { 26, 44, 65, 81 }, 4 },

    // Accretia (raceGroup = 2, Cloak 586 = ikaa075, no female code -> 4)
    { 2, 4, 4, BotClassKind::Warrior,  "warrior",  7430, 7763, 0xFFFF, 10389, 586, 0xFFFF,  3.2f, 0, { 0, 1, 6, 14 },    4 },
    { 2, 4, 4, BotClassKind::Tank,     "tank",     7430, 7763,   1834, 10387, 586, 0xFFFF,  3.0f, 0, { 0, 1, 6, 0 },     3 },
    { 2, 4, 4, BotClassKind::Ranger,   "ranger",   7431, 7764, 0xFFFF, 10394, 586,     14, 22.0f, 1, { 24, 30, 36, 0 },  3 },
    { 2, 4, 4, BotClassKind::Launcher, "launcher", 7432, 7765, 0xFFFF, 10395, 586,      7, 25.0f, 1, { 30, 36, 37, 0 },  3 },
};
constexpr size_t kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

// ============================================================================
// Simulation Data Structures
// ============================================================================
enum class BotState : uint8_t {
    Idle   = 0,
    Moving = 1,
    Combat = 2,
    Dead   = 3
};

enum class VisibilityMode : uint8_t {
    CasterOnly = 0,
    PublicAll  = 1
};

struct PolicyConfig {
    bool     enabled                  = true;
    uint16_t maxBots                  = kMaxBots;
    uint8_t  requiredGrade            = 2;
    uint8_t  movementUpdateHz         = 5;
    float    moveSpeedMetersPerSec    = 5.5f;
    uint32_t combatIntervalMs         = 1400;
    bool     infiniteHp               = false;
    uint32_t botMaxHp                 = 120000;
    uint32_t damageGenMin             = 7500;
    uint32_t damageGenMax             = 13500;
    uint32_t damageSkillMin           = 13000;
    uint32_t damageSkillMax           = 22000;
    uint32_t damageForceMin           = 15000;
    uint32_t damageForceMax           = 26000;
    uint8_t  critChancePct            = 20;
    float    critMultiplier           = 1.5f;
    uint32_t autoResurrectDelayMs     = 10000;
    uint32_t keepaliveIntervalMs      = 4000;
    float    scatterRadiusMin         = 10.0f;
    float    scatterRadiusMax         = 30.0f;
    float    defaultSpawnScatterSmall = 80.0f;
    float    defaultSpawnScatterMass  = 900.0f;
    float    defaultViewRadius        = 0.0f; // 0.0 = unlimited AOI
    uint32_t observerBufferWatermark  = 8000;
    uint32_t observerSpawnWatermark   = 16000;
    uint32_t tickByteBudgetPerObs     = 4096;
    bool     useStatUncapDamage       = false;
    std::vector<std::string> names[3];
};

struct BotSlot {
    bool         active          = false;
    bool         clearing        = false;
    uint8_t      generation      = 1;
    uint8_t      presetIdx       = 0;
    uint8_t      raceGroup       = 0;
    uint8_t      raceCode        = 0;
    uint8_t      attackStep      = 0;
    uint16_t     wIndex          = 0;
    uint32_t     dwSerial        = 0;
    uint16_t     wEquipVer       = 1;
    BotState     state           = BotState::Idle;
    uint32_t     hp              = 120000;
    uint32_t     maxHp           = 120000;
    void*        pMap            = nullptr;
    uint16_t     layerIndex      = 0;
    float        pos[3]          = { 0.0f, 0.0f, 0.0f };
    float        tarPos[3]       = { 0.0f, 0.0f, 0.0f };
    float        anchorPos[3]    = { 0.0f, 0.0f, 0.0f };
    uint16_t     targetSlot      = 0xFFFF;
    uint64_t     nextAttackMs    = 0;
    uint64_t     nextMoveSendMs  = 0;
    uint64_t     nextKeepaliveMs = 0;
    uint64_t     deadUntilMs     = 0;
    uint64_t     clearStartMs    = 0;
    char         name[17]        = {};
};

struct ObserverState {
    bool     initialized = false;
    uint32_t lastSerial  = 0;
    void*    lastMap     = nullptr;
    uint16_t lastLayer   = 0;
    uint32_t seenMask[kBitsetWords]             = {};
    uint32_t movePendingMask[kBitsetWords]      = {};
    uint32_t keepalivePendingMask[kBitsetWords] = {};
    uint16_t spawnCursor     = 0;
    uint16_t moveCursor      = 0;
    uint16_t keepaliveCursor = 0;

    static bool TestBit(const uint32_t* mask, uint16_t slot) {
        return (mask[slot >> 5] & (1u << (slot & 31))) != 0;
    }
    static void WriteBit(uint32_t* mask, uint16_t slot, bool enabled) {
        if (enabled) mask[slot >> 5] |= (1u << (slot & 31));
        else mask[slot >> 5] &= ~(1u << (slot & 31));
    }

    bool HasSeen(uint16_t slot) const { return TestBit(seenMask, slot); }
    void SetSeen(uint16_t slot, bool seen) {
        WriteBit(seenMask, slot, seen);
        if (!seen) {
            WriteBit(movePendingMask, slot, false);
            WriteBit(keepalivePendingMask, slot, false);
        }
    }
    bool HasMovePending(uint16_t slot) const { return TestBit(movePendingMask, slot); }
    void SetMovePending(uint16_t slot, bool pending) { WriteBit(movePendingMask, slot, pending); }
    bool HasKeepalivePending(uint16_t slot) const { return TestBit(keepalivePendingMask, slot); }
    void SetKeepalivePending(uint16_t slot, bool pending) { WriteBit(keepalivePendingMask, slot, pending); }

    void ClearAllSeen() {
        std::memset(seenMask, 0, sizeof(seenMask));
        std::memset(movePendingMask, 0, sizeof(movePendingMask));
        std::memset(keepalivePendingMask, 0, sizeof(keepalivePendingMask));
    }
    uint16_t CountSeen() const {
        uint32_t total = 0;
        for (uint32_t w = 0; w < kBitsetWords; ++w) {
            uint32_t v = seenMask[w];
            if (!v) continue;
            v = v - ((v >> 1) & 0x55555555u);
            v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
            total += (((v + (v >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
        }
        return static_cast<uint16_t>(total);
    }
};

struct TelemetryStats {
    uint64_t lastGridUs          = 0;
    uint64_t lastAiUs            = 0;
    uint64_t lastSyncUs          = 0;
    uint64_t lastTickTotalUs     = 0;
    uint32_t lastBytesSent       = 0;
    uint32_t lastPeakBufferQueue = 0;
    uint32_t watermarkSkipsTick  = 0;
    uint32_t watermarkSkipsTotal = 0;
    uint32_t packetsSentWindow   = 0;
    uint32_t packetsPerSec       = 0;
    uint64_t ppsWindowStartMs    = 0;
    uint16_t lastVisibleCaster   = 0;
};

// ============================================================================
// Global Runtime State
// ============================================================================
static PolicyConfig         g_Policy;
static BotSlot              g_Bots[kMaxBots];
static ObserverState        g_Observers[kMaxPlayers];
static uint16_t             g_OnlineObservers[kMaxPlayers];
static uint16_t             g_OnlineObsCount = 0;
static uint32_t             g_ObsTickBytes[kMaxPlayers];
static TelemetryStats       g_Telemetry;

static int16_t              g_CellHead[kGridDim * kGridDim];
static int16_t              g_NextInCell[kMaxBots];

static VisibilityMode       g_Visibility        = VisibilityMode::CasterOnly;
static bool                 g_ActionRunning     = false;
static float                g_RuntimeViewRadius = 0.0f;
static uint16_t             g_MaxActiveSlot     = 0;
static uint16_t             g_CasterIndex       = 0xFFFF;
static uint32_t             g_CasterSerial      = 0;
static uint64_t             g_LastTickMs        = 0;
static uint32_t             g_RngState          = 0x13579BDFu;
static bool                 g_HooksInstalled    = false;
static std::recursive_mutex g_SimMutex;

// Native function pointers
typedef void(__fastcall* tMainThreadOnRun)(void* pMainThread);
typedef char(__fastcall* tOtherShapeRequest)(void* pThis, int n, void* pBuf);
typedef char(__fastcall* tProcessCheatCommand)(void* pOne, char* pwszCommand);
typedef int(__fastcall*  tLoadSendMsgRaw)(void* pNetProc, uint32_t dwClientIndex, uint8_t* pbyType, char* szMsg, uint16_t nLen);
typedef int(__fastcall*  tGetNextYposForServer)(void* pLevel, float* pfCur, float* pfOutY);
typedef char(__fastcall* tMapDataIsMapIn)(void* pMap, float* fPos);
typedef void(__fastcall* tSendDataChatTrans)(void* pPlayer, int a2, unsigned int a3, unsigned int a4, int a5, char* msg, unsigned int a7, void* a8);
typedef int(__fastcall*  tMapOperGetMapIdx)(void* pMapOper, void* pMap);

static tMainThreadOnRun     OriginalMainThreadOnRun     = nullptr;
static tOtherShapeRequest   OriginalOtherShapeRequest   = nullptr;
static tProcessCheatCommand OriginalProcessCheatCommand = nullptr;

// ============================================================================
// Fast Deterministic PRNG & Utility Helpers
// ============================================================================
template <typename T>
static T ClampVal(T v, T lo, T hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static uint32_t NextRand() {
    uint32_t x = g_RngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_RngState = x ? x : 0x9E3779B9u;
    return g_RngState;
}

static uint32_t RandRangeU32(uint32_t lo, uint32_t hi) {
    if (hi <= lo) return lo;
    return lo + (NextRand() % (hi - lo + 1u));
}

static float RandRangeFloat(float lo, float hi) {
    if (hi <= lo) return lo;
    float unit = static_cast<float>(NextRand() & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu);
    return lo + unit * (hi - lo);
}

static int16_t FloatToWireShort(float v) {
    float clamped = ClampVal(v, -32760.0f, 32760.0f);
    return static_cast<int16_t>(clamped);
}

static uint64_t QueryMicrosecondsNow() {
    static LARGE_INTEGER freq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return freq.QuadPart ? static_cast<uint64_t>((now.QuadPart * 1000000ULL) / freq.QuadPart) : 0ULL;
}

// ============================================================================
// ZoneServer Native Memory Accessors & Safe Pacing
// ============================================================================
static uintptr_t ExeBase() {
    return SynaptixCore::GetExeBase();
}

static uint8_t* GetPlayerPtr(uint16_t idx) {
    if (idx >= kMaxPlayers) return nullptr;
    uintptr_t base = ExeBase();
    if (!base) return nullptr;
    return reinterpret_cast<uint8_t*>(base + RVA::g_Player + static_cast<size_t>(idx) * kPlayerStride);
}

static bool IsPlayerOnline(const uint8_t* pPlayer) {
    if (!pPlayer) return false;
    if (*(pPlayer + Offset::GMFlag) == 0) return false; // m_bOper
    if (*(pPlayer + kOffObjLive) == 0) return false;    // m_bLive
    return *reinterpret_cast<void* const*>(pPlayer + kOffObjCurMap) != nullptr;
}

static void ReadPlayerTransform(const uint8_t* pPlayer, void*& outMap, uint16_t& outLayer, float outPos[3], uint32_t& outSerial) {
    outMap    = *reinterpret_cast<void* const*>(pPlayer + kOffObjCurMap);
    outLayer  = *reinterpret_cast<const uint16_t*>(pPlayer + kOffObjMapLayer);
    outSerial = *reinterpret_cast<const uint32_t*>(pPlayer + kOffObjSerial);
    const float* cur = reinterpret_cast<const float*>(pPlayer + kOffObjCurPos);
    outPos[0] = cur[0];
    outPos[1] = cur[1];
    outPos[2] = cur[2];
}

static void* GetNetProcess() {
    uintptr_t base = ExeBase();
    if (!base) return nullptr;
    void* pNetProc = *reinterpret_cast<void**>(base + RVA::g_NetProcess);
    if (!pNetProc || IsBadReadPtr(pNetProc, sizeof(void*))) return nullptr;
    return pNetProc;
}

static uint32_t GetObserverQueuedBytes(void* pNetProc, uint16_t obsIdx) {
    if (!pNetProc || obsIdx >= kMaxPlayers) return 0xFFFFFFFFu;

    uint8_t* pBase = static_cast<uint8_t*>(pNetProc);
    uint8_t* pSockets = *reinterpret_cast<uint8_t**>(pBase + kOffNetSocketArr);
    uint8_t* pSendBuf = *reinterpret_cast<uint8_t**>(pBase + kOffSendBufArr);
    if (!pSockets || !pSendBuf) return 0xFFFFFFFFu;

    uint8_t* pSock = pSockets + static_cast<size_t>(obsIdx) * kOffSocketStride;
    if (*(pSock + kOffSocketAccept) == 0) return 0xFFFFFFFFu;

    const uint8_t* pNB = pSendBuf + static_cast<size_t>(obsIdx) * kOffNBStride;
    int32_t maxSz   = static_cast<int32_t>(*reinterpret_cast<const uint32_t*>(pNB + kOffNBMaxSize));
    int32_t popRot  = *reinterpret_cast<const volatile int32_t*>(pNB + kOffNBPopRot);
    int32_t popPnt  = *reinterpret_cast<const volatile int32_t*>(pNB + kOffNBPopPnt);
    int32_t pushRot = *reinterpret_cast<const volatile int32_t*>(pNB + kOffNBPushRot);
    int32_t pushPnt = *reinterpret_cast<const volatile int32_t*>(pNB + kOffNBPushPnt);

    if (maxSz <= 0) maxSz = 40000;
    int32_t gap = pushPnt - popPnt + maxSz * (pushRot - popRot);
    return (gap < 0) ? 0u : static_cast<uint32_t>(gap);
}

static bool SendRawToObserver(void* pNetProc, uint16_t obsIdx, uint8_t type0, uint8_t type1,
                              const void* payload, uint16_t payloadLen, uint32_t& tickBytesObs, bool critical) {
    if (!pNetProc || obsIdx >= kMaxPlayers || !payload) return false;

    uint32_t queued = GetObserverQueuedBytes(pNetProc, obsIdx);
    if (queued == 0xFFFFFFFFu) return false;

    if (queued > g_Telemetry.lastPeakBufferQueue) {
        g_Telemetry.lastPeakBufferQueue = queued;
    }

    uint32_t watermark = critical ? g_Policy.observerSpawnWatermark : g_Policy.observerBufferWatermark;
    if (watermark > 0 && queued >= watermark) {
        ++g_Telemetry.watermarkSkipsTick;
        ++g_Telemetry.watermarkSkipsTotal;
        return false;
    }

    if (tickBytesObs + payloadLen > g_Policy.tickByteBudgetPerObs && tickBytesObs > 0) {
        return false;
    }

    uintptr_t base = ExeBase();
    auto fnLoadSend = reinterpret_cast<tLoadSendMsgRaw>(base + RVA::LoadSendMsg_Raw);
    if (!fnLoadSend) return false;

    uint8_t msgType[2] = { type0, type1 };
    int ok = fnLoadSend(pNetProc, obsIdx, msgType, const_cast<char*>(static_cast<const char*>(payload)), payloadLen);
    if (ok == 0) {
        return false;
    }

    tickBytesObs += static_cast<uint32_t>(payloadLen + 22u);
    g_Telemetry.lastBytesSent += static_cast<uint32_t>(payloadLen + 22u);
    ++g_Telemetry.packetsSentWindow;
    return true;
}

static bool SendDirectShapeReply(uint16_t clientIdx, uint8_t type0, uint8_t type1, const void* payload, uint16_t payloadLen) {
    void* pNetProc = GetNetProcess();
    if (!pNetProc || clientIdx >= kMaxPlayers || !payload) return false;
    uintptr_t base = ExeBase();
    auto fnLoadSend = reinterpret_cast<tLoadSendMsgRaw>(base + RVA::LoadSendMsg_Raw);
    if (!fnLoadSend) return false;

    uint8_t msgType[2] = { type0, type1 };
    return fnLoadSend(pNetProc, clientIdx, msgType, const_cast<char*>(static_cast<const char*>(payload)), payloadLen) != 0;
}

static bool TrySnapTerrainPos(void* pMap, float x, float baseY, float z, float& outY, bool wideSearch) {
    if (!pMap) return false;
    uintptr_t base = ExeBase();
    auto fnGetNextY = reinterpret_cast<tGetNextYposForServer>(base + RVA::CLevel_GetNextYposForServer);
    auto fnIsMapIn  = reinterpret_cast<tMapDataIsMapIn>(base + RVA::MapData_IsMapIn);
    if (!fnGetNextY) return false;

    void* pLevel = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(pMap) + kOffMapLevel);
    const float offsetsSmall[2] = { 0.0f, 35.0f };
    const float offsetsWide[6]  = { 0.0f, 60.0f, -60.0f, 120.0f, -120.0f, 200.0f };
    const float* probes = wideSearch ? offsetsWide : offsetsSmall;
    const int probeCount = wideSearch ? 6 : 2;

    for (int p = 0; p < probeCount; ++p) {
        float cur[3] = { x, baseY + probes[p], z };
        float testY = baseY;
        if (fnGetNextY(pLevel, cur, &testY) != 0) {
            float cand[3] = { x, testY, z };
            if (!fnIsMapIn || fnIsMapIn(pMap, cand) != 0) {
                outY = testY;
                return true;
            }
        }
    }
    return false;
}

static float SnapTerrainY(void* pMap, float x, float fallbackY, float z) {
    float y = fallbackY;
    TrySnapTerrainPos(pMap, x, fallbackY, z, y, false);
    return y;
}

static void SampleValidScatterPos(void* pMap, const float anchor[3], float maxRadius, float outPos[3]) {
    float tryRadius = maxRadius;
    for (int attempt = 0; attempt < 12; ++attempt) {
        float r     = tryRadius * std::sqrt(RandRangeFloat(0.01f, 1.0f));
        float theta = RandRangeFloat(0.0f, 2.0f * kPi);
        float sx    = anchor[0] + r * std::cos(theta);
        float sz    = anchor[2] + r * std::sin(theta);
        float sy    = anchor[1];
        if (TrySnapTerrainPos(pMap, sx, anchor[1], sz, sy, true)) {
            outPos[0] = sx;
            outPos[1] = sy;
            outPos[2] = sz;
            return;
        }
        if ((attempt & 1) == 1 && tryRadius > 20.0f) {
            tryRadius *= 0.65f;
        }
    }

    // Last resort: close offset around known-good anchor
    float theta = RandRangeFloat(0.0f, 2.0f * kPi);
    outPos[0] = anchor[0] + 4.0f * std::cos(theta);
    outPos[2] = anchor[2] + 4.0f * std::sin(theta);
    outPos[1] = SnapTerrainY(pMap, outPos[0], anchor[1], outPos[2]);
}

static void* ResolveFallbackMapAndAnchor(float outPos[3], uint16_t& outLayer) {
    if (g_CasterIndex < kMaxPlayers) {
        const uint8_t* pCaster = GetPlayerPtr(g_CasterIndex);
        if (IsPlayerOnline(pCaster)) {
            void* pMap = nullptr;
            uint32_t serial = 0;
            ReadPlayerTransform(pCaster, pMap, outLayer, outPos, serial);
            if (serial == g_CasterSerial && pMap) {
                return pMap;
            }
        }
    }

    for (uint16_t i = 0; i < kMaxPlayers; ++i) {
        const uint8_t* pPlayer = GetPlayerPtr(i);
        if (IsPlayerOnline(pPlayer)) {
            void* pMap = nullptr;
            uint32_t serial = 0;
            ReadPlayerTransform(pPlayer, pMap, outLayer, outPos, serial);
            g_CasterIndex = i;
            g_CasterSerial = serial;
            return pMap;
        }
    }
    return nullptr;
}

static void SendFeedback(void* pPlayer, const char* text) {
    if (!text) return;
    if (pPlayer) {
        uintptr_t base = ExeBase();
        auto fnChat = reinterpret_cast<tSendDataChatTrans>(base + RVA::SendData_ChatTrans);
        if (fnChat) {
            char buf[256] = {};
            snprintf(buf, sizeof(buf), "%s", text);
            fnChat(pPlayer, 0, 0xFFFFFFFFu, 0xFFu, 0, buf, 0xFFu, nullptr);
        }
    }
    if (std::strncmp(text, "[WarSimulationBots]", 19) == 0) {
        printf("%s\n", text);
    } else {
        printf("[WarSimulationBots] %s\n", text);
    }
}

// ============================================================================
// Packet Builders (All Verified Wire Formats)
// ============================================================================
static void FillModelParts(const BotPreset& preset, WireModelPart outParts[8]) {
    // ZoneServer order: 0=Upper, 1=Lower, 2=Gloves, 3=Shoes, 4=Helmet, 5=Shield, 6=Weapon, 7=Cloak
    for (int i = 0; i < 4; ++i) {
        outParts[i].wPartIndex = preset.armorIdx;
        outParts[i].byLv       = 7;
    }
    outParts[4].wPartIndex = preset.helmetIdx;
    outParts[4].byLv       = 7;
    outParts[5].wPartIndex = preset.shieldIdx;
    outParts[5].byLv       = (preset.shieldIdx != 0xFFFF) ? 7 : 0;
    outParts[6].wPartIndex = preset.weaponIdx;
    outParts[6].byLv       = (preset.weaponIdx != 0xFFFF) ? 7 : 0;
    outParts[7].wPartIndex = preset.cloakIdx;
    outParts[7].byLv       = 0;
}

static bool SendNewViewPacket(void* pNetProc, uint16_t obsIdx, const BotSlot& bot, uint32_t& tickBytesObs) {
    WireOtherNewViewZocl pkt{};
    pkt.wIndex          = bot.wIndex;
    pkt.dwSerial        = bot.dwSerial;
    pkt.wEquipVer       = bot.wEquipVer;
    pkt.zPos[0]         = FloatToWireShort(bot.pos[0]);
    pkt.zPos[1]         = FloatToWireShort(bot.pos[1]);
    pkt.zPos[2]         = FloatToWireShort(bot.pos[2]);
    pkt.byRaceCode      = bot.raceCode;
    pkt.byViewType      = 0;
    pkt.dwStateFlag     = 0;
    pkt.dwStateFlagEx   = 0;
    pkt.wLastEffectCode = 0xFFFF;
    pkt.byColor         = 0;
    return SendRawToObserver(pNetProc, obsIdx, 3, 36, &pkt, sizeof(pkt), tickBytesObs, true);
}

static bool SendDestroyPacket(void* pNetProc, uint16_t obsIdx, const BotSlot& bot, uint32_t& tickBytesObs) {
    WirePlayerDestroyZocl pkt{};
    pkt.wIndex   = bot.wIndex;
    pkt.dwSerial = bot.dwSerial;
    pkt.byState  = 0;
    return SendRawToObserver(pNetProc, obsIdx, 3, 22, &pkt, sizeof(pkt), tickBytesObs, true);
}

static bool SendRealMovePacket(void* pNetProc, uint16_t obsIdx, const BotSlot& bot, uint32_t& tickBytesObs) {
    WirePlayerRealMoveZocl pkt{};
    pkt.wIndex          = bot.wIndex;
    pkt.dwSerial        = bot.dwSerial;
    pkt.dwEquipVer      = bot.wEquipVer;
    pkt.byRaceCode      = bot.raceCode;
    pkt.zCur[0]         = FloatToWireShort(bot.pos[0]);
    pkt.zCur[1]         = FloatToWireShort(bot.pos[1]);
    pkt.zCur[2]         = FloatToWireShort(bot.pos[2]);
    pkt.zTar[0]         = FloatToWireShort(bot.tarPos[0]);
    pkt.zTar[1]         = FloatToWireShort(bot.tarPos[2]);
    pkt.wLastEffectCode = 0xFFFF;
    pkt.dwStateFlag     = 0;
    pkt.dwStateFlagEx   = 0;
    pkt.nAddSpeed       = 0;
    pkt.byDirect        = 0;
    pkt.byColor         = 0;
    return SendRawToObserver(pNetProc, obsIdx, 4, 21, &pkt, sizeof(pkt), tickBytesObs, false);
}

static bool SendRealFixKeepalivePacket(void* pNetProc, uint16_t obsIdx, const BotSlot& bot, uint32_t& tickBytesObs) {
    WireObjectRealFixPositionZocl pkt{};
    pkt.byObjKind = 0;
    pkt.byObjID   = 0;
    pkt.wIndex    = bot.wIndex;
    pkt.dwSerial  = bot.dwSerial;
    return SendRawToObserver(pNetProc, obsIdx, 4, 10, &pkt, sizeof(pkt), tickBytesObs, false);
}

static void BroadcastToSeeingObservers(uint16_t slotIdx, uint8_t type0, uint8_t type1,
                                     const void* payload, uint16_t payloadLen, bool critical) {
    void* pNetProc = GetNetProcess();
    if (!pNetProc || !payload) return;

    for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
        uint16_t obsIdx = g_OnlineObservers[k];
        if (!g_Observers[obsIdx].initialized || !g_Observers[obsIdx].HasSeen(slotIdx)) continue;
        SendRawToObserver(pNetProc, obsIdx, type0, type1, payload, payloadLen, g_ObsTickBytes[obsIdx], critical);
    }
}

static void BroadcastDieToSeeingObservers(const BotSlot& bot, uint16_t slotIdx) {
    WirePlayerDieZocl pkt{};
    pkt.wIndex   = bot.wIndex;
    pkt.dwSerial = bot.dwSerial;
    BroadcastToSeeingObservers(slotIdx, 3, 23, &pkt, sizeof(pkt), true);
}

static void BroadcastCombatPacket(const BotSlot& attacker, const BotSlot& target, uint16_t slotIdx,
                                  uint8_t subCmd, uint16_t skillOrForceIdx, uint32_t damage, bool isCrit) {
    void* pNetProc = GetNetProcess();
    if (!pNetProc) return;

    const BotPreset& preset = kPresets[attacker.presetIdx];
    uint8_t buffer[64] = {};
    uint16_t headerLen = 0;

    if (subCmd == 7) {
        _attack_gen_result_zocl_header_32 hdr{};
        hdr.byAtterID     = 0;
        hdr.dwAtterSerial = attacker.dwSerial;
        hdr.byAttackPart  = 0;
        hdr.wBulletIndex  = preset.bulletIdx;
        hdr.bCritical     = isCrit ? 1 : 0;
        hdr.bWPActive     = 0;
        hdr.byListNum     = 1;
        headerLen = sizeof(hdr);
        std::memcpy(buffer, &hdr, headerLen);
    } else if (subCmd == 8) {
        _attack_skill_result_zocl_header_32 hdr{};
        hdr.byAtterID       = 0;
        hdr.dwAtterSerial   = attacker.dwSerial;
        hdr.byEffectCode    = 0;
        hdr.wSkillIndex     = skillOrForceIdx;
        hdr.bySkillLv       = 7;
        hdr.byAttackPart    = 0;
        hdr.wBulletIndex    = preset.bulletIdx;
        hdr.bCritical       = isCrit ? 1 : 0;
        hdr.zAttackPos[0]   = FloatToWireShort(target.pos[0]);
        hdr.zAttackPos[1]   = FloatToWireShort(target.pos[2]);
        hdr.bWPActive       = 0;
        hdr.byListNum       = 1;
        headerLen = sizeof(hdr);
        std::memcpy(buffer, &hdr, headerLen);
    } else {
        _attack_force_result_zocl_header_32 hdr{};
        hdr.byAtterID     = 0;
        hdr.dwAtterSerial = attacker.dwSerial;
        hdr.byForceIndex  = static_cast<uint8_t>(skillOrForceIdx & 0xFFu);
        hdr.byForceLv     = 7;
        hdr.zAreaPos[0]   = FloatToWireShort(target.pos[0]);
        hdr.zAreaPos[1]   = FloatToWireShort(target.pos[2]);
        hdr.byAttackPart  = 0;
        hdr.bCritical     = isCrit ? 1 : 0;
        hdr.bWPActive     = 0;
        hdr.byListNum     = 1;
        headerLen = sizeof(hdr);
        std::memcpy(buffer, &hdr, headerLen);
    }

    uint16_t damLen = 0;
    if (g_Policy.useStatUncapDamage) {
        _attack_dam_list_t_32 dam{};
        dam.byDstID        = 0;
        dam.dwDstSerial    = target.dwSerial;
        dam.dwDamage       = damage;
        dam.bActive        = 0;
        dam.dwActiveDamage = 0;
        damLen = sizeof(dam);
        std::memcpy(buffer + headerLen, &dam, damLen);
    } else {
        WireAttackDamList16 dam{};
        dam.byDstID       = 0;
        dam.dwDstSerial   = target.dwSerial;
        dam.wDamage       = static_cast<uint16_t>(ClampVal<uint32_t>(damage, 1u, 65535u));
        dam.bActive       = 0;
        dam.wActiveDamage = 0;
        damLen = sizeof(dam);
        std::memcpy(buffer + headerLen, &dam, damLen);
    }

    const uint16_t totalLen = headerLen + damLen;
    BroadcastToSeeingObservers(slotIdx, 5, subCmd, buffer, totalLen, false);
}

// ============================================================================
// Spatial Grid & Combat / Movement AI
// ============================================================================
static void ComputeGridCell(float x, float z, int& outGx, int& outGz) {
    int gx = static_cast<int>(std::floor(x / kGridCellSize));
    int gz = static_cast<int>(std::floor(z / kGridCellSize));
    outGx = ((gx % kGridDim) + kGridDim) % kGridDim;
    outGz = ((gz % kGridDim) + kGridDim) % kGridDim;
}

static void RebuildSpatialGrid() {
    std::memset(g_CellHead, -1, sizeof(g_CellHead));
    g_MaxActiveSlot = 0;
    for (uint16_t i = 0; i < kMaxBots; ++i) {
        g_NextInCell[i] = -1;
        if (!g_Bots[i].active) continue;
        g_MaxActiveSlot = i;
        if (g_Bots[i].state == BotState::Dead) continue;

        int gx = 0, gz = 0;
        ComputeGridCell(g_Bots[i].pos[0], g_Bots[i].pos[2], gx, gz);
        int cell = gz * kGridDim + gx;
        g_NextInCell[i] = g_CellHead[cell];
        g_CellHead[cell] = static_cast<int16_t>(i);
    }
}

static uint16_t AcquireOpposingTarget(uint16_t selfIdx) {
    const BotSlot& self = g_Bots[selfIdx];
    int centerX = 0, centerZ = 0;
    ComputeGridCell(self.pos[0], self.pos[2], centerX, centerZ);

    uint16_t bestSlot = 0xFFFF;
    float bestDistSq = 1e18f;

    // Ring 1: 3x3 cells (~72m), expanding to 7x7 (~168m) only if empty
    for (int radius = 1; radius <= 3 && bestSlot == 0xFFFF; radius += 2) {
        for (int dz = -radius; dz <= radius; ++dz) {
            int gz = ((centerZ + dz) % kGridDim + kGridDim) % kGridDim;
            for (int dx = -radius; dx <= radius; ++dx) {
                int gx = ((centerX + dx) % kGridDim + kGridDim) % kGridDim;
                int16_t cur = g_CellHead[gz * kGridDim + gx];
                while (cur >= 0) {
                    const BotSlot& cand = g_Bots[cur];
                    if (cand.active && cand.state != BotState::Dead &&
                        cand.raceGroup != self.raceGroup &&
                        cand.pMap == self.pMap && cand.layerIndex == self.layerIndex) {
                        float rx = cand.pos[0] - self.pos[0];
                        float rz = cand.pos[2] - self.pos[2];
                        float d2 = rx * rx + rz * rz;
                        if (d2 < bestDistSq) {
                            bestDistSq = d2;
                            bestSlot = static_cast<uint16_t>(cur);
                        }
                    }
                    cur = g_NextInCell[cur];
                }
            }
        }
    }

    // Fallback scan scoped to active slot span so even small 60-bot armies scattered over 900m lock targets immediately
    if (bestSlot == 0xFFFF) {
        const uint16_t span = (g_MaxActiveSlot < kMaxBots) ? static_cast<uint16_t>(g_MaxActiveSlot + 1u) : kMaxBots;
        const uint16_t maxProbes = (span <= 250u) ? span : 200u;
        const uint16_t step = (span <= 250u) ? 1u : 13u;
        const uint16_t start = static_cast<uint16_t>((selfIdx * 13u + NextRand()) % span);
        for (uint16_t probe = 0; probe < maxProbes; ++probe) {
            uint16_t idx = static_cast<uint16_t>((start + probe * step) % span);
            const BotSlot& cand = g_Bots[idx];
            if (cand.active && cand.state != BotState::Dead &&
                cand.raceGroup != self.raceGroup &&
                cand.pMap == self.pMap && cand.layerIndex == self.layerIndex) {
                float rx = cand.pos[0] - self.pos[0];
                float rz = cand.pos[2] - self.pos[2];
                float d2 = rx * rx + rz * rz;
                if (d2 < bestDistSq) {
                    bestDistSq = d2;
                    bestSlot = idx;
                }
            }
        }
    }

    return bestSlot;
}

static void RespawnAndScatterBot(uint16_t slotIdx, uint64_t nowMs) {
    BotSlot& bot = g_Bots[slotIdx];
    void* pNetProc = GetNetProcess();

    // Send [3,22] destroy for the dead serial before bumping generation so the client frees its 0x47E8-byte corpse node
    if (pNetProc) {
        for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
            uint16_t obsIdx = g_OnlineObservers[k];
            if (!g_Observers[obsIdx].initialized || !g_Observers[obsIdx].HasSeen(slotIdx)) continue;
            uint32_t queued = GetObserverQueuedBytes(pNetProc, obsIdx);
            if (queued != 0xFFFFFFFFu && queued >= 32000u) {
                bot.deadUntilMs = nowMs + 50;
                return;
            }
        }
        for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
            uint16_t obsIdx = g_OnlineObservers[k];
            if (!g_Observers[obsIdx].initialized || !g_Observers[obsIdx].HasSeen(slotIdx)) continue;
            SendDestroyPacket(pNetProc, obsIdx, bot, g_ObsTickBytes[obsIdx]);
            g_Observers[obsIdx].SetSeen(slotIdx, false);
        }
    }

    bot.maxHp = g_Policy.botMaxHp;
    bot.hp = bot.maxHp;
    bot.state = g_ActionRunning ? BotState::Combat : BotState::Idle;
    bot.targetSlot = 0xFFFF;
    bot.deadUntilMs = 0;

    float r = RandRangeFloat(g_Policy.scatterRadiusMin, g_Policy.scatterRadiusMax);
    float theta = RandRangeFloat(0.0f, 2.0f * kPi);
    float nx = bot.pos[0] + r * std::cos(theta);
    float nz = bot.pos[2] + r * std::sin(theta);
    float ny = bot.pos[1];
    if (!TrySnapTerrainPos(bot.pMap, nx, bot.pos[1], nz, ny, true)) {
        nx = bot.anchorPos[0] + r * std::cos(theta);
        nz = bot.anchorPos[2] + r * std::sin(theta);
        ny = SnapTerrainY(bot.pMap, nx, bot.anchorPos[1], nz);
    }

    bot.pos[0] = nx;
    bot.pos[1] = ny;
    bot.pos[2] = nz;
    bot.tarPos[0] = nx;
    bot.tarPos[1] = ny;
    bot.tarPos[2] = nz;
    bot.nextAttackMs    = nowMs + 600 + ((slotIdx * 17u) % g_Policy.combatIntervalMs);
    bot.nextKeepaliveMs = nowMs + g_Policy.keepaliveIntervalMs;

    bot.generation = static_cast<uint8_t>((bot.generation + 1u) & 0xFFu);
    if (bot.generation == 0) bot.generation = 1;
    bot.dwSerial = kBotSerialBase | (static_cast<uint32_t>(bot.generation) << 12) | slotIdx;
}

static void StepBotAI(uint64_t nowMs, float dtSec) {
    const uint32_t moveIntervalMs = static_cast<uint32_t>(ClampVal<int>(1000 / ClampVal<int>(g_Policy.movementUpdateHz, 1, 20), 50, 1000));

    for (uint16_t i = 0; i < kMaxBots; ++i) {
        BotSlot& bot = g_Bots[i];
        if (!bot.active) continue;

        if (bot.state == BotState::Dead) {
            if (nowMs >= bot.deadUntilMs) {
                RespawnAndScatterBot(i, nowMs);
            }
            continue;
        }

        // Refresh client 10s idle timeout (sub_7609B0) via native [4,10] RealFix every ~4s
        if (nowMs >= bot.nextKeepaliveMs) {
            bot.nextKeepaliveMs = nowMs + g_Policy.keepaliveIntervalMs;
            for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
                uint16_t obsIdx = g_OnlineObservers[k];
                if (g_Observers[obsIdx].HasSeen(i)) {
                    g_Observers[obsIdx].SetKeepalivePending(i, true);
                }
            }
        }

        if (g_ActionRunning) {
            bool needTarget = (bot.targetSlot >= kMaxBots) ||
                              !g_Bots[bot.targetSlot].active ||
                              g_Bots[bot.targetSlot].state == BotState::Dead ||
                              g_Bots[bot.targetSlot].raceGroup == bot.raceGroup;
            if (needTarget) {
                bot.targetSlot = AcquireOpposingTarget(i);
            }

            if (bot.targetSlot < kMaxBots) {
                BotSlot& tgt = g_Bots[bot.targetSlot];
                const BotPreset& preset = kPresets[bot.presetIdx];
                float dx = tgt.pos[0] - bot.pos[0];
                float dz = tgt.pos[2] - bot.pos[2];
                float distSq = dx * dx + dz * dz;
                float range = preset.attackRange;

                if (distSq > range * range) {
                    bot.state = BotState::Moving;
                    float dist = std::sqrt(distSq);
                    float stopAt = (dist > range * 0.75f) ? (dist - range * 0.65f) : dist;
                    bot.tarPos[0] = bot.pos[0] + (dx / dist) * stopAt;
                    bot.tarPos[2] = bot.pos[2] + (dz / dist) * stopAt;
                    bot.tarPos[1] = bot.pos[1];
                } else {
                    bot.state = BotState::Combat;
                    if (nowMs >= bot.nextAttackMs) {
                        bot.nextAttackMs = nowMs + g_Policy.combatIntervalMs;

                        uint8_t subCmd = 7;
                        uint16_t skillOrForce = 0;
                        uint32_t dmgMin = g_Policy.damageGenMin;
                        uint32_t dmgMax = g_Policy.damageGenMax;

                        if (preset.attackMode == 2) {
                            subCmd = 9;
                            skillOrForce = preset.skills[bot.attackStep % preset.skillCount];
                            dmgMin = g_Policy.damageForceMin;
                            dmgMax = g_Policy.damageForceMax;
                        } else if ((bot.attackStep % 3u) != 0 && preset.skillCount > 0) {
                            subCmd = 8;
                            skillOrForce = preset.skills[(bot.attackStep / 2u) % preset.skillCount];
                            dmgMin = g_Policy.damageSkillMin;
                            dmgMax = g_Policy.damageSkillMax;
                        }
                        ++bot.attackStep;

                        uint32_t dmg = RandRangeU32(dmgMin, dmgMax);
                        bool crit = (RandRangeU32(1u, 100u) <= g_Policy.critChancePct);
                        if (crit) {
                            dmg = static_cast<uint32_t>(static_cast<float>(dmg) * g_Policy.critMultiplier);
                        }

                        BroadcastCombatPacket(bot, tgt, i, subCmd, skillOrForce, dmg, crit);

                        if (g_Policy.infiniteHp) {
                            tgt.hp = tgt.maxHp;
                        } else if (tgt.hp <= dmg) {
                            tgt.hp = 0;
                            tgt.state = BotState::Dead;
                            tgt.deadUntilMs = nowMs + g_Policy.autoResurrectDelayMs;
                            BroadcastDieToSeeingObservers(tgt, bot.targetSlot);
                            bot.targetSlot = 0xFFFF;
                        } else {
                            tgt.hp -= dmg;
                        }
                    }
                }
            }
        }

        if (bot.state == BotState::Moving) {
            float dx = bot.tarPos[0] - bot.pos[0];
            float dz = bot.tarPos[2] - bot.pos[2];
            float distSq = dx * dx + dz * dz;
            float maxStep = g_Policy.moveSpeedMetersPerSec * dtSec;

            if (distSq <= (maxStep * maxStep + 0.35f)) {
                bot.pos[0] = bot.tarPos[0];
                bot.pos[2] = bot.tarPos[2];
                bot.pos[1] = SnapTerrainY(bot.pMap, bot.pos[0], bot.pos[1], bot.pos[2]);
                bot.state = g_ActionRunning ? BotState::Combat : BotState::Idle;
                bot.nextMoveSendMs = nowMs;

                WirePlayerStopZocl stopPkt{};
                stopPkt.dwSerial = bot.dwSerial;
                stopPkt.zCur[0]  = FloatToWireShort(bot.pos[0]);
                stopPkt.zCur[1]  = FloatToWireShort(bot.pos[1]);
                stopPkt.zCur[2]  = FloatToWireShort(bot.pos[2]);
                BroadcastToSeeingObservers(i, 4, 20, &stopPkt, sizeof(stopPkt), false);
                for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
                    g_Observers[g_OnlineObservers[k]].SetMovePending(i, false);
                }
            } else {
                float dist = std::sqrt(distSq);
                bot.pos[0] += (dx / dist) * maxStep;
                bot.pos[2] += (dz / dist) * maxStep;
                bot.pos[1] = SnapTerrainY(bot.pMap, bot.pos[0], bot.pos[1], bot.pos[2]);
                if (nowMs >= bot.nextMoveSendMs) {
                    bot.nextMoveSendMs = nowMs + moveIntervalMs;
                    for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
                        uint16_t obsIdx = g_OnlineObservers[k];
                        if (g_Observers[obsIdx].HasSeen(i)) {
                            g_Observers[obsIdx].SetMovePending(i, true);
                        }
                    }
                }
            }
        }
    }
}

// ============================================================================
// Observer Reconciliation & Paced Packet Streaming
// ============================================================================
static bool IsSlotStillBlockedForClear(uint16_t slotIdx) {
    for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
        uint16_t obsIdx = g_OnlineObservers[k];
        if (g_Observers[obsIdx].initialized && g_Observers[obsIdx].HasSeen(slotIdx)) {
            return true;
        }
    }
    return false;
}

static void RefreshOnlineObservers() {
    g_OnlineObsCount = 0;
    for (uint16_t obsIdx = 0; obsIdx < kMaxPlayers; ++obsIdx) {
        g_ObsTickBytes[obsIdx] = 0;
        ObserverState& obs = g_Observers[obsIdx];
        const uint8_t* pPlayer = GetPlayerPtr(obsIdx);
        if (!IsPlayerOnline(pPlayer)) {
            if (obs.initialized) {
                obs.ClearAllSeen();
                obs.initialized = false;
                obs.lastSerial  = 0;
                obs.lastMap     = nullptr;
            }
            continue;
        }

        void* obsMap = nullptr;
        uint16_t obsLayer = 0;
        float obsPos[3] = {};
        uint32_t obsSerial = 0;
        ReadPlayerTransform(pPlayer, obsMap, obsLayer, obsPos, obsSerial);

        if (!obs.initialized || obs.lastSerial != obsSerial || obs.lastMap != obsMap || obs.lastLayer != obsLayer) {
            obs.ClearAllSeen();
            obs.initialized     = true;
            obs.lastSerial      = obsSerial;
            obs.lastMap         = obsMap;
            obs.lastLayer       = obsLayer;
            obs.spawnCursor     = 0;
            obs.moveCursor      = 0;
            obs.keepaliveCursor = 0;
        }

        g_OnlineObservers[g_OnlineObsCount++] = obsIdx;
    }
}

template <typename EmitFn, typename EligibleFn>
static void DrainObserverMaskQueue(uint32_t* pendingMask, uint16_t& cursor, const ObserverState& obs,
                                   EligibleFn&& isEligible, EmitFn&& emitPacket) {
    for (uint16_t step = 0; step < kMaxBots; ++step) {
        uint16_t slotIdx = static_cast<uint16_t>((cursor + step) % kMaxBots);
        if (!ObserverState::TestBit(pendingMask, slotIdx)) {
            if (step + 1 == kMaxBots) cursor = 0;
            continue;
        }

        const BotSlot& bot = g_Bots[slotIdx];
        if (!obs.HasSeen(slotIdx) || !bot.active || !isEligible(bot)) {
            ObserverState::WriteBit(pendingMask, slotIdx, false);
            if (step + 1 == kMaxBots) cursor = 0;
            continue;
        }

        if (emitPacket(slotIdx, bot)) {
            ObserverState::WriteBit(pendingMask, slotIdx, false);
        } else {
            cursor = static_cast<uint16_t>((slotIdx + 1u) % kMaxBots);
            break;
        }

        if (step + 1 == kMaxBots) {
            cursor = 0;
        }
    }
}

static void ReconcileObservers(uint64_t nowMs) {
    void* pNetProc = GetNetProcess();
    if (!pNetProc) return;

    const float viewSq = (g_RuntimeViewRadius > 0.0f) ? (g_RuntimeViewRadius * g_RuntimeViewRadius) : 0.0f;
    uint16_t casterVisibleCount = 0;

    for (uint16_t k = 0; k < g_OnlineObsCount; ++k) {
        const uint16_t obsIdx = g_OnlineObservers[k];
        ObserverState& obs = g_Observers[obsIdx];
        const uint8_t* pPlayer = GetPlayerPtr(obsIdx);

        void* obsMap = nullptr;
        uint16_t obsLayer = 0;
        float obsPos[3] = {};
        uint32_t obsSerial = 0;
        ReadPlayerTransform(pPlayer, obsMap, obsLayer, obsPos, obsSerial);

        const bool isCaster = (obsIdx == g_CasterIndex && obsSerial == g_CasterSerial);
        const bool observerAllowed = (g_Visibility == VisibilityMode::PublicAll) || isCaster;

        // 1. Paced Spawn / Despawn View Reconciliation (round-robin across 2,532 slots)
        for (uint16_t step = 0; step < kMaxBots; ++step) {
            uint16_t slotIdx = static_cast<uint16_t>((obs.spawnCursor + step) % kMaxBots);
            BotSlot& bot = g_Bots[slotIdx];
            const bool seen = obs.HasSeen(slotIdx);

            bool wantSeen = false;
            if (observerAllowed && bot.active && bot.pMap == obsMap && bot.layerIndex == obsLayer) {
                if (viewSq <= 0.0f) {
                    wantSeen = true;
                } else {
                    float dx = bot.pos[0] - obsPos[0];
                    float dz = bot.pos[2] - obsPos[2];
                    wantSeen = (dx * dx + dz * dz) <= viewSq;
                }
            }

            if (wantSeen != seen) {
                bool ok = wantSeen
                    ? SendNewViewPacket(pNetProc, obsIdx, bot, g_ObsTickBytes[obsIdx])
                    : SendDestroyPacket(pNetProc, obsIdx, bot, g_ObsTickBytes[obsIdx]);

                if (ok) {
                    obs.SetSeen(slotIdx, wantSeen);
                    if (wantSeen) {
                        bot.nextKeepaliveMs = nowMs + g_Policy.keepaliveIntervalMs + ((static_cast<uint32_t>(slotIdx) * 13u) % 1000u);
                    }
                } else if (g_ObsTickBytes[obsIdx] >= g_Policy.tickByteBudgetPerObs || g_Telemetry.watermarkSkipsTick > 0) {
                    obs.spawnCursor = static_cast<uint16_t>((slotIdx + 1u) % kMaxBots);
                    break;
                }
            }

            if (step + 1 == kMaxBots) {
                obs.spawnCursor = 0;
            }
        }

        // 2. Adaptive Movement Sync ([4,21]) under shared observer byte budget
        DrainObserverMaskQueue(
            obs.movePendingMask, obs.moveCursor, obs,
            [](const BotSlot& bot) { return bot.state == BotState::Moving; },
            [&](uint16_t slotIdx, const BotSlot& bot) {
                if (SendRealMovePacket(pNetProc, obsIdx, bot, g_ObsTickBytes[obsIdx])) {
                    g_Bots[slotIdx].nextKeepaliveMs = nowMs + g_Policy.keepaliveIntervalMs;
                    return true;
                }
                return false;
            });

        // 3. [4,10] RealFix Keepalive Queue (keeps idle / stationary bots alive past 10s client timeout)
        DrainObserverMaskQueue(
            obs.keepalivePendingMask, obs.keepaliveCursor, obs,
            [](const BotSlot& bot) { return bot.state != BotState::Dead; },
            [&](uint16_t /*slotIdx*/, const BotSlot& bot) {
                return SendRealFixKeepalivePacket(pNetProc, obsIdx, bot, g_ObsTickBytes[obsIdx]);
            });

        if (isCaster) {
            casterVisibleCount = obs.CountSeen();
        }
    }

    // Release cleared slots once every observer finished draining [3,22] (or after 2s safety timeout)
    for (uint16_t i = 0; i < kMaxBots; ++i) {
        if (g_Bots[i].clearing) {
            if (!IsSlotStillBlockedForClear(i) || (nowMs - g_Bots[i].clearStartMs) > 2000ULL) {
                g_Bots[i].clearing = false;
            }
        }
    }

    g_Telemetry.lastVisibleCaster = casterVisibleCount;
}

static void TickSimulation() {
    std::lock_guard<std::recursive_mutex> lock(g_SimMutex);
    if (!g_Policy.enabled) return;

    const uint64_t nowMs = GetTickCount64();
    const uint64_t dtMs  = (g_LastTickMs == 0 || nowMs <= g_LastTickMs) ? 33ULL : ClampVal<uint64_t>(nowMs - g_LastTickMs, 1ULL, 250ULL);
    g_LastTickMs = nowMs;

    if (g_Telemetry.ppsWindowStartMs == 0) {
        g_Telemetry.ppsWindowStartMs = nowMs;
    } else if (nowMs - g_Telemetry.ppsWindowStartMs >= 1000ULL) {
        g_Telemetry.packetsPerSec    = g_Telemetry.packetsSentWindow;
        g_Telemetry.packetsSentWindow = 0;
        g_Telemetry.ppsWindowStartMs = nowMs;
    }

    g_Telemetry.lastBytesSent      = 0;
    g_Telemetry.watermarkSkipsTick = 0;

    RefreshOnlineObservers();

    const uint64_t t0 = QueryMicrosecondsNow();
    RebuildSpatialGrid();
    const uint64_t t1 = QueryMicrosecondsNow();
    StepBotAI(nowMs, static_cast<float>(dtMs) / 1000.0f);
    const uint64_t t2 = QueryMicrosecondsNow();
    ReconcileObservers(nowMs);
    const uint64_t t3 = QueryMicrosecondsNow();

    g_Telemetry.lastGridUs      = (t1 >= t0) ? (t1 - t0) : 0;
    g_Telemetry.lastAiUs        = (t2 >= t1) ? (t2 - t1) : 0;
    g_Telemetry.lastSyncUs      = (t3 >= t2) ? (t3 - t2) : 0;
    g_Telemetry.lastTickTotalUs = (t3 >= t0) ? (t3 - t0) : 0;
}

// ============================================================================
// Command Execution (%bot spawn|visibility|action|move|gather|radius|clear|status)
// ============================================================================
static uint8_t PickPresetForRaceAndFilter(uint8_t raceGroup, const char* classFilter) {
    uint8_t candidates[4] = {};
    size_t count = 0;
    for (size_t i = 0; i < kPresetCount; ++i) {
        if (kPresets[i].raceGroup != raceGroup) continue;
        if (classFilter && classFilter[0] != '\0') {
            if (_stricmp(kPresets[i].className, classFilter) == 0) {
                return static_cast<uint8_t>(i);
            }
        } else {
            candidates[count++] = static_cast<uint8_t>(i);
        }
    }
    if (count > 0) {
        return candidates[NextRand() % count];
    }
    // Return first preset of that race if classFilter didn't match (e.g. Accretia mage)
    for (size_t i = 0; i < kPresetCount; ++i) {
        if (kPresets[i].raceGroup == raceGroup) return static_cast<uint8_t>(i);
    }
    return 0;
}

static uint32_t g_RaceNameSeq[3] = { 0, 0, 0 };

static void AssignBotName(BotSlot& bot, uint16_t slotIdx) {
    static const char* kRacePrefix[3] = { "[Synaptix]Bel", "[Synaptix]Cor", "[Synaptix]Acc" };
    const uint8_t rg = (bot.raceGroup < 3) ? bot.raceGroup : 0;

    bool anyExistingForRace = false;
    for (uint16_t i = 0; i < kMaxBots; ++i) {
        if (&g_Bots[i] != &bot && (g_Bots[i].active || g_Bots[i].clearing) && g_Bots[i].raceGroup == rg) {
            anyExistingForRace = true;
            break;
        }
    }
    if (!anyExistingForRace) {
        g_RaceNameSeq[rg] = 0;
    }

    const unsigned num = static_cast<unsigned>(++g_RaceNameSeq[rg]);
    char numBuf[16]{};
    const int numLen = snprintf(numBuf, sizeof(numBuf), "%u", num);
    constexpr size_t kMaxNameLen = sizeof(bot.name) - 1; // WireOtherShapeAllZocl::wszName[17] => 16 chars max
    const size_t maxPrefixLen = (numLen > 0 && static_cast<size_t>(numLen) < kMaxNameLen)
        ? (kMaxNameLen - static_cast<size_t>(numLen))
        : 0;

    const auto& pool = g_Policy.names[rg];
    const char* base = !pool.empty() ? pool[slotIdx % pool.size()].c_str() : kRacePrefix[rg];
    snprintf(bot.name, sizeof(bot.name), "%.*s%s", static_cast<int>(maxPrefixLen), base, numBuf);
}

static void ClearBotsByRaceFilter(int raceFilter) {
    const uint64_t nowMs = GetTickCount64();
    for (uint16_t i = 0; i < kMaxBots; ++i) {
        if (!g_Bots[i].active) continue;
        if (raceFilter >= 0 && static_cast<int>(g_Bots[i].raceGroup) != raceFilter) continue;

        g_Bots[i].active       = false;
        g_Bots[i].clearing     = true;
        g_Bots[i].clearStartMs = nowMs;
        g_Bots[i].targetSlot   = 0xFFFF;
    }
    if (raceFilter < 0) {
        g_ActionRunning = false;
    }
}

static std::vector<std::string> TokenizeArgs(const char* raw) {
    std::vector<std::string> out;
    if (!raw) return out;
    const char* p = raw;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (!*p) break;
        const char* start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') ++p;
        out.emplace_back(start, static_cast<size_t>(p - start));
    }
    return out;
}

static bool ExecuteBotCommand(void* pPlayer, const char* fullCmd) {
    std::lock_guard<std::recursive_mutex> lock(g_SimMutex);

    if (pPlayer) {
        uint8_t grade = *reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(pPlayer) + Offset::UserGrade);
        if (grade < g_Policy.requiredGrade) {
            SendFeedback(pPlayer, "[WarSimulationBots] ERROR (authority)");
            return true;
        }
    }

    auto tokens = TokenizeArgs(fullCmd);
    // Strip leading "%bot" or "bot"
    size_t idx = 0;
    if (!tokens.empty()) {
        std::string first = tokens[0];
        if (!first.empty() && first[0] == '%') first.erase(0, 1);
        if (_stricmp(first.c_str(), "bot") == 0) idx = 1;
    }

    if (idx >= tokens.size()) {
        SendFeedback(pPlayer, "Usage: %bot <spawn|visibility|action|move|gather|radius|clear|status>");
        return true;
    }

    const std::string& sub = tokens[idx];
    const uint64_t nowMs = GetTickCount64();

    if (_stricmp(sub.c_str(), "spawn") == 0) {
        if (idx + 2 >= tokens.size()) {
            SendFeedback(pPlayer, "Usage: %bot spawn <0|1|2|all> <1..2532> [warrior|tank|ranger|mage|launcher] [scatter_m]");
            return true;
        }

        int raceArg = -1;
        if (_stricmp(tokens[idx + 1].c_str(), "all") != 0) {
            raceArg = std::atoi(tokens[idx + 1].c_str());
            if (raceArg < 0 || raceArg > 2) {
                SendFeedback(pPlayer, "[WarSimulationBots] Race must be 0 (Bel), 1 (Cor), 2 (Acc), or all.");
                return true;
            }
        }

        int reqCount = ClampVal<int>(std::atoi(tokens[idx + 2].c_str()), 1, static_cast<int>(g_Policy.maxBots));
        const char* classFilter = "";
        float scatter = (reqCount > 10) ? g_Policy.defaultSpawnScatterMass : g_Policy.defaultSpawnScatterSmall;

        for (size_t opt = idx + 3; opt < tokens.size(); ++opt) {
            char c0 = tokens[opt][0];
            if ((c0 >= '0' && c0 <= '9') || c0 == '.') {
                scatter = ClampVal<float>(static_cast<float>(std::atof(tokens[opt].c_str())), 1.0f, 2000.0f);
            } else {
                classFilter = tokens[opt].c_str();
            }
        }

        void* spawnMap = nullptr;
        uint16_t spawnLayer = 0;
        float anchor[3] = {};
        if (pPlayer) {
            uint32_t serial = 0;
            ReadPlayerTransform(static_cast<const uint8_t*>(pPlayer), spawnMap, spawnLayer, anchor, serial);
            g_CasterIndex  = *reinterpret_cast<const uint16_t*>(reinterpret_cast<uintptr_t>(pPlayer) + kOffObjIndex);
            g_CasterSerial = serial;
        } else {
            spawnMap = ResolveFallbackMapAndAnchor(anchor, spawnLayer);
        }

        if (!spawnMap) {
            SendFeedback(pPlayer, "[WarSimulationBots] Cannot resolve active map (login a GM or pass active caster).");
            return true;
        }

        int spawned = 0;
        for (int s = 0; s < reqCount; ++s) {
            int freeSlot = -1;
            for (int cand = 0; cand < kMaxBots; ++cand) {
                if (!g_Bots[cand].active && !g_Bots[cand].clearing) {
                    freeSlot = cand;
                    break;
                }
            }
            if (freeSlot < 0) break;

            uint8_t rGroup = (raceArg >= 0) ? static_cast<uint8_t>(raceArg) : static_cast<uint8_t>(s % 3);
            uint8_t presetIdx = PickPresetForRaceAndFilter(rGroup, classFilter);
            const BotPreset& preset = kPresets[presetIdx];

            BotSlot& bot = g_Bots[freeSlot];
            bot.active     = true;
            bot.clearing   = false;
            bot.generation = static_cast<uint8_t>((bot.generation + 1u) & 0xFFu);
            if (bot.generation == 0) bot.generation = 1;
            bot.presetIdx  = presetIdx;
            bot.raceGroup  = rGroup;
            bot.raceCode   = ((NextRand() & 1u) != 0) ? preset.raceCodeFem : preset.raceCodeMale;
            bot.wIndex     = static_cast<uint16_t>(kBotIndexBase + freeSlot);
            bot.dwSerial   = kBotSerialBase | (static_cast<uint32_t>(bot.generation) << 12) | static_cast<uint32_t>(freeSlot);
            bot.wEquipVer  = 1;
            bot.state      = g_ActionRunning ? BotState::Combat : BotState::Idle;
            bot.maxHp      = g_Policy.botMaxHp;
            bot.hp         = g_Policy.botMaxHp;
            bot.pMap       = spawnMap;
            bot.layerIndex = spawnLayer;
            bot.targetSlot = 0xFFFF;
            bot.nextAttackMs    = nowMs + 600 + ((static_cast<uint32_t>(freeSlot) * 17u) % g_Policy.combatIntervalMs);
            bot.nextMoveSendMs  = nowMs;
            bot.nextKeepaliveMs = nowMs + g_Policy.keepaliveIntervalMs + ((static_cast<uint32_t>(freeSlot) * 19u) % 2000u);

            SampleValidScatterPos(spawnMap, anchor, scatter, bot.pos);

            bot.anchorPos[0] = bot.pos[0];
            bot.anchorPos[1] = bot.pos[1];
            bot.anchorPos[2] = bot.pos[2];
            bot.tarPos[0]    = bot.pos[0];
            bot.tarPos[1]    = bot.pos[1];
            bot.tarPos[2]    = bot.pos[2];

            if (static_cast<uint16_t>(freeSlot) > g_MaxActiveSlot) {
                g_MaxActiveSlot = static_cast<uint16_t>(freeSlot);
            }

            AssignBotName(bot, static_cast<uint16_t>(freeSlot));
            ++spawned;
        }

        char msg[192];
        snprintf(msg, sizeof(msg), "[WarSimulationBots] Spawned %d bots (scatter=%.1fm, ViewRadius=%.1fm%s).",
                 spawned, scatter, g_RuntimeViewRadius, (g_RuntimeViewRadius <= 0.0f) ? " Unlimited" : "");
        SendFeedback(pPlayer, msg);
        return true;
    }

    if (_stricmp(sub.c_str(), "visibility") == 0 && idx + 1 < tokens.size()) {
        if (_stricmp(tokens[idx + 1].c_str(), "all") == 0) {
            g_Visibility = VisibilityMode::PublicAll;
            SendFeedback(pPlayer, "[WarSimulationBots] Visibility -> PublicAll (streaming to all live players in map).");
        } else {
            g_Visibility = VisibilityMode::CasterOnly;
            SendFeedback(pPlayer, "[WarSimulationBots] Visibility -> CasterOnly (GM private view).");
        }
        return true;
    }

    if (_stricmp(sub.c_str(), "action") == 0 && idx + 1 < tokens.size()) {
        g_ActionRunning = (_stricmp(tokens[idx + 1].c_str(), "start") == 0);
        SendFeedback(pPlayer, g_ActionRunning ? "[WarSimulationBots] Combat AI STARTED." : "[WarSimulationBots] Combat AI STOPPED.");
        return true;
    }

    if (_stricmp(sub.c_str(), "radius") == 0 && idx + 1 < tokens.size()) {
        g_RuntimeViewRadius = ClampVal<float>(static_cast<float>(std::atof(tokens[idx + 1].c_str())), 0.0f, 2000.0f);
        char msg[128];
        snprintf(msg, sizeof(msg), "[WarSimulationBots] Observer AOI radius = %.1fm%s.",
                 g_RuntimeViewRadius, (g_RuntimeViewRadius <= 0.0f) ? " (Unlimited)" : "");
        SendFeedback(pPlayer, msg);
        return true;
    }

    if (_stricmp(sub.c_str(), "gather") == 0 || (_stricmp(sub.c_str(), "move") == 0 && idx + 3 < tokens.size())) {
        float targetPos[3] = { 0.0f, 0.0f, 0.0f };
        if (_stricmp(sub.c_str(), "gather") == 0) {
            uint16_t layer = 0;
            if (pPlayer) {
                void* m = nullptr;
                uint32_t s = 0;
                ReadPlayerTransform(static_cast<const uint8_t*>(pPlayer), m, layer, targetPos, s);
            } else if (!ResolveFallbackMapAndAnchor(targetPos, layer)) {
                SendFeedback(pPlayer, "[WarSimulationBots] Cannot resolve gather anchor.");
                return true;
            }
        } else {
            targetPos[0] = static_cast<float>(std::atof(tokens[idx + 1].c_str()));
            targetPos[1] = static_cast<float>(std::atof(tokens[idx + 2].c_str()));
            targetPos[2] = static_cast<float>(std::atof(tokens[idx + 3].c_str()));
        }

        int moved = 0;
        for (uint16_t i = 0; i < kMaxBots; ++i) {
            if (!g_Bots[i].active || g_Bots[i].state == BotState::Dead) continue;
            float r = RandRangeFloat(2.0f, 18.0f);
            float a = RandRangeFloat(0.0f, 2.0f * kPi);
            g_Bots[i].anchorPos[0] = targetPos[0];
            g_Bots[i].anchorPos[1] = targetPos[1];
            g_Bots[i].anchorPos[2] = targetPos[2];
            g_Bots[i].tarPos[0] = targetPos[0] + r * std::cos(a);
            g_Bots[i].tarPos[2] = targetPos[2] + r * std::sin(a);
            g_Bots[i].tarPos[1] = SnapTerrainY(g_Bots[i].pMap, g_Bots[i].tarPos[0], targetPos[1], g_Bots[i].tarPos[2]);
            g_Bots[i].state     = BotState::Moving;
            ++moved;
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "[WarSimulationBots] Dispatched move order to %d bots -> (%.0f, %.0f, %.0f).",
                 moved, targetPos[0], targetPos[1], targetPos[2]);
        SendFeedback(pPlayer, msg);
        return true;
    }

    if (_stricmp(sub.c_str(), "clear") == 0) {
        int raceFilter = -1;
        if (idx + 1 < tokens.size() && _stricmp(tokens[idx + 1].c_str(), "all") != 0) {
            raceFilter = ClampVal<int>(std::atoi(tokens[idx + 1].c_str()), 0, 2);
        }
        ClearBotsByRaceFilter(raceFilter);
        SendFeedback(pPlayer, "[WarSimulationBots] Clearing bots and draining [3,22] despawn queue.");
        return true;
    }

    if (_stricmp(sub.c_str(), "status") == 0) {
        uint16_t liveCnt[3] = {}, deadCnt[3] = {};
        for (uint16_t i = 0; i < kMaxBots; ++i) {
            if (!g_Bots[i].active) continue;
            if (g_Bots[i].state == BotState::Dead) ++deadCnt[g_Bots[i].raceGroup];
            else ++liveCnt[g_Bots[i].raceGroup];
        }
        uint16_t totalActive = static_cast<uint16_t>(liveCnt[0] + liveCnt[1] + liveCnt[2] + deadCnt[0] + deadCnt[1] + deadCnt[2]);

        uint32_t casterQueue = 0;
        if (g_CasterIndex < kMaxPlayers) {
            void* pNetProc = GetNetProcess();
            casterQueue = pNetProc ? GetObserverQueuedBytes(pNetProc, g_CasterIndex) : 0;
            if (casterQueue == 0xFFFFFFFFu) casterQueue = 0;
        }

        char msg[240];
        snprintf(msg, sizeof(msg),
                 "[Bots %u/%u%s] B:%u/%u C:%u/%u A:%u/%u | Vis=%u Mode=%s AOI=%.0fm | Tick=%lluus (G:%llu AI:%llu S:%llu) | NB=%uB Skip=%u PPS=%u",
                 totalActive, kMaxBots,
                 g_Policy.infiniteHp ? " HP=INF" : "",
                 liveCnt[0], deadCnt[0], liveCnt[1], deadCnt[1], liveCnt[2], deadCnt[2],
                 g_Telemetry.lastVisibleCaster,
                 (g_Visibility == VisibilityMode::CasterOnly) ? "Caster" : "All",
                 g_RuntimeViewRadius,
                 static_cast<unsigned long long>(g_Telemetry.lastTickTotalUs),
                 static_cast<unsigned long long>(g_Telemetry.lastGridUs),
                 static_cast<unsigned long long>(g_Telemetry.lastAiUs),
                 static_cast<unsigned long long>(g_Telemetry.lastSyncUs),
                 casterQueue,
                 g_Telemetry.watermarkSkipsTotal,
                 g_Telemetry.packetsPerSec);
        SendFeedback(pPlayer, msg);
        return true;
    }

    SendFeedback(pPlayer, "Unknown %bot subcommand. Use: spawn|visibility|action|move|gather|radius|clear|status");
    return true;
}

// ============================================================================
// Detours
// ============================================================================
static char __fastcall hkOtherShapeRequest(void* pThis, int n, void* pBuf) {
    if (pBuf && n >= 0 && n < kMaxPlayers) {
        const auto* req = static_cast<const WireOtherShapeRequestClzo*>(pBuf);
        if (req->wIndex >= kBotIndexBase && req->wIndex < (kBotIndexBase + kMaxBots)) {
            const uint8_t* pOne = GetPlayerPtr(static_cast<uint16_t>(n));
            if (!pOne || *(pOne + Offset::GMFlag) == 0) {
                return 1;
            }

            std::lock_guard<std::recursive_mutex> lock(g_SimMutex);
            const BotSlot& bot = g_Bots[req->wIndex - kBotIndexBase];
            if (!bot.active) {
                // Bot was cleared while [3,30] was in-flight; ignore without kicking client
                return 1;
            }

            const BotPreset& preset = kPresets[bot.presetIdx];
            if (req->byReqType == 0) {
                WireOtherShapeAllZocl pkt{};
                pkt.wIndex                = bot.wIndex;
                pkt.dwSerial              = bot.dwSerial;
                pkt.wEquipVer             = bot.wEquipVer;
                pkt.byCashChangeStateFlag = 0;
                pkt.byRecIndex            = bot.raceCode;
                pkt.byFaceIndex           = 0;
                pkt.byHairIndex           = 0;
                FillModelParts(preset, pkt.ModelPerPart);
                pkt.byUserGrade           = 0;
                pkt.dwGuildSerial         = 0xFFFFFFFFu;
                snprintf(pkt.wszName, sizeof(pkt.wszName), "%s", bot.name);
                pkt.byColor               = 0;
                pkt.byHonorGuildRank      = 0xFF;
                pkt.bySpecialPart         = 0xFF; // Mandatory normal character branch in client sub_557ED0
                SendDirectShapeReply(static_cast<uint16_t>(n), 3, 31, &pkt, kShapeAllNormalSize);
                return 1;
            }
            if (req->byReqType == 1) {
                WireOtherShapePartZocl pkt{};
                pkt.wIndex                = bot.wIndex;
                pkt.dwSerial              = bot.dwSerial;
                pkt.wEquipVer             = bot.wEquipVer;
                pkt.byCashChangeStateFlag = 0;
                FillModelParts(preset, pkt.ModelPerPart);
                pkt.byHonorGuildRank      = 0xFF;
                pkt.bySpecialPart         = 0xFF;
                SendDirectShapeReply(static_cast<uint16_t>(n), 3, 32, &pkt, kShapePartNormalSize);
                return 1;
            }
            return 1;
        }
    }
    return OriginalOtherShapeRequest(pThis, n, pBuf);
}

static char __fastcall hkProcessCheatCommand(void* pOne, char* pwszCommand) {
    if (pwszCommand) {
        const char* p = pwszCommand;
        while (*p == ' ' || *p == '\t') ++p;
        const char* noPct = (*p == '%') ? (p + 1) : p;
        auto isWordEnd = [](char c) {
            return c == '\0' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
        };
        if (g_Policy.enabled &&
            Synaptix::LicenseManager::IsModAllowed(ModNames::WarSimulationBots) &&
            _strnicmp(noPct, "bot", 3) == 0 && isWordEnd(noPct[3])) {
            ExecuteBotCommand(pOne, noPct);
            return 1;
        }
        if (Synaptix::LicenseManager::IsModAllowed(ModNames::BuffExtension) &&
            Mods::BuffExtension::HandleGmCommand(pOne, p)) {
            return 1;
        }
        if (Synaptix::LicenseManager::IsModAllowed(ModNames::ItemCollection) &&
            Mods::ItemCollection::HandleGmCommand(pOne, p)) {
            return 1;
        }
        char prefixed[512] = {};
        const char* withPct = p;
        if (*p != '%') {
            snprintf(prefixed, sizeof(prefixed), "%%%s", p);
            withPct = prefixed;
        }
        if (Synaptix::LicenseManager::IsModAllowed(ModNames::NpcBuffer) &&
            Mods::NpcBuffer::HandleGmCommand(pOne, withPct)) {
            return 1;
        }
        if (Synaptix::LicenseManager::IsModAllowed(ModNames::AuctionHouse) &&
            Mods::AuctionHouse::HandleGmCommand(pOne, withPct)) {
            return 1;
        }
        if (Synaptix::LicenseManager::IsModAllowed(ModNames::PartySizeExpansion) &&
            Mods::PartySizeExpansion::HandleGmCommand(pOne, withPct)) {
            return 1;
        }
    }
    return OriginalProcessCheatCommand(pOne, pwszCommand);
}

static void __fastcall hkMainThreadOnRun(void* pMainThread) {
    OriginalMainThreadOnRun(pMainThread);
    TickSimulation();
}

// ============================================================================
// Lua Config Helpers
// ============================================================================
static int ReadLuaInt(lua_State* L, int tblIdx, const char* key, int fallback) {
    lua_getfield(L, tblIdx, key);
    int val = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : fallback;
    lua_pop(L, 1);
    return val;
}

static uint32_t ReadLuaU32(lua_State* L, int tblIdx, const char* key, uint32_t fallback) {
    lua_getfield(L, tblIdx, key);
    double num = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : static_cast<double>(fallback);
    lua_pop(L, 1);
    return (num < 0.0) ? 0u : static_cast<uint32_t>(num);
}

static float ReadLuaFloat(lua_State* L, int tblIdx, const char* key, float fallback) {
    lua_getfield(L, tblIdx, key);
    float val = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : fallback;
    lua_pop(L, 1);
    return val;
}

static bool ReadLuaBool(lua_State* L, int tblIdx, const char* key, bool fallback) {
    lua_getfield(L, tblIdx, key);
    bool val = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : fallback;
    lua_pop(L, 1);
    return val;
}

static void ReadNameArray(lua_State* L, int namesTblIdx, const char* raceKey, std::vector<std::string>& outNames) {
    outNames.clear();
    lua_getfield(L, namesTblIdx, raceKey);
    if (lua_istable(L, -1)) {
        int len = static_cast<int>(lua_objlen(L, -1));
        for (int i = 1; i <= len; ++i) {
            lua_rawgeti(L, -1, i);
            if (lua_isstring(L, -1)) {
                const char* s = lua_tostring(L, -1);
                if (s && s[0] != '\0') {
                    outNames.emplace_back(s);
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}

} // namespace

// ============================================================================
// Public Entry Points
// ============================================================================
int Lua_ApplyWarSimulationBotsPolicy(lua_State* L) {
    if (!L) return 0;

    std::lock_guard<std::recursive_mutex> lock(g_SimMutex);
    int top = lua_gettop(L);

    lua_getglobal(L, "System_Mod_WarSimulationBots");
    if (!lua_istable(L, -1)) {
        lua_settop(L, top);
        return 0;
    }
    lua_getfield(L, -1, "Config");
    if (!lua_istable(L, -1)) {
        lua_settop(L, top);
        return 0;
    }

    int cfgIdx = lua_gettop(L);
    g_Policy.enabled                  = ReadLuaBool(L, cfgIdx, "Enabled", true);
    g_Policy.maxBots                  = static_cast<uint16_t>(ClampVal<int>(ReadLuaInt(L, cfgIdx, "MaxBots", kMaxBots), 1, kMaxBots));
    g_Policy.requiredGrade            = static_cast<uint8_t>(ClampVal<int>(ReadLuaInt(L, cfgIdx, "RequiredGrade", 2), 0, 10));
    g_Policy.movementUpdateHz         = static_cast<uint8_t>(ClampVal<int>(ReadLuaInt(L, cfgIdx, "MovementUpdateHz", 5), 1, 20));
    g_Policy.moveSpeedMetersPerSec    = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "MoveSpeedMetersPerSec", 5.5f), 1.0f, 20.0f);
    g_Policy.combatIntervalMs         = ClampVal<uint32_t>(ReadLuaU32(L, cfgIdx, "CombatIntervalMs", 1400), 400u, 10000u);
    const uint32_t rawMaxHp           = ReadLuaU32(L, cfgIdx, "BotMaxHp", 120000);
    g_Policy.infiniteHp               = ReadLuaBool(L, cfgIdx, "InfiniteHp", false) || (rawMaxHp == 0u);
    g_Policy.botMaxHp                 = (rawMaxHp == 0u) ? 120000u : ClampVal<uint32_t>(rawMaxHp, 1000u, 2000000000u);
    g_Policy.damageGenMin             = ReadLuaU32(L, cfgIdx, "DamageGenMin", 7500);
    g_Policy.damageGenMax             = (std::max)(g_Policy.damageGenMin, ReadLuaU32(L, cfgIdx, "DamageGenMax", 13500));
    g_Policy.damageSkillMin           = ReadLuaU32(L, cfgIdx, "DamageSkillMin", 13000);
    g_Policy.damageSkillMax           = (std::max)(g_Policy.damageSkillMin, ReadLuaU32(L, cfgIdx, "DamageSkillMax", 22000));
    g_Policy.damageForceMin           = ReadLuaU32(L, cfgIdx, "DamageForceMin", 15000);
    g_Policy.damageForceMax           = (std::max)(g_Policy.damageForceMin, ReadLuaU32(L, cfgIdx, "DamageForceMax", 26000));
    g_Policy.critChancePct            = static_cast<uint8_t>(ClampVal<int>(ReadLuaInt(L, cfgIdx, "CritChancePct", 20), 0, 100));
    g_Policy.critMultiplier           = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "CritMultiplier", 1.5f), 1.0f, 5.0f);
    g_Policy.autoResurrectDelayMs     = static_cast<uint32_t>(ClampVal<int>(ReadLuaInt(L, cfgIdx, "AutoResurrectDelaySec", 10), 1, 120)) * 1000u;
    g_Policy.keepaliveIntervalMs      = ClampVal<uint32_t>(ReadLuaU32(L, cfgIdx, "KeepaliveIntervalMs", 4000), 1000u, 8000u);
    g_Policy.scatterRadiusMin         = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "ScatterRadiusMin", 10.0f), 0.0f, 200.0f);
    g_Policy.scatterRadiusMax         = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "ScatterRadiusMax", 30.0f), g_Policy.scatterRadiusMin, 900.0f);
    g_Policy.defaultSpawnScatterSmall = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "DefaultSpawnScatterSmall", 80.0f), 2.0f, 2000.0f);
    g_Policy.defaultSpawnScatterMass  = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "DefaultSpawnScatterMass", 900.0f), 2.0f, 2000.0f);
    g_Policy.defaultViewRadius        = ClampVal<float>(ReadLuaFloat(L, cfgIdx, "DefaultViewRadius", 0.0f), 0.0f, 2000.0f);
    g_Policy.observerBufferWatermark  = ReadLuaU32(L, cfgIdx, "ObserverBufferWatermark", 8000);
    g_Policy.observerSpawnWatermark   = ReadLuaU32(L, cfgIdx, "ObserverSpawnWatermark", 16000);
    g_Policy.tickByteBudgetPerObs     = ClampVal<uint32_t>(ReadLuaU32(L, cfgIdx, "TickByteBudgetPerObserver", 4096), 256u, 32768u);
    g_Policy.useStatUncapDamage       = ReadLuaBool(L, cfgIdx, "UseStatUncapDamage", false);

    g_RuntimeViewRadius = g_Policy.defaultViewRadius;

    lua_getfield(L, cfgIdx, "Names");
    if (lua_istable(L, -1)) {
        int namesIdx = lua_gettop(L);
        ReadNameArray(L, namesIdx, "Bellato",  g_Policy.names[0]);
        ReadNameArray(L, namesIdx, "Cora",     g_Policy.names[1]);
        ReadNameArray(L, namesIdx, "Accretia", g_Policy.names[2]);
    }
    lua_pop(L, 1);

    lua_settop(L, top);

    if (g_Policy.infiniteHp) {
        for (uint16_t i = 0; i < kMaxBots; ++i) {
            if (g_Bots[i].active && g_Bots[i].state != BotState::Dead) {
                g_Bots[i].maxHp = g_Policy.botMaxHp;
                g_Bots[i].hp    = g_Policy.botMaxHp;
            }
        }
    }

    if (SynaptixCore::IsDebugMode()) {
        printf("[WarSimulationBots] Policy synced: Enabled=%d MaxBots=%u InfiniteHp=%d MaxHp=%u ViewRadius=%.1fm StatUncap=%d\n",
               g_Policy.enabled ? 1 : 0, g_Policy.maxBots, g_Policy.infiniteHp ? 1 : 0,
               g_Policy.botMaxHp, g_RuntimeViewRadius, g_Policy.useStatUncapDamage ? 1 : 0);
    }
    return 0;
}

int Lua_BotCommand(lua_State* L) {
    if (!L) {
        lua_pushboolean(L, 0);
        return 1;
    }

    SynaptixPlayer* luaPlayer = SynaptixPlayer::Check(L, 1);
    const char* cmdMsg = lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;
    if (!luaPlayer || !luaPlayer->m_pPlayer || !cmdMsg) {
        lua_pushboolean(L, 0);
        return 1;
    }

    bool handled = ExecuteBotCommand(luaPlayer->m_pPlayer, cmdMsg);
    lua_pushboolean(L, handled ? 1 : 0);
    return 1;
}

static bool g_GmDispatcherInstalled = false;

void InstallGmDispatcher() {
    if (g_GmDispatcherInstalled) return;
    uintptr_t baseExe = ExeBase();
    if (!baseExe) return;

    MH_STATUS st = MH_CreateHook(
        reinterpret_cast<LPVOID>(baseExe + RVA::ProcessCheatCommand),
        reinterpret_cast<void*>(&hkProcessCheatCommand),
        reinterpret_cast<void**>(&OriginalProcessCheatCommand));
    if (st == MH_OK) {
        st = MH_EnableHook(reinterpret_cast<LPVOID>(baseExe + RVA::ProcessCheatCommand));
    }
    if (st != MH_OK) {
        printf("[WarSimulationBots] FAILED to hook ProcessCheatCommand @ %p (status=%d)\n",
               reinterpret_cast<void*>(baseExe + RVA::ProcessCheatCommand), static_cast<int>(st));
        return;
    }
    g_GmDispatcherInstalled = true;
}

void Install() {
    InstallGmDispatcher();
    if (g_HooksInstalled) return;
    uintptr_t baseExe = ExeBase();
    if (!baseExe) return;

    auto installHook = [](uintptr_t target, void* detour, void** orig, const char* name) {
        MH_STATUS st = MH_CreateHook(reinterpret_cast<LPVOID>(target), detour, orig);
        if (st == MH_OK) {
            st = MH_EnableHook(reinterpret_cast<LPVOID>(target));
        }
        if (st != MH_OK) {
            printf("[WarSimulationBots] FAILED to hook %s @ %p (status=%d)\n", name, reinterpret_cast<void*>(target), static_cast<int>(st));
        }
    };

    installHook(baseExe + RVA::OtherShapeRequest,   reinterpret_cast<void*>(&hkOtherShapeRequest),   reinterpret_cast<void**>(&OriginalOtherShapeRequest),   "OtherShapeRequest");
    installHook(baseExe + RVA::MainThread_OnRun,    reinterpret_cast<void*>(&hkMainThreadOnRun),     reinterpret_cast<void**>(&OriginalMainThreadOnRun),     "CMainThread::OnRun");

    g_HooksInstalled = true;
    printf("[WarSimulationBots] Subsystem initialized (Capacity=%u, ViewRadius=%.1fm, StatUncap=%d).\n",
           kMaxBots, g_RuntimeViewRadius, g_Policy.useStatUncapDamage ? 1 : 0);
}

} // namespace WarSimulationBots
} // namespace Mods
