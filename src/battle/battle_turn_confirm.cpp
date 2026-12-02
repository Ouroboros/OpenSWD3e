#include <array>

#include "battle/smooth/smooth_turn.h"
#include "game/game.h"
#include "platform/display.h"

namespace swd3e
{

namespace
{

constexpr i16 kNoticeFrames = 0x14;

constexpr int kNoticeFlags = BattleMessage::BlackBar | BattleMessage::Centered;  // 0x40000002

constexpr std::u8string_view kNoEscortToFuse = u8"沒有護駕,不能融合!!";  // 0x004BF5C4

constexpr u16 kNoObjectKind = 0xFFFF;

constexpr i32 kEscortOrder = 0xF;

constexpr i16 kEscortX = 0x177;  // swd3e: the place of a called escort and of the first row

constexpr i16 kFirstEscortY = 0xC8;

}  // namespace

// swd3e.exe 0x0046F920: the confirm key of the battle menu (while panelWaiting), by battle state: 1 takes the menu
// command or an open choice; 2, 4, 8, 0x1B, 0x1E, 0x29 (融合) and 0x50 (誘餌) take a list entry; 3 takes the aimed
// unit and ends the role's choice; 5 places an escort, 0xA fuses with one; 7 answers the talk; 9 locks the ghost on
// the aimed enemy; 0x62..0x71 step the end of the battle (the messages wait out endFrames frames); 0xC8 closes the
// menu.
void Game::MenuConfirm()
{
    BattleState& battle = this->battleState;

    if (battle.panelWaiting != 1)
    {
        return;
    }

    battle.unk5772AC = 0;

    switch (battle.result)
    {
        case BattleState::MenuState:
            this->ConfirmCommand();
            return;

        case BattleState::ListState2:
            this->ConfirmSpell();
            return;

        case BattleState::TargetState:
            this->ConfirmTarget();
            return;

        case BattleState::ListState4:
            this->ConfirmItem();
            return;

        case BattleState::WaitState5:
            this->ConfirmEscort();
            return;

        case BattleState::TalkState:
            this->ConfirmTalk();
            return;

        case BattleState::SkillListState:
            this->ConfirmSpecial();
            return;

        case BattleState::ListState1B:
            this->ConfirmThrow();
            return;

        case BattleState::WaitState1E:
            this->ConfirmRefine();
            return;

        case BattleState::TurnState9:
            this->ConfirmGhostTarget();
            return;

        case BattleState::WaitStateA:
            this->ConfirmFusePlace();
            return;

        case BattleState::WaitState29:
            this->ConfirmFuse();
            return;

        case BattleState::WaitState50:
            this->ConfirmBait();
            return;

        default:
            this->ConfirmEnd();
            return;
    }
}

// The order of the current role as its command sets it (inline in MenuConfirm, 0x0046F920): the speed of its act, the
// act's flag 1 (unk5772F0 and the order's unk08); 1 when the act's flag 0 is set (the command aims at the party).
bool Game::PrepareOrder()
{
    BattleState& battle = this->battleState;
    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    BattleRole& role = this->battleRoles[unit];
    PendingOrder& order = battle.pendingOrders[unit];
    order.actSpeed = static_cast<u16>(role.ActSpeed());
    order.unk0E = 0;
    battle.unk5772F0 = 0;

    if (role.AllAtOnce() == 1)
    {
        battle.unk5772F0 = 1;
        order.allAtOnce = 1;
    }

    battle.unk577284 = 0;
    return role.TargetsAll() == 1;
}

// The aim at the party of a chosen command (inline in states 2 and 4 of MenuConfirm, 0x0046F920): fewer than
// four party roles (an unsigned count) aim at the role itself (marked, unless the pointer aims), otherwise the next
// role in RoleCycle.
void Game::AimAtParty()
{
    BattleState& battle = this->battleState;
    const u32 partyRoles = battle.roleCount - battle.escortCount - battle.guestCount;

    // An unsigned compare (0x00470461, 0x00470D0E).
    if (partyRoles >= static_cast<u32>(Party::Roles))
    {
        this->NextRoleTurn();
        return;
    }

    battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);

    if (battle.mouseMode == 0)
    {
        BattleRole& role = this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
        role.SetOutline(1);
        UnitRect rect;
        role.GetShadowRect(this->battleServices, rect);
        battle.choiceReady = 1;
    }
}

// Battle state 3 opened from a list (inline in MenuConfirm, 0x0046F920): the panels closed and the confirm held.
void Game::OpenTargets()
{
    BattleState& battle = this->battleState;
    battle.result = BattleState::TargetState;
    battle.listPanelFrames = 0;
    battle.menuGrow = 0;
    battle.listRows = BattleState::OpenListRows;
    this->controls.PressConfirm();
}

// The end of a role's choice (inline in MenuConfirm, 0x0046F920): the choosing role becomes turnUnit and the menu
// closes.
void Game::EndChoice()
{
    BattleState& battle = this->battleState;
    battle.turnUnit = battle.currentUnit;
    battle.commandNames = {};
    battle.currentUnit = 0;
    battle.unk57725C = 1;
    battle.result = 0;
    battle.choiceReady = 0;
    battle.listedCommands = 0;
}

// Battle state 1 of MenuConfirm (once the menu has opened, menuGrow at least 6). An open choice takes its row: an
// order of the ghost (鎖定目標: state 9 aims it), a 煉妖 choice (收化 aims at an enemy, keeping the choices shown;
// 誘餌 opens state 0x50), an element of 改變 (the role acts at once). Otherwise a disabled command refuses (the role
// that took 蓄勁 may still take its second one); the command (a listed one its kind; for the role that took 蓄勁 the
// first goes on gathering while its treasure's experience allows, the second attacks) opens its list or choice, aims,
// or acts at once. The panels close unless a choice opened.
void Game::ConfirmCommand()
{
    constexpr i32 kFirstAccessoryMenuCommand = 6;
    constexpr int kListPointerX = 0x108;
    constexpr int kListPointerY = 0xB0;
    constexpr int kListMouseX = 0xF0;
    constexpr int kListMouseY = 0xC6;
    constexpr i32 kAimedCommand17 = 0x17;
    constexpr i32 kAimedCommand1D = 0x1D;
    constexpr i32 kAimedCommand1F = 0x1F;
    constexpr i32 kAimedCommand21 = 0x21;
    constexpr i32 kAimedCommand25 = 0x25;      // swd3e
    constexpr i32 kChangeCommand = 0x26;       // 改變: the elements choice, then the role acts at once (swd3e)
    constexpr i32 kLockOrder = 8;              // 鎖定目標, the last order of the ghost: its target is aimed (state 9)
    constexpr i32 kCaptureOption = 1;          // 收化, the first 煉妖 choice: aims at an enemy
    constexpr i32 kRefineOptionsSlide = 0x50;  // the menu slides of the choices
    constexpr i32 kGhostOrdersSlide = 0x64;
    constexpr i32 kElementsSlide = 0x32;
    static constexpr std::u8string_view kGatherRefused = u8"法寶經驗不足,無法繼續蓄勁!!";  // 0x004BF5E8
    constexpr i32 kSelfCommand = 0x16;
    constexpr i32 kControlMark = 0x10;
    constexpr i32 kStealCommand = 0x1A;
    constexpr i32 kOnceCommand1C = 0x1C;
    constexpr i32 kOnceCommand20 = 0x20;
    constexpr i32 kOnceCommand22 = 0x22;
    constexpr i32 kOnceCommand23 = 0x23;
    constexpr i32 kOnceCommand24 = 0x24;

    BattleState& battle = this->battleState;

    if (battle.choiceReady == 0 || battle.menuGrow < BattleState::MenuOpened)
    {
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    BattleRole& role = this->battleRoles[unit];

    if (battle.ghostOrdersOpen == 1)
    {
        battle.ghostLockTarget = 0;

        if (battle.ghostOrderRow == kLockOrder)
        {
            battle.result = BattleState::TurnState9;
            battle.ghostAimStepped = 0;
        }
        else
        {
            this->battleRoles[static_cast<std::size_t>(battle.ghostSlot)].SetGhostOrder(battle.ghostOrderRow);
        }

        battle.ghostOrdersOpen = 0;
        battle.menuCommand = BattleState::GhostMenuEntry;
        return;
    }

    if (battle.refineOptionsOpen == 1)
    {
        if (battle.refineOptionRow == kCaptureOption)
        {
            battle.result = BattleState::TargetState;
            battle.refineOptionsOpen = BattleState::RefineOptionTaken;
        }
        else if (battle.refineOptionRow == BattleState::BaitOption)
        {
            battle.result = BattleState::WaitState50;
            battle.refineOptionsOpen = BattleState::RefineOptionTaken;
            return;
        }
    }

    if (battle.elementsOpen == 1)
    {
        role.SetElement(this->ProficiencyList(), static_cast<i8>(battle.elementRow));
        battle.turnCommand = kChangeCommand;
        battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = kChangeCommand;
        role.SetTarget(1);
        battle.unk57725C = 1;
        battle.turnUnit = battle.currentUnit;
        battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
        battle.currentUnit = 0;
        battle.commandNames = {};
        battle.pendingOrders[unit].atParty = 1;
        battle.result = 0;
        battle.elementsOpen = 0;
        battle.choiceReady = 0;
        battle.listedCommands = 0;
        return;
    }

    i32 command = battle.menuCommand;
    const bool charging = battle.chargingRole == battle.currentUnit;

    // Commands past the table read the bytes beside it in the original (deviations.md): taken as disabled.
    const auto at = static_cast<std::size_t>(command - 1);
    const bool enabled = command >= 1 && at < battle.commandEnabled.size() && battle.commandEnabled[at] != 0;

    if (!enabled && (!charging || command == BattleState::AttackCommand))
    {
        this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
        return;
    }

    battle.choiceReady = 0;
    battle.unk577284 = 0;
    battle.unk5772F0 = 0;
    battle.unk5777F0 = 1;
    battle.listReturnCommand = command;

    if (command >= kFirstAccessoryMenuCommand && battle.MenuKind(command) != 0)
    {
        command = battle.MenuKind(command);
        battle.menuCommand = command;
    }

    if (charging)
    {
        if (command == BattleState::AttackCommand)
        {
            if (!role.ChargeBelowProficiency(this->ProficiencyList()))
            {
                this->battleMessages
                    .Add(BattleState::NoticeX, BattleState::NoticeY, kNoticeFrames, kGatherRefused, kNoticeFlags);
                this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
                return;
            }

            command = BattleState::GatherCommand;
            battle.menuCommand = command;
        }
        else if (command == BattleState::SpellCommand)
        {
            command = BattleState::AttackCommand;
            battle.menuCommand = command;
        }
    }

    auto aimedEnemy = [&battle]
    {
        return battle.enemyOrder[static_cast<std::size_t>(battle.orderStep - 1)];
    };

    auto openList = [this, &battle, &aimedEnemy](i32 state)
    {
        battle.result = state;
        battle.choiceReady = 1;
        this->display.WarpPointer(kListPointerX, kListPointerY);
        battle.actingEnemy = aimedEnemy();
        this->input.SetMousePosition(kListMouseX, kListMouseY);
    };

    auto actAtOnce = [this, &battle, &role, unit](i32 order)
    {
        battle.turnCommand = order;
        battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = order;
        role.SetTarget(1);
        battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
        battle.pendingOrders[unit].atParty = 1;
        this->EndChoice();
    };

    switch (command)
    {
        case BattleState::AttackCommand:
            battle.result = BattleState::TargetState;
            battle.actingEnemy = aimedEnemy();
            break;

        case BattleState::SpellCommand:
            battle.listPanelFrames = 0;
            battle.menuGrow = 0;
            battle.listRows = BattleState::OpenListRows;
            battle.listScroll = 0;
            openList(BattleState::ListState2);
            break;

        case BattleState::ItemCommand:
            battle.roleListRow = 1;
            battle.roleListScroll = 0;
            openList(BattleState::ListState4);
            break;

        case BattleState::SkillCommand:
            battle.specialRow = 1;
            openList(BattleState::SkillListState);
            break;

        case BattleState::GuardCommand:
            battle.turnCommand = command;
            battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = command;
            role.ResetAfterGuard();
            role.SetTarget(1);
            battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
            battle.pendingOrders[unit].atParty = 1;
            this->EndChoice();
            break;

        case BattleState::RefineMenuCommand:
            battle.refineOptionsOpen = 1;
            battle.refineOptionRow = 1;
            battle.menuSlide = kRefineOptionsSlide;
            break;

        case BattleState::GhostMenuEntry:
            battle.ghostOrdersOpen = 1;
            battle.ghostOrderRow = this->battleRoles[static_cast<std::size_t>(battle.ghostSlot)].GhostOrder();
            battle.menuSlide = kGhostOrdersSlide;
            break;

        case BattleState::LeaveCommand:
            battle.turnUnit = battle.currentUnit;
            battle.currentUnit = 0;
            battle.result = BattleState::LeaveState;
            break;

        case BattleState::AimedCommand15:
        case kAimedCommand17:
        case kAimedCommand1D:
        case kAimedCommand1F:
        case kAimedCommand21:
        case kAimedCommand25:
            battle.result = BattleState::TargetState;
            break;

        case kSelfCommand:
        case BattleState::GroupAttackCommand:
            battle.result = BattleState::TargetState;
            battle.choiceReady = 1;
            battle.unk577284 = 1;
            break;

        case BattleState::ControlCommand:
            battle.unk576F9C |= kControlMark;
            battle.result = BattleState::TargetState;
            break;

        case kStealCommand:
            battle.result = BattleState::TargetState;
            battle.timingPress = 0;
            break;

        case BattleState::ListState1B:
            battle.result = BattleState::ListState1B;
            battle.roleListRow = 1;
            battle.roleListScroll = 0;
            this->input.SetMousePosition(kListMouseX, kListMouseY);
            break;

        case kOnceCommand1C:
        case kOnceCommand20:
        case kOnceCommand22:
        case kOnceCommand23:
        case kOnceCommand24:
            actAtOnce(command);
            break;

        case BattleState::WaitState1E:
            battle.result = BattleState::WaitState1E;
            battle.roleListRow = 1;
            this->input.SetMousePosition(kListMouseX, kListMouseY);
            break;

        case kChangeCommand:
            battle.elementsOpen = 1;
            battle.menuCommand = battle.listReturnCommand;
            battle.elementRow = 1;
            battle.menuSlide = kElementsSlide;
            break;

        case BattleState::GatherCommand:
            battle.chargingRole = battle.currentUnit;
            actAtOnce(command);
            break;

        case BattleState::StrikeBackCommand:
            battle.turnCommand = command;
            battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = command;

            if (this->battleHud.meterShown != 0)
            {
                battle.result = BattleState::TargetState;
            }
            else
            {
                role.SetTarget(1);
                battle.meterRole = battle.currentUnit;
                battle.turnUnit = battle.currentUnit;
                battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
                battle.currentUnit = 0;
                battle.unk57725C = 1;
                battle.pendingOrders[unit].atParty = 1;
                battle.result = 0;
                battle.choiceReady = 0;
            }

            battle.listedCommands = 0;
            battle.commandNames = {};
            break;

        case BattleState::FuseCommand:
            battle.result = BattleState::WaitState29;
            battle.roleListRow = 1;
            battle.menuSlide = BattleState::ListSlideStart;
            this->input.SetMousePosition(kListMouseX, kListMouseY);
            break;

        default:
            break;
    }

    if (battle.mouseMode == 0 && battle.result == BattleState::TargetState)
    {
        this->NextEnemyTurn();
    }

    this->controls.PressConfirm();

    if (battle.menuCommand != BattleState::GhostMenuEntry && battle.menuCommand != BattleState::RefineMenuCommand &&
        battle.elementsOpen != 1)
    {
        battle.listRows = BattleState::OpenListRows;
        battle.listPanelFrames = 0;
        battle.menuGrow = 0;
    }
}

// Battle state 2 of MenuConfirm: a page tab under the pointer opens its page; otherwise the chosen spell (affordable)
// becomes the command and its target is chosen: the party (a spell of the act's flag 0 aims at the whole party),
// or the enemies.
void Game::ConfirmSpell()
{
    BattleState& battle = this->battleState;

    if (battle.hoverPageTab != -1)
    {
        battle.listPage = battle.hoverPageTab;
        battle.hoverPageTab = -1;
        battle.pageListRow = 1;
        battle.listScroll = 0;
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
        return;
    }

    if (battle.choiceReady == 0)
    {
        return;
    }

    battle.choiceReady = 0;

    if (battle.pressedScrollPart != 0 || battle.hoverScrollPart != 0 || battle.specialCursor == 0 ||
        battle.currentUnit == 0)
    {
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    BattleRole& role = this->battleRoles[unit];

    if (role.CanPaySkill(this->battleServices, battle.listPage, battle.specialCursor) == 0)
    {
        return;
    }

    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const u16 kind = role.SelectSkill(this->database, battle.listPage, 0, battle.specialCursor, act);
    battle.usedItemActs[unit] = static_cast<i32>(act);
    PendingOrder& order = battle.pendingOrders[unit];

    const bool aimsEnemies = this->PrepareOrder();
    battle.transfersDamage = role.CommandTransfersDamage() == 1 ? 1 : 0;

    if (aimsEnemies)
    {
        battle.unk577284 = 1;
        battle.choiceReady = 1;
        battle.aimTarget = static_cast<i32>(battle.enemyCount);

        if (battle.listPage == BattleState::HealPage || kind == 0)
        {
            battle.gathersParty = 1;
            order.atParty = 1;
        }

        this->OpenTargets();
        return;
    }

    if (battle.listPage != 0)
    {
        order.atParty = kind == 0 ? 1 : 0;

        if (battle.transfersDamage == 1)
        {
            order.atParty = 0;
        }

        if (order.atParty == 1)
        {
            this->AimAtParty();
            this->OpenTargets();
            return;
        }
    }

    if (battle.mouseMode == 0)
    {
        this->NextEnemyTurn();
    }

    this->OpenTargets();
}

// Battle state 3 of MenuConfirm: the aimed unit taken (kept as aiTarget; refused with 煉妖 and state 0x50 while
// turnPointer is off): an CommandTransfersDamage skill turns on the role itself, its enemy kept in transferTarget; the
// order is the menu command, the role's choice ends (蓄勁 and, once the meter is gone, 逆攻 no longer the role's), the
// party's hits on the aimed enemy (on each standing enemy for a whole side) counted, every unit unmarked and the lists
// reset, the command back on 1. Command 0x1E throws the chosen object (state 0xD when it lands, a talisman paper back
// otherwise); a skill takes its stamina; 奇術 fills the cast countdown; the auto battle remembers the aim.
void Game::ConfirmTarget()
{
    constexpr i32 kThrowOrder = 0xD;

    BattleState& battle = this->battleState;

    if (battle.aimTarget == -1 || (battle.currentUnit == 0 && battle.autoBattle == 0))
    {
        return;
    }

    // In the auto battle without a current unit the original works on the role 20 before the first and its order
    // before the orders: those calls and accesses are left out, the rest done.
    auto roleOf = [this](i32 unitNumber) -> BattleRole*
    {
        return unitNumber >= BattleState::FirstRoleUnit
                   ? &this->battleRoles[static_cast<std::size_t>(unitNumber - BattleState::FirstRoleUnit)]
                   : nullptr;
    };

    auto orderOf = [&battle](i32 unitNumber) -> PendingOrder*
    {
        return unitNumber >= BattleState::FirstRoleUnit
                   ? &battle.pendingOrders[static_cast<std::size_t>(unitNumber - BattleState::FirstRoleUnit)]
                   : nullptr;
    };

    battle.aiTarget = battle.aimTarget;
    PendingOrder* order = orderOf(battle.currentUnit);

    if (order != nullptr && order->atParty == 1)
    {
        battle.orderStep = 1;
    }

    if ((battle.menuCommand == BattleState::RefineMenuCommand || battle.menuCommand == BattleState::WaitState50) &&
        battle.turnPointer == 0)
    {
        this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
        return;
    }

    if (battle.choiceReady == 0)
    {
        battle.choiceReady = battle.mouseMode == 0 ? 1 : 0;
        return;
    }

    if (battle.transfersDamage == 1)
    {
        if (order != nullptr)
        {
            order->atParty = 1;
        }

        if (BattleRole* aiming = roleOf(battle.currentUnit); aiming != nullptr)
        {
            aiming->SetTransferTarget(static_cast<i16>(battle.aimTarget - 1));
        }

        battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
    }

    battle.transfersDamage = 0;

    // The rebuild's auto combo (deviations.md): an attack aimed in the auto battle by a role that can use 連擊 (the
    // aim may have been opened by the auto battle's key before the role's turn came).
    if (battle.autoBattle == 1 && battle.menuCommand == 1)
    {
        battle.menuCommand = this->AutoAttackCommand(battle.currentUnit);

        if (battle.menuCommand == BattleState::GroupAttackCommand)
        {
            battle.unk577284 = 1;
        }
    }

    const i32 chooser = battle.currentUnit;
    battle.turnCommand = battle.menuCommand;
    battle.turnTaken[static_cast<std::size_t>(chooser)] = battle.menuCommand;
    battle.turnUnit = chooser;
    battle.currentUnit = 0;

    if (battle.chargingRole == chooser)
    {
        battle.chargingRole = -1;
    }

    if (battle.meterRole == chooser && this->battleHud.meterShown == 0)
    {
        battle.meterRole = -1;
    }

    battle.unk57725C = 1;
    BattleRole* role = roleOf(battle.turnUnit);
    order = orderOf(battle.turnUnit);

    if (role != nullptr)
    {
        role->SetTarget(1);
    }

    const i32 targetsAll = battle.unk577284;
    battle.result = 0;
    battle.mouseMode = 0;
    battle.choiceReady = 0;

    if (targetsAll == 1)
    {
        if (order != nullptr)
        {
            order->targetsAll = 1;
            order->targetCount = 0;
        }

        battle.turnTaken[static_cast<std::size_t>(battle.turnUnit)] = battle.turnCommand;
    }

    if (order != nullptr && order->atParty == 0)
    {
        if (targetsAll == 1)
        {
            for (u32 enemy = 0; enemy < battle.enemyCount; ++enemy)
            {
                if (!this->battleEnemies[enemy].IsDefeated())
                {
                    ++battle.enemyHits[enemy];
                }
            }
        }
        else
        {
            ++battle.enemyHits[static_cast<std::size_t>(battle.aimTarget - 1)];
        }
    }

    if (battle.menuCommand == BattleState::WaitState1E)
    {
        battle.turnCommand = BattleState::ItemCommand;
        battle.turnTaken[static_cast<std::size_t>(battle.turnUnit)] = BattleState::ItemCommand;

        if (role != nullptr)
        {
            role->UseSelectedItem(battle.listRole);
        }

        if (role != nullptr && role->CommandThrows() == 1)
        {
            battle.turnCommand = kThrowOrder;
            battle.unk577320 = 1;
            battle.turnTaken[static_cast<std::size_t>(battle.turnUnit)] = kThrowOrder;
            ++battle.thrownCount;
        }
        else
        {
            AddOneItem(this->party.inventory, BattleRole::ThrownObject, 0, this->database);
        }
    }
    else if (battle.turnCommand == BattleState::SkillCommand && role != nullptr)
    {
        role->TakeMagicCommand();
    }

    if (battle.menuCommand == BattleState::ListState1B || battle.menuCommand == BattleState::WaitState50)
    {
        battle.roleListRow = 1;
        battle.roleListScroll = 0;
    }

    battle.refineOptionsOpen = 0;

    for (u32 index = 0; index < battle.enemyCount; ++index)
    {
        this->battleEnemies[index].SetOutline(0);
    }

    for (std::size_t panel = 0; panel < static_cast<std::size_t>(Party::Roles); ++panel)
    {
        this->battleRoles[panel].SetOutline(0);
        this->battleHud.portraitHighlight[panel] = 0;
    }

    battle.listPanelFrames = 0;
    battle.menuGrow = 0;
    this->battleHud.scrollCount = 0;
    battle.roleListRow = 1;

    if (battle.menuCommand == BattleState::SpellCommand)
    {
        battle.battleBusy = 0;
        battle.turnPending = 0;

        if (role != nullptr)
        {
            role->StartCastCountdown();
        }
    }

    battle.unk5772C4 = 0;
    this->controls.PressConfirm();

    if (battle.autoBattle == 1)
    {
        battle.battleBusy = 0;
        battle.turnPending = 0;
        battle.autoTarget = battle.aimTarget;
    }

    battle.menuCommand = 1;
    battle.commandNames = {};
    battle.listedCommands = 0;
}

// Battle state 4 of MenuConfirm: a role tab under the pointer opens its list; otherwise the chosen object becomes the
// command: an escort object calls its escort (refused while one is being called; with escorts out it opens the 佈置護駕
// panel; else the escort comes at once), others choose their target as ConfirmSpell; a refused object shows
// 體力點數不夠!! (categories 0, 2, 3) with the refusal sound.
void Game::ConfirmItem()
{
    constexpr i32 kItemCategory3 = 3;
    constexpr i16 kRefusalMessageFrames = 0x14;
    static constexpr std::u8string_view kStaminaShort = u8"體力點數不夠!!";  // 0x004BF5D8

    BattleState& battle = this->battleState;

    if (battle.hoverRoleTab != -1)
    {
        battle.listRole = battle.hoverRoleTab;
        battle.hoverRoleTab = -1;
        battle.roleListRow = 1;
        battle.roleListScroll = 0;
        this->audio.PlaySound(SoundEffects::MoveSound, this->config.soundVolume);
        return;
    }

    if (battle.choiceReady == 0)
    {
        return;
    }

    battle.choiceReady = 0;

    if (battle.pressedScrollPart != 0 || battle.hoverScrollPart != 0 || battle.currentUnit == 0)
    {
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    BattleRole& role = this->battleRoles[unit];
    u16 kind = kNoObjectKind;
    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const int chosen =
        role.SelectObject(this->database, this->battleState, battle.listRole, battle.listCursor, act, kind);
    battle.usedItemActs[unit] = static_cast<i32>(act);

    if (chosen == 0)
    {
        const i32 category = battle.listRole;

        if (category == kItemCategory3 || category == 0 || category == BattleState::HealPage)
        {
            if (kind == kNoObjectKind)
            {
                return;
            }

            this->battleMessages.Add(
                BattleState::NoticeX,
                BattleState::NoticeY,
                kRefusalMessageFrames,
                kStaminaShort,
                BattleState::RefusalMessageFlags
            );
        }

        this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
        return;
    }

    if (role.CommandCallsEscort() == 1)
    {
        this->CallEscort(role);
        return;
    }

    PendingOrder& order = battle.pendingOrders[unit];

    if (this->PrepareOrder())
    {
        battle.aimTarget = static_cast<i32>(battle.enemyCount);
        battle.unk577284 = 1;
        battle.choiceReady = 1;
        order.atParty = 0;

        if (battle.listRole == BattleState::HealPage)
        {
            order.atParty = 1;
            battle.gathersParty = 1;
        }

        if (kind == 0)
        {
            order.atParty = 1;
        }

        battle.result = BattleState::TargetState;
        this->controls.PressConfirm();
        return;
    }

    if (battle.listRole != 0)
    {
        order.atParty = kind == 0 ? 1 : 0;

        if (order.atParty == 1)
        {
            this->AimAtParty();
            battle.result = BattleState::TargetState;
            this->controls.PressConfirm();
            return;
        }
    }

    if (battle.mouseMode == 0)
    {
        this->NextEnemyTurn();
    }

    battle.result = BattleState::TargetState;
    this->controls.PressConfirm();
}

// An escort object of ConfirmItem (inline in the original): with escorts out the 佈置護駕 panel opens (state 5);
// otherwise the escort comes at once: the order 0xF and the role's choice ends, its object used (counted, held back
// as returned item 1) and the escort placed after the roles.
void Game::CallEscort(BattleRole& role)
{
    BattleState& battle = this->battleState;

    if (battle.escortCount != 0)
    {
        battle.result = BattleState::WaitState5;
        battle.guardCursor = battle.escortCount == BattleState::EscortRows ? 1 : BattleState::EscortRows;
        return;
    }

    battle.turnCommand = kEscortOrder;
    battle.turnUnit = battle.currentUnit;
    battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = kEscortOrder;
    battle.currentUnit = 0;
    battle.unk57725C = 1;
    this->battleRoles[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)].SetTarget(1);
    battle.result = 0;
    battle.mouseMode = 0;
    battle.choiceReady = 0;
    battle.listPanelFrames = 0;
    battle.menuGrow = 0;
    battle.pendingOrders[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)].atParty = 1;
    this->controls.PressConfirm();

    if (battle.autoBattle == 1)
    {
        battle.autoTarget = battle.aimTarget;
    }

    battle.commandNames = {};
    battle.listedCommands = 0;
    battle.callingEscort = role.UseSelectedItem(battle.listRole);
    battle.CountItemUse(battle.callingEscort);
    battle.SetReturnedItem(1, battle.callingEscort);

    // With every place taken the original writes the escort past the places.
    if (battle.roleCount >= battle.rolePlaces.size())
    {
        battle.callingEscort = static_cast<u16>(battle.roleCount);
        battle.escortCalled[static_cast<std::size_t>(battle.turnUnit)] = static_cast<u16>(battle.roleCount);
        return;
    }

    UnitPlacement& place = battle.rolePlaces[battle.roleCount];
    place.x = kEscortX;
    place.y = kFirstEscortY;
    place.actId = battle.callingEscort;
    place.kind = 1;

    if (battle.mirrored == 1)
    {
        place.x = static_cast<i16>(Display::Width - place.x);
    }

    battle.callingEscort = static_cast<u16>(battle.roleCount);
    battle.escortCalled[static_cast<std::size_t>(battle.turnUnit)] = static_cast<u16>(battle.roleCount);
}

// Battle state 5 of MenuConfirm: the escort object used (counted) takes the place of escort row guardCursor (an
// escort there gives its object back and marks EscortReturnedPanel): row 1 the first place, row 2 the second; the order
// 0xF ends the role's choice and the units are measured again.
void Game::ConfirmEscort()
{
    constexpr i16 kSecondEscortX = 0x190;
    constexpr i16 kSecondEscortY = 0x15E;

    BattleState& battle = this->battleState;

    if (battle.currentUnit == 0)
    {
        return;
    }

    BattleRole& role = this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    battle.callingEscort = role.UseSelectedItem(battle.listRole);
    battle.turnUnit = battle.currentUnit;
    battle.CountItemUse(battle.callingEscort);
    battle.turnCommand = kEscortOrder;
    battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = kEscortOrder;
    battle.currentUnit = 0;
    battle.unk57725C = 1;
    role.SetTarget(1);
    battle.result = 0;
    battle.mouseMode = 0;
    battle.choiceReady = 0;
    battle.listPanelFrames = 0;
    battle.menuGrow = 0;
    battle.pendingOrders[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)].atParty = 1;
    this->controls.PressConfirm();
    const auto row =
        static_cast<std::size_t>(battle.guardCursor - battle.escortCount + static_cast<i32>(battle.roleCount) - 1);
    UnitPlacement& place = battle.rolePlaces[row];
    u16 placed = battle.callingEscort;

    auto replace = [this, &battle, &place](i16 x, i16 y)
    {
        if (place.actId != 0)
        {
            AddOneItem(this->party.inventory, place.actId, 0, this->database);
            battle.panelFlags |= BattleState::EscortReturnedPanel;
        }

        place.x = x;
        place.y = y;
        place.actId = battle.callingEscort;
        place.kind = 1;

        if (battle.mirrored == 1)
        {
            place.x = static_cast<i16>(Display::Width - place.x);
        }
    };

    if (battle.guardCursor == 1)
    {
        replace(kEscortX, kFirstEscortY);
        battle.SetReturnedItem(1, battle.callingEscort);
        placed = static_cast<u16>(row);
        battle.callingEscort = static_cast<u16>(row);
    }

    if (battle.guardCursor == BattleState::EscortRows)
    {
        replace(kSecondEscortX, kSecondEscortY);
        battle.SetReturnedItem(BattleState::EscortRows, battle.callingEscort);
        placed = static_cast<u16>(row);
    }

    battle.commandNames = {};
    battle.callingEscort = 0;
    battle.escortCalled[static_cast<std::size_t>(battle.turnUnit)] = placed;
    battle.listedCommands = 0;
    this->MeasureUnits();
}

// Battle state 7 of MenuConfirm: the last answer (controlRows) ends the role's choice with order 0x63; the others aim
// at the enemies with command 0x19 (state 1 when every enemy is down).
void Game::ConfirmTalk()
{
    BattleState& battle = this->battleState;

    if (battle.controlCursor == battle.controlRows)
    {
        battle.turnCommand = BattleState::TalkOrder;
        this->controls.PressConfirm();
        this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)].SetTarget(1);
        battle.commandNames = {};
        battle.unk57725C = 1;
        battle.aimTarget = battle.currentUnit - (BattleState::FirstRoleUnit - 1);
        battle.turnUnit = battle.currentUnit;
        battle.currentUnit = 0;
        battle.choiceReady = 0;
        battle.result = 0;
        battle.listPanelFrames = 0;
        battle.menuGrow = 0;
        battle.listedCommands = 0;
        battle.listRows = BattleState::OpenListRows;
        return;
    }

    battle.result = BattleState::TargetState;
    battle.menuCommand = BattleState::ControlCommand;

    if (this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
    {
        int tries = 0;

        while (true)
        {
            if (++battle.orderStep > static_cast<i32>(battle.enemyCount))
            {
                battle.orderStep = 1;
            }

            battle.actingEnemy = battle.enemyOrder[static_cast<std::size_t>(battle.orderStep - 1)];

            if (++tries >= static_cast<int>(battle.enemyCount))
            {
                break;
            }

            if (!this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
            {
                battle.choiceReady = 1;
                return;
            }
        }

        battle.result = BattleState::MenuState;
    }

    battle.choiceReady = 1;
}

// Battle state 8 of MenuConfirm: the chosen special skill becomes the command (aiming at the party with the act's
// flag 0, otherwise at the enemies).
void Game::ConfirmSpecial()
{
    BattleState& battle = this->battleState;

    if (battle.choiceReady == 0 || battle.currentUnit == 0)
    {
        return;
    }

    battle.choiceReady = 0;
    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const u16 kind = this->battleRoles[unit].SelectSkill(this->database, 0, 1, battle.specialCursor, act);
    battle.usedItemActs[unit] = static_cast<i32>(act);

    if (kind == kNoObjectKind)
    {
        return;
    }

    if (this->PrepareOrder())
    {
        battle.unk577284 = 1;
        battle.choiceReady = 1;
        battle.aimTarget = static_cast<i32>(battle.enemyCount);
    }
    else if (battle.mouseMode == 0)
    {
        this->NextEnemyTurn();
    }

    this->OpenTargets();
}

// Battle state 0x1B of MenuConfirm: the chosen object of the 投擲 list becomes the command, aiming at the enemies.
void Game::ConfirmThrow()
{
    BattleState& battle = this->battleState;

    if (battle.choiceReady == 0)
    {
        return;
    }

    battle.choiceReady = 0;

    if (battle.pressedScrollPart != 0 || battle.hoverScrollPart != 0 || battle.currentUnit == 0)
    {
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    u16 kind = 0;
    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const int chosen =
        this->battleRoles[unit]
            .SelectObject(this->database, this->battleState, BattleState::ThrowCategory, battle.listCursor, act, kind);
    battle.usedItemActs[unit] = static_cast<i32>(act);

    if (chosen == 0)
    {
        return;
    }

    if (battle.mouseMode == 0)
    {
        this->NextEnemyTurn();
    }

    battle.result = BattleState::TargetState;
    this->controls.PressConfirm();
}

// Battle state 0x1E of MenuConfirm: a 煉符 cell past the objects refuses; otherwise the chosen throwable becomes the
// command (as ConfirmSpecial); a refused one sounds the refusal.
void Game::ConfirmRefine()
{
    constexpr int kRefineCategory = 5;

    BattleState& battle = this->battleState;

    if (battle.choiceReady == 0 || battle.currentUnit == 0)
    {
        return;
    }

    battle.choiceReady = 0;

    if (battle.roleListRow > battle.roleListEntries)
    {
        this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    u16 kind = 0;
    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const int chosen =
        this->battleRoles[unit]
            .SelectObject(this->database, this->battleState, kRefineCategory, battle.listCursor, act, kind);
    battle.usedItemActs[unit] = static_cast<i32>(act);

    if (chosen == 0)
    {
        this->audio.PlaySound(SoundEffects::RefusedSound, this->config.soundVolume);
        return;
    }

    if (this->PrepareOrder())
    {
        battle.unk577284 = 1;
        battle.choiceReady = 1;
        battle.aimTarget = static_cast<i32>(battle.enemyCount);
        battle.result = BattleState::TargetState;
        this->controls.PressConfirm();
        return;
    }

    if (battle.mouseMode == 0)
    {
        this->NextEnemyTurn();
    }

    battle.result = BattleState::TargetState;
    this->controls.PressConfirm();
}

// Battle state 9 of MenuConfirm (swd3e): the ghost locks on the aimed enemy (鎖定目標): the order taken, the menu
// back on 符鬼 with the enemy unmarked.
void Game::ConfirmGhostTarget()
{
    BattleState& battle = this->battleState;
    battle.ghostLockTarget = battle.aiTarget;
    battle.result = BattleState::MenuState;
    battle.menuCommand = BattleState::GhostMenuEntry;
    battle.ghostOrdersOpen = 0;
    this->battleRoles[static_cast<std::size_t>(battle.ghostSlot)].SetGhostOrder(battle.ghostOrderRow);
    this->battleEnemies[static_cast<std::size_t>(battle.aimTarget - 1)].SetOutline(0);
}

// Battle state 0xA of MenuConfirm (swd3e): the escort of row guardCursor takes the chosen 融合 object: refused without
// an escort there, for an escort already fused, or when the role's 融合 proficiency does not reach the object's level;
// otherwise the object is used and the role's choice ends with order 0x29 on the escort.
void Game::ConfirmFusePlace()
{
    static constexpr std::u8string_view kFusedAlready = u8"已融合過,不能再選!!";     // 0x004BF5B0
    static constexpr std::u8string_view kFuseRefused = u8"法寶經驗不足,無法融合!!";  // 0x004BF598

    BattleState& battle = this->battleState;
    const i32 row = battle.guardCursor - battle.escortCount + static_cast<i32>(battle.roleCount) - 1;

    if (battle.givenBack[static_cast<std::size_t>(battle.guardCursor)] == 0)
    {
        this->battleMessages
            .Add(BattleState::NoticeX, BattleState::NoticeY, kNoticeFrames, kNoEscortToFuse, kNoticeFlags);
        return;
    }

    BattleRole& escort = this->battleRoles[static_cast<std::size_t>(row)];

    if (escort.Flag2BC0Bit17() == 1)
    {
        this->battleMessages
            .Add(BattleState::NoticeX, BattleState::NoticeY, kNoticeFrames, kFusedAlready, kNoticeFlags);
        return;
    }

    BattleRole& role = this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];
    const auto proficiency =
        static_cast<u16>(role.AccessoryProficiency(BattleState::FuseCommand, this->ProficiencyList()));

    if (escort.LevelInReach(this->database, role.SelectedItemId(), proficiency) == 0)
    {
        this->battleMessages.Add(BattleState::NoticeX, BattleState::NoticeY, kNoticeFrames, kFuseRefused, kNoticeFlags);
        return;
    }

    battle.usedUpItem = role.UseSelectedItem(BattleState::FuseCategory);
    battle.turnUnit = battle.currentUnit;
    battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = BattleState::FuseCommand;
    battle.turnCommand = BattleState::FuseCommand;
    battle.currentUnit = 0;
    battle.aimTarget = row + 1;
    battle.unk57725C = 1;
    role.SetTarget(1);
    battle.result = 0;
    battle.mouseMode = 0;
    battle.choiceReady = 0;
    battle.listPanelFrames = 0;
    battle.menuGrow = 0;
    battle.pendingOrders[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)].atParty = 1;
    this->controls.PressConfirm();
}

// Battle state 0x29 of MenuConfirm (swd3e): the chosen 融合 object (category 3) opens state 0xA on the first escort
// row, aiming at the first standing escort; refused without escorts.
void Game::ConfirmFuse()
{
    BattleState& battle = this->battleState;

    if (battle.choiceReady == 0)
    {
        return;
    }

    battle.choiceReady = 0;

    if (battle.pressedScrollPart != 0 || battle.hoverScrollPart != 0 || battle.currentUnit == 0)
    {
        return;
    }

    if (battle.escortCount == 0)
    {
        this->battleMessages
            .Add(BattleState::NoticeX, BattleState::NoticeY, kNoticeFrames, kNoEscortToFuse, kNoticeFlags);
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    u16 kind = 0;
    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const int chosen =
        this->battleRoles[unit]
            .SelectObject(this->database, this->battleState, BattleState::FuseCategory, battle.listCursor, act, kind);
    battle.usedItemActs[unit] = static_cast<i32>(act);

    if (chosen == 0)
    {
        return;
    }

    // The original searches past the roles when none is a standing escort (deviations.md): the search ends there.
    i32 escort = 0;

    while (escort < static_cast<i32>(BattleState::RoleUnits) &&
           (this->battleRoles[static_cast<std::size_t>(escort)].IsDefeated() ||
            this->battleRoles[static_cast<std::size_t>(escort)].AutoControl() != 1))
    {
        ++escort;
    }

    battle.aimTarget = escort + 1;
    battle.gathersParty = 1;
    battle.menuCommand = BattleState::FuseCommand;
    battle.result = BattleState::WaitStateA;
    battle.guardCursor = 1;
    battle.pendingOrders[unit].atParty = 1;
    this->controls.PressConfirm();
}

// Battle state 0x50 of MenuConfirm (swd3e): the chosen 誘餌 object (category 6) aims at the enemies with the menu
// command 0x50.
void Game::ConfirmBait()
{
    BattleState& battle = this->battleState;

    if (battle.choiceReady == 0)
    {
        return;
    }

    battle.choiceReady = 0;

    if (battle.pressedScrollPart != 0 || battle.hoverScrollPart != 0 || battle.currentUnit == 0 ||
        battle.roleListEntries == 0)
    {
        return;
    }

    const auto unit = static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit);
    u16 kind = 0;
    u32 act = static_cast<u32>(battle.usedItemActs[unit]);
    const int chosen =
        this->battleRoles[unit]
            .SelectObject(this->database, this->battleState, BattleState::BaitCategory, battle.listCursor, act, kind);
    battle.usedItemActs[unit] = static_cast<i32>(act);

    if (chosen == 0)
    {
        return;
    }

    if (battle.mouseMode == 0)
    {
        this->NextEnemyTurn();
    }

    battle.menuCommand = BattleState::WaitState50;
    battle.result = BattleState::TargetState;
    this->controls.PressConfirm();
}

// The end states of MenuConfirm (0x62..0x71, 0xC8): the messages of the end wait out endFrames frames (0x64 not for a
// victory without its panel; a defeat, 0x67 once waited and 0x68 at once, stops the music), the level-up steps (0x65:
// a level-up shows 0x6E, a learned skill 0x6F; none ends), 0xC8 closes the menu and unmarks every unit.
void Game::ConfirmEnd()
{
    constexpr i32 kCloseMenuState = 0xC8;
    constexpr i32 kEndLevelUpFrames = 0x1E;
    constexpr u16 kLevelUpPanelSound = 0x2C;

    BattleState& battle = this->battleState;
    BattleMessages& messages = this->battleMessages;

    switch (battle.result)
    {
        case BattleState::EndCraft:
            battle.pendingActionRow = 0;
            battle.pendingAction = 0;
            messages.panelHeight = 0;
            battle.endFrames = 0;
            messages.craftSucceeded = 0;
            battle.result = BattleState::BattleWon;
            battle.levelUpRole = BattleState::NoLevelUp;
            return;

        case BattleState::EndVictory:
            if (battle.victoryWithoutPanel != 1 && battle.endFrames >= BattleState::EndMessageFrames)
            {
                battle.endFrames = 0;
                messages.panelHeight = 0;
                battle.result = BattleState::EndLevelUps;
            }

            return;

        case BattleState::EndLevelUps:
            battle.levelUpFrames = 0;

            if (battle.levelUpPending != 0 && battle.endFrames >= kEndLevelUpFrames)
            {
                messages.panelHeight = 0;

                if (battle.levelUpRole == BattleState::NoLevelUp)
                {
                    if (messages.lootCount != 0)
                    {
                        this->audio.PlaySound(BattleState::LearnedSound, this->config.soundVolume);
                    }

                    battle.endFrames = 0;
                    battle.panelWaiting = 0;
                    battle.levelUpPending = 0;
                    battle.result = BattleState::EndLoot;
                }
                else
                {
                    this->audio.PlaySound(kLevelUpPanelSound, this->config.soundVolume);
                    battle.levelUpPending = 0;
                    battle.endFrames = 0;
                    battle.result = BattleState::EndStats;
                }
            }

            return;

        case BattleState::EndLoot:
            if (battle.endFrames >= BattleState::EndMessageFrames)
            {
                battle.endFade = 1;
                battle.result = 0;
                battle.endFrames = 0;
                battle.panelWaiting = 0;
                messages.panelHeight = 0;
            }

            return;

        case BattleState::BattleLost:
            if (battle.endFrames >= BattleState::EndMessageFrames)
            {
                this->audio.Queue().Switch(MusicQueue::Silence, MusicQueue::RepeatList, 0);
                battle.endFade = 1;
                messages.panelHeight = 0;
                battle.result = 0;
                battle.endFrames = 0;
            }

            return;

        case BattleState::LostQuietly:
            this->audio.Queue().Switch(MusicQueue::Silence, MusicQueue::RepeatList, 0);
            battle.endFade = 1;
            messages.panelHeight = 0;
            return;

        case BattleState::EndStats:
            messages.panelHeight = 0;

            if (battle.learnedPending == 1)
            {
                if (!this->battleRoles[static_cast<std::size_t>(static_cast<i8>(battle.levelUpRole))].IsDefeated())
                {
                    this->battleRoles[static_cast<std::size_t>(static_cast<i8>(battle.levelUpRole))].RestartMainAct(
                        BattleState::LearnedPose,
                        1
                    );
                }

                this->audio.PlaySound(BattleState::LearnedSound, this->config.soundVolume);
                battle.endFrames = 0;
                battle.result = BattleState::EndNewSpell;
            }
            else
            {
                battle.levelUpPending = 0;
                battle.endFrames = 0;
                battle.levelUpRole = BattleState::NoLevelUp;
                battle.result = BattleState::EndLevelUps;
            }

            return;

        case BattleState::EndNewSpell:
            if (battle.endFrames > BattleState::EndMessageFrames)
            {
                messages.panelHeight = 0;
                battle.levelUpPending = 0;
                battle.learnedPending = 0;
                battle.endFrames = 0;
                battle.levelUpRole = BattleState::NoLevelUp;
                battle.result = BattleState::EndLevelUps;
            }

            return;

        case BattleState::EndSpecials:
        case BattleState::EndMastery:
            if (battle.endFrames > BattleState::EndMessageFrames)
            {
                messages.panelHeight = 0;
                battle.learnedPending = 0;
                battle.endFrames = 0;
                battle.levelUpRole = BattleState::NoLevelUp;
            }

            return;

        case kCloseMenuState:
        {
            battle.turnCommand = 0;
            battle.menuCommand = 1;
            battle.currentUnit = 0;
            battle.turnUnit = 0;
            battle.result = 0;
            battle.mouseMode = 0;
            battle.choiceReady = 0;

            for (u32 index = 0; index < battle.enemyCount; ++index)
            {
                this->battleEnemies[index].SetOutline(0);
            }

            for (u32 index = 0; index < battle.roleCount; ++index)
            {
                this->battleRoles[index].SetOutline(0);
            }

            battle.listPanelFrames = 0;
            battle.menuGrow = 0;
            battle.battleBusy = 0;
            battle.turnPending = 0;
            battle.panelWaiting = 0;
            this->controls.PressConfirm();

            if (battle.autoBattle == 1)
            {
                battle.autoTarget = battle.aimTarget;
            }

            battle.commandNames = {};
            battle.listedCommands = 0;
            return;
        }

        default:
            return;
    }
}

// swd3e.exe 0x0046F100: the confirm key of the battle (not while retreat, timingBarShown, the fade out or a negative
// timerAttack): with one standing enemy left and a talk role, the menu closes (unless won); the level-up stats skip to
// their end (0x1D, then all at once); a talk window moves on; outside the menu MenuConfirm takes it; a role taking
// the panel (not held) opens the menu (kOpenSound): the command menu, or the talk menu of the talk role with its
// answers (攻擊, the enemy's objects and skills, 釋放).
void Game::ConfirmKey()
{
    constexpr u16 kOpenSound = 0x2D;
    constexpr i32 kTalkFixedAnswers = 2;  // 攻擊 and 釋放

    BattleState& battle = this->battleState;

    if (battle.retreat != 0 || battle.timingBarShown == 1 || battle.endFade == 1 || battle.timerAttack < 0)
    {
        return;
    }

    if (battle.unk577A50 == 0 && static_cast<i32>(battle.enemyCount) - battle.enemiesGone <= 1 &&
        battle.lastFelled != BattleState::NoTalkRole && battle.result != BattleState::BattleWon)
    {
        battle.result = 0;
        return;
    }

    if (battle.result == BattleState::EndStats)
    {
        if (battle.levelUpFrames < BattleState::RollStart)
        {
            battle.levelUpFrames = BattleState::RollStart - 1;
            return;
        }

        if (battle.levelUpFrames == BattleState::RollStart)
        {
            battle.levelUpFrames = BattleState::ShowNow;
            return;
        }
    }

    // swd3e: with click regions shown the talk moves on only for a click on one of them.
    if (this->scene.talkWindows != nullptr)
    {
        if (this->state.clickRegions.regions.empty())
        {
            this->talk.advance = 1;
        }
        else
        {
            this->state.clickRegions.Find(this->state.pointerX, this->state.pointerY, battle.hoverRegion);
            this->talk.advance = battle.hoverRegion != nullptr ? 1 : 0;
        }

        return;
    }

    if (battle.panelWaiting != 1 || battle.currentUnit == 0 ||
        (battle.result != 0 && battle.anyStateRole == BattleState::NoPanelRole))
    {
        this->MenuConfirm();
        return;
    }

    battle.anyStateRole = BattleState::NoPanelRole;
    BattleRole& role = this->battleRoles[static_cast<std::size_t>(battle.currentUnit - BattleState::FirstRoleUnit)];

    if (role.IsHeld() == 1)
    {
        return;
    }

    this->audio.PlaySound(kOpenSound, this->config.soundVolume);
    battle.choiceReady = 1;
    battle.unk5777F0 = 1;
    battle.listRows = BattleState::ListRows;
    role.GetPosition(battle.readX, battle.readY);

    if (battle.controlledEnemy == BattleState::NoTalkRole ||
        battle.talkRole != battle.currentUnit - BattleState::FirstRoleUnit)
    {
        battle.result = BattleState::MenuState;
        battle.menuCommand = 1;
        this->BuildCommandMenu();
        return;
    }

    battle.result = BattleState::TalkState;
    battle.controlRows = kTalkFixedAnswers;
    BattleEnemy& enemy = this->battleEnemies[static_cast<std::size_t>(static_cast<i16>(battle.controlledEnemy))];
    std::string name;

    for (int choice = 0; choice < BattleState::ControlObjects; ++choice)
    {
        u32 id = static_cast<u32>(battle.orderedSkill);

        if (enemy.ItemName(this->database, choice, name, id) == 1)
        {
            ++battle.controlRows;
        }

        battle.orderedSkill = static_cast<i32>(id);
    }

    for (int choice = 0; choice < BattleState::ControlSkills; ++choice)
    {
        if (enemy.SkillName(this->database, choice, name) == 1)
        {
            ++battle.controlRows;
        }
    }

    battle.orderedSkill = 0;
}

}  // namespace swd3e
