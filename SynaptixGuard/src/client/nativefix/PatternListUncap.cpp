#include "nativefix/PatternListUncap.h"
#include "MinHook.h"
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace NativeFix {
namespace PatternListUncap {

static constexpr uint32_t LEGACY_MAX_PATTERNS = 2100;  // 0x834
static constexpr uint32_t MAX_PATTERNS = 16384;        // 0x4000
static constexpr size_t PATTERN_STRIDE = 9;

static constexpr uintptr_t IMAGE_BASE_DEFAULT = 0x00400000;
static constexpr uintptr_t VA_LEGACY_FLAGS    = 0x02945440;
static constexpr uintptr_t VA_LEGACY_ENTRIES  = 0x02947510;
static constexpr uintptr_t RVA_INSERT_PATTERN = 0x0090CFF0 - IMAGE_BASE_DEFAULT;
static constexpr uintptr_t RVA_LOAD_PATTERNS  = 0x0090DC80 - IMAGE_BASE_DEFAULT;
static constexpr uintptr_t RVA_LOAD_CAP_IMM   = 0x0090DD09 - IMAGE_BASE_DEFAULT; // 81 FE 34 08 00 00 7C 9F
static constexpr uintptr_t RVA_CHECK_REF      = 0x00910079 - IMAGE_BASE_DEFAULT; // 83 3C 95 10 75 94 02 00
static constexpr uintptr_t RVA_BIND_REF       = 0x009122E2 - IMAGE_BASE_DEFAULT; // 8D 04 85 10 75 94 02

static uint32_t s_patternEntries[MAX_PATTERNS * PATTERN_STRIDE] = {};

using FnInsertPattern = uint32_t(__thiscall *)(void *thisPtr, unsigned int id, const uint32_t *row);
using FnLoadPatterns  = void *(__thiscall *)(void *thisPtr, const char *fileName);
static FnInsertPattern s_origInsertPattern = nullptr;

static uint32_t __fastcall HkInsertPattern(void *thisPtr, void * /*edx*/, unsigned int id, const uint32_t *row) {
    if (!row) {
        return 0;
    }
    if (id < MAX_PATTERNS) {
        std::memcpy(&s_patternEntries[id * PATTERN_STRIDE], row, PATTERN_STRIDE * sizeof(uint32_t));
    }
    if (id < LEGACY_MAX_PATTERNS && s_origInsertPattern) {
        return s_origInsertPattern(thisPtr, id, row);
    }
    return row[8];
}

static bool PatchBytes(uintptr_t addr, const void *data, size_t size) {
    DWORD oldProtect = 0;
    if (!VirtualProtect(reinterpret_cast<LPVOID>(addr), size, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    std::memcpy(reinterpret_cast<void *>(addr), data, size);
    VirtualProtect(reinterpret_cast<LPVOID>(addr), size, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), size);
    return true;
}

void Init() {
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    if (!base) {
        return;
    }

    const uintptr_t insertAddr  = base + RVA_INSERT_PATTERN;
    const uintptr_t loadCapAddr = base + RVA_LOAD_CAP_IMM;
    const uintptr_t checkRefAddr = base + RVA_CHECK_REF;
    const uintptr_t bindRefAddr  = base + RVA_BIND_REF;

    const uint8_t *capBytes   = reinterpret_cast<const uint8_t *>(loadCapAddr);
    const uint8_t *checkBytes = reinterpret_cast<const uint8_t *>(checkRefAddr);
    const uint8_t *bindBytes  = reinterpret_cast<const uint8_t *>(bindRefAddr);

    // 1. Validate exact instruction signatures before patching.
    const bool validCap =
        capBytes[0] == 0x81 && capBytes[1] == 0xFE &&
        *reinterpret_cast<const uint32_t *>(capBytes + 2) == LEGACY_MAX_PATTERNS &&
        capBytes[6] == 0x7C && capBytes[7] == 0x9F;
    const bool validCheck =
        checkBytes[0] == 0x83 && checkBytes[1] == 0x3C && checkBytes[2] == 0x95 &&
        *reinterpret_cast<const uint32_t *>(checkBytes + 3) == VA_LEGACY_ENTRIES &&
        checkBytes[7] == 0x00;
    const bool validBind =
        bindBytes[0] == 0x8D && bindBytes[1] == 0x04 && bindBytes[2] == 0x85 &&
        *reinterpret_cast<const uint32_t *>(bindBytes + 3) == VA_LEGACY_ENTRIES;

    if (!validCap || !validCheck || !validBind) {
        return;
    }

    // 2. Hook sub_90CFF0 first so all subsequent loads mirror into s_patternEntries.
    if (MH_CreateHook(reinterpret_cast<LPVOID>(insertAddr),
                      reinterpret_cast<LPVOID>(HkInsertPattern),
                      reinterpret_cast<LPVOID *>(&s_origInsertPattern)) != MH_OK ||
        MH_EnableHook(reinterpret_cast<LPVOID>(insertAddr)) != MH_OK) {
        return;
    }

    // 3. Copy any <2100 patterns that may already be populated in legacy storage.
    std::memcpy(s_patternEntries,
                reinterpret_cast<const void *>(VA_LEGACY_ENTRIES),
                LEGACY_MAX_PATTERNS * PATTERN_STRIDE * sizeof(uint32_t));

    // 4. Patch loop limit (2100 -> 16384) and redirect both table readers to s_patternEntries.
    const uint32_t newCap = MAX_PATTERNS;
    const uint32_t entriesAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s_patternEntries));

    if (!PatchBytes(loadCapAddr + 2, &newCap, sizeof(newCap)) ||
        !PatchBytes(checkRefAddr + 3, &entriesAddr, sizeof(entriesAddr)) ||
        !PatchBytes(bindRefAddr + 3, &entriesAddr, sizeof(entriesAddr))) {
        return;
    }

    // 5. Defensive reload if PatternList.txt was already loaded before this thread ran.
    if (*reinterpret_cast<const uint32_t *>(VA_LEGACY_FLAGS + sizeof(uint32_t)) != 0) {
        auto loadPatterns = reinterpret_cast<FnLoadPatterns>(base + RVA_LOAD_PATTERNS);
        loadPatterns(reinterpret_cast<void *>(VA_LEGACY_FLAGS), ".\\CHEF\\PatternList.txt");
    }
}

} // namespace PatternListUncap
} // namespace NativeFix
