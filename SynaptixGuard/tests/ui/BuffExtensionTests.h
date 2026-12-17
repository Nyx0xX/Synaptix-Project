#pragma once
// Header-only unit tests for BuffExtension protocol, client patch guards (Win32),
// and server shadow-slot / FIFO / refresh / expiry / persistence invariants (x64).
// Zero Win32 / MinHook / ZoneServer link dependencies.
// Wire:
//   - ClientTests.cpp (Win32): #include "BuffExtensionTests.h" -> RunBuffExtensionTests();
//   - ServerTests.cpp (x64):   #include "BuffExtensionTests.h" -> RunBuffExtensionTests();
#include "protocol/BuffExtensionProtocol.h"
#include "mods/BuffExtension.h"
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

inline void BuffExtensionCheck(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(std::string("BuffExtension: ") + message);
    }
}

inline void RunBuffExtensionProtocolTests() {
    using namespace BuffExtensionProtocol;

    BuffExtensionCheck(sizeof(ConfigReply) == 3, "ConfigReply wire size == 3");
    BuffExtensionCheck(OpcodeConfigRequest == 1700 && OpcodeConfigReply == 1701, "control-plane opcodes 1700/1701");

    // ClampSlotLimit
    BuffExtensionCheck(ClampSlotLimit(0) == 8, "clamp 0 -> 8");
    BuffExtensionCheck(ClampSlotLimit(7) == 8, "clamp 7 -> 8");
    BuffExtensionCheck(ClampSlotLimit(8) == 8, "clamp 8 -> 8");
    BuffExtensionCheck(ClampSlotLimit(13) == 13, "clamp 13 -> 13");
    BuffExtensionCheck(ClampSlotLimit(16) == 16, "clamp 16 -> 16");
    BuffExtensionCheck(ClampSlotLimit(99) == 16, "clamp 99 -> 16");

    // ComputeClientCapacity
    BuffExtensionCheck(ComputeClientCapacity(16, 8) == 16, "client cap max(16,8)==16");
    BuffExtensionCheck(ComputeClientCapacity(8, 12) == 12, "client cap max(8,12)==12");
    BuffExtensionCheck(ComputeClientCapacity(8, 8) == 8, "client cap max(8,8)==8");

    // ParseConfigReply valid + invalid frames
    ConfigReply rep{};
    const char good[3] = { static_cast<char>(ProtocolVersion), 16, 8 };
    BuffExtensionCheck(ParseConfigReply(good, 3, rep) && rep.maxHelpSlots == 16 && rep.maxDmgSlots == 8,
                       "parse valid ConfigReply");
    BuffExtensionCheck(!ParseConfigReply(nullptr, 3, rep), "reject null buffer");
    BuffExtensionCheck(!ParseConfigReply(good, 2, rep), "reject truncated buffer");

    const char badVer[3] = { 2, 16, 8 };
    BuffExtensionCheck(!ParseConfigReply(badVer, 3, rep), "reject wrong version");

    const char badLow[3] = { 1, 7, 8 };
    BuffExtensionCheck(!ParseConfigReply(badLow, 3, rep), "reject helpMax < 8");

    const char badHigh[3] = { 1, 16, 17 };
    BuffExtensionCheck(!ParseConfigReply(badHigh, 3, rep), "reject dmgMax > 16");

    // CalcEffectBit
    BuffExtensionCheck(CalcEffectBit(0, 48) == 0x0030, "CalcEffectBit(0, 48)");
    BuffExtensionCheck(CalcEffectBit(1, 0x123) == 0x1123, "CalcEffectBit(1, 0x123)");
}

#if !defined(_WIN64)

inline void RunBuffExtensionTests() {
    RunBuffExtensionProtocolTests();

    using namespace Mods::BuffExtensionClientDetail;

    const uint8_t goodInsn[4] = { 0xC6, 0x40, 0x1E, 0x08 };
    const uint8_t badInsn[4]  = { 0xC6, 0x40, 0x1E, 0x10 };

    BuffExtensionCheck(ValidatePatchSite(goodInsn, 0, 16, false) == PatchGuardResult::Ok,
                       "valid 4B signature + null player + cap 16 -> Ok");
    BuffExtensionCheck(ValidatePatchSite(goodInsn, 0, 13, false) == PatchGuardResult::Ok,
                       "valid 4B signature + cap 13 -> Ok");
    BuffExtensionCheck(ValidatePatchSite(goodInsn, 0, 16, true) == PatchGuardResult::AlreadyApplied,
                       "single-shot guard rejects re-patch");
    BuffExtensionCheck(ValidatePatchSite(goodInsn, 0, 8, false) == PatchGuardResult::InvalidCapacity,
                       "cap <= 8 does not patch");
    BuffExtensionCheck(ValidatePatchSite(goodInsn, 0, 17, false) == PatchGuardResult::InvalidCapacity,
                       "cap > 16 rejected");
    BuffExtensionCheck(ValidatePatchSite(goodInsn, 0x12345678u, 16, false) == PatchGuardResult::PlayerAlreadyConstructed,
                       "non-null CPlayer aborts patch safely");
    BuffExtensionCheck(ValidatePatchSite(badInsn, 0, 16, false) == PatchGuardResult::SignatureMismatch,
                       "signature mismatch aborts patch");
    BuffExtensionCheck(ValidatePatchSite(nullptr, 0, 16, false) == PatchGuardResult::MemoryUnreadable,
                       "null insn buffer -> MemoryUnreadable");

    std::cout << "PASS BuffExtension (Client): protocol + single-shot binary patch guards\n";
}

#else

inline void RunBuffExtensionTests() {
    RunBuffExtensionProtocolTests();

    using namespace Mods::BuffExtension::Detail;
    using namespace BuffExtensionProtocol;

    auto makeSlot = [](uint8_t code, uint16_t idx, uint8_t lv, uint32_t startSec, uint16_t dur, uint32_t serial) {
        NativeSFCont s{};
        s.m_bExist       = 1;
        s.m_byEffectCode = code;
        s.m_wEffectIndex = idx;
        s.m_byLv         = lv;
        s.m_dwStartSec   = startSec;
        s.m_wDurSec      = dur;
        s.m_dwEffSerial  = serial;
        return s;
    };

    // 1. Policy eligibility & shadow capacity
    PolicySnapshot pol{};
    pol.enabled        = true;
    pol.maxHelpSlots   = 16;
    pol.maxDmgSlots    = 8;
    pol.minPlayerLevel = 10;

    BuffExtensionCheck(pol.ShadowCapacity(ContCodeHelp) == 8, "help shadow cap 16-8 == 8");
    BuffExtensionCheck(pol.ShadowCapacity(ContCodeHarmful) == 0, "dmg shadow cap 8-8 == 0");
    BuffExtensionCheck(IsShadowEligible(ContCodeHelp, EffectCodeSkill, 5, 6, false, false, 50, pol),
                       "normal help skill eligible");
    BuffExtensionCheck(IsShadowEligible(ContCodeHelp, EffectCodeForce, 12, 7, false, false, 10, pol),
                       "normal help force eligible at MinPlayerLevel");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeForce, 12, 7, false, false, 9, pol),
                       "below MinPlayerLevel rejected");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHarmful, EffectCodeForce, 12, 7, false, false, 50, pol),
                       "harmful rejected when MaxDmgSlots==8");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeSkill, kMountSkillIdx, 1, false, false, 50, pol),
                       "Mount AF1F2 (0,48) stays native");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeSkill, 5, 6, true, false, 50, pol),
                       "Aura skill stays native");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeSkill, 5, 6, false, true, 50, pol),
                       "Cumulative skill stays native");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeClass, 1, 1, false, false, 50, pol),
                       "ClassSkill (2) stays native");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeBullet, 17, 1, false, false, 50, pol),
                       "Bullet/AfterEffect (3) stays native");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeSkill, 5, 0, false, false, 50, pol),
                       "level 0 rejected");
    BuffExtensionCheck(!IsShadowEligible(ContCodeHelp, EffectCodeSkill, 5, 8, false, false, 50, pol),
                       "level 8 rejected");

    // 2. Native space available -> DelegateNative
    NativeSFCont native[8]{};
    NativeSFCont shadow[8]{};
    for (uint8_t i = 0; i < 7; ++i) {
        native[i] = makeSlot(EffectCodeForce, i, 6, 1000, 300, 100 + i);
    }
    InsertDecision d = EvaluateInsert(native, shadow, 8, EffectCodeForce, 20, 6, 300, 1050, 17);
    BuffExtensionCheck(d.action == InsertAction::DelegateNative, "free native slot delegates to native");

    // 3. Duplicate in native -> DelegateNative even when full
    native[7] = makeSlot(EffectCodeForce, 7, 6, 1000, 300, 107);
    d = EvaluateInsert(native, shadow, 8, EffectCodeForce, 3, 6, 300, 1050, 17);
    BuffExtensionCheck(d.action == InsertAction::DelegateNative, "duplicate in native delegates to native");

    // 4. Native full (8/8) + shadow free -> InsertShadow slots 0..7
    for (uint8_t s = 0; s < 8; ++s) {
        d = EvaluateInsert(native, shadow, 8, EffectCodeForce, static_cast<uint16_t>(100 + s), 6, 300, 1050, 17);
        BuffExtensionCheck(d.action == InsertAction::InsertShadow && d.targetSlot == s,
                           "overflow allocates shadow slot sequentially");
        shadow[s] = makeSlot(EffectCodeForce, static_cast<uint16_t>(100 + s), 6, 1050, 300, 200 + s);
    }

    // 5. Duplicate in shadow: lower level -> reject 11; same level >10% left -> reject 0xF3; <=10% or higher lv -> RefreshShadow
    d = EvaluateInsert(native, shadow, 8, EffectCodeForce, 102, 5, 300, 1100, 17);
    BuffExtensionCheck(d.action == InsertAction::Reject && d.rejectCode == 11, "lower lv in shadow -> reject 11");

    d = EvaluateInsert(native, shadow, 8, EffectCodeForce, 102, 6, 300, 1100, 17); // 250/300 > 0.1
    BuffExtensionCheck(d.action == InsertAction::Reject && d.rejectCode == static_cast<uint8_t>(-13),
                       "same lv >10% left -> reject -13");

    d = EvaluateInsert(native, shadow, 8, EffectCodeForce, 102, 6, 300, 1325, 17); // 25/300 <= 0.1
    BuffExtensionCheck(d.action == InsertAction::RefreshShadow && d.targetSlot == 2,
                       "same lv <=10% left -> RefreshShadow");

    d = EvaluateInsert(native, shadow, 8, EffectCodeForce, 102, 7, 300, 1100, 17); // higher level
    BuffExtensionCheck(d.action == InsertAction::RefreshShadow && d.targetSlot == 2,
                       "higher lv -> RefreshShadow");

    // 6. Global FIFO eviction (17th buff): oldest is native[0] (serial 100) -> EvictNativeDelegate
    d = EvaluateInsert(native, shadow, 8, EffectCodeSkill, 99, 6, 300, 1100, 17);
    BuffExtensionCheck(d.action == InsertAction::EvictNativeDelegate && d.targetSlot == 0 && d.suppressUpMty,
                       "17th buff evicts global oldest native[0] and sets suppressUpMty");

    // Protect native[0] as Mount (0,48) and native[1] as Nuclear AfterEffect (3,17) -> evicts native[2]
    native[0] = makeSlot(EffectCodeSkill, kMountSkillIdx, 1, 1000, 300, 10);
    native[1] = makeSlot(EffectCodeBullet, 17, 1, 1000, 300, 20);
    d = EvaluateInsert(native, shadow, 8, EffectCodeSkill, 99, 6, 300, 1100, 17);
    BuffExtensionCheck(d.action == InsertAction::EvictNativeDelegate && d.targetSlot == 2,
                       "eviction skips Mount and Nuclear AfterEffect");

    // Make shadow[4] the global oldest (serial 50 < native[2..7] serials 102..107) -> EvictShadowInsert
    shadow[4].m_dwEffSerial = 50;
    d = EvaluateInsert(native, shadow, 8, EffectCodeSkill, 99, 6, 300, 1100, 17);
    BuffExtensionCheck(d.action == InsertAction::EvictShadowInsert && d.targetSlot == 4,
                       "17th buff evicts shadow[4] when shadow holds global oldest serial");

    // 7. ComputeRemainingSec including uint32 wraparound
    NativeSFCont wrapSlot = makeSlot(EffectCodeForce, 1, 6, 0xFFFFFFF0u, 30, 1);
    BuffExtensionCheck(ComputeRemainingSec(wrapSlot, 0x00000004u) == 10, "wraparound remaining == 10s");
    BuffExtensionCheck(ComputeRemainingSec(wrapSlot, 0x00000010u) == 0, "wraparound expired == 0s");

    // 8. Persistence snapshot & restore filtering
    ShadowPlayerState ps{};
    ps.charSerial = 42;
    ps.slots[ContCodeHelp][0] = makeSlot(EffectCodeForce, 10, 6, 1000, 120, 1); // 70s left at 1050
    ps.slots[ContCodeHelp][1] = makeSlot(EffectCodeSkill, 11, 5, 900, 100, 2);  // expired at 1050
    ps.slots[ContCodeHelp][2] = makeSlot(EffectCodeForce, 12, 7, 1040, 200, 3); // 190s left at 1050
    ps.Recount(ContCodeHelp);
    BuffExtensionCheck(ps.TotalActive() == 3, "Recount tracks 3 active shadow slots");

    PersistedRow snap[16]{};
    const size_t snapCnt = CollectPersistSnapshot(ps, 1050, snap);
    BuffExtensionCheck(snapCnt == 2 && snap[0].effectIndex == 10 && snap[0].leftSec == 70 &&
                           snap[1].effectIndex == 12 && snap[1].leftSec == 190,
                       "CollectPersistSnapshot skips expired and keeps exact remaining seconds");

    NativeSFCont emptyNative[8]{};
    NativeSFCont emptyShadow[8]{};
    emptyNative[0] = makeSlot(EffectCodeForce, 10, 6, 1050, 70, 5); // Duplicate of snap[0]
    BuffExtensionCheck(!IsPersistedRowValidForRestore(snap[0], pol, emptyNative, emptyShadow),
                       "restore rejects buff already in native");
    BuffExtensionCheck(IsPersistedRowValidForRestore(snap[1], pol, emptyNative, emptyShadow),
                       "restore accepts valid non-duplicate shadow buff");

    PersistedRow outOfCap = snap[1];
    outOfCap.contCode = ContCodeHarmful; // MaxDmgSlots == 8 -> shadowCap 0
    BuffExtensionCheck(!IsPersistedRowValidForRestore(outOfCap, pol, emptyNative, emptyShadow),
                       "restore rejects row exceeding configured shadowCap");

    std::cout << "PASS BuffExtension (Server): protocol + eligibility + 16-slot FIFO + wraparound + persistence\n";
}

#endif
