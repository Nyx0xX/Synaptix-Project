#pragma once
// ============================================================================
// SYNAPTIX CLIENT UI: NATIVE 4.15 ICON PROVIDER (ZERO ImDrawCallback)
// ============================================================================
// Resolves native RF Online AoP 4.15 item, skill, force, class-skill, and
// unit-part icons directly to (IDirect3DTexture9*, uv0, uv1) for pure
// ImGui::Image / ImDrawList::AddImage rendering.
//
// Invariants:
//   - Zero Win32 / <d3d9.h> includes in this header (headless ClientTests-safe).
//   - Zero ImDrawCallback / UserCallback (100% RenderBridgeImGuiDrawDataFast-safe).
//   - Never invokes native IconBlit (0x005FF490 / 0x005FF630).
//   - Every native memory dereference is guarded by SafeRead::IsBad + POD SEH.
//   - Compiles cleanly in both Synaptix.Client (DLL) and headless ClientTests.

#include "imgui.h"
#include <cstddef>
#include <cstdint>

namespace UI {
namespace NativeIconProvider {

// Verified RF_Online_415.bin CSpriteMgr slot IDs & item.spr sheet constants.
inline constexpr uint8_t  kSpriteSlotItem       = 8u;   // item.spr (40 sheets, 64x64 tiles)
inline constexpr uint8_t  kSpriteSlotUnitParts  = 19u;  // unitparts.spr (7 sheets, 64x64 tiles)
inline constexpr uint8_t  kMountItemSheet       = 38u;  // MountSystem.cpp hk_sub_747400 -> page 38
inline constexpr uint8_t  kSkillSheet           = 1u;   // sub_747400 case 1 (sub_748AB0(0) == 1)
inline constexpr uint8_t  kForceSheet           = 2u;   // sub_747400 case 3 (sub_748AB0(1) == 3)
inline constexpr uint8_t  kClassSkillSheet      = 26u;  // sub_747400 case 2 (sub_748AB0(2) == 2)
inline constexpr uint16_t kDefaultIconTileSize  = 64u;  // sub_5F4770 default tile dimension

struct ResolvedIcon {
    ImTextureID texture = 0; // IDirect3DTexture9* cast to ImTextureID (0 when unavailable)
    ImVec2      uv0{0.0f, 0.0f};
    ImVec2      uv1{1.0f, 1.0f};
    bool        valid = false;
};

struct TileUV {
    ImVec2 uv0{0.0f, 0.0f};
    ImVec2 uv1{1.0f, 1.0f};
    bool   valid = false;
};

struct SpriteSheetDims {
    uint16_t visibleW = 0; // SPR_FRAME + 0x08 (xs)
    uint16_t visibleH = 0; // SPR_FRAME + 0x0A (ys)
    uint16_t texW     = 0; // SPR_FRAME + 0x0C (xl, PoT texture width)
    uint16_t texH     = 0; // SPR_FRAME + 0x0E (yl, PoT texture height)
};

struct ItemSheetMapping {
    uint8_t  spriteSlot = kSpriteSlotItem; // 8 = item.spr, 19 = unitparts.spr
    uint8_t  sheetIndex = 0;               // Frame/page index inside action 0
    uint32_t localIcon  = 0;               // Tile index after any overflow adjustment
    bool     valid      = false;
};

// ----------------------------------------------------------------------------
// Pure Unit-Testable Math & Native Table Mapping Helpers
// ----------------------------------------------------------------------------

// Computes normalized UV bounds for tileIndex on a cols x rows grid of
// (tileW x tileH) cells inside a (texW x texH) power-of-two texture.
// Mirrors CSprite::DrawSprite (sub_8B8620 @ 0x008B8620, C:733595-733615).
TileUV ComputeSpriteTileUV(int tileIndex, int cols, int rows,
                           float tileW, float tileH,
                           float texW, float texH);

// Computes tile UV directly from a native SPR_FRAME's visible/texture dimensions.
// Mirrors sub_747400 (cols = xs / tileSize, rows = ys / tileSize) + sub_8B8620.
TileUV ComputeSpriteTileUVFromDims(uint32_t localIcon,
                                   const SpriteSheetDims& dims,
                                   uint16_t tileSize = kDefaultIconTileSize);

// Returns true when modelId matches the SynaptixGuard MountSystem descriptor
// routed to item.spr sheet 38 (MountSystem.cpp:300-309, 437-444).
bool IsMountModelDescriptor(uint32_t modelId);

// Maps a native (modelId, iconId, iconType) tuple to (spriteSlot, sheetIndex, localIcon).
// Mirrors CGUIItem::SetIcon (sub_5F4B70 @ 0x005F4B70) + MountSystem page 38 +
// sub_747400 (@ 0x00747400, including sheet 12 > 1023 -> sheet 37 overflow).
ItemSheetMapping MapModelIconToSheet(uint32_t modelId,
                                     uint32_t iconId,
                                     uint8_t iconType = 0u);

// Maps NpcBufferProtocol / native effectCode to CGUIItem::m_byIconType.
// Mirrors sub_748AB0 (@ 0x00748AB0, C:548458):
//   0 (Skill) -> 1, 1 (Force) -> 3, 2 (ClassSkill) -> 2, 3 (Bullet) -> 2.
uint8_t MapSkillForceEffectCodeToIconType(uint8_t effectCode);

// Maps NpcBufferProtocol / native effectCode directly to item.spr sheet index:
//   0 (Skill) -> 1, 1 (Force) -> 2, 2 (ClassSkill) -> 26, 3 (Bullet) -> 26.
bool MapSkillForceEffectCodeToSheet(uint8_t effectCode, uint8_t& outSheet);

// Verified bijection between ZoneServer item table codes (0..36) and client
// Item.edf table kinds (CRecord + 88) from RF_Online_415.bin byte_AA4560[0..36].
// Returns 0xFF for out-of-range inputs.
uint8_t ServerTableToClientKind(uint8_t serverTableCode);
uint8_t ClientKindToServerTable(uint8_t clientKind);

// ----------------------------------------------------------------------------
// Live Native Icon Resolution (Cached, SafeRead + SEH Guarded, Headless-Safe)
// ----------------------------------------------------------------------------

// Resolves a native RF Online item icon by client Item.edf table kind (0..45,
// plus virtual 4.55 Mount table 46 & extended cloak indices) and itemIndex.
ResolvedIcon ResolveItemIcon(uint8_t clientKind, uint16_t itemIndex);

// Convenience overload accepting ZoneServer tableCode (0..36, as stored in
// ItemCollectionCatalog / BagItemSnapshot) instead of client Item.edf kind.
ResolvedIcon ResolveServerItemIcon(uint8_t serverTableCode, uint16_t itemIndex);

// Resolves an item/skill/force/unit-part icon directly from (modelId, iconId, iconType).
ResolvedIcon ResolveItemIconByModel(uint32_t modelId,
                                    uint32_t iconId,
                                    uint8_t iconType = 0u);

// Resolves a native Skill / Force / ClassSkill icon by NpcBufferProtocol effectCode
// (0 = Skill, 1 = Force, 2 = ClassSkill, 3 = BulletEffect) and 0-based effectIndex.
ResolvedIcon ResolveSkillForceIcon(uint8_t effectCode, uint16_t effectIndex);

// General safe resolver for any tiled CSpriteMgr slot (8 = item.spr, 19 = unitparts.spr).
ResolvedIcon ResolveSpriteTile(uint8_t spriteSlot,
                               uint8_t sheetIndex,
                               uint32_t localIcon,
                               uint16_t tileSize = kDefaultIconTileSize);

// ----------------------------------------------------------------------------
// Pure ImDrawList Rendering Helper (Zero ImDrawCallback / UserCallback)
// ----------------------------------------------------------------------------

// Emits a single ImDrawList::AddImage quad for a valid ResolvedIcon.
// Returns true if drawn; returns false if icon is invalid so caller can draw
// an Ether-styled fallback socket glyph.
bool DrawResolvedIcon(ImDrawList* dl,
                      ImVec2 p0, ImVec2 p1,
                      const ResolvedIcon& icon,
                      ImU32 tint = IM_COL32_WHITE);

// ----------------------------------------------------------------------------
// Cache Lifecycle & Invalidation (Call from hooks/D3D.cpp & World Transitions)
// ----------------------------------------------------------------------------

// Clears all cached icon resolutions immediately.
void InvalidateCache();

// Call from hooks/D3D.cpp hkReset before oReset (marks device lost & clears cache).
void OnDeviceLost();

// Call from hooks/D3D.cpp hkReset after SUCCEEDED(oReset) (re-enables resolution).
void OnDeviceReset();

// Call from app/DllMain.cpp RunCleanShutdown (marks lost & clears cached pointers).
void Shutdown();

// Optional explicit game-state notification; invalidates cache when gameState != 20.
// Note: Live Resolve* calls also detect gameState != 20 and CSprite reload lazily.
void ObserveGameState(int gameState);

// Diagnostic / test inspection helper returning total cached entries across maps.
size_t GetCachedEntryCount();

} // namespace NativeIconProvider
} // namespace UI
