#include "TestHarness.h"

#include "app/InteractivePlaySession.h"
#include "assets/Wave8AssetParity.h"
#include "audio/AudioEngine.h"
#include "core/Purifier.h"
#include "data/tables/Wave8EdfTables.h"
#include "net/codecs/ServerErrorsWave8.h"
#include "render/Wave8RenderParity.h"
#include "ui/UiSystem.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/PlanetWar.h"

#include <cmath>
#include <vector>

SYN_TEST(PlaySession, Wave8FullEndToEndIntegrationParity)
{
    // 1. Screen-quake 1D Perlin/value noise (sub_8B61E0)
    synaptix::app::PlayCamera cam;
    const synaptix::core::Vec3 baseEye = cam.ComputeEye({0.0f, 0.0f, 0.0f});
    cam.TriggerScreenQuake(5.0f, 0.4f, 0.15f);
    cam.StepScreenQuake(0.05f);
    const synaptix::core::Vec3 shakenEye = cam.ComputeEye({0.0f, 0.0f, 0.0f});
    SYN_CHECK(std::abs(shakenEye.x - baseEye.x) > 0.0f || std::abs(shakenEye.y - baseEye.y) > 0.0f);

    // 2. Purifier chat & name filter
    synaptix::core::Purifier purifier;
    purifier.AddBannedWord("badword");
    const auto purRes = purifier.PurifyText("hello badword world");
    SYN_CHECK(purRes.containsProfanity);
    SYN_CHECK_EQ(static_cast<int>(purifier.ValidateName("GoodHero")),
                 static_cast<int>(synaptix::core::PurifierNameStatus::Valid));

    // 3. BspCollision::FindPath + PlanetWar + CombatSystem::StepMagicTracks
    synaptix::world::BspCollision col;
    std::vector<synaptix::core::Vec3> verts{{0, 0, 0}, {100, 0, 0}, {100, 0, 100}, {0, 0, 100}};
    std::vector<std::uint32_t> vIds{0, 1, 2, 0, 2, 3};
    synaptix::world::CollisionFace f0{{0, 1, 0}, 0, 0, 3, false};
    synaptix::world::CollisionFace f1{{0, 1, 0}, 0, 3, 3, false};
    synaptix::assets::BspLeaf leaf{};
    leaf.faceStartId = 0;
    leaf.faceNum = 2;
    col.BuildSynthetic(verts, vIds, {f0, f1}, {}, {leaf}, {0, 1});
    std::vector<synaptix::core::Vec3> waypoints;
    SYN_CHECK(col.FindPath({10.0f, 0.0f, 10.0f}, {80.0f, 0.0f, 80.0f}, waypoints));
    col.SmoothPathWaypoints(waypoints);
    SYN_CHECK(!waypoints.empty());

    synaptix::world::PlanetWarManager pw;
    SYN_CHECK(pw.LoadSyntheticWldAndPla("Novus", {2, 1, 2}, {1, 2, 3, 4}, {0, 0, 0}, 500.0f).Ok());
    (void)pw.StepStreaming({100.0f, 0.0f, 100.0f});
    SYN_CHECK(pw.LoadedZoneCount() >= 1u);

    synaptix::world::CombatSystem combat;
    SYN_CHECK(combat.AttachMagicTrack(1u, 0u, 100u, 1.0f));
    combat.StepMagicTracks(0.25f);

    // 4. Render Wave 8: CAniObject + WorldBlockStreamer + CR3Sky
    std::vector<synaptix::render::AniObjectEventState> aniObjs{
        synaptix::render::AniObjectEventState{1u, 10, 0x2000u, 30, 0.0f, false}};
    SYN_CHECK(synaptix::render::TriggerAniObjectEvent(aniObjs, 10, 1u));
    synaptix::render::StepAniObjectEvents(aniObjs, 0.1f);
    SYN_CHECK(aniObjs[0].currentFrame > 0.0f);
    const auto sky = synaptix::render::ComputeSkyHemisphereAndAmbient(synaptix::render::SkyAtmosphereParams{});
    SYN_CHECK(sky.hemisphereAmbient.x >= 0.0f);

    // 5. Assets & Audio Wave 8: RTMovie + EventSoundTable
    synaptix::assets::RtMovieScript script{};
    script.cues.push_back(synaptix::assets::RtMovieCue{synaptix::assets::RtMovieCueKind::Sound, 1.0f, 273002u});
    synaptix::audio::AudioEngine audio;
    SYN_CHECK_EQ(audio.BindMovieScriptSoundCues(script), std::size_t(1));
    std::vector<synaptix::data::EventSoundEntry> emptyEsEntries;
    SYN_CHECK_EQ(audio.BindEventSoundTable(emptyEsEntries), std::size_t(0));

    // 6. Net Wave 8: ServerErrorsWave8 & UI Wave 8 action enum
    const auto errSpec = synaptix::net::ResolveDungeonError(1u);
    SYN_CHECK(errSpec.stringId != 0u);
    synaptix::ui::UiAction act{true, synaptix::ui::UiActionKind::DailyToolClaim, 0u, 0u};
    SYN_CHECK_EQ(static_cast<int>(act.kind), static_cast<int>(synaptix::ui::UiActionKind::DailyToolClaim));
}
