#include "battle/smooth/smooth_turn.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>

#include "battle/battle_turn_constants.h"
#include "battle/smooth/smooth_hud.h"
#include "battle/smooth/smooth_messages.h"
#include "core/fault.h"
#include "core/format.h"
#include "crt/msvc.h"
#include "font/text_font.h"
#include "game/game.h"
#include "item/item_list.h"
#include "org/fame.h"
#include "pic/picture_ops.h"
#include "platform/display.h"
#include "platform/system_info.h"
#include "text/big5.h"
#include "ui/ui_draw.h"

namespace swd3e::smooth
{

namespace
{
constexpr u16 kShortGaugeCommands = 2;  // DrawCommandPanel: the tall gauge's levels by the commands listed
constexpr int kShortGaugeLevels = 4;
constexpr int kFullGaugeLevels = 6;

constexpr i32 kFieldFadeStep = 2;
constexpr i32 kFieldFadeEnd = -0x20;
constexpr i32 kFuryFullBlock = 0x30;  // roleBlock[0] of a full fury gauge (swd3e: 0x30)
constexpr u16 kHighlightBackground = 0xF000;
constexpr int kMenuColumnWidth = 0x30;
constexpr u16 kTwoListedRows = 2;  // with two listed commands or more the cover is taller
constexpr int kCoverLeft = 4;
constexpr int kCoverTop = 6;
constexpr int kCoverWidth = 0x94;
constexpr int kCoverHeight = 0x38;
constexpr int kCoverHeightTall = 0x54;
constexpr int kGhostOrdersX = 0x154;
constexpr int kGhostOrdersY = 0x6E;
constexpr int kGhostOrdersTop = 0x71;
constexpr int kRefineOptionsX = 0x17C;
constexpr int kRefineOptionsY = 0xC8;
constexpr int kRefineOptionsTop = 0xCB;
constexpr int kElementsY = 0x10E;
constexpr int kElementsLeft = 0x103;
constexpr int kElementsTop = 0x111;
constexpr int kTabsDrop = 0x20;
constexpr int kOpenTabFrame = 4;
constexpr i32 kListPanelFrames = 0xA;
constexpr int kListBoxDrop = 0x24;
constexpr int kListBoxWidth = 0xBE;
constexpr int kListBoxHeight = 0x98;
constexpr int kListShade = 4;
constexpr int kTabsListShade = 3;  // swd3e: the box under the page tabs (DrawListTabs)
constexpr int kListFrameInset = 6;
constexpr int kListFrameTop = 0x28;
constexpr int kListFrameRight = 0xBA;
constexpr int kListFrameBottom = 0xB8;
constexpr int kListFrameBorder = BattleMessage::Frame | 8;
constexpr i32 kListGrowStep = 2;
constexpr i32 kListGrowMost = 7;
constexpr int kThrowBoxHeight = 0xBC;  // the 投擲 list
constexpr int kThrowShade = -8;
constexpr int kThrowTitleTop = 8;
constexpr int kThrowTitleBottom = 0x18;
constexpr int kThrowTitleX = 0x50;
constexpr std::u8string_view kThrowTitle = u8"投擲";  // 0x004BF270
constexpr u16 kTitleColor = 0xFFC0;
constexpr int kListAdvance = 0x10;
constexpr int kListRowTop = 0x2C;
constexpr int kListNameX = 0x10;
constexpr int kListCountX = 0x90;
constexpr std::string_view kCountFormat = "%2d";  // 0x004BF744
constexpr int kListBarTop = 0x28;
constexpr int kListBarWidth = 0xC2;
constexpr int kListBarRed = 0x1F;
constexpr int kListBarGreen = 0x14;
constexpr int kRefineBoxWidth = 0xF2;  // the 煉符 grid
constexpr int kRefineBoxHeight = 0x9C;
constexpr int kRefineFrameRight = 0xEE;
constexpr int kRefineFrameBottom = 0x98;
constexpr int kRefineTitleX = 0x6A;
constexpr u16 kRefineCommand = 0x1E;
constexpr int kRefineColumns = 2;
constexpr int kRefineBarLeft = 4;
constexpr int kRefineBarUp = 3;
constexpr int kRefineBarWidth = 0x6A;
constexpr std::u8string_view kNoObject = u8"無";  // 0x004AF630
constexpr int kSpecialBoxHeight = 0xAC;           // the 絕招 list
constexpr int kSpecialFrameBottom = 0xA8;
constexpr std::u8string_view kSpecialTitle = u8"絕技";  // 0x004BF1F0 (swd3e)
constexpr u16 kSkillListEnd = 0xFFFF;
constexpr int kSpecialBarTop = 0x25;
constexpr int kSpecialBarWidth = 0xC0;
constexpr int kEscortShadeX = 0xC4;  // the 佈置護駕 panel
constexpr int kEscortShadeY = 0xB0;
constexpr int kEscortShadeWidth = 0xBC;
constexpr int kEscortShadeHeight = 0x58;
constexpr int kEscortFrameLeft = 0xC8;
constexpr int kEscortFrameRight = 0x178;
constexpr int kEscortTitleTop = 0xB4;
constexpr int kEscortTitleBottom = 0xC4;
constexpr int kEscortTitleX = 0xFC;
constexpr std::u8string_view kEscortTitle = u8"佈置護駕";  // 0x004BF748
constexpr std::u8string_view kFusionTitle = u8"護駕融合";  // 0x004BF754 (swd3e)
constexpr int kFusionStatsX = 0x172;                       // the refine stats of the escort at guardCursor
constexpr int kFusionStatsRow = 0x18;
constexpr int kFusionStatsTop = 0xAA;
constexpr int kTitledBoxHeight = 0xBC;  // DrawTitledItemList (swd3e)
constexpr int kTitledScrollX = 0x192;
constexpr int kTitledStatsX = 0x194;
constexpr int kEscortBodyTop = 0xD4;
constexpr int kEscortBodyBottom = 0x104;
constexpr int kEscortBarLeft = 2;
constexpr int kEscortBarUp = 0x12;
constexpr int kEscortAdvance = 0x12;
constexpr int kEscortRowTop = 8;
constexpr int kEscortNameX = 0xC;
constexpr int kEscortNoneTop = 0x1E;
constexpr int kTagMirrorRight = 0x276;  // the name tag of the aimed enemy
constexpr int kTagCharWidth = 0x14;
constexpr int kTagMargin = 4;
constexpr int kTagFrameHeight = 0x18;  // swd3e (swd32: 0x10)
constexpr int kTagFramePad = 4;        // swd3e: the frame reaches 4 past the name
constexpr int kTagBoxHeight = 0x1C;    // swd3e: a quarter-dark box
constexpr int kTagTintUp = 3;          // swd3e: tinted by the element once the hit points show
constexpr int kTagTintHeight = 0x1F;
constexpr int kTagNameY = 4;
constexpr int kTagNameX = 2;
constexpr u16 kKnownHitPoints = 10;  // bestiary counts that show the hit points and the gauge
constexpr u16 kKnownGauge = 0xF;
constexpr std::u8string_view kHitPointsFormat = u8"生命:%d/%d";  // 0x004BF760
constexpr int kTagSideGap = 0xC;  // swd3e: the hit points and the gauge right of the frame on either side
constexpr int kTagHitPointsUp = 2;
constexpr int kTagGaugeTop = 0x11;
constexpr int kTagGaugeHeight = 3;
constexpr u32 kTagGaugeRed = 0x18;
constexpr int kControlTiles = 0x2387;  // the 控制 menu (swd3e; swd32: 0x234E)
constexpr int kControlBoxLeft = 8;
constexpr int kControlTitleUp = 0x28;
constexpr int kControlTitleTextUp = 0x20;
constexpr int kControlColumns = 4;
constexpr int kControlTitleRows = 2;
constexpr i8 kControlFill = 0x48;
constexpr std::u8string_view kSpecialFormat = u8"特殊%d";  // 0x004BF76C
constexpr std::u8string_view kReleaseName = u8"釋放";      // 0x004BF60C
constexpr u16 kStaminaCostBit = 0x8000;                    // the spell list
constexpr int kElementIcons = 0x23AC;                      // swd3e (swd32: 0x241C)
constexpr int kSpellIconLeft = 4;
constexpr int kElementIconBasic = 5;  // swd3e: icons 1..5 are drawn 2 left and 4 up
constexpr int kSmallIconLeft = 6;
constexpr int kSmallIconUp = 4;
constexpr int kSpellRowTop = 0x25;
constexpr int kSpellNameX = 0xE;  // swd3e (swd32: 0xC)
constexpr std::string_view kCostFormat = "%3d";
constexpr int kSpellBarLeft = 8;
constexpr int kSpellBarUp = 4;
constexpr int kDescriptionTop = 0x15E;
constexpr int kDescriptionHeight = 0x28;
constexpr int kDescriptionGreen = 5;
constexpr int kDescriptionBlue = 0x1F;
constexpr int kDescriptionCentre = 0x140;
constexpr int kDescriptionTextTop = 0x168;
constexpr int kItemPages = 4;  // the object list
constexpr int kItemBoxWidth = 0xCC;
constexpr int kItemFrameRight = 0xC8;
constexpr u16 kShownItem = 0x8000;
constexpr u16 kCostlyItem = 0x4000;
constexpr u16 kMarkedItem = 0x2000;  // swd3e: drawn with a "+" before it
constexpr std::string_view kMarkText = "+";
constexpr int kMarkX = 6;
constexpr u16 kItemScrollBar = 0x232A;  // swd3e: DrawItemList draws its scroll bar
constexpr int kItemScrollX = 0x19E;
constexpr int kItemScrollY = 0x9E;
constexpr int kItemScrollRows = 4;
constexpr int kObjectStatsCategory = 3;  // swd3e: the object list category whose cursor shows DrawObjectStats
constexpr int kObjectStatsX = 0xA4;
constexpr int kObjectStatsTop = 0x7E;
constexpr int kObjectStatsRowHeight = 0x18;  // by roleListRow
constexpr int kObjectStatsWidth = 0x40;
constexpr int kObjectStatsHeight = 0x42;
constexpr int kObjectStatsFrameInset = 4;
constexpr int kObjectStatsFrameRight = 0x3C;
constexpr int kObjectStatsFrameBottom = 0x3A;
constexpr int kObjectStatsLabelX = 8;
constexpr int kObjectStatsValueX = 0x22;
constexpr int kObjectStatsFirstRow = 8;
constexpr int kObjectStatsRowStep = 0x10;
constexpr u32 kObjectStatsValueGreen = 0x18;
constexpr u16 kTintedFame = 10;  // the fame from which the panel takes the tint of the object's element
constexpr std::u8string_view kAttackLabel = u8"攻:";   // 0x004BF8F0
constexpr std::u8string_view kDefenseLabel = u8"防:";  // 0x004BF8EC
constexpr std::u8string_view kAgilityLabel = u8"敏:";  // 0x004BF8E8
constexpr int kRefineStatsWidth = 0x44;                // DrawRefineStats (swd3e)
constexpr int kRefineStatsHeight = 0x40;
constexpr int kRefineArrow = 0x23B6;  // the arrow after each value
constexpr int kRefineArrowFrame = 0x13;
constexpr int kRefineArrowX = 0x16;
constexpr std::u8string_view kRefineAttack = u8"攻";   // 0x004BEFF0
constexpr std::u8string_view kRefineDefense = u8"防";  // 0x004BEFDC
constexpr std::u8string_view kRefineAgility = u8"敏";  // 0x004BEFD8
constexpr int kChargeWidth = 0x6E;                     // DrawChargePanel (swd3e)
constexpr int kChargeHeight = 0x44;
constexpr int kChargeFrameRight = 0x6A;
constexpr int kChargeFrameBottom = 0x40;
constexpr int kChargeIconOffset = 0x14;
constexpr std::string_view kChargeCount = "X%2d";
constexpr int kChargeCountX = 0x32;
constexpr std::array<std::u8string_view, 2> kChargeChoices = {u8"繼續", u8"放勁"};  // 0x004BF66C
constexpr int kChargeColumn = 0x30;
constexpr int kChargeChoiceX = 8;
constexpr int kChargeChoiceY = 0x2C;
constexpr int kItemBarWidth = 0xCE;
constexpr int kVictoryShadeExtra = 0x28;  // the 戰鬥勝利 panel
constexpr int kVictoryTitleX = 0xF8;
constexpr std::u8string_view kVictoryTitle = u8"戰鬥勝利";  // 0x004BF7A8
constexpr u16 kGoldGiven = 0x8000;                          // BattleState::battleGold: the gold of the battle is given
constexpr u16 kGoldMask = 0x7FFF;
constexpr u32 kManyEnemies = 3;
constexpr int kVictoryPercent = 100;            // DrawVictoryPanel (swd3e): experienceBonus is in percent
constexpr std::size_t kVictoryNextSpecial = 3;  // RoleBattleBlock: the next special (-1: none)
constexpr i32 kVictoryNoSpecial = -1;
constexpr std::size_t kGoldVariable = 0;
constexpr int kVictoryBodyBottom = 0x11C;
constexpr int kVictoryGrowDivisor = 2;
constexpr int kVictoryTextX = 0xD0;
constexpr int kVictoryExperienceY = 0xDC;
constexpr int kVictoryGoldY = 0xF0;
constexpr int kVictoryProficiencyY = 0x104;
constexpr std::u8string_view kExperienceLine = u8"每人得到經驗值:%d";   // 0x004BF794
constexpr std::u8string_view kGoldLine = u8"得到銀兩:%d";               // 0x004BF788
constexpr std::u8string_view kProficiencyLine = u8"得到法寶經驗值:%d";  // 0x004BF774
constexpr int kLevelUpTitleX = 0x108;
constexpr std::u8string_view kLevelUpTitle = u8"升級";  // 0x004BF7C0
// swd32.exe 0x004A7A38 (unmatched in swd3e): the name and the new level
constexpr std::u8string_view kLevelUpLine = u8"%s升第%d級";  // 0x004BF7B4
constexpr int kLevelUpBodyBottom = 0xF4;
constexpr int kLevelUpGrowDivisor = 3;
constexpr int kLevelUpTextY = 0xDC;
constexpr std::string_view kBracketFormat = "[%s]";  // 0x004BF828
constexpr int kLearnedShadeX = 0xF6;
constexpr int kLearnedFrameLeft = 0xFA;
constexpr int kLearnedBodyBottom = 0xEC;
constexpr int kLearnedTextX = 0x104;
constexpr int kLearnedTextY = 0xBC;
constexpr int kLearnedSkillY = 0xD2;
constexpr u16 kLearnedSkillColor = 0xF000;
constexpr std::size_t kStatRolls = 9;  // the stats of a level-up
constexpr int kStatsShadeY = 0x4C;
constexpr int kStatsShadeWidth = 0xD4;
constexpr int kStatsTitleTop = 0x50;
constexpr int kStatsTitleBottom = 0x60;
constexpr int kStatsFrameRight = 0x190;
constexpr int kStatsTitleX = 0x118;
constexpr int kStatsBodyTop = 0x70;
constexpr int kStatsBodyBottom = 0x10C;
constexpr int kStatsTextX = 0xD8;
constexpr int kStatsFirstY = 0x78;
constexpr int kStatsLineHeight = 0x14;
constexpr std::array<std::u8string_view, kStatLines> kStatLabels = {
    u8"生命力:%4d",  // 0x004BF81C
    u8"靈  力:%4d",  // 0x004BF810
    u8"體  力:%4d",  // 0x004BF804
    u8"力  量:%4d",  // 0x004BF7F8
    u8"耐  力:%4d",  // 0x004BF7EC
    u8"智  慧:%4d",  // 0x004BF7E0
    u8"敏  捷:%4d",  // 0x004BF7D4
};

constexpr std::string_view kArrow = " ==> ";         // 0x004BF7CC
constexpr std::string_view kNewValueFormat = "%4d";  // 0x004BF7C8
constexpr int kStatsArrowX = 0x136;
constexpr int kStatsNewX = 0x158;
constexpr int kDebugTop = 0xA;  // the debug overlay
constexpr int kDebugRolesX = 0x208;
constexpr int kDebugListX = 0x64;
constexpr int kDebugPartyX = 0x78;
constexpr int kDebugPartyRow = 0x1E;
constexpr int kDebugDrawRow = 0x32;
constexpr int kDebugStateX = 0xF0;
constexpr int kDebugRightX = 0x1A4;
constexpr int kDebugLocksX = 0x190;    // swd3e
constexpr int kDebugBlockStep = 0xA0;  // swd3e: the battle blocks of the party roles (showRoleBlocks)
constexpr u32 kDebugGaugeGreen = 0x18;
constexpr int kDebugGaugeHeight = 3;
constexpr int kDebugFlagsY = 0x1E;
constexpr int kDebugMenuY = 0x32;
constexpr int kDebugUnitsY = 0x46;
constexpr int kDebugCountsY = 0x5A;
constexpr int kDebugAimY = 0x6E;
constexpr i32 kMillisecondsPerSecond = 1000;
constexpr std::string_view kDebugNumber = "%d";
constexpr std::u8string_view kEnemyDebugLine = u8"生命:%-3d 鎖:%-1d 令:%-1d lv:%-2d";  // 0x004BF51C
constexpr std::u8string_view kRoleDebugLine = u8"鎖定:%d 命令:%-3d";                   // 0x004BF508
constexpr std::u8string_view kAttackOrder = u8"攻擊順序:";                             // 0x004BF4FC
constexpr std::u8string_view kPartyOrder = u8"我方等待順序:";                          // 0x004BF4EC
constexpr std::u8string_view kDrawOrder = u8"排列順序:";                               // 0x004BF4E0
constexpr std::u8string_view kUnitsDebugLine = u8"目前角色:%d SEL:%d";                 // 0x004BF4CC
// 0x004BF4B4
constexpr std::u8string_view kFlagsDebugLine = u8"無敵:%d UM:%d 戰鬥:%d";
constexpr std::string_view kMenuDebugLine = "fMenu:%d mMove%d si:%d";
constexpr std::string_view kCommandDebugLine = "GetCom:%d ver:11270430";
constexpr std::string_view kAimDebugLine = "MS:%d Stop:%d mStop%d";
constexpr std::string_view kLockDebugLine = "ALk:%d ALk1:%d";
constexpr std::string_view kAllHitDebugLine = "AllHit:%d ";
constexpr std::u8string_view kBattleDebugLine = u8"編號:%d";  // 0x004BF448
constexpr std::string_view kGoneDebugLine = "MsDCount:%d";
constexpr std::string_view kTalkDebugLine = "RN:%d Seld:%d";
constexpr std::u8string_view kBlockExperience = u8"經驗:%d";            // 0x004BF418
constexpr std::u8string_view kBlockNextExperience = u8"下一招經驗:%d";  // 0x004BF408
constexpr std::u8string_view kBlockNextSpecial = u8"下一招號碼:%d";     // 0x004BF3F8
constexpr std::size_t kBlockExperienceAt = 1;                           // in RoleBattleBlock::values
constexpr std::size_t kBlockNextExperienceAt = 2;
constexpr std::size_t kBlockNextSpecialAt = 3;
constexpr i32 kBlockSpecialMask = 0x7FFFFFFF;
constexpr std::string_view kFrameDebugLine = "FRAME:%d";
constexpr i32 kLastGridCommand = 9;  // a command past the grid goes back to 1
constexpr int kRoleIconX = 0x1E;     // the role's icon over the menu
constexpr int kRoleIconY = 0x21;
constexpr int kMenuNameStep = 8;
constexpr int kMenuNameCenter = 0xA;  // swd3e (0x00472081)
constexpr int kMenuNameShift = 2;
constexpr int kMenuNameY = 0xE;
constexpr int kCommandMenuX = 0xE;
constexpr int kCommandMenuY = 0x28;  // swd3e (0x004720C6)
}  // namespace

TurnFrame::TurnFrame(Game& game)
    : game(game)
{
}

// What Game::FadeFieldOut decides of the frame; the draws into `scene`.
int TurnFrame::FadeFieldOutAdvance(Scene& scene)
{
    Game& game = this->game;
    BattleServices& services = game.battleServices;
    ScenePainter painter(services, scene);
    BattleState& battle = game.battleState;
    DrawOptions& options = painter.Options();
    options.tintRed = battle.blackFade;
    options.tintGreen = battle.blackFade;
    options.tintBlue = battle.blackFade;
    const std::span<u16> frame(game.drawSurface, static_cast<std::size_t>(Display::Width * Display::Height));
    painter.ShiftRed(frame, battle.blackFade);
    painter.ShiftGreenPairs(frame, options.tintGreen);
    painter.ShiftBluePairs(frame, options.tintBlue);
    battle.blackFade -= kFieldFadeStep;

    if (battle.blackFade > kFieldFadeEnd)
    {
        return 0;
    }

    battle.blackFade = 0;
    return 1;
}

// What Game::FieldFadeFrame decides of the frame; the draws into `scene`.
void TurnFrame::FieldFadeFrameAdvance(int counting, Scene& scene)
{
    Game& game = this->game;
    BattleServices& services = game.battleServices;
    ScenePainter painter(services, scene);
    ColorFade& fade = game.battleState.fieldFade;

    // fcomp with 0 sets C3 for an unordered result too (0x00467B56): a step of NaN (0/0 over 0 frames) is still.
    auto still = [](float step)
    {
        return !(step < 0 || step > 0);
    };

    if (still(fade.stepRed) && still(fade.stepGreen) && still(fade.stepBlue))
    {
        return;
    }

    bool moving = true;

    if (counting != 0)
    {
        if (fade.frames < 0)
        {
            moving = false;
        }
        else
        {
            --fade.frames;
        }
    }

    if (moving && fade.frames >= 0)
    {
        fade.red += fade.stepRed;
        fade.green += fade.stepGreen;
        fade.blue += fade.stepBlue;
    }
    else
    {
        fade.stepRed = fade.startRed;
        fade.stepGreen = fade.startGreen;
        fade.stepBlue = fade.startBlue;
    }

    const auto blue = static_cast<int>(crt::Ftol(fade.blue));
    const auto green = static_cast<int>(crt::Ftol(fade.green));
    const auto red = static_cast<int>(crt::Ftol(fade.red));
    const std::span<u16> field(game.drawSurface, static_cast<std::size_t>(Display::Width * BattleState::FieldHeight));
    painter.TintPixels(field, red, green, blue);
}

// What Game::DrawListTabs decides of the frame; the draws into `scene`.
void TurnFrame::DrawListTabsAdvance(int x, int y, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    const int tabsY = y + kTabsDrop;
    int tabX = x + kTabWidth * (kListPages - 1);

    for (int tab = kListPages - 1; tab >= 0; --tab)
    {
        HudFrame(game.battleHud).DrawEffectAtAdvance(kTabEffect, tab, tabX, tabsY, 0, scene);
        tabX -= kTabWidth;
    }

    HudFrame(game.battleHud)
        .DrawEffectAtAdvance(
            kTabEffect,
            battle.listPage + kOpenTabFrame,
            x + kTabWidth * battle.listPage,
            tabsY,
            0,
            scene
        );
    game.mediumFont.SetBackground(kHighlightBackground);
    game.mediumFont.SetBackground(TextFont::NoBackground);
    messages.panelAct = ActState{};
    battle.listPanelFrames = kListPanelFrames;
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        x,
        y + kListBoxDrop,
        kListBoxWidth,
        kListBoxHeight,
        0,
        kTabsListShade,
        kTabsListShade,
        FillMode::Quarter,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kListFrameRight,
        y + kListFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    battle.menuGrow = std::min(battle.menuGrow + kListGrowStep, kListGrowMost);
}

// What Game::DrawCommandMenu decides of the frame; the draws into `scene`.
void TurnFrame::DrawCommandMenuAdvance(int x, int y, int cursor, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    SceneFont font(game.largeFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];

    if (role.roleBlock[0] == kFuryFullBlock && role.MarkBit1() == 0)
    {
        battle.commandEnabled[3] = 1;
    }

    game.BuildCommandMenu();

    auto highlight = [&game, &font](int left, int top, std::u8string_view name, u16 color)
    {
        font.SetBackground(kHighlightBackground);
        font.DrawText(game.drawSurface, left, top, name, color, TextFont::BoldOutline);
        font.SetBackground(TextFont::NoBackground);
    };

    auto entry = [&game, &battle, &font, &highlight, x, y, cursor](std::size_t at, std::u8string_view name)
    {
        const u16 color = battle.commandEnabled[at] == 1 ? battle.lightColor : battle.darkColor;
        const int left = x + kMenuColumnWidth * static_cast<int>(at % static_cast<std::size_t>(kMenuColumns));
        const int top = y + kMenuRowHeight * static_cast<int>(at / static_cast<std::size_t>(kMenuColumns));
        font.DrawText(game.drawSurface, left, top, name, color, TextFont::BoldShadow);

        if (static_cast<int>(at) + 1 == cursor)
        {
            highlight(left - 1, top - 1, name, color);
        }
    };

    for (std::size_t command = 0; command < BattleState::FixedCommandNames.size(); ++command)
    {
        entry(command, BattleState::FixedCommandNames[command]);
    }

    for (std::size_t listed = 0; listed < battle.commandNames.size(); ++listed)
    {
        const std::u8string_view name = battle.commandNames[listed];

        if (name.empty())
        {
            continue;
        }

        u8& enabled = battle.commandEnabled[kFixedCommands + listed];

        if (role.CanUseAccessory(battle.commandKinds[listed]) != 1 || enabled != 1)
        {
            enabled = 0;
        }

        entry(kFixedCommands + listed, name);
    }

    // A choice of a listed command covers the menu.
    auto cover = [&game, &battle, &scene, x, y]
    {
        const int height = battle.listedCommands >= kTwoListedRows ? kCoverHeightTall : kCoverHeight;
        Box(game.painter, x - kCoverLeft, y - kCoverTop, kCoverWidth, height, 1, 1, 1, FillMode::Blend, scene);
    };

    auto column = [&game, &battle, &font, &highlight](auto names, int left, int top, i32 row)
    {
        for (std::size_t at = 0; at < names.size(); ++at)
        {
            const int rowTop = top + kMenuRowHeight * static_cast<int>(at);
            font.DrawText(game.drawSurface, left + 4, rowTop + 1, names[at], battle.lightColor, TextFont::BoldShadow);

            if (static_cast<i32>(at) + 1 == row)
            {
                highlight(left + 3, rowTop, names[at], battle.lightColor);
            }
        }
    };

    if (battle.ghostOrdersOpen == 1)
    {
        battle.menuCommand = kGhostMenuEntry;
        cover();
        const int left = game.battleMessages.DrawTallPanel(kGhostOrdersX, kGhostOrdersY, scene);
        column(std::span(BattleState::GhostOrderNames), left, kGhostOrdersTop, battle.ghostOrderRow);
    }

    if (battle.refineOptionsOpen == 1)
    {
        cover();
        const int left = game.battleMessages.DrawSmallPanel(kRefineOptionsX, kRefineOptionsY, scene);
        column(std::span(BattleState::RefineOptionNames), left, kRefineOptionsTop, battle.refineOptionRow);
    }

    if (battle.elementsOpen == 1)
    {
        cover();

        if (game.battleMessages.DrawWidePanel(x, kElementsY, scene))
        {
            for (std::size_t at = 0; at < BattleMessages::ElementNames.size(); ++at)
            {
                const int left = kElementsLeft + kMenuRowHeight * static_cast<int>(at);
                const std::u8string_view name = BattleMessages::ElementNames[at];
                font.DrawText(
                    game.drawSurface,
                    left + 1,
                    kElementsTop + 1,
                    name,
                    battle.lightColor,
                    TextFont::BoldShadow
                );

                if (static_cast<i32>(at) + 1 == battle.elementRow)
                {
                    highlight(left, kElementsTop, name, battle.lightColor);
                }
            }
        }
    }

    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawThrowList decides of the frame; the draws into `scene`.
void TurnFrame::DrawThrowListAdvance(int x, int y, int cursor, int top, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    messages.panelAct = ActState{};
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter, x, y, kListBoxWidth, kThrowBoxHeight, 0, kThrowShade, kThrowShade, FillMode::Tint, scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kThrowTitleTop,
        x + kListFrameRight,
        y + kThrowTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kListFrameRight,
        y + kListFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        x + kThrowTitleX,
        y + kThrowTitleTop,
        kThrowTitle,
        kTitleColor,
        TextFont::BoldOutline
    );
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    font.SetAdvance(kListAdvance);
    battle.roleListEntries = 0;
    role.CountObjects(kThrowCategory, battle.roleListEntries);
    role.ShowAllItems();
    int entry = top;
    int row = 0;

    while (true)
    {
        const int next = entry + 1;
        std::string name;
        u16 count = 0;

        if (role.ListedObject(next, name, count) == 0)
        {
            break;
        }

        if (row >= kListRowsShown)
        {
            font.SetBackground(TextFont::NoBackground);
            return;
        }

        const int rowY = y + kListRowHeight * row;
        font.DrawText(
            game.drawSurface,
            x + kListNameX,
            rowY + kListRowTop,
            name,
            battle.lightColor,
            TextFont::BoldOutline
        );
        const std::string number = WinFormat(kCountFormat, {static_cast<i32>(static_cast<i16>(count))});
        font.DrawText(
            game.drawSurface,
            x + kListCountX,
            rowY + kListRowTop,
            number,
            battle.lightColor,
            TextFont::BoldOutline
        );

        if (cursor == row + 1)
        {
            font.DrawText(
                game.drawSurface,
                x + kListNameX - 1,
                rowY + kListRowTop - 1,
                name,
                battle.lightColor,
                TextFont::BoldOutline
            );
            font.SetBackground(TextFont::NoBackground);
            Box(game.painter,
                x,
                rowY + kListBarTop,
                kListBarWidth,
                kListBarHeight,
                kListBarRed,
                kListBarGreen,
                0,
                FillMode::Gradient,
                scene);
            battle.listCursor = next;
            battle.choiceReady = 1;
        }

        font.SetBackground(TextFont::NoBackground);
        entry = next;
        ++row;
    }

    role.ShowAllItems();
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawRefineList decides of the frame; the draws into `scene`.
void TurnFrame::DrawRefineListAdvance(int x, int y, int cursor, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    messages.panelAct = ActState{};
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter, x, y, kRefineBoxWidth, kRefineBoxHeight, 0, kThrowShade, kThrowShade, FillMode::Tint, scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kThrowTitleTop,
        x + kRefineFrameRight,
        y + kThrowTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kRefineFrameRight,
        y + kRefineFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    const std::string title = Big5(BattleState::AccessoryCommandNames[kRefineCommand - kFirstAccessoryCommand]);
    font.DrawText(game.drawSurface, x + kRefineTitleX, y + kThrowTitleTop, title, kTitleColor, TextFont::BoldOutline);
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    font.SetAdvance(kListAdvance);
    std::string name;
    u16 count = 0;
    int object = 1;
    int piece = 0;
    role.ThrowableObject(0, 1, name, count);
    battle.roleListEntries = count;
    role.ShowAllItems();
    u16 pieces = 0;
    role.CountUsableObjects(pieces);
    role.ShowAllItems();
    count = 0;
    battle.listCursor = 1;
    int cell = 1;
    int columnX = x + kListNameX;

    for (int column = 0; column < kRefineColumns; ++column)
    {
        int rowY = y + kListRowTop;

        for (int row = 0; row < kRefineRows; ++row)
        {
            if (cell > battle.roleListEntries)
            {
                if (cell <= battle.roleListEntries + pieces)
                {
                    role.ThrowableObject(1, object, name, count);

                    if (++piece == static_cast<i16>(count))
                    {
                        ++object;
                        piece = 0;
                    }
                }
                else
                {
                    name = Big5(kNoObject);
                }
            }

            if (cursor == cell)
            {
                Box(game.painter,
                    columnX - kRefineBarLeft,
                    rowY - kRefineBarUp,
                    kRefineBarWidth,
                    kListBarHeight,
                    kListBarRed,
                    kListBarGreen,
                    0,
                    FillMode::Gradient,
                    scene);
                font.DrawText(game.drawSurface, columnX, rowY, name, battle.lightColor, TextFont::BoldOutline);
                font.SetBackground(TextFont::NoBackground);
                battle.choiceReady = 1;
                battle.listCursor = piece == 1 ? object + 1 : object;

                if (battle.roleListEntries == 0)
                {
                    --battle.listCursor;
                }
            }

            font.DrawText(game.drawSurface, columnX, rowY, name, battle.lightColor, TextFont::BoldOutline);
            font.SetBackground(TextFont::NoBackground);
            ++cell;
            rowY += kListRowHeight;
        }

        columnX += kRefineColumnWidth;
    }

    font.SetBackground(TextFont::NoBackground);
    battle.roleListEntries = static_cast<u16>(battle.roleListEntries + pieces);
}

// What Game::DrawSpecialList decides of the frame; the draws into `scene`.
void TurnFrame::DrawSpecialListAdvance(int x, int y, int cursor, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter, x, y, kListBoxWidth, kSpecialBoxHeight, 0, kThrowShade, kThrowShade, FillMode::Tint, scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kThrowTitleTop,
        x + kListFrameRight,
        y + kThrowTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kListFrameRight,
        y + kSpecialFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    const std::string title = Big5(kSpecialTitle);
    font.DrawText(game.drawSurface, x + kThrowTitleX, y + kThrowTitleTop, title, kTitleColor, TextFont::BoldOutline);
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    font.SetAdvance(kListAdvance);
    battle.specialCount = 0;
    role.CountSkills(0, 1, battle.specialCount);
    role.ShowAllSkills();
    int row = 0;

    for (int index = 1;; ++index)
    {
        std::string name;
        u16 cost = 0;
        role.ListSkill(game.database, 0, 1, index, name, cost);

        if (cost == kSkillListEnd)
        {
            break;
        }

        if (cost != 0)
        {
            battle.listName = {};
            std::copy_n(name.begin(), std::min(name.size(), battle.listName.size() - 1), battle.listName.begin());
            const std::string_view shown(battle.listName.data());
            const int rowY = y + kSpecialRowHeight * row;
            font.DrawText(
                game.drawSurface,
                x + kListNameX,
                rowY + kListFrameTop,
                shown,
                battle.lightColor,
                TextFont::BoldOutline
            );

            if (cursor == row + 1)
            {
                font.DrawText(
                    game.drawSurface,
                    x + kListNameX - 1,
                    rowY + kListFrameTop - 1,
                    shown,
                    battle.lightColor,
                    TextFont::BoldOutline
                );
                Box(game.painter,
                    x,
                    rowY + kSpecialBarTop,
                    kSpecialBarWidth,
                    kListBarHeight,
                    kListBarRed,
                    kListBarGreen,
                    0,
                    FillMode::Gradient,
                    scene);
                // swd3e: the skill's description in the bar at the bottom.
                Box(game.painter,
                    0,
                    kDescriptionTop,
                    Display::Width,
                    kDescriptionHeight,
                    0,
                    kDescriptionGreen,
                    kDescriptionBlue,
                    FillMode::Gradient,
                    scene);
                const std::string description = role.skills != nullptr
                                                    ? ObjectDescription(game.databases.mapsData, role.skills->id)
                                                    : std::string();
                const auto halves = static_cast<int>(description.size()) >> 1;
                font.DrawText(
                    game.drawSurface,
                    kDescriptionCentre - ((kListAdvance * halves) >> 1),
                    kDescriptionTextTop,
                    description,
                    Painter::WhitePixel,
                    TextFont::BoldOutline
                );
                font.SetBackground(TextFont::NoBackground);
                battle.specialCursor = index;
                battle.choiceReady = 1;
            }

            ++row;
        }

        if (row >= kListRowsShown)
        {
            font.SetBackground(TextFont::NoBackground);
            return;
        }
    }

    role.ShowAllSkills();
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawEscortList decides of the frame; the draws into `scene`.
void TurnFrame::DrawEscortListAdvance(int x, int y, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        kEscortShadeX,
        kEscortShadeY,
        kEscortShadeWidth,
        kEscortShadeHeight,
        0,
        kListShade,
        kListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kEscortTitleTop,
        kEscortFrameRight,
        kEscortTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        kEscortTitleX,
        kEscortTitleTop,
        Big5(kEscortTitle),
        kTitleColor,
        TextFont::BoldOutline
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kEscortBodyTop,
        kEscortFrameRight,
        kEscortBodyBottom,
        0,
        kListFrameBorder,
        scene
    );
    Box(game.painter,
        x - kEscortBarLeft,
        y + kSpecialRowHeight * battle.guardCursor - kEscortBarUp,
        kEscortShadeWidth,
        kListBarHeight,
        kListBarRed,
        kListBarGreen,
        0,
        FillMode::Gradient,
        scene);

    for (int left = battle.escortCount; left > 0; --left)
    {
        const BattleRole& escort = game.battleRoles[battle.roleCount - static_cast<u32>(left)];
        const int rowY = y + kSpecialRowHeight * (battle.escortCount - left) + kEscortRowTop;

        // swd3e: a defeated escort shows 無, dark.
        if (escort.IsDefeated())
        {
            font.DrawText(
                game.drawSurface,
                x + kEscortNameX,
                rowY,
                Big5(kNoObject),
                battle.darkColor,
                TextFont::BoldOutline
            );
            continue;
        }

        font.SetAdvance(kEscortAdvance);
        font.DrawText(
            game.drawSurface,
            x + kEscortNameX,
            rowY,
            ObjectName(*escort.Data()),
            Painter::WhitePixel,
            TextFont::BoldOutline
        );
    }

    if (battle.escortCount == 1)
    {
        font.DrawText(
            game.drawSurface,
            x + kEscortNameX,
            y + kEscortNoneTop,
            Big5(kNoObject),
            battle.darkColor,
            TextFont::BoldOutline
        );
    }

    font.SetAdvance(kListAdvance);
}

// What Game::DrawTargetTag decides of the frame; the draws into `scene`.
void TurnFrame::DrawTargetTagAdvance(int x, int y, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleServices& services = game.battleServices;
    ScenePainter painter(services, scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);
    // Without a current unit (the auto battle) the original reads the order before the first: taken as not set.
    const bool partyOrder =
        battle.currentUnit >= BattleState::FirstRoleUnit &&
        battle.pendingOrders[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)].atParty == 1;

    if (partyOrder || battle.unk577284 == 1 || battle.aimTarget <= 0 ||
        battle.aimTarget > static_cast<i32>(battle.enemyCount))
    {
        return;
    }

    BattleEnemy& enemy = game.battleEnemies[static_cast<std::size_t>(battle.aimTarget - 1)];
    const std::string name = ObjectName(*enemy.Data());
    const int halves = static_cast<int>(name.size()) / 2;
    const u16 known =
        static_cast<u16>(FindCounterValue(game.party.fame.lists[Fame::FameList], static_cast<i16>(enemy.ActId())));
    const int element = enemy.FirstResistance();
    const int left = battle.mirrored == 1 ? kTagMirrorRight - kTagCharWidth * halves - x : x;
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    const int width = kTagCharWidth * halves;
    Box(game.painter,
        left - kTagMargin,
        y - kTagMargin,
        width + 2 * kTagMargin,
        kTagBoxHeight,
        0,
        kListShade,
        kListShade,
        FillMode::Quarter,
        scene);

    if (known >= kKnownHitPoints)
    {
        const BattleMessages::ElementTint& tint = BattleMessages::ElementTints[static_cast<std::size_t>(element)];
        Box(game.painter,
            left - kTagMargin,
            y - kTagTintUp,
            width + 2 * kTagMargin,
            kTagTintHeight,
            tint.red,
            tint.green,
            tint.blue,
            FillMode::Gradient,
            scene);
    }

    const int side = width + left + kTagSideGap;
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        left,
        y,
        width + left + kTagFramePad,
        y + kTagFrameHeight,
        0,
        kListFrameBorder,
        scene
    );
    font.SetAdvance(kTagCharWidth);
    font.DrawText(game.drawSurface, left + kTagNameX, y + kTagNameY, name, Painter::WhitePixel, TextFont::BoldOutline);
    font.SetAdvance(kListAdvance);

    if (known >= kKnownHitPoints)
    {
        i32 hitPoints = 0;
        i32 maximum = 0;
        enemy.GetHitPoints(hitPoints, maximum);
        const std::string text = WinFormat(kHitPointsFormat, {hitPoints, maximum});
        font.DrawText(game.drawSurface, side, y - kTagHitPointsUp, text, Painter::WhitePixel, TextFont::BoldOutline);
    }

    if (known < kKnownGauge)
    {
        return;
    }

    const auto gauge = static_cast<u16>(enemy.GaugeLength(game.battleServices));

    if (gauge == 0)
    {
        return;
    }

    HudFrame(game.battleHud)
        .FillColor(side, y + kTagGaugeTop, gauge, kTagGaugeHeight, painter.MakeColor(kTagGaugeRed, 0, 0), scene);
}

// What Game::DrawControlMenu decides of the frame; the draws into `scene`.
void TurnFrame::DrawControlMenuAdvance(int x, int y, int cursor, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    SceneFont font(game.mediumFont, scene);
    BattleEnemy& enemy = game.battleEnemies[static_cast<std::size_t>(static_cast<i16>(battle.controlledEnemy))];

    auto entry = [&game, &font, x](int top, const std::string& text, bool chosen)
    {
        font.SetBackground(TextFont::NoBackground);
        font.DrawText(game.drawSurface, x, top, text, Painter::WhitePixel, TextFont::BoldOutline);

        if (chosen)
        {
            font.SetBackground(kHighlightBackground);
            font.DrawText(game.drawSurface, x, top, text, Painter::WhitePixel, TextFont::BoldOutline);
        }
    };

    HudFrame(game.battleHud)
        .DrawTileBoxAdvance(
            kControlTiles,
            x - kControlBoxLeft,
            y - kControlTitleUp,
            kControlColumns,
            kControlTitleRows,
            kControlFill,
            scene
        );
    font.DrawText(
        game.drawSurface,
        x,
        y - kControlTitleTextUp,
        Big5(BattleState::AccessoryCommandNames[kControlCommand - kFirstAccessoryCommand]),
        Painter::WhitePixel,
        TextFont::BoldOutline
    );
    HudFrame(game.battleHud)
        .DrawTileBoxAdvance(
            kControlTiles,
            x - kControlBoxLeft,
            y - kControlBoxLeft,
            kControlColumns,
            battle.controlRows,
            kControlFill,
            scene
        );
    font.SetShadow(0);
    entry(y, Big5(BattleState::FixedCommandNames[0]), cursor == 1);
    int shown = 0;
    int number = 1;
    int top = y;

    for (int choice = 0; choice < kControlObjects; ++choice)
    {
        std::string name;
        u32 id = 0;

        if (enemy.ItemName(game.database, choice, name, id) != 1)
        {
            continue;
        }

        ++shown;
        ++number;
        top += kListRowHeight;
        entry(top, name, cursor == number);

        if (cursor == number)
        {
            battle.controlChoice = 0;
            battle.orderedSkill = static_cast<i32>(id);
        }
    }

    number = shown + 1;
    top = y + kListRowHeight * shown;

    for (int choice = 0; choice < kControlSkills; ++choice)
    {
        std::string name;

        if (enemy.SkillName(game.database, choice, name) != 1)
        {
            continue;
        }

        ++shown;
        ++number;
        top += kListRowHeight;
        entry(top, WinFormat(kSpecialFormat, {choice + 1}), cursor == number);

        if (cursor == number)
        {
            battle.orderedSkill = 0;
            battle.controlChoice = choice + 1;
        }
    }

    const int last = shown + 1;
    entry(y + kListRowHeight * last, Big5(kReleaseName), cursor == last + 1);
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawSpellList decides of the frame; the draws into `scene`.
void TurnFrame::DrawSpellListAdvance(int x, int y, int cursor, int top, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    SceneFont font(game.mediumFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    font.SetAdvance(kListAdvance);
    battle.listEntries = 0;
    role.CountSkills(battle.listPage, 0, battle.listEntries);
    role.ShowAllSkills();
    int row = 0;

    for (int index = top + 1;; ++index)
    {
        std::string name;
        u16 cost = 0;
        const u16 icon = role.ListSkill(game.database, battle.listPage, 0, index, name, cost);

        if (cost == kSkillListEnd)
        {
            break;
        }

        battle.listName = {};
        std::copy_n(name.begin(), std::min(name.size(), battle.listName.size() - 1), battle.listName.begin());
        const std::string_view shown(battle.listName.data());
        u16 maximum = 0;
        u16 have = 0;

        if ((cost & kStaminaCostBit) != 0)
        {
            role.GetStamina(maximum, have);
            cost = static_cast<u16>(cost & ~kStaminaCostBit);
        }
        else
        {
            role.GetSpirit(maximum, have);
        }

        const int rowY = y + kListRowHeight * row + kSpellRowTop;

        if (static_cast<i16>(icon) > kElementIconBasic)
        {
            HudFrame(game.battleHud).DrawPictureFrameAdvance(kElementIcons, icon - 1, x - kSpellIconLeft, rowY, scene);
        }
        else if (static_cast<i16>(icon) >= 1)
        {
            HudFrame(game.battleHud)
                .DrawPictureFrameAdvance(kElementIcons, icon - 1, x - kSmallIconLeft, rowY - kSmallIconUp, scene);
        }

        const bool isShort = static_cast<i16>(have) < static_cast<i16>(cost);
        const u16 color = isShort ? battle.darkColor : battle.lightColor;
        font.DrawText(game.drawSurface, x + kSpellNameX, rowY, shown, color, TextFont::BoldOutline);
        const std::string number = WinFormat(kCostFormat, {static_cast<i32>(static_cast<i16>(cost))});
        font.DrawText(game.drawSurface, x + kListCountX, rowY, number, color, TextFont::BoldOutline);

        if (cursor == row + 1)
        {
            font.DrawText(game.drawSurface, x + kSpellNameX - 1, rowY - 1, shown, color, TextFont::BoldOutline);
            Box(game.painter,
                x - kSpellBarLeft,
                rowY - kSpellBarUp,
                kSpecialBarWidth,
                kListBarHeight,
                kListBarRed,
                kListBarGreen,
                0,
                FillMode::Gradient,
                scene);
            Box(game.painter,
                0,
                kDescriptionTop,
                Display::Width,
                kDescriptionHeight,
                0,
                kDescriptionGreen,
                kDescriptionBlue,
                FillMode::Gradient,
                scene);
            const std::string description =
                role.skills != nullptr ? ObjectDescription(game.databases.mapsData, role.skills->id) : std::string();
            const auto halves = static_cast<int>(description.size()) >> 1;
            font.DrawText(
                game.drawSurface,
                kDescriptionCentre - ((kListAdvance * halves) >> 1),
                kDescriptionTextTop,
                description,
                Painter::WhitePixel,
                TextFont::BoldOutline
            );
            font.SetBackground(TextFont::NoBackground);
            battle.choiceReady = 1;
            battle.specialCursor = index;
        }

        if (++row >= kListRowsShown)
        {
            font.SetBackground(TextFont::NoBackground);
            return;
        }
    }

    role.ShowAllSkills();
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawItemList decides of the frame; the draws into `scene`.
void TurnFrame::DrawItemListAdvance(int x, int y, int cursor, int top, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    const int tabsY = y + kTabsDrop;
    int tabX = x + kTabWidth * (kItemPages - 1);

    for (int tab = kItemPages - 1; tab >= 0; --tab)
    {
        HudFrame(game.battleHud).DrawEffectAtAdvance(kTabEffect, tab, tabX, tabsY, 0, scene);
        tabX -= kTabWidth;
    }

    HudFrame(game.battleHud)
        .DrawEffectAtAdvance(
            kTabEffect,
            battle.listRole + kOpenTabFrame,
            x + kTabWidth * battle.listRole,
            tabsY,
            0,
            scene
        );
    font.SetBackground(kHighlightBackground);
    font.SetBackground(TextFont::NoBackground);
    messages.panelAct = ActState{};
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        x,
        y + kListBoxDrop,
        kItemBoxWidth,
        kListBoxHeight,
        0,
        kListShade,
        kListShade,
        FillMode::Quarter,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kItemFrameRight,
        y + kListFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    font.SetAdvance(kListAdvance);
    battle.roleListEntries = 0;
    role.CountObjects(battle.listRole, battle.roleListEntries);
    role.ShowAllItems();
    game.battleHud.scrollCount = static_cast<u16>(battle.roleListEntries);
    game.battleHud.scrollFirst = battle.roleListScroll;

    if (static_cast<u16>(battle.roleListEntries) > kListRowsShown)
    {
        HudFrame(game.battleHud)
            .DrawScrollBarAdvance(
                kItemScrollBar,
                kItemScrollX,
                kItemScrollY,
                kItemScrollRows,
                battle.thumbDragOffset,
                battle.pressedScrollPart,
                scene
            );
    }

    int row = 0;

    for (int index = top + 1;; ++index)
    {
        std::string name;
        u16 flags = 0;
        u16 count = 0;

        if (role.ListObject(battle, battle.listRole, index, name, flags, count) == 0)
        {
            break;
        }

        if ((flags & kShownItem) != 0)
        {
            const std::string number = WinFormat(kCountFormat, {static_cast<i32>(static_cast<i16>(count))});
            const u16 color = (flags & kCostlyItem) != 0 ? battle.darkColor : battle.lightColor;
            const int rowY = y + kListRowHeight * row;

            if ((flags & kMarkedItem) != 0)
            {
                font.DrawText(
                    game.drawSurface,
                    x + kMarkX,
                    rowY + kListRowTop,
                    kMarkText,
                    color,
                    TextFont::BoldOutline
                );
            }

            font.DrawText(game.drawSurface, x + kListCountX, rowY + kListRowTop, number, color, TextFont::BoldOutline);
            font.DrawText(game.drawSurface, x + kListNameX, rowY + kListRowTop, name, color, TextFont::BoldOutline);

            if (cursor == row + 1)
            {
                font.DrawText(
                    game.drawSurface,
                    x + kListNameX - 1,
                    rowY + kListRowTop - 1,
                    name,
                    color,
                    TextFont::BoldOutline
                );
                font.SetBackground(TextFont::NoBackground);
                Box(game.painter,
                    x,
                    rowY + kListBarTop,
                    kItemBarWidth,
                    kListBarHeight,
                    kListBarRed,
                    kListBarGreen,
                    0,
                    FillMode::Gradient,
                    scene);
                battle.listCursor = index;
                battle.choiceReady = 1;

                if (battle.listRole == kObjectStatsCategory)
                {
                    this->DrawObjectStatsAdvance(
                        kObjectStatsX,
                        kObjectStatsRowHeight * battle.roleListRow + kObjectStatsTop,
                        scene
                    );
                }

                Box(game.painter,
                    0,
                    kDescriptionTop,
                    Display::Width,
                    kDescriptionHeight,
                    0,
                    kDescriptionGreen,
                    kDescriptionBlue,
                    FillMode::Gradient,
                    scene);
                const std::string description = role.inventoryNode != nullptr
                                                    ? ObjectDescription(game.databases.mapsData, role.inventoryNode->id)
                                                    : std::string();
                const auto halves = static_cast<int>(description.size()) >> 1;
                font.DrawText(
                    game.drawSurface,
                    kDescriptionCentre - ((kListAdvance * halves) >> 1),
                    kDescriptionTextTop,
                    description,
                    Painter::WhitePixel,
                    TextFont::BoldOutline
                );
            }

            font.SetBackground(TextFont::NoBackground);
            ++row;
        }

        if (row >= kListRowsShown)
        {
            font.SetBackground(TextFont::NoBackground);
            return;
        }
    }

    role.ShowAllItems();
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawObjectStats decides of the frame; the draws into `scene`.
void TurnFrame::DrawObjectStatsAdvance(int x, int y, Scene& scene)
{
    Game& game = this->game;
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.smallFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    battle.menuSlide = 0;
    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    const u16 id = role.SelectedItemId();
    game.database.LoadObject(battle.lastObject, id);
    Database::FreeDescription(battle.lastObject);
    const ObjectData& data = battle.lastObject.data;
    const auto element = std::find_if(
        data.resistances.begin(),
        data.resistances.end(),
        [](u8 resistance)
        {
            return resistance != 0;
        }
    );
    const auto fame = static_cast<u16>(FindCounterValue(game.party.fame.lists[Fame::FameList], static_cast<i16>(id)));
    Box(game.painter, x, y, kObjectStatsWidth, kObjectStatsHeight, 0, kListShade, kListShade, FillMode::Quarter, scene);

    // With no element the original takes x as the element, reading past the tints.
    if (fame >= kTintedFame && element != data.resistances.end())
    {
        const BattleMessages::ElementTint& tint =
            BattleMessages::ElementTints[static_cast<std::size_t>(element - data.resistances.begin()) + 1];
        Box(game.painter,
            x,
            y,
            kObjectStatsWidth,
            kObjectStatsHeight,
            tint.red,
            tint.green,
            tint.blue,
            FillMode::Gradient,
            scene);
    }

    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kObjectStatsFrameInset,
        y + kObjectStatsFrameInset,
        x + kObjectStatsFrameRight,
        y + kObjectStatsFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    const std::array<std::pair<std::u8string_view, u16>, 3> rows = {{
        {kAttackLabel, data.attack},
        {kDefenseLabel, data.defense},
        {kAgilityLabel, data.agility},
    }};

    int top = y + kObjectStatsFirstRow;

    for (const auto& [label, value] : rows)
    {
        font.DrawText(
            game.drawSurface,
            x + kObjectStatsLabelX,
            top,
            Big5(label),
            battle.lightColor,
            TextFont::BoldOutline
        );
        const auto green = static_cast<u16>(game.painter.MakeColor(0, kObjectStatsValueGreen, 0));
        const std::string number = WinFormat(kCostFormat, {static_cast<i32>(value)});
        font.DrawText(game.drawSurface, x + kObjectStatsValueX, top, number, green, TextFont::BoldOutline);
        top += kObjectStatsRowStep;
    }
}

// What Game::DrawRefineStats decides of the frame; the draws into `scene`.
void TurnFrame::DrawRefineStatsAdvance(int x, int y, Scene& scene)
{
    Game& game = this->game;
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.smallFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    battle.menuSlide = 0;
    Box(game.painter, x, y, kRefineStatsWidth, kRefineStatsHeight, 0, kListShade, kListShade, FillMode::Quarter, scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kObjectStatsFrameInset,
        y + kObjectStatsFrameInset,
        x + kObjectStatsFrameRight,
        y + kObjectStatsFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    game.database.LoadObject(battle.lastObject, role.SelectedItemId());
    Database::FreeDescription(battle.lastObject);
    const ObjectData first = battle.lastObject.data;
    battle.lastObject = ObjectRecord{};
    game.database.LoadObject(battle.lastObject, battle.givenBack[static_cast<std::size_t>(battle.guardCursor)]);
    Database::FreeDescription(battle.lastObject);
    const ObjectData& second = battle.lastObject.data;

    // The original adds dwords but formats only the sign-extended low word of each sum (0x00478DCC, 0x00478E79,
    // 0x00478F24), so the carry into the high word never shows.
    auto sum = [](u16 firstValue, u16 secondValue)
    {
        return static_cast<i32>(static_cast<i16>(static_cast<u16>(firstValue + secondValue)));
    };

    const std::array<std::pair<std::u8string_view, i32>, 3> rows = {{
        {kRefineAttack, sum(first.attack, second.attack)},
        {kRefineDefense, sum(first.defense, second.defense)},
        {kRefineAgility, sum(first.agility, second.agility)},
    }};

    const auto green = static_cast<u16>(game.painter.MakeColor(0, kObjectStatsValueGreen, 0));
    int top = y + kObjectStatsFirstRow;

    for (const auto& [label, value] : rows)
    {
        font.DrawText(
            game.drawSurface,
            x + kObjectStatsLabelX,
            top,
            Big5(label),
            battle.lightColor,
            TextFont::BoldOutline
        );
        font.DrawText(
            game.drawSurface,
            x + kObjectStatsValueX,
            top,
            WinFormat(kCostFormat, {value}),
            green,
            TextFont::BoldOutline
        );
        HudFrame(game.battleHud)
            .DrawPictureFrameAdvance(kRefineArrow, kRefineArrowFrame, x + kRefineArrowX, top, scene);
        top += kObjectStatsRowStep;
    }
}

// What Game::DrawChargePanel decides of the frame; the draws into `scene`.
int TurnFrame::DrawChargePanelAdvance(int x, int y, int cursor, Scene& scene)
{
    Game& game = this->game;
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.largeFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter, x, y, kChargeWidth, kChargeHeight, 0, kListShade, kListShade, FillMode::Quarter, scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kThrowTitleTop,
        x + kChargeFrameRight,
        y + kThrowTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kChargeFrameRight,
        y + kChargeFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    const auto roleIndex = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    BattleRole& role = game.battleRoles[roleIndex];

    // A role after the party reads on past partyRoles, as the original does (0x00479045).
    if (const std::optional<i32> partyRole = battle.PartyRoleRead(static_cast<u32>(roleIndex)))
    {
        HudFrame(game.battleHud).DrawRoleIconAdvance(*partyRole, x + kChargeIconOffset, y + kChargeIconOffset, scene);
    }

    const std::string count = WinFormat(kChargeCount, {role.GatheredChargeShown()});
    font.DrawText(
        game.drawSurface,
        x + kChargeCountX,
        y + kThrowTitleTop,
        count,
        battle.lightColor,
        TextFont::BoldShadow
    );
    CounterList& proficiency = game.party.fame.lists[Fame::ProficiencyList];
    int choice = 0;

    for (; choice < static_cast<int>(kChargeChoices.size()); ++choice)
    {
        const int left = kChargeColumn * choice + x;
        const std::string name = Big5(kChargeChoices[static_cast<std::size_t>(choice)]);
        font.DrawText(
            game.drawSurface,
            left + kChargeChoiceX,
            y + kChargeChoiceY,
            name,
            battle.lightColor,
            TextFont::BoldShadow
        );

        // The first choice (繼續) is dark once gatheredCharge reaches its share of the proficiency.
        if (choice == 0 && !role.ChargeBelowProficiency(proficiency))
        {
            font.DrawText(
                game.drawSurface,
                x + kChargeChoiceX,
                y + kChargeChoiceY,
                name,
                battle.darkColor,
                TextFont::BoldShadow
            );
        }

        if (choice + 1 == cursor)
        {
            font.SetBackground(kHighlightBackground);
            font.DrawText(
                game.drawSurface,
                left + kChargeChoiceX - 1,
                y + kChargeChoiceY - 1,
                name,
                battle.lightColor,
                TextFont::BoldShadow
            );

            if (choice == 0 && !role.ChargeBelowProficiency(proficiency))
            {
                font.DrawText(
                    game.drawSurface,
                    x + kChargeChoiceX - 1,
                    y + kChargeChoiceY - 1,
                    name,
                    battle.darkColor,
                    TextFont::BoldShadow
                );
            }

            font.SetBackground(TextFont::NoBackground);
        }
    }

    return choice;
}

// What Game::DrawEscortFusionList decides of the frame; the draws into `scene`.
void TurnFrame::DrawEscortFusionListAdvance(int x, int y, Scene& scene)
{
    Game& game = this->game;
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        kEscortShadeX,
        kEscortShadeY,
        kEscortShadeWidth,
        kEscortShadeHeight,
        0,
        kListShade,
        kListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kEscortTitleTop,
        kEscortFrameRight,
        kEscortTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        kEscortTitleX,
        kEscortTitleTop,
        Big5(kFusionTitle),
        kTitleColor,
        TextFont::BoldOutline
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kEscortBodyTop,
        kEscortFrameRight,
        kEscortBodyBottom,
        0,
        kListFrameBorder,
        scene
    );

    for (int left = battle.escortCount; left > 0; --left)
    {
        const BattleRole& escort = game.battleRoles[battle.roleCount - static_cast<u32>(left)];
        const int rowY = y + kSpecialRowHeight * (battle.escortCount - left) + kEscortRowTop;

        if (escort.IsDefeated())
        {
            font.DrawText(
                game.drawSurface,
                x + kEscortNameX,
                rowY,
                Big5(kNoObject),
                battle.darkColor,
                TextFont::BoldOutline
            );
            continue;
        }

        font.SetAdvance(kEscortAdvance);
        const std::string name = ObjectName(*escort.Data());

        if (escort.Flag2BC0Bit17() == 1)
        {
            font.DrawText(game.drawSurface, x + kEscortNameX, rowY, name, battle.darkColor, TextFont::BoldOutline);
            continue;
        }

        font.DrawText(game.drawSurface, x + kEscortNameX, rowY, name, Painter::WhitePixel, TextFont::BoldOutline);

        if (left == battle.guardCursor)
        {
            this->DrawRefineStatsAdvance(kFusionStatsX, kFusionStatsRow * left + kFusionStatsTop, scene);
        }
    }

    Box(game.painter,
        x - kEscortBarLeft,
        y + kSpecialRowHeight * battle.guardCursor - kEscortBarUp,
        kEscortShadeWidth,
        kListBarHeight,
        kListBarRed,
        kListBarGreen,
        0,
        FillMode::Gradient,
        scene);

    if (battle.escortCount == 1)
    {
        font.DrawText(
            game.drawSurface,
            x + kEscortNameX,
            y + kEscortNoneTop,
            Big5(kNoObject),
            battle.darkColor,
            TextFont::BoldOutline
        );
    }

    font.SetAdvance(kListAdvance);
}

// What Game::DrawTitledItemList decides of the frame; the draws into `scene`.
void TurnFrame::DrawTitledItemListAdvance(
    int x,
    int y,
    int cursor,
    int top,
    int category,
    std::u8string_view title,
    Scene& scene
)
{
    Game& game = this->game;
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = game.battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    messages.panelAct = ActState{};
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter, x, y, kListBoxWidth, kTitledBoxHeight, 0, kListShade, kListShade, FillMode::Quarter, scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kThrowTitleTop,
        x + kListFrameRight,
        y + kThrowTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kListFrameInset,
        y + kListFrameTop,
        x + kListFrameRight,
        y + kListFrameBottom,
        0,
        kListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        x + kThrowTitleX,
        y + kThrowTitleTop,
        Big5(title),
        kTitleColor,
        TextFont::BoldOutline
    );
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    font.SetAdvance(kListAdvance);
    battle.roleListEntries = 0;
    role.CountObjects(category, battle.roleListEntries);
    role.ShowAllItems();
    game.battleHud.scrollCount = static_cast<u16>(battle.roleListEntries);
    game.battleHud.scrollFirst = battle.roleListScroll;

    if (static_cast<u16>(battle.roleListEntries) > kListRowsShown)
    {
        HudFrame(game.battleHud)
            .DrawScrollBarAdvance(
                kItemScrollBar,
                kTitledScrollX,
                kItemScrollY,
                kItemScrollRows,
                battle.thumbDragOffset,
                battle.pressedScrollPart,
                scene
            );
    }

    int index = top + 1;
    int row = 0;

    while (true)
    {
        std::string name;
        u16 flags = 0;
        u16 count = 0;

        if (role.ListObject(battle, category, index, name, flags, count) == 0)
        {
            break;
        }

        if (row >= kListRowsShown)
        {
            font.SetBackground(TextFont::NoBackground);
            return;
        }

        const int rowY = y + kListRowHeight * row;
        font.DrawText(
            game.drawSurface,
            x + kListNameX,
            rowY + kListRowTop,
            name,
            battle.lightColor,
            TextFont::BoldOutline
        );
        const std::string number = WinFormat(kCountFormat, {static_cast<i32>(static_cast<i16>(count))});
        font.DrawText(
            game.drawSurface,
            x + kListCountX,
            rowY + kListRowTop,
            number,
            battle.lightColor,
            TextFont::BoldOutline
        );

        if (cursor == row + 1)
        {
            font.DrawText(
                game.drawSurface,
                x + kListNameX - 1,
                rowY + kListRowTop - 1,
                name,
                battle.lightColor,
                TextFont::BoldOutline
            );
            font.SetBackground(TextFont::NoBackground);
            Box(game.painter,
                x,
                rowY + kListBarTop,
                kListBarWidth,
                kListBarHeight,
                kListBarRed,
                kListBarGreen,
                0,
                FillMode::Gradient,
                scene);
            battle.listCursor = index;
            battle.choiceReady = 1;

            if (category == kObjectStatsCategory)
            {
                this->DrawObjectStatsAdvance(
                    kTitledStatsX,
                    kObjectStatsRowHeight * battle.roleListRow + kObjectStatsTop,
                    scene
                );
            }
        }

        font.SetBackground(TextFont::NoBackground);
        ++row;
        ++index;
    }

    role.ShowAllItems();
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawVictoryPanel decides of the frame; the draws into `scene`.
void TurnFrame::DrawVictoryPanelAdvance(Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleServices& services = game.battleServices;
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        kEscortShadeX,
        kEscortShadeY,
        kEscortShadeWidth,
        messages.panelHeight + kVictoryShadeExtra,
        0,
        kListShade,
        kListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kEscortTitleTop,
        kEscortFrameRight,
        kEscortTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        kVictoryTitleX,
        kEscortTitleTop,
        Big5(kVictoryTitle),
        kTitleColor,
        TextFont::BoldOutline
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kEscortBodyTop,
        kEscortFrameRight,
        messages.panelHeight + kEscortBodyTop,
        0,
        kListFrameBorder,
        scene
    );

    if ((battle.battleGold & kGoldGiven) == 0)
    {
        game.battleHud.ResetMeter();
        game.audio.Queue().Switch(MusicQueue::Silence, MusicQueue::RepeatList, 0);
        game.audio.StopAllSounds();
        game.audio.PlaySound(kVictorySound, game.config.soundVolume);

        for (u32 index = 0; index < battle.enemyCount && battle.allDefeatedByCast == 0; ++index)
        {
            const u16 drop = game.battleEnemies[index].RollDrop(services);

            if (drop == 0)
            {
                continue;
            }

            const auto known = std::find(battle.lootIds.begin(), battle.lootIds.end(), drop);

            if (known != battle.lootIds.end())
            {
                AddOneItem(game.party.inventory, drop, 1, game.database);
                ++messages.lootCounts[static_cast<std::size_t>(known - battle.lootIds.begin())];
                continue;
            }

            // The original appends past its ten slots when more objects drop.
            const std::size_t slot = messages.lootCount;
            ObjectRecord* record = AddOneItem(game.party.inventory, drop, 1, game.database);

            if (slot >= battle.lootIds.size())
            {
                continue;
            }

            ++messages.lootCounts[slot];
            ++messages.lootCount;
            messages.lootNames[slot] = record != nullptr
                                           ? std::string_view(record->data.name.data(), ObjectName(*record).size())
                                           : std::string_view();
            battle.lootIds[slot] = drop;
        }

        // swd3e: the roulette's bonus on the experience and its times on the gold.
        if (battle.experienceBonus != 0)
        {
            battle.battleExperience = static_cast<u16>(
                battle.battleExperience + battle.experienceBonus * battle.battleExperience / kVictoryPercent
            );
        }

        if (battle.moneyTimes != 0)
        {
            battle.battleGold = static_cast<u16>(battle.battleGold * battle.moneyTimes);
        }

        for (u32 index = 0; index < battle.roleCount; ++index)
        {
            BattleRole& role = game.battleRoles[index];

            if (role.AutoControl() == 1 || role.GuestControl() == 1 || role.Ghost() == 1 || role.IsDefeated())
            {
                continue;
            }

            const auto partyRole = static_cast<std::size_t>(battle.partyRoles[index]);
            RoleRecord& record = game.party.roles[partyRole];

            if (record.level < battle.levelCap && role.HasEffectBits(BattleUnit::Stone) == 0)
            {
                record.totalExperience += battle.battleExperience;
            }

            if (battle.allDefeatedByCast == 0)
            {
                if (role.StepWornCounters(
                        game.battleServices,
                        game.party.fame.lists[Fame::ProficiencyList],
                        battle.battleProficiency
                    ) == 1)
                {
                    battle.accessoryGained = 1;
                }

                RoleBattleBlock& block = game.party.battleBlocks[partyRole];

                if (block.values[kVictoryNextSpecial] != kVictoryNoSpecial)
                {
                    i32& battles = block.values[kBattlesFought];
                    ++battles;

                    if (battle.enemyCount >= kManyEnemies)
                    {
                        ++battles;
                    }
                }
            }

            role.RestartMainAct(1, 1);
            role.ExpireEffects(services, 1);
        }

        battle.endFrames = 0;
        battle.battleGold = static_cast<u16>(battle.battleGold | kGoldGiven);
        battle.experienceBonus = 0;
        game.party.variables[kGoldVariable] += battle.battleGold & kGoldMask;
        battle.moneyTimes = 0;
    }

    if (messages.GrowPanel(kEscortBodyTop, kVictoryBodyBottom, kVictoryGrowDivisor) != 1)
    {
        return;
    }

    font.DrawText(
        game.drawSurface,
        kVictoryTextX,
        kVictoryExperienceY,
        WinFormat(kExperienceLine, {static_cast<i32>(battle.battleExperience)}),
        kTitleColor,
        TextFont::BoldOutline
    );
    font.DrawText(
        game.drawSurface,
        kVictoryTextX,
        kVictoryGoldY,
        WinFormat(kGoldLine, {static_cast<i32>(battle.battleGold & kGoldMask)}),
        kTitleColor,
        TextFont::BoldOutline
    );
    font.DrawText(
        game.drawSurface,
        kVictoryTextX,
        kVictoryProficiencyY,
        WinFormat(kProficiencyLine, {static_cast<i32>(battle.battleProficiency)}),
        kTitleColor,
        TextFont::BoldOutline
    );
}

// What Game::DrawLevelUpPanel decides of the frame; the draws into `scene`.
void TurnFrame::DrawLevelUpPanelAdvance(Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.levelUpRole != kNoLevelUp || battle.learnedPending == 1)
    {
        messages.panelAct.id = BattleMessages::PanelAct;
        messages.panelAct.action = 0;
        game.acts.Run(messages.panelAct);
        Box(game.painter,
            kEscortShadeX,
            kEscortShadeY,
            kEscortShadeWidth,
            messages.panelHeight + kVictoryShadeExtra,
            0,
            kListShade,
            kListShade,
            FillMode::Blend,
            scene);
        WindowFrame(
            game.painter,
            game.archive,
            messages.panelAct.frame,
            kEscortFrameLeft,
            kEscortTitleTop,
            kEscortFrameRight,
            kEscortTitleBottom,
            0,
            kListFrameBorder,
            scene
        );
        font.DrawText(
            game.drawSurface,
            kLevelUpTitleX,
            kEscortTitleTop,
            Big5(kLevelUpTitle),
            kTitleColor,
            TextFont::BoldOutline
        );
        WindowFrame(
            game.painter,
            game.archive,
            messages.panelAct.frame,
            kEscortFrameLeft,
            kEscortBodyTop,
            kEscortFrameRight,
            messages.panelHeight + kEscortBodyTop,
            0,
            kListFrameBorder,
            scene
        );
    }

    if (messages.GrowPanel(kEscortBodyTop, kLevelUpBodyBottom, kLevelUpGrowDivisor) != 1 ||
        battle.levelUpRole == kNoLevelUp)
    {
        return;
    }

    const auto role = static_cast<std::size_t>(battle.partyRoles[battle.levelUpRole]);
    const auto& name = battle.roleNames[role];
    const std::string roleName(name.data(), std::find(name.begin(), name.end(), '\0') - name.begin());
    const std::string text = WinFormat(kLevelUpLine, {roleName, static_cast<i32>(game.party.roles[role].level)});
    font.DrawText(game.drawSurface, kVictoryTextX, kLevelUpTextY, text, kTitleColor, TextFont::BoldOutline);
}

// What Game::DrawLearnedBox decides of the frame; the draws into `scene`.
void TurnFrame::DrawLearnedBoxAdvance(std::u8string_view line, bool sound, Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.learnedPending != 1)
    {
        return;
    }

    if (sound && messages.panelHeight == 0)
    {
        game.audio.PlaySound(kLearnedSound, game.config.soundVolume);
    }

    const auto role = static_cast<std::size_t>(battle.partyRoles[battle.levelUpRole]);
    const auto& roleName = battle.roleNames[role];
    const std::string name(roleName.data(), std::find(roleName.begin(), roleName.end(), '\0') - roleName.begin());
    const std::string text = WinFormat(line, {name});
    const int halves = static_cast<int>(text.size()) / 2;
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        kLearnedShadeX,
        kEscortShadeY,
        kTagCharWidth * halves + 2 * kTagMargin,
        messages.panelHeight + 2 * kTagMargin,
        0,
        kListShade,
        kListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kLearnedFrameLeft,
        kEscortTitleTop,
        kTagCharWidth * halves + kLearnedFrameLeft,
        messages.panelHeight + kEscortTitleTop,
        0,
        kListFrameBorder,
        scene
    );

    if (messages.GrowPanel(kEscortTitleTop, kLearnedBodyBottom, kLevelUpGrowDivisor) != 1)
    {
        return;
    }

    font.DrawText(game.drawSurface, kLearnedTextX, kLearnedTextY, text, Painter::WhitePixel, TextFont::BoldOutline);
    const std::string skill = WinFormat(kBracketFormat, {battle.lastLearned.name});
    const int quarters = static_cast<int>(skill.size()) >> 2;
    const int skillX = ((kListAdvance * halves) >> 1) - kListAdvance * quarters + kLearnedFrameLeft;
    font.DrawText(game.drawSurface, skillX, kLearnedSkillY, skill, kLearnedSkillColor, TextFont::BoldOutline);
}

// What Game::DrawLevelUpStats decides of the frame; the draws into `scene`.
void TurnFrame::DrawLevelUpStatsAdvance(Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);

    if (battle.levelUpRole == kNoLevelUp)
    {
        return;
    }

    const auto partyRole = static_cast<std::size_t>(battle.partyRoles[battle.levelUpRole]);
    const RoleRecord& now = game.party.roles[partyRole];
    const RoleRecord& before = battle.levelUpBefore;
    std::array<i16, kStatRolls>& rolls = battle.statRolls;
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        kEscortShadeX,
        kStatsShadeY,
        kStatsShadeWidth,
        messages.panelHeight + kVictoryShadeExtra,
        0,
        kListShade,
        kListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kStatsTitleTop,
        kStatsFrameRight,
        kStatsTitleBottom,
        0,
        kListFrameBorder,
        scene
    );
    const auto& name = battle.roleNames[partyRole];
    const std::string roleName(name.data(), std::find(name.begin(), name.end(), '\0') - name.begin());
    font.DrawText(game.drawSurface, kStatsTitleX, kStatsTitleTop, roleName, kTitleColor, TextFont::BoldOutline);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        kEscortFrameLeft,
        kStatsBodyTop,
        kStatsFrameRight,
        messages.panelHeight + kStatsBodyTop,
        0,
        kListFrameBorder,
        scene
    );

    if (messages.GrowPanel(kStatsBodyTop, kStatsBodyBottom, kVictoryGrowDivisor) != 1)
    {
        return;
    }

    const std::array<i32, kStatLines> old = {
        before.maxHitPoints,
        before.maxSpirit,
        before.maxStamina,
        static_cast<u16>(before.strength),
        static_cast<u16>(before.endurance),
        static_cast<u16>(before.wisdom),
        static_cast<u16>(before.agility),
    };

    for (std::size_t line = 0; line < kStatLines; ++line)
    {
        const int y = kStatsFirstY + kStatsLineHeight * static_cast<int>(line);
        font.DrawText(
            game.drawSurface,
            kStatsTextX,
            y,
            WinFormat(kStatLabels[line], {old[line]}),
            Painter::WhitePixel,
            TextFont::BoldOutline
        );
    }

    const bool showNow = battle.levelUpFrames == kShowNow;

    if (showNow)
    {
        rolls = {};
    }
    else
    {
        if (battle.levelUpFrames == kRollStart - 1)
        {
            rolls[0] = static_cast<i16>(now.maxHitPoints - before.maxHitPoints);
            rolls[1] = static_cast<i16>(now.maxSpirit - before.maxSpirit);
            rolls[2] = static_cast<i16>(now.maxStamina - before.maxStamina);
            rolls[3] = static_cast<i16>(now.strength - before.strength);
            rolls[4] = static_cast<i16>(now.endurance - before.endurance);
            rolls[5] = static_cast<i16>(now.wisdom - before.wisdom);
            rolls[6] = static_cast<i16>(now.agility - before.agility);
            rolls[7] = static_cast<i16>(now.rapport - before.rapport);
            rolls[8] = static_cast<i16>(now.reaction - before.reaction);
        }

        if (battle.levelUpFrames < kRollStart && ++battle.levelUpFrames < kRollStart)
        {
            return;
        }
    }

    auto rise = [&game, &font](int y, i32 value)
    {
        font.DrawText(game.drawSurface, kStatsArrowX, y, kArrow, Painter::WhitePixel, TextFont::BoldOutline);
        font.DrawText(
            game.drawSurface,
            kStatsNewX,
            y,
            WinFormat(kNewValueFormat, {value}),
            kLearnedSkillColor,
            TextFont::BoldOutline
        );
    };

    auto tick = [&game]
    {
        game.audio.PlaySound(kRollSound, game.config.soundVolume);
    };

    auto lineY = [](int line)
    {
        return kStatsFirstY + kStatsLineHeight * line;
    };

    if (now.maxHitPoints > before.maxHitPoints)
    {
        rise(lineY(0), now.maxHitPoints - rolls[0]);

        if (rolls[0] > 0)
        {
            --rolls[0];
            tick();
        }
    }

    if (now.maxSpirit > before.maxSpirit)
    {
        rise(lineY(1), now.maxSpirit - rolls[1]);

        if (rolls[0] == 0 && rolls[1] > 0)
        {
            --rolls[1];
            tick();
        }
    }

    if (now.maxStamina > before.maxStamina)
    {
        rise(lineY(2), now.maxStamina - rolls[2]);

        if (rolls[1] == 0 && rolls[2] > 0)
        {
            --rolls[2];
            tick();
        }
    }

    // The attributes compare and count unsigned.
    auto attribute = [&](std::size_t line, i16 newValue, i16 oldValue, std::size_t roll, bool ready)
    {
        if (static_cast<u16>(newValue) <= static_cast<u16>(oldValue))
        {
            return;
        }

        rise(lineY(static_cast<int>(line)), static_cast<u16>(newValue) - static_cast<u16>(rolls[roll]));

        if (ready && rolls[roll] != 0)
        {
            rolls[roll] = static_cast<i16>(rolls[roll] - 1);
            tick();
        }
    };

    attribute(3, now.strength, before.strength, 3, true);
    attribute(4, now.endurance, before.endurance, 4, rolls[3] == 0);
    attribute(5, now.wisdom, before.wisdom, 5, rolls[4] == 0);
    attribute(6, now.agility, before.agility, 6, rolls[5] == 0);
}

// What Game::DrawCastCountdowns decides of the frame; the draws into `scene`: the cast countdown of each party role
// standing as the debug overlay draws an enemy's, a green bar at its place.
void TurnFrame::DrawCastCountdownsAdvance(Scene& scene)
{
    Game& game = this->game;
    BattleState& battle = game.battleState;
    const u32 color = game.painter.MakeColor(0, kDebugGaugeGreen, 0);

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        BattleRole& role = game.battleRoles[index];
        const auto length = static_cast<u16>(role.CastCountdownLength());

        if (role.IsDefeated() || length == 0)
        {
            continue;
        }

        u16 x = 0;
        u16 y = 0;
        role.GetPosition(x, y);
        HudFrame(game.battleHud)
            .FillColor(static_cast<i16>(x), static_cast<i16>(y), length, kDebugGaugeHeight, color, scene);
    }
}

// What Game::DrawBattleDebug decides of the frame; the draws into `scene`.
void TurnFrame::DrawBattleDebugAdvance(Scene& scene)
{
    Game& game = this->game;
    // The menus and lists stay where they are: a highlight jumps to its entry, as in the original.
    const Scene::Still still(scene);
    BattleServices& services = game.battleServices;
    ScenePainter painter(services, scene);
    BattleState& battle = game.battleState;
    SceneFont font(game.mediumFont, scene);

    auto text = [&game, &font](int x, int y, const std::string& line)
    {
        font.DrawText(game.drawSurface, x, y, line, Painter::WhitePixel, TextFont::BoldOutline);
    };

    if (battle.debugOverlay == 1)
    {
        font.SetBackground(TextFont::NoBackground);
        font.SetShadow(0);
        int y = kDebugTop;

        for (u32 index = 0; index < battle.enemyCount; ++index)
        {
            BattleEnemy& enemy = game.battleEnemies[index];
            battle.lastDefeatedObject = enemy.Data();
            i32 hitPoints = 0;
            i32 maximum = 0;
            enemy.GetHitPoints(hitPoints, maximum);
            const i32 level = battle.lastDefeatedObject->data.level;
            text(
                kDebugTop,
                y,
                WinFormat(
                    kEnemyDebugLine,
                    {hitPoints, static_cast<i32>(enemy.CaughtCount()), static_cast<i32>(enemy.GetCommandA()), level}
                )
            );
            y += kListRowHeight;
        }

        y = kDebugTop;

        for (u32 index = 0; index < battle.roleCount; ++index)
        {
            BattleRole& role = game.battleRoles[index];
            text(
                kDebugRolesX,
                y,
                WinFormat(kRoleDebugLine, {static_cast<i32>(role.CaughtCount()), static_cast<i32>(role.GetCommandA())})
            );
            y += kListRowHeight;
        }

        const auto enemies = static_cast<int>(battle.enemyCount);
        const auto units = static_cast<int>(battle.enemyCount + battle.roleCount);
        const int recordsY = kListRowHeight * enemies + kDebugTop;
        text(kDebugTop, recordsY, Big5(kAttackOrder));

        for (int at = 0; at < units; ++at)
        {
            text(
                kDebugListX + kListRowHeight * at,
                recordsY,
                WinFormat(kDebugNumber, {battle.slotRecords[static_cast<std::size_t>(at)].unit})
            );
        }

        const int partyY = kListRowHeight * enemies + kDebugPartyRow;
        text(kDebugTop, partyY, Big5(kPartyOrder));

        for (u32 at = 0; at < battle.roleCount; ++at)
        {
            text(
                kDebugPartyX + kListRowHeight * static_cast<int>(at),
                partyY,
                WinFormat(kDebugNumber, {battle.roleOrder[at]})
            );
        }

        const int drawY = kListRowHeight * enemies + kDebugDrawRow;
        text(kDebugTop, drawY, Big5(kDrawOrder));

        for (int at = 0; at < units; ++at)
        {
            text(
                kDebugListX + kListRowHeight * at,
                drawY,
                WinFormat(kDebugNumber, {battle.drawOrder[static_cast<std::size_t>(at)]})
            );
        }

        text(kDebugStateX, kDebugUnitsY, WinFormat(kUnitsDebugLine, {battle.actingUnit, battle.currentUnit}));

        for (u32 index = 0; index < battle.enemyCount; ++index)
        {
            BattleEnemy& enemy = game.battleEnemies[index];
            enemy.GetPosition(battle.readX, battle.readY);
            const int row = Display::Width * static_cast<i16>(battle.readY);
            // The length is taken as an unsigned word (0x00468ECC).
            const auto gauge = static_cast<u16>(enemy.GaugeLength(services));

            // The original writes the pixels wherever the place puts them.
            for (int pixel = 0; pixel < gauge; ++pixel)
            {
                for (const int at :
                     {row + pixel + static_cast<i16>(battle.readX),
                      row + pixel + Display::Width + static_cast<i16>(battle.readX)})
                {
                    if (at >= 0 && at < Display::Width * Display::Height)
                    {
                        game.drawSurface[at] = kGaugePixel;
                    }
                }
            }

            const auto second = static_cast<u16>(enemy.CastCountdownLength());

            if (second != 0)
            {
                HudFrame(game.battleHud)
                    .FillColor(
                        static_cast<i16>(battle.readX),
                        static_cast<i16>(battle.readY),
                        second,
                        kDebugGaugeHeight,
                        painter.MakeColor(0, kDebugGaugeGreen, 0),
                        scene
                    );
            }
        }

        text(
            kDebugStateX,
            kDebugFlagsY,
            WinFormat(
                kFlagsDebugLine,
                {battle.enemiesUnhurt, static_cast<i32>(battle.darkenUnit), game.fightTalk.battleRuns}
            )
        );
        text(
            kDebugStateX,
            kDebugMenuY,
            WinFormat(kMenuDebugLine, {battle.result, battle.mouseMode, battle.menuCommand})
        );
        text(kDebugStateX, kDebugCountsY, WinFormat(kCommandDebugLine, {battle.turnPlaying}));
        text(
            kDebugStateX,
            kDebugAimY,
            WinFormat(kAimDebugLine, {battle.aimTarget, battle.battleBusy, battle.turnPending})
        );
        text(kDebugLocksX, kDebugTop, WinFormat(kLockDebugLine, {battle.sweepTotal, battle.sweepTargets}));
        text(kDebugLocksX, kDebugFlagsY, WinFormat(kAllHitDebugLine, {battle.sweepStep}));
        text(kDebugRightX, kDebugMenuY, WinFormat(kBattleDebugLine, {static_cast<i32>(battle.battle)}));
        text(kDebugRightX, kDebugUnitsY, WinFormat(kGoneDebugLine, {static_cast<i32>(battle.enemiesGone)}));
        text(
            kDebugRightX,
            kDebugCountsY,
            WinFormat(kTalkDebugLine, {static_cast<i32>(battle.unk5774E9), battle.choiceReady})
        );

        // The frames per second divide (idiv) by the milliseconds between the last two frames: none faults.
        if (battle.frameMilliseconds == 0)
        {
            Fault(game.errors, u8"Integer divide by zero (0x004691B6)");
        }

        text(kDebugStateX, kDebugTop, WinFormat(kFrameDebugLine, {kMillisecondsPerSecond / battle.frameMilliseconds}));
    }

    if (battle.showRoleBlocks > 0)
    {
        int x = kDebugTop;

        for (const RoleBattleBlock& block : game.party.battleBlocks)
        {
            text(x, kDebugTop, WinFormat(kBlockExperience, {block.values[kBlockExperienceAt]}));
            text(x, kDebugFlagsY, WinFormat(kBlockNextExperience, {block.values[kBlockNextExperienceAt]}));
            text(x, kDebugMenuY, WinFormat(kBlockNextSpecial, {block.values[kBlockNextSpecialAt] & kBlockSpecialMask}));
            x += kDebugBlockStep;
        }
    }

    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawCommandPanel decides of the frame; the draws into `scene`.
void TurnFrame::DrawCommandPanelAdvance(i32 nameIndex, Scene& scene)
{
    Game& game = this->game;
    BattleState& battle = game.battleState;
    i32 grown = battle.menuGrow;

    // swd3e: the menu opens at its place.
    if (grown != kMenuOpened)
    {
        if (battle.unk5772AC == 0)
        {
            battle.unk5772AC = 1;
        }

        battle.menuX = BattleState::MenuHomeX;
        battle.menuY = BattleState::MenuHomeY;
    }

    if (grown >= kMenuOpened)
    {
        grown = kMenuOpened;
        battle.menuGrow = kMenuOpened;
    }

    if (battle.listRows < 0)
    {
        battle.listRows = 0;
    }

    // swd3e: a menu of fewer than two listed commands has the short gauge.
    const int levels = battle.listedCommands < kShortGaugeCommands ? kShortGaugeLevels : kFullGaugeLevels;
    HudFrame(game.battleHud).DrawTallGaugeAdvance(battle.menuX, battle.menuY, grown, levels, scene);

    if (battle.menuGrow < kMenuOpened)
    {
        ++battle.menuGrow;
        --battle.listRows;
        return;
    }

    SceneFont font(game.mediumFont, scene);
    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
    const auto partyRole = static_cast<std::size_t>(battle.partyRoles[static_cast<std::size_t>(nameIndex)]);
    const auto& name = battle.roleNames[partyRole];
    const std::string text(name.data(), std::find(name.begin(), name.end(), '\0') - name.begin());
    const int halfLength = static_cast<int>(text.size()) >> 1;
    const int x = battle.menuX + kMenuNameStep * (kMenuNameCenter - (halfLength - kMenuNameShift));
    font.DrawText(game.drawSurface, x, battle.menuY + kMenuNameY, text, kTitleColor, TextFont::BoldOutline);

    if (battle.menuCommand > kLastGridCommand)
    {
        battle.menuCommand = 1;
    }

    this->DrawCommandMenuAdvance(battle.menuX + kCommandMenuX, battle.menuY + kCommandMenuY, battle.menuCommand, scene);
    HudFrame(game.battleHud)
        .DrawRoleIconAdvance(static_cast<int>(partyRole), battle.menuX + kRoleIconX, battle.menuY + kRoleIconY, scene);
}

}  // namespace swd3e::smooth
