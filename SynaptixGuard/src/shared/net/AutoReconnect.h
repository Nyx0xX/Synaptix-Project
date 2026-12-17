#pragma once
// AutoReconnect shared transport CORE (pure logic). Compiled into BOTH the client (Win32) and server (x64)
// DLLs and the standalone AutoReconnectTests target - one implementation, never copied.
//
// Scope: framing, envelope parsing, bounded replay journal, receiver/digest window, inner-write cursor,
// recovery (episode) state machine, crypto helpers, backoff/heartbeat. NO sockets, SSPI, native addresses,
// Lua, ImGui, threads or clocks live here: time is always passed in as `nowMs` (monotonic 64-bit
// milliseconds) so behaviour is deterministic and testable.
//
// Threading: no class below locks internally except AggregateBudget (atomic). The owner serialises access
// (one session mutex). No API throws; every failure is an `Err` value and every Err other than
// None/NeedMore is TERMINAL for that session/stream (the caller must Terminate/close; never "recover").
//
// Frozen semantics (python replay_model_test.py is the executable reference):
//   * Data seq starts at 1 per direction, never resets, never wraps (overflow == terminal).
//   * Header ACK = records fully written to the inner socket (InnerWriter::Delivered()).
//   * Applied = records consumed by the native dispatcher (Receiver::MarkApplied*). Different on purpose.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <atomic>
#include <functional>
#include <utility>
#include <vector>

#include "protocol/AutoReconnectProtocol.h"

namespace AutoReconnect {

namespace Proto = ::AutoReconnectProtocol;

// -------------------------------------------------------------------------------------------------
// Errors / results
// -------------------------------------------------------------------------------------------------
enum class Err : uint8_t {
    None = 0,
    BadRecord,    // native record length/min/max violation          -> ProtocolError
    BadEnvelope,  // magic/version/kind/flags/length/fixed-size       -> ProtocolError
    BufferLimit,  // journal/receiver/assembler/parser budget         -> BufferLimit
    Gap,          // sequence gap / seq 0                              -> JournalGap
    Conflict,     // conflicting duplicate of a retained record       -> ProtocolError
    BadAck,       // ACK outside [acked, sent]                         -> ProtocolError
    BadFence,     // applied/fence outside valid range or boundary mismatch -> ProtocolError
    Overflow,     // 64-bit sequence overflow (terminal, never wraps)  -> BufferLimit
    JournalGap,   // peer claims less than previously acked / missing history -> JournalGap
    NoBarrier,    // commit attempted without fences                   -> ProtocolError
    NotApplied,   // applied < fence on either direction               -> ProtocolError
    Expired,      // episode deadline passed / session terminated      -> Expired
    InvalidProof, // challenge or secret mismatch (generic)            -> InvalidProof
    Busy,         // healthy owner attached / no episode yet           -> Busy (retryable)
    StaleEpoch,   // expectedEpoch mismatch, different attempt        -> StaleEpoch (retryable)
    BadState,     // control out of order for the episode              -> ProtocolError
    BadRecoveryId,// control keyed by unknown recovery id              -> ProtocolError
    RandomFailure,// BCryptGenRandom / hash failure (fail-closed)      -> TLSFailure
};
const char* ErrName(Err e);
// Maps an error to the Close(reason) sent/logged for it.
Proto::CloseReason ToCloseReason(Err e);
inline bool Failed(Err e) { return e != Err::None; }

enum class ParseResult : uint8_t { NeedMore, Message, Error };

// Non-owning byte range. Valid only until the producing object's next mutating call.
struct ByteView {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

// -------------------------------------------------------------------------------------------------
// Limits (spec defaults, transport_design.md section 6) + aggregate budget
// -------------------------------------------------------------------------------------------------
struct Limits {
    size_t   maxRecord          = 65535;               // native record + TLS envelope payload
    uint64_t s2cJournalBytes    = 8ull << 20;          // per session S2C journal
    uint64_t c2sJournalBytes    = 1ull << 20;          // per session C2S journal
    uint64_t sessionHardBytes   = 16ull << 20;         // incl. staging; no journal may exceed it
    uint64_t aggregateBytes     = 256ull << 20;        // whole server (AggregateBudget cap)
    uint32_t graceMs            = 30000;               // default grace
    uint32_t graceMinMs         = 30000;
    uint32_t graceMaxMs         = 45000;
    uint32_t handshakeTimeoutMs = 5000;                // handshake + initial admission
    uint32_t provisionalGlobal  = 100;                 // provisional TLS handshakes
    uint32_t provisionalPerIp   = 4;
    uint32_t connectTimeoutMs   = 2000;                // per reconnect attempt (capped by remaining grace)
    uint32_t heartbeatMs        = 1000;
    uint32_t heartbeatMisses    = 3;
    uint32_t challengeTtlMs     = 5000;                // min(this, remaining grace)
    uint32_t candidateConfirmMs = 2000;                // unconfirmed outer candidate -> Grace
    size_t   digestWindow       = 256;                 // Receiver digest history (records)
    uint32_t ClampGrace(uint32_t requestedMs) const;   // into [graceMinMs, graceMaxMs]
};

// Thread-safe server-wide byte budget. Reserve is all-or-nothing (CAS); Release saturates at 0.
class AggregateBudget {
public:
    explicit AggregateBudget(uint64_t capBytes) : cap_(capBytes) {}
    bool Reserve(uint64_t n);
    void Release(uint64_t n);
    uint64_t Used() const { return used_.load(std::memory_order_relaxed); }
    uint64_t Cap() const { return cap_; }
private:
    const uint64_t cap_;
    std::atomic<uint64_t> used_{0};
};

// -------------------------------------------------------------------------------------------------
// Crypto / constant-time helpers (BCrypt only)
// -------------------------------------------------------------------------------------------------
bool RandomBytes(uint8_t* out, size_t n);                       // BCryptGenRandom; false => fail closed
using RandomFn = bool (*)(uint8_t*, size_t);                    // injectable RNG for tests
bool Sha256(const uint8_t* data, size_t n, uint8_t out[32]);    // false => out zeroed
bool ConstantTimeEqual(const void* a, const void* b, size_t n); // no early exit on content
void SecureZero(void* p, size_t n);

// -------------------------------------------------------------------------------------------------
// 1. Native record framing
// -------------------------------------------------------------------------------------------------
enum class FrameMode : uint8_t { Plain, Encrypted };
constexpr size_t kMinPlainRecord = 4;
constexpr size_t kMinEncryptedRecord = 3;
constexpr size_t kMaxNativeRecord = 65535;

// True iff [rec,rec+n) is exactly ONE complete native record: u16 LE total length at offset 0 == n,
// n >= min(mode), n <= maxRecord (<= 65535).
bool ValidateNativeRecord(const uint8_t* rec, size_t n, FrameMode mode, size_t maxRecord = kMaxNativeRecord);

// Reassembles complete native wire records from an arbitrary byte stream (inner socket reads).
// Fail-closed: a length prefix that can never be valid is rejected as soon as its 2 bytes are known.
// Bounded: at most `maxBuffered` unread bytes (default 2*maxRecord); Feed returns BufferLimit beyond it,
// so callers should drain Next() to NeedMore after every Feed (read chunks <= 64 KiB).
class RecordAssembler {
public:
    explicit RecordAssembler(FrameMode mode, size_t maxRecord = kMaxNativeRecord, size_t maxBuffered = 0);
    Err Feed(const uint8_t* data, size_t n);        // Err != None => sticky failure
    ParseResult Next(std::vector<uint8_t>& record); // Message: one complete record moved into `record`
    size_t Buffered() const { return buf_.size() - off_; }
    Err Failure() const { return failed_; }
    void Reset();
private:
    Err CheckPrefix();
    FrameMode mode_; size_t maxRecord_, maxBuffered_;
    std::vector<uint8_t> buf_; size_t off_ = 0; Err failed_ = Err::None;
};

// -------------------------------------------------------------------------------------------------
// 2. Envelope (ATCR) streaming parser: TLS records are NOT message boundaries.
// -------------------------------------------------------------------------------------------------
class EnvelopeParser {
public:
    // maxBuffered 0 => 2 * (HeaderSize + MaxBodyLength).
    explicit EnvelopeParser(size_t maxBuffered = 0);
    Err Feed(const uint8_t* data, size_t n);                    // BufferLimit if cap exceeded (sticky)
    // Message: `h` valid (DecodeHeader semantics + exact fixed body size), `body` points INTO the parser's
    // buffer and stays valid until the next Feed/Next/Reset. Error: BadEnvelope (sticky).
    ParseResult Next(Proto::Header& h, ByteView& body);
    ParseResult Next(Proto::Header& h, std::vector<uint8_t>& body); // copying convenience overload
    size_t Buffered() const { return buf_.size() - off_; }
    Err Failure() const { return failed_; }
    void Reset();
private:
    size_t maxBuffered_;
    std::vector<uint8_t> buf_; size_t off_ = 0; Err failed_ = Err::None;
    bool pendingConsume_ = false; size_t pendingSize_ = 0;
};

// -------------------------------------------------------------------------------------------------
// Fence = absolute (complete records, cumulative raw native bytes) boundary of one direction.
// -------------------------------------------------------------------------------------------------
struct Fence {
    uint64_t records = 0;
    uint64_t bytes = 0;
};
inline bool operator==(const Fence& a, const Fence& b) { return a.records == b.records && a.bytes == b.bytes; }
inline bool operator!=(const Fence& a, const Fence& b) { return !(a == b); }
// True when progress `applied` covers `fence` on BOTH records and bytes.
inline bool FenceCovered(const Fence& applied, const Fence& fence) {
    return applied.records >= fence.records && applied.bytes >= fence.bytes;
}

// -------------------------------------------------------------------------------------------------
// 3a. Sender journal (per direction). Retains payload until delivered-ACK. Memory bounded by `budget`.
// -------------------------------------------------------------------------------------------------
struct RecordView {
    uint64_t seq = 0;
    const uint8_t* data = nullptr;
    size_t size = 0;
    uint64_t endOffset = 0; // cumulative produced bytes through this record
};

class Journal {
public:
    // budget: max retained payload bytes (clamped by hardBytes). agg: optional server-wide budget.
    Journal(FrameMode mode, uint64_t budgetBytes, size_t maxRecord = kMaxNativeRecord,
            AggregateBudget* agg = nullptr, uint64_t hardBytes = 16ull << 20);
    ~Journal();
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;

    // Appends ONE complete native record (validated). seq starts at 1. Errors: BadRecord, BufferLimit
    // (journal/aggregate budget), Overflow (seq would wrap).
    Err Append(const uint8_t* rec, size_t n, uint64_t* seqOut = nullptr);

    // Replay/transmit cursor. NextToSend returns the record at the cursor (false when caught up);
    // MarkSent(seq) records that seq went on the wire (advances cursor, raises the sent prefix).
    bool NextToSend(RecordView& v) const;
    Err MarkSent(uint64_t seq);
    void RewindForReplay() { sendSeq_ = acked_ + 1; }   // after outer reconnect: resend from ack+1
    bool Get(uint64_t seq, RecordView& v) const;        // retained record (acked+1..last)

    // Cumulative delivered-ACK. Rejects seq < acked or seq > sent prefix (BadAck). Trims payload.
    Err Ack(uint64_t seq);
    // Resume: peer reports its delivered count. < acked => JournalGap, > sent => BadAck. Then Ack +
    // RewindForReplay.
    Err Resume(uint64_t peerDelivered);

    uint64_t LastSeq() const { return last_; }          // records produced
    uint64_t AckedSeq() const { return acked_; }
    uint64_t SentSeq() const { return sentHigh_; }
    uint64_t ProducedBytes() const { return producedBytes_; }
    uint64_t AckedBytes() const { return ackedBytes_; }
    uint64_t RetainedBytes() const { return retained_; }
    size_t   RetainedCount() const { return q_.size(); }
    Fence    ProducedFence() const { return Fence{last_, producedBytes_}; }
    // Boundary lookup for acked..last (acked uses the scalar). false if trimmed/out of range.
    bool EndOffset(uint64_t seq, uint64_t& bytes) const;
    // Compares a supplied (records,bytes) with recorded boundaries; fence (0,0) is legal.
    bool VerifyFence(const Fence& f) const;
    // TESTING ONLY: valid while empty; makes the next seq = lastSeq + 1 (to exercise overflow).
    void ForceLastSeqForTest(uint64_t lastSeq);

private:
    struct Entry { uint64_t seq; uint64_t end; std::vector<uint8_t> data; };
    FrameMode mode_; size_t maxRecord_; uint64_t budget_; AggregateBudget* agg_;
    std::deque<Entry> q_;
    uint64_t last_ = 0, acked_ = 0, sentHigh_ = 0, sendSeq_ = 1;
    uint64_t producedBytes_ = 0, ackedBytes_ = 0, retained_ = 0;
};

// -------------------------------------------------------------------------------------------------
// 3b. Receiver (per direction): ordering, dedupe, bounded digest window, applied fence + byte metadata.
// -------------------------------------------------------------------------------------------------
class Receiver {
public:
    // unappliedBudget: max (acceptedBytes - appliedBytes + n). The owner MUST call MarkApplied*/progress
    // so this budget (and the record-end metadata) is released.
    Receiver(FrameMode mode, uint64_t unappliedBudget, size_t maxRecord = kMaxNativeRecord,
             size_t digestWindow = 256);

    // seq == accepted+1 -> accepted (*isNew = true; caller forwards the record ONCE).
    // seq <= accepted   -> identical (or below digest window) => ignored (*isNew = false, Err::None);
    //                      conflicting inside window => Conflict.
    // Gap/seq 0 => Gap; bad length => BadRecord; budget => BufferLimit; wrap => Overflow.
    Err Receive(uint64_t seq, const uint8_t* rec, size_t n, bool* isNew = nullptr);

    uint64_t Accepted() const { return accepted_; }             // python `delivered`
    uint64_t AcceptedBytes() const { return acceptedBytes_; }
    Fence    AcceptedFence() const { return Fence{accepted_, acceptedBytes_}; }
    Fence    AppliedFence() const { return Fence{applied_, appliedBytes_}; } // scalars
    size_t   DigestCount() const { return digests_.size(); }
    size_t   MetadataCount() const { return ends_.size(); }      // record-end entries retained

    // python `apply`: applied <= count <= accepted else BadFence.
    Err MarkApplied(uint64_t recordCount);
    // Byte-driven progress (client: cumulative bytes consumed by the native recv loop): applies every
    // COMPLETE record whose end <= absBytes. *appliedRecords receives the new applied count.
    Err MarkAppliedBytes(uint64_t absBytes, uint64_t* appliedRecords = nullptr);

    // Boundary lookup for records in [metadataBase, accepted]; false if trimmed.
    bool BoundaryBytes(uint64_t records, uint64_t& bytes) const;
    bool VerifyFence(const Fence& f) const;                      // supplied pair vs recorded boundary
    // Pins boundary metadata from `records` upward (active recovery fence) until Unpin/termination.
    Err PinFence(uint64_t records);
    void UnpinFence();

private:
    void Trim();
    struct Dig { uint64_t seq; uint8_t d[32]; };
    FrameMode mode_; size_t maxRecord_; uint64_t budget_; size_t window_;
    uint64_t accepted_ = 0, acceptedBytes_ = 0, applied_ = 0, appliedBytes_ = 0;
    uint64_t baseRecord_ = 0, baseBytes_ = 0; // boundary of ends_.front()-1
    std::deque<uint64_t> ends_;               // end offsets of records baseRecord_+1..accepted_
    std::deque<Dig> digests_;
    bool pinned_ = false; uint64_t pinRecord_ = 0;
};

// -------------------------------------------------------------------------------------------------
// 4. InnerWriter: queue of accepted whole records; the HEAD is the "staged" record with a persistent
//    partial-write cursor that survives outer reconnects. ACK (Delivered) advances ONLY when every byte
//    of the head has been written. Duplicate seq never creates a second writer.
// -------------------------------------------------------------------------------------------------
enum class OfferResult : uint8_t { Queued, DuplicateStaged, DuplicateDelivered };

class InnerWriter {
public:
    InnerWriter(FrameMode mode, size_t maxRecord = kMaxNativeRecord, uint64_t maxQueuedBytes = 16ull << 20);
    // seq == lastQueued+1 -> Queued. seq <= delivered -> DuplicateDelivered. seq still queued ->
    // compared bytewise: equal => DuplicateStaged, else Conflict. Gap => Gap. Over cap => BufferLimit.
    Err Offer(uint64_t seq, const uint8_t* rec, size_t n, OfferResult* r = nullptr);
    bool HasPending() const { return !q_.empty(); }
    // Remaining unwritten bytes of the staged head record (after the cursor).
    ByteView Pending() const;
    // `n` bytes of Pending() were written to the inner socket (n may be partial). n > pending => BadState.
    // Returns true when this call completed the head (Delivered() advanced).
    bool OnWritten(size_t n, Err* e = nullptr);
    uint64_t Delivered() const { return delivered_; }   // THE ACK value (records fully written)
    uint64_t StagedSeq() const { return q_.empty() ? 0 : q_.front().seq; }
    size_t   StagedCursor() const { return cursor_; }
    uint64_t DeliveredBytes() const { return deliveredBytes_; }
    uint64_t QueuedBytes() const { return queuedBytes_; }
    uint64_t LastQueuedSeq() const { return lastQueued_; }
private:
    struct Entry { uint64_t seq; std::vector<uint8_t> data; };
    FrameMode mode_; size_t maxRecord_; uint64_t maxQueued_;
    std::deque<Entry> q_; size_t cursor_ = 0;
    uint64_t delivered_ = 0, deliveredBytes_ = 0, lastQueued_ = 0, queuedBytes_ = 0;
};

// Convenience wiring of one receive direction: Receiver (validation/digest/applied) + InnerWriter.
class InboundPipe {
public:
    InboundPipe(FrameMode mode, uint64_t unappliedBudget, size_t maxRecord = kMaxNativeRecord,
                size_t digestWindow = 256);
    // Data(seq,rec): Receiver validates, then (if new) the InnerWriter queues it. Duplicates are no-ops.
    Err OnData(uint64_t seq, const uint8_t* rec, size_t n);
    Receiver rx;
    InnerWriter writer;
    uint64_t AckValue() const { return writer.Delivered(); }     // header ACK / Resumed.serverDelivered
};

// -------------------------------------------------------------------------------------------------
// 5. Recovery: single-use challenge + server-side Episode + client-side ClientEpisode
// -------------------------------------------------------------------------------------------------
// Per-connection single-use nonce; expires after min(ttl, remaining grace).
class Challenge {
public:
    // Generates 32 random bytes. false => RandomFailure (fail closed).
    bool Issue(uint64_t nowMs, uint64_t remainingGraceMs, uint32_t ttlMs = 5000, RandomFn rng = nullptr);
    const uint8_t* Nonce() const { return nonce_; }
    uint32_t RemainingMs(uint64_t nowMs) const;                  // for Challenge.remainingMs
    // Single use: true once, only if issued, unexpired and nonce equal (constant time). Always burns.
    bool Consume(const uint8_t* nonce, uint64_t nowMs);
    bool Active() const { return active_; }
    void Clear();
private:
    uint8_t nonce_[Proto::NonceSize] = {};
    uint64_t expiresMs_ = 0; bool active_ = false;
};

struct ResumeRequest {
    const uint8_t* secret;      // 32 bytes (ResumeProof)
    const uint8_t* attemptId;   // 16 bytes
    uint32_t expectedEpoch;     // ResumeHello.expectedEpoch
    const uint8_t* nonce;       // 32 bytes (ResumeProof.nonce)
};
struct ResumeOutcome {
    uint32_t epoch = 0;          // adopted epoch (Err::None) or CURRENT epoch for Busy/StaleEpoch Close headers
    uint64_t recoveryId = 0;
    uint32_t remainingMs = 0;
    bool idempotentReplay = false; // lost-Resumed retry of the same attempt
    bool committedEpisode = false; // episode already committed: repeat Commit (no new mutation)
};

enum class Stage : uint8_t { Active, Grace, Authenticating, CatchingUp, ReadyPending, Closing };
Proto::Phase ToWirePhase(Stage s);

// Server-side recovery state for one armed session (python `Recovery`, extended).
class Episode {
public:
    // secret: 32 bytes (copied; zeroized on Terminate/destruction).
    Episode(const uint8_t* secret, uint64_t nativeIdentity = 0, uint32_t graceMs = 30000);
    ~Episode();
    Episode(const Episode&) = delete;
    Episode& operator=(const Episode&) = delete;

    // Outer link lost. Detaches the owner and closes input. Starts a NEW episode (new recoveryId,
    // deadline = now+grace) ONLY if none is active or the previous one was CommitObserved; otherwise the
    // existing deadline is NEVER extended (retries, catch-up, lost Commit). Returns true if a new episode began.
    bool Lose(uint64_t nowMs);
    void SetGraceMs(uint32_t graceMs) { graceMs_ = graceMs; } // applies to the NEXT new episode only

    // Authenticated resume (see ResumeRequest). Order: Expired -> challenge -> secret -> ownership.
    // Errors: Expired (terminal), InvalidProof (terminal, generic), Busy / StaleEpoch (retryable; out.epoch
    // = current), Busy also when no episode exists yet (healthy owner may still be attached).
    Err Resume(uint64_t nowMs, Challenge& challenge, const ResumeRequest& req, ResumeOutcome& out);
    // Candidate not confirmed (Resumed lost / 2 s timeout): back to Grace, deadline untouched, epoch kept so
    // the same attempt can retrieve its outcome.
    void DetachOwner();
    // Late worker completions must carry the epoch (and optionally recoveryId) they started under.
    bool AcceptWorkerCompletion(uint32_t epoch) const { return !closed_ && epoch == epoch_; }
    bool AcceptWorkerCompletion(uint32_t epoch, uint64_t recoveryId) const {
        return AcceptWorkerCompletion(epoch) && recoveryId == recoveryId_;
    }

    // Fences (persist across re-Grace within the episode; reset only by a new episode).
    Err SetInputFence(uint64_t recoveryId, const Fence& c2s);     // from InputFence
    Err SetOutputFence(uint64_t recoveryId, const Fence& s2c);    // server's own S2C producer fence
    // python commit(): both directions applied >= fences (records AND bytes). NoBarrier / NotApplied.
    Err CheckCommit(const Fence& c2sApplied, const Fence& s2cApplied) const;
    // Applied(recoveryId, s2cAppliedRecord, c2sFenceRecord) from the client. Validates ids, echoed c2s fence
    // record, s2c applied >= fence, and server's own C2S applied progress -> ReadyPending (send Ready).
    // Idempotent once satisfied.
    Err OnApplied(uint64_t recoveryId, uint64_t s2cAppliedRecord, uint64_t c2sFenceRecord,
                  const Fence& serverC2sApplied);
    Err OnReadyAck(uint64_t recoveryId);          // idempotent (also for the committed tombstone id)
    Err BeginOpen();                              // after ReadyAck: transition Active, send Open (idempotent)
    Err OnOpenAck(uint64_t recoveryId);           // idempotent
    Err Commit();                                 // after OpenAck: input opens; episode committed (idempotent)
    Err OnCommitObserved(uint64_t recoveryId);    // idempotent; clears deadline; next loss => new episode
    // First native Data after Commit == implicit CommitObserved (honest gated client cannot send earlier).
    void OnPostCommitData();

    // Terminal cleanup EXACTLY once. Returns true only on the first call. Zeroizes the secret.
    bool Terminate();

    // ---- queries
    bool Closed() const { return closed_; }
    uint32_t CleanupCount() const { return cleanupCount_; }
    bool SecretCleared() const;
    bool InputOpen() const { return inputOpen_; }
    uint32_t CurrentEpoch() const { return epoch_; }
    uint64_t RecoveryId() const { return recoveryId_; }
    uint64_t LastCommittedRecoveryId() const { return lastCommittedId_; }
    bool HasEpisode() const { return hasDeadline_; }
    bool Committed() const { return committed_; }
    bool Observed() const { return observed_; }
    bool OwnerAttached() const { return attached_; }
    bool HasFences() const { return hasInFence_ && hasOutFence_; }
    Fence InputFenceValue() const { return inFence_; }
    Fence OutputFenceValue() const { return outFence_; }
    uint64_t DeadlineMs() const { return deadlineMs_; }          // absolute monotonic, 0 if none
    bool Expired(uint64_t nowMs) const { return hasDeadline_ && nowMs >= deadlineMs_; }
    uint32_t RemainingMs(uint64_t nowMs) const;                  // 0 when none/expired
    Stage CurrentStage() const;
    Proto::Phase CurrentPhase() const { return ToWirePhase(CurrentStage()); }
    uint64_t NativeIdentity() const { return nativeIdentity_; }  // opaque, never taken from client fields

private:
    bool KnownId(uint64_t id) const { return id == recoveryId_ || (lastCommittedId_ != 0 && id == lastCommittedId_); }
    uint8_t secret_[Proto::SecretSize]; bool secretCleared_ = false;
    uint8_t attempt_[Proto::AttemptIdSize]; bool hasAttempt_ = false;
    uint64_t nativeIdentity_; uint32_t graceMs_;
    uint32_t epoch_ = 1; uint64_t recoveryId_ = 0, lastCommittedId_ = 0;
    uint64_t deadlineMs_ = 0; bool hasDeadline_ = false;
    bool attached_ = false, inputOpen_ = true, closed_ = false; uint32_t cleanupCount_ = 0;
    Fence inFence_, outFence_; bool hasInFence_ = false, hasOutFence_ = false;
    bool satisfied_ = false, readyAcked_ = false, opened_ = false, openAcked_ = false;
    bool committed_ = false, observed_ = false;
};

// Client-side mirror (input gate, never-extended deadline, adopted epoch). Server stays authoritative.
class ClientEpisode {
public:
    // Link lost locally: input blocked immediately; new episode only if none active / previous observed.
    bool OnLinkLost(uint64_t nowMs, uint32_t graceMs);
    // Resumed(recoveryId, remainingMs) with header epoch: tightens (never extends) the deadline.
    Err OnResumed(uint64_t nowMs, uint32_t epoch, uint64_t recoveryId, uint32_t remainingMs);
    Err OnCommit(uint64_t recoveryId);            // input opens; idempotent
    void OnCommitObservedSent();                  // CommitObserved written: episode over
    bool InputOpen() const { return inputOpen_; }
    bool Expired(uint64_t nowMs) const { return hasDeadline_ && nowMs >= deadlineMs_; }
    uint32_t RemainingMs(uint64_t nowMs) const;
    uint32_t ExpectedEpoch() const { return epoch_; }   // ResumeHello.expectedEpoch (last adopted)
    void AdoptInitialEpoch(uint32_t e) { epoch_ = e; }  // Created => epoch 1
    uint64_t RecoveryId() const { return recoveryId_; }
    bool HasEpisode() const { return hasDeadline_; }
    uint64_t DeadlineMs() const { return deadlineMs_; }
private:
    uint32_t epoch_ = 1; uint64_t recoveryId_ = 0, deadlineMs_ = 0;
    bool hasDeadline_ = false, inputOpen_ = true, committed_ = false;
};

// -------------------------------------------------------------------------------------------------
// 7. Retry / heartbeat helpers
// -------------------------------------------------------------------------------------------------
// 0.5 / 1.5 / 3 / 5 s (last repeats), +/-20% jitter, capped by remaining grace. One candidate in flight.
class Backoff {
public:
    using Rng = std::function<uint32_t()>;           // uniform 32-bit; default BCrypt random
    explicit Backoff(Rng rng = nullptr) : rng_(std::move(rng)) {}
    static constexpr uint32_t kBaseMs[4] = {500, 1500, 3000, 5000};
    // Delay before the NEXT attempt; advances the schedule. 0 when remainingGraceMs == 0.
    uint32_t NextDelayMs(uint64_t remainingGraceMs);
    // Per-connect timeout: min(connectTimeoutMs, remaining grace).
    static uint32_t ConnectTimeoutMs(uint64_t remainingGraceMs, uint32_t connectTimeoutMs = 2000);
    uint32_t Attempt() const { return attempt_; }
    void Reset() { attempt_ = 0; }
private:
    Rng rng_; uint32_t attempt_ = 0;
};

// 1 s interval, 3 misses => lost. Feed OnReceive on ANY inbound bytes/message.
class HeartbeatMonitor {
public:
    explicit HeartbeatMonitor(uint32_t intervalMs = 1000, uint32_t maxMisses = 3)
        : interval_(intervalMs), maxMisses_(maxMisses) {}
    void Start(uint64_t nowMs) { lastRx_ = nowMs; lastPing_ = nowMs; }
    void OnReceive(uint64_t nowMs) { lastRx_ = nowMs; }
    bool ShouldPing(uint64_t nowMs) const { return nowMs - lastPing_ >= interval_; }
    void OnPingSent(uint64_t nowMs) { lastPing_ = nowMs; }
    uint32_t Misses(uint64_t nowMs) const;
    bool Lost(uint64_t nowMs) const { return Misses(nowMs) >= maxMisses_; }
private:
    uint32_t interval_, maxMisses_; uint64_t lastRx_ = 0, lastPing_ = 0;
};

} // namespace AutoReconnect
