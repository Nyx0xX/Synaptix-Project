#pragma once
// ============================================================================
// UNIT TESTS: ITEM COLLECTION (Catalog, Protocol, Upgrade, 36-Effect Aggregator,
//             Client Mapping, and Headless Ether of Heaven ImGui Verification)
// ============================================================================
// Header-only test suite callable from ServerTests (x64), ClientTests (x86),
// or standalone test harnesses.

#include "catalog/ItemCollectionCatalog.h"
#include "protocol/ItemCollectionProtocol.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef SYNAPTIX_ITEMCOLLECTION_SERVER_TESTS
#include "mods/ItemCollection.h"
#endif

#ifdef SYNAPTIX_ITEMCOLLECTION_CLIENT_UI_TESTS
#include "ui/ItemCollectionWindow.h"
#include "mods/ItemCollection.h"
#include "imgui.h"
#endif

namespace ItemCollectionTests {

inline std::string ResolveCatalogPath(const std::string& repoRoot, bool clientCopy) {
    const std::string suffix = clientCopy
        ? "content/client/Synaptix/Data/ItemCollection.bin"
        : "content/server/Synaptix/Data/ItemCollection.bin";
    if (repoRoot.empty() || repoRoot == ".") return suffix;
    const char last = repoRoot.back();
    if (last == '/' || last == '\\') return repoRoot + suffix;
    return repoRoot + "/" + suffix;
}

template <typename CheckFn>
inline void RunItemCollectionSharedTests(const std::string& repoRoot, CheckFn&& check) {
    using namespace ItemCollection;
    using namespace ItemCollectionProtocol;

    // 1. Wire & Disk struct size checks
    check(sizeof(SyncRequest) == 1, "SyncRequest == 1B");
    check(sizeof(RegisterItemRequest) == 8, "RegisterItemRequest == 8B");
    check(sizeof(ProgressEntry) == 12, "ProgressEntry == 12B");
    check(sizeof(FullSyncChunkHeader) == 10, "FullSyncChunkHeader == 10B");
    check(sizeof(RegisterResultPacket) == 13, "RegisterResultPacket == 13B");
    check(sizeof(StatTotalEntry) == 6, "StatTotalEntry == 6B");
    check(sizeof(StatsSnapshotHeader) == 4, "StatsSnapshotHeader == 4B");
    check(sizeof(ExpiryNotifyPacket) == 7, "ExpiryNotifyPacket == 7B");
    check(sizeof(ConfigPolicyPacket) == 10, "ConfigPolicyPacket == 10B");
    check(sizeof(TcpCatalogRequest) == 8, "TcpCatalogRequest == 8B");
    check(sizeof(TcpCatalogReplyHeader) == 12, "TcpCatalogReplyHeader == 12B");
    check(sizeof(CatalogHeaderDisk) == 32, "CatalogHeaderDisk == 32B");
    check(sizeof(CatalogEntryDisk) == 126, "CatalogEntryDisk == 126B");

    // 2. Load real server & client ItemCollection.bin and verify byte-exact determinism
    Catalog srvCat;
    Catalog cliCat;
    std::string err;
    const std::string srvPath = ResolveCatalogPath(repoRoot, false);
    const std::string cliPath = ResolveCatalogPath(repoRoot, true);
    check(srvCat.LoadFromFile(srvPath, &err), "Server ItemCollection.bin loads cleanly");
    check(cliCat.LoadFromFile(cliPath, &err), "Client ItemCollection.bin loads cleanly");
    check(srvCat.RawBytes() == cliCat.RawBytes(), "Server & Client ItemCollection.bin are byte-identical");
    check(srvCat.RawBytes().size() < MaxCatalogFrameBytes, "ItemCollection.bin fits under 1 MiB ceiling");
    check(srvCat.Entries().size() == 3214u, "Catalog contains all 3,214 codex rows");
    check(srvCat.ActiveCount() == 2238u, "Catalog reports exactly 2,238 active rows");

    // 3. Fail-closed CRC32 tamper detection
    {
        std::vector<uint8_t> tampered = srvCat.RawBytes();
        tampered[sizeof(CatalogHeaderDisk) + 17] ^= 0x5Au;
        Catalog badCat;
        std::string badErr;
        check(!badCat.LoadFromMemory(tampered.data(), tampered.size(), &badErr), "Tampered catalog rejected by CRC32");
    }

    // 4. Verify all 5 active item-reward collections (0103192..0103196 -> iytpe62..66 = tbl 20, idx 7761..7765)
    for (uint16_t k = 0; k < 5; ++k) {
        const auto* e = srvCat.FindByIndex(static_cast<uint16_t>(3191u + k));
        check(e != nullptr, "Active reward collection exists");
        if (e) {
            check(e->IsActive(), "Reward collection is active");
            check(e->rewardType == RewardTypeItem, "Reward collection has rewardType == Item");
            check(e->rewardItemTable == 20, "Reward item resolves to Booty table 20");
            check(e->rewardItemIndex == static_cast<uint16_t>(7761u + k), "Reward item resolves to exact 4.15 Booty index");
        }
    }

    // 5. Verify period_type == -1 trap (rows 3197/3198/3202/3203 MUST be permanent, periodSeconds == 0)
    for (uint16_t trapIdx : {uint16_t(3197), uint16_t(3198), uint16_t(3202), uint16_t(3203)}) {
        const auto* e = srvCat.FindByIndex(trapIdx);
        check(e != nullptr && !e->IsTimed() && e->periodSeconds == 0u,
              "period_type == -1 ignores stale period_raw (permanent)");
    }

    // 6. Verify timed Event row (0103172 = idx 3171 -> 30 days = 2,592,000s)
    {
        const auto* ev = srvCat.FindByIndex(3171);
        check(ev != nullptr && ev->IsTimed() && ev->periodSeconds == 2592000u,
              "Timed Event collection preserves 2592000s duration");
    }

    // 7. Verify parity & policy gating (0002500 = idx 2499; inactive test row idx 0; missing iyia* row)
    {
        const auto* m2500 = srvCat.FindByIndex(kMismatch0002500Idx);
        check(m2500 != nullptr && m2500->IsMismatch0002500(), "Row 0002500 flagged IsMismatch0002500");
        if (m2500) {
            check(srvCat.IsEntryEnabled(*m2500, false, true), "Row 0002500 enabled when allowMismatch0002500=true");
            check(!srvCat.IsEntryEnabled(*m2500, false, false), "Row 0002500 disabled when allowMismatch0002500=false");
        }
        const auto* inactiveRow = srvCat.FindByIndex(0);
        check(inactiveRow != nullptr && !inactiveRow->IsActive(), "Row 0 is inactive");
        if (inactiveRow) {
            check(!srvCat.IsEntryEnabled(*inactiveRow, false, true), "Inactive row hidden by default");
        }
        const auto* dupRow = srvCat.FindByIndex(3189); // 0103190: 3x iytpe60 + 3x iytpe61
        check(dupRow != nullptr && dupRow->slotCount == 6 && dupRow->FullSlotMask() == 0x3Fu,
              "Duplicate-slot row 0103190 retains all 6 individual slots");
    }

    // 8. Verify m_dwLv upgrade & talic decoding + ValidateSlotUpgrade policies
    {
        const uint32_t freshNoUpg  = 0x7FFFFFFFu; // 7 sockets, 0 talics
        const uint32_t plus3Ignor  = 0x7FFFF000u; // 7 sockets, 3x talic 0 (Ignorant)
        const uint32_t plus5Mixed  = 0x7FF55000u; // 7 sockets, 3x talic 0 + 2x talic 5
        check(ExtractUpgradeLevelFromDwLv(0u) == 0, "dwLv=0 -> +0");
        check(ExtractUpgradeLevelFromDwLv(freshNoUpg) == 0, "fresh 0x7FFFFFFF -> +0");
        check(ExtractUpgradeLevelFromDwLv(plus3Ignor) == 3, "3 talics -> +3");
        check(ExtractUpgradeLevelFromDwLv(plus5Mixed) == 5, "5 talics -> +5");
        check(CountTalicInDwLv(plus5Mixed, 0) == 3, "CountTalic(0) == 3");
        check(CountTalicInDwLv(plus5Mixed, 5) == 2, "CountTalic(5) == 2");

        UpgradeCheckPolicy officialPol{false, true};
        UpgradeCheckPolicy exactPol{true, false};
        check(ValidateSlotUpgrade(kTalicAny, 3, plus5Mixed, officialPol) == RegisterResult::Ok,
              "Official >= policy allows +5 for +3 slot");
        check(ValidateSlotUpgrade(kTalicAny, 3, plus5Mixed, exactPol) == RegisterResult::UpgradeNotExact,
              "Exact policy rejects +5 for +3 slot");
        check(ValidateSlotUpgrade(kTalicAny, 5, plus3Ignor, officialPol) == RegisterResult::UpgradeTooLow,
              "Rejects +3 for +5 slot");
        check(ValidateSlotUpgrade(6, 2, plus5Mixed, officialPol) == RegisterResult::Ok,
              "Specific talic TT=6 (talicId=5) x2 satisfied");
        check(ValidateSlotUpgrade(6, 3, plus5Mixed, officialPol) == RegisterResult::TalicMismatch,
              "Specific talic TT=6 (talicId=5) x3 rejected when only 2 present");
    }

    // 9. Verify all 36 effect codes recognized & formatted cleanly
    const uint16_t all36[] = {
        1, 3, 4, 6, 7, 16, 17, 18, 19, 27, 28, 29, 30, 32, 37, 40, 41, 43,
        45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62
    };
    for (uint16_t code : all36) {
        check(IsKnownEffectCode(code), "All 36 effect codes recognized");
        check(!FormatEffectText(code, 0.05f).empty(), "Effect formats non-empty string");
    }
    check(!IsKnownEffectCode(999), "Sentinel 999 rejected as unknown");
}

#ifdef SYNAPTIX_ITEMCOLLECTION_SERVER_TESTS
template <typename CheckFn>
inline void RunItemCollectionServerTests(const std::string& repoRoot, CheckFn&& check) {
    using namespace ItemCollection;
    using namespace Mods::ItemCollection;

    Catalog cat;
    std::string err;
    check(cat.LoadFromFile(ResolveCatalogPath(repoRoot, false), &err), "Server tests load catalog");

    // Complete ALL 2,238 active entries and verify exact cumulative stats match Codex audit!
    std::unordered_map<uint16_t, CompletionRecord> allActive;
    for (const auto& e : cat.Entries()) {
        if (e.IsActive()) {
            allActive[e.collectionIdx] = CompletionRecord{1000u, e.IsTimed() ? 2000u : 0u, false};
        }
    }

    PolicySnapshot pol{};
    pol.enabled              = true;
    pol.allowInactiveRows    = false;
    pol.allowMismatch0002500 = true;
    pol.enablePeriodExpiry   = true;
    pol.globalStatScale      = 1.0f;

    const AggregatedStats statsLive = ComputeAggregatedStats(cat, allActive, pol, 1500u);
    check(statsLive.activeCompletedCount == 2238u, "All 2,238 active collections counted before expiry");
    check(std::fabs(statsLive.Get(40) - 35210.0f) < 0.5f, "Code 40 (Attack +) cumulative == 35,210");
    check(std::fabs(statsLive.Get(41) - 63709.0f) < 0.5f, "Code 41 (Defense +) cumulative == 63,709");
    check(std::fabs(statsLive.Get(46) - 22492.0f) < 0.5f, "Code 46 (Max HP +) cumulative == 22,492");
    check(std::fabs(statsLive.Get(59) - 4.8425f) < 0.002f, "Code 59 (EXP +%) cumulative == 4.8425 (+484.25%)");
    check(std::fabs(statsLive.Get(60) - 2.82f) < 0.002f, "Code 60 (Mining +%) cumulative == 2.82 (+282%)");
    check(std::fabs(statsLive.Get(57) - 0.45f) < 0.002f, "Code 57 (MAU Repair -%) cumulative == 0.45 (+45%)");
    check(std::fabs(statsLive.Get(61) - 0.045f) < 0.001f, "Code 61 (Shop Buy -%) cumulative == 0.045 (-4.5%)");
    check(std::fabs(statsLive.Get(62) - 0.09f) < 0.001f, "Code 62 (Shop Sell +%) cumulative == 0.09 (+9%)");

    // Verify timed Event expiry (6 timed collections expire at t >= 2000)
    const AggregatedStats statsAfterExp = ComputeAggregatedStats(cat, allActive, pol, 2500u);
    check(statsAfterExp.activeCompletedCount == 2232u, "Exactly 6 timed collections expire after deadline");

    // Verify GlobalStatScale + per-effect override (disable & cap)
    pol.globalStatScale = 0.5f;
    pol.effectOverrides[40] = EffectOverride{true, 1.0f, 5000.0f};
    pol.effectOverrides[41] = EffectOverride{false, 1.0f, 0.0f};
    const AggregatedStats statsScaled = ComputeAggregatedStats(cat, allActive, pol, 1500u);
    check(std::fabs(statsScaled.Get(40) - 5000.0f) < 0.1f, "Per-effect cap clamps code 40 to 5000");
    check(std::fabs(statsScaled.Get(41)) < 1e-5f, "Per-effect enabled=false zeroes code 41");
    check(std::fabs(statsScaled.Get(46) - 11246.0f) < 0.5f, "GlobalStatScale=0.5 halves code 46");

    // Verify TCP 10005 fail-closed when licenseAllowed == false
    const auto denied = HandleTcpCatalogRequest(nullptr, 0, false);
    check(denied.empty(), "TCP 1300 fails closed with empty payload when unlicensed");
}
#endif

#ifdef SYNAPTIX_ITEMCOLLECTION_CLIENT_UI_TESTS
template <typename CheckFn>
inline void RunItemCollectionClientTests(ImGuiIO& io, const std::string& repoRoot, CheckFn&& check) {
    using namespace UI::ItemCollectionWindow;

    ::ItemCollection::Catalog cat;
    std::string err;
    check(cat.LoadFromFile(ResolveCatalogPath(repoRoot, true), &err), "Client UI test loads catalog");

    // 1. Pure client mapping & command parser checks
    check(Mods::ModItemCollection::IsCollectionChatCommand("/collection"), "/collection matches");
    check(Mods::ModItemCollection::IsCollectionChatCommand("  /COL  "), "/COL matches");
    check(!Mods::ModItemCollection::IsCollectionChatCommand("/ah"), "/ah rejected");
    check(Mods::ModItemCollection::ClientKindToServerTable(1) == 0, "Client Upper(1) -> Server(0)");
    check(Mods::ModItemCollection::ClientKindToServerTable(7) == 5, "Client Shield(7) -> Server(5)");
    check(Mods::ModItemCollection::ClientKindToServerTable(6) == 6, "Client Weapon(6) -> Server(6)");
    check(Mods::ModItemCollection::ClientKindToServerTable(20) == 20, "Client Booty(20) -> Server(20)");
    check(FormatCountdown(90061u) == "01d 01:01:01", "FormatCountdown tabular format");
    check(std::string(GradeLabel(0)) == "Normal" && std::string(GradeLabel(10)) == "Infernal" &&
          std::string(GradeLabel(11)) == "Mythic", "GradeLabel covers 0..11");

    // 1b. Drag-and-drop eligibility evaluation (all 6 DragDropEligibility outcomes + exact vs >= policy)
    {
        SlotSpec slot{};
        slot.tableCode  = 6u;     // Weapon
        slot.itemIndex  = 42u;
        slot.talicType  = ::ItemCollection::kTalicAny;
        slot.minUpgrade = 3u;
        slot.itemGrade  = 4u;
        slot.slotFlags  = ::ItemCollection::kSlotFlagValidIn415;

        PolicyState officialPol{};
        officialPol.requireExactUpgrade = false;
        officialPol.allowHigherUpgrade  = true;

        PolicyState exactPol{};
        exactPol.requireExactUpgrade = true;
        exactPol.allowHigherUpgrade  = false;

        const uint32_t plus3Ignor = 0x7FFFF000u; // +3 (3x talic 0)
        const uint32_t plus5Mixed = 0x7FF55000u; // +5 (3x talic 0 + 2x talic 5)

        // Outcome 1: None (inactive drag or invalid tableCode)
        NativeDragSnapshot drag{};
        check(EvaluateDragDropEligibility(drag, slot, false, officialPol).status == DragDropEligibility::None,
              "DragDrop: inactive drag -> None");
        drag.active    = true;
        drag.tableCode = 0xFFu;
        check(EvaluateDragDropEligibility(drag, slot, false, officialPol).status == DragDropEligibility::None,
              "DragDrop: invalid tableCode 0xFF -> None");

        // Setup valid matching item (+5)
        drag.active       = true;
        drag.bagSlot      = 12u;
        drag.srcPack      = 0u;
        drag.srcSlot      = 12u;
        drag.tableCode    = 6u;
        drag.itemIndex    = 42u;
        drag.itemSerial   = 555u;
        drag.dwLv         = plus5Mixed;
        drag.upgradeLevel = 5u;
        drag.itemGrade    = 4u;
        drag.isLocked     = false;

        // Outcome 2: Eligible (+5 accepted for +3 under official >= policy)
        const auto resElig = EvaluateDragDropEligibility(drag, slot, false, officialPol);
        check(resElig.status == DragDropEligibility::Eligible && !resElig.reason.empty(),
              "DragDrop: matching unlocked +5 for +3 under >= policy -> Eligible");

        // Outcome 3: AlreadyRegistered
        const auto resAlready = EvaluateDragDropEligibility(drag, slot, true, officialPol);
        check(resAlready.status == DragDropEligibility::AlreadyRegistered && !resAlready.reason.empty(),
              "DragDrop: alreadyRegistered=true -> AlreadyRegistered");

        // Outcome 4: WrongItem (different itemIndex or different tableCode)
        NativeDragSnapshot wrongDrag = drag;
        wrongDrag.itemIndex = 99u;
        check(EvaluateDragDropEligibility(wrongDrag, slot, false, officialPol).status == DragDropEligibility::WrongItem,
              "DragDrop: mismatched itemIndex -> WrongItem");
        wrongDrag = drag;
        wrongDrag.tableCode = 0u;
        check(EvaluateDragDropEligibility(wrongDrag, slot, false, officialPol).status == DragDropEligibility::WrongItem,
              "DragDrop: mismatched tableCode -> WrongItem");

        // Outcome 5: ItemLocked
        NativeDragSnapshot lockedDrag = drag;
        lockedDrag.isLocked = true;
        const auto resLocked = EvaluateDragDropEligibility(lockedDrag, slot, false, officialPol);
        check(resLocked.status == DragDropEligibility::ItemLocked && !resLocked.reason.empty(),
              "DragDrop: isLocked=true -> ItemLocked");

        // Outcome 6: UpgradeMismatch under exact policy (+5 vs +3), under >= policy (+3 vs +5), and specific talic
        const auto resExactFail = EvaluateDragDropEligibility(drag, slot, false, exactPol);
        check(resExactFail.status == DragDropEligibility::UpgradeMismatch && !resExactFail.reason.empty(),
              "DragDrop: +5 vs +3 under exact policy -> UpgradeMismatch");

        NativeDragSnapshot exactMatch = drag;
        exactMatch.dwLv         = plus3Ignor;
        exactMatch.upgradeLevel = 3u;
        check(EvaluateDragDropEligibility(exactMatch, slot, false, exactPol).status == DragDropEligibility::Eligible,
              "DragDrop: +3 vs +3 under exact policy -> Eligible");

        SlotSpec plus5Slot = slot;
        plus5Slot.minUpgrade = 5u;
        check(EvaluateDragDropEligibility(exactMatch, plus5Slot, false, officialPol).status == DragDropEligibility::UpgradeMismatch,
              "DragDrop: +3 vs +5 under >= policy -> UpgradeMismatch");

        SlotSpec specificTalicSlot = slot;
        specificTalicSlot.talicType  = 6u; // talicId 5 (only 2 present in plus5Mixed)
        specificTalicSlot.minUpgrade = 3u;
        check(EvaluateDragDropEligibility(drag, specificTalicSlot, false, officialPol).status == DragDropEligibility::UpgradeMismatch,
              "DragDrop: specific talic shortage -> UpgradeMismatch");
    }

    // 1c. FindDropTargetAtPoint hit-testing
    {
        State hitSt{};
        SlotDropTarget t0{};
        t0.rectMin       = {100.0f, 120.0f};
        t0.rectMax       = {144.0f, 164.0f};
        t0.collectionIdx = 24u;
        t0.slotIdx       = 0u;
        t0.eligibility   = DragDropEligibility::Eligible;
        SlotDropTarget t1{};
        t1.rectMin       = {156.0f, 120.0f};
        t1.rectMax       = {200.0f, 164.0f};
        t1.collectionIdx = 24u;
        t1.slotIdx       = 1u;
        t1.eligibility   = DragDropEligibility::WrongItem;
        hitSt.frameDropTargets.push_back(t0);
        hitSt.frameDropTargets.push_back(t1);

        const SlotDropTarget* h0 = FindDropTargetAtPoint(hitSt, 122.0f, 142.0f);
        check(h0 != nullptr && h0->slotIdx == 0u && h0->eligibility == DragDropEligibility::Eligible,
              "FindDropTargetAtPoint hits slot 0 center");
        const SlotDropTarget* h1 = FindDropTargetAtPoint(hitSt, 200.0f, 164.0f);
        check(h1 != nullptr && h1->slotIdx == 1u && h1->eligibility == DragDropEligibility::WrongItem,
              "FindDropTargetAtPoint hits slot 1 inclusive edge");
        check(FindDropTargetAtPoint(hitSt, 150.0f, 142.0f) == nullptr,
              "FindDropTargetAtPoint returns nullptr in inter-slot gap");
        check(FindDropTargetAtPoint(hitSt, 10.0f, 10.0f) == nullptr,
              "FindDropTargetAtPoint returns nullptr outside all targets");
    }

    // 1d. ShouldSwallowNativeKeyMessage keyboard isolation matrix
    {
        constexpr uint32_t  kWmKeyDown    = 0x0100u;
        constexpr uint32_t  kWmKeyUp      = 0x0101u;
        constexpr uint32_t  kWmChar       = 0x0102u;
        constexpr uint32_t  kWmSysKeyDown = 0x0104u;
        constexpr uint32_t  kWmMouseMove  = 0x0200u;
        constexpr uintptr_t kVkEscape     = 0x1Bu;

        // Non-keyboard message never swallowed
        check(!ShouldSwallowNativeKeyMessage(kWmMouseMove, 0u, true, true, true),
              "Keyboard isolation ignores non-key messages");
        // No capture & no text input -> never swallowed
        check(!ShouldSwallowNativeKeyMessage(kWmKeyDown, 'I', false, false, true),
              "No capture/text-input allows native game hotkey I");
        check(!ShouldSwallowNativeKeyMessage(kWmChar, 'i', false, false, false),
              "No capture/text-input allows WM_CHAR");

        // VK_ESCAPE passthrough when interactiveOverlayOpen == true on WM_KEYDOWN (so overlay closes cleanly)
        check(!ShouldSwallowNativeKeyMessage(kWmKeyDown, kVkEscape, true, false, true),
              "VK_ESCAPE WM_KEYDOWN passes through to overlay ESC handler when open");
        check(!ShouldSwallowNativeKeyMessage(kWmKeyDown, kVkEscape, false, true, true),
              "VK_ESCAPE WM_KEYDOWN passes through during search typing when overlay open");
        // VK_ESCAPE swallowed when overlay NOT open or on WM_KEYUP
        check(ShouldSwallowNativeKeyMessage(kWmKeyDown, kVkEscape, true, false, false),
              "VK_ESCAPE WM_KEYDOWN swallowed when ImGui captures without overlay");
        check(ShouldSwallowNativeKeyMessage(kWmKeyUp, kVkEscape, true, false, true),
              "VK_ESCAPE WM_KEYUP swallowed while WantCaptureKeyboard is active");

        // Native hotkeys I/C/S/M/H and quickslot digits 0..9 MUST be blocked across key messages
        const uintptr_t blockedKeys[] = { 'I', 'C', 'S', 'M', 'H', '0', '1', '5', '9' };
        for (uintptr_t vk : blockedKeys) {
            check(ShouldSwallowNativeKeyMessage(kWmKeyDown, vk, true, false, true),
                  "WantCaptureKeyboard blocks native hotkey on WM_KEYDOWN");
            check(ShouldSwallowNativeKeyMessage(kWmKeyUp, vk, true, false, true),
                  "WantCaptureKeyboard blocks native hotkey on WM_KEYUP");
            check(ShouldSwallowNativeKeyMessage(kWmChar, vk, false, true, true),
                  "WantTextInput blocks native hotkey on WM_CHAR");
            check(ShouldSwallowNativeKeyMessage(kWmSysKeyDown, vk, false, true, true),
                  "WantTextInput blocks native hotkey on WM_SYSKEYDOWN");
        }
    }

    // 2. Headless ImGui render passes: 2,238+ ImGuiListClipper virtualization, tooltip vs modal suppression,
    //    top-level scrim layering, and ZERO UserCallbacks!
    State st{};
    st.open               = true;
    st.catalog            = &cat;
    st.catalogGeneration  = 1;
    st.serverNowUtc       = 1700000000u;
    st.selectedCollection = 24; // First active collection (0000025)
    st.policy.enabled     = true;
    st.policy.allowMismatch0002500 = true;

    // Seed a matching bag item + active drag payload + one completed collection
    if (const auto* firstActive = cat.FindByIndex(24)) {
        BagItemSnapshot bag{};
        bag.bagSlot      = 3;
        bag.tableCode    = firstActive->slots[0].tableCode;
        bag.itemIndex    = firstActive->slots[0].itemIndex;
        bag.itemSerial   = 101;
        bag.fullSerial   = 101;
        bag.dwLv         = 0x7FFFFFFFu;
        bag.upgradeLevel = 0;
        bag.itemGrade    = firstActive->slots[0].itemGrade;
        st.bagItems.push_back(bag);
        st.bagGeneration = 1;

        st.drag.active       = true;
        st.drag.bagSlot      = 3;
        st.drag.srcPack      = 0;
        st.drag.srcSlot      = 3;
        st.drag.tableCode    = firstActive->slots[0].tableCode;
        st.drag.itemIndex    = firstActive->slots[0].itemIndex;
        st.drag.itemSerial   = 101;
        st.drag.dwLv         = 0x7FFFFFFFu;
        st.drag.upgradeLevel = 0;
        st.drag.itemGrade    = firstActive->slots[0].itemGrade;
        st.drag.itemName     = firstActive->slots[0].itemName;
    }
    st.progress[24] = CollectionProgress{0x01u, 0, 0, 0};
    st.progress[3171] = CollectionProgress{0x3Fu, ItemCollectionProtocol::ProgressFlagCompleted, 1699990000u, 1702582000u};
    st.progressGeneration = 1;

    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime   = 1.0f / 60.0f;

    // Pass A: Modal inactive + drag active -> populates 2,238+ catalog rows (ImGuiListClipper virtualized) + frameDropTargets
    io.MousePos = ImVec2(10.0f, 10.0f);
    ImGui::NewFrame();
    Actions actions{};
    Render(st, actions, 1.0f / 60.0f, 1000u);
    ImGui::Render();

    check(st.cachedEnabledCount == 2238u && st.cachedFilteredPos.size() == 2238u,
          "ItemCollectionWindow indexes all 2,238 active rows");
    check(!st.frameDropTargets.empty(), "Render populates visible frameDropTargets while drag.active == true");

    // Pick a visible slot center to test live FindDropTargetAtPoint + hover tooltip vs modal tooltip suppression
    const ImVec2 hoverSlotCenter = !st.frameDropTargets.empty()
        ? ImVec2((st.frameDropTargets[0].rectMin.x + st.frameDropTargets[0].rectMax.x) * 0.5f,
                 (st.frameDropTargets[0].rectMin.y + st.frameDropTargets[0].rectMax.y) * 0.5f)
        : ImVec2(320.0f, 260.0f);
    check(FindDropTargetAtPoint(st, hoverSlotCenter.x, hoverSlotCenter.y) != nullptr,
          "FindDropTargetAtPoint hits live rendered slot drop target");

    // Pass B: Hover slot with modal inactive -> tooltip renders cleanly with 0 UserCallbacks
    io.MousePos = hoverSlotCenter;
    ImGui::NewFrame();
    Render(st, actions, 1.0f / 60.0f, 1016u);
    ImGui::Render();
    {
        ImDrawData* ddHover = ImGui::GetDrawData();
        int hoverCallbacks = 0;
        int hoverVerts = 0;
        if (ddHover) {
            for (int i = 0; i < ddHover->CmdListsCount; ++i) {
                const ImDrawList* dl = ddHover->CmdLists[i];
                hoverVerts += dl->VtxBuffer.Size;
                for (int c = 0; c < dl->CmdBuffer.Size; ++c) {
                    if (dl->CmdBuffer[c].UserCallback != nullptr) ++hoverCallbacks;
                }
            }
        }
        check(hoverCallbacks == 0, "ItemCollectionWindow hover tooltip emits ZERO UserCallbacks");
        check(hoverVerts < 120000, "ImGuiListClipper keeps 2,238-row vertex count tightly virtualized");
    }

    // Pass C: Activate ConfirmModalState while cursor remains over slot ->
    // verify top-level modal layering, full-viewport scrim, tooltip suppression, and 0 UserCallbacks!
    st.confirmModal.active         = true;
    st.confirmModal.pinnedFromDrag = true;
    st.confirmModal.collectionIdx  = 24;
    st.confirmModal.slotIdx        = 0;
    st.confirmModal.bagSlot        = 3;
    st.confirmModal.itemSerial     = 101;
    st.confirmModal.collectionName = "Accretia Helmet 1";
    st.confirmModal.itemName       = "Normal Head";

    io.MousePos = hoverSlotCenter;
    ImGui::NewFrame();
    Render(st, actions, 1.0f / 60.0f, 1032u);
    ImGui::Render();

    ImDrawData* dd = ImGui::GetDrawData();
    check(dd != nullptr && dd->CmdListsCount >= 2, "ConfirmModal emits dedicated top-level ImGui draw list");
    int totalVerts = 0;
    int userCallbacks = 0;
    bool tooltipDrawnWhileModalActive = false;
    bool modalIsTopMost = false;
    bool modalHasViewportScrim = false;
    if (dd && dd->CmdListsCount > 0) {
        for (int i = 0; i < dd->CmdListsCount; ++i) {
            const ImDrawList* dl = dd->CmdLists[i];
            totalVerts += dl->VtxBuffer.Size;
            if (dl->_OwnerName && std::strstr(dl->_OwnerName, "Tooltip") != nullptr && dl->VtxBuffer.Size > 0) {
                tooltipDrawnWhileModalActive = true;
            }
            for (int c = 0; c < dl->CmdBuffer.Size; ++c) {
                if (dl->CmdBuffer[c].UserCallback != nullptr) ++userCallbacks;
            }
        }
        const ImDrawList* topDl = dd->CmdLists[dd->CmdListsCount - 1];
        if (topDl && topDl->_OwnerName && std::strcmp(topDl->_OwnerName, "##ItemColConfirmModal") == 0) {
            modalIsTopMost = true;
            float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
            for (int v = 0; v < topDl->VtxBuffer.Size; ++v) {
                const ImVec2 p = topDl->VtxBuffer[v].pos;
                if (p.x < minX) minX = p.x;
                if (p.y < minY) minY = p.y;
                if (p.x > maxX) maxX = p.x;
                if (p.y > maxY) maxY = p.y;
            }
            modalHasViewportScrim = (minX <= 1.0f && minY <= 1.0f && maxX >= 1279.0f && maxY >= 719.0f);
        }
    }
    check(totalVerts > 100 && totalVerts < 120000,
          "ItemCollectionWindow emits rich virtualized Ether of Heaven geometry");
    check(modalIsTopMost, "ConfirmModalState renders strictly on top-most ImDrawList");
    check(modalHasViewportScrim, "ConfirmModalState renders full-viewport input-blocking obsidian scrim");
    check(!tooltipDrawnWhileModalActive, "Slot hover tooltips strictly suppressed while ConfirmModalState active");
    check(userCallbacks == 0, "ZERO ImDrawCallback / UserCallback (RenderBridgeImGuiDrawDataFast-safe)");
}
#endif

} // namespace ItemCollectionTests
