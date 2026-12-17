// Golden-fixture tests for src/shared/protocol/AutoReconnectProtocol.h (protocol_contract.md).
#include "TestSuites.h"
#include "protocol/AutoReconnectProtocol.h"

#include <cstdio>
#include <vector>

using namespace AutoReconnectProtocol;

namespace {
int g_fail = 0;
#define CHECK(cond) do { if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

std::vector<uint8_t> Env(Kind k, const std::vector<uint8_t>& body, uint32_t epoch = 0, uint64_t seq = 0, uint64_t ack = 0) {
    std::vector<uint8_t> out(HeaderSize + body.size());
    const size_t n = EncodeEnvelope(k, epoch, seq, ack, body.data(), body.size(), out.data(), out.size());
    out.resize(n);
    return out;
}
} // namespace

int RunProtocolTests() {
    g_fail = 0;

    // --- header golden bytes ---
    {
        Header h; h.kind = 9; h.bodyLength = 123; h.connectionEpoch = 4; h.sequence = 5; h.acknowledge = 6;
        uint8_t raw[HeaderSize]; EncodeHeader(h, raw);
        const uint8_t golden[HeaderSize] = {
            'A','T','C','R', 1,0, 9, 0, 123,0,0,0, 4,0,0,0, 5,0,0,0,0,0,0,0, 6,0,0,0,0,0,0,0 };
        CHECK(std::memcmp(raw, golden, HeaderSize) == 0);
        Header d; CHECK(!DecodeHeader(raw, HeaderSize, d) || d.kind == 9); // Data body 123 within range -> ok
        CHECK(DecodeHeader(raw, HeaderSize, d));
        CHECK(d.sequence == 5 && d.acknowledge == 6 && d.connectionEpoch == 4 && d.bodyLength == 123);
    }

    // --- header rejection rules ---
    {
        Header h; h.kind = 9; h.bodyLength = 10; uint8_t raw[HeaderSize]; Header d;
        EncodeHeader(h, raw); CHECK(DecodeHeader(raw, HeaderSize, d));
        EncodeHeader(h, raw); raw[0] ^= 1; CHECK(!DecodeHeader(raw, HeaderSize, d));        // magic
        EncodeHeader(h, raw); raw[4] = 2; CHECK(!DecodeHeader(raw, HeaderSize, d));         // version
        EncodeHeader(h, raw); raw[6] = 0; CHECK(!DecodeHeader(raw, HeaderSize, d));         // kind 0
        EncodeHeader(h, raw); raw[6] = 25; CHECK(!DecodeHeader(raw, HeaderSize, d));        // kind 25
        EncodeHeader(h, raw); raw[7] = 1; CHECK(!DecodeHeader(raw, HeaderSize, d));         // flags
        Header big = h; big.bodyLength = 65536; EncodeHeader(big, raw); CHECK(!DecodeHeader(raw, HeaderSize, d)); // 65536
        Header ok = h; ok.bodyLength = 65535; EncodeHeader(ok, raw); CHECK(DecodeHeader(raw, HeaderSize, d));
        Header fixedBad; fixedBad.kind = static_cast<uint8_t>(Kind::Ack); fixedBad.bodyLength = 1;
        EncodeHeader(fixedBad, raw); CHECK(!DecodeHeader(raw, HeaderSize, d));              // Ack must be empty
        CHECK(!DecodeHeader(raw, HeaderSize - 1, d));                                       // short
    }

    // --- every fixed body size (matches the python model table) ---
    {
        const struct { Kind k; int size; } sizes[] = {
            {Kind::Create,36},{Kind::Created,60},{Kind::Arm,4},{Kind::Armed,52},{Kind::ResumeHello,36},
            {Kind::Challenge,36},{Kind::ResumeProof,80},{Kind::Resumed,28},{Kind::Ack,0},{Kind::InputFence,24},
            {Kind::OutputFence,32},{Kind::Applied,24},{Kind::Ready,8},{Kind::ReadyAck,8},{Kind::Open,8},
            {Kind::OpenAck,8},{Kind::Commit,8},{Kind::CommitObserved,8},{Kind::Ping,8},{Kind::Pong,8},
            {Kind::Close,4},{Kind::State,16},{Kind::Disarm,4}};
        for (const auto& s : sizes) CHECK(FixedBodySize(s.k) == s.size);
        CHECK(FixedBodySize(Kind::Data) == -1);
    }

    // --- body round trips + golden offsets ---
    {
        uint8_t buf[128];
        CreateBody c; for (int i = 0; i < 32; ++i) c.buildDigest[i] = uint8_t(i); c.nativePort = 27780; c.capabilities = CapabilitiesV1;
        size_t n = Encode(c, buf, sizeof buf); CHECK(n == 36);
        CHECK(buf[32] == 0x84 && buf[33] == 0x6C && buf[34] == 3 && buf[35] == 0); // 27780 = 0x6C84 LE
        CreateBody c2; CHECK(Decode(buf, n, c2) && c2.nativePort == 27780 && c2.capabilities == 3 && c2.buildDigest[31] == 31);
        CHECK(!Decode(buf, n - 1, c2));

        CreatedBody cr; cr.graceMs = 30000; cr.maxRecord = 65535; cr.journalBudget = 1u << 24; cr.secret[0] = 0xAA; cr.sessionId[15] = 0xBB;
        n = Encode(cr, buf, sizeof buf); CHECK(n == 60);
        CHECK(buf[15] == 0xBB && buf[16] == 0xAA && buf[48] == 0x30 && buf[49] == 0x75 && buf[52] == 0xFF && buf[53] == 0xFF);
        CreatedBody cr2; CHECK(Decode(buf, n, cr2) && cr2.graceMs == 30000 && cr2.journalBudget == (1u << 24));

        ArmBody a; n = Encode(a, buf, sizeof buf); CHECK(n == 4 && buf[0] == 1 && buf[1] == 0);
        ArmBody a2; CHECK(Decode(buf, n, a2));
        buf[2] = 1; CHECK(!Decode(buf, 4, a2));            // reserved non-zero
        buf[2] = 0; buf[0] = 0; CHECK(!Decode(buf, 4, a2)); // nativeWorldResultSeen must be 1

        ArmedBody ar; ar.graceMs = 45000; n = Encode(ar, buf, sizeof buf); CHECK(n == 52);
        ArmedBody ar2; CHECK(Decode(buf, n, ar2) && ar2.graceMs == 45000);

        ResumeHelloBody rh; rh.expectedEpoch = 7; rh.attemptId[0] = 9; n = Encode(rh, buf, sizeof buf); CHECK(n == 36 && buf[32] == 7);
        ResumeHelloBody rh2; CHECK(Decode(buf, n, rh2) && rh2.expectedEpoch == 7 && rh2.attemptId[0] == 9);

        ChallengeBody ch; ch.remainingMs = 5000; n = Encode(ch, buf, sizeof buf); CHECK(n == 36);
        ChallengeBody ch2; CHECK(Decode(buf, n, ch2) && ch2.remainingMs == 5000);

        ResumeProofBody rp; rp.nonce[0] = 1; rp.secret[0] = 2; rp.attemptId[0] = 3; n = Encode(rp, buf, sizeof buf);
        CHECK(n == 80 && buf[0] == 1 && buf[32] == 2 && buf[64] == 3);
        ResumeProofBody rp2; CHECK(Decode(buf, n, rp2) && rp2.attemptId[0] == 3);

        ResumedBody rs; rs.recoveryId = 0x0102030405060708ull; rs.remainingMs = 1234; rs.serverDeliveredC2S = 11; rs.serverNextS2C = 22;
        n = Encode(rs, buf, sizeof buf); CHECK(n == 28 && buf[0] == 8 && buf[7] == 1 && buf[8] == 0xD2 && buf[12] == 11 && buf[20] == 22);
        ResumedBody rs2; CHECK(Decode(buf, n, rs2) && rs2.recoveryId == 0x0102030405060708ull && rs2.serverNextS2C == 22);

        InputFenceBody f1; f1.recoveryId = 1; f1.c2sLastRecord = 2; f1.c2sLastByte = 3; n = Encode(f1, buf, sizeof buf);
        CHECK(n == 24 && buf[0] == 1 && buf[8] == 2 && buf[16] == 3);
        InputFenceBody f1b; CHECK(Decode(buf, n, f1b) && f1b.c2sLastByte == 3);

        OutputFenceBody f2; f2.recoveryId = 1; f2.s2cLastRecord = 2; f2.s2cLastByte = 3; f2.c2sAppliedRecord = 4; n = Encode(f2, buf, sizeof buf);
        CHECK(n == 32 && buf[24] == 4);
        OutputFenceBody f2b; CHECK(Decode(buf, n, f2b) && f2b.c2sAppliedRecord == 4);

        AppliedBody ap; ap.recoveryId = 1; ap.s2cAppliedRecord = 2; ap.c2sFenceRecord = 3; n = Encode(ap, buf, sizeof buf);
        CHECK(n == 24 && buf[16] == 3);
        AppliedBody ap2; CHECK(Decode(buf, n, ap2) && ap2.s2cAppliedRecord == 2);

        RecoveryIdBody ri; ri.value = ~0ull; n = Encode(ri, buf, sizeof buf); CHECK(n == 8);
        RecoveryIdBody ri2; CHECK(Decode(buf, n, ri2) && ri2.value == ~0ull);

        CloseBody cl; cl.reason = static_cast<uint16_t>(CloseReason::StaleEpoch); n = Encode(cl, buf, sizeof buf);
        CHECK(n == 4 && buf[0] == 11 && buf[2] == 0);
        CloseBody cl2; CHECK(Decode(buf, n, cl2) && cl2.reason == 11);
        buf[0] = 13; CHECK(!Decode(buf, 4, cl2));            // unknown reason
        buf[0] = 0; buf[3] = 1; CHECK(!Decode(buf, 4, cl2)); // reserved

        StateBody st; st.recoveryId = 9; st.phase = static_cast<uint8_t>(Phase::CatchingUp); st.remainingMs = 777; n = Encode(st, buf, sizeof buf);
        CHECK(n == 16 && buf[8] == 4 && buf[9] == 0 && buf[12] == 0x09 && buf[13] == 0x03);
        StateBody st2; CHECK(Decode(buf, n, st2) && st2.phase == 4 && st2.remainingMs == 777);
        buf[8] = 7; CHECK(!Decode(buf, 16, st2));            // unknown phase

        DisarmBody di; di.reason = static_cast<uint16_t>(DisarmReason::CharacterChanged); n = Encode(di, buf, sizeof buf);
        CHECK(n == 4 && buf[0] == 2);
        DisarmBody di2; CHECK(Decode(buf, n, di2) && di2.reason == 2);
        buf[0] = 3; CHECK(!Decode(buf, 4, di2));             // only 0..2 legal for Disarm
    }

    // --- envelope helpers: buffer too small / oversize ---
    {
        uint8_t tiny[8]; CHECK(EncodeEnvelope(Kind::Ack, 0, 0, 0, nullptr, 0, tiny, sizeof tiny) == 0);
        uint8_t out[HeaderSize]; CHECK(EncodeEnvelope(Kind::Ack, 1, 0, 5, nullptr, 0, out, sizeof out) == HeaderSize);
        Header d; CHECK(DecodeHeader(out, HeaderSize, d) && d.connectionEpoch == 1 && d.acknowledge == 5);
        std::vector<uint8_t> body(65536); std::vector<uint8_t> o(HeaderSize + body.size());
        CHECK(EncodeEnvelope(Kind::Data, 1, 1, 0, body.data(), body.size(), o.data(), o.size()) == 0); // body too large
        auto e = Env(Kind::Data, std::vector<uint8_t>(65535, 7), 1, 1, 0); CHECK(e.size() == HeaderSize + 65535);
    }

    // --- Writer/Reader are bounds checked ---
    {
        uint8_t b[3]; ByteWriter w(b, sizeof b); w.U32(1); CHECK(!w.ok());
        ByteReader r(b, 2); (void)r.U32(); CHECK(!r.ok());
        ByteReader r2(b, 3); r2.ReservedZero(0); CHECK(r2.ok());
    }

    return g_fail;
}
