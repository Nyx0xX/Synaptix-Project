#pragma once

#include "assets/MapFiles.h"
#include "core/Result.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Pure parsers for native RF Online 4.15 .MST material scripts:
// - MainMaterial.mst (sub_8F2930): material table index + optional map fog overrides.
// - <material>.mst   (sub_8F24A0 / sub_8F1960): material flags and layered R3mLayer animation directives.
namespace synaptix::assets
{
// Exact MstMaterialFile::flags bitmasks verified from native sub_8F24A0 (RF_Online_415.bin.c:774245-774310).
inline constexpr std::uint32_t kMstFlagLightMap = 0x00000001u;
inline constexpr std::uint32_t kMstFlagDetailTexture = 0x00000002u;
inline constexpr std::uint32_t kMstFlagSkySunLight = 0x00000004u;
inline constexpr std::uint32_t kMstFlagSkyNight = 0x00000008u;
inline constexpr std::uint32_t kMstFlagSkyDay = 0x00000010u;
inline constexpr std::uint32_t kMstFlagSkyRotateY = 0x00000020u;
inline constexpr std::uint32_t kMstFlagTextureSplatting = 0x00000040u;

struct MstIndexEntry
{
    std::string name;
    std::int32_t index = 0;
};

struct MstMainFile
{
    std::vector<MstIndexEntry> materials;
    bool hasFog = false;
    float fogStart = 0.0f;
    float fogEnd = 0.0f;
    std::array<std::uint8_t, 3> fogColor{0u, 0u, 0u};
    bool fogRange = false;
};

struct MstLayer
{
    std::uint32_t layerIndex = 0;
    std::string mapName;
    std::uint32_t orgFileDay = 0;
    R3mLayer params{}; // Directly compatible with EvaluateR3mLayerAnim()
    float specularFlickerScale = 0.0f;
    float specularFlickerSpeed = 0.0f;
};

struct MstMaterialFile
{
    std::uint32_t flags = 0;
    std::string detailTextureName;
    float detailScale = 1.0f;
    std::uint32_t shaderObjectId = 0;
    std::uint32_t lightObjectId = 0;
    std::vector<MstLayer> layers;
};

[[nodiscard]] core::Result<MstMainFile> ParseMainMaterialMst(std::span<const std::uint8_t> file);
[[nodiscard]] core::Result<MstMaterialFile> ParseMaterialMst(std::span<const std::uint8_t> file);
} // namespace synaptix::assets
