#include "mods/AuctionHouse.h"
#include "mods/ItemLock.h"
#include "protocol/AuctionHouseProtocol.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "net/Network.h"
#include "MinHook.h"

#include <windows.h>
#include <sql.h>
#include <sqlext.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "odbc32.lib")

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

extern lua_State* L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Mods {
namespace AuctionHouse {

namespace {

using namespace AuctionHouseProtocol;

// ============================================================================
// VERIFIED NATIVE ZONESERVER RVAs (ZoneServer_Regular_1_0_x64, Base 0x140000000)
// ============================================================================
constexpr uintptr_t kRvaSelectSearchGroupTotalRowCount = 0x402D00;
constexpr uintptr_t kRvaSelectSearchPageInfo           = 0x403040;
constexpr uintptr_t kRvaSelectSellInfo                 = 0x4019A0;
constexpr uintptr_t kRvaReConnectDataBase              = 0x3DB110;

constexpr uintptr_t kRvaCheckRegist                    = 0x2BE120;
constexpr uintptr_t kRvaRegistItem                     = 0x2BE4C0;
constexpr uintptr_t kRvaCheckModifyPrice               = 0x2BEE00;
constexpr uintptr_t kRvaModifyPrice                    = 0x2B5C70;
constexpr uintptr_t kRvaCheckBuy                       = 0x2BF7E0;
constexpr uintptr_t kRvaReRegist                       = 0x2B65C0;
constexpr uintptr_t kRvaCheckBuyComplete               = 0x2B86E0;
constexpr uintptr_t kRvaBuyComplete                    = 0x2B8B40;
constexpr uintptr_t kRvaCheckSellComplete              = 0x2B8760;
constexpr uintptr_t kRvaSellComplete                   = 0x2B8D70;
constexpr uintptr_t kRvaProcSellWaitItem               = 0x2BD050;
constexpr uintptr_t kRvaSellWaitItem                   = 0x2B47F0;
constexpr uintptr_t kRvaCompleteBuy                    = 0x2C51A0;
constexpr uintptr_t kRvaSubCompleteBuyProcBuy          = 0x2C6420;
constexpr uintptr_t kRvaUpdateBuyRollBack              = 0x2B10B0;

constexpr uintptr_t kRvaCalcTaxRate                    = 0x24AAB0;
constexpr uintptr_t kRvaSetPatriarchTaxMoney           = 0x249930;
constexpr uintptr_t kRvaSendTaxRateMsg                 = 0x249B30;

constexpr uintptr_t kRvaGetDalant                      = 0x00F710;
constexpr uintptr_t kRvaGetGold                        = 0x00F720;
constexpr uintptr_t kRvaAddDalant                      = 0x02D140;
constexpr uintptr_t kRvaSubDalant                      = 0x02D280;
constexpr uintptr_t kRvaAddGold                        = 0x02D370;
constexpr uintptr_t kRvaSubGold                        = 0x02D4B0;
constexpr uintptr_t kRvaCanAddMoneyForMaxLimMoney      = 0x019BA0;
constexpr uintptr_t kRvaCanAddMoneyForMaxLimGold       = 0x019C20;
constexpr uintptr_t kRvaSendMsgAlterMoneyInform        = 0x0A2A00;

// Verified CPlayer / CRFNewDatabase / CUnmannedTraderRegistItemInfo field offsets (x64 asm-verified)
constexpr uintptr_t kCPlayerStride          = 0xC6E0;
constexpr uint32_t  kMaxPlayers             = 2532;
constexpr uintptr_t kOffObjIndex            = 0x12;   // CGameObject::m_ObjID.m_wIndex (uint16_t)
constexpr uintptr_t kOffObjSerial           = 0x14;   // CGameObject::m_dwObjSerial (uint32_t)
constexpr uintptr_t kOffCorpse              = 0x20;   // CGameObject::m_bCorpse (bool)
constexpr uintptr_t kOffOper                = 0x751;  // CPlayer::m_bOper (bool)
constexpr uintptr_t kOffUserGrade           = 0x754;  // CPlayer::m_byUserDgr (uint8_t)
constexpr uintptr_t kOffParam               = 0x7A0;  // CPlayer::m_Param (CPlayerDB)
constexpr uintptr_t kOffDTradeMode          = 0xABF8; // CPlayer::m_pmTrd.bDTradeMode (bool)

constexpr uintptr_t kOffDbStmtSelect        = 0x18;   // CRFNewDatabase::m_hStmtSelect (SQLHSTMT)
constexpr uintptr_t kOffRegInfoSerial       = 0x00;   // CUnmannedTraderRegistItemInfo::m_dwRegistSerial
constexpr uintptr_t kOffRegInfoBuyer        = 0x1C;   // CUnmannedTraderRegistItemInfo::m_dwBuyerSerial

// ============================================================================
// NATIVE STRUCT LAYOUTS (verified against ZoneServer .exe.h & .exe.asm)
// ============================================================================
struct NativePageInfoEntry {
    uint32_t dwSerial;
    uint32_t dwK;
    uint64_t dwD;
    uint32_t dwU;
    uint32_t dwPrice;
    uint32_t dwOwner;
    char     wszOwnerName[17];
    int64_t  tRegdate;
    uint8_t  bySellturm;
    uint32_t dwT;
    uint64_t lnUID;
};
static_assert(sizeof(NativePageInfoEntry) == 0x48, "NativePageInfoEntry stride must match 0x48");
static_assert(offsetof(NativePageInfoEntry, dwK) == 0x04, "dwK offset mismatch");
static_assert(offsetof(NativePageInfoEntry, dwD) == 0x08, "dwD offset mismatch");
static_assert(offsetof(NativePageInfoEntry, dwU) == 0x10, "dwU offset mismatch");
static_assert(offsetof(NativePageInfoEntry, tRegdate) == 0x30, "tRegdate offset mismatch");
static_assert(offsetof(NativePageInfoEntry, lnUID) == 0x40, "lnUID offset mismatch");

struct NativePageInfo {
    uint32_t            dwCnt;
    NativePageInfoEntry list[10];
};
static_assert(offsetof(NativePageInfo, list) == 0x08, "NativePageInfo::list offset must be 0x08");

struct NativeSellerInfo {
    uint32_t dwPrice;
    uint32_t dwSeller;
    uint8_t  byRaceSexCode;
    uint32_t dwDalant;
    uint32_t dwGuildSerial;
    uint32_t dwAccountSerial;
    char     szAccountID[21];
    char     wszName[17];
    uint32_t dwTax;
};
static_assert(offsetof(NativeSellerInfo, dwSeller) == 0x04, "dwSeller offset mismatch");
static_assert(offsetof(NativeSellerInfo, byRaceSexCode) == 0x08, "byRaceSexCode offset mismatch");
static_assert(offsetof(NativeSellerInfo, dwDalant) == 0x0C, "dwDalant offset mismatch");
static_assert(offsetof(NativeSellerInfo, dwGuildSerial) == 0x10, "dwGuildSerial offset mismatch");
static_assert(offsetof(NativeSellerInfo, dwAccountSerial) == 0x14, "dwAccountSerial offset mismatch");
static_assert(offsetof(NativeSellerInfo, szAccountID) == 0x18, "szAccountID offset mismatch");
static_assert(offsetof(NativeSellerInfo, wszName) == 0x2D, "wszName offset mismatch");
static_assert(offsetof(NativeSellerInfo, dwTax) == 0x40, "dwTax offset mismatch");

// Verified from SubCompleteBuyFindBuyer & UpdateBuyRollBack asm (+0x00 wInx, +0x04 dwBuyer)
struct NativeBuyWaitBatchHeader {
    uint16_t wInx;
    uint32_t dwBuyer;
};
static_assert(offsetof(NativeBuyWaitBatchHeader, dwBuyer) == 0x04, "dwBuyer offset must be 0x04");

struct NativeBuyWaitEntry {
    uint32_t dwRegistSerial;
    uint32_t dwSeller;
    char     szAccountID[21];
    uint32_t dwAccountSerial;
    char     wszName[17];
    uint8_t  byProcRet;
    uint32_t dwTax;
    uint8_t  byOldState;
    uint8_t  byInveninx;
    uint32_t dwK;
    uint64_t dwD;
    uint32_t dwU;
    uint32_t dwPrice;
    uint32_t dwT;
    uint64_t lnUID;
};

struct NativeBuyRollbackEntry {
    uint8_t  byProcRet;
    uint32_t dwRegistSerial;
    uint8_t  byOldState;
};
static_assert(sizeof(NativeBuyRollbackEntry) == 0x0C, "NativeBuyRollbackEntry stride must be 0x0C");
static_assert(offsetof(NativeBuyRollbackEntry, dwRegistSerial) == 0x04, "dwRegistSerial offset mismatch");

struct NativeBuyRollbackBatch {
    uint16_t               wInx;
    uint32_t               dwBuyer;
    uint8_t                byRace;
    uint8_t                byType;
    uint8_t                byNum;
    NativeBuyRollbackEntry List[10];
};
static_assert(offsetof(NativeBuyRollbackBatch, dwBuyer) == 0x04, "rollback dwBuyer offset mismatch");
static_assert(offsetof(NativeBuyRollbackBatch, byNum) == 0x0A, "rollback byNum offset mismatch");
static_assert(offsetof(NativeBuyRollbackBatch, List) == 0x0C, "rollback List offset mismatch");

#pragma pack(push, 1)

struct NativeRegItemRequest {
    uint8_t  byStoreIndex;
    uint16_t wItemSerial;
    uint8_t  byAmount;
    uint8_t  byItemTableCode;
    uint16_t wItemIndex;
    uint32_t dwPrice;
    uint8_t  byTax;
    int32_t  bUseNpcLink;
};
static_assert(sizeof(NativeRegItemRequest) == 16, "NativeRegItemRequest must be 16B");

struct NativeSearchListRequest {
    uint8_t  byStoreIndex;
    uint8_t  byDivision;
    uint8_t  byClass;
    uint8_t  bySubClass;
    uint8_t  bySortType;
    uint32_t dwVer;
    uint8_t  byPage;
    int32_t  bUseNpcLink;
};
static_assert(sizeof(NativeSearchListRequest) == 14, "NativeSearchListRequest must be 14B");

struct NativeBuyItemRequest {
    struct Entry {
        uint32_t dwRegistSerial;
        uint32_t dwPrice;
    };
    uint8_t  byDivision;
    uint8_t  byClass;
    uint8_t  bySubClass;
    uint32_t dwVer;
    uint8_t  byStoreIndex;
    uint8_t  byNum;
    Entry    List[10];
    int32_t  bUseNpcLink;
};
static_assert(sizeof(NativeBuyItemRequest) == 93, "NativeBuyItemRequest must be 93B");

struct NativeRegistErrorResult {
    uint8_t  byRet;
    uint16_t wItemSerial;
    uint32_t dwRetParam1;
};
static_assert(sizeof(NativeRegistErrorResult) == 7, "NativeRegistErrorResult must be 7B");

struct NativeTaxRateResult {
    uint8_t  byTaxRate;
    uint32_t dwEmblemBack;
    uint32_t dwEmblemMark;
    char     wszGuildName[17];
};
static_assert(sizeof(NativeTaxRateResult) == 26, "NativeTaxRateResult must be 26B");

#pragma pack(pop)

// ============================================================================
// RUNTIME POLICY & STATE
// ============================================================================
struct PolicyConfig {
    bool         enabled        = false;
    bool         crossRace      = true;
    CurrencyMode currencyMode   = CurrencyMode::Gold;
    std::string  currencyLabel  = "Gold";
    bool         zeroTax        = true;
    uint8_t      taxRatePercent = 0;
    uint32_t     flatRegFee     = 0;
    bool         allowPortable  = true;
    uint16_t     npcButtonId    = static_cast<uint16_t>(DefaultNpcButtonId);
    uint32_t     maxPrice       = MaxAuctionPriceCap;
    std::string  billingDsn;
    std::string  billingUser;
    std::string  billingPass;
    bool         logOperations  = false;
};

PolicyConfig g_Policy;
std::mutex   g_PolicyMutex;

std::atomic<bool>     g_HooksInstalled{false};
std::atomic<bool>     g_BillingDbReady{false};
std::atomic<uint64_t> g_LastSweepTickMs{0};

Detail::BuyerScopedSerialGuard g_InFlightSerials;

// Per-player account ID & Cash balance caches (updated off-thread, read O(1) on CMainThread)
std::mutex g_AccountCacheMutex;
std::unordered_map<uint32_t, std::string> g_CharSerialToAccount;
std::unordered_map<std::string, uint64_t> g_AccountCashCache;

// Async DB -> CMainThread result queues
struct ClaimedPayoutRow {
    int64_t     id            = 0;
    int32_t     registSerial  = 0;
    int64_t     amount        = 0;
    uint8_t     currency      = 0;
    std::string sellerAccount;
};

struct PendingClaimBatch {
    uint32_t                      charSerial    = 0;
    std::string                   accountId;
    bool                          hasCashBal    = false;
    uint64_t                      cashBalance   = 0;
    std::vector<ClaimedPayoutRow> rows;
};

struct CashBalanceSyncResult {
    uint32_t    charSerial  = 0;
    std::string accountId;
    uint64_t    cashBalance = 0;
};

Synaptix::BoundedMpscQueue<PendingClaimBatch, 1024>     g_ClaimedBatches;
Synaptix::BoundedMpscQueue<CashBalanceSyncResult, 1024> g_CashSyncResults;

// ============================================================================
// DEDICATED BILLING ODBC CONNECTION (used ONLY when Currency == "cash")
// NEVER borrows ZoneServer's m_pWorldDB->m_hDbc.
// ============================================================================
std::mutex g_BillingDbMutex;
SQLHENV    g_BillingEnv = SQL_NULL_HENV;
SQLHDBC    g_BillingDbc = SQL_NULL_HDBC;

void LogMsg(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    SynaptixLog(buf);
}

void LogVerbose(const char* fmt, ...) {
    {
        std::lock_guard<std::mutex> lk(g_PolicyMutex);
        if (!g_Policy.logOperations) return;
    }
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    SynaptixLog(buf);
}

void SendGmChat(void* pPlayer, const char* msg) {
    if (!pPlayer || !msg) return;
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    if (!base) return;
    using tSendDataChatTrans = void(__fastcall*)(void*, int, uint32_t, uint32_t, int, char*, uint32_t, void*);
    auto fnSendChat = reinterpret_cast<tSendDataChatTrans>(base + RVA::SendData_ChatTrans);
    char buf[256] = {};
    strncpy_s(buf, sizeof(buf), msg, _TRUNCATE);
    fnSendChat(pPlayer, 0, 0xFFFFFFFFu, 0xFFu, 0, buf, 0xFFu, nullptr);
}

PolicyConfig SnapshotPolicy() {
    std::lock_guard<std::mutex> lk(g_PolicyMutex);
    return g_Policy;
}

constexpr uint16_t MakeMsgType(uint8_t t0, uint8_t t1) {
    return static_cast<uint16_t>((static_cast<uint16_t>(t1) << 8) | t0);
}

bool ValidatePlayerPtr(void* pPlayer, uint16_t& outIdx, uint32_t& outSerial) {
    if (!pPlayer) return false;
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return false;
    uintptr_t arrBase = base + RVA::g_Player;
    uintptr_t ptr = reinterpret_cast<uintptr_t>(pPlayer);
    if (ptr < arrBase) return false;
    uintptr_t diff = ptr - arrBase;
    if ((diff % kCPlayerStride) != 0) return false;
    uintptr_t idx = diff / kCPlayerStride;
    if (idx >= kMaxPlayers) return false;
    if (IsBadReadPtr(pPlayer, 0x800)) return false;

    const auto* bytes = reinterpret_cast<const uint8_t*>(pPlayer);
    if (*(bytes + kOffOper) == 0) return false; // Must be active/online (m_bOper != 0)
    uint32_t serial = *reinterpret_cast<const uint32_t*>(bytes + kOffObjSerial);
    if (serial == 0 || serial == 0xFFFFFFFFu) return false;

    outIdx = static_cast<uint16_t>(idx);
    outSerial = serial;
    return true;
}

void* FindOnlinePlayerBySerial(uint32_t charSerial, uint16_t* outIdx = nullptr) {
    if (charSerial == 0 || charSerial == 0xFFFFFFFFu) return nullptr;
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return nullptr;
    uintptr_t arrBase = base + RVA::g_Player;
    for (uint32_t i = 0; i < kMaxPlayers; ++i) {
        auto* p = reinterpret_cast<uint8_t*>(arrBase + static_cast<uintptr_t>(i) * kCPlayerStride);
        if (*(p + kOffOper) == 0) continue;
        uint32_t ser = *reinterpret_cast<const uint32_t*>(p + kOffObjSerial);
        if (ser == charSerial) {
            if (outIdx) *outIdx = static_cast<uint16_t>(i);
            return p;
        }
    }
    return nullptr;
}

void* ParamPtrToPlayer(void* pParam) {
    if (!pParam) return nullptr;
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return nullptr;
    uintptr_t ptr = reinterpret_cast<uintptr_t>(pParam);
    if (ptr < kOffParam) return nullptr;
    uintptr_t candidate = ptr - kOffParam;
    uint16_t idx = 0;
    uint32_t ser = 0;
    if (!ValidatePlayerPtr(reinterpret_cast<void*>(candidate), idx, ser)) {
        return nullptr;
    }
    return reinterpret_cast<void*>(candidate);
}

std::string LookupCachedAccountId(uint32_t charSerial) {
    std::lock_guard<std::mutex> lk(g_AccountCacheMutex);
    auto it = g_CharSerialToAccount.find(charSerial);
    return (it != g_CharSerialToAccount.end()) ? it->second : std::string();
}

uint64_t LookupCachedCashBalance(const std::string& accountId) {
    if (accountId.empty()) return 0;
    std::lock_guard<std::mutex> lk(g_AccountCacheMutex);
    auto it = g_AccountCashCache.find(accountId);
    return (it != g_AccountCashCache.end()) ? it->second : 0ull;
}

void UpdateCachedCashBalance(const std::string& accountId, uint64_t newBal) {
    if (accountId.empty()) return;
    std::lock_guard<std::mutex> lk(g_AccountCacheMutex);
    g_AccountCashCache[accountId] = newBal;
}

void AdjustCachedCashBalanceDelta(const std::string& accountId, int64_t delta) {
    if (accountId.empty() || delta == 0) return;
    std::lock_guard<std::mutex> lk(g_AccountCacheMutex);
    auto it = g_AccountCashCache.find(accountId);
    if (it == g_AccountCashCache.end()) return;
    if (delta < 0) {
        const uint64_t sub = static_cast<uint64_t>(-delta);
        it->second = (it->second > sub) ? (it->second - sub) : 0ull;
    } else {
        it->second += static_cast<uint64_t>(delta);
    }
}

void CloseBillingDbLocked() {
    if (g_BillingDbc != SQL_NULL_HDBC) {
        SQLDisconnect(g_BillingDbc);
        SQLFreeHandle(SQL_HANDLE_DBC, g_BillingDbc);
        g_BillingDbc = SQL_NULL_HDBC;
    }
    if (g_BillingEnv != SQL_NULL_HENV) {
        SQLFreeHandle(SQL_HANDLE_ENV, g_BillingEnv);
        g_BillingEnv = SQL_NULL_HENV;
    }
}

bool EnsureBillingConnectedLocked(const PolicyConfig& cfg) {
    if (cfg.billingDsn.empty()) {
        return false;
    }
    if (g_BillingDbc != SQL_NULL_HDBC) {
        SQLUINTEGER isDead = SQL_CD_FALSE;
        SQLRETURN r = SQLGetConnectAttrA(g_BillingDbc, SQL_ATTR_CONNECTION_DEAD, &isDead, 0, nullptr);
        if (SQL_SUCCEEDED(r) && isDead == SQL_CD_FALSE) {
            return true;
        }
        SQLDisconnect(g_BillingDbc);
        SQLFreeHandle(SQL_HANDLE_DBC, g_BillingDbc);
        g_BillingDbc = SQL_NULL_HDBC;
    }

    if (g_BillingEnv == SQL_NULL_HENV) {
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &g_BillingEnv))) {
            return false;
        }
        SQLSetEnvAttr(g_BillingEnv, SQL_ATTR_ODBC_VERSION, reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3), 0);
    }

    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_DBC, g_BillingEnv, &g_BillingDbc))) {
        return false;
    }
    SQLSetConnectAttrA(g_BillingDbc, SQL_ATTR_LOGIN_TIMEOUT, reinterpret_cast<SQLPOINTER>(2), 0);

    SQLRETURN ret = SQL_ERROR;
    if (!cfg.billingUser.empty()) {
        ret = SQLConnectA(
            g_BillingDbc,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(cfg.billingDsn.c_str())), SQL_NTS,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(cfg.billingUser.c_str())), SQL_NTS,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(cfg.billingPass.c_str())), SQL_NTS);
    }
    if (!SQL_SUCCEEDED(ret)) {
        SQLCHAR outConn[512]{};
        SQLSMALLINT outLen = 0;
        std::string connStr = "DSN=" + cfg.billingDsn + ";Trusted_Connection=Yes;";
        ret = SQLDriverConnectA(
            g_BillingDbc, nullptr,
            reinterpret_cast<SQLCHAR*>(const_cast<char*>(connStr.c_str())), SQL_NTS,
            outConn, sizeof(outConn), &outLen, SQL_DRIVER_NOPROMPT);
    }

    if (!SQL_SUCCEEDED(ret)) {
        SQLFreeHandle(SQL_HANDLE_DBC, g_BillingDbc);
        g_BillingDbc = SQL_NULL_HDBC;
        return false;
    }
    return true;
}

// Executed asynchronously on AsyncDbWorker — NEVER holds g_LuaMutex or blocks CMainThread.
bool ProbeBillingDatabaseWorker(const PolicyConfig& cfg) {
    if (cfg.billingDsn.empty()) {
        g_BillingDbReady.store(false, std::memory_order_release);
        return false;
    }
    std::lock_guard<std::mutex> lk(g_BillingDbMutex);
    if (!EnsureBillingConnectedLocked(cfg)) {
        g_BillingDbReady.store(false, std::memory_order_release);
        return false;
    }

    SQLHSTMT stmt = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_BillingDbc, &stmt))) {
        g_BillingDbReady.store(false, std::memory_order_release);
        return false;
    }
    SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(2), 0);
    const char* probeSql = "SELECT TOP 1 [Cash] FROM [dbo].[tbl_UserStatus] WITH (NOLOCK)";
    SQLRETURN ret = SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(probeSql)), SQL_NTS);
    const bool ok = SQL_SUCCEEDED(ret) || ret == SQL_NO_DATA;
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    g_BillingDbReady.store(ok, std::memory_order_release);
    return ok;
}

bool BillingQueryCashInternal(const PolicyConfig& cfg, const std::string& accountId, uint64_t& outCash) {
    outCash = 0;
    if (accountId.empty() || !g_BillingDbReady.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lk(g_BillingDbMutex);
    if (!EnsureBillingConnectedLocked(cfg)) return false;

    SQLHSTMT stmt = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_BillingDbc, &stmt))) return false;
    SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(2), 0);

    const char* q = "SELECT [Cash] FROM [dbo].[tbl_UserStatus] WHERE [id] = ?";
    SQLLEN idLen = SQL_NTS;
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 16, 0,
                     const_cast<char*>(accountId.c_str()), 0, &idLen);

    bool ok = false;
    if (SQL_SUCCEEDED(SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(q)), SQL_NTS))) {
        if (SQL_SUCCEEDED(SQLFetch(stmt))) {
            int64_t val = 0;
            SQLLEN ind = 0;
            if (SQL_SUCCEEDED(SQLGetData(stmt, 1, SQL_C_SBIGINT, &val, sizeof(val), &ind)) &&
                ind != SQL_NULL_DATA && val >= 0) {
                outCash = static_cast<uint64_t>(val);
                ok = true;
            }
        }
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return ok;
}

// Atomic Cash debit: succeeds ONLY if Cash >= amount (SQLRowCount == 1)
bool BillingDebitCashAtomic(const PolicyConfig& cfg, const std::string& accountId, uint32_t amount) {
    if (amount == 0) return true;
    if (accountId.empty() || !g_BillingDbReady.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lk(g_BillingDbMutex);
    if (!EnsureBillingConnectedLocked(cfg)) return false;

    SQLHSTMT stmt = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_BillingDbc, &stmt))) return false;
    SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(2), 0);

    const char* q = "UPDATE [dbo].[tbl_UserStatus] SET [Cash] = [Cash] - ? WHERE [id] = ? AND [Cash] >= ?";
    int64_t amt = static_cast<int64_t>(amount);
    SQLLEN amtInd = sizeof(amt);
    SQLLEN idInd = SQL_NTS;
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &amt, 0, &amtInd);
    SQLBindParameter(stmt, 2, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 16, 0,
                     const_cast<char*>(accountId.c_str()), 0, &idInd);
    SQLBindParameter(stmt, 3, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &amt, 0, &amtInd);

    bool ok = false;
    if (SQL_SUCCEEDED(SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(q)), SQL_NTS))) {
        SQLLEN rows = 0;
        if (SQL_SUCCEEDED(SQLRowCount(stmt, &rows)) && rows == 1) {
            ok = true;
        }
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return ok;
}

bool BillingCreditCashInternal(const PolicyConfig& cfg, const std::string& accountId, uint64_t amount) {
    if (amount == 0) return true;
    if (accountId.empty() || !g_BillingDbReady.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lk(g_BillingDbMutex);
    if (!EnsureBillingConnectedLocked(cfg)) return false;

    SQLHSTMT stmt = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_BillingDbc, &stmt))) return false;
    SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(3), 0);

    const char* q = "UPDATE [dbo].[tbl_UserStatus] SET [Cash] = [Cash] + ? WHERE [id] = ?";
    int64_t amt = static_cast<int64_t>(amount);
    SQLLEN amtInd = sizeof(amt);
    SQLLEN idInd = SQL_NTS;
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &amt, 0, &amtInd);
    SQLBindParameter(stmt, 2, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 16, 0,
                     const_cast<char*>(accountId.c_str()), 0, &idInd);

    bool ok = false;
    if (SQL_SUCCEEDED(SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(q)), SQL_NTS))) {
        SQLLEN rows = 0;
        if (SQL_SUCCEEDED(SQLRowCount(stmt, &rows)) && rows == 1) {
            ok = true;
        }
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return ok;
}

// ============================================================================
// PACKET SENDERS (authenticated game socket, CMainThread only — ZERO ODBC)
// ============================================================================
ConfigPayload BuildConfigStruct(const PolicyConfig& cfg) {
    ConfigPayload p{};
    p.enabled        = cfg.enabled ? 1 : 0;
    p.crossRace      = cfg.crossRace ? 1 : 0;
    p.currencyMode   = static_cast<uint8_t>(cfg.currencyMode);
    p.zeroTax        = cfg.zeroTax ? 1 : 0;
    p.allowPortable  = cfg.allowPortable ? 1 : 0;
    p.taxRatePercent = cfg.zeroTax ? 0 : cfg.taxRatePercent;
    p.npcButtonId    = cfg.npcButtonId;
    p.maxPrice       = cfg.maxPrice;
    const char* lbl  = cfg.currencyLabel.empty()
        ? Logic::DefaultCurrencyLabel(cfg.currencyMode)
        : cfg.currencyLabel.c_str();
    Logic::CopySafeLabel(p.currencyLabel, lbl);
    return p;
}

void SendConfigAndBalanceToClient(uint16_t clientIdx, uint32_t charSerial) {
    const PolicyConfig cfg = SnapshotPolicy();
    S2CConfigAndBalancePacket pkt{};
    pkt.subOp       = static_cast<uint8_t>(SubOp::S2C_ConfigAndBalance);
    pkt.config      = BuildConfigStruct(cfg);
    pkt.cashBalance = 0;

    if (cfg.enabled && cfg.currencyMode == CurrencyMode::Cash) {
        const std::string acct = LookupCachedAccountId(charSerial);
        pkt.cashBalance = LookupCachedCashBalance(acct);
    }

    SynaptixNetwork::InjectPacket(
        static_cast<DWORD>(clientIdx),
        PacketWireType,
        reinterpret_cast<const char*>(&pkt),
        static_cast<WORD>(sizeof(pkt)));
}

void SendErrorNoticeToClient(uint16_t clientIdx, ErrorCode code, uint32_t param = 0) {
    S2CErrorNoticePacket pkt{};
    pkt.subOp     = static_cast<uint8_t>(SubOp::S2C_ErrorNotice);
    pkt.errorCode = static_cast<uint8_t>(code);
    pkt.param     = param;
    SynaptixNetwork::InjectPacket(
        static_cast<DWORD>(clientIdx),
        PacketWireType,
        reinterpret_cast<const char*>(&pkt),
        static_cast<WORD>(sizeof(pkt)));
}

void SendPendingPayClaimedToClient(uint16_t clientIdx, CurrencyMode mode, uint32_t count, uint64_t totalAmount) {
    S2CPendingPayClaimedPacket pkt{};
    pkt.subOp        = static_cast<uint8_t>(SubOp::S2C_PendingPayClaimed);
    pkt.currencyMode = static_cast<uint8_t>(mode);
    pkt.payoutCount  = count;
    pkt.totalAmount  = totalAmount;
    SynaptixNetwork::InjectPacket(
        static_cast<DWORD>(clientIdx),
        PacketWireType,
        reinterpret_cast<const char*>(&pkt),
        static_cast<WORD>(sizeof(pkt)));
}

void SendRegistErrorToClient(uint16_t clientIdx, uint8_t byRet, uint16_t wItemSerial) {
    NativeRegistErrorResult res{};
    res.byRet       = byRet;
    res.wItemSerial = wItemSerial;
    res.dwRetParam1 = 0;
    SynaptixNetwork::InjectPacket(
        static_cast<DWORD>(clientIdx),
        MakeMsgType(30, 29),
        reinterpret_cast<const char*>(&res),
        static_cast<WORD>(sizeof(res)));
}

void SendBuyBusyErrorToClient(uint16_t clientIdx) {
    uint8_t byRetCode = 95; // Native busy / limiter code (1-byte error response)
    SynaptixNetwork::InjectPacket(
        static_cast<DWORD>(clientIdx),
        MakeMsgType(30, 31),
        reinterpret_cast<const char*>(&byRetCode),
        1);
}

// ============================================================================
// ASYNC WORLD & BILLING DB HELPERS (via SynaptixCore::SubmitAsyncDbTask)
// ============================================================================
void InsertPendingPayOnWorker(SQLHDBC hdbc, uint32_t sellerSerial, const std::string& sellerAccount,
                              uint32_t registSerial, uint32_t buyerSerial,
                              uint64_t amount, uint64_t tax, CurrencyMode currency) {
    if (hdbc == SQL_NULL_HDBC || sellerSerial == 0 || amount == 0) {
        LogMsg("[AuctionHouse] ERROR: AsyncDB unavailable; failed to record PendingPay for seller=%u reg=%u amt=%llu",
               sellerSerial, registSerial, static_cast<unsigned long long>(amount));
        return;
    }
    SQLHSTMT stmt = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) return;
    SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(5), 0);

    const char* sql = "{ CALL dbo.sp_Synaptix_DB_ModAuctionHouse_InsertPendingPay(?, ?, ?, ?, ?, ?, ?) }";
    int32_t pSeller = static_cast<int32_t>(sellerSerial);
    int32_t pReg    = static_cast<int32_t>(registSerial);
    int32_t pBuyer  = static_cast<int32_t>(buyerSerial);
    int64_t pAmt    = static_cast<int64_t>(amount);
    int64_t pTax    = static_cast<int64_t>(tax);
    uint8_t pCur    = static_cast<uint8_t>(currency);
    SQLLEN indInt   = sizeof(int32_t);
    SQLLEN indBig   = sizeof(int64_t);
    SQLLEN indTiny  = sizeof(uint8_t);
    SQLLEN indAcct  = SQL_NTS;

    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &pSeller, 0, &indInt);
    SQLBindParameter(stmt, 2, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 32, 0,
                     const_cast<char*>(sellerAccount.c_str()), 0, &indAcct);
    SQLBindParameter(stmt, 3, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &pReg, 0, &indInt);
    SQLBindParameter(stmt, 4, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &pBuyer, 0, &indInt);
    SQLBindParameter(stmt, 5, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &pAmt, 0, &indBig);
    SQLBindParameter(stmt, 6, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &pTax, 0, &indBig);
    SQLBindParameter(stmt, 7, SQL_PARAM_INPUT, SQL_C_UTINYINT, SQL_TINYINT, 0, 0, &pCur, 0, &indTiny);

    SQLRETURN r = SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(sql)), SQL_NTS);
    if (!SQL_SUCCEEDED(r) && r != SQL_NO_DATA) {
        LogMsg("[AuctionHouse] ERROR: InsertPendingPay failed for seller=%u reg=%u", sellerSerial, registSerial);
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
}

void QueueInsertPendingPay(uint32_t sellerSerial, const std::string& sellerAccount,
                           uint32_t registSerial, uint32_t buyerSerial,
                           uint64_t amount, uint64_t tax, CurrencyMode currency) {
    if (sellerSerial == 0 || amount == 0) return;
    SynaptixCore::SubmitAsyncDbTask(
        [sellerSerial, sellerAccount, registSerial, buyerSerial, amount, tax, currency](void* rawDbc) {
            InsertPendingPayOnWorker(static_cast<SQLHDBC>(rawDbc),
                                     sellerSerial, sellerAccount, registSerial, buyerSerial,
                                     amount, tax, currency);
        });
}

void QueueRollbackPendingPay(int64_t rowId, uint8_t newStatus) {
    if (rowId <= 0) return;
    SynaptixCore::SubmitAsyncDbTask([rowId, newStatus](void* rawDbc) {
        SQLHDBC hdbc = static_cast<SQLHDBC>(rawDbc);
        if (hdbc == SQL_NULL_HDBC) return;
        SQLHSTMT stmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) return;
        SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(5), 0);

        const char* sql = "{ CALL dbo.sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay(?, ?) }";
        int64_t pId = rowId;
        uint8_t pSt = newStatus;
        SQLLEN indBig = sizeof(pId);
        SQLLEN indTiny = sizeof(pSt);
        SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &pId, 0, &indBig);
        SQLBindParameter(stmt, 2, SQL_PARAM_INPUT, SQL_C_UTINYINT, SQL_TINYINT, 0, 0, &pSt, 0, &indTiny);
        SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(sql)), SQL_NTS);
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    });
}

// Asynchronous Cash credit (or refund) with automatic PendingPay fallback on error.
void QueueAsyncBillingCredit(uint32_t targetCharSerial, const std::string& accountId,
                             uint32_t registSerial, uint32_t buyerSerial,
                             uint64_t amount, uint64_t tax, int64_t pendingRowIdToRequeue = 0) {
    if (amount == 0) return;
    const PolicyConfig cfg = SnapshotPolicy();
    SynaptixCore::SubmitAsyncDbTask(
        [cfg, targetCharSerial, accountId, registSerial, buyerSerial, amount, tax, pendingRowIdToRequeue](void* rawDbc) {
            bool ok = !accountId.empty() && BillingCreditCashInternal(cfg, accountId, amount);
            if (ok) {
                uint64_t bal = 0;
                if (BillingQueryCashInternal(cfg, accountId, bal)) {
                    g_CashSyncResults.TryPush(CashBalanceSyncResult{ targetCharSerial, accountId, bal });
                }
                return;
            }
            if (pendingRowIdToRequeue > 0) {
                // Re-queue existing PendingPay row back to Status=0
                SQLHDBC hdbc = static_cast<SQLHDBC>(rawDbc);
                if (hdbc != SQL_NULL_HDBC) {
                    SQLHSTMT stmt = SQL_NULL_HSTMT;
                    if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
                        const char* sql = "{ CALL dbo.sp_Synaptix_DB_ModAuctionHouse_RollbackPendingPay(?, 0) }";
                        int64_t pId = pendingRowIdToRequeue;
                        SQLLEN ind = sizeof(pId);
                        SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SBIGINT, SQL_BIGINT, 0, 0, &pId, 0, &ind);
                        SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(sql)), SQL_NTS);
                        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
                    }
                }
            } else {
                InsertPendingPayOnWorker(static_cast<SQLHDBC>(rawDbc),
                                         targetCharSerial, accountId, registSerial, buyerSerial,
                                         amount, tax, CurrencyMode::Cash);
            }
            LogMsg("[AuctionHouse] Deferred Cash credit to PendingPay for char=%u reg=%u amt=%llu",
                   targetCharSerial, registSerial, static_cast<unsigned long long>(amount));
        });
}

void QueueAsyncBillingBalanceRefresh(uint32_t charSerial) {
    if (charSerial == 0 || charSerial == 0xFFFFFFFFu) return;
    const PolicyConfig cfg = SnapshotPolicy();
    if (!cfg.enabled || cfg.currencyMode != CurrencyMode::Cash || !g_BillingDbReady.load(std::memory_order_acquire)) {
        return;
    }
    const std::string acct = LookupCachedAccountId(charSerial);
    if (acct.empty()) return;

    SynaptixCore::SubmitAsyncDbTask([cfg, charSerial, acct](void* /*rawDbc*/) {
        uint64_t bal = 0;
        if (BillingQueryCashInternal(cfg, acct, bal)) {
            g_CashSyncResults.TryPush(CashBalanceSyncResult{ charSerial, acct, bal });
        }
    });
}

void QueueEnterWorldLookupAndClaim(uint32_t charSerial) {
    if (charSerial == 0 || charSerial == 0xFFFFFFFFu) return;
    const PolicyConfig cfg = SnapshotPolicy();
    SynaptixCore::SubmitAsyncDbTask([cfg, charSerial](void* rawDbc) {
        SQLHDBC hdbc = static_cast<SQLHDBC>(rawDbc);
        if (hdbc == SQL_NULL_HDBC) return;

        PendingClaimBatch batch{};
        batch.charSerial = charSerial;

        // 1. Lookup Account ID from RF_WORLD.dbo.tbl_base
        {
            SQLHSTMT stmt = SQL_NULL_HSTMT;
            if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
                SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(5), 0);
                const char* q = "SELECT TOP 1 [Account] FROM [dbo].[tbl_base] WITH (NOLOCK) WHERE [Serial] = ? AND [DCK] = 0";
                int32_t pSer = static_cast<int32_t>(charSerial);
                SQLLEN ind = sizeof(pSer);
                SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &pSer, 0, &ind);
                if (SQL_SUCCEEDED(SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(q)), SQL_NTS)) &&
                    SQL_SUCCEEDED(SQLFetch(stmt))) {
                    char acctBuf[64]{};
                    SQLLEN outInd = 0;
                    if (SQL_SUCCEEDED(SQLGetData(stmt, 1, SQL_C_CHAR, acctBuf, sizeof(acctBuf), &outInd)) &&
                        outInd != SQL_NULL_DATA) {
                        size_t len = strlen(acctBuf);
                        while (len > 0 && (acctBuf[len - 1] == ' ' || acctBuf[len - 1] == '\t')) {
                            acctBuf[--len] = '\0';
                        }
                        batch.accountId = acctBuf;
                    }
                }
                SQLFreeHandle(SQL_HANDLE_STMT, stmt);
            }
        }

        // 2. If Cash mode is active & ready, fetch initial Cash balance off-thread
        if (cfg.enabled && cfg.currencyMode == CurrencyMode::Cash &&
            g_BillingDbReady.load(std::memory_order_acquire) && !batch.accountId.empty()) {
            uint64_t bal = 0;
            if (BillingQueryCashInternal(cfg, batch.accountId, bal)) {
                batch.hasCashBal  = true;
                batch.cashBalance = bal;
            }
        }

        // 3. Atomically claim any pending payouts for this character
        {
            SQLHSTMT stmt = SQL_NULL_HSTMT;
            if (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
                SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, reinterpret_cast<SQLPOINTER>(5), 0);
                const char* q = "{ CALL dbo.sp_Synaptix_DB_ModAuctionHouse_ClaimPendingPay(?, 255) }";
                int32_t pSer = static_cast<int32_t>(charSerial);
                SQLLEN ind = sizeof(pSer);
                SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &pSer, 0, &ind);
                if (SQL_SUCCEEDED(SQLExecDirectA(stmt, reinterpret_cast<SQLCHAR*>(const_cast<char*>(q)), SQL_NTS))) {
                    while (SQL_SUCCEEDED(SQLFetch(stmt))) {
                        ClaimedPayoutRow row{};
                        SQLLEN i1 = 0, i2 = 0, i3 = 0, i4 = 0, i5 = 0;
                        char acctBuf[40]{};
                        SQLGetData(stmt, 1, SQL_C_SBIGINT, &row.id, sizeof(row.id), &i1);
                        SQLGetData(stmt, 2, SQL_C_SLONG, &row.registSerial, sizeof(row.registSerial), &i2);
                        SQLGetData(stmt, 3, SQL_C_SBIGINT, &row.amount, sizeof(row.amount), &i3);
                        SQLGetData(stmt, 4, SQL_C_UTINYINT, &row.currency, sizeof(row.currency), &i4);
                        if (SQL_SUCCEEDED(SQLGetData(stmt, 5, SQL_C_CHAR, acctBuf, sizeof(acctBuf), &i5)) &&
                            i5 != SQL_NULL_DATA) {
                            row.sellerAccount = acctBuf;
                        }
                        if (row.id > 0 && row.amount > 0) {
                            batch.rows.push_back(std::move(row));
                        }
                    }
                }
                SQLFreeHandle(SQL_HANDLE_STMT, stmt);
            }
        }

        if (!batch.accountId.empty() || !batch.rows.empty()) {
            g_ClaimedBatches.TryPush(std::move(batch));
        }
    });
}

// ============================================================================
// NATIVE FUNCTION POINTERS & THREAD-LOCAL CURRENCY SCOPE
// ============================================================================
using tSelectSearchGroupTotalRowCount = uint8_t(__fastcall*)(void*, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint32_t*);
using tSelectSearchPageInfo           = uint8_t(__fastcall*)(void*, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint32_t, uint32_t, const char*, NativePageInfo*);
using tSelectSellInfo                 = uint8_t(__fastcall*)(void*, uint8_t, uint32_t, uint8_t, NativeSellerInfo*);
using tReConnectDataBase              = char(__fastcall*)(void*);

using tCheckRegist                    = uint8_t(__fastcall*)(void*, uint8_t, void*, void*, void*, void*, void*, void*, void*);
using tRegistItem                     = void(__fastcall*)(void*, uint8_t, void*, uint8_t, uint8_t, uint8_t, uint32_t, uint32_t, void*);
using tCheckModifyPrice               = uint8_t(__fastcall*)(void*, uint8_t, void*, uint32_t*, void*, uint32_t*);
using tModifyPrice                    = void(__fastcall*)(void*, uint8_t, void*, void*);
using tCheckBuy                       = uint8_t(__fastcall*)(void*, uint8_t, NativeBuyItemRequest*, void**);
using tReRegist                       = void(__fastcall*)(void*, uint8_t, void*, void*);
using tCheckBuyComplete               = uint8_t(__fastcall*)(void*, void*, uint32_t);
using tBuyComplete                    = uint8_t(__fastcall*)(void*, void*, uint32_t, char*, char*, uint32_t, uint32_t, uint64_t, uint32_t, uint32_t, uint64_t, void*, uint16_t*);
using tCheckSellComplete              = char(__fastcall*)(void*, void*, void*, uint32_t, uint32_t, void*);
using tSellComplete                   = char(__fastcall*)(void*, void*, void*, uint32_t, uint32_t, uint32_t, uint32_t, int64_t);
using tProcSellWaitItem               = void(__fastcall*)(void*, void*, uint8_t, void*);
using tSellWaitItem                   = uint8_t(__fastcall*)(void*, uint16_t, void*, int64_t, uint8_t*);
using tCompleteBuy                    = void(__fastcall*)(void*, uint8_t, const NativeBuyWaitBatchHeader*, void*);
using tSubCompleteBuyProcBuy          = char(__fastcall*)(void*, void*, void*, int64_t, const NativeBuyWaitEntry*, void*, void*, uint32_t*, void*);
using tUpdateBuyRollBack              = uint8_t(__fastcall*)(void*, const NativeBuyRollbackBatch*);

using tCalcTaxRate                    = uint32_t(__fastcall*)(void*, uint32_t);
using tSetPatriarchTaxMoney           = void(__fastcall*)(void*, int32_t);
using tSendTaxRateMsg                 = void(__fastcall*)(void*, uint32_t, uint8_t);

using tGetMoney                       = uint32_t(__fastcall*)(void*);
using tAddMoney                       = void(__fastcall*)(void*, int32_t, bool);
using tSubMoney                       = void(__fastcall*)(void*, uint32_t);
using tCanAddMoney                    = bool(__fastcall*)(uint64_t, uint64_t);
using tSendMsgAlterMoneyInform        = void(__fastcall*)(void*, uint8_t);

tSelectSearchGroupTotalRowCount Orig_SelectSearchGroupTotalRowCount = nullptr;
tSelectSearchPageInfo           Orig_SelectSearchPageInfo           = nullptr;
tSelectSellInfo                 Orig_SelectSellInfo                 = nullptr;

tCheckRegist                    Orig_CheckRegist                    = nullptr;
tRegistItem                     Orig_RegistItem                     = nullptr;
tCheckModifyPrice               Orig_CheckModifyPrice               = nullptr;
tModifyPrice                    Orig_ModifyPrice                    = nullptr;
tCheckBuy                       Orig_CheckBuy                       = nullptr;
tReRegist                       Orig_ReRegist                       = nullptr;
tCheckBuyComplete               Orig_CheckBuyComplete               = nullptr;
tBuyComplete                    Orig_BuyComplete                    = nullptr;
tCheckSellComplete              Orig_CheckSellComplete              = nullptr;
tSellComplete                   Orig_SellComplete                   = nullptr;
tProcSellWaitItem               Orig_ProcSellWaitItem               = nullptr;
tSellWaitItem                   Orig_SellWaitItem                   = nullptr;
tCompleteBuy                    Orig_CompleteBuy                    = nullptr;
tSubCompleteBuyProcBuy          Orig_SubCompleteBuyProcBuy          = nullptr;
tUpdateBuyRollBack              Orig_UpdateBuyRollBack              = nullptr;

tCalcTaxRate                    Orig_CalcTaxRate                    = nullptr;
tSetPatriarchTaxMoney           Orig_SetPatriarchTaxMoney           = nullptr;
tSendTaxRateMsg                 Orig_SendTaxRateMsg                 = nullptr;

tGetMoney                       Orig_GetDalant                      = nullptr;
tAddMoney                       Orig_AddDalant                      = nullptr;
tSubMoney                       Orig_SubDalant                      = nullptr;

// Thread-local scope context so GetDalant/AddDalant/SubDalant redirect ONLY
// while executing inside an Unmanned Trader transaction, and track Cash pre-debit
// so a failed Cash debit can NEVER deliver an item and a failed delivery ALWAYS refunds.
struct AuctionScopeContext {
    int         depth               = 0;
    uint32_t    registSerial        = 0;
    uint32_t    buyerSerial         = 0;
    uint32_t    taxAmount           = 0;
    bool        cashPreDebited      = false;
    uint32_t    cashPreDebitAmt     = 0;
    uint32_t    cashPreDebitCharSer = 0;
    std::string cashPreDebitAcct;
};
thread_local AuctionScopeContext tl_AuctionScope;
thread_local uint32_t            tl_LastBuyReqBuyerSerial = 0;

struct ScopedAuctionGuard {
    uint32_t prevReg;
    uint32_t prevBuyer;
    uint32_t prevTax;

    explicit ScopedAuctionGuard(uint32_t regSerial = 0, uint32_t buyerSerial = 0, uint32_t taxAmt = 0)
        : prevReg(tl_AuctionScope.registSerial),
          prevBuyer(tl_AuctionScope.buyerSerial),
          prevTax(tl_AuctionScope.taxAmount) {
        ++tl_AuctionScope.depth;
        if (regSerial != 0) tl_AuctionScope.registSerial = regSerial;
        if (buyerSerial != 0) tl_AuctionScope.buyerSerial = buyerSerial;
        if (taxAmt != 0) tl_AuctionScope.taxAmount = taxAmt;
    }

    ~ScopedAuctionGuard() {
        --tl_AuctionScope.depth;
        tl_AuctionScope.registSerial = prevReg;
        tl_AuctionScope.buyerSerial  = prevBuyer;
        tl_AuctionScope.taxAmount    = prevTax;
    }
};

uint32_t NativeGetGold(void* pParam) {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base || !pParam) return 0;
    return reinterpret_cast<tGetMoney>(base + kRvaGetGold)(pParam);
}

void NativeAddGold(void* pPlayer, int32_t amt, bool bApply) {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base || !pPlayer || amt <= 0) return;
    reinterpret_cast<tAddMoney>(base + kRvaAddGold)(pPlayer, amt, bApply);
}

void NativeSubGold(void* pPlayer, uint32_t amt) {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base || !pPlayer || amt == 0) return;
    reinterpret_cast<tSubMoney>(base + kRvaSubGold)(pPlayer, amt);
}

bool NativeCanAddMoney(uint64_t add, uint64_t has) {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return false;
    return reinterpret_cast<tCanAddMoney>(base + kRvaCanAddMoneyForMaxLimMoney)(add, has);
}

bool NativeCanAddGold(uint64_t add, uint64_t has) {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return false;
    return reinterpret_cast<tCanAddMoney>(base + kRvaCanAddMoneyForMaxLimGold)(add, has);
}

void NativeSendAlterMoneyInform(void* pPlayer, uint8_t reason = 0) {
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base || !pPlayer) return;
    reinterpret_cast<tSendMsgAlterMoneyInform>(base + kRvaSendMsgAlterMoneyInform)(pPlayer, reason);
}

// ============================================================================
// SAFE SORT CLAUSE VALIDATOR (prevents any SQL injection in SearchPageInfo)
// ============================================================================
bool IsAllowedSortClause(const char* szSort) {
    if (!szSort || szSort[0] == '\0') return true;
    for (const char* p = szSort; *p != '\0'; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        const bool ok = (std::isalnum(c) != 0) || c == ' ' || c == '.' || c == ',' || c == '_' || c == '[' || c == ']';
        if (!ok) return false;
    }
    return strlen(szSort) < 110;
}

SQLHSTMT GetDbStmtSelect(void* pWorldDb) {
    if (!pWorldDb) return SQL_NULL_HSTMT;
    auto* stmtPtr = reinterpret_cast<SQLHSTMT*>(reinterpret_cast<uint8_t*>(pWorldDb) + kOffDbStmtSelect);
    if (*stmtPtr == SQL_NULL_HSTMT) {
        uintptr_t base = SynaptixCore::GetExeBase();
        if (base) {
            reinterpret_cast<tReConnectDataBase>(base + kRvaReConnectDataBase)(pWorldDb);
        }
    }
    return *stmtPtr;
}

// ============================================================================
// CROSS-RACE SQL DETOURS (3 verified CRFWorldDatabase methods)
// ============================================================================
uint8_t __fastcall Detour_SelectSearchGroupTotalRowCount(
    void* pThis, uint8_t byType, uint8_t byRace,
    uint8_t byClass1, uint8_t byClass2, uint8_t byClass3, uint32_t* dwCount) {

    const PolicyConfig cfg = SnapshotPolicy();
    if (!cfg.enabled || !cfg.crossRace || !dwCount) {
        return Orig_SelectSearchGroupTotalRowCount(pThis, byType, byRace, byClass1, byClass2, byClass3, dwCount);
    }

    SQLHSTMT hStmt = GetDbStmtSelect(pThis);
    if (hStmt == SQL_NULL_HSTMT) return 1;

    char query[1024]{};
    snprintf(query, sizeof(query),
        "select count(si.serial) from [dbo].[tbl_utsingleiteminfo] as si "
        "join [dbo].[tbl_utsellinfo] as s on s.type = %u and s.serial = si.serial "
        "join [dbo].[tbl_utresultinfo] as r on r.type = %u and s.serial = r.serial "
        "where r.state in (1, 2) and si.class1=%u and si.class2=%u and si.class3=%u",
        static_cast<unsigned>(byType),
        static_cast<unsigned>(byType),
        static_cast<unsigned>(byClass1),
        static_cast<unsigned>(byClass2),
        static_cast<unsigned>(byClass3));

    SQLRETURN ret = SQLExecDirectA(hStmt, reinterpret_cast<SQLCHAR*>(query), SQL_NTS);
    if (ret == SQL_NO_DATA) {
        *dwCount = 0;
        return 2;
    }
    if (!SQL_SUCCEEDED(ret)) {
        return 1;
    }

    ret = SQLFetch(hStmt);
    uint8_t outRet = 0;
    if (SQL_SUCCEEDED(ret)) {
        SQLLEN ind = 0;
        uint32_t cnt = 0;
        ret = SQLGetData(hStmt, 1, SQL_C_ULONG, &cnt, sizeof(cnt), &ind);
        if (SQL_SUCCEEDED(ret)) {
            *dwCount = (ind == SQL_NULL_DATA) ? 0u : cnt;
            outRet = 0;
        } else {
            outRet = 1;
        }
    } else if (ret == SQL_NO_DATA) {
        outRet = 2;
    } else {
        outRet = 1;
    }

    SQLCloseCursor(hStmt);
    return outRet;
}

uint8_t __fastcall Detour_SelectSearchPageInfo(
    void* pThis, uint8_t byType, uint8_t byRace,
    uint8_t byClass1, uint8_t byClass2, uint8_t byClass3,
    uint32_t dwMaxRowCount, uint32_t dwExcludeRowCount,
    const char* szSortQuery, NativePageInfo* pkInfo) {

    const PolicyConfig cfg = SnapshotPolicy();
    if (!cfg.enabled || !cfg.crossRace || !pkInfo) {
        return Orig_SelectSearchPageInfo(
            pThis, byType, byRace, byClass1, byClass2, byClass3,
            dwMaxRowCount, dwExcludeRowCount, szSortQuery, pkInfo);
    }

    SQLHSTMT hStmt = GetDbStmtSelect(pThis);
    if (hStmt == SQL_NULL_HSTMT) return 1;

    char orderStr[144]{};
    if (szSortQuery && szSortQuery[0] != '\0' && IsAllowedSortClause(szSortQuery)) {
        snprintf(orderStr, sizeof(orderStr), "order by %s", szSortQuery);
    }

    const uint32_t cappedMax = (dwMaxRowCount > 10u) ? 10u : dwMaxRowCount;
    char query[2048]{};
    snprintf(query, sizeof(query),
        "select top %u si.[serial], si.[k], si.[d], si.[u], s.[price], s.[owner], b.[Name], "
        "s.[regdate], s.[sellturm], si.[s], si.[t] "
        "from [dbo].[tbl_utsingleiteminfo] as si "
        "join [dbo].[tbl_utsellinfo] as s on s.type=%u and s.serial=si.serial "
        "join [dbo].[tbl_utresultinfo] as r on r.type=%u and s.serial=r.serial "
        "left join [dbo].[tbl_base] as b on s.owner = b.serial "
        "where r.state in (1, 2) and si.class1=%u and si.class2=%u and si.class3=%u "
        "and si.serial not in ( "
            "select top %u si.serial from [dbo].[tbl_utsingleiteminfo] as si "
            "join [dbo].[tbl_utsellinfo] as s on s.type=%u and s.serial = si.serial "
            "join [dbo].[tbl_utresultinfo] as r on r.type=%u and s.serial=r.serial "
            "where r.state in (1, 2) and si.class1=%u and si.class2=%u and si.class3=%u %s "
        ") %s",
        cappedMax,
        static_cast<unsigned>(byType), static_cast<unsigned>(byType),
        static_cast<unsigned>(byClass1), static_cast<unsigned>(byClass2), static_cast<unsigned>(byClass3),
        dwExcludeRowCount,
        static_cast<unsigned>(byType), static_cast<unsigned>(byType),
        static_cast<unsigned>(byClass1), static_cast<unsigned>(byClass2), static_cast<unsigned>(byClass3),
        orderStr, orderStr);

    SQLRETURN ret = SQLExecDirectA(hStmt, reinterpret_cast<SQLCHAR*>(query), SQL_NTS);
    if (ret == SQL_NO_DATA) {
        pkInfo->dwCnt = 0;
        return 2;
    }
    if (!SQL_SUCCEEDED(ret)) {
        return 1;
    }

    pkInfo->dwCnt = 0;
    while (pkInfo->dwCnt < cappedMax) {
        ret = SQLFetch(hStmt);
        if (!SQL_SUCCEEDED(ret)) break;

        NativePageInfoEntry& e = pkInfo->list[pkInfo->dwCnt];
        std::memset(&e, 0, sizeof(e));
        SQLLEN ind = 0;
        SQL_TIMESTAMP_STRUCT kTime{};

        SQLGetData(hStmt, 1,  SQL_C_SLONG,          &e.dwSerial,    0,  &ind);
        SQLGetData(hStmt, 2,  SQL_C_SLONG,          &e.dwK,         0,  &ind);
        SQLGetData(hStmt, 3,  SQL_C_UBIGINT,        &e.dwD,         0,  &ind);
        SQLGetData(hStmt, 4,  SQL_C_SLONG,          &e.dwU,         0,  &ind);
        SQLGetData(hStmt, 5,  SQL_C_ULONG,          &e.dwPrice,     0,  &ind);
        SQLGetData(hStmt, 6,  SQL_C_SLONG,          &e.dwOwner,     0,  &ind);
        SQLGetData(hStmt, 7,  SQL_C_CHAR,           e.wszOwnerName, 17, &ind);
        SQLGetData(hStmt, 8,  SQL_C_TYPE_TIMESTAMP, &kTime,         0,  &ind);
        SQLGetData(hStmt, 9,  SQL_C_UTINYINT,       &e.bySellturm,  0,  &ind);
        SQLGetData(hStmt, 10, SQL_C_UBIGINT,        &e.lnUID,       0,  &ind);
        SQLGetData(hStmt, 11, SQL_C_SLONG,          &e.dwT,         0,  &ind);

        struct tm conv{};
        conv.tm_year  = kTime.year - 1900;
        conv.tm_mon   = kTime.month - 1;
        conv.tm_mday  = kTime.day;
        conv.tm_hour  = kTime.hour;
        conv.tm_min   = kTime.minute;
        conv.tm_sec   = kTime.second;
        conv.tm_isdst = -1;
        time_t t = mktime(&conv);
        e.tRegdate = (t == static_cast<time_t>(-1)) ? 0 : static_cast<int64_t>(t);
        ++pkInfo->dwCnt;
    }

    SQLCloseCursor(hStmt);
    return 0;
}

uint8_t __fastcall Detour_SelectSellInfo(
    void* pThis, uint8_t byType, uint32_t dwRegistSerial, uint8_t byRace, NativeSellerInfo* kData) {

    const PolicyConfig cfg = SnapshotPolicy();
    if (!cfg.enabled || !cfg.crossRace || !kData) {
        return Orig_SelectSellInfo(pThis, byType, dwRegistSerial, byRace, kData);
    }

    SQLHSTMT hStmt = GetDbStmtSelect(pThis);
    if (hStmt == SQL_NULL_HSTMT) return 1;

    char query[512]{};
    snprintf(query, sizeof(query),
        "select s.[price], s.[owner], b.[Race], b.[Dalant], g.[GuildSerial], "
        "b.[AccountSerial], b.[Account], b.[Name] "
        "from [dbo].[tbl_utsellinfo] as s "
        "join [dbo].[tbl_base] as b on s.[type]=%u and s.[serial]=%u and b.[Serial]=s.[owner] and b.[dck]=0 "
        "join [dbo].[tbl_general] as g on g.[Serial]=s.[owner]",
        static_cast<unsigned>(byType),
        static_cast<unsigned>(dwRegistSerial));

    SQLRETURN ret = SQLExecDirectA(hStmt, reinterpret_cast<SQLCHAR*>(query), SQL_NTS);
    if (ret == SQL_NO_DATA) return 2;
    if (!SQL_SUCCEEDED(ret)) return 1;

    uint8_t outRet = 1;
    ret = SQLFetch(hStmt);
    if (SQL_SUCCEEDED(ret)) {
        std::memset(kData, 0, sizeof(*kData));
        SQLLEN ind = 0;
        bool ok = true;
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 1, SQL_C_ULONG,    &kData->dwPrice,         0,  &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 2, SQL_C_ULONG,    &kData->dwSeller,        0,  &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 3, SQL_C_UTINYINT, &kData->byRaceSexCode,   0,  &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 4, SQL_C_SLONG,    &kData->dwDalant,        0,  &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 5, SQL_C_SLONG,    &kData->dwGuildSerial,   0,  &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 6, SQL_C_SLONG,    &kData->dwAccountSerial, 0,  &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 7, SQL_C_CHAR,     kData->szAccountID,      21, &ind));
        ok = ok && SQL_SUCCEEDED(SQLGetData(hStmt, 8, SQL_C_CHAR,     kData->wszName,          17, &ind));
        outRet = ok ? 0 : 1;
    } else if (ret == SQL_NO_DATA) {
        outRet = 2;
    }

    SQLCloseCursor(hStmt);
    return outRet;
}

// ============================================================================
// SCOPED CURRENCY REDIRECTION DETOURS (GetDalant / AddDalant / SubDalant)
// ============================================================================
uint32_t __fastcall Detour_GetDalant(void* pParam) {
    if (tl_AuctionScope.depth > 0) {
        const PolicyConfig cfg = SnapshotPolicy();
        if (cfg.enabled) {
            if (cfg.currencyMode == CurrencyMode::Gold) {
                return NativeGetGold(pParam);
            }
            if (cfg.currencyMode == CurrencyMode::Cash) {
                if (!g_BillingDbReady.load(std::memory_order_acquire)) return 0;
                void* pPlayer = ParamPtrToPlayer(pParam);
                uint16_t idx = 0;
                uint32_t ser = 0;
                if (ValidatePlayerPtr(pPlayer, idx, ser)) {
                    // O(1) in-memory cache read — ZERO blocking ODBC on CMainThread
                    const uint64_t bal = LookupCachedCashBalance(LookupCachedAccountId(ser));
                    return (bal > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(bal);
                }
                return 0;
            }
        }
    }
    return Orig_GetDalant(pParam);
}

void __fastcall Detour_SubDalant(void* pPlayer, uint32_t dwSub) {
    if (tl_AuctionScope.depth > 0 && dwSub > 0) {
        const PolicyConfig cfg = SnapshotPolicy();
        if (cfg.enabled) {
            uint16_t idx = 0;
            uint32_t ser = 0;
            if (cfg.currencyMode == CurrencyMode::Gold) {
                NativeSubGold(pPlayer, dwSub);
                NativeSendAlterMoneyInform(pPlayer, 0);
                return;
            }
            if (cfg.currencyMode == CurrencyMode::Cash) {
                if (tl_AuctionScope.cashPreDebited && tl_AuctionScope.cashPreDebitAmt == dwSub) {
                    // Pre-debit already committed atomically in Detour_CheckBuyComplete; consume marker.
                    tl_AuctionScope.cashPreDebited      = false;
                    tl_AuctionScope.cashPreDebitAmt     = 0;
                    tl_AuctionScope.cashPreDebitCharSer = 0;
                    tl_AuctionScope.cashPreDebitAcct.clear();
                    if (ValidatePlayerPtr(pPlayer, idx, ser)) {
                        SendConfigAndBalanceToClient(idx, ser);
                        QueueAsyncBillingBalanceRefresh(ser);
                    }
                    return;
                }
                // Secondary path (e.g. non-zero registration/reprice fee in Cash mode)
                if (ValidatePlayerPtr(pPlayer, idx, ser) && g_BillingDbReady.load(std::memory_order_acquire)) {
                    const std::string acct = LookupCachedAccountId(ser);
                    if (!acct.empty() && BillingDebitCashAtomic(cfg, acct, dwSub)) {
                        AdjustCachedCashBalanceDelta(acct, -static_cast<int64_t>(dwSub));
                        SendConfigAndBalanceToClient(idx, ser);
                        QueueAsyncBillingBalanceRefresh(ser);
                    } else {
                        SendErrorNoticeToClient(idx, ErrorCode::InsufficientFunds, dwSub);
                        LogMsg("[AuctionHouse] WARNING: Cash fee debit failed for char=%u amt=%u", ser, dwSub);
                    }
                }
                return;
            }
        }
    }
    Orig_SubDalant(pPlayer, dwSub);
}

void __fastcall Detour_AddDalant(void* pPlayer, int32_t dwPush, bool bApply) {
    if (tl_AuctionScope.depth > 0 && dwPush > 0) {
        const PolicyConfig cfg = SnapshotPolicy();
        if (cfg.enabled) {
            uint16_t idx = 0;
            uint32_t ser = 0;
            const bool validPlayer = ValidatePlayerPtr(pPlayer, idx, ser);
            const uint32_t uPush = static_cast<uint32_t>(dwPush);

            if (cfg.currencyMode == CurrencyMode::Gold) {
                if (validPlayer) {
                    void* pParam = reinterpret_cast<uint8_t*>(pPlayer) + kOffParam;
                    const uint32_t curGold = NativeGetGold(pParam);
                    if (NativeCanAddGold(uPush, curGold)) {
                        NativeAddGold(pPlayer, dwPush, false);
                        NativeSendAlterMoneyInform(pPlayer, 0);
                    } else {
                        // Overflow-safe fallback: escrow into PendingPay so ZERO Gold is lost
                        QueueInsertPendingPay(
                            ser, LookupCachedAccountId(ser),
                            tl_AuctionScope.registSerial, tl_AuctionScope.buyerSerial,
                            uPush, tl_AuctionScope.taxAmount, CurrencyMode::Gold);
                        SendErrorNoticeToClient(idx, ErrorCode::PendingPayOverflow, uPush);
                        LogMsg("[AuctionHouse] Gold cap reached for seller=%u reg=%u; escrowed %u Gold to PendingPay.",
                               ser, tl_AuctionScope.registSerial, uPush);
                    }
                }
                return;
            }

            if (cfg.currencyMode == CurrencyMode::Cash) {
                if (validPlayer) {
                    const std::string acct = LookupCachedAccountId(ser);
                    // Non-blocking async credit on AsyncDbWorker (auto-falls back to PendingPay on failure)
                    AdjustCachedCashBalanceDelta(acct, static_cast<int64_t>(uPush));
                    QueueAsyncBillingCredit(
                        ser, acct,
                        tl_AuctionScope.registSerial, tl_AuctionScope.buyerSerial,
                        uPush, tl_AuctionScope.taxAmount, 0);
                    SendConfigAndBalanceToClient(idx, ser);
                }
                return;
            }
        }
    }
    Orig_AddDalant(pPlayer, dwPush, bApply);
}

// ============================================================================
// AUCTION LIFECYCLE WRAPPER DETOURS
// ============================================================================
uint8_t __fastcall Detour_CheckRegist(
    void* pThis, uint8_t byType, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8, void* a9) {
    ScopedAuctionGuard guard;
    return Orig_CheckRegist(pThis, byType, a3, a4, a5, a6, a7, a8, a9);
}

void __fastcall Detour_RegistItem(
    void* pThis, uint8_t byType, void* pReq, uint8_t byDiv, uint8_t byCls, uint8_t bySub,
    uint32_t dwListIdx, uint32_t dwTax, void* pkLogger) {
    const PolicyConfig cfg = SnapshotPolicy();
    uint32_t effectiveFee = dwTax;
    if (cfg.enabled && pReq) {
        const auto* req = reinterpret_cast<const NativeRegItemRequest*>(pReq);
        effectiveFee = Logic::ComputeRegFee(req->dwPrice, cfg.zeroTax, cfg.flatRegFee);
    }
    ScopedAuctionGuard guard;
    Orig_RegistItem(pThis, byType, pReq, byDiv, byCls, bySub, dwListIdx, effectiveFee, pkLogger);
}

uint8_t __fastcall Detour_CheckModifyPrice(
    void* pThis, uint8_t byType, void* pReq, uint32_t* pdwOldPrice, void* pkLogger, uint32_t* pdwTax) {
    ScopedAuctionGuard guard;
    uint8_t ret = Orig_CheckModifyPrice(pThis, byType, pReq, pdwOldPrice, pkLogger, pdwTax);
    if (ret == 0 && pdwTax) {
        const PolicyConfig cfg = SnapshotPolicy();
        if (cfg.enabled && cfg.zeroTax && cfg.flatRegFee == 0) {
            *pdwTax = 0;
        }
    }
    return ret;
}

void __fastcall Detour_ModifyPrice(void* pThis, uint8_t byType, void* pReq, void* pkLogger) {
    ScopedAuctionGuard guard;
    Orig_ModifyPrice(pThis, byType, pReq, pkLogger);
}

uint8_t __fastcall Detour_CheckBuy(
    void* pThis, uint8_t byType, NativeBuyItemRequest* pRequest, void** ppkBuyer) {
    uint8_t ret = Orig_CheckBuy(pThis, byType, pRequest, ppkBuyer);
    if (ret != 0) {
        // Immediately release per-buyer serial locks if native CheckBuy rejects (prevents 30s DoS lock)
        uint32_t buyerSer = 0;
        if (ppkBuyer && *ppkBuyer) {
            uint16_t bIdx = 0;
            ValidatePlayerPtr(*ppkBuyer, bIdx, buyerSer);
        }
        if (buyerSer == 0) {
            buyerSer = tl_LastBuyReqBuyerSerial;
        }
        if (buyerSer != 0) {
            g_InFlightSerials.ReleaseByBuyer(buyerSer);
        }
    }
    return ret;
}

void __fastcall Detour_ReRegist(void* pThis, uint8_t byType, void* pReq, void* pkLogger) {
    ScopedAuctionGuard guard;
    Orig_ReRegist(pThis, byType, pReq, pkLogger);
}

// CRITICAL #1 FIX: In Cash mode, atomically debit Cash BEFORE SellComplete / BuyComplete
// can run. If debit fails (or billing unavailable), return 43 immediately so Orig_BuyComplete
// NEVER delivers the item or pays the seller!
uint8_t __fastcall Detour_CheckBuyComplete(void* pThis, void* pkBuyer, uint32_t dwPrice) {
    const PolicyConfig cfg = SnapshotPolicy();
    if (cfg.enabled && cfg.currencyMode == CurrencyMode::Cash) {
        if (!g_BillingDbReady.load(std::memory_order_acquire)) {
            return 43; // Fail-closed: billing unavailable
        }
        uint16_t bIdx = 0;
        uint32_t bSer = 0;
        if (!ValidatePlayerPtr(pkBuyer, bIdx, bSer)) {
            return 43;
        }
        const std::string acct = LookupCachedAccountId(bSer);
        if (acct.empty()) {
            SendErrorNoticeToClient(bIdx, ErrorCode::CashBillingOffline, 0);
            return 43;
        }

        // First validate native inventory free-slot & cached balance check
        ScopedAuctionGuard guard;
        uint8_t nativeRet = Orig_CheckBuyComplete(pThis, pkBuyer, dwPrice);
        if (nativeRet != 0) {
            return nativeRet;
        }

        // Now perform authoritative atomic SQL Cash debit BEFORE item delivery / seller payout
        if (dwPrice > 0) {
            if (!BillingDebitCashAtomic(cfg, acct, dwPrice)) {
                SendErrorNoticeToClient(bIdx, ErrorCode::InsufficientFunds, dwPrice);
                QueueAsyncBillingBalanceRefresh(bSer);
                return 43; // Insufficient Cash — aborts before SellComplete & BuyComplete!
            }
            AdjustCachedCashBalanceDelta(acct, -static_cast<int64_t>(dwPrice));
            tl_AuctionScope.cashPreDebited      = true;
            tl_AuctionScope.cashPreDebitAmt     = dwPrice;
            tl_AuctionScope.cashPreDebitCharSer = bSer;
            tl_AuctionScope.cashPreDebitAcct    = acct;
        }
        return 0;
    }

    ScopedAuctionGuard guard;
    return Orig_CheckBuyComplete(pThis, pkBuyer, dwPrice);
}

uint8_t __fastcall Detour_BuyComplete(
    void* pThis, void* pkBuyer, uint32_t dwSeller, char* wszName, char* szAccountID,
    uint32_t dwRegistSerial, uint32_t dwK, uint64_t dwD, uint32_t dwU,
    uint32_t dwPrice, uint64_t lnUID, void* pkLogger, uint16_t* wAddItemSerial) {
    ScopedAuctionGuard guard(dwRegistSerial, 0, 0);
    return Orig_BuyComplete(
        pThis, pkBuyer, dwSeller, wszName, szAccountID,
        dwRegistSerial, dwK, dwD, dwU, dwPrice, lnUID, pkLogger, wAddItemSerial);
}

char __fastcall Detour_CheckSellComplete(
    void* pThis, void* pkSellPlayer, void* pkBuyer, uint32_t dwRegistSerial, uint32_t dwRealPrice, void* pkLogger) {
    ScopedAuctionGuard guard(dwRegistSerial, 0, 0);
    return Orig_CheckSellComplete(pThis, pkSellPlayer, pkBuyer, dwRegistSerial, dwRealPrice, pkLogger);
}

char __fastcall Detour_SellComplete(
    void* pThis, void* pkSellPlayer, void* pkBuyer, uint32_t dwOriPrice, uint32_t dwRealPrice,
    uint32_t dwTax, uint32_t dwRegistSerial, int64_t tResultTime) {
    uint16_t bIdx = 0;
    uint32_t bSer = 0;
    ValidatePlayerPtr(pkBuyer, bIdx, bSer);
    ScopedAuctionGuard guard(dwRegistSerial, bSer, dwTax);
    return Orig_SellComplete(pThis, pkSellPlayer, pkBuyer, dwOriPrice, dwRealPrice, dwTax, dwRegistSerial, tResultTime);
}

// Wraps SubCompleteBuyProcBuy (0x2C6420): guarantees that if Cash was pre-debited in
// CheckBuyComplete and SellComplete/BuyComplete subsequently fails, the buyer is refunded
// immediately via async BillingCreditCash (with PendingPay fallback).
char __fastcall Detour_SubCompleteBuyProcBuy(
    void* pThis, void* pkBuyPlayer, void* pkBuyUser, int64_t tResultTime,
    const NativeBuyWaitEntry* pkQueryList, void* pSendResultList, void* pUpdateCompleteList,
    uint32_t* pdwPayDalant, void* pkTradeInfo) {

    const uint32_t regSerial = pkQueryList ? pkQueryList->dwRegistSerial : 0u;
    const uint32_t taxAmt    = pkQueryList ? pkQueryList->dwTax : 0u;
    uint16_t bIdx = 0;
    uint32_t bSer = 0;
    ValidatePlayerPtr(pkBuyPlayer, bIdx, bSer);

    // Clear stale pre-debit flags before this listing runs
    tl_AuctionScope.cashPreDebited      = false;
    tl_AuctionScope.cashPreDebitAmt     = 0;
    tl_AuctionScope.cashPreDebitCharSer = 0;
    tl_AuctionScope.cashPreDebitAcct.clear();

    ScopedAuctionGuard guard(regSerial, bSer, taxAmt);
    char ok = Orig_SubCompleteBuyProcBuy(
        pThis, pkBuyPlayer, pkBuyUser, tResultTime,
        pkQueryList, pSendResultList, pUpdateCompleteList, pdwPayDalant, pkTradeInfo);

    // If Cash was pre-debited but BuyComplete did NOT consume it (e.g. Emb_AddStorage or SellComplete failed),
    // refund the buyer immediately via async worker (never loses buyer Cash!).
    if (tl_AuctionScope.cashPreDebited && tl_AuctionScope.cashPreDebitAmt > 0) {
        const uint32_t refundAmt  = tl_AuctionScope.cashPreDebitAmt;
        const uint32_t refundChar = tl_AuctionScope.cashPreDebitCharSer;
        const std::string refundAcct = tl_AuctionScope.cashPreDebitAcct;

        tl_AuctionScope.cashPreDebited      = false;
        tl_AuctionScope.cashPreDebitAmt     = 0;
        tl_AuctionScope.cashPreDebitCharSer = 0;
        tl_AuctionScope.cashPreDebitAcct.clear();

        AdjustCachedCashBalanceDelta(refundAcct, static_cast<int64_t>(refundAmt));
        QueueAsyncBillingCredit(refundChar, refundAcct, regSerial, refundChar, refundAmt, 0, 0);
        LogMsg("[AuctionHouse] Refunded pre-debited %u Cash to buyer=%u after buy failure on reg=%u.",
               refundAmt, refundChar, regSerial);
    }

    return ok;
}

// Offline seller login path: native UpdateBuyComplete (0x2B1510) NEVER writes tbl_base.Dalant;
// it sets tbl_utresultinfo.state=4 and ALL offline payouts flow through ProcSellWaitItem -> SellWaitItem!
void __fastcall Detour_ProcSellWaitItem(void* pThis, void* pkResult, uint8_t byGroupType, void* pkLogger) {
    ScopedAuctionGuard guard;
    Orig_ProcSellWaitItem(pThis, pkResult, byGroupType, pkLogger);
}

uint8_t __fastcall Detour_SellWaitItem(
    void* pThis, uint16_t wInx, void* pkLogger, int64_t tResultTime, uint8_t* byStorageInx) {
    uint32_t regSerial   = 0;
    uint32_t buyerSerial = 0;
    if (pThis && !IsBadReadPtr(pThis, 0x24)) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(pThis);
        regSerial   = *reinterpret_cast<const uint32_t*>(bytes + kOffRegInfoSerial);
        buyerSerial = *reinterpret_cast<const uint32_t*>(bytes + kOffRegInfoBuyer);
    }
    ScopedAuctionGuard guard(regSerial, buyerSerial, 0);
    return Orig_SellWaitItem(pThis, wInx, pkLogger, tResultTime, byStorageInx);
}

// CRITICAL #2 FIX: Release ONLY this buyer's serials (NEVER g_InFlightSerials.Clear()!)
void __fastcall Detour_CompleteBuy(
    void* pThis, uint8_t byRet, const NativeBuyWaitBatchHeader* pLoadData, void* pkTradeInfo) {
    const uint32_t buyerSerial = (pLoadData && !IsBadReadPtr(pLoadData, sizeof(NativeBuyWaitBatchHeader)))
        ? pLoadData->dwBuyer
        : 0u;
    Orig_CompleteBuy(pThis, byRet, pLoadData, pkTradeInfo);
    if (buyerSerial != 0u) {
        g_InFlightSerials.ReleaseByBuyer(buyerSerial);
    }
}

uint8_t __fastcall Detour_UpdateBuyRollBack(void* pThis, const NativeBuyRollbackBatch* pData) {
    const uint32_t buyerSerial = (pData && !IsBadReadPtr(pData, sizeof(NativeBuyRollbackBatch)))
        ? pData->dwBuyer
        : 0u;
    uint8_t ret = Orig_UpdateBuyRollBack(pThis, pData);
    if (buyerSerial != 0u) {
        g_InFlightSerials.ReleaseByBuyer(buyerSerial);
    }
    return ret;
}

// ============================================================================
// TAX & PATRIARCH VAULT ISOLATION DETOURS
// ============================================================================
uint32_t __fastcall Detour_CalcTaxRate(void* pThis, uint32_t dwPrice) {
    const PolicyConfig cfg = SnapshotPolicy();
    if (cfg.enabled) {
        if (cfg.zeroTax) return 0u;
        return Logic::ComputeSaleTax(dwPrice, false, cfg.taxRatePercent);
    }
    return Orig_CalcTaxRate(pThis, dwPrice);
}

void __fastcall Detour_SetPatriarchTaxMoney(void* pThis, int32_t dwTax) {
    const PolicyConfig cfg = SnapshotPolicy();
    if (cfg.enabled && (cfg.zeroTax || cfg.currencyMode != CurrencyMode::Racial)) {
        return;
    }
    Orig_SetPatriarchTaxMoney(pThis, dwTax);
}

void __fastcall Detour_SendTaxRateMsg(void* pThis, uint32_t n, uint8_t byRet) {
    const PolicyConfig cfg = SnapshotPolicy();
    if (cfg.enabled && cfg.zeroTax) {
        NativeTaxRateResult send{};
        send.byTaxRate    = 0;
        send.dwEmblemBack = 0xFFFFFFFFu;
        send.dwEmblemMark = 0xFFFFFFFFu;
        SynaptixNetwork::InjectPacket(
            static_cast<DWORD>(n),
            MakeMsgType(30, 24),
            reinterpret_cast<const char*>(&send),
            static_cast<WORD>(sizeof(send)));
        return;
    }
    Orig_SendTaxRateMsg(pThis, n, byRet);
}

template <typename Fn>
bool InstallHook(uintptr_t base, uintptr_t rva, Fn detour, Fn* origOut, const char* name) {
    LPVOID target = reinterpret_cast<LPVOID>(base + rva);
    MH_STATUS st = MH_CreateHook(target, reinterpret_cast<LPVOID>(detour), reinterpret_cast<LPVOID*>(origOut));
    if (st != MH_OK && st != MH_ERROR_ALREADY_CREATED) {
        LogMsg("[AuctionHouse] MH_CreateHook failed for %s (RVA 0x%llX, status=%d)",
               name, static_cast<unsigned long long>(rva), static_cast<int>(st));
        return false;
    }
    st = MH_EnableHook(target);
    if (st != MH_OK && st != MH_ERROR_ENABLED) {
        LogMsg("[AuctionHouse] MH_EnableHook failed for %s (RVA 0x%llX, status=%d)",
               name, static_cast<unsigned long long>(rva), static_cast<int>(st));
        return false;
    }
    return true;
}

void ApplyClaimedBatchOnMainThread(const PendingClaimBatch& batch) {
    if (!batch.accountId.empty()) {
        std::lock_guard<std::mutex> lk(g_AccountCacheMutex);
        g_CharSerialToAccount[batch.charSerial] = batch.accountId;
        if (batch.hasCashBal) {
            g_AccountCashCache[batch.accountId] = batch.cashBalance;
        }
    }

    uint16_t clientIdx = 0;
    void* pPlayer = FindOnlinePlayerBySerial(batch.charSerial, &clientIdx);

    if (batch.rows.empty()) {
        if (pPlayer) {
            SendConfigAndBalanceToClient(clientIdx, batch.charSerial);
        }
        return;
    }

    if (!pPlayer) {
        for (const auto& row : batch.rows) {
            QueueRollbackPendingPay(row.id, 0);
        }
        return;
    }

    uint32_t deliveredCount = 0;
    uint64_t deliveredTotal = 0;
    CurrencyMode lastMode = CurrencyMode::Gold;

    for (const auto& row : batch.rows) {
        if (row.amount <= 0) continue;
        const CurrencyMode mode = static_cast<CurrencyMode>(row.currency);
        lastMode = mode;
        bool credited = false;

        if (mode == CurrencyMode::Gold) {
            void* pParam = reinterpret_cast<uint8_t*>(pPlayer) + kOffParam;
            const uint32_t curGold = NativeGetGold(pParam);
            if (row.amount <= 0x7FFFFFFFll && NativeCanAddGold(static_cast<uint64_t>(row.amount), curGold)) {
                NativeAddGold(pPlayer, static_cast<int32_t>(row.amount), false);
                NativeSendAlterMoneyInform(pPlayer, 0);
                credited = true;
            }
        } else if (mode == CurrencyMode::Racial) {
            // MEDIUM #2 FIX: Check Dalant overflow before crediting Racial PendingPay
            void* pParam = reinterpret_cast<uint8_t*>(pPlayer) + kOffParam;
            const uint32_t curDalant = Orig_GetDalant ? Orig_GetDalant(pParam) : 0u;
            if (row.amount <= 0x7FFFFFFFll && Orig_AddDalant &&
                NativeCanAddMoney(static_cast<uint64_t>(row.amount), curDalant)) {
                Orig_AddDalant(pPlayer, static_cast<int32_t>(row.amount), false);
                NativeSendAlterMoneyInform(pPlayer, 0);
                credited = true;
            }
        } else if (mode == CurrencyMode::Cash) {
            // HIGH #1 FIX: Dispatch Cash credit asynchronously on AsyncDbWorker (ZERO blocking on CMainThread)
            const std::string acct = !row.sellerAccount.empty() ? row.sellerAccount : batch.accountId;
            if (!acct.empty() && g_BillingDbReady.load(std::memory_order_acquire)) {
                QueueAsyncBillingCredit(
                    batch.charSerial, acct,
                    static_cast<uint32_t>(row.registSerial), 0,
                    static_cast<uint64_t>(row.amount), 0, row.id);
                credited = true;
            }
        }

        if (credited) {
            ++deliveredCount;
            deliveredTotal += static_cast<uint64_t>(row.amount);
        } else {
            QueueRollbackPendingPay(row.id, 0);
            SendErrorNoticeToClient(clientIdx, ErrorCode::PendingPayOverflow,
                                    static_cast<uint32_t>(row.amount > 0xFFFFFFFFll ? 0xFFFFFFFFu : row.amount));
        }
    }

    if (deliveredCount > 0) {
        SendPendingPayClaimedToClient(clientIdx, lastMode, deliveredCount, deliveredTotal);
    }
    SendConfigAndBalanceToClient(clientIdx, batch.charSerial);
}

} // namespace

// ============================================================================
// PUBLIC API
// ============================================================================
bool IsEnabled() {
    std::lock_guard<std::mutex> lk(g_PolicyMutex);
    return g_Policy.enabled;
}

bool IsCrossRaceEnabled() {
    std::lock_guard<std::mutex> lk(g_PolicyMutex);
    return g_Policy.enabled && g_Policy.crossRace;
}

std::vector<char> BuildSyncConfigPayload() {
    const PolicyConfig cfg = SnapshotPolicy();
    const ConfigPayload wire = BuildConfigStruct(cfg);
    std::vector<char> out(sizeof(wire));
    std::memcpy(out.data(), &wire, sizeof(wire));
    return out;
}

int Lua_ApplyAuctionHousePolicy(lua_State* L) {
    if (!L) return 0;

    PolicyConfig next{};
    // Scope g_LuaMutex strictly around Lua reads — NEVER hold across ODBC or worker submit!
    {
        std::lock_guard<std::recursive_mutex> luaLock(g_LuaMutex);
        int top = lua_gettop(L);
        lua_getglobal(L, "System_Mod_AuctionHouse");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Config");
            if (lua_istable(L, -1)) {
                lua_getfield(L, -1, "Enabled");
                next.enabled = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);

                lua_getfield(L, -1, "CrossRace");
                next.crossRace = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : true;
                lua_pop(L, 1);

                lua_getfield(L, -1, "Currency");
                if (lua_isstring(L, -1)) {
                    CurrencyMode parsed = CurrencyMode::Gold;
                    if (Logic::ParseCurrencyMode(lua_tostring(L, -1), parsed)) {
                        next.currencyMode = parsed;
                    }
                }
                lua_pop(L, 1);

                lua_getfield(L, -1, "CurrencyLabel");
                if (lua_isstring(L, -1)) {
                    next.currencyLabel = lua_tostring(L, -1);
                }
                lua_pop(L, 1);

                lua_getfield(L, -1, "ZeroTax");
                next.zeroTax = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : true;
                lua_pop(L, 1);

                lua_getfield(L, -1, "TaxRatePercent");
                if (lua_isnumber(L, -1)) {
                    int v = static_cast<int>(lua_tointeger(L, -1));
                    if (v < 0) v = 0;
                    if (v > static_cast<int>(MaxTaxRatePercent)) v = static_cast<int>(MaxTaxRatePercent);
                    next.taxRatePercent = static_cast<uint8_t>(v);
                }
                lua_pop(L, 1);

                lua_getfield(L, -1, "FlatRegFee");
                if (lua_isnumber(L, -1)) {
                    long long v = static_cast<long long>(lua_tonumber(L, -1));
                    next.flatRegFee = (v > 0 && v <= MaxAuctionPriceCap) ? static_cast<uint32_t>(v) : 0u;
                }
                lua_pop(L, 1);

                lua_getfield(L, -1, "AllowPortable");
                next.allowPortable = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : true;
                lua_pop(L, 1);

                lua_getfield(L, -1, "NpcButtonId");
                if (lua_isnumber(L, -1)) {
                    int v = static_cast<int>(lua_tointeger(L, -1));
                    if (v >= 156 && v <= 255) next.npcButtonId = static_cast<uint16_t>(v);
                }
                lua_pop(L, 1);

                lua_getfield(L, -1, "MaxPrice");
                if (lua_isnumber(L, -1)) {
                    long long v = static_cast<long long>(lua_tonumber(L, -1));
                    if (v >= 1 && v <= MaxAuctionPriceCap) next.maxPrice = static_cast<uint32_t>(v);
                }
                lua_pop(L, 1);

                lua_getfield(L, -1, "BillingDSN");
                if (lua_isstring(L, -1)) next.billingDsn = lua_tostring(L, -1);
                lua_pop(L, 1);

                lua_getfield(L, -1, "BillingUser");
                if (lua_isstring(L, -1)) next.billingUser = lua_tostring(L, -1);
                lua_pop(L, 1);

                lua_getfield(L, -1, "BillingPass");
                if (lua_isstring(L, -1)) next.billingPass = lua_tostring(L, -1);
                lua_pop(L, 1);

                lua_getfield(L, -1, "LogOperations");
                next.logOperations = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);
            }
        }
        lua_settop(L, top);
    }

    if (next.currencyLabel.empty()) {
        next.currencyLabel = Logic::DefaultCurrencyLabel(next.currencyMode);
    }

    {
        std::lock_guard<std::mutex> lk(g_PolicyMutex);
        g_Policy = next;
    }

    // Fail-closed until async probe confirms RF_BILLING.tbl_UserStatus reachability
    g_BillingDbReady.store(false, std::memory_order_release);
    if (next.enabled && next.currencyMode == CurrencyMode::Cash) {
        if (next.billingDsn.empty()) {
            LogMsg("[AuctionHouse] WARNING: Currency='cash' configured with empty BillingDSN (fail-closed). "
                   "Configure BillingDSN or switch Currency='gold'.");
        } else {
            // HIGH #1 FIX: Probe asynchronously on AsyncDbWorker (ZERO blocking on CMainThread / g_LuaMutex)
            SynaptixCore::SubmitAsyncDbTask([next](void* /*rawWorldDbc*/) {
                if (!ProbeBillingDatabaseWorker(next)) {
                    LogMsg("[AuctionHouse] WARNING: Async BillingDSN probe failed (fail-closed). "
                           "Cash auction transactions will be rejected until RF_BILLING.tbl_UserStatus is reachable.");
                } else {
                    LogMsg("[AuctionHouse] Async BillingDSN probe succeeded (tbl_UserStatus ready).");
                }
            });
        }
    }

    return 0;
}

void Install() {
    if (g_HooksInstalled.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) {
        g_HooksInstalled.store(false, std::memory_order_release);
        return;
    }

    bool ok = true;
    ok &= InstallHook(base, kRvaSelectSearchGroupTotalRowCount, &Detour_SelectSearchGroupTotalRowCount, &Orig_SelectSearchGroupTotalRowCount, "SelectSearchGroupTotalRowCount");
    ok &= InstallHook(base, kRvaSelectSearchPageInfo,           &Detour_SelectSearchPageInfo,           &Orig_SelectSearchPageInfo,           "SelectSearchPageInfo");
    ok &= InstallHook(base, kRvaSelectSellInfo,                 &Detour_SelectSellInfo,                 &Orig_SelectSellInfo,                 "SelectSellInfo");

    ok &= InstallHook(base, kRvaGetDalant,                      &Detour_GetDalant,                      &Orig_GetDalant,                      "GetDalant");
    ok &= InstallHook(base, kRvaAddDalant,                      &Detour_AddDalant,                      &Orig_AddDalant,                      "AddDalant");
    ok &= InstallHook(base, kRvaSubDalant,                      &Detour_SubDalant,                      &Orig_SubDalant,                      "SubDalant");

    ok &= InstallHook(base, kRvaCheckRegist,                    &Detour_CheckRegist,                    &Orig_CheckRegist,                    "CheckRegist");
    ok &= InstallHook(base, kRvaRegistItem,                     &Detour_RegistItem,                     &Orig_RegistItem,                     "RegistItem");
    ok &= InstallHook(base, kRvaCheckModifyPrice,               &Detour_CheckModifyPrice,               &Orig_CheckModifyPrice,               "CheckModifyPrice");
    ok &= InstallHook(base, kRvaModifyPrice,                    &Detour_ModifyPrice,                    &Orig_ModifyPrice,                    "ModifyPrice");
    ok &= InstallHook(base, kRvaCheckBuy,                       &Detour_CheckBuy,                       &Orig_CheckBuy,                       "CheckBuy");
    ok &= InstallHook(base, kRvaReRegist,                       &Detour_ReRegist,                       &Orig_ReRegist,                       "ReRegist");
    ok &= InstallHook(base, kRvaCheckBuyComplete,               &Detour_CheckBuyComplete,               &Orig_CheckBuyComplete,               "CheckBuyComplete");
    ok &= InstallHook(base, kRvaBuyComplete,                    &Detour_BuyComplete,                    &Orig_BuyComplete,                    "BuyComplete");
    ok &= InstallHook(base, kRvaCheckSellComplete,              &Detour_CheckSellComplete,              &Orig_CheckSellComplete,              "CheckSellComplete");
    ok &= InstallHook(base, kRvaSellComplete,                   &Detour_SellComplete,                   &Orig_SellComplete,                   "SellComplete");
    ok &= InstallHook(base, kRvaProcSellWaitItem,               &Detour_ProcSellWaitItem,               &Orig_ProcSellWaitItem,               "ProcSellWaitItem");
    ok &= InstallHook(base, kRvaSellWaitItem,                   &Detour_SellWaitItem,                   &Orig_SellWaitItem,                   "SellWaitItem");
    ok &= InstallHook(base, kRvaCompleteBuy,                    &Detour_CompleteBuy,                    &Orig_CompleteBuy,                    "CompleteBuy");
    ok &= InstallHook(base, kRvaSubCompleteBuyProcBuy,          &Detour_SubCompleteBuyProcBuy,          &Orig_SubCompleteBuyProcBuy,          "SubCompleteBuyProcBuy");
    ok &= InstallHook(base, kRvaUpdateBuyRollBack,              &Detour_UpdateBuyRollBack,              &Orig_UpdateBuyRollBack,              "UpdateBuyRollBack");

    ok &= InstallHook(base, kRvaCalcTaxRate,                    &Detour_CalcTaxRate,                    &Orig_CalcTaxRate,                    "CalcTaxRate");
    ok &= InstallHook(base, kRvaSetPatriarchTaxMoney,           &Detour_SetPatriarchTaxMoney,           &Orig_SetPatriarchTaxMoney,           "SetPatriarchTaxMoney");
    ok &= InstallHook(base, kRvaSendTaxRateMsg,                 &Detour_SendTaxRateMsg,                 &Orig_SendTaxRateMsg,                 "SendTaxRateMsg");

    if (ok && SynaptixCore::IsDebugMode()) {
        LogMsg("[AuctionHouse] Installed all native ZoneServer hooks.");
    }
}

void Shutdown() {
    g_InFlightSerials.Clear();
    std::lock_guard<std::mutex> lk(g_BillingDbMutex);
    CloseBillingDbLocked();
    g_BillingDbReady.store(false, std::memory_order_release);
}

bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType,
                    const uint8_t* body, uint32_t bodyLen) {
    // 1. Always swallow custom [85, 19] so native ClientLineAnalysis never disconnects
    if (byType == PacketType0 && bySubType == PacketType1) {
        uint16_t clientIdx = 0;
        uint32_t charSerial = 0;
        if (!ValidatePlayerPtr(pPlayer, clientIdx, charSerial)) {
            return true;
        }
        if (!body || bodyLen < 1) {
            return true;
        }
        const auto subOp = static_cast<SubOp>(body[0]);
        if (subOp == SubOp::C2S_RequestSync && bodyLen == sizeof(C2SRequestSyncPacket)) {
            SendConfigAndBalanceToClient(clientIdx, charSerial);
            QueueAsyncBillingBalanceRefresh(charSerial);
        }
        return true;
    }

    // 2. Intercept native Unmanned Trader [30, *] C2S packets for security, portable link & anti-dupe
    if (byType != 30) {
        return false;
    }

    const PolicyConfig cfg = SnapshotPolicy();
    if (!cfg.enabled) {
        return false;
    }

    uint16_t clientIdx = 0;
    uint32_t charSerial = 0;
    if (!ValidatePlayerPtr(pPlayer, clientIdx, charSerial)) {
        return false;
    }

    const auto* pBytes = reinterpret_cast<const uint8_t*>(pPlayer);
    const bool isCorpse = (*(pBytes + kOffCorpse) != 0);
    const bool inDTrade = (*(pBytes + kOffDTradeMode) != 0);

    // [30, 3] ATradeRegItemRequest (16B)
    if (bySubType == 3) {
        if (!body || bodyLen < sizeof(NativeRegItemRequest)) return true;
        auto* req = reinterpret_cast<NativeRegItemRequest*>(const_cast<uint8_t*>(body));

        if (Mods::ItemLock::IsEnabled() && Mods::ItemLock::IsSerialLocked(charSerial, req->wItemSerial)) {
            SendRegistErrorToClient(clientIdx, 15, req->wItemSerial);
            SendErrorNoticeToClient(clientIdx, ErrorCode::ItemLocked, req->wItemSerial);
            return true;
        }

        if (!Logic::ValidatePrice(req->dwPrice, cfg.maxPrice)) {
            SendRegistErrorToClient(clientIdx, 22, req->wItemSerial);
            SendErrorNoticeToClient(clientIdx, ErrorCode::PriceOutOfRange, cfg.maxPrice);
            return true;
        }

        if (cfg.currencyMode == CurrencyMode::Cash && !g_BillingDbReady.load(std::memory_order_acquire)) {
            SendRegistErrorToClient(clientIdx, 99, req->wItemSerial);
            SendErrorNoticeToClient(clientIdx, ErrorCode::CashBillingOffline, 0);
            return true;
        }

        if (cfg.allowPortable && !isCorpse && !inDTrade) {
            req->bUseNpcLink = 1;
        }
        return false;
    }

    // [30, 30] ATradeBuyItemRequest (93B)
    if (bySubType == 30) {
        if (!body || bodyLen < sizeof(NativeBuyItemRequest)) return true;
        auto* req = reinterpret_cast<NativeBuyItemRequest*>(const_cast<uint8_t*>(body));

        if (isCorpse || inDTrade || req->byNum == 0 || req->byNum > 10) {
            SendBuyBusyErrorToClient(clientIdx);
            return true;
        }

        if (cfg.currencyMode == CurrencyMode::Cash && !g_BillingDbReady.load(std::memory_order_acquire)) {
            SendBuyBusyErrorToClient(clientIdx);
            SendErrorNoticeToClient(clientIdx, ErrorCode::CashBillingOffline, 0);
            return true;
        }

        uint32_t serials[10]{};
        for (uint8_t i = 0; i < req->byNum; ++i) {
            serials[i] = req->List[i].dwRegistSerial;
        }

        uint32_t conflictSerial = 0;
        const uint64_t nowMs = GetTickCount64();
        if (!g_InFlightSerials.TryAcquireBatch(charSerial, serials, req->byNum, nowMs, 30000ull, &conflictSerial)) {
            SendBuyBusyErrorToClient(clientIdx);
            SendErrorNoticeToClient(clientIdx, ErrorCode::ListingBusy, conflictSerial);
            LogVerbose("[AuctionHouse] Blocked concurrent buy race on registSerial=%u by buyer=%u",
                       conflictSerial, charSerial);
            return true;
        }

        tl_LastBuyReqBuyerSerial = charSerial;

        if (cfg.allowPortable) {
            req->bUseNpcLink = 1;
        }
        return false;
    }

    // [30, 32] ATradeSearchListRequest (14B)
    if (bySubType == 32) {
        if (!body || bodyLen < sizeof(NativeSearchListRequest)) return true;
        auto* req = reinterpret_cast<NativeSearchListRequest*>(const_cast<uint8_t*>(body));
        if (cfg.allowPortable && !isCorpse && !inDTrade) {
            req->bUseNpcLink = 1;
        }
        return false;
    }

    return false;
}

bool HandleGmCommand(void* pPlayer, const char* cmdLine) {
    if (!pPlayer || !cmdLine) return false;
    auto isWordEnd = [](char c) {
        return c == '\0' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };

    const char* p = cmdLine;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '%') ++p;
    if (_strnicmp(p, "ah", 2) != 0 || !isWordEnd(p[2])) return false;

    uint16_t clientIdx = 0;
    uint32_t charSerial = 0;
    if (!ValidatePlayerPtr(pPlayer, clientIdx, charSerial)) return true;

    const uint8_t userGrade = *(reinterpret_cast<const uint8_t*>(pPlayer) + kOffUserGrade);
    if (userGrade < 2) {
        SendGmChat(pPlayer, "ah >> ERROR (authority)");
        return true;
    }

    const char* arg = p + 2;
    while (*arg == ' ' || *arg == '\t') ++arg;

    if (*arg == '\0' ||
        (_strnicmp(arg, "status", 6) == 0 && isWordEnd(arg[6])) ||
        (_strnicmp(arg, "info", 4) == 0 && isWordEnd(arg[4]))) {
        const PolicyConfig cfg = SnapshotPolicy();
        char msg[256];
        snprintf(msg, sizeof(msg),
            "ah >> enabled=%d crossRace=%d cur=%u(%s) zeroTax=%d portable=%d billingReady=%d inFlight=%zu",
            cfg.enabled ? 1 : 0, cfg.crossRace ? 1 : 0,
            static_cast<unsigned>(cfg.currencyMode), cfg.currencyLabel.c_str(),
            cfg.zeroTax ? 1 : 0, cfg.allowPortable ? 1 : 0,
            g_BillingDbReady.load(std::memory_order_acquire) ? 1 : 0,
            g_InFlightSerials.ActiveCount());
        SendGmChat(pPlayer, msg);
        return true;
    }

    if (_strnicmp(arg, "unlock", 6) == 0 && isWordEnd(arg[6])) {
        const char* pNum = arg + 6;
        while (*pNum == ' ' || *pNum == '\t') ++pNum;
        if (*pNum == '\0') {
            g_InFlightSerials.Clear();
            SendGmChat(pPlayer, "ah unlock >> OK (cleared all in-flight serial locks)");
        } else {
            uint32_t ser = static_cast<uint32_t>(strtoul(pNum, nullptr, 10));
            g_InFlightSerials.Release(ser);
            char msg[128];
            snprintf(msg, sizeof(msg), "ah unlock >> OK (released serial=%u)", ser);
            SendGmChat(pPlayer, msg);
        }
        return true;
    }

    if (_strnicmp(arg, "claim", 5) == 0 && isWordEnd(arg[5])) {
        QueueEnterWorldLookupAndClaim(charSerial);
        SendGmChat(pPlayer, "ah claim >> OK (triggered PendingPay claim check)");
        return true;
    }

    SendGmChat(pPlayer, "ah >> usage: %ah [status|claim|unlock [serial]]");
    return true;
}

void OnPlayerEnterWorld(void* pPlayer) {
    uint16_t clientIdx = 0;
    uint32_t charSerial = 0;
    if (!ValidatePlayerPtr(pPlayer, clientIdx, charSerial)) return;

    SendConfigAndBalanceToClient(clientIdx, charSerial);
    QueueEnterWorldLookupAndClaim(charSerial);
}

void OnPlayerLeaveWorld(void* pPlayer) {
    if (!pPlayer) return;
    uintptr_t base = SynaptixCore::GetExeBase();
    if (!base) return;
    uintptr_t arrBase = base + RVA::g_Player;
    uintptr_t ptr = reinterpret_cast<uintptr_t>(pPlayer);
    if (ptr < arrBase || ((ptr - arrBase) % kCPlayerStride) != 0) return;
    if (((ptr - arrBase) / kCPlayerStride) >= kMaxPlayers) return;
    if (IsBadReadPtr(pPlayer, 0x80)) return;

    const uint32_t charSerial = *reinterpret_cast<const uint32_t*>(
        reinterpret_cast<const uint8_t*>(pPlayer) + kOffObjSerial);
    if (charSerial == 0 || charSerial == 0xFFFFFFFFu) return;

    g_InFlightSerials.ReleaseByBuyer(charSerial);
    std::lock_guard<std::mutex> lk(g_AccountCacheMutex);
    g_CharSerialToAccount.erase(charSerial);
}

void OnMainLoopTick() {
    // 1. Drain completed async PendingPay & EnterWorld lookup batches on CMainThread
    std::vector<PendingClaimBatch> ready;
    ready.reserve(16);
    g_ClaimedBatches.Drain(ready, 16);
    for (const auto& batch : ready) {
        ApplyClaimedBatchOnMainThread(batch);
    }

    // 2. Drain async Cash balance refresh results on CMainThread
    std::vector<CashBalanceSyncResult> cashUpdates;
    cashUpdates.reserve(16);
    g_CashSyncResults.Drain(cashUpdates, 16);
    for (const auto& upd : cashUpdates) {
        UpdateCachedCashBalance(upd.accountId, upd.cashBalance);
        uint16_t idx = 0;
        if (FindOnlinePlayerBySerial(upd.charSerial, &idx)) {
            SendConfigAndBalanceToClient(idx, upd.charSerial);
        }
    }

    // 3. Periodic TTL sweep for in-flight anti-dupe serial locks (every 5s)
    const uint64_t nowMs = GetTickCount64();
    const uint64_t last = g_LastSweepTickMs.load(std::memory_order_relaxed);
    if (nowMs >= last + 5000ull) {
        g_LastSweepTickMs.store(nowMs, std::memory_order_relaxed);
        g_InFlightSerials.SweepExpired(nowMs, 30000ull);
    }
}

} // namespace AuctionHouse
} // namespace Mods
