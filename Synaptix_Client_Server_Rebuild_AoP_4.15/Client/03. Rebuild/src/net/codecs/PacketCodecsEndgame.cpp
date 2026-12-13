#include "net/codecs/CodecsEndgame.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

std::vector<std::uint8_t> EncodePatriarchVoteRequest(std::uint32_t candidateSerial)
{
    return PackStructBytes(wire::VoteCastReqClzo{candidateSerial, 0});
}

std::vector<std::uint8_t> EncodeMakeTowerRequest(std::uint8_t isTower, std::uint8_t raceCode, std::uint16_t itemIndex,
                                                 std::uint32_t itemSerial)
{
    return PackStructBytes(wire::MakeTowerReqClzo{isTower, raceCode, itemIndex, itemSerial});
}

core::Result<ChipWarStateEvent> DecodeChipWarChipHp(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::HolyChipHpZocl>(payload, "HolyChipHp");
    if (!w)
    {
        return w.GetError();
    }
    return ChipWarStateEvent{w.Value().raceCode, static_cast<float>(w.Value().hpScaled10000) / 100.0f,
                             w.Value().remainingSec};
}

std::vector<std::uint8_t> EncodeNuclearTargetRequest(const core::Vec3& target)
{
    return PackStructBytes(wire::NuclearTargetReqClzo{target.x, target.y, target.z});
}

namespace
{
core::Result<std::vector<std::uint8_t>> EncodePatriarchNameAction(std::uint8_t slotOrMode, std::string_view charName,
                                                                  std::string_view label)
{
    wire::PatriarchNameActionReqClzo w{};
    w.slotOrMode = slotOrMode;
    const auto copyRes = CopyFixedField(w.name, charName, label, false);
    if (!copyRes)
    {
        return copyRes.GetError();
    }
    return PackStructBytes(w);
}
} // namespace

core::Result<std::vector<std::uint8_t>> EncodePatriarchAppointRequest(std::uint8_t slot, std::string_view charName)
{
    return EncodePatriarchNameAction(slot, charName, "PatriarchAppointRequest");
}

core::Result<std::vector<std::uint8_t>> EncodePatriarchPunishRequest(std::uint8_t mode, std::string_view charName)
{
    return EncodePatriarchNameAction(mode, charName, "PatriarchPunishRequest");
}

std::vector<std::uint8_t> EncodePatriarchTaxRateRequest(std::uint8_t taxRate)
{
    return std::vector<std::uint8_t>{taxRate};
}

core::Result<PatriarchEvent> DecodePatriarchPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    PatriarchEvent ev{};
    switch (subType)
    {
    case wire::kSubPatriarchCandidateRes:
    {
        core::ByteReader reader(payload);
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("PatriarchCandidates[56,2]: missing count");
        }
        const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::PatriarchCandidateZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(
                std::format("PatriarchCandidates[56,2]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
        }
        ev.action = PatriarchEvent::Action::CandidateList;
        ev.candidates.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            wire::PatriarchCandidateZocl row{};
            if (!reader.Read(row))
            {
                return core::MakeError("PatriarchCandidates[56,2]: truncated row");
            }
            ev.candidates.push_back(PatriarchCandidateEntry{row.classRank, row.score, row.serial,
                                                            ReadTrimmedFixedString(row.name, sizeof(row.name)),
                                                            ReadTrimmedFixedString(row.guild, sizeof(row.guild))});
        }
        return ev;
    }

    case wire::kSubPatriarchRankRes:
    {
        core::ByteReader reader(payload);
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("PatriarchRankList[56,5]: missing count");
        }
        const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::PatriarchRankEntryZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(
                std::format("PatriarchRankList[56,5]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
        }
        ev.action = PatriarchEvent::Action::RankList;
        ev.ranks.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            wire::PatriarchRankEntryZocl row{};
            if (!reader.Read(row))
            {
                return core::MakeError("PatriarchRankList[56,5]: truncated row");
            }
            ev.ranks.push_back(PatriarchRankEntry{row.rank, ReadTrimmedFixedString(row.name, sizeof(row.name)),
                                                  ReadTrimmedFixedString(row.guild, sizeof(row.guild)),
                                                  row.votesOrSerial});
        }
        return ev;
    }

    case wire::kSubPatriarchVoteBoardZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t pad = 0;
        std::uint8_t flag1 = 0;
        std::uint8_t flag2 = 0;
        std::uint8_t count = 0;
        if (!reader.Read(pad) || !reader.Read(flag1) || !reader.Read(flag2) || !reader.Read(count))
        {
            return core::MakeError("PatriarchVoteBoard[56,6]: truncated header");
        }
        const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::PatriarchVoteEntryZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(
                std::format("PatriarchVoteBoard[56,6]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
        }
        ev.action = PatriarchEvent::Action::VoteBoard;
        ev.roleOrReason = flag1;
        ev.subFlag = flag2;
        ev.voteEntries.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            wire::PatriarchVoteEntryZocl row{};
            if (!reader.Read(row))
            {
                return core::MakeError("PatriarchVoteBoard[56,6]: truncated row");
            }
            ev.voteEntries.push_back(
                PatriarchVoteEntry{row.rank, ReadTrimmedFixedString(row.name, sizeof(row.name)), row.percent});
        }
        return ev;
    }

    case wire::kSubPatriarchWinnersZocl:
    {
        if (payload.size() < 5u * 17u)
        {
            return core::MakeError("PatriarchWinners[56,7]: truncated 85-byte payload");
        }
        ev.action = PatriarchEvent::Action::Winners;
        ev.winners.reserve(5u);
        for (std::size_t i = 0; i < 5u; ++i)
        {
            ev.winners.push_back(
                ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + (i * 17u)), 17u));
        }
        return ev;
    }

    case wire::kSubPatriarchDismissZocl:
    {
        const auto w = ReadExactStruct<wire::PatriarchDismissZocl>(payload, "PatriarchDismiss[56,9]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PatriarchEvent::Action::DismissInform;
        ev.roleOrReason = w.Value().role;
        ev.subFlag = w.Value().sub;
        ev.name = ReadTrimmedFixedString(w.Value().name, sizeof(w.Value().name));
        return ev;
    }

    case wire::kSubPatriarchTaxRateZocl:
    {
        const auto tax = ReadSingleByte(payload, "PatriarchTaxRate[56,11]");
        if (!tax)
        {
            return tax.GetError();
        }
        ev.action = PatriarchEvent::Action::TaxRate;
        ev.taxRate = tax.Value();
        return ev;
    }

    case wire::kSubPatriarchTaxResultZocl:
    {
        const auto w = ReadExactStruct<wire::PatriarchTaxResultZocl>(payload, "PatriarchTaxResult[56,13]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = PatriarchEvent::Action::TaxResult;
        ev.errCode = w.Value().errOrFlag;
        ev.subFlag = w.Value().sub;
        ev.amount = w.Value().amount;
        ev.name = ReadTrimmedFixedString(w.Value().name, sizeof(w.Value().name));
        return ev;
    }

    case wire::kSubPatriarchPunishInformZocl:
    {
        if (payload.size() < 2u)
        {
            return core::MakeError("PatriarchPunishInform[56,14]: truncated payload");
        }
        ev.action = PatriarchEvent::Action::PunishInform;
        ev.roleOrReason = payload[0];
        ev.name = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + 1u),
                                         (std::min<std::size_t>)(payload.size() - 1u, 17u));
        return ev;
    }

    case wire::kSubPatriarchHistoryRes:
    {
        if (payload.size() < 4u * sizeof(wire::PatriarchHistoryEntryZocl))
        {
            return core::MakeError("PatriarchHistory[56,17]: truncated 108-byte payload");
        }
        core::ByteReader reader(payload);
        ev.action = PatriarchEvent::Action::History;
        ev.history.reserve(4u);
        for (std::size_t i = 0; i < 4u; ++i)
        {
            wire::PatriarchHistoryEntryZocl row{};
            if (!reader.Read(row))
            {
                return core::MakeError("PatriarchHistory[56,17]: truncated row");
            }
            ev.history.push_back(PatriarchHistoryEntry{row.rank, row.slot, row.score,
                                                       ReadTrimmedFixedString(row.name, sizeof(row.name))});
        }
        return ev;
    }

    case wire::kSubPatriarchErrorZocl:
    {
        const auto err = ReadSingleByte(payload, "PatriarchError[56,255]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = PatriarchEvent::Action::Error;
        ev.errCode = err.Value();
        return ev;
    }

    default:
        return core::MakeError(std::format("Patriarch: unsupported subType {}", subType));
    }
}

core::Result<DungeonEvent> DecodeDungeonPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    DungeonEvent ev{};
    switch (subType)
    {
    case wire::kSubDungeonErrorZocl:
    {
        const auto err = ReadSingleByte(payload, "DungeonError[19,2]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = DungeonEvent::Action::Error;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubDungeonGateCreateZocl:
    case wire::kSubDungeonGateFixPosZocl:
    {
        const auto w = ReadExactStruct<wire::DungeonGateCreateZocl>(payload, "DungeonGate");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = (subType == wire::kSubDungeonGateCreateZocl) ? DungeonEvent::Action::GateCreate
                                                                 : DungeonEvent::Action::GateFixPosition;
        ev.gateType = w.Value().gateType;
        ev.serial = w.Value().serial;
        ev.keeperSerial = w.Value().keeperSerial;
        ev.recIndex = w.Value().recIndex;
        ev.state = w.Value().state;
        ev.position = UnpackInt16Pos(w.Value().pos);
        return ev;
    }

    case wire::kSubDungeonGateDestroyZocl:
    {
        const auto w = ReadExactStruct<wire::DungeonGateDestroyZocl>(payload, "DungeonGateDestroy[19,4]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = DungeonEvent::Action::GateDestroy;
        ev.serial = w.Value().serial;
        return ev;
    }

    case wire::kSubDungeonGateStateZocl:
    {
        const auto w = ReadExactStruct<wire::DungeonGateStateZocl>(payload, "DungeonGateState[19,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = DungeonEvent::Action::GateState;
        ev.state = w.Value().state;
        ev.serial = w.Value().serial;
        return ev;
    }

    case wire::kSubDungeonEnterRes:
    case wire::kSubDungeonExitRes:
    {
        const auto w = ReadExactStruct<wire::DungeonTransitionResZocl>(payload, "DungeonTransition");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = (subType == wire::kSubDungeonEnterRes) ? DungeonEvent::Action::EnterResult
                                                           : DungeonEvent::Action::ExitResult;
        ev.errCode = w.Value().errCode;
        ev.mapIndex = w.Value().mapIndex;
        ev.position = UnpackInt16Pos(w.Value().pos);
        return ev;
    }

    case wire::kSubDungeonOpenFlagZocl:
    {
        const auto flag = ReadSingleByte(payload, "DungeonOpenFlag[19,9]");
        if (!flag)
        {
            return flag.GetError();
        }
        ev.action = DungeonEvent::Action::OpenFlag;
        ev.state = flag.Value();
        return ev;
    }

    case wire::kSubDungeonMissionInfoZocl:
    {
        const auto w = ReadExactStruct<wire::DungeonMissionInfoZocl>(payload, "DungeonMissionInfo[19,12]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = DungeonEvent::Action::MissionInfo;
        ev.remainingSec = w.Value().remainingSec;
        ev.killsRemaining = w.Value().killsRemaining;
        return ev;
    }

    default:
        return core::MakeError(std::format("Dungeon: unsupported subType {}", subType));
    }
}

std::vector<std::uint8_t> EncodeNuclearItemRequest(std::uint16_t itemSerial)
{
    return PackStructBytes(itemSerial);
}

core::Result<NuclearEvent> DecodeNuclearPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    NuclearEvent ev{};
    switch (subType)
    {
    case wire::kSubNuclearWarnZocl:
    {
        const auto state = ReadSingleByte(payload, "NuclearWarn[60,0]");
        if (!state)
        {
            return state.GetError();
        }
        ev.action = NuclearEvent::Action::Warn;
        ev.state = state.Value();
        return ev;
    }

    case wire::kSubNuclearLaunchZocl:
    {
        const auto w = ReadExactStruct<wire::NuclearLaunchZocl>(payload, "NuclearLaunch[60,3]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = NuclearEvent::Action::Launch;
        ev.position = {w.Value().pos[0], w.Value().pos[1], w.Value().pos[2]};
        ev.missileIndex = w.Value().missileIndex;
        return ev;
    }

    case wire::kSubNuclearDropStartZocl:
    case wire::kSubNuclearWarnStateZocl:
    case wire::kSubNuclearEndZocl:
    case wire::kSubNuclearCancelZocl:
    {
        const auto w = ReadExactStruct<wire::NuclearRaceMissileZocl>(payload, "NuclearRaceMissile");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = (subType == wire::kSubNuclearDropStartZocl) ? NuclearEvent::Action::DropStart
                  : (subType == wire::kSubNuclearWarnStateZocl) ? NuclearEvent::Action::WarnState
                  : (subType == wire::kSubNuclearEndZocl)       ? NuclearEvent::Action::End
                                                                : NuclearEvent::Action::Cancel;
        ev.raceCode = w.Value().raceCode;
        ev.missileIndex = w.Value().missileIndex;
        return ev;
    }

    case wire::kSubNuclearDropPosZocl:
    {
        const auto w = ReadExactStruct<wire::NuclearDropPosZocl>(payload, "NuclearDropPos[60,5]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = NuclearEvent::Action::DropPos;
        ev.raceCode = w.Value().raceCode;
        ev.missileIndex = w.Value().missileIndex;
        ev.position = {w.Value().pos[0], w.Value().pos[1], w.Value().pos[2]};
        return ev;
    }

    case wire::kSubNuclearImpactZocl:
    {
        const auto w = ReadExactStruct<wire::NuclearImpactZocl>(payload, "NuclearImpact[60,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = NuclearEvent::Action::Impact;
        ev.raceCode = w.Value().raceCode;
        ev.missileIndex = w.Value().missileIndex;
        return ev;
    }

    case wire::kSubNuclearListZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("NuclearList[60,10]: missing count");
        }
        if (count > 9u)
        {
            return core::MakeError(std::format("NuclearList[60,10]: invalid count {}", count));
        }
        const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::NuclearDropPosZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(
                std::format("NuclearList[60,10]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
        }
        ev.action = NuclearEvent::Action::List;
        ev.missiles.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            wire::NuclearDropPosZocl row{};
            if (!reader.Read(row))
            {
                return core::MakeError("NuclearList[60,10]: truncated entry");
            }
            ev.missiles.push_back(NuclearMissileEntry{
                row.raceCode, row.missileIndex, {row.pos[0], row.pos[1], row.pos[2]}});
        }
        return ev;
    }

    default:
        return core::MakeError(std::format("Nuclear: unsupported subType {}", subType));
    }
}

std::vector<std::uint8_t> EncodeDynamicPortalUseRequest(std::uint32_t portalSerial, std::uint8_t destIndex)
{
    return PackStructBytes(wire::DyPortalUseReqClzo{portalSerial, destIndex});
}

core::Result<WorldObjectNoticeEvent> DecodeWorldObjectNoticePacket(std::uint8_t type, std::uint8_t subType,
                                                                   std::span<const std::uint8_t> payload)
{
    const bool valid =
        (type == wire::kTypeDynamicPortal &&
         (subType == wire::kSubDyPortalCreateZocl || subType == wire::kSubDyPortalDestroyZocl ||
          subType == wire::kSubDyPortalFixPosZocl || subType == wire::kSubDyPortalOutportListZocl)) ||
        (type == wire::kTypeHolyGem &&
         (subType == wire::kSubHolyGemCreateZocl || subType == wire::kSubHolyGemDestroyZocl ||
          subType == wire::kSubHolyGemFixPosZocl)) ||
        (type == wire::kTypeHolyGuardian &&
         (subType == wire::kSubHolyGuardianCreateZocl || subType == wire::kSubHolyGuardianDestroyZocl ||
          subType == wire::kSubHolyGuardianFixPosZocl || subType == wire::kSubHolyGuardianAttackZocl));
    if (!valid)
    {
        return core::MakeError(std::format("WorldObjectNotice: unsupported [{},{}]", type, subType));
    }
    return WorldObjectNoticeEvent{type, subType, payload.size()};
}

core::Result<TransportShipEvent> DecodeTransportShipPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    TransportShipEvent ev{};
    switch (subType)
    {
    case wire::kSubShipScheduleZocl:
    {
        const auto w = ReadExactStruct<wire::TransportShipStateZocl>(payload, "TransportShipState[33,1]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = TransportShipEvent::Action::ScheduleNotify;
        ev.dockedOrActive = (w.Value().stateFlag == 0u);
        ev.boardFlag = w.Value().boardFlag;
        ev.route = w.Value().route;
        ev.remainSec = w.Value().remainSec;
        return ev;
    }

    case wire::kSubShipDepartWarnZocl:
    {
        ev.action = TransportShipEvent::Action::DepartWarning;
        ev.errCode = payload.empty() ? 0u : payload[0];
        return ev;
    }

    case wire::kSubShipTicketResZocl:
    {
        const auto b = ReadSingleByte(payload, "TransportShipTicketRes[33,3]");
        if (!b)
        {
            return b.GetError();
        }
        ev.action = TransportShipEvent::Action::TicketResult;
        ev.errCode = b.Value();
        return ev;
    }

    case wire::kSubShipTicketDurZocl:
    {
        ev.action = TransportShipEvent::Action::TicketDurability;
        if (payload.size() >= sizeof(wire::TransportShipTicketDurZocl))
        {
            const auto w = ReadExactStruct<wire::TransportShipTicketDurZocl>(payload, "TransportShipTicketDur[33,4]");
            if (!w)
            {
                return w.GetError();
            }
            ev.dur0 = w.Value().dur0;
            ev.dur1 = w.Value().dur1;
        }
        return ev;
    }

    default:
        return core::MakeError(std::format("TransportShip: unsupported subType {}", subType));
    }
}

core::Result<std::vector<std::uint8_t>> EncodeBossSmsRequest(std::string_view message)
{
    if (message.empty() || message.size() > 48u)
    {
        return core::MakeError(std::format("BossSmsRequest: invalid length {} (1..48)", message.size()));
    }
    std::vector<std::uint8_t> out(2u + message.size(), 0);
    out[0] = static_cast<std::uint8_t>(message.size());
    std::memcpy(out.data() + 1, message.data(), message.size());
    return out;
}

core::Result<BossSmsEvent> DecodeBossSmsPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    BossSmsEvent ev{};
    switch (subType)
    {
    case wire::kSubBossSmsNoticeZocl:
    {
        ev.action = BossSmsEvent::Action::StatusNotice;
        ev.errCode = payload.empty() ? 0u : payload[0];
        return ev;
    }

    case wire::kSubBossSmsSendRes:
    case wire::kSubBossSmsBroadcastRes:
    {
        const auto b = ReadSingleByte(payload, "BossSmsStatus");
        if (!b)
        {
            return b.GetError();
        }
        ev.action = (subType == wire::kSubBossSmsSendRes) ? BossSmsEvent::Action::SendResult
                                                          : BossSmsEvent::Action::BroadcastResult;
        ev.errCode = b.Value();
        return ev;
    }

    case wire::kSubBossSmsBroadcastZocl:
    {
        if (payload.empty())
        {
            return core::MakeError("BossSmsBroadcast[52,5]: empty payload");
        }
        ev.action = BossSmsEvent::Action::BroadcastMessage;
        ev.errCode = payload[0];
        if (ev.errCode == 0u)
        {
            if (payload.size() < 5u)
            {
                return core::MakeError("BossSmsBroadcast[52,5]: truncated broadcast payload");
            }
            std::memcpy(&ev.param, payload.data() + 1, sizeof(ev.param));
            if (payload.size() > 5u)
            {
                ev.message =
                    ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + 5), payload.size() - 5u);
            }
        }
        return ev;
    }

    default:
        return core::MakeError(std::format("BossSms: unsupported subType {}", subType));
    }
}

} // namespace synaptix::net
