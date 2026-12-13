#include "TestHarness.h"

#include "net/ControlPlaneCodec.h"
#include "net/PacketCodecs.h"
#include "world/SynaptixMods.h"

#include <cstring>

namespace synaptix::world::tests
{
namespace
{
template <typename T>
std::vector<std::uint8_t> ToBytes(const T& v)
{
    std::vector<std::uint8_t> out(sizeof(T));
    std::memcpy(out.data(), &v, sizeof(T));
    return out;
}
} // namespace

SYN_TEST(SynaptixMods, ControlPlaneFramingAndAllModOpcodesRoundTrip)
{
    net::ControlPlaneStreamDecoder dec;
    SynaptixMods mods;

    // 1. AuthRequest(100) + Heartbeat(200)
    const auto authPkt = net::EncodeControlPlanePacket(Opcode::AuthRequest);
    SYN_CHECK_EQ(authPkt.size(), 8u);
    dec.Push(authPkt);
    net::ControlPlaneFrame f;
    const auto p1 = dec.PopFrame(f);
    SYN_REQUIRE(p1.Ok() && p1.Value());
    SYN_CHECK_EQ(static_cast<std::uint16_t>(f.opcode), 100u);

    // 2. MapCount(501)
    const std::int32_t mapCount = 42;
    dec.Push(net::EncodeControlPlanePacket(Opcode::MapCountReply, ToBytes(mapCount)));
    const auto p2 = dec.PopFrame(f);
    SYN_REQUIRE(p2.Ok() && p2.Value());
    mods.ApplyControlPlaneFrame(f);
    SYN_CHECK_EQ(mods.MapCount(), 42);

    // 3. CameraConfig(1001) & MaxStackConfig(1101)
    const float camDist = 850.0f;
    dec.Push(net::EncodeControlPlanePacket(Opcode::CameraConfigReply, ToBytes(camDist)));
    SYN_REQUIRE(dec.PopFrame(f));
    mods.ApplyControlPlaneFrame(f);
    SYN_CHECK(mods.CameraMaxDistance() > 840.0f);

    const std::uint8_t maxStack = 255;
    dec.Push(net::EncodeControlPlanePacket(Opcode::MaxStackConfigReply, ToBytes(maxStack)));
    SYN_REQUIRE(dec.PopFrame(f));
    mods.ApplyControlPlaneFrame(f);
    SYN_CHECK_EQ(mods.MaxStackSize(), 255u);

    // 4. HideLootName(801) & DiscordRpc(901)
    const char lootName[] = "HideLoot";
    dec.Push(net::EncodeControlPlanePacket(
        Opcode::HideLootNameReply,
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(lootName), sizeof(lootName))));
    SYN_REQUIRE(dec.PopFrame(f));
    mods.ApplyControlPlaneFrame(f);
    SYN_CHECK(mods.HideLootNames());

    const char appId[] = "1234567890";
    dec.Push(net::EncodeControlPlanePacket(
        Opcode::DiscordRpcReply,
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(appId), sizeof(appId))));
    SYN_REQUIRE(dec.PopFrame(f));
    mods.ApplyControlPlaneFrame(f);
    SYN_CHECK_EQ(mods.DiscordRpc().appId, std::string("1234567890"));

    // 5. UIConfig(1201)
    UIConfigProtocol::LobbyText uiText;
    uiText.text[0] = "Synaptix x64";
    const std::vector<char> uiBytes = UIConfigProtocol::Encode(uiText);
    SYN_REQUIRE(!uiBytes.empty());
    dec.Push(net::EncodeControlPlanePacket(
        Opcode::UIConfigReply,
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(uiBytes.data()), uiBytes.size())));
    SYN_REQUIRE(dec.PopFrame(f));
    mods.ApplyControlPlaneFrame(f);
    SYN_CHECK_EQ(mods.LobbyTexts()[0], std::string("Synaptix x64"));
}

SYN_TEST(SynaptixMods, MountItemLockRightClickBuffAndStatUncapSelfDestruct)
{
    SynaptixMods mods;
    RpgSystems rpg;
    RpgItem sword;
    sword.itemIndex = 1234;
    SYN_REQUIRE(rpg.AddItemToBag(sword));

    // ItemLock [85,17] locks slot 0 and blocks DropItem until unlock timer reaches 0
    net::ItemLockStateEvent lockEv;
    lockEv.entries.push_back(net::ItemLockEntryState{0, 0, 2, 2, 100});
    mods.ApplyItemLockState(lockEv, &rpg);
    SYN_CHECK(mods.IsSlotLocked(0, 0));
    SYN_CHECK(!rpg.DropItem(0));
    mods.Step(2.5f, &rpg);
    SYN_CHECK(!mods.IsSlotLocked(0, 0));
    SYN_CHECK(rpg.DropItem(0));

    // MountSystem [250,16]
    net::MountStateEvent mEv{};
    mEv.characterSerial = 0x1001u;
    mEv.equipped = true;
    mEv.itemIndex = 9001;
    mEv.durability = 5000;
    mods.ApplyMountState(mEv, 0x1001u);
    SYN_CHECK(mods.IsLocalMounted());
    SYN_CHECK_EQ(mods.LocalMount().itemIndex, 9001u);

    // RightClickBuff [17,110] (8 B) & ItemLockQuery (7 B)
    SYN_CHECK_EQ(net::EncodeEffectCancelRequest(1, 0xF002u, 0x000AF002u).size(), 8u);
    SYN_CHECK_EQ(net::EncodeItemLockQueryRequest().size(), 7u);

    // StatUncap [5,25] SelfDestruct (10 B header + 14 B damage entry)
    std::vector<std::uint8_t> sdPkt(10 + 14, 0);
    const std::uint32_t atter = 0x7777u;
    std::memcpy(&sdPkt[1], &atter, 4);
    sdPkt[9] = 1; // byListNum
    const std::uint32_t dmg = 999999u;
    std::memcpy(&sdPkt[10 + 5], &dmg, 4);
    const auto sdRes = net::DecodeAttackSelfDestructResult(sdPkt, net::WireMode::StatUncap);
    SYN_REQUIRE(sdRes.Ok());
    SYN_REQUIRE(sdRes.Value().damages.size() == 1u);
    SYN_CHECK_EQ(sdRes.Value().damages[0].damage, 999999u);
}
} // namespace synaptix::world::tests
