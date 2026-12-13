#pragma once

#include "mods/ItemFormat455Codec.h"
#include <cstdint>

namespace Mods {
namespace ItemFormat455Bridge {

// Installs early hooks on CEDF::Open/Clear and CItemDataMgr lookup functions
// before RF_Online.bin decrypts Item.edf / NDItem.edf / ItemCombine.edf.
void InstallEarly();

// Thread-safe accessors for ModMountSystem and client item inspection.
bool Has455Mounts();
uint32_t NativeCloakCount();
bool IsMountByCodeOrIndex(uint32_t clcode, uint32_t itemIdx);
bool TryGetMountByAssignedCloakIndex(uint32_t cloakIdx,
                                     Item455Codec::MountItemEntry &outEntry);
bool TryGetMountByClCode(uint32_t clcode,
                         Item455Codec::MountItemEntry &outEntry);
std::vector<Item455Codec::MountItemEntry> CopyAllMounts();

} // namespace ItemFormat455Bridge
} // namespace Mods
