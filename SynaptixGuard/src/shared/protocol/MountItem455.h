#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace Synaptix {
namespace Mount455 {

constexpr uint32_t kMountDescTag = 0x40000000u;
constexpr size_t kMountItem455RowSize = 204;
constexpr size_t kCloakItem415RowSize = 244;
constexpr size_t kServerCloakRecordSize = 544;
constexpr uint8_t kClientCloakTableId = 8;
constexpr uint8_t kClientMountTableId = 46;

inline uint8_t CodeNibble(char c) {
  static constexpr uint8_t kNibbles[26] = {
      4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15, 0,
      1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13};
  if (c >= 'A' && c <= 'Z')
    c = static_cast<char>(c - 'A' + 'a');
  if (c < 'a' || c > 'z')
    return 0;
  return kNibbles[static_cast<size_t>(c - 'a')];
}

// Decodes a 4-byte packed RF clcode with known 2-char prefix (e.g. "iv") into
// the canonical 7-char item code (e.g. "iveva01", "ivevb01", "ivevc16").
inline std::string DecodeClCode(uint32_t codeVal, const char prefix[2]) {
  const uint8_t o[4] = {
      static_cast<uint8_t>((codeVal >> 24) & 0xFFu),
      static_cast<uint8_t>((codeVal >> 16) & 0xFFu),
      static_cast<uint8_t>((codeVal >> 8) & 0xFFu),
      static_cast<uint8_t>(codeVal & 0xFFu),
  };
  const int base = 16 * static_cast<int>(CodeNibble(prefix[0]));

  for (int k = 3; k >= 0; --k) {
    char letters[3] = {};
    uint8_t digit = 0;
    bool ok = true;
    for (int i = 0; i < 4; ++i) {
      int v = (i == 0) ? (static_cast<int>(o[0]) - base) : static_cast<int>(o[i]);
      if (v < 0) {
        ok = false;
        break;
      }
      if (i < k) {
        if (v >= 26) {
          ok = false;
          break;
        }
        letters[i] = static_cast<char>('a' + v);
      } else if (i == k) {
        if (v > 0x99 || (v & 0xF) > 9) {
          ok = false;
          break;
        }
        digit = static_cast<uint8_t>(v);
      } else if (v != 0) {
        ok = false;
        break;
      }
    }
    if (ok) {
      std::string out;
      out.reserve(7);
      out.push_back(prefix[0]);
      out.push_back(prefix[1]);
      for (int i = 0; i < k; ++i)
        out.push_back(letters[i]);
      for (int i = 0; i < (3 - k); ++i)
        out.push_back('0');
      char hex[4] = {};
      snprintf(hex, sizeof(hex), "%02x", static_cast<unsigned>(digit));
      out.append(hex);
      return out;
    }
  }
  return {};
}

// Builds a synthetic 244-byte AoP 4.15 CloakItem record from a raw 204-byte
// RF 4.55 MountItem row so RF_Online.bin treats table 46 MountItems cleanly as
// table 8 Cloak/Mount records while preserving clcode (ivev*), model, icon,
// civil mask, speed, and effects.
inline void ConvertMount204ToCloak244Proxy(const uint8_t src[kMountItem455RowSize],
                                           uint32_t assignedCloakIdx,
                                           int32_t taggedDescId,
                                           uint8_t dst[kCloakItem415RowSize]) {
  memset(dst, 0, kCloakItem415RowSize);
  // Offsets 0..87 (Index, Code, Name, Model, Icon, Civil) match byte-for-byte.
  memcpy(dst, src, 88);
  memcpy(dst + 0, &assignedCloakIdx, sizeof(assignedCloakIdx));
  // Override ListID (offset 88) from 46 -> 8 so RF_Online.bin maps this
  // record to Table 8 (Cloak/Mount) for tooltips, icons, and KindClt.
  dst[88] = kClientCloakTableId;
  // Offsets 89..151 (Money..UpLevelLim) match byte-for-byte.
  memcpy(dst + 89, src + 89, 152 - 89);
  memcpy(dst + 132, &taggedDescId, sizeof(taggedDescId));

  // Force m_bExist (+136) to 1 if 0 (matching server BuildServerCloak544FromMount204).
  int32_t isExist = 0;
  memcpy(&isExist, dst + 136, sizeof(isExist));
  if (isExist == 0) {
    isExist = 1;
    memcpy(dst + 136, &isExist, sizeof(isExist));
  }

  // ItemGrade at +152; Upgrade at +160 = 0.
  memcpy(dst + 152, src + 152, 4);

  // Normalize UpLevelLim (+148): <= 0 -> -1 (no upper level cap) and ensure
  // LevelLim (+172) is at least 1 (matching BuildServerCloak544FromMount204);
  // clamp positive UpLevelLim into LevelLim (+172).
  int32_t upLevelLim = 0;
  memcpy(&upLevelLim, src + 148, sizeof(upLevelLim));
  if (upLevelLim <= 0) {
    const int32_t noUpperCap = -1;
    memcpy(dst + 148, &noUpperCap, sizeof(noUpperCap));
    dst[172] = (std::max<uint8_t>)(dst[172], 1);
  } else {
    dst[172] = static_cast<uint8_t>((std::min<int32_t>)(upLevelLim, 255));
  }

  // Sentinel 0xFF for ExpertID1/2 and ExpertLim1/2 (+173..176), matching AoP CloakItem.
  dst[173] = 0xFF;
  dst[174] = 0xFF;
  dst[175] = 0xFF;
  dst[176] = 0xFF;

  // Cloak/Jetpack GASpd = 13 at +180.
  const int32_t gaspd = 13;
  memcpy(dst + 180, &gaspd, sizeof(gaspd));

  // Effects: RF 4.55 MountItem stores a flag at +176 (1=none, 2=active),
  // 5 codes at +177..181, and 5 floats at +184..203. Copy all non-zero
  // Eff1..4 slots (not limited by src[176]) into CloakItem +184..207.
  uint8_t outEffCount = 0;
  for (uint8_t e = 0; e < 4; ++e) {
    const uint8_t code = src[177 + e];
    if (code == 0)
      continue;
    dst[185 + outEffCount] = code;
    memcpy(dst + 192 + static_cast<size_t>(outEffCount) * 4,
           src + 184 + static_cast<size_t>(e) * 4, 4);
    ++outEffCount;
  }
  dst[184] = outEffCount;

  // DefEffType = -1 at +208.
  const int32_t defEffType = -1;
  memcpy(dst + 208, &defEffType, sizeof(defEffType));

  // MoveSpd (+168 in MountItem) -> BoostSpd (+236 in CloakItem).
  memcpy(dst + 236, src + 168, 4);
}

// Synthesizes a 544-byte AoP 4.15 server _CloakItem_fld record from a raw
// 204-byte RF 4.55 MountItem EDF row while preserving authentic ivev* codes.
inline void BuildServerCloak544FromMount204(const uint8_t src[kMountItem455RowSize],
                                            uint32_t assignedServerIndex,
                                            const char *overrideName,
                                            uint8_t dst[kServerCloakRecordSize]) {
  memset(dst, 0, kServerCloakRecordSize);

  auto readU32 = [](const uint8_t *p) -> uint32_t {
    uint32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
  };
  auto readI32 = [](const uint8_t *p) -> int32_t {
    int32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
  };
  auto writeU32 = [&](size_t off, uint32_t v) { memcpy(dst + off, &v, sizeof(v)); };
  auto writeI32 = [&](size_t off, int32_t v) { memcpy(dst + off, &v, sizeof(v)); };

  const uint32_t clcode = readU32(src + 4);
  const std::string itemCode = DecodeClCode(clcode, "iv");
  const uint32_t modelVal = readU32(src + 72);
  const uint32_t iconId = readU32(src + 76);

  writeU32(0, assignedServerIndex); // m_dwIndex
  if (!itemCode.empty()) {
    memcpy(dst + 4, itemCode.c_str(), (std::min<size_t>)(itemCode.size(), 63));
  }

  const int32_t isExist = readI32(src + 136);
  writeI32(68, isExist ? isExist : 1); // m_bExist

  char modelStr[32] = {};
  snprintf(modelStr, sizeof(modelStr), "%06X", modelVal);
  memcpy(dst + 72, modelStr, (std::min<size_t>)(strlen(modelStr), 63));

  writeU32(136, iconId); // m_dwIconIDX

  if (overrideName && overrideName[0] != '\0') {
    memcpy(dst + 140, overrideName,
           (std::min<size_t>)(strlen(overrideName), 63));
  } else {
    memcpy(dst + 140, src + 8, 63);
  }
  dst[140 + 63] = '\0';

  writeI32(204, 6);                  // m_nKindClt
  writeI32(208, readI32(src + 152)); // m_nItemGrade
  writeI32(212, 200);                // m_nFixPart (Mount)
  writeI32(216, 0);                  // m_nHelmetClass

  char civilStr[8] = "00000";
  for (int i = 0; i < 5; ++i) {
    civilStr[i] = (src[80 + i] != 0) ? '1' : '0';
  }
  memcpy(dst + 220, civilStr, 6);

  const int32_t upLevelLim = readI32(src + 148);
  writeI32(284, upLevelLim > 0 ? upLevelLim : 1);               // m_nLevelLim
  writeI32(288, upLevelLim == 0 ? -1 : upLevelLim);             // m_nUpLevelLim
  writeI32(292, 0);                               // m_nClassGradeLim
  writeI32(296, -1);
  writeI32(300, -1);
  writeI32(304, -1);
  writeI32(308, -1);

  writeI32(312, src[89]);            // m_nMoney
  writeI32(316, readI32(src + 92));  // m_nStdPrice
  writeI32(320, readI32(src + 96));  // m_nStdPoint
  writeI32(324, readI32(src + 100)); // m_nGoldPoint
  writeI32(328, readI32(src + 108)); // m_nKillPoint
  writeI32(332, readI32(src + 104)); // m_nProcPoint
  writeI32(336, readI32(src + 112)); // m_nStoragePrice
  writeI32(360, 1);                  // m_nEffState
  writeI32(364, 13);                 // m_nGASpd

  // Effects: RF 4.55 MountItem stores a flag at +176 (1=none, 2=active), not an
  // effect count. Iterate all 4 effect slots and compact non-zero entries into
  // server offsets 408..439 (matching ConvertMount204ToCloak244Proxy).
  uint8_t outEffCount = 0;
  for (uint8_t e = 0; e < 4; ++e) {
    const uint8_t code = src[177 + e];
    if (code == 0)
      continue;
    writeI32(408 + static_cast<size_t>(outEffCount) * 8,
             static_cast<int32_t>(code));
    memcpy(dst + 412 + static_cast<size_t>(outEffCount) * 8,
           src + 184 + static_cast<size_t>(e) * 4, 4);
    ++outEffCount;
  }

  writeI32(444, readI32(src + 120));   // m_bSell
  writeI32(448, readI32(src + 116));   // m_bExchange
  writeI32(452, readI32(src + 124));   // m_bGround
  writeI32(456, readI32(src + 128));   // m_bStoragePossible
  writeI32(460, src[84] != 0 ? 1 : 0); // m_bUseableNormalAcc
  writeI32(464, 0);                    // m_nUpgrade

  if (!itemCode.empty()) {
    std::string tooltip = "t" + itemCode;
    memcpy(dst + 468, tooltip.c_str(), (std::min<size_t>)(tooltip.size(), 63));
  }

  writeI32(532, -1);                 // m_nDefEffType
  writeI32(536, readI32(src + 144)); // m_bIsTime
  memcpy(dst + 540, src + 168, 4);   // m_fBoosterSpeed
}

// Decrypts an OdinTeam .edf container from disk into its raw payload buffer.
inline bool DecryptEdfFile(const char *path, std::vector<uint8_t> &outPayload) {
  outPayload.clear();
  if (!path)
    return false;
  FILE *fp = nullptr;
  if (fopen_s(&fp, path, "rb") != 0 || !fp)
    return false;

  fseek(fp, 0, SEEK_END);
  const long fileSize = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (fileSize < 33 + 256) {
    fclose(fp);
    return false;
  }

  char magic[30] = {};
  if (fread(magic, 1, 29, fp) != 29 ||
      strncmp(magic, "RF Online by OdinTeam", 21) != 0) {
    fclose(fp);
    return false;
  }

  uint32_t payloadSize = 0;
  if (fread(&payloadSize, 1, 4, fp) != 4 ||
      payloadSize > static_cast<uint32_t>(fileSize - 33 - 256)) {
    fclose(fp);
    return false;
  }

  outPayload.resize(payloadSize);
  if (payloadSize > 0 &&
      fread(outPayload.data(), 1, payloadSize, fp) != payloadSize) {
    fclose(fp);
    outPayload.clear();
    return false;
  }

  uint8_t rawKey[256] = {};
  if (fread(rawKey, 1, 256, fp) != 256) {
    fclose(fp);
    outPayload.clear();
    return false;
  }
  fclose(fp);

  uint8_t key[256] = {};
  for (int i = 0; i < 256; ++i) {
    const uint8_t d = static_cast<uint8_t>(1u << ((i + 1) % 8));
    key[i] = (i % 2 == 0) ? static_cast<uint8_t>(rawKey[i] - d)
                          : static_cast<uint8_t>(rawKey[i] + d);
  }
  std::reverse(key, key + 256);
  for (int i = 0; i < 256; i += 2) {
    std::swap(key[i], key[i + 1]);
  }
  for (size_t i = 0; i < payloadSize; ++i) {
    const uint8_t kk = key[(i + 1) % 256];
    outPayload[i] = (i % 2 == 0) ? static_cast<uint8_t>(outPayload[i] - kk)
                                 : static_cast<uint8_t>(outPayload[i] + kk);
  }
  return true;
}

} // namespace Mount455
} // namespace Synaptix
