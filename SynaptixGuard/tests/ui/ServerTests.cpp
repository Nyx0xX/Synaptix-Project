#include "core/Core.h"
#include "core/LicenseManager.h"
#include "hooks/Hooks.h"
#include "mods/AutoLoot.h"
#include "mods/ItemLock.h"
#include "mods/MountSystem.h"
#include "mods/UpgradeRateAndProtection.h"
#include "CodecTests.h"
#include "BuffExtensionTests.h"
#include "ItemCollectionTests.h"
#include "AuctionHouseTests.h"
#include "PartySizeExpansionTests.h"
#include "protocol/ModNames.h"
#include "protocol/MountItem455.h"
#include "lua/UIConfig.h"
#include <thread>
#include <atomic>
// Exercise the actual AsyncSession implementation on an isolated io_context/ephemeral port.
#include "net/ModSyncServer.cpp"
lua_State* L_Main=nullptr;
std::recursive_mutex g_LuaMutex;
bool SynaptixCore::IsDebugMode(){return false;}
namespace SynaptixMaxStackSize { uint8_t GetMaxStack(){return 255;} }
namespace Mods {
namespace BuffExtension {
bool IsEnabled() { return true; }
uint8_t GetMaxHelpSlots() { return 16; }
uint8_t GetMaxDmgSlots() { return 16; }
} // namespace BuffExtension
namespace ItemCollection {
std::vector<char> HandleTcpCatalogRequest(const uint8_t*, size_t, bool entitled) {
  if (!entitled) return {};
  return {1, 0, 0, 0};
}
} // namespace ItemCollection
namespace AuctionHouse {
std::vector<char> BuildSyncConfigPayload() {
  return std::vector<char>(sizeof(AuctionHouseProtocol::ConfigPayload), 0);
}
} // namespace AuctionHouse
namespace PartySizeExpansion {
PartySizeExpansionProtocol::ControlConfigReply BuildControlConfigReply() {
  PartySizeExpansionProtocol::ControlConfigReply r{};
  r.enabled = 1;
  r.maxPartyMembers = 12;
  r.requireClientCap = 1;
  r.flags = PartySizeExpansionProtocol::FlagModEnabled;
  return r;
}
} // namespace PartySizeExpansion
} // namespace Mods
int main(int argc,char**argv) {
 try {
    {
      using namespace Synaptix::Mount455;
      Check(DecodeClCode(0xC4150001u, "iv") == "iveva01", "DecodeClCode iveva01");
      Check(DecodeClCode(0xC4150101u, "iv") == "ivevb01", "DecodeClCode ivevb01");
      Check(DecodeClCode(0xC4150216u, "iv") == "ivevc16", "DecodeClCode ivevc16");

      uint8_t src[204] = {};
      const uint32_t clcode = 0xC4150101u, model = 0x00180001u, icon = 321u;
      const float spd = 12.5f, eff0 = 0.25f;
      memcpy(src + 4, &clcode, 4);
      memcpy(src + 72, &model, 4);
      memcpy(src + 76, &icon, 4);
      src[80] = 1; src[81] = 1;
      memcpy(src + 168, &spd, 4);
      src[176] = 1; src[177] = 6;
      memcpy(src + 184, &eff0, 4);

      uint8_t cloak[544] = {};
      BuildServerCloak544FromMount204(src, 2509u, "Jet Ski", cloak);
      uint32_t outIdx = 0; memcpy(&outIdx, cloak + 0, 4);
      int32_t outExist = 0; memcpy(&outExist, cloak + 68, 4);
      int32_t outUpLim = 0; memcpy(&outUpLim, cloak + 288, 4);
      int32_t fixPart = 0; memcpy(&fixPart, cloak + 212, 4);
      float outSpd = 0.0f; memcpy(&outSpd, cloak + 540, 4);
      Check(outIdx == 2509u, "Server cloak index == 2509");
      Check(outExist == 1, "Server cloak m_bExist == 1");
      Check(outUpLim == -1, "Server cloak m_nUpLevelLim == -1 when source is 0");
      Check(std::string(reinterpret_cast<const char*>(cloak + 4)) == "ivevb01", "Server cloak m_strCode preserved");
      Check(std::string(reinterpret_cast<const char*>(cloak + 140)) == "Jet Ski", "Server cloak localized name applied");
      Check(fixPart == 200, "Server cloak m_nFixPart == 200");
      Check(std::string(reinterpret_cast<const char*>(cloak + 220)) == "11000", "Server cloak m_strCivil bitmask");
      Check(outSpd == 12.5f, "Server cloak m_fBoosterSpeed == 12.5");
      Check(std::string(reinterpret_cast<const char*>(cloak + 468)) == "tivevb01", "Server cloak tooltip code");
      std::cout << "PASS Server MountItem455: DecodeClCode and 544B _CloakItem_fld synthesis\n";
    }
    {
      using namespace Synaptix::Mount455;
      uint8_t src[204] = {};
      const uint32_t clcode = 0xC4150216u;
      memcpy(src + 4, &clcode, 4);
      src[176] = 2; // active flag, not effect count
      const uint8_t codes[4] = {6, 7, 12, 19};
      const float vals[4] = {0.25f, 1.5f, -3.0f, 42.0f};
      for (size_t e = 0; e < 4; ++e) {
        src[177 + e] = codes[e];
        memcpy(src + 184 + e * 4, &vals[e], 4);
      }

      uint8_t cloak[544] = {};
      BuildServerCloak544FromMount204(src, 2510u, "Quad Mount", cloak);
      for (size_t e = 0; e < 4; ++e) {
        int32_t outCode = 0;
        float outVal = 0.0f;
        memcpy(&outCode, cloak + 408 + e * 8, 4);
        memcpy(&outVal, cloak + 412 + e * 8, 4);
        Check(outCode == static_cast<int32_t>(codes[e]), "Server cloak preserves all 4 effect codes when src[176] == 2");
        Check(outVal == vals[e], "Server cloak preserves all 4 effect values when src[176] == 2");
      }
      std::cout << "PASS Server MountItem455: all 4 effects preserved when src[176] == 2\n";
    }
    Check(argc==3,"args fixtures repoRoot");CodecTests(argv[1]);
    lua_State* state=luaL_newstate();Check(state!=nullptr,"lua state");luaL_openlibs(state);
    const std::string config=std::string(argv[2])+"/content/server/Synaptix/Config/UIConfig.lua";
    Check(luaL_dofile(state,config.c_str())==0,"actual UIConfig file");Synaptix::UIConfig::Reset();Synaptix::UIConfig::Parse(state,true);
    UIConfigProtocol::LobbyText decoded;auto payload=Synaptix::UIConfig::CopyPayload();
    Check(UIConfigProtocol::Decode(payload.data(),payload.size(),decoded) && decoded.flags==0,"Lua snapshot");
    Check(luaL_dostring(state,"UIConfig.RecreateLobby.Title='Reloaded Title'")==0,"reload script");
    Synaptix::UIConfig::Parse(state,true);const auto good=Synaptix::UIConfig::CopyPayload();
    Check(luaL_dostring(state,"UIConfig.RecreateLobby.Title=42")==0,"bad Lua type script");Synaptix::UIConfig::Parse(state,true);
    Check(Synaptix::UIConfig::CopyPayload()==good,"invalid reload retains good");
    Synaptix::UIConfig::Parse(state,false);Check(Synaptix::UIConfig::CopyPayload()==good,"failed load retains good");
    lua_close(state);std::cout<<"PASS actual Lua snapshot/default/type/reload handling\n";
    asio::io_context io;asio::ip::tcp::acceptor acceptor(io,{asio::ip::tcp::v4(),0});
    const auto port=acceptor.local_endpoint().port();
    std::function<void()> accept;
    accept=[&]{acceptor.async_accept([&](std::error_code ec,asio::ip::tcp::socket socket){if(!ec){std::make_shared<Synaptix::AsyncSession>(std::move(socket))->Start();accept();}});};accept();
    std::thread worker([&]{io.run();});
    // Ensure failures stop/join before stack unwinding.
    try {
      Synaptix::SessionData session{};session.accountID="existing-general";session.isValidated=true;
      Synaptix::ModSyncServer::Get().UpdateSession("127.0.0.1",session);
      asio::io_context clientIo;
      auto request=[&](uint16_t version){
        asio::ip::tcp::socket socket(clientIo);socket.connect({asio::ip::address_v4::loopback(),port});
        SynPacketHeader h{SYN_PACKET_MAGIC,1200,4};UIConfigProtocol::Request q{version,0};
        asio::write(socket,asio::buffer(&h,8));asio::write(socket,asio::buffer(&q,4));
        SynPacketHeader response{};std::error_code error;asio::read(socket,asio::buffer(&response,8),error);
        if(version!=1){Check(static_cast<bool>(error),"invalid request close");return;}
        Check(!error && response.opcode==1201 && response.length<=UIConfigProtocol::MaxBody,"actual server reply");
        std::vector<char> body(response.length);asio::read(socket,asio::buffer(body));
        UIConfigProtocol::LobbyText value;Check(UIConfigProtocol::Decode(body.data(),body.size(),value),"server serialized response");
        char extra;socket.read_some(asio::buffer(&extra,1),error);Check(error==asio::error::eof,"one-shot server close");
      };
      request(1);request(2);std::this_thread::sleep_for(std::chrono::milliseconds(20));
      Synaptix::SessionData existing;Check(Synaptix::ModSyncServer::Get().GetSessionByIP("127.0.0.1",existing),"UI closes preserve same-IP general session");
      {asio::ip::tcp::socket unknown(clientIo);unknown.connect({asio::ip::address_v4::loopback(),port});}
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      Check(Synaptix::ModSyncServer::Get().GetSessionByIP("127.0.0.1",existing),"unknown close preserves session");
      {asio::ip::tcp::socket general(clientIo);general.connect({asio::ip::address_v4::loopback(),port});
       SynPacketHeader h{SYN_PACKET_MAGIC,100,0},response{};asio::write(general,asio::buffer(&h,8));asio::read(general,asio::buffer(&response,8));Check(response.opcode==101,"general auth unchanged");
       h={SYN_PACKET_MAGIC,1200,4};asio::write(general,asio::buffer(&h,8));std::error_code error;asio::read(general,asio::buffer(&response,8),error);Check(static_cast<bool>(error),"general cannot become UIContent");}
      io.stop();worker.join();
    }catch(...){io.stop();worker.join();throw;}
    std::cout<<"PASS actual server AsyncSession: one-shot/version/roles/same-IP isolation/general auth\n";
    {
      // 1. Flat 2532 Mount Table + Bitset Tests (ZS.5)
      Synaptix::FlatMountTable<2532> mounts;
      Check(Synaptix::FlatMountTable<2532>::kMaxPlayers == 2532, "FlatMountTable max == 2532");
      Check(Synaptix::FlatMountTable<2532>::kBitsetWords == 40, "FlatMountTable bitset == 40 words");

      constexpr uintptr_t fakeBase = 0x140000000ULL;
      constexpr size_t stride = 0xC6E0;
      size_t slot = 9999;
      Check(!Synaptix::FlatMountTable<2532>::TryGetSlot(nullptr, fakeBase, stride, slot), "null player rejected");
      Check(!Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase - stride), fakeBase, stride, slot), "below-base rejected");
      Check(!Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase + 16), fakeBase, stride, slot), "unaligned pointer rejected");
      Check(!Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase + 2532 * stride), fakeBase, stride, slot), "slot 2532 out-of-bounds rejected");
      Check(Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase + 0 * stride), fakeBase, stride, slot) && slot == 0, "slot 0");
      Check(Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase + 63 * stride), fakeBase, stride, slot) && slot == 63, "slot 63");
      Check(Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase + 64 * stride), fakeBase, stride, slot) && slot == 64, "slot 64");
      Check(Synaptix::FlatMountTable<2532>::TryGetSlot(reinterpret_cast<const void*>(fakeBase + 2531 * stride), fakeBase, stride, slot) && slot == 2531, "slot 2531");

      Check(mounts.ActiveCount() == 0, "initially 0 active mounts");
      Check(mounts.FindActive(64) == nullptr, "inactive slot returns nullptr");

      for (size_t s : {size_t{0}, size_t{63}, size_t{64}, size_t{2531}}) {
        auto& d = mounts.GetOrActivate(s);
        d.hasMount = true;
        d.itemIndex = static_cast<unsigned short>(2040 + (s % 10));
        d.wSerial = static_cast<unsigned short>(100 + s);
      }
      Check(mounts.ActiveCount() == 4, "4 boundary slots active");

      std::vector<size_t> visited;
      mounts.ForEachActive([&](size_t s, const Synaptix::PlayerMountData& d) {
        Check(d.hasMount, "visited slot hasMount");
        visited.push_back(s);
      });
      Check(visited.size() == 4 && visited[0] == 0 && visited[1] == 63 && visited[2] == 64 && visited[3] == 2531,
            "ForEachActive visits exact boundary slots in order");

      mounts.ClearSlot(63);
      Check(mounts.FindActive(63) == nullptr && mounts.ActiveCount() == 3, "ClearSlot clears single bit");
      mounts.ClearAll();
      Check(mounts.ActiveCount() == 0 && mounts.FindActive(2531) == nullptr, "ClearAll clears all bits");
      std::cout << "PASS Server FlatMountTable<2532> + bitset boundary & O(active) scan\n";
    }
    {
      // 2. BoundedMpscQueue Overflow & ItemLock AsyncResultQueue Tests (ZS.2 / ZS.8)
      Synaptix::BoundedMpscQueue<Mods::ItemLock::AsyncDbResult, 4> smallQ;
      Check(smallQ.Empty(), "BoundedMpscQueue initially empty");
      for (uint32_t i = 0; i < 4; ++i) {
        Mods::ItemLock::AsyncDbResult r{};
        r.op = Mods::ItemLock::AsyncOpKind::SaveLock;
        r.charSerial = 1000 + i;
        r.dbOk = true;
        Check(smallQ.TryPush(r), "push within capacity succeeds");
      }
      Mods::ItemLock::AsyncDbResult overflowItem{};
      overflowItem.charSerial = 9999;
      Check(!smallQ.TryPush(overflowItem), "push past capacity rejected");
      Check(smallQ.OverflowCount() == 1, "overflow counter incremented");
      Check(smallQ.Size() == 4, "size remains capped at 4");

      std::vector<Mods::ItemLock::AsyncDbResult> drained;
      Check(smallQ.Drain(drained) == 4, "drained all 4 valid items");
      Check(smallQ.Empty(), "empty after drain");
      for (uint32_t i = 0; i < 4; ++i) {
        Check(drained[i].charSerial == 1000 + i, "FIFO order preserved on drain");
      }

      // Multi-producer concurrency check on production-sized ItemLock queue
      Mods::ItemLock::AsyncResultQueue mpsc;
      std::atomic<int> pushed{0};
      std::vector<std::thread> producers;
      for (int t = 0; t < 4; ++t) {
        producers.emplace_back([&, t]() {
          for (int k = 0; k < 250; ++k) {
            Mods::ItemLock::AsyncDbResult r{};
            r.charSerial = static_cast<uint32_t>(t * 1000 + k);
            r.dbOk = true;
            if (mpsc.TryPush(r)) {
              pushed.fetch_add(1, std::memory_order_relaxed);
            }
          }
        });
      }
      for (auto& th : producers) th.join();
      Check(pushed.load() == 1000 && mpsc.OverflowCount() == 0, "1000 concurrent MPSC pushes accepted");
      std::vector<Mods::ItemLock::AsyncDbResult> allOut;
      Check(mpsc.Drain(allOut) == 1000 && mpsc.Empty(), "1000 concurrent MPSC results drained cleanly");
      std::cout << "PASS Server BoundedMpscQueue overflow & ItemLock AsyncResultQueue concurrency\n";
    }
    {
      // 3. MountSystem AsyncTransferCoordinator State Machine Tests (ZS.2)
      MountSystem::AsyncTransferCoordinator coord;
      char oldMount[50]{};
      char newMount[50]{};
      oldMount[1] = 7; oldMount[3] = 40;
      newMount[1] = 7; newMount[3] = 41;

      Check(coord.TryBegin(5001, 10, 3, true, 2, 1000, 10000, true, oldMount, newMount), "Begin equip transfer");
      Check(coord.HasPending(5001), "HasPending true while equip in flight");
      Check(!coord.TryBegin(5001, 10, 3, false, 3, 1050, 10000, false, nullptr, nullptr), "Concurrent transfer rejected");
      Check(!coord.NotifyOutcome(5001, 9, 2, true), "Stale session outcome ignored");
      Check(!coord.NotifyOutcome(5001, 10, 1, true), "Older revision outcome ignored");
      Check(coord.HasPending(5001), "Still pending after stale outcomes");
      Check(coord.NotifyOutcome(5001, 10, 2, true), "Matching revision completes transfer");
      Check(!coord.HasPending(5001), "Pending cleared after completion");

      std::vector<MountSystem::TransferCompletion> comps;
      Check(coord.Poll(1100, comps) == 1 && comps[0].ok && comps[0].isEquip && !comps[0].timedOut && comps[0].clientIndex == 3,
            "Completed equip drained cleanly");

      // Timeout & rollback payload check
      comps.clear();
      Check(coord.TryBegin(5002, 11, 7, false, 5, 2000, 10000, true, oldMount, nullptr), "Begin unequip transfer");
      Check(coord.Poll(5000, comps) == 0, "Not timed out before deadline");
      Check(coord.Poll(12000, comps) == 1 && !comps[0].ok && comps[0].timedOut && !comps[0].isEquip && comps[0].hadOldMount && comps[0].oldMount[3] == 40,
            "Timeout emits failure with rollback snapshot");
      Check(!coord.HasPending(5002), "Pending cleared on timeout");
      std::cout << "PASS Server MountSystem AsyncTransferCoordinator state machine & timeout rollback\n";
    }
    {
      // 4. AutoLoot Atomic Config SnapshotStore Tests (ZS.7)
      Mods::AutoLoot::SnapshotStore store;
      Check(store.Current() == nullptr && store.Generation() == 0, "SnapshotStore starts empty");

      Mods::AutoLoot::ConfigSnapshot initial{};
      initial.loot.Enabled = true;
      initial.loot.MaxDistance = 450.0f;
      initial.noDropEnabled = true;
      initial.mapCodeCount = 4;
      initial.noDropMap[2] = true;
      store.Publish(initial);

      const auto* cur = store.Current();
      Check(cur != nullptr && cur->loot.Enabled && cur->loot.MaxDistance == 450.0f, "Published snapshot visible");
      Check(!cur->IsNoDropMapIndex(-1) && !cur->IsNoDropMapIndex(0) && cur->IsNoDropMapIndex(2) && !cur->IsNoDropMapIndex(4) && !cur->IsNoDropMapIndex(256),
            "NoDropMap bounds checked cleanly");

      std::atomic<bool> stop{false};
      std::thread reader([&]() {
        while (!stop.load(std::memory_order_acquire)) {
          const auto* s = store.Current();
          if (!s || !s->loot.Enabled || s->mapCodeCount != 4) {
            std::abort();
          }
        }
      });
      for (int gen = 1; gen <= 100; ++gen) {
        Mods::AutoLoot::ConfigSnapshot next = initial;
        next.loot.MaxDistance = static_cast<float>(300 + gen);
        store.Publish(next);
      }
      stop.store(true, std::memory_order_release);
      reader.join();
      Check(store.Generation() == 101 && store.Current()->loot.MaxDistance == 400.0f, "100 concurrent reloads race-free");
      store.Reset();
      std::cout << "PASS Server AutoLoot atomic SnapshotStore & concurrent reload safety\n";
    }
    {
      // 5. LicenseEntitlement Normalization, Wildcard, Partial List & Fail-Closed Tests (Phase 2B)
      Synaptix::LicenseEntitlement ent{};
      Check(!ent.IsLicensed(), "Default LicenseEntitlement starts fail-closed");
      Check(!ent.IsModAllowed(ModNames::AutoLoot), "Default denies AutoLoot");
      Check(!ent.IsModAllowed("*"), "Default denies wildcard query");

      // Valid outcome without guard_server enabled remains fail-closed
      ent.allowed = true;
      ent.guardEnabled = false;
      ent.SetAllowedModsList("*\n");
      Check(!ent.IsLicensed(), "allowed && !guardEnabled remains fail-closed");
      Check(!ent.IsModAllowed(ModNames::AutoLoot), "guardEnabled=false denies all mods even with wildcard");

      // guardEnabled without allowed remains fail-closed
      ent.allowed = false;
      ent.guardEnabled = true;
      Check(!ent.IsLicensed(), "!allowed && guardEnabled remains fail-closed");
      Check(!ent.IsModAllowed(ModNames::AutoLoot), "allowed=false denies all mods");

      // Active license with empty allowed_mods denies mods
      ent.allowed = true;
      ent.guardEnabled = true;
      ent.SetAllowedModsList("");
      Check(ent.IsLicensed(), "allowed && guardEnabled is licensed");
      Check(!ent.IsModAllowed(ModNames::AutoLoot), "Empty allowed_mods denies specific mods");
      Check(!ent.IsModAllowed(""), "Empty mod name always denied");

      // Normalization: ASCII lowercase, strip _, -, spaces, leading @, /version
      ent.SetAllowedModsList("auto_loot\ndiscord-rpc\n@uiconfig\nUpgrade Rate And Protection\n");
      Check(ent.IsModAllowed("AutoLoot"), "auto_loot matches AutoLoot");
      Check(ent.IsModAllowed("auto_loot"), "auto_loot matches auto_loot");
      Check(ent.IsModAllowed("AUTO-LOOT"), "auto_loot matches AUTO-LOOT");
      Check(ent.IsModAllowed("DiscordRPC"), "discord-rpc matches DiscordRPC");
      Check(ent.IsModAllowed("discord_rpc"), "discord-rpc matches discord_rpc");
      Check(ent.IsModAllowed("@UIConfig/1"), "@uiconfig matches @UIConfig/1");
      Check(ent.IsModAllowed("uiconfig"), "@uiconfig matches uiconfig");
      Check(ent.IsModAllowed("UIConfig"), "@uiconfig matches UIConfig");
      Check(ent.IsModAllowed(ModNames::UpgradeRateAndProtection), "Space-separated slug matches UpgradeRateAndProtection");
      Check(!ent.IsModAllowed(ModNames::MaxStackSize), "Unlisted MaxStackSize denied");
      Check(!ent.IsModAllowed(ModNames::ItemLock), "Unlisted ItemLock denied");

      // Wildcard '*' and 'ALL' (case-insensitive)
      ent.SetAllowedModsList("*\n");
      Check(ent.allowAllMods && ent.IsModAllowed(ModNames::MaxStackSize) && ent.IsModAllowed(UIConfigProtocol::Capability),
            "Wildcard '*' allows all mods and @UIConfig/1");
      Check(!ent.IsModAllowed(""), "Wildcard '*' still rejects empty mod name");

      ent.SetAllowedModsList("ALL");
      Check(ent.allowAllMods && ent.IsModAllowed(ModNames::WarSimulationBots),
            "Case-insensitive 'ALL' allows all mods");

      ent.allowed = false;
      Check(!ent.IsModAllowed(ModNames::WarSimulationBots),
            "Revoked/unlicensed snapshot denies even with allowAllMods=true");
      std::cout << "PASS Server LicenseEntitlement fail-closed, normalization, partial & wildcard logic\n";
    }
    {
      // 6. ModSyncServer Feature Opcode Gating & 701 ClientConfigReply Entitlement Propagation
      struct EntitlementResetGuard {
        ~EntitlementResetGuard() {
          Synaptix::ModSyncServer::Get().ClearEntitlementChecker();
          std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
          Synaptix::g_CreditsCache.clear();
          Synaptix::g_StringOverridesCache.clear();
          Synaptix::g_AnimusRankCache.clear();
          Synaptix::g_ClientConfigCache.clear();
          Synaptix::g_DiscordRpcConfigCache.clear();
        }
      } resetGuard;

      auto buildRawClientConfig = [](const std::vector<std::pair<std::string, bool>>& entries) {
        std::vector<char> buf(4, 0);
        int count = static_cast<int>(entries.size());
        for (const auto& kv : entries) {
          char nameBuf[32] = {};
          strncpy_s(nameBuf, sizeof(nameBuf), kv.first.c_str(), _TRUNCATE);
          buf.insert(buf.end(), nameBuf, nameBuf + 32);
          buf.push_back(kv.second ? 1 : 0);
        }
        memcpy(buf.data(), &count, sizeof(count));
        return buf;
      };

      auto decodeClientConfig = [](const std::vector<char>& buf) {
        std::map<std::string, bool> out;
        Check(buf.size() >= sizeof(int), "701 reply has count header");
        int count = 0;
        memcpy(&count, buf.data(), sizeof(count));
        Check(count >= 0 && buf.size() == 4u + static_cast<size_t>(count) * 33u,
              "701 reply size matches count * 33 + 4");
        for (int i = 0; i < count; ++i) {
          const char* entry = buf.data() + 4u + static_cast<size_t>(i) * 33u;
          std::string name(entry, strnlen(entry, 32));
          out[name] = (entry[32] != 0);
        }
        return out;
      };

      {
        std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
        Synaptix::g_CreditsCache = {'c', 'r', 'e', 'd'};
        Synaptix::g_StringOverridesCache = {'s', 't', 'r', 's'};
        Synaptix::g_AnimusRankCache = {'a', 'n', 'i', 'm'};
        Synaptix::g_DiscordRpcConfigCache = {'1', '2', '3', '4', '\0'};
        Synaptix::g_SynaptixMapCount = 42;
        Synaptix::g_ClientConfigCache = buildRawClientConfig({
            {ModNames::GameCredits, true},
            {ModNames::ClientStrings, true},
            {ModNames::MapLimitPatch, true},
            {ModNames::AnimusRank, true},
            {ModNames::HideLootName, true},
            {ModNames::DiscordRPC, true},
            {ModNames::CameraUnlock, true},
            {ModNames::MaxStackSize, true},
            {UIConfigProtocol::Capability, true},
        });
      }

      asio::io_context io;
      asio::ip::tcp::acceptor acceptor(io, {asio::ip::tcp::v4(), 0});
      const auto port = acceptor.local_endpoint().port();
      std::function<void()> accept;
      accept = [&] {
        acceptor.async_accept([&](std::error_code ec, asio::ip::tcp::socket socket) {
          if (!ec) {
            std::make_shared<Synaptix::AsyncSession>(std::move(socket))->Start();
            accept();
          }
        });
      };
      accept();
      std::thread worker([&] { io.run(); });

      try {
        asio::io_context clientIo;

        auto sendGeneralReq = [&](asio::ip::tcp::socket& sock, uint16_t opcode,
                                  uint16_t expectedReplyOpcode) -> std::vector<char> {
          SynPacketHeader req{SYN_PACKET_MAGIC, opcode, 0};
          asio::write(sock, asio::buffer(&req, sizeof(req)));
          SynPacketHeader resp{};
          asio::read(sock, asio::buffer(&resp, sizeof(resp)));
          Check(resp.magic == SYN_PACKET_MAGIC && resp.opcode == expectedReplyOpcode,
                "ModSync reply framing matches expected opcode");
          std::vector<char> body(resp.length);
          if (resp.length > 0) {
            asio::read(sock, asio::buffer(body));
          }
          return body;
        };

        auto requestUIConfig = [&]() -> std::vector<char> {
          asio::ip::tcp::socket sock(clientIo);
          sock.connect({asio::ip::address_v4::loopback(), port});
          SynPacketHeader req{SYN_PACKET_MAGIC, 1200, sizeof(UIConfigProtocol::Request)};
          UIConfigProtocol::Request q{UIConfigProtocol::Version, 0};
          asio::write(sock, asio::buffer(&req, sizeof(req)));
          asio::write(sock, asio::buffer(&q, sizeof(q)));
          SynPacketHeader resp{};
          asio::read(sock, asio::buffer(&resp, sizeof(resp)));
          Check(resp.magic == SYN_PACKET_MAGIC && resp.opcode == 1201,
                "1200 always replies 1201");
          std::vector<char> body(resp.length);
          if (resp.length > 0) {
            asio::read(sock, asio::buffer(body));
          }
          std::error_code eofErr;
          char extra = 0;
          sock.read_some(asio::buffer(&extra, 1), eofErr);
          Check(eofErr == asio::error::eof, "1200 one-shot closes cleanly");
          return body;
        };

        auto applyEntitlement = [&](const Synaptix::LicenseEntitlement& snap) {
          Synaptix::ModSyncServer::Get().SetEntitlementChecker(
              [snap](const std::string& modName) { return snap.IsModAllowed(modName); },
              [snap]() { return snap.IsLicensed(); });
        };

        // Case A: License DENIED (fail-closed)
        {
          Synaptix::LicenseEntitlement denied{};
          denied.allowed = false;
          denied.guardEnabled = false;
          applyEntitlement(denied);

          asio::ip::tcp::socket sock(clientIo);
          sock.connect({asio::ip::address_v4::loopback(), port});
          // 100 -> 101 stays active so client fetches 700 and disables mods
          Check(sendGeneralReq(sock, 100, 101).empty(), "Denied license still replies 101 to 100");
          const auto cfg701 = decodeClientConfig(sendGeneralReq(sock, 700, 701));
          Check(cfg701.find(UIConfigProtocol::Capability) == cfg701.end(),
                "Denied license omits @UIConfig/1 capability");
          Check(!cfg701.at(ModNames::GameCredits) && !cfg701.at(ModNames::DiscordRPC) &&
                !cfg701.at(ModNames::MaxStackSize) && !cfg701.at(ModNames::CameraUnlock),
                "Denied license forces all 701 mod flags to 0");

          // Feature opcodes return empty bodies matching reply framing
          Check(sendGeneralReq(sock, 300, 301).empty(), "Denied 300 Credits returns empty 301");
          Check(sendGeneralReq(sock, 400, 401).empty(), "Denied 400 Strings returns empty 401");
          Check(sendGeneralReq(sock, 500, 501).empty(), "Denied 500 MapCount returns empty 501");
          Check(sendGeneralReq(sock, 600, 601).empty(), "Denied 600 AnimusRank returns empty 601");
          Check(sendGeneralReq(sock, 800, 801).empty(), "Denied 800 HideLootName returns empty 801");
          Check(sendGeneralReq(sock, 900, 901).empty(), "Denied 900 DiscordRPC returns empty 901");
          Check(sendGeneralReq(sock, 1000, 1001).empty(), "Denied 1000 CameraConfig returns empty 1001");
          Check(sendGeneralReq(sock, 1100, 1101).empty(), "Denied 1100 MaxStackConfig returns empty 1101");
          Check(requestUIConfig().empty(), "Denied 1200 UIConfig returns empty 1201");

          // Empty g_ClientConfigCache while unlicensed still emits valid disabled 701 payload
          std::vector<char> savedCache;
          {
            std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
            savedCache = Synaptix::g_ClientConfigCache;
            Synaptix::g_ClientConfigCache.clear();
          }
          const auto fallback701 = decodeClientConfig(sendGeneralReq(sock, 700, 701));
          Check(fallback701.count(ModNames::DiscordRPC) == 1 && !fallback701.at(ModNames::DiscordRPC) &&
                fallback701.count(ModNames::RecreateLobby) == 1 && !fallback701.at(ModNames::RecreateLobby) &&
                fallback701.find(UIConfigProtocol::Capability) == fallback701.end(),
                "Empty cache while denied returns valid disabled known-mod 701 payload");
          {
            std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
            Synaptix::g_ClientConfigCache = std::move(savedCache);
          }
        }

        // Case B: Partial allowed_mods ("discord_rpc\nmax_stack_size\n")
        {
          Synaptix::LicenseEntitlement partial{};
          partial.allowed = true;
          partial.guardEnabled = true;
          partial.SetAllowedModsList("discord_rpc\nmax_stack_size\n");
          applyEntitlement(partial);

          asio::ip::tcp::socket sock(clientIo);
          sock.connect({asio::ip::address_v4::loopback(), port});
          const auto cfg701 = decodeClientConfig(sendGeneralReq(sock, 700, 701));
          Check(cfg701.at(ModNames::DiscordRPC) && cfg701.at(ModNames::MaxStackSize),
                "Partial license enables allowed DiscordRPC & MaxStackSize in 701");
          Check(!cfg701.at(ModNames::GameCredits) && !cfg701.at(ModNames::CameraUnlock) &&
                !cfg701.at(ModNames::HideLootName) && cfg701.find(UIConfigProtocol::Capability) == cfg701.end(),
                "Partial license disables unentitled mods & omits @UIConfig/1 in 701");

          Check(sendGeneralReq(sock, 900, 901).size() == 5, "Partial license allows 900 DiscordRPC");
          const auto stackBody = sendGeneralReq(sock, 1100, 1101);
          Check(stackBody.size() == 1 && static_cast<uint8_t>(stackBody[0]) == 255,
                "Partial license allows 1100 MaxStackConfig");
          Check(sendGeneralReq(sock, 300, 301).empty(), "Partial license denies 300 Credits");
          Check(sendGeneralReq(sock, 500, 501).empty(), "Partial license denies 500 MapCount");
          Check(sendGeneralReq(sock, 800, 801).empty(), "Partial license denies 800 HideLootName");
          Check(sendGeneralReq(sock, 1000, 1001).empty(), "Partial license denies 1000 CameraConfig");
          Check(requestUIConfig().empty(), "Partial license denies 1200 UIConfig");
        }

        // Case C: Wildcard "*" (full license)
        {
          Synaptix::LicenseEntitlement full{};
          full.allowed = true;
          full.guardEnabled = true;
          full.SetAllowedModsList("*\n");
          applyEntitlement(full);

          asio::ip::tcp::socket sock(clientIo);
          sock.connect({asio::ip::address_v4::loopback(), port});
          const auto cfg701 = decodeClientConfig(sendGeneralReq(sock, 700, 701));
          Check(cfg701.at(ModNames::GameCredits) && cfg701.at(ModNames::DiscordRPC) &&
                cfg701.at(ModNames::MaxStackSize) && cfg701.at(UIConfigProtocol::Capability),
                "Wildcard license enables all configured mods and @UIConfig/1 in 701");

          Check(sendGeneralReq(sock, 300, 301).size() == 4, "Wildcard allows 300 Credits");
          Check(sendGeneralReq(sock, 400, 401).size() == 4, "Wildcard allows 400 Strings");
          const auto mapBody = sendGeneralReq(sock, 500, 501);
          int32_t mapCount = 0;
          Check(mapBody.size() == sizeof(int32_t), "Wildcard allows 500 MapCount");
          memcpy(&mapCount, mapBody.data(), sizeof(mapCount));
          Check(mapCount == 42, "Wildcard 501 MapCount payload == 42");
          Check(sendGeneralReq(sock, 600, 601).size() == 4, "Wildcard allows 600 AnimusRank");
          Check(!sendGeneralReq(sock, 800, 801).empty(), "Wildcard allows 800 HideLootName");
          Check(sendGeneralReq(sock, 900, 901).size() == 5, "Wildcard allows 900 DiscordRPC");
          Check(sendGeneralReq(sock, 1000, 1001).size() == sizeof(float), "Wildcard allows 1000 CameraConfig");
          Check(sendGeneralReq(sock, 1100, 1101).size() == 1, "Wildcard allows 1100 MaxStackConfig");
          Check(sendGeneralReq(sock, 1300, 1301).size() == 4, "Wildcard allows 1300 ItemCollectionCatalog");
          Check(sendGeneralReq(sock, 1400, 1401).empty(), "1400 NpcBufferConfig replies framing-compliant empty");
          Check(sendGeneralReq(sock, 1500, 1501).size() == sizeof(AuctionHouseProtocol::ConfigPayload),
                "Wildcard allows 1500 AuctionHouseConfig");
          Check(sendGeneralReq(sock, 1600, 1601).size() == sizeof(PartySizeExpansionProtocol::ControlConfigReply),
                "Wildcard allows 1600 PartySizeConfig");
          Check(sendGeneralReq(sock, 1700, 1701).size() == sizeof(BuffExtensionProtocol::ConfigReply),
                "Wildcard allows 1700 BuffExtensionConfig");
          Check(sendGeneralReq(sock, 1800, 1801).empty(), "1800 AutoReconnectConfig replies framing-compliant empty");
          const auto uiBody = requestUIConfig();
          UIConfigProtocol::LobbyText decodedUi;
          Check(UIConfigProtocol::Decode(uiBody.data(), uiBody.size(), decodedUi),
                "Wildcard allows 1200 UIConfig with valid payload");
        }

        io.stop();
        worker.join();
      } catch (...) {
        io.stop();
        worker.join();
        throw;
      }
      std::cout << "PASS Server ModSyncServer feature gating & 701 ClientConfigReply entitlement propagation\n";
    }
    {
      // 7. UpgradeRateAndProtection Grade 0..11 Table & Native pc_UpgradeItem OOB Clamp Tests
      using namespace Mods::UpgradeRateAndProtection;
      Check(kUpgradeGradeCount == 12, "kUpgradeGradeCount == 12");
      Check(kNativeMaxUpgradeGrade == 10, "kNativeMaxUpgradeGrade == 10");

      Check(ClampUpgradeTableGrade(-128) == 0, "ClampUpgradeTableGrade(-128) -> 0");
      Check(ClampUpgradeTableGrade(-1) == 0, "ClampUpgradeTableGrade(-1) -> 0");
      for (int g = 0; g <= 11; ++g) {
        Check(ClampUpgradeTableGrade(g) == g, "ClampUpgradeTableGrade(0..11) preserves grade");
      }
      Check(ClampUpgradeTableGrade(12) == 0, "ClampUpgradeTableGrade(12) -> 0");
      Check(ClampUpgradeTableGrade(18) == 0, "ClampUpgradeTableGrade(18) -> 0 (legacy Card/Test items)");
      Check(ClampUpgradeTableGrade(127) == 0, "ClampUpgradeTableGrade(127) -> 0");

      Check(ClampNativeUpgradeGrade(static_cast<char>(-128)) == 0, "ClampNativeUpgradeGrade(-128) -> 0");
      Check(ClampNativeUpgradeGrade(static_cast<char>(-1)) == 0, "ClampNativeUpgradeGrade(-1) -> 0");
      for (int g = 0; g <= 10; ++g) {
        Check(ClampNativeUpgradeGrade(static_cast<char>(g)) == static_cast<char>(g),
              "ClampNativeUpgradeGrade(0..10) preserves grade");
      }
      Check(ClampNativeUpgradeGrade(static_cast<char>(11)) == 10, "ClampNativeUpgradeGrade(11) -> 10");
      Check(ClampNativeUpgradeGrade(static_cast<char>(12)) == 10, "ClampNativeUpgradeGrade(12) -> 10");
      Check(ClampNativeUpgradeGrade(static_cast<char>(18)) == 10, "ClampNativeUpgradeGrade(18) -> 10");
      Check(ClampNativeUpgradeGrade(static_cast<char>(127)) == 10, "ClampNativeUpgradeGrade(127) -> 10");
      std::cout << "PASS Server UpgradeRateAndProtection Grade 0..11 table & native OOB clamp\n";
    }
    {
      // 8. Wave 1-2 Server Mod Unit Suites (BuffExtension, ItemCollection, AuctionHouse, PartySizeExpansion)
      RunBuffExtensionTests();
      const std::string repoRoot = (argc > 2 && argv[2] && argv[2][0] != '\0') ? argv[2] : ".";
      ItemCollectionTests::RunItemCollectionSharedTests(repoRoot, Check);
      std::cout << "PASS Server ItemCollection: shared catalog/protocol/upgrade/36-effect tests\n";
      Check(AuctionHouseTests::RunAuctionHouseTests() == 0, "AuctionHouse unit tests");
      RunPartySizeExpansionTests();
    }
    return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
