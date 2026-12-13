#include "TestHarness.h"

#include "DataTestSupport.h"
#include "core/ByteReader.h"
#include "data/RecordArray.h"

#include <vector>

using namespace synaptix;
using namespace synaptix::data;

SYN_TEST(RecordArray, ReadsCountStrideAndRows)
{
    std::vector<std::uint8_t> payload;
    test::Put32(payload, 3);
    test::Put32(payload, 4);
    for (std::uint8_t i = 0; i < 12; ++i)
    {
        payload.push_back(i);
    }
    core::ByteReader reader(payload);
    RecordArrayView view;
    SYN_REQUIRE(ReadRecordArray(reader, view));
    SYN_CHECK_EQ(view.count, 3u);
    SYN_CHECK_EQ(view.stride, 4u);
    SYN_CHECK_EQ(view.bytes.size(), std::size_t(12));
    SYN_CHECK_EQ(int(view.Row(1)[0]), 4);
    SYN_CHECK_EQ(view.Row(2).size(), std::size_t(4));
    SYN_CHECK(view.Row(3).empty());
    SYN_CHECK_EQ(reader.Remaining(), std::size_t(0));
}

SYN_TEST(RecordArray, ZeroCountIsAnEmptyArray)
{
    std::vector<std::uint8_t> payload;
    test::PutRecordArray(payload, 0, 16);
    core::ByteReader reader(payload);
    RecordArrayView view;
    SYN_REQUIRE(ReadRecordArray(reader, view));
    SYN_CHECK_EQ(view.count, 0u);
    SYN_CHECK(view.bytes.empty());
    SYN_CHECK(view.Row(0).empty());
}

SYN_TEST(RecordArray, ZeroStrideHasNoRows)
{
    std::vector<std::uint8_t> payload;
    test::Put32(payload, 5);
    test::Put32(payload, 0);
    core::ByteReader reader(payload);
    RecordArrayView view;
    SYN_REQUIRE(ReadRecordArray(reader, view));
    SYN_CHECK(view.Row(0).empty());
    SYN_CHECK(WalkRecordArrays(payload).blocks.empty());
}

SYN_TEST(RecordArray, HugeCountTimesStrideFailsAndLeavesReaderFailed)
{
    std::vector<std::uint8_t> payload;
    test::Put32(payload, 0xFFFFFFFFu);
    test::Put32(payload, 0xFFFFFFFFu);
    payload.insert(payload.end(), 64, 0);
    core::ByteReader reader(payload);
    RecordArrayView view;
    SYN_CHECK(!ReadRecordArray(reader, view));
    SYN_CHECK(reader.Failed());
    SYN_CHECK_EQ(view.count, 0u);

    std::vector<std::uint8_t> shortHeader = {1, 0, 0};
    core::ByteReader second(shortHeader);
    SYN_CHECK(!ReadRecordArray(second, view));
}

SYN_TEST(RecordArray, WalkEndingExactlyAtPayloadEnd)
{
    std::vector<std::uint8_t> payload;
    test::PutRecordArray(payload, 2, 8);
    test::PutRecordArray(payload, 0, 4);
    test::PutRecordArray(payload, 3, 12);
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    SYN_REQUIRE(walk.blocks.size() == 3);
    SYN_CHECK(walk.consumedExactly);
    SYN_CHECK_EQ(walk.consumedBytes, payload.size());
    SYN_CHECK_EQ(walk.blocks[2].count, 3u);
}

SYN_TEST(RecordArray, WalkStopsAtGarbage)
{
    std::vector<std::uint8_t> payload;
    test::PutRecordArray(payload, 2, 8);
    const std::size_t good = payload.size();
    test::Put32(payload, 1000);
    test::Put32(payload, 1000);
    payload.insert(payload.end(), 5, 7);
    const RecordArrayWalk walk = WalkRecordArrays(payload);
    SYN_CHECK_EQ(walk.blocks.size(), std::size_t(1));
    SYN_CHECK(!walk.consumedExactly);
    SYN_CHECK_EQ(walk.consumedBytes, good);
}

SYN_TEST(RecordArray, EmptyPayloadWalksToNothing)
{
    const RecordArrayWalk walk = WalkRecordArrays({});
    SYN_CHECK(walk.blocks.empty());
    SYN_CHECK(!walk.consumedExactly);
}
