#pragma once

#include "app/AppStateMachine.h"
#include "app/CommandLine.h"
#include "app/InteractivePlaySession.h"
#include "app/UnarrangedAvatarManager.h"
#include "app/Window.h"
#include "audio/AudioEngine.h"
#include "core/GameSettingIni.h"
#include "core/Log.h"
#include "core/MacroConfig.h"
#include "core/MathTypes.h"
#include "core/Purifier.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "data/MapTable.h"
#include "data/StringTable.h"
#include "data/tables/RaceClassAndChatCommands.h"
#include "data/tables/Wave8EdfTables.h"
#include "net/LoginClient.h"
#include "net/SecurityCheckWave9.h"
#include "net/TcpTransport.h"
#include "net/ZoneSession.h"
#include "render/AssetPreviewScene.h"
#include "render/BatchedVfxRenderer.h"
#include "render/GpuTimer.h"
#include "render/ModularCharacterRenderer.h"
#include "render/RenderDevice.h"
#include "render/SceneTarget.h"
#include "render/UiQuadRenderer.h"
#include "render/Wave7PreviewRenderer.h"
#include "render/Wave8RenderParity.h"
#include "render/Wave9RenderEffects.h"
#include "render/Wave10RenderParity.h"
#include "render/Wave11RenderParity.h"
#include "ui/UiSystem.h"
#include "ui/UiWave10Types.h"
#include "ui/UiWave11Types.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"
#include "world/PlanetWar.h"
#include "world/RpgSystems.h"
#include "world/SpatialGrid.h"
#include "world/SynaptixMods.h"
#include "world/Visibility.h"
#include "world/WorldWave9Geometry.h"
#include "world/WorldWave9Systems.h"
#include "world/WorldWave10Combat.h"
#include "world/WorldWave10Systems.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace synaptix::app::play_detail
{
inline constexpr float kFovYRadians = 1.0471976f;
inline constexpr float kMoveSpeedUnitsPerSec = 68.0f;

enum class PlayPhase
{
    Title,
    BootLoading,
    LobbyMenu,
    Login,
    ServerSelect,
    RaceSelect,
    ZoneConnecting,
    CharSelect,
    CharCreate,
    InWorld
};

struct PlaySessionState
{
    explicit PlaySessionState(const AppOptions& opts, core::Log& logRef)
        : options(opts),
          log(logRef),
          zoneSession(zoneTransport, MakeZoneConfig(opts)),
          selectedCharIdx(opts.probeSlot)
    {
    }

    static net::ZoneSessionConfig MakeZoneConfig(const AppOptions& opts) noexcept
    {
        net::ZoneSessionConfig cfg{};
        cfg.wireMode = opts.probeStatUncap ? net::WireMode::StatUncap : net::WireMode::Vanilla415;
        cfg.directEnterWorld = true;
        cfg.protocolVer = opts.probeProtocolVer;
        cfg.autoSelectChar = opts.autoPlay;
        cfg.preferredSlot = opts.probeSlot;
        return cfg;
    }

    const AppOptions& options;
    core::Log& log;

    std::unique_ptr<Window> window;
    std::unique_ptr<render::RenderDevice> device;
    std::unique_ptr<render::SceneTarget> scene;
    std::unique_ptr<render::AssetPreviewScene> mapScene;
    std::unique_ptr<render::ModularCharacterRenderer> charRenderer;
    std::unique_ptr<render::BatchedVfxRenderer> vfxRenderer;
    std::unique_ptr<render::UiQuadRenderer> uiRenderer;
    std::unique_ptr<render::GpuTimer> gpuTimer;
    std::unique_ptr<audio::AudioEngine> audio;
    std::unique_ptr<data::LoadedMapTable> mapTable;
    std::unique_ptr<data::LoadedItemNames> loadedItemNames;
    std::unique_ptr<data::LoadedItemTables> loadedItemTables;
    std::unique_ptr<data::LoadedStringTable> localeStrings;

    PlayPhase phase = PlayPhase::Login;
    bool tutorialCompleted = true; // Native CAvatar sub_41ED30 skip flag
    std::uint64_t titleStartMs = 0;
    AppStateMachine appState;
    ui::UiSystem ui;
    ui::LoginUiState loginUi{};
    std::string loginPassword;

    net::TcpTransport loginTransport;
    net::LoginClient loginClient{loginTransport};
    net::TcpTransport zoneTransport;
    net::ZoneSession zoneSession;

    world::EntityStore store{4096};
    world::SpatialGrid grid{64.0f, 128};
    world::VisibilityCuller culler;
    world::BspCollision activeCollision;
    world::CombatSystem combat;
    world::RpgSystems rpg;
    world::EndgameSystems endgame;
    world::SynaptixMods synMods;
    world::NetWorldSync sync{store, grid, nullptr};

    std::optional<std::uint16_t> loadedMapIdx;
    std::vector<ui::WorldChoiceUi> worldsUi;
    std::size_t selectedWorldIdx = 0;
    std::vector<ui::CharSlotUi> charsUi;
    std::size_t selectedCharIdx = 0;
    std::string activeCharName;
    bool loginStarted = false;
    bool zoneConnectStarted = false;
    bool autoPlayActionsDone = false;
    bool screenshotCaptured = false;
    bool quitRequested = false;

    PlayCamera camera;
    PlayInputController inputCtrl;
    ui::UiPointerState uiPointer{};
    std::uint8_t upgradeItemBagSlot = 0xFFu;
    std::uint8_t upgradeTalicBagSlot = 0xFFu;
    ui::NpcDialogInfo npcDialog{};
    std::optional<core::Vec3> clickMoveTarget;
    bool wasMoving = false;
    std::uint32_t moveSeq = 1u;
    std::uint64_t lastMoveNetMs = 0;
    std::uint32_t movePacketsSent = 0;

    std::vector<ui::SkillEntryUi> skillsUi;
    ui::GuildInfoUi guildUi{};
    std::vector<ui::BuddyEntryUi> buddiesUi;
    std::vector<ui::MailEntryUi> mailsUi;
    std::vector<ui::UtsListingUi> utsListingsUi;
    std::vector<ui::CraftRecipeUi> craftRecipesUi;
    std::vector<ui::WorldPortalUi> worldPortalsUi;
    std::vector<ui::PvpRankingRowUi> pvpRankingUi;
    std::vector<ui::TrunkLogRowUi> trunkLogsUi;
    std::vector<ui::PatriarchCandidateUi> patriarchCandidatesUi;
    std::vector<ui::DungeonGateUi> dungeonGatesUi;
    std::vector<ui::BuffShopItemUi> buffShopItemsUi;

    render::SwordTraceTrail swordTrace;
    float swordTraceTimerSec = 0.0f;
    std::uint32_t worldFrames = 0;
    core::MacroConfig macroConfig{};
    std::string wave4EventNotice;
    bool showDebugOverlay = false;
    std::array<float, 64> frameMsRing{};
    std::uint32_t frameMsCount = 0;
    std::uint32_t frameMsWriteIdx = 0;
    std::uint32_t lastDrawCalls = 0;
    float footstepAccumSec = 0.0f;
    render::WeatherKind activeWeather = render::WeatherKind::Clear;
    float weatherIntensity = 0.0f;
    std::uint64_t lastPingProbeMs = 0;
    std::optional<assets::BspFile> wave6Bsp;
    std::optional<assets::R3mFile> wave6R3m;
    core::GameSettingIni gameSettings{};
    UnarrangedAvatarManager unarrangedAvatars;
    std::unique_ptr<render::ScreenFadePass> screenFadePass;
    std::unique_ptr<render::Offscreen3dPreviewViewport> preview3dViewport;
    std::vector<ui::MinimapBlipUi> wave7MinimapBlips;
    std::vector<ui::ActiveBuffIconUi> wave7ActiveBuffs;
    std::vector<std::string> wave7CreditsLines;
    float screenFadeAlpha = 0.0f;
    bool wave7LoadingActive = false;
    float bootLoadingProgress = 0.0f;
    std::string bootLoadingStage;
    std::uint8_t selectedRaceIndex = 0;
    core::Purifier purifier;
    std::unique_ptr<data::LoadedEventSoundTable> eventSoundTable;
    std::unique_ptr<data::LoadedBattleDungeonTable> battleDungeonTable;
    std::unique_ptr<data::LoadedPatriarchEnchantTable> patriarchEnchantTable;
    std::unique_ptr<data::LoadedPeriodMissionTable> periodMissionTable;
    std::unique_ptr<data::LoadedSpecialStoreTable> specialStoreTable;
    render::SkyAtmosphereParams skyAtmosphere{};
    std::vector<render::AniObjectEventState> aniObjects;
    render::WorldBlockStreamer blockStreamer;
    world::PlanetWarManager planetWar;
    std::vector<core::Vec3> clickMoveWaypoints;
    ui::AutoTakeFilterUi autoTakeFilter{};
    world::BezierCurve3 tutorialCameraCurve;
    float tutorialElapsedSec = 0.0f;
    std::uint16_t wave9QbiTargetId = 0xFFFFu;
    world::CharacterMgrRegistry charMgrRegistry;
    world::PortalTransitionState portalTransition{};
    net::SpeedHackSlotState securitySlot{};
    render::DynamicSwordTraceState dynamicSwordTrace{};
    render::MagicEffectRuntimeManager magicEffectMgr;
    float wave9BobPhase = 0.0f;
    float wave9EquipPhase30 = 0.0f;
    std::vector<ui::ChatBubbleUi> wave9ChatBubbles;
    data::ChatCommandTable chatCommandTable;
    world::SetItemEffectTracker setItemTracker;
    world::MauModel156FxState mau156Fx;
    world::SfBuffSlotManager sfBuffManager;
    world::PeriodicCombatTickState periodicCombatState{};
    render::EquipObjectVisualState equipVisualState{};
    std::vector<ui::KeyMapBindingUi> keyMapBindings;
    std::vector<std::string> whisperMruHistory;
    std::vector<std::pair<std::string, std::uint32_t>> activeContentsFlags;
    render::TalicSocketVisualState talicSocketVisuals{};
    render::TargetAuraAttachmentState targetAuraAttachment{};
    bool lobbyStageLoaded = false;
    std::uint64_t zoneConnectStartMs = 0;
    bool hasSmoothedFocus = false;
    core::Vec3 smoothedCameraFocus{};
};

void ReconcileWave3SfxAndUi(std::span<const net::ZoneEvent> events, ui::UiSystem& ui, audio::AudioEngine* audio,
                            float nowSec);
void LoadMacroConfigOnBoot(PlaySessionState& state);
void SaveMacroConfigOnExit(const PlaySessionState& state);
void PopulateWave4HudSnapshot(const PlaySessionState& state, ui::HudSnapshot& s);
[[nodiscard]] bool HandleWave4UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs);
void ReconcileWave4SfxAndUi(std::span<const net::ZoneEvent> events, PlaySessionState& state, float nowSec);
void AppendWave4Vfx(const PlaySessionState& state, std::span<const std::uint32_t> visibleDense,
                    std::vector<render::VfxQuadInstance>& vfxInstances, float elapsedSec);
void RecordWave5FrameTelemetry(PlaySessionState& state, float dtSeconds) noexcept;
void PopulateWave5HudSnapshot(const PlaySessionState& state, ui::HudSnapshot& s);
[[nodiscard]] bool HandleWave5UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs);
void ApplyWave5RenderFlags(const PlaySessionState& state, std::uint32_t denseIndex,
                           render::CharacterRenderInput& ci) noexcept;
void StepWave5Footsteps(PlaySessionState& state, bool movingNow, const core::Vec3& pos, float dt, float nowSec);
[[nodiscard]] std::string FormatWave5TargetConLabel(const PlaySessionState& state, std::uint32_t targetSerial,
                                                    std::uint32_t monsterLevel);
[[nodiscard]] std::string FormatWave5LoadoutPreview(const PlaySessionState& state, std::uint32_t weaponRow);
void LoadWave6SurfaceMap(PlaySessionState& state, std::uint16_t mapIdx);
void StepWave6WorldAndNetwork(PlaySessionState& state, float dtSeconds, std::uint64_t nowMs);
void AppendWave6Vfx(const PlaySessionState& state, std::vector<render::VfxQuadInstance>& vfxInstances,
                    float elapsedSec);
void NotifyWave6CombatAudio(PlaySessionState& state);
[[nodiscard]] audio::FootstepSurface ResolveWave6FootstepSurface(const PlaySessionState& state,
                                                                 const core::Vec3& pos) noexcept;
[[nodiscard]] std::string FormatWave6CharacterProgressionSummary(const PlaySessionState& state);
[[nodiscard]] assets::CamPoseSample EvaluateWave6LobbyCamera(const assets::CamFile& cam, float elapsedSec);
void InitializeWave7Systems(PlaySessionState& state);
void ShutdownWave7Systems(PlaySessionState& state);
void ReconcileWave7ZoneEvents(std::span<const net::ZoneEvent> events, PlaySessionState& state, float nowSec);
void PopulateWave7HudSnapshot(PlaySessionState& state, ui::HudSnapshot& s);
[[nodiscard]] bool HandleWave7UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs);
void AppendWave7VfxAndFade(PlaySessionState& state, std::span<const std::uint32_t> visibleDense,
                           std::vector<render::VfxQuadInstance>& vfxInstances, float elapsedSec);
void DrawWave7ScreenFadeAndPreview(PlaySessionState& state, float elapsedSec);
[[nodiscard]] bool TrySendWave7SlashChat(PlaySessionState& state, std::string_view input);
void InitializeWave8Systems(PlaySessionState& state);
void StepWave8Systems(PlaySessionState& state, float dtSeconds);
void PopulateWave8HudSnapshot(PlaySessionState& state, ui::HudSnapshot& s);
[[nodiscard]] bool HandleWave8UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs);
[[nodiscard]] bool PlanWave8ClickMovePath(PlaySessionState& state, const core::Vec3& from, const core::Vec3& to);
[[nodiscard]] std::string FormatWave8ServerError(const PlaySessionState& state, std::uint8_t domainKind,
                                                 std::uint8_t errCode);
void InitializeWave9Systems(PlaySessionState& state);
void StepWave9Systems(PlaySessionState& state, float dtSeconds, float nowSec,
                      std::vector<render::VfxQuadInstance>& vfxInstances);
void ReconcileWave9ZoneEvents(std::span<const net::ZoneEvent> events, PlaySessionState& state, float nowSec);
void PopulateWave9HudSnapshot(PlaySessionState& state, ui::HudSnapshot& s);
[[nodiscard]] bool TryExecuteWave9GmOrMacroChat(PlaySessionState& state, std::string_view input);
void InitializeWave10Systems(PlaySessionState& state);
void StepWave10Systems(PlaySessionState& state, std::span<const InputEvent> winEvents, float dtSeconds,
                       std::uint64_t nowMs);
[[nodiscard]] bool HandleWave10UiAction(PlaySessionState& state, const ui::UiAction& act, std::uint64_t nowMs);
[[nodiscard]] bool TrySendWave10MultiWhisper(PlaySessionState& state, std::string_view rawCommand);
[[nodiscard]] std::string FormatWave10ServerError(const PlaySessionState& state, bool isElection,
                                                  std::uint8_t errCode);
// CActiveContentsList feature flag lookup (sub_51AEA0 .c:291052)
[[nodiscard]] std::uint32_t LookupActiveContentFlag(const PlaySessionState& state, std::string_view key) noexcept;
void SetActiveContentFlag(PlaySessionState& state, std::string_view key, std::uint32_t value);
void InitializeWave11Systems(PlaySessionState& state);
void StepWave11Systems(PlaySessionState& state, float dtSeconds, float nowSec);
void PopulateWave11HudSnapshot(const PlaySessionState& state, ui::HudSnapshot& s);
void LoadLobbyStageOnBoot(PlaySessionState& state);
void LoadBootUiTextures(PlaySessionState& state);
void PresentBootLoadingStep(PlaySessionState& state, float progress, std::string_view stage);
void EnsureMapLoaded(PlaySessionState& state, std::uint16_t mapIdx);
[[nodiscard]] core::Vec3 StepSmoothCameraFocus(PlaySessionState& state, float dtSeconds) noexcept;
[[nodiscard]] bool ComputeLobbyCamera(PlaySessionState& state, float aspect, float elapsedSec, core::Mat4& outVp,
                                      core::Vec3& outEye, core::Vec3& outForward);
void RenderLobbyStage3D(PlaySessionState& state, core::JobSystem& jobs, const core::Mat4& vp,
                        const core::Vec3& eye, const core::Vec3& forward, float dtSeconds, float elapsedSec);
[[nodiscard]] int RunCaptureAllStatesAudit(PlaySessionState& state, core::JobSystem& jobs);
void PlayIntroTitleSplash(PlaySessionState& state);
void LoadBootDataTables(PlaySessionState& state, std::optional<core::EngineConfig>& outCfg);
void LoadBootAudioAndEffects(PlaySessionState& state, const std::optional<core::EngineConfig>& cfg);
void OnLobbyMenuStartRequested(PlaySessionState& state, std::uint64_t nowMs);
void StepLobbyMenuPhase(PlaySessionState& state, std::span<const InputEvent> winEvents, std::uint64_t nowMs);

[[nodiscard]] std::uint32_t ResolveIpv4Host(const std::string& host);
void AppendAsciiChar(std::string& dst, std::uint32_t ch, std::size_t maxLen);
void BeginLogin(PlaySessionState& state);

[[nodiscard]] ui::HudSnapshot BuildBaseHudSnapshot(PlaySessionState& state);
[[nodiscard]] ui::HudSnapshot BuildRenderHudSnapshot(PlaySessionState& state, const core::Mat4& vp,
                                                     const core::Vec3& eye, float dt,
                                                     std::span<const std::uint32_t> visibleDense);
void DispatchLobbyUiMouse(PlaySessionState& state, const InputEvent& ev, std::uint64_t nowMs);
[[nodiscard]] bool HandleInWorldUiActions(PlaySessionState& state, std::span<const InputEvent> winEvents,
                                          const core::Vec3& focus, std::uint64_t nowMs);
void StepInWorldActionsAndMovement(PlaySessionState& state, const PlayInputActions& actions,
                                   bool uiConsumedMouse, const core::Vec3& focus, float aspect,
                                   float dt, std::uint64_t nowMs);
} // namespace synaptix::app::play_detail
