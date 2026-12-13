#pragma once
#include <cstdint>
#include <cstddef>
namespace Addresses { namespace RecreateWindowChrome {
// CGUIMacroWindow constructor/init/event, sub_711770 / sub_711B40 / sub_711FD0.
inline constexpr uintptr_t MacroTabFirst = 760, MacroTabStride = 300, MacroSelectedTab = 1660, MacroTabVtableRva = 0x6AD21C;
inline constexpr uintptr_t MacroStringsRva = 0x23BD4C0, MacroGetStringRva = 0x1DE430;
inline constexpr unsigned MacroFirstTabString = 0x98C;
// Macro pages and group boxes, constructors sub_715F50 / 714480 / 7152C0.
// Primary group tables verified against deleting-destructor entries in RF_Online.bin.
inline constexpr uintptr_t MacroPageVtables[3] = {0x6BB2DC,0x6BAF2C,0x6BB15C};
inline constexpr uintptr_t MacroGroupVtables[3] = {0x6BB23C,0x6BADE4,0x6BB0BC};
inline constexpr uintptr_t MacroGroupHeader = 132, MacroGroupLeft = 432, MacroGroupRight = 520, MacroGroupBody = 608, MacroGroupExpanded = 696;
inline constexpr uintptr_t MacroPotionSlider = 724, MacroPotionSpin = 1228, MacroPotionItem = 2256;
// sub_616790/616B60/616C30 (slider), sub_6170A0/617410/6175E0 (spin), sub_715B50 (slot backing).
inline constexpr uintptr_t SliderVtableRva=0x6AED1C, SpinVtableRva=0x6AEDEC, ItemVtableRva=0x6AD774;
inline constexpr uintptr_t SliderThumb=152, SliderLeft=240, SliderRight=328, SliderFill=416;
inline constexpr uintptr_t SpinInput=148, SpinLeft=596, SpinRight=756, MacroPotionSlot=3348;
inline constexpr uintptr_t MacroActionItems = 720, MacroActionStride = 0x444, MacroChatInputs = 724, MacroChatStride = 448;
// sub_713F60/713FE0: two five-cell action backing sprites; sub_714D40/714EC0: chat ordinal strip.
inline constexpr uintptr_t MacroActionBacking[2]={11640,11728}, MacroChatNumbers=2964, InputVtableRva=0x6AD6A4;
inline constexpr uintptr_t MacroAutoVisual = 712, ObjectVtableRva = 0x6ADF04;
// Windows of the chrome family. Every one is a CGUIObject-derived window whose draw trio sits in its own class table (slot 8 sub_5E6C40, slot 9 sub_5E6AB0,
// slot 10 (+40) the plain draw). The primary vtable is the LAST address a ctor writes (decompilation comment of the class `vftable'). Checked against
// the 4.15 image: slot 10 is sub_633B90 for Skill, Force, Journal, PostList (Mailbox), Option and Macro; CGUIBuddyWindow has its own plain draw sub_6991F0.
inline constexpr uintptr_t PlainExpectedRva = 0x233B90, BuddyPlainExpectedRva = 0x2991F0;
inline constexpr uintptr_t SkillVtableRva = 0x6B464C, ForceVtableRva = 0x6B41B4, JournalVtableRva = 0x6B9A74, MailboxVtableRva = 0x6BC00C,
                           MailboxReadVtableRva = 0x6BC1BC, MailboxWriteVtableRva = 0x6BC2EC,
                           OptionVtableRva = 0x6B7E84, MacroVtableRva = 0x6BACBC, BuddyVtableRva = 0x6B476C,
                           RecallWindowVtableRva = 0x6B338C, MobControlVtableRva = 0x6B31A4,
                           ShopVtableRva = 0x6B25E4, CombineVtableRva = 0x6B35BC, CombineResultVtableRva = 0x6B34AC,
                           UpgradeVtableRva = 0x6B3F34, CharInfoVtableRva = 0x6B006C, HelpVtableRva = 0x6B6F4C,
                           NpcSelectVtableRva = 0x6B222C, NpcQuestJournalVtableRva = 0x6B9F14,
                           BriefingVtableRva = 0x6B9664, SmallBriefingVtableRva = 0x6B69BC,
                           QuestRewardVtableRva = 0x6BA024;
inline constexpr uintptr_t PlainSlot = 40;  // byte offset of slot 10 inside a class table
// Verified primary vtables in RF_Online.bin, not legacy secondary-table constants.
inline constexpr uintptr_t InventoryVtableRva=0x6B0CF4, EquipmentVtableRva=0x6B0BE4, BagVtableRva=0x6B0AE4;
inline constexpr uintptr_t QuestProgressVtableRva=0x6B9C5C;
inline constexpr uintptr_t OreVtableRva=0x6B13B4, OreRvrVtableRva=0x6B14C4;
inline constexpr uintptr_t RadarVtableRva=0x6B828C;
// CGUIChatWindow primary vtable, with native tabs and input board from sub_709C80.
inline constexpr uintptr_t ChatVtableRva=0x6BAA34, ChatTabs=6344, ChatTabStride=300,
                           ChatInputBoard=5628, ChatFilter=7992, ChatFilterChecks=8232,
                           ChatFilterCheckStride=88, ChatSelected=11256;
// CGUIBuddyWindow (0x6B476C) & CGUIPageBoard (0x6B248C) verified from sub_696A80..sub_6991F0 and sub_6689B0..sub_668DF0.
inline constexpr uintptr_t ButtonExVtableRva = 0x6AD21C, PageBoardVtableRva = 0x6B248C, TextVtableRva = 0x6AEEC4;
inline constexpr uintptr_t ButtonState = 36, ButtonTextOffset = 160, OutlineBorderAlphaByte = 139;
inline constexpr uintptr_t BuddyTabs = 760, BuddyTabStride = 300, BuddySelectedTab = 1660,
                           BuddySortArrow = 1664, BuddySelectedRow = 1752, BuddyPager = 1756,
                           BuddyRowsOuter = 2688, BuddyRowsInner = 2776, BuddyRowBoxStride = 176,
                           BuddyListRows = 4448, BuddyListRowStride = 388, BuddyListOnline = 112,
                           BuddyListHeaders = 8968, BuddyListHeaderStride = 140,
                           BuddyListButtons = 9472, BuddyListButtonStride = 300, BuddyListContainer = 10372,
                           BuddyBlockRows = 10500, BuddyBlockRowStride = 288, BuddyBlockWhisper = 112, BuddyBlockChat = 200,
                           BuddyBlockHeaders = 13380, BuddyBlockHeaderStride = 140,
                           BuddyBlockButtons = 14136, BuddyBlockButtonStride = 300, BuddyBlockContainer = 14736;
inline constexpr uintptr_t PageBoardBack = 128, PageBoardNext = 428, PageBoardTextBg = 728,
                           PageBoardText = 816, PageBoardCurrent = 928, PageBoardTotal = 930;
// Global modal dialogs derived from CGUIDialogBox (primary vtable at [this+0], slot 10 = sub_633B90): sub_5FCC80, sub_5FD8D0, sub_6C9430.
inline constexpr uintptr_t DialogNumInputVtableRva = 0x6ADD24, DialogInputVtableRva = 0x6ADE14,
                           DialogMessageVtableRva = 0x6B778C;
inline constexpr uintptr_t DialogType = 326, DialogOkButton = 340, DialogCancelButton = 640,
                           DialogBackground = 1104, DialogInputCount = 1356, DialogInputArray = 1360,
                           DialogInputStride = 568, DialogMessageScroll = 1452,
                           DialogNumBacking = 1552, DialogNumUp = 1640, DialogNumDown = 1800;
// CGUIOptionWindow (0x6B7E84) verified from sub_6D8D00 / sub_6D9440 / sub_6DB060 / sub_6DB610 / sub_6DB700 / sub_6DB7C0.
inline constexpr uintptr_t OptionButtons[3] = {924, 1224, 1524};
inline constexpr uintptr_t OptionSoundHeading = 1824, OptionSoundSliders = 2496, OptionSoundSliderCount = 3,
                           OptionEaxRadios = 5232, OptionEaxSelected = 5632,
                           OptionSpecialRadios = 5636, OptionSpecialSelected = 6036,
                           OptionGfxHeading = 6040, OptionGfxSliders = 6824, OptionGfxSliderCount = 6,
                           OptionSliderStride = 912, OptionCameraRadios = 12936, OptionCameraSelected = 13376,
                           OptionCameraCount = 5, OptionAutoHeading = 13380, OptionAutoModeRadios = 13492,
                           OptionAutoModeSelected = 14692, OptionAutoChecks = 13892, OptionAutoCheckCount = 4,
                           OptionMiscHeading = 14696, OptionMiscChecks = 15704, OptionMiscCheckCount = 8,
                           OptionViewRangeText = 6488, OptionEnvText = 6712,
                           OptionRadioStride = 88, OptionCheckStride = 88;
inline constexpr uintptr_t ViewRangeSceneRva = 0x114F20, DrawRangeDotsRva = 0x3883C0, GetAvatarPosRva = 0x74D0,
                           AvatarMgrGlobalRva = 0x23BB9A0, AvatarSeeDistOffset = 0xE1C, AvatarGmOffset = 0x3FCC;
inline constexpr uintptr_t EquipmentItems=324, EquipmentBacking=16704, EquipmentCount=15;
inline constexpr uintptr_t BagItems=600, BagCount=20, BagClose=440;
inline constexpr uintptr_t ItemStride=0x444, SpriteStride=88;
// CGUIPostListWindow (0x6BC00C), CGUIPageListBoard (0x6B2524), CGUIPostReadWindow (0x6BC1BC), CGUIPostWriteWindow (0x6BC2EC).
inline constexpr uintptr_t MailboxItemContVtableRva = 0x6BC0DC, PageListBoardVtableRva = 0x6B2524;
inline constexpr uintptr_t MailListHeaders = 760, MailListHeaderStride = 300, MailListHeaderCount = 4,
                           MailListCheckAll = 1960, MailListButtons = 2164, MailListButtonStride = 300,
                           MailListSelected = 3512, MailListRows = 3524, MailListRowStride = 744, MailListRowCount = 10,
                           MailRowCheck = 560, MailRowSelectFlag = 652, MailRowSelectSprite = 656, MailListPager = 10964;
inline constexpr uintptr_t PageListPrev = 132, PageListNext = 292, PageListCount = 676, PageListArray = 680, PageListShown = 686;
inline constexpr uintptr_t MailReadButtons = 760, MailReadButtonStride = 300, MailReadButtonCount = 4,
                           MailReadSender = 2184, MailReadTitle = 2408, MailReadBody = 2520,
                           MailReadDalant = 2728, MailReadDalantLabel = 2840, MailReadItem = 2972,
                           MailReadItemBacking[4] = {4064, 4152, 4240, 4328};
inline constexpr uintptr_t MailWriteButtons = 760, MailWriteButtonStride = 300, MailWriteButtonCount = 2,
                           MailWriteItem = 2212, MailWriteItemBacking[4] = {3304, 3392, 3480, 3568},
                           MailWriteInputs = 3656, MailWriteInputStride = 448, MailWriteInputCount = 4;

// Window / sprite fields shared by every CGUIObject: +4 x, +8 y, +12 w, +16 h (absolute screen coordinates), +40 visible dword,
// +50 / +52 texture ids read by sub_5FF490, +56 colour dword (high byte alpha).
inline constexpr uintptr_t X = 4, Y = 8, W = 12, H = 16, Visible = 40, TextureA = 50, TextureB = 52, Color = 56;
// Child lists (std::list of CGUIObject*, node = {next, prev, value @ +8}): the controls and sprites drawn first (dword 22, +88: allocator, +92 head, +96 size)
// and the sub-windows drawn after them (dword 47, +188: allocator, +192 head, +196 size). CGUIContainer (primary vtable VA 0xAAD2D4) keeps its own list at +88.
inline constexpr uintptr_t KidsList = 88, SubsList = 188, ListHead = 4, ListSize = 8, NodeValue = 8;
inline constexpr uintptr_t ContainerVtableRva = 0x6AD2D4;
// Survey S5a (Skill, Force, Journal, Mailbox, Macro, Buddy): every window starts its child list with the same title group. Native title strip = sprite
// 0x6ADFF4 at (window x + 5, y + 6), height 22, width window - 10; title text 0x6AEEC4; close button = button 0x6AD184 (24x14) at y + 10 whose right
// edge is 9-10 px inside the window; a second button 0x6AD184 at x + 9 is a left ornament. Skill and Force also have a solid background child 0x6ADA5C
// (colour 0xD8222628) covering the window rectangle; the other windows draw their background with their own texture / colour dword (+56).
inline constexpr uintptr_t SpriteVtableRva = 0x6ADFF4, ButtonVtableRva = 0x6AD184, BackgroundVtableRva = 0x6ADA5C;
inline constexpr int OrnamentInsetX = 9;
inline constexpr int TitleInsetX = 5, TitleInsetY = 6, TitleHeight = 22, CloseInsetY = 10, CloseHeight = 14, CloseWidth = 24;
inline constexpr uintptr_t ColorAlphaByte = Color + 3;
// CGUISFWindow / CGUISkillForceBoard / row, sub_693410/6936C0/693F50/692AD0/691C40.
inline constexpr uintptr_t SfTabs=1148, SfSelected=1152, SfHighlight=1156, SfBoards=1320, SfTabCount=1324, SfFooter=1060;
inline constexpr uintptr_t SfBoardStride=1212, SfBoardVtableRva=0x6B449C, SfViewport=140, SfScroll=272;
inline constexpr uintptr_t SfGroupCount=136, SfGroups=268, SfGroupStride=456, SfHeader=128, SfBody=328;
inline constexpr uintptr_t SfRowVtableRva=0x6B43EC, SfIconBacking=140, SfIcon=228, SfExpTrack=1544, SfExpFill=1632, SfExpText=1740, SfSeparator=1872;
inline constexpr uintptr_t ObjectExVtableRva=0x6ADF7C, ImageTextVtableRva=0x6AF02C, ScrollVtableRva=0x6AE75C, ScrollThumbVtableRva=0x6AE6B4;
inline constexpr uintptr_t ScrollUp=140, ScrollDown=300, ScrollThumb=460;
// Survey: Skill/Force strip x+5,y+6,width217 on a 228px window; Help strip x+7,y+6,width217 on a 232px window.
inline bool TitleMatches(bool skillForce,int x,int y,int w,int h,int wx,int wy,int ww) {
    const int inset=x-wx;
    return (inset==5 || inset==6 || (skillForce && inset==7)) && y==wy+TitleInsetY && h==TitleHeight &&
        (w==ww-2*inset || (skillForce && w==ww-2*inset-1));
}
// sub_619720/619830 stores glyph ordinals, not ASCII; sub_692990
// supplies "%.2f%%" and normalizes its bar at 99.99 percent.
inline bool DecodeSkillForceExp(const uint8_t* glyphs,size_t length,char (&text)[8],float& ratio) {
    if(!glyphs || length<5 || length>7 || glyphs[length-1]!=10 || glyphs[length-4]!=11) return false;
    unsigned hundredths=0;
    for(size_t i=0;i<length-1;++i) {
        if(i==length-4) continue;
        if(glyphs[i]>9) return false;
        hundredths=hundredths*10+glyphs[i];
    }
    for(size_t i=0;i<length;++i) text[i]=i==length-1?'%':i==length-4?'.':static_cast<char>('0'+glyphs[i]);
    text[length]=0;ratio=hundredths>=9999?1.0f:hundredths/9999.0f;return true;
}
inline bool DecodeRecallRatioText(const uint8_t* glyphs,size_t length,char (&text)[24],float& ratio) {
    if(!glyphs || length==0) return false;
    size_t pos=0; unsigned long long lhs=0, rhs=0; bool seenDigit=false, seenSlash=false, seenRhs=false, prevSpace=false;
    for(size_t i=0;i<length && pos+1<sizeof(text);++i) {
        const uint8_t g=glyphs[i];
        if(g<=9) {
            text[pos++]=static_cast<char>('0'+g); prevSpace=false;
            if(!seenSlash) { lhs=lhs*10+g; seenDigit=true; } else { rhs=rhs*10+g; seenRhs=true; }
        } else if(g==12) {
            if(pos>0 && text[pos-1]!=' ' && pos+1<sizeof(text)) text[pos++]=' ';
            if(pos+1<sizeof(text)) text[pos++]='/';
            prevSpace=false; seenSlash=true;
        } else if(g==0xFF) {
            if(seenDigit && !prevSpace) { text[pos++]=' '; prevSpace=true; }
        } else {
            return false;
        }
    }
    while(pos>0 && text[pos-1]==' ') --pos;
    text[pos]=0;
    if(!seenDigit || !seenSlash || !seenRhs) return false;
    ratio=rhs>0?static_cast<float>(static_cast<double>(lhs)/static_cast<double>(rhs)):0.0f;
    if(ratio<0.0f) ratio=0.0f; else if(ratio>1.0f) ratio=1.0f;
    return true;
}
// CGUIRecallWindow (0x6B338C, slot 10 = sub_633B90) & CGUIRecallUnit (0x6B32C4), sub_67FF30..sub_681D50.
inline constexpr uintptr_t RecallUnitVtableRva = 0x6B32C4;
inline constexpr uintptr_t RecallOutline = 328, RecallDockButton = 904, RecallFooter = 1064,
                           RecallViewport = 1164, RecallBoard = 1292, RecallScroll = 1420;
inline constexpr uintptr_t RecallUnitState = 128, RecallUnitIcon = 360, RecallUnitLabel = 1452,
                           RecallUnitHpBar = 1540, RecallUnitFpBar = 1648, RecallUnitExpBar = 1756,
                           RecallUnitHpText = 1864, RecallUnitFpText = 1996,
                           RecallUnitExpTextBg = 2128, RecallUnitExpText = 2216,
                           RecallUnitSeparator = 2348, RecallUnitTint = 2436;
inline constexpr float RecallHpFpBarMaxW = 132.0f, RecallExpBarMaxW = 52.0f;
// CGUIMobControl (0x6B31A4, slot 10 = sub_633B90), sub_67E750..sub_67FA90.
inline constexpr uintptr_t MobBgObject = 324, MobName = 412, MobLevel = 524, MobTimerIcon = 656,
                           MobTimerBar = 744, MobTimerText = 852,
                           MobHpBar = 964, MobFpBar = 1072, MobHpText = 1180, MobFpText = 1312,
                           MobExpBar = 1444, MobExpSub = 1552, MobExpText = 1640,
                           MobTabBtn = 1772, MobTrayFrame = 1860, MobTray = 1948, MobTrayBg = 2076,
                           MobCmdButtons = 2204, MobCmdStride = 160, MobTrayOpen = 2684;
inline constexpr float MobHpFpBarMaxW = 130.0f;
// CGUISocket (0x6AD7F4), sub_5F5BF0 / sub_668790.
inline constexpr uintptr_t SocketVtableRva = 0x6AD7F4, SocketItem = 88;
// CGUIShopWindow (0x6B25E4, slot 10 = sub_633B90), sub_669F10 / sub_66A3A0 / sub_66BC70..sub_66BE50.
inline constexpr uintptr_t ShopSelectedTab = 328, ShopTabs = 608, ShopTabStride = 300, ShopTabCount = 3,
                           ShopOkButton = 1956, ShopSockets = 2736, ShopSocketStride = 92, ShopSocketCount = 20,
                           ShopPager = 4576, ShopTotalLabel = 5532;
inline constexpr uintptr_t ShopCurrencyLabels[4] = {1508, 1620, 1732, 1844};
inline constexpr uintptr_t ShopCurrencyValues[4] = {5644, 5756, 5868, 5980};
// CGUIItemCombineWindow (0x6B35BC, slot 10 = sub_633B90), sub_685600 / sub_6858F0 / sub_686320 / sub_686640.
inline constexpr uintptr_t CombineButton = 920, CombineSockets = 1080, CombineSocketStride = 92, CombineSocketCount = 5,
                           CombineAnimRing = 7000, CombineAnimCore = 7164,
                           CombinePending = 7328, CombineAnimating = 7332;
// CGUIItemCombineResultWindow (0x6B34AC, slot 10 = sub_633B90), sub_682FF0 / sub_683300.
inline constexpr uintptr_t CombineResultTitle = 340, CombineResultOk = 1348, CombineResultContinue = 1648,
                           CombineResultPager = 1948, CombineResultSockets = 9432, CombineResultSelectBoxes = 9984,
                           CombineResultSocketStride = 92, CombineResultSocketCount = 6, CombineResultSelected = 10628;
// CGUIItemUpgradeWindow (0x6B3F34, slot 10 = sub_633B90; +128 vtable 0x6B3F28 slot 0 = sub_68D530), sub_68CAB0 / sub_68CD90 / sub_68D750 / sub_68D870.
inline constexpr uintptr_t UpgradeRateText = 920, UpgradeCostText = 1032, UpgradeRateTier = 1144,
                           UpgradeItems = 1148, UpgradeItemCount = 6,
                           UpgradeBackings = 7700, UpgradeButton = 8228, UpgradeCloseButton = 600, UpgradeHelpButton = 760,
                           UpgradeEventVtableRva = 0x6B3F28, UpgradeEventExpectedRva = 0x28D530, UpgradeEventSelfOffset = 128,
                           UpgradePostMessageRva = 0x234100, UpgradeSendMsgId = 0x584u;
// CGUICharInfoWindow (0x6B006C, slot 10 = sub_633B90), sub_63ACA0..sub_63BEA0; boards at +1488/+16460/+17656 derive from CGUITabBoard (sub_5F9510).
inline constexpr uintptr_t CharInfoOutline = 324, CharInfoTabs = 1060, CharInfoTabStride = 88, CharInfoTabCount = 3,
                           CharInfoHighlight = 1324, CharInfoResizeBar = 18852;
inline constexpr uintptr_t CharInfoBoard = 1488, CharInfoBoardVtableRva = 0x6AFE1C,
                           CharActionBoard = 16460, CharActionBoardVtableRva = 0x6AFEFC,
                           CharAuxBoard = 17656, CharAuxBoardVtableRva = 0x6AFFAC;
// CGUICharInfoBoard (0x6AFE1C): stats (9+14+7), combat/special PT bars (6+3), elemental resist bars (4).
inline constexpr uintptr_t CharStatLabels = 1196, CharStatStride = 112, CharHonorLabels = 13404,
                           CharPtSub1Text = 6348, CharPtSub1Sprite = 6460,
                           CharPtSub2Text = 9868, CharPtSub2Sprite = 9980,
                           CharPtPlates = 6548, CharPtTexts = 7748, CharPtBars = 8428, CharPtPcts = 9076,
                           CharPt2Plates = 10068, CharPt2Texts = 10668, CharPt2Bars = 11004, CharPt2Pcts = 11328,
                           CharElemPlates = 11724, CharElemBars = 12524, CharElemTexts = 12956;
// CGUIHelpWindow (0x6B6F4C, slot 10 = sub_633B90), sub_6C38D0..sub_6C3FD0.
inline constexpr uintptr_t HelpOutline = 324, HelpBoard = 900, HelpBoardVtableRva = 0x6AF13C;
// CGUINpcSelectWindow (0x6B222C, slot 10 = sub_633B90), sub_6653A0..sub_666E50.
inline constexpr uintptr_t NpcSelectOutline = 324, NpcSelectBoard = 740, NpcSelectScroll = 948,
                           NpcSelectOptionCount = 1860, NpcSelectOptions = 1864,
                           NpcSelectOptionStride = 300, NpcSelectOptionMax = 10;
// CGUINpcQuestJournalWindow (0x6B9F14, slot 10 = sub_633B90) & CGUINpcQuestPanel (0x6B9E3C), sub_7045F0..sub_705F50.
inline constexpr uintptr_t NpcQuestPanelVtableRva = 0x6B9E3C, JournalPagerVtableRva = 0x6B2524,
                           NpcQuestPanelPtr = 2588, NpcQuestBoard = 2592, NpcQuestScroll = 2800,
                           NpcQuestDetail = 148, NpcQuestDetailText = 276, NpcQuestDetailScroll = 484,
                           NpcQuestPager = 13140, NpcQuestAcceptButton = 13836;
// CGUIBriefingWindow (0x6B9664, slot 10 = sub_633B90) & CGUIBriefingBoard (0x6B9514), sub_6F8220..sub_6FA680.
inline constexpr uintptr_t BriefingBoardVtableRva = 0x6B9514,
                           BriefingBoardOut1 = 128, BriefingBoardOut2 = 216,
                           BriefingBoardTopLine = 307, BriefingBoardBotLine = 311,
                           BriefingPortrait = 436, BriefingPortraitBg = 740,
                           BriefingRewardExt = 960, BriefingBoard = 1108,
                           BriefingCloseButton = 1664, BriefingNextButton = 1828;
// CGUISmallBriefingWindow (0x6B69BC, slot 10 = sub_633B90), sub_6BDE60..sub_6BE190.
inline constexpr uintptr_t SmallBriefingSprite = 324;
// CGUIQuestRewardWindow (0x6BA024, slot 10 = sub_633B90), sub_706210..sub_707900.
inline constexpr uintptr_t QuestRewardBoard = 324, QuestRewardItemContainer = 2548,
                           QuestRewardSockets = 2900, QuestRewardSelectBoxes = 3452,
                           QuestRewardSocketStride = 92, QuestRewardSocketCount = 6,
                           QuestRewardSelected = 10560, QuestRewardOkButton = 10788;
} }
