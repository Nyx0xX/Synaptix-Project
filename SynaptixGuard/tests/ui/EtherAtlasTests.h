#pragma once
// ============================================================================
// UNIT TESTS: ETHER ATLAS (9-Slice & Batching) + NATIVE ICON PROVIDER
// ============================================================================
// Headless ClientTests suite verifying:
//   - All 11 EtherAtlas regions non-overlapping with >= 15px gutter in 1024x1024
//   - ComputeNineSliceQuads (9-quad fillCenter=true, 8-quad hollow, tight-rect clamping)
//   - DrawNineSlice + DrawAtlas* helpers (0 UserCallbacks, headless fallback,
//     31 contiguous atlas quads -> 1 single ImDrawCmd, 20B ImDrawVert / 2B ImDrawIdx)
//   - NativeIconProvider UV math, visible < PoT dims, Mount page 38, sheet 12 -> 37
//     overflow, unitparts.spr slot 19, Skill/Force/ClassSkill mapping, 0..36 table
//     bijection, cache lifecycle, and DrawResolvedIcon (0 UserCallbacks)

#include "ui/EtherAtlas.h"
#include "ui/NativeIconProvider.h"
#include "imgui.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace EtherAtlasTests {

template <typename CheckFn>
inline void RunEtherAtlasAndIconTests(ImGuiIO& io, CheckFn&& check) {
    using namespace UI::EtherAtlas;
    using namespace UI::NativeIconProvider;

    // 1. RenderBridgeImGuiDrawDataFast binary ABI invariants
    check(sizeof(ImDrawVert) == 20, "sizeof(ImDrawVert) == 20 (fast-bridge invariant)");
    check(sizeof(ImDrawIdx) == 2,   "sizeof(ImDrawIdx) == 2 (fast-bridge invariant)");

    // 2. All 11 atlas regions non-overlapping with >= 15px transparent gutter inside 1024x1024
    {
        constexpr size_t kRegionCount = static_cast<size_t>(AtlasRegion::Count);
        check(kRegionCount == 11u, "EtherAtlas defines exact 11 regions");

        struct PixelRect {
            float x0, y0, x1, y1;
        };
        std::array<PixelRect, kRegionCount> rects{};
        for (size_t i = 0; i < kRegionCount; ++i) {
            const AtlasSprite sp = GetSprite(static_cast<AtlasRegion>(i));
            check(sp.width > 0.0f && sp.height > 0.0f, "Atlas region has positive source dims");
            check(sp.uvMin.x > 0.0f && sp.uvMin.y > 0.0f &&
                  sp.uvMax.x < 1.0f && sp.uvMax.y < 1.0f &&
                  sp.uvMin.x < sp.uvMax.x && sp.uvMin.y < sp.uvMax.y,
                  "Atlas region UVs strictly inside (0,1)");

            // Recover logical texel bounds from UV coordinates (exact integer coordinates)
            const float x0 = std::floor(sp.uvMin.x * static_cast<float>(kAtlasWidth));
            const float y0 = std::floor(sp.uvMin.y * static_cast<float>(kAtlasHeight));
            const float x1 = std::ceil(sp.uvMax.x * static_cast<float>(kAtlasWidth));
            const float y1 = std::ceil(sp.uvMax.y * static_cast<float>(kAtlasHeight));
            check(std::fabs((x1 - x0) - sp.width) <= 0.5f &&
                  std::fabs((y1 - y0) - sp.height) <= 0.5f,
                  "Atlas region UV span matches source texel width/height");
            check(x0 >= 15.0f && y0 >= 15.0f &&
                  x1 <= static_cast<float>(kAtlasWidth) - 15.0f &&
                  y1 <= static_cast<float>(kAtlasHeight) - 15.0f,
                  "Atlas region maintains >= 15px outer transparent border inside 1024x1024");
            rects[i] = {x0, y0, x1, y1};
        }

        for (size_t i = 0; i < kRegionCount; ++i) {
            for (size_t j = i + 1; j < kRegionCount; ++j) {
                const auto& a = rects[i];
                const auto& b = rects[j];
                const float sepX = (std::max)(b.x0 - a.x1, a.x0 - b.x1);
                const float sepY = (std::max)(b.y0 - a.y1, a.y0 - b.y1);
                const float maxSep = (std::max)(sepX, sepY);
                check(maxSep >= 15.0f, "Atlas region pair non-overlapping with >= 15px gutter");
            }
        }

        // Verify socket region lookup and inner icon well rect
        check(SocketRegion(SocketState::Idle)   == AtlasRegion::SocketIdle,   "SocketRegion Idle");
        check(SocketRegion(SocketState::Ready)  == AtlasRegion::SocketReady,  "SocketRegion Ready");
        check(SocketRegion(SocketState::Filled) == AtlasRegion::SocketFilled, "SocketRegion Filled");
        check(SocketRegion(SocketState::Drop)   == AtlasRegion::SocketDrop,   "SocketRegion Drop");

        ImVec2 iconMin{}, iconMax{};
        ComputeSocketIconRect({100.0f, 200.0f}, {164.0f, 264.0f}, iconMin, iconMax);
        check(iconMin.x > 100.0f && iconMin.y > 200.0f &&
              iconMax.x < 164.0f && iconMax.y < 264.0f &&
              iconMax.x > iconMin.x && iconMax.y > iconMin.y,
              "ComputeSocketIconRect stays strictly inside socket bezel");
        check(std::fabs((iconMin.x - 100.0f) - (164.0f - iconMax.x)) < 0.5f,
              "ComputeSocketIconRect is horizontally symmetric");
    }

    // 3. ComputeNineSliceQuads: 9 quads (fillCenter=true), 8 quads (fillCenter=false), tight-rect clamping
    {
        const NineSliceRect winSlice = FrameWindowSlice();
        const NineSliceRect modSlice = FrameModalSlice();
        const NineSliceRect tipSlice = FrameTooltipSlice();
        check(winSlice.borderLeft > 0.0f && modSlice.borderLeft > 0.0f && tipSlice.borderLeft > 0.0f,
              "Nine-slice frames have positive logical borders");

        const NineSliceQuadBatch filled = ComputeNineSliceQuads({10.0f, 20.0f}, {330.0f, 260.0f}, winSlice, true, 1.0f);
        check(filled.count == 9u, "ComputeNineSliceQuads emits 9 quads when fillCenter=true");
        for (size_t i = 0; i < filled.count; ++i) {
            const auto& q = filled.quads[i];
            check(q.pMin.x < q.pMax.x && q.pMin.y < q.pMax.y, "Filled 9-slice quad non-inverted");
            check(q.uvMin.x < q.uvMax.x && q.uvMin.y < q.uvMax.y, "Filled 9-slice UV non-inverted");
            check(q.pMin.x >= 9.99f && q.pMax.x <= 330.01f &&
                  q.pMin.y >= 19.99f && q.pMax.y <= 260.01f,
                  "Filled 9-slice quad inside target rect");
        }

        const NineSliceQuadBatch hollow = ComputeNineSliceQuads({10.0f, 20.0f}, {330.0f, 260.0f}, winSlice, false, 1.0f);
        check(hollow.count == 8u, "ComputeNineSliceQuads emits 8 quads when fillCenter=false");
        const ImVec2 center{170.0f, 140.0f};
        bool centerCovered = false;
        for (size_t i = 0; i < hollow.count; ++i) {
            const auto& q = hollow.quads[i];
            if (center.x > q.pMin.x && center.x < q.pMax.x &&
                center.y > q.pMin.y && center.y < q.pMax.y) {
                centerCovered = true;
            }
        }
        check(!centerCovered, "Hollow 9-slice leaves center cavity uncovered");

        // Tight rect where rectW < borderL + borderR and rectH < borderT + borderB
        const NineSliceQuadBatch tight = ComputeNineSliceQuads({50.0f, 60.0f}, {82.0f, 84.0f}, modSlice, true, 1.0f);
        check(tight.count == 4u, "Tight rect collapses edges cleanly to 4 proportional corner quads");
        for (size_t i = 0; i < tight.count; ++i) {
            const auto& q = tight.quads[i];
            check(q.pMin.x < q.pMax.x && q.pMin.y < q.pMax.y, "Tight-rect quad non-inverted");
            check(q.pMin.x >= 49.99f && q.pMax.x <= 82.01f &&
                  q.pMin.y >= 59.99f && q.pMax.y <= 84.01f,
                  "Tight-rect quad strictly clamped inside [p0, p1]");
        }
        // Pairwise non-overlap check on tight rect corners
        for (size_t i = 0; i < tight.count; ++i) {
            for (size_t j = i + 1; j < tight.count; ++j) {
                const auto& a = tight.quads[i];
                const auto& b = tight.quads[j];
                const bool overlapX = (a.pMin.x < b.pMax.x - 1e-3f) && (b.pMin.x < a.pMax.x - 1e-3f);
                const bool overlapY = (a.pMin.y < b.pMax.y - 1e-3f) && (b.pMin.y < a.pMax.y - 1e-3f);
                check(!(overlapX && overlapY), "Tight-rect clamped corners never overlap");
            }
        }

        // Degenerate / zero-area rect
        const NineSliceQuadBatch empty = ComputeNineSliceQuads({10.0f, 10.0f}, {10.0f, 50.0f}, winSlice, true, 1.0f);
        check(empty.count == 0u, "Zero-width rect emits 0 quads");
    }

    // 4. Headless fallback (atlasTex == 0) + 0 UserCallbacks across all DrawAtlas* helpers
    {
        ImDrawList dl(ImGui::GetDrawListSharedData());
        dl._ResetForNewFrame();
        dl.PushTexture(io.Fonts->TexRef);
        dl.PushClipRect({0.0f, 0.0f}, io.DisplaySize);

        DrawNineSlice(&dl, 0, {20.0f, 20.0f}, {220.0f, 160.0f}, FrameWindowSlice(), IM_COL32_WHITE, true, 1.0f);
        DrawAtlasWindowFrame(&dl, 0, {30.0f, 30.0f}, {260.0f, 200.0f});
        DrawAtlasModalFrame(&dl, 0, {40.0f, 40.0f}, {250.0f, 190.0f});
        DrawAtlasTooltipFrame(&dl, 0, {50.0f, 50.0f}, {210.0f, 140.0f});
        DrawAtlasSocket(&dl, 0, {60.0f, 60.0f}, {104.0f, 104.0f}, SocketState::Idle);
        DrawAtlasSocket(&dl, 0, {110.0f, 60.0f}, {154.0f, 104.0f}, SocketState::Ready);
        DrawAtlasSocket(&dl, 0, {160.0f, 60.0f}, {204.0f, 104.0f}, SocketState::Filled);
        DrawAtlasSocket(&dl, 0, {210.0f, 60.0f}, {254.0f, 104.0f}, SocketState::Drop);
        DrawAtlasSprite(&dl, 0, {260.0f, 60.0f}, {284.0f, 84.0f}, AtlasRegion::IconCurrencyGold);
        DrawAtlasSprite(&dl, 0, {290.0f, 60.0f}, {314.0f, 84.0f}, AtlasRegion::IconCurrencyCash);
        DrawAtlasDivider(&dl, 0, 40.0f, 260.0f, 120.0f, 14.0f);
        DrawAtlasHeaderCrest(&dl, 0, {150.0f, 36.0f}, 36.0f);

        check(dl.VtxBuffer.Size > 0 && dl.IdxBuffer.Size > 0, "Headless atlasTex==0 emits valid fallback geometry");
        int userCallbacks = 0;
        for (int i = 0; i < dl.CmdBuffer.Size; ++i) {
            if (dl.CmdBuffer[i].UserCallback != nullptr) ++userCallbacks;
        }
        check(userCallbacks == 0, "EtherAtlas headless fallback emits ZERO UserCallbacks");
    }

    // 5. 31 contiguous atlas quads with non-zero fake ImTextureID batch into 1 single ImDrawCmd!
    {
        const ImTextureID fakeAtlas = static_cast<ImTextureID>(0x12345678u);
        ImDrawList dl(ImGui::GetDrawListSharedData());
        dl._ResetForNewFrame();
        dl.PushTexture(io.Fonts->TexRef);
        dl.PushClipRect({0.0f, 0.0f}, io.DisplaySize);

        // 8 + 8 + 8 + 4 + 1 + 1 + 1 = 31 contiguous atlas quads
        DrawAtlasWindowFrame(&dl, fakeAtlas, {20.0f, 20.0f}, {420.0f, 320.0f});        // 8 quads
        DrawAtlasModalFrame(&dl, fakeAtlas, {60.0f, 60.0f}, {380.0f, 280.0f});         // 8 quads
        DrawAtlasTooltipFrame(&dl, fakeAtlas, {100.0f, 100.0f}, {300.0f, 220.0f});     // 8 quads
        DrawAtlasSocket(&dl, fakeAtlas, {30.0f, 30.0f}, {74.0f, 74.0f}, SocketState::Idle);   // 1 quad
        DrawAtlasSocket(&dl, fakeAtlas, {80.0f, 30.0f}, {124.0f, 74.0f}, SocketState::Ready); // 1 quad
        DrawAtlasSocket(&dl, fakeAtlas, {130.0f, 30.0f}, {174.0f, 74.0f}, SocketState::Filled); // 1 quad
        DrawAtlasSocket(&dl, fakeAtlas, {180.0f, 30.0f}, {224.0f, 74.0f}, SocketState::Drop); // 1 quad
        DrawAtlasSprite(&dl, fakeAtlas, {230.0f, 30.0f}, {250.0f, 50.0f}, AtlasRegion::IconCurrencyGold); // 1 quad
        DrawAtlasHeaderCrest(&dl, fakeAtlas, {220.0f, 40.0f}, 32.0f);                  // 1 quad
        // Span 120px <= 14 * 10.4 = 145.6px so divider emits pure atlas quad without hairline texture switch
        DrawAtlasDivider(&dl, fakeAtlas, 100.0f, 220.0f, 90.0f, 14.0f);                // 1 quad

        int nonEmptyCmds = 0;
        int userCallbacks = 0;
        unsigned int totalElems = 0;
        bool allUseFakeAtlas = true;
        for (int i = 0; i < dl.CmdBuffer.Size; ++i) {
            const ImDrawCmd& cmd = dl.CmdBuffer[i];
            if (cmd.UserCallback != nullptr) ++userCallbacks;
            if (cmd.ElemCount > 0) {
                ++nonEmptyCmds;
                totalElems += cmd.ElemCount;
                if (cmd.TexRef.GetTexID() != fakeAtlas) allUseFakeAtlas = false;
            }
        }
        check(dl.VtxBuffer.Size == 31 * 4, "31 contiguous atlas quads emit exact 124 vertices");
        check(totalElems == 31u * 6u,      "31 contiguous atlas quads emit exact 186 indices");
        check(nonEmptyCmds == 1,           "31 contiguous atlas quads batch into 1 single ImDrawCmd");
        check(allUseFakeAtlas,             "Batched ImDrawCmd binds exact atlas ImTextureID");
        check(userCallbacks == 0,          "EtherAtlas batched draws emit ZERO UserCallbacks");

        // Null-device lifecycle safety
        check(!Init(nullptr), "EtherAtlas::Init(nullptr) safely returns false");
        check(!EnsureLoaded(nullptr), "EtherAtlas::EnsureLoaded(nullptr) safely returns false");
        OnLostDevice();
        check(!OnResetDevice(nullptr), "EtherAtlas::OnResetDevice(nullptr) safely returns false");
        UI::EtherAtlas::Shutdown();
        check(GetTexture() == 0 && !IsLoaded(), "EtherAtlas reports unloaded after Shutdown");
    }

    // 6. NativeIconProvider: UV math (including visible < PoT dims)
    {
        const TileUV t0 = ComputeSpriteTileUV(0, 32, 32, 64.0f, 64.0f, 2048.0f, 2048.0f);
        check(t0.valid && std::fabs(t0.uv0.x - 0.0f) < 1e-6f && std::fabs(t0.uv0.y - 0.0f) < 1e-6f &&
              std::fabs(t0.uv1.x - (64.0f / 2048.0f)) < 1e-6f && std::fabs(t0.uv1.y - (64.0f / 2048.0f)) < 1e-6f,
              "ComputeSpriteTileUV tile 0 on 2048x2048");

        const TileUV t33 = ComputeSpriteTileUV(33, 32, 32, 64.0f, 64.0f, 2048.0f, 2048.0f);
        check(t33.valid && std::fabs(t33.uv0.x - (64.0f / 2048.0f)) < 1e-6f &&
              std::fabs(t33.uv0.y - (64.0f / 2048.0f)) < 1e-6f,
              "ComputeSpriteTileUV tile 33 -> (col 1, row 1)");

        check(!ComputeSpriteTileUV(-1, 8, 8, 64.0f, 64.0f, 512.0f, 512.0f).valid, "Negative tileIndex rejected");
        check(!ComputeSpriteTileUV(64, 8, 8, 64.0f, 64.0f, 512.0f, 512.0f).valid, "OOB tileIndex rejected");
        check(!ComputeSpriteTileUV(0, 8, 8, 64.0f, 64.0f, 0.0f, 512.0f).valid,   "Zero texW rejected");

        // Visible dims < PoT dims (e.g. 192x128 visible grid inside 256x256 PoT texture: cols=3, rows=2)
        const SpriteSheetDims nonPotVisible{192u, 128u, 256u, 256u};
        const TileUV visTile5 = ComputeSpriteTileUVFromDims(5u, nonPotVisible, 64u); // col=2, row=1
        check(visTile5.valid &&
              std::fabs(visTile5.uv0.x - (128.0f / 256.0f)) < 1e-6f &&
              std::fabs(visTile5.uv1.x - (192.0f / 256.0f)) < 1e-6f &&
              std::fabs(visTile5.uv0.y - (64.0f / 256.0f)) < 1e-6f &&
              std::fabs(visTile5.uv1.y - (128.0f / 256.0f)) < 1e-6f,
              "ComputeSpriteTileUVFromDims handles visible < PoT dims");
        check(!ComputeSpriteTileUVFromDims(6u, nonPotVisible, 64u).valid,
              "ComputeSpriteTileUVFromDims rejects tile >= (visibleW/64)*(visibleH/64)");
    }

    // 7. NativeIconProvider: Mount descriptors, MapModelIconToSheet (incl. sheet 12 -> 37 & unitparts slot 19)
    {
        check(!IsMountModelDescriptor(0u), "modelId 0 is not Mount");
        check(!IsMountModelDescriptor(0xFFFFFFFFu), "modelId 0xFFFFFFFF is not Mount");
        check(!IsMountModelDescriptor((1u << 28u) | (200u << 20u)), "Non-zero top nibble is not Mount");
        check(IsMountModelDescriptor((200u << 20u) | 0x0001u), "fixPart == 200 detected as Mount");
        check(IsMountModelDescriptor((8u << 16u) | 0x0001u), "group == 8 detected as Mount");
        check(!IsMountModelDescriptor(0x00010001u), "Standard weapon descriptor is not Mount");

        // Mount -> item.spr page 38
        const ItemSheetMapping mountMap = MapModelIconToSheet((200u << 20u) | 1u, 17u, 0u);
        check(mountMap.valid && mountMap.spriteSlot == kSpriteSlotItem &&
              mountMap.sheetIndex == kMountItemSheet && mountMap.localIcon == 17u,
              "Mount descriptor routes to item.spr page 38");

        // unitparts.spr slot 19 (iconType == 5)
        const ItemSheetMapping unitMap = MapModelIconToSheet(3u, 12u, 5u);
        check(unitMap.valid && unitMap.spriteSlot == kSpriteSlotUnitParts &&
              unitMap.sheetIndex == 3u && unitMap.localIcon == 12u,
              "iconType == 5 routes to unitparts.spr slot 19");

        // Sheet 12 boundary & >1023 -> sheet 37 overflow (sub16=3, sub8=2 -> kMiscSheets[2] == 12)
        const uint32_t miscSheet12Model = (3u << 16u) | (2u << 8u);
        const ItemSheetMapping s12Max = MapModelIconToSheet(miscSheet12Model, 1023u, 0u);
        check(s12Max.valid && s12Max.spriteSlot == kSpriteSlotItem &&
              s12Max.sheetIndex == 12u && s12Max.localIcon == 1023u,
              "Misc sheet 12 icon 1023 stays on sheet 12");
        const ItemSheetMapping s12Ovf = MapModelIconToSheet(miscSheet12Model, 1024u, 0u);
        check(s12Ovf.valid && s12Ovf.spriteSlot == kSpriteSlotItem &&
              s12Ovf.sheetIndex == 37u && s12Ovf.localIcon == 0u,
              "Misc sheet 12 icon 1024 overflows to sheet 37 localIcon 0");
        const ItemSheetMapping s12Ovf2 = MapModelIconToSheet(miscSheet12Model, 1030u, 0u);
        check(s12Ovf2.valid && s12Ovf2.sheetIndex == 37u && s12Ovf2.localIcon == 6u,
              "Misc sheet 12 icon 1030 overflows to sheet 37 localIcon 6");

        // Weapon & Armor dispatch spot checks
        const ItemSheetMapping weaponStd = MapModelIconToSheet((1u << 16u) | (5u << 8u), 42u, 0u);
        check(weaponStd.valid && weaponStd.sheetIndex == 0u && weaponStd.localIcon == 42u, "Standard weapon -> sheet 0");
        const ItemSheetMapping weapon30 = MapModelIconToSheet((1u << 16u) | (29u << 8u), 9u, 0u);
        check(weapon30.valid && weapon30.sheetIndex == 30u && weapon30.localIcon == 9u, "Weapon sub8=29 -> sheet 30");
        const ItemSheetMapping armor7 = MapModelIconToSheet((0u << 16u) | (7u << 8u), 5u, 0u);
        check(armor7.valid && armor7.sheetIndex == 18u, "Armor sub8=7 -> sheet 18");
        check(!MapModelIconToSheet(0u, 0xFFFFFFFFu, 0u).valid, "Sentinel iconId 0xFFFFFFFF rejected");
    }

    // 8. NativeIconProvider: Skill / Force / ClassSkill mapping + 0..36 Server/Client bijection
    {
        uint8_t sheet = 0xFFu;
        check(MapSkillForceEffectCodeToIconType(0u) == 1u, "EffectCode 0 (Skill) -> iconType 1");
        check(MapSkillForceEffectCodeToSheet(0u, sheet) && sheet == 1u, "EffectCode 0 (Skill) -> sheet 1");

        check(MapSkillForceEffectCodeToIconType(1u) == 3u, "EffectCode 1 (Force) -> iconType 3");
        check(MapSkillForceEffectCodeToSheet(1u, sheet) && sheet == 2u, "EffectCode 1 (Force) -> sheet 2");

        check(MapSkillForceEffectCodeToIconType(2u) == 2u, "EffectCode 2 (ClassSkill) -> iconType 2");
        check(MapSkillForceEffectCodeToSheet(2u, sheet) && sheet == 26u, "EffectCode 2 (ClassSkill) -> sheet 26");

        check(MapSkillForceEffectCodeToIconType(3u) == 2u, "EffectCode 3 (Bullet) -> iconType 2");
        check(MapSkillForceEffectCodeToSheet(3u, sheet) && sheet == 26u, "EffectCode 3 (Bullet) -> sheet 26");

        check(MapSkillForceEffectCodeToIconType(99u) == 0u, "Unknown EffectCode -> iconType 0");
        check(!MapSkillForceEffectCodeToSheet(99u, sheet), "Unknown EffectCode returns false");

        // Full 0..36 bijection
        for (uint8_t srv = 0u; srv < 37u; ++srv) {
            const uint8_t cli = ServerTableToClientKind(srv);
            check(cli < 37u, "ServerTableToClientKind in range 0..36");
            check(ClientKindToServerTable(cli) == srv, "ClientKindToServerTable inverts ServerTableToClientKind");
        }
        for (uint8_t cli = 0u; cli < 37u; ++cli) {
            const uint8_t srv = ClientKindToServerTable(cli);
            check(srv < 37u, "ClientKindToServerTable in range 0..36");
            check(ServerTableToClientKind(srv) == cli, "ServerTableToClientKind inverts ClientKindToServerTable");
        }
        check(ServerTableToClientKind(37u) == 0xFFu && ClientKindToServerTable(37u) == 0xFFu,
              "Out-of-range table codes return 0xFF");
    }

    // 9. Cache lifecycle + headless resolvers + DrawResolvedIcon (0 UserCallbacks)
    {
        InvalidateCache();
        check(GetCachedEntryCount() == 0u, "InvalidateCache empties cache");
        OnDeviceLost();
        ObserveGameState(10);
        OnDeviceReset();
        ObserveGameState(20);
        check(!ResolveItemIcon(1u, 0u).valid, "Headless ResolveItemIcon returns invalid cleanly");
        check(!ResolveServerItemIcon(0u, 0u).valid, "Headless ResolveServerItemIcon returns invalid cleanly");
        check(!ResolveSkillForceIcon(1u, 18u).valid, "Headless ResolveSkillForceIcon returns invalid cleanly");
        check(GetCachedEntryCount() == 0u, "Headless calls keep cache empty");

        ImDrawList dl(ImGui::GetDrawListSharedData());
        dl._ResetForNewFrame();
        dl.PushTexture(io.Fonts->TexRef);
        dl.PushClipRect({0.0f, 0.0f}, io.DisplaySize);

        ResolvedIcon invalidIcon{};
        check(!DrawResolvedIcon(&dl, {10.0f, 10.0f}, {42.0f, 42.0f}, invalidIcon),
              "DrawResolvedIcon returns false on invalid icon");
        check(dl.VtxBuffer.Size == 0, "Invalid ResolvedIcon emits zero vertices");

        ResolvedIcon validFake{};
        validFake.texture = static_cast<ImTextureID>(0x23456789u);
        validFake.uv0     = {0.0f, 0.0f};
        validFake.uv1     = {0.03125f, 0.03125f};
        validFake.valid   = true;
        check(DrawResolvedIcon(&dl, {10.0f, 10.0f}, {42.0f, 42.0f}, validFake, IM_COL32_WHITE),
              "DrawResolvedIcon returns true on valid icon");
        check(dl.VtxBuffer.Size == 4 && dl.IdxBuffer.Size == 6,
              "DrawResolvedIcon emits 1 quad (4 verts, 6 indices)");
        int userCallbacks = 0;
        for (int i = 0; i < dl.CmdBuffer.Size; ++i) {
            if (dl.CmdBuffer[i].UserCallback != nullptr) ++userCallbacks;
        }
        check(userCallbacks == 0, "DrawResolvedIcon emits ZERO UserCallbacks");
        UI::NativeIconProvider::Shutdown();
    }
}

} // namespace EtherAtlasTests
