#include "net/DefaultSet.h"

#include "core/File.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
namespace
{
constexpr std::size_t kOffIp = 0;
constexpr std::size_t kOffPort = 4;
constexpr std::size_t kOffAccountId = 6;
constexpr std::size_t kLenAccountId = 51;
constexpr std::size_t kOffSerial = 57;
constexpr std::size_t kOffMasterKey = 61;
constexpr std::size_t kOffWorldId = 77;
constexpr std::size_t kOffSerialEcho = 79;
constexpr std::size_t kOffPremium = 83;
constexpr std::size_t kOffAdult = 87;
constexpr std::size_t kOffNationCode = 91;

constexpr std::uint32_t kXorIp = 0xCB9C4B3Au;
constexpr std::uint16_t kXorPort = 0x4FB6u;
constexpr std::uint32_t kXorSerial = 0x6E65E0AFu;
constexpr std::array<std::uint32_t, 4> kXorMasterKey = {0xCFCF22E6u, 0x5BBCDE6Fu, 0xACDF5EDAu, 0xBCCD1B37u};
constexpr std::uint16_t kXorWorldId = 0x4B3Au;
constexpr std::uint32_t kXorSerialEcho = 0xC89C183Au;
constexpr std::uint32_t kXorPremium = 0xC89C183Au;
constexpr std::uint32_t kXorAdult = 0xD29C283Bu;
constexpr std::uint16_t kXorNationCode = 0x32D7u;

static_assert(kOffAccountId + kLenAccountId == kOffSerial);
static_assert(kOffNationCode + 2 == kDefaultSetSize);

template <class T>
T ReadAt(const std::uint8_t* p, std::size_t off) noexcept
{
    T v{};
    std::memcpy(&v, p + off, sizeof(T));
    return v;
}

template <class T>
void WriteAt(std::uint8_t* p, std::size_t off, T v) noexcept
{
    std::memcpy(p + off, &v, sizeof(T));
}
} // namespace

std::string DefaultSetData::FormatIp() const
{
    return std::format("{}.{}.{}.{}", serverIp & 0xFFu, (serverIp >> 8) & 0xFFu, (serverIp >> 16) & 0xFFu,
                       (serverIp >> 24) & 0xFFu);
}

core::Result<DefaultSetData> DecodeDefaultSet(std::span<const std::uint8_t> bytes, std::uint16_t expectedNationCode)
{
    if (bytes.size() < kDefaultSetSize)
    {
        return core::MakeError(
            std::format("DefaultSet: expected at least {} bytes, got {}", kDefaultSetSize, bytes.size()));
    }
    const std::uint8_t* raw = bytes.data();
    DefaultSetData out{};
    out.serverIp = ReadAt<std::uint32_t>(raw, kOffIp) ^ kXorIp;
    out.serverPort = static_cast<std::uint16_t>(ReadAt<std::uint16_t>(raw, kOffPort) ^ kXorPort);

    const char* idPtr = reinterpret_cast<const char*>(raw + kOffAccountId);
    const void* nul = std::memchr(idPtr, 0, kLenAccountId);
    const std::size_t idLen =
        nul != nullptr ? static_cast<std::size_t>(static_cast<const char*>(nul) - idPtr) : kLenAccountId;
    out.accountId.assign(idPtr, idLen);

    out.accountSerial = ReadAt<std::uint32_t>(raw, kOffSerial) ^ kXorSerial;
    for (std::size_t i = 0; i < out.masterKey.size(); ++i)
    {
        out.masterKey[i] = ReadAt<std::uint32_t>(raw, kOffMasterKey + i * sizeof(std::uint32_t)) ^ kXorMasterKey[i];
    }
    out.worldId = static_cast<std::uint16_t>(ReadAt<std::uint16_t>(raw, kOffWorldId) ^ kXorWorldId);
    out.accountSerialEcho = ReadAt<std::uint32_t>(raw, kOffSerialEcho) ^ kXorSerialEcho;
    out.premium = ReadAt<std::uint32_t>(raw, kOffPremium) ^ kXorPremium;
    out.adult = ReadAt<std::uint32_t>(raw, kOffAdult) ^ kXorAdult;
    out.nationCode = static_cast<std::uint16_t>(ReadAt<std::uint16_t>(raw, kOffNationCode) ^ kXorNationCode);

    if (expectedNationCode != 0 && out.nationCode != expectedNationCode)
    {
        return core::MakeError(
            std::format("DefaultSet: nation code mismatch (file={}, expected={})", out.nationCode, expectedNationCode));
    }
    return out;
}

core::Result<DefaultSetData> LoadDefaultSetFile(const std::filesystem::path& path, std::uint16_t expectedNationCode)
{
    auto file = core::ReadFile(path);
    if (!file)
    {
        return file.GetError();
    }
    return DecodeDefaultSet(file.Value(), expectedNationCode);
}

std::array<std::uint8_t, kDefaultSetSize> EncodeDefaultSet(const DefaultSetData& in) noexcept
{
    std::array<std::uint8_t, kDefaultSetSize> out{};
    WriteAt<std::uint32_t>(out.data(), kOffIp, in.serverIp ^ kXorIp);
    WriteAt<std::uint16_t>(out.data(), kOffPort, static_cast<std::uint16_t>(in.serverPort ^ kXorPort));

    const std::size_t copyLen = (std::min)(in.accountId.size(), kLenAccountId - 1);
    if (copyLen > 0)
    {
        std::memcpy(out.data() + kOffAccountId, in.accountId.data(), copyLen);
    }
    WriteAt<std::uint32_t>(out.data(), kOffSerial, in.accountSerial ^ kXorSerial);
    for (std::size_t i = 0; i < in.masterKey.size(); ++i)
    {
        WriteAt<std::uint32_t>(out.data(), kOffMasterKey + i * sizeof(std::uint32_t),
                               in.masterKey[i] ^ kXorMasterKey[i]);
    }
    WriteAt<std::uint16_t>(out.data(), kOffWorldId, static_cast<std::uint16_t>(in.worldId ^ kXorWorldId));
    WriteAt<std::uint32_t>(out.data(), kOffSerialEcho, in.accountSerialEcho ^ kXorSerialEcho);
    WriteAt<std::uint32_t>(out.data(), kOffPremium, in.premium ^ kXorPremium);
    WriteAt<std::uint32_t>(out.data(), kOffAdult, in.adult ^ kXorAdult);
    WriteAt<std::uint16_t>(out.data(), kOffNationCode, static_cast<std::uint16_t>(in.nationCode ^ kXorNationCode));
    return out;
}
} // namespace synaptix::net
