#include "world/EndgameSystems.h"

#include <algorithm>

namespace synaptix::world
{
bool EndgameSystems::InviteOrAddPartyMember(const PartyMemberState& member)
{
    if (member.serial == 0)
    {
        return false;
    }
    for (PartyMemberState& m : party_)
    {
        if (m.serial == member.serial)
        {
            m = member;
            return true;
        }
    }
    if (party_.size() >= kMaxPartyMembers)
    {
        return false;
    }
    PartyMemberState inserted = member;
    if (party_.empty())
    {
        inserted.leader = true;
    }
    party_.push_back(std::move(inserted));
    return true;
}

bool EndgameSystems::RemovePartyMember(std::uint32_t serial)
{
    const auto it = std::find_if(party_.begin(), party_.end(),
                                 [serial](const PartyMemberState& m) { return m.serial == serial; });
    if (it == party_.end())
    {
        return false;
    }
    const bool wasLeader = it->leader;
    party_.erase(it);
    if (wasLeader && !party_.empty())
    {
        party_.front().leader = true;
    }
    return true;
}

bool EndgameSystems::SetPartyLeader(std::uint32_t serial)
{
    bool found = false;
    for (PartyMemberState& m : party_)
    {
        if (m.serial == serial)
        {
            found = true;
            m.leader = true;
        }
        else
        {
            m.leader = false;
        }
    }
    return found;
}

bool EndgameSystems::KickPartyMember(std::uint32_t serial)
{
    return RemovePartyMember(serial);
}

void EndgameSystems::DisbandParty() noexcept
{
    party_.clear();
    partyApplicants_.clear();
    pendingPartyInvite_ = {};
    partyLocked_ = false;
    lastPartyError_ = 0;
}

void EndgameSystems::ApplyPartyDownload(PartyLootRule lootRule, bool locked, std::uint32_t leaderSerial,
                                          std::vector<PartyMemberState> members)
{
    partyLootRule_ = lootRule;
    partyLocked_ = locked;
    party_ = std::move(members);
    if (party_.size() > kMaxPartyMembers)
    {
        party_.resize(kMaxPartyMembers);
    }
    if (leaderSerial != 0)
    {
        (void)SetPartyLeader(leaderSerial);
    }
    else if (!party_.empty())
    {
        bool hasLeader = false;
        for (const PartyMemberState& m : party_)
        {
            if (m.leader)
            {
                hasLeader = true;
                break;
            }
        }
        if (!hasLeader)
        {
            party_.front().leader = true;
        }
    }
}

bool EndgameSystems::UpdatePartyMemberVitals(std::uint32_t serial, float hpRatio, float fpRatio, float spRatio) noexcept
{
    for (PartyMemberState& m : party_)
    {
        if (m.serial == serial)
        {
            m.hpRatio = std::clamp(hpRatio, 0.0f, 1.0f);
            m.fpRatio = std::clamp(fpRatio, 0.0f, 1.0f);
            m.spRatio = std::clamp(spRatio, 0.0f, 1.0f);
            return true;
        }
    }
    return false;
}

bool EndgameSystems::UpdatePartyMemberBuff(std::uint32_t serial, std::uint16_t buffCode, bool isAdd)
{
    for (PartyMemberState& m : party_)
    {
        if (m.serial == serial)
        {
            auto it = std::find(m.activeBuffs.begin(), m.activeBuffs.end(), buffCode);
            if (isAdd)
            {
                if (it == m.activeBuffs.end())
                {
                    m.activeBuffs.push_back(buffCode);
                }
            }
            else if (it != m.activeBuffs.end())
            {
                m.activeBuffs.erase(it);
            }
            return true;
        }
    }
    return false;
}

void EndgameSystems::RecordPartyApplicant(std::uint16_t applicantIndex, std::uint32_t applicantSerial,
                                          std::string_view applicantName)
{
    if (applicantSerial == 0)
    {
        return;
    }
    for (PendingPartyInvite& app : partyApplicants_)
    {
        if (app.inviterSerial == applicantSerial)
        {
            app.inviterIndex = applicantIndex;
            app.inviterName.assign(applicantName);
            return;
        }
    }
    partyApplicants_.push_back(
        PendingPartyInvite{true, applicantIndex, applicantSerial, std::string(applicantName)});
}

bool EndgameSystems::AcceptOrRejectPartyApplicant(std::uint32_t applicantSerial, bool accept)
{
    const auto it = std::find_if(partyApplicants_.begin(), partyApplicants_.end(),
                                 [applicantSerial](const PendingPartyInvite& a)
                                 { return a.inviterSerial == applicantSerial; });
    if (it == partyApplicants_.end())
    {
        return false;
    }
    const PendingPartyInvite app = *it;
    partyApplicants_.erase(it);
    if (!accept)
    {
        return true;
    }
    return InviteOrAddPartyMember(PartyMemberState{app.inviterSerial, app.inviterName});
}

void EndgameSystems::ApplyPartyMemberEvent(const net::PartyMemberEvent& ev)
{
    for (PartyMemberState& m : party_)
    {
        if (m.serial == ev.serial)
        {
            m.hpRatio = std::clamp(ev.hpRatio, 0.0f, 1.0f);
            m.fpRatio = std::clamp(ev.fpRatio, 0.0f, 1.0f);
            m.spRatio = std::clamp(ev.spRatio, 0.0f, 1.0f);
            m.level = ev.level;
            m.mapIndex = ev.mapIndex;
            m.x = ev.x;
            m.z = ev.z;
            return;
        }
    }
    if (ev.serial != 0u && party_.size() < kMaxPartyMembers)
    {
        PartyMemberState added{};
        added.serial = ev.serial;
        added.name = "ALLY #" + std::to_string(ev.serial);
        added.hpRatio = std::clamp(ev.hpRatio, 0.0f, 1.0f);
        added.fpRatio = std::clamp(ev.fpRatio, 0.0f, 1.0f);
        added.spRatio = std::clamp(ev.spRatio, 0.0f, 1.0f);
        added.level = ev.level;
        added.mapIndex = ev.mapIndex;
        added.x = ev.x;
        added.z = ev.z;
        party_.push_back(std::move(added));
    }
}

void EndgameSystems::ApplyPartyExtendedEvent(const net::PartyExtendedEvent& ev)
{
    using Action = net::PartyExtendedEvent::Action;
    switch (ev.action)
    {
    case Action::InviteQuestion:
    case Action::RemoteInviteQuestion:
        RecordPendingPartyInvite(ev.netIndex, ev.serial, ev.name);
        break;
    case Action::ApplyQuestion:
        RecordPartyApplicant(ev.netIndex, ev.serial, ev.name);
        break;
    case Action::JoinerList:
    {
        std::vector<PartyMemberState> members;
        members.reserve(ev.members.size());
        for (const net::PartyMemberListEntry& entry : ev.members)
        {
            PartyMemberState m;
            m.serial = entry.serial;
            m.name = entry.name;
            m.online = true;
            members.push_back(std::move(m));
        }
        const auto rule = (ev.lootMode <= 2u) ? static_cast<PartyLootRule>(ev.lootMode) : PartyLootRule::RoundRobin;
        ApplyPartyDownload(rule, ev.flag, ev.serial, std::move(members));
        break;
    }
    case Action::MemberJoin:
    {
        PartyMemberState added;
        added.serial = ev.serial;
        added.name = ev.name;
        added.online = true;
        (void)InviteOrAddPartyMember(added);
        break;
    }
    case Action::MemberLeave:
        (void)RemovePartyMember(ev.serial);
        break;
    case Action::MemberKick:
        (void)KickPartyMember(ev.serial);
        break;
    case Action::Disband:
        DisbandParty();
        break;
    case Action::LeaderTransfer:
        (void)SetPartyLeader(ev.serial);
        break;
    case Action::LockResult:
        if (ev.code == 0u)
        {
            SetPartyLocked(ev.flag);
        }
        else
        {
            SetPartyError(ev.code);
        }
        break;
    case Action::MemberStatusSync:
        (void)UpdatePartyMemberVitals(ev.serial, ev.hpRatio, ev.fpRatio, ev.spRatio);
        for (PartyMemberState& m : party_)
        {
            if (m.serial == ev.serial)
            {
                m.level = ev.level;
                m.mapIndex = ev.mapCode;
                m.x = ev.posX;
                m.z = ev.posZ;
                m.activeBuffs.clear();
                for (const net::PartyMemberBuffEntry& b : ev.buffs)
                {
                    m.activeBuffs.push_back(b.effectCode);
                }
                break;
            }
        }
        break;
    case Action::MemberHp:
        for (PartyMemberState& m : party_)
        {
            if (m.serial == ev.serial)
            {
                m.hpRatio = std::clamp(ev.hpRatio, 0.0f, 1.0f);
                break;
            }
        }
        break;
    case Action::MemberFp:
        for (PartyMemberState& m : party_)
        {
            if (m.serial == ev.serial)
            {
                m.fpRatio = std::clamp(ev.fpRatio, 0.0f, 1.0f);
                break;
            }
        }
        break;
    case Action::MemberSp:
        for (PartyMemberState& m : party_)
        {
            if (m.serial == ev.serial)
            {
                m.spRatio = std::clamp(ev.spRatio, 0.0f, 1.0f);
                break;
            }
        }
        break;
    case Action::MemberLevel:
        for (PartyMemberState& m : party_)
        {
            if (m.serial == ev.serial)
            {
                m.level = ev.level;
                break;
            }
        }
        break;
    case Action::MemberPosition:
        for (PartyMemberState& m : party_)
        {
            if (m.serial == ev.serial)
            {
                m.mapIndex = ev.mapCode;
                m.x = ev.posX;
                m.z = ev.posZ;
                break;
            }
        }
        break;
    case Action::MemberBuff:
        for (const net::PartyMemberBuffEntry& b : ev.buffs)
        {
            (void)UpdatePartyMemberBuff(ev.serial, b.effectCode, ev.flag);
        }
        break;
    case Action::LootShareUpdated:
        if (ev.code == 0u && ev.lootMode <= 2u)
        {
            SetPartyLootRule(static_cast<PartyLootRule>(ev.lootMode));
        }
        else if (ev.code != 0u)
        {
            SetPartyError(ev.code);
        }
        break;
    case Action::RemoteInviteResult:
    case Action::Notice:
        if (ev.code != 0u)
        {
            SetPartyError(ev.code);
        }
        break;
    case Action::MemberMaxStatStub:
    case Action::ExpNotify:
    case Action::MemberLootItem:
        break;
    }
}

void EndgameSystems::RecordPendingPartyInvite(std::uint16_t inviterIndex, std::uint32_t inviterSerial,
                                              std::string_view inviterName)
{
    pendingPartyInvite_.pending = true;
    pendingPartyInvite_.inviterIndex = inviterIndex;
    pendingPartyInvite_.inviterSerial = inviterSerial;
    pendingPartyInvite_.inviterName.assign(inviterName);
}

bool EndgameSystems::CreateOrJoinGuild(std::string_view name, std::uint8_t grade, std::uint32_t emblem)
{
    if (name.empty() || name.size() > 16)
    {
        return false;
    }
    guild_.inGuild = true;
    guild_.name.assign(name);
    guild_.grade = std::max<std::uint8_t>(1, grade);
    guild_.emblemCode = emblem;
    return true;
}

void EndgameSystems::StartGuildWar(std::string_view opponentGuild)
{
    if (guild_.inGuild)
    {
        guild_.gvgOpponent.assign(opponentGuild);
    }
}

void EndgameSystems::ApplyGuildEvent(const net::GuildStateEvent& ev)
{
    (void)CreateOrJoinGuild(ev.guildName, ev.grade, ev.emblemCode);
}

void EndgameSystems::ApplyGuildDownload(std::uint32_t guildSerial, std::string_view name, std::uint8_t grade,
                                          std::uint32_t emblemCode, std::uint64_t guildDalant,
                                          std::uint64_t guildGold, std::uint32_t guildPoints,
                                          std::vector<GuildMemberEntry> members)
{
    guild_.inGuild = (guildSerial != 0 && !name.empty());
    guild_.guildSerial = guildSerial;
    guild_.name.assign(name);
    guild_.grade = std::max<std::uint8_t>(1u, grade);
    guild_.emblemCode = emblemCode;
    guild_.guildDalant = guildDalant;
    guild_.guildGold = guildGold;
    guild_.guildPoints = guildPoints;
    guild_.members = std::move(members);
}

bool EndgameSystems::SetGuildMemberRank(std::uint32_t memberSerial, std::uint8_t newRank)
{
    if (memberSerial == 0)
    {
        return false;
    }
    for (GuildMemberEntry& m : guild_.members)
    {
        if (m.serial == memberSerial)
        {
            m.rank = newRank;
            return true;
        }
    }
    return false;
}

bool EndgameSystems::SetGuildMemberOnline(std::uint32_t memberSerial, bool online, std::uint8_t level,
                                          std::uint32_t pvpPoints)
{
    if (memberSerial == 0)
    {
        return false;
    }
    for (GuildMemberEntry& m : guild_.members)
    {
        if (m.serial == memberSerial)
        {
            m.online = online;
            if (level > 0)
            {
                m.level = level;
            }
            if (pvpPoints > 0)
            {
                m.pvpPoints = pvpPoints;
            }
            return true;
        }
    }
    return false;
}

void EndgameSystems::SetGuildMoney(std::uint64_t dalant, std::uint64_t gold) noexcept
{
    guild_.guildDalant = dalant;
    guild_.guildGold = gold;
}

void EndgameSystems::SetGuildGrade(std::uint8_t grade) noexcept
{
    guild_.grade = std::max<std::uint8_t>(1u, grade);
}

void EndgameSystems::SetGuildAlliances(std::vector<GuildAllianceEntry> alliances)
{
    guild_.alliances = std::move(alliances);
}

void EndgameSystems::SetGuildBattleOpponents(std::vector<std::string> opponents)
{
    guild_.battleOpponents = std::move(opponents);
}

void EndgameSystems::SetPatriarch(std::string_view archonName, std::uint8_t taxPercent)
{
    patriarch_.archonName.assign(archonName);
    SetPatriarchTaxRate(taxPercent);
}

void EndgameSystems::SetPatriarchTaxRate(std::uint8_t taxPercent) noexcept
{
    patriarch_.taxRatePercent = std::min<std::uint8_t>(taxPercent, static_cast<std::uint8_t>(30u));
}

bool EndgameSystems::CastPatriarchVote(std::uint32_t candidateSerial)
{
    if (candidateSerial == 0 || patriarch_.votedCandidateSerial != 0)
    {
        return false;
    }
    patriarch_.votedCandidateSerial = candidateSerial;
    return true;
}

bool EndgameSystems::CastPatriarchVoteByName(std::string_view candidateName)
{
    if (candidateName.empty() || patriarch_.votedCandidateSerial != 0)
    {
        return false;
    }
    for (const PatriarchCandidateState& c : patriarch_.candidates)
    {
        if (c.name == candidateName)
        {
            patriarch_.votedCandidateSerial = (c.serial != 0) ? c.serial : 1u;
            return true;
        }
    }
    patriarch_.votedCandidateSerial = 1u;
    return true;
}

void EndgameSystems::ApplyPatriarchEvent(const net::PatriarchEvent& ev)
{
    using Action = net::PatriarchEvent::Action;
    switch (ev.action)
    {
    case Action::CandidateList:
        patriarch_.candidates.clear();
        patriarch_.candidates.reserve(ev.candidates.size());
        for (const net::PatriarchCandidateEntry& c : ev.candidates)
        {
            patriarch_.candidates.push_back(
                PatriarchCandidateState{c.classRank, c.score, c.serial, c.name, c.guildName});
        }
        patriarch_.lastErrorCode = 0;
        break;
    case Action::RankList:
        patriarch_.ranks.clear();
        patriarch_.ranks.reserve(ev.ranks.size());
        for (const net::PatriarchRankEntry& r : ev.ranks)
        {
            patriarch_.ranks.push_back(PatriarchRankState{r.rank, r.name, r.guildName, r.votesOrSerial});
        }
        patriarch_.lastErrorCode = 0;
        break;
    case Action::VoteBoard:
        patriarch_.pollActive = true;
        patriarch_.ranks.clear();
        patriarch_.ranks.reserve(ev.voteEntries.size());
        for (const net::PatriarchVoteEntry& v : ev.voteEntries)
        {
            patriarch_.ranks.push_back(PatriarchRankState{v.rank, v.name, {}, v.percent});
        }
        break;
    case Action::Winners:
        patriarch_.winners = ev.winners;
        patriarch_.pollActive = false;
        if (!ev.winners.empty() && !ev.winners[0].empty())
        {
            patriarch_.archonName = ev.winners[0];
        }
        patriarch_.lastErrorCode = 0;
        break;
    case Action::DismissInform:
        patriarch_.lastErrorCode = ev.errCode;
        if (ev.errCode == 0 && !ev.name.empty())
        {
            if (patriarch_.archonName == ev.name)
            {
                patriarch_.archonName.clear();
            }
            for (std::string& w : patriarch_.winners)
            {
                if (w == ev.name)
                {
                    w.clear();
                }
            }
        }
        break;
    case Action::TaxRate:
    case Action::TaxResult:
        if (ev.errCode == 0)
        {
            SetPatriarchTaxRate(ev.taxRate);
            patriarch_.lastErrorCode = 0;
        }
        else
        {
            patriarch_.lastErrorCode = ev.errCode;
        }
        break;
    case Action::PunishInform:
    case Action::History:
        patriarch_.lastErrorCode = ev.errCode;
        break;
    case Action::Error:
        patriarch_.lastErrorCode = ev.errCode;
        break;
    }
}

void EndgameSystems::ApplyVoteEvent(const net::VoteEvent& ev)
{
    using Action = net::VoteEvent::Action;
    switch (ev.action)
    {
    case Action::Broadcast:
    case Action::BroadcastExt:
        patriarch_.pollActive = true;
        patriarch_.activeVoteSerial = ev.senderSerial;
        patriarch_.activeVoteMessage = ev.message;
        patriarch_.activeVoteYes = ev.yesVotes;
        patriarch_.activeVoteNo = ev.noVotes;
        patriarch_.lastErrorCode = 0;
        break;
    case Action::CandidateTick:
        if (patriarch_.activeVoteSerial == 0 || patriarch_.activeVoteSerial == ev.senderSerial)
        {
            patriarch_.activeVoteYes = ev.yesVotes;
            patriarch_.activeVoteNo = ev.noVotes;
        }
        break;
    case Action::CastResult:
        patriarch_.lastErrorCode = ev.errCode;
        if (patriarch_.activeVoteSerial == 0 || patriarch_.activeVoteSerial == ev.senderSerial)
        {
            patriarch_.activeVoteYes = ev.yesVotes;
            patriarch_.activeVoteNo = ev.noVotes;
        }
        break;
    case Action::VoteEnd:
        if (patriarch_.activeVoteSerial == 0 || patriarch_.activeVoteSerial == ev.senderSerial)
        {
            patriarch_.activeVoteYes = ev.yesVotes;
            patriarch_.activeVoteNo = ev.noVotes;
        }
        patriarch_.pollActive = false;
        break;
    case Action::ChatResult:
        patriarch_.lastErrorCode = ev.errCode;
        break;
    }
}

bool EndgameSystems::AddFriend(std::string_view name)
{
    if (name.empty() || friends_.size() >= kMaxFriends ||
        std::find(friends_.begin(), friends_.end(), name) != friends_.end())
    {
        return false;
    }
    friends_.emplace_back(name);
    (void)AddOrUpdateBuddy(BuddyEntry{0u, std::string(name), false, 0xFFu, 0xFFu});
    return true;
}

bool EndgameSystems::RemoveFriend(std::string_view name)
{
    const auto it = std::find(friends_.begin(), friends_.end(), name);
    if (it == friends_.end())
    {
        return false;
    }
    friends_.erase(it);
    (void)RemoveBuddyByName(name);
    return true;
}

bool EndgameSystems::AddOrUpdateBuddy(const BuddyEntry& buddy)
{
    if (buddy.name.empty() && buddy.serial == 0)
    {
        return false;
    }
    for (BuddyEntry& existing : buddies_)
    {
        if ((buddy.serial != 0 && existing.serial == buddy.serial) ||
            (!buddy.name.empty() && existing.name == buddy.name))
        {
            existing = buddy;
            return true;
        }
    }
    if (buddies_.size() >= kMaxFriends)
    {
        return false;
    }
    buddies_.push_back(buddy);
    if (!buddy.name.empty() && std::find(friends_.begin(), friends_.end(), buddy.name) == friends_.end())
    {
        friends_.push_back(buddy.name);
    }
    return true;
}

bool EndgameSystems::SetBuddyOnline(std::uint32_t serial, bool online, std::uint8_t mapIndex, std::uint8_t zoneIndex)
{
    if (serial == 0)
    {
        return false;
    }
    for (BuddyEntry& b : buddies_)
    {
        if (b.serial == serial)
        {
            b.online = online;
            b.mapIndex = online ? mapIndex : static_cast<std::uint8_t>(0xFFu);
            b.zoneIndex = online ? zoneIndex : static_cast<std::uint8_t>(0xFFu);
            return true;
        }
    }
    return false;
}

bool EndgameSystems::SetBuddyMap(std::uint32_t serial, std::uint8_t mapIndex, std::uint8_t zoneIndex)
{
    if (serial == 0)
    {
        return false;
    }
    for (BuddyEntry& b : buddies_)
    {
        if (b.serial == serial)
        {
            b.online = true;
            b.mapIndex = mapIndex;
            b.zoneIndex = zoneIndex;
            return true;
        }
    }
    return false;
}

bool EndgameSystems::RemoveBuddyBySerial(std::uint32_t serial)
{
    const auto it = std::find_if(buddies_.begin(), buddies_.end(),
                                 [serial](const BuddyEntry& b) { return b.serial == serial; });
    if (it == buddies_.end())
    {
        return false;
    }
    const std::string removedName = it->name;
    buddies_.erase(it);
    if (!removedName.empty())
    {
        friends_.erase(std::remove(friends_.begin(), friends_.end(), removedName), friends_.end());
    }
    return true;
}

bool EndgameSystems::RemoveBuddyByName(std::string_view name)
{
    const auto it = std::find_if(buddies_.begin(), buddies_.end(),
                                 [name](const BuddyEntry& b) { return b.name == name; });
    if (it == buddies_.end())
    {
        return false;
    }
    buddies_.erase(it);
    friends_.erase(std::remove(friends_.begin(), friends_.end(), name), friends_.end());
    return true;
}

const BuddyEntry* EndgameSystems::FindBuddy(std::uint32_t serial) const noexcept
{
    for (const BuddyEntry& b : buddies_)
    {
        if (b.serial == serial)
        {
            return &b;
        }
    }
    return nullptr;
}

const BuddyEntry* EndgameSystems::FindBuddyByName(std::string_view name) const noexcept
{
    for (const BuddyEntry& b : buddies_)
    {
        if (b.name == name)
        {
            return &b;
        }
    }
    return nullptr;
}

std::size_t EndgameSystems::OnlineBuddyCount() const noexcept
{
    std::size_t count = 0;
    for (const BuddyEntry& b : buddies_)
    {
        if (b.online)
        {
            ++count;
        }
    }
    return count;
}

void EndgameSystems::RecordPendingBuddyRequest(std::uint16_t requesterIndex, std::uint32_t requesterSerial,
                                               std::string_view requesterName)
{
    pendingBuddyRequest_.pending = true;
    pendingBuddyRequest_.requesterIndex = requesterIndex;
    pendingBuddyRequest_.requesterSerial = requesterSerial;
    pendingBuddyRequest_.requesterName.assign(requesterName);
}

void EndgameSystems::ReceiveMail(MailMessage msg)
{
    if (msg.mailId == 0)
    {
        msg.mailId = nextMailId_++;
    }
    else if (msg.mailId >= nextMailId_)
    {
        nextMailId_ = msg.mailId + 1;
    }
    if (msg.attachedDalant > 0 || msg.attachTableCode != 0xFFu)
    {
        msg.hasAttachment = true;
    }
    for (MailMessage& existing : inbox_)
    {
        if (existing.mailId == msg.mailId)
        {
            existing = std::move(msg);
            return;
        }
    }
    inbox_.push_back(std::move(msg));
}

std::uint32_t EndgameSystems::QueueOutboxMail(std::string_view recipient, std::string_view subject,
                                              std::string_view body, std::uint64_t attachedDalant,
                                              std::uint8_t attachTableCode, std::uint16_t attachItemIndex,
                                              std::uint32_t attachQuantityOrDur)
{
    if (recipient.empty() || subject.empty())
    {
        return 0;
    }
    MailMessage out{};
    out.mailId = nextMailId_++;
    out.recipient.assign(recipient);
    out.subject.assign(subject);
    out.body.assign(body);
    out.attachedDalant = attachedDalant;
    out.hasAttachment = (attachedDalant > 0 || attachTableCode != 0xFFu);
    out.attachTableCode = attachTableCode;
    out.attachItemIndex = attachItemIndex;
    out.attachQuantityOrDur = attachQuantityOrDur;
    out.read = true;
    outbox_.push_back(out);
    return out.mailId;
}

bool EndgameSystems::ConfirmSentMail(std::uint32_t mailId, bool success)
{
    const auto it = std::find_if(outbox_.begin(), outbox_.end(),
                                 [mailId](const MailMessage& m) { return m.mailId == mailId; });
    if (it == outbox_.end())
    {
        return false;
    }
    if (!success)
    {
        outbox_.erase(it);
    }
    return true;
}

bool EndgameSystems::MarkMailRead(std::uint32_t mailId, std::string_view bodyOverride)
{
    for (MailMessage& m : inbox_)
    {
        if (m.mailId == mailId)
        {
            m.read = true;
            if (!bodyOverride.empty())
            {
                m.body.assign(bodyOverride);
            }
            return true;
        }
    }
    return false;
}

bool EndgameSystems::ClaimMailAttachment(std::uint32_t mailId, RpgSystems* rpg)
{
    for (MailMessage& m : inbox_)
    {
        if (m.mailId == mailId)
        {
            if (m.attachmentClaimed || !m.hasAttachment)
            {
                return false;
            }
            if (rpg != nullptr)
            {
                if (m.attachTableCode != 0xFFu && m.attachItemIndex != 0xFFFFu)
                {
                    RpgItem item{};
                    item.tableCode = m.attachTableCode;
                    item.itemIndex = m.attachItemIndex;
                    item.quantity = std::max<std::uint32_t>(1u, m.attachQuantityOrDur);
                    item.durability = m.attachQuantityOrDur;
                    item.upgradeBits = m.attachUpgradeBits;
                    if (!rpg->AddItemToBag(item))
                    {
                        return false;
                    }
                }
                if (m.attachedDalant > 0)
                {
                    rpg->SetBalances(rpg->Dalant() + m.attachedDalant, rpg->Gold());
                }
            }
            m.attachedDalant = 0;
            m.attachmentClaimed = true;
            m.read = true;
            return true;
        }
    }
    return false;
}

bool EndgameSystems::DeleteMail(std::uint32_t mailId)
{
    const auto it = std::find_if(inbox_.begin(), inbox_.end(),
                                 [mailId](const MailMessage& m) { return m.mailId == mailId; });
    if (it == inbox_.end())
    {
        return false;
    }
    inbox_.erase(it);
    return true;
}

std::size_t EndgameSystems::UnreadMailCount() const noexcept
{
    std::size_t count = 0;
    for (const MailMessage& m : inbox_)
    {
        if (!m.read)
        {
            ++count;
        }
    }
    return count;
}
} // namespace synaptix::world
