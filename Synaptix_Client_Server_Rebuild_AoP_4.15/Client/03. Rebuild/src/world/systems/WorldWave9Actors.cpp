#include "world/WorldWave9Systems.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace synaptix::world
{
namespace
{
float Distance3D(const core::Vec3& a, const core::Vec3& b) noexcept
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::string FormatHexSlotLine(std::string_view label, const AvatarDebugEquipmentSlot& slot)
{
    char buf[160]{};
    std::snprintf(buf, sizeof(buf), "%.*s : %X, DT Index : %d", static_cast<int>(label.size()), label.data(),
                  slot.itemId, slot.dtIndex);
    return std::string(buf);
}

std::string_view TrimLeft(std::string_view s) noexcept
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
    {
        s.remove_prefix(1);
    }
    return s;
}

bool StartsWithCaseInsensitive(std::string_view haystack, std::string_view prefix) noexcept
{
    if (haystack.size() < prefix.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i)
    {
        const auto a = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(haystack[i])));
        const auto b = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(prefix[i])));
        if (a != b)
        {
            return false;
        }
    }
    return true;
}

bool EqualsCaseInsensitive(std::string_view a, std::string_view b) noexcept
{
    return a.size() == b.size() && StartsWithCaseInsensitive(a, b);
}
} // namespace

// ---------------------------------------------------------------------------
// 1. CAvatar 30.0u distance-gating auto-close (sub_407A90 .c:134964)
// ---------------------------------------------------------------------------
std::vector<AvatarGateWindowId> EvaluateAvatarInteractionGates(const core::Vec3& avatarPos, bool isShopBusy,
                                                               std::span<AvatarGateWindowState> windows)
{
    std::vector<AvatarGateWindowId> closed;
    for (AvatarGateWindowState& w : windows)
    {
        if (!w.open)
        {
            continue;
        }
        if (w.checkPlayerBusy && isShopBusy)
        {
            continue;
        }
        const bool outOfRange =
            w.targetSerial != 0u && Distance3D(avatarPos, w.targetPos) >= kAvatarInteractionMaxDistance;
        const bool invalidState = w.requiresLiveTarget && (!w.targetAlive || w.targetDeadOrCorpse);
        if (outOfRange || invalidState)
        {
            w.open = false;
            closed.push_back(w.windowId);
        }
    }
    return closed;
}

// ---------------------------------------------------------------------------
// 2. CAvatar command dispatcher 4864..4913 (sub_40A300 .c:136509)
// ---------------------------------------------------------------------------
AvatarCommandOutcome DispatchAvatarCommand(std::uint32_t commandId, std::uint32_t param0, std::uint32_t param1,
                                           bool currentCombatMode, std::uint32_t targetSerial) noexcept
{
    AvatarCommandOutcome out{};
    out.combatModeAfter = currentCombatMode;
    switch (commandId)
    {
    case 4864u:
        out.kind = AvatarCommandResultKind::AttackStart;
        out.param0 = targetSerial;
        break;
    case 4865u:
        out.kind = AvatarCommandResultKind::AttackStop;
        break;
    case 4866u:
        out.kind = AvatarCommandResultKind::ToggleCombatMode;
        out.combatModeAfter = !currentCombatMode;
        break;
    case 4880u:
        out.kind = AvatarCommandResultKind::OpenInviteDialog;
        out.param0 = targetSerial;
        break;
    case 4881u:
        out.kind = AvatarCommandResultKind::CloseInviteDialog;
        break;
    case 4882u:
        out.kind = AvatarCommandResultKind::InteractTarget;
        out.param0 = targetSerial;
        break;
    case 4883u:
        out.kind = AvatarCommandResultKind::CancelInteraction;
        break;
    case 4885u:
        out.kind = AvatarCommandResultKind::PickupGroundItem;
        out.param0 = param0;
        break;
    case 4886u:
        out.kind = AvatarCommandResultKind::OpenGuildManage;
        break;
    case 4887u:
        out.kind = AvatarCommandResultKind::LeaveGuild;
        break;
    case 4888u:
        out.kind = AvatarCommandResultKind::OpenTrunk;
        break;
    case 4896u:
        out.kind = AvatarCommandResultKind::InspectSkillOrForce;
        out.param0 = param0;
        out.param1 = param1;
        break;
    case 4897u:
        out.kind = AvatarCommandResultKind::InspectEquipLink;
        out.param0 = param0;
        break;
    case 4912u:
        out.kind = AvatarCommandResultKind::RequestRevival;
        break;
    case 4913u:
        out.kind = AvatarCommandResultKind::RequestTeleportOrReturn;
        out.param0 = param0;
        out.param1 = param1;
        break;
    default:
        break;
    }
    return out;
}

// ---------------------------------------------------------------------------
// 3. CAvatarDebugDump (sub_52D230 .c:301507)
// ---------------------------------------------------------------------------
std::vector<std::string> FormatAvatarDebugDump(const AvatarDebugSnapshot& snap)
{
    std::vector<std::string> lines;
    lines.reserve(11);
    lines.push_back("Name : " + snap.name);

    char boneBuf[64]{};
    std::snprintf(boneBuf, sizeof(boneBuf), "Bone ID : %X", snap.boneId);
    lines.emplace_back(boneBuf);

    struct NamedSlot
    {
        std::string_view label;
        const AvatarDebugEquipmentSlot& slot;
    };
    const std::array<NamedSlot, 7> slots{{
        {"Helmet ID", snap.helmet},
        {"Upper Part ID", snap.upper},
        {"Lower Part ID", snap.lower},
        {"Gloves ID", snap.gloves},
        {"Shoes ID", snap.shoes},
        {"Face ID", snap.face},
        {"Weapon ID", snap.weapon},
    }};
    for (const auto& entry : slots)
    {
        if (entry.slot.equipped)
        {
            lines.push_back(FormatHexSlotLine(entry.label, entry.slot));
        }
    }

    switch (snap.raceGenderCode)
    {
    case 0:
    case 1:
        lines.emplace_back("Race : Bellato");
        break;
    case 2:
    case 3:
        lines.emplace_back("Race : Cora");
        break;
    case 4:
        lines.emplace_back("Race : Accretia");
        break;
    default:
        break;
    }
    if (snap.raceGenderCode == 0 || snap.raceGenderCode == 2)
    {
        lines.emplace_back("Gender : Male");
    }
    else if (snap.raceGenderCode == 1 || snap.raceGenderCode == 3)
    {
        lines.emplace_back("Gender : Female");
    }
    return lines;
}

// ---------------------------------------------------------------------------
// 4. CAppliedSF stat modifier accumulate/revert (sub_446280 .c:169703)
// ---------------------------------------------------------------------------
void ApplySfStatModifier(ActorStatBlock& stats, std::uint8_t effectCode, float value, bool apply) noexcept
{
    const float signedVal = apply ? value : -value;
    const auto addInt = [&](std::int32_t& field) noexcept
    { field = static_cast<std::int32_t>(static_cast<double>(field) + static_cast<double>(signedVal)); };

    switch (effectCode)
    {
    case 2u:
        stats.maxHp += signedVal;
        break;
    case 3u:
        for (std::size_t i = 4; i < 7; ++i)
        {
            stats.skillRateMod[i] += signedVal;
        }
        break;
    case 4u:
        for (std::size_t i = 4; i < 7; ++i)
        {
            stats.elementalAtkMod[i] += signedVal;
        }
        break;
    case 6u:
        for (float& r : stats.elementalResist)
        {
            r += signedVal;
        }
        break;
    case 7u:
    case 21u:
        stats.moveSpeed += signedVal;
        break;
    case 8u:
        stats.stealthOpacityByte = static_cast<std::int8_t>(
            static_cast<double>(stats.stealthOpacityByte) + static_cast<double>(signedVal));
        break;
    case 12u:
        if (stats.allowCase12CapCheck)
        {
            stats.hpRegenOrShield += signedVal;
        }
        break;
    case 13u:
        stats.detectRank = static_cast<std::int8_t>(stats.detectRank + (apply ? 1 : -1));
        break;
    case 15u:
        stats.critOrAccuracy += signedVal;
        break;
    case 20u:
        addInt(stats.minAttack);
        break;
    case 24u:
        for (float& atk : stats.elementalAtkMod)
        {
            atk += signedVal;
        }
        break;
    case 25u:
        addInt(stats.maxSp);
        break;
    case 26u:
        addInt(stats.maxFp);
        break;
    case 33u:
        addInt(stats.defense);
        break;
    case 34u:
        addInt(stats.hitRate);
        break;
    case 35u:
        addInt(stats.avoidRate);
        break;
    case 36u:
        addInt(stats.blockRate);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// 5. CChatSystem GM/cheat prefixes %, !, # (sub_438CE0 .c:162233)
// ---------------------------------------------------------------------------
GmChatCommandResult ParseGmChatPrefixCommand(std::string_view rawInput, std::string_view selfName)
{
    GmChatCommandResult res{};
    if (rawInput.empty())
    {
        return res;
    }
    const char prefix = rawInput.front();
    const std::string_view body = rawInput.substr(1);

    if (prefix == '!')
    {
        res.handled = true;
        res.action = GmChatAction::GlobalNoticeShout;
        res.formattedMessage.assign(body);
        return res;
    }
    if (prefix == '#')
    {
        res.handled = true;
        res.action = GmChatAction::GmSelfShout;
        res.formattedMessage = "GM - " + std::string(selfName) + " : " + std::string(body);
        return res;
    }
    if (prefix != '%')
    {
        return res;
    }

    res.handled = true;
    res.formattedMessage.assign(body);
    if (StartsWithCaseInsensitive(body, "town"))
    {
        res.action = GmChatAction::TownRecall;
        res.numericArg = -1;
        return res;
    }
    if (StartsWithCaseInsensitive(body, "move"))
    {
        res.action = GmChatAction::TeleportTarget;
        res.argument.assign(TrimLeft(body.substr(4)));
        return res;
    }
    if (StartsWithCaseInsensitive(body, "removesfdelay"))
    {
        res.action = GmChatAction::RemoveSfDelay;
        res.argument.assign(TrimLeft(body.substr(13)));
        return res;
    }
    if (StartsWithCaseInsensitive(body, "remove"))
    {
        res.action = GmChatAction::RemoveBuffs;
        res.argument.assign(TrimLeft(body.substr(6)));
        return res;
    }
    if (StartsWithCaseInsensitive(body, "network"))
    {
        res.action = GmChatAction::ToggleNetworkMonitor;
        return res;
    }
    if (StartsWithCaseInsensitive(body, "moncall"))
    {
        res.action = GmChatAction::MonsterCall;
        const std::string_view arg = TrimLeft(body.substr(7));
        const std::string hexStr(arg.substr(0, std::min<std::size_t>(arg.size(), 6)));
        const unsigned long parsed = std::strtoul(hexStr.c_str(), nullptr, 16);
        res.argument = hexStr;
        res.monsterAnimId = (static_cast<std::uint32_t>(parsed >> 8) << 12) | 0xB0u;
        return res;
    }
    if (EqualsCaseInsensitive(body, "premium"))
    {
        res.action = GmChatAction::TogglePremium;
        return res;
    }
    if (StartsWithCaseInsensitive(body, "setfame"))
    {
        res.action = GmChatAction::SetFame;
        res.numericArg = std::atoi(std::string(TrimLeft(body.substr(7))).c_str());
        return res;
    }
    if (StartsWithCaseInsensitive(body, "setconum"))
    {
        res.action = GmChatAction::SetCoNum;
        res.numericArg = std::atoi(std::string(TrimLeft(body.substr(8))).c_str());
        return res;
    }
    if (EqualsCaseInsensitive(body, "pvpwin"))
    {
        res.action = GmChatAction::TogglePvpWin;
        return res;
    }
    if (EqualsCaseInsensitive(body, "couponopen"))
    {
        res.action = GmChatAction::CouponOpen;
        return res;
    }
    if (EqualsCaseInsensitive(body, "couponclose"))
    {
        res.action = GmChatAction::CouponClose;
        return res;
    }
    if (EqualsCaseInsensitive(body, "mixing"))
    {
        res.action = GmChatAction::OpenMixing;
        return res;
    }

    res.action = GmChatAction::InspectEntity;
    if (body.size() >= 3 && body[0] >= '0' && body[0] <= '9' && body[1] == ':')
    {
        res.actorKind = static_cast<std::uint8_t>(body[0] - '0');
        res.actorSerial = static_cast<std::uint32_t>(std::strtoul(std::string(body.substr(2)).c_str(), nullptr, 10));
    }
    else
    {
        res.argument.assign(body);
    }
    return res;
}

// ---------------------------------------------------------------------------
// 6. CCharacterMgr 0..11 factory (sub_511C80) & CNpc filtering (sub_4602E0)
// ---------------------------------------------------------------------------
namespace
{
EntityKind ToStoreKind(NativeActorType type) noexcept
{
    switch (type)
    {
    case NativeActorType::Player:
    case NativeActorType::DummyPlayer:
        return EntityKind::Player;
    case NativeActorType::Monster:
        return EntityKind::Monster;
    case NativeActorType::Npc:
        return EntityKind::Npc;
    case NativeActorType::Animus:
        return EntityKind::Animus;
    case NativeActorType::GuardTower:
        return EntityKind::GuardTower;
    case NativeActorType::Trap:
        return EntityKind::Trap;
    default:
        return EntityKind::ItemBox;
    }
}
} // namespace

bool CharacterMgrRegistry::SpawnOrGetActor(NativeActorType type, std::uint32_t serial, EntityStore& store,
                                           const core::Vec3& position)
{
    const auto rawType = static_cast<std::uint8_t>(type);
    if (rawType >= static_cast<std::uint8_t>(NativeActorType::Count) || serial == 0u)
    {
        return false;
    }
    if (FindActor(type, serial) != nullptr)
    {
        return true;
    }

    SpawnDesc desc{};
    desc.kind = ToStoreKind(type);
    desc.netIndex = static_cast<std::uint16_t>(actors_.size() + 1u);
    desc.netSerial = serial;
    desc.position = position;
    desc.flags = EntityFlag::Alive;
    desc.raceCode = (type == NativeActorType::HolyStoneKeeper) ? keeperRaceTag_ : 0u;

    ManagedActorEntry entry{};
    entry.actorType = type;
    entry.serial = serial;
    entry.raceTag = desc.raceCode;
    entry.storeEntity = store.Spawn(desc);
    actors_.push_back(entry);
    return true;
}

const ManagedActorEntry* CharacterMgrRegistry::FindActor(NativeActorType type, std::uint32_t serial) const noexcept
{
    for (const ManagedActorEntry& e : actors_)
    {
        if (e.actorType == type && e.serial == serial)
        {
            return &e;
        }
    }
    return nullptr;
}

NpcInitResult InitializeNpcCatalog(const NpcInitDescriptor& desc, std::uint8_t localRaceCode,
                                   bool restrictEventSubRace, bool allowSpecialOverride)
{
    NpcInitResult out{};
    out.displayName = desc.rawName.empty() ? "Unknown NPC" : desc.rawName;
    out.scale = desc.scale;
    out.radius = desc.radius;
    out.filteredItems = desc.baseItems;

    for (const NpcShopCatalogItem& item : desc.eventItems)
    {
        // sub_4602E0 (.c:183592): drops event group 0xD items with sub-race flags 8/9 when local race != 3
        const bool suppressByEventRule =
            restrictEventSubRace && !allowSpecialOverride && (item.itemKind == 0xDu) && (localRaceCode != 3u) &&
            (item.raceMask == 8u || item.raceMask == 9u);
        if (!suppressByEventRule)
        {
            out.filteredItems.push_back(item);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// 7. CGP_MainGame portal MoveToPortal_Request & ArrivedMap (sub_42AB20/42B1E0)
// ---------------------------------------------------------------------------
bool PortalTransitionState::RequestMoveToPortal(std::uint32_t portalIndex, std::uint32_t destMapId,
                                                const PortalRequestPreconditions& cond) noexcept
{
    errorStringId = 0u;
    if (phase != PortalPhase::Idle && currentMapId != 0u && exitMapId != 0u)
    {
        errorStringId = 0x859u;
        return false;
    }
    if (cond.uiBlocking || cond.alreadyTransitioning)
    {
        return false;
    }
    if (cond.isDead)
    {
        errorStringId = 0x11Eu;
        return false;
    }
    if (!cond.canMove)
    {
        errorStringId = 0x11Fu;
        return false;
    }
    if (cond.hasDisqualifyingBuff)
    {
        errorStringId = 0x120u;
        return false;
    }
    if (cond.isChipWarMap15Entry && !cond.chipWarEntryEligible)
    {
        errorStringId = 0x6E9u;
        return false;
    }
    if (!cond.hasRequiredPortalTicket)
    {
        errorStringId = 0x6EBu;
        return false;
    }

    targetPortalIndex = portalIndex;
    enterMapId = currentMapId;
    exitMapId = destMapId;
    phase = PortalPhase::Requested;
    return true;
}

void PortalTransitionState::CompleteMapLoad() noexcept
{
    if (phase == PortalPhase::Requested)
    {
        phase = PortalPhase::Loading;
    }
}

void PortalTransitionState::HandleArrivedMap(EntityStore& store)
{
    if (currentMapId != exitMapId)
    {
        clearedEntityCount = static_cast<std::uint32_t>(store.Count());
        store.Clear();
    }
    else
    {
        clearedEntityCount = 0u;
    }
    currentMapId = exitMapId;
    phase = PortalPhase::Arrived;
    ++arrivedMapCount;
    phase = PortalPhase::Idle;
}
} // namespace synaptix::world
