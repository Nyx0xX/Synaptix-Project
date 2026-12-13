#pragma once
#include "protocol/UIConfigProtocol.h"
namespace Core { namespace Network {
class UIConfig {
public:
    static bool Fetch(const char* host, int port);
    static UIConfigProtocol::LobbyText Acquire();
};
} }
