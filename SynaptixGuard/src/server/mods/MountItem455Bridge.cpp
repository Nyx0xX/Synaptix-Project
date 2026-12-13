#include "mods/MountItem455Bridge.h"
#include "protocol/MountItem455.h"
#include "MinHook.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <windows.h>

namespace Mods {
namespace MountItem455Bridge {
namespace {

constexpr uintptr_t kRvaGetItemTableCode = 0x10D40;
constexpr uintptr_t kRvaWriteTableData = 0x112C0;
constexpr uintptr_t kRvaMakeHashTable = 0x1BE70;
constexpr uintptr_t kRvaSetGlobalDataName = 0x17BD70;
constexpr uintptr_t kRvaZoneNewArray = 0x4208A0;
constexpr uintptr_t kRvaZoneDeleteArray = 0x420BD6;

constexpr size_t kRecOffNum = 0x90;
constexpr size_t kRecOffSize = 0x98;
constexpr size_t kRecOffLowNum = 0x9C;
constexpr size_t kRecOffRows = 0xA0;
constexpr size_t kRecOffHashList = 0xA8;

using tGetItemTableCode = int64_t(__fastcall *)(const char *psItemCode);
using tWriteTableData = char(__fastcall *)(int nItemNum, void *pItemData,
                                           bool bUseHash, char *szErrCode);
using tSetGlobalDataName = char(__fastcall *)(void *pMainThread);
using tMakeHashTable = char(__fastcall *)(void *pRecordData, int offset,
                                          int len, char *pszErrMsg);
using tZoneNewArray = void *(__fastcall *)(size_t size);
using tZoneDeleteArray = void(__fastcall *)(void *ptr);

tGetItemTableCode oGetItemTableCode = nullptr;
tWriteTableData oWriteTableData = nullptr;
tSetGlobalDataName oSetGlobalDataName = nullptr;

bool s_installed = false;
uint32_t s_baseCloakCount = 0;
uint32_t s_appendedCount = 0;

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

template <typename T> void WriteAt(uint8_t *dst, size_t off, T val) {
  memcpy(dst + off, &val, sizeof(T));
}

bool HasMountCodePrefix(const char *code) {
  if (!code)
    return false;
  const char c0 = static_cast<char>(std::tolower(static_cast<unsigned char>(code[0])));
  const char c1 = static_cast<char>(std::tolower(static_cast<unsigned char>(code[1])));
  return c0 == 'i' && c1 == 'v';
}

void LogFmt(const char *fmt, ...) {
  char buf[512] = {};
  va_list args;
  va_start(args, fmt);
  vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
  va_end(args);
  SynaptixLog(buf);
}

std::unordered_map<std::string, std::string>
LoadMountStrDatNames(const char *strDatPath) {
  std::unordered_map<std::string, std::string> names;
  if (!strDatPath)
    return names;

  FILE *fp = nullptr;
  if (fopen_s(&fp, strDatPath, "rb") != 0 || !fp)
    return names;

  uint32_t header[3] = {};
  if (fread(header, sizeof(uint32_t), 3, fp) != 3) {
    fclose(fp);
    return names;
  }
  const uint32_t count = header[0];
  const uint32_t recSize = header[2];
  if (recSize < 132 || recSize > 4096 || count == 0 || count > 100000) {
    fclose(fp);
    return names;
  }

  std::vector<uint8_t> row(recSize);
  for (uint32_t i = 0; i < count; ++i) {
    if (fread(row.data(), 1, recSize, fp) != recSize)
      break;
    char code[65] = {};
    memcpy(code, row.data() + 4, 64);
    char name[65] = {};
    memcpy(name, row.data() + 68, 64);
    for (char &ch : code) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (code[0] != '\0' && name[0] != '\0') {
      names[code] = name;
    }
  }
  fclose(fp);
  return names;
}

std::vector<std::array<char, 64>>
ExtractNdMountNames(const uint8_t *ndPayload, size_t ndSize) {
  std::vector<std::array<char, 64>> names;
  if (!ndPayload || ndSize < 4 * 93)
    return names;

  size_t pos = 0;
  // RF 4.55 93-section NDItem.edf:
  //   0..44  : 45 Name64 sections (section 44 is MountItem Names)
  //   45..91 : 47 Desc sections (u32 id, u32 reserved, u32 len, len bytes)
  //   92     : Dungeon Desc (u32 id, 64B name, u32 len, len bytes)
  for (size_t s = 0; s <= 44; ++s) {
    if (pos + 4 > ndSize)
      return {};
    const uint32_t count = ReadU32(ndPayload + pos);
    pos += 4;
    const uint64_t bytes = static_cast<uint64_t>(count) * 64ull;
    if (pos + bytes > ndSize)
      return {};
    if (s == 44) {
      names.resize(count);
      for (uint32_t i = 0; i < count; ++i) {
        memcpy(names[i].data(), ndPayload + pos + static_cast<size_t>(i) * 64,
               64);
        names[i][63] = '\0';
      }
    }
    pos += static_cast<size_t>(bytes);
  }

  for (size_t s = 45; s < 92; ++s) {
    if (pos + 4 > ndSize)
      return {};
    const uint32_t count = ReadU32(ndPayload + pos);
    pos += 4;
    for (uint32_t i = 0; i < count; ++i) {
      if (pos + 12 > ndSize)
        return {};
      const uint32_t textLen = ReadU32(ndPayload + pos + 8);
      pos += 12;
      if (textLen > ndSize - pos)
        return {};
      pos += textLen;
    }
  }

  if (pos + 4 > ndSize)
    return {};
  const uint32_t dungeonCount = ReadU32(ndPayload + pos);
  pos += 4;
  for (uint32_t i = 0; i < dungeonCount; ++i) {
    if (pos + 72 > ndSize)
      return {};
    const uint32_t textLen = ReadU32(ndPayload + pos + 68);
    pos += 72;
    if (textLen > ndSize - pos)
      return {};
    pos += textLen;
  }

  if (pos != ndSize)
    return {};
  return names;
}

bool TryLoadAppendedMountRecords(
    uint32_t baseCloakCount,
    std::vector<std::array<uint8_t, kServerCloakRecordSize>> &outRecords) {
  outRecords.clear();

  // Source 1: Explicit server MountItem.dat (+ optional MountItem_str.dat).
  if (LoadMountRecordsFromServerDat(".\\script\\MountItem.dat",
                                    ".\\script\\MountItem_str.dat",
                                    baseCloakCount, outRecords)) {
    return true;
  }

  // Source 2: Auto-extract from 4.55 Item.edf (+ NDItem.edf) if present.
  std::vector<uint8_t> itemEdf;
  const char *itemCandidates[] = {
      ".\\Script\\Item.edf",
      ".\\DataTable\\Item.edf",
      "..\\..\\Client\\DataTable\\Item.edf",
      "..\\..\\..\\Client\\DataTable\\Item.edf",
  };
  const char *matchedItemPath = nullptr;
  for (const char *candidate : itemCandidates) {
    if (Synaptix::Mount455::DecryptEdfFile(candidate, itemEdf)) {
      matchedItemPath = candidate;
      break;
    }
  }
  if (!matchedItemPath) {
    LogFmt("[MountItem455Bridge] WARNING: MountItem.dat not found and no "
           "Item.edf found in fallback paths.");
    return false;
  }

  std::vector<uint8_t> ndEdf;
  const char *ndCandidates[] = {
      ".\\DataTable\\en-ph\\NDItem.edf",
      ".\\DataTable\\zh-tw\\NDItem.edf",
      ".\\DataTable\\NDItem.edf",
      ".\\Script\\NDItem.edf",
      "..\\..\\Client\\DataTable\\en-ph\\NDItem.edf",
      "..\\..\\Client\\DataTable\\zh-tw\\NDItem.edf",
      "..\\..\\Client\\DataTable\\NDItem.edf",
      "..\\..\\..\\Client\\DataTable\\en-ph\\NDItem.edf",
      "..\\..\\..\\Client\\DataTable\\zh-tw\\NDItem.edf",
      "..\\..\\..\\Client\\DataTable\\NDItem.edf",
  };
  for (const char *ndPath : ndCandidates) {
    std::vector<uint8_t> candidateNd;
    if (!Synaptix::Mount455::DecryptEdfFile(ndPath, candidateNd))
      continue;
    if (!ExtractNdMountNames(candidateNd.data(), candidateNd.size()).empty()) {
      ndEdf = std::move(candidateNd);
      break;
    }
  }

  if (ExtractMountRecordsFromItemEdf(
          itemEdf.data(), itemEdf.size(),
          ndEdf.empty() ? nullptr : ndEdf.data(), ndEdf.size(), baseCloakCount,
          outRecords) &&
      !outRecords.empty()) {
    return true;
  }
  LogFmt("[MountItem455Bridge] WARNING: Found %s but extracted 0 MountItem "
         "records (not 4.55 or empty block 46).",
         matchedItemPath);
  return false;
}

int64_t __fastcall hkGetItemTableCode(const char *psItemCode) {
  if (HasMountCodePrefix(psItemCode)) {
    return 7; // tbl_code_cloak (shared server cloak/mount table)
  }
  return oGetItemTableCode ? oGetItemTableCode(psItemCode) : -1;
}

char __fastcall hkWriteTableData(int nItemNum, void *pItemData, bool bUseHash,
                                 char *szErrCode) {
  const char ok =
      oWriteTableData ? oWriteTableData(nItemNum, pItemData, bUseHash, szErrCode)
                      : 0;
  if (!ok || nItemNum != 37 || !pItemData)
    return ok;

  uint8_t *pTable7 = static_cast<uint8_t *>(pItemData) + 7 * RVA::RecordDataStride;
  uint32_t &recNum = *reinterpret_cast<uint32_t *>(pTable7 + kRecOffNum);
  const uint32_t recSize = *reinterpret_cast<uint32_t *>(pTable7 + kRecOffSize);
  uint32_t &lowNum = *reinterpret_cast<uint32_t *>(pTable7 + kRecOffLowNum);
  char **&rows = *reinterpret_cast<char ***>(pTable7 + kRecOffRows);
  uint32_t *&hashList = *reinterpret_cast<uint32_t **>(pTable7 + kRecOffHashList);

  s_baseCloakCount = recNum;
  s_appendedCount = 0;

  if (recSize != kServerCloakRecordSize)
    return ok;

  // If cloaKItem.dat already carries iv* MountItem codes, keep native rows.
  for (uint32_t i = 0; i < recNum; ++i) {
    if (rows && rows[i] && HasMountCodePrefix(rows[i] + 4)) {
      return ok;
    }
  }

  std::vector<std::array<uint8_t, kServerCloakRecordSize>> mountRows;
  if (!TryLoadAppendedMountRecords(s_baseCloakCount, mountRows) ||
      mountRows.empty()) {
    LogFmt("[MountItem455Bridge] WARNING: MountItem bridge inactive (neither "
           ".\\script\\MountItem.dat nor 4.55 Item.edf table 46 provided rows; "
           "keeping %u base cloak rows).",
           s_baseCloakCount);
    return ok;
  }

  const uintptr_t base = SynaptixCore::GetExeBase();
  auto fnNewArray = reinterpret_cast<tZoneNewArray>(base + kRvaZoneNewArray);
  auto fnDeleteArray =
      reinterpret_cast<tZoneDeleteArray>(base + kRvaZoneDeleteArray);
  auto fnMakeHash = reinterpret_cast<tMakeHashTable>(base + kRvaMakeHashTable);

  const uint32_t newCount =
      s_baseCloakCount + static_cast<uint32_t>(mountRows.size());
  char **newRows =
      static_cast<char **>(fnNewArray(static_cast<size_t>(newCount) * sizeof(char *)));
  if (!newRows)
    return ok;

  for (uint32_t i = 0; i < s_baseCloakCount; ++i) {
    newRows[i] = rows ? rows[i] : nullptr;
  }
  for (size_t r = 0; r < mountRows.size(); ++r) {
    char *cell = static_cast<char *>(fnNewArray(kServerCloakRecordSize));
    if (!cell)
      return ok;
    memcpy(cell, mountRows[r].data(), kServerCloakRecordSize);
    newRows[s_baseCloakCount + r] = cell;
  }

  if (rows)
    fnDeleteArray(rows);
  rows = newRows;
  recNum = newCount;
  lowNum = newCount;
  s_appendedCount = static_cast<uint32_t>(mountRows.size());

  if (hashList) {
    fnDeleteArray(hashList);
    hashList = nullptr;
  }
  if (bUseHash && !fnMakeHash(pTable7, 2, 5, szErrCode)) {
    SynaptixLog("[MountItem455Bridge] WARNING: MakeHashTable rebuild failed.");
  }

  return ok;
}

char __fastcall hkSetGlobalDataName(void *pMainThread) {
  if (s_appendedCount == 0 || !oSetGlobalDataName) {
    return oSetGlobalDataName ? oSetGlobalDataName(pMainThread) : 0;
  }

  const uintptr_t base = SynaptixCore::GetExeBase();
  uint8_t *pTable7 =
      reinterpret_cast<uint8_t *>(base + RVA::ItemRecordTables +
                                  7 * RVA::RecordDataStride);
  uint32_t &recNum = *reinterpret_cast<uint32_t *>(pTable7 + kRecOffNum);

  const uint32_t savedCount = recNum;
  recNum = s_baseCloakCount;
  const char ok = oSetGlobalDataName(pMainThread);
  recNum = savedCount;
  return ok;
}

template <typename Fn>
bool HookRva(uintptr_t base, uintptr_t rva, void *detour, Fn &orig,
             const char *name) {
  LPVOID target = reinterpret_cast<LPVOID>(base + rva);
  if (MH_CreateHook(target, detour, reinterpret_cast<LPVOID *>(&orig)) !=
      MH_OK) {
    LogFmt("[MountItem455Bridge] CreateHook failed: %s", name);
    return false;
  }
  if (MH_EnableHook(target) != MH_OK) {
    LogFmt("[MountItem455Bridge] EnableHook failed: %s", name);
    return false;
  }
  return true;
}

} // namespace

void BuildServerCloak544FromMount204(
    const uint8_t src[204], uint32_t assignedServerIndex,
    const char *overrideName,
    std::array<uint8_t, kServerCloakRecordSize> &outCloak) {
  Synaptix::Mount455::BuildServerCloak544FromMount204(
      src, assignedServerIndex, overrideName, outCloak.data());
}

bool LoadMountRecordsFromServerDat(
    const char *datPath, const char *strDatPath, uint32_t baseCloakCount,
    std::vector<std::array<uint8_t, kServerCloakRecordSize>> &outRecords) {
  outRecords.clear();
  if (!datPath)
    return false;

  FILE *fp = nullptr;
  if (fopen_s(&fp, datPath, "rb") != 0 || !fp)
    return false;

  uint32_t header[3] = {};
  if (fread(header, sizeof(uint32_t), 3, fp) != 3) {
    fclose(fp);
    return false;
  }
  const uint32_t count = header[0];
  const uint32_t recSize = header[2];
  if (recSize != kServerCloakRecordSize || count == 0 || count > 50000) {
    fclose(fp);
    return false;
  }

  const auto strNames = LoadMountStrDatNames(strDatPath);
  outRecords.resize(count);
  for (uint32_t i = 0; i < count; ++i) {
    if (fread(outRecords[i].data(), 1, kServerCloakRecordSize, fp) !=
        kServerCloakRecordSize) {
      outRecords.clear();
      fclose(fp);
      return false;
    }
    uint8_t *rec = outRecords[i].data();
    WriteAt<uint32_t>(rec, 0, baseCloakCount + i);
    WriteAt<int32_t>(rec, 212, 200); // Ensure IsServerMountItem recognizes record

    char lowerCode[65] = {};
    memcpy(lowerCode, rec + 4, 64);
    for (char &ch : lowerCode) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    auto it = strNames.find(lowerCode);
    if (it != strNames.end()) {
      memset(rec + 140, 0, 64);
      memcpy(rec + 140, it->second.c_str(),
             (std::min<size_t>)(it->second.size(), 63));
    }
  }
  fclose(fp);
  return true;
}

bool ExtractMountRecordsFromItemEdf(
    const uint8_t *itemEdfPayload, size_t itemEdfSize,
    const uint8_t *ndItemEdfPayload, size_t ndItemEdfSize,
    uint32_t baseCloakCount,
    std::vector<std::array<uint8_t, kServerCloakRecordSize>> &outRecords) {
  outRecords.clear();
  if (!itemEdfPayload || itemEdfSize < 10)
    return false;

  const auto ndNames = ExtractNdMountNames(ndItemEdfPayload, ndItemEdfSize);

  size_t pos = 0;
  size_t blockIdx = 0;
  while (pos + 10 <= itemEdfSize) {
    const uint16_t f1Id = ReadU16(itemEdfPayload + pos);
    const uint32_t length = ReadU32(itemEdfPayload + pos + 2);
    const uint32_t ownOffset = ReadU32(itemEdfPayload + pos + 6);
    if ((f1Id >> 8) != 0xF1u || ownOffset != pos ||
        static_cast<uint64_t>(pos) + 10ull + length > itemEdfSize) {
      break;
    }

    const size_t bodyOffset = pos + 10;
    if (blockIdx == 46 && length >= 8 && f1Id != 0xF130u) {
      const uint32_t count = ReadU32(itemEdfPayload + bodyOffset);
      const uint32_t rowSize = ReadU32(itemEdfPayload + bodyOffset + 4);
      if (rowSize == Synaptix::Mount455::kMountItem455RowSize &&
          static_cast<uint64_t>(count) * rowSize + 8ull == length) {
        outRecords.resize(count);
        const uint8_t *rows = itemEdfPayload + bodyOffset + 8;
        for (uint32_t r = 0; r < count; ++r) {
          const uint8_t *src =
              rows + static_cast<size_t>(r) * Synaptix::Mount455::kMountItem455RowSize;
          const uint32_t nativeIdx = ReadU32(src);
          const size_t nameIdx =
              (nativeIdx < ndNames.size()) ? nativeIdx : static_cast<size_t>(r);
          const char *overrideName =
              (nameIdx < ndNames.size() && ndNames[nameIdx][0] != '\0')
                  ? ndNames[nameIdx].data()
                  : nullptr;
          BuildServerCloak544FromMount204(src, baseCloakCount + r, overrideName,
                                          outRecords[r]);
        }
        return !outRecords.empty();
      }
    }
    pos = bodyOffset + length;
    ++blockIdx;
  }

  return false;
}

void InstallEarly() {
  if (s_installed)
    return;
  const uintptr_t base = SynaptixCore::GetExeBase();
  if (!base)
    return;

  bool ok = true;
  ok &= HookRva(base, kRvaGetItemTableCode,
                reinterpret_cast<void *>(&hkGetItemTableCode),
                oGetItemTableCode, "GetItemTableCode");
  ok &= HookRva(base, kRvaWriteTableData,
                reinterpret_cast<void *>(&hkWriteTableData), oWriteTableData,
                "WriteTableData");
  ok &= HookRva(base, kRvaSetGlobalDataName,
                reinterpret_cast<void *>(&hkSetGlobalDataName),
                oSetGlobalDataName, "SetGlobalDataName");
  s_installed = ok;
}

} // namespace MountItem455Bridge
} // namespace Mods
