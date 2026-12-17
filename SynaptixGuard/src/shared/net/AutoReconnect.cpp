// AutoReconnect shared transport core - pure logic, see net/AutoReconnect.h for the contract.
#include "net/AutoReconnect.h"

#include <algorithm>
#include <cstring>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace AutoReconnect {

// =================================================================================================
// Errors / limits / budget
// =================================================================================================
const char* ErrName(Err e) {
    switch (e) {
    case Err::None: return "None";
    case Err::BadRecord: return "BadRecord";
    case Err::BadEnvelope: return "BadEnvelope";
    case Err::BufferLimit: return "BufferLimit";
    case Err::Gap: return "Gap";
    case Err::Conflict: return "Conflict";
    case Err::BadAck: return "BadAck";
    case Err::BadFence: return "BadFence";
    case Err::Overflow: return "Overflow";
    case Err::JournalGap: return "JournalGap";
    case Err::NoBarrier: return "NoBarrier";
    case Err::NotApplied: return "NotApplied";
    case Err::Expired: return "Expired";
    case Err::InvalidProof: return "InvalidProof";
    case Err::Busy: return "Busy";
    case Err::StaleEpoch: return "StaleEpoch";
    case Err::BadState: return "BadState";
    case Err::BadRecoveryId: return "BadRecoveryId";
    case Err::RandomFailure: return "RandomFailure";
    }
    return "Unknown";
}

Proto::CloseReason ToCloseReason(Err e) {
    switch (e) {
    case Err::BufferLimit: case Err::Overflow: return Proto::CloseReason::BufferLimit;
    case Err::Gap: case Err::JournalGap: return Proto::CloseReason::JournalGap;
    case Err::Expired: return Proto::CloseReason::Expired;
    case Err::InvalidProof: return Proto::CloseReason::InvalidProof;
    case Err::Busy: return Proto::CloseReason::Busy;
    case Err::StaleEpoch: return Proto::CloseReason::StaleEpoch;
    case Err::RandomFailure: return Proto::CloseReason::TLSFailure;
    default: return Proto::CloseReason::ProtocolError;
    }
}

uint32_t Limits::ClampGrace(uint32_t requestedMs) const {
    return (std::min)((std::max)(requestedMs, graceMinMs), graceMaxMs);
}

bool AggregateBudget::Reserve(uint64_t n) {
    uint64_t cur = used_.load(std::memory_order_relaxed);
    for (;;) {
        if (n > cap_ || cur > cap_ - n) return false;
        if (used_.compare_exchange_weak(cur, cur + n, std::memory_order_acq_rel, std::memory_order_relaxed))
            return true;
    }
}

void AggregateBudget::Release(uint64_t n) {
    uint64_t cur = used_.load(std::memory_order_relaxed);
    for (;;) {
        const uint64_t next = cur > n ? cur - n : 0;
        if (used_.compare_exchange_weak(cur, next, std::memory_order_acq_rel, std::memory_order_relaxed))
            return;
    }
}

// =================================================================================================
// Crypto helpers
// =================================================================================================
bool RandomBytes(uint8_t* out, size_t n) {
    if (n == 0) return true;
    if (!out || n > 0xFFFFFFFFu) return false;
    return BCRYPT_SUCCESS(BCryptGenRandom(nullptr, out, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

void SecureZero(void* p, size_t n) {
    volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) v[i] = 0;
}

bool ConstantTimeEqual(const void* a, const void* b, size_t n) {
    const volatile uint8_t* x = static_cast<const volatile uint8_t*>(a);
    const volatile uint8_t* y = static_cast<const volatile uint8_t*>(b);
    uint8_t diff = 0;
    for (size_t i = 0; i < n; ++i) diff = static_cast<uint8_t>(diff | (x[i] ^ y[i]));
    return diff == 0;
}

namespace {
struct Sha256Provider {
    BCRYPT_ALG_HANDLE alg = nullptr;
    ULONG objLen = 0;
    Sha256Provider() {
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) { alg = nullptr; return; }
        ULONG got = 0;
        if (!BCRYPT_SUCCESS(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen),
                                              sizeof(objLen), &got, 0))) {
            BCryptCloseAlgorithmProvider(alg, 0); alg = nullptr;
        }
    }
    // Process-lifetime handle: intentionally never closed (safe under DLL detach).
};
const Sha256Provider& Provider() {
    static const Sha256Provider p;
    return p;
}
} // namespace

bool Sha256(const uint8_t* data, size_t n, uint8_t out[32]) {
    memset(out, 0, 32);
    const Sha256Provider& p = Provider();
    if (!p.alg || n > 0xFFFFFFFFu) return false;
    std::vector<uint8_t> obj(p.objLen);
    BCRYPT_HASH_HANDLE h = nullptr;
    if (!BCRYPT_SUCCESS(BCryptCreateHash(p.alg, &h, obj.data(), p.objLen, nullptr, 0, 0))) return false;
    bool ok = true;
    if (n) ok = BCRYPT_SUCCESS(BCryptHashData(h, const_cast<PUCHAR>(data), static_cast<ULONG>(n), 0));
    if (ok) ok = BCRYPT_SUCCESS(BCryptFinishHash(h, out, 32, 0));
    BCryptDestroyHash(h);
    if (!ok) memset(out, 0, 32);
    return ok;
}

// =================================================================================================
// Native framing
// =================================================================================================
bool ValidateNativeRecord(const uint8_t* rec, size_t n, FrameMode mode, size_t maxRecord) {
    if (!rec) return false;
    if (maxRecord > kMaxNativeRecord) maxRecord = kMaxNativeRecord;
    const size_t minLen = mode == FrameMode::Plain ? kMinPlainRecord : kMinEncryptedRecord;
    if (n < minLen || n > maxRecord) return false;
    const size_t declared = static_cast<size_t>(rec[0]) | (static_cast<size_t>(rec[1]) << 8);
    return declared == n;
}

RecordAssembler::RecordAssembler(FrameMode mode, size_t maxRecord, size_t maxBuffered)
    : mode_(mode), maxRecord_((std::min)(maxRecord, kMaxNativeRecord)),
      maxBuffered_(maxBuffered ? maxBuffered : 2 * (std::min)(maxRecord, kMaxNativeRecord)) {}

void RecordAssembler::Reset() { buf_.clear(); off_ = 0; failed_ = Err::None; }

Err RecordAssembler::CheckPrefix() {
    if (Buffered() >= 2) {
        const size_t len = static_cast<size_t>(buf_[off_]) | (static_cast<size_t>(buf_[off_ + 1]) << 8);
        const size_t minLen = mode_ == FrameMode::Plain ? kMinPlainRecord : kMinEncryptedRecord;
        if (len < minLen || len > maxRecord_) failed_ = Err::BadRecord;
    }
    return failed_;
}

Err RecordAssembler::Feed(const uint8_t* data, size_t n) {
    if (failed_ != Err::None) return failed_;
    if (n == 0) return Err::None;
    if (!data) { failed_ = Err::BadRecord; return failed_; }
    if (Buffered() + n > maxBuffered_) { failed_ = Err::BufferLimit; return failed_; }
    if (off_ && off_ == buf_.size()) { buf_.clear(); off_ = 0; }
    buf_.insert(buf_.end(), data, data + n);
    return CheckPrefix();
}

ParseResult RecordAssembler::Next(std::vector<uint8_t>& record) {
    if (failed_ != Err::None) return ParseResult::Error;
    if (CheckPrefix() != Err::None) return ParseResult::Error;
    if (Buffered() < 2) return ParseResult::NeedMore;
    const size_t len = static_cast<size_t>(buf_[off_]) | (static_cast<size_t>(buf_[off_ + 1]) << 8);
    if (Buffered() < len) return ParseResult::NeedMore;
    record.assign(buf_.begin() + static_cast<std::ptrdiff_t>(off_), buf_.begin() + static_cast<std::ptrdiff_t>(off_ + len));
    off_ += len;
    if (off_ == buf_.size()) { buf_.clear(); off_ = 0; }
    else if (off_ >= 65536) { buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(off_)); off_ = 0; }
    return ParseResult::Message;
}

// =================================================================================================
// Envelope parser
// =================================================================================================
EnvelopeParser::EnvelopeParser(size_t maxBuffered)
    : maxBuffered_(maxBuffered ? maxBuffered : 2 * (Proto::HeaderSize + Proto::MaxBodyLength)) {}

void EnvelopeParser::Reset() { buf_.clear(); off_ = 0; failed_ = Err::None; pendingConsume_ = false; pendingSize_ = 0; }

Err EnvelopeParser::Feed(const uint8_t* data, size_t n) {
    // Release the previously returned message first (its body view is invalidated by Feed).
    if (pendingConsume_) { off_ += pendingSize_; pendingConsume_ = false; pendingSize_ = 0; }
    if (failed_ != Err::None) return failed_;
    if (off_ == buf_.size()) { buf_.clear(); off_ = 0; }
    else if (off_ >= 65536) { buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(off_)); off_ = 0; }
    if (n == 0) return Err::None;
    if (!data) { failed_ = Err::BadEnvelope; return failed_; }
    if (Buffered() + n > maxBuffered_) { failed_ = Err::BufferLimit; return failed_; }
    buf_.insert(buf_.end(), data, data + n);
    return Err::None;
}

ParseResult EnvelopeParser::Next(Proto::Header& h, ByteView& body) {
    if (pendingConsume_) { off_ += pendingSize_; pendingConsume_ = false; pendingSize_ = 0; }
    if (failed_ != Err::None) return ParseResult::Error;
    if (Buffered() < Proto::HeaderSize) return ParseResult::NeedMore;
    Proto::Header t;
    if (!Proto::DecodeHeader(buf_.data() + off_, Buffered(), t)) { failed_ = Err::BadEnvelope; return ParseResult::Error; }
    const size_t total = Proto::HeaderSize + static_cast<size_t>(t.bodyLength);
    if (Buffered() < total) return ParseResult::NeedMore;
    h = t;
    body.data = buf_.data() + off_ + Proto::HeaderSize;
    body.size = t.bodyLength;
    pendingConsume_ = true;
    pendingSize_ = total;
    return ParseResult::Message;
}

ParseResult EnvelopeParser::Next(Proto::Header& h, std::vector<uint8_t>& body) {
    ByteView v;
    const ParseResult r = Next(h, v);
    if (r == ParseResult::Message) body.assign(v.data, v.data + v.size);
    return r;
}

// =================================================================================================
// Journal
// =================================================================================================
Journal::Journal(FrameMode mode, uint64_t budgetBytes, size_t maxRecord, AggregateBudget* agg, uint64_t hardBytes)
    : mode_(mode), maxRecord_((std::min)(maxRecord, kMaxNativeRecord)),
      budget_((std::min)(budgetBytes, hardBytes)), agg_(agg) {}

Journal::~Journal() {
    if (agg_ && retained_) agg_->Release(retained_);
}

Err Journal::Append(const uint8_t* rec, size_t n, uint64_t* seqOut) {
    if (!ValidateNativeRecord(rec, n, mode_, maxRecord_)) return Err::BadRecord;
    if (last_ == UINT64_MAX) return Err::Overflow;
    if (retained_ + n > budget_) return Err::BufferLimit;
    if (agg_ && !agg_->Reserve(n)) return Err::BufferLimit;
    Entry e;
    e.seq = last_ + 1;
    e.end = producedBytes_ + n;
    e.data.assign(rec, rec + n);
    q_.push_back(std::move(e));
    last_ += 1;
    producedBytes_ += n;
    retained_ += n;
    if (seqOut) *seqOut = last_;
    return Err::None;
}

bool Journal::Get(uint64_t seq, RecordView& v) const {
    if (seq <= acked_ || seq > last_) return false;
    const Entry& e = q_[static_cast<size_t>(seq - acked_ - 1)];
    v.seq = e.seq; v.data = e.data.data(); v.size = e.data.size(); v.endOffset = e.end;
    return true;
}

bool Journal::NextToSend(RecordView& v) const {
    const uint64_t s = sendSeq_ > acked_ ? sendSeq_ : acked_ + 1;
    if (s > last_) return false;
    return Get(s, v);
}

Err Journal::MarkSent(uint64_t seq) {
    if (seq == 0 || seq > last_) return Err::BadState;
    if (seq > sentHigh_) sentHigh_ = seq;
    sendSeq_ = seq + 1;
    return Err::None;
}

Err Journal::Ack(uint64_t seq) {
    if (seq < acked_ || seq > sentHigh_) return Err::BadAck;
    uint64_t freed = 0;
    while (!q_.empty() && q_.front().seq <= seq) {
        ackedBytes_ = q_.front().end;
        freed += q_.front().data.size();
        q_.pop_front();
    }
    retained_ -= freed;
    if (agg_ && freed) agg_->Release(freed);
    acked_ = seq;
    if (sendSeq_ <= acked_) sendSeq_ = acked_ + 1;
    return Err::None;
}

Err Journal::Resume(uint64_t peerDelivered) {
    if (peerDelivered < acked_) return Err::JournalGap;
    if (peerDelivered > sentHigh_) return Err::BadAck;
    const Err e = Ack(peerDelivered);
    if (e != Err::None) return e;
    RewindForReplay();
    return Err::None;
}

bool Journal::EndOffset(uint64_t seq, uint64_t& bytes) const {
    if (seq == acked_) { bytes = ackedBytes_; return true; }
    RecordView v;
    if (!Get(seq, v)) return false;
    bytes = v.endOffset;
    return true;
}

bool Journal::VerifyFence(const Fence& f) const {
    if (f.records == 0) return f.bytes == 0;
    uint64_t b = 0;
    return EndOffset(f.records, b) && b == f.bytes;
}

void Journal::ForceLastSeqForTest(uint64_t lastSeq) {
    if (!q_.empty()) return;
    last_ = acked_ = sentHigh_ = lastSeq;
    sendSeq_ = lastSeq + 1;
}

// =================================================================================================
// Receiver
// =================================================================================================
Receiver::Receiver(FrameMode mode, uint64_t unappliedBudget, size_t maxRecord, size_t digestWindow)
    : mode_(mode), maxRecord_((std::min)(maxRecord, kMaxNativeRecord)), budget_(unappliedBudget), window_(digestWindow) {}

Err Receiver::Receive(uint64_t seq, const uint8_t* rec, size_t n, bool* isNew) {
    if (isNew) *isNew = false;
    if (!rec || n == 0 || n > maxRecord_) return Err::BadRecord;
    if (seq == 0) return Err::Gap;
    if (seq <= accepted_) {
        // Already accepted: identical => ignore; conflicting inside the digest window => terminal.
        if (!digests_.empty() && seq >= digests_.front().seq) {
            uint8_t d[32];
            if (!Sha256(rec, n, d)) return Err::RandomFailure;
            const Dig& g = digests_[static_cast<size_t>(seq - digests_.front().seq)];
            if (!ConstantTimeEqual(g.d, d, 32)) return Err::Conflict;
        }
        return Err::None;
    }
    if (accepted_ == UINT64_MAX) return Err::Overflow;
    if (seq != accepted_ + 1) return Err::Gap;
    if (!ValidateNativeRecord(rec, n, mode_, maxRecord_)) return Err::BadRecord;
    if ((acceptedBytes_ - appliedBytes_) + n > budget_) return Err::BufferLimit;
    Dig g;
    g.seq = seq;
    if (!Sha256(rec, n, g.d)) return Err::RandomFailure;
    accepted_ = seq;
    acceptedBytes_ += n;
    ends_.push_back(acceptedBytes_);
    if (window_) {
        digests_.push_back(g);
        while (digests_.size() > window_) digests_.pop_front();
    }
    if (isNew) *isNew = true;
    return Err::None;
}

bool Receiver::BoundaryBytes(uint64_t records, uint64_t& bytes) const {
    if (records < baseRecord_ || records > accepted_) return false;
    bytes = records == baseRecord_ ? baseBytes_ : ends_[static_cast<size_t>(records - baseRecord_ - 1)];
    return true;
}

bool Receiver::VerifyFence(const Fence& f) const {
    if (f.records == 0) return f.bytes == 0;
    uint64_t b = 0;
    return BoundaryBytes(f.records, b) && b == f.bytes;
}

void Receiver::Trim() {
    uint64_t target = applied_;
    if (pinned_ && pinRecord_ < target) target = pinRecord_;
    while (baseRecord_ < target && !ends_.empty()) {
        baseBytes_ = ends_.front();
        ends_.pop_front();
        ++baseRecord_;
    }
}

Err Receiver::MarkApplied(uint64_t recordCount) {
    if (recordCount < applied_ || recordCount > accepted_) return Err::BadFence;
    uint64_t b = 0;
    if (!BoundaryBytes(recordCount, b)) return Err::BadFence;
    applied_ = recordCount;
    appliedBytes_ = b;
    Trim();
    return Err::None;
}

Err Receiver::MarkAppliedBytes(uint64_t absBytes, uint64_t* appliedRecords) {
    if (absBytes < appliedBytes_ || absBytes > acceptedBytes_) return Err::BadFence;
    const size_t idx = static_cast<size_t>(std::upper_bound(ends_.begin(), ends_.end(), absBytes) - ends_.begin());
    const uint64_t k = baseRecord_ + idx;
    const Err e = MarkApplied(k < applied_ ? applied_ : k);
    if (e == Err::None && appliedRecords) *appliedRecords = applied_;
    return e;
}

Err Receiver::PinFence(uint64_t records) {
    if (records < baseRecord_ || records > accepted_) return Err::BadFence;
    pinned_ = true;
    pinRecord_ = records;
    return Err::None;
}

void Receiver::UnpinFence() {
    pinned_ = false;
    Trim();
}

// =================================================================================================
// InnerWriter / InboundPipe
// =================================================================================================
InnerWriter::InnerWriter(FrameMode mode, size_t maxRecord, uint64_t maxQueuedBytes)
    : mode_(mode), maxRecord_((std::min)(maxRecord, kMaxNativeRecord)), maxQueued_(maxQueuedBytes) {}

Err InnerWriter::Offer(uint64_t seq, const uint8_t* rec, size_t n, OfferResult* r) {
    if (seq == 0) return Err::Gap;
    if (seq <= delivered_) {
        if (r) *r = OfferResult::DuplicateDelivered;
        return Err::None;
    }
    if (seq <= lastQueued_) {
        const Entry& e = q_[static_cast<size_t>(seq - q_.front().seq)];
        if (e.data.size() != n || !rec || memcmp(e.data.data(), rec, n) != 0) return Err::Conflict;
        if (r) *r = OfferResult::DuplicateStaged;
        return Err::None;
    }
    if (seq != lastQueued_ + 1) return Err::Gap;
    if (!ValidateNativeRecord(rec, n, mode_, maxRecord_)) return Err::BadRecord;
    if (queuedBytes_ + n > maxQueued_) return Err::BufferLimit;
    Entry e;
    e.seq = seq;
    e.data.assign(rec, rec + n);
    q_.push_back(std::move(e));
    lastQueued_ = seq;
    queuedBytes_ += n;
    if (r) *r = OfferResult::Queued;
    return Err::None;
}

ByteView InnerWriter::Pending() const {
    ByteView v;
    if (!q_.empty()) {
        v.data = q_.front().data.data() + cursor_;
        v.size = q_.front().data.size() - cursor_;
    }
    return v;
}

bool InnerWriter::OnWritten(size_t n, Err* e) {
    if (e) *e = Err::None;
    if (q_.empty() || n > q_.front().data.size() - cursor_) {
        if (e) *e = Err::BadState;
        return false;
    }
    cursor_ += n;
    if (cursor_ != q_.front().data.size()) return false;
    delivered_ = q_.front().seq;
    deliveredBytes_ += cursor_;
    queuedBytes_ -= cursor_;
    q_.pop_front();
    cursor_ = 0;
    return true;
}

InboundPipe::InboundPipe(FrameMode mode, uint64_t unappliedBudget, size_t maxRecord, size_t digestWindow)
    : rx(mode, unappliedBudget, maxRecord, digestWindow), writer(mode, maxRecord, unappliedBudget) {}

Err InboundPipe::OnData(uint64_t seq, const uint8_t* rec, size_t n) {
    bool isNew = false;
    const Err e = rx.Receive(seq, rec, n, &isNew);
    if (e != Err::None || !isNew) return e;
    return writer.Offer(seq, rec, n);
}

// =================================================================================================
// Challenge
// =================================================================================================
bool Challenge::Issue(uint64_t nowMs, uint64_t remainingGraceMs, uint32_t ttlMs, RandomFn rng) {
    active_ = false;
    SecureZero(nonce_, sizeof(nonce_));
    if (!(rng ? rng : &RandomBytes)(nonce_, sizeof(nonce_))) return false;
    const uint64_t ttl = (std::min<uint64_t>)(ttlMs, remainingGraceMs);
    expiresMs_ = nowMs + ttl;
    active_ = true;
    return true;
}

uint32_t Challenge::RemainingMs(uint64_t nowMs) const {
    if (!active_ || nowMs >= expiresMs_) return 0;
    return static_cast<uint32_t>((std::min<uint64_t>)(expiresMs_ - nowMs, 0xFFFFFFFFu));
}

bool Challenge::Consume(const uint8_t* nonce, uint64_t nowMs) {
    const bool eq = nonce && ConstantTimeEqual(nonce_, nonce, sizeof(nonce_));
    const bool ok = active_ && nowMs < expiresMs_ && eq;
    Clear(); // single use: every attempt burns the challenge
    return ok;
}

void Challenge::Clear() {
    SecureZero(nonce_, sizeof(nonce_));
    active_ = false;
    expiresMs_ = 0;
}

// =================================================================================================
// Episode (server-side recovery)
// =================================================================================================
Proto::Phase ToWirePhase(Stage s) {
    switch (s) {
    case Stage::Active: return Proto::Phase::Active;
    case Stage::Grace: return Proto::Phase::Grace;
    case Stage::Authenticating: return Proto::Phase::Authenticating;
    case Stage::CatchingUp: return Proto::Phase::CatchingUp;
    case Stage::ReadyPending: return Proto::Phase::ReadyPending;
    case Stage::Closing: return Proto::Phase::Closing;
    }
    return Proto::Phase::Closing;
}

Episode::Episode(const uint8_t* secret, uint64_t nativeIdentity, uint32_t graceMs)
    : nativeIdentity_(nativeIdentity), graceMs_(graceMs) {
    memset(secret_, 0, sizeof(secret_));
    memset(attempt_, 0, sizeof(attempt_));
    if (secret) memcpy(secret_, secret, sizeof(secret_));
    else secretCleared_ = true;
}

Episode::~Episode() { SecureZero(secret_, sizeof(secret_)); }

bool Episode::SecretCleared() const {
    for (size_t i = 0; i < sizeof(secret_); ++i) if (secret_[i]) return false;
    return secretCleared_;
}

bool Episode::Lose(uint64_t nowMs) {
    if (closed_) return false;
    inputOpen_ = false;
    attached_ = false;
    const bool fresh = !hasDeadline_ || observed_;
    if (fresh) {
        ++recoveryId_;
        deadlineMs_ = nowMs + graceMs_;
        hasDeadline_ = true;
        committed_ = observed_ = false;
        hasInFence_ = hasOutFence_ = false;
        inFence_ = outFence_ = Fence();
        satisfied_ = readyAcked_ = opened_ = openAcked_ = false;
    }
    return fresh;
}

void Episode::DetachOwner() { attached_ = false; inputOpen_ = false; }

uint32_t Episode::RemainingMs(uint64_t nowMs) const {
    if (!hasDeadline_ || nowMs >= deadlineMs_) return 0;
    return static_cast<uint32_t>((std::min<uint64_t>)(deadlineMs_ - nowMs, 0xFFFFFFFFu));
}

Stage Episode::CurrentStage() const {
    if (closed_) return Stage::Closing;
    if (!hasDeadline_) return Stage::Active;
    if (!attached_) return Stage::Grace;
    if (committed_) return Stage::Active;
    if (satisfied_) return Stage::ReadyPending;
    return Stage::CatchingUp;
}

Err Episode::Resume(uint64_t nowMs, Challenge& challenge, const ResumeRequest& req, ResumeOutcome& out) {
    out = ResumeOutcome();
    out.epoch = epoch_;
    out.recoveryId = recoveryId_;
    if (closed_) return Err::Expired;
    if (hasDeadline_ && nowMs >= deadlineMs_) return Err::Expired;
    // Both proofs are always evaluated (no early exit) and the challenge is always burned.
    const bool nonceOk = challenge.Consume(req.nonce, nowMs);
    const bool secretOk = req.secret && !secretCleared_ && ConstantTimeEqual(secret_, req.secret, sizeof(secret_));
    if (!(nonceOk && secretOk)) return Err::InvalidProof;
    if (!hasDeadline_) return Err::Busy; // authenticated, but the server has not detected loss: owner still healthy
    if (!req.attemptId) return Err::InvalidProof;
    const bool sameAttempt = hasAttempt_ && ConstantTimeEqual(attempt_, req.attemptId, sizeof(attempt_));
    if (sameAttempt && epoch_ > 0 && req.expectedEpoch == epoch_ - 1) {
        attached_ = true; // lost Resumed: same attempt retrieves the same outcome, no new epoch
        out.idempotentReplay = true;
    } else {
        if (req.expectedEpoch != epoch_) return Err::StaleEpoch;
        if (attached_) return Err::Busy;  // healthy owner is never displaced by presenting the secret
        if (epoch_ == UINT32_MAX) return Err::Overflow;
        ++epoch_;
        memcpy(attempt_, req.attemptId, sizeof(attempt_));
        hasAttempt_ = true;
        attached_ = true;
    }
    out.epoch = epoch_;
    out.recoveryId = recoveryId_;
    out.remainingMs = RemainingMs(nowMs);
    out.committedEpisode = committed_;
    return Err::None;
}

Err Episode::SetInputFence(uint64_t recoveryId, const Fence& c2s) {
    if (closed_) return Err::Expired;
    if (lastCommittedId_ && recoveryId == lastCommittedId_ && recoveryId != recoveryId_) return Err::None;
    if (recoveryId != recoveryId_ || !hasDeadline_) return Err::BadRecoveryId;
    if (hasInFence_) return c2s == inFence_ ? Err::None : Err::BadFence;
    inFence_ = c2s;
    hasInFence_ = true;
    return Err::None;
}

Err Episode::SetOutputFence(uint64_t recoveryId, const Fence& s2c) {
    if (closed_) return Err::Expired;
    if (lastCommittedId_ && recoveryId == lastCommittedId_ && recoveryId != recoveryId_) return Err::None;
    if (recoveryId != recoveryId_ || !hasDeadline_) return Err::BadRecoveryId;
    if (hasOutFence_) return s2c == outFence_ ? Err::None : Err::BadFence;
    outFence_ = s2c;
    hasOutFence_ = true;
    return Err::None;
}

Err Episode::CheckCommit(const Fence& c2sApplied, const Fence& s2cApplied) const {
    if (!HasFences()) return Err::NoBarrier;
    if (!FenceCovered(c2sApplied, inFence_) || !FenceCovered(s2cApplied, outFence_)) return Err::NotApplied;
    return Err::None;
}

Err Episode::OnApplied(uint64_t recoveryId, uint64_t s2cAppliedRecord, uint64_t c2sFenceRecord,
                       const Fence& serverC2sApplied) {
    if (closed_) return Err::Expired;
    if (recoveryId != recoveryId_) {
        return (lastCommittedId_ && recoveryId == lastCommittedId_) ? Err::None : Err::BadRecoveryId;
    }
    if (!hasDeadline_) return Err::BadState;
    if (!HasFences()) return Err::NoBarrier;
    if (c2sFenceRecord != inFence_.records) return Err::BadFence;
    Fence s2c;
    s2c.records = s2cAppliedRecord;
    s2c.bytes = s2cAppliedRecord >= outFence_.records ? outFence_.bytes : 0;
    const Err e = CheckCommit(serverC2sApplied, s2c);
    if (e != Err::None) return e;
    satisfied_ = true;
    return Err::None;
}

Err Episode::OnReadyAck(uint64_t recoveryId) {
    if (closed_) return Err::Expired;
    if (recoveryId != recoveryId_) {
        return (lastCommittedId_ && recoveryId == lastCommittedId_) ? Err::None : Err::BadRecoveryId;
    }
    if (!satisfied_) return Err::BadState;
    readyAcked_ = true;
    return Err::None;
}

Err Episode::BeginOpen() {
    if (closed_) return Err::Expired;
    if (!attached_ || !readyAcked_) return Err::BadState;
    opened_ = true;
    return Err::None;
}

Err Episode::OnOpenAck(uint64_t recoveryId) {
    if (closed_) return Err::Expired;
    if (recoveryId != recoveryId_) {
        return (lastCommittedId_ && recoveryId == lastCommittedId_) ? Err::None : Err::BadRecoveryId;
    }
    if (!opened_) return Err::BadState;
    openAcked_ = true;
    return Err::None;
}

Err Episode::Commit() {
    if (closed_) return Err::Expired;
    if (!attached_ || !(openAcked_ || committed_)) return Err::BadState;
    committed_ = true;
    lastCommittedId_ = recoveryId_;
    inputOpen_ = true;
    return Err::None;
}

Err Episode::OnCommitObserved(uint64_t recoveryId) {
    if (closed_) return Err::Expired;
    if (recoveryId != recoveryId_) {
        return (lastCommittedId_ && recoveryId == lastCommittedId_) ? Err::None : Err::BadRecoveryId;
    }
    if (!committed_) return Err::BadState; // early observation
    observed_ = true;
    hasDeadline_ = false;
    deadlineMs_ = 0;
    return Err::None;
}

void Episode::OnPostCommitData() {
    if (!closed_ && committed_ && !observed_) {
        observed_ = true;
        hasDeadline_ = false;
        deadlineMs_ = 0;
    }
}

bool Episode::Terminate() {
    if (closed_) return false;
    closed_ = true;
    inputOpen_ = false;
    attached_ = false;
    SecureZero(secret_, sizeof(secret_));
    secretCleared_ = true;
    ++cleanupCount_;
    return true;
}

// =================================================================================================
// ClientEpisode
// =================================================================================================
bool ClientEpisode::OnLinkLost(uint64_t nowMs, uint32_t graceMs) {
    inputOpen_ = false;
    if (hasDeadline_) return false; // same episode: deadline is never extended
    hasDeadline_ = true;
    deadlineMs_ = nowMs + graceMs;
    committed_ = false;
    return true;
}

Err ClientEpisode::OnResumed(uint64_t nowMs, uint32_t epoch, uint64_t recoveryId, uint32_t remainingMs) {
    if (epoch <= epoch_) return Err::StaleEpoch;
    const uint64_t srv = nowMs + remainingMs;
    if (!hasDeadline_) { hasDeadline_ = true; deadlineMs_ = srv; }
    else if (srv < deadlineMs_) deadlineMs_ = srv; // tighten only, never extend
    if (recoveryId != recoveryId_) committed_ = false;
    recoveryId_ = recoveryId;
    epoch_ = epoch;
    return Err::None;
}

Err ClientEpisode::OnCommit(uint64_t recoveryId) {
    if (recoveryId != recoveryId_) return Err::BadRecoveryId;
    committed_ = true;
    inputOpen_ = true;
    return Err::None;
}

void ClientEpisode::OnCommitObservedSent() {
    if (!committed_) return;
    hasDeadline_ = false;
    deadlineMs_ = 0;
}

uint32_t ClientEpisode::RemainingMs(uint64_t nowMs) const {
    if (!hasDeadline_ || nowMs >= deadlineMs_) return 0;
    return static_cast<uint32_t>((std::min<uint64_t>)(deadlineMs_ - nowMs, 0xFFFFFFFFu));
}

// =================================================================================================
// Backoff / heartbeat
// =================================================================================================
constexpr uint32_t Backoff::kBaseMs[4];

uint32_t Backoff::NextDelayMs(uint64_t remainingGraceMs) {
    if (remainingGraceMs == 0) return 0;
    const uint32_t base = kBaseMs[(std::min<uint32_t>)(attempt_, 3)];
    if (attempt_ != UINT32_MAX) ++attempt_;
    uint32_t r = 0;
    if (rng_) r = rng_();
    else { uint8_t b[4] = {}; RandomBytes(b, 4); r = uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24); }
    const int pct = static_cast<int>(r % 41u) - 20; // -20..+20
    const uint64_t d = static_cast<uint64_t>(base) * static_cast<uint64_t>(100 + pct) / 100u;
    return static_cast<uint32_t>((std::min<uint64_t>)(d, remainingGraceMs));
}

uint32_t Backoff::ConnectTimeoutMs(uint64_t remainingGraceMs, uint32_t connectTimeoutMs) {
    return static_cast<uint32_t>((std::min<uint64_t>)(connectTimeoutMs, remainingGraceMs));
}

uint32_t HeartbeatMonitor::Misses(uint64_t nowMs) const {
    if (interval_ == 0 || nowMs <= lastRx_) return 0;
    return static_cast<uint32_t>((std::min<uint64_t>)((nowMs - lastRx_) / interval_, 0xFFFFFFFFu));
}

} // namespace AutoReconnect
