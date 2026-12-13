#pragma once
#include "protocol/UIConfigProtocol.h"
#include "protocol/Protocol.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
inline void Check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
inline void CodecTests(const std::string& file) {
    std::ifstream input(file);Check(input.good(),"fixture file");std::string line;unsigned count=0;
    while(std::getline(input,line)) {
        const auto first=line.find('\t'),second=line.find('\t',first+1);
        const bool expected=line[0]=='1';const std::string hex=line.substr(second+1);
        std::vector<char> packet;
        for(size_t i=0;i<hex.size();i+=2)packet.push_back(static_cast<char>(std::stoul(hex.substr(i,2),nullptr,16)));
        SynPacketHeader header{};bool accepted=false;UIConfigProtocol::LobbyText result;
        if(packet.size()>=sizeof(header)) {
            memcpy(&header,packet.data(),sizeof(header));
            if(header.magic==SYN_PACKET_MAGIC && header.opcode==1201 && header.length==packet.size()-8)
                accepted=UIConfigProtocol::Decode(packet.data()+8,packet.size()-8,result);
        }
        if(accepted!=expected)throw std::runtime_error("fixture: "+line.substr(first+1,second-first-1));
        ++count;
    }
    Check(count==40,"40 fixture count");
    UIConfigProtocol::LobbyText source,decoded;source.text[2]="";source.flags=0;source.generation=71;
    auto bytes=UIConfigProtocol::Encode(source);
    Check(UIConfigProtocol::Decode(bytes.data(),bytes.size(),decoded) && decoded.text==source.text && decoded.generation==71,"roundtrip");
    std::cout<<"PASS codec: "<<count<<" vectors + roundtrip\n";
}
