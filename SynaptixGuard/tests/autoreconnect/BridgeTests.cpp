// End-to-end loopback TCP + real Windows Schannel TLS 1.2+ bridge tests.
// Exercises production AutoReconnectBridge.cpp + AutoReconnect.cpp + AutoReconnectTls.cpp +
// AutoReconnectProtocol.h with real sockets, real ephemeral self-signed certs, SPKI pins,
// mid-stream outer TCP drops, repeated flaps, grace expiry, and unauthorized local peer rejection.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WINSOCK_DEPRECATED_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "TestSuites.h"
#include "net/AutoReconnect.h"
#include "net/AutoReconnectBridge.h"
#include "net/AutoReconnectTls.h"
#include "protocol/AutoReconnectProtocol.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace AutoReconnect;
using namespace AutoReconnect::Bridge;

namespace {

int g_fail = 0;
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            ++g_fail;                                                                    \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                  \
            std::fflush(stdout);                                                         \
        }                                                                                \
    } while (0)

std::vector<uint8_t> MakeNativePlainRecord(uint8_t t0, uint8_t t1, const char* payload) {
    const size_t bodyLen = std::strlen(payload);
    const uint16_t total = static_cast<uint16_t>(4 + bodyLen);
    std::vector<uint8_t> rec(total);
    rec[0] = static_cast<uint8_t>(total & 0xFF);
    rec[1] = static_cast<uint8_t>((total >> 8) & 0xFF);
    rec[2] = t0;
    rec[3] = t1;
    if (bodyLen) std::memcpy(rec.data() + 4, payload, bodyLen);
    return rec;
}

bool SendAll(SOCKET s, const uint8_t* data, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        const int r = ::send(s, reinterpret_cast<const char*>(data + sent),
                             static_cast<int>(n - sent), 0);
        if (r <= 0) return false;
        sent += static_cast<size_t>(r);
    }
    return true;
}

bool RecvExact(SOCKET s, uint8_t* out, size_t n, uint32_t timeoutMs = 4000) {
    DWORD tv = timeoutMs;
    ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    size_t got = 0;
    while (got < n) {
        const int r = ::recv(s, reinterpret_cast<char*>(out + got), static_cast<int>(n - got), 0);
        if (r <= 0) return false;
        got += static_cast<size_t>(r);
    }
    return true;
}

bool RecvNativeRecord(SOCKET s, std::vector<uint8_t>& out, uint32_t timeoutMs = 4000) {
    uint8_t lenBytes[2] = {};
    if (!RecvExact(s, lenBytes, 2, timeoutMs)) return false;
    const uint16_t total = static_cast<uint16_t>(lenBytes[0] | (uint16_t(lenBytes[1]) << 8));
    if (total < 4) return false;
    out.resize(total);
    out[0] = lenBytes[0];
    out[1] = lenBytes[1];
    return RecvExact(s, out.data() + 2, total - 2, timeoutMs);
}

// Simple fake native ZoneServer listener that accepts one inner socket and echoes every
// complete native record with type0 incremented by 1.
class MockNativeServer {
public:
    bool Start() {
        listenSock_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listenSock_ == INVALID_SOCKET) return false;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(listenSock_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(listenSock_, 4) != 0) {
            ::closesocket(listenSock_);
            listenSock_ = INVALID_SOCKET;
            return false;
        }
        int len = sizeof(addr);
        ::getsockname(listenSock_, reinterpret_cast<sockaddr*>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        stop_.store(false);
        th_ = std::thread([this]() { Run(); });
        return true;
    }

    void Stop() {
        stop_.store(true);
        if (listenSock_ != INVALID_SOCKET) {
            ::closesocket(listenSock_);
            listenSock_ = INVALID_SOCKET;
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (clientSock_ != INVALID_SOCKET) {
                ::closesocket(clientSock_);
                clientSock_ = INVALID_SOCKET;
            }
        }
        if (th_.joinable()) th_.join();
    }

    ~MockNativeServer() { Stop(); }

    uint16_t Port() const { return port_; }
    uint32_t AcceptedCount() const { return acceptedCount_.load(); }
    uint32_t ReceivedCount() const { return receivedCount_.load(); }

    // Push an unsolicited S2C native record on the retained native socket (e.g. during Grace!).
    bool PushServerEvent(const std::vector<uint8_t>& rec) {
        std::lock_guard<std::mutex> lk(mu_);
        if (clientSock_ == INVALID_SOCKET) return false;
        return SendAll(clientSock_, rec.data(), rec.size());
    }

private:
    void Run() {
        while (!stop_.load()) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(listenSock_, &rfds);
            timeval tv{0, 50000};
            if (::select(0, &rfds, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET cli = ::accept(listenSock_, nullptr, nullptr);
            if (cli == INVALID_SOCKET) break;
            acceptedCount_.fetch_add(1);
            {
                std::lock_guard<std::mutex> lk(mu_);
                if (clientSock_ != INVALID_SOCKET) ::closesocket(clientSock_);
                clientSock_ = cli;
            }
            while (!stop_.load()) {
                std::vector<uint8_t> rec;
                if (!RecvNativeRecord(cli, rec, 200)) {
                    const int err = ::WSAGetLastError();
                    if (err == WSAETIMEDOUT) continue;
                    break;
                }
                receivedCount_.fetch_add(1);
                rec[2] = static_cast<uint8_t>(rec[2] + 1); // echo tag
                std::lock_guard<std::mutex> lk(mu_);
                if (clientSock_ == cli) (void)SendAll(cli, rec.data(), rec.size());
            }
        }
    }

    SOCKET listenSock_ = INVALID_SOCKET;
    SOCKET clientSock_ = INVALID_SOCKET;
    std::mutex mu_;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<uint32_t> acceptedCount_{0};
    std::atomic<uint32_t> receivedCount_{0};
    std::thread th_;
};

SOCKET ConnectToLoopbackAndAuthorize(ClientBridge& cliBridge) {
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
    dst.sin_port = htons(cliBridge.BoundLoopbackPort());
    if (::connect(s, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst)) != 0) {
        ::closesocket(s);
        return INVALID_SOCKET;
    }
    sockaddr_in local{};
    int len = sizeof(local);
    ::getsockname(s, reinterpret_cast<sockaddr*>(&local), &len);
    cliBridge.RegisterExpectedLocalPeer(ntohs(local.sin_port));
    return s;
}

template <typename Pred>
bool WaitUntil(Pred&& pred, uint32_t maxMs = 4000) {
    const uint64_t end = MonotonicNowMs() + maxMs;
    while (MonotonicNowMs() < end) {
        if (pred()) return true;
        ::Sleep(15);
    }
    return pred();
}

void TestEndToEndReconnectAndReplay() {
    MockNativeServer mockNative;
    CHECK(mockNative.Start());

    std::string err;
    Tls::EphemeralCertParams cp{};
    cp.dnsName = "localhost";
    Tls::CertHandle cert = Tls::CreateEphemeralSelfSigned(cp, &err);
    CHECK(cert.Valid());
    auto der = cert.Der();
    uint8_t pin[32] = {};
    CHECK(Tls::SpkiSha256(der.data(), der.size(), pin));
    auto cred = Tls::ServerCredential::Create(cert, &err);
    CHECK(cred != nullptr);

    ServerBridge srv;
    ServerBridgeConfig scfg{};
    scfg.listenHost = "127.0.0.1";
    scfg.listenPort = 0;
    scfg.nativeBackendPort = mockNative.Port();
    scfg.credential = cred;
    scfg.autoApplyC2SForTest = true;
    scfg.limits.graceMs = 30000;
    CHECK(srv.Start(scfg, {}, &err));

    std::atomic<int> gateBlocks{0};
    std::atomic<int> gateUnblocks{0};
    ClientBridgeCallbacks ccb{};
    ccb.onInputGateChanged = [](bool blocked, void* user) {
        auto* pair = static_cast<std::pair<std::atomic<int>*, std::atomic<int>*>*>(user);
        if (blocked) pair->first->fetch_add(1);
        else pair->second->fetch_add(1);
    };
    auto gatePair = std::make_pair(&gateBlocks, &gateUnblocks);
    ccb.user = &gatePair;

    ClientBridge cli;
    ClientBridgeConfig ccfg{};
    ccfg.tlsHost = "127.0.0.1";
    ccfg.tlsPort = srv.BoundListenPort();
    ccfg.nativeTargetPort = mockNative.Port();
    ccfg.verifyParams.serverName = "localhost";
    ccfg.verifyParams.trustMode = Tls::TrustMode::PinnedSelfSigned;
    std::memcpy(ccfg.verifyParams.pins[0], pin, 32);
    ccfg.verifyParams.pinCount = 1;
    ccfg.autoApplyS2CForTest = true;
    CHECK(cli.Start(ccfg, ccb, &err));

    SOCKET nativeCli = ConnectToLoopbackAndAuthorize(cli);
    CHECK(nativeCli != INVALID_SOCKET);

    // 1. Initial transparent traffic before Arm.
    auto r1 = MakeNativePlainRecord(10, 1, "login-hello");
    CHECK(SendAll(nativeCli, r1.data(), r1.size()));
    std::vector<uint8_t> echo1;
    CHECK(RecvNativeRecord(nativeCli, echo1, 4000));
    CHECK(echo1.size() == r1.size() && echo1[2] == 11 && std::memcmp(echo1.data() + 4, "login-hello", 11) == 0);
    CHECK(mockNative.AcceptedCount() == 1);

    // 2. Arm field recovery.
    cli.RequestArm();
    CHECK(WaitUntil([&]() { return cli.GetStatus().armed; }, 3000));

    // 3. Inject outer TCP drop with 250ms retry hold while server pushes S2C events during Grace!
    cli.InjectOuterDropForTest(250);
    CHECK(WaitUntil([&]() {
        const auto st = cli.GetStatus();
        return st.inputBlocked && (st.uiState == ClientUiState::Lost || st.uiState == ClientUiState::Retrying);
    }, 2000));
    CHECK(gateBlocks.load() >= 1);

    // Push 3 S2C events on the RETAINED native socket while outer link is down!
    auto ev1 = MakeNativePlainRecord(40, 1, "during-grace-1");
    auto ev2 = MakeNativePlainRecord(40, 2, "during-grace-2");
    auto ev3 = MakeNativePlainRecord(40, 3, "during-grace-3");
    CHECK(mockNative.PushServerEvent(ev1));
    CHECK(mockNative.PushServerEvent(ev2));
    CHECK(mockNative.PushServerEvent(ev3));

    // Wait for automatic TLS resume -> replay -> Applied -> Ready -> Open -> Commit!
    CHECK(WaitUntil([&]() {
        const auto st = cli.GetStatus();
        return st.uiState == ClientUiState::Active && !st.inputBlocked && st.epoch >= 2;
    }, 6000));
    CHECK(gateUnblocks.load() >= 1);
    // Native server MUST STILL HAVE ONLY 1 ACCEPTED SOCKET (inner socket retained!).
    CHECK(mockNative.AcceptedCount() == 1);

    // Verify all 3 S2C records pushed during Grace arrived intact and in exact order!
    std::vector<uint8_t> got1, got2, got3;
    CHECK(RecvNativeRecord(nativeCli, got1, 3000) && got1 == ev1);
    CHECK(RecvNativeRecord(nativeCli, got2, 3000) && got2 == ev2);
    CHECK(RecvNativeRecord(nativeCli, got3, 3000) && got3 == ev3);

    // 4. Send post-Commit gameplay record and verify exact echo (no duplicate or corruption).
    auto r2 = MakeNativePlainRecord(20, 7, "post-commit-move");
    CHECK(SendAll(nativeCli, r2.data(), r2.size()));
    std::vector<uint8_t> echo2;
    CHECK(RecvNativeRecord(nativeCli, echo2, 3000));
    CHECK(echo2.size() == r2.size() && echo2[2] == 21);

    // 5. Second consecutive outer drop (new independent episode after CommitObserved).
    cli.InjectOuterDropForTest(150);
    CHECK(WaitUntil([&]() { return cli.GetStatus().inputBlocked; }, 2000));
    auto ev4 = MakeNativePlainRecord(40, 4, "second-flap-event");
    CHECK(mockNative.PushServerEvent(ev4));
    CHECK(WaitUntil([&]() {
        const auto st = cli.GetStatus();
        return st.uiState == ClientUiState::Active && !st.inputBlocked && st.epoch >= 3;
    }, 6000));
    std::vector<uint8_t> got4;
    CHECK(RecvNativeRecord(nativeCli, got4, 3000) && got4 == ev4);
    CHECK(mockNative.AcceptedCount() == 1);

    ::closesocket(nativeCli);
    cli.Stop();
    srv.Stop();
    mockNative.Stop();
    std::printf("[BridgeTests] TestEndToEndReconnectAndReplay done\n");
}

void TestWrongPinFailsClosed() {
    MockNativeServer mockNative;
    CHECK(mockNative.Start());

    std::string err;
    Tls::CertHandle cert = Tls::CreateEphemeralSelfSigned({"localhost", -3600, 3600, Tls::EphemeralKeyType::EcdsaP256}, &err);
    CHECK(cert.Valid());
    auto cred = Tls::ServerCredential::Create(cert, &err);
    CHECK(cred != nullptr);

    ServerBridge srv;
    ServerBridgeConfig scfg{};
    scfg.listenHost = "127.0.0.1";
    scfg.listenPort = 0;
    scfg.nativeBackendPort = mockNative.Port();
    scfg.credential = cred;
    scfg.autoApplyC2SForTest = true;
    CHECK(srv.Start(scfg, {}, &err));

    ClientBridge cli;
    ClientBridgeConfig ccfg{};
    ccfg.tlsHost = "127.0.0.1";
    ccfg.tlsPort = srv.BoundListenPort();
    ccfg.nativeTargetPort = mockNative.Port();
    ccfg.verifyParams.serverName = "localhost";
    ccfg.verifyParams.trustMode = Tls::TrustMode::PinnedSelfSigned;
    std::memset(ccfg.verifyParams.pins[0], 0x5A, 32); // WRONG pin!
    ccfg.verifyParams.pinCount = 1;
    CHECK(cli.Start(ccfg, {}, &err));

    SOCKET nativeCli = ConnectToLoopbackAndAuthorize(cli);
    CHECK(nativeCli != INVALID_SOCKET);
    auto r1 = MakeNativePlainRecord(1, 1, "secret-login-must-not-leak");
    (void)SendAll(nativeCli, r1.data(), r1.size());

    // Client bridge MUST fail closed with TLSFailure and NEVER forward login bytes to mockNative!
    CHECK(WaitUntil([&]() {
        const auto st = cli.GetStatus();
        return st.terminalReason == Proto::CloseReason::TLSFailure &&
               st.uiState == ClientUiState::Rejected;
    }, 4000));
    CHECK(mockNative.AcceptedCount() == 0);
    CHECK(mockNative.ReceivedCount() == 0);

    ::closesocket(nativeCli);
    cli.Stop();
    srv.Stop();
    mockNative.Stop();
    std::printf("[BridgeTests] TestWrongPinFailsClosed done\n");
}

void TestUnauthorizedLocalPeerRejected() {
    MockNativeServer mockNative;
    CHECK(mockNative.Start());

    std::string err;
    Tls::CertHandle cert = Tls::CreateEphemeralSelfSigned({"localhost", -3600, 3600, Tls::EphemeralKeyType::EcdsaP256}, &err);
    auto der = cert.Der();
    uint8_t pin[32] = {};
    CHECK(Tls::SpkiSha256(der.data(), der.size(), pin));
    auto cred = Tls::ServerCredential::Create(cert, &err);

    ServerBridge srv;
    ServerBridgeConfig scfg{};
    scfg.listenHost = "127.0.0.1";
    scfg.listenPort = 0;
    scfg.nativeBackendPort = mockNative.Port();
    scfg.credential = cred;
    CHECK(srv.Start(scfg, {}, &err));

    ClientBridge cli;
    ClientBridgeConfig ccfg{};
    ccfg.tlsHost = "127.0.0.1";
    ccfg.tlsPort = srv.BoundListenPort();
    ccfg.nativeTargetPort = mockNative.Port();
    ccfg.verifyParams.serverName = "localhost";
    ccfg.verifyParams.trustMode = Tls::TrustMode::PinnedSelfSigned;
    std::memcpy(ccfg.verifyParams.pins[0], pin, 32);
    ccfg.verifyParams.pinCount = 1;
    ccfg.provisionalAcceptTimeoutMs = 100;
    CHECK(cli.Start(ccfg, {}, &err));

    // Connect a rogue local socket WITHOUT calling RegisterExpectedLocalPeer!
    SOCKET rogue = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHECK(rogue != INVALID_SOCKET);
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
    dst.sin_port = htons(cli.BoundLoopbackPort());
    CHECK(::connect(rogue, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst)) == 0);

    // Bridge must close the rogue socket after ~100ms without forwarding anything to server.
    DWORD tv = 1500;
    ::setsockopt(rogue, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    char b = 0;
    const int r = ::recv(rogue, &b, 1, 0);
    CHECK(r <= 0); // closed by bridge
    CHECK(mockNative.AcceptedCount() == 0);

    ::closesocket(rogue);
    cli.Stop();
    srv.Stop();
    mockNative.Stop();
    std::printf("[BridgeTests] TestUnauthorizedLocalPeerRejected done\n");
}

void TestGraceExpiryTerminatesCleanly() {
    MockNativeServer mockNative;
    CHECK(mockNative.Start());

    std::string err;
    Tls::CertHandle cert = Tls::CreateEphemeralSelfSigned({"localhost", -3600, 3600, Tls::EphemeralKeyType::EcdsaP256}, &err);
    auto der = cert.Der();
    uint8_t pin[32] = {};
    CHECK(Tls::SpkiSha256(der.data(), der.size(), pin));
    auto cred = Tls::ServerCredential::Create(cert, &err);

    ServerBridge srv;
    ServerBridgeConfig scfg{};
    scfg.listenHost = "127.0.0.1";
    scfg.listenPort = 0;
    scfg.nativeBackendPort = mockNative.Port();
    scfg.credential = cred;
    scfg.autoApplyC2SForTest = true;
    scfg.limits.graceMinMs = 400; // tight test grace window
    scfg.limits.graceMs = 400;
    CHECK(srv.Start(scfg, {}, &err));

    std::atomic<bool> termCalled{false};
    ClientBridgeCallbacks ccb{};
    ccb.onTerminalExit = [](Proto::CloseReason reason, void* user) {
        if (reason == Proto::CloseReason::Expired) {
            static_cast<std::atomic<bool>*>(user)->store(true);
        }
    };
    ccb.user = &termCalled;

    ClientBridge cli;
    ClientBridgeConfig ccfg{};
    ccfg.tlsHost = "127.0.0.1";
    ccfg.tlsPort = srv.BoundListenPort();
    ccfg.nativeTargetPort = mockNative.Port();
    ccfg.verifyParams.serverName = "localhost";
    ccfg.verifyParams.trustMode = Tls::TrustMode::PinnedSelfSigned;
    std::memcpy(ccfg.verifyParams.pins[0], pin, 32);
    ccfg.verifyParams.pinCount = 1;
    ccfg.limits.graceMinMs = 400;
    ccfg.limits.graceMs = 400;
    ccfg.autoApplyS2CForTest = true;
    CHECK(cli.Start(ccfg, ccb, &err));

    SOCKET nativeCli = ConnectToLoopbackAndAuthorize(cli);
    CHECK(nativeCli != INVALID_SOCKET);
    auto r1 = MakeNativePlainRecord(10, 1, "arm-test");
    CHECK(SendAll(nativeCli, r1.data(), r1.size()));
    std::vector<uint8_t> echo1;
    CHECK(RecvNativeRecord(nativeCli, echo1, 3000));

    cli.RequestArm();
    CHECK(WaitUntil([&]() { return cli.GetStatus().armed; }, 3000));

    // Hold retries longer than grace (grace=400ms, hold=2000ms) -> must expire cleanly!
    cli.InjectOuterDropForTest(2000);
    CHECK(WaitUntil([&]() {
        return termCalled.load() && cli.GetStatus().uiState == ClientUiState::Expired;
    }, 3000));
    cli.FinishTerminalClose();
    CHECK(WaitUntil([&]() { return srv.ActiveSessionCount() == 0; }, 2000));

    ::closesocket(nativeCli);
    cli.Stop();
    srv.Stop();
    mockNative.Stop();
    std::printf("[BridgeTests] TestGraceExpiryTerminatesCleanly done\n");
}

} // namespace

int RunBridgeTests() {
    g_fail = 0;
    WSADATA wd{};
    if (::WSAStartup(MAKEWORD(2, 2), &wd) != 0) {
        std::printf("WSAStartup failed\n");
        return 1;
    }
    TestEndToEndReconnectAndReplay();
    TestWrongPinFailsClosed();
    TestUnauthorizedLocalPeerRejected();
    TestGraceExpiryTerminatesCleanly();
    ::WSACleanup();
    return g_fail;
}
