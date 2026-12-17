#pragma once
// ============================================================================
// SYNAPTIX CLIENT UI: ETHER OF HEAVEN 9-SLICE TEXTURE ATLAS
// ============================================================================
// Single pre-cached 1024x1024 RGBA8 D3D9 texture atlas + pure ImDrawList
// 9-slice / sprite renderer for Episode I — Ether of Heaven (v1) UI chrome.
//
// Invariants:
//   - Zero Win32 / <d3d9.h> includes in this header (headless ClientTests-safe).
//   - Zero ImDrawCallback / UserCallback (100% RenderBridgeImGuiDrawDataFast-safe).
//   - All contiguous atlas quads share one IDirect3DTexture9* -> 1 batched draw call.
//   - Graceful EtherKit hairline/chamfer fallback whenever atlasTex == 0.

#include "imgui.h"
#include <array>
#include <cstddef>
#include <cstdint>

struct IDirect3DDevice9;

namespace UI {
namespace EtherAtlas {

inline constexpr int   kAtlasWidth           = 1024;
inline constexpr int   kAtlasHeight          = 1024;
inline constexpr int   kAtlasGutterPx        = 16;
inline constexpr float kSocketIconInsetRatio = 20.0f / 128.0f; // Exact recessed well inset of 128x128 sockets

enum class AtlasRegion : uint8_t {
    FrameWindow = 0,
    FrameModal,
    FrameTooltip,
    SocketIdle,
    SocketReady,
    SocketFilled,
    SocketDrop,
    CrestHeader,
    DividerTrimH,
    IconCurrencyGold,
    IconCurrencyCash,
    Count
};

enum class SocketState : uint8_t {
    Idle = 0,
    Ready,
    Filled,
    Drop,
};

struct NineSliceRect {
    ImVec2 uvMin{0.0f, 0.0f};      // Full sprite UVs in atlas
    ImVec2 uvMax{1.0f, 1.0f};
    ImVec2 uvInnerMin{0.0f, 0.0f}; // Inner slice UVs (corners excluded)
    ImVec2 uvInnerMax{1.0f, 1.0f};
    float  borderLeft   = 0.0f;    // Logical px
    float  borderTop    = 0.0f;
    float  borderRight  = 0.0f;
    float  borderBottom = 0.0f;
};

struct AtlasSprite {
    ImVec2 uvMin{0.0f, 0.0f};
    ImVec2 uvMax{1.0f, 1.0f};
    float  width  = 0.0f;          // Source texel width in atlas
    float  height = 0.0f;          // Source texel height in atlas
};

struct TexturedQuad {
    ImVec2 pMin{0.0f, 0.0f};
    ImVec2 pMax{0.0f, 0.0f};
    ImVec2 uvMin{0.0f, 0.0f};
    ImVec2 uvMax{0.0f, 0.0f};
};

struct NineSliceQuadBatch {
    std::array<TexturedQuad, 9> quads{};
    size_t count = 0; // 0..9 non-degenerate quads
};

// ----------------------------------------------------------------------------
// Deterministic 1024x1024 Atlas Region Descriptors (1:1 with pack_ether_atlas.py)
// ----------------------------------------------------------------------------
AtlasRegion   SocketRegion(SocketState state);
NineSliceRect GetNineSlice(AtlasRegion region);
AtlasSprite   GetSprite(AtlasRegion region);

NineSliceRect FrameWindowSlice();
NineSliceRect FrameModalSlice();
NineSliceRect FrameTooltipSlice();

AtlasSprite   SocketIdleSprite();
AtlasSprite   SocketReadySprite();
AtlasSprite   SocketFilledSprite();
AtlasSprite   SocketDropSprite();
AtlasSprite   CrestHeaderSprite();
AtlasSprite   DividerTrimHSprite();
AtlasSprite   IconCurrencyGoldSprite();
AtlasSprite   IconCurrencyCashSprite();

// Compute the inner icon rect flush inside a socket bezel [p0, p1].
void ComputeSocketIconRect(ImVec2 p0, ImVec2 p1, ImVec2& outMin, ImVec2& outMax);

// ----------------------------------------------------------------------------
// Pure Testable 9-Slice Geometry Math (No GPU / No ImDrawList Required)
// ----------------------------------------------------------------------------
// Computes up to 9 non-overlapping quads (8 when fillCenter == false).
// Clamps corner borders proportionally whenever (p1.x - p0.x) < (borderLeft + borderRight)
// or (p1.y - p0.y) < (borderTop + borderBottom) so corners NEVER invert or overlap.
NineSliceQuadBatch ComputeNineSliceQuads(ImVec2 p0, ImVec2 p1,
                                         const NineSliceRect& slice,
                                         bool fillCenter = true,
                                         float borderScale = 1.0f);

// ----------------------------------------------------------------------------
// Core Draw Primitives (Pure ImDrawList::AddImage, 0 UserCallbacks)
// ----------------------------------------------------------------------------
// When atlasTex == 0, cleanly renders crisp EtherKit chamfered hairline geometry.
void DrawNineSlice(ImDrawList* dl, ImTextureID atlasTex,
                   ImVec2 p0, ImVec2 p1, const NineSliceRect& slice,
                   ImU32 tint = IM_COL32_WHITE,
                   bool fillCenter = true,
                   float borderScale = 1.0f);

void DrawAtlasSprite(ImDrawList* dl, ImTextureID atlasTex,
                     ImVec2 p0, ImVec2 p1, const AtlasSprite& sprite,
                     ImU32 tint = IM_COL32_WHITE);

void DrawAtlasSprite(ImDrawList* dl, ImTextureID atlasTex,
                     ImVec2 p0, ImVec2 p1, AtlasRegion region,
                     ImU32 tint = IM_COL32_WHITE);

// ----------------------------------------------------------------------------
// High-Level Ether of Heaven Convenience Helpers
// ----------------------------------------------------------------------------
// Explicit atlasTex overloads (ideal for unit tests & explicit texture binding).
void DrawAtlasWindowFrame(ImDrawList* dl, ImTextureID atlasTex,
                          ImVec2 p0, ImVec2 p1,
                          ImU32 tint = IM_COL32_WHITE,
                          float borderScale = 1.0f);

void DrawAtlasModalFrame(ImDrawList* dl, ImTextureID atlasTex,
                         ImVec2 p0, ImVec2 p1,
                         ImU32 tint = IM_COL32_WHITE,
                         float borderScale = 1.0f);

void DrawAtlasTooltipFrame(ImDrawList* dl, ImTextureID atlasTex,
                           ImVec2 p0, ImVec2 p1,
                           ImU32 tint = IM_COL32_WHITE,
                           float borderScale = 1.0f);

void DrawAtlasSocket(ImDrawList* dl, ImTextureID atlasTex,
                     ImVec2 p0, ImVec2 p1,
                     SocketState state,
                     ImU32 tint = IM_COL32_WHITE);

void DrawAtlasDivider(ImDrawList* dl, ImTextureID atlasTex,
                      float x0, float x1, float centerY,
                      float height = 14.0f,
                      ImU32 tint = IM_COL32_WHITE);

void DrawAtlasHeaderCrest(ImDrawList* dl, ImTextureID atlasTex,
                          ImVec2 center, float height = 40.0f,
                          ImU32 tint = IM_COL32_WHITE);

// ----------------------------------------------------------------------------
// D3D9 Resource Lifecycle (Wired in hooks/D3D.cpp)
// ----------------------------------------------------------------------------
// Relative asset path: "Synaptix\\Assets\\UI\\ether_atlas.png"
bool        Init(IDirect3DDevice9* device);
bool        EnsureLoaded(IDirect3DDevice9* device);
void        OnLostDevice();
bool        OnResetDevice(IDirect3DDevice9* device);
void        Shutdown();
ImTextureID GetTexture();
bool        IsLoaded();
void        SetSearchPathOverride(const wchar_t* fullPath);

// Default-texture convenience overloads forwarding GetTexture().
inline void DrawAtlasWindowFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                 ImU32 tint = IM_COL32_WHITE, float borderScale = 1.0f) {
    DrawAtlasWindowFrame(dl, GetTexture(), p0, p1, tint, borderScale);
}
inline void DrawAtlasModalFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                ImU32 tint = IM_COL32_WHITE, float borderScale = 1.0f) {
    DrawAtlasModalFrame(dl, GetTexture(), p0, p1, tint, borderScale);
}
inline void DrawAtlasTooltipFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                  ImU32 tint = IM_COL32_WHITE, float borderScale = 1.0f) {
    DrawAtlasTooltipFrame(dl, GetTexture(), p0, p1, tint, borderScale);
}
inline void DrawAtlasSocket(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                            SocketState state, ImU32 tint = IM_COL32_WHITE) {
    DrawAtlasSocket(dl, GetTexture(), p0, p1, state, tint);
}
inline void DrawAtlasSprite(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                            AtlasRegion region, ImU32 tint = IM_COL32_WHITE) {
    DrawAtlasSprite(dl, GetTexture(), p0, p1, region, tint);
}
inline void DrawAtlasDivider(ImDrawList* dl, float x0, float x1, float centerY,
                             float height = 14.0f, ImU32 tint = IM_COL32_WHITE) {
    DrawAtlasDivider(dl, GetTexture(), x0, x1, centerY, height, tint);
}
inline void DrawAtlasHeaderCrest(ImDrawList* dl, ImVec2 center,
                                 float height = 40.0f, ImU32 tint = IM_COL32_WHITE) {
    DrawAtlasHeaderCrest(dl, GetTexture(), center, height, tint);
}

} // namespace EtherAtlas
} // namespace UI
