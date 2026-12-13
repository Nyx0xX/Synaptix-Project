#include "app/play/PlaySessionInternal.h"

#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace synaptix::app
{
namespace play_detail
{
std::uint32_t ResolveIpv4Host(const std::string& host)
{
    IN_ADDR addr{};
    if (inet_pton(AF_INET, host.c_str(), &addr) == 1)
    {
        return addr.S_un.S_addr;
    }
    return htonl(INADDR_LOOPBACK);
}

void AppendAsciiChar(std::string& dst, std::uint32_t ch, std::size_t maxLen)
{
    if (ch == 0x08u) // Backspace
    {
        if (!dst.empty())
        {
            dst.pop_back();
        }
        return;
    }
    if (ch >= 32u && ch < 127u && dst.size() < maxLen)
    {
        dst.push_back(static_cast<char>(ch));
    }
}
} // namespace play_detail

void PlayCamera::Orbit(float deltaX, float deltaY) noexcept
{
    yaw += deltaX * 0.008f;
    pitch = std::clamp(pitch + deltaY * 0.006f, 0.15f, 1.25f);
}

void PlayCamera::Zoom(float wheelDelta, float maxDistance) noexcept
{
    const float clampedMax = std::max(120.0f, maxDistance);
    distance = std::clamp(distance - (wheelDelta / 120.0f) * 20.0f, 45.0f, clampedMax);
}

namespace
{
[[nodiscard]] float EvalQuakeNoise1D(std::int64_t x) noexcept
{
    x = (x << 13) ^ x;
    const std::int64_t t = (x * (x * x * 15731LL + 789221LL) + 1376312589LL) & 0x7FFFFFFFLL;
    return 1.0f - static_cast<float>(t) / 1073741824.0f;
}
} // namespace

void PlayCamera::TriggerScreenQuake(float amplitude, float durationSec, float fadeOutSec) noexcept
{
    quakeAmplitude_ = amplitude;
    quakeDurationSec_ = (std::max)(0.0f, durationSec);
    quakeRemainingSec_ = quakeDurationSec_;
    quakeFadeOutSec_ = (std::max)(0.0f, fadeOutSec);
}

void PlayCamera::StepScreenQuake(float dtSeconds, bool loop) noexcept
{
    quakeSampleClockSec_ += (std::max)(0.0f, dtSeconds);
    quakeRemainingSec_ -= (std::max)(0.0f, dtSeconds);
    if (quakeRemainingSec_ < 0.0f)
    {
        if (!loop)
        {
            quakeOffset_ = {};
            quakeRemainingSec_ = 0.0f;
            return;
        }
        quakeRemainingSec_ = quakeDurationSec_;
    }
    const float fade = std::clamp(
        1.0f - (quakeFadeOutSec_ - quakeRemainingSec_) / (quakeDurationSec_ + 1e-8f), 0.0f, 1.0f);
    const std::int64_t ms = static_cast<std::int64_t>(quakeSampleClockSec_ * 1000.0f);
    const float nx = (EvalQuakeNoise1D(ms) + EvalQuakeNoise1D(ms + 200) + EvalQuakeNoise1D(ms + 400)) * fade;
    const float ny = EvalQuakeNoise1D(ms + 600) * fade;
    quakeOffset_ = core::Vec3{quakeAmplitude_ * nx, quakeAmplitude_ * ny * 0.5f, quakeAmplitude_ * nx * 0.5f};
}

core::Vec3 PlayCamera::ComputeEye(const core::Vec3& focus) const noexcept
{
    const float cosPitch = std::cos(pitch);
    const float sinPitch = std::sin(pitch);
    return core::Vec3{focus.x + distance * cosPitch * std::sin(yaw) + quakeOffset_.x,
                      focus.y + distance * sinPitch + 18.0f + quakeOffset_.y,
                      focus.z + distance * cosPitch * std::cos(yaw) + quakeOffset_.z};
}

core::Mat4 PlayCamera::ComputeViewProj(const core::Vec3& focus, float aspect) const noexcept
{
    const core::Vec3 eye = ComputeEye(focus);
    const core::Vec3 target{focus.x + quakeOffset_.x, focus.y + quakeOffset_.y, focus.z + quakeOffset_.z};
    return core::Multiply(core::LookAtLH(eye, target, core::Vec3{0.0f, 1.0f, 0.0f}),
                          core::PerspectiveFovLH(play_detail::kFovYRadians, std::max(0.1f, aspect), 1.0f, 20000.0f));
}

void PlayCamera::ScreenPointToRay(std::int32_t mouseX, std::int32_t mouseY, std::uint32_t vpW, std::uint32_t vpH,
                                  const core::Vec3& focus, float aspect, core::Vec3& outOrigin,
                                  core::Vec3& outDir) const noexcept
{
    const core::Vec3 eye = ComputeEye(focus);
    const core::Vec3 fwd = core::detail::Normalize(core::Vec3{focus.x - eye.x, focus.y - eye.y, focus.z - eye.z});
    const core::Vec3 right = core::detail::Normalize(core::detail::Cross(core::Vec3{0.0f, 1.0f, 0.0f}, fwd));
    const core::Vec3 up = core::detail::Cross(fwd, right);

    const float w = static_cast<float>(std::max<std::uint32_t>(1, vpW));
    const float h = static_cast<float>(std::max<std::uint32_t>(1, vpH));
    const float ndcX = (2.0f * (static_cast<float>(mouseX) + 0.5f) / w) - 1.0f;
    const float ndcY = 1.0f - (2.0f * (static_cast<float>(mouseY) + 0.5f) / h);
    const float tanHalfFov = std::tan(play_detail::kFovYRadians * 0.5f);

    outOrigin = eye;
    outDir = core::detail::Normalize(core::Vec3{
        fwd.x + right.x * (ndcX * aspect * tanHalfFov) + up.x * (ndcY * tanHalfFov),
        fwd.y + right.y * (ndcX * aspect * tanHalfFov) + up.y * (ndcY * tanHalfFov),
        fwd.z + right.z * (ndcX * aspect * tanHalfFov) + up.z * (ndcY * tanHalfFov),
    });
}

bool PlayCamera::IntersectHorizontalPlane(const core::Vec3& rayOrigin, const core::Vec3& rayDir, float planeY,
                                          core::Vec3& outHit) noexcept
{
    if (rayDir.y >= -1e-4f)
    {
        return false;
    }
    const float t = (planeY - rayOrigin.y) / rayDir.y;
    if (t <= 0.0f || t > 3000.0f)
    {
        return false;
    }
    outHit = core::Vec3{rayOrigin.x + rayDir.x * t, planeY, rayOrigin.z + rayDir.z * t};
    return true;
}

void PlayInputController::ClearHeldKeys() noexcept
{
    moveForward_ = false;
    moveBackward_ = false;
    moveLeft_ = false;
    moveRight_ = false;
    lmbDown_ = false;
    rmbDown_ = false;
}

PlayInputActions PlayInputController::ProcessEvents(std::span<const InputEvent> events, bool chatFocused,
                                                    PlayCamera& camera, float maxCameraDist)
{
    PlayInputActions actions{};
    for (const InputEvent& ev : events)
    {
        switch (ev.kind)
        {
        case InputEventKind::ActivateApp:
            if (!ev.active)
            {
                ClearHeldKeys();
            }
            break;
        case InputEventKind::MouseMove:
            if (rmbDown_)
            {
                camera.Orbit(static_cast<float>(ev.x - lastMouseX_), static_cast<float>(ev.y - lastMouseY_));
            }
            lastMouseX_ = ev.x;
            lastMouseY_ = ev.y;
            break;
        case InputEventKind::MouseButtonDown:
            lastMouseX_ = ev.x;
            lastMouseY_ = ev.y;
            if (ev.code == 1u)
            {
                rmbDown_ = true;
            }
            else if (ev.code == 0u)
            {
                lmbDown_ = true;
                actions.leftClick = true;
                actions.clickX = ev.x;
                actions.clickY = ev.y;
            }
            break;
        case InputEventKind::MouseButtonUp:
            lastMouseX_ = ev.x;
            lastMouseY_ = ev.y;
            if (ev.code == 1u)
            {
                rmbDown_ = false;
            }
            else if (ev.code == 0u)
            {
                lmbDown_ = false;
            }
            break;
        case InputEventKind::MouseWheel:
            camera.Zoom(static_cast<float>(ev.delta), maxCameraDist);
            break;
        case InputEventKind::CharUtf16:
            if (chatFocused)
            {
                play_detail::AppendAsciiChar(chatDraft_, ev.code, 96u);
            }
            break;
        case InputEventKind::KeyDown:
            if (ev.code == VK_RETURN)
            {
                if (chatFocused)
                {
                    actions.submitChat = true;
                }
                else
                {
                    actions.toggleChatFocus = true;
                }
                break;
            }
            if (ev.code == VK_ESCAPE)
            {
                actions.escapePressed = true;
                break;
            }
            if (chatFocused)
            {
                break;
            }
            if (ev.code == 'W' || ev.code == VK_UP)
            {
                moveForward_ = true;
            }
            else if (ev.code == 'S' || ev.code == VK_DOWN)
            {
                moveBackward_ = true;
            }
            else if (ev.code == 'A' || ev.code == VK_LEFT)
            {
                moveLeft_ = true;
            }
            else if (ev.code == 'D' || ev.code == VK_RIGHT)
            {
                moveRight_ = true;
            }
            else if (ev.code == VK_TAB)
            {
                actions.tabTarget = true;
            }
            else if (ev.code >= VK_F1 && ev.code <= VK_F10)
            {
                actions.hotbarSlot = static_cast<std::uint8_t>(ev.code - VK_F1);
            }
            else if (ev.code == VK_F11)
            {
                actions.toggleDebugOverlay = true;
            }
            else if (ev.code == VK_SPACE)
            {
                actions.hotbarSlot = 0u;
            }
            else if (ev.code == 'I')
            {
                actions.toggleInventory = true;
            }
            else if (ev.code == 'K')
            {
                actions.toggleCharSheet = true;
            }
            else if (ev.code == 'O')
            {
                actions.toggleShop = true;
            }
            else if (ev.code == 'B')
            {
                actions.toggleBank = true;
            }
            else if (ev.code == 'U')
            {
                actions.toggleUpgrade = true;
            }
            else if (ev.code == 'T')
            {
                actions.toggleTrade = true;
            }
            else if (ev.code == 'G')
            {
                actions.toggleNpcDialog = true;
            }
            else if (ev.code == 'V')
            {
                actions.toggleRaceSpecials = true;
            }
            else if (ev.code == 'X')
            {
                actions.pickupLoot = true;
            }
            else if (ev.code == 'Q')
            {
                actions.toggleQuest = true;
            }
            else if (ev.code == 'P')
            {
                actions.toggleParty = true;
            }
            else if (ev.code == 'C')
            {
                actions.toggleChipWar = true;
            }
            else if (ev.code == 'M')
            {
                actions.toggleMinimap = true;
            }
            else if (ev.code == 'H')
            {
                actions.toggleHideLoot = true;
            }
            break;
        case InputEventKind::KeyUp:
            if (ev.code == 'W' || ev.code == VK_UP)
            {
                moveForward_ = false;
            }
            else if (ev.code == 'S' || ev.code == VK_DOWN)
            {
                moveBackward_ = false;
            }
            else if (ev.code == 'A' || ev.code == VK_LEFT)
            {
                moveLeft_ = false;
            }
            else if (ev.code == 'D' || ev.code == VK_RIGHT)
            {
                moveRight_ = false;
            }
            break;
        }
    }
    return actions;
}

core::Vec3 PlayInputController::ComputeMoveDirection(float cameraYaw) const noexcept
{
    const float fwdAxis = (moveForward_ ? 1.0f : 0.0f) - (moveBackward_ ? 1.0f : 0.0f);
    const float rightAxis = (moveRight_ ? 1.0f : 0.0f) - (moveLeft_ ? 1.0f : 0.0f);
    if (fwdAxis == 0.0f && rightAxis == 0.0f)
    {
        return core::Vec3{};
    }
    const core::Vec3 fwd{-std::sin(cameraYaw), 0.0f, -std::cos(cameraYaw)};
    const core::Vec3 right{std::cos(cameraYaw), 0.0f, -std::sin(cameraYaw)};
    return core::detail::Normalize(core::Vec3{fwd.x * fwdAxis + right.x * rightAxis, 0.0f,
                                              fwd.z * fwdAxis + right.z * rightAxis});
}

void ReconcileWave1ZoneEvents(std::span<const net::ZoneEvent> events, world::NetWorldSync& sync,
                              world::EndgameSystems& endgame, ui::UiSystem& ui, audio::AudioEngine* audio,
                              float nowSec)
{
    for (const net::ZoneEvent& ev : events)
    {
        if (const auto* chat = std::get_if<net::ChatMessageEvent>(&ev.data))
        {
            ui.PushChatMessage(chat->messageType, chat->senderName, chat->text);
        }
        else if (const auto* buddy = std::get_if<net::BuddyEvent>(&ev.data))
        {
            using Action = net::BuddyEvent::Action;
            switch (buddy->action)
            {
            case Action::List:
                for (const net::BuddyListEntry& entry : buddy->entries)
                {
                    sync.ReconcileBuddyEntry(
                        world::BuddyEntry{entry.serial, entry.name, entry.online, entry.mapIndex, entry.regionIndex});
                }
                break;
            case Action::Login:
                sync.ReconcileBuddyOnline(buddy->serial, true, buddy->mapIndex, buddy->regionIndex);
                break;
            case Action::Logoff:
                sync.ReconcileBuddyOnline(buddy->serial, false, buddy->mapIndex, buddy->regionIndex);
                break;
            case Action::Move:
                sync.ReconcileBuddyOnline(buddy->serial, true, buddy->mapIndex, buddy->regionIndex);
                break;
            case Action::AddAsk:
                sync.ReconcileBuddyRequest(buddy->netIndex, buddy->requesterSerial, buddy->name);
                ui.PushChatMessage(0u, "BUDDY", std::format("{} wants to add you as a buddy.", buddy->name));
                break;
            case Action::AddResult:
                if (buddy->errCode == 0u)
                {
                    sync.ReconcileBuddyEntry(
                        world::BuddyEntry{buddy->serial, buddy->name, true, buddy->mapIndex, buddy->regionIndex});
                }
                break;
            case Action::DeleteResult:
                if (buddy->errCode == 0u)
                {
                    (void)endgame.RemoveBuddyBySerial(buddy->serial);
                }
                break;
            case Action::AddError:
            case Action::NameChanged:
                break;
            }
        }
        else if (const auto* guild = std::get_if<net::GuildExtendedEvent>(&ev.data))
        {
            using Action = net::GuildExtendedEvent::Action;
            switch (guild->action)
            {
            case Action::MemberDownload:
            {
                std::vector<world::GuildMemberEntry> members;
                members.reserve(guild->members.size());
                for (const net::GuildMemberEntry& m : guild->members)
                {
                    members.push_back(world::GuildMemberEntry{
                        m.serial, m.name, m.level, m.pvpPoints, static_cast<std::uint8_t>(m.classType), m.rank, true});
                }
                sync.ReconcileGuildDownload(
                    guild->guildSerial, guild->guildName, guild->grade, guild->backEmblem,
                    static_cast<std::uint64_t>(std::max(0.0, guild->dalant)),
                    static_cast<std::uint64_t>(std::max(0.0, guild->gold)), 0u, std::move(members));
                break;
            }
            case Action::MemberRankClassUpdate:
                sync.ReconcileGuildMemberRank(guild->actorSerial, guild->subAction);
                break;
            case Action::MoneyIo:
                endgame.SetGuildMoney(static_cast<std::uint64_t>(std::max(0.0, guild->dalant)),
                                      static_cast<std::uint64_t>(std::max(0.0, guild->gold)));
                break;
            case Action::GradeEmblem:
                endgame.SetGuildGrade(guild->grade);
                endgame.SetGuildEmblem(guild->markEmblem);
                break;
            case Action::LeaveResult:
            case Action::LeaveInform:
                if (guild->errCode == 0u)
                {
                    endgame.LeaveGuild();
                }
                break;
            default:
                break;
            }
        }
        else if (const auto* vote = std::get_if<net::VoteEvent>(&ev.data))
        {
            if (!vote->message.empty())
            {
                ui.PushChatMessage(0u, "VOTE", vote->message);
            }
        }
        else if (const auto* pat = std::get_if<net::PatriarchEvent>(&ev.data))
        {
            using Action = net::PatriarchEvent::Action;
            if (pat->action == Action::TaxRate)
            {
                endgame.SetPatriarch(endgame.Patriarch().archonName, pat->taxRate);
            }
            else if (pat->action == Action::Winners && !pat->winners.empty())
            {
                endgame.SetPatriarch(pat->winners[0], endgame.Patriarch().taxRatePercent);
                ui.PushChatMessage(0u, "PATRIARCH", std::format("Archon elected: {}", pat->winners[0]));
            }
            else if (pat->action == Action::DismissInform || pat->action == Action::PunishInform)
            {
                ui.PushChatMessage(0u, "PATRIARCH", std::format("Patriarch notice: {}", pat->name));
            }
        }
        else if (const auto* dun = std::get_if<net::DungeonEvent>(&ev.data))
        {
            using Action = net::DungeonEvent::Action;
            switch (dun->action)
            {
            case Action::GateCreate:
            case Action::GateFixPosition:
                sync.ReconcileDungeonGate(true, dun->recIndex, dun->serial, true);
                break;
            case Action::GateDestroy:
                sync.ReconcileDungeonGate(false, dun->recIndex, dun->serial, false);
                break;
            case Action::GateState:
            case Action::OpenFlag:
                endgame.SetDungeonGateOpen(dun->state != 0u);
                break;
            case Action::EnterResult:
                if (dun->errCode == 0u)
                {
                    sync.ReconcileDungeonState(true, dun->mapIndex, dun->remainingSec, dun->killsRemaining);
                }
                else
                {
                    endgame.SetDungeonError(dun->errCode);
                }
                break;
            case Action::ExitResult:
                sync.ReconcileDungeonState(false, dun->mapIndex, 0u, 0u);
                break;
            case Action::MissionInfo:
                endgame.UpdateDungeonTimer(dun->remainingSec, dun->killsRemaining);
                break;
            case Action::Error:
                endgame.SetDungeonError(dun->errCode);
                break;
            }
        }
        else if (const auto* post = std::get_if<net::PostEvent>(&ev.data))
        {
            using Action = net::PostEvent::Action;
            switch (post->action)
            {
            case Action::ListEntry:
            case Action::NewMail:
            {
                world::MailMessage msg{};
                msg.mailId = post->mailSerial;
                msg.sender = post->sender;
                msg.subject = post->title;
                msg.body = post->content;
                msg.attachedDalant = post->gold;
                msg.read = (post->state != 0u);
                msg.hasAttachment = (post->hasAttach != 0u || post->itemRecIndex != 0xFFFFu || post->gold > 0u);
                msg.attachTableCode = post->itemTableCode;
                msg.attachItemIndex = post->itemRecIndex;
                msg.attachQuantityOrDur = post->dur;
                msg.attachUpgradeBits = post->lv;
                msg.mailState = post->state;
                sync.ReconcileMailHeader(msg);
                if (post->action == Action::NewMail)
                {
                    ui.PushChatMessage(0u, "MAIL", std::format("New mail from {}: {}", post->sender, post->title));
                }
                break;
            }
            case Action::ReadResult:
                (void)endgame.MarkMailRead(post->mailSerial, post->content);
                break;
            case Action::RecvItemResult:
                if (post->errCode == 0u)
                {
                    (void)sync.ReconcileMailClaim(post->mailSerial);
                    if (audio != nullptr)
                    {
                        (void)audio->PlayLootSound(false, nowSec);
                    }
                }
                break;
            case Action::DeleteResult:
            case Action::ReturnResult:
                if (post->errCode == 0u)
                {
                    (void)endgame.DeleteMail(post->mailSerial);
                }
                break;
            case Action::SendResult:
                ui.PushChatMessage(0u, "MAIL", post->errCode == 0u ? "Mail sent." : "Mail send failed.");
                if (audio != nullptr)
                {
                    (void)audio->PlayTradeSound(post->errCode == 0u, nowSec);
                }
                break;
            case Action::CheckResult:
                break;
            }
        }
        else if (const auto* nuc = std::get_if<net::NuclearEvent>(&ev.data))
        {
            using Action = net::NuclearEvent::Action;
            const bool active = (nuc->action == Action::Warn || nuc->action == Action::Launch ||
                                 nuc->action == Action::DropStart || nuc->action == Action::Impact ||
                                 nuc->action == Action::WarnState);
            endgame.TriggerNuclearMissile(nuc->raceCode, active);
            if (active)
            {
                ui.PushChatMessage(0u, "NUCLEAR", "Nuclear missile alert active!");
            }
        }
        else if (const auto* loot = std::get_if<net::LootResultEvent>(&ev.data))
        {
            if (loot->errCode == 0u && audio != nullptr)
            {
                (void)audio->PlayLootSound(false, nowSec);
            }
        }
        else if (const auto* equip = std::get_if<net::EquipResultEvent>(&ev.data))
        {
            if (equip->errCode == 0u && audio != nullptr)
            {
                (void)audio->PlayEquipSound(true, nowSec);
            }
        }
        else if (const auto* shop = std::get_if<net::ShopResultEvent>(&ev.data))
        {
            if (audio != nullptr)
            {
                (void)audio->PlayTradeSound(shop->errCode == 0u, nowSec);
            }
        }
    }
}

namespace play_detail
{
void StepInWorldActionsAndMovement(PlaySessionState& state, const PlayInputActions& actions,
                                   bool uiConsumedMouse, const core::Vec3& focus, float aspect,
                                   float dt, std::uint64_t nowMs)
{
    if (actions.escapePressed)
    {
        if (state.ui.IsChatInputFocused())
        {
            state.ui.SetChatInputFocused(false);
            state.inputCtrl.ClearChatDraft();
        }
        else if (!state.ui.CloseTopmostWindow())
        {
            state.combat.SelectTarget({}, 0u);
            state.clickMoveTarget.reset();
        }
    }
    if (actions.toggleChatFocus)
    {
        state.ui.SetChatInputFocused(!state.ui.IsChatInputFocused());
    }
    if (actions.submitChat)
    {
        const std::string text = state.inputCtrl.ChatDraft();
        state.inputCtrl.ClearChatDraft();
        state.ui.SetChatInputFocused(false);
        if (!text.empty())
        {
            if (text[0] == '%')
            {
                (void)state.zoneSession.SendChatCheat(text.substr(1));
            }
            else
            {
                (void)state.zoneSession.SendChatMap(text);
            }
            state.ui.PushChatMessage(1, state.activeCharName.empty() ? "You" : state.activeCharName, text);
        }
    }
    if (actions.toggleInventory)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleInventory);
    }
    if (actions.toggleCharSheet)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleCharSheet);
    }
    if (actions.toggleShop)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleShop);
    }
    if (actions.toggleBank)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleBank);
    }
    if (actions.toggleUpgrade)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleUpgrade);
    }
    if (actions.toggleTrade)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleTrade);
    }
    if (actions.toggleNpcDialog)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleNpcDialog);
    }
    if (actions.toggleRaceSpecials)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleRaceSpecials);
    }
    if (actions.pickupLoot)
    {
        const auto cols = state.store.ConstColumns();
        float bestDistSq = 120.0f * 120.0f;
        std::uint32_t bestDense = 0xFFFFFFFFu;
        for (std::uint32_t d = 0; d < state.store.Count(); ++d)
        {
            if (cols.kind[d] != world::EntityKind::ItemBox)
            {
                continue;
            }
            const float dx = cols.x[d] - focus.x;
            const float dz = cols.z[d] - focus.z;
            const float dSq = dx * dx + dz * dz;
            if (dSq <= bestDistSq)
            {
                bestDistSq = dSq;
                bestDense = d;
            }
        }
        if (bestDense < state.store.Count())
        {
            (void)state.zoneSession.SendLootItem(cols.netIndex[bestDense],
                                                 static_cast<std::uint16_t>(cols.netSerial[bestDense]));
            if (state.audio != nullptr)
            {
                (void)state.audio->PlayUiSound(audio::UiSoundId::LootItem, static_cast<float>(nowMs) * 0.001f);
            }
            state.ui.PushChatMessage(1, "Loot", std::format("Looted ItemBox #{}", cols.netSerial[bestDense]));
        }
    }
    if (actions.toggleQuest)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleQuestLog);
    }
    if (actions.toggleParty)
    {
        state.ui.OnHotkey(ui::UiHotkey::TogglePartyGuild);
    }
    if (actions.toggleChipWar)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleChipWarHud);
    }
    if (actions.toggleMinimap)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleMinimap);
    }
    if (actions.toggleHideLoot)
    {
        state.synMods.SetHideLootNames(!state.synMods.HideLootNames());
    }
    if (actions.toggleDebugOverlay)
    {
        state.ui.OnHotkey(ui::UiHotkey::ToggleDebugOverlay);
        state.showDebugOverlay = state.ui.Settings().showDebugOverlay;
    }

    if (actions.leftClick && !uiConsumedMouse)
    {
        core::Vec3 rayOrg{};
        core::Vec3 rayDir{};
        state.camera.ScreenPointToRay(actions.clickX, actions.clickY, state.device->BackBufferWidth(),
                                      state.device->BackBufferHeight(), focus, aspect, rayOrg, rayDir);
        const world::EntityId picked =
            state.combat.PickTargetByRay(state.store, rayOrg, rayDir, 450.0f, state.sync.LocalEntityId());
        if (picked.IsValid())
        {
            const std::uint32_t dense = state.store.DenseIndexOf(picked);
            const auto cols = state.store.ConstColumns();
            const std::uint32_t serial = (dense < state.store.Count()) ? cols.netSerial[dense] : 0u;
            state.combat.SelectTarget(picked, serial);
            if (dense < state.store.Count() && cols.kind[dense] == world::EntityKind::Npc)
            {
                state.npcDialog.npcSerial = serial;
                state.npcDialog.npcName = std::format("QUEST NPC #{}", serial);
                state.ui.Settings().showNpcDialog = true;
            }
            else if (dense < state.store.Count() && cols.kind[dense] == world::EntityKind::ItemBox)
            {
                (void)state.zoneSession.SendLootItem(cols.netIndex[dense], static_cast<std::uint16_t>(serial));
                if (state.audio != nullptr)
                {
                    (void)state.audio->PlayUiSound(audio::UiSoundId::LootItem, static_cast<float>(nowMs) * 0.001f);
                }
            }
        }
        else
        {
            core::Vec3 hit{};
            if (PlayCamera::IntersectHorizontalPlane(rayOrg, rayDir, focus.y, hit))
            {
                state.clickMoveTarget = hit;
            }
        }
    }
    if (actions.tabTarget)
    {
        world::EntityId nextTarget =
            state.combat.CycleTabTarget(state.store, focus, state.camera.yaw, state.combat.SelectedTarget(), 300.0f);
        if (!nextTarget.IsValid())
        {
            const world::AssistTargetResult assist =
                state.sync.Wave6().AcquireAssistTarget(state.store, state.endgame, focus, state.sync.LocalSerial());
            nextTarget = assist.entityId;
        }
        if (nextTarget.IsValid())
        {
            const std::uint32_t dense = state.store.DenseIndexOf(nextTarget);
            const std::uint32_t serial =
                (dense < state.store.Count()) ? state.store.ConstColumns().netSerial[dense] : 0u;
            state.combat.SelectTarget(nextTarget, serial);
        }
    }
    if (actions.hotbarSlot < 10u)
    {
        state.ui.OnHotkey(
            static_cast<ui::UiHotkey>(static_cast<std::uint8_t>(ui::UiHotkey::Hotbar0) + actions.hotbarSlot));
        const world::EntityId tgtId = state.combat.SelectedTarget();
        const std::uint32_t dense = tgtId.IsValid() ? state.store.DenseIndexOf(tgtId) : 0xFFFFFFFFu;
        if (dense < state.store.Count())
        {
            const auto cols = state.store.ConstColumns();
            net::AttackGenRequest req{};
            req.dstId = (cols.kind[dense] == world::EntityKind::Monster) ? 1u : 0u;
            req.dstIndex = cols.netIndex[dense];
            (void)state.zoneSession.SendAttackGenRequest(req);
            state.swordTrace.SetActive(true);
            state.swordTraceTimerSec = 0.35f;
            const core::Vec3 tgtPos{cols.x[dense], cols.y[dense], cols.z[dense]};
            core::Vec3 approachPos{};
            if (world::CombatSystem::ComputeApproachMove(focus, tgtPos, 60.0f, 40.0f, approachPos))
            {
                state.clickMoveTarget = approachPos;
            }
            state.combat.EmitNativeEffect(static_cast<std::uint32_t>(actions.hotbarSlot + 1u), focus, tgtPos,
                                          state.sync.LocalSerial(), cols.netSerial[dense]);
            if (state.audio != nullptr)
            {
                (void)state.audio->Play3dSound(260001u, tgtPos, focus, static_cast<float>(nowMs) * 0.001f, 0.35f,
                                               true);
                state.audio->NotifyCombatAction();
                NotifyWave6CombatAudio(state);
            }
        }
        (void)state.combat.BeginCast(static_cast<std::uint16_t>(actions.hotbarSlot + 1u), false, 0.2f, 1.5f,
                                     state.combat.SelectedTarget());
    }

    // AutoPlay scripted verification actions once inside World
    if (state.options.autoPlay && !state.autoPlayActionsDone && state.worldFrames == 15u)
    {
        state.autoPlayActionsDone = true;
        state.camera.Orbit(35.0f, -10.0f);
        const core::Vec3 cur = state.sync.LocalPosition();
        const core::Vec3 dst = state.sync.StepLocalMove(core::Vec3{cur.x + 24.0f, cur.y, cur.z + 12.0f});
        net::MoveRequest moveReq{};
        moveReq.moveType = 1;
        moveReq.cur = cur;
        moveReq.serial = state.moveSeq++;
        moveReq.tarX = static_cast<std::int16_t>(std::lround(dst.x));
        moveReq.tarZ = static_cast<std::int16_t>(std::lround(dst.z));
        if (state.zoneSession.SendMoveRequest(moveReq).Ok())
        {
            ++state.movePacketsSent;
        }
        (void)state.zoneSession.SendChatMap("Synaptix x64 Playable Client Online");
        state.ui.PushChatMessage(1, state.activeCharName.empty() ? "You" : state.activeCharName,
                                 "Synaptix x64 Playable Client Online");
    }

    // WASD + Click-to-Move stepping
    core::Vec3 moveDir = state.inputCtrl.ComputeMoveDirection(state.camera.yaw);
    if (moveDir.x != 0.0f || moveDir.z != 0.0f)
    {
        state.clickMoveTarget.reset();
    }
    else if (state.clickMoveTarget.has_value())
    {
        const float dx = state.clickMoveTarget->x - focus.x;
        const float dz = state.clickMoveTarget->z - focus.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        if (dist > 3.0f)
        {
            moveDir = core::Vec3{dx / dist, 0.0f, dz / dist};
        }
        else
        {
            state.clickMoveTarget.reset();
        }
    }

    const bool canMove = state.sync.Wave5().CanActorMove(state.sync.LocalSerial());
    const bool movingNow = canMove && (moveDir.x != 0.0f || moveDir.z != 0.0f);
    StepWave5Footsteps(state, movingNow, focus, dt, static_cast<float>(nowMs) * 0.001f);
    if (movingNow)
    {
        const core::Vec3 stepTarget{focus.x + moveDir.x * kMoveSpeedUnitsPerSec * dt, focus.y,
                                    focus.z + moveDir.z * kMoveSpeedUnitsPerSec * dt};
        const core::Vec3 resolved = state.sync.StepLocalMove(stepTarget);
        if (nowMs - state.lastMoveNetMs >= 180u)
        {
            state.lastMoveNetMs = nowMs;
            net::MoveRequest moveReq{};
            moveReq.moveType = 1;
            moveReq.cur = resolved;
            moveReq.serial = state.moveSeq++;
            moveReq.tarX = static_cast<std::int16_t>(std::lround(resolved.x + moveDir.x * 16.0f));
            moveReq.tarZ = static_cast<std::int16_t>(std::lround(resolved.z + moveDir.z * 16.0f));
            if (state.zoneSession.SendMoveRequest(moveReq).Ok())
            {
                ++state.movePacketsSent;
            }
        }
    }
    else if (state.wasMoving)
    {
        net::RealMoveRequest stopReq{};
        stopReq.serial = state.moveSeq++;
        stopReq.cur = state.sync.LocalPosition();
        (void)state.zoneSession.SendPlayerStopRequest(stopReq);
    }
    state.wasMoving = movingNow;
}

void ReconcileWave3SfxAndUi(std::span<const net::ZoneEvent> events, ui::UiSystem& ui, audio::AudioEngine* audio,
                            float nowSec)
{
    for (const net::ZoneEvent& ev : events)
    {
        if (const auto* hsk = std::get_if<net::HskWarEvent>(&ev.data))
        {
            if (hsk->action == net::HskWarEvent::Action::BannerNotice ||
                hsk->action == net::HskWarEvent::Action::WarStart)
            {
                ui.PushChatMessage(0u, "CHIPWAR", "HolyStone Keeper / Chip War phase updated.");
                if (audio != nullptr)
                {
                    (void)audio->PlayNuclearSirenSound(0u, nowSec);
                }
            }
        }
        else if (const auto* ship = std::get_if<net::TransportShipEvent>(&ev.data))
        {
            if (audio != nullptr)
            {
                (void)audio->PlayTransportShipHornSound(
                    ship->action == net::TransportShipEvent::Action::DepartWarning, nowSec);
            }
        }
        else if (const auto* uts = std::get_if<net::UtsEvent>(&ev.data))
        {
            if (audio != nullptr)
            {
                (void)audio->PlayUtsChimeSound(uts->errCode == 0u, nowSec);
            }
        }
        else if (const auto* craft = std::get_if<net::ItemCraftEvent>(&ev.data))
        {
            if (audio != nullptr)
            {
                if (craft->action == net::ItemCraftEvent::Action::HeroCombineResult ||
                    craft->action == net::ItemCraftEvent::Action::MixResult)
                {
                    (void)audio->PlayCombineSound(craft->errCode == 0u, nowSec);
                }
                else
                {
                    (void)audio->PlayCraftSound(craft->errCode == 0u, nowSec);
                }
            }
        }
        else if (const auto* post = std::get_if<net::PostEvent>(&ev.data))
        {
            if (post->action == net::PostEvent::Action::NewMail && audio != nullptr)
            {
                (void)audio->PlayMailChimeSound(nowSec);
            }
        }
        else if (const auto* cash = std::get_if<net::CashShopEvent>(&ev.data))
        {
            if (audio != nullptr && cash->action == net::CashShopEvent::Action::PurchaseResult)
            {
                (void)audio->PlayTradeSound(cash->errOrChannel == 0u, nowSec);
            }
        }
        else if (const auto* chat = std::get_if<net::ChatExtendedEvent>(&ev.data))
        {
            if (!chat->text.empty())
            {
                ui.PushChatMessage(0u, chat->senderName.empty() ? std::string_view("SYSTEM")
                                                                : std::string_view(chat->senderName),
                                   chat->text);
            }
        }
        else if (const auto* note = std::get_if<net::NotifyEvent>(&ev.data))
        {
            if (note->action == net::NotifyEvent::Action::SystemMessage ||
                note->action == net::NotifyEvent::Action::Banner)
            {
                ui.ShowGmNotice(std::format("Server Notice #{}", note->code));
            }
        }
    }
}
} // namespace play_detail
} // namespace synaptix::app
