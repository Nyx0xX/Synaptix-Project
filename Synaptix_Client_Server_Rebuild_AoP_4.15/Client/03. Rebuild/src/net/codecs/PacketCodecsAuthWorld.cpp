#include "net/codecs/CodecsAuthWorld.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecHelpers.h"
#include "protocol/ItemLockProtocol.h"
#include "protocol/MountSystemProtocol.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
#pragma pack(push, 1)
struct MoveRequestClzo26
{
    std::uint8_t moveType{};
    float cur[3]{};
    std::uint32_t serial{};
    std::int16_t tar[2]{};
    std::uint8_t direct{};
    float addSpeed{};
};
static_assert(sizeof(MoveRequestClzo26) == 26);

struct AnimusCreateZocl
{
    std::uint16_t index{};
    std::uint16_t recIndex{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
    std::uint8_t lv{};
    std::uint32_t masterSerial{};
};
static_assert(sizeof(AnimusCreateZocl) == 19);

struct TowerCreateZocl
{
    std::uint16_t index{};
    std::uint16_t recIndex{};
    std::uint32_t serial{};
    std::int16_t pos[3]{};
    std::uint32_t masterSerial{};
};
static_assert(sizeof(TowerCreateZocl) == 18);
#pragma pack(pop)
} // namespace

void CryptMovePayloadInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint16_t xorKey,
                             std::uint8_t subType) noexcept
{
    // Native sub_553EB0 called by PositionMsg_* sends (RF_Online_415.bin.c:321222-321223, 365237-365851):
    // a3 = byPlusKey + 1  -> *p += (a3 + 23) => plusKey + 24
    // a4 = wXorKey + sub  -> *p ^= ((uint8_t)a4 + 32) => ((xorKey + sub) & 0xFF) + 32
    const std::uint8_t addVal = static_cast<std::uint8_t>(static_cast<std::uint8_t>(plusKey + 1u) + 23u);
    const std::uint8_t lowA4 = static_cast<std::uint8_t>((xorKey + subType) & 0xFFu);
    const std::uint8_t xorVal = static_cast<std::uint8_t>(lowA4 + 32u);
    for (std::uint8_t& byte : bytes)
    {
        byte = static_cast<std::uint8_t>(static_cast<std::uint8_t>(byte + addVal) ^ xorVal);
    }
}

void DecryptMovePayloadInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint16_t xorKey,
                               std::uint8_t subType) noexcept
{
    const std::uint8_t addVal = static_cast<std::uint8_t>(static_cast<std::uint8_t>(plusKey + 1u) + 23u);
    const std::uint8_t lowA4 = static_cast<std::uint8_t>((xorKey + subType) & 0xFFu);
    const std::uint8_t xorVal = static_cast<std::uint8_t>(lowA4 + 32u);
    for (std::uint8_t& byte : bytes)
    {
        byte = static_cast<std::uint8_t>(static_cast<std::uint8_t>(byte ^ xorVal) - addVal);
    }
}

core::Result<BaseDownloadState> DecodeBaseDownloadResult(std::span<const std::uint8_t> payload)
{
    const auto wireRes = ReadExactStruct<wire::BaseDownloadResultVanilla>(payload, "BaseDownloadResult");
    if (!wireRes)
    {
        return wireRes.GetError();
    }
    const wire::BaseDownloadResultVanilla& w = wireRes.Value();
    BaseDownloadState state;
    state.retCode = w.retCode;
    state.zoneIndex = w.zoneIndex;
    state.expRate = w.expRate;
    for (std::size_t i = 0; i < 3; ++i)
    {
        state.classHistory[i] = w.classHistory[i];
    }
    state.hp = w.hp;
    state.sp = w.sp;
    state.fp = w.fp;
    state.maxHp = w.maxHp;
    state.maxSp = w.maxSp;
    state.maxFp = w.maxFp;
    state.dp = w.dp;
    state.maxDp = w.maxDp;
    state.pvpPoint = w.pvpPoint;
    state.pvpCashBag = w.pvpCashBag;
    state.pvpTempCash = w.pvpTempCash;
    state.pvpRank = w.pvpRank;
    state.pvpClass = w.pvpClass;
    state.movePlusKey = w.plusKey;
    state.moveXorKey = w.xorKey;
    state.mapIndex = w.mapIndex;
    state.position = {w.pos[0], w.pos[1], w.pos[2]};
    state.holyMasterState = w.holyMasterState;
    state.guildSerial = w.guildSerial;
    state.guildGrade = w.guildGrade;
    state.honorGuildRank = w.honorGuildRank;
    for (std::size_t i = 0; i < 8; ++i)
    {
        state.equipList[i] = w.equipList[i];
    }
    for (std::size_t i = 0; i < 7; ++i)
    {
        state.embellishList[i] = w.embellishList[i];
    }
    return state;
}

std::vector<std::uint8_t> EncodeBaseDownloadResult(const BaseDownloadState& state)
{
    wire::BaseDownloadResultVanilla w{};
    w.retCode = state.retCode;
    w.zoneIndex = state.zoneIndex;
    w.expRate = state.expRate;
    for (std::size_t i = 0; i < 3; ++i)
    {
        w.classHistory[i] = state.classHistory[i];
    }
    w.hp = state.hp;
    w.sp = state.sp;
    w.fp = state.fp;
    w.maxHp = state.maxHp;
    w.maxSp = state.maxSp;
    w.maxFp = state.maxFp;
    w.dp = state.dp;
    w.maxDp = state.maxDp;
    w.pvpPoint = state.pvpPoint;
    w.pvpCashBag = state.pvpCashBag;
    w.pvpTempCash = state.pvpTempCash;
    w.pvpRank = state.pvpRank;
    w.pvpClass = state.pvpClass;
    w.plusKey = state.movePlusKey;
    w.xorKey = state.moveXorKey;
    w.mapIndex = state.mapIndex;
    w.pos[0] = state.position.x;
    w.pos[1] = state.position.y;
    w.pos[2] = state.position.z;
    w.holyMasterState = state.holyMasterState;
    w.guildSerial = state.guildSerial;
    w.guildGrade = state.guildGrade;
    w.honorGuildRank = state.honorGuildRank;
    for (std::size_t i = 0; i < 8; ++i)
    {
        w.equipList[i] = state.equipList[i];
    }
    for (std::size_t i = 0; i < 7; ++i)
    {
        w.embellishList[i] = state.embellishList[i];
    }
    return SerializeStruct(w);
}

std::vector<std::uint8_t> EncodeMoveRequest(const MoveRequest& req, std::uint8_t plusKey, std::uint16_t xorKey,
                                            bool includeAoPAddSpeed, bool useObfuscation)
{
    std::vector<std::uint8_t> out;
    if (includeAoPAddSpeed)
    {
        MoveRequestClzo26 w{};
        w.moveType = req.moveType;
        w.cur[0] = req.cur.x;
        w.cur[1] = req.cur.y;
        w.cur[2] = req.cur.z;
        w.serial = req.serial;
        w.tar[0] = req.tarX;
        w.tar[1] = req.tarZ;
        w.direct = req.direct;
        w.addSpeed = req.addSpeed;
        out = SerializeStruct(w);
    }
    else
    {
        wire::MoveRequestClzo w{};
        w.moveType = req.moveType;
        w.cur[0] = req.cur.x;
        w.cur[1] = req.cur.y;
        w.cur[2] = req.cur.z;
        w.serial = req.serial;
        w.tar[0] = req.tarX;
        w.tar[1] = req.tarZ;
        w.direct = req.direct;
        out = SerializeStruct(w);
    }
    if (useObfuscation)
    {
        CryptMovePayloadInPlace(out, plusKey, xorKey, wire::kSubMoveReq);
    }
    return out;
}

core::Result<MoveRequest> DecodeMoveRequest(std::span<const std::uint8_t> payload, std::uint8_t plusKey,
                                            std::uint16_t xorKey, bool useObfuscation)
{
    if (payload.size() != sizeof(wire::MoveRequestClzo) && payload.size() != sizeof(MoveRequestClzo26))
    {
        return core::MakeError(
            std::format("MoveRequest: unexpected size {} (expected 22 or 26)", payload.size()));
    }
    std::vector<std::uint8_t> scratch(payload.begin(), payload.end());
    if (useObfuscation)
    {
        DecryptMovePayloadInPlace(scratch, plusKey, xorKey, wire::kSubMoveReq);
    }
    MoveRequest req;
    if (scratch.size() == sizeof(MoveRequestClzo26))
    {
        const auto w = ReadExactStruct<MoveRequestClzo26>(scratch, "MoveRequest26");
        if (!w)
        {
            return w.GetError();
        }
        req.moveType = w.Value().moveType;
        req.cur = {w.Value().cur[0], w.Value().cur[1], w.Value().cur[2]};
        req.serial = w.Value().serial;
        req.tarX = w.Value().tar[0];
        req.tarZ = w.Value().tar[1];
        req.direct = w.Value().direct;
        req.addSpeed = w.Value().addSpeed;
    }
    else
    {
        const auto w = ReadExactStruct<wire::MoveRequestClzo>(scratch, "MoveRequest22");
        if (!w)
        {
            return w.GetError();
        }
        req.moveType = w.Value().moveType;
        req.cur = {w.Value().cur[0], w.Value().cur[1], w.Value().cur[2]};
        req.serial = w.Value().serial;
        req.tarX = w.Value().tar[0];
        req.tarZ = w.Value().tar[1];
        req.direct = w.Value().direct;
    }
    return req;
}

std::vector<std::uint8_t> EncodeRealMoveRequest(const RealMoveRequest& req, std::uint8_t plusKey, std::uint16_t xorKey,
                                                bool useObfuscation)
{
    wire::RealMoveRequestClzo w{};
    w.serial = req.serial;
    w.cur[0] = req.cur.x;
    w.cur[1] = req.cur.y;
    w.cur[2] = req.cur.z;
    std::vector<std::uint8_t> out = SerializeStruct(w);
    if (useObfuscation)
    {
        CryptMovePayloadInPlace(out, plusKey, xorKey, wire::kSubRealMoveReq);
    }
    return out;
}

core::Result<RealMoveRequest> DecodeRealMoveRequest(std::span<const std::uint8_t> payload, std::uint8_t plusKey,
                                                    std::uint16_t xorKey, bool useObfuscation)
{
    if (payload.size() < sizeof(wire::RealMoveRequestClzo))
    {
        return core::MakeError(
            std::format("RealMoveRequest: truncated payload ({} < 16 bytes)", payload.size()));
    }
    std::vector<std::uint8_t> scratch(payload.begin(), payload.begin() + sizeof(wire::RealMoveRequestClzo));
    if (useObfuscation)
    {
        DecryptMovePayloadInPlace(scratch, plusKey, xorKey, wire::kSubRealMoveReq);
    }
    const auto w = ReadExactStruct<wire::RealMoveRequestClzo>(scratch, "RealMoveRequest");
    if (!w)
    {
        return w.GetError();
    }
    return RealMoveRequest{w.Value().serial, {w.Value().cur[0], w.Value().cur[1], w.Value().cur[2]}};
}

std::vector<std::uint8_t> EncodePlayerStopRequest(const RealMoveRequest& req, std::uint8_t plusKey,
                                                  std::uint16_t xorKey, bool useObfuscation)
{
    wire::RealMoveRequestClzo w{};
    w.serial = req.serial;
    w.cur[0] = req.cur.x;
    w.cur[1] = req.cur.y;
    w.cur[2] = req.cur.z;
    std::vector<std::uint8_t> out = SerializeStruct(w);
    if (useObfuscation)
    {
        CryptMovePayloadInPlace(out, plusKey, xorKey, wire::kSubPlayerStopReq);
    }
    return out;
}

core::Result<MoveErrorEvent> DecodeMoveErrorResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MoveErrorResultZocl>(payload, "MoveErrorResult");
    if (!w)
    {
        return w.GetError();
    }
    return MoveErrorEvent{w.Value().errCode, {w.Value().cur[0], w.Value().cur[1], w.Value().cur[2]}};
}

core::Result<ActorMoveEvent> DecodePlayerMove(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerMoveZocl>(payload, "PlayerMove");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Player;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    ev.targetX = static_cast<float>(w.Value().tar[0]);
    ev.targetZ = static_cast<float>(w.Value().tar[1]);
    ev.hasTarget = true;
    ev.addSpeed = w.Value().addSpeed;
    ev.direct = w.Value().direct;
    return ev;
}

core::Result<ActorMoveEvent> DecodeMonsterMove(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MonsterMoveZocl>(payload, "MonsterMove");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Monster;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    ev.targetX = static_cast<float>(w.Value().tar[0]);
    ev.targetZ = static_cast<float>(w.Value().tar[1]);
    ev.hasTarget = true;
    return ev;
}

core::Result<ActorMoveEvent> DecodePlayerFixPosition(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerFixPositionZocl>(payload, "PlayerFixPosition");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Player;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.raceCode = w.Value().raceCode;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    return ev;
}

core::Result<ActorMoveEvent> DecodeMonsterFixPosition(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MonsterFixPositionZocl>(payload, "MonsterFixPosition");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Monster;
    ev.recIndex = w.Value().recIndex;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    ev.yAngle = w.Value().yAngle;
    return ev;
}

core::Result<ActorStopEvent> DecodePlayerStop(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerStopZocl>(payload, "PlayerStop");
    if (!w)
    {
        return w.GetError();
    }
    return ActorStopEvent{w.Value().serial, UnpackInt16Pos(w.Value().cur)};
}

core::Result<ActorMoveEvent> DecodePlayerRealMove(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerRealMoveZocl>(payload, "PlayerRealMove");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Player;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.raceCode = w.Value().raceCode;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    ev.targetX = static_cast<float>(w.Value().tar[0]);
    ev.targetZ = static_cast<float>(w.Value().tar[1]);
    ev.hasTarget = true;
    ev.addSpeed = w.Value().addSpeed;
    ev.direct = w.Value().direct;
    return ev;
}

core::Result<ActorMoveEvent> DecodeMonsterRealMove(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MonsterRealMoveZocl>(payload, "MonsterRealMove");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Monster;
    ev.recIndex = w.Value().recIndex;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    ev.targetX = static_cast<float>(w.Value().tar[0]);
    ev.targetZ = static_cast<float>(w.Value().tar[1]);
    ev.hasTarget = true;
    return ev;
}

core::Result<ActorMoveEvent> DecodeMonsterCreate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MonsterCreateZocl>(payload, "MonsterCreate");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Monster;
    ev.recIndex = w.Value().recIndex;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    ev.yAngle = w.Value().yAngle;
    return ev;
}

core::Result<ActorMoveEvent> DecodeAnimusCreate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<AnimusCreateZocl>(payload, "AnimusCreate");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Animus;
    ev.netIndex = w.Value().index;
    ev.recIndex = w.Value().recIndex;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    return ev;
}

core::Result<ActorMoveEvent> DecodeTowerCreate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<TowerCreateZocl>(payload, "TowerCreate");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::GuardTower;
    ev.netIndex = w.Value().index;
    ev.recIndex = w.Value().recIndex;
    ev.serial = w.Value().serial;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    return ev;
}

core::Result<ActorDespawnEvent> DecodePlayerDestroy(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::PlayerDestroyZocl>(payload, "PlayerDestroy");
    if (!w)
    {
        return w.GetError();
    }
    return ActorDespawnEvent{ActorKind::Player, w.Value().index, w.Value().serial, w.Value().state};
}

core::Result<ActorDespawnEvent> DecodeMonsterDestroy(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MonsterDestroyZocl>(payload, "MonsterDestroy");
    if (!w)
    {
        return w.GetError();
    }
    return ActorDespawnEvent{ActorKind::Monster, w.Value().index, w.Value().serial, w.Value().destroyCode};
}

core::Result<ActorMoveEvent> DecodeOtherNewView(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::OtherNewViewZocl>(payload, "OtherNewView");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Player;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.raceCode = w.Value().raceCode;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    return ev;
}

core::Result<OtherShapeEvent> DecodeOtherShapeAll(std::span<const std::uint8_t> payload)
{
    constexpr std::size_t kNormalMinBytes = offsetof(wire::OtherShapeAllZocl, frameIndex);
    if (payload.size() < kNormalMinBytes)
    {
        return core::MakeError(
            std::format("OtherShapeAll: truncated payload ({} < {} bytes)", payload.size(), kNormalMinBytes));
    }
    wire::OtherShapeAllZocl w{};
    std::memcpy(&w, payload.data(), (std::min<std::size_t>)(payload.size(), sizeof(w)));
    OtherShapeEvent ev;
    ev.index = w.index;
    ev.serial = w.serial;
    ev.equipVer = w.equipVer;
    ev.recIndex = w.recIndex;
    ev.faceIndex = w.faceIndex;
    ev.hairIndex = w.hairIndex;
    for (std::size_t i = 0; i < 8; ++i)
    {
        ev.modelPerPart[i] = w.modelPerPart[i];
    }
    ev.name = ReadTrimmedFixedString(w.name, sizeof(w.name));
    return ev;
}

std::vector<std::uint8_t> EncodeOtherShapeRequest(std::uint16_t index, std::uint8_t reqType,
                                                  std::uint8_t cashChangeStateFlag)
{
    wire::OtherShapeRequestClzo w{};
    w.index = index;
    w.reqType = reqType;
    w.cashChangeStateFlag = cashChangeStateFlag;
    return SerializeStruct(w);
}

core::Result<OtherShapeEvent> DecodeOtherShapePart(std::span<const std::uint8_t> payload)
{
    constexpr std::size_t kNormalMinBytes = offsetof(wire::OtherShapePartZocl, frameIndex);
    if (payload.size() < kNormalMinBytes)
    {
        return core::MakeError(
            std::format("OtherShapePart: truncated payload ({} < {} bytes)", payload.size(), kNormalMinBytes));
    }
    wire::OtherShapePartZocl w{};
    std::memcpy(&w, payload.data(), (std::min<std::size_t>)(payload.size(), sizeof(w)));
    OtherShapeEvent ev;
    ev.index = w.index;
    ev.serial = w.serial;
    ev.equipVer = w.equipVer;
    for (std::size_t i = 0; i < 8; ++i)
    {
        ev.modelPerPart[i] = w.modelPerPart[i];
    }
    return ev;
}

std::vector<std::uint8_t> EncodeItemLockAction(const ItemLockActionCmd& cmd)
{
    ItemLockProtocol::ActionRequest req{};
    req.subOpcode = cmd.subOpcode;
    req.storageType = cmd.storageType;
    req.slotIndex = cmd.slotIndex;
    req.itemSerial = cmd.itemSerial;
    return SerializeStruct(req);
}

core::Result<ItemLockStateEvent> DecodeItemLockStateNotify(std::span<const std::uint8_t> payload)
{
    core::ByteReader reader(payload);
    ItemLockProtocol::StateNotifyHeader hdr{};
    if (!reader.Read(hdr))
    {
        return core::MakeError(
            std::format("ItemLockStateNotify: truncated header ({} bytes)", payload.size()));
    }
    if (hdr.subOpcode != static_cast<std::uint8_t>(ItemLockProtocol::SubOpcode::S2C_StateNotify))
    {
        return core::MakeError(
            std::format("ItemLockStateNotify: unexpected subOpcode {}", hdr.subOpcode));
    }
    if (hdr.entryCount > kMaxItemLockEntries)
    {
        return core::MakeError(
            std::format("ItemLockStateNotify: entryCount={} exceeds limit {}", hdr.entryCount, kMaxItemLockEntries));
    }
    if (reader.Remaining() < static_cast<std::size_t>(hdr.entryCount) * sizeof(ItemLockProtocol::LockEntry))
    {
        return core::MakeError("ItemLockStateNotify: truncated entry array");
    }
    ItemLockStateEvent out;
    out.entries.reserve(hdr.entryCount);
    for (std::uint16_t i = 0; i < hdr.entryCount; ++i)
    {
        ItemLockProtocol::LockEntry entry{};
        if (!reader.Read(entry))
        {
            return core::MakeError("ItemLockStateNotify: entry read failed");
        }
        out.entries.push_back(ItemLockEntryState{entry.storageType, entry.slotIndex, entry.lockState,
                                                 entry.remainingSec, entry.itemSerial});
    }
    return out;
}

core::Result<ItemLockErrorEvent> DecodeItemLockErrorNotify(std::span<const std::uint8_t> payload)
{
    const auto err = ReadExactStruct<ItemLockProtocol::ErrorNotify>(payload, "ItemLockErrorNotify");
    if (!err)
    {
        return err.GetError();
    }
    if (err.Value().subOpcode != static_cast<std::uint8_t>(ItemLockProtocol::SubOpcode::S2C_ErrorNotify))
    {
        return core::MakeError(
            std::format("ItemLockErrorNotify: unexpected subOpcode {}", err.Value().subOpcode));
    }
    return ItemLockErrorEvent{err.Value().stringId};
}

core::Result<MountStateEvent> DecodeMountState(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<MountSystemProtocol::State>(payload, "MountSystemState");
    if (!w)
    {
        return w.GetError();
    }
    MountStateEvent out;
    out.characterSerial = w.Value().characterSerial;
    out.zoneIndex = w.Value().zoneIndex;
    out.equipped = w.Value().equipped != 0;
    out.tableCode = w.Value().tableCode;
    out.itemIndex = w.Value().itemIndex;
    out.itemSerial = w.Value().itemSerial;
    out.durability = w.Value().durability;
    out.upgrade = w.Value().upgrade;
    out.cashMethod = w.Value().cashMethod;
    out.itemTime = w.Value().itemTime;
    return out;
}

core::Result<std::vector<std::uint8_t>> EncodeAddCharRequest(const CharCreateRequest& req)
{
    if (req.name.empty() || req.name.size() >= 17)
    {
        return core::MakeError(
            std::format("AddCharRequest: invalid character name length {}", req.name.size()));
    }
    wire::AddCharRequestZone w{};
    w.slotIndex = req.slotIndex;
    std::memcpy(w.charName, req.name.data(), req.name.size());
    w.raceSexCode = req.raceSexCode;
    const std::size_t clsLen = (std::min<std::size_t>)(req.classCode.size(), sizeof(w.classCode));
    if (clsLen > 0)
    {
        std::memcpy(w.classCode, req.classCode.data(), clsLen);
    }
    w.baseShape = req.baseShape;
    return PackStructBytes(w);
}

core::Result<CharCreatedEvent> DecodeAddCharResult(std::span<const std::uint8_t> payload)
{
    if (payload.empty())
    {
        return core::MakeError("AddCharResult[1,11]: empty payload");
    }
    CharCreatedEvent ev{};
    ev.retCode = payload[0];
    ev.slotIndex = (payload.size() >= 2) ? payload[1] : 0;
    return ev;
}

std::vector<std::uint8_t> EncodeDelCharRequest(std::uint8_t slotIndex)
{
    wire::DelCharRequestZone w{slotIndex};
    return PackStructBytes(w);
}

core::Result<CharDeletedEvent> DecodeDelCharResult(std::span<const std::uint8_t> payload)
{
    if (payload.empty())
    {
        return core::MakeError("DelCharResult[1,13]: empty payload");
    }
    CharDeletedEvent ev{};
    ev.retCode = payload[0];
    ev.slotIndex = (payload.size() >= 2) ? payload[1] : 0;
    return ev;
}

std::vector<std::uint8_t> EncodeItemLockQueryRequest()
{
    ItemLockProtocol::ActionRequest w{};
    w.subOpcode = static_cast<std::uint8_t>(ItemLockProtocol::SubOpcode::C2S_QueryStateReq);
    return PackStructBytes(w);
}

core::Result<ItemBoxCreateEvent> DecodeItemBoxCreate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ItemBoxCreateZocl>(payload, "ItemBoxCreate");
    if (!w)
    {
        return w.GetError();
    }
    ItemBoxCreateEvent ev;
    ev.netIndex = w.Value().boxIndex;
    ev.serial = w.Value().boxIndex;
    ev.tableCode = w.Value().itemTableCode;
    ev.itemIndex = w.Value().itemRecIndex;
    ev.position = UnpackInt16Pos(w.Value().pos);
    ev.ownerSerial = w.Value().ownerSerial;
    return ev;
}

core::Result<ItemBoxCreateEvent> DecodeItemBoxFixPosition(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ItemBoxFixPositionZocl>(payload, "ItemBoxFixPosition");
    if (!w)
    {
        return w.GetError();
    }
    ItemBoxCreateEvent ev;
    ev.netIndex = w.Value().boxIndex;
    ev.serial = w.Value().boxIndex;
    ev.tableCode = w.Value().itemTableCode;
    ev.itemIndex = w.Value().itemRecIndex;
    ev.position = UnpackInt16Pos(w.Value().pos);
    ev.ownerSerial = w.Value().ownerSerial;
    return ev;
}

core::Result<ItemBoxDestroyEvent> DecodeItemBoxDestroy(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ItemBoxDestroyZocl>(payload, "ItemBoxDestroy");
    if (!w)
    {
        return w.GetError();
    }
    return ItemBoxDestroyEvent{w.Value().index};
}

core::Result<ActorMoveEvent> DecodeParkingUnitCreate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ParkingUnitCreateZocl>(payload, "ParkingUnitCreate");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::ParkingUnit;
    ev.netIndex = w.Value().objIndex;
    ev.serial = w.Value().objSerial;
    ev.recIndex = w.Value().frame;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    return ev;
}

core::Result<ActorMoveEvent> DecodeParkingUnitFixPosition(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ParkingUnitFixPositionZocl>(payload, "ParkingUnitFixPosition");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::ParkingUnit;
    ev.netIndex = w.Value().objIndex;
    ev.serial = w.Value().objSerial;
    ev.recIndex = w.Value().frame;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    return ev;
}

core::Result<ActorDespawnEvent> DecodeParkingUnitDestroy(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::ParkingUnitDestroyZocl>(payload, "ParkingUnitDestroy");
    if (!w)
    {
        return w.GetError();
    }
    ActorDespawnEvent ev;
    ev.kind = ActorKind::ParkingUnit;
    ev.netIndex = w.Value().objIndex;
    ev.serial = w.Value().objSerial;
    ev.reasonCode = w.Value().destroyCode;
    return ev;
}

core::Result<ActorMoveEvent> DecodeTrapCreate(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::TrapCreateZocl>(payload, "TrapCreate");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Trap;
    ev.recIndex = w.Value().recIndex;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.raceCode = w.Value().raceCode;
    ev.cur = UnpackInt16Pos(w.Value().pos);
    return ev;
}

core::Result<ActorMoveEvent> DecodeTrapFixPosition(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::TrapFixPositionZocl>(payload, "TrapFixPosition");
    if (!w)
    {
        return w.GetError();
    }
    ActorMoveEvent ev;
    ev.kind = ActorKind::Trap;
    ev.recIndex = w.Value().recIndex;
    ev.netIndex = w.Value().index;
    ev.serial = w.Value().serial;
    ev.raceCode = w.Value().raceCode;
    ev.cur = UnpackInt16Pos(w.Value().cur);
    return ev;
}

core::Result<ActorDespawnEvent> DecodeTrapDestroy(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::TrapDestroyZocl>(payload, "TrapDestroy");
    if (!w)
    {
        return w.GetError();
    }
    ActorDespawnEvent ev;
    ev.kind = ActorKind::Trap;
    ev.serial = w.Value().serial;
    ev.reasonCode = w.Value().destroyCode;
    return ev;
}

std::vector<std::uint8_t> EncodeMovePortalRequest(std::uint8_t portalIndex,
                                                  std::array<std::uint16_t, 3> consumeItemSerial)
{
    wire::MovePortalRequestClzo w{};
    w.portalIndex = portalIndex;
    w.consumeItemSerial[0] = consumeItemSerial[0];
    w.consumeItemSerial[1] = consumeItemSerial[1];
    w.consumeItemSerial[2] = consumeItemSerial[2];
    return SerializeStruct(w);
}

core::Result<MapTransitionResult> DecodeMovePortalResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::MovePortalResultZocl>(payload, "MovePortalResult");
    if (!w)
    {
        return w.GetError();
    }
    MapTransitionResult out;
    out.retCode = w.Value().retCode;
    out.mapIndex = w.Value().mapIndex;
    out.startPos = {w.Value().startPos[0], w.Value().startPos[1], w.Value().startPos[2]};
    out.zoneCode = w.Value().zoneCode;
    out.mapInMode = 3;
    return out;
}

std::vector<std::uint8_t> EncodeGotoBasePortalRequest(std::uint16_t itemSerial)
{
    wire::GotoBasePortalRequestClzo w{};
    w.itemSerial = itemSerial;
    return SerializeStruct(w);
}

core::Result<MapTransitionResult> DecodeGotoBasePortalResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::GotoBasePortalResultZocl>(payload, "GotoBasePortalResult");
    if (!w)
    {
        return w.GetError();
    }
    MapTransitionResult out;
    out.retCode = w.Value().retCode;
    out.mapIndex = w.Value().mapCode;
    out.startPos = UnpackInt16Pos(w.Value().pos);
    out.mapInMode = 3;
    return out;
}

core::Result<std::vector<std::uint8_t>> EncodeGotoAvatorRequest(std::string_view avatorName)
{
    if (avatorName.empty() || avatorName.size() >= sizeof(wire::GotoAvatorRequestClzo::avatorName))
    {
        return core::MakeError(
            std::format("GotoAvatorRequest: avatar name length {} invalid", avatorName.size()));
    }
    wire::GotoAvatorRequestClzo w{};
    std::memcpy(w.avatorName, avatorName.data(), avatorName.size());
    w.avatorName[avatorName.size()] = '\0';
    return SerializeStruct(w);
}

core::Result<MapTransitionResult> DecodeGotoAvatorResult(std::span<const std::uint8_t> payload)
{
    const auto w = ReadExactStruct<wire::GotoAvatorResultZocl>(payload, "GotoAvatorResult");
    if (!w)
    {
        return w.GetError();
    }
    MapTransitionResult out;
    out.retCode = w.Value().retCode;
    out.mapIndex = w.Value().mapCode;
    out.startPos = {w.Value().startPos[0], w.Value().startPos[1], w.Value().startPos[2]};
    out.mapInMode = w.Value().mapInType;
    return out;
}
} // namespace synaptix::net
