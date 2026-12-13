#include "nativefix/CloakTooltipType.h"
#include "MinHook.h"
#include <windows.h>
#include <cstdint>

namespace NativeFix {
namespace CloakTooltipType {
namespace {

constexpr uintptr_t kExeDefaultBase = 0x00400000u;
constexpr uintptr_t kRvaGetEquipTypeStr = 0x005DEA70u - kExeDefaultBase;

using tGetEquipTypeStr = const char *(__thiscall *)(void *thisPtr,
                                                    unsigned char subtype);

tGetEquipTypeStr oGetEquipTypeStr = nullptr;

const char *__fastcall HkGetEquipTypeStr(void *thisPtr, void * /*edx*/,
                                         unsigned char subtype) {
  if (subtype == 6) {
    return "Cloak";
  }
  return oGetEquipTypeStr ? oGetEquipTypeStr(thisPtr, subtype) : "";
}

} // namespace

void Init() {
  const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
  if (!base) {
    return;
  }

  LPVOID target = reinterpret_cast<LPVOID>(base + kRvaGetEquipTypeStr);
  if (MH_CreateHook(target, reinterpret_cast<LPVOID>(&HkGetEquipTypeStr),
                    reinterpret_cast<LPVOID *>(&oGetEquipTypeStr)) == MH_OK) {
    MH_EnableHook(target);
  }
}

} // namespace CloakTooltipType
} // namespace NativeFix
