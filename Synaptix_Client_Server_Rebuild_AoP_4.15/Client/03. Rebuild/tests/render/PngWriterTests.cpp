#include "TestHarness.h"

#include "render/PngWriter.h"

#include "core/File.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using synaptix::render::EncodePng;
using synaptix::render::WritePng;

namespace
{
std::uint32_t ReferenceCrc(const std::uint8_t* data, std::size_t size)
{
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
        {
            crc = (crc & 1u) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
        }
    }
    return ~crc;
}

std::uint32_t ReferenceAdler(const std::vector<std::uint8_t>& data)
{
    std::uint64_t a = 1;
    std::uint64_t b = 0;
    for (const std::uint8_t byte : data)
    {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    return static_cast<std::uint32_t>((b << 16) | a);
}

std::uint32_t ReadBigEndian(const std::uint8_t* p)
{
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | p[3];
}

struct Chunk
{
    std::string type;
    std::vector<std::uint8_t> data;
    bool crcOk = false;
};

std::vector<Chunk> ParseChunks(const std::vector<std::uint8_t>& png)
{
    std::vector<Chunk> chunks;
    std::size_t offset = 8;
    while (offset + 12 <= png.size())
    {
        const std::uint32_t length = ReadBigEndian(&png[offset]);
        if (offset + 12 + length > png.size())
        {
            break;
        }
        Chunk chunk;
        chunk.type.assign(reinterpret_cast<const char*>(&png[offset + 4]), 4);
        chunk.data.assign(png.begin() + static_cast<std::ptrdiff_t>(offset + 8),
                          png.begin() + static_cast<std::ptrdiff_t>(offset + 8 + length));
        chunk.crcOk = ReadBigEndian(&png[offset + 8 + length]) == ReferenceCrc(&png[offset + 4], 4 + length);
        chunks.push_back(std::move(chunk));
        offset += 12 + length;
    }
    return chunks;
}

std::vector<std::uint8_t> InflateStored(const std::vector<std::uint8_t>& zlib, bool& ok, std::uint32_t& adler)
{
    std::vector<std::uint8_t> raw;
    ok = zlib.size() >= 6 && zlib[0] == 0x78 && ((zlib[0] * 256 + zlib[1]) % 31) == 0;
    std::size_t offset = 2;
    bool last = false;
    while (ok && !last)
    {
        if (offset + 5 > zlib.size())
        {
            ok = false;
            break;
        }
        last = (zlib[offset] & 1) != 0;
        ok = ok && (zlib[offset] & 6) == 0;
        const std::size_t length = zlib[offset + 1] | (zlib[offset + 2] << 8);
        const std::size_t complement = zlib[offset + 3] | (zlib[offset + 4] << 8);
        ok = ok && (length ^ 0xFFFF) == complement && offset + 5 + length <= zlib.size();
        if (!ok)
        {
            break;
        }
        raw.insert(raw.end(), zlib.begin() + static_cast<std::ptrdiff_t>(offset + 5),
                   zlib.begin() + static_cast<std::ptrdiff_t>(offset + 5 + length));
        offset += 5 + length;
    }
    ok = ok && offset + 4 == zlib.size();
    adler = ok ? ReadBigEndian(&zlib[offset]) : 0;
    return raw;
}
} // namespace

SYN_TEST(PngWriter, ThreeByTwoImageIsValid)
{
    const std::vector<std::uint8_t> pixels = {255, 0,   0,   255, 0,   255, 0,   255, 0,   0,   255, 255,
                                              10,  20,  30,  40,  50,  60,  70,  80,  90,  100, 110, 120};
    const auto encoded = EncodePng(3, 2, pixels);
    SYN_REQUIRE(encoded);
    const std::vector<std::uint8_t>& png = encoded.Value();
    const std::array<std::uint8_t, 8> signature = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    SYN_REQUIRE(png.size() > 8);
    SYN_CHECK(std::equal(signature.begin(), signature.end(), png.begin()));

    const std::vector<Chunk> chunks = ParseChunks(png);
    SYN_REQUIRE(chunks.size() == 3);
    SYN_CHECK_EQ(chunks[0].type, std::string("IHDR"));
    SYN_CHECK_EQ(chunks[1].type, std::string("IDAT"));
    SYN_CHECK_EQ(chunks[2].type, std::string("IEND"));
    for (const Chunk& chunk : chunks)
    {
        SYN_CHECK(chunk.crcOk);
    }
    SYN_CHECK(chunks[2].data.empty());

    SYN_REQUIRE(chunks[0].data.size() == 13);
    SYN_CHECK_EQ(ReadBigEndian(&chunks[0].data[0]), 3u);
    SYN_CHECK_EQ(ReadBigEndian(&chunks[0].data[4]), 2u);
    SYN_CHECK_EQ(int(chunks[0].data[8]), 8);
    SYN_CHECK_EQ(int(chunks[0].data[9]), 6);
    SYN_CHECK_EQ(int(chunks[0].data[10]), 0);
    SYN_CHECK_EQ(int(chunks[0].data[11]), 0);
    SYN_CHECK_EQ(int(chunks[0].data[12]), 0);

    bool zlibOk = false;
    std::uint32_t adler = 0;
    const std::vector<std::uint8_t> raw = InflateStored(chunks[1].data, zlibOk, adler);
    SYN_CHECK(zlibOk);
    SYN_REQUIRE(raw.size() == 2 * (1 + 3 * 4));
    SYN_CHECK_EQ(adler, ReferenceAdler(raw));
    for (std::size_t row = 0; row < 2; ++row)
    {
        SYN_CHECK_EQ(int(raw[row * 13]), 0);
        SYN_CHECK(std::equal(raw.begin() + static_cast<std::ptrdiff_t>(row * 13 + 1),
                             raw.begin() + static_cast<std::ptrdiff_t>(row * 13 + 13),
                             pixels.begin() + static_cast<std::ptrdiff_t>(row * 12)));
    }
}

SYN_TEST(PngWriter, KnownChecksums)
{
    const std::array<std::uint8_t, 4> iend = {'I', 'E', 'N', 'D'};
    SYN_CHECK_EQ(synaptix::render::Crc32(iend), 0xAE426082u);
    const std::string text = "Wikipedia";
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    SYN_CHECK_EQ(synaptix::render::Adler32(bytes), 0x11E60398u);
    SYN_CHECK_EQ(synaptix::render::Adler32({}), 1u);
}

SYN_TEST(PngWriter, LargeImageSplitsIntoStoredBlocks)
{
    constexpr std::uint32_t kWidth = 200;
    constexpr std::uint32_t kHeight = 200;
    std::vector<std::uint8_t> pixels(std::size_t(kWidth) * kHeight * 4);
    for (std::size_t i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<std::uint8_t>(i * 7);
    }
    const auto encoded = EncodePng(kWidth, kHeight, pixels);
    SYN_REQUIRE(encoded);
    const std::vector<Chunk> chunks = ParseChunks(encoded.Value());
    SYN_REQUIRE(chunks.size() == 3);
    for (const Chunk& chunk : chunks)
    {
        SYN_CHECK(chunk.crcOk);
    }
    bool zlibOk = false;
    std::uint32_t adler = 0;
    const std::vector<std::uint8_t> raw = InflateStored(chunks[1].data, zlibOk, adler);
    SYN_CHECK(zlibOk);
    SYN_REQUIRE(raw.size() == std::size_t(kHeight) * (1 + kWidth * 4));
    SYN_CHECK(raw.size() > 65535);
    SYN_CHECK_EQ(adler, ReferenceAdler(raw));
}

SYN_TEST(PngWriter, RejectsBadInput)
{
    const std::vector<std::uint8_t> pixels(16);
    SYN_CHECK(!EncodePng(0, 2, pixels));
    SYN_CHECK(!EncodePng(2, 0, pixels));
    SYN_CHECK(!EncodePng(3, 2, pixels));
    SYN_CHECK(EncodePng(2, 2, pixels).Ok());
}

SYN_TEST(PngWriter, WritesFileToDisk)
{
    const std::vector<std::uint8_t> pixels(2 * 2 * 4, 200);
    const std::filesystem::path path = ctx.TempDir() / "sub" / "image.png";
    SYN_REQUIRE(WritePng(path, 2, 2, pixels).Ok());
    const auto bytes = synaptix::core::ReadFile(path);
    SYN_REQUIRE(bytes);
    const auto encoded = EncodePng(2, 2, pixels);
    SYN_REQUIRE(encoded);
    SYN_CHECK(bytes.Value() == encoded.Value());
}
