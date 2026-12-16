#pragma once

// =========================================================
// SYNAPTIX MOD ADAPTERS
// =========================================================
// Thin wrapper classes that adapt existing namespace-based
// mods to the IClientMod interface. Each adapter simply
// delegates to the original functions — NO logic changes.
//
// IMPORTANT: The original Mod_*.cpp/h files are NOT modified.
// These adapters are the ONLY new code touching mod APIs.
// =========================================================

#include "core/IClientMod.h"
#include "core/ThreadOptimizer.h"
#include "protocol/ModNames.h"

// --- Mod headers ---
#include "hooks/Grade.h"
#include "mods/ClientStrings.h"
#include "mods/AnimusRank.h"
#include "mods/GameCredits.h"
#include "mods/DiscordRPC.h"
#include "mods/FPS.h"
#include "mods/GradeVisuals.h"
#include "mods/HideLootName.h"
#include "mods/Ping.h"
#include "mods/Watermark.h"

// =============================================================
// ADAPTER: Ping Monitor
// Original: Mods::Ping (Init + Update + Render)
// State: 20 (In-Game)
// Dependency: Exports g_pingPosX/Y/Width/Height for FPS
// =============================================================
class ModPing : public IClientMod {
public:
  const char *Name() const override { return "Ping"; }

  void Init() override { Mods::Ping::Init(); }

  void Update(int gameState) override {
    if (gameState == 20) {
      Mods::Ping::Update();
    }
  }

  void Render(int gameState) override {
    if (gameState == 20) {
      Mods::Ping::Render();
    }
  }

  bool CanDisable() const override { return true; }
};

// =============================================================
// ADAPTER: FPS Counter
// Original: Mods::FPS (Render only)
// State: 20 (In-Game)
// Dependency: MUST be registered AFTER Ping (reads layout vars)
// =============================================================
class ModFPS : public IClientMod {
public:
  const char *Name() const override { return "FPS"; }

  void Render(int gameState) override {
    if (gameState == 20) {
      Mods::FPS::Render();
    }
  }

  bool CanDisable() const override { return true; }
};

// =============================================================
// ADAPTER: Watermark
// Original: Mods::Watermark (Render only)
// State: 9 (Lobby)
// =============================================================
class ModWatermark : public IClientMod {
public:
  const char *Name() const override { return "Watermark"; }

  void Render(int gameState) override {
    if (gameState == 9) {
      Mods::Watermark::Render();
    }
  }

  bool CanDisable() const override { return true; }
};

// =============================================================
// ADAPTER: Game Credits (Premium Void Stream)
// Original: Mods::GameCredits (Init + Render)
// State: 10 (Credits) — but also has lobby auto-fetch
// Note: Hook-based (0x751970) BUT rendering is toggleable.
//       Credits hook intercepts native credits function —
//       we CAN'T unhook that, but we CAN skip Render().
//       So CanDisable=true targets render, hook stays.
// =============================================================
class ModCredits : public IClientMod {
public:
  const char *Name() const override { return "GameCredits"; }

  void Init() override { Mods::GameCredits::Init(); }

  void Render(int gameState) override {
    // Credits has internal state management and handles
    // multiple states (9, 10, 6). Delegate fully.
    Mods::GameCredits::Render();
  }

  bool CanDisable() const override { return true; }
};

// =============================================================
// ADAPTER: Animus Rank Override
// Original: Mods::AnimusRank (Init only, hook-based)
// Hook: CAnimus::GetGrade (0x45A330)
// Cannot be disabled — detour must remain active
// =============================================================
class ModAnimusRank : public IClientMod {
public:
  const char *Name() const override { return "AnimusRank"; }

  void Init() override { Mods::AnimusRank::Init(); }

  bool CanDisable() const override { return false; }
};

// =============================================================
// ADAPTER: Grade Visuals Engine
// Original: Mods::GradeVisuals (Singleton, Init + runtime toggle)
// Note: Owns native GetGradeColor / SetItemGrade hooks and must
//       init before GradeHooks. Runtime toggle controls custom
//       GradeVisuals palette override while detours stay safely installed.
// =============================================================
class ModGradeVisuals : public IClientMod {
public:
  const char *Name() const override { return ModNames::GradeVisuals; }

  void Init() override { Mods::GradeVisuals::Get().Init(); }

  void SetEnabled(bool enabled) override {
    IClientMod::SetEnabled(enabled);
    Mods::GradeVisuals::Get().SetEnabled(enabled);
  }

  bool CanDisable() const override { return true; }
};

// =============================================================
// ADAPTER: Game String Overrides
// Original: Hooks::Game (Init only, hook-based)
// Hook: GetString (0x5DE430)
// Cannot be disabled — detour must remain active
// =============================================================
class ModGameString : public IClientMod {
public:
  const char *Name() const override { return "ClientStrings"; }

  void Init() override { Hooks::Game::Init(); }

  bool CanDisable() const override { return false; }
};

// =============================================================
// ADAPTER: Grade Visual Hooks (Tooltip + Icon Border)
// Original: Hooks::Grade (Init only, aggregates Features)
// Hooks: 8+ MinHook detours across tooltip/slot pipeline
// Cannot be disabled — detours must remain active
// MUST be registered AFTER GradeVisuals (dependency)
// =============================================================
class ModGradeHooks : public IClientMod {
public:
  const char *Name() const override { return "GradeHooks"; }

  void Init() override { Hooks::Grade::Init(); }

  bool CanDisable() const override { return false; }
};

// =============================================================
// ADAPTER: HideLootName (Anti-Picker Bot)
// Original: Mods::HideLootName (Init + OnPacket, hook-based)
// Hook: CGroundItem::DrawName (0x00470980)
// Cannot be disabled — detour must remain active
// =============================================================
class ModHideLootName : public IClientMod {
public:
  const char *Name() const override { return "HideLootName"; }

  void Init() override { Mods::HideLootName::Init(); }

  void OnPacket(unsigned short opcode, const char *data, int size) override {
    Mods::HideLootName::OnPacket(opcode, data, size);
  }

  bool CanDisable() const override { return false; }
};

// =============================================================
// ADAPTER: Discord Rich Presence (Client-Side)
// Original: Mods::DiscordRPC (Init + OnPacket + Shutdown)
// Shows "Playing RF Online by Synaptix" on the player's Discord
// profile when RF_Online.bin is running.
//
// App ID is NOT hardcoded — received from server via control plane
// (opcode 900/901). Server reads it from Mod_DiscordRPC.lua.
// =============================================================
class ModDiscordRPC : public IClientMod {
public:
  const char *Name() const override { return "DiscordRPC"; }

  void Init() override {
    // Do NOT start Discord RPC here — wait for App ID from server
  }

  void OnPacket(unsigned short opcode, const char *data, int size) override {
    if (opcode == 901 && data && size > 0) {
      char appId[64] = {0};
      int copyLen = (size > 63) ? 63 : size;
      memcpy(appId, data, copyLen);
      appId[copyLen] = '\0';
      if (strlen(appId) > 0) {
        Mods::DiscordRPC::Init(appId);
      }
    }
  }

  void Shutdown() override { Mods::DiscordRPC::Shutdown(); }

  bool CanDisable() const override { return true; }
};

// =============================================================
// ADAPTER: Thread Optimizer (P-Core Lock & Priority Elevation)
// Original: Core::ThreadOptimizer
// Controls CPU scheduling & thread affinity dynamically
// based on ModConfig.lua.
// =============================================================
class ModThreadOptimizer : public IClientMod {
public:
  const char *Name() const override { return ModNames::ThreadOptimizer; }

  void Init() override {
    Core::ThreadOptimizer::Apply(IsEnabled());
  }

  void SetEnabled(bool enabled) override {
    IClientMod::SetEnabled(enabled);
    Core::ThreadOptimizer::Apply(enabled);
  }

  bool CanDisable() const override { return true; }
};

