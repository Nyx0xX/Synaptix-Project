#include "data/EdfContainer.h"

#include "core/ByteReader.h"
#include "core/File.h"

#include <algorithm>
#include <format>

namespace synaptix::data
{
namespace
{
using Key = std::array<std::uint8_t, kEdfKeySize>;
constexpr std::array<std::uint8_t, 8> kBits{1, 2, 4, 8, 16, 32, 64, 128};

// Ported from legacy EdfFile.cpp RestoreWorkingKey (client sub_5CBB00): per-byte +/- bit, reverse, pairwise swap.
void RestoreWorkingKey(Key& key) noexcept
{
    for (std::size_t i = 0; i < key.size(); ++i)
    {
        const std::uint8_t bit = kBits[(i + 1) % kBits.size()];
        key[i] = (i % 2 == 0) ? static_cast<std::uint8_t>(key[i] - bit) : static_cast<std::uint8_t>(key[i] + bit);
    }
    for (std::size_t i = 0; i < key.size() / 2; ++i)
    {
        std::swap(key[i], key[key.size() - 1 - i]);
    }
    for (std::size_t i = 0; i < key.size(); i += 2)
    {
        std::swap(key[i], key[i + 1]);
    }
}

// Inverse of RestoreWorkingKey, same operations in reverse order.
void StoreWorkingKey(Key& key) noexcept
{
    for (std::size_t i = 0; i < key.size(); i += 2)
    {
        std::swap(key[i], key[i + 1]);
    }
    for (std::size_t i = 0; i < key.size() / 2; ++i)
    {
        std::swap(key[i], key[key.size() - 1 - i]);
    }
    for (std::size_t i = 0; i < key.size(); ++i)
    {
        const std::uint8_t bit = kBits[(i + 1) % kBits.size()];
        key[i] = (i % 2 == 0) ? static_cast<std::uint8_t>(key[i] + bit) : static_cast<std::uint8_t>(key[i] - bit);
    }
}

// Ported from legacy DecryptPayload (client sub_5CBA00): alternating -= / += of key[(i+1)%256].
void DecryptPayload(std::vector<std::uint8_t>& payload, const Key& key) noexcept
{
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        const std::uint8_t value = key[(i + 1) % key.size()];
        payload[i] = (i % 2 == 0) ? static_cast<std::uint8_t>(payload[i] - value)
                                  : static_cast<std::uint8_t>(payload[i] + value);
    }
}

void EncryptPayload(std::vector<std::uint8_t>& payload, const Key& key) noexcept
{
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        const std::uint8_t value = key[(i + 1) % key.size()];
        payload[i] = (i % 2 == 0) ? static_cast<std::uint8_t>(payload[i] + value)
                                  : static_cast<std::uint8_t>(payload[i] - value);
    }
}
} // namespace

core::Result<EdfDecoded> DecodeEdf(std::span<const std::uint8_t> file)
{
    constexpr std::size_t kEnvelope = kEdfMagicSize + 4 + kEdfKeySize;
    if (file.size() < kEnvelope)
    {
        return core::MakeError(std::format("EDF file is {} bytes, shorter than the {}-byte envelope", file.size(),
                                           kEnvelope));
    }
    core::ByteReader reader(file);
    EdfDecoded decoded;
    const std::span<const std::uint8_t> magic = reader.ReadBytes(kEdfMagicSize);
    std::copy(magic.begin(), magic.end(), decoded.magic.begin());
    const std::uint32_t payloadLength = reader.ReadOr<std::uint32_t>();
    const std::size_t available = file.size() - kEdfMagicSize - 4 - kEdfKeySize;
    if (payloadLength > available)
    {
        return core::MakeError(
            std::format("EDF declares {} payload bytes but only {} fit before the key block", payloadLength, available));
    }
    const std::span<const std::uint8_t> payload = reader.ReadBytes(payloadLength);
    const std::span<const std::uint8_t> storedKey = reader.ReadBytes(kEdfKeySize);
    if (reader.Failed())
    {
        return core::MakeError("EDF envelope is inconsistent");
    }
    decoded.payload.assign(payload.begin(), payload.end());
    Key key{};
    std::copy(storedKey.begin(), storedKey.end(), key.begin());
    RestoreWorkingKey(key);
    DecryptPayload(decoded.payload, key);
    decoded.trailingBytes = reader.Remaining();
    return decoded;
}

core::Result<EdfDecoded> LoadEdf(const std::filesystem::path& path)
{
    core::Result<core::MappedFile> mapped = core::MappedFile::Open(path);
    if (!mapped)
    {
        return mapped.GetError();
    }
    return DecodeEdf(mapped.Value().Bytes());
}

std::vector<std::uint8_t> EncodeEdf(std::span<const std::uint8_t> payload, const std::array<std::uint8_t, kEdfKeySize>& workingKey,
                                    const std::array<std::uint8_t, kEdfMagicSize>& magic)
{
    std::vector<std::uint8_t> encrypted(payload.begin(), payload.end());
    EncryptPayload(encrypted, workingKey);
    Key stored = workingKey;
    StoreWorkingKey(stored);

    std::vector<std::uint8_t> output;
    output.reserve(kEdfMagicSize + 4 + encrypted.size() + kEdfKeySize);
    output.insert(output.end(), magic.begin(), magic.end());
    const auto length = static_cast<std::uint32_t>(encrypted.size());
    for (int shift = 0; shift < 32; shift += 8)
    {
        output.push_back(static_cast<std::uint8_t>(length >> shift));
    }
    output.insert(output.end(), encrypted.begin(), encrypted.end());
    output.insert(output.end(), stored.begin(), stored.end());
    return output;
}
} // namespace synaptix::data
