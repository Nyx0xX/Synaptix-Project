#include "catalog/ItemCollectionCatalog.h"
#include <cstdio>
#include <cstring>
#include <fstream>

namespace ItemCollection {

uint32_t ComputeCrc32(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;
    if (!data) return 0;
    for (size_t i = 0; i < size; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

const char* EffectShortName(uint16_t effCode) {
    switch (effCode) {
        case 1:  return "Max SP";
        case 3:  return "Accuracy";
        case 4:  return "Dodge";
        case 6:  return "Attack Power";
        case 7:  return "Defense Power";
        case 16: return "Max FP";
        case 17: return "HP Absorb";
        case 18: return "FP Absorb";
        case 19: return "Critical";
        case 27: return "Critical Def";
        case 28: return "Shield Block";
        case 29: return "All Elem Resist";
        case 30: return "Max HP";
        case 32: return "Ignore Shield";
        case 37: return "Max SP";
        case 40: return "Attack Power";
        case 41: return "Defense Power";
        case 43: return "Max FP";
        case 45: return "HP Recovery";
        case 46: return "Max HP";
        case 47: return "SP Absorb";
        case 48: return "HP on Attack";
        case 49: return "FP on Attack";
        case 50: return "SP on Attack";
        case 51: return "Block Rate";
        case 52: return "SP Recovery";
        case 53: return "FP Recovery";
        case 54: return "HP Potion Recov";
        case 55: return "SP Potion Recov";
        case 56: return "FP Potion Recov";
        case 57: return "MAU Repair Discount";
        case 58: return "Item Drop Rate";
        case 59: return "EXP Gain";
        case 60: return "Mining Speed";
        case 61: return "Shop Buy Discount";
        case 62: return "Shop Sell Bonus";
        default: return "Unknown Effect";
    }
}

bool IsKnownEffectCode(uint16_t effCode) {
    switch (effCode) {
        case 1: case 3: case 4: case 6: case 7: case 16: case 17: case 18:
        case 19: case 27: case 28: case 29: case 30: case 32: case 37:
        case 40: case 41: case 43: case 45: case 46: case 47: case 48:
        case 49: case 50: case 51: case 52: case 53: case 54: case 55:
        case 56: case 57: case 58: case 59: case 60: case 61: case 62:
            return true;
        default:
            return false;
    }
}

bool IsEffectPercentDisplay(uint16_t effCode) {
    switch (effCode) {
        case 1: case 6: case 7: case 16: case 17: case 18: case 28:
        case 30: case 32: case 47: case 51: case 54: case 55: case 56:
        case 57: case 58: case 59: case 60: case 61: case 62:
            return true;
        default:
            return false;
    }
}

bool IsEffectPlusPctPoints(uint16_t effCode) {
    return effCode == 28 || effCode == 32 || effCode == 51;
}

std::string FormatEffectText(uint16_t effCode, float valueNative) {
    char buf[128] = {};
    const char* label = EffectShortName(effCode);
    if (effCode == 61) {
        std::snprintf(buf, sizeof(buf), "%s -%.2f%%", label, valueNative * 100.0f);
    } else if (IsEffectPlusPctPoints(effCode)) {
        std::snprintf(buf, sizeof(buf), "%s +%.2f%%", label, valueNative);
    } else if (IsEffectPercentDisplay(effCode)) {
        std::snprintf(buf, sizeof(buf), "%s +%.2f%%", label, valueNative * 100.0f);
    } else {
        const float rounded = static_cast<float>(static_cast<int>(valueNative + (valueNative >= 0.0f ? 0.5f : -0.5f)));
        const float diff = valueNative - rounded;
        if (diff > -0.001f && diff < 0.001f) {
            std::snprintf(buf, sizeof(buf), "%s +%d", label, static_cast<int>(rounded));
        } else {
            std::snprintf(buf, sizeof(buf), "%s +%.1f", label, valueNative);
        }
    }
    return std::string(buf);
}

uint8_t ExtractUpgradeLevelFromDwLv(uint32_t dwLv) {
    if (dwLv == 0) return 0;
    uint8_t lv = 0;
    for (uint8_t i = 0; i < 7; ++i) {
        const uint8_t nibble = static_cast<uint8_t>((dwLv >> (i * 4u)) & 0xFu);
        if (nibble == 0xFu) break;
        ++lv;
    }
    return lv;
}

uint8_t CountTalicInDwLv(uint32_t dwLv, uint8_t talicId) {
    if (dwLv == 0) return 0;
    uint8_t count = 0;
    for (uint8_t i = 0; i < 7; ++i) {
        const uint8_t nibble = static_cast<uint8_t>((dwLv >> (i * 4u)) & 0xFu);
        if (nibble == 0xFu) break;
        if (nibble == talicId) ++count;
    }
    return count;
}

ItemCollectionProtocol::RegisterResult ValidateSlotUpgrade(
    uint8_t talicType,
    uint8_t minUpgrade,
    uint32_t itemDwLv,
    const UpgradeCheckPolicy& policy) {
    using ItemCollectionProtocol::RegisterResult;
    if (talicType == kTalicNone || minUpgrade == 0) {
        if (policy.requireExactUpgrade && !policy.allowHigherUpgrade) {
            const uint8_t curLv = ExtractUpgradeLevelFromDwLv(itemDwLv);
            if (curLv != 0) return RegisterResult::UpgradeNotExact;
        }
        return RegisterResult::Ok;
    }

    if (talicType == kTalicAny) {
        const uint8_t curLv = ExtractUpgradeLevelFromDwLv(itemDwLv);
        if (curLv < minUpgrade) {
            return RegisterResult::UpgradeTooLow;
        }
        if ((policy.requireExactUpgrade || !policy.allowHigherUpgrade) && curLv != minUpgrade) {
            return RegisterResult::UpgradeNotExact;
        }
        return RegisterResult::Ok;
    }

    // Specific talic TT > 0 -> native talic nibble = TT - 1
    const uint8_t talicId = static_cast<uint8_t>(talicType - 1u);
    const uint8_t matched = CountTalicInDwLv(itemDwLv, talicId);
    if (matched < minUpgrade) {
        return RegisterResult::TalicMismatch;
    }
    if ((policy.requireExactUpgrade || !policy.allowHigherUpgrade) &&
        ExtractUpgradeLevelFromDwLv(itemDwLv) != minUpgrade) {
        return RegisterResult::UpgradeNotExact;
    }
    return RegisterResult::Ok;
}

void Catalog::Clear() {
    m_crc32 = 0;
    m_activeCount = 0;
    m_entries.clear();
    m_indexToPos.clear();
    m_rawBytes.clear();
}

static bool ReadNullTerminatedString(
    const uint8_t* pool,
    uint32_t poolBytes,
    uint32_t offset,
    std::string& out) {
    if (offset >= poolBytes) return false;
    const char* start = reinterpret_cast<const char*>(pool + offset);
    const size_t maxLen = static_cast<size_t>(poolBytes - offset);
    const void* nul = std::memchr(start, '\0', maxLen);
    if (!nul) return false;
    const size_t len = static_cast<size_t>(reinterpret_cast<const char*>(nul) - start);
    out.assign(start, len);
    return true;
}

bool Catalog::LoadFromMemory(const uint8_t* bytes, size_t size, std::string* outError) {
    auto fail = [&](const char* msg) -> bool {
        if (outError) *outError = msg;
        return false;
    };

    if (!bytes || size < sizeof(CatalogHeaderDisk)) {
        return fail("Catalog buffer too small for header");
    }
    if (size > ItemCollectionProtocol::MaxCatalogFrameBytes) {
        return fail("Catalog exceeds 1 MiB ceiling");
    }

    CatalogHeaderDisk hdr{};
    std::memcpy(&hdr, bytes, sizeof(hdr));
    if (std::memcmp(hdr.magic, kCatalogMagic, 4) != 0) {
        return fail("Invalid catalog magic");
    }
    if (hdr.version != kCatalogFormatVer) {
        return fail("Unsupported catalog format version");
    }
    if (hdr.entryCount == 0 || hdr.entryCount > 16384u) {
        return fail("Invalid catalog entry count");
    }

    const uint32_t computedCrc = ComputeCrc32(bytes + sizeof(CatalogHeaderDisk), size - sizeof(CatalogHeaderDisk));
    if (computedCrc != hdr.crc32) {
        return fail("Catalog CRC32 mismatch");
    }

    const size_t entriesBytes = static_cast<size_t>(hdr.entryCount) * sizeof(CatalogEntryDisk);
    const size_t entriesEnd   = sizeof(CatalogHeaderDisk) + entriesBytes;
    if (hdr.stringPoolOffset < entriesEnd || hdr.stringPoolOffset > size) {
        return fail("Invalid catalog string pool offset");
    }
    if (static_cast<size_t>(hdr.stringPoolOffset) + static_cast<size_t>(hdr.stringPoolBytes) > size) {
        return fail("Catalog string pool overflows buffer");
    }

    const uint8_t* pool = bytes + hdr.stringPoolOffset;
    std::vector<CatalogEntry> parsed;
    parsed.reserve(hdr.entryCount);
    std::unordered_map<uint16_t, size_t> idxMap;
    idxMap.reserve(hdr.entryCount);

    for (uint32_t i = 0; i < hdr.entryCount; ++i) {
        CatalogEntryDisk disk{};
        std::memcpy(&disk, bytes + sizeof(CatalogHeaderDisk) + static_cast<size_t>(i) * sizeof(CatalogEntryDisk), sizeof(disk));

        if (disk.slotCount > ItemCollectionProtocol::MaxSlotsPerCollection) {
            return fail("Catalog entry slotCount out of range");
        }
        if (disk.effCount > ItemCollectionProtocol::MaxEffectsPerCollection) {
            return fail("Catalog entry effCount out of range");
        }

        CatalogEntry e{};
        e.collectionIdx   = disk.collectionIdx;
        e.codeNumeric     = disk.codeNumeric;
        e.category        = disk.category;
        e.applyRace       = disk.applyRace;
        e.raceMask        = disk.raceMask;
        e.entryFlags      = disk.entryFlags;
        e.periodType      = disk.periodType;
        e.rewardType      = disk.rewardType;
        e.periodSeconds   = (disk.periodType == ItemCollectionProtocol::PeriodPermanent) ? 0u : disk.periodSeconds;
        e.rewardItemTable = disk.rewardItemTable;
        e.rewardItemIndex = disk.rewardItemIndex;
        e.slotCount       = disk.slotCount;
        e.effCount        = disk.effCount;

        if (!ReadNullTerminatedString(pool, hdr.stringPoolBytes, disk.nameStrOffset, e.name)) {
            return fail("Invalid collection name string offset");
        }
        if (!ReadNullTerminatedString(pool, hdr.stringPoolBytes, disk.rewardNameStrOffset, e.rewardItemName)) {
            return fail("Invalid reward name string offset");
        }

        for (uint8_t k = 0; k < disk.effCount; ++k) {
            e.effects[k].code        = disk.effects[k].code;
            e.effects[k].flags       = disk.effects[k].flags;
            e.effects[k].valueNative = disk.effects[k].valueNative;
        }
        for (uint8_t s = 0; s < disk.slotCount; ++s) {
            e.slots[s].tableCode  = disk.slots[s].tableCode;
            e.slots[s].itemIndex  = disk.slots[s].itemIndex;
            e.slots[s].talicType  = disk.slots[s].talicType;
            e.slots[s].minUpgrade = disk.slots[s].minUpgrade;
            e.slots[s].tier       = disk.slots[s].tier;
            e.slots[s].itemGrade  = disk.slots[s].itemGrade;
            e.slots[s].slotFlags  = disk.slots[s].slotFlags;
            if (!ReadNullTerminatedString(pool, hdr.stringPoolBytes, disk.slots[s].itemNameStrOffset, e.slots[s].itemName)) {
                return fail("Invalid slot item name string offset");
            }
        }

        if (!idxMap.emplace(e.collectionIdx, parsed.size()).second) {
            return fail("Duplicate collectionIdx in catalog");
        }
        parsed.push_back(std::move(e));
    }

    m_crc32       = hdr.crc32;
    m_activeCount = hdr.activeCount;
    m_entries     = std::move(parsed);
    m_indexToPos  = std::move(idxMap);
    m_rawBytes.assign(bytes, bytes + size);
    return true;
}

bool Catalog::LoadFromFile(const std::string& path, std::string* outError) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        if (outError) *outError = "Failed to open catalog file: " + path;
        return false;
    }
    const std::streamoff fileSize = ifs.tellg();
    if (fileSize <= 0 || static_cast<size_t>(fileSize) > ItemCollectionProtocol::MaxCatalogFrameBytes) {
        if (outError) *outError = "Invalid catalog file size";
        return false;
    }
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(buf.data()), fileSize)) {
        if (outError) *outError = "Failed reading catalog file";
        return false;
    }
    return LoadFromMemory(buf.data(), buf.size(), outError);
}

const CatalogEntry* Catalog::FindByIndex(uint16_t collectionIdx) const {
    const auto it = m_indexToPos.find(collectionIdx);
    if (it == m_indexToPos.end()) return nullptr;
    return &m_entries[it->second];
}

bool Catalog::IsEntryEnabled(
    const CatalogEntry& entry,
    bool allowInactiveRows,
    bool allowMismatch0002500) const {
    if (entry.category == ItemCollectionProtocol::CategorySentinel) return false;
    if (entry.HasMissing()) return false;
    if (!entry.IsActive() && !allowInactiveRows) return false;
    if (entry.IsMismatch0002500() && !allowMismatch0002500) return false;
    if (entry.slotCount == 0) return false;
    for (uint8_t s = 0; s < entry.slotCount; ++s) {
        if (!entry.slots[s].IsValidIn415()) return false;
    }
    return true;
}

} // namespace ItemCollection
