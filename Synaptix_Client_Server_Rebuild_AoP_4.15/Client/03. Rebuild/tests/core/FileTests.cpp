#include "TestHarness.h"

#include "core/File.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

using synaptix::core::MappedFile;
using synaptix::core::ReadFile;

namespace
{
void WriteBytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes)
{
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::uint8_t> Pattern(std::size_t size)
{
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        bytes[i] = static_cast<std::uint8_t>((i * 31 + 7) & 0xFF);
    }
    return bytes;
}
} // namespace

SYN_TEST(File, ReadFileAndMappedFileReturnSameBytes)
{
    const std::filesystem::path path = ctx.TempDir() / "data.bin";
    const std::vector<std::uint8_t> expected = Pattern(100000);
    WriteBytes(path, expected);

    const auto read = ReadFile(path);
    SYN_REQUIRE(read);
    SYN_CHECK(read.Value() == expected);

    const auto mapped = MappedFile::Open(path);
    SYN_REQUIRE(mapped);
    SYN_CHECK_EQ(mapped.Value().Size(), std::uint64_t(expected.size()));
    const auto bytes = mapped.Value().Bytes();
    SYN_REQUIRE(bytes.size() == expected.size());
    SYN_CHECK(std::equal(bytes.begin(), bytes.end(), expected.begin()));
}

SYN_TEST(File, MissingFileErrorMentionsPath)
{
    const std::filesystem::path path = ctx.TempDir() / "does_not_exist.bin";
    const auto read = ReadFile(path);
    SYN_REQUIRE(!read);
    SYN_CHECK(read.GetError().message.find("does_not_exist.bin") != std::string::npos);
    SYN_CHECK(read.GetError().message.find("Win32 error 2") != std::string::npos);

    const auto mapped = MappedFile::Open(path);
    SYN_REQUIRE(!mapped);
    SYN_CHECK(mapped.GetError().message.find("does_not_exist.bin") != std::string::npos);
}

SYN_TEST(File, ZeroLengthFileIsOkAndEmpty)
{
    const std::filesystem::path path = ctx.TempDir() / "empty.bin";
    WriteBytes(path, {});

    const auto read = ReadFile(path);
    SYN_REQUIRE(read);
    SYN_CHECK(read.Value().empty());

    const auto mapped = MappedFile::Open(path);
    SYN_REQUIRE(mapped);
    SYN_CHECK(mapped.Value().Bytes().empty());
    SYN_CHECK_EQ(mapped.Value().Size(), std::uint64_t(0));
}

SYN_TEST(File, MaxBytesLimitIsEnforced)
{
    const std::filesystem::path path = ctx.TempDir() / "limited.bin";
    WriteBytes(path, Pattern(1000));

    const auto tooSmall = ReadFile(path, 999);
    SYN_REQUIRE(!tooSmall);
    SYN_CHECK(tooSmall.GetError().message.find("limited.bin") != std::string::npos);

    const auto exact = ReadFile(path, 1000);
    SYN_CHECK(exact.Ok());
}

SYN_TEST(File, FileCanBeReopenedWhileMapped)
{
    const std::filesystem::path path = ctx.TempDir() / "shared.bin";
    WriteBytes(path, Pattern(4096));

    auto first = MappedFile::Open(path);
    SYN_REQUIRE(first);
    const auto second = MappedFile::Open(path);
    SYN_CHECK(second.Ok());
    const auto read = ReadFile(path);
    SYN_CHECK(read.Ok());

    MappedFile moved = std::move(first).TakeValue();
    SYN_CHECK_EQ(moved.Size(), std::uint64_t(4096));
    MappedFile target;
    target = std::move(moved);
    SYN_CHECK_EQ(target.Size(), std::uint64_t(4096));
    SYN_CHECK_EQ(moved.Size(), std::uint64_t(0));
}
