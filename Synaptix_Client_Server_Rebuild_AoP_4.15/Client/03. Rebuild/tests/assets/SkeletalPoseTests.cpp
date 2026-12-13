#include "TestHarness.h"
#include "assets/SkeletalPose.h"

#include <array>
#include <cmath>

using namespace synaptix;

SYN_TEST(SkeletalPose, BindPoseEvaluatesToIdentityAndAnimatesChildren)
{
    assets::Skeleton skel;
    assets::Bone root{};
    root.record.name = "Bip01";
    root.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    root.record.worldMatrix = root.record.localMatrix;
    root.parent = -1;

    assets::Bone child{};
    child.record.name = "Bip01_Hand";
    child.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 0, 0, 1};
    child.record.worldMatrix = child.record.localMatrix;
    child.parent = 0;

    skel.bones.push_back(root);
    skel.bones.push_back(child);

    const assets::BoundSkeleton bound = assets::BuildBoundSkeleton(skel);
    std::vector<core::Mat4> scratch(2);
    std::vector<core::Mat4> skins(2);

    assets::EvaluateSkeletonSkinMatrices(bound, nullptr, nullptr, 0.0f, scratch, skins);
    SYN_CHECK(std::abs(skins[0].m[0] - 1.0f) < 1e-4f);
    SYN_CHECK(std::abs(skins[1].m[12]) < 1e-4f);

    assets::AnimationFile anim;
    assets::AnimationTrack tr{};
    tr.name = "bip01";
    tr.maxTick = 160;
    tr.position.push_back({0.0f, 0.0f, 0.0f, 0});
    tr.position.push_back({20.0f, 0.0f, 0.0f, 160});
    anim.tracks.push_back(tr);

    const assets::BoundAnimation boundAnim = assets::BindAnimationToSkeleton(skel, anim);
    SYN_CHECK_EQ(boundAnim.trackIndexPerBone[0], 0);
    SYN_CHECK_EQ(boundAnim.trackIndexPerBone[1], -1);

    assets::EvaluateSkeletonSkinMatrices(bound, &anim, &boundAnim, 80.0f, scratch, skins);
    SYN_CHECK(std::abs(skins[0].m[12] - 10.0f) < 1e-3f);
    SYN_CHECK(std::abs(skins[1].m[12] - 10.0f) < 1e-3f);
}

SYN_TEST(SkeletalPose, BlendedCrossfadeEndpointsTranslationLerpAndRotationSlerp)
{
    assets::Skeleton skel;
    assets::Bone root{};
    root.record.name = "Bip01";
    root.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    root.record.worldMatrix = root.record.localMatrix;
    root.parent = -1;

    assets::Bone child{};
    child.record.name = "Bip01_Arm";
    child.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 0, 0, 1};
    child.record.worldMatrix = child.record.localMatrix;
    child.parent = 0;

    skel.bones.push_back(root);
    skel.bones.push_back(child);

    const assets::BoundSkeleton bound = assets::BuildBoundSkeleton(skel);

    // Clip A: identity rotation, translation (0, 0, 0)
    assets::AnimationFile animA;
    assets::AnimationTrack trA{};
    trA.name = "Bip01";
    trA.maxTick = 160;
    trA.rotation.push_back({0.0f, 0.0f, 0.0f, 1.0f, 0});
    trA.position.push_back({0.0f, 0.0f, 0.0f, 0});
    animA.tracks.push_back(trA);

    // Clip B: 90-degree Z rotation (antipodal negative sign tested to verify shortest-arc slerp), translation (20, 4, 0)
    constexpr float kHalfSqrt2 = 0.70710678f;
    assets::AnimationFile animB;
    assets::AnimationTrack trB{};
    trB.name = "Bip01";
    trB.maxTick = 160;
    trB.rotation.push_back({0.0f, 0.0f, -kHalfSqrt2, -kHalfSqrt2, 0});
    trB.position.push_back({20.0f, 4.0f, 0.0f, 0});
    animB.tracks.push_back(trB);

    const assets::BoundAnimation boundA = assets::BindAnimationToSkeleton(skel, animA);
    const assets::BoundAnimation boundB = assets::BindAnimationToSkeleton(skel, animB);

    std::vector<core::Mat4> scratch(2);
    std::vector<core::Mat4> refA(2);
    std::vector<core::Mat4> refB(2);
    std::vector<core::Mat4> blended(2);

    assets::EvaluateSkeletonSkinMatrices(bound, &animA, &boundA, 0.0f, scratch, refA);
    assets::EvaluateSkeletonSkinMatrices(bound, &animB, &boundB, 0.0f, scratch, refB);

    // alpha <= 0 matches animA exactly
    assets::EvaluateBlendedSkeletonSkinMatrices(bound, &animA, &boundA, 0.0f, &animB, &boundB, 0.0f, -0.25f, scratch,
                                                blended);
    for (int k = 0; k < 16; ++k)
    {
        SYN_CHECK(std::abs(blended[0].m[k] - refA[0].m[k]) < 1e-4f);
        SYN_CHECK(std::abs(blended[1].m[k] - refA[1].m[k]) < 1e-4f);
    }

    // alpha >= 1 matches animB exactly
    assets::EvaluateBlendedSkeletonSkinMatrices(bound, &animA, &boundA, 0.0f, &animB, &boundB, 0.0f, 1.5f, scratch,
                                                blended);
    for (int k = 0; k < 16; ++k)
    {
        SYN_CHECK(std::abs(blended[0].m[k] - refB[0].m[k]) < 1e-4f);
        SYN_CHECK(std::abs(blended[1].m[k] - refB[1].m[k]) < 1e-4f);
    }

    // alpha = 0.5: midpoint translation (10, 2, 0) and exact 45-degree Z rotation (cos(45)=sin(45)=sqrt(2)/2)
    assets::EvaluateBlendedSkeletonSkinMatrices(bound, &animA, &boundA, 0.0f, &animB, &boundB, 0.0f, 0.5f, scratch,
                                                blended);
    SYN_CHECK(std::abs(blended[0].m[12] - 10.0f) < 1e-3f);
    SYN_CHECK(std::abs(blended[0].m[13] - 2.0f) < 1e-3f);
    SYN_CHECK(std::abs(blended[0].m[0] - kHalfSqrt2) < 1e-3f);
    SYN_CHECK(std::abs(blended[0].m[5] - kHalfSqrt2) < 1e-3f);
    SYN_CHECK(std::abs(std::abs(blended[0].m[1]) - kHalfSqrt2) < 1e-3f);
    // Child bone inherits parent rotation + translation cleanly
    SYN_CHECK(std::abs(blended[1].m[0] - kHalfSqrt2) < 1e-3f);

    // Null animA blends cleanly from bind pose toward animB
    assets::EvaluateBlendedSkeletonSkinMatrices(bound, nullptr, nullptr, 0.0f, &animB, &boundB, 0.0f, 0.5f, scratch,
                                                blended);
    SYN_CHECK(std::abs(blended[0].m[12] - 10.0f) < 1e-3f);
    SYN_CHECK(std::abs(blended[0].m[0] - kHalfSqrt2) < 1e-3f);
}

SYN_TEST(SkeletalPose, EvaluateTrackAlphaMatchesNative)
{
    assets::AnimationTrack empty{};
    SYN_CHECK(std::abs(assets::EvaluateTrackAlpha(empty, 0.0f) - 1.0f) < 1e-5f);

    assets::AnimationTrack single{};
    single.alpha.push_back({0.4f, 160});
    SYN_CHECK(std::abs(assets::EvaluateTrackAlpha(single, 0.0f) - 0.4f) < 1e-5f);

    assets::AnimationTrack tr{};
    tr.maxTick = 320;
    tr.alpha.push_back({1.0f, 0});
    tr.alpha.push_back({0.2f, 160});
    tr.alpha.push_back({0.8f, 320});
    SYN_CHECK(std::abs(assets::EvaluateTrackAlpha(tr, 0.0f) - 1.0f) < 1e-5f);
    SYN_CHECK(std::abs(assets::EvaluateTrackAlpha(tr, 80.0f) - 0.6f) < 1e-4f);
    SYN_CHECK(std::abs(assets::EvaluateTrackAlpha(tr, 240.0f) - 0.5f) < 1e-4f);
}

SYN_TEST(SkeletalPose, AniEventTriggerTicksAndLoopWrap)
{
    // Native sub_5E4030 converts Resource.edf animation event frames via `tick = 160 * frame + 160`.
    SYN_CHECK(std::abs(assets::ConvertAniEventFrameToTick(0u) - 160.0f) < 1e-4f);
    SYN_CHECK(std::abs(assets::ConvertAniEventFrameToTick(4u) - 800.0f) < 1e-4f);

    const std::array<float, 3> events{
        assets::ConvertAniEventFrameToTick(0u), // 160
        assets::ConvertAniEventFrameToTick(2u), // 480
        assets::ConvertAniEventFrameToTick(4u), // 800
    };
    std::vector<std::size_t> fired;

    // Normal forward advance crosses tick 160 only.
    assets::CollectTriggeredAnimationEvents(0.0f, 320.0f, 800.0f, events, fired);
    SYN_REQUIRE(fired.size() == std::size_t(1));
    SYN_CHECK_EQ(fired[0], std::size_t(0));

    // Stepping from exact boundary 160 -> 480 does not re-fire 160, fires 480.
    assets::CollectTriggeredAnimationEvents(160.0f, 480.0f, 800.0f, events, fired);
    SYN_REQUIRE(fired.size() == std::size_t(1));
    SYN_CHECK_EQ(fired[0], std::size_t(1));

    // Loop wrap-around from 640 -> 200 (maxTick = 800) fires 800 (tail) and 160 (head).
    assets::CollectTriggeredAnimationEvents(640.0f, 200.0f, 800.0f, events, fired);
    SYN_REQUIRE(fired.size() == std::size_t(2));
    SYN_CHECK_EQ(fired[0], std::size_t(0));
    SYN_CHECK_EQ(fired[1], std::size_t(2));
}

SYN_TEST(SkeletalPose, Wave5EntityBoundsAtTickAndRayPicking)
{
    // 1. Authored .BBX (3ds Max Z-up) -> D3D Y-up swap + animated root motion + ray pick
    assets::BoundingBoxFile bbx{};
    bbx.name = "BALLISTA";
    bbx.min = {-12.0f, -12.0f, 0.0f};
    bbx.max = {12.0f, 12.0f, 34.0f};

    assets::Skeleton skel;
    assets::Bone root{};
    root.record.name = "Bip01";
    root.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    root.record.worldMatrix = root.record.localMatrix;
    root.record.boundsMin = {-4.0f, -4.0f, 0.0f};
    root.record.boundsMax = {4.0f, 4.0f, 10.0f};
    root.parent = -1;
    skel.bones.push_back(root);

    assets::AnimationFile anim;
    assets::AnimationTrack tr{};
    tr.name = "Bip01";
    tr.maxTick = 160;
    tr.position.push_back({0.0f, 0.0f, 0.0f, 0});
    tr.position.push_back({20.0f, 0.0f, 0.0f, 160});
    anim.tracks.push_back(tr);

    const assets::EntityBoundsSample staticBbx = assets::EvaluateEntityBoundsAtTick(&bbx, nullptr, nullptr, 0.0f);
    SYN_REQUIRE(staticBbx.valid && staticBbx.fromBbx && !staticBbx.animated);
    SYN_CHECK(std::abs(staticBbx.max.y - 34.0f) < 1e-4f);
    SYN_CHECK(std::abs(staticBbx.center.y - 17.0f) < 1e-4f);

    const assets::EntityBoundsSample animBbx = assets::EvaluateEntityBoundsAtTick(&bbx, &skel, &anim, 80.0f);
    SYN_REQUIRE(animBbx.valid && animBbx.fromBbx && animBbx.animated);
    SYN_CHECK(std::abs(animBbx.center.x - 10.0f) < 1e-3f);
    SYN_CHECK(std::abs(animBbx.min.x + 2.0f) < 1e-3f);
    SYN_CHECK(std::abs(animBbx.max.x - 22.0f) < 1e-3f);

    // 2. Fallback .BN-only bounds (bbx == nullptr, sub_919F60) with world transform
    core::Mat4 world = assets::IdentityMat4();
    world.m[12] = 100.0f;
    world.m[13] = 5.0f;
    world.m[14] = -50.0f;
    const assets::EntityBoundsSample bnFallback =
        assets::EvaluateEntityBoundsAtTick(nullptr, &skel, &anim, 80.0f, true, &world);
    SYN_REQUIRE(bnFallback.valid && !bnFallback.fromBbx && bnFallback.animated);
    SYN_CHECK(std::abs(bnFallback.center.x - 110.0f) < 1e-3f);
    SYN_CHECK(std::abs(bnFallback.min.y - 5.0f) < 1e-3f);
    SYN_CHECK(std::abs(bnFallback.max.y - 15.0f) < 1e-3f);

    // 3. Ray-AABB picking (hit, miss, interior origin, opposite direction)
    float hitT = -1.0f;
    SYN_CHECK(assets::IntersectRayEntityBounds({110.0f, 10.0f, -100.0f}, {0.0f, 0.0f, 1.0f}, bnFallback, hitT));
    SYN_CHECK(std::abs(hitT - 46.0f) < 1e-3f); // front face at z = -54
    SYN_CHECK(!assets::IntersectRayEntityBounds({110.0f, 10.0f, -100.0f}, {0.0f, 0.0f, -1.0f}, bnFallback, hitT));
    SYN_CHECK(!assets::IntersectRayEntityBounds({110.0f, 40.0f, -100.0f}, {0.0f, 0.0f, 1.0f}, bnFallback, hitT));
    SYN_CHECK(assets::IntersectRayEntityBounds({110.0f, 10.0f, -50.0f}, {0.0f, 0.0f, 1.0f}, bnFallback, hitT));
    SYN_CHECK(std::abs(hitT) < 1e-5f);
}
