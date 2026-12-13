#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 1. CBoardObject / CObjectBoard / CMacroItem / CItemData / CGroundItem / CAnimusItem
// ---------------------------------------------------------------------------
enum class BoardObjectType : std::uint8_t
{
    Item = 0,
    SkillForce = 1,
    Animus = 2,
    Unit = 3,
    Gesture = 4,
    Macro = 5,
    None = 0xFFu
};

enum class BoardFactoryTag : std::uint8_t
{
    ItemData = 1,
    SkillForce = 2,
    Animus = 3,
    UnitPart = 4,
    UnitBullet = 5,
    Gesture = 6,
    Macro = 7
};

inline constexpr std::uint32_t kInvalidBoardSerial = 0xFFFFFFFFu;
inline constexpr std::uint32_t kDefaultGroundMeshId = 41218u; // sub_0046E160 (.c:191316)

struct Type11EffectEntry
{
    std::uint8_t effectType = 0;
    float perItemValue = 0.0f;
    float maxCap = 0.0f;
};

struct CItemData
{
    std::uint8_t tableCode = 0xFFu;
    std::uint32_t itemIndex = 0;
    std::uint32_t serial = kInvalidBoardSerial;
    std::uint32_t modelCode = 0;
    std::uint32_t meshCode = 0;
    std::uint8_t quantity = 1;
    bool stackable = false;
    std::uint32_t upgradeBits = 0xFFFFFFFFu;
    std::uint32_t durability = 0;
    std::uint32_t maxDurability = 0;
    std::uint8_t equipLevelMin = 1;
    std::uint8_t equipLevelMax = 0xFFu;
    std::int8_t expertGradeRequired = 0;
    std::array<std::uint8_t, 2> masterySlots{0xFFu, 0xFFu};
    std::array<std::uint8_t, 2> masteryLevelsReq{0xFFu, 0xFFu};
    std::uint8_t raceAllowedMask = 0xFFu;
    bool isTradeLocked = false;
    bool isAuctionLocked = false;
    bool isSpecialFlag = false; // sub_477FA0 (.c:197043)
    std::uint32_t type11GroupId = 0;
    std::vector<Type11EffectEntry> type11Effects;
    std::string type1CRaceTag;
    std::uint32_t ammoSubType = 0;
    std::vector<std::uint8_t> potionEffectIds;

    // sub_004637E0 (.c:185290): attack hand/group (1..4) or table-7 flag
    [[nodiscard]] std::int8_t GetAttackHandGroup() const noexcept;

    // sub_00463890 (.c:185349): melee (0), ranged (1), or non-weapon/unknown (-1)
    [[nodiscard]] std::int8_t ClassifyMeleeOrRanged() const noexcept;

    // sub_00463D00 (.c:185502): match potion effect IDs against active effects
    [[nodiscard]] bool MatchesPotionEffects(std::span<const std::uint8_t> targetActiveEffects) const noexcept;

    // sub_4631F0 (.c:185117): same tableCode & itemIndex
    [[nodiscard]] bool IsSameItemKind(const CItemData& other) const noexcept;

    // sub_4632C0 (.c:185143): tableCode 1..10
    [[nodiscard]] bool IsEquippableTable() const noexcept;
};

struct AnimusLevelRecord
{
    std::uint8_t level = 1;
    std::uint64_t expThreshold = 0;
    std::uint32_t maxHp = 100;
    std::uint32_t maxFp = 100;
    std::uint32_t regenIntervalMs = 1000;
    std::uint32_t hpRegenAmount = 1;
};

struct CAnimusItem
{
    std::uint8_t animusType = 0;
    std::uint8_t level = 1;
    std::uint64_t exp = 0;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t fp = 0;
    std::uint32_t maxFp = 0;
    float expPercent = 0.0f;

    // sub_00467480 (.c:187456): update EXP, level table lookup, HP/FP clamping & UI %
    void UpdateExpAndStats(std::uint64_t newExp, std::span<const AnimusLevelRecord> levelTable) noexcept;
    void SetHp(std::uint32_t newHp) noexcept;
    void SetFp(std::uint32_t newFp) noexcept;
};

struct CMacroItem
{
    std::uint8_t boardType = 7;
    std::int32_t presetIndex = -1;
    std::uint32_t serial = kInvalidBoardSerial;
    std::uint32_t itemIndex = kInvalidBoardSerial;
    std::uint32_t nameStringId = 0; // 0x8EC..0x8F0
    std::uint32_t iconIndex = 0;
    std::uint8_t category = 0; // 1 (presets 0..2) or 2 (presets 3..4)

    // sub_0046B7B0 (.c:189818): preset 0..4 initializer
    bool InitPreset(std::uint8_t typeTag, std::int32_t preset) noexcept;
};

struct CGroundItem
{
    std::uint8_t objectType = 2;
    std::uint8_t gradeNibble = 0xFFu;
    std::uint32_t serial = kInvalidBoardSerial;
    std::uint32_t itemIndex = kInvalidBoardSerial;
    std::uint32_t meshId = kDefaultGroundMeshId;
    std::uint8_t glowType = 5u;
    std::uint32_t secondaryMeshId = kDefaultGroundMeshId;
    std::uint8_t secondaryGlowType = 5u;
    std::uint32_t state = 0;
    float animPhase = 0.0f;
    std::array<std::uint8_t, 10> extraBytes{};

    // sub_0046E160 (.c:191304): reset ground item state
    void Reset(float randomPhase = 0.0f) noexcept;

    // sub_0046E260 (.c:191343): apply mesh + talic glow nibble bits 20..23
    bool SetItemMeshAndGlow(std::uint8_t tableCode, std::uint32_t encodedIndex, std::uint32_t recordMeshCode,
                            bool skipGradeGlow = false) noexcept;
};

struct CBoardObject
{
    BoardObjectType objectType = BoardObjectType::None;
    BoardFactoryTag factoryTag = BoardFactoryTag::ItemData;
    std::uint32_t serial = kInvalidBoardSerial;
    std::uint32_t linkCount = 0;
    bool usable = true;
    bool locked = false;
    bool shopSourced = false;
    CItemData item{};
    CAnimusItem animus{};
    CMacroItem macro{};
    std::uint32_t sfRecordIndex = 0;
    std::uint32_t sfMasteryData = 0;
    std::uint32_t unitFrameIndex = 0;

    [[nodiscard]] bool IsEmpty() const noexcept { return objectType == BoardObjectType::None; }
};

// sub_0046B010 (.c:189532): link/copy item/SF/animus/unit into CBoardObject slot
[[nodiscard]] bool LinkBoardObject(CBoardObject& dst, const CBoardObject& src,
                                   std::uint32_t resolvedSfRecordIndex = 0) noexcept;

// sub_0046BF80 (.c:190052) & sub_0046C640 (.c:190280): CBoardObject factory by type tag
[[nodiscard]] std::optional<CBoardObject> CreateBoardObjectByTag(std::uint8_t tag, std::uint8_t subCode,
                                                                 std::uint32_t indexOrPreset) noexcept;

class CObjectBoard
{
public:
    std::vector<CBoardObject> objects;

    // sub_0046C5A0 (.c:190248): search by object type + serial
    [[nodiscard]] const CBoardObject* FindByTypeAndSerial(BoardObjectType type,
                                                            std::uint32_t serial) const noexcept;

    // sub_0045FCD0 (.c:183382): search active array by serial (rejects -1)
    [[nodiscard]] const CBoardObject* FindBySerial(std::uint32_t serial) const noexcept;
};

// ---------------------------------------------------------------------------
// 2. CItemBoard / CEquipBoard / CInvenBoard
// ---------------------------------------------------------------------------
struct EquipPlayerContext
{
    std::uint8_t raceCode = 0; // 0=Bellato, 1=Cora, 2=Accretia
    std::uint8_t level = 1;
    std::int16_t levelEquipBonus = 0;
    std::array<std::uint8_t, 9> masteries{};
    std::array<std::uint8_t, 9> masteryCaps{99, 99, 99, 99, 99, 99, 99, 99, 99};
    std::uint8_t expertGrade = 0;
    bool dualWieldUnlocked = true;
    bool isGmBypass = false;
    bool inCombat = false;
    bool isAvatarRestrictState = false; // 0x70000004
    bool hasShieldIncompatibleBuff = false;
    bool tradeOpen = false;
    bool tradeBusy = false;
};

struct EquipCheckResult
{
    bool eligible = false;
    std::uint32_t errorStringId = 0;
};

class CEquipBoard
{
public:
    static constexpr std::size_t kTotalEquipSlots = 16;      // byte_A9D24C[16]
    static constexpr std::size_t kCachedEquipSlotCount = 7;  // sub_00470DB0 (.c:192742)

    std::array<CBoardObject, kTotalEquipSlots> slots{};
    std::array<std::int32_t, kCachedEquipSlotCount> cachedSlotSerials{-1, -1, -1, -1, -1, -1, -1};

    // sub_00472090 (.c:193496): equip slot eligibility
    [[nodiscard]] EquipCheckResult CheckEquipEligibility(const CItemData& item, std::uint8_t equipSlot,
                                                         const EquipPlayerContext& player) const noexcept;

    // sub_00470DB0 (.c:192742): cache 7 equip slot serials
    void RefreshEquipSlotIdCache() noexcept;

    // sub_00477820 (.c:196815): total stack quantity matching target item
    [[nodiscard]] std::uint32_t CountMatchingItems(const CItemData& target) const noexcept;

    // sub_00477930 (.c:196850): max cap among type 0x11 items in same group
    [[nodiscard]] float GetMaxType11EffectCap(const CItemData& refItem, std::size_t effectIdx) const noexcept;

    // sub_00477AA0 (.c:196894): sum of clamped per-item bonuses for type 0x11 group
    [[nodiscard]] float GetClampedType11GroupBonus(const CItemData& refItem, std::size_t effectIdx) const noexcept;

    // sub_00477D00 (.c:196965): total type 0x11 effect bonus across all groups
    [[nodiscard]] float GetTotalType11EffectBonus(std::uint8_t effectType,
                                                  bool globalSpecialEnabled) const noexcept;

    // sub_00478300 (.c:197167): type 0x1C race match on board
    [[nodiscard]] bool HasMatchingType1CRaceItem(std::int32_t raceQuery,
                                                 std::uint8_t playerRaceCode) const noexcept;
};

struct BoardClickOutcome
{
    bool handled = false;
    bool success = false;
    std::uint32_t errorStringId = 0;
    std::uint32_t infoStringId = 0;
    std::uint32_t sfxId = 0;
    std::uint8_t routedHandlerMode = 0;
    bool sentPacket = false;
    std::uint16_t packetParamA = 0;
    std::uint16_t packetParamB = 0;
};

class CInvenBoard
{
public:
    static constexpr std::size_t kBagCount = 5;
    static constexpr std::size_t kSlotsPerBag = 20;
    static constexpr std::uint8_t kMaxStack = 99;

    std::array<std::array<CBoardObject, kSlotsPerBag>, kBagCount> bags{};
    std::array<bool, kBagCount> bagUnlocked{true, false, false, false, false};
    std::array<std::int32_t, kBagCount * kSlotsPerBag> cachedBagSerials{};
    std::uint32_t cacheStateFlag = 0;

    std::optional<CBoardObject> cursorItem;
    std::uint8_t cursorSrcBoardMode = 0;
    std::uint8_t cursorSrcBag = 0;
    std::uint8_t cursorSrcSlot = 0;

    CInvenBoard() noexcept;

    // sub_004738C0 (.c:194344): cache 5x20 bag item serials
    void RefreshBagIdCache() noexcept;

    // sub_00478600 (.c:197281): search type-15 ammo outside subtypes 5..10
    [[nodiscard]] std::optional<std::pair<std::uint8_t, std::uint8_t>> FindFirstNonSpecialAmmo(
        bool hasWeaponEquipped) const noexcept;

    // sub_00476ED0 (.c:196492): quick-use / equip / packet dispatch
    [[nodiscard]] BoardClickOutcome QuickUseOrEquip(std::uint8_t bag, std::uint8_t slot, CEquipBoard& equip,
                                                      const EquipPlayerContext& player,
                                                      bool isAvatarBusy) noexcept;

    // sub_004771C0 (.c:196609): pickup/place item into first free bag slot
    [[nodiscard]] BoardClickOutcome PickupAndPlaceFromServer(const CBoardObject& item, std::uint8_t dstBag,
                                                               std::uint8_t dstSlot) noexcept;

    // sub_00479120 (.c:197720): stack merge check + quantity transfer
    [[nodiscard]] bool CanMergeStack(std::uint8_t dstBag, std::uint8_t dstSlot, CBoardObject& srcObj) noexcept;

    // sub_00479200 (.c:197754): place object into board slot with lock/auction sync
    [[nodiscard]] bool PlaceObjectInSlot(std::uint8_t bag, std::uint8_t slot, const CBoardObject& obj,
                                         bool isTradeLocked = false, bool isAuctionLocked = false) noexcept;

    // sub_00479450 (.c:197849): pickup/grab gate
    [[nodiscard]] bool CanGrabSlot(std::uint8_t bag, std::uint8_t slot, std::uint8_t activeBoardMode,
                                   bool boardLocked) const noexcept;

    // sub_00479550 (.c:197880): place/drop validation
    [[nodiscard]] BoardClickOutcome ValidateDropTarget(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                       std::uint8_t dstSlot, bool shopOpen) noexcept;

    // sub_004796A0 (.c:197937): stack merge / swap target validation
    [[nodiscard]] BoardClickOutcome ValidateMergeOrSwapTarget(
        std::uint8_t dstBoardMode, std::uint8_t dstBag, std::uint8_t dstSlot, const EquipPlayerContext& player,
        std::uint32_t activeSkillItemSerial = kInvalidBoardSerial) const noexcept;

    // sub_004799E0 (.c:198045): empty slot placement & mode-39 click router
    [[nodiscard]] BoardClickOutcome RouteEmptySlotClick(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                        std::uint8_t dstSlot) noexcept;

    // sub_00479B70 (.c:198109): swap / stack-merge dispatch
    [[nodiscard]] BoardClickOutcome DispatchSwapOrMerge(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                        std::uint8_t dstSlot) noexcept;

    // sub_00479C40 (.c:198152): stack merge capped at 99
    [[nodiscard]] bool MergeCursorStackCap99(std::uint8_t dstBag, std::uint8_t dstSlot) noexcept;

    // sub_00479F60 (.c:198274): split stack into target slot
    [[nodiscard]] bool SplitStackToSlot(std::uint8_t dstBag, std::uint8_t dstSlot,
                                        std::uint8_t splitQty) noexcept;

    // sub_0047A490 (.c:198481): swap cursor with slot + SFX (0x42A6B / 0x42A70)
    [[nodiscard]] BoardClickOutcome SwapCursorWithSlot(std::uint8_t dstBoardMode, std::uint8_t dstBag,
                                                       std::uint8_t dstSlot) noexcept;

    // sub_0047A7D0 (.c:198603): destroy/sell guard (error 0x175)
    [[nodiscard]] BoardClickOutcome GuardDestroyOrSell(std::uint8_t bag, std::uint8_t slot, bool shopOpen,
                                                       bool shopBusy) const noexcept;

    // sub_0047A9D0 (.c:198693): server equip/shop swap
    [[nodiscard]] BoardClickOutcome ServerShopEquipSwap(std::uint8_t bag, std::uint8_t slot,
                                                        CBoardObject& shopBoardSlot, bool shopOpen,
                                                        bool shopBusy) noexcept;

    // sub_0048B790 (.c:208085): page durability/price refresh
    std::uint32_t RefreshPagePricesAndDurability(std::span<const std::uint32_t> tradeBoardSerials) noexcept;

    [[nodiscard]] std::optional<std::pair<std::uint8_t, std::uint8_t>> FindFirstFreeSlot() const noexcept;
};

// ---------------------------------------------------------------------------
// 3. CUnitItem (MAU parts/weapons/backpack/stats)
// ---------------------------------------------------------------------------
struct UnitSlotItem
{
    bool activeFlag = false;
    std::uint8_t tableCode = 0;
    std::uint32_t itemIndex = 0;
    std::uint32_t serial = kInvalidBoardSerial;
    std::uint32_t defense = 0;
    float delayReduction = 0.0f;
    std::uint8_t moveSpeedBonus = 0;
    std::array<std::int16_t, 5> elementalResists{};
    std::int8_t ammoType = -1;
    std::uint32_t ammoCount = 0;
};

struct UnitFrameInitData
{
    std::uint32_t frameIndex = 0;
    float baseDelay = 1.0f;
    std::array<std::uint32_t, 6> defaultPartIndices{};
};

struct UnitSyncPayload
{
    std::uint32_t frameIndex = 0;
    float baseDelay = 1.0f;
    std::array<std::optional<UnitSlotItem>, 6> parts{};
    std::array<std::optional<UnitSlotItem>, 2> weapons{};
    std::array<std::optional<UnitSlotItem>, 8> backpacks{};
};

class CUnitItem
{
public:
    static constexpr std::size_t kPartCount = 6;     // slots 37..42
    static constexpr std::size_t kWeaponCount = 2;   // slots 40..41
    static constexpr std::size_t kBackpackCount = 8; // slots 0..7

    bool active = false;
    std::uint32_t unitKey = 0;
    std::uint32_t frameIndex = 0;
    float baseDelay = 0.0f;
    std::uint8_t pendingReloadWeaponSlot = 0xFFu;
    std::uint8_t pendingReloadBackpackIndex = 0xFFu;
    std::array<std::optional<UnitSlotItem>, kPartCount> parts{};
    std::array<std::optional<UnitSlotItem>, kWeaponCount> weapons{};
    std::array<std::optional<UnitSlotItem>, kBackpackCount> backpacks{};

    // sub_004682E0 (.c:187957): initialize unit frame + 6 default parts
    bool InitFromFrame(const UnitFrameInitData& frame) noexcept;

    // sub_00468480 (.c:188008): sync 6 parts
    bool SyncParts(const UnitSyncPayload& payload) noexcept;

    // sub_00468510 (.c:188024): sync 2 weapons
    bool SyncWeapons(const UnitSyncPayload& payload) noexcept;

    // sub_004685A0 (.c:188040): sync 8 backpacks
    bool SyncBackpacks(const UnitSyncPayload& payload) noexcept;

    // sub_00468620 (.c:188056): reset all unit slots & key
    void Reset() noexcept;

    // sub_004696D0 (.c:188678): find matching ammo backpack for weapon slot 40/41
    [[nodiscard]] std::int8_t FindMatchingAmmoBackpack(std::uint8_t weaponSlot) noexcept;

    // sub_00469910 (.c:188753): weighted defense sum with flt_BAAF70
    [[nodiscard]] std::uint32_t ComputeWeightedDefense() const noexcept;

    // sub_00469A50 (.c:188788): booster/part move speed bonus capped at 99
    [[nodiscard]] std::uint8_t ComputeMoveSpeedBonus() const noexcept;

    // sub_00469B10 (.c:188807): (baseDelay - sum(part.delayReduction)) * 15.0f
    [[nodiscard]] float ComputeAttackDelay() const noexcept;

    // sub_00469CE0 (.c:188870): sum of elemental resistances across 6 parts
    [[nodiscard]] std::int16_t ComputeElementalResist(std::uint8_t elemIdx) const noexcept;

    // sub_0046A160 (.c:189034): mark all installed parts/weapons/backpacks active
    void MarkAllEquippedActive() noexcept;

    // sub_0046A370 (.c:189127): equip by unified slot (0..5 part, 6..7 weapon, 8..15 backpack)
    bool EquipByUnifiedSlot(std::uint8_t unifiedSlot, const UnitSlotItem& item, bool activeFlag) noexcept;

    // sub_0046A460 (.c:189159): copy/install by (category, subSlot)
    bool InstallByCategorySlot(std::uint8_t category, std::uint8_t subSlot, const UnitSlotItem& srcItem) noexcept;
};
} // namespace synaptix::world
