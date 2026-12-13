#include "core/Globals.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "mods/ItemFormat455Bridge.h"
#include "MinHook.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Mods {
namespace ItemFormat455Bridge {
namespace {

constexpr uintptr_t kExeDefaultBase = 0x00400000u;
constexpr uintptr_t kRvaEdfOpen = 0x005CB7A0u - kExeDefaultBase;
constexpr uintptr_t kRvaEdfClear = 0x005CB860u - kExeDefaultBase;
constexpr uintptr_t kRvaGetItemRecord = 0x005DC080u - kExeDefaultBase;
constexpr uintptr_t kRvaGetItemDesc = 0x005DC470u - kExeDefaultBase;
constexpr uintptr_t kRvaGetItemDescByIdx = 0x005DC500u - kExeDefaultBase;
constexpr uintptr_t kRvaGetTableCount = 0x005DC830u - kExeDefaultBase;
constexpr uintptr_t kRvaCloakPrepare = 0x00420F20u - kExeDefaultBase;
constexpr uintptr_t kRvaCloakTooltipMain = 0x00628100u - kExeDefaultBase;
constexpr uintptr_t kRvaCloakTooltipCmp = 0x0062E180u - kExeDefaultBase;

constexpr uintptr_t kRvaGuiToBoardItem = 0x0041EEF0u - kExeDefaultBase;
constexpr uintptr_t kRvaGuiFromItem = 0x0040A850u - kExeDefaultBase;
constexpr uintptr_t kRvaBoardItemGetRecord = 0x00404B70u - kExeDefaultBase;
constexpr uintptr_t kRvaGetGuiModel = 0x0047AFC0u - kExeDefaultBase;
constexpr uintptr_t kRvaGetGradeColor = 0x005F6680u - kExeDefaultBase;
constexpr uintptr_t kRvaStrLookup = 0x005DE430u - kExeDefaultBase;
constexpr uintptr_t kRvaGetPlayerLevel = 0x0063B970u - kExeDefaultBase;
constexpr uintptr_t kRvaGetRaceName = 0x00622A60u - kExeDefaultBase;
constexpr uintptr_t kRvaGetPlayerRace = 0x00748A60u - kExeDefaultBase;
constexpr uintptr_t kRvaCanRaceEquip = 0x00622AC0u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipInitBuffer = 0x00625100u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipFinalize = 0x00625330u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipAddColor = 0x00625860u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipAddRow = 0x006259B0u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipAddTrade = 0x00627570u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipAddDesc = 0x00626C90u - kExeDefaultBase;
constexpr uintptr_t kRvaTooltipAddPrice = 0x00626160u - kExeDefaultBase;
constexpr uintptr_t kRvaGetTooltipMgr = 0x004F1830u - kExeDefaultBase;
constexpr uintptr_t kRvaCommitTooltip = 0x0060BD60u - kExeDefaultBase;

constexpr uintptr_t kAddrNdLangMgr = 0x027BD4C0u;
constexpr uintptr_t kAddrTipWindowIdx = 0x027C0CFCu;
constexpr uintptr_t kAddrTipLinesBase = 0x027C0DE8u;
constexpr uintptr_t kAddrTipLabelsBase = 0x027C8EE8u;
constexpr uintptr_t kAddrTipLabelColors = 0x027C8EF0u;
constexpr uintptr_t kAddrTipLineCount = 0x027D17ECu;
constexpr uintptr_t kAddrTipLabelCount = 0x027D17EDu;
constexpr uintptr_t kAddrTipTalicCount = 0x027D17F4u;
constexpr uintptr_t kAddrTipTalicSprites = 0x027D181Cu;
constexpr size_t kTipWindowStride = 68464u;

constexpr size_t kEdfSizeOffset = 288;
constexpr size_t kEdfCursorOffset = 292;
constexpr size_t kEdfBufferOffset = 296;

struct SwappedEdfBuffer {
  void *originalBuffer = nullptr;
  uint32_t originalSize = 0;
  std::vector<uint8_t> bridgedPayload;
};

using tEdfOpen = int(__thiscall *)(void *thisPtr, const char *lpFileName);
using tEdfClear = void *(__thiscall *)(void *thisPtr);
using tGetItemRecord = void *(__thiscall *)(void *thisPtr, uint32_t tblIdx,
                                            uint32_t itemIdx);
using tGetTableCount = int(__thiscall *)(void *thisPtr, uint32_t tblIdx);
using tGetItemDesc = const char *(__thiscall *)(void *thisPtr, uint32_t tblIdx,
                                                int id);
using tCloakPrepare = void(__cdecl *)(void *a1, char a2);
using tCloakTooltipBuild = void(__cdecl *)(void *a1, char *Source,
                                           unsigned char a3);

tEdfOpen oEdfOpen = nullptr;
tEdfClear oEdfClear = nullptr;
tGetItemRecord oGetItemRecord = nullptr;
tGetTableCount oGetTableCount = nullptr;
tGetItemDesc oGetItemDesc = nullptr;
tGetItemDesc oGetItemDescByIdx = nullptr;
tCloakPrepare oCloakPrepare = nullptr;
tCloakTooltipBuild oCloakTooltipMain = nullptr;
tCloakTooltipBuild oCloakTooltipCmp = nullptr;

uintptr_t s_exeBase = kExeDefaultBase;

std::mutex s_edfMutex;
std::unordered_map<void *, SwappedEdfBuffer> s_swappedBuffers;

std::mutex s_registryMutex;
Item455Codec::MountItemRegistryData s_registry;
std::vector<std::unique_ptr<Item455Codec::MountItemRegistryData>> s_retiredSnapshots;
std::atomic<Item455Codec::MountItemRegistryData *> s_registrySnapshot{nullptr};
std::atomic<bool> s_has455Mounts{false};
std::atomic<bool> s_itemWas455{false};
std::atomic<uint8_t> s_ndLayout{0};
std::atomic<uint32_t> s_nativeCloakCount{0};
std::atomic<uint32_t> s_tableRowCounts[46]{};
std::atomic<uint32_t> s_ndNameCounts[44]{};
std::atomic<bool> s_loggedRuntimeOob[47]{};
bool s_loggedNdShortages = false;
bool s_installed = false;

void PublishRegistrySnapshotLocked() {
  auto snap = std::make_unique<Item455Codec::MountItemRegistryData>(s_registry);
  Item455Codec::MountItemRegistryData *raw = snap.get();
  s_retiredSnapshots.push_back(std::move(snap));
  s_registrySnapshot.store(raw, std::memory_order_release);
}

void ResetOobLogFlags() {
  for (auto &flag : s_loggedRuntimeOob) {
    flag.store(false, std::memory_order_relaxed);
  }
}

void SyncAtomicCountsLocked() {
  s_ndLayout.store(static_cast<uint8_t>(s_registry.ndLayout),
                   std::memory_order_release);
  for (size_t i = 0; i < 46; ++i) {
    s_tableRowCounts[i].store(s_registry.tableRowCounts[i],
                              std::memory_order_release);
  }
  for (size_t i = 0; i < 44; ++i) {
    s_ndNameCounts[i].store(s_registry.ndNameCounts[i],
                            std::memory_order_release);
  }
}

void LogNdItemShortagesLocked() {
  if (s_loggedNdShortages || !s_itemWas455.load(std::memory_order_acquire) ||
      s_registry.ndLayout == Item455Codec::NdItemLayout::Unknown) {
    return;
  }
  s_loggedNdShortages = true;
  for (size_t k = 0; k < 44; ++k) {
    const uint32_t itemRows = s_registry.tableRowCounts[k];
    const uint32_t ndRows = s_registry.ndNameCounts[k];
    if (itemRows > ndRows) {
      Core::Log("[ItemFormat455Bridge] WARNING: NDItem table %zu has fewer "
                "names (%u) than 4.55 Item.edf rows (%u); out-of-range items "
                "will fall back to item code/record names.",
                k, ndRows, itemRows);
    }
  }
}

bool HasPrintableAsciiName(const char *buf, size_t maxLen) {
  if (!buf || buf[0] == '\0')
    return false;
  for (size_t i = 0; i < maxLen; ++i) {
    const unsigned char c = static_cast<unsigned char>(buf[i]);
    if (c == '\0')
      return i > 0;
    if (c < 0x20 || c >= 0x7F)
      return false;
  }
  return true;
}

const char *ClientTablePrefix(uint32_t tblIdx) {
  static constexpr const char *kPrefixes[37] = {
      "if", "iu", "il", "ig", "is", "ih", "iw", "id", "ik", "ii",
      "ia", "ib", "im", "ip", "ie", "it", "io", "ir", "ic", "in",
      "iy", "iz", "iq", "ix", "ij", "gt", "tr", "sk", "ti", "ev",
      "re", "bx", "fi", "um", "rd", "lk", "cu"};
  return (tblIdx < 37) ? kPrefixes[tblIdx] : nullptr;
}

void PopulateFallbackRecordName(void *rec, uint32_t tblIdx, uint32_t itemIdx) {
  if (!rec || SafeRead::IsBad(rec, 72))
    return;
  uint8_t *bytes = static_cast<uint8_t *>(rec);
  char *nameBuf = reinterpret_cast<char *>(bytes + 8);
  if (HasPrintableAsciiName(nameBuf, 64))
    return;

  uint32_t clCode = 0;
  memcpy(&clCode, bytes + 4, sizeof(clCode));
  const char *prefix = ClientTablePrefix(tblIdx);
  const std::string decoded =
      prefix ? Synaptix::Mount455::DecodeClCode(clCode, prefix) : std::string{};
  if (!decoded.empty()) {
    std::snprintf(nameBuf, 64, "%s", decoded.c_str());
  } else {
    std::snprintf(nameBuf, 64, "Item_%u_%u", tblIdx, itemIdx);
  }
}

bool IsMountModelDescriptor(uint32_t desc) {
  if (desc == 0 || desc == 0xFFFFFFFFu)
    return false;
  if (((desc >> 28) & 0xFu) != 0)
    return false;
  const uint32_t fixPart = (desc >> 20) & 0xFFu;
  const uint32_t group = (desc >> 16) & 0xFu;
  return (fixPart == 200u) || (group == 8u);
}

struct MountTooltipMeta {
  bool active = false;
  void *guiItem = nullptr;
  float moveSpd = 0.0f;
  uint8_t effCodes[4]{};
  float effUnits[4]{};
};

thread_local MountTooltipMeta s_tlsMountTooltip{};

bool LookupMountTooltipMeta(const Item455Codec::MountItemRegistryData *snap,
                          const char *sourceName, uint32_t guiModel,
                          MountTooltipMeta &outMeta) {
  if (!snap)
    return false;
  for (const auto &entry : snap->mounts) {
    const char *proxyName =
        reinterpret_cast<const char *>(entry.proxyCloakRow.data() + 8);
    const bool nameMatch =
        (sourceName && sourceName[0] != '\0' &&
         std::strncmp(proxyName, sourceName, 63) == 0);
    const bool modelMatch =
        (guiModel != 0 && entry.modelDescriptor != 0 &&
         (entry.modelDescriptor & 0xFF0FFFFFu) == (guiModel & 0xFF0FFFFFu));
    if (nameMatch && (guiModel == 0 || modelMatch)) {
      outMeta.active = true;
      memcpy(&outMeta.moveSpd, entry.proxyCloakRow.data() + 236, 4);
      for (int e = 0; e < 4; ++e) {
        outMeta.effCodes[e] = entry.proxyCloakRow[185 + e];
        memcpy(&outMeta.effUnits[e],
               entry.proxyCloakRow.data() + 192 + e * 4, 4);
      }
      return true;
    }
  }
  return false;
}

std::string FormatExtraMountEffect(uint8_t code, float val) {
  char buf[96] = {};
  switch (code) {
  case 59:
    std::snprintf(buf, sizeof(buf), "EXP Gain %.0f%% Increase",
                  static_cast<double>(val * 100.0f));
    return buf;
  case 61:
    std::snprintf(buf, sizeof(buf), "NPC Buy Discount %.0f%%",
                  static_cast<double>(val * 100.0f));
    return buf;
  case 62:
    std::snprintf(buf, sizeof(buf), "NPC Sell Price %.0f%% Increase",
                  static_cast<double>(val * 100.0f));
    return buf;
  default:
    return {};
  }
}

void BuildMountTooltipWindow(void *guiItem, char *source, uint8_t a3,
                             uint8_t windowIdx, const MountTooltipMeta &meta) {
  const uintptr_t base = s_exeBase ? s_exeBase : kExeDefaultBase;
  const uintptr_t dataDelta = base - kExeDefaultBase;

  auto fnInitBuffer = reinterpret_cast<void *(__cdecl *)(char)>(
      base + kRvaTooltipInitBuffer);
  auto fnAddRow = reinterpret_cast<int(__cdecl *)(const char *, const char *, ...)>(
      base + kRvaTooltipAddRow);
  auto fnAddColor =
      reinterpret_cast<int(__cdecl *)(char, char, int, const char *, ...)>(
          base + kRvaTooltipAddColor);
  auto fnFinalize = reinterpret_cast<int (*)()>(base + kRvaTooltipFinalize);
  auto fnAddTrade =
      reinterpret_cast<int(__cdecl *)(int)>(base + kRvaTooltipAddTrade);
  auto fnAddDesc = reinterpret_cast<size_t(__cdecl *)(const unsigned char *)>(
      base + kRvaTooltipAddDesc);
  auto fnAddPrice =
      reinterpret_cast<void(__cdecl *)(unsigned char, char, float, unsigned char)>(
          base + kRvaTooltipAddPrice);
  auto fnGetTipMgr = reinterpret_cast<void *(*)()>(base + kRvaGetTooltipMgr);
  auto fnCommit = reinterpret_cast<int(__thiscall *)(
      void *, char, void *, char, void *, void *, void *, void *, int, char)>(
      base + kRvaCommitTooltip);
  auto fnGetGradeColor =
      reinterpret_cast<int(__cdecl *)(unsigned char)>(base + kRvaGetGradeColor);
  auto fnStrLookup = reinterpret_cast<const char *(__thiscall *)(void *, unsigned int)>(
      base + kRvaStrLookup);
  auto fnGetGuiModel =
      reinterpret_cast<uint32_t(__thiscall *)(void *)>(base + kRvaGetGuiModel);
  auto fnGetPlayerLevel =
      reinterpret_cast<unsigned char (*)()>(base + kRvaGetPlayerLevel);
  auto fnGetRaceName =
      reinterpret_cast<const char *(__cdecl *)(uint32_t)>(base + kRvaGetRaceName);
  auto fnGetPlayerRace =
      reinterpret_cast<unsigned char (*)()>(base + kRvaGetPlayerRace);
  auto fnCanRaceEquip = reinterpret_cast<int(__cdecl *)(uint32_t, unsigned char)>(
      base + kRvaCanRaceEquip);

  void *ndLang = reinterpret_cast<void *>(dataDelta + kAddrNdLangMgr);
  auto *tipWindowIdxPtr =
      reinterpret_cast<uint8_t *>(dataDelta + kAddrTipWindowIdx);

  fnInitBuffer(static_cast<char>(windowIdx));
  const uint8_t w = *tipWindowIdxPtr;
  const uintptr_t wOff = static_cast<uintptr_t>(w) * kTipWindowStride;

  // Title + Grade color (keeps BorderGradeTooltip synchronized).
  fnAddRow(source, nullptr, 0);
  auto *titleColor = reinterpret_cast<int *>(dataDelta + kAddrTipLabelColors + wOff);
  *titleColor = fnGetGradeColor(static_cast<unsigned char>(source[132]));

  // 1. Type : Mount
  const char *lblType = fnStrLookup(ndLang, 0x370u);
  fnAddRow(lblType ? lblType : "Type", "%s", "Mount");

  // 2. Required Level (clamp minimum 1).
  uint16_t minLvl = 0;
  memcpy(&minLvl, source + 134, sizeof(minLvl));
  if (minLvl == 0)
    minLvl = 1;
  int32_t maxLvl = -1;
  memcpy(&maxLvl, source + 136, sizeof(maxLvl));
  const char *lblLvl = fnStrLookup(ndLang, 0x371u);
  if (maxLvl == -1) {
    fnAddRow(lblLvl ? lblLvl : "Required Level", "%d", static_cast<int>(minLvl));
  } else {
    fnAddRow(lblLvl ? lblLvl : "Required Level", "%d - %d",
             static_cast<int>(minLvl), static_cast<int>(maxLvl));
  }
  const uint8_t playerLvl = fnGetPlayerLevel();
  if (minLvl > playerLvl ||
      (maxLvl != -1 && static_cast<int32_t>(playerLvl) > maxLvl)) {
    const uint8_t lineCount =
        *reinterpret_cast<const uint8_t *>(dataDelta + kAddrTipLineCount + wOff);
    if (maxLvl == -1) {
      fnAddColor(static_cast<char>(lineCount - 1), 0, -65536, "%d",
                 static_cast<int>(minLvl));
    } else {
      fnAddColor(static_cast<char>(lineCount - 1), 0, -65536, "%d - %d",
                 static_cast<int>(minLvl), static_cast<int>(maxLvl));
    }
  }

  // 3. Race
  const uint32_t model = fnGetGuiModel(guiItem);
  const char *raceStr = fnGetRaceName(model);
  const char *lblRace = fnStrLookup(ndLang, 0x373u);
  fnAddRow(lblRace ? lblRace : "Race", "%s", raceStr ? raceStr : "");
  const uint8_t playerRace = fnGetPlayerRace();
  if (!fnCanRaceEquip(model, playerRace)) {
    const uint8_t lineCount =
        *reinterpret_cast<const uint8_t *>(dataDelta + kAddrTipLineCount + wOff);
    fnAddColor(static_cast<char>(lineCount - 1), 0, -65536, "%s",
               raceStr ? raceStr : "");
  }

  // 4. Mount Speed (%.2f, e.g. 12.50)
  char spdBuf[32] = {};
  std::snprintf(spdBuf, sizeof(spdBuf), "%.2f", static_cast<double>(meta.moveSpd));
  fnAddRow("Mount Speed", "%s", spdBuf);

  // 5. Special Effects (Eff1..4 from native formatter + 4.55 code fallbacks)
  std::vector<std::string> effLines;
  effLines.reserve(4);
  for (int i = 0; i < 4; ++i) {
    const char *nativeEff = source + 892 + 64 * i;
    if (nativeEff[0] != '\0') {
      effLines.emplace_back(nativeEff);
    } else if (meta.effCodes[i] != 0) {
      std::string extra = FormatExtraMountEffect(meta.effCodes[i], meta.effUnits[i]);
      if (!extra.empty())
        effLines.push_back(std::move(extra));
    }
  }
  const char *lblEff = fnStrLookup(ndLang, 0x384u);
  if (!effLines.empty()) {
    fnAddRow(lblEff ? lblEff : "Special Effects", "%s", effLines[0].c_str());
    for (size_t i = 1; i < effLines.size(); ++i) {
      fnAddRow(nullptr, "%s", effLines[i].c_str());
    }
  } else {
    const char *lblNone = fnStrLookup(ndLang, 0x67u);
    fnAddRow(lblEff ? lblEff : "Special Effects", "%s",
             lblNone ? lblNone : "None");
  }

  // 6. Rental Period
  if (source[64] != '\0') {
    const char *lblRental = fnStrLookup(ndLang, 0xB8Au);
    fnAddRow(lblRental ? lblRental : "Rental period", "%s", source + 64);
  }

  // 7. Trade restrictions, Description, Price, Finalize, Commit
  int tradeFlags = 0;
  memcpy(&tradeFlags, source + 128, sizeof(tradeFlags));
  fnAddTrade(tradeFlags);

  const unsigned char *descPtr = nullptr;
  memcpy(&descPtr, source + 1720, sizeof(descPtr));
  fnAddDesc(descPtr);

  uint32_t rawPrice = 0;
  memcpy(&rawPrice, source + 1716, sizeof(rawPrice));
  fnAddPrice(a3, source[1712], static_cast<float>(rawPrice), 1u);

  fnFinalize();

  void *tipMgr = fnGetTipMgr();
  if (tipMgr) {
    const char lineCount =
        *reinterpret_cast<const char *>(dataDelta + kAddrTipLineCount + wOff);
    void *linesBuf = reinterpret_cast<void *>(dataDelta + kAddrTipLinesBase + wOff);
    const char labelCount =
        *reinterpret_cast<const char *>(dataDelta + kAddrTipLabelCount + wOff);
    void *labelsBuf = reinterpret_cast<void *>(dataDelta + kAddrTipLabelsBase + wOff);
    void *talicCountPtr =
        reinterpret_cast<void *>(dataDelta + kAddrTipTalicCount + wOff);
    void *talicSprites =
        reinterpret_cast<void *>(dataDelta + kAddrTipTalicSprites + wOff);
    const char commitWin = (windowIdx == 0) ? 0 : static_cast<char>(w);
    fnCommit(tipMgr, lineCount, linesBuf, labelCount, labelsBuf, guiItem,
             talicCountPtr, talicSprites, 0, commitWin);
  }
}

void __cdecl hkCloakPrepare(void *a1, char a2) {
  MountTooltipMeta prev = s_tlsMountTooltip;
  s_tlsMountTooltip = MountTooltipMeta{};

  if (a1 && s_exeBase) {
    auto fnGuiToBoardItem =
        reinterpret_cast<void *(__cdecl *)(void *)>(s_exeBase + kRvaGuiToBoardItem);
    auto fnGuiFromItem =
        reinterpret_cast<void *(__thiscall *)(void *)>(s_exeBase + kRvaGuiFromItem);
    auto fnGetRecord = reinterpret_cast<const uint8_t *(__thiscall *)(void *)>(
        s_exeBase + kRvaBoardItemGetRecord);
    auto fnGetGuiModel = reinterpret_cast<uint32_t(__thiscall *)(void *)>(
        s_exeBase + kRvaGetGuiModel);

    void *boardItem = fnGuiToBoardItem(a1);
    void *guiItem = fnGuiFromItem(a1);
    const uint8_t *rec = boardItem ? fnGetRecord(boardItem) : nullptr;
    if (guiItem && rec && !SafeRead::IsBad(rec, Synaptix::Mount455::kCloakItem415RowSize)) {
      uint32_t idx = 0, clcode = 0, recModel = 0;
      memcpy(&idx, rec + 0, 4);
      memcpy(&clcode, rec + 4, 4);
      memcpy(&recModel, rec + 72, 4);
      const uint32_t guiModel =
          !SafeRead::IsBad(reinterpret_cast<const uint8_t *>(guiItem) + 92, 4)
              ? fnGetGuiModel(guiItem)
              : 0;
      if (IsMountModelDescriptor(recModel) || IsMountModelDescriptor(guiModel) ||
          IsMountByCodeOrIndex(clcode, idx)) {
        s_tlsMountTooltip.active = true;
        s_tlsMountTooltip.guiItem = guiItem;
        memcpy(&s_tlsMountTooltip.moveSpd, rec + 236, 4);
        for (int e = 0; e < 4; ++e) {
          s_tlsMountTooltip.effCodes[e] = rec[185 + e];
          memcpy(&s_tlsMountTooltip.effUnits[e], rec + 192 + e * 4, 4);
        }
      }
    }
  }

  if (oCloakPrepare)
    oCloakPrepare(a1, a2);
  s_tlsMountTooltip = prev;
}

bool HandleMountTooltipHook(void *guiItem, char *source, unsigned char a3,
                            uint8_t windowIdx) {
  if (!guiItem || !source)
    return false;

  if (s_tlsMountTooltip.active && s_tlsMountTooltip.guiItem == guiItem) {
    BuildMountTooltipWindow(guiItem, source, a3, windowIdx, s_tlsMountTooltip);
    return true;
  }

  const uintptr_t base = s_exeBase ? s_exeBase : kExeDefaultBase;
  auto fnGetGuiModel =
      reinterpret_cast<uint32_t(__thiscall *)(void *)>(base + kRvaGetGuiModel);
  const uint32_t guiModel =
      !SafeRead::IsBad(reinterpret_cast<const uint8_t *>(guiItem) + 92, 4)
          ? fnGetGuiModel(guiItem)
          : 0;
  MountTooltipMeta fallback{};
  bool found = false;
  if (s_has455Mounts.load(std::memory_order_acquire)) {
    found = LookupMountTooltipMeta(
        s_registrySnapshot.load(std::memory_order_acquire), source, guiModel,
        fallback);
  }
  if (found || IsMountModelDescriptor(guiModel)) {
    fallback.active = true;
    BuildMountTooltipWindow(guiItem, source, a3, windowIdx, fallback);
    return true;
  }
  return false;
}

void __cdecl hkCloakTooltipMain(void *a1, char *source, unsigned char a3) {
  if (HandleMountTooltipHook(a1, source, a3, 0))
    return;
  if (oCloakTooltipMain)
    oCloakTooltipMain(a1, source, a3);
}

void __cdecl hkCloakTooltipCmp(void *a1, char *source, unsigned char a3) {
  if (HandleMountTooltipHook(a1, source, a3, 1))
    return;
  if (oCloakTooltipCmp)
    oCloakTooltipCmp(a1, source, a3);
}

std::string LowerBasename(const char *path) {
  if (!path)
    return {};
  const char *slash1 = strrchr(path, '\\');
  const char *slash2 = strrchr(path, '/');
  const char *base = path;
  if (slash1 && slash2)
    base = (slash1 > slash2 ? slash1 : slash2) + 1;
  else if (slash1)
    base = slash1 + 1;
  else if (slash2)
    base = slash2 + 1;

  std::string out(base);
  for (char &ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

void InstallSwappedBuffer(void *thisPtr, void *origBuf, uint32_t origSize,
                          std::vector<uint8_t> &&bridged) {
  SwappedEdfBuffer entry;
  entry.originalBuffer = origBuf;
  entry.originalSize = origSize;
  entry.bridgedPayload = std::move(bridged);

  uint8_t *obj = static_cast<uint8_t *>(thisPtr);
  const uint32_t bridgedSize =
      static_cast<uint32_t>(entry.bridgedPayload.size());
  void *bridgedPtr = entry.bridgedPayload.data();
  const uint32_t zeroCursor = 0;

  memcpy(obj + kEdfSizeOffset, &bridgedSize, sizeof(bridgedSize));
  memcpy(obj + kEdfCursorOffset, &zeroCursor, sizeof(zeroCursor));
  memcpy(obj + kEdfBufferOffset, &bridgedPtr, sizeof(bridgedPtr));

  std::lock_guard<std::mutex> lock(s_edfMutex);
  s_swappedBuffers[thisPtr] = std::move(entry);
}

int __fastcall hkEdfOpen(void *thisPtr, void *, const char *lpFileName) {
  const int result = oEdfOpen ? oEdfOpen(thisPtr, lpFileName) : 0;
  if (result != 1 || !thisPtr || !lpFileName)
    return result;

  const std::string fileName = LowerBasename(lpFileName);
  const bool isItem = (fileName == "item.edf");
  const bool isNdItem = (fileName == "nditem.edf");
  const bool isItemCombine = (fileName == "itemcombine.edf");
  if (!isItem && !isNdItem && !isItemCombine)
    return result;

  uint8_t *obj = static_cast<uint8_t *>(thisPtr);
  if (SafeRead::IsBad(obj + kEdfSizeOffset, 12))
    return result;

  uint32_t payloadSize = 0;
  void *payloadPtr = nullptr;
  memcpy(&payloadSize, obj + kEdfSizeOffset, sizeof(payloadSize));
  memcpy(&payloadPtr, obj + kEdfBufferOffset, sizeof(payloadPtr));
  if (!payloadPtr || payloadSize == 0 || SafeRead::IsBad(payloadPtr, payloadSize))
    return result;

  const uint8_t *bytes = static_cast<const uint8_t *>(payloadPtr);
  std::vector<uint8_t> bridged;

  if (isItem && Item455Codec::IsItemEdf455(bytes, payloadSize)) {
    std::lock_guard<std::mutex> lock(s_registryMutex);
    if (Item455Codec::ConvertItemEdf455To415(bytes, payloadSize, bridged,
                                            s_registry)) {
      s_itemWas455.store(true, std::memory_order_release);
      s_nativeCloakCount.store(s_registry.nativeCloakCount,
                               std::memory_order_release);
      s_has455Mounts.store(!s_registry.mounts.empty(),
                           std::memory_order_release);
      s_loggedNdShortages = false;
      ResetOobLogFlags();
      SyncAtomicCountsLocked();
      PublishRegistrySnapshotLocked();
      InstallSwappedBuffer(thisPtr, payloadPtr, payloadSize, std::move(bridged));
      LogNdItemShortagesLocked();
    }
  } else if (isNdItem) {
    std::lock_guard<std::mutex> lock(s_registryMutex);
    Item455Codec::NdItemInspection ndInfo{};
    bool wasConverted = false;
    if (Item455Codec::ProcessNdItemEdf(bytes, payloadSize, bridged, s_registry,
                                       ndInfo, wasConverted)) {
      s_loggedNdShortages = false;
      ResetOobLogFlags();
      SyncAtomicCountsLocked();
      PublishRegistrySnapshotLocked();
      if (wasConverted) {
        InstallSwappedBuffer(thisPtr, payloadPtr, payloadSize,
                             std::move(bridged));
      }
      LogNdItemShortagesLocked();
    } else if (s_itemWas455.load(std::memory_order_acquire)) {
      Core::Log("[ItemFormat455Bridge] WARNING: Unrecognized NDItem.edf layout "
                "(size=%u); passed through unmodified.",
                payloadSize);
    }
  } else if (isItemCombine &&
             Item455Codec::IsItemCombineEdf455(bytes, payloadSize)) {
    if (Item455Codec::ConvertItemCombineEdf455To415(bytes, payloadSize,
                                                   bridged)) {
      InstallSwappedBuffer(thisPtr, payloadPtr, payloadSize, std::move(bridged));
    }
  }

  return result;
}

void *__fastcall hkEdfClear(void *thisPtr, void *) {
  if (thisPtr) {
    SwappedEdfBuffer saved;
    bool restored = false;
    {
      std::lock_guard<std::mutex> lock(s_edfMutex);
      auto it = s_swappedBuffers.find(thisPtr);
      if (it != s_swappedBuffers.end()) {
        saved = std::move(it->second);
        s_swappedBuffers.erase(it);
        restored = true;
      }
    }
    if (restored) {
      uint8_t *obj = static_cast<uint8_t *>(thisPtr);
      if (!SafeRead::IsBad(obj + kEdfSizeOffset, 12)) {
        memcpy(obj + kEdfSizeOffset, &saved.originalSize,
               sizeof(saved.originalSize));
        memcpy(obj + kEdfBufferOffset, &saved.originalBuffer,
               sizeof(saved.originalBuffer));
      }
    }
  }
  return oEdfClear ? oEdfClear(thisPtr) : nullptr;
}

void *__fastcall hkGetItemRecord(void *thisPtr, void *, uint32_t tblIdx,
                                 uint32_t itemIdx) {
  if (s_has455Mounts.load(std::memory_order_acquire)) {
    auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
    if (snap) {
      const uint32_t nativeCloaks = snap->nativeCloakCount;
      if (tblIdx == Synaptix::Mount455::kClientCloakTableId &&
          itemIdx >= nativeCloaks) {
        const size_t offset = static_cast<size_t>(itemIdx - nativeCloaks);
        if (offset < snap->mounts.size()) {
          return static_cast<void *>(snap->mounts[offset].proxyCloakRow.data());
        }
        if (!s_loggedRuntimeOob[46].exchange(true)) {
          Core::Log("[ItemFormat455Bridge] WARNING: Mount cloak proxy OOB "
                    "(itemIdx=%u, nativeCloaks=%u, mounts=%zu).",
                    itemIdx, nativeCloaks, snap->mounts.size());
        }
        return nullptr;
      } else if (tblIdx == Synaptix::Mount455::kClientMountTableId) {
        if (itemIdx < snap->mounts.size()) {
          return static_cast<void *>(snap->mounts[itemIdx].proxyCloakRow.data());
        }
        if (!s_loggedRuntimeOob[46].exchange(true)) {
          Core::Log("[ItemFormat455Bridge] WARNING: Mount table OOB "
                    "(itemIdx=%u, mounts=%zu).",
                    itemIdx, snap->mounts.size());
        }
        return nullptr;
      }
    }
  }

  if (s_itemWas455.load(std::memory_order_acquire) && tblIdx < 46) {
    const uint32_t maxRows = s_tableRowCounts[tblIdx].load(std::memory_order_acquire);
    if (maxRows > 0 && itemIdx >= maxRows) {
      if (!s_loggedRuntimeOob[tblIdx].exchange(true)) {
        Core::Log("[ItemFormat455Bridge] WARNING: GetItemRecord OOB "
                  "(table=%u, itemIdx=%u, maxRows=%u).",
                  tblIdx, itemIdx, maxRows);
      }
      return nullptr;
    }
  }

  void *rec = oGetItemRecord ? oGetItemRecord(thisPtr, tblIdx, itemIdx) : nullptr;
  if (rec && s_itemWas455.load(std::memory_order_acquire) && tblIdx < 44 &&
      s_ndLayout.load(std::memory_order_acquire) != 0) {
    const uint32_t ndNames = s_ndNameCounts[tblIdx].load(std::memory_order_acquire);
    if (itemIdx >= ndNames) {
      if (!s_loggedRuntimeOob[tblIdx].exchange(true)) {
        Core::Log("[ItemFormat455Bridge] WARNING: Item name OOB against "
                  "NDItem (table=%u, itemIdx=%u, ndNames=%u); applying fallback.",
                  tblIdx, itemIdx, ndNames);
      }
      PopulateFallbackRecordName(rec, tblIdx, itemIdx);
    }
  }
  return rec;
}

int __fastcall hkGetTableCount(void *thisPtr, void *, uint32_t tblIdx) {
  if (s_has455Mounts.load(std::memory_order_acquire)) {
    const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
    if (snap) {
      if (tblIdx == Synaptix::Mount455::kClientMountTableId) {
        return static_cast<int>(snap->mounts.size());
      }
      if (tblIdx == Synaptix::Mount455::kClientCloakTableId) {
        const int baseCount =
            oGetTableCount ? oGetTableCount(thisPtr, tblIdx) : -1;
        if (baseCount >= 0) {
          return baseCount + static_cast<int>(snap->mounts.size());
        }
        return baseCount;
      }
    }
  }
  return oGetTableCount ? oGetTableCount(thisPtr, tblIdx) : -1;
}

const char *__fastcall hkGetItemDesc(void *thisPtr, void *, uint32_t tblIdx,
                                     int descId) {
  if (s_has455Mounts.load(std::memory_order_acquire) && descId != -1) {
    const uint32_t rawId = static_cast<uint32_t>(descId);
    const bool tagged = (rawId & Synaptix::Mount455::kMountDescTag) != 0;
    if (tagged || tblIdx == Synaptix::Mount455::kClientMountTableId) {
      const uint32_t key = rawId & ~Synaptix::Mount455::kMountDescTag;
      const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
      if (snap) {
        auto it = snap->descByDescId.find(key);
        if (it != snap->descByDescId.end() && !it->second.empty()) {
          return it->second.c_str();
        }
      }
      if (!s_loggedRuntimeOob[46].exchange(true)) {
        Core::Log("[ItemFormat455Bridge] WARNING: Missing Mount description "
                  "(tbl=%u, descKey=%u).",
                  tblIdx, key);
      }
      return "Mount Item";
    }
  }
  return oGetItemDesc ? oGetItemDesc(thisPtr, tblIdx, descId) : nullptr;
}

const char *ResolveMountDesc(const Item455Codec::MountItemRegistryData *snap,
                             size_t mountIdx) {
  if (!snap || mountIdx >= snap->mounts.size())
    return "Mount Item";
  const auto &entry = snap->mounts[mountIdx];
  if (entry.origDescId != -1) {
    auto it = snap->descByDescId.find(static_cast<uint32_t>(entry.origDescId));
    if (it != snap->descByDescId.end() && !it->second.empty()) {
      return it->second.c_str();
    }
  }
  auto itNative = snap->descByNativeIdx.find(entry.nativeIndex);
  if (itNative != snap->descByNativeIdx.end() && !itNative->second.empty()) {
    return itNative->second.c_str();
  }
  if (!entry.fallbackDesc.empty()) {
    return entry.fallbackDesc.c_str();
  }
  return "Mount Item";
}

const char *__fastcall hkGetItemDescByIdx(void *thisPtr, void *, uint32_t tblIdx,
                                          int itemIdx) {
  if (s_has455Mounts.load(std::memory_order_acquire) && itemIdx >= 0) {
    const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
    if (snap) {
      const uint32_t nativeCloaks = snap->nativeCloakCount;
      if (tblIdx == Synaptix::Mount455::kClientCloakTableId &&
          static_cast<uint32_t>(itemIdx) >= nativeCloaks) {
        const size_t offset =
            static_cast<size_t>(static_cast<uint32_t>(itemIdx) - nativeCloaks);
        if (offset < snap->mounts.size()) {
          return ResolveMountDesc(snap, offset);
        }
        if (!s_loggedRuntimeOob[46].exchange(true)) {
          Core::Log("[ItemFormat455Bridge] WARNING: GetItemDescByIdx Mount OOB "
                    "(itemIdx=%d, nativeCloaks=%u, mounts=%zu).",
                    itemIdx, nativeCloaks, snap->mounts.size());
        }
        return nullptr;
      }
      if (tblIdx == Synaptix::Mount455::kClientMountTableId) {
        if (static_cast<size_t>(itemIdx) < snap->mounts.size()) {
          return ResolveMountDesc(snap, static_cast<size_t>(itemIdx));
        }
        if (!s_loggedRuntimeOob[46].exchange(true)) {
          Core::Log("[ItemFormat455Bridge] WARNING: GetItemDescByIdx Mount table "
                    "OOB (itemIdx=%d, mounts=%zu).",
                    itemIdx, snap->mounts.size());
        }
        return nullptr;
      }
    }
  }

  if (itemIdx >= 0 && s_itemWas455.load(std::memory_order_acquire) && tblIdx < 46) {
    const uint32_t maxRows = s_tableRowCounts[tblIdx].load(std::memory_order_acquire);
    if (maxRows > 0 && static_cast<uint32_t>(itemIdx) >= maxRows) {
      if (!s_loggedRuntimeOob[tblIdx].exchange(true)) {
        Core::Log("[ItemFormat455Bridge] WARNING: GetItemDescByIdx OOB "
                  "(table=%u, itemIdx=%d, maxRows=%u).",
                  tblIdx, itemIdx, maxRows);
      }
      return nullptr;
    }
  }
  return oGetItemDescByIdx ? oGetItemDescByIdx(thisPtr, tblIdx, itemIdx)
                           : nullptr;
}

template <typename Fn>
bool InstallHookRva(uintptr_t base, uintptr_t rva, void *detour, Fn &orig,
                    const char *label) {
  LPVOID target = reinterpret_cast<LPVOID>(base + rva);
  const MH_STATUS stCreate =
      MH_CreateHook(target, detour, reinterpret_cast<LPVOID *>(&orig));
  if (stCreate != MH_OK && stCreate != MH_ERROR_ALREADY_CREATED) {
    Core::Log("[ItemFormat455Bridge] Hook %s create failed: %d", label,
              static_cast<int>(stCreate));
    return false;
  }
  const MH_STATUS stEnable = MH_EnableHook(target);
  if (stEnable != MH_OK && stEnable != MH_ERROR_ENABLED) {
    Core::Log("[ItemFormat455Bridge] Hook %s enable failed: %d", label,
              static_cast<int>(stEnable));
    return false;
  }
  return true;
}

} // namespace

void InstallEarly() {
  if (s_installed)
    return;
  const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
  if (!base)
    return;
  s_exeBase = base;

  bool ok = true;
  ok &= InstallHookRva(base, kRvaEdfOpen, reinterpret_cast<void *>(&hkEdfOpen),
                       oEdfOpen, "CEDF::Open");
  ok &= InstallHookRva(base, kRvaEdfClear, reinterpret_cast<void *>(&hkEdfClear),
                       oEdfClear, "CEDF::Clear");
  ok &= InstallHookRva(base, kRvaGetItemRecord,
                       reinterpret_cast<void *>(&hkGetItemRecord),
                       oGetItemRecord, "CItemDataMgr::GetRecord");
  ok &= InstallHookRva(base, kRvaGetTableCount,
                       reinterpret_cast<void *>(&hkGetTableCount),
                       oGetTableCount, "CItemDataMgr::GetTableCount");
  ok &= InstallHookRva(base, kRvaGetItemDesc,
                       reinterpret_cast<void *>(&hkGetItemDesc), oGetItemDesc,
                       "CItemDataMgr::GetDesc");
  ok &= InstallHookRva(base, kRvaGetItemDescByIdx,
                       reinterpret_cast<void *>(&hkGetItemDescByIdx),
                       oGetItemDescByIdx, "CItemDataMgr::GetDescByIndex");
  ok &= InstallHookRva(base, kRvaCloakPrepare,
                       reinterpret_cast<void *>(&hkCloakPrepare), oCloakPrepare,
                       "CloakTooltipPrepare");
  ok &= InstallHookRva(base, kRvaCloakTooltipMain,
                       reinterpret_cast<void *>(&hkCloakTooltipMain),
                       oCloakTooltipMain, "CloakTooltipMain");
  ok &= InstallHookRva(base, kRvaCloakTooltipCmp,
                       reinterpret_cast<void *>(&hkCloakTooltipCmp),
                       oCloakTooltipCmp, "CloakTooltipCmp");
  s_installed = ok;
}

bool Has455Mounts() {
  return s_has455Mounts.load(std::memory_order_acquire);
}

uint32_t NativeCloakCount() {
  return s_nativeCloakCount.load(std::memory_order_acquire);
}

bool IsMountByCodeOrIndex(uint32_t clcode, uint32_t itemIdx) {
  if ((clcode >> 16) == 0xC415u || (clcode >> 24) == 0xDCu)
    return true;
  if (!s_has455Mounts.load(std::memory_order_acquire))
    return false;
  const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
  if (!snap)
    return false;
  for (const auto &entry : snap->mounts) {
    if (entry.clcode == clcode || entry.assignedCloakIndex == itemIdx)
      return true;
  }
  return false;
}

bool TryGetMountByAssignedCloakIndex(uint32_t cloakIdx,
                                     Item455Codec::MountItemEntry &outEntry) {
  if (!s_has455Mounts.load(std::memory_order_acquire))
    return false;
  const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
  if (!snap || cloakIdx < snap->nativeCloakCount)
    return false;
  const size_t idx = static_cast<size_t>(cloakIdx - snap->nativeCloakCount);
  if (idx >= snap->mounts.size())
    return false;
  outEntry = snap->mounts[idx];
  return true;
}

bool TryGetMountByClCode(uint32_t clcode,
                         Item455Codec::MountItemEntry &outEntry) {
  if (!s_has455Mounts.load(std::memory_order_acquire))
    return false;
  const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
  if (!snap)
    return false;
  for (const auto &entry : snap->mounts) {
    if (entry.clcode == clcode) {
      outEntry = entry;
      return true;
    }
  }
  return false;
}

std::vector<Item455Codec::MountItemEntry> CopyAllMounts() {
  if (!s_has455Mounts.load(std::memory_order_acquire))
    return {};
  const auto *snap = s_registrySnapshot.load(std::memory_order_acquire);
  return snap ? snap->mounts : std::vector<Item455Codec::MountItemEntry>{};
}

} // namespace ItemFormat455Bridge
} // namespace Mods
