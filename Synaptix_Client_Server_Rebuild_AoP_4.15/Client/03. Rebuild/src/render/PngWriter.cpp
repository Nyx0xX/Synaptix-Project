#include "render/PngWriter.h"

#include "core/Text.h"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>

namespace synaptix::render
{
namespace
{
constexpr std::uint32_t kStoredBlockMax = 65535;

const std::array<std::uint32_t, 256>& CrcTable()
{
    static const std::array<std::uint32_t, 256> table = []
    {
        std::array<std::uint32_t, 256> result{};
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit)
            {
                value = (value & 1u) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            }
            result[i] = value;
        }
        return result;
    }();
    return table;
}

std::uint32_t CrcUpdate(std::uint32_t crc, std::span<const std::uint8_t> data) noexcept
{
    const auto& table = CrcTable();
    for (const std::uint8_t byte : data)
    {
        crc = table[(crc ^ byte) & 0xFFu] ^ (crc >> 8);
    }
    return crc;
}

void PutBigEndian32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>(value >> 24));
    out.push_back(static_cast<std::uint8_t>(value >> 16));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

void PutChunk(std::vector<std::uint8_t>& out, const char (&type)[5], std::span<const std::uint8_t> payload)
{
    PutBigEndian32(out, static_cast<std::uint32_t>(payload.size()));
    const std::size_t typeStart = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    const std::span<const std::uint8_t> crcInput(out.data() + typeStart, out.size() - typeStart);
    PutBigEndian32(out, Crc32(crcInput));
}
} // namespace

std::uint32_t Crc32(std::span<const std::uint8_t> data) noexcept
{
    return CrcUpdate(0xFFFFFFFFu, data) ^ 0xFFFFFFFFu;
}

std::uint32_t Adler32(std::span<const std::uint8_t> data) noexcept
{
    constexpr std::uint32_t kModulus = 65521;
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t byte : data)
    {
        a = (a + byte) % kModulus;
        b = (b + a) % kModulus;
    }
    return (b << 16) | a;
}

core::Result<std::vector<std::uint8_t>> EncodePng(std::uint32_t width, std::uint32_t height,
                                                  std::span<const std::uint8_t> rgba)
{
    if (width == 0 || height == 0)
    {
        return core::MakeError("PNG dimensions must be non-zero");
    }
    const std::uint64_t rowBytes = static_cast<std::uint64_t>(width) * 4;
    const std::uint64_t pixelBytes = rowBytes * height;
    const std::uint64_t rawBytes = (rowBytes + 1) * height;
    if (rawBytes > 0x7FFFFFFFull || rgba.size() != pixelBytes)
    {
        return core::MakeError(std::format("PNG pixel buffer has {} bytes, expected {} for {}x{} RGBA", rgba.size(),
                                           pixelBytes, width, height));
    }

    std::vector<std::uint8_t> raw;
    raw.reserve(static_cast<std::size_t>(rawBytes));
    for (std::uint32_t y = 0; y < height; ++y)
    {
        raw.push_back(0);
        const std::uint8_t* row = rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(rowBytes);
        raw.insert(raw.end(), row, row + rowBytes);
    }

    std::vector<std::uint8_t> zlib;
    zlib.push_back(0x78);
    zlib.push_back(0x01);
    std::size_t offset = 0;
    do
    {
        const std::size_t length = std::min<std::size_t>(raw.size() - offset, kStoredBlockMax);
        const bool last = offset + length == raw.size();
        zlib.push_back(last ? 1 : 0);
        zlib.push_back(static_cast<std::uint8_t>(length & 0xFF));
        zlib.push_back(static_cast<std::uint8_t>(length >> 8));
        zlib.push_back(static_cast<std::uint8_t>(~length & 0xFF));
        zlib.push_back(static_cast<std::uint8_t>((~length >> 8) & 0xFF));
        zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
                    raw.begin() + static_cast<std::ptrdiff_t>(offset + length));
        offset += length;
    } while (offset < raw.size());
    PutBigEndian32(zlib, Adler32(raw));

    std::vector<std::uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<std::uint8_t> header;
    PutBigEndian32(header, width);
    PutBigEndian32(header, height);
    header.insert(header.end(), {8, 6, 0, 0, 0});
    PutChunk(png, "IHDR", header);
    PutChunk(png, "IDAT", zlib);
    PutChunk(png, "IEND", {});
    return png;
}

core::Result<void> WritePng(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
                            std::span<const std::uint8_t> rgba)
{
    core::Result<std::vector<std::uint8_t>> encoded = EncodePng(width, height, rgba);
    if (!encoded)
    {
        return encoded.GetError();
    }
    std::error_code error;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), error);
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    const std::vector<std::uint8_t>& bytes = encoded.Value();
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.flush();
    if (!stream)
    {
        return core::MakeError(std::format("cannot write PNG '{}'", core::WideToUtf8(path.native())));
    }
    return {};
}
} // namespace synaptix::render
