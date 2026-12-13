#include "core/Purifier.h"
#include "net/CryptFrame.h"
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

template <class T> std::span<const std::uint8_t> SpanOfWave11(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

struct Wave11LoopbackChannel
{
    std::deque<std::uint8_t> c2s;
    std::deque<std::uint8_t> s2c;
    bool open = true;
};

class Wave11ClientTx final : public ITransport
{
public:
    explicit Wave11ClientTx(std::shared_ptr<Wave11LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave11LoopbackChannel> ch_;
};

class Wave11ServerTx
{
public:
    explicit Wave11ServerTx(std::shared_ptr<Wave11LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave11LoopbackChannel> ch_;
};
} // namespace

SYN_TEST(PacketCodecs, Wave11EncodersAndSentinelInitializers)
{
    // 1. Sentinel initializers (sub_567BA0 24-slot=-1, sub_585E40 EventSelectReward=-1)
    const auto combineInit = MakeDefaultItemCombineSlotState();
    SYN_CHECK_EQ(combineInit.active, 0u);
    SYN_CHECK_EQ(combineInit.slots[0], -1);
    SYN_CHECK_EQ(combineInit.slots[23], -1);

    const auto rewardInit = MakeDefaultEventSelectRewardRequest();
    SYN_CHECK_EQ(rewardInit.itemIdx, 0xFFFFFFFFu);
    SYN_CHECK_EQ(rewardInit.parts[0], 0xFFu);
    SYN_CHECK_EQ(rewardInit.parts[4], 0xFFu);

    // 2. [27, 19] GuildLegacyManage (sub_58F5A0 / sub_58F780 — 19 + textLen bytes)
    const auto gmNoText = EncodeGuildLegacyManageRequest(GuildLegacyManageCommand{4u, {10u, 20u, 30u, 40u}, ""});
    SYN_REQUIRE(gmNoText.Ok());
    SYN_CHECK_EQ(gmNoText.Value().size(), 19u);
    wire::GuildLegacyManageHeaderClzo gmHdr{};
    std::memcpy(&gmHdr, gmNoText.Value().data(), sizeof(gmHdr));
    SYN_CHECK_EQ(gmHdr.opCode, 4u);
    SYN_CHECK_EQ(gmHdr.params[0], 10u);
    SYN_CHECK_EQ(gmHdr.params[3], 40u);
    SYN_CHECK_EQ(gmHdr.textLen, 0u);

    const auto gmText = EncodeGuildLegacyManageRequest(GuildLegacyManageCommand{1u, {7u, 0u, 0u, 0u}, "AllyNote"});
    SYN_REQUIRE(gmText.Ok());
    SYN_CHECK_EQ(gmText.Value().size(), 19u + 8u);
    SYN_CHECK(!EncodeGuildLegacyManageRequest(GuildLegacyManageCommand{1u, {}, std::string(65u, 'g')}).Ok());

    // 3. [27, 13] GuildApplierDecision (sub_58EA50 — 5 bytes)
    const auto applierWire = EncodeGuildApplierDecisionRequest(1u, 0x11223344u);
    SYN_CHECK_EQ(applierWire.size(), sizeof(wire::GuildApplierDecisionClzo));
    wire::GuildApplierDecisionClzo applierStruct{};
    std::memcpy(&applierStruct, applierWire.data(), sizeof(applierStruct));
    SYN_CHECK_EQ(applierStruct.decision, 1u);
    SYN_CHECK_EQ(applierStruct.applierSerial, 0x11223344u);

    // 4. [2, 17/18/19] ChatChannelExtended w/ Purifier (sub_5A7180/sub_5A7360/sub_5A7540 — 2 + len bytes)
    synaptix::core::Purifier purifier;
    purifier.AddBannedWord("badword");
    const auto chatOk = EncodeChatChannelExtendedRequest("say badword here", &purifier);
    SYN_REQUIRE(chatOk.Ok());
    SYN_CHECK_EQ(chatOk.Value()[0], static_cast<std::uint8_t>(chatOk.Value().size() - 2u));
    SYN_CHECK_EQ(chatOk.Value().back(), 0u);
    const std::string chatBody(reinterpret_cast<const char*>(chatOk.Value().data() + 1u), chatOk.Value()[0]);
    SYN_CHECK(chatBody.find("badword") == std::string::npos);
    SYN_CHECK(!EncodeChatChannelExtendedRequest(std::string(255u, 'c')).Ok());

    // 5. [7, 11] EquipEmbellish (sub_565020/sub_565090 — 6 bytes)
    const auto embWire = EncodeEquipEmbellishRequest(2u, 0x101u, 0x202u);
    SYN_CHECK_EQ(embWire.size(), sizeof(wire::EquipEmbellishRequestClzo));
    wire::EquipEmbellishRequestClzo embStruct{};
    std::memcpy(&embStruct, embWire.data(), sizeof(embStruct));
    SYN_CHECK_EQ(embStruct.storageCode, 2u);
    SYN_CHECK_EQ(embStruct.slotIndexA, 0x101u);
    SYN_CHECK_EQ(embStruct.slotIndexB, 0x202u);

    // 6. [17, 99] AssistBulletSkill (sub_57F260 — 16B) & [17, 102] AssistRuneSkill (sub_57F4C0 — 14B)
    const auto bulWire = EncodeAssistBulletSkillRequest(0x44u, 1u, 0x12u, 0x9988u, {1u, 2u, 3u});
    SYN_CHECK_EQ(bulWire.size(), sizeof(wire::AssistBulletSkillReqClzo));
    const auto runeWire = EncodeAssistRuneSkillRequest(2u, 0x34u, 0x7766u, {4u, 5u, 6u});
    SYN_CHECK_EQ(runeWire.size(), sizeof(wire::AssistRuneSkillReqClzo));

    // 7. [14, 21] AutoMineTakeOre (sub_58A8B0 — 11 bytes)
    const auto mineWire = EncodeAutoMineTakeOreRequest(AutoMineTakeOreCommand{1u, 2u, 3u, 0x456u, 5u, 0u, 7u});
    SYN_CHECK_EQ(mineWire.size(), sizeof(wire::AutoMineTakeOreReqClzo));
    wire::AutoMineTakeOreReqClzo mineStruct{};
    std::memcpy(&mineStruct, mineWire.data(), sizeof(mineStruct));
    SYN_CHECK_EQ(mineStruct.srcItemIndex, 0x456u);
    SYN_CHECK_EQ(mineStruct.dstPad0, -1);
    SYN_CHECK_EQ(mineStruct.dstPad1, -1);

    // 8. [7, 28] ItemCombineMix (sub_567600 — 405 bytes = 0x195)
    const std::array<ItemCombineMaterialEntry, 2> mats{{{0u, 0x111u, 3u}, {0u, 0x222u, 5u}}};
    const auto mixOk = EncodeItemCombineMixRequest(0x50u, 0x90u, mats);
    SYN_REQUIRE(mixOk.Ok());
    SYN_CHECK_EQ(mixOk.Value().size(), sizeof(wire::ItemCombineMixReqClzo));
    std::vector<ItemCombineMaterialEntry> tooMany(101u);
    SYN_CHECK(!EncodeItemCombineMixRequest(1u, 1u, tooMany).Ok());
}

SYN_TEST(NetSession, Wave11ZoneSessionAllNewSenders)
{
    auto chan = std::make_shared<Wave11LoopbackChannel>();
    Wave11ClientTx clientTx(chan);
    Wave11ServerTx serverTx(chan);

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
    handoff.accountId = "w11user";
    handoff.accountSerial = 0xB1100u;
    handoff.accountSerialEcho = 0xB1100u;

    SYN_REQUIRE(session.BeginConnect(handoff, 1000u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    const wire::EnterWorldResultZone enterRes{0u, 0u, 0u};
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOfWave11(enterRes))));
    SYN_REQUIRE(session.Tick(1000u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    wire::RegedCharResultZone charList{};
    charList.charNum = 1u;
    std::memcpy(charList.regedList[0].avatorName, "Wave11Char", 11u);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5u);
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOfWave11(charList))));
    SYN_REQUIRE(session.Tick(1000u));
    SYN_REQUIRE(session.SelectCharacter(0u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    const wire::SelCharResultZone selRes{0u, 0u, 0xB1100u, 100u, 100u};
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOfWave11(selRes))));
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

    // Disable rate limit for rapid sequential test burst across 8 Wave 11 senders.
    session.SetOutboundRateLimit(false);

    SYN_REQUIRE(session.SendGuildLegacyManage(GuildLegacyManageCommand{4u, {1u, 2u, 3u, 4u}, "TaxUpdate"}));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeGuild);
    SYN_CHECK_EQ(msg.subType, wire::kSubGuildLegacyManageReq);
    SYN_CHECK_EQ(msg.payload.size(), 19u + 9u);

    const std::array<std::uint32_t, 2> appliers{0x101u, 0x202u};
    const auto applierCount = session.SendGuildApplierDecisions(1u, appliers);
    SYN_REQUIRE(applierCount.Ok());
    SYN_CHECK_EQ(applierCount.Value(), 2u);
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubGuildApplierDecisionReq);
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubGuildApplierDecisionReq);

    SYN_REQUIRE(session.SendChatChannelExtended(wire::kSubChatExtended18Req, "Sector rally"));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeChat);
    SYN_CHECK_EQ(msg.subType, wire::kSubChatExtended18Req);
    SYN_CHECK(!session.SendChatChannelExtended(99u, "invalid").Ok());

    SYN_REQUIRE(session.SendEquipEmbellish(1u, 0x55u, 0x66u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItem);
    SYN_CHECK_EQ(msg.subType, wire::kSubEquipEmbellishReq);
    SYN_CHECK_EQ(msg.payload.size(), 6u);

    SYN_REQUIRE(session.SendAssistBulletSkill(0x77u, 1u, 2u, 0x88u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeAssist);
    SYN_CHECK_EQ(msg.subType, wire::kSubAssistBulletSkillReq);
    SYN_CHECK_EQ(msg.payload.size(), 16u);

    SYN_REQUIRE(session.SendAssistRuneSkill(1u, 3u, 0x99u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeAssist);
    SYN_CHECK_EQ(msg.subType, wire::kSubAssistRuneSkillReq);
    SYN_CHECK_EQ(msg.payload.size(), 14u);

    SYN_REQUIRE(session.SendAutoMineTakeOre(AutoMineTakeOreCommand{1u, 0u, 2u, 10u, 4u, 0u, 1u}));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeResource);
    SYN_CHECK_EQ(msg.subType, wire::kSubAutoMineTakeOreReq);
    SYN_CHECK_EQ(msg.payload.size(), 11u);

    const std::array<ItemCombineMaterialEntry, 1> mats{{{0u, 0x33u, 2u}}};
    SYN_REQUIRE(session.SendItemCombineMix(0x11u, 0x22u, mats));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItem);
    SYN_CHECK_EQ(msg.subType, wire::kSubItemCombineMixReq);
    SYN_CHECK_EQ(msg.payload.size(), 0x195u);
}
