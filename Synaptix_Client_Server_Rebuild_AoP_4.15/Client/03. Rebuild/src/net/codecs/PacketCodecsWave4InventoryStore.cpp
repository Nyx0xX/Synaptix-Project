#include "net/codecs/CodecsWave4InvStore.h"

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
[[nodiscard]] core::Result<ItemArrangementEvent> MakeByteEvent(ItemArrangementEvent::Action action,
                                                               std::uint8_t subType,
                                                               std::span<const std::uint8_t> payload,
                                                               std::string_view label, bool isErr)
{
    const auto b = ReadSingleByte(payload, label);
    if (!b) return b.GetError();
    ItemArrangementEvent ev{};
    ev.action = action;
    ev.subType = subType;
    if (isErr) ev.errCode = b.Value();
    else ev.flagOrState = b.Value();
    return ev;
}

[[nodiscard]] core::Result<ItemArrangementEvent> MakeTailStringEvent(ItemArrangementEvent::Action action,
                                                                     std::uint8_t subType,
                                                                     std::span<const std::uint8_t> payload,
                                                                     std::string_view label)
{
    const auto first = ReadSingleByte(payload, label);
    if (!first) return first.GetError();
    ItemArrangementEvent ev{};
    ev.action = action;
    ev.subType = subType;
    ev.flagOrState = first.Value();
    if (payload.size() > 1u)
    {
        const auto tail = payload.subspan(1u);
        ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(tail.data()), tail.size());
    }
    return ev;
}

[[nodiscard]] core::Result<ItemArrangementEvent> DecodeStackSplitResult(ItemArrangementEvent::Action action,
                                                                        std::uint8_t subType,
                                                                        std::span<const std::uint8_t> payload,
                                                                        std::string_view label)
{
    if (payload.empty()) return core::MakeError(std::format("{}: empty payload", label));
    ItemArrangementEvent ev{};
    ev.action = action;
    ev.subType = subType;
    if (payload[0] != 0 && payload.size() < sizeof(wire::InvStackSplitResZocl))
    {
        ev.errCode = payload[0];
        return ev;
    }
    const auto w = ReadExactStruct<wire::InvStackSplitResZocl>(payload, label);
    if (!w) return w.GetError();
    ev.errCode = w.Value().byErr;
    ev.serial16 = w.Value().wOrigSerial;
    ev.qtyOrRem = w.Value().byOrigRem;
    ev.newSerial16 = w.Value().wNewSerial;
    ev.newQty = w.Value().byNewQty;
    return ev;
}

[[nodiscard]] core::Result<ItemArrangementEvent> DecodeStackMergeResult(ItemArrangementEvent::Action action,
                                                                        std::uint8_t subType,
                                                                        std::span<const std::uint8_t> payload,
                                                                        std::string_view label)
{
    if (payload.empty()) return core::MakeError(std::format("{}: empty payload", label));
    ItemArrangementEvent ev{};
    ev.action = action;
    ev.subType = subType;
    if (payload[0] != 0 && payload.size() < sizeof(wire::InvStackMergeResZocl))
    {
        ev.errCode = payload[0];
        return ev;
    }
    const auto w = ReadExactStruct<wire::InvStackMergeResZocl>(payload, label);
    if (!w) return w.GetError();
    ev.errCode = w.Value().byErr;
    ev.serial16 = w.Value().wSrcSerial;
    ev.qtyOrRem = w.Value().bySrcRem;
    ev.newSerial16 = w.Value().wDstSerial;
    ev.newQty = w.Value().byDstQty;
    return ev;
}

[[nodiscard]] InvPvpRankEntry UnpackRankEntry(const wire::InvPvpRankEntryZocl& w)
{
    return InvPvpRankEntry{w.byRace, ReadTrimmedFixedString(w.szName, sizeof(w.szName)), w.byGrade,
                           ReadTrimmedFixedString(w.szGuild, sizeof(w.szGuild))};
}

[[nodiscard]] InvRaceRankEntry UnpackRankEntry(const wire::InvRaceRankEntryZocl& w)
{
    return InvRaceRankEntry{w.byRace, ReadTrimmedFixedString(w.szName, sizeof(w.szName)), w.byGrade, w.dwScore};
}

template <class WireBoard, class WireEntry, class OutVec, class OutSelf>
[[nodiscard]] core::Result<ItemArrangementEvent> DecodeRankBoard(ItemArrangementEvent::Action action,
                                                                 std::uint8_t subType,
                                                                 std::span<const std::uint8_t> payload,
                                                                 std::string_view label, OutVec ItemArrangementEvent::*vecField,
                                                                 OutSelf ItemArrangementEvent::*selfField)
{
    if (payload.size() < 7u)
        return core::MakeError(std::format("{}: truncated header ({} bytes)", label, payload.size()));

    core::ByteReader reader(payload);
    std::uint32_t ver = 0;
    std::uint8_t tab = 0;
    std::uint8_t bHasSelf = 0;
    std::uint8_t count = 0;
    if (!reader.Read(ver) || !reader.Read(tab) || !reader.Read(bHasSelf) || !reader.Read(count))
    {
        return core::MakeError(std::format("{}: truncated header", label));
    }
    const std::uint8_t boundedCount = (std::min)(count, static_cast<std::uint8_t>(10));

    ItemArrangementEvent ev{};
    ev.action = action;
    ev.subType = subType;
    ev.version = ver;
    ev.tab = tab;
    ev.hasSelf = (bHasSelf == 1u);

    if (ev.hasSelf)
    {
        const auto board = ReadExactStruct<WireBoard>(payload, label);
        if (!board) return board.GetError();
        ev.*selfField = UnpackRankEntry(board.Value().selfEntry);
        (ev.*vecField).reserve(boundedCount);
        for (std::uint8_t i = 0; i < boundedCount; ++i)
            (ev.*vecField).push_back(UnpackRankEntry(board.Value().entries[i]));
        return ev;
    }

    const std::size_t need = 7u + static_cast<std::size_t>(boundedCount) * sizeof(WireEntry);
    if (payload.size() < need)
        return core::MakeError(std::format("{}: truncated entries ({} < {} bytes)", label, payload.size(), need));
    (ev.*vecField).reserve(boundedCount);
    for (std::uint8_t i = 0; i < boundedCount; ++i)
    {
        WireEntry entry{};
        if (!reader.Read(entry))
        {
            return core::MakeError(std::format("{}: truncated entry {}", label, i));
        }
        (ev.*vecField).push_back(UnpackRankEntry(entry));
    }
    return ev;
}

[[nodiscard]] core::Result<ItemArrangementEvent> DecodeTargetBuffsPacket(ItemArrangementEvent::Action action,
                                                                         std::uint8_t subType,
                                                                         std::span<const std::uint8_t> payload,
                                                                         bool withLevel, std::string_view label)
{
    const auto hdr = ReadExactStruct<wire::InvTargetBuffsHeaderZocl>(payload, label);
    if (!hdr) return hdr.GetError();
    const std::size_t stride = withLevel ? sizeof(wire::InvTargetBuffExZocl) : sizeof(wire::InvTargetBuffZocl);
    const std::size_t need =
        sizeof(wire::InvTargetBuffsHeaderZocl) + static_cast<std::size_t>(hdr.Value().byBuffCnt) * stride;
    if (payload.size() < need)
        return core::MakeError(std::format("{}: truncated buff list ({} < {} bytes)", label, payload.size(), need));

    ItemArrangementEvent ev{};
    ev.action = action;
    ev.subType = subType;
    ev.serial32 = hdr.Value().dwTargetSerial;
    ev.buffs.reserve(hdr.Value().byBuffCnt);

    core::ByteReader reader(payload.subspan(sizeof(wire::InvTargetBuffsHeaderZocl)));
    for (std::uint8_t i = 0; i < hdr.Value().byBuffCnt; ++i)
    {
        InvTargetBuffEntry entry{};
        std::uint16_t packed = 0;
        if (withLevel)
        {
            wire::InvTargetBuffExZocl w{};
            if (!reader.Read(w)) return core::MakeError(std::format("{}: truncated buff entry {}", label, i));
            packed = w.wPackedCode;
            entry.level = w.byLevel;
        }
        else
        {
            wire::InvTargetBuffZocl w{};
            if (!reader.Read(w)) return core::MakeError(std::format("{}: truncated buff entry {}", label, i));
            packed = w.wPackedCode;
        }
        entry.contType = static_cast<std::uint8_t>(packed >> 12);
        entry.effectIndex = static_cast<std::uint16_t>(packed & 0x0FFFu);
        ev.buffs.push_back(entry);
    }
    return ev;
}

[[nodiscard]] core::Result<void> DecodeSocialEntries(std::span<const std::uint8_t> data,
                                                     std::vector<InvSocialListEntry>& out)
{
    core::ByteReader reader(data);
    while (reader.Remaining() > 0)
    {
        auto name = ReadLengthPrefixedString(reader, 128u, "InvSocialList[13,20].name");
        if (!name) return name.GetError();
        std::uint8_t flag = 0;
        std::uint8_t rank = 0;
        if (!reader.Read(flag) || !reader.Read(rank))
            return core::MakeError("InvSocialList[13,20]: truncated flag/rank");
        auto extra = ReadLengthPrefixedString(reader, 128u, "InvSocialList[13,20].extra");
        if (!extra) return extra.GetError();
        std::uint8_t status = 0;
        if (!reader.Read(status)) return core::MakeError("InvSocialList[13,20]: truncated status");
        out.push_back(InvSocialListEntry{std::move(name.Value()), flag, rank, std::move(extra.Value()), status});
    }
    return {};
}
} // namespace

// --- [13, x] ItemArrangement & UILock C2S encoders ---
std::vector<std::uint8_t> EncodeInvStorageMoveRequest(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                      std::uint16_t dstSerial)
{
    return SerializeStruct(wire::InvStorageMoveReqClzo{srcStore, srcSerial, 0, dstSerial});
}

std::vector<std::uint8_t> EncodeInvStackSplitRequest(std::uint16_t itemSerial, std::uint8_t splitQty)
{
    return SerializeStruct(wire::InvStackSplitReqClzo{itemSerial, splitQty});
}

std::vector<std::uint8_t> EncodeInvStackMergeRequest(std::uint16_t srcSerial, std::uint16_t dstSerial,
                                                     std::uint8_t moveQty)
{
    return SerializeStruct(wire::InvStackMergeReqClzo{srcSerial, dstSerial, moveQty});
}

std::vector<std::uint8_t> EncodeInvAlterSlotRequest(std::span<const InvSlotMoveEntry> moves)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min)(moves.size(), std::size_t{100}));
    std::vector<std::uint8_t> out(1u + static_cast<std::size_t>(count) * sizeof(wire::InvSlotMoveEntryClzo), 0);
    out[0] = count;
    for (std::uint8_t i = 0; i < count; ++i)
    {
        const wire::InvSlotMoveEntryClzo w{moves[i].storage, moves[i].serial, moves[i].clientSlot};
        std::memcpy(out.data() + 1u + static_cast<std::size_t>(i) * sizeof(w), &w, sizeof(w));
    }
    return out;
}

std::vector<std::uint8_t> EncodeInvLinkBoardSaveRequest(std::uint8_t activePage,
                                                        std::span<const InvLinkSlotEntry> links)
{
    const std::uint8_t count = static_cast<std::uint8_t>((std::min)(links.size(), std::size_t{50}));
    const wire::InvLinkBoardSaveHeaderClzo hdr{activePage, count};
    std::vector<std::uint8_t> out(
        sizeof(hdr) + static_cast<std::size_t>(count) * sizeof(wire::InvLinkSlotEntryClzo), 0);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    for (std::uint8_t i = 0; i < count; ++i)
    {
        const wire::InvLinkSlotEntryClzo w{links[i].slotIdx, links[i].linkType, links[i].linkKey};
        std::memcpy(out.data() + sizeof(hdr) + static_cast<std::size_t>(i) * sizeof(w), &w, sizeof(w));
    }
    return out;
}

std::vector<std::uint8_t> EncodeInvSocialListRequest(std::uint8_t listType, std::uint8_t param, std::uint8_t page)
{
    return SerializeStruct(wire::InvSocialListReqClzo{listType, param, page});
}

std::vector<std::uint8_t> EncodeInvCombatModeRequest(std::uint8_t combatMode, std::uint8_t subFlag)
{
    return SerializeStruct(wire::InvCombatModeReqClzo{combatMode, subFlag});
}

std::vector<std::uint8_t> EncodeInvGestureRequest(std::uint8_t gestureId) { return SerializeStruct(gestureId); }

std::vector<std::uint8_t> EncodeInvUiOptionSaveRequest(const wire::InvUiOptionSaveReqClzo& options)
{
    return SerializeStruct(options);
}

std::vector<std::uint8_t> EncodeInvTargetInfoRequest(bool isKeeper, std::uint8_t objId, std::uint16_t objIdx,
                                                     std::uint32_t objSerial)
{
    return SerializeStruct(
        wire::InvTargetInfoReqClzo{static_cast<std::uint8_t>(isKeeper ? 1u : 0u), objId, objIdx, objSerial});
}

std::vector<std::uint8_t> EncodeInvSingleByteRequest(std::uint8_t value) { return SerializeStruct(value); }

std::vector<std::uint8_t> EncodeInvToggleOptionRequest(bool enable)
{
    return SerializeStruct(static_cast<std::uint8_t>(enable ? 1u : 0u));
}

std::vector<std::uint8_t> EncodeInvRankQueryRequest(std::uint32_t version, std::uint8_t tab)
{
    return SerializeStruct(wire::InvRankQueryReqClzo{version, tab});
}

std::vector<std::uint8_t> EncodeInvBeaconSetRequest(std::uint8_t markType, std::uint8_t objId, std::uint16_t objIdx,
                                                    std::uint32_t objSerial)
{
    return SerializeStruct(wire::InvBeaconSetReqClzo{markType, objId, objIdx, objSerial});
}

std::vector<std::uint8_t> EncodeInvBeaconClearRequest(std::uint8_t markType) { return SerializeStruct(markType); }

std::vector<std::uint8_t> EncodeInvMinimapPingRequest(std::uint8_t pingType, float worldX, float worldZ)
{
    return SerializeStruct(wire::InvMinimapPingReqClzo{pingType, worldX, worldZ});
}

std::vector<std::uint8_t> EncodeInvPatriarchVoteRequest(std::uint8_t candidateIdx)
{
    return SerializeStruct(candidateIdx);
}

core::Result<std::vector<std::uint8_t>> EncodeUiLockCreateRequest(std::string_view password,
                                                                  std::string_view confirmPassword,
                                                                  std::uint8_t hintIdx, std::string_view hintAnswer)
{
    if (password.empty() || password != confirmPassword)
    {
        return core::MakeError("UiLockCreate[13,127]: password and confirmation must match");
    }
    wire::UiLockCreateReqClzo w{};
    if (const auto r = CopyFixedField(w.szPassword, password, "UiLockCreate[13,127].password", false); !r)
        return r.GetError();
    if (const auto r = CopyFixedField(w.szConfirmPw, confirmPassword, "UiLockCreate[13,127].confirmPassword", false); !r)
        return r.GetError();
    if (const auto r = CopyFixedField(w.szHintAns, hintAnswer, "UiLockCreate[13,127].hintAnswer", false); !r)
        return r.GetError();
    w.byHintIdx = hintIdx;
    return SerializeStruct(w);
}

core::Result<std::vector<std::uint8_t>> EncodeUiLockCertifyRequest(std::string_view password)
{
    wire::UiLockCertifyReqClzo w{};
    if (const auto r = CopyFixedField(w.szPassword, password, "UiLockCertify[13,129].password", false); !r)
        return r.GetError();
    return SerializeStruct(w);
}

core::Result<std::vector<std::uint8_t>> EncodeUiLockChangePasswordRequest(
    std::string_view oldPassword, std::string_view newPassword, std::string_view confirmPassword, std::uint8_t hintIdx,
    std::string_view hintAnswer)
{
    if (newPassword.empty() || newPassword != confirmPassword)
    {
        return core::MakeError("UiLockChangePw[13,131]: newPassword and confirmation must match");
    }
    wire::UiLockChangePwReqClzo w{};
    if (const auto r = CopyFixedField(w.szOldPw, oldPassword, "UiLockChangePw[13,131].oldPassword", false); !r)
        return r.GetError();
    if (const auto r = CopyFixedField(w.szNewPw, newPassword, "UiLockChangePw[13,131].newPassword", false); !r)
        return r.GetError();
    if (const auto r = CopyFixedField(w.szConfirmPw, confirmPassword, "UiLockChangePw[13,131].confirmPassword", false);
        !r)
        return r.GetError();
    if (const auto r = CopyFixedField(w.szHintAns, hintAnswer, "UiLockChangePw[13,131].hintAnswer", false); !r)
        return r.GetError();
    w.byHintIdx = hintIdx;
    return SerializeStruct(w);
}

core::Result<std::vector<std::uint8_t>> EncodeUiLockHintAnswerRequest(std::string_view hintAnswer)
{
    wire::UiLockHintAnsReqClzo w{};
    if (const auto r = CopyFixedField(w.szHintAns, hintAnswer, "UiLockHintAns.hintAnswer", false); !r)
        return r.GetError();
    return SerializeStruct(w);
}

core::Result<ItemArrangementEvent> DecodeItemArrangementPacket(std::uint8_t subType,
                                                               std::span<const std::uint8_t> payload)
{
    ItemArrangementEvent ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubInvForceStorageMoveRes:
        return MakeByteEvent(ItemArrangementEvent::Action::ForceStorageMoveResult, subType, payload,
                             "InvForceStorageMoveRes[13,3]", true);
    case wire::kSubInvAnimusStorageMoveRes:
        return MakeByteEvent(ItemArrangementEvent::Action::AnimusStorageMoveResult, subType, payload,
                             "InvAnimusStorageMoveRes[13,5]", true);
    case wire::kSubInvBagSplitRes:
        return DecodeStackSplitResult(ItemArrangementEvent::Action::BagSplitResult, subType, payload,
                                      "InvBagSplitRes[13,7]");
    case wire::kSubInvExtSplitRes:
        return DecodeStackSplitResult(ItemArrangementEvent::Action::ExtSplitResult, subType, payload,
                                      "InvExtSplitRes[13,13]");
    case wire::kSubInvBagMergeRes:
        return DecodeStackMergeResult(ItemArrangementEvent::Action::BagMergeResult, subType, payload,
                                      "InvBagMergeRes[13,9]");
    case wire::kSubInvExtMergeRes:
        return DecodeStackMergeResult(ItemArrangementEvent::Action::ExtMergeResult, subType, payload,
                                      "InvExtMergeRes[13,15]");
    case wire::kSubInvSocialListOpenZocl:
    {
        const auto w = ReadExactStruct<wire::InvSocialListOpenZocl>(payload, "InvSocialListOpen[13,19]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::SocialListOpen;
        ev.flagOrState = w.Value().byListType;
        ev.page = w.Value().byPage;
        ev.errCode = w.Value().byOp;
        return ev;
    }
    case wire::kSubInvSocialListDataZocl:
    {
        const auto hdr = ReadExactStruct<wire::InvSocialListDataHeaderZocl>(payload, "InvSocialListData[13,20]");
        if (!hdr) return hdr.GetError();
        const std::size_t need = sizeof(wire::InvSocialListDataHeaderZocl) + hdr.Value().wDataLen;
        if (payload.size() < need)
            return core::MakeError(
                std::format("InvSocialListData[13,20]: truncated entries ({} < {} bytes)", payload.size(), need));
        ev.action = ItemArrangementEvent::Action::SocialListData;
        ev.tableCode = hdr.Value().byType;
        ev.flagOrState = hdr.Value().byState;
        ev.page = hdr.Value().byPage;
        const auto listRes = DecodeSocialEntries(
            payload.subspan(sizeof(wire::InvSocialListDataHeaderZocl), hdr.Value().wDataLen), ev.socialEntries);
        if (!listRes) return listRes.GetError();
        return ev;
    }
    case wire::kSubInvGestureZocl:
    {
        const auto w = ReadExactStruct<wire::InvGestureBroadcastZocl>(payload, "InvGesture[13,23]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::GestureBroadcast;
        ev.serial32 = w.Value().dwPlayerSerial;
        ev.flagOrState = w.Value().byGestureId;
        return ev;
    }
    case wire::kSubInvSocialStatusZocl:
        return MakeByteEvent(ItemArrangementEvent::Action::SocialStatus, subType, payload,
                             "InvSocialStatus[13,24]", false);
    case wire::kSubInvTargetInfoRes:
    {
        const auto w = ReadExactStruct<wire::InvTargetInfoResZocl>(payload, "InvTargetInfo[13,27]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::TargetInfoResult;
        ev.errCode = w.Value().byErr;
        ev.flagOrState = w.Value().bKeeper;
        ev.objId = w.Value().byObjId;
        ev.serial32 = w.Value().dwSerial;
        ev.hpRate10k = w.Value().wHpRate10k;
        ev.hpRatio = static_cast<float>(w.Value().wHpRate10k) / 10000.0f;
        ev.tableCode = w.Value().byFlag9;
        ev.page = w.Value().byFlag10;
        return ev;
    }
    case wire::kSubInvTargetHpUpdateZocl:
    {
        const auto w = ReadExactStruct<wire::InvTargetHpUpdateZocl>(payload, "InvTargetHpUpdate[13,29]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::TargetHpUpdate;
        ev.objId = w.Value().byObjId;
        ev.serial32 = w.Value().dwSerial;
        ev.hpRate10k = w.Value().wHpRate10k;
        ev.hpRatio = static_cast<float>(w.Value().wHpRate10k) / 10000.0f;
        return ev;
    }
    case wire::kSubInvChipHudShowZocl:
    {
        const auto w = ReadExactStruct<wire::InvChipHudShowZocl>(payload, "InvChipHudShow[13,33]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::ChipHudShow;
        for (std::size_t i = 0; i < 3; ++i)
            ev.chipHpRatios[i] = static_cast<float>(w.Value().wChipHp10k[i]) / 10000.0f;
        return ev;
    }
    case wire::kSubInvChipHudHideZocl:
        ev.action = ItemArrangementEvent::Action::ChipHudHide;
        return ev;
    case wire::kSubInvPvpRankZocl:
        return DecodeRankBoard<wire::InvPvpRankBoardZocl, wire::InvPvpRankEntryZocl>(
            ItemArrangementEvent::Action::PvpRankBoard, subType, payload, "InvPvpRank[13,38]",
            &ItemArrangementEvent::pvpRanks, &ItemArrangementEvent::selfPvpRank);
    case wire::kSubInvRaceRankZocl:
        return DecodeRankBoard<wire::InvRaceRankBoardZocl, wire::InvRaceRankEntryZocl>(
            ItemArrangementEvent::Action::RaceRankBoard, subType, payload, "InvRaceRank[13,40]",
            &ItemArrangementEvent::raceRanks, &ItemArrangementEvent::selfRaceRank);
    case wire::kSubInvRankVersionZocl:
    {
        const auto w = ReadExactStruct<wire::InvRankVersionZocl>(payload, "InvRankVersion[13,41]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::RankVersion;
        ev.version = w.Value().dwVersion;
        ev.tab = w.Value().byTab;
        return ev;
    }
    case wire::kSubInvTargetBuffsZocl:
        return DecodeTargetBuffsPacket(ItemArrangementEvent::Action::TargetBuffs, subType, payload, false,
                                       "InvTargetBuffs[13,100]");
    case wire::kSubInvTargetBuffsExZocl:
        return DecodeTargetBuffsPacket(ItemArrangementEvent::Action::TargetBuffsEx, subType, payload, true,
                                       "InvTargetBuffsEx[13,112]");
    case wire::kSubInvRaceCouncilZocl:
    {
        const auto w = ReadExactStruct<wire::InvRaceCouncilZocl>(payload, "InvRaceCouncil[13,101]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::RaceCouncil;
        ev.councilNames[0] = ReadTrimmedFixedString(w.Value().szPatriarch, sizeof(w.Value().szPatriarch));
        for (std::size_t i = 0; i < 4; ++i)
        {
            ev.councilNames[1u + i] = ReadTrimmedFixedString(w.Value().szArchons[i], sizeof(w.Value().szArchons[i]));
            ev.councilNames[5u + i] =
                ReadTrimmedFixedString(w.Value().szArchonGuilds[i], sizeof(w.Value().szArchonGuilds[i]));
            ev.councilNames[9u + i] =
                ReadTrimmedFixedString(w.Value().szSubLeaders[i], sizeof(w.Value().szSubLeaders[i]));
        }
        return ev;
    }
    case wire::kSubInvTaxPoolZocl:
    {
        const auto hdr = ReadExactStruct<wire::InvTaxPoolHeaderZocl>(payload, "InvTaxPool[13,102]");
        if (!hdr) return hdr.GetError();
        ev.action = ItemArrangementEvent::Action::TaxPool;
        ev.taxPool = hdr.Value().qwTaxPool;
        if (payload.size() > sizeof(wire::InvTaxPoolHeaderZocl))
        {
            const auto tail = payload.subspan(sizeof(wire::InvTaxPoolHeaderZocl));
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(tail.data()), tail.size());
        }
        return ev;
    }
    case wire::kSubInvPatriarchNoticesZocl:
    {
        const auto w = ReadExactStruct<wire::InvPatriarchNoticesZocl>(payload, "InvPatriarchNotices[13,105]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PatriarchNotices;
        for (std::size_t i = 0; i < 10; ++i)
            ev.notices[i] = ReadTrimmedFixedString(w.Value().notices[i], sizeof(w.Value().notices[i]));
        return ev;
    }
    case wire::kSubInvBeaconAddZocl:
    {
        const auto w = ReadExactStruct<wire::InvBeaconAddZocl>(payload, "InvBeaconAdd[13,107]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::BeaconAdd;
        ev.errCode = w.Value().byErr;
        ev.flagOrState = w.Value().byMarkType;
        ev.tableCode = w.Value().byFlag2;
        ev.objId = w.Value().byObjId;
        ev.serial32 = w.Value().dwSerial;
        ev.position = {w.Value().fPos[0], w.Value().fPos[1], w.Value().fPos[2]};
        return ev;
    }
    case wire::kSubInvBeaconDelZocl:
        return MakeByteEvent(ItemArrangementEvent::Action::BeaconDelete, subType, payload,
                             "InvBeaconDel[13,109]", false);
    case wire::kSubInvBeaconUpdateZocl:
    {
        const auto w = ReadExactStruct<wire::InvBeaconUpdateZocl>(payload, "InvBeaconUpdate[13,110]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::BeaconUpdate;
        ev.flagOrState = w.Value().byMarkType;
        ev.tableCode = w.Value().byFlag1;
        ev.objId = w.Value().byObjId;
        ev.serial32 = w.Value().dwSerial;
        ev.position = {w.Value().fPos[0], w.Value().fPos[1], w.Value().fPos[2]};
        return ev;
    }
    case wire::kSubInvSpecialNoticeZocl:
        return MakeTailStringEvent(ItemArrangementEvent::Action::SpecialNotice, subType, payload,
                                   "InvSpecialNotice[13,111]");
    case wire::kSubInvMinimapPingZocl:
    {
        const auto w = ReadExactStruct<wire::InvMinimapPingZocl>(payload, "InvMinimapPing[13,114]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::MinimapPing;
        ev.errCode = w.Value().byErr;
        ev.flagOrState = w.Value().byPingType;
        ev.tableCode = w.Value().byFlag2;
        ev.page = w.Value().byFlag3;
        ev.position = {w.Value().fPos[0], w.Value().fPos[1], w.Value().fPos[2]};
        return ev;
    }
    case wire::kSubInvPatriarchCandidateZocl:
        return MakeTailStringEvent(ItemArrangementEvent::Action::PatriarchCandidate, subType, payload,
                                   "InvPatriarchCandidate[13,116]");
    case wire::kSubInvPatriarchVoteCastZocl:
    {
        const auto w = ReadExactStruct<wire::InvPatriarchVoteCastZocl>(payload, "InvPatriarchVoteCast[13,117]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PatriarchVoteCast;
        ev.flagOrState = w.Value().byRace;
        ev.serial32 = w.Value().dwParam;
        return ev;
    }
    case wire::kSubInvPatriarchTaxZocl:
    {
        const auto w = ReadExactStruct<wire::InvPatriarchTaxZocl>(payload, "InvPatriarchTax[13,119]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PatriarchTax;
        ev.flagOrState = w.Value().byParam0;
        ev.tab = w.Value().byParam1;
        return ev;
    }
    case wire::kSubInvPatriarchVoteRes:
    {
        const auto w = ReadExactStruct<wire::InvPatriarchVoteResZocl>(payload, "InvPatriarchVoteRes[13,121]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PatriarchVoteResult;
        ev.errCode = w.Value().byErr;
        ev.flagOrState = w.Value().byCandidateIdx;
        return ev;
    }
    case wire::kSubInvPatriarchResultZocl:
    {
        const auto w = ReadExactStruct<wire::InvPatriarchResultZocl>(payload, "InvPatriarchResult[13,122]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PatriarchResult;
        ev.flagOrState = w.Value().byResult;
        ev.tableCode = w.Value().byVal1;
        ev.page = w.Value().byVal2;
        ev.serial32 = w.Value().dwVal3;
        return ev;
    }
    case wire::kSubInvWarRatioZocl:
    {
        const auto w = ReadExactStruct<wire::InvWarRatioZocl>(payload, "InvWarRatio[13,123]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::WarRatio;
        ev.warLeftMax = w.Value().byLeftMax;
        ev.warLeftCur = w.Value().byLeftCur;
        ev.warRightMax = w.Value().dwRightMax;
        ev.warRightCur = w.Value().dwRightCur;
        return ev;
    }
    case wire::kSubInvPvpStatsZocl:
    {
        const auto w = ReadExactStruct<wire::InvPvpStatsZocl>(payload, "InvPvpStats[13,124]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PvpStats;
        ev.kills = w.Value().dwKills;
        ev.deaths = w.Value().dwDeaths;
        ev.pvpPoints = w.Value().dPvpPt;
        ev.tempPoints = w.Value().dTempPt;
        return ev;
    }
    case wire::kSubInvPvpStatsHideZocl:
        ev.action = ItemArrangementEvent::Action::PvpStatsHide;
        return ev;
    case wire::kSubInvPvpPointDeltaZocl:
    {
        const auto w = ReadExactStruct<wire::InvPvpPointDeltaZocl>(payload, "InvPvpPointDelta[13,126]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::PvpPointDelta;
        ev.serial32 = w.Value().dwSerial;
        ev.deltaPoints = w.Value().dDeltaPt;
        return ev;
    }
    case wire::kSubUiLockCreateRes:
    {
        const auto w = ReadExactStruct<wire::UiLockCreateResZocl>(payload, "UiLockCreateRes[13,128]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::UiLockCreateResult;
        ev.errCode = w.Value().byErr;
        ev.hintIdx = w.Value().byHintIdx;
        return ev;
    }
    case wire::kSubUiLockCertifyRes:
    {
        const auto w = ReadExactStruct<wire::UiLockCertifyResZocl>(payload, "UiLockCertifyRes[13,130]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::UiLockCertifyResult;
        ev.errCode = w.Value().byErr;
        ev.failCount = w.Value().byFailCount;
        return ev;
    }
    case wire::kSubUiLockChangePwRes:
        return MakeByteEvent(ItemArrangementEvent::Action::UiLockChangePwResult, subType, payload,
                             "UiLockChangePwRes[13,132]", true);
    case wire::kSubUiLockInformZocl:
    {
        const auto w = ReadExactStruct<wire::UiLockInformZocl>(payload, "UiLockInform[13,133]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::UiLockInform;
        ev.hasLock = (w.Value().bHasLock != 0);
        ev.failCount = w.Value().byFailCount;
        ev.hintIdx = w.Value().byHintIdx;
        ev.hintFailCount = w.Value().byHintFailCount;
        return ev;
    }
    case wire::kSubUiLockForgetPwRes:
    {
        if (payload.size() >= 2u && payload[0] != 0 && payload.size() < sizeof(wire::UiLockForgetPwResZocl))
        {
            ev.action = ItemArrangementEvent::Action::UiLockForgetPwResult;
            ev.errCode = payload[0];
            ev.hintFailCount = payload[1];
            return ev;
        }
        const auto w = ReadExactStruct<wire::UiLockForgetPwResZocl>(payload, "UiLockForgetPwRes[13,135]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::UiLockForgetPwResult;
        ev.errCode = w.Value().byErr;
        ev.hintFailCount = w.Value().byHintFailCount;
        ev.recoveredPassword = ReadTrimmedFixedString(w.Value().szPassword, sizeof(w.Value().szPassword));
        return ev;
    }
    case wire::kSubUiLockResetHintRes:
    {
        const auto w = ReadExactStruct<wire::UiLockResetHintResZocl>(payload, "UiLockResetHintRes[13,137]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::UiLockResetHintResult;
        ev.errCode = w.Value().byErr;
        ev.hintFailCount = w.Value().byHintFailCount;
        return ev;
    }
    case wire::kSubInvFatigueStateZocl:
    case wire::kSubInvFatigueStateAltZocl:
    {
        const auto w = ReadExactStruct<wire::InvFatigueStateZocl>(payload, "InvFatigueState[13,143/144]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::FatigueState;
        ev.flagOrState = w.Value().byState;
        ev.tableCode = w.Value().byFlag4;
        ev.version = w.Value().dwVal6;
        ev.remainSec = w.Value().dwVal10;
        return ev;
    }
    case wire::kSubInvBonusTimeZocl:
    {
        const auto w = ReadExactStruct<wire::InvBonusTimeZocl>(payload, "InvBonusTime[13,146]");
        if (!w) return w.GetError();
        ev.action = ItemArrangementEvent::Action::BonusTime;
        ev.flagOrState = static_cast<std::uint8_t>(w.Value().bDone != 0 ? 1u : 0u);
        ev.remainSec = w.Value().dwRemainSec;
        return ev;
    }
    case wire::kSubInvBonusNoticeZocl:
        return MakeByteEvent(ItemArrangementEvent::Action::BonusNotice, subType, payload,
                             "InvBonusNotice[13,147]", true);
    case wire::kSubInvUpgradeBroadcastZocl:
    {
        const auto hdr = ReadExactStruct<wire::InvUpgradeBroadcastHeaderZocl>(payload, "InvUpgradeBroadcast[13,149]");
        if (!hdr) return hdr.GetError();
        ev.action = ItemArrangementEvent::Action::UpgradeBroadcast;
        ev.flagOrState = hdr.Value().byKind;
        ev.tableCode = hdr.Value().byTableCode;
        ev.itemIndex = hdr.Value().wItemIdx;
        ev.upgradeLevel = hdr.Value().byUpgradeLv;
        ev.serial32 = hdr.Value().dwPlayerSerial;
        if (payload.size() > sizeof(wire::InvUpgradeBroadcastHeaderZocl))
        {
            const auto tail = payload.subspan(sizeof(wire::InvUpgradeBroadcastHeaderZocl));
            ev.text = ReadTrimmedFixedString(reinterpret_cast<const char*>(tail.data()), tail.size());
        }
        return ev;
    }
    default:
        return core::MakeError(std::format("ItemArrangement[13,{}]: unknown subType", subType));
    }
}
} // namespace synaptix::net
