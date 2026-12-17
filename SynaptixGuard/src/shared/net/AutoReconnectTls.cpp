// AutoReconnectTls.cpp - Schannel/SSPI TLS layer (see AutoReconnectTls.h).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef CERT_CHAIN_PARA_HAS_EXTRA_FIELDS
#define CERT_CHAIN_PARA_HAS_EXTRA_FIELDS
#endif
#ifdef _WINSOCKAPI_
#undef _WINSOCKAPI_
#endif
#include <winsock2.h>
#include <windows.h>
#include <winternl.h>
#define SECURITY_WIN32
#define SCHANNEL_USE_BLACKLISTS
#include <sspi.h>
#include <schannel.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <ncrypt.h>

#include "net/AutoReconnectTls.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ncrypt.lib")
#pragma comment(lib, "advapi32.lib")

#ifndef SECURITY_FLAG_IGNORE_UNKNOWN_CA
#define SECURITY_FLAG_IGNORE_UNKNOWN_CA 0x00000100
#endif
#ifndef SP_PROT_TLS1_3_CLIENT
#define SP_PROT_TLS1_3_CLIENT 0x00002000
#define SP_PROT_TLS1_3_SERVER 0x00001000
#endif

namespace AutoReconnect {
namespace Tls {

namespace {

const size_t kFeedSlice = 64 * 1024;
const size_t kMaxPendingIncomplete = 160 * 1024;      // unprocessed partial input after a pump
const size_t kMaxBufferedVerification = 1024 * 1024;  // input buffered while AwaitingVerification
const size_t kMaxPlainPending = 32 * 1024 * 1024;     // undrained plaintext

void SetErr(std::string* e, const char* what, long code)
{
    if (!e) return;
    char buf[160];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%s (0x%08lX)", what, static_cast<unsigned long>(code));
    *e = buf;
}

std::wstring Widen(const std::string& s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

bool Sha256(const uint8_t* data, size_t len, uint8_t out[32])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool ok = false;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0) {
        if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) >= 0) {
            if (BCryptHashData(h, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0) >= 0 &&
                BCryptFinishHash(h, out, 32, 0) >= 0)
                ok = true;
            BCryptDestroyHash(h);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    if (!ok) std::memset(out, 0, 32);
    return ok;
}

int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

PCCERT_CONTEXT Ctx(const CertHandle& h) { return static_cast<PCCERT_CONTEXT>(h.Native()); }

} // namespace

// ----------------------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------------------

std::string ToHex(const uint8_t* data, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s.push_back(digits[data[i] >> 4]);
        s.push_back(digits[data[i] & 15]);
    }
    return s;
}

bool ConstantTimeEqual(const uint8_t* a, const uint8_t* b, size_t n)
{
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < n; ++i) diff = static_cast<uint8_t>(diff | (a[i] ^ b[i]));
    return diff == 0;
}

bool ParsePinHex(const char* hex, uint8_t out[32])
{
    std::memset(out, 0, 32);
    if (!hex) return false;
    uint8_t tmp[32];
    for (size_t i = 0; i < 64; ++i) {
        if (hex[i] == '\0') return false;
        int v = HexVal(hex[i]);
        if (v < 0) return false;
        if ((i & 1) == 0) tmp[i / 2] = static_cast<uint8_t>(v << 4);
        else tmp[i / 2] = static_cast<uint8_t>(tmp[i / 2] | v);
    }
    if (hex[64] != '\0') return false;
    std::memcpy(out, tmp, 32);
    return true;
}

bool SpkiSha256(const uint8_t* certDer, size_t certDerLen, uint8_t out[32])
{
    std::memset(out, 0, 32);
    if (!certDer || certDerLen == 0 || certDerLen > 0x7FFFFFFF) return false;
    PCCERT_CONTEXT c = CertCreateCertificateContext(X509_ASN_ENCODING, certDer, static_cast<DWORD>(certDerLen));
    if (!c) return false;
    bool ok = false;
    BYTE* enc = nullptr;
    DWORD encLen = 0;
    if (CryptEncodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, &c->pCertInfo->SubjectPublicKeyInfo,
                            CRYPT_ENCODE_ALLOC_FLAG, nullptr, &enc, &encLen)) {
        ok = Sha256(enc, encLen, out);
        LocalFree(enc);
    }
    CertFreeCertificateContext(c);
    return ok;
}

// ----------------------------------------------------------------------------
// CertHandle
// ----------------------------------------------------------------------------

CertHandle& CertHandle::operator=(CertHandle&& o) noexcept
{
    if (this != &o) {
        Reset();
        m_ctx = o.m_ctx;
        m_owner = std::move(o.m_owner);
        o.m_ctx = nullptr;
    }
    return *this;
}

void CertHandle::Reset()
{
    if (m_ctx) CertFreeCertificateContext(static_cast<PCCERT_CONTEXT>(m_ctx));
    m_ctx = nullptr;
    m_owner.reset();   // after the context: may delete the temporary key container
}

CertHandle CertHandle::Duplicate() const
{
    if (!m_ctx) return CertHandle();
    CertHandle d(CertDuplicateCertificateContext(static_cast<PCCERT_CONTEXT>(m_ctx)));
    d.m_owner = m_owner;
    return d;
}

std::vector<uint8_t> CertHandle::Der() const
{
    std::vector<uint8_t> v;
    if (!m_ctx) return v;
    PCCERT_CONTEXT c = static_cast<PCCERT_CONTEXT>(m_ctx);
    try { v.assign(c->pbCertEncoded, c->pbCertEncoded + c->cbCertEncoded); } catch (...) { v.clear(); }
    return v;
}

// ----------------------------------------------------------------------------
// Store lookup
// ----------------------------------------------------------------------------

CertHandle FindCertificateByThumbprint(StoreLocation location, const char* storeName,
                                       const char* thumbprintHex, std::string* error)
{
    try {
        if (!thumbprintHex || !storeName || !*storeName) { SetErr(error, "bad arguments", E_INVALIDARG); return CertHandle(); }
        BYTE sha1[20];
        size_t nibbles = 0;
        for (const char* p = thumbprintHex; *p; ++p) {
            if (*p == ' ' || *p == ':') continue;
            int v = HexVal(*p);
            if (v < 0 || nibbles >= 40) { SetErr(error, "bad thumbprint", E_INVALIDARG); return CertHandle(); }
            if ((nibbles & 1) == 0) sha1[nibbles / 2] = static_cast<BYTE>(v << 4);
            else sha1[nibbles / 2] = static_cast<BYTE>(sha1[nibbles / 2] | v);
            ++nibbles;
        }
        if (nibbles != 40) { SetErr(error, "bad thumbprint length", E_INVALIDARG); return CertHandle(); }

        std::wstring wstore = Widen(storeName);
        DWORD flags = (location == StoreLocation::LocalMachine ? CERT_SYSTEM_STORE_LOCAL_MACHINE : CERT_SYSTEM_STORE_CURRENT_USER) |
                      CERT_STORE_OPEN_EXISTING_FLAG | CERT_STORE_READONLY_FLAG;
        HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, flags, wstore.c_str());
        if (!store) { SetErr(error, "CertOpenStore failed", static_cast<long>(GetLastError())); return CertHandle(); }
        CRYPT_HASH_BLOB blob;
        blob.cbData = 20;
        blob.pbData = sha1;
        PCCERT_CONTEXT c = CertFindCertificateInStore(store, X509_ASN_ENCODING, 0, CERT_FIND_SHA1_HASH, &blob, nullptr);
        CertCloseStore(store, 0);
        if (!c) { SetErr(error, "certificate not found", static_cast<long>(GetLastError())); return CertHandle(); }

        // The private key must be reachable by this identity.
        HCRYPTPROV_OR_NCRYPT_KEY_HANDLE key = 0;
        DWORD spec = 0;
        BOOL freeKey = FALSE;
        if (!CryptAcquireCertificatePrivateKey(c, CRYPT_ACQUIRE_SILENT_FLAG | CRYPT_ACQUIRE_PREFER_NCRYPT_KEY_FLAG,
                                               nullptr, &key, &spec, &freeKey)) {
            SetErr(error, "private key not accessible", static_cast<long>(GetLastError()));
            CertFreeCertificateContext(c);
            return CertHandle();
        }
        if (freeKey) {
            if (spec == CERT_NCRYPT_KEY_SPEC) NCryptFreeObject(key);
            else CryptReleaseContext(key, 0);
        }
        return CertHandle(c);
    } catch (...) {
        SetErr(error, "exception", E_FAIL);
        return CertHandle();
    }
}

// ----------------------------------------------------------------------------
// Ephemeral self-signed certificate (tests / explicit dev mode)
// ----------------------------------------------------------------------------

namespace {
bool OffsetToSystemTime(int64_t offsetSeconds, SYSTEMTIME* st)
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    int64_t t = static_cast<int64_t>(u.QuadPart) + offsetSeconds * 10000000LL;
    if (t <= 0) return false;
    u.QuadPart = static_cast<uint64_t>(t);
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    return FileTimeToSystemTime(&ft, st) != FALSE;
}

struct EncodedBlob {
    BYTE* p = nullptr;
    DWORD n = 0;
    ~EncodedBlob() { if (p) LocalFree(p); }
};
} // namespace

CertHandle CreateEphemeralSelfSigned(const EphemeralCertParams& params, std::string* error)
{
    NCRYPT_PROV_HANDLE prov = 0;
    NCRYPT_KEY_HANDLE key = 0;
    struct KeyGuard {
        NCRYPT_PROV_HANDLE& prov;
        NCRYPT_KEY_HANDLE& key;
        bool keep;
        ~KeyGuard()
        {
            if (key) { if (keep) NCryptFreeObject(key); else NCryptDeleteKey(key, 0); }
            if (prov) NCryptFreeObject(prov);
        }
    } guard = { prov, key, false };
    try {
        std::wstring dns = Widen(params.dnsName);
        if (dns.empty()) { SetErr(error, "bad dnsName", E_INVALIDARG); return CertHandle(); }

        SECURITY_STATUS ss = NCryptOpenStorageProvider(&prov, MS_KEY_STORAGE_PROVIDER, 0);
        if (ss != ERROR_SUCCESS) { SetErr(error, "NCryptOpenStorageProvider", ss); return CertHandle(); }
        const bool ec = params.keyType == EphemeralKeyType::EcdsaP256;
        // Schannel cannot use unnamed in-memory CNG keys (AcquireCredentialsHandle fails with
        // SEC_E_UNKNOWN_CREDENTIALS), so the key lives in a uniquely named per-user container that is
        // deleted when the last CertHandle (or duplicate) of this certificate is released.
        uint8_t rnd[16] = {};
        if (BCryptGenRandom(nullptr, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
            SetErr(error, "BCryptGenRandom", E_FAIL);
            return CertHandle();
        }
        const std::wstring keyName = L"SynaptixARTls-" + [&]() {
            std::wstring s;
            for (size_t i = 0; i < sizeof(rnd); ++i) {
                s.push_back(L"0123456789abcdef"[rnd[i] >> 4]);
                s.push_back(L"0123456789abcdef"[rnd[i] & 15]);
            }
            return s;
        }();
        ss = NCryptCreatePersistedKey(prov, &key, ec ? BCRYPT_ECDSA_P256_ALGORITHM : BCRYPT_RSA_ALGORITHM, keyName.c_str(), 0, 0);
        if (ss != ERROR_SUCCESS) { SetErr(error, "NCryptCreatePersistedKey", ss); return CertHandle(); }
        if (!ec) {
            DWORD bits = 2048;
            NCryptSetProperty(key, NCRYPT_LENGTH_PROPERTY, reinterpret_cast<PBYTE>(&bits), sizeof(bits), 0);
        }
        ss = NCryptFinalizeKey(key, 0);
        if (ss != ERROR_SUCCESS) { SetErr(error, "NCryptFinalizeKey", ss); return CertHandle(); }

        // Subject
        std::wstring dn = L"CN=" + dns;
        CERT_NAME_BLOB subject = {};
        DWORD cbName = 0;
        if (!CertStrToNameW(X509_ASN_ENCODING, dn.c_str(), CERT_X500_NAME_STR, nullptr, nullptr, &cbName, nullptr)) {
            SetErr(error, "CertStrToName", static_cast<long>(GetLastError())); return CertHandle();
        }
        std::vector<BYTE> nameBuf(cbName);
        subject.cbData = cbName;
        subject.pbData = nameBuf.data();
        if (!CertStrToNameW(X509_ASN_ENCODING, dn.c_str(), CERT_X500_NAME_STR, nullptr, subject.pbData, &subject.cbData, nullptr)) {
            SetErr(error, "CertStrToName", static_cast<long>(GetLastError())); return CertHandle();
        }

        // Extensions: SAN dNSName, serverAuth EKU, key usage.
        EncodedBlob san, eku, ku;
        CERT_ALT_NAME_ENTRY entry = {};
        entry.dwAltNameChoice = CERT_ALT_NAME_DNS_NAME;
        entry.pwszDNSName = const_cast<LPWSTR>(dns.c_str());
        CERT_ALT_NAME_INFO altInfo = {};
        altInfo.cAltEntry = 1;
        altInfo.rgAltEntry = &entry;
        LPSTR usageOid = const_cast<LPSTR>(szOID_PKIX_KP_SERVER_AUTH);
        CERT_ENHKEY_USAGE usage = {};
        usage.cUsageIdentifier = 1;
        usage.rgpszUsageIdentifier = &usageOid;
        BYTE kuByte = static_cast<BYTE>(CERT_DIGITAL_SIGNATURE_KEY_USAGE | CERT_KEY_ENCIPHERMENT_KEY_USAGE);
        CRYPT_BIT_BLOB kuBlob = {};
        kuBlob.cbData = 1;
        kuBlob.pbData = &kuByte;
        kuBlob.cUnusedBits = 0;
        if (!CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ALTERNATE_NAME, &altInfo, CRYPT_ENCODE_ALLOC_FLAG, nullptr, &san.p, &san.n) ||
            !CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &usage, CRYPT_ENCODE_ALLOC_FLAG, nullptr, &eku.p, &eku.n) ||
            !CryptEncodeObjectEx(X509_ASN_ENCODING, X509_KEY_USAGE, &kuBlob, CRYPT_ENCODE_ALLOC_FLAG, nullptr, &ku.p, &ku.n)) {
            SetErr(error, "CryptEncodeObjectEx", static_cast<long>(GetLastError())); return CertHandle();
        }
        CERT_EXTENSION exts[3] = {};
        exts[0].pszObjId = const_cast<LPSTR>(szOID_SUBJECT_ALT_NAME2);
        exts[0].fCritical = FALSE;
        exts[0].Value.cbData = san.n;
        exts[0].Value.pbData = san.p;
        exts[1].pszObjId = const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE);
        exts[1].fCritical = FALSE;
        exts[1].Value.cbData = eku.n;
        exts[1].Value.pbData = eku.p;
        exts[2].pszObjId = const_cast<LPSTR>(szOID_KEY_USAGE);
        exts[2].fCritical = TRUE;
        exts[2].Value.cbData = ku.n;
        exts[2].Value.pbData = ku.p;
        CERT_EXTENSIONS extensions = {};
        extensions.cExtension = 3;
        extensions.rgExtension = exts;

        SYSTEMTIME notBefore, notAfter;
        if (!OffsetToSystemTime(params.notBeforeOffsetSeconds, &notBefore) ||
            !OffsetToSystemTime(params.notAfterOffsetSeconds, &notAfter)) {
            SetErr(error, "bad validity", E_INVALIDARG); return CertHandle();
        }

        CRYPT_ALGORITHM_IDENTIFIER sigAlg = {};
        sigAlg.pszObjId = const_cast<LPSTR>(ec ? szOID_ECDSA_SHA256 : szOID_RSA_SHA256RSA);

        CRYPT_KEY_PROV_INFO kpi = {};
        kpi.dwKeySpec = 0;
        kpi.dwProvType = 0;
        kpi.pwszContainerName = const_cast<LPWSTR>(keyName.c_str());
        kpi.pwszProvName = const_cast<LPWSTR>(MS_KEY_STORAGE_PROVIDER);

        PCCERT_CONTEXT cert = CertCreateSelfSignCertificate(key, &subject, 0, &kpi, &sigAlg, &notBefore, &notAfter, &extensions);
        if (!cert) {
            SetErr(error, "CertCreateSelfSignCertificate", static_cast<long>(GetLastError()));
            return CertHandle();
        }
        // CERT_KEY_PROV_INFO (container name) is attached to the context by CertCreateSelfSignCertificate;
        // Schannel reopens the key by name. The key container is removed with the last reference.
        std::shared_ptr<void> owner(static_cast<void*>(new int(0)), [keyName](void* p) {
            delete static_cast<int*>(p);
            NCRYPT_PROV_HANDLE hp = 0;
            NCRYPT_KEY_HANDLE hk = 0;
            if (NCryptOpenStorageProvider(&hp, MS_KEY_STORAGE_PROVIDER, 0) == ERROR_SUCCESS) {
                if (NCryptOpenKey(hp, &hk, keyName.c_str(), 0, NCRYPT_SILENT_FLAG) == ERROR_SUCCESS)
                    NCryptDeleteKey(hk, 0);
                NCryptFreeObject(hp);
            }
        });
        guard.keep = true;   // handle released by the guard; the container is deleted by `owner`
        CertHandle h(cert);
        h.AttachOwner(std::move(owner));
        return h;
    } catch (...) {
        SetErr(error, "exception", E_FAIL);
        return CertHandle();
    }
}

// ----------------------------------------------------------------------------
// Server certificate verification
// ----------------------------------------------------------------------------

const char* VerifyResultName(VerifyResult r)
{
    switch (r) {
    case VerifyResult::Ok: return "Ok";
    case VerifyResult::ChainUntrusted: return "ChainUntrusted";
    case VerifyResult::HostnameMismatch: return "HostnameMismatch";
    case VerifyResult::Expired: return "Expired";
    case VerifyResult::NotYetValid: return "NotYetValid";
    case VerifyResult::WrongPin: return "WrongPin";
    case VerifyResult::RevocationFailed: return "RevocationFailed";
    case VerifyResult::Timeout: return "Timeout";
    default: return "Other";
    }
}

namespace {
struct StoreGuard {
    HCERTSTORE s = nullptr;
    ~StoreGuard() { if (s) CertCloseStore(s, 0); }
};
struct CertGuard {
    PCCERT_CONTEXT c = nullptr;
    ~CertGuard() { if (c) CertFreeCertificateContext(c); }
};
struct ChainGuard {
    PCCERT_CHAIN_CONTEXT c = nullptr;
    ~ChainGuard() { if (c) CertFreeCertificateChain(c); }
};

VerifyResult MapPolicyError(DWORD err, PCCERT_CONTEXT leaf, bool revocationOn, bool timedOut)
{
    switch (err) {
    case 0:
        return VerifyResult::Ok;
    case static_cast<DWORD>(CERT_E_EXPIRED): {
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        if (CompareFileTime(&now, &leaf->pCertInfo->NotBefore) < 0) return VerifyResult::NotYetValid;
        return VerifyResult::Expired;
    }
    case static_cast<DWORD>(CERT_E_CN_NO_MATCH):
        return VerifyResult::HostnameMismatch;
    case static_cast<DWORD>(CERT_E_UNTRUSTEDROOT):
    case static_cast<DWORD>(CERT_E_UNTRUSTEDTESTROOT):
    case static_cast<DWORD>(CERT_E_UNTRUSTEDCA):
    case static_cast<DWORD>(CERT_E_CHAINING):
    case static_cast<DWORD>(TRUST_E_CERT_SIGNATURE):
    case static_cast<DWORD>(CERT_E_PURPOSE):
        return VerifyResult::ChainUntrusted;
    case static_cast<DWORD>(CERT_E_REVOKED):
    case static_cast<DWORD>(CRYPT_E_REVOKED):
    case static_cast<DWORD>(CRYPT_E_NO_REVOCATION_CHECK):
    case static_cast<DWORD>(CRYPT_E_REVOCATION_OFFLINE):
    case static_cast<DWORD>(CERT_E_REVOCATION_FAILURE):
        return (revocationOn && timedOut) ? VerifyResult::Timeout : VerifyResult::RevocationFailed;
    default:
        return VerifyResult::Other;
    }
}
} // namespace

VerifyResult VerifyServerCertificate(const uint8_t* leafDer, size_t leafDerLen,
                                     const std::vector<std::vector<uint8_t>>& additionalChainDer,
                                     const VerifyParams& params, VerifyDetail* detail)
{
    VerifyDetail local;
    VerifyDetail& d = detail ? *detail : local;
    d = VerifyDetail();
    try {
        if (!leafDer || leafDerLen == 0 || leafDerLen > 0x7FFFFFFF) { d.hresult = E_INVALIDARG; return VerifyResult::Other; }
        if (params.pinCount > 2) { d.hresult = E_INVALIDARG; return VerifyResult::Other; }
        if (params.pinCount == 0 && !params.allowEmptyPinsForTestsOnly) { d.hresult = E_INVALIDARG; return VerifyResult::Other; }
        std::wstring wname = Widen(params.serverName);
        if (wname.empty()) { d.hresult = E_INVALIDARG; return VerifyResult::Other; }
        DWORD timeoutMs = params.urlRetrievalTimeoutMs;
        if (timeoutMs < 1) timeoutMs = 1;
        if (timeoutMs > 5000) timeoutMs = 5000;
        const bool revocationOn = params.revocation == RevocationMode::Online;

        StoreGuard store;
        store.s = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
        if (!store.s) { d.hresult = static_cast<int32_t>(GetLastError()); return VerifyResult::Other; }
        CertGuard leaf;
        if (!CertAddEncodedCertificateToStore(store.s, X509_ASN_ENCODING, leafDer, static_cast<DWORD>(leafDerLen),
                                              CERT_STORE_ADD_ALWAYS, &leaf.c)) {
            d.hresult = static_cast<int32_t>(GetLastError());
            return VerifyResult::Other;
        }
        for (size_t i = 0; i < additionalChainDer.size() && i < 16; ++i) {
            const std::vector<uint8_t>& c = additionalChainDer[i];
            if (c.empty() || c.size() > 0x7FFFFFFF) continue;
            CertAddEncodedCertificateToStore(store.s, X509_ASN_ENCODING, c.data(), static_cast<DWORD>(c.size()),
                                             CERT_STORE_ADD_USE_EXISTING, nullptr);
        }

        CERT_CHAIN_PARA chainPara = {};
        chainPara.cbSize = sizeof(chainPara);
        chainPara.dwUrlRetrievalTimeout = timeoutMs;
        DWORD chainFlags = 0;
        if (revocationOn)
            chainFlags |= CERT_CHAIN_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT | CERT_CHAIN_REVOCATION_ACCUMULATIVE_TIMEOUT;

        ULONGLONG t0 = GetTickCount64();
        ChainGuard chain;
        if (!CertGetCertificateChain(nullptr, leaf.c, nullptr, store.s, &chainPara, chainFlags, nullptr, &chain.c)) {
            d.hresult = static_cast<int32_t>(GetLastError());
            return VerifyResult::Other;
        }
        ULONGLONG elapsed = GetTickCount64() - t0;
        d.chainErrorStatus = chain.c->TrustStatus.dwErrorStatus;
        const bool timedOut = elapsed >= timeoutMs;

        SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl = {};
        ssl.cbSize = sizeof(ssl);
        ssl.dwAuthType = AUTHTYPE_SERVER;
        ssl.fdwChecks = (params.trustMode == TrustMode::PinnedSelfSigned) ? SECURITY_FLAG_IGNORE_UNKNOWN_CA : 0;
        ssl.pwszServerName = const_cast<LPWSTR>(wname.c_str());
        CERT_CHAIN_POLICY_PARA policyPara = {};
        policyPara.cbSize = sizeof(policyPara);
        policyPara.dwFlags = 0;
        policyPara.pvExtraPolicyPara = &ssl;
        CERT_CHAIN_POLICY_STATUS status = {};
        status.cbSize = sizeof(status);
        if (!CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain.c, &policyPara, &status)) {
            d.hresult = static_cast<int32_t>(GetLastError());
            return VerifyResult::Other;
        }
        d.policyError = status.dwError;
        if (status.dwError != 0) {
            d.hresult = static_cast<int32_t>(status.dwError);
            return MapPolicyError(status.dwError, leaf.c, revocationOn, timedOut);
        }
        // Revocation could not be determined although the policy passed: fail closed.
        if (revocationOn && (chain.c->TrustStatus.dwErrorStatus &
                             (CERT_TRUST_REVOCATION_STATUS_UNKNOWN | CERT_TRUST_IS_OFFLINE_REVOCATION | CERT_TRUST_IS_REVOKED))) {
            d.hresult = static_cast<int32_t>(CRYPT_E_NO_REVOCATION_CHECK);
            return timedOut ? VerifyResult::Timeout : VerifyResult::RevocationFailed;
        }

        // SPKI pin (constant time over the full pin set).
        uint8_t spki[32];
        if (!SpkiSha256(leafDer, leafDerLen, spki)) { d.hresult = E_FAIL; return VerifyResult::Other; }
        if (params.pinCount > 0) {
            bool match = false;
            for (uint32_t i = 0; i < params.pinCount; ++i)
                match |= ConstantTimeEqual(spki, params.pins[i], 32);
            if (!match) return VerifyResult::WrongPin;
        }
        return VerifyResult::Ok;
    } catch (...) {
        d.hresult = E_OUTOFMEMORY;
        return VerifyResult::Other;
    }
}

// ----------------------------------------------------------------------------
// Credentials
// ----------------------------------------------------------------------------

namespace {

// Acquire an Schannel credential: SCH_CREDENTIALS (TLS1.2+1.3) first, SCHANNEL_CRED (TLS1.2) fallback.
SECURITY_STATUS AcquireCreds(bool server, PCCERT_CONTEXT cert, CredHandle* out, bool tls12Only = false)
{
    TimeStamp ts;
    const DWORD protoMask12 = server ? SP_PROT_TLS1_2_SERVER : SP_PROT_TLS1_2_CLIENT;
    const DWORD protoMask13 = server ? SP_PROT_TLS1_3_SERVER : SP_PROT_TLS1_3_CLIENT;
    PCCERT_CONTEXT certs[1] = { cert };

    TLS_PARAMETERS tp = {};
    tp.grbitDisabledProtocols = static_cast<DWORD>(~(tls12Only ? protoMask12 : (protoMask12 | protoMask13)));
    SCH_CREDENTIALS sc = {};
    sc.dwVersion = SCH_CREDENTIALS_VERSION;
    sc.cTlsParameters = 1;
    sc.pTlsParameters = &tp;
    if (server) {
        sc.cCreds = 1;
        sc.paCred = certs;
        sc.dwFlags = SCH_CRED_NO_SYSTEM_MAPPER | SCH_USE_STRONG_CRYPTO;
    } else {
        sc.dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO;
    }
    SecInvalidateHandle(out);
    SECURITY_STATUS ss = AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W),
                                                   server ? SECPKG_CRED_INBOUND : SECPKG_CRED_OUTBOUND,
                                                   nullptr, &sc, nullptr, nullptr, out, &ts);
    if (ss == SEC_E_OK) return ss;

    // Fallback for OSes without SCH_CREDENTIALS: TLS1.2 only.
    SCHANNEL_CRED legacy = {};
    legacy.dwVersion = SCHANNEL_CRED_VERSION;
    legacy.grbitEnabledProtocols = protoMask12;
    if (server) {
        legacy.cCreds = 1;
        legacy.paCred = certs;
        legacy.dwFlags = SCH_CRED_NO_SYSTEM_MAPPER | SCH_USE_STRONG_CRYPTO;
    } else {
        legacy.dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO;
    }
    SecInvalidateHandle(out);
    return AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W),
                                     server ? SECPKG_CRED_INBOUND : SECPKG_CRED_OUTBOUND,
                                     nullptr, &legacy, nullptr, nullptr, out, &ts);
}

} // namespace

struct ServerCredential::Impl {
    CredHandle cred;
    CertHandle cert;
    Impl() { SecInvalidateHandle(&cred); }
    ~Impl() { if (SecIsValidHandle(&cred)) FreeCredentialsHandle(&cred); }
};

ServerCredential::~ServerCredential() { delete m_impl; }

std::shared_ptr<ServerCredential> ServerCredential::Create(const CertHandle& cert, std::string* error)
{
    try {
        if (!cert.Valid()) { SetErr(error, "no certificate", E_INVALIDARG); return nullptr; }
        std::shared_ptr<ServerCredential> sc(new ServerCredential());
        sc->m_impl = new Impl();
        sc->m_impl->cert = cert.Duplicate();
        SECURITY_STATUS ss = AcquireCreds(true, Ctx(sc->m_impl->cert), &sc->m_impl->cred);
        if (ss != SEC_E_OK) { SetErr(error, "AcquireCredentialsHandle(server)", ss); return nullptr; }
        return sc;
    } catch (...) {
        SetErr(error, "exception", E_FAIL);
        return nullptr;
    }
}

// ----------------------------------------------------------------------------
// Engine
// ----------------------------------------------------------------------------

struct TlsEngine::Impl {
    bool client = false;
    CredHandle clientCred;
    std::shared_ptr<ServerCredential> serverCred;
    CtxtHandle ctx;
    std::wstring target;

    EngineState state = EngineState::Handshaking;
    bool peerClosed = false;
    bool renegPending = false;
    Protocol proto = Protocol::None;
    SecPkgContext_StreamSizes sizes = {};
    bool haveSizes = false;

    std::vector<uint8_t> in;
    size_t inOff = 0;
    std::vector<uint8_t> out;
    std::vector<uint8_t> plain;
    std::vector<uint8_t> remoteLeaf;
    std::vector<std::vector<uint8_t>> remoteChain;

    SECURITY_STATUS lastStatus = SEC_E_OK;
    const char* failReason = "";

    enum class Step { Progress, NeedMore, Stop };

    Impl()
    {
        SecInvalidateHandle(&clientCred);
        std::memset(&ctx, 0, sizeof(ctx));
    }
    ~Impl()
    {
        if (CtxValid()) DeleteSecurityContext(&ctx);
        if (SecIsValidHandle(&clientCred)) FreeCredentialsHandle(&clientCred);
        // Do not leave key-derived plaintext around.
        if (!plain.empty()) SecureZeroMemory(plain.data(), plain.size());
    }

    bool CtxValid() const { return ctx.dwLower != 0 || ctx.dwUpper != 0; }
    size_t Pending() const { return in.size() - inOff; }
    CredHandle* Cred() { return client ? &clientCred : &serverCred->GetImpl()->cred; }

    void Fail(const char* reason, SECURITY_STATUS ss)
    {
        if (state == EngineState::Failed) return;
        state = EngineState::Failed;
        failReason = reason;
        lastStatus = ss;
        if (!plain.empty()) SecureZeroMemory(plain.data(), plain.size());
        plain.clear();
        in.clear();
        inOff = 0;
    }

    void AppendOutputs(SecBuffer* bufs, size_t count)
    {
        for (size_t i = 0; i < count; ++i) {
            if (bufs[i].pvBuffer) {
                if ((bufs[i].BufferType == SECBUFFER_TOKEN || bufs[i].BufferType == SECBUFFER_ALERT) && bufs[i].cbBuffer > 0) {
                    const uint8_t* p = static_cast<const uint8_t*>(bufs[i].pvBuffer);
                    out.insert(out.end(), p, p + bufs[i].cbBuffer);
                }
                FreeContextBuffer(bufs[i].pvBuffer);
                bufs[i].pvBuffer = nullptr;
            }
        }
    }

    // Runs one InitializeSecurityContext / AcceptSecurityContext call.
    // input may be null/0 for the very first client call or a shutdown token.
    SECURITY_STATUS RawHandshake(uint8_t* input, size_t inputLen, size_t* extraOut)
    {
        SecBuffer inB[2];
        inB[0].BufferType = SECBUFFER_TOKEN;
        inB[0].cbBuffer = static_cast<ULONG>(inputLen);
        inB[0].pvBuffer = input;
        inB[1].BufferType = SECBUFFER_EMPTY;
        inB[1].cbBuffer = 0;
        inB[1].pvBuffer = nullptr;
        SecBufferDesc inD = { SECBUFFER_VERSION, 2, inB };
        SecBuffer outB[3] = {};
        outB[0].BufferType = SECBUFFER_TOKEN;
        outB[1].BufferType = SECBUFFER_ALERT;
        outB[2].BufferType = SECBUFFER_EMPTY;
        SecBufferDesc outD = { SECBUFFER_VERSION, 3, outB };
        ULONG attrs = 0;
        TimeStamp ts;
        SECURITY_STATUS ss;
        const bool haveCtx = CtxValid();
        if (client) {
            ULONG req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                        ISC_RET_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_MANUAL_CRED_VALIDATION;
            ss = InitializeSecurityContextW(&clientCred, haveCtx ? &ctx : nullptr,
                                            const_cast<SEC_WCHAR*>(target.c_str()), req, 0, 0,
                                            (haveCtx && input) ? &inD : nullptr, 0, haveCtx ? nullptr : &ctx, &outD, &attrs, &ts);
        } else {
            ULONG req = ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT | ASC_REQ_CONFIDENTIALITY |
                        ASC_REQ_EXTENDED_ERROR | ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM;
            ss = AcceptSecurityContext(Cred(), haveCtx ? &ctx : nullptr, input ? &inD : nullptr, req, 0, &ctx, &outD, &attrs, &ts);
        }
        AppendOutputs(outB, 3);
        size_t extra = 0;
        if (extraOut) {
            for (int i = 0; i < 2; ++i)
                if (inB[i].BufferType == SECBUFFER_EXTRA) extra = inB[i].cbBuffer;
            *extraOut = extra;
        }
        return ss;
    }

    void ClientStart()
    {
        // First call: no context yet, no input.
        SecBuffer outB[3] = {};
        outB[0].BufferType = SECBUFFER_TOKEN;
        outB[1].BufferType = SECBUFFER_ALERT;
        outB[2].BufferType = SECBUFFER_EMPTY;
        SecBufferDesc outD = { SECBUFFER_VERSION, 3, outB };
        ULONG req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                    ISC_RET_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_MANUAL_CRED_VALIDATION;
        ULONG attrs = 0;
        TimeStamp ts;
        SECURITY_STATUS ss = InitializeSecurityContextW(&clientCred, nullptr, const_cast<SEC_WCHAR*>(target.c_str()),
                                                        req, 0, 0, nullptr, 0, &ctx, &outD, &attrs, &ts);
        AppendOutputs(outB, 3);
        if (ss != SEC_I_CONTINUE_NEEDED) Fail("client hello failed", ss);
        lastStatus = ss;
    }

    Step HandshakeStep(bool post)
    {
        uint8_t* p = in.data() + inOff;
        size_t len = Pending();
        size_t extra = 0;
        SECURITY_STATUS ss = RawHandshake(p, len, &extra);
        lastStatus = ss;
        switch (ss) {
        case SEC_E_INCOMPLETE_MESSAGE:
            return Step::NeedMore;
        case SEC_E_OK:
        case SEC_I_CONTINUE_NEEDED: {
            if (extra > len) { Fail("bad extra size", ss); return Step::Stop; }
            size_t consumed = len - extra;
            if (consumed == 0) return Step::NeedMore;
            inOff += consumed;
            if (post) {
                renegPending = false;
                return Step::Progress;
            }
            if (ss == SEC_E_OK) {
                if (!FinishHandshake()) return Step::Stop;
                return state == EngineState::Established ? Step::Progress : Step::Stop;
            }
            return Step::Progress;
        }
        case SEC_I_INCOMPLETE_CREDENTIALS:
            Fail("peer requested client credentials", ss);
            return Step::Stop;
        default:
            Fail(post ? "post-handshake failed" : "handshake failed", ss);
            return Step::Stop;
        }
    }

    bool FinishHandshake()
    {
        SECURITY_STATUS ss = QueryContextAttributesW(&ctx, SECPKG_ATTR_STREAM_SIZES, &sizes);
        if (ss != SEC_E_OK || sizes.cbMaximumMessage == 0) { Fail("stream sizes unavailable", ss); return false; }
        haveSizes = true;
        SecPkgContext_ConnectionInfo ci = {};
        ss = QueryContextAttributesW(&ctx, SECPKG_ATTR_CONNECTION_INFO, &ci);
        if (ss != SEC_E_OK) { Fail("connection info unavailable", ss); return false; }
        if (ci.dwProtocol & (SP_PROT_TLS1_3_CLIENT | SP_PROT_TLS1_3_SERVER)) proto = Protocol::Tls13;
        else if (ci.dwProtocol & (SP_PROT_TLS1_2_CLIENT | SP_PROT_TLS1_2_SERVER)) proto = Protocol::Tls12;
        else { Fail("protocol below TLS1.2", SEC_E_UNSUPPORTED_FUNCTION); return false; }

        if (client) {
            PCCERT_CONTEXT remote = nullptr;
            ss = QueryContextAttributesW(&ctx, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &remote);
            if (ss != SEC_E_OK || !remote) { Fail("no server certificate", ss); return false; }
            remoteLeaf.assign(remote->pbCertEncoded, remote->pbCertEncoded + remote->cbCertEncoded);
            remoteChain.clear();
            if (remote->hCertStore) {
                PCCERT_CONTEXT c = nullptr;
                while ((c = CertEnumCertificatesInStore(remote->hCertStore, c)) != nullptr) {
                    if (c->cbCertEncoded == remoteLeaf.size() &&
                        std::memcmp(c->pbCertEncoded, remoteLeaf.data(), remoteLeaf.size()) == 0)
                        continue;
                    if (remoteChain.size() >= 16) break;
                    remoteChain.emplace_back(c->pbCertEncoded, c->pbCertEncoded + c->cbCertEncoded);
                }
            }
            CertFreeCertificateContext(remote);
            state = EngineState::AwaitingVerification;
        } else {
            state = EngineState::Established;
        }
        return true;
    }

    Step DecryptStep()
    {
        uint8_t* p = in.data() + inOff;
        size_t len = Pending();
        SecBuffer b[4] = {};
        b[0].BufferType = SECBUFFER_DATA;
        b[0].cbBuffer = static_cast<ULONG>(len);
        b[0].pvBuffer = p;
        b[1].BufferType = SECBUFFER_EMPTY;
        b[2].BufferType = SECBUFFER_EMPTY;
        b[3].BufferType = SECBUFFER_EMPTY;
        SecBufferDesc d = { SECBUFFER_VERSION, 4, b };
        SECURITY_STATUS ss = DecryptMessage(&ctx, &d, 0, nullptr);
        lastStatus = ss;
        SecBuffer* data = nullptr;
        size_t extra = 0;
        for (int i = 0; i < 4; ++i) {
            if (b[i].BufferType == SECBUFFER_DATA && !data) data = &b[i];
            if (b[i].BufferType == SECBUFFER_EXTRA) extra = b[i].cbBuffer;
        }
        switch (ss) {
        case SEC_E_INCOMPLETE_MESSAGE:
            return Step::NeedMore;
        case SEC_E_OK:
        case SEC_I_RENEGOTIATE: {
            if (extra > len) { Fail("bad extra size", ss); return Step::Stop; }
            if (ss == SEC_I_RENEGOTIATE) {
                // TLS1.2 renegotiation would present an unverified certificate: refuse.
                // TLS1.3 post-handshake messages (tickets, KeyUpdate) are processed.
                if (proto != Protocol::Tls13) { Fail("renegotiation not supported", ss); return Step::Stop; }
                renegPending = true;
            } else if (data && data->cbBuffer > 0) {
                if (plain.size() + data->cbBuffer > kMaxPlainPending) { Fail("plaintext backlog", ss); return Step::Stop; }
                const uint8_t* dp = static_cast<const uint8_t*>(data->pvBuffer);
                plain.insert(plain.end(), dp, dp + data->cbBuffer);
            }
            size_t consumed = len - extra;
            if (consumed == 0 && ss == SEC_E_OK) return Step::NeedMore;
            inOff += consumed;
            return Step::Progress;
        }
        case SEC_I_CONTEXT_EXPIRED:
            peerClosed = true;
            state = EngineState::Closed;
            in.clear();
            inOff = 0;
            return Step::Stop;
        default:
            Fail("decrypt failed", ss);
            return Step::Stop;
        }
    }

    void Pump()
    {
        for (;;) {
            if (state != EngineState::Handshaking && state != EngineState::Established) break;
            if (Pending() == 0) break;
            Step s = (state == EngineState::Handshaking || renegPending)
                         ? HandshakeStep(state == EngineState::Established)
                         : DecryptStep();
            if (s != Step::Progress) break;
        }
        if (inOff > 0) {
            if (inOff >= in.size()) { in.clear(); }
            else in.erase(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(inOff));
            inOff = 0;
        }
        if ((state == EngineState::Handshaking || state == EngineState::Established) && in.size() > kMaxPendingIncomplete)
            Fail("oversized or malformed record", SEC_E_INVALID_TOKEN);
    }
};

TlsEngine::~TlsEngine() { delete m_impl; }

std::unique_ptr<TlsEngine> TlsEngine::CreateClient(const ClientParams& p, std::string* error)
{
    try {
        if (p.serverName.empty()) { SetErr(error, "serverName required", E_INVALIDARG); return nullptr; }
        std::wstring target = Widen(p.serverName);
        if (target.empty()) { SetErr(error, "bad serverName", E_INVALIDARG); return nullptr; }
        std::unique_ptr<TlsEngine> e(new TlsEngine());
        e->m_impl = new Impl();
        Impl& im = *e->m_impl;
        im.client = true;
        im.target = target;
        SECURITY_STATUS ss = AcquireCreds(false, nullptr, &im.clientCred, p.tls12Only);
        if (ss != SEC_E_OK) { SetErr(error, "AcquireCredentialsHandle(client)", ss); return nullptr; }
        im.ClientStart();
        if (im.state == EngineState::Failed) { SetErr(error, "InitializeSecurityContext", im.lastStatus); return nullptr; }
        return e;
    } catch (...) {
        SetErr(error, "exception", E_FAIL);
        return nullptr;
    }
}

std::unique_ptr<TlsEngine> TlsEngine::CreateServer(const ServerParams& p, std::string* error)
{
    try {
        if (!p.credential || !p.credential->GetImpl()) { SetErr(error, "credential required", E_INVALIDARG); return nullptr; }
        std::unique_ptr<TlsEngine> e(new TlsEngine());
        e->m_impl = new Impl();
        e->m_impl->client = false;
        e->m_impl->serverCred = p.credential;
        return e;
    } catch (...) {
        SetErr(error, "exception", E_FAIL);
        return nullptr;
    }
}

bool TlsEngine::Feed(const uint8_t* cipherIn, size_t n)
{
    Impl& im = *m_impl;
    try {
        if (im.state == EngineState::Failed) return false;
        if (im.state == EngineState::Closed) return true;
        if (n > 0 && !cipherIn) { im.Fail("null input", E_INVALIDARG); return false; }
        size_t i = 0;
        do {
            size_t slice = (std::min)(n - i, kFeedSlice);
            if (im.state == EngineState::AwaitingVerification) {
                if (im.Pending() + slice > kMaxBufferedVerification) { im.Fail("verification backlog", E_OUTOFMEMORY); return false; }
                if (slice) im.in.insert(im.in.end(), cipherIn + i, cipherIn + i + slice);
            } else {
                if (slice) im.in.insert(im.in.end(), cipherIn + i, cipherIn + i + slice);
                im.Pump();
            }
            i += slice;
        } while (i < n && (im.state == EngineState::Handshaking || im.state == EngineState::Established ||
                           im.state == EngineState::AwaitingVerification));
        return im.state != EngineState::Failed;
    } catch (...) {
        im.Fail("exception", E_FAIL);
        return false;
    }
}

size_t TlsEngine::TakeOutgoing(std::vector<uint8_t>& out)
{
    Impl& im = *m_impl;
    size_t n = im.out.size();
    try {
        out.insert(out.end(), im.out.begin(), im.out.end());
    } catch (...) {
        im.Fail("exception", E_OUTOFMEMORY);
        return 0;
    }
    im.out.clear();
    return n;
}

bool TlsEngine::Encrypt(const uint8_t* plainIn, size_t n, std::vector<uint8_t>& cipherOut)
{
    Impl& im = *m_impl;
    try {
        if (im.state != EngineState::Established || !im.haveSizes) return false;
        if (n == 0) return true;
        if (!plainIn) return false;
        const size_t maxMsg = im.sizes.cbMaximumMessage;
        std::vector<uint8_t> buf(im.sizes.cbHeader + maxMsg + im.sizes.cbTrailer);
        size_t off = 0;
        while (off < n) {
            size_t chunk = (std::min)(n - off, maxMsg);
            std::memcpy(buf.data() + im.sizes.cbHeader, plainIn + off, chunk);
            SecBuffer b[4] = {};
            b[0].BufferType = SECBUFFER_STREAM_HEADER;
            b[0].cbBuffer = im.sizes.cbHeader;
            b[0].pvBuffer = buf.data();
            b[1].BufferType = SECBUFFER_DATA;
            b[1].cbBuffer = static_cast<ULONG>(chunk);
            b[1].pvBuffer = buf.data() + im.sizes.cbHeader;
            b[2].BufferType = SECBUFFER_STREAM_TRAILER;
            b[2].cbBuffer = im.sizes.cbTrailer;
            b[2].pvBuffer = buf.data() + im.sizes.cbHeader + chunk;
            b[3].BufferType = SECBUFFER_EMPTY;
            SecBufferDesc d = { SECBUFFER_VERSION, 4, b };
            SECURITY_STATUS ss = EncryptMessage(&im.ctx, 0, &d, 0);
            if (ss != SEC_E_OK) { im.Fail("encrypt failed", ss); SecureZeroMemory(buf.data(), buf.size()); return false; }
            size_t total = static_cast<size_t>(b[0].cbBuffer) + b[1].cbBuffer + b[2].cbBuffer;
            cipherOut.insert(cipherOut.end(), buf.data(), buf.data() + total);
            off += chunk;
        }
        SecureZeroMemory(buf.data(), buf.size());
        return true;
    } catch (...) {
        im.Fail("exception", E_FAIL);
        return false;
    }
}

size_t TlsEngine::TakePlain(std::vector<uint8_t>& out)
{
    Impl& im = *m_impl;
    if (im.state != EngineState::Established && !(im.state == EngineState::Closed && im.peerClosed)) return 0;
    size_t n = im.plain.size();
    try {
        out.insert(out.end(), im.plain.begin(), im.plain.end());
    } catch (...) {
        im.Fail("exception", E_OUTOFMEMORY);
        return 0;
    }
    SecureZeroMemory(im.plain.data(), im.plain.size());
    im.plain.clear();
    return n;
}

bool TlsEngine::CompleteVerification(bool ok)
{
    Impl& im = *m_impl;
    if (im.state != EngineState::AwaitingVerification) return false;
    if (!ok) { im.Fail("certificate verification rejected", SEC_E_UNTRUSTED_ROOT); return false; }
    try {
        im.state = EngineState::Established;
        im.Pump();
    } catch (...) {
        im.Fail("exception", E_FAIL);
    }
    return im.state == EngineState::Established || im.state == EngineState::Closed;
}

void TlsEngine::Shutdown()
{
    Impl& im = *m_impl;
    if (im.state == EngineState::Failed || im.state == EngineState::Closed) return;
    try {
        if (im.state == EngineState::Established && im.CtxValid()) {
            DWORD token = SCHANNEL_SHUTDOWN;
            SecBuffer tb;
            tb.BufferType = SECBUFFER_TOKEN;
            tb.cbBuffer = sizeof(token);
            tb.pvBuffer = &token;
            SecBufferDesc td = { SECBUFFER_VERSION, 1, &tb };
            if (ApplyControlToken(&im.ctx, &td) == SEC_E_OK)
                im.RawHandshake(nullptr, 0, nullptr);   // produces close_notify into im.out
        }
    } catch (...) {
    }
    // Local close: further decrypt is not attempted; plaintext already decrypted stays drainable only
    // through the Established path, so drop it to keep semantics simple.
    im.state = EngineState::Closed;
    im.in.clear();
    im.inOff = 0;
    im.plain.clear();
}

EngineState TlsEngine::State() const { return m_impl->state; }
bool TlsEngine::IsClient() const { return m_impl->client; }
bool TlsEngine::PeerClosedCleanly() const { return m_impl->peerClosed; }
Protocol TlsEngine::NegotiatedProtocol() const { return m_impl->proto; }
std::vector<uint8_t> TlsEngine::RemoteCertificateDer() const { return m_impl->remoteLeaf; }
std::vector<std::vector<uint8_t>> TlsEngine::RemoteChainDer() const { return m_impl->remoteChain; }
int32_t TlsEngine::LastStatus() const { return static_cast<int32_t>(m_impl->lastStatus); }
const char* TlsEngine::FailureReason() const { return m_impl->failReason; }

} // namespace Tls
} // namespace AutoReconnect
