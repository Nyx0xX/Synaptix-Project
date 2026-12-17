#pragma once
#include <cstdint>

enum class Opcode : uint16_t {
    // Auth & Session
    AuthRequest          = 100,
    AuthSuccess          = 101,
    AuthFailure          = 102,
    SessionAuthRequest   = 103,
    SessionAuthSuccess   = 104,

    // Watchdog / Keep-Alive
    Heartbeat            = 200,

    // Features
    CreditsRequest       = 300,
    CreditsReply         = 301,

    StringsRequest       = 400,
    StringsReply         = 401,

    MapCountRequest      = 500,
    MapCountReply        = 501,

    AnimusRankRequest    = 600,
    AnimusRankReply      = 601,

    ClientConfigRequest  = 700,
    ClientConfigReply    = 701,

    HideLootNameRequest  = 800,
    HideLootNameReply    = 801,

    DiscordRpcRequest    = 900,
    DiscordRpcReply      = 901,

    CameraConfigRequest  = 1000,
    CameraConfigReply    = 1001,

    MaxStackConfigRequest        = 1100,
    UIConfigRequest              = 1200,
    UIConfigReply                = 1201,

    MaxStackConfigReply          = 1101,

    ItemCollectionCatalogRequest = 1300,
    ItemCollectionCatalogReply   = 1301,

    NpcBufferConfigRequest       = 1400,
    NpcBufferConfigReply         = 1401,

    AuctionHouseConfigRequest    = 1500,
    AuctionHouseConfigReply      = 1501,

    PartySizeConfigRequest       = 1600,
    PartySizeConfigReply         = 1601,

    BuffExtensionConfigRequest   = 1700,
    BuffExtensionConfigReply     = 1701,

    AutoReconnectConfigRequest   = 1800,
    AutoReconnectConfigReply     = 1801
};

// Compatibility aliases for legacy SynOpcode names
namespace SynOpcode {
    constexpr uint16_t C2S_AUTH_REQ = static_cast<uint16_t>(Opcode::AuthRequest);
    constexpr uint16_t S2C_AUTH_OK = static_cast<uint16_t>(Opcode::AuthSuccess);
    constexpr uint16_t S2C_AUTH_FAIL = static_cast<uint16_t>(Opcode::AuthFailure);
    constexpr uint16_t C2S_SESSION_AUTH = static_cast<uint16_t>(Opcode::SessionAuthRequest);
    constexpr uint16_t S2C_SESSION_AUTH_OK = static_cast<uint16_t>(Opcode::SessionAuthSuccess);
    constexpr uint16_t C2S_HEARTBEAT = static_cast<uint16_t>(Opcode::Heartbeat);
    constexpr uint16_t C2S_REQ_CREDITS = static_cast<uint16_t>(Opcode::CreditsRequest);
    constexpr uint16_t S2C_SEND_CREDITS = static_cast<uint16_t>(Opcode::CreditsReply);
    constexpr uint16_t C2S_REQ_STRINGS = static_cast<uint16_t>(Opcode::StringsRequest);
    constexpr uint16_t S2C_SEND_STRINGS = static_cast<uint16_t>(Opcode::StringsReply);
    constexpr uint16_t C2S_REQ_MAP_COUNT = static_cast<uint16_t>(Opcode::MapCountRequest);
    constexpr uint16_t S2C_MAP_COUNT = static_cast<uint16_t>(Opcode::MapCountReply);
    constexpr uint16_t C2S_REQ_ANIMUS_RANKS = static_cast<uint16_t>(Opcode::AnimusRankRequest);
    constexpr uint16_t S2C_SEND_ANIMUS_RANKS = static_cast<uint16_t>(Opcode::AnimusRankReply);
    constexpr uint16_t C2S_REQ_CLIENT_CONFIG = static_cast<uint16_t>(Opcode::ClientConfigRequest);
    constexpr uint16_t S2C_SEND_CLIENT_CONFIG = static_cast<uint16_t>(Opcode::ClientConfigReply);
    constexpr uint16_t C2S_REQ_LOOT_NAME = static_cast<uint16_t>(Opcode::HideLootNameRequest);
    constexpr uint16_t S2C_SEND_LOOT_NAME = static_cast<uint16_t>(Opcode::HideLootNameReply);
    constexpr uint16_t C2S_REQ_DISCORD_RPC = static_cast<uint16_t>(Opcode::DiscordRpcRequest);
    constexpr uint16_t S2C_SEND_DISCORD_RPC = static_cast<uint16_t>(Opcode::DiscordRpcReply);
    constexpr uint16_t C2S_REQ_CAMERA_CONFIG = static_cast<uint16_t>(Opcode::CameraConfigRequest);
    constexpr uint16_t S2C_SEND_CAMERA_CONFIG = static_cast<uint16_t>(Opcode::CameraConfigReply);
}
