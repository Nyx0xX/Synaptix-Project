#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace synaptix::assets
{
struct MeshFile;
class RfsArchive;
} // namespace synaptix::assets

namespace synaptix::core
{
class Log;
} // namespace synaptix::core

namespace synaptix::data
{
struct LoadedResourceTable;
} // namespace synaptix::data

namespace synaptix::render
{
class ModularCharacterRenderer;
struct ModularPartAsset;
} // namespace synaptix::render

namespace synaptix::app
{
[[nodiscard]] bool DecodeDdsBytesToPart(std::span<const std::uint8_t> rawBytes, render::ModularPartAsset& outPart);

[[nodiscard]] bool ResolveTextureForMesh(const assets::MeshFile& mesh,
                                         const std::vector<assets::RfsArchive>& rfsList,
                                         const std::filesystem::path& texDir,
                                         render::ModularPartAsset& outPart);

void LoadPlayerRacesFromInstall(const std::filesystem::path& clientRoot,
                                const data::LoadedResourceTable* resTable,
                                render::ModularCharacterRenderer& renderer,
                                std::uint32_t& outRacesLoaded,
                                std::uint32_t& outPartsLoaded,
                                core::Log* log = nullptr);
} // namespace synaptix::app
