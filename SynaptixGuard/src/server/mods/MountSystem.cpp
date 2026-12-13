#include "mods/MountSystem.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "MinHook.h"
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>
#pragma comment(lib, "odbc32.lib")

namespace MountSystem {
namespace {
// Verified 4.15 native layouts: CRFNewDatabase::m_hDbc +16,
// CMainThread::m_pWorldDB +0x8F6B0. Native _CLID is packed to SIX bytes.
// PushDQSData ASM: memcpy destination is queued+0x10; element stride 0x12498.
#pragma pack(push, 2)
struct NativeClientId { uint16_t index; uint32_t serial; };
#pragma pack(pop)
struct NativeDqsEnvelope {
    bool used, loaded;
    uint32_t account;
    NativeClientId client;
    uint8_t type, result;
    char payload[74888];
};
static_assert(sizeof(NativeClientId) == 6, "Native _CLID is packed to six bytes");
static_assert(offsetof(NativeDqsEnvelope, payload) == 0x10, "Verified PushDQSData memcpy destination");
static_assert(sizeof(NativeDqsEnvelope) == 0x12498, "Verified native DQS array stride");
constexpr size_t DqsPayload = offsetof(NativeDqsEnvelope, payload), NewDataOffset = 4;
constexpr int SaveSheetSize = 74800;
struct State {
    bool ready = false, equipped = false, committed = false, failed = false, dirty = false;
    uint64_t session = 0;
    uint64_t revision = 0, completedRevision = 0;
    std::array<char, 50> item{};
    std::array<unsigned char, 8> version{};
};
struct Snapshot {
    uint32_t serial = 0;
    uint64_t session = 0;
    uint64_t revision = 0;
    bool equipped = false;
    std::array<char, 50> item{};
};
std::recursive_mutex mutex;
AsyncTransferCoordinator g_TransferCoordinator;
std::atomic<TransferCompletionFn> g_TransferCallback{nullptr};
std::map<uint32_t, State> states;
std::map<const void*, Snapshot> snapshots;
uint64_t nextSession = 0;
thread_local const Snapshot* saving = nullptr;
thread_local State* savingState = nullptr;
uintptr_t base;

template<class T> T Read(const char* p, size_t at) {
    T value{}; memcpy(&value, p + at, sizeof(value)); return value;
}
template<class T> void Write(char* p, size_t at, T value) {
    memcpy(p + at, &value, sizeof(value));
}
void Log(const char* message, uint32_t serial) {
    char line[256]; sprintf_s(line, "[MountSystem] %s (character=%u)", message, serial);
    SynaptixLog(line);
}
struct Statement {
    SQLHSTMT handle = SQL_NULL_HSTMT;
    explicit Statement(void* database) {
        if (database) SQLAllocHandle(SQL_HANDLE_STMT, *(SQLHDBC*)((char*)database + 16), &handle);
        if (handle && !SQL_SUCCEEDED(SQLSetStmtAttr(handle, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0))) {
            SQLFreeHandle(SQL_HANDLE_STMT, handle); handle = SQL_NULL_HSTMT;
        }
    }
    ~Statement() { if (handle) SQLFreeHandle(SQL_HANDLE_STMT, handle); }
    bool HasError() {
        SQLCHAR state[6], message[1024]; SQLINTEGER native; SQLSMALLINT length;
        for (SQLSMALLINT i=1; ; ++i) {
            SQLRETURN result = SQLGetDiagRecA(SQL_HANDLE_STMT, handle, i, state, &native,
                message, sizeof(message), &length);
            if (result == SQL_NO_DATA) return false;
            if (!SQL_SUCCEEDED(result)) return true;
            // The legacy SQL Server driver can return SUCCESS_WITH_INFO for
            // RAISERROR(16). A PRINT (01000/native=0) is harmless; SQL errors,
            // truncation and conversion warnings must reject the transaction.
            if (strcmp((char*)state, "01000") != 0 || native != 0) {
                char line[160];
                sprintf_s(line, "[MountSystem] WorldDB statement diagnostic: SQLSTATE=%s native=%ld", (char*)state, (long)native);
                SynaptixLog(line);
                return true;
            }
        }
    }
    bool Exec(const std::string& sql) {
        if (!handle) return false;
        SQLRETURN result = SQLExecDirectA(handle, (SQLCHAR*)sql.c_str(), SQL_NTS);
        bool error = HasError();
        // Legacy ODBC returns SQL_NO_DATA for successful zero-row DML. An
        // empty mount slot legitimately DELETEs an absent extension row.
        return (SQL_SUCCEEDED(result) || result == SQL_NO_DATA) && !error;
    }
    bool ExecAll(const std::string& sql) {
        if (!Exec(sql)) return false;
        for (;;) {
            SQLRETURN result = SQLMoreResults(handle);
            if (result == SQL_NO_DATA) return true;
            bool error = HasError();
            if (!SQL_SUCCEEDED(result) || error) return false;
        }
    }
    template<class T> bool Get(SQLUSMALLINT column, SQLSMALLINT type, T& value) {
        SQLLEN length = 0;
        return SQL_SUCCEEDED(SQLGetData(handle, column, type, &value, sizeof(value), &length))
            && length != SQL_NULL_DATA;
    }
};
std::string Hex(const std::array<unsigned char, 8>& bytes) {
    const char* digits = "0123456789ABCDEF";
    std::string s = "0x";
    for (auto b : bytes) { s += digits[b >> 4]; s += digits[b & 15]; }
    return s;
}
bool Load(void* database, uint32_t serial, State& state) {
    Statement query(database);
    std::string sql = "SELECT ItemUID,TableCode,ItemIndex,Durability,Upgrade,IsLocked,"
        "ETSerialNumber,CsMethod,ItemTime,LendRegdTime,RowVersion "
        "FROM dbo.tbl_Synaptix_DB_ModMountSystem WHERE Serial=" + std::to_string((int32_t)serial);
    if (!query.Exec(sql)) return false;
    SQLRETURN result = SQLFetch(query.handle);
    if (result == SQL_NO_DATA) { state.ready = true; return true; }
    if (!SQL_SUCCEEDED(result)) return false;
    int64_t uid, durability, upgrade, et, itemTime, lend;
    uint8_t table, locked, cs;
    int32_t index;
    if (!query.Get(1, SQL_C_SBIGINT, uid) || !query.Get(2, SQL_C_UTINYINT, table)
        || !query.Get(3, SQL_C_SLONG, index) || !query.Get(4, SQL_C_SBIGINT, durability)
        || !query.Get(5, SQL_C_SBIGINT, upgrade) || !query.Get(6, SQL_C_UTINYINT, locked)
        || !query.Get(7, SQL_C_SBIGINT, et) || !query.Get(8, SQL_C_UTINYINT, cs)
        || !query.Get(9, SQL_C_SBIGINT, itemTime) || !query.Get(10, SQL_C_SBIGINT, lend)
        || !query.Get(11, SQL_C_BINARY, state.version)) return false;
    if (!uid || table != 7 || index < 0 || index >= 65535 || upgrade < 0 || upgrade > UINT32_MAX
        || et < 0 || et > UINT32_MAX || itemTime < 0 || itemTime > UINT32_MAX
        || lend < 0 || lend > UINT32_MAX || cs > 2) return false;
    char* p = state.item.data();
    p[0] = 1; p[1] = (char)table; p[2] = 15;
    Write(p, 3, (uint16_t)index); Write(p, 5, durability); Write(p, 13, (uint32_t)upgrade);
    p[19] = locked != 0; Write(p, 20, (uint32_t)et); Write(p, 24, uid);
    p[32] = (char)cs; Write(p, 33, (uint32_t)itemTime); Write(p, 37, (uint32_t)lend);
    p[49] = 15; // Runtime serial and list pointer are assigned on login, never loaded from SQL.
    state.ready = state.equipped = state.committed = true;
    uint32_t now = (uint32_t)time(nullptr);
    if (cs == 1) {
        if ((uint64_t)itemTime + now > UINT32_MAX) return false;
        Write(p, 33, (uint32_t)itemTime + now);
    }
    if (cs && Read<uint32_t>(p, 33) <= now) {
        state.equipped = false; state.dirty = true; // Expired ownership is deleted by the next save.
    }
    return SQLFetch(query.handle) == SQL_NO_DATA;
}

std::string SaveSql(const Snapshot& snapshot, const State& state) {
    const char* p = snapshot.item.data();
    std::string serial = std::to_string((int32_t)snapshot.serial);
    std::ostringstream sql;
    // HOLDLOCK protects an absent row as well as an existing character row.
    sql << "IF ";
    if (state.committed) {
        sql << "NOT EXISTS(SELECT 1 FROM dbo.tbl_Synaptix_DB_ModMountSystem WITH(UPDLOCK,HOLDLOCK) "
            "WHERE Serial=" << serial << " AND RowVersion=" << Hex(state.version) << ")";
    } else {
        sql << "EXISTS(SELECT 1 FROM dbo.tbl_Synaptix_DB_ModMountSystem WITH(UPDLOCK,HOLDLOCK) "
            "WHERE Serial=" << serial << ")";
    }
    sql << " BEGIN RAISERROR('MountSystem ownership conflict',16,1); RETURN; END; ";
    if (snapshot.equipped) {
        if (state.committed) sql << "UPDATE dbo.tbl_Synaptix_DB_ModMountSystem SET ";
        else sql << "INSERT dbo.tbl_Synaptix_DB_ModMountSystem "
            "(Serial,ItemUID,TableCode,ItemIndex,Durability,Upgrade,IsLocked,ETSerialNumber,CsMethod,ItemTime,LendRegdTime) SELECT "
            << serial << ',';
        const char* names[] = {"ItemUID=", "TableCode=", "ItemIndex=", "Durability=", "Upgrade=", "IsLocked=",
                              "ETSerialNumber=", "CsMethod=", "ItemTime=", "LendRegdTime="};
        int64_t values[] = {Read<int64_t>(p,24), (uint8_t)p[1], Read<uint16_t>(p,3), Read<int64_t>(p,5),
            Read<uint32_t>(p,13), p[19] != 0, Read<uint32_t>(p,20), (uint8_t)p[32],
            Read<uint32_t>(p,33), Read<uint32_t>(p,37)};
        for (int i=0; i<10; ++i) {
            if (i) sql << ',';
            if (state.committed) sql << names[i];
            sql << values[i];
        }
        if (state.committed) sql << ",UpdateDate=GETDATE() WHERE Serial=" << serial;
        sql << "; ";
    } else sql << "DELETE dbo.tbl_Synaptix_DB_ModMountSystem WHERE Serial=" << serial << "; ";
    return sql.str();
}

using LoadGeneral = uint8_t(__fastcall*)(void*, uint32_t, uint8_t, void*);
using Push = void*(__fastcall*)(void*, uint32_t, void*, uint8_t, char*, int);
using UpdateAvatar = uint8_t(__fastcall*)(void*, uint32_t, void*, void*, bool);
using UpdateWorld = char(__fastcall*)(void*, uint32_t, void*);
LoadGeneral originalLoad;
Push originalPush;
UpdateAvatar originalUpdate;
UpdateWorld originalWorld;

uint8_t __fastcall LoadGeneralHook(void* main, uint32_t serial, uint8_t race, void* data) {
    uint8_t result = originalLoad(main, serial, race, data);
    if (result) return result;
    State loaded;
    if (!Load(*(void**)((char*)main + 0x8F6B0), serial, loaded)) {
        Log("Database load failed; character login rejected", serial);
        return 24;
    }
    g_TransferCoordinator.Cancel(serial);
    std::lock_guard<std::recursive_mutex> lock(mutex);
    loaded.session = ++nextSession;
    states[serial] = loaded;
    return 0;
}

void* __fastcall PushHook(void* main, uint32_t account, void* id, uint8_t type, char* data, int size) {
    if (type != 5 && type != 6 && type != 12) {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        void* queued = originalPush(main, account, id, type, data, size);
        if (queued) snapshots.erase((char*)queued+DqsPayload+NewDataOffset);
        return queued;
    }
    if (!data || size != SaveSheetSize) {
        SynaptixLog("[MountSystem] Unexpected native save layout; queue request rejected.");
        return nullptr;
    }
    // Publish metadata before the DB worker can consume the queued native copy.
    // PushDQSData only copies/enqueues; it never waits for the DB worker.
    std::lock_guard<std::recursive_mutex> lock(mutex);
    void* queued = originalPush(main, account, id, type, data, size);
    if (!queued) return nullptr;
    auto serial = Read<uint32_t>(data, 0);
    auto it = states.find(serial);
    Snapshot snapshot;
    snapshot.serial = serial;
    if (it != states.end()) {
        snapshot.session = it->second.session;
        snapshot.revision = it->second.revision;
        snapshot.equipped = it->second.equipped;
        snapshot.item = it->second.item;
        if (snapshot.equipped && snapshot.item[32] == 1) {
            uint32_t expires = Read<uint32_t>(snapshot.item.data(), 33);
            uint32_t now = (uint32_t)time(nullptr);
            Write(snapshot.item.data(), 33, expires > now ? expires - now : 0u);
        }
        it->second.dirty = false;
    }
    snapshots[(char*)queued + DqsPayload + NewDataOffset] = snapshot;
    return queued;
}

uint8_t __fastcall UpdateHook(void* main, uint32_t serial, void* data, void* old, bool check) {
    Snapshot snapshot;
    State working;
    {
        std::unique_lock<std::recursive_mutex> lock(mutex);
        auto it = snapshots.find(data);
        if (it == snapshots.end()) {
            // All native db_Update_Avator callers are DQS cases5/6/12.
            // Saving inventory alone would discard the additional slot owner.
            uint64_t sess = 0;
            auto state = states.find(serial);
            if (state != states.end()) {
                state->second.failed = true;
                sess = state->second.session;
            }
            Log("Missing queued mount metadata; inventory-only save rejected", serial);
            if (sess) {
                g_TransferCoordinator.NotifyOutcome(serial, sess, 0, false);
            }
            return 24;
        }
        snapshot = it->second;
        snapshots.erase(it);
        auto state = states.find(serial);
        if (!snapshot.session || state == states.end() || snapshot.serial != serial
            || state->second.session != snapshot.session || state->second.failed) {
            Log("Stale or unavailable mount snapshot; character save rejected", serial);
            return 24;
        }
        working = state->second;
    }
    const Snapshot* previous = saving;
    State* previousState = savingState;
    saving = &snapshot;
    savingState = &working;
    uint8_t result = originalUpdate(main, serial, data, old, check);
    saving = previous;
    savingState = previousState;
    bool saveOk = false;
    uint64_t compRev = 0;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        auto state = states.find(serial);
        if (state != states.end() && state->second.session == snapshot.session) {
            state->second.version = working.version;
            state->second.committed = working.committed;
            state->second.failed = state->second.failed || working.failed || result != 0;
            if (!result) {
                state->second.completedRevision = snapshot.revision;
            }
            saveOk = !state->second.failed && result == 0;
            compRev = state->second.completedRevision;
        }
    }
    g_TransferCoordinator.NotifyOutcome(serial, snapshot.session, compRev, saveOk);
    return result;
}

char __fastcall WorldHook(void* database, uint32_t serial, void* query) {
    if (!saving || saving->serial != serial) return originalWorld(database, serial, query);
    State& state = *savingState; // A private DB-worker copy; gameplay never waits on an SQL-held mutex.
    std::array<char*, 21> extended;
    memcpy(extended.data(), query, sizeof(extended));
    std::string inventory = SaveSql(*saving, state);
    if (extended[2] && *extended[2]) inventory += extended[2];
    extended[2] = const_cast<char*>(inventory.c_str());
    // Use the very same native WorldDB connection and verified query order.
    // Drain every result and check diagnostic SQLSTATE before committing: the
    // native wrapper accepts SUCCESS_WITH_INFO without checking SQL errors.
    SQLHDBC connection = *(SQLHDBC*)((char*)database+16);
    SQLHSTMT nativeUpdate = *(SQLHSTMT*)((char*)database+32);
    // Native SQLExecDirect would close the previous update cursor on this
    // handle. Do the equivalent before using our diagnostic-aware statement.
    if (nativeUpdate && !SQL_SUCCEEDED(SQLFreeStmt(nativeUpdate, SQL_CLOSE))) {
        state.failed = true; Log("Unable to close native update cursor", serial); return 0;
    }
    SQLUINTEGER previousMode = 0;
    if (!SQL_SUCCEEDED(SQLGetConnectAttr(connection, SQL_ATTR_AUTOCOMMIT, &previousMode, 0, nullptr))
        || previousMode != SQL_AUTOCOMMIT_ON
        || !SQL_SUCCEEDED(SQLSetConnectAttr(connection, SQL_ATTR_AUTOCOMMIT, (SQLPOINTER)SQL_AUTOCOMMIT_OFF, 0))) {
        state.failed = true; Log("Unable to start native WorldDB transaction", serial); return 0;
    }
    bool success = true;
    {
        Statement statement(database);
        // CRFWorldDatabase::Update_CharacterData RVA 0x3E58B0, C/ASM verified.
        const int order[] = {0,1,15,2,3,4,5,7,8,6,9,10,11,12,13,14,16,17,18,19,20};
        for (int index : order) {
            {
                std::lock_guard<std::recursive_mutex> lock(mutex);
                auto live = states.find(serial);
                if (live == states.end() || live->second.failed || live->second.session != saving->session) {
                    success = false; break;
                }
            }
            if (extended[index] && *extended[index] && !statement.ExecAll(extended[index])) {
                success = false; break;
            }
        }
    }
    std::array<unsigned char, 8> committedVersion{};
    if (success && saving->equipped) {
        Statement version(database);
        success = version.Exec("SELECT RowVersion FROM dbo.tbl_Synaptix_DB_ModMountSystem WHERE Serial="
            + std::to_string((int32_t)serial)) && SQL_SUCCEEDED(SQLFetch(version.handle))
            && version.Get(1, SQL_C_BINARY, committedVersion);
    }
    if (success) {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        auto live = states.find(serial);
        success = live != states.end() && !live->second.failed && live->second.session == saving->session;
    }
    bool ended = SQL_SUCCEEDED(SQLEndTran(SQL_HANDLE_DBC, connection, success ? SQL_COMMIT : SQL_ROLLBACK));
    bool transactionClosed = ended;
    if (!ended) transactionClosed = SQL_SUCCEEDED(SQLEndTran(SQL_HANDLE_DBC, connection, SQL_ROLLBACK));
    // Enabling autocommit with an unresolved transaction could commit it.
    bool restored = transactionClosed && SQL_SUCCEEDED(SQLSetConnectAttr(connection,
        SQL_ATTR_AUTOCOMMIT, (SQLPOINTER)SQL_AUTOCOMMIT_ON, 0));
    if (!success || !ended || !restored) {
        state.failed = true; Log("Atomic character/mount save failed; session fenced", serial); return 0;
    }
    state.version = committedVersion;
    state.committed = saving->equipped;
    return 1;
}
}

bool CanTransfer(uint32_t serial) {
    std::lock_guard<std::recursive_mutex> lock(mutex);
    auto it = states.find(serial);
    return it != states.end() && it->second.ready && !it->second.failed &&
           !g_TransferCoordinator.HasPending(serial);
}
bool NeedsSave(uint32_t serial) {
    std::lock_guard<std::recursive_mutex> lock(mutex);
    auto it = states.find(serial);
    return it != states.end() && it->second.ready && !it->second.failed && it->second.dirty;
}
bool HasPendingTransfer(uint32_t serial) {
    return g_TransferCoordinator.HasPending(serial);
}
bool BeginAsyncTransfer(uint32_t serial, uint16_t clientIndex, bool isEquip,
                        bool hadOldMount, const char *oldMount50,
                        const char *newMount50) {
    uint64_t session = 0;
    uint64_t revision = 0;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        auto it = states.find(serial);
        if (it == states.end() || !it->second.ready || it->second.failed) {
            return false;
        }
        session = it->second.session;
        revision = it->second.revision;
    }
    return g_TransferCoordinator.TryBegin(
        serial, session, clientIndex, isEquip, revision, GetTickCount64(),
        AsyncTransferCoordinator::kDefaultTimeoutMs, hadOldMount, oldMount50,
        newMount50);
}
void CancelAsyncTransfer(uint32_t serial) {
    g_TransferCoordinator.Cancel(serial);
}
void RegisterTransferCallback(TransferCompletionFn cb) {
    g_TransferCallback.store(cb, std::memory_order_release);
}
void OnMainLoopTick() {
    std::vector<TransferCompletion> completed;
    g_TransferCoordinator.Poll(GetTickCount64(), completed);
    if (completed.empty()) return;
    TransferCompletionFn cb = g_TransferCallback.load(std::memory_order_acquire);
    for (const auto &c : completed) {
        if (c.timedOut) {
            Log("Mount save acknowledgment timed out", c.serial);
            RejectSave(c.serial);
        }
        if (cb) {
            cb(c);
        }
    }
}
void RejectSave(uint32_t serial) {
    std::lock_guard<std::recursive_mutex> lock(mutex);
    auto it = states.find(serial);
    if (it != states.end()) it->second.failed = true;
    g_TransferCoordinator.Cancel(serial);
}
bool GetLoadedItem(uint32_t serial, char (&item)[50], bool& equipped) {
    std::lock_guard<std::recursive_mutex> lock(mutex);
    auto it = states.find(serial);
    if (it == states.end() || !it->second.ready || it->second.failed) return false;
    memcpy(item, it->second.item.data(), 50);
    equipped = it->second.equipped;
    return true;
}
void SetEquippedItem(uint32_t serial, const char* item) {
    std::lock_guard<std::recursive_mutex> lock(mutex);
    auto it = states.find(serial);
    if (it == states.end()) return;
    bool changed = it->second.equipped != (item != nullptr);
    if (item && !changed) changed = memcmp(it->second.item.data(), item, 17) != 0
        || memcmp(it->second.item.data()+19, item+19, 22) != 0;
    it->second.dirty = it->second.dirty || changed;
    if (changed) ++it->second.revision;
    it->second.equipped = item != nullptr;
    if (item) memcpy(it->second.item.data(), item, 50);
    else it->second.item.fill(0);
}
bool InstallPersistence() {
    base = (uintptr_t)GetModuleHandle(nullptr);
    struct Hook { uintptr_t rva; LPVOID detour; LPVOID* original; } hooks[] = {
        {0x144CB0, (LPVOID)LoadGeneralHook, (LPVOID*)&originalLoad},
        {0x189680, (LPVOID)PushHook, (LPVOID*)&originalPush},
        {0x1437A0, (LPVOID)UpdateHook, (LPVOID*)&originalUpdate},
        {0x3E58B0, (LPVOID)WorldHook, (LPVOID*)&originalWorld}
    };
    for (auto& hook : hooks) {
        if (MH_CreateHook((LPVOID)(base+hook.rva), hook.detour, hook.original) != MH_OK) {
            for (auto& undo : hooks) if (*undo.original) MH_RemoveHook((LPVOID)(base+undo.rva));
            return false;
        }
    }
    for (auto& hook : hooks) {
        if (MH_EnableHook((LPVOID)(base+hook.rva)) != MH_OK) {
            for (auto& undo : hooks) { MH_DisableHook((LPVOID)(base+undo.rva)); MH_RemoveHook((LPVOID)(base+undo.rva)); }
            return false;
        }
    }
    if (SynaptixCore::IsDebugMode()) {
        SynaptixLog("[MountSystem] Native snapshot and atomic WorldDB persistence hooks installed.");
    }
    return true;
}
void UninstallPersistence() {
    for (uintptr_t rva : {0x144CB0, 0x189680, 0x1437A0, 0x3E58B0}) {
        MH_DisableHook((LPVOID)(base+rva));
        MH_RemoveHook((LPVOID)(base+rva));
    }
    g_TransferCoordinator.Clear();
    std::lock_guard<std::recursive_mutex> lock(mutex);
    states.clear(); snapshots.clear();
}
}
