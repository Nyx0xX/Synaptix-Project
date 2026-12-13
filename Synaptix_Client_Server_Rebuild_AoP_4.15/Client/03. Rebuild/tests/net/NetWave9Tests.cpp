#include "net/CryptFrame.h"
#include "net/PacketCodecs.h"
#include "net/SecurityCheckWave9.h"
#include "net/TcpTransport.h"
#include "net/WirePackets.h"
#include "net/ZoneSession.h"
#include "TestHarness.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace
{
using namespace synaptix::net;

template <class T> std::span<const std::uint8_t> SpanOfWave9(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

struct Wave9LoopbackChannel
{
    std::deque<std::uint8_t> c2s;
    std::deque<std::uint8_t> s2c;
    bool open = true;
};

class Wave9ClientTx final : public ITransport
{
public:
    explicit Wave9ClientTx(std::shared_ptr<Wave9LoopbackChannel> ch) : ch_(std::move(ch)) {}

    synaptix::core::Result<void> Connect(std::uint32_t, std::uint16_t) override
    {
        ch_->open = true;
        return {};
    }
    void Close() noexcept override { ch_->open = false; }
    bool IsConnected() const noexcept override { return ch_->open; }
    synaptix::core::Result<void> Send(std::span<const std::uint8_t> bytes) override
    {
        if (!ch_->open)
            return synaptix::core::MakeError("closed");
        ch_->c2s.insert(ch_->c2s.end(), bytes.begin(), bytes.end());
        return {};
    }
    synaptix::core::Result<std::size_t> Receive(std::span<std::uint8_t> out) override
    {
        const std::size_t n = (std::min)(out.size(), ch_->s2c.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            out[i] = ch_->s2c.front();
            ch_->s2c.pop_front();
        }
        return n;
    }

private:
    std::shared_ptr<Wave9LoopbackChannel> ch_;
};

class Wave9ServerTx
{
public:
    explicit Wave9ServerTx(std::shared_ptr<Wave9LoopbackChannel> ch) : ch_(std::move(ch)) {}

    bool Send(std::span<const std::uint8_t> bytes)
    {
        if (!ch_->open)
            return false;
        ch_->s2c.insert(ch_->s2c.end(), bytes.begin(), bytes.end());
        return true;
    }

    bool DrainFrame(FrameStreamDecoder& dec, DecodedMessage& out)
    {
        if (!ch_->c2s.empty())
        {
            std::vector<std::uint8_t> raw(ch_->c2s.begin(), ch_->c2s.end());
            ch_->c2s.clear();
            dec.PushBytes(raw);
        }
        auto r = dec.NextMessage(out);
        return r.Ok() && r.Value();
    }

private:
    std::shared_ptr<Wave9LoopbackChannel> ch_;
};
} // namespace

SYN_TEST(PacketCodecs, Wave9ItemUseDeleteAndActorEffectSpawnCodecs)
{
    // 1. [7, 23] sub_5665C0 — item use/equip state removal
    const ItemDeleteUseEvent delIn{10u, 0x4567u};
    const auto delWire = EncodeItemDeleteUse(delIn);
    SYN_CHECK_EQ(delWire.size(), sizeof(wire::ItemDeleteUseZocl));
    const auto delOut = DecodeItemDeleteUse(delWire);
    SYN_REQUIRE(delOut.Ok());
    SYN_CHECK_EQ(delOut.Value().storageCode, 10u);
    SYN_CHECK_EQ(delOut.Value().itemSerial, 0x4567u);
    SYN_CHECK(!DecodeItemDeleteUse(std::span<const std::uint8_t>(delWire).first(2u)).Ok());

    // 2. [7, 58] sub_568700 — actor-targeted world effect spawn + localized notice modes
    ItemActorEffectSpawnEvent countIn{};
    countIn.combinedMode = 0x100u;
    countIn.countOrLevel = 19u;
    countIn.tableCode = 4u;
    countIn.itemIndex = 312u;
    countIn.actorSerial = 0x10203040u;
    countIn.actorName = "BellatoHero";
    countIn.announce = true;

    const auto countWire = EncodeItemActorEffectSpawn(countIn);
    SYN_REQUIRE(countWire.Ok());
    SYN_CHECK_EQ(countWire.Value().size(), sizeof(wire::ItemActorEffectSpawnZocl));
    const auto countOut = DecodeItemActorEffectSpawn(countWire.Value());
    SYN_REQUIRE(countOut.Ok());
    SYN_CHECK_EQ(countOut.Value().combinedMode, 0x100u);
    SYN_CHECK_EQ(countOut.Value().countOrLevel, 19u);
    SYN_CHECK_EQ(countOut.Value().actorSerial, 0x10203040u);
    SYN_CHECK_EQ(countOut.Value().actorName, "BellatoHero");
    SYN_CHECK_EQ(countOut.Value().effectType, wire::kItemActorSpawnEffectType);
    SYN_CHECK_EQ(countOut.Value().effectId, wire::kItemActorSpawnEffectId);
    SYN_CHECK(countOut.Value().noticeKind == ItemActorNoticeKind::CountNotice);
    SYN_CHECK_EQ(countOut.Value().noticeStringId, 0xAF3u);
    SYN_CHECK_EQ(countOut.Value().noticeChannel, 0u);

    ItemActorEffectSpawnEvent skillIn{};
    skillIn.combinedMode = 0x340u;
    skillIn.countOrLevel = 7u;
    skillIn.tableCode = 2u;
    skillIn.itemIndex = 50u;
    skillIn.extraItemIndex = 0x1111u;
    skillIn.skillOrForceIdx = 0x2222u;
    skillIn.actorSerial = 0x99887766u;
    skillIn.actorName = "CoraMage";
    skillIn.announce = true;
    const auto skillWire = EncodeItemActorEffectSpawn(skillIn);
    SYN_REQUIRE(skillWire.Ok());
    const auto skillOut = DecodeItemActorEffectSpawn(skillWire.Value());
    SYN_REQUIRE(skillOut.Ok());
    SYN_CHECK_EQ(skillOut.Value().combinedMode, 0x340u);
    SYN_CHECK_EQ(skillOut.Value().extraItemIndex, 0x1111u);
    SYN_CHECK_EQ(skillOut.Value().skillOrForceIdx, 0x2222u);
    SYN_CHECK(skillOut.Value().noticeKind == ItemActorNoticeKind::SkillGradeNotice);
    SYN_CHECK_EQ(skillOut.Value().noticeStringId, 0xC52u);
    SYN_CHECK_EQ(skillOut.Value().noticeChannel, 33u);

    skillIn.combinedMode = 0x640u;
    const auto genWire = EncodeItemActorEffectSpawn(skillIn);
    SYN_REQUIRE(genWire.Ok());
    const auto genOut = DecodeItemActorEffectSpawn(genWire.Value());
    SYN_REQUIRE(genOut.Ok());
    SYN_CHECK(genOut.Value().noticeKind == ItemActorNoticeKind::GeneralNotice);
    SYN_CHECK_EQ(genOut.Value().noticeStringId, 0xAF4u);
    SYN_CHECK_EQ(genOut.Value().noticeChannel, 33u);

    skillIn.announce = false;
    const auto quietWire = EncodeItemActorEffectSpawn(skillIn);
    SYN_REQUIRE(quietWire.Ok());
    const auto quietOut = DecodeItemActorEffectSpawn(quietWire.Value());
    SYN_REQUIRE(quietOut.Ok());
    SYN_CHECK(quietOut.Value().noticeKind == ItemActorNoticeKind::None);
    SYN_CHECK_EQ(quietOut.Value().noticeStringId, 0u);

    skillIn.actorName = std::string(17u, 'X');
    SYN_CHECK(!EncodeItemActorEffectSpawn(skillIn).Ok());
    SYN_CHECK(!DecodeItemActorEffectSpawn(std::span<const std::uint8_t>(countWire.Value()).first(30u)).Ok());
}

SYN_TEST(NetSession, Wave9ZoneSessionItemDispatchAndSecurityCheckVerifier)
{
    // A. ZoneSession dispatches [7, 23] and [7, 58] cleanly in FieldReady
    {
        auto chan = std::make_shared<Wave9LoopbackChannel>();
        Wave9ClientTx clientTx(chan);
        Wave9ServerTx serverTx(chan);

        ZoneSessionConfig cfg{};
        cfg.directEnterWorld = true;
        cfg.autoSelectChar = false;
        cfg.autoRequestShapes = false;
        ZoneSession session(clientTx, cfg);

        VcAes serverAes;
        serverAes.InitNativeServerKeys();
        FrameStreamDecoder srvDec(true, &serverAes);
        DecodedMessage msg{};

        DefaultSetData handoff{};
        handoff.masterKey = {0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u};
        handoff.accountId = "w9user";
        handoff.accountSerial = 0x99999u;
        handoff.accountSerialEcho = 0x99999u;

        SYN_REQUIRE(session.BeginConnect(handoff, 1000u));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

        const wire::EnterWorldResultZone enterRes{0u, 0u, 0u};
        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOfWave9(enterRes))));
        SYN_REQUIRE(session.Tick(1000u));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

        wire::RegedCharResultZone charList{};
        charList.charNum = 1u;
        std::memcpy(charList.regedList[0].avatorName, "Wave9Char", 10u);
        std::memcpy(charList.regedList[0].classCode, "BWB0", 5u);
        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOfWave9(charList))));
        SYN_REQUIRE(session.Tick(1000u));
        SYN_REQUIRE(session.SelectCharacter(0u));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

        const wire::SelCharResultZone selRes{0u, 0u, 0x99999u, 100u, 100u};
        SYN_REQUIRE(
            serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOfWave9(selRes))));
        SYN_REQUIRE(session.Tick(1010u));
        while (serverTx.DrainFrame(srvDec, msg))
        {
        }

        BaseDownloadState base{};
        base.retCode = 0u;
        base.mapIndex = 2u;
        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes, EncodeBaseDownloadResult(base))));
        SYN_REQUIRE(session.Tick(1010u));
        SYN_REQUIRE(session.IsFieldReady());

        const auto delPayload = EncodeItemDeleteUse(ItemDeleteUseEvent{0u, 0x2233u});
        ItemActorEffectSpawnEvent fxEv{};
        fxEv.combinedMode = 0x340u;
        fxEv.countOrLevel = 3u;
        fxEv.tableCode = 1u;
        fxEv.itemIndex = 77u;
        fxEv.extraItemIndex = 88u;
        fxEv.skillOrForceIdx = 99u;
        fxEv.actorSerial = 0x55443322u;
        fxEv.actorName = "AccSpec";
        fxEv.announce = true;
        const auto fxPayload = EncodeItemActorEffectSpawn(fxEv);
        SYN_REQUIRE(fxPayload.Ok());

        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubItemDeleteUseZocl, delPayload)));
        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubItemActorEffectSpawnZocl, fxPayload.Value())));
        SYN_REQUIRE(session.Tick(1020u));

        SYN_CHECK_EQ(session.Stats().malformedPacketsDropped, 0u);
        SYN_CHECK_EQ(session.Stats().unknownPacketsDropped, 0u);
        SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeItem], 2u);

        std::vector<ZoneEvent> events;
        session.DrainEvents(events);
        bool sawDel = false;
        bool sawFx = false;
        for (const auto& ev : events)
        {
            if (const auto* d = std::get_if<ItemDeleteUseEvent>(&ev.data))
            {
                sawDel = (d->storageCode == 0u && d->itemSerial == 0x2233u);
            }
            if (const auto* f = std::get_if<ItemActorEffectSpawnEvent>(&ev.data))
            {
                sawFx = (f->actorSerial == 0x55443322u && f->noticeStringId == 0xC52u && f->noticeChannel == 33u);
            }
        }
        SYN_CHECK(sawDel);
        SYN_CHECK(sawFx);
    }

    // B. SecurityCheckWave9 (sub_896FE0) — [101, *] & [102, 2/3]
    {
        SpeedHackSlotState slot{};
        slot.peerName = "peer1";
        const std::array<std::uint32_t, 4> keyA{0x10203040u, 0x50607080u, 0x90A0B0C0u, 0xD0E0F000u};
        const std::array<std::uint32_t, 4> keyBad{1u, 2u, 3u, 4u};
        const wire::SpeedChallengePayload wireKeyA{{keyA[0], keyA[1], keyA[2], keyA[3]}};
        const wire::SpeedChallengePayload wireKeyBad{{keyBad[0], keyBad[1], keyBad[2], keyBad[3]}};

        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeKeepAlive, wire::kSubKeepAliveReq, {}, 1000u) ==
                  SecurityVerdict::SendKeepAliveAck);
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeKeepAlive, wire::kSubKeepAliveAck2, {}, 1000u) ==
                  SecurityVerdict::KeepAliveOk);
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeKeepAlive, 99u, {}, 1000u) ==
                  SecurityVerdict::Ignored);

        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedChallenge,
                                                 SpanOfWave9(wireKeyA), 10000u) == SecurityVerdict::ChallengeStored);
        SYN_CHECK(slot.challengeActive);

        // Wrong key triggers "SH: peer1 (key)" disconnect
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedResponse,
                                                 SpanOfWave9(wireKeyBad), 15500u) ==
                  SecurityVerdict::DisconnectKeyMismatch);
        SYN_CHECK(slot.shouldDisconnect);
        SYN_CHECK_EQ(slot.diagnosticLog, "SH: peer1 (key)");

        // Fast response < 4500ms triggers "SH peer1 (T:4400) XX"
        ArmSpeedChallenge(slot, keyA, 20000u);
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedResponse,
                                                 SpanOfWave9(wireKeyA), 24400u) == SecurityVerdict::DisconnectFast);
        SYN_CHECK(slot.shouldDisconnect);
        SYN_CHECK_EQ(slot.diagnosticLog, "SH peer1 (T:4400) XX");

        // 6th strike inside [4700, 5000) logs "SH: peer1 (T:4800) O" without disconnecting
        slot.strikeCount = 0u;
        for (int i = 0; i < 5; ++i)
        {
            ArmSpeedChallenge(slot, keyA, 30000u);
            SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedResponse,
                                                     SpanOfWave9(wireKeyA), 34800u) == SecurityVerdict::Passed);
        }
        ArmSpeedChallenge(slot, keyA, 40000u);
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedResponse,
                                                 SpanOfWave9(wireKeyA), 44800u) == SecurityVerdict::GraceWarning);
        SYN_CHECK(!slot.shouldDisconnect);
        SYN_CHECK_EQ(slot.diagnosticLog, "SH: peer1 (T:4800) O");

        // Strike > 5 and < 4700ms triggers "SH: peer1 (T:4600) X" disconnect
        ArmSpeedChallenge(slot, keyA, 50000u);
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedResponse,
                                                 SpanOfWave9(wireKeyA), 54600u) == SecurityVerdict::DisconnectStrike);
        SYN_CHECK(slot.shouldDisconnect);
        SYN_CHECK_EQ(slot.diagnosticLog, "SH: peer1 (T:4600) X");

        // Healthy >= 5000ms passes & re-arms next challenge
        ArmSpeedChallenge(slot, keyA, 60000u);
        SYN_CHECK(EvaluateControlSecurityMessage(slot, wire::kTypeSpeedChallenge, wire::kSubSpeedResponse,
                                                 SpanOfWave9(wireKeyA), 65100u) == SecurityVerdict::Passed);
        SYN_CHECK(!slot.shouldDisconnect);
        SYN_CHECK(slot.issueNextChallenge);
        SYN_CHECK(!slot.challengeActive);
    }
}
