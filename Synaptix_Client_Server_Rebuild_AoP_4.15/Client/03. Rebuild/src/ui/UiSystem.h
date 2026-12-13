#pragma once

#include "core/MathTypes.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "render/UiQuadRenderer.h"
#include "ui/UiWave7Types.h"
#include "ui/UiWave8Types.h"
#include "ui/UiWave9Types.h"
#include "ui/UiWave10Types.h"
#include "ui/UiWave11Types.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/RpgSystems.h"
#include "world/SynaptixMods.h"

#include <array>
#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::ui
{
enum class UiScreen : std::uint8_t
{
    Splash = 0,
    Login = 1,
    ServerSelect = 2,
    CharSelect = 3,
    CharCreate = 4,
    InGameHud = 5,
    BootLoading = 6,
    RaceSelect = 7,
    LobbyMenu = 8
};

enum class UiHotkey : std::uint8_t
{
    TabTarget = 0,
    ToggleChatInput = 1,
    ToggleMinimap = 2,
    ToggleSettings = 3,
    ToggleInventory = 14,
    ToggleQuestLog = 15,
    TogglePartyGuild = 16,
    ToggleChipWarHud = 17,
    ToggleCharSheet = 18,
    ToggleShop = 19,
    ToggleBank = 20,
    ToggleUpgrade = 21,
    ToggleTrade = 22,
    ToggleNpcDialog = 23,
    ToggleRaceSpecials = 24,
    ToggleSkillForce = 25,
    ToggleGuildWindow = 26,
    ToggleBuddyList = 27,
    ToggleMailBox = 28,
    TogglePatriarchVote = 29,
    ToggleClassChange = 30,
    ToggleDungeonGate = 31,
    ToggleBuffShop = 32,
    ToggleAutoMining = 33,
    ToggleUnitControl = 34,
    ToggleUtsMarket = 35,
    ToggleItemCraft = 36,
    ToggleOreProc = 37,
    ToggleWorldMap = 38,
    ToggleTargetContext = 39,
    TogglePvpRanking = 40,
    ToggleBattleHud = 41,
    ToggleProgressionHub = 42,
    ToggleUpgradeExtHub = 43,
    ToggleExchangeAndTax = 44,
    TogglePoliticsExt = 45,
    ToggleSecurityHub = 46,
    ToggleDebugOverlay = 47,
    ToggleUtilityHub = 48,
    ToggleEmoteExpPanel = 49,
    Hotbar0 = 4,
    Hotbar1 = 5,
    Hotbar2 = 6,
    Hotbar3 = 7,
    Hotbar4 = 8,
    Hotbar5 = 9,
    Hotbar6 = 10,
    Hotbar7 = 11,
    Hotbar8 = 12,
    Hotbar9 = 13
};

struct CharCreateForm
{
    std::uint8_t slotIndex = 0;
    std::string name;
    std::uint8_t raceSexCode = 0; // 0..4 (Bellato M/F, Cora M/F, Accretia)
    std::string classCode = "BWB0";
    std::uint8_t armorPart = 0;
    std::uint8_t pantsPart = 0;
    std::uint8_t glovePart = 0;
    std::uint8_t bootPart = 0;
    std::uint8_t faceIndex = 0;
    std::uint8_t hairIndex = 0;

    [[nodiscard]] std::uint32_t PackBaseShape() const noexcept;
    [[nodiscard]] bool IsValid() const noexcept;
};

struct ChatLogLine
{
    std::uint8_t channel = 1;
    std::string sender;
    std::string text;
};

struct HotbarSlotState
{
    std::uint16_t abilityId = 0;
    std::string label;
    float cooldownTotalSec = 0.0f;
    float cooldownRemainingSec = 0.0f;
};

struct UiWindowOffset
{
    float dx = 0.0f;
    float dy = 0.0f;
};

struct UiSettingsState
{
    bool open = false;
    bool showNameplates = true;
    bool showMinimap = true;
    bool showInventory = false;
    bool showQuestLog = false;
    bool showPartyGuild = false;
    bool showChipWarHud = false;
    bool showCharSheet = false;
    bool showShop = false;
    bool showBank = false;
    bool showUpgrade = false;
    bool showTrade = false;
    bool showNpcDialog = false;
    bool showRaceSpecials = false;
    bool showSkillForce = false;
    bool showGuildWindow = false;
    bool showBuddyList = false;
    bool showMailBox = false;
    bool showPatriarchVote = false;
    bool showClassChange = false;
    bool showDungeonGate = false;
    bool showBuffShop = false;
    bool showAutoMining = false;
    bool showUnitControl = false;
    bool showUtsMarket = false;
    bool showItemCraft = false;
    bool showOreProc = false;
    bool showWorldMap = false;
    bool showTargetContext = false;
    bool showPvpRanking = false;
    bool showBattleHud = false;
    bool showProgressionHub = false;
    bool showUpgradeExtHub = false;
    bool showExchangeAndTax = false;
    bool showPoliticsExt = false;
    bool showSecurityHub = false;
    bool showDebugOverlay = false;
    bool showUtilityHub = false;
    bool showEmoteExpPanel = false;
    bool showCreditsOverlay = false;
    std::uint8_t activeBagTab = 0;
    std::uint8_t activeBankTab = 0;
    std::uint8_t activeBankMode = 0;
    std::uint8_t activeSkillTab = 0;
    std::uint8_t activeGuildTab = 0;
    std::uint8_t activeMailTab = 0;
    std::uint8_t activeOptionsTab = 0;
    std::uint8_t activePatriarchTab = 0;
    std::uint8_t activeAutoMiningTab = 0;
    std::uint8_t activeUnitControlTab = 0;
    std::uint8_t activeUtsTab = 0;
    std::uint8_t activeCraftTab = 0;
    std::uint8_t activeWorldMapTab = 0;
    std::uint8_t activePvpTab = 0;
    std::uint8_t activeProgressionTab = 0;
    std::uint8_t activeUpgradeExtTab = 0;
    std::uint8_t activeExchangeTab = 0;
    std::uint8_t activePoliticsTab = 0;
    std::uint8_t activeSecurityTab = 0;
    std::uint8_t activeUtilityTab = 0;
    std::uint8_t activeChatTab = 0; // 0=All, 1=Normal, 2=Party, 3=Guild, 4=Whisper, 5=System, 6=Race
    std::uint8_t activeEmoteExpTab = 0;
    std::array<UiWindowOffset, 36> windowOffsets{};
    std::uint16_t selectedBuddyIdx = 0;
    std::uint16_t selectedMailIdx = 0;
    std::uint16_t selectedPatriarchIdx = 0;
    std::uint16_t selectedClassIdx = 0;
    std::uint16_t selectedDungeonIdx = 0;
    std::uint16_t selectedUtsIdx = 0;
    std::uint16_t selectedCraftIdx = 0;
    std::uint16_t selectedPortalIdx = 0;
    float renderScale = 1.0f;
    std::uint32_t fpsCap = 0;
    float masterVolume = 1.0f;
    float musicVolume = 0.8f;
    float sfxVolume = 0.9f;
    std::uint8_t activeVendingLevelBracket = 0;
    std::uint8_t selectedCombineCandidate = 0;
    std::uint8_t autoTakeFilterMask = 0x3Fu;
    std::uint8_t selectedCashSetTier = 0;
    std::uint8_t selectedUnitFrameIdx = 0;
    std::uint8_t selectedMacroSlot = 0;
};

struct LoginUiState
{
    std::string host = "127.0.0.1";
    std::uint16_t port = 10001;
    std::string username;
    std::string passwordMasked;
    std::uint8_t activeField = 0;
    std::string statusText;
    bool connecting = false;
};

struct WorldChoiceUi
{
    std::uint16_t index = 0;
    std::string name;
    bool open = true;
};

struct CharSlotUi
{
    std::uint8_t slotIndex = 0;
    std::string name;
    std::string classCode;
    std::uint8_t raceSexCode = 0;
    std::uint8_t level = 0;
    std::uint32_t dalant = 0;
};

struct TargetInfoUi
{
    bool hasTarget = false;
    std::uint32_t serial = 0;
    std::string label;
    float hpRatio = 1.0f;
};

struct UiPointerState
{
    float mouseX = -1.0f;
    float mouseY = -1.0f;
    bool lmbDown = false;
    bool rmbDown = false;
};

enum class UiHitKind : std::uint8_t
{
    None = 0,
    LoginFieldUser,
    LoginFieldPass,
    LoginSubmit,
    LoginQuit,
    ServerRow,
    ServerConnect,
    ServerBack,
    CharSlot,
    CharEnter,
    CharCreateOpen,
    CharBack,
    CreateFieldName,
    CreateRacePrev,
    CreateRaceNext,
    CreateClassPrev,
    CreateClassNext,
    CreateSubmit,
    CreateBack,
    ToolbarToggle,
    WindowClose,
    WindowTitleBar,
    ChatTab,
    ChatInputBox,
    HotbarSlot,
    BagTab,
    BagSlot,
    EquipSlot,
    ShopBuyRow,
    ShopSellDropZone,
    ShopRepairAll,
    BankTab,
    BankSlot,
    BankDepositDalant,
    BankWithdrawDalant,
    UpgradeItemSlot,
    UpgradeTalicSlot,
    UpgradeExecute,
    TradeLock,
    TradeConfirm,
    TradeCancel,
    NpcOpenShop,
    NpcOpenBank,
    NpcAcceptQuest,
    NpcCompleteQuest,
    NpcPortalWarp,
    SpecialMauToggle,
    SpecialAnimusToggle,
    SpecialSiegeToggle,
    SpecialTowerDeploy,
    SpecialMineToggle,
    PartyInviteAccept,
    PartyInviteDecline,
    SkillTab,
    SkillEntry,
    GuildTab,
    BuddyRow,
    BuddyWhisper,
    BuddyRemove,
    MailTab,
    MailRow,
    MailClaim,
    MailDelete,
    MailSend,
    OptionsTab,
    OptionsToggle,
    OptionsSliderDelta,
    MacroRun,
    PatriarchTab,
    PatriarchCandidateRow,
    PatriarchVoteCast,
    PatriarchTaxDelta,
    ClassChangeRow,
    ClassChangeConfirm,
    DungeonGateRow,
    DungeonGateEnter,
    BuffShopBuy,
    AutoMiningTab,
    AutoMiningToggle,
    OreRefineExecute,
    UnitControlTab,
    UnitControlMauMount,
    UnitControlMauRepair,
    UnitControlAnimusSummon,
    UnitControlAnimusAttack,
    UtsTab,
    UtsListingRow,
    UtsBuy,
    UtsRegister,
    UtsCancel,
    CraftTab,
    CraftRecipeRow,
    CraftExecute,
    OreProcExecute,
    WorldMapTab,
    WorldMapPortalRow,
    WorldMapWarp,
    TargetCtxAction,
    PvpTab,
    GuildExtVote,
    GuildExtScramble,
    BankModeTab,
    BankAuthSubmit,
    BankCreatePassSubmit,
    BattleBriefingReady,
    ProgressionTab,
    ProgressionExecute,
    UpgradeExtTab,
    UpgradeExtExecute,
    ExchangeTab,
    ExchangeExecute,
    PoliticsExtTab,
    PoliticsExtExecute,
    SecurityTab,
    SecurityExecute,
    UtilityTab,
    UtilityExecute,
    LobbyRotateLeft,
    LobbyRotateRight,
    LobbyCreditsToggle,
    OptionBlockFlag,
    OptionSettingDelta,
    EmoteExpTab,
    EmoteTrigger,
    ExpRecoveryConfirm,
    PvpResetConfirm,
    HotbarBeltSelect,
    SkillQueueCancel,
    AuxEquipSlot,
    CombineCandidateSelect,
    CombineResultConfirm,
    AutoTakeFilterToggle,
    CashSetPlusClaim,
    UnitStoreSelect,
    UnitStorePurchase,
    VendingBracketSelect,
    VendingSlotRegister,
    PatriarchAction,
    DailyToolClaim,
    MacroSlotBind,
    RaceChoiceBellato,
    RaceChoiceCora,
    RaceChoiceAccretia,
    RaceSelectConfirm,
    RaceSelectBack
};

struct UiHitRect
{
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    UiHitKind kind = UiHitKind::None;
    std::uint32_t param = 0;
};

enum class UiDragSource : std::uint8_t
{
    None = 0,
    BagSlot,
    EquipSlot,
    BankSlot,
    HotbarSlot
};

struct UiDragState
{
    bool active = false;
    UiDragSource source = UiDragSource::None;
    std::uint8_t slot = 0;
    float startX = 0.0f;
    float startY = 0.0f;
    std::string label;
};

struct UiWindowDragState
{
    bool active = false;
    std::uint8_t windowId = 0;
    float lastX = 0.0f;
    float lastY = 0.0f;
};

enum class UiActionKind : std::uint8_t
{
    None = 0,
    ConsumedOnly,
    LobbyFocusField,
    LobbyLoginSubmit,
    LobbyQuit,
    LobbySelectWorld,
    LobbyConnectWorld,
    LobbyBack,
    LobbySelectChar,
    LobbyEnterWorld,
    LobbyOpenCharCreate,
    LobbyCreateRaceDelta,
    LobbyCreateClassDelta,
    LobbyCreateSubmit,
    HotbarActivate,
    HotbarAssignFromBag,
    ChatFocusToggle,
    BagMove,
    BagEquip,
    BagUseOrEquip,
    EquipUnequip,
    ShopBuy,
    ShopSell,
    ShopRepairAll,
    BankDepositItem,
    BankWithdrawItem,
    BankDepositDalant,
    BankWithdrawDalant,
    UpgradeSelectItem,
    UpgradeSelectTalic,
    UpgradeExecute,
    TradeLock,
    TradeConfirm,
    TradeCancel,
    NpcOpenShop,
    NpcOpenBank,
    NpcAcceptQuest,
    NpcCompleteQuest,
    NpcPortalWarp,
    SpecialMauToggle,
    SpecialAnimusToggle,
    SpecialSiegeToggle,
    SpecialTowerDeploy,
    SpecialMineToggle,
    PartyAccept,
    PartyDecline,
    SkillActivate,
    BuddyWhisper,
    BuddyRemove,
    MailClaim,
    MailDelete,
    MailSend,
    MacroRun,
    PatriarchVoteCast,
    PatriarchSetTax,
    ClassChangeConfirm,
    DungeonEnter,
    BuffShopBuy,
    AutoMiningToggle,
    OreRefineExecute,
    UnitMauRepair,
    UnitAnimusAttack,
    UtsBuy,
    UtsRegister,
    UtsCancel,
    CraftMake,
    CraftCombine,
    CraftTalicMix,
    OreProcess,
    WorldPortalWarp,
    TargetCtxWhisper,
    TargetCtxParty,
    TargetCtxTrade,
    TargetCtxBuddy,
    TargetCtxGuild,
    TargetCtxInspect,
    GuildMasterVote,
    GuildNpcScramble,
    BankUnlock,
    BankSetPassword,
    BattleBriefingReady,
    ClassInitReset,
    PvpPointReset,
    CasteRewardClaim,
    AttackPartSelect,
    UpgradeExtExecute,
    CurrencyExchange,
    UtsTaxSet,
    AutoLootToggle,
    PatriarchRegister,
    PatriarchShout,
    CommitteeVote,
    LockAuthSubmit,
    LockChangeSubmit,
    PassResetSubmit,
    PcBangClaim,
    ToolIndexUse,
    LcbCommandExecute,
    WebBoardOpen,
    LobbyRotateLeft,
    LobbyRotateRight,
    OptionBlockToggle,
    OptionSettingDelta,
    EmotePlay,
    ExpRecoveryConfirm,
    PvpResetConfirm,
    HotbarBeltSelect,
    SkillQueueCancel,
    AuxEquipSlot,
    CombineCandidateSelect,
    CombineResultConfirm,
    AutoTakeFilterToggle,
    CashSetPlusClaim,
    UnitStoreSelect,
    UnitStorePurchase,
    VendingBracketSelect,
    VendingSlotRegister,
    PatriarchAction,
    DailyToolClaim,
    MacroSlotBind,
    RaceSelectChoice,
    RaceSelectConfirm,
    RaceSelectBack
};

struct UiAction
{
    bool consumed = false;
    UiActionKind kind = UiActionKind::None;
    std::uint32_t arg0 = 0;
    std::uint32_t arg1 = 0;
};

struct UiItemTooltip
{
    std::string title;
    std::string category;
    std::vector<std::string> lines;
};

struct NpcDialogInfo
{
    std::uint32_t npcSerial = 0;
    std::string npcName = "QUEST NPC";
    std::uint16_t questIndex = 1;
    std::uint16_t portalIndex = 0;
};

struct SkillEntryUi
{
    std::uint16_t abilityId = 0;
    std::uint8_t tab = 0; // 0=Skill, 1=Force, 2=Class
    std::string name;
    std::uint8_t level = 1;
    std::uint16_t fpCost = 0;
    float cooldownSec = 0.0f;
};

struct GuildMemberUi
{
    std::string name;
    std::string rank;
    std::uint8_t level = 1;
    bool online = true;
};

struct GuildInfoUi
{
    std::string guildName;
    std::string masterName;
    std::uint8_t grade = 1;
    std::uint64_t guildDalant = 0;
    std::vector<GuildMemberUi> members;
};

struct BuddyEntryUi
{
    std::uint32_t serial = 0;
    std::string name;
    std::uint8_t level = 1;
    bool online = true;
    std::string location;
};

struct MailEntryUi
{
    std::uint32_t mailId = 0;
    std::string sender;
    std::string subject;
    std::uint64_t attachedDalant = 0;
    bool unread = true;
};

struct PatriarchCandidateUi
{
    std::uint32_t serial = 0;
    std::string name;
    std::uint8_t rank = 0;
    std::uint32_t votes = 0;
};

struct ClassChoiceUi
{
    std::string classCode;
    std::string className;
    std::uint8_t tier = 1;
};

struct DungeonGateUi
{
    std::uint32_t gateSerial = 0;
    std::string name;
    std::uint8_t minLevel = 1;
    std::uint32_t remainingSec = 0;
    bool open = true;
};

struct BuffShopItemUi
{
    std::uint16_t itemId = 0;
    std::string name;
    std::uint32_t cashPrice = 0;
    std::uint32_t durationMin = 30;
};

struct UtsListingUi
{
    std::uint32_t listingId = 0;
    std::string itemName;
    std::string sellerName;
    std::uint64_t priceDalant = 0;
};

struct CraftRecipeUi
{
    std::uint16_t recipeId = 0;
    std::string name;
    std::uint8_t mode = 0; // 0=Make, 1=Combine, 2=TalicMix
    std::uint32_t feeDalant = 0;
};

struct WorldPortalUi
{
    std::uint16_t portalIndex = 0;
    std::string mapName;
    std::uint8_t minLevel = 1;
    std::uint32_t feeDalant = 0;
};

struct PvpRankingRowUi
{
    std::uint16_t rank = 1;
    std::string name;
    std::uint32_t kills = 0;
    std::uint32_t pvpPoints = 0;
};

struct TrunkLogRowUi
{
    std::string action;
    std::string detail;
};

struct DebugOverlayStats
{
    float avgFrameMs = 0.0f;
    float p95FrameMs = 0.0f;
    std::uint32_t drawCalls = 0;
    std::uint32_t entities = 0;
    float workingSetMb = 0.0f;
    std::uint32_t audioVoices = 0;
};

struct HudSnapshot
{
    std::uint32_t viewportWidth = 1920;
    std::uint32_t viewportHeight = 1080;
    core::Mat4 viewProj{};
    core::Vec3 cameraPos{};
    core::Vec3 localPos{};
    std::uint16_t mapIndex = 0;
    std::string characterName;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 1;
    std::uint32_t fp = 0;
    std::uint32_t maxFp = 1;
    std::uint32_t sp = 0;
    std::uint32_t maxSp = 1;
    std::uint32_t dp = 0;
    std::uint32_t maxDp = 1;
    double fps = 0.0;
    const world::EntityStore* store = nullptr;
    const world::CombatSystem* combat = nullptr;
    const world::RpgSystems* rpg = nullptr;
    const world::EndgameSystems* endgame = nullptr;
    const world::SynaptixMods* mods = nullptr;
    std::span<const std::uint32_t> visibleDense;
    const LoginUiState* loginUi = nullptr;
    std::span<const WorldChoiceUi> worldsUi;
    std::size_t selectedWorldIdx = 0;
    std::span<const CharSlotUi> charsUi;
    std::size_t selectedCharIdx = 0;
    std::string chatDraft;
    TargetInfoUi targetUi{};
    std::string controlsHint;
    const data::ItemNames* itemNames = nullptr;
    const data::ItemTables* itemTables = nullptr;
    UiPointerState pointer{};
    std::uint8_t upgradeItemBagSlot = 0xFFu;
    std::uint8_t upgradeTalicBagSlot = 0xFFu;
    NpcDialogInfo npcDialog{};
    bool hasIconAtlas = false;
    bool hasMinimapRadar = false;
    bool hasLoadingBackdrop = false;
    bool hasBootLoading = false;
    bool hasTitleLogo = false;
    bool hasIntroLogo = false;
    bool hasMapLoadingFrame = false;
    float bootLoadingProgress = 0.0f;
    std::string bootLoadingStage;
    std::uint8_t selectedRaceIndex = 0;
    std::uint32_t iconAtlasCount = 0;
    std::uint32_t iconGridCols = 8;
    std::uint32_t iconGridRows = 8;
    render::UiSkinAtlasInfo skinAtlas{};
    const render::UiSpriteAtlas* spriteAtlas = nullptr;
    float localFacingRad = 0.0f;
    float minimapWorldHalfExtent = 1200.0f;
    std::string pendingPartyInviter;
    std::uint16_t pendingPartyInviterIndex = 0;
    std::span<const SkillEntryUi> skillsUi;
    const GuildInfoUi* guildUi = nullptr;
    std::span<const BuddyEntryUi> buddiesUi;
    std::span<const MailEntryUi> mailsUi;
    std::span<const PatriarchCandidateUi> patriarchCandidatesUi;
    std::string currentPatriarchName;
    std::uint8_t currentTaxRate = 5;
    std::span<const ClassChoiceUi> classChoicesUi;
    std::span<const DungeonGateUi> dungeonGatesUi;
    std::span<const BuffShopItemUi> buffShopItemsUi;
    std::uint64_t cashBalance = 0;
    bool autoMiningActive = false;
    std::uint8_t autoMiningBatteryPct = 100;
    std::uint32_t autoMiningOres = 0;
    std::span<const UtsListingUi> utsListingsUi;
    std::span<const CraftRecipeUi> craftRecipesUi;
    std::span<const WorldPortalUi> worldPortalsUi;
    std::span<const PvpRankingRowUi> pvpRankingUi;
    std::span<const TrunkLogRowUi> trunkLogsUi;
    std::uint32_t pvpKills = 0;
    std::uint32_t pvpPoints = 0;
    std::uint32_t goldPoints = 0;
    std::uint32_t killPoints = 0;
    bool trunkHasPassword = false;
    bool trunkUnlocked = true;
    std::string battleBriefingText;
    std::uint32_t battleRemainingSec = 0;
    std::uint32_t battleScoreA = 0;
    std::uint32_t battleScoreB = 0;
    bool secondPassLocked = false;
    bool autoLootEnabled = false;
    std::uint8_t utsTaxRatePct = 5;
    std::string eventNoticeText;
    DebugOverlayStats debugStats{};
    std::string pcBangTierName;
    std::uint32_t pcBangRemainMin = 0;
    std::uint32_t playTimeMinutes = 0;
    std::string lcbCommanderName;
    std::string webBoardNotice;
    std::string popDialogText;
    Wave7HudSnapshotExt wave7{};
    Wave8HudSnapshotExt wave8{};
    Wave9HudSnapshotExt wave9{};
    Wave11HudSnapshotExt wave11{};
};

struct UiBuildMetrics
{
    std::uint32_t totalQuads = 0;
    std::uint32_t nameplatesProjected = 0;
    double buildMs = 0.0;
};

// Unified UI state machine, hotkey router, and single-pass batched quad/nameplate builder.
class UiSystem
{
public:
    UiSystem();

    void SetScreen(UiScreen screen) noexcept { screen_ = screen; }
    [[nodiscard]] UiScreen Screen() const noexcept { return screen_; }

    CharCreateForm& CharCreate() noexcept { return charCreate_; }
    [[nodiscard]] const CharCreateForm& CharCreate() const noexcept { return charCreate_; }
    UiSettingsState& Settings() noexcept { return settings_; }
    [[nodiscard]] const UiSettingsState& Settings() const noexcept { return settings_; }

    void PushChatMessage(std::uint8_t channel, std::string_view sender, std::string_view text);
    void ShowGmNotice(std::string_view text, float durationSec = 8.0f);
    void ConfigureHotbarSlot(std::size_t index, std::uint16_t abilityId, std::string_view label);
    void OnHotkey(UiHotkey key) noexcept;

    void Step(float dtSeconds, const world::CombatSystem* combat = nullptr);
    UiBuildMetrics BuildFrameQuads(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& outQuads) const;

    [[nodiscard]] static UiItemTooltip FormatItemTooltip(const world::RpgItem& item, const data::ItemNames* names,
                                                         const data::ItemTables* tables,
                                                         const world::RpgItem* equippedCompare = nullptr);
    [[nodiscard]] static std::vector<TooltipColorSpan> ParseRichTooltipMarkup(std::string_view markup);
    [[nodiscard]] static UiItemTooltip FormatSkillForceTooltip(const SkillForceTooltipInput& input);
    [[nodiscard]] static UiItemTooltip FormatMauUnitTooltip(const MauUnitTooltipInput& input);
    [[nodiscard]] static UiItemTooltip FormatAnimusTowerTooltip(const AnimusTowerTooltipInput& input);
    [[nodiscard]] static std::vector<std::string> ExpandSpecialItemModifiers(const world::RpgItem& item,
                                                                             const data::ItemTables* tables);
    [[nodiscard]] static bool ValidateCharacterOrGuildName(std::string_view name, std::string* outReason = nullptr);
    [[nodiscard]] static BagWindowSavedPosUi DecodeBagWindowPositions(std::uint32_t dwInven,
                                                                      const std::array<std::uint32_t, 5>& dwInvenWin);
    [[nodiscard]] static PackedIconCellUi ResolvePackedIconCell(std::uint32_t packedId) noexcept;
    [[nodiscard]] static std::uint32_t ResolveChatBubbleColorArgb(std::uint8_t channel) noexcept;
    [[nodiscard]] static NpcServiceRouteResult RouteNpcServiceAction(std::uint16_t actionCode) noexcept;
    [[nodiscard]] static BoardManagerMsgResult RouteBoardManagerMessage(std::uint16_t msgId) noexcept;
    [[nodiscard]] static ItemBoardActionResult RouteItemBoardAction(ItemBoardOpKind op, std::uint8_t srcBoard,
                                                                     std::uint8_t dstBoard, std::uint8_t srcSlot,
                                                                     std::uint8_t dstSlot,
                                                                     std::uint16_t splitQty = 0u) noexcept;
    [[nodiscard]] static UpgradeMaterialScanResult ScanUpgradeMaterials(
        std::span<const world::RpgItem> bagItems) noexcept;
    [[nodiscard]] static CashShopCartValidation ValidateCashShopCart(std::uint64_t unitCashPrice,
                                                                     std::uint32_t quantity,
                                                                     std::uint64_t playerCashBalance,
                                                                     bool isGift,
                                                                     std::string_view recipientName = {}) noexcept;
    [[nodiscard]] static ShopTradeCartPreview PreviewShopTradeCart(std::uint64_t unitDalant, std::uint32_t quantity,
                                                                   std::uint8_t taxRatePct, bool isSell);
    [[nodiscard]] static VendingBoardTooltipUi FormatVendingBoardTooltip(std::string_view itemName,
                                                                         std::string_view sellerName,
                                                                         std::uint64_t priceDalant,
                                                                         std::uint8_t taxRatePct);
    [[nodiscard]] static EventCombinePreviewUi EvaluateEventItemCombine(std::span<const world::RpgItem> slots,
                                                                        std::uint32_t feeDalant);
    [[nodiscard]] static MacroCommandParseResult ParseMacroSystemCommand(std::string_view rawCommand,
                                                                         std::string_view speakerName);
    [[nodiscard]] static QbiTargetPointUi ResolveQbiUiTarget(std::uint16_t targetId, std::uint32_t viewportWidth,
                                                             std::uint32_t viewportHeight) noexcept;
    [[nodiscard]] static std::vector<KeyMapBindingUi> LoadKeyMapIniOrDefault(std::string_view iniText);
    [[nodiscard]] static OreStackSplitResult EvaluateOreInventorySplit(std::uint16_t oreCode, std::uint16_t stackQty,
                                                                       std::uint16_t requestedSplit) noexcept;
    [[nodiscard]] static std::uint64_t ComputeCashShopBasketTotal(std::span<const CashShopBasketEntryUi> entries) noexcept;
    [[nodiscard]] static bool CanPurchaseCashLimitedEdition(const CashLimitedEditionUi& item,
                                                            std::uint64_t playerCash) noexcept;
    [[nodiscard]] static std::uint8_t ResolveLinkWindowFlatIndex(std::uint8_t tab, std::uint8_t slot) noexcept;
    [[nodiscard]] static std::vector<std::string> FormatCharInfoBoardLines(const CharInfoBoardUi& info);
    [[nodiscard]] static std::vector<GuildFindEntryUi> FilterGuildFindEntries(
        std::span<const GuildFindEntryUi> entries, std::string_view query);
    [[nodiscard]] static std::vector<std::string> FormatQuestWindowRewardTooltip(const QuestRewardPreviewUi& q);
    [[nodiscard]] static QbiProcessorEvalResult EvaluateQbiCursorStep(std::uint16_t cursorTargetId,
                                                                      bool cursorMovedInZone) noexcept;
    [[nodiscard]] static QbiProcessorEvalResult EvaluateQbiUiStep(std::uint16_t uiTargetId,
                                                                  bool targetWindowOpen) noexcept;
    [[nodiscard]] static ItemStackSplitTierResult ComputeItemWindowTierSplit(std::uint8_t tierIndex,
                                                                             std::uint16_t stackQty) noexcept;
    [[nodiscard]] static bool ActivateBeltOrBagItem(std::uint8_t beltIdx, std::uint8_t slotIdx,
                                                      std::uint16_t abilityOrItemId) noexcept;
    [[nodiscard]] static UiItemTooltip FormatBoardObjectInspectTooltip(std::uint8_t kind, std::string_view title,
                                                                       std::uint32_t statA, std::uint32_t statB);
    [[nodiscard]] static bool ValidatePostBoardSend(std::string_view recipient, std::string_view subject,
                                                      std::uint64_t attachedDalant,
                                                      std::uint64_t playerDalant) noexcept;
    [[nodiscard]] static TradeBoardLockStatus EvaluateTradeBoardLock(bool selfLocked, bool partnerLocked,
                                                                     std::uint32_t stagedItemCount) noexcept;
    [[nodiscard]] static std::string FormatJournalBoardEntry(std::string_view title, std::uint32_t kills,
                                                             std::uint32_t targetKills, bool completed);
    [[nodiscard]] static std::uint8_t MapBeltSkillSlotIndex(std::uint8_t belt, std::uint8_t slot) noexcept;
    [[nodiscard]] static std::string FormatPcRoomItemBanner(std::string_view tierName, std::uint32_t remainMin);
    [[nodiscard]] static std::string ResolveGuiHelpTopicText(std::uint16_t topicId);
    [[nodiscard]] static NuclearBombMarkerUi ProjectNuclearBombMarker(float worldX, float worldZ, float localX,
                                                                      float localZ, float halfExtent) noexcept;
    [[nodiscard]] static std::vector<std::string> SplitNoticeBoardChunks(std::string_view text);
    [[nodiscard]] static std::string FormatLocalizedDuration(std::uint32_t totalSeconds);
    [[nodiscard]] static std::uint64_t ApplyCashShopCoupons(std::uint64_t basePrice,
                                                              std::span<const CashCouponSlotUi> coupons) noexcept;
    [[nodiscard]] static std::vector<ShipRouteWaypointUi> BuildShipRouteWaypoints(float x0, float y0, float x1,
                                                                                  float y1);
    [[nodiscard]] static void SortPatriarchTaxShares(std::vector<PatriarchTaxShareUi>& shares) noexcept;
    [[nodiscard]] static UiItemTooltip FormatWave11ItemTooltip(const Wave11TooltipInput& in);
    [[nodiscard]] static std::vector<std::string> ParseChatBlockDataDat(std::string_view datText);
    [[nodiscard]] static void PushChatMruHistory(std::vector<std::string>& mru, std::string_view line);
    [[nodiscard]] static std::string FormatResurrectionPrompt(std::uint32_t remainingSec);
    [[nodiscard]] static NameplateStyleArgB ResolveNameplateColor(std::uint8_t relationKind, bool isParty,
                                                                    bool isGuild, bool isStealthed,
                                                                    bool isWanted) noexcept;
    [[nodiscard]] static std::uint8_t ResolvePvpGradeBadgeTier(std::uint8_t grade) noexcept;
    void RebuildHitRects(const HudSnapshot& snap) const;
    [[nodiscard]] UiAction HandleMouseMove(float x, float y);
    [[nodiscard]] UiAction HandleMouseDown(float x, float y, std::uint8_t button, const HudSnapshot& snap);
    [[nodiscard]] UiAction HandleMouseUp(float x, float y, std::uint8_t button, const HudSnapshot& snap);
    [[nodiscard]] bool CloseTopmostWindow() noexcept;
    [[nodiscard]] std::span<const UiHitRect> LastHitRects() const noexcept { return hitRects_; }
    [[nodiscard]] const UiDragState& DragState() const noexcept { return drag_; }

    void SetChatInputFocused(bool focused) noexcept { chatInputFocused_ = focused; }
    [[nodiscard]] bool IsChatInputFocused() const noexcept { return chatInputFocused_; }
    [[nodiscard]] std::uint8_t ActiveHotbarBelt() const noexcept { return activeBelt_; }
    [[nodiscard]] std::uint8_t LastActivatedSlot() const noexcept { return lastActivatedSlot_; }
    [[nodiscard]] const std::deque<ChatLogLine>& ChatHistory() const noexcept { return chatHistory_; }
    [[nodiscard]] const std::string& GmNoticeText() const noexcept { return gmNoticeText_; }

    static void AppendRect(std::vector<render::UiQuadInstance>& out, float x, float y, float w, float h, float r,
                           float g, float b, float a);
    [[nodiscard]] static float MeasureTextWidth(std::string_view text, float charW, float charH) noexcept;
    static void AppendText(std::vector<render::UiQuadInstance>& out, float x, float y, float charW, float charH,
                           std::string_view text, float r, float g, float b, float a);
    static void AppendIcon(std::vector<render::UiQuadInstance>& out, float x, float y, float w, float h,
                           std::uint32_t iconIndex, std::uint32_t gridCols = 8u, std::uint32_t gridRows = 8u);
    static void AppendSkinQuad(std::vector<render::UiQuadInstance>& out, const render::UiSkinAtlasInfo& atlas,
                               render::UiSkinPart part, float x, float y, float w, float h, float r = 1.0f,
                               float g = 1.0f, float b = 1.0f, float a = 1.0f, float fbR = 0.04f, float fbG = 0.06f,
                               float fbB = 0.10f, float fbA = 0.90f);
    static void AppendSkinNineSlice(std::vector<render::UiQuadInstance>& out, const render::UiSkinAtlasInfo& atlas,
                                    render::UiSkinPart part, float x, float y, float w, float h,
                                    float borderPx = 8.0f, float r = 1.0f, float g = 1.0f, float b = 1.0f,
                                    float a = 1.0f, float fbR = 0.04f, float fbG = 0.06f, float fbB = 0.10f,
                                    float fbA = 0.90f);

private:
    void BuildLobbyQuads(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& out) const;
    void BuildNameplatesAndPopups(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& out,
                                  std::uint32_t& outProjected) const;

    UiScreen screen_ = UiScreen::Splash;
    CharCreateForm charCreate_{};
    UiSettingsState settings_{};
    std::deque<ChatLogLine> chatHistory_;
    std::string gmNoticeText_;
    float gmNoticeRemainingSec_ = 0.0f;
    std::array<HotbarSlotState, 10> hotbar_{};
    std::array<std::array<HotbarSlotState, 10>, 4> hotbarBelts_{};
    bool chatInputFocused_ = false;
    std::uint8_t activeBelt_ = 0;
    std::uint8_t lastActivatedSlot_ = 0xFFu;
    mutable std::vector<UiHitRect> hitRects_;
    UiPointerState pointer_{};
    UiDragState drag_{};
    UiWindowDragState windowDrag_{};
};
} // namespace synaptix::ui
