#include "TestHarness.h"

#include "DataTestSupport.h"
#include "data/ItemTableMap.gen.h"
#include "data/ItemTables.h"

#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
void AppendSection(std::vector<std::uint8_t>& payload, std::uint16_t code, const std::vector<std::uint8_t>& body,
                   std::uint32_t declaredOffset = 0xFFFFFFFFu)
{
    test::Put16(payload, code);
    test::Put32(payload, static_cast<std::uint32_t>(body.size()));
    test::Put32(payload, declaredOffset == 0xFFFFFFFFu ? static_cast<std::uint32_t>(payload.size() - 6) : declaredOffset);
    payload.insert(payload.end(), body.begin(), body.end());
}

std::vector<std::uint8_t> TableBody(std::uint32_t count, std::uint32_t stride, std::uint8_t fill)
{
    std::vector<std::uint8_t> body;
    test::PutRecordArray(body, count, stride, fill);
    return body;
}

std::vector<std::uint8_t> MetadataBody()
{
    std::vector<std::uint8_t> body;
    for (std::uint32_t i = 0; i < kItemTableCount * 2; ++i)
    {
        test::Put32(body, 1000 + i);
    }
    return body;
}

std::vector<std::uint8_t> BuildValid(std::uint32_t skipTable = 0xFFFFFFFFu, bool withMetadata = true)
{
    std::vector<std::uint8_t> payload;
    for (std::uint32_t i = 0; i < kItemTableCount; ++i)
    {
        if (i != skipTable)
        {
            AppendSection(payload, static_cast<std::uint16_t>(kItemFirstCode + i), TableBody(i + 1, 4 + i, std::uint8_t(i)));
        }
    }
    if (withMetadata)
    {
        AppendSection(payload, kItemMetadataCode, MetadataBody());
    }
    return payload;
}
} // namespace

SYN_TEST(ItemTables, ParsesValidSyntheticFile)
{
    const std::vector<std::uint8_t> payload = BuildValid();
    const auto parsed = ItemTables::Parse(payload);
    SYN_REQUIRE(parsed);
    const ItemTables& tables = parsed.Value();
    SYN_CHECK_EQ(tables.TableCount(), 46u);
    SYN_CHECK(!tables.UsedSequentialFallback());
    SYN_CHECK(tables.HasMetadata());
    SYN_CHECK_EQ(tables.ConsumedBytes(), payload.size());
    for (std::uint32_t i = 0; i < kItemTableCount; ++i)
    {
        SYN_REQUIRE(tables.HasTable(i));
        SYN_CHECK_EQ(tables.Table(i).count, i + 1);
        SYN_CHECK_EQ(tables.Table(i).stride, 4 + i);
        SYN_CHECK_EQ(tables.Table(i).bytes.size(), std::size_t(i + 1) * (4 + i));
        SYN_CHECK_EQ(int(tables.Row(i, i)[0]), int(i));
        SYN_CHECK(tables.Row(i, i + 1).empty());
    }
    SYN_CHECK_EQ(tables.MetadataStart(0), 1000u);
    SYN_CHECK_EQ(tables.MetadataCount(0), 1046u);
    SYN_CHECK(tables.Table(46).bytes.empty());
}

SYN_TEST(ItemTables, MissingTableIsAbsentNotAnError)
{
    const std::vector<std::uint8_t> payload = BuildValid(7);
    const auto parsed = ItemTables::Parse(payload);
    SYN_REQUIRE(parsed);
    SYN_CHECK(!parsed.Value().HasTable(7));
    SYN_CHECK(parsed.Value().Table(7).bytes.empty());
    SYN_CHECK(parsed.Value().Row(7, 0).empty());
    SYN_CHECK(parsed.Value().HasTable(8));
}

SYN_TEST(ItemTables, DuplicateCodeIsRejected)
{
    std::vector<std::uint8_t> payload = BuildValid();
    AppendSection(payload, kItemFirstCode + 3, TableBody(1, 4, 0));
    const auto parsed = ItemTables::Parse(payload);
    SYN_REQUIRE(!parsed);
    SYN_CHECK(parsed.GetError().message.find("twice") != std::string::npos);
}

SYN_TEST(ItemTables, MissingMetadataIsRejected)
{
    const auto parsed = ItemTables::Parse(BuildValid(0xFFFFFFFFu, false));
    SYN_REQUIRE(!parsed);
    SYN_CHECK(parsed.GetError().message.find("metadata") != std::string::npos);
}

SYN_TEST(ItemTables, WrongMetadataLengthIsRejected)
{
    std::vector<std::uint8_t> payload;
    AppendSection(payload, kItemFirstCode, TableBody(1, 4, 0));
    AppendSection(payload, kItemMetadataCode, std::vector<std::uint8_t>(100, 0));
    SYN_CHECK(!ItemTables::Parse(payload));
}

SYN_TEST(ItemTables, OffsetOutOfRangeIsRejected)
{
    std::vector<std::uint8_t> payload;
    AppendSection(payload, kItemFirstCode, TableBody(1, 4, 0));
    AppendSection(payload, kItemFirstCode + 1, TableBody(1, 4, 0), 9999);
    SYN_CHECK(!ItemTables::Parse(payload));
}

SYN_TEST(ItemTables, SectionOverlappingTheEndIsRejected)
{
    std::vector<std::uint8_t> payload = BuildValid();
    payload.resize(payload.size() - 5);
    SYN_CHECK(!ItemTables::Parse(payload));

    std::vector<std::uint8_t> huge;
    test::Put16(huge, kItemFirstCode);
    test::Put32(huge, 0xFFFFFFF0u);
    test::Put32(huge, 0);
    huge.insert(huge.end(), 32, 0);
    SYN_CHECK(!ItemTables::Parse(huge));
}

SYN_TEST(ItemTables, TruncatedHeaderIsRejected)
{
    std::vector<std::uint8_t> payload;
    AppendSection(payload, kItemFirstCode, TableBody(1, 4, 0));
    payload.insert(payload.end(), 4, 0);
    SYN_CHECK(!ItemTables::Parse(payload));
}

SYN_TEST(ItemTables, CountTimesStrideMustMatchSectionLength)
{
    std::vector<std::uint8_t> payload;
    std::vector<std::uint8_t> body = TableBody(3, 4, 1);
    body.push_back(0);
    AppendSection(payload, kItemFirstCode, body);
    AppendSection(payload, kItemMetadataCode, MetadataBody());
    SYN_CHECK(!ItemTables::Parse(payload));

    std::vector<std::uint8_t> shortBody = TableBody(3, 4, 1);
    shortBody.pop_back();
    std::vector<std::uint8_t> second;
    AppendSection(second, kItemFirstCode, shortBody);
    AppendSection(second, kItemMetadataCode, MetadataBody());
    SYN_CHECK(!ItemTables::Parse(second));
}

SYN_TEST(ItemTables, UnknownSectionsAreSkippedAndCounted)
{
    std::vector<std::uint8_t> payload = BuildValid();
    AppendSection(payload, 0xF1FF, std::vector<std::uint8_t>(12, 0));
    const auto parsed = ItemTables::Parse(payload);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().UnknownSectionCount(), std::size_t(1));
}

SYN_TEST(ItemTables, SequentialFallbackWhenNoCodedHeader)
{
    std::vector<std::uint8_t> payload;
    for (std::uint32_t i = 0; i < kItemTableCount; ++i)
    {
        test::PutRecordArray(payload, i + 2, 8, std::uint8_t(i));
    }
    const auto parsed = ItemTables::Parse(payload);
    SYN_REQUIRE(parsed);
    SYN_CHECK(parsed.Value().UsedSequentialFallback());
    SYN_CHECK_EQ(parsed.Value().Table(45).count, 47u);

    std::vector<std::uint8_t> fewer;
    for (std::uint32_t i = 0; i < 10; ++i)
    {
        test::PutRecordArray(fewer, 2, 8);
    }
    SYN_CHECK(!ItemTables::Parse(fewer));
    SYN_CHECK(!ItemTables::Parse({}));
}

SYN_TEST(ItemTables, ServerToClientTableMapIsConsistent)
{
    SYN_CHECK_EQ(int(ClientTableFor(0)), 1);
    SYN_CHECK_EQ(int(ClientTableFor(14)), 0);
    SYN_CHECK_EQ(int(ClientTableFor(200)), int(kNoClientTable));
    for (std::uint32_t code = 0; code < sizeof(kServerToClientTable); ++code)
    {
        SYN_CHECK(kServerToClientTable[code] < kItemTableCount);
    }
}
