#include "net/codecs/CodecsWave4GuildWorld.h"

#include "core/ByteReader.h"
#include "net/codecs/CodecHelpers.h"

#include <format>

namespace synaptix::net
{
using namespace detail;

// ---------------------------------------------------------------------------
// Position [4, x] Wave-4 Encoders
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> EncodeMoveModeChangeRequest(std::uint8_t moveType)
{
    return SerializeStruct(wire::MoveTypeChangeReqClzo{moveType});
}

std::vector<std::uint8_t> EncodePositionParamRequest(std::uint32_t param)
{
    return SerializeStruct(wire::PositionParamReqClzo{param});
}

std::vector<std::uint8_t> EncodeLimitMapExitRequest(std::uint8_t pad)
{
    return SerializeStruct(wire::LimitMapExitReqClzo{pad});
}

// ---------------------------------------------------------------------------
// Event C2S [11, 24/26/28] Encoders
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> EncodeEventClassInitConfirmRequest(std::uint8_t baseClassIdx)
{
    return SerializeStruct(wire::EventClassInitConfirmReqClzo{baseClassIdx});
}

std::vector<std::uint8_t> EncodeEventClassInitCheckRequest(std::uint8_t pad)
{
    return SerializeStruct(wire::EventPadReqClzo{pad});
}

std::vector<std::uint8_t> EncodeEventPvpResetRequest(std::uint8_t pad)
{
    return SerializeStruct(wire::EventPadReqClzo{pad});
}

// ---------------------------------------------------------------------------
// Position [4, x] Wave-4 Decoder
// ---------------------------------------------------------------------------

core::Result<PositionWave4Event> DecodePositionWave4Packet(std::uint8_t subType, std::span<const std::uint8_t> payload)
{
    PositionWave4Event ev{};
    ev.subType = subType;

    switch (subType)
    {
    case wire::kSubAnimusFixPos:
    {
        const auto wRes = ReadExactStruct<wire::AnimusFixPositionZocl>(payload, "AnimusFixPos[4,24]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::AnimusFixPos;
        ev.recIndex = w.recIndex;
        ev.netIndex = w.index;
        ev.serial = w.serial;
        ev.position = UnpackInt16Pos(w.cur);
        ev.targetX = static_cast<float>(w.tar[0]);
        ev.targetZ = static_cast<float>(w.tar[1]);
        ev.hasTarget = true;
        ev.levelOrSide = w.level;
        ev.hpOrBuildSec = w.hp;
        ev.ownerOrMasterSerial = w.masterSerial;
        ev.speed = w.speed;
        return ev;
    }

    case wire::kSubPlayerStateFlag1Zocl:
    case wire::kSubPlayerStateFlag2Zocl:
    {
        const auto wRes = ReadExactStruct<wire::PlayerStateFlagZocl>(payload, "PlayerStateFlag[4,25/41]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubPlayerStateFlag1Zocl) ? PositionWave4Event::Action::PlayerStateFlag1
                                                                : PositionWave4Event::Action::PlayerStateFlag2;
        ev.serial = wRes.Value().serial;
        ev.stateFlag = wRes.Value().stateFlag;
        return ev;
    }

    case wire::kSubBreakStopZocl:
    {
        const auto wRes = ReadExactStruct<wire::BreakStopZocl>(payload, "BreakStop[4,30]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = PositionWave4Event::Action::BreakStop;
        ev.objId = wRes.Value().objId;
        ev.serial = wRes.Value().serial;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }

    case wire::kSubLocalPlayerStateZocl:
    case wire::kSubPositionFollowNoticeZocl:
    {
        const auto bRes = ReadSingleByte(payload, "PositionByte[4,34/40]");
        if (!bRes)
        {
            return bRes.GetError();
        }
        ev.action = (subType == wire::kSubLocalPlayerStateZocl) ? PositionWave4Event::Action::LocalPlayerState
                                                                : PositionWave4Event::Action::FollowNotice;
        ev.errOrState = bRes.Value();
        return ev;
    }

    case wire::kSubTowerStateZocl:
    {
        const auto wRes = ReadExactStruct<wire::TowerStateZocl>(payload, "TowerState[4,35]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = PositionWave4Event::Action::TowerState;
        ev.serial = wRes.Value().towerSerial;
        ev.errOrState = wRes.Value().state;
        return ev;
    }

    case wire::kSubLimitMapWarpZocl:
    {
        const auto wRes = ReadExactStruct<wire::LimitMapWarpZocl>(payload, "LimitMapWarp[4,43]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = PositionWave4Event::Action::LimitMapWarp;
        ev.errOrState = wRes.Value().errCode;
        ev.mapOrRace = wRes.Value().mapCode;
        ev.position = UnpackInt16Pos(wRes.Value().pos);
        return ev;
    }

    case wire::kSubHolyStoneFixPos:
    {
        const auto wRes = ReadExactStruct<wire::HolyStoneFixPosZocl>(payload, "HolyStoneFixPos[4,166]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::HolyStoneFixPos;
        ev.recIndex = w.recIndex;
        ev.netIndex = w.index;
        ev.serial = w.serial;
        ev.position = UnpackInt16Pos(w.pos);
        ev.mapOrRace = w.raceCode;
        ev.errOrState = w.state;
        ev.hpByte = w.hpByte;
        ev.ownerOrMasterSerial = w.ownerId;
        return ev;
    }

    case wire::kSubStaticKeeperFixPos:
    {
        const auto wRes = ReadExactStruct<wire::StaticKeeperFixPosZocl>(payload, "StaticKeeperFixPos[4,167]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::StaticKeeperFixPos;
        ev.recIndex = w.recIndex;
        ev.netIndex = w.index;
        ev.serial = w.serial;
        ev.position = UnpackInt16Pos(w.pos);
        return ev;
    }

    case wire::kSubGuardTowerFixPos:
    {
        const auto wRes = ReadExactStruct<wire::GuardTowerFixPosZocl>(payload, "GuardTowerFixPos[4,168]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::GuardTowerFixPos;
        ev.recIndex = w.recIndex;
        ev.netIndex = w.index;
        ev.serial = w.serial;
        ev.position = UnpackInt16Pos(w.pos);
        ev.hpOrBuildSec = w.buildSec;
        ev.ownerOrMasterSerial = w.masterSerial;
        ev.errOrState = w.state;
        ev.mapOrRace = w.raceCode;
        return ev;
    }

    case wire::kSubMineGateBoxFixPos:
    {
        const auto wRes = ReadExactStruct<wire::MineGateBoxFixPosZocl>(payload, "MineGateBoxFixPos[4,170]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::MineGateBoxFixPos;
        ev.recIndex = w.recIndex;
        ev.serial = w.serial;
        ev.ownerOrMasterSerial = w.ownerSerial;
        ev.name = ReadTrimmedFixedString(w.name, sizeof(w.name));
        ev.position = UnpackInt16Pos(w.pos);
        return ev;
    }

    case wire::kSubBattleTrapFixPos:
    {
        const auto wRes = ReadExactStruct<wire::BattleTrapFixPosZocl>(payload, "BattleTrapFixPos[4,171]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::TrapFixPos;
        ev.recIndex = w.recIndex;
        ev.netIndex = w.index;
        ev.serial = w.serial;
        ev.position = UnpackInt16Pos(w.pos);
        return ev;
    }

    case wire::kSubBattleGateOpenZocl:
    case wire::kSubBattleGateBarrierZocl:
    {
        const auto wRes = ReadExactStruct<wire::BattleGateBarrierZocl>(payload, "BattleGateBarrier[4,172/173]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = (subType == wire::kSubBattleGateOpenZocl) ? PositionWave4Event::Action::BattleGateOpen
                                                              : PositionWave4Event::Action::BattleGateBarrier;
        ev.serial = wRes.Value().gateIdx;
        ev.active = (wRes.Value().active != 0u);
        return ev;
    }

    case wire::kSubBattleGateVfxZocl:
    {
        const auto wRes = ReadExactStruct<wire::BattleGateVfxZocl>(payload, "BattleGateVfx[4,174]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = PositionWave4Event::Action::BattleGateVfx;
        ev.serial = wRes.Value().gateIdx;
        return ev;
    }

    case wire::kSubBattleGateSideZocl:
    {
        const auto wRes = ReadExactStruct<wire::BattleGateSideZocl>(payload, "BattleGateSide[4,175]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        ev.action = PositionWave4Event::Action::BattleGateSide;
        ev.serial = wRes.Value().gateIdx;
        ev.levelOrSide = wRes.Value().side;
        return ev;
    }

    case wire::kSubKeeperMoveZocl:
    {
        const auto wRes = ReadExactStruct<wire::KeeperMoveZocl>(payload, "KeeperMove[4,177]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::KeeperMove;
        ev.serial = w.serial;
        ev.position = UnpackInt16Pos(w.cur);
        ev.targetX = static_cast<float>(w.tar[0]);
        ev.targetZ = static_cast<float>(w.tar[1]);
        ev.hasTarget = true;
        return ev;
    }

    case wire::kSubSpecialObjFixPos:
    {
        const auto wRes = ReadExactStruct<wire::SpecialObjFixPosZocl>(payload, "SpecialObjFixPos[4,180]");
        if (!wRes)
        {
            return wRes.GetError();
        }
        const auto& w = wRes.Value();
        ev.action = PositionWave4Event::Action::SpecialObjFixPos;
        ev.recIndex = w.recIndex;
        ev.netIndex = w.index;
        ev.serial = w.serial;
        ev.hpOrBuildSec = w.hp;
        ev.position = UnpackInt16Pos(w.pos);
        return ev;
    }

    default:
        return core::MakeError(std::format("PositionWave4[4,{}]: unsupported subtype", subType));
    }
}
} // namespace synaptix::net
