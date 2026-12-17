// Client-side AutoReconnect implementation for RF_Online.bin (Win32 x86).
// Zero ../ includes. Overlay uses UI::Ether (EtherKit.h) + ImDrawList exclusively.

#include "core/Globals.h"
#include "mods/AutoReconnect.h"
#include "MinHook.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "imgui.h"
#include "net/AutoReconnect.h"
#include "net/AutoReconnectBridge.h"
#include "net/AutoReconnectTls.h"
#include "protocol/AutoReconnectProtocol.h"
#include "ui/EtherKit.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>

// External bridge hooks defined in hooks/Winsock.cpp.
namespace Hooks {
namespace WinsockBridge {
void SetRedirectConnectObserver(
    bool (*fn)(SOCKET s, const struct sockaddr_in* origDst, struct sockaddr_in* outLoopbackDst));
void SetNotifyConnectResultObserver(
    void (*fn)(SOCKET s, const struct sockaddr_in* origDst, int connectRet, int lastError));
void SetNotifyCloseSocketObserver(void (*fn)(SOCKET s));
void BeginBridgeBypass();
void EndBridgeBypass();
int CallOriginalConnect(SOCKET s, const struct sockaddr* name, int namelen);
int CallOriginalCloseSocket(SOCKET s);
} // namespace WinsockBridge
} // namespace Hooks

namespace Mods {

namespace {

// Verified RF_Online_415.bin / prebuilt RF_Online.bin VAs (binary_verification.json: 7/7 Match=true).
constexpr uintptr_t kVaNativeSendBody      = 0x008953C0; // sub_8953C0
constexpr uintptr_t kVaNativeSendRingPush  = 0x00894A90; // sub_894A90
constexpr uintptr_t kVaNativeRecvProcess   = 0x00897B40; // sub_897B40
constexpr uintptr_t kVaNativeInputHotkey   = 0x0054CBB0; // sub_54CBB0
constexpr uintptr_t kVaNativeInputAction   = 0x0054DD90; // sub_54DD90
constexpr uintptr_t kVaNativeInputPolled   = 0x0054EDA0; // sub_54EDA0
constexpr uintptr_t kVaNetworkMgrClose     = 0x00553850; // CNetworkMgr::Close
constexpr uintptr_t kVaNetworkMgrPtr       = 0x027BB994; // dword_27BB994

// Native client ring buffer offsets captured dynamically from P (sub_8953C0 / sub_897B40).
constexpr size_t kOffProcRecvRingArr = 66972;
constexpr size_t kOffProcSendRingArr = 66976;
constexpr size_t kRingStride         = 80;

#pragma pack(push, 1)
struct NativeRingPrefix {
    uint32_t capacity;
    uint32_t extra;
    uint32_t popCycle;
    uint32_t popIndex;
    uint32_t pushCycle;
    uint32_t pushIndex;
};
#pragma pack(pop)
static_assert(sizeof(NativeRingPrefix) == 24, "NativeRingPrefix must be 24 bytes");

using tNativeSendBody = int(__thiscall*)(void* pThis, uint32_t slot, uint8_t* pType,
                                         const char* pMsg, uint16_t wLen);
using tNativeSendPush = void(__thiscall*)(void* pRing, uint32_t addSize);
using tNativeRecvProc = void(__thiscall*)(void* pThis, uint32_t slot);
using tNativeInputFn  = void(__thiscall*)(void* pThis);
using tNetMgrClose    = void*(__thiscall*)(void* pNetMgr, uint8_t closeType, int channel,
                                           char slowClose);

struct ClientConfig {
    bool enabled = false;
    uint32_t zoneIpNetOrder = 0;
    uint16_t zonePort = 27780;
    std::string tlsHost;
    uint16_t tlsPort = 27880;
    ::AutoReconnect::Tls::VerifyParams verify{};
    uint8_t buildDigest[AutoReconnectProtocol::BuildDigestSize] = {};
    bool reducedMotion = false;
    bool logEvents = false;
};

ClientConfig g_Cfg{};
std::atomic<bool> g_BridgeCreated{false};

// Immortal process-lifetime heap singleton so CRT teardown under DLL_PROCESS_DETACH
// loader lock NEVER runs ~ClientBridge() -> .join() (matching LicenseManager.cpp).
::AutoReconnect::Bridge::ClientBridge& GetBridge() {
    static auto* s_pBridge = new ::AutoReconnect::Bridge::ClientBridge();
    g_BridgeCreated.store(true, std::memory_order_release);
    return *s_pBridge;
}
std::recursive_mutex g_SendMu;
std::mutex g_StateMu;

SOCKET g_InterceptedNativeSock = INVALID_SOCKET;
void* g_CapturedNetProc = nullptr;
uint32_t g_CapturedSlot = 0;
bool g_SendRingBaselineSet = false;
uint32_t g_BaseSendCycle = 0, g_BaseSendIdx = 0;
uint64_t g_C2SProducedRecords = 0;
uint64_t g_C2SProducedBytes = 0;

bool g_RecvRingBaselineSet = false;
uint32_t g_BaseRecvCycle = 0, g_BaseRecvIdx = 0;
uint64_t g_S2CAppliedBytes = 0;

std::atomic<bool> g_HooksInstalled{false};
std::atomic<bool> g_PendingCaptureFence{false};
uint32_t g_PendingFenceEpoch = 0;
uint64_t g_PendingFenceRecoveryId = 0;

std::atomic<bool> g_PendingTerminalExit{false};
std::atomic<uint16_t> g_PendingTerminalReason{0};

tNativeSendBody g_OrigSendBody = nullptr;
tNativeSendPush g_OrigSendPush = nullptr;
tNativeRecvProc g_OrigRecvProc = nullptr;
tNativeInputFn  g_OrigInputHotkey = nullptr;
tNativeInputFn  g_OrigInputAction = nullptr;
tNativeInputFn  g_OrigInputPolled = nullptr;

std::string Trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

bool ParseHostPort(const std::string& hp, std::string& outHost, uint16_t& outPort) {
    const size_t colon = hp.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= hp.size()) return false;
    outHost = Trim(hp.substr(0, colon));
    const int p = std::atoi(hp.substr(colon + 1).c_str());
    if (p <= 0 || p > 65535) return false;
    outPort = static_cast<uint16_t>(p);
    return !outHost.empty();
}

bool ParseIpv4Addr(const std::string& host, uint32_t& outNetOrder) {
    IN_ADDR a{};
    if (::InetPtonA(AF_INET, host.c_str(), &a) == 1) {
        outNetOrder = a.S_un.S_addr;
        return true;
    }
    if (host == "localhost") {
        outNetOrder = htonl(INADDR_LOOPBACK);
        return true;
    }
    return false;
}

bool LoadClientConfig(ClientConfig& out) {
    out = ClientConfig{};
    ::AutoReconnect::Bridge::DefaultBuildDigest(out.buildDigest);

    char exePath[MAX_PATH] = {};
    if (::GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0) return false;
    std::string dir(exePath);
    const size_t slash = dir.find_last_of("\\/");
    if (slash != std::string::npos) dir.resize(slash + 1);
    const std::string iniPath = dir + "Synaptix\\Config\\AutoReconnect.ini";

    std::ifstream f(iniPath);
    if (!f.is_open()) return false;

    std::string zoneEp, tlsEp, pinCur, pinNext, trustStr, revStr, digestHex;
    std::string line;
    while (std::getline(f, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = Trim(line.substr(0, eq));
        const std::string v = Trim(line.substr(eq + 1));
        if (k == "Enabled") out.enabled = (v == "1" || v == "true" || v == "TRUE");
        else if (k == "ZoneEndpoint") zoneEp = v;
        else if (k == "TlsEndpoint") tlsEp = v;
        else if (k == "ServerName") out.verify.serverName = v;
        else if (k == "SpkiPinCurrent") pinCur = v;
        else if (k == "SpkiPinNext") pinNext = v;
        else if (k == "TrustMode") trustStr = v;
        else if (k == "RevocationMode") revStr = v;
        else if (k == "VerifyTimeoutMs") {
            const int ms = std::atoi(v.c_str());
            out.verify.urlRetrievalTimeoutMs = static_cast<uint32_t>(std::clamp(ms, 100, 5000));
        } else if (k == "BuildDigestHex") digestHex = v;
        else if (k == "ReducedMotion") out.reducedMotion = (v == "1" || v == "true");
        else if (k == "LogEvents") out.logEvents = (v == "1" || v == "true");
    }

    if (!out.enabled) return false;

    std::string zoneHost;
    if (!ParseHostPort(zoneEp, zoneHost, out.zonePort) || !ParseIpv4Addr(zoneHost, out.zoneIpNetOrder)) {
        return false;
    }
    if (!ParseHostPort(tlsEp, out.tlsHost, out.tlsPort) || out.verify.serverName.empty()) {
        return false;
    }
    uint32_t tlsIpCheck = 0;
    if (!ParseIpv4Addr(out.tlsHost, tlsIpCheck)) return false;

    out.verify.pinCount = 0;
    if (!pinCur.empty()) {
        if (!::AutoReconnect::Tls::ParsePinHex(pinCur.c_str(), out.verify.pins[0])) return false;
        out.verify.pinCount = 1;
    }
    if (!pinNext.empty()) {
        if (!::AutoReconnect::Tls::ParsePinHex(pinNext.c_str(), out.verify.pins[out.verify.pinCount])) {
            return false;
        }
        ++out.verify.pinCount;
    }
    if (out.verify.pinCount == 0) return false; // Fail-closed: SPKI pin required.

    out.verify.trustMode = (trustStr == "PinnedSelfSigned")
                               ? ::AutoReconnect::Tls::TrustMode::PinnedSelfSigned
                               : ::AutoReconnect::Tls::TrustMode::System;
    out.verify.revocation = (revStr == "None")
                                ? ::AutoReconnect::Tls::RevocationMode::None
                                : ::AutoReconnect::Tls::RevocationMode::Online;
    if (!digestHex.empty()) {
        if (!::AutoReconnect::Tls::ParsePinHex(digestHex.c_str(), out.buildDigest)) return false;
    }
    return true;
}

const NativeRingPrefix* ResolveRing(void* pNetProc, size_t arrOffset, uint32_t slot) {
    if (!pNetProc || slot > 16) return nullptr;
    const uintptr_t fieldAddr = reinterpret_cast<uintptr_t>(pNetProc) + arrOffset;
    if (!SafeRead::Readable(fieldAddr, sizeof(uintptr_t))) return nullptr;
    const uintptr_t ringArr = *reinterpret_cast<const uintptr_t*>(fieldAddr);
    if (ringArr == 0) return nullptr;
    const uintptr_t ringAddr = ringArr + static_cast<size_t>(slot) * kRingStride;
    if (SafeRead::IsBad(reinterpret_cast<const void*>(ringAddr), sizeof(NativeRingPrefix))) {
        return nullptr;
    }
    return reinterpret_cast<const NativeRingPrefix*>(ringAddr);
}

// -------------------------------------------------------------------------------------------------
// WinsockBridge redirect hooks
// -------------------------------------------------------------------------------------------------
bool OnRedirectConnect(SOCKET s, const struct sockaddr_in* origDst,
                       struct sockaddr_in* outLoopbackDst) {
    if (!origDst || !outLoopbackDst || !g_BridgeCreated.load(std::memory_order_acquire) ||
        !GetBridge().Running()) return false;
    if (origDst->sin_addr.S_un.S_addr != g_Cfg.zoneIpNetOrder ||
        ntohs(origDst->sin_port) != g_Cfg.zonePort) {
        return false; // Leave Login (10001), CashShop, ControlPlane (10005), etc. untouched.
    }
    const uint16_t lp = GetBridge().BoundLoopbackPort();
    if (lp == 0) return false;
    std::memset(outLoopbackDst, 0, sizeof(*outLoopbackDst));
    outLoopbackDst->sin_family = AF_INET;
    outLoopbackDst->sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
    outLoopbackDst->sin_port = htons(lp);
    std::lock_guard<std::mutex> lk(g_StateMu);
    g_InterceptedNativeSock = s;
    g_SendRingBaselineSet = false;
    g_RecvRingBaselineSet = false;
    g_C2SProducedRecords = 0;
    g_C2SProducedBytes = 0;
    g_S2CAppliedBytes = 0;
    return true;
}

void OnConnectResult(SOCKET s, const struct sockaddr_in* /*origDst*/, int connectRet, int lastError) {
    if (connectRet != 0 && lastError != WSAEWOULDBLOCK && lastError != WSAEINPROGRESS) return;
    sockaddr_in local{};
    int len = sizeof(local);
    if (::getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0 &&
        g_BridgeCreated.load(std::memory_order_acquire)) {
        GetBridge().RegisterExpectedLocalPeer(ntohs(local.sin_port));
    }
}

void OnNativeCloseSocket(SOCKET s) {
    bool match = false;
    {
        std::lock_guard<std::mutex> lk(g_StateMu);
        if (s == g_InterceptedNativeSock && s != INVALID_SOCKET) {
            g_InterceptedNativeSock = INVALID_SOCKET;
            match = true;
        }
    }
    if (match && g_BridgeCreated.load(std::memory_order_acquire)) {
        GetBridge().NotifyNativeInnerClosed();
    }
}

int RawClientConnect(uintptr_t s, const struct sockaddr* name, int namelen) {
    return Hooks::WinsockBridge::CallOriginalConnect(static_cast<SOCKET>(s), name, namelen);
}

int RawClientClose(uintptr_t s) {
    return Hooks::WinsockBridge::CallOriginalCloseSocket(static_cast<SOCKET>(s));
}

// -------------------------------------------------------------------------------------------------
// Native RF_Online.bin detours
// -------------------------------------------------------------------------------------------------
int __fastcall Detour_NativeSendBody(void* pThis, void* /*edx*/, uint32_t slot, uint8_t* pType,
                                     const char* pMsg, uint16_t wLen) {
    std::lock_guard<std::recursive_mutex> sendLk(g_SendMu);
    // Gate new gameplay sends (main <= 100) while recovery input is blocked; allow internal 101/102.
    if (AutoReconnect::Get().IsInputBlocked() && pType && pType[0] <= 100) {
        return 0; // Defensive gate: return native failure rather than fake success.
    }
    const int res = g_OrigSendBody ? g_OrigSendBody(pThis, slot, pType, pMsg, wLen) : 0;
    if (res != 0 && g_BridgeCreated.load(std::memory_order_acquire) && GetBridge().Running()) {
        std::lock_guard<std::mutex> lk(g_StateMu);
        g_CapturedNetProc = pThis;
        g_CapturedSlot = slot;
        ++g_C2SProducedRecords;
        if (const NativeRingPrefix* r = ResolveRing(pThis, kOffProcSendRingArr, slot)) {
            if (r->capacity > 0) {
                if (!g_SendRingBaselineSet) {
                    g_SendRingBaselineSet = true;
                    g_BaseSendCycle = r->pushCycle;
                    g_BaseSendIdx = r->pushIndex;
                } else {
                    const uint64_t cd = static_cast<uint64_t>(r->pushCycle - g_BaseSendCycle);
                    const int64_t id = static_cast<int64_t>(r->pushIndex) - static_cast<int64_t>(g_BaseSendIdx);
                    const int64_t absBytes = static_cast<int64_t>(cd * r->capacity) + id;
                    if (absBytes > 0) g_C2SProducedBytes = static_cast<uint64_t>(absBytes);
                }
            }
        }
    }
    return res;
}

void __fastcall Detour_NativeSendPush(void* pRing, void* /*edx*/, uint32_t addSize) {
    if (g_OrigSendPush) g_OrigSendPush(pRing, addSize);
}

void __fastcall Detour_NativeRecvProc(void* pThis, void* /*edx*/, uint32_t slot) {
    if (g_OrigRecvProc) g_OrigRecvProc(pThis, slot);
    if (!g_BridgeCreated.load(std::memory_order_acquire) || !GetBridge().Running()) return;
    if (const NativeRingPrefix* r = ResolveRing(pThis, kOffProcRecvRingArr, slot)) {
        if (r->capacity == 0) return;
        uint64_t delta = 0;
        {
            std::lock_guard<std::mutex> lk(g_StateMu);
            if (!g_RecvRingBaselineSet) {
                g_RecvRingBaselineSet = true;
                g_BaseRecvCycle = r->popCycle;
                g_BaseRecvIdx = r->popIndex;
            } else {
                const uint64_t cd = static_cast<uint64_t>(r->popCycle - g_BaseRecvCycle);
                const int64_t id = static_cast<int64_t>(r->popIndex) - static_cast<int64_t>(g_BaseRecvIdx);
                const int64_t absBytes = static_cast<int64_t>(cd * r->capacity) + id;
                if (absBytes > 0 && static_cast<uint64_t>(absBytes) > g_S2CAppliedBytes) {
                    delta = static_cast<uint64_t>(absBytes) - g_S2CAppliedBytes;
                    g_S2CAppliedBytes = static_cast<uint64_t>(absBytes);
                }
            }
        }
        if (delta > 0) {
            GetBridge().NotifyNativeAppliedS2C(delta);
        }
    }
}

void __fastcall Detour_InputHotkey(void* pThis, void* /*edx*/) {
    if (AutoReconnect::Get().IsInputBlocked()) return;
    if (g_OrigInputHotkey) g_OrigInputHotkey(pThis);
}

void __fastcall Detour_InputAction(void* pThis, void* /*edx*/) {
    if (AutoReconnect::Get().IsInputBlocked()) return;
    if (g_OrigInputAction) g_OrigInputAction(pThis);
}

void __fastcall Detour_InputPolled(void* pThis, void* /*edx*/) {
    if (AutoReconnect::Get().IsInputBlocked()) return;
    if (g_OrigInputPolled) g_OrigInputPolled(pThis);
}

bool InstallClientHooks() {
    if (g_HooksInstalled.load(std::memory_order_acquire)) return true;
    struct HookSpec { uintptr_t va; void* detour; void** orig; };
    const HookSpec specs[] = {
        {kVaNativeSendBody,     reinterpret_cast<void*>(&Detour_NativeSendBody), reinterpret_cast<void**>(&g_OrigSendBody)},
        {kVaNativeSendRingPush, reinterpret_cast<void*>(&Detour_NativeSendPush), reinterpret_cast<void**>(&g_OrigSendPush)},
        {kVaNativeRecvProcess,  reinterpret_cast<void*>(&Detour_NativeRecvProc), reinterpret_cast<void**>(&g_OrigRecvProc)},
        {kVaNativeInputHotkey,  reinterpret_cast<void*>(&Detour_InputHotkey),    reinterpret_cast<void**>(&g_OrigInputHotkey)},
        {kVaNativeInputAction,  reinterpret_cast<void*>(&Detour_InputAction),    reinterpret_cast<void**>(&g_OrigInputAction)},
        {kVaNativeInputPolled,  reinterpret_cast<void*>(&Detour_InputPolled),    reinterpret_cast<void**>(&g_OrigInputPolled)},
    };
    size_t created = 0;
    for (const auto& hs : specs) {
        if (MH_CreateHook(reinterpret_cast<LPVOID>(hs.va), hs.detour, hs.orig) != MH_OK) {
            for (size_t j = 0; j < created; ++j) {
                MH_RemoveHook(reinterpret_cast<LPVOID>(specs[j].va));
            }
            return false;
        }
        ++created;
    }
    for (const auto& hs : specs) {
        if (MH_EnableHook(reinterpret_cast<LPVOID>(hs.va)) != MH_OK) {
            for (const auto& r : specs) {
                MH_DisableHook(reinterpret_cast<LPVOID>(r.va));
                MH_RemoveHook(reinterpret_cast<LPVOID>(r.va));
            }
            return false;
        }
    }
    g_HooksInstalled.store(true, std::memory_order_release);
    return true;
}

// -------------------------------------------------------------------------------------------------
// ClientBridge callbacks (reactor thread)
// -------------------------------------------------------------------------------------------------
void CbInputGateChanged(bool blocked, void* user) {
    auto* self = static_cast<AutoReconnect*>(user);
    (void)self;
    // Update atomic through singleton (safe across threads).
    // Handled via member setter below? We store via helper friend or atomic pointer.
    auto* flag = static_cast<std::atomic<bool>*>(user);
    if (flag) flag->store(blocked, std::memory_order_release);
}

void CbCaptureInputFence(uint32_t epoch, uint64_t recoveryId, void* /*user*/) {
    std::lock_guard<std::mutex> lk(g_StateMu);
    g_PendingFenceEpoch = epoch;
    g_PendingFenceRecoveryId = recoveryId;
    g_PendingCaptureFence.store(true, std::memory_order_release);
}

void CbTerminalExit(AutoReconnectProtocol::CloseReason reason, void* /*user*/) {
    g_PendingTerminalReason.store(static_cast<uint16_t>(reason), std::memory_order_release);
    g_PendingTerminalExit.store(true, std::memory_order_release);
}

// -------------------------------------------------------------------------------------------------
// Ether of Heaven / Severed Signal ImGui Renderer (100% RenderBridgeImGuiDrawDataFast-safe!)
// -------------------------------------------------------------------------------------------------
void DrawSeveredSignalCore(ImDrawList* d, ImVec2 c, float radius, float t,
                           ::AutoReconnect::Bridge::ClientUiState st, bool warning,
                           bool reducedMotion, float alpha) {
    using namespace UI::Ether;
    if (alpha <= 0.004f) return;

    const bool isReady = (st == ::AutoReconnect::Bridge::ClientUiState::Ready);
    const bool isTerminal = (st == ::AutoReconnect::Bridge::ClientUiState::Expired ||
                             st == ::AutoReconnect::Bridge::ClientUiState::Displaced ||
                             st == ::AutoReconnect::Bridge::ClientUiState::Rejected ||
                             st == ::AutoReconnect::Bridge::ClientUiState::Closing);
    const Tone coral{224, 122, 134}; // v1 Ether danger/warning tone (#e07a86)
    const Tone accent = isReady ? Ice : (warning ? coral : Gold);
    const Tone coreHi = isReady ? Frost100 : GoldLight;

    const float breathe = reducedMotion ? 0.5f : (0.5f - 0.5f * std::cos(t * Tau / 2.8f));
    const float slowSpin = reducedMotion ? 0.0f : (t * Tau / 8.0f);
    const float revSpin = reducedMotion ? 0.0f : (-t * Tau / 14.0f);
    const float u = radius / 44.0f;

    // Soft local shadow + ambient halo (recessed volume without neon spam).
    Glow(d, c, radius * 1.65f, radius * 1.65f, Ink900(0.45f * alpha), 28);
    Glow(d, c, radius * 1.15f, radius * 1.15f, accent((0.14f + 0.08f * breathe) * alpha), 28);

    // Outer incomplete brushed-titanium astrolabe ring (3 broken arcs).
    const float rOuter = radius;
    const float rMid = radius * 0.78f;
    const float rInner = radius * 0.54f;
    for (int k = 0; k < 3; ++k) {
        const float baseA = slowSpin + static_cast<float>(k) * (Tau / 3.0f);
        const float span = isReady ? (Tau / 3.0f - 0.08f) : (Tau / 3.0f - 0.42f);
        d->PathClear();
        d->PathArcTo(c, rOuter, baseA, baseA + span, 24);
        d->PathStroke(Frost200(0.36f * alpha), 0, 2.2f * u);

        // Chamfered inner rim highlight.
        d->PathClear();
        d->PathArcTo(c, rOuter - 3.0f * u, baseA + 0.06f, baseA + span - 0.06f, 20);
        d->PathStroke(accent(0.55f * alpha), 0, 1.0f * u);
    }

    // Middle counter-rotating dashed ring (18 segments).
    for (int k = 0; k < 18; ++k) {
        if (!isReady && (k % 3 == 2)) continue;
        const float a0 = revSpin + Tau * static_cast<float>(k) / 18.0f;
        const float a1 = a0 + Tau / 18.0f * 0.65f;
        d->PathClear();
        d->PathArcTo(c, rMid, a0, a1, 4);
        d->PathStroke(accent((isTerminal ? 0.25f : 0.48f) * alpha), 0, 1.4f * u);
    }

    // Inner ceramic/obsidian recess + hairline.
    d->AddCircleFilled(c, rInner, Ink800(0.84f * alpha), 32);
    d->AddCircle(c, rInner, Frost200(0.22f * alpha), 32, 1.0f * u);

    // Canonical 4-point Ether Crest star core (brand-emblems.md).
    ImVec2 starPts[8];
    const float starScale = isTerminal ? 0.92f : (0.98f + 0.04f * breathe);
    const float starAngle = reducedMotion ? 0.0f : (isReady ? 0.0f : (breathe * 0.14f));
    Star(c, rInner * 0.86f * starScale, rInner * 0.34f * starScale, starAngle, starPts);
    Fan(d, c, starPts, 8, accent((0.28f + 0.14f * breathe) * alpha), accent(0.05f * alpha));
    d->AddPolyline(starPts, 8, accent((isTerminal ? 0.45f : 0.92f) * alpha), ImDrawFlags_Closed, 1.4f * u);

    // Recessed crystal emitter center.
    d->AddCircleFilled(c, 5.2f * u, accent((0.85f + 0.15f * breathe) * alpha), 20);
    d->AddCircleFilled(c, 2.2f * u, coreHi(0.95f * alpha), 12);
}

void DrawCenteredShadowedText(ImDrawList* d, ImFont* font, float size, float cx, float y,
                              ImU32 color, const char* text, float alpha) {
    if (!font || !text || !text[0] || alpha <= 0.004f) return;
    const ImVec2 sz = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    const ImVec2 pos{std::floor(cx - sz.x * 0.5f + 0.5f), std::floor(y + 0.5f)};
    d->AddText(font, size, {pos.x, pos.y + 2.0f}, UI::Ether::Ink900(0.78f * alpha), text);
    d->AddText(font, size, {pos.x + 1.0f, pos.y + 1.0f}, UI::Ether::Ink900(0.45f * alpha), text);
    d->AddText(font, size, pos, UI::Ether::Fade(color, alpha), text);
}

} // namespace

AutoReconnect& AutoReconnect::Get() {
    static AutoReconnect s_instance;
    return s_instance;
}

void AutoReconnect::Init() {
    if (!IsEnabled()) {
        m_active.store(false, std::memory_order_release);
        return; // Disabled by server ModConfig.lua or LicenseManager (fail-closed).
    }
    if (!LoadClientConfig(g_Cfg)) {
        m_active.store(false, std::memory_order_release);
        return; // Disabled or incomplete config -> native direct TCP untouched.
    }
    m_reducedMotion = g_Cfg.reducedMotion;

    ::AutoReconnect::Bridge::ClientBridgeConfig bcfg{};
    bcfg.tlsHost = g_Cfg.tlsHost;
    bcfg.tlsPort = g_Cfg.tlsPort;
    bcfg.nativeTargetPort = g_Cfg.zonePort;
    bcfg.verifyParams = g_Cfg.verify;
    std::memcpy(bcfg.buildDigest, g_Cfg.buildDigest, sizeof(bcfg.buildDigest));
    bcfg.socketOps.rawConnect = &RawClientConnect;
    bcfg.socketOps.rawCloseSocket = &RawClientClose;
    bcfg.socketOps.beginBypass = &Hooks::WinsockBridge::BeginBridgeBypass;
    bcfg.socketOps.endBypass = &Hooks::WinsockBridge::EndBridgeBypass;

    ::AutoReconnect::Bridge::ClientBridgeCallbacks bcb{};
    bcb.onInputGateChanged = &CbInputGateChanged;
    bcb.onCaptureInputFence = &CbCaptureInputFence;
    bcb.onTerminalExit = &CbTerminalExit;
    bcb.user = &m_inputBlocked;

    std::string err;
    if (!GetBridge().Start(bcfg, bcb, &err)) {
        Core::Log("[AutoReconnect] Fail-closed: ClientBridge failed to start.");
        return;
    }

    if (!InstallClientHooks()) {
        GetBridge().Stop();
        Core::Log("[AutoReconnect] Fail-closed: client native hooks failed; rolled back.");
        return;
    }

    Hooks::WinsockBridge::SetRedirectConnectObserver(&OnRedirectConnect);
    Hooks::WinsockBridge::SetNotifyConnectResultObserver(&OnConnectResult);
    Hooks::WinsockBridge::SetNotifyCloseSocketObserver(&OnNativeCloseSocket);
    m_active.store(true, std::memory_order_release);
    if (g_Cfg.logEvents) {
        Core::Log("[AutoReconnect] Client loopback TLS bridge active.");
    }
}

void AutoReconnect::Update(int gameState) {
    if (!m_active.load(std::memory_order_acquire)) return;

    const bool inGame = (gameState == 20);
    if (inGame && !m_wasInGame) {
        GetBridge().RequestArm();
    } else if (!inGame && m_wasInGame) {
        GetBridge().RequestDisarm(AutoReconnectProtocol::DisarmReason::NativeTransition);
    }
    m_wasInGame = inGame;

    // Clear pending native drag/capture focus once on entering input-blocked state.
    const bool blocked = m_inputBlocked.load(std::memory_order_acquire);
    if (blocked && !m_sentCancelMode) {
        m_sentCancelMode = true;
        if (g_hGameWindow) ::PostMessageA(g_hGameWindow, WM_CANCELMODE, 0, 0);
    } else if (!blocked) {
        m_sentCancelMode = false;
    }

    // Drain pending C2S InputFence capture on the game owner thread.
    if (g_PendingCaptureFence.exchange(false, std::memory_order_acq_rel)) {
        std::lock_guard<std::recursive_mutex> sendLk(g_SendMu);
        ::AutoReconnect::Fence f{};
        uint32_t epoch = 0;
        uint64_t recId = 0;
        {
            std::lock_guard<std::mutex> lk(g_StateMu);
            f.records = g_C2SProducedRecords;
            f.bytes = g_C2SProducedBytes;
            epoch = g_PendingFenceEpoch;
            recId = g_PendingFenceRecoveryId;
        }
        GetBridge().NotifyInputFenceCaptured(epoch, recId, f);
    }

    // Execute feature-initiated terminal shutdown strictly on game owner thread.
    if (g_PendingTerminalExit.exchange(false, std::memory_order_acq_rel)) {
        if (SafeRead::Readable(kVaNetworkMgrPtr, sizeof(void*))) {
            void* pNetMgr = *reinterpret_cast<void* const*>(kVaNetworkMgrPtr);
            if (pNetMgr != nullptr) {
                auto fnClose = reinterpret_cast<tNetMgrClose>(kVaNetworkMgrClose);
                fnClose(pNetMgr, 0, static_cast<int>(g_CapturedSlot), 0);
            }
        }
        if (g_hGameWindow) {
            ::PostMessageA(g_hGameWindow, WM_CLOSE, 0, 0);
        }
        GetBridge().FinishTerminalClose();
    }
}

bool AutoReconnect::HandleWndProc(HWND /*hWnd*/, UINT uMsg, WPARAM wParam, LPARAM /*lParam*/) {
    if (!m_active.load(std::memory_order_acquire)) return false;

#ifdef SYNAPTIX_AUTORECONNECT_TEST
    // Test-only operator panel hotkey: Ctrl+Shift+F11 (never F10, which triggers FrontendDevice9 dumper).
    if (uMsg == WM_KEYDOWN && wParam == VK_F11 &&
        (::GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
        (::GetKeyState(VK_SHIFT) & 0x8000) != 0) {
        m_showTestPanel = !m_showTestPanel;
        return true;
    }
#endif

    const auto st = GetBridge().GetStatus();
    const bool overlayVisible =
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Lost ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Retrying ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Authenticating ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Synchronizing ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Expired ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Displaced ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Rejected ||
        st.uiState == ::AutoReconnect::Bridge::ClientUiState::Closing;

    if (!m_inputBlocked.load(std::memory_order_acquire) && !overlayVisible) return false;

    // Escape invokes orderly single-shot Exit Game while recovery overlay is visible.
    if (overlayVisible && uMsg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        bool expected = false;
        if (m_userExitRequested.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            GetBridge().RequestUserExit();
        }
        return true;
    }

    // Consume native gameplay keyboard & mouse messages; preserve OS close/focus/window sizing.
    switch (uMsg) {
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_CHAR:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MOUSEWHEEL:
        return true;
    default:
        return false;
    }
}

void AutoReconnect::Render(int /*gameState*/) {
    if (!m_active.load(std::memory_order_acquire)) return;
    if (ImGui::GetCurrentContext() == nullptr) return;

    const uint64_t nowMs = ::AutoReconnect::Bridge::MonotonicNowMs();
    const float dt = (m_lastRenderMs == 0)
                         ? 0.016f
                         : std::clamp(static_cast<float>(nowMs - m_lastRenderMs) * 0.001f, 0.0f, 0.1f);
    m_lastRenderMs = nowMs;
    const float t = static_cast<float>(nowMs % 3600000ull) * 0.001f;

    const auto st = GetBridge().GetStatus();
    using UiState = ::AutoReconnect::Bridge::ClientUiState;

    bool showOverlay = true;
    if (st.uiState == UiState::Idle || st.uiState == UiState::Active) {
        if (m_readyFadeAlpha > 0.004f) {
            m_readyFadeAlpha = (std::max)(0.0f, m_readyFadeAlpha - dt / 0.35f);
        } else {
            showOverlay = false;
        }
    } else if (st.uiState == UiState::Ready) {
        m_readyFadeAlpha = 1.0f;
    } else {
        m_readyFadeAlpha = (std::min)(1.0f, m_readyFadeAlpha + dt / 0.18f);
    }

    if (showOverlay) {
        using namespace UI::Ether;
        white = ImGui::GetFontTexUvWhitePixel();
        const ImGuiIO& io = ImGui::GetIO();
        const float W = io.DisplaySize.x;
        const float H = io.DisplaySize.y;
        const float scale = std::clamp((std::min)(W / 1920.0f, H / 1080.0f), 0.65f, 2.0f);
        const float alpha = m_readyFadeAlpha;

        const UiState drawState =
            (st.uiState == UiState::Active || st.uiState == UiState::Idle) ? UiState::Ready : st.uiState;

        ImDrawList* d = ImGui::GetForegroundDrawList();
        // Retain live world under blue-black scrim + 4-edge vignette (no flat opaque black wall).
        d->AddRectFilled({0.0f, 0.0f}, {W, H}, Ink800(0.32f * alpha));
        d->AddRectFilledMultiColor({0.0f, 0.0f}, {W, H * 0.28f}, Ink900(0.64f * alpha), Ink900(0.64f * alpha), Ink900(0.0f), Ink900(0.0f));
        d->AddRectFilledMultiColor({0.0f, H * 0.68f}, {W, H}, Ink900(0.0f), Ink900(0.0f), Ink900(0.66f * alpha), Ink900(0.66f * alpha));
        d->AddRectFilledMultiColor({0.0f, 0.0f}, {W * 0.22f, H}, Ink900(0.56f * alpha), Ink900(0.0f), Ink900(0.0f), Ink900(0.56f * alpha));
        d->AddRectFilledMultiColor({W * 0.78f, 0.0f}, {W, H}, Ink900(0.0f), Ink900(0.56f * alpha), Ink900(0.56f * alpha), Ink900(0.0f));

        const float cx = W * 0.5f;
        const float coreY = H * (420.0f / 1080.0f);
        const float coreRadius = 88.0f * scale;
        const uint32_t remainSec = (st.remainingMs + 999u) / 1000u;
        const bool isWarning = (remainSec > 0 && remainSec <= 10 &&
                                (drawState == UiState::Lost || drawState == UiState::Retrying ||
                                 drawState == UiState::Authenticating || drawState == UiState::Synchronizing));

        DrawSeveredSignalCore(d, {cx, coreY}, coreRadius, t, drawState, isWarning, m_reducedMotion, alpha);

        const char* headline = "Connection interrupted";
        char phaseLine[128] = "Reconnecting automatically...";
        switch (drawState) {
        case UiState::Lost:
            headline = "Connection interrupted";
            snprintf(phaseLine, sizeof(phaseLine), "Reconnecting automatically...");
            break;
        case UiState::Retrying: {
            headline = "Reconnecting...";
            const uint32_t retrySec = (st.nextRetryInMs + 999u) / 1000u;
            snprintf(phaseLine, sizeof(phaseLine), "Attempt %u  |  Retrying in %us",
                     (std::max)(st.attemptNumber, 1u), retrySec);
            break;
        }
        case UiState::Authenticating:
            headline = "Restoring connection...";
            snprintf(phaseLine, sizeof(phaseLine), "Verifying your session");
            break;
        case UiState::Synchronizing:
            headline = "Synchronizing world...";
            snprintf(phaseLine, sizeof(phaseLine), "Restoring your character and surroundings");
            break;
        case UiState::Ready:
            headline = "Connection restored";
            snprintf(phaseLine, sizeof(phaseLine), "Ready to continue");
            break;
        case UiState::Expired:
            headline = "Reconnection timed out";
            snprintf(phaseLine, sizeof(phaseLine), "Closing the game safely...");
            break;
        case UiState::Displaced:
            headline = "Session ended";
            snprintf(phaseLine, sizeof(phaseLine), "This account signed in elsewhere. Closing the game...");
            break;
        case UiState::Rejected:
            headline = "Unable to restore session";
            snprintf(phaseLine, sizeof(phaseLine), "Please sign in again. Closing the game...");
            break;
        case UiState::Closing:
            headline = "Closing...";
            snprintf(phaseLine, sizeof(phaseLine), "Disconnecting safely...");
            break;
        default:
            break;
        }

        ImFont* font = ImGui::GetFont();
        const float headSize = (std::max)(22.0f, 30.0f * scale);
        const float subSize = (std::max)(16.0f, 18.0f * scale);
        const float timerSize = (std::max)(20.0f, 26.0f * scale);

        const float yHead = H * (550.0f / 1080.0f);
        const float yPhase = yHead + headSize + 14.0f * scale;
        const float yTimer = yPhase + subSize + 18.0f * scale;

        DrawCenteredShadowedText(d, font, headSize, cx, yHead, Frost100(1.0f), headline, alpha);
        DrawCenteredShadowedText(d, font, subSize, cx, yPhase, Frost200(0.92f), phaseLine, alpha);

        if (drawState == UiState::Lost || drawState == UiState::Retrying ||
            drawState == UiState::Authenticating || drawState == UiState::Synchronizing) {
            char timerLine[64];
            if (st.timingSynchronized) {
                snprintf(timerLine, sizeof(timerLine), "Exit in %us", remainSec);
            } else {
                snprintf(timerLine, sizeof(timerLine), "Estimated exit in %us", remainSec);
            }
            const Tone coral{224, 122, 134};
            const ImU32 tCol = isWarning ? coral(1.0f) : Gold(1.0f);
            DrawCenteredShadowedText(d, font, timerSize, cx, yTimer, tCol, timerLine, alpha);
        }

        // Footer caution + accessible Exit Game control (>= 44x44px hit target).
        const float yFooter = (std::min)(H - 120.0f * scale, H * (932.0f / 1080.0f));
        DrawCenteredShadowedText(d, font, subSize, cx, yFooter, Frost400(0.95f),
                                 "World view delayed  |  Your character remains in the world.", alpha);

        if (drawState != UiState::Ready) {
            const float btnW = (std::max)(176.0f, 196.0f * scale);
            const float btnH = (std::max)(44.0f, 46.0f * scale);
            const ImVec2 btnPos{std::floor(cx - btnW * 0.5f),
                                std::floor((std::min)(H - btnH - 28.0f, yFooter + subSize + 18.0f * scale))};
            ImGui::SetNextWindowPos(btnPos, ImGuiCond_Always);
            ImGui::SetNextWindowSize({btnW, btnH}, ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Button, Ink800(0.86f * alpha));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Ink600(0.94f * alpha));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, Gold(0.32f * alpha));
            ImGui::PushStyleColor(ImGuiCol_Border, Gold(0.55f * alpha));
            ImGui::PushStyleColor(ImGuiCol_Text, Frost100(alpha));
            if (ImGui::Begin("##AutoReconnectExitOverlay", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
                const bool closing = m_userExitRequested.load(std::memory_order_acquire) ||
                                     drawState == UiState::Closing;
                ImGui::BeginDisabled(closing);
                if (ImGui::Button(closing ? "Closing..." : "Exit Game", {btnW, btnH})) {
                    bool expected = false;
                    if (m_userExitRequested.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                        GetBridge().RequestUserExit();
                    }
                }
                ImGui::EndDisabled();
            }
            ImGui::End();
            ImGui::PopStyleColor(6);
            ImGui::PopStyleVar(4);
        }
    }

#ifdef SYNAPTIX_AUTORECONNECT_TEST
    if (m_showTestPanel) {
        ImGui::SetNextWindowSize({300.0f, 195.0f}, ImGuiCond_FirstUseEver);
        if (ImGui::Begin("AutoReconnect Test Controls (Ctrl+Shift+F11)", &m_showTestPanel)) {
            ImGui::Text("Armed: %s | Epoch: %u | Rem: %ums",
                        st.armed ? "YES" : "NO", st.epoch, st.remainingMs);
            ImGui::Text("C2S: %llu/%llu | S2C: %llu/%llu",
                        static_cast<unsigned long long>(st.c2sAcked),
                        static_cast<unsigned long long>(st.c2sSent),
                        static_cast<unsigned long long>(st.s2cApplied),
                        static_cast<unsigned long long>(st.s2cDelivered));
            if (ImGui::Button("Drop 3s")) GetBridge().InjectOuterDropForTest(3000);
            ImGui::SameLine();
            if (ImGui::Button("Drop 10s")) GetBridge().InjectOuterDropForTest(10000);
            ImGui::SameLine();
            if (ImGui::Button("Drop Grace+5s")) GetBridge().InjectOuterDropForTest(50000);
            if (ImGui::Button("Cancel Retry Hold")) GetBridge().CancelRetryHoldForTest();
        }
        ImGui::End();
    }
#endif
}

void AutoReconnect::SignalShutdown() {
    Hooks::WinsockBridge::SetRedirectConnectObserver(nullptr);
    Hooks::WinsockBridge::SetNotifyConnectResultObserver(nullptr);
    Hooks::WinsockBridge::SetNotifyCloseSocketObserver(nullptr);
    if (g_BridgeCreated.load(std::memory_order_acquire)) {
        GetBridge().SignalStop();
    }
    m_active.store(false, std::memory_order_release);
}

void AutoReconnect::Shutdown() {
    // Non-blocking signal-only shutdown: ModRegistry::ShutdownAll() may run inside
    // DLL_PROCESS_DETACH / ExitProcess where .join() deadlocks under loader lock.
    SignalShutdown();
}

} // namespace Mods
