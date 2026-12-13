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
#include <variant>
#include <vector>

namespace
{
using namespace synaptix::net;

template <class T> std::span<const std::uint8_t> SpanOfWave7(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

struct Wave7LoopbackChannel
{
    std::deque<std::uint8_t> c2s;
    std::deque<std::uint8_t> s2c;
    bool open = true;
};

class Wave7ClientTx final : public ITransport
{
public:
    explicit Wave7ClientTx(std::shared_ptr<Wave7LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave7LoopbackChannel> ch_;
};

class Wave7ServerTx
{
public:
    explicit Wave7ServerTx(std::shared_ptr<Wave7LoopbackChannel> ch) : ch_(std::move(ch)) {}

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
    std::shared_ptr<Wave7LoopbackChannel> ch_;
};
} // namespace

SYN_TEST(PacketCodecs, Wave7All14LegacyPacketsRoundTripAndValidation)
{
    // 1. [1,7] MoveoutUserResult (sub_55AB50)
    const MoveoutUserEvent moIn{1u, 0x7F000001u, 27781u, 0xAABBCCDDu};
    const auto moWire = EncodeMoveoutUserResult(moIn);
    SYN_CHECK_EQ(moWire.size(), sizeof(wire::MoveoutUserResultZone));
    const auto moOut = DecodeMoveoutUserResult(moWire);
    SYN_REQUIRE(moOut.Ok());
    SYN_CHECK_EQ(moOut.Value().zonePort, 27781u);
    SYN_CHECK_EQ(moOut.Value().zoneKey, 0xAABBCCDDu);
    SYN_CHECK(!DecodeMoveoutUserResult(std::span<const std::uint8_t>(moWire).first(4u)).Ok());

    // 2. [1,16] ServerNotify (sub_55E910 — 6B live server & 2B compact)
    const auto snWire = EncodeServerNotify(2u, 0x0100007Fu);
    SYN_CHECK_EQ(snWire.size(), sizeof(wire::ServerNotifyZone));
    const auto snOut = DecodeServerNotify(snWire);
    SYN_REQUIRE(snOut.Ok());
    SYN_CHECK_EQ(snOut.Value().notifyCode, 2u);
    SYN_CHECK_EQ(snOut.Value().pushIp, 0x0100007Fu);
    const std::array<std::uint8_t, 2> snCompact{3u, 0u};
    const auto snCompactOut = DecodeServerNotify(snCompact);
    SYN_REQUIRE(snCompactOut.Ok());
    SYN_CHECK_EQ(snCompactOut.Value().notifyCode, 3u);
    SYN_CHECK(!DecodeServerNotify(std::span<const std::uint8_t>(snCompact).first(1u)).Ok());

    // 3. [1,21] NotArrangedCharList (sub_55BA70 / sub_534C00)
    const std::array<NotArrangedCharEntry, 2> unarrEntries{{
        {0x101u, 0u, 2u, 50000u, 300u, "MergeHeroA", "NovusOld", "BWF0"},
        {0x102u, 1u, 4u, 80000u, 900u, "MergeHeroB", "SolusOld", "CSR0"},
    }};
    const auto unarrWire = EncodeNotArrangedCharList(unarrEntries);
    SYN_REQUIRE(unarrWire.Ok());
    SYN_CHECK_EQ(unarrWire.Value().size(), 1u + 2u * 69u);
    const auto unarrOut = DecodeNotArrangedCharList(unarrWire.Value());
    SYN_REQUIRE(unarrOut.Ok());
    SYN_REQUIRE(unarrOut.Value().entries.size() == 2u);
    SYN_CHECK_EQ(unarrOut.Value().entries[0].avatorName, std::string("MergeHeroA"));
    SYN_CHECK_EQ(unarrOut.Value().entries[1].worldName, std::string("SolusOld"));
    SYN_CHECK(!DecodeNotArrangedCharList(std::span<const std::uint8_t>(unarrWire.Value()).first(10u)).Ok());

    // 4. [1,22]/[1,23] AliveCharReq & AliveCharResult (sub_55BAD0 / sub_55BBD0 / sub_5353E0)
    const auto aliveReq = EncodeAliveCharRequest(1u, 0x102u, "RestoredHero", 1u);
    SYN_REQUIRE(aliveReq.Ok());
    SYN_CHECK_EQ(aliveReq.Value().size(), sizeof(wire::AliveCharRequestClzo));

    AliveCharResultEvent aliveIn{};
    aliveIn.retCode = 0u;
    aliveIn.serial = 0x55AAu;
    aliveIn.avatorName = "RestoredHero";
    aliveIn.recordNum = 0x102u;
    aliveIn.raceSexCode = 2u;
    aliveIn.slotIndex = 1u;
    aliveIn.classCode = "BWF0";
    aliveIn.level = 55u;
    aliveIn.dalant = 123456u;
    aliveIn.gold = 7890u;
    aliveIn.lookBits = 0x112233u;
    aliveIn.equipPart = {10, 20, 30, 40, 50, 60, -1, 80};
    aliveIn.equipUpgrade = {4, 5, 3, 2, 1, 7, 0, 6};
    aliveIn.lastConnTime = 99887766u;
    const auto aliveWire = EncodeAliveCharResult(aliveIn);
    SYN_REQUIRE(aliveWire.Ok());
    SYN_CHECK_EQ(aliveWire.Value().size(), sizeof(wire::AliveCharResultZone));
    const auto aliveOut = DecodeAliveCharResult(aliveWire.Value());
    SYN_REQUIRE(aliveOut.Ok());
    SYN_CHECK_EQ(aliveOut.Value().serial, 0x55AAu);
    SYN_CHECK_EQ(aliveOut.Value().avatorName, std::string("RestoredHero"));
    SYN_CHECK_EQ(aliveOut.Value().recordNum, 0x102u);
    SYN_CHECK_EQ(aliveOut.Value().level, 55u);
    SYN_CHECK_EQ(aliveOut.Value().equipUpgrade[5], 7u);
    SYN_CHECK_EQ(aliveOut.Value().lastConnTime, 99887766u);
    const std::uint8_t aliveErrByte = 5u;
    const auto aliveErr = DecodeAliveCharResult(SpanOfWave7(aliveErrByte));
    SYN_REQUIRE(aliveErr.Ok());
    SYN_CHECK_EQ(aliveErr.Value().retCode, 5u);

    // 5. [3,10] ForceDownloadResult (sub_55D700)
    const ForceDownloadEvent forceIn{0u, {{12u, 4500u, {}}, {34u, 9100u, {}}}};
    const auto forceWire = EncodeForceDownloadResult(forceIn);
    SYN_CHECK_EQ(forceWire.size(), 2u + 2u * 11u);
    const auto forceOut = DecodeForceDownloadResult(forceWire);
    SYN_REQUIRE(forceOut.Ok());
    SYN_REQUIRE(forceOut.Value().forces.size() == 2u);
    SYN_CHECK_EQ(forceOut.Value().forces[1].masteryCumul, 9100u);
    SYN_CHECK(!DecodeForceDownloadResult(std::span<const std::uint8_t>(forceWire).first(5u)).Ok());

    // 6. [3,14] UnitDownloadResult (sub_55DC10)
    UnitDownloadEntry uEntry{};
    uEntry.keySlot = 2u;
    uEntry.listSlotIndex = 1u;
    uEntry.frameCode = 1u;
    uEntry.hp = 45000u;
    uEntry.partCodes = {1u, 2u, 3u, 4u, 5u, 6u};
    uEntry.bullets[0] = {400u, 1000u};
    uEntry.pullingFee = 2500;
    uEntry.cutTime = 12345u;
    uEntry.booster = 80u;
    const std::array<UnitDownloadEntry, 1> unitArr{{uEntry}};
    const auto unitWire = EncodeUnitDownloadResult(unitArr);
    SYN_CHECK_EQ(unitWire.size(), 1u + 63u);
    const auto unitOut = DecodeUnitDownloadResult(unitWire);
    SYN_REQUIRE(unitOut.Ok());
    SYN_REQUIRE(unitOut.Value().units.size() == 1u);
    SYN_CHECK_EQ(unitOut.Value().units[0].hp, 45000u);
    SYN_CHECK_EQ(unitOut.Value().units[0].pullingFee, 2500);
    SYN_CHECK_EQ(unitOut.Value().units[0].booster, 80u);

    // 7. [3,15] AnimusDownloadResult (sub_55E010)
    const std::array<AnimusDownloadEntry, 2> animArr{{{0, 9876543210ull, 3200u, 1400u}, {3, 555ull, 1100u, 900u}}};
    const auto animWire = EncodeAnimusDownloadResult(animArr);
    SYN_CHECK_EQ(animWire.size(), 1u + 2u * 18u);
    const auto animOut = DecodeAnimusDownloadResult(animWire);
    SYN_REQUIRE(animOut.Ok());
    SYN_REQUIRE(animOut.Value().animuses.size() == 2u);
    SYN_CHECK_EQ(animOut.Value().animuses[0].exp, 9876543210ull);
    SYN_CHECK_EQ(animOut.Value().animuses[1].animusType, 3);

    // 8, 9, 10. [3,26] AnimusDestroy, [3,27] TowerDestroy, [3,39] PlayerMapOut
    const auto adOut = DecodeAnimusDestroy(EncodeAnimusDestroy(12u, 0x3333u, 1u));
    SYN_REQUIRE(adOut.Ok());
    SYN_CHECK_EQ(adOut.Value().kind, ObjectDestroyWave7Event::Kind::AnimusDestroy);
    SYN_CHECK_EQ(adOut.Value().serial, 0x3333u);

    const auto tdWire = EncodeTowerDestroy(19u, 0x4444u, 1u, 0x9999u);
    SYN_CHECK_EQ(tdWire.size(), sizeof(wire::TowerDestroyZocl));
    const auto tdOut = DecodeTowerDestroy(tdWire);
    SYN_REQUIRE(tdOut.Ok());
    SYN_CHECK_EQ(tdOut.Value().kind, ObjectDestroyWave7Event::Kind::TowerDestroy);
    SYN_CHECK_EQ(tdOut.Value().objIndex, 19u);
    SYN_CHECK_EQ(tdOut.Value().masterSerial, 0x9999u);

    const auto pmOut = DecodePlayerMapOut(EncodePlayerMapOut(6u, 0x5555u, 7u));
    SYN_REQUIRE(pmOut.Ok());
    SYN_CHECK_EQ(pmOut.Value().kind, ObjectDestroyWave7Event::Kind::PlayerMapOut);
    SYN_CHECK_EQ(pmOut.Value().mapCode, 7u);

    // 11. [3,45] LinkerDownloadResult (sub_55E270 — 157B live layout)
    LinkerDownloadEvent linkIn{};
    linkIn.linkCodes[0] = static_cast<std::uint16_t>((1u << 12) | 42u);
    linkIn.linkCodes[49] = 0xFFFFu;
    linkIn.linkLock = 0xE2u;
    linkIn.skillWin = {10u, 20u};
    linkIn.invenFlag = 1u;
    linkIn.invenWindow = {1u, 2u, 3u, 4u, 5u};
    const auto linkWire = EncodeLinkerDownloadResult(linkIn);
    SYN_CHECK_EQ(linkWire.size(), sizeof(wire::LinkerDownloadWire));
    const auto linkOut = DecodeLinkerDownloadResult(linkWire);
    SYN_REQUIRE(linkOut.Ok());
    SYN_CHECK_EQ(linkOut.Value().linkCodes[0], linkIn.linkCodes[0]);
    SYN_CHECK_EQ(linkOut.Value().linkLock, 0xE2u);
    SYN_CHECK_EQ(linkOut.Value().invenWindow[4], 5u);

    // 12. [3,50] MacroDownloadResult (sub_5579B0)
    MacroDownloadEvent macroIn{};
    macroIn.potionItems = {100u, 200u, 300u};
    macroIn.potionThresholds = {75u, 50u, 40u};
    macroIn.skillMacros[0] = 0x01020304u;
    macroIn.chatMacros[0][0] = "/p Hold the chip!";
    macroIn.chatMacros[1][4] = "/g Regroup HQ";
    const auto macroWire = EncodeMacroDownloadResult(macroIn);
    SYN_CHECK_EQ(macroWire.size(), sizeof(wire::MacroDownloadWire));
    const auto macroOut = DecodeMacroDownloadResult(macroWire);
    SYN_REQUIRE(macroOut.Ok());
    SYN_CHECK_EQ(macroOut.Value().potionThresholds[0], 75u);
    SYN_CHECK_EQ(macroOut.Value().chatMacros[0][0], std::string("/p Hold the chip!"));
    SYN_CHECK_EQ(macroOut.Value().chatMacros[1][4], std::string("/g Regroup HQ"));

    // 13. [3,55] AmpDownloadResult (sub_559AA0)
    const std::array<AmpDownloadEntry, 1> ampArr{{{3u, 5u, 777u, 2u}}};
    const auto ampWire = EncodeAmpDownloadResult(0x01u, ampArr);
    SYN_CHECK_EQ(ampWire.size(), 2u + 5u);
    const auto ampOut = DecodeAmpDownloadResult(ampWire);
    SYN_REQUIRE(ampOut.Ok());
    SYN_CHECK_EQ(ampOut.Value().ampFlags, 0x01u);
    SYN_REQUIRE(ampOut.Value().entries.size() == 1u);
    SYN_CHECK_EQ(ampOut.Value().entries[0].itemIndex, 777u);

    // 14. [4,7] AnimusMove (sub_59FA50 -> sub_59DD70 — 18B live layout w/ fSpeed)
    const AnimusMoveEvent amIn{0x8899u, {100.0f, 12.0f, -200.0f}, 145.0f, -180.0f, 4.5f};
    const auto amWire = EncodeAnimusMove(amIn);
    SYN_CHECK_EQ(amWire.size(), sizeof(wire::AnimusMoveZocl));
    const auto amOut = DecodeAnimusMove(amWire);
    SYN_REQUIRE(amOut.Ok());
    SYN_CHECK_EQ(amOut.Value().serial, 0x8899u);
    SYN_CHECK_EQ(amOut.Value().targetX, 145.0f);
    SYN_CHECK_EQ(amOut.Value().targetZ, -180.0f);
    SYN_CHECK_EQ(amOut.Value().speed, 4.5f);
}

SYN_TEST(ZoneSession, Wave7FullSessionDispatchAndStats)
{
    auto chan = std::make_shared<Wave7LoopbackChannel>();
    Wave7ClientTx clientTx(chan);
    Wave7ServerTx serverTx(chan);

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
    handoff.accountId = "w7user";
    handoff.accountSerial = 0x77777u;
    handoff.accountSerialEcho = 0x77777u;

    SYN_REQUIRE(session.BeginConnect(handoff, 1000u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    const wire::EnterWorldResultZone enterRes{0u, 0u, 0u};
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOfWave7(enterRes))));
    SYN_REQUIRE(session.Tick(1000u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));

    // CharListReceived + Unarranged Char [1,21] + SendAliveCharRequest [1,22] -> [1,23]
    wire::RegedCharResultZone charList{};
    charList.charNum = 1u;
    std::memcpy(charList.regedList[0].avatorName, "Wave7Char", 10u);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5u);
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOfWave7(charList))));
    SYN_REQUIRE(session.Tick(1000u));
    SYN_REQUIRE(session.State() == ZoneState::CharListReceived);

    const std::array<NotArrangedCharEntry, 1> unarr{{{0x42u, 0u, 0u, 1000u, 50u, "OldMerge", "OldSrv", "BWB0"}}};
    const auto unarrPayload = EncodeNotArrangedCharList(unarr);
    SYN_REQUIRE(unarrPayload.Ok());
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubNotArrangedChar, unarrPayload.Value())));
    SYN_REQUIRE(session.SendAliveCharRequest(0u, 0x42u, "OldMerge", 1u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeSystem);
    SYN_CHECK_EQ(msg.subType, wire::kSubAliveCharReq);

    AliveCharResultEvent aliveRes{};
    aliveRes.avatorName = "OldMerge";
    aliveRes.classCode = "BWB0";
    aliveRes.level = 45u;
    const auto alivePayload = EncodeAliveCharResult(aliveRes);
    SYN_REQUIRE(alivePayload.Ok());
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubAliveCharRes, alivePayload.Value())));
    SYN_REQUIRE(session.Tick(1005u));

    // Select character -> 10-packet burst -> FieldReady
    SYN_REQUIRE(session.SelectCharacter(0u));
    SYN_REQUIRE(serverTx.DrainFrame(srvDec, msg));
    const wire::SelCharResultZone selRes{0u, 0u, 0x77777u, 100u, 100u};
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOfWave7(selRes))));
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

    // Push all remaining 12 Wave 7 packet types onto the session + 1 truncated Wave 7 frame
    const auto mvOut = EncodeMoveoutUserResult(MoveoutUserEvent{1u, 0x0100007Fu, 27782u, 0x99u});
    const auto snOut = EncodeServerNotify(1u);
    const auto foOut = EncodeForceDownloadResult(ForceDownloadEvent{0u, {{7u, 1200u, {}}}});
    const std::array<UnitDownloadEntry, 1> units{{UnitDownloadEntry{0u, 1u, 1u, 12000u, {}, {}, {}, 100, 50u, 20u}}};
    const auto unOut = EncodeUnitDownloadResult(units);
    const std::array<AnimusDownloadEntry, 1> anims{{AnimusDownloadEntry{1, 5000ull, 2000u, 500u}}};
    const auto anOut = EncodeAnimusDownloadResult(anims);
    const auto adOut = EncodeAnimusDestroy(3u, 0x31u, 1u);
    const auto tdOut = EncodeTowerDestroy(4u, 0x41u, 1u, 0x77777u);
    const auto pmOut = EncodePlayerMapOut(6u, 0x51u, 2u);
    const auto lkOut = EncodeLinkerDownloadResult(LinkerDownloadEvent{});
    const auto mcOut = EncodeMacroDownloadResult(MacroDownloadEvent{});
    const std::array<AmpDownloadEntry, 1> amps{{AmpDownloadEntry{1u, 2u, 300u, 1u}}};
    const auto amOut = EncodeAmpDownloadResult(1u, amps);
    const auto mvAnim = EncodeAnimusMove(AnimusMoveEvent{0x31u, {10.0f, 5.0f, 20.0f}, 30.0f, 40.0f, 3.0f});
    const std::array<std::uint8_t, 2> badAnimMove{1u, 2u};

    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubMoveoutRes, mvOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubServerNotify, snOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubForceDownloadRes, foOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubUnitDownloadRes, unOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubAnimusDownloadRes, anOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubAnimusDestroy, adOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubTowerDestroy, tdOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubOtherMapOut, pmOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubLinkerDownloadRes, lkOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubMacroDownloadRes, mcOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubAmpDownloadRes, amOut)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubAnimusMove, mvAnim)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubAnimusMove, badAnimMove)));
    SYN_REQUIRE(session.Tick(1050u));

    SYN_CHECK(session.IsFieldReady());
    SYN_CHECK_EQ(session.Stats().unknownPacketsDropped, 0u);
    SYN_CHECK_EQ(session.Stats().malformedPacketsDropped, 1u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeSystem], 7u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeInit], 10u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeMove], 1u);

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    bool sawMoveout = false, sawNotify = false, sawUnarr = false, sawAlive = false;
    bool sawForce = false, sawUnit = false, sawAnimus = false, sawDestroy = false;
    bool sawLinker = false, sawMacro = false, sawAmp = false, sawAnimMove = false, sawRaw = false;
    int destroyKinds = 0;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* eMove = std::get_if<MoveoutUserEvent>(&ev.data))
            sawMoveout = (eMove->zonePort == 27782u);
        else if (const auto* eNot = std::get_if<ServerNotifyEvent>(&ev.data))
            sawNotify = (eNot->notifyCode == 1u);
        else if (const auto* eUn = std::get_if<NotArrangedCharListEvent>(&ev.data))
            sawUnarr = (!eUn->entries.empty() && eUn->entries[0].avatorName == "OldMerge");
        else if (const auto* eAl = std::get_if<AliveCharResultEvent>(&ev.data))
            sawAlive = (eAl->level == 45u);
        else if (const auto* eF = std::get_if<ForceDownloadEvent>(&ev.data))
            sawForce = (!eF->forces.empty() && eF->forces[0].itemIndex == 7u);
        else if (const auto* eU = std::get_if<UnitDownloadEvent>(&ev.data))
            sawUnit = (!eU->units.empty() && eU->units[0].hp == 12000u);
        else if (const auto* eAn = std::get_if<AnimusDownloadEvent>(&ev.data))
            sawAnimus = (!eAn->animuses.empty() && eAn->animuses[0].exp == 5000ull);
        else if (std::holds_alternative<ObjectDestroyWave7Event>(ev.data))
        {
            sawDestroy = true;
            ++destroyKinds;
        }
        else if (std::holds_alternative<LinkerDownloadEvent>(ev.data))
            sawLinker = true;
        else if (std::holds_alternative<MacroDownloadEvent>(ev.data))
            sawMacro = true;
        else if (const auto* eAmp = std::get_if<AmpDownloadEvent>(&ev.data))
            sawAmp = (!eAmp->entries.empty() && eAmp->entries[0].itemIndex == 300u);
        else if (const auto* eAm = std::get_if<AnimusMoveEvent>(&ev.data))
            sawAnimMove = (eAm->serial == 0x31u && eAm->targetX == 30.0f);
        else if (std::holds_alternative<RawZoneMessageEvent>(ev.data))
            sawRaw = true;
    }
    SYN_CHECK(sawMoveout);
    SYN_CHECK(sawNotify);
    SYN_CHECK(sawUnarr);
    SYN_CHECK(sawAlive);
    SYN_CHECK(sawForce);
    SYN_CHECK(sawUnit);
    SYN_CHECK(sawAnimus);
    SYN_CHECK(sawDestroy && destroyKinds == 3);
    SYN_CHECK(sawLinker);
    SYN_CHECK(sawMacro);
    SYN_CHECK(sawAmp);
    SYN_CHECK(sawAnimMove);
    SYN_CHECK(!sawRaw);
    session.Disconnect();
}
