#include "TestHarness.h"

#include "core/ByteReader.h"

#include <array>
#include <cstdint>
#include <limits>
#include <string_view>

using synaptix::core::ByteReader;
using synaptix::core::CheckedAdd;
using synaptix::core::CheckedMul;

namespace
{
constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
}

SYN_TEST(ByteReader, SequentialTypedReads)
{
    const std::array<std::uint8_t, 14> data = {0x01, 0x34, 0x12, 0x78, 0x56, 0x34, 0x12,
                                               0x00, 0x00, 0x80, 0x3F, 0xAA, 0xBB, 0xCC};
    ByteReader reader(data);
    SYN_CHECK_EQ(reader.Size(), std::size_t(14));
    std::uint8_t a = 0;
    std::uint16_t b = 0;
    std::uint32_t c = 0;
    float d = 0.0f;
    SYN_CHECK(reader.Read(a));
    SYN_CHECK(reader.Read(b));
    SYN_CHECK(reader.Read(c));
    SYN_CHECK(reader.Read(d));
    SYN_CHECK_EQ(int(a), 1);
    SYN_CHECK_EQ(int(b), 0x1234);
    SYN_CHECK_EQ(c, 0x12345678u);
    SYN_CHECK_EQ(d, 1.0f);
    SYN_CHECK_EQ(reader.Position(), std::size_t(11));
    SYN_CHECK_EQ(reader.Remaining(), std::size_t(3));
    SYN_CHECK(!reader.Failed());
}

SYN_TEST(ByteReader, ReadPastEndIsSticky)
{
    const std::array<std::uint8_t, 3> data = {1, 2, 3};
    ByteReader reader(data);
    std::uint32_t value = 99;
    SYN_CHECK(!reader.Read(value));
    SYN_CHECK_EQ(value, 0u);
    SYN_CHECK(reader.Failed());
    SYN_CHECK_EQ(reader.Position(), std::size_t(0));

    std::uint8_t small = 55;
    SYN_CHECK(!reader.Read(small));
    SYN_CHECK_EQ(int(small), 0);
    SYN_CHECK_EQ(reader.ReadOr<std::uint8_t>(std::uint8_t(7)), std::uint8_t(7));
    SYN_CHECK(reader.ReadBytes(1).empty());
    SYN_CHECK(!reader.Skip(0));
    SYN_CHECK(!reader.Seek(0));
    SYN_CHECK(reader.Failed());
}

SYN_TEST(ByteReader, ReadOrReturnsValueWhenAvailable)
{
    const std::array<std::uint8_t, 2> data = {0x02, 0x01};
    ByteReader reader(data);
    SYN_CHECK_EQ(reader.ReadOr<std::uint16_t>(std::uint16_t(9)), std::uint16_t(0x0102));
    SYN_CHECK(!reader.Failed());
    SYN_CHECK_EQ(reader.ReadOr<std::uint16_t>(std::uint16_t(9)), std::uint16_t(9));
    SYN_CHECK(reader.Failed());
}

SYN_TEST(ByteReader, SeekAndSkipBounds)
{
    const std::array<std::uint8_t, 4> data = {1, 2, 3, 4};
    ByteReader reader(data);
    SYN_CHECK(reader.Seek(4));
    SYN_CHECK_EQ(reader.Remaining(), std::size_t(0));
    SYN_CHECK(reader.Seek(1));
    SYN_CHECK(reader.Skip(3));
    SYN_CHECK(!reader.Failed());
    SYN_CHECK(!reader.Skip(1));
    SYN_CHECK(reader.Failed());

    ByteReader other(data);
    SYN_CHECK(!other.Seek(5));
    SYN_CHECK(other.Failed());

    ByteReader huge(data);
    SYN_CHECK(!huge.Skip(kMax));
    SYN_CHECK(huge.Failed());
}

SYN_TEST(ByteReader, ArrayBytesOverflowFailsWithoutReading)
{
    const std::array<std::uint8_t, 16> data{};
    ByteReader reader(data);
    SYN_CHECK(reader.ReadArrayBytes(kMax, 16).empty());
    SYN_CHECK(reader.Failed());
    SYN_CHECK_EQ(reader.Position(), std::size_t(0));

    ByteReader ok(data);
    SYN_CHECK_EQ(ok.ReadArrayBytes(4, 4).size(), std::size_t(16));
    SYN_CHECK(!ok.Failed());

    ByteReader tooBig(data);
    SYN_CHECK(tooBig.ReadArrayBytes(5, 4).empty());
    SYN_CHECK(tooBig.Failed());
}

SYN_TEST(ByteReader, FixedStrings)
{
    const std::array<std::uint8_t, 8> withNul = {'a', 'b', 'c', 0, 'x', 'y', 'z', 0};
    ByteReader reader(withNul);
    SYN_CHECK_EQ(reader.ReadFixedString(8), std::string_view("abc"));
    SYN_CHECK(!reader.Failed());

    const std::array<std::uint8_t, 4> noNul = {'w', 'x', 'y', 'z'};
    ByteReader second(noNul);
    SYN_CHECK_EQ(second.ReadFixedString(4), std::string_view("wxyz"));

    ByteReader third(noNul);
    SYN_CHECK(third.ReadFixedString(5).empty());
    SYN_CHECK(third.Failed());

    ByteReader fourth(noNul);
    SYN_CHECK(fourth.ReadFixedString(0).empty());
    SYN_CHECK(!fourth.Failed());
}

SYN_TEST(ByteReader, UnalignedReadGivesCorrectValue)
{
    const std::array<std::uint8_t, 9> data = {0xFF, 0x78, 0x56, 0x34, 0x12, 0xEF, 0xCD, 0xAB, 0x90};
    ByteReader reader(data);
    SYN_CHECK(reader.Skip(1));
    SYN_CHECK_EQ(reader.ReadOr<std::uint32_t>(), 0x12345678u);
    SYN_CHECK_EQ(reader.ReadOr<std::uint32_t>(), 0x90ABCDEFu);
    SYN_CHECK(!reader.Failed());
}

SYN_TEST(ByteReader, CheckedArithmetic)
{
    std::size_t out = 123;
    SYN_CHECK(CheckedMul(0, kMax, out));
    SYN_CHECK_EQ(out, std::size_t(0));
    SYN_CHECK(CheckedMul(6, 7, out));
    SYN_CHECK_EQ(out, std::size_t(42));
    SYN_CHECK(!CheckedMul(kMax, 2, out));
    SYN_CHECK(!CheckedMul(kMax / 2 + 1, 2, out));
    SYN_CHECK(CheckedMul(kMax / 2, 2, out));

    SYN_CHECK(CheckedAdd(1, 2, out));
    SYN_CHECK_EQ(out, std::size_t(3));
    SYN_CHECK(CheckedAdd(kMax, 0, out));
    SYN_CHECK(!CheckedAdd(kMax, 1, out));
    SYN_CHECK(!CheckedAdd(1, kMax, out));
}
