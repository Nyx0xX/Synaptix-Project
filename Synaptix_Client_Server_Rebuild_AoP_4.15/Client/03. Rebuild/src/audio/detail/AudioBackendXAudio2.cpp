#include "audio/detail/AudioInternal.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synaptix::audio
{
AudioEngine::XAudio2Backend::~XAudio2Backend() { Shutdown(); }

void AudioEngine::XAudio2Backend::Initialize() noexcept
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    comInitialized = SUCCEEDED(comHr);

    dll = LoadLibraryW(L"xaudio2_9.dll");
    if (dll == nullptr) dll = LoadLibraryW(L"xaudio2_9redist.dll");
    if (dll == nullptr) dll = LoadLibraryW(L"xaudio2_8.dll");
    if (dll == nullptr)
    {
        return;
    }

    using PfnXAudio2Create = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
    const auto createFn = reinterpret_cast<PfnXAudio2Create>(GetProcAddress(dll, "XAudio2Create"));
    if (createFn == nullptr)
    {
        return;
    }
    if (FAILED(createFn(&xaudio, 0u, XAUDIO2_DEFAULT_PROCESSOR)) || xaudio == nullptr)
    {
        return;
    }
    if (FAILED(xaudio->CreateMasteringVoice(&mastering)) || mastering == nullptr)
    {
        xaudio->Release();
        xaudio = nullptr;
        return;
    }
    XAUDIO2_VOICE_DETAILS details{};
    mastering->GetVoiceDetails(&details);
    masteringChannels = std::max<std::uint32_t>(1u, details.InputChannels);
    active = true;
}

void AudioEngine::XAudio2Backend::ApplyVoiceMix(IXAudio2SourceVoice* voice, std::uint16_t channels, float gain,
                                                float pan) noexcept
{
    if (voice == nullptr || mastering == nullptr)
    {
        return;
    }
    const float clampedPan = std::clamp(pan, -1.0f, 1.0f);
    const float angle = (clampedPan + 1.0f) * 0.78539816f; // [0, pi/2]
    const float lGain = detail::Clamp01(gain) * std::cos(angle);
    const float rGain = detail::Clamp01(gain) * std::sin(angle);
    if (masteringChannels >= 2u && channels <= 2u)
    {
        std::array<float, 4> matrix{};
        if (channels == 1u)
        {
            matrix[0] = lGain;
            matrix[1] = rGain;
        }
        else
        {
            matrix[0] = lGain;
            matrix[3] = rGain;
        }
        (void)voice->SetOutputMatrix(mastering, channels, 2u, matrix.data());
    }
    else
    {
        (void)voice->SetVolume(detail::Clamp01(gain));
    }
}

void AudioEngine::XAudio2Backend::ReapFinishedVoices() noexcept
{
    for (std::size_t i = 0; i < liveVoices.size();)
    {
        IXAudio2SourceVoice* v = liveVoices[i].voice;
        if (v == nullptr)
        {
            liveVoices[i] = liveVoices.back();
            liveVoices.pop_back();
            continue;
        }
        XAUDIO2_VOICE_STATE st{};
        v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued == 0u)
        {
            (void)v->Stop(0u);
            v->DestroyVoice();
            liveVoices[i] = liveVoices.back();
            liveVoices.pop_back();
        }
        else
        {
            ++i;
        }
    }
}

bool AudioEngine::XAudio2Backend::StopVoiceBySoundId(std::uint32_t soundId) noexcept
{
    bool stopped = false;
    for (std::size_t i = 0; i < liveVoices.size();)
    {
        if (liveVoices[i].soundId == soundId)
        {
            if (liveVoices[i].voice != nullptr)
            {
                (void)liveVoices[i].voice->Stop(0u);
                liveVoices[i].voice->DestroyVoice();
            }
            liveVoices[i] = liveVoices.back();
            liveVoices.pop_back();
            stopped = true;
        }
        else
        {
            ++i;
        }
    }
    return stopped;
}

void AudioEngine::XAudio2Backend::UpdateVoiceMix(std::uint32_t soundId, float gain, float pan) noexcept
{
    if (!active || mastering == nullptr)
    {
        return;
    }
    for (const LiveVoice& lv : liveVoices)
    {
        if (lv.soundId == soundId && lv.voice != nullptr)
        {
            ApplyVoiceMix(lv.voice, lv.channels, gain, pan);
        }
    }
}

void AudioEngine::XAudio2Backend::StealOldestVoice(std::uint32_t preferredSoundId) noexcept
{
    if (!active || liveVoices.empty())
    {
        return;
    }
    ReapFinishedVoices();
    if (preferredSoundId != 0u && StopVoiceBySoundId(preferredSoundId))
    {
        return;
    }
    if (liveVoices.size() >= kMaxConcurrentVoices && !liveVoices.empty())
    {
        IXAudio2SourceVoice* v = liveVoices.front().voice;
        if (v != nullptr)
        {
            (void)v->Stop(0u);
            v->DestroyVoice();
        }
        liveVoices.erase(liveVoices.begin());
    }
}

void AudioEngine::XAudio2Backend::SubmitSample(std::uint32_t soundId, const detail::DecodedWav& wav, float gain,
                                               float pan, bool loop, bool isAmbient, float lowPassCutoffHz,
                                               float lowPassOneOverQ) noexcept
{
    if (!active || xaudio == nullptr || mastering == nullptr || wav.pcm.empty())
    {
        return;
    }
    ReapFinishedVoices();
    if (liveVoices.size() >= kMaxConcurrentVoices)
    {
        return;
    }
    IXAudio2SourceVoice* voice = nullptr;
    const UINT32 flags = isAmbient ? XAUDIO2_VOICE_USEFILTER : 0u;
    if (FAILED(xaudio->CreateSourceVoice(&voice, &wav.wfx, flags)) || voice == nullptr)
    {
        return;
    }
    ApplyVoiceMix(voice, wav.wfx.nChannels, gain, pan);
    const std::uint32_t sampleRate = (wav.wfx.nSamplesPerSec > 0u) ? wav.wfx.nSamplesPerSec : 44100u;
    if (isAmbient && lowPassCutoffHz < 20000.0f)
    {
        XAUDIO2_FILTER_PARAMETERS filter{};
        filter.Type = LowPassFilter;
        const float maxHz = static_cast<float>(sampleRate) / 6.0f;
        const float clampedHz = std::clamp(lowPassCutoffHz, 200.0f, (std::max)(200.0f, maxHz));
        const float freq = 2.0f * std::sin(3.14159265f * clampedHz / static_cast<float>(sampleRate));
        filter.Frequency = std::clamp(freq, 0.01f, XAUDIO2_MAX_FILTER_FREQUENCY);
        filter.OneOverQ = std::clamp(lowPassOneOverQ, 0.1f, XAUDIO2_MAX_FILTER_ONEOVERQ);
        (void)voice->SetFilterParameters(&filter);
    }

    XAUDIO2_BUFFER buf{};
    buf.AudioBytes = static_cast<UINT32>(wav.pcm.size());
    buf.pAudioData = wav.pcm.data();
    buf.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0u;
    buf.Flags = loop ? 0u : XAUDIO2_END_OF_STREAM;
    if (FAILED(voice->SubmitSourceBuffer(&buf)) || FAILED(voice->Start(0u)))
    {
        voice->DestroyVoice();
        return;
    }
    liveVoices.push_back(LiveVoice{voice, soundId, wav.wfx.nChannels, loop, isAmbient, sampleRate});
}

void AudioEngine::XAudio2Backend::ApplyAmbientFilter(float lowPassCutoffHz, float lowPassOneOverQ) noexcept
{
    if (!active || mastering == nullptr)
    {
        return;
    }
    for (const LiveVoice& lv : liveVoices)
    {
        if (!lv.isAmbient || lv.voice == nullptr)
        {
            continue;
        }
        XAUDIO2_FILTER_PARAMETERS filter{};
        filter.Type = LowPassFilter;
        if (lowPassCutoffHz >= 20000.0f)
        {
            filter.Frequency = XAUDIO2_MAX_FILTER_FREQUENCY;
            filter.OneOverQ = 1.0f;
        }
        else
        {
            const std::uint32_t sr = (lv.sampleRate > 0u) ? lv.sampleRate : 44100u;
            const float maxHz = static_cast<float>(sr) / 6.0f;
            const float clampedHz = std::clamp(lowPassCutoffHz, 200.0f, (std::max)(200.0f, maxHz));
            const float freq = 2.0f * std::sin(3.14159265f * clampedHz / static_cast<float>(sr));
            filter.Frequency = std::clamp(freq, 0.01f, XAUDIO2_MAX_FILTER_FREQUENCY);
            filter.OneOverQ = std::clamp(lowPassOneOverQ, 0.1f, XAUDIO2_MAX_FILTER_ONEOVERQ);
        }
        (void)lv.voice->SetFilterParameters(&filter);
    }
}

void AudioEngine::XAudio2Backend::StartBgm(const std::filesystem::path& fullPath, float volume) noexcept
{
    StopBgm();
    std::error_code ec;
    if (fullPath.empty() || !std::filesystem::exists(fullPath, ec))
    {
        return;
    }
    auto decoded = detail::DecodeWavFile(fullPath);
    if (!decoded)
    {
        decoded = detail::DecodeAudioFileViaMf(fullPath);
    }
    if (!decoded)
    {
        return;
    }
    bgmPcm = std::move(*decoded);
    if (!active || xaudio == nullptr || bgmPcm.pcm.empty())
    {
        return;
    }
    if (FAILED(xaudio->CreateSourceVoice(&bgmVoice, &bgmPcm.wfx)) || bgmVoice == nullptr)
    {
        bgmVoice = nullptr;
        return;
    }
    (void)bgmVoice->SetVolume(detail::Clamp01(volume));
    XAUDIO2_BUFFER buf{};
    buf.AudioBytes = static_cast<UINT32>(bgmPcm.pcm.size());
    buf.pAudioData = bgmPcm.pcm.data();
    buf.LoopCount = XAUDIO2_LOOP_INFINITE;
    if (FAILED(bgmVoice->SubmitSourceBuffer(&buf)) || FAILED(bgmVoice->Start(0u)))
    {
        bgmVoice->DestroyVoice();
        bgmVoice = nullptr;
        return;
    }
    bgmPlaying = true;
}

void AudioEngine::XAudio2Backend::UpdateBgmVolume(float volume) noexcept
{
    if (bgmVoice != nullptr)
    {
        (void)bgmVoice->SetVolume(detail::Clamp01(volume));
    }
}

void AudioEngine::XAudio2Backend::StopBgm() noexcept
{
    if (bgmVoice != nullptr)
    {
        (void)bgmVoice->Stop(0u);
        bgmVoice->DestroyVoice();
        bgmVoice = nullptr;
    }
    bgmPcm.pcm.clear();
    bgmPlaying = false;
}

void AudioEngine::XAudio2Backend::Shutdown() noexcept
{
    StopBgm();
    for (const LiveVoice& lv : liveVoices)
    {
        if (lv.voice != nullptr)
        {
            (void)lv.voice->Stop(0u);
            lv.voice->DestroyVoice();
        }
    }
    liveVoices.clear();
    if (mastering != nullptr)
    {
        mastering->DestroyVoice();
        mastering = nullptr;
    }
    if (xaudio != nullptr)
    {
        xaudio->Release();
        xaudio = nullptr;
    }
    if (dll != nullptr)
    {
        FreeLibrary(dll);
        dll = nullptr;
    }
    if (comInitialized)
    {
        CoUninitialize();
        comInitialized = false;
    }
    active = false;
}
} // namespace synaptix::audio
