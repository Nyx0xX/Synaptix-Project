#include "mods/BuffExtension.h"
#include "core/Logger.h"
#include <cstring>
#include <windows.h>

namespace Mods {
namespace {

// Verified against RF_Online_415.bin, RF_Online_Synaptix.bin, and prebuilt/client/RF_Online.bin
// (ImageBase = 0x00400000, .text VA = 0x00401000, raw = 0x400):
//   sub_447260 (CSFCont ctor):
//     0x004472D3 (RVA 0x0472D3, raw 0x466D3): C6 40 1E 08  mov byte ptr [eax+1Eh], 8
//     0x004472D6 (RVA 0x0472D6, raw 0x466D6): immediate byte 0x08
//   dword_27BB9A0 (RVA 0x23BB9A0): CMyCharacter* local player singleton (must be 0 when patching)
constexpr uintptr_t kRvaCapInstruction = 0x000472D3;
constexpr uintptr_t kRvaCapImmediate   = 0x000472D6;
constexpr uintptr_t kRvaLocalPlayerPtr = 0x023BB9A0;

// POD SEH helper (isolated from C++ unwinding to avoid MSVC C2712).
bool ReadMemoryGuarded(uintptr_t addr, void* dst, size_t len) {
    __try {
        memcpy(dst, reinterpret_cast<const void*>(addr), len);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteSingleByteGuarded(uintptr_t addr, uint8_t value, uint8_t& outReadback) {
    outReadback = 0;
    DWORD oldProtect = 0;
    if (!VirtualProtect(reinterpret_cast<LPVOID>(addr), 1, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    bool wrote = false;
    __try {
        *reinterpret_cast<volatile uint8_t*>(addr) = value;
        outReadback = *reinterpret_cast<const volatile uint8_t*>(addr);
        wrote = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        wrote = false;
    }
    DWORD ignored = 0;
    VirtualProtect(reinterpret_cast<LPVOID>(addr), 1, oldProtect, &ignored);
    if (wrote) {
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), 1);
    }
    return wrote && outReadback == value;
}

} // namespace

ModBuffExtension& ModBuffExtension::Get() {
    static ModBuffExtension instance;
    return instance;
}

ModBuffExtension::ModBuffExtension() {
    // Fail-closed: remain disabled until server ClientConfigReply (701) enables
    // BuffExtension AND BuffExtensionConfigReply (1701) delivers a valid capacity > 8.
    m_bEnabled = false;
}

void ModBuffExtension::OnPacket(unsigned short opcode, const char* data, int size) {
    if (opcode != BuffExtensionProtocol::OpcodeConfigReply) {
        return;
    }

    BuffExtensionProtocol::ConfigReply reply{};
    if (!BuffExtensionProtocol::ParseConfigReply(data, size, reply)) {
        Core::Log("[BuffExtension] Invalid config reply (opcode=%u size=%d) — staying at vanilla 8 slots.",
                  static_cast<unsigned int>(opcode), size);
        return;
    }

    m_serverHelpMax  = reply.maxHelpSlots;
    m_serverDmgMax   = reply.maxDmgSlots;
    m_targetCapacity = BuffExtensionProtocol::ComputeClientCapacity(reply.maxHelpSlots, reply.maxDmgSlots);
    m_configReceived = true;

    if (IsEnabled() && m_targetCapacity > BuffExtensionProtocol::NativeSlotCount && !m_patchApplied) {
        TryApplyCapacityPatch(m_targetCapacity);
    }
}

void ModBuffExtension::Init() {
    if (!IsEnabled()) {
        Core::Log("[BuffExtension] Disabled by server/license configuration — keeping vanilla 8 slots.");
        return;
    }
    if (!m_configReceived) {
        Core::Log("[BuffExtension] No server config reply (1701) received — fail-closed at vanilla 8 slots.");
        return;
    }
    if (m_targetCapacity <= BuffExtensionProtocol::NativeSlotCount) {
        Core::Log("[BuffExtension] Server configured vanilla capacity (%u/%u) — no client patch needed.",
                  static_cast<unsigned int>(m_serverHelpMax),
                  static_cast<unsigned int>(m_serverDmgMax));
        return;
    }
    if (!m_patchApplied) {
        TryApplyCapacityPatch(m_targetCapacity);
    }
}

void ModBuffExtension::Shutdown() {
    // Patch is intentionally permanent for process lifetime once applied so existing
    // CCharacter / CGUISkillForceQueue heap allocations stay consistent with this[30].
}

bool ModBuffExtension::TryApplyCapacityPatch(uint8_t capacity) {
    if (m_patchApplied) {
        return true;
    }

    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) {
        Core::Log("[BuffExtension] GetModuleHandleW(nullptr) failed — skipping patch.");
        return false;
    }

    uint32_t localPlayer = 0;
    if (!ReadMemoryGuarded(base + kRvaLocalPlayerPtr, &localPlayer, sizeof(localPlayer))) {
        Core::Log("[BuffExtension] Could not read local player pointer at 0x%08X — skipping patch.",
                  static_cast<unsigned int>(base + kRvaLocalPlayerPtr));
        return false;
    }

    uint8_t insnBytes[4] = {};
    if (!ReadMemoryGuarded(base + kRvaCapInstruction, insnBytes, sizeof(insnBytes))) {
        Core::Log("[BuffExtension] Could not read capacity instruction at 0x%08X — skipping patch.",
                  static_cast<unsigned int>(base + kRvaCapInstruction));
        return false;
    }

    using BuffExtensionClientDetail::PatchGuardResult;
    const PatchGuardResult guard = BuffExtensionClientDetail::ValidatePatchSite(
        insnBytes, static_cast<uintptr_t>(localPlayer), capacity, m_patchApplied);

    if (guard != PatchGuardResult::Ok) {
        switch (guard) {
        case PatchGuardResult::PlayerAlreadyConstructed:
            Core::Log("[BuffExtension] Aborted patch: CPlayer (0x%08X) already constructed — unsafe to resize CSFCont/CGUISkillForceQueue.",
                      static_cast<unsigned int>(localPlayer));
            break;
        case PatchGuardResult::SignatureMismatch:
            Core::Log("[BuffExtension] Signature mismatch at 0x%08X (%02X %02X %02X %02X != C6 40 1E 08) — skipping patch.",
                      static_cast<unsigned int>(base + kRvaCapInstruction),
                      insnBytes[0], insnBytes[1], insnBytes[2], insnBytes[3]);
            break;
        case PatchGuardResult::InvalidCapacity:
            Core::Log("[BuffExtension] Refused invalid capacity %u (valid: 9..16).",
                      static_cast<unsigned int>(capacity));
            break;
        default:
            break;
        }
        return false;
    }

    uint8_t readback = 0;
    if (!WriteSingleByteGuarded(base + kRvaCapImmediate, capacity, readback)) {
        Core::Log("[BuffExtension] Failed to patch capacity immediate at 0x%08X (err=%lu).",
                  static_cast<unsigned int>(base + kRvaCapImmediate), GetLastError());
        return false;
    }

    m_patchApplied    = true;
    m_appliedCapacity = capacity;
    Core::Log("[BuffExtension] Patched client CSFCont capacity 8 -> %u (help=%u, dmg=%u) at 0x%08X.",
              static_cast<unsigned int>(capacity),
              static_cast<unsigned int>(m_serverHelpMax),
              static_cast<unsigned int>(m_serverDmgMax),
              static_cast<unsigned int>(base + kRvaCapImmediate));
    return true;
}

} // namespace Mods
