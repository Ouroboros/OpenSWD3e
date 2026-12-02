#include <algorithm>
#include <array>

#include "battle/smooth/smooth_turn.h"
#include "core/fault.h"
#include "core/log.h"
#include "game/game.h"
#include "platform/display.h"
#include "text/big5.h"

namespace swd3e
{

namespace
{

constexpr i32 kTurnsRunning = 1;  // BattleState::result while no side has lost

constexpr i32 kTurnState = 3;

}  // namespace

// swd3e.exe 0x004729B0: role unit `unit` that may not choose (Confused) acts by chance: one in three guards (the
// menu confirming 防禦), attacks or leaves (without the retreat, NoRetreat, one in two guards or attacks). An attack
// aims, while an enemy stands, at a random role (one in two, with more than one role standing besides the left-out
// and escort ones: not defeated, not the ghost, not itself; stateFlags bit 28 raised) or a random enemy, going on past
// defeated ones for at most enemyCount tries.
void Game::RandomRoleAct(int unit)
{
    constexpr u32 kRandomActs = 3;  // RandomRoleAct: guard, attack or leave
    constexpr u32 kRandomGuard = 0;
    constexpr u32 kRandomLeave = 2;

    BattleState& battle = this->battleState;
    u32 choice = this->random.Below(kRandomActs);

    if ((battle.panelFlags & BattleState::NoRetreat) != 0)
    {
        choice = this->random.Below(kRandomActs - 1);
    }

    BattleRole& role = this->battleRoles[static_cast<std::size_t>(unit - BattleState::FirstRoleUnit)];

    auto takeTurn = [&battle, &role, unit](i32 command)
    {
        battle.turnUnit = unit;
        battle.turnCommand = command;
        battle.result = 0;
        battle.unk57725C = 1;
        battle.turnTaken[static_cast<std::size_t>(unit)] = command;
        role.SetTarget(1);
        // The rebuild (deviations.md): with the active time battle a turn taken does not stop the battle, as in swd32.
        battle.turnPending = battle.activeTime ? battle.turnPending : 1;
        battle.battleBusy = 1;
    };

    if (choice == kRandomGuard)
    {
        battle.menuCommand = BattleState::GuardCommand;
        battle.menuGrow = BattleState::MenuOpened;
        battle.result = BattleState::MenuState;
        battle.choiceReady = 1;
        this->MenuConfirm();
        return;
    }

    if (choice == kRandomLeave)
    {
        takeTurn(BattleState::LeaveCommand);
        return;
    }

    takeTurn(BattleState::AttackCommand);

    if (battle.enemiesGone >= static_cast<i32>(battle.enemyCount))
    {
        return;
    }

    const u32 aimsAtRole = this->random.Below(2);
    const u32 standing = battle.roleCount - battle.defeatedRoles - battle.ghostCount - battle.escortCount;

    // An unsigned compare (0x00472AEA).
    if (standing > 1 && aimsAtRole != 0)
    {
        battle.pendingOrders[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)].atParty = 1;
        battle.aimTarget = static_cast<i32>(this->random.Below(battle.roleCount)) + 1;
        this->battleRoles[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)].MarkAimsOwnSide();

        while (true)
        {
            const BattleRole& aimed = this->battleRoles[static_cast<std::size_t>(battle.aimTarget - 1)];

            if (!aimed.IsDefeated() && aimed.Ghost() != 1 &&
                battle.aimTarget != battle.turnUnit - (BattleState::FirstRoleUnit - 1))
            {
                return;
            }

            battle.aimTarget = static_cast<i32>(this->random.Below(battle.roleCount)) + 1;
        }
    }

    const auto count = static_cast<i32>(battle.enemyCount);
    battle.aimTarget = static_cast<i32>(this->random.Below(battle.enemyCount)) + 1;
    int tries = 0;

    while (this->battleEnemies[static_cast<std::size_t>(battle.aimTarget - 1)].IsDefeated())
    {
        if (++battle.aimTarget > count)
        {
            battle.aimTarget = 1;
        }

        if (++tries >= count)
        {
            break;
        }
    }
}

// swd3e.exe 0x00465460: when `enemy` is lastFelled, each role but `role` aiming at it turns to the first standing enemy
// other than it (retargeted set). With none and one enemy left, such a role's command, target and turn are reset and
// the turn order is cleared.
void Game::RetargetRoles(int role, int enemy)
{
    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;

    if (battle.lastFelled != enemy)
    {
        return;
    }

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        if (static_cast<int>(index) == role)
        {
            continue;
        }

        BattleRole& unit = this->battleRoles[index];
        const auto aim = static_cast<i16>(unit.Aim());

        if (aim < 0 || static_cast<u16>(aim) != battle.lastFelled)
        {
            continue;
        }

        const auto count = static_cast<i32>(battle.enemyCount);
        bool turned = false;

        for (int other = 0; other < count; ++other)
        {
            if (battle.lastFelled != other && !this->battleEnemies[static_cast<std::size_t>(other)].IsDefeated())
            {
                unit.Retarget(static_cast<i16>(other));
                battle.retargeted = 1;
                turned = true;
                break;
            }
        }

        if (turned || battle.enemiesGone + 1 != count)
        {
            continue;
        }

        unit.SetCommand(0);
        unit.SetTarget(0);
        unit.ResetTurn(services);
        battle.roleActing = 0;
        battle.roleOrder = {};
        battle.turnUnit = 0;
        battle.currentUnit = 0;
        battle.actingUnit = -1;
        battle.WipeSlotRecords();
    }
}

// swd3e.exe 0x00464ED0: one frame of the defeat of unit `index` (a role when `role` is 1, else an enemy); 1 once it is
// over. An enemy (none counted once the battle is won) adds its rewards (battleExperience, battleGold unless
// allDefeatedByCast, battleProficiency), halved past the battle talk's repeat limit; one that ran away gives none and
// no bestiary count; its stolen items come back (unless absorbSucceeded) with their notice. All down wins the battle, a
// last one standing is enraged, and a lone standing first enemy of a calledAct battle ends the others. A role counts as
// defeated (an escort clears its place and returned object: once all are down their places go and the units are
// measured again), drops 蓄勁, its command, slot record, order and its panel; a role with a special act left is not
// counted. Battle role 0 with the ghost takes the ghost out; with no role left standing the battle is lost, else the
// enemies are enraged.
int Game::RemoveDefeated(int index, int role)
{
    constexpr u16 kBossReward = 0x14;  // battleProficiency gained by an enemy of ObjectData::Boss
    constexpr u16 kEnemyReward = 3;
    constexpr i16 kDefeatCount = 1;         // the bestiary count of a defeated enemy
    constexpr u16 kItemsBackSound = 0x117;  // RemoveDefeated (swd3e): the stolen items back
    constexpr i16 kItemsBackFrames = 0x32;
    static constexpr std::u8string_view kItemsBackText = u8"取回被偷的物品!!";  // 0x004BF3C4
    constexpr i16 kLastStandingCause = 2;  // the enrage causes of a defeat: the last enemy standing, a role down
    constexpr i16 kRoleDownCause = 0x17;
    constexpr u32 kGhostGoneStatus = 0x5008;  // the status of the ghost when battle role 0 falls
    constexpr std::size_t kLastTurnUnit = BattleState::RoleUnits - 1;

    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;

    if (role != 1)
    {
        BattleEnemy& enemy = this->battleEnemies[static_cast<std::size_t>(index)];

        if (enemy.DefeatFrame(services) != 1)
        {
            return 0;
        }

        if (battle.result == BattleState::EndVictory)
        {
            return 1;
        }

        u16 first = 0;
        u16 second = 0;
        enemy.Rewards(first, second);
        battle.lastDefeatedObject = enemy.Data();
        const bool boss = (battle.lastDefeatedObject->data.kind & ObjectData::Boss) != 0;
        u16 third = boss ? kBossReward : kEnemyReward;
        u8& escaped = battle.escapedEnemies[static_cast<std::size_t>(index)];

        if (escaped == 1)
        {
            escaped = 0;
            first = 0;
            second = 0;
            third = 0;
        }
        else
        {
            AddCounterCapped(this->party.fame.lists[Fame::FameList], static_cast<i16>(enemy.ActId()), kDefeatCount);
        }

        if (battle.absorbSucceeded == 1)
        {
            first = 0;
            battle.absorbSucceeded = 0;
        }
        else if (escaped == 0)
        {
            bool returned = false;

            for (u16& item : battle.stolenItems[static_cast<std::size_t>(index)])
            {
                if (item != 0)
                {
                    AddOneItem(this->party.inventory, item, 1, this->database);
                    item = 0;
                    returned = true;
                }
            }

            if (returned)
            {
                this->audio.PlaySound(kItemsBackSound, this->config.soundVolume);
                this->battleMessages.Add(
                    BattleState::NoticeX,
                    BattleState::NoticeY,
                    kItemsBackFrames,
                    kItemsBackText,
                    BattleMessage::Frame | BattleMessage::Centered
                );
            }

            escaped = 0;
        }

        // Battle numbers past the table read the variables after it in the original (deviations.md): taken as 0.
        const auto repeat = static_cast<std::size_t>(battle.battle - 1);
        const u8 repeats = repeat < battle.battleRepeats.size() ? battle.battleRepeats[repeat] : u8{0};

        if (this->fightTalk.repeatLimit != 0 && repeats > this->fightTalk.repeatLimit)
        {
            first = static_cast<u16>(first >> 1);
            second = static_cast<u16>(second >> 1);
        }

        battle.battleExperience = static_cast<u16>(battle.battleExperience + first);

        if (battle.allDefeatedByCast == 0)
        {
            battle.battleGold = static_cast<u16>(battle.battleGold + second);
        }

        battle.battleProficiency = static_cast<u16>(battle.battleProficiency + third);
        this->CureHeldBy(index);
        battle.enemyHits[static_cast<std::size_t>(index)] = 0;
        battle.RemoveSlotRecord(index);
        const auto count = static_cast<i32>(battle.enemyCount);

        if (index >= 0 && index <= count)
        {
            ++battle.enemiesGone;
        }

        if (battle.enemiesGone - battle.unk5771EA >= count)
        {
            battle.result = BattleState::BattleWon;
            battle.autoBattle = 0;
            battle.turnPending = 1;
            battle.battleBusy = 1;
        }

        if (count + battle.unk5771EA - battle.enemiesGone == 1)
        {
            EnrageEnemies(services, kLastStandingCause);
        }

        if (battle.calledAct != 0 && !this->battleEnemies[0].IsDefeated() &&
            static_cast<i32>(battle.enemyCount) - battle.enemiesGone == 1)
        {
            battle.enemyCount = 1;
            battle.enemiesGone = 0;
            battle.calledAct = 0;
            this->MeasureUnits();
            battle.SortDrawOrder();
            battle.ListEnemyOrder();
        }

        battle.castWaits[static_cast<std::size_t>(index)] = 0;

        // The rebuild (deviations.md): an enemy felled between its pick and its action leaves no pick to the one
        // called to its number later (CallEnemies after the field shrinks to the first enemy).
        // Diagnostics (enemy pick): an enemy felled with its pick.
        if constexpr (BuildOptions::Diagnostics)
        {
            if (battle.enemyTargetPicked[static_cast<std::size_t>(index)] == 1)
            {
                LogDiagnostic(
                    u8"enemy pick: enemy %d felled with its pick (put away %d)",
                    index,
                    this->battleEnemies[static_cast<std::size_t>(index)].MarkedDefeated()
                );
            }
        }

        battle.enemyTargetPicked[static_cast<std::size_t>(index)] = 0;
        return 1;
    }

    BattleRole& unit = this->battleRoles[static_cast<std::size_t>(index)];

    if (unit.DefeatFrame(services) != 1)
    {
        return 0;
    }

    if (unit.AutoControl() == 1)
    {
        const u16 escorts = battle.escortCount;
        const auto roles = static_cast<i32>(battle.roleCount);
        const i32 row = index + escorts - roles;
        battle.rolePlaces[static_cast<std::size_t>(index)].actId = 0;
        ++battle.unk5771E9;

        // Rows outside the escorts write the words beside givenBack in the original; none here.
        if (row >= 0 && static_cast<std::size_t>(row + 1) < battle.givenBack.size())
        {
            battle.givenBack[static_cast<std::size_t>(row + 1)] = 0;
        }

        if (battle.unk5771E9 < escorts)
        {
            if (row == 1)
            {
                battle.escortCount = static_cast<u16>(escorts - 1);
                battle.roleCount = static_cast<u32>(roles - 1);
                battle.rolePlaces[static_cast<std::size_t>(roles - 1)] = UnitPlacement{};
            }
        }
        else
        {
            // The original clears the places from the end of the list down, before it when there are fewer.
            for (u16 cleared = 0; cleared < escorts && cleared < static_cast<u16>(roles); ++cleared)
            {
                battle.rolePlaces[static_cast<std::size_t>(roles - 1 - cleared)] = UnitPlacement{};
            }

            battle.escortCount = 0;
            battle.roleCount = static_cast<u32>(roles - escorts);
            battle.unk5771E9 = 0;
        }

        this->MeasureUnits();
        battle.SortDrawOrder();
        battle.ListEnemyOrder();
    }
    else
    {
        ++battle.defeatedRoles;
    }

    const int unitId = index + BattleState::FirstRoleUnit;

    if (battle.chargingRole == unitId)
    {
        battle.chargingRole = -1;
    }

    unit.CancelCommand();
    battle.RemoveSlotRecord(unitId);
    battle.unk5376B8[static_cast<std::size_t>(index)] = 0;

    if (battle.currentUnit == unitId)
    {
        for (u32 other = 0; other < battle.roleCount; ++other)
        {
            this->battleRoles[other].SetOutline(0);
        }

        for (u32 other = 0; other < battle.enemyCount; ++other)
        {
            this->battleEnemies[other].SetOutline(0);
        }

        battle.currentUnit = 0;
        battle.turnCommand = 0;
        battle.aimTarget = 1;
        // The rebuild (deviations.md): with the active time battle the menu closes (state 0), so that the turns go on.
        battle.result = battle.activeTime ? 0 : kTurnsRunning;
        battle.turnPending = 0;
        battle.battleBusy = 0;
        battle.turnPlaying = 0;
    }

    if (battle.actingUnit == unitId)
    {
        // Diagnostics (role acting left): the role felled in its own action, roleActing left set as in the original.
        if constexpr (BuildOptions::Diagnostics)
        {
            LogDiagnostic(u8"role acting left: role %d felled while acting, roleActing %d", index, battle.roleActing);
        }

        battle.actingUnit = -1;
        battle.turnPlaying = 0;
    }

    for (std::size_t at = 0; static_cast<i32>(at) < static_cast<i32>(battle.roleCount); ++at)
    {
        if (battle.roleOrder[at] != unitId)
        {
            continue;
        }

        for (std::size_t next = at; next < kLastTurnUnit; ++next)
        {
            battle.roleOrder[next] = battle.roleOrder[next + 1];
        }

        battle.roleOrder[kLastTurnUnit] = 0;
        break;
    }

    if (unit.StartSpecialAct(battle) == 1)
    {
        --battle.defeatedRoles;
    }

    if (battle.ghostCount == 1 && index == 0)
    {
        battle.ghostAlone = 1;
        this->battleRoles[static_cast<std::size_t>(battle.ghostSlot)].SetStatus(kGhostGoneStatus);
        battle.RemoveSlotRecord(battle.ghostSlot + BattleState::FirstRoleUnit);
    }

    // Unsigned as in the original (0x004651C7): more left out than in the battle wraps around and enrages.
    if (static_cast<u32>(battle.defeatedRoles) <
        battle.roleCount - battle.guestCount - battle.ghostCount - battle.escortCount)
    {
        EnrageEnemies(services, kRoleDownCause);
    }
    else
    {
        battle.result = BattleState::BattleLost;
    }

    return 1;
}

// swd3e.exe 0x00465750: the draw order with the acting unit (actingUnit) drawn right after the unit it aims at (none
// while unk577A50, atParty or atEnemies is set or no unit acts): a role aims at an enemy, an enemy at a role.
void Game::SortActingDrawOrder()
{
    BattleState& battle = this->battleState;

    if (battle.unk577A50 == 1 || battle.atParty == 1 || battle.atEnemies == 1 || battle.actingUnit == -1)
    {
        return;
    }

    const i32 acting = battle.actingUnit;
    i32 target = 0;

    if (acting >= BattleState::FirstRoleUnit)
    {
        const auto role = static_cast<std::size_t>(acting - BattleState::FirstRoleUnit);
        target = static_cast<i16>(this->battleRoles[role].Aim());

        // Never so here (the original returned above).
        if (battle.atParty == 1)
        {
            target += BattleState::FirstRoleUnit;
        }
    }
    else
    {
        target = static_cast<i16>(this->battleEnemies[static_cast<std::size_t>(acting)].Aim());

        if (battle.atEnemies == 0)
        {
            target += BattleState::FirstRoleUnit;
        }
    }

    battle.SortDrawOrderAround(acting, target);
}

// swd3e.exe 0x00466290: one frame of the field fading to black: the frame's pixels shifted by the fade (blackFade,
// also the painter's tint), 2 darker a frame; 1 once past -32 (the fade reset to 0).
int Game::FadeFieldOut()
{
    smooth::Scene scene;
    const auto result = smooth::TurnFrame(*this).FadeFieldOutAdvance(scene);
    scene.Show(this->battleServices);
    return result;
}

// swd3e.exe 0x004697A0: the objects held back in the battle given to the inventory: givenBack[1] and [2], and one
// kThrownObject for each still thrown (thrownCount); the counts and escortCount are cleared.
void Game::ReturnBattleItems()
{
    BattleState& battle = this->battleState;

    for (std::size_t at = 1; at < battle.givenBack.size(); ++at)
    {
        if (battle.givenBack[at] != 0)
        {
            AddOneItem(this->party.inventory, battle.givenBack[at], 0, this->database);
        }
    }

    for (i32 thrown = 0; thrown < battle.thrownCount; ++thrown)
    {
        AddOneItem(this->party.inventory, BattleRole::ThrownObject, 0, this->database);
    }

    battle.escortCount = 0;
    battle.thrownCount = 0;
    battle.givenBack[1] = 0;
    battle.givenBack[2] = 0;
}

// swd3e.exe 0x004692E0: with every party role down (panelWaiting set; besides the escorts and guests, ghostCount more
// roles are left out) the field fades out (endFade), then the objects return and frameResult becomes 2 (0, with the
// music before the battle back, for a battle state of 0x68 or QuietLossPanel); with every enemy down or wonByTalk
// set it fades out too, the battle music stops, the music before the battle comes back, the objects return and
// frameResult becomes 0.
void Game::CheckBattleEnd()
{
    constexpr i32 kLostEnd = 2;  // frameResult when the party is down

    BattleState& battle = this->battleState;
    MusicQueue& queue = this->audio.Queue();

    if (battle.defeatedRoles >= battle.roleCount - battle.ghostCount - battle.escortCount - battle.guestCount)
    {
        battle.panelWaiting = 1;

        if (battle.endFade == 1 && this->FadeFieldOut() == 1)
        {
            this->ReturnBattleItems();
            battle.frameResult = kLostEnd;

            if (battle.result == BattleState::LostQuietly)
            {
                queue.Switch(battle.musicBeforeBattle, MusicQueue::RepeatList, 0);
                battle.frameResult = 0;
            }

            if ((battle.panelFlags & BattleState::QuietLossPanel) != 0)
            {
                queue.Switch(battle.musicBeforeBattle, MusicQueue::RepeatList, 0);
                battle.frameResult = 0;
            }
        }
    }

    if (battle.enemiesGone - battle.unk5771EA >= static_cast<i32>(battle.enemyCount) || this->fightTalk.wonByTalk == 1)
    {
        battle.panelWaiting = 1;

        if (battle.endFade == 1 && this->FadeFieldOut() == 1)
        {
            queue.Switch(MusicQueue::Silence, MusicQueue::RepeatList, 0);
            queue.Switch(battle.musicBeforeBattle, MusicQueue::RepeatList, 0);
            this->ReturnBattleItems();
            battle.frameResult = 0;
        }
    }
}

// swd3e.exe 0x00469410: the pointer prompt of the battle state for its first 300 frames (always while timerAttack is
// negative): kWaitPointer in states 1, 2, 4, 5, 8, 0x1B, 0x1E, 0x29 and 0x50; in states 3 and 9 (with mouseMode)
// BattleState::TurnPointer or BattleState::NoTurnPointer by turnPointer; otherwise kUnitPointer with a current unit,
// else kNoUnitPointer, or with a negative timerAttack the effect kMarkEffect at (timerMarkX, timerMarkY)
// (timerMarkRunning cleared once it ends).
void Game::DrawBattlePrompt()
{
    constexpr i32 kPromptFrames = 0x12C;
    constexpr i32 kWaitState1 = 1;  // the battle states of the wait pointer
    constexpr i32 kWaitState2 = 2;
    constexpr i32 kWaitState4 = 4;
    constexpr i32 kWaitState8 = 8;
    constexpr i32 kWaitState1B = 0x1B;
    constexpr int kNoUnitPointer = 0x238C;
    constexpr int kUnitPointer = 0x238D;
    constexpr int kWaitPointer = 0x238E;
    constexpr int kMarkEffect = 0x23A0;

    BattleState& battle = this->battleState;
    BattleHud& hud = this->battleHud;
    const int x = this->state.pointerX;
    const int y = this->state.pointerY;
    ++battle.promptFrames;

    if (battle.promptFrames >= kPromptFrames && battle.timerAttack >= 0)
    {
        return;
    }

    switch (battle.result)
    {
        case kWaitState1:
        case kWaitState2:
        case kWaitState4:
        case BattleState::WaitState5:
        case kWaitState8:
        case kWaitState1B:
        case BattleState::WaitState1E:
        case BattleState::WaitState29:
        case BattleState::WaitState50:
        {
            const smooth::Scene::Pointer following(this->battleServices);
            hud.DrawEffectAt(kWaitPointer, 0, x, y, 0);
            break;
        }

        case kTurnState:
        case BattleState::TurnState9:
            if (battle.mouseMode == 1)
            {
                const smooth::Scene::Pointer following(this->battleServices);
                hud.DrawEffectAt(
                    battle.turnPointer != 0 ? BattleState::TurnPointer : BattleState::NoTurnPointer,
                    0,
                    x,
                    y,
                    0
                );
            }

            break;

        default:
            if (battle.timerAttack >= 0)
            {
                const smooth::Scene::Pointer following(this->battleServices);
                hud.DrawEffectAt(battle.currentUnit != 0 ? kUnitPointer : kNoUnitPointer, 0, x, y, 0);
            }
            else if (
                hud.DrawEffectAt(
                    kMarkEffect,
                    battle.timerMarkRunning,
                    battle.timerMarkX,
                    battle.timerMarkY,
                    battle.mirrored != 0 ? 1 : 0
                ) == 1
            )
            {
                battle.timerMarkRunning = 0;
            }

            break;
    }
}

// swd3e.exe 0x00467B50: one frame of the field fade (while any step is set): `counting` counts its frames down; while
// frames are left (not negative) the levels move by the steps, otherwise the steps take the fade's end levels (the
// original copies them into the steps, not the levels). The field rows of the frame are tinted by the levels.
void Game::FieldFadeFrame(int counting)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).FieldFadeFrameAdvance(counting, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00469BC0: while no unit acts and the battle is not BattleState::LostQuietly, a side that is all down or
// turned to stone (Stone) loses: the party (auto, guest and ghost units and the defeated left out; the count against
// the roles less ghostCount, the escorts and the guests, in 8 bits) unless endFade, the stone roles counted as defeated
// and the battle state 0x67; then, unless standingCounted, the standing enemies, counted as defeated, standingCounted
// set, the auto battle off and the battle state 0x63. 1 when a side lost.
int Game::CheckStoneSides()
{
    BattleState& battle = this->battleState;

    if (battle.actingUnit != -1 || battle.result == BattleState::LostQuietly)
    {
        return 0;
    }

    u8 stoneRoles = 0;

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        BattleRole& role = this->battleRoles[index];

        if (role.AutoControl() != 1 && role.GuestControl() != 1 && role.Ghost() != 1 && !role.IsDefeated() &&
            role.HasEffectBits(BattleUnit::Stone) == 1)
        {
            ++stoneRoles;
        }
    }

    const auto partyRoles = static_cast<u8>(
        static_cast<u8>(battle.roleCount) - static_cast<u8>(battle.ghostCount) - static_cast<u8>(battle.escortCount) -
        static_cast<u8>(battle.guestCount)
    );

    if (stoneRoles != 0 && battle.defeatedRoles + stoneRoles >= partyRoles && battle.endFade == 0)
    {
        battle.defeatedRoles = static_cast<u8>(battle.defeatedRoles + stoneRoles);
        battle.result = BattleState::BattleLost;
        return 1;
    }

    if (battle.standingCounted != 0)
    {
        return 0;
    }

    u8 stoneEnemies = 0;

    for (u32 index = 0; index < battle.enemyCount; ++index)
    {
        BattleEnemy& enemy = this->battleEnemies[index];

        if (!enemy.IsDefeated() && enemy.HasEffectBits(BattleUnit::Stone) == 1)
        {
            ++stoneEnemies;
        }
    }

    if (stoneEnemies == 0 || battle.enemiesGone + stoneEnemies < static_cast<i32>(battle.enemyCount) ||
        battle.endFade != 0)
    {
        return 0;
    }

    battle.enemiesGone = static_cast<u8>(battle.enemiesGone + stoneEnemies);
    battle.standingCounted = 1;
    battle.autoBattle = 0;
    battle.result = BattleState::BattleWon;
    return 1;
}

// swd3e.exe 0x00469D80: the lasting poisons of one side spread (the enemies with `enemies`, the party roles
// otherwise): each unit counts its poison turn, and one poisoned more than three turns passes it (its base and level)
// to a unit of its side picked at random (0..its count - 1), not itself, defeated or with standingAside, nor for the
// roles a ghost, a MarkedDefeated or an auto role. The enemies' pick is checked on the role of that index (as in the
// original; past the ten roles the original reads after them, the poison does not spread here).
void Game::SpreadPoison(int enemies)
{
    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;

    if (enemies != 0)
    {
        for (u32 index = 0; index < battle.enemyCount; ++index)
        {
            BattleEnemy& enemy = this->battleEnemies[index];
            enemy.CountPoisonTurn();

            if (!enemy.PoisonLasted())
            {
                continue;
            }

            const auto pick = static_cast<u16>(services.random.Below(battle.enemyCount));

            if (pick >= this->battleRoles.size())
            {
                continue;
            }

            const BattleRole& checked = this->battleRoles[pick];

            if (!checked.IsDefeated() && checked.standingAside != 1 && pick != index)
            {
                const u8 level = enemy.poisonLevel;
                this->battleEnemies[pick].AddPoison(services, enemy.PoisonBase(), level);
            }
        }

        return;
    }

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        BattleRole& role = this->battleRoles[index];
        role.CountPoisonTurn();

        if (!role.PoisonLasted())
        {
            continue;
        }

        const auto pick = static_cast<u16>(services.random.Below(battle.roleCount));
        BattleRole& target = this->battleRoles[pick];

        if (!target.IsDefeated() && target.standingAside != 1 && target.Ghost() != 1 && target.MarkedDefeated() != 1 &&
            target.AutoControl() != 1 && pick != index)
        {
            const u8 level = role.poisonLevel;
            target.AddPoison(services, role.PoisonBase(), level);
        }
    }
}

// swd3e.exe 0x0046A000: one frame of the 陰陽 command of role `role`: its damage 0x960 percent of the proficiency of
// kind Thunder plus 100 (hitDamage, lastDamage) while the cast pose of act 0x1775 plays; once it is done (1) the grey
// band closes (2) and every standing enemy takes it: by the side of the coin (coinState) an enemy of the other kind
// (ObjectYang, 1 on 陽, 0 on 陰) is healed (minus the damage, HealTarget), the others are hit (flag 2BC0 raised),
// the number shown (at most 9999) after the hit picture 0x2389; one defeated becomes lastFelled (its felledUnits entry
// set), flashes the field (defeat pose 6) and whitens the frame. 0 while the pose plays.
int Game::YinYangAttack(int role)
{
    constexpr int kYinYangScale = 0x960;  // YinYangAttack (swd3e): the damage in percent of the proficiency
    constexpr int kYinYangBase = 100;
    constexpr i32 kYinYangAct = 0x1775;  // the act after the cast pose
    constexpr u16 kYinYangHitPicture = 0x2389;
    constexpr i32 kYinYangMost = 0x270F;  // the number shown is at most 9999
    constexpr u8 kYinYangDefeatPose = 6;

    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;
    BattleRole& caster = this->battleRoles[static_cast<std::size_t>(role)];
    const bool yang = static_cast<u16>(this->battleHud.coinState) != 0;
    const auto proficiency = static_cast<u16>(caster.AccessoryProficiency(
        static_cast<u16>(AccessoryKind::Thunder),
        this->party.fame.lists[Fame::ProficiencyList]
    ));
    battle.hitDamage = kYinYangScale * proficiency / BattleUnit::Percent + kYinYangBase;
    battle.lastDamage = battle.hitDamage;

    if (caster.CastPoseFrame(services, kYinYangAct) != 1)
    {
        return 0;
    }

    battle.grayBandState = BattleState::GrayBandCloses;

    for (u32 index = 0; index < battle.enemyCount; ++index)
    {
        BattleEnemy& enemy = this->battleEnemies[index];

        if (enemy.IsDefeated())
        {
            continue;
        }

        battle.lastDamage = battle.hitDamage;
        enemy.PushTarget(kYinYangHitPicture);
        const bool healed = yang ? enemy.ObjectYang() == 1 : enemy.ObjectYang() == 0;

        if (healed)
        {
            battle.lastDamage = -battle.lastDamage;
            enemy.PushTarget(BattleUnit::HealTarget);
        }
        else
        {
            enemy.Stagger(battle);
        }

        if (battle.lastDamage >= kYinYangMost)
        {
            battle.lastDamage = kYinYangMost;
        }

        enemy.SetDamageDigits(services, battle.lastDamage);
        enemy.StepTargetCount(services, 1);

        if (enemy.Damage(services, battle.lastDamage, 0, 0) == 1)
        {
            battle.lastFelled = static_cast<u16>(index);
            battle.felledUnits[index] = static_cast<i32>(index);
            battle.flashing = 1;
            enemy.SetDefeatPose(kYinYangDefeatPose);
            std::fill_n(
                this->drawSurface,
                static_cast<std::size_t>(Display::Width) * Display::Height,
                Painter::WhitePixel
            );
        }
    }

    battle.hitDamage = 0;
    battle.lastDamage = 0;
    return 1;
}

// swd3e.exe 0x0046A320: the party role (1-based) an enemy aims at by `criterion` (its low byte): 1 the fewest hit
// points, 2 the most spirit, 3 the most stamina, 4 the least agility, 5 the least defence, 6 the most attack bonus
// (16-bit compares, signed for 2 and 3, unsigned for 4..6); 0 for other criteria or without a party role to aim at
// (none past the escorts and ghostCount). The reference is the value of the first standing party member; every later
// role (from the second) that beats it is taken in turn, so the last one does.
u32 Game::PickRoleTarget(i16 criterion)
{
    constexpr i8 kTargetFewestHitPoints = 1;  // PickRoleTarget (swd3e): the criteria
    constexpr i8 kTargetMostSpirit = 2;
    constexpr i8 kTargetMostStamina = 3;
    constexpr i8 kTargetLeastAgility = 4;
    constexpr i8 kTargetLeastDefense = 5;
    constexpr i8 kTargetMostAttack = 6;

    BattleState& battle = this->battleState;
    const auto kind = static_cast<i8>(criterion);

    if (kind < kTargetFewestHitPoints || kind > kTargetMostAttack)
    {
        return 0;
    }

    auto value = [kind](const BattleRole& role) -> i32
    {
        u16 maximum = 0;
        u16 have = 0;
        i32 hitPoints = 0;
        i32 most = 0;

        switch (kind)
        {
            case kTargetFewestHitPoints:
                role.GetHitPoints(hitPoints, most);
                return hitPoints;

            case kTargetMostSpirit:
                role.GetSpirit(maximum, have);
                return static_cast<i16>(have);

            case kTargetMostStamina:
                role.GetStamina(maximum, have);
                return static_cast<i16>(have);

            case kTargetLeastAgility:
                return static_cast<u16>(role.RoleAgility());

            case kTargetLeastDefense:
                return static_cast<u16>(role.Defense());

            default:
                return role.RoleAttackBonus();
        }
    };

    auto beats = [kind](i32 candidate, i32 reference)
    {
        switch (kind)
        {
            case kTargetFewestHitPoints:
            case kTargetLeastAgility:
            case kTargetLeastDefense:
                return candidate < reference;

            default:
                return candidate > reference;
        }
    };

    const u32 limit = battle.roleCount - battle.ghostCount - battle.escortCount;

    if (limit < 1)
    {
        return 0;
    }

    u32 chosen = 1;
    i32 reference = value(this->battleRoles[0]);

    while (true)
    {
        const BattleRole& role = this->battleRoles[chosen - 1];

        if (!role.IsDefeated() && role.PartyMember() != 0)
        {
            break;
        }

        // The next role's value (past the ten roles the original reads after them; none is needed then).
        if (chosen < this->battleRoles.size())
        {
            reference = value(this->battleRoles[chosen]);
        }

        if (++chosen > limit)
        {
            return 0;
        }
    }

    for (u32 at = 1; at < battle.roleCount; ++at)
    {
        const BattleRole& role = this->battleRoles[at];

        if (!role.IsDefeated() && role.PartyMember() != 0 && beats(value(role), reference))
        {
            chosen = at + 1;
        }
    }

    return chosen;
}

// swd3e.exe 0x0046ACB0: the next slot record taken into `taken`: the records of held roles (IsHeld) at the
// front are passed over, the first role (unit 20) not counting as one; a used record taken is removed (the later ones
// move up, the free ones after the used ones cleared). The original reads past the records when all are held; the
// search stops there here.
void Game::TakeSlotRecord(BattleSlotRecord& taken)
{
    BattleState& battle = this->battleState;
    std::size_t at = 0;

    while (at < battle.slotRecords.size())
    {
        const i32 unit = battle.slotRecords[at].unit;

        if (unit <= BattleState::FirstRoleUnit ||
            this->battleRoles[static_cast<std::size_t>(unit - BattleState::FirstRoleUnit)].IsHeld() != 1)
        {
            break;
        }

        ++at;
    }

    battle.TakeSlotRecordAt(at, taken);
}

// swd3e.exe 0x00464E70: one frame of the damage numbers of role `index` (`role` 1) or enemy `index`; 1 once they are
// done
int Game::DamageNumbersFrame(int index, int role)
{
    BattleServices& services = this->battleServices;
    const auto at = static_cast<std::size_t>(index);
    BattleUnit& unit =
        role == 1 ? static_cast<BattleUnit&>(this->battleRoles[at]) : static_cast<BattleUnit&>(this->battleEnemies[at]);
    return unit.DrawDamageNumbers(services) == 1 ? 1 : 0;
}

// swd3e.exe 0x00469930: the units in draw order show their guard text and their damage numbers, then take their
// pending damage: a unit that does has its felledUnits entry set to its index and the slot record of that index
// removed. A role whose numbers are done (its slotTargets entry cleared) or whose damage is taken sets damageShown;
// then, out of the menu, with the talisman ghost (ghostSlot) obeying, the first role standing below half its hit points
// and no rescue yet, the ghost heals it when it can spend its spirit (kGhostRescuePercent): its act kGhostRescueAct,
// its order put first in the slot records and ghostRescued set. An enemy's numbers set nothing.
void Game::ApplyHits()
{
    constexpr u32 kGhostRescueAct = 0x17B7;    // ApplyHits: the act of the ghost healing its master (swd3e)
    constexpr int kGhostRescuePercent = 0x50;  // of the master's hit points

    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;
    const auto units = static_cast<std::size_t>(battle.roleCount + battle.enemyCount);

    for (std::size_t order = 0; order < units; ++order)
    {
        const i32 unitId = battle.drawOrder[order];

        if (unitId < BattleState::FirstRoleUnit)
        {
            const auto at = static_cast<std::size_t>(unitId);
            BattleEnemy& enemy = this->battleEnemies[at];
            enemy.DrawGuardText(services);
            this->DamageNumbersFrame(unitId, 0);

            if (enemy.ApplyPendingDamage(services))
            {
                battle.felledUnits[at] = unitId;
                battle.RemoveSlotRecord(unitId);
            }

            continue;
        }

        const int index = unitId - BattleState::FirstRoleUnit;
        const auto at = static_cast<std::size_t>(index);
        BattleRole& role = this->battleRoles[at];
        role.DrawGuardText(services);

        if (this->DamageNumbersFrame(index, 1) == 1)
        {
            battle.damageShown = 1;
            battle.slotTargets[at] = -1;
        }

        if (role.ApplyPendingDamage(services))
        {
            battle.damageShown = 1;
            battle.felledUnits[at] = index;
            battle.RemoveSlotRecord(index);
        }

        if (battle.damageShown != 1)
        {
            continue;
        }

        battle.damageShown = 0;
        const auto ghostAt = static_cast<std::size_t>(battle.ghostSlot);
        BattleRole& ghost = this->battleRoles[ghostAt];
        BattleRole& master = this->battleRoles[0];

        if (battle.result != 0 || ghost.GhostObeys(services) != 1 || master.LowHitPoints(0) != 1 ||
            master.IsDefeated() || battle.ghostRescued != 0)
        {
            continue;
        }

        i32 hitPoints = 0;
        i32 maximum = 0;
        master.GetHitPoints(hitPoints, maximum);

        if (ghost.SpendGhostSpirit(hitPoints, maximum, kGhostRescuePercent) != 1)
        {
            continue;
        }

        battle.usedItemActs[ghostAt] = static_cast<i32>(kGhostRescueAct);
        battle.aimTarget = 1;
        battle.pendingOrders[ghostAt].atParty = 1;
        ghost.Retarget(0);
        battle.InsertSlotRecord(1, battle.ghostSlot + BattleState::FirstRoleUnit, 0);
        battle.battleBusy = 1;
        // The rebuild (deviations.md): with the active time battle a turn taken does not stop the battle, as in swd32.
        battle.turnPending = battle.activeTime ? battle.turnPending : 1;
        battle.ghostRescued = 1;
    }
}

// swd3e.exe 0x00473150: the next enemy takes its turn: enemy actingEnemy (0 past the enemies); a defeated one passes
// on through orderStep (1-based in enemyOrder, wrapping) for at most enemyCount tries, after which the battle state
// is 1. The enemy is marked (SetOutline 1), aimed at (aimTarget, 1-based) and pointed at (kEnemyPointer, slot 0, the
// middle of its shadow; a rectangle the unit leaves unset is 0 here, uninitialised in the original).
void Game::NextEnemyTurn()
{
    constexpr int kEnemyPointer = 0x2393;  // NextEnemyTurn: the pointer over the enemy taking its turn (swd3e)

    BattleState& battle = this->battleState;
    const auto count = static_cast<i32>(battle.enemyCount);

    if (battle.actingEnemy >= count)
    {
        battle.actingEnemy = 0;
    }

    if (this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
    {
        int tries = 0;

        while (true)
        {
            if (++battle.orderStep > count)
            {
                battle.orderStep = 1;
            }

            battle.actingEnemy = battle.enemyOrder[static_cast<std::size_t>(battle.orderStep - 1)];

            if (++tries >= count)
            {
                battle.result = kTurnsRunning;
                break;
            }

            if (!this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].IsDefeated())
            {
                break;
            }
        }
    }

    this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].SetOutline(1);
    battle.choiceReady = 1;
    battle.aimTarget = battle.actingEnemy + 1;
    UnitRect rect;
    this->battleEnemies[static_cast<std::size_t>(battle.actingEnemy)].GetShadowRect(this->battleServices, rect);
    this->battleHud.DrawSlotAnimation(kEnemyPointer, 0, rect.x + (rect.width >> 1), rect.y + (rect.height >> 1));
}

// swd3e.exe 0x00473270: the party role whose turn follows: orderStep steps (1-based, wrapping over the party roles)
// through RoleCycle until it names the current unit's role, which aimTarget then aims at (1-based). With the ghost
// the party roles reach past the cycle: the original reads on (RoleCycleRead). It loops for ever when the cycle never
// names the role.
void Game::NextRoleTurn()
{
    BattleState& battle = this->battleState;
    const auto roles = static_cast<i32>(battle.roleCount - battle.escortCount - battle.guestCount);
    const i32 wanted = battle.currentUnit - BattleState::FirstRoleUnit;
    i32 at = battle.orderStep;
    int steps = 0;

    while (true)
    {
        if (++at > roles)
        {
            at = 1;
        }

        if (battle.RoleCycleRead(at) == wanted)
        {
            break;
        }

        // Every place read once without the role: the original never ends.
        if (++steps > std::max(roles, 1))
        {
            Hang();
        }
    }

    battle.orderStep = at;
    battle.aimTarget = wanted + 1;
    battle.actingEnemy = 0;
    battle.choiceReady = 1;
}

// The rebuild's auto combo (deviations.md): whether role unit `unit` attacks with 連擊 in the auto battle (the setting
// on, the role wearing its accessory with the stamina for it), as when it is chosen from the menu.
bool Game::AutoCombo(i32 unit)
{
    const i32 index = unit - BattleState::FirstRoleUnit;

    if (!this->config.autoCombo || index < 0 || static_cast<std::size_t>(index) >= this->battleRoles.size())
    {
        return false;
    }

    BattleRole& role = this->battleRoles[static_cast<std::size_t>(index)];
    const bool wears = std::any_of(
        role.accessories.begin(),
        role.accessories.end(),
        [](const ObjectRecord& accessory)
        {
            return accessory.data.actionKind == static_cast<u16>(AccessoryKind::RepeatAttack);
        }
    );
    return wears && role.CanUseAccessory(static_cast<u16>(AccessoryKind::RepeatAttack)) == 1;
}

// The rebuild's auto combo (deviations.md): whether role unit `unit` attacks the whole enemy side with 群攻 in the
// auto battle when it cannot with 連擊 (the setting on, the role wearing its accessory with the stamina for it), as
// when it is chosen from the menu.
bool Game::AutoGroupAttack(i32 unit)
{
    const i32 index = unit - BattleState::FirstRoleUnit;

    if (!this->config.autoCombo || index < 0 || static_cast<std::size_t>(index) >= this->battleRoles.size())
    {
        return false;
    }

    BattleRole& role = this->battleRoles[static_cast<std::size_t>(index)];
    const bool wears = std::any_of(
        role.accessories.begin(),
        role.accessories.end(),
        [](const ObjectRecord& accessory)
        {
            return accessory.data.actionKind == static_cast<u16>(AccessoryKind::GroupAttack);
        }
    );
    return wears && role.CanUseAccessory(static_cast<u16>(AccessoryKind::GroupAttack)) == 1;
}

// The rebuild's auto combo (deviations.md): the command of an attack of role unit `unit` in the auto battle: 連擊
// when it can, else 群攻 when it can, else the attack.
i32 Game::AutoAttackCommand(i32 unit)
{
    if (this->AutoCombo(unit))
    {
        return BattleState::AimedCommand15;
    }

    if (this->AutoGroupAttack(unit))
    {
        return BattleState::GroupAttackCommand;
    }

    return BattleState::AttackCommand;
}

// swd3e.exe 0x00467CF0: the auto battle takes the current role's turn (unless in battle state 3): with no remembered
// enemy (autoTarget) the state becomes 3; otherwise the role acts on it (aimTarget); a defeated enemy gives way to the
// first standing one, and with none the auto battle ends. The rebuild's auto combo attacks with 連擊 instead when it
// can (deviations.md).
void Game::AutoBattleTurn()
{
    BattleState& battle = this->battleState;

    if (battle.autoBattle != 1 || battle.currentUnit == 0 || battle.result == kTurnState)
    {
        return;
    }

    battle.turnCommand = 1;
    battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = 1;

    // The rebuild's auto combo (deviations.md): the attack with 連擊, else 群攻, when the role can.
    const i32 command = this->AutoAttackCommand(battle.currentUnit);

    if (battle.autoTarget == -1)
    {
        // The rebuild's auto combo (deviations.md): the attack aimed now with 連擊 or 群攻 (the whole side, as the
        // menu's 群攻 aims) when it can (the aim taken in battle state 3 takes the menu's command).
        if (command != BattleState::AttackCommand)
        {
            battle.turnCommand = command;
            battle.turnTaken[static_cast<std::size_t>(battle.currentUnit)] = command;
            battle.menuCommand = command;
        }

        if (command == BattleState::GroupAttackCommand)
        {
            battle.unk577284 = 1;
        }

        battle.choiceReady = 1;
        battle.result = kTurnState;
        return;
    }

    // The rebuild's auto combo (deviations.md): 群攻 takes the whole side as the menu's 群攻 confirmed does
    // (ConfirmTarget: its order on every standing enemy), aimed at the remembered enemy.
    if (command == BattleState::GroupAttackCommand)
    {
        battle.menuCommand = command;
        battle.unk577284 = 1;
        battle.choiceReady = 1;
        battle.mouseMode = 0;
        battle.aimTarget = battle.autoTarget;
        this->ConfirmTarget();
        return;
    }

    battle.turnUnit = battle.currentUnit;
    battle.currentUnit = 0;
    battle.unk57725C = 1;
    BattleRole& role = this->battleRoles[static_cast<std::size_t>(battle.turnUnit - BattleState::FirstRoleUnit)];
    role.SetTarget(1);
    battle.aimTarget = battle.autoTarget;
    battle.result = 0;
    battle.mouseMode = 0;
    battle.choiceReady = 0;

    if (command == BattleState::AimedCommand15)
    {
        battle.turnCommand = BattleState::AimedCommand15;
        battle.turnTaken[static_cast<std::size_t>(battle.turnUnit)] = BattleState::AimedCommand15;
    }

    if (!this->battleEnemies[static_cast<std::size_t>(battle.aimTarget - 1)].IsDefeated())
    {
        return;
    }

    for (u32 enemy = 0; enemy < battle.enemyCount; ++enemy)
    {
        if (!this->battleEnemies[enemy].IsDefeated())
        {
            battle.aimTarget = static_cast<i32>(enemy) + 1;
            return;
        }
    }

    role.SetTarget(0);
    battle.turnCommand = 0;
    battle.aimTarget = 1;
    battle.autoTarget = -1;
    battle.turnTaken[static_cast<std::size_t>(battle.turnUnit)] = 0;
    battle.autoBattle = 0;
}

// swd3e.exe 0x00477EE0: the first party role (not auto, guest, ghost or defeated) whose accessory proficiency has just
// filled (FinishProficiency): its object read into lastObject (the description freed), its name kept in lastLearned
// for the message, learnedPending set and levelUpRole the role. An object that turns into another (masteryValue)
// empties the worn accessory of that id (its name 無 over four cleared bytes, the rest of its record kept), adds the
// new object to the inventory and keeps its name in evolvedName (cleared first).
void Game::AnnounceMastery()
{
    constexpr std::size_t kClearedNameStart = 4;  // AnnounceMastery: the name bytes of an emptied accessory cleared

    BattleState& battle = this->battleState;
    battle.evolvedName.clear();

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        BattleRole& role = this->battleRoles[index];

        if (role.AutoControl() == 1 || role.GuestControl() == 1 || role.Ghost() == 1 || role.IsDefeated())
        {
            continue;
        }

        const u16 finished = role.FinishProficiency(this->party.fame.lists[Fame::ProficiencyList]);

        if (finished == 0)
        {
            continue;
        }

        this->database.LoadObject(battle.lastObject, finished);
        Database::FreeDescription(battle.lastObject);
        battle.learnedPending = 1;
        battle.lastLearned.name = ObjectName(battle.lastObject);
        battle.levelUpRole = static_cast<u8>(index);
        const u16 evolved = battle.lastObject.data.masteryValue;

        if (evolved == 0)
        {
            return;
        }

        const auto first =
            static_cast<std::size_t>(battle.partyRoles[index]) * Party::SlotsPerRole + BattleRole::FirstAccessorySlot;

        for (std::size_t slot = 0; slot < BattleState::AccessorySlots; ++slot)
        {
            const std::unique_ptr<ItemNode>& node = this->party.equipment[first + slot];

            // A missing slot is read through a null pointer in the original.
            // A word compare (0x00477FC0).
            if (node == nullptr || node->id != finished)
            {
                continue;
            }

            node->id = ItemNode::Empty;
            node->count = 1;
            node->pending = 0;
            node->workCount = 0;
            std::fill_n(node->record.data.name.begin(), kClearedNameStart, '\0');
            const std::string empty = Big5(ItemNode::EmptyName);
            std::copy(empty.begin(), empty.end(), node->record.data.name.begin());
            AddOneItem(this->party.inventory, evolved, 1, this->database);
            this->database.LoadObject(battle.lastObject, evolved);
            Database::FreeDescription(battle.lastObject);
            battle.evolvedName = ObjectName(battle.lastObject);
            return;
        }

        return;
    }
}

// swd3e.exe 0x00476200: the 戰鬥勝利 panel. The first time (the gold not yet given, bit 15 of battleGold): the meter is
// reset, the music and the sounds stop, BattleState::VictorySound plays; unless allDefeatedByCast each enemy's drop is
// added to the inventory as pending and to the loot list (a new object at the end, at most LootSlots of them); the
// roulette's experienceBonus raises the experience and moneyTimes multiplies the gold; each party role (not auto,
// guest, ghost or defeated) below the level cap (levelCap) and not turned to stone gains battleExperience experience,
// and unless allDefeatedByCast every worn accessory battleProficiency proficiency (accessoryGained when one counts)
// and, with a next special, its battle count 1 (2 against three enemies or more); its main act restarts and its effects
// end; then the gold is given and the bonuses cleared. Once the panel has grown, the experience, the gold and the
// proficiency are shown.
void Game::DrawVictoryPanel()
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawVictoryPanelAdvance(scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00476650: the 升級 panel while a role levels up (levelUpRole) or a skill was learned (learnedPending): a
// shade with a title and a body frame; once the panel has grown, "<name>升第<level>級" of the role that levelled up.
void Game::DrawLevelUpPanel()
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawLevelUpPanelAdvance(scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x004767D0: the first party role (not auto, guest or ghost) with the experience of its next level (below
// the level cap) levels up: the record is kept in levelUpBefore, the next level's maxima and attributes (LevelUp of
// both levels; a skill learned sets learnedPending) are added to it as the difference, hit points, spirit and stamina
// refilled, its level and experience mark taken; levelUpRole becomes the role and the level-up sound plays. Otherwise
// levelUpRole is BattleState::NoLevelUp. unk577A70 is set either way.
void Game::CheckLevelUps()
{
    constexpr u16 kLevelUpSound = 0x12B;

    BattleState& battle = this->battleState;

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        const BattleRole& unit = this->battleRoles[index];

        if (unit.AutoControl() == 1 || unit.GuestControl() == 1 || unit.Ghost() == 1)
        {
            continue;
        }

        const auto role = battle.partyRoles[index];
        RoleRecord& record = this->party.roles[static_cast<std::size_t>(role)];
        const int next = record.level + 1;
        u32 needed = 0;

        if (record.level >= battle.levelCap ||
            (this->database.LoadLevelEntry(role + 1, next, needed), record.totalExperience < static_cast<i32>(needed)))
        {
            battle.levelUpRole = BattleState::NoLevelUp;
            continue;
        }

        RoleRecord before;
        RoleRecord after;
        battle.levelUpBefore = record;
        LevelUp(
            before,
            role + 1,
            record.level,
            battle.learnedPending,
            this->party,
            this->database,
            battle.lastLearned,
            this->errors
        );
        LevelUp(
            after,
            role + 1,
            next,
            battle.learnedPending,
            this->party,
            this->database,
            battle.lastLearned,
            this->errors
        );
        record.level = after.level;
        record.experience = after.experience;
        record.maxHitPoints = static_cast<i16>(record.maxHitPoints + after.maxHitPoints - before.maxHitPoints);
        record.hitPoints = record.maxHitPoints;
        record.maxSpirit = static_cast<i16>(record.maxSpirit + after.maxSpirit - before.maxSpirit);
        record.spirit = record.maxSpirit;
        record.maxStamina = static_cast<i16>(record.maxStamina + after.maxStamina - before.maxStamina);
        record.stamina = record.maxStamina;
        record.strength = static_cast<i16>(record.strength + after.strength - before.strength);
        record.endurance = static_cast<i16>(record.endurance + after.endurance - before.endurance);
        record.wisdom = static_cast<i16>(record.wisdom + after.wisdom - before.wisdom);
        record.agility = static_cast<i16>(record.agility + after.agility - before.agility);
        record.rapport = static_cast<i16>(record.rapport + after.rapport - before.rapport);
        record.reaction = static_cast<i16>(record.reaction + after.reaction - before.reaction);
        record.ailmentChance = static_cast<i16>(record.ailmentChance + after.ailmentChance - before.ailmentChance);
        record.evasion = static_cast<i16>(record.evasion + after.evasion - before.evasion);
        battle.levelUpRole = static_cast<u8>(index);
        this->audio.StopSound(BattleState::VictorySound);
        this->audio.PlaySound(kLevelUpSound, this->config.soundVolume);
        break;
    }

    battle.unk577A70 = 1;
}

// swd3e.exe 0x00476A90: party role `role` raised level by level up to `level` (below the level cap): each step keeps
// the record in levelUpBefore and adds the difference of the two levels' records (LevelUp; the learned flag goes to a
// local the original leaves unset) to the maxima and attributes (hit points, spirit and stamina refilled), takes the
// next level, its experience mark, and adds the difference of the marks to the total experience.
void Game::RaiseLevel(u16 role, u16 level)
{
    BattleState& battle = this->battleState;
    RoleRecord& record = this->party.roles[role];
    i32 learned = 0;

    for (u32 at = record.level; at < level && at < battle.levelCap; ++at)
    {
        RoleRecord before;
        RoleRecord after;
        battle.levelUpBefore = record;
        LevelUp(
            before,
            role + 1,
            static_cast<int>(at),
            learned,
            this->party,
            this->database,
            battle.lastLearned,
            this->errors
        );
        LevelUp(
            after,
            role + 1,
            static_cast<int>(at) + 1,
            learned,
            this->party,
            this->database,
            battle.lastLearned,
            this->errors
        );
        record.level = after.level;
        record.experience = after.experience;
        record.totalExperience += after.experience - before.experience;
        record.maxHitPoints = static_cast<i16>(record.maxHitPoints + after.maxHitPoints - before.maxHitPoints);
        record.hitPoints = record.maxHitPoints;
        record.maxSpirit = static_cast<i16>(record.maxSpirit + after.maxSpirit - before.maxSpirit);
        record.spirit = record.maxSpirit;
        record.maxStamina = static_cast<i16>(record.maxStamina + after.maxStamina - before.maxStamina);
        record.stamina = record.maxStamina;
        record.strength = static_cast<i16>(record.strength + after.strength - before.strength);
        record.endurance = static_cast<i16>(record.endurance + after.endurance - before.endurance);
        record.wisdom = static_cast<i16>(record.wisdom + after.wisdom - before.wisdom);
        record.agility = static_cast<i16>(record.agility + after.agility - before.agility);
        record.rapport = static_cast<i16>(record.rapport + after.rapport - before.rapport);
        record.reaction = static_cast<i16>(record.reaction + after.reaction - before.reaction);
        record.ailmentChance = static_cast<i16>(record.ailmentChance + after.ailmentChance - before.ailmentChance);
        record.evasion = static_cast<i16>(record.evasion + after.evasion - before.evasion);
    }
}

// swd3e.exe 0x004776B0: the box of a new spell (%s學到新奇術) of the role that levelled up
void Game::DrawNewSpell()
{
    static constexpr std::u8string_view kNewSpellLine = u8"%s學到新奇術";  // 0x004BF830

    this->DrawLearnedBox(kNewSpellLine, false);
}

// swd3e.exe 0x00477850: the box of a new special skill (%s學到新絕技), with BattleState::LearnedSound as it opens
void Game::DrawNewSpecial()
{
    static constexpr std::u8string_view kNewSpecialLine = u8"%s學到新絕技";  // 0x004BF840

    this->DrawLearnedBox(kNewSpecialLine, true);
}

// The box of 0x004776B0 and 0x00477850 (inline in each): while a skill was learned (learnedPending), the line with the
// role's name in a box as wide as it (20 pixels per two bytes), grown open; then the line in white and the skill's
// name in brackets, centred below it on a dark background.
void Game::DrawLearnedBox(std::u8string_view line, bool sound)
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawLearnedBoxAdvance(line, sound, scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00477A00: the first battle role (not auto, guest, ghost or defeated) whose next special skill is not
// exhausted (battle block [3] not -1) and has fought enough battles learns it: its first type 0x14 skill (from
// Party::skills by party role) sets, while [3] is not yet marked, the battle block's needed battles ([2], the skill's
// counterMax) and next special ([3], its masteryValue with bit 31). With [1] battles at least [2] and a next special,
// the special is appended to the list, its name kept for the message (learnedPending, levelUpRole the role) and the
// block restarted from it (-1 without a further one); no other role learns in the same call.
void Game::LearnSpecials()
{
    constexpr std::size_t kNeededBattles = 2;  // RoleBattleBlock::unk00: the battles the next special needs
    constexpr u16 kSpecialType = 0x14;         // the skill type LearnSpecials reads (swd3e; swd32 0x1F)

    BattleState& battle = this->battleState;

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        BattleRole& role = this->battleRoles[index];
        const auto partyRole = static_cast<std::size_t>(battle.partyRoles[index]);
        RoleBattleBlock& block = this->party.battleBlocks[partyRole];
        std::unique_ptr<ItemNode>& list = this->party.skills[partyRole];

        // An empty list is read through a null pointer in the original.
        if (role.AutoControl() == 1 || role.GuestControl() == 1 || role.Ghost() == 1 || role.IsDefeated() ||
            block.values[RoleBattleBlock::NextSpecial] == RoleBattleBlock::NoSpecial || list == nullptr)
        {
            continue;
        }

        for (ItemNode* node = list->next.get(); node != nullptr; node = node->next.get())
        {
            if (node->record.data.category != kSpecialType || block.values[RoleBattleBlock::NextSpecial] < 0)
            {
                continue;
            }

            this->database.LoadObject(battle.lastObject, node->id);
            Database::FreeDescription(battle.lastObject);
            block.values[kNeededBattles] = battle.lastObject.data.counterMax;
            block.values[RoleBattleBlock::NextSpecial] =
                static_cast<i32>(battle.lastObject.data.masteryValue | RoleBattleBlock::SpecialMark);
        }

        if (block.values[BattleState::BattlesFought] < block.values[kNeededBattles] ||
            (static_cast<u32>(block.values[RoleBattleBlock::NextSpecial]) & RoleBattleBlock::SpecialIdMask) == 0)
        {
            continue;
        }

        const auto id = static_cast<u16>(block.values[RoleBattleBlock::NextSpecial]);
        this->database.LoadObject(battle.lastObject, id);
        Database::FreeDescription(battle.lastObject);
        ItemNode* last = list.get();

        while (last->next != nullptr)
        {
            last = last->next.get();
        }

        last->next = std::make_unique<ItemNode>();
        ItemNode& learned = *last->next;
        learned.id = id;
        this->database.LoadObject(learned.record, id);
        battle.learnedPending = 1;
        battle.lastLearned.name = ObjectName(learned.record);
        battle.levelUpRole = static_cast<u8>(index);
        block.values[BattleState::BattlesFought] = 0;
        block.values[kNeededBattles] = battle.lastObject.data.counterMax;
        block.values[RoleBattleBlock::NextSpecial] =
            static_cast<i32>(battle.lastObject.data.masteryValue | RoleBattleBlock::SpecialMark);

        if (battle.lastObject.data.masteryValue == 0)
        {
            block.values[RoleBattleBlock::NextSpecial] = RoleBattleBlock::NoSpecial;
        }

        return;
    }
}

// swd3e.exe 0x00476CB0: the stats of the role that levelled up (levelUpRole): its name over a frame of the seven
// values before the level-up (levelUpBefore); once grown, after BattleState::RollStart frames (levelUpFrames,
// BattleState::ShowNow shows at once) each value that rose shows " ==> " and the new value less a roll that counts down
// a point a frame (kRollSound each point), one after another: the maxima first, then the attributes (strength does not
// wait for the maxima, as in the original).
void Game::DrawLevelUpStats()
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawLevelUpStatsAdvance(scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00468480: the debug keys of the battle (with the debug mode). With a Ctrl key: F3 stops the music, F4
// toggles showRoleBlocks, F1 and X toggle debugOverlay and enemiesUnhurt, K starts a strong attack (強攻擊), Z refills
// the roles (vitals, fury and strong attributes), T draws the enemies' gauges again, D and R hurt the roles, V the
// enemies, F9 toggles skipping the talk, E ends the battle (0), C ends the spell and the acting unit (the original then
// resets the turn of role actingUnit - 20 and enemy actingUnit with actingUnit just set to -1: not done here), F5 slows
// the frames or restores them, F2 toggles the absolute spirit pact, W defeats the enemies. Without Ctrl: H and J move
// every unit and the background 10 pixels, T and Y set the slide mode. P toggles the snapshot in any mode. 1
// otherwise.
int Game::BattleDebugKeys()
{
    constexpr u32 kDebugPause = 0xC8;  // the debug keys
    constexpr u32 kDebugShortPause = 0x64;
    constexpr int kDebugMessageX = 0x208;
    constexpr int kDebugMessageY = 0xA;
    constexpr i16 kDebugMessageFrames = 0x1E;
    static constexpr std::u8string_view kStrongAttack = u8"強攻擊";    // 0x004BF3F0
    static constexpr std::u8string_view kNormalPact = u8"正常靈契";    // 0x004BF3E4
    static constexpr std::u8string_view kAbsolutePact = u8"絕對靈契";  // 0x004BF3D8
    constexpr i16 kRefill = -1;
    constexpr i16 kDebugAttack = 0x1964;  // swd3e (swd32: 0x26AC)
    constexpr i16 kDebugDefense = 0x9B;
    constexpr i16 kDebugAgility = 0x64;  // swd3e (swd32: 0xC8)
    constexpr int kSmallHurt = 0x32;     // swd3e: D hurts without a drain
    constexpr int kBigHurt = 0x1F4;      // swd3e: R
    constexpr i16 kBigDrain = -5;
    constexpr int kSlowFrameInterval = 0x64;  // swd3e: F5
    constexpr int kEnemyHurt = 10;
    constexpr int kDefeatHurt = 0x7530;
    constexpr int kToggleStates = 2;
    constexpr std::size_t kClearedTurnFirst = 10;  // swd3e: W clears turnTaken 10..19 (0x28 bytes from 0x0057604C)
    constexpr i16 kDebugStep = 10;

    BattleState& battle = this->battleState;
    BattleServices& services = this->battleServices;
    Input& input = this->input;

    auto pressed = [&input](int key)
    {
        return input.IsKeyDown(key) != 0;
    };

    auto pause = []
    {
        SleepMilliseconds(kDebugPause);
    };

    if (this->config.debugMode == 1)
    {
        if (pressed(Input::LeftControl) || pressed(Input::RightControl))
        {
            if (pressed(Input::F3))
            {
                this->audio.Queue().Switch(MusicQueue::Silence, MusicQueue::RepeatList, 0);
            }

            if (pressed(Input::F4))
            {
                SleepMilliseconds(kDebugShortPause);
                battle.showRoleBlocks = (battle.showRoleBlocks + 1) % kToggleStates;
            }

            if (pressed(Input::F1))
            {
                pause();
                battle.debugOverlay = battle.debugOverlay == 0 ? 1 : 0;
            }

            if (pressed(Input::X))
            {
                pause();
                battle.enemiesUnhurt = battle.enemiesUnhurt == 0 ? 1 : 0;
            }

            if (pressed(Input::K))
            {
                if (battle.criticalAttack == 0)
                {
                    battle.criticalAttack = 1;
                }

                this->battleMessages
                    .Add(kDebugMessageX, kDebugMessageY, kDebugMessageFrames, kStrongAttack, BattleMessage::Centered);
            }

            if (pressed(Input::Z))
            {
                pause();

                for (u32 index = 0; index < battle.roleCount; ++index)
                {
                    BattleRole& role = this->battleRoles[index];
                    role.SetVitals(kRefill, kRefill, kRefill);
                    role.AddFury(services, BattleUnit::FillFury);
                }

                for (u32 index = 0; index < battle.roleCount; ++index)
                {
                    this->battleRoles[index].SetAttributes(kDebugAttack, kDebugDefense, kDebugAgility);
                }
            }

            if (pressed(Input::T))
            {
                pause();

                for (u32 index = 0; index < battle.enemyCount; ++index)
                {
                    this->battleEnemies[index].RandomizeGauge(services, 1);
                }
            }

            auto hurtRoles = [this, &battle, &services](int hitPoints, i16 drain)
            {
                for (u32 index = 0; index < battle.roleCount; ++index)
                {
                    BattleRole& role = this->battleRoles[index];

                    if (role.AutoControl() != 1 && role.GuestControl() != 1)
                    {
                        role.Damage(services, hitPoints, drain, drain);
                    }
                }
            };

            if (pressed(Input::D))
            {
                pause();
                hurtRoles(kSmallHurt, 0);
            }

            if (pressed(Input::R))
            {
                SleepMilliseconds(kDebugShortPause);
                hurtRoles(kBigHurt, kBigDrain);
            }

            if (pressed(Input::V))
            {
                pause();

                for (u32 index = 0; index < battle.enemyCount; ++index)
                {
                    this->battleEnemies[index].Damage(services, kEnemyHurt, 0, 0);
                }
            }

            if (pressed(Input::F9))
            {
                pause();
                this->talk.skipAll = (this->talk.skipAll + 1) % kToggleStates;
            }

            if (pressed(Input::E))
            {
                this->audio.Queue().Switch(MusicQueue::Silence, MusicQueue::RepeatList, 0);
                this->audio.Queue().Switch(battle.musicBeforeBattle, MusicQueue::RepeatList, 0);
                this->EndBattle();
                return 0;
            }

            if (pressed(Input::C))
            {
                battle.spellStage = static_cast<u16>(battle.spellStage | BattleState::SpellOver);
                battle.turnPlaying = 0;
                battle.ClearActing();
                battle.battleBusy = 0;
                battle.turnPending = 0;
                battle.actingUnit = -1;

                if (battle.roleActing == 1)
                {
                    battle.roleActing = 0;
                }

                if (battle.hitsAllRoles == 1)
                {
                    battle.hitsAllRoles = 0;
                }
            }

            if (pressed(Input::F5))
            {
                if (battle.slowFrames != 0)
                {
                    this->state.SetFrameInterval(Game::FrameInterval);
                    battle.slowFrames = 0;
                }
                else
                {
                    this->state.SetFrameInterval(kSlowFrameInterval);
                    battle.slowFrames = 1;
                }
            }

            if (pressed(Input::F2))
            {
                pause();

                if (battle.sureAbsorb == 1)
                {
                    battle.panelFlags &= ~BattleState::AbsolutePactPanel;
                    battle.sureAbsorb = 0;
                    this->battleMessages
                        .Add(kDebugMessageX, kDebugMessageY, kDebugMessageFrames, kNormalPact, BattleMessage::Centered);
                }
                else
                {
                    battle.panelFlags |= BattleState::AbsolutePactPanel;
                    battle.sureAbsorb = 1;
                    this->battleMessages.Add(
                        kDebugMessageX,
                        kDebugMessageY,
                        kDebugMessageFrames,
                        kAbsolutePact,
                        BattleMessage::Centered
                    );
                }
            }

            if (pressed(Input::W))
            {
                for (u32 index = 0; index < battle.enemyCount; ++index)
                {
                    BattleEnemy& enemy = this->battleEnemies[index];

                    if (!enemy.IsDefeated())
                    {
                        battle.felledUnits[index] = static_cast<i32>(index);
                        battle.slotDamage[index] = 0;
                        enemy.Damage(services, kDefeatHurt, 0, 0);
                    }
                }

                battle.felledCount = static_cast<i32>(battle.enemyCount);
                battle.roleOrder = {};
                std::fill_n(battle.turnTaken.begin() + kClearedTurnFirst, BattleState::ClearedTurnUnits, 0);
                battle.slotRecords.fill(BattleSlotRecord{});
                battle.lastFelled = BattleState::NoTalkRole;
                battle.unk57727C = 1;
                battle.sweepStep = 0;
                battle.roleActing = 0;
                battle.battleBusy = 1;
                battle.turnPending = 1;
                battle.panelWaiting = 0;
                battle.turnUnit = 0;
                battle.currentUnit = 0;
                battle.actingUnit = -1;
                battle.result = 0;
            }
        }

        auto moveAll = [this, &battle](i16 step)
        {
            for (u32 index = 0; index < battle.roleCount; ++index)
            {
                this->battleRoles[index].Move(step, 0);
            }

            for (u32 index = 0; index < battle.enemyCount; ++index)
            {
                this->battleEnemies[index].Move(step, 0);
            }

            battle.shake = step;
        };

        if (pressed(Input::H))
        {
            moveAll(kDebugStep);
        }

        if (pressed(Input::J))
        {
            moveAll(-kDebugStep);
        }

        if (pressed(Input::T))
        {
            battle.slideMode = BattleState::SlideToUnit;
        }

        if (pressed(Input::Y))
        {
            battle.slideMode = BattleState::SlideBack;
        }
    }

    if (pressed(Input::P))
    {
        battle.snapNext = battle.snapNext != 1 ? 1 : 0;
    }

    return 1;
}

// swd3e.exe 0x00468B20: the debug overlay (debugOverlay): each enemy's hit points, lock (CaughtCount), command and
// level, each role's lock and command, the slot records (攻擊順序), the party order (我方等待順序) and the draw order
// (排列順序), the acting and current units, each enemy's action gauge as a two-row bar of kGaugePixel at its place
// with its cast countdown as a green bar, and the state values (無敵, UM, 戰鬥, the menu, the command, the aim, the
// locks, the battle number, the enemies gone, the frame). With showRoleBlocks the experience values of the four party
// battle blocks follow.
void Game::DrawBattleDebug()
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawBattleDebugAdvance(scene);
    scene.Show(this->battleServices);
}

// The rebuild (deviations.md): with [game] cast_countdown the cast countdown of each party role standing, a green bar
// at its place as the debug overlay shows an enemy's (DrawBattleDebug), whatever the debug mode.
void Game::DrawCastCountdowns()
{
    smooth::Scene scene;
    smooth::TurnFrame(*this).DrawCastCountdownsAdvance(scene);
    scene.Show(this->battleServices);
}

// swd3e.exe 0x00475CB0: the frame of the battle end states (not while a talk window or a battle message shows):
// 0x60 back to state 0; 0x61 the glow of the unit after the roles (a level-up role 1 once over); 0x62 the 煉符 result;
// 0x63 the end checked (every enemy down, unless the talk or standingCounted ended it), then 0x64; 0x64 the victory
// panel (without it the fade after BattleState::EndMessageFrames frames); 0x65 the level-ups one role at a time (0x70
// once none is left); 0x66 the loot; 0x67 the defeat; 0x68 a pause; 0x6E the level-up stats; 0x6F the new spell; 0x70
// the new special skills (0x71 after); 0x71 the masteries (0x66 after). The panels confirm themselves after
// kEndPanelFrames.
void Game::BattleEndFrame()
{
    constexpr i32 kEndBack = 0x60;  // BattleEndFrame
    constexpr i32 kEndGlow = 0x61;
    constexpr i32 kEndCheck = 0x63;
    constexpr i32 kEndPanelFrames = 0x96;
    constexpr i32 kEndQuietFrames = 0x1E;
    constexpr i16 kLevelUpPose = 2;

    BattleState& battle = this->battleState;
    BattleMessages& messages = this->battleMessages;

    if (this->scene.talkWindows != nullptr || messages.messages != nullptr)
    {
        return;
    }

    auto levelRole = [this, &battle]() -> BattleRole&
    {
        return this->battleRoles[static_cast<std::size_t>(static_cast<i8>(battle.levelUpRole))];
    };

    auto noLevelRole = [&battle]
    {
        return battle.levelUpRole == BattleState::NoLevelUp;
    };

    switch (battle.result)
    {
        case kEndBack:
            battle.turnPending = 0;
            battle.choiceReady = 0;
            battle.result = 0;
            return;

        case kEndGlow:
        {
            // The original reads the unit after the roles even with every place taken.
            if (battle.roleCount >= this->battleRoles.size())
            {
                return;
            }

            const UnitPlacement& place = battle.rolePlaces[battle.roleCount];

            if (this->battleRoles[battle.roleCount].GlowAct(this->battleServices, place.x, place.y) == 1)
            {
                battle.levelUpRole = 1;
            }

            return;
        }

        case BattleState::EndCraft:
            battle.battleBusy = 1;
            messages.DrawCraftResultPanel();
            return;

        case kEndCheck:
            this->EndCheckFrame();
            return;

        case BattleState::EndVictory:
            if (battle.victoryWithoutPanel == 1)
            {
                if (++battle.endFrames >= BattleState::EndMessageFrames)
                {
                    battle.endFrames = 0;
                    battle.endFade = 1;
                }

                return;
            }

            this->DrawVictoryPanel();
            battle.roleActing = 0;
            battle.battleBusy = 1;
            battle.turnPending = 1;
            battle.turnPlaying = 1;
            battle.currentUnit = 0;

            if (++battle.endFrames >= kEndPanelFrames)
            {
                this->ConfirmKey();
            }

            return;

        case BattleState::EndLevelUps:
            if (noLevelRole())
            {
                this->CheckLevelUps();

                if (noLevelRole())
                {
                    battle.endFrames = 0;
                    battle.result = BattleState::EndSpecials;
                    return;
                }
            }

            if (battle.levelUpPending == 0)
            {
                if (!levelRole().IsDefeated())
                {
                    battle.levelUpPending = levelRole().RestartMainAct(kLevelUpPose, 0) ? 1 : 0;
                }

                if (battle.levelUpPending == 0)
                {
                    return;
                }
            }

            if (noLevelRole())
            {
                battle.endFrames = 0;
                battle.result = BattleState::EndSpecials;
            }
            else
            {
                this->DrawLevelUpPanel();
                ++battle.endFrames;
            }

            return;

        case BattleState::EndLoot:
            if (messages.lootCount == 0)
            {
                battle.endFade = 1;
                return;
            }

            if (++battle.endFrames >= kEndPanelFrames)
            {
                this->ConfirmKey();
            }

            messages.DrawLootPanel();
            return;

        case BattleState::BattleLost:
            battle.battleBusy = 1;
            battle.turnPending = 1;

            if ((battle.panelFlags & BattleState::QuietLossPanel) != 0)
            {
                if (++battle.endFrames >= kEndQuietFrames)
                {
                    battle.endFrames = 0;
                    battle.endFade = 1;
                }

                return;
            }

            messages.DrawDefeatPanel();

            if (++battle.endFrames >= kEndPanelFrames)
            {
                this->ConfirmKey();
            }

            return;

        case BattleState::LostQuietly:
            battle.battleBusy = 1;
            battle.turnPending = 1;

            if (++battle.endFrames > BattleState::EndMessageFrames)
            {
                this->ConfirmKey();
            }

            return;

        case BattleState::EndStats:
            this->DrawLevelUpStats();
            return;

        case BattleState::EndNewSpell:
            this->DrawNewSpell();
            ++battle.endFrames;
            return;

        case BattleState::EndSpecials:
            if (noLevelRole())
            {
                this->LearnSpecials();

                if (!noLevelRole())
                {
                    this->audio.PlaySound(BattleState::LearnedSound, this->config.soundVolume);

                    if (!levelRole().IsDefeated())
                    {
                        levelRole().RestartMainAct(BattleState::LearnedPose, 1);
                    }
                }

                if (noLevelRole())
                {
                    battle.endFrames = 0;
                    battle.result = BattleState::EndMastery;
                    return;
                }
            }

            this->DrawNewSpecial();
            ++battle.endFrames;
            return;

        case BattleState::EndMastery:
            if (noLevelRole())
            {
                this->AnnounceMastery();

                if (!noLevelRole())
                {
                    this->audio.PlaySound(BattleState::LearnedSound, this->config.soundVolume);

                    if (!levelRole().IsDefeated())
                    {
                        levelRole().RestartMainAct(BattleState::LearnedPose, 1);
                    }
                }

                if (noLevelRole())
                {
                    battle.result = BattleState::EndLoot;
                    battle.endFrames = 0;

                    if (messages.lootCount != 0)
                    {
                        this->audio.PlaySound(BattleState::LearnedSound, this->config.soundVolume);
                    }

                    return;
                }
            }

            messages.DrawMastery();
            ++battle.endFrames;
            return;

        default:
            return;
    }
}

// Battle state 0x63 of BattleEndFrame (inline in the original); see there. Unless the talk or standingCounted ended the
// battle, every enemy is unmarked and one still standing goes back to state 0; otherwise every role is unmarked and
// its effects expire (1), and the victory follows (0x64).
void Game::EndCheckFrame()
{
    BattleState& battle = this->battleState;
    battle.retreat = 0;
    battle.autoBattle = 0;
    battle.unk577A50 = 1;

    if (this->fightTalk.wonByTalk == 0 && battle.standingCounted == 0)
    {
        u32 defeated = 0;

        for (u32 index = 0; index < battle.enemyCount; ++index)
        {
            BattleEnemy& enemy = this->battleEnemies[index];
            enemy.SetOutline(0);

            if (enemy.IsDefeated())
            {
                ++defeated;
            }
        }

        if (defeated != battle.enemyCount)
        {
            battle.result = 0;
            return;
        }
    }

    for (u32 index = 0; index < battle.roleCount; ++index)
    {
        BattleRole& role = this->battleRoles[index];
        role.SetOutline(0);
        role.ExpireEffects(this->battleServices, 1);
    }

    battle.result = BattleState::EndVictory;
}

}  // namespace swd3e
