#pragma once
#include <stdint.h>
#include "core/Extension.h"

/**
 * @class ZoneEngine
 * @brief Hybrid C++/Rust Native Acceleration Engine for ZoneServer (x64 Single-DLL)
 *
 * Orchestrates static-linked Rust compute kernels (`synaptix_engine.lib`) and
 * Release /O2 C++ detours (zero /RTCs stack poisoning) across:
 * - OS timer precision, priority, spin-count 4000 CS, and CMainThread P-core pin (ZS.13, ZS.20)
 * - ClientLine 512 KB / 256 KB ring buffers, sharded non-blocking SendWorkers + dirtySendBits[40],
 *   _PopRecvMsg SPSC barrier + 15s bMiss timeout, NetEventThread FD_WRITE & round-robin,
 *   and CNetProcess::OnLoop lock-free recv peek (ZS.1, ZS.6, ZS.11, ZS.17, ZS.20)
 * - AES-NI encrypt-once CircleReport broadcast & 2560-bit bitset _ResetCirclePlayer (ZS.15, ZS.19)
 * - ContUserSaveJobCheck, Lobby/Exit pre-filters, CHolyKeeper::SearchAttackTarget,
 *   CPostSystemManager::Loop, OnLoop_GuildSystem, OtherShape 500ms coalesce,
 *   CGameObject::OnLoop fixpos/sector-count cache + war tick governor (ZS.10, ZS.14, ZS.16, ZS.18, ZS.19)
 * - Full 5-function sharded BSP / LOS / PathFind cache (ZS.12, ZS.18)
 */
class ZoneEngine : public ISynaptixExtension {
public:
  const char *GetName() override { return "ZoneEngine (Rust AES-NI + Spatial)"; }
  void Install(uintptr_t baseAddr) override;
  static void Shutdown();
  static void LogPeriodicStatsIfDue();
};
