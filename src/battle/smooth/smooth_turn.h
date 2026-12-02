#pragma once

#include <string_view>

#include "battle/battle_message.h"
#include "battle/smooth/smooth_draw.h"
#include "core/types.h"

namespace swd3e
{

class Game;

}  // namespace swd3e

// The rebuild's smooth battle (deviations.md): the menus, lists and panels of the battle's turns (battle_turn.cpp)
// split into the part deciding the frame and the part drawing it.
namespace swd3e::smooth
{

class TurnFrame
{
public:
    explicit TurnFrame(Game& game);

    int FadeFieldOutAdvance(Scene& scene);

    void FieldFadeFrameAdvance(int counting, Scene& scene);

    void DrawListTabsAdvance(int x, int y, Scene& scene);

    void DrawCommandMenuAdvance(int x, int y, int cursor, Scene& scene);

    void DrawThrowListAdvance(int x, int y, int cursor, int top, Scene& scene);

    void DrawRefineListAdvance(int x, int y, int cursor, Scene& scene);

    void DrawSpecialListAdvance(int x, int y, int cursor, Scene& scene);

    void DrawEscortListAdvance(int x, int y, Scene& scene);

    void DrawTargetTagAdvance(int x, int y, Scene& scene);

    void DrawControlMenuAdvance(int x, int y, int cursor, Scene& scene);

    void DrawSpellListAdvance(int x, int y, int cursor, int top, Scene& scene);

    void DrawItemListAdvance(int x, int y, int cursor, int top, Scene& scene);
    void DrawObjectStatsAdvance(int x, int y, Scene& scene);
    void DrawRefineStatsAdvance(int x, int y, Scene& scene);
    int DrawChargePanelAdvance(int x, int y, int cursor, Scene& scene);
    void DrawEscortFusionListAdvance(int x, int y, Scene& scene);
    void DrawTitledItemListAdvance(
        int x,
        int y,
        int cursor,
        int top,
        int category,
        std::u8string_view title,
        Scene& scene
    );

    void DrawVictoryPanelAdvance(Scene& scene);

    void DrawLevelUpPanelAdvance(Scene& scene);

    void DrawLearnedBoxAdvance(std::u8string_view line, bool sound, Scene& scene);

    void DrawLevelUpStatsAdvance(Scene& scene);

    void DrawBattleDebugAdvance(Scene& scene);

    void DrawCastCountdownsAdvance(Scene& scene);

    void DrawCommandPanelAdvance(i32 nameIndex, Scene& scene);

private:
    // Shared styling and panel frame geometry used across TurnFrame's split implementation files.
    static constexpr u16 HighlightBackground = 0xF000;
    static constexpr int ListShade = 4;
    static constexpr int ListFrameInset = 6;
    static constexpr int ListFrameTop = 0x28;
    static constexpr int ListFrameBorder = BattleMessage::Frame | 8;
    static constexpr int TitleTop = 8;
    static constexpr int TitleBottom = 0x18;
    static constexpr u16 TitleColor = 0xFFC0;
    static constexpr int ListAdvance = 0x10;
    static constexpr int ListBarRed = 0x1F;
    static constexpr int ListBarGreen = 0x14;
    static constexpr int PanelShadeX = 0xC4;  // the 佈置護駕 panel
    static constexpr int PanelShadeY = 0xB0;
    static constexpr int PanelShadeWidth = 0xBC;
    static constexpr int PanelFrameLeft = 0xC8;
    static constexpr int PanelFrameRight = 0x178;
    static constexpr int PanelTitleTop = 0xB4;
    static constexpr int PanelTitleBottom = 0xC4;
    static constexpr int PanelBodyTop = 0xD4;
    static constexpr int TagCharWidth = 0x14;
    static constexpr int TagMargin = 4;
    static constexpr std::string_view CostFormat = "%3d";

    Game& game;
};

}  // namespace swd3e::smooth
