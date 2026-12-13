#include "TestHarness.h"

#include "assets/Wave9AssetParsers.h"

#include <cmath>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

namespace
{
std::span<const std::uint8_t> BytesOf(const std::string& s) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}
} // namespace

SYN_TEST(Wave9Assets, ScriptTokenLexerAsciiUtf16BomCommentsStringsAndNumbers)
{
    // 1. ASCII script with // comments, quoted strings, hex/decimal/negative floats, comma delimiters (sub_78D160)
    const std::string src =
        "// Header comment\n"
        "SECTION \"Hero Guild\", 42, -3.5, 0x1A // trailing comment\n"
        "NEXT_KEY \"Line Two\"\n";
    const auto asciiRes = LexScriptTokens(BytesOf(src));
    SYN_REQUIRE(asciiRes);
    SYN_CHECK(!asciiRes.Value().hadUtf16LeBom && !asciiRes.Value().hadUtf8Bom);
    const auto& t = asciiRes.Value().tokens;
    SYN_REQUIRE(t.size() == std::size_t(7));
    SYN_CHECK_EQ(t[0].kind, ScriptTokenKind::Identifier);
    SYN_CHECK_EQ(t[0].text, std::string("SECTION"));
    SYN_CHECK_EQ(t[0].line, 2u);
    SYN_CHECK_EQ(t[1].kind, ScriptTokenKind::QuotedString);
    SYN_CHECK_EQ(t[1].text, std::string("Hero Guild"));
    SYN_CHECK_EQ(t[2].kind, ScriptTokenKind::Integer);
    SYN_CHECK_EQ(t[2].intValue, std::int64_t(42));
    SYN_CHECK_EQ(t[3].kind, ScriptTokenKind::Float);
    SYN_CHECK(std::fabs(t[3].floatValue + 3.5) < 1e-6);
    SYN_CHECK_EQ(t[4].kind, ScriptTokenKind::Integer);
    SYN_CHECK_EQ(t[4].intValue, std::int64_t(26));
    SYN_CHECK_EQ(t[5].text, std::string("NEXT_KEY"));
    SYN_CHECK_EQ(t[5].line, 3u);
    SYN_CHECK_EQ(t[6].text, std::string("Line Two"));

    // 2. UTF-16 LE BOM input
    std::vector<std::uint8_t> utf16le{0xFFu, 0xFEu};
    const std::string u16Text = "ITEM \"Sword\" 100\n";
    for (const char ch : u16Text)
    {
        utf16le.push_back(static_cast<std::uint8_t>(ch));
        utf16le.push_back(0x00u);
    }
    const auto u16Res = LexScriptTokens(utf16le);
    SYN_REQUIRE(u16Res);
    SYN_CHECK(u16Res.Value().hadUtf16LeBom);
    SYN_REQUIRE(u16Res.Value().tokens.size() == std::size_t(3));
    SYN_CHECK_EQ(u16Res.Value().tokens[0].text, std::string("ITEM"));
    SYN_CHECK_EQ(u16Res.Value().tokens[1].text, std::string("Sword"));
    SYN_CHECK_EQ(u16Res.Value().tokens[2].intValue, std::int64_t(100));

    // 3. Unterminated string fails cleanly
    const std::string bad = "KEY \"unterminated";
    SYN_CHECK(!LexScriptTokens(BytesOf(bad)).Ok());
}

SYN_TEST(Wave9Assets, PlanetAseGeomObjectParserNativeWindingAndHelpers)
{
    // 1. CPlanetLevel .ASE *GEOMOBJECT mesh parser (sub_8F8A50): verifies TM_POS, vertices, bounds, and (A,C,B) LH winding
    const std::string aseText =
        "*3DSMAX_ASCIIEXPORT 200\n"
        "*GEOMOBJECT {\n"
        "  *NODE_NAME \"Sector01_Floor\"\n"
        "  *NODE_TM {\n"
        "    *TM_POS 10.0 20.0 30.0\n"
        "  }\n"
        "  *MESH {\n"
        "    *MESH_NUMVERTEX 4\n"
        "    *MESH_NUMFACES 2\n"
        "    *MESH_VERTEX_LIST {\n"
        "      *MESH_VERTEX 0 0.0 0.0 0.0\n"
        "      *MESH_VERTEX 1 100.0 0.0 0.0\n"
        "      *MESH_VERTEX 2 100.0 0.0 100.0\n"
        "      *MESH_VERTEX 3 0.0 5.0 100.0\n"
        "    }\n"
        "    *MESH_FACE_LIST {\n"
        "      *MESH_FACE 0: A: 0 B: 1 C: 2 AB: 1 BC: 1 CA: 0\n"
        "      *MESH_FACE 1: A: 0 B: 2 C: 3 AB: 1 BC: 1 CA: 0\n"
        "    }\n"
        "    *MESH_TVERTLIST {\n"
        "      *MESH_TVERT 0 0.0 0.0 0.0\n"
        "      *MESH_TVERT 1 1.0 0.0 0.0\n"
        "    }\n"
        "  }\n"
        "}\n";
    const auto ase = ParsePlanetAseMesh(BytesOf(aseText));
    SYN_REQUIRE(ase);
    SYN_REQUIRE(ase.Value().objects.size() == std::size_t(1));
    const AseGeomObject& obj = ase.Value().objects[0];
    SYN_CHECK_EQ(obj.nodeName, std::string("Sector01_Floor"));
    SYN_CHECK(std::fabs(obj.tmPos.x - 10.0f) < 1e-4f);
    SYN_CHECK(std::fabs(obj.tmPos.z - 30.0f) < 1e-4f);
    SYN_CHECK_EQ(obj.vertices.size(), std::size_t(4));
    SYN_REQUIRE(obj.indices.size() == std::size_t(6));
    // Native sub_8F8A50 swaps B & C -> face 0 (A=0, B=1, C=2) emits (0, 2, 1)
    SYN_CHECK_EQ(obj.indices[0], std::uint16_t(0));
    SYN_CHECK_EQ(obj.indices[1], std::uint16_t(2));
    SYN_CHECK_EQ(obj.indices[2], std::uint16_t(1));
    SYN_CHECK(std::fabs(obj.boundsMax.y - 5.0f) < 1e-4f);
    SYN_CHECK_EQ(obj.tverts.size(), std::size_t(2));

    // 2. Effect camera control script parser (sub_7750A0)
    const std::string camCtrl =
        "%fov 1.25\n"
        "%change_rgb 0.8 0.9 1.0\n"
        "%max_cam_dist 450.0\n"
        "%time 3.5\n"
        "%real_time 1.0\n"
        "%floor_dist 12.5\n";
    const auto ctrl = ParseEffectCameraControlScript(BytesOf(camCtrl));
    SYN_REQUIRE(ctrl);
    SYN_CHECK(ctrl.Value().hasFov && std::fabs(ctrl.Value().fov - 1.25f) < 1e-4f);
    SYN_CHECK(ctrl.Value().hasChangeRgb && std::fabs(ctrl.Value().changeRgb[0] - 0.8f) < 1e-4f);
    SYN_CHECK(ctrl.Value().hasMaxCamDist && std::fabs(ctrl.Value().maxCamDist - 450.0f) < 1e-4f);
    SYN_CHECK(ctrl.Value().hasFloorDist && std::fabs(ctrl.Value().floorDist - 12.5f) < 1e-4f);

    // 3. 6-float pair deduplication (sub_907270) & PlanetWar sector path resolver (sub_8FC6D0)
    const std::vector<VertexPair6F> rawPairs{
        {{1, 2, 3, 0, 0, 1}},
        {{4, 5, 6, 0, 1, 0}},
        {{1.000001f, 2, 3, 0, 0, 1}},
    };
    const DeduplicatedVertexPairs dedup = DeduplicateVertexPairs6F(rawPairs, 1e-4f);
    SYN_CHECK_EQ(dedup.uniqueVertices.size(), std::size_t(2));
    SYN_REQUIRE(dedup.remappedIndices.size() == std::size_t(3));
    SYN_CHECK_EQ(dedup.remappedIndices[0], 0u);
    SYN_CHECK_EQ(dedup.remappedIndices[1], 1u);
    SYN_CHECK_EQ(dedup.remappedIndices[2], 0u);

    const PlanetSectorPaths sp = ResolvePlanetSectorPaths("C:/Client", "Novus", "Crag", "Sec01");
    SYN_CHECK(sp.bspPath.generic_string().ends_with("planetwar/Novus/Crag/Sec01/Sec01.bsp"));
    SYN_CHECK(sp.asePath.generic_string().ends_with("planetwar/Novus/Crag/Sec01/Sec01.ASE"));
    SYN_CHECK(sp.mainMaterialMstPath.generic_string().ends_with("planetwar/Novus/Crag/Sec01/Tex/MainMaterial.mst"));
}
