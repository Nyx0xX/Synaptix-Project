#include "net/CryptFrame.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
std::array<std::uint32_t, 4> CalcCodeKey(const std::array<std::uint32_t, 4>& srcKey) noexcept
{
    const std::uint32_t sum = srcKey[0] + srcKey[2] - srcKey[1] - srcKey[3];
    const std::uint32_t mask = sum * kCalcCodeKeyMultiplier;
    return {
        srcKey[0] ^ mask,
        srcKey[1] ^ mask,
        srcKey[2] ^ mask,
        srcKey[3] ^ mask,
    };
}

void CryptStringInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint8_t xorKey) noexcept
{
    for (std::uint8_t& b : bytes)
    {
        b = static_cast<std::uint8_t>(static_cast<std::uint8_t>(b + plusKey) ^ xorKey);
    }
}

void DecryptStringInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint8_t xorKey) noexcept
{
    for (std::uint8_t& b : bytes)
    {
        b = static_cast<std::uint8_t>((b ^ xorKey) - plusKey);
    }
}

// sub_8953C0 (RF_Online_415.bin.c:709534) — legacy CNetwork frame header & AES envelope builder
std::vector<std::uint8_t> BuildPlainFrame(std::uint8_t type, std::uint8_t subType,
                                          std::span<const std::uint8_t> payload)
{
    if (payload.size() > kMaxWireFrameBytes - sizeof(MsgHeader))
    {
        return {};
    }
    const std::size_t total = sizeof(MsgHeader) + payload.size();
    std::vector<std::uint8_t> frame(total);
    MsgHeader hdr{};
    hdr.size = static_cast<std::uint16_t>(total);
    hdr.type = type;
    hdr.subType = subType;
    std::memcpy(frame.data(), &hdr, sizeof(hdr));
    if (!payload.empty())
    {
        std::memcpy(frame.data() + sizeof(MsgHeader), payload.data(), payload.size());
    }
    return frame;
}

std::vector<std::uint8_t> BuildEncryptedFrame(const VcAes& aes, std::uint8_t type, std::uint8_t subType,
                                              std::span<const std::uint8_t> payload)
{
    constexpr std::size_t kMaxEncInnerBytes =
        ((kMaxWireFrameBytes - sizeof(AesEnvelopeHeader)) / kAesBlockSize) * kAesBlockSize;
    const std::vector<std::uint8_t> inner = BuildPlainFrame(type, subType, payload);
    if (inner.empty() || inner.size() > kMaxEncInnerBytes)
    {
        return {};
    }
    const std::size_t rem = inner.size() % kAesBlockSize;
    const std::uint8_t pad = rem != 0 ? static_cast<std::uint8_t>(kAesBlockSize - rem) : 0u;

    std::vector<std::uint8_t> cipher;
    const std::size_t cipherSize = aes.EncryptCbcZeroIv(inner, cipher);
    if (cipherSize == 0 || cipherSize > kMaxWireFrameBytes - sizeof(AesEnvelopeHeader))
    {
        return {};
    }

    AesEnvelopeHeader env{};
    env.encSize = static_cast<std::uint16_t>(cipherSize + sizeof(AesEnvelopeHeader));
    env.padBytes = pad;

    std::vector<std::uint8_t> frame(env.encSize);
    std::memcpy(frame.data(), &env, sizeof(env));
    std::memcpy(frame.data() + sizeof(env), cipher.data(), cipherSize);
    return frame;
}

FrameStreamDecoder::FrameStreamDecoder(bool encrypted, const VcAes* aes) noexcept
    : encrypted_(encrypted), aes_(aes)
{
}

void FrameStreamDecoder::SetEncrypted(bool encrypted, const VcAes* aes) noexcept
{
    encrypted_ = encrypted;
    aes_ = aes;
}

void FrameStreamDecoder::PushBytes(std::span<const std::uint8_t> bytes)
{
    if (overflowed_ || bytes.empty())
    {
        return;
    }
    if (bytes.size() > kMaxFrameBufferBytes || buffer_.size() > kMaxFrameBufferBytes - bytes.size())
    {
        overflowed_ = true;
        buffer_.clear();
        return;
    }
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
}

core::Result<bool> FrameStreamDecoder::NextMessage(DecodedMessage& out)
{
    out = {};
    if (overflowed_)
    {
        return core::MakeError(std::format("CryptFrame: stream buffer exceeded {} bytes", kMaxFrameBufferBytes));
    }
    if (!encrypted_)
    {
        if (buffer_.size() < sizeof(MsgHeader))
        {
            return false;
        }
        MsgHeader hdr{};
        std::memcpy(&hdr, buffer_.data(), sizeof(hdr));
        if (hdr.size < sizeof(MsgHeader))
        {
            return core::MakeError(std::format("CryptFrame: plain frame size {} < 4", hdr.size));
        }
        if (buffer_.size() < hdr.size)
        {
            return false;
        }
        out.type = hdr.type;
        out.subType = hdr.subType;
        out.payload.assign(buffer_.begin() + sizeof(MsgHeader), buffer_.begin() + hdr.size);
        buffer_.erase(buffer_.begin(), buffer_.begin() + hdr.size);
        return true;
    }

    if (aes_ == nullptr)
    {
        return core::MakeError("CryptFrame: encrypted decoder requires a non-null VcAes key");
    }
    if (buffer_.size() < sizeof(AesEnvelopeHeader))
    {
        return false;
    }
    AesEnvelopeHeader env{};
    std::memcpy(&env, buffer_.data(), sizeof(env));
    if (env.encSize <= sizeof(AesEnvelopeHeader) || ((env.encSize - sizeof(AesEnvelopeHeader)) % kAesBlockSize) != 0)
    {
        return core::MakeError(std::format("CryptFrame: invalid encrypted envelope size {}", env.encSize));
    }
    if (env.padBytes >= kAesBlockSize)
    {
        return core::MakeError(std::format("CryptFrame: invalid padding byte count {}", env.padBytes));
    }
    if (buffer_.size() < env.encSize)
    {
        return false;
    }

    const std::size_t cipherLen = env.encSize - sizeof(AesEnvelopeHeader);
    std::vector<std::uint8_t> plain;
    if (!aes_->DecryptCbcZeroIv(std::span<const std::uint8_t>(buffer_.data() + sizeof(AesEnvelopeHeader), cipherLen), plain))
    {
        return core::MakeError("CryptFrame: AES decryption failed");
    }
    if (plain.size() < env.padBytes + sizeof(MsgHeader))
    {
        return core::MakeError("CryptFrame: decrypted frame shorter than header + padding");
    }
    const std::size_t innerLen = plain.size() - env.padBytes;
    MsgHeader hdr{};
    std::memcpy(&hdr, plain.data(), sizeof(hdr));
    if (hdr.size < sizeof(MsgHeader) || hdr.size > innerLen)
    {
        return core::MakeError(std::format("CryptFrame: decrypted inner size {} invalid for decoded length {}", hdr.size, innerLen));
    }

    out.type = hdr.type;
    out.subType = hdr.subType;
    out.payload.assign(plain.begin() + sizeof(MsgHeader), plain.begin() + hdr.size);
    buffer_.erase(buffer_.begin(), buffer_.begin() + env.encSize);
    return true;
}
} // namespace synaptix::net
