#include "TestHarness.h"
#include "app/Window.h"
#include "core/MathTypes.h"
#include "render/BatchedVfxRenderer.h"
#include "render/PngWriter.h"
#include "render/RenderDevice.h"
#include "render/SceneTarget.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/SpatialGrid.h"

#include <cstdlib>
#include <cstring>

namespace synaptix::world::tests
{
SYN_TEST(CombatSystem, RayPickAndTabTargetExcludeCorpsesAndLocalAvatar)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    CombatSystem combat;

    SpawnDesc localDesc;
    localDesc.kind = EntityKind::Player;
    localDesc.netIndex = 1;
    localDesc.netSerial = 100;
    localDesc.position = {0.0f, 0.0f, 0.0f};
    localDesc.flags = EntityFlag::Alive | EntityFlag::LocalAvatar;
    const EntityId localId = store.Spawn(localDesc);

    SpawnDesc enemyNear;
    enemyNear.kind = EntityKind::Player;
    enemyNear.netIndex = 2;
    enemyNear.netSerial = 201;
    enemyNear.position = {0.0f, 0.0f, 40.0f};
    enemyNear.radius = 10.0f;
    enemyNear.flags = EntityFlag::Alive;
    const EntityId enemyNearId = store.Spawn(enemyNear);

    SpawnDesc enemyFar;
    enemyFar.kind = EntityKind::Monster;
    enemyFar.netIndex = 3;
    enemyFar.netSerial = 202;
    enemyFar.position = {12.0f, 0.0f, 80.0f};
    enemyFar.radius = 10.0f;
    enemyFar.flags = EntityFlag::Alive;
    const EntityId enemyFarId = store.Spawn(enemyFar);

    SpawnDesc corpse;
    corpse.kind = EntityKind::Player;
    corpse.netIndex = 4;
    corpse.netSerial = 203;
    corpse.position = {0.0f, 0.0f, 20.0f};
    corpse.radius = 12.0f;
    corpse.flags = EntityFlag::Corpse;
    (void)store.Spawn(corpse);

    // Ray along +Z should skip corpse at z=20 and local at z=0, hitting enemyNear at z=40.
    const EntityId picked = combat.PickTargetByRay(store, {0.0f, 9.0f, -10.0f}, {0.0f, 0.0f, 1.0f}, 200.0f, localId);
    SYN_CHECK_EQ(picked, enemyNearId);

    // Tab cycle should select enemyNear first, then enemyFar, then wrap back.
    const EntityId tab1 = combat.CycleTabTarget(store, {0.0f, 0.0f, 0.0f}, 0.0f, {});
    SYN_CHECK_EQ(tab1, enemyNearId);
    const EntityId tab2 = combat.CycleTabTarget(store, {0.0f, 0.0f, 0.0f}, 0.0f, tab1);
    SYN_CHECK_EQ(tab2, enemyFarId);

    // Killing enemyNear via [3,23] marks it Corpse and animState=3, excluding it from future targeting.
    combat.SelectTarget(enemyNearId, 201);
    combat.OnActorDie(201, store);
    SYN_CHECK(!combat.SelectedTarget().IsValid());
    const std::uint32_t deadDense = store.DenseIndexOf(enemyNearId);
    SYN_CHECK((store.ConstColumns().flags[deadDense] & EntityFlag::Corpse) != 0);
    SYN_CHECK_EQ(store.ConstColumns().animState[deadDense], 3u);

    const EntityId pickedAfterDie =
        combat.PickTargetByRay(store, {0.0f, 9.0f, -10.0f}, {0.0f, 0.0f, 1.0f}, 200.0f, localId);
    SYN_CHECK(!pickedAfterDie.IsValid());
    (void)grid;
}

SYN_TEST(CombatSystem, CastbarCooldownsBuffsAnd500BotVfxBudget)
{
    EntityStore store;
    SpatialGrid grid(128.0f);
    VfxBudgetConfig cfg{};
    cfg.maxProjectiles = 64;
    cfg.maxBursts = 128;
    cfg.maxGroundLights = 12;
    cfg.maxSpawnsPerFrame = 24;
    cfg.nearRadius = 100.0f;
    cfg.midRadius = 250.0f;

    CombatSystem combat(cfg);
    combat.SetLocalSerial(100);
    combat.SetCameraPosition({0.0f, 0.0f, 0.0f});

    NetWorldSync sync(store, grid);
    sync.SetCombatSystem(&combat);

    SYN_REQUIRE(combat.BeginCast(7, true, 0.5f, 2.0f, {}));
    SYN_CHECK(combat.CurrentCast().active);
    SYN_CHECK(!combat.BeginCast(7, true, 0.5f, 2.0f, {}));
    combat.Step(0.6f);
    SYN_CHECK(!combat.CurrentCast().active);
    SYN_CHECK(combat.CooldownRemaining(7) > 1.0f);

    combat.OnBuffEvent(net::BuffStateEvent{true, 1, 0x1005u, 10, 100});
    SYN_CHECK_EQ(combat.ActiveBuffs().size(), 1u);
    combat.OnBuffEvent(net::BuffStateEvent{false, 0, 0x1005u, 0, 100});
    SYN_CHECK(combat.ActiveBuffs().empty());

    // Spawn 500 entities (half within midRadius, half far beyond midRadius) and fire 500 skill/force attacks.
    for (std::uint32_t i = 0; i < 500; ++i)
    {
        SpawnDesc d;
        d.kind = EntityKind::Player;
        d.netIndex = static_cast<std::uint16_t>(10u + i);
        d.netSerial = 1000u + i;
        d.position = {(i % 2 == 0) ? 40.0f : 600.0f, 0.0f, static_cast<float>(i % 25) * 5.0f};
        d.flags = EntityFlag::Alive;
        (void)store.Spawn(d);
    }

    for (std::uint32_t i = 0; i < 500; ++i)
    {
        net::AttackSkillResult sk{};
        sk.attackerSerial = 1000u + i;
        sk.skillIndex = 12;
        sk.critical = (i % 5 == 0);
        sk.damages.push_back(net::AttackDamageEntry{0, 1000u + ((i + 1) % 500), 1500, false, 0});
        combat.OnAttackSkill(sk, store);
    }

    const VfxTelemetry tel = combat.Telemetry();
    SYN_CHECK(tel.activeParticles <= cfg.maxProjectiles + cfg.maxBursts);
    SYN_CHECK(tel.activeLights <= cfg.maxGroundLights);
    SYN_CHECK(tel.totalCulledByDistance > 0);
    SYN_CHECK(tel.totalCulledByBudget > 0);
}

SYN_TEST(CombatSystem, NativeEffRegistryRibbonSpawnsAndBatchedVfxD3dDebug)
{
    CombatSystem combat;
    if (ctx.AssetRoot().has_value())
    {
        const std::size_t loaded = combat.LoadNativeEffectsFromInstall(*ctx.AssetRoot());
        SYN_CHECK(loaded > 100u);
    }

    // Register deterministic multi-stage native effect (burst + ribbon + ground light + delayed child)
    NativeEffectDef childDef{};
    childDef.effectId = 90002u;
    childDef.tint = {1.0f, 0.90f, 0.35f, 0.95f};
    childDef.size = 18.0f;
    childDef.lifeSec = 0.50f;
    childDef.burstCount = 8u;
    childDef.primaryKind = VfxKind::AreaRing;
    childDef.emitGroundLight = true;
    combat.RegisterNativeEffect(childDef);

    NativeEffectDef parentDef{};
    parentDef.effectId = 90001u;
    parentDef.tint = {0.28f, 0.82f, 1.0f, 0.98f};
    parentDef.size = 14.0f;
    parentDef.lifeSec = 0.80f;
    parentDef.burstCount = 8u;
    parentDef.primaryKind = VfxKind::HitBurst;
    parentDef.emitRibbon = true;
    parentDef.emitGroundLight = true;
    parentDef.childSpawns.emplace_back(0.10f, 90002u);
    combat.RegisterNativeEffect(parentDef);

    combat.SetLocalSerial(1u);
    combat.SetCameraPosition({0.0f, 30.0f, -90.0f});
    combat.EmitNativeEffect(90001u, {-40.0f, 0.0f, 0.0f}, {35.0f, 0.0f, 10.0f}, 1u, 2u);

    bool sawRibbon = false;
    for (const ActiveVfxParticle& p : combat.ActiveParticles())
    {
        if (p.kind == VfxKind::Ribbon)
        {
            sawRibbon = true;
            break;
        }
    }
    SYN_CHECK(sawRibbon);
    SYN_CHECK(!combat.ActiveGroundLights().empty());

    const std::size_t beforeStep = combat.ActiveParticles().size();
    combat.Step(0.12f);
    SYN_CHECK(combat.ActiveParticles().size() >= beforeStep);

    std::vector<render::VfxQuadInstance> instances;
    const auto pushParticle = [&](const ActiveVfxParticle& p)
    {
        if (instances.size() >= render::kMaxBatchedVfxInstances) return;
        render::VfxQuadInstance q{};
        q.x = p.position.x;
        q.y = p.position.y;
        q.z = p.position.z;
        q.size = p.size;
        q.r = p.color[0];
        q.g = p.color[1];
        q.b = p.color[2];
        q.a = p.color[3];
        q.kind = static_cast<std::uint32_t>(p.kind);
        q.progress = std::clamp(p.ageSec / std::max(0.01f, p.lifeSec), 0.0f, 1.0f);
        instances.push_back(q);
    };
    for (const auto& p : combat.ActiveParticles()) pushParticle(p);
    for (const auto& l : combat.ActiveGroundLights()) pushParticle(l);
    SYN_CHECK(!instances.empty());

    core::Log devLog;
    app::WindowDesc wdesc{};
    wdesc.clientWidth = 1920;
    wdesc.clientHeight = 1080;
    wdesc.hidden = true;
    if (auto win = app::Window::Create(wdesc); win)
    {
        render::RenderDeviceDesc rdesc{};
        rdesc.nativeWindow = win.Value()->NativeHandle();
        rdesc.width = win.Value()->ClientWidth();
        rdesc.height = win.Value()->ClientHeight();
        rdesc.enableDebugLayer = true;
        if (auto dev = render::RenderDevice::Create(rdesc, devLog); dev)
        {
            {
                render::BatchedVfxRenderer vfx;
                SYN_REQUIRE(vfx.Initialize(*dev.Value()).Ok());
                const core::Mat4 vp = core::Multiply(
                    core::LookAtLH({0.0f, 45.0f, -110.0f}, {0.0f, 8.0f, 5.0f}, {0.0f, 1.0f, 0.0f}),
                    core::PerspectiveFovLH(1.0471976f, 16.0f / 9.0f, 1.0f, 2000.0f));
                const float clear[4]{0.02f, 0.03f, 0.06f, 1.0f};
                dev.Value()->BeginFrame(clear);
                const auto stats = vfx.Draw(*dev.Value(), vp, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, instances);
                SYN_REQUIRE(stats.Ok());
                SYN_CHECK_EQ(stats.Value().drawCalls, 1u);
                SYN_CHECK_EQ(stats.Value().instancesDrawn, static_cast<std::uint32_t>(instances.size()));

                char* capPath = nullptr;
                std::size_t capLen = 0;
                if (_dupenv_s(&capPath, &capLen, "SYNAPTIX_GM13_VFX_CAPTURE_PATH") == 0 && capPath != nullptr &&
                    *capPath != '\0')
                {
                    std::uint32_t cw = 0;
                    std::uint32_t ch = 0;
                    if (auto px = dev.Value()->CaptureBackBufferRgba(cw, ch); px)
                    {
                        (void)render::WritePng(capPath, cw, ch, px.Value());
                    }
                }
                std::free(capPath);
                SYN_CHECK(dev.Value()->Present(false) != render::RenderDevice::PresentResult::DeviceLost);
            }
            const auto dbg = dev.Value()->DrainDebugMessages();
            SYN_CHECK_EQ(dbg.corruption + dbg.error + dbg.warning, 0u);
        }
        win.Value().reset();
        SYN_CHECK_EQ(render::ReportLiveGraphicsObjects(devLog), 0u);
    }

    // GM-20 approach helper & hotbar tooltip
    core::Vec3 nextPos{};
    SYN_CHECK(CombatSystem::ComputeApproachMove({0.0f, 5.0f, 0.0f}, {100.0f, 5.0f, 0.0f}, 30.0f, 25.0f, nextPos));
    SYN_CHECK(nextPos.x > 24.0f && nextPos.x < 26.0f);
    SYN_CHECK(!CombatSystem::ComputeApproachMove({80.0f, 5.0f, 0.0f}, {100.0f, 5.0f, 0.0f}, 30.0f, 25.0f, nextPos));
    SYN_CHECK(!CombatSystem::FormatAbilityTooltip(1u).empty());

    // Wave-3 counter attack VFX & ClearActorBuffs
    EntityStore store;
    SpatialGrid grid(128.0f);
    combat.OnBuffEvent(net::BuffStateEvent{true, 1u, 90u, 30u, 201u});
    SYN_CHECK(!combat.ActiveBuffs().empty());
    combat.ClearActorBuffs(201u);
    SYN_CHECK(combat.ActiveBuffs().empty());
    combat.NotifyCounterAttack(100u, 201u, store);
    SYN_CHECK_EQ(combat.CounterAttackCount(), 1u);

    // Wave-3 NetWorldSync dispatch for AssistExtendedEvent & CombatExtendedEvent
    NetWorldSync sync(store, grid);
    EndgameSystems eg;
    sync.SetCombatSystem(&combat);
    sync.SetEndgameSystems(&eg);

    net::AssistExtendedEvent buffSync{};
    buffSync.action = net::AssistExtendedEvent::Action::BuffListSync;
    buffSync.dstSerial = 201u;
    buffSync.buffs.push_back(net::AssistExtendedEvent::BuffEntry{77u, 20});
    sync.ApplyEvent(net::ZoneEvent{buffSync});
    SYN_CHECK_EQ(combat.ActiveBuffs().size(), std::size_t{1});

    net::AssistExtendedEvent clearEv{};
    clearEv.action = net::AssistExtendedEvent::Action::ClearOwnerBuff;
    clearEv.dstSerial = 201u;
    sync.ApplyEvent(net::ZoneEvent{clearEv});
    SYN_CHECK(combat.ActiveBuffs().empty());

    net::CombatExtendedEvent counterEv{};
    counterEv.action = net::CombatExtendedEvent::Action::CounterAttack;
    counterEv.attackerSerial = 100u;
    counterEv.targetSerial = 201u;
    sync.ApplyEvent(net::ZoneEvent{counterEv});
    SYN_CHECK_EQ(combat.CounterAttackCount(), 2u);
}
} // namespace synaptix::world::tests
