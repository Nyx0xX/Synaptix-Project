#pragma once
// Ether window chrome (Recreate In-Game UI, slice S5). Pure draw: rectangles in, vertices out; nothing is read from the game here.
// S5a survey overlay: outlines every visible native child of a window and numbers it with its index in the child list, so a screenshot
// can be matched with the survey log. S5b chrome: `DrawBackdrop` runs BEFORE the native draw (panel and title bar, the native background and title
// strip are hidden meanwhile), `DrawFrame` AFTER it (border, corner brackets, close mark over the native close button).
#include "imgui.h"
namespace UI { namespace RecreateWindowChrome {
struct SurveyBox { float x = 0, y = 0, w = 0, h = 0; int index = 0; bool container = false; };
inline constexpr int SurveyMax = 48;
struct SurveyParams { float x = 0, y = 0, w = 0, h = 0, time = 0; int count = 0; SurveyBox boxes[SurveyMax]; };

void BindFonts(ImFont* text);
ImFont* TextFont();
// Inside an ImGui frame: bakes the glyphs the overlay uses, so the in-pass draw never grows the atlas.
void Prewarm();
void DrawSurvey(ImDrawList* d, const SurveyParams& params);

// Live rectangles of one window, absolute screen pixels. The title strip is the native strip (window x + 5, y + 6, w - 10, 22); the close
// rectangle is the native close button (24x14), valid only when `hasClose`.
struct ChromeParams {
    float x = 0, y = 0, w = 0, h = 0, time = 0;
    bool contentOnly=false;
    float titleX = 0, titleY = 0, titleW = 0, titleH = 0;
    bool hasClose = false, closeHover = false, closePressed = false, closeDisabled = false; float closeX = 0, closeY = 0, closeW = 0, closeH = 0;
    bool hasOrnament = false, ornamentIsHelp = false, ornamentHover = false, ornamentPressed = false; float ornamentX = 0, ornamentY = 0, ornamentW = 0, ornamentH = 0;
    struct MacroTab { bool shown = false, active = false, hover = false, disabled = false; float x = 0, y = 0, w = 0, h = 0; char label[48] = {}; };
    MacroTab macroTabs[3];
    struct Well { float x=0,y=0,w=0,h=0; };
    int inventorySlotCount=0;
    Well inventorySlots[20];
    bool inventoryActive[20] = {};
    struct ButtonArt { Well rect; bool hover=false,pressed=false,disabled=false; };
    struct PotionControls {
        bool shown=false,hover=false,pressed=false,disabled=false;
        Well track,thumb,spin,input,slot;
        ButtonArt arrows[2];
    };
    struct ActionCell { Well rect; bool occupied=false,hover=false; };
    struct ChatField { Well rect; bool focused=false,hover=false,disabled=false; };
    struct MacroGroup {
        float x=0,y=0,w=0,h=0; bool expanded=false,hover=false; int accent=0,wellCount=0; Well wells[12]; PotionControls potion;
        int actionCount=0,chatCount=0,autoOrdinal=0;
        ActionCell actions[10]; ChatField chat[5];
        bool hasAuto=false; ButtonArt autoButton;
    };
    int macroGroupCount=0;
    MacroGroup macroGroups[3];
    struct SfTab { Well rect; bool selected=false,hover=false; };
    struct InventoryCurrency { bool shown=false; Well panel; } inventoryCurrency;
    struct Chat {
        bool shown=false,hasInput=false,hasFilter=false; Well input,filter,hide,scroll,thumb;
        ButtonArt rail[6]; // close, mode, resize, filter, scroll up, scroll down
        int tabCount=0; SfTab tabs[4];
        struct Check { Well rect; bool checked=false,hover=false; };
        int checkCount=0; Check checks[14];
    } chat;
    struct QuestProgress {
        bool shown=false,hasDetail=false,hasClose=false,closeHover=false,closePressed=false;
        Well strip,detail,close;
        bool hasOre=false,oreVisible=false,oreHover=false; Well ore;
        int count=0;SfTab icons[8];
    } progress;
    struct Ore { bool shown=false; unsigned percent=0,monsters=0; } ore;
    struct Radar { bool shown=false,collapsed=false,mailUnread=false; Well board,button; float angle=0,heading=0; int buttonCount=0; ButtonArt controls[5]; int kinds[5]={}; ImTextureID terrain=0,terrainDetail[2]={},terrainHigh=0; ImVec2 terrainUv[4],terrainDetailUv[2][4],terrainHighUv[4]; ImVec2 terrainMax{1,1},terrainDetailMax[2]={{1,1},{1,1}},terrainHighMax{1,1}; } radar;
    struct JournalRow { Well rect; bool hover=false; };
    struct Journal {
        bool shown=false,hasFooter=false,hasActive=false,activeChecked=false,activeHover=false; Well footer,active;
        int tabCount=0,rowCount=0; SfTab tabs[5]; JournalRow rows[24];
        int pageCount=0;
        SfTab pages[12];
    } journal;
    struct SfSection { Well rect; bool expanded=false,hover=false; };
    struct SfRow { Well rect,icon,track,expText; bool hover=false,hasExp=false; float progress=0; char percent[8]={}; };
    struct SkillForce {
        bool shown=false,force=false,hasFooter=false,hasScroll=false,hasThumb=false;
        Well viewport,footer,scroll; ButtonArt scrollButtons[2],thumb;
        int tabCount=0,sectionCount=0,rowCount=0;
        SfTab tabs[8]; SfSection sections[8]; SfRow rows[48];
    } skillForce;
    struct BuddyRow {
        Well rect, onlineIcon, whisperCheck, chatCheck;
        bool occupied = false, online = false, selected = false, hover = false,
             whisperBlocked = false, chatBlocked = false, whisperHover = false, chatHover = false;
    };
    struct BuddyButton {
        ButtonArt button;
        bool hasChevron = false, chevronLeft = false;
        float chevronLeftLimit = 0, chevronRightLimit = 0;
    };
    struct Buddy {
        bool shown = false, blockTab = false, hasPageBg = false, hasBack = false, hasNext = false;
        int tabCount = 0, headerCount = 0, rowCount = 0, buttonCount = 0, sortColumn = -1;
        SfTab tabs[3];
        SfTab headers[3];
        BuddyRow rows[10];
        Well pageBg;
        BuddyButton back, next;
        ButtonArt buttons[3];
    } buddy;
    struct Dialog {
        bool shown = false, hasScroll = false, hasThumb = false;
        int inputCount = 0, buttonCount = 0, spinCount = 0;
        ChatField inputs[8];
        ButtonArt buttons[2], spinButtons[2], scrollButtons[2], thumb;
        Well scroll;
    } dialog;
    struct OptionSlider {
        Well rect, thumb;
        ButtonArt minus, plus;
        bool thumbHover = false, thumbPressed = false;
    };
    struct OptionRadio {
        Well rect;
        bool selected = false, hover = false;
        char label[4] = {};
    };
    struct OptionCheck {
        Well rect;
        bool checked = false, hover = false;
    };
    struct Option {
        bool shown = false;
        int sectionCount = 0, buttonCount = 0, sliderCount = 0, radioCount = 0, checkCount = 0;
        Well sections[4];
        ButtonArt buttons[3];
        OptionSlider sliders[9];
        OptionRadio radios[11];
        OptionCheck checks[12];
        bool hasDotsCheck = false, dotsChecked = false, dotsHover = false;
        Well dotsCheck{}, dotsHit{};
    } option;
    struct MailRow {
        Well rect, check;
        bool visible = false, selected = false, hover = false, checked = false, checkHover = false;
    };
    struct MailPageBtn {
        ButtonArt btn;
        bool active = false;
    };
    struct MailField {
        Well rect;
        bool focused = false, multiline = false;
    };
    struct Mailbox {
        bool shown = false, isList = false;
        Well listBoard{};
        ButtonArt headers[4]{};
        int headerCount = 0;
        bool hasCheckAll = false, checkAllChecked = false, checkAllHover = false;
        Well checkAllRect{};
        MailRow rows[10]{};
        int rowCount = 0;
        ButtonArt buttons[4]{};
        int buttonCount = 0;
        ButtonArt pagePrev{}, pageNext{};
        MailPageBtn pageNums[8]{};
        int pageNumCount = 0;
        MailField fields[4]{};
        int fieldCount = 0;
        bool hasItemSlot = false;
        Well itemSlot{};
    } mailbox;
    struct SummonUnit {
        Well rect, icon, hpBar, fpBar, expBar;
        float hpProgress = 0, fpProgress = 0, expProgress = 0;
        char hpText[24]{}, fpText[24]{}, expText[8]{};
        int state = 0;
        bool hover = false, hasBars = false;
    };
    struct Summoner {
        bool shown = false, hasFooter = false, hasScroll = false, hasThumb = false, hasDock = false;
        Well viewport{}, footer{}, scroll{};
        ButtonArt scrollButtons[2]{}, thumb{}, dock{};
        SummonUnit units[16]{};
        int unitCount = 0;
    } summoner;
    struct MobControl {
        bool shown = false, hasTab = false, tabHover = false, trayOpen = false, hasTray = false;
        bool hasActionIcon = false, hasLevel = false;
        Well hpBar{}, fpBar{}, expBar{}, levelBox{}, actionIcon{}, tab{}, tray{};
        float hpProgress = 0, fpProgress = 0, expProgress = 0;
        char hpText[24]{}, fpText[24]{}, expText[8]{};
        ButtonArt cmds[3]{};
        int cmdCount = 0;
    } mobControl;
    struct Shop {
        bool shown = false, hasPageBg = false, hasBack = false, hasNext = false, hasOk = false;
        int tabCount = 0, slotCount = 0, currencyCount = 0;
        SfTab tabs[3]{};
        Well slots[20]{};
        bool slotOccupied[20]{};
        Well pageBg{};
        BuddyButton back{}, next{};
        Well totalHeader{};
        bool hasTotalHeader = false;
        Well currencyValues[4]{}, currencyLabels[4]{};
        ButtonArt ok{};
    } shop;
    struct Combine {
        bool shown = false, hasButton = false, pending = false, animating = false;
        ButtonArt button{};
        int slotCount = 0;
        Well slots[5]{};
        bool slotOccupied[5]{};
    } combine;
    struct CombineResult {
        bool shown = false, hasPageBg = false, hasBack = false, hasNext = false;
        int slotCount = 0, buttonCount = 0;
        Well slots[6]{};
        bool slotOccupied[6]{}, slotSelected[6]{};
        Well pageBg{};
        BuddyButton back{}, next{};
        ButtonArt buttons[2]{};
    } combineResult;
    struct Upgrade {
        bool shown = false, hasButton = false, surge = false, charging = false;
        bool hasSkipCheck = false, skipAnim = false, skipHover = false;
        float charge = 0.0f;
        float surgeProgress = 0.0f;
        unsigned rateTier = 0;
        ButtonArt button{};
        int slotCount = 0;
        Well slots[6]{};
        bool slotOccupied[6]{};
        Well skipCheck{}, skipHit{};
    } upgrade;
    struct CharPtRow {
        Well plate{}, track{}, expText{};
        float progress = 0.0f;
        char percent[8]{};
        bool gm = false, hasExp = false;
    };
    struct CharElemRow {
        Well row{}, bar{};
        int elem = 0;
    };
    struct CharAuxRow {
        Well rect{}, icon{};
        bool hover = false;
    };
    struct CharInfo {
        bool shown = false, hasScroll = false, hasThumb = false, hasResize = false, resizeHover = false;
        int activeTab = 0;
        Well viewport{}, scroll{}, resizeBar{};
        ButtonArt scrollButtons[2]{}, thumb{};
        int tabCount = 0, sectionCount = 0, statRowCount = 0, subHeaderCount = 0, ptCount = 0, elemCount = 0, actionCount = 0, auxCount = 0;
        SfTab tabs[3]{};
        SfSection sections[8]{};
        Well statRows[32]{}, subHeaders[2]{};
        CharPtRow ptRows[9]{};
        CharElemRow elemRows[4]{};
        SfTab actionSlots[48]{};
        CharAuxRow auxRows[24]{};
    } charInfo;
    struct Help {
        bool shown = false;
        Well board{};
    } help;
    struct NpcSelect {
        bool shown = false;
        Well board{};
        bool hasScroll = false, hasThumb = false;
        Well scroll{};
        ButtonArt scrollButtons[2]{}, thumb{};
        int optionCount = 0;
        ButtonArt options[10]{};
    } npcSelect;
    struct NpcQuest {
        bool shown = false;
        Well introBoard{}, detailBoard{};
        bool hasIntroScroll = false, introThumbShown = false;
        Well introScroll{};
        ButtonArt introScrollButtons[2]{}, introThumb{};
        bool hasDetailScroll = false, detailThumbShown = false;
        Well detailScroll{};
        ButtonArt detailScrollButtons[2]{}, detailThumb{};
        bool hasAccept = false;
        ButtonArt accept{};
    } npcQuest;
    struct Briefing {
        bool shown = false, compact = false, hasPortrait = false, hasExt = false, hasNext = false;
        Well mainBoard{}, portrait{}, ext{};
        ButtonArt next{};
    } briefing;
    struct QuestReward {
        bool shown = false, hasOk = false;
        int slotCount = 0;
        Well slots[6]{};
        bool slotSelected[6]{};
        bool slotOccupied[6]{};
        ButtonArt ok{};
    } questReward;
};
void DrawBackdrop(ImDrawList* d, const ChromeParams& params);
void DrawFrame(ImDrawList* d, const ChromeParams& params);
void DrawMacroTabs(ImDrawList* d, const ChromeParams& params);
void DrawMacroGroups(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawPotionControls(ImDrawList* d, const ChromeParams& params, bool foreground);
// Fill terminates at the live native thumb centre, which includes native cap/knob margins.
float PotionFillEnd(const ChromeParams::PotionControls& controls);
void DrawMacroPages(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawSkillForce(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawInventorySlots(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawJournal(ImDrawList* d,const ChromeParams& params,bool foreground);
void DrawChat(ImDrawList* d,const ChromeParams& params,bool foreground);
void DrawQuestProgress(ImDrawList* d,const ChromeParams& params,bool foreground);
void DrawShortcutTooltip(ImDrawList* d,const char* label,float x,float y,float displayW,float displayH);
void DrawRadar(ImDrawList* d,const ChromeParams& params,bool foreground);
void DrawBuddy(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawDialog(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawOption(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawMailbox(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawSummoner(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawMobControl(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawShop(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawCombine(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawCombineResult(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawUpgrade(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawCharInfo(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawHelp(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawNpcSelect(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawNpcQuest(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawBriefing(ImDrawList* d, const ChromeParams& params, bool foreground);
void DrawQuestReward(ImDrawList* d, const ChromeParams& params, bool foreground);
} }
