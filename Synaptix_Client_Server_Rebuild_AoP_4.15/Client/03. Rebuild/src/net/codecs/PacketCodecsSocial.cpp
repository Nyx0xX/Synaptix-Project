#include "net/codecs/CodecsSocial.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
#pragma pack(push, 1)
struct ChatTextRequestWire
{
    std::uint8_t size{};
    char chatData[256]{};
};
static_assert(sizeof(ChatTextRequestWire) == 257);
#pragma pack(pop)
} // namespace

core::Result<ChatMessageEvent> DecodeChatReceipt(std::span<const std::uint8_t> payload)
{
    constexpr std::size_t kHeaderBytes = offsetof(wire::ChatMessageReceiptUdp, chatData);
    if (payload.size() < kHeaderBytes)
    {
        return core::MakeError(
            std::format("ChatReceipt: truncated header ({} < {} bytes)", payload.size(), kHeaderBytes));
    }
    core::ByteReader reader(payload);
    ChatMessageEvent ev;
    std::uint8_t filtering = 0;
    std::uint8_t pvpGrade = 0;
    std::uint8_t size = 0;
    char senderBuf[17]{};
    if (!reader.Read(ev.messageType) || !reader.Read(ev.senderSerial) ||
        !reader.Read(senderBuf) || !reader.Read(ev.raceCode) || !reader.Read(filtering) ||
        !reader.Read(pvpGrade) || !reader.Read(size))
    {
        return core::MakeError("ChatReceipt: header read failed");
    }
    if (reader.Remaining() < size)
    {
        return core::MakeError(
            std::format("ChatReceipt: declared size {} exceeds remaining {} bytes", size, reader.Remaining()));
    }
    ev.senderName = ReadTrimmedFixedString(senderBuf, sizeof(senderBuf));
    const std::span<const std::uint8_t> textBytes = reader.ReadBytes(size);
    const std::string_view rawText(reinterpret_cast<const char*>(textBytes.data()), textBytes.size());
    const std::size_t nulPos = rawText.find('\0');
    ev.text.assign(rawText.substr(0, nulPos));
    return ev;
}

core::Result<std::vector<std::uint8_t>> EncodeChatTextRequest(std::string_view text)
{
    if (text.size() >= sizeof(ChatTextRequestWire::chatData))
    {
        return core::MakeError(
            std::format("ChatTextRequest: text length {} exceeds 255 bytes", text.size()));
    }
    ChatTextRequestWire wireMsg{};
    wireMsg.size = static_cast<std::uint8_t>(text.size() + 1u);
    if (!text.empty())
    {
        std::memcpy(wireMsg.chatData, text.data(), text.size());
    }
    wireMsg.chatData[text.size()] = '\0';
    return SerializeStruct(wireMsg);
}

core::Result<std::vector<std::uint8_t>> EncodeChatCheatRequest(std::string_view command)
{
    return EncodeChatTextRequest(command);
}

core::Result<ChatMessageEvent> DecodeChatGmNoticeInform(std::span<const std::uint8_t> payload)
{
    if (payload.size() < 2)
    {
        return core::MakeError("ChatGmNoticeInform[2,14]: truncated payload");
    }
    ChatMessageEvent ev;
    ev.messageType = 0; // GM/System notice
    ev.senderName = "GM";
    const std::string_view raw(reinterpret_cast<const char*>(payload.data() + 2), payload.size() - 2);
    const std::size_t nulPos = raw.find('\0');
    ev.text.assign(raw.substr(0, nulPos));
    return ev;
}

core::Result<std::vector<std::uint8_t>> EncodeChatWhisperRequest(std::string_view dstName, std::string_view text)
{
    if (dstName.empty() || dstName.size() >= 17)
    {
        return core::MakeError("ChatWhisperRequest: invalid recipient name");
    }
    if (text.size() >= 255)
    {
        return core::MakeError(std::format("ChatWhisperRequest: text length {} exceeds 254 bytes", text.size()));
    }
    std::vector<std::uint8_t> out(18 + text.size() + 1, 0);
    std::memcpy(out.data(), dstName.data(), dstName.size());
    out[17] = static_cast<std::uint8_t>(text.size() + 1u);
    if (!text.empty())
    {
        std::memcpy(out.data() + 18, text.data(), text.size());
    }
    out.back() = '\0';
    return out;
}

core::Result<QuestDownloadEvent> DecodeQuestDownloadResult(std::span<const std::uint8_t> payload)
{
    if (payload.size() < 2)
    {
        return core::MakeError(
            std::format("QuestDownload[3,12]: truncated header ({} bytes)", payload.size()));
    }
    QuestDownloadEvent ev{};
    ev.retCode = payload[0];
    const std::uint8_t count = payload[1];
    const std::size_t avail = payload.size() - 2;
    const std::size_t entryCount = (std::min<std::size_t>)(count, avail / sizeof(wire::QuestEntryZocl));
    ev.quests.reserve(entryCount);
    for (std::size_t i = 0; i < entryCount; ++i)
    {
        wire::QuestEntryZocl w{};
        std::memcpy(&w, payload.data() + 2 + i * sizeof(wire::QuestEntryZocl), sizeof(w));
        ev.quests.push_back(QuestSlotData{w.slotIndex,
                                          w.questType,
                                          w.questIndex,
                                          {w.count[0], w.count[1], w.count[2]},
                                          w.elapsedSec});
    }
    return ev;
}

core::Result<PartyInviteEvent> DecodePartyInviteQuestion(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PartyInviteQuestionZocl>(payload, "PartyInviteQuestion[16,2]");
    if (!w)
    {
        return w.GetError();
    }
    PartyInviteEvent ev{};
    ev.inviterIndex = w.Value().inviterIndex;
    ev.inviterSerial = w.Value().inviterSerial;
    if (payload.size() >= sizeof(wire::PartyInviteQuestionZocl) + 17)
    {
        ev.inviterName = ReadTrimmedFixedString(
            reinterpret_cast<const char*>(payload.data() + sizeof(wire::PartyInviteQuestionZocl)), 17);
    }
    return ev;
}

std::vector<std::uint8_t> EncodePartyJoinAnswerRequest(std::uint16_t inviterIndex, std::uint32_t inviterSerial)
{
    return PackStructBytes(wire::PartyJoinAnswerClzo{inviterIndex, inviterSerial});
}

core::Result<QuestProgressEvent> DecodeQuestStartInform(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::QuestStartInformZocl>(payload, "QuestStartInform[24,1]");
    if (!w)
    {
        return w.GetError();
    }
    const std::uint32_t code =
        (static_cast<std::uint32_t>(w.Value().questType) << 16) | static_cast<std::uint32_t>(w.Value().questIndex);
    return QuestProgressEvent{w.Value().slot, code, 0, false};
}

core::Result<QuestProgressEvent> DecodeQuestCompleteInform(std::span<const std::uint8_t> payload)
{
    if (payload.empty())
    {
        return core::MakeError("QuestCompleteInform[24,5]: empty payload");
    }
    return QuestProgressEvent{payload[0], 0, 0, true};
}

core::Result<QuestProgressEvent> DecodeQuestProgressInform(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::QuestProgressInformZocl>(payload, "QuestProgressInform[24,6]");
    if (!w)
    {
        return w.GetError();
    }
    const std::uint8_t clamped = static_cast<std::uint8_t>((std::min<std::uint16_t>)(w.Value().count, 255u));
    return QuestProgressEvent{w.Value().slot, static_cast<std::uint32_t>(w.Value().actIndex), clamped, false};
}

core::Result<QuestProgressEvent> DecodeQuestFailInform(std::span<const std::uint8_t> payload)
{
    if (payload.size() < 2)
    {
        return core::MakeError(
            std::format("QuestFailInform[24,7]: truncated payload ({} < 2 bytes)", payload.size()));
    }
    return QuestProgressEvent{payload[1], payload[0], 0, false};
}

std::vector<std::uint8_t> EncodeQuestAcceptRequest(std::uint32_t questCode, std::uint32_t npcSerial)
{
    return PackStructBytes(wire::QuestAcceptReqClzo{npcSerial, questCode});
}

std::vector<std::uint8_t> EncodePartyInviteRequest(std::uint16_t dstIndex)
{
    return PackStructBytes(wire::PartyInviteReqClzo{dstIndex});
}

core::Result<PartyMemberEvent> DecodePartyMemberUpdate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PartyMemberUpdateZocl>(payload, "PartyMemberUpdate");
    if (!w)
    {
        return w.GetError();
    }
    return PartyMemberEvent{w.Value().serial,
                            static_cast<float>(w.Value().hpScaled10000) / 10000.0f,
                            static_cast<float>(w.Value().fpScaled10000) / 10000.0f,
                            static_cast<float>(w.Value().spScaled10000) / 10000.0f,
                            w.Value().level,
                            w.Value().mapIndex,
                            static_cast<float>(w.Value().x),
                            static_cast<float>(w.Value().z)};
}

core::Result<std::vector<std::uint8_t>> EncodeGuildEstablishRequest(std::string_view guildName)
{
    if (guildName.empty() || guildName.size() >= 17)
    {
        return core::MakeError("GuildEstablishRequest: invalid guild name length");
    }
    wire::GuildEstablishReqClzo w{};
    std::memcpy(w.guildName, guildName.data(), guildName.size());
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeGuildEmblemRequest(std::uint32_t emblemCode)
{
    return PackStructBytes(wire::GuildEmblemReqClzo{emblemCode, 0});
}

std::vector<std::uint8_t> EncodeBuddyListRequest()
{
    return std::vector<std::uint8_t>{0};
}

core::Result<std::vector<std::uint8_t>> EncodeBuddyAddRequest(std::int16_t dstIndex, std::uint32_t dstSerial,
                                                              std::string_view dstName)
{
    wire::BuddyAddReqClzo w{};
    w.dstIndex = dstIndex;
    w.dstSerial = dstSerial;
    const auto copyRes = CopyFixedField(w.dstName, dstName, "BuddyAddRequest", false);
    if (!copyRes)
    {
        return copyRes.GetError();
    }
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeBuddyAddAnswerRequest(bool accept, std::int16_t reqIndex, std::uint32_t reqSerial)
{
    wire::BuddyAddAnswerReqClzo w{};
    w.accept = accept ? 1u : 0u;
    w.reqIndex = reqIndex;
    w.reqSerial = reqSerial;
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeBuddyDeleteRequest(std::uint32_t buddySerial)
{
    return PackStructBytes(buddySerial);
}

core::Result<BuddyEvent> DecodeBuddyPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    BuddyEvent ev{};
    switch (subType)
    {
    case wire::kSubBuddyLoginZocl:
    case wire::kSubBuddyMoveZocl:
    {
        const auto w = ReadExactStruct<wire::BuddyStatusPosZocl>(payload, "BuddyStatusPos");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = (subType == wire::kSubBuddyLoginZocl) ? BuddyEvent::Action::Login : BuddyEvent::Action::Move;
        ev.serial = w.Value().serial;
        ev.mapIndex = w.Value().mapIndex;
        ev.regionIndex = w.Value().regionIndex;
        return ev;
    }

    case wire::kSubBuddyLogoffZocl:
    {
        const auto serial = ReadExactStruct<std::uint32_t>(payload, "BuddyLogoff");
        if (!serial)
        {
            return serial.GetError();
        }
        ev.action = BuddyEvent::Action::Logoff;
        ev.serial = serial.Value();
        return ev;
    }

    case wire::kSubBuddyListRes:
    {
        core::ByteReader reader(payload);
        if (!reader.Skip(2))
        {
            return core::MakeError(std::format("BuddyList[31,4]: truncated header ({} bytes)", payload.size()));
        }
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("BuddyList[31,4]: missing count");
        }
        if (count > 50u)
        {
            return core::MakeError(std::format("BuddyList[31,4]: invalid count {}", count));
        }
        if (reader.Remaining() < static_cast<std::size_t>(count) * 6u)
        {
            return core::MakeError("BuddyList[31,4]: truncated buddy list");
        }
        ev.action = BuddyEvent::Action::List;
        ev.entries.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            auto name = ReadLengthPrefixedString(reader, 32u, "BuddyList[31,4]");
            if (!name)
            {
                return name.GetError();
            }
            BuddyListEntry entry{};
            entry.name = std::move(name).TakeValue();
            std::uint8_t onlineFlag = 0;
            if (!reader.Read(entry.serial) || !reader.Read(onlineFlag))
            {
                return core::MakeError("BuddyList[31,4]: truncated buddy entry");
            }
            entry.online = (onlineFlag != 0);
            if (entry.online)
            {
                if (!reader.Read(entry.mapIndex) || !reader.Read(entry.regionIndex))
                {
                    return core::MakeError("BuddyList[31,4]: truncated online location");
                }
            }
            ev.entries.push_back(std::move(entry));
        }
        return ev;
    }

    case wire::kSubBuddyAddErrZocl:
    {
        const auto err = ReadSingleByte(payload, "BuddyAddError[31,10]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = BuddyEvent::Action::AddError;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubBuddyAddAskZocl:
    {
        const auto w = ReadExactStruct<wire::BuddyAddAskZocl>(payload, "BuddyAddAsk[31,11]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = BuddyEvent::Action::AddAsk;
        ev.netIndex = w.Value().reqIndex;
        ev.serial = w.Value().reqSerial;
        ev.name = ReadTrimmedFixedString(w.Value().reqName, sizeof(w.Value().reqName));
        return ev;
    }

    case wire::kSubBuddyAddRes:
    {
        const auto w = ReadExactStruct<wire::BuddyAddResZocl>(payload, "BuddyAddResult[31,13]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = BuddyEvent::Action::AddResult;
        ev.errCode = w.Value().errCode;
        ev.isTarget = (w.Value().isTarget != 0);
        ev.requesterSerial = w.Value().requesterSerial;
        ev.netIndex = w.Value().buddyIndex;
        ev.serial = w.Value().buddySerial;
        ev.name = ReadTrimmedFixedString(w.Value().buddyName, sizeof(w.Value().buddyName));
        return ev;
    }

    case wire::kSubBuddyDelRes:
    {
        const auto w = ReadExactStruct<wire::BuddyDelResZocl>(payload, "BuddyDelResult[31,16]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = BuddyEvent::Action::DeleteResult;
        ev.errCode = w.Value().errCode;
        ev.serial = w.Value().serial;
        return ev;
    }

    case wire::kSubBuddyNameChangeZocl:
    {
        const auto w = ReadExactStruct<wire::BuddyNameChangeZocl>(payload, "BuddyNameChange[31,17]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = BuddyEvent::Action::NameChanged;
        ev.serial = w.Value().serial;
        ev.name = ReadTrimmedFixedString(w.Value().newName, sizeof(w.Value().newName));
        return ev;
    }

    default:
        return core::MakeError(std::format("Buddy: unsupported subType {}", subType));
    }
}

core::Result<std::vector<std::uint8_t>> EncodeGuildApplyRequest(std::string_view guildName)
{
    wire::GuildEstablishReqClzo w{};
    const auto copyRes = CopyFixedField(w.guildName, guildName, "GuildApplyRequest", false);
    if (!copyRes)
    {
        return copyRes.GetError();
    }
    return PackStructBytes(w);
}

std::vector<std::uint8_t> EncodeGuildLeaveRequest()
{
    return std::vector<std::uint8_t>{0};
}

std::vector<std::uint8_t> EncodeGuildApplierListRequest()
{
    return std::vector<std::uint8_t>{0};
}

core::Result<GuildExtendedEvent> DecodeGuildPacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    GuildExtendedEvent ev{};
    switch (subType)
    {
    case wire::kSubGuildEstablishRes:
    case wire::kSubGuildLeaveRes:
    case 11:
    {
        const auto err = ReadSingleByte(payload, "GuildErrCode");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = (subType == wire::kSubGuildEstablishRes) ? GuildExtendedEvent::Action::EstablishResult
                  : (subType == wire::kSubGuildLeaveRes)     ? GuildExtendedEvent::Action::LeaveResult
                                                             : GuildExtendedEvent::Action::ApplyResult;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubGuildApplyRes:
    {
        const auto err = ReadSingleByte(payload, "GuildApplyRes[27,7]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = GuildExtendedEvent::Action::ApplyResult;
        ev.errCode = err.Value();
        if (payload.size() > 5u)
        {
            ev.guildName = ReadTrimmedFixedString(reinterpret_cast<const char*>(payload.data() + 5),
                                                  (std::min<std::size_t>)(payload.size() - 5u, 17u));
        }
        return ev;
    }

    case wire::kSubGuildMemberDownloadZocl:
    {
        core::ByteReader reader(payload);
        wire::GuildMemberDownloadHeaderZocl hdr{};
        if (!reader.Read(hdr))
        {
            return core::MakeError(
                std::format("GuildMemberDownload[27,3]: truncated header ({} bytes)", payload.size()));
        }
        auto gName = ReadLengthPrefixedString(reader, 32u, "GuildMemberDownload[27,3].guildName");
        if (!gName)
        {
            return gName.GetError();
        }
        std::uint8_t memberCnt = 0;
        if (!reader.Read(memberCnt))
        {
            return core::MakeError("GuildMemberDownload[27,3]: missing memberCount");
        }
        if (reader.Remaining() < static_cast<std::size_t>(memberCnt) * 12u)
        {
            return core::MakeError("GuildMemberDownload[27,3]: truncated member list");
        }
        ev.action = GuildExtendedEvent::Action::MemberDownload;
        ev.guildSerial = hdr.guildSerial;
        ev.grade = hdr.grade == 0 ? 1u : hdr.grade;
        ev.backEmblem = hdr.backIdx;
        ev.markEmblem = hdr.markIdx;
        ev.dalant = hdr.dalant;
        ev.gold = hdr.gold;
        ev.guildName = std::move(gName).TakeValue();
        ev.members.reserve(memberCnt);
        for (std::uint8_t i = 0; i < memberCnt; ++i)
        {
            auto mName = ReadLengthPrefixedString(reader, 32u, "GuildMemberDownload[27,3].member");
            if (!mName)
            {
                return mName.GetError();
            }
            GuildMemberEntry m{};
            m.name = std::move(mName).TakeValue();
            std::uint8_t rankMinus1 = 0;
            if (!reader.Read(m.serial) || !reader.Read(m.level) || !reader.Read(m.pvpPoints) ||
                !reader.Read(m.classType) || !reader.Read(rankMinus1))
            {
                return core::MakeError("GuildMemberDownload[27,3]: truncated member entry");
            }
            m.rank = static_cast<std::uint8_t>(rankMinus1 + 1u);
            ev.members.push_back(std::move(m));
        }
        return ev;
    }

    case wire::kSubGuildApplierDownloadZocl:
    {
        core::ByteReader reader(payload);
        if (!reader.Skip(2))
        {
            return core::MakeError("GuildApplierDownload[27,4]: truncated header");
        }
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("GuildApplierDownload[27,4]: missing count");
        }
        if (count == 255u)
        {
            count = 0;
        }
        if (count > 50u)
        {
            return core::MakeError(std::format("GuildApplierDownload[27,4]: invalid count {}", count));
        }
        if (reader.Remaining() < static_cast<std::size_t>(count) * 14u)
        {
            return core::MakeError("GuildApplierDownload[27,4]: truncated applier list");
        }
        ev.action = GuildExtendedEvent::Action::ApplierDownload;
        ev.members.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            auto mName = ReadLengthPrefixedString(reader, 32u, "GuildApplierDownload[27,4]");
            if (!mName)
            {
                return mName.GetError();
            }
            GuildMemberEntry m{};
            m.name = std::move(mName).TakeValue();
            std::uint8_t classType = 0;
            std::uint32_t pvpOrLv = 0;
            std::uint32_t extraSerial = 0;
            if (!reader.Read(m.serial) || !reader.Read(classType) || !reader.Read(pvpOrLv) || !reader.Read(extraSerial))
            {
                return core::MakeError("GuildApplierDownload[27,4]: truncated applier entry");
            }
            m.classType = static_cast<std::int8_t>(classType);
            m.pvpPoints = pvpOrLv;
            ev.members.push_back(std::move(m));
        }
        return ev;
    }

    case wire::kSubGuildMemberAddZocl:
    {
        if (payload.size() < 26u)
        {
            return core::MakeError("GuildMemberAdd[27,8]: truncated payload");
        }
        core::ByteReader reader(payload);
        GuildMemberEntry m{};
        if (!reader.Read(m.serial))
        {
            return core::MakeError("GuildMemberAdd[27,8]: truncated serial");
        }
        m.name = std::string(reader.ReadFixedString(17));
        if (reader.Failed() || !reader.Read(m.level) || !reader.Read(m.pvpPoints))
        {
            return core::MakeError("GuildMemberAdd[27,8]: truncated payload");
        }
        ev.action = GuildExtendedEvent::Action::MemberAdded;
        ev.actorSerial = m.serial;
        ev.members.push_back(std::move(m));
        return ev;
    }

    case wire::kSubGuildMemberDelZocl:
    {
        const auto serial = ReadExactStruct<std::uint32_t>(payload, "GuildMemberDel[27,9]");
        if (!serial)
        {
            return serial.GetError();
        }
        ev.action = GuildExtendedEvent::Action::MemberRemoved;
        ev.actorSerial = serial.Value();
        return ev;
    }

    case wire::kSubGuildLeaveInformZocl:
    {
        const auto w = ReadExactStruct<wire::GuildLeaveInformZocl>(payload, "GuildLeaveInform[27,18]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = GuildExtendedEvent::Action::LeaveInform;
        ev.flag = (w.Value().isExpel != 0);
        ev.subAction = w.Value().flag1;
        ev.actorSerial = w.Value().memberSerial;
        return ev;
    }

    case wire::kSubGuildMemberLvPvpZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("GuildMemberLvPvp[27,31]: missing count");
        }
        const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::GuildMemberLvPvpEntryZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(
                std::format("GuildMemberLvPvp[27,31]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
        }
        ev.action = GuildExtendedEvent::Action::MemberLvPvpUpdate;
        ev.members.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            wire::GuildMemberLvPvpEntryZocl entry{};
            if (!reader.Read(entry))
            {
                return core::MakeError("GuildMemberLvPvp[27,31]: truncated entry");
            }
            ev.members.push_back(GuildMemberEntry{{}, entry.serial, entry.level, entry.pvpPt, 0, 1});
        }
        return ev;
    }

    case wire::kSubGuildMemberRankClassZocl:
    {
        core::ByteReader reader(payload);
        std::uint8_t count = 0;
        if (!reader.Read(count))
        {
            return core::MakeError("GuildMemberRankClass[27,32]: missing count");
        }
        const std::size_t need = static_cast<std::size_t>(count) * sizeof(wire::GuildMemberRankClassEntryZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(std::format("GuildMemberRankClass[27,32]: truncated entries ({} < {} bytes)",
                                               reader.Remaining(), need));
        }
        ev.action = GuildExtendedEvent::Action::MemberRankClassUpdate;
        ev.members.reserve(count);
        for (std::uint8_t i = 0; i < count; ++i)
        {
            wire::GuildMemberRankClassEntryZocl entry{};
            if (!reader.Read(entry))
            {
                return core::MakeError("GuildMemberRankClass[27,32]: truncated entry");
            }
            ev.members.push_back(GuildMemberEntry{{},
                                                  entry.serial,
                                                  0,
                                                  0,
                                                  entry.classType,
                                                  static_cast<std::uint8_t>(entry.rankMinus1 + 1u)});
        }
        return ev;
    }

    case wire::kSubGuildProfileZocl:
    {
        const auto w = ReadExactStruct<wire::GuildProfileZocl>(payload, "GuildProfile[27,34]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = GuildExtendedEvent::Action::Profile;
        ev.guildSerial = w.Value().guildSerial;
        ev.guildName = ReadTrimmedFixedString(w.Value().guildName, sizeof(w.Value().guildName));
        ev.grade = w.Value().grade == 0 ? 1u : w.Value().grade;
        ev.backEmblem = w.Value().backIdx;
        ev.markEmblem = w.Value().markIdx;
        ev.flag = (w.Value().flag42 != 0);
        return ev;
    }

    case wire::kSubGuildMoneyIoZocl:
    {
        const auto w = ReadExactStruct<wire::GuildMoneyIoZocl>(payload, "GuildMoneyIo[27,37]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = GuildExtendedEvent::Action::MoneyIo;
        ev.actorSerial = w.Value().actorSerial;
        ev.subAction = w.Value().action;
        ev.flag = (w.Value().inOut != 0);
        ev.deltaDalant = w.Value().deltaDalant;
        ev.deltaGold = w.Value().deltaGold;
        ev.dalant = w.Value().guildDalant;
        ev.gold = w.Value().guildGold;
        return ev;
    }

    case wire::kSubGuildEmblemOtherZocl:
    {
        const auto w = ReadExactStruct<wire::GuildEmblemOtherZocl>(payload, "GuildEmblemOther[27,39]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = GuildExtendedEvent::Action::EmblemOther;
        ev.actorSerial = w.Value().playerSerial;
        ev.markEmblem = w.Value().markIdx;
        ev.backEmblem = w.Value().backIdx;
        return ev;
    }

    case wire::kSubGuildGradeEmblemZocl:
    {
        const auto w = ReadExactStruct<wire::GuildGradeEmblemZocl>(payload, "GuildGradeEmblem[27,40]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = GuildExtendedEvent::Action::GradeEmblem;
        ev.guildSerial = w.Value().guildSerial;
        ev.grade = w.Value().grade == 0 ? 1u : w.Value().grade;
        ev.backEmblem = w.Value().backIdx;
        ev.markEmblem = w.Value().markIdx;
        return ev;
    }

    case wire::kSubGuildCommitteeZocl:
    {
        core::ByteReader reader(payload);
        wire::GuildCommitteeHeaderZocl hdr{};
        if (!reader.Read(hdr))
        {
            return core::MakeError(
                std::format("GuildCommittee[27,49]: truncated header ({} bytes)", payload.size()));
        }
        const std::size_t need = static_cast<std::size_t>(hdr.memberCnt) * sizeof(wire::GuildCommitteeMemberZocl);
        if (reader.Remaining() < need)
        {
            return core::MakeError(
                std::format("GuildCommittee[27,49]: truncated entries ({} < {} bytes)", reader.Remaining(), need));
        }
        ev.action = GuildExtendedEvent::Action::CommitteeDownload;
        ev.grade = hdr.committeeIdx;
        ev.subAction = hdr.subState;
        ev.actorSerial = hdr.leaderSerial;
        ev.dalant = static_cast<double>(hdr.money);
        ev.committeeMembers.reserve(hdr.memberCnt);
        for (std::uint8_t i = 0; i < hdr.memberCnt; ++i)
        {
            wire::GuildCommitteeMemberZocl m{};
            if (!reader.Read(m))
            {
                return core::MakeError("GuildCommittee[27,49]: truncated member entry");
            }
            ev.committeeMembers.push_back(GuildCommitteeMemberEntry{
                ReadTrimmedFixedString(m.name, sizeof(m.name)), m.grade, m.state, m.value});
        }
        return ev;
    }

    default:
        return core::MakeError(std::format("Guild: unsupported subType {}", subType));
    }
}

core::Result<std::vector<std::uint8_t>> EncodeVoteChatRequest(std::uint8_t targetScope, std::string_view message)
{
    if (message.empty() || message.size() > 1280u)
    {
        return core::MakeError(std::format("VoteChatRequest: invalid length {}", message.size()));
    }
    const std::uint16_t msgLen = static_cast<std::uint16_t>(message.size());
    std::vector<std::uint8_t> out(3u + msgLen, 0);
    out[0] = targetScope;
    std::memcpy(out.data() + 1, &msgLen, sizeof(msgLen));
    std::memcpy(out.data() + 3, message.data(), msgLen);
    return out;
}

core::Result<VoteEvent> DecodeVotePacket(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    VoteEvent ev{};
    switch (subType)
    {
    case wire::kSubVoteChatRes:
    {
        const auto err = ReadSingleByte(payload, "VoteChatRes[26,2]");
        if (!err)
        {
            return err.GetError();
        }
        ev.action = VoteEvent::Action::ChatResult;
        ev.errCode = err.Value();
        return ev;
    }

    case wire::kSubVoteBroadcastZocl:
    {
        core::ByteReader reader(payload);
        wire::VoteBroadcastHeaderZocl hdr{};
        if (!reader.Read(hdr))
        {
            return core::MakeError("VoteBroadcast[26,3]: truncated header");
        }
        const std::span<const std::uint8_t> msgBytes = reader.ReadBytes(hdr.msgLen);
        if (reader.Failed())
        {
            return core::MakeError("VoteBroadcast[26,3]: truncated message");
        }
        ev.action = VoteEvent::Action::Broadcast;
        ev.senderSerial = hdr.senderSerial;
        ev.scope = hdr.scope;
        if (!msgBytes.empty())
        {
            ev.message = ReadTrimmedFixedString(reinterpret_cast<const char*>(msgBytes.data()), msgBytes.size());
        }
        return ev;
    }

    case wire::kSubVoteBroadcastExtZocl:
    {
        core::ByteReader reader(payload);
        wire::VoteBroadcastExtHeaderZocl hdr{};
        if (!reader.Read(hdr))
        {
            return core::MakeError("VoteBroadcastExt[26,33]: truncated header");
        }
        const std::span<const std::uint8_t> msgBytes = reader.ReadBytes(hdr.msgLen);
        if (reader.Failed())
        {
            return core::MakeError("VoteBroadcastExt[26,33]: truncated message");
        }
        ev.action = VoteEvent::Action::BroadcastExt;
        ev.senderSerial = hdr.senderSerial;
        ev.scope = hdr.scope;
        ev.flag = hdr.flag;
        ev.yesVotes = hdr.yesVotes;
        ev.noVotes = hdr.noVotes;
        if (!msgBytes.empty())
        {
            ev.message = ReadTrimmedFixedString(reinterpret_cast<const char*>(msgBytes.data()), msgBytes.size());
        }
        return ev;
    }

    case wire::kSubVoteCandidateTickZocl:
    case wire::kSubVoteEndZocl:
    {
        const auto w = ReadExactStruct<wire::VoteTallyZocl>(payload, "VoteTally");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = (subType == wire::kSubVoteCandidateTickZocl) ? VoteEvent::Action::CandidateTick
                                                                 : VoteEvent::Action::VoteEnd;
        ev.senderSerial = w.Value().candidateSerial;
        ev.yesVotes = w.Value().yesVotes;
        ev.noVotes = w.Value().noVotes;
        return ev;
    }

    case wire::kSubVoteCastRes:
    {
        const auto w = ReadExactStruct<wire::VoteCastResZocl>(payload, "VoteCastRes[26,6]");
        if (!w)
        {
            return w.GetError();
        }
        ev.action = VoteEvent::Action::CastResult;
        ev.errCode = w.Value().errCode;
        ev.senderSerial = w.Value().candidateSerial;
        ev.yesVotes = w.Value().yesVotes;
        ev.noVotes = w.Value().noVotes;
        return ev;
    }

    default:
        return core::MakeError(std::format("Vote: unsupported subType {}", subType));
    }
}

} // namespace synaptix::net
