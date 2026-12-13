#include "audio/detail/AudioInternal.h"

#include "core/ByteReader.h"
#include "core/File.h"
#include "core/Text.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>

namespace synaptix::audio::detail
{
bool TryParseSoundId(std::string_view token, std::uint32_t& out) noexcept
{
    if (token.empty())
    {
        return false;
    }
    int base = 10;
    if (token.size() > 2u && token[0] == '0' && (token[1] == 'x' || token[1] == 'X'))
    {
        base = 16;
        token.remove_prefix(2u);
    }
    if (token.empty())
    {
        return false;
    }
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, out, base);
    return res.ec == std::errc{} && res.ptr == end;
}

bool ContainsAsciiCaseInsensitive(std::string_view haystack, std::string_view needleLower) noexcept
{
    if (needleLower.empty() || haystack.size() < needleLower.size())
    {
        return false;
    }
    for (std::size_t i = 0; i + needleLower.size() <= haystack.size(); ++i)
    {
        bool match = true;
        for (std::size_t j = 0; j < needleLower.size(); ++j)
        {
            const unsigned char c = static_cast<unsigned char>(haystack[i + j]);
            const char lc = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
            if (lc != needleLower[j])
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return true;
        }
    }
    return false;
}

bool EndsWithIgnoreCaseAscii(std::string_view text, std::string_view suffixLower) noexcept
{
    if (text.size() < suffixLower.size())
    {
        return false;
    }
    return core::EqualsIgnoreCaseAscii(text.substr(text.size() - suffixLower.size()), suffixLower);
}

bool LooksLikeAudioPath(std::string_view token) noexcept
{
    if (token.empty())
    {
        return false;
    }
    if (token.find('/') != std::string_view::npos || token.find('\\') != std::string_view::npos)
    {
        return true;
    }
    return EndsWithIgnoreCaseAscii(token, ".wav") || EndsWithIgnoreCaseAscii(token, ".mp3");
}

std::string NormalizeRelativeAssetPath(std::string_view raw)
{
    while (raw.size() >= 2u && raw[0] == '.' && (raw[1] == '\\' || raw[1] == '/'))
    {
        raw.remove_prefix(2u);
    }
    std::string normalized(raw);
    for (char& ch : normalized)
    {
        if (ch == '\\')
        {
            ch = '/';
        }
    }
    return normalized;
}

std::vector<ParsedSoundEntry> ParseSoundListText(std::span<const std::uint8_t> bytes, std::string_view sectionHeader,
                                                 bool acceptLoop)
{
    std::vector<ParsedSoundEntry> out;
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    bool inSection = false;
    std::size_t lineStart = 0;
    while (lineStart < text.size())
    {
        std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos)
        {
            lineEnd = text.size();
        }
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1u;

        if (const std::size_t comment = line.find(';'); comment != std::string_view::npos)
        {
            line = line.substr(0, comment);
        }

        std::array<std::string_view, 3> tokens{};
        std::size_t tokenCount = 0;
        std::size_t pos = 0;
        while (pos < line.size() && tokenCount < tokens.size())
        {
            while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t' || line[pos] == '\r'))
            {
                ++pos;
            }
            if (pos >= line.size())
            {
                break;
            }
            const std::size_t start = pos;
            while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t' && line[pos] != '\r')
            {
                ++pos;
            }
            tokens[tokenCount++] = line.substr(start, pos - start);
        }

        if (tokenCount == 0u)
        {
            continue;
        }
        if (!inSection)
        {
            if (core::EqualsIgnoreCaseAscii(tokens[0], sectionHeader))
            {
                inSection = true;
            }
            continue;
        }
        if (tokenCount < 2u)
        {
            continue;
        }
        std::uint32_t id = 0;
        if (!TryParseSoundId(tokens[0], id) || !LooksLikeAudioPath(tokens[1]))
        {
            continue;
        }
        const bool loop = acceptLoop && tokenCount >= 3u && core::EqualsIgnoreCaseAscii(tokens[2], "loop");
        out.push_back(ParsedSoundEntry{id, NormalizeRelativeAssetPath(tokens[1]), loop});
    }
    return out;
}

float ComputeAmbientAttenuation(float dist, float radius, float innerRadius) noexcept
{
    const float effRadius = (radius > 0.0f) ? radius : kAudioZeroGainDist;
    if (!(dist < effRadius))
    {
        return 0.0f;
    }
    if (innerRadius > 0.0f)
    {
        // Native sub_902B70 sphere attenuation: clamp(dist, inner, outer) -> (outer - d) / (outer - inner)
        const float clampedInner = std::min(innerRadius, effRadius);
        if (dist <= clampedInner || effRadius <= clampedInner + 1e-4f)
        {
            return 1.0f;
        }
        return Clamp01((effRadius - dist) / (effRadius - clampedInner));
    }
    const float fullDist = std::min(kAudioFullGainDist, effRadius * 0.25f);
    if (dist <= fullDist)
    {
        return 1.0f;
    }
    const float span = std::max(1.0f, effRadius - fullDist);
    const float t = Clamp01((dist - fullDist) / span);
    const float falloff = 1.0f - t;
    return Clamp01(falloff * falloff);
}

std::uint32_t HashAmbientPathId(std::string_view normalizedPath) noexcept
{
    std::uint32_t h = 2166136261u;
    for (const char ch : normalizedPath)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        const unsigned char lc = (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : c;
        h ^= lc;
        h *= 16777619u;
    }
    return 0x7F800000u | (h & 0x007FFFFFu);
}

void InsertSortedUnique(std::vector<std::uint32_t>& vec, std::uint32_t id)
{
    const auto it = std::lower_bound(vec.begin(), vec.end(), id);
    if (it == vec.end() || *it != id)
    {
        vec.insert(it, id);
    }
}

std::optional<DecodedWav> DecodeWavFile(const std::filesystem::path& path)
{
    const auto bytesRes = core::ReadFile(path);
    if (!bytesRes)
    {
        return std::nullopt;
    }
    const std::vector<std::uint8_t>& bytes = bytesRes.Value();
    core::ByteReader r(bytes);
    const auto riff = r.ReadBytes(4);
    const std::uint32_t riffSize = r.ReadOr<std::uint32_t>();
    const auto wave = r.ReadBytes(4);
    (void)riffSize;
    if (r.Failed() || riff.size() != 4 || wave.size() != 4 || std::memcmp(riff.data(), "RIFF", 4) != 0 ||
        std::memcmp(wave.data(), "WAVE", 4) != 0)
    {
        return std::nullopt;
    }

    DecodedWav out;
    bool hasFmt = false;
    bool hasData = false;
    while (r.Remaining() >= 8)
    {
        const auto id = r.ReadBytes(4);
        const std::uint32_t chunkSize = r.ReadOr<std::uint32_t>();
        if (r.Failed() || chunkSize > r.Remaining())
        {
            break;
        }
        const auto chunk = r.ReadBytes(chunkSize);
        if ((chunkSize & 1u) != 0u && r.Remaining() >= 1u)
        {
            (void)r.ReadBytes(1);
        }
        if (std::memcmp(id.data(), "fmt ", 4) == 0 && chunk.size() >= 16u)
        {
            std::memcpy(&out.wfx, chunk.data(), std::min<std::size_t>(chunk.size(), sizeof(WAVEFORMATEX)));
            if (out.wfx.wFormatTag == WAVE_FORMAT_PCM || out.wfx.wFormatTag == 3u /*IEEE_FLOAT*/)
            {
                out.wfx.cbSize = 0;
                hasFmt = true;
            }
        }
        else if (std::memcmp(id.data(), "data", 4) == 0 && !chunk.empty())
        {
            out.pcm.assign(chunk.begin(), chunk.end());
            hasData = true;
        }
        if (hasFmt && hasData)
        {
            break;
        }
    }
    if (!hasFmt || !hasData || out.wfx.nAvgBytesPerSec == 0u)
    {
        return std::nullopt;
    }
    out.durationSec =
        std::max(0.05f, static_cast<float>(out.pcm.size()) / static_cast<float>(out.wfx.nAvgBytesPerSec));
    return out;
}

std::optional<DecodedWav> DecodeAudioFileViaMf(const std::filesystem::path& path)
{
    static constexpr GUID kMajorTypeAudio = {
        0x73647561u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
    static constexpr GUID kAudioFormatPcm = {
        0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
    static constexpr GUID kMtMajorType = {
        0x48EBA18Eu, 0xF8C9u, 0x4687u, {0xBFu, 0x11u, 0x0Au, 0x74u, 0xC9u, 0xF9u, 0x6Au, 0x8Fu}};
    static constexpr GUID kMtSubtype = {
        0xF7E34C9Au, 0x42E8u, 0x4714u, {0xB7u, 0x4Bu, 0xCBu, 0x29u, 0xD7u, 0x2Cu, 0x35u, 0xE5u}};
    static constexpr GUID kMtAudioChannels = {
        0x37E48BF5u, 0x645Eu, 0x4C5Bu, {0x89u, 0xDEu, 0xADu, 0xA9u, 0xE2u, 0x9Bu, 0x69u, 0x6Au}};
    static constexpr GUID kMtAudioSamplesPerSec = {
        0x5FAEEAE7u, 0x0290u, 0x4C31u, {0x9Eu, 0x8Au, 0xC5u, 0x34u, 0xF6u, 0x8Du, 0x9Du, 0xBAu}};
    static constexpr GUID kMtAudioBitsPerSample = {
        0xF2DEB57Fu, 0x40FAu, 0x4764u, {0xAAu, 0x33u, 0xEDu, 0x4Fu, 0x2Du, 0x1Fu, 0xF6u, 0x69u}};

    HMODULE mfplat = LoadLibraryW(L"mfplat.dll");
    HMODULE mfread = LoadLibraryW(L"mfreadwrite.dll");
    if (mfplat == nullptr || mfread == nullptr)
    {
        if (mfread != nullptr) FreeLibrary(mfread);
        if (mfplat != nullptr) FreeLibrary(mfplat);
        return std::nullopt;
    }

    using PfnMFStartup = HRESULT(WINAPI*)(ULONG, DWORD);
    using PfnMFShutdown = HRESULT(WINAPI*)();
    using PfnMFCreateMediaType = HRESULT(WINAPI*)(IMFMediaType**);
    using PfnMFCreateSourceReaderFromURL = HRESULT(WINAPI*)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

    const auto pStartup = reinterpret_cast<PfnMFStartup>(GetProcAddress(mfplat, "MFStartup"));
    const auto pShutdown = reinterpret_cast<PfnMFShutdown>(GetProcAddress(mfplat, "MFShutdown"));
    const auto pCreateMt = reinterpret_cast<PfnMFCreateMediaType>(GetProcAddress(mfplat, "MFCreateMediaType"));
    const auto pCreateReader =
        reinterpret_cast<PfnMFCreateSourceReaderFromURL>(GetProcAddress(mfread, "MFCreateSourceReaderFromURL"));
    if (!pStartup || !pShutdown || !pCreateMt || !pCreateReader)
    {
        FreeLibrary(mfread);
        FreeLibrary(mfplat);
        return std::nullopt;
    }

    std::optional<DecodedWav> out;
    if (SUCCEEDED(pStartup(MF_VERSION, MFSTARTUP_NOSOCKET)))
    {
        IMFSourceReader* reader = nullptr;
        if (SUCCEEDED(pCreateReader(path.c_str(), nullptr, &reader)) && reader != nullptr)
        {
            IMFMediaType* partial = nullptr;
            if (SUCCEEDED(pCreateMt(&partial)) && partial != nullptr)
            {
                (void)partial->SetGUID(kMtMajorType, kMajorTypeAudio);
                (void)partial->SetGUID(kMtSubtype, kAudioFormatPcm);
                (void)reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr,
                                                  partial);
                partial->Release();
            }

            IMFMediaType* actual = nullptr;
            if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                                                      &actual)) &&
                actual != nullptr)
            {
                UINT32 ch = 2;
                UINT32 rate = 44100;
                UINT32 bits = 16;
                (void)actual->GetUINT32(kMtAudioChannels, &ch);
                (void)actual->GetUINT32(kMtAudioSamplesPerSec, &rate);
                (void)actual->GetUINT32(kMtAudioBitsPerSample, &bits);
                actual->Release();

                DecodedWav wav{};
                wav.wfx.wFormatTag = WAVE_FORMAT_PCM;
                wav.wfx.nChannels = static_cast<WORD>(std::clamp<UINT32>(ch, 1u, 2u));
                wav.wfx.nSamplesPerSec = std::max<DWORD>(8000u, rate);
                wav.wfx.wBitsPerSample = static_cast<WORD>(bits == 8u ? 8u : 16u);
                wav.wfx.nBlockAlign = static_cast<WORD>((wav.wfx.nChannels * wav.wfx.wBitsPerSample) / 8u);
                wav.wfx.nAvgBytesPerSec = wav.wfx.nSamplesPerSec * wav.wfx.nBlockAlign;

                constexpr std::size_t kMaxBgmPcmBytes = 20u * 1024u * 1024u;
                while (wav.pcm.size() < kMaxBgmPcmBytes)
                {
                    DWORD flags = 0;
                    IMFSample* sample = nullptr;
                    if (FAILED(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0u, nullptr,
                                                  &flags, nullptr, &sample)))
                    {
                        break;
                    }
                    if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0u)
                    {
                        if (sample != nullptr) sample->Release();
                        break;
                    }
                    if (sample != nullptr)
                    {
                        IMFMediaBuffer* buf = nullptr;
                        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf != nullptr)
                        {
                            BYTE* ptr = nullptr;
                            DWORD len = 0;
                            if (SUCCEEDED(buf->Lock(&ptr, nullptr, &len)) && ptr != nullptr && len > 0u)
                            {
                                const std::size_t take =
                                    std::min<std::size_t>(len, kMaxBgmPcmBytes - wav.pcm.size());
                                wav.pcm.insert(wav.pcm.end(), ptr, ptr + take);
                                (void)buf->Unlock();
                            }
                            buf->Release();
                        }
                        sample->Release();
                    }
                }
                if (!wav.pcm.empty() && wav.wfx.nAvgBytesPerSec > 0u)
                {
                    wav.durationSec = static_cast<float>(wav.pcm.size()) / static_cast<float>(wav.wfx.nAvgBytesPerSec);
                    out = std::move(wav);
                }
            }
            reader->Release();
        }
        (void)pShutdown();
    }
    FreeLibrary(mfread);
    FreeLibrary(mfplat);
    return out;
}
} // namespace synaptix::audio::detail
