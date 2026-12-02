#include "battle/smooth/smooth_turn.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>

#include "battle/smooth/smooth_hud.h"
#include "battle/smooth/smooth_messages.h"
#include "core/fault.h"
#include "core/format.h"
#include "crt/msvc.h"
#include "font/text_font.h"
#include "game/game.h"
#include "org/fame.h"
#include "platform/display.h"
#include "text/big5.h"
#include "ui/ui_draw.h"

namespace swd3e::smooth
{

namespace
{

constexpr u16 kGaugePixel = 0xEEEE;

constexpr u32 kDebugGaugeGreen = 0x18;

constexpr int kDebugGaugeHeight = 3;

}  // namespace

TurnFrame::TurnFrame(Game& game)
    : game(game)
{
}

// What Game::FadeFieldOut decides of the frame; the draws into `scene`.
int TurnFrame::FadeFieldOutAdvance(Scene& scene)
{
    constexpr i32 kFieldFadeStep = 2;
    constexpr i32 kFieldFadeEnd = -0x20;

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

// What Game::DrawCommandMenu decides of the frame; the draws into `scene`.
void TurnFrame::DrawCommandMenuAdvance(int x, int y, int cursor, Scene& scene)
{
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

    if (role.roleBlock[0] == BattleUnit::MaxFury && role.MarkBit1() == 0)
    {
        battle.commandEnabled[3] = 1;
    }

    game.BuildCommandMenu();

    auto highlight = [&game, &font](int left, int top, std::u8string_view name, u16 color)
    {
        font.SetBackground(TurnFrame::HighlightBackground);
        font.DrawText(game.drawSurface, left, top, name, color, TextFont::BoldOutline);
        font.SetBackground(TextFont::NoBackground);
    };

    auto entry = [&game, &battle, &font, &highlight, x, y, cursor](std::size_t at, std::u8string_view name)
    {
        const u16 color = battle.commandEnabled[at] == 1 ? battle.lightColor : battle.darkColor;
        const int left = x + BattleState::MenuColumnWidth *
                                 static_cast<int>(at % static_cast<std::size_t>(BattleState::MenuColumns));
        const int top =
            y + BattleState::MenuRowHeight * static_cast<int>(at / static_cast<std::size_t>(BattleState::MenuColumns));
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

        u8& enabled = battle.commandEnabled[BattleState::FixedCommands + listed];

        if (role.CanUseAccessory(battle.commandKinds[listed]) != 1 || enabled != 1)
        {
            enabled = 0;
        }

        entry(BattleState::FixedCommands + listed, name);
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
            const int rowTop = top + BattleState::MenuRowHeight * static_cast<int>(at);
            font.DrawText(game.drawSurface, left + 4, rowTop + 1, names[at], battle.lightColor, TextFont::BoldShadow);

            if (static_cast<i32>(at) + 1 == row)
            {
                highlight(left + 3, rowTop, names[at], battle.lightColor);
            }
        }
    };

    if (battle.ghostOrdersOpen == 1)
    {
        battle.menuCommand = BattleState::GhostMenuEntry;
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
                const int left = kElementsLeft + BattleState::MenuRowHeight * static_cast<int>(at);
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

// What Game::DrawTargetTag decides of the frame; the draws into `scene`.
void TurnFrame::DrawTargetTagAdvance(int x, int y, Scene& scene)
{
    constexpr int kTagMirrorRight = 0x276;  // the name tag of the aimed enemy
    constexpr int kTagFrameHeight = 0x18;   // swd3e (swd32: 0x10)
    constexpr int kTagFramePad = 4;         // swd3e: the frame reaches 4 past the name
    constexpr int kTagBoxHeight = 0x1C;     // swd3e: a quarter-dark box
    constexpr int kTagTintUp = 3;           // swd3e: tinted by the element once the hit points show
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
    const int left = battle.mirrored == 1 ? kTagMirrorRight - TurnFrame::TagCharWidth * halves - x : x;
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    const int width = TurnFrame::TagCharWidth * halves;
    Box(game.painter,
        left - TurnFrame::TagMargin,
        y - TurnFrame::TagMargin,
        width + 2 * TurnFrame::TagMargin,
        kTagBoxHeight,
        0,
        TurnFrame::ListShade,
        TurnFrame::ListShade,
        FillMode::Quarter,
        scene);

    if (known >= kKnownHitPoints)
    {
        const BattleMessages::ElementTint& tint = BattleMessages::ElementTints[static_cast<std::size_t>(element)];
        Box(game.painter,
            left - TurnFrame::TagMargin,
            y - kTagTintUp,
            width + 2 * TurnFrame::TagMargin,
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
        TurnFrame::ListFrameBorder,
        scene
    );
    font.SetAdvance(TurnFrame::TagCharWidth);
    font.DrawText(game.drawSurface, left + kTagNameX, y + kTagNameY, name, Painter::WhitePixel, TextFont::BoldOutline);
    font.SetAdvance(TurnFrame::ListAdvance);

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
    constexpr int kControlTiles = 0x2387;  // the 控制 menu (swd3e; swd32: 0x234E)
    constexpr int kControlBoxLeft = 8;
    constexpr int kControlTitleUp = 0x28;
    constexpr int kControlTitleTextUp = 0x20;
    constexpr int kControlColumns = 4;
    constexpr int kControlTitleRows = 2;
    constexpr i8 kControlFill = 0x48;
    constexpr std::u8string_view kSpecialFormat = u8"特殊%d";  // 0x004BF76C
    constexpr std::u8string_view kReleaseName = u8"釋放";      // 0x004BF60C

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
            font.SetBackground(TurnFrame::HighlightBackground);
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
        Big5(BattleState::AccessoryCommandNames[BattleState::ControlCommand - BattleState::FirstAccessoryCommand]),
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

    for (int choice = 0; choice < BattleState::ControlObjects; ++choice)
    {
        std::string name;
        u32 id = 0;

        if (enemy.ItemName(game.database, choice, name, id) != 1)
        {
            continue;
        }

        ++shown;
        ++number;
        top += BattleState::ListRowHeight;
        entry(top, name, cursor == number);

        if (cursor == number)
        {
            battle.controlChoice = 0;
            battle.orderedSkill = static_cast<i32>(id);
        }
    }

    number = shown + 1;
    top = y + BattleState::ListRowHeight * shown;

    for (int choice = 0; choice < BattleState::ControlSkills; ++choice)
    {
        std::string name;

        if (enemy.SkillName(game.database, choice, name) != 1)
        {
            continue;
        }

        ++shown;
        ++number;
        top += BattleState::ListRowHeight;
        entry(top, WinFormat(kSpecialFormat, {choice + 1}), cursor == number);

        if (cursor == number)
        {
            battle.orderedSkill = 0;
            battle.controlChoice = choice + 1;
        }
    }

    const int last = shown + 1;
    entry(y + BattleState::ListRowHeight * last, Big5(kReleaseName), cursor == last + 1);
    font.SetBackground(TextFont::NoBackground);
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
    constexpr std::string_view kFrameDebugLine = "FRAME:%d";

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
            y += BattleState::ListRowHeight;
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
            y += BattleState::ListRowHeight;
        }

        const auto enemies = static_cast<int>(battle.enemyCount);
        const auto units = static_cast<int>(battle.enemyCount + battle.roleCount);
        const int recordsY = BattleState::ListRowHeight * enemies + kDebugTop;
        text(kDebugTop, recordsY, Big5(kAttackOrder));

        for (int at = 0; at < units; ++at)
        {
            text(
                kDebugListX + BattleState::ListRowHeight * at,
                recordsY,
                WinFormat(kDebugNumber, {battle.slotRecords[static_cast<std::size_t>(at)].unit})
            );
        }

        const int partyY = BattleState::ListRowHeight * enemies + kDebugPartyRow;
        text(kDebugTop, partyY, Big5(kPartyOrder));

        for (u32 at = 0; at < battle.roleCount; ++at)
        {
            text(
                kDebugPartyX + BattleState::ListRowHeight * static_cast<int>(at),
                partyY,
                WinFormat(kDebugNumber, {battle.roleOrder[at]})
            );
        }

        const int drawY = BattleState::ListRowHeight * enemies + kDebugDrawRow;
        text(kDebugTop, drawY, Big5(kDrawOrder));

        for (int at = 0; at < units; ++at)
        {
            text(
                kDebugListX + BattleState::ListRowHeight * at,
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
            text(
                x,
                kDebugMenuY,
                WinFormat(
                    kBlockNextSpecial,
                    {block.values[RoleBattleBlock::NextSpecial] & static_cast<i32>(RoleBattleBlock::SpecialIdMask)}
                )
            );
            x += kDebugBlockStep;
        }
    }

    font.SetShadow(0);
    font.SetBackground(TextFont::NoBackground);
}

// What Game::DrawCommandPanel decides of the frame; the draws into `scene`.
void TurnFrame::DrawCommandPanelAdvance(i32 nameIndex, Scene& scene)
{
    constexpr u16 kShortGaugeCommands = 2;  // DrawCommandPanel: the tall gauge's levels by the commands listed
    constexpr int kShortGaugeLevels = 4;
    constexpr int kFullGaugeLevels = 6;
    constexpr i32 kLastGridCommand = 9;  // a command past the grid goes back to 1
    constexpr int kRoleIconX = 0x1E;     // the role's icon over the menu
    constexpr int kRoleIconY = 0x21;
    constexpr int kMenuNameStep = 8;
    constexpr int kMenuNameCenter = 0xA;  // swd3e (0x00472081)
    constexpr int kMenuNameShift = 2;
    constexpr int kMenuNameY = 0xE;
    constexpr int kCommandMenuX = 0xE;
    constexpr int kCommandMenuY = 0x28;  // swd3e (0x004720C6)

    Game& game = this->game;
    BattleState& battle = game.battleState;
    i32 grown = battle.menuGrow;

    // swd3e: the menu opens at its place.
    if (grown != BattleState::MenuOpened)
    {
        if (battle.unk5772AC == 0)
        {
            battle.unk5772AC = 1;
        }

        battle.menuX = BattleState::MenuHomeX;
        battle.menuY = BattleState::MenuHomeY;
    }

    if (grown >= BattleState::MenuOpened)
    {
        grown = BattleState::MenuOpened;
        battle.menuGrow = BattleState::MenuOpened;
    }

    if (battle.listRows < 0)
    {
        battle.listRows = 0;
    }

    // swd3e: a menu of fewer than two listed commands has the short gauge.
    const int levels = battle.listedCommands < kShortGaugeCommands ? kShortGaugeLevels : kFullGaugeLevels;
    HudFrame(game.battleHud).DrawTallGaugeAdvance(battle.menuX, battle.menuY, grown, levels, scene);

    if (battle.menuGrow < BattleState::MenuOpened)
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
    font.DrawText(game.drawSurface, x, battle.menuY + kMenuNameY, text, TurnFrame::TitleColor, TextFont::BoldOutline);

    if (battle.menuCommand > kLastGridCommand)
    {
        battle.menuCommand = 1;
    }

    this->DrawCommandMenuAdvance(battle.menuX + kCommandMenuX, battle.menuY + kCommandMenuY, battle.menuCommand, scene);
    HudFrame(game.battleHud)
        .DrawRoleIconAdvance(static_cast<int>(partyRole), battle.menuX + kRoleIconX, battle.menuY + kRoleIconY, scene);
}

}  // namespace swd3e::smooth
