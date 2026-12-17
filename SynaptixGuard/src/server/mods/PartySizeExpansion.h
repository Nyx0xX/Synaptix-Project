#pragma once

#include "protocol/PartySizeExpansionProtocol.h"
#include <cstdint>

namespace Mods {
namespace PartySizeExpansion {

// Lifecycle
void Install();
void Shutdown();
bool IsInstalled();
bool IsEnabled();

// Configuration (reads Lua global PartySizeExpansionConfig; falls back to safe defaults)
void ReloadConfig();
uint8_t GetMaxPartySize();
bool GetRequireClientCap();

// TCP 10005 control-plane read-only config reply (opcodes 1600/1601)
PartySizeExpansionProtocol::ControlConfigReply BuildControlConfigReply();

// Game-socket [85, 20] handler (C2S_ClientCapHello -> S2C_ConfigSync).
// Returns true if the packet was [85, 20] (swallowed), false otherwise.
bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType,
                    const uint8_t* body, uint32_t bodyLen);

// Session lifecycle hooks (clear per-slot client capability state)
void OnPlayerEnterWorld(uint16_t zoneIndex);
void OnPlayerNetClose(void* pPlayer);

// GM command handler (%party status | max <8..12> | requirecap <0|1> | reload)
bool HandleGmCommand(void* pPlayer, const char* cmdLine);

// 12-member CalcExp routine for Hooks.cpp delegation (avoids duplicate MinHook on 0x322D0)
void CalcExp12(void* pPlayer, void* pMonster, int nDam, void* kPartyExpNotify,
               void(__fastcall* origCalcExp)(void*, void*, int, void*));

} // namespace PartySizeExpansion
} // namespace Mods
