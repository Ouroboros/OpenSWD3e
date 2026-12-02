#include <algorithm>
#include <array>

#include "battle/smooth/smooth_turn.h"
#include "core/fault.h"
#include "game/game.h"

namespace swd3e
{

namespace
{

constexpr i32 kMenuSlideStart = 0x50;  // BattleState::menuSlide when a list of state 0x29 or 0x50 scrolls (swd3e)

constexpr i32 kListPage = 7;  // a back key scrolls a list up by this

// The panel units of SelectPreviousRole and SelectNextRole keep the numbering of PanelUnits (8..11, 0x0046F38F),
// below FirstRoleUnit: the current unit (a role unit) is never among them, so the role keys never move the panel.
constexpr i32 kFirstPanelUnit = 8;

constexpr i32 kLastPanelUnit = 0xB;

constexpr i32 kMenuStep = 5;

constexpr i32 kElements = 5;  // the elements of 改變

constexpr u16 kGhostListed = 2;  // 煉妖 and 符鬼 only: the menu keeps 符鬼

constexpr i32 kLastMenuCommand = 9;  // swd3e: the last command of the grid (the up key from below 0, the down key)

constexpr int kTargetTagX = 0xC;

constexpr int kTargetTagY = 0xE;

// The name of listed command `kind` (0x004BF01C by kind): the accessory names, then the five commands (0x2A..0x2E);
// kinds past the table read the menu variables after it as pointers in the original (deviations.md): no name here.
std::u8string_view CommandKindName(u16 kind)
{
    const auto at = static_cast<std::size_t>(kind - BattleState::FirstAccessoryCommand);

    if (at < BattleState::AccessoryCommandNames.size())
    {
        return BattleState::AccessoryCommandNames[at];
    }

    const std::size_t fixed = at - BattleState::AccessoryCommandNames.size();
    return fixed < BattleState::FixedCommandNames.size() ? BattleState::FixedCommandNames[fixed] : std::u8string_view{};
}

}  // namespace

// swd3e.exe 0x0046E630: the back key in a list (SoundEffects::MoveSound): battle state 2 scrolls listScroll up by
// kListPage, states 4, 0x1B, 0x29 and 0x50 roleListScroll (state 4 also keeps roleListRow and the scroll for role
// listRole, 0x29 and 0x50 slide in again from menuSlide 0x50); each first only marks its list (pageListRow,
// roleListRow) unless pressedScrollPart.
void Game::ScrollListBack()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;

    auto scroll = [](i32& top)
    {
        top -= kListPage;

        if (top < 0)
        {
            top = 0;
        }
    };

    if (battle.result == BattleState::ListState2)
    {
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);

        if (battle.pressedScrollPart == 0 && battle.pageListRow != 1)
        {
            battle.pageListRow = 1;
            return;
        }

        scroll(battle.listScroll);
        battle.choiceReady = 1;
        return;
    }

    if (battle.result != BattleState::ListState4)
    {
        if (battle.result != BattleState::ListState1B)
        {
            // swd3e: the lists of states 0x29 and 0x50 slide in again.
            if (battle.result != BattleState::WaitState29 && battle.result != BattleState::WaitState50)
            {
                return;
            }

            this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
            battle.menuSlide = kMenuSlideStart;

            if (battle.pressedScrollPart == 0 && battle.roleListRow != 1)
            {
                battle.roleListRow = 1;
                return;
            }

            scroll(battle.roleListScroll);
            battle.choiceReady = 1;
            return;
        }

        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);

        if (battle.pressedScrollPart == 0 && battle.roleListRow != 1)
        {
            battle.roleListRow = 1;
            return;
        }

        scroll(battle.roleListScroll);
        battle.choiceReady = 1;
        return;
    }

    this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);

    if (battle.pressedScrollPart == 0 && battle.roleListRow != 1)
    {
        battle.roleListRow = 1;
        return;
    }

    scroll(battle.roleListScroll);
    battle.choiceReady = 1;
    const auto role = static_cast<std::size_t>(battle.listRole);
    battle.roleListRows[role] = battle.roleListRow;
    battle.roleListScrolls[role] = battle.roleListScroll;
}

// swd3e.exe 0x0046E820: the forward key in a list (SoundEffects::MoveSound): battle state 2 scrolls listScroll down by
// kListPage within listEntries entries (nothing below a page), states 4, 0x1B, 0x29 and 0x50 roleListScroll within
// roleListEntries (0x29 and 0x50 sliding in again from menuSlide 0x50, otherwise as 0x1B); each
// first only marks the last row of its page (pageListRow, roleListRow, at most the entries) unless pressedScrollPart. A
// list shorter than a page goes back to 0 with the mark on its end. State 4, and the first mark of state 0x1B (the
// original shares that code), keep the mark and the scroll for role listRole.
void Game::ScrollListForward()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;

    auto keepForRole = [&battle](i32 mark)
    {
        const auto role = static_cast<std::size_t>(battle.listRole);
        battle.choiceReady = 1;
        battle.roleListRows[role] = mark;
        battle.roleListScrolls[role] = battle.roleListScroll;
    };

    auto markPageEnd = [&battle, &keepForRole]
    {
        battle.roleListRow = std::min<i32>(kListPage, battle.roleListEntries);
        keepForRole(battle.roleListRow);
    };

    if (battle.result == BattleState::ListState2)
    {
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);

        if (static_cast<i8>(battle.listEntries) < kListPage)
        {
            return;
        }

        if (battle.pressedScrollPart == 0 && battle.pageListRow != kListPage)
        {
            battle.pageListRow = kListPage;
            return;
        }

        battle.listScroll += kListPage;

        if (battle.listScroll + kListPage > static_cast<i8>(battle.listEntries))
        {
            battle.listScroll = static_cast<i8>(battle.listEntries) - kListPage;
        }

        if (battle.listScroll < 0)
        {
            battle.listScroll = 0;
            battle.pageListRow = static_cast<i8>(battle.listEntries);
        }

        battle.choiceReady = 1;
        return;
    }

    const bool slides = battle.result == BattleState::WaitState29 || battle.result == BattleState::WaitState50;

    if (battle.result != BattleState::ListState4 && battle.result != BattleState::ListState1B && !slides)
    {
        return;
    }

    this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);

    // swd3e: the lists of states 0x29 and 0x50 slide in again, as state 0x1B otherwise.
    if (slides)
    {
        battle.menuSlide = kMenuSlideStart;
    }

    if (battle.pressedScrollPart == 0 && battle.roleListRow != kListPage)
    {
        markPageEnd();
        return;
    }

    battle.roleListScroll += kListPage;

    if (battle.roleListScroll + kListPage > battle.roleListEntries)
    {
        battle.roleListScroll = battle.roleListEntries - kListPage;
    }

    if (battle.roleListScroll < 0)
    {
        battle.roleListScroll = 0;
        battle.roleListRow = battle.roleListEntries;
    }

    if (battle.result == BattleState::ListState1B || slides)
    {
        battle.choiceReady = 1;
        return;
    }

    keepForRole(battle.roleListRow);
}

// swd3e.exe 0x0046F530: whether role unit `unit` can take the current panel: it is in roleOrder (among the roleCount
// first) and not held
bool Game::CanSelectRole(int unit)
{
    BattleState& battle = this->battleState;

    for (u32 at = 0; at < battle.roleCount; ++at)
    {
        if (battle.roleOrder[at] == unit)
        {
            return this->battleRoles[static_cast<std::size_t>(unit - BattleState::FirstRoleUnit)].IsHeld() == 0;
        }
    }

    return false;
}

// The panel units the role keys step through: the original's PanelUnits (8..11, never a role unit in swd3e, so the
// keys never move the panel); the rebuild's active time battle (deviations.md) takes the role units they stand for
// in swd32 (FirstRoleUnit on), so that the keys go between the roles queued for the panel.
std::array<i32, 4> Game::PanelUnitsInUse() const
{
    std::array<i32, 4> units = BattleState::PanelUnits;

    if (this->battleState.activeTime)
    {
        for (i32& unit : units)
        {
            unit += BattleState::FirstRoleUnit - kFirstPanelUnit;
        }
    }

    return units;
}

// The place of `unit` in PanelUnits for 0x00464DD0 and 0x00464E40 (inline in the original; past the end when absent).
std::size_t Game::PanelPlace(int unit) const
{
    const std::array<i32, 4> units = this->PanelUnitsInUse();
    std::size_t place = 0;

    while (place < units.size() && units[place] != unit)
    {
        ++place;
    }

    return place;
}

// swd3e.exe 0x00472C90: the first role unit from `unit` on in PanelUnits (wrapping, four tries) that can take the
// panel; 0 when none can
int Game::NextSelectableRole(int unit)
{
    // The callers pass panel units (8..11): `unit` is always in PanelUnits.
    const std::array<i32, 4> units = this->PanelUnitsInUse();
    std::size_t place = this->PanelPlace(unit);
    int candidate = units[place];

    if (this->CanSelectRole(candidate))
    {
        return candidate;
    }

    ++place;

    for (int tries = 1; tries < static_cast<int>(units.size()); ++tries)
    {
        if (place == units.size())
        {
            place = 0;
        }

        candidate = units[place];
        ++place;

        if (this->CanSelectRole(candidate))
        {
            return candidate;
        }
    }

    return 0;
}

// swd3e.exe 0x00472D00: the first role unit from `unit` back in PanelUnits (wrapping, four tries) that can take the
// panel; 0 when none can
int Game::PreviousSelectableRole(int unit)
{
    // The callers pass panel units (8..11): `unit` is always in PanelUnits.
    const std::array<i32, 4> units = this->PanelUnitsInUse();
    auto place = static_cast<int>(this->PanelPlace(unit));

    for (int tries = 0; tries < static_cast<int>(units.size()); ++tries)
    {
        const int candidate = units[static_cast<std::size_t>(place)];

        if (--place < 0)
        {
            place = static_cast<int>(units.size()) - 1;
        }

        if (this->CanSelectRole(candidate))
        {
            return candidate;
        }
    }

    return 0;
}

// swd3e.exe 0x0046F480: role unit `unit` takes the current panel (in battle state 0, or with anyStateRole set): when it
// is among the first roleCount - 1 of roleOrder and not held, it trades places with the current unit; the inputs of
// the panel (commandNames, listedCommands) are cleared either way.
void Game::SelectRoleUnit(int unit)
{
    BattleState& battle = this->battleState;

    if (battle.result != 0 && battle.anyStateRole == BattleState::NoPanelRole)
    {
        return;
    }

    if (battle.roleCount != 1)
    {
        for (u32 at = 0; at < battle.roleCount - 1; ++at)
        {
            const i32 listed = battle.roleOrder[at];

            if (listed != 0 && listed == unit &&
                this->battleRoles[static_cast<std::size_t>(listed - BattleState::FirstRoleUnit)].IsHeld() != 1)
            {
                battle.roleOrder[at] = battle.currentUnit;
                battle.currentUnit = listed;
                break;
            }
        }
    }

    battle.commandNames = {};
    battle.listedCommands = 0;
}

// swd3e.exe 0x0046F380: the panel goes from the current role unit (8..11) to the one numbered before it (11 before 8)
// or, past it, the next in PanelUnits that can take the panel
void Game::SelectPreviousRole()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;
    const i32 unit = battle.currentUnit;
    // The rebuild's active time battle (deviations.md) shifts the panel units onto the role units.
    const i32 shift = battle.activeTime ? BattleState::FirstRoleUnit - kFirstPanelUnit : 0;
    const i32 first = kFirstPanelUnit + shift;
    const i32 last = kLastPanelUnit + shift;

    if (unit < first || unit > last)
    {
        return;
    }

    this->SelectRoleUnit(this->NextSelectableRole(unit == first ? last : unit - 1));
}

// swd3e.exe 0x0046F400: the panel goes from the current role unit (8..11) to the one numbered after it (8 after 11)
// or, before it, the previous in PanelUnits that can take the panel
void Game::SelectNextRole()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;
    const i32 unit = battle.currentUnit;
    // The rebuild's active time battle (deviations.md) shifts the panel units onto the role units.
    const i32 shift = battle.activeTime ? BattleState::FirstRoleUnit - kFirstPanelUnit : 0;
    const i32 first = kFirstPanelUnit + shift;
    const i32 last = kLastPanelUnit + shift;

    if (unit < first || unit > last)
    {
        return;
    }

    this->SelectRoleUnit(this->PreviousSelectableRole(unit == last ? first : unit + 1));
}

// swd3e.exe 0x0046F590: the right key of the battle menu. State 1: the 符鬼 and 煉妖 choices take no key; the elements
// of 改變 step on (wrapping, without a sound); otherwise (unless on 符鬼 with two listed commands) the role that took
// 蓄勁 steps between commands 1 and 2, the others step a command on in its row (wrapping), past empty listed commands
// (MenuKind), with SoundEffects::MoveSound. State 2 turns the page of the list (listPage, 0..2) to its top; state 4
// goes to the next party role's list (listRole, its kept mark and scroll); state 0x1E raises roleListRow by 5 up to 10.
void Game::MenuRight()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;

    if (battle.result == BattleState::MenuState)
    {
        if (battle.ghostOrdersOpen == 1 || battle.refineOptionsOpen == 1)
        {
            return;
        }

        if (battle.elementsOpen == 1)
        {
            if (++battle.elementRow > kElements)
            {
                battle.elementRow = 1;
            }

            return;
        }

        if (battle.menuCommand == BattleState::GhostMenuEntry && battle.listedCommands == kGhostListed)
        {
            return;
        }

        if (battle.chargingRole == battle.currentUnit)
        {
            if (++battle.menuCommand > BattleState::GatheringCommands)
            {
                battle.menuCommand = 1;
            }
        }
        else
        {
            i32 command = battle.menuCommand + 1;

            if (command % BattleState::MenuColumns == 1)
            {
                command -= BattleState::MenuColumns;
            }

            if (command > BattleState::MenuFixedCommands)
            {
                while (battle.MenuKind(command) == 0)
                {
                    if (++command % BattleState::MenuColumns == 1)
                    {
                        command -= BattleState::MenuColumns;
                    }
                }
            }

            battle.menuCommand = command;
        }

        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
        return;
    }

    if (battle.result == BattleState::ListState2)
    {
        if (++battle.listPage >= BattleState::ListPages)
        {
            battle.listPage = 0;
        }

        battle.pageListRow = 1;
        battle.listScroll = 0;
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    }

    if (battle.result == BattleState::ListState4)
    {
        if (++battle.listRole >= static_cast<i32>(Party::Roles))
        {
            battle.listRole = 0;
        }

        const auto role = static_cast<std::size_t>(battle.listRole);
        battle.roleListRow = battle.roleListRows[role];
        battle.roleListScroll = battle.roleListScrolls[role];
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    }

    if (battle.result == BattleState::WaitState1E)
    {
        battle.roleListRow = std::min(battle.roleListRow + kMenuStep, BattleState::MenuStepMost);
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    }
}

// swd3e.exe 0x0046F760: the left key of the battle menu, as MenuRight the other way: state 1 steps the elements back
// (wrapping to 5), the role that took 蓄勁 between commands 2 and 1, the others a command back in its row; state 2
// turns the page back (wrapping to 2, the scroll kept); state 4 goes to the previous party role's list; state 0x1E
// lowers roleListRow by 5 down to 1.
void Game::MenuLeft()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;

    if (battle.result == BattleState::MenuState)
    {
        if (battle.ghostOrdersOpen == 1 || battle.refineOptionsOpen == 1)
        {
            return;
        }

        if (battle.elementsOpen == 1)
        {
            if (--battle.elementRow < 1)
            {
                battle.elementRow = kElements;
            }

            return;
        }

        if (battle.menuCommand == BattleState::GhostMenuEntry && battle.listedCommands == kGhostListed)
        {
            return;
        }

        if (battle.chargingRole == battle.currentUnit)
        {
            if (--battle.menuCommand < 1)
            {
                battle.menuCommand = BattleState::GatheringCommands;
            }
        }
        else
        {
            i32 command = battle.menuCommand - 1;

            if (command % BattleState::MenuColumns == 0)
            {
                command += BattleState::MenuColumns;
            }

            if (command > BattleState::MenuFixedCommands)
            {
                while (battle.MenuKind(command) == 0)
                {
                    if (--command % BattleState::MenuColumns == 0)
                    {
                        command += BattleState::MenuColumns;
                    }
                }
            }

            battle.menuCommand = command;
        }

        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
        return;
    }

    if (battle.result == BattleState::ListState2)
    {
        if (--battle.listPage < 0)
        {
            battle.listPage = BattleState::ListPages - 1;
        }

        battle.pageListRow = 1;
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    }

    if (battle.result == BattleState::ListState4)
    {
        if (--battle.listRole < 0)
        {
            battle.listRole = static_cast<i32>(Party::Roles) - 1;
        }

        const auto role = static_cast<std::size_t>(battle.listRole);
        battle.roleListRow = battle.roleListRows[role];
        battle.roleListScroll = battle.roleListScrolls[role];
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    }

    if (battle.result == BattleState::WaitState1E)
    {
        battle.roleListRow = std::max(battle.roleListRow - kMenuStep, 1);
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    }
}

// swd3e.exe 0x00472D50: the command menu of the current role: the five commands enabled; then the listed commands
// after them: for battle role 0 in the party first 煉妖 (kind BattleState::RefineMenuCommand) and, with game flag 0x5A,
// 符鬼 (kGhostMenuCommand), and the accessory commands (kinds BattleState::FirstAccessoryCommand..kLastAccessoryCommand
// of the two accessory slots, named by kind) of the first party role; otherwise those of its own party role. A 逆攻
// accessory reads 釋放 while the meter shows, a 融合 one is off without escorts and a 蓄勁 one below 10 percent. 奇術
// is off for the role that started the meter until its 逆攻 is fully grown, and without MarkBit8Clear; 絕技 without
// FuryFull; the listed commands CanUseAccessory refuses are off. A Regressed role keeps 攻擊 and 防禦 only.
void Game::BuildCommandMenu()
{
    constexpr u16 kLastAccessoryCommand = 0x31;  // swd3e: past the names, kinds 0x2F..0x31 still pass
    constexpr u16 kGhostMenuCommand = 7;         // 符鬼, its second with game flag 0x5A (swd3e)
    constexpr u16 kGatherLeast = 10;
    constexpr u16 kFullProficiency = 100;

    BattleState& battle = this->battleState;
    battle.commandEnabled = {1, 1, 1, 1, 1, 0, 0, 0, 0};
    battle.commandNames = {};
    battle.commandKinds = {};
    battle.listedCommands = 0;
    const int index = battle.currentUnit - BattleState::FirstRoleUnit;
    BattleRole& role = this->battleRoles[static_cast<std::size_t>(index)];

    auto add = [&battle](u16 kind, std::u8string_view name) -> u8&
    {
        const std::size_t listed = battle.listedCommands;
        u8& enabled = battle.commandEnabled[BattleState::FixedCommands + listed];
        enabled = 1;
        battle.commandNames[listed] = name;
        battle.commandKinds[listed] = kind;
        return enabled;
    };

    auto addAccessories = [this, &battle, &role, &add](std::size_t partyRole)
    {
        for (std::size_t slot = 0; slot < BattleState::AccessorySlots; ++slot)
        {
            const std::unique_ptr<ItemNode>& node =
                this->party.equipment[partyRole * Party::SlotsPerRole + BattleRole::FirstAccessorySlot + slot];

            // An empty slot holds the empty entry; a missing one is read through a null pointer in the original.
            const u16 kind = node != nullptr ? node->record.data.actionKind : u16{0};

            if (kind < BattleState::FirstAccessoryCommand || kind > kLastAccessoryCommand)
            {
                continue;
            }

            const std::size_t listed = battle.listedCommands;
            u8& enabled = add(kind, CommandKindName(kind));

            if (kind == BattleState::StrikeBackCommand)
            {
                if (this->battleHud.meterShown == 1)
                {
                    battle.commandNames[listed] = BattleState::ReleaseCommandName;
                }
            }
            else if (kind == BattleState::FuseCommand)
            {
                if (battle.escortCount == 0)
                {
                    enabled = 0;
                }
            }
            else if (
                kind == BattleState::GatherCommand &&
                static_cast<u16>(role.AccessoryProficiency(BattleState::GatherCommand, this->ProficiencyList())) <
                    kGatherLeast
            )
            {
                enabled = 0;
            }

            ++battle.listedCommands;
        }
    };

    if (battle.currentUnit == BattleState::FirstRoleUnit && battle.inParty[0] == 1)
    {
        add(static_cast<u16>(BattleState::RefineMenuCommand), BattleState::RefineCommandName);
        battle.listedCommands = 1;

        if (this->state.GameFlag(GameState::TalismanGhost))
        {
            add(kGhostMenuCommand, BattleState::GhostCommandName);
            ++battle.listedCommands;
        }

        addAccessories(0);
    }
    else
    {
        addAccessories(static_cast<std::size_t>(battle.partyRoles[static_cast<std::size_t>(index)]));
    }

    if (this->battleHud.meterShown == 1 && battle.meterRole == battle.currentUnit &&
        static_cast<u16>(role.AccessoryProficiency(BattleState::StrikeBackCommand, this->ProficiencyList())) !=
            kFullProficiency)
    {
        battle.commandEnabled[1] = 0;
    }

    if (!role.MarkBit8Clear())
    {
        battle.commandEnabled[1] = 0;
    }

    if (!role.FuryFull())
    {
        battle.commandEnabled[3] = 0;
    }

    for (std::size_t listed = 0; listed < battle.listedCommands; ++listed)
    {
        if (role.CanUseAccessory(battle.commandKinds[listed]) == 0)
        {
            battle.commandEnabled[BattleState::FixedCommands + listed] = 0;
        }
    }

    if (role.Regressed() == 1)
    {
        battle.commandEnabled = {1, 0, 0, 0, 1, 0, 0, 0, 0};
    }
}

// swd3e.exe 0x004732D0: the command menu of the current role at (x, y), a grid of three a row: the five commands
// (FixedCommandNames), then the listed ones (dark, and disabled, when CanUseAccessory refuses), light when enabled
// and dark otherwise; the entry `cursor` (1-based) is drawn again over a dark box. The original first enables 絕技
// for a role whose fury is full (BuildCommandMenu then sets it anew). An open choice covers the menu: the ghost's
// orders (marking 符鬼) in a tall panel, the 煉妖 choices in a small one, the elements of 改變 in a wide one once
// its slide is over, each with its row marked.
void Game::DrawCommandMenu(int x, int y, int cursor)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawCommandMenuAdvance(x, y, cursor, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x0046EAC0: the cancel key of the battle menu. In the auto battle it ends it (the aimed enemy unmarked,
// the listed commands cleared; the menu of a role on its panel opens again). Otherwise by battle state: 1 closes an
// open choice (the ghost's orders back on 符鬼 at the ghost's order, 煉妖, the elements of 改變 at the command before
// it) and keeps the menu; 2, 8, 0x1B, 0x1E and 0x29 go back to the menu (the list's name cleared, the role's command
// cancelled; 0x1B, 0x1E and 0x29 with the command listReturnCommand); 3 (choosing a target) goes back to the list the
// menu command opened (state 2, 4, 0x1B, 0x1E or 8 for commands 2, 3, 0x1B, 0x1E, 4) with the role's order cleared,
// otherwise to the menu (or the talk) with the command listReturnCommand, or to the 煉妖 choices (state 0x50) once
// one was taken, every unit unmarked and the portraits plain; 4 goes back to the menu; 5 to state 4; 7 closes the
// menu with the command back on 1; 9 back to the ghost's orders; 0xA to state 0x29; 0x50 back to the 煉妖 choices.
// The panels close unless the menu shows.
void Game::MenuCancel()
{
    constexpr i32 kControlRowsStart = 2;  // controlRows when the 控制 menu closes

    BattleState& battle = this->battleState;
    battle.mouseMode = 0;
    battle.choiceReady = 1;

    auto cancelCommand = [this, &battle]
    {
        this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)].CancelCommand();
    };

    auto closePanels = [&battle]
    {
        battle.listPanelFrames = 0;
        battle.menuGrow = 0;
    };

    auto clearList = [&battle]
    {
        // The rebuild (deviations.md): with the active time battle a list left lets the battle go on, as swd32's
        // MenuCancel does (swd3e keeps it stopped until the order).
        if (battle.activeTime)
        {
            battle.turnPending = 0;
            battle.battleBusy = 0;
        }

        battle.listName = {};
        battle.unk5772C4 = 0;
        battle.unk5772AC = 0;
        battle.unk5777F0 = 1;
        battle.listRows = BattleState::ListRows;
    };

    if (battle.autoBattle == 1)
    {
        battle.commandNames = {};
        battle.choiceReady = 0;
        battle.panelWaiting = 1;
        battle.turnPending = 0;
        battle.battleBusy = 0;
        battle.autoBattle = 0;
        battle.result = 0;
        battle.autoTarget = -1;
        battle.listedCommands = 0;
        this->battleEnemies[static_cast<std::size_t>(battle.aimTarget - 1)].SetOutline(0);

        if (battle.currentUnit != 0)
        {
            battle.result = BattleState::MenuState;
            // The rebuild (deviations.md): with the active time battle the menu does not stop the battle, as in swd32.
            battle.turnPending = battle.activeTime ? battle.turnPending : 1;
            battle.battleBusy = battle.activeTime ? battle.battleBusy : 1;
        }

        return;
    }

    switch (battle.result)
    {
        case BattleState::MenuState:
        {
            const i32 choiceOpen = battle.ghostOrdersOpen | battle.refineOptionsOpen;

            if (battle.ghostOrdersOpen == 1)
            {
                battle.ghostOrdersOpen = 0;
                battle.menuCommand = BattleState::GhostMenuEntry;
                BattleRole& ghost = this->battleRoles[static_cast<std::size_t>(battle.ghostSlot)];
                battle.ghostOrderRow = ghost.GhostOrder();
            }

            if (battle.refineOptionsOpen == 1)
            {
                battle.refineOptionsOpen = 0;
                battle.menuCommand = BattleState::RefineMenuCommand;
            }

            if (battle.elementsOpen == 1)
            {
                battle.elementsOpen = 0;
                battle.elementRow = 1;
                battle.menuCommand = battle.listReturnCommand;
            }
            else if (battle.activeTime && choiceOpen == 0)
            {
                // The rebuild (deviations.md): with the active time battle the menu closes as in swd32, the role
                // left on the panel (the confirm key opens it again), the battle going on.
                battle.result = 0;
                battle.commandNames = {};
                battle.listedCommands = 0;
                battle.choiceReady = 0;
                battle.panelWaiting = 1;
                closePanels();
            }

            break;
        }

        case BattleState::ListState2:
            battle.result = BattleState::MenuState;
            battle.pageListRow = 1;
            clearList();
            cancelCommand();
            break;

        case BattleState::TargetState:
        {
            if (battle.talkRole == BattleState::NoTalkRole)
            {
                battle.result = BattleState::MenuState;
                battle.listRows = BattleState::ListRows;
                battle.unk5772AC = 0;
            }
            else
            {
                battle.orderedSkill = 0;
                battle.controlChoice = 0;
                battle.result = BattleState::TalkState;
            }

            battle.turnPointer = 1;
            battle.sureAbsorb = 0;
            cancelCommand();

            for (u32 enemy = 0; enemy < battle.enemyCount; ++enemy)
            {
                this->battleEnemies[enemy].SetOutline(0);
            }

            for (std::size_t panel = 0; panel < static_cast<std::size_t>(Party::Roles); ++panel)
            {
                this->battleRoles[panel].SetOutline(0);
                this->battleHud.portraitHighlight[panel] = 0;
            }

            i32 list = 0;

            switch (battle.menuCommand)
            {
                case BattleState::SpellCommand:
                    battle.darkened = 0;
                    list = BattleState::ListState2;
                    break;

                case BattleState::ItemCommand:
                    list = BattleState::ListState4;
                    break;

                case BattleState::ListState1B:
                    list = BattleState::ListState1B;
                    break;

                case BattleState::WaitState1E:
                    list = BattleState::WaitState1E;
                    break;

                case BattleState::SkillCommand:
                    list = BattleState::SkillListState;
                    break;

                default:
                    battle.menuCommand = battle.listReturnCommand;

                    // A 煉妖 choice taken (0x80) brings its choices back.
                    if ((battle.refineOptionsOpen & BattleState::RefineOptionTaken) != 0)
                    {
                        closePanels();
                        battle.refineOptionsOpen = 1;
                        battle.result = BattleState::WaitState50;
                        battle.menuCommand = BattleState::RefineMenuCommand;
                        return;
                    }

                    break;
            }

            if (list == 0)
            {
                break;
            }

            battle.result = list;
            battle.unk577284 = 0;
            battle.unk5772F0 = 0;
            battle.gathersParty = 0;
            const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
            battle.usedItemActs[unit] = 0;
            closePanels();
            battle.pendingOrders[unit].allAtOnce = 0;
            battle.pendingOrders[unit].atParty = 0;
            return;
        }

        case BattleState::ListState4:
            battle.result = BattleState::MenuState;
            battle.roleListScroll = 0;
            battle.listRows = BattleState::ListRows;
            battle.unk5772C4 = 0;
            battle.unk5772AC = 0;
            cancelCommand();
            break;

        case BattleState::WaitState5:
            battle.result = BattleState::ListState4;
            cancelCommand();
            break;

        case BattleState::TalkState:
            battle.controlCursor = 1;
            battle.menuCommand = 1;
            battle.result = 0;
            closePanels();
            battle.controlRows = kControlRowsStart;
            return;

        case BattleState::SkillListState:
            battle.result = BattleState::MenuState;
            battle.roleListRow = 1;
            battle.specialRow = 1;
            clearList();
            cancelCommand();
            break;

        case BattleState::TurnState9:
            battle.ghostOrdersOpen = 1;
            battle.result = BattleState::MenuState;
            this->battleEnemies[static_cast<std::size_t>(battle.aimTarget - 1)].SetOutline(0);
            break;

        case BattleState::WaitStateA:
            battle.result = BattleState::WaitState29;
            cancelCommand();
            break;

        case BattleState::ListState1B:
            battle.result = BattleState::MenuState;
            battle.menuCommand = battle.listReturnCommand;
            battle.roleListScroll = 0;
            battle.roleListRow = 1;
            clearList();
            cancelCommand();
            break;

        case BattleState::WaitState1E:
            battle.result = BattleState::MenuState;
            battle.menuCommand = battle.listReturnCommand;
            battle.roleListRow = 1;
            clearList();
            cancelCommand();
            break;

        case BattleState::WaitState29:
            battle.menuCommand = battle.listReturnCommand;
            battle.result = BattleState::MenuState;
            battle.roleListRow = 1;
            clearList();
            cancelCommand();
            battle.gathersParty = 1;
            battle.pendingOrders[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)].atParty = 0;
            break;

        case BattleState::WaitState50:
            battle.result = BattleState::MenuState;
            battle.refineOptionsOpen = 1;
            battle.menuCommand = BattleState::RefineMenuCommand;
            return;

        default:
            break;
    }

    if (battle.result != BattleState::MenuState)
    {
        closePanels();
    }
}

// swd3e.exe 0x00473880: the list of battle state 2 at (x, y): its three page tabs (kTabEffect, frames 2..0 right to
// left) and the open page's tab over them (frame 4 + page), the panel act restarted (listPanelFrames 10), a
// quarter-dark box with the panel frame below the tabs; menuGrow grows by 2 a call up to 7.
void Game::DrawListTabs(int x, int y)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawListTabsAdvance(x, y, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x004743C0: the 投擲 list of the current role at (x, y): a darkened box with a title frame (投擲) and a
// body frame, then up to 7 listed objects from entry `top` + 1 with their counts ("%2d"); roleListEntries counts them.
// Row `cursor` (from 1) is drawn again a pixel up and left under a gradient bar, and its entry becomes listCursor.
void Game::DrawThrowList(int x, int y, int cursor, int top)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawThrowListAdvance(x, y, cursor, top, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00474AF0: the 煉符 grid of the current role at (x, y): two columns of five cells. The first cells, one
// per talisman paper (kThrownObject, their count kept in roleListEntries), show its name; then each throwable object
// once per piece; the rest 無. Cell `cursor` (from 1) gets a gradient bar and sets listCursor to the object under it
// (less 1 without paper). roleListEntries then adds the throwable pieces.
void Game::DrawRefineList(int x, int y, int cursor)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawRefineListAdvance(x, y, cursor, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00474E80: the 絕技 list of the current role at (x, y): the panel act run on (not restarted), a darkened
// box with a title and a body frame, then up to 7 skills of type 1 (their names kept in listName, cut to its bytes:
// the original copies the whole name over what follows); specialCount counts them. Row `cursor` (from 1) is drawn again
// a pixel up and left under a gradient bar with the skill's description centred in a bar at the bottom, and its skill
// index becomes specialCursor.
void Game::DrawSpecialList(int x, int y, int cursor)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawSpecialListAdvance(x, y, cursor, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x004751D0: the 佈置護駕 panel: the panel act run on, a shade with a title frame (佈置護駕) and a body
// frame, a gradient bar on row guardCursor at (x, y), and the names of the escorts (the last escortCount battle roles)
// in white at an 18-pixel advance, a defeated one as 無 (dark), with a dark 無 below a lone escort.
void Game::DrawEscortList(int x, int y)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawEscortListAdvance(x, y, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00475680: the name tag of the aimed enemy (aimTarget, 1-based) at (x, y), unless the current role's
// order is taken or unk577284: a quarter-dark box and a frame as wide as the name (20 pixels per two bytes; from the
// right edge when the sides are swapped), the name in white. Once the bestiary counts 10 of it the box takes the tint
// of its element and its hit points follow right of the frame ("生命:%d/%d"); from 15 its action gauge as a dark red
// bar below them.
void Game::DrawTargetTag(int x, int y)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawTargetTagAdvance(x, y, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00475940: the 控制 menu of the controlled enemy (controlledEnemy) at (x, y): a tile box with the title, a
// tile box of controlRows rows, then 攻擊, its objects by name, its skills as 特殊1 and 特殊2, and 釋放, 20 pixels a
// row. Entry `cursor` (from 1) is drawn again over a dark background; an object sets orderedSkill to its id (always the
// first object's, see ItemName) and a skill controlChoice to its number.
void Game::DrawControlMenu(int x, int y, int cursor)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawControlMenuAdvance(x, y, cursor, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x004739B0: the spells of the current role's open page (listPage) from entry `top` + 1 at (x, y), up to
// 7 rows (listEntries counts them): each with its element icon, its name (kept in listName) and its cost ("%3d"; with
// bit 15 a stamina cost), dark when the role has less than it. Row `cursor` (from 1) is drawn again a pixel up and
// left under a gradient bar, with the spell's description centred in a bar at the bottom; its index becomes
// specialCursor.
void Game::DrawSpellList(int x, int y, int cursor, int top)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawSpellListAdvance(x, y, cursor, top, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00473E10: the object list of category listRole at (x, y): its four page tabs (frames 3..0 right to
// left, the open one frame 4 + category), the panel act restarted, a quarter-dark box and a frame; its scroll bar past
// 7 entries; then from entry `top` + 1 up to 7 shown objects (roleListEntries counts them) with their counts ("%2d"),
// dark when too costly, a "+" before the marked ones. Row `cursor` (from 1) is drawn again a pixel up and left under a
// gradient bar, its entry becomes listCursor, category 3 shows DrawObjectStats, and the object's description is
// centred in a bar at the bottom.
void Game::DrawItemList(int x, int y, int cursor, int top)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawItemListAdvance(x, y, cursor, top, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00478990: the stats panel of the selected object (攻, 防, 敏 of its record in lastObject, green, after
// the light labels) in a quarter-dark box, tinted by the object's first element once its fame reaches kTintedFame;
// the panel act runs and the menu slide is cleared. Returns x.
int Game::DrawObjectStats(int x, int y)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawObjectStatsAdvance(x, y, scene);
    scene.Show(this->battleServices);
    return x;
}

// swd3e.exe 0x00478C50: the refine stats panel: the panel act run, the menu slide cleared, a quarter-dark box and a
// frame, then 攻, 防 and 敏 of the selected object and the object given back at guardCursor added up (as dwords: each
// sum carries the next field of the second object 65536 times over), each followed by an arrow (0x23B6 frame 0x13).
// Returns x.
int Game::DrawRefineStats(int x, int y)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawRefineStatsAdvance(x, y, scene);
    scene.Show(this->battleServices);
    return x;
}

// swd3e.exe 0x00478FA0: the 蓄勁 panel of the current role: a quarter-dark box with two frames, the role's icon, its
// charge count ("X%2d", gatheredCharge + 1) and the choices 繼續 and 放勁 in columns (繼續 dark once gatheredCharge
// reaches a tenth of the proficiency of kind 0x27), choice `cursor` drawn again a pixel up and left on the highlight.
// Returns 2.
int Game::DrawChargePanel(int x, int y, int cursor)
{
    smooth::Scene scene;
    const int result = smooth::TurnFrame(*this).DrawChargePanelAdvance(x, y, cursor, scene);
    scene.Show(this->battleServices);
    return result;
}

// swd3e.exe 0x004753C0: the 護駕融合 panel: as the 佈置護駕 panel (DrawEscortList), an escort with flag 2BC0 bit 17
// dark and the refine stats (DrawRefineStats) by the escort counted guardCursor from the last, the gradient bar on row
// guardCursor drawn after the names.
void Game::DrawEscortFusionList(int x, int y)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawEscortFusionListAdvance(x, y, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00474710: the object list of `category` with `title` at (x, y): the panel act restarted, a quarter-dark
// box with a title and a body frame, its scroll bar past 7 entries, then from entry `top` + 1 up to 7 objects with
// their counts ("%2d", light). Row `cursor` (from 1) is drawn again a pixel up and left under a gradient bar, its
// entry becomes listCursor, and category 3 shows DrawObjectStats at x 0x194.
void Game::DrawTitledItemList(int x, int y, int cursor, int top, int category, std::u8string_view title)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawTitledItemListAdvance(x, y, cursor, top, category, title, scene);
    scene.Show(this->battleServices);
}

// A 1-based place moved by `step`, wrapping at the end it moves towards only (0x00460C40: below 1 to `count`;
// 0x00461240: past `count` to 1). A place left past the other end by another count stays there.
void Game::StepWrapped(i32& place, int step, i32 count)
{
    place += step;

    if (step < 0 && place < 1)
    {
        place = count;
    }
    else if (step > 0 && place > count)
    {
        place = 1;
    }
}

// swd3e.exe 0x0046D180: the up key of the battle menu (SoundEffects::MoveSound), by battle state. 1 steps the ghost's
// orders (wrapping to 8) or the 煉妖 choices (to 2), none with the elements of 改變; otherwise a command a row up (from
// the first row to the last one listed: the third row, else the second), none for the role that took 蓄勁 (a command
// below 0 goes to 9). 2, 4, 0x1B, 0x29 and 0x50 move the list cursor up, then scroll (4 keeps the list for role
// listRole, 0x29 and 0x50 restart the menu slide at 0x50); 5 and 0xA cycle 2..1; 7 and 8 cycle their entries; 0x1E
// cycles 10..1. 3 (unless unk577284) moves the aim (AimStep), 9 the ghost's target through the standing enemies.
void Game::MenuUp()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;

    auto tick = [this]
    {
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    };

    // The list cursor of states 2, 0x1B, 0x29 and 0x50 (inline in the original): false when it stopped at the top.
    auto listUp = [](i32& cursor, i32& scroll, i32 entries)
    {
        if (--cursor >= 1)
        {
            return true;
        }

        cursor = entries != 0 ? 1 : 0;

        if (--scroll < 0)
        {
            scroll = 0;
        }

        return false;
    };

    switch (battle.result)
    {
        case BattleState::MenuState:
        {
            tick();

            if (battle.ghostOrdersOpen == 1)
            {
                if (--battle.ghostOrderRow <= 0)
                {
                    battle.ghostOrderRow = static_cast<i32>(BattleState::GhostOrderNames.size());
                }

                return;
            }

            if (battle.refineOptionsOpen == 1)
            {
                if (--battle.refineOptionRow <= 0)
                {
                    battle.refineOptionRow = static_cast<i32>(BattleState::RefineOptionNames.size());
                }

                return;
            }

            if (battle.elementsOpen == 1)
            {
                return;
            }

            i32 command = battle.menuCommand;

            if (command < 0)
            {
                battle.menuCommand = kLastMenuCommand;
                return;
            }

            if (battle.chargingRole == battle.currentUnit)
            {
                return;
            }

            if (command <= BattleState::MenuColumns)
            {
                const i32 last = battle.listedCommands + BattleState::MenuFixedCommands;
                command += 2 * BattleState::MenuColumns;
                battle.menuCommand = command;

                if (command <= last)
                {
                    battle.choiceReady = 1;
                    return;
                }

                command -= BattleState::MenuColumns;
                battle.menuCommand = command;

                if (command <= last)
                {
                    battle.choiceReady = 1;
                    return;
                }
            }

            battle.choiceReady = 1;
            battle.menuCommand = command - BattleState::MenuColumns;
            return;
        }

        case BattleState::ListState2:
            if (--battle.pageListRow >= 1)
            {
                tick();
                battle.choiceReady = 1;
                return;
            }

            battle.pageListRow = 1;

            if (battle.listScroll > 0)
            {
                tick();
            }

            battle.choiceReady = 1;

            if (--battle.listScroll < 0)
            {
                battle.listScroll = 0;
            }

            return;

        case BattleState::TargetState:
            if (battle.unk577284 == 1)
            {
                return;
            }

            tick();
            this->AimStep(-1);
            return;

        case BattleState::ListState4:
            if (--battle.roleListRow < 1)
            {
                battle.roleListRow = battle.roleListEntries != 0 ? 1 : 0;

                if (--battle.roleListScroll < 0)
                {
                    battle.roleListScroll = 0;
                }
            }

            tick();
            battle.choiceReady = 1;
            battle.roleListRows[static_cast<std::size_t>(battle.listRole)] = battle.roleListRow;
            battle.roleListScrolls[static_cast<std::size_t>(battle.listRole)] = battle.roleListScroll;
            return;

        case BattleState::WaitState5:
        case BattleState::WaitStateA:
            tick();

            if (--battle.guardCursor < 1)
            {
                battle.guardCursor = BattleState::EscortRows;
            }

            return;

        case BattleState::TalkState:
            battle.orderedSkill = 0;
            battle.controlChoice = 0;
            tick();

            if (--battle.controlCursor < 1)
            {
                battle.controlCursor = battle.controlRows;
            }

            return;

        case BattleState::SkillListState:
            if (battle.specialCount == 0)
            {
                return;
            }

            if (--battle.specialRow < 1)
            {
                battle.specialRow = static_cast<i8>(battle.specialCount);
            }

            tick();
            battle.choiceReady = 1;
            return;

        case BattleState::TurnState9:
            tick();
            this->AimGhostStep(-1);
            return;

        case BattleState::ListState1B:
            if (listUp(battle.roleListRow, battle.roleListScroll, battle.roleListEntries))
            {
                tick();
            }

            battle.choiceReady = 1;
            return;

        case BattleState::WaitState1E:
            if (--battle.roleListRow < 1)
            {
                battle.roleListRow = BattleState::MenuStepMost;
            }

            tick();
            battle.choiceReady = 1;
            return;

        case BattleState::WaitState29:
        case BattleState::WaitState50:
            if (listUp(battle.roleListRow, battle.roleListScroll, battle.roleListEntries))
            {
                tick();
            }

            battle.choiceReady = 1;
            battle.menuSlide = BattleState::ListSlideStart;
            return;

        default:
            return;
    }
}

// swd3e.exe 0x0046DB70: the down key of the battle menu, as MenuUp the other way: 1 steps the ghost's orders (wrapping
// to 1) or the 煉妖 choices; otherwise a command a row down (wrapping to the first row, past empty listed commands; a
// command past 9 goes to 1), none for the role that took 蓄勁; 2, 4, 0x1B, 0x29 and 0x50 move the list cursor down to
// the seventh row, then scroll, stopping at the end of the list; 5 and 0xA cycle 1..2; 7, 8 and 0x1E cycle forward;
// 3 and 9 move the aim forward.
void Game::MenuDown()
{
    BattleState& battle = this->battleState;
    battle.mouseMode = 0;

    auto tick = [this]
    {
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
    };

    // The list cursor of states 2, 4, 0x1B, 0x29 and 0x50 (inline in the original): false when it stopped at the end.
    auto listDown = [](i32& cursor, i32& scroll, i32 entries)
    {
        if (++cursor <= BattleState::ListRowsShown)
        {
            if (cursor <= entries)
            {
                return true;
            }

            cursor = entries;
            return false;
        }

        cursor = BattleState::ListRowsShown;

        if (++scroll + BattleState::ListRowsShown <= entries)
        {
            return true;
        }

        scroll = entries - BattleState::ListRowsShown;

        return false;
    };

    switch (battle.result)
    {
        case BattleState::MenuState:
        {
            tick();

            if (battle.ghostOrdersOpen == 1)
            {
                if (++battle.ghostOrderRow > static_cast<i32>(BattleState::GhostOrderNames.size()))
                {
                    battle.ghostOrderRow = 1;
                }

                return;
            }

            if (battle.refineOptionsOpen == 1)
            {
                if (++battle.refineOptionRow > static_cast<i32>(BattleState::RefineOptionNames.size()))
                {
                    battle.refineOptionRow = 1;
                }

                return;
            }

            if (battle.elementsOpen == 1 || battle.chargingRole == battle.currentUnit)
            {
                return;
            }

            i32 command = battle.menuCommand;

            if (command > kLastMenuCommand)
            {
                battle.menuCommand = 1;
                return;
            }

            do
            {
                command += BattleState::MenuColumns;

                if (command > kLastMenuCommand)
                {
                    command -= kLastMenuCommand;
                }
            } while (command > BattleState::MenuFixedCommands && battle.MenuKind(command) == 0);

            battle.choiceReady = 1;
            battle.menuCommand = command;
            return;
        }

        case BattleState::ListState2:
            if (listDown(battle.pageListRow, battle.listScroll, static_cast<i8>(battle.listEntries)))
            {
                tick();
            }

            battle.choiceReady = 1;
            return;

        case BattleState::TargetState:
            if (battle.unk577284 == 1)
            {
                return;
            }

            tick();
            this->AimStep(1);
            return;

        case BattleState::ListState4:
            if (listDown(battle.roleListRow, battle.roleListScroll, battle.roleListEntries))
            {
                tick();
            }

            battle.roleListRows[static_cast<std::size_t>(battle.listRole)] = battle.roleListRow;
            battle.roleListScrolls[static_cast<std::size_t>(battle.listRole)] = battle.roleListScroll;
            battle.choiceReady = 1;
            return;

        case BattleState::WaitState5:
        case BattleState::WaitStateA:
            tick();

            if (++battle.guardCursor > BattleState::EscortRows)
            {
                battle.guardCursor = 1;
            }

            return;

        case BattleState::TalkState:
            battle.orderedSkill = 0;
            battle.controlChoice = 0;
            tick();

            if (++battle.controlCursor > battle.controlRows)
            {
                battle.controlCursor = 1;
            }

            return;

        case BattleState::SkillListState:
            if (battle.specialCount == 0)
            {
                return;
            }

            if (++battle.specialRow > static_cast<i8>(battle.specialCount))
            {
                battle.specialRow = 1;
            }

            tick();
            battle.choiceReady = 1;
            return;

        case BattleState::TurnState9:
            tick();
            this->AimGhostStep(1);
            return;

        case BattleState::ListState1B:
            if (listDown(battle.roleListRow, battle.roleListScroll, battle.roleListEntries))
            {
                tick();
            }

            battle.choiceReady = 1;
            return;

        case BattleState::WaitState1E:
            if (++battle.roleListRow > BattleState::MenuStepMost)
            {
                battle.roleListRow = 1;
            }

            tick();
            battle.choiceReady = 1;
            return;

        case BattleState::WaitState29:
        case BattleState::WaitState50:
            battle.menuSlide = BattleState::ListSlideStart;

            if (listDown(battle.roleListRow, battle.roleListScroll, battle.roleListEntries))
            {
                tick();
            }

            battle.choiceReady = 1;
            return;

        default:
            return;
    }
}

// The aim of MenuUp (`step` -1) and MenuDown (1) in battle state 3 (inline in each). An order on the party: 融合 aims
// at a standing escort (down: the first from the role after the aim; up: the last from the role before the last one,
// as in the original); with fewer than three roles beside the left-out, guest and escort ones the aim steps through
// the 1-based roles, otherwise through RoleCycle, skipping auto-controlled, guest, guarding and ghost roles. The four
// party roles are unmarked (and their portraits) and the aimed one marked. Otherwise the aim steps through the
// standing enemies (AimEnemyStep).
void Game::AimStep(int step)
{
    constexpr i32 kFewAimRoles = 3;     // AimStep: fewer roles step through the roles, more through RoleCycle
    constexpr i32 kPastRoleCycle = -1;  // AimStep: the string bytes past RoleCycleRead name no role
    constexpr int kHangTries = 2;       // full cycles after which a search of the original would never end

    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;
    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);

    if (battle.pendingOrders[unit].atParty == 0)
    {
        UnitRect rect;
        this->AimEnemyStep(step, rect);
        return;
    }

    // Roles past the array (RoleCycle read past its end, the role after the last one) are not taken (deviations.md).
    auto role = [this](i32 index) -> BattleRole*
    {
        return index >= 0 && index < static_cast<i32>(BattleState::RoleUnits)
                   ? &this->battleRoles[static_cast<std::size_t>(index)]
                   : nullptr;
    };

    auto aimable = [&role](i32 index)
    {
        const BattleRole* checked = role(index);
        return checked != nullptr && checked->AutoControl() != 1 && checked->GuestControl() != 1 &&
               !checked->IsGuarding() && checked->Ghost() != 1;
    };

    auto escort = [&role](i32 index)
    {
        const BattleRole* checked = role(index);
        return checked != nullptr && !checked->IsDefeated() && checked->AutoControl() == 1;
    };

    const auto roles = static_cast<i32>(battle.roleCount);
    const i32 others = roles - battle.ghostCount - battle.guestCount - battle.escortCount;
    UnitRect rect;
    int tries = 0;

    auto spin = [&tries]
    {
        // The original searches for ever when no role can be taken.
        if (++tries > static_cast<int>(BattleState::RoleUnits) * kHangTries)
        {
            Hang();
        }
    };

    if (battle.menuCommand == BattleState::FuseCommand)
    {
        i32 index = step > 0 ? battle.aimTarget : roles - 2;

        if (step > 0 ? index < roles : index > 0)
        {
            while (!escort(index))
            {
                index += step;

                if (step > 0 ? index > roles : index < 0)
                {
                    index = -1;
                    break;
                }
            }

            if (index >= 0)
            {
                battle.aimTarget = index + 1;
            }
        }
    }
    else if (static_cast<u32>(others) < static_cast<u32>(kFewAimRoles))  // unsigned (0x0046D4D7)
    {
        do
        {
            StepWrapped(battle.aimTarget, step, roles);
            spin();
        } while (!aimable(battle.aimTarget - 1));

        this->battleRoles[static_cast<std::size_t>(battle.aimTarget - 1)].GetShadowRect(services, rect);
    }
    else
    {
        const i32 cycle = roles - battle.guestCount - battle.escortCount;

        do
        {
            StepWrapped(battle.orderStep, step, cycle);
            // Past RoleCycle the original reads on (RoleCycleRead); the string bytes beyond are no role.
            battle.actingEnemy = battle.RoleCycleRead(battle.orderStep).value_or(kPastRoleCycle);
            spin();
        } while (!aimable(battle.actingEnemy));

        this->battleRoles[static_cast<std::size_t>(battle.actingEnemy)].GetShadowRect(services, rect);
        battle.aimTarget = battle.actingEnemy + 1;
        battle.actingEnemy = 0;
    }

    for (std::size_t panel = 0; panel < static_cast<std::size_t>(Party::Roles); ++panel)
    {
        this->battleRoles[panel].SetOutline(0);
        this->battleHud.portraitHighlight[panel] = 0;
    }

    // 融合 without a standing escort keeps the aim past the roles (aimTarget 11); the original marks a unit past the
    // role table (deviations.md).
    if (static_cast<u32>(battle.aimTarget - 1) < this->battleRoles.size())
    {
        this->battleRoles[static_cast<std::size_t>(battle.aimTarget - 1)].SetOutline(1);
    }

    battle.choiceReady = 1;
    battle.unk5777F0 = 1;
}

// The aim through the standing enemies by `step` (inline in MenuUp and MenuDown): enemyOrder stepped (wrapping) past
// the defeated, the shadow of the aimed enemy into `rect`, the enemies unmarked and the aimed one marked.
void Game::AimEnemyStep(int step, UnitRect& rect)
{
    BattleState& battle = this->battleState;
    StepWrapped(battle.orderStep, step, static_cast<i32>(battle.enemyCount));
    int tries = 0;

    for (battle.actingEnemy = battle.enemyOrder[static_cast<std::size_t>(battle.orderStep - 1)];
         this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated();
         battle.actingEnemy = battle.enemyOrder[static_cast<std::size_t>(battle.orderStep - 1)])
    {
        StepWrapped(battle.orderStep, step, static_cast<i32>(battle.enemyCount));

        // The original loops for ever when every enemy is down.
        if (++tries > BattleState::Enemies)
        {
            Hang();
        }
    }

    this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].GetShadowRect(this->battleServices, rect);

    for (u32 enemy = 0; enemy < battle.enemyCount; ++enemy)
    {
        this->battleEnemies[enemy].SetOutline(0);
    }

    this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].SetOutline(1);
    battle.choiceReady = 1;
    battle.unk5777F0 = 1;
    battle.aimTarget = battle.actingEnemy + 1;
}

// Battle state 9 of MenuUp and MenuDown (swd3e, inline in each): the talisman ghost's target (鎖定目標) steps through
// the standing enemies as the aim does, and the pointer goes to the middle of its shadow.
void Game::AimGhostStep(int step)
{
    BattleState& battle = this->battleState;
    UnitRect rect;
    this->AimEnemyStep(step, rect);
    battle.aiTarget = battle.aimTarget;
    battle.ghostAimStepped = 1;
    this->input.SetMousePosition(rect.x + (rect.width >> 1), rect.y + (rect.height >> 1));
}

// swd3e.exe 0x00471E80: the battle menu of a frame (not in battle state 0x67; without a current unit only in the auto
// battle). A current role that may not choose (Confused) acts by chance at once (RandomRoleAct); another opens the
// menu. By battle state: 1 the command menu (the role that took 蓄勁 sees its charge panel until it holds ailment
// 0x200), 2, 4, 8, 0x1B, 0x1E, 0x29 and 0x50 the lists (2, 0x1B and 0x50 with a scroll bar past seven rows), 3 the aim
// pointers, 5 and 0xA the 佈置護駕 panels, 6 the retreat, 7 the 控制 menu, 9 the ghost's target.
void Game::DrawBattleMenu()
{
    constexpr u32 kChargeEndsAilment = 0x200;  // the ailment that ends 蓄勁 (DrawBattleMenu)
    constexpr int kChargePanelX = 0x32;
    constexpr int kListX = 0xE0;
    constexpr int kListY = 0x7E;
    constexpr int kSpellListX = 0xE8;
    constexpr int kSpellListY = 0x86;
    constexpr i32 kListGrown = 7;
    constexpr i32 kListOpened = 0xA;
    constexpr u16 kListScrollBar = 0x232A;
    constexpr int kSpellScrollX = 0x190;
    constexpr int kThrowScrollX = 0x192;
    constexpr int kListScrollY = 0x9E;
    constexpr int kListScrollRows = 4;
    constexpr int kEscortListX = 0xC4;
    constexpr int kEscortListY = 0xCE;
    constexpr int kControlMenuX = 0xC;
    constexpr int kControlMenuY = 8;

    BattleState& battle = this->battleState;
    BattleHud& hud = this->battleHud;

    if (battle.result == BattleState::BattleLost || (battle.currentUnit == 0 && battle.autoBattle != 1))
    {
        return;
    }

    i32 unit = battle.currentUnit;

    if (battle.currentUnit != 0)
    {
        if (this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)].Confused() ==
            1)
        {
            this->RandomRoleAct(battle.currentUnit);
            unit = 0;
            battle.currentUnit = 0;
        }
        else if (battle.result == 0 && !battle.activeTime)
        {
            // The rebuild (deviations.md): with the active time battle the role waits on the panel until the confirm
            // key opens its menu (ConfirmKey), the battle going on meanwhile.
            battle.result = BattleState::MenuState;
        }
    }

    battle.panelWaiting = 1;

    auto listDrawn = [&battle]
    {
        battle.turnPending = 1;
        battle.battleBusy = 1;
    };

    auto scrollBar = [&battle, &hud](i32 count, i32 first, int x)
    {
        hud.scrollCount = count;
        hud.scrollFirst = first;

        if (count > BattleState::ListRowsShown)
        {
            hud.DrawScrollBar(
                kListScrollBar,
                x,
                kListScrollY,
                kListScrollRows,
                battle.thumbDragOffset,
                battle.pressedScrollPart
            );
        }
    };

    switch (battle.result)
    {
        case BattleState::MenuState:
            if (unit == 0)
            {
                return;
            }

            if (battle.chargingRole != -1 && unit == battle.chargingRole)
            {
                if (this->battleRoles[static_cast<std::size_t>(unit - BattleState::FirstRoleUnit)].HasEffectBits(
                        kChargeEndsAilment
                    ) != 1)
                {
                    this->DrawChargePanel(battle.menuX + kChargePanelX, battle.menuY, battle.menuCommand);
                    battle.menuGrow = BattleState::MenuOpened;
                    return;
                }

                battle.chargingRole = -1;
            }

            this->DrawCommandPanel(unit - BattleState::FirstRoleUnit);
            return;

        case BattleState::ListState2:
            battle.unk5772C4 = 1;
            this->DrawListTabs(kListX, kListY);

            if (battle.menuGrow == kListGrown && battle.listPanelFrames == kListOpened)
            {
                this->DrawSpellList(kSpellListX, kSpellListY, battle.pageListRow, battle.listScroll);
                scrollBar(static_cast<i8>(battle.listEntries), battle.listScroll, kSpellScrollX);
            }

            listDrawn();
            return;

        case BattleState::TargetState:
            this->DrawAimPointers();
            return;

        case BattleState::ListState4:
            battle.unk5772C4 = 1;
            this->DrawItemList(kListX, kListY, battle.roleListRow, battle.roleListScroll);
            listDrawn();
            return;

        case BattleState::WaitState5:
            this->DrawEscortList(kEscortListX, kEscortListY);
            return;

        case BattleState::LeaveState:
            if (battle.roleActing == 0 && battle.hitsAllRoles == 0)
            {
                battle.retreat |= BattleState::RetreatMark;
                battle.result = 0;
                battle.currentUnit = 0;
                battle.battleBusy = 1;
                battle.turnPending = 1;
            }

            return;

        case BattleState::TalkState:
            this->DrawControlMenu(battle.menuX + kControlMenuX, battle.menuY + kControlMenuY, battle.controlCursor);
            listDrawn();
            return;

        case BattleState::SkillListState:
            battle.unk5772C4 = 1;
            this->DrawSpecialList(kListX, kListY, battle.specialRow);
            listDrawn();
            return;

        case BattleState::TurnState9:
            this->DrawGhostAimPointer();
            return;

        case BattleState::WaitStateA:
            this->DrawEscortFusionList(kEscortListX, kEscortListY);
            return;

        case BattleState::ListState1B:
            battle.unk5772C4 = 1;
            this->DrawThrowList(kListX, kListY, battle.roleListRow, battle.roleListScroll);
            scrollBar(battle.roleListEntries, battle.roleListScroll, kThrowScrollX);
            listDrawn();
            return;

        case BattleState::WaitState1E:
            battle.unk5772C4 = 1;
            this->DrawRefineList(kListX, kListY, battle.roleListRow);
            listDrawn();
            return;

        case BattleState::WaitState29:
            battle.unk5772C4 = 1;
            this->DrawTitledItemList(
                kListX,
                kListY,
                battle.roleListRow,
                battle.roleListScroll,
                BattleState::FuseCategory,
                BattleState::AccessoryCommandNames[BattleState::FuseCommand - BattleState::FirstAccessoryCommand]
            );
            listDrawn();
            return;

        case BattleState::WaitState50:
            battle.unk5772C4 = 1;
            this->DrawTitledItemList(
                kListX,
                kListY,
                battle.roleListRow,
                battle.roleListScroll,
                BattleState::BaitCategory,
                BattleState::RefineOptionNames[BattleState::BaitOption - 1]
            );
            scrollBar(battle.roleListEntries, battle.roleListScroll, kThrowScrollX);
            listDrawn();
            return;

        default:
            return;
    }
}

// Battle state 9 of DrawBattleMenu (swd3e, inline in the original): unless the pointer moved, the first standing
// enemy is aimed at (as the ghost's target too) and marked, with the pointer over it and the name tag.
void Game::DrawGhostAimPointer()
{
    BattleState& battle = this->battleState;

    // The rebuild (deviations.md): with the active time battle the aim does not stop the battle, as in swd32.
    if (!battle.activeTime)
    {
        battle.battleBusy = 1;
        battle.turnPending = 1;
    }

    this->mediumFont.SetAdvance(TextFont::DefaultGlyphSize);

    // The rebuild (deviations.md): with the keyboard in use the aim MenuUp / MenuDown stepped stays (in the original
    // the pointer moved over it takes the battle to the mouse mode, where the pointer shows the aim).
    if (battle.ghostAimStepped == 0 || !this->input.KeyboardInUse())
    {
        battle.actingEnemy = 0;
    }

    if (battle.mouseMode == 0)
    {
        // The original searches past the enemies when every one is down (deviations.md): the search ends there.
        while (battle.actingEnemy < static_cast<i32>(battle.enemyCount) - 1 &&
               this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
        {
            ++battle.actingEnemy;
        }

        battle.choiceReady = 1;
        battle.readY = 0;
        battle.readX = 0;
        BattleEnemy& enemy = this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)];
        enemy.SetOutline(1);
        UnitRect rect;
        enemy.GetShadowRect(this->battleServices, rect);
        enemy.GetOffset(battle.readX, battle.readY);
        battle.aimTarget = battle.actingEnemy + 1;
        battle.aiTarget = battle.actingEnemy + 1;
        this->battleHud
            .DrawSlotAnimation(BattleState::TurnPointer, 0, rect.x + (rect.width >> 1), rect.y + (rect.height >> 1));
    }

    if (battle.choiceReady == 1)
    {
        this->DrawTargetTag(kTargetTagX, kTargetTagY);
    }
}

// Battle state 1 of DrawBattleMenu (inline in the original): the tall gauge grows for six frames (menuGrow) from
// the pointer, then the name of party role nameIndex (the role whose panel it is, or the step of the panel handed
// on) and the command menu.
void Game::DrawCommandPanel(i32 nameIndex)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawCommandPanelAdvance(nameIndex, scene);
    scene.Show(this->battleServices);
}

// Battle state 3 of DrawBattleMenu (inline in the original). Aiming at every unit (unk577284), a pointer over each
// role standing that is not the ghost (for a command at the party) or each enemy standing (the rebuild: at its
// middle). Otherwise a defeated aimed enemy passes the aim on through enemyOrder (state 1 when none stands), and the
// pointer marks the aimed role or enemy (turnPointer 0: the refusing pointer; 煉妖 and 誘餌 refuse an enemy not a small
// machine), with the name tag while choiceReady.
void Game::DrawAimPointers()
{
    constexpr int kRoleAimDrop = 0xA;

    BattleState& battle = this->battleState;
    BattleHud& hud = this->battleHud;

    // The rebuild (deviations.md): with the active time battle the aim does not stop the battle, as in swd32.
    if (!battle.activeTime)
    {
        battle.turnPending = 1;
        battle.battleBusy = 1;
    }

    this->mediumFont.SetAdvance(TextFont::DefaultGlyphSize);

    // Without a current unit (the auto battle) the original reads the order before the first: taken as aiming at
    // the enemies.
    const bool atParty =
        battle.currentUnit >= BattleState::FirstRoleUnit &&
        battle.pendingOrders[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)].atParty != 0;
    UnitRect rect;

    if (battle.unk577284 == 1)
    {
        if (atParty)
        {
            for (u32 index = 0; index < battle.roleCount; ++index)
            {
                BattleRole& role = this->battleRoles[index];

                if (role.AutoControl() != 1 && role.GuestControl() != 1 && role.Ghost() != 1 &&
                    role.MarkedDefeated() == 0)
                {
                    role.GetShadowRect(this->battleServices, rect);
                    role.SetOutline(1);
                    hud.DrawSlotAnimation(
                        BattleState::TurnPointer,
                        static_cast<int>(index),
                        rect.x + (rect.width >> 1),
                        rect.y + (rect.height >> 1)
                    );
                }
            }

            return;
        }

        for (u32 index = 0; index < battle.enemyCount; ++index)
        {
            BattleEnemy& enemy = this->battleEnemies[index];

            if (enemy.IsDefeated())
            {
                continue;
            }

            enemy.GetShadowRect(this->battleServices, rect);
            enemy.SetOutline(1);
            enemy.GetOffset(battle.readX, battle.readY);
            // The original draws the pointer at the enemy's anchor when it has one, off the enemy for some (below a
            // floating one); the rebuild draws it at the middle as for a single enemy (deviations.md).
            hud.DrawSlotAnimation(
                BattleState::TurnPointer,
                static_cast<int>(index),
                rect.x + (rect.width >> 1),
                rect.y + (rect.height >> 1)
            );
        }

        return;
    }

    if (!atParty && this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
    {
        u32 tries = 0;

        while (true)
        {
            if (++battle.orderStep > static_cast<i32>(battle.enemyCount))
            {
                battle.orderStep = 1;
            }

            battle.actingEnemy = battle.enemyOrder[static_cast<std::size_t>(battle.orderStep - 1)];
            battle.aimTarget = battle.actingEnemy + 1;

            if (++tries >= battle.enemyCount)
            {
                battle.result = BattleState::MenuState;
                break;
            }

            if (!this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
            {
                break;
            }
        }
    }

    if (battle.aimTarget == -1)
    {
        return;
    }

    if (battle.mouseMode == 0)
    {
        battle.readY = 0;
        battle.readX = 0;

        if (atParty)
        {
            const auto aimed = static_cast<std::size_t>(battle.aimTarget - 1);

            if (aimed < this->battleRoles.size())
            {
                BattleRole& role = this->battleRoles[aimed];
                role.GetShadowRect(this->battleServices, rect);
                role.GetOffset(battle.readX, battle.readY);
                role.SetOutline(1);
                battle.readY = static_cast<u16>(battle.readY + kRoleAimDrop);
            }
        }
        else
        {
            BattleEnemy& enemy = this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)];
            enemy.SetOutline(1);
            enemy.GetShadowRect(this->battleServices, rect);
            enemy.GetOffset(battle.readX, battle.readY);
            battle.aimTarget = battle.actingEnemy + 1;

            if (battle.menuCommand == BattleState::RefineMenuCommand || battle.menuCommand == BattleState::WaitState50)
            {
                // The rebuild (deviations.md): with [game] free_creatures every enemy may be taken.
                battle.turnPointer = this->config.freeCreatures || enemy.IsAbsorbable() ? 1 : 0;
            }
        }

        hud.DrawSlotAnimation(
            battle.turnPointer == 0 ? BattleState::NoTurnPointer : BattleState::TurnPointer,
            0,
            rect.x + (rect.width >> 1),
            rect.y + (rect.height >> 1)
        );
    }

    if (battle.choiceReady == 1)
    {
        this->DrawTargetTag(kTargetTagX, kTargetTagY);
    }
}

}  // namespace swd3e
