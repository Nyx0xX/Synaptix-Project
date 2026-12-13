#include "net/codecs/CodecsWave4GuildWorld.h"

#include "core/ByteReader.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
constexpr std::uint8_t kMaxGuildMoneyHistory = 100;
constexpr std::uint8_t kMaxGuildOnlineMembers = 255;
constexpr std::uint8_t kMaxGuildRosterSlots = 100;
constexpr std::uint8_t kMaxGuildRosterMembers = 100;
constexpr std::uint8_t kMaxGuildElectionCandidates = 6;
constexpr std::uint8_t kMaxGuildElectionStatusEntries = 5;

GuildBattleRankEntry ConvertRankEntry(const wire::GuildBattleRankEntryWire& w)
{
    GuildBattleRankEntry out{};
    out.rank = w.rank;
    out.grade = w.grade;
    out.guildName = ReadTrimmedFixedString(w.guildName, sizeof(w.guildName));
    out.win = w.win;
    out.lose = w.lose;
    out.draw = w.draw;
    out.points = w.points;
    return out;
}

GuildBattleScheduleEntry ConvertSchedEntry(const wire::GuildBattleSchedEntryWire& w)
{
    GuildBattleScheduleEntry out{};
    out.guildA = ReadTrimmedFixedString(w.guildA, sizeof(w.guildA));
    out.sideFlag = w.sideFlag;
    out.guildB = ReadTrimmedFixedString(w.guildB, sizeof(w.guildB));
    std::memcpy(out.meta.data(), w.meta, sizeof(w.meta));
    return out;
}

core::Result<GuildWave4Event> DecodeGuildMoneyIoHistory(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    wire::GuildMoneyIoHistoryHeaderZocl hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("GuildMoneyIoHistory[27,41]: truncated header ({} bytes)", payload.size()));
    }
    if (hdr.count > kMaxGuildMoneyHistory)
    {
        return core::MakeError(
            std::format("GuildMoneyIoHistory[27,41]: count {} exceeds {}", hdr.count, kMaxGuildMoneyHistory));
    }
    const std::size_t minNeed =
        static_cast<std::size_t>(hdr.count) * (1u + sizeof(wire::GuildMoneyIoHistoryTailWire));
    if (reader.Remaining() < minNeed)
    {
        return core::MakeError(
            std::format("GuildMoneyIoHistory[27,41]: truncated entries ({} < {} bytes)", reader.Remaining(), minNeed));
    }

    GuildWave4Event ev{};
    ev.action = GuildWave4Event::Action::MoneyIoHistory;
    ev.subType = wire::kSubGuildMoneyIoHistoryZocl;
    ev.moneyHistory.reserve(hdr.count);
    for (std::uint8_t i = 0; i < hdr.count; ++i)
    {
        auto actorName = ReadLengthPrefixedString(reader, 32u, "GuildMoneyIoHistory[27,41].name");
        if (!actorName)
        {
            return actorName.GetError();
        }
        wire::GuildMoneyIoHistoryTailWire tail{};
        if (!reader.Read(tail))
        {
            return core::MakeError("GuildMoneyIoHistory[27,41]: truncated entry tail");
        }
        ev.moneyHistory.push_back(GuildMoneyIoHistoryEntry{
            std::move(actorName).TakeValue(),
            tail.deltaDalant,
            tail.deltaGold,
            tail.balDalant,
            tail.balGold,
            tail.timestamp,
        });
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildOnlineList(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    wire::GuildOnlineListHeaderZocl hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("GuildOnlineList[27,43]: truncated header ({} bytes)", payload.size()));
    }
    if (hdr.count > kMaxGuildOnlineMembers)
    {
        return core::MakeError(
            std::format("GuildOnlineList[27,43]: count {} exceeds {}", hdr.count, kMaxGuildOnlineMembers));
    }
    const std::size_t need = static_cast<std::size_t>(hdr.count) * sizeof(wire::GuildOnlineMemberWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("GuildOnlineList[27,43]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }

    GuildWave4Event ev{};
    ev.action = GuildWave4Event::Action::OnlineMemberList;
    ev.subType = wire::kSubGuildOnlineListZocl;
    ev.onlineMembers.reserve(hdr.count);
    for (std::uint8_t i = 0; i < hdr.count; ++i)
    {
        wire::GuildOnlineMemberWire m{};
        if (!reader.Read(m))
        {
            return core::MakeError("GuildOnlineList[27,43]: truncated member entry");
        }
        ev.onlineMembers.push_back(GuildOnlineMemberEntry{m.serial, m.mapIdx, m.classIdx});
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildBattleRoster(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    wire::GuildCommitteeHeaderZocl hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("GuildBattleRoster[27,49]: truncated header ({} bytes)", payload.size()));
    }
    if (hdr.slotCnt > kMaxGuildRosterSlots)
    {
        return core::MakeError(
            std::format("GuildBattleRoster[27,49]: slotCnt {} exceeds {}", hdr.slotCnt, kMaxGuildRosterSlots));
    }
    if (hdr.memberCnt > kMaxGuildRosterMembers)
    {
        return core::MakeError(
            std::format("GuildBattleRoster[27,49]: memberCnt {} exceeds {}", hdr.memberCnt, kMaxGuildRosterMembers));
    }
    const std::size_t need = static_cast<std::size_t>(hdr.memberCnt) * sizeof(wire::GuildCommitteeMemberZocl);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("GuildBattleRoster[27,49]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }

    GuildWave4Event ev{};
    ev.action = GuildWave4Event::Action::BattleRoster;
    ev.subType = wire::kSubGuildCommitteeZocl;
    ev.sideOrTab = hdr.committeeIdx;
    ev.errOrState = hdr.subState;
    ev.guildSerial = hdr.leaderSerial;
    ev.scoreA = hdr.money;
    ev.rosterSlotStates.assign(hdr.slotStates, hdr.slotStates + hdr.slotCnt);
    ev.battleRoster.reserve(hdr.memberCnt);
    for (std::uint8_t i = 0; i < hdr.memberCnt; ++i)
    {
        wire::GuildCommitteeMemberZocl m{};
        if (!reader.Read(m))
        {
            return core::MakeError("GuildBattleRoster[27,49]: truncated member entry");
        }
        ev.battleRoster.push_back(GuildBattleRosterMember{
            ReadTrimmedFixedString(m.name, sizeof(m.name)),
            m.grade,
            m.state,
            m.value,
        });
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildBattleRankBoard(std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::GuildBattleRankBoardZocl>(payload, "GuildBattleRankBoard[27,52]");
    if (!wRes)
    {
        return wRes.GetError();
    }
    const auto& w = wRes.Value();
    if (w.count > 10u)
    {
        return core::MakeError(std::format("GuildBattleRankBoard[27,52]: count {} exceeds 10", w.count));
    }

    GuildWave4Event ev{};
    ev.action = GuildWave4Event::Action::BattleRankBoard;
    ev.subType = wire::kSubGuildBattleRankBoardZocl;
    ev.version = w.version;
    ev.sideOrTab = w.tab;
    ev.page = w.page;
    ev.maxPage = w.maxPage;
    ev.hasSelf = (w.hasSelf != 0u);
    ev.rankEntries.reserve(w.count);
    for (std::uint8_t i = 0; i < w.count; ++i)
    {
        ev.rankEntries.push_back(ConvertRankEntry(w.entries[i]));
    }
    if (ev.hasSelf)
    {
        ev.selfRankEntry = ConvertRankEntry(w.selfEntry);
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildBattleScheduleBoard(std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::GuildBattleSchedBoardZocl>(payload, "GuildBattleSchedBoard[27,61]");
    if (!wRes)
    {
        return wRes.GetError();
    }
    const auto& w = wRes.Value();
    if (w.count > 4u)
    {
        return core::MakeError(std::format("GuildBattleSchedBoard[27,61]: count {} exceeds 4", w.count));
    }

    GuildWave4Event ev{};
    ev.action = GuildWave4Event::Action::BattleScheduleBoard;
    ev.subType = wire::kSubGuildBattleSchedBoardZocl;
    ev.version = w.version;
    ev.params[0] = w.param4;
    ev.params[1] = w.param5;
    ev.sideOrTab = w.tab;
    ev.page = w.page;
    ev.maxPage = w.maxPage;
    ev.hasSelf = (w.hasSelf != 0u);
    ev.scheduleEntries.reserve(w.count);
    for (std::uint8_t i = 0; i < w.count; ++i)
    {
        ev.scheduleEntries.push_back(ConvertSchedEntry(w.entries[i]));
    }
    if (ev.hasSelf)
    {
        ev.selfScheduleEntry = ConvertSchedEntry(w.selfEntry);
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildBattleStartOrRejoin(std::uint8_t subType,
                                                              std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::GuildBattleStartZocl>(payload, "GuildBattleStart[27,68/84]");
    if (!wRes)
    {
        return wRes.GetError();
    }
    const auto& w = wRes.Value();
    GuildWave4Event ev{};
    ev.action = (subType == wire::kSubGuildBattleStartZocl) ? GuildWave4Event::Action::BattleStart
                                                            : GuildWave4Event::Action::BattleRejoin;
    ev.subType = subType;
    ev.sideOrTab = w.side;
    ev.scoreA = w.scoreA;
    ev.scoreB = w.scoreB;
    ev.killA = w.killA;
    ev.killB = w.killB;
    std::memcpy(ev.time.data(), w.time, sizeof(w.time));
    ev.goalA = w.goalA;
    ev.goalB = w.goalB;
    std::memcpy(ev.subGoals.data(), w.subGoals, sizeof(w.subGoals));
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildElectionList(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    wire::GuildElectionListHeaderZocl hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("GuildElectionList[27,{}]: truncated header", subType));
    }
    if (hdr.count > kMaxGuildElectionCandidates)
    {
        return core::MakeError(std::format("GuildElectionList[27,{}]: count {} exceeds {}", subType, hdr.count,
                                           kMaxGuildElectionCandidates));
    }
    const std::size_t need = static_cast<std::size_t>(hdr.count) * sizeof(wire::GuildElectionListEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(std::format("GuildElectionList[27,{}]: truncated entries ({} < {} bytes)", subType,
                                           reader.Remaining(), need));
    }

    GuildWave4Event ev{};
    ev.action = (subType == wire::kSubGuildElectionListAZocl) ? GuildWave4Event::Action::ElectionListA
                                                                  : GuildWave4Event::Action::ElectionListB;
    ev.subType = subType;
    ev.electionCandidates.reserve(hdr.count);
    for (std::uint8_t i = 0; i < hdr.count; ++i)
    {
        wire::GuildElectionListEntryWire entry{};
        if (!reader.Read(entry))
        {
            return core::MakeError(std::format("GuildElectionList[27,{}]: truncated entry {}", subType, i));
        }
        ev.electionCandidates.push_back(GuildElectionCandidateEntry{
            entry.guildSerial,
            entry.param,
            ReadTrimmedFixedString(entry.guildName, sizeof(entry.guildName)),
            ReadTrimmedFixedString(entry.masterName, sizeof(entry.masterName)),
            entry.rankOrFlag,
        });
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildElectionStatus(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    wire::GuildElectionStatusHeaderZocl hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(std::format("GuildElectionStatus[27,116]: truncated header ({} bytes)", payload.size()));
    }
    if (hdr.count > kMaxGuildElectionStatusEntries)
    {
        return core::MakeError(std::format("GuildElectionStatus[27,116]: count {} exceeds {}", hdr.count,
                                           kMaxGuildElectionStatusEntries));
    }
    const std::size_t need = static_cast<std::size_t>(hdr.count) * sizeof(wire::GuildElectionStatusEntryWire);
    if (reader.Remaining() < need)
    {
        return core::MakeError(
            std::format("GuildElectionStatus[27,116]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
    }

    GuildWave4Event ev{};
    ev.action = GuildWave4Event::Action::ElectionStatus;
    ev.subType = wire::kSubGuildElectionStatusZocl;
    ev.errOrState = hdr.state0;
    ev.sideOrTab = hdr.state1;
    ev.electionStatusEntries.reserve(hdr.count);
    for (std::uint8_t i = 0; i < hdr.count; ++i)
    {
        wire::GuildElectionStatusEntryWire entry{};
        if (!reader.Read(entry))
        {
            return core::MakeError("GuildElectionStatus[27,116]: truncated entry");
        }
        ev.electionStatusEntries.push_back(GuildElectionStatusEntry{
            entry.rankOrIdx,
            ReadTrimmedFixedString(entry.nameA, sizeof(entry.nameA)),
            ReadTrimmedFixedString(entry.nameB, sizeof(entry.nameB)),
        });
    }
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildByteAction(std::uint8_t subType, GuildWave4Event::Action action,
                                                    std::span<const std::uint8_t> payload)
{
    const auto bRes = ReadSingleByte(payload, "GuildByte[27]");
    if (!bRes)
    {
        return bRes.GetError();
    }
    GuildWave4Event ev{};
    ev.action = action;
    ev.subType = subType;
    ev.errOrState = bRes.Value();
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildErrNameAction(std::uint8_t subType, GuildWave4Event::Action action,
                                                       std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::GuildBattleErrNameZocl>(payload, "GuildErrName[27]");
    if (!wRes)
    {
        return wRes.GetError();
    }
    GuildWave4Event ev{};
    ev.action = action;
    ev.subType = subType;
    ev.errOrState = wRes.Value().errCode;
    ev.primaryName = ReadTrimmedFixedString(wRes.Value().guildName, sizeof(wRes.Value().guildName));
    return ev;
}

core::Result<GuildWave4Event> DecodeGuildTwoNamesAction(std::uint8_t subType, GuildWave4Event::Action action,
                                                        std::span<const std::uint8_t> payload)
{
    const auto wRes = ReadExactStruct<wire::GuildBattleResultNamesZocl>(payload, "GuildTwoNames[27]");
    if (!wRes)
    {
        return wRes.GetError();
    }
    GuildWave4Event ev{};
    ev.action = action;
    ev.subType = subType;
    ev.primaryName = ReadTrimmedFixedString(wRes.Value().guildA, sizeof(wRes.Value().guildA));
    ev.secondaryName = ReadTrimmedFixedString(wRes.Value().guildB, sizeof(wRes.Value().guildB));
    return ev;
}
} // namespace

// ---------------------------------------------------------------------------
// Guild [27, 41..126] Encoders
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> EncodeGuildBattleInfoRequest(std::uint8_t mode, std::uint32_t param)
{
    return SerializeStruct(wire::GuildBattleInfoReqClzo{mode, param});
}

std::vector<std::uint8_t> EncodeGuildBattleChallengeRequest(std::uint32_t targetGuildSerial, std::uint8_t mapIdx,
                                                            std::uint8_t option)
{
    return SerializeStruct(wire::GuildBattleChallengeReqClzo{targetGuildSerial, mapIdx, option});
}

std::vector<std::uint8_t> EncodeGuildBattleCancelRequest(std::uint8_t pad)
{
    return SerializeStruct(wire::GuildBattleCancelReqClzo{pad});
}

std::vector<std::uint8_t> EncodeGuildBattleReplyRequest(std::uint32_t challengerGuildSerial, std::uint8_t accept,
                                                        std::uint8_t option)
{
    return SerializeStruct(wire::GuildBattleReplyReqClzo{challengerGuildSerial, accept, option});
}

std::vector<std::uint8_t> EncodeGuildBattleReadyRequest(std::uint8_t pad)
{
    return SerializeStruct(wire::GuildBattleReadyReqClzo{pad});
}

std::vector<std::uint8_t> EncodeGuildBattleActionRequest(std::uint32_t targetOrGoalId)
{
    return SerializeStruct(wire::GuildBattleActionReqClzo{targetOrGoalId});
}

std::vector<std::uint8_t> EncodeGuildBattleScoreGoalRequest(std::uint16_t goalIdx, std::uint32_t param)
{
    return SerializeStruct(wire::GuildBattleScoreGoalReqClzo{goalIdx, param});
}

std::vector<std::uint8_t> EncodeGuildRoomRentRequest(std::uint32_t roomId, std::uint8_t roomType)
{
    return SerializeStruct(wire::GuildRoomRentReqClzo{roomId, roomType});
}

std::vector<std::uint8_t> EncodeGuildRoomEnterRequest(std::uint32_t roomId)
{
    return SerializeStruct(wire::GuildRoomEnterReqClzo{roomId});
}

core::Result<std::vector<std::uint8_t>> EncodeGuildElectionSlateRequest(
    std::span<const GuildElectionSlateEntry> entries)
{
    if (entries.size() > 5u)
    {
        return core::MakeError(
            std::format("GuildElectionSlateRequest[27,113]: count {} exceeds max 5", entries.size()));
    }
    wire::GuildElectionSlateReqClzo w{};
    w.count = static_cast<std::uint8_t>(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        const auto copyRes =
            CopyFixedField(w.entries[i].name, entries[i].name, "GuildElectionSlateRequest.name", false);
        if (!copyRes)
        {
            return copyRes.GetError();
        }
        w.entries[i].rank = entries[i].rank;
    }
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeGuildElectionQueryRequest(std::uint8_t page)
{
    return SerializeStruct(wire::GuildElectionQueryReqClzo{page});
}

std::vector<std::uint8_t> EncodeGuildManageCommandRequest(std::uint8_t opCode,
                                                          const std::array<std::uint32_t, 4>& params)
{
    wire::GuildManageCommandReqClzo w{};
    w.opCode = opCode;
    std::memcpy(w.params, params.data(), sizeof(w.params));
    return SerializeStruct(w);
}

// ---------------------------------------------------------------------------
// Guild [27, 41..126] Decoder
// ---------------------------------------------------------------------------

core::Result<GuildWave4Event> DecodeGuildWave4Packet(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    GuildWave4Event ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubGuildMoneyIoHistoryZocl:
        return DecodeGuildMoneyIoHistory(payload);

    case wire::kSubGuildDissolvedZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "GuildDissolved[27,42]");
        if (!sRes)
        {
            return sRes.GetError();
        }
        ev.action = GuildWave4Event::Action::Dissolved;
        ev.guildSerial = sRes.Value();
        return ev;
    }

    case wire::kSubGuildOnlineListZocl:
        return DecodeGuildOnlineList(payload);

    case wire::kSubGuildMemberLoginZocl:
    case wire::kSubGuildMemberMapChangeZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildOnlineMemberWire>(payload, "GuildMemberState[27,44/46]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubGuildMemberLoginZocl) ? GuildWave4Event::Action::MemberLogin
                                                                : GuildWave4Event::Action::MemberMapChange;
        ev.actorSerial = wRes.Value().serial;
        ev.mapIndex = wRes.Value().mapIdx;
        ev.gradeOrFlag = wRes.Value().classIdx;
        return ev;
    }

    case wire::kSubGuildMemberLogoutZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "GuildMemberLogout[27,45]");
        if (!sRes)
        {
            return sRes.GetError();
        }
        ev.action = GuildWave4Event::Action::MemberLogout;
        ev.actorSerial = sRes.Value();
        return ev;
    }

    case wire::kSubGuildBattleStub48Zocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::BattleStub48;
        return ev;

    case wire::kSubGuildCommitteeZocl:
        return DecodeGuildBattleRoster(payload);

    case wire::kSubGuildBattleRankCacheZocl:
    case wire::kSubGuildBattleSchedCacheZocl:
    {
        const auto vRes = ReadExactStruct<std::uint32_t>(payload, "GuildBattleVersion[27,51/59]");
        if (!vRes)
        {
            return vRes.GetError();
        }
        ev.action = (subType == wire::kSubGuildBattleRankCacheZocl)
                      ? GuildWave4Event::Action::BattleRankCacheHit
                      : GuildWave4Event::Action::BattleScheduleCacheHit;
        ev.version = vRes.Value();
        return ev;
    }

    case wire::kSubGuildBattleRankBoardZocl:
        return DecodeGuildBattleRankBoard(payload);

    case wire::kSubGuildBattleChallengeAckZocl:
        return DecodeGuildErrNameAction(subType, GuildWave4Event::Action::BattleChallengeAck, payload);

    case wire::kSubGuildBattleReplyResultZocl:
        return DecodeGuildErrNameAction(subType, GuildWave4Event::Action::BattleReplyResult, payload);

    case wire::kSubGuildBattleChallengeAskZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleAskZocl>(payload, "GuildBattleChallengeAsk[27,55]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleChallengeAsk;
        ev.primaryName = ReadTrimmedFixedString(wRes.Value().guildName, sizeof(wRes.Value().guildName));
        return ev;
    }

    case wire::kSubGuildBattleCancelResZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::BattleCancelResult, payload);

    case wire::kSubGuildBattleSchedEmptyZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleSchedEmptyZocl>(payload, "GuildBattleSchedEmpty[27,60]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleScheduleEmpty;
        ev.params[0] = wRes.Value().param0;
        ev.params[1] = wRes.Value().param1;
        ev.sideOrTab = wRes.Value().tab;
        return ev;
    }

    case wire::kSubGuildBattleSchedBoardZocl:
        return DecodeGuildBattleScheduleBoard(payload);

    case wire::kSubGuildBattleReadyNoticeZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::BattleReadyNotice, payload);

    case wire::kSubGuildBattleScoreboardZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleScoreboardZocl>(payload, "GuildBattleScoreboard[27,64]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = GuildWave4Event::Action::BattleScoreboard;
        ev.primaryName = ReadTrimmedFixedString(w.guildA, sizeof(w.guildA));
        ev.secondaryName = ReadTrimmedFixedString(w.guildB, sizeof(w.guildB));
        ev.scoreA = w.scoreA;
        ev.scoreB = w.scoreB;
        ev.killA = w.killA;
        ev.killB = w.killB;
        std::memcpy(ev.time.data(), w.time, sizeof(w.time));
        return ev;
    }

    case wire::kSubGuildBattleStateByteZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::BattleStateByte, payload);

    case wire::kSubGuildBattlePlayerStateZocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::BattlePlayerState;
        return ev;

    case wire::kSubGuildBattleStub67Zocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::BattleStub67;
        return ev;

    case wire::kSubGuildBattleStartZocl:
    case wire::kSubGuildBattleRejoinZocl:
        return DecodeGuildBattleStartOrRejoin(subType, payload);

    case wire::kSubGuildBattleGateVfxZocl:
    {
        const auto gRes = ReadExactStruct<std::uint32_t>(payload, "GuildBattleGateVfx[27,69]");
        if (!gRes)
        {
            return gRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleGateVfx;
        ev.goalA = gRes.Value();
        return ev;
    }

    case wire::kSubGuildBattleGoalCaptureZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleGoalCaptureZocl>(payload, "GuildBattleGoalCapture[27,72]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = GuildWave4Event::Action::BattleGoalCapture;
        ev.errOrState = w.errCode;
        ev.primaryName = ReadTrimmedFixedString(w.guildName, sizeof(w.guildName));
        ev.secondaryName = ReadTrimmedFixedString(w.playerName, sizeof(w.playerName));
        ev.goalA = w.goalSerial;
        ev.gradeOrFlag = w.stateFlag;
        return ev;
    }

    case wire::kSubGuildBattleGoalScoreZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleGoalScoreZocl>(payload, "GuildBattleGoalScore[27,74]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = GuildWave4Event::Action::BattleGoalScore;
        ev.errOrState = w.errCode;
        ev.primaryName = ReadTrimmedFixedString(w.guildName, sizeof(w.guildName));
        ev.actorSerial = w.playerSerial;
        ev.secondaryName = ReadTrimmedFixedString(w.playerName, sizeof(w.playerName));
        ev.scoreA = w.scoreA;
        ev.scoreB = w.scoreB;
        ev.killA = w.killA;
        ev.killB = w.killB;
        std::memcpy(ev.time.data(), w.time, sizeof(w.time));
        return ev;
    }

    case wire::kSubGuildBattleScoreTickZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleScoreTickZocl>(payload, "GuildBattleScoreTick[27,75]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleScoreTick;
        ev.scoreA = wRes.Value().scoreA;
        ev.scoreB = wRes.Value().scoreB;
        std::memcpy(ev.time.data(), wRes.Value().time, sizeof(wRes.Value().time));
        return ev;
    }

    case wire::kSubGuildBattleWinZocl:
        return DecodeGuildTwoNamesAction(subType, GuildWave4Event::Action::BattleWin, payload);

    case wire::kSubGuildBattleLoseZocl:
        return DecodeGuildTwoNamesAction(subType, GuildWave4Event::Action::BattleLose, payload);

    case wire::kSubGuildBattleDrawZocl:
        return DecodeGuildTwoNamesAction(subType, GuildWave4Event::Action::BattleDraw, payload);

    case wire::kSubGuildBattleRewardZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleRewardZocl>(payload, "GuildBattleReward[27,79]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleReward;
        ev.sideOrTab = wRes.Value().winSide;
        ev.reward = wRes.Value().reward;
        return ev;
    }

    case wire::kSubGuildBattleAllyIconAddZocl:
    case wire::kSubGuildBattlePlayerIconAddZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleMinimapIconZocl>(payload, "GuildBattleIconAdd[27,80/82]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubGuildBattleAllyIconAddZocl) ? GuildWave4Event::Action::BattleAllyIconAdd
                                                                      : GuildWave4Event::Action::BattlePlayerIconAdd;
        ev.iconX = wRes.Value().x;
        ev.iconZ = wRes.Value().z;
        ev.sideOrTab = wRes.Value().side;
        ev.actorSerial = wRes.Value().serial;
        return ev;
    }

    case wire::kSubGuildBattleAllyIconDelZocl:
    case wire::kSubGuildBattlePlayerIconDelZocl:
    {
        const auto sRes = ReadExactStruct<std::uint32_t>(payload, "GuildBattleIconDel[27,81/83]");
        if (!sRes)
        {
            return sRes.GetError();
        }
        ev.action = (subType == wire::kSubGuildBattleAllyIconDelZocl)
                      ? GuildWave4Event::Action::BattleAllyIconRemove
                      : GuildWave4Event::Action::BattlePlayerIconRemove;
        ev.actorSerial = sRes.Value();
        return ev;
    }

    case wire::kSubGuildBattleWarn60sZocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::BattleWarn60s;
        return ev;

    case wire::kSubGuildBattleEffectZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleEffectZocl>(payload, "GuildBattleEffect[27,86]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleEffect;
        ev.actorSerial = wRes.Value().serial;
        return ev;
    }

    case wire::kSubGuildBattleClearSideZocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::BattleClearSide;
        return ev;

    case wire::kSubGuildBattleGlobalBroadcastAZocl:
    case wire::kSubGuildBattleGlobalBroadcastBZocl:
    {
        const auto wRes =
            ReadExactStruct<wire::GuildBattleGlobalBroadcastZocl>(payload, "GuildBattleGlobalBroadcast[27,88/89]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubGuildBattleGlobalBroadcastAZocl)
                      ? GuildWave4Event::Action::BattleGlobalBroadcastA
                      : GuildWave4Event::Action::BattleGlobalBroadcastB;
        ev.errOrState = wRes.Value().code;
        ev.primaryName = ReadTrimmedFixedString(wRes.Value().guild1, sizeof(wRes.Value().guild1));
        ev.secondaryName = ReadTrimmedFixedString(wRes.Value().guild2, sizeof(wRes.Value().guild2));
        return ev;
    }

    case wire::kSubGuildBattleCacheResetZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildBattleCacheResetZocl>(payload, "GuildBattleCacheReset[27,90]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::BattleCacheReset;
        ev.errOrState = wRes.Value().mode;
        ev.version = wRes.Value().version;
        return ev;
    }

    case wire::kSubGuildBattleEndPostZocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::BattleEndPost;
        return ev;

    case wire::kSubGuildNoticeAZocl:
    case wire::kSubGuildNoticeBZocl:
    {
        ev.action = (subType == wire::kSubGuildNoticeAZocl) ? GuildWave4Event::Action::GovernanceNoticeA
                                                            : GuildWave4Event::Action::GovernanceNoticeB;
        if (!payload.empty())
        {
            ev.primaryName = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data()),
                                                    (std::min<std::size_t>)(payload.size(), 64u));
        }
        return ev;
    }

    case wire::kSubGuildRoomFlagZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildRoomFlagZocl>(payload, "GuildRoomFlag[27,100]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::RoomFlag;
        ev.guildSerial = wRes.Value().guildSerial;
        ev.gradeOrFlag = wRes.Value().flag;
        return ev;
    }

    case wire::kSubGuildRoomRentResZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildRoomRentResZocl>(payload, "GuildRoomRentRes[27,103]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::RoomRentResult;
        ev.errOrState = wRes.Value().result;
        ev.gradeOrFlag = wRes.Value().state;
        return ev;
    }

    case wire::kSubGuildRoomEnterResZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildRoomEnterResZocl>(payload, "GuildRoomEnterRes[27,105]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::RoomEnterResult;
        ev.errOrState = wRes.Value().result;
        ev.mapIndex = wRes.Value().mapIdx;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        ev.remainSec = wRes.Value().remainSec;
        return ev;
    }

    case wire::kSubGuildRoomExitResZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildRoomExitResZocl>(payload, "GuildRoomExitRes[27,107]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::RoomExitResult;
        ev.errOrState = wRes.Value().result;
        ev.mapIndex = wRes.Value().mapIdx;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }

    case wire::kSubGuildRoomStateZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::RoomState, payload);

    case wire::kSubGuildElectionListAZocl:
    case wire::kSubGuildElectionListBZocl:
        return DecodeGuildElectionList(subType, payload);

    case wire::kSubGuildElectionSlateResZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::ElectionSlateResult, payload);

    case wire::kSubGuildElectionStatusZocl:
        return DecodeGuildElectionStatus(payload);

    case wire::kSubGuildElectionVoteResZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::ElectionVoteResult, payload);

    case wire::kSubGuildElectionTimerZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildElectionTimerZocl>(payload, "GuildElectionTimer[27,120]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::ElectionTimer;
        ev.errOrState = wRes.Value().mode;
        ev.params = {wRes.Value().param2, wRes.Value().param3, wRes.Value().param4, wRes.Value().param5};
        return ev;
    }

    case wire::kSubGuildDisbandNotifyZocl:
        (void)payload;
        ev.action = GuildWave4Event::Action::DisbandNotify;
        return ev;

    case wire::kSubGuildMemberGradeZocl:
    {
        const auto wRes = ReadExactStruct<wire::GuildMemberGradeZocl>(payload, "GuildMemberGrade[27,122]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = GuildWave4Event::Action::MemberGradeUpdate;
        ev.gradeOrFlag = wRes.Value().grade;
        ev.actorSerial = wRes.Value().playerSerial;
        return ev;
    }

    case wire::kSubGuildManageCommandResZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::ManageCommandResult, payload);

    case wire::kSubGuildAllianceVoteResZocl:
        return DecodeGuildErrNameAction(subType, GuildWave4Event::Action::AllianceVoteResult, payload);

    case wire::kSubGuildGovernanceFlagZocl:
        return DecodeGuildByteAction(subType, GuildWave4Event::Action::GovernanceFlag, payload);

    default:
        return core::MakeError(std::format("GuildWave4[27,{}]: unsupported subtype", subType));
    }
}
} // namespace synaptix::net
