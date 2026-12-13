#pragma once

#include <windows.h>
#include <psapi.h>
#include <d3d9.h>
#include "renderer/D3D9Bridge.h"
#include "nativefix/WarRenderOptimizer.h"
#include <intrin.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>

// Temporary, opt-in engine evidence. No extra detours or input ownership.
namespace Diagnostics::EngineReference {
inline constexpr unsigned RecordLimit = 4096;
inline INIT_ONCE once = INIT_ONCE_STATIC_INIT;
inline SRWLOCK lock = SRWLOCK_INIT;
inline SRWLOCK gpuTimerLock = SRWLOCK_INIT;
inline HANDLE file = INVALID_HANDLE_VALUE;
inline unsigned records = 0;
inline bool writeFailed = false;
inline volatile LONG skipped = 0;
inline ULONGLONG total = 0, mainCalls = 0, offscreenCalls = 0, unknownCalls = 0, failures = 0;
inline ULONGLONG lastReport = 0;
inline int lastState = -2147483647;
inline unsigned lastWidth = 0, lastHeight = 0;
inline ULONGLONG presentTotal = 0, presentLastFlushTick = 0, presentLastMainCalls = 0;
inline LARGE_INTEGER presentLastQpc{}, presentFreq{};
inline unsigned presentWindowCount = 0, presentStutter33 = 0, presentStutter50 = 0;
inline float presentWindowMs[256]{};
inline bool hasCpuBaseline = false;
inline ULONGLONG lastCpuTime100ns = 0;
inline bool hasTscWindowBaseline = false;
inline LARGE_INTEGER tscWindowStartQpc{};
inline uint64_t tscWindowStartCycles = 0;
inline uint64_t imguiWindowCycles = 0;
inline bool hasPrevD11Counters = false;
inline Synaptix::Renderer::RendererPerfCounters prevD11Counters{};
inline bool hasPrevRfCounters = false;
inline NativeFix::WarRenderOptimizer::RfPhaseCounters prevRfCounters{};

struct GpuFrameSlot {
    IDirect3DQuery9* disjoint = nullptr;
    IDirect3DQuery9* freq = nullptr;
    IDirect3DQuery9* tStart = nullptr;
    IDirect3DQuery9* tEnd = nullptr;
    bool active = false;
    bool pending = false;
    unsigned age = 0;
};
inline constexpr unsigned kGpuTimerSlots = 4;
inline GpuFrameSlot gpuSlots[kGpuTimerSlots]{};
inline unsigned gpuSlotCursor = 0;
inline IDirect3DDevice9* gpuTimerDevice = nullptr;
inline bool gpuTimerUnsupported = false;
inline float gpuWindowMs[256]{};
inline unsigned gpuWindowCount = 0;

inline bool ResolveExecutableRelativePath(const wchar_t* relativePath, wchar_t (&outPath)[MAX_PATH]) {
    const DWORD length = GetModuleFileNameW(nullptr, outPath, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(outPath, L'\\');
    if (!slash) return false;
    const size_t remaining = MAX_PATH - static_cast<size_t>(slash + 1 - outPath);
    return wcscpy_s(slash + 1, remaining, relativePath) == 0;
}

inline bool HasMarkerFile(const wchar_t* relativePath) {
    wchar_t path[MAX_PATH]{};
    if (!ResolveExecutableRelativePath(relativePath, path)) return false;
    const DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

inline bool IsEmbeddedRendererDisabled() {
    if (HasMarkerFile(L"Synaptix\\EngineReference.nodxvk")) return true;
    char value[16]{};
    const DWORD len = GetEnvironmentVariableA("SYNAPTIX_NODXVK", value, static_cast<DWORD>(sizeof(value)));
    return len > 0 && value[0] == '1';
}

inline bool IsD3D11OptInEnabled() {
    if (HasMarkerFile(L"Synaptix\\EngineReference.d3d11")) return true;
    char value[16]{};
    const DWORD len = GetEnvironmentVariableA("SYNAPTIX_D3D11", value, static_cast<DWORD>(sizeof(value)));
    return len > 0 && value[0] == '1';
}

inline void WriteLocked(const char* format, ...) {
    if (file == INVALID_HANDLE_VALUE || writeFailed || records >= RecordLimit) return;
    char line[768]{};
    int prefix = snprintf(line, sizeof(line), "%llu pid=%lu tid=%lu ",
                          GetTickCount64(), GetCurrentProcessId(), GetCurrentThreadId());
    if (prefix < 0 || prefix >= static_cast<int>(sizeof(line)) - 3) return;
    va_list args;
    va_start(args, format);
    int body = vsnprintf(line + prefix, sizeof(line) - prefix - 2,
                         records == RecordLimit - 1 ? "capture-limit reached; further records suppressed" : format, args);
    va_end(args);
    if (body < 0 || body > static_cast<int>(sizeof(line)) - prefix - 3)
        body = static_cast<int>(sizeof(line)) - prefix - 3;
    const unsigned length = static_cast<unsigned>(prefix + body);
    line[length] = '\r'; line[length + 1] = '\n';
    DWORD written = 0;
    ++records;
    if (!WriteFile(file, line, length + 2, &written, nullptr) || written != length + 2)
        writeFailed = true;
}

inline BOOL CALLBACK Initialize(PINIT_ONCE, PVOID, PVOID*) {
    if (!HasMarkerFile(L"Synaptix\\EngineReference.capture")) return TRUE;
    wchar_t path[MAX_PATH]{};
    wchar_t name[64]{};
    if (swprintf_s(name, L"Synaptix\\EngineReference-runtime-%lu-%llu.log",
                   GetCurrentProcessId(), GetTickCount64()) < 0) return TRUE;
    if (!ResolveExecutableRelativePath(name, path)) return TRUE;
    file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        SYSTEMTIME utc{}; GetSystemTime(&utc);
        WriteLocked("session-start probe=ER3 utc=%04u-%02u-%02uT%02u:%02u:%02u.%03uZ limit=%u; EndScene counts are not Presents",
                    utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, utc.wMilliseconds, RecordLimit);
    }
    return TRUE;
}

inline bool IsCaptureActive() {
    InitOnceExecuteOnce(&once, Initialize, nullptr, nullptr);
    return file != INVALID_HANDLE_VALUE && !writeFailed && records < RecordLimit;
}

struct Guard {
    DWORD error = GetLastError();
    bool held = false;
    Guard() {
        InitOnceExecuteOnce(&once, Initialize, nullptr, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            held = TryAcquireSRWLockExclusive(&lock) != FALSE;
            if (!held) InterlockedIncrement(&skipped);
        }
    }
    ~Guard() { if (held) ReleaseSRWLockExclusive(&lock); SetLastError(error); }
    explicit operator bool() const { return held && !writeFailed && records < RecordLimit; }
};

inline void AddressLocked(const char* label, const void* address) {
    HMODULE module = nullptr;
    wchar_t wide[MAX_PATH]{};
    char utf8[300]{};
    if (address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(address), &module)) {
        const DWORD length = GetModuleFileNameW(module, wide, MAX_PATH);
        if (length && length < MAX_PATH)
            WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, sizeof(utf8), nullptr, nullptr);
        WriteLocked("target label=%s address=%p module=%s rva=0x%llX", label, address,
                    utf8[0] ? utf8 : "path-unavailable", static_cast<ULONGLONG>(
                    reinterpret_cast<ULONG_PTR>(address) - reinterpret_cast<ULONG_PTR>(module)));
    } else {
        MEMORY_BASIC_INFORMATION info{};
        const SIZE_T queried = address ? VirtualQuery(address, &info, sizeof(info)) : 0;
        WriteLocked("target label=%s address=%p loader-module=unresolved allocation=%p type=0x%lX queried=%u",
                    label, address, info.AllocationBase, info.Type, queried ? 1u : 0u);
    }
}

inline void Factory(bool embeddedReturnedObject, const void* object, const void* createTarget, bool forcedSystem = false, bool d3d11OptIn = false) {
    Guard guard; if (!guard) return;
    const char* branch = forcedSystem ? "forced-system-nodxvk"
        : (d3d11OptIn ? "d3d11-bridge-optin"
        : (embeddedReturnedObject ? "embedded-returned-object" : "system-fallback"));
    WriteLocked("factory-selection branch=%s nodxvk=%u d3d11=%u object=%p",
                branch, forcedSystem ? 1u : 0u, d3d11OptIn ? 1u : 0u, object);
    AddressLocked("IDirect3D9.CreateDevice-before-hook", createTarget);
    AddressLocked("diagnostic-build", reinterpret_cast<const void*>(&Initialize));
}

inline void Parameters(const char* stage, HRESULT result, const D3DPRESENT_PARAMETERS* params, bool returned = true) {
    Guard guard; if (!guard) return;
    char status[32]{};
    if (returned) snprintf(status, sizeof(status), "0x%08lX", static_cast<unsigned long>(result));
    else snprintf(status, sizeof(status), "not-called");
    if (!params) { WriteLocked("%s hr=%s params=null", stage, status); return; }
    WriteLocked("%s hr=%s size=%ux%u windowed=%u format=%u buffers=%u swap=%u interval=0x%X",
                stage, status, params->BackBufferWidth, params->BackBufferHeight,
                static_cast<unsigned>(params->Windowed), static_cast<unsigned>(params->BackBufferFormat),
                params->BackBufferCount, static_cast<unsigned>(params->SwapEffect), params->PresentationInterval);
    WriteLocked("%s extra multisample=%u quality=%lu window=%p depth=%u depth-format=%u flags=0x%lX refresh=%u",
                stage, static_cast<unsigned>(params->MultiSampleType), params->MultiSampleQuality, params->hDeviceWindow,
                static_cast<unsigned>(params->EnableAutoDepthStencil), static_cast<unsigned>(params->AutoDepthStencilFormat),
                params->Flags, params->FullScreen_RefreshRateInHz);
}

// Enables the embedded renderer's own warnings only for an explicit capture.
// Rendering options remain unchanged; each process gets a fresh local directory.
inline bool ConfigureBackendWarnings() {
    Guard guard; if (!guard) return false;
    if (!HasMarkerFile(L"Synaptix\\EngineReference.backendlog")) return false;
    wchar_t path[MAX_PATH]{};
    wchar_t dir[64]{};
    if (swprintf_s(dir, L"Synaptix\\EngineReferenceBackend-%lu-%llu",
                   GetCurrentProcessId(), GetTickCount64()) < 0) return false;
    if (!ResolveExecutableRelativePath(dir, path)) return false;
    if (!CreateDirectoryW(path, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    const bool enabled = SetEnvironmentVariableW(L"DXVK_LOG_LEVEL", L"warn") && SetEnvironmentVariableW(L"DXVK_LOG_PATH", path);
    if (!enabled) { SetEnvironmentVariableW(L"DXVK_LOG_LEVEL", L"none"); SetEnvironmentVariableW(L"DXVK_LOG_PATH", L"none"); }
    WriteLocked("backend-warnings enabled=%u unique-local-directory=1 rendering-options-unchanged=1", enabled ? 1u : 0u);
    return enabled;
}

inline void DeviceTargets(const void* reset, const void* endScene, const void* present = nullptr) {
    Guard guard; if (!guard) return;
    AddressLocked("IDirect3DDevice9.Reset-before-hook", reset);
    AddressLocked("IDirect3DDevice9.EndScene-before-hook", endScene);
    if (present) AddressLocked("IDirect3DDevice9.Present-before-hook", present);
}

inline void LogFormatted(const char* format, ...) {
    Guard guard; if (!guard) return;
    char message[640]{};
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    message[sizeof(message) - 1] = '\0';
    WriteLocked("%s", message);
}

inline void ReleaseGpuTimerSlotsLocked() {
    for (unsigned i = 0; i < kGpuTimerSlots; ++i) {
        if (gpuSlots[i].disjoint) { gpuSlots[i].disjoint->Release(); gpuSlots[i].disjoint = nullptr; }
        if (gpuSlots[i].freq) { gpuSlots[i].freq->Release(); gpuSlots[i].freq = nullptr; }
        if (gpuSlots[i].tStart) { gpuSlots[i].tStart->Release(); gpuSlots[i].tStart = nullptr; }
        if (gpuSlots[i].tEnd) { gpuSlots[i].tEnd->Release(); gpuSlots[i].tEnd = nullptr; }
        gpuSlots[i].active = false;
        gpuSlots[i].pending = false;
        gpuSlots[i].age = 0;
    }
    gpuSlotCursor = 0;
    gpuTimerDevice = nullptr;
    gpuTimerUnsupported = false;
    gpuWindowCount = 0;
}

inline void InvalidateGpuTimerQueries() {
    AcquireSRWLockExclusive(&gpuTimerLock);
    ReleaseGpuTimerSlotsLocked();
    ReleaseSRWLockExclusive(&gpuTimerLock);
}

inline void HarvestGpuTimersLocked() {
    for (unsigned i = 0; i < kGpuTimerSlots; ++i) {
        GpuFrameSlot& s = gpuSlots[i];
        if (!s.pending) continue;
        ++s.age;
        if (!s.disjoint || !s.freq || !s.tStart || !s.tEnd) {
            s.pending = false;
            s.age = 0;
            continue;
        }
        BOOL dj = TRUE;
        UINT64 fq = 0, t0 = 0, t1 = 0;
        const HRESULT h0 = s.disjoint->GetData(&dj, sizeof(dj), 0);
        const HRESULT h1 = s.freq->GetData(&fq, sizeof(fq), 0);
        const HRESULT h2 = s.tStart->GetData(&t0, sizeof(t0), 0);
        const HRESULT h3 = s.tEnd->GetData(&t1, sizeof(t1), 0);
        if (h0 == S_OK && h1 == S_OK && h2 == S_OK && h3 == S_OK) {
            if (!dj && fq > 0 && t1 >= t0) {
                const double ms = static_cast<double>(t1 - t0) * 1000.0 / static_cast<double>(fq);
                if (ms >= 0.0 && ms < 10000.0 && gpuWindowCount < 256) {
                    gpuWindowMs[gpuWindowCount++] = static_cast<float>(ms);
                }
            }
            s.pending = false;
            s.age = 0;
        } else if ((FAILED(h0) && h0 != S_FALSE) || (FAILED(h1) && h1 != S_FALSE) ||
                   (FAILED(h2) && h2 != S_FALSE) || (FAILED(h3) && h3 != S_FALSE) ||
                   s.age > 64) {
            s.pending = false;
            s.age = 0;
        }
    }
}

inline void BeginGpuFrame(IDirect3DDevice9* pDevice) {
    if (!pDevice || !IsCaptureActive()) return;
    bool newlyUnsupported = false;
    AcquireSRWLockExclusive(&gpuTimerLock);
    if (gpuTimerDevice != pDevice) {
        ReleaseGpuTimerSlotsLocked();
        gpuTimerDevice = pDevice;
    }
    if (!gpuTimerUnsupported) {
        GpuFrameSlot& s = gpuSlots[gpuSlotCursor];
        if (!s.disjoint) {
            if (FAILED(pDevice->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &s.disjoint)) ||
                FAILED(pDevice->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &s.freq)) ||
                FAILED(pDevice->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &s.tStart)) ||
                FAILED(pDevice->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &s.tEnd))) {
                ReleaseGpuTimerSlotsLocked();
                gpuTimerDevice = pDevice;
                gpuTimerUnsupported = true;
                newlyUnsupported = true;
            }
        }
        if (!gpuTimerUnsupported) {
            HarvestGpuTimersLocked();
            GpuFrameSlot& cur = gpuSlots[gpuSlotCursor];
            if (!cur.pending && !cur.active && cur.disjoint && cur.tStart) {
                if (SUCCEEDED(cur.disjoint->Issue(D3DISSUE_BEGIN)) &&
                    SUCCEEDED(cur.tStart->Issue(D3DISSUE_END))) {
                    cur.active = true;
                }
            }
        }
    }
    ReleaseSRWLockExclusive(&gpuTimerLock);
    if (newlyUnsupported) {
        LogFormatted("gpu-timer-queries unsupported=1 device=%p", pDevice);
    }
}

inline void EndGpuFrame(IDirect3DDevice9* pDevice) {
    if (!pDevice || !IsCaptureActive()) return;
    AcquireSRWLockExclusive(&gpuTimerLock);
    if (gpuTimerDevice == pDevice && !gpuTimerUnsupported) {
        GpuFrameSlot& s = gpuSlots[gpuSlotCursor];
        if (s.active && s.tEnd && s.freq && s.disjoint) {
            s.tEnd->Issue(D3DISSUE_END);
            s.freq->Issue(D3DISSUE_END);
            s.disjoint->Issue(D3DISSUE_END);
            s.active = false;
            s.pending = true;
            s.age = 0;
            gpuSlotCursor = (gpuSlotCursor + 1u) % kGpuTimerSlots;
        }
    }
    ReleaseSRWLockExclusive(&gpuTimerLock);
}

inline void PeekGpuWindowStats(bool& outHasGpu, float& outMeanMs, float& outP95Ms) {
    outHasGpu = false;
    outMeanMs = 0.0f;
    outP95Ms = 0.0f;
    AcquireSRWLockExclusive(&gpuTimerLock);
    HarvestGpuTimersLocked();
    if (gpuWindowCount > 0) {
        float tmp[256]{};
        const unsigned n = (gpuWindowCount <= 256) ? gpuWindowCount : 256;
        std::memcpy(tmp, gpuWindowMs, n * sizeof(float));
        std::sort(tmp, tmp + n);
        double sum = 0.0;
        for (unsigned i = 0; i < n; ++i) sum += tmp[i];
        outMeanMs = static_cast<float>(sum / static_cast<double>(n));
        const size_t idx95 = static_cast<size_t>(0.95 * static_cast<double>(n - 1));
        outP95Ms = tmp[idx95];
        outHasGpu = true;
    }
    ReleaseSRWLockExclusive(&gpuTimerLock);
}

inline void ClearGpuWindowStats() {
    AcquireSRWLockExclusive(&gpuTimerLock);
    gpuWindowCount = 0;
    ReleaseSRWLockExclusive(&gpuTimerLock);
}

inline ULONGLONG FileTimeTo100Ns(const FILETIME& ft) {
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart;
}

inline void RecordImGuiCycles(uint64_t cycles) {
    imguiWindowCycles += cycles;
}

inline void ObservePresent(IDirect3DDevice9* pDevice, int state, HRESULT result, bool d3d11Active) {
    if (!IsCaptureActive()) return;
    if (!presentFreq.QuadPart) QueryPerformanceFrequency(&presentFreq);
    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    if (!hasTscWindowBaseline) {
        tscWindowStartQpc = nowQpc;
        tscWindowStartCycles = __rdtsc();
        hasTscWindowBaseline = true;
    }
    ++presentTotal;
    if (!hasCpuBaseline) {
        FILETIME ftC{}, ftE{}, ftK{}, ftU{};
        if (GetThreadTimes(GetCurrentThread(), &ftC, &ftE, &ftK, &ftU)) {
            lastCpuTime100ns = FileTimeTo100Ns(ftK) + FileTimeTo100Ns(ftU);
            hasCpuBaseline = true;
        }
    }
    if (presentLastQpc.QuadPart != 0 && presentFreq.QuadPart > 0) {
        const float dtMs = static_cast<float>(nowQpc.QuadPart - presentLastQpc.QuadPart) * 1000.0f /
                           static_cast<float>(presentFreq.QuadPart);
        if (presentWindowCount < 256) presentWindowMs[presentWindowCount++] = dtMs;
        if (dtMs > 33.333f) ++presentStutter33;
        if (dtMs > 50.0f) ++presentStutter50;
    }
    presentLastQpc = nowQpc;
    const ULONGLONG nowTick = GetTickCount64();
    if (!presentLastFlushTick) presentLastFlushTick = nowTick;
    if (!(presentWindowCount >= 256 || (presentWindowCount > 0 && nowTick - presentLastFlushTick >= 2000))) {
        return;
    }

    // Collect lock-free / independent telemetry BEFORE acquiring EngineReference::lock.
    bool hasGpu = false;
    float gpuMeanMs = 0.0f;
    float gpuP95Ms = 0.0f;
    PeekGpuWindowStats(hasGpu, gpuMeanMs, gpuP95Ms);

    double cpuMeanMs = 0.0;
    FILETIME ftC{}, ftE{}, ftK{}, ftU{};
    if (GetThreadTimes(GetCurrentThread(), &ftC, &ftE, &ftK, &ftU)) {
        const ULONGLONG nowCpu = FileTimeTo100Ns(ftK) + FileTimeTo100Ns(ftU);
        if (hasCpuBaseline && nowCpu >= lastCpuTime100ns) {
            cpuMeanMs = static_cast<double>(nowCpu - lastCpuTime100ns) / 10000.0 /
                        static_cast<double>(presentWindowCount);
        }
        lastCpuTime100ns = nowCpu;
        hasCpuBaseline = true;
    }

    PROCESS_MEMORY_COUNTERS pmc{};
    double wsMb = 0.0, commitMb = 0.0;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        wsMb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
        commitMb = static_cast<double>(pmc.PagefileUsage) / (1024.0 * 1024.0);
    }

    bool hasD11 = false;
    Synaptix::Renderer::RendererPerfCounters curD11{};
    Synaptix::Renderer::RendererPerfCounters deltaD11{};
    if (d3d11Active && pDevice && Synaptix::Client::Renderer::QueryBridgePerfCounters(pDevice, curD11)) {
        hasD11 = true;
        if (hasPrevD11Counters) {
            auto subClamp = [](uint64_t a, uint64_t b) -> uint64_t { return (a >= b) ? (a - b) : a; };
            deltaD11.drawCalls = subClamp(curD11.drawCalls, prevD11Counters.drawCalls);
            deltaD11.stretchRectExecuted = subClamp(curD11.stretchRectExecuted, prevD11Counters.stretchRectExecuted);
            deltaD11.stretchRectCoalesced = subClamp(curD11.stretchRectCoalesced, prevD11Counters.stretchRectCoalesced);
            deltaD11.srvSnapshotExecuted = subClamp(curD11.srvSnapshotExecuted, prevD11Counters.srvSnapshotExecuted);
            deltaD11.srvSnapshotCoalesced = subClamp(curD11.srvSnapshotCoalesced, prevD11Counters.srvSnapshotCoalesced);
            deltaD11.shaderCompiles = subClamp(curD11.shaderCompiles, prevD11Counters.shaderCompiles);

            deltaD11.drawDIP = subClamp(curD11.drawDIP, prevD11Counters.drawDIP);
            deltaD11.drawDP = subClamp(curD11.drawDP, prevD11Counters.drawDP);
            deltaD11.drawDPUP = subClamp(curD11.drawDPUP, prevD11Counters.drawDPUP);
            deltaD11.drawDIPUP = subClamp(curD11.drawDIPUP, prevD11Counters.drawDIPUP);
            deltaD11.drawFan = subClamp(curD11.drawFan, prevD11Counters.drawFan);
            deltaD11.drawFF = subClamp(curD11.drawFF, prevD11Counters.drawFF);
            deltaD11.drawProgVs = subClamp(curD11.drawProgVs, prevD11Counters.drawProgVs);
            deltaD11.drawProgPs = subClamp(curD11.drawProgPs, prevD11Counters.drawProgPs);
            deltaD11.dpupBatchedDraws = subClamp(curD11.dpupBatchedDraws, prevD11Counters.dpupBatchedDraws);
            deltaD11.dpupBatchFlushes = subClamp(curD11.dpupBatchFlushes, prevD11Counters.dpupBatchFlushes);

            deltaD11.ffWorldCbMaps = subClamp(curD11.ffWorldCbMaps, prevD11Counters.ffWorldCbMaps);
            deltaD11.ffPassCbMaps = subClamp(curD11.ffPassCbMaps, prevD11Counters.ffPassCbMaps);
            deltaD11.ffPsCbMaps = subClamp(curD11.ffPsCbMaps, prevD11Counters.ffPsCbMaps);
            deltaD11.progVsCbMaps = subClamp(curD11.progVsCbMaps, prevD11Counters.progVsCbMaps);
            deltaD11.progPsCbMaps = subClamp(curD11.progPsCbMaps, prevD11Counters.progPsCbMaps);
            deltaD11.progVsCbBytes = subClamp(curD11.progVsCbBytes, prevD11Counters.progVsCbBytes);
            deltaD11.progPsCbBytes = subClamp(curD11.progPsCbBytes, prevD11Counters.progPsCbBytes);

            deltaD11.dynamicVbDirectMaps = subClamp(curD11.dynamicVbDirectMaps, prevD11Counters.dynamicVbDirectMaps);
            deltaD11.shadowBufferLocks = subClamp(curD11.shadowBufferLocks, prevD11Counters.shadowBufferLocks);
            deltaD11.shadowBufferUnlockBytes = subClamp(curD11.shadowBufferUnlockBytes, prevD11Counters.shadowBufferUnlockBytes);
            deltaD11.scratchVbMaps = subClamp(curD11.scratchVbMaps, prevD11Counters.scratchVbMaps);
            deltaD11.scratchVbDiscards = subClamp(curD11.scratchVbDiscards, prevD11Counters.scratchVbDiscards);
            deltaD11.scratchIbMaps = subClamp(curD11.scratchIbMaps, prevD11Counters.scratchIbMaps);
            deltaD11.scratchIbDiscards = subClamp(curD11.scratchIbDiscards, prevD11Counters.scratchIbDiscards);

            deltaD11.rasterStateChanges = subClamp(curD11.rasterStateChanges, prevD11Counters.rasterStateChanges);
            deltaD11.depthStateChanges = subClamp(curD11.depthStateChanges, prevD11Counters.depthStateChanges);
            deltaD11.blendStateChanges = subClamp(curD11.blendStateChanges, prevD11Counters.blendStateChanges);
            deltaD11.samplerStateChanges = subClamp(curD11.samplerStateChanges, prevD11Counters.samplerStateChanges);
            deltaD11.srvBindChanges = subClamp(curD11.srvBindChanges, prevD11Counters.srvBindChanges);
            deltaD11.shaderBindChanges = subClamp(curD11.shaderBindChanges, prevD11Counters.shaderBindChanges);
            deltaD11.vbBindChanges = subClamp(curD11.vbBindChanges, prevD11Counters.vbBindChanges);
            deltaD11.ibBindChanges = subClamp(curD11.ibBindChanges, prevD11Counters.ibBindChanges);
            deltaD11.rtSwitches = subClamp(curD11.rtSwitches, prevD11Counters.rtSwitches);
            deltaD11.clearCalls = subClamp(curD11.clearCalls, prevD11Counters.clearCalls);

            deltaD11.cpuCyclesDraw = subClamp(curD11.cpuCyclesDraw, prevD11Counters.cpuCyclesDraw);
            deltaD11.cpuCyclesState = subClamp(curD11.cpuCyclesState, prevD11Counters.cpuCyclesState);
            deltaD11.cpuCyclesLock = subClamp(curD11.cpuCyclesLock, prevD11Counters.cpuCyclesLock);
            deltaD11.cpuCyclesCopyClearRt = subClamp(curD11.cpuCyclesCopyClearRt, prevD11Counters.cpuCyclesCopyClearRt);
            deltaD11.cpuCyclesPresent = subClamp(curD11.cpuCyclesPresent, prevD11Counters.cpuCyclesPresent);
            deltaD11.cpuCyclesImGui = subClamp(curD11.cpuCyclesImGui, prevD11Counters.cpuCyclesImGui);
        } else {
            deltaD11 = curD11;
            hasPrevD11Counters = true;
        }
        prevD11Counters = curD11;
    }

    const uint64_t nowTsc = __rdtsc();
    double tscPerMs = 0.0;
    if (hasTscWindowBaseline && presentFreq.QuadPart > 0 && nowQpc.QuadPart > tscWindowStartQpc.QuadPart && nowTsc > tscWindowStartCycles) {
        const double windowWallMs = static_cast<double>(nowQpc.QuadPart - tscWindowStartQpc.QuadPart) * 1000.0 /
                                    static_cast<double>(presentFreq.QuadPart);
        if (windowWallMs > 0.1) {
            tscPerMs = static_cast<double>(nowTsc - tscWindowStartCycles) / windowWallMs;
        }
    }
    tscWindowStartQpc = nowQpc;
    tscWindowStartCycles = nowTsc;
    hasTscWindowBaseline = true;

    bool flushed = false;
    {
        Guard guard;
        if (guard) {
            std::sort(presentWindowMs, presentWindowMs + presentWindowCount);
            double sumMs = 0.0;
            for (unsigned i = 0; i < presentWindowCount; ++i) sumMs += presentWindowMs[i];
            const float meanMs = static_cast<float>(sumMs / presentWindowCount);
            const float fps = (meanMs > 0.001f) ? (1000.0f / meanMs) : 0.0f;
            const auto quantile = [&](double pct) -> float {
                const size_t idx = static_cast<size_t>(pct * static_cast<double>(presentWindowCount - 1));
                return presentWindowMs[idx];
            };
            const ULONGLONG mainDelta = mainCalls - presentLastMainCalls;
            char gpuStr[48]{};
            if (hasGpu) {
                snprintf(gpuStr, sizeof(gpuStr), "gpu=%.2fms gpu-p95=%.2fms", gpuMeanMs, gpuP95Ms);
            } else {
                snprintf(gpuStr, sizeof(gpuStr), "gpu=na gpu-p95=na");
            }
            const double framesD = static_cast<double>(presentWindowCount);
            const auto cyclesToMs = [&](uint64_t c) -> double {
                return (tscPerMs > 0.0) ? (static_cast<double>(c) / tscPerMs / framesD) : 0.0;
            };
            const double imguiHookMs = cyclesToMs((hasD11 && deltaD11.cpuCyclesImGui > 0) ? deltaD11.cpuCyclesImGui : imguiWindowCycles);
            if (hasD11) {
                WriteLocked("present-window state=%d frames=%u total=%llu fps=%.1f mean=%.2fms min=%.2fms p50=%.2fms p95=%.2fms p99=%.2fms max=%.2fms stutter33=%u stutter50=%u endscene-main=%llu hr=0x%08lX cpu=%.2fms %s ws=%.1fMB commit=%.1fMB d11-draws=%llu stretch=%llu/%llu snap=%llu/%llu sh-comp=%llu",
                            state, presentWindowCount, presentTotal, fps, meanMs,
                            presentWindowMs[0], quantile(0.50), quantile(0.95), quantile(0.99),
                            presentWindowMs[presentWindowCount - 1],
                            presentStutter33, presentStutter50, mainDelta, static_cast<unsigned long>(result),
                            cpuMeanMs, gpuStr, wsMb, commitMb,
                            static_cast<unsigned long long>(deltaD11.drawCalls),
                            static_cast<unsigned long long>(deltaD11.stretchRectExecuted),
                            static_cast<unsigned long long>(deltaD11.stretchRectCoalesced),
                            static_cast<unsigned long long>(deltaD11.srvSnapshotExecuted),
                            static_cast<unsigned long long>(deltaD11.srvSnapshotCoalesced),
                            static_cast<unsigned long long>(deltaD11.shaderCompiles));
                const double bridgeDrawMs = cyclesToMs(deltaD11.cpuCyclesDraw);
                const double bridgeStateMs = cyclesToMs(deltaD11.cpuCyclesState);
                const double bridgeLockMs = cyclesToMs(deltaD11.cpuCyclesLock);
                const double bridgeRtCopyMs = cyclesToMs(deltaD11.cpuCyclesCopyClearRt);
                const double bridgePresentMs = cyclesToMs(deltaD11.cpuCyclesPresent);
                const double bridgeTotalMs = bridgeDrawMs + bridgeStateMs + bridgeLockMs + bridgeRtCopyMs + bridgePresentMs;
                const double rfEngineMs = (std::max)(0.0, static_cast<double>(meanMs) - bridgeTotalMs - imguiHookMs);
                const uint64_t progDraws = (std::max)(deltaD11.drawProgVs, deltaD11.drawProgPs);
                const uint64_t stateChg = deltaD11.rasterStateChanges + deltaD11.depthStateChanges +
                                          deltaD11.blendStateChanges + deltaD11.samplerStateChanges;
                WriteLocked("present-perf-detail bridge-draw-ms=%.2f bridge-state-ms=%.2f bridge-lock-ms=%.2f bridge-rt-copy-ms=%.2f bridge-present-ms=%.2f imgui-hook-ms=%.2f rf-engine-ms=%.2f dip=%.1f dp=%.1f dpup=%.1f dipup=%.1f dpup-batched=%.1f ff=%.1f prog=%.1f shadow-locks=%.1f ff-world-cb=%.1f ff-pass-cb=%.1f ff-ps-cb=%.1f prog-vs-cb=%.1f prog-ps-cb=%.1f state-chg=%.1f rt-sw=%.1f",
                            bridgeDrawMs, bridgeStateMs, bridgeLockMs, bridgeRtCopyMs, bridgePresentMs, imguiHookMs, rfEngineMs,
                            static_cast<double>(deltaD11.drawDIP) / framesD,
                            static_cast<double>(deltaD11.drawDP) / framesD,
                            static_cast<double>(deltaD11.drawDPUP) / framesD,
                            static_cast<double>(deltaD11.drawDIPUP) / framesD,
                            static_cast<double>(deltaD11.dpupBatchedDraws) / framesD,
                            static_cast<double>(deltaD11.drawFF) / framesD,
                            static_cast<double>(progDraws) / framesD,
                            static_cast<double>(deltaD11.shadowBufferLocks) / framesD,
                            static_cast<double>(deltaD11.ffWorldCbMaps) / framesD,
                            static_cast<double>(deltaD11.ffPassCbMaps) / framesD,
                            static_cast<double>(deltaD11.ffPsCbMaps) / framesD,
                            static_cast<double>(deltaD11.progVsCbMaps) / framesD,
                            static_cast<double>(deltaD11.progPsCbMaps) / framesD,
                            static_cast<double>(stateChg) / framesD,
                            static_cast<double>(deltaD11.rtSwitches) / framesD);
            } else {
                WriteLocked("present-window state=%d frames=%u total=%llu fps=%.1f mean=%.2fms min=%.2fms p50=%.2fms p95=%.2fms p99=%.2fms max=%.2fms stutter33=%u stutter50=%u endscene-main=%llu hr=0x%08lX cpu=%.2fms %s ws=%.1fMB commit=%.1fMB",
                            state, presentWindowCount, presentTotal, fps, meanMs,
                            presentWindowMs[0], quantile(0.50), quantile(0.95), quantile(0.99),
                            presentWindowMs[presentWindowCount - 1],
                            presentStutter33, presentStutter50, mainDelta, static_cast<unsigned long>(result),
                            cpuMeanMs, gpuStr, wsMb, commitMb);
                const double rfEngineMs = (std::max)(0.0, static_cast<double>(meanMs) - imguiHookMs);
                WriteLocked("present-perf-detail imgui-hook-ms=%.2f rf-engine-ms=%.2f",
                            imguiHookMs, rfEngineMs);
            }
            {
                NativeFix::WarRenderOptimizer::RfPhaseCounters curRf{};
                NativeFix::WarRenderOptimizer::QueryPhaseCounters(curRf);
                NativeFix::WarRenderOptimizer::RfPhaseCounters deltaRf{};
                auto subRf = [](uint64_t a, uint64_t b) -> uint64_t { return (a >= b) ? (a - b) : a; };
                if (hasPrevRfCounters) {
                    deltaRf.rfFrameTotalCycles = subRf(curRf.rfFrameTotalCycles, prevRfCounters.rfFrameTotalCycles);
                    deltaRf.netCycles = subRf(curRf.netCycles, prevRfCounters.netCycles);
                    deltaRf.moveCycles = subRf(curRf.moveCycles, prevRfCounters.moveCycles);
                    deltaRf.visCycles = subRf(curRf.visCycles, prevRfCounters.visCycles);
                    deltaRf.animCycles = subRf(curRf.animCycles, prevRfCounters.animCycles);
                    deltaRf.effUpdCycles = subRf(curRf.effUpdCycles, prevRfCounters.effUpdCycles);
                    deltaRf.mapDrawCycles = subRf(curRf.mapDrawCycles, prevRfCounters.mapDrawCycles);
                    deltaRf.actDrawCycles = subRf(curRf.actDrawCycles, prevRfCounters.actDrawCycles);
                    deltaRf.defOpCycles = subRf(curRf.defOpCycles, prevRfCounters.defOpCycles);
                    deltaRf.defAlCycles = subRf(curRf.defAlCycles, prevRfCounters.defAlCycles);
                    deltaRf.effDraw1Cycles = subRf(curRf.effDraw1Cycles, prevRfCounters.effDraw1Cycles);
                    deltaRf.effDraw2Cycles = subRf(curRf.effDraw2Cycles, prevRfCounters.effDraw2Cycles);
                    deltaRf.platesCycles = subRf(curRf.platesCycles, prevRfCounters.platesCycles);
                    deltaRf.plates1Cycles = subRf(curRf.plates1Cycles, prevRfCounters.plates1Cycles);
                    deltaRf.plates2Cycles = subRf(curRf.plates2Cycles, prevRfCounters.plates2Cycles);
                    deltaRf.uiAllCycles = subRf(curRf.uiAllCycles, prevRfCounters.uiAllCycles);
                    deltaRf.bonesCycles = subRf(curRf.bonesCycles, prevRfCounters.bonesCycles);
                    deltaRf.boneUpCycles = subRf(curRf.boneUpCycles, prevRfCounters.boneUpCycles);
                    deltaRf.partDrawCycles = subRf(curRf.partDrawCycles, prevRfCounters.partDrawCycles);
                    deltaRf.actorsSeen = subRf(curRf.actorsSeen, prevRfCounters.actorsSeen);
                    deltaRf.actorsRendered = subRf(curRf.actorsRendered, prevRfCounters.actorsRendered);
                    deltaRf.boneEvalRun = subRf(curRf.boneEvalRun, prevRfCounters.boneEvalRun);
                    deltaRf.boneEvalSkip = subRf(curRf.boneEvalSkip, prevRfCounters.boneEvalSkip);
                    deltaRf.boneUpCalls = subRf(curRf.boneUpCalls, prevRfCounters.boneUpCalls);
                    deltaRf.partDrawCalls = subRf(curRf.partDrawCalls, prevRfCounters.partDrawCalls);
                    deltaRf.skillEffCalls = subRf(curRf.skillEffCalls, prevRfCounters.skillEffCalls);
                    deltaRf.matCycles = subRf(curRf.matCycles, prevRfCounters.matCycles);
                    deltaRf.boneCopyCycles = subRf(curRf.boneCopyCycles, prevRfCounters.boneCopyCycles);
                    deltaRf.playerProcAnimCycles = subRf(curRf.playerProcAnimCycles, prevRfCounters.playerProcAnimCycles);
                    deltaRf.playerPreAnimCycles = subRf(curRf.playerPreAnimCycles, prevRfCounters.playerPreAnimCycles);
                    deltaRf.meshDrawCycles = subRf(curRf.meshDrawCycles, prevRfCounters.meshDrawCycles);
                    deltaRf.glowQueueCycles = subRf(curRf.glowQueueCycles, prevRfCounters.glowQueueCycles);
                    deltaRf.effSlotUpdCycles = subRf(curRf.effSlotUpdCycles, prevRfCounters.effSlotUpdCycles);
                    deltaRf.effProjUpdCycles = subRf(curRf.effProjUpdCycles, prevRfCounters.effProjUpdCycles);
                    deltaRf.targetUiCycles = subRf(curRf.targetUiCycles, prevRfCounters.targetUiCycles);
                    deltaRf.matCacheHit = subRf(curRf.matCacheHit, prevRfCounters.matCacheHit);
                    deltaRf.matCacheMiss = subRf(curRf.matCacheMiss, prevRfCounters.matCacheMiss);
                    deltaRf.mat9122Dedup = subRf(curRf.mat9122Dedup, prevRfCounters.mat9122Dedup);
                    deltaRf.playerAnimSkip = subRf(curRf.playerAnimSkip, prevRfCounters.playerAnimSkip);
                    deltaRf.glowQueueCalls = subRf(curRf.glowQueueCalls, prevRfCounters.glowQueueCalls);
                    deltaRf.findActorCalls = subRf(curRf.findActorCalls, prevRfCounters.findActorCalls);
                    deltaRf.findActorHits = subRf(curRf.findActorHits, prevRfCounters.findActorHits);
                    deltaRf.effEvtSkip = subRf(curRf.effEvtSkip, prevRfCounters.effEvtSkip);
                    deltaRf.pass2Skip = subRf(curRf.pass2Skip, prevRfCounters.pass2Skip);
                    deltaRf.losSkip = subRf(curRf.losSkip, prevRfCounters.losSkip);
                    deltaRf.platesDrawn = subRf(curRf.platesDrawn, prevRfCounters.platesDrawn);
                    deltaRf.visSkip = subRf(curRf.visSkip, prevRfCounters.visSkip);
                    deltaRf.animFullSkip = subRf(curRf.animFullSkip, prevRfCounters.animFullSkip);
                    deltaRf.safeReadQueries = subRf(curRf.safeReadQueries, prevRfCounters.safeReadQueries);
                    deltaRf.safeReadEvictions = subRf(curRf.safeReadEvictions, prevRfCounters.safeReadEvictions);
                } else {
                    deltaRf = curRf;
                    hasPrevRfCounters = true;
                }
                prevRfCounters = curRf;
                WriteLocked("rf-phase-detail rf-tot=%.2f net=%.2f move=%.2f vis=%.2f anim=%.2f eff-upd=%.2f map=%.2f act=%.2f def-op=%.2f def-al=%.2f eff1=%.2f eff2=%.2f plates=%.2f ui=%.2f bones=%.2f bone-up=%.2f part=%.2f actors=%.1f vis-act=%.1f bone-eval=%.1f/%.1f bone-up-n=%.1f part-n=%.1f skill-n=%.1f",
                            cyclesToMs(deltaRf.rfFrameTotalCycles),
                            cyclesToMs(deltaRf.netCycles),
                            cyclesToMs(deltaRf.moveCycles),
                            cyclesToMs(deltaRf.visCycles),
                            cyclesToMs(deltaRf.animCycles),
                            cyclesToMs(deltaRf.effUpdCycles),
                            cyclesToMs(deltaRf.mapDrawCycles),
                            cyclesToMs(deltaRf.actDrawCycles),
                            cyclesToMs(deltaRf.defOpCycles),
                            cyclesToMs(deltaRf.defAlCycles),
                            cyclesToMs(deltaRf.effDraw1Cycles),
                            cyclesToMs(deltaRf.effDraw2Cycles),
                            cyclesToMs(deltaRf.platesCycles),
                            cyclesToMs(deltaRf.uiAllCycles),
                            cyclesToMs(deltaRf.bonesCycles),
                            cyclesToMs(deltaRf.boneUpCycles),
                            cyclesToMs(deltaRf.partDrawCycles),
                            static_cast<double>(deltaRf.actorsSeen) / framesD,
                            static_cast<double>(deltaRf.actorsRendered) / framesD,
                            static_cast<double>(deltaRf.boneEvalRun) / framesD,
                            static_cast<double>(deltaRf.boneEvalSkip) / framesD,
                            static_cast<double>(deltaRf.boneUpCalls) / framesD,
                            static_cast<double>(deltaRf.partDrawCalls) / framesD,
                            static_cast<double>(deltaRf.skillEffCalls) / framesD);
                WriteLocked("rf-sub-detail mat=%.2f mat-hm=%.1f/%.1f mat-dedup=%.1f bcopy=%.2f p-anim=%.2f p-skip=%.1f pre-an=%.2f m-draw=%.2f g-q=%.2f g-q-n=%.1f e-eff=%.2f e-prj=%.2f t-ui=%.2f find=%.1f/%.1f eff-sk=%.1f pl1=%.2f pl2=%.2f p2-sk=%.1f los-sk=%.1f pl-n=%.1f v-sk=%.1f a-sk=%.1f sc=%.2f sr-q=%.1f sr-e=%.1f",
                            cyclesToMs(deltaRf.matCycles),
                            static_cast<double>(deltaRf.matCacheHit) / framesD,
                            static_cast<double>(deltaRf.matCacheMiss) / framesD,
                            static_cast<double>(deltaRf.mat9122Dedup) / framesD,
                            cyclesToMs(deltaRf.boneCopyCycles),
                            cyclesToMs(deltaRf.playerProcAnimCycles),
                            static_cast<double>(deltaRf.playerAnimSkip) / framesD,
                            cyclesToMs(deltaRf.playerPreAnimCycles),
                            cyclesToMs(deltaRf.meshDrawCycles),
                            cyclesToMs(deltaRf.glowQueueCycles),
                            static_cast<double>(deltaRf.glowQueueCalls) / framesD,
                            cyclesToMs(deltaRf.effSlotUpdCycles),
                            cyclesToMs(deltaRf.effProjUpdCycles),
                            cyclesToMs(deltaRf.targetUiCycles),
                            static_cast<double>(deltaRf.findActorHits) / framesD,
                            static_cast<double>(deltaRf.findActorCalls) / framesD,
                            static_cast<double>(deltaRf.effEvtSkip) / framesD,
                            cyclesToMs(deltaRf.plates1Cycles),
                            cyclesToMs(deltaRf.plates2Cycles),
                            static_cast<double>(deltaRf.pass2Skip) / framesD,
                            static_cast<double>(deltaRf.losSkip) / framesD,
                            static_cast<double>(deltaRf.platesDrawn) / framesD,
                            static_cast<double>(deltaRf.visSkip) / framesD,
                            static_cast<double>(deltaRf.animFullSkip) / framesD,
                            static_cast<double>(NativeFix::WarRenderOptimizer::GetRecommendedSceneRenderScale()),
                            static_cast<double>(deltaRf.safeReadQueries) / framesD,
                            static_cast<double>(deltaRf.safeReadEvictions) / framesD);
            }
            presentLastMainCalls = mainCalls;
            presentWindowCount = 0;
            presentStutter33 = 0;
            presentStutter50 = 0;
            presentLastFlushTick = nowTick;
            imguiWindowCycles = 0;
            flushed = true;
        }
    }
    if (flushed) {
        ClearGpuWindowStats();
    }
}

inline void EndScene(bool isMain, bool known, unsigned width, unsigned height, int state, HRESULT result) {
    Guard guard; if (!guard) return;
    ++total;
    if (!known) ++unknownCalls; else if (isMain) ++mainCalls; else ++offscreenCalls;
    if (FAILED(result)) ++failures;
    const ULONGLONG now = GetTickCount64();
    const bool changed = isMain && (state != lastState || width != lastWidth || height != lastHeight);
    if (changed || now - lastReport >= 2000) {
        if (isMain) { lastState = state; lastWidth = width; lastHeight = height; }
        lastReport = now;
        WriteLocked("endscene-sample state=%d observed-size=%ux%u target-known=%u total=%llu main=%llu offscreen=%llu unknown=%llu failures=%llu skipped-observers=%ld last-hr=0x%08lX",
                    lastState, lastWidth, lastHeight, known ? 1u : 0u, total, mainCalls, offscreenCalls,
                    unknownCalls, failures, InterlockedCompareExchange(&skipped, 0, 0), static_cast<unsigned long>(result));
    }
}

inline void WindowMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    const char* label = nullptr;
    switch (message) {
    case WM_ACTIVATEAPP: label = "activate-app"; break;
    case WM_SETFOCUS: label = "set-focus"; break;
    case WM_KILLFOCUS: label = "kill-focus"; break;
    case WM_SIZE: label = "size"; break;
    case WM_ENTERSIZEMOVE: label = "enter-size-move"; break;
    case WM_EXITSIZEMOVE: label = "exit-size-move"; break;
    case WM_CLOSE: label = "close-message"; break;
    case WM_DESTROY: label = "destroy-message"; break;
    default: return;
    }
    Guard guard; if (!guard) return;
    if (message == WM_SIZE)
        WriteLocked("window-message kind=%s type=%llu client-size=%ux%u", label,
                    static_cast<ULONGLONG>(wParam), LOWORD(lParam), HIWORD(lParam));
    else if (message == WM_ACTIVATEAPP)
        WriteLocked("window-message kind=%s active=%u", label, wParam ? 1u : 0u);
    else WriteLocked("window-message kind=%s", label);
}

// Explicit diagnostic-only window style. A real user edge drag must still reach
// the native WM_EXITSIZEMOVE path; this function never calls Reset or sends it.
inline bool EnableManualResize(HWND window, bool windowed, bool enabled) {
    if (!windowed || !IsWindow(window)) {
        return false;
    }
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    if (static_cast<bool>(style & WS_THICKFRAME) == enabled) return true;
    RECT client{}, outer{};
    if (!GetClientRect(window, &client) || !GetWindowRect(window, &outer)) return false;
    RECT adjusted = client;
    const LONG_PTR desired = enabled ? (style | WS_THICKFRAME) : (style & ~static_cast<LONG_PTR>(WS_THICKFRAME | WS_MAXIMIZEBOX));
    if (!AdjustWindowRectEx(&adjusted, static_cast<DWORD>(desired), GetMenu(window) != nullptr,
                            static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE)))) return false;
    SetLastError(0);
    if (!SetWindowLongPtrW(window, GWL_STYLE, desired) && GetLastError()) return false;
    const bool positioned = SetWindowPos(window, nullptr, outer.left, outer.top,
        adjusted.right - adjusted.left, adjusted.bottom - adjusted.top,
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) != FALSE;
    RECT after{};
    const bool preserved = positioned && GetClientRect(window, &after) &&
        after.right - after.left == client.right - client.left && after.bottom - after.top == client.bottom - client.top;
    if (!preserved) {
        SetWindowLongPtrW(window, GWL_STYLE, style);
        SetWindowPos(window, nullptr, outer.left, outer.top, outer.right - outer.left, outer.bottom - outer.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    { Guard guard; if (guard) WriteLocked("resize-config enabled=%u applied=%u size=%ldx%ld", enabled ? 1u : 0u, preserved ? 1u : 0u, client.right - client.left, client.bottom - client.top); }
    return preserved;
}
} // namespace Diagnostics::EngineReference
