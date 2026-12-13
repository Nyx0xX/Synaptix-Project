#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/RecreateWindowChrome.h"
#include <algorithm>
#include <cmath>

namespace Mods { namespace Windows {
namespace {
namespace A = Addresses::RecreateWindowChrome;
constexpr uintptr_t OptionButtonVtableRva = 0x6AE32C;
constexpr uintptr_t RadioButtonVtableRva = 0x6AE3EC;
constexpr uintptr_t TextBoardVtableRva = 0x6AF144;
constexpr uintptr_t WideTextBoardVtableRva = 0x6AF244;
constexpr uintptr_t TabBoardVtableRva = 0x6AD9BC;
constexpr uintptr_t ContainerExVtableRva = 0x6AD36C;
constexpr uintptr_t ComboBoxVtableRva = 0x6AEA4C;
constexpr uintptr_t ComboBoxExVtableRva = 0x6AEC44;
constexpr uintptr_t ListBoardVtableRva = 0x6AD90C;
constexpr uintptr_t ContainerAddChildRva = 0x1E5F60;
constexpr uintptr_t ContainerDrawRva = 0x1E6A20;
constexpr uintptr_t ClipContainerDrawRva = 0x1E71E0;
constexpr uintptr_t WindowDrawRva = 0x233B90;
}

bool ReadRect(uintptr_t obj, UI::Windows::Rect& out) {
    if (!obj || !Readable(obj, A::Visible + 4)) return false;
    const int x = Read<int>(obj + A::X), y = Read<int>(obj + A::Y);
    const int w = Read<int>(obj + A::W), h = Read<int>(obj + A::H);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;
    out = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
    return true;
}

bool ReadArtRect(uintptr_t obj, UI::Windows::Rect& out) {
    if (!ReadRect(obj, out)) return false;
    return Read<unsigned char>(obj + A::ColorAlphaByte) != 0;
}

void HideAlpha(const ReadContext& ctx, uintptr_t obj) {
    if (ctx.addHidden && obj && Readable(obj + A::ColorAlphaByte, 1)) {
        ctx.addHidden(obj + A::ColorAlphaByte, true);
    }
}

namespace {
bool ButtonExHasText(uintptr_t btn, const ReadContext& ctx) {
    bool has = false;
    WalkList(btn + A::KidsList, [&](unsigned, uintptr_t tc) {
        if (has || !tc || !Readable(tc, A::Visible + 4) || !Read<int>(tc + A::Visible)) return;
        if (Read<uintptr_t>(tc) - ctx.base == A::TextVtableRva &&
            Read<int>(tc + A::W) > 0 && Read<int>(tc + A::H) > 0) {
            has = true;
        }
    });
    return has;
}

bool InClipRect(const UI::Windows::Rect& r, const UI::Windows::Rect& clip) {
    return r.w > 0.0f && r.h > 0.0f &&
           r.x + r.w > clip.x + 2.0f && r.x < clip.x + clip.w - 2.0f &&
           r.y + r.h > clip.y + 2.0f && r.y < clip.y + clip.h - 2.0f;
}

UI::Windows::Rect IntersectClipRect(const UI::Windows::Rect& a, const UI::Windows::Rect& b) {
    const float x0 = a.x > b.x ? a.x : b.x;
    const float y0 = a.y > b.y ? a.y : b.y;
    const float x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    const float y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    return {x0, y0, x1 > x0 ? x1 - x0 : 0.0f, y1 > y0 ? y1 - y0 : 0.0f};
}
}

void ReadButton(const ReadContext& ctx, uintptr_t btn, UI::Windows::Button& out, bool hideArt) {
    out = {};
    if (!btn || !Read<int>(btn + A::Visible) || !ReadRect(btn, out.rect)) return;
    const unsigned flags = Read<uint16_t>(btn + A::ButtonState);
    out.hover = (flags & 1u) != 0;
    out.pressed = (flags & 2u) != 0;
    out.disabled = (flags & 4u) != 0;
    out.spriteBacked = !hideArt;
    if (!out.hover && ctx.cursorValid) {
        out.hover = ctx.cursorX >= out.rect.x && ctx.cursorX < out.rect.x + out.rect.w &&
                    ctx.cursorY >= out.rect.y && ctx.cursorY < out.rect.y + out.rect.h;
    }
    if (hideArt) HideAlpha(ctx, btn);
}

bool ReadScrollbar(const ReadContext& ctx, uintptr_t scroll, UI::Windows::Scrollbar& out) {
    out = {};
    if (!scroll || !Read<int>(scroll + A::Visible) || !ReadRect(scroll, out.track)) return false;
    HideAlpha(ctx, scroll);
    WalkList(scroll + A::KidsList, [&](unsigned, uintptr_t child) {
        if (!child || !Read<int>(child + A::Visible)) return;
        const uintptr_t vt = Read<uintptr_t>(child) - ctx.base;
        if (vt == A::ObjectVtableRva || vt == A::SpriteVtableRva) {
            HideAlpha(ctx, child);
        }
    });
    ReadButton(ctx, scroll + A::ScrollUp, out.up, true);
    ReadButton(ctx, scroll + A::ScrollDown, out.down, true);
    const uintptr_t thumb = scroll + A::ScrollThumb;
    if (Readable(thumb, A::Visible + 4) && Read<uintptr_t>(thumb) == ctx.base + A::ScrollThumbVtableRva && Read<int>(thumb + A::Visible)) {
        if (ReadRect(thumb, out.thumb)) {
            out.hasThumb = true;
            HideAlpha(ctx, thumb);
            for (unsigned i = 0; i < 3; ++i) {
                const uintptr_t seg = thumb + 128 + 88 * i;
                if (Readable(seg, 64) && Read<uintptr_t>(seg) == ctx.base + A::ObjectVtableRva) HideAlpha(ctx, seg);
            }
        }
    }
    out.shown = true;
    return true;
}

void AddGauge(UI::Windows::StandardChrome& out, const ReadContext& ctx, uintptr_t gaugeObj,
              float fullTrackW, ImU32 fillCol) {
    static_assert(sizeof(UI::Windows::StandardChrome) <= 4096, "StandardChrome exceeds scratch buffer");
    if (!gaugeObj || !Readable(gaugeObj, A::Visible + 4) || !Read<int>(gaugeObj + A::Visible)) return;
    if (out.gaugeCount >= 8 || fullTrackW <= 4.0f) return;
    const int gx = Read<int>(gaugeObj + A::X);
    const int gy = Read<int>(gaugeObj + A::Y);
    const int curW = Read<int>(gaugeObj + A::W);
    const int gh = Read<int>(gaugeObj + A::H);
    if (gh <= 1 || gh > 64) return;
    HideAlpha(ctx, gaugeObj);
    const int idx = out.gaugeCount++;
    out.gauges[idx].rect = {static_cast<float>(gx), static_cast<float>(gy), fullTrackW, static_cast<float>(gh)};
    const float rawRatio = (curW <= 0) ? 0.0f : static_cast<float>(curW) / fullTrackW;
    out.gauges[idx].ratio = (std::min)(1.0f, (std::max)(0.0f, rawRatio));
    out.gauges[idx].valid = true;
    out.gaugeColors[idx] = fillCol;
}

float FindGaugeTrackWidth(uintptr_t parent, const ReadContext& ctx, uintptr_t gaugeObj, float fallbackW) {
    UI::Windows::Rect gr{};
    if (!gaugeObj || !Readable(gaugeObj, A::Visible + 4)) return fallbackW;
    const float gx = static_cast<float>(Read<int>(gaugeObj + A::X));
    const float gy = static_cast<float>(Read<int>(gaugeObj + A::Y));
    const float gh = static_cast<float>(Read<int>(gaugeObj + A::H));
    float best = fallbackW;
    WalkList(parent + A::KidsList, [&](unsigned, uintptr_t kid) {
        if (!kid || kid == gaugeObj || !Readable(kid, A::Visible + 4) || !Read<int>(kid + A::Visible)) return;
        const uintptr_t vt = Read<uintptr_t>(kid) - ctx.base;
        if (vt != A::ObjectVtableRva && vt != A::SpriteVtableRva && vt != A::BackgroundVtableRva) return;
        UI::Windows::Rect r{};
        if (!ReadRect(kid, r)) return;
        if (std::abs(r.x - gx) <= 4.0f && std::abs(r.y - gy) <= 4.0f && r.w >= 24.0f && r.h <= gh + 6.0f) {
            HideAlpha(ctx, kid);
            best = r.w;
        }
    });
    return best;
}

bool ReadStandardChrome(uintptr_t window, const ReadContext& ctx, UI::Windows::StandardChrome& out,
                        const ChromeOptions& opts) {
    out = {};
    out.time = ctx.time;
    UI::Windows::Rect wrect{};
    if (!ReadRect(window, wrect) || wrect.w < opts.minW || wrect.h < opts.minH) return false;
    out.x = wrect.x;
    out.y = wrect.y;
    out.w = wrect.w;
    out.h = wrect.h;
    out.compact = (wrect.h < 64.0f);
    out.shown = true;

    HideAlpha(ctx, window);

    struct CandidateObj { uintptr_t ptr; UI::Windows::Rect r; };
    CandidateObj spriteObjs[96]{};
    int spriteObjCount = 0;

    uintptr_t seenSlotItems[64]{};
    int seenSlotItemCount = 0;
    auto addSlot = [&](uintptr_t keyPtr, const UI::Windows::Rect& sr, bool occupied) {
        if (!opts.detectSlots || out.slotCount >= 48) return;
        for (int i = 0; i < seenSlotItemCount; ++i) {
            if (seenSlotItems[i] == keyPtr) return;
        }
        for (int i = 0; i < out.slotCount; ++i) {
            const auto& er = out.slots[i].rect;
            if (std::abs(er.x - sr.x) <= 2.0f && std::abs(er.y - sr.y) <= 2.0f &&
                std::abs(er.w - sr.w) <= 4.0f && std::abs(er.h - sr.h) <= 4.0f) {
                if (occupied) out.slots[i].occupied = true;
                return;
            }
        }
        if (seenSlotItemCount < 64) seenSlotItems[seenSlotItemCount++] = keyPtr;
        UI::Windows::Slot sl{};
        sl.rect = sr;
        sl.occupied = occupied;
        sl.hover = ctx.cursorValid && ctx.cursorX >= sr.x && ctx.cursorX < sr.x + sr.w &&
                   ctx.cursorY >= sr.y && ctx.cursorY < sr.y + sr.h;
        out.slots[out.slotCount++] = sl;
    };

    const UI::Windows::Rect rootClip{0.0f, 0.0f, 8192.0f, 8192.0f};
    auto visitNode = [&](auto& self, uintptr_t parent, int depth, const UI::Windows::Rect& clip) -> void {
        if (depth > opts.maxDepth) return;
        WalkList(parent + A::KidsList, [&](unsigned, uintptr_t kid) {
            if (!kid || !Readable(kid, A::Visible + 4) || !Read<int>(kid + A::Visible)) return;
            const uintptr_t vt = Read<uintptr_t>(kid) - ctx.base;
            UI::Windows::Rect r{};
            if (!ReadRect(kid, r)) return;

            const int kx = static_cast<int>(r.x), ky = static_cast<int>(r.y);
            const int kw = static_cast<int>(r.w), kh = static_cast<int>(r.h);
            const int wx = static_cast<int>(out.x), wy = static_cast<int>(out.y);
            const int ww = static_cast<int>(out.w), wh = static_cast<int>(out.h);

            if (vt == A::SpriteVtableRva || vt == A::ObjectVtableRva || vt == A::ObjectExVtableRva) {
                if (!out.hasTitle && depth == 0 && A::TitleMatches(true, kx, ky, kw, kh, wx, wy, ww)) {
                    out.hasTitle = true;
                    out.title = r;
                    HideAlpha(ctx, kid);
                    return;
                }
                if (!opts.preserveObjectSprites && kw >= ww - 12 && kh >= wh - 12 &&
                    std::abs(kx - wx) <= 6 && std::abs(ky - wy) <= 6) {
                    HideAlpha(ctx, kid);
                    return;
                }
                if (vt == A::ObjectVtableRva && kw >= 24 && kw <= 68 && kh >= 24 && kh <= 68 && spriteObjCount < 96) {
                    spriteObjs[spriteObjCount++] = {kid, r};
                }
                return;
            }

            if (vt == A::TextVtableRva) {
                if (!out.hasTitle && depth == 0 && !out.compact && wh >= 84 &&
                    ky >= wy + 4 && ky <= wy + 18 && kh >= 12 && kh <= 26 && kw >= 20 &&
                    kx >= wx + 4 && (kx + kw) <= wx + ww - 16) {
                    out.hasTitle = true;
                    const float bw = out.w - 10.0f > 24.0f ? out.w - 10.0f : 24.0f;
                    const float bh = static_cast<float>(kh + 4 > 20 ? kh + 4 : 20);
                    out.title = {out.x + 5.0f, out.y + 6.0f, bw, bh};
                }
                return;
            }

            if (vt == A::BackgroundVtableRva) {
                HideAlpha(ctx, kid);
                if (ctx.addHidden) ctx.addHidden(kid + A::OutlineBorderAlphaByte, true);
                if (InClipRect(r, clip) && kw < ww - 14 && kw >= 28 && kh >= 18 && out.boardCount < 16) {
                    out.boards[out.boardCount++] = r;
                }
                self(self, kid, depth + 1, clip);
                return;
            }

            if (vt == TextBoardVtableRva || vt == WideTextBoardVtableRva) {
                HideAlpha(ctx, kid);
                if (InClipRect(r, clip) && kw >= 28 && kh >= 20 && out.boardCount < 16) {
                    out.boards[out.boardCount++] = r;
                }
                self(self, kid, depth + 1, clip);
                return;
            }

            if (vt == A::BriefingBoardVtableRva) {
                HideAlpha(ctx, kid + A::BriefingBoardOut1);
                HideAlpha(ctx, kid + A::BriefingBoardOut2);
                if (ctx.addHidden) {
                    ctx.addHidden(kid + A::BriefingBoardTopLine, true);
                    ctx.addHidden(kid + A::BriefingBoardBotLine, true);
                }
                if (InClipRect(r, clip) && kw >= 28 && kh >= 20 && out.boardCount < 16) {
                    out.boards[out.boardCount++] = r;
                }
                self(self, kid, depth + 1, clip);
                return;
            }

            if (vt == A::ButtonVtableRva || vt == A::ButtonExVtableRva) {
                const bool inTopBand = (ky >= wy + 4 && ky <= wy + 16);
                if (inTopBand && kw == A::CloseWidth && kh == A::CloseHeight && (kx + kw) >= (wx + ww - 20) && !out.hasClose) {
                    UI::Windows::Button cb{};
                    ReadButton(ctx, kid, cb, true);
                    out.hasClose = true;
                    out.close = cb.rect;
                    out.closeHover = cb.hover;
                    out.closePressed = cb.pressed;
                    out.closeDisabled = cb.disabled;
                    return;
                }
                if (inTopBand && kw >= 14 && kw <= 26 && kh >= 12 && kh <= 18 && kx <= wx + 24 && !out.hasHelp) {
                    UI::Windows::Button hb{};
                    ReadButton(ctx, kid, hb, true);
                    out.hasHelp = true;
                    out.help = hb.rect;
                    out.helpHover = hb.hover;
                    out.helpPressed = hb.pressed;
                    return;
                }
                if (opts.detectButtons && InClipRect(r, clip) && kw >= 14 && kh >= 10 && out.buttonCount < 24) {
                    const bool isIconBtn = (kw <= 28 && kh <= 28);
                    const bool hasText = (vt == A::ButtonExVtableRva) && ButtonExHasText(kid, ctx);
                    const bool hideArt = opts.hideButtonArt && hasText && (!isIconBtn || opts.hideIconButtonArt);
                    UI::Windows::Button btn{};
                    ReadButton(ctx, kid, btn, hideArt);
                    out.buttons[out.buttonCount++] = btn;
                }
                return;
            }

            if (vt == A::ScrollVtableRva) {
                if (InClipRect(r, clip) && out.scrollCount < 4) {
                    UI::Windows::Scrollbar sb{};
                    if (ReadScrollbar(ctx, kid, sb)) out.scrolls[out.scrollCount++] = sb;
                }
                return;
            }

            if (vt == A::InputVtableRva) {
                HideAlpha(ctx, kid);
                if (ctx.addHidden && Readable(kid + 440, 4) && Read<int>(kid + 440) != -1) {
                    ctx.addHidden(kid + 443, true);
                }
                if (InClipRect(r, clip) && out.inputCount < 12) out.inputs[out.inputCount++] = r;
                return;
            }

            if (vt == ComboBoxVtableRva || vt == ComboBoxExVtableRva) {
                HideAlpha(ctx, kid);
                if (InClipRect(r, clip) && kw >= 24 && kh >= 14 && out.inputCount < 12) {
                    out.inputs[out.inputCount++] = r;
                }
                self(self, kid, depth + 1, clip);
                return;
            }

            if (vt == A::SpinVtableRva) {
                HideAlpha(ctx, kid);
                self(self, kid, depth + 1, clip);
                return;
            }

            if (vt == OptionButtonVtableRva || vt == RadioButtonVtableRva) {
                if (!InClipRect(r, clip)) return;
                const bool isRadio = (vt == RadioButtonVtableRva);
                const bool checked = Read<int>(kid + (isRadio ? 420 : 424)) != 0;
                UI::Windows::Rect box{};
                if (ReadRect(kid + 128, box) && box.w > 0.0f && box.w <= 22.0f && box.h > 0.0f && box.h <= 22.0f) {
                    if (out.checkCount < 20) {
                        HideAlpha(ctx, kid + 128);
                        if (ctx.addHidden) {
                            if (isRadio) {
                                ctx.addHidden(kid + 420, false);
                            } else {
                                ctx.addHidden(kid + 424, false);
                                ctx.addHidden(kid + 420, false);
                            }
                        }
                        UI::Windows::Check ck{};
                        ck.rect = box;
                        ck.checked = checked;
                        ck.radio = isRadio;
                        ck.hover = ctx.cursorValid && ctx.cursorX >= box.x && ctx.cursorX < box.x + box.w &&
                                   ctx.cursorY >= box.y && ctx.cursorY < box.y + box.h;
                        out.checks[out.checkCount++] = ck;
                    }
                } else if (isRadio && out.tabCount < 10) {
                    UI::Windows::Button tb{};
                    tb.rect = r;
                    tb.active = checked;
                    tb.hover = ctx.cursorValid && ctx.cursorX >= r.x && ctx.cursorX < r.x + r.w &&
                               ctx.cursorY >= r.y && ctx.cursorY < r.y + r.h;
                    const bool hasText = ButtonExHasText(kid, ctx);
                    tb.spriteBacked = !hasText;
                    if (hasText) {
                        HideAlpha(ctx, kid);
                        HideAlpha(ctx, kid + 128);
                        if (ctx.addHidden) ctx.addHidden(kid + 420, false);
                    }
                    out.tabs[out.tabCount++] = tb;
                } else if (opts.detectButtons && out.buttonCount < 24) {
                    UI::Windows::Button ob{};
                    ob.rect = r;
                    ob.active = checked;
                    ob.hover = ctx.cursorValid && ctx.cursorX >= r.x && ctx.cursorX < r.x + r.w &&
                               ctx.cursorY >= r.y && ctx.cursorY < r.y + r.h;
                    if (isRadio) {
                        const bool hasText = ButtonExHasText(kid, ctx);
                        ob.spriteBacked = !hasText;
                        if (hasText) {
                            HideAlpha(ctx, kid);
                            if (ctx.addHidden) ctx.addHidden(kid + 420, false);
                        }
                    } else if (!opts.hideButtonArt) {
                        ob.spriteBacked = true;
                    } else {
                        HideAlpha(ctx, kid);
                        HideAlpha(ctx, kid + 128);
                        if (ctx.addHidden) {
                            ctx.addHidden(kid + 424, false);
                            ctx.addHidden(kid + 420, false);
                        }
                    }
                    out.buttons[out.buttonCount++] = ob;
                }
                return;
            }

            if (vt == A::ItemVtableRva) {
                if (opts.detectSlots && InClipRect(r, clip)) {
                    addSlot(kid, r, Read<int>(kid + 92) != -1);
                }
                return;
            }

            if (vt == A::SocketVtableRva) {
                if (opts.detectSlots && InClipRect(r, clip)) {
                    const uintptr_t item = Readable(kid + A::SocketItem, 4) ? Read<uintptr_t>(kid + A::SocketItem) : 0;
                    if (item && Readable(item, A::Visible + 4) && Read<int>(item + A::Visible) &&
                        Read<uintptr_t>(item) - ctx.base == A::ItemVtableRva) {
                        UI::Windows::Rect ir{};
                        if (!ReadRect(item, ir)) ir = r;
                        addSlot(item, ir, Read<int>(item + 92) != -1);
                    } else {
                        addSlot(kid, r, false);
                    }
                }
                return;
            }

            if (vt == A::PageBoardVtableRva || vt == A::PageListBoardVtableRva) {
                HideAlpha(ctx, kid);
                if (vt == A::PageBoardVtableRva && Readable(kid + A::PageBoardTextBg, A::ColorAlphaByte + 1)) {
                    HideAlpha(ctx, kid + A::PageBoardTextBg);
                }
                self(self, kid, depth + 1, clip);
                return;
            }

            if (vt == ListBoardVtableRva) {
                HideAlpha(ctx, kid);
                if (InClipRect(r, clip) && kw >= 28 && kh >= 20 && out.boardCount < 16) {
                    out.boards[out.boardCount++] = r;
                }
                self(self, kid, depth + 1, IntersectClipRect(clip, r));
                return;
            }

            if (vt == A::ContainerVtableRva || vt == ContainerExVtableRva || vt == TabBoardVtableRva) {
                if (!(Readable(kid + 48, 1) && Read<uint8_t>(kid + 48) == 47)) {
                    HideAlpha(ctx, kid);
                }
                const auto nextClip = (vt == ContainerExVtableRva || vt == TabBoardVtableRva)
                    ? IntersectClipRect(clip, r) : clip;
                self(self, kid, depth + 1, nextClip);
                return;
            }

            if (Readable(ctx.base + vt + 124, 4)) {
                const uintptr_t drawRva = Read<uintptr_t>(ctx.base + vt + 40) - ctx.base;
                const uintptr_t addChildRva = Read<uintptr_t>(ctx.base + vt + 124) - ctx.base;
                if (addChildRva == ContainerAddChildRva || drawRva == ContainerDrawRva ||
                    drawRva == ClipContainerDrawRva || drawRva == WindowDrawRva) {
                    if ((drawRva == ContainerDrawRva || drawRva == ClipContainerDrawRva || drawRva == WindowDrawRva) &&
                        !(Readable(kid + 48, 1) && Read<uint8_t>(kid + 48) == 47)) {
                        HideAlpha(ctx, kid);
                    }
                    const auto nextClip = (drawRva == ClipContainerDrawRva) ? IntersectClipRect(clip, r) : clip;
                    self(self, kid, depth + 1, nextClip);
                }
            }
        });
    };

    visitNode(visitNode, window, 0, rootClip);

    if (opts.detectSlots && !opts.preserveObjectSprites && out.slotCount > 0 && spriteObjCount > 0) {
        for (int s = 0; s < out.slotCount; ++s) {
            const auto& sr = out.slots[s].rect;
            for (int o = 0; o < spriteObjCount; ++o) {
                const auto& r = spriteObjs[o].r;
                if (std::abs(r.x - sr.x) <= 5.0f && std::abs(r.y - sr.y) <= 5.0f &&
                    std::abs(r.w - sr.w) <= 8.0f && std::abs(r.h - sr.h) <= 8.0f) {
                    HideAlpha(ctx, spriteObjs[o].ptr);
                }
            }
        }
    }

    return true;
}

} }
