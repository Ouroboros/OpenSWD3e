#include <algorithm>
#include <array>

#include "battle/smooth/smooth_turn.h"
#include "game/game.h"
#include "pic/picture_ops.h"
#include "platform/display.h"

namespace swd3e
{

namespace
{

constexpr i32 kScrollUp = 1;  // BattleState::hoverScrollPart: the scroll part under the pointer

constexpr i32 kScrollDown = 2;

constexpr i32 kScrollAbove = 3;

constexpr i32 kScrollBelow = 4;

constexpr int kHitSquare = 8;

constexpr int kEnemyHitStep = 2;

constexpr i32 kRepeatDelay = 0xF;  // the keys of the battle: held keys repeat from this frame

constexpr i32 kRepeatStep = 3;

}  // namespace

// swd3e.exe 0x0046BFB0: the pointer over the battle (only when it moved, or while mouseMode): the click regions of
// a talk choose Talk::choice; then by battle state: 0 and 1 (outside the menu) find the party panel under it
// (anyStateRole); 1 picks the row of an open choice (ghost's orders, 煉妖, elements), the command of the role that
// took 蓄勁, or the enabled menu command under it (a grid of three a row); 2, 4, 0x1B, 0x29 and 0x50 pick a page tab
// and a list row, or the scroll arrows, track and thumb (hoverScrollPart 1..4); 3 aims at the unit whose picture is
// under it (or the party portrait), 9 the ghost's target; 5, 0xA, 8 and 0x1E pick a row or a cell. 1 when something
// is under the pointer.
int Game::MouseHover()
{
    constexpr int kPanelsTop = 0x182;  // the pointer over the battle
    constexpr int kPanelLeftMargin = 0x18;
    constexpr int kPanelWidth = 0x74;
    constexpr int kMenuHitLeft = 0xA;
    constexpr int kMenuHitRight = 0xAC;  // swd3e: three columns of 0x36
    constexpr int kMenuHitTop = 0x28;
    constexpr int kMenuHitBottom = 0x70;  // swd3e: three rows
    constexpr int kMenuHitColumn = 0x36;
    constexpr int kGhostOrdersLeft = 0x158;  // swd3e: the choices of the menu under the pointer
    constexpr int kGhostOrdersRight = 0x1B0;
    constexpr int kGhostOrdersFirst = 0x8A;
    constexpr int kGhostOrdersEnd = 0x14A;
    constexpr int kRefineOptionsLeft = 0x180;
    constexpr int kRefineOptionsRight = 0x1AC;
    constexpr int kRefineOptionsFirst = 0xE4;
    constexpr int kRefineOptionsEnd = 0x114;
    constexpr int kElementsHitTop = 0x112;
    constexpr int kElementsHitBottom = 0x12C;
    constexpr int kElementsHitFirst = 0x11C;
    constexpr int kElementsHitEnd = 0x194;
    constexpr int kGatherHitTop = 0x2C;  // the two commands of the role that took 蓄勁
    constexpr int kGatherHitBottom = 0x46;
    constexpr int kGatherHitFirst = 0x6A;
    constexpr int kTabsHitTop = 0x82;
    constexpr int kTabsHitBottom = 0xA0;
    constexpr int kTabsHitFirst = 0x10A;
    constexpr int kSpellTabsEnd = 0x188;
    constexpr int kItemTabsEnd = 0x1B2;
    constexpr int kListHitLeft = 0xE0;
    constexpr int kSpellListRight = 0x180;
    constexpr int kItemListRight = 0x19C;
    constexpr int kThrowListRight = 0x194;
    constexpr int kListHitFirst = 0xBE;
    constexpr int kListHitEnd = 0x14A;
    constexpr int kScrollUpTop = 0x9E;
    constexpr int kScrollUpBottom = 0xAE;
    constexpr int kSpellScrollLeft = 0x192;
    constexpr int kSpellScrollRight = 0x1A4;
    constexpr int kSpellScrollDownTop = 0x12A;
    constexpr int kSpellScrollDownBottom = 0x13A;
    constexpr int kItemScrollLeft = 0x19E;
    constexpr int kItemScrollRight = 0x1B0;
    constexpr int kItemScrollDownTop = 0x12E;
    constexpr int kItemScrollDownBottom = 0x13E;
    constexpr int kThrowScrollDownBottom = 0x140;
    constexpr int kEscortHitLeft = 0xC4;
    constexpr int kEscortHitRight = 0x178;
    constexpr int kEscortHitFirst = 0xEC;
    constexpr int kEscortHitEnd = 0x118;
    constexpr int kSpecialHitRight = 0x199;
    constexpr int kSpecialHitFirst = 0xBA;
    constexpr int kSpecialHitEnd = 0x162;

    BattleState& battle = this->battleState;
    const int x = this->state.pointerX;
    const int y = this->state.pointerY;

    // The rebuild (deviations.md): the keyboard taken up (Input::KeyboardInUse) leaves the mouse mode, the pointer out
    // of play letting go once of what was under it.
    if (this->input.KeyboardInUse())
    {
        if (battle.mouseMode == 0)
        {
            return 0;
        }

        battle.mouseMode = 0;
    }
    else if (battle.pointerX == x && battle.pointerY == y)
    {
        if (battle.mouseMode == 0)
        {
            return 0;
        }
    }
    else
    {
        battle.mouseMode = 1;
        battle.promptFrames = 0;
    }

    battle.pointerX = x;
    battle.pointerY = y;

    if (!this->state.clickRegions.regions.empty())
    {
        const int index = this->state.clickRegions.Find(x, y, battle.hoverRegion);

        if (battle.hoverRegion != nullptr)
        {
            this->talk.choice = index;
        }
    }

    // The pointer is compared unsigned throughout (jbe/jnb in the original).
    auto inside = [](int value, int low, int high)
    {
        return static_cast<u32>(value) > static_cast<u32>(low) && static_cast<u32>(value) < static_cast<u32>(high);
    };

    // The step of a hit test over bands (inline in the original): the band of `value` among `bands` bands of `size`
    // ending at `first`, `first` + `size`, ...; -1 outside them.
    auto band = [&inside](int value, int first, int size, int end)
    {
        int found = 0;

        for (int edge = first; edge < end; edge += size)
        {
            if (inside(value, edge - size, edge))
            {
                return found;
            }

            ++found;
        }

        return -1;
    };

    auto panelUnder = [&battle, x, y, &inside](bool lastWins)
    {
        if (!inside(y, kPanelsTop, Display::Height))
        {
            return false;
        }

        bool found = false;

        for (u32 index = 0; index < battle.roleCount; ++index)
        {
            // The roles after the party read on past partyRoles and PortraitX (the ghost takes the panel of party
            // role 1, at 0x5D), as the original does.
            const std::optional<i32> role = battle.PartyRoleRead(index);
            const std::optional<int> left = role ? BattleState::PortraitXRead(*role) : std::nullopt;

            if (left && inside(x, *left - kPanelLeftMargin, *left + kPanelWidth))
            {
                battle.anyStateRole = static_cast<u16>(index + BattleState::FirstRoleUnit);
                found = true;

                if (!lastWins)
                {
                    return true;
                }
            }
        }

        return found;
    };

    auto scrollParts = [this, &battle, x, y, &inside](int left, int right, int downTop, int downBottom)
    {
        const BattleHud& hud = this->battleHud;

        if (!inside(x, left, right))
        {
            battle.hoverScrollPart = 0;
            battle.pressedScrollPart = 0;
            battle.choiceReady = 0;
            return 0;
        }

        int part = 0;

        if (inside(y, kScrollUpTop, kScrollUpBottom))
        {
            part = kScrollUp;
        }
        else if (inside(y, downTop, downBottom))
        {
            part = kScrollDown;
        }
        else if (inside(y, hud.scrollTrackTop, hud.scrollThumbTop))
        {
            part = kScrollAbove;
        }
        else if (
            static_cast<u32>(x) < static_cast<u32>(right) && inside(y, hud.scrollThumbBottom, hud.scrollTrackBottom)
        )
        {
            part = kScrollBelow;
        }

        if (part == 0)
        {
            battle.hoverScrollPart = 0;
            battle.pressedScrollPart = 0;
            battle.choiceReady = 0;
            return 0;
        }

        battle.choiceReady = 1;
        battle.hoverScrollPart = part;
        return 1;
    };

    auto pickRow = [this, &battle](i32& cursor, int row)
    {
        if (cursor != row + 1)
        {
            this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
        }

        cursor = row + 1;
        battle.hoverScrollPart = 0;
        battle.choiceReady = 1;
        battle.mouseMode = 1;
        return 1;
    };

    auto leaveList = [this, &battle]
    {
        battle.choiceReady = 0;

        if (this->controls.buttons[static_cast<std::size_t>(Button::MouseLeft)].heldFrames >= 1)
        {
            return false;
        }

        battle.pressedScrollPart = 0;
        battle.thumbPressY = 0;
        battle.thumbDragOffset = 0;
        battle.thumbDragged = 0;
        return battle.roleListEntries > BattleState::ListRowsShown;
    };

    switch (battle.result)
    {
        case 0:
            if (battle.enemiesGone >= static_cast<i32>(battle.enemyCount))
            {
                return 0;
            }

            if (panelUnder(false))
            {
                return 1;
            }

            battle.anyStateRole = BattleState::NoPanelRole;
            return 0;

        case BattleState::MenuState:
        {
            if (battle.currentUnit == 0)
            {
                return 0;
            }

            // A choice under the pointer takes its row (SoundEffects::MoveSound when it changes); 0 either way, as in
            // the original.
            auto choose = [this, &battle](i32& row, int found)
            {
                if (row != found + 1)
                {
                    this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
                }

                row = found + 1;
                battle.choiceReady = 1;
                return 0;
            };

            battle.choiceReady = 0;

            if (battle.ghostOrdersOpen == 1)
            {
                const int row = inside(x, kGhostOrdersLeft, kGhostOrdersRight)
                                    ? band(y, kGhostOrdersFirst, BattleState::MenuRowHeight, kGhostOrdersEnd)
                                    : -1;
                return row >= 0 ? choose(battle.ghostOrderRow, row) : 0;
            }

            if (battle.refineOptionsOpen == 1)
            {
                const int row = inside(x, kRefineOptionsLeft, kRefineOptionsRight)
                                    ? band(y, kRefineOptionsFirst, BattleState::MenuRowHeight, kRefineOptionsEnd)
                                    : -1;
                return row >= 0 ? choose(battle.refineOptionRow, row) : 0;
            }

            if (battle.elementsOpen == 1)
            {
                const int cell = inside(y, kElementsHitTop, kElementsHitBottom)
                                     ? band(x, kElementsHitFirst, BattleState::MenuRowHeight, kElementsHitEnd)
                                     : -1;
                return cell >= 0 ? choose(battle.elementRow, cell) : 0;
            }

            const int left = battle.menuX;
            const int top = battle.menuY;

            if (battle.chargingRole == battle.currentUnit)
            {
                const int cell =
                    inside(y, top + kGatherHitTop, top + kGatherHitBottom)
                        ? band(
                              x,
                              left + kGatherHitFirst,
                              BattleState::MenuColumnWidth,
                              left + kGatherHitFirst + BattleState::GatheringCommands * BattleState::MenuColumnWidth
                          )
                        : -1;
                return cell >= 0 ? choose(battle.menuCommand, cell) : 0;
            }

            if (inside(x, left + kMenuHitLeft, left + kMenuHitRight) &&
                inside(y, top + kMenuHitTop, top + kMenuHitBottom))
            {
                const auto index = static_cast<int>(
                    static_cast<u32>(x - left - kMenuHitLeft) / kMenuHitColumn +
                    BattleState::MenuColumns * (static_cast<u32>(y - top - kMenuHitTop) / BattleState::MenuRowHeight)
                );

                if (index < battle.listedCommands + BattleState::MenuFixedCommands)
                {
                    if (battle.commandEnabled[static_cast<std::size_t>(index)] == 0)
                    {
                        return 0;
                    }

                    if (battle.menuCommand != index + 1)
                    {
                        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
                    }

                    battle.menuCommand = std::min(index + 1, battle.listedCommands + BattleState::MenuFixedCommands);
                    battle.mouseMode = 1;
                    battle.choiceReady = 1;
                    return 1;
                }
            }

            battle.anyStateRole = BattleState::NoPanelRole;
            panelUnder(true);
            return 0;
        }

        case BattleState::ListState2:
        {
            battle.hoverPageTab = -1;

            if (inside(y, kTabsHitTop, kTabsHitBottom))
            {
                const int tab = band(x, kTabsHitFirst, BattleState::TabWidth, kSpellTabsEnd);

                if (tab >= 0)
                {
                    battle.hoverPageTab = tab;
                    battle.mouseMode = 1;
                }
            }

            if (inside(x, kListHitLeft, kSpellListRight))
            {
                const int row = band(y, kListHitFirst, BattleState::ListRowHeight, kListHitEnd);

                if (row >= 0 && battle.listScroll + row + 1 <= static_cast<i8>(battle.listEntries))
                {
                    return pickRow(battle.pageListRow, row);
                }
            }

            return scrollParts(kSpellScrollLeft, kSpellScrollRight, kSpellScrollDownTop, kSpellScrollDownBottom);
        }

        case BattleState::TargetState:
            return this->HoverTarget();

        case BattleState::ListState4:
        {
            battle.hoverRoleTab = -1;

            if (inside(y, kTabsHitTop, kTabsHitBottom))
            {
                const int tab = band(x, kTabsHitFirst, BattleState::TabWidth, kItemTabsEnd);

                if (tab >= 0)
                {
                    if (battle.listRole != tab)
                    {
                        battle.hoverRoleTab = tab;
                    }

                    battle.mouseMode = 1;
                }
            }

            if (inside(x, kListHitLeft, kItemListRight))
            {
                const int row = band(y, kListHitFirst, BattleState::ListRowHeight, kListHitEnd);

                if (row >= 0 && battle.roleListScroll + row + 1 <= battle.roleListEntries)
                {
                    return pickRow(battle.roleListRow, row);
                }
            }

            if (!leaveList())
            {
                return 0;
            }

            return scrollParts(kItemScrollLeft, kItemScrollRight, kItemScrollDownTop, kItemScrollDownBottom);
        }

        case BattleState::WaitState5:
        case BattleState::WaitStateA:
        {
            if (!inside(x, kEscortHitLeft, kEscortHitRight))
            {
                battle.choiceReady = 0;
                return 0;
            }

            const int row = band(y, kEscortHitFirst, BattleState::SpecialRowHeight, kEscortHitEnd);

            if (row < 0)
            {
                battle.choiceReady = 0;
                return 0;
            }

            if (battle.guardCursor != row + 1)
            {
                this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
            }

            battle.guardCursor = row + 1;
            battle.choiceReady = 1;
            battle.mouseMode = 1;
            return 1;
        }

        case BattleState::SkillListState:
        {
            if (!inside(x, kListHitLeft, kSpecialHitRight))
            {
                battle.choiceReady = 0;
                return 0;
            }

            const int row = band(y, kSpecialHitFirst, BattleState::ListBarHeight, kSpecialHitEnd);

            if (row < 0 || row + 1 > static_cast<i8>(battle.specialCount))
            {
                battle.choiceReady = 0;
                return 0;
            }

            if (battle.specialRow != row + 1)
            {
                this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
            }

            battle.specialRow = row + 1;
            battle.choiceReady = 1;
            battle.mouseMode = 1;
            return 1;
        }

        case BattleState::TurnState9:
            return this->HoverGhostTarget();

        case BattleState::ListState1B:
        case BattleState::WaitState29:
        case BattleState::WaitState50:
        {
            if (inside(x, kListHitLeft, kThrowListRight))
            {
                const int row = band(y, kListHitFirst, BattleState::ListRowHeight, kListHitEnd);

                if (row >= 0 && battle.roleListScroll + row + 1 <= battle.roleListEntries)
                {
                    return pickRow(battle.roleListRow, row);
                }
            }

            if (!leaveList())
            {
                return 0;
            }

            return scrollParts(kSpellScrollLeft, kSpellScrollRight, kItemScrollDownTop, kThrowScrollDownBottom);
        }

        case BattleState::WaitState1E:
            return this->HoverRefineCell();

        default:
            return 0;
    }
}

// The 煉符 grid of MouseHover (inline in the original): the column whose right edge is the first past the pointer
// (from kRefineHitLeft), then the row; a column without a row under the pointer passes to the next. The cell is
// 5 * column + row + 1, at most 10.
int Game::HoverRefineCell()
{
    constexpr int kRefineHitLeft = 0xEA;
    constexpr int kRefineHitFirst = 0x15A;
    constexpr int kRefineHitEnd = 0x23A;
    constexpr int kRefineRowFirst = 0xBA;
    constexpr int kRefineRowEnd = 0x11E;

    BattleState& battle = this->battleState;
    const int x = this->state.pointerX;
    const int y = this->state.pointerY;
    int column = 0;

    for (int right = kRefineHitFirst;; right += BattleState::RefineColumnWidth, ++column)
    {
        if (right >= kRefineHitEnd)
        {
            battle.choiceReady = 0;
            battle.anyStateRole = BattleState::NoPanelRole;
            return 0;
        }

        if (static_cast<u32>(x) <= static_cast<u32>(kRefineHitLeft) || static_cast<u32>(x) >= static_cast<u32>(right))
        {
            continue;
        }

        int row = 0;
        int bottom = kRefineRowFirst;

        while (static_cast<u32>(y) <= static_cast<u32>(bottom - BattleState::ListRowHeight) ||
               static_cast<u32>(y) >= static_cast<u32>(bottom))
        {
            bottom += BattleState::ListRowHeight;
            ++row;

            if (bottom >= kRefineRowEnd)
            {
                row = -1;
                break;
            }
        }

        if (row < 0)
        {
            continue;
        }

        const int cell = BattleState::RefineRows * column + row + 1;

        if (battle.roleListRow != cell)
        {
            this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
        }

        battle.roleListRow = std::min(cell, BattleState::MenuStepMost);
        battle.mouseMode = 1;
        battle.choiceReady = 1;
        return 1;
    }
}

// The aim of MouseHover in battle state 3 (inline in the original; none with a whole side, unk577A50 or calledCount).
// With an order on the party: the party members from the last whose idle picture is under the pointer (sampled every
// pixel of an 8 x 8 square; the current role only for menu commands 2 and 3, its other samples still taken), or
// whose portrait is (PortraitX by place). Otherwise the standing enemies from the last whose picture is under it
// (every second pixel; 煉妖 and 誘餌 clear turnPointer over an enemy that is not a small machine). Each sample off
// the picture clears choiceReady; the unit aimed at is marked.
int Game::HoverTarget()
{
    constexpr int kRoleHitStep = 1;         // every pixel of the square over a role
    constexpr int kPortraitRowTop = 0x180;  // swd3e: HoverTarget, the portraits of the party
    constexpr int kPortraitHitMargin = 0xA;
    constexpr int kPortraitHitRight = 0x96;

    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;
    const int x = this->state.pointerX;
    const int y = this->state.pointerY;

    if (battle.unk577284 == 1 || battle.unk577A50 == 1 || battle.calledCount != 0)
    {
        return 0;
    }

    // Samples the picture of `unit` under the pointer by `step` over kHitSquare (inline in the original): `onHit` for
    // each sample on it (true stops: the unit is taken), choiceReady cleared for each one off it. A missing picture is
    // read through a null pointer in the original: every sample is off it here.
    auto sample =
        [&battle, x, y](BattleUnit& unit, const UnitRect& rect, const Picture* picture, int step, auto&& onHit)
    {
        for (int down = 0; down < kHitSquare; down += step)
        {
            for (int across = 0; across < kHitSquare; across += step)
            {
                bool hit = false;

                if (picture != nullptr && !picture->data.empty())
                {
                    const int pointX = unit.Mirrored() == 1 ? picture->width + 2 * rect.x - x - across : across + x;
                    hit = PictureHitTest(*picture, pointX, down + y, rect.x, rect.y) != 0;
                }

                if (!hit)
                {
                    battle.choiceReady = 0;
                }
                else if (onHit())
                {
                    return true;
                }
            }
        }

        return false;
    };

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);

    if (battle.pendingOrders[unit].atParty == 0)
    {
        for (u32 index = 0; index < battle.enemyCount; ++index)
        {
            this->battleEnemies[index].SetOutline(0);
        }

        for (i32 index = static_cast<i32>(battle.enemyCount) - 1; index >= 0; --index)
        {
            BattleEnemy& enemy = this->battleEnemies[static_cast<std::size_t>(index)];

            if (enemy.IsDefeated())
            {
                continue;
            }

            UnitRect rect;
            enemy.GetShadowRect(services, rect);
            const Picture* picture = enemy.StepIdleAction(services);

            // A missing picture is read through a null pointer in the original (deviations.md).
            if (picture == nullptr || picture->data.empty())
            {
                continue;
            }

            battle.turnPointer = 1;
            // The rebuild (deviations.md): with [game] free_creatures every enemy may be aimed at to be taken.
            const bool takeable = this->config.freeCreatures || enemy.IsAbsorbable();

            auto aim = [&battle, &enemy, index, takeable]
            {
                battle.aimTarget = index + 1;
                battle.hoverUnit = index;
                enemy.SetOutline(1);

                if ((battle.menuCommand == BattleState::RefineMenuCommand ||
                     battle.menuCommand == BattleState::WaitState50) &&
                    !takeable)
                {
                    battle.turnPointer = 0;
                }

                battle.choiceReady = 1;
                battle.mouseMode = 1;
                return true;
            };

            if (sample(enemy, rect, picture, kEnemyHitStep, aim))
            {
                return 1;
            }
        }

        return 0;
    }

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        this->battleRoles[index].SetOutline(0);
    }

    // An enemy aimed at before (hoverUnit up to 19) writes past the role table in the original (deviations.md).
    if (static_cast<u32>(battle.hoverUnit) < this->battleRoles.size())
    {
        this->battleRoles[static_cast<std::size_t>(battle.hoverUnit)].SetOutline(0);
    }

    auto& portraits = this->battleHud.portraitHighlight;

    for (i32 role = static_cast<i32>(battle.roleCount) - 1; role >= 0; --role)
    {
        BattleRole& checked = this->battleRoles[static_cast<std::size_t>(role)];

        if (checked.PartyMember() == 0)
        {
            continue;
        }

        auto aim = [&battle, &checked, &portraits, role]
        {
            if (battle.currentUnit - BattleState::FirstRoleUnit == role &&
                battle.menuCommand != BattleState::SpellCommand && battle.menuCommand != BattleState::ItemCommand)
            {
                return false;
            }

            battle.aimTarget = role + 1;
            battle.hoverUnit = role;
            checked.SetOutline(1);
            battle.choiceReady = 1;
            battle.mouseMode = 1;
            std::fill_n(portraits.begin(), Party::Roles, u8{0});
            return true;
        };

        UnitRect rect;
        checked.GetShadowRect(services, rect);
        const Picture* picture = checked.StepIdleAction(services);

        if (sample(checked, rect, picture, kRoleHitStep, aim))
        {
            return 1;
        }
    }

    // An enemy or a guest aimed at clears a byte past the four portraits (hitFading) in the original (deviations.md).
    if (static_cast<u32>(battle.hoverUnit) < portraits.size())
    {
        portraits[static_cast<std::size_t>(battle.hoverUnit)] = 0;
    }

    // The pointer is compared unsigned (jb/ja in the original).
    if (static_cast<u32>(y) < static_cast<u32>(kPortraitRowTop) ||
        static_cast<u32>(y) > static_cast<u32>(Display::Height))
    {
        battle.choiceReady = 0;
        return 0;
    }

    for (u32 place = 0; place < battle.roleCount; ++place)
    {
        // Only the party roles set up at the battle start (the first places, at most four) are party members.
        if (this->battleRoles[place].PartyMember() == 0)
        {
            continue;
        }

        const int left = BattleState::PortraitX[place];

        if (static_cast<u32>(x) < static_cast<u32>(left - kPortraitHitMargin) ||
            static_cast<u32>(x) > static_cast<u32>(left + kPortraitHitRight))
        {
            continue;
        }

        battle.aimTarget = static_cast<i32>(place) + 1;
        battle.hoverUnit = battle.partyRoles[place];
        portraits[static_cast<std::size_t>(battle.hoverUnit)] = 1;
        battle.choiceReady = 1;
        battle.mouseMode = 1;
        return 1;
    }

    battle.choiceReady = 0;
    return 0;
}

// The aim of MouseHover in battle state 9 (swd3e, inline in the original): the ghost's target, as HoverTarget over
// the standing enemies, kept as aiTarget too.
int Game::HoverGhostTarget()
{
    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;
    const int x = this->state.pointerX;
    const int y = this->state.pointerY;

    for (u32 index = 0; index < battle.enemyCount; ++index)
    {
        this->battleEnemies[index].SetOutline(0);
    }

    for (i32 index = static_cast<i32>(battle.enemyCount) - 1; index >= 0; --index)
    {
        BattleEnemy& enemy = this->battleEnemies[static_cast<std::size_t>(index)];

        if (enemy.IsDefeated())
        {
            continue;
        }

        UnitRect rect;
        enemy.GetShadowRect(services, rect);
        const Picture* picture = enemy.StepIdleAction(services);

        // A missing picture is read through a null pointer in the original (deviations.md).
        if (picture == nullptr || picture->data.empty())
        {
            continue;
        }

        for (int down = 0; down < kHitSquare; down += kEnemyHitStep)
        {
            for (int across = 0; across < kHitSquare; across += kEnemyHitStep)
            {
                const int pointX = enemy.Mirrored() == 1 ? picture->width + 2 * rect.x - x - across : across + x;

                if (PictureHitTest(*picture, pointX, down + y, rect.x, rect.y) == 0)
                {
                    battle.choiceReady = 0;
                    continue;
                }

                battle.aimTarget = index + 1;
                battle.aiTarget = index + 1;
                battle.hoverUnit = index;
                enemy.SetOutline(1);
                battle.choiceReady = 1;
                battle.mouseMode = 1;
                return 1;
            }
        }
    }

    return 0;
}

// A key that repeats (inline in the original): the first frame held, then every third frame from the fifteenth.
bool Game::KeyRepeats(const ButtonState& button)
{
    return button.heldFrames == 1 || (button.heldFrames >= kRepeatDelay && button.heldFrames % kRepeatStep == 1);
}

// swd3e.exe 0x0046B3D0: the keys of the battle. In the menu (battle state 0 or 1 with a current unit, no talk window,
// no open choice, not the role that took 蓄勁) the digit keys 1..9 and the keypad (7 8 9 / 4 5 6 / 1 2 3, as the grid)
// take that command when enabled (5 guards at once), and G retreats (無法撤退!! when the role is marked or the party
// cannot; not while aiming). Then: right Shift moves the panel to the previous role, A starts the auto battle (once
// the start pose is over); the right mouse button and right Ctrl press Escape; the left button takes the role under
// the pointer or the scroll part under it and presses Space; Enter presses Space; Space confirms (every sixth frame
// when held). The arrow keys move the menu, the panel and the talk choice, Page Up and Page Down scroll the lists,
// Escape cancels.
void Game::BattleKeys()
{
    constexpr i32 kConfirmRepeatStep = 6;
    // swd3e: the keypad keys of commands 1..9 (7 8 9 / 4 5 6 / 1 2 3 as the menu grid)
    static constexpr std::array<int, 9> kCommandKeys = {0x47, 0x48, 0x49, 0x4B, 0x4C, 0x4D, 0x4F, 0x50, 0x51};
    constexpr i32 kUnk577088Bit30 = 0x40000000;  // with bit 31: the confirm key sets bit 0
    constexpr int kDigitKey1 = 2;                // the scan code of 1
    constexpr i32 kSpaceMark = 1;
    constexpr u32 kRefusedPause = 0x14;
    constexpr u32 kRetreatPause = 0x32;
    constexpr i16 kRetreatMessageFrames = 5;
    static constexpr std::u8string_view kNoRetreatText = u8"無法撤退!!";  // 0x004BF540
    constexpr i32 kThumbPart = 5;
    constexpr i32 kConfirmIdle = 0x12C;
    constexpr i32 kChoiceSignBit = 0x8000;

    BattleState& battle = this->battleState;
    Controls& controls = this->controls;
    battle.pressedScrollPart = 0;

    i32 unit = battle.currentUnit;

    if (battle.result <= BattleState::MenuState && battle.currentUnit != 0 && this->scene.talkWindows == nullptr &&
        battle.ghostOrdersOpen == 0 && battle.refineOptionsOpen == 0 && battle.elementsOpen == 0 &&
        battle.chargingRole != battle.currentUnit)
    {
        for (std::size_t at = 0; at < kCommandKeys.size(); ++at)
        {
            const auto command = static_cast<i32>(at) + 1;

            if (this->input.IsKeyDown(kDigitKey1 + static_cast<int>(at)) == 0 &&
                this->input.IsKeyDown(kCommandKeys[at]) == 0)
            {
                continue;
            }

            // The rebuild (deviations.md): with the active time battle the role on the panel may not have its menu
            // opened yet (the confirm key opens it): its commands are listed and the menu placed where it opens, as
            // the opening does, before a key takes a command (guard reads the list of the menu shown otherwise).
            if (battle.activeTime && battle.result == 0)
            {
                this->BuildCommandMenu();
                battle.menuX = BattleState::MenuHomeX;
                battle.menuY = BattleState::MenuHomeY;
            }

            if (command == BattleState::GuardCommand)
            {
                if (battle.menuCommand != BattleState::GuardCommand)
                {
                    if (battle.result == 0)
                    {
                        battle.result = BattleState::MenuState;
                    }

                    battle.menuGrow = BattleState::MenuOpened;
                    battle.choiceReady = 1;
                    battle.mouseMode = 0;
                    battle.menuCommand = BattleState::GuardCommand;
                    this->ConfirmKey();
                }

                battle.result = 0;
                battle.choiceReady = 0;
                battle.menuCommand = 1;
                return;
            }

            if (battle.result == 0)
            {
                battle.result = BattleState::MenuState;
            }

            this->BuildCommandMenu();

            if (battle.commandEnabled[at] == 1)
            {
                battle.menuGrow = BattleState::MenuOpened;
                battle.choiceReady = 1;
                battle.mouseMode = 0;
                battle.menuCommand = command;
                this->ConfirmKey();
            }

            return;
        }

        if (controls.At(Button::KeyG).press != 0 && Game::KeyRepeats(controls.At(Button::KeyG)))
        {
            if (battle.retreat != 0 || battle.hitsAllRoles == 1 || battle.roleActing == 1 ||
                battle.result == BattleState::TalkOrder || battle.result == BattleState::EndVictory ||
                battle.result == BattleState::TargetState || this->scene.talkWindows != nullptr)
            {
                return;
            }

            BattleRole& role =
                this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];

            if (role.IsHeld() == 1 || (static_cast<i32>(battle.enemyCount) - battle.enemiesGone == 1 &&
                                       battle.lastFelled != BattleState::NoTalkRole))
            {
                return;
            }

            if (!role.MayFlee() || (battle.panelFlags & BattleState::NoRetreat) != 0)
            {
                SleepMilliseconds(kRefusedPause);
                this->battleMessages.Add(
                    BattleState::NoticeX,
                    BattleState::NoticeY,
                    kRetreatMessageFrames,
                    kNoRetreatText,
                    BattleState::RefusalMessageFlags
                );
                this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
                return;
            }

            SleepMilliseconds(kRetreatPause);
            battle.unk57725C = 1;
            battle.turnUnit = battle.currentUnit;
            battle.result = 0;
            battle.sweptUnits = 0;
            battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
            unit = 0;
            battle.retreat |= BattleState::RetreatMark;
            battle.currentUnit = 0;
            battle.choiceReady = 0;
            battle.battleBusy = 1;
            battle.turnPending = 1;
            battle.listPanelFrames = 0;
            battle.menuGrow = 0;
            battle.listRows = BattleState::OpenListRows;
        }
    }

    const ButtonState& space = controls.At(Button::Space);

    if (battle.timingBarShown == 1 && space.heldFrames == 1 && space.press != 0)
    {
        battle.timingPress |= kSpaceMark;
    }

    const ButtonState& rightControl = controls.At(Button::RightControl);

    if (rightControl.press != 0 && rightControl.heldFrames >= 1)
    {
        controls.At(Button::Escape).press = 1;
        controls.At(Button::Escape).heldFrames = rightControl.heldFrames;
    }

    auto panelTaken = [this, &battle]
    {
        if (battle.result == BattleState::MenuState)
        {
            this->ConfirmKey();
        }

        battle.anyStateRole = BattleState::NoPanelRole;
    };

    if (controls.At(Button::RightShift).press != 0 && Game::KeyRepeats(controls.At(Button::RightShift)))
    {
        if (battle.result > BattleState::MenuState)
        {
            return;
        }

        battle.anyStateRole = 0;
        battle.menuCommand = 1;
        this->SelectPreviousRole();
        panelTaken();
        return;
    }

    if (controls.At(Button::KeyA).press != 0 && Game::KeyRepeats(controls.At(Button::KeyA)))
    {
        // The rebuild (deviations.md): with the active time battle A starts the auto battle as in swd32, with or
        // without a role on the panel (battle state 0 or 1, a party role in the battle).
        const bool menuShown = battle.activeTime ? battle.result <= BattleState::MenuState && battle.roleCount != 0
                                                 : battle.result == BattleState::MenuState;

        if (menuShown && this->scene.talkWindows == nullptr && (battle.startPoseRole & BattleState::StartPoseDone) != 0)
        {
            // The rebuild's auto combo (deviations.md): the first aimed attack with 連擊, else 群攻 (the whole
            // side), when it can.
            const i32 command = this->AutoAttackCommand(unit);

            if (command == BattleState::GroupAttackCommand)
            {
                battle.unk577284 = 1;
            }

            battle.mouseMode = 0;
            battle.autoBattle = 1;
            battle.turnCommand = command;
            battle.turnTaken[static_cast<std::size_t>(unit)] = command;
            battle.choiceReady = 1;
            battle.menuCommand = command;
            battle.result = BattleState::TargetState;
            return;
        }
    }

    const ButtonState& mouseRight = controls.At(Button::MouseRight);

    if (mouseRight.press != 0 && mouseRight.heldFrames >= 1)
    {
        battle.promptFrames = 0;
        battle.mouseMode = 1;
        controls.At(Button::Escape).press = 1;
        controls.At(Button::Escape).heldFrames = mouseRight.heldFrames;
    }

    ButtonState& mouseLeft = controls.At(Button::MouseLeft);

    if (mouseLeft.press != 0 && Game::KeyRepeats(mouseLeft))
    {
        battle.mouseMode = 1;

        if (battle.anyStateRole != BattleState::NoPanelRole)
        {
            this->SelectRoleUnit(static_cast<i16>(battle.anyStateRole));
            panelTaken();
            return;
        }

        battle.promptFrames = 0;

        if (battle.hoverScrollPart == kScrollUp)
        {
            battle.pressedScrollPart = kScrollUp;
            this->MenuUp();
        }

        if (battle.hoverScrollPart == kScrollDown)
        {
            battle.pressedScrollPart = kScrollDown;
            this->MenuDown();
        }

        if (battle.hoverScrollPart == kScrollAbove)
        {
            battle.pressedScrollPart = kScrollAbove;
            this->ScrollListBack();
        }

        if (battle.hoverScrollPart == kScrollBelow)
        {
            battle.pressedScrollPart = kScrollBelow;
            this->ScrollListForward();
        }

        const i32 held = mouseLeft.heldFrames;
        const auto pointerY = static_cast<u32>(this->state.pointerY);

        if (pointerY > static_cast<u32>(this->battleHud.scrollThumbTop) &&
            pointerY < static_cast<u32>(this->battleHud.scrollThumbBottom) && held == 1)
        {
            battle.thumbPressY = this->state.pointerY;
            battle.thumbDragOffset = 0;
        }

        if (battle.thumbDragged == 1 && held >= 1)
        {
            battle.pressedScrollPart = kThumbPart;
        }

        controls.At(Button::Space).press = 1;
        controls.At(Button::Space).heldFrames = held;
        battle.mouseMode = 1;
    }

    const ButtonState& enter = controls.At(Button::Enter);
    bool confirm = true;

    if (enter.press != 0 && enter.heldFrames % kRepeatStep == 1)
    {
        controls.At(Button::Space).press = 1;
        controls.At(Button::Space).heldFrames = enter.heldFrames;
    }
    else if (controls.At(Button::Space).press == 0)
    {
        confirm = false;
    }

    const i32 spaceHeld = controls.At(Button::Space).heldFrames;

    if (confirm && (spaceHeld == 1 || (spaceHeld >= kRepeatDelay && spaceHeld % kConfirmRepeatStep == 1)))
    {
        if (battle.timerAttack < 0)
        {
            battle.timerAttack |= 1;
        }

        if ((battle.timerAttack & kUnk577088Bit30) != 0)
        {
            battle.timerAttack |= 1;
        }

        if (battle.hitsAllRoles == 1)
        {
            const auto hit =
                static_cast<std::size_t>(this->battleEnemies[static_cast<std::size_t>(battle.actingUnit)].Aim());
            this->battleRoles[hit].CancelHitNumber(this->battleServices);
        }

        if ((battle.mouseMode == 1 && battle.hoverRegion != nullptr) ||
            (battle.mouseMode != 1 && !this->state.clickRegions.regions.empty()))
        {
            this->state.clickRegions.Free();
        }

        if (mouseLeft.press == 0)
        {
            if (battle.menuCommand == BattleState::RefineMenuCommand || battle.menuCommand == BattleState::WaitState50)
            {
                if (battle.mouseMode == 0)
                {
                    battle.choiceReady = 1;
                    battle.promptFrames = kConfirmIdle;
                }
                else
                {
                    battle.mouseMode = 0;
                }
            }
            else
            {
                battle.choiceReady = 1;
                battle.mouseMode = 0;
            }

            battle.hoverScrollPart = 0;
        }

        battle.panelFlags &= ~BattleState::ResistancePanel;
        this->ConfirmKey();
    }

    if (controls.At(Button::Up).press != 0 && Game::KeyRepeats(controls.At(Button::Up)) &&
        this->scene.talkWindows == nullptr)
    {
        this->MenuUp();
        this->SelectPreviousRole();
        battle.pressedScrollPart = kScrollUp;
    }

    if (controls.At(Button::Down).press != 0 && Game::KeyRepeats(controls.At(Button::Down)) &&
        this->scene.talkWindows == nullptr)
    {
        this->MenuDown();
        this->SelectNextRole();
        battle.pressedScrollPart = kScrollDown;
    }

    if (controls.At(Button::Left).press != 0 && Game::KeyRepeats(controls.At(Button::Left)))
    {
        ClickRegions& regions = this->state.clickRegions;

        if (!regions.regions.empty())
        {
            --this->talk.choice;

            if ((this->talk.choice & kChoiceSignBit) != 0)
            {
                this->talk.choice = regions.Count() - 1;
            }
        }

        if (this->scene.talkWindows == nullptr)
        {
            if (battle.result == BattleState::TargetState)
            {
                this->MenuUp();
            }

            this->SelectNextRole();
            this->MenuLeft();
        }
    }

    if (controls.At(Button::Right).press != 0 && Game::KeyRepeats(controls.At(Button::Right)))
    {
        ClickRegions& regions = this->state.clickRegions;

        if (!regions.regions.empty())
        {
            ++this->talk.choice;

            // An unsigned compare (0x0046BEEC).
            if (static_cast<u32>(this->talk.choice) > static_cast<u32>(regions.Count() - 1))
            {
                this->talk.choice = 0;
            }
        }

        if (this->scene.talkWindows == nullptr)
        {
            if (battle.result == BattleState::TargetState)
            {
                this->MenuDown();
            }

            this->MenuRight();
            this->SelectPreviousRole();
        }
    }

    if (controls.At(Button::PageUp).press != 0 && controls.At(Button::PageUp).heldFrames % kRepeatStep == 1)
    {
        this->ScrollListBack();
    }

    if (controls.At(Button::PageDown).press != 0 && controls.At(Button::PageDown).heldFrames % kRepeatStep == 1)
    {
        this->ScrollListForward();
    }

    if (controls.At(Button::Escape).press != 0 && Game::KeyRepeats(controls.At(Button::Escape)))
    {
        this->MenuCancel();
        battle.autoBoxStep = 0;
        battle.autoBoxX = 0;
    }
}

}  // namespace swd3e
