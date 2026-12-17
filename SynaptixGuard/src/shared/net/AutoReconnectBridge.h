#pragma once
// AutoReconnectBridge.h - In-process WSAPoll nonblocking TLS bridge reactor for both Server and Client.
//
// Zero game/native/Lua/ImGui dependencies: depends only on AutoReconnectProtocol.h, AutoReconnect.h,
// and AutoReconnectTls.h. Compiled into Synaptix.Client (Win32), Synaptix.Server (x64), and the
// standalone AutoReconnectTests target so production transport code is directly exercised end-to-end.
//
// Threading & shutdown invariants:
//   * Each bridge runs one dedicated WSAPoll reactor thread (max 10 ms wait). All TlsEngine and
//     Episode/Journal/InboundPipe mutations happen strictly on that reactor thread.
//   * Client certificate verification (VerifyServerCertificate) runs on a bounded background verifier
//     thread tagged with a monotonic generation id; stale/cancelled completions are ignored.
//   * SignalStop() is non-blocking (never joins) and safe under DLL_PROCESS_DETACH loader lock.
//   * Stop() cancels I/O and joins workers; call ONLY outside loader lock.
//   * Secrets and resume tokens are never logged.

#include <cstdint>
#include <memory>
#include <string>

#include "net/AutoReconnect.h"
#include "net/AutoReconnectTls.h"
#include "protocol/AutoReconnectProtocol.h"

struct sockaddr;

namespace AutoReconnect {
namespace Bridge {

uint64_t MonotonicNowMs();

// Default v1 build compatibility digest ("SynaptixAutoReconnect-v1-415" SHA-256).
void DefaultBuildDigest(uint8_t out[Proto::BuildDigestSize]);

// Optional raw OS socket trampolines so client/server DLLs bypass their own Winsock detours
// cleanly without recursion. Null pointers default to standard ::connect / ::closesocket.
struct SocketOps {
    int (*rawConnect)(uintptr_t sock, const struct sockaddr* name, int namelen) = nullptr;
    int (*rawCloseSocket)(uintptr_t sock) = nullptr;
    void (*beginBypass)() = nullptr;
    void (*endBypass)() = nullptr;
};

// -------------------------------------------------------------------------------------------------
// Server Bridge (dedicated TLS listener -> fixed 127.0.0.1:<nativeBackendPort>)
// -------------------------------------------------------------------------------------------------
struct ServerBridgeConfig {
    std::string listenHost = "0.0.0.0";
    uint16_t listenPort = 27880;        // 0 = OS ephemeral port (tests)
    uint16_t nativeBackendPort = 27780; // fixed 127.0.0.1 server-side; never client-selected host
    std::shared_ptr<Tls::ServerCredential> credential;
    FrameMode frameMode = FrameMode::Plain;
    Limits limits;
    uint8_t expectedBuildDigest[Proto::BuildDigestSize] = {};
    bool enforceBuildDigest = false;
    bool autoApplyC2SForTest = false;   // tests without native ZoneServer: mark C2S applied on inner write
    SocketOps socketOps;
};

struct ServerBridgeCallbacks {
    // Invoked BEFORE backend connect() after binding an exclusive ephemeral 127.0.0.1 source port.
    // outerIpv4NetOrder is the original outer client's IPv4 address (network byte order).
    void (*onReserveBackendTuple)(uint64_t bridgeId, uint16_t localPort, uint16_t nativePort,
                                  uint32_t outerIpv4NetOrder, void* user) = nullptr;
    void (*onReleaseBackendTuple)(uint64_t bridgeId, uint16_t localPort, void* user) = nullptr;

    // Invoked on C->S Arm(1). Return true iff the server observed native [3,2] on this bridge's
    // native connection with unchanged socket serial; output opaque nativeIdentity (socket+char serial).
    // When null, tests auto-arm using bridgeId as nativeIdentity.
    bool (*onArmQuery)(uint64_t bridgeId, uint64_t& outNativeIdentity, void* user) = nullptr;

    // Invoked on Resume to revalidate that native socket+character serial still match armedIdentity.
    // When null, identity matches.
    bool (*onResumeValidateIdentity)(uint64_t bridgeId, uint64_t armedNativeIdentity, void* user) = nullptr;

    // Invoked when an armed session loses its outer TLS channel (queue pre-OnLoop DTradeInit).
    void (*onOuterLost)(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId, void* user) = nullptr;

    // Invoked once server native C2S applied bytes reach the client's InputFence.
    // When non-null, adapter runs 2nd DTradeInit, captures S2C producer fence, and calls
    // NotifyNativeOutputFence(). When null (tests), bridge immediately uses s2cJournal.ProducedFence().
    void (*onInputFenceReached)(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId,
                                Fence c2sFence, void* user) = nullptr;

    // Invoked after ReadyAck to schedule Open on the native main-loop owner boundary.
    // When null (tests), bridge transitions to Open immediately.
    void (*onReadyForOpen)(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId, void* user) = nullptr;

    void (*onSessionClosed)(uint64_t bridgeId, Proto::CloseReason reason, void* user) = nullptr;
    void (*onLog)(const char* msg, void* user) = nullptr;
    void* user = nullptr;
};

class ServerBridge {
public:
    ServerBridge();
    ~ServerBridge();
    ServerBridge(const ServerBridge&) = delete;
    ServerBridge& operator=(const ServerBridge&) = delete;

    bool Start(const ServerBridgeConfig& cfg, const ServerBridgeCallbacks& cb,
               std::string* errorOut = nullptr);
    void SignalStop(); // signal-only; safe under DLL_PROCESS_DETACH
    void Stop();       // cancels I/O and joins worker thread (outside loader lock)
    bool Running() const;
    uint16_t BoundListenPort() const;

    // Native-owner notifications (thread-safe; queued to reactor):
    void NotifyNativeAppliedC2S(uint64_t bridgeId, uint64_t deltaBytes);
    void NotifyNativeOutputFence(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId, Fence s2cFence);
    void NotifyNativeOpenApproved(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId);
    void NotifyNativeDisarm(uint64_t bridgeId);
    void NotifyNativeRevoke(uint64_t bridgeId, Proto::CloseReason reason);

    // Diagnostics / test helpers:
    bool ForceDropOuterForTest(uint64_t bridgeId);
    size_t ActiveSessionCount() const;
    size_t ProvisionalCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// -------------------------------------------------------------------------------------------------
// Client Bridge (private exclusive 127.0.0.1 acceptor <-> dedicated server TLS endpoint)
// -------------------------------------------------------------------------------------------------
enum class ClientUiState : uint8_t {
    Idle = 0,
    Active,
    Lost,
    Retrying,
    Authenticating,
    Synchronizing,
    Ready,
    Expired,
    Displaced,
    Rejected,
    Closing,
};

struct ClientStatusSnapshot {
    ClientUiState uiState = ClientUiState::Idle;
    Proto::Phase phase = Proto::Phase::Starting;
    Proto::CloseReason terminalReason = Proto::CloseReason::UserExit;
    bool armed = false;
    bool inputBlocked = false;
    bool timingSynchronized = false;
    bool hasSession = false;
    uint32_t attemptNumber = 0;
    uint32_t nextRetryInMs = 0;
    uint32_t remainingMs = 0;
    uint32_t epoch = 0;
    uint64_t recoveryId = 0;
    uint64_t c2sSent = 0;
    uint64_t c2sAcked = 0;
    uint64_t s2cDelivered = 0;
    uint64_t s2cApplied = 0;
};

struct ClientBridgeConfig {
    std::string tlsHost = "127.0.0.1";
    uint16_t tlsPort = 27880;
    uint16_t nativeTargetPort = 27780;
    Tls::VerifyParams verifyParams;
    FrameMode frameMode = FrameMode::Plain;
    Limits limits;
    uint8_t buildDigest[Proto::BuildDigestSize] = {};
    uint32_t provisionalAcceptTimeoutMs = 100; // spec: max 100 ms wait for connect tuple publication
    bool autoApplyS2CForTest = false;          // tests without native client parser
    SocketOps socketOps;
};

struct ClientBridgeCallbacks {
    void (*onInputGateChanged)(bool blocked, void* user) = nullptr;
    // Called after Resumed when input gate is closed. Adapter drains in-flight native sends and
    // calls NotifyInputFenceCaptured(). When null (tests), bridge uses c2sJournal.ProducedFence().
    void (*onCaptureInputFence)(uint32_t epoch, uint64_t recoveryId, void* user) = nullptr;
    // Called on terminal timeout/user-exit/rejection so game owner invokes CNetworkMgr::Close + WM_CLOSE.
    void (*onTerminalExit)(Proto::CloseReason reason, void* user) = nullptr;
    void (*onLog)(const char* msg, void* user) = nullptr;
    void* user = nullptr;
};

class ClientBridge {
public:
    ClientBridge();
    ~ClientBridge();
    ClientBridge(const ClientBridge&) = delete;
    ClientBridge& operator=(const ClientBridge&) = delete;

    bool Start(const ClientBridgeConfig& cfg, const ClientBridgeCallbacks& cb,
               std::string* errorOut = nullptr);
    void SignalStop(); // signal-only; safe under DLL_PROCESS_DETACH
    void Stop();       // cancels I/O and joins reactor + verifier threads
    bool Running() const;
    uint16_t BoundLoopbackPort() const;

    // Authorize an exact local ephemeral port from native connect() to our private loopback listener.
    // Unregistered local peers are closed after provisionalAcceptTimeoutMs without forwarding bytes.
    void RegisterExpectedLocalPeer(uint16_t localClientPort);
    void NotifyNativeInnerClosed();

    // Lifecycle / game-state controls (thread-safe; queued to reactor):
    void RequestArm();
    void RequestDisarm(Proto::DisarmReason reason);
    void NotifyNativeAppliedS2C(uint64_t deltaBytes);
    void NotifyInputFenceCaptured(uint32_t epoch, uint64_t recoveryId, Fence c2sFence);
    void RequestUserExit();
    void FinishTerminalClose(); // closes inner socket after game owner executed CNetworkMgr::Close

    ClientStatusSnapshot GetStatus() const;

    // Test / fault-injection controls (never exposed to production player gameplay):
    void InjectOuterDropForTest(uint32_t holdRetryMs = 0);
    void CancelRetryHoldForTest();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Bridge
} // namespace AutoReconnect
