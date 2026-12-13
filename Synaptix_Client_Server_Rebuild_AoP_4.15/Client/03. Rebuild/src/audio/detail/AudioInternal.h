#pragma once

#include "audio/AudioEngine.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xaudio2.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::audio::detail
{
inline float Clamp01(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }

struct ParsedSoundEntry
{
    std::uint32_t id = 0;
    std::string path;
    bool loop = false;
};

struct DecodedWav
{
    WAVEFORMATEX wfx{};
    std::vector<std::uint8_t> pcm;
    float durationSec = 0.0f;
};

[[nodiscard]] bool TryParseSoundId(std::string_view token, std::uint32_t& out) noexcept;
[[nodiscard]] bool ContainsAsciiCaseInsensitive(std::string_view haystack, std::string_view needleLower) noexcept;
[[nodiscard]] bool EndsWithIgnoreCaseAscii(std::string_view text, std::string_view suffixLower) noexcept;
[[nodiscard]] bool LooksLikeAudioPath(std::string_view token) noexcept;
[[nodiscard]] std::string NormalizeRelativeAssetPath(std::string_view raw);
[[nodiscard]] std::vector<ParsedSoundEntry> ParseSoundListText(std::span<const std::uint8_t> bytes,
                                                               std::string_view sectionHeader, bool acceptLoop);
[[nodiscard]] float ComputeAmbientAttenuation(float dist, float radius, float innerRadius) noexcept;
[[nodiscard]] std::uint32_t HashAmbientPathId(std::string_view normalizedPath) noexcept;
void InsertSortedUnique(std::vector<std::uint32_t>& vec, std::uint32_t id);

[[nodiscard]] std::optional<DecodedWav> DecodeWavFile(const std::filesystem::path& path);
[[nodiscard]] std::optional<DecodedWav> DecodeAudioFileViaMf(const std::filesystem::path& path);
} // namespace synaptix::audio::detail

namespace synaptix::audio
{
struct AudioEngine::XAudio2Backend
{
    struct LiveVoice
    {
        IXAudio2SourceVoice* voice = nullptr;
        std::uint32_t soundId = 0;
        std::uint16_t channels = 1;
        bool loop = false;
        bool isAmbient = false;
        std::uint32_t sampleRate = 44100;
    };

    HMODULE dll = nullptr;
    bool comInitialized = false;
    bool active = false;
    IXAudio2* xaudio = nullptr;
    IXAudio2MasteringVoice* mastering = nullptr;
    std::uint32_t masteringChannels = 2;
    std::unordered_map<std::uint32_t, detail::DecodedWav> decodedCache;
    std::vector<LiveVoice> liveVoices;
    IXAudio2SourceVoice* bgmVoice = nullptr;
    detail::DecodedWav bgmPcm{};
    bool bgmPlaying = false;

    ~XAudio2Backend();

    void Initialize() noexcept;
    void ApplyVoiceMix(IXAudio2SourceVoice* voice, std::uint16_t channels, float gain, float pan) noexcept;
    void ReapFinishedVoices() noexcept;
    bool StopVoiceBySoundId(std::uint32_t soundId) noexcept;
    void UpdateVoiceMix(std::uint32_t soundId, float gain, float pan) noexcept;
    void StealOldestVoice(std::uint32_t preferredSoundId = 0u) noexcept;
    void SubmitSample(std::uint32_t soundId, const detail::DecodedWav& wav, float gain, float pan, bool loop,
                      bool isAmbient = false, float lowPassCutoffHz = 22000.0f,
                      float lowPassOneOverQ = 1.0f) noexcept;
    void ApplyAmbientFilter(float lowPassCutoffHz, float lowPassOneOverQ) noexcept;
    void StartBgm(const std::filesystem::path& fullPath, float volume) noexcept;
    void UpdateBgmVolume(float volume) noexcept;
    void StopBgm() noexcept;
    void Shutdown() noexcept;
};
} // namespace synaptix::audio
