#pragma once
// Header-only unit tests for pure logic in PartySizeExpansionProtocol.h.
// No game binary, no MinHook: exercises 12-slot party state machine, Turn loot rotation,
// boss succession, EXP divisor clamping, client capability gating, [16,7] 255B wire sizing,
// [85,20] & 1600/1601 packet parsing, and KillMonsterExpNotify spill buffer.
// Wire: #include "PartySizeExpansionTests.h" in ClientTests.cpp / ServerTests.cpp
//       and call RunPartySizeExpansionTests() from main().
#include "protocol/PartySizeExpansionProtocol.h"
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

inline void PartySizeExpansionCheck(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(std::string("PartySizeExpansion: ") + message);
    }
}

inline void RunPartySizeExpansionTests() {
    using namespace PartySizeExpansionProtocol;

    // 1. Wire struct size and capacity constant invariants.
    PartySizeExpansionCheck(NativeMaxMembers == 8 && ExpandedMaxMembers == 12, "capacity constants");
    PartySizeExpansionCheck(NativeMaxOtherSlots == 7 && ExpandedMaxOtherSlots == 11, "other-slot constants");
    PartySizeExpansionCheck(MessageType == 0x1455, "[85,20] message type");
    PartySizeExpansionCheck(ControlOpcodeConfigRequest == 1600 && ControlOpcodeConfigReply == 1601, "TCP 10005 opcodes");
    PartySizeExpansionCheck(sizeof(ClientCapHello) == 4 && sizeof(ConfigSync) == 4 &&
                                sizeof(ControlConfigReply) == 4,
                            "control/sidecar packet sizes");
    PartySizeExpansionCheck(sizeof(PartyJoinerListEntry) == 23 && sizeof(PartyJoinerResult12) == 255,
                            "[16,7] wire sizes");

    // 2. Capacity clamping & EXP divisor index clamping (Design Decision #2: 8..12 -> index 7).
    PartySizeExpansionCheck(ClampPartyCapacity(0) == 8 && ClampPartyCapacity(7) == 8 &&
                                ClampPartyCapacity(8) == 8 && ClampPartyCapacity(10) == 10 &&
                                ClampPartyCapacity(12) == 12 && ClampPartyCapacity(25) == 12,
                            "ClampPartyCapacity");
    PartySizeExpansionCheck(MaxOtherSlotsFor(8) == 7 && MaxOtherSlotsFor(12) == 11, "MaxOtherSlotsFor");

    const uint8_t expectedExpIdx[14] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 7, 7, 7, 7, 7};
    for (uint8_t n = 0; n < 14; ++n) {
        PartySizeExpansionCheck(ClampExpDivisorIndex(n) == expectedExpIdx[n], "ClampExpDivisorIndex 0..13");
    }

    // 3. Client capability gating (unpatched client must NEVER exceed 8 when requireClientCap=true).
    PartySizeExpansionCheck(EffectivePartyCap(12, true, false, 8, true) == 8,
                            "unpatched joiner capped at 8");
    PartySizeExpansionCheck(EffectivePartyCap(12, true, true, 12, false) == 8,
                            "party with unpatched existing member capped at 8");
    PartySizeExpansionCheck(EffectivePartyCap(12, true, true, 12, true) == 12,
                            "all patched clients reach 12");
    PartySizeExpansionCheck(EffectivePartyCap(12, true, true, 10, true) == 10,
                            "joiner maxSupported limits cap");
    PartySizeExpansionCheck(EffectivePartyCap(10, true, true, 12, true) == 10,
                            "server configuredMax limits cap");
    PartySizeExpansionCheck(EffectivePartyCap(12, false, false, 8, false) == 12,
                            "requireClientCap=false allows configured max");

    // 4. [16,7] joiner payload size calculation (0..11 valid, >=12 rejected).
    PartySizeExpansionCheck(ComputeJoinerResultPayloadSize(0) == 2, "[16,7] 0 entries");
    PartySizeExpansionCheck(ComputeJoinerResultPayloadSize(7) == 163, "[16,7] 7 entries");
    PartySizeExpansionCheck(ComputeJoinerResultPayloadSize(8) == 186, "[16,7] 8 entries");
    PartySizeExpansionCheck(ComputeJoinerResultPayloadSize(11) == 255, "[16,7] 11 entries");
    PartySizeExpansionCheck(ComputeJoinerResultPayloadSize(12) == 0, "[16,7] >11 rejected");

    // 5. Packet parsers reject bad lengths / bad sub-opcodes and clamp values.
    {
        ClientCapHello hello{static_cast<uint8_t>(SubOpcode::C2S_ClientCapHello), ClientProtocolVersion, 12, 0};
        ClientCapHello parsed{};
        PartySizeExpansionCheck(ParseClientCapHello(reinterpret_cast<const uint8_t*>(&hello), sizeof(hello), parsed) &&
                                    parsed.maxSupportedMembers == 12,
                                "ParseClientCapHello valid");
        PartySizeExpansionCheck(!ParseClientCapHello(reinterpret_cast<const uint8_t*>(&hello), 3, parsed),
                                "ParseClientCapHello short rejected");
        hello.subOpcode = 99;
        PartySizeExpansionCheck(!ParseClientCapHello(reinterpret_cast<const uint8_t*>(&hello), sizeof(hello), parsed),
                                "ParseClientCapHello wrong subOpcode rejected");
        hello.subOpcode = static_cast<uint8_t>(SubOpcode::C2S_ClientCapHello);
        hello.protocolVersion = 0;
        PartySizeExpansionCheck(!ParseClientCapHello(reinterpret_cast<const uint8_t*>(&hello), sizeof(hello), parsed),
                                "ParseClientCapHello version 0 rejected");
    }
    {
        ConfigSync sync{static_cast<uint8_t>(SubOpcode::S2C_ConfigSync), 20, 1, FlagModEnabled};
        ConfigSync parsed{};
        PartySizeExpansionCheck(ParseConfigSync(reinterpret_cast<const uint8_t*>(&sync), sizeof(sync), parsed) &&
                                    parsed.maxPartyMembers == 12,
                                "ParseConfigSync clamps >12 to 12");
        sync.maxPartyMembers = 4;
        PartySizeExpansionCheck(ParseConfigSync(reinterpret_cast<const uint8_t*>(&sync), sizeof(sync), parsed) &&
                                    parsed.maxPartyMembers == 8,
                                "ParseConfigSync clamps <8 to 8");
        PartySizeExpansionCheck(!ParseConfigSync(reinterpret_cast<const uint8_t*>(&sync), 2, parsed),
                                "ParseConfigSync short rejected");
    }
    {
        ControlConfigReply cfg{1, 15, 1, FlagModEnabled};
        ControlConfigReply parsed{};
        PartySizeExpansionCheck(ParseControlConfigReply(reinterpret_cast<const uint8_t*>(&cfg), sizeof(cfg), parsed) &&
                                    parsed.maxPartyMembers == 12 && parsed.enabled == 1,
                                "ParseControlConfigReply clamps >12 to 12");
        PartySizeExpansionCheck(!ParseControlConfigReply(nullptr, 4, parsed), "ParseControlConfigReply null rejected");
    }

    // 6. ContiguousPartySlots<int*, 12> full 12-member lifecycle:
    //    insert 12, reject 13th, reject duplicate, round-robin Turn loot across all 12,
    //    remove middle + end + slot 0, boss promotion, null-terminator invariant.
    {
        int fakeMembers[13] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        ContiguousPartySlots<int*, 12> tbl;
        PartySizeExpansionCheck(tbl.Count() == 0 && tbl.slots[0] == nullptr, "initial empty");

        for (int i = 0; i < 12; ++i) {
            PartySizeExpansionCheck(tbl.Insert(&fakeMembers[i], 12), "insert member 0..11");
        }
        PartySizeExpansionCheck(tbl.Count() == 12, "count == 12");
        PartySizeExpansionCheck(tbl.slots[12] == nullptr, "sentinel null terminator preserved at [12]");
        PartySizeExpansionCheck(!tbl.Insert(&fakeMembers[12], 12), "13th member rejected");
        PartySizeExpansionCheck(!tbl.Insert(&fakeMembers[5], 12), "duplicate member rejected");

        // Turn loot round-robin across all 12 members.
        int* author = &fakeMembers[0];
        for (int step = 1; step <= 12; ++step) {
            author = tbl.ComputeNextLootAuthor(author, 12);
            PartySizeExpansionCheck(author == &fakeMembers[step % 12], "Turn loot wraps 0->1->...->11->0");
        }

        // Remove slot 9 (in expanded range 8..11) and verify compaction.
        PartySizeExpansionCheck(tbl.Remove(&fakeMembers[9], 12), "remove slot 9");
        PartySizeExpansionCheck(tbl.Count() == 11, "count == 11 after remove");
        PartySizeExpansionCheck(!tbl.Contains(&fakeMembers[9], 12), "slot 9 absent");
        PartySizeExpansionCheck(tbl.slots[9] == &fakeMembers[10] && tbl.slots[10] == &fakeMembers[11] &&
                                    tbl.slots[11] == nullptr,
                                "compacted left after removing slot 9");

        // Promote member 11 (currently at index 10) to boss (slot 0).
        PartySizeExpansionCheck(tbl.PromoteToSlotZero(&fakeMembers[11], 12), "promote slot 10 to boss");
        PartySizeExpansionCheck(tbl.slots[0] == &fakeMembers[11] && tbl.slots[10] == &fakeMembers[0],
                                "boss swap preserves all members");
        PartySizeExpansionCheck(tbl.Count() == 11, "count unchanged after promotion");

        // Re-insert member 12 into slot 11 (12th member).
        PartySizeExpansionCheck(tbl.Insert(&fakeMembers[12], 12) && tbl.Count() == 12, "re-fill to 12");

        // Clear resets all slots including sentinel.
        tbl.Clear();
        PartySizeExpansionCheck(tbl.Count() == 0 && tbl.slots[0] == nullptr && tbl.slots[12] == nullptr,
                                "Clear zeroes all slots");
    }

    // 7. KillMonsterExpNotify spill state (entries 8..11).
    {
        int p[5] = {10, 20, 30, 40, 50};
        int notifyA = 1, notifyB = 2;
        ExpNotifySpillState<int*> spill;
        PartySizeExpansionCheck(!spill.Matches(&notifyA), "spill initially empty");
        for (int i = 0; i < 4; ++i) {
            PartySizeExpansionCheck(spill.TryPush(&notifyA, &p[i], static_cast<float>(100 + i)),
                                    "push spill 0..3");
        }
        PartySizeExpansionCheck(!spill.TryPush(&notifyA, &p[4], 999.0f), "5th spill rejected (cap 4)");
        PartySizeExpansionCheck(spill.Matches(&notifyA) && spill.count == 4 &&
                                    spill.entries[3].player == &p[3] && spill.entries[3].exp == 103.0f,
                                "spill entries intact");
        // New owner automatically resets previous stale spill.
        PartySizeExpansionCheck(spill.TryPush(&notifyB, &p[0], 55.0f) && spill.Matches(&notifyB) &&
                                    spill.count == 1 && !spill.Matches(&notifyA),
                                "new owner resets stale spill");
        spill.Reset();
        PartySizeExpansionCheck(!spill.Matches(&notifyB) && spill.count == 0, "Reset clears spill");
    }

    std::cout << "PASS PartySizeExpansion: protocol/cap/exp-clamp/12-slot-state/loot-rotation/spill\n";
}
