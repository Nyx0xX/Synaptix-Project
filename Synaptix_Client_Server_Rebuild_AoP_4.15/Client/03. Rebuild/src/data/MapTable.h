#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::data
{
inline constexpr std::size_t kMapPortalStride = 288;
inline constexpr std::size_t kMapPortalExtraCountOffset = 237;
inline constexpr std::size_t kMapPortalMaxLinks = 8;
inline constexpr std::uint32_t kInvalidMapPortalIndex = 0xFFFFFFFFu;
inline constexpr std::size_t kMapRecord96Stride = 96;
inline constexpr std::size_t kMapRecord84Stride = 84;
inline constexpr std::size_t kMapTailBytes = 76;

struct MapPortal
{
    std::span<const std::uint8_t> record; // 288 bytes from Map.edf
    std::string_view name; // char[64] from NDMap.edf
    std::span<const std::uint8_t> extra; // 8 * record[237] bytes from Map.edf
};

struct MapPortalLink
{
    std::uint32_t destMapIndex = kInvalidMapPortalIndex;
    std::uint32_t destPortalIndex = kInvalidMapPortalIndex;
};

// Decoded 288-byte MapPortal record (RF_Online_415.bin.c:558601-558648, :154055-154190, :328385-328408).
struct MapPortalInfo
{
    bool valid = false;
    std::uint32_t mapIndex = 0;                       // @0
    std::uint32_t portalIndex = 0;                    // @4
    std::array<float, 3> bboxMin{};                   // @8 float[3]
    std::array<float, 3> bboxMax{};                   // @20 float[3]
    std::array<float, 3> position{};                  // @80 float[3] (translation from @32 worldMatrix[16])
    std::uint32_t portalType = 0;                     // @96 (0=Road, 1=Warp, ...)
    bool usable = false;                              // @100 u32 bUsable != 0
    std::uint8_t raceMask = 0;                        // Bitmask from @104..108 raceUsable[5] (BM,BF,CM,CF,Acc)
    std::array<std::uint8_t, 5> raceUsable{};         // Raw @104..108
    std::string_view code;                            // @109 char[64] szPortalCode
    std::string_view name;                            // NDMap.edf char[64] (fallback @173 char[64])
    std::uint8_t linkCount = 0;                       // @237 u8 linkCount
    std::uint8_t decodedLinkCount = 0;                // Entries populated in links[0..decodedLinkCount-1]
    std::array<MapPortalLink, kMapPortalMaxLinks> links{};
    std::uint32_t destMapIndex = kInvalidMapPortalIndex;    // First link's destMapIndex (if any)
    std::uint32_t destPortalIndex = kInvalidMapPortalIndex; // First link's destPortalIndex (if any)
    std::string_view destMapCode;                     // Populated by MapTable::DecodePortal when destMapIndex is in range
    std::int32_t minLevel = -1;                       // @244 (-1 = none)
    std::int32_t maxLevel = -1;                       // @248 (-1 = none)
    std::uint8_t reqItemCount = 0;                    // @252
    bool showOnHud = false;                           // @272 u32 bShowOnHud != 0
};

[[nodiscard]] MapPortalInfo DecodeMapPortal(const MapPortal& portal) noexcept;

struct MapEntry
{
    std::uint32_t index = 0;
    std::string_view code; // char[32]
    std::string_view name; // NDMap char[64]
    std::string_view bspPath; // char[128]
    std::string_view minimapSprite; // char[128]
    std::uint16_t word = 0;
    std::vector<MapPortal> portals;
    std::uint32_t records96Count = 0;
    std::span<const std::uint8_t> records96;
    std::uint32_t records84Count = 0;
    std::span<const std::uint8_t> records84;
    std::vector<std::string_view> records84Names; // NDMap char[64] each
    std::span<const std::uint8_t> tail; // 76 bytes
};

struct MapAreaSub
{
    std::array<std::uint32_t, 4> values{};
    std::string_view text; // NDMap
};

struct MapArea
{
    std::uint32_t value0 = 0;
    std::uint32_t value1 = 0;
    std::string_view name;
    std::vector<MapAreaSub> subs;
    std::span<const std::uint8_t> blob;
};

struct MapAreaBlock
{
    std::uint32_t ndWord = 0; // the NDMap u32 read with the area count; native ignores it
    std::vector<MapArea> areas;
};

// Map.edf + NDMap.edf (sub_75C490, RF_Online_415.bin.c:558564-558699; area blocks sub_74A8C0 :549298-549338).
// Both payloads are read in lock-step and must each be consumed exactly; the map counts must be equal. No map
// count is required (the shipped files hold 37; the 4.15 loader compares against 60). Views point into both
// payloads, which must outlive this object.
class MapTable
{
public:
    [[nodiscard]] static core::Result<MapTable> Parse(std::span<const std::uint8_t> mapPayload,
                                                      std::span<const std::uint8_t> ndMapPayload);

    [[nodiscard]] std::size_t MapCount() const noexcept { return maps_.size(); }
    [[nodiscard]] const MapEntry& Map(std::size_t index) const noexcept { return maps_[index]; }
    [[nodiscard]] const MapEntry* FindMapByIndex(std::uint32_t mapIndex) const noexcept;
    [[nodiscard]] std::optional<std::size_t> FindByCode(std::string_view code) const noexcept;
    [[nodiscard]] MapPortalInfo DecodePortal(std::size_t mapIndex, std::size_t portalIndex) const noexcept;
    [[nodiscard]] const MapAreaBlock& AreaBlock(std::size_t which) const noexcept { return areaBlocks_[which & 1]; }

private:
    std::vector<MapEntry> maps_;
    std::array<MapAreaBlock, 2> areaBlocks_{};
};

struct LoadedMapTable
{
    EdfDecoded map;
    EdfDecoded ndMap;
    MapTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedMapTable>> LoadMapTable(const std::filesystem::path& mapPath,
                                                                         const std::filesystem::path& ndMapPath);
} // namespace synaptix::data
