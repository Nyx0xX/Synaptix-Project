#include "world/WorldWave4Systems.h"

#include <algorithm>

namespace synaptix::world
{
void WorldWave4Systems::SetClassProgression(std::uint16_t currentClassCode, std::uint16_t baseClassCode,
                                            std::uint32_t bonusPoints) noexcept
{
    classState_.currentClassCode = currentClassCode;
    classState_.baseClassCode = baseClassCode;
    classState_.classHistory[0] = baseClassCode;
    classState_.classBonusPoints = bonusPoints;
    classState_.lastErrorCode = 0u;
}

void WorldWave4Systems::OfferClassPromotions(std::vector<std::uint16_t> candidateCodes)
{
    classState_.offeredClasses = std::move(candidateCodes);
}

bool WorldWave4Systems::ApplyClassChange(std::uint16_t newClassCode, std::uint8_t errCode)
{
    classState_.lastErrorCode = errCode;
    if (errCode != 0u)
    {
        return false;
    }
    if (!classState_.offeredClasses.empty() &&
        std::find(classState_.offeredClasses.begin(), classState_.offeredClasses.end(), newClassCode) ==
            classState_.offeredClasses.end())
    {
        return false;
    }
    classState_.currentClassCode = newClassCode;
    for (std::uint16_t& slot : classState_.classHistory)
    {
        if (slot == 0u)
        {
            slot = newClassCode;
            break;
        }
    }
    classState_.offeredClasses.clear();
    return true;
}

bool WorldWave4Systems::ResetClassProgression(std::uint8_t errCode, RpgSystems* rpg)
{
    classState_.lastErrorCode = errCode;
    if (errCode != 0u)
    {
        return false;
    }
    classState_.currentClassCode = classState_.baseClassCode;
    classState_.classHistory = {classState_.baseClassCode, 0u, 0u};
    classState_.offeredClasses.clear();
    ++classState_.skillResetCount;
    if (rpg != nullptr)
    {
        for (std::uint8_t i = 0; i < kSkillSlotCount; ++i)
        {
            rpg->SetSkillPt(i, 0u, false);
        }
        for (std::uint8_t i = 0; i < kForceMasteryCount; ++i)
        {
            rpg->SetForceMasteryPt(i, 0u, false);
        }
    }
    return true;
}

void WorldWave4Systems::SyncMasteryProgress(RpgSystems& rpg, MasterySlot slot, std::uint32_t pt) noexcept
{
    rpg.SetMasteryPt(slot, pt);
}

void WorldWave4Systems::SyncSkillOrForceMastery(RpgSystems& rpg, bool isForce, std::uint8_t index, std::uint32_t pt,
                                                bool unlocked) noexcept
{
    if (isForce)
    {
        rpg.SetForceMasteryPt(index, pt, unlocked);
    }
    else
    {
        rpg.SetSkillPt(index, pt, unlocked);
    }
}

void WorldWave4Systems::SetPvpHudStats(std::uint32_t kills, std::uint32_t deaths, double pvpPts, double contribPts,
                                       std::uint8_t grade, std::uint16_t rank) noexcept
{
    classState_.pvpKills = kills;
    classState_.pvpDeaths = deaths;
    classState_.pvpPoints = pvpPts;
    classState_.contributionPoints = contribPts;
    classState_.pvpGrade = grade;
    classState_.pvpRank = rank;
}

void WorldWave4Systems::SetElementalResists(const std::array<std::int16_t, 4>& resists) noexcept
{
    for (std::size_t i = 0; i < 4u; ++i)
    {
        classState_.elementalResists[i] = std::clamp<std::int16_t>(resists[i], -200, 200);
    }
}

void WorldWave4Systems::SetSpecialPoints(std::uint8_t idx, std::uint32_t val) noexcept
{
    if (idx < classState_.specialPoints.size())
    {
        classState_.specialPoints[idx] = val;
    }
}

bool WorldWave4Systems::UnlockBags(std::uint8_t totalBags, std::uint8_t errCode) noexcept
{
    bagAndStore_.lastErrorCode = errCode;
    if (errCode != 0u || totalBags == 0u || totalBags > kBagCount)
    {
        return false;
    }
    bagAndStore_.unlockedBags = std::max(bagAndStore_.unlockedBags, totalBags);
    return true;
}

bool WorldWave4Systems::CanAccessBagSlot(std::uint8_t slot) const noexcept
{
    return slot < bagAndStore_.UnlockedSlotCount();
}

bool WorldWave4Systems::ArrangeBagMoveOrMerge(RpgSystems& rpg, std::uint8_t srcSlot, std::uint8_t dstSlot)
{
    if (!CanAccessBagSlot(srcSlot) || !CanAccessBagSlot(dstSlot))
    {
        bagAndStore_.lastErrorCode = 1u;
        return false;
    }
    const bool ok = rpg.MoveItem(srcSlot, dstSlot);
    bagAndStore_.lastErrorCode = ok ? 0u : 2u;
    return ok;
}

bool WorldWave4Systems::ArrangeBagSplit(RpgSystems& rpg, std::uint8_t srcSlot, std::uint8_t dstSlot,
                                        std::uint32_t splitCount)
{
    if (!CanAccessBagSlot(srcSlot) || !CanAccessBagSlot(dstSlot))
    {
        bagAndStore_.lastErrorCode = 1u;
        return false;
    }
    const bool ok = rpg.SplitStack(srcSlot, dstSlot, splitCount);
    bagAndStore_.lastErrorCode = ok ? 0u : 2u;
    return ok;
}

void WorldWave4Systems::ConfigureAutoLoot(bool enabled, std::uint32_t tableMask,
                                          std::vector<std::uint16_t> blacklist)
{
    bagAndStore_.autoLootEnabled = enabled;
    bagAndStore_.autoLootTableMask = tableMask;
    bagAndStore_.autoLootBlacklist = std::move(blacklist);
}

bool WorldWave4Systems::ShouldAutoLoot(std::uint8_t tableCode, std::uint16_t itemIndex) const noexcept
{
    if (!bagAndStore_.autoLootEnabled)
    {
        return false;
    }
    if (tableCode < 32u && (bagAndStore_.autoLootTableMask & (1u << tableCode)) == 0u)
    {
        return false;
    }
    return std::find(bagAndStore_.autoLootBlacklist.begin(), bagAndStore_.autoLootBlacklist.end(), itemIndex) ==
           bagAndStore_.autoLootBlacklist.end();
}

void WorldWave4Systems::UpsertNpcLimitedStock(std::uint16_t storeIndex, std::uint8_t tableCode,
                                              std::uint16_t itemIndex, std::uint32_t remainingStock,
                                              std::uint32_t maxStock, std::uint64_t priceDalant)
{
    for (NpcLimitedStockEntry& entry : bagAndStore_.limitedStocks)
    {
        if (entry.storeIndex == storeIndex && entry.itemIndex == itemIndex)
        {
            entry.tableCode = tableCode;
            entry.remainingStock = remainingStock;
            entry.maxStock = std::max(entry.maxStock, maxStock);
            entry.priceDalant = priceDalant;
            return;
        }
    }
    bagAndStore_.limitedStocks.push_back(NpcLimitedStockEntry{storeIndex, tableCode, itemIndex, remainingStock,
                                                              std::max(remainingStock, maxStock), priceDalant});
}

bool WorldWave4Systems::PurchaseNpcLimitedStock(RpgSystems& rpg, std::uint16_t storeIndex, std::uint16_t itemIndex,
                                                std::uint32_t quantity)
{
    if (quantity == 0u)
    {
        return false;
    }
    for (NpcLimitedStockEntry& entry : bagAndStore_.limitedStocks)
    {
        if (entry.storeIndex == storeIndex && entry.itemIndex == itemIndex)
        {
            if (entry.remainingStock < quantity)
            {
                bagAndStore_.lastErrorCode = 3u;
                return false;
            }
            if (!rpg.ShopBuy(entry.tableCode, entry.itemIndex, quantity, entry.priceDalant))
            {
                bagAndStore_.lastErrorCode = 4u;
                return false;
            }
            entry.remainingStock -= quantity;
            bagAndStore_.lastErrorCode = 0u;
            return true;
        }
    }
    bagAndStore_.lastErrorCode = 5u;
    return false;
}

void WorldWave4Systems::SetExchangeRate(std::uint32_t dalantPerGold, std::uint8_t taxPercent) noexcept
{
    bagAndStore_.exchangeDalantPerGold = std::max<std::uint32_t>(1u, dalantPerGold);
    bagAndStore_.exchangeTaxPercent = std::min<std::uint8_t>(taxPercent, 50u);
}

bool WorldWave4Systems::ExchangeCurrency(RpgSystems& rpg, bool dalantToGold, std::uint64_t inputAmount,
                                         std::uint8_t errCode)
{
    bagAndStore_.lastErrorCode = errCode;
    if (errCode != 0u || inputAmount == 0u || bagAndStore_.exchangeDalantPerGold == 0u)
    {
        return false;
    }
    const std::uint64_t rate = bagAndStore_.exchangeDalantPerGold;
    const std::uint64_t curDalant = rpg.Dalant();
    const std::uint64_t curGold = rpg.Gold();
    if (dalantToGold)
    {
        const std::uint64_t goldOut = inputAmount / rate;
        const std::uint64_t fee = (inputAmount * bagAndStore_.exchangeTaxPercent) / 100ull;
        const std::uint64_t totalDalantCost = inputAmount + fee;
        if (goldOut == 0u || curDalant < totalDalantCost)
        {
            bagAndStore_.lastErrorCode = 6u;
            return false;
        }
        rpg.SetBalances(curDalant - totalDalantCost, curGold + goldOut);
    }
    else
    {
        if (curGold < inputAmount)
        {
            bagAndStore_.lastErrorCode = 6u;
            return false;
        }
        const std::uint64_t grossDalant = inputAmount * rate;
        const std::uint64_t fee = (grossDalant * bagAndStore_.exchangeTaxPercent) / 100ull;
        rpg.SetBalances(curDalant + (grossDalant - fee), curGold - inputAmount);
    }
    ++bagAndStore_.exchangeCount;
    return true;
}

void WorldWave4Systems::SetNpcOfferedQuests(std::vector<NpcOfferedQuest> offers)
{
    questJournal_.offeredQuests = std::move(offers);
}

bool WorldWave4Systems::AcceptOfferedQuest(RpgSystems& rpg, std::uint8_t slotIndex, std::uint16_t questIndex)
{
    const auto it = std::find_if(questJournal_.offeredQuests.begin(), questJournal_.offeredQuests.end(),
                                 [questIndex](const NpcOfferedQuest& q) { return q.questIndex == questIndex; });
    if (it == questJournal_.offeredQuests.end())
    {
        questJournal_.lastErrorCode = 1u;
        return false;
    }
    RpgQuestEntry qEntry{};
    qEntry.slotIndex = slotIndex;
    qEntry.questType = it->questType;
    qEntry.questIndex = it->questIndex;
    if (!rpg.AddOrUpdateQuest(qEntry))
    {
        questJournal_.lastErrorCode = 2u;
        return false;
    }
    if (it->timeLimitSec > 0u)
    {
        bool updated = false;
        for (TimedQuestTimer& t : questJournal_.timedQuests)
        {
            if (t.questIndex == questIndex)
            {
                t.remainingSec = static_cast<float>(it->timeLimitSec);
                t.expired = false;
                updated = true;
                break;
            }
        }
        if (!updated)
        {
            questJournal_.timedQuests.push_back(
                TimedQuestTimer{questIndex, static_cast<float>(it->timeLimitSec), false});
        }
    }
    questJournal_.lastErrorCode = 0u;
    return true;
}

bool WorldWave4Systems::GiveUpQuest(RpgSystems& rpg, std::uint16_t questIndex, std::uint8_t errCode)
{
    questJournal_.lastErrorCode = errCode;
    if (errCode != 0u)
    {
        return false;
    }
    const bool activeInRpg = std::any_of(rpg.Quests().begin(), rpg.Quests().end(),
                                         [questIndex](const RpgQuestEntry& q) { return q.questIndex == questIndex; });
    if (!activeInRpg)
    {
        return false;
    }
    RpgQuestEntry reset{};
    for (const RpgQuestEntry& q : rpg.Quests())
    {
        if (q.questIndex == questIndex)
        {
            reset = q;
            break;
        }
    }
    reset.questIndex = 0u;
    reset.completed = false;
    reset.counts = {};
    (void)rpg.AddOrUpdateQuest(reset);
    questJournal_.timedQuests.erase(
        std::remove_if(questJournal_.timedQuests.begin(), questJournal_.timedQuests.end(),
                       [questIndex](const TimedQuestTimer& t) { return t.questIndex == questIndex; }),
        questJournal_.timedQuests.end());
    ++questJournal_.givenUpQuestCount;
    return true;
}

bool WorldWave4Systems::SelectQuestRewardAndComplete(RpgSystems& rpg, std::uint16_t questIndex,
                                                     std::uint8_t rewardChoice, std::uint64_t rewardDalant,
                                                     const RpgItem* rewardItem)
{
    if (!rpg.CompleteQuest(questIndex, rewardDalant, rewardItem))
    {
        questJournal_.lastErrorCode = 3u;
        return false;
    }
    questJournal_.selectedRewardChoice = rewardChoice;
    questJournal_.lastCompletedQuestIndex = questIndex;
    questJournal_.timedQuests.erase(
        std::remove_if(questJournal_.timedQuests.begin(), questJournal_.timedQuests.end(),
                       [questIndex](const TimedQuestTimer& t) { return t.questIndex == questIndex; }),
        questJournal_.timedQuests.end());
    questJournal_.lastErrorCode = 0u;
    return true;
}

void WorldWave4Systems::UpdateTimedQuest(std::uint16_t questIndex, std::uint32_t remainSec, bool expired)
{
    for (TimedQuestTimer& t : questJournal_.timedQuests)
    {
        if (t.questIndex == questIndex)
        {
            t.remainingSec = static_cast<float>(remainSec);
            t.expired = expired || (remainSec == 0u);
            return;
        }
    }
    questJournal_.timedQuests.push_back(
        TimedQuestTimer{questIndex, static_cast<float>(remainSec), expired || (remainSec == 0u)});
}

void WorldWave4Systems::StepTimedQuests(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    for (TimedQuestTimer& timer : questJournal_.timedQuests)
    {
        if (!timer.expired && timer.remainingSec > 0.0f)
        {
            timer.remainingSec = std::max(0.0f, timer.remainingSec - dtSeconds);
            if (timer.remainingSec <= 0.0f)
            {
                timer.expired = true;
            }
        }
    }
}

void WorldWave4Systems::StartGuildBattle(bool scrambled, std::uint16_t mapCode, std::string_view opponentGuildName,
                                         float durationSec)
{
    guildWave4_.battle.active = true;
    guildWave4_.battle.scrambled = scrambled;
    guildWave4_.battle.mapCode = mapCode;
    guildWave4_.battle.opponentGuildName.assign(opponentGuildName);
    guildWave4_.battle.selfScore = 0u;
    guildWave4_.battle.opponentScore = 0u;
    guildWave4_.battle.remainingSec = std::max(0.0f, durationSec);
    guildWave4_.battle.result = 0;
    guildWave4_.lastErrorCode = 0u;
}

void WorldWave4Systems::UpdateGuildBattleScore(std::uint32_t selfScore, std::uint32_t opponentScore) noexcept
{
    guildWave4_.battle.selfScore = selfScore;
    guildWave4_.battle.opponentScore = opponentScore;
}

void WorldWave4Systems::EndGuildBattle(std::int8_t result, std::uint8_t errCode) noexcept
{
    guildWave4_.lastErrorCode = errCode;
    guildWave4_.battle.active = false;
    guildWave4_.battle.remainingSec = 0.0f;
    guildWave4_.battle.result = result;
}

void WorldWave4Systems::SetGuildElectionCandidates(std::vector<GuildElectionCandidate> candidates, bool open)
{
    guildWave4_.electionCandidates = std::move(candidates);
    guildWave4_.electionOpen = open;
    if (open)
    {
        guildWave4_.votedMasterSerial = 0u;
    }
}

bool WorldWave4Systems::CastGuildMasterVote(std::uint32_t candidateSerial, std::uint8_t errCode)
{
    guildWave4_.lastErrorCode = errCode;
    if (errCode != 0u || !guildWave4_.electionOpen || guildWave4_.votedMasterSerial != 0u)
    {
        return false;
    }
    for (GuildElectionCandidate& c : guildWave4_.electionCandidates)
    {
        if (c.serial == candidateSerial)
        {
            ++c.votes;
            guildWave4_.votedMasterSerial = candidateSerial;
            return true;
        }
    }
    return false;
}

void WorldWave4Systems::SetGuildRoomState(bool entered, std::uint16_t roomType, std::uint16_t mapCode,
                                          std::uint32_t ownerGuildSerial) noexcept
{
    guildWave4_.room.entered = entered;
    guildWave4_.room.roomType = roomType;
    guildWave4_.room.mapCode = mapCode;
    guildWave4_.room.ownerGuildSerial = ownerGuildSerial;
}

void WorldWave4Systems::SetGuildBulletin(std::vector<GuildBulletinPost> posts)
{
    guildWave4_.bulletin = std::move(posts);
}

void WorldWave4Systems::AppendGuildBulletinPost(std::uint32_t postId, std::string_view author, std::string_view message)
{
    for (GuildBulletinPost& post : guildWave4_.bulletin)
    {
        if (post.postId == postId)
        {
            post.author.assign(author);
            post.message.assign(message);
            return;
        }
    }
    guildWave4_.bulletin.push_back(GuildBulletinPost{postId, std::string(author), std::string(message)});
}

void WorldWave4Systems::SetGuildHonor(std::uint32_t honorPoints, std::uint16_t honorRank) noexcept
{
    guildWave4_.honorPoints = honorPoints;
    guildWave4_.honorRank = honorRank;
}

void WorldWave4Systems::SyncGuildAlliances(EndgameSystems& endgame, std::vector<GuildAllianceEntry> alliances)
{
    endgame.SetGuildAlliances(std::move(alliances));
}

void WorldWave4Systems::SetLocalPosture(ActorPosture posture, std::uint32_t followTargetSerial) noexcept
{
    entityState_.localPosture = posture;
    entityState_.followTargetSerial = (posture == ActorPosture::Follow) ? followTargetSerial : 0u;
}

void WorldWave4Systems::SetMoveAndCombatMode(std::uint8_t moveMode, bool combatMode) noexcept
{
    entityState_.moveMode = moveMode;
    entityState_.combatMode = combatMode;
}

void WorldWave4Systems::SetSecondPasswordInform(bool hasPassword, std::uint8_t failCount, std::uint8_t hintIdx,
                                                std::uint8_t hintFailCount) noexcept
{
    entityState_.secondPassword.hasPassword = hasPassword;
    entityState_.secondPassword.hintIndex = hintIdx;
    entityState_.secondPassword.hintFailCount = hintFailCount;
    entityState_.secondPassword.attemptsRemaining = (failCount < 5u) ? static_cast<std::uint8_t>(5u - failCount) : 0u;
}

void WorldWave4Systems::ApplyUiLockCreateAck(std::uint8_t errCode, std::uint8_t hintIdx) noexcept
{
    entityState_.secondPassword.lastErrorCode = errCode;
    if (errCode == 0u)
    {
        entityState_.secondPassword.hasPassword = true;
        entityState_.secondPassword.unlocked = true;
        entityState_.secondPassword.locked = false;
        entityState_.secondPassword.hintIndex = hintIdx;
        entityState_.secondPassword.attemptsRemaining = 5u;
    }
}

void WorldWave4Systems::ApplyUiLockCertifyAck(std::uint8_t errCode, std::uint8_t failCount) noexcept
{
    entityState_.secondPassword.lastErrorCode = errCode;
    if (errCode == 0u)
    {
        entityState_.secondPassword.hasPassword = true;
        entityState_.secondPassword.unlocked = true;
        entityState_.secondPassword.locked = false;
        entityState_.secondPassword.attemptsRemaining = 5u;
    }
    else
    {
        entityState_.secondPassword.unlocked = false;
        entityState_.secondPassword.attemptsRemaining =
            (failCount < 5u) ? static_cast<std::uint8_t>(5u - failCount) : 0u;
        if (entityState_.secondPassword.attemptsRemaining == 0u)
        {
            entityState_.secondPassword.locked = true;
        }
    }
}

void WorldWave4Systems::SetSecondPasswordRecovered(std::uint8_t errCode, std::uint8_t hintFailCount,
                                                   std::string_view recoveredPassword)
{
    entityState_.secondPassword.lastErrorCode = errCode;
    entityState_.secondPassword.hintFailCount = hintFailCount;
    if (errCode == 0u)
    {
        entityState_.secondPassword.recoveredPassword.assign(recoveredPassword);
    }
}

void WorldWave4Systems::RecordWorldObjectFixPos(EntityKind kind, std::uint32_t serial, const core::Vec3& position,
                                                std::uint8_t state, EntityStore* store)
{
    bool updated = false;
    for (WorldObjectFixPos& obj : entityState_.objectFixPositions)
    {
        if (obj.kind == kind && obj.serial == serial)
        {
            obj.position = position;
            obj.state = state;
            updated = true;
            break;
        }
    }
    if (!updated)
    {
        entityState_.objectFixPositions.push_back(WorldObjectFixPos{kind, serial, position, state});
    }
    if (store != nullptr && serial != 0u)
    {
        EntityId id = store->FindBySerial(kind, serial);
        if (!id.IsValid())
        {
            SpawnDesc desc{};
            desc.kind = kind;
            desc.netSerial = serial;
            desc.position = position;
            desc.flags = EntityFlag::Alive;
            desc.animState = state;
            id = store->Spawn(desc);
        }
        if (id.IsValid())
        {
            const std::uint32_t dense = store->DenseIndexOf(id);
            if (dense < store->Count())
            {
                EntityColumns cols = store->Columns();
                cols.x[dense] = position.x;
                cols.y[dense] = position.y;
                cols.z[dense] = position.z;
                cols.targetX[dense] = position.x;
                cols.targetZ[dense] = position.z;
                cols.animState[dense] = state;
            }
        }
    }
}

std::optional<WorldObjectFixPos> WorldWave4Systems::FindWorldObjectFixPos(EntityKind kind,
                                                                          std::uint32_t serial) const noexcept
{
    for (const WorldObjectFixPos& obj : entityState_.objectFixPositions)
    {
        if (obj.kind == kind && obj.serial == serial)
        {
            return obj;
        }
    }
    return std::nullopt;
}

bool WorldWave4Systems::CreateSecondPassword(std::string_view password, std::uint8_t errCode)
{
    entityState_.secondPassword.lastErrorCode = errCode;
    if (errCode != 0u || password.empty() || password.size() > 16u || entityState_.secondPassword.hasPassword)
    {
        return false;
    }
    entityState_.secondPassword.hasPassword = true;
    entityState_.secondPassword.unlocked = true;
    entityState_.secondPassword.locked = false;
    entityState_.secondPassword.attemptsRemaining = 5u;
    entityState_.secondPassword.passwordToken.assign(password);
    return true;
}

bool WorldWave4Systems::VerifySecondPassword(std::string_view password, std::uint8_t errCode)
{
    entityState_.secondPassword.lastErrorCode = errCode;
    if (errCode != 0u || !entityState_.secondPassword.hasPassword ||
        entityState_.secondPassword.attemptsRemaining == 0u)
    {
        if (entityState_.secondPassword.attemptsRemaining > 0u)
        {
            --entityState_.secondPassword.attemptsRemaining;
        }
        if (entityState_.secondPassword.attemptsRemaining == 0u)
        {
            entityState_.secondPassword.locked = true;
        }
        entityState_.secondPassword.unlocked = false;
        return false;
    }
    if (password != entityState_.secondPassword.passwordToken)
    {
        if (entityState_.secondPassword.attemptsRemaining > 0u)
        {
            --entityState_.secondPassword.attemptsRemaining;
        }
        entityState_.secondPassword.unlocked = false;
        return false;
    }
    entityState_.secondPassword.unlocked = true;
    entityState_.secondPassword.locked = false;
    entityState_.secondPassword.attemptsRemaining = 5u;
    return true;
}

bool WorldWave4Systems::ChangeSecondPassword(std::string_view oldPassword, std::string_view newPassword,
                                             std::uint8_t errCode)
{
    entityState_.secondPassword.lastErrorCode = errCode;
    if (errCode != 0u || !entityState_.secondPassword.hasPassword || newPassword.empty() || newPassword.size() > 16u ||
        oldPassword != entityState_.secondPassword.passwordToken)
    {
        return false;
    }
    entityState_.secondPassword.passwordToken.assign(newPassword);
    return true;
}

void WorldWave4Systems::SetSecondPasswordLocked(bool locked, std::uint8_t errCode) noexcept
{
    entityState_.secondPassword.lastErrorCode = errCode;
    entityState_.secondPassword.locked = locked;
    if (locked)
    {
        entityState_.secondPassword.unlocked = false;
    }
}

void WorldWave4Systems::Step(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    StepTimedQuests(dtSeconds);
    if (guildWave4_.battle.active && guildWave4_.battle.remainingSec > 0.0f)
    {
        guildWave4_.battle.remainingSec = std::max(0.0f, guildWave4_.battle.remainingSec - dtSeconds);
    }
}
} // namespace synaptix::world
