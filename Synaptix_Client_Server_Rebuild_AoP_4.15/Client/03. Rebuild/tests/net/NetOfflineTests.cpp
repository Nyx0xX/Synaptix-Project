#include "TestHarness.h"

#include "net/CryptFrame.h"
#include "net/DefaultSet.h"
#include "net/LoginClient.h"
#include "net/PacketCodecs.h"
#include "net/TcpTransport.h"
#include "net/VcAes.h"
#include "net/WirePackets.h"
#include "net/ZoneSession.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"
#include "world/SpatialGrid.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

using namespace synaptix::net;
using namespace synaptix::world;

namespace
{
template <class T>
std::vector<std::uint8_t> Pack(const T& obj)
{
    std::vector<std::uint8_t> out(sizeof(T));
    std::memcpy(out.data(), &obj, sizeof(T));
    return out;
}

template <class T>
std::span<const std::uint8_t> SpanOf(const T& obj) noexcept
{
    return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&obj), sizeof(T));
}

bool DrainPeerFrame(LoopbackPeerTransport& peer, FrameStreamDecoder& decoder, DecodedMessage& out)
{
    std::array<std::uint8_t, 8192> buf{};
    for (;;)
    {
        if (const auto next = decoder.NextMessage(out); next && next.Value())
        {
            return true;
        }
        const auto r = peer.Receive(buf);
        if (!r || r.Value() == 0)
        {
            return false;
        }
        decoder.PushBytes(std::span<const std::uint8_t>(buf.data(), r.Value()));
    }
}
} // namespace

SYN_TEST(NetOffline, VcAesZeroIvRoundTripAndTailLengths)
{
    VcAes clientAes;
    clientAes.InitNativeClientKeys();
    VcAes serverAes;
    serverAes.InitNativeServerKeys();

    VcAes symAes;
    const std::array<std::uint8_t, 24> rawKey{
        0x8Eu, 0x73u, 0xB0u, 0xF7u, 0xDAu, 0x0Eu, 0x64u, 0x52u,
        0xC8u, 0x10u, 0xF3u, 0x2Bu, 0x80u, 0x90u, 0x79u, 0xE5u,
        0x62u, 0xF8u, 0xEAu, 0xD2u, 0x52u, 0x2Cu, 0x6Bu, 0x7Bu,
    };
    symAes.SetKey(rawKey);

    for (std::size_t len = 1; len <= 64; ++len)
    {
        std::vector<std::uint8_t> plain(len);
        for (std::size_t i = 0; i < len; ++i)
        {
            plain[i] = static_cast<std::uint8_t>((i * 37u + 11u) & 0xFFu);
        }
        const std::size_t expectedCipherLen = ((len + kAesBlockSize - 1u) / kAesBlockSize) * kAesBlockSize;

        // C2S: client encrypts -> server decrypts
        std::vector<std::uint8_t> c2sCipher;
        SYN_CHECK_EQ(clientAes.EncryptCbcZeroIv(plain, c2sCipher), expectedCipherLen);
        SYN_CHECK_EQ(c2sCipher.size(), expectedCipherLen);
        std::vector<std::uint8_t> sDecrypted;
        SYN_REQUIRE(serverAes.DecryptCbcZeroIv(c2sCipher, sDecrypted));
        SYN_REQUIRE(sDecrypted.size() >= len);
        SYN_CHECK(std::equal(plain.begin(), plain.end(), sDecrypted.begin()));

        // S2C: server encrypts -> client decrypts
        std::vector<std::uint8_t> s2cCipher;
        SYN_CHECK_EQ(serverAes.EncryptCbcZeroIv(plain, s2cCipher), expectedCipherLen);
        std::vector<std::uint8_t> cDecrypted;
        SYN_REQUIRE(clientAes.DecryptCbcZeroIv(s2cCipher, cDecrypted));
        SYN_REQUIRE(cDecrypted.size() >= len);
        SYN_CHECK(std::equal(plain.begin(), plain.end(), cDecrypted.begin()));

        // Symmetric SetKey round-trip
        std::vector<std::uint8_t> symCipher;
        SYN_CHECK_EQ(symAes.EncryptCbcZeroIv(plain, symCipher), expectedCipherLen);
        std::vector<std::uint8_t> symDec;
        SYN_REQUIRE(symAes.DecryptCbcZeroIv(symCipher, symDec));
        SYN_CHECK(std::equal(plain.begin(), plain.end(), symDec.begin()));
    }

    // Empty & invalid input checks
    std::vector<std::uint8_t> emptyOut;
    SYN_CHECK_EQ(clientAes.EncryptCbcZeroIv({}, emptyOut), 0u);
    SYN_CHECK(!clientAes.DecryptCbcZeroIv({}, emptyOut));
}

SYN_TEST(NetOffline, CryptFrameKeyDerivationSplitAndCoalescedFraming)
{
    const std::array<std::uint32_t, 4> src{0x11223344u, 0x55667788u, 0x99AABBCBu, 0x01020304u};
    const std::array<std::uint32_t, 4> key = CalcCodeKey(src);
    const std::uint32_t expectedFactor = (src[0] + src[2] - src[1] - src[3]) * kCalcCodeKeyMultiplier;
    SYN_CHECK_EQ(key[0], src[0] ^ expectedFactor);
    SYN_CHECK_EQ(key[1], src[1] ^ expectedFactor);
    SYN_CHECK_EQ(key[2], src[2] ^ expectedFactor);
    SYN_CHECK_EQ(key[3], src[3] ^ expectedFactor);

    // String obfuscation round-trip (sub_553F30 / sub_553EB0 style)
    std::array<std::uint8_t, 8> text{'S', 'y', 'n', 'a', 'p', 't', 'i', 'x'};
    const auto orig = text;
    CryptStringInPlace(text, 7, 0x5Au);
    SYN_CHECK(text != orig);
    DecryptStringInPlace(text, 7, 0x5Au);
    SYN_CHECK(text == orig);

    // Encrypted AES stream with 1-byte fragmentation & coalesced frames (client -> server keys)
    VcAes clientAes;
    clientAes.InitNativeClientKeys();
    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    const std::vector<std::uint8_t> p1{'A', 'B', 'C', 'D', 'E'};
    const std::vector<std::uint8_t> p2(33, 0x7Eu);
    const std::vector<std::uint8_t> f1 = BuildEncryptedFrame(clientAes, 1, 2, p1);
    const std::vector<std::uint8_t> f2 = BuildEncryptedFrame(clientAes, 3, 4, p2);

    std::vector<std::uint8_t> stream = f1;
    stream.insert(stream.end(), f2.begin(), f2.end());

    FrameStreamDecoder decoder(true, &serverAes);
    for (std::uint8_t b : stream)
    {
        decoder.PushBytes(std::span<const std::uint8_t>(&b, 1));
    }

    DecodedMessage m1;
    const auto r1 = decoder.NextMessage(m1);
    SYN_REQUIRE(r1 && r1.Value());
    SYN_CHECK_EQ(m1.type, 1);
    SYN_CHECK_EQ(m1.subType, 2);
    SYN_CHECK(m1.payload == p1);

    DecodedMessage m2;
    const auto r2 = decoder.NextMessage(m2);
    SYN_REQUIRE(r2 && r2.Value());
    SYN_CHECK_EQ(m2.type, 3);
    SYN_CHECK_EQ(m2.subType, 4);
    SYN_CHECK(m2.payload == p2);

    DecodedMessage m3;
    const auto r3 = decoder.NextMessage(m3);
    SYN_REQUIRE(r3 && !r3.Value());
    SYN_CHECK_EQ(decoder.BufferedBytes(), 0u);

    // Negative test: plain frame declaring size smaller than MsgHeader (4 B) must fail cleanly
    FrameStreamDecoder badPlain(false, nullptr);
    const std::array<std::uint8_t, 4> invalidHdr{2, 0, 1, 1};
    badPlain.PushBytes(invalidHdr);
    DecodedMessage badOut;
    SYN_CHECK(!badPlain.NextMessage(badOut));

    // Negative test: encrypted frame claiming invalid padBytes >= encSize
    FrameStreamDecoder badAes(true, &serverAes);
    const std::array<std::uint8_t, 5> invalidEnv{4, 0, 9, 0, 0};
    badAes.PushBytes(invalidEnv);
    SYN_CHECK(!badAes.NextMessage(badOut));
}

SYN_TEST(NetOffline, DefaultSetEncodeDecodeAndNegative)
{
    DefaultSetData src;
    const auto ipRes = TcpTransport::ParseIpv4("127.0.0.1");
    SYN_REQUIRE(ipRes);
    src.serverIp = ipRes.Value();
    src.serverPort = 27780;
    src.accountId = "testuser";
    src.accountSerial = 0x12345678u;
    src.masterKey = {0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u};
    src.worldId = 2;
    src.accountSerialEcho = 0x12345678u;
    src.premium = 1;
    src.adult = 1;
    src.nationCode = static_cast<std::uint16_t>(NationCode::Korea);

    const std::array<std::uint8_t, kDefaultSetSize> encoded = EncodeDefaultSet(src);
    const auto decoded = DecodeDefaultSet(encoded, static_cast<std::uint16_t>(NationCode::Korea));
    SYN_REQUIRE(decoded);
    SYN_CHECK_EQ(decoded.Value().serverIp, src.serverIp);
    SYN_CHECK_EQ(decoded.Value().serverPort, src.serverPort);
    SYN_CHECK_EQ(decoded.Value().accountId, src.accountId);
    SYN_CHECK_EQ(decoded.Value().accountSerial, src.accountSerial);
    SYN_CHECK(decoded.Value().masterKey == src.masterKey);
    SYN_CHECK_EQ(decoded.Value().worldId, src.worldId);
    SYN_CHECK(decoded.Value().IsPersonal());
    SYN_CHECK(decoded.Value().IsAdult());
    SYN_CHECK_EQ(decoded.Value().FormatIp(), std::string("127.0.0.1"));

    // Negative: wrong size and nation mismatch
    SYN_CHECK(!DecodeDefaultSet(std::span<const std::uint8_t>(encoded).first(50), 0));
    SYN_CHECK(!DecodeDefaultSet(encoded, static_cast<std::uint16_t>(NationCode::UnitedStates)));
}

SYN_TEST(NetOffline, PacketCodecsVanillaAndStatUncapAndExtensions)
{
    // BaseDownloadResult [3,4]
    BaseDownloadState base;
    base.zoneIndex = 12;
    base.hp = 85000;
    base.maxHp = 120000;
    base.sp = 42000;
    base.maxSp = 50000;
    base.movePlusKey = 17;
    base.moveXorKey = 0x03A5u;
    base.mapIndex = 3;
    base.position = {120.5f, 12.25f, -44.0f};
    const auto baseBytes = EncodeBaseDownloadResult(base);
    const auto decodedBase = DecodeBaseDownloadResult(baseBytes);
    SYN_REQUIRE(decodedBase);
    SYN_CHECK_EQ(decodedBase.Value().hp, 85000u);
    SYN_CHECK_EQ(decodedBase.Value().maxHp, 120000u);
    SYN_CHECK_EQ(decodedBase.Value().movePlusKey, 17);
    SYN_CHECK_EQ(decodedBase.Value().moveXorKey, 0x03A5u);
    SYN_CHECK_EQ(decodedBase.Value().mapIndex, 3);

    // MoveRequest [4,1] sub_553EB0 obfuscation round-trip (26-byte AoP and 22-byte ZoneServer)
    MoveRequest moveReq{1, {10.0f, 20.0f, 30.0f}, 99u, 15, 35, 4, 2.5f};
    const auto moveWire26 = EncodeMoveRequest(moveReq, 17, 0x03A5u, true, true);
    SYN_CHECK_EQ(moveWire26.size(), 26u);
    const auto moveDec26 = DecodeMoveRequest(moveWire26, 17, 0x03A5u, true);
    SYN_REQUIRE(moveDec26);
    SYN_CHECK_EQ(moveDec26.Value().serial, 99u);
    SYN_CHECK_EQ(moveDec26.Value().tarX, 15);
    SYN_CHECK_EQ(moveDec26.Value().tarZ, 35);
    SYN_CHECK_EQ(moveDec26.Value().addSpeed, 2.5f);

    const auto moveWire22 = EncodeMoveRequest(moveReq, 17, 0x03A5u, false, true);
    SYN_CHECK_EQ(moveWire22.size(), 22u);
    const auto moveDec22 = DecodeMoveRequest(moveWire22, 17, 0x03A5u, true);
    SYN_REQUIRE(moveDec22);
    SYN_CHECK_EQ(moveDec22.Value().serial, 99u);
    SYN_CHECK(!DecodeMoveRequest(std::span<const std::uint8_t>(moveWire22).first(10), 17, 0x03A5u, true));

    // StatUncap [11,14] / [11,12] / [11,2] / [11,3] / [11,133] vs Vanilla
    const std::array<std::uint8_t, 4> uncapHpBytes{0x80, 0x96, 0x98, 0x00}; // 10,000,000
    const auto uHp = DecodeAlterHp(uncapHpBytes, WireMode::StatUncap);
    SYN_REQUIRE(uHp);
    SYN_CHECK_EQ(uHp.Value(), 10000000u);
    SYN_CHECK(!DecodeAlterHp(std::span<const std::uint8_t>(uncapHpBytes).first(3), WireMode::StatUncap));

    const std::array<std::uint8_t, 2> vanHpBytes{0x10, 0x27}; // 10,000
    const auto vHp = DecodeAlterHp(vanHpBytes, WireMode::Vanilla415);
    SYN_REQUIRE(vHp);
    SYN_CHECK_EQ(vHp.Value(), 10000u);

    // [11,2] Recover: (HP, FP, ST/SP, DP) in 32-bit StatUncap layout
    const std::array<std::uint32_t, 4> rec32Words{123456u, 7890u, 54321u, 99999u};
    std::vector<std::uint8_t> rec32Bytes(16);
    std::memcpy(rec32Bytes.data(), rec32Words.data(), 16);
    const auto recDecoded = DecodeRecover(rec32Bytes, WireMode::StatUncap);
    SYN_REQUIRE(recDecoded);
    SYN_CHECK_EQ(recDecoded.Value().hp, 123456u);
    SYN_CHECK_EQ(recDecoded.Value().fp, 7890u);
    SYN_CHECK_EQ(recDecoded.Value().sp, 54321u);
    SYN_CHECK_EQ(recDecoded.Value().dp, 99999u);

    // [5,7] StatUncap 14-byte DamList entry vs 10-byte Vanilla
    std::vector<std::uint8_t> atk32(11 + 14, 0);
    atk32[0] = 0; // byAtterID
    std::uint32_t atterSer = 777u;
    std::memcpy(atk32.data() + 1, &atterSer, 4);
    atk32[10] = 1; // byListNum = 1
    std::uint32_t dstSer = 888u;
    std::uint32_t dmg32 = 250000u;
    std::memcpy(atk32.data() + 11 + 1, &dstSer, 4);
    std::memcpy(atk32.data() + 11 + 5, &dmg32, 4);
    const auto atkRes = DecodeAttackGenResult(atk32, WireMode::StatUncap);
    SYN_REQUIRE(atkRes);
    SYN_CHECK_EQ(atkRes.Value().attackerSerial, 777u);
    SYN_REQUIRE(atkRes.Value().damages.size() == 1u);
    SYN_CHECK_EQ(atkRes.Value().damages[0].dstSerial, 888u);
    SYN_CHECK_EQ(atkRes.Value().damages[0].damage, 250000u);

    // Negative: attacking list claiming 5 targets with only 1 present
    atk32[10] = 5;
    SYN_CHECK(!DecodeAttackGenResult(atk32, WireMode::StatUncap));

    // ItemLock [85,17] encode/decode & truncated error check
    const auto lockReq = EncodeItemLockAction(ItemLockActionCmd{1, 0, 5, 0x1234u});
    SYN_CHECK_EQ(lockReq.size(), 7u);
    std::vector<std::uint8_t> lockNotify(3 + 11, 0);
    lockNotify[0] = 4; // S2C_StateNotify
    lockNotify[1] = 1;
    lockNotify[2] = 0;
    lockNotify[3 + 2] = 2; // Unlocking
    const auto lockState = DecodeItemLockStateNotify(lockNotify);
    SYN_REQUIRE(lockState);
    SYN_REQUIRE(lockState.Value().entries.size() == 1u);
    SYN_CHECK_EQ(lockState.Value().entries[0].lockState, 2);

    // MountSystem [250,16]
    std::vector<std::uint8_t> mountBytes(29, 0);
    mountBytes[6] = 1; // equipped
    const auto mount = DecodeMountState(mountBytes);
    SYN_REQUIRE(mount);
    SYN_CHECK(mount.Value().equipped);
    SYN_CHECK(!DecodeMountState(std::span<const std::uint8_t>(mountBytes).first(10)));

    // Chat [2,10] & [2,11]
    const auto chatReq = EncodeChatTextRequest("Hello Synaptix");
    SYN_REQUIRE(chatReq);
    SYN_CHECK_EQ(chatReq.Value().size(), 257u);
    wire::ChatMessageReceiptUdp receipt{};
    receipt.messageType = 1;
    receipt.senderSerial = 555u;
    std::memcpy(receipt.senderName, "Tester", 7);
    std::memcpy(receipt.chatData, "Hi!", 4);
    receipt.size = 4;
    const auto chatDec = DecodeChatReceipt(Pack(receipt));
    SYN_REQUIRE(chatDec);
    SYN_CHECK_EQ(chatDec.Value().senderName, std::string("Tester"));
    SYN_CHECK_EQ(chatDec.Value().text, std::string("Hi!"));
}

SYN_TEST(NetOffline, FullLoopbackLoginZoneSpeedChallengeAndWorldSyncReplay)
{
    // --- Stage 1: LoginServer [21,13]->[21,3]->[21,4]->[21,5]->[21,6]->[21,7]->[21,8] ---
    auto loginChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport loginClientTx(loginChan);
    LoopbackPeerTransport loginServerTx(loginChan);
    LoginClient login(loginClientTx);

    const auto ipRes = TcpTransport::ParseIpv4("127.0.0.1");
    SYN_REQUIRE(ipRes);
    SYN_REQUIRE(login.BeginConnect(ipRes.Value(), 10001, "alice", "pass123", 0, 1));
    SYN_CHECK_EQ(login.State(), LoginState::WaitingCryptKey);

    FrameStreamDecoder loginSrvDec(false, nullptr);
    DecodedMessage msg;
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeLogin);
    SYN_CHECK_EQ(msg.subType, wire::kSubLoginCryptKeyReq);
    SYN_CHECK_EQ(msg.payload.size(), 1u);

    // Server sends [21,13] crypt key
    wire::LoginCryptKeyInform keyInform{5, 0x22};
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginCryptKey, SpanOf(keyInform))));
    SYN_REQUIRE(login.Pump());
    SYN_CHECK_EQ(login.State(), LoginState::LoginSent);

    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeLogin);
    SYN_CHECK_EQ(msg.subType, wire::kSubLoginAccountReq);
    SYN_CHECK_EQ(msg.payload.size(), sizeof(wire::LauncherLoginAccountRequest));

    // Verify encrypted 13+13 account credentials decrypt back to "alice" / "pass123" using plus=5+1, xor=0x22+3
    std::vector<std::uint8_t> credCopy(msg.payload.begin(), msg.payload.begin() + 26);
    DecryptStringInPlace(credCopy, static_cast<std::uint8_t>(keyInform.plusKey + 1),
                         static_cast<std::uint8_t>(keyInform.xorKey + 3));
    SYN_CHECK_EQ(std::string(reinterpret_cast<const char*>(credCopy.data())), std::string("alice"));
    SYN_CHECK_EQ(std::string(reinterpret_cast<const char*>(credCopy.data() + 13)), std::string("pass123"));
    SYN_CHECK_EQ(std::string(reinterpret_cast<const char*>(msg.payload.data() + 26)), std::string("alice"));
    SYN_CHECK_EQ(std::string(reinterpret_cast<const char*>(msg.payload.data() + 39)), std::string("pass123"));

    // Server sends [21,4] LoginAccountResult (retCode 6 is also accepted by LoginServer)
    wire::LoginAccountResult loginRes{};
    loginRes.retCode = 6;
    loginRes.accountSerial = 0x10203040u;
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginAccountRes, SpanOf(loginRes))));
    SYN_REQUIRE(login.Pump());
    SYN_CHECK_EQ(login.State(), LoginState::WorldListRequested);
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubWorldListReq);

    // Server sends [21,6] WorldListRes (2 worlds; retail layout [ret,u16,count] + [open,len,name\0,type])
    std::vector<std::uint8_t> worldListPayload{0, 0, 0, 2,
                                               0x01, 6, 'N', 'o', 'v', 'u', 's', '\0', 0,
                                               0x01, 9, 'A', 'o', 'P', '_', 'T', 'e', 's', 't', '\0', 1};
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubWorldListRes, worldListPayload)));
    SYN_REQUIRE(login.Pump());
    SYN_CHECK_EQ(login.State(), LoginState::SelectWorldSent);
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSelectWorldReq);

    // Server sends [21,8] SelectWorldResult
    wire::SelectWorldResult selWorld{};
    selWorld.retCode = 0;
    selWorld.gateIp = ipRes.Value();
    selWorld.gatePort = 27780;
    selWorld.masterKey[0] = 0xAABBCCDDu;
    selWorld.masterKey[1] = 0x11223344u;
    selWorld.masterKey[2] = 0x55667788u;
    selWorld.masterKey[3] = 0x9900AABB;
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubSelectWorldRes, SpanOf(selWorld))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(login.IsComplete());
    const DefaultSetData handoff = login.SelectedZoneHandoff();
    SYN_CHECK_EQ(handoff.accountSerial, 0x10203040u);
    SYN_CHECK_EQ(handoff.serverPort, static_cast<std::uint16_t>(27780));

    // --- Stage 2: ZoneSession AES-192-CBC Handshake + Anti-Speedhack + World Sync Replay ---
    auto zoneChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport zoneClientTx(zoneChan);
    LoopbackPeerTransport zoneServerTx(zoneChan);

    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    FrameStreamDecoder zoneSrvDec(true, &serverAes);

    // Quick directEnterWorld=true check: sends [1,1] immediately on BeginConnect
    {
        auto directChan = std::make_shared<LoopbackChannel>();
        LoopbackClientTransport dClient(directChan);
        LoopbackPeerTransport dServer(directChan);
        FrameStreamDecoder dDec(true, &serverAes);
        ZoneSessionConfig dCfg;
        dCfg.directEnterWorld = true;
        ZoneSession directSession(dClient, dCfg);
        SYN_REQUIRE(directSession.BeginConnect(handoff, 500));
        SYN_CHECK_EQ(directSession.State(), ZoneState::EnterWorldSent);
        DecodedMessage dMsg;
        SYN_REQUIRE(DrainPeerFrame(dServer, dDec, dMsg));
        SYN_CHECK_EQ(dMsg.type, wire::kTypeSystem);
        SYN_CHECK_EQ(dMsg.subType, wire::kSubEnterWorldReq);
        directSession.Disconnect();
    }

    ZoneSessionConfig zCfg;
    zCfg.wireMode = WireMode::StatUncap;
    zCfg.directEnterWorld = false;
    zCfg.protocolVer = wire::kDefaultZoneProtocolVersion;
    zCfg.preferredSlot = 1;
    zCfg.speedChallengeDelayMs = 5000;
    ZoneSession session(zoneClientTx, zCfg);

    std::uint64_t nowMs = 1000;
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    SYN_CHECK_EQ(session.State(), ZoneState::SecureInitSent);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeAntiTamper);
    SYN_CHECK_EQ(msg.subType, wire::kSubSecureInit);

    // [98,2] -> client sends [98,3] -> [98,4](102) -> client sends [1,1]
    wire::AhnHsTransBuffer hsBuf{};
    hsBuf.length = 16;
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAntiTamper, wire::kSubSecureChallenge,
                                                      SpanOf(hsBuf))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_CHECK_EQ(session.State(), ZoneState::ResponseSent);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSecureResponse);

    const std::uint8_t secOk = 102;
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAntiTamper, wire::kSubSecureResult,
                                                      std::span<const std::uint8_t>(&secOk, 1))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_CHECK_EQ(session.State(), ZoneState::EnterWorldSent);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeSystem);
    SYN_CHECK_EQ(msg.subType, wire::kSubEnterWorldReq);

    // Verify [1,1] EnterWorldRequestZone carries CalcCodeKey(masterKey) and native protocolVer
    SYN_REQUIRE(msg.payload.size() == sizeof(wire::EnterWorldRequestZone));
    wire::EnterWorldRequestZone enterReq{};
    std::memcpy(&enterReq, msg.payload.data(), sizeof(enterReq));
    const auto expectedMasterKey = CalcCodeKey(handoff.masterKey);
    SYN_CHECK_EQ(enterReq.protocolVer, zCfg.protocolVer);
    SYN_CHECK_EQ(enterReq.masterKey[0], expectedMasterKey[0]);

    // [1,2] -> [1,8] -> [1,9] -> [1,14](slot 1) -> [1,15] -> [3,1] -> [3,4] -> [3,5] (FieldReady)
    wire::EnterWorldResultZone enterRes{0, 0, 0};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes,
                                                      SpanOf(enterRes))));
    nowMs += 25;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubRegedCharReq);

    wire::RegedCharResultZone charList{};
    charList.retCode = 0;
    charList.charNum = 2;
    charList.regedList[0].slotIndex = 0;
    std::memcpy(charList.regedList[0].avatorName, "First", 6);
    charList.regedList[1].slotIndex = 1;
    std::memcpy(charList.regedList[1].avatorName, "Hero", 5);
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes,
                                                      SpanOf(charList))));
    nowMs += 25;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSelCharReq);
    SYN_CHECK_EQ(msg.payload[0], 1); // auto-selected preferredSlot == 1

    wire::SelCharResultZone selRes{0, 1, 0x90001u, 1000, 50};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes,
                                                      SpanOf(selRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    // Drain the 10-packet [3,x] field download burst: first [3,3], last [3,1]
    std::vector<std::uint8_t> burstSubs;
    while (DrainPeerFrame(zoneServerTx, zoneSrvDec, msg))
    {
        SYN_CHECK_EQ(msg.type, wire::kTypeInit);
        burstSubs.push_back(msg.subType);
    }
    SYN_REQUIRE(burstSubs.size() == 10u);
    SYN_CHECK_EQ(burstSubs.front(), wire::kSubBaseDownloadReq);
    SYN_CHECK_EQ(burstSubs.back(), wire::kSubNewPosStartReq);

    BaseDownloadState baseState;
    baseState.retCode = 0;
    baseState.zoneIndex = 7;
    baseState.hp = 50000;
    baseState.maxHp = 100000;
    baseState.sp = 2000;
    baseState.maxSp = 4000;
    baseState.movePlusKey = 9;
    baseState.moveXorKey = 0x12u;
    baseState.mapIndex = 2;
    baseState.position = {100.0f, 10.0f, 200.0f};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes,
                                                      EncodeBaseDownloadResult(baseState))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(session.IsFieldReady());

    // Anti-speedhack [102,2] -> [102,3] gate & [101,1] keepalive timing check
    const wire::SpeedChallengePayload sc{0x01020304u, 0x05060708u, 0x090A0B0Cu, 0x0D0E0F10u};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSpeedChallenge, wire::kSubSpeedChallenge,
                                                      SpanOf(sc))));
    nowMs = 2000;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_CHECK(session.HasPendingSpeedChallenge());
    SYN_CHECK(!DrainPeerFrame(zoneServerTx, zoneSrvDec, msg)); // MUST NOT fire early!

    nowMs = 6800; // 4800 ms elapsed (< 5000 ms gate), keepalive > 2500 ms fires
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_CHECK(session.HasPendingSpeedChallenge());
    SYN_CHECK_EQ(session.SpeedResponsesSent(), 0u);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeKeepAlive);
    SYN_CHECK_EQ(msg.subType, wire::kSubKeepAlive);

    nowMs = 7000; // 5000 ms elapsed -> sends [102,3] with CalcCodeKey(sc.key)
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_CHECK(!session.HasPendingSpeedChallenge());
    SYN_CHECK_EQ(session.SpeedResponsesSent(), 1u);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeSpeedChallenge);
    SYN_CHECK_EQ(msg.subType, wire::kSubSpeedResponse);
    const auto scReply = CalcCodeKey({sc.key[0], sc.key[1], sc.key[2], sc.key[3]});
    std::array<std::uint32_t, 4> actualSc{};
    SYN_REQUIRE(msg.payload.size() == 16u);
    std::memcpy(actualSc.data(), msg.payload.data(), 16);
    SYN_CHECK(actualSc == scReply);

    // Wire EntityStore + SpatialGrid + NetWorldSync
    EntityStore store(256);
    SpatialGrid grid(64.0f, 64);
    NetWorldSync sync(store, grid, nullptr);

    wire::MonsterCreateZocl mob{44, 10, 0x5555u, {110, 10, 205}, 0, 0};
    wire::PlayerFixPositionZocl otherPlayer{11, 0x6666u, 1, 0, {130, 10, 210}, 0, 0, 0, 0};
    const std::uint32_t newHp = 250000u;
    wire::MoveErrorResultZocl moveErr{12, {98.0f, 10.0f, 198.0f}};

    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubMonsterCreate,
                                                      SpanOf(mob))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubPlayerFixPos,
                                                      SpanOf(otherPlayer))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubAlterHp,
                                                      SpanOf(newHp))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubMoveErrorRes,
                                                      SpanOf(moveErr))));
    SYN_REQUIRE(session.Tick(nowMs));
    // Auto-shape request [3,30] is sent when remote PlayerFixPosition arrives
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeInit);
    SYN_CHECK_EQ(msg.subType, wire::kSubOtherShapeReq);

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    sync.RebuildSpatialGrid();

    SYN_CHECK_EQ(sync.LocalSerial(), 0x90001u);
    SYN_CHECK_EQ(sync.Hp(), 250000u);
    SYN_CHECK_EQ(sync.MoveErrorCount(), 1u);
    SYN_CHECK_EQ(sync.LocalPosition().x, 98.0f);
    SYN_CHECK_EQ(store.Count(), 3u); // local + mob + otherPlayer

    std::array<std::uint32_t, 16> nearby{};
    const std::uint32_t foundNearby = grid.QueryRadius(100.0f, 200.0f, 50.0f, nearby);
    SYN_CHECK_EQ(foundNearby, 3u);

    // Despawn mob & other player
    wire::MonsterDestroyZocl mobOut{10, 0x5555u, 0};
    wire::PlayerDestroyZocl plyOut{11, 0x6666u, 0};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubMonsterDestroy,
                                                      SpanOf(mobOut))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubPlayerDestroy,
                                                      SpanOf(plyOut))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(store.Count(), 1u);

    // ItemBox, ParkingUnit, and Trap spawn/fix-position/despawn
    wire::ItemBoxCreateZocl boxCreate{5, 100, 1, 77, 0x90001u, {0, 1, 0x90001u}, 0, {120, 10, 210}, 0};
    wire::ParkingUnitCreateZocl unitCreate{88, 0x7777u, 1, 2, {1, 2, 3, 4, 5, 6}, 0x90001u, {125, 10, 215}, 0};
    wire::TrapCreateZocl trapCreate{9, 89, 0x8888u, {130, 10, 220}, 0x90001u, 1};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubItemboxCreate,
                                                      SpanOf(boxCreate))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubParkingUnitCreate,
                                                      SpanOf(unitCreate))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubTrapCreate,
                                                      SpanOf(trapCreate))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(store.Count(), 4u);
    SYN_CHECK(store.FindBySerial(EntityKind::ItemBox, 77u).IsValid());
    SYN_CHECK(store.FindBySerial(EntityKind::ParkingUnit, 0x7777u).IsValid());
    SYN_CHECK(store.FindBySerial(EntityKind::Trap, 0x8888u).IsValid());

    wire::ItemBoxDestroyZocl boxOut{77};
    wire::ParkingUnitDestroyZocl unitOut{88, 0x7777u, 0};
    wire::TrapDestroyZocl trapOut{0x8888u, 0};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubItemboxDestroy,
                                                      SpanOf(boxOut))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubParkingUnitDestroy,
                                                      SpanOf(unitOut))));
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubTrapDestroy,
                                                      SpanOf(trapOut))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(store.Count(), 1u);

    // [2,7] ChatCheat & [8,1]->[8,2]->[3,1], [4,26]->[4,27]->[3,1], [4,28]->[4,29]->[3,1] map transitions
    SYN_REQUIRE(session.SendChatCheat("bot spawn all 6 20"));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeChat);
    SYN_CHECK_EQ(msg.subType, wire::kSubChatCheatReq);

    SYN_REQUIRE(session.SendMovePortalRequest(0));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeMap);
    SYN_CHECK_EQ(msg.subType, wire::kSubMovePortalReq);

    wire::MovePortalResultZocl portalRes{0, 4, {500.0f, 20.0f, 600.0f}, 0};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMap, wire::kSubMovePortalRes,
                                                      SpanOf(portalRes))));
    nowMs += 25;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeInit);
    SYN_CHECK_EQ(msg.subType, wire::kSubNewPosStartReq);
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.MapIndex(), 4u);
    SYN_CHECK_EQ(sync.MapTransitionCount(), 1u);
    SYN_CHECK_EQ(session.VisitedMaps().size(), 2u);

    SYN_REQUIRE(session.SendGotoBasePortalRequest(0xFFFFu));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeMove);
    SYN_CHECK_EQ(msg.subType, wire::kSubGotoBasePortalReq);

    wire::GotoBasePortalResultZocl baseRes{0, 3, {700, 30, 800}};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubGotoBasePortalRes,
                                                      SpanOf(baseRes))));
    nowMs += 25;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeInit);
    SYN_CHECK_EQ(msg.subType, wire::kSubNewPosStartReq);
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.MapIndex(), 3u);
    SYN_CHECK_EQ(sync.MapTransitionCount(), 2u);
    SYN_CHECK_EQ(session.VisitedMaps().size(), 3u);

    SYN_REQUIRE(session.SendGotoAvatorRequest("GMTarget"));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeMove);
    SYN_CHECK_EQ(msg.subType, wire::kSubGotoAvatorReq);

    wire::GotoAvatorResultZocl gotoRes{0, 1, {100.0f, 10.0f, 200.0f}, 3};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubGotoAvatorRes,
                                                      SpanOf(gotoRes))));
    nowMs += 25;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeInit);
    SYN_CHECK_EQ(msg.subType, wire::kSubNewPosStartReq);
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.MapIndex(), 1u);
    SYN_CHECK_EQ(sync.MapTransitionCount(), 3u);
    SYN_CHECK_EQ(session.VisitedMaps().size(), 4u);

    // Auto [3,30] shape request on [3,36] OtherNewView -> [3,31] OtherShapeAll updates EntityStore appearance
    wire::OtherNewViewZocl newView{42, 0x9999u, 1, {150, 10, 230}, 2, 0, 0, 0, 0, 0};
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubOtherNewView,
                                                      SpanOf(newView))));
    nowMs += 25;
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeInit);
    SYN_CHECK_EQ(msg.subType, wire::kSubOtherShapeReq);

    wire::OtherShapeAllZocl shapeAll{};
    shapeAll.index = 42;
    shapeAll.serial = 0x9999u;
    shapeAll.recIndex = 2;
    shapeAll.modelPerPart[0] = {7427u, 5};
    shapeAll.specialPart = 0xFF;
    std::memcpy(shapeAll.name, "BotCorM", 7);
    SYN_REQUIRE(zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubOtherShapeAll,
                                                      std::span<const std::uint8_t>(
                                                          reinterpret_cast<const std::uint8_t*>(&shapeAll), 62))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    const EntityId botId = store.FindBySerial(EntityKind::Player, 0x9999u);
    SYN_REQUIRE(botId.IsValid());
    const std::uint32_t botDense = store.DenseIndexOf(botId);
    SYN_CHECK_EQ(store.ConstColumns().raceCode[botDense], 2u);
    SYN_CHECK_EQ(store.ConstColumns().upgradeLevel[botDense], 5u);
    SYN_CHECK_EQ(store.ConstColumns().equipParts[botDense][0], 7427u);

    session.Disconnect();
}

SYN_TEST(PacketCodecs, CombatRequestsSkillForceDieAndAssistRoundTrip)
{
    SYN_CHECK_EQ(EncodeAttackGenRequest(AttackGenRequest{0, 12, 1, 0xFFFFu, 0xFFFFu}).size(), 8u);
    SYN_CHECK_EQ(EncodeAttackSkillRequest(AttackSkillRequest{0, 12, 3}).size(), 20u);
    SYN_CHECK_EQ(EncodeAttackForceRequest(AttackForceRequest{0, 12}).size(), 17u);
    SYN_CHECK_EQ(EncodeAttackUnitRequest(AttackUnitRequest{0, 12, 1}).size(), 4u);

    // [5,8] Skill result with 14-byte StatUncap damage entry
    std::vector<std::uint8_t> skillPkt(19 + 14, 0);
    skillPkt[0] = 0; // byAtterID
    const std::uint32_t attacker = 0x11223344u;
    std::memcpy(&skillPkt[1], &attacker, 4);
    skillPkt[5] = 2; // effectCode
    const std::uint16_t skillIdx = 55;
    std::memcpy(&skillPkt[6], &skillIdx, 2);
    skillPkt[8] = 7;  // skillLv
    skillPkt[12] = 1; // bCritical
    skillPkt[18] = 1; // byListNum
    const std::uint32_t dst = 0x55667788u;
    const std::uint32_t dmg = 123456u;
    std::memcpy(&skillPkt[20], &dst, 4);
    std::memcpy(&skillPkt[24], &dmg, 4);
    const auto skillRes = DecodeAttackSkillResult(skillPkt, WireMode::StatUncap);
    SYN_REQUIRE(skillRes.Ok());
    SYN_CHECK_EQ(skillRes.Value().attackerSerial, attacker);
    SYN_CHECK_EQ(skillRes.Value().skillIndex, 55u);
    SYN_CHECK(skillRes.Value().critical);
    SYN_REQUIRE(skillRes.Value().damages.size() == 1u);
    SYN_CHECK_EQ(skillRes.Value().damages[0].damage, 123456u);

    // [5,9] Force result with 10-byte Vanilla damage entry (even when decoded under StatUncap auto-detect)
    std::vector<std::uint8_t> forcePkt(15 + 10, 0);
    std::memcpy(&forcePkt[1], &attacker, 4);
    forcePkt[5] = 9;  // byForceIndex
    forcePkt[6] = 4;  // byForceLv
    forcePkt[14] = 1; // byListNum
    std::memcpy(&forcePkt[16], &dst, 4);
    const std::uint16_t dmg16 = 4321u;
    std::memcpy(&forcePkt[20], &dmg16, 2);
    const auto forceRes = DecodeAttackForceResult(forcePkt, WireMode::StatUncap);
    SYN_REQUIRE(forceRes.Ok());
    SYN_CHECK_EQ(forceRes.Value().forceIndex, 9u);
    SYN_REQUIRE(forceRes.Value().damages.size() == 1u);
    SYN_CHECK_EQ(forceRes.Value().damages[0].damage, 4321u);

    // [3,23] PlayerDie
    wire::PlayerDieZocl dieWire{42, 0x9999u};
    const auto dieRes = DecodePlayerDie(SpanOf(dieWire));
    SYN_REQUIRE(dieRes.Ok());
    SYN_CHECK_EQ(dieRes.Value().netIndex, 42u);
    SYN_CHECK_EQ(dieRes.Value().serial, 0x9999u);

    // [17,10] & [17,11] Assist buff insert/delete
    wire::AssistInsertZocl ins{1, 200, 45, 0x1122u, "Caster"};
    const auto insRes = DecodeAssistInsert(SpanOf(ins), 0x90001u);
    SYN_REQUIRE(insRes.Ok());
    SYN_CHECK(insRes.Value().active);
    SYN_CHECK_EQ(insRes.Value().effectIndex, 200u);
    SYN_CHECK_EQ(insRes.Value().leftTimeSec, 45u);

    wire::AssistDeleteZocl del{200, 0x90001u};
    const auto delRes = DecodeAssistDelete(SpanOf(del));
    SYN_REQUIRE(delRes.Ok());
    SYN_CHECK(!delRes.Value().active);
    SYN_CHECK_EQ(delRes.Value().effectIndex, 200u);
}

SYN_TEST(PacketCodecs, CharCreateDeleteAndMultiChannelChatRoundTrip)
{
    CharCreateRequest createReq;
    createReq.slotIndex = 1;
    createReq.name = "HeroBell";
    createReq.raceSexCode = 0;
    createReq.classCode = "BWB0";
    createReq.baseShape = 0x00530000u;
    const auto encCreate = EncodeAddCharRequest(createReq);
    SYN_REQUIRE(encCreate.Ok());
    SYN_CHECK_EQ(encCreate.Value().size(), 28u);
    SYN_CHECK_EQ(encCreate.Value()[0], 1u);

    const std::array<std::uint8_t, 2> addResBytes{0, 1};
    const auto decAdd = DecodeAddCharResult(addResBytes);
    SYN_REQUIRE(decAdd.Ok());
    SYN_CHECK_EQ(decAdd.Value().retCode, 0u);
    SYN_CHECK_EQ(decAdd.Value().slotIndex, 1u);

    SYN_CHECK_EQ(EncodeDelCharRequest(2).size(), 1u);
    const std::array<std::uint8_t, 2> delResBytes{0, 2};
    const auto decDel = DecodeDelCharResult(delResBytes);
    SYN_REQUIRE(decDel.Ok());
    SYN_CHECK_EQ(decDel.Value().retCode, 0u);

    const auto whisper = EncodeChatWhisperRequest("TargetChar", "Hello!");
    SYN_REQUIRE(whisper.Ok());
    SYN_CHECK_EQ(whisper.Value().size(), 18u + 7u);
    SYN_CHECK_EQ(whisper.Value()[17], 7u);

    const std::array<std::uint8_t, 8> gmNotice{0, 0, 'H', 'e', 'l', 'l', 'o', 0};
    const auto noticeRes = DecodeChatGmNoticeInform(gmNotice);
    SYN_REQUIRE(noticeRes.Ok());
    SYN_CHECK_EQ(noticeRes.Value().text, std::string("Hello"));
}

SYN_TEST(PacketCodecs, InvenQuestDownloadAndEconomyTradeOkRoundTrip)
{
    std::vector<std::uint8_t> invenPkt(3 + 21, 0);
    invenPkt[0] = 0; // byRet
    invenPkt[1] = 5; // byBagNum
    invenPkt[2] = 1; // byListNum
    invenPkt[3 + 0] = 2;
    const std::uint16_t itemIdx = 444;
    std::memcpy(&invenPkt[3 + 1], &itemIdx, 2);
    const std::uint32_t dur = 15;
    std::memcpy(&invenPkt[3 + 3], &dur, 4);
    invenPkt[3 + 11] = 21; // bag 1 slot 1
    const auto invRes = DecodeInvenDownloadResult(invenPkt);
    SYN_REQUIRE(invRes.Ok());
    SYN_REQUIRE(invRes.Value().items.size() == 1u);
    SYN_CHECK_EQ(invRes.Value().items[0].itemIndex, 444u);
    SYN_CHECK_EQ(invRes.Value().items[0].slotIndex, 21u);

    std::vector<std::uint8_t> questPkt(2 + 14, 0);
    questPkt[0] = 0;
    questPkt[1] = 1;
    const std::uint16_t qIdx = 88;
    std::memcpy(&questPkt[2 + 2], &qIdx, 2);
    const auto qRes = DecodeQuestDownloadResult(questPkt);
    SYN_REQUIRE(qRes.Ok());
    SYN_REQUIRE(qRes.Value().quests.size() == 1u);
    SYN_CHECK_EQ(qRes.Value().quests[0].questIndex, 88u);

    SYN_CHECK_EQ(EncodeLootItemRequest(10, 20).size(), 4u);
    SYN_CHECK_EQ(EncodeDropItemRequest(0, 20, 1).size(), 4u);
    SYN_CHECK_EQ(EncodeUsePotionRequest(0, 1, 2, 0, 20, 1).size(), 11u);
    SYN_CHECK_EQ(EncodeEquipPartRequest(0, 20).size(), 4u);
    SYN_CHECK_EQ(EncodeOffPartRequest(1, 20).size(), 4u);
    SYN_CHECK_EQ(EncodeOreCuttingRequest(20, 30).size(), 4u);
    SYN_CHECK_EQ(EncodeStorageMoveRequest(0, 20, 21).size(), 6u);
    SYN_CHECK_EQ(EncodeStorageSplitRequest(20, 5).size(), 3u);
    SYN_CHECK_EQ(EncodeStorageCombineRequest(0, 1, 1).size(), 3u);

    const std::array<std::uint32_t, 4> seed{1u, 2u, 3u, 4u};
    const auto tradeOk = EncodeTradeOkRequest(seed);
    SYN_CHECK_EQ(tradeOk.size(), 16u);
}

SYN_TEST(PacketCodecs, SocialRaceSpecialsAndChipWarRoundTrip)
{
    SYN_CHECK_EQ(EncodePartyInviteRequest(42).size(), 2u);
    wire::PartyMemberUpdateZocl pmu{0x1234u, 5000, 7500, 10000, 55, 1, 100, -50, 0};
    const auto pmuRes = DecodePartyMemberUpdate(SpanOf(pmu));
    SYN_REQUIRE(pmuRes.Ok());
    SYN_CHECK_EQ(pmuRes.Value().serial, 0x1234u);
    SYN_CHECK(pmuRes.Value().hpRatio > 0.49f && pmuRes.Value().hpRatio < 0.51f);

    const auto guildEst = EncodeGuildEstablishRequest("Synaptix");
    SYN_REQUIRE(guildEst.Ok());
    SYN_CHECK_EQ(guildEst.Value().size(), 17u);
    SYN_CHECK_EQ(EncodeGuildEmblemRequest(0xAABBCCDDu).size(), 5u);
    SYN_CHECK_EQ(EncodePatriarchVoteRequest(0x5555u).size(), 5u);

    SYN_CHECK_EQ(EncodeUnitMountRequest(0, 0x101u).size(), 5u);
    SYN_CHECK_EQ(EncodeAnimusSummonRequest(0x202u, 10, 20).size(), 8u);
    SYN_CHECK_EQ(EncodeAnimusTargetRequest(0, 5, 0x303u).size(), 7u);
    SYN_CHECK_EQ(EncodeSiegeEnterRequest(77).size(), 2u);
    SYN_CHECK_EQ(EncodeMakeTowerRequest(1, 0, 500, 0x404u).size(), 8u);
    SYN_CHECK_EQ(EncodeMineStartRequest(1, 2, 100).size(), 4u);
    SYN_CHECK_EQ(EncodeNuclearTargetRequest({10.0f, 20.0f, 30.0f}).size(), 12u);

    wire::HolyChipHpZocl chipWire{1, 6250, 1800};
    const auto chipRes = DecodeChipWarChipHp(SpanOf(chipWire));
    SYN_REQUIRE(chipRes.Ok());
    SYN_CHECK_EQ(chipRes.Value().raceCode, 1u);
    SYN_CHECK(chipRes.Value().chipHpPercent > 62.0f && chipRes.Value().chipHpPercent < 63.0f);
    SYN_CHECK_EQ(chipRes.Value().remainingSec, 1800u);
}

SYN_TEST(NetOffline, Gm23LiveLoopS2CEventsAndC2SSendersRoundTrip)
{
    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    auto zoneChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(zoneChan);
    LoopbackPeerTransport serverTx(zoneChan);
    FrameStreamDecoder srvDec(true, &serverAes);

    ZoneSessionConfig cfg;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    cfg.preferredSlot = 0;
    ZoneSession session(clientTx, cfg);

    DefaultSetData handoff;
    const auto ipRes = TcpTransport::ParseIpv4("127.0.0.1");
    SYN_REQUIRE(ipRes);
    handoff.serverIp = ipRes.Value();
    handoff.serverPort = 27780;
    handoff.accountSerial = 42u;
    handoff.masterKey = {1u, 2u, 3u, 4u};

    std::uint64_t nowMs = 1000;
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    DecodedMessage msg;
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    const wire::EnterWorldResultZone enterRes{0, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes,
                                                  SpanOf(enterRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    wire::RegedCharResultZone charList{};
    charList.retCode = 0;
    charList.charNum = 1;
    charList.regedList[0].slotIndex = 0;
    std::memcpy(charList.regedList[0].avatorName, "Hero", 5);
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes,
                                                  SpanOf(charList))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    const wire::SelCharResultZone selRes{0, 0, 0x90001u, 5000, 100};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes,
                                                  SpanOf(selRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
    }

    BaseDownloadState base;
    base.mapIndex = 1;
    base.position = {10.0f, 0.0f, 20.0f};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes,
                                                  EncodeBaseDownloadResult(base))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(session.IsFieldReady());

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    events.clear();

    // 1. Ground ItemBox [3,20], [4,15], [3,28]
    const wire::ItemBoxCreateZocl boxCreate{13, 305, 5, 777, 0x90001u, {0, 1, 0x90001u}, 0, {120, 12, -40}, 0};
    const wire::ItemBoxFixPositionZocl boxFix{13, 305, 5, 777, 0x90001u, {122, 12, -38}, 0, 0};
    const wire::ItemBoxDestroyZocl boxDestroy{777};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubItemboxCreate,
                                                  SpanOf(boxCreate))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubItemBoxFixPos,
                                                  SpanOf(boxFix))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubItemboxDestroy,
                                                  SpanOf(boxDestroy))));

    // 2. Loot [7,3] & Equip/Embellish/OffPart [7,10]/[7,12]/[7,14]
    const wire::TakeGndItemResultZocl lootRes{0, 13, 305, 5, 0, 0xFFFFFFFFu, 0x1234u, 0, 0};
    const std::array<std::uint8_t, 4> equipOk{0, 2, 0x34, 0x12};
    const std::array<std::uint8_t, 1> embErr{3};
    const std::array<std::uint8_t, 1> offOk{0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubLootItemRes,
                                                  SpanOf(lootRes))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubEquipPartRes, equipOk)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubEquipEmbellishRes, embErr)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubOffPartRes, offOk)));

    // 3. Shop Buy [12,2]/[12,3], Sell [12,5], MAU Repair [23,10]
    wire::ShopBuySuccessHeaderZocl buyHdr{};
    buyHdr.dalant = 12345u;
    buyHdr.gold = 678u;
    buyHdr.buyNum = 1;
    const wire::ShopBuySuccessEntryZocl buyEntry{0x4455u, 0, 0};
    std::vector<std::uint8_t> buyOkBytes(sizeof(buyHdr) + sizeof(buyEntry));
    std::memcpy(buyOkBytes.data(), &buyHdr, sizeof(buyHdr));
    std::memcpy(buyOkBytes.data() + sizeof(buyHdr), &buyEntry, sizeof(buyEntry));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItemTrade, wire::kSubShopBuySuccessRes,
                                                  buyOkBytes)));

    wire::ShopBuyFailZocl buyFail{};
    buyFail.dalant = 12345u;
    buyFail.gold = 678u;
    buyFail.errCode = 7;
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItemTrade, wire::kSubShopBuyFailRes,
                                                  SpanOf(buyFail))));

    const wire::ShopSellResultZocl sellRes{1, 15000u, 700u, 999u, 0u, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItemTrade, wire::kSubShopSellRes,
                                                  SpanOf(sellRes))));

    wire::UnitRepairResZocl unitRep{};
    unitRep.errCode = 0;
    unitRep.dalant = 14000u;
    unitRep.gold = 700u;
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeUnit, wire::kSubUnitRepairRes,
                                                  SpanOf(unitRep))));

    // 4. Currency / Exp / Level [11,19] (Gold@1, Dalant@5), [11,4], [11,1]
    const wire::AlterMoneyInformZocl moneyInf{1, 999u, 88888u};
    const wire::AlterExpInformZocl expInf{250000u};
    const wire::LevelUpInformZocl lvlSelf{0x90001u, 45};
    const wire::LevelUpInformZocl lvlOther{0x99999u, 60};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubAlterMoneyInform,
                                                  SpanOf(moneyInf))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubAlterExpInform,
                                                  SpanOf(expInf))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubLevelUpInform,
                                                  SpanOf(lvlSelf))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubLevelUpInform,
                                                  SpanOf(lvlOther))));

    // 5. Party Invite [16,2]
    const wire::PartyInviteQuestionZocl partyInv{33, 0x77777u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeParty, wire::kSubPartyInviteQuestion,
                                                  SpanOf(partyInv))));

    // 6. Quest [24,1], [24,6], [24,5]
    const wire::QuestStartInformZocl qStart{2, 1, 412};
    const wire::QuestProgressInformZocl qProg{2, 0, 7};
    const std::array<std::uint8_t, 1> qDone{2};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestStartInform,
                                                  SpanOf(qStart))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestProgressInform,
                                                  SpanOf(qProg))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestCompleteInform,
                                                  qDone)));

    SYN_REQUIRE(session.Tick(nowMs));
    session.DrainEvents(events);
    SYN_REQUIRE(events.size() == 18u);

    const auto* evBox = std::get_if<ItemBoxCreateEvent>(&events[0].data);
    SYN_REQUIRE(evBox != nullptr);
    SYN_CHECK_EQ(evBox->serial, 777u);
    SYN_CHECK_EQ(evBox->tableCode, 13u);
    SYN_CHECK_EQ(evBox->itemIndex, 305u);
    SYN_CHECK_EQ(evBox->ownerSerial, 0x90001u);

    const auto* evBoxFix = std::get_if<ItemBoxCreateEvent>(&events[1].data);
    SYN_REQUIRE(evBoxFix != nullptr);
    SYN_CHECK_EQ(evBoxFix->position.x, 122.0f);

    const auto* evBoxDel = std::get_if<ItemBoxDestroyEvent>(&events[2].data);
    SYN_REQUIRE(evBoxDel != nullptr);
    SYN_CHECK_EQ(evBoxDel->serial, 777u);

    const auto* evLoot = std::get_if<LootResultEvent>(&events[3].data);
    SYN_REQUIRE(evLoot != nullptr);
    SYN_CHECK_EQ(evLoot->errCode, 0u);
    SYN_CHECK_EQ(evLoot->itemSerial, 0x1234u);
    SYN_CHECK_EQ(evLoot->quantityOrDur, 5u);

    const auto* evEq1 = std::get_if<EquipResultEvent>(&events[4].data);
    SYN_REQUIRE(evEq1 != nullptr);
    SYN_CHECK(evEq1->isEquip);
    SYN_CHECK_EQ(evEq1->slot, 2u);
    SYN_CHECK_EQ(evEq1->itemSerial, 0x1234u);

    const auto* evEq2 = std::get_if<EquipResultEvent>(&events[5].data);
    SYN_REQUIRE(evEq2 != nullptr);
    SYN_CHECK_EQ(evEq2->errCode, 3u);

    const auto* evOff = std::get_if<EquipResultEvent>(&events[6].data);
    SYN_REQUIRE(evOff != nullptr);
    SYN_CHECK(!evOff->isEquip);

    const auto* evBuyOk = std::get_if<ShopResultEvent>(&events[7].data);
    SYN_REQUIRE(evBuyOk != nullptr);
    SYN_CHECK_EQ(evBuyOk->errCode, 0u);
    SYN_CHECK(evBuyOk->isBuy);
    SYN_CHECK(!evBuyOk->isRepair);
    SYN_CHECK_EQ(evBuyOk->newDalant, 12345u);
    SYN_CHECK_EQ(evBuyOk->newGold, 678u);
    SYN_CHECK_EQ(evBuyOk->itemSerial, 0x4455u);

    const auto* evBuyFail = std::get_if<ShopResultEvent>(&events[8].data);
    SYN_REQUIRE(evBuyFail != nullptr);
    SYN_CHECK_EQ(evBuyFail->errCode, 7u);

    const auto* evSell = std::get_if<ShopResultEvent>(&events[9].data);
    SYN_REQUIRE(evSell != nullptr);
    SYN_CHECK(!evSell->isBuy);
    SYN_CHECK_EQ(evSell->newDalant, 15000u);
    SYN_CHECK_EQ(evSell->newGold, 700u);

    const auto* evRep = std::get_if<ShopResultEvent>(&events[10].data);
    SYN_REQUIRE(evRep != nullptr);
    SYN_CHECK(evRep->isRepair);
    SYN_CHECK_EQ(evRep->newDalant, 14000u);

    const auto* evMoney = std::get_if<CurrencyDeltaEvent>(&events[11].data);
    SYN_REQUIRE(evMoney != nullptr);
    SYN_REQUIRE(evMoney->dalant.has_value() && evMoney->gold.has_value());
    SYN_CHECK_EQ(*evMoney->gold, 999u);
    SYN_CHECK_EQ(*evMoney->dalant, 88888u);

    const auto* evExp = std::get_if<CurrencyDeltaEvent>(&events[12].data);
    SYN_REQUIRE(evExp != nullptr);
    SYN_REQUIRE(evExp->exp.has_value());
    SYN_CHECK_EQ(*evExp->exp, 250000ull);

    const auto* evLvl = std::get_if<CurrencyDeltaEvent>(&events[13].data);
    SYN_REQUIRE(evLvl != nullptr);
    SYN_REQUIRE(evLvl->level.has_value());
    SYN_CHECK_EQ(*evLvl->level, 45u);

    const auto* evParty = std::get_if<PartyInviteEvent>(&events[14].data);
    SYN_REQUIRE(evParty != nullptr);
    SYN_CHECK_EQ(evParty->inviterIndex, 33u);
    SYN_CHECK_EQ(evParty->inviterSerial, 0x77777u);

    const auto* evQStart = std::get_if<QuestProgressEvent>(&events[15].data);
    SYN_REQUIRE(evQStart != nullptr);
    SYN_CHECK_EQ(evQStart->questSlot, 2u);
    SYN_CHECK_EQ(evQStart->questCode, (1u << 16) | 412u);
    SYN_CHECK(!evQStart->completed);

    const auto* evQProg = std::get_if<QuestProgressEvent>(&events[16].data);
    SYN_REQUIRE(evQProg != nullptr);
    SYN_CHECK_EQ(evQProg->questSlot, 2u);
    SYN_CHECK_EQ(evQProg->progressCount, 7u);

    const auto* evQDone = std::get_if<QuestProgressEvent>(&events[17].data);
    SYN_REQUIRE(evQDone != nullptr);
    SYN_CHECK_EQ(evQDone->questSlot, 2u);
    SYN_CHECK(evQDone->completed);

    // 7. C2S Senders: ShopBuy [12,1], ShopSell [12,4], ShopRepairAll [12,19], PartyJoinAnswer [16,3], QuestAccept [24,17]
    const std::array<ShopOrderEntry, 1> buyOrders{ShopOrderEntry{0, 101, 3}};
    SYN_REQUIRE(session.SendShopBuy(9, buyOrders, 0x1111u));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItemTrade);
    SYN_CHECK_EQ(msg.subType, wire::kSubShopBuyReq);
    SYN_REQUIRE(msg.payload.size() == sizeof(wire::ShopBuyHeaderClzo) + sizeof(wire::ShopBuyEntryClzo));
    wire::ShopBuyHeaderClzo buyClzoHdr{};
    std::memcpy(&buyClzoHdr, msg.payload.data(), sizeof(buyClzoHdr));
    SYN_CHECK_EQ(buyClzoHdr.storeIndex, 9u);
    SYN_CHECK_EQ(buyClzoHdr.buyNum, 1u);
    SYN_CHECK_EQ(buyClzoHdr.npcSerial, 0x1111u);

    const std::array<ShopOrderEntry, 1> sellOrders{ShopOrderEntry{0, 0x1234u, 2}};
    SYN_REQUIRE(session.SendShopSell(9, sellOrders, 0x1111u));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItemTrade);
    SYN_CHECK_EQ(msg.subType, wire::kSubShopSellReq);
    SYN_REQUIRE(msg.payload.size() == sizeof(wire::ShopSellHeaderClzo) + sizeof(wire::ShopSellEntryClzo));

    SYN_REQUIRE(session.SendShopRepairAll(9));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItemTrade);
    SYN_CHECK_EQ(msg.subType, wire::kSubShopRepairReq);
    SYN_CHECK_EQ(msg.payload.size(), 2u);

    SYN_REQUIRE(session.SendPartyJoinAnswer(true, 33));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeParty);
    SYN_CHECK_EQ(msg.subType, wire::kSubPartyInviteAcceptReq);
    SYN_REQUIRE(msg.payload.size() == sizeof(wire::PartyJoinAnswerClzo));
    wire::PartyJoinAnswerClzo pAns{};
    std::memcpy(&pAns, msg.payload.data(), sizeof(pAns));
    SYN_CHECK_EQ(pAns.inviterIndex, 33u);
    SYN_CHECK_EQ(pAns.inviterSerial, 0x77777u);

    SYN_REQUIRE(session.SendPartyJoinAnswer(false, 33));
    SYN_CHECK(!DrainPeerFrame(serverTx, srvDec, msg));

    SYN_REQUIRE(session.SendQuestAccept(0xAABBCCDDu, 0x2222u));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeJournal);
    SYN_CHECK_EQ(msg.subType, wire::kSubQuestAcceptReq);
    SYN_REQUIRE(msg.payload.size() == sizeof(wire::QuestAcceptReqClzo));
    wire::QuestAcceptReqClzo qAns{};
    std::memcpy(&qAns, msg.payload.data(), sizeof(qAns));
    SYN_CHECK_EQ(qAns.npcSerial, 0x2222u);
    SYN_CHECK_EQ(qAns.questCode, 0xAABBCCDDu);

    // Negative truncated codec checks
    SYN_CHECK(!DecodeLootItemResult({}).Ok());
    SYN_CHECK(!DecodeEquipResult({}, true).Ok());
    SYN_CHECK(!DecodeShopBuySuccess(std::array<std::uint8_t, 10>{}).Ok());
    SYN_CHECK(!DecodeAlterMoneyInform(std::array<std::uint8_t, 4>{}).Ok());
    SYN_CHECK(!DecodePartyInviteQuestion(std::array<std::uint8_t, 2>{}).Ok());
    SYN_CHECK(!DecodeQuestProgressInform(std::array<std::uint8_t, 1>{}).Ok());

    session.Disconnect();
}

SYN_TEST(AcceptanceGate, Gm26FullRetailLoopbackSessionLoginToChipWar)
{
    // Stage 1: LoginServer [21,12] -> [21,13] -> [21,3] -> [21,4] -> [21,5] -> [21,6] -> [21,7] -> [21,8]
    auto loginChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport loginClientTx(loginChan);
    LoopbackPeerTransport loginServerTx(loginChan);
    LoginClient login(loginClientTx);

    const auto ipRes = TcpTransport::ParseIpv4("127.0.0.1");
    SYN_REQUIRE(ipRes);
    SYN_REQUIRE(login.BeginConnect(ipRes.Value(), 10001, "retailhero", "secret99", 0, 0));

    FrameStreamDecoder loginSrvDec(false, nullptr);
    DecodedMessage msg;
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubLoginCryptKeyReq);

    const wire::LoginCryptKeyInform keyInform{3, 0x19};
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginCryptKey, SpanOf(keyInform))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubLoginAccountReq);

    wire::LoginAccountResult loginRes{};
    loginRes.retCode = 0;
    loginRes.accountSerial = 0x20260001u;
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginAccountRes, SpanOf(loginRes))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubWorldListReq);

    const std::vector<std::uint8_t> worldListPayload{
        0, 0, 0, 1, 0x01, 9, 'S', 'y', 'n', 'a', 'p', 't', 'i', 'x', '\0', 0};
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubWorldListRes, worldListPayload)));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSelectWorldReq);

    wire::SelectWorldResult selWorld{};
    selWorld.retCode = 0;
    selWorld.gateIp = ipRes.Value();
    selWorld.gatePort = 27780;
    selWorld.masterKey[0] = 0x10203040u;
    selWorld.masterKey[1] = 0x50607080u;
    selWorld.masterKey[2] = 0x90A0B0C0u;
    selWorld.masterKey[3] = 0xD0E0F001u;
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubSelectWorldRes, SpanOf(selWorld))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(login.IsComplete());
    const DefaultSetData handoff = login.SelectedZoneHandoff();

    // Stage 2: Encrypted AES-192-CBC ZoneSession: EnterWorld -> CharSelect -> FieldReady -> BaseDownload -> InvenDownload
    auto zoneChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(zoneChan);
    LoopbackPeerTransport serverTx(zoneChan);
    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    FrameStreamDecoder srvDec(true, &serverAes);

    ZoneSessionConfig cfg;
    cfg.wireMode = WireMode::StatUncap;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    cfg.preferredSlot = 0;
    ZoneSession session(clientTx, cfg);

    std::uint64_t nowMs = 1000;
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    SYN_CHECK_EQ(session.State(), ZoneState::EnterWorldSent);
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeSystem);
    SYN_CHECK_EQ(msg.subType, wire::kSubEnterWorldReq);

    const wire::EnterWorldResultZone enterRes{0, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes,
                                                  SpanOf(enterRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubRegedCharReq);

    wire::RegedCharResultZone charList{};
    charList.retCode = 0;
    charList.charNum = 1;
    charList.regedList[0].slotIndex = 0;
    charList.regedList[0].level = 50;
    std::memcpy(charList.regedList[0].avatorName, "BellHero", 9);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5);
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes,
                                                  SpanOf(charList))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSelCharReq);

    const wire::SelCharResultZone selCharRes{0, 0, 0x91001u, 25000u, 500u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes,
                                                  SpanOf(selCharRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    std::size_t burstCount = 0;
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
        SYN_CHECK_EQ(msg.type, wire::kTypeInit);
        ++burstCount;
    }
    SYN_CHECK_EQ(burstCount, 10u);

    BaseDownloadState base;
    base.retCode = 0;
    base.zoneIndex = 15;
    base.hp = 120000;
    base.maxHp = 120000;
    base.sp = 30000;
    base.maxSp = 30000;
    base.fp = 15000;
    base.maxFp = 15000;
    base.mapIndex = 1;
    base.position = {100.0f, 10.0f, 100.0f};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes,
                                                  EncodeBaseDownloadResult(base))));

    std::vector<std::uint8_t> invenPkt(3 + sizeof(wire::InvenItemEntryZocl), 0);
    invenPkt[0] = 0; // retCode
    invenPkt[1] = 5; // bagCount
    invenPkt[2] = 1; // count
    wire::InvenItemEntryZocl invEntry{};
    invEntry.tableCode = 6; // weapon
    invEntry.itemIndex = 250;
    invEntry.dur = 100;
    invEntry.clientIndex = 0;
    invEntry.lv = 0xFFFFFFFFu;
    std::memcpy(invenPkt.data() + 3, &invEntry, sizeof(invEntry));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubInvenDownloadRes, invenPkt)));

    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(session.IsFieldReady());

    // Attach World Sync & Gameplay Subsystems
    EntityStore store(512);
    SpatialGrid grid(64.0f, 64);
    CombatSystem combat;
    RpgSystems rpg;
    EndgameSystems endgame;
    SynaptixMods mods;
    NetWorldSync sync(store, grid, nullptr);
    sync.SetCombatSystem(&combat);
    sync.SetRpgSystems(&rpg);
    sync.SetEndgameSystems(&endgame);
    sync.SetSynaptixMods(&mods);

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.LocalSerial(), 0x91001u);
    SYN_CHECK_EQ(sync.MapIndex(), 1u);
    SYN_CHECK_EQ(rpg.OccupiedBagSlots(), 1u);

    // Stage 3: Monster Spawn -> AttackGen/Skill/Force -> ActorDie
    const wire::MonsterCreateZocl mob{77, 21, 0xA001u, {105, 10, 105}, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubMonsterCreate, SpanOf(mob))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_REQUIRE(store.FindBySerial(EntityKind::Monster, 0xA001u).IsValid());
    sync.SetActorMaxHp(0xA001u, 1000u);

    auto makeAttackGen = [](std::uint32_t attacker, std::uint32_t target, std::uint32_t dmg)
    {
        std::vector<std::uint8_t> pkt(11 + 14, 0);
        pkt[0] = 0;
        std::memcpy(pkt.data() + 1, &attacker, 4);
        pkt[10] = 1;
        std::memcpy(pkt.data() + 11 + 1, &target, 4);
        std::memcpy(pkt.data() + 11 + 5, &dmg, 4);
        return pkt;
    };
    auto makeAttackSkill = [](std::uint32_t attacker, std::uint32_t target, std::uint32_t dmg)
    {
        std::vector<std::uint8_t> pkt(19 + 14, 0);
        pkt[0] = 0;
        std::memcpy(pkt.data() + 1, &attacker, 4);
        const std::uint16_t skillIdx = 12;
        std::memcpy(pkt.data() + 6, &skillIdx, 2);
        pkt[8] = 5;
        pkt[18] = 1;
        std::memcpy(pkt.data() + 19 + 1, &target, 4);
        std::memcpy(pkt.data() + 19 + 5, &dmg, 4);
        return pkt;
    };
    auto makeAttackForce = [](std::uint32_t attacker, std::uint32_t target, std::uint32_t dmg)
    {
        std::vector<std::uint8_t> pkt(15 + 14, 0);
        pkt[0] = 0;
        std::memcpy(pkt.data() + 1, &attacker, 4);
        pkt[5] = 4;
        pkt[6] = 3;
        pkt[14] = 1;
        std::memcpy(pkt.data() + 15 + 1, &target, 4);
        std::memcpy(pkt.data() + 15 + 5, &dmg, 4);
        return pkt;
    };

    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAttack, wire::kSubAttackGenResult,
                                                  makeAttackGen(0x91001u, 0xA001u, 200u))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAttack, wire::kSubAttackSkillResult,
                                                  makeAttackSkill(0x91001u, 0xA001u, 300u))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAttack, wire::kSubAttackForceResult,
                                                  makeAttackForce(0x91001u, 0xA001u, 250u))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(session.CombatPacketsReceived(), 3u);
    SYN_CHECK(sync.GetActorHpRatio(0xA001u) > 0.24f && sync.GetActorHpRatio(0xA001u) < 0.26f);

    const wire::PlayerDieZocl mobDie{21, 0xA001u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubPlayerDie, SpanOf(mobDie))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.GetActorHpRatio(0xA001u), 0.0f);

    // Stage 4: ItemBoxCreate -> SendLootItem -> LootResult -> SendEquipPart -> EquipResult
    const wire::ItemBoxCreateZocl dropBox{6, 512, 1, 88, 0x91001u, {0, 15, 0x91001u}, 0, {104, 10, 104}, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubItemboxCreate,
                                                  SpanOf(dropBox))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    const auto nearestBox = sync.FindNearestLootableBox({100.0f, 10.0f, 100.0f}, 25.0f);
    SYN_REQUIRE(nearestBox.has_value());
    SYN_CHECK_EQ(nearestBox->serial, 88u);

    SYN_REQUIRE(session.SendLootItem(nearestBox->itemIndex, static_cast<std::uint16_t>(nearestBox->serial)));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItem);
    SYN_CHECK_EQ(msg.subType, wire::kSubLootItemReq);

    const wire::TakeGndItemResultZocl lootOk{0, 6, 512, 100, 100, 0xFFFFFFFFu, 0x5001u, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubLootItemRes,
                                                  SpanOf(lootOk))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK(sync.GroundItemBoxes().empty());
    SYN_CHECK_EQ(rpg.OccupiedBagSlots(), 2u);

    SYN_REQUIRE(session.SendEquipPart(0, 0x5001u));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItem);
    SYN_CHECK_EQ(msg.subType, wire::kSubEquipPartReq);

    const std::array<std::uint8_t, 4> equipOk{0, 3, 0x01, 0x50}; // slot 3, serial 0x5001
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubEquipPartRes, equipOk)));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(rpg.EquipSlot(3).serial, 0x5001u);

    // Stage 5: SendShopBuy/Sell -> ShopResult -> CurrencyDelta (Gold/Dalant/Exp/LevelUp)
    const std::array<ShopOrderEntry, 1> buyOrder{ShopOrderEntry{0, 10, 2}};
    SYN_REQUIRE(session.SendShopBuy(4, buyOrder, 0x3001u));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItemTrade);
    SYN_CHECK_EQ(msg.subType, wire::kSubShopBuyReq);

    wire::ShopBuySuccessHeaderZocl buyOk{};
    buyOk.dalant = 20000u;
    buyOk.gold = 500u;
    buyOk.buyNum = 1;
    const wire::ShopBuySuccessEntryZocl buyItem{0x6001u, 0, 0};
    std::vector<std::uint8_t> buyOkBuf(sizeof(buyOk) + sizeof(buyItem));
    std::memcpy(buyOkBuf.data(), &buyOk, sizeof(buyOk));
    std::memcpy(buyOkBuf.data() + sizeof(buyOk), &buyItem, sizeof(buyItem));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItemTrade, wire::kSubShopBuySuccessRes,
                                                  buyOkBuf)));

    const std::array<ShopOrderEntry, 1> sellOrder{ShopOrderEntry{0, 0x6001u, 1}};
    SYN_REQUIRE(session.SendShopSell(4, sellOrder, 0x3001u));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeItemTrade);
    SYN_CHECK_EQ(msg.subType, wire::kSubShopSellReq);

    const wire::ShopSellResultZocl sellOk{1, 21500u, 500u, 0u, 0u, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItemTrade, wire::kSubShopSellRes,
                                                  SpanOf(sellOk))));

    const wire::AlterMoneyInformZocl moneyDelta{0, 750u, 33000u};
    const wire::AlterExpInformZocl expDelta{480000u};
    const wire::LevelUpInformZocl lvlDelta{0x91001u, 51};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubAlterMoneyInform,
                                                  SpanOf(moneyDelta))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubAlterExpInform,
                                                  SpanOf(expDelta))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, wire::kSubLevelUpInform,
                                                  SpanOf(lvlDelta))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(rpg.Dalant(), 33000ull);
    SYN_CHECK_EQ(rpg.Gold(), 750ull);
    SYN_CHECK_EQ(sync.Exp(), 480000ull);
    SYN_CHECK_EQ(sync.Level(), 51u);

    // Stage 6: PartyInvite -> SendPartyJoinAnswer -> PartyMemberJoin -> QuestStart/Progress/Complete
    const wire::PartyInviteQuestionZocl partyInv{55, 0xB001u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeParty, wire::kSubPartyInviteQuestion,
                                                  SpanOf(partyInv))));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK(endgame.PendingInvite().pending);
    SYN_CHECK_EQ(endgame.PendingInvite().inviterSerial, 0xB001u);

    SYN_REQUIRE(session.SendPartyJoinAnswer(true, 55));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeParty);
    SYN_CHECK_EQ(msg.subType, wire::kSubPartyInviteAcceptReq);

    const wire::PartyMemberUpdateZocl memberJoin{0xB001u, 9000, 8000, 10000, 52, 1, 110, 115, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeParty, wire::kSubPartyMemberUpdate,
                                                  SpanOf(memberJoin))));
    const wire::QuestStartInformZocl qStart{0, 1, 301};
    const wire::QuestProgressInformZocl qProg{0, 0, 10};
    const std::array<std::uint8_t, 1> qComplete{0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestStartInform,
                                                  SpanOf(qStart))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestProgressInform,
                                                  SpanOf(qProg))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestCompleteInform,
                                                  qComplete)));
    SYN_REQUIRE(session.Tick(nowMs));
    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(endgame.PartyMembers().size(), 1u);
    SYN_REQUIRE(rpg.Quests().size() == 1u);
    SYN_CHECK_EQ(rpg.Quests()[0].questIndex, 301u);
    SYN_CHECK_EQ(rpg.Quests()[0].counts[0], 10u);
    SYN_CHECK(rpg.Quests()[0].completed);

    // Stage 7: SendMovePortalRequest -> MapChangedEvent -> ChipWarStateEvent -> ItemLock & Mount -> Clean Disconnect
    SYN_REQUIRE(session.SendMovePortalRequest(2));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeMap);
    SYN_CHECK_EQ(msg.subType, wire::kSubMovePortalReq);

    const wire::MovePortalResultZocl portalOk{0, 4, {220.0f, 15.0f, 340.0f}, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMap, wire::kSubMovePortalRes,
                                                  SpanOf(portalOk))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeInit);
    SYN_CHECK_EQ(msg.subType, wire::kSubNewPosStartReq);

    const wire::HolyChipHpZocl chipHp{0, 7525, 1200};
    std::vector<std::uint8_t> lockState(3 + 11, 0);
    lockState[0] = 4; // S2C_StateNotify
    lockState[1] = 1; // entryCount = 1
    lockState[3] = 1; // Equipment
    lockState[4] = 3; // slot 3
    lockState[5] = 1; // Locked
    std::vector<std::uint8_t> mountState(29, 0);
    const std::uint32_t localSer = 0x91001u;
    std::memcpy(mountState.data(), &localSer, 4);
    mountState[6] = 1; // equipped
    mountState[7] = 8; // tableCode
    const std::uint16_t mountIdx = 42;
    std::memcpy(mountState.data() + 8, &mountIdx, 2);

    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeHolySys, wire::kSubHolyChipHp,
                                                  SpanOf(chipHp))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItemLock, 17, lockState)));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMountSystem, 16, mountState)));
    SYN_REQUIRE(session.Tick(nowMs));

    events.clear();
    session.DrainEvents(events);
    sync.ApplyEvents(events);
    SYN_CHECK_EQ(sync.MapIndex(), 4u);
    SYN_CHECK_EQ(sync.MapTransitionCount(), 1u);
    SYN_CHECK(endgame.ChipWar().chipHpPercent[0] > 75.0f && endgame.ChipWar().chipHpPercent[0] < 76.0f);
    SYN_CHECK(mods.IsSlotLocked(1, 3));
    SYN_CHECK(mods.IsLocalMounted());

    session.Disconnect();
    SYN_CHECK_EQ(session.State(), ZoneState::Disconnected);
}

SYN_TEST(NetOffline, Wave1BuddyGuildVotePatriarchDungeonPostNuclearCodecs)
{
    // 1. Buddy [31, x]
    SYN_CHECK_EQ(EncodeBuddyListRequest().size(), 1u);
    const auto buddyAddRes = EncodeBuddyAddRequest(7, 0x1234u, "FriendOne");
    SYN_REQUIRE(buddyAddRes.Ok());
    SYN_CHECK_EQ(buddyAddRes.Value().size(), sizeof(wire::BuddyAddReqClzo));
    SYN_CHECK(!EncodeBuddyAddRequest(0, 1u, "").Ok());
    SYN_CHECK(!EncodeBuddyAddRequest(0, 1u, "TooLongBuddyName17").Ok());

    const auto buddyAns = EncodeBuddyAddAnswerRequest(true, 3, 0x7777u);
    SYN_CHECK_EQ(buddyAns.size(), sizeof(wire::BuddyAddAnswerReqClzo));
    SYN_CHECK_EQ(buddyAns[0], 1u);
    SYN_CHECK_EQ(EncodeBuddyDeleteRequest(0x5555u).size(), 4u);

    // [31, 4] BuddyList: 1 online + 1 offline
    std::vector<std::uint8_t> buddyListPkt = {0, 0, 2};
    buddyListPkt.push_back(4);
    buddyListPkt.insert(buddyListPkt.end(), {'A', 'l', 'i', 'c'});
    const std::uint32_t ser1 = 0x1001u;
    buddyListPkt.insert(buddyListPkt.end(), reinterpret_cast<const std::uint8_t*>(&ser1),
                        reinterpret_cast<const std::uint8_t*>(&ser1) + 4);
    buddyListPkt.push_back(1);  // online
    buddyListPkt.push_back(12); // mapIndex
    buddyListPkt.push_back(3);  // region
    buddyListPkt.push_back(3);
    buddyListPkt.insert(buddyListPkt.end(), {'B', 'o', 'b'});
    const std::uint32_t ser2 = 0x1002u;
    buddyListPkt.insert(buddyListPkt.end(), reinterpret_cast<const std::uint8_t*>(&ser2),
                        reinterpret_cast<const std::uint8_t*>(&ser2) + 4);
    buddyListPkt.push_back(0); // offline

    const auto buddyListEv = DecodeBuddyPacket(wire::kSubBuddyListRes, buddyListPkt);
    SYN_REQUIRE(buddyListEv.Ok());
    SYN_CHECK_EQ(buddyListEv.Value().entries.size(), 2u);
    SYN_CHECK_EQ(buddyListEv.Value().entries[0].name, std::string("Alic"));
    SYN_CHECK(buddyListEv.Value().entries[0].online);
    SYN_CHECK_EQ(buddyListEv.Value().entries[0].mapIndex, 12u);
    SYN_CHECK_EQ(buddyListEv.Value().entries[1].name, std::string("Bob"));
    SYN_CHECK(!buddyListEv.Value().entries[1].online);

    wire::BuddyAddResZocl buddyResWire{};
    buddyResWire.errCode = 0;
    buddyResWire.isTarget = 1;
    buddyResWire.requesterSerial = 0x1111u;
    buddyResWire.buddyIndex = 9;
    buddyResWire.buddySerial = 0x2222u;
    std::memcpy(buddyResWire.buddyName, "PalName", 8);
    const auto buddyResEv = DecodeBuddyPacket(wire::kSubBuddyAddRes, SpanOf(buddyResWire));
    SYN_REQUIRE(buddyResEv.Ok());
    SYN_CHECK(buddyResEv.Value().isTarget);
    SYN_CHECK_EQ(buddyResEv.Value().serial, 0x2222u);
    SYN_CHECK_EQ(buddyResEv.Value().name, std::string("PalName"));
    SYN_CHECK(!DecodeBuddyPacket(wire::kSubBuddyListRes, std::vector<std::uint8_t>{0, 0}).Ok());
    SYN_CHECK(!DecodeBuddyPacket(250, {}).Ok());

    // 2. Guild extended [27, x]
    const auto guildApply = EncodeGuildApplyRequest("Knights");
    SYN_REQUIRE(guildApply.Ok());
    SYN_CHECK_EQ(guildApply.Value().size(), 17u);
    SYN_CHECK_EQ(EncodeGuildLeaveRequest().size(), 1u);
    SYN_CHECK_EQ(EncodeGuildApplierListRequest().size(), 1u);

    wire::GuildMemberDownloadHeaderZocl gHdr{};
    gHdr.guildSerial = 0xABCDu;
    gHdr.grade = 3;
    gHdr.backIdx = 10;
    gHdr.markIdx = 20;
    gHdr.dalant = 50000.0;
    gHdr.gold = 1200.0;
    std::vector<std::uint8_t> gDownload(sizeof(gHdr));
    std::memcpy(gDownload.data(), &gHdr, sizeof(gHdr));
    gDownload.push_back(7);
    const char gNameStr[] = "Knights";
    gDownload.insert(gDownload.end(), gNameStr, gNameStr + 7);
    gDownload.push_back(1); // 1 member
    gDownload.push_back(4);
    const char mNameStr[] = "Hero";
    gDownload.insert(gDownload.end(), mNameStr, mNameStr + 4);
    const std::uint32_t mSer = 0x7001u;
    gDownload.insert(gDownload.end(), reinterpret_cast<const std::uint8_t*>(&mSer),
                     reinterpret_cast<const std::uint8_t*>(&mSer) + 4);
    gDownload.push_back(55); // level
    const std::uint32_t mPvp = 900u;
    gDownload.insert(gDownload.end(), reinterpret_cast<const std::uint8_t*>(&mPvp),
                     reinterpret_cast<const std::uint8_t*>(&mPvp) + 4);
    gDownload.push_back(2); // classType
    gDownload.push_back(0); // rankMinus1 -> rank 1

    const auto gDlEv = DecodeGuildPacket(wire::kSubGuildMemberDownloadZocl, gDownload);
    SYN_REQUIRE(gDlEv.Ok());
    SYN_CHECK_EQ(gDlEv.Value().guildSerial, 0xABCDu);
    SYN_CHECK_EQ(gDlEv.Value().guildName, std::string("Knights"));
    SYN_REQUIRE(gDlEv.Value().members.size() == 1u);
    SYN_CHECK_EQ(gDlEv.Value().members[0].name, std::string("Hero"));
    SYN_CHECK_EQ(gDlEv.Value().members[0].rank, 1u);

    wire::GuildCommitteeHeaderZocl commHdr{};
    commHdr.committeeIdx = 2;
    commHdr.subState = 1;
    commHdr.leaderSerial = 0x7001u;
    commHdr.money = 8888u;
    commHdr.memberCnt = 1;
    wire::GuildCommitteeMemberZocl commMem{};
    std::memcpy(commMem.name, "Officer1", 9);
    commMem.grade = 2;
    commMem.state = 1;
    commMem.value = 321u;
    std::vector<std::uint8_t> commPkt(sizeof(commHdr) + sizeof(commMem));
    std::memcpy(commPkt.data(), &commHdr, sizeof(commHdr));
    std::memcpy(commPkt.data() + sizeof(commHdr), &commMem, sizeof(commMem));
    const auto commEv = DecodeGuildPacket(wire::kSubGuildCommitteeZocl, commPkt);
    SYN_REQUIRE(commEv.Ok());
    SYN_REQUIRE(commEv.Value().committeeMembers.size() == 1u);
    SYN_CHECK_EQ(commEv.Value().committeeMembers[0].name, std::string("Officer1"));
    SYN_CHECK(!DecodeGuildPacket(wire::kSubGuildProfileZocl, std::vector<std::uint8_t>(10, 0)).Ok());

    // 3. Vote [26, x]
    const auto voteChat = EncodeVoteChatRequest(1, "Vote for Bellato!");
    SYN_REQUIRE(voteChat.Ok());
    SYN_CHECK_EQ(voteChat.Value().size(), 3u + 17u);
    SYN_CHECK(!EncodeVoteChatRequest(0, "").Ok());
    SYN_CHECK(!EncodeVoteChatRequest(0, std::string(1281, 'A')).Ok());

    wire::VoteBroadcastHeaderZocl vHdr{0x91001u, 2, 5, 0};
    std::vector<std::uint8_t> vPkt(sizeof(vHdr) + 5);
    std::memcpy(vPkt.data(), &vHdr, sizeof(vHdr));
    std::memcpy(vPkt.data() + sizeof(vHdr), "Hello", 5);
    const auto vEv = DecodeVotePacket(wire::kSubVoteBroadcastZocl, vPkt);
    SYN_REQUIRE(vEv.Ok());
    SYN_CHECK_EQ(vEv.Value().message, std::string("Hello"));
    SYN_CHECK(!DecodeVotePacket(wire::kSubVoteBroadcastZocl, std::vector<std::uint8_t>(sizeof(vHdr) - 1u, 0)).Ok());
    SYN_CHECK(!DecodeVotePacket(wire::kSubVoteBroadcastZocl, std::vector<std::uint8_t>(vPkt.begin(), vPkt.end() - 1)).Ok());

    // 4. Patriarch [56, x]
    SYN_CHECK(EncodePatriarchAppointRequest(1, "ArchonAid").Ok());
    SYN_CHECK(EncodePatriarchPunishRequest(0, "BadActor").Ok());
    const std::vector<std::uint8_t> taxReq = EncodePatriarchTaxRateRequest(15);
    SYN_REQUIRE(taxReq.size() == 1u);
    SYN_CHECK_EQ(taxReq[0], 15u);

    wire::PatriarchCandidateZocl cand{};
    cand.classRank = 2;
    cand.score = 12345.0;
    cand.serial = 0x55AAu;
    std::memcpy(cand.name, "Candidate1", 11);
    std::memcpy(cand.guild, "AlphaGuild", 11);
    std::vector<std::uint8_t> patCandPkt(1 + sizeof(cand));
    patCandPkt[0] = 1;
    std::memcpy(patCandPkt.data() + 1, &cand, sizeof(cand));
    const auto patEv = DecodePatriarchPacket(wire::kSubPatriarchCandidateRes, patCandPkt);
    SYN_REQUIRE(patEv.Ok());
    SYN_REQUIRE(patEv.Value().candidates.size() == 1u);
    SYN_CHECK_EQ(patEv.Value().candidates[0].name, std::string("Candidate1"));
    SYN_CHECK_EQ(patEv.Value().candidates[0].guildName, std::string("AlphaGuild"));

    std::vector<std::uint8_t> winnersPkt(5 * 17, 0);
    std::memcpy(winnersPkt.data(), "PatriarchWin", 13);
    const auto winEv = DecodePatriarchPacket(wire::kSubPatriarchWinnersZocl, winnersPkt);
    SYN_REQUIRE(winEv.Ok());
    SYN_CHECK_EQ(winEv.Value().winners[0], std::string("PatriarchWin"));
    SYN_CHECK(!DecodePatriarchPacket(wire::kSubPatriarchHistoryRes, std::vector<std::uint8_t>(20, 0)).Ok());

    // 5. Dungeon [19, x]
    const wire::DungeonGateCreateZocl gate{1, 0xD001u, 0xD002u, 44, 1, {100, 20, -50}};
    const auto gateEv = DecodeDungeonPacket(wire::kSubDungeonGateCreateZocl, SpanOf(gate));
    SYN_REQUIRE(gateEv.Ok());
    SYN_CHECK_EQ(gateEv.Value().serial, 0xD001u);
    SYN_CHECK_EQ(gateEv.Value().recIndex, 44u);
    const wire::DungeonMissionInfoZocl mission{600, 18};
    const auto missEv = DecodeDungeonPacket(wire::kSubDungeonMissionInfoZocl, SpanOf(mission));
    SYN_REQUIRE(missEv.Ok());
    SYN_CHECK_EQ(missEv.Value().remainingSec, 600u);
    SYN_CHECK_EQ(missEv.Value().killsRemaining, 18u);
    SYN_CHECK(!DecodeDungeonPacket(wire::kSubDungeonEnterRes, std::vector<std::uint8_t>(2, 0)).Ok());

    // 6. Post / Mail [58, x]
    const auto postReq = EncodePostSendRequest("Recipient", "Subject", "Body text", 42u, 3u, 500u);
    SYN_REQUIRE(postReq.Ok());
    SYN_CHECK_EQ(postReq.Value().size(), 247u);
    SYN_CHECK(!EncodePostSendRequest("", "Sub", "Body").Ok());
    SYN_CHECK(!EncodePostSendRequest("Recipient", "TooLongTitleOver20Char", "Body").Ok());

    wire::PostReadResZocl mailRead{};
    mailRead.errCode = 0;
    mailRead.mailSerial = 999u;
    std::memcpy(mailRead.content, "Welcome to RF", 14);
    mailRead.itemTableCode = 6;
    mailRead.itemRecIndex = 123u;
    mailRead.gold = 777u;
    const auto mailEv = DecodePostPacket(wire::kSubPostReadRes, SpanOf(mailRead));
    SYN_REQUIRE(mailEv.Ok());
    SYN_CHECK_EQ(mailEv.Value().mailSerial, 999u);
    SYN_CHECK_EQ(mailEv.Value().content, std::string("Welcome to RF"));
    SYN_CHECK_EQ(mailEv.Value().gold, 777u);
    SYN_CHECK(!DecodePostPacket(wire::kSubPostListEntryZocl, std::vector<std::uint8_t>(10, 0)).Ok());

    // 7. Nuclear [60, x] & WorldObjectNotice [61/62/63, x]
    SYN_CHECK_EQ(EncodeNuclearItemRequest(55u).size(), 2u);
    SYN_CHECK_EQ(EncodeDynamicPortalUseRequest(0x400u, 2u).size(), sizeof(wire::DyPortalUseReqClzo));
    const wire::NuclearLaunchZocl nucLaunch{0, {12.0f, 34.0f, 56.0f}, 2};
    const auto nucEv = DecodeNuclearPacket(wire::kSubNuclearLaunchZocl, SpanOf(nucLaunch));
    SYN_REQUIRE(nucEv.Ok());
    SYN_CHECK_EQ(nucEv.Value().missileIndex, 2u);
    SYN_CHECK_EQ(nucEv.Value().position.x, 12.0f);

    std::vector<std::uint8_t> badNucList = {10}; // > max 9
    SYN_CHECK(!DecodeNuclearPacket(wire::kSubNuclearListZocl, badNucList).Ok());
    SYN_CHECK(DecodeWorldObjectNoticePacket(wire::kTypeHolyGem, wire::kSubHolyGemCreateZocl, {}).Ok());
    SYN_CHECK(!DecodeWorldObjectNoticePacket(wire::kTypeHolyGuardian, 99, {}).Ok());
}

SYN_TEST(NetOffline, Wave1ZoneSessionLoopbackDispatchAndSenders)
{
    auto chan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(chan);
    LoopbackPeerTransport serverTx(chan);

    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    FrameStreamDecoder srvDec(true, &serverAes);

    DefaultSetData handoff{};
    handoff.masterKey = {0x10203040u, 0x50607080u, 0x90A0B0C0u, 0xD0E0F001u};
    handoff.accountId = "wave1user";
    handoff.accountSerial = 0x91001u;
    handoff.accountSerialEcho = 0x91001u;

    ZoneSessionConfig cfg;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    ZoneSession session(clientTx, cfg);
    std::uint64_t nowMs = 1000;
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    DecodedMessage msg{};
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    const wire::EnterWorldResultZone enterRes{0, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes,
                                                  SpanOf(enterRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    wire::RegedCharResultZone charList{};
    charList.charNum = 1;
    std::memcpy(charList.regedList[0].avatorName, "Wave1Hero", 10);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5);
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes,
                                                  SpanOf(charList))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    const wire::SelCharResultZone selRes{0, 0, 0x91001u, 100u, 100u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes,
                                                  SpanOf(selRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
    }

    BaseDownloadState base{};
    base.retCode = 0;
    base.mapIndex = 1;
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes,
                                                  EncodeBaseDownloadResult(base))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(session.IsFieldReady());
    std::vector<ZoneEvent> events;
    session.DrainEvents(events);

    // Send representative Wave-1 C2S packets
    SYN_REQUIRE(session.SendBuddyList());
    SYN_REQUIRE(session.SendBuddyAdd(1, 0x8001u, "BuddyTest"));
    SYN_REQUIRE(session.SendGuildApply("Alpha"));
    SYN_REQUIRE(session.SendGuildEmblem(0x11223344u));
    SYN_REQUIRE(session.SendVoteChat(0, "TestVoteChat"));
    SYN_REQUIRE(session.SendPatriarchVote(0x5555u));
    SYN_REQUIRE(session.SendPatriarchSetTaxRate(10u));
    SYN_REQUIRE(session.SendPostList());
    SYN_REQUIRE(session.SendPostSend("TargetChar", "MailSub", "MailBody"));
    SYN_REQUIRE(session.SendNuclearTarget({10.0f, 20.0f, 30.0f}));
    SYN_REQUIRE(session.SendDynamicPortalUse(0x99u, 1u));

    std::size_t c2sCount = 0;
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
        ++c2sCount;
    }
    SYN_CHECK_EQ(c2sCount, 11u);

    // Server -> Client Wave-1 encrypted dispatch
    const wire::BuddyNameChangeZocl buddyRename{0x8001u, "RenamedPal"};
    const wire::GuildEmblemOtherZocl guildEmbOther{0x7001u, 0x55u, 0x12u};
    const wire::VoteCastResZocl voteCast{0, 0x5555u, 42, 3};
    const std::uint8_t patTaxRate = 12u;
    const wire::DungeonTransitionResZocl dunEnter{0, 5, {10, 20, 30}};
    const wire::PostSendResZocl postRes{0, 12345u};
    const wire::NuclearRaceMissileZocl nucDrop{1, 4};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeBuddy, wire::kSubBuddyNameChangeZocl,
                                                  SpanOf(buddyRename))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeGuild, wire::kSubGuildEmblemOtherZocl,
                                                  SpanOf(guildEmbOther))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeVote, wire::kSubVoteCastRes,
                                                  SpanOf(voteCast))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypePatriarch, wire::kSubPatriarchTaxRateZocl,
                                                  SpanOf(patTaxRate))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeDungeon, wire::kSubDungeonEnterRes,
                                                  SpanOf(dunEnter))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypePost, wire::kSubPostSendRes,
                                                  SpanOf(postRes))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeNuclear, wire::kSubNuclearDropStartZocl,
                                                  SpanOf(nucDrop))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeDynamicPortal, wire::kSubDyPortalCreateZocl,
                                                  {})));
    SYN_REQUIRE(session.Tick(nowMs));

    events.clear();
    session.DrainEvents(events);
    bool sawBuddy = false, sawGuild = false, sawVote = false, sawPat = false, sawDungeon = false, sawPost = false,
         sawNuclear = false, sawNotice = false, sawRaw = false;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* buddyEv = std::get_if<BuddyEvent>(&ev.data))
        {
            sawBuddy = (buddyEv->name == "RenamedPal");
        }
        else if (const auto* guildEv = std::get_if<GuildExtendedEvent>(&ev.data))
        {
            sawGuild = (guildEv->markEmblem == 0x55u && guildEv->backEmblem == 0x12u);
        }
        else if (const auto* voteEv = std::get_if<VoteEvent>(&ev.data))
        {
            sawVote = (voteEv->yesVotes == 42u);
        }
        else if (const auto* patEv = std::get_if<PatriarchEvent>(&ev.data))
        {
            sawPat = (patEv->taxRate == 12u);
        }
        else if (const auto* dunEv = std::get_if<DungeonEvent>(&ev.data))
        {
            sawDungeon = (dunEv->mapIndex == 5u);
        }
        else if (const auto* postEv = std::get_if<PostEvent>(&ev.data))
        {
            sawPost = (postEv->gold == 12345u);
        }
        else if (const auto* nucEv = std::get_if<NuclearEvent>(&ev.data))
        {
            sawNuclear = (nucEv->raceCode == 1u && nucEv->missileIndex == 4u);
        }
        else if (const auto* noticeEv = std::get_if<WorldObjectNoticeEvent>(&ev.data))
        {
            sawNotice = (noticeEv->type == wire::kTypeDynamicPortal);
        }
        else if (std::holds_alternative<RawZoneMessageEvent>(ev.data))
        {
            sawRaw = true;
        }
    }
    SYN_CHECK(sawBuddy);
    SYN_CHECK(sawGuild);
    SYN_CHECK(sawVote);
    SYN_CHECK(sawPat);
    SYN_CHECK(sawDungeon);
    SYN_CHECK(sawPost);
    SYN_CHECK(sawNuclear);
    SYN_CHECK(sawNotice);
    SYN_CHECK(!sawRaw);
    session.Disconnect();
}SYN_TEST(NetOffline, Wave2SiegeAnimusUnitShipBossSmsEventCodecs)
{
    // 1. Siege [28, x]
    SYN_CHECK_EQ(EncodeSiegeExitRequest().size(), 1u);
    const auto siegeEnter = DecodeSiegePacket(wire::kSubSiegeEnterRes, std::vector<std::uint8_t>{0});
    SYN_REQUIRE(siegeEnter.Ok());
    SYN_CHECK_EQ(siegeEnter.Value().errCode, 0u);
    const wire::SiegeOtherEnterZocl sOtherIn{0xA100u, 0, 2, 77u};
    const auto sOtherEv = DecodeSiegePacket(wire::kSubSiegeOtherEnterZocl, SpanOf(sOtherIn));
    SYN_REQUIRE(sOtherEv.Ok());
    SYN_CHECK_EQ(sOtherEv.Value().serial, 0xA100u);
    SYN_CHECK_EQ(sOtherEv.Value().siegeState, 2u);
    SYN_CHECK_EQ(sOtherEv.Value().itemIndex, 77u);
    SYN_CHECK(!DecodeSiegePacket(wire::kSubSiegeOtherExitZocl, std::vector<std::uint8_t>{1}).Ok());

    // 2. Summon / Animus [22, x]
    const std::vector<std::uint8_t> modeReq = EncodeAnimusModeRequest(1u);
    SYN_REQUIRE(modeReq.size() == 1u);
    SYN_CHECK_EQ(modeReq[0], 1u);

    const wire::AnimusSummonResZocl sumRes{0, 0xB200u, 1500, 400, 99999ull, 350};
    const auto sumEv = DecodeAnimusPacket(wire::kSubAnimusSummonRes, SpanOf(sumRes));
    SYN_REQUIRE(sumEv.Ok());
    SYN_CHECK_EQ(sumEv.Value().animusSerial, 0xB200u);
    SYN_CHECK_EQ(sumEv.Value().hp, 1500u);
    SYN_CHECK_EQ(sumEv.Value().exp, 99999ull);
    const wire::AnimusAttackZocl aniAtk{0xB200u, 0xC300u, 123u};
    const auto atkEv = DecodeAnimusPacket(wire::kSubAnimusAttackZocl, SpanOf(aniAtk));
    SYN_REQUIRE(atkEv.Ok());
    SYN_CHECK_EQ(atkEv.Value().targetSerial, 0xC300u);
    SYN_CHECK(!DecodeAnimusPacket(wire::kSubAnimusExpTickZocl, std::vector<std::uint8_t>{1, 2}).Ok());

    // 3. Unit / MAU [23, x]
    SYN_CHECK_EQ(EncodeUnitBuyFrameRequest(2u, 0x101u).size(), sizeof(wire::UnitBuyFrameReqClzo));
    SYN_CHECK_EQ(EncodeUnitSellRequest(0u, 0x101u, 0x505u).size(), sizeof(wire::UnitSellReqClzo));
    SYN_CHECK_EQ(EncodeUnitDeliveryRequest(1u, 0x101u, 10, 20, 30, 0x505u).size(),
                 sizeof(wire::UnitDeliveryReqClzo));
    SYN_CHECK_EQ(EncodeUnitBoosterRequest(5, 6, 7).size(), sizeof(wire::UnitBoosterReqClzo));
    const std::vector<std::uint8_t> weapReq = EncodeUnitWeaponUpgradeRequest(1u, 2u, 43u);
    SYN_REQUIRE(weapReq.size() == 3u);
    SYN_CHECK_EQ(weapReq[2], 3u);

    const std::array<UnitPartChoice, 2> parts{{{6u, 12u}, {7u, 15u}}};
    const auto tuneReq = EncodeUnitTuneRequest(1u, 0x101u, parts);
    SYN_REQUIRE(tuneReq.Ok());
    SYN_CHECK_EQ(tuneReq.Value().size(), 6u + 4u);
    SYN_CHECK(!EncodeUnitTuneRequest(1u, 0x101u, std::vector<UnitPartChoice>(7u)).Ok());

    const auto bulletReq = EncodeUnitBulletFillRequest(1u, 0x101u, parts);
    SYN_REQUIRE(bulletReq.Ok());
    SYN_CHECK_EQ(bulletReq.Value().size(), 6u + 6u);
    SYN_CHECK(!EncodeUnitBulletFillRequest(1u, 0x101u, std::vector<UnitPartChoice>(9u)).Ok());

    wire::UnitFrameCreateResZocl unitBuy{};
    unitBuy.errCode = 0;
    unitBuy.slot = 1;
    unitBuy.frameCode = 3;
    unitBuy.keyIndex = 88u;
    unitBuy.dalant = 45000u;
    unitBuy.keySerial = 0xD400u;
    const auto unitBuyEv = DecodeUnitPacket(wire::kSubUnitBuyFrameRes, SpanOf(unitBuy));
    SYN_REQUIRE(unitBuyEv.Ok());
    SYN_CHECK_EQ(unitBuyEv.Value().frameCode, 3u);
    SYN_CHECK_EQ(unitBuyEv.Value().keySerial, 0xD400u);
    SYN_CHECK(!DecodeUnitPacket(wire::kSubUnitAlterFeeZocl, std::vector<std::uint8_t>{1}).Ok());

    // 4. TransportShip [33, x] & BossSms [52, x]
    const wire::TransportShipStateZocl shipState{0, 1, 0, 180u};
    const auto shipEv = DecodeTransportShipPacket(wire::kSubShipScheduleZocl, SpanOf(shipState));
    SYN_REQUIRE(shipEv.Ok());
    SYN_CHECK(shipEv.Value().dockedOrActive);
    SYN_CHECK_EQ(shipEv.Value().remainSec, 180u);
    const wire::TransportShipTicketDurZocl shipDur{{}, 4u, {}, 2u};
    const auto shipDurEv = DecodeTransportShipPacket(wire::kSubShipTicketDurZocl, SpanOf(shipDur));
    SYN_REQUIRE(shipDurEv.Ok());
    SYN_CHECK_EQ(shipDurEv.Value().dur0, 4u);
    SYN_CHECK_EQ(shipDurEv.Value().dur1, 2u);

    const auto smsReq = EncodeBossSmsRequest("Boss at Crag!");
    SYN_REQUIRE(smsReq.Ok());
    SYN_CHECK_EQ(smsReq.Value().size(), 2u + 13u);
    SYN_CHECK(!EncodeBossSmsRequest("").Ok());
    SYN_CHECK(!EncodeBossSmsRequest(std::string(49u, 'X')).Ok());

    std::vector<std::uint8_t> smsBcast(5u + 9u, 0);
    const std::uint32_t smsParam = 42u;
    std::memcpy(smsBcast.data() + 1, &smsParam, 4);
    std::memcpy(smsBcast.data() + 5, "PB Spawn!", 9);
    const auto smsEv = DecodeBossSmsPacket(wire::kSubBossSmsBroadcastZocl, smsBcast);
    SYN_REQUIRE(smsEv.Ok());
    SYN_CHECK_EQ(smsEv.Value().param, 42u);
    SYN_CHECK_EQ(smsEv.Value().message, std::string("PB Spawn!"));

    // 5. Event / Effect [11, x]
    SYN_CHECK_EQ(EncodeEventClassRefineRequest(12, 1u).size(), sizeof(wire::EventClassRefineReqClzo));
    SYN_CHECK_EQ(EncodeEventSelectRewardRequest(500u, {1, 2, 3, 4, 5}).size(), sizeof(wire::EventSelectRewardReqClzo));
    const wire::EventRewardItemZocl reward{6, 321u, 100u, 0u, 0xFFFFFFFFu, 55u, 1u, 0u, 0u};
    const auto rewardEv = DecodeWorldEffectPacket(9u, SpanOf(reward));
    SYN_REQUIRE(rewardEv.Ok());
    SYN_CHECK_EQ(rewardEv.Value().itemIndex, 321u);
    SYN_CHECK_EQ(rewardEv.Value().itemSerial, 55u);
    const wire::EventAllPointsZocl allPts{1000u, 2000u, 3000u};
    const auto ptsEv = DecodeWorldEffectPacket(37u, SpanOf(allPts));
    SYN_REQUIRE(ptsEv.Ok());
    SYN_CHECK_EQ(ptsEv.Value().value2, 3000u);
    const wire::EventOtherFlagZocl otherUnit{0xABCDu, 0x0102u};
    const auto otherUnitEv = DecodeWorldEffectPacket(151u, SpanOf(otherUnit));
    SYN_REQUIRE(otherUnitEv.Ok());
    SYN_CHECK_EQ(otherUnitEv.Value().value0, 0x0102u);
    SYN_CHECK(DecodeTransportShipPacket(wire::kSubShipTicketDurZocl, {}).Ok());
    SYN_CHECK(DecodeBossSmsPacket(wire::kSubBossSmsNoticeZocl, {}).Ok());
    SYN_CHECK(!DecodeWorldEffectPacket(250u, {}).Ok());
}

SYN_TEST(NetOffline, Wave2ZoneSessionLoopbackDispatchAndSenders)
{
    auto chan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(chan);
    LoopbackPeerTransport serverTx(chan);

    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    FrameStreamDecoder srvDec(true, &serverAes);

    DefaultSetData handoff{};
    handoff.masterKey = {0x10203040u, 0x50607080u, 0x90A0B0C0u, 0xD0E0F001u};
    handoff.accountId = "wave2user";
    handoff.accountSerial = 0x92001u;
    handoff.accountSerialEcho = 0x92001u;

    ZoneSessionConfig cfg;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    ZoneSession session(clientTx, cfg);
    std::uint64_t nowMs = 1000;
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    DecodedMessage msg{};
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    const wire::EnterWorldResultZone enterRes{0, 0, 0};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes,
                                                  SpanOf(enterRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    wire::RegedCharResultZone charList{};
    charList.charNum = 1;
    std::memcpy(charList.regedList[0].avatorName, "Wave2Hero", 10);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5);
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes,
                                                  SpanOf(charList))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(serverTx, srvDec, msg));

    const wire::SelCharResultZone selRes{0, 0, 0x92001u, 100u, 100u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes,
                                                  SpanOf(selRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
    }

    BaseDownloadState base{};
    base.retCode = 0;
    base.mapIndex = 1;
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes,
                                                  EncodeBaseDownloadResult(base))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(session.IsFieldReady());
    std::vector<ZoneEvent> events;
    session.DrainEvents(events);

    // Send representative Wave-2 C2S packets
    const std::array<UnitPartChoice, 1> tunePart{{{6u, 9u}}};
    SYN_REQUIRE(session.SendSiegeEnter(12));
    SYN_REQUIRE(session.SendSiegeExit());
    SYN_REQUIRE(session.SendAnimusMode(1u));
    SYN_REQUIRE(session.SendAnimusTarget(1u, 5u, 0xA001u));
    SYN_REQUIRE(session.SendUnitBuyFrame(2u, 0x101u));
    SYN_REQUIRE(session.SendUnitTune(2u, 0x101u, tunePart));
    SYN_REQUIRE(session.SendUnitDelivery(0u, 0x101u, 10, 20, 30, 0xB001u));
    SYN_REQUIRE(session.SendUnitReturn());
    SYN_REQUIRE(session.SendUnitBoardLeave());
    SYN_REQUIRE(session.SendBossSms("Wave2Alert"));
    SYN_REQUIRE(session.SendEventClassRefine(15, 0u));
    SYN_REQUIRE(session.SendEventSelectReward(900u, {0, 1, 2, 3, 4}));

    std::size_t c2sCount = 0;
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
        ++c2sCount;
    }
    SYN_CHECK_EQ(c2sCount, 12u);

    // Server -> Client Wave-2 encrypted dispatch
    const wire::SiegeOtherExitZocl sExit{0xA100u, 11u};
    const wire::AnimusLevelUpZocl aLv{0u, 0xB200u};
    const wire::UnitWeaponDurZocl uDur{0u, 95u};
    const wire::TransportShipStateZocl shipSt{0u, 1u, 1u, 90u};
    const std::uint8_t smsRes = 0u;
    const wire::EventAllPointsZocl evPts{10u, 20u, 30u};
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSiege, wire::kSubSiegeOtherExitZocl,
                                                  SpanOf(sExit))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAnimus, wire::kSubAnimusLevelUpZocl,
                                                  SpanOf(aLv))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeUnit, wire::kSubUnitWeaponDurZocl,
                                                  SpanOf(uDur))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeTransportShip, wire::kSubShipScheduleZocl,
                                                  SpanOf(shipSt))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeBossSms, wire::kSubBossSmsSendRes,
                                                  SpanOf(smsRes))));
    SYN_REQUIRE(serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeEffect, 37u, SpanOf(evPts))));
    SYN_REQUIRE(session.Tick(nowMs));

    events.clear();
    session.DrainEvents(events);
    bool sawSiege = false, sawAnimus = false, sawUnit = false, sawShip = false, sawSms = false, sawEffect = false,
         sawRaw = false;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* siegeEv = std::get_if<SiegeEvent>(&ev.data))
        {
            sawSiege = (siegeEv->serial == 0xA100u);
        }
        else if (const auto* aniEv = std::get_if<AnimusEvent>(&ev.data))
        {
            sawAnimus = (aniEv->animusSerial == 0xB200u);
        }
        else if (const auto* unitEv = std::get_if<UnitEvent>(&ev.data))
        {
            sawUnit = (unitEv->durability == 95u);
        }
        else if (const auto* shipEv = std::get_if<TransportShipEvent>(&ev.data))
        {
            sawShip = (shipEv->remainSec == 90u);
        }
        else if (const auto* smsEv = std::get_if<BossSmsEvent>(&ev.data))
        {
            sawSms = (smsEv->action == BossSmsEvent::Action::SendResult && smsEv->errCode == 0u);
        }
        else if (const auto* effEv = std::get_if<WorldEffectEvent>(&ev.data))
        {
            sawEffect = (effEv->value2 == 30u);
        }
        else if (std::holds_alternative<RawZoneMessageEvent>(ev.data))
        {
            sawRaw = true;
        }
    }
    SYN_CHECK(sawSiege);
    SYN_CHECK(sawAnimus);
    SYN_CHECK(sawUnit);
    SYN_CHECK(sawShip);
    SYN_CHECK(sawSms);
    SYN_CHECK(sawEffect);
    SYN_CHECK(!sawRaw);
    session.Disconnect();
}SYN_TEST(PacketCodecs, Wave3PartACodecsRoundTripAndValidation)
{
    // Notify [59, x]
    const wire::NotifyPlayTimeZocl ptWire{3u, 45u};
    const auto ptEv = DecodeNotifyPacket(wire::kSubNotifyPlayTime, SpanOf(ptWire));
    SYN_REQUIRE(ptEv.Ok());
    SYN_CHECK_EQ(ptEv.Value().hours, 3u);
    SYN_CHECK_EQ(ptEv.Value().minutes, 45u);
    const wire::NotifyBossMonsterZocl bossWire{1u, 1024u, 7u};
    const auto bossEv = DecodeNotifyPacket(wire::kSubNotifyBossMonster, SpanOf(bossWire));
    SYN_REQUIRE(bossEv.Ok());
    SYN_CHECK_EQ(bossEv.Value().value0, 1024u);
    SYN_CHECK(!DecodeNotifyPacket(wire::kSubNotifyBossMonster, {}).Ok());

    // Billing [29, x]
    const wire::BillingTimeZocl billTime{2, 1, 3600, 2026, 11, 0, 26, 3, 15};
    const auto billEv = DecodeBillingPacket(wire::kSubBillingRemainTime, SpanOf(billTime));
    SYN_REQUIRE(billEv.Ok());
    SYN_CHECK_EQ(billEv.Value().billingType, 2);
    SYN_CHECK_EQ(billEv.Value().remainSecOrMin, 3600);
    const wire::BillingExpireZocl billExp{3u, 120u};
    const auto billExpEv = DecodeBillingPacket(wire::kSubBillingExpireWarn, SpanOf(billExp));
    SYN_REQUIRE(billExpEv.Ok());
    SYN_CHECK_EQ(billExpEv.Value().remainSecOrMin, 120);
    SYN_CHECK(!DecodeBillingPacket(wire::kSubBillingExpireWarn, {}).Ok());

    // Assist [17, x]
    const std::array<std::uint16_t, 3> crc{11u, 22u, 33u};
    SYN_CHECK_EQ(EncodeAssistCastForceRequest(0x101u, 0u, 12u, 0x9001u, crc).size(), 16u);
    SYN_CHECK_EQ(EncodeAssistCastSkillRequest(4u, 0u, 12u, 0x9001u, crc).size(), 15u);
    SYN_CHECK_EQ(EncodeAssistCastClassSkillRequest(77u, 0u, 12u, 0x9001u, crc).size(), 16u);
    SYN_CHECK_EQ(EncodeAssistTowerBuildRequest(5u, {10.0f, 20.0f, 30.0f}, 9u).size(), 17u);
    SYN_CHECK_EQ(EncodeAssistTowerDestroyRequest(0x7001u).size(), 4u);
    SYN_CHECK_EQ(EncodeAssistTrapDeployRequest(6u, {10.0f, 20.0f, 30.0f}, 12u, crc).size(), 16u);
    SYN_CHECK_EQ(EncodeAssistTrapDisarmRequest(0x8001u, 7u).size(), 6u);
    SYN_CHECK_EQ(EncodeAssistRecallAnswerRequest(99u, true).size(), 3u);
    const std::uint16_t tick16 = 456u;
    const auto tickRes = DecodeAssistVitalTick(SpanOf(tick16));
    SYN_REQUIRE(tickRes.Ok());
    SYN_CHECK_EQ(tickRes.Value(), 456u);
    wire::AssistRecallInviteZocl recallInv{19u, {}};
    std::memcpy(recallInv.callerName, "Archon", 6);
    const auto recallEv = DecodeAssistPacket(wire::kSubAssistRecallInviteZocl, SpanOf(recallInv));
    SYN_REQUIRE(recallEv.Ok());
    SYN_CHECK_EQ(recallEv.Value().callerName, "Archon");
    const wire::AssistOtherBuffZocl otherBuff{1u, 0x1234u, 0x5555u};
    const auto obEv = DecodeAssistPacket(wire::kSubAssistOther, SpanOf(otherBuff));
    SYN_REQUIRE(obEv.Ok());
    SYN_CHECK_EQ(obEv.Value().effectOrItemIdx, 0x1234u);
    SYN_CHECK(!DecodeAssistPacket(wire::kSubAssistRecallInviteZocl, {}).Ok());

    // Combat [5, x]
    SYN_CHECK_EQ(EncodeAttackCounterRequest(1u, 0u, 0xFFFFu, 100, 200).size(), 9u);
    SYN_CHECK_EQ(EncodeAttackSiegeRequest(0u, 5u, 100, 200, 1u, 0xFFFFu).size(), 12u);
    const wire::AttackFixedHitZocl towerHit{0xA001u, 1u, 0u, 0u, 0xB001u, 777u};
    const auto cbtEv = DecodeCombatExtendedPacket(wire::kSubAttackTowerZocl, SpanOf(towerHit), WireMode::Vanilla415);
    SYN_REQUIRE(cbtEv.Ok());
    SYN_CHECK_EQ(cbtEv.Value().targets.size(), 1u);
    SYN_CHECK_EQ(cbtEv.Value().targets[0].damage, 777u);
    const wire::AttackCounterHpZocl ctrHp{0u, 9876u};
    const auto ctrEv = DecodeCombatExtendedPacket(wire::kSubAttackCounterHpZocl, SpanOf(ctrHp), WireMode::Vanilla415);
    SYN_REQUIRE(ctrEv.Ok());
    SYN_CHECK_EQ(ctrEv.Value().value, 9876u);
    SYN_CHECK(!DecodeCombatExtendedPacket(wire::kSubAttackStiffLockZocl, {}, WireMode::Vanilla415).Ok());

    // Map [8, x]
    SYN_CHECK_EQ(EncodeMapBindPointRequest(14).size(), 2u);
    SYN_CHECK_EQ(EncodeMapRecallRequest(3u).size(), 2u);
    wire::MapPortalCreateZocl pCreate{21u, 22u, 0x998877u, {}, {110, 20, -50}};
    const auto mapEv = DecodeMapExtendedPacket(wire::kSubMapPortalCreateZocl, SpanOf(pCreate));
    SYN_REQUIRE(mapEv.Ok());
    SYN_CHECK_EQ(mapEv.Value().serialOrMap, 0x998877u);
    SYN_CHECK(!DecodeMapExtendedPacket(wire::kSubMapBindInfoZocl, {}).Ok());

    // Chat [2, x]
    wire::ChatSpecialHeaderZocl chatHdr{7u, 0u, 0x4242u, {}, 2u, 0u, 5u};
    std::memcpy(chatHdr.senderName, "Whisperer", 9);
    std::vector<std::uint8_t> chatPkt(sizeof(chatHdr) + 5u);
    std::memcpy(chatPkt.data(), &chatHdr, sizeof(chatHdr));
    std::memcpy(chatPkt.data() + sizeof(chatHdr), "hello", 5);
    const auto chatEv = DecodeChatExtendedPacket(wire::kSubChatSpecialReceiptZocl, chatPkt);
    SYN_REQUIRE(chatEv.Ok());
    SYN_CHECK_EQ(chatEv.Value().senderName, "Whisperer");
    SYN_CHECK_EQ(chatEv.Value().text, "hello");
    SYN_CHECK(!DecodeChatExtendedPacket(wire::kSubChatSpecialReceiptZocl, {}).Ok());
}

namespace
{
bool DriveWave3FieldReady(ZoneSession& session, LoopbackPeerTransport& serverTx, VcAes& serverAes,
                          FrameStreamDecoder& srvDec, std::uint64_t nowMs)
{
    serverAes.InitNativeServerKeys();
    DefaultSetData handoff{};
    handoff.masterKey = {0x10203040u, 0x50607080u, 0x90A0B0C0u, 0xD0E0F001u};
    handoff.accountId = "wave3user";
    handoff.accountSerial = 0x93001u;
    handoff.accountSerialEcho = 0x93001u;

    if (!session.BeginConnect(handoff, nowMs))
        return false;
    DecodedMessage msg{};
    if (!DrainPeerFrame(serverTx, srvDec, msg))
        return false;

    const wire::EnterWorldResultZone enterRes{0, 0, 0};
    if (!serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOf(enterRes))))
        return false;
    if (!session.Tick(nowMs) || !DrainPeerFrame(serverTx, srvDec, msg))
        return false;

    wire::RegedCharResultZone charList{};
    charList.charNum = 1;
    std::memcpy(charList.regedList[0].avatorName, "Wave3Hero", 10);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5);
    if (!serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOf(charList))))
        return false;
    if (!session.Tick(nowMs) || !DrainPeerFrame(serverTx, srvDec, msg))
        return false;

    const wire::SelCharResultZone selRes{0, 0, 0x93001u, 100u, 100u};
    if (!serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOf(selRes))))
        return false;
    if (!session.Tick(nowMs))
        return false;
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
    }

    BaseDownloadState base{};
    base.retCode = 0;
    base.mapIndex = 1;
    if (!serverTx.Send(
            BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes, EncodeBaseDownloadResult(base))))
        return false;
    if (!session.Tick(nowMs) || !session.IsFieldReady())
        return false;

    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
    }
    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    return true;
}

void DrainAllPeerFrames(LoopbackPeerTransport& serverTx, FrameStreamDecoder& srvDec,
                        std::vector<DecodedMessage>& out)
{
    DecodedMessage msg{};
    while (DrainPeerFrame(serverTx, srvDec, msg))
    {
        out.push_back(std::move(msg));
    }
}
} // namespace

SYN_TEST(ZoneSession, Wave3PartANotifyBillingAssistCombatMapChat)
{
    auto chan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(chan);
    LoopbackPeerTransport serverTx(chan);

    ZoneSessionConfig cfg;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    cfg.autoRequestShapes = false;
    ZoneSession session(clientTx, cfg);
    VcAes serverAes;
    FrameStreamDecoder srvDec(true, &serverAes);
    SYN_REQUIRE(DriveWave3FieldReady(session, serverTx, serverAes, srvDec, 1000));

    SYN_REQUIRE(session.SendAssistCastForce(1u, 0u, 2u, 3u));
    SYN_REQUIRE(session.SendAssistTowerBuild(4u, {10.0f, 0.0f, 20.0f}, 5u));
    SYN_REQUIRE(session.SendAttackCounter(1u, 0u, 0xFFFFu, 10, 20));
    SYN_REQUIRE(session.SendMapBindPoint(8));
    SYN_REQUIRE(session.SendMapRecall(9u));

    std::vector<DecodedMessage> sent;
    DrainAllPeerFrames(serverTx, srvDec, sent);
    SYN_CHECK_EQ(sent.size(), 5u);
    SYN_CHECK_EQ(sent[0].type, wire::kTypeAssist);
    SYN_CHECK_EQ(sent[0].subType, wire::kSubAssistCastForceReq);
    SYN_CHECK_EQ(sent[3].type, wire::kTypeMap);
    SYN_CHECK_EQ(sent[3].subType, wire::kSubMapBindPointReq);

    const wire::NotifyBossMonsterZocl boss{0u, 512u, 2u};
    const wire::BillingExpireZocl bill{2u, 60u};
    const std::uint32_t hpTick = 4321u;
    const wire::AttackWeaponDurZocl wDur{1u, 0u, 88u};
    const wire::MapBindInfoZocl bInfo{0u, 5u, 120u};
    const wire::ChatLeaderNotifyZocl ldr{"Patriarch", 1u};
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeNotify, wire::kSubNotifyBossMonster, SpanOf(boss))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeBilling, wire::kSubBillingExpireWarn, SpanOf(bill))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAssist, wire::kSubAssistHpTick, SpanOf(hpTick))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAttack, wire::kSubAttackWeaponDurZocl, SpanOf(wDur))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeMap, wire::kSubMapBindInfoZocl, SpanOf(bInfo))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeChat, wire::kSubChatLeaderNotifyZocl, SpanOf(ldr))));
    SYN_REQUIRE(session.Tick(1100));

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    bool sawNotify = false, sawBilling = false, sawHp = false, sawCombat = false, sawMap = false, sawChat = false,
         sawRaw = false;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* n = std::get_if<NotifyEvent>(&ev.data))
            sawNotify = (n->value0 == 512u);
        else if (const auto* b = std::get_if<BillingEvent>(&ev.data))
            sawBilling = (b->remainSecOrMin == 60);
        else if (const auto* v = std::get_if<VitalsChangedEvent>(&ev.data))
            sawHp = (v->hp.has_value() && *v->hp == 4321u);
        else if (const auto* c = std::get_if<CombatExtendedEvent>(&ev.data))
            sawCombat = (c->value == 88u);
        else if (const auto* m = std::get_if<MapExtendedEvent>(&ev.data))
            sawMap = (m->serialOrMap == 5u && m->timerSec == 120u);
        else if (const auto* ch = std::get_if<ChatExtendedEvent>(&ev.data))
            sawChat = (ch->senderName == "Patriarch");
        else if (std::holds_alternative<RawZoneMessageEvent>(ev.data))
            sawRaw = true;
    }
    SYN_CHECK(sawNotify);
    SYN_CHECK(sawBilling);
    SYN_CHECK(sawHp);
    SYN_CHECK(sawCombat);
    SYN_CHECK(sawMap);
    SYN_CHECK(sawChat);
    SYN_CHECK(!sawRaw);
    session.Disconnect();
}SYN_TEST(PacketCodecs, Wave3PartBCodecsRoundTripAndValidation)
{
    // Party [16, x]
    SYN_CHECK_EQ(EncodePartyApplyRequest(12u).size(), 2u);
    SYN_CHECK_EQ(EncodePartyJoinAcceptRequest(3u, 0x99u).size(), 6u);
    SYN_CHECK_EQ(EncodePartyKickRequest(0x44u).size(), 4u);
    SYN_CHECK_EQ(EncodePartyLeaderTransferRequest(0x55u).size(), 4u);
    SYN_CHECK_EQ(EncodePartyLockRequest(true).size(), 1u);
    SYN_CHECK_EQ(EncodePartyLootShareRequest(2u).size(), 1u);
    const auto rInvite = EncodePartyRemoteInviteRequest("Healer");
    SYN_REQUIRE(rInvite.Ok());
    SYN_CHECK_EQ(rInvite.Value().size(), 17u);
    SYN_CHECK(!EncodePartyRemoteInviteRequest("").Ok());
    std::vector<std::uint8_t> joinerPkt(sizeof(wire::PartyJoinerListHeaderZocl) + sizeof(wire::PartyMemberEntryWire),
                                        0);
    joinerPkt[0] = 2u;
    joinerPkt[1] = 1u;
    wire::PartyMemberEntryWire pEntry{7u, 0x1020u, {}};
    std::memcpy(pEntry.name, "Mate", 4);
    std::memcpy(joinerPkt.data() + 2, &pEntry, sizeof(pEntry));
    const auto partyEv = DecodePartyExtendedPacket(wire::kSubPartyJoinerListZocl, joinerPkt);
    SYN_REQUIRE(partyEv.Ok());
    SYN_CHECK_EQ(partyEv.Value().members.size(), 1u);
    SYN_CHECK_EQ(partyEv.Value().members[0].name, "Mate");
    SYN_CHECK(!DecodePartyExtendedPacket(wire::kSubPartyJoinerListZocl, {}).Ok());

    // HSKQuest / ChipWar [25, x]
    SYN_CHECK_EQ(EncodeHskMineWarpRequest().size(), 1u);
    wire::HolyChipBreakZocl cBreak{1u, 0u, 0u, {}, 77u, 0x3344u};
    std::memcpy(cBreak.breakerName, "ChipBreaker", 11);
    const auto hskEv = DecodeHskWarPacket(wire::kSubHolyChipBreakZocl, SpanOf(cBreak));
    SYN_REQUIRE(hskEv.Ok());
    SYN_CHECK_EQ(hskEv.Value().name, "ChipBreaker");
    SYN_CHECK_EQ(hskEv.Value().serial, 0x3344u);
    const wire::HolyKeeperHpZocl kHp{0xABCDu, 1u, 5000u};
    const auto kEv = DecodeHskWarPacket(wire::kSubHolyKeeperHpZocl, SpanOf(kHp));
    SYN_REQUIRE(kEv.Ok());
    SYN_CHECK_EQ(kEv.Value().hpRatio, 0.5f);
    SYN_CHECK(!DecodeHskWarPacket(wire::kSubHolyChipBreakZocl, {}).Ok());

    // BattleDungeon [35, x]
    SYN_CHECK_EQ(EncodeBattleDungeonOpenGateRequest(0x11u).size(), 4u);
    SYN_CHECK_EQ(EncodeBattleDungeonEnterRequest(2u, 0x22u).size(), 6u);
    const wire::BattleDungeonEnterResZocl bdEnter{0u, 0u, 12u, 100, 20, -30};
    const auto bdEv = DecodeBattleDungeonPacket(wire::kSubBattleDungeonEnterRes, SpanOf(bdEnter));
    SYN_REQUIRE(bdEv.Ok());
    SYN_CHECK_EQ(bdEv.Value().mapCode, 12u);
    SYN_CHECK(!DecodeBattleDungeonPacket(wire::kSubBattleDungeonEnterRes, {}).Ok());

    // Trunk [34, x]
    const auto tPw = EncodeTrunkCreatePasswordRequest("pw1234", 1u, "blue");
    SYN_REQUIRE(tPw.Ok());
    SYN_CHECK_EQ(tPw.Value().size(), 31u);
    SYN_CHECK(!EncodeTrunkLoginRequest("").Ok());
    std::vector<std::uint8_t> trunkOpen(
        sizeof(wire::TrunkOpenHeaderZocl) + 140u * sizeof(wire::TrunkItemWire), 0);
    wire::TrunkOpenHeaderZocl tHdr{};
    tHdr.byErr = 0u;
    tHdr.dBankDalant = 50000.0;
    tHdr.dBankGold = 1200.0;
    tHdr.byStdItemCnt = 1u;
    tHdr.byStdPages = 2u;
    wire::TrunkItemWire tSlot{};
    tSlot.wSerial = 88u;
    std::memcpy(trunkOpen.data(), &tHdr, sizeof(tHdr));
    std::memcpy(trunkOpen.data() + sizeof(tHdr) + 40u * sizeof(wire::TrunkItemWire), &tSlot, sizeof(tSlot));
    const auto tEv = DecodeTrunkPacket(wire::kSubTrunkOpenRes, trunkOpen);
    SYN_REQUIRE(tEv.Ok());
    SYN_CHECK_EQ(tEv.Value().stdItems.size(), 1u);
    SYN_CHECK_EQ(tEv.Value().stdItems[0].serial, 88u);
    SYN_CHECK(!DecodeTrunkPacket(wire::kSubTrunkOpenRes, {}).Ok());

    // ItemTrade P2P [18, x] & UTS [30, x]
    SYN_CHECK_EQ(EncodeTradeAddItemRequest(0u, 0x10u, 2u, 5u).size(), 7u);
    const wire::TradeCompleteZocl trDone{9000u, 50u, 12u, 1u};
    const auto trEv = DecodeTradeP2pPacket(wire::kSubTradeCompleteZocl, SpanOf(trDone));
    SYN_REQUIRE(trEv.Ok());
    SYN_CHECK(trEv.Value().success);
    SYN_CHECK_EQ(trEv.Value().newDalant, 9000u);

    const std::array<wire::UtsBuyEntryClzo, 1> buys{wire::UtsBuyEntryClzo{0x777u, 2500u}};
    SYN_CHECK_EQ(EncodeUtsBuyRequest(1u, 2u, 3u, buys, 0x88u).size(), 93u);
    std::vector<std::uint8_t> utsSearch(
        sizeof(wire::UtsSearchResultHeaderZocl) + sizeof(wire::UtsSearchEntryWire), 0);
    wire::UtsSearchResultHeaderZocl uHdr{0u, 0u, 1u, 1u, 2u, 3u, 0u, 42u, {}, 1u};
    wire::UtsSearchEntryWire uItem{0x555u, 0u, 300u, 10u, 20u, 0xFFFFFFFFu, 15000u, {}};
    std::memcpy(utsSearch.data(), &uHdr, sizeof(uHdr));
    std::memcpy(utsSearch.data() + sizeof(uHdr), &uItem, sizeof(uItem));
    const auto uEv = DecodeUtsPacket(wire::kSubUtsSearchRes, utsSearch);
    SYN_REQUIRE(uEv.Ok());
    SYN_CHECK_EQ(uEv.Value().searchResults.size(), 1u);
    SYN_CHECK_EQ(uEv.Value().searchResults[0].price, 15000u);

    // Item [7, x], Resource [14, x], CashShop [57, x]
    const wire::ItemSlotRefWire sRef{0u, 10u, 0u};
    SYN_CHECK_EQ(EncodeItemTalicUpgradeRequest(sRef, sRef, sRef, {}).size(), 13u);
    const std::array<wire::ItemMixSlotWire, 2> mixSlots{{{1u, 2u}, {3u, 4u}}};
    SYN_CHECK_EQ(EncodeItemMixRequest(1u, mixSlots).size(), 73u);
    const std::uint8_t upgRes = 100u;
    const auto iEv = DecodeItemWave3Packet(wire::kSubItemTalicUpgradeRes, SpanOf(upgRes));
    SYN_REQUIRE(iEv.Ok());
    SYN_CHECK_EQ(iEv.Value().errCode, 100u);

    std::vector<std::uint8_t> oreRes(sizeof(wire::OreProcResultHeaderZocl) + sizeof(wire::OreProcOutputWire), 0);
    wire::OreProcResultHeaderZocl oHdr{0u, 4u, 8000u, 0u, 1u};
    wire::OreProcOutputWire oOut{55u, 3u};
    std::memcpy(oreRes.data(), &oHdr, sizeof(oHdr));
    std::memcpy(oreRes.data() + sizeof(oHdr), &oOut, sizeof(oOut));
    const auto rEv = DecodeResourcePacket(wire::kSubOreProcRes, oreRes);
    SYN_REQUIRE(rEv.Ok());
    SYN_CHECK_EQ(rEv.Value().oreProcOutputs.size(), 1u);
    SYN_CHECK_EQ(rEv.Value().oreProcOutputs[0].bootyIndex, 55u);

    const std::array<wire::CashShopBuyEntryWire, 1> csCart{wire::CashShopBuyEntryWire{500u, 0u, 1u, 10u, 1u, 0u, {}, 0u}};
    SYN_CHECK_EQ(EncodeCashShopBuyRequest(0u, csCart).size(), 15u + 44u);
    std::vector<std::uint8_t> csRes(
        sizeof(wire::CashShopBuyResHeaderZocl) + sizeof(wire::CashShopPurchasedItemWire), 0);
    wire::CashShopBuyResHeaderZocl cHdr{2500u, 1u, 0u};
    wire::CashShopPurchasedItemWire cItem{1u, 10u, 1u, 0u, 0x999u, 0u, 0u};
    std::memcpy(csRes.data(), &cHdr, sizeof(cHdr));
    std::memcpy(csRes.data() + sizeof(cHdr), &cItem, sizeof(cItem));
    const auto csEv = DecodeCashShopPacket(wire::kSubCashShopBuyRes, csRes);
    SYN_REQUIRE(csEv.Ok());
    SYN_CHECK_EQ(csEv.Value().cashBalance, 2500u);
    SYN_CHECK_EQ(csEv.Value().purchasedItems.size(), 1u);
    SYN_CHECK(!DecodeCashShopPacket(wire::kSubCashShopBuyRes, {}).Ok());
}

SYN_TEST(ZoneSession, Wave3PartBFullSessionDispatchAndTradeKeyCaching)
{
    auto chan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(chan);
    LoopbackPeerTransport serverTx(chan);

    ZoneSessionConfig cfg;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    cfg.autoRequestShapes = false;
    ZoneSession session(clientTx, cfg);
    VcAes serverAes;
    FrameStreamDecoder srvDec(true, &serverAes);
    SYN_REQUIRE(DriveWave3FieldReady(session, serverTx, serverAes, srvDec, 1000));

    // Verify S2C [18,6] caches codeKey and SendTradeConfirm echoes it verbatim
    wire::TradeSeedZocl startWire{1u, 0x1111u, 5u, 2u, 0x2222u, 6u, {}};
    for (std::uint8_t i = 0; i < 16; ++i)
    {
        startWire.byCodeKey[i] = static_cast<std::uint8_t>(0xA0u + i);
    }
    const wire::HolyMineControlZocl mineCtrl{0u, 2u};
    const wire::BattleDungeonKillCountZocl bdKill{1u, 25u};
    const wire::TrunkMoneyIoResZocl trMoney{0u, 1000.0, 200.0, 500u, 50u, 10u};
    const wire::UtsTaxRateResZocl utsTax{5u, 1u, 2u, {}};
    const std::uint8_t makeOk = 0u;
    const wire::PersonalMineBatGaugeZocl batGauge{0u, 900u, 0u};
    const wire::CashShopStockZocl csStock{2u, 404u, 7u};

    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeTrade, wire::kSubTradeSeed, SpanOf(startWire))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeHolySys, wire::kSubHolyMineControlZocl, SpanOf(mineCtrl))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeBattleDungeon, wire::kSubBattleDungeonKillCountZocl, SpanOf(bdKill))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeTrunk, wire::kSubTrunkMoneyIoRes, SpanOf(trMoney))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeUts, wire::kSubUtsTaxRateRes, SpanOf(utsTax))));
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeItem, wire::kSubItemMakeRes, SpanOf(makeOk))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeResource, wire::kSubPersonalMineBatGaugeZocl, SpanOf(batGauge))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeCashShop, wire::kSubCashShopStockZocl, SpanOf(csStock))));
    SYN_REQUIRE(session.Tick(1100));

    SYN_REQUIRE(session.SendTradeConfirm());
    SYN_REQUIRE(session.SendHskMineWarp());
    SYN_REQUIRE(session.SendBattleDungeonEnter(3u, 0x33u));
    SYN_REQUIRE(session.SendCashShopOpen());

    std::vector<DecodedMessage> sent;
    DrainAllPeerFrames(serverTx, srvDec, sent);
    SYN_CHECK_EQ(sent.size(), 4u);
    SYN_CHECK_EQ(sent[0].type, wire::kTypeTrade);
    SYN_CHECK_EQ(sent[0].subType, wire::kSubTradeOkReq);
    SYN_REQUIRE(sent[0].payload.size() == 16u);
    SYN_CHECK_EQ(sent[0].payload[0], 0xA0u);
    SYN_CHECK_EQ(sent[0].payload[15], 0xAFu);

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    bool sawTrade = false, sawHsk = false, sawBd = false, sawTrunk = false, sawUts = false, sawItem = false,
         sawRes = false, sawCs = false, sawRaw = false;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* t = std::get_if<TradeP2pEvent>(&ev.data))
            sawTrade = (t->codeKey[0] == 0xA0u);
        else if (const auto* h = std::get_if<HskWarEvent>(&ev.data))
            sawHsk = (h->raceCode == 2u);
        else if (const auto* b = std::get_if<BattleDungeonEvent>(&ev.data))
            sawBd = (b->itemOrKillCount == 25u);
        else if (const auto* tr = std::get_if<TrunkEvent>(&ev.data))
            sawTrunk = (tr->bankDalant == 1000.0);
        else if (const auto* u = std::get_if<UtsEvent>(&ev.data))
            sawUts = (u->taxRate == 5u);
        else if (const auto* ic = std::get_if<ItemCraftEvent>(&ev.data))
            sawItem = (ic->action == ItemCraftEvent::Action::MakeResult);
        else if (const auto* r = std::get_if<ResourceEvent>(&ev.data))
            sawRes = (r->batteryOrDur == 900u);
        else if (const auto* cs = std::get_if<CashShopEvent>(&ev.data))
            sawCs = (cs->remainStock == 7u);
        else if (std::holds_alternative<RawZoneMessageEvent>(ev.data))
            sawRaw = true;
    }
    SYN_CHECK(sawTrade);
    SYN_CHECK(sawHsk);
    SYN_CHECK(sawBd);
    SYN_CHECK(sawTrunk);
    SYN_CHECK(sawUts);
    SYN_CHECK(sawItem);
    SYN_CHECK(sawRes);
    SYN_CHECK(sawCs);
    SYN_CHECK(!sawRaw);
    session.Disconnect();
}
SYN_TEST(PacketCodecs, Wave4CodecsRoundTripAndValidation)
{
    // 1. ItemArrangement [13, x] + UILock [13, 127..137]
    SYN_CHECK_EQ(EncodeInvStorageMoveRequest(1u, 0x0102u, 0x0304u).size(), sizeof(wire::InvStorageMoveReqClzo));
    SYN_CHECK_EQ(EncodeInvStackSplitRequest(0x0200u, 15u).size(), sizeof(wire::InvStackSplitReqClzo));
    SYN_CHECK_EQ(EncodeInvStackMergeRequest(0x0200u, 0x0201u, 10u).size(), sizeof(wire::InvStackMergeReqClzo));
    const std::array<InvSlotMoveEntry, 1> slotMoves{{{0u, 0x11223344u, 7u}}};
    SYN_CHECK_EQ(EncodeInvAlterSlotRequest(slotMoves).size(), 1u + 6u);
    const std::array<InvLinkSlotEntry, 2> links{{{0u, 1u, 100u}, {1u, 2u, 200u}}};
    SYN_CHECK_EQ(EncodeInvLinkBoardSaveRequest(1u, links).size(),
                 sizeof(wire::InvLinkBoardSaveHeaderClzo) + 2u * sizeof(wire::InvLinkSlotEntryClzo));
    SYN_CHECK_EQ(EncodeInvMinimapPingRequest(2u, 125.0f, -40.0f).size(), 9u);

    const wire::InvStackSplitResZocl splitWire{0u, 0x0010u, 85u, 0x0011u, 15u};
    const auto splitEv = DecodeItemArrangementPacket(wire::kSubInvBagSplitRes, SpanOf(splitWire));
    SYN_REQUIRE(splitEv.Ok());
    SYN_CHECK_EQ(splitEv.Value().serial16, 0x0010u);
    SYN_CHECK_EQ(splitEv.Value().newSerial16, 0x0011u);
    SYN_CHECK_EQ(splitEv.Value().newQty, 15u);

    const wire::InvWarRatioZocl warWire{100u, 60u, 1000u, 450u};
    const auto warEv = DecodeItemArrangementPacket(wire::kSubInvWarRatioZocl, SpanOf(warWire));
    SYN_REQUIRE(warEv.Ok());
    SYN_CHECK_EQ(warEv.Value().warLeftCur, 60u);
    SYN_CHECK_EQ(warEv.Value().warRightCur, 450u);

    const auto lockCreateReq = EncodeUiLockCreateRequest("1234", "1234", 2u, "blue");
    SYN_REQUIRE(lockCreateReq.Ok());
    SYN_CHECK_EQ(lockCreateReq.Value().size(), sizeof(wire::UiLockCreateReqClzo));
    const auto lockCreateMismatch = EncodeUiLockCreateRequest("1234", "9999", 2u, "blue");
    SYN_CHECK(!lockCreateMismatch.Ok());
    const auto lockCertifyReq = EncodeUiLockCertifyRequest("1234");
    SYN_REQUIRE(lockCertifyReq.Ok());
    SYN_CHECK_EQ(lockCertifyReq.Value().size(), sizeof(wire::UiLockCertifyReqClzo));
    const wire::UiLockCertifyResZocl lockCertRes{1u, 2u};
    const auto lockCertEv = DecodeItemArrangementPacket(wire::kSubUiLockCertifyRes, SpanOf(lockCertRes));
    SYN_REQUIRE(lockCertEv.Ok());
    SYN_CHECK_EQ(lockCertEv.Value().errCode, 1u);
    SYN_CHECK_EQ(lockCertEv.Value().failCount, 2u);
    SYN_CHECK(!DecodeItemArrangementPacket(wire::kSubInvBagSplitRes, {}).Ok());

    // 2. Journal [24, x] Wave-4
    SYN_CHECK_EQ(EncodeQuestRewardSelectRequest(1u, 2u, 0u).size(), sizeof(wire::QuestRewardSelectReqClzo));
    SYN_CHECK_EQ(EncodeQuestCodeRequest(0x44u).size(), 4u);
    SYN_CHECK_EQ(EncodeNpcQuestAcceptRequest(0x5555u, 7u).size(), 8u);
    SYN_CHECK_EQ(EncodeNpcQuestListRequest(0x5555u).size(), 4u);

    const wire::QuestTimerSyncZocl qTimer{3u, 1800u};
    const auto qTimerEv = DecodeJournalWave4Packet(wire::kSubQuestTimerSyncZocl, SpanOf(qTimer));
    SYN_REQUIRE(qTimerEv.Ok());
    SYN_CHECK_EQ(qTimerEv.Value().questSlot, 3u);
    SYN_CHECK_EQ(qTimerEv.Value().remainSec, 1800u);

    const wire::QuestItemGrantNoticeZocl qGrant{4u, 777u};
    const auto qGrantEv = DecodeJournalWave4Packet(wire::kSubQuestItemGrantNoticeZocl, SpanOf(qGrant));
    SYN_REQUIRE(qGrantEv.Ok());
    SYN_CHECK_EQ(qGrantEv.Value().tableCode, 4u);
    SYN_CHECK_EQ(qGrantEv.Value().questIndex, 777u);
    SYN_CHECK(!DecodeJournalWave4Packet(wire::kSubQuestTimerSyncZocl, {}).Ok());

    // 3. ItemTrade / NPC Store [12, x] Wave-4
    const std::array<StoreBuyCartEntry, 1> buyCart{{{2u, 9001u, 3u}}};
    SYN_CHECK_EQ(EncodeStoreBuyCartRequest(10u, 0x777u, buyCart).size(), 15u);
    const std::array<StoreSellCartEntry, 1> sellCart{{{0u, 0x0022u, 2u}}};
    SYN_CHECK_EQ(EncodeStoreSellCartRequest(10u, 0x777u, sellCart).size(), 13u);
    SYN_CHECK_EQ(EncodeStoreCurrencyExchangeRequest(5000u).size(), 4u);
    SYN_CHECK_EQ(EncodeStoreBuffBuyRequest(12u, 1u).size(), sizeof(wire::StoreBuffBuyReqClzo));

    const wire::StoreExchangeResZocl exRes{0u, 12000u, 450u};
    const auto exEv = DecodeStoreWave4Packet(wire::kSubStoreExchangeRes, SpanOf(exRes));
    SYN_REQUIRE(exEv.Ok());
    SYN_CHECK(exEv.Value().success);
    SYN_CHECK_EQ(exEv.Value().dalant, 12000u);
    SYN_CHECK_EQ(exEv.Value().gold, 450u);

    std::vector<std::uint8_t> stockBuf(
        sizeof(wire::StoreLimitedStockHeaderZocl) + sizeof(wire::StoreLimitedStockEntryZocl), 0);
    const wire::StoreLimitedStockHeaderZocl stHdr{0x888u, 1u};
    const wire::StoreLimitedStockEntryZocl stEntry{0x1234u, 0u, 9u};
    std::memcpy(stockBuf.data(), &stHdr, sizeof(stHdr));
    std::memcpy(stockBuf.data() + sizeof(stHdr), &stEntry, sizeof(stEntry));
    const auto stEv = DecodeStoreWave4Packet(wire::kSubStoreLimitedStockZocl, stockBuf);
    SYN_REQUIRE(stEv.Ok());
    SYN_REQUIRE(stEv.Value().stockEntries.size() == 1u);
    SYN_CHECK_EQ(stEv.Value().stockEntries[0].remainStock, 9u);
    SYN_CHECK(!DecodeStoreWave4Packet(wire::kSubStoreLimitedStockZocl, std::span<const std::uint8_t>(stockBuf).first(4)).Ok());

    // 4. Position [4, x] & Event C2S [11, 24/26/28]
    SYN_CHECK_EQ(EncodeMoveModeChangeRequest(1u).size(), sizeof(wire::MoveTypeChangeReqClzo));
    SYN_CHECK_EQ(EncodePositionParamRequest(0x11u).size(), sizeof(wire::PositionParamReqClzo));
    SYN_CHECK_EQ(EncodeLimitMapExitRequest(0u).size(), sizeof(wire::LimitMapExitReqClzo));
    SYN_CHECK_EQ(EncodeEventClassInitConfirmRequest(2u).size(), sizeof(wire::EventClassInitConfirmReqClzo));
    SYN_CHECK_EQ(EncodeEventClassInitCheckRequest().size(), sizeof(wire::EventPadReqClzo));
    SYN_CHECK_EQ(EncodeEventPvpResetRequest().size(), sizeof(wire::EventPadReqClzo));

    wire::AnimusFixPositionZocl animusFix{11u, 22u, 0x999u, {10, 20, 30}, {40, 50}, 55u, 4200u, 0x101u, 3.5f};
    const auto animusEv = DecodePositionWave4Packet(wire::kSubAnimusFixPos, SpanOf(animusFix));
    SYN_REQUIRE(animusEv.Ok());
    SYN_CHECK_EQ(animusEv.Value().serial, 0x999u);
    SYN_CHECK_EQ(animusEv.Value().hpOrBuildSec, 4200u);

    const wire::LimitMapWarpZocl warpWire{0u, 4u, {100, 10, -200}};
    const auto warpEv = DecodePositionWave4Packet(wire::kSubLimitMapWarpZocl, SpanOf(warpWire));
    SYN_REQUIRE(warpEv.Ok());
    SYN_CHECK_EQ(warpEv.Value().mapOrRace, 4u);
    SYN_CHECK(!DecodePositionWave4Packet(wire::kSubLimitMapWarpZocl, {}).Ok());

    // 5. Guild [27, 41..126]
    SYN_CHECK_EQ(EncodeGuildBattleInfoRequest(1u, 0u).size(), 5u);
    SYN_CHECK_EQ(EncodeGuildBattleChallengeRequest(0xABCDEu, 2u, 1u).size(), 6u);
    SYN_CHECK_EQ(EncodeGuildRoomRentRequest(7u, 1u).size(), sizeof(wire::GuildRoomRentReqClzo));
    const std::array<GuildElectionSlateEntry, 1> slate{{{"CandidateOne", 1u}}};
    const auto slateReq = EncodeGuildElectionSlateRequest(slate);
    SYN_REQUIRE(slateReq.Ok());
    SYN_CHECK_EQ(slateReq.Value().size(), sizeof(wire::GuildElectionSlateReqClzo));
    SYN_CHECK_EQ(EncodeGuildManageCommandRequest(3u, {1u, 2u, 3u, 4u}).size(), sizeof(wire::GuildManageCommandReqClzo));

    const wire::GuildBattleRewardZocl gbReward{1u, 50000.0};
    const auto gbEv = DecodeGuildWave4Packet(wire::kSubGuildBattleRewardZocl, SpanOf(gbReward));
    SYN_REQUIRE(gbEv.Ok());
    SYN_CHECK_EQ(gbEv.Value().sideOrTab, 1u);
    SYN_CHECK_EQ(gbEv.Value().reward, 50000.0);

    wire::GuildAllianceVoteResZocl allyVote{0u, {}};
    std::memcpy(allyVote.guildName, "RedLegion", 10);
    const auto allyEv = DecodeGuildWave4Packet(wire::kSubGuildAllianceVoteResZocl, SpanOf(allyVote));
    SYN_REQUIRE(allyEv.Ok());
    SYN_CHECK_EQ(allyEv.Value().primaryName, "RedLegion");
    SYN_CHECK(!DecodeGuildWave4Packet(wire::kSubGuildBattleRewardZocl, {}).Ok());
}

SYN_TEST(ZoneSession, Wave4FullSessionDispatchAndSenders)
{
    auto chan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(chan);
    LoopbackPeerTransport serverTx(chan);

    ZoneSessionConfig cfg;
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    cfg.autoRequestShapes = false;
    ZoneSession session(clientTx, cfg);
    VcAes serverAes;
    FrameStreamDecoder srvDec(true, &serverAes);
    SYN_REQUIRE(DriveWave3FieldReady(session, serverTx, serverAes, srvDec, 1000));

    // Dispatch S2C Wave-4 frames for all 5 S2C Wave-4 modules via ZoneSession
    const wire::InvPvpStatsZocl pvpWire{12u, 3u, 900.5, 45.0};
    const wire::UiLockCreateResZocl lockCreateRes{0u, 3u};
    const wire::QuestTimerSyncZocl qSync{2u, 600u};
    const wire::StoreExchangeRatesZocl storeRates{1u, 1500.0f, 120.0f, 5u, {10u, 20u, 30u}, 2.5f};
    const wire::TowerStateZocl towerState{0x5050u, 2u};
    const wire::GuildRoomEnterResZocl roomRes{0u, 0u, 12u, 0u, {50, 10, -50}, 3600u};
    wire::GuildGradeEmblemZocl wave1Guild{0x7777u, 2u, 11u, 22u, 0u, 0u, 0u};

    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeInventory, wire::kSubInvPvpStatsZocl, SpanOf(pvpWire))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeInventory, wire::kSubUiLockCreateRes, SpanOf(lockCreateRes))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeJournal, wire::kSubQuestTimerSyncZocl, SpanOf(qSync))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeItemTrade, wire::kSubStoreExchangeRatesZocl, SpanOf(storeRates))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeMove, wire::kSubTowerStateZocl, SpanOf(towerState))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeGuild, wire::kSubGuildRoomEnterResZocl, SpanOf(roomRes))));
    SYN_REQUIRE(serverTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeGuild, wire::kSubGuildGradeEmblemZocl, SpanOf(wave1Guild))));

    SYN_REQUIRE(session.Tick(1100));

    // Exercise C2S Wave-4 senders across Inventory/UILock, Journal, Store, Position, Event, Guild
    SYN_REQUIRE(session.SendInvBagSplit(0x0010u, 5u));
    SYN_REQUIRE(session.SendUiLockCertify("5678"));
    SYN_REQUIRE(session.SendQuestGiveUp(2u));
    SYN_REQUIRE(session.SendStoreListQuery());
    SYN_REQUIRE(session.SendMoveModeChange(1u));
    SYN_REQUIRE(session.SendEventClassInitConfirm(3u));
    SYN_REQUIRE(session.SendGuildManageCommand(1u, {10u, 20u, 0u, 0u}));

    std::vector<DecodedMessage> sent;
    DrainAllPeerFrames(serverTx, srvDec, sent);
    SYN_REQUIRE(sent.size() == 7u);
    SYN_CHECK_EQ(sent[0].type, wire::kTypeInventory);
    SYN_CHECK_EQ(sent[0].subType, wire::kSubInvBagSplitReq);
    SYN_CHECK_EQ(sent[1].type, wire::kTypeInventory);
    SYN_CHECK_EQ(sent[1].subType, wire::kSubUiLockCertifyReq);
    SYN_CHECK_EQ(sent[2].type, wire::kTypeJournal);
    SYN_CHECK_EQ(sent[2].subType, wire::kSubQuestGiveUpReq);
    SYN_CHECK_EQ(sent[3].type, wire::kTypeItemTrade);
    SYN_CHECK_EQ(sent[3].subType, wire::kSubStoreListReq);
    SYN_CHECK_EQ(sent[4].type, wire::kTypeMove);
    SYN_CHECK_EQ(sent[4].subType, wire::kSubMoveTypeChangeReq);
    SYN_CHECK_EQ(sent[5].type, wire::kTypeEffect);
    SYN_CHECK_EQ(sent[5].subType, wire::kSubEventClassInitConfirmReq);
    SYN_CHECK_EQ(sent[6].type, wire::kTypeGuild);
    SYN_CHECK_EQ(sent[6].subType, wire::kSubGuildManageCommandReq);

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    bool sawPvp = false, sawLock = false, sawJournal = false, sawStore = false, sawPos = false, sawGuildW4 = false,
         sawGuildW1 = false, sawRaw = false;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* inv = std::get_if<ItemArrangementEvent>(&ev.data))
        {
            if (inv->action == ItemArrangementEvent::Action::PvpStats && inv->kills == 12u)
                sawPvp = true;
            else if (inv->action == ItemArrangementEvent::Action::UiLockCreateResult && inv->hintIdx == 3u)
                sawLock = true;
        }
        else if (const auto* jq = std::get_if<JournalWave4Event>(&ev.data))
        {
            sawJournal = (jq->questSlot == 2u && jq->remainSec == 600u);
        }
        else if (const auto* st = std::get_if<StoreWave4Event>(&ev.data))
        {
            sawStore = (st->action == StoreWave4Event::Action::ExchangeRates && st->taxRate == 5u);
        }
        else if (const auto* pos = std::get_if<PositionWave4Event>(&ev.data))
        {
            sawPos = (pos->action == PositionWave4Event::Action::TowerState && pos->serial == 0x5050u);
        }
        else if (const auto* gw4 = std::get_if<GuildWave4Event>(&ev.data))
        {
            sawGuildW4 = (gw4->action == GuildWave4Event::Action::RoomEnterResult && gw4->mapIndex == 12u);
        }
        else if (const auto* gw1 = std::get_if<GuildExtendedEvent>(&ev.data))
        {
            sawGuildW1 = (gw1->guildSerial == 0x7777u);
        }
        else if (std::holds_alternative<RawZoneMessageEvent>(ev.data))
        {
            sawRaw = true;
        }
    }
    SYN_CHECK(sawPvp);
    SYN_CHECK(sawLock);
    SYN_CHECK(sawJournal);
    SYN_CHECK(sawStore);
    SYN_CHECK(sawPos);
    SYN_CHECK(sawGuildW4);
    SYN_CHECK(sawGuildW1);
    SYN_CHECK(!sawRaw);
    session.Disconnect();
}

SYN_TEST(ZoneSession, Wave5FullRetailHandshakeToEndgameAndFuzzResilience)
{
    // 1. Oversized frame & 1 MiB stream buffer boundary hardening (sub_8953C0 / sub_893800)
    VcAes clientAes;
    clientAes.InitNativeClientKeys();
    VcAes serverAes;
    serverAes.InitNativeServerKeys();
    const std::vector<std::uint8_t> tooBigPlain(kMaxWireFrameBytes - sizeof(MsgHeader) + 1u, 0xAAu);
    SYN_CHECK(BuildPlainFrame(1u, 1u, tooBigPlain).empty());
    const std::vector<std::uint8_t> tooBigEnc(kMaxWireFrameBytes - sizeof(MsgHeader) - sizeof(AesEnvelopeHeader), 0xBBu);
    SYN_CHECK(BuildEncryptedFrame(clientAes, 1u, 1u, tooBigEnc).empty());

    FrameStreamDecoder overflowDec(false, nullptr);
    const std::vector<std::uint8_t> hugeChunk(kMaxFrameBufferBytes + 64u, 0xCCu);
    overflowDec.PushBytes(hugeChunk);
    SYN_CHECK(overflowDec.HasOverflowed());
    DecodedMessage overflowMsg{};
    SYN_CHECK(!overflowDec.NextMessage(overflowMsg).Ok());
    overflowDec.Reset();
    SYN_CHECK(!overflowDec.HasOverflowed());

    // 2. Stage 1: Full retail LoginClient [21,13]->[21,3]->[21,4]->[21,5]->[21,6]->[21,7]->[21,8]
    auto loginChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport loginClientTx(loginChan);
    LoopbackPeerTransport loginServerTx(loginChan);
    LoginClient login(loginClientTx);
    const auto ipRes = TcpTransport::ParseIpv4("127.0.0.1");
    SYN_REQUIRE(ipRes);
    SYN_REQUIRE(login.BeginConnect(ipRes.Value(), 10001u, "wave5user", "wave5pw", 0u, 0u, false));

    FrameStreamDecoder loginSrvDec(false, nullptr);
    DecodedMessage msg{};
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubLoginCryptKeyReq);

    const wire::LoginCryptKeyInform keyInform{3u, 0x19u};
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginCryptKey, SpanOf(keyInform))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubLoginAccountReq);

    wire::LoginAccountResult loginRes{};
    loginRes.retCode = 0u;
    loginRes.accountSerial = 0x50607080u;
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubLoginAccountRes, SpanOf(loginRes))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubWorldListReq);

    const std::vector<std::uint8_t> worldList{
        0u, 0u, 0u, 1u, 0x01u, 6u, 'W', 'a', 'v', 'e', '5', '\0', 0u};
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubWorldListRes, worldList)));
    SYN_REQUIRE(login.Pump());
    SYN_CHECK_EQ(login.State(), LoginState::WorldListReceived);
    SYN_REQUIRE(login.Worlds().size() == 1u);
    SYN_CHECK_EQ(login.Worlds()[0].name, std::string("Wave5"));
    SYN_CHECK(!login.SelectWorld(99u).Ok()); // Out-of-range world rejected cleanly
    SYN_REQUIRE(login.SelectWorld(0u));
    SYN_REQUIRE(DrainPeerFrame(loginServerTx, loginSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSelectWorldReq);

    wire::SelectWorldResult selWorld{};
    selWorld.retCode = 0u;
    selWorld.gateIp = ipRes.Value();
    selWorld.gatePort = 27780u;
    selWorld.masterKey[0] = 0x12345678u;
    selWorld.masterKey[1] = 0x9ABCDEF0u;
    selWorld.masterKey[2] = 0x0F1E2D3Cu;
    selWorld.masterKey[3] = 0x4B5A6978u;
    SYN_REQUIRE(loginServerTx.Send(BuildPlainFrame(wire::kTypeLogin, wire::kSubSelectWorldRes, SpanOf(selWorld))));
    SYN_REQUIRE(login.Pump());
    SYN_REQUIRE(login.IsComplete());
    const DefaultSetData handoff = login.SelectedZoneHandoff();

    // 3. Stage 2: Full retail ZoneSession AntiTamper [98,*] -> EnterWorld -> CharList -> SelChar -> 10-Burst -> FieldReady
    auto zoneChan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport zoneClientTx(zoneChan);
    LoopbackPeerTransport zoneServerTx(zoneChan);
    FrameStreamDecoder zoneSrvDec(true, &serverAes);

    ZoneSessionConfig cfg{};
    cfg.directEnterWorld = false;
    cfg.autoSelectChar = true;
    cfg.autoRequestShapes = false;
    ZoneSession session(zoneClientTx, cfg);

    std::uint64_t nowMs = 1000u;
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    SYN_CHECK_EQ(session.State(), ZoneState::SecureInitSent);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeAntiTamper);
    SYN_CHECK_EQ(msg.subType, wire::kSubSecureInit);

    const wire::AhnHsTransBuffer hsReq{};
    SYN_REQUIRE(
        zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeAntiTamper, wire::kSubSecureChallenge, SpanOf(hsReq))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSecureResponse);

    const std::uint8_t hsPass = 102u;
    SYN_REQUIRE(zoneServerTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeAntiTamper, wire::kSubSecureResult, SpanOf(hsPass))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_CHECK_EQ(session.State(), ZoneState::EnterWorldSent);
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.type, wire::kTypeSystem);
    SYN_CHECK_EQ(msg.subType, wire::kSubEnterWorldReq);

    const wire::EnterWorldResultZone enterRes{0u, 0u, 0u};
    SYN_REQUIRE(zoneServerTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubEnterWorldRes, SpanOf(enterRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubRegedCharReq);

    wire::RegedCharResultZone charList{};
    charList.charNum = 1u;
    std::memcpy(charList.regedList[0].avatorName, "Wave5Hero", 10u);
    std::memcpy(charList.regedList[0].classCode, "BWB0", 5u);
    SYN_REQUIRE(zoneServerTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubRegedCharRes, SpanOf(charList))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(DrainPeerFrame(zoneServerTx, zoneSrvDec, msg));
    SYN_CHECK_EQ(msg.subType, wire::kSubSelCharReq);

    const wire::SelCharResultZone selRes{0u, 0u, 0x50607080u, 100u, 100u};
    SYN_REQUIRE(
        zoneServerTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSystem, wire::kSubSelCharRes, SpanOf(selRes))));
    SYN_REQUIRE(session.Tick(nowMs));
    std::vector<DecodedMessage> burstMsgs;
    DrainAllPeerFrames(zoneServerTx, zoneSrvDec, burstMsgs);
    SYN_CHECK_EQ(burstMsgs.size(), 10u);

    BaseDownloadState base{};
    base.retCode = 0u;
    base.mapIndex = 3u;
    SYN_REQUIRE(zoneServerTx.Send(
        BuildEncryptedFrame(serverAes, wire::kTypeInit, wire::kSubBaseDownloadRes, EncodeBaseDownloadResult(base))));
    SYN_REQUIRE(session.Tick(nowMs));
    SYN_REQUIRE(session.IsFieldReady());

    // 4. Coalesced + 1-byte split + unknown subtype + malformed payload resilience & NetSessionStats telemetry
    const wire::InvPvpStatsZocl pvpWire{21u, 4u, 1250.0, 80.0};
    const wire::QuestTimerSyncZocl qSync{1u, 900u};
    const wire::GuildRoomEnterResZocl roomRes{0u, 0u, 5u, 0u, {10, 20, 30}, 1200u};
    const std::array<std::uint8_t, 3> truncStock{1u, 2u, 3u};
    const std::array<std::uint8_t, 2> truncRoom{0u, 1u};
    const std::array<std::uint8_t, 4> dummyUnknown{9u, 8u, 7u, 6u};

    std::vector<std::uint8_t> fuzzStream;
    auto appendFrame = [&](std::uint8_t type, std::uint8_t subType, std::span<const std::uint8_t> payload)
    {
        const auto fr = BuildEncryptedFrame(serverAes, type, subType, payload);
        fuzzStream.insert(fuzzStream.end(), fr.begin(), fr.end());
    };
    appendFrame(wire::kTypeInventory, wire::kSubInvPvpStatsZocl, SpanOf(pvpWire));
    appendFrame(200u, 1u, dummyUnknown);                         // unknown type -> unknownPacketsDropped
    appendFrame(wire::kTypeNotify, 250u, dummyUnknown);          // unknown Wave3 subtype -> unknownPacketsDropped
    appendFrame(wire::kTypeInventory, 250u, dummyUnknown);       // unknown Wave4 subtype -> unknownPacketsDropped
    appendFrame(wire::kTypeItemTrade, wire::kSubStoreLimitedStockZocl, truncStock); // malformed -> dropped safely
    appendFrame(wire::kTypeAttack, wire::kSubAttackGenResult, {});                  // malformed -> dropped safely
    appendFrame(wire::kTypeGuild, wire::kSubGuildRoomEnterResZocl, truncRoom);     // malformed -> dropped safely
    appendFrame(wire::kTypeJournal, wire::kSubQuestTimerSyncZocl, SpanOf(qSync));   // trailing valid packet
    appendFrame(wire::kTypeGuild, wire::kSubGuildRoomEnterResZocl, SpanOf(roomRes));

    // Deliver coalesced + 1-byte chunked splits (including split in mid-frame)
    for (std::size_t off = 0; off < fuzzStream.size();)
    {
        const std::size_t step = (off % 2u == 0u) ? 1u : (std::min<std::size_t>)(13u, fuzzStream.size() - off);
        SYN_REQUIRE(zoneServerTx.Send(std::span<const std::uint8_t>(fuzzStream.data() + off, step)));
        off += step;
        SYN_REQUIRE(session.Tick(nowMs));
    }
    SYN_REQUIRE(session.IsFieldReady()); // Must survive malformed & unknown gameplay packets!

    // Send oversized C2S packet cleanly without crash
    // Verify C2S outbound path still encrypts cleanly after fuzz stream
    SYN_REQUIRE(session.SendMoveModeChange(1u));
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeAntiTamper], 2u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeSystem], 3u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeInit], 1u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeInventory], 1u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeJournal], 1u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeGuild], 1u);
    SYN_CHECK_EQ(session.Stats().unknownPacketsDropped, 3u);
    SYN_CHECK_EQ(session.Stats().malformedPacketsDropped, 3u);
    SYN_CHECK(!session.Stats().lastErrorDetail.empty());

    std::vector<ZoneEvent> events;
    session.DrainEvents(events);
    bool sawPvp = false, sawJournal = false, sawRoom = false;
    for (const ZoneEvent& ev : events)
    {
        if (const auto* inv = std::get_if<ItemArrangementEvent>(&ev.data))
            sawPvp = sawPvp || (inv->action == ItemArrangementEvent::Action::PvpStats && inv->kills == 21u);
        else if (const auto* jq = std::get_if<JournalWave4Event>(&ev.data))
            sawJournal = sawJournal || (jq->questSlot == 1u && jq->remainSec == 900u);
        else if (const auto* gw = std::get_if<GuildWave4Event>(&ev.data))
            sawRoom = sawRoom || (gw->action == GuildWave4Event::Action::RoomEnterResult && gw->mapIndex == 5u);
    }
    SYN_CHECK(sawPvp);
    SYN_CHECK(sawJournal);
    SYN_CHECK(sawRoom);

    // Stats preserved across Disconnect() and reset cleanly on new BeginConnect()
    session.Disconnect();
    SYN_CHECK_EQ(session.Stats().malformedPacketsDropped, 3u);
    SYN_REQUIRE(session.BeginConnect(handoff, nowMs));
    SYN_CHECK_EQ(session.Stats().unknownPacketsDropped, 0u);
    SYN_CHECK_EQ(session.Stats().malformedPacketsDropped, 0u);
    SYN_CHECK(session.Stats().lastErrorDetail.empty());
    session.Disconnect();
}

SYN_TEST(ZoneSession, Wave6RateLimiterRttPingAndCleanReconnectReset)
{
    auto chan = std::make_shared<LoopbackChannel>();
    LoopbackClientTransport clientTx(chan);
    LoopbackPeerTransport serverTx(chan);

    ZoneSessionConfig cfg{};
    cfg.directEnterWorld = true;
    cfg.autoSelectChar = true;
    cfg.autoRequestShapes = false;
    ZoneSession session(clientTx, cfg);
    VcAes serverAes;
    FrameStreamDecoder srvDec(true, &serverAes);
    SYN_REQUIRE(DriveWave3FieldReady(session, serverTx, serverAes, srvDec, 1000u));

    // 1. Outbound token bucket: limit non-critical spam while preserving critical combat/move/heartbeat packets
    session.SetOutboundRateLimit(true, 3u, 10u);
    SYN_CHECK_EQ(session.OutboundTokensAvailable(), 3.0);
    SYN_REQUIRE(session.SendStoreListQuery());
    SYN_REQUIRE(session.SendStoreListQuery());
    SYN_REQUIRE(session.SendStoreListQuery());
    SYN_CHECK_EQ(session.OutboundTokensAvailable(), 0.0);
    SYN_CHECK(!session.SendStoreListQuery().Ok());
    SYN_CHECK(!session.SendStoreListQuery().Ok());
    SYN_CHECK_EQ(session.Stats().rateLimitedPacketsDropped, 2u);

    // Critical movement & ping probes MUST bypass token depletion cleanly
    SYN_REQUIRE(session.SendMoveModeChange(1u));
    SYN_REQUIRE(session.SendPingProbe(2000u));
    SYN_CHECK_EQ(session.Stats().rateLimitedPacketsDropped, 2u);

    std::vector<DecodedMessage> burstOut;
    DrainAllPeerFrames(serverTx, srvDec, burstOut);
    SYN_CHECK_EQ(burstOut.size(), 5u);

    // Refill tokens over +1000ms (10 tokens/sec -> capped to 3) and send non-critical again
    SYN_REQUIRE(session.Tick(2000u));
    SYN_REQUIRE(session.SendStoreListQuery());
    burstOut.clear();
    DrainAllPeerFrames(serverTx, srvDec, burstOut);
    SYN_CHECK_EQ(burstOut.size(), 1u);

    // 2. Zone RTT ping estimator via [101,1] pong and [102,2] speed challenge
    const std::uint8_t kaPong = 0u;
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeKeepAlive, wire::kSubKeepAlive, SpanOf(kaPong))));
    SYN_REQUIRE(session.Tick(2048u));
    SYN_CHECK_EQ(session.Stats().pingSamples, 1u);
    SYN_CHECK_EQ(session.Stats().lastPingMs, 48u);
    SYN_CHECK_EQ(session.Stats().avgPingMs, 48u);
    SYN_CHECK_EQ(session.Stats().minPingMs, 48u);
    SYN_CHECK_EQ(session.Stats().maxPingMs, 48u);
    SYN_CHECK_EQ(session.Stats().packetsDecodedByType[wire::kTypeKeepAlive], 1u);
    SYN_CHECK_EQ(session.Stats().unknownPacketsDropped, 0u);

    SYN_REQUIRE(session.SendPingProbe(2100u));
    const wire::SpeedChallengePayload sc{1u, 2u, 3u, 4u};
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeSpeedChallenge, wire::kSubSpeedChallenge, SpanOf(sc))));
    SYN_REQUIRE(session.Tick(2116u));
    SYN_CHECK_EQ(session.Stats().pingSamples, 2u);
    SYN_CHECK_EQ(session.Stats().lastPingMs, 16u);
    SYN_CHECK_EQ(session.Stats().minPingMs, 16u);
    SYN_CHECK_EQ(session.Stats().maxPingMs, 48u);
    SYN_CHECK_EQ(session.Stats().avgPingMs, 44u);
    SYN_CHECK(session.HasPendingSpeedChallenge());

    // Queue an event before testing ResetForReconnect()
    const wire::InvPvpStatsZocl pvpWire{9u, 1u, 500.0, 20.0};
    SYN_REQUIRE(
        serverTx.Send(BuildEncryptedFrame(serverAes, wire::kTypeInventory, wire::kSubInvPvpStatsZocl, SpanOf(pvpWire))));
    SYN_REQUIRE(session.Tick(2120u));

    // 3. Clean channel-transfer / reconnect reset clears ALL transient state & stats
    session.ResetForReconnect();
    SYN_CHECK_EQ(session.State(), ZoneState::Disconnected);
    SYN_CHECK_EQ(session.WorldSerial(), 0u);
    SYN_CHECK_EQ(session.KeepAlivesSent(), 0u);
    SYN_CHECK_EQ(session.SpeedResponsesSent(), 0u);
    SYN_CHECK(!session.HasPendingSpeedChallenge());
    SYN_CHECK_EQ(session.FieldReplies(), 0u);
    SYN_CHECK_EQ(session.Stats().pingSamples, 0u);
    SYN_CHECK_EQ(session.Stats().lastPingMs, 0u);
    SYN_CHECK_EQ(session.Stats().rateLimitedPacketsDropped, 0u);
    SYN_CHECK_EQ(session.OutboundTokensAvailable(), 3.0);
    std::vector<ZoneEvent> leftover;
    session.DrainEvents(leftover);
    SYN_CHECK(leftover.empty());

    // Verify the exact same ZoneSession instance cleanly reconnects after ResetForReconnect()
    DecodedMessage staleMsg{};
    while (DrainPeerFrame(serverTx, srvDec, staleMsg))
    {
    }
    SYN_REQUIRE(DriveWave3FieldReady(session, serverTx, serverAes, srvDec, 3000u));
    SYN_CHECK(session.IsFieldReady());
    session.Disconnect();
}
