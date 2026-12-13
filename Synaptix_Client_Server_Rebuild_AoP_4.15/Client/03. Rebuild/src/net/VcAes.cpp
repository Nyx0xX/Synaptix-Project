#include "net/VcAes.h"

#include <algorithm>
#include <cstring>

namespace synaptix::net
{
const std::array<std::uint32_t, kAes192RoundWords> kNativeServerEncKey = {{
    1015116712u, 1564720863u, 1251733099u, 1852446952u,
    1013498578u, 3612186838u, 3737617830u, 2206481273u,
    3374306578u, 2809515514u, 2602372904u, 1280350206u,
    2404335247u,  214631926u, 3319058660u, 1654725918u,
    4189852214u, 3052176840u, 1171838554u, 1226036140u,
    2361852744u, 3999669846u,  400165984u, 2721483176u,
    1216287840u,   23906252u, 2376844420u, 1674435282u,
    1947719346u, 3592511258u, 2779821718u, 2765910362u,
     695711198u, 1253732108u, 1051572670u, 3901548196u,
    3779002125u, 1172475479u, 1821719433u,  640636037u,
     411233595u, 4027452319u,  169157761u, 1341631190u,
     593662303u,   88983002u,  500115681u, 3988857726u,
    4063483860u, 3183770882u, 2661739613u, 2615880071u,
}};

const std::array<std::uint32_t, kAes192RoundWords> kNativeClientDecKey = {{
    3108095213u, 1670016852u, 1943254554u, 3638386096u,
    4285174234u, 1694300043u, 1357125313u, 2081171611u,
     874045770u,  753417818u, 1945259145u, 1019431863u,
    4180023276u, 1328613182u, 3282688621u, 2610325073u,
    2358828371u, 1480571964u, 2945353499u,  418438928u,
    4155587367u, 3078510603u, 3942078827u, 3054964946u,
    2583483336u, 1558202809u,  982502785u, 3567739247u,
    1718584376u, 3995643118u,  588667464u, 1087333164u,
    3443455654u, 1675180388u, 4261316467u, 3306986097u,
    1350499853u,  954342658u, 2742230601u, 2286364886u,
    2609972043u,  724842143u, 1165614704u, 2934427586u,
    1850599663u, 3953004978u,  146089263u, 1755112207u,
    1015115992u, 1564720655u, 1318513003u, 1852446952u,
}};

namespace
{
constexpr std::uint8_t kSbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16,
};

constexpr std::uint8_t kRsbox[256] = {
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d,
};

constexpr std::uint8_t Xtime(std::uint8_t x) noexcept
{
    return static_cast<std::uint8_t>((x << 1) ^ ((x & 0x80u) ? 0x1Bu : 0x00u));
}

constexpr std::uint8_t Fmul(std::uint8_t a, std::uint8_t b) noexcept
{
    std::uint8_t r = 0;
    for (int i = 0; i < 8; ++i)
    {
        if ((b & 1u) != 0u)
        {
            r ^= a;
        }
        a = Xtime(a);
        b >>= 1u;
    }
    return r;
}

void AddRoundKey(std::uint8_t st[16], const std::uint32_t* rk, int round) noexcept
{
    for (int c = 0; c < 4; ++c)
    {
        const std::uint32_t w = rk[4 * round + c];
        st[4 * c + 0] ^= static_cast<std::uint8_t>(w >> 24);
        st[4 * c + 1] ^= static_cast<std::uint8_t>(w >> 16);
        st[4 * c + 2] ^= static_cast<std::uint8_t>(w >> 8);
        st[4 * c + 3] ^= static_cast<std::uint8_t>(w & 0xFFu);
    }
}

void ShiftRows(std::uint8_t st[16]) noexcept
{
    std::uint8_t t[16]{};
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            t[4 * c + r] = st[4 * ((c + r) % 4) + r];
        }
    }
    std::memcpy(st, t, 16);
}

void InvShiftRows(std::uint8_t st[16]) noexcept
{
    std::uint8_t t[16]{};
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            t[4 * c + r] = st[4 * ((c + 4 - r) % 4) + r];
        }
    }
    std::memcpy(st, t, 16);
}

void MixColumns(std::uint8_t st[16]) noexcept
{
    for (int c = 0; c < 4; ++c)
    {
        const std::uint8_t a = st[4 * c + 0];
        const std::uint8_t b = st[4 * c + 1];
        const std::uint8_t d = st[4 * c + 2];
        const std::uint8_t e = st[4 * c + 3];
        const std::uint8_t a2 = Xtime(a);
        const std::uint8_t b2 = Xtime(b);
        const std::uint8_t d2 = Xtime(d);
        const std::uint8_t e2 = Xtime(e);
        st[4 * c + 0] = static_cast<std::uint8_t>(a2 ^ b ^ b2 ^ d ^ e);
        st[4 * c + 1] = static_cast<std::uint8_t>(a ^ b2 ^ d ^ d2 ^ e);
        st[4 * c + 2] = static_cast<std::uint8_t>(a ^ b ^ d2 ^ e ^ e2);
        st[4 * c + 3] = static_cast<std::uint8_t>(a ^ a2 ^ b ^ d ^ e2);
    }
}

void InvMixColumns(std::uint8_t st[16]) noexcept
{
    for (int c = 0; c < 4; ++c)
    {
        const std::uint8_t a = st[4 * c + 0];
        const std::uint8_t b = st[4 * c + 1];
        const std::uint8_t d = st[4 * c + 2];
        const std::uint8_t e = st[4 * c + 3];
        st[4 * c + 0] = static_cast<std::uint8_t>(Fmul(a, 14) ^ Fmul(b, 11) ^ Fmul(d, 13) ^ Fmul(e, 9));
        st[4 * c + 1] = static_cast<std::uint8_t>(Fmul(a, 9) ^ Fmul(b, 14) ^ Fmul(d, 11) ^ Fmul(e, 13));
        st[4 * c + 2] = static_cast<std::uint8_t>(Fmul(a, 13) ^ Fmul(b, 9) ^ Fmul(d, 14) ^ Fmul(e, 11));
        st[4 * c + 3] = static_cast<std::uint8_t>(Fmul(a, 11) ^ Fmul(b, 13) ^ Fmul(d, 9) ^ Fmul(e, 14));
    }
}

std::uint32_t MixWord(std::uint32_t x) noexcept
{
    const std::uint8_t a = static_cast<std::uint8_t>(x >> 24);
    const std::uint8_t b = static_cast<std::uint8_t>(x >> 16);
    const std::uint8_t d = static_cast<std::uint8_t>(x >> 8);
    const std::uint8_t e = static_cast<std::uint8_t>(x & 0xFFu);
    const std::uint8_t a2 = Xtime(a);
    const std::uint8_t b2 = Xtime(b);
    const std::uint8_t d2 = Xtime(d);
    const std::uint8_t e2 = Xtime(e);
    return (static_cast<std::uint32_t>(static_cast<std::uint8_t>(a2 ^ b ^ b2 ^ d ^ e)) << 24) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(a ^ b2 ^ d ^ d2 ^ e)) << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(a ^ b ^ d2 ^ e ^ e2)) << 8) |
           static_cast<std::uint32_t>(static_cast<std::uint8_t>(a ^ a2 ^ b ^ d ^ e2));
}

std::uint32_t InvMixWord(std::uint32_t x) noexcept
{
    std::uint8_t col[16]{};
    col[0] = static_cast<std::uint8_t>(x >> 24);
    col[1] = static_cast<std::uint8_t>(x >> 16);
    col[2] = static_cast<std::uint8_t>(x >> 8);
    col[3] = static_cast<std::uint8_t>(x & 0xFFu);
    InvMixColumns(col);
    return (static_cast<std::uint32_t>(col[0]) << 24) | (static_cast<std::uint32_t>(col[1]) << 16) |
           (static_cast<std::uint32_t>(col[2]) << 8) | static_cast<std::uint32_t>(col[3]);
}
} // namespace

void VcAes::SetKey(std::span<const std::uint8_t, 24> key24) noexcept
{
    std::array<std::uint32_t, kAes192RoundWords> w{};
    for (int i = 0; i < 6; ++i)
    {
        w[i] = (static_cast<std::uint32_t>(key24[i * 4 + 0]) << 24) |
               (static_cast<std::uint32_t>(key24[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(key24[i * 4 + 2]) << 8) |
               static_cast<std::uint32_t>(key24[i * 4 + 3]);
    }
    static constexpr std::uint8_t rcon[9] = {0, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80};
    for (std::size_t i = 6; i < kAes192RoundWords; ++i)
    {
        std::uint32_t t = w[i - 1];
        if (i % 6 == 0)
        {
            t = (static_cast<std::uint32_t>(kSbox[(t >> 16) & 0xFFu]) << 24) |
                (static_cast<std::uint32_t>(kSbox[(t >> 8) & 0xFFu]) << 16) |
                (static_cast<std::uint32_t>(kSbox[t & 0xFFu]) << 8) |
                static_cast<std::uint32_t>(kSbox[(t >> 24) & 0xFFu]);
            t ^= static_cast<std::uint32_t>(rcon[i / 6]) << 24;
        }
        w[i] = w[i - 6] ^ t;
    }
    enc_ = w;
    for (int c = 0; c < 4; ++c)
    {
        dec_[c] = w[4 * kAes192Rounds + c];
        dec_[4 * kAes192Rounds + c] = w[c];
    }
    for (int r = 1; r < kAes192Rounds; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            dec_[4 * r + c] = InvMixWord(w[4 * (kAes192Rounds - r) + c]);
        }
    }
    initialized_ = true;
}

void VcAes::SetPreExpandedSchedules(std::span<const std::uint32_t, kAes192RoundWords> encKey,
                                    std::span<const std::uint32_t, kAes192RoundWords> decKey) noexcept
{
    std::copy(encKey.begin(), encKey.end(), enc_.begin());
    std::copy(decKey.begin(), decKey.end(), dec_.begin());
    initialized_ = true;
}

void VcAes::InitNativeClientKeys() noexcept
{
    for (int c = 0; c < 4; ++c)
    {
        enc_[c] = kNativeClientDecKey[4 * kAes192Rounds + c];
        enc_[4 * kAes192Rounds + c] = kNativeClientDecKey[c];
        dec_[c] = kNativeServerEncKey[4 * kAes192Rounds + c];
        dec_[4 * kAes192Rounds + c] = kNativeServerEncKey[c];
    }
    for (int r = 1; r < kAes192Rounds; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            enc_[4 * r + c] = MixWord(kNativeClientDecKey[4 * (kAes192Rounds - r) + c]);
            dec_[4 * r + c] = InvMixWord(kNativeServerEncKey[4 * (kAes192Rounds - r) + c]);
        }
    }
    initialized_ = true;
}

void VcAes::InitNativeServerKeys() noexcept
{
    SetPreExpandedSchedules(kNativeServerEncKey, kNativeClientDecKey);
}

void VcAes::EncryptBlock(std::span<const std::uint8_t, 16> in, std::span<std::uint8_t, 16> out) const noexcept
{
    std::uint8_t st[16]{};
    std::memcpy(st, in.data(), 16);
    AddRoundKey(st, enc_.data(), 0);
    for (int round = 1; round < kAes192Rounds; ++round)
    {
        for (std::uint8_t& b : st)
        {
            b = kSbox[b];
        }
        ShiftRows(st);
        MixColumns(st);
        AddRoundKey(st, enc_.data(), round);
    }
    for (std::uint8_t& b : st)
    {
        b = kSbox[b];
    }
    ShiftRows(st);
    AddRoundKey(st, enc_.data(), kAes192Rounds);
    std::memcpy(out.data(), st, 16);
}

void VcAes::DecryptBlock(std::span<const std::uint8_t, 16> in, std::span<std::uint8_t, 16> out) const noexcept
{
    std::uint8_t st[16]{};
    std::memcpy(st, in.data(), 16);
    AddRoundKey(st, dec_.data(), 0);
    for (int round = 1; round < kAes192Rounds; ++round)
    {
        InvShiftRows(st);
        for (std::uint8_t& b : st)
        {
            b = kRsbox[b];
        }
        InvMixColumns(st);
        AddRoundKey(st, dec_.data(), round);
    }
    InvShiftRows(st);
    for (std::uint8_t& b : st)
    {
        b = kRsbox[b];
    }
    AddRoundKey(st, dec_.data(), kAes192Rounds);
    std::memcpy(out.data(), st, 16);
}

// sub_893800 (RF_Online_415.bin.c:708155) — VCAES AES-192-CBC zero-IV encrypt
std::size_t VcAes::EncryptCbcZeroIv(std::span<const std::uint8_t> in, std::vector<std::uint8_t>& out) const
{
    out.clear();
    if (!initialized_ || in.empty())
    {
        return 0;
    }
    const std::size_t padded = ((in.size() + kAesBlockSize - 1) / kAesBlockSize) * kAesBlockSize;
    out.resize(padded);
    std::uint8_t ivec[kAesBlockSize]{};
    for (std::size_t offset = 0; offset < in.size(); offset += kAesBlockSize)
    {
        const std::size_t rem = (std::min)(kAesBlockSize, in.size() - offset);
        std::array<std::uint8_t, kAesBlockSize> block{};
        for (std::size_t j = 0; j < kAesBlockSize; ++j)
        {
            // Tail padding rule (sub_893800): bytes beyond `rem` preserve `ivec[j]` directly (`ivec[j] ^ 0`).
            const std::uint8_t p = (j < rem) ? in[offset + j] : 0u;
            block[j] = static_cast<std::uint8_t>(ivec[j] ^ p);
        }
        std::array<std::uint8_t, kAesBlockSize> encrypted{};
        EncryptBlock(block, encrypted);
        std::memcpy(out.data() + offset, encrypted.data(), kAesBlockSize);
        std::memcpy(ivec, encrypted.data(), kAesBlockSize);
    }
    return padded;
}

// sub_893A20 (RF_Online_415.bin.c:708291) — VCAES AES-192-CBC zero-IV decrypt
bool VcAes::DecryptCbcZeroIv(std::span<const std::uint8_t> in, std::vector<std::uint8_t>& out) const
{
    out.clear();
    if (!initialized_ || in.empty() || (in.size() % kAesBlockSize) != 0)
    {
        return false;
    }
    out.resize(in.size());
    std::uint8_t ivec[kAesBlockSize]{};
    for (std::size_t offset = 0; offset < in.size(); offset += kAesBlockSize)
    {
        std::array<std::uint8_t, kAesBlockSize> block{};
        std::memcpy(block.data(), in.data() + offset, kAesBlockSize);
        std::array<std::uint8_t, kAesBlockSize> decrypted{};
        DecryptBlock(block, decrypted);
        for (std::size_t j = 0; j < kAesBlockSize; ++j)
        {
            out[offset + j] = static_cast<std::uint8_t>(decrypted[j] ^ ivec[j]);
        }
        std::memcpy(ivec, block.data(), kAesBlockSize);
    }
    return true;
}
} // namespace synaptix::net
