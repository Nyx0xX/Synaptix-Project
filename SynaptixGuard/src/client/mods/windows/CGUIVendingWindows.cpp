#include "mods/windows/CGUIVendingWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "mods/AuctionHouse.h"
#include "addresses/windows/CGUIVendingWindows.h"
#include <algorithm>
#include <cmath>

namespace Mods { namespace Windows { namespace CGUIVendingWindows {
namespace {
namespace A   = Addresses::Windows::CGUIVendingWindows;
namespace Rwc = Addresses::RecreateWindowChrome;
namespace Ui  = UI::Windows::CGUIVendingWindows;

Ui::CurrencyBadgeKind ResolveActiveCurrencyBadge() {
    const auto& ah = Mods::ModAuctionHouse::Get();
    if (!ah.IsEnabled()) return Ui::CurrencyBadgeKind::None;
    switch (ah.GetCurrencyMode()) {
    case AuctionHouseProtocol::CurrencyMode::Gold: return Ui::CurrencyBadgeKind::Gold;
    case AuctionHouseProtocol::CurrencyMode::Cash: return Ui::CurrencyBadgeKind::Cash;
    case AuctionHouseProtocol::CurrencyMode::Racial:
    default:
        return Ui::CurrencyBadgeKind::None;
    }
}

bool RectCenterInside(const UI::Windows::Rect& r, const UI::Windows::Rect& bounds) {
    const float cx = r.x + r.w * 0.5f;
    const float cy = r.y + r.h * 0.5f;
    return cx >= bounds.x && cx <= bounds.x + bounds.w &&
           cy >= bounds.y && cy <= bounds.y + bounds.h;
}

bool HasNearRect(const UI::Windows::Rect* arr, int count, const UI::Windows::Rect& r, float tol = 2.0f) {
    for (int i = 0; i < count; ++i) {
        if (std::abs(arr[i].x - r.x) <= tol && std::abs(arr[i].y - r.y) <= tol &&
            std::abs(arr[i].w - r.w) <= tol && std::abs(arr[i].h - r.h) <= tol) {
            return true;
        }
    }
    return false;
}

bool HasNearButton(const UI::Windows::Button* arr, int count, const UI::Windows::Rect& r, float tol = 2.0f) {
    for (int i = 0; i < count; ++i) {
        const auto& b = arr[i].rect;
        if (std::abs(b.x - r.x) <= tol && std::abs(b.y - r.y) <= tol) {
            return true;
        }
    }
    return false;
}

void EraseDupButtons(UI::Windows::StandardChrome& chrome, const UI::Windows::Rect& target) {
    for (int i = 0; i < chrome.buttonCount; ) {
        const auto& r = chrome.buttons[i].rect;
        if (std::abs(r.x - target.x) <= 2.0f && std::abs(r.y - target.y) <= 2.0f) {
            for (int j = i + 1; j < chrome.buttonCount; ++j) {
                chrome.buttons[j - 1] = chrome.buttons[j];
            }
            --chrome.buttonCount;
        } else {
            ++i;
        }
    }
}

void PushCurrencyBadge(Ui::Params& out, const UI::Windows::Rect& badgeRect) {
    if (out.activeCurrency == Ui::CurrencyBadgeKind::None) return;
    if (out.currencyBadgeCount >= 4) return;
    if (badgeRect.w < 8.0f || badgeRect.h < 8.0f) return;
    out.currencyBadges[out.currencyBadgeCount++] = {badgeRect, out.activeCurrency};
}

} // namespace

bool Read(uintptr_t window, const ReadContext& ctx, Ui::Params& out) {
    out = {};
    const bool isMachine   = (ctx.vtableRva == A::MachineVtableRva);
    const bool isItem      = (ctx.vtableRva == A::ItemVtableRva);
    const bool isTaxRate   = (ctx.vtableRva == A::TaxRateVtableRva);
    const bool isRegDialog = (ctx.vtableRva == A::RegDialogVtableRva);

    if (isMachine)        out.kind = Ui::Kind::Machine;
    else if (isItem)      out.kind = Ui::Kind::Item;
    else if (isTaxRate)   out.kind = Ui::Kind::TaxRate;
    else if (isRegDialog) out.kind = Ui::Kind::RegDialog;

    out.activeCurrency = ResolveActiveCurrencyBadge();

    ChromeOptions opts{};
    opts.detectButtons = true;
    // CGUIVendingMachineWindow (sub_67AEC0:461156-461167) has 10 rows x 7 always-visible
    // talic CGUIItem widgets (28x28 spaced 15px apart; sub_67D9F0 never clears Visible).
    // Generic detectSlots would flood out.slots[48] with overlapping boxes across rows 0..5.
    // Likewise maxDepth=0 prevents recursing into the 4 top CGUIComboBox popup CGUIListBoxes
    // (which would HideAlpha their native dropdown backdrop and paint it behind rows).
    opts.detectSlots = !isMachine;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = isMachine ? 0 : 2;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    // Deduplicate overlapping boards (fixes CGUIVendingItemWindow +42268/+42408 Notice double-draw)
    out.chrome.boardCount = Ui::DeduplicateBoards(out.chrome.boards, out.chrome.boardCount);

    const UI::Windows::Rect winRect{out.chrome.x, out.chrome.y, out.chrome.w, out.chrome.h};

    if (isMachine) {
        // Explicit attached Close button (+668); never read unattached Help (+828)
        if (!out.chrome.hasClose && Mods::Windows::Readable(window + A::MachineCloseBtn, 64)) {
            UI::Windows::Button cb{};
            ReadButton(ctx, window + A::MachineCloseBtn, cb, true);
            if (cb.rect.w > 4.0f && cb.rect.h > 4.0f) {
                out.chrome.hasClose = true;
                out.chrome.close = cb.rect;
                out.chrome.closeHover = cb.hover;
                out.chrome.closePressed = cb.pressed;
                out.chrome.closeDisabled = cb.disabled;
                EraseDupButtons(out.chrome, cb.rect);
            }
        }

        // Bug 3.2 fix: Clamp header band cleanly above the 4 CGUIComboBoxes at y+28
        out.headerBottom = out.chrome.y + 27.0f;

        // Bug 3.1b fix: Explicitly style the 4 CGUIComboBox dropdown toggle buttons (+1312)
        // while keeping their popup CGUIListBox (+132) untouched.
        for (int i = 0; i < A::MachineComboCount && out.chrome.buttonCount < 24; ++i) {
            const uintptr_t combo = window + A::MachineComboBase + static_cast<uintptr_t>(i) * A::MachineComboStride;
            const uintptr_t toggleBtn = combo + A::ComboToggleBtnOffset;
            if (!Mods::Windows::Readable(toggleBtn, Rwc::Visible + 4)) continue;
            if (!Mods::Windows::Read<int>(toggleBtn + Rwc::Visible)) continue;
            UI::Windows::Button btn{};
            ReadButton(ctx, toggleBtn, btn, /*hideArt=*/false);
            if (btn.rect.w >= 8.0f && btn.rect.h >= 8.0f &&
                !HasNearButton(out.chrome.buttons, out.chrome.buttonCount, btn.rect)) {
                out.chrome.buttons[out.chrome.buttonCount++] = btn;
            }
        }

        // Bug 3.1a fix: Explicitly read CGUIPageListBoard (+114224) Prev/Next and page number buttons
        const uintptr_t pager = window + A::MachinePager;
        if (Mods::Windows::Readable(pager, Rwc::PageListShown + 2) &&
            Mods::Windows::Read<int>(pager + Rwc::Visible)) {
            HideAlpha(ctx, pager);
            const uintptr_t navBtns[2] = {pager + Rwc::PageListPrev, pager + Rwc::PageListNext};
            for (uintptr_t nav : navBtns) {
                if (out.chrome.buttonCount >= 24) break;
                if (!Mods::Windows::Readable(nav, Rwc::Visible + 4) || !Mods::Windows::Read<int>(nav + Rwc::Visible)) continue;
                UI::Windows::Button nb{};
                ReadButton(ctx, nav, nb, /*hideArt=*/false);
                if (nb.rect.w >= 8.0f && nb.rect.h >= 8.0f &&
                    !HasNearButton(out.chrome.buttons, out.chrome.buttonCount, nb.rect)) {
                    out.chrome.buttons[out.chrome.buttonCount++] = nb;
                }
            }
            const uintptr_t pageArr = Mods::Windows::Read<uintptr_t>(pager + Rwc::PageListArray);
            const uint16_t pageCount = (std::min<uint16_t>)(Mods::Windows::Read<uint16_t>(pager + Rwc::PageListShown), 12u);
            if (pageArr) {
                for (uint16_t i = 0; i < pageCount && out.chrome.buttonCount < 24; ++i) {
                    const uintptr_t pbAddr = pageArr + static_cast<uintptr_t>(i) * 300u;
                    if (!Mods::Windows::Readable(pbAddr, Rwc::Visible + 4)) break;
                    if (!Mods::Windows::Read<int>(pbAddr + Rwc::Visible)) continue;
                    UI::Windows::Button pb{};
                    ReadButton(ctx, pbAddr, pb, /*hideArt=*/true);
                    if (pb.rect.w >= 8.0f && pb.rect.h >= 8.0f &&
                        !HasNearButton(out.chrome.buttons, out.chrome.buttonCount, pb.rect)) {
                        out.chrome.buttons[out.chrome.buttonCount++] = pb;
                    }
                }
            }
        }

        // List board column header band, footer separator & hide raw 2px teal row dividers
        UI::Windows::Rect listRect{};
        if (Mods::Windows::Readable(window + A::MachineListBoard, Rwc::Visible + 4) &&
            ReadRect(window + A::MachineListBoard, listRect)) {
            out.hasColumnHeaderBand = true;
            out.columnHeaderBand = {listRect.x + 1.0f, listRect.y + 1.0f, listRect.w - 2.0f, 21.0f};
            out.hasFooterSeparator = true;
            out.footerSeparatorY = listRect.y + listRect.h + 3.0f;
        }
        for (int i = 0; i < A::MachineRowCount; ++i) {
            const uintptr_t div = window + A::MachineRowDividers + static_cast<uintptr_t>(i) * A::MachineRowDivStride;
            if (Mods::Windows::Readable(div, Rwc::ColorAlphaByte + 1)) {
                HideAlpha(ctx, div);
            }
        }

        // Bug 3.3 fix: Read the 10 primary listing rows; ONLY emit prominent Slot wells for OCCUPIED rows
        // (empty rows still receive subtle clean alternating backdrop strips without floating dark boxes).
        for (int i = 0; i < A::MachineRowCount; ++i) {
            const uintptr_t rowBase = window + A::MachineRowBase + static_cast<uintptr_t>(i) * A::MachineRowStride;
            const uintptr_t sock    = rowBase + A::MachineRowSocketOff;
            const uintptr_t rowBg   = rowBase + A::MachineRowBgOff;
            if (!Mods::Windows::Readable(sock, Rwc::SocketItem + 4)) continue;

            bool occupied = false;
            const uintptr_t item = Mods::Windows::Read<uintptr_t>(sock + Rwc::SocketItem);
            if (item && Mods::Windows::Readable(item, 96) &&
                Mods::Windows::Read<int>(item + Rwc::Visible) &&
                Mods::Windows::Read<int>(item + 92) != -1) {
                occupied = true;
            }

            bool selected = false;
            UI::Windows::Rect rr{};
            if (Mods::Windows::Readable(rowBg, Rwc::Color + 4) && ReadRect(rowBg, rr)) {
                const unsigned bgCol = Mods::Windows::Read<unsigned>(rowBg + Rwc::Color);
                // Native sub_67D420 sets selected highlight to 0x80A0... and unselected to 0xFFFFFFFF
                selected = occupied && (bgCol != 0xFFFFFFFFu) && ((bgCol >> 24) != 0u);
                if (selected) HideAlpha(ctx, rowBg);
                if (out.rowCount < 10) {
                    out.rowRects[out.rowCount] = rr;
                    out.rowActiveMask[out.rowCount] = occupied ? (selected ? 2u : 1u) : 0u;
                    ++out.rowCount;
                }
            }

            if (occupied && out.chrome.slotCount < 48 && Mods::Windows::Read<int>(sock + Rwc::Visible)) {
                UI::Windows::Rect sr{};
                if (ReadRect(sock, sr) && sr.w >= 16.0f && sr.h >= 16.0f) {
                    UI::Windows::Slot sl{};
                    sl.rect = sr;
                    sl.occupied = true;
                    sl.selected = selected;
                    sl.hover = ctx.cursorValid &&
                               ctx.cursorX >= sr.x && ctx.cursorX < sr.x + sr.w &&
                               ctx.cursorY >= sr.y && ctx.cursorY < sr.y + sr.h;
                    out.chrome.slots[out.chrome.slotCount++] = sl;
                }
            }
        }

        // T3.2: Gold / Cash currency icon badges on Machine (Cart Total & Price column header)
        if (out.activeCurrency != Ui::CurrencyBadgeKind::None) {
            UI::Windows::Rect cartRect{};
            const uintptr_t cartWidget = window + A::MachineCartTotalText;
            if (Mods::Windows::Readable(cartWidget, Rwc::Visible + 4) &&
                Mods::Windows::Read<int>(cartWidget + Rwc::Visible) &&
                ReadRect(cartWidget, cartRect) && cartRect.w > 2.0f) {
                // Keep strictly clear of Deselect button (~x+218) and Buy button (x+452)
                const UI::Windows::Rect cartZone{out.chrome.x + 220.0f, cartRect.y - 4.0f, 228.0f, cartRect.h + 8.0f};
                UI::Windows::Rect badge{};
                if (Ui::ComputeCurrencyBadgeRect(cartRect, cartZone, /*placeLeft=*/true, 15.0f, 5.0f, badge)) {
                    PushCurrencyBadge(out, badge);
                }
            }

            if (out.hasColumnHeaderBand) {
                UI::Windows::Rect priceHdr{};
                const uintptr_t priceHdrObj = window + A::MachineHeaderBase + A::MachineHeaderStride;
                if (Mods::Windows::Readable(priceHdrObj, Rwc::Visible + 4) &&
                    Mods::Windows::Read<int>(priceHdrObj + Rwc::Visible) &&
                    ReadRect(priceHdrObj, priceHdr)) {
                    UI::Windows::Rect badge{};
                    if (Ui::ComputeCurrencyBadgeRect(priceHdr, out.columnHeaderBand, /*placeLeft=*/true, 13.0f, 4.0f, badge)) {
                        PushCurrencyBadge(out, badge);
                    }
                }
            }
        }
    } else if (isItem) {
        out.itemManageMode = Mods::Windows::Readable(window + A::ItemModeFlag, 4) &&
                             (Mods::Windows::Read<int>(window + A::ItemModeFlag) != 0);

        UI::Windows::Rect listRect{};
        const bool hasList = Mods::Windows::Readable(window + A::ItemListBoard, Rwc::Visible + 4) &&
                             ReadRect(window + A::ItemListBoard, listRect);

        // Bug 3.6 fix: Clamp header cleanly above ItemListBoard (y+30)
        out.headerBottom = hasList ? (std::min)(out.chrome.y + 28.0f, listRect.y - 1.0f) : (out.chrome.y + 28.0f);

        // Hide raw native 2px teal row dividers (+4184)
        for (int i = 0; i < A::ItemRowCount; ++i) {
            const uintptr_t div = window + A::ItemRowDividers + static_cast<uintptr_t>(i) * A::ItemRowDivStride;
            if (Mods::Windows::Readable(div, Rwc::ColorAlphaByte + 1)) {
                HideAlpha(ctx, div);
            }
        }

        if (hasList) {
            out.hasColumnHeaderBand = true;
            out.columnHeaderBand = {listRect.x + 1.0f, listRect.y + 1.0f, listRect.w - 2.0f, 22.0f};
            out.hasFooterSeparator = true;
            out.footerSeparatorY = listRect.y + listRect.h + 3.0f;

            // Dynamic 5-vs-10 reflow guard: clip slots strictly inside live ItemListBoard rect
            int keptSlots = 0;
            for (int i = 0; i < out.chrome.slotCount; ++i) {
                if (RectCenterInside(out.chrome.slots[i].rect, listRect)) {
                    out.chrome.slots[keptSlots++] = out.chrome.slots[i];
                }
            }
            out.chrome.slotCount = keptSlots;

            // Bug 3.6 fix: Hide raw native teal 85x16 price backdrops (+6588 Manage / +25132 Register)
            // and style them as sleek recessed Ether input wells + record clean alternating row strips.
            const uintptr_t rowBase = out.itemManageMode ? A::ItemManageRowBase : A::ItemRegisterRowBase;
            for (int i = 0; i < A::ItemRowCount; ++i) {
                const uintptr_t rowAddr = window + rowBase + static_cast<uintptr_t>(i) * A::ItemRowStride;
                const uintptr_t sock    = rowAddr + A::ItemRowSocketOff;
                const uintptr_t priceBg = rowAddr + A::ItemRowPriceBgOff;

                UI::Windows::Rect sockRect{};
                const bool sockInList = Mods::Windows::Readable(sock, Rwc::SocketItem + 4) &&
                                        Mods::Windows::Read<int>(sock + Rwc::Visible) &&
                                        ReadRect(sock, sockRect) &&
                                        RectCenterInside(sockRect, listRect);
                if (!sockInList) continue;

                bool occupied = false;
                const uintptr_t item = Mods::Windows::Read<uintptr_t>(sock + Rwc::SocketItem);
                if (item && Mods::Windows::Readable(item, 96) &&
                    Mods::Windows::Read<int>(item + Rwc::Visible) &&
                    Mods::Windows::Read<int>(item + 92) != -1) {
                    occupied = true;
                }

                if (out.rowCount < 10) {
                    const float ry = (std::max)(listRect.y + 23.0f, sockRect.y - 3.0f);
                    const float rh = (std::min)(40.0f, (listRect.y + listRect.h - 2.0f) - ry);
                    if (rh > 12.0f) {
                        out.rowRects[out.rowCount] = {listRect.x + 2.0f, ry, listRect.w - 4.0f, rh};
                        out.rowActiveMask[out.rowCount] = occupied ? 1u : 0u;
                        ++out.rowCount;
                    }
                }

                if (Mods::Windows::Readable(priceBg, Rwc::ColorAlphaByte + 1) &&
                    Mods::Windows::Read<int>(priceBg + Rwc::Visible)) {
                    UI::Windows::Rect pr{};
                    if (ReadRect(priceBg, pr) && RectCenterInside(pr, listRect)) {
                        HideAlpha(ctx, priceBg);
                        if (out.chrome.inputCount < 12 &&
                            !HasNearRect(out.chrome.inputs, out.chrome.inputCount, pr)) {
                            out.chrome.inputs[out.chrome.inputCount++] = pr;
                        }
                    }
                }
            }

            // T3.2: Currency icon badge in Price header & Manage-mode Total Fee row
            if (out.activeCurrency != Ui::CurrencyBadgeKind::None) {
                UI::Windows::Rect priceHdr{};
                const uintptr_t priceHdrObj = window + A::ItemHeaderBase + A::ItemHeaderStride;
                if (Mods::Windows::Readable(priceHdrObj, Rwc::Visible + 4) &&
                    Mods::Windows::Read<int>(priceHdrObj + Rwc::Visible) &&
                    ReadRect(priceHdrObj, priceHdr)) {
                    UI::Windows::Rect badge{};
                    if (Ui::ComputeCurrencyBadgeRect(priceHdr, out.columnHeaderBand, /*placeLeft=*/true, 13.0f, 3.0f, badge)) {
                        PushCurrencyBadge(out, badge);
                    }
                }

                if (out.itemManageMode) {
                    UI::Windows::Rect feeRect{};
                    const uintptr_t feeObj = window + A::ItemFeeValue;
                    if (Mods::Windows::Readable(feeObj, Rwc::Visible + 4) &&
                        Mods::Windows::Read<int>(feeObj + Rwc::Visible) &&
                        ReadRect(feeObj, feeRect) && feeRect.w > 2.0f) {
                        UI::Windows::Rect badge{};
                        if (Ui::ComputeCurrencyBadgeRect(feeRect, winRect, /*placeLeft=*/false, 14.0f, 5.0f, badge)) {
                            PushCurrencyBadge(out, badge);
                        }
                    }
                }
            }
        }
    } else if (isRegDialog) {
        // Bug 3.7: CGUIVendingMachineRegDialogBox (275x225 modal)
        if (out.activeCurrency != Ui::CurrencyBadgeKind::None) {
            UI::Windows::Rect curTxt{};
            const uintptr_t curObj = window + A::RegDialogCurrencyText;
            if (Mods::Windows::Readable(curObj, Rwc::Visible + 4) &&
                Mods::Windows::Read<int>(curObj + Rwc::Visible) &&
                ReadRect(curObj, curTxt)) {
                UI::Windows::Rect badge{};
                if (Ui::ComputeCurrencyBadgeRect(curTxt, winRect, /*placeLeft=*/false, 14.0f, 5.0f, badge)) {
                    PushCurrencyBadge(out, badge);
                }
            }
        }
    }

    return true;
}

namespace {
using Binder = ModuleBinder<Ui::Params, &Read, &Ui::DrawBackdrop, &Ui::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIVendingWindows",
    A::kVtables,
    sizeof(A::kVtables) / sizeof(A::kVtables[0]),
    &Binder::Read,
    &Binder::Backdrop,
    &Binder::Frame,
};
} // namespace

const ModuleDescriptor& Descriptor() {
    return kDescriptor;
}

} } }
