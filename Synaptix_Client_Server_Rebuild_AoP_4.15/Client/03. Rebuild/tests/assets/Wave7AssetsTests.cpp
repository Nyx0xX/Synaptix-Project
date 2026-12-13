#include "TestHarness.h"

#include "assets/SkeletalPose.h"
#include "assets/Wave7AssetHelpers.h"
#include "core/File.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

SYN_TEST(Wave7Assets, ActionAnimSlotResolversMatchNativeIda)
{
    // CPlayerProc::sub_455B90
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionNone), -1);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(0x9000000Eu), -1);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(0x9000000Du), 18);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(0x9000000Cu), 17);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionIdle, 0u, 1u, false), 6);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionIdle, 0u, 1u, true), 16);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionIdle, 0u, 2u, false), 27);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionMove, 0u, 0u, false, false), 21);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionMove, 4u, 2u, false, false), 27);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(kActionMove, 0u, 1u, false, true), -2);
    SYN_CHECK_EQ(ResolvePlayerActionAnimSlot(0xA0000003u), 51); // Emote 3 -> 48 + 3

    // CUnitProc::sub_4587E0 (MAU)
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(kActionIdle), 6);
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(kActionMove, false), 0);
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(kActionMove, true), 1);
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(kActionAttack), 5);
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(kActionDamage), 10);
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(0x90000003u), 11);
    SYN_CHECK_EQ(ResolveUnitActionAnimSlot(0x90000004u), 13);

    // CMonster sub_45D850 & CCrystal sub_45D6B0 / sub_45DA00
    SYN_CHECK_EQ(ResolveMonsterActionAnimSlot(kActionIdle, false), 0);
    SYN_CHECK_EQ(ResolveMonsterActionAnimSlot(kActionIdle, true), 4);
    SYN_CHECK_EQ(ResolveMonsterActionAnimSlot(kActionDamage, false), 14);
    SYN_CHECK_EQ(ResolveMonsterActionAnimSlot(kActionDamage, true), 15);
    SYN_CHECK_EQ(ResolveMonsterActionAnimSlot(kActionDeath, false), 16);
    SYN_CHECK_EQ(ResolveMonsterActionAnimSlot(kActionCorpse, false), 17);
    SYN_CHECK_EQ(ResolveCrystalActionAnimSlot(0x50000000u), 0);
    SYN_CHECK_EQ(ResolveCrystalActionAnimSlot(0x80000000u), 1);
    SYN_CHECK_EQ(ResolveCrystalActionAnimSlot(0x60000006u), 13);
    SYN_CHECK_EQ(ComposeCrystalSkillAnimKey(0x12u, false), 0x000120C0u);
    SYN_CHECK_EQ(ComposeCrystalSkillAnimKey(0x12u, true), 0x000120D0u);
}

SYN_TEST(Wave7Assets, GuildEmblemResolverCreditsParserAndTerrainPortalRaycast)
{
    // 1. Guild emblem 2-layer UV resolution (default 512x256 back / 1024x512 mark, 32x32 tiles)
    {
        const GuildEmblemSpriteResolution res = ResolveGuildEmblemSprites({}, 17, 33, nullptr, 32u);
        SYN_CHECK(res.valid);
        SYN_REQUIRE(res.background.valid && res.mark.valid);
        SYN_CHECK_EQ(res.background.frameIndex, std::size_t(0));
        SYN_CHECK_EQ(res.background.pixelX, 32u); // col 1 (17 % 16)
        SYN_CHECK_EQ(res.background.pixelY, 32u); // row 1 (17 / 16)
        SYN_CHECK_EQ(res.mark.frameIndex, std::size_t(1));
        SYN_CHECK_EQ(res.mark.pixelX, 32u); // col 1 (33 % 32)
        SYN_CHECK_EQ(res.mark.pixelY, 32u); // row 1 (33 / 32)

        const GuildEmblemSpriteResolution none = ResolveGuildEmblemSprites({}, -1, -1, nullptr, 32u);
        SYN_CHECK(!none.valid);
    }

    // 2. Synthetic system/staff.txt parsing (sub_530240)
    {
        const std::string staff =
            "#3WAR NEVER ENDS\n"
            "#\n"
            "#1System_Design\t#0Jung Seung Hyun\n";
        const auto lines = ParseLobbyCreditsStaffTxt(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(staff.data()), staff.size()));
        SYN_REQUIRE(lines);
        SYN_REQUIRE(lines.Value().size() == std::size_t(4));
        SYN_CHECK_EQ(lines.Value()[0].style, 3);
        SYN_CHECK_EQ(lines.Value()[0].text, std::string("WAR NEVER ENDS"));
        SYN_CHECK_EQ(lines.Value()[1].style, -1);
        SYN_CHECK_EQ(lines.Value()[2].style, 1);
        SYN_CHECK_EQ(lines.Value()[2].text, std::string("System Design"));
        SYN_CHECK_EQ(lines.Value()[3].style, 0);
        SYN_CHECK_EQ(lines.Value()[3].text, std::string("Jung Seung Hyun"));
    }

    // 3. Secondary terrain & portal 3D raycast (CLevel sub_8D0410)
    {
        BspFile bsp{};
        bsp.fVertices = {
            {-100.0f, 0.0f, -100.0f}, {100.0f, 0.0f, -100.0f}, {100.0f, 0.0f, 100.0f}, {-100.0f, 0.0f, 100.0f},
        };
        bsp.vertexIds = {0u, 1u, 2u, 3u};
        bsp.faces = {BspFace{4u, 0u}};
        bsp.faceIds = {0u};
        BspMatGroup mg{};
        mg.faceStartId = 0u;
        mg.faceNum = 1u;
        mg.mtlId = 5;
        mg.bbMin = {-100, -1, -100};
        mg.bbMax = {100, 1, 100};
        bsp.matGroups = {mg};

        const std::array<LevelDummyEntry, 1> portals{LevelDummyEntry{5u, "PORTAL_HQ", {0.0f, 20.0f, 0.0f}}};

        // Ray straight down from (0, 100, 0) hits portal sphere (center y=20, r=15 -> top at y=35 -> dist=65) before terrain (dist=100)
        const TerrainPortalRaycastHit portalHit =
            RaycastTerrainAndPortals(bsp, {0.0f, 100.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 500.0f, portals, 15.0f);
        SYN_REQUIRE(portalHit.Hit());
        SYN_CHECK_EQ(portalHit.kind, RaycastHitKind::Portal);
        SYN_CHECK_EQ(portalHit.portalName, std::string_view("PORTAL_HQ"));
        SYN_CHECK(std::fabs(portalHit.distance - 65.0f) < 1e-3f);

        // Ray at (50, 100, 0) misses portal and hits terrain at y=0 (dist=100)
        const TerrainPortalRaycastHit terrainHit =
            RaycastTerrainAndPortals(bsp, {50.0f, 100.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 500.0f, portals, 15.0f);
        SYN_REQUIRE(terrainHit.Hit());
        SYN_CHECK_EQ(terrainHit.kind, RaycastHitKind::Terrain);
        SYN_CHECK_EQ(terrainHit.materialId, std::int16_t(5));
        SYN_CHECK(std::fabs(terrainHit.distance - 100.0f) < 1e-3f);

        // Screen pick ray unprojection check (center pixel of identity invViewProj points along +Z)
        core::Vec3 rayO{}, rayD{};
        SYN_CHECK(BuildScreenPickRay(640.0f, 360.0f, 1280.0f, 720.0f, IdentityMat4(), rayO, rayD));
        SYN_CHECK(std::fabs(rayD.z - 1.0f) < 1e-4f);
    }
}

SYN_TEST(Wave7Assets, LiveInstallEmblemCreditsAndTerrainRaycast)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();

    // 1. Live emblem.spr 2-layer resolution
    {
        const std::filesystem::path embPath = ResolveSpriteImagePath(root, "emblem.spr");
        SYN_REQUIRE(!embPath.empty());
        const auto embBytes = core::ReadFile(embPath);
        SYN_REQUIRE(embBytes);
        const auto spr = ParseSpr(embBytes.Value());
        SYN_REQUIRE(spr);

        const GuildEmblemSpriteResolution res = ResolveGuildEmblemSprites(root, 5, 42, &spr.Value(), 32u);
        SYN_REQUIRE(res.valid && res.background.valid && res.mark.valid);
        SYN_CHECK(res.background.u1 > res.background.u0 && res.mark.u1 > res.mark.u0);
    }

    // 2. Live system/staff.txt & Map/lobby/lobby.cam c_ex01 / c_ex02 credits loader (sub_751970)
    {
        const auto primary = LoadLobbyCreditsBundle(root, true);
        SYN_REQUIRE(primary);
        SYN_CHECK(primary.Value().lines.size() > 20u);
        SYN_CHECK(primary.Value().hasCamera);
        SYN_CHECK_EQ(primary.Value().cameraName, std::string("c_ex01"));

        const auto secondary = LoadLobbyCreditsBundle(root, false);
        SYN_REQUIRE(secondary);
        SYN_CHECK(secondary.Value().hasCamera);
        SYN_CHECK_EQ(secondary.Value().cameraName, std::string("c_ex02"));
        SYN_CHECK(primary.Value().cameraIndex != secondary.Value().cameraIndex);
    }

    // 3. Live terrain raycast against shipped accretia.bsp
    {
        const auto bspBytes = core::ReadFile(root / "Map" / "accretia" / "accretia.bsp");
        SYN_REQUIRE(bspBytes);
        const auto bsp = ParseBsp(bspBytes.Value());
        SYN_REQUIRE(bsp);

        core::Vec3 probe{};
        bool foundProbe = false;
        for (const BspMatGroup& mg : bsp.Value().matGroups)
        {
            if (mg.faceNum == 0u || mg.faceStartId >= bsp.Value().faceIds.size()) continue;
            const std::uint32_t fId = bsp.Value().faceIds[mg.faceStartId];
            if (fId >= bsp.Value().faces.size()) continue;
            const BspFace& face = bsp.Value().faces[fId];
            if (face.vertexCount < 3u || face.vertexStartId + 3u > bsp.Value().vertexIds.size()) continue;
            const core::Vec3& v0 = bsp.Value().fVertices[bsp.Value().vertexIds[face.vertexStartId + 0u]];
            const core::Vec3& v1 = bsp.Value().fVertices[bsp.Value().vertexIds[face.vertexStartId + 1u]];
            const core::Vec3& v2 = bsp.Value().fVertices[bsp.Value().vertexIds[face.vertexStartId + 2u]];
            if (std::fabs((v2.x - v0.x) * (v1.z - v0.z) - (v2.z - v0.z) * (v1.x - v0.x)) > 2.0f)
            {
                probe = {(v0.x + v1.x + v2.x) / 3.0f, (v0.y + v1.y + v2.y) / 3.0f + 100.0f,
                         (v0.z + v1.z + v2.z) / 3.0f};
                foundProbe = true;
                break;
            }
        }
        SYN_REQUIRE(foundProbe);

        const TerrainPortalRaycastHit hit =
            RaycastTerrainAndPortals(bsp.Value(), probe, {0.0f, -1.0f, 0.0f}, 1000.0f);
        SYN_REQUIRE(hit.Hit());
        SYN_CHECK_EQ(hit.kind, RaycastHitKind::Terrain);
        SYN_CHECK(hit.distance > 0.0f && hit.distance < 500.0f);
    }
}
