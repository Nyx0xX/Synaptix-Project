#pragma once

#include "core/Result.h"
#include "data/RecordArray.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// Readers for the locale text files with custom layouts. Every parser takes the DECODED payload, requires exact
// consumption, and returns views into the payload (which must outlive the result).
namespace synaptix::data
{
// NDStore.edf (RF_Online_415.bin.c:385440-385452): [u32 count] count x {u32 index (ignored), char label[64],
// char name[64], u32 length, char[length]}. Native requires count == Store.edf rows.
struct StoreText
{
    std::uint32_t index = 0;
    std::string_view label;
    std::string_view name;
    std::string_view text;
};
[[nodiscard]] core::Result<std::vector<StoreText>> ParseStoreTexts(std::span<const std::uint8_t> payload);

// NDQuest.edf (:389379-389388, sub_5E2020 :389400): [u32 nameCount][u32 ignored] nameCount x char[32]; one record
// array (stride >= 12); then per row, in order, u32 at row+8 bytes of text. Native requires nameCount == rows of
// Quest.edf record array 8.
struct QuestTexts
{
    std::vector<std::string_view> itemNames;
    RecordArrayView entries;
    std::vector<std::string_view> entryTexts;
};
[[nodiscard]] core::Result<QuestTexts> ParseQuestTexts(std::span<const std::uint8_t> payload);

// NDEventShip.edf (:386016-386053): 3 x {u32 count, u32 ignored, count x char[64]}; one record array; u32 n
// (native fails on 0); n x {u32 length (native fails on 0), char[length], u32 value}.
struct EventShipText
{
    std::string_view text;
    std::uint32_t value = 0;
};
struct EventShipTexts
{
    std::array<std::vector<std::string_view>, 3> names;
    RecordArrayView table;
    std::vector<EventShipText> texts;
};
[[nodiscard]] core::Result<EventShipTexts> ParseEventShipTexts(std::span<const std::uint8_t> payload);

// NDMsgMonster.edf (:388441-388449): one record array (stride >= 88); per row, for j < u32 at row+84 (<= 10),
// u32 at row+4+4j bytes of text.
inline constexpr std::size_t kMonsterMessageSlots = 10;
struct MonsterMessages
{
    RecordArrayView rows;
    std::vector<std::vector<std::string_view>> messages; // per row
};
[[nodiscard]] core::Result<MonsterMessages> ParseMonsterMessages(std::span<const std::uint8_t> payload);

// UIHelp.edf (locale folder). Node format from RF_Online_415.bin.c:215060-215063 + sub_497B00 :215094:
// {u32 @0, u32 @12, u32 @16, u8 count, count x {12 bytes, u16 length, char[length]}}. Slots [u32 n][n nodes]
// repeat until the payload ends. The 4.15 reader loops over 114 slots; the shipped file holds 55 (measured,
// evidence/GM-2/data2/uihelp_models.txt), so no slot count is required.
struct UiHelpEntry
{
    std::span<const std::uint8_t> header; // 12 bytes
    std::string_view text;
};
struct UiHelpNode
{
    std::array<std::uint32_t, 3> values{};
    std::vector<UiHelpEntry> entries;
};
struct UiHelp
{
    std::vector<std::vector<UiHelpNode>> slots;
};
[[nodiscard]] core::Result<UiHelp> ParseUiHelp(std::span<const std::uint8_t> payload);
} // namespace synaptix::data
