#pragma once

#include "core/MathTypes.h"
#include "world/EntityStore.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 1. CAvatar 30.0u interaction distance-gating auto-close (sub_407A90)
// ---------------------------------------------------------------------------
inline constexpr float kAvatarInteractionMaxDistance = 30.0f; // sub_407A90 (.c:135051)

enum class AvatarGateWindowId : std::uint8_t
{
    NpcShop = 9,
    ItemUpgrade = 11,
    Trunk = 12,
    Trade = 13,
    OreProcess = 18,
    UnitGarage = 31,
    PlayerTrade = 37,
    ExchangeCoin = 5,
    Combine27 = 27,
    Combine28 = 28,
    Guild = 33,
    UnitTuning = 36,
    MailOrRace = 53,
    HeroNpc = 200,
    AuctionOrCash = 201,
    SpecialNpc = 202,
    Patriarch = 203,
    DungeonGate = 204,
    BattleDungeon = 205
};

struct AvatarGateWindowState
{
    AvatarGateWindowId windowId = AvatarGateWindowId::NpcShop;
    std::uint32_t targetSerial = 0;
    bool open = false;
    bool requiresLiveTarget = false;
    bool checkPlayerBusy = false; // skips gate when sub_408530 busy flag set
    bool targetAlive = true;
    bool targetDeadOrCorpse = false;
    core::Vec3 targetPos{};
};

[[nodiscard]] std::vector<AvatarGateWindowId> EvaluateAvatarInteractionGates(
    const core::Vec3& avatarPos, bool isShopBusy, std::span<AvatarGateWindowState> windows);

// ---------------------------------------------------------------------------
// 2. CAvatar command dispatcher (4864..4913) (sub_40A300)
// ---------------------------------------------------------------------------
enum class AvatarCommandResultKind : std::uint8_t
{
    Ignored = 0,
    AttackStart = 1,
    AttackStop = 2,
    ToggleCombatMode = 3,
    OpenInviteDialog = 4,
    CloseInviteDialog = 5,
    InteractTarget = 6,
    CancelInteraction = 7,
    PickupGroundItem = 8,
    OpenGuildManage = 9,
    LeaveGuild = 10,
    OpenTrunk = 11,
    InspectSkillOrForce = 12,
    InspectEquipLink = 13,
    RequestRevival = 14,
    RequestTeleportOrReturn = 15
};

struct AvatarCommandOutcome
{
    AvatarCommandResultKind kind = AvatarCommandResultKind::Ignored;
    std::uint32_t param0 = 0;
    std::uint32_t param1 = 0;
    bool combatModeAfter = false;
};

[[nodiscard]] AvatarCommandOutcome DispatchAvatarCommand(std::uint32_t commandId, std::uint32_t param0,
                                                         std::uint32_t param1, bool currentCombatMode,
                                                         std::uint32_t targetSerial) noexcept;

// ---------------------------------------------------------------------------
// 3. CAvatarDebugDump (sub_52D230)
// ---------------------------------------------------------------------------
struct AvatarDebugEquipmentSlot
{
    bool equipped = false;
    std::uint32_t itemId = 0;
    std::int32_t dtIndex = 0;
};

struct AvatarDebugSnapshot
{
    std::string name;
    std::uint32_t boneId = 0;
    std::uint8_t raceGenderCode = 0; // 0,1=Bellato M/F; 2,3=Cora M/F; 4=Accretia
    AvatarDebugEquipmentSlot helmet{};
    AvatarDebugEquipmentSlot upper{};
    AvatarDebugEquipmentSlot lower{};
    AvatarDebugEquipmentSlot gloves{};
    AvatarDebugEquipmentSlot shoes{};
    AvatarDebugEquipmentSlot face{};
    AvatarDebugEquipmentSlot weapon{};
};

[[nodiscard]] std::vector<std::string> FormatAvatarDebugDump(const AvatarDebugSnapshot& snap);

// ---------------------------------------------------------------------------
// 4. CAppliedSF buff / SF stat modifier accumulate & revert (sub_446280)
// ---------------------------------------------------------------------------
struct ActorStatBlock
{
    float maxHp = 0.0f;                         // [44] case 2
    std::array<float, 7> elementalResist{};     // [19..25] case 6 (i=0..6)
    std::array<float, 7> skillRateMod{};        // [26..32] case 3 (i=4..6)
    std::array<float, 7> elementalAtkMod{};     // [33..39] case 4 (i=4..6) / case 24 (i=0..6)
    float moveSpeed = 0.0f;                     // [40] case 7 / case 21
    float hpRegenOrShield = 0.0f;               // [42] case 12 (when cap >= 15)
    float critOrAccuracy = 0.0f;                // [22] case 15
    std::int8_t stealthOpacityByte = 0;         // +180 case 8
    std::int8_t detectRank = 0;                 // +201 case 13
    std::int32_t minAttack = 0;                 // [9] case 20
    std::int32_t maxSp = 0;                     // [18] case 25
    std::int32_t maxFp = 0;                     // [7] case 26
    std::int32_t defense = 0;                   // [16] case 33
    std::int32_t hitRate = 0;                   // [11] case 34
    std::int32_t avoidRate = 0;                 // [14] case 35
    std::int32_t blockRate = 0;                 // [15] case 36
    bool allowCase12CapCheck = true;
};

void ApplySfStatModifier(ActorStatBlock& stats, std::uint8_t effectCode, float value, bool apply) noexcept;

// ---------------------------------------------------------------------------
// 5. CChatSystem GM / cheat prefixes (%, !, #) (sub_438CE0)
// ---------------------------------------------------------------------------
enum class GmChatAction : std::uint8_t
{
    None = 0,
    GlobalNoticeShout = 1, // !
    GmSelfShout = 2,       // # ("GM - <name> : <msg>")
    TownRecall = 3,        // %town
    TeleportTarget = 4,    // %move <target>
    RemoveBuffs = 5,       // %remove <target>
    RemoveSfDelay = 6,     // %removesfdelay <target>
    ToggleNetworkMonitor = 7, // %networkmonitor
    MonsterCall = 8,       // %moncall <hex6>
    TogglePremium = 9,     // %premium
    SetFame = 10,          // %setfame <val>
    SetCoNum = 11,         // %setconum <val>
    TogglePvpWin = 12,     // %pvpwin
    CouponOpen = 13,       // %couponopen
    CouponClose = 14,      // %couponclose
    OpenMixing = 15,       // %mixing
    InspectEntity = 16     // %<type>:<serial> or %<name>
};

struct GmChatCommandResult
{
    bool handled = false;
    GmChatAction action = GmChatAction::None;
    std::string argument;
    std::string formattedMessage;
    std::int32_t numericArg = 0;
    std::uint32_t monsterAnimId = 0;
    std::uint8_t actorKind = 0;
    std::uint32_t actorSerial = 0;
};

[[nodiscard]] GmChatCommandResult ParseGmChatPrefixCommand(std::string_view rawInput, std::string_view selfName);

// ---------------------------------------------------------------------------
// 6. CCharacterMgr actor 0..11 factory (sub_511C80) & CNpc shop filter (sub_4602E0)
// ---------------------------------------------------------------------------
enum class NativeActorType : std::uint8_t
{
    Player = 0,
    Monster = 1,
    Npc = 2,
    Animus = 3,
    GuardTower = 4,
    Crystal = 5,
    HolyStoneKeeper = 6,
    Trap = 7,
    DummyPlayer = 8,
    GroundItemRef = 9,
    DarkHole = 10,
    RecallPortal = 11,
    Count = 12
};

struct ManagedActorEntry
{
    NativeActorType actorType = NativeActorType::Player;
    std::uint32_t serial = 0;
    std::uint8_t raceTag = 0;
    EntityId storeEntity{};
};

class CharacterMgrRegistry
{
public:
    bool SpawnOrGetActor(NativeActorType type, std::uint32_t serial, EntityStore& store,
                         const core::Vec3& position = {});
    [[nodiscard]] const ManagedActorEntry* FindActor(NativeActorType type, std::uint32_t serial) const noexcept;
    void SetKeeperRaceTag(std::uint8_t raceTag) noexcept { keeperRaceTag_ = raceTag; }
    void Clear() noexcept { actors_.clear(); }
    [[nodiscard]] std::size_t Count() const noexcept { return actors_.size(); }

private:
    std::vector<ManagedActorEntry> actors_;
    std::uint8_t keeperRaceTag_ = 0;
};

struct NpcShopCatalogItem
{
    std::uint32_t itemCode = 0;
    std::uint8_t itemKind = 0;
    std::uint8_t raceMask = 0xFFu; // 8 or 9 filtered for non-race event restriction
    bool isEventTab = false;
};

struct NpcInitDescriptor
{
    std::uint32_t npcIndex = 0;
    std::string rawName;
    float scale = 1.0f;
    float radius = 12.0f;
    std::vector<NpcShopCatalogItem> baseItems;
    std::vector<NpcShopCatalogItem> eventItems;
};

struct NpcInitResult
{
    std::string displayName; // "Unknown NPC" when rawName empty (sub_4602E0 .c:183539)
    float scale = 1.0f;
    float radius = 12.0f;
    std::vector<NpcShopCatalogItem> filteredItems;
};

[[nodiscard]] NpcInitResult InitializeNpcCatalog(const NpcInitDescriptor& desc, std::uint8_t localRaceCode,
                                                 bool restrictEventSubRace, bool allowSpecialOverride);

// ---------------------------------------------------------------------------
// 7. CGP_MainGame portal MoveToPortal_Request & ArrivedMap reset (sub_42AB20, sub_42B1E0)
// ---------------------------------------------------------------------------
enum class PortalPhase : std::uint8_t
{
    Idle = 0,
    Requested = 1,
    Loading = 2,
    Arrived = 3
};

struct PortalRequestPreconditions
{
    bool uiBlocking = false;
    bool isDead = false;
    bool canMove = true;
    bool hasDisqualifyingBuff = false;
    bool alreadyTransitioning = false;
    bool isChipWarMap15Entry = false;
    bool chipWarEntryEligible = true;
    bool hasRequiredPortalTicket = true;
};

struct PortalTransitionState
{
    PortalPhase phase = PortalPhase::Idle;
    std::uint32_t currentMapId = 0;
    std::uint32_t targetPortalIndex = 0;
    std::uint32_t enterMapId = 0;
    std::uint32_t exitMapId = 0;
    std::uint32_t arrivedMapCount = 0;
    std::uint32_t clearedEntityCount = 0;
    std::uint32_t errorStringId = 0;

    bool RequestMoveToPortal(std::uint32_t portalIndex, std::uint32_t destMapId,
                             const PortalRequestPreconditions& cond) noexcept;
    void CompleteMapLoad() noexcept;
    void HandleArrivedMap(EntityStore& store);
};

// ---------------------------------------------------------------------------
// 8. CTrap / CCrystal / CUnitProc / CPlayerProc parity (sub_45BE60..sub_45E450)
// ---------------------------------------------------------------------------
enum class TrapStealthState : std::uint8_t
{
    Detected = 15,
    Hidden = 16,
    VariantBellato = 18,
    VariantCora = 19,
    VariantAccretia = 20
};

struct TrapRuntimeState
{
    std::uint32_t serial = 0;
    std::uint8_t raceCode = 0;
    bool ownerOwnedOrParty = false;
    bool localHasDetector = false;
    bool activeDetonateTimer = false;
    std::uint32_t detonateElapsedMs = 0;
    std::uint32_t attachedVfxId = 0;
    TrapStealthState visualState = TrapStealthState::Hidden;

    void Step(std::uint32_t dtMs, std::uint8_t ownerFactionOverride = 0) noexcept;
    [[nodiscard]] static std::int32_t MapActionToAnimSlot(std::uint32_t actionId) noexcept; // sub_45C600
};

enum class CrystalVisualState : std::uint8_t
{
    Off = 0,  // .\CHEF\EFF\CRYSTAL\CRYSTALOFF.EFF
    Chip = 1, // .\CHEF\EFF\CRYSTAL\CRYSTALCHIP.EFF
    On = 2    // .\CHEF\EFF\CRYSTAL\CRYSTALON.EFF
};

struct CrystalRuntimeState
{
    std::uint32_t serial = 0;
    CrystalVisualState visualState = CrystalVisualState::Off;
    std::uint8_t serverFlag = 0;
    std::uint32_t actionState = 0;

    void UpdateFromFlags(bool activeFlag, bool chipFlag) noexcept; // sub_45E2E0
    void SetServerState(std::uint8_t flag) noexcept;               // sub_45E380
    [[nodiscard]] std::string_view ActiveEffectPath() const noexcept; // sub_45E450
};

class UnitProcRuntime
{
public:
    static constexpr std::size_t kUnitPartSlotCount = 7; // sub_457A00 / sub_457B40

    void SetPartActive(std::size_t slot, bool active, std::uint32_t meshId) noexcept;
    void SetPositionAndYaw(const core::Vec3& pos, float yaw, float animRate) noexcept;
    void StepEffects(std::uint8_t siegeMode, std::uint8_t raceCode, std::uint32_t thrusterTier,
                     std::uint32_t shoulderTier) noexcept;

    [[nodiscard]] std::size_t ActivePartCount() const noexcept;
    [[nodiscard]] std::uint32_t CombatAuraVfxId() const noexcept { return combatAuraVfxId_; }
    [[nodiscard]] std::uint32_t ThrusterVfxId() const noexcept { return thrusterVfxId_; }
    [[nodiscard]] std::uint32_t ShoulderVfxId() const noexcept { return shoulderVfxId_; }
    [[nodiscard]] const core::Vec3& LastPosition() const noexcept { return position_; }

private:
    struct PartSlot
    {
        bool active = false;
        std::uint32_t meshId = 0;
    };
    std::array<PartSlot, kUnitPartSlotCount> parts_{};
    core::Vec3 position_{};
    float yaw_ = 0.0f;
    float animRate_ = 1.0f;
    std::uint32_t combatAuraVfxId_ = 0;
    std::uint32_t thrusterVfxId_ = 0;
    std::uint32_t shoulderVfxId_ = 0;
};

class PlayerProcRuntime
{
public:
    static constexpr std::size_t kPlayerPartSlotCount = 11; // sub_453F90 / sub_454110
    static constexpr float kOutlinePassScaleFactor = 0.8f;  // sub_454600

    void SetPartActive(std::size_t slot, bool active, std::uint32_t meshId, bool combatWeaponMode) noexcept;
    [[nodiscard]] bool ShouldRenderSlot(std::size_t slot, bool isRidingUnit, bool showCloak) const noexcept;
    [[nodiscard]] std::int32_t ResolveCockpitLinkVfxId(std::uint32_t mountTier, std::uint8_t raceOrGender) const noexcept;
    [[nodiscard]] float ComputeRecoilPitchDeg(float hitTimerSec) const noexcept;
    [[nodiscard]] std::size_t ActiveRenderedCount(bool isRidingUnit, bool showCloak) const noexcept;
    [[nodiscard]] bool WeaponDrawFlag(std::size_t slot) const noexcept;

private:
    struct PartSlot
    {
        bool active = false;
        std::uint32_t meshId = 0;
        bool weaponDrawMode = false;
    };
    std::array<PartSlot, kPlayerPartSlotCount> parts_{};
};
} // namespace synaptix::world
