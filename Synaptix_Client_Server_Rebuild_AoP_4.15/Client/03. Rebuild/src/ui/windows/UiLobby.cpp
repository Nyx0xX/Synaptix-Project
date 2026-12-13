#include "ui/UiSystem.h"
#include "ui/windows/UiDrawHelpers.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace synaptix::ui
{
// Character & guild name validation + reserved-word filter (RF_Online_415.bin.c sub_7499E0).
bool UiSystem::ValidateCharacterOrGuildName(std::string_view name, std::string* outReason)
{
    const auto fail = [&](std::string_view reason) -> bool
    {
        if (outReason != nullptr)
        {
            outReason->assign(reason);
        }
        return false;
    };

    if (name.empty())
    {
        return fail("Name cannot be empty");
    }
    if (name.size() > 16u)
    {
        return fail("Name exceeds 16 characters");
    }

    char upperBuf[16]{};
    for (std::size_t i = 0; i < name.size(); ++i)
    {
        const unsigned char ch = static_cast<unsigned char>(name[i]);
        if (ch < 0x20u || ch == 0x7Fu)
        {
            return fail("Name contains control characters");
        }
        if (ch == '[' || ch == ']')
        {
            return fail("Name contains reserved token []");
        }
        upperBuf[i] = static_cast<char>(std::toupper(ch));
    }

    const std::string_view upper(upperBuf, name.size());
    static constexpr std::array<std::string_view, 5> kReservedTokens{
        "GM", "X2", "GAMEMASTER", "ODIN", "RISINGFORCE"};
    for (const std::string_view token : kReservedTokens)
    {
        if (upper.find(token) != std::string_view::npos)
        {
            return fail("Name contains reserved token");
        }
    }

    if (outReason != nullptr)
    {
        outReason->clear();
    }
    return true;
}

std::uint32_t CharCreateForm::PackBaseShape() const noexcept
{
    // Matches RF_Online_415.bin.c sub_55B430 nibble packing.
    std::uint32_t packed = 0;
    packed |= static_cast<std::uint32_t>(armorPart & 0x0Fu) << 0;
    packed |= static_cast<std::uint32_t>(pantsPart & 0x0Fu) << 4;
    packed |= static_cast<std::uint32_t>(glovePart & 0x0Fu) << 8;
    packed |= static_cast<std::uint32_t>(bootPart & 0x0Fu) << 12;
    packed |= static_cast<std::uint32_t>(hairIndex & 0x0Fu) << 16;
    packed |= static_cast<std::uint32_t>(faceIndex & 0x0Fu) << 20;
    return packed;
}

bool CharCreateForm::IsValid() const noexcept
{
    return slotIndex < 3u && raceSexCode <= 4u && !classCode.empty() &&
           UiSystem::ValidateCharacterOrGuildName(name);
}

void UiSystem::BuildLobbyQuads(const HudSnapshot& snap, std::vector<render::UiQuadInstance>& out) const
{
    const float fw = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportWidth));
    const float fh = static_cast<float>(std::max<std::uint32_t>(1, snap.viewportHeight));
    const float mx = snap.pointer.mouseX;
    const float my = snap.pointer.mouseY;

    const auto drawBtn = [&](float x, float y, float w, float h, std::string_view label, UiHitKind kind,
                             std::uint32_t param, float br, float bg, float bb)
    {
        const bool hov = detail::PointInRect(mx, my, x, y, w, h);
        const bool pressed = hov && snap.pointer.lmbDown;
        AppendRect(out, x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, hov ? 0.95f : 0.42f, hov ? 0.84f : 0.52f,
                   hov ? 0.35f : 0.68f, 0.95f);
        const render::UiSkinPart btnPart = pressed ? render::UiSkinPart::ButtonPressed
                                                   : (hov ? render::UiSkinPart::ButtonHover
                                                          : render::UiSkinPart::ButtonNormal);
        AppendSkinNineSlice(out, snap.skinAtlas, btnPart, x, y, w, h, 6.0f, 1.0f, 1.0f, 1.0f, 0.96f,
                            hov ? br + 0.08f : br, hov ? bg + 0.08f : bg, hov ? bb + 0.10f : bb, 0.96f);
        const float tw = MeasureTextWidth(label, 6.5f, 10.0f);
        const float tx = x + std::max(6.0f, (w - tw) * 0.5f);
        AppendText(out, tx, y + (h - 10.0f) * 0.5f, 6.5f, 10.0f, label, 0.98f, 0.98f, 1.0f, 1.0f);
        hitRects_.push_back(UiHitRect{x, y, w, h, kind, param});
    };

    const auto drawSprBtn = [&](render::UiSpriteSheet sheet, std::size_t act, std::size_t frmN, std::size_t frmH,
                                std::size_t frmP, float x, float y, float w, float h, UiHitKind kind,
                                std::uint32_t param, std::string_view label, std::string_view fallbackLabel,
                                float fontW = 6.0f, float fontH = 9.0f, float tintR = 1.0f, float tintG = 1.0f,
                                float tintB = 1.0f, float tintA = 1.0f)
    {
        if (!detail::AppendSpriteButton(out, hitRects_, snap, sheet, act, frmN, frmH, frmP, x, y, w, h, kind, param,
                                        label, fontW, fontH, tintR, tintG, tintB, tintA))
        {
            drawBtn(x, y, w, h, fallbackLabel.empty() ? label : fallbackLabel, kind, param, 0.16f, 0.24f, 0.36f);
        }
    };

    const auto drawPanelFallback = [&](float x, float y, float w, float h, float alpha)
    {
        AppendRect(out, x - 1.5f, y - 1.5f, w + 3.0f, h + 3.0f, 0.45f, 0.58f, 0.78f, 0.55f);
        AppendSkinNineSlice(out, snap.skinAtlas, render::UiSkinPart::LoginPanel, x, y, w, h, 14.0f, 1.0f, 1.0f, 1.0f,
                            alpha, 0.04f, 0.06f, 0.11f, 0.80f);
    };

    const auto drawTitleLogo = [&](float maxW, float yPos)
    {
        if (snap.hasTitleLogo)
        {
            const float logoW = std::min(fw * 0.48f, maxW);
            const float logoH = logoW * (850.0f / 1600.0f);
            const float logoY = (yPos < 0.0f) ? std::max(24.0f, fh * 0.36f - logoH * 0.5f) : yPos;
            out.push_back(render::UiQuadInstance{(fw - logoW) * 0.5f, logoY, logoW, logoH, 0.0f, 0.0f, 1.0f, 1.0f,
                                                 1.0f, 1.0f, 1.0f, 1.0f, 7u, 0u, 0u, 0u});
            return;
        }
        const std::string_view bannerTitle = "REFORGED FAITH ONLINE";
        const float titleW = MeasureTextWidth(bannerTitle, 11.0f, 16.0f);
        const float bw = std::max(380.0f, titleW + 48.0f);
        const float bnx = (fw - bw) * 0.5f;
        const float bny = (yPos < 0.0f) ? std::max(32.0f, fh * 0.25f) : yPos;
        AppendRect(out, bnx, bny, bw, 40.0f, 0.04f, 0.06f, 0.11f, 0.68f);
        AppendRect(out, bnx, bny + 39.0f, bw, 1.5f, 0.85f, 0.72f, 0.30f, 0.90f);
        AppendText(out, bnx + (bw - titleW) * 0.5f, bny + 11.0f, 11.0f, 16.0f, bannerTitle, 0.98f, 0.88f, 0.45f, 1.0f);
    };

    const auto drawCenteredText = [&](float x, float y, float w, float h, float cw, float ch, std::string_view txt,
                                      float r, float g, float b, float a)
    {
        const float tw = MeasureTextWidth(txt, cw, ch);
        AppendText(out, x + std::max(2.0f, (w - tw) * 0.5f), y + (h - ch) * 0.5f, cw, ch, txt, r, g, b, a);
    };

    if (screen_ == UiScreen::Splash)
    {
        // GP0_TITLE: pure black full-screen background + centered System/ccrlogo.dds (textured == 8u, 760x190)
        AppendRect(out, 0.0f, 0.0f, fw, fh, 0.0f, 0.0f, 0.0f, 1.0f);
        if (snap.hasIntroLogo)
        {
            const float logoW = std::min(760.0f, fw * 0.72f);
            const float logoH = logoW * (190.0f / 760.0f);
            out.push_back(render::UiQuadInstance{(fw - logoW) * 0.5f, (fh - logoH) * 0.5f, logoW, logoH, 0.0f, 0.0f,
                                                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 8u, 0u, 0u, 0u});
        }
        else
        {
            const std::string_view splashTitle = "REFORGED FAITH ONLINE";
            const float titleW = MeasureTextWidth(splashTitle, 14.0f, 20.0f);
            AppendText(out, (fw - titleW) * 0.5f, fh * 0.45f, 14.0f, 20.0f, splashTitle, 0.98f, 0.88f, 0.45f, 1.0f);
        }
        const std::string_view splashHint = "PRESS ANY KEY OR CLICK TO SKIP";
        const float hintW = MeasureTextWidth(splashHint, 6.5f, 9.5f);
        AppendText(out, (fw - hintW) * 0.5f, fh - 48.0f, 6.5f, 9.5f, splashHint, 0.78f, 0.84f, 0.92f, 0.88f);
        hitRects_.push_back(UiHitRect{0.0f, 0.0f, fw, fh, UiHitKind::LoginSubmit, 0});
        return;
    }

    if (screen_ == UiScreen::BootLoading)
    {
        // CGUILoadingWindow (RF_Online_415.bin.c sub_73A8D0): pure full-screen loading.spr ONLY (no bar or overlaid text).
        if (snap.hasBootLoading)
        {
            out.push_back(
                render::UiQuadInstance{0.0f, 0.0f, fw, fh, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 6u, 0u, 0u, 0u});
        }
        else
        {
            AppendRect(out, 0.0f, 0.0f, fw, fh, 0.02f, 0.03f, 0.06f, 1.0f);
        }
        return;
    }

    if (screen_ == UiScreen::LobbyMenu)
    {
        drawTitleLogo(820.0f, -1.0f);

        const float boxW = 256.0f;
        const float boxH = 156.0f;
        const float bx = (fw - boxW) * 0.5f;
        const float by = (fh - boxH) * 0.90f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 6u, 0u, bx, by, boxW, boxH, 1.0f, 1.0f, 1.0f,
                                  0.94f))
        {
            drawPanelFallback(bx, by, boxW, boxH, 0.94f);
        }

        struct LobbyMenuItem
        {
            const char* label;
            UiHitKind hit;
        };
        static constexpr std::array<LobbyMenuItem, 3> kItems{{
            {"START", UiHitKind::LoginSubmit},
            {"CREDITS", UiHitKind::LobbyCreditsToggle},
            {"EXIT", UiHitKind::LoginQuit},
        }};
        const float btnX = bx + (boxW - 210.0f) * 0.5f;
        for (std::size_t i = 0u; i < kItems.size(); ++i)
        {
            const float btnY = by + 30.0f + static_cast<float>(i) * 38.0f;
            drawSprBtn(render::UiSpriteSheet::Common, 0u, 6u, 7u, 8u, btnX, btnY, 210.0f, 26.0f, kItems[i].hit, 0u,
                       kItems[i].label, kItems[i].label, 6.5f, 9.5f);
        }

        if (snap.loginUi != nullptr && !snap.loginUi->statusText.empty())
        {
            const std::string_view st = std::string_view(snap.loginUi->statusText).substr(0, 64);
            const float sw = MeasureTextWidth(st, 6.0f, 9.0f);
            AppendText(out, (fw - sw) * 0.5f, by + boxH + 10.0f, 6.0f, 9.0f, st, 1.0f, 0.78f, 0.42f, 1.0f);
        }
    }
    else if (screen_ == UiScreen::Login)
    {
        const float boxW = 380.0f;
        const float boxH = 260.0f;
        const float bx = (fw - boxW) * 0.5f;
        const float by = std::max(96.0f, fh - 296.0f);
        drawTitleLogo(680.0f, 20.0f);

        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 7u, 0u, bx, by, boxW, boxH, 1.0f, 1.0f, 1.0f,
                                  0.96f))
        {
            drawPanelFallback(bx, by, boxW, boxH, 0.92f);
        }
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 7u, 2u, bx + 12.0f, by + 10.0f, 356.0f,
                                  28.0f))
        {
            AppendRect(out, bx + 12.0f, by + 10.0f, 356.0f, 28.0f, 0.12f, 0.16f, 0.24f, 0.95f);
        }
        drawCenteredText(bx + 12.0f, by + 10.0f, 356.0f, 28.0f, 7.5f, 11.0f, "ACCOUNT LOGIN", 0.96f, 0.86f, 0.36f,
                         1.0f);

        const LoginUiState defaultLogin{};
        const LoginUiState& l = (snap.loginUi != nullptr) ? *snap.loginUi : defaultLogin;
        const std::string srv = std::format("SERVER: {}:{}", l.host, l.port);
        AppendText(out, bx + 22.0f, by + 44.0f, 6.0f, 9.0f, srv, 0.74f, 0.88f, 0.98f, 1.0f);

        const auto drawField = [&](float fy, std::string_view label, std::string_view val, bool active, UiHitKind kind)
        {
            AppendText(out, bx + 22.0f, fy, 6.0f, 9.0f, label, 0.86f, 0.90f, 0.96f, 1.0f);
            const float fx = bx + 22.0f;
            const float fwField = boxW - 44.0f;
            if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Common, 0u, 6u, fx, fy + 13.0f, fwField, 28.0f,
                                      active ? 1.0f : 0.84f, active ? 0.92f : 0.86f, active ? 0.64f : 0.92f, 0.96f))
            {
                if (active)
                {
                    AppendRect(out, fx - 1.5f, fy + 11.5f, fwField + 3.0f, 31.0f, 0.95f, 0.80f, 0.25f, 0.95f);
                }
                AppendRect(out, fx, fy + 13.0f, fwField, 28.0f, 0.08f, 0.11f, 0.17f, 0.94f);
            }
            const std::string disp = active ? (std::string(val) + "_") : std::string(val);
            AppendText(out, fx + 8.0f, fy + 22.0f, 7.0f, 10.5f, disp, 0.98f, 0.98f, 1.0f, 1.0f);
            hitRects_.push_back(UiHitRect{fx, fy + 13.0f, fwField, 28.0f, kind, 0});
        };
        drawField(by + 60.0f, "USERNAME:", l.username, l.activeField == 0, UiHitKind::LoginFieldUser);
        drawField(by + 108.0f, "PASSWORD:", l.passwordMasked, l.activeField == 1, UiHitKind::LoginFieldPass);

        if (!l.statusText.empty())
        {
            AppendText(out, bx + 22.0f, by + 158.0f, 5.8f, 8.8f, std::string_view(l.statusText).substr(0, 50), 1.0f,
                       0.55f, 0.40f, 1.0f);
        }
        drawSprBtn(render::UiSpriteSheet::Common, 1u, 0u, 1u, 2u, bx + 22.0f, by + 186.0f, 160.0f, 32.0f,
                   UiHitKind::LoginSubmit, 0u, l.connecting ? "CONNECTING..." : "LOGIN",
                   l.connecting ? "CONNECTING..." : "LOGIN", 6.2f, 9.2f);
        drawSprBtn(render::UiSpriteSheet::Common, 1u, 0u, 1u, 2u, bx + 198.0f, by + 186.0f, 160.0f, 32.0f,
                   UiHitKind::LoginQuit, 0u, "QUIT", "QUIT", 6.2f, 9.2f);
        AppendText(out, bx + 22.0f, by + 234.0f, 5.2f, 8.0f, "[TAB] FIELD   [ENTER] CONNECT   [F11] FULLSCREEN",
                   0.70f, 0.88f, 0.75f, 1.0f);
    }
    else if (screen_ == UiScreen::ServerSelect)
    {
        const float boxW = 420.0f;
        const float boxH = 300.0f;
        const float bx = (fw - boxW) * 0.5f;
        const float by = std::max(96.0f, (fh - boxH) * 0.65f);
        drawTitleLogo(620.0f, 18.0f);

        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 7u, 0u, bx, by, boxW, boxH, 1.0f, 1.0f, 1.0f,
                                  0.96f))
        {
            drawPanelFallback(bx, by, boxW, boxH, 0.92f);
        }
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 7u, 2u, bx + 12.0f, by + 10.0f,
                                  boxW - 24.0f, 28.0f))
        {
            AppendRect(out, bx + 12.0f, by + 10.0f, boxW - 24.0f, 28.0f, 0.12f, 0.16f, 0.24f, 0.95f);
        }
        drawCenteredText(bx + 12.0f, by + 10.0f, boxW - 24.0f, 28.0f, 7.5f, 11.0f, "SERVER SELECT", 0.96f, 0.86f, 0.36f,
                         1.0f);

        for (std::size_t i = 0u; i < snap.worldsUi.size() && i < 5u; ++i)
        {
            const WorldChoiceUi& w = snap.worldsUi[i];
            const float wy = by + 48.0f + static_cast<float>(i) * 38.0f;
            const float rx = bx + 20.0f;
            const float rw = boxW - 40.0f;
            const float rh = 34.0f;
            const bool sel = (i == snap.selectedWorldIdx);
            const bool hov = detail::PointInRect(mx, my, rx, wy, rw, rh);
            if (sel || hov)
            {
                if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 7u, 4u, rx, wy, rw, rh, 1.0f,
                                          sel ? 0.96f : 0.86f, sel ? 0.80f : 0.92f, 0.96f))
                {
                    AppendRect(out, rx - 1.5f, wy - 1.5f, rw + 3.0f, rh + 3.0f, 0.95f, 0.80f, 0.25f, 0.95f);
                    AppendRect(out, rx, wy, rw, rh, 0.16f, 0.22f, 0.34f, 0.92f);
                }
            }
            else if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Common, 0u, 6u, rx, wy, rw, rh, 0.78f,
                                           0.80f, 0.86f, 0.86f))
            {
                AppendRect(out, rx, wy, rw, rh, 0.10f, 0.13f, 0.19f, 0.90f);
            }

            const std::string line = std::format("[{}] {}", i + 1, w.name.empty() ? "WORLD" : w.name);
            AppendText(out, rx + 12.0f, wy + 12.0f, 6.5f, 10.0f, line, 0.96f, 0.96f, 1.0f, 1.0f);
            const std::string_view statusStr = w.open ? "OPEN" : "CLOSED";
            const float stW = MeasureTextWidth(statusStr, 6.5f, 10.0f);
            AppendText(out, rx + rw - 12.0f - stW, wy + 12.0f, 6.5f, 10.0f, statusStr, w.open ? 0.32f : 0.96f,
                       w.open ? 0.94f : 0.32f, w.open ? 0.45f : 0.32f, 1.0f);
            hitRects_.push_back(UiHitRect{rx, wy, rw, rh, UiHitKind::ServerRow, static_cast<std::uint32_t>(i)});
        }

        drawSprBtn(render::UiSpriteSheet::Common, 1u, 0u, 1u, 2u, bx + 20.0f, by + 246.0f, 180.0f, 32.0f,
                   UiHitKind::ServerConnect, 0u, "CONNECT ZONE", "CONNECT ZONE", 6.2f, 9.2f);
        drawSprBtn(render::UiSpriteSheet::Common, 1u, 0u, 1u, 2u, bx + 220.0f, by + 246.0f, 180.0f, 32.0f,
                   UiHitKind::ServerBack, 0u, "BACK", "BACK", 6.2f, 9.2f);
        AppendText(out, bx + 20.0f, by + 284.0f, 5.2f, 8.0f, "[CLICK] SELECT WORLD   [ENTER] ENTER", 0.70f, 0.88f,
                   0.75f, 1.0f);
    }
    else if (screen_ == UiScreen::RaceSelect)
    {
        const float hx = (fw - 456.0f) * 0.5f;
        const float hy = 20.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 3u, 0u, hx, hy, 456.0f, 109.0f))
        {
            drawPanelFallback(hx, hy, 456.0f, 109.0f, 0.88f);
        }
        drawCenteredText(hx, hy + 22.0f, 456.0f, 24.0f, 10.0f, 15.0f, "SELECT YOUR FACTION", 0.98f, 0.88f, 0.45f, 1.0f);

        struct RaceBtnInfo
        {
            const char* label;
            UiHitKind hit;
            std::size_t frm;
            float offsetX;
        };
        static constexpr std::array<RaceBtnInfo, 3> kRaceBtns{{
            {"BELLATO", UiHitKind::RaceChoiceBellato, 1u, 2.0f},
            {"CORA", UiHitKind::RaceChoiceCora, 2u, 157.0f},
            {"ACCRETIA", UiHitKind::RaceChoiceAccretia, 3u, 312.0f},
        }};
        for (std::size_t i = 0u; i < kRaceBtns.size(); ++i)
        {
            const float rbx = hx + kRaceBtns[i].offsetX;
            const float rby = hy + 96.0f;
            const bool sel = (snap.selectedRaceIndex == i);
            const bool hov = detail::PointInRect(mx, my, rbx, rby, 143.0f, 38.0f);
            const float tintR = sel ? 1.0f : (hov ? 0.92f : 0.78f);
            const float tintG = sel ? 0.94f : (hov ? 0.90f : 0.78f);
            const float tintB = sel ? 0.68f : (hov ? 0.86f : 0.78f);
            drawSprBtn(render::UiSpriteSheet::Login, 3u, kRaceBtns[i].frm, kRaceBtns[i].frm, kRaceBtns[i].frm, rbx, rby,
                       143.0f, 38.0f, kRaceBtns[i].hit, static_cast<std::uint32_t>(i), kRaceBtns[i].label,
                       kRaceBtns[i].label, 6.5f, 9.5f, tintR, tintG, tintB, 1.0f);
        }

        const float bx = (fw - 467.0f) * 0.5f;
        const float by = fh - 92.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 3u, 4u, bx, by, 467.0f, 72.0f))
        {
            drawPanelFallback(bx, by, 467.0f, 72.0f, 0.88f);
        }
        drawSprBtn(render::UiSpriteSheet::Login, 3u, 5u, 6u, 7u, bx - 12.0f, by + 18.0f, 220.0f, 36.0f,
                   UiHitKind::RaceSelectConfirm, 0u, "CONFIRM RACE", "CONFIRM RACE", 6.5f, 9.5f);
        drawSprBtn(render::UiSpriteSheet::Login, 3u, 9u, 10u, 11u, bx + 259.0f, by + 18.0f, 220.0f, 36.0f,
                   UiHitKind::RaceSelectBack, 0u, "BACK", "BACK", 6.5f, 9.5f);
    }
    else if (screen_ == UiScreen::CharSelect)
    {
        const float hx = (fw - 544.0f) * 0.5f;
        const float hy = 14.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 2u, 0u, hx, hy, 544.0f, 94.0f))
        {
            drawPanelFallback(hx, hy, 544.0f, 94.0f, 0.88f);
        }
        drawCenteredText(hx, hy + 12.0f, 544.0f, 20.0f, 8.5f, 12.5f, "CHARACTER SELECT", 0.98f, 0.88f, 0.45f, 1.0f);

        const float infoX = hx - 22.0f;
        const float infoY = hy + 84.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 2u, 1u, infoX, infoY, 161.0f, 93.0f))
        {
            drawPanelFallback(infoX, infoY, 161.0f, 93.0f, 0.88f);
        }
        const CharSlotUi* selectedChar = nullptr;
        for (const CharSlotUi& c : snap.charsUi)
        {
            if (c.slotIndex == snap.selectedCharIdx)
            {
                selectedChar = &c;
                break;
            }
        }
        if (selectedChar != nullptr)
        {
            AppendText(out, infoX + 14.0f, infoY + 14.0f, 6.2f, 9.5f,
                       std::string_view(selectedChar->name).substr(0, 16), 0.98f, 0.94f, 0.78f, 1.0f);
            AppendText(out, infoX + 14.0f, infoY + 34.0f, 5.5f, 8.5f,
                       std::format("LV.{}  {}", static_cast<unsigned>(selectedChar->level), selectedChar->classCode),
                       0.82f, 0.92f, 1.0f, 1.0f);
            AppendText(out, infoX + 14.0f, infoY + 54.0f, 5.2f, 8.0f,
                       std::format("DALANT: {}", selectedChar->dalant), 0.76f, 0.88f, 0.72f, 1.0f);
        }
        else
        {
            drawCenteredText(infoX, infoY + 10.0f, 161.0f, 73.0f, 5.5f, 8.5f, "<EMPTY SLOT>", 0.65f, 0.70f, 0.78f,
                             1.0f);
        }

        const float listX = hx + 404.0f;
        const float listY = hy + 84.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 2u, 2u, listX, listY, 161.0f, 93.0f))
        {
            drawPanelFallback(listX, listY, 161.0f, 93.0f, 0.88f);
        }
        for (std::size_t slot = 0u; slot < 3u; ++slot)
        {
            const float rx = listX + 12.0f;
            const float ry = listY + 13.0f + static_cast<float>(slot) * 23.0f;
            const float rw = 137.0f;
            const float rh = 21.0f;
            const bool sel = (slot == snap.selectedCharIdx);
            const bool hov = detail::PointInRect(mx, my, rx, ry, rw, rh);
            if (sel || hov)
            {
                if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 7u, 4u, rx, ry, rw, rh, 1.0f,
                                          sel ? 0.95f : 0.85f, sel ? 0.75f : 0.90f, 0.92f))
                {
                    AppendRect(out, rx, ry, rw, rh, 0.22f, 0.30f, 0.45f, 0.88f);
                }
            }
            const CharSlotUi* found = nullptr;
            for (const CharSlotUi& c : snap.charsUi)
            {
                if (c.slotIndex == slot)
                {
                    found = &c;
                    break;
                }
            }
            const std::string rowLabel = (found != nullptr)
                                             ? std::format("[{}] {}", slot + 1, std::string_view(found->name).substr(0, 11))
                                             : std::format("[{}] <EMPTY>", slot + 1);
            AppendText(out, rx + 6.0f, ry + 6.0f, 5.5f, 8.5f, rowLabel, sel ? 1.0f : 0.86f, sel ? 0.94f : 0.90f,
                       sel ? 0.70f : 0.96f, 1.0f);
            hitRects_.push_back(UiHitRect{rx, ry, rw, rh, UiHitKind::CharSlot, static_cast<std::uint32_t>(slot)});
        }

        const float dx = (fw - 471.0f) * 0.5f;
        const float dy = fh - 168.0f;
        const float cx = dx + 152.0f;
        const float cy = dy + 20.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 2u, 3u, cx, cy, 167.0f, 117.0f))
        {
            drawPanelFallback(cx, cy, 167.0f, 117.0f, 0.90f);
        }
        drawSprBtn(render::UiSpriteSheet::Login, 2u, 18u, 18u, 19u, cx + 51.0f, cy + 13.0f, 64.0f, 64.0f,
                   UiHitKind::CharEnter, 0u, {}, "ENTER", 6.0f, 9.0f);
        drawSprBtn(render::UiSpriteSheet::Login, 2u, 4u, 5u, 6u, cx - 152.0f, cy - 20.0f, 180.0f, 44.0f,
                   UiHitKind::CharCreateOpen, 0u, "CREATE", "CREATE", 6.5f, 9.5f);
        drawSprBtn(render::UiSpriteSheet::Login, 2u, 8u, 9u, 10u, cx + 137.0f, cy - 20.0f, 180.0f, 44.0f,
                   UiHitKind::LobbyCreditsToggle, 0u, "CREDITS", "CREDITS", 6.5f, 9.5f);
        drawSprBtn(render::UiSpriteSheet::Login, 2u, 12u, 13u, 14u, cx - 124.0f, cy + 72.0f, 140.0f, 36.0f,
                   UiHitKind::LobbyRotateLeft, 0u, "< ROTATE", "< ROTATE", 5.8f, 8.8f);
        drawSprBtn(render::UiSpriteSheet::Login, 2u, 15u, 16u, 17u, cx + 149.0f, cy + 72.0f, 140.0f, 36.0f,
                   UiHitKind::LobbyRotateRight, 0u, "ROTATE >", "ROTATE >", 5.8f, 8.8f);
        drawSprBtn(render::UiSpriteSheet::Login, 2u, 20u, 21u, 22u, cx + 33.0f, cy + 100.0f, 98.0f, 38.0f,
                   UiHitKind::CharBack, 0u, "BACK", "BACK", 5.8f, 8.8f);
    }
    else if (screen_ == UiScreen::CharCreate)
    {
        static constexpr const char* kRaceNames[5] = {"Bellato Male", "Bellato Female", "Cora Male", "Cora Female",
                                                      "Accretia"};
        const char* raceName = (charCreate_.raceSexCode < 5) ? kRaceNames[charCreate_.raceSexCode] : "Bellato Male";

        const float bx = fw - 260.0f;
        const float by = std::max(36.0f, (fh - 370.0f) * 0.42f);
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 4u, 8u, bx, by, 220.0f, 370.0f))
        {
            drawPanelFallback(bx, by, 220.0f, 370.0f, 0.90f);
        }
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 4u, 0u, bx + 20.0f, by + 6.0f, 180.0f, 30.0f))
        {
            AppendRect(out, bx + 20.0f, by + 6.0f, 180.0f, 30.0f, 0.14f, 0.18f, 0.26f, 0.95f);
        }
        drawCenteredText(bx + 20.0f, by + 6.0f, 180.0f, 30.0f, 6.8f, 10.0f, "CREATE CHAR", 0.98f, 0.88f, 0.45f, 1.0f);
        detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 4u, 1u, bx + 85.0f, by + 328.0f, 50.0f, 37.0f);

        AppendText(out, bx + 18.0f, by + 50.0f, 5.8f, 8.8f, "CHARACTER NAME:", 0.85f, 0.90f, 0.96f, 1.0f);
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Common, 0u, 6u, bx + 18.0f, by + 66.0f, 184.0f,
                                  28.0f, 1.0f, 0.92f, 0.65f, 0.96f))
        {
            AppendRect(out, bx + 16.5f, by + 64.5f, 187.0f, 31.0f, 0.95f, 0.80f, 0.25f, 0.95f);
            AppendRect(out, bx + 18.0f, by + 66.0f, 184.0f, 28.0f, 0.08f, 0.11f, 0.17f, 0.94f);
        }
        AppendText(out, bx + 26.0f, by + 75.0f, 6.5f, 10.0f, charCreate_.name + "_", 0.98f, 0.98f, 1.0f, 1.0f);
        hitRects_.push_back(UiHitRect{bx + 18.0f, by + 66.0f, 184.0f, 28.0f, UiHitKind::CreateFieldName, 0});

        AppendText(out, bx + 18.0f, by + 108.0f, 5.8f, 8.8f, "RACE:", 0.85f, 0.90f, 0.96f, 1.0f);
        drawSprBtn(render::UiSpriteSheet::Login, 4u, 9u, 10u, 10u, bx + 18.0f, by + 126.0f, 21.0f, 17.0f,
                   UiHitKind::CreateRacePrev, 0u, {}, "<", 5.5f, 8.5f);
        drawCenteredText(bx + 42.0f, by + 124.0f, 136.0f, 21.0f, 5.8f, 8.8f, raceName, 0.86f, 0.94f, 1.0f, 1.0f);
        drawSprBtn(render::UiSpriteSheet::Login, 4u, 11u, 12u, 12u, bx + 181.0f, by + 126.0f, 21.0f, 17.0f,
                   UiHitKind::CreateRaceNext, 0u, {}, ">", 5.5f, 8.5f);

        AppendText(out, bx + 18.0f, by + 160.0f, 5.8f, 8.8f, "CLASS:", 0.85f, 0.90f, 0.96f, 1.0f);
        drawSprBtn(render::UiSpriteSheet::Login, 4u, 9u, 10u, 10u, bx + 18.0f, by + 178.0f, 21.0f, 17.0f,
                   UiHitKind::CreateClassPrev, 0u, {}, "<", 5.5f, 8.5f);
        drawCenteredText(bx + 42.0f, by + 176.0f, 136.0f, 21.0f, 5.8f, 8.8f, charCreate_.classCode, 0.86f, 0.94f, 1.0f,
                         1.0f);
        drawSprBtn(render::UiSpriteSheet::Login, 4u, 11u, 12u, 12u, bx + 181.0f, by + 178.0f, 21.0f, 17.0f,
                   UiHitKind::CreateClassNext, 0u, {}, ">", 5.5f, 8.5f);

        drawSprBtn(render::UiSpriteSheet::Login, 4u, 2u, 3u, 4u, bx + 6.0f, by + 278.0f, 104.0f, 32.0f,
                   UiHitKind::CreateSubmit, 0u, "CREATE", "CREATE", 6.0f, 9.0f);
        drawSprBtn(render::UiSpriteSheet::Login, 4u, 5u, 6u, 7u, bx + 110.0f, by + 278.0f, 104.0f, 32.0f,
                   UiHitKind::CreateBack, 0u, "BACK", "BACK", 6.0f, 9.0f);

        const float rx = (fw - 467.0f) * 0.5f;
        const float ry = fh - 92.0f;
        if (!detail::AppendSprite(out, snap, render::UiSpriteSheet::Login, 3u, 4u, rx, ry, 467.0f, 72.0f))
        {
            drawPanelFallback(rx, ry, 467.0f, 72.0f, 0.88f);
        }
        drawSprBtn(render::UiSpriteSheet::Login, 3u, 5u, 6u, 7u, rx - 12.0f, ry + 18.0f, 220.0f, 36.0f,
                   UiHitKind::LobbyRotateLeft, 0u, "< ROTATE", "< ROTATE", 6.2f, 9.2f);
        drawSprBtn(render::UiSpriteSheet::Login, 3u, 9u, 10u, 11u, rx + 259.0f, ry + 18.0f, 220.0f, 36.0f,
                   UiHitKind::LobbyRotateRight, 0u, "ROTATE >", "ROTATE >", 6.2f, 9.2f);
    }

    // Lobby Credits Overlay (RF_Online_415.bin.c sub_751970 .c:553480)
    // CGUILoadingWindow (sub_73A5D0 / sub_73A8D0 / sub_73AA80) rendered in UiSystem::BuildFrameQuads.
    if (settings_.showCreditsOverlay || snap.wave7.showCredits)
    {
        const float cx = fw * 0.5f - 200.0f;
        const float cy = fh * 0.5f - 140.0f;
        detail::DrawWindowShell(snap, out, hitRects_, cx, cy, 400.0f, 280.0f, "RF ONLINE 4.15 CREDITS", 0xFFFFFFFFu);
        float ly = cy + 38.0f;
        if (snap.wave7.creditsLines.empty())
        {
            AppendText(out, cx + 20.0f, ly, 6.0f, 9.0f, "SYNAPTIX 64-BIT REBUILD TEAM", 0.96f, 0.88f, 0.45f, 1.0f);
        }
        else
        {
            for (std::size_t i = 0u; i < snap.wave7.creditsLines.size() && i < 10u; ++i)
            {
                AppendText(out, cx + 16.0f, ly, 5.5f, 8.5f,
                           std::string_view(snap.wave7.creditsLines[i]).substr(0, 56), 0.90f, 0.94f, 0.98f, 1.0f);
                ly += 20.0f;
            }
        }
        drawSprBtn(render::UiSpriteSheet::Common, 1u, 0u, 1u, 2u, cx + 140.0f, cy + 236.0f, 120.0f, 28.0f,
                   UiHitKind::LobbyCreditsToggle, 0u, "CLOSE", "CLOSE", 6.0f, 9.0f);
    }
}
} // namespace synaptix::ui
