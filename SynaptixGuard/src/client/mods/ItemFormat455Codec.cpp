#include "mods/ItemFormat455Codec.h"
#include <algorithm>
#include <cstring>

namespace Mods {
namespace Item455Codec {
namespace {

uint16_t ReadU16(const uint8_t *p) {
  uint16_t v = 0;
  memcpy(&v, p, sizeof(v));
  return v;
}

uint32_t ReadU32(const uint8_t *p) {
  uint32_t v = 0;
  memcpy(&v, p, sizeof(v));
  return v;
}

int32_t ReadI32(const uint8_t *p) {
  int32_t v = 0;
  memcpy(&v, p, sizeof(v));
  return v;
}

void AppendU16(std::vector<uint8_t> &buf, uint16_t v) {
  const uint8_t bytes[2] = {static_cast<uint8_t>(v & 0xFFu),
                            static_cast<uint8_t>((v >> 8) & 0xFFu)};
  buf.insert(buf.end(), bytes, bytes + 2);
}

void AppendU32(std::vector<uint8_t> &buf, uint32_t v) {
  const uint8_t bytes[4] = {
      static_cast<uint8_t>(v & 0xFFu),
      static_cast<uint8_t>((v >> 8) & 0xFFu),
      static_cast<uint8_t>((v >> 16) & 0xFFu),
      static_cast<uint8_t>((v >> 24) & 0xFFu),
  };
  buf.insert(buf.end(), bytes, bytes + 4);
}

struct F1Block {
  uint16_t f1Id = 0;
  uint32_t length = 0;
  size_t bodyOffset = 0;
  bool isTable = false;
  uint32_t count = 0;
  uint32_t rowSize = 0;
};

bool ParseF1Blocks(const uint8_t *data, size_t size,
                   std::vector<F1Block> &outBlocks, size_t &outTableCount,
                   uint32_t &outTable1RowSize) {
  outBlocks.clear();
  outTableCount = 0;
  outTable1RowSize = 0;
  if (!data || size < 10)
    return false;

  size_t pos = 0;
  while (pos + 10 <= size) {
    const uint16_t f1Id = ReadU16(data + pos);
    const uint32_t length = ReadU32(data + pos + 2);
    const uint32_t ownOffset = ReadU32(data + pos + 6);
    if ((f1Id >> 8) != 0xF1u || ownOffset != pos ||
        static_cast<uint64_t>(pos) + 10ull + length > size) {
      break;
    }

    F1Block blk;
    blk.f1Id = f1Id;
    blk.length = length;
    blk.bodyOffset = pos + 10;

    if (length >= 8) {
      const uint32_t count = ReadU32(data + blk.bodyOffset);
      const uint32_t rowSize = ReadU32(data + blk.bodyOffset + 4);
      const uint64_t expectedLen =
          static_cast<uint64_t>(count) * static_cast<uint64_t>(rowSize) + 8ull;
      if (expectedLen == length && f1Id != 0xF130u) {
        blk.isTable = true;
        blk.count = count;
        blk.rowSize = rowSize;
        if (outBlocks.size() == 1) {
          outTable1RowSize = rowSize;
        }
        ++outTableCount;
      }
    }

    outBlocks.push_back(blk);
    pos = blk.bodyOffset + length;
  }

  return !outBlocks.empty() && pos == size;
}

uint32_t ConvertedRowSizeFor415(size_t tableIdx, uint32_t srcRowSize) {
  switch (tableIdx) {
  case 1:
  case 2:
  case 3:
  case 4:
  case 5:
  case 7:
    return (srcRowSize == 244) ? 240u : srcRowSize;
  case 8:
    return (srcRowSize == 248) ? 244u : srcRowSize;
  case 11:
    return (srcRowSize == 240) ? 232u : srcRowSize;
  case 35:
    return (srcRowSize == 212) ? 180u : srcRowSize;
  case 43:
    return (srcRowSize == 252) ? 240u : srcRowSize;
  default:
    return srcRowSize;
  }
}

void ConvertItemRow455To415(size_t tableIdx, const uint8_t *src, uint32_t srcRs,
                            uint8_t *dst, uint32_t dstRs) {
  if (srcRs == dstRs) {
    memcpy(dst, src, srcRs);
    return;
  }

  memset(dst, 0, dstRs);
  switch (tableIdx) {
  case 1:
  case 2:
  case 3:
  case 4:
  case 5:
  case 7:
    // Drop trailing 4B Ext455 field (244B -> 240B).
    memcpy(dst, src, 240);
    break;
  case 8:
    // CloakItem: keep 0..236 and BoostSpd+Reserved#3 at 240..248 (248B -> 244B).
    memcpy(dst, src, 236);
    memcpy(dst + 236, src + 240, 8);
    break;
  case 11:
    // BulletItem: drop Ext455_1..2 at 216..224, preserve tail 224..240 (240B -> 232B).
    memcpy(dst, src, 216);
    memcpy(dst + 216, src + 224, 16);
    break;
  case 35: {
    // NPCLinkItem: 212B -> 180B
    memcpy(dst, src, 156);
    memcpy(dst + 156, src + 160, 4);
    for (size_t k = 0; k < 10; ++k) {
      const uint32_t val = ReadU32(src + 164 + k * 4);
      dst[160 + k] = static_cast<uint8_t>((std::min<uint32_t>)(val, 255u));
    }
    dst[170] = 0;
    dst[171] = 0;
    memcpy(dst + 172, src + 204, 8);
    break;
  }
  case 43:
    // UnitBullet: drop trailing 12B Ext455_1..3 (252B -> 240B).
    memcpy(dst, src, 240);
    break;
  default:
    memcpy(dst, src, (std::min)(srcRs, dstRs));
    break;
  }
}

void EmitF1Block(std::vector<uint8_t> &out, uint16_t f1Id, const uint8_t *body,
                 uint32_t bodyLen) {
  const uint32_t ownOffset = static_cast<uint32_t>(out.size());
  AppendU16(out, f1Id);
  AppendU32(out, bodyLen);
  AppendU32(out, ownOffset);
  if (bodyLen > 0 && body) {
    out.insert(out.end(), body, body + bodyLen);
  }
}

struct NdSlice {
  size_t offset = 0;
  size_t byteLen = 0;
  uint32_t count = 0;
};

bool IsPrintableAsciiName(const uint8_t *buf, size_t maxLen) {
  if (!buf || buf[0] == '\0')
    return false;
  for (size_t i = 0; i < maxLen && buf[i] != '\0'; ++i) {
    if (buf[i] < 0x20u || buf[i] > 0x7Eu)
      return false;
  }
  return true;
}

// Parses an NDItem.edf stream with configurable section layout:
// - 93 sections: 0..43 (Name64), 44 (Mount Name64), 45..90 (Desc), 91 (Mount Desc), 92 (Dungeon)
// - 91 sections: 0..43 (Name64), 44..89 (Desc), 90 (Dungeon)
bool ParseNdStream(const uint8_t *data, size_t size, size_t sectionCount,
                   size_t maxNameSection, size_t maxDescSection,
                   std::vector<NdSlice> &outSlices) {
  if (!data || size < 4 * sectionCount)
    return false;

  outSlices.resize(sectionCount);
  size_t pos = 0;
  for (size_t s = 0; s < sectionCount; ++s) {
    if (pos + 4 > size)
      return false;
    const uint32_t count = ReadU32(data + pos);
    const size_t secStart = pos;
    pos += 4;

    if (s <= maxNameSection) {
      const uint64_t bytes = static_cast<uint64_t>(count) * 64ull;
      if (pos + bytes > size)
        return false;
      pos += static_cast<size_t>(bytes);
    } else if (s <= maxDescSection) {
      for (uint32_t i = 0; i < count; ++i) {
        if (pos + 12 > size)
          return false;
        const uint32_t textLen = ReadU32(data + pos + 8);
        pos += 12;
        if (textLen > size - pos)
          return false;
        pos += textLen;
      }
    } else {
      for (uint32_t i = 0; i < count; ++i) {
        if (pos + 72 > size)
          return false;
        const uint32_t textLen = ReadU32(data + pos + 68);
        pos += 72;
        if (textLen > size - pos)
          return false;
        pos += textLen;
      }
    }

    outSlices[s].offset = secStart;
    outSlices[s].byteLen = pos - secStart;
    outSlices[s].count = count;
  }

  return pos == size;
}

bool ParseNdStream455(const uint8_t *data, size_t size,
                      std::vector<NdSlice> &outSlices) {
  return ParseNdStream(data, size, 93, 44, 91, outSlices);
}

bool ParseNdStream91(const uint8_t *data, size_t size,
                     std::vector<NdSlice> &outSlices) {
  return ParseNdStream(data, size, 91, 43, 89, outSlices);
}

} // namespace

bool IsItemEdf455(const uint8_t *payload, size_t size) {
  std::vector<F1Block> blocks;
  size_t tableCount = 0;
  uint32_t table1RowSize = 0;
  if (!ParseF1Blocks(payload, size, blocks, tableCount, table1RowSize))
    return false;
  return tableCount >= 47 || table1RowSize == 244;
}

bool ConvertItemEdf455To415(const uint8_t *input, size_t inputSize,
                             std::vector<uint8_t> &outPayload,
                             MountItemRegistryData &outRegistry) {
  std::vector<F1Block> blocks;
  size_t tableCount = 0;
  uint32_t table1RowSize = 0;
  if (!ParseF1Blocks(input, inputSize, blocks, tableCount, table1RowSize))
    return false;
  if (!(tableCount >= 47 || table1RowSize == 244))
    return false;

  outPayload.clear();
  outPayload.reserve(inputSize);
  outRegistry.ClearItemData();
  outRegistry.itemEdfWas455 = true;

  std::vector<uint8_t> tableBuf;
  for (size_t idx = 0; idx < blocks.size(); ++idx) {
    const F1Block &blk = blocks[idx];
    if (blk.isTable && idx < 46) {
      outRegistry.tableRowCounts[idx] = blk.count;
      const uint32_t dstRs = ConvertedRowSizeFor415(idx, blk.rowSize);
      if (idx == 8) {
        outRegistry.nativeCloakCount = blk.count;
      }

      if (dstRs == blk.rowSize) {
        EmitF1Block(outPayload, blk.f1Id, input + blk.bodyOffset, blk.length);
      } else {
        const size_t bodySize =
            8ull + static_cast<size_t>(blk.count) * static_cast<size_t>(dstRs);
        tableBuf.resize(bodySize);
        memcpy(tableBuf.data(), &blk.count, 4);
        memcpy(tableBuf.data() + 4, &dstRs, 4);
        const uint8_t *srcRows = input + blk.bodyOffset + 8;
        uint8_t *dstRows = tableBuf.data() + 8;
        for (uint32_t r = 0; r < blk.count; ++r) {
          ConvertItemRow455To415(idx, srcRows + static_cast<size_t>(r) * blk.rowSize,
                                 blk.rowSize,
                                 dstRows + static_cast<size_t>(r) * dstRs, dstRs);
        }
        EmitF1Block(outPayload, blk.f1Id, tableBuf.data(),
                    static_cast<uint32_t>(tableBuf.size()));
      }
    } else if (blk.isTable && idx == 46 &&
               blk.rowSize == Synaptix::Mount455::kMountItem455RowSize) {
      // Extract 4.55 MountItem table (0xF12F, 204B/row) into MountRegistry
      // instead of passing it to the 46-table RF_Online.bin loader.
      const uint8_t *srcRows = input + blk.bodyOffset + 8;
      outRegistry.mounts.reserve(blk.count);
      for (uint32_t r = 0; r < blk.count; ++r) {
        const uint8_t *src =
            srcRows + static_cast<size_t>(r) * Synaptix::Mount455::kMountItem455RowSize;
        MountItemEntry entry;
        memcpy(entry.rawRow.data(), src,
               Synaptix::Mount455::kMountItem455RowSize);
        entry.nativeIndex = ReadU32(src + 0);
        entry.clcode = ReadU32(src + 4);
        entry.modelDescriptor = ReadU32(src + 72);
        entry.iconId = ReadU32(src + 76);
        entry.origDescId = ReadI32(src + 132);
        entry.assignedCloakIndex = outRegistry.nativeCloakCount + r;
        entry.itemCode = Synaptix::Mount455::DecodeClCode(entry.clcode, "iv");
        entry.fallbackDesc =
            entry.itemCode.empty()
                ? std::string("Mount Item")
                : ("Mount Item (" + entry.itemCode + ")");

        const int32_t taggedDesc =
            (entry.origDescId == -1)
                ? -1
                : static_cast<int32_t>(Synaptix::Mount455::kMountDescTag |
                                       (static_cast<uint32_t>(entry.origDescId) &
                                        ~Synaptix::Mount455::kMountDescTag));
        Synaptix::Mount455::ConvertMount204ToCloak244Proxy(
            entry.rawRow.data(), entry.assignedCloakIndex, taggedDesc,
            entry.proxyCloakRow.data());
        outRegistry.mounts.push_back(std::move(entry));
      }
    } else if (!blk.isTable && (blk.f1Id == 0xF130u || blk.f1Id == 0xF12Fu)) {
      // Forward trailing 0xF130 block (truncated to AoP 4.15 368B max) as 0xF12F.
      const uint32_t cappedLen = (std::min<uint32_t>)(blk.length, 368u);
      EmitF1Block(outPayload, 0xF12Fu, input + blk.bodyOffset, cappedLen);
    }
  }

  ApplyMountNamesToRegistry(outRegistry);
  return true;
}

bool InspectNdItemEdf(const uint8_t *payload, size_t size,
                      NdItemInspection &outInfo) {
  outInfo = NdItemInspection{};
  std::vector<NdSlice> slices;
  if (ParseNdStream455(payload, size, slices)) {
    outInfo.layout = NdItemLayout::Sections93;
    outInfo.sectionCount = 93;
    for (size_t s = 0; s < 44; ++s)
      outInfo.nameCounts[s] = slices[s].count;
    outInfo.mountNameCount = slices[44].count;
    outInfo.mountDescCount = slices[91].count;
    return true;
  }
  if (ParseNdStream91(payload, size, slices)) {
    outInfo.layout = NdItemLayout::Sections91;
    outInfo.sectionCount = 91;
    for (size_t s = 0; s < 44; ++s)
      outInfo.nameCounts[s] = slices[s].count;
    return true;
  }
  return false;
}

bool IsNdItemEdf455(const uint8_t *payload, size_t size) {
  std::vector<NdSlice> slices;
  return ParseNdStream455(payload, size, slices);
}

bool ProcessNdItemEdf(const uint8_t *input, size_t inputSize,
                      std::vector<uint8_t> &outPayload,
                      MountItemRegistryData &ioRegistry,
                      NdItemInspection &outInfo, bool &outWasConverted) {
  outWasConverted = false;
  outPayload.clear();
  if (!InspectNdItemEdf(input, inputSize, outInfo))
    return false;

  if (outInfo.layout == NdItemLayout::Sections93) {
    outWasConverted =
        ConvertNdItemEdf455To415(input, inputSize, outPayload, ioRegistry);
    ioRegistry.ndNameCounts = outInfo.nameCounts;
    return outWasConverted;
  }

  // 91-section NDItem.edf (e.g. TW 4.55 en-ph) has no Mount sections 44/91.
  // Clear stale ND mount tables, preserve item table counts, and synthesize
  // Mount fallback names/descs onto proxy records so tooltips never show "[]".
  ioRegistry.ClearNdData();
  ioRegistry.ndLayout = NdItemLayout::Sections91;
  ioRegistry.ndNameCounts = outInfo.nameCounts;
  ApplyMountNamesToRegistry(ioRegistry);
  return true;
}

bool ConvertNdItemEdf455To415(const uint8_t *input, size_t inputSize,
                               std::vector<uint8_t> &outPayload,
                               MountItemRegistryData &ioRegistry) {
  std::vector<NdSlice> slices;
  if (!ParseNdStream455(input, inputSize, slices))
    return false;

  ioRegistry.ClearNdData();
  ioRegistry.ndItemEdfWas455 = true;
  ioRegistry.ndLayout = NdItemLayout::Sections93;
  for (size_t s = 0; s < 44; ++s)
    ioRegistry.ndNameCounts[s] = slices[s].count;

  // Section 44: MountItem Names (count * 64 bytes).
  {
    const NdSlice &nameSec = slices[44];
    const uint8_t *namePtr = input + nameSec.offset + 4;
    ioRegistry.mountNames.resize(nameSec.count);
    for (uint32_t i = 0; i < nameSec.count; ++i) {
      memcpy(ioRegistry.mountNames[i].data(), namePtr + static_cast<size_t>(i) * 64,
             64);
      ioRegistry.mountNames[i][63] = '\0';
    }
  }

  // Section 91: MountItem Descriptions (count * {u32 descId, u32 reserved, u32 len, char[len]}).
  {
    const NdSlice &descSec = slices[91];
    size_t pos = descSec.offset + 4;
    for (uint32_t i = 0; i < descSec.count; ++i) {
      const uint32_t descId = ReadU32(input + pos);
      const uint32_t field1 = ReadU32(input + pos + 4);
      const uint32_t textLen = ReadU32(input + pos + 8);
      pos += 12;
      std::string text(reinterpret_cast<const char *>(input + pos), textLen);
      while (!text.empty() && text.back() == '\0')
        text.pop_back();
      ioRegistry.descByDescId[descId] = text;
      ioRegistry.descByNativeIdx[i] = text;
      if (field1 != i &&
          ioRegistry.descByNativeIdx.find(field1) ==
              ioRegistry.descByNativeIdx.end()) {
        ioRegistry.descByNativeIdx[field1] = text;
      }
      pos += textLen;
    }
  }

  // Re-emit the 91 standard AoP 4.15 stream sections (0..43, 45..90, 92).
  const size_t removedBytes = slices[44].byteLen + slices[91].byteLen;
  outPayload.clear();
  outPayload.reserve(inputSize - removedBytes);
  for (size_t s = 0; s < 93; ++s) {
    if (s == 44 || s == 91)
      continue;
    const uint8_t *secData = input + slices[s].offset;
    outPayload.insert(outPayload.end(), secData, secData + slices[s].byteLen);
  }

  ApplyMountNamesToRegistry(ioRegistry);
  return true;
}

bool IsItemCombineEdf455(const uint8_t *payload, size_t size) {
  if (!payload || size < 8)
    return false;
  const uint32_t count = ReadU32(payload);
  const uint32_t rowSize = ReadU32(payload + 4);
  const uint64_t blockEnd =
      8ull + static_cast<uint64_t>(count) * static_cast<uint64_t>(rowSize);
  return rowSize == 128 && blockEnd <= size;
}

bool ConvertItemCombineEdf455To415(const uint8_t *input, size_t inputSize,
                                    std::vector<uint8_t> &outPayload) {
  if (!IsItemCombineEdf455(input, inputSize))
    return false;

  const uint32_t count = ReadU32(input);
  const size_t inBlock0End = 8 + static_cast<size_t>(count) * 128ull;
  const size_t tailLen = inputSize - inBlock0End;

  outPayload.clear();
  outPayload.reserve(8 + static_cast<size_t>(count) * 124ull + tailLen);
  const uint32_t dstRowSize = 124u;
  AppendU32(outPayload, count);
  AppendU32(outPayload, dstRowSize);

  const uint8_t *srcRows = input + 8;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t *row = srcRows + static_cast<size_t>(i) * 128ull;
    // 4.55 inserts 4 bytes at offset +8 between OutNum and Commit.
    outPayload.insert(outPayload.end(), row, row + 8);
    outPayload.insert(outPayload.end(), row + 12, row + 128);
  }

  if (tailLen > 0) {
    outPayload.insert(outPayload.end(), input + inBlock0End, input + inputSize);
  }
  return true;
}

void ApplyMountNamesToRegistry(MountItemRegistryData &ioRegistry) {
  if (ioRegistry.mounts.empty())
    return;
  for (size_t i = 0; i < ioRegistry.mounts.size(); ++i) {
    MountItemEntry &entry = ioRegistry.mounts[i];
    const size_t nameIdx =
        (entry.nativeIndex < ioRegistry.mountNames.size()) ? entry.nativeIndex : i;
    if (!ioRegistry.mountNames.empty() &&
        nameIdx < ioRegistry.mountNames.size() &&
        ioRegistry.mountNames[nameIdx][0] != '\0') {
      memcpy(entry.proxyCloakRow.data() + 8,
             ioRegistry.mountNames[nameIdx].data(), 64);
      entry.proxyCloakRow[8 + 63] = '\0';
    } else if (IsPrintableAsciiName(entry.rawRow.data() + 8, 63)) {
      memcpy(entry.proxyCloakRow.data() + 8, entry.rawRow.data() + 8, 63);
      entry.proxyCloakRow[8 + 63] = '\0';
    } else {
      const std::string fallback =
          entry.itemCode.empty() ? std::string("Mount") : entry.itemCode;
      memset(entry.proxyCloakRow.data() + 8, 0, 64);
      memcpy(entry.proxyCloakRow.data() + 8, fallback.c_str(),
             (std::min<size_t>)(fallback.size(), 63));
    }
  }
}

} // namespace Item455Codec
} // namespace Mods
