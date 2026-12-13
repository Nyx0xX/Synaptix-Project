#include "mods/windows/WindowRegistry.h"
#include "mods/windows/CGUISelectedWindows.h"
#include "mods/windows/CGUIPartyWindow.h"
#include "mods/windows/CGUIAttackPartWindow.h"
#include "mods/windows/CGUIMiniMapWindow.h"
#include "mods/windows/CGUIChatInputWindow.h"
#include "mods/windows/CGUIAutoTakeItemWindow.h"
#include "mods/windows/CGUITrunkWindow.h"
#include "mods/windows/CGUILockWindow.h"
#include "mods/windows/CGUITradeWindow.h"
#include "mods/windows/CGUIVendingWindows.h"
#include "mods/windows/CGUIExchangeWindow.h"
#include "mods/windows/CGUICashShopWindows.h"
#include "mods/windows/CGUIItemCraftWindows.h"
#include "mods/windows/CGUIClassWindows.h"
#include "mods/windows/CGUIPortalWindows.h"
#include "mods/windows/CGUIGuildWindows.h"
#include "mods/windows/CGUIPatriarchWindows.h"
#include "mods/windows/CGUIRankingVoteWindows.h"
#include "mods/windows/CGUIChipWarWindows.h"
#include "mods/windows/CGUIBattleWindows.h"
#include "mods/windows/CGUIEventNoticeWindows.h"
#include "mods/windows/CGUIUnitWindows.h"
#include "mods/windows/CGUIMiningWindows.h"
#include "mods/windows/CGUIPopWindow.h"
#include "mods/windows/CGUISystemWindows.h"

namespace Mods { namespace Windows {

const ModuleDescriptor* const* AllModules(size_t& count) {
    static const ModuleDescriptor* const kModules[] = {
    &CGUISelectedWindows::Descriptor(),
    &CGUIPartyWindow::Descriptor(),
    &CGUIAttackPartWindow::Descriptor(),
    &CGUIMiniMapWindow::Descriptor(),
    &CGUIChatInputWindow::Descriptor(),
    &CGUIAutoTakeItemWindow::Descriptor(),
    &CGUITrunkWindow::Descriptor(),
    &CGUILockWindow::Descriptor(),
    &CGUITradeWindow::Descriptor(),
    &CGUIVendingWindows::Descriptor(),
    &CGUIExchangeWindow::Descriptor(),
    &CGUICashShopWindows::Descriptor(),
    &CGUIItemCraftWindows::Descriptor(),
    &CGUIClassWindows::Descriptor(),
    &CGUIPortalWindows::Descriptor(),
    &CGUIGuildWindows::Descriptor(),
    &CGUIPatriarchWindows::Descriptor(),
    &CGUIRankingVoteWindows::Descriptor(),
    &CGUIChipWarWindows::Descriptor(),
    &CGUIBattleWindows::Descriptor(),
    &CGUIEventNoticeWindows::Descriptor(),
    &CGUIUnitWindows::Descriptor(),
    &CGUIMiningWindows::Descriptor(),
    &CGUIPopWindow::Descriptor(),
    &CGUISystemWindows::Descriptor(),
    };
    count = sizeof(kModules) / sizeof(kModules[0]);
    return kModules;
}

} }
