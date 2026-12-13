#pragma once
#include <cstdint>

namespace MountSystem {
bool InstallPersistence();
void UninstallPersistence();
bool CanTransfer(uint32_t serial);
bool NeedsSave(uint32_t serial);
bool WaitForSave(uint32_t serial);
void RejectSave(uint32_t serial);
bool GetLoadedItem(uint32_t serial, char (&item)[50], bool& equipped);
void SetEquippedItem(uint32_t serial, const char* item);
}
