#include "TestHarness.h"

#include "render/Wave11RenderParity.h"
#include "render/Wave7PreviewRenderer.h"

#include <array>
#include <cmath>
#include <string_view>
#include <vector>

namespace
{
namespace render = synaptix::render;
namespace core = synaptix::core;
} // namespace

SYN_TEST(RenderParity, Wave11CharacterPoseCacheBroadcastsAurasAndEquipFrameMove)
{
    // 1. CharacterPartPoseCache SaveOrRestore (sub_4422E0 .c:167565) & 7-slot MAU draw (sub_457C70 .c:178919)
    render::CharacterPartPoseCache poseCache;
    std::array<render::PartSlotVisualState, 7> mauSlots{};
    mauSlots[0].bound = true;
    mauSlots[0].meshId = 15601u;
    mauSlots[0].subMeshes.resize(2u);
    mauSlots[0].subMeshes[0].primaryTransform.m[12] = 42.0f;
    mauSlots[0].subMeshes[1].variantTransforms.resize(2u);
    mauSlots[0].subMeshes[1].variantTransforms[1].m[13] = -9.5f;

    SYN_CHECK(poseCache.SaveOrRestore(0u, mauSlots[0].subMeshes, true));
    SYN_CHECK_EQ(poseCache.CachedSubMeshCount(0u), 2u);

    mauSlots[0].subMeshes[0].primaryTransform.m[12] = 0.0f;
    mauSlots[0].subMeshes[1].variantTransforms[1].m[13] = 0.0f;

    std::vector<render::UnitPartDrawEntry> mauDraws;
    const std::uint32_t drawn = render::BindAndDrawUnitPartSlots(mauSlots, poseCache, mauDraws);
    SYN_CHECK_EQ(drawn, 1u);
    SYN_CHECK_EQ(mauDraws.size(), 1u);
    SYN_CHECK(std::abs(mauSlots[0].subMeshes[0].primaryTransform.m[12] - 42.0f) < 0.001f);
    SYN_CHECK(std::abs(mauSlots[0].subMeshes[1].variantTransforms[1].m[13] + 9.5f) < 0.001f);

    // 2. 11-slot CPlayerProc / 7-slot CUnitProc broadcasts (sub_457680..sub_4578A0, sub_459640..sub_459830)
    std::array<render::PartSlotVisualState, 11> playerSlots{};
    playerSlots[0].bound = true;
    playerSlots[6].bound = true;
    playerSlots[10].bound = true;
    SYN_CHECK_EQ(render::BroadcastPartRenderFlags(playerSlots, 256u | 4u), 3u);
    SYN_CHECK((playerSlots[6].renderFlags & 256u) != 0u);
    SYN_CHECK_EQ(render::BroadcastPartAlpha(playerSlots, 0.35f), 3u);
    SYN_CHECK(std::abs(playerSlots[6].alpha - 0.35f) < 0.001f);
    render::PartEnvTintBlock envBlock{};
    envBlock.rawWords[0] = 0xAABBCCDDu;
    SYN_CHECK_EQ(render::BroadcastPartEnvTint(playerSlots, envBlock), 3u);
    SYN_CHECK_EQ(playerSlots[10].envTint.rawWords[0], 0xAABBCCDDu);
    SYN_CHECK_EQ(render::BroadcastPartActionAndEffect(playerSlots, 3, 1u), 3u);
    SYN_CHECK_EQ(render::ClearPartRenderFlags(playerSlots, 4u), 3u);
    SYN_CHECK((playerSlots[6].renderFlags & 4u) == 0u);

    // 3. Talic 7-socket visual evaluation (sub_444B30 .c:168837)
    render::TalicSocketVisualState talic{};
    talic.socketActive = {1u, 1u, 0u, 1u, 0u, 0u, 0u};
    talic.socketTalicKind = {0u, 2u, 0u, 5u, 0u, 0u, 0u};
    render::ApplyEquippedTalicSocketVisuals(talic);
    SYN_CHECK_EQ(talic.activeSocketCount, 3u);
    SYN_CHECK_EQ(talic.appliedModifierMask, (1u << 0u) | (1u << 2u) | (1u << 5u));
    SYN_CHECK(talic.aggregatedGlowStrength > 0.4f);

    // 4. Target ring / race aura attach + transform (sub_449560, sub_4498F0, sub_462220)
    SYN_CHECK_EQ(render::ResolveRaceAuraEffectId(0u), 301400419u);
    SYN_CHECK_EQ(render::ResolveRaceAuraEffectId(2u), 301531491u);
    SYN_CHECK_EQ(render::ResolveRaceAuraEffectId(4u), 301203811u);

    render::TargetAuraAttachmentState aura{};
    SYN_CHECK(render::AttachTargetOrAuraEffect(aura, false, 2u, 301400449u, {0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 10.0f}));
    SYN_CHECK(aura.triggerLockOnCue);
    SYN_CHECK(std::abs(aura.bboxScale - 1.7f) < 0.001f); // clamped lower bound 1.7f
    SYN_CHECK(!render::AttachTargetOrAuraEffect(aura, false, 3u, 999u, {0.0f, 0.0f, 0.0f}, {5.0f, 5.0f, 5.0f}));
    SYN_CHECK(render::UpdateTargetOrAuraTransform(aura, false, {12.0f, 0.0f, -8.0f}, 90.0f, 20.0f));
    SYN_CHECK(std::abs(aura.worldPos.y - (20.0f - 1.7f * 2.0f)) < 0.01f);
    SYN_CHECK(std::abs(aura.indicatorPos.y - (aura.worldPos.y + 1.7f * 14.0f)) < 0.01f);

    // 5. Weapon draw combat mode (sub_450310), CPlayerProc gear attach/fade (sub_456BE0), FrameMove (sub_46F4C0/sub_46FE20)
    render::EquipObjectVisualState weapon6{};
    render::EquipObjectVisualState shield7{};
    weapon6.availableClipMask = 0xFFu;
    shield7.availableClipMask = 0xFFu;
    SYN_CHECK(render::StepWeaponDrawCombatModeVisual(1u, 0u, 60.0f, &weapon6, &shield7));
    SYN_CHECK_EQ(weapon6.actionState, 1);
    SYN_CHECK_EQ(static_cast<int>(weapon6.fadeMode), static_cast<int>(render::EquipVisualFadeMode::FadeIn));

    bool stanceSync = false;
    SYN_CHECK(render::AttachPlayerProcGearAndFade(playerSlots, 27u, true, 9027u, stanceSync));
    SYN_CHECK(stanceSync);
    SYN_CHECK_EQ(playerSlots[10].meshId, 9027u);

    render::GroundDropVisualRuntime runtime{};
    runtime.equip.ownerType = 8;
    runtime.equip.availableClipMask = 0xFFu;
    render::UpdateEquipObjectVisual(runtime.equip, 4);
    runtime.attachedToOwner = true;
    runtime.attachedDropEffectId = 0x50111410u;
    runtime.effectMaxSec = 0.5f;
    render::StepEquipObjectFrame(runtime, 0.6f, {5.0f, 1.0f, 2.0f}, true);
    SYN_CHECK_EQ(runtime.equip.actionState, 3); // MAU 4 -> 3 transition on clip completion
    SYN_CHECK_EQ(runtime.attachedDropEffectId, 0u);

    // 6. CGroundItem 3D render pass (sub_46F1D0 + sub_46EFA0) & DrawFadeScreen pack (sub_89CF40)
    SYN_CHECK_EQ(render::ScreenFadePass::PackFadeArgb(0x00112233u, 0.5f), 0x7F112233u);

    render::GroundItemRenderInput dropInput{};
    dropInput.worldPos = {10.0f, 2.0f, 3.0f};
    dropInput.yawDegrees = 90.0f;
    dropInput.alpha = 0.8f;
    dropInput.itemCategory = 1u;
    dropInput.rarityTier = 2u;
    dropInput.hasTalicShader = true;
    dropInput.dummyLocalOffsets = {core::Vec3{1.0f, 0.0f, 2.0f}, core::Vec3{0.0f, 3.0f, 1.0f}};
    dropInput.talicSlot = {0u, {11u, 12u, 0u}, 0u, {0.0f, 1.0f, 0.0f}, 1.0f, 1.0f, 0xFFFFFFFFu, false};
    float phase30 = 0.0f;
    std::vector<render::VfxQuadInstance> vfx;
    std::vector<render::DynamicPointLight> lights;
    const render::GroundItemRenderOutput dropRes =
        render::BuildGroundItemRenderPass(dropInput, 0.05f, phase30, vfx, lights);
    SYN_CHECK(dropRes.rendered);
    SYN_CHECK(!vfx.empty());
    SYN_CHECK(!lights.empty());

    // 7. CEffectManager 13-slot dummy bone mapper (sub_764C90 .c:562589)
    const std::array<std::string_view, 5> meshBones{"Root", "Effect1", "FIRE3", "Damage2", "Fire6"};
    const render::EffectDummyBoneMap boneMap = render::MapEffectDummyBones(meshBones);
    SYN_CHECK_EQ(boneMap.slots[0], 1u);   // effect1 -> index 1
    SYN_CHECK_EQ(boneMap.slots[1], 0u);   // effect2 unmapped -> critical fallback 0
    SYN_CHECK_EQ(boneMap.slots[2], 0u);   // fire1 unmapped -> critical fallback 0
    SYN_CHECK_EQ(boneMap.slots[4], 2u);   // fire3 -> index 2
    SYN_CHECK_EQ(boneMap.slots[7], 4u);   // fire6 -> index 4
    SYN_CHECK_EQ(boneMap.slots[8], 3u);   // damage2 -> index 3
    SYN_CHECK_EQ(boneMap.slots[9], 255u); // unmapped non-critical stays 255

    // 8. Effect-detail-level magic track culling / whitelist filter (sub_768900 .c:563876)
    const std::uint32_t medExceptionId = (287u << 20u) | (369098752u >> 20u);
    std::vector<std::uint32_t> tracksLow{
        1358041136u,  // whitelisted exact
        301400449u,   // whitelisted lock-on
        0xF0000123u,  // whitelisted system range
        medExceptionId,
        0x50F10001u,  // normal skill effect -> culled at level 0 and 1
    };
    const std::uint16_t levelLow = render::FilterMagicTracksByEffectDetail(1, 0u, tracksLow);
    SYN_CHECK_EQ(levelLow, 0u);
    SYN_CHECK_EQ(tracksLow.size(), 3u);

    std::vector<std::uint32_t> tracksMed{301531522u, medExceptionId, 0x50F10001u};
    const std::uint16_t levelMed = render::FilterMagicTracksByEffectDetail(1, 3u, tracksMed);
    SYN_CHECK_EQ(levelMed, 1u);
    SYN_CHECK_EQ(tracksMed.size(), 2u);

    std::vector<std::uint32_t> tracksHigh{0x50F10001u};
    const std::uint16_t levelHigh = render::FilterMagicTracksByEffectDetail(0, 0u, tracksHigh);
    SYN_CHECK_EQ(levelHigh, 2u);
    SYN_CHECK_EQ(tracksHigh.size(), 1u);
}
