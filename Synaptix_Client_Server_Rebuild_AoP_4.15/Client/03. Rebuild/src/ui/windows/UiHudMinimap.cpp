#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>

namespace synaptix::ui
{
namespace
{
bool ProjectWorldToScreen(const core::Vec3& worldPos, const core::Mat4& vp, std::uint32_t vpW, std::uint32_t vpH,
                          float& outX, float& outY) noexcept
{
    const float clipX = worldPos.x * vp.m[0] + worldPos.y * vp.m[4] + worldPos.z * vp.m[8] + vp.m[12];
    const float clipY = worldPos.x * vp.m[1] + worldPos.y * vp.m[5] + worldPos.z * vp.m[9] + vp.m[13];
    const float clipW = worldPos.x * vp.m[3] + worldPos.y * vp.m[7] + worldPos.z * vp.m[11] + vp.m[15];
    if (clipW <= 0.05f)
    {
        return false;
    }
    const float invW = 1.0f / clipW;
    const float ndcX = clipX * invW;
    const float ndcY = clipY * invW;
    if (ndcX < -1.1f || ndcX > 1.1f || ndcY < -1.1f || ndcY > 1.1f)
    {
        return false;
    }
    outX = (ndcX * 0.5f + 0.5f) * static_cast<float>(vpW);
    outY = (0.5f - ndcY * 0.5f) * static_cast<float>(vpH);
    return true;
}
} // namespace

void UiSystem::BuildNameplatesAndPopups(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& out,
                                        std::uint32_t& outProjected) const
{
    if (snap.store == nullptr || !settings_.showNameplates)
    {
        return;
    }
    const world::ConstEntityColumns cols = snap.store->ConstColumns();
    const std::uint32_t total = snap.store->Count();
    const std::uint32_t selectedSerial = (snap.combat != nullptr) ? snap.combat->SelectedTargetSerial() : 0u;

    for (const std::uint32_t d : snap.visibleDense)
    {
        if (d >= total || out.size() + 4 >= render::kMaxUiQuadInstances)
        {
            break;
        }
        const std::uint32_t flags = cols.flags[d];
        if ((flags & world::EntityFlag::LocalAvatar) != 0)
        {
            continue;
        }
        float sx = 0.0f;
        float sy = 0.0f;
        if (!ProjectWorldToScreen({cols.x[d], cols.y[d] + 22.0f, cols.z[d]}, snap.viewProj, snap.viewportWidth,
                                  snap.viewportHeight, sx, sy))
        {
            continue;
        }
        ++outProjected;
        const bool isCorpse = (flags & world::EntityFlag::Corpse) != 0;
        const bool isSelected = (selectedSerial != 0 && cols.netSerial[d] == selectedSerial);
        const float barW = isSelected ? 52.0f : 36.0f;
        const float barH = isSelected ? 6.0f : 4.0f;
        AppendRect(out, sx - barW * 0.5f - 1.0f, sy - 1.0f, barW + 2.0f, barH + 2.0f, 0.04f, 0.04f, 0.06f, 0.82f);
        if (!isCorpse)
        {
            const float r = isSelected ? 1.0f : 0.90f;
            const float g = isSelected ? 0.85f : 0.25f;
            const float b = isSelected ? 0.20f : 0.22f;
            AppendRect(out, sx - barW * 0.5f, sy, barW, barH, r, g, b, 0.95f);
        }

        const float dx = cols.x[d] - snap.cameraPos.x;
        const float dy = cols.y[d] - snap.cameraPos.y;
        const float dz = cols.z[d] - snap.cameraPos.z;
        if (dx * dx + dy * dy + dz * dz <= 190.0f * 190.0f)
        {
            char tag[16]{};
            const int len = std::snprintf(tag, sizeof(tag), "A%u", static_cast<unsigned>(cols.netSerial[d]));
            if (len > 0)
            {
                const float tw = static_cast<float>(len) * 6.0f;
                AppendText(out, sx - tw * 0.5f, sy - 11.0f, 6.0f, 8.0f, std::string_view(tag, len), 0.92f, 0.96f,
                           1.0f, 0.92f);
            }
        }
    }

    if (snap.combat != nullptr)
    {
        for (const world::FloatingDamagePopup& pop : snap.combat->DamagePopups())
        {
            if (out.size() + 10 >= render::kMaxUiQuadInstances)
            {
                break;
            }
            float sx = 0.0f;
            float sy = 0.0f;
            if (!ProjectWorldToScreen(pop.worldPos, snap.viewProj, snap.viewportWidth, snap.viewportHeight, sx, sy))
            {
                continue;
            }
            char buf[16]{};
            const int len = std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(pop.damage));
            if (len > 0)
            {
                const float alpha = std::clamp(1.0f - (pop.ageSec / pop.lifeSec), 0.0f, 1.0f);
                AppendText(out, sx - static_cast<float>(len) * 4.0f, sy, pop.critical ? 9.0f : 7.0f,
                           pop.critical ? 12.0f : 9.0f, std::string_view(buf, len), 1.0f,
                           pop.critical ? 0.90f : 0.98f, pop.critical ? 0.20f : 0.95f, alpha);
            }
        }
    }
}

// CGUILinkWindow 5-tab x 10-slot flat index resolver (RF_Online_415.bin.c sub_63CC60).
std::uint8_t UiSystem::ResolveLinkWindowFlatIndex(std::uint8_t tab, std::uint8_t slot) noexcept
{
    return static_cast<std::uint8_t>((tab % 5u) * 10u + (slot % 10u));
}

// CBeltSkillBoard 4-belt x 10-slot flat index mapper (RF_Online_415.bin.c sub_48EDB0).
std::uint8_t UiSystem::MapBeltSkillSlotIndex(std::uint8_t belt, std::uint8_t slot) noexcept
{
    return static_cast<std::uint8_t>((belt % 4u) * 10u + (slot % 10u));
}

// CGUIRadarMap nuclear bomb marker projection & "%2d %2d" coordinate label (RF_Online_415.bin.c sub_6D4060 .c:497511).
NuclearBombMarkerUi UiSystem::ProjectNuclearBombMarker(float worldX, float worldZ, float localX, float localZ,
                                                       float halfExtent) noexcept
{
    NuclearBombMarkerUi out{};
    const float safeHalf = (halfExtent > 1e-4f) ? halfExtent : 1.0f;
    const float normX = std::clamp(0.5f + (worldX - localX) / (2.0f * safeHalf), 0.0f, 1.0f);
    const float normY = std::clamp(0.5f - (worldZ - localZ) / (2.0f * safeHalf), 0.0f, 1.0f);
    out.active = true;
    out.worldX = worldX;
    out.worldZ = worldZ;
    out.mapNormX = normX;
    out.mapNormY = normY;

    const int gridX = std::clamp(static_cast<int>(normX * 99.0f + 0.5f), 0, 99);
    const int gridY = std::clamp(static_cast<int>(normY * 99.0f + 0.5f), 0, 99);
    char buf[16]{};
    const int len = std::snprintf(buf, sizeof(buf), "%2d %2d", gridX, gridY);
    if (len > 0)
    {
        out.coordLabel.assign(buf, static_cast<std::size_t>(len));
    }
    return out;
}

namespace detail
{
void BuildHudAndMinimapQuads(const HudSnapshot& snap, const UiSettingsState& settings,
                             const std::deque<ChatLogLine>& chatHistory, const std::string& gmNoticeText,
                             float gmNoticeRemainingSec, bool chatInputFocused, std::span<const HotbarSlotState> hotbar,
                             std::vector<render::UiQuadInstance>& outQuads, std::vector<UiHitRect>& hitRects,
                             std::optional<UiItemTooltip>& hoveredTooltip)
{
    const float vpW = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float vpH = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));
    const float mx = snap.pointer.mouseX;
    const float my = snap.pointer.mouseY;

    // 1. Top-Left CGUIGaugeExpWindow (HP / FP / SP / DP; avatar stat bar sync: RF_Online_415.bin.c sub_4192B0)
    {
        constexpr float gx = 10.0f;
        constexpr float gy = 10.0f;
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 0u, 0u, gx, gy, 223.0f, 69.0f))
        {
            UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::HudBarFrame, gx, gy, 223.0f,
                                          69.0f, 10.0f, 1.0f, 1.0f, 1.0f, 0.96f, 0.05f, 0.07f, 0.11f, 0.88f);
        }
        UiSystem::AppendText(outQuads, gx + 72.0f, gy + 4.0f, 5.5f, 8.0f,
                             snap.characterName.empty() ? "SYNAPTIX" : std::string_view(snap.characterName).substr(0, 18),
                             0.95f, 0.88f, 0.45f, 1.0f);

        const auto drawGaugeBar = [&](std::size_t idx, std::uint32_t val, std::uint32_t maxVal, float fbR, float fbG,
                                      float fbB)
        {
            const float ratio =
                std::clamp(static_cast<float>(val) / static_cast<float>(std::max<std::uint32_t>(1u, maxVal)), 0.0f,
                           1.0f);
            const float bx = gx + 87.0f;
            const float by = gy + 16.0f + 14.0f * static_cast<float>(idx);
            const float ix = gx + 71.0f;
            const float iy = gy + 17.0f + 14.0f * static_cast<float>(idx);
            if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 0u, 4u + idx, ix, iy, 9.0f, 9.0f))
            {
                static constexpr const char* kTags[3]{"H", "F", "S"};
                UiSystem::AppendText(outQuads, ix, iy, 5.5f, 8.0f, kTags[idx], fbR, fbG, fbB, 1.0f);
            }
            if (!AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::Main, 0u, 1u + idx, bx, by,
                                     124.0f * ratio, 11.0f, 0.0f, 0.0f, ratio, 1.0f))
            {
                UiSystem::AppendRect(outQuads, bx, by, 124.0f, 11.0f, 0.10f, 0.11f, 0.15f, 0.90f);
                UiSystem::AppendRect(outQuads, bx, by, 124.0f * ratio, 11.0f, fbR, fbG, fbB, 0.95f);
            }
            char barBuf[32]{};
            const int bn = std::snprintf(barBuf, sizeof(barBuf), "%u/%u", val, maxVal);
            if (bn > 0)
            {
                UiSystem::AppendText(outQuads, bx + 4.0f, by + 2.0f, 5.0f, 7.5f, std::string_view(barBuf, bn), 0.98f,
                                     0.98f, 1.0f, 0.96f);
            }
        };
        drawGaugeBar(0u, snap.hp, snap.maxHp, 0.85f, 0.18f, 0.18f);
        drawGaugeBar(1u, snap.fp, snap.maxFp, 0.20f, 0.55f, 0.95f);
        drawGaugeBar(2u, snap.sp, snap.maxSp, 0.22f, 0.82f, 0.35f);

        // Vertical bottom-up DP/Stamina bar Main(0, 7) (23x48 at (gx+15, gy+12))
        const float dpRatio =
            std::clamp(static_cast<float>(snap.dp) / static_cast<float>(std::max<std::uint32_t>(1u, snap.maxDp)), 0.0f,
                       1.0f);
        const float dpH = 48.0f * dpRatio;
        const float dpX = gx + 15.0f;
        const float dpY = gy + 12.0f + (48.0f - dpH);
        if (!AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::Main, 0u, 7u, dpX, dpY, 23.0f, dpH, 0.0f,
                                 1.0f - dpRatio, 1.0f, 1.0f))
        {
            UiSystem::AppendRect(outQuads, dpX, gy + 12.0f, 23.0f, 48.0f, 0.10f, 0.11f, 0.15f, 0.90f);
            UiSystem::AppendRect(outQuads, dpX, dpY, 23.0f, dpH, 0.82f, 0.62f, 0.18f, 0.95f);
        }
    }

    if (snap.fps > 0.0)
    {
        char fpsBuf[64]{};
        const unsigned pingMs = (snap.mods != nullptr) ? snap.mods->PingMs() : 0u;
        const int n = std::snprintf(fpsBuf, sizeof(fpsBuf), "FPS:%u PING:%ums ENT:%zu",
                                    static_cast<unsigned>(snap.fps), pingMs, snap.visibleDense.size());
        if (n > 0)
        {
            UiSystem::AppendText(outQuads, 14.0f, 84.0f, 6.0f, 9.0f, std::string_view(fpsBuf, n), 0.70f, 0.95f, 0.75f,
                                 1.0f);
        }
    }
    if (snap.mods != nullptr && !snap.mods->Watermark().empty())
    {
        UiSystem::AppendText(outQuads, vpW - 176.0f, 180.0f, 6.0f, 9.0f, snap.mods->Watermark(), 0.95f, 0.85f, 0.35f,
                             0.88f);
    }

    // 2. GM Notice & Castbar
    if (gmNoticeRemainingSec > 0.0f && !gmNoticeText.empty())
    {
        const float bw = std::min(vpW - 40.0f, 520.0f);
        UiSystem::AppendRect(outQuads, (vpW - bw) * 0.5f, 114.0f, bw, 26.0f, 0.30f, 0.12f, 0.04f, 0.88f);
        UiSystem::AppendText(outQuads, (vpW - bw) * 0.5f + 12.0f, 121.0f, 7.0f, 11.0f, gmNoticeText, 1.0f, 0.92f,
                             0.45f, 1.0f);
    }

    if (snap.combat != nullptr && snap.combat->CurrentCast().active)
    {
        const world::CastState& cast = snap.combat->CurrentCast();
        const float ratio = std::clamp(cast.elapsedSec / std::max(0.01f, cast.durationSec), 0.0f, 1.0f);
        UiSystem::AppendRect(outQuads, vpW * 0.5f - 120.0f, vpH - 126.0f, 240.0f, 14.0f, 0.06f, 0.08f, 0.12f, 0.90f);
        UiSystem::AppendRect(outQuads, vpW * 0.5f - 118.0f, vpH - 124.0f, 236.0f * ratio, 10.0f, 0.25f, 0.78f, 1.0f,
                             0.95f);
    }

    // 3. Top-Right CGUIRadarWindow (146x163 native at (vpW - 156, 8))
    if (settings.showMinimap)
    {
        const float rx = vpW - 156.0f;
        const float ry = 8.0f;
        const float mapX = rx + 31.0f;
        const float mapY = ry + 32.0f;
        constexpr float mapSize = 93.0f;
        if (snap.hasMinimapRadar && outQuads.size() < render::kMaxUiQuadInstances)
        {
            outQuads.push_back(render::UiQuadInstance{
                mapX, mapY, mapSize, mapSize, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.96f, 3u, 0u, 0u, 0u});
        }
        else
        {
            UiSystem::AppendRect(outQuads, mapX, mapY, mapSize, mapSize, 0.04f, 0.06f, 0.10f, 0.88f);
        }

        const float rcx = mapX + mapSize * 0.5f;
        const float rcy = mapY + mapSize * 0.5f;
        const float halfExtent = std::max(10.0f, snap.minimapWorldHalfExtent);
        const float scale = (mapSize * 0.47f) / halfExtent;
        if (snap.store != nullptr)
        {
            const world::ConstEntityColumns cols = snap.store->ConstColumns();
            const std::uint32_t entCount = snap.store->Count();
            for (std::uint32_t i = 0; i < entCount; ++i)
            {
                if ((cols.flags[i] & world::EntityFlag::LocalAvatar) != 0u ||
                    (cols.flags[i] & world::EntityFlag::Corpse) != 0u)
                {
                    continue;
                }
                const float dx = (cols.x[i] - snap.localPos.x) * scale;
                const float dy = -(cols.z[i] - snap.localPos.z) * scale;
                const float px = std::clamp(rcx + dx, mapX + 3.0f, mapX + mapSize - 3.0f);
                const float py = std::clamp(rcy + dy, mapY + 3.0f, mapY + mapSize - 3.0f);

                bool isParty = false;
                if (snap.endgame != nullptr)
                {
                    for (const world::PartyMemberState& pm : snap.endgame->PartyMembers())
                    {
                        if (pm.serial == cols.netSerial[i])
                        {
                            isParty = true;
                            break;
                        }
                    }
                }

                float dr = 0.25f;
                float dg = 0.92f;
                float db = 1.0f;
                if (isParty)
                {
                    dr = 0.20f;
                    dg = 0.58f;
                    db = 1.0f;
                }
                else if (cols.kind[i] == world::EntityKind::Monster)
                {
                    dr = 0.98f;
                    dg = 0.22f;
                    db = 0.22f;
                }
                else if (cols.kind[i] == world::EntityKind::Npc)
                {
                    dr = 1.0f;
                    dg = 0.84f;
                    db = 0.22f;
                }
                else if (cols.kind[i] == world::EntityKind::GuardTower || cols.kind[i] == world::EntityKind::Trap)
                {
                    dr = 1.0f;
                    dg = 0.52f;
                    db = 0.18f;
                }

                if (snap.targetUi.hasTarget && cols.netSerial[i] == snap.targetUi.serial)
                {
                    UiSystem::AppendRect(outQuads, px - 3.0f, py - 3.0f, 6.0f, 6.0f, 1.0f, 0.95f, 0.15f, 1.0f);
                }
                UiSystem::AppendRect(outQuads, px - 1.5f, py - 1.5f, 3.0f, 3.0f, dr, dg, db, 1.0f);
            }
        }

        // Quest objective minimap markers
        if (snap.rpg != nullptr)
        {
            std::size_t activeQuestIdx = 0u;
            for (const world::RpgQuestEntry& q : snap.rpg->Quests())
            {
                if (q.completed || activeQuestIdx >= 4u)
                {
                    continue;
                }
                const float angle = static_cast<float>((q.questIndex % 12u) * 30u) * 0.0174532925f;
                const float qx = std::clamp(rcx + std::cos(angle) * 30.0f, mapX + 4.0f, mapX + mapSize - 4.0f);
                const float qy = std::clamp(rcy + std::sin(angle) * 30.0f, mapY + 4.0f, mapY + mapSize - 4.0f);
                UiSystem::AppendRect(outQuads, qx - 3.0f, qy - 3.0f, 6.0f, 6.0f, 1.0f, 0.86f, 0.16f, 0.96f);
                UiSystem::AppendRect(outQuads, qx - 1.5f, qy - 1.5f, 3.0f, 3.0f, 0.12f, 0.10f, 0.02f, 1.0f);
                ++activeQuestIdx;
            }
        }

        // Nuclear bomb radar marker & "%2d %2d" coordinate label
        if (snap.wave11.nuclearMarker.active)
        {
            const NuclearBombMarkerUi& nm = snap.wave11.nuclearMarker;
            const float nmx = mapX + std::clamp(nm.mapNormX, 0.0f, 1.0f) * mapSize;
            const float nmy = mapY + std::clamp(nm.mapNormY, 0.0f, 1.0f) * mapSize;
            UiSystem::AppendRect(outQuads, nmx - 6.0f, nmy - 6.0f, 12.0f, 12.0f, 0.98f, 0.14f, 0.12f, 0.38f);
            UiSystem::AppendRect(outQuads, nmx - 3.5f, nmy - 3.5f, 7.0f, 7.0f, 1.0f, 0.24f, 0.18f, 0.94f);
            UiSystem::AppendRect(outQuads, nmx - 1.5f, nmy - 1.5f, 3.0f, 3.0f, 1.0f, 0.92f, 0.45f, 1.0f);
            if (!nm.coordLabel.empty())
            {
                const float clx = std::clamp(nmx + 4.0f, mapX + 2.0f, mapX + mapSize - 36.0f);
                const float cly = std::clamp(nmy - 9.0f, mapY + 2.0f, mapY + mapSize - 11.0f);
                UiSystem::AppendRect(outQuads, clx - 1.0f, cly - 1.0f, 36.0f, 10.0f, 0.18f, 0.03f, 0.03f, 0.86f);
                UiSystem::AppendText(outQuads, clx, cly, 5.0f, 8.0f, std::string_view(nm.coordLabel).substr(0, 6), 1.0f,
                                     0.86f, 0.72f, 1.0f);
            }
        }

        // Local player white dot + facing tick
        UiSystem::AppendRect(outQuads, rcx - 2.0f, rcy - 2.0f, 4.0f, 4.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        const float fx = std::sin(snap.localFacingRad);
        const float fy = -std::cos(snap.localFacingRad);
        for (int step = 1; step <= 3; ++step)
        {
            const float dist = static_cast<float>(step) * 2.5f;
            UiSystem::AppendRect(outQuads, rcx + fx * dist - 1.0f, rcy + fy * dist - 1.0f, 2.0f, 2.0f, 0.85f, 0.98f,
                                 1.0f, 0.95f);
        }

        // Overlay native radar frame Main(3, 0) + compass Main(3, 1)
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 3u, 0u, rx, ry, 146.0f, 163.0f))
        {
            UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::MinimapFrame, rx, ry, 146.0f,
                                          163.0f, 10.0f, 1.0f, 1.0f, 1.0f, 0.94f, 0.04f, 0.06f, 0.10f, 0.55f);
        }
        (void)AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 3u, 1u, mapX, mapY, mapSize, mapSize, 1.0f,
                           1.0f, 1.0f, 0.78f);

        // WorldMap toggle Main(3, 6/7/8) (24x24 at (rx+118, ry+109))
        if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Main, 3u, 6u, 7u, 8u, rx + 118.0f,
                                ry + 109.0f, 24.0f, 24.0f, UiHitKind::ToolbarToggle,
                                static_cast<std::uint32_t>(UiHotkey::ToggleWorldMap)))
        {
            DrawUiBtn(snap, outQuads, hitRects, rx + 118.0f, ry + 109.0f, 24.0f, 24.0f, "M", UiHitKind::ToolbarToggle,
                      static_cast<std::uint32_t>(UiHotkey::ToggleWorldMap), settings.showWorldMap, 0.14f, 0.18f,
                      0.28f);
        }

        // Zoom + / - Main(3, 19/20/21) & Main(3, 22/23/24) (16x16)
        if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Main, 3u, 19u, 20u, 21u, rx + 10.0f,
                                ry + 104.0f, 16.0f, 16.0f, UiHitKind::None, 0u))
        {
            DrawUiBtn(snap, outQuads, hitRects, rx + 10.0f, ry + 104.0f, 16.0f, 16.0f, "+", UiHitKind::None, 0u, false,
                      0.14f, 0.18f, 0.28f);
        }
        if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Main, 3u, 22u, 23u, 24u, rx + 10.0f,
                                ry + 122.0f, 16.0f, 16.0f, UiHitKind::None, 1u))
        {
            DrawUiBtn(snap, outQuads, hitRects, rx + 10.0f, ry + 122.0f, 16.0f, 16.0f, "-", UiHitKind::None, 1u, false,
                      0.14f, 0.18f, 0.28f);
        }

        char mapBuf[32]{};
        const int n = std::snprintf(mapBuf, sizeof(mapBuf), "MAP:%u", static_cast<unsigned>(snap.mapIndex));
        if (n > 0)
        {
            UiSystem::AppendText(outQuads, rx + 34.0f, ry + 147.0f, 5.5f, 8.5f, std::string_view(mapBuf, n), 0.92f,
                                 0.94f, 0.98f, 1.0f);
        }
    }

    // 4. Bottom Full-Width CGUIHotKeyBoard + CGUILinkWindow
    const float baseX = (vpW - 1024.0f) * 0.5f;
    const float baseY = vpH - 63.0f;
    if (vpW > 1024.0f)
    {
        const float wingW = baseX;
        const float innerW = std::min(wingW, 32.0f);
        const float outerW = wingW - innerW;
        if (outerW > 0.0f &&
            !AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 11u, 5u, 0.0f, baseY, outerW, 63.0f))
        {
            UiSystem::AppendRect(outQuads, 0.0f, baseY, outerW, 63.0f, 0.06f, 0.08f, 0.12f, 0.90f);
        }
        if (innerW > 0.0f && !AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 11u, 4u, baseX - innerW, baseY,
                                           innerW, 63.0f))
        {
            UiSystem::AppendRect(outQuads, baseX - innerW, baseY, innerW, 63.0f, 0.08f, 0.10f, 0.15f, 0.92f);
        }
        if (innerW > 0.0f && !AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 11u, 3u, baseX + 1024.0f,
                                           baseY, innerW, 63.0f))
        {
            UiSystem::AppendRect(outQuads, baseX + 1024.0f, baseY, innerW, 63.0f, 0.08f, 0.10f, 0.15f, 0.92f);
        }
        if (outerW > 0.0f && !AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 11u, 5u,
                                           baseX + 1024.0f + innerW, baseY, outerW, 63.0f))
        {
            UiSystem::AppendRect(outQuads, baseX + 1024.0f + innerW, baseY, outerW, 63.0f, 0.06f, 0.08f, 0.12f, 0.90f);
        }
    }
    if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 11u, 0u, baseX, baseY, 1024.0f, 63.0f))
    {
        UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, baseX, baseY, 1024.0f,
                                      63.0f, 8.0f, 1.0f, 1.0f, 1.0f, 0.94f, 0.04f, 0.05f, 0.09f, 0.88f);
    }

    // Bottom EXP fill Main(11, 1) + EXP frame Main(11, 2) (1024x11 at (baseX, vpH - 11))
    constexpr float expRatio = 0.0f;
    if (!AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::Main, 11u, 1u, baseX, vpH - 11.0f,
                             1024.0f * expRatio, 11.0f, 0.0f, 0.0f, expRatio, 1.0f))
    {
        UiSystem::AppendRect(outQuads, baseX, vpH - 11.0f, 1024.0f * expRatio, 11.0f, 0.88f, 0.72f, 0.22f, 0.92f);
    }
    if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 11u, 2u, baseX, vpH - 11.0f, 1024.0f, 11.0f))
    {
        UiSystem::AppendRect(outQuads, baseX, vpH - 11.0f, 1024.0f, 11.0f, 0.16f, 0.18f, 0.24f, 0.60f);
    }

    // 10-Slot F1-F10 Quick-Link Belt (CGUILinkWindow) docked directly above center
    const float lx = baseX + 272.0f;
    const float ly = baseY - 40.0f;
    {
        std::uint8_t activeBeltGuess = 0u;
        if (!hotbar.empty() && hotbar[0].label.size() >= 2u && hotbar[0].label[0] == 'B' &&
            hotbar[0].label[1] >= '1' && hotbar[0].label[1] <= '4')
        {
            activeBeltGuess = static_cast<std::uint8_t>(hotbar[0].label[1] - '1');
        }
        static constexpr const char* kBeltLabels[4]{"B1", "B2", "B3", "B4"};
        const float beltY = ly - 18.0f;
        for (std::uint32_t b = 0u; b < 4u; ++b)
        {
            DrawUiBtn(snap, outQuads, hitRects, lx + static_cast<float>(b) * 28.0f, beltY, 24.0f, 15.0f,
                      kBeltLabels[b], UiHitKind::HotbarBeltSelect, b, b == activeBeltGuess, 0.14f, 0.18f, 0.28f);
        }
    }
    if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 1u, 0u, lx, ly, 461.0f, 46.0f))
    {
        UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, lx, ly, 461.0f, 46.0f,
                                      8.0f, 1.0f, 1.0f, 1.0f, 0.94f, 0.04f, 0.05f, 0.09f, 0.88f);
    }
    (void)AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 1u, 1u, lx + 26.0f, ly + 35.0f, 408.0f, 11.0f);

    const std::size_t slotCount = std::min<std::size_t>(hotbar.size(), 10u);
    for (std::size_t j = 0; j < slotCount; ++j)
    {
        const float sx = lx + 24.0f + 44.0f * static_cast<float>(j);
        const float sy = ly + 4.0f;
        const bool hov = PointInRect(mx, my, sx, sy, 38.0f, 38.0f);
        if (hov)
        {
            UiSystem::AppendRect(outQuads, sx - 1.0f, sy - 1.0f, 40.0f, 40.0f, 0.95f, 0.84f, 0.30f, 0.90f);
        }
        if (snap.spriteAtlas == nullptr)
        {
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, sx, sy, 38.0f, 38.0f,
                                     1.0f, 1.0f, 1.0f, 0.96f, 0.10f, 0.13f, 0.20f, 0.94f);
        }
        if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
        {
            UiSystem::AppendIcon(outQuads, sx + 3.0f, sy + 3.0f, 32.0f, 32.0f,
                                 (hotbar[j].abilityId + static_cast<std::uint32_t>(j)) % snap.iconAtlasCount,
                                 snap.iconGridCols, snap.iconGridRows);
        }
        UiSystem::AppendText(outQuads, sx + 3.0f, sy + 2.5f, 5.2f, 7.5f, hotbar[j].label, 0.94f, 0.92f, 0.82f, 1.0f);
        if (hov)
        {
            UiItemTooltip skillTip{};
            skillTip.title = hotbar[j].label;
            skillTip.category = "HOTBAR SKILL";
            skillTip.lines.push_back(world::CombatSystem::FormatAbilityTooltip(hotbar[j].abilityId));
            hoveredTooltip = std::move(skillTip);
        }
        hitRects.push_back(UiHitRect{sx, sy, 38.0f, 38.0f, UiHitKind::HotbarSlot, static_cast<std::uint32_t>(j)});
        if (hotbar[j].cooldownRemainingSec > 0.0f)
        {
            const float totalCd = std::max(hotbar[j].cooldownTotalSec, hotbar[j].cooldownRemainingSec);
            const float frac = std::clamp(hotbar[j].cooldownRemainingSec / std::max(0.01f, totalCd), 0.0f, 1.0f);
            const float sweepH = 38.0f * frac;
            UiSystem::AppendRect(outQuads, sx, sy + (38.0f - sweepH), 38.0f, sweepH, 0.08f, 0.10f, 0.18f, 0.72f);
            UiSystem::AppendRect(outQuads, sx, sy + (38.0f - sweepH), 38.0f, 2.0f, 1.0f, 0.80f, 0.25f, 0.95f);
            char cdBuf[8]{};
            const int cdn = std::snprintf(cdBuf, sizeof(cdBuf), "%u",
                                          static_cast<unsigned>(std::ceil(hotbar[j].cooldownRemainingSec)));
            if (cdn > 0)
            {
                UiSystem::AppendText(outQuads, sx + 12.0f, sy + 20.0f, 7.0f, 10.0f, std::string_view(cdBuf, cdn),
                                     1.0f, 0.95f, 0.35f, 1.0f);
            }
        }
    }

    // Left combat/move/auto toggles: Main(12, 0..5) (32x32 at (baseX + 169 + i*33, baseY + 19))
    for (std::size_t i = 0u; i < 6u; ++i)
    {
        const float tx = baseX + 169.0f + static_cast<float>(i) * 33.0f;
        const float ty = baseY + 19.0f;
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 12u, i, tx, ty, 32.0f, 32.0f))
        {
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, tx, ty, 32.0f, 32.0f,
                                     1.0f, 1.0f, 1.0f, 0.90f, 0.10f, 0.14f, 0.22f, 0.85f);
        }
    }

    // Right Native Function Bar & Expandable SubKey Drawer
    {
        struct ToolbarEntry
        {
            const char* label;
            std::size_t spriteFrm;
            UiHotkey key;
            bool active;
        };
        const std::array<ToolbarEntry, 7> menuBar{{
            {"CHAR", 4u, UiHotkey::ToggleCharSheet, settings.showCharSheet},
            {"INV", 1u, UiHotkey::ToggleInventory, settings.showInventory},
            {"SKL", 5u, UiHotkey::ToggleSkillForce, settings.showSkillForce},
            {"QST", 10u, UiHotkey::ToggleQuestLog, settings.showQuestLog},
            {"GLD", 9u, UiHotkey::ToggleGuildWindow, settings.showGuildWindow},
            {"MAP", 2u, UiHotkey::ToggleWorldMap, settings.showWorldMap},
            {"MORE", 0u, UiHotkey::ToggleUtilityHub, settings.showUtilityHub},
        }};
        for (std::size_t i = 0u; i < menuBar.size(); ++i)
        {
            const ToolbarEntry& tb = menuBar[i];
            const float bx = baseX + 757.0f + static_cast<float>(i) * 35.0f;
            const float by = baseY + 19.0f;
            const float tint = tb.active ? 1.15f : 1.0f;
            if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Main, 13u, tb.spriteFrm,
                                    tb.spriteFrm, tb.spriteFrm, bx, by, 32.0f, 32.0f, UiHitKind::ToolbarToggle,
                                    static_cast<std::uint32_t>(tb.key), {}, 5.5f, 8.5f, tint, tint, tint, 1.0f))
            {
                DrawUiBtn(snap, outQuads, hitRects, bx, by, 32.0f, 32.0f, tb.label, UiHitKind::ToolbarToggle,
                          static_cast<std::uint32_t>(tb.key), tb.active, 0.14f, 0.18f, 0.28f);
            }
        }
        if (settings.showUtilityHub)
        {
            const std::array<ToolbarEntry, 4> drawerBar{{
                {"SHOP", 0u, UiHotkey::ToggleShop, settings.showShop},
                {"BANK", 0u, UiHotkey::ToggleBank, settings.showBank},
                {"UPG", 0u, UiHotkey::ToggleUpgrade, settings.showUpgrade},
                {"TRD", 0u, UiHotkey::ToggleTrade, settings.showTrade},
            }};
            const float frameX = baseX + 740.0f;
            const float frameY = baseY - 48.0f;
            if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Common, 12u, 5u, frameX, frameY, 216.0f, 36.0f))
            {
                UiSystem::AppendRect(outQuads, frameX, frameY, 216.0f, 36.0f, 0.04f, 0.06f, 0.10f, 0.88f);
            }
            float dx = frameX + 6.0f;
            const float dy = frameY + 6.0f;
            for (const ToolbarEntry& db : drawerBar)
            {
                DrawUiBtn(snap, outQuads, hitRects, dx, dy, 48.0f, 24.0f, db.label, UiHitKind::ToolbarToggle,
                          static_cast<std::uint32_t>(db.key), db.active, 0.14f, 0.18f, 0.28f);
                dx += 52.0f;
            }
        }
    }

    // 4b. CGUISkillForceQueue active buff/debuff strip
    if (!snap.wave8.skillForceQueue.empty())
    {
        const float qx = 14.0f;
        const float qy = 104.0f;
        const std::size_t qCount = std::min<std::size_t>(snap.wave8.skillForceQueue.size(), 12u);
        for (std::size_t qi = 0u; qi < qCount; ++qi)
        {
            const SkillForceQueueEntryUi& entry = snap.wave8.skillForceQueue[qi];
            const float sx = qx + static_cast<float>(qi) * 32.0f;
            const bool expiring = (entry.remainingSec <= 3.0f);
            const bool blinkDim = expiring && (std::fmod(std::max(0.0f, entry.remainingSec) * 4.0f, 1.0f) < 0.5f);
            const float alpha = blinkDim ? 0.42f : 0.96f;
            const float br = entry.isDebuff ? 0.95f : (expiring ? 1.0f : 0.28f);
            const float bg = entry.isDebuff ? 0.24f : (expiring ? 0.78f : 0.82f);
            const float bb = entry.isDebuff ? 0.24f : (expiring ? 0.22f : 0.98f);
            UiSystem::AppendRect(outQuads, sx - 1.0f, qy - 1.0f, 30.0f, 30.0f, br, bg, bb, alpha);
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, sx, qy, 28.0f, 28.0f,
                                     1.0f, 1.0f, 1.0f, alpha, 0.08f, 0.11f, 0.17f, alpha);
            if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
            {
                UiSystem::AppendIcon(outQuads, sx + 2.0f, qy + 2.0f, 24.0f, 24.0f,
                                     entry.iconIndex % snap.iconAtlasCount, snap.iconGridCols, snap.iconGridRows);
            }
            const float frac = std::clamp(entry.remainingSec / std::max(0.01f, entry.totalSec), 0.0f, 1.0f);
            UiSystem::AppendRect(outQuads, sx + 1.0f, qy + 24.0f, 26.0f * frac, 3.0f, br, bg, bb, alpha);
            char secBuf[8]{};
            const int sn = std::snprintf(secBuf, sizeof(secBuf), "%u",
                                         static_cast<unsigned>(std::ceil(std::max(0.0f, entry.remainingSec))));
            if (sn > 0)
            {
                UiSystem::AppendText(outQuads, sx + 3.0f, qy + 3.0f, 5.5f, 8.0f, std::string_view(secBuf, sn), 1.0f,
                                     expiring ? 0.85f : 0.98f, expiring ? 0.25f : 1.0f, alpha);
            }
            hitRects.push_back(UiHitRect{sx, qy, 28.0f, 28.0f, UiHitKind::SkillQueueCancel, entry.slotIndex});
            if (PointInRect(mx, my, sx, qy, 28.0f, 28.0f))
            {
                UiItemTooltip tip{};
                tip.title = entry.name.empty() ? std::format("BUFF #{}", entry.abilityId) : entry.name;
                tip.category = entry.isDebuff ? "ACTIVE DEBUFF" : "ACTIVE BUFF";
                tip.lines.push_back(std::format("REMAINING: {:.1f}s / {:.1f}s", std::max(0.0f, entry.remainingSec),
                                                std::max(0.01f, entry.totalSec)));
                tip.lines.push_back("CLICK TO CANCEL");
                hoveredTooltip = std::move(tip);
            }
        }
    }

    // 4c. CGUIAuxiliaryEquipmentBoard charm/amulet HUD strip
    if (!snap.wave8.auxSlots.empty())
    {
        const float ax = lx + 124.0f;
        const float ay = ly - 50.0f;
        const std::size_t auxCount = std::min<std::size_t>(snap.wave8.auxSlots.size(), 8u);
        for (std::size_t ai = 0u; ai < auxCount; ++ai)
        {
            const AuxiliaryEquipSlotUi& slot = snap.wave8.auxSlots[ai];
            const float sx = ax + static_cast<float>(ai) * 32.0f;
            const bool hov = PointInRect(mx, my, sx, ay, 28.0f, 28.0f);
            const float br = hov ? 0.98f : (slot.active ? 0.32f : 0.35f);
            const float bg = hov ? 0.88f : (slot.active ? 0.90f : 0.40f);
            const float bb = hov ? 0.32f : (slot.active ? 0.48f : 0.52f);
            UiSystem::AppendRect(outQuads, sx - 1.0f, ay - 1.0f, 30.0f, 30.0f, br, bg, bb, 0.92f);
            UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, sx, ay, 28.0f, 28.0f,
                                     1.0f, 1.0f, 1.0f, 0.95f, 0.09f, 0.12f, 0.18f, 0.92f);
            if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
            {
                UiSystem::AppendIcon(outQuads, sx + 2.0f, ay + 2.0f, 24.0f, 24.0f,
                                     slot.iconIndex % snap.iconAtlasCount, snap.iconGridCols, snap.iconGridRows);
            }
            const std::string_view shortLbl =
                slot.label.empty() ? std::string_view("AUX") : std::string_view(slot.label).substr(0, 4);
            UiSystem::AppendText(outQuads, sx + 2.0f, ay + 3.0f, 5.0f, 7.5f, shortLbl, 0.95f, 0.94f, 0.84f, 1.0f);
            if (slot.remainingSec > 0.0f)
            {
                char auxBuf[8]{};
                const int an = std::snprintf(auxBuf, sizeof(auxBuf), "%u",
                                             static_cast<unsigned>(std::ceil(slot.remainingSec)));
                if (an > 0)
                {
                    UiSystem::AppendText(outQuads, sx + 3.0f, ay + 17.0f, 5.0f, 7.5f, std::string_view(auxBuf, an),
                                         0.75f, 0.98f, 0.78f, 1.0f);
                }
            }
            hitRects.push_back(UiHitRect{sx, ay, 28.0f, 28.0f, UiHitKind::AuxEquipSlot, slot.slotIndex});
            if (hov)
            {
                UiItemTooltip tip{};
                tip.title = slot.label.empty() ? std::format("AUX SLOT #{}", static_cast<unsigned>(slot.slotIndex))
                                               : slot.label;
                tip.category = slot.active ? "AUXILIARY CHARM (ACTIVE)" : "AUXILIARY CHARM";
                tip.lines.push_back(std::format("ITEM ID: {}", slot.itemId));
                if (slot.remainingSec > 0.0f)
                {
                    tip.lines.push_back(std::format("REMAINING: {:.1f}s", slot.remainingSec));
                }
                hoveredTooltip = std::move(tip);
            }
        }
    }

    // 5. Bottom-Left CGUIChatWindow at (10, vpH - 235)
    {
        constexpr float cx = 10.0f;
        const float cyWin = vpH - 235.0f;
        constexpr float cw = 360.0f;
        constexpr float ch = 166.0f;
        UiSystem::AppendRect(outQuads, cx, cyWin, cw, ch, 3.0f / 255.0f, 3.0f / 255.0f, 3.0f / 255.0f,
                             96.0f / 255.0f);
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 2u, 0u, cx, cyWin, cw, 22.0f))
        {
            UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowHeader, cx, cyWin, cw,
                                          22.0f, 6.0f, 1.0f, 1.0f, 1.0f, 0.90f, 0.06f, 0.09f, 0.14f, 0.85f);
        }
        static constexpr const char* kChatTabs[7]{"ALL", "NOR", "PTY", "GLD", "WHS", "SYS", "RCE"};
        for (std::uint8_t ct = 0u; ct < 7u; ++ct)
        {
            const std::size_t tabFrm = (ct == settings.activeChatTab) ? 6u : 5u;
            const float tabX = cx + 4.0f + static_cast<float>(ct) * 50.0f;
            const float tabY = cyWin + 3.0f;
            if (!AppendSpriteButton(outQuads, hitRects, snap, render::UiSpriteSheet::Main, 2u, tabFrm, 6u, 6u, tabX,
                                    tabY, 46.0f, 16.0f, UiHitKind::ChatTab, ct, kChatTabs[ct], 5.2f, 8.0f))
            {
                DrawUiBtn(snap, outQuads, hitRects, tabX, tabY, 46.0f, 16.0f, kChatTabs[ct], UiHitKind::ChatTab, ct,
                          ct == settings.activeChatTab, 0.12f, 0.16f, 0.24f);
            }
        }

        const auto chatMatchesTab = [&](std::uint8_t chIdx) noexcept -> bool
        {
            switch (settings.activeChatTab)
            {
            case 1u: return chIdx <= 1u;
            case 2u: return chIdx == 2u;
            case 3u: return chIdx == 3u;
            case 4u: return chIdx == 4u;
            case 5u: return chIdx == 5u;
            case 6u: return chIdx == 6u;
            default: return true;
            }
        };
        std::array<std::size_t, 6> matchedIndices{};
        std::size_t matchedCount = 0u;
        for (std::size_t i = chatHistory.size(); i > 0u && matchedCount < matchedIndices.size(); --i)
        {
            if (chatMatchesTab(chatHistory[i - 1u].channel))
            {
                matchedIndices[matchedCount++] = i - 1u;
            }
        }
        float msgY = cyWin + 26.0f;
        for (std::size_t k = matchedCount; k > 0u; --k)
        {
            const ChatLogLine& line = chatHistory[matchedIndices[k - 1u]];
            const std::string formatted = line.sender.empty() ? line.text : (line.sender + ": " + line.text);
            UiSystem::AppendText(outQuads, cx + 8.0f, msgY, 6.0f, 9.0f, std::string_view(formatted).substr(0, 52),
                                 0.92f, 0.94f, 0.98f, 0.95f);
            msgY += 18.0f;
        }

        const float inputY = cyWin + ch - 24.0f;
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 2u, 1u, cx, inputY, cw, 24.0f))
        {
            UiSystem::AppendRect(outQuads, cx, inputY, cw, 24.0f, 0.08f, 0.11f, 0.16f, 0.86f);
        }
        if (chatInputFocused)
        {
            const std::string draft = "> " + snap.chatDraft + "_";
            UiSystem::AppendText(outQuads, cx + 8.0f, inputY + 7.0f, 6.0f, 9.0f, std::string_view(draft).substr(0, 54),
                                 1.0f, 0.95f, 0.55f, 1.0f);
        }
        hitRects.push_back(UiHitRect{cx, inputY, cw, 24.0f, UiHitKind::ChatInputBox, 0});
    }

    // 6. Top-Center Target Plate (CGUISelectedMobInfoWin: Main(9, 0) 232x98 + Main(9, 1) 156x8)
    if (snap.wave9.targetBoard.valid)
    {
        const TargetBoardStateUi& tb = snap.wave9.targetBoard;
        const float tx = (vpW - 232.0f) * 0.5f;
        constexpr float ty = 10.0f;
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 9u, 0u, tx, ty, 232.0f, 98.0f))
        {
            UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, tx, ty, 232.0f,
                                          98.0f, 8.0f, 1.0f, 1.0f, 1.0f, 0.95f, 0.04f, 0.06f, 0.10f, 0.88f);
        }
        const char* raceTag = "NPC";
        float rr = 0.72f;
        float rg = 0.74f;
        float rb = 0.80f;
        switch (tb.raceCode)
        {
        case 0u: raceTag = "BEL"; rr = 0.24f; rg = 0.62f; rb = 0.98f; break;
        case 1u: raceTag = "COR"; rr = 0.78f; rg = 0.34f; rb = 0.96f; break;
        case 2u: raceTag = "ACC"; rr = 0.96f; rg = 0.54f; rb = 0.20f; break;
        default: break;
        }
        UiSystem::AppendText(outQuads, tx + 10.0f, ty + 6.0f, 5.2f, 8.0f, raceTag, rr, rg, rb, 1.0f);
        const std::string gradeTag = std::format("G{}", static_cast<unsigned>(tb.pvpGrade));
        UiSystem::AppendText(outQuads, tx + 34.0f, ty + 6.0f, 5.2f, 8.0f, std::string_view(gradeTag).substr(0, 3),
                             0.95f, 0.82f, 0.30f, 1.0f);

        const std::string tlabel = tb.name.empty() ? std::format("TARGET #{}", tb.serial) : tb.name;
        UiSystem::AppendText(outQuads, tx + 60.0f, ty + 6.0f, 5.5f, 8.5f, std::string_view(tlabel).substr(0, 20), 1.0f,
                             0.86f, 0.36f, 1.0f);
        const float tRatio = std::clamp(tb.hpRatio, 0.0f, 1.0f);
        const unsigned tPct = static_cast<unsigned>(tRatio * 100.0f + 0.5f);
        UiSystem::AppendText(outQuads, tx + 194.0f, ty + 6.0f, 5.5f, 8.5f, std::format("{}%", tPct), 0.98f, 0.96f,
                             0.82f, 1.0f);

        if (!AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::Main, 9u, 1u, tx + 39.0f, ty + 19.0f,
                                 156.0f * tRatio, 8.0f, 0.0f, 0.0f, tRatio, 1.0f))
        {
            UiSystem::AppendRect(outQuads, tx + 39.0f, ty + 19.0f, 156.0f, 8.0f, 0.12f, 0.13f, 0.16f, 0.95f);
            UiSystem::AppendRect(outQuads, tx + 39.0f, ty + 19.0f, 156.0f * tRatio, 8.0f, 0.92f, 0.22f, 0.20f, 0.95f);
        }

        if (!tb.buffEffectIds.empty())
        {
            const std::size_t buffCount = std::min<std::size_t>(tb.buffEffectIds.size(), 9u);
            for (std::size_t bi = 0u; bi < buffCount; ++bi)
            {
                const std::uint16_t effId = tb.buffEffectIds[bi];
                const float bx = tx + 16.0f + static_cast<float>(bi) * 22.0f;
                const float by = ty + 40.0f;
                const bool isDebuff = (effId >= 0x8000u);
                UiSystem::AppendRect(outQuads, bx - 1.0f, by - 1.0f, 20.0f, 20.0f, isDebuff ? 0.95f : 0.28f,
                                     isDebuff ? 0.24f : 0.80f, isDebuff ? 0.24f : 0.98f, 0.95f);
                UiSystem::AppendSkinQuad(outQuads, snap.skinAtlas, render::UiSkinPart::SlotFrame, bx, by, 18.0f, 18.0f,
                                         1.0f, 1.0f, 1.0f, 0.95f, 0.08f, 0.11f, 0.17f, 0.94f);
                if (snap.hasIconAtlas && snap.iconAtlasCount > 0u)
                {
                    const PackedIconCellUi cell = UiSystem::ResolvePackedIconCell(static_cast<std::uint32_t>(effId));
                    const std::uint32_t iconIdx =
                        cell.valid ? (cell.cellIndex % snap.iconAtlasCount) : (effId % snap.iconAtlasCount);
                    UiSystem::AppendIcon(outQuads, bx + 1.0f, by + 1.0f, 16.0f, 16.0f, iconIdx, snap.iconGridCols,
                                         snap.iconGridRows);
                }
            }
        }
    }
    else if (snap.targetUi.hasTarget)
    {
        const float tx = (vpW - 232.0f) * 0.5f;
        constexpr float ty = 10.0f;
        if (!AppendSprite(outQuads, snap, render::UiSpriteSheet::Main, 9u, 0u, tx, ty, 232.0f, 98.0f))
        {
            UiSystem::AppendSkinNineSlice(outQuads, snap.skinAtlas, render::UiSkinPart::WindowFrame, tx, ty, 232.0f,
                                          98.0f, 8.0f, 1.0f, 1.0f, 1.0f, 0.94f, 0.04f, 0.06f, 0.10f, 0.86f);
        }
        const std::string tlabel =
            snap.targetUi.label.empty() ? std::format("TARGET #{}", snap.targetUi.serial) : snap.targetUi.label;
        UiSystem::AppendText(outQuads, tx + 16.0f, ty + 6.0f, 5.5f, 8.5f, std::string_view(tlabel).substr(0, 24), 1.0f,
                             0.82f, 0.32f, 1.0f);
        const float tRatio = std::clamp(snap.targetUi.hpRatio, 0.0f, 1.0f);
        const unsigned tPct = static_cast<unsigned>(tRatio * 100.0f + 0.5f);
        UiSystem::AppendText(outQuads, tx + 194.0f, ty + 6.0f, 5.5f, 8.5f, std::format("{}%", tPct), 0.98f, 0.96f,
                             0.82f, 1.0f);
        if (!AppendSpriteSubRect(outQuads, snap, render::UiSpriteSheet::Main, 9u, 1u, tx + 39.0f, ty + 19.0f,
                                 156.0f * tRatio, 8.0f, 0.0f, 0.0f, tRatio, 1.0f))
        {
            UiSystem::AppendRect(outQuads, tx + 39.0f, ty + 19.0f, 156.0f, 8.0f, 0.12f, 0.13f, 0.16f, 0.95f);
            UiSystem::AppendRect(outQuads, tx + 39.0f, ty + 19.0f, 156.0f * tRatio, 8.0f, 0.92f, 0.22f, 0.20f, 0.95f);
        }
    }

    // 7. CChatBubble overhead chat bubbles (RF_Online_415.bin.c sub_44CB40: 6000ms TTL, channel ARGB, actorState offset)
    if (!snap.wave9.chatBubbles.empty())
    {
        constexpr float kChatBubbleTtlMs = 6000.0f;
        std::size_t fallbackStack = 0u;
        for (const ChatBubbleUi& bubble : snap.wave9.chatBubbles)
        {
            if (bubble.remainingMs <= 0.0f || bubble.text.empty() || outQuads.size() + 4u >= render::kMaxUiQuadInstances)
            {
                continue;
            }
            float worldOffsetY = 26.0f;
            float screenStateOffsetY = 0.0f;
            switch (bubble.actorState)
            {
            case 1u:
                worldOffsetY = 20.0f;
                screenStateOffsetY = 8.0f;
                break;
            case 2u:
                worldOffsetY = 34.0f;
                screenStateOffsetY = -14.0f;
                break;
            default:
                break;
            }

            float bx = vpW * 0.5f;
            float by = vpH * 0.34f + screenStateOffsetY - static_cast<float>(fallbackStack) * 24.0f;
            bool projected = false;
            if (snap.store != nullptr && bubble.entitySerial != 0u)
            {
                const world::ConstEntityColumns cols = snap.store->ConstColumns();
                const std::uint32_t total = snap.store->Count();
                for (std::uint32_t idx = 0u; idx < total; ++idx)
                {
                    if (cols.netSerial[idx] == bubble.entitySerial)
                    {
                        projected = ProjectWorldToScreen({cols.x[idx], cols.y[idx] + worldOffsetY, cols.z[idx]},
                                                         snap.viewProj, snap.viewportWidth, snap.viewportHeight, bx,
                                                         by);
                        break;
                    }
                }
                if (!projected && total > 0u)
                {
                    continue;
                }
            }
            if (!projected)
            {
                ++fallbackStack;
            }

            const std::uint32_t argb = UiSystem::ResolveChatBubbleColorArgb(bubble.channel);
            const float clampedMs = std::clamp(bubble.remainingMs, 0.0f, kChatBubbleTtlMs);
            const float fade = (clampedMs < 1000.0f) ? (clampedMs / 1000.0f) : 1.0f;
            const float cr = static_cast<float>((argb >> 16u) & 0xFFu) / 255.0f;
            const float cg = static_cast<float>((argb >> 8u) & 0xFFu) / 255.0f;
            const float cb = static_cast<float>(argb & 0xFFu) / 255.0f;
            const float ca = (static_cast<float>((argb >> 24u) & 0xFFu) / 255.0f) * fade;

            const std::string_view clipped = std::string_view(bubble.text).substr(0, 48);
            const float bw = std::max(44.0f, static_cast<float>(clipped.size()) * 6.0f + 14.0f);
            constexpr float bh = 18.0f;
            const float brx = std::clamp(bx - bw * 0.5f, 4.0f, std::max(4.0f, vpW - bw - 4.0f));
            const float bry = std::clamp(by - bh, 4.0f, std::max(4.0f, vpH - bh - 4.0f));

            UiSystem::AppendRect(outQuads, brx - 1.0f, bry - 1.0f, bw + 2.0f, bh + 2.0f, cr, cg, cb, ca * 0.72f);
            UiSystem::AppendRect(outQuads, brx, bry, bw, bh, 0.04f, 0.06f, 0.10f, 0.84f * fade);
            UiSystem::AppendText(outQuads, brx + 7.0f, bry + 5.0f, 6.0f, 8.5f, clipped, cr, cg, cb, ca);
        }
    }
    if (!snap.controlsHint.empty())
    {
        UiSystem::AppendText(outQuads, vpW - 560.0f, vpH - 76.0f, 5.5f, 8.5f, snap.controlsHint, 0.72f, 0.82f, 0.90f,
                             0.88f);
    }
}
} // namespace detail

// Quest objective map/spawn list filter for minimap markers (RF_Online_415.bin.c sub_5E1440 .c:389077, sub_5E1570 .c:389122).
std::vector<QuestMapMarkerEntry> FilterQuestMarkersByMap(std::span<const QuestMapMarkerEntry> markers,
                                                         std::uint32_t mapId)
{
    std::vector<QuestMapMarkerEntry> filtered;
    for (const QuestMapMarkerEntry& m : markers)
    {
        if (m.mapId == mapId)
        {
            filtered.push_back(m);
        }
    }
    return filtered;
}
} // namespace synaptix::ui
