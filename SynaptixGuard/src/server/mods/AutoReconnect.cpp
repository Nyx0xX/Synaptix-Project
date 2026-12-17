// Server-side AutoReconnect integration for ZoneServer_Regular_1_0_x64.exe.
// Coordinates with ZoneEngineObservers (ZoneEngine.cpp) and SynaptixNetworkBridge (Network.cpp)
// so AES-NI unicast/batch-broadcast S2C frames and post-dispatch C2S frames are accounted
// accurately without duplicate MinHooks on OnLoop / _PopRecvMsg / LoadSendMsg / ClientLineAnalysis.

#include "core/Globals.h" // MUST precede windows.h (includes winsock2.h, ws2tcpip.h, windows.h)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "mods/AutoReconnect.h"
#include "MinHook.h"
#include "core/Core.h"
#include "net/AutoReconnect.h"
#include "net/AutoReconnectBridge.h"
#include "net/AutoReconnectTls.h"
#include "protocol/AutoReconnectProtocol.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

extern lua_State* L_Main;
extern std::recursive_mutex g_LuaMutex;
extern void SynaptixLog(const char* msg);

// External observer registration points defined in ZoneEngine.cpp and Network.cpp.
namespace ZoneEngineObservers {
using OnLoopFn = void (*)(void* pNetProc);
using PostRecvDispatchFn = void (*)(void* pNetProc, uint16_t socketIndex, uint16_t wireBytes);
using PostLoadSendMsgFn = void (*)(void* pNetProc, uint32_t clientIndex, uint8_t byType0,
                                   uint8_t byType1, const uint8_t* payload, uint16_t nLen,
                                   int32_t result);
void SetPreOnLoopObserver(OnLoopFn fn);
void SetPostOnLoopObserver(OnLoopFn fn);
void SetPostRecvDispatchObserver(PostRecvDispatchFn fn);
void SetPostLoadSendMsgObserver(PostLoadSendMsgFn fn);
bool ReadSendRingPosition(void* pNetProc, uint16_t socketIndex, uint32_t& outMaxSize,
                          uint32_t& outPushRot, uint32_t& outPushPnt);
bool ReadProcessUseCrypt(void* pNetProc, bool& outUseCrypt);
} // namespace ZoneEngineObservers

namespace SynaptixNetworkBridge {
void SetTranslateAcceptedObserver(
    bool (*fn)(SOCKET acceptedSock, struct sockaddr* addr, int* addrlen));
void SetCloseSocketObserver(void (*fn)(SOCKET s));
int CallOriginalCloseSocket(SOCKET s);
} // namespace SynaptixNetworkBridge

namespace Mods {
namespace AutoReconnect {

namespace {

// Verified ZoneServer_Regular_1_0_x64 RVAs (binary_verification.json: 15/15 Match=true).
// Kept local to this file per Wave 1 single-writer rule; copied into RVA.h in Wave 2.
constexpr uintptr_t kRvaAcceptClientCheck = 0x16E170;
constexpr uintptr_t kRvaCloseClientCheck  = 0x16E390;
constexpr uintptr_t kRvaDTradeInit        = 0x02AEF0;
constexpr uintptr_t kRvaGetSocket         = 0x3D1390;
constexpr uintptr_t kRvaNetworkOwner      = 0xE3BD50;    // CNetworkEX g_Network
constexpr uintptr_t kRvaNetProcess        = 0xEA4018;    // g_Network.m_pProcess[0]
constexpr uintptr_t kRvaPlayerArray       = 0x397EB280;  // CPlayer g_Player[2532]
constexpr size_t    kSizeofPlayer         = 0xC6E0;
constexpr size_t    kMaxPlayerSlots       = 2532;
constexpr size_t    kOffPlayerCharSerial  = 0x7B2;       // unaligned uint32_t serial (use memcpy)

// Minimal read-only layout mirror of native _socket (ZH:30382). Never index an array using this
// sizeof; always retrieve the real pointer via native CNetWorking::GetSocket(g_Network, 0, index).
#pragma pack(push, 1)
struct NativeSocketPrefix {
    uint64_t sock;
    uint32_t index;
    uint32_t serial;
    sockaddr_in addr;
    char id[21];
    uint8_t accepted;
    uint8_t sendable;
    uint8_t entered;
};
#pragma pack(pop)
static_assert(sizeof(NativeSocketPrefix) == 56, "NativeSocketPrefix size mismatch");
static_assert(offsetof(NativeSocketPrefix, sock) == 0 &&
              offsetof(NativeSocketPrefix, index) == 8 &&
              offsetof(NativeSocketPrefix, serial) == 12 &&
              offsetof(NativeSocketPrefix, addr) == 16 &&
              offsetof(NativeSocketPrefix, id) == 32 &&
              offsetof(NativeSocketPrefix, accepted) == 53 &&
              offsetof(NativeSocketPrefix, sendable) == 54 &&
              offsetof(NativeSocketPrefix, entered) == 55,
              "NativeSocketPrefix offsets mismatch");

using tAcceptClientCheck = char(__fastcall*)(void* pThis, uint32_t dwIndex, uint32_t dwSerial);
using tCloseClientCheck  = void(__fastcall*)(void* pThis, uint32_t dwIndex);
using tDTradeInit        = void(__fastcall*)(void* pPlayer);
using tGetSocket         = NativeSocketPrefix*(__fastcall*)(void* pNetworkOwner, uint32_t procIdx,
                                                            uint32_t sockIdx);

struct Policy {
    bool enabled = false;
    std::string listenHost = "0.0.0.0";
    uint16_t listenPort = 27880;
    uint16_t nativeBackendPort = 27780;
    ::AutoReconnect::Tls::StoreLocation storeLoc = ::AutoReconnect::Tls::StoreLocation::LocalMachine;
    std::string storeName = "My";
    std::string certThumbprint;
    bool allowEphemeralDevCert = false;
    std::string devCertDnsName = "localhost";
    ::AutoReconnect::Limits limits{};
    uint8_t expectedBuildDigest[AutoReconnectProtocol::BuildDigestSize] = {};
    bool enforceBuildDigest = false;
    bool logEvents = false;
};

struct ReservedTuple {
    uint64_t bridgeId = 0;
    uint16_t nativePort = 0;
    uint32_t outerIpv4NetOrder = 0;
};

struct NativeAssoc {
    uint64_t bridgeId = 0;
    SOCKET nativeSock = INVALID_SOCKET;
    uint32_t nativeIndex = 0xFFFFFFFFu;
    uint32_t nativeSerial = 0;
    uint32_t armedCharSerial = 0;
    bool worldResultSeen = false;
    bool ringBaselineSet = false;
    uint32_t basePushRot = 0;
    uint32_t basePushPnt = 0;
    uint64_t s2cProducedRecords = 0;
};

struct MainLoopCmd {
    enum class Kind : uint8_t { TradeCancelOnLoss, DrainAndCaptureOutputFence, ApproveOpen } kind;
    uint64_t bridgeId = 0;
    uint32_t epoch = 0;
    uint64_t recoveryId = 0;
};

std::mutex g_PolicyMu;
Policy g_Policy{};

std::mutex g_StateMu;
std::unordered_map<uint16_t, ReservedTuple> g_ReservedByLocalPort;
std::unordered_map<SOCKET, uint64_t> g_BridgeBySock;
std::unordered_map<uint64_t, NativeAssoc> g_AssocByBridge;
std::unordered_map<uint32_t, uint64_t> g_BridgeByIndex;

std::mutex g_MainCmdMu;
std::deque<MainLoopCmd> g_PreLoopCmds;
std::deque<MainLoopCmd> g_PostLoopCmds;

uintptr_t g_BaseExe = 0;
tAcceptClientCheck g_OrigAcceptClientCheck = nullptr;
tCloseClientCheck g_OrigCloseClientCheck = nullptr;
tDTradeInit g_FnDTradeInit = nullptr;
tGetSocket g_FnGetSocket = nullptr;

std::atomic<bool> g_HooksInstalled{false};
std::atomic<bool> g_Running{false};
std::atomic<bool> g_BridgeCreated{false};

// Immortal process-lifetime heap singleton so CRT teardown under DLL_PROCESS_DETACH
// loader lock NEVER runs ~ServerBridge() -> .join() (matching LicenseManager.cpp).
::AutoReconnect::Bridge::ServerBridge& GetBridge() {
    static auto* s_pBridge = new ::AutoReconnect::Bridge::ServerBridge();
    g_BridgeCreated.store(true, std::memory_order_release);
    return *s_pBridge;
}

void LogLine(const char* msg) {
    if (!msg) return;
    bool logOn = false;
    {
        std::lock_guard<std::mutex> lk(g_PolicyMu);
        logOn = g_Policy.logEvents;
    }
    if (logOn || SynaptixCore::IsDebugMode()) {
        char buf[384];
        snprintf(buf, sizeof(buf), "[AutoReconnect] %s", msg);
        SynaptixLog(buf);
    }
}

void* GetNativePlayer(uint32_t index) {
    if (!g_BaseExe || index >= kMaxPlayerSlots) return nullptr;
    return reinterpret_cast<void*>(g_BaseExe + kRvaPlayerArray +
                                   static_cast<size_t>(index) * kSizeofPlayer);
}

bool ReadPlayerCharSerial(uint32_t index, uint32_t& outSerial) {
    void* p = GetNativePlayer(index);
    if (!p) return false;
    std::memcpy(&outSerial, static_cast<const char*>(p) + kOffPlayerCharSerial, sizeof(outSerial));
    return outSerial != 0 && outSerial != 0xFFFFFFFFu;
}

NativeSocketPrefix* GetNativeSocket(uint32_t index) {
    if (!g_BaseExe || !g_FnGetSocket || index >= kMaxPlayerSlots) return nullptr;
    void* owner = reinterpret_cast<void*>(g_BaseExe + kRvaNetworkOwner);
    return g_FnGetSocket(owner, 0, index);
}

uint64_t ComputeSendRingDeltaBytes(void* pNetProc, uint32_t index, NativeAssoc& assoc) {
    uint32_t maxSize = 0, pushRot = 0, pushPnt = 0;
    if (!ZoneEngineObservers::ReadSendRingPosition(pNetProc, static_cast<uint16_t>(index),
                                                   maxSize, pushRot, pushPnt) ||
        maxSize == 0) {
        return 0;
    }
    if (!assoc.ringBaselineSet) {
        assoc.ringBaselineSet = true;
        assoc.basePushRot = pushRot;
        assoc.basePushPnt = pushPnt;
        return 0;
    }
    const uint64_t rotDiff = static_cast<uint64_t>(pushRot - assoc.basePushRot);
    const int64_t pntDiff = static_cast<int64_t>(pushPnt) - static_cast<int64_t>(assoc.basePushPnt);
    const int64_t total = static_cast<int64_t>(rotDiff * maxSize) + pntDiff;
    return total > 0 ? static_cast<uint64_t>(total) : 0ull;
}

// -------------------------------------------------------------------------------------------------
// SynaptixNetworkBridge callbacks (accept/WSAAccept IPv4 translation BEFORE Accept_Server IP-check)
// -------------------------------------------------------------------------------------------------
bool OnTranslateAccepted(SOCKET acceptedSock, struct sockaddr* addr, int* addrlen) {
    if (!addr || !addrlen || *addrlen < static_cast<int>(sizeof(sockaddr_in)) ||
        addr->sa_family != AF_INET) {
        return false;
    }
    auto* sin = reinterpret_cast<sockaddr_in*>(addr);
    if (sin->sin_addr.S_un.S_addr != htonl(INADDR_LOOPBACK)) return false;

    const uint16_t peerLocalPort = ntohs(sin->sin_port);
    sockaddr_in localAddr{};
    int localLen = sizeof(localAddr);
    if (::getsockname(acceptedSock, reinterpret_cast<sockaddr*>(&localAddr), &localLen) != 0) {
        return false;
    }
    const uint16_t destNativePort = ntohs(localAddr.sin_port);

    ReservedTuple match{};
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        auto it = g_ReservedByLocalPort.find(peerLocalPort);
        if (it == g_ReservedByLocalPort.end() || it->second.nativePort != destNativePort) {
            return false;
        }
        match = it->second;
        g_ReservedByLocalPort.erase(it);
        g_BridgeBySock[acceptedSock] = match.bridgeId;
        auto& assoc = g_AssocByBridge[match.bridgeId];
        assoc.bridgeId = match.bridgeId;
        assoc.nativeSock = acceptedSock;
    }

    // Rewrite peer IPv4 to real outer client IP BEFORE native Accept_Server IP-check!
    sin->sin_addr.S_un.S_addr = match.outerIpv4NetOrder;
    return true;
}

void OnNativeCloseSocket(SOCKET s) {
    uint64_t bridgeId = 0;
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        auto it = g_BridgeBySock.find(s);
        if (it == g_BridgeBySock.end()) return;
        bridgeId = it->second;
        g_BridgeBySock.erase(it);
    }
    if (bridgeId != 0 && g_BridgeCreated.load(std::memory_order_acquire) && GetBridge().Running()) {
        GetBridge().NotifyNativeRevoke(bridgeId, AutoReconnectProtocol::CloseReason::NativeClosed);
    }
}

// -------------------------------------------------------------------------------------------------
// Native ZoneServer detours (AcceptClientCheck, CloseClientCheck)
// -------------------------------------------------------------------------------------------------
char __fastcall Detour_AcceptClientCheck(void* pThis, uint32_t dwIndex, uint32_t dwSerial) {
    const char ok = g_OrigAcceptClientCheck ? g_OrigAcceptClientCheck(pThis, dwIndex, dwSerial) : 0;
    if (ok && dwIndex < kMaxPlayerSlots) {
        NativeSocketPrefix* pSock = GetNativeSocket(dwIndex);
        if (pSock) {
            const SOCKET s = static_cast<SOCKET>(pSock->sock);
            void* pNetProc = *reinterpret_cast<void**>(g_BaseExe + kRvaNetProcess);
            std::lock_guard<std::mutex> lk(g_StateMu);
            auto it = g_BridgeBySock.find(s);
            if (it != g_BridgeBySock.end()) {
                const uint64_t bridgeId = it->second;
                auto& assoc = g_AssocByBridge[bridgeId];
                assoc.bridgeId = bridgeId;
                assoc.nativeSock = s;
                assoc.nativeIndex = dwIndex;
                assoc.nativeSerial = pSock->serial;
                assoc.worldResultSeen = false;
                assoc.armedCharSerial = 0;
                if (pNetProc) (void)ComputeSendRingDeltaBytes(pNetProc, dwIndex, assoc);
                g_BridgeByIndex[dwIndex] = bridgeId;
            }
        }
    }
    return ok;
}

void __fastcall Detour_CloseClientCheck(void* pThis, uint32_t dwIndex) {
    uint64_t bridgeId = 0;
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        auto it = g_BridgeByIndex.find(dwIndex);
        if (it != g_BridgeByIndex.end()) {
            bridgeId = it->second;
            g_BridgeByIndex.erase(it);
            auto ait = g_AssocByBridge.find(bridgeId);
            if (ait != g_AssocByBridge.end()) {
                g_BridgeBySock.erase(ait->second.nativeSock);
                g_AssocByBridge.erase(ait);
            }
        }
    }
    if (bridgeId != 0 && g_BridgeCreated.load(std::memory_order_acquire) && GetBridge().Running()) {
        GetBridge().NotifyNativeRevoke(bridgeId, AutoReconnectProtocol::CloseReason::NativeClosed);
    }
    if (g_OrigCloseClientCheck) {
        g_OrigCloseClientCheck(pThis, dwIndex);
    }
}

// -------------------------------------------------------------------------------------------------
// ZoneEngineObservers callbacks (main thread)
// -------------------------------------------------------------------------------------------------
void InvokeDTradeInitSafe(uint64_t bridgeId) {
    if (!g_FnDTradeInit) return;
    uint32_t idx = 0xFFFFFFFFu;
    uint32_t expectedSerial = 0;
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        auto it = g_AssocByBridge.find(bridgeId);
        if (it == g_AssocByBridge.end()) return;
        idx = it->second.nativeIndex;
        expectedSerial = it->second.nativeSerial;
    }
    NativeSocketPrefix* pSock = GetNativeSocket(idx);
    if (!pSock || !pSock->accepted || pSock->serial != expectedSerial) return;
    void* pPlayer = GetNativePlayer(idx);
    if (pPlayer) {
        g_FnDTradeInit(pPlayer);
    }
}

void OnPreOnLoop(void* /*pNetProc*/) {
    std::deque<MainLoopCmd> cmds;
    {
        std::lock_guard<std::mutex> lk(g_MainCmdMu);
        cmds.swap(g_PreLoopCmds);
    }
    for (const auto& c : cmds) {
        if (c.kind == MainLoopCmd::Kind::TradeCancelOnLoss) {
            InvokeDTradeInitSafe(c.bridgeId);
        } else if (c.kind == MainLoopCmd::Kind::ApproveOpen) {
            GetBridge().NotifyNativeOpenApproved(c.bridgeId, c.epoch, c.recoveryId);
        }
    }
}

void OnPostOnLoop(void* pNetProc) {
    std::deque<MainLoopCmd> cmds;
    {
        std::lock_guard<std::mutex> lk(g_MainCmdMu);
        cmds.swap(g_PostLoopCmds);
    }
    for (const auto& c : cmds) {
        if (c.kind == MainLoopCmd::Kind::DrainAndCaptureOutputFence) {
            // 2nd DTradeInit after C2S input fence drained, then capture S2C producer fence P!
            InvokeDTradeInitSafe(c.bridgeId);
            ::AutoReconnect::Fence s2cFence{};
            bool valid = false;
            {
                std::lock_guard<std::mutex> lk(g_StateMu);
                auto it = g_AssocByBridge.find(c.bridgeId);
                if (it != g_AssocByBridge.end() && it->second.nativeIndex < kMaxPlayerSlots) {
                    s2cFence.bytes = ComputeSendRingDeltaBytes(pNetProc, it->second.nativeIndex, it->second);
                    s2cFence.records = it->second.s2cProducedRecords;
                    valid = true;
                }
            }
            if (valid) {
                GetBridge().NotifyNativeOutputFence(c.bridgeId, c.epoch, c.recoveryId, s2cFence);
            }
        }
    }
}

void OnPostRecvDispatch(void* /*pNetProc*/, uint16_t socketIndex, uint16_t wireBytes) {
    uint64_t bridgeId = 0;
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        auto it = g_BridgeByIndex.find(socketIndex);
        if (it == g_BridgeByIndex.end()) return;
        bridgeId = it->second;
    }
    if (bridgeId != 0 && wireBytes > 0) {
        GetBridge().NotifyNativeAppliedC2S(bridgeId, wireBytes);
    }
}

void OnPostLoadSendMsg(void* /*pNetProc*/, uint32_t clientIndex, uint8_t byType0, uint8_t byType1,
                       const uint8_t* payload, uint16_t nLen, int32_t result) {
    if (result <= 0 || clientIndex >= kMaxPlayerSlots) return;
    uint64_t disarmBridgeId = 0;
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        auto it = g_BridgeByIndex.find(clientIndex);
        if (it == g_BridgeByIndex.end()) return;
        auto ait = g_AssocByBridge.find(it->second);
        if (ait == g_AssocByBridge.end()) return;
        ait->second.s2cProducedRecords += 1;

        // Observe outgoing [3, 4] base download -> revoke previous field arming.
        if (byType0 == 3 && byType1 == 4) {
            ait->second.worldResultSeen = false;
            disarmBridgeId = ait->second.bridgeId;
        }
        // Observe outgoing [3, 2] NewPosStartResult (result == 0 or 9).
        if (byType0 == 3 && byType1 == 2 && payload && nLen >= 1) {
            const uint8_t retCode = payload[0];
            if (retCode == 0 || retCode == 9) {
                ait->second.worldResultSeen = true;
            }
        }
    }
    if (disarmBridgeId != 0) {
        GetBridge().NotifyNativeDisarm(disarmBridgeId);
    }
}

// -------------------------------------------------------------------------------------------------
// ServerBridge adapter callbacks (reactor thread)
// -------------------------------------------------------------------------------------------------
void CbReserveTuple(uint64_t bridgeId, uint16_t localPort, uint16_t nativePort,
                    uint32_t outerIpv4NetOrder, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_StateMu);
    g_ReservedByLocalPort[localPort] = {bridgeId, nativePort, outerIpv4NetOrder};
}

void CbReleaseTuple(uint64_t /*bridgeId*/, uint16_t localPort, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_StateMu);
    g_ReservedByLocalPort.erase(localPort);
}

bool CbArmQuery(uint64_t bridgeId, uint64_t& outNativeIdentity, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_StateMu);
    auto it = g_AssocByBridge.find(bridgeId);
    if (it == g_AssocByBridge.end() || !it->second.worldResultSeen ||
        it->second.nativeIndex >= kMaxPlayerSlots) {
        return false;
    }
    NativeSocketPrefix* pSock = GetNativeSocket(it->second.nativeIndex);
    if (!pSock || !pSock->accepted || pSock->serial != it->second.nativeSerial) return false;
    uint32_t charSerial = 0;
    if (!ReadPlayerCharSerial(it->second.nativeIndex, charSerial)) return false;
    it->second.armedCharSerial = charSerial;
    outNativeIdentity = (static_cast<uint64_t>(it->second.nativeSerial) << 32) | charSerial;
    return true;
}

bool CbResumeValidateIdentity(uint64_t bridgeId, uint64_t armedIdentity, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_StateMu);
    auto it = g_AssocByBridge.find(bridgeId);
    if (it == g_AssocByBridge.end() || it->second.nativeIndex >= kMaxPlayerSlots) return false;
    NativeSocketPrefix* pSock = GetNativeSocket(it->second.nativeIndex);
    if (!pSock || !pSock->accepted || pSock->serial != it->second.nativeSerial) return false;
    uint32_t charSerial = 0;
    if (!ReadPlayerCharSerial(it->second.nativeIndex, charSerial)) return false;
    const uint64_t currentId = (static_cast<uint64_t>(pSock->serial) << 32) | charSerial;
    return currentId == armedIdentity;
}

void CbOuterLost(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_MainCmdMu);
    g_PreLoopCmds.push_back({MainLoopCmd::Kind::TradeCancelOnLoss, bridgeId, epoch, recoveryId});
}

void CbInputFenceReached(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId,
                         ::AutoReconnect::Fence /*c2sFence*/, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_MainCmdMu);
    g_PostLoopCmds.push_back(
        {MainLoopCmd::Kind::DrainAndCaptureOutputFence, bridgeId, epoch, recoveryId});
}

void CbReadyForOpen(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_MainCmdMu);
    g_PreLoopCmds.push_back({MainLoopCmd::Kind::ApproveOpen, bridgeId, epoch, recoveryId});
}

void CbSessionClosed(uint64_t bridgeId, AutoReconnectProtocol::CloseReason /*reason*/, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_StateMu);
    auto it = g_AssocByBridge.find(bridgeId);
    if (it != g_AssocByBridge.end()) {
        if (it->second.nativeIndex < kMaxPlayerSlots) g_BridgeByIndex.erase(it->second.nativeIndex);
        g_BridgeBySock.erase(it->second.nativeSock);
        g_AssocByBridge.erase(it);
    }
}

void CbLog(const char* msg, void* /*user*/) { LogLine(msg); }

int RawServerCloseSocket(uintptr_t s) {
    return SynaptixNetworkBridge::CallOriginalCloseSocket(static_cast<SOCKET>(s));
}

bool InstallNativeHooks(uintptr_t baseExe) {
    if (g_HooksInstalled.load(std::memory_order_acquire)) return true;
    g_FnDTradeInit = reinterpret_cast<tDTradeInit>(baseExe + kRvaDTradeInit);
    g_FnGetSocket = reinterpret_cast<tGetSocket>(baseExe + kRvaGetSocket);

    LPVOID pAccept = reinterpret_cast<LPVOID>(baseExe + kRvaAcceptClientCheck);
    LPVOID pClose = reinterpret_cast<LPVOID>(baseExe + kRvaCloseClientCheck);
    if (MH_CreateHook(pAccept, reinterpret_cast<LPVOID>(&Detour_AcceptClientCheck),
                      reinterpret_cast<LPVOID*>(&g_OrigAcceptClientCheck)) != MH_OK) {
        return false;
    }
    if (MH_CreateHook(pClose, reinterpret_cast<LPVOID>(&Detour_CloseClientCheck),
                      reinterpret_cast<LPVOID*>(&g_OrigCloseClientCheck)) != MH_OK) {
        MH_RemoveHook(pAccept);
        return false;
    }
    if (MH_EnableHook(pAccept) != MH_OK || MH_EnableHook(pClose) != MH_OK) {
        MH_DisableHook(pAccept);
        MH_DisableHook(pClose);
        MH_RemoveHook(pAccept);
        MH_RemoveHook(pClose);
        return false;
    }
    g_HooksInstalled.store(true, std::memory_order_release);
    return true;
}

} // namespace

int Lua_ApplyAutoReconnectPolicy(lua_State* L) {
    if (!L) return 0;
    std::lock_guard<std::recursive_mutex> luaLk(g_LuaMutex);
    Policy p{};
    const int top = lua_gettop(L);
    lua_getglobal(L, "System_Mod_AutoReconnect");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "Config");
        if (lua_istable(L, -1)) {
            auto getBool = [L](const char* k, bool def) {
                lua_getfield(L, -1, k);
                bool v = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : def;
                lua_pop(L, 1);
                return v;
            };
            auto getU32 = [L](const char* k, uint32_t def) {
                lua_getfield(L, -1, k);
                uint32_t v = lua_isnumber(L, -1) ? static_cast<uint32_t>(lua_tonumber(L, -1)) : def;
                lua_pop(L, 1);
                return v;
            };
            auto getU64 = [L](const char* k, uint64_t def) {
                lua_getfield(L, -1, k);
                uint64_t v = lua_isnumber(L, -1) ? static_cast<uint64_t>(lua_tonumber(L, -1)) : def;
                lua_pop(L, 1);
                return v;
            };
            auto getStr = [L](const char* k, const char* def) {
                lua_getfield(L, -1, k);
                std::string s = lua_isstring(L, -1) ? lua_tostring(L, -1) : def;
                lua_pop(L, 1);
                return s;
            };

            p.enabled = getBool("Enabled", false);
            p.listenHost = getStr("TlsListenHost", "0.0.0.0");
            p.listenPort = static_cast<uint16_t>(getU32("TlsListenPort", 27880));
            p.nativeBackendPort = static_cast<uint16_t>(getU32("NativeBackendPort", 27780));
            p.storeLoc = (getStr("CertStoreLocation", "LocalMachine") == "CurrentUser")
                             ? ::AutoReconnect::Tls::StoreLocation::CurrentUser
                             : ::AutoReconnect::Tls::StoreLocation::LocalMachine;
            p.storeName = getStr("CertStoreName", "My");
            p.certThumbprint = getStr("CertThumbprint", "");
            p.allowEphemeralDevCert = getBool("AllowEphemeralDevCert", false);
            p.devCertDnsName = getStr("DevCertDnsName", "localhost");
            p.limits.graceMs = p.limits.ClampGrace(getU32("GraceMs", 30000));
            p.limits.handshakeTimeoutMs = getU32("AdmissionTtlMs", 5000);
            p.limits.maxRecord = getU32("MaxRecordBytes", 65535);
            p.limits.s2cJournalBytes = getU64("PerSessionS2CBytes", 8ull << 20);
            p.limits.c2sJournalBytes = getU64("PerSessionC2SBytes", 1ull << 20);
            p.limits.sessionHardBytes = getU64("PerSessionHardBytes", 16ull << 20);
            p.limits.aggregateBytes = getU64("AggregateServerBytes", 256ull << 20);
            p.limits.provisionalGlobal = getU32("MaxProvisionalGlobal", 100);
            p.limits.provisionalPerIp = getU32("MaxProvisionalPerIp", 4);
            p.logEvents = getBool("LogEvents", false);

            const std::string digestHex = getStr("ExpectedBuildDigestHex", "");
            if (!digestHex.empty()) {
                if (::AutoReconnect::Tls::ParsePinHex(digestHex.c_str(), p.expectedBuildDigest)) {
                    p.enforceBuildDigest = true;
                } else {
                    p.enabled = false;
                }
            }
        }
    }
    lua_settop(L, top);

    std::lock_guard<std::mutex> lk(g_PolicyMu);
    g_Policy = std::move(p);
    return 0;
}

void Install() {
    Policy pol{};
    {
        std::lock_guard<std::mutex> lk(g_PolicyMu);
        pol = g_Policy;
    }
    if (!pol.enabled) {
        return; // Shipped default: disabled -> zero hooks, zero overhead, zero behaviour change.
    }

    g_BaseExe = SynaptixCore::GetExeBase();
    if (!g_BaseExe) {
        LogLine("Disabled: ZoneServer base address unavailable.");
        return;
    }

    // Load TLS server certificate & verify private-key accessibility BEFORE hooking anything.
    std::string certErr;
    ::AutoReconnect::Tls::CertHandle cert;
    if (pol.allowEphemeralDevCert) {
        ::AutoReconnect::Tls::EphemeralCertParams ep{};
        ep.dnsName = pol.devCertDnsName;
        cert = ::AutoReconnect::Tls::CreateEphemeralSelfSigned(ep, &certErr);
        if (cert.Valid()) {
            auto der = cert.Der();
            uint8_t spki[32] = {};
            if (::AutoReconnect::Tls::SpkiSha256(der.data(), der.size(), spki)) {
                char pinMsg[192];
                snprintf(pinMsg, sizeof(pinMsg),
                         "DEV ephemeral TLS cert active (SPKI SHA256=%s)",
                         ::AutoReconnect::Tls::ToHex(spki, 32).c_str());
                LogLine(pinMsg);
            }
        }
    } else {
        cert = ::AutoReconnect::Tls::FindCertificateByThumbprint(
            pol.storeLoc, pol.storeName.c_str(), pol.certThumbprint.c_str(), &certErr);
    }
    if (!cert.Valid()) {
        LogLine("Fail-closed: server TLS certificate/private key unavailable.");
        return;
    }
    auto cred = ::AutoReconnect::Tls::ServerCredential::Create(cert, &certErr);
    if (!cred) {
        LogLine("Fail-closed: Schannel AcquireCredentialsHandle failed.");
        return;
    }

    if (!InstallNativeHooks(g_BaseExe)) {
        LogLine("Fail-closed: native Accept/CloseClientCheck hook install failed.");
        return;
    }

    // Detect live native framing mode (Plain vs Encrypted) from CNetProcess.
    ::AutoReconnect::FrameMode frameMode = ::AutoReconnect::FrameMode::Plain;
    void* pNetProc = *reinterpret_cast<void**>(g_BaseExe + kRvaNetProcess);
    bool useCrypt = false;
    if (pNetProc && ZoneEngineObservers::ReadProcessUseCrypt(pNetProc, useCrypt) && useCrypt) {
        frameMode = ::AutoReconnect::FrameMode::Encrypted;
    }

    SynaptixNetworkBridge::SetTranslateAcceptedObserver(&OnTranslateAccepted);
    SynaptixNetworkBridge::SetCloseSocketObserver(&OnNativeCloseSocket);
    ZoneEngineObservers::SetPreOnLoopObserver(&OnPreOnLoop);
    ZoneEngineObservers::SetPostOnLoopObserver(&OnPostOnLoop);
    ZoneEngineObservers::SetPostRecvDispatchObserver(&OnPostRecvDispatch);
    ZoneEngineObservers::SetPostLoadSendMsgObserver(&OnPostLoadSendMsg);

    ::AutoReconnect::Bridge::ServerBridgeConfig scfg{};
    scfg.listenHost = pol.listenHost;
    scfg.listenPort = pol.listenPort;
    scfg.nativeBackendPort = pol.nativeBackendPort;
    scfg.credential = cred;
    scfg.frameMode = frameMode;
    scfg.limits = pol.limits;
    std::memcpy(scfg.expectedBuildDigest, pol.expectedBuildDigest, sizeof(scfg.expectedBuildDigest));
    scfg.enforceBuildDigest = pol.enforceBuildDigest;
    scfg.socketOps.rawCloseSocket = &RawServerCloseSocket;

    ::AutoReconnect::Bridge::ServerBridgeCallbacks scb{};
    scb.onReserveBackendTuple = &CbReserveTuple;
    scb.onReleaseBackendTuple = &CbReleaseTuple;
    scb.onArmQuery = &CbArmQuery;
    scb.onResumeValidateIdentity = &CbResumeValidateIdentity;
    scb.onOuterLost = &CbOuterLost;
    scb.onInputFenceReached = &CbInputFenceReached;
    scb.onReadyForOpen = &CbReadyForOpen;
    scb.onSessionClosed = &CbSessionClosed;
    scb.onLog = &CbLog;

    std::string startErr;
    if (!GetBridge().Start(scfg, scb, &startErr)) {
        SynaptixNetworkBridge::SetTranslateAcceptedObserver(nullptr);
        SynaptixNetworkBridge::SetCloseSocketObserver(nullptr);
        ZoneEngineObservers::SetPreOnLoopObserver(nullptr);
        ZoneEngineObservers::SetPostOnLoopObserver(nullptr);
        ZoneEngineObservers::SetPostRecvDispatchObserver(nullptr);
        ZoneEngineObservers::SetPostLoadSendMsgObserver(nullptr);
        LogLine("Fail-closed: ServerBridge failed to bind/start TLS listener.");
        return;
    }

    g_Running.store(true, std::memory_order_release);
    char okMsg[192];
    snprintf(okMsg, sizeof(okMsg),
             "Server TLS listener active on %s:%u -> 127.0.0.1:%u (grace=%ums)",
             pol.listenHost.c_str(), static_cast<unsigned>(GetBridge().BoundListenPort()),
             static_cast<unsigned>(pol.nativeBackendPort), static_cast<unsigned>(pol.limits.graceMs));
    LogLine(okMsg);
}

void SignalShutdown() {
    // Safe under DLL_PROCESS_DETACH loader lock: signal-only, NEVER joins threads!
    SynaptixNetworkBridge::SetTranslateAcceptedObserver(nullptr);
    SynaptixNetworkBridge::SetCloseSocketObserver(nullptr);
    ZoneEngineObservers::SetPreOnLoopObserver(nullptr);
    ZoneEngineObservers::SetPostOnLoopObserver(nullptr);
    ZoneEngineObservers::SetPostRecvDispatchObserver(nullptr);
    ZoneEngineObservers::SetPostLoadSendMsgObserver(nullptr);
    if (g_BridgeCreated.load(std::memory_order_acquire)) {
        GetBridge().SignalStop();
    }
    g_Running.store(false, std::memory_order_release);
}

void Stop() {
    SignalShutdown();
    if (g_BridgeCreated.load(std::memory_order_acquire)) {
        GetBridge().Stop(); // Joins reactor worker cleanly outside loader lock.
    }
    std::lock_guard<std::mutex> lk(g_StateMu);
    g_ReservedByLocalPort.clear();
    g_BridgeBySock.clear();
    g_AssocByBridge.clear();
    g_BridgeByIndex.clear();
}

bool IsEnabled() {
    std::lock_guard<std::mutex> lk(g_PolicyMu);
    return g_Policy.enabled;
}

bool IsRunning() { return g_Running.load(std::memory_order_acquire); }

bool ObserveClientLinePacket(unsigned int clientIndex, uint8_t byType0, uint8_t byType1) {
    if (!g_Running.load(std::memory_order_relaxed)) return false;
    // Non-consuming observer for native field transitions:
    //   [1, 6]  MoveLobbyRequest
    //   [3, 41] ExitWorldRequest
    if ((byType0 == 1 && byType1 == 6) || (byType0 == 3 && byType1 == 41)) {
        uint64_t bridgeId = 0;
        {
            std::lock_guard<std::mutex> lk(g_StateMu);
            auto it = g_BridgeByIndex.find(clientIndex);
            if (it != g_BridgeByIndex.end()) {
                bridgeId = it->second;
                auto ait = g_AssocByBridge.find(bridgeId);
                if (ait != g_AssocByBridge.end()) ait->second.worldResultSeen = false;
            }
        }
        if (bridgeId != 0 && g_BridgeCreated.load(std::memory_order_acquire)) {
            GetBridge().NotifyNativeDisarm(bridgeId);
        }
    }
    return false; // NEVER consume native packets
}

bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType,
                    const uint8_t* /*body*/, uint32_t /*bodyLen*/) {
    if (!pPlayer || !g_BaseExe || !g_Running.load(std::memory_order_relaxed)) return false;
    const uintptr_t baseArr = g_BaseExe + kRvaPlayerArray;
    const uintptr_t ptr = reinterpret_cast<uintptr_t>(pPlayer);
    if (ptr < baseArr) return false;
    const size_t diff = static_cast<size_t>(ptr - baseArr);
    if (diff % kSizeofPlayer != 0) return false;
    const uint32_t idx = static_cast<uint32_t>(diff / kSizeofPlayer);
    if (idx >= kMaxPlayerSlots) return false;
    return ObserveClientLinePacket(idx, byType, bySubType);
}

} // namespace AutoReconnect
} // namespace Mods
