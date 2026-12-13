#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::core
{
struct EngineConfig;
}

namespace synaptix::audio
{
inline constexpr std::uint32_t kMaxConcurrentVoices = 10;
inline constexpr std::uint32_t kMaxSampleCacheEntries = 128;
inline constexpr float kDuplicateSuppressSec = 0.20f;
inline constexpr float kAudioFullGainDist = 75.0f;
inline constexpr float kAudioZeroGainDist = 300.0f;
inline constexpr std::uint32_t kMau156ThrusterLoopSoundId = 101508u;   // 0x18C84 sub_764790 L562475
inline constexpr std::uint32_t kMau156ThrusterBurstSoundId = 101504u;  // 0x18C80 sub_764790 L562492
inline constexpr std::uint32_t kMau156SiegeImpactSoundId = 101505u;    // 0x18C81 sub_764790 L562494

enum class VoicePriority : std::uint8_t
{
    Ambient = 0,  // Environmental loops (lowest, first stolen during mass war)
    Footstep = 1, // Movement footsteps
    Combat = 2,   // Weapon swings, monster voices, non-unique drops
    Skill = 3,    // Skill/Force cast/hit/buff, Animus, MAU, Siege
    Critical = 4, // UI, Nuclear siren/detonation, Transport Ship horn, deaths, unique drops
};

enum class AmbientTimeOfDay : std::uint8_t
{
    Always = 0,    // Active 24h
    DayOnly = 1,   // Active during day [6:00..18:00), smooth dawn/dusk fade
    NightOnly = 2, // Active during night [18:00..6:00), smooth dusk/dawn fade
};

enum class AudioDuckReason : std::uint8_t
{
    None = 0,
    BossSms = 1,
    NuclearWarning = 2,
    PatriarchBroadcast = 3,
    LevelUpFanfare = 4,
    Custom = 5,
    LoadingScreenFade = 6,
};

struct AudioDuckingState
{
    AudioDuckReason reason = AudioDuckReason::None;
    float currentGain = 1.0f;
    float targetGain = 1.0f;
    float holdRemainingSec = 0.0f;
    float attackRatePerSec = 6.0f;
    float releaseRatePerSec = 0.8f;
    bool active = false;
};

enum class AudioEnvironmentZone : std::uint8_t
{
    Outdoor = 0,
    Interior = 1,
    Dungeon = 2,
    CragMine = 3,
};

struct AudioEnvironmentProfile
{
    AudioEnvironmentZone zone = AudioEnvironmentZone::Outdoor;
    float lowPassCutoffHz = 22000.0f;
    float lowPassOneOverQ = 1.0f;
    float rolloffScale = 1.0f;
    float reverbWetMix = 0.05f;
    float ambientGainScale = 1.0f;
    float reverbDecaySec = 0.35f;
};

enum class FootstepSurface : std::uint8_t
{
    Dirt = 0,
    Stone = 1,
    Metal = 2,
    Water = 3,
    Grass = 4,
};

enum class CombatBgmState : std::uint8_t
{
    Calm = 0,
    Engaging = 1,
    Active = 2,
    CoolingDown = 3,
};

struct CombatBgmConfig
{
    float engageCrossfadeSec = 0.10f;
    float outOfCombatCooldownSec = 18.0f;
    float returnCrossfadeSec = 4.0f;
    float intensityDecayPerSec = 0.12f;
    float aggroTriggerThreshold = 0.25f;
};

struct CombatBgmStatus
{
    CombatBgmState state = CombatBgmState::Calm;
    float intensity = 0.0f;
    float cooldownRemainingSec = 0.0f;
    float battleCrossfade = 0.0f;
    std::uint32_t nearbyHostiles = 0;
};

enum class WeatherAudioType : std::uint8_t
{
    Clear = 0,
    Rain = 1,
    Snow = 2,
    Wind = 3,
    Ash = 4,
};

struct WeatherAudioState
{
    WeatherAudioType type = WeatherAudioType::Clear;
    float targetIntensity = 0.0f;
    float currentIntensity = 0.0f;
    float effectiveGain = 0.0f;
    float rampRatePerSec = 0.65f;
    std::uint32_t activeWaveId = 0;
    bool playing = false;
};

enum class SocialNotificationSound : std::uint8_t
{
    WhisperChime = 0,
    PartyAlert = 1,
    GuildAlert = 2,
    RaceOrderAlert = 3,
    BriefingAlert = 4,
    EmotionMark = 5,
    MonsterMark = 6,
};

struct OptionAudioProfile
{
    float masterVolume = 1.0f;
    float bgmVolume = 0.8f;
    float sfxVolume = 0.9f;
    float ambientVolume = 0.7f;
    bool masterMuted = false;
    bool bgmMuted = false;
    bool sfxMuted = false;
    bool ambientMuted = false;
    bool muteWhisperChime = false;
    bool muteSocialAlerts = false;
};

// R3-clean EventSound.edf runtime cue descriptor (sub_5DA900 / sub_5DAA80; zero data/* include in audio).
struct EventSoundCueEntry
{
    std::uint32_t eventCode = 0;
    std::uint32_t soundId = 0;
    std::string relativePath{};
    float volumeScale = 1.0f;
    bool is3d = false;
    bool duckBgm = false;
};

// R3-clean RTMovie .cam cutscene sound cue descriptor (sub_8BEF40 / sub_8BE550 / sub_8BD3D0; zero assets/* include).
struct MovieSoundCue
{
    float triggerFrame = 0.0f;     // Trigger frame on 30 FPS RTMovie timeline (*frame)
    std::uint32_t soundId = 0;     // WaveList.spt ID (or 0 to auto-hash wavPath)
    std::string wavPath{};         // Relative .wav path from .cam "wav" token
    float wavDist = 200.0f;        // Spatial radius from .cam "wav_dist" (native default 200.0f)
    core::Vec3 position{};         // World position for 3D cutscene cues
    bool is3d = false;             // True -> 3D spatial voice; false -> 2D cutscene voice
    bool loopWhileInRange = false; // True -> actor-attached continuous wav (sub_8BE550)
    bool fired = false;            // Runtime cursor state for one-shot timeline cues
};

enum class TutorialCueKind : std::uint8_t
{
    StepStart = 0,
    ObjectiveHit = 1,
    StepComplete = 2,
    HintNotice = 3,
    TutorialClear = 4,
};

enum class GroundItemCueKind : std::uint8_t
{
    DropStandard = 0,
    DropRareOrGold = 1,
    DropUnique = 2,
    LootHighlight = 3,
    PickupConfirm = 4,
};

enum class SwordTraceSwingMaterial : std::uint8_t
{
    Flesh = 0,
    Mechanic = 1,
    Mutant = 2,
    Shell = 3,
};

enum class QbiPromptCueKind : std::uint8_t
{
    NodeOpen = 0,
    TargetPulse = 1,
    NodeAdvance = 2,
    NodeDismiss = 3,
    PromptAlert = 4,
};

enum class OreInventoryCueKind : std::uint8_t
{
    SelectSlot = 0,
    SplitStack = 1,
    MoveOrMerge = 2,
    ProcessStart = 3,
    ProcessResult = 4,
    InventoryFull = 5,
};

enum class CashShopBasketCueKind : std::uint8_t
{
    AddItem = 0,
    RemoveItem = 1,
    CheckoutSuccess = 2,
    GiftSent = 3,
    CheckoutDenied = 4,
};

enum class QbiCursorCueKind : std::uint8_t
{
    ShowPointer = 0,
    TargetHover = 1,
    ClickConfirm = 2,
    StepMismatch = 3,
};

struct NpcActionSoundSlot
{
    std::int32_t slot = -1;
    std::uint32_t packedSlotKey = 0;
    std::uint32_t soundId = 0;
    bool loop = false;
    bool valid = false;
};

struct TrapActionAudioCue
{
    std::uint32_t nextActionId = 0;
    std::uint8_t trapState = 0;
    std::uint32_t soundId = 0;
    bool matched = false;
};

struct AudioStats
{
    std::uint32_t activeVoices = 0;
    std::uint64_t voicesStolen = 0;
    std::string bgmTrackName;
    float duckGain = 1.0f;
    AudioEnvironmentZone envZone = AudioEnvironmentZone::Outdoor;
    bool xaudioReady = false;
    FootstepSurface lastFootstepSurface = FootstepSurface::Dirt;
    CombatBgmState combatBgmState = CombatBgmState::Calm;
    float combatIntensity = 0.0f;
    WeatherAudioType weatherType = WeatherAudioType::Clear;
    float weatherGain = 0.0f;
};

[[nodiscard]] const char* FootstepSurfaceName(FootstepSurface surface) noexcept;
[[nodiscard]] const char* EnvironmentZoneName(AudioEnvironmentZone zone) noexcept;
[[nodiscard]] const char* WeatherAudioTypeName(WeatherAudioType type) noexcept;

// 1:1 native RF Online 4.15 WaveList.spt UI/System SFX IDs verified against RF_Online_415.bin.c (sub_8A73C0).
enum class UiSoundId : std::uint32_t
{
    WindowOpen = 273000,      // 0x42A68 -> Snd/Interface/Winopen_00.wav
    WindowClose = 273001,     // 0x42A69 -> Snd/Interface/Winopen_00.wav
    ButtonClick = 273002,     // 0x42A6A -> Snd/Interface/Button_00.wav
    EquipItem = 273003,       // 0x42A6B -> Snd/Interface/Itemputting_00.wav
    ItemHold = 273004,        // 0x42A6C -> Snd/Interface/Itemhold_00.wav
    HotbarAssign = 273005,    // 0x42A6D -> Snd/Interface/Reductin_00.wav
    ActionDenied = 273006,    // 0x42A6E -> Snd/Interface/False_00.wav
    HotbarUse = 273007,       // 0x42A6F -> Snd/Interface/REDUCTIONUSE_00.WAV
    LootItem = 273008,        // 0x42A70 -> Snd/Interface/item_00.wav
    UpgradeSuccess = 273009,  // 0x42A71 -> Snd/Interface/MAKE_SUCCESS_00.WAV
    UpgradeFail = 273010,     // 0x42A72 -> Snd/Interface/False_00.wav
    CraftSuccess = 273011,    // 0x42A73 -> Snd/Interface/MAKE_SUCCESS_00.WAV
    CraftFail = 273012,       // 0x42A74 -> Snd/Interface/False_00.wav
    TradeOrInvite = 273013,   // 0x42A75 -> Snd/Interface/message_00.WAV
    GmNotice = 273014,        // 0x42A76 -> Snd/Interface/message_01.WAV
    SlotSelect = 273015,      // 0x42A77 -> Snd/Interface/Button_01.wav
    ConfirmOk = 273016,       // 0x42A78 -> Snd/Interface/Button_01.wav
    CancelBack = 273017,      // 0x42A79 -> Snd/Interface/Button_04.wav
    DropUniqueItem = 273018,  // 0x42A7A -> Snd/itemdown/uikdown_04.wav
    DropArmor = 273019,       // 0x42A7B -> Snd/itemdown/uikdown_00.wav
    DropWeapon = 273020,      // 0x42A7C -> Snd/itemdown/uikdown_00.wav
    DropConsumable = 273021,  // 0x42A7D -> Snd/itemdown/item_00.wav
    DropMiscItem = 273022,    // 0x42A7E -> Snd/itemdown/bookdown_00.wav
    DropForceScroll = 273023, // 0x42A7F -> Snd/itemdown/bookdown_00.wav
    BriefingNotice = 273024,  // 0x42A80 -> Snd/Interface/message_01.WAV
    RareLootItem = 273025,    // 0x42A81 -> Snd/itemdown/uikdown_06.wav
    CombineSuccess = 273026,     // 0x42A82 -> Snd/Interface/MAKE_SUCCESS_00.WAV
    CombineFail = 273027,        // 0x42A83 -> Snd/Interface/False_00.wav
    TransportShipDepart = 2744021, // WaveList.spt departure broadcast (fallback Snd/ambience/Ship_00.wav)
    TransportShipArrive = 2744022, // WaveList.spt arrival broadcast (fallback Snd/ambience/Ship_01.wav)
    MessengerAlert = 2744054,    // 0x29DEF6 -> Snd/Interface/Messenger_00.wav
    EventNotice = 2744056,       // Snd/Interface/EventMessage_00.wav
    EventNoticeAlt = 2744058,    // Snd/Interface/EventMessage_01.wav
    LevelUp = 277015,         // 0x43A17 -> Snd/Character/Levelup/BLV_00.WAV (Bellato default)
    LevelUpBellato = 277015,  // 0x43A17 -> Snd/Character/Levelup/BLV_00.WAV
    LevelUpCora = 277018,     // 0x43A1A -> Snd/Character/Levelup/CLV_00.WAV
    LevelUpAccretia = 277021, // 0x43A1D -> Snd/Character/Levelup/ALV_00.WAV
    ClassChangeBellato = 277022,  // WaveList.spt -> Snd/Character/Levelup/BLV_00.WAV
    ClassChangeCora = 277023,     // WaveList.spt -> Snd/Character/Levelup/cLV_00.WAV
    ClassChangeAccretia = 277024, // WaveList.spt -> Snd/Character/Levelup/aLV_00.WAV
    NuclearWarning = 277034,  // 0x43A2A sub_8A73C0 L293755 -> Snd/Character/Newclear/Radar_00.wav
    NuclearLaunch = 277036,   // 0x43A2C sub_8A73C0 L293722 -> Snd/Character/Newclear/Missile_00.wav
    NuclearImpact = 277038,   // 0x43A2E sub_8A73C0 L293738 -> Snd/Character/Newclear/Newclear_00.wav
    EmotionMark = 277095,     // sub_45E070 L182352 -> Snd/Interface/EmotionMarking_00.wav
    MonsterMark = 277096,     // sub_45E070 L182352 -> Snd/Interface/MonsterMarking_00.wav
    PartyTargetMark = 277110, // 0x43A76 -> Snd/Interface/Trackthing_00.wav
    QuestComplete = 278120,   // WaveList.spt -> Snd/event/Gold/Prize.wav
    CashShopSuccess = 278125, // WaveList.spt -> Snd/event/Gold/Box_Big.wav
    ExchangeSuccess = 278140, // WaveList.spt -> Snd/event/Gold/Draw.wav
    AutoMineDrill = 261400,   // WaveList.spt -> Snd/Weapon/mining/Mining_00.WAV
    AutoMineExtract = 261403, // WaveList.spt -> Snd/Weapon/mining/Mining_00.WAV
    SiegeModeEnter = 2743000, // WaveList.spt -> Snd/Cskill/S_mode/ACCRETIA_SIEGE_READY_01.wav
    SiegeModeExit = 2743015,  // WaveList.spt -> Snd/Cskill/S_mode/ACCRETIA_SIEGE_TAKEUP_01.wav
    SiegeModeAttack = 0x30010EC0u, // WaveList.spt -> Snd/Cskill/S_mode/ACCRETIA_SIEGE_ATTACK_01.wav
    GuildWarStart = 0x50FF1000u,   // WaveList.spt -> Snd/event/Battle/Battle_00.wav
    GuildWarScore = 0x50FF1001u,   // WaveList.spt -> Snd/event/Battle/Battle_01.wav
    GuildWarEnd = 0x50FF1002u,     // WaveList.spt -> Snd/event/Battle/Battle_02.wav
    GuildWarAlert = 0x50FF1003u    // WaveList.spt -> Snd/event/Battle/Battle_03.wav
};

struct WaveEntry
{
    std::uint32_t id = 0;
    std::string path;
    bool loop = false;
    bool existsOnDisk = false;
};

// 1:1 .EBP SoundEntitiesList emitter descriptor (sub_8E5840 / sub_902B70 sphere / sub_902D70 oriented box).
struct AmbientEmitter
{
    std::uint32_t soundId = 0;
    core::Vec3 position{};
    float radius = 150.0f;
    bool loop = true;
    float innerRadius = 0.0f;      // EbpSoundPlacement::attn (inner full-volume radius; 0 = default 25% of radius)
    bool isBox = false;            // (EbpSoundPlacement::flag & 1) == 0 -> oriented box, else sphere
    core::Vec3 boxHalfExtents{};   // EbpSoundPlacement::boxScale
    float boxAttn = 0.0f;          // EbpSoundPlacement::boxAttn in [0, 1]
    float boxRotX = 0.0f;          // EbpSoundPlacement::boxRotX (radians)
    float boxRotY = 0.0f;          // EbpSoundPlacement::boxRotY (radians)
    float eventIntervalSec = 0.0f; // EbpSoundPlacement::eventTime (>0 triggers periodic one-shot while in range)
    std::string relativePath{};    // Optional direct sound path from EbpFile::soundNames[soundDefId]
    AmbientTimeOfDay timeOfDay = AmbientTimeOfDay::Always; // Day/Night ambient loop gating (EBP flag bits 0x10/0x20)
};

// R3-clean descriptor matching assets::EbpSoundPlacement (zero assets/* include in audio).
struct EbpSoundSourceDesc
{
    std::uint16_t soundDefId = 0;
    std::uint16_t eventTime = 0;
    std::uint32_t flag = 0;
    float scale = 0.0f;
    float attn = 0.0f;
    std::array<float, 3> pos{};
    std::array<float, 3> boxScale{};
    float boxAttn = 0.0f;
    float boxRotX = 0.0f;
    float boxRotY = 0.0f;
};

// Matches assets::MapHelperFlags::kMapHelperMusic / kMapHelperInterior (sub_8F4050).
inline constexpr std::uint32_t kMapMusicZoneFlag = 1u << 0;
inline constexpr std::uint32_t kMapInteriorZoneFlag = 1u << 2;

struct MapMusicZoneDesc
{
    std::int32_t musicId = 0;
    bool containsPlayer = false;
    bool isInterior = false;
    std::string zoneName{};
};

struct ActiveVoice
{
    std::uint32_t soundId = 0;
    float gain = 1.0f;
    float remainingSec = 0.0f;
    bool is3d = false;
    bool highPriority = false;
    bool loop = false;
    bool isAmbient = false;
    float distance = 0.0f;
    float startedAtSec = 0.0f;
    VoicePriority priority = VoicePriority::Combat;
};

struct AudioMetrics
{
    std::uint64_t voicesTriggered = 0;
    std::uint64_t voicesCulledByCap = 0;
    std::uint64_t voicesCulledByDuplicate = 0;
    std::uint64_t voicesCulledByDistance = 0;
    std::uint64_t voicesStolen = 0;
    std::uint32_t activeVoices = 0;
    std::uint32_t cachedSamples = 0;
};

// Non-blocking audio engine with 128-slot lazy cache, 10-voice spatial pool, and BGM zone/battle cross-fade.
class AudioEngine
{
public:
    explicit AudioEngine(std::filesystem::path assetRoot = {}) noexcept;
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    void SetAssetRoot(std::filesystem::path root);
    void SetAudioDeviceAvailable(bool available) noexcept { deviceAvailable_ = available; }
    [[nodiscard]] bool IsDeviceAvailable() const noexcept { return deviceAvailable_; }
    [[nodiscard]] bool IsXAudio2Active() const noexcept;
    [[nodiscard]] std::uint32_t MasteringChannels() const noexcept;
    [[nodiscard]] bool IsBgmVoicePlaying() const noexcept;
    [[nodiscard]] std::uint32_t DecodedBgmBytes() const noexcept;
    void SetListenerPose(const core::Vec3& pos, const core::Vec3& right) noexcept;
    [[nodiscard]] core::Vec3 ListenerPosition() const noexcept { return listenerPos_; }
    [[nodiscard]] float LastStereoPan() const noexcept { return lastStereoPan_; }
    [[nodiscard]] static float ComputeStereoPan(const core::Vec3& listenerPos, const core::Vec3& listenerRight,
                                                const core::Vec3& soundPos) noexcept;

    void SetMuted(bool muted) noexcept;
    [[nodiscard]] bool IsMuted() const noexcept { return muted_; }
    void SetMusicMuted(bool muted) noexcept;
    [[nodiscard]] bool IsMusicMuted() const noexcept { return musicMuted_; }
    void SetSfxMuted(bool muted) noexcept;
    [[nodiscard]] bool IsSfxMuted() const noexcept { return sfxMuted_; }
    void SetAmbientMuted(bool muted) noexcept;
    [[nodiscard]] bool IsAmbientMuted() const noexcept { return ambientMuted_; }
    void SetMasterVolume(float vol) noexcept;
    void SetMusicVolume(float vol) noexcept;
    void SetSfxVolume(float vol) noexcept;
    void SetAmbientVolume(float vol) noexcept;
    [[nodiscard]] float MasterVolume() const noexcept { return masterVol_; }
    [[nodiscard]] float MusicVolume() const noexcept { return musicVol_; }
    [[nodiscard]] float SfxVolume() const noexcept { return sfxVol_; }
    [[nodiscard]] float AmbientVolume() const noexcept { return ambientVol_; }
    [[nodiscard]] float EffectiveMusicGain() const noexcept;
    [[nodiscard]] float EffectiveSfxGain() const noexcept;
    [[nodiscard]] float EffectiveAmbientGain() const noexcept;
    void ApplyEngineConfig(const core::EngineConfig& config) noexcept;
    void ExportAudioConfig(core::EngineConfig& outConfig) const noexcept;
    void ApplyOptionAudioProfile(const OptionAudioProfile& profile) noexcept;
    [[nodiscard]] OptionAudioProfile ExportOptionAudioProfile() const noexcept;

    void SetWorldTimeOfDay(float hour24) noexcept;
    [[nodiscard]] float WorldTimeOfDay() const noexcept { return worldHour24_; }
    [[nodiscard]] bool IsNightTime() const noexcept;
    [[nodiscard]] float AmbientDayBlend() const noexcept;

    void TriggerBgmDuck(AudioDuckReason reason) noexcept;
    void TriggerBgmDuck(float targetGain, float holdSec, float attackSec = 0.15f, float releaseSec = 1.2f,
                        AudioDuckReason reason = AudioDuckReason::Custom) noexcept;
    void ClearBgmDuck() noexcept;
    void SetScreenFadeDucking(float fadeAlpha) noexcept;
    void BeginLoadingScreenDuck(float holdSec = 3.0f) noexcept;
    void EndLoadingScreenDuck() noexcept;
    [[nodiscard]] float ScreenFadeAudioGain() const noexcept { return screenFadeGain_; }
    [[nodiscard]] const AudioDuckingState& DuckingState() const noexcept { return ducking_; }
    [[nodiscard]] float EffectiveBgmDuckGain() const noexcept { return ducking_.currentGain; }

    [[nodiscard]] static AudioEnvironmentProfile GetEnvironmentProfile(AudioEnvironmentZone zone) noexcept;
    [[nodiscard]] static AudioEnvironmentZone ClassifyEnvironmentZone(std::uint16_t mapIndex, bool isInterior,
                                                                      std::string_view zoneName = {}) noexcept;
    void SetEnvironmentZone(AudioEnvironmentZone zone) noexcept;
    [[nodiscard]] AudioEnvironmentZone EnvironmentZone() const noexcept { return envZone_; }
    [[nodiscard]] AudioEnvironmentProfile ActiveEnvironmentProfile() const noexcept;
    [[nodiscard]] static float ComputeEnvironmentalAttenuation(const AmbientEmitter& emitter,
                                                               const core::Vec3& listenerPos,
                                                               const AudioEnvironmentProfile& profile) noexcept;

    void RegisterWave(std::uint32_t id, std::string_view relativePath, bool loop = false);
    void RegisterBgm(std::uint32_t id, std::string_view relativePath);
    std::size_t LoadInstallSoundLists();
    [[nodiscard]] std::size_t RegisteredWaveCount() const noexcept { return waves_.size(); }
    [[nodiscard]] std::size_t RegisteredBgmCount() const noexcept { return bgms_.size(); }
    [[nodiscard]] bool IsWaveLooping(std::uint32_t id) const noexcept;
    [[nodiscard]] std::uint32_t ActiveLoopingVoiceCount() const noexcept;
    [[nodiscard]] bool ResolveAndCacheSample(std::uint32_t id);

    void PlayTitleBgm();
    void SetZoneBgm(std::uint16_t mapIndex, bool inTownBox);
    void NotifyCombatAction();
    void SetCombatBgmConfig(const CombatBgmConfig& config) noexcept;
    [[nodiscard]] const CombatBgmConfig& GetCombatBgmConfig() const noexcept { return combatBgmConfig_; }
    [[nodiscard]] const CombatBgmStatus& CombatBgm() const noexcept { return combatBgm_; }
    void NotifyCombatIntensity(float intensityDelta, std::uint32_t nearbyHostiles = 1u);
    void ExitCombatSmoothly(float overrideCooldownSec = 0.0f) noexcept;

    void SetWeatherAudio(WeatherAudioType type, float intensity, float rampSec = 1.5f) noexcept;
    [[nodiscard]] const WeatherAudioState& WeatherAudio() const noexcept { return weather_; }
    [[nodiscard]] static float WeatherZoneMultiplier(WeatherAudioType type, AudioEnvironmentZone zone) noexcept;
    [[nodiscard]] static std::uint32_t ResolveWeatherWaveId(WeatherAudioType type) noexcept;

    [[nodiscard]] std::int32_t ActiveMapMusicZoneId() const noexcept { return activeMusicZoneId_; }

    // Accepts synaptix::assets::MapHelperSpt or std::span/vector of MapHelperRecord (R3-clean, zero assets/* include).
    template <typename MapHelpersT>
    bool UpdateMapMusicZone(const core::Vec3& playerPos, const MapHelpersT& mapHelpers)
    {
        const auto collect = [&](const auto& records)
        {
            std::vector<MapMusicZoneDesc> zones;
            zones.reserve(records.size());
            for (const auto& rec : records)
            {
                if ((rec.flags & kMapMusicZoneFlag) == 0u)
                {
                    continue;
                }
                const bool inside = rec.ContainsPoint(playerPos);
                const bool interior = (rec.flags & kMapInteriorZoneFlag) != 0u;
                std::string zName;
                if constexpr (requires { rec.name; })
                {
                    zName = rec.name;
                }
                zones.push_back(MapMusicZoneDesc{rec.id, inside, interior, std::move(zName)});
            }
            return UpdateMapMusicZoneFromRecords(zones);
        };
        if constexpr (requires { mapHelpers.records; })
        {
            return collect(mapHelpers.records);
        }
        else
        {
            return collect(mapHelpers);
        }
    }
    bool UpdateMapMusicZoneFromRecords(std::span<const MapMusicZoneDesc> zones);

    bool PlayUiSound(UiSoundId id, float nowSec);
    bool PlayWindowSound(bool open, float nowSec);
    bool PlayEquipSound(bool equip, float nowSec);
    bool PlayUpgradeSound(bool success, float nowSec);
    bool PlayCraftSound(bool success, float nowSec);
    bool PlayCombineSound(bool success, float nowSec);
    bool PlayLevelUpSound(std::uint8_t raceCode, float nowSec);
    bool PlayTradeSound(bool completed, float nowSec);
    bool PlayUtsChimeSound(bool completed, float nowSec);
    bool PlayMailChimeSound(float nowSec);
    bool PlayLootSound(bool rare, float nowSec);
    bool PlayItemDropSound(std::uint8_t itemTableCode, bool isUnique, const core::Vec3& pos,
                           const core::Vec3& listenerPos, float nowSec);
    bool Play3dSound(std::uint32_t soundId, const core::Vec3& emitterPos, const core::Vec3& listenerPos,
                     float nowSec, float durationSec = 0.65f, bool highPriority = false);
    bool Play3dSoundWithPriority(std::uint32_t soundId, const core::Vec3& emitterPos, const core::Vec3& listenerPos,
                                 float nowSec, float durationSec, VoicePriority priority);
    bool PlayWeaponSwingSound(std::uint8_t weaponType, const core::Vec3& pos, const core::Vec3& listenerPos,
                              float nowSec);
    bool PlaySkillCastSound(std::uint32_t skillCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                            float nowSec);
    bool PlaySkillHitSound(std::uint32_t skillCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                           float nowSec);
    bool PlayForceCastSound(std::uint32_t forceCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                            float nowSec);
    bool PlayForceBuffSound(std::uint32_t forceCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                            float nowSec);
    bool PlayMonsterVoiceSound(std::uint32_t monsterModelCode, std::uint8_t kind, const core::Vec3& pos,
                               const core::Vec3& listenerPos, float nowSec);
    bool PlayFootstepSound(bool running, bool inWater, const core::Vec3& pos, const core::Vec3& listenerPos,
                           float nowSec);
    bool PlaySurfaceFootstepSound(FootstepSurface surface, bool running, const core::Vec3& pos,
                                  const core::Vec3& listenerPos, float nowSec);
    bool PlayFootstepForMaterial(std::string_view materialOrTextureName, bool running, bool inWater,
                                 const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec);
    [[nodiscard]] static FootstepSurface ClassifyFootstepSurface(
        std::string_view materialOrTextureName, std::uint16_t mapIndex = 0u, bool inWater = false,
        AudioEnvironmentZone envZone = AudioEnvironmentZone::Outdoor) noexcept;
    [[nodiscard]] std::uint32_t ResolveFootstepSoundId(FootstepSurface surface, bool running) const noexcept;
    [[nodiscard]] FootstepSurface LastFootstepSurface() const noexcept { return lastFootstepSurface_; }
    bool PlayMountSound(std::uint8_t raceCode, std::uint8_t kind, const core::Vec3& pos,
                        const core::Vec3& listenerPos, float nowSec);
    bool PlayAnimusSound(std::uint8_t animusType, std::uint8_t kind, const core::Vec3& pos,
                         const core::Vec3& listenerPos, float nowSec);
    bool PlayMauSound(std::uint8_t unitClass, std::uint8_t kind, const core::Vec3& pos,
                      const core::Vec3& listenerPos, float nowSec);
    bool PlaySiegeSound(std::uint8_t kind, const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec);
    bool PlayNuclearSirenSound(std::uint8_t phase, float nowSec);
    bool PlayBossSmsSound(float nowSec);
    bool PlayPatriarchBroadcastSound(float nowSec);
    bool PlayClassChangeSound(std::uint8_t raceCode, float nowSec);
    bool PlayQuestCompleteSound(float nowSec);
    bool PlayGuildWarSound(std::uint8_t phase, float nowSec);
    bool PlaySiegeModeSound(std::uint8_t phase, float nowSec);
    bool PlaySiegeModeSound(std::uint8_t phase, const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec);
    bool PlayAutoMineSound(std::uint8_t phase, float nowSec);
    bool PlayAutoMineSound(std::uint8_t phase, const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec);
    bool PlayCashShopSound(bool success, float nowSec);
    bool PlayExchangeSound(bool success, float nowSec);
    bool PlaySocialNotificationSound(SocialNotificationSound kind, float nowSec);
    bool PlayEmoteSound(std::uint8_t raceSexCode, std::uint8_t emoteIndex, float nowSec, std::uint8_t variant = 0u);
    bool PlayEmoteSound(std::uint8_t raceSexCode, std::uint8_t emoteIndex, const core::Vec3& pos,
                        const core::Vec3& listenerPos, float nowSec, std::uint8_t variant = 0u);
    bool PlayTransportShipHornSound(bool departing, float nowSec);
    bool PlayTransportShipHornSound(bool departing, const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec);
    [[nodiscard]] std::uint32_t ResolveWeaponSwingSoundId(std::uint8_t weaponType) const noexcept;
    [[nodiscard]] std::uint32_t ResolveSkillCastSoundId(std::uint32_t skillCode) const noexcept;
    [[nodiscard]] std::uint32_t ResolveSkillHitSoundId(std::uint32_t skillCode) const noexcept;
    [[nodiscard]] std::uint32_t ResolveForceCastSoundId(std::uint32_t forceCode) const noexcept;
    [[nodiscard]] std::uint32_t ResolveForceBuffSoundId(std::uint32_t forceCode) const noexcept;
    [[nodiscard]] std::uint32_t ResolveMonsterVoiceSoundId(std::uint32_t monsterModelCode,
                                                           std::uint8_t kind) const noexcept;
    [[nodiscard]] std::uint32_t ResolveFootstepSoundId(bool running, bool inWater) const noexcept;
    [[nodiscard]] std::uint32_t ResolveMountSoundId(std::uint8_t raceCode, std::uint8_t kind) const noexcept;
    [[nodiscard]] std::uint32_t ResolveAnimusSoundId(std::uint8_t animusType, std::uint8_t kind) const noexcept;
    [[nodiscard]] std::uint32_t ResolveMauSoundId(std::uint8_t unitClass, std::uint8_t kind) const noexcept;
    [[nodiscard]] std::uint32_t ResolveSiegeSoundId(std::uint8_t kind) const noexcept;
    [[nodiscard]] std::uint32_t ResolveNuclearSoundId(std::uint8_t phase) const noexcept;
    [[nodiscard]] std::uint32_t ResolveLevelUpSoundId(std::uint8_t raceCode) const noexcept;
    [[nodiscard]] std::uint32_t ResolveClassChangeSoundId(std::uint8_t raceCode) const noexcept;
    [[nodiscard]] std::uint32_t ResolveQuestCompleteSoundId() const noexcept;
    [[nodiscard]] std::uint32_t ResolveGuildWarSoundId(std::uint8_t phase) const noexcept;
    [[nodiscard]] std::uint32_t ResolveSiegeModeSoundId(std::uint8_t phase) const noexcept;
    [[nodiscard]] std::uint32_t ResolveAutoMineSoundId(std::uint8_t phase) const noexcept;
    [[nodiscard]] std::uint32_t ResolveCashShopSoundId(bool success) const noexcept;
    [[nodiscard]] std::uint32_t ResolveExchangeSoundId(bool success) const noexcept;
    [[nodiscard]] std::uint32_t ResolveSocialNotificationSoundId(SocialNotificationSound kind) const noexcept;
    [[nodiscard]] std::uint32_t ResolveEmoteSoundId(std::uint8_t raceSexCode, std::uint8_t emoteIndex,
                                                    std::uint8_t variant = 0u) const noexcept;
    [[nodiscard]] std::uint32_t ResolveTransportShipHornSoundId(bool departing) const noexcept;
    [[nodiscard]] std::uint32_t LastTriggeredSoundId() const noexcept { return lastTriggeredSoundId_; }
    [[nodiscard]] std::uint32_t ActiveVoiceCountAtPriority(VoicePriority priority) const noexcept;

    // Wave 8: EventSound.edf runtime sound cue dispatch (sub_5DA900 / sub_5DAA80).
    void RegisterEventSoundCue(const EventSoundCueEntry& entry);
    void LoadEventSoundCues(std::span<const EventSoundCueEntry> entries);
    void ClearEventSoundCues() noexcept;
    [[nodiscard]] std::size_t RegisteredEventSoundCueCount() const noexcept { return eventSoundCues_.size(); }
    [[nodiscard]] std::optional<EventSoundCueEntry> FindEventSoundCue(std::uint32_t eventCode) const;
    bool DispatchEventSoundCue(std::uint32_t eventCode, float nowSec, bool localFullVolume = true);
    bool DispatchEventSoundCue3d(std::uint32_t eventCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                                 float nowSec);

    // R3-clean duck-typed adapter for data::EventSoundTable without including data/* in audio.
    template <typename EventSoundTableT>
    std::size_t BindEventSoundTable(const EventSoundTableT& table)
    {
        const auto bindRecords = [&](const auto& records) -> std::size_t
        {
            std::vector<EventSoundCueEntry> cues;
            cues.reserve(records.size());
            for (const auto& rec : records)
            {
                EventSoundCueEntry entry{};
                if constexpr (requires { rec.eventCode; })
                {
                    entry.eventCode = static_cast<std::uint32_t>(rec.eventCode);
                }
                else if constexpr (requires { rec.index; })
                {
                    entry.eventCode = static_cast<std::uint32_t>(rec.index);
                }
                else if constexpr (requires { rec.id; })
                {
                    entry.eventCode = static_cast<std::uint32_t>(rec.id);
                }
                if constexpr (requires { rec.soundId; })
                {
                    entry.soundId = static_cast<std::uint32_t>(rec.soundId);
                }
                else if constexpr (requires { rec.waveId; })
                {
                    entry.soundId = static_cast<std::uint32_t>(rec.waveId);
                }
                if constexpr (requires { rec.relativePath; })
                {
                    entry.relativePath = rec.relativePath;
                }
                else if constexpr (requires { rec.soundPath; })
                {
                    entry.relativePath = rec.soundPath;
                }
                else if constexpr (requires { rec.wavPath; })
                {
                    entry.relativePath = rec.wavPath;
                }
                if constexpr (requires { rec.volumeScale; })
                {
                    entry.volumeScale = static_cast<float>(rec.volumeScale);
                }
                if constexpr (requires { rec.is3d; })
                {
                    entry.is3d = static_cast<bool>(rec.is3d);
                }
                if constexpr (requires { rec.duckBgm; })
                {
                    entry.duckBgm = static_cast<bool>(rec.duckBgm);
                }
                cues.push_back(std::move(entry));
            }
            LoadEventSoundCues(cues);
            return cues.size();
        };
        if constexpr (requires { table.records; })
        {
            return bindRecords(table.records);
        }
        else if constexpr (requires { table.entries; })
        {
            return bindRecords(table.entries);
        }
        else
        {
            return bindRecords(table);
        }
    }

    // Wave 8: RTMovie .cam cutscene sound cue hooks (sub_8BEF40 / sub_8BE550 / sub_8BD3D0).
    void LoadMovieSoundCues(std::span<const MovieSoundCue> cues);
    void ResetMovieSoundCues() noexcept;
    void ClearMovieSoundCues() noexcept;
    [[nodiscard]] std::size_t MovieSoundCueCount() const noexcept { return movieSoundCues_.size(); }
    [[nodiscard]] std::uint32_t FiredMovieSoundCueCount() const noexcept;
    std::uint32_t StepMovieSoundCues(float movieFrame30Fps, const core::Vec3& listenerPos, float nowSec);
    std::uint32_t StepMovieSoundCuesAtTime(float movieTimeSec, const core::Vec3& listenerPos, float nowSec);

    // Wave 9: CGP_Tutorial (sub_54AA70), CChatBubble (sub_44CB40), CGroundItem (sub_46E730),
    //         CSwordTrace (sub_8C6270), and QBI prompt (sub_427D90 / sub_424D20) SFX cue triggers.
    [[nodiscard]] std::uint32_t ResolveTutorialCueSoundId(TutorialCueKind kind) const noexcept;
    bool PlayTutorialCueSound(TutorialCueKind kind, float nowSec);
    [[nodiscard]] std::uint32_t ResolveChatBubbleSoundId(bool isWhisperOrParty) const noexcept;
    bool PlayChatBubbleSound(bool isWhisperOrParty, const core::Vec3& speakerPos, const core::Vec3& listenerPos,
                             float nowSec);
    [[nodiscard]] std::uint32_t ResolveGroundItemCueSoundId(GroundItemCueKind kind,
                                                            std::uint8_t itemTableCode = 0u) const noexcept;
    bool PlayGroundItemCueSound(GroundItemCueKind kind, std::uint8_t itemTableCode, const core::Vec3& dropPos,
                                const core::Vec3& listenerPos, float nowSec);
    [[nodiscard]] std::uint32_t ResolveSwordTraceSwingSoundId(SwordTraceSwingMaterial material,
                                                              std::uint8_t weaponType = 1u) const noexcept;
    bool PlaySwordTraceSwingSound(SwordTraceSwingMaterial material, std::uint8_t weaponType,
                                  const core::Vec3& bladePos, const core::Vec3& listenerPos, float nowSec,
                                  float trailVelocity = 1.0f);
    [[nodiscard]] std::uint32_t ResolveQbiPromptSoundId(QbiPromptCueKind kind) const noexcept;
    bool PlayQbiPromptSound(QbiPromptCueKind kind, float nowSec);

    // Wave 10: CUnitProc MAU model-156 thruster audio (101508 sub_764790) + OreInventory (sub_5044F0),
    //          CashShopBasket (sub_65B630), and QBI_CURSOR (sub_426990) UI feedback SFX.
    [[nodiscard]] std::uint32_t ResolveMauModel156ThrusterSoundId(std::uint8_t phase = 0u) const noexcept;
    bool UpdateMauModel156ThrusterAudio(std::uint32_t modelCode, bool thrusterActive, const core::Vec3& unitPos,
                                        const core::Vec3& listenerPos, float nowSec, float thrustIntensity = 1.0f);
    bool PlayMauModel156ThrusterBurstSound(bool isSiegeImpact, const core::Vec3& unitPos,
                                           const core::Vec3& listenerPos, float nowSec);
    [[nodiscard]] bool IsMauModel156ThrusterActive() const noexcept { return mau156ThrusterActive_; }
    [[nodiscard]] std::uint32_t ResolveOreInventoryCueSoundId(OreInventoryCueKind kind) const noexcept;
    bool PlayOreInventoryCueSound(OreInventoryCueKind kind, float nowSec);
    [[nodiscard]] std::uint32_t ResolveCashShopBasketCueSoundId(CashShopBasketCueKind kind) const noexcept;
    bool PlayCashShopBasketCueSound(CashShopBasketCueKind kind, float nowSec);
    [[nodiscard]] std::uint32_t ResolveQbiCursorCueSoundId(QbiCursorCueKind kind) const noexcept;
    bool PlayQbiCursorCueSound(QbiCursorCueKind kind, float nowSec);

    // Wave 11: CNpc action-to-sound-slot dispatcher (sub_460DB0 / sub_460F30) & CTrap action-state SFX (sub_45BA30).
    [[nodiscard]] NpcActionSoundSlot ResolveNpcActionSoundSlot(std::uint32_t npcModelCode, std::uint32_t actionId,
                                                               bool combatMode) const noexcept;
    bool PlayNpcActionSound(std::uint32_t npcModelCode, std::uint32_t actionId, bool combatMode,
                            const core::Vec3& npcPos, const core::Vec3& listenerPos, float nowSec);
    [[nodiscard]] TrapActionAudioCue ResolveTrapActionAudioCue(std::uint32_t actionId) const noexcept;
    bool PlayTrapActionSound(std::uint32_t actionId, const core::Vec3& trapPos, const core::Vec3& listenerPos,
                             float nowSec, TrapActionAudioCue* outCue = nullptr);

    // R3-clean duck-typed adapter for RTMovie .cam scripts without including assets/* in audio.
    template <typename MovieScriptT>
    std::size_t BindMovieScriptSoundCues(const MovieScriptT& script)
    {
        const auto bindCues = [&](const auto& rawCues) -> std::size_t
        {
            std::vector<MovieSoundCue> cues;
            cues.reserve(rawCues.size());
            for (const auto& rc : rawCues)
            {
                MovieSoundCue cue{};
                if constexpr (requires { rc.triggerFrame; })
                {
                    cue.triggerFrame = static_cast<float>(rc.triggerFrame);
                }
                else if constexpr (requires { rc.frame; })
                {
                    cue.triggerFrame = static_cast<float>(rc.frame);
                }
                if constexpr (requires { rc.soundId; })
                {
                    cue.soundId = static_cast<std::uint32_t>(rc.soundId);
                }
                if constexpr (requires { rc.wavPath; })
                {
                    cue.wavPath = rc.wavPath;
                }
                else if constexpr (requires { rc.wav; })
                {
                    cue.wavPath = rc.wav;
                }
                if constexpr (requires { rc.wavDist; })
                {
                    cue.wavDist = static_cast<float>(rc.wavDist);
                }
                if constexpr (requires { rc.position; })
                {
                    cue.position = rc.position;
                }
                if constexpr (requires { rc.is3d; })
                {
                    cue.is3d = static_cast<bool>(rc.is3d);
                }
                if constexpr (requires { rc.loopWhileInRange; })
                {
                    cue.loopWhileInRange = static_cast<bool>(rc.loopWhileInRange);
                }
                cues.push_back(std::move(cue));
            }
            LoadMovieSoundCues(cues);
            return cues.size();
        };
        if constexpr (requires { script.soundCues; })
        {
            return bindCues(script.soundCues);
        }
        else if constexpr (requires { script.cues; })
        {
            return bindCues(script.cues);
        }
        else
        {
            return bindCues(script);
        }
    }

    // Accepts const synaptix::assets::EbpFile& directly without including assets/* in audio (R3-clean).
    template <typename EbpFileT>
    [[nodiscard]] std::vector<AmbientEmitter> LoadAmbientEmittersFromEbp(const EbpFileT& ebp)
    {
        std::vector<EbpSoundSourceDesc> placements;
        placements.reserve(ebp.soundPlacements.size());
        for (const auto& sp : ebp.soundPlacements)
        {
            placements.push_back(EbpSoundSourceDesc{
                sp.soundDefId, sp.eventTime, sp.flag, sp.scale, sp.attn,
                sp.pos, sp.boxScale, sp.boxAttn, sp.boxRotX, sp.boxRotY});
        }
        return LoadAmbientEmittersFromEbpDescriptors(placements, ebp.soundNames);
    }
    [[nodiscard]] std::vector<AmbientEmitter> LoadAmbientEmittersFromEbpDescriptors(
        std::span<const EbpSoundSourceDesc> placements, std::span<const std::string> soundNames);

    std::uint32_t UpdateAmbientEmitters(std::span<const AmbientEmitter> emitters, const core::Vec3& listenerPos,
                                        float nowSec);
    [[nodiscard]] static float ComputeAmbientEmitterAttenuation(const AmbientEmitter& emitter,
                                                                const core::Vec3& listenerPos) noexcept;
    [[nodiscard]] static float ComputeSpatialAttenuation(const core::Vec3& emitter,
                                                         const core::Vec3& listener) noexcept;

    void Step(float dtSeconds);

    [[nodiscard]] const std::string& CurrentBgmPath() const noexcept { return currentBgmPath_; }
    [[nodiscard]] float CurrentBgmCrossfade() const noexcept { return bgmBlend_; }
    [[nodiscard]] bool IsBattleBgmActive() const noexcept { return inBattleBgm_; }
    [[nodiscard]] AudioMetrics Metrics() const noexcept;
    [[nodiscard]] AudioStats Stats() const noexcept;

private:
    void TouchCache(std::uint32_t id);
    void ScanBgmDirectory();
    void RebuildSfxCategoryPools();
    void StepBgmDucking(float dtSeconds) noexcept;
    void StepCombatBgm(float dtSeconds);
    void StepWeatherAmbient(float dtSeconds);
    void RefreshLiveBgmVolume() noexcept;
    [[nodiscard]] bool AssetFileExists(std::string_view relativePath) const noexcept;
    [[nodiscard]] std::string ResolveTitleBgmPath() const;
    [[nodiscard]] std::string ResolveZoneBgmPath(std::uint16_t mapIndex, bool inTownBox) const;
    [[nodiscard]] std::string ResolveBattleBgmPath() const;

    std::filesystem::path assetRoot_;
    bool deviceAvailable_ = true;
    bool muted_ = false;
    bool musicMuted_ = false;
    bool sfxMuted_ = false;
    bool ambientMuted_ = false;
    float masterVol_ = 1.0f;
    float musicVol_ = 0.8f;
    float sfxVol_ = 0.9f;
    float ambientVol_ = 0.7f;
    float worldHour24_ = 12.0f;

    std::unordered_map<std::uint32_t, WaveEntry> waves_;
    std::unordered_map<std::uint32_t, std::string> bgms_;
    std::vector<std::string> discoveredBgms_;
    std::vector<std::uint32_t> weaponWaveIds_;
    std::vector<std::uint32_t> skillWaveIds_;
    std::vector<std::uint32_t> forceWaveIds_;
    std::vector<std::uint32_t> mobAllWaveIds_;
    std::vector<std::uint32_t> mobAggroWaveIds_;
    std::vector<std::uint32_t> mobAttackWaveIds_;
    std::vector<std::uint32_t> mobHitWaveIds_;
    std::vector<std::uint32_t> mobDieWaveIds_;
    std::uint32_t lastTriggeredSoundId_ = 0;
    std::deque<std::uint32_t> lruCache_;
    std::unordered_map<std::uint32_t, float> lastPlayedAtSec_;
    std::vector<ActiveVoice> activeVoices_;

    core::Vec3 listenerPos_{};
    core::Vec3 listenerRight_{1.0f, 0.0f, 0.0f};
    float lastStereoPan_ = 0.0f;

    struct XAudio2Backend;
    std::unique_ptr<XAudio2Backend> backend_;

    std::string currentBgmPath_ = "Snd/BGM/Title.mp3";
    std::string targetBgmPath_;
    std::uint16_t currentMapIndex_ = 0;
    std::int32_t activeMusicZoneId_ = -1;
    bool inTownBox_ = false;
    bool inBattleBgm_ = false;
    float battleHoldRemainingSec_ = 0.0f;
    float bgmBlend_ = 1.0f;
    float bgmFadeRate_ = 0.0f;
    AudioDuckingState ducking_{};
    AudioEnvironmentZone envZone_ = AudioEnvironmentZone::Outdoor;
    FootstepSurface lastFootstepSurface_ = FootstepSurface::Dirt;
    CombatBgmConfig combatBgmConfig_{};
    CombatBgmStatus combatBgm_{};
    WeatherAudioState weather_{};
    float screenFadeGain_ = 1.0f;
    bool muteWhisperChime_ = false;
    bool muteSocialAlerts_ = false;
    std::unordered_map<std::uint32_t, EventSoundCueEntry> eventSoundCues_;
    std::vector<MovieSoundCue> movieSoundCues_;
    std::unordered_map<std::uint32_t, bool> activeMovieLoopIds_;
    bool mau156ThrusterActive_ = false;

    std::uint64_t voicesTriggered_ = 0;
    std::uint64_t voicesCulledByCap_ = 0;
    std::uint64_t voicesCulledByDuplicate_ = 0;
    std::uint64_t voicesCulledByDistance_ = 0;
    std::uint64_t voicesStolen_ = 0;
};
} // namespace synaptix::audio
