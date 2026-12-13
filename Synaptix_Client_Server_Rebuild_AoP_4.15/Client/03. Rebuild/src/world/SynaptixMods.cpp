#include "world/SynaptixMods.h"

#include <algorithm>
#include <format>

namespace synaptix::world
{
SynaptixMods::SynaptixMods() = default;

void SynaptixMods::ApplyControlPlaneFrame(const net::ControlPlaneFrame& frame)
{
    switch (frame.opcode)
    {
    case Opcode::CreditsReply:
        if (const auto res = net::DecodeCreditsReply(frame.body); res)
        {
            credits_ = res.Value();
        }
        break;
    case Opcode::MapCountReply:
        if (const auto res = net::DecodeMapCountReply(frame.body); res)
        {
            mapCount_ = res.Value();
        }
        break;
    case Opcode::AnimusRankReply:
        if (const auto res = net::DecodeAnimusRankReply(frame.body); res)
        {
            animusRanks_ = res.Value();
        }
        break;
    case Opcode::ClientConfigReply:
        if (const auto res = net::DecodeClientConfigReply(frame.body); res)
        {
            for (const net::ClientModToggle& t : res.Value())
            {
                modToggles_[t.name] = t.enabled;
            }
        }
        break;
    case Opcode::HideLootNameReply:
        if (const auto res = net::DecodeNullTerminatedReply(frame.body, 64); res)
        {
            hideLootNames_ = !res.Value().empty();
            hideLootReplacement_ = res.Value();
        }
        break;
    case Opcode::DiscordRpcReply:
        if (const auto res = net::DecodeNullTerminatedReply(frame.body, 64); res)
        {
            discord_.appId = res.Value();
        }
        break;
    case Opcode::CameraConfigReply:
        if (const auto res = net::DecodeCameraConfigReply(frame.body); res)
        {
            cameraMaxDistance_ = std::max(100.0f, res.Value());
        }
        break;
    case Opcode::MaxStackConfigReply:
        if (const auto res = net::DecodeMaxStackConfigReply(frame.body); res)
        {
            maxStackSize_ = std::max<std::uint8_t>(1, res.Value());
        }
        break;
    case Opcode::UIConfigReply:
        if (const auto res = net::DecodeUIConfigReply(frame.body); res)
        {
            lobbyTexts_ = res.Value().text;
        }
        break;
    default:
        break;
    }
}

bool SynaptixMods::IsModEnabled(std::string_view modName, bool defaultValue) const
{
    const auto it = modToggles_.find(std::string(modName));
    return (it != modToggles_.end()) ? it->second : defaultValue;
}

void SynaptixMods::ApplyMountState(const net::MountStateEvent& ev, std::uint32_t localSerial)
{
    ActiveMountInfo info;
    info.characterSerial = ev.characterSerial;
    info.equipped = ev.equipped;
    info.tableCode = ev.tableCode;
    info.itemIndex = ev.itemIndex;
    info.durability = ev.durability;
    info.upgrade = ev.upgrade;
    info.speedMultiplier = ev.equipped ? 1.35f : 1.0f;
    mountsBySerial_[ev.characterSerial] = info;
    if (localSerial != 0 && ev.characterSerial == localSerial)
    {
        localMount_ = info;
    }
}

const ActiveMountInfo* SynaptixMods::FindMount(std::uint32_t charSerial) const noexcept
{
    const auto it = mountsBySerial_.find(charSerial);
    return (it != mountsBySerial_.end()) ? &it->second : nullptr;
}

void SynaptixMods::ApplyItemLockState(const net::ItemLockStateEvent& ev, RpgSystems* rpg)
{
    itemLocks_.clear();
    itemLocks_.reserve(ev.entries.size());
    for (const net::ItemLockEntryState& e : ev.entries)
    {
        itemLocks_.push_back(
            ItemLockEntryRuntime{e.storageType, e.slotIndex, e.lockState, e.remainingSec, e.itemSerial});
        if (rpg != nullptr)
        {
            rpg->SetItemLocked(e.storageType, e.slotIndex, e.lockState != 0);
        }
    }
}

bool SynaptixMods::IsSlotLocked(std::uint8_t storageType, std::uint8_t slotIndex) const noexcept
{
    for (const ItemLockEntryRuntime& e : itemLocks_)
    {
        if (e.storageType == storageType && e.slotIndex == slotIndex && e.lockState != 0)
        {
            return true;
        }
    }
    return false;
}

void SynaptixMods::SetDiscordPresenceContext(std::uint16_t mapIndex, std::uint8_t level, std::uint8_t raceCode,
                                             std::string_view mapName)
{
    discord_.mapIndex = mapIndex;
    discord_.level = level;
    discord_.raceCode = raceCode;
    discord_.details = std::format("Lv.{} | {}", level, mapName);
    discord_.stateText = "In Novus (Synaptix x64)";
}

void SynaptixMods::Step(float dtSeconds, RpgSystems* rpg)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    lockTickAccumSec_ += dtSeconds;
    while (lockTickAccumSec_ >= 1.0f)
    {
        lockTickAccumSec_ -= 1.0f;
        for (std::size_t i = 0; i < itemLocks_.size();)
        {
            if (itemLocks_[i].lockState == 2 && itemLocks_[i].remainingSec > 0)
            {
                --itemLocks_[i].remainingSec;
                if (itemLocks_[i].remainingSec == 0)
                {
                    if (rpg != nullptr)
                    {
                        rpg->SetItemLocked(itemLocks_[i].storageType, itemLocks_[i].slotIndex, false);
                    }
                    itemLocks_.erase(itemLocks_.begin() + static_cast<std::ptrdiff_t>(i));
                    continue;
                }
            }
            ++i;
        }
    }
}
} // namespace synaptix::world
