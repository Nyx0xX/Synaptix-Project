#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WINSOCK_DEPRECATED_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#endif
#ifdef _WINSOCKAPI_
#undef _WINSOCKAPI_
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "net/AutoReconnectBridge.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

namespace AutoReconnect {
namespace Bridge {

namespace {

constexpr int kPollTimeoutMs = 10;
constexpr size_t kMaxPendingOuterCipher = 2u << 20; // 2 MiB outer write cap per socket
constexpr size_t kIoChunkSize = 16384;

struct BypassGuard {
    const SocketOps& ops;
    explicit BypassGuard(const SocketOps& o) : ops(o) {
        if (ops.beginBypass) ops.beginBypass();
    }
    ~BypassGuard() {
        if (ops.endBypass) ops.endBypass();
    }
};

void CloseRaw(const SocketOps& ops, SOCKET& s) {
    if (s == INVALID_SOCKET) return;
    SOCKET toClose = s;
    s = INVALID_SOCKET;
    if (ops.rawCloseSocket) {
        ops.rawCloseSocket(static_cast<uintptr_t>(toClose));
    } else {
        BypassGuard g(ops);
        ::closesocket(toClose);
    }
}

int ConnectRaw(const SocketOps& ops, SOCKET s, const struct sockaddr* addr, int addrlen) {
    if (ops.rawConnect) {
        return ops.rawConnect(static_cast<uintptr_t>(s), addr, addrlen);
    }
    BypassGuard g(ops);
    return ::connect(s, addr, addrlen);
}

bool SetNonBlockingAndNoDelay(SOCKET s) {
    u_long nb = 1;
    if (::ioctlsocket(s, FIONBIO, &nb) != 0) return false;
    BOOL nd = TRUE;
    ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nd), sizeof(nd));
    return true;
}

bool SetExclusiveAddrUse(SOCKET s) {
    BOOL ex = TRUE;
    return ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                        reinterpret_cast<const char*>(&ex), sizeof(ex)) == 0;
}

struct WsaInitGuard {
    bool ok = false;
    WsaInitGuard() {
        WSADATA wd{};
        ok = (::WSAStartup(MAKEWORD(2, 2), &wd) == 0);
    }
    ~WsaInitGuard() {
        if (ok) ::WSACleanup();
    }
};

bool EnsureWsaStarted() {
    static WsaInitGuard g_wsa;
    return g_wsa.ok;
}

bool ParseIpv4(const std::string& host, uint32_t& outNetOrder) {
    IN_ADDR addr{};
    if (::InetPtonA(AF_INET, host.c_str(), &addr) == 1) {
        outNetOrder = addr.S_un.S_addr;
        return true;
    }
    if (host == "localhost") {
        outNetOrder = htonl(INADDR_LOOPBACK);
        return true;
    }
    return false;
}

struct Array16Hash {
    size_t operator()(const std::array<uint8_t, Proto::SessionIdSize>& a) const noexcept {
        uint64_t h1 = 0, h2 = 0;
        std::memcpy(&h1, a.data(), 8);
        std::memcpy(&h2, a.data() + 8, 8);
        return static_cast<size_t>(h1 ^ (h2 * 0x9E3779B97F4A7C15ull));
    }
};

struct OuterChannel {
    SOCKET sock = INVALID_SOCKET;
    bool connecting = false;
    uint32_t peerIpv4 = 0;
    uint64_t createdMs = 0;
    uint64_t connectDeadlineMs = 0;
    std::unique_ptr<Tls::TlsEngine> tls;
    EnvelopeParser parser;
    std::vector<uint8_t> outCipher;
    size_t outOff = 0;
    bool closed = false;

    void Reset(const SocketOps& ops) {
        CloseRaw(ops, sock);
        connecting = false;
        tls.reset();
        parser.Reset();
        outCipher.clear();
        outOff = 0;
        closed = true;
    }

    bool HasPendingCipher() const { return outOff < outCipher.size(); }

    bool QueuePlain(const uint8_t* data, size_t n) {
        if (!tls || tls->State() != Tls::EngineState::Established) return false;
        if (outCipher.size() - outOff + n > kMaxPendingOuterCipher) return false;
        return tls->Encrypt(data, n, outCipher);
    }

    void DrainTlsOutgoing() {
        if (!tls) return;
        tls->TakeOutgoing(outCipher);
    }

    // Returns false on fatal socket error / EOF.
    bool FlushCipher() {
        if (sock == INVALID_SOCKET || connecting) return true;
        DrainTlsOutgoing();
        while (outOff < outCipher.size()) {
            const int chunk = static_cast<int>((std::min)(outCipher.size() - outOff, kIoChunkSize));
            const int sent = ::send(sock, reinterpret_cast<const char*>(outCipher.data() + outOff), chunk, 0);
            if (sent > 0) {
                outOff += static_cast<size_t>(sent);
            } else if (sent == SOCKET_ERROR) {
                const int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                return false;
            } else {
                return false;
            }
        }
        if (outOff == outCipher.size()) {
            outCipher.clear();
            outOff = 0;
        } else if (outOff > 65536 && outOff * 2 >= outCipher.size()) {
            outCipher.erase(outCipher.begin(), outCipher.begin() + static_cast<ptrdiff_t>(outOff));
            outOff = 0;
        }
        return true;
    }

    // Returns false on fatal socket/TLS/parser error or EOF.
    bool ReadAndDecrypt() {
        if (sock == INVALID_SOCKET || connecting || !tls) return true;
        uint8_t buf[kIoChunkSize];
        for (int iter = 0; iter < 8; ++iter) {
            const int r = ::recv(sock, reinterpret_cast<char*>(buf), sizeof(buf), 0);
            if (r > 0) {
                if (!tls->Feed(buf, static_cast<size_t>(r))) {
                    DrainTlsOutgoing();
                    return false;
                }
                DrainTlsOutgoing();
                if (tls->State() == Tls::EngineState::Established ||
                    tls->State() == Tls::EngineState::Closed) {
                    std::vector<uint8_t> plain;
                    if (tls->TakePlain(plain) > 0) {
                        if (Failed(parser.Feed(plain.data(), plain.size()))) return false;
                    }
                }
                if (tls->State() == Tls::EngineState::Failed) return false;
                if (tls->State() == Tls::EngineState::Closed) return false;
            } else if (r == 0) {
                return false; // EOF
            } else {
                const int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                return false;
            }
        }
        return true;
    }
};

bool QueueEnvelope(OuterChannel& ch, Proto::Kind kind, uint32_t epoch, uint64_t seq, uint64_t ack,
                   const uint8_t* body, size_t bodyLen) {
    uint8_t stackBuf[160];
    std::vector<uint8_t> heapBuf;
    uint8_t* dst = stackBuf;
    const size_t total = Proto::HeaderSize + bodyLen;
    if (total > sizeof(stackBuf)) {
        heapBuf.resize(total);
        dst = heapBuf.data();
    }
    const size_t encoded = Proto::EncodeEnvelope(kind, epoch, seq, ack, body, bodyLen, dst, total);
    if (encoded == 0) return false;
    return ch.QueuePlain(dst, encoded);
}

template <typename Body>
bool QueueTyped(OuterChannel& ch, Proto::Kind kind, uint32_t epoch, uint64_t ack, const Body& b) {
    uint8_t bodyBuf[128];
    const size_t n = Proto::Encode(b, bodyBuf, sizeof(bodyBuf));
    if (n == 0) return false;
    return QueueEnvelope(ch, kind, epoch, 0, ack, bodyBuf, n);
}

void QueueCloseBestEffort(OuterChannel& ch, uint32_t epoch, uint64_t ack, Proto::CloseReason reason) {
    Proto::CloseBody cb;
    cb.reason = static_cast<uint16_t>(reason);
    (void)QueueTyped(ch, Proto::Kind::Close, epoch, ack, cb);
    (void)ch.FlushCipher();
}

} // namespace

uint64_t MonotonicNowMs() {
    return static_cast<uint64_t>(::GetTickCount64());
}

void DefaultBuildDigest(uint8_t out[Proto::BuildDigestSize]) {
    static const char kProfile[] = "SynaptixAutoReconnect-v1-415";
    (void)Sha256(reinterpret_cast<const uint8_t*>(kProfile), sizeof(kProfile) - 1, out);
}

// =================================================================================================
// ServerBridge::Impl
// =================================================================================================
struct ServerBridge::Impl {
    ServerBridgeConfig cfg;
    ServerBridgeCallbacks cb;
    std::unique_ptr<AggregateBudget> aggBudget;
    SOCKET listenSock = INVALID_SOCKET;
    std::atomic<uint16_t> boundPort{0};
    std::atomic<bool> running{false};
    std::atomic<bool> stopRequested{false};
    std::thread worker;

    struct Command {
        enum class Type : uint8_t {
            AppliedC2S,
            OutputFence,
            OpenApproved,
            Disarm,
            Revoke,
            ForceDropOuter,
        } type = Type::Revoke;
        uint64_t bridgeId = 0;
        uint32_t epoch = 0;
        uint64_t recoveryId = 0;
        uint64_t deltaBytes = 0;
        Fence fence{};
        Proto::CloseReason reason = Proto::CloseReason::NativeClosed;
    };
    std::mutex cmdMu;
    std::deque<Command> cmds;

    struct Provisional {
        uint64_t id = 0;
        OuterChannel outer;
        bool challengeIssued = false;
        std::array<uint8_t, Proto::SessionIdSize> targetSessionId{};
        std::array<uint8_t, Proto::AttemptIdSize> attemptId{};
        uint32_t expectedEpoch = 0;
        Challenge challenge;
        uint64_t challengeDeadlineMs = 0;
    };

    struct Session {
        uint64_t bridgeId = 0;
        std::array<uint8_t, Proto::SessionIdSize> sessionId{};
        uint8_t provisionalSecret[Proto::SecretSize] = {};
        bool armed = false;
        uint32_t currentEpoch = 1;
        uint64_t nativeIdentity = 0;
        uint16_t localBackendPort = 0;
        SOCKET innerSock = INVALID_SOCKET;
        bool innerConnecting = false;
        bool hasOuter = false;
        OuterChannel outer;

        RecordAssembler innerAssembler;
        Journal s2cJournal;
        InboundPipe c2sPipe;
        HeartbeatMonitor hb;
        std::unique_ptr<Episode> episode;
        uint64_t ackSentToClient = 0;
        uint64_t lastPingNonce = 0;
        bool waitingInputFenceDrain = false;
        bool outputFenceRequested = false;
        bool outputFenceSent = false;
        bool readySent = false;
        bool openRequested = false;
        bool openSent = false;
        bool commitSent = false;
        uint64_t candidateAttachMs = 0;
        bool candidateConfirmed = true;
        uint64_t createdMs = 0;
        bool closing = false;
        Proto::CloseReason closeReason = Proto::CloseReason::NativeClosed;

        Session(FrameMode mode, const Limits& lim, AggregateBudget* agg)
            : innerAssembler(mode, lim.maxRecord),
              s2cJournal(mode, lim.s2cJournalBytes, lim.maxRecord, agg, lim.sessionHardBytes),
              c2sPipe(mode, lim.c2sJournalBytes, lim.maxRecord, lim.digestWindow),
              hb(lim.heartbeatMs, lim.heartbeatMisses) {}
        ~Session() { SecureZero(provisionalSecret, sizeof(provisionalSecret)); }
    };

    uint64_t nextBridgeId = 1;
    uint64_t nextProvId = 1;
    std::vector<std::unique_ptr<Provisional>> provisionals;
    std::unordered_map<uint64_t, std::unique_ptr<Session>> sessions;
    std::unordered_map<std::array<uint8_t, Proto::SessionIdSize>, uint64_t, Array16Hash> bySessionId;
    std::atomic<size_t> activeSessionCount{0};
    std::atomic<size_t> provisionalCount{0};

    void Log(const char* msg) {
        if (cb.onLog && msg) cb.onLog(msg, cb.user);
    }

    void PushCommand(const Command& c) {
        std::lock_guard<std::mutex> lk(cmdMu);
        cmds.push_back(c);
    }

    size_t CountProvisionalsForIp(uint32_t ip) const {
        size_t n = 0;
        for (const auto& p : provisionals) {
            if (p && p->outer.peerIpv4 == ip) ++n;
        }
        return n;
    }

    void CloseSession(Session& s, Proto::CloseReason reason, bool notifyClient) {
        if (s.closing) return;
        s.closing = true;
        s.closeReason = reason;
        if (notifyClient && s.hasOuter && s.outer.tls &&
            s.outer.tls->State() == Tls::EngineState::Established) {
            QueueCloseBestEffort(s.outer, s.currentEpoch, s.c2sPipe.AckValue(), reason);
        }
        if (s.episode) (void)s.episode->Terminate();
        SecureZero(s.provisionalSecret, sizeof(s.provisionalSecret));
        bySessionId.erase(s.sessionId);
        s.outer.Reset(cfg.socketOps);
        s.hasOuter = false;
        CloseRaw(cfg.socketOps, s.innerSock);
        if (s.localBackendPort != 0 && cb.onReleaseBackendTuple) {
            cb.onReleaseBackendTuple(s.bridgeId, s.localBackendPort, cb.user);
            s.localBackendPort = 0;
        }
        if (cb.onSessionClosed) cb.onSessionClosed(s.bridgeId, reason, cb.user);
    }

    void EnterGrace(Session& s, uint64_t nowMs) {
        s.outer.Reset(cfg.socketOps);
        s.hasOuter = false;
        if (!s.armed || !s.episode) {
            CloseSession(s, Proto::CloseReason::NativeClosed, false);
            return;
        }
        const bool newEp = s.episode->Lose(nowMs);
        s.outputFenceRequested = false;
        s.outputFenceSent = false;
        s.readySent = false;
        s.openRequested = false;
        s.openSent = false;
        s.commitSent = false;
        s.waitingInputFenceDrain = false;
        if (newEp && cb.onOuterLost) {
            cb.onOuterLost(s.bridgeId, s.episode->CurrentEpoch(), s.episode->RecoveryId(), cb.user);
        }
    }

    bool ConnectNativeBackend(Session& s, uint32_t outerIpv4) {
        SOCKET sock = INVALID_SOCKET;
        {
            BypassGuard g(cfg.socketOps);
            sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        }
        if (sock == INVALID_SOCKET) return false;
        if (!SetExclusiveAddrUse(sock) || !SetNonBlockingAndNoDelay(sock)) {
            CloseRaw(cfg.socketOps, sock);
            return false;
        }
        sockaddr_in bindAddr{};
        bindAddr.sin_family = AF_INET;
        bindAddr.sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
        bindAddr.sin_port = 0;
        if (::bind(sock, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) != 0) {
            CloseRaw(cfg.socketOps, sock);
            return false;
        }
        int len = sizeof(bindAddr);
        if (::getsockname(sock, reinterpret_cast<sockaddr*>(&bindAddr), &len) != 0) {
            CloseRaw(cfg.socketOps, sock);
            return false;
        }
        const uint16_t localPort = ntohs(bindAddr.sin_port);
        s.localBackendPort = localPort;
        if (cb.onReserveBackendTuple) {
            cb.onReserveBackendTuple(s.bridgeId, localPort, cfg.nativeBackendPort, outerIpv4, cb.user);
        }

        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
        dst.sin_port = htons(cfg.nativeBackendPort);
        const int rc = ConnectRaw(cfg.socketOps, sock, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
        if (rc != 0) {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
                CloseRaw(cfg.socketOps, sock);
                if (cb.onReleaseBackendTuple) {
                    cb.onReleaseBackendTuple(s.bridgeId, localPort, cb.user);
                    s.localBackendPort = 0;
                }
                return false;
            }
            s.innerConnecting = true;
        } else {
            s.innerConnecting = false;
        }
        s.innerSock = sock;
        return true;
    }

    void HandleProvisionalCreate(Provisional& p, const Proto::Header& h, ByteView body, uint64_t nowMs) {
        Proto::CreateBody req{};
        if (h.connectionEpoch != 0 || !Proto::Decode(body.data, body.size, req)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::ProtocolError);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        if (req.capabilities != Proto::CapabilitiesV1 || req.nativePort != cfg.nativeBackendPort) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::Incompatible);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        if (cfg.enforceBuildDigest &&
            !ConstantTimeEqual(req.buildDigest, cfg.expectedBuildDigest, Proto::BuildDigestSize)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::Incompatible);
            p.outer.Reset(cfg.socketOps);
            return;
        }

        auto s = std::make_unique<Session>(cfg.frameMode, cfg.limits, aggBudget.get());
        s->bridgeId = nextBridgeId++;
        s->createdMs = nowMs;
        if (!RandomBytes(s->sessionId.data(), s->sessionId.size()) ||
            !RandomBytes(s->provisionalSecret, sizeof(s->provisionalSecret))) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::TLSFailure);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        if (!ConnectNativeBackend(*s, p.outer.peerIpv4)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::NativeClosed);
            p.outer.Reset(cfg.socketOps);
            return;
        }

        // Adopt outer channel into session at epoch 1.
        s->outer = std::move(p.outer);
        p.outer.sock = INVALID_SOCKET;
        p.outer.closed = true;
        s->hasOuter = true;
        s->currentEpoch = 1;
        s->hb.Start(nowMs);

        Proto::CreatedBody resp{};
        std::memcpy(resp.sessionId, s->sessionId.data(), Proto::SessionIdSize);
        std::memcpy(resp.secret, s->provisionalSecret, Proto::SecretSize);
        resp.graceMs = cfg.limits.ClampGrace(cfg.limits.graceMs);
        resp.maxRecord = static_cast<uint32_t>(cfg.limits.maxRecord);
        resp.journalBudget = static_cast<uint32_t>(cfg.limits.s2cJournalBytes);
        if (!QueueTyped(s->outer, Proto::Kind::Created, s->currentEpoch, 0, resp)) {
            CloseSession(*s, Proto::CloseReason::BufferLimit, false);
            return;
        }
        (void)s->outer.FlushCipher();

        const uint64_t id = s->bridgeId;
        bySessionId[s->sessionId] = id;
        sessions[id] = std::move(s);
    }

    void HandleProvisionalResumeHello(Provisional& p, const Proto::Header& h, ByteView body, uint64_t nowMs) {
        Proto::ResumeHelloBody req{};
        if (h.connectionEpoch != 0 || p.challengeIssued || !Proto::Decode(body.data, body.size, req)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::ProtocolError);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        std::array<uint8_t, Proto::SessionIdSize> sid{};
        std::memcpy(sid.data(), req.sessionId, sid.size());
        auto it = bySessionId.find(sid);
        if (it == bySessionId.end()) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::InvalidProof);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        auto sit = sessions.find(it->second);
        if (sit == sessions.end() || !sit->second || sit->second->closing || !sit->second->armed ||
            !sit->second->episode) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::InvalidProof);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        Session& s = *sit->second;
        if (s.episode->Expired(nowMs)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::Expired);
            p.outer.Reset(cfg.socketOps);
            CloseSession(s, Proto::CloseReason::Expired, false);
            return;
        }
        if (s.hasOuter && s.episode->OwnerAttached()) {
            // Do not displace a healthy active channel merely by presenting ResumeHello.
            QueueCloseBestEffort(p.outer, s.episode->CurrentEpoch(), 0, Proto::CloseReason::Busy);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        if (!s.episode->HasEpisode()) {
            QueueCloseBestEffort(p.outer, s.episode->CurrentEpoch(), 0, Proto::CloseReason::Busy);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        if (cb.onResumeValidateIdentity &&
            !cb.onResumeValidateIdentity(s.bridgeId, s.nativeIdentity, cb.user)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::NativeClosed);
            p.outer.Reset(cfg.socketOps);
            CloseSession(s, Proto::CloseReason::NativeClosed, false);
            return;
        }

        const uint32_t rem = s.episode->RemainingMs(nowMs);
        if (rem == 0 || !p.challenge.Issue(nowMs, rem, cfg.limits.challengeTtlMs)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::Expired);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        p.challengeIssued = true;
        p.targetSessionId = sid;
        std::memcpy(p.attemptId.data(), req.attemptId, p.attemptId.size());
        p.expectedEpoch = req.expectedEpoch;
        p.challengeDeadlineMs = nowMs + (std::min)(static_cast<uint64_t>(cfg.limits.challengeTtlMs),
                                                   static_cast<uint64_t>(rem));

        Proto::ChallengeBody ch{};
        std::memcpy(ch.nonce, p.challenge.Nonce(), Proto::NonceSize);
        ch.remainingMs = rem;
        if (!QueueTyped(p.outer, Proto::Kind::Challenge, 0, 0, ch)) {
            p.outer.Reset(cfg.socketOps);
            return;
        }
        (void)p.outer.FlushCipher();
    }

    void HandleProvisionalResumeProof(Provisional& p, const Proto::Header& h, ByteView body, uint64_t nowMs) {
        Proto::ResumeProofBody req{};
        if (h.connectionEpoch != 0 || !p.challengeIssued || !Proto::Decode(body.data, body.size, req)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::ProtocolError);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        if (!ConstantTimeEqual(req.attemptId, p.attemptId.data(), Proto::AttemptIdSize)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::InvalidProof);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        auto it = bySessionId.find(p.targetSessionId);
        if (it == bySessionId.end()) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::InvalidProof);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        auto sit = sessions.find(it->second);
        if (sit == sessions.end() || !sit->second || sit->second->closing || !sit->second->episode) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::InvalidProof);
            p.outer.Reset(cfg.socketOps);
            return;
        }
        Session& s = *sit->second;
        if (cb.onResumeValidateIdentity &&
            !cb.onResumeValidateIdentity(s.bridgeId, s.nativeIdentity, cb.user)) {
            QueueCloseBestEffort(p.outer, 0, 0, Proto::CloseReason::NativeClosed);
            p.outer.Reset(cfg.socketOps);
            CloseSession(s, Proto::CloseReason::NativeClosed, false);
            return;
        }

        ResumeRequest rreq{};
        rreq.secret = req.secret;
        rreq.attemptId = req.attemptId;
        rreq.expectedEpoch = p.expectedEpoch;
        rreq.nonce = req.nonce;
        ResumeOutcome outcome{};
        const Err e = s.episode->Resume(nowMs, p.challenge, rreq, outcome);
        if (Failed(e)) {
            const uint32_t closeEpoch =
                (e == Err::Busy || e == Err::StaleEpoch) ? outcome.epoch : 0u;
            QueueCloseBestEffort(p.outer, closeEpoch, 0, ToCloseReason(e));
            p.outer.Reset(cfg.socketOps);
            if (e == Err::Expired) CloseSession(s, Proto::CloseReason::Expired, false);
            return;
        }

        // Adopt new outer channel cleanly; cancel any previous outer channel.
        if (s.hasOuter) s.outer.Reset(cfg.socketOps);
        s.outer = std::move(p.outer);
        p.outer.sock = INVALID_SOCKET;
        p.outer.closed = true;
        s.hasOuter = true;
        s.currentEpoch = outcome.epoch;
        s.hb.Start(nowMs);
        s.candidateAttachMs = nowMs;
        s.candidateConfirmed = false;

        // Rewind S2C journal replay to client's last delivered sequence from header.acknowledge.
        const Err re = s.s2cJournal.Resume(h.acknowledge);
        if (Failed(re)) {
            CloseSession(s, ToCloseReason(re), true);
            return;
        }

        Proto::ResumedBody resp{};
        resp.recoveryId = outcome.recoveryId;
        resp.remainingMs = outcome.remainingMs;
        resp.serverDeliveredC2S = s.c2sPipe.AckValue();
        resp.serverNextS2C = s.s2cJournal.AckedSeq() + 1;
        if (!QueueTyped(s.outer, Proto::Kind::Resumed, s.currentEpoch, s.c2sPipe.AckValue(), resp)) {
            CloseSession(s, Proto::CloseReason::BufferLimit, false);
            return;
        }
        if (outcome.committedEpisode) {
            Proto::RecoveryIdBody cbdy{outcome.recoveryId};
            (void)QueueTyped(s.outer, Proto::Kind::Commit, s.currentEpoch, s.c2sPipe.AckValue(), cbdy);
            s.commitSent = true;
        }
        (void)s.outer.FlushCipher();
    }

    void TryAdvanceOutputFence(Session& s) {
        if (!s.armed || !s.episode || s.closing || !s.hasOuter) return;
        if (!s.waitingInputFenceDrain || s.outputFenceRequested || s.outputFenceSent) return;
        const Fence c2sApplied = s.c2sPipe.rx.AppliedFence();
        const Fence target = s.episode->InputFenceValue();
        if (!FenceCovered(c2sApplied, target)) return;

        s.waitingInputFenceDrain = false;
        s.outputFenceRequested = true;
        if (cb.onInputFenceReached) {
            cb.onInputFenceReached(s.bridgeId, s.episode->CurrentEpoch(), s.episode->RecoveryId(),
                                   target, cb.user);
        } else {
            // Test mode without native ZoneServer: capture S2C producer fence immediately.
            ApplyOutputFence(s, s.episode->CurrentEpoch(), s.episode->RecoveryId(),
                             s.s2cJournal.ProducedFence());
        }
    }

    void ApplyOutputFence(Session& s, uint32_t epoch, uint64_t recoveryId, Fence s2cFence) {
        if (!s.episode || s.closing) return;
        if (!s.episode->AcceptWorkerCompletion(epoch, recoveryId)) return;
        const Err e = s.episode->SetOutputFence(recoveryId, s2cFence);
        if (Failed(e)) {
            CloseSession(s, ToCloseReason(e), true);
            return;
        }
        if (!s.hasOuter) return;
        Proto::OutputFenceBody of{};
        of.recoveryId = recoveryId;
        of.s2cLastRecord = s2cFence.records;
        of.s2cLastByte = s2cFence.bytes;
        of.c2sAppliedRecord = s.c2sPipe.rx.AppliedFence().records;
        if (!QueueTyped(s.outer, Proto::Kind::OutputFence, s.currentEpoch, s.c2sPipe.AckValue(), of)) {
            CloseSession(s, Proto::CloseReason::BufferLimit, false);
            return;
        }
        s.outputFenceSent = true;
        (void)s.outer.FlushCipher();
    }

    void HandleSessionMessage(Session& s, const Proto::Header& h, ByteView body, uint64_t nowMs) {
        s.hb.OnReceive(nowMs);
        s.candidateConfirmed = true;
        if (h.connectionEpoch != s.currentEpoch) {
            CloseSession(s, Proto::CloseReason::ProtocolError, true);
            return;
        }
        // Validate cumulative S2C ACK carried in header (except on non-data initial 0).
        if (h.acknowledge > 0) {
            const Err ae = s.s2cJournal.Ack(h.acknowledge);
            if (Failed(ae)) {
                CloseSession(s, ToCloseReason(ae), true);
                return;
            }
        }

        const auto kind = static_cast<Proto::Kind>(h.kind);
        switch (kind) {
        case Proto::Kind::Data: {
            if (s.episode && s.episode->Committed() && !s.episode->Observed()) {
                s.episode->OnPostCommitData();
            }
            const Err e = s.c2sPipe.OnData(h.sequence, body.data, body.size);
            if (Failed(e)) {
                CloseSession(s, ToCloseReason(e), true);
                return;
            }
            break;
        }
        case Proto::Kind::Ack:
            break;
        case Proto::Kind::Ping: {
            Proto::RecoveryIdBody ping{};
            if (!Proto::Decode(body.data, body.size, ping)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            (void)QueueTyped(s.outer, Proto::Kind::Pong, s.currentEpoch, s.c2sPipe.AckValue(), ping);
            break;
        }
        case Proto::Kind::Pong:
            break;
        case Proto::Kind::Arm: {
            Proto::ArmBody ab{};
            if (!Proto::Decode(body.data, body.size, ab)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            uint64_t nativeId = s.bridgeId;
            if (cb.onArmQuery && !cb.onArmQuery(s.bridgeId, nativeId, cb.user)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            // Rotate sessionId + secret while keeping record counters and epoch intact.
            std::array<uint8_t, Proto::SessionIdSize> newSid{};
            uint8_t newSecret[Proto::SecretSize] = {};
            if (!RandomBytes(newSid.data(), newSid.size()) || !RandomBytes(newSecret, sizeof(newSecret))) {
                SecureZero(newSecret, sizeof(newSecret));
                CloseSession(s, Proto::CloseReason::TLSFailure, true);
                return;
            }
            bySessionId.erase(s.sessionId);
            s.sessionId = newSid;
            bySessionId[s.sessionId] = s.bridgeId;
            s.nativeIdentity = nativeId;
            s.armed = true;
            const uint32_t grace = cfg.limits.ClampGrace(cfg.limits.graceMs);
            s.episode = std::make_unique<Episode>(newSecret, nativeId, grace);
            // Sync episode epoch with current session epoch (spec: preserve outer epoch).
            Proto::ArmedBody resp{};
            std::memcpy(resp.sessionId, newSid.data(), Proto::SessionIdSize);
            std::memcpy(resp.secret, newSecret, Proto::SecretSize);
            resp.graceMs = grace;
            SecureZero(newSecret, sizeof(newSecret));
            if (!QueueTyped(s.outer, Proto::Kind::Armed, s.currentEpoch, s.c2sPipe.AckValue(), resp)) {
                CloseSession(s, Proto::CloseReason::BufferLimit, false);
                return;
            }
            break;
        }
        case Proto::Kind::Disarm: {
            Proto::DisarmBody db{};
            if (!Proto::Decode(body.data, body.size, db)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            s.armed = false;
            if (s.episode) {
                (void)s.episode->Terminate();
                s.episode.reset();
            }
            break;
        }
        case Proto::Kind::InputFence: {
            Proto::InputFenceBody f{};
            if (!s.episode || !Proto::Decode(body.data, body.size, f)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            const Fence c2sFence{f.c2sLastRecord, f.c2sLastByte};
            if (!s.c2sPipe.rx.VerifyFence(c2sFence) &&
                c2sFence.records > s.c2sPipe.rx.Accepted()) {
                // Allow fence ahead of not-yet-arrived replayed C2S records; will be verified once drained.
            } else if (c2sFence.records <= s.c2sPipe.rx.Accepted() &&
                       !s.c2sPipe.rx.VerifyFence(c2sFence)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            const Err e = s.episode->SetInputFence(f.recoveryId, c2sFence);
            if (Failed(e)) {
                CloseSession(s, ToCloseReason(e), true);
                return;
            }
            s.waitingInputFenceDrain = true;
            TryAdvanceOutputFence(s);
            break;
        }
        case Proto::Kind::Applied: {
            Proto::AppliedBody ap{};
            if (!s.episode || !Proto::Decode(body.data, body.size, ap)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            const Err e = s.episode->OnApplied(ap.recoveryId, ap.s2cAppliedRecord, ap.c2sFenceRecord,
                                               s.c2sPipe.rx.AppliedFence());
            if (Failed(e)) {
                CloseSession(s, ToCloseReason(e), true);
                return;
            }
            Proto::RecoveryIdBody rb{ap.recoveryId};
            (void)QueueTyped(s.outer, Proto::Kind::Ready, s.currentEpoch, s.c2sPipe.AckValue(), rb);
            s.readySent = true;
            break;
        }
        case Proto::Kind::ReadyAck: {
            Proto::RecoveryIdBody ra{};
            if (!s.episode || !Proto::Decode(body.data, body.size, ra)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            const Err e = s.episode->OnReadyAck(ra.value);
            if (Failed(e)) {
                CloseSession(s, ToCloseReason(e), true);
                return;
            }
            if (!s.openRequested) {
                s.openRequested = true;
                if (cb.onReadyForOpen) {
                    cb.onReadyForOpen(s.bridgeId, s.episode->CurrentEpoch(), ra.value, cb.user);
                } else {
                    const Err oe = s.episode->BeginOpen();
                    if (!Failed(oe)) {
                        Proto::RecoveryIdBody ob{ra.value};
                        (void)QueueTyped(s.outer, Proto::Kind::Open, s.currentEpoch, s.c2sPipe.AckValue(), ob);
                        s.openSent = true;
                    }
                }
            } else if (s.openSent) {
                Proto::RecoveryIdBody ob{ra.value};
                (void)QueueTyped(s.outer, Proto::Kind::Open, s.currentEpoch, s.c2sPipe.AckValue(), ob);
            }
            break;
        }
        case Proto::Kind::OpenAck: {
            Proto::RecoveryIdBody oa{};
            if (!s.episode || !Proto::Decode(body.data, body.size, oa)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            const Err e1 = s.episode->OnOpenAck(oa.value);
            const Err e2 = Failed(e1) ? e1 : s.episode->Commit();
            if (Failed(e2)) {
                CloseSession(s, ToCloseReason(e2), true);
                return;
            }
            Proto::RecoveryIdBody cbdy{oa.value};
            (void)QueueTyped(s.outer, Proto::Kind::Commit, s.currentEpoch, s.c2sPipe.AckValue(), cbdy);
            s.commitSent = true;
            break;
        }
        case Proto::Kind::CommitObserved: {
            Proto::RecoveryIdBody co{};
            if (!s.episode || !Proto::Decode(body.data, body.size, co)) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            const Err e = s.episode->OnCommitObserved(co.value);
            if (Failed(e)) {
                CloseSession(s, ToCloseReason(e), true);
                return;
            }
            break;
        }
        case Proto::Kind::Close: {
            Proto::CloseBody cl{};
            const auto reason = Proto::Decode(body.data, body.size, cl)
                                    ? static_cast<Proto::CloseReason>(cl.reason)
                                    : Proto::CloseReason::ProtocolError;
            CloseSession(s, reason, false);
            break;
        }
        default:
            CloseSession(s, Proto::CloseReason::ProtocolError, true);
            break;
        }
    }

    void PumpSessionInner(Session& s) {
        if (s.closing || s.innerSock == INVALID_SOCKET || s.innerConnecting) return;

        // 1. Write staged C2S records to native inner socket (persistent partial-write cursor).
        while (s.c2sPipe.writer.HasPending()) {
            const ByteView pend = s.c2sPipe.writer.Pending();
            const int chunk = static_cast<int>((std::min)(pend.size, kIoChunkSize));
            const int sent = ::send(s.innerSock, reinterpret_cast<const char*>(pend.data), chunk, 0);
            if (sent > 0) {
                Err we = Err::None;
                const bool completed = s.c2sPipe.writer.OnWritten(static_cast<size_t>(sent), &we);
                if (Failed(we)) {
                    CloseSession(s, ToCloseReason(we), true);
                    return;
                }
                if (completed && cfg.autoApplyC2SForTest) {
                    (void)s.c2sPipe.rx.MarkApplied(s.c2sPipe.writer.Delivered());
                    TryAdvanceOutputFence(s);
                }
            } else if (sent == SOCKET_ERROR) {
                const int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                CloseSession(s, Proto::CloseReason::NativeClosed, true);
                return;
            } else {
                CloseSession(s, Proto::CloseReason::NativeClosed, true);
                return;
            }
        }

        // 2. Read native S2C bytes -> RecordAssembler -> S2C Journal (even during Grace!).
        uint8_t buf[kIoChunkSize];
        for (int iter = 0; iter < 8; ++iter) {
            const int r = ::recv(s.innerSock, reinterpret_cast<char*>(buf), sizeof(buf), 0);
            if (r > 0) {
                const Err fe = s.innerAssembler.Feed(buf, static_cast<size_t>(r));
                if (Failed(fe)) {
                    CloseSession(s, ToCloseReason(fe), true);
                    return;
                }
                std::vector<uint8_t> rec;
                for (;;) {
                    const ParseResult pr = s.innerAssembler.Next(rec);
                    if (pr == ParseResult::NeedMore) break;
                    if (pr == ParseResult::Error) {
                        CloseSession(s, ToCloseReason(s.innerAssembler.Failure()), true);
                        return;
                    }
                    const Err ae = s.s2cJournal.Append(rec.data(), rec.size());
                    if (Failed(ae)) {
                        CloseSession(s, ToCloseReason(ae), true);
                        return;
                    }
                }
            } else if (r == 0) {
                CloseSession(s, Proto::CloseReason::NativeClosed, true);
                return;
            } else {
                const int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                CloseSession(s, Proto::CloseReason::NativeClosed, true);
                return;
            }
        }
    }

    void PumpSessionOuterSend(Session& s) {
        if (s.closing || !s.hasOuter || !s.outer.tls ||
            s.outer.tls->State() != Tls::EngineState::Established)
            return;

        // Send queued S2C journal records.
        RecordView rv{};
        while (s.s2cJournal.NextToSend(rv)) {
            if (s.outer.outCipher.size() - s.outer.outOff >= kMaxPendingOuterCipher / 2) break;
            const uint64_t ack = s.c2sPipe.AckValue();
            if (!QueueEnvelope(s.outer, Proto::Kind::Data, s.currentEpoch, rv.seq, ack, rv.data, rv.size)) {
                break;
            }
            if (Failed(s.s2cJournal.MarkSent(rv.seq))) {
                CloseSession(s, Proto::CloseReason::ProtocolError, true);
                return;
            }
            s.ackSentToClient = ack;
        }
        // Send standalone Ack if delivered C2S progressed with no S2C Data piggyback.
        const uint64_t curAck = s.c2sPipe.AckValue();
        if (curAck > s.ackSentToClient) {
            if (QueueEnvelope(s.outer, Proto::Kind::Ack, s.currentEpoch, 0, curAck, nullptr, 0)) {
                s.ackSentToClient = curAck;
            }
        }
        if (!s.outer.FlushCipher()) {
            EnterGrace(s, MonotonicNowMs());
        }
    }

    void ProcessCommands() {
        std::deque<Command> local;
        {
            std::lock_guard<std::mutex> lk(cmdMu);
            local.swap(cmds);
        }
        const uint64_t nowMs = MonotonicNowMs();
        for (const auto& c : local) {
            auto it = sessions.find(c.bridgeId);
            if (it == sessions.end() || !it->second || it->second->closing) continue;
            Session& s = *it->second;
            switch (c.type) {
            case Command::Type::AppliedC2S: {
                const uint64_t nextBytes = s.c2sPipe.rx.AppliedFence().bytes + c.deltaBytes;
                const Err e = s.c2sPipe.rx.MarkAppliedBytes(nextBytes);
                if (Failed(e)) {
                    CloseSession(s, ToCloseReason(e), true);
                } else {
                    TryAdvanceOutputFence(s);
                }
                break;
            }
            case Command::Type::OutputFence:
                ApplyOutputFence(s, c.epoch, c.recoveryId, c.fence);
                break;
            case Command::Type::OpenApproved:
                if (s.episode && s.episode->AcceptWorkerCompletion(c.epoch, c.recoveryId)) {
                    const Err e = s.episode->BeginOpen();
                    if (!Failed(e) && s.hasOuter) {
                        Proto::RecoveryIdBody ob{c.recoveryId};
                        (void)QueueTyped(s.outer, Proto::Kind::Open, s.currentEpoch, s.c2sPipe.AckValue(), ob);
                        s.openSent = true;
                        (void)s.outer.FlushCipher();
                    }
                }
                break;
            case Command::Type::Disarm:
                s.armed = false;
                if (s.episode) {
                    (void)s.episode->Terminate();
                    s.episode.reset();
                }
                break;
            case Command::Type::Revoke:
                CloseSession(s, c.reason, true);
                break;
            case Command::Type::ForceDropOuter:
                if (s.hasOuter) EnterGrace(s, nowMs);
                break;
            }
        }
    }

    void ReactorLoop() {
        while (!stopRequested.load(std::memory_order_acquire)) {
            ProcessCommands();
            const uint64_t nowMs = MonotonicNowMs();

            // Build WSAPoll descriptor array.
            std::vector<WSAPOLLFD> fds;
            struct FdRef { enum Kind : uint8_t { Listen, Prov, SessOuter, SessInner } kind; uint64_t id; };
            std::vector<FdRef> refs;
            fds.reserve(1 + provisionals.size() + sessions.size() * 2);
            refs.reserve(fds.capacity());

            if (listenSock != INVALID_SOCKET) {
                fds.push_back({listenSock, POLLRDNORM, 0});
                refs.push_back({FdRef::Listen, 0});
            }
            for (const auto& p : provisionals) {
                if (!p || p->outer.sock == INVALID_SOCKET) continue;
                SHORT ev = POLLRDNORM;
                if (p->outer.HasPendingCipher()) ev |= POLLWRNORM;
                fds.push_back({p->outer.sock, ev, 0});
                refs.push_back({FdRef::Prov, p->id});
            }
            for (const auto& kv : sessions) {
                const auto& s = kv.second;
                if (!s || s->closing) continue;
                if (s->hasOuter && s->outer.sock != INVALID_SOCKET) {
                    SHORT ev = POLLRDNORM;
                    if (s->outer.HasPendingCipher()) ev |= POLLWRNORM;
                    fds.push_back({s->outer.sock, ev, 0});
                    refs.push_back({FdRef::SessOuter, s->bridgeId});
                }
                if (s->innerSock != INVALID_SOCKET) {
                    SHORT ev = s->innerConnecting ? POLLWRNORM : POLLRDNORM;
                    if (!s->innerConnecting && s->c2sPipe.writer.HasPending()) ev |= POLLWRNORM;
                    fds.push_back({s->innerSock, ev, 0});
                    refs.push_back({FdRef::SessInner, s->bridgeId});
                }
            }

            if (!fds.empty()) {
                const int pr = ::WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), kPollTimeoutMs);
                if (pr > 0) {
                    for (size_t i = 0; i < fds.size(); ++i) {
                        const SHORT rev = fds[i].revents;
                        if (rev == 0) continue;
                        const FdRef ref = refs[i];
                        if (ref.kind == FdRef::Listen && (rev & POLLRDNORM)) {
                            for (int a = 0; a < 16; ++a) {
                                sockaddr_in peer{};
                                int peerLen = sizeof(peer);
                                SOCKET cli = ::accept(listenSock, reinterpret_cast<sockaddr*>(&peer), &peerLen);
                                if (cli == INVALID_SOCKET) break;
                                const uint32_t ip = peer.sin_addr.S_un.S_addr;
                                if (provisionals.size() >= cfg.limits.provisionalGlobal ||
                                    CountProvisionalsForIp(ip) >= cfg.limits.provisionalPerIp) {
                                    CloseRaw(cfg.socketOps, cli);
                                    continue;
                                }
                                if (!SetNonBlockingAndNoDelay(cli)) {
                                    CloseRaw(cfg.socketOps, cli);
                                    continue;
                                }
                                auto prObj = std::make_unique<Provisional>();
                                prObj->id = nextProvId++;
                                prObj->outer.sock = cli;
                                prObj->outer.peerIpv4 = ip;
                                prObj->outer.createdMs = nowMs;
                                std::string tlsErr;
                                prObj->outer.tls = Tls::TlsEngine::CreateServer({cfg.credential}, &tlsErr);
                                if (!prObj->outer.tls) {
                                    prObj->outer.Reset(cfg.socketOps);
                                    continue;
                                }
                                provisionals.push_back(std::move(prObj));
                            }
                        } else if (ref.kind == FdRef::Prov) {
                            for (auto& p : provisionals) {
                                if (!p || p->id != ref.id || p->outer.sock == INVALID_SOCKET) continue;
                                if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                                    p->outer.Reset(cfg.socketOps);
                                    break;
                                }
                                if ((rev & POLLWRNORM) && !p->outer.FlushCipher()) {
                                    p->outer.Reset(cfg.socketOps);
                                    break;
                                }
                                if (rev & POLLRDNORM) {
                                    if (!p->outer.ReadAndDecrypt()) {
                                        p->outer.Reset(cfg.socketOps);
                                        break;
                                    }
                                    Proto::Header hdr{};
                                    ByteView body{};
                                    for (;;) {
                                        const ParseResult mpr = p->outer.parser.Next(hdr, body);
                                        if (mpr == ParseResult::NeedMore) break;
                                        if (mpr == ParseResult::Error) {
                                            QueueCloseBestEffort(p->outer, 0, 0, Proto::CloseReason::ProtocolError);
                                            p->outer.Reset(cfg.socketOps);
                                            break;
                                        }
                                        const auto k = static_cast<Proto::Kind>(hdr.kind);
                                        if (k == Proto::Kind::Create) {
                                            HandleProvisionalCreate(*p, hdr, body, nowMs);
                                            break;
                                        } else if (k == Proto::Kind::ResumeHello) {
                                            HandleProvisionalResumeHello(*p, hdr, body, nowMs);
                                            if (p->outer.sock == INVALID_SOCKET) break;
                                        } else if (k == Proto::Kind::ResumeProof) {
                                            HandleProvisionalResumeProof(*p, hdr, body, nowMs);
                                            break;
                                        } else {
                                            QueueCloseBestEffort(p->outer, 0, 0, Proto::CloseReason::ProtocolError);
                                            p->outer.Reset(cfg.socketOps);
                                            break;
                                        }
                                    }
                                }
                                break;
                            }
                        } else if (ref.kind == FdRef::SessOuter) {
                            auto sit = sessions.find(ref.id);
                            if (sit == sessions.end() || !sit->second || sit->second->closing) continue;
                            Session& s = *sit->second;
                            if (!s.hasOuter) continue;
                            if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                                EnterGrace(s, nowMs);
                                continue;
                            }
                            if ((rev & POLLWRNORM) && !s.outer.FlushCipher()) {
                                EnterGrace(s, nowMs);
                                continue;
                            }
                            if (rev & POLLRDNORM) {
                                if (!s.outer.ReadAndDecrypt()) {
                                    EnterGrace(s, nowMs);
                                    continue;
                                }
                                Proto::Header hdr{};
                                ByteView body{};
                                for (;;) {
                                    const ParseResult mpr = s.outer.parser.Next(hdr, body);
                                    if (mpr == ParseResult::NeedMore) break;
                                    if (mpr == ParseResult::Error) {
                                        CloseSession(s, Proto::CloseReason::ProtocolError, true);
                                        break;
                                    }
                                    HandleSessionMessage(s, hdr, body, nowMs);
                                    if (s.closing || !s.hasOuter) break;
                                }
                            }
                        } else if (ref.kind == FdRef::SessInner) {
                            auto sit = sessions.find(ref.id);
                            if (sit == sessions.end() || !sit->second || sit->second->closing) continue;
                            Session& s = *sit->second;
                            if (s.innerConnecting) {
                                int soErr = 0;
                                int soLen = sizeof(soErr);
                                if ((rev & (POLLERR | POLLHUP | POLLNVAL)) ||
                                    ::getsockopt(s.innerSock, SOL_SOCKET, SO_ERROR,
                                                 reinterpret_cast<char*>(&soErr), &soLen) != 0 ||
                                    soErr != 0) {
                                    CloseSession(s, Proto::CloseReason::NativeClosed, true);
                                } else if (rev & POLLWRNORM) {
                                    s.innerConnecting = false;
                                }
                            } else {
                                if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                                    // Drain any remaining S2C data before closing.
                                    PumpSessionInner(s);
                                    if (!s.closing) CloseSession(s, Proto::CloseReason::NativeClosed, true);
                                } else {
                                    PumpSessionInner(s);
                                }
                            }
                        }
                    }
                }
            } else {
                ::Sleep(kPollTimeoutMs);
            }

            // Periodic maintenance: timeouts, heartbeats, pumps, garbage collection.
            const uint64_t tickMs = MonotonicNowMs();
            for (auto it = provisionals.begin(); it != provisionals.end();) {
                auto& p = *it;
                bool drop = (!p || p->outer.sock == INVALID_SOCKET);
                if (!drop && tickMs - p->outer.createdMs >= cfg.limits.handshakeTimeoutMs) {
                    p->outer.Reset(cfg.socketOps);
                    drop = true;
                } else if (!drop && p->challengeIssued && tickMs >= p->challengeDeadlineMs) {
                    QueueCloseBestEffort(p->outer, 0, 0, Proto::CloseReason::Expired);
                    p->outer.Reset(cfg.socketOps);
                    drop = true;
                }
                if (drop) it = provisionals.erase(it);
                else ++it;
            }

            for (auto it = sessions.begin(); it != sessions.end();) {
                Session& s = *it->second;
                if (!s.closing) {
                    PumpSessionInner(s);
                }
                if (!s.closing && !s.armed && s.hasOuter &&
                    (tickMs - s.createdMs >= cfg.limits.handshakeTimeoutMs) &&
                    s.c2sPipe.rx.Accepted() == 0 && s.s2cJournal.LastSeq() == 0) {
                    // Provisional admission TTL expired without native login traffic.
                    CloseSession(s, Proto::CloseReason::Expired, true);
                }
                if (!s.closing && s.episode && s.episode->Expired(tickMs)) {
                    CloseSession(s, Proto::CloseReason::Expired, true);
                }
                if (!s.closing && s.hasOuter && !s.candidateConfirmed &&
                    (tickMs - s.candidateAttachMs >= cfg.limits.candidateConfirmMs)) {
                    // Unconfirmed resumed candidate -> return to Grace without extending deadline.
                    if (s.episode) s.episode->DetachOwner();
                    s.outer.Reset(cfg.socketOps);
                    s.hasOuter = false;
                }
                if (!s.closing && s.hasOuter) {
                    if (s.hb.Lost(tickMs)) {
                        EnterGrace(s, tickMs);
                    } else if (s.hb.ShouldPing(tickMs)) {
                        Proto::RecoveryIdBody ping{++s.lastPingNonce};
                        if (QueueTyped(s.outer, Proto::Kind::Ping, s.currentEpoch, s.c2sPipe.AckValue(), ping)) {
                            s.hb.OnPingSent(tickMs);
                        }
                    }
                    if (s.hasOuter && !s.closing) PumpSessionOuterSend(s);
                }
                if (s.closing) it = sessions.erase(it);
                else ++it;
            }

            activeSessionCount.store(sessions.size(), std::memory_order_relaxed);
            provisionalCount.store(provisionals.size(), std::memory_order_relaxed);
        }

        // Clean shutdown: notify peers and release sockets.
        for (auto& p : provisionals) {
            if (p) p->outer.Reset(cfg.socketOps);
        }
        provisionals.clear();
        for (auto& kv : sessions) {
            if (kv.second && !kv.second->closing) {
                CloseSession(*kv.second, Proto::CloseReason::ServerShutdown, true);
            }
        }
        sessions.clear();
        bySessionId.clear();
        CloseRaw(cfg.socketOps, listenSock);
        activeSessionCount.store(0, std::memory_order_relaxed);
        provisionalCount.store(0, std::memory_order_relaxed);
        running.store(false, std::memory_order_release);
    }
};

ServerBridge::ServerBridge() : impl_(std::make_unique<Impl>()) {}
ServerBridge::~ServerBridge() { Stop(); }

bool ServerBridge::Start(const ServerBridgeConfig& cfg, const ServerBridgeCallbacks& cb,
                         std::string* errorOut) {
    if (impl_->running.load(std::memory_order_acquire)) {
        if (errorOut) *errorOut = "already running";
        return false;
    }
    if (!EnsureWsaStarted()) {
        if (errorOut) *errorOut = "WSAStartup failed";
        return false;
    }
    if (!cfg.credential) {
        if (errorOut) *errorOut = "missing server TLS credential";
        return false;
    }
    if (cfg.nativeBackendPort == 0 || (cfg.listenPort != 0 && cfg.listenPort == cfg.nativeBackendPort)) {
        if (errorOut) *errorOut = "invalid or colliding ports";
        return false;
    }
    uint32_t bindIp = 0;
    if (!ParseIpv4(cfg.listenHost, bindIp)) {
        if (errorOut) *errorOut = "invalid IPv4 listenHost";
        return false;
    }

    SOCKET ls = INVALID_SOCKET;
    {
        BypassGuard g(cfg.socketOps);
        ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    }
    if (ls == INVALID_SOCKET) {
        if (errorOut) *errorOut = "socket() failed";
        return false;
    }
    (void)SetExclusiveAddrUse(ls);
    if (!SetNonBlockingAndNoDelay(ls)) {
        CloseRaw(cfg.socketOps, ls);
        if (errorOut) *errorOut = "nonblocking setup failed";
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.S_un.S_addr = bindIp;
    addr.sin_port = htons(cfg.listenPort);
    if (::bind(ls, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(ls, SOMAXCONN) != 0) {
        CloseRaw(cfg.socketOps, ls);
        if (errorOut) *errorOut = "bind/listen failed";
        return false;
    }
    int len = sizeof(addr);
    if (::getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        CloseRaw(cfg.socketOps, ls);
        if (errorOut) *errorOut = "getsockname failed";
        return false;
    }

    impl_->cfg = cfg;
    impl_->cb = cb;
    impl_->aggBudget = std::make_unique<AggregateBudget>(cfg.limits.aggregateBytes);
    impl_->listenSock = ls;
    impl_->boundPort.store(ntohs(addr.sin_port), std::memory_order_release);
    impl_->stopRequested.store(false, std::memory_order_release);
    impl_->running.store(true, std::memory_order_release);
    impl_->worker = std::thread([this]() { impl_->ReactorLoop(); });
    return true;
}

void ServerBridge::SignalStop() {
    impl_->stopRequested.store(true, std::memory_order_release);
}

void ServerBridge::Stop() {
    SignalStop();
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_->boundPort.store(0, std::memory_order_release);
}

bool ServerBridge::Running() const { return impl_->running.load(std::memory_order_acquire); }
uint16_t ServerBridge::BoundListenPort() const { return impl_->boundPort.load(std::memory_order_acquire); }

void ServerBridge::NotifyNativeAppliedC2S(uint64_t bridgeId, uint64_t deltaBytes) {
    Impl::Command c{};
    c.type = Impl::Command::Type::AppliedC2S;
    c.bridgeId = bridgeId;
    c.deltaBytes = deltaBytes;
    impl_->PushCommand(c);
}

void ServerBridge::NotifyNativeOutputFence(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId,
                                           Fence s2cFence) {
    Impl::Command c{};
    c.type = Impl::Command::Type::OutputFence;
    c.bridgeId = bridgeId;
    c.epoch = epoch;
    c.recoveryId = recoveryId;
    c.fence = s2cFence;
    impl_->PushCommand(c);
}

void ServerBridge::NotifyNativeOpenApproved(uint64_t bridgeId, uint32_t epoch, uint64_t recoveryId) {
    Impl::Command c{};
    c.type = Impl::Command::Type::OpenApproved;
    c.bridgeId = bridgeId;
    c.epoch = epoch;
    c.recoveryId = recoveryId;
    impl_->PushCommand(c);
}

void ServerBridge::NotifyNativeDisarm(uint64_t bridgeId) {
    Impl::Command c{};
    c.type = Impl::Command::Type::Disarm;
    c.bridgeId = bridgeId;
    impl_->PushCommand(c);
}

void ServerBridge::NotifyNativeRevoke(uint64_t bridgeId, Proto::CloseReason reason) {
    Impl::Command c{};
    c.type = Impl::Command::Type::Revoke;
    c.bridgeId = bridgeId;
    c.reason = reason;
    impl_->PushCommand(c);
}

bool ServerBridge::ForceDropOuterForTest(uint64_t bridgeId) {
    if (!Running()) return false;
    Impl::Command c{};
    c.type = Impl::Command::Type::ForceDropOuter;
    c.bridgeId = bridgeId;
    impl_->PushCommand(c);
    return true;
}

size_t ServerBridge::ActiveSessionCount() const {
    return impl_->activeSessionCount.load(std::memory_order_relaxed);
}

size_t ServerBridge::ProvisionalCount() const {
    return impl_->provisionalCount.load(std::memory_order_relaxed);
}

// =================================================================================================
// ClientBridge::Impl
// =================================================================================================
struct ClientBridge::Impl {
    ClientBridgeConfig cfg;
    ClientBridgeCallbacks cb;
    uint32_t tlsIpNetOrder = 0;

    SOCKET listenSock = INVALID_SOCKET;
    std::atomic<uint16_t> boundLoopbackPort{0};
    std::atomic<bool> running{false};
    std::atomic<bool> stopRequested{false};
    std::thread worker;

    // Bounded async certificate verifier worker (1 worker, tagged generation id).
    struct VerifyJob {
        uint64_t gen = 0;
        std::vector<uint8_t> leafDer;
        std::vector<std::vector<uint8_t>> chainDer;
        Tls::VerifyParams params;
    };
    struct VerifyOutcome {
        uint64_t gen = 0;
        Tls::VerifyResult result = Tls::VerifyResult::Other;
        bool ready = false;
    };
    std::mutex verifyMu;
    std::condition_variable verifyCv;
    std::deque<VerifyJob> verifyJobs;
    VerifyOutcome verifyDone{};
    std::thread verifyWorker;
    uint64_t currentVerifyGen = 0;
    bool verifyInFlight = false;

    // Thread-safe status snapshot for render thread.
    mutable std::mutex statusMu;
    ClientStatusSnapshot status{};

    // Command queue from game/UI/Winsock threads -> reactor.
    struct Command {
        enum class Type : uint8_t {
            RegisterLocalPeer,
            NativeInnerClosed,
            RequestArm,
            RequestDisarm,
            AppliedS2C,
            InputFenceCaptured,
            UserExit,
            FinishTerminalClose,
            InjectOuterDrop,
            CancelRetryHold,
        } type = Type::UserExit;
        uint16_t localPort = 0;
        Proto::DisarmReason disarmReason = Proto::DisarmReason::NativeTransition;
        uint64_t deltaBytes = 0;
        uint32_t epoch = 0;
        uint64_t recoveryId = 0;
        Fence fence{};
        uint32_t holdMs = 0;
    };
    std::mutex cmdMu;
    std::deque<Command> cmds;

    // Private loopback peer authorization (100 ms bounded provisional queue).
    struct ProvisionalLocal {
        SOCKET sock = INVALID_SOCKET;
        uint16_t peerPort = 0;
        uint64_t acceptedMs = 0;
    };
    struct ExpectedLocal {
        uint16_t port = 0;
        uint64_t expiresMs = 0;
    };
    std::vector<ProvisionalLocal> provisionalLocals;
    std::vector<ExpectedLocal> expectedLocals;

    // Active bridge session (client holds at most one active ZoneServer inner stream).
    struct Session {
        SOCKET innerSock = INVALID_SOCKET;
        OuterChannel outer;
        bool hasOuter = false;
        bool outerIsResume = false;
        bool createSent = false;
        bool created = false;
        bool armed = false;
        bool armPending = false;
        bool timingSynced = false;
        bool terminal = false;
        bool awaitingOwnerClose = false;
        Proto::CloseReason terminalReason = Proto::CloseReason::UserExit;

        std::array<uint8_t, Proto::SessionIdSize> sessionId{};
        uint8_t secret[Proto::SecretSize] = {};
        uint32_t graceMs = 30000;
        uint32_t currentEpoch = 0;
        std::array<uint8_t, Proto::AttemptIdSize> attemptId{};
        bool attemptActive = false;

        RecordAssembler innerAssembler;
        Journal c2sJournal;
        InboundPipe s2cPipe;
        HeartbeatMonitor hb;
        ClientEpisode episode;
        Backoff backoff;

        uint64_t ackSentToServer = 0;
        uint64_t lastPingNonce = 0;
        uint64_t nextRetryAtMs = 0;
        uint64_t retryHoldUntilMs = 0;
        uint32_t attemptCount = 0;

        bool waitingLocalInputFence = false;
        bool inputFenceSent = false;
        Fence localInputFence{};
        bool outputFenceReceived = false;
        Fence serverOutputFence{};
        bool appliedSent = false;

        Session(FrameMode mode, const Limits& lim)
            : innerAssembler(mode, lim.maxRecord),
              c2sJournal(mode, lim.c2sJournalBytes, lim.maxRecord, nullptr, lim.sessionHardBytes),
              s2cPipe(mode, lim.s2cJournalBytes, lim.maxRecord, lim.digestWindow),
              hb(lim.heartbeatMs, lim.heartbeatMisses) {}
        ~Session() { SecureZero(secret, sizeof(secret)); }
    };

    std::unique_ptr<Session> sess;

    void PushCommand(const Command& c) {
        std::lock_guard<std::mutex> lk(cmdMu);
        cmds.push_back(c);
    }

    void UpdateStatus(uint64_t nowMs) {
        ClientStatusSnapshot snap{};
        if (sess) {
            snap.hasSession = true;
            snap.armed = sess->armed;
            snap.inputBlocked = !sess->episode.InputOpen();
            snap.timingSynchronized = sess->timingSynced;
            snap.epoch = sess->currentEpoch;
            snap.recoveryId = sess->episode.RecoveryId();
            snap.attemptNumber = sess->attemptCount;
            snap.remainingMs = sess->episode.RemainingMs(nowMs);
            snap.c2sSent = sess->c2sJournal.SentSeq();
            snap.c2sAcked = sess->c2sJournal.AckedSeq();
            snap.s2cDelivered = sess->s2cPipe.AckValue();
            snap.s2cApplied = sess->s2cPipe.rx.AppliedFence().records;
            snap.terminalReason = sess->terminalReason;

            if (sess->terminal) {
                snap.phase = Proto::Phase::Closing;
                switch (sess->terminalReason) {
                case Proto::CloseReason::Expired: snap.uiState = ClientUiState::Expired; break;
                case Proto::CloseReason::NativeClosed: snap.uiState = ClientUiState::Displaced; break;
                case Proto::CloseReason::UserExit: snap.uiState = ClientUiState::Closing; break;
                default: snap.uiState = ClientUiState::Rejected; break;
                }
            } else if (!sess->created) {
                snap.phase = Proto::Phase::Starting;
                snap.uiState = ClientUiState::Idle;
            } else if (!sess->episode.HasEpisode() && sess->episode.InputOpen()) {
                snap.phase = Proto::Phase::Active;
                snap.uiState = ClientUiState::Active;
            } else if (sess->hasOuter && sess->outerIsResume) {
                if (sess->outer.connecting ||
                    (sess->outer.tls &&
                     (sess->outer.tls->State() == Tls::EngineState::Handshaking ||
                      sess->outer.tls->State() == Tls::EngineState::AwaitingVerification)) ||
                    !sess->inputFenceSent) {
                    snap.phase = Proto::Phase::Authenticating;
                    snap.uiState = ClientUiState::Authenticating;
                } else {
                    snap.phase = Proto::Phase::CatchingUp;
                    snap.uiState = ClientUiState::Synchronizing;
                }
            } else {
                snap.phase = Proto::Phase::Grace;
                snap.uiState = (sess->attemptCount == 0) ? ClientUiState::Lost : ClientUiState::Retrying;
                const uint64_t targetMs = (std::max)(sess->nextRetryAtMs, sess->retryHoldUntilMs);
                snap.nextRetryInMs = (targetMs > nowMs) ? static_cast<uint32_t>(targetMs - nowMs) : 0u;
            }
        }
        std::lock_guard<std::mutex> lk(statusMu);
        status = snap;
    }

    void VerifierThreadLoop() {
        for (;;) {
            VerifyJob job{};
            {
                std::unique_lock<std::mutex> lk(verifyMu);
                verifyCv.wait(lk, [this]() {
                    return stopRequested.load(std::memory_order_acquire) || !verifyJobs.empty();
                });
                if (stopRequested.load(std::memory_order_acquire)) break;
                job = std::move(verifyJobs.back());
                verifyJobs.clear();
            }
            Tls::VerifyDetail detail{};
            const Tls::VerifyResult res = Tls::VerifyServerCertificate(
                job.leafDer.data(), job.leafDer.size(), job.chainDer, job.params, &detail);
            {
                std::lock_guard<std::mutex> lk(verifyMu);
                verifyDone.gen = job.gen;
                verifyDone.result = res;
                verifyDone.ready = true;
            }
        }
    }

    void DispatchVerification(Tls::TlsEngine& tls) {
        VerifyJob job{};
        job.gen = ++currentVerifyGen;
        job.leafDer = tls.RemoteCertificateDer();
        job.chainDer = tls.RemoteChainDer();
        job.params = cfg.verifyParams;
        verifyInFlight = true;
        {
            std::lock_guard<std::mutex> lk(verifyMu);
            verifyDone.ready = false;
            verifyJobs.clear();
            verifyJobs.push_back(std::move(job));
        }
        verifyCv.notify_one();
    }

    void CancelVerification() {
        ++currentVerifyGen;
        verifyInFlight = false;
        std::lock_guard<std::mutex> lk(verifyMu);
        verifyJobs.clear();
        verifyDone.ready = false;
    }

    void TerminateSession(Proto::CloseReason reason, bool notifyServer, bool closeInnerImmediately) {
        if (!sess || sess->terminal) return;
        sess->terminal = true;
        sess->terminalReason = reason;
        CancelVerification();
        if (notifyServer && sess->hasOuter && sess->outer.tls &&
            sess->outer.tls->State() == Tls::EngineState::Established) {
            QueueCloseBestEffort(sess->outer, sess->currentEpoch, sess->s2cPipe.AckValue(), reason);
        }
        SecureZero(sess->secret, sizeof(sess->secret));
        sess->outer.Reset(cfg.socketOps);
        sess->hasOuter = false;
        if (closeInnerImmediately || !cb.onTerminalExit) {
            CloseRaw(cfg.socketOps, sess->innerSock);
            sess->awaitingOwnerClose = false;
        } else {
            // Spec: keep inner socket alive until game owner executes CNetworkMgr::Close(0x553850).
            sess->awaitingOwnerClose = true;
            cb.onTerminalExit(reason, cb.user);
        }
    }

    bool StartOuterConnect(bool isResume, uint64_t nowMs) {
        if (!sess || sess->terminal) return false;
        CancelVerification();
        sess->outer.Reset(cfg.socketOps);
        sess->hasOuter = false;
        sess->outerIsResume = isResume;
        sess->createSent = false;

        SOCKET sock = INVALID_SOCKET;
        {
            BypassGuard g(cfg.socketOps);
            sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        }
        if (sock == INVALID_SOCKET) return false;
        if (!SetNonBlockingAndNoDelay(sock)) {
            CloseRaw(cfg.socketOps, sock);
            return false;
        }
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_addr.S_un.S_addr = tlsIpNetOrder;
        dst.sin_port = htons(cfg.tlsPort);
        const int rc = ConnectRaw(cfg.socketOps, sock, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
        bool connecting = false;
        if (rc != 0) {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
                CloseRaw(cfg.socketOps, sock);
                return false;
            }
            connecting = true;
        }

        sess->outer.sock = sock;
        sess->outer.connecting = connecting;
        sess->outer.createdMs = nowMs;
        const uint32_t timeoutMs =
            isResume ? Backoff::ConnectTimeoutMs(sess->episode.RemainingMs(nowMs), cfg.limits.connectTimeoutMs)
                     : cfg.limits.handshakeTimeoutMs;
        sess->outer.connectDeadlineMs = nowMs + (std::max)(timeoutMs, 200u);
        sess->hasOuter = true;
        if (isResume) ++sess->attemptCount;

        if (!connecting) {
            if (!BeginOuterTls()) return false;
        }
        return true;
    }

    bool BeginOuterTls() {
        if (!sess || !sess->hasOuter) return false;
        std::string tlsErr;
        sess->outer.tls = Tls::TlsEngine::CreateClient({cfg.verifyParams.serverName}, &tlsErr);
        if (!sess->outer.tls) {
            sess->outer.Reset(cfg.socketOps);
            sess->hasOuter = false;
            return false;
        }
        sess->outer.DrainTlsOutgoing();
        (void)sess->outer.FlushCipher();
        return true;
    }

    void EnterGrace(uint64_t nowMs) {
        if (!sess || sess->terminal) return;
        CancelVerification();
        sess->outer.Reset(cfg.socketOps);
        sess->hasOuter = false;
        if (!sess->armed) {
            TerminateSession(Proto::CloseReason::NativeClosed, false, true);
            return;
        }
        const bool prevOpen = sess->episode.InputOpen();
        const bool newEp = sess->episode.OnLinkLost(nowMs, sess->graceMs);
        if (prevOpen && !sess->episode.InputOpen() && cb.onInputGateChanged) {
            cb.onInputGateChanged(true, cb.user);
        }
        if (newEp) {
            sess->backoff.Reset();
            sess->attemptCount = 0;
            sess->attemptActive = false;
            sess->timingSynced = false;
        }
        sess->waitingLocalInputFence = false;
        sess->inputFenceSent = false;
        sess->outputFenceReceived = false;
        sess->appliedSent = false;
        const uint32_t delay = sess->backoff.NextDelayMs(sess->episode.RemainingMs(nowMs));
        sess->nextRetryAtMs = nowMs + delay;
    }

    void OnOuterTlsVerified(uint64_t nowMs) {
        if (!sess || !sess->hasOuter || !sess->outer.tls) return;
        sess->hb.Start(nowMs);
        if (!sess->outerIsResume) {
            Proto::CreateBody cr{};
            std::memcpy(cr.buildDigest, cfg.buildDigest, Proto::BuildDigestSize);
            cr.nativePort = cfg.nativeTargetPort;
            cr.capabilities = Proto::CapabilitiesV1;
            if (!QueueTyped(sess->outer, Proto::Kind::Create, 0, 0, cr)) {
                TerminateSession(Proto::CloseReason::BufferLimit, false, true);
                return;
            }
            sess->createSent = true;
            (void)sess->outer.FlushCipher();
        } else {
            if (!sess->attemptActive) {
                if (!RandomBytes(sess->attemptId.data(), sess->attemptId.size())) {
                    TerminateSession(Proto::CloseReason::TLSFailure, false, true);
                    return;
                }
                sess->attemptActive = true;
            }
            Proto::ResumeHelloBody rh{};
            std::memcpy(rh.sessionId, sess->sessionId.data(), Proto::SessionIdSize);
            std::memcpy(rh.attemptId, sess->attemptId.data(), Proto::AttemptIdSize);
            rh.expectedEpoch = sess->episode.ExpectedEpoch();
            if (!QueueTyped(sess->outer, Proto::Kind::ResumeHello, 0, sess->s2cPipe.AckValue(), rh)) {
                EnterGrace(nowMs);
                return;
            }
            (void)sess->outer.FlushCipher();
        }
    }

    void TrySendApplied() {
        if (!sess || sess->terminal || !sess->hasOuter || !sess->outputFenceReceived || sess->appliedSent) return;
        const Fence s2cApplied = sess->s2cPipe.rx.AppliedFence();
        if (!FenceCovered(s2cApplied, sess->serverOutputFence)) return;
        Proto::AppliedBody ap{};
        ap.recoveryId = sess->episode.RecoveryId();
        ap.s2cAppliedRecord = s2cApplied.records;
        ap.c2sFenceRecord = sess->localInputFence.records;
        if (QueueTyped(sess->outer, Proto::Kind::Applied, sess->currentEpoch, sess->s2cPipe.AckValue(), ap)) {
            sess->appliedSent = true;
            (void)sess->outer.FlushCipher();
        }
    }

    void SendCapturedInputFence(uint32_t epoch, uint64_t recoveryId, Fence c2sFence) {
        if (!sess || sess->terminal || !sess->hasOuter) return;
        if (epoch != sess->currentEpoch || recoveryId != sess->episode.RecoveryId()) return;
        sess->waitingLocalInputFence = false;
        sess->localInputFence = c2sFence;
        Proto::InputFenceBody inf{};
        inf.recoveryId = recoveryId;
        inf.c2sLastRecord = c2sFence.records;
        inf.c2sLastByte = c2sFence.bytes;
        if (QueueTyped(sess->outer, Proto::Kind::InputFence, sess->currentEpoch, sess->s2cPipe.AckValue(), inf)) {
            sess->inputFenceSent = true;
            (void)sess->outer.FlushCipher();
        }
    }

    void HandleOuterMessage(const Proto::Header& h, ByteView body, uint64_t nowMs) {
        if (!sess || sess->terminal) return;
        sess->hb.OnReceive(nowMs);
        const auto kind = static_cast<Proto::Kind>(h.kind);

        // Negotiation messages before epoch adoption.
        if (kind == Proto::Kind::Created && !sess->created) {
            Proto::CreatedBody cr{};
            if (h.connectionEpoch != 1 || !Proto::Decode(body.data, body.size, cr)) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, true);
                return;
            }
            std::memcpy(sess->sessionId.data(), cr.sessionId, Proto::SessionIdSize);
            std::memcpy(sess->secret, cr.secret, Proto::SecretSize);
            sess->graceMs = cfg.limits.ClampGrace(cr.graceMs);
            sess->currentEpoch = 1;
            sess->episode.AdoptInitialEpoch(1);
            sess->created = true;
            if (sess->armPending) {
                Proto::ArmBody ab{1};
                (void)QueueTyped(sess->outer, Proto::Kind::Arm, sess->currentEpoch, sess->s2cPipe.AckValue(), ab);
                sess->armPending = false;
            }
            return;
        }
        if (kind == Proto::Kind::Challenge && sess->outerIsResume) {
            Proto::ChallengeBody ch{};
            if (h.connectionEpoch != 0 || !Proto::Decode(body.data, body.size, ch)) {
                EnterGrace(nowMs);
                return;
            }
            Proto::ResumeProofBody rp{};
            std::memcpy(rp.nonce, ch.nonce, Proto::NonceSize);
            std::memcpy(rp.secret, sess->secret, Proto::SecretSize);
            std::memcpy(rp.attemptId, sess->attemptId.data(), Proto::AttemptIdSize);
            if (!QueueTyped(sess->outer, Proto::Kind::ResumeProof, 0, sess->s2cPipe.AckValue(), rp)) {
                EnterGrace(nowMs);
                return;
            }
            (void)sess->outer.FlushCipher();
            return;
        }
        if (kind == Proto::Kind::Resumed && sess->outerIsResume) {
            Proto::ResumedBody rs{};
            if (!Proto::Decode(body.data, body.size, rs)) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, true);
                return;
            }
            const Err e = sess->episode.OnResumed(nowMs, h.connectionEpoch, rs.recoveryId, rs.remainingMs);
            if (Failed(e)) {
                TerminateSession(ToCloseReason(e), true, false);
                return;
            }
            const Err je = sess->c2sJournal.Resume(rs.serverDeliveredC2S);
            if (Failed(je)) {
                TerminateSession(ToCloseReason(je), true, false);
                return;
            }
            sess->currentEpoch = h.connectionEpoch;
            sess->timingSynced = true;
            sess->attemptActive = false;
            sess->backoff.Reset();
            // Capture C2S InputFence (gate already closed on Grace).
            sess->waitingLocalInputFence = true;
            if (cb.onCaptureInputFence) {
                cb.onCaptureInputFence(sess->currentEpoch, rs.recoveryId, cb.user);
            } else {
                // Drain inner socket first so all already-produced client bytes are in c2sJournal.
                PumpInner();
                SendCapturedInputFence(sess->currentEpoch, rs.recoveryId, sess->c2sJournal.ProducedFence());
            }
            return;
        }
        if (kind == Proto::Kind::Close) {
            Proto::CloseBody cl{};
            const auto reason = Proto::Decode(body.data, body.size, cl)
                                    ? static_cast<Proto::CloseReason>(cl.reason)
                                    : Proto::CloseReason::ProtocolError;
            // Retry ONLY Busy / StaleEpoch within deadline; all other authenticated closes are terminal.
            if (sess->armed && (reason == Proto::CloseReason::Busy || reason == Proto::CloseReason::StaleEpoch) &&
                !sess->episode.Expired(nowMs)) {
                if (reason == Proto::CloseReason::StaleEpoch && h.connectionEpoch > sess->episode.ExpectedEpoch()) {
                    sess->episode.AdoptInitialEpoch(h.connectionEpoch);
                }
                EnterGrace(nowMs);
                return;
            }
            TerminateSession(reason, false, false);
            return;
        }

        // All remaining messages require an adopted epoch.
        if (!sess->created || h.connectionEpoch != sess->currentEpoch) {
            TerminateSession(Proto::CloseReason::ProtocolError, true, false);
            return;
        }
        if (h.acknowledge > 0) {
            const Err ae = sess->c2sJournal.Ack(h.acknowledge);
            if (Failed(ae)) {
                TerminateSession(ToCloseReason(ae), true, false);
                return;
            }
        }

        switch (kind) {
        case Proto::Kind::Armed: {
            Proto::ArmedBody ar{};
            if (!Proto::Decode(body.data, body.size, ar)) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                return;
            }
            std::memcpy(sess->sessionId.data(), ar.sessionId, Proto::SessionIdSize);
            std::memcpy(sess->secret, ar.secret, Proto::SecretSize);
            sess->graceMs = cfg.limits.ClampGrace(ar.graceMs);
            sess->armed = true;
            break;
        }
        case Proto::Kind::Data: {
            const Err e = sess->s2cPipe.OnData(h.sequence, body.data, body.size);
            if (Failed(e)) {
                TerminateSession(ToCloseReason(e), true, false);
                return;
            }
            break;
        }
        case Proto::Kind::Ack:
            break;
        case Proto::Kind::Ping: {
            Proto::RecoveryIdBody ping{};
            if (Proto::Decode(body.data, body.size, ping)) {
                (void)QueueTyped(sess->outer, Proto::Kind::Pong, sess->currentEpoch, sess->s2cPipe.AckValue(), ping);
            }
            break;
        }
        case Proto::Kind::Pong:
            break;
        case Proto::Kind::OutputFence: {
            Proto::OutputFenceBody of{};
            if (!Proto::Decode(body.data, body.size, of) || of.recoveryId != sess->episode.RecoveryId()) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                return;
            }
            sess->serverOutputFence = Fence{of.s2cLastRecord, of.s2cLastByte};
            sess->outputFenceReceived = true;
            TrySendApplied();
            break;
        }
        case Proto::Kind::Ready: {
            Proto::RecoveryIdBody rb{};
            if (!Proto::Decode(body.data, body.size, rb) || rb.value != sess->episode.RecoveryId()) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                return;
            }
            // Remain input-blocked on Ready; send ReadyAck.
            (void)QueueTyped(sess->outer, Proto::Kind::ReadyAck, sess->currentEpoch, sess->s2cPipe.AckValue(), rb);
            break;
        }
        case Proto::Kind::Open: {
            Proto::RecoveryIdBody ob{};
            if (!Proto::Decode(body.data, body.size, ob) || ob.value != sess->episode.RecoveryId()) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                return;
            }
            // Remain input-blocked until Commit; send OpenAck.
            (void)QueueTyped(sess->outer, Proto::Kind::OpenAck, sess->currentEpoch, sess->s2cPipe.AckValue(), ob);
            break;
        }
        case Proto::Kind::Commit: {
            Proto::RecoveryIdBody cbdy{};
            if (!Proto::Decode(body.data, body.size, cbdy)) {
                TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                return;
            }
            const bool wasOpen = sess->episode.InputOpen();
            const Err ce = sess->episode.OnCommit(cbdy.value);
            if (Failed(ce)) {
                TerminateSession(ToCloseReason(ce), true, false);
                return;
            }
            if (!wasOpen && sess->episode.InputOpen() && cb.onInputGateChanged) {
                cb.onInputGateChanged(false, cb.user);
            }
            if (QueueTyped(sess->outer, Proto::Kind::CommitObserved, sess->currentEpoch, sess->s2cPipe.AckValue(), cbdy)) {
                (void)sess->outer.FlushCipher();
                sess->episode.OnCommitObservedSent();
                sess->outerIsResume = false;
            }
            break;
        }
        case Proto::Kind::State:
            break;
        default:
            TerminateSession(Proto::CloseReason::ProtocolError, true, false);
            break;
        }
    }

    void PumpInner() {
        if (!sess || sess->terminal || sess->innerSock == INVALID_SOCKET) return;

        // 1. Write staged S2C records to native client inner socket.
        while (sess->s2cPipe.writer.HasPending()) {
            const ByteView pend = sess->s2cPipe.writer.Pending();
            const int chunk = static_cast<int>((std::min)(pend.size, kIoChunkSize));
            const int sent = ::send(sess->innerSock, reinterpret_cast<const char*>(pend.data), chunk, 0);
            if (sent > 0) {
                Err we = Err::None;
                const bool completed = sess->s2cPipe.writer.OnWritten(static_cast<size_t>(sent), &we);
                if (Failed(we)) {
                    TerminateSession(ToCloseReason(we), true, false);
                    return;
                }
                if (completed && cfg.autoApplyS2CForTest) {
                    (void)sess->s2cPipe.rx.MarkApplied(sess->s2cPipe.writer.Delivered());
                    TrySendApplied();
                }
            } else if (sent == SOCKET_ERROR) {
                const int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                TerminateSession(Proto::CloseReason::NativeClosed, true, true);
                return;
            } else {
                TerminateSession(Proto::CloseReason::NativeClosed, true, true);
                return;
            }
        }

        // 2. Read native C2S records ONLY after TLS Create has succeeded (never forward login bytes before TLS!).
        if (!sess->created) return;
        uint8_t buf[kIoChunkSize];
        for (int iter = 0; iter < 8; ++iter) {
            const int r = ::recv(sess->innerSock, reinterpret_cast<char*>(buf), sizeof(buf), 0);
            if (r > 0) {
                const Err fe = sess->innerAssembler.Feed(buf, static_cast<size_t>(r));
                if (Failed(fe)) {
                    TerminateSession(ToCloseReason(fe), true, false);
                    return;
                }
                std::vector<uint8_t> rec;
                for (;;) {
                    const ParseResult pr = sess->innerAssembler.Next(rec);
                    if (pr == ParseResult::NeedMore) break;
                    if (pr == ParseResult::Error) {
                        TerminateSession(ToCloseReason(sess->innerAssembler.Failure()), true, false);
                        return;
                    }
                    const Err ae = sess->c2sJournal.Append(rec.data(), rec.size());
                    if (Failed(ae)) {
                        TerminateSession(ToCloseReason(ae), true, false);
                        return;
                    }
                }
            } else if (r == 0) {
                TerminateSession(Proto::CloseReason::NativeClosed, true, true);
                return;
            } else {
                const int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                TerminateSession(Proto::CloseReason::NativeClosed, true, true);
                return;
            }
        }
    }

    void PumpOuterSend(uint64_t nowMs) {
        if (!sess || sess->terminal || !sess->hasOuter || !sess->outer.tls ||
            sess->outer.tls->State() != Tls::EngineState::Established || !sess->created)
            return;

        // While authenticating a Resume, do not send Data until Resumed is processed.
        if (!sess->outerIsResume || sess->inputFenceSent) {
            RecordView rv{};
            while (sess->c2sJournal.NextToSend(rv)) {
                if (sess->outer.outCipher.size() - sess->outer.outOff >= kMaxPendingOuterCipher / 2) break;
                const uint64_t ack = sess->s2cPipe.AckValue();
                if (!QueueEnvelope(sess->outer, Proto::Kind::Data, sess->currentEpoch, rv.seq, ack,
                                   rv.data, rv.size)) {
                    break;
                }
                if (Failed(sess->c2sJournal.MarkSent(rv.seq))) {
                    TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                    return;
                }
                sess->ackSentToServer = ack;
            }
            const uint64_t curAck = sess->s2cPipe.AckValue();
            if (curAck > sess->ackSentToServer) {
                if (QueueEnvelope(sess->outer, Proto::Kind::Ack, sess->currentEpoch, 0, curAck, nullptr, 0)) {
                    sess->ackSentToServer = curAck;
                }
            }
        }
        if (!sess->outer.FlushCipher()) {
            EnterGrace(nowMs);
        }
    }

    void AdoptAuthorizedLocal(SOCKET cli, uint64_t nowMs) {
        if (sess) {
            TerminateSession(Proto::CloseReason::NativeClosed, true, true);
            sess.reset();
        }
        sess = std::make_unique<Session>(cfg.frameMode, cfg.limits);
        sess->innerSock = cli;
        sess->graceMs = cfg.limits.ClampGrace(cfg.limits.graceMs);
        if (!StartOuterConnect(false, nowMs)) {
            TerminateSession(Proto::CloseReason::TLSFailure, false, true);
        }
    }

    void MatchProvisionalLocals(uint64_t nowMs) {
        for (auto it = expectedLocals.begin(); it != expectedLocals.end();) {
            if (nowMs >= it->expiresMs) it = expectedLocals.erase(it);
            else ++it;
        }
        for (auto it = provisionalLocals.begin(); it != provisionalLocals.end();) {
            bool matched = false;
            for (auto eit = expectedLocals.begin(); eit != expectedLocals.end(); ++eit) {
                if (eit->port == it->peerPort) {
                    SOCKET cli = it->sock;
                    it->sock = INVALID_SOCKET;
                    expectedLocals.erase(eit);
                    AdoptAuthorizedLocal(cli, nowMs);
                    matched = true;
                    break;
                }
            }
            if (matched) {
                it = provisionalLocals.erase(it);
            } else if (nowMs - it->acceptedMs >= cfg.provisionalAcceptTimeoutMs) {
                // Unknown local process attempted to connect to our private loopback bridge -> close!
                CloseRaw(cfg.socketOps, it->sock);
                it = provisionalLocals.erase(it);
            } else {
                ++it;
            }
        }
    }

    void ProcessCommands(uint64_t nowMs) {
        std::deque<Command> local;
        {
            std::lock_guard<std::mutex> lk(cmdMu);
            local.swap(cmds);
        }
        for (const auto& c : local) {
            switch (c.type) {
            case Command::Type::RegisterLocalPeer:
                expectedLocals.push_back({c.localPort, nowMs + (std::max)(cfg.provisionalAcceptTimeoutMs * 5u, 1000u)});
                MatchProvisionalLocals(nowMs);
                break;
            case Command::Type::NativeInnerClosed:
                if (sess && !sess->terminal) {
                    TerminateSession(Proto::CloseReason::NativeClosed, true, true);
                }
                break;
            case Command::Type::RequestArm:
                if (sess && !sess->terminal) {
                    if (sess->created && sess->hasOuter && sess->outer.tls &&
                        sess->outer.tls->State() == Tls::EngineState::Established) {
                        Proto::ArmBody ab{1};
                        (void)QueueTyped(sess->outer, Proto::Kind::Arm, sess->currentEpoch,
                                         sess->s2cPipe.AckValue(), ab);
                        (void)sess->outer.FlushCipher();
                    } else {
                        sess->armPending = true;
                    }
                }
                break;
            case Command::Type::RequestDisarm:
                if (sess && !sess->terminal && sess->armed) {
                    sess->armed = false;
                    if (sess->hasOuter && sess->outer.tls &&
                        sess->outer.tls->State() == Tls::EngineState::Established) {
                        Proto::DisarmBody db{static_cast<uint16_t>(c.disarmReason)};
                        (void)QueueTyped(sess->outer, Proto::Kind::Disarm, sess->currentEpoch,
                                         sess->s2cPipe.AckValue(), db);
                        (void)sess->outer.FlushCipher();
                    }
                }
                break;
            case Command::Type::AppliedS2C:
                if (sess && !sess->terminal) {
                    const uint64_t nextBytes = sess->s2cPipe.rx.AppliedFence().bytes + c.deltaBytes;
                    const Err e = sess->s2cPipe.rx.MarkAppliedBytes(nextBytes);
                    if (Failed(e)) {
                        TerminateSession(ToCloseReason(e), true, false);
                    } else {
                        TrySendApplied();
                    }
                }
                break;
            case Command::Type::InputFenceCaptured:
                SendCapturedInputFence(c.epoch, c.recoveryId, c.fence);
                break;
            case Command::Type::UserExit:
                if (sess && !sess->terminal) {
                    TerminateSession(Proto::CloseReason::UserExit, true, false);
                }
                break;
            case Command::Type::FinishTerminalClose:
                if (sess) {
                    CloseRaw(cfg.socketOps, sess->innerSock);
                    sess->awaitingOwnerClose = false;
                }
                break;
            case Command::Type::InjectOuterDrop:
                if (sess && !sess->terminal) {
                    if (c.holdMs > 0) sess->retryHoldUntilMs = nowMs + c.holdMs;
                    EnterGrace(nowMs);
                }
                break;
            case Command::Type::CancelRetryHold:
                if (sess && !sess->terminal) {
                    sess->retryHoldUntilMs = 0;
                    sess->nextRetryAtMs = nowMs;
                }
                break;
            }
        }
    }

    void PollVerificationResult(uint64_t nowMs) {
        if (!verifyInFlight || !sess || sess->terminal || !sess->hasOuter || !sess->outer.tls) return;
        VerifyOutcome out{};
        {
            std::lock_guard<std::mutex> lk(verifyMu);
            if (!verifyDone.ready) return;
            out = verifyDone;
            verifyDone.ready = false;
        }
        if (out.gen != currentVerifyGen) return; // stale cancelled result
        verifyInFlight = false;
        const bool ok = (out.result == Tls::VerifyResult::Ok);
        if (!sess->outer.tls->CompleteVerification(ok) || !ok) {
            // Certificate / SPKI pin / hostname / expiry failure is ALWAYS fail-closed (never plaintext).
            TerminateSession(Proto::CloseReason::TLSFailure, false, !sess->armed);
            return;
        }
        OnOuterTlsVerified(nowMs);
    }

    void ReactorLoop() {
        while (!stopRequested.load(std::memory_order_acquire)) {
            const uint64_t nowMs = MonotonicNowMs();
            ProcessCommands(nowMs);
            PollVerificationResult(nowMs);
            MatchProvisionalLocals(nowMs);

            std::vector<WSAPOLLFD> fds;
            enum FdKind : uint8_t { Listen = 1, Outer = 2, Inner = 3 };
            std::vector<FdKind> kinds;
            if (listenSock != INVALID_SOCKET) {
                fds.push_back({listenSock, POLLRDNORM, 0});
                kinds.push_back(Listen);
            }
            if (sess && !sess->terminal) {
                if (sess->hasOuter && sess->outer.sock != INVALID_SOCKET) {
                    SHORT ev = sess->outer.connecting ? POLLWRNORM : POLLRDNORM;
                    if (!sess->outer.connecting && sess->outer.HasPendingCipher()) ev |= POLLWRNORM;
                    fds.push_back({sess->outer.sock, ev, 0});
                    kinds.push_back(Outer);
                }
                if (sess->innerSock != INVALID_SOCKET && (sess->created || sess->s2cPipe.writer.HasPending())) {
                    SHORT ev = sess->created ? POLLRDNORM : 0;
                    if (sess->s2cPipe.writer.HasPending()) ev |= POLLWRNORM;
                    if (ev != 0) {
                        fds.push_back({sess->innerSock, ev, 0});
                        kinds.push_back(Inner);
                    }
                }
            }

            if (!fds.empty()) {
                const int pr = ::WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), kPollTimeoutMs);
                if (pr > 0) {
                    const uint64_t ioNow = MonotonicNowMs();
                    for (size_t i = 0; i < fds.size(); ++i) {
                        const SHORT rev = fds[i].revents;
                        if (rev == 0) continue;
                        if (kinds[i] == Listen && (rev & POLLRDNORM)) {
                            sockaddr_in peer{};
                            int peerLen = sizeof(peer);
                            SOCKET cli = ::accept(listenSock, reinterpret_cast<sockaddr*>(&peer), &peerLen);
                            if (cli != INVALID_SOCKET) {
                                if (peer.sin_addr.S_un.S_addr != htonl(INADDR_LOOPBACK) ||
                                    !SetNonBlockingAndNoDelay(cli)) {
                                    CloseRaw(cfg.socketOps, cli);
                                } else {
                                    provisionalLocals.push_back({cli, ntohs(peer.sin_port), ioNow});
                                    MatchProvisionalLocals(ioNow);
                                }
                            }
                        } else if (kinds[i] == Outer && sess && !sess->terminal && sess->hasOuter) {
                            if (sess->outer.connecting) {
                                int soErr = 0;
                                int soLen = sizeof(soErr);
                                if ((rev & (POLLERR | POLLHUP | POLLNVAL)) ||
                                    ::getsockopt(sess->outer.sock, SOL_SOCKET, SO_ERROR,
                                                 reinterpret_cast<char*>(&soErr), &soLen) != 0 ||
                                    soErr != 0) {
                                    EnterGrace(ioNow);
                                } else if (rev & POLLWRNORM) {
                                    sess->outer.connecting = false;
                                    if (!BeginOuterTls()) EnterGrace(ioNow);
                                }
                            } else {
                                if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                                    EnterGrace(ioNow);
                                    continue;
                                }
                                if ((rev & POLLWRNORM) && !sess->outer.FlushCipher()) {
                                    EnterGrace(ioNow);
                                    continue;
                                }
                                if (rev & POLLRDNORM) {
                                    if (!sess->outer.ReadAndDecrypt()) {
                                        EnterGrace(ioNow);
                                        continue;
                                    }
                                    if (sess->outer.tls &&
                                        sess->outer.tls->State() == Tls::EngineState::AwaitingVerification &&
                                        !verifyInFlight) {
                                        DispatchVerification(*sess->outer.tls);
                                    }
                                    if (sess->outer.tls &&
                                        sess->outer.tls->State() == Tls::EngineState::Established) {
                                        Proto::Header hdr{};
                                        ByteView body{};
                                        for (;;) {
                                            const ParseResult mpr = sess->outer.parser.Next(hdr, body);
                                            if (mpr == ParseResult::NeedMore) break;
                                            if (mpr == ParseResult::Error) {
                                                TerminateSession(Proto::CloseReason::ProtocolError, true, false);
                                                break;
                                            }
                                            HandleOuterMessage(hdr, body, ioNow);
                                            if (!sess || sess->terminal || !sess->hasOuter) break;
                                        }
                                    }
                                }
                            }
                        } else if (kinds[i] == Inner && sess && !sess->terminal) {
                            if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                                PumpInner();
                                if (sess && !sess->terminal) {
                                    TerminateSession(Proto::CloseReason::NativeClosed, true, true);
                                }
                            } else {
                                PumpInner();
                            }
                        }
                    }
                }
            } else {
                ::Sleep(kPollTimeoutMs);
            }

            // Periodic maintenance: connect timeouts, grace expiry, backoff retries, heartbeats.
            const uint64_t tickMs = MonotonicNowMs();
            if (sess && !sess->terminal) {
                PumpInner();
                if (sess->episode.Expired(tickMs)) {
                    TerminateSession(Proto::CloseReason::Expired, false, false);
                } else if (sess->hasOuter) {
                    if ((sess->outer.connecting ||
                         (sess->outer.tls && sess->outer.tls->State() != Tls::EngineState::Established)) &&
                        tickMs >= sess->outer.connectDeadlineMs) {
                        if (sess->armed) EnterGrace(tickMs);
                        else TerminateSession(Proto::CloseReason::TLSFailure, false, true);
                    } else if (sess->created && sess->outer.tls &&
                               sess->outer.tls->State() == Tls::EngineState::Established) {
                        if (sess->hb.Lost(tickMs)) {
                            EnterGrace(tickMs);
                        } else if (sess->hb.ShouldPing(tickMs)) {
                            Proto::RecoveryIdBody ping{++sess->lastPingNonce};
                            if (QueueTyped(sess->outer, Proto::Kind::Ping, sess->currentEpoch,
                                           sess->s2cPipe.AckValue(), ping)) {
                                sess->hb.OnPingSent(tickMs);
                            }
                        }
                        if (sess->hasOuter && !sess->terminal) PumpOuterSend(tickMs);
                    }
                } else if (sess->armed && sess->episode.HasEpisode() && !sess->episode.Expired(tickMs)) {
                    const uint64_t readyAt = (std::max)(sess->nextRetryAtMs, sess->retryHoldUntilMs);
                    if (tickMs >= readyAt) {
                        if (!StartOuterConnect(true, tickMs)) {
                            const uint32_t d = sess->backoff.NextDelayMs(sess->episode.RemainingMs(tickMs));
                            sess->nextRetryAtMs = tickMs + d;
                        }
                    }
                }
            }
            UpdateStatus(tickMs);
        }

        // Shutdown cleanup.
        for (auto& pl : provisionalLocals) CloseRaw(cfg.socketOps, pl.sock);
        provisionalLocals.clear();
        if (sess) {
            if (!sess->terminal) TerminateSession(Proto::CloseReason::UserExit, true, true);
            else CloseRaw(cfg.socketOps, sess->innerSock);
            sess.reset();
        }
        CloseRaw(cfg.socketOps, listenSock);
        UpdateStatus(MonotonicNowMs());
        running.store(false, std::memory_order_release);
    }
};

ClientBridge::ClientBridge() : impl_(std::make_unique<Impl>()) {}
ClientBridge::~ClientBridge() { Stop(); }

bool ClientBridge::Start(const ClientBridgeConfig& cfg, const ClientBridgeCallbacks& cb,
                         std::string* errorOut) {
    if (impl_->running.load(std::memory_order_acquire)) {
        if (errorOut) *errorOut = "already running";
        return false;
    }
    if (!EnsureWsaStarted()) {
        if (errorOut) *errorOut = "WSAStartup failed";
        return false;
    }
    if (cfg.tlsPort == 0 || cfg.nativeTargetPort == 0 || cfg.verifyParams.serverName.empty()) {
        if (errorOut) *errorOut = "invalid TLS config";
        return false;
    }
    if (!cfg.verifyParams.allowEmptyPinsForTestsOnly && cfg.verifyParams.pinCount == 0) {
        if (errorOut) *errorOut = "at least one SPKI pin is required";
        return false;
    }
    uint32_t tlsIp = 0;
    if (!ParseIpv4(cfg.tlsHost, tlsIp)) {
        if (errorOut) *errorOut = "invalid IPv4 tlsHost";
        return false;
    }

    SOCKET ls = INVALID_SOCKET;
    {
        BypassGuard g(cfg.socketOps);
        ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    }
    if (ls == INVALID_SOCKET) {
        if (errorOut) *errorOut = "socket() failed";
        return false;
    }
    if (!SetExclusiveAddrUse(ls) || !SetNonBlockingAndNoDelay(ls)) {
        CloseRaw(cfg.socketOps, ls);
        if (errorOut) *errorOut = "exclusive loopback setup failed";
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.S_un.S_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; // private ephemeral loopback port
    if (::bind(ls, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(ls, 8) != 0) {
        CloseRaw(cfg.socketOps, ls);
        if (errorOut) *errorOut = "loopback bind/listen failed";
        return false;
    }
    int len = sizeof(addr);
    if (::getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        CloseRaw(cfg.socketOps, ls);
        if (errorOut) *errorOut = "getsockname failed";
        return false;
    }

    impl_->cfg = cfg;
    bool zeroDigest = true;
    for (uint8_t b : impl_->cfg.buildDigest) if (b != 0) zeroDigest = false;
    if (zeroDigest) DefaultBuildDigest(impl_->cfg.buildDigest);
    impl_->cb = cb;
    impl_->tlsIpNetOrder = tlsIp;
    impl_->listenSock = ls;
    impl_->boundLoopbackPort.store(ntohs(addr.sin_port), std::memory_order_release);
    impl_->stopRequested.store(false, std::memory_order_release);
    impl_->running.store(true, std::memory_order_release);
    impl_->verifyWorker = std::thread([this]() { impl_->VerifierThreadLoop(); });
    impl_->worker = std::thread([this]() { impl_->ReactorLoop(); });
    return true;
}

void ClientBridge::SignalStop() {
    impl_->stopRequested.store(true, std::memory_order_release);
    impl_->verifyCv.notify_all();
}

void ClientBridge::Stop() {
    SignalStop();
    if (impl_->worker.joinable()) impl_->worker.join();
    if (impl_->verifyWorker.joinable()) impl_->verifyWorker.join();
    impl_->boundLoopbackPort.store(0, std::memory_order_release);
}

bool ClientBridge::Running() const { return impl_->running.load(std::memory_order_acquire); }
uint16_t ClientBridge::BoundLoopbackPort() const {
    return impl_->boundLoopbackPort.load(std::memory_order_acquire);
}

void ClientBridge::RegisterExpectedLocalPeer(uint16_t localClientPort) {
    Impl::Command c{};
    c.type = Impl::Command::Type::RegisterLocalPeer;
    c.localPort = localClientPort;
    impl_->PushCommand(c);
}

void ClientBridge::NotifyNativeInnerClosed() {
    Impl::Command c{};
    c.type = Impl::Command::Type::NativeInnerClosed;
    impl_->PushCommand(c);
}

void ClientBridge::RequestArm() {
    Impl::Command c{};
    c.type = Impl::Command::Type::RequestArm;
    impl_->PushCommand(c);
}

void ClientBridge::RequestDisarm(Proto::DisarmReason reason) {
    Impl::Command c{};
    c.type = Impl::Command::Type::RequestDisarm;
    c.disarmReason = reason;
    impl_->PushCommand(c);
}

void ClientBridge::NotifyNativeAppliedS2C(uint64_t deltaBytes) {
    Impl::Command c{};
    c.type = Impl::Command::Type::AppliedS2C;
    c.deltaBytes = deltaBytes;
    impl_->PushCommand(c);
}

void ClientBridge::NotifyInputFenceCaptured(uint32_t epoch, uint64_t recoveryId, Fence c2sFence) {
    Impl::Command c{};
    c.type = Impl::Command::Type::InputFenceCaptured;
    c.epoch = epoch;
    c.recoveryId = recoveryId;
    c.fence = c2sFence;
    impl_->PushCommand(c);
}

void ClientBridge::RequestUserExit() {
    Impl::Command c{};
    c.type = Impl::Command::Type::UserExit;
    impl_->PushCommand(c);
}

void ClientBridge::FinishTerminalClose() {
    Impl::Command c{};
    c.type = Impl::Command::Type::FinishTerminalClose;
    impl_->PushCommand(c);
}

ClientStatusSnapshot ClientBridge::GetStatus() const {
    std::lock_guard<std::mutex> lk(impl_->statusMu);
    return impl_->status;
}

void ClientBridge::InjectOuterDropForTest(uint32_t holdRetryMs) {
    Impl::Command c{};
    c.type = Impl::Command::Type::InjectOuterDrop;
    c.holdMs = holdRetryMs;
    impl_->PushCommand(c);
}

void ClientBridge::CancelRetryHoldForTest() {
    Impl::Command c{};
    c.type = Impl::Command::Type::CancelRetryHold;
    impl_->PushCommand(c);
}

} // namespace Bridge
} // namespace AutoReconnect
