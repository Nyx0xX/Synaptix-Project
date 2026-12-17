#pragma once
// AutoReconnect dedicated TLS wire contract (protocol_contract.md, 2026-10-30).
//
// NEW protocol carried ONLY inside the dedicated AutoReconnect TLS listener. It is NOT an RF game
// packet, NOT a ControlPlane (SynPacketHeader 0x5359) opcode and never touches native headers.
// All integers are little-endian. Every field is encoded/decoded explicitly (bounds-checked
// ByteWriter / ByteReader) - never cast untrusted stream memory to a struct. The packed structs
// below exist for size/offset assertions and as documentation of the exact wire layout.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace AutoReconnectProtocol {

constexpr uint32_t Magic = 0x52435441u; // wire bytes "ATCR"
constexpr uint16_t Version = 1;
constexpr size_t HeaderSize = 32;
constexpr uint32_t MaxBodyLength = 65535;
constexpr uint16_t CapabilityJournalResume = 0x0001; // bit0
constexpr uint16_t CapabilityAppliedBarriers = 0x0002; // bit1
constexpr uint16_t CapabilitiesV1 = 0x0003;            // both required, unknown bits rejected
constexpr size_t SecretSize = 32;
constexpr size_t SessionIdSize = 16;
constexpr size_t AttemptIdSize = 16;
constexpr size_t NonceSize = 32;
constexpr size_t BuildDigestSize = 32;
constexpr size_t SpkiPinSize = 32;

enum class Kind : uint8_t {
    Create = 1,         // C->S
    Created = 2,        // S->C
    Arm = 3,            // C->S
    Armed = 4,          // S->C
    ResumeHello = 5,    // C->S
    Challenge = 6,      // S->C
    ResumeProof = 7,    // C->S
    Resumed = 8,        // S->C
    Data = 9,           // both, exactly one complete native wire record
    Ack = 10,           // both, empty (ACK carried in header)
    InputFence = 11,    // C->S
    OutputFence = 12,   // S->C
    Applied = 13,       // C->S
    Ready = 14,         // S->C
    ReadyAck = 15,      // C->S
    Open = 16,          // S->C
    OpenAck = 17,       // C->S
    Commit = 18,        // S->C
    CommitObserved = 19,// C->S
    Ping = 20,          // both
    Pong = 21,          // both
    Close = 22,         // both
    State = 23,         // S->C
    Disarm = 24,        // C->S
};
constexpr uint8_t KindMin = 1;
constexpr uint8_t KindMax = 24;

enum class CloseReason : uint16_t {
    UserExit = 0, Expired = 1, InvalidProof = 2, Busy = 3, Incompatible = 4, JournalGap = 5,
    BufferLimit = 6, NativeClosed = 7, ProtocolError = 8, TLSFailure = 9, AdmissionLimit = 10,
    StaleEpoch = 11, ServerShutdown = 12,
};
constexpr uint16_t CloseReasonMax = 12;

// Disarm.reason values (other values rejected).
enum class DisarmReason : uint16_t { UserExit = 0, NativeTransition = 1, CharacterChanged = 2 };
constexpr uint16_t DisarmReasonMax = 2;

// State.phase values.
enum class Phase : uint8_t {
    Starting = 0, Active = 1, Grace = 2, Authenticating = 3, CatchingUp = 4, ReadyPending = 5, Closing = 6,
};
constexpr uint8_t PhaseMax = 6;

inline bool IsKnownKind(uint8_t k) { return k >= KindMin && k <= KindMax; }

// Fixed body size per kind, or -1 for Data (variable, validated by the framing mode).
inline int FixedBodySize(Kind k) {
    switch (k) {
    case Kind::Create: return 36;
    case Kind::Created: return 60;
    case Kind::Arm: return 4;
    case Kind::Armed: return 52;
    case Kind::ResumeHello: return 36;
    case Kind::Challenge: return 36;
    case Kind::ResumeProof: return 80;
    case Kind::Resumed: return 28;
    case Kind::Data: return -1;
    case Kind::Ack: return 0;
    case Kind::InputFence: return 24;
    case Kind::OutputFence: return 32;
    case Kind::Applied: return 24;
    case Kind::Ready: case Kind::ReadyAck: case Kind::Open: case Kind::OpenAck:
    case Kind::Commit: case Kind::CommitObserved: case Kind::Ping: case Kind::Pong: return 8;
    case Kind::Close: return 4;
    case Kind::State: return 16;
    case Kind::Disarm: return 4;
    }
    return -1;
}

// ---------------------------------------------------------------------------------------------
// Explicit little-endian, bounds-checked codec primitives.
// ---------------------------------------------------------------------------------------------
class ByteWriter {
public:
    ByteWriter(uint8_t* out, size_t cap) : p_(out), cap_(cap) {}
    bool ok() const { return !fail_; }
    size_t size() const { return n_; }
    void U8(uint8_t v) { Put(&v, 1); }
    void U16(uint16_t v) { uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)}; Put(b, 2); }
    void U32(uint32_t v) { uint8_t b[4]; for (int i = 0; i < 4; ++i) b[i] = uint8_t(v >> (8 * i)); Put(b, 4); }
    void U64(uint64_t v) { uint8_t b[8]; for (int i = 0; i < 8; ++i) b[i] = uint8_t(v >> (8 * i)); Put(b, 8); }
    void Bytes(const uint8_t* src, size_t n) { Put(src, n); }
    void Zero(size_t n) { for (size_t i = 0; i < n; ++i) U8(0); }
private:
    void Put(const uint8_t* src, size_t n) {
        if (fail_ || n_ + n > cap_) { fail_ = true; return; }
        if (n) memcpy(p_ + n_, src, n);
        n_ += n;
    }
    uint8_t* p_; size_t cap_; size_t n_ = 0; bool fail_ = false;
};

class ByteReader {
public:
    ByteReader(const uint8_t* in, size_t n) : p_(in), n_(n) {}
    bool ok() const { return !fail_; }
    size_t remaining() const { return n_ - off_; }
    bool atEnd() const { return off_ == n_; }
    uint8_t U8() { uint8_t v = 0; Get(&v, 1); return v; }
    uint16_t U16() { uint8_t b[2] = {}; Get(b, 2); return uint16_t(b[0] | (uint16_t(b[1]) << 8)); }
    uint32_t U32() { uint8_t b[4] = {}; Get(b, 4); uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= uint32_t(b[i]) << (8 * i); return v; }
    uint64_t U64() { uint8_t b[8] = {}; Get(b, 8); uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= uint64_t(b[i]) << (8 * i); return v; }
    void Bytes(uint8_t* dst, size_t n) { Get(dst, n); }
    // Reads n reserved bytes; any non-zero byte fails the reader (reserved fields must be zero).
    void ReservedZero(size_t n) { for (size_t i = 0; i < n; ++i) if (U8() != 0) fail_ = true; }
private:
    void Get(uint8_t* dst, size_t n) {
        if (fail_ || off_ + n > n_) { fail_ = true; if (n) memset(dst, 0, n); return; }
        if (n) memcpy(dst, p_ + off_, n);
        off_ += n;
    }
    const uint8_t* p_; size_t n_; size_t off_ = 0; bool fail_ = false;
};

// ---------------------------------------------------------------------------------------------
// 32-byte envelope header
//   0 magic u32 | 4 version u16 | 6 kind u8 | 7 flags u8 | 8 bodyLength u32 | 12 connectionEpoch u32
//  16 sequence u64 | 24 acknowledge u64
// ---------------------------------------------------------------------------------------------
struct Header {
    uint32_t magic = Magic;
    uint16_t version = Version;
    uint8_t kind = 0;
    uint8_t flags = 0;
    uint32_t bodyLength = 0;
    uint32_t connectionEpoch = 0;
    uint64_t sequence = 0;
    uint64_t acknowledge = 0;
};

#pragma pack(push, 1)
struct HeaderWire {
    uint32_t magic; uint16_t version; uint8_t kind; uint8_t flags; uint32_t bodyLength;
    uint32_t connectionEpoch; uint64_t sequence; uint64_t acknowledge;
};
static_assert(sizeof(HeaderWire) == HeaderSize, "Header must be exactly 32 bytes");
static_assert(offsetof(HeaderWire, magic) == 0 && offsetof(HeaderWire, version) == 4 &&
              offsetof(HeaderWire, kind) == 6 && offsetof(HeaderWire, flags) == 7 &&
              offsetof(HeaderWire, bodyLength) == 8 && offsetof(HeaderWire, connectionEpoch) == 12 &&
              offsetof(HeaderWire, sequence) == 16 && offsetof(HeaderWire, acknowledge) == 24,
              "Header offsets are part of the wire contract");

struct CreateWire { uint8_t buildDigest[32]; uint16_t nativePort; uint16_t capabilities; };
struct CreatedWire { uint8_t sessionId[16]; uint8_t secret[32]; uint32_t graceMs; uint32_t maxRecord; uint32_t journalBudget; };
struct ArmWire { uint8_t nativeWorldResultSeen; uint8_t reserved[3]; };
struct ArmedWire { uint8_t sessionId[16]; uint8_t secret[32]; uint32_t graceMs; };
struct ResumeHelloWire { uint8_t sessionId[16]; uint8_t attemptId[16]; uint32_t expectedEpoch; };
struct ChallengeWire { uint8_t nonce[32]; uint32_t remainingMs; };
struct ResumeProofWire { uint8_t nonce[32]; uint8_t secret[32]; uint8_t attemptId[16]; };
struct ResumedWire { uint64_t recoveryId; uint32_t remainingMs; uint64_t serverDeliveredC2S; uint64_t serverNextS2C; };
struct InputFenceWire { uint64_t recoveryId; uint64_t c2sLastRecord; uint64_t c2sLastByte; };
struct OutputFenceWire { uint64_t recoveryId; uint64_t s2cLastRecord; uint64_t s2cLastByte; uint64_t c2sAppliedRecord; };
struct AppliedWire { uint64_t recoveryId; uint64_t s2cAppliedRecord; uint64_t c2sFenceRecord; };
struct RecoveryIdWire { uint64_t value; };
struct CloseWire { uint16_t reason; uint16_t reserved; };
struct StateWire { uint64_t recoveryId; uint8_t phase; uint8_t reserved[3]; uint32_t remainingMs; };
struct DisarmWire { uint16_t reason; uint16_t reserved; };
#pragma pack(pop)

static_assert(sizeof(CreateWire) == 36 && sizeof(CreatedWire) == 60 && sizeof(ArmWire) == 4 &&
              sizeof(ArmedWire) == 52 && sizeof(ResumeHelloWire) == 36 && sizeof(ChallengeWire) == 36 &&
              sizeof(ResumeProofWire) == 80 && sizeof(ResumedWire) == 28 && sizeof(InputFenceWire) == 24 &&
              sizeof(OutputFenceWire) == 32 && sizeof(AppliedWire) == 24 && sizeof(RecoveryIdWire) == 8 &&
              sizeof(CloseWire) == 4 && sizeof(StateWire) == 16 && sizeof(DisarmWire) == 4,
              "Fixed body sizes are part of the wire contract");
static_assert(offsetof(CreateWire, nativePort) == 32 && offsetof(CreateWire, capabilities) == 34, "Create offsets");
static_assert(offsetof(CreatedWire, secret) == 16 && offsetof(CreatedWire, graceMs) == 48 &&
              offsetof(CreatedWire, maxRecord) == 52 && offsetof(CreatedWire, journalBudget) == 56, "Created offsets");
static_assert(offsetof(ArmedWire, secret) == 16 && offsetof(ArmedWire, graceMs) == 48, "Armed offsets");
static_assert(offsetof(ResumeHelloWire, attemptId) == 16 && offsetof(ResumeHelloWire, expectedEpoch) == 32, "ResumeHello offsets");
static_assert(offsetof(ChallengeWire, remainingMs) == 32, "Challenge offsets");
static_assert(offsetof(ResumeProofWire, secret) == 32 && offsetof(ResumeProofWire, attemptId) == 64, "ResumeProof offsets");
static_assert(offsetof(ResumedWire, remainingMs) == 8 && offsetof(ResumedWire, serverDeliveredC2S) == 12 &&
              offsetof(ResumedWire, serverNextS2C) == 20, "Resumed offsets");
static_assert(offsetof(OutputFenceWire, c2sAppliedRecord) == 24, "OutputFence offsets");
static_assert(offsetof(AppliedWire, c2sFenceRecord) == 16, "Applied offsets");
static_assert(offsetof(StateWire, phase) == 8 && offsetof(StateWire, remainingMs) == 12, "State offsets");

// ---------------------------------------------------------------------------------------------
// Header codec
// ---------------------------------------------------------------------------------------------
inline void EncodeHeader(const Header& h, uint8_t out[HeaderSize]) {
    ByteWriter w(out, HeaderSize);
    w.U32(h.magic); w.U16(h.version); w.U8(h.kind); w.U8(h.flags); w.U32(h.bodyLength);
    w.U32(h.connectionEpoch); w.U64(h.sequence); w.U64(h.acknowledge);
}

// Returns false on any structural violation (bad magic/version/kind/flags/length/fixed-size mismatch).
// Semantic checks (epoch, ACK ahead, sequence gap) belong to the state machine.
inline bool DecodeHeader(const uint8_t* in, size_t n, Header& h) {
    if (n < HeaderSize) return false;
    ByteReader r(in, HeaderSize);
    h.magic = r.U32(); h.version = r.U16(); h.kind = r.U8(); h.flags = r.U8(); h.bodyLength = r.U32();
    h.connectionEpoch = r.U32(); h.sequence = r.U64(); h.acknowledge = r.U64();
    if (!r.ok() || h.magic != Magic || h.version != Version || !IsKnownKind(h.kind) || h.flags != 0 ||
        h.bodyLength > MaxBodyLength)
        return false;
    const int fixed = FixedBodySize(static_cast<Kind>(h.kind));
    if (fixed >= 0 && h.bodyLength != static_cast<uint32_t>(fixed)) return false;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Body structs (host representation) + codecs. Encode* returns the encoded size or 0 on failure;
// Decode* returns false on malformed input (wrong size, non-zero reserved bytes, unknown enum, etc).
// ---------------------------------------------------------------------------------------------
struct CreateBody { uint8_t buildDigest[BuildDigestSize]{}; uint16_t nativePort = 0; uint16_t capabilities = 0; };
struct CreatedBody { uint8_t sessionId[SessionIdSize]{}; uint8_t secret[SecretSize]{}; uint32_t graceMs = 0; uint32_t maxRecord = 0; uint32_t journalBudget = 0; };
struct ArmBody { uint8_t nativeWorldResultSeen = 1; };
struct ArmedBody { uint8_t sessionId[SessionIdSize]{}; uint8_t secret[SecretSize]{}; uint32_t graceMs = 0; };
struct ResumeHelloBody { uint8_t sessionId[SessionIdSize]{}; uint8_t attemptId[AttemptIdSize]{}; uint32_t expectedEpoch = 0; };
struct ChallengeBody { uint8_t nonce[NonceSize]{}; uint32_t remainingMs = 0; };
struct ResumeProofBody { uint8_t nonce[NonceSize]{}; uint8_t secret[SecretSize]{}; uint8_t attemptId[AttemptIdSize]{}; };
struct ResumedBody { uint64_t recoveryId = 0; uint32_t remainingMs = 0; uint64_t serverDeliveredC2S = 0; uint64_t serverNextS2C = 0; };
struct InputFenceBody { uint64_t recoveryId = 0; uint64_t c2sLastRecord = 0; uint64_t c2sLastByte = 0; };
struct OutputFenceBody { uint64_t recoveryId = 0; uint64_t s2cLastRecord = 0; uint64_t s2cLastByte = 0; uint64_t c2sAppliedRecord = 0; };
struct AppliedBody { uint64_t recoveryId = 0; uint64_t s2cAppliedRecord = 0; uint64_t c2sFenceRecord = 0; };
struct RecoveryIdBody { uint64_t value = 0; }; // Ready/ReadyAck/Open/OpenAck/Commit/CommitObserved(recoveryId) and Ping/Pong(nonce)
struct CloseBody { uint16_t reason = 0; };
struct StateBody { uint64_t recoveryId = 0; uint8_t phase = 0; uint32_t remainingMs = 0; };
struct DisarmBody { uint16_t reason = 0; };

#define AR_ENC(NAME, BODY, SIZE, ...)                                                          \
    inline size_t Encode(const BODY& b, uint8_t* out, size_t cap) {                            \
        ByteWriter w(out, cap); __VA_ARGS__ return (w.ok() && w.size() == SIZE) ? w.size() : 0; \
    }
#define AR_DEC(BODY, SIZE, ...)                                                                \
    inline bool Decode(const uint8_t* in, size_t n, BODY& b) {                                 \
        if (n != SIZE) return false; ByteReader r(in, n); __VA_ARGS__ return r.ok() && r.atEnd(); \
    }

AR_ENC(Create, CreateBody, 36, w.Bytes(b.buildDigest, 32); w.U16(b.nativePort); w.U16(b.capabilities);)
AR_DEC(CreateBody, 36, r.Bytes(b.buildDigest, 32); b.nativePort = r.U16(); b.capabilities = r.U16();)

AR_ENC(Created, CreatedBody, 60, w.Bytes(b.sessionId, 16); w.Bytes(b.secret, 32); w.U32(b.graceMs); w.U32(b.maxRecord); w.U32(b.journalBudget);)
AR_DEC(CreatedBody, 60, r.Bytes(b.sessionId, 16); r.Bytes(b.secret, 32); b.graceMs = r.U32(); b.maxRecord = r.U32(); b.journalBudget = r.U32();)

AR_ENC(Arm, ArmBody, 4, w.U8(b.nativeWorldResultSeen); w.Zero(3);)
AR_DEC(ArmBody, 4, b.nativeWorldResultSeen = r.U8(); r.ReservedZero(3); if (b.nativeWorldResultSeen != 1) return false;)

AR_ENC(Armed, ArmedBody, 52, w.Bytes(b.sessionId, 16); w.Bytes(b.secret, 32); w.U32(b.graceMs);)
AR_DEC(ArmedBody, 52, r.Bytes(b.sessionId, 16); r.Bytes(b.secret, 32); b.graceMs = r.U32();)

AR_ENC(ResumeHello, ResumeHelloBody, 36, w.Bytes(b.sessionId, 16); w.Bytes(b.attemptId, 16); w.U32(b.expectedEpoch);)
AR_DEC(ResumeHelloBody, 36, r.Bytes(b.sessionId, 16); r.Bytes(b.attemptId, 16); b.expectedEpoch = r.U32();)

AR_ENC(Challenge, ChallengeBody, 36, w.Bytes(b.nonce, 32); w.U32(b.remainingMs);)
AR_DEC(ChallengeBody, 36, r.Bytes(b.nonce, 32); b.remainingMs = r.U32();)

AR_ENC(ResumeProof, ResumeProofBody, 80, w.Bytes(b.nonce, 32); w.Bytes(b.secret, 32); w.Bytes(b.attemptId, 16);)
AR_DEC(ResumeProofBody, 80, r.Bytes(b.nonce, 32); r.Bytes(b.secret, 32); r.Bytes(b.attemptId, 16);)

AR_ENC(Resumed, ResumedBody, 28, w.U64(b.recoveryId); w.U32(b.remainingMs); w.U64(b.serverDeliveredC2S); w.U64(b.serverNextS2C);)
AR_DEC(ResumedBody, 28, b.recoveryId = r.U64(); b.remainingMs = r.U32(); b.serverDeliveredC2S = r.U64(); b.serverNextS2C = r.U64();)

AR_ENC(InputFence, InputFenceBody, 24, w.U64(b.recoveryId); w.U64(b.c2sLastRecord); w.U64(b.c2sLastByte);)
AR_DEC(InputFenceBody, 24, b.recoveryId = r.U64(); b.c2sLastRecord = r.U64(); b.c2sLastByte = r.U64();)

AR_ENC(OutputFence, OutputFenceBody, 32, w.U64(b.recoveryId); w.U64(b.s2cLastRecord); w.U64(b.s2cLastByte); w.U64(b.c2sAppliedRecord);)
AR_DEC(OutputFenceBody, 32, b.recoveryId = r.U64(); b.s2cLastRecord = r.U64(); b.s2cLastByte = r.U64(); b.c2sAppliedRecord = r.U64();)

AR_ENC(Applied, AppliedBody, 24, w.U64(b.recoveryId); w.U64(b.s2cAppliedRecord); w.U64(b.c2sFenceRecord);)
AR_DEC(AppliedBody, 24, b.recoveryId = r.U64(); b.s2cAppliedRecord = r.U64(); b.c2sFenceRecord = r.U64();)

AR_ENC(RecoveryId, RecoveryIdBody, 8, w.U64(b.value);)
AR_DEC(RecoveryIdBody, 8, b.value = r.U64();)

AR_ENC(Close, CloseBody, 4, w.U16(b.reason); w.Zero(2);)
AR_DEC(CloseBody, 4, b.reason = r.U16(); r.ReservedZero(2); if (b.reason > CloseReasonMax) return false;)

AR_ENC(State, StateBody, 16, w.U64(b.recoveryId); w.U8(b.phase); w.Zero(3); w.U32(b.remainingMs);)
AR_DEC(StateBody, 16, b.recoveryId = r.U64(); b.phase = r.U8(); r.ReservedZero(3); b.remainingMs = r.U32(); if (b.phase > PhaseMax) return false;)

AR_ENC(Disarm, DisarmBody, 4, w.U16(b.reason); w.Zero(2);)
AR_DEC(DisarmBody, 4, b.reason = r.U16(); r.ReservedZero(2); if (b.reason > DisarmReasonMax) return false;)

#undef AR_ENC
#undef AR_DEC

// Builds a complete envelope (header + body) into `out`. Returns total size or 0 on failure.
inline size_t EncodeEnvelope(Kind kind, uint32_t epoch, uint64_t sequence, uint64_t acknowledge,
                             const uint8_t* body, size_t bodyLen, uint8_t* out, size_t cap) {
    if (bodyLen > MaxBodyLength || cap < HeaderSize + bodyLen) return 0;
    Header h; h.kind = static_cast<uint8_t>(kind); h.bodyLength = static_cast<uint32_t>(bodyLen);
    h.connectionEpoch = epoch; h.sequence = sequence; h.acknowledge = acknowledge;
    EncodeHeader(h, out);
    if (bodyLen) memcpy(out + HeaderSize, body, bodyLen);
    return HeaderSize + bodyLen;
}

} // namespace AutoReconnectProtocol
