#include "core/Core.h"
#include "CodecTests.h"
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
    std::cout<<"PASS actual server AsyncSession: one-shot/version/roles/same-IP isolation/general auth\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
