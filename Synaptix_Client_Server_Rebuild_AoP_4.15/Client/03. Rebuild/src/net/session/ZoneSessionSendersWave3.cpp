#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <array>
#include <cstdint>
#include <span>

namespace synaptix::net
{
core::Result<void> ZoneSession::SendAssistCastForce(std::uint16_t forceItemSerial, std::uint8_t dstId,
                                                    std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                    const std::array<std::uint16_t, 3>& crc)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistCastForce requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistCastForceReq,
                         EncodeAssistCastForceRequest(forceItemSerial, dstId, dstIdx, dstSerial, crc));
}

core::Result<void> ZoneSession::SendAssistCastSkill(std::uint8_t skillIdx, std::uint8_t dstId, std::uint16_t dstIdx,
                                                    std::uint32_t dstSerial, const std::array<std::uint16_t, 3>& crc)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistCastSkill requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistCastSkillReq,
                         EncodeAssistCastSkillRequest(skillIdx, dstId, dstIdx, dstSerial, crc));
}

core::Result<void> ZoneSession::SendAssistCastClassSkill(std::uint16_t classSkillIdx, std::uint8_t dstId,
                                                         std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                         const std::array<std::uint16_t, 3>& crc)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistCastClassSkill requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistCastClassSkillReq,
                         EncodeAssistCastClassSkillRequest(classSkillIdx, dstId, dstIdx, dstSerial, crc));
}

core::Result<void> ZoneSession::SendAssistTowerBuild(std::uint16_t kitItemSerial, const core::Vec3& pos,
                                                     std::uint16_t kitIdx, std::span<const std::uint16_t> matSerials)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistTowerBuild requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistTowerBuildReq,
                         EncodeAssistTowerBuildRequest(kitItemSerial, pos, kitIdx, matSerials));
}

core::Result<void> ZoneSession::SendAssistTowerDestroy(std::uint32_t towerSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistTowerDestroy requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistTowerDestroyReq,
                         EncodeAssistTowerDestroyRequest(towerSerial));
}

core::Result<void> ZoneSession::SendAssistTrapDeploy(std::uint16_t itemSerial, const core::Vec3& pos,
                                                     std::uint16_t trapIdx, const std::array<std::uint16_t, 3>& crc)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistTrapDeploy requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistTrapDeployReq,
                         EncodeAssistTrapDeployRequest(itemSerial, pos, trapIdx, crc));
}

core::Result<void> ZoneSession::SendAssistTrapDisarm(std::uint32_t trapSerial, std::uint16_t disarmItemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistTrapDisarm requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistTrapDisarmReq,
                         EncodeAssistTrapDisarmRequest(trapSerial, disarmItemSerial));
}

core::Result<void> ZoneSession::SendAssistRecallAnswer(std::uint16_t callerIndex, bool accept)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAssistRecallAnswer requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistRecallAnswerReq,
                         EncodeAssistRecallAnswerRequest(callerIndex, accept));
}

core::Result<void> ZoneSession::SendAttackCounter(std::uint8_t attType, std::uint8_t weaponPart,
                                                  std::uint16_t bulletSerial, std::int16_t targetX,
                                                  std::int16_t targetZ)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAttackCounter requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAttack, wire::kSubAttackCounterReq,
                         EncodeAttackCounterRequest(attType, weaponPart, bulletSerial, targetX, targetZ));
}

core::Result<void> ZoneSession::SendAttackSiege(std::uint8_t dstId, std::uint16_t dstIdx, std::int16_t posX,
                                                std::int16_t posZ, std::uint8_t attPart, std::uint16_t bulletSerial,
                                                std::uint16_t effBtSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAttackSiege requires FieldReady state");
    }
    return SendEncrypted(
        wire::kTypeAttack, wire::kSubAttackSiegeReq,
        EncodeAttackSiegeRequest(dstId, dstIdx, posX, posZ, attPart, bulletSerial, effBtSerial));
}

core::Result<void> ZoneSession::SendMapBindPoint(std::int16_t npcIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendMapBindPoint requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeMap, wire::kSubMapBindPointReq, EncodeMapBindPointRequest(npcIndex));
}

core::Result<void> ZoneSession::SendMapRecall(std::uint16_t targetIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendMapRecall requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeMap, wire::kSubMapRecallReq, EncodeMapRecallRequest(targetIndex));
}
} // namespace synaptix::net
