#pragma once
// ============================================================================
// SYNAPTIX CLIENT UI: ETHER OF HEAVEN ITEM COLLECTION WINDOW
// ============================================================================
// Pure EtherKit + ImGui presentation layer:
//   - Zero game-binary pointers, zero Windows/D3D9/MinHook headers
//   - Zero ImDrawCallback / UserCallback (RenderBridgeImGuiDrawDataFast-safe)
//   - ImGuiListClipper-virtualized row list for 2,238+ collections at 60+ FPS
//   - Testable headlessly in ClientTests

#include "catalog/ItemCollectionCatalog.h"
#include "protocol/ItemCollectionProtocol.h"
#include "imgui.h"
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace UI {
namespace ItemCollectionWindow {

enum class NoticeTone : uint8_t {
    None = 0,
    Success,
    Warning,
    Error,
};

enum class CategoryTab : uint8_t {
    All = 0,
    Normal,
    Special,
    Event,
    InProgress,
    Ready,
    Completed,
};

enum class RaceFilter : uint8_t {
    All = 0,
    Bellato,
    Cora,
    Accretia,
};

enum class UpgradeFilter : uint8_t {
    All = 0,
    Plus0,
    Plus1,
    Plus3,
    Plus5,
};

// Snapshot of one inventory item from local player's 5 bags (slots 0..99).
struct BagItemSnapshot {
    uint8_t  bagSlot      = 0;      // 0..99 (bag = bagSlot / 20, slot = bagSlot % 20)
    uint8_t  tableCode    = 0xFF;   // ZoneServer table code (0..36)
    uint16_t itemIndex    = 0xFFFF; // Item record index
    uint16_t itemSerial   = 0;      // Runtime serial (low 16 bits for wire request)
    uint32_t fullSerial   = 0;      // Full 32-bit runtime serial
    uint32_t dwLv         = 0;      // Reconstructed native m_dwLv bit layout
    uint8_t  upgradeLevel = 0;      // 0..7
    uint8_t  itemGrade    = 0;      // 0..11
    bool     isLocked     = false;  // Locked or unlocking in ModItemLock
};

// Server-policy mirrors S2C_ConfigPolicy (safe defaults before sync arrives).
struct PolicyState {
    bool    enabled              = true;
    bool    requireExactUpgrade  = false;
    bool    allowHigherUpgrade   = true;
    bool    allowInactiveRows    = false;
    bool    allowMismatch0002500 = false;
    bool    enableNpcButton      = true;
    uint8_t scopeMode            = ItemCollectionProtocol::ScopeCharacter;
};

// Per-collection live progress mirrored from S2C_FullSyncChunk / S2C_RegisterResult.
struct CollectionProgress {
    uint8_t  slotMask       = 0; // Bits 0..5
    uint8_t  stateFlags     = 0; // ProgressFlag*
    uint32_t completedAtUtc = 0;
    uint32_t expiresAtUtc   = 0;

    bool IsCompleted() const {
        return (stateFlags & ItemCollectionProtocol::ProgressFlagCompleted) != 0;
    }
    bool IsExpired(uint32_t nowUtc) const {
        if ((stateFlags & ItemCollectionProtocol::ProgressFlagExpired) != 0) return true;
        return IsCompleted() && expiresAtUtc != 0 && nowUtc != 0 && nowUtc >= expiresAtUtc;
    }
    bool IsRewardClaimed() const {
        return (stateFlags & ItemCollectionProtocol::ProgressFlagRewardClaimed) != 0;
    }
    bool IsSlotFilled(uint8_t slotIdx) const {
        return slotIdx < ItemCollectionProtocol::MaxSlotsPerCollection &&
               ((slotMask & static_cast<uint8_t>(1u << slotIdx)) != 0);
    }
};

struct StatBonusRow {
    uint16_t effCode     = 0;
    float    valueNative = 0.0f;
};

using SlotSpec = ::ItemCollection::CatalogSlot;

// Snapshot of the currently dragged native inventory item (CBoardManager @ 0x028A0128).
struct NativeDragSnapshot {
    bool        active       = false;
    uint8_t     bagSlot      = 0xFFu;   // Flat 0..99 (srcPack * 20 + srcSlot)
    uint8_t     srcPack      = 0xFFu;   // 0..4
    uint8_t     srcSlot      = 0xFFu;   // 0..19
    uint8_t     tableCode    = 0xFFu;   // ZoneServer table code (0..36)
    uint16_t    itemIndex    = 0xFFFFu; // Item record index
    uint32_t    itemSerial   = 0u;      // Full 32-bit runtime serial
    uint32_t    dwLv         = 0u;      // Reconstructed native m_dwLv bit layout
    uint8_t     upgradeLevel = 0u;      // 0..7
    uint8_t     itemGrade    = 0u;      // 0..11
    bool        isLocked     = false;   // Locked or unlocking in ModItemLock
    std::string itemName;
};

enum class DragDropEligibility : uint8_t {
    None = 0,
    Eligible,
    AlreadyRegistered,
    WrongItem,
    ItemLocked,
    UpgradeMismatch,
};

struct DragDropEvalResult {
    DragDropEligibility status = DragDropEligibility::None;
    std::string         reason;
};

// Lightweight per-frame screen-space hit target recorded for each visible slot socket.
struct SlotDropTarget {
    ImVec2              rectMin{0.0f, 0.0f};
    ImVec2              rectMax{0.0f, 0.0f};
    uint16_t            collectionIdx       = 0u;
    uint8_t             slotIdx             = 0u;
    bool                raceAllowed         = true;
    bool                collectionCompleted = false;
    DragDropEligibility eligibility         = DragDropEligibility::None;
    std::string         reason;
};

struct ConfirmModalState {
    bool     active           = false;
    bool     pinnedFromDrag   = false; // True when pre-bound via native inventory drag-and-drop
    uint16_t collectionIdx    = 0;
    uint8_t  slotIdx          = 0;
    size_t   candidateIndex   = 0; // Index into matched bag candidates
    uint8_t  bagSlot          = 0;
    uint16_t itemSerial       = 0;
    uint8_t  itemUpgradeLevel = 0;
    uint8_t  itemGrade        = 0;
    bool     itemLocked       = false;
    std::string collectionName;
    std::string itemName;
};

struct State {
    bool     open                 = false;
    bool     syncing              = false;
    bool     registerInFlight     = false;
    uint8_t  playerRace           = 0; // 0=Bellato, 1=Cora, 2=Accretia
    uint32_t serverNowUtc         = 0;
    float    clockSec             = 0.0f;

    // Non-owning pointer to unpacked catalog (owned by Mods::ModItemCollection or test harness).
    const ::ItemCollection::Catalog* catalog = nullptr;

    PolicyState policy{};

    // Progress keyed by collectionIdx.
    std::unordered_map<uint16_t, CollectionProgress> progress;

    // Current snapshot of local player's inventory (0..99).
    std::vector<BagItemSnapshot> bagItems;

    // Server-authoritative cumulative stat totals (S2C_StatsSnapshot).
    bool                      hasServerStats       = false;
    uint16_t                  serverCompletedCount = 0;
    std::vector<StatBonusRow> serverStats;

    // ARGB grade palette (0xAARRGGBB, populated from Mods::GradeVisuals::GetGradeColor).
    // Zero entries fall back to canonical GradeVisuals 0..11 palette automatically.
    std::array<uint32_t, 12> gradePaletteArgb{};

    // Monotonic invalidation counters bumped by owner when catalog/bag/progress changes.
    uint32_t catalogGeneration  = 0;
    uint32_t progressGeneration = 0;
    uint32_t bagGeneration      = 0;

    // Interactive filters & selection state.
    CategoryTab   activeTab          = CategoryTab::All;
    RaceFilter    raceFilter         = RaceFilter::All;
    UpgradeFilter upgradeFilter      = UpgradeFilter::All;
    uint16_t      effectFilterCode   = 0; // 0 = All effects
    char          searchBuf[96]      = {};
    uint16_t      selectedCollection = 0xFFFFu;

    // Confirmation overlay modal.
    ConfirmModalState confirmModal{};

    // Active native inventory drag payload + per-frame visible slot hit-targets.
    NativeDragSnapshot          drag{};
    std::vector<SlotDropTarget> frameDropTargets;
    ImVec2                      lastWindowMin{0.0f, 0.0f};
    ImVec2                      lastWindowMax{0.0f, 0.0f};
    bool                        hasLastWindowRect = false;

    // Footer status notice banner.
    NoticeTone  noticeTone   = NoticeTone::None;
    std::string noticeText;
    float       noticeExpire = 0.0f;

    // Internal cached view indices (rebuilt lazily when filters or generations change).
    std::vector<size_t> cachedFilteredPos;
    std::unordered_map<uint32_t, std::vector<size_t>> cachedBagIndex; // key=(table<<16)|itemIdx -> indices into bagItems
    uint32_t cachedCatalogGen   = 0xFFFFFFFFu;
    uint32_t cachedProgressGen  = 0xFFFFFFFFu;
    uint32_t cachedBagGen       = 0xFFFFFFFFu;
    uint8_t  cachedTab          = 0xFFu;
    uint8_t  cachedRaceFilter   = 0xFFu;
    uint8_t  cachedUpgradeFilt  = 0xFFu;
    uint16_t cachedEffectFilter = 0xFFFFu;
    std::string cachedSearchText;
    uint32_t cachedEnabledCount   = 0;
    uint32_t cachedCompletedCount = 0;
};

struct Actions {
    std::function<void(uint16_t collectionIdx, uint8_t slotIdx, uint8_t bagSlot, uint16_t itemSerial)> onRegister;
    std::function<void()> onRefresh;
    std::function<void()> onClose;
};

// Optional font binding from Hooks::D3D (falls back cleanly to io.Fonts if unset).
void BindFonts(ImFont* displayFont, ImFont* bodyFont);

// Pure helpers (unit-testable without live game process).
ImU32 GradeColorToImU32(uint8_t grade, const std::array<uint32_t, 12>* customPaletteArgb = nullptr, float alpha = 1.0f);
const char* GradeLabel(uint8_t grade);
std::string FormatCountdown(uint32_t remainSec);
std::string FormatDurationSummary(uint32_t periodSec);
const char* CategoryLabel(uint8_t category);
const char* RaceMaskLabel(uint8_t raceMask);
const char* TalicName(uint8_t talicType);
std::vector<StatBonusRow> ComputeLocalActiveBonuses(const State& state);

// Pure drag-and-drop eligibility evaluator for native inventory items.
DragDropEvalResult EvaluateDragDropEligibility(const NativeDragSnapshot& drag,
                                               const SlotSpec& slot,
                                               bool alreadyRegistered,
                                               PolicyState policy);

// Pure hit-test over State::frameDropTargets (returns nullptr if cursor misses).
const SlotDropTarget* FindDropTargetAtPoint(const State& state, float x, float y);

// Pure Win32 keyboard-isolation predicate shared with Hooks::Input::hkWndProc
// (portable uint32_t/uintptr_t types so this header stays free of <windows.h>).
// Returns true when native game WndProc MUST NOT receive the keyboard message.
// Covers WM_KEYDOWN(0x0100), WM_KEYUP(0x0101), WM_CHAR(0x0102), WM_DEADCHAR(0x0103),
// WM_SYSKEYDOWN(0x0104), WM_SYSKEYUP(0x0105), WM_SYSCHAR(0x0106).
// When interactiveOverlayOpen is true and wParam == VK_ESCAPE(0x1B) on WM_KEYDOWN,
// returns false so overlay ESC handlers run first; caller swallows remaining keys.
bool ShouldSwallowNativeKeyMessage(uint32_t msg,
                                   uintptr_t wParam,
                                   bool wantCaptureKeyboard,
                                   bool wantTextInput,
                                   bool interactiveOverlayOpen);

// Render the interactive Ether of Heaven ImGui window (D3D9 & D3D11 bridge safe).
void Render(State& state, const Actions& actions, float dtSec, uint64_t nowMs);

// Headless geometry render pass into a caller-provided ImDrawList (used by unit tests).
void RenderChromePreview(ImDrawList* dl, ImVec2 origin, ImVec2 size, const State& state);

} // namespace ItemCollectionWindow
} // namespace UI
