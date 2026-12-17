// AutoReconnectTls.h - Windows Schannel/SSPI TLS layer for AutoReconnect.
//
// PUBLIC API (stable, additive-only). No Windows headers are exposed here; all
// native handles are opaque. No sockets live in this layer: TlsEngine is a
// memory-based state machine (ciphertext in / ciphertext out / plaintext in /
// plaintext out) driven by the transport reactor.
//
// Contracts:
//  * TLS 1.2 minimum (TLS 1.3 when the OS supports SCH_CREDENTIALS). SSL3,
//    TLS1.0 and TLS1.1 are never negotiated. No custom ciphers, no early data.
//  * Client role uses Schannel MANUAL credential validation. After the SSPI
//    handshake completes the engine enters AwaitingVerification: Encrypt() is
//    refused, no application data is decrypted or delivered, until the owner
//    calls CompleteVerification(true). CompleteVerification(false) => Failed
//    and nothing is ever delivered. A rejection can never fall back to plaintext.
//  * Verification itself is VerifyServerCertificate(): blocking, bounded by
//    VerifyParams::urlRetrievalTimeoutMs, safe to run on a worker thread using
//    DER copies obtained from the engine (RemoteCertificateDer/ChainDer). The
//    worker never touches the engine; an engine may be destroyed while a
//    verification is pending (the worker result is simply ignored by the owner).
//  * Thread contract: one owner thread per TlsEngine (no concurrent calls on the
//    same engine). ServerCredential may be shared by many engines on many
//    threads (shared_ptr keeps it alive while any engine uses it).
//  * No exceptions cross this API. Failures return false / empty handles and
//    optionally fill an error string. Secrets/keys are never logged or exposed.
//
// Build: C++17, Win32 and x64. Links secur32/crypt32/bcrypt/ncrypt via pragma.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace AutoReconnect {
namespace Tls {

// ----------------------------------------------------------------------------
// Small helpers
// ----------------------------------------------------------------------------

// Lower-case hex of n bytes.
std::string ToHex(const uint8_t* data, size_t n);

// Constant-time equality over exactly n bytes (no early exit).
bool ConstantTimeEqual(const uint8_t* a, const uint8_t* b, size_t n);

// Parse exactly 64 hex digits (either case, no separators/whitespace/prefix) into
// 32 raw bytes. Returns false (out zeroed) on any other input.
bool ParsePinHex(const char* hex, uint8_t out[32]);

// SHA-256 over the DER-encoded SubjectPublicKeyInfo of a DER X.509 certificate.
// Returns false (out zeroed) if the certificate cannot be parsed.
bool SpkiSha256(const uint8_t* certDer, size_t certDerLen, uint8_t out[32]);

// ----------------------------------------------------------------------------
// Certificates
// ----------------------------------------------------------------------------

enum class StoreLocation { LocalMachine, CurrentUser };

// RAII owner of one PCCERT_CONTEXT reference (opaque here). Move-only; use
// Duplicate() for an additional reference.
class CertHandle {
public:
    CertHandle() = default;
    explicit CertHandle(const void* adoptedCertContext) : m_ctx(adoptedCertContext) {}
    CertHandle(CertHandle&& o) noexcept : m_ctx(o.m_ctx), m_owner(std::move(o.m_owner)) { o.m_ctx = nullptr; }
    CertHandle& operator=(CertHandle&& o) noexcept;
    CertHandle(const CertHandle&) = delete;
    CertHandle& operator=(const CertHandle&) = delete;
    ~CertHandle() { Reset(); }

    bool Valid() const { return m_ctx != nullptr; }
    const void* Native() const { return m_ctx; }      // PCCERT_CONTEXT
    void Reset();                                     // CertFreeCertificateContext
    CertHandle Duplicate() const;                     // CertDuplicateCertificateContext
    std::vector<uint8_t> Der() const;                 // copy of encoded certificate
    // Internal: lifetime token released (after the context) with the last handle/duplicate.
    void AttachOwner(std::shared_ptr<void> owner) { m_owner = std::move(owner); }

private:
    const void* m_ctx = nullptr;
    std::shared_ptr<void> m_owner;
};

// Locate a certificate (store "My" normally) by SHA-1 thumbprint hex (40 digits;
// spaces/colons ignored). The thumbprint is STORE SELECTION ONLY - it is not the
// trust check. The certificate is returned only if its private key is accessible
// (CryptAcquireCertificatePrivateKey) to the calling identity.
CertHandle FindCertificateByThumbprint(StoreLocation location, const char* storeName,
                                       const char* thumbprintHex, std::string* error = nullptr);

enum class EphemeralKeyType { EcdsaP256, Rsa2048 };

// TESTS / explicit dev mode only. Never persisted: the key is an in-memory CNG
// ephemeral key. Self-signed, SAN dNSName, serverAuth EKU. Validity is expressed
// as offsets from "now" so expired / not-yet-valid certificates can be created.
struct EphemeralCertParams {
    std::string dnsName = "localhost";
    int64_t notBeforeOffsetSeconds = -3600;     // relative to now
    int64_t notAfterOffsetSeconds  = 24 * 3600; // relative to now
    EphemeralKeyType keyType = EphemeralKeyType::EcdsaP256;
};
CertHandle CreateEphemeralSelfSigned(const EphemeralCertParams& params, std::string* error = nullptr);

// ----------------------------------------------------------------------------
// Server certificate verification (client side policy)
// ----------------------------------------------------------------------------

enum class TrustMode {
    System,           // chain must build to a Windows trusted root
    PinnedSelfSigned  // dev/self-managed CA: ONLY unknown-root / partial chain tolerated;
                      // hostname, expiry and pin are still enforced
};

enum class RevocationMode { None, Online };

enum class VerifyResult {
    Ok = 0,
    ChainUntrusted,
    HostnameMismatch,
    Expired,
    NotYetValid,
    WrongPin,
    RevocationFailed,
    Timeout,
    Other            // bad parameters, parse error, internal failure, other policy error
};

struct VerifyParams {
    std::string serverName;                 // UTF-8 DNS name checked against the certificate
    TrustMode trustMode = TrustMode::System;
    uint8_t pins[2][32] = {};               // SHA-256 of DER SPKI: [0]=current, [1]=next
    uint32_t pinCount = 0;                  // 0..2; at least 1 REQUIRED
    RevocationMode revocation = RevocationMode::None;
    uint32_t urlRetrievalTimeoutMs = 5000;  // clamped to [1, 5000]
    bool allowEmptyPinsForTestsOnly = false;// pinCount==0 allowed ONLY when true (tests)
};

struct VerifyDetail {
    int32_t  hresult = 0;       // HRESULT / Win32 error behind the result, 0 if none
    uint32_t policyError = 0;   // CERT_CHAIN_POLICY_STATUS::dwError
    uint32_t chainErrorStatus = 0; // CERT_TRUST_STATUS::dwErrorStatus
};

// Blocking (bounded). Leaf + optional intermediates (each one DER certificate).
VerifyResult VerifyServerCertificate(const uint8_t* leafDer, size_t leafDerLen,
                                     const std::vector<std::vector<uint8_t>>& additionalChainDer,
                                     const VerifyParams& params, VerifyDetail* detail = nullptr);

const char* VerifyResultName(VerifyResult r);

// ----------------------------------------------------------------------------
// Credentials and engine
// ----------------------------------------------------------------------------

// Server credential: AcquireCredentialsHandle once, shared by many sessions.
class ServerCredential {
public:
    ~ServerCredential();
    ServerCredential(const ServerCredential&) = delete;
    ServerCredential& operator=(const ServerCredential&) = delete;

    // Keeps its own certificate reference. Returns null (and *error) on failure.
    static std::shared_ptr<ServerCredential> Create(const CertHandle& cert, std::string* error = nullptr);

    struct Impl;
    Impl* GetImpl() const { return m_impl; }
private:
    ServerCredential() = default;
    Impl* m_impl = nullptr;
};

enum class EngineState { Handshaking, AwaitingVerification, Established, Failed, Closed };

enum class Protocol : uint32_t { None = 0, Tls12 = 0x0303, Tls13 = 0x0304 };

struct ClientParams {
    std::string serverName;  // SNI + Schannel target name (UTF-8); required
    bool tls12Only = false;  // additive: offer TLS 1.2 only (compat/tests); default offers 1.2 + 1.3
};

struct ServerParams {
    std::shared_ptr<ServerCredential> credential;  // required; shared across sessions
};

class TlsEngine {
public:
    ~TlsEngine();
    TlsEngine(const TlsEngine&) = delete;
    TlsEngine& operator=(const TlsEngine&) = delete;

    // Client: creation produces the ClientHello (drain with TakeOutgoing).
    // Server: waits for ClientHello via Feed. Return null (and *error) on failure.
    static std::unique_ptr<TlsEngine> CreateClient(const ClientParams& p, std::string* error = nullptr);
    static std::unique_ptr<TlsEngine> CreateServer(const ServerParams& p, std::string* error = nullptr);

    // Consume ciphertext received from the peer. Handles partial records,
    // coalesced records, SECBUFFER_EXTRA, SEC_E_INCOMPLETE_MESSAGE and TLS1.3
    // post-handshake tokens (session tickets). Returns false once Failed.
    // While AwaitingVerification the bytes are only buffered (bounded), never
    // decrypted. Garbage / oversize input => Failed. Feed(nullptr,0) is allowed.
    bool Feed(const uint8_t* cipherIn, size_t n);

    // Append all pending ciphertext (handshake flights, alerts, tickets,
    // close_notify) to `out`; returns the number of bytes appended. Valid in
    // every state (a Failed engine may still hold a fatal alert to send).
    size_t TakeOutgoing(std::vector<uint8_t>& out);

    // Encrypt application data, chunked to cbMaximumMessage, ciphertext is
    // APPENDED to cipherOut. Only in Established (false otherwise, incl.
    // AwaitingVerification/Closed). Empty input is a no-op returning true.
    bool Encrypt(const uint8_t* plain, size_t n, std::vector<uint8_t>& cipherOut);

    // Append decrypted application data to `out`; returns bytes appended.
    // Always empty until Established. Data decrypted before a clean peer
    // close_notify remains drainable in state Closed.
    size_t TakePlain(std::vector<uint8_t>& out);

    // Client role: resolve AwaitingVerification. true => Established (buffered
    // peer input is processed immediately). false => Failed; no plaintext is ever
    // delivered. No-op returning false if not AwaitingVerification.
    bool CompleteVerification(bool ok);

    // Queue close_notify (drain with TakeOutgoing) and move to Closed. Idempotent.
    void Shutdown();

    EngineState State() const;
    bool IsClient() const;
    bool PeerClosedCleanly() const;        // peer sent close_notify (Closed)
    Protocol NegotiatedProtocol() const;   // None until handshake completed

    // Valid from AwaitingVerification (client) / Established. Copies, so they can
    // be handed to a verifier worker thread. Empty if unavailable.
    std::vector<uint8_t> RemoteCertificateDer() const;
    std::vector<std::vector<uint8_t>> RemoteChainDer() const; // intermediates sent by the peer

    int32_t LastStatus() const;            // last SECURITY_STATUS / failure code
    const char* FailureReason() const;     // short static text, "" if not failed

    struct Impl;
private:
    TlsEngine() = default;
    Impl* m_impl = nullptr;
};

} // namespace Tls
} // namespace AutoReconnect
