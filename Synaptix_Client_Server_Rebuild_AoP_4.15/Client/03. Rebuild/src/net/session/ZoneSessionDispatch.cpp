#include "net/ZoneSession.h"

#include "core/ByteReader.h"
#include "net/WirePackets.h"

#include <array>
#include <cstdint>
#include <utility>

namespace synaptix::net
{
core::Result<void> ZoneSession::HandleMessage(const DecodedMessage& msg, std::uint64_t nowMs)
{
    if (msg.type == wire::kTypeKeepAlive)
    {
        if (pingProbeInFlight_ && nowMs >= lastPingProbeSentMs_)
        {
            RecordRttSample(static_cast<std::uint32_t>(nowMs - lastPingProbeSentMs_));
            pingProbeInFlight_ = false;
        }
        return {};
    }

    if (msg.type == wire::kTypeSpeedChallenge && msg.subType == wire::kSubSpeedChallenge)
    {
        if (pingProbeInFlight_ && nowMs >= lastPingProbeSentMs_)
        {
            RecordRttSample(static_cast<std::uint32_t>(nowMs - lastPingProbeSentMs_));
            pingProbeInFlight_ = false;
        }
        if (msg.payload.size() < sizeof(wire::SpeedChallengePayload))
        {
            FailState("SpeedChallenge[102,2]: truncated payload");
            return core::MakeError(error_);
        }
        core::ByteReader reader(msg.payload);
        wire::SpeedChallengePayload challenge{};
        if (!reader.Read(challenge))
        {
            FailState("SpeedChallenge[102,2]: read failed");
            return core::MakeError(error_);
        }
        const std::array<std::uint32_t, 4> src{challenge.key[0], challenge.key[1], challenge.key[2], challenge.key[3]};
        pendingChallengeKey_ = CalcCodeKey(src);
        challengeReceivedAtMs_ = nowMs;
        challengePending_ = true;
        return {};
    }

    if (state_ == ZoneState::FieldDownloadSent || state_ == ZoneState::FieldReady)
    {
        ++fieldReplies_;
    }

    if (msg.type == wire::kTypeAntiTamper || msg.type == wire::kTypeSystem ||
        (msg.type == wire::kTypeInit &&
         (msg.subType == wire::kSubNewPosStartRes || msg.subType == wire::kSubBaseDownloadRes)))
    {
        return HandleHandshake(msg);
    }

    auto emitDecoded = [this](auto result) -> core::Result<void>
    {
        if (!result)
        {
            return result.GetError();
        }
        EmitEvent(std::move(result).TakeValue());
        return {};
    };

    switch (msg.type)
    {
    case wire::kTypeInit:
        if (msg.subType == wire::kSubInvenDownloadRes)
        {
            auto r = DecodeInvenDownloadResult(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            invenItemsDownloaded_ += static_cast<std::uint32_t>(r.Value().items.size());
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubQuestDownloadRes)
        {
            auto r = DecodeQuestDownloadResult(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            questsDownloaded_ += static_cast<std::uint32_t>(r.Value().quests.size());
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubMonsterCreate)
        {
            return emitDecoded(DecodeMonsterCreate(msg.payload));
        }
        if (msg.subType == wire::kSubAnimusCreate)
        {
            return emitDecoded(DecodeAnimusCreate(msg.payload));
        }
        if (msg.subType == wire::kSubTowerCreate)
        {
            return emitDecoded(DecodeTowerCreate(msg.payload));
        }
        if (msg.subType == wire::kSubItemboxCreate)
        {
            return emitDecoded(DecodeItemBoxCreate(msg.payload));
        }
        if (msg.subType == wire::kSubParkingUnitCreate)
        {
            return emitDecoded(DecodeParkingUnitCreate(msg.payload));
        }
        if (msg.subType == wire::kSubTrapCreate)
        {
            return emitDecoded(DecodeTrapCreate(msg.payload));
        }
        if (msg.subType == wire::kSubPlayerDestroy)
        {
            return emitDecoded(DecodePlayerDestroy(msg.payload));
        }
        if (msg.subType == wire::kSubPlayerDie)
        {
            return emitDecoded(DecodePlayerDie(msg.payload));
        }
        if (msg.subType == wire::kSubMonsterDestroy)
        {
            return emitDecoded(DecodeMonsterDestroy(msg.payload));
        }
        if (msg.subType == wire::kSubItemboxDestroy)
        {
            return emitDecoded(DecodeItemBoxDestroy(msg.payload));
        }
        if (msg.subType == wire::kSubParkingUnitDestroy)
        {
            return emitDecoded(DecodeParkingUnitDestroy(msg.payload));
        }
        if (msg.subType == wire::kSubTrapDestroy)
        {
            return emitDecoded(DecodeTrapDestroy(msg.payload));
        }
        if (msg.subType == wire::kSubOtherNewView)
        {
            auto r = DecodeOtherNewView(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            MaybeAutoRequestShape(r.Value().netIndex, r.Value().serial);
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubOtherShapeAll)
        {
            auto r = DecodeOtherShapeAll(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            ++shapeRepliesReceived_;
            requestedShapeSerialByIndex_[r.Value().index] = r.Value().serial;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubOtherShapePart)
        {
            auto r = DecodeOtherShapePart(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            ++shapeRepliesReceived_;
            requestedShapeSerialByIndex_[r.Value().index] = r.Value().serial;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        break;

    case wire::kTypeMove:
        switch (msg.subType)
        {
        case wire::kSubMoveErrorRes:
            return emitDecoded(DecodeMoveErrorResult(msg.payload));
        case wire::kSubPlayerMove:
            return emitDecoded(DecodePlayerMove(msg.payload));
        case wire::kSubMonsterMove:
            return emitDecoded(DecodeMonsterMove(msg.payload));
        case wire::kSubPlayerFixPos:
            if (auto r = DecodePlayerFixPosition(msg.payload))
            {
                MaybeAutoRequestShape(r.Value().netIndex, r.Value().serial);
                EmitEvent(std::move(r).TakeValue());
                return {};
            }
            else
            {
                return r.GetError();
            }
        case wire::kSubMonsterFixPos:
            return emitDecoded(DecodeMonsterFixPosition(msg.payload));
        case wire::kSubPlayerStopInform:
            return emitDecoded(DecodePlayerStop(msg.payload));
        case wire::kSubPlayerRealMove:
            if (auto r = DecodePlayerRealMove(msg.payload))
            {
                MaybeAutoRequestShape(r.Value().netIndex, r.Value().serial);
                EmitEvent(std::move(r).TakeValue());
                return {};
            }
            else
            {
                return r.GetError();
            }
        case wire::kSubMonsterRealMove:
            return emitDecoded(DecodeMonsterRealMove(msg.payload));
        case wire::kSubItemBoxFixPos:
            return emitDecoded(DecodeItemBoxFixPosition(msg.payload));
        case wire::kSubParkingUnitFixPos:
            return emitDecoded(DecodeParkingUnitFixPosition(msg.payload));
        case wire::kSubTrapFixPos:
            return emitDecoded(DecodeTrapFixPosition(msg.payload));
        case wire::kSubGotoBasePortalRes:
            if (auto r = DecodeGotoBasePortalResult(msg.payload))
            {
                return ApplyMapTransition(r.Value());
            }
            else
            {
                return r.GetError();
            }
        case wire::kSubGotoAvatorRes:
            if (auto r = DecodeGotoAvatorResult(msg.payload))
            {
                return ApplyMapTransition(r.Value());
            }
            else
            {
                return r.GetError();
            }
        default:
            break;
        }
        break;

    case wire::kTypeMap:
        if (msg.subType == wire::kSubMovePortalRes)
        {
            auto r = DecodeMovePortalResult(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            return ApplyMapTransition(r.Value());
        }
        break;

    case wire::kTypeEffect:
        if (msg.subType == wire::kSubLevelUpInform)
        {
            auto r = DecodeLevelUpInform(msg.payload, worldSerial_);
            if (!r)
            {
                return r.GetError();
            }
            if (r.Value().level.has_value())
            {
                EmitEvent(std::move(r).TakeValue());
            }
            return {};
        }
        if (msg.subType == wire::kSubAlterExpInform)
        {
            return emitDecoded(DecodeAlterExpInform(msg.payload));
        }
        if (msg.subType == wire::kSubAlterMoneyInform)
        {
            return emitDecoded(DecodeAlterMoneyInform(msg.payload));
        }
        if (msg.subType == wire::kSubRecover)
        {
            auto r = DecodeRecover(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            VitalsChangedEvent vitals;
            vitals.hp = r.Value().hp;
            vitals.fp = r.Value().fp;
            vitals.sp = r.Value().sp;
            vitals.dp = r.Value().dp;
            EmitEvent(vitals);
            return {};
        }
        if (msg.subType == wire::kSubMaxHfsp)
        {
            auto r = DecodeMaxHfsp(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            VitalsChangedEvent vitals;
            vitals.maxHp = r.Value().maxHp;
            vitals.maxFp = r.Value().maxFp;
            vitals.maxSp = r.Value().maxSp;
            EmitEvent(vitals);
            return {};
        }
        if (msg.subType == wire::kSubAlterHp)
        {
            auto r = DecodeAlterHp(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            VitalsChangedEvent vitals;
            vitals.hp = r.Value();
            EmitEvent(vitals);
            return {};
        }
        if (msg.subType == wire::kSubAlterSp)
        {
            auto r = DecodeAlterSp(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            VitalsChangedEvent vitals;
            vitals.sp = r.Value();
            EmitEvent(vitals);
            return {};
        }
        if (msg.subType == wire::kSubMaxDp)
        {
            auto r = DecodeMaxDp(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            VitalsChangedEvent vitals;
            vitals.maxDp = r.Value();
            EmitEvent(vitals);
            return {};
        }
        return emitDecoded(DecodeWorldEffectPacket(msg.subType, msg.payload));

    case wire::kTypeAttack:
        if (msg.subType == wire::kSubAttackGenResult)
        {
            auto r = DecodeAttackGenResult(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            ++combatPacketsReceived_;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubAttackSkillResult)
        {
            auto r = DecodeAttackSkillResult(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            ++combatPacketsReceived_;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubAttackForceResult)
        {
            auto r = DecodeAttackForceResult(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            ++combatPacketsReceived_;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType == wire::kSubAttackSelfDestructResult)
        {
            auto r = DecodeAttackSelfDestructResult(msg.payload, config_.wireMode);
            if (!r)
            {
                return r.GetError();
            }
            ++combatPacketsReceived_;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        break;

    case wire::kTypeAssist:
        if (msg.subType == wire::kSubAssistInsert)
        {
            return emitDecoded(DecodeAssistInsert(msg.payload, worldSerial_));
        }
        if (msg.subType == wire::kSubAssistDelete)
        {
            return emitDecoded(DecodeAssistDelete(msg.payload));
        }
        break;

    case wire::kTypeItemLock:
        if (msg.subType == 17 && !msg.payload.empty())
        {
            if (msg.payload[0] == 4)
            {
                return emitDecoded(DecodeItemLockStateNotify(msg.payload));
            }
            if (msg.payload[0] == 5)
            {
                return emitDecoded(DecodeItemLockErrorNotify(msg.payload));
            }
        }
        break;

    case wire::kTypeMountSystem:
        if (msg.subType == 16)
        {
            return emitDecoded(DecodeMountState(msg.payload));
        }
        break;

    case wire::kTypeChat:
        if (msg.subType == wire::kSubChatReceipt)
        {
            return emitDecoded(DecodeChatReceipt(msg.payload));
        }
        if (msg.subType == wire::kSubChatGmNoticeInform)
        {
            return emitDecoded(DecodeChatGmNoticeInform(msg.payload));
        }
        break;

    case wire::kTypeParty:
        if (msg.subType == wire::kSubPartyInviteQuestion)
        {
            auto r = DecodePartyInviteQuestion(msg.payload);
            if (!r)
            {
                return r.GetError();
            }
            pendingPartyInviterIndex_ = r.Value().inviterIndex;
            pendingPartyInviterSerial_ = r.Value().inviterSerial;
            EmitEvent(std::move(r).TakeValue());
            return {};
        }
        if (msg.subType >= wire::kSubPartyMemberUpdate && msg.subType <= 27 &&
            msg.payload.size() == sizeof(wire::PartyMemberUpdateZocl))
        {
            auto r = DecodePartyMemberUpdate(msg.payload);
            if (r)
            {
                EmitEvent(std::move(r).TakeValue());
                return {};
            }
        }
        break;

    case wire::kTypeItem:
        if (msg.subType == wire::kSubLootItemRes)
        {
            return emitDecoded(DecodeLootItemResult(msg.payload));
        }
        if (msg.subType == wire::kSubEquipPartRes || msg.subType == wire::kSubEquipEmbellishRes)
        {
            return emitDecoded(DecodeEquipResult(msg.payload, true));
        }
        if (msg.subType == wire::kSubOffPartRes)
        {
            return emitDecoded(DecodeEquipResult(msg.payload, false));
        }
        if (msg.subType == wire::kSubItemDeleteUseZocl)
        {
            return emitDecoded(DecodeItemDeleteUse(msg.payload));
        }
        if (msg.subType == wire::kSubItemActorEffectSpawnZocl)
        {
            return emitDecoded(DecodeItemActorEffectSpawn(msg.payload));
        }
        break;

    case wire::kTypeItemTrade:
        if (msg.subType == wire::kSubShopBuySuccessRes)
        {
            return emitDecoded(DecodeShopBuySuccess(msg.payload));
        }
        if (msg.subType == wire::kSubShopBuyFailRes)
        {
            return emitDecoded(DecodeShopBuyFail(msg.payload));
        }
        if (msg.subType == wire::kSubShopSellRes)
        {
            return emitDecoded(DecodeShopSellResult(msg.payload));
        }
        break;

    case wire::kTypeUnit:
        if (msg.subType == wire::kSubUnitRepairRes)
        {
            return emitDecoded(DecodeUnitRepairResult(msg.payload));
        }
        return emitDecoded(DecodeUnitPacket(msg.subType, msg.payload));

    case wire::kTypeJournal:
        if (msg.subType == wire::kSubQuestStartInform || msg.subType == wire::kSubQuestStartInformAlt)
        {
            return emitDecoded(DecodeQuestStartInform(msg.payload));
        }
        if (msg.subType == wire::kSubQuestCompleteInform || msg.subType == wire::kSubQuestRewardPrompt)
        {
            return emitDecoded(DecodeQuestCompleteInform(msg.payload));
        }
        if (msg.subType == wire::kSubQuestProgressInform)
        {
            return emitDecoded(DecodeQuestProgressInform(msg.payload));
        }
        if (msg.subType == wire::kSubQuestFailInform)
        {
            return emitDecoded(DecodeQuestFailInform(msg.payload));
        }
        break;

    case wire::kTypeHolySys:
        if (msg.subType == wire::kSubHolyChipHp && msg.payload.size() == sizeof(wire::HolyChipHpZocl))
        {
            auto r = DecodeChipWarChipHp(msg.payload);
            if (r)
            {
                EmitEvent(std::move(r).TakeValue());
                return {};
            }
        }
        break;

    case wire::kTypeDungeon:
        return emitDecoded(DecodeDungeonPacket(msg.subType, msg.payload));

    case wire::kTypeVote:
        return emitDecoded(DecodeVotePacket(msg.subType, msg.payload));

    case wire::kTypeGuild:
        if (msg.subType <= 40 || msg.subType == 49)
        {
            return emitDecoded(DecodeGuildPacket(msg.subType, msg.payload));
        }
        break;

    case wire::kTypeBuddy:
        return emitDecoded(DecodeBuddyPacket(msg.subType, msg.payload));

    case wire::kTypePatriarch:
        return emitDecoded(DecodePatriarchPacket(msg.subType, msg.payload));

    case wire::kTypePost:
        return emitDecoded(DecodePostPacket(msg.subType, msg.payload));

    case wire::kTypeNuclear:
        return emitDecoded(DecodeNuclearPacket(msg.subType, msg.payload));

    case wire::kTypeDynamicPortal:
    case wire::kTypeHolyGem:
    case wire::kTypeHolyGuardian:
        return emitDecoded(DecodeWorldObjectNoticePacket(msg.type, msg.subType, msg.payload));

    case wire::kTypeSiege:
        return emitDecoded(DecodeSiegePacket(msg.subType, msg.payload));

    case wire::kTypeAnimus:
        return emitDecoded(DecodeAnimusPacket(msg.subType, msg.payload));

    case wire::kTypeTransportShip:
        return emitDecoded(DecodeTransportShipPacket(msg.subType, msg.payload));

    case wire::kTypeBossSms:
        return emitDecoded(DecodeBossSmsPacket(msg.subType, msg.payload));

    default:
        break;
    }

    if (auto handled = HandleWave3Message(msg); !handled)
    {
        return handled.GetError();
    }
    else if (handled.Value())
    {
        return {};
    }

    if (auto handled4 = HandleWave4Message(msg); !handled4)
    {
        return handled4.GetError();
    }
    else if (handled4.Value())
    {
        return {};
    }

    if (auto handled7 = HandleWave7Message(msg); !handled7)
    {
        return handled7.GetError();
    }
    else if (handled7.Value())
    {
        return {};
    }

    RecordUnknownPacket(msg);
    return {};
}
} // namespace synaptix::net
