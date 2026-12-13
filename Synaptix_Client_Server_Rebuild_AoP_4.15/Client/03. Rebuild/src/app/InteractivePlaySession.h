#pragma once

#include "app/CommandLine.h"
#include "app/Window.h"
#include "audio/AudioEngine.h"
#include "core/Log.h"
#include "core/MathTypes.h"
#include "data/MapTable.h"
#include "net/ZoneSession.h"
#include "render/ModularCharacterRenderer.h"
#include "ui/UiSystem.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/NetWorldSync.h"
#include "world/RpgSystems.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace synaptix::app
{
// Shared asset/collision loaders defined in ClientApp.cpp.
[[nodiscard]] bool LoadMapBspCollision(const std::filesystem::path& clientRoot, const data::MapTable& mapTable,
                                       std::uint16_t mapIndex, world::BspCollision& outCollision, core::Log& log);
void LoadModularRacesFromInstall(const std::filesystem::path& clientRoot, render::ModularCharacterRenderer& renderer,
                                 std::uint32_t& outRacesLoaded, std::uint32_t& outPartsLoaded, core::Log& log);

// Third-person orbit/zoom camera with screen-to-ray picking for interactive playable mode.
class PlayCamera
{
public:
    void Orbit(float deltaX, float deltaY) noexcept;
    void Zoom(float wheelDelta, float maxDistance) noexcept;
    void TriggerScreenQuake(float amplitude, float durationSec, float fadeOutSec = 0.25f) noexcept;
    void StepScreenQuake(float dtSeconds, bool loop = false) noexcept;
    [[nodiscard]] core::Vec3 CurrentQuakeOffset() const noexcept { return quakeOffset_; }

    [[nodiscard]] core::Vec3 ComputeEye(const core::Vec3& focus) const noexcept;
    [[nodiscard]] core::Mat4 ComputeViewProj(const core::Vec3& focus, float aspect) const noexcept;
    void ScreenPointToRay(std::int32_t mouseX, std::int32_t mouseY, std::uint32_t vpW, std::uint32_t vpH,
                          const core::Vec3& focus, float aspect, core::Vec3& outOrigin,
                          core::Vec3& outDir) const noexcept;
    [[nodiscard]] static bool IntersectHorizontalPlane(const core::Vec3& rayOrigin, const core::Vec3& rayDir,
                                                       float planeY, core::Vec3& outHit) noexcept;

    float yaw = 0.0f;
    float pitch = 0.48f;
    float distance = 180.0f;

private:
    float quakeAmplitude_ = 0.0f;
    float quakeDurationSec_ = 0.0f;
    float quakeRemainingSec_ = 0.0f;
    float quakeFadeOutSec_ = 0.0f;
    float quakeSampleClockSec_ = 0.0f;
    core::Vec3 quakeOffset_{};
};

struct PlayInputActions
{
    bool submitChat = false;
    bool tabTarget = false;
    std::uint8_t hotbarSlot = 0xFFu;
    bool leftClick = false;
    std::int32_t clickX = 0;
    std::int32_t clickY = 0;
    bool toggleInventory = false;
    bool toggleCharSheet = false;
    bool toggleShop = false;
    bool toggleBank = false;
    bool toggleUpgrade = false;
    bool toggleTrade = false;
    bool toggleNpcDialog = false;
    bool toggleRaceSpecials = false;
    bool pickupLoot = false;
    bool toggleQuest = false;
    bool toggleParty = false;
    bool toggleChipWar = false;
    bool toggleMinimap = false;
    bool toggleHideLoot = false;
    bool toggleChatFocus = false;
    bool toggleDebugOverlay = false;
    bool escapePressed = false;
};

// Translates Win32 InputEvents into camera orbit/zoom, WASD movement, chat draft, and one-shot gameplay actions.
class PlayInputController
{
public:
    [[nodiscard]] PlayInputActions ProcessEvents(std::span<const InputEvent> events, bool chatFocused,
                                                   PlayCamera& camera, float maxCameraDist);
    [[nodiscard]] core::Vec3 ComputeMoveDirection(float cameraYaw) const noexcept;
    void ClearHeldKeys() noexcept;

    [[nodiscard]] const std::string& ChatDraft() const noexcept { return chatDraft_; }
    void ClearChatDraft() noexcept { chatDraft_.clear(); }
    [[nodiscard]] ui::UiPointerState PointerState() const noexcept
    {
        return ui::UiPointerState{static_cast<float>(lastMouseX_), static_cast<float>(lastMouseY_), lmbDown_, rmbDown_};
    }

private:
    bool moveForward_ = false;
    bool moveBackward_ = false;
    bool moveLeft_ = false;
    bool moveRight_ = false;
    bool lmbDown_ = false;
    bool rmbDown_ = false;
    std::int32_t lastMouseX_ = 0;
    std::int32_t lastMouseY_ = 0;
    std::string chatDraft_;
};

// Reconciles Wave-1 ZoneEvents (Buddy, GuildExtended, Vote, Patriarch, Dungeon, Post, Nuclear + SFX)
// into NetWorldSync, EndgameSystems, UiSystem, and AudioEngine.
void ReconcileWave1ZoneEvents(std::span<const net::ZoneEvent> events, world::NetWorldSync& sync,
                              world::EndgameSystems& endgame, ui::UiSystem& ui, audio::AudioEngine* audio,
                              float nowSec);

// Populates Wave-1 UiSystem collections (Skill/Force Book, Guild, Buddy List, Mail/Post) from RPG/Endgame state.
void BuildWave1UiData(const world::RpgSystems& rpg, const world::EndgameSystems& endgame,
                      std::vector<ui::SkillEntryUi>& outSkills, ui::GuildInfoUi& outGuild,
                      std::vector<ui::BuddyEntryUi>& outBuddies, std::vector<ui::MailEntryUi>& outMails);

// Runs the full interactive playable client loop (Login -> ServerSelect -> CharSelect/Create -> World).
[[nodiscard]] int RunInteractivePlaySession(const AppOptions& options, core::Log& log);
} // namespace synaptix::app
