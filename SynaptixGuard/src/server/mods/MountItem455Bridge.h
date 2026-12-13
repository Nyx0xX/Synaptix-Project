#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Mods {
namespace MountItem455Bridge {

constexpr size_t kServerCloakRecordSize = 544;

// Installs early hooks on ZoneServer item table loading (GetItemTableCode,
// WriteTableData, SetGlobalDataName) before CMainThread::Init runs DataFileInit.
void InstallEarly();

// Pure synthesis helpers (reused by unit tests).
void BuildServerCloak544FromMount204(
    const uint8_t src[204], uint32_t assignedServerIndex,
    const char *overrideName,
    std::array<uint8_t, kServerCloakRecordSize> &outCloak);

// Parses MountItem.dat (544-byte _CloakItem_fld server table format) into
// synthesized 544-byte records starting at baseCloakCount.
bool LoadMountRecordsFromServerDat(
    const char *datPath, const char *strDatPath, uint32_t baseCloakCount,
    std::vector<std::array<uint8_t, kServerCloakRecordSize>> &outRecords);

// Extracts 204-byte MountItem (table 46) records from a decrypted 4.55 Item.edf
// payload (+ optional NDItem.edf stream) into 544-byte _CloakItem_fld records.
bool ExtractMountRecordsFromItemEdf(
    const uint8_t *itemEdfPayload, size_t itemEdfSize,
    const uint8_t *ndItemEdfPayload, size_t ndItemEdfSize,
    uint32_t baseCloakCount,
    std::vector<std::array<uint8_t, kServerCloakRecordSize>> &outRecords);

} // namespace MountItem455Bridge
} // namespace Mods
