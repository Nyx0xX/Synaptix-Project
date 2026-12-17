// AutoReconnect transport CORE tests. No framework: CHECK() counts failures, RunCoreTests() returns the
// number of failed checks (0 == all pass) and prints one PASS/FAIL line per test to stdout.
// Ports all 13 tests of replay_model_test.py (the executable semantic reference) and adds the bounded-memory,
// framing, episode and helper tests required by the transport design.
#include "net/AutoReconnect.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace AutoReconnect;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            ++g_failures;                                                                            \
            std::printf("    CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);                  \
        }                                                                                            \
    } while (0)
#define CHECK_ERR(expr, want)                                                                        \
    do {                                                                                             \
        const Err e_ = (expr);                                                                       \
        if (e_ != (want)) {                                                                          \
            ++g_failures;                                                                            \
            std::printf("    CHECK FAILED %s:%d: %s -> %s (want %s)\n", __FILE__, __LINE__, #expr,   \
                        ErrName(e_), ErrName(want));                                                 \
        }                                                                                            \
    } while (0)

using Bytes = std::vector<uint8_t>;

// python Journal.append: frame = u16(len+4) | 3 | 4 | payload (a complete PLAIN native record).
Bytes Rec(const std::string& payload) {
    Bytes b;
    const size_t total = payload.size() + 4;
    b.push_back(static_cast<uint8_t>(total));
    b.push_back(static_cast<uint8_t>(total >> 8));
    b.push_back(3);
    b.push_back(4);
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}

Bytes Concat(const std::vector<Bytes>& v) {
    Bytes o;
    for (const Bytes& b : v) o.insert(o.end(), b.begin(), b.end());
    return o;
}

Bytes DataEnvelope(uint64_t seq, const Bytes& payload) {
    Bytes out(Proto::HeaderSize + payload.size());
    const size_t n = Proto::EncodeEnvelope(Proto::Kind::Data, 1, seq, 0, payload.data(), payload.size(), out.data(), out.size());
    out.resize(n);
    return out;
}

Bytes RawHeader(uint32_t magic, uint16_t ver, uint8_t kind, uint8_t flags, uint32_t len) {
    Proto::Header h;
    h.magic = magic; h.version = ver; h.kind = kind; h.flags = flags; h.bodyLength = len;
    h.connectionEpoch = 1; h.sequence = 1;
    Bytes b(Proto::HeaderSize);
    Proto::EncodeHeader(h, b.data());
    return b;
}

// Deterministic RNG (injectable): fills with an incrementing counter pattern.
uint32_t g_rngCounter = 1;
bool TestRand(uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; ++i) out[i] = static_cast<uint8_t>((g_rngCounter++ * 7u) + 13u);
    return true;
}

// Journal -> InboundPipe replay (python Journal.replay). loseAcks: the sender never learns the ACKs.
void Replay(Journal& j, InboundPipe& pipe, bool loseAcks, Bytes& sink, Err* firstErr = nullptr) {
    j.RewindForReplay();
    RecordView v;
    while (j.NextToSend(v)) {
        const Err e = pipe.OnData(v.seq, v.data, v.size);
        if (e != Err::None && firstErr && *firstErr == Err::None) *firstErr = e;
        CHECK_ERR(j.MarkSent(v.seq), Err::None);
        // native inner socket drains whole records
        while (pipe.writer.HasPending()) {
            const ByteView p = pipe.writer.Pending();
            sink.insert(sink.end(), p.data, p.data + p.size);
            pipe.writer.OnWritten(p.size);
        }
        if (!loseAcks) CHECK_ERR(j.Ack(pipe.AckValue()), Err::None);
    }
}

const uint8_t* Secret() {
    static uint8_t s[32];
    static bool init = false;
    if (!init) { memset(s, 's', sizeof(s)); init = true; }
    return s;
}

struct Att { uint8_t id[16]; explicit Att(char c) { memset(id, c, sizeof(id)); } };

Err DoResume(Episode& ep, uint64_t now, const uint8_t* secret, uint32_t expectedEpoch, char attempt,
             ResumeOutcome& out, uint64_t challengeRemaining = 30000) {
    Challenge ch;
    CHECK(ch.Issue(now, challengeRemaining, 5000, &TestRand));
    Att a(attempt);
    ResumeRequest r{secret, a.id, expectedEpoch, ch.Nonce()};
    return ep.Resume(now, ch, r, out);
}

// Drives an attached episode with empty fences through Ready/Open/Commit.
void DriveToCommit(Episode& ep) {
    const uint64_t id = ep.RecoveryId();
    CHECK_ERR(ep.SetInputFence(id, Fence{0, 0}), Err::None);
    CHECK_ERR(ep.SetOutputFence(id, Fence{0, 0}), Err::None);
    CHECK_ERR(ep.OnApplied(id, 0, 0, Fence{0, 0}), Err::None);
    CHECK_ERR(ep.OnReadyAck(id), Err::None);
    CHECK_ERR(ep.BeginOpen(), Err::None);
    CHECK_ERR(ep.OnOpenAck(id), Err::None);
    CHECK_ERR(ep.Commit(), Err::None);
}

// ===================================================================================================
// 13 python ports
// ===================================================================================================
void test_header_layout() {
    static_assert(Proto::HeaderSize == 32, "header size");
    Proto::Header h; h.kind = 9; h.bodyLength = 123; h.connectionEpoch = 4; h.sequence = 5; h.acknowledge = 6;
    uint8_t raw[32];
    Proto::EncodeHeader(h, raw);
    CHECK(memcmp(raw, "ATCR", 4) == 0);
    Proto::ByteReader r(raw + 16, 16);
    CHECK(r.U64() == 5);
    CHECK(r.U64() == 6);
}

void test_fragmentation_and_coalescing() {
    std::vector<Bytes> envs;
    for (uint64_t i = 1; i < 20; ++i) envs.push_back(DataEnvelope(i, Bytes(static_cast<size_t>(i), static_cast<uint8_t>(i))));
    const Bytes data = Concat(envs);
    for (unsigned seed = 0; seed < 100; ++seed) {
        std::mt19937 rng(seed);
        EnvelopeParser p;
        size_t pos = 0, got = 0;
        uint64_t last = 0;
        bool ordered = true;
        while (pos < data.size()) {
            const size_t sz = std::min<size_t>(1 + rng() % 97, data.size() - pos);
            CHECK_ERR(p.Feed(data.data() + pos, sz), Err::None);
            pos += sz;
            Proto::Header h; ByteView b;
            while (p.Next(h, b) == ParseResult::Message) {
                ++got;
                ordered = ordered && h.sequence == last + 1 && b.size == h.sequence;
                last = h.sequence;
            }
        }
        CHECK(got == 19);
        CHECK(ordered);
        Proto::Header h; ByteView b;
        CHECK(p.Next(h, b) == ParseResult::NeedMore);
        CHECK(p.Buffered() == 0);
    }
}

void test_lost_ack_no_duplicate_native_mutation() {
    Journal j(FrameMode::Plain, 1 << 20);
    InboundPipe pipe(FrameMode::Plain, 1 << 20);
    std::vector<Bytes> all;
    for (const char* s : {"trade-confirm", "bank-transfer", "upgrade-result"}) {
        all.push_back(Rec(s));
        CHECK_ERR(j.Append(all.back().data(), all.back().size()), Err::None);
    }
    Bytes sink;
    Replay(j, pipe, true, sink);
    Replay(j, pipe, false, sink);
    CHECK(pipe.AckValue() == 3);
    CHECK(pipe.rx.Accepted() == 3);
    CHECK(sink == Concat(all)); // each native record written exactly once, in order
    CHECK(j.AckedSeq() == 3);
    CHECK(j.RetainedBytes() == 0); // payload dropped after delivered-ACK
}

void test_random_repeated_flaps() {
    for (unsigned seed = 0; seed < 100; ++seed) {
        std::mt19937 rng(seed);
        Journal j(FrameMode::Plain, 1 << 20);
        InboundPipe pipe(FrameMode::Plain, 1 << 20);
        std::vector<Bytes> all;
        Bytes sink;
        for (int i = 0; i < 50; ++i) {
            all.push_back(Rec("event-" + std::to_string(i)));
            CHECK_ERR(j.Append(all.back().data(), all.back().size()), Err::None);
            Replay(j, pipe, (rng() & 1) != 0, sink);
        }
        Replay(j, pipe, false, sink);
        CHECK(sink == Concat(all));
        CHECK(pipe.rx.Accepted() == 50);
        CHECK(pipe.AckValue() == 50);
        CHECK(j.AckedSeq() == 50);
    }
}

void test_gap_conflict_and_bad_ack_fail_closed() {
    Journal j(FrameMode::Plain, 1 << 20);
    InboundPipe pipe(FrameMode::Plain, 1 << 20);
    const Bytes a = Rec("a"), b = Rec("b");
    CHECK_ERR(j.Append(a.data(), a.size()), Err::None);
    CHECK_ERR(j.Append(b.data(), b.size()), Err::None);
    CHECK_ERR(pipe.OnData(2, b.data(), b.size()), Err::Gap);
    Bytes sink;
    Replay(j, pipe, false, sink);
    CHECK_ERR(pipe.OnData(1, b.data(), b.size()), Err::Conflict);
    CHECK_ERR(j.Ack(3), Err::BadAck);
}

void test_delivery_is_not_application_ready() {
    Receiver c2s(FrameMode::Plain, 1 << 20), s2c(FrameMode::Plain, 1 << 20);
    const uint8_t rec[5] = {0x05, 0x00, 0x03, 0x04, 'x'};
    CHECK_ERR(c2s.Receive(1, rec, 5), Err::None);
    CHECK_ERR(s2c.Receive(1, rec, 5), Err::None);
    Episode ep(Secret(), 17);
    ep.Lose(0);
    ResumeOutcome o;
    CHECK_ERR(DoResume(ep, 100, Secret(), 1, 'a', o), Err::None);
    const uint64_t id = o.recoveryId;
    CHECK_ERR(ep.SetInputFence(id, Fence{1, 5}), Err::None);
    CHECK_ERR(ep.SetOutputFence(id, Fence{1, 5}), Err::None);
    CHECK_ERR(ep.CheckCommit(c2s.AppliedFence(), s2c.AppliedFence()), Err::NotApplied);
    CHECK_ERR(c2s.MarkApplied(1), Err::None);
    CHECK_ERR(ep.CheckCommit(c2s.AppliedFence(), s2c.AppliedFence()), Err::NotApplied);
    CHECK_ERR(s2c.MarkApplied(1), Err::None);
    CHECK_ERR(ep.CheckCommit(c2s.AppliedFence(), s2c.AppliedFence()), Err::None);
    CHECK(!ep.InputOpen());
    // full control chain: delivery alone never opens input
    CHECK_ERR(ep.OnApplied(id, 1, 1, c2s.AppliedFence()), Err::None);
    CHECK(ep.CurrentPhase() == Proto::Phase::ReadyPending);
    CHECK_ERR(ep.OnReadyAck(id), Err::None);
    CHECK_ERR(ep.BeginOpen(), Err::None);
    CHECK(!ep.InputOpen());
    CHECK_ERR(ep.OnOpenAck(id), Err::None);
    CHECK(!ep.InputOpen()); // OpenAck alone does not unlock
    CHECK_ERR(ep.Commit(), Err::None);
    CHECK(ep.InputOpen());
    // client mirror: input only on matching Commit
    ClientEpisode ce;
    ce.OnLinkLost(0, 30000);
    CHECK(!ce.InputOpen());
    CHECK_ERR(ce.OnResumed(100, 2, id, 29900), Err::None);
    CHECK(!ce.InputOpen());
    CHECK_ERR(ce.OnCommit(id + 5), Err::BadRecoveryId);
    CHECK(!ce.InputOpen());
    CHECK_ERR(ce.OnCommit(id), Err::None);
    CHECK(ce.InputOpen());
}

void test_deadline_survives_retry_and_lost_commit() {
    Episode ep(Secret(), 17, 30000);
    ep.Lose(0);
    ResumeOutcome o;
    CHECK_ERR(DoResume(ep, 3000, Secret(), 1, 'x', o), Err::None);
    CHECK(o.epoch == 2);
    CHECK(ep.Lose(10000) == false);
    CHECK(ep.DeadlineMs() == 30000);
    CHECK_ERR(DoResume(ep, 11000, Secret(), 2, 'y', o), Err::None); // retry within the same episode
    CHECK(o.epoch == 3 && o.remainingMs == 19000);
    DriveToCommit(ep);
    CHECK(ep.Committed() && !ep.Observed());
    CHECK(ep.Lose(20000) == false); // Commit/observation lost, same episode
    CHECK(ep.DeadlineMs() == 30000);
    CHECK_ERR(DoResume(ep, 30000, Secret(), 3, 'n', o), Err::Expired);
    CHECK(o.epoch == 3);
}

void test_epoch_and_identity_ownership() {
    Episode ep(Secret(), 17);
    ep.Lose(0);
    ResumeOutcome o;
    CHECK_ERR(DoResume(ep, 1000, Secret(), 1, 'a', o), Err::None);
    CHECK(o.epoch == 2 && !o.idempotentReplay);
    CHECK_ERR(DoResume(ep, 2000, Secret(), 1, 'a', o), Err::None); // lost Resumed, same attempt
    CHECK(o.epoch == 2 && o.idempotentReplay);
    CHECK_ERR(DoResume(ep, 2000, Secret(), 1, 'b', o), Err::StaleEpoch);
    CHECK(o.epoch == 2); // current epoch reported for the Close header
    CHECK(!ep.AcceptWorkerCompletion(1));
    CHECK(ep.AcceptWorkerCompletion(2));
    CHECK(ep.NativeIdentity() == 17);
    uint8_t wrong[32]; memset(wrong, 'w', 32);
    CHECK_ERR(DoResume(ep, 2000, wrong, 2, 'c', o), Err::InvalidProof);
}

void test_limits_and_terminal_cleanup() {
    Receiver tiny(FrameMode::Plain, 4);
    const uint8_t rec[5] = {0x05, 0x00, 0x03, 0x04, 'x'};
    CHECK_ERR(tiny.Receive(1, rec, 5), Err::BufferLimit);
    EnvelopeParser p;
    const Bytes big = RawHeader(Proto::Magic, 1, 9, 0, 65536);
    CHECK_ERR(p.Feed(big.data(), big.size()), Err::None);
    Proto::Header h; ByteView b;
    CHECK(p.Next(h, b) == ParseResult::Error);
    Episode ep(Secret(), 17);
    CHECK(ep.Terminate() == true);
    CHECK(ep.Terminate() == false);
    CHECK(ep.CleanupCount() == 1);
    CHECK(!ep.AcceptWorkerCompletion(1));
    CHECK(ep.SecretCleared());
}

void test_new_episode_only_after_commit_observation() {
    Episode ep(Secret(), 17, 30000);
    ep.Lose(0);
    ResumeOutcome o;
    CHECK_ERR(DoResume(ep, 100, Secret(), 1, 'a', o), Err::None);
    DriveToCommit(ep);
    const uint64_t id = ep.RecoveryId();
    CHECK_ERR(ep.OnCommitObserved(id), Err::None);
    ep.SetGraceMs(45000);
    CHECK(ep.Lose(100000) == true);
    CHECK(ep.DeadlineMs() == 145000);
    CHECK(!ep.InputOpen());
    CHECK(ep.RecoveryId() == id + 1);
}

void test_partial_inner_write_survives_outer_reconnect() {
    Journal j(FrameMode::Plain, 1 << 20);
    InboundPipe pipe(FrameMode::Plain, 1 << 20);
    const Bytes frame = Rec("trade-once");
    CHECK_ERR(j.Append(frame.data(), frame.size()), Err::None);
    RecordView v;
    CHECK(j.NextToSend(v));
    CHECK_ERR(pipe.OnData(v.seq, v.data, v.size), Err::None);
    CHECK_ERR(j.MarkSent(1), Err::None);
    Bytes sink;
    size_t acknowledged = 0;
    for (size_t count : {2u, 1u, 3u}) {
        const ByteView p = pipe.writer.Pending();
        sink.insert(sink.end(), p.data, p.data + count);
        CHECK(!pipe.writer.OnWritten(count));
        acknowledged = static_cast<size_t>(pipe.AckValue());
    }
    CHECK(acknowledged == 0);
    CHECK(pipe.writer.StagedCursor() == 6);
    // OUTER reconnect: peer reports delivered 0; sender replays record 1 -> duplicate of the staged record.
    CHECK_ERR(j.Resume(pipe.AckValue()), Err::None);
    CHECK(j.NextToSend(v) && v.seq == 1);
    CHECK_ERR(pipe.OnData(v.seq, v.data, v.size), Err::None);
    CHECK(pipe.writer.StagedSeq() == 1);        // still the same staged record
    CHECK(pipe.writer.StagedCursor() == 6);     // cursor preserved, not restarted
    CHECK(pipe.writer.Pending().size == frame.size() - 6);
    OfferResult r;
    CHECK_ERR(pipe.writer.Offer(1, frame.data(), frame.size(), &r), Err::None);
    CHECK(r == OfferResult::DuplicateStaged);
    CHECK(pipe.rx.Accepted() == 1);
    // finish the same write once
    const ByteView rest = pipe.writer.Pending();
    sink.insert(sink.end(), rest.data, rest.data + rest.size);
    CHECK(pipe.writer.OnWritten(rest.size));
    CHECK(pipe.AckValue() == 1);
    CHECK(sink == frame);
    // duplicate Data / ACK afterwards never writes a second copy
    CHECK_ERR(pipe.OnData(1, frame.data(), frame.size()), Err::None);
    CHECK(!pipe.writer.HasPending());
    CHECK_ERR(pipe.writer.Offer(1, frame.data(), frame.size(), &r), Err::None);
    CHECK(r == OfferResult::DuplicateDelivered);
    CHECK(sink == frame);
    CHECK_ERR(j.Ack(1), Err::None);
}

void test_all_fixed_body_sizes() {
    const struct { uint8_t kind; int size; } table[] = {
        {1, 36}, {2, 60}, {3, 4}, {4, 52}, {5, 36}, {6, 36}, {7, 80}, {8, 28}, {9, -1}, {10, 0}, {11, 24},
        {12, 32}, {13, 24}, {14, 8}, {15, 8}, {16, 8}, {17, 8}, {18, 8}, {19, 8}, {20, 8}, {21, 8}, {22, 4},
        {23, 16}, {24, 4}};
    for (const auto& t : table) {
        CHECK(Proto::FixedBodySize(static_cast<Proto::Kind>(t.kind)) == t.size);
        if (t.size < 0) continue;
        // parser accepts exactly the fixed size, rejects +-1
        Bytes good = RawHeader(Proto::Magic, 1, t.kind, 0, static_cast<uint32_t>(t.size));
        good.resize(good.size() + static_cast<size_t>(t.size), 0);
        EnvelopeParser p;
        CHECK_ERR(p.Feed(good.data(), good.size()), Err::None);
        Proto::Header h; ByteView b;
        CHECK(p.Next(h, b) == ParseResult::Message && b.size == static_cast<size_t>(t.size));
        Bytes bad = RawHeader(Proto::Magic, 1, t.kind, 0, static_cast<uint32_t>(t.size) + 1);
        bad.resize(bad.size() + static_cast<size_t>(t.size) + 1, 0);
        EnvelopeParser q;
        CHECK_ERR(q.Feed(bad.data(), bad.size()), Err::None);
        CHECK(q.Next(h, b) == ParseResult::Error);
    }
}

void test_producer_fence_includes_undrained_output() {
    Journal j(FrameMode::Plain, 1 << 20);
    InboundPipe pipe(FrameMode::Plain, 1 << 20);
    Bytes sink;
    const Bytes old = Rec("old-event"), cancel = Rec("trade-cancel");
    CHECK_ERR(j.Append(old.data(), old.size()), Err::None);
    Replay(j, pipe, false, sink);
    CHECK_ERR(j.Append(cancel.data(), cancel.size()), Err::None); // produced, not yet delivered
    const Fence producer = j.ProducedFence();
    CHECK(producer.records == 2 && producer.bytes == old.size() + cancel.size());
    CHECK(pipe.rx.Accepted() < producer.records);
    Replay(j, pipe, false, sink);
    CHECK(pipe.rx.Accepted() == producer.records);
    CHECK(pipe.rx.AppliedFence().records < producer.records);
    CHECK(pipe.rx.VerifyFence(producer));
    CHECK(j.VerifyFence(producer));
    CHECK(!pipe.rx.VerifyFence(Fence{2, producer.bytes + 1}));
    CHECK_ERR(pipe.rx.MarkApplied(producer.records), Err::None);
    CHECK(pipe.rx.AppliedFence() == producer);
}

// ===================================================================================================
// Added tests
// ===================================================================================================
void test_native_record_validation() {
    const uint8_t ok4[4] = {4, 0, 1, 2};
    CHECK(ValidateNativeRecord(ok4, 4, FrameMode::Plain));
    const uint8_t short3[3] = {3, 0, 9};
    CHECK(!ValidateNativeRecord(short3, 3, FrameMode::Plain));   // min 4 plain
    CHECK(ValidateNativeRecord(short3, 3, FrameMode::Encrypted)); // min 3 encrypted
    const uint8_t two[2] = {2, 0};
    CHECK(!ValidateNativeRecord(two, 2, FrameMode::Encrypted));
    const uint8_t mism[5] = {4, 0, 1, 2, 3};
    CHECK(!ValidateNativeRecord(mism, 5, FrameMode::Plain));      // declared != whole record
    Bytes max(65535, 0); max[0] = 0xFF; max[1] = 0xFF;
    CHECK(ValidateNativeRecord(max.data(), max.size(), FrameMode::Plain));
    CHECK(!ValidateNativeRecord(max.data(), max.size(), FrameMode::Plain, 65534));
    Bytes over(65536, 0);
    CHECK(!ValidateNativeRecord(over.data(), over.size(), FrameMode::Plain));
    CHECK(!ValidateNativeRecord(nullptr, 4, FrameMode::Plain));
}

Bytes RandomRecord(std::mt19937& rng, FrameMode mode, size_t maxLen) {
    const size_t minLen = mode == FrameMode::Plain ? 4 : 3;
    const size_t len = minLen + rng() % (maxLen - minLen + 1);
    Bytes r(len);
    for (auto& c : r) c = static_cast<uint8_t>(rng());
    r[0] = static_cast<uint8_t>(len);
    r[1] = static_cast<uint8_t>(len >> 8);
    return r;
}

void test_assembler_fuzz() {
    for (int m = 0; m < 2; ++m) {
        const FrameMode mode = m ? FrameMode::Encrypted : FrameMode::Plain;
        for (unsigned seed = 0; seed < 100; ++seed) {
            std::mt19937 rng(seed * 2 + static_cast<unsigned>(m));
            std::vector<Bytes> recs;
            for (int i = 0; i < 40; ++i) recs.push_back(RandomRecord(rng, mode, i % 5 == 0 ? 3000 : 120));
            const Bytes stream = Concat(recs);
            RecordAssembler a(mode);
            size_t pos = 0, idx = 0; bool same = true;
            while (pos < stream.size()) {
                const size_t sz = std::min<size_t>(1 + rng() % 211, stream.size() - pos);
                CHECK_ERR(a.Feed(stream.data() + pos, sz), Err::None);
                pos += sz;
                Bytes r;
                while (a.Next(r) == ParseResult::Message) {
                    same = same && idx < recs.size() && r == recs[idx];
                    ++idx;
                }
            }
            CHECK(same && idx == recs.size() && a.Buffered() == 0);
        }
    }
    // fail-closed
    { RecordAssembler a(FrameMode::Plain); const uint8_t bad[2] = {3, 0};
      CHECK_ERR(a.Feed(bad, 2), Err::BadRecord);                    // rejected as soon as 2 bytes are known
      Bytes r; CHECK(a.Next(r) == ParseResult::Error);
      const uint8_t more[1] = {0}; CHECK_ERR(a.Feed(more, 1), Err::BadRecord); } // sticky
    { RecordAssembler a(FrameMode::Plain, 100); const uint8_t big[2] = {101, 0};
      CHECK_ERR(a.Feed(big, 2), Err::BadRecord); }                   // above negotiated max
    { RecordAssembler a(FrameMode::Encrypted); const uint8_t bad[2] = {2, 0};
      CHECK_ERR(a.Feed(bad, 2), Err::BadRecord); }
    { RecordAssembler a(FrameMode::Plain, 65535, 100); Bytes junk(101, 4);
      CHECK_ERR(a.Feed(junk.data(), junk.size()), Err::BufferLimit); }
    { RecordAssembler a(FrameMode::Plain); const uint8_t part[3] = {10, 0, 1}; Bytes r;
      CHECK_ERR(a.Feed(part, 3), Err::None); CHECK(a.Next(r) == ParseResult::NeedMore); }
}

void test_parser_edge_cases() {
    // 1-byte fragmentation of a 300-byte Data body
    {
        const Bytes env = DataEnvelope(7, Bytes(300, 0xAB));
        EnvelopeParser p; Proto::Header h; ByteView b; int msgs = 0;
        for (size_t i = 0; i < env.size(); ++i) {
            CHECK_ERR(p.Feed(&env[i], 1), Err::None);
            const ParseResult r = p.Next(h, b);
            if (i + 1 < env.size()) CHECK(r == ParseResult::NeedMore);
            else { CHECK(r == ParseResult::Message); ++msgs; }
        }
        CHECK(msgs == 1 && h.sequence == 7 && b.size == 300 && b.data[0] == 0xAB);
    }
    // coalescing: several envelopes + body view reuse in one Feed
    {
        std::vector<Bytes> e; for (uint64_t i = 1; i <= 5; ++i) e.push_back(DataEnvelope(i, Bytes(static_cast<size_t>(i), 1)));
        const Bytes all = Concat(e);
        EnvelopeParser p; CHECK_ERR(p.Feed(all.data(), all.size()), Err::None);
        Proto::Header h; std::vector<uint8_t> body; uint64_t n = 0;
        while (p.Next(h, body) == ParseResult::Message) { ++n; CHECK(h.sequence == n && body.size() == n); }
        CHECK(n == 5);
    }
    // oversize / reserved flags / bad magic / bad version / bad kind: all terminal + sticky
    const struct { Bytes hdr; } bad[] = {
        {RawHeader(Proto::Magic, 1, 9, 0, 65536)}, {RawHeader(Proto::Magic, 1, 9, 1, 4)},
        {RawHeader(0x12345678, 1, 9, 0, 4)},       {RawHeader(Proto::Magic, 2, 9, 0, 4)},
        {RawHeader(Proto::Magic, 1, 0, 0, 0)},     {RawHeader(Proto::Magic, 1, 25, 0, 0)},
        {RawHeader(Proto::Magic, 1, 10, 0, 1)}, // Ack with body
    };
    for (const auto& t : bad) {
        EnvelopeParser p; Proto::Header h; ByteView b;
        CHECK_ERR(p.Feed(t.hdr.data(), t.hdr.size()), Err::None);
        CHECK(p.Next(h, b) == ParseResult::Error);
        CHECK_ERR(p.Failure(), Err::BadEnvelope);
        const Bytes more(8, 0);
        CHECK_ERR(p.Feed(more.data(), more.size()), Err::BadEnvelope);
        CHECK(p.Next(h, b) == ParseResult::Error);
    }
    // partial header waits; max-size body accepted
    {
        const Bytes env = DataEnvelope(1, Bytes(65535, 7));
        EnvelopeParser p; Proto::Header h; ByteView b;
        CHECK_ERR(p.Feed(env.data(), 31), Err::None);
        CHECK(p.Next(h, b) == ParseResult::NeedMore);
        CHECK_ERR(p.Feed(env.data() + 31, env.size() - 31), Err::None);
        CHECK(p.Next(h, b) == ParseResult::Message && b.size == 65535);
    }
    // bounded buffer
    {
        EnvelopeParser p(64); Bytes junk(65, 0);
        CHECK_ERR(p.Feed(junk.data(), junk.size()), Err::BufferLimit);
    }
}

void test_journal_limits() {
    const Bytes r40 = Rec(std::string(36, 'x')); // 40 bytes
    {
        Journal j(FrameMode::Plain, 100);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::None);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::None);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::BufferLimit);
        CHECK(j.LastSeq() == 2 && j.RetainedBytes() == 80);      // failed append left no trace
        CHECK_ERR(j.Ack(1), Err::BadAck);                        // nothing sent yet
        CHECK_ERR(j.MarkSent(1), Err::None);
        CHECK_ERR(j.MarkSent(2), Err::None);
        CHECK_ERR(j.Ack(1), Err::None);
        CHECK(j.RetainedBytes() == 40 && j.RetainedCount() == 1);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::None);   // space freed by ACK
        CHECK_ERR(j.Ack(0), Err::BadAck);                         // regress
        CHECK_ERR(j.Ack(3), Err::BadAck);                         // beyond sent prefix
        CHECK(j.ProducedBytes() == 120 && j.AckedBytes() == 40);
        uint64_t b = 0;
        CHECK(j.EndOffset(1, b) && b == 40);
        CHECK(j.EndOffset(3, b) && b == 120);
        CHECK(!j.EndOffset(4, b));
        CHECK(j.VerifyFence(Fence{0, 0}) && !j.VerifyFence(Fence{0, 1}) && j.VerifyFence(Fence{2, 80}));
        CHECK(!j.VerifyFence(Fence{2, 81}));
    }
    { // hard per-session limit clamps the budget; aggregate budget reserve/release
        Journal j(FrameMode::Plain, 1u << 30, 65535, nullptr, 50);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::None);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::BufferLimit);
    }
    {
        AggregateBudget agg(100);
        {
            Journal a(FrameMode::Plain, 1000, 65535, &agg), b(FrameMode::Plain, 1000, 65535, &agg);
            CHECK_ERR(a.Append(r40.data(), r40.size()), Err::None);
            CHECK_ERR(b.Append(r40.data(), r40.size()), Err::None);
            CHECK_ERR(a.Append(r40.data(), r40.size()), Err::BufferLimit); // 120 > 100 aggregate
            CHECK(agg.Used() == 80);
            CHECK_ERR(a.MarkSent(1), Err::None);
            CHECK_ERR(a.Ack(1), Err::None);
            CHECK(agg.Used() == 40);
        }
        CHECK(agg.Used() == 0); // destructor released retained bytes
    }
    { // framing modes + malformed record
        Journal pj(FrameMode::Plain, 1000), ej(FrameMode::Encrypted, 1000);
        const uint8_t three[3] = {3, 0, 9};
        CHECK_ERR(pj.Append(three, 3), Err::BadRecord);
        CHECK_ERR(ej.Append(three, 3), Err::None);
        const uint8_t mism[4] = {9, 0, 0, 0};
        CHECK_ERR(pj.Append(mism, 4), Err::BadRecord);
        CHECK_ERR(pj.Append(nullptr, 0), Err::BadRecord);
    }
    { // sequence overflow is terminal, never wraps
        Journal j(FrameMode::Plain, 1000);
        j.ForceLastSeqForTest(UINT64_MAX - 1);
        uint64_t s = 0;
        CHECK_ERR(j.Append(r40.data(), r40.size(), &s), Err::None);
        CHECK(s == UINT64_MAX);
        CHECK_ERR(j.Append(r40.data(), r40.size()), Err::Overflow);
        CHECK(j.LastSeq() == UINT64_MAX);
    }
    { // Resume semantics
        Journal j(FrameMode::Plain, 1000);
        for (int i = 0; i < 3; ++i) CHECK_ERR(j.Append(r40.data(), r40.size()), Err::None);
        for (uint64_t i = 1; i <= 3; ++i) CHECK_ERR(j.MarkSent(i), Err::None);
        CHECK_ERR(j.Resume(2), Err::None);
        RecordView v;
        CHECK(j.NextToSend(v) && v.seq == 3);
        CHECK_ERR(j.Resume(1), Err::JournalGap);   // peer claims less than previously acked
        CHECK_ERR(j.Resume(4), Err::BadAck);       // more than ever sent
        CHECK_ERR(j.Resume(2), Err::None);         // idempotent
        j.RewindForReplay();
        CHECK(j.NextToSend(v) && v.seq == 3);
    }
}

void test_receiver_digest_window_and_trim() {
    Receiver r(FrameMode::Plain, 1 << 20, 65535, 4);
    std::vector<Bytes> recs;
    uint64_t total = 0;
    for (int i = 1; i <= 10; ++i) {
        recs.push_back(Rec("r" + std::to_string(i)));
        bool isNew = false;
        CHECK_ERR(r.Receive(static_cast<uint64_t>(i), recs.back().data(), recs.back().size(), &isNew), Err::None);
        CHECK(isNew);
        total += recs.back().size();
    }
    CHECK(r.DigestCount() == 4);                       // bounded window
    CHECK(r.MetadataCount() == 10);
    bool isNew = true;
    const Bytes other = Rec("zz");
    CHECK_ERR(r.Receive(2, other.data(), other.size(), &isNew), Err::None); // below window: ignored
    CHECK(!isNew);
    CHECK_ERR(r.Receive(8, other.data(), other.size(), &isNew), Err::Conflict); // inside window
    CHECK_ERR(r.Receive(8, recs[7].data(), recs[7].size(), &isNew), Err::None);
    CHECK(!isNew);
    CHECK_ERR(r.Receive(12, recs[0].data(), recs[0].size()), Err::Gap);
    CHECK_ERR(r.Receive(0, recs[0].data(), recs[0].size()), Err::Gap);
    CHECK_ERR(r.Receive(11, recs[0].data(), 3), Err::BadRecord);
    CHECK(r.Accepted() == 10 && r.AcceptedBytes() == total);
    // byte driven applied progress maps to COMPLETE records only
    uint64_t rec = 0;
    CHECK_ERR(r.MarkAppliedBytes(recs[0].size() + recs[1].size() + 1, &rec), Err::None);
    CHECK(rec == 2);
    CHECK_ERR(r.MarkAppliedBytes(1, nullptr), Err::BadFence); // regression
    CHECK_ERR(r.MarkAppliedBytes(total + 1, nullptr), Err::BadFence);
    CHECK(r.MetadataCount() <= 8);                     // trimmed after application progress
    CHECK_ERR(r.PinFence(8), Err::None);
    CHECK_ERR(r.MarkApplied(10), Err::None);
    CHECK(r.MetadataCount() == 2);                     // pinned boundary at record 8 retained (ends of 9,10 + base)
    uint64_t b = 0;
    CHECK(r.BoundaryBytes(8, b));
    CHECK(r.VerifyFence(Fence{8, b}));
    r.UnpinFence();
    CHECK(r.MetadataCount() == 0);                     // fully trimmed
    CHECK(r.AppliedFence() == Fence({10, total}));     // scalar retained
    CHECK(!r.BoundaryBytes(9, b) && r.BoundaryBytes(10, b) && b == total);
    CHECK_ERR(r.MarkApplied(11), Err::BadFence);
    CHECK_ERR(r.MarkApplied(5), Err::BadFence);
    CHECK_ERR(r.PinFence(3), Err::BadFence);           // already trimmed
    CHECK(r.VerifyFence(Fence{0, 0}) && !r.VerifyFence(Fence{0, 5}));
    // unapplied-bytes budget is released by application progress
    Receiver q(FrameMode::Plain, 30);
    const Bytes r20 = Rec(std::string(16, 'q'));
    CHECK_ERR(q.Receive(1, r20.data(), r20.size()), Err::None);
    CHECK_ERR(q.Receive(2, r20.data(), r20.size()), Err::BufferLimit);
    CHECK_ERR(q.MarkApplied(1), Err::None);
    CHECK_ERR(q.Receive(2, r20.data(), r20.size()), Err::None);
    // long-lived connection: metadata stays bounded while bytes flow
    Receiver lived(FrameMode::Plain, 1 << 20, 65535, 16);
    const Bytes small = Rec("s");
    for (uint64_t i = 1; i <= 5000; ++i) {
        CHECK_ERR(lived.Receive(i, small.data(), small.size()), Err::None);
        CHECK_ERR(lived.MarkApplied(i), Err::None);
    }
    CHECK(lived.MetadataCount() == 0 && lived.DigestCount() == 16);
}

void test_inner_writer() {
    InnerWriter w(FrameMode::Plain, 65535, 100);
    const Bytes a = Rec("aaaa"), b = Rec("bbbb"), c = Rec(std::string(90, 'c'));
    OfferResult r;
    CHECK_ERR(w.Offer(1, a.data(), a.size(), &r), Err::None);
    CHECK(r == OfferResult::Queued);
    CHECK_ERR(w.Offer(3, b.data(), b.size(), &r), Err::Gap);
    CHECK_ERR(w.Offer(2, b.data(), b.size(), &r), Err::None);
    CHECK_ERR(w.Offer(1, b.data(), b.size(), &r), Err::Conflict);        // conflicting staged duplicate
    CHECK_ERR(w.Offer(3, c.data(), c.size(), &r), Err::BufferLimit);     // 16 + 84 > 100? (8+8+84)
    CHECK(w.StagedSeq() == 1 && w.Pending().size == a.size());
    CHECK(!w.OnWritten(3));
    Err e = Err::None;
    CHECK(!w.OnWritten(a.size(), &e) && e == Err::BadState);             // more than pending
    CHECK(w.OnWritten(a.size() - 3));
    CHECK(w.Delivered() == 1 && w.StagedSeq() == 2);
    CHECK(w.OnWritten(b.size()));
    CHECK(w.Delivered() == 2 && !w.HasPending() && w.DeliveredBytes() == a.size() + b.size());
    CHECK(!w.OnWritten(1, &e) && e == Err::BadState);
}

void test_challenge() {
    Challenge ch;
    CHECK(ch.Issue(1000, 30000, 5000, &TestRand));
    CHECK(ch.RemainingMs(1000) == 5000);
    uint8_t n[32]; memcpy(n, ch.Nonce(), 32);
    CHECK(ch.Consume(n, 2000));
    CHECK(!ch.Consume(n, 2000));                                  // single use
    CHECK(ch.Issue(0, 2000, 5000, &TestRand));                    // capped by remaining grace
    CHECK(ch.RemainingMs(0) == 2000);
    memcpy(n, ch.Nonce(), 32);
    CHECK(!ch.Consume(n, 2000));                                  // expired at min(5s, remaining)
    CHECK(ch.Issue(0, 30000, 5000, &TestRand));
    memcpy(n, ch.Nonce(), 32);
    n[31] ^= 1;
    CHECK(!ch.Consume(n, 10));                                    // wrong nonce burns the challenge
    n[31] ^= 1;
    CHECK(!ch.Consume(n, 10));
    CHECK(ch.Issue(0, 30000));                                    // default CSPRNG path
}

void test_episode_deadline_epoch_attempt_tombstone() {
    Episode ep(Secret(), 17, 30000);
    ResumeOutcome o;
    // no episode yet: authenticated resume is Busy (server has not detected the loss); bad proof is generic
    CHECK_ERR(DoResume(ep, 100, Secret(), 1, 'a', o), Err::Busy);
    CHECK(ep.CurrentStage() == Stage::Active && ep.CurrentPhase() == Proto::Phase::Active);
    CHECK(ep.Lose(1000));
    CHECK(ep.DeadlineMs() == 31000 && ep.CurrentStage() == Stage::Grace && ep.CurrentPhase() == Proto::Phase::Grace);
    CHECK(!ep.Lose(5000) && ep.DeadlineMs() == 31000);           // repeated loss never extends
    CHECK(ep.RemainingMs(6000) == 25000);
    // resume attaches; remaining reported from the fixed deadline
    CHECK_ERR(DoResume(ep, 6000, Secret(), 1, 'a', o), Err::None);
    CHECK(o.epoch == 2 && o.remainingMs == 25000 && o.recoveryId == ep.RecoveryId() && !o.committedEpisode);
    CHECK(ep.CurrentStage() == Stage::CatchingUp && ep.CurrentPhase() == Proto::Phase::CatchingUp);
    // healthy owner is not displaced: different attempt with the right epoch -> Busy; wrong epoch -> Stale
    CHECK_ERR(DoResume(ep, 7000, Secret(), 2, 'b', o), Err::Busy);
    CHECK(o.epoch == 2);
    CHECK_ERR(DoResume(ep, 7000, Secret(), 7, 'b', o), Err::StaleEpoch);
    // same-attempt retry after the owner detached (Resumed lost / 2 s candidate timeout)
    ep.DetachOwner();
    CHECK(ep.CurrentStage() == Stage::Grace);
    CHECK_ERR(DoResume(ep, 8000, Secret(), 1, 'a', o), Err::None);
    CHECK(o.idempotentReplay && o.epoch == 2);
    ep.DetachOwner();
    CHECK_ERR(DoResume(ep, 9000, Secret(), 2, 'b', o), Err::None); // new attempt after detach adopts
    CHECK(o.epoch == 3 && !o.idempotentReplay);
    CHECK(!ep.AcceptWorkerCompletion(2) && ep.AcceptWorkerCompletion(3));
    CHECK(!ep.AcceptWorkerCompletion(3, ep.RecoveryId() + 1) && ep.AcceptWorkerCompletion(3, ep.RecoveryId()));
    // old attempt 'a' retrying with stale expected epoch -> StaleEpoch (no second adoption)
    ep.DetachOwner();
    CHECK_ERR(DoResume(ep, 9500, Secret(), 1, 'a', o), Err::StaleEpoch);
    // wrong secret / reused challenge: generic InvalidProof, challenge burned
    uint8_t wrong[32]; memset(wrong, 'x', 32);
    CHECK_ERR(DoResume(ep, 9500, wrong, 3, 'c', o), Err::InvalidProof);
    {
        Challenge ch; CHECK(ch.Issue(9600, 30000, 5000, &TestRand));
        Att a('c'); ResumeRequest rq{Secret(), a.id, 3, ch.Nonce()};
        uint8_t nn[32]; memcpy(nn, ch.Nonce(), 32);
        ResumeRequest rq2{Secret(), a.id, 3, nn};
        CHECK_ERR(ep.Resume(9600, ch, rq, o), Err::None);
        ep.DetachOwner();
        CHECK_ERR(ep.Resume(9600, ch, rq2, o), Err::InvalidProof);   // challenge already consumed
        Challenge expired; CHECK(expired.Issue(9600, 100, 5000, &TestRand));
        ResumeRequest rq3{Secret(), a.id, 4, expired.Nonce()};
        uint8_t n3[32]; memcpy(n3, expired.Nonce(), 32);
        rq3.nonce = n3;
        CHECK_ERR(ep.Resume(9701, expired, rq3, o), Err::InvalidProof); // expired challenge
    }
    CHECK_ERR(DoResume(ep, 9800, Secret(), 4, 'e', o), Err::None);       // re-attach (epoch 5)
    CHECK(o.epoch == 5);
    // out-of-order controls and fence validation
    const uint64_t id = ep.RecoveryId();
    CHECK_ERR(ep.OnReadyAck(id), Err::BadState);
    CHECK_ERR(ep.Commit(), Err::BadState);
    CHECK_ERR(ep.OnCommitObserved(id), Err::BadState);                // early observation
    CHECK_ERR(ep.OnApplied(id, 0, 0, Fence{0, 0}), Err::NoBarrier);
    CHECK_ERR(ep.SetInputFence(id + 9, Fence{0, 0}), Err::BadRecoveryId);
    CHECK_ERR(ep.SetInputFence(id, Fence{3, 30}), Err::None);
    CHECK_ERR(ep.SetInputFence(id, Fence{3, 30}), Err::None);         // identical resend idempotent
    CHECK_ERR(ep.SetInputFence(id, Fence{4, 40}), Err::BadFence);     // changed fence rejected
    CHECK_ERR(ep.SetOutputFence(id, Fence{5, 50}), Err::None);
    CHECK_ERR(ep.OnApplied(id, 5, 2, Fence{3, 30}), Err::BadFence);   // echoed c2s fence mismatch
    CHECK_ERR(ep.OnApplied(id, 4, 3, Fence{3, 30}), Err::NotApplied); // s2c applied < fence
    CHECK_ERR(ep.OnApplied(id, 5, 3, Fence{3, 29}), Err::NotApplied); // bytes below fence on a covered record
    CHECK_ERR(ep.OnApplied(id, 5, 3, Fence{2, 30}), Err::NotApplied);
    CHECK_ERR(ep.OnApplied(id, 5, 3, Fence{3, 30}), Err::None);
    CHECK_ERR(ep.OnApplied(id, 5, 3, Fence{3, 30}), Err::None);       // idempotent
    CHECK(ep.CurrentStage() == Stage::ReadyPending && ep.CurrentPhase() == Proto::Phase::ReadyPending);
    CHECK_ERR(ep.BeginOpen(), Err::BadState);                         // needs ReadyAck
    CHECK_ERR(ep.OnReadyAck(id), Err::None);
    CHECK_ERR(ep.OnReadyAck(id), Err::None);
    CHECK_ERR(ep.OnOpenAck(id), Err::BadState);                       // Open not sent yet
    CHECK_ERR(ep.BeginOpen(), Err::None);
    CHECK_ERR(ep.BeginOpen(), Err::None);
    CHECK_ERR(ep.Commit(), Err::BadState);                            // needs OpenAck
    CHECK_ERR(ep.OnOpenAck(id), Err::None);
    CHECK(!ep.InputOpen());
    CHECK_ERR(ep.Commit(), Err::None);
    CHECK_ERR(ep.Commit(), Err::None);
    CHECK(ep.InputOpen() && ep.Committed() && ep.CurrentStage() == Stage::Active);
    CHECK(ep.LastCommittedRecoveryId() == id);
    // loss AFTER commit but BEFORE CommitObserved: same episode/deadline/id; resume repeats Commit
    CHECK(!ep.Lose(12000) && ep.DeadlineMs() == 31000 && ep.RecoveryId() == id);
    CHECK(!ep.InputOpen());
    CHECK_ERR(DoResume(ep, 13000, Secret(), 5, 'd', o), Err::None);
    CHECK(o.committedEpisode && o.recoveryId == id && o.remainingMs == 18000 && o.epoch == 6);
    CHECK_ERR(ep.Commit(), Err::None);                                 // repeated Commit: not a second mutation
    CHECK(ep.InputOpen());
    CHECK_ERR(ep.OnReadyAck(id), Err::None);                           // repeat controls on the committed episode
    CHECK_ERR(ep.OnOpenAck(id), Err::None);
    CHECK_ERR(ep.OnReadyAck(id + 50), Err::BadRecoveryId);
    CHECK_ERR(ep.OnCommitObserved(id), Err::None);
    CHECK_ERR(ep.OnCommitObserved(id), Err::None);                     // idempotent
    CHECK(!ep.HasEpisode() && ep.CurrentStage() == Stage::Active);
    // next outage = NEW episode only now
    CHECK(ep.Lose(50000));
    CHECK(ep.RecoveryId() == id + 1 && ep.DeadlineMs() == 80000 && !ep.HasFences() && !ep.Committed());
    CHECK_ERR(ep.OnReadyAck(id), Err::None);                           // tombstone of the old committed episode
    CHECK_ERR(ep.SetInputFence(id, Fence{9, 9}), Err::None);           // tombstone: ignored, not applied
    CHECK(!ep.HasFences());
    CHECK_ERR(ep.OnReadyAck(id + 7), Err::BadRecoveryId);
    // terminate: expired thereafter, secret zeroized, exactly once
    CHECK(ep.Terminate());
    CHECK(!ep.Terminate() && ep.CleanupCount() == 1 && ep.SecretCleared());
    CHECK(ep.CurrentStage() == Stage::Closing && ep.CurrentPhase() == Proto::Phase::Closing);
    CHECK_ERR(DoResume(ep, 50001, Secret(), 4, 'z', o), Err::Expired);
    CHECK(!ep.Lose(60000));
}

void test_episode_implicit_observation_and_expiry() {
    Episode ep(Secret(), 1, 30000);
    ResumeOutcome o;
    ep.Lose(0);
    CHECK_ERR(DoResume(ep, 10, Secret(), 1, 'a', o), Err::None);
    DriveToCommit(ep);
    ep.OnPostCommitData();                       // first post-Commit Data == implicit CommitObserved
    CHECK(ep.Observed() && !ep.HasEpisode());
    CHECK(ep.Lose(40000) && ep.RecoveryId() == 2);
    // committed-but-unobserved episode whose deadline passes: terminate, never extend
    Episode e2(Secret(), 1, 30000);
    e2.Lose(0);
    CHECK_ERR(DoResume(e2, 10, Secret(), 1, 'a', o), Err::None);
    DriveToCommit(e2);
    e2.Lose(29000);
    CHECK(e2.Expired(30000) && !e2.Expired(29999));
    CHECK_ERR(DoResume(e2, 30000, Secret(), 2, 'b', o), Err::Expired);
    CHECK(e2.RemainingMs(30000) == 0);
    CHECK(ToWirePhase(Stage::Active) == Proto::Phase::Active && ToWirePhase(Stage::Authenticating) == Proto::Phase::Authenticating);
}

void test_client_episode() {
    ClientEpisode c;
    CHECK(c.InputOpen() && c.ExpectedEpoch() == 1);
    CHECK(c.OnLinkLost(1000, 30000) && c.DeadlineMs() == 31000 && !c.InputOpen());
    CHECK(!c.OnLinkLost(9000, 30000) && c.DeadlineMs() == 31000);     // never extended by retries
    CHECK_ERR(c.OnResumed(10000, 1, 5, 40000), Err::StaleEpoch);      // epoch must advance
    CHECK_ERR(c.OnResumed(10000, 2, 5, 40000), Err::None);
    CHECK(c.DeadlineMs() == 31000);                                    // server remaining must not extend
    CHECK_ERR(c.OnResumed(12000, 3, 5, 10000), Err::None);
    CHECK(c.DeadlineMs() == 22000 && c.ExpectedEpoch() == 3);         // tightened only
    CHECK(c.Expired(22000) && !c.Expired(21999) && c.RemainingMs(21000) == 1000);
    CHECK_ERR(c.OnCommit(5), Err::None);
    CHECK(c.InputOpen());
    c.OnCommitObservedSent();
    CHECK(!c.HasEpisode());
    CHECK(c.OnLinkLost(100000, 30000) && c.DeadlineMs() == 130000);    // new episode after observation
}

void test_backoff_and_heartbeat() {
    {
        Backoff lo([] { return 0u; }), hi([] { return 40u; });          // r%41: 0 -> -20%, 40 -> +20%
        const uint32_t base[] = {500, 1500, 3000, 5000, 5000, 5000};
        for (uint32_t b : base) {
            CHECK(lo.NextDelayMs(60000) == b * 80 / 100);
            CHECK(hi.NextDelayMs(60000) == b * 120 / 100);
        }
        CHECK(lo.Attempt() == 6);
        lo.Reset();
        CHECK(lo.NextDelayMs(60000) == 400);
    }
    {
        std::mt19937 rng(42);
        Backoff b([&] { return static_cast<uint32_t>(rng()); });
        for (int i = 0; i < 1000; ++i) {
            const uint32_t base = Backoff::kBaseMs[std::min(i, 3)];
            const uint32_t d = b.NextDelayMs(1000000);
            CHECK(d >= base * 80 / 100 && d <= base * 120 / 100);
        }
        Backoff c([] { return 20u; });                                    // zero jitter
        CHECK(c.NextDelayMs(300) == 300);                                 // capped by remaining grace
        CHECK(c.NextDelayMs(0) == 0);
        Backoff d;                                                        // default CSPRNG path
        const uint32_t x = d.NextDelayMs(100000);
        CHECK(x >= 400 && x <= 600);
        CHECK(Backoff::ConnectTimeoutMs(100000) == 2000 && Backoff::ConnectTimeoutMs(700) == 700 && Backoff::ConnectTimeoutMs(0) == 0);
    }
    {
        HeartbeatMonitor hb;
        hb.Start(0);
        CHECK(!hb.ShouldPing(999) && hb.ShouldPing(1000));
        hb.OnPingSent(1000);
        CHECK(!hb.ShouldPing(1999));
        CHECK(hb.Misses(999) == 0 && hb.Misses(1000) == 1 && !hb.Lost(2999) && hb.Lost(3000));
        hb.OnReceive(2500);
        CHECK(!hb.Lost(3000) && !hb.Lost(5499) && hb.Lost(5500));
    }
}

void test_crypto_helpers_and_budget() {
    // SHA-256 known answers
    uint8_t d[32];
    CHECK(Sha256(reinterpret_cast<const uint8_t*>("abc"), 3, d));
    const uint8_t abc[32] = {0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
                             0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
    CHECK(memcmp(d, abc, 32) == 0);
    CHECK(Sha256(nullptr, 0, d));
    const uint8_t empty[32] = {0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,0xb9,0x24,
                               0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,0x78,0x52,0xb8,0x55};
    CHECK(memcmp(d, empty, 32) == 0);
    // RandomBytes
    uint8_t r1[32] = {}, r2[32] = {};
    CHECK(RandomBytes(r1, 32) && RandomBytes(r2, 32) && memcmp(r1, r2, 32) != 0);
    CHECK(RandomBytes(nullptr, 0));
    CHECK(!RandomBytes(nullptr, 4));
    // constant-time compare
    uint8_t a[32], b[32]; memset(a, 7, 32); memset(b, 7, 32);
    CHECK(ConstantTimeEqual(a, b, 32) && ConstantTimeEqual(a, b, 0));
    b[0] ^= 1; CHECK(!ConstantTimeEqual(a, b, 32)); b[0] ^= 1;
    b[31] ^= 0x80; CHECK(!ConstantTimeEqual(a, b, 32)); CHECK(ConstantTimeEqual(a, b, 31));
    SecureZero(a, 32);
    CHECK(a[0] == 0 && a[31] == 0);
    // aggregate budget
    AggregateBudget agg(1000);
    CHECK(agg.Reserve(600) && !agg.Reserve(401) && agg.Reserve(400) && !agg.Reserve(1) && agg.Used() == 1000);
    agg.Release(300); CHECK(agg.Used() == 700 && agg.Reserve(300));
    agg.Release(5000); CHECK(agg.Used() == 0);                         // saturates, no underflow
    CHECK(!agg.Reserve(UINT64_MAX));
    AggregateBudget mt(2000);
    std::vector<std::thread> th;
    std::atomic<int> over{0};
    for (int t = 0; t < 4; ++t) th.emplace_back([&] {
        for (int i = 0; i < 5000; ++i) { if (mt.Reserve(1)) { if (mt.Used() > mt.Cap()) over++; mt.Release(1); } }
    });
    for (auto& t : th) t.join();
    CHECK(mt.Used() == 0 && over.load() == 0);
    // limits / error mapping
    Limits l;
    CHECK(l.maxRecord == 65535 && l.s2cJournalBytes == (8u << 20) && l.c2sJournalBytes == (1u << 20) &&
          l.sessionHardBytes == (16u << 20) && l.aggregateBytes == (256u << 20));
    CHECK(l.ClampGrace(1) == 30000 && l.ClampGrace(99999) == 45000 && l.ClampGrace(40000) == 40000);
    CHECK(ToCloseReason(Err::BufferLimit) == Proto::CloseReason::BufferLimit);
    CHECK(ToCloseReason(Err::Gap) == Proto::CloseReason::JournalGap);
    CHECK(ToCloseReason(Err::StaleEpoch) == Proto::CloseReason::StaleEpoch);
    CHECK(ToCloseReason(Err::Conflict) == Proto::CloseReason::ProtocolError);
    CHECK(ToCloseReason(Err::InvalidProof) == Proto::CloseReason::InvalidProof);
}

struct TestCase { const char* name; void (*fn)(); };

} // namespace

int RunCoreTests() {
    static const TestCase tests[] = {
        {"header_layout", test_header_layout},
        {"fragmentation_and_coalescing", test_fragmentation_and_coalescing},
        {"lost_ack_no_duplicate_native_mutation", test_lost_ack_no_duplicate_native_mutation},
        {"random_repeated_flaps", test_random_repeated_flaps},
        {"gap_conflict_and_bad_ack_fail_closed", test_gap_conflict_and_bad_ack_fail_closed},
        {"delivery_is_not_application_ready", test_delivery_is_not_application_ready},
        {"deadline_survives_retry_and_lost_commit", test_deadline_survives_retry_and_lost_commit},
        {"epoch_and_identity_ownership", test_epoch_and_identity_ownership},
        {"limits_and_terminal_cleanup", test_limits_and_terminal_cleanup},
        {"new_episode_only_after_commit_observation", test_new_episode_only_after_commit_observation},
        {"partial_inner_write_survives_outer_reconnect", test_partial_inner_write_survives_outer_reconnect},
        {"all_fixed_body_sizes", test_all_fixed_body_sizes},
        {"producer_fence_includes_undrained_output", test_producer_fence_includes_undrained_output},
        {"native_record_validation", test_native_record_validation},
        {"assembler_fuzz", test_assembler_fuzz},
        {"parser_edge_cases", test_parser_edge_cases},
        {"journal_limits", test_journal_limits},
        {"receiver_digest_window_and_trim", test_receiver_digest_window_and_trim},
        {"inner_writer", test_inner_writer},
        {"challenge", test_challenge},
        {"episode_deadline_epoch_attempt_tombstone", test_episode_deadline_epoch_attempt_tombstone},
        {"episode_implicit_observation_and_expiry", test_episode_implicit_observation_and_expiry},
        {"client_episode", test_client_episode},
        {"backoff_and_heartbeat", test_backoff_and_heartbeat},
        {"crypto_helpers_and_budget", test_crypto_helpers_and_budget},
    };
    g_failures = 0;
    int failedTests = 0;
    for (const TestCase& t : tests) {
        const int before = g_failures;
        t.fn();
        const bool ok = g_failures == before;
        if (!ok) ++failedTests;
        std::printf("[AutoReconnectCore] %s %s\n", ok ? "PASS" : "FAIL", t.name);
    }
    std::printf("[AutoReconnectCore] %d tests, %d failed tests, %d failed checks\n",
                static_cast<int>(sizeof(tests) / sizeof(tests[0])), failedTests, g_failures);
    return g_failures;
}
