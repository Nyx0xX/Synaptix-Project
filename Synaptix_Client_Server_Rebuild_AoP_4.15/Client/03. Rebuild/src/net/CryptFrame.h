#pragma once

#include "core/Result.h"
#include "net/VcAes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::net
{
// Native 4-byte message header ([u16 wSize, u8 byType, u8 bySubType], sub_8953C0 RF_Online_415.bin.c:709575).
#pragma pack(push, 1)
struct MsgHeader
{
    std::uint16_t size = 0;
    std::uint8_t type = 0;
    std::uint8_t subType = 0;
};
static_assert(sizeof(MsgHeader) == 4);

// Native 3-byte outer AES envelope ([u16 wEncSize, u8 byPad], sub_8953C0 RF_Online_415.bin.c:709594-709624).
struct AesEnvelopeHeader
{
    std::uint16_t encSize = 0;
    std::uint8_t padBytes = 0;
};
static_assert(sizeof(AesEnvelopeHeader) == 3);
#pragma pack(pop)

inline constexpr std::size_t kMaxWireFrameBytes = 65535;
inline constexpr std::size_t kMaxFrameBufferBytes = 1024u * 1024u;
inline constexpr std::uint32_t kCalcCodeKeyMultiplier = 0x12AB34CCu; // dword_BD41BC (313210060)

// Native sub_896220 (`CalcCodeKey`): v1 = (in[0] + in[2] - in[1] - in[3]) * 313210060; out[i] = in[i] ^ v1.
[[nodiscard]] std::array<std::uint32_t, 4> CalcCodeKey(const std::array<std::uint32_t, 4>& srcKey) noexcept;

// Native sub_553F30 / sub_553EB0 byte obfuscation (`b = (u8)(b + plus) ^ xor`).
void CryptStringInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint8_t xorKey) noexcept;
void DecryptStringInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint8_t xorKey) noexcept;

struct DecodedMessage
{
    std::uint8_t type = 0;
    std::uint8_t subType = 0;
    std::vector<std::uint8_t> payload;
};

// Serializes an inner frame `[MsgHeader][payload]`.
[[nodiscard]] std::vector<std::uint8_t> BuildPlainFrame(std::uint8_t type, std::uint8_t subType,
                                                        std::span<const std::uint8_t> payload);

// Serializes an encrypted frame `[AesEnvelopeHeader][AES-192-CBC([MsgHeader][payload])]`.
[[nodiscard]] std::vector<std::uint8_t> BuildEncryptedFrame(const VcAes& aes, std::uint8_t type, std::uint8_t subType,
                                                            std::span<const std::uint8_t> payload);

// Streaming TCP frame decoder handling both plain `[MsgHeader]` frames (LoginServer / pre-AES) and
// `[AesEnvelopeHeader][Ciphertext]` encrypted Zone frames.
class FrameStreamDecoder
{
public:
    explicit FrameStreamDecoder(bool encrypted, const VcAes* aes = nullptr) noexcept;

    void SetEncrypted(bool encrypted, const VcAes* aes = nullptr) noexcept;
    void Reset() noexcept
    {
        buffer_.clear();
        overflowed_ = false;
    }

    void PushBytes(std::span<const std::uint8_t> bytes);
    [[nodiscard]] core::Result<bool> NextMessage(DecodedMessage& out);
    [[nodiscard]] std::size_t BufferedBytes() const noexcept { return buffer_.size(); }
    [[nodiscard]] bool HasOverflowed() const noexcept { return overflowed_; }

private:
    bool encrypted_ = false;
    bool overflowed_ = false;
    const VcAes* aes_ = nullptr;
    std::vector<std::uint8_t> buffer_;
};
} // namespace synaptix::net
