#pragma once
#include "core/Extension.h"

// =========================================================
// MAP LIMIT BREAK: Safe 255-Map Support (0..254, 0xFF sentinel)
// =========================================================
// Eliminates all ZoneServer fixed-size map buffer overflows:
//  1. CMapTab::m_hMap[60] (relocated from AutoLoot::PatchMapTabGuiLimit)
//  2. CMapDisplay::{m_nDummyDrawNum, m_DummyDraw, m_CollLineDraw}[60]
//  3. CMapOperation::LoadMaps stack char* szMapName[100] & g_AreaIndexTable[100]
//  4. CGameStatistics::_DAY::MaxHourPerMap_Hour[100]
//  5. CMapOperation::m_RegionData[100] (relocated to unbounded vector)

class Twk_MapLimit : public ISynaptixExtension {
public:
    const char* GetName() override { return "Map Limit Break (255)"; }
    void Install(uintptr_t baseAddr) override;
};
