#include "net/codecs/CodecsWave3WarParty.h"

#include "core/ByteReader.h"
#include "net/codecs/CodecHelpers.h"
#include "net/wire/WireCore.h"
#include "net/wire/WireEndgame.h"
#include "net/wire/WireSocial.h"

#include <algorithm>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
constexpr std::size_t kMaxPartyMembers = 16;
constexpr std::size_t kMaxPartyBuffs = 64;
constexpr std::size_t kMaxDungeonPortals = 64;
constexpr std::size_t kMaxDungeonObjectives = 32;

void PopulatePartyBuffEntry(const wire::PartyMemberBuffEntryWire& wireEntry, PartyMemberBuffEntry& out) noexcept
{
    out.contType = static_cast<std::uint8_t>(wireEntry.packedEffect >> 12);
    out.effectCode = static_cast<std::uint16_t>(wireEntry.packedEffect & 0x0FFFu);
    out.level = wireEntry.level;
}

core::Result<PartyExtendedEvent> DecodePartyJoinerList(std::span<const std::uint8_t> payload)
{
    const auto hdr = ReadExactStruct<wire::PartyJoinerListHeaderZocl>(payload, "PartyJoinerList[16,7]");
    if (!hdr)
        return hdr.GetError();
    const std::uint8_t count = hdr.Value().listNum;
    if (count > kMaxPartyMembers)
        return core::MakeError(std::format("PartyJoinerList[16,7]: listNum {} exceeds {}", count, kMaxPartyMembers));
    core::ByteReader reader(payload.subspan(sizeof(wire::PartyJoinerListHeaderZocl)));
    const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::PartyMemberEntryWire);
    if (reader.Remaining() < need)
        return core::MakeError(
            std::format("PartyJoinerList[16,7]: truncated member entries ({} < {} bytes)", reader.Remaining(), need));
    PartyExtendedEvent ev{};
    ev.action = PartyExtendedEvent::Action::JoinerList;
    ev.subType = wire::kSubPartyJoinerListZocl;
    ev.lootMode = hdr.Value().lootMode;
    ev.members.reserve(count);
    for (std::uint8_t i = 0; i < count; ++i)
    {
        wire::PartyMemberEntryWire entry{};
        if (!reader.Read(entry))
            return core::MakeError("PartyJoinerList[16,7]: truncated member entry");
        ev.members.push_back(PartyMemberListEntry{
            entry.index, entry.serial, ReadTrimmedFixedString(entry.name, sizeof(entry.name))});
    }
    return ev;
}

core::Result<PartyExtendedEvent> DecodePartyStatusSync(std::span<const std::uint8_t> payload)
{
    const auto hdrRes = ReadExactStruct<wire::PartyMemberUpdateZocl>(payload, "PartyMemberUpdate[16,19]");
    if (!hdrRes)
        return hdrRes.GetError();
    const auto& hdr = hdrRes.Value();
    if (hdr.buffCount > kMaxPartyBuffs)
        return core::MakeError(
            std::format("PartyMemberUpdate[16,19]: buffCount {} exceeds {}", hdr.buffCount, kMaxPartyBuffs));
    core::ByteReader reader(payload.subspan(sizeof(wire::PartyMemberUpdateZocl)));
    const std::size_t need = static_cast<std::size_t>(hdr.buffCount) * sizeof(wire::PartyMemberBuffEntryWire);
    if (reader.Remaining() < need)
        return core::MakeError(
            std::format("PartyMemberUpdate[16,19]: truncated buff entries ({} < {} bytes)", reader.Remaining(), need));
    PartyExtendedEvent ev{};
    ev.action = PartyExtendedEvent::Action::MemberStatusSync;
    ev.subType = wire::kSubPartyMemberUpdate;
    ev.serial = hdr.serial;
    ev.hpRatio = static_cast<float>(hdr.hpScaled10000) / 10000.0f;
    ev.fpRatio = static_cast<float>(hdr.fpScaled10000) / 10000.0f;
    ev.spRatio = static_cast<float>(hdr.spScaled10000) / 10000.0f;
    ev.level = hdr.level;
    ev.mapCode = hdr.mapIndex;
    ev.posX = static_cast<float>(hdr.x);
    ev.posZ = static_cast<float>(hdr.z);
    ev.buffs.reserve(hdr.buffCount);
    for (std::uint8_t i = 0; i < hdr.buffCount; ++i)
    {
        wire::PartyMemberBuffEntryWire buffWire{};
        if (!reader.Read(buffWire))
            return core::MakeError("PartyMemberUpdate[16,19]: truncated buff entry");
        PartyMemberBuffEntry buff{};
        PopulatePartyBuffEntry(buffWire, buff);
        ev.buffs.push_back(buff);
    }
    return ev;
}

core::Result<PartyExtendedEvent> DecodePartyByteAction(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    const auto bRes = ReadSingleByte(payload, "PartyByte[16]");
    if (!bRes)
        return bRes.GetError();
    PartyExtendedEvent ev{};
    ev.subType = subType;
    ev.code = bRes.Value();
    if (subType == wire::kSubPartyDisbandZocl)
    {
        ev.action = PartyExtendedEvent::Action::Disband;
        ev.flag = (ev.code != 0u);
    }
    else if (subType == wire::kSubPartyLockZocl)
    {
        ev.action = PartyExtendedEvent::Action::LockResult;
        ev.flag = (ev.code != 0u && ev.code != 0xFFu);
    }
    else if (subType == wire::kSubPartyLootShareZocl)
    {
        ev.action = PartyExtendedEvent::Action::LootShareUpdated;
        ev.lootMode = ev.code;
    }
    else
    {
        ev.action = PartyExtendedEvent::Action::RemoteInviteResult;
    }
    return ev;
}

core::Result<PartyExtendedEvent> DecodePartyVitalAction(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::PartyMemberVitalZocl>(payload, "PartyMemberVital[16]");
    if (!wRes)
        return wRes.GetError();
    PartyExtendedEvent ev{};
    ev.subType = subType;
    ev.serial = wRes.Value().serial;
    ev.rawValue = wRes.Value().scaled10000;
    const float ratio = static_cast<float>(wRes.Value().scaled10000) / 10000.0f;
    if (subType == wire::kSubPartyMemberHpZocl)
    {
        ev.action = PartyExtendedEvent::Action::MemberHp;
        ev.hpRatio = ratio;
    }
    else if (subType == wire::kSubPartyMemberFpZocl)
    {
        ev.action = PartyExtendedEvent::Action::MemberFp;
        ev.fpRatio = ratio;
    }
    else
    {
        ev.action = PartyExtendedEvent::Action::MemberSp;
        ev.spRatio = ratio;
    }
    return ev;
}

core::Result<BattleDungeonEvent> DecodeBattleDungeonMissionStart(std::span<const std::uint8_t> payload)
{
    const auto hdrRes =
        ReadExactStruct<wire::BattleDungeonMissionStartHeaderZocl>(payload, "BattleDungeonMissionStart[35,13]");
    if (!hdrRes)
        return hdrRes.GetError();
    const auto& hdr = hdrRes.Value();
    if (hdr.objectiveCount > kMaxDungeonObjectives)
        return core::MakeError(
            std::format("BattleDungeonMissionStart[35,13]: objectiveCount {} exceeds {}", hdr.objectiveCount,
                        kMaxDungeonObjectives));
    core::ByteReader reader(payload.subspan(sizeof(wire::BattleDungeonMissionStartHeaderZocl)));
    const std::size_t need =
        static_cast<std::size_t>(hdr.objectiveCount) * sizeof(wire::BattleDungeonObjectiveStartWire);
    if (reader.Remaining() < need)
        return core::MakeError(std::format("BattleDungeonMissionStart[35,13]: truncated objectives ({} < {} bytes)",
                                           reader.Remaining(), need));
    BattleDungeonEvent ev{};
    ev.action = BattleDungeonEvent::Action::MissionStart;
    ev.subType = wire::kSubBattleDungeonMissionStartZocl;
    ev.text = ReadTrimmedFixedString(hdr.missionCode, sizeof(hdr.missionCode));
    ev.limitSec = hdr.limitSec;
    ev.slotOrFlag = hdr.clearCondition;
    ev.objectives.reserve(hdr.objectiveCount);
    for (std::uint8_t i = 0; i < hdr.objectiveCount; ++i)
    {
        wire::BattleDungeonObjectiveStartWire row{};
        if (!reader.Read(row))
            return core::MakeError("BattleDungeonMissionStart[35,13]: truncated objective entry");
        ev.objectives.push_back(BattleDungeonObjectiveEntry{
            row.actType, row.reqSub, row.targetIndex, row.targetCount,
            ReadTrimmedFixedString(row.descCode, sizeof(row.descCode)), false, 0u, row.isAllPass != 0});
    }
    return ev;
}

core::Result<BattleDungeonEvent> DecodeBattleDungeonMissionSync(std::span<const std::uint8_t> payload)
{
    const auto hdrRes =
        ReadExactStruct<wire::BattleDungeonMissionSyncHeaderZocl>(payload, "BattleDungeonMissionSync[35,17]");
    if (!hdrRes)
        return hdrRes.GetError();
    const auto& hdr = hdrRes.Value();
    if (hdr.objectiveCount > kMaxDungeonObjectives)
        return core::MakeError(
            std::format("BattleDungeonMissionSync[35,17]: objectiveCount {} exceeds {}", hdr.objectiveCount,
                        kMaxDungeonObjectives));
    core::ByteReader reader(payload.subspan(sizeof(wire::BattleDungeonMissionSyncHeaderZocl)));
    const std::size_t need =
        static_cast<std::size_t>(hdr.objectiveCount) * sizeof(wire::BattleDungeonObjectiveSyncWire);
    if (reader.Remaining() < need)
        return core::MakeError(std::format("BattleDungeonMissionSync[35,17]: truncated objectives ({} < {} bytes)",
                                           reader.Remaining(), need));
    BattleDungeonEvent ev{};
    ev.action = BattleDungeonEvent::Action::MissionSync;
    ev.subType = wire::kSubBattleDungeonMissionSyncZocl;
    ev.text = ReadTrimmedFixedString(hdr.missionCode, sizeof(hdr.missionCode));
    ev.limitSec = hdr.limitSec;
    ev.elapsedSec = hdr.elapsedSec;
    ev.slotOrFlag = hdr.clearCondition;
    ev.objectives.reserve(hdr.objectiveCount);
    for (std::uint8_t i = 0; i < hdr.objectiveCount; ++i)
    {
        wire::BattleDungeonObjectiveSyncWire row{};
        if (!reader.Read(row))
            return core::MakeError("BattleDungeonMissionSync[35,17]: truncated objective entry");
        ev.objectives.push_back(BattleDungeonObjectiveEntry{
            row.actType, row.reqSub, row.targetIndex, row.targetCount,
            ReadTrimmedFixedString(row.descCode, sizeof(row.descCode)), row.completeFlag != 0, row.progressCount,
            row.isAllPass != 0});
    }
    return ev;
}
} // namespace

// ---------------------------------------------------------------------------
// [16, x] Party extended encoders
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> EncodePartyApplyRequest(std::uint16_t bossIndex)
{
    return PackStructBytes(wire::PartyApplyReqClzo{bossIndex});
}

std::vector<std::uint8_t> EncodePartyJoinAcceptRequest(std::uint16_t applicantIndex, std::uint32_t applicantSerial)
{
    return PackStructBytes(wire::PartyApplyAcceptReqClzo{applicantIndex, applicantSerial});
}

std::vector<std::uint8_t> EncodePartyLeaveRequest()
{
    return {};
}

std::vector<std::uint8_t> EncodePartyKickRequest(std::uint32_t targetSerial)
{
    return PackStructBytes(targetSerial);
}

std::vector<std::uint8_t> EncodePartyLeaderTransferRequest(std::uint32_t newLeaderSerial)
{
    return PackStructBytes(newLeaderSerial);
}

std::vector<std::uint8_t> EncodePartyLockRequest(bool locked)
{
    return std::vector<std::uint8_t>{static_cast<std::uint8_t>(locked ? 1u : 0u)};
}

std::vector<std::uint8_t> EncodePartyLootShareRequest(std::uint8_t lootShareMode)
{
    return std::vector<std::uint8_t>{lootShareMode};
}

core::Result<std::vector<std::uint8_t>> EncodePartyRemoteInviteRequest(std::string_view targetName)
{
    wire::PartyRemoteInviteReqClzo w{};
    const auto copyRes = CopyFixedField(w.targetName, targetName, "PartyRemoteInviteRequest", false);
    if (!copyRes)
        return copyRes.GetError();
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodePartyRemoteInviteAnswerRequest(bool accept, std::uint16_t bossIndex,
                                                                 std::uint32_t bossSerial)
{
    return PackStructBytes(
        wire::PartyRemoteInviteAnswerReqClzo{static_cast<std::uint8_t>(accept ? 0u : 1u), bossIndex, bossSerial});
}

// ---------------------------------------------------------------------------
// [16, x] Party extended decoder
// ---------------------------------------------------------------------------

core::Result<PartyExtendedEvent> DecodePartyExtendedPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    PartyExtendedEvent ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubPartyInviteQuestion:
    case wire::kSubPartyApplyQuestionZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyApplyQuestionZocl>(payload, "PartyPrompt[16]");
        if (!wRes)
            return wRes.GetError();
        ev.action = (subType == wire::kSubPartyInviteQuestion) ? PartyExtendedEvent::Action::InviteQuestion
                                                               : PartyExtendedEvent::Action::ApplyQuestion;
        ev.netIndex = wRes.Value().applicantIndex;
        ev.serial = wRes.Value().applicantSerial;
        return ev;
    }
    case wire::kSubPartyJoinerListZocl:
        return DecodePartyJoinerList(payload);
    case wire::kSubPartyMemberJoinZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyMemberJoinZocl>(payload, "PartyMemberJoin[16,8]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::MemberJoin;
        ev.serial = wRes.Value().serial;
        ev.name = ReadTrimmedFixedString(wRes.Value().name, sizeof(wRes.Value().name));
        ev.lootMode = wRes.Value().lootMode;
        ev.netIndex = wRes.Value().index;
        return ev;
    }
    case wire::kSubPartyMemberLeaveZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyMemberLeaveZocl>(payload, "PartyMemberLeave[16,10]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::MemberLeave;
        ev.serial = wRes.Value().serial;
        ev.flag = (wRes.Value().isDisconnect != 0u);
        return ev;
    }
    case wire::kSubPartyMemberKickZocl:
    case wire::kSubPartyLeaderTransferZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "PartySerial[16]");
        if (!sRes)
            return sRes.GetError();
        ev.action = (subType == wire::kSubPartyMemberKickZocl) ? PartyExtendedEvent::Action::MemberKick
                                                               : PartyExtendedEvent::Action::LeaderTransfer;
        ev.serial = sRes.Value();
        return ev;
    }
    case wire::kSubPartyDisbandZocl:
    case wire::kSubPartyLockZocl:
    case wire::kSubPartyLootShareZocl:
    case wire::kSubPartyRemoteInviteResultZocl:
        return DecodePartyByteAction(subType, payload);
    case wire::kSubPartyMemberUpdate:
        return DecodePartyStatusSync(payload);
    case wire::kSubPartyMemberHpZocl:
    case wire::kSubPartyMemberFpZocl:
    case wire::kSubPartyMemberSpZocl:
        return DecodePartyVitalAction(subType, payload);
    case wire::kSubPartyMemberLevelZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyMemberLevelZocl>(payload, "PartyMemberLevel[16,23]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::MemberLevel;
        ev.serial = wRes.Value().serial;
        ev.level = wRes.Value().level;
        return ev;
    }
    case wire::kSubPartyMemberPosZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyMemberPosZocl>(payload, "PartyMemberPos[16,24]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::MemberPosition;
        ev.serial = wRes.Value().serial;
        ev.mapCode = wRes.Value().mapCode;
        ev.posX = static_cast<float>(wRes.Value().posX);
        ev.posZ = static_cast<float>(wRes.Value().posZ);
        return ev;
    }
    case wire::kSubPartyMemberMaxStatStubZocl:
        ev.action = PartyExtendedEvent::Action::MemberMaxStatStub;
        return ev;
    case wire::kSubPartyMemberBuffZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyMemberBuffZocl>(payload, "PartyMemberBuff[16,26]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::MemberBuff;
        ev.serial = wRes.Value().serial;
        ev.code = wRes.Value().removeFlag;
        ev.flag = (wRes.Value().removeFlag == 0u);
        PartyMemberBuffEntry buff{};
        PopulatePartyBuffEntry({wRes.Value().packedEffect, wRes.Value().level}, buff);
        ev.buffs.push_back(buff);
        return ev;
    }
    case wire::kSubPartyExpNotifyZocl:
    {
        const auto expRes = ReadExactStruct<std::uint32_t>(payload, "PartyExpNotify[16,27]");
        if (!expRes)
            return expRes.GetError();
        ev.action = PartyExtendedEvent::Action::ExpNotify;
        ev.rawValue = expRes.Value();
        ev.expRatio = static_cast<double>(expRes.Value()) / 1000000.0;
        return ev;
    }
    case wire::kSubPartyMemberLootItemZocl:
    {
        const auto wRes = ReadExactStruct<wire::PartyMemberLootItemZocl>(payload, "PartyMemberLootItem[16,30]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::MemberLootItem;
        ev.serial = wRes.Value().looterSerial;
        ev.tableCode = wRes.Value().tableCode;
        ev.itemIndex = wRes.Value().itemIndex;
        ev.amount = wRes.Value().amount;
        return ev;
    }
    case wire::kSubPartyRemoteInviteQuestionZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::PartyRemoteInviteQuestionZocl>(payload, "PartyRemoteInviteQuestion[16,33]");
        if (!wRes)
            return wRes.GetError();
        ev.action = PartyExtendedEvent::Action::RemoteInviteQuestion;
        ev.netIndex = wRes.Value().bossIndex;
        ev.serial = wRes.Value().bossSerial;
        ev.name = ReadTrimmedFixedString(wRes.Value().bossName, sizeof(wRes.Value().bossName));
        return ev;
    }
    case wire::kSubPartyNoticeZocl:
        ev.action = PartyExtendedEvent::Action::Notice;
        ev.code = payload.empty() ? 0u : payload[0];
        return ev;
    default:
        return core::MakeError(std::format("Party[16,{}]: unsupported subtype", subType));
    }
}

// ---------------------------------------------------------------------------
// [25, x] HSKQuest / ChipWar encoder & decoder
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> EncodeHskMineWarpRequest(std::uint8_t pad)
{
    return PackStructBytes(wire::HolyMineWarpReqClzo{pad});
}

core::Result<HskWarEvent> DecodeHskWarPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    HskWarEvent ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubHolyChipHp:
    {
        ev.action = HskWarEvent::Action::ChipHp;
        if (payload.size() >= sizeof(wire::HolyChipHpExtZocl))
        {
            const auto wRes = ReadExactStruct<wire::HolyChipHpExtZocl>(payload, "HolyChipHp[25,1]");
            if (!wRes)
                return wRes.GetError();
            ev.chipHp = wRes.Value().chipHp;
            return ev;
        }
        const auto legRes = ReadExactStruct<wire::HolyChipHpZocl>(payload, "HolyChipHpLegacy[25,1]");
        if (!legRes)
            return legRes.GetError();
        ev.raceCode = legRes.Value().raceCode;
        ev.param = legRes.Value().hpScaled10000;
        ev.hpRatio = static_cast<float>(legRes.Value().hpScaled10000) / 10000.0f;
        ev.remainSec = legRes.Value().remainingSec;
        return ev;
    }
    case wire::kSubHolyRaceWinZocl:
    {
        const auto bRes = ReadSingleByte(payload, "HolyRaceWin[25,2]");
        if (!bRes)
            return bRes.GetError();
        ev.action = HskWarEvent::Action::RaceWin;
        ev.raceCode = bRes.Value();
        return ev;
    }
    case wire::kSubHolyWarEndZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyWarEndZocl>(payload, "HolyWarEnd[25,3]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::WarEnd;
        ev.raceCode = wRes.Value().winRace;
        ev.code = wRes.Value().endFlag;
        ev.stateOrMode = wRes.Value().keeperState;
        return ev;
    }
    case wire::kSubHolyKeeperDieZocl:
        ev.action = HskWarEvent::Action::KeeperDie;
        return ev;
    case wire::kSubHolyWarStartZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyWarStartZocl>(payload, "HolyWarStart[25,10]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::WarStart;
        ev.stateOrMode = wRes.Value().mode;
        ev.param = wRes.Value().chipStateParam;
        ev.chipHp = wRes.Value().chipHp;
        ev.questStep = wRes.Value().questStep;
        return ev;
    }
    case wire::kSubHolyChipBreakZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyChipBreakZocl>(payload, "HolyChipBreak[25,11]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::ChipBreak;
        ev.raceCode = wRes.Value().winRace;
        ev.secondaryRace = wRes.Value().breakerRace;
        ev.name = ReadTrimmedFixedString(wRes.Value().breakerName, sizeof(wRes.Value().breakerName));
        ev.param = wRes.Value().guildOrChipId;
        ev.serial = wRes.Value().breakerSerial;
        return ev;
    }
    case wire::kSubHolyChipStateZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyChipStateZocl>(payload, "HolyChipState[25,12]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::ChipState;
        ev.param = wRes.Value().chipStateParam;
        ev.chipHp = wRes.Value().chipHp;
        ev.questStep = wRes.Value().questStep;
        return ev;
    }
    case wire::kSubHolyDeliverResultZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyDeliverResultZocl>(payload, "HolyDeliverResult[25,13]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::DeliverResult;
        ev.code = wRes.Value().delivered;
        ev.flag = (wRes.Value().delivered != 0u);
        return ev;
    }
    case wire::kSubHolyKeeperHpZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyKeeperHpZocl>(payload, "HolyKeeperHp[25,14]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::KeeperHp;
        ev.serial = wRes.Value().keeperSerial;
        ev.stateOrMode = wRes.Value().state;
        ev.chipHp = wRes.Value().hpRate10k;
        ev.hpRatio = static_cast<float>(wRes.Value().hpRate10k) / 10000.0f;
        return ev;
    }
    case wire::kSubHolyMineControlZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyMineControlZocl>(payload, "HolyMineControl[25,15]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::MineControl;
        ev.raceCode = wRes.Value().controlRace;
        return ev;
    }
    case wire::kSubHolyTimerZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyTimerZocl>(payload, "HolyTimer[25,16]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::Timer;
        ev.remainSec = wRes.Value().remainSec;
        ev.flag = (wRes.Value().popupFlag == 1u);
        return ev;
    }
    case wire::kSubHolyChipHolderZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyChipHolderZocl>(payload, "HolyChipHolder[25,17]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::ChipHolder;
        ev.stateOrMode = wRes.Value().mode;
        ev.flag = (wRes.Value().mode != 0u);
        ev.raceCode = wRes.Value().race;
        ev.name = ReadTrimmedFixedString(wRes.Value().holderName, sizeof(wRes.Value().holderName));
        return ev;
    }
    case wire::kSubHolyHudResetZocl:
        ev.action = HskWarEvent::Action::HudReset;
        return ev;
    case wire::kSubHolyWarHudStateZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyWarHudStateZocl>(payload, "HolyWarHudState[25,19]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::WarHudState;
        ev.raceCode = wRes.Value().attackRace;
        ev.secondaryRace = wRes.Value().defendRace;
        return ev;
    }
    case wire::kSubHolyMineWarpRes:
    {
        const auto wRes = ReadExactStruct<wire::HolyMineWarpResZocl>(payload, "HolyMineWarpRes[25,25]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::MineWarpResult;
        ev.code = wRes.Value().result;
        ev.flag = (wRes.Value().result == 50u);
        ev.mapCode = wRes.Value().mapCode;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }
    case wire::kSubHolyPromptNoticeZocl:
    case wire::kSubHolyKeeperQuestZocl:
    case wire::kSubHolyBannerNoticeZocl:
    {
        const auto bRes = ReadSingleByte(payload, "HolyFlag[25]");
        if (!bRes)
            return bRes.GetError();
        ev.code = bRes.Value();
        ev.flag = (bRes.Value() == 1u);
        ev.action = (subType == wire::kSubHolyPromptNoticeZocl)   ? HskWarEvent::Action::PromptNotice
                    : (subType == wire::kSubHolyKeeperQuestZocl) ? HskWarEvent::Action::KeeperQuestGrant
                                                                 : HskWarEvent::Action::BannerNotice;
        return ev;
    }
    case wire::kSubHolyRewardNoticeZocl:
    {
        const auto wRes = ReadExactStruct<wire::HolyRewardNoticeZocl>(payload, "HolyRewardNotice[25,28]");
        if (!wRes)
            return wRes.GetError();
        ev.action = HskWarEvent::Action::RewardNotice;
        ev.stateOrMode = wRes.Value().mode;
        ev.param = wRes.Value().value;
        return ev;
    }
    default:
        return core::MakeError(std::format("HSKQuest[25,{}]: unsupported subtype", subType));
    }
}

// ---------------------------------------------------------------------------
// [35, x] BattleDungeon encoders & decoder
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> EncodeBattleDungeonOpenGateRequest(std::uint32_t keyItemSerial)
{
    return PackStructBytes(wire::BattleDungeonOpenGateReqClzo{keyItemSerial});
}

std::vector<std::uint8_t> EncodeBattleDungeonEnterRequest(std::uint16_t gateIndex, std::uint32_t gateSerial)
{
    return PackStructBytes(wire::BattleDungeonEnterReqClzo{gateIndex, gateSerial});
}

core::Result<BattleDungeonEvent> DecodeBattleDungeonPacket(std::uint8_t subType,
                                                           std::span<const std::uint8_t> payload)
{
    BattleDungeonEvent ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubBattleDungeonMemberAddZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonMemberAddZocl>(payload, "BattleDungeonMemberAdd[35,1]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::MemberAdded;
        ev.serial = wRes.Value().memberSerial;
        ev.text = ReadTrimmedFixedString(wRes.Value().name, sizeof(wRes.Value().name));
        return ev;
    }
    case wire::kSubBattleDungeonMemberDelZocl:
    case wire::kSubBattleDungeonMemberReadyZocl:
    case wire::kSubBattleDungeonMissionParamZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "BattleDungeonSerial[35]");
        if (!sRes)
            return sRes.GetError();
        ev.action = (subType == wire::kSubBattleDungeonMemberDelZocl)   ? BattleDungeonEvent::Action::MemberRemoved
                    : (subType == wire::kSubBattleDungeonMemberReadyZocl) ? BattleDungeonEvent::Action::MemberReady
                                                                          : BattleDungeonEvent::Action::MissionParam;
        ev.serial = sRes.Value();
        return ev;
    }
    case wire::kSubBattleDungeonMissionInfoZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonMissionInfoZocl>(payload, "BattleDungeonMissionInfo[35,4]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::MissionInfo;
        ev.text = ReadTrimmedFixedString(wRes.Value().missionCode, sizeof(wRes.Value().missionCode));
        ev.goalOrParam = wRes.Value().goalCode;
        ev.limitSec = wRes.Value().limitSec;
        ev.bonusOrExp = wRes.Value().bonusOrExp;
        ev.param1 = wRes.Value().param1;
        ev.param2 = wRes.Value().param2;
        return ev;
    }
    case wire::kSubBattleDungeonMissionTickStubZocl:
        ev.action = BattleDungeonEvent::Action::MissionTickStub;
        return ev;
    case wire::kSubBattleDungeonKillCountZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonKillCountZocl>(payload, "BattleDungeonKillCount[35,6]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::KillCount;
        ev.slotOrFlag = wRes.Value().targetSlot;
        ev.itemOrKillCount = wRes.Value().killCount;
        return ev;
    }
    case wire::kSubBattleDungeonPortalUnlockZocl:
    case wire::kSubBattleDungeonObjectiveDoneZocl:
    {
        const auto bRes = ReadSingleByte(payload, "BattleDungeonSlot[35]");
        if (!bRes)
            return bRes.GetError();
        ev.action = (subType == wire::kSubBattleDungeonPortalUnlockZocl)
                        ? BattleDungeonEvent::Action::PortalUnlock
                        : BattleDungeonEvent::Action::ObjectiveDone;
        ev.slotOrFlag = bRes.Value();
        return ev;
    }
    case wire::kSubBattleDungeonPortalListZocl:
    {
        const auto countRes = ReadSingleByte(payload, "BattleDungeonPortalList[35,8]");
        if (!countRes)
            return countRes.GetError();
        const std::uint8_t count = countRes.Value();
        if (count > kMaxDungeonPortals)
            return core::MakeError(
                std::format("BattleDungeonPortalList[35,8]: count {} exceeds {}", count, kMaxDungeonPortals));
        if (payload.size() < 1u + static_cast<std::size_t>(count))
            return core::MakeError("BattleDungeonPortalList[35,8]: truncated portal array");
        ev.action = BattleDungeonEvent::Action::PortalList;
        ev.unlockedPortals.assign(payload.begin() + 1, payload.begin() + 1 + static_cast<std::ptrdiff_t>(count));
        return ev;
    }
    case wire::kSubBattleDungeonStageAdvanceZocl:
        ev.action = BattleDungeonEvent::Action::StageAdvance;
        if (!payload.empty())
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data()),
                                             (std::min<std::size_t>)(payload.size(), 17u));
        return ev;
    case wire::kSubBattleDungeonMissionClearZocl:
        ev.action = BattleDungeonEvent::Action::MissionClear;
        return ev;
    case wire::kSubBattleDungeonMissionFailZocl:
        ev.action = BattleDungeonEvent::Action::MissionFail;
        return ev;
    case wire::kSubBattleDungeonMissionStartZocl:
        return DecodeBattleDungeonMissionStart(payload);
    case wire::kSubBattleDungeonTimeoutWarnZocl:
        ev.action = BattleDungeonEvent::Action::TimeoutWarn;
        return ev;
    case wire::kSubBattleDungeonMissionSyncZocl:
        return DecodeBattleDungeonMissionSync(payload);
    case wire::kSubBattleDungeonSystemMsgZocl:
        ev.action = BattleDungeonEvent::Action::SystemMessage;
        if (!payload.empty())
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data()), payload.size());
        return ev;
    case wire::kSubBattleDungeonGateIdleStubZocl:
        ev.action = BattleDungeonEvent::Action::GateIdleStub;
        return ev;
    case wire::kSubBattleDungeonGateClosedZocl:
        ev.action = BattleDungeonEvent::Action::GateClosed;
        return ev;
    case wire::kSubBattleDungeonGateDestroyZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonGateDestroyExtZocl>(payload, "BattleDungeonGateDestroy[35,103]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::GateDestroy;
        ev.serial = wRes.Value().gateSerial;
        return ev;
    }
    case wire::kSubBattleDungeonGateOpenZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonGateOpenExtZocl>(payload, "BattleDungeonGateOpen[35,104]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::GateOpen;
        ev.gateIndex = wRes.Value().gateIndex;
        ev.serial = wRes.Value().gateSerial;
        return ev;
    }
    case wire::kSubBattleDungeonOpenGateRes:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonOpenGateResZocl>(payload, "BattleDungeonOpenGateRes[35,202]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::OpenGateResult;
        ev.errCode = wRes.Value().errCode;
        ev.gateIndex = wRes.Value().gateIndex;
        ev.serial = wRes.Value().gateSerial;
        return ev;
    }
    case wire::kSubBattleDungeonEnterRes:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonEnterResZocl>(payload, "BattleDungeonEnterRes[35,204]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::EnterResult;
        ev.errCode = wRes.Value().errCode;
        ev.mapCode = wRes.Value().mapCode;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }
    case wire::kSubBattleDungeonExitRes:
    {
        const auto wRes =
            ReadExactStruct<wire::BattleDungeonExitResZocl>(payload, "BattleDungeonExitRes[35,208]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::ExitResult;
        ev.errCode = wRes.Value().errCode;
        ev.mapCode = wRes.Value().mapCode;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }
    case wire::kSubBattleDungeonLootZocl:
    {
        const auto wRes = ReadExactStruct<wire::BattleDungeonLootZocl>(payload, "BattleDungeonLoot[35,212]");
        if (!wRes)
            return wRes.GetError();
        ev.action = BattleDungeonEvent::Action::LootNotify;
        ev.goalOrParam = wRes.Value().hasItem;
        ev.serial = wRes.Value().looterSerial;
        ev.tableCode = wRes.Value().tableCode;
        ev.itemOrKillCount = wRes.Value().itemIndex;
        return ev;
    }
    default:
        return core::MakeError(std::format("BattleDungeon[35,{}]: unsupported subtype", subType));
    }
}
} // namespace synaptix::net
