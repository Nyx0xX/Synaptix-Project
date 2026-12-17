#include "core/Extension.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/LicenseManager.h"
#include "protocol/ModNames.h"

// Extension and mod headers
#include "mods/AutoLoot.h"
#include "mods/UpgradeRateAndProtection.h"
#include "mods/MoneyLimit.h"
#include "mods/RightClickBuff.h"
#include "mods/MaxStackSize.h"
#include "mods/StatUncap.h"
#include "mods/ItemLock.h"
#include "mods/WarSimulationBots.h"
#include "mods/BuffExtension.h"
#include "mods/NpcBuffer.h"
#include "mods/ItemCollection.h"
#include "mods/AuctionHouse.h"
#include "mods/PartySizeExpansion.h"
#include "mods/AutoReconnect.h"
#include "nativefix/DQSPerformance.h"
#include "nativefix/LogBypass.h"
#include "mods/ClassEvolution.h"
#include "nativefix/MapCollisionLimit.h"
#include "nativefix/MapLimit.h"
#include "nativefix/SkillTableLimit.h"
#include "nativefix/ZoneEngine.h"

// =========================================================
// EXTENSION CONTROL CENTER (LICENSE-GATED)
// =========================================================
void SynaptixExtension::InstallAll() {
  if (!Synaptix::LicenseManager::IsLicensed()) {
    SynaptixLog("[Extension] License inactive — skipping all server extensions "
                "(fail-closed).");
    return;
  }

  bool isDev = SynaptixCore::IsDebugMode();
  uintptr_t baseAddr = (uintptr_t)GetModuleHandle(NULL);

  auto isEntitled = [isDev](const char *modName) -> bool {
    if (Synaptix::LicenseManager::IsModAllowed(modName)) {
      return true;
    }
    if (isDev) {
      char buf[192] = {};
      snprintf(buf, sizeof(buf),
               "[Extension] Skipping '%s' (not entitled by active license).",
               modName);
      SynaptixLog(buf);
    }
    return false;
  };

  if (isDev) {
    SynaptixLog("==================================================");
    SynaptixLog("[Extension] Loading System Extensions...");
  }

  // 1. System Extensions (Core Stability NativeFixes + Entitled Modules)
  std::vector<ISynaptixExtension *> modules;
  modules.push_back(new Opt_DQSPerformance());
  modules.push_back(new Opt_LogBypass());
  modules.push_back(new Twk_Map());
  modules.push_back(new Twk_MapLimit());
  if (isEntitled(ModNames::ClassEvolution)) {
    modules.push_back(new Twk_Class());
  }
  modules.push_back(new Twk_SkillLimit());
  if (isEntitled(ModNames::ZoneEngine)) {
    modules.push_back(new ZoneEngine());
  }

  // 2. Mod Extensions (Synaptix Specific Mods — per-mod license gated)
  if (Synaptix::LicenseManager::IsModAllowed(ModNames::PlayerMoneyLimit) ||
      Synaptix::LicenseManager::IsModAllowed(ModNames::BankMoneyLimit) ||
      Synaptix::LicenseManager::IsModAllowed("MoneyLimit")) {
    SynaptixMoneyLimit::Install();
  } else if (isDev) {
    SynaptixLog("[Extension] Skipping 'MoneyLimit' (not entitled by active license).");
  }
  if (isEntitled(ModNames::AutoLoot)) {
    Mods::AutoLoot::Install();
  }
  if (isEntitled(ModNames::UpgradeRateAndProtection)) {
    Mods::UpgradeRateAndProtection::Install();
  }
  const bool rightClickBuffAllowed = isEntitled(ModNames::RightClickBuff);
  if (isEntitled(ModNames::MaxStackSize)) {
    SynaptixMaxStackSize::Install();
  }
  if (isEntitled(ModNames::StatUncap)) {
    SynaptixStatUncap::Install();
  }
  const bool itemLockAllowed = isEntitled(ModNames::ItemLock);
  if (itemLockAllowed) {
    Mods::ItemLock::Install();
  }
  const bool warBotsAllowed = isEntitled(ModNames::WarSimulationBots);
  if (warBotsAllowed) {
    Mods::WarSimulationBots::Install();
  }
  const bool buffExtAllowed = isEntitled(ModNames::BuffExtension);
  if (buffExtAllowed) {
    Mods::BuffExtension::Install();
  }
  const bool npcBufferAllowed = isEntitled(ModNames::NpcBuffer);
  if (npcBufferAllowed) {
    Mods::NpcBuffer::Install();
  }
  const bool itemCollectionAllowed = isEntitled(ModNames::ItemCollection);
  if (itemCollectionAllowed) {
    Mods::ItemCollection::Install();
  }
  const bool auctionHouseAllowed = isEntitled(ModNames::AuctionHouse);
  if (auctionHouseAllowed) {
    Mods::AuctionHouse::Install();
  }
  const bool partySizeAllowed = isEntitled(ModNames::PartySizeExpansion);
  if (partySizeAllowed) {
    Mods::PartySizeExpansion::Install();
  }
  const bool autoReconnectAllowed = isEntitled(ModNames::AutoReconnect);
  if (autoReconnectAllowed) {
    Mods::AutoReconnect::Install();
  }
  // Install ONLY the shared ProcessCheatCommand (0x20DB80) GM dispatcher when
  // WarSimulationBots is not entitled but another GM-command mod is entitled.
  if (!warBotsAllowed && (buffExtAllowed || npcBufferAllowed ||
                          itemCollectionAllowed || auctionHouseAllowed ||
                          partySizeAllowed)) {
    Mods::WarSimulationBots::InstallGmDispatcher();
  }
  // RightClickBuff owns the single ClientLineAnalysis (0x16EE90) packet
  // dispatcher chain shared by RightClickBuff, ItemLock, NpcBuffer,
  // ItemCollection, AuctionHouse, PartySizeExpansion, and AutoReconnect.
  if (rightClickBuffAllowed || itemLockAllowed || npcBufferAllowed ||
      itemCollectionAllowed || auctionHouseAllowed || partySizeAllowed ||
      autoReconnectAllowed) {
    Mods::RightClickBuff::Install();
  }

  for (auto *ext : modules) {
    if (ext) {
      ext->Install(baseAddr);
      delete ext; // Cleanup memory after hooks are installed
    }
  }
  if (isDev) {
    SynaptixLog("[Extension] All entitled extensions initialized successfully.");
    SynaptixLog("==================================================");
  }
}
