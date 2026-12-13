#include "core/Extension.h"
#include "core/Core.h"
#include "core/Globals.h"

// Memanggil Header dari Semua Modul Ekstensi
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
// PUSAT KENDALI EKSTENSI
// =========================================================
void SynaptixExtension::InstallAll() {
  bool isDev = SynaptixCore::IsDebugMode();
  uintptr_t baseAddr = (uintptr_t)GetModuleHandle(NULL);

  if (isDev) {
    SynaptixLog("==================================================");
    SynaptixLog("[Extension] Loading System Extensions...");
  }

  // 1. System Extensions (Optimizations & Tweaks)
  std::vector<ISynaptixExtension *> modules;
  modules.push_back(new Opt_DQSPerformance());
  modules.push_back(new Opt_LogBypass());
  modules.push_back(new Twk_Map());
  modules.push_back(new Twk_MapLimit());
  modules.push_back(new Twk_Class());
  modules.push_back(new Twk_SkillLimit());
  modules.push_back(new ZoneEngine());

  // 2. Mod Extensions (Synaptix Specific Mods)
  SynaptixMoneyLimit::Install();
  Mods::AutoLoot::Install();
  Mods::UpgradeRateAndProtection::Install();
  Mods::RightClickBuff::Install();
  SynaptixMaxStackSize::Install();
  SynaptixStatUncap::Install();
  Mods::ItemLock::Install();
  Mods::WarSimulationBots::Install();
  // Synaptix::SynaptixContEffect::Install();
  // SynaptixContEffect::Register(L_Main); // Called later by LuaManager but we
  // make sure here

  for (auto *ext : modules) {
    if (ext) {
      ext->Install(baseAddr);
      delete ext; // Cleanup memory after hooks are installed
    }
  }
  if (isDev) {
    SynaptixLog("[Extension] All Extensions initialised successfully.");
    SynaptixLog("==================================================");
  }
}
