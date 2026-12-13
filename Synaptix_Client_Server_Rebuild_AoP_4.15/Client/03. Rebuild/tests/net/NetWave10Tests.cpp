#include "net/CryptFrame.h"
#include "net/PacketCodecs.h"
#include "net/TcpTransport.h"
#include "net/WirePackets.h"
#include "net/ZoneSession.h"
#include "TestHarness.h"

#include <algorithm>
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

template <class T> std::span<const std::uint8_t> SpanOfWave10(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

struct Wave10LoopbackChannel
{
    std::deque<std::uint8_t> c2s;
    std::deque<std::uint8_t> s2c;
    bool open = true;
};

class Wave10ClientTx final : public ITransport
{
public:
    explicit Wave10ClientTx(std::shared_ptr<Wave10LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave10LoopbackChannel> ch_;
};

class Wave10ServerTx
{
public:
    explicit Wave10ServerTx(std::shared_ptr<Wave10LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave10LoopbackChannel> ch_;
};
} // namespace

SYN_TEST(PacketCodecs, Wave10ServerErrorsAndMultiWhisperParser)
{
    // 1. CNetMsgProcessor_Item / Economy / Store error table (sub_5714C0)
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(1u).stringId, 0x71Bu);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(8u).stringId, 0x722u);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(13u).stringId, 0x722u);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(15u).stringId, 0x76Fu);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(17u).stringId, 0x7ACu);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(20u).stringId, 0x8BFu);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(22u).stringId, 0u);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(23u).stringId, 0xB10u);
    SYN_CHECK_EQ(ResolveEconomyOrNpcError(24u).stringId, 0xC80u);
    SYN_CHECK(ResolveEconomyOrNpcError(24u).usesChannelChat);
    const auto econDef = ResolveEconomyOrNpcError(250u);
    SYN_CHECK_EQ(econDef.stringId, 0x728u);
    SYN_CHECK(econDef.formatWithCode);

    // 2. CNetMsgProcessor_Patriarch / Election error table (sub_598CC0)
    SYN_CHECK_EQ(ResolveElectionOrVoteError(0u).stringId, 0u);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(1u).stringId, 0x938u);
    SYN_CHECK(ResolveElectionOrVoteError(1u).formatWithCode);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(6u).stringId, 0x93Du);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(12u).stringId, 0x93Du);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(15u).stringId, 0x945u);
    SYN_CHECK(!ResolveElectionOrVoteError(15u).formatWithCode);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(18u).stringId, 0xCD9u);
    SYN_CHECK(ResolveElectionOrVoteError(18u).usesChannelChat);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(24u).stringId, 0xCDFu);
    SYN_CHECK(ResolveElectionOrVoteError(24u).usesChannelChat);
    SYN_CHECK_EQ(ResolveElectionOrVoteError(200u).stringId, 0xB73u);
    SYN_CHECK(ResolveElectionOrVoteError(200u).formatWithCode);

    // 3. Multi-target comma-delimited whisper parser (sub_4379F0) + 10-slot MRU history (sub_438040)
    const auto multi = ParseWhisperCommand("'Alice,Bob,Alice,CoraMage Rally at Crag!");
    SYN_REQUIRE(multi.Ok());
    SYN_CHECK(multi.Value().usedMultiTargetPrefix);
    SYN_REQUIRE(multi.Value().recipients.size() == 3u);
    SYN_CHECK_EQ(multi.Value().recipients[0], "Alice");
    SYN_CHECK_EQ(multi.Value().recipients[1], "Bob");
    SYN_CHECK_EQ(multi.Value().recipients[2], "CoraMage");
    SYN_CHECK_EQ(multi.Value().message, "Rally at Crag!");

    const auto fallback = ParseWhisperCommand("On my way", "Archon");
    SYN_REQUIRE(fallback.Ok());
    SYN_CHECK(!fallback.Value().usedMultiTargetPrefix);
    SYN_REQUIRE(fallback.Value().recipients.size() == 1u);
    SYN_CHECK_EQ(fallback.Value().recipients[0], "Archon");
    SYN_CHECK_EQ(fallback.Value().message, "On my way");

    SYN_CHECK(!ParseWhisperCommand("").Ok());
    SYN_CHECK(!ParseWhisperCommand("'Alice").Ok());
    SYN_CHECK(!ParseWhisperCommand("',, Hello").Ok());
    SYN_CHECK(!ParseWhisperCommand("'TooLongTargetName17 Hello").Ok());
    SYN_CHECK(!ParseWhisperCommand("Hello").Ok());

    std::vector<std::string> history;
    for (int i = 0; i < 12; ++i)
    {
        UpdateWhisperMruHistory(history, "Peer" + std::to_string(i));
    }
    UpdateWhisperMruHistory(history, "Peer5");
    SYN_CHECK_EQ(history.size(), kMaxWhisperHistoryEntries);
    SYN_CHECK_EQ(history.front(), "Peer2");
    SYN_CHECK_EQ(history.back(), "Peer11");
}

SYN_TEST(NetSession, Wave10ZoneSessionMultiWhisperDispatch)
{
    auto chan = std::make_shared<Wave10LoopbackChannel>();
    Wave10ClientTx clientTx(chan);
    Wave10ServerTx serverTx(chan);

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
    handoff.accountId = "w10user";
    handoff.accountSerial = 0xA1000u;
    handoff.accountSerialEcho = 0xA1000u;

    SYN_REQUIRE(session.BeginConnect(handoff, 1000u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    const wire::EnterWorldResultZone enterRes{0u, 0u, 0u};
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOfWave10(enterRes))));
    SYN_REQUIRE(session.Tick(1000u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    wire::RegedCharResultZone charList{};
    charList.charNum = 1u;
    std::memcpy(charList.regedList[0].avatorName, "Wave10Char", 11u);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5u);
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOfWave10(charList))));
    SYN_REQUIRE(session.Tick(1000u));
    SYN_REQUIRE(session.SelectCharacter(0u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    const wire::SelCharResultZone selRes{0u, 0u, 0xA1000u, 100u, 100u};
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOfWave10(selRes))));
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

    const auto sentCount = session.SendMultiWhisper("'BellLeader,AccTank Meet at Chip");
    SYN_REQUIRE(sentCount.Ok());
    SYN_CHECK_EQ(sentCount.Value(), 2u);

    std::vector<std::string> targets;
    for (int i = 0; i < 2; ++i)
    {
        SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
        SYN_CHECK_EQ(msg.type, wire::kTypeChat);
        SYN_CHECK_EQ(msg.subType, wire::kSubChatWhisperReq);
        SYN_REQUIRE(msg.payload.size() > 18u);
        const void* nul = std::memchr(msg.payload.data(), 0, 17u);
        const std::size_t nameLen =
            nul ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(nul) - msg.payload.data()) : 17u;
        targets.emplace_back(reinterpret_cast<const char*>(msg.payload.data()), nameLen);
    }
    SYN_CHECK_EQ(targets[0], "BellLeader");
    SYN_CHECK_EQ(targets[1], "AccTank");
}
