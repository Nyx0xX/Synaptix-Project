#include "core/Extension.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/LicenseManager.h"
#include "protocol/ModNames.h"

// Extension and mod headers
#include "mods/ContEffect.h"
#include "mods/AutoLoot.h"
#include "mods/UpgradeRateAndProtection.h"
#include "mods/MoneyLimit.h"
#include "mods/RightClickBuff.h"
#include "mods/MaxStackSize.h"
#include "mods/StatUncap.h"
#include "mods/ItemLock.h"
#include "mods/WarSimulationBots.h"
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
  if (isEntitled(ModNames::RightClickBuff)) {
    Mods::RightClickBuff::Install();
  }
  if (isEntitled(ModNames::MaxStackSize)) {
    SynaptixMaxStackSize::Install();
  }
  if (isEntitled(ModNames::StatUncap)) {
    SynaptixStatUncap::Install();
  }
  if (isEntitled(ModNames::ItemLock)) {
    Mods::ItemLock::Install();
  }
  if (isEntitled(ModNames::WarSimulationBots)) {
    Mods::WarSimulationBots::Install();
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
