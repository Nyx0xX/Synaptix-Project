#include "net/CryptFrame.h"
#include "net/LoginClient.h"
#include "net/PacketCodecs.h"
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
#include <vector>

namespace
{
using namespace synaptix::net;

template <class T> std::span<const std::uint8_t> SpanOfWave8(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

struct Wave8LoopbackChannel
{
    std::deque<std::uint8_t> c2s;
    std::deque<std::uint8_t> s2c;
    bool open = true;
};

class Wave8ClientTx final : public ITransport
{
public:
    explicit Wave8ClientTx(std::shared_ptr<Wave8LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave8LoopbackChannel> ch_;
};

class Wave8ServerTx
{
public:
    explicit Wave8ServerTx(std::shared_ptr<Wave8LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave8LoopbackChannel> ch_;
};
} // namespace

SYN_TEST(PacketCodecs, Wave8All6LegacyC2SPacketsAndValidation)
{
    // 1. [3,37] InitMsg_PlayerRevivalRequest_clzo (sub_558910)
    const auto rev = EncodePlayerRevivalRequest();
    SYN_REQUIRE(rev.Ok());
    SYN_CHECK_EQ(rev.Value().size(), 0u);

    // 2. [21,9] AccountMsg_PushCloseRequest_cllo (sub_55A640 — 88B fixed layout)
    const auto pushOk = EncodePushCloseRequest("account50", "secret32");
    SYN_REQUIRE(pushOk.Ok());
    SYN_CHECK_EQ(pushOk.Value().size(), sizeof(wire::PushCloseRequestClo));
    wire::PushCloseRequestClo pushWire{};
    std::memcpy(&pushWire, pushOk.Value().data(), sizeof(pushWire));
    SYN_CHECK_EQ(std::string(pushWire.id), "account50");
    SYN_CHECK_EQ(std::string(pushWire.pw), "secret32");
    SYN_CHECK(!EncodePushCloseRequest("", "secret32").Ok());
    SYN_CHECK(!EncodePushCloseRequest(std::string(51u, 'a'), "secret32").Ok());
    SYN_CHECK(!EncodePushCloseRequest("account50", "").Ok());
    SYN_CHECK(!EncodePushCloseRequest("account50", std::string(33u, 'p')).Ok());

    // 3. [3,41] InitMsg_ExitWorldRequest_clzo (sub_55E850)
    const auto exitWorld = EncodeExitWorldRequest();
    SYN_REQUIRE(exitWorld.Ok());
    SYN_CHECK_EQ(exitWorld.Value().size(), 0u);

    // 4. [13,36] InitMsg_MacroRequest_clzo (sub_55F160 — 954B twin of MacroDownloadWire [3,50])
    MacroDownloadEvent macroIn{};
    macroIn.chatMacros[0][0] = "/party Ready!";
    macroIn.potionItems[0] = 0x1234u;
    const auto macroWire = EncodeInitMacroRequest(macroIn);
    SYN_REQUIRE(macroWire.Ok());
    SYN_CHECK_EQ(macroWire.Value().size(), sizeof(wire::MacroDownloadWire));
    const auto macroOut = DecodeMacroDownloadResult(macroWire.Value());
    SYN_REQUIRE(macroOut.Ok());
    SYN_CHECK_EQ(macroOut.Value().chatMacros[0][0], "/party Ready!");
    SYN_CHECK_EQ(macroOut.Value().potionItems[0], 0x1234u);

    // 5. [13,103] UIMsg_PatriarchShoutMsgLoadRequest_clzo (sub_55F3B0 — 66B)
    const auto shoutOk = EncodePatriarchShoutMsgLoadRequest(1u, "For the Bellato Empire");
    SYN_REQUIRE(shoutOk.Ok());
    SYN_CHECK_EQ(shoutOk.Value().size(), sizeof(wire::PatriarchShoutMsgLoadReqClzo));
    wire::PatriarchShoutMsgLoadReqClzo shoutWire{};
    std::memcpy(&shoutWire, shoutOk.Value().data(), sizeof(shoutWire));
    SYN_CHECK_EQ(shoutWire.flag, 1u);
    SYN_CHECK_EQ(std::string(shoutWire.message), "For the Bellato Empire");
    const auto shoutEmpty = EncodePatriarchShoutMsgLoadRequest(0u, "");
    SYN_REQUIRE(shoutEmpty.Ok());
    SYN_CHECK(!EncodePatriarchShoutMsgLoadRequest(1u, std::string(65u, 's')).Ok());

    // 6. [13,115] Patriarch candidate pledge (sub_55F4E0 / sub_55F6C0 — 20B + len<=1280)
    const auto pledgeOk = EncodePatriarchCandidatePledgeRequest(2u, "ArchonTest", "Tax reduction pledge");
    SYN_REQUIRE(pledgeOk.Ok());
    SYN_CHECK_EQ(pledgeOk.Value().size(), sizeof(wire::PatriarchPledgeHeaderClzo) + 20u);
    wire::PatriarchPledgeHeaderClzo pledgeHdr{};
    std::memcpy(&pledgeHdr, pledgeOk.Value().data(), sizeof(pledgeHdr));
    SYN_CHECK_EQ(pledgeHdr.mode, 2u);
    SYN_CHECK_EQ(pledgeHdr.pledgeLength, 20u);
    SYN_CHECK_EQ(std::string(pledgeHdr.characterName), "ArchonTest");
    const std::string decodedPledge(
        reinterpret_cast<const char*>(pledgeOk.Value().data() + sizeof(pledgeHdr)), pledgeHdr.pledgeLength);
    SYN_CHECK_EQ(decodedPledge, "Tax reduction pledge");

    const auto pledgeMax = EncodePatriarchCandidatePledgeRequest(
        1u, "ArchonMax", std::string(wire::kMaxPatriarchPledgeLength, 'P'));
    SYN_REQUIRE(pledgeMax.Ok());
    SYN_CHECK_EQ(pledgeMax.Value().size(), sizeof(wire::PatriarchPledgeHeaderClzo) + wire::kMaxPatriarchPledgeLength);

    SYN_CHECK(!EncodePatriarchCandidatePledgeRequest(1u, "", "ok").Ok());
    SYN_CHECK(!EncodePatriarchCandidatePledgeRequest(1u, std::string(17u, 'n'), "ok").Ok());
    SYN_CHECK(
        !EncodePatriarchCandidatePledgeRequest(1u, "ArchonTest", std::string(wire::kMaxPatriarchPledgeLength + 1u, 'P'))
             .Ok());
}

SYN_TEST(NetSession, Wave8LoginPushCloseAndZoneSessionSenders)
{
    // A. LoginClient::SendPushClose ([21,9]) including post-[21,4] duplicate-login rejection
    {
        auto chan = std::make_shared<Wave8LoopbackChannel>();
        Wave8ClientTx clientTx(chan);
        Wave8ServerTx serverTx(chan);
        LoginClient login(clientTx);
        FrameStreamDecoder srvDec(false, nullptr);
        DecodedMessage msg{};

        SYN_CHECK(!login.SendPushClose("w8user", "w8pass").Ok());
        SYN_REQUIRE(login.BeginConnect(0x0100007Fu, 10001u, "w8user", "w8pass", 0u, 0u, false));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeLogin);
        SYN_CHECK_EQ(msg.subType, wire::kSubLoginCryptKeyReq);

        const std::array<std::uint8_t, 2> keyPayload{1u, 3u};
        SYN_REQUIRE(serverTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginCryptKey, keyPayload)));
        SYN_REQUIRE(login.Pump());
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.subType, wire::kSubLoginAccountReq);

        // Simulate duplicate-login rejection ret=2 -> LoginClient becomes Failed, transport remains connected.
        const std::array<std::uint8_t, 5> dupLoginRes{2u, 0u, 0u, 0u, 0u};
        SYN_REQUIRE(serverTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginAccountRes, dupLoginRes)));
        SYN_CHECK(!login.Pump().Ok());
        SYN_CHECK(login.HasFailed());

        SYN_REQUIRE(login.SendPushClose("w8user", "w8pass"));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeLogin);
        SYN_CHECK_EQ(msg.subType, wire::kSubPushCloseReq);
        SYN_CHECK_EQ(msg.payload.size(), sizeof(wire::PushCloseRequestClo));
    }

    // B. ZoneSession Wave 8 senders ([3,37], [3,41], [13,36], [13,103], [13,115])
    {
        auto chan = std::make_shared<Wave8LoopbackChannel>();
        Wave8ClientTx clientTx(chan);
        Wave8ServerTx serverTx(chan);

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
        handoff.accountId = "w8user";
        handoff.accountSerial = 0x88888u;
        handoff.accountSerialEcho = 0x88888u;

        SYN_REQUIRE(session.BeginConnect(handoff, 1000u));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

        const wire::EnterWorldResultZone enterRes{0u, 0u, 0u};
        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOfWave8(enterRes))));
        SYN_REQUIRE(session.Tick(1000u));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

        wire::RegedCharResultZone charList{};
        charList.charNum = 1u;
        std::memcpy(charList.regedList[0].avatorName, "Wave8Char", 10u);
        std::memcpy(charList.regedList[0].classCode, "BWB0", 5u);
        SYN_REQUIRE(serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOfWave8(charList))));
        SYN_REQUIRE(session.Tick(1000u));
        SYN_REQUIRE(session.State() == ZoneState::CharListReceived);

        // Before FieldReady: SendPlayerRevival is blocked, SendExitWorld works.
        SYN_CHECK(!session.SendPlayerRevival().Ok());
        SYN_REQUIRE(session.SendExitWorld());
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeInit);
        SYN_CHECK_EQ(msg.subType, wire::kSubExitWorldReq);
        SYN_CHECK_EQ(msg.payload.size(), 0u);

        SYN_REQUIRE(session.SelectCharacter(0u));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        const wire::SelCharResultZone selRes{0u, 0u, 0x88888u, 100u, 100u};
        SYN_REQUIRE(
            serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOfWave8(selRes))));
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

        SYN_REQUIRE(session.SendPlayerRevival());
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeInit);
        SYN_CHECK_EQ(msg.subType, wire::kSubPlayerRevivalReq);
        SYN_CHECK_EQ(msg.payload.size(), 0u);

        MacroDownloadEvent macroEv{};
        macroEv.chatMacros[1][0] = "/macro wave8";
        SYN_REQUIRE(session.SendInitMacroSave(macroEv));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeInventory);
        SYN_CHECK_EQ(msg.subType, wire::kSubInitMacroReq);
        SYN_CHECK_EQ(msg.payload.size(), sizeof(wire::MacroDownloadWire));

        SYN_REQUIRE(session.SendPatriarchShoutMsgLoad(1u, "Race buff ready"));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeInventory);
        SYN_CHECK_EQ(msg.subType, wire::kSubPatriarchShoutMsgLoadReq);
        SYN_CHECK_EQ(msg.payload.size(), sizeof(wire::PatriarchShoutMsgLoadReqClzo));

        SYN_REQUIRE(session.SendPatriarchCandidatePledge(1u, "Wave8Char", "Vote for Archon"));
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeInventory);
        SYN_CHECK_EQ(msg.subType, wire::kSubPatriarchCandidatePledgeReq);
        SYN_CHECK_EQ(msg.payload.size(), sizeof(wire::PatriarchPledgeHeaderClzo) + 15u);
    }
}

SYN_TEST(PacketCodecs, Wave8ShowServerErrorMessageNdLanguageMappings)
{
    // 1. TransportShip (sub_5639A0)
    SYN_CHECK_EQ(ResolveTransportShipError(1u).stringId, 0x23Eu);
    SYN_CHECK_EQ(ResolveTransportShipError(28u).stringId, 0xF65u);
    SYN_CHECK_EQ(ResolveTransportShipError(100u).stringId, 0xF65u);
    SYN_CHECK_EQ(ResolveTransportShipError(29u).stringId, 0xF66u);
    const auto shipDef = ResolveTransportShipError(250u);
    SYN_CHECK_EQ(shipDef.stringId, 0x248u);
    SYN_CHECK(shipDef.formatWithCode);

    // 2. Dungeon (sub_565370) & RecallWarp (sub_568FE0)
    const auto dng17 = ResolveDungeonError(0x11u);
    SYN_CHECK_EQ(dng17.stringId, 0xAEAu);
    SYN_CHECK_EQ(dng17.argValue, 10u);
    const auto dng18 = ResolveDungeonError(0x12u);
    SYN_CHECK_EQ(dng18.stringId, 0xAEBu);
    SYN_CHECK(dng18.usesChannelChat);
    SYN_CHECK_EQ(ResolveDungeonError(0x2Du).stringId, 0x1059u);
    SYN_CHECK(ResolveDungeonError(0xFFu).formatWithCode);
    SYN_CHECK_EQ(ResolveDungeonError(0xFFu).stringId, 0xAEFu);

    SYN_CHECK_EQ(ResolveRecallWarpNotice(0u, 0u).stringId, 0xD7Eu);
    SYN_CHECK(ResolveRecallWarpNotice(0u, 0u).usesBindSpotArg);
    SYN_CHECK_EQ(ResolveRecallWarpNotice(1u, 0u).stringId, 0xD82u);
    SYN_CHECK(ResolveRecallWarpNotice(1u, 0u).usesBindSpotArg);
    SYN_CHECK_EQ(ResolveRecallWarpNotice(0u, 3u).stringId, 0x866u);
    SYN_CHECK_EQ(ResolveRecallWarpNotice(0u, 10u).stringId, 0x871u);
    SYN_CHECK(ResolveRecallWarpNotice(0u, 99u).formatWithCode);
    SYN_CHECK_EQ(ResolveRecallWarpNotice(0u, 99u).stringId, 0x27Bu);

    // 3. HSKQuest (sub_5899B0)
    SYN_CHECK_EQ(ResolveHskQuestError(1u).stringId, 0x4D4u);
    SYN_CHECK_EQ(ResolveHskQuestError(0xEu).stringId, 0u);
    SYN_CHECK_EQ(ResolveHskQuestError(0x12u).stringId, 0xA58u);
    SYN_CHECK_EQ(ResolveHskQuestError(0x21u).stringId, 0xF65u);
    SYN_CHECK(ResolveHskQuestError(0xFEu).formatWithCode);
    SYN_CHECK_EQ(ResolveHskQuestError(0xFEu).stringId, 0x4E0u);

    // 4. Unit (sub_574080)
    SYN_CHECK_EQ(ResolveUnitError(1u).stringId, 0x293u);
    SYN_CHECK(ResolveUnitError(1u).formatWithCode);
    SYN_CHECK_EQ(ResolveUnitError(31u).stringId, 0x9ACu);
    SYN_CHECK(!ResolveUnitError(31u).formatWithCode);
    SYN_CHECK_EQ(ResolveUnitError(39u).stringId, 0x1154u);
    SYN_CHECK_EQ(ResolveUnitError(100u).stringId, 0x2ADu);
    SYN_CHECK_EQ(ResolveUnitError(250u).stringId, 0x2AEu);

    // 5. ItemTrade (sub_57CA60) & ItemTradeReason (sub_57DBF0)
    SYN_CHECK_EQ(ResolveItemTradeError(1u).stringId, 0xB2Bu);
    SYN_CHECK_EQ(ResolveItemTradeError(200u).stringId, 0xC96u);
    SYN_CHECK(ResolveItemTradeError(200u).usesChannelChat);
    SYN_CHECK_EQ(ResolveItemTradeError(254u).stringId, 0u);

    const auto tradeReason = ResolveItemTradeReasonError(1u, 2u);
    SYN_CHECK_EQ(tradeReason.stringId, 0x7C8u);
    SYN_CHECK_EQ(tradeReason.argValue, 2u);
    SYN_CHECK_EQ(ResolveItemTradeReasonError(1u, 9u).argValue, 0u);
    SYN_CHECK(ResolveItemTradeReasonError(32u, 1u).usesChannelChat);
    SYN_CHECK(ResolveItemTradeReasonError(250u, 3u).formatWithCode);
    SYN_CHECK_EQ(ResolveItemTradeReasonError(250u, 3u).stringId, 0x7DCu);

    // 6. Guild (sub_594420)
    SYN_CHECK_EQ(ResolveGuildError(1u).stringId, 0x62Cu);
    const auto guildChan = ResolveGuildError(108u);
    SYN_CHECK_EQ(guildChan.stringId, 0x16B3u);
    SYN_CHECK(guildChan.usesChannelChat);
    SYN_CHECK_EQ(guildChan.argValue, 9u);
    SYN_CHECK_EQ(ResolveGuildError(208u).stringId, 0xA1Eu);
    SYN_CHECK(ResolveGuildError(254u).formatWithCode);
    SYN_CHECK_EQ(ResolveGuildError(254u).stringId, 0x64Eu);
}
