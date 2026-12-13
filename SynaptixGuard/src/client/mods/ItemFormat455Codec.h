#pragma once

#include "protocol/MountItem455.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Mods {
namespace Item455Codec {

enum class NdItemLayout { Unknown = 0, Sections91 = 91, Sections93 = 93 };

struct NdItemInspection {
  NdItemLayout layout = NdItemLayout::Unknown;
  uint32_t sectionCount = 0;
  std::array<uint32_t, 44> nameCounts{};
  uint32_t mountNameCount = 0;
  uint32_t mountDescCount = 0;
};

struct MountItemEntry {
  uint32_t nativeIndex = 0;
  uint32_t assignedCloakIndex = 0;
  uint32_t clcode = 0;
  uint32_t modelDescriptor = 0;
  uint32_t iconId = 0;
  int32_t origDescId = -1;
  std::string itemCode;
  std::string fallbackDesc;
  std::array<uint8_t, Synaptix::Mount455::kMountItem455RowSize> rawRow{};
  std::array<uint8_t, Synaptix::Mount455::kCloakItem415RowSize> proxyCloakRow{};
};

struct MountItemRegistryData {
  bool itemEdfWas455 = false;
  bool ndItemEdfWas455 = false;
  NdItemLayout ndLayout = NdItemLayout::Unknown;
  uint32_t nativeCloakCount = 0;
  std::array<uint32_t, 46> tableRowCounts{};
  std::array<uint32_t, 44> ndNameCounts{};
  std::vector<MountItemEntry> mounts;
  std::vector<std::array<char, 64>> mountNames;
  std::unordered_map<uint32_t, std::string> descByDescId;
  std::unordered_map<uint32_t, std::string> descByNativeIdx;

  void ClearItemData() {
    itemEdfWas455 = false;
    nativeCloakCount = 0;
    tableRowCounts.fill(0);
    mounts.clear();
  }

  void ClearNdData() {
    ndItemEdfWas455 = false;
    ndLayout = NdItemLayout::Unknown;
    ndNameCounts.fill(0);
    mountNames.clear();
    descByDescId.clear();
    descByNativeIdx.clear();
  }
};

// Detects RF 4.55 Item.edf F1 container (>= 47 F1 tables OR table 1 row_size == 244).
bool IsItemEdf455(const uint8_t *payload, size_t size);

// Converts an RF 4.55 Item.edf decrypted payload in-place format into AoP 4.15
// F1 payload, extracting table 46 MountItem rows into outRegistry and
// synthesizing 244-byte AoP 4.15 Cloak proxy records.
bool ConvertItemEdf455To415(const uint8_t *input, size_t inputSize,
                             std::vector<uint8_t> &outPayload,
                             MountItemRegistryData &outRegistry);

// Inspects an NDItem.edf stream (both 91-section and 93-section variants) and
// extracts per-table Name64 counts without mutating the payload.
bool InspectNdItemEdf(const uint8_t *payload, size_t size,
                      NdItemInspection &outInfo);

// Detects RF 4.55 extended 93-section NDItem.edf stream container.
bool IsNdItemEdf455(const uint8_t *payload, size_t size);

// Processes either 93-section (converts -> 91-section + extracts Mount Names/Descs)
// or 91-section (records counts + populates Mount fallback names/descs).
// Sets outWasConverted to true when outPayload contains a converted 91-section buffer.
bool ProcessNdItemEdf(const uint8_t *input, size_t inputSize,
                      std::vector<uint8_t> &outPayload,
                      MountItemRegistryData &ioRegistry,
                      NdItemInspection &outInfo, bool &outWasConverted);

// Converts an RF 4.55 93-section NDItem.edf decrypted payload into AoP 4.15
// 91-section payload, extracting MountItem Names (sec 44) and MountItem Desc
// (sec 91) into ioRegistry.
bool ConvertNdItemEdf455To415(const uint8_t *input, size_t inputSize,
                               std::vector<uint8_t> &outPayload,
                               MountItemRegistryData &ioRegistry);

// Detects RF 4.55 ItemCombine.edf decrypted payload (block 0 row_size == 128).
bool IsItemCombineEdf455(const uint8_t *payload, size_t size);

// Converts an RF 4.55 ItemCombine.edf decrypted payload (128B/row block 0) to
// AoP 4.15 (124B/row block 0), keeping block 1 unchanged.
bool ConvertItemCombineEdf455To415(const uint8_t *input, size_t inputSize,
                                    std::vector<uint8_t> &outPayload);

// Syncs localized MountItem names (or fallback names from rawRow/itemCode) onto
// synthesized 244-byte Cloak proxy records regardless of load order.
void ApplyMountNamesToRegistry(MountItemRegistryData &ioRegistry);

} // namespace Item455Codec
} // namespace Mods
