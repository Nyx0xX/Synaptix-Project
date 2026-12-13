#pragma once
#include <stdint.h>
#include "core/Extension.h"

/**
 * @class ZoneEngine
 * @brief Hybrid C++/Rust Native Acceleration Engine for ZoneServer (x64 Single-DLL)
 *
 * Orchestrates static-linked Rust compute kernels (`synaptix_engine.lib`) for:
 * - AES-NI broadcast batching (`CGameObject::CircleReport` 5-arg & 6-arg)
 * - AES-NI unicast fast-path (`CNetProcess::LoadSendMsg`)
 * - Pre-filtered continuous save checks (`CUserDB::UpdateContUserSave`)
 * - Flat spatial sector mirror (`PlayerSectorMirror` + empty-sector bitset skip)
 * - Active send-loop queue filtering (`CNetProcess::SendThread`) & BSP height cache
 */
class ZoneEngine : public ISynaptixExtension {
public:
    const char* GetName() override { return "ZoneEngine (Rust AES-NI + Spatial)"; }
    void Install(uintptr_t baseAddr) override;
    static void LogPeriodicStatsIfDue();
};
