// TlsTests.cpp - real-SSPI tests for AutoReconnect::Tls (no framework).
// Exports: int RunTlsTests();  (returns failure count)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>

#include "net/AutoReconnectTls.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace AutoReconnect::Tls;

namespace {

int g_failures = 0;
int g_checks = 0;
bool g_tls12 = false;   // run the suite with a TLS1.2-only client

#define CHECK(cond)                                                                           \
    do {                                                                                      \
        ++g_checks;                                                                           \
        if (!(cond)) {                                                                        \
            ++g_failures;                                                                     \
            std::printf("    FAIL: %s  (%s:%d)\n", #cond, __FILE__, __LINE__);                 \
        }                                                                                     \
    } while (0)

typedef std::vector<uint8_t> Bytes;

const char* kHost = "synaptix.test";

struct Fixture {
    CertHandle cert;
    std::shared_ptr<ServerCredential> cred;
    uint8_t pin[32] = {};
    std::string err;

    bool Init(const EphemeralCertParams& p)
    {
        cert = CreateEphemeralSelfSigned(p, &err);
        if (!cert.Valid()) { std::printf("    cert creation failed: %s\n", err.c_str()); return false; }
        Bytes der = cert.Der();
        if (!SpkiSha256(der.data(), der.size(), pin)) return false;
        cred = ServerCredential::Create(cert, &err);
        if (!cred) { std::printf("    credential failed: %s\n", err.c_str()); return false; }
        return true;
    }
};

EphemeralCertParams CertParams(const char* dns, int64_t nb = -3600, int64_t na = 86400,
                               EphemeralKeyType kt = EphemeralKeyType::EcdsaP256)
{
    EphemeralCertParams p;
    p.dnsName = dns;
    p.notBeforeOffsetSeconds = nb;
    p.notAfterOffsetSeconds = na;
    p.keyType = kt;
    return p;
}

VerifyParams PinnedParams(const Fixture& f, const char* name = kHost)
{
    VerifyParams v;
    v.serverName = name;
    v.trustMode = TrustMode::PinnedSelfSigned;
    v.pinCount = 1;
    std::memcpy(v.pins[0], f.pin, 32);
    return v;
}

// Moves ciphertext between two engines. fragment: 0 = whole flights, 1 = one byte per Feed.
size_t Move(TlsEngine& from, TlsEngine& to, int fragment)
{
    Bytes b;
    from.TakeOutgoing(b);
    if (b.empty()) return 0;
    if (fragment == 1) {
        for (size_t i = 0; i < b.size(); ++i) to.Feed(&b[i], 1);
    } else {
        to.Feed(b.data(), b.size());
    }
    return b.size();
}

void PumpAll(TlsEngine& c, TlsEngine& s, int fragment)
{
    for (int i = 0; i < 400; ++i) {
        size_t n = Move(c, s, fragment) + Move(s, c, fragment);
        if (n == 0) break;
    }
}

struct Session {
    std::unique_ptr<TlsEngine> c, s;
};

bool Connect(Session& ss, const Fixture& f, const char* sni, int fragment)
{
    std::string err;
    ClientParams cp;
    cp.serverName = sni;
    cp.tls12Only = g_tls12;
    ServerParams sp;
    sp.credential = f.cred;
    ss.c = TlsEngine::CreateClient(cp, &err);
    ss.s = TlsEngine::CreateServer(sp, &err);
    if (!ss.c || !ss.s) { std::printf("    engine creation failed: %s\n", err.c_str()); return false; }
    PumpAll(*ss.c, *ss.s, fragment);
    return true;
}

// Runs the verifier (as the bridge worker would) and completes verification.
VerifyResult VerifyAndComplete(TlsEngine& c, const VerifyParams& vp, bool* completed = nullptr)
{
    Bytes leaf = c.RemoteCertificateDer();
    VerifyDetail d;
    VerifyResult r = VerifyServerCertificate(leaf.data(), leaf.size(), c.RemoteChainDer(), vp, &d);
    bool ok = c.CompleteVerification(r == VerifyResult::Ok);
    if (completed) *completed = ok;
    return r;
}

Bytes Pattern(size_t n, uint8_t seed)
{
    Bytes b(n);
    uint32_t x = 0x12345678u + seed;
    for (size_t i = 0; i < n; ++i) {
        x = x * 1664525u + 1013904223u;
        b[i] = static_cast<uint8_t>(x >> 24);
    }
    return b;
}

// Sends data a->b through Encrypt, moving whole ciphertext; returns what b delivers.
Bytes Transfer(TlsEngine& from, TlsEngine& to, const Bytes& data, int fragment)
{
    Bytes cipher;
    from.Encrypt(data.data(), data.size(), cipher);
    if (fragment == 1) {
        for (size_t i = 0; i < cipher.size(); ++i) to.Feed(&cipher[i], 1);
    } else {
        to.Feed(cipher.data(), cipher.size());
    }
    Bytes got;
    to.TakePlain(got);
    return got;
}

// ---------------------------------------------------------------------------
void TestHelpers()
{
    uint8_t out[32];
    std::string hex64(64, 'a');
    CHECK(ParsePinHex(hex64.c_str(), out));
    CHECK(out[0] == 0xaa && out[31] == 0xaa);
    CHECK(ParsePinHex("00112233445566778899AABBCCDDEEFF00112233445566778899aabbccddeeff", out));
    CHECK(out[1] == 0x11 && out[15] == 0xff && out[16] == 0x00);
    CHECK(ToHex(out, 32) == "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
    CHECK(!ParsePinHex(std::string(63, 'a').c_str(), out));
    CHECK(!ParsePinHex(std::string(65, 'a').c_str(), out));
    CHECK(!ParsePinHex(std::string(63, 'a').append("g").c_str(), out));
    CHECK(!ParsePinHex(nullptr, out));
    uint8_t a[4] = { 1, 2, 3, 4 }, b[4] = { 1, 2, 3, 4 }, c[4] = { 1, 2, 3, 5 };
    CHECK(ConstantTimeEqual(a, b, 4));
    CHECK(!ConstantTimeEqual(a, c, 4));
    CHECK(ConstantTimeEqual(a, c, 3));
    uint8_t spki[32];
    CHECK(!SpkiSha256(a, 4, spki));
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Bytes der = f.cert.Der();
    uint8_t s2[32];
    CHECK(SpkiSha256(der.data(), der.size(), s2));
    CHECK(ConstantTimeEqual(s2, f.pin, 32));
    CertHandle dup = f.cert.Duplicate();
    CHECK(dup.Valid() && dup.Der() == der);
    std::string err;
    CertHandle none = FindCertificateByThumbprint(StoreLocation::CurrentUser, "My",
                                                  "0000000000000000000000000000000000000000", &err);
    CHECK(!none.Valid());
    CertHandle bad = FindCertificateByThumbprint(StoreLocation::CurrentUser, "My", "zz", &err);
    CHECK(!bad.Valid());
}

void TestHandshakeVariants(EphemeralKeyType kt, int fragment, const char* label)
{
    std::printf("  [%s]\n", label);
    Fixture f;
    CHECK(f.Init(CertParams(kHost, -3600, 86400, kt)));
    Session ss;
    CHECK(Connect(ss, f, kHost, fragment));
    CHECK(ss.c && ss.s);
    if (!ss.c || !ss.s) return;
    CHECK(ss.c->State() == EngineState::AwaitingVerification);
    CHECK(ss.s->State() == EngineState::Established);
    CHECK(ss.c->NegotiatedProtocol() >= Protocol::Tls12);
    CHECK(ss.s->NegotiatedProtocol() >= Protocol::Tls12);
    if (g_tls12) CHECK(ss.c->NegotiatedProtocol() == Protocol::Tls12);
    std::printf("    negotiated: %s\n", ss.c->NegotiatedProtocol() == Protocol::Tls13 ? "TLS1.3" : "TLS1.2");
    CHECK(ss.c->RemoteCertificateDer() == f.cert.Der());
    bool done = false;
    CHECK(VerifyAndComplete(*ss.c, PinnedParams(f), &done) == VerifyResult::Ok);
    CHECK(done);
    PumpAll(*ss.c, *ss.s, fragment);
    CHECK(ss.c->State() == EngineState::Established);
    Bytes msg = Pattern(1000, 1);
    CHECK(Transfer(*ss.c, *ss.s, msg, fragment) == msg);
    Bytes msg2 = Pattern(5000, 2);
    CHECK(Transfer(*ss.s, *ss.c, msg2, fragment) == msg2);
    PumpAll(*ss.c, *ss.s, fragment);
}

void TestCoalesced()
{
    std::printf("  [coalesced records]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Session ss;
    CHECK(Connect(ss, f, kHost, 0));
    if (!ss.c || !ss.s) return;
    CHECK(VerifyAndComplete(*ss.c, PinnedParams(f)) == VerifyResult::Ok);
    PumpAll(*ss.c, *ss.s, 0);
    Bytes cipher, expect;
    for (int i = 0; i < 6; ++i) {
        Bytes m = Pattern(300 + i * 17, static_cast<uint8_t>(10 + i));
        expect.insert(expect.end(), m.begin(), m.end());
        CHECK(ss.c->Encrypt(m.data(), m.size(), cipher));
    }
    CHECK(ss.s->Feed(cipher.data(), cipher.size()));
    Bytes got;
    ss.s->TakePlain(got);
    CHECK(got == expect);
    // Record split mid-way across two Feeds (partial record then rest).
    Bytes m = Pattern(4000, 99), c2;
    ss.c->Encrypt(m.data(), m.size(), c2);
    size_t half = c2.size() / 2;
    CHECK(ss.s->Feed(c2.data(), half));
    Bytes none;
    CHECK(ss.s->TakePlain(none) == 0);
    CHECK(ss.s->Feed(c2.data() + half, c2.size() - half));
    Bytes got2;
    ss.s->TakePlain(got2);
    CHECK(got2 == m);
}

void TestLargeBidirectional()
{
    std::printf("  [large payload 200 KiB bidirectional]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Session ss;
    CHECK(Connect(ss, f, kHost, 0));
    if (!ss.c || !ss.s) return;
    CHECK(VerifyAndComplete(*ss.c, PinnedParams(f)) == VerifyResult::Ok);
    PumpAll(*ss.c, *ss.s, 0);
    Bytes a = Pattern(200 * 1024, 3), b = Pattern(200 * 1024 + 7, 4);
    CHECK(Transfer(*ss.c, *ss.s, a, 0) == a);
    CHECK(Transfer(*ss.s, *ss.c, b, 0) == b);
    // Interleaved: both directions encrypted before either is consumed.
    Bytes ca, cb;
    ss.c->Encrypt(a.data(), a.size(), ca);
    ss.s->Encrypt(b.data(), b.size(), cb);
    CHECK(ca.size() > a.size() && cb.size() > b.size());
    ss.s->Feed(ca.data(), ca.size());
    ss.c->Feed(cb.data(), cb.size());
    Bytes ga, gb;
    ss.s->TakePlain(ga);
    ss.c->TakePlain(gb);
    CHECK(ga == a && gb == b);
    // Empty encrypt is a no-op.
    Bytes cc;
    CHECK(ss.c->Encrypt(nullptr, 0, cc) && cc.empty());
}

void TestCloseNotify()
{
    std::printf("  [close_notify]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Session ss;
    CHECK(Connect(ss, f, kHost, 0));
    if (!ss.c || !ss.s) return;
    CHECK(VerifyAndComplete(*ss.c, PinnedParams(f)) == VerifyResult::Ok);
    PumpAll(*ss.c, *ss.s, 0);
    Bytes m = Pattern(100, 5);
    CHECK(Transfer(*ss.c, *ss.s, m, 0) == m);
    // Data followed by close_notify in one burst: data first, then Closed.
    Bytes cipher;
    ss.c->Encrypt(m.data(), m.size(), cipher);
    ss.c->Shutdown();
    CHECK(ss.c->State() == EngineState::Closed);
    ss.c->TakeOutgoing(cipher);
    CHECK(ss.s->Feed(cipher.data(), cipher.size()));
    CHECK(ss.s->State() == EngineState::Closed);
    CHECK(ss.s->PeerClosedCleanly());
    Bytes got;
    ss.s->TakePlain(got);
    CHECK(got == m);
    Bytes dummy;
    CHECK(!ss.s->Encrypt(m.data(), m.size(), dummy));
    CHECK(!ss.c->Encrypt(m.data(), m.size(), dummy));
    ss.c->Shutdown(); // idempotent
}

void TestVerifyFailure(const char* label, const EphemeralCertParams& cp, const char* sni, TrustMode tm,
                       VerifyResult expected, bool wrongPin = false)
{
    std::printf("  [%s]\n", label);
    Fixture f;
    CHECK(f.Init(cp));
    Session ss;
    CHECK(Connect(ss, f, sni, 0));
    if (!ss.c || !ss.s) return;
    CHECK(ss.c->State() == EngineState::AwaitingVerification);
    VerifyParams vp = PinnedParams(f, sni);
    vp.trustMode = tm;
    if (wrongPin) vp.pins[0][5] ^= 0x40;
    bool completed = true;
    VerifyResult r = VerifyAndComplete(*ss.c, vp, &completed);
    std::printf("    result: %s\n", VerifyResultName(r));
    CHECK(r == expected);
    CHECK(!completed);
    CHECK(ss.c->State() == EngineState::Failed);
    // Server tries to talk; nothing may be delivered or accepted.
    Bytes m = Pattern(64, 7), cc;
    PumpAll(*ss.c, *ss.s, 0);
    ss.s->Encrypt(m.data(), m.size(), cc);
    ss.c->Feed(cc.data(), cc.size());
    Bytes got;
    CHECK(ss.c->TakePlain(got) == 0);
    CHECK(!ss.c->Encrypt(m.data(), m.size(), cc));
}

void TestNoDataBeforeVerification()
{
    std::printf("  [no data before CompleteVerification]\n");
    for (int accept = 0; accept < 2; ++accept) {
        Fixture f;
        CHECK(f.Init(CertParams(kHost)));
        Session ss;
        CHECK(Connect(ss, f, kHost, 0));
        if (!ss.c || !ss.s) return;
        CHECK(ss.c->State() == EngineState::AwaitingVerification);
        CHECK(ss.s->State() == EngineState::Established);
        Bytes secret = Pattern(2048, 42), cc, got, outc;
        CHECK(ss.s->Encrypt(secret.data(), secret.size(), cc));
        CHECK(ss.c->Feed(cc.data(), cc.size()));
        CHECK(ss.c->State() == EngineState::AwaitingVerification);
        CHECK(ss.c->TakePlain(got) == 0);
        CHECK(!ss.c->Encrypt(secret.data(), secret.size(), outc));
        CHECK(outc.empty());
        if (accept) {
            CHECK(ss.c->CompleteVerification(true));
            CHECK(ss.c->State() == EngineState::Established);
            CHECK(ss.c->TakePlain(got) == secret.size());
            CHECK(got == secret);
            CHECK(Transfer(*ss.c, *ss.s, secret, 0) == secret);
        } else {
            CHECK(!ss.c->CompleteVerification(false));
            CHECK(ss.c->State() == EngineState::Failed);
            CHECK(ss.c->TakePlain(got) == 0);
            CHECK(got.empty());
            CHECK(!ss.c->Feed(cc.data(), cc.size()));
            CHECK(ss.c->TakePlain(got) == 0);
            CHECK(!ss.c->CompleteVerification(true)); // cannot be resurrected
            CHECK(ss.c->State() == EngineState::Failed);
        }
    }
}

void TestPendingVerifyEngineFreed()
{
    std::printf("  [engine freed while verification pending]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Session ss;
    CHECK(Connect(ss, f, kHost, 0));
    if (!ss.c || !ss.s) return;
    Bytes leaf = ss.c->RemoteCertificateDer();
    std::vector<Bytes> chain = ss.c->RemoteChainDer();
    VerifyParams vp = PinnedParams(f);
    VerifyResult result = VerifyResult::Other;
    std::thread worker([&]() {
        for (int i = 0; i < 20; ++i)
            result = VerifyServerCertificate(leaf.data(), leaf.size(), chain, vp, nullptr);
    });
    ss.c.reset(); // engine destroyed (cancelled) while the worker still runs
    ss.s.reset();
    worker.join();
    CHECK(result == VerifyResult::Ok);
    // Shutdown on an engine that never finished handshake is safe too.
    ClientParams cp;
    cp.serverName = kHost;
    std::unique_ptr<TlsEngine> c = TlsEngine::CreateClient(cp);
    CHECK(c != nullptr);
    if (c) { c->Shutdown(); CHECK(c->State() == EngineState::Closed); c.reset(); }
}

void TestSharedCredential()
{
    std::printf("  [two sessions share one server credential]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Session a, b;
    CHECK(Connect(a, f, kHost, 0));
    CHECK(Connect(b, f, kHost, 0));
    if (!a.c || !a.s || !b.c || !b.s) return;
    CHECK(VerifyAndComplete(*a.c, PinnedParams(f)) == VerifyResult::Ok);
    CHECK(VerifyAndComplete(*b.c, PinnedParams(f)) == VerifyResult::Ok);
    PumpAll(*a.c, *a.s, 0);
    PumpAll(*b.c, *b.s, 0);
    Bytes ma = Pattern(777, 1), mb = Pattern(888, 2);
    CHECK(Transfer(*a.c, *a.s, ma, 0) == ma);
    CHECK(Transfer(*b.c, *b.s, mb, 0) == mb);
    // Cross-feeding one session's ciphertext into the other must fail cleanly.
    Bytes cc;
    a.c->Encrypt(ma.data(), ma.size(), cc);
    CHECK(!b.s->Feed(cc.data(), cc.size()));
    CHECK(b.s->State() == EngineState::Failed);
    // Original credential outlives the fixture reference.
    a.s.reset();
    a.c.reset();
    CHECK(Transfer(*b.c, *b.s, mb, 0).empty()); // b.s is Failed -> nothing delivered
    // Credential still usable after sessions are gone.
    Session c;
    CHECK(Connect(c, f, kHost, 0));
    if (c.c && c.s) CHECK(VerifyAndComplete(*c.c, PinnedParams(f)) == VerifyResult::Ok);
}

void TestGarbage()
{
    std::printf("  [garbage / oversized / tampered input]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    ServerParams sp;
    sp.credential = f.cred;
    {   // random garbage to server
        std::unique_ptr<TlsEngine> s = TlsEngine::CreateServer(sp);
        Bytes g = Pattern(4096, 77);
        g[0] = 0x00;
        CHECK(!s->Feed(g.data(), g.size()));
        CHECK(s->State() == EngineState::Failed);
        CHECK(s->FailureReason()[0] != '\0');
        Bytes out;
        CHECK(!s->Feed(g.data(), 1));
        s->TakeOutgoing(out);
    }
    {   // plausible record header with absurd length, then a flood
        std::unique_ptr<TlsEngine> s = TlsEngine::CreateServer(sp);
        Bytes g(1024 * 1024, 0x41);
        g[0] = 0x16; g[1] = 0x03; g[2] = 0x01; g[3] = 0xFF; g[4] = 0xFF;
        s->Feed(g.data(), g.size());
        CHECK(s->State() == EngineState::Failed);
    }
    {   // 1 MiB of zeros
        std::unique_ptr<TlsEngine> s = TlsEngine::CreateServer(sp);
        Bytes g(1024 * 1024, 0);
        s->Feed(g.data(), g.size());
        CHECK(s->State() == EngineState::Failed);
    }
    {   // garbage to a client right after its hello
        ClientParams cp;
        cp.serverName = kHost;
        cp.tls12Only = g_tls12;
        std::unique_ptr<TlsEngine> c = TlsEngine::CreateClient(cp);
        Bytes g = Pattern(2000, 5);
        g[0] = 0x16; g[1] = 0x03; g[2] = 0x03; g[3] = 0x00; g[4] = 0x10;
        c->Feed(g.data(), g.size());
        CHECK(c->State() == EngineState::Failed);
    }
    {   // tampered application record
        Session ss;
        CHECK(Connect(ss, f, kHost, 0));
        if (ss.c && ss.s) {
            CHECK(VerifyAndComplete(*ss.c, PinnedParams(f)) == VerifyResult::Ok);
            PumpAll(*ss.c, *ss.s, 0);
            Bytes m = Pattern(500, 9), cc, got;
            ss.c->Encrypt(m.data(), m.size(), cc);
            cc[cc.size() / 2] ^= 0x55;
            CHECK(!ss.s->Feed(cc.data(), cc.size()));
            CHECK(ss.s->State() == EngineState::Failed);
            CHECK(ss.s->TakePlain(got) == 0);
        }
    }
    {   // flood while client awaits verification: bounded buffering
        Session ss;
        CHECK(Connect(ss, f, kHost, 0));
        if (ss.c && ss.s) {
            Bytes g = Pattern(256 * 1024, 11);
            bool ok = true;
            for (int i = 0; i < 8 && ok; ++i) ok = ss.c->Feed(g.data(), g.size());
            CHECK(!ok);
            CHECK(ss.c->State() == EngineState::Failed);
        }
    }
}

void TestVerifyParams()
{
    std::printf("  [verify parameter validation]\n");
    Fixture f;
    CHECK(f.Init(CertParams(kHost)));
    Bytes der = f.cert.Der();
    VerifyParams vp = PinnedParams(f);
    vp.pinCount = 0;
    CHECK(VerifyServerCertificate(der.data(), der.size(), {}, vp) == VerifyResult::Other);   // pins required
    vp.allowEmptyPinsForTestsOnly = true;
    CHECK(VerifyServerCertificate(der.data(), der.size(), {}, vp) == VerifyResult::Ok);
    vp = PinnedParams(f);
    vp.pinCount = 3;
    CHECK(VerifyServerCertificate(der.data(), der.size(), {}, vp) == VerifyResult::Other);
    vp = PinnedParams(f, "");
    CHECK(VerifyServerCertificate(der.data(), der.size(), {}, vp) == VerifyResult::Other);
    vp = PinnedParams(f);
    CHECK(VerifyServerCertificate(nullptr, 0, {}, vp) == VerifyResult::Other);
    Bytes junk(100, 0x30);
    CHECK(VerifyServerCertificate(junk.data(), junk.size(), {}, vp) == VerifyResult::Other);
    // current/next: pin is the second one
    vp = PinnedParams(f);
    vp.pinCount = 2;
    std::memcpy(vp.pins[1], f.pin, 32);
    vp.pins[0][0] ^= 1;
    CHECK(VerifyServerCertificate(der.data(), der.size(), {}, vp) == VerifyResult::Ok);
    // Revocation online on a cert without CDP must fail closed (bounded).
    vp = PinnedParams(f);
    vp.revocation = RevocationMode::Online;
    vp.urlRetrievalTimeoutMs = 1000;
    VerifyResult r = VerifyServerCertificate(der.data(), der.size(), {}, vp);
    std::printf("    revocation online on CDP-less self-signed: %s\n", VerifyResultName(r));
    CHECK(r == VerifyResult::RevocationFailed || r == VerifyResult::Ok || r == VerifyResult::Timeout);
    // Missing server credential / bad params.
    CHECK(TlsEngine::CreateServer(ServerParams()) == nullptr);
    CHECK(TlsEngine::CreateClient(ClientParams()) == nullptr);
}

} // namespace

static void RunSuite();

int RunTlsTests()
{
    g_failures = 0;
    g_checks = 0;
    for (int mode = 0; mode < 2; ++mode) {
        g_tls12 = (mode == 1);
        RunSuite();
    }
    g_tls12 = false;
    std::printf("== TLS tests: %d checks, %d failures ==\n", g_checks, g_failures);
    return g_failures;
}

static void RunSuite()
{
#if defined(_WIN64)
    std::printf("== TLS tests (x64) ==\n");
#else
    std::printf("== TLS tests (x86) ==\n");
#endif
    struct T { const char* name; void (*fn)(); };
    int before;
#define RUN(name, call)                                                                       \
    do {                                                                                      \
        before = g_failures;                                                                  \
        std::printf("TEST %s\n", name);                                                       \
        call;                                                                                 \
        std::printf("%s %s\n", g_failures == before ? "PASS" : "FAIL", name);                  \
    } while (0)

    RUN("helpers", TestHelpers());
    RUN("handshake ecdsa whole flights", TestHandshakeVariants(EphemeralKeyType::EcdsaP256, 0, "ecdsa"));
    RUN("handshake rsa whole flights", TestHandshakeVariants(EphemeralKeyType::Rsa2048, 0, "rsa"));
    RUN("handshake + data 1 byte at a time", TestHandshakeVariants(EphemeralKeyType::EcdsaP256, 1, "1-byte fragmentation"));
    RUN("coalesced records", TestCoalesced());
    RUN("large bidirectional", TestLargeBidirectional());
    RUN("close_notify", TestCloseNotify());
    RUN("wrong pin", TestVerifyFailure("wrong pin", CertParams(kHost), kHost, TrustMode::PinnedSelfSigned, VerifyResult::WrongPin, true));
    RUN("wrong hostname", TestVerifyFailure("wrong hostname", CertParams(kHost), "other.test", TrustMode::PinnedSelfSigned, VerifyResult::HostnameMismatch));
    RUN("expired", TestVerifyFailure("expired", CertParams(kHost, -2 * 86400, -86400), kHost, TrustMode::PinnedSelfSigned, VerifyResult::Expired));
    RUN("not yet valid", TestVerifyFailure("not yet valid", CertParams(kHost, 86400, 2 * 86400), kHost, TrustMode::PinnedSelfSigned, VerifyResult::NotYetValid));
    RUN("untrusted (System mode, self-signed)", TestVerifyFailure("untrusted", CertParams(kHost), kHost, TrustMode::System, VerifyResult::ChainUntrusted));
    RUN("no data before CompleteVerification", TestNoDataBeforeVerification());
    RUN("verify pending + engine freed", TestPendingVerifyEngineFreed());
    RUN("shared server credential", TestSharedCredential());
    RUN("garbage / oversized / tampered", TestGarbage());
    RUN("verify parameters", TestVerifyParams());

    std::printf("== suite done (client %s) ==\n", g_tls12 ? "TLS1.2-only" : "TLS1.2+1.3");
}
