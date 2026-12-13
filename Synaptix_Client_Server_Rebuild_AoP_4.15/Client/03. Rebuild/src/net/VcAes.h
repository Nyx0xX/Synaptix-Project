#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::net
{
// Native RF Online 4.15 AES-192-CBC (zero IV) cipher with native round-key schedules (unk_BB0038 / unk_BAFF40,
// RF_Online_415.bin.c:320712-320752, sub_893800 / sub_893A20).
inline constexpr std::size_t kAesBlockSize = 16;
inline constexpr int kAes192KeyBits = 192;
inline constexpr int kAes192Rounds = 12;
inline constexpr std::size_t kAes192RoundWords = 4 * (kAes192Rounds + 1); // 52 dwords

extern const std::array<std::uint32_t, kAes192RoundWords> kNativeServerEncKey;
extern const std::array<std::uint32_t, kAes192RoundWords> kNativeClientDecKey;

class VcAes
{
public:
    VcAes() = default;

    // Initializes using a raw 24-byte AES-192 key.
    void SetKey(std::span<const std::uint8_t, 24> key24) noexcept;

    // Initializes directly from native FIPS big-endian 52-dword round-key schedules.
    void SetPreExpandedSchedules(std::span<const std::uint32_t, kAes192RoundWords> encKey,
                                 std::span<const std::uint32_t, kAes192RoundWords> decKey) noexcept;

    // Initializes Client channel keys: C2S encrypt = MakeEncryptSchedule(kNativeClientDecKey),
    // S2C decrypt = MakeDecryptSchedule(kNativeServerEncKey) per VCAES.cpp:363-420 & sub_553030.
    void InitNativeClientKeys() noexcept;

    // Initializes Server channel keys: S2C encrypt = kNativeServerEncKey, C2S decrypt = kNativeClientDecKey.
    void InitNativeServerKeys() noexcept;

    // Encrypts `in` into `out` (padded up to 16-byte block multiple using native CBC previous-ciphertext tail copy).
    // Returns padded ciphertext size (0 on invalid input).
    [[nodiscard]] std::size_t EncryptCbcZeroIv(std::span<const std::uint8_t> in, std::vector<std::uint8_t>& out) const;

    // Decrypts `in` (must be a non-empty multiple of 16 bytes) into `out`.
    [[nodiscard]] bool DecryptCbcZeroIv(std::span<const std::uint8_t> in, std::vector<std::uint8_t>& out) const;

    // Raw single-block ECB encrypt/decrypt helpers for verification against FIPS-197 test vectors.
    void EncryptBlock(std::span<const std::uint8_t, 16> in, std::span<std::uint8_t, 16> out) const noexcept;
    void DecryptBlock(std::span<const std::uint8_t, 16> in, std::span<std::uint8_t, 16> out) const noexcept;

private:
    std::array<std::uint32_t, kAes192RoundWords> enc_{};
    std::array<std::uint32_t, kAes192RoundWords> dec_{};
    bool initialized_ = false;
};
} // namespace synaptix::net
