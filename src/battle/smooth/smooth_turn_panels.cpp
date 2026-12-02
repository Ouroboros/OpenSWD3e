#include "battle/smooth/smooth_turn.h"

#include <algorithm>
#include <array>
#include <string>

#include "battle/smooth/smooth_hud.h"
#include "battle/smooth/smooth_messages.h"
#include "core/format.h"
#include "font/text_font.h"
#include "game/game.h"
#include "item/item_list.h"
#include "org/fame.h"
#include "text/big5.h"
#include "ui/ui_draw.h"

namespace swd3e::smooth
{

namespace
{

constexpr int kEscortShadeHeight = 0x58;

constexpr int kEscortTitleX = 0xFC;

constexpr int kEscortBodyBottom = 0x104;

constexpr int kEscortBarLeft = 2;

constexpr int kEscortBarUp = 0x12;

constexpr int kEscortAdvance = 0x12;

constexpr int kEscortRowTop = 8;

constexpr int kEscortNameX = 0xC;

constexpr int kEscortNoneTop = 0x1E;

constexpr int kObjectStatsFrameInset = 4;

constexpr int kObjectStatsFrameRight = 0x3C;

constexpr int kObjectStatsFrameBottom = 0x3A;

constexpr int kObjectStatsLabelX = 8;

constexpr int kObjectStatsValueX = 0x22;

constexpr int kObjectStatsFirstRow = 8;

constexpr int kObjectStatsRowStep = 0x10;

constexpr u32 kObjectStatsValueGreen = 0x18;

}  // namespace

// What Game::DrawEscortList decides of the frame; the draws into `scene`.
void TurnFrame::DrawEscortListAdvance(int x, int y, Scene& scene)
{
    constexpr std::u8string_view kEscortTitle = u8"佈置護駕";  // 0x004BF748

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
        TurnFrame::PanelShadeX,
        TurnFrame::PanelShadeY,
        TurnFrame::PanelShadeWidth,
        kEscortShadeHeight,
        0,
        TurnFrame::ListShade,
        TurnFrame::ListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        TurnFrame::PanelFrameLeft,
        TurnFrame::PanelTitleTop,
        TurnFrame::PanelFrameRight,
        TurnFrame::PanelTitleBottom,
        0,
        TurnFrame::ListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        kEscortTitleX,
        TurnFrame::PanelTitleTop,
        Big5(kEscortTitle),
        TurnFrame::TitleColor,
        TextFont::BoldOutline
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        TurnFrame::PanelFrameLeft,
        TurnFrame::PanelBodyTop,
        TurnFrame::PanelFrameRight,
        kEscortBodyBottom,
        0,
        TurnFrame::ListFrameBorder,
        scene
    );
    Box(game.painter,
        x - kEscortBarLeft,
        y + BattleState::SpecialRowHeight * battle.guardCursor - kEscortBarUp,
        TurnFrame::PanelShadeWidth,
        BattleState::ListBarHeight,
        TurnFrame::ListBarRed,
        TurnFrame::ListBarGreen,
        0,
        FillMode::Gradient,
        scene);

    for (int left = battle.escortCount; left > 0; --left)
    {
        const BattleRole& escort = game.battleRoles[battle.roleCount - static_cast<u32>(left)];
        const int rowY = y + BattleState::SpecialRowHeight * (battle.escortCount - left) + kEscortRowTop;

        // swd3e: a defeated escort shows 無, dark.
        if (escort.IsDefeated())
        {
            font.DrawText(
                game.drawSurface,
                x + kEscortNameX,
                rowY,
                Big5(ItemNode::EmptyName),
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
            Big5(ItemNode::EmptyName),
            battle.darkColor,
            TextFont::BoldOutline
        );
    }

    font.SetAdvance(TurnFrame::ListAdvance);
}

// What Game::DrawObjectStats decides of the frame; the draws into `scene`.
void TurnFrame::DrawObjectStatsAdvance(int x, int y, Scene& scene)
{
    constexpr int kObjectStatsWidth = 0x40;
    constexpr int kObjectStatsHeight = 0x42;
    constexpr u16 kTintedFame = 10;  // the fame from which the panel takes the tint of the object's element
    constexpr std::u8string_view kAttackLabel = u8"攻:";   // 0x004BF8F0
    constexpr std::u8string_view kDefenseLabel = u8"防:";  // 0x004BF8EC
    constexpr std::u8string_view kAgilityLabel = u8"敏:";  // 0x004BF8E8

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
    Box(game.painter,
        x,
        y,
        kObjectStatsWidth,
        kObjectStatsHeight,
        0,
        TurnFrame::ListShade,
        TurnFrame::ListShade,
        FillMode::Quarter,
        scene);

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
        TurnFrame::ListFrameBorder,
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
        const std::string number = WinFormat(TurnFrame::CostFormat, {static_cast<i32>(value)});
        font.DrawText(game.drawSurface, x + kObjectStatsValueX, top, number, green, TextFont::BoldOutline);
        top += kObjectStatsRowStep;
    }
}

// What Game::DrawRefineStats decides of the frame; the draws into `scene`.
void TurnFrame::DrawRefineStatsAdvance(int x, int y, Scene& scene)
{
    constexpr int kRefineStatsWidth = 0x44;  // DrawRefineStats (swd3e)
    constexpr int kRefineStatsHeight = 0x40;
    constexpr int kRefineArrow = 0x23B6;  // the arrow after each value
    constexpr int kRefineArrowFrame = 0x13;
    constexpr int kRefineArrowX = 0x16;
    constexpr std::u8string_view kRefineAttack = u8"攻";   // 0x004BEFF0
    constexpr std::u8string_view kRefineDefense = u8"防";  // 0x004BEFDC
    constexpr std::u8string_view kRefineAgility = u8"敏";  // 0x004BEFD8

    Game& game = this->game;
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.smallFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    battle.menuSlide = 0;
    Box(game.painter,
        x,
        y,
        kRefineStatsWidth,
        kRefineStatsHeight,
        0,
        TurnFrame::ListShade,
        TurnFrame::ListShade,
        FillMode::Quarter,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + kObjectStatsFrameInset,
        y + kObjectStatsFrameInset,
        x + kObjectStatsFrameRight,
        y + kObjectStatsFrameBottom,
        0,
        TurnFrame::ListFrameBorder,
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
            WinFormat(TurnFrame::CostFormat, {value}),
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
    constexpr int kChargeWidth = 0x6E;  // DrawChargePanel (swd3e)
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

    Game& game = this->game;
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.largeFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        x,
        y,
        kChargeWidth,
        kChargeHeight,
        0,
        TurnFrame::ListShade,
        TurnFrame::ListShade,
        FillMode::Quarter,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + TurnFrame::ListFrameInset,
        y + TurnFrame::TitleTop,
        x + kChargeFrameRight,
        y + TurnFrame::TitleBottom,
        0,
        TurnFrame::ListFrameBorder,
        scene
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        x + TurnFrame::ListFrameInset,
        y + TurnFrame::ListFrameTop,
        x + kChargeFrameRight,
        y + kChargeFrameBottom,
        0,
        TurnFrame::ListFrameBorder,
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
        y + TurnFrame::TitleTop,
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
            font.SetBackground(TurnFrame::HighlightBackground);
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
    constexpr std::u8string_view kFusionTitle = u8"護駕融合";  // 0x004BF754 (swd3e)
    constexpr int kFusionStatsX = 0x172;                       // the refine stats of the escort at guardCursor
    constexpr int kFusionStatsRow = 0x18;
    constexpr int kFusionStatsTop = 0xAA;

    Game& game = this->game;
    const Scene::Still still(scene);
    BattleState& battle = game.battleState;
    BattleMessages& messages = game.battleMessages;
    SceneFont font(game.mediumFont, scene);
    messages.panelAct.id = BattleMessages::PanelAct;
    messages.panelAct.action = 0;
    game.acts.Run(messages.panelAct);
    Box(game.painter,
        TurnFrame::PanelShadeX,
        TurnFrame::PanelShadeY,
        TurnFrame::PanelShadeWidth,
        kEscortShadeHeight,
        0,
        TurnFrame::ListShade,
        TurnFrame::ListShade,
        FillMode::Blend,
        scene);
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        TurnFrame::PanelFrameLeft,
        TurnFrame::PanelTitleTop,
        TurnFrame::PanelFrameRight,
        TurnFrame::PanelTitleBottom,
        0,
        TurnFrame::ListFrameBorder,
        scene
    );
    font.DrawText(
        game.drawSurface,
        kEscortTitleX,
        TurnFrame::PanelTitleTop,
        Big5(kFusionTitle),
        TurnFrame::TitleColor,
        TextFont::BoldOutline
    );
    WindowFrame(
        game.painter,
        game.archive,
        messages.panelAct.frame,
        TurnFrame::PanelFrameLeft,
        TurnFrame::PanelBodyTop,
        TurnFrame::PanelFrameRight,
        kEscortBodyBottom,
        0,
        TurnFrame::ListFrameBorder,
        scene
    );

    for (int left = battle.escortCount; left > 0; --left)
    {
        const BattleRole& escort = game.battleRoles[battle.roleCount - static_cast<u32>(left)];
        const int rowY = y + BattleState::SpecialRowHeight * (battle.escortCount - left) + kEscortRowTop;

        if (escort.IsDefeated())
        {
            font.DrawText(
                game.drawSurface,
                x + kEscortNameX,
                rowY,
                Big5(ItemNode::EmptyName),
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
        y + BattleState::SpecialRowHeight * battle.guardCursor - kEscortBarUp,
        TurnFrame::PanelShadeWidth,
        BattleState::ListBarHeight,
        TurnFrame::ListBarRed,
        TurnFrame::ListBarGreen,
        0,
        FillMode::Gradient,
        scene);

    if (battle.escortCount == 1)
    {
        font.DrawText(
            game.drawSurface,
            x + kEscortNameX,
            y + kEscortNoneTop,
            Big5(ItemNode::EmptyName),
            battle.darkColor,
            TextFont::BoldOutline
        );
    }

    font.SetAdvance(TurnFrame::ListAdvance);
}

}  // namespace swd3e::smooth
