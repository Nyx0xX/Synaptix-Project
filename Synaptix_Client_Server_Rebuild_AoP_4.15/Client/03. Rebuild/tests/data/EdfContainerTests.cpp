#include "TestHarness.h"

#include "DataTestSupport.h"
#include "data/EdfContainer.h"
#include "data/RecordArray.h"

#include <algorithm>
#include <fstream>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

SYN_TEST(EdfContainer, RoundTripForVariousSizesAndKeys)
{
    for (const std::uint32_t keySeed : {1u, 2u})
    {
        const auto key = test::MakeKey(keySeed);
        for (const std::size_t size : {std::size_t(0), std::size_t(1), std::size_t(255), std::size_t(256),
                                       std::size_t(257), std::size_t(4096)})
        {
            const std::vector<std::uint8_t> payload = test::MakePayload(size);
            const std::vector<std::uint8_t> file = EncodeEdf(payload, key, test::MakeMagic());
            SYN_CHECK_EQ(file.size(), kEdfMagicSize + 4 + size + kEdfKeySize);
            const auto decoded = DecodeEdf(file);
            SYN_REQUIRE(decoded);
            SYN_CHECK(decoded.Value().payload == payload);
            SYN_CHECK(decoded.Value().magic == test::MakeMagic());
            SYN_CHECK_EQ(decoded.Value().trailingBytes, std::size_t(0));
        }
    }
}

SYN_TEST(EdfContainer, DifferentKeysGiveDifferentCiphertext)
{
    const std::vector<std::uint8_t> payload = test::MakePayload(300);
    const auto a = EncodeEdf(payload, test::MakeKey(1), test::MakeMagic());
    const auto b = EncodeEdf(payload, test::MakeKey(2), test::MakeMagic());
    SYN_CHECK(a != b);
    SYN_CHECK(!std::equal(payload.begin(), payload.end(), a.begin() + kEdfMagicSize + 4));
}

SYN_TEST(EdfContainer, EveryTruncationFails)
{
    const std::vector<std::uint8_t> file = EncodeEdf(test::MakePayload(20), test::MakeKey(3), test::MakeMagic());
    int accepted = 0;
    for (std::size_t length = 0; length < file.size(); ++length)
    {
        if (DecodeEdf(std::span<const std::uint8_t>(file.data(), length)).Ok())
        {
            ++accepted;
        }
    }
    SYN_CHECK_EQ(accepted, 0);
    SYN_CHECK(DecodeEdf(file).Ok());
}

SYN_TEST(EdfContainer, DeclaredLengthLargerThanAvailable)
{
    std::vector<std::uint8_t> file = EncodeEdf(test::MakePayload(20), test::MakeKey(3), test::MakeMagic());
    file[kEdfMagicSize] = 21;
    const auto decoded = DecodeEdf(file);
    SYN_REQUIRE(!decoded);
    file[kEdfMagicSize] = 0xFF;
    file[kEdfMagicSize + 3] = 0xFF;
    SYN_CHECK(!DecodeEdf(file));
}

SYN_TEST(EdfContainer, TrailingBytesAreCountedNotAnError)
{
    std::vector<std::uint8_t> file = EncodeEdf(test::MakePayload(50), test::MakeKey(4), test::MakeMagic());
    file.insert(file.end(), 7, 0x55);
    const auto decoded = DecodeEdf(file);
    SYN_REQUIRE(decoded);
    SYN_CHECK_EQ(decoded.Value().trailingBytes, std::size_t(7));
    SYN_CHECK_EQ(decoded.Value().payload.size(), std::size_t(50));
}

SYN_TEST(EdfContainer, MissingFileIsAnError)
{
    SYN_CHECK(!LoadEdf(ctx.TempDir() / "nope.edf"));
}

SYN_TEST(EdfContainer, LoadEdfReadsFromDisk)
{
    const std::vector<std::uint8_t> payload = test::MakePayload(1000);
    const auto file = EncodeEdf(payload, test::MakeKey(5), test::MakeMagic());
    const std::filesystem::path path = ctx.TempDir() / "sample.edf";
    {
        std::ofstream stream(path, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    }
    const auto loaded = LoadEdf(path);
    SYN_REQUIRE(loaded);
    SYN_CHECK(loaded.Value().payload == payload);
}
