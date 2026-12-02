#include "battle/battle_unit.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>

#include "audio/audio_manager.h"
#include "battle/battle_enemy.h"
#include "battle/battle_hud.h"
#include "battle/battle_message.h"
#include "battle/battle_role.h"
#include "battle/battle_services.h"
#include "battle/battle_state.h"
#include "battle/smooth/smooth_draw.h"
#include "battle/smooth/smooth_unit.h"
#include "config/config.h"
#include "core/assertion.h"
#include "core/error_box.h"
#include "core/fault.h"
#include "core/format.h"
#include "core/spline.h"
#include "core/words.h"
#include "crt/msvc.h"
#include "draw/painter.h"
#include "game/scene.h"
#include "ghost/talisman_ghost.h"
#include "org/database.h"
#include "org/fame.h"
#include "party/party.h"
#include "pic/picture.h"
#include "pic/rle.h"
#include "platform/display.h"
#include "random/random.h"
#include "res/act_archive.h"
#include "res/tsw_archive.h"

namespace swd3e
{

namespace
{

constexpr u16 kDefeatedShadowAction = 0x27;
constexpr u32 kFlag2BC0Damage = 0x2000;       // set with BattleUnit::StaggeringFlag when damage is pending (swd3e)
constexpr u32 kFlag2BC0Spell = 0x8000000;     // a hit under DamageTransfer outside a cast spell (swd3e)
constexpr u32 kFlag2BC0Bit17 = 0x20000;       // swd3e (0x004875E0)
constexpr u32 kFlag2BC0Tinted = 0x80000;      // swd3e: the unit is drawn tinted (SetTinted 0x0049C310, DrawTint)
constexpr u32 kFlag2BC0Ripple = 0x100000;     // swd3e: the unit's ripple runs (StartRipple)
constexpr u32 kFlag2BC0MagicWard = 0x800000;  // swd3e: enrage 0x3F2: no element scaling, spells halved (HitDamage)
constexpr u32 kFlag2BC0Bit28 = 0x10000000;    // swd3e (0x0049B980)
constexpr u16 kStaggerBlockingEffect = 2;     // an effect with this bit keeps the unit from staggering (swd3e)
constexpr int kHurtFlash = 0x10;              // the red flash over the picture
constexpr u16 kRising = 2;                    // lifts to the top
constexpr u16 kDropping = 3;                  // drops back to its saved place

constexpr double kGaugePixels = 62.0;
constexpr int kSlotActsPerTurn = 8;

constexpr int kGaugeBase = 0x32;  // a random gauge: kGaugeBase + kGaugeSpread / (1..kGaugeDivisors)
constexpr int kGaugeSpread = 0x168;
constexpr i32 kRoleGaugeShort = 0x12C;
constexpr u32 kGaugeDivisors = 0xA;
constexpr int kRoleGaugeBase = 0x32;  // a party role starts a turn at kRoleGaugeBase + 0..kRoleGaugeSpread-1
constexpr u32 kRoleGaugeSpread = 0x8C;

constexpr i16 kSpeedMask = 0x7FFF;      // the speed of a command with bit 15 set
constexpr u16 kGatherAccessory = 0x27;  // the accessory kind whose proficiency bounds gatheredCharge (swd3e)
constexpr u16 kGatherShare = 10;        // gatheredCharge is held below a tenth of it
constexpr int kTens = 10;
constexpr i8 kHitCancelMissed = -1;  // hitCancelWindow: the space key came too late
constexpr i8 kHitCancelTaken = -2;   // hitCancelWindow: the hit number was taken back
constexpr i8 kHitCancelFrames = 2;   // hitCancelWindow: opened by StepTargetCount past a damage number
constexpr u16 kLastedTurns = 3;      // a lasting poison has lasted once past them
constexpr int kRippleRadius = 0x20;
constexpr int kRippleDepth = 0xC8;
constexpr int kRippleLeft = 0x50;  // the ripple is moved this far left of and kRippleUp above the unit
constexpr int kRippleUp = 0x78;
constexpr std::size_t kRippleSlot = 10;
constexpr i32 kRippleAct = 0x17E7;
constexpr u8 kRippleFrames = 0x1E;        // the ripple of StartRipple ends past these frames (DrawEffects)
constexpr i32 kSlowedEffectAct = 0x1C97;  // DrawEffects: the act over a slowed unit
constexpr i32 kStatus100Act = 0x1C96;     // and over a unit of status bit 8
constexpr u16 kWipeStep = 8;              // the stone and freeze overlays wipe in 8 lines a frame from the bottom
constexpr u16 kWipeLines = 0x7FFF;
constexpr int kStoneTintGreen = 0xF;  // the tint of a wiping stone or freeze overlay
constexpr int kStoneTintBlue = 0x1E;
constexpr int kFreezeGreenStep = 8;  // the freeze tint by the share of its turns left (0 or 1)
constexpr int kFreezeGreen = 7;
constexpr int kFreezeBlueStep = 0x14;
constexpr int kFreezeBlue = 0xA;
constexpr int kPoisonTint = -12;
constexpr int kLastingPoisonGreen = -32;
constexpr int kLastingPoisonTint = -1;
constexpr int kStatus400Tint = -20;        // darkened by the share of its turns left
constexpr float kStatus400Scale = -20.0F;  // 0x004AAE40
constexpr i16 kTurnsNumbers = 0x2377;      // the turns of a status 0x400 effect, shown 0x14 right of the unit
constexpr int kTurnsLeft = 0x14;
constexpr int kEnrageEvent0 = 0;  // CountEnrageEvent
constexpr int kEnrageEvent1 = 1;
constexpr int kEnrageEvent2 = 2;
constexpr int kEnrageEvent3 = 3;
constexpr u16 kCounter2FD5Condition = 4;  // the enrage conditions the counters serve
constexpr u16 kSpent2FD5Condition = 5;
constexpr u16 kCounter2FD6Condition = 6;
constexpr u16 kSpent2FD6Condition = 7;
constexpr u32 kSupportBuffs = SkillScript::Invisible | SkillScript::AttackUp | SkillScript::DefenseUp |
                              SkillScript::SpeedUp | SkillScript::Barrier;
constexpr u8 kSupportKind = 4;                 // ObjectData::kind bit 2
constexpr u32 kCommandStatusBit = 0x10000000;  // command +0x08 bit 28
constexpr u16 kAccessoryValueMask = 0x3FFF;
constexpr u16 kStrikeBackAccessory = 0x28;  // the accessory kind StrikeBackArmed takes the value of (swd3e)
constexpr u32 kHealRoll = 0xA;              // ChooseHeal: a roll of 0..4 picks the first way, 5..9 the second
constexpr u8 kDefeatPoses = 10;             // a defeated unit takes a pose of 1..kDefeatPoses
constexpr u8 kFallbackDefeatPose = 6;       // or this one when none was taken
constexpr u16 kWhiteFrame = 0xFFFF;         // Damage (swd3e): a transferred hit whitens the frame (0xFF bytes)
constexpr u32 kMeterArmed = 0x100;          // equipmentFlags: StrikeBack armed, the hits go to the meter
constexpr int kMeterHealShare = -80;        // a heal takes the proficiency percent of -80 percent of meterSum
constexpr int kMeterBaseShare = 20;         // a hit gives a fifth
constexpr int kMeterHitShare = 80;          // and the proficiency percent of four fifths
constexpr int kMeterLimitScale = 0x5F;      // the meter's top: 95 times the proficiency
constexpr int kMeterLimitBase = 0x1F4;      // plus 500
constexpr int kResetClearsGuard = 8;        // ResetTurn: the command flag that ends the guard
constexpr u32 kFlag2BC0Bit18 = 0x40000;     // cleared by ResetTurn

constexpr u32 kEvadeRoll = 10;       // evade chances are in tenths
constexpr u16 kInvisibleEvades = 9;  // an invisible unit evades 9 times in kEvadeRoll

// ApplyElement: for an attack of each element (金 木 水 火 土), the resistance that lessens it, the one that raises it
// and the one that absorbs it.
struct ElementRule
{
    std::size_t lessens = 0;
    std::size_t raises = 0;
    std::size_t absorbs = 0;
};

constexpr std::array<ElementRule, 5> kElementRules = {{
    {3, 1, 2},
    {0, 4, 3},
    {4, 3, 1},
    {2, 0, 4},
    {1, 2, 0},
}};

constexpr int kThousands = 1000;  // the places of the four damage digits
constexpr int kHundreds = 100;
constexpr std::size_t kThousandsDigit = 0;
constexpr std::size_t kHundredsDigit = 1;
constexpr std::size_t kTensDigit = 2;
constexpr std::size_t kOnesDigit = 3;
constexpr int kAgilityDivisor = 4;            // AdvanceGauge: the gauge step is a quarter of the agility (swd3e)
constexpr int kInvisibleLoss = 4;             // AdvanceGauge: an invisible unit loses 4 more (swd3e)
constexpr int kBoostDivisor = 4;              // a boost adds a quarter of the step plus one
constexpr u8 kFirstHeal = 1;                  // healChoice: ObjectData::healCountA
constexpr u8 kSecondHeal = 2;                 // ObjectData::healCountB
constexpr u8 kSureEvadeStreak = 0x1A;         // swd3e: failed rolls of a party role after which it evades
constexpr u8 kSureEnemyEvadeStreak = 0x1F;    // and of an enemy of skill kLowEnemyEvadeSkill or less
constexpr u8 kLikelyEnemyEvadeStreak = 0x15;  // from which such an enemy rolls
constexpr u8 kLowEnemyEvadeSkill = 3;
constexpr u8 kEvadeCounterLong = 6;  // a better enemy rolls at skill + kEvadeCounterBonus from this count
constexpr int kEvadeCounterBonus = 2;
constexpr u8 kEvadeCounterMiddle = 3;  // at its skill over these counts
constexpr u8 kEvadeCounterMiddleEnd = 5;
constexpr u8 kEvadeCounterEarlyEnd = 2;  // at half its skill up to this count
constexpr u8 kLikelyEvadeStreak = 0xD;   // swd3e: from which a party role rolls
constexpr i16 kEntranceDark = -12;       // ZoomEntranceFrame (swd3e): the tint steps of the darkened field
constexpr u32 kEntranceAction = 0x24;    // the action that grows in
constexpr int kEntranceZoom = 0xC18;     // its zoom at the start, less glowLevel
constexpr i16 kEntranceGrowth = 0x28;    // glowLevel a frame
constexpr i16 kEntranceGrown = 0x800;
constexpr u32 kEnteredAct = 0x1C98;    // the act after it
constexpr u32 kCastPoseAction = 0x34;  // CastPoseFrame (swd3e)
constexpr int kAutoShadowTint = -1;    // the shadow of an auto role
constexpr int kScreenMiddle = 0x140;   // a unit right of it pans its sound right
constexpr int kSidePan = 0x30;
constexpr int kChanceScale = 0x46;  // RollChance: kChanceScale percent of the chance plus kChanceBase
constexpr int kChanceBase = 0xA;
}  // namespace

// swd3e.exe 0x0048B040
BattleUnit::BattleUnit() = default;

// swd3e.exe 0x0048B100: frees the description of the unit's own object (+0xB8)
BattleUnit::~BattleUnit() = default;

// swd3e.exe 0x0048B130
int BattleUnit::SetTarget(int value)
{
    this->target = value;
    return value;
}

// swd3e.exe 0x0048B140: the action gauge scaled to 62 pixels of the full gauge
int BattleUnit::GaugeLength(const BattleServices& services) const
{
    return static_cast<i32>(
        crt::Ftol(static_cast<double>(this->gauge) / static_cast<double>(services.state.gaugeFull) * kGaugePixels)
    );
}

// swd3e.exe 0x0048B1C0
i16 BattleUnit::ResetGauge(const BattleServices& services)
{
    this->gauge = static_cast<u16>(services.state.gaugeFull);
    return static_cast<i16>(services.state.gaugeFull);
}

// swd3e.exe 0x0048B1D0: a random gauge of 50 + 360 / (1..10); `full` 1: a party role starts 300 short of the full
// gauge, an enemy one short
int BattleUnit::RandomizeGauge(BattleServices& services, int full)
{
    this->gauge =
        static_cast<u16>(kGaugeSpread / static_cast<int>(services.random.Below(kGaugeDivisors) + 1) + kGaugeBase);

    if (full != 1)
    {
        return full;
    }

    if (this->kind != 0)
    {
        const i32 gauge = services.state.gaugeFull - kRoleGaugeShort;
        this->gauge = static_cast<u16>(gauge);
        return gauge;
    }

    this->gauge = static_cast<u16>(services.state.gaugeFull - 1);
    return this->kind;
}

// swd3e.exe 0x0048B230: the saved placement while drawAtSaved is set
void BattleUnit::GetDrawPosition(u16& x, u16& y) const
{
    const UnitPlacement& at = this->drawAtSaved != 0 ? this->savedPlacement : this->placement;
    x = static_cast<u16>(at.x);
    y = static_cast<u16>(at.y);
}

// swd3e.exe 0x0048B280: the anchor of the main act (of slot act 8 with CastsMagic); a mirrored unit measures a
// non-zero anchor x of the main act from the right edge of its shadow picture; an enemy of command 4 takes the anchor
// of its stand act
void BattleUnit::GetOffset(u16& x, u16& y) const
{
    x = this->mainAct.anchorX;
    y = this->mainAct.anchorY;

    if ((this->commandFlags & BattleUnit::CastsMagic) != 0)
    {
        x = this->slotActs[BattleUnit::MagicSlot].anchorX;
        y = this->slotActs[BattleUnit::MagicSlot].anchorY;
    }

    if (this->facing == 1)
    {
        const u16 offset = this->mainAct.anchorX;

        // A missing shadow picture is read through a null pointer in the original.
        if (offset != 0 && this->shadowPicture != nullptr)
        {
            x = static_cast<u16>(this->shadowPicture->width - offset);
        }
    }

    if (this->kind == 0 && this->commandA == BattleUnit::MagicAttackCommand)
    {
        x = this->standAct.anchorX;
        y = this->standAct.anchorY;
    }
}

// swd3e.exe 0x0048B310: the top left of the main act's picture; with CastsMagic the unit's place less slot act
// 8's offset (from (0xF0, 0x12C) for a command of UnitCommand::FixedOrigin)
void BattleUnit::GetOrigin(u16& x, u16& y) const
{
    x = static_cast<u16>(this->placement.x - this->originX);
    y = static_cast<u16>(this->placement.y - this->originY);

    if ((this->commandFlags & BattleUnit::CastsMagic) != 0)
    {
        const ActState& slot = this->slotActs[BattleUnit::MagicSlot];

        if (this->HasFixedOrigin() == 1)
        {
            x = static_cast<u16>(BattleUnit::FixedOriginX - slot.x);
            y = static_cast<u16>(BattleUnit::FixedOriginY - slot.y);
        }
        else
        {
            x = static_cast<u16>(this->placement.x - slot.x);
            y = static_cast<u16>(this->placement.y - slot.y);
        }
    }
}

// swd3e.exe 0x00491CE0
int BattleUnit::HasFixedOrigin() const
{
    return (this->command.actionFlags & UnitCommand::FixedOrigin) != 0 ? 1 : 0;
}

// swd3e.exe 0x0048B3A0: the rectangle of the shadow picture (action 0x24 of the unit's act, or the main action's,
// 0x27 while defeated) under the unit
void BattleUnit::GetShadowRect(BattleServices& services, UnitRect& rect)
{
    if (this->defeated == 1 && this->kind == 0)
    {
        return;
    }

    if (this->actId == 0)
    {
        return;
    }

    ActState state;
    state.action = BattleUnit::ShadowAction;
    state.id = this->actId;

    if (this->mainAct.action != 0)
    {
        state.action = this->mainAct.action;
    }

    if (this->defeated == 1)
    {
        state.action = kDefeatedShadowAction;
    }

    services.acts.Run(state);
    this->picture = services.archive.GetPicture(state.frame, state.picture);

    if (this->picture == nullptr)
    {
        return;
    }

    if (this->facing == 1)
    {
        state.x = this->picture->width - state.x;
    }

    rect.x = this->placement.x - state.x;
    rect.y = this->placement.y - state.y;
    rect.width = this->picture->width;
    rect.height = this->picture->height;
}

// swd3e.exe 0x0048B4A0
i16 BattleUnit::Move(i16 dx, i16 dy)
{
    this->placement.x = static_cast<i16>(this->placement.x + dx);
    this->placement.y = static_cast<i16>(this->placement.y + dy);
    return dx;
}

// swd3e.exe 0x0048B4C0: also saves the placement
i16 BattleUnit::SetPosition(i16 x, i16 y)
{
    this->placement.x = x;
    this->placement.y = y;
    this->savedPlacement = this->placement;
    return x;
}

// swd3e.exe 0x0048B500
i16 BattleUnit::GetPosition(u16& x, u16& y) const
{
    x = static_cast<u16>(this->placement.x);
    const auto value = static_cast<u16>(this->placement.y);
    y = value;
    return static_cast<i16>(value);
}

// swd3e.exe 0x0048B520: runs a copy of the main action in the step action and fetches its picture
const Picture* BattleUnit::StepIdleAction(BattleServices& services)
{
    this->stepAct = this->mainAct;

    if (services.acts.Run(this->stepAct) == 0)
    {
        return nullptr;
    }

    this->picture = services.archive.GetPicture(this->stepAct.frame, this->stepAct.picture);
    return this->picture;
}

// swd3e.exe 0x0048B570: the battle attributes (second) or the party record of a party role
const void* BattleUnit::SelectEntry(int second) const
{
    if (second != 0)
    {
        return this->battleRecord;
    }

    return this->roleRecord;
}

// swd3e.exe 0x0048B590
int BattleUnit::InAction() const
{
    return this->inAction;
}

// swd3e.exe 0x0048B5A0
int BattleUnit::IsAimed() const
{
    return this->aimed;
}

// swd3e.exe 0x0048B5B0
u16 BattleUnit::GetCommandA() const
{
    return this->commandA;
}

// swd3e.exe 0x0048B5C0
u16 BattleUnit::GetCommandB() const
{
    return this->commandB;
}

// swd3e.exe 0x0048B5D0: the times the battle talk caught the unit
u16 BattleUnit::CaughtCount() const
{
    return this->caughtCount;
}

// swd3e.exe 0x0048B5E0
u16 BattleUnit::Aim() const
{
    return this->aim;
}

// swd3e.exe 0x0048B5F0
int BattleUnit::ClearIdleAction()
{
    this->mainAct = ActState{};
    return 0;
}

// swd3e.exe 0x0048B610: commands 2, 3, 6, 13, 14, 15, 0x29 and 0x50 go to commandB (6 and 0x50 also set
// AbsorbPose, 14 and 15 UsesObject), any other to commandA
int BattleUnit::SetCommand(int command)
{
    if (command == BattleUnit::CatchCommand || command == BattleUnit::SummonCommand)
    {
        this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::UsesObject);
    }
    else if (command == BattleUnit::AbsorbCommand || command == BattleUnit::SealCommand)
    {
        this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::AbsorbPose);
    }
    else if (
        command != BattleUnit::SkillCommand && command != BattleUnit::ThrowTalismanCommand &&
        command != BattleUnit::ItemCommand && command != BattleUnit::FuseCommand
    )
    {
        this->commandA = static_cast<u16>(command);
        return 1;
    }

    this->commandB = static_cast<u16>(command);
    this->commandA = 0;
    return 1;
}

// swd3e.exe 0x0048B680
void BattleUnit::ClearStagger()
{
    this->stateFlags &= ~BattleUnit::StaggeringFlag;
}

// swd3e.exe 0x0048B690: a hit staggers the unit unless status bit 25 or 2 is set, an effect with bit 1 runs or flag
// 26 of +0x2BC0 is set: under status bit 17 outside a cast spell only flag 27 is set; otherwise flag 13 marks pending
// damage, the stagger (hurtStep) restarts and flag 31 is set
void BattleUnit::Stagger(const BattleState& battle)
{
    if ((this->status & BattleUnit::ResistAll) != 0 || this->HasEffectBits(kStaggerBlockingEffect) == 1)
    {
        return;
    }

    if ((this->status & BattleUnit::Stone) != 0 || (this->stateFlags & BattleUnit::Flag2BC0Blocked) != 0)
    {
        return;
    }

    if ((this->status & BattleUnit::DamageTransfer) != 0 && (battle.spellStage & BattleState::SpellCast) == 0)
    {
        this->stateFlags |= kFlag2BC0Spell;
        return;
    }

    if (this->pendingDamage != 0)
    {
        this->stateFlags |= kFlag2BC0Damage;
    }

    this->hurtStep = 0;
    this->stateFlags |= BattleUnit::StaggeringFlag;
}

// swd3e.exe 0x0048B720
int BattleUnit::Staggering() const
{
    return (this->stateFlags & BattleUnit::StaggeringFlag) != 0 ? 1 : 0;
}

// swd3e.exe 0x0048B730: stores at the current count without advancing it
int BattleUnit::PushTarget(u16 value)
{
    const u16 count = this->targetCount;

    // A count stepped below zero (0x00490FF0) writes outside the table in the original.
    if (count < this->pushedTargets.size())
    {
        this->pushedTargets[count] = value;
    }

    return count;
}

// swd3e.exe 0x0048B750: a defeated role has its hit points set to 0
int BattleUnit::StartDefeat(int defeat)
{
    this->defeated = defeat;
    this->dying = 1;

    if (this->defeatPose == 0)
    {
        this->defeatPose = kFallbackDefeatPose;
    }

    if (this->kind == BattleUnit::PartyRole && this->roleRecord != nullptr)
    {
        this->roleRecord->hitPoints = 0;
    }

    return 1;
}

// swd3e.exe 0x0048B7A0: clears the state of a turn: the acts, the first eight slot acts, the unit's own object and its
// command; a party role gets a random gauge of 50..189 (unless hitCancelled held it); a unit of Confused turns to
// face right. Guarding ends with command flag 8 (not when defeated or with standingAside) and with a delayed fade-in.
int BattleUnit::ResetTurn(BattleServices& services)
{
    this->gauge = 0;
    this->inAction = 0;
    const i32 wasDefeated = this->defeated;
    this->gaugeFilled = 0;
    this->aimed = 0;
    this->sweeping = 0;
    this->unk3020 = 0;
    this->evadeRolled = 0;
    this->attackPose = 0;
    this->commandFlags = 0;
    this->actionStarted = 0;
    this->unk3014 = 0;
    this->unk300C = 0;
    this->unk3054 = 0;
    this->unk3034 = 0;
    this->commandA = 0;
    this->commandB = 0;
    this->unk2F8E = 0;
    this->castCounting = 0;
    this->commandAttack = 0;
    this->fadeLevel = BattleUnit::Opaque;
    this->brightLevel = 1;
    this->slotTint = 0;
    this->flashPhase = BattleUnit::FlashStart;
    this->flashFall = BattleUnit::FlashPeak;
    this->unk2B7C = 0;
    this->action = 0;
    this->readyAction = 0;
    this->homePoseX = 0;
    this->magicAction = 0;
    this->restoreHitPoints = 0;
    this->restoreSpirit = 0;
    this->restoreStamina = 0;
    this->mainAct.anchorX = 0;
    this->mainAct.anchorY = 0;
    this->accessoryCommands = 0;

    if (wasDefeated == 0 && this->standingAside == 0 && (this->command.flags & kResetClearsGuard) != 0)
    {
        this->guarding = 0;
    }

    if ((this->command.actionFlags & UnitCommand::DelaysFadeIn) != 0)
    {
        this->guarding = 0;
        this->brightLevel = BattleUnit::DelayedFadeIn;
        this->marks = static_cast<u16>((this->marks & ~BattleUnit::MainFadeOutMark) | BattleUnit::MainFadeInMark);
    }

    this->stateFlags &= ~kFlag2BC0Bit18;
    this->standAct = ActState{};
    this->castAct = ActState{};
    this->recoilAct = ActState{};
    this->attackAct = ActState{};

    for (int i = 0; i < kSlotActsPerTurn; ++i)
    {
        this->slotActs[static_cast<std::size_t>(i)] = ActState{};
    }

    // The object's description is dropped without being freed in the original.
    this->object = ObjectRecord{};
    this->command = UnitCommand{};
    this->targets = {BattleUnit::NoTarget, BattleUnit::NoTarget, BattleUnit::NoTarget, BattleUnit::NoTarget};

    if (this->kind == BattleUnit::PartyRole && this->hitCancelled == 0)
    {
        this->gauge = static_cast<u16>(services.random.Below(kRoleGaugeSpread) + kRoleGaugeBase);
    }

    this->hitCancelled = 0;
    int result = this->Confused();

    if (result == 1)
    {
        result = this->SetFacing(0);
        this->stateFlags &= ~kFlag2BC0Bit28;
    }

    return result;
}

// swd3e.exe 0x0048B9D0: also marks unk3020
int BattleUnit::Retarget(i16 value)
{
    this->gauge = 0;
    this->aim = static_cast<u16>(value);
    this->aimed = 1;
    this->unk3020 = 1;
    return 1;
}

// swd3e.exe 0x0048BA00: nothing in swd3e writes the word
u16 BattleUnit::Counter2F92() const
{
    return this->unk2F92;
}

// swd3e.exe 0x0048BA10: the battle talk's catch (command 0x4E) took the unit once more (unk3020 marked too)
void BattleUnit::CountCaught()
{
    ++this->caughtCount;
    this->unk3020 = 1;
}

// swd3e.exe 0x0048BA30
void BattleUnit::ClearAim()
{
    this->aim = BattleUnit::NoAim;
}

// swd3e.exe 0x0048BA40
void BattleUnit::MarkSweeping()
{
    this->sweeping = 1;
}

// swd3e.exe 0x0048BA50
int BattleUnit::Sweeping() const
{
    return this->sweeping;
}

// swd3e.exe 0x004902D0
int BattleUnit::SetOutline(int value)
{
    this->outline = value;
    return value;
}

// swd32.exe 0x0047C670 (unmatched in swd3e)
bool BattleUnit::IsAE4Clear() const
{
    return this->target == 0;
}

// swd3e.exe 0x00490380
u16 BattleUnit::CommandSweepGap() const
{
    return this->command.sweepGap;
}

// swd3e.exe 0x00490390: unless flag 2 of +0x2FB1 is set
void BattleUnit::MarkActionStarted()
{
    if ((this->commandFlags & BattleUnit::CastsMagic) == 0)
    {
        this->actionStarted = 1;
    }
}

// The draw flags of the recoil picture shared by the fades: a forced mirror (blend mode) or a facing unit flips bit 0
// and measures the origin from the right edge of the picture.
void BattleUnit::MirrorRecoil(u32 actFlags, bool forced)
{
    const u16 width = this->picture != nullptr ? this->picture->width : 0;

    if (forced)
    {
        if (this->facing == 1)
        {
            this->drawFlags =
                (actFlags & Painter::Mirror) != 0 ? actFlags & ~Painter::Mirror : actFlags | Painter::Mirror;
            this->originX = static_cast<u16>(width - static_cast<u16>(this->recoilAct.x));
        }

        this->drawFlags |= Painter::Additive;
    }

    if (this->facing == 1 && !forced)
    {
        this->drawFlags =
            (actFlags & Painter::Mirror) != 0 ? actFlags & ~Painter::Mirror : this->drawFlags | Painter::Mirror;
        this->originX = static_cast<u16>(width - static_cast<u16>(this->recoilAct.x));
    }
}

// swd3e.exe 0x004903B0: fades the unit out over fadeLevel (sound 0x29B on the first frame): translucent and tinted
// lighter under itself, or tinted darker in blend mode; 1 once it is gone (or invisible), 0 while it staggers
int BattleUnit::DrawFadeOut(BattleServices& services)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DrawFadeOutAdvance(services, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x004906F0: fades the unit in at the draw position of `anchor` ((0x1A4, 0x118) for an enemy of
// UnitCommand::FixedOrigin), translucent and tinted lighter under itself, or tinted in blend mode ("Fade Act" error
// box when the act cannot run); 1 once it is fully visible
int BattleUnit::DrawFadeIn(BattleServices& services, const BattleUnit& anchor)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DrawFadeInAdvance(services, anchor, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00490A30
int BattleUnit::SetHeld(int value)
{
    this->held = value;
    return value;
}

// swd3e.exe 0x00490A40
int BattleUnit::SetUnk3014(int value)
{
    this->unk3014 = value;
    return value;
}

// swd3e.exe 0x00490D20: the evasion roll (none for a unit acting by itself, during a critical attack or while held).
// Invisible units (status bit 31) evade 9 in 10; a given chance is out of 10; otherwise the evade skill is rolled,
// never right after a success. A party role is forced through after 26 failures in a row and rolls from the 13th; an
// enemy of skill 3 or less likewise after 31 and from the 21st, a better one rolls by its own count (evadeCounter) at
// skill + 2 from the 6th, at skill from the 3rd to the 5th, at half its skill at the 1st and 2nd. A success marks
// the unit (mark 1, flag BattleUnit::Flag2BC0Blocked).
int BattleUnit::RollEvade(BattleServices& services, u16 chance)
{
    BattleState& state = services.state;

    auto success = [&]
    {
        state.evadeJustSucceeded = 1;
        this->marks = static_cast<u16>(this->marks | BattleUnit::EvadedMark);
        this->stateFlags |= BattleUnit::Flag2BC0Blocked;
        return 1;
    };

    auto roll = [&services]
    {
        return static_cast<u16>(services.random.Below(kEvadeRoll));
    };

    if (this->autoControl == 1 || state.criticalAttack == 1 || (this->marks & BattleUnit::Held) != 0)
    {
        return 0;
    }

    if ((this->status & BattleUnit::Invisible) != 0)
    {
        if (static_cast<u16>(roll() + 1) <= kInvisibleEvades)
        {
            state.evadeStreak = 0;
            state.evadeJustSucceeded = 1;
            this->marks = static_cast<u16>(this->marks | BattleUnit::EvadedMark);
            return 1;
        }

        return 0;
    }

    const u8 skill = this->evadeSkill;

    if (skill == 0)
    {
        return 0;
    }

    if (chance != 0)
    {
        if (roll() < chance)
        {
            state.evadeStreak = 0;
            return success();
        }

        return 0;
    }

    if (state.evadeJustSucceeded == 1)
    {
        state.evadeJustSucceeded = 0;
        return 0;
    }

    if (this->kind == 0)
    {
        if (skill <= kLowEnemyEvadeSkill)
        {
            const u8 streak = state.enemyEvadeStreak;

            if (streak >= kSureEnemyEvadeStreak)
            {
                state.enemyEvadeStreak = 0;
                return success();
            }

            if (streak >= kLikelyEnemyEvadeStreak && roll() < this->evadeSkill)
            {
                state.enemyEvadeStreak = 0;
                return success();
            }

            state.enemyEvadeStreak = static_cast<u8>(state.enemyEvadeStreak + 1);
            return 0;
        }

        ++this->evadeCounter;

        if (this->evadeCounter >= kEvadeCounterLong && roll() < this->evadeSkill + kEvadeCounterBonus)
        {
            this->evadeCounter = 0;
            return success();
        }

        const u8 count = this->evadeCounter;

        if (count >= kEvadeCounterMiddle && count <= kEvadeCounterMiddleEnd && roll() < this->evadeSkill)
        {
            this->evadeCounter = 0;
            return success();
        }

        const u8 early = this->evadeCounter;

        if (early != 0 && early <= kEvadeCounterEarlyEnd && roll() < (this->evadeSkill >> 1))
        {
            this->evadeCounter = 0;
            return success();
        }

        return 0;
    }

    const u8 streak = state.evadeStreak;

    if (streak >= kSureEvadeStreak)
    {
        state.evadeStreak = 0;
        return success();
    }

    if (streak >= kLikelyEvadeStreak && roll() < this->evadeSkill)
    {
        state.evadeStreak = 0;
        return success();
    }

    state.evadeStreak = static_cast<u8>(state.evadeStreak + 1);
    return 0;
}

// swd3e.exe 0x00490F90
int BattleUnit::Mirrored() const
{
    return static_cast<int>(this->drawFlags & Painter::Mirror);
}

// The pop phases of the guard text letters (DrawGuardText 0x004910C0 reads +0x2D90..+0x2D96): the digit hops of
// damage number slot GuardSlot, which the original shares with them.
std::array<i16, BattleUnit::GuardLetters>& BattleUnit::GuardPhases()
{
    return this->digitHops[BattleUnit::GuardSlot];
}

// swd3e.exe 0x00490FA0
bool BattleUnit::IsDefeated() const
{
    return this->defeated == 1 || (this->marks & BattleUnit::DefeatedMark) != 0;
}

// swd3e.exe 0x00490FC0
int BattleUnit::MarkedDefeated() const
{
    return (this->marks & BattleUnit::DefeatedMark) != 0 ? 1 : 0;
}

// swd3e.exe 0x00490FD0: defeated, or its defeat under way
bool BattleUnit::IsDefeatedOrDying() const
{
    return this->defeated == 1 || this->dying == 1;
}

// swd3e.exe 0x00490FF0: +1 (capped at 0x22) or -1 on the target count. Stepping past a damage number (DamageTarget):
// a unit under DamageTransfer with no enrage counter 2FD6 and no pending damage starts its ripple instead (the count
// unchanged); one with equipment flag HitCancel clears hitCancelled and sets hitCancelWindow to 2 (unless
// kHitCancelMissed).
int BattleUnit::StepTargetCount(BattleServices& services, int increase)
{
    this->regenerationShown = false;

    if (increase != 1)
    {
        --this->targetCount;
        this->numbersShown = increase;
        return increase;
    }

    u16 count = this->targetCount;

    // A count stepped below zero reads outside the table in the original; that read matches nothing here.
    if (count < this->pushedTargets.size() && this->pushedTargets[count] == BattleUnit::DamageTarget)
    {
        if ((this->status & BattleUnit::DamageTransfer) != 0 && this->enrageCounter2FD6 == 0 &&
            this->pendingDamage == 0)
        {
            this->StartRipple(services);
            return 0;
        }

        if ((this->equipmentFlags & BattleUnit::HitCancel) != 0)
        {
            this->hitCancelled = 0;

            if (this->hitCancelWindow != kHitCancelMissed)
            {
                this->hitCancelWindow = kHitCancelFrames;
            }
        }
    }

    ++count;
    this->numbersShown = 1;
    this->targetCount = count;

    if (count >= BattleUnit::MaxTargets)
    {
        this->targetCount = BattleUnit::MaxTargets - 1;
    }

    return count;
}

// The rebuild: the check of numbersShown in AttackFrame (0x0047FFD0), ChargeAttackFrame (0x00484B20), MagicAttackFrame
// (0x004854B0) and Walk (0x00499060). With the active time battle (deviations.md) the turn's regeneration alone does
// not hold the unit, as one with nothing regenerated.
bool BattleUnit::NumbersHold(const BattleState& battle) const
{
    return this->numbersShown == 1 && !(battle.activeTime && this->regenerationShown);
}

// swd3e.exe 0x004910A0
int BattleUnit::PushTargetAlt(u16 value)
{
    const u16 count = this->targetCount;

    // A count stepped below zero writes outside the table in the original.
    if (count < this->damageDelays.size())
    {
        this->damageDelays[count] = value;
    }

    return count;
}

// swd3e.exe 0x00491450: an attack of `element` (1..5: 金 木 水 火 土) against the resistances by element (signed
// percents): `value` lessened by the element that overcomes it and raised by the one it feeds; the element that
// absorbs it turns the value to minus its percent (1), otherwise 0. Elements past 5 change nothing.
int ApplyElement(const std::array<u8, 5>& resistances, i16 element, i16& value)
{
    if (element < 1 || element > static_cast<i16>(kElementRules.size()))
    {
        return 0;
    }

    const ElementRule& rule = kElementRules[static_cast<std::size_t>(element - 1)];

    const auto percent = [&resistances](std::size_t at)
    {
        return static_cast<int>(static_cast<i8>(resistances[at]));
    };

    if (percent(rule.lessens) != 0)
    {
        value = static_cast<i16>(value - percent(rule.lessens) * value / BattleUnit::Percent);
    }

    if (percent(rule.raises) != 0)
    {
        value = static_cast<i16>(value + value * percent(rule.raises) / BattleUnit::Percent);
    }

    if (percent(rule.absorbs) == 0)
    {
        return 0;
    }

    value = static_cast<i16>(value * percent(rule.absorbs) / -BattleUnit::Percent);
    return 1;
}

// swd3e.exe 0x00491B90
int BattleUnit::ResetAfterGuard()
{
    this->unk302C = 1;
    this->gauge = 0;
    this->homePoseX = 0;
    return 0;
}

// swd3e.exe 0x00491BB0
int BattleUnit::GetGuard() const
{
    if ((this->marks & (BattleUnit::FrozenMark | BattleUnit::Held)) != 0)
    {
        return 0;
    }

    return this->unk302C;
}

// swd3e.exe 0x00491BD0: mark 0x200 also darkens the unit (brightLevel -32)
int BattleUnit::SetStatus(int bits)
{
    if (static_cast<u16>(bits) == BattleUnit::MainFadeInMark)
    {
        this->brightLevel = BattleUnit::DelayedFadeIn;
    }

    this->marks = static_cast<u16>(this->marks | static_cast<u16>(bits));
    return bits;
}

// swd3e.exe 0x00491BF0: clearing mark 0x1000 also ends the guard
int BattleUnit::ClearStatus(int bits)
{
    this->marks = static_cast<u16>(this->marks & static_cast<u16>(~bits));

    if ((bits & BattleUnit::GuardingMark) != 0)
    {
        this->guarding = 0;
    }

    return bits;
}

// swd3e.exe 0x00491C20
i16 BattleUnit::SetFadeStep(i16 value)
{
    this->fadeStep = static_cast<u16>(value);
    return value;
}

// swd3e.exe 0x00491C30
int BattleUnit::SetGuarding(int value)
{
    this->guarding = value;
    return value;
}

// swd3e.exe 0x00491C40
int BattleUnit::AllAtOnce() const
{
    return (this->command.actionFlags & UnitCommand::AllAtOnce) != 0 ? 1 : 0;
}

// swd3e.exe 0x00491C60
int BattleUnit::CommandRetreats() const
{
    return (this->command.actionFlags & UnitCommand::Retreats) != 0 ? 1 : 0;
}

// swd3e.exe 0x00491C70: the speed of the command when its bit 15 is set
i16 BattleUnit::ActSpeed() const
{
    const i16 speed = this->command.actSpeed;
    return speed >= 0 ? i16{0} : static_cast<i16>(speed & kSpeedMask);
}

// swd3e.exe 0x00491C90
int BattleUnit::TargetsAll() const
{
    return static_cast<int>(this->command.actionFlags & UnitCommand::TargetsAll);
}

// swd3e.exe 0x00491CA0
int BattleUnit::CommandRipples() const
{
    return (this->command.actionFlags & UnitCommand::Ripples) != 0 ? 1 : 0;
}

// swd3e.exe 0x00491CB0
int BattleUnit::CommandShowsResistances() const
{
    return (this->command.actionFlags & UnitCommand::ShowsResistances) != 0 ? 1 : 0;
}

// swd3e.exe 0x00491D10: also restarts the main act, unless the cast countdown runs down (then `value` is returned)
int BattleUnit::SetAction(i16 value)
{
    this->action = static_cast<u16>(value);

    if (this->castCounting != 0)
    {
        return value;
    }

    this->mainAct = ActState{};
    return 0;
}

// swd3e.exe 0x00491D40
bool BattleUnit::IsGuarding() const
{
    return this->guarding == 1 || (this->marks & BattleUnit::GuardingMark) != 0;
}

// swd3e.exe 0x00491D60: roles set the current and maximum hit points, spirit and stamina of their party record
// (positive values; -1 refills the current value); enemies take the hit points as their maximum and current value
void BattleUnit::SetVitals(i16 hitPoints, i16 spirit, i16 stamina)
{
    if (this->kind == BattleUnit::PartyRole)
    {
        RoleRecord* record = this->roleRecord;

        if (record == nullptr)
        {
            return;
        }

        if (hitPoints > 0)
        {
            record->maxHitPoints = hitPoints;
            record->hitPoints = hitPoints;
        }

        if (hitPoints == -1)
        {
            record->hitPoints = record->maxHitPoints;
        }

        if (spirit > 0)
        {
            record->maxSpirit = spirit;
            record->spirit = spirit;
        }

        if (spirit == -1)
        {
            record->spirit = record->maxSpirit;
        }

        if (stamina > 0)
        {
            record->maxStamina = stamina;
            record->stamina = stamina;
        }

        if (stamina == -1)
        {
            record->stamina = record->maxStamina;
        }

        return;
    }

    if (this->data != nullptr)
    {
        this->data->data.maxHitPoints = hitPoints;
        this->data->data.hitPoints = hitPoints;
    }
}

// swd3e.exe 0x00491E10: positive values replace the attack, defence and agility (a party role's battle copy, not
// checked for null in the original; an enemy's data)
i16 BattleUnit::SetAttributes(i16 attack, i16 defense, i16 agility)
{
    if (this->kind == BattleUnit::PartyRole)
    {
        RoleRecord* record = this->battleRecord;

        if (record != nullptr)
        {
            if (attack > 0)
            {
                record->attackBonus = static_cast<u16>(attack);
            }

            if (defense > 0)
            {
                record->defenseBonus = static_cast<u16>(defense);
            }

            if (agility > 0)
            {
                record->agility = agility;
            }
        }

        return agility;
    }

    if (this->data == nullptr)
    {
        return 0;
    }

    if (attack > 0)
    {
        this->data->data.attack = static_cast<u16>(attack);
    }

    if (defense > 0)
    {
        this->data->data.defense = static_cast<u16>(defense);
    }

    if (agility > 0)
    {
        this->data->data.agility = static_cast<u16>(agility);
    }

    return agility;
}

// swd3e.exe 0x00491E90: an enemy's level
void BattleUnit::SetLevel(i16 level)
{
    if (this->kind != BattleUnit::PartyRole && this->data != nullptr)
    {
        this->data->data.level = static_cast<u16>(level);
    }
}

// swd3e.exe 0x00491EB0
int BattleUnit::SetAutoControl(int value)
{
    this->autoControl = value;
    return value;
}

// swd32.exe 0x0047DAC0 (unmatched in swd3e)
int BattleUnit::SetB04(int value)
{
    this->guestControl = value;
    return value;
}

namespace
{

constexpr int kAnnounceFlags =
    BattleMessage::BlackBar | BattleMessage::Stacked | BattleMessage::Centered;  // 0x41000002
constexpr std::u8string_view kResistAllEnd = u8"$1%s$0抵抗所有攻擊解除";         // 0x004BFC7C

// The damage of a hit (HitDamage).
constexpr u32 kAttackFromBonus = 9;  // accessoryCommands bits: the attack is the bonus of the battle record (enraged)
constexpr u32 kLevelShare = 3;       // the attack roll is 1..level / kLevelShare + kLevelRollBase
constexpr u32 kLevelRollBase = 3;
constexpr int kAttackBuffPercent = 30;
constexpr int kEnragedPercent = 60;  // an enraged attack: 60% plus proficiency percent of 40%
constexpr int kEnragedSharePercent = 40;
constexpr double kBladeScale = 2.5;    // swd3e.exe 0x004AAE48
constexpr u32 kSkillRollDivisors = 5;  // a skill rolls 1..(level + unk14) / (5..9)
constexpr u16 kSkillRollBase = 5;
// The acts of a scripted battle with a special effect, and the poses they leave.
constexpr u16 kFallAct = 1;
constexpr u8 kFallPose = 7;
constexpr u16 kDrainAct = 2;
constexpr u8 kDrainPose = 2;
constexpr u8 kDrainPoseAfter = 8;
constexpr u16 kWeakAct = 3;  // swd3e (swd32: 8)
constexpr int kWeakPercent = 85;
constexpr u8 kWeakPose = 0xD;
constexpr u16 kStrongAct = 4;        // swd3e (swd32: 0x11)
constexpr int kStrongPercent = 200;  // swd3e (swd32: 150)
constexpr u8 kStrongPose = 1;
constexpr i16 kMeterEmpties = -1;               // AddToMeter: empties the meter
constexpr std::size_t kElementResistances = 5;  // HitDamage (swd3e): the five elements of the resistances
constexpr u16 kElementLimit = 9;                // commands of element 1..9 go through the elements
constexpr u16 kWisdomShare = 20;                // the ailment roll gains a twentieth of the wisdom over the target's
constexpr u16 kUnlandedAilments = 0x24;         // a Boss enemy takes no ailment of these bits or of 0x200
constexpr u16 kStatsScaledAilment = 0x200;
constexpr u16 kFellingAilment = 0x8000;  // the ailment fells the target outright
constexpr int kFellingDamage = 0x270F;
constexpr u16 kSleepAilment = 8;            // cured by any hit that restores nothing
constexpr int kGuardingGhostPercent = 70;   // a guarding ghost attacks with 70 percent of its bonus
constexpr u32 kNoDrainStrike = 0x10000000;  // stateFlags of the attacker: its critical drain strike does nothing
constexpr int kChargeScaleTop = 15;         // command 0x1B: strength / (15 - proficiency / 20)
constexpr int kChargeScaleShare = 20;
constexpr int kSpellEnrageEvent = 3;     // CastsMagic: the target counts enrage event 3
constexpr i64 kWisdomFactor = 10737418;  // 0.005f as 10737418 / 2^31 (a ghost's spells)
constexpr i64 kWisdomOne = 0x80000000LL;
constexpr i64 kThirdMagic = 0x55555555;  // a third, as the compiler divides by 3
constexpr int kHighDword = 32;
constexpr int kSignShift = 31;

// RunQueuedActions and TrailLastQueuedAction.
constexpr i8 kQueuedTrailImages = 3;

// TickEffects, CanUseAccessory, the drain effects and CatchRoll.
constexpr u16 kAccessory19 = 0x19;
constexpr u32 kAccessory19Bit = 0x10;
constexpr u16 kAccessory1C = 0x1C;
constexpr u16 kAccessory1D = 0x1D;
constexpr u32 kAccessory1DBit = 0x100;
constexpr u16 kAccessory20 = 0x20;
constexpr u16 kSpiritFanKind = 0x39;
constexpr int kDrainLeft = 0x32;
constexpr int kDrainDown = 0x28;
constexpr u16 kDrainSpeed = 0x28;
constexpr u16 kDrainLife = 0x14;
constexpr u16 kDrainDivisor = 0x3C;

constexpr u32 kUnusedCatchRoll = 12;
constexpr u32 kCatchRoll = 10;
constexpr int kFarAbove = 10;
constexpr int kNearAbove = 5;
constexpr int kStays = -1;  // CatchRoll: the enemy stays (swd3e)
constexpr u32 kCoin = 2;
constexpr u16 kMarkedFlight = 3;   // with Confused, flight on a 0..9 roll below it
constexpr u32 kFleeFlag = 0x4000;  // stateFlags: the enemy is set to flee
constexpr u16 kFleeFlagFlight = 8;
constexpr u32 kPercentRoll = 100;
constexpr u16 kFarFlight = 0x50;
constexpr u16 kNearFlight = 0x32;
constexpr i16 kFleeEnrageCause = 0x13;  // a failed flight roll checks this enrage cause
constexpr int kFleeNameX = 0x118;
constexpr int kFleeNameY = 0xA;
constexpr i16 kFleeNameFrames = 0x28;

// HurtFrame.
constexpr i32 kHurtAction = 0x26;
constexpr i32 kHurtGuardAction = 0x2B;
constexpr int kKnockBackFlash = 0xF;  // the red of its flash
constexpr u16 kHurtSteps = 0xC;       // the stagger lasts past this step
constexpr u16 kNudgedSteps = 0x16;    // and to this one for a unit nudged in place

// An entry of a stagger table by the step; past the data the tables run on into, 0 (deviations.md).
template <typename T, std::size_t Size>
int StaggerValue(const std::array<T, Size>& table, u16 step)
{
    return step < Size ? static_cast<int>(table[step]) : 0;
}

// IdleFrame.
constexpr u16 kShaken = 1;          // SetNudge: the unit is nudged in place
constexpr i32 kWeakAction = 0x25;   // the stand pose of ghostFlags bit 0 or a weak party member
constexpr i16 kWeakShare = 4;       // a party member at a quarter of its hit points or less looks weak
constexpr i32 kDrainAction = 0x2D;  // while the cast countdown runs down
constexpr i32 kReadyAction = 0x2C;
constexpr i32 kItemReadyAction = 0x34;
constexpr i32 kAbsorbReadyAction = 0x31;
constexpr i32 kGuardAction1 = 0x33;
constexpr i32 kGuardAction2 = 0x38;
constexpr i32 kGuardAction4 = 0x37;
constexpr i16 kGuardPose1 = 1;
constexpr i16 kGuardPose2 = 2;
constexpr i16 kGuardPose4 = 4;
constexpr i16 kForcedPlaceX = 0x140;
constexpr i16 kForcedPlaceY = 0x136;
constexpr u32 kFlag2BC0Bit30 = 0x40000000;  // keeps the stand pose (IdleFrame)
constexpr u32 kFlag2BC0Pulse = 0x200000;    // a red pulse over the unit (DrawPulse)
constexpr u32 kPictureBits = Painter::RleSource | Painter::Mirror | Painter::Flip;
constexpr u32 kWhiteColorPair = 0xFFFFFFFF;
constexpr int kAutoTint = -10;     // a unit acting by itself is drawn with this tint
constexpr i32 kSparkAct = 0x1C2A;  // the act over a unit of command 6 or 0x50
constexpr int kGoldNumbers = 0x2377;
constexpr int kGoldLeft = 0x50;
constexpr int kGoldBelow = 0xA;
constexpr int kAutoBar = 0x236D;  // the hit point bar under a unit acting by itself, and its gauge
constexpr int kAutoBarFrame = 1;
constexpr int kAutoBarLeft = 0x1C;
constexpr int kAutoBarLength = 0x30;
constexpr int kAutoGaugeBelow = 5;
constexpr int kAutoGaugeHeight = 3;
constexpr u32 kAutoGaugeBlue = 0x18;
// The talisman ghost circles its saved place: a curve through ten points about it (0x005785F0, filled each frame),
// six segments of 21 steps.
constexpr std::array<std::array<i16, 2>, 10> kOrbit = {
    {{0, 0}, {0, 0}, {15, -10}, {45, 10}, {60, 0}, {45, -10}, {15, 10}, {0, 0}, {0, 0}, {15, -10}}
};

constexpr u16 kOrbitSteps = 0x14;
constexpr u16 kOrbitSegments = 5;
constexpr i16 kOrbitTurn = 3;  // the ghost faces back on the first three segments
// DrawFlash, DrawPulse, DrawTint.
constexpr int kTintedLevel = 0xF;
constexpr int kUntintedLevel = -12;

// ChooseCommand.
constexpr int kNoChoice = 0xFFFF;
constexpr int kItemChoice = 0;
constexpr int kSkillChoice = 1;
constexpr int kHealChoice = 2;
constexpr int kStatusChoice = 4;  // a status of bit 5 or 8: the attack

constexpr u8 kItemsChosen = 1;  // choicePhase
constexpr u8 kSkillsChosen = 2;

constexpr u32 kChoiceRoll = 10;
constexpr u32 kFirstItemRoll = 4;   // a roll up to it takes the first object
constexpr u32 kSecondItemRoll = 7;  // the second
constexpr u32 kFirstSkillRoll = 6;
constexpr u8 kItemWaitTurns = 7;
constexpr u8 kSkillWaitTurns = 5;
constexpr u32 kNoForcedStatus = 0x10000000;  // in UnitCommand::unk08: a forced unit (autoControl) does not choose it
constexpr i32 kFirstItemAction = 0x2C;       // the ready poses of an act kReadyAct by the object used
constexpr i32 kSecondItemAction = 0x2E;      // swd3e
constexpr i32 kThirdItemAction = 0x2F;
constexpr i32 kFirstSkillAction = 0x30;  // swd3e: a skill with a cast act
constexpr i32 kSecondSkillAction = 0x31;
constexpr u32 kEnragedFlag = 0x200000;     // stateFlags: the enemy is enraged and chooses by its enrage effect
constexpr u16 kEnrageSkillTop = 0x3E9;     // an effect below it takes a skill
constexpr i32 kEnrageObjectFrom = 0x1771;  // from it an object (the effect)
constexpr u32 kCoinChoices = 2;
constexpr u32 kLowLifeBonus = 3;           // a named enemy at half its hit points tries harder
constexpr u32 kChoiceBlocked = 0x1000;     // stateFlags: no command with buffs
constexpr u32 kPartyBuff = 0x10000;        // unk08: chosen only while a party member is buffed
constexpr u32 kAllPartyBuffs = 0x8180000;  // unk08: an object not chosen when all party members hold them
constexpr u16 kEnrageObjectMiss = 2;       // an enraged enemy takes its effect's object on 2..9
constexpr int kEnrageObject = 3;
constexpr u16 kWiseEnemy = 0x32;         // an object of a wiser enemy raises castSpeed
constexpr u32 kAttackStepsIn = 0x10000;  // stateFlags: the attack takes StepsIn alone (ChooseAttack)
constexpr u16 kDelayedCommand = 0xC8;

// EnemyHitDamage.
constexpr u16 kSlowedAilment = 0x40;  // EnemyHitDamage (swd3e): these ailments take the attack as their value
constexpr u16 kBurnAilment = 0x100;
constexpr u32 kStealsGold = 0x80000;   // UnitCommand::actionFlags: the hit steals gold
constexpr u32 kStealsItem = 0x100000;  // and an item
constexpr u16 kStealSound = 0x117;
constexpr u16 kStealFailSound = 0x116;
constexpr u8 kStolenCatchChance = 8;  // an enemy that stole flees easily
constexpr u32 kStealRoll = 10;
constexpr std::u8string_view kGoldStolenLine = u8"$1%s$0偷走了%d銀兩";  // 0x004C03A8
constexpr std::u8string_view kStealFailed = u8"偷竊失敗";               // 0x004BF398
constexpr int kStealMessageX = 0x118;
constexpr int kStealMessageY = 0xA;
constexpr i16 kStealMessageFrames = 0x32;
constexpr int kSpellEnrageEvent2 = 2;  // command 2: the target counts enrage event 2
constexpr i32 kHighWordMask = static_cast<i32>(0xFFFF0000u);
constexpr i32 kSignBit = 0x8000;
constexpr u32 kEnemySpreadRoll = 5;  // the bonus of other commands rolls below (level + unk5C) / (5..9)
constexpr u32 kEnemySpreadBase = 5;
constexpr u32 kGuardCutRoll = 0x1E;  // a guard cuts 10..39%
constexpr u32 kGuardCutBase = 10;
constexpr u16 kFanStep = 5;
constexpr u16 kFanShare = 0x14;  // the spirit fan guards more by each 20% of proficiency
constexpr std::array<u16, 5> kFanGuards = {0x1088, 0x10C9, 0x31E9, 0x31FF, 0x37FF};  // swd3e

// StepOrbCounters.
constexpr u16 kOrbStep = 0xC;  // the proficiency an element orb gains from a hit of its element

// RollDrop.
constexpr u32 kDropRoll = 20;

// RefineTalisman.
constexpr u16 kTwoChoices = 0x32;
constexpr u16 kTwoChoicesEnd = 0x4F;
constexpr u16 kThreeChoices = 0x50;
constexpr u16 kThreeChoicesEnd = 0x64;
constexpr u32 kRefineObjects = 3;
constexpr u32 kRefineRoll = 100;
constexpr u16 kRefineChance = 0x3C;
constexpr u16 kSureRefine = 0x5A;

// StepAccessoryCounters.
constexpr u16 kCounterFull = 100;          // the percent of a full counter
constexpr u16 kTreasureKind = 0x25;        // the dragon treasure's accessory kind (TreasureLevel)
constexpr i16 kFirstTreasureLevel = 0x32;  // AddTreasureExperience: the experience of each level
constexpr i16 kSecondTreasureLevel = 0x78;
constexpr i16 kThirdTreasureLevel = 0x12C;
constexpr i16 kLastTreasureLevel = 0x201;
constexpr i16 kTreasureTier1 = 4;
constexpr i16 kTreasureTier2 = 8;
constexpr i16 kTreasureTier3 = 0x10;
constexpr i32 kWeakEnemyShare = 3;
constexpr int kPulseRaise = 30;

// StepGauge.
constexpr int kAgilityShare = 4;                      // the gauge fills by a quarter of the agility a tick
constexpr int kDisobeyShare = 3;                      // a disobeying ghost's gauge falls back a third
constexpr i16 kCastCountdownFull = 0x960;             // StartCastCountdown
constexpr float kCastCountdownStep = 0.00041666668F;  // 0x004AAE1C: CastCountdownLength scales by 1 / 0x960
constexpr float kCastCountdownPixels = 62.0F;         // 0x004AAE18
constexpr int kBoostShare = 4;
constexpr int kInvisibleSlowdown = 4;

// Defense.
constexpr int kBarrierPercent = 70;
constexpr int kGatherDefenseTenths =
    10;  // Defense: a positive gatheredCharge scales the defence by gatheredCharge * 10 percent (swd3e)
constexpr int kSignBit16 = 0x8000;  // Defense: a role's defence negative in 16 bits

// DefeatFrame: the defeat poses (defeatPose) and their timing.
constexpr i32 kDefeatAction = 0x24;
constexpr i16 kDefeatedAtOnce = 0x3E8;
constexpr u8 kRisingPose = 1;

constexpr u8 kSplitRowsPose = 3;
constexpr u8 kSplitColumnsPose = 4;
constexpr u8 kFillPose = 5;
constexpr u8 kFadePose = 6;
constexpr u8 kQuartersPose = 7;
constexpr u8 kSweepPose = 8;
constexpr u8 kWavePose = 9;

constexpr u8 kSinkPose = 0xB;
constexpr u8 kZoomPose = 0xC;
constexpr u8 kStripsPose = 0xD;
constexpr u8 kHalvesPose = 0xE;
constexpr u8 kSlidePose = 0xF;
constexpr u8 kHopPose = 0x32;
constexpr u8 kProjectedPose = 0x33;
constexpr u8 kParticlePose = 0x64;
constexpr u32 kFlag2BC0Bit16 = 0x10000;  // the defeat takes kStrongDefeatAction
constexpr i32 kStrongDefeatAction = 0x28;
constexpr u8 kFlightPose = 0x10;
constexpr u8 kBossPose = 0x65;
constexpr std::u8string_view kDecodeFailed = u8"圖形還原失敗";  // 0x004BFC48
constexpr std::string_view kRoleFile = "C:\\cpp\\SWD102e\\role.cpp";
constexpr i16 kZoomFrames = 0x10;  // pose 0xC
constexpr int kZoomWiden = 0x60;
constexpr int kZoomFlatten = 6;
constexpr i32 kFlightEndX = 0x15E;  // pose 0x10: the end of the line
constexpr i32 kFlightEndY = 0x64;
constexpr int kFlightZoom = 0x200;
constexpr i16 kFlightStep = 2;
constexpr i32 kBossMusicFloor = 2;  // pose 0x65
constexpr int kBossShake = 3;
constexpr i32 kBossDefeatAct = 0x1CB6;
constexpr int kBossRumbleFrames = 0x1E;
constexpr u16 kBossRumbleSound = 0x229;
constexpr int kBossFlashFrames = 0x23;
constexpr int kBossSecondFlashFrames = 0x2D;
constexpr u16 kBossFlashSound = 0x233;
constexpr int kBossFlashRed = 25;
constexpr int kBossFlashGreen = 5;
constexpr int kBossFlashBlue = 5;
constexpr int kBossFlashLong = 3;
constexpr int kBossFlashShort = 2;

}  // namespace

// swd3e.exe 0x004910C0: while mark 1 is set, the four letters (frames 0..3 of digit font 0) pop in one after another
// (the later ones only advance once the first is past phase 0), then rise and fade out by 4 per frame
void BattleUnit::DrawGuardText(BattleServices& services)
{
    smooth::Scene scene;
    smooth::UnitFrame(*this).Guard(scene);
    scene.Show(services);
}

// swd3e.exe 0x00491A00: splits `amount` into the four digits of the current target slot (a set bit 15 negates it).
// While the barrier is up against a damage number, a hit only counts the barrier down and ends it with
// "$1%s$0抵抗所有攻擊解除" (stacked).
void BattleUnit::SetDamageDigits(BattleServices& services, int amount)
{
    if ((this->marks & BattleUnit::NoDamageMark) != 0)
    {
        return;
    }

    const u16 slot = this->targetCount;
    // A count stepped below zero (0x00490FF0) reads and writes outside the tables in the original.
    const bool inTable = slot < this->pushedTargets.size();

    if (inTable && this->pushedTargets[slot] == BattleUnit::DamageTarget &&
        (this->status & BattleUnit::ResistAll) != 0 && (amount & BattleUnit::Healing) == 0)
    {
        if (--this->barrierTurns != 0)
        {
            return;
        }

        this->Announce(services, kResistAllEnd, kAnnounceFlags);
        this->status &= ~BattleUnit::ResistAll;
        return;
    }

    if ((amount & BattleUnit::Healing) != 0)
    {
        amount = -amount;
    }

    if (!inTable)
    {
        return;
    }

    auto& digits = this->damageDigits[slot];
    digits[kThousandsDigit] = static_cast<i16>(amount / kThousands);
    amount -= kThousands * digits[kThousandsDigit];
    digits[kHundredsDigit] = static_cast<i16>(amount / kHundreds);
    amount -= kHundreds * digits[kHundredsDigit];
    digits[kTensDigit] = static_cast<i16>(amount / kTens);
    digits[kOnesDigit] = static_cast<i16>(amount - static_cast<u16>(static_cast<u16>(digits[kTensDigit]) * kTens));
}

// swd32.exe 0x0047E4C0 (unmatched in swd3e): the effects after the head node
int BattleUnit::HasEffectElement(i16 element) const
{
    if (element == 0)
    {
        return 0;
    }

    for (const EffectNode* node = this->effects.next.get(); node != nullptr; node = node->next.get())
    {
        if (element == static_cast<i16>(node->element))
        {
            return 1;
        }
    }

    return 0;
}

// swd3e.exe 0x00493D50: the effects after the head node
int BattleUnit::HasEffectBits(u32 bits) const
{
    for (const EffectNode* node = this->effects.next.get(); node != nullptr; node = node->next.get())
    {
        if ((node->bits & bits) != 0)
        {
            return 1;
        }
    }

    return 0;
}

// swd3e.exe 0x00493E20: applies the pending damage (bit 15: healing) with its number; true when the unit fell
bool BattleUnit::ApplyPendingDamage(BattleServices& services)
{
    if (this->pendingDamage == 0)
    {
        return false;
    }

    this->PushTarget(BattleUnit::DamageTarget);

    if ((this->pendingDamage & BattleUnit::Healing) != 0)
    {
        this->PushTarget(BattleUnit::HealTarget);
    }

    this->SetDamageDigits(services, static_cast<i16>(this->pendingDamage));
    this->StepTargetCount(services, 1);

    if ((this->pendingDamage & BattleUnit::Healing) == 0)
    {
        this->Stagger(services.state);
    }

    const int result = this->Damage(services, static_cast<i16>(this->pendingDamage), 0, 0);
    this->pendingDamage = 0;
    return result == 1;
}

// swd3e.exe 0x004946E0: the icons (picture 0x23B6, frame icon - 1) of the effects in a row, the head node first
void BattleUnit::DrawEffectIcons(BattleServices& services, int x, int y)
{
    smooth::Scene scene;
    smooth::UnitFrame(*this).DrawEffectIconsAdvance(services, x, y, scene);
    scene.Show(services);
}

// swd3e.exe 0x00495330: applies hit point damage and spirit and stamina changes; 1 when the unit falls (none for a
// positive hit under NoDamageMark or ResistAll, nor for a defeated unit). An enemy loses its override first, else its
// (32-bit) hit points, checking enrage cause 0 while it stands. A party role under DamageTransfer takes a positive hit
// only with enrage counter 0x2FD6 or damage pending, else the frame whitens and nothing happens; with StrikeBack armed
// the meter (topped at 95 times the proficiency plus 500) takes a share of the hit (a fifth plus the proficiency
// percent of four fifths, the whole at 100; a heal takes the proficiency percent of minus 80 percent of meterSum) into
// meterSum, emptied when the meter spills over; the gold guard pays from the gold while there is some (unsigned), the
// rest from the hit points.
int BattleUnit::Damage(BattleServices& services, int hitPoints, i16 spirit, i16 stamina)
{
    if ((hitPoints > 0 &&
         ((this->marks & BattleUnit::NoDamageMark) != 0 || (this->status & BattleUnit::ResistAll) != 0)) ||
        this->defeated == 1)
    {
        return 0;
    }

    if (this->kind != BattleUnit::PartyRole)
    {
        ObjectData& block = this->data->data;
        const i32 shield = this->hitPointsOverride;

        if (shield != 0)
        {
            this->hitPointsOverride = hitPoints < shield ? shield - hitPoints : 0;

            if (this->hitPointsOverride > block.maxHitPoints)
            {
                this->hitPointsOverride = block.maxHitPoints;
            }

            if (this->hitPointsOverride > 0)
            {
                return 0;
            }

            block.hitPoints = 0;
            this->hitPointsOverride = 0;
        }
        else
        {
            const i32 life = block.hitPoints;
            block.hitPoints = hitPoints < life ? life - hitPoints : 0;

            if (block.hitPoints < 0)
            {
                block.hitPoints = block.maxHitPoints;
            }

            if (block.hitPoints > block.maxHitPoints)
            {
                block.hitPoints = block.maxHitPoints;
            }

            if (block.hitPoints > 0)
            {
                this->EnrageCheck(services, 0, 0);
                return 0;
            }

            block.hitPoints = 0;
        }

        const u8 pose = this->defeatPose;
        this->dying = 1;
        this->glowLevel = 0;

        if (pose == 0)
        {
            this->defeatPose = static_cast<u8>(services.random.Below(kDefeatPoses) + 1);
        }

        return 1;
    }

    if ((this->status & BattleUnit::DamageTransfer) != 0)
    {
        if (hitPoints > 0 && this->enrageCounter2FD6 == 0 && this->pendingDamage == 0)
        {
            std::fill_n(services.screen, static_cast<std::size_t>(Display::Width) * Display::Height, kWhiteFrame);
            return 0;
        }

        this->enrageCounter2FD6 = 0;
    }

    if ((this->equipmentFlags & kMeterArmed) != 0)
    {
        const int proficiency = this->proficiency;
        int share = 0;

        if (hitPoints <= 0)
        {
            share = proficiency * (kMeterHealShare * this->meterSum / BattleUnit::Percent) / BattleUnit::Percent;
        }
        else
        {
            share = kMeterBaseShare * hitPoints / BattleUnit::Percent +
                    proficiency * (kMeterHitShare * hitPoints / BattleUnit::Percent) / BattleUnit::Percent;

            if (proficiency == BattleUnit::Percent)
            {
                share = hitPoints;
            }
        }

        services.hud.SetMeterLimit(static_cast<i16>(kMeterLimitScale * proficiency + kMeterLimitBase));

        if (services.hud.AddToMeter(static_cast<i16>(share)) == 0)
        {
            this->meterSum = 0;
        }
        else
        {
            this->meterSum = static_cast<i16>(this->meterSum + share);

            if (this->meterSum < 0)
            {
                this->meterSum = 0;
            }
        }
    }

    RoleRecord& record = *this->roleRecord;
    i32& gold = services.party.variables[Party::Gold];

    auto loseHitPoints = [&record](int amount)
    {
        record.hitPoints = static_cast<i16>(record.hitPoints - amount);

        if (record.hitPoints > record.maxHitPoints)
        {
            record.hitPoints = record.maxHitPoints;
        }
    };

    if (this->goldGuard != 1 || gold == 0)
    {
        loseHitPoints(hitPoints);
    }
    else if (hitPoints > 0)
    {
        if (static_cast<u32>(gold) < static_cast<u32>(hitPoints))
        {
            const int rest = hitPoints - static_cast<u16>(gold);
            gold = 0;
            loseHitPoints(rest);
        }
        else
        {
            gold -= hitPoints;
        }
    }

    record.spirit = static_cast<i16>(record.spirit + spirit);

    if (record.spirit > record.maxSpirit)
    {
        record.spirit = record.maxSpirit;
    }

    record.stamina = static_cast<i16>(record.stamina + stamina);

    if (record.stamina > record.maxStamina)
    {
        record.stamina = record.maxStamina;
    }

    if (record.spirit <= 0)
    {
        record.spirit = 0;
    }

    if (record.stamina <= 0)
    {
        record.stamina = 0;
    }

    if (record.hitPoints > 0)
    {
        return 0;
    }

    record.hitPoints = 0;
    this->dying = 1;

    if (this->autoControl == 1)
    {
        this->defeatPose = kFallbackDefeatPose;
    }

    return 1;
}

// swd32.exe 0x0047F340 (unmatched in swd3e)
int BattleUnit::EffectFlag2() const
{
    return (this->equipmentFlags & BattleUnit::BladeReturn) != 0 ? 1 : 0;
}

// swd32.exe 0x0047F360 (unmatched in swd3e)
int BattleUnit::EffectFlag3() const
{
    return (this->equipmentFlags & BattleUnit::HitCancel) != 0 ? 1 : 0;
}

// swd3e.exe 0x00495670: a fixed pose overrides the requested one
void BattleUnit::SetDefeatPose(u8 pose)
{
    this->defeatPose = pose;

    if (this->fixedPose != 0)
    {
        this->defeatPose = this->fixedPose;
    }
}

// swd3e.exe 0x00495690
void BattleUnit::SetDefeatPoseFixed(u8 pose)
{
    this->fixedPose = pose;
    this->defeatPose = pose;
}

// swd3e.exe 0x00491690: clears the unit between battles: its actions (the slot actions 0..7 and 10), placement,
// command and target lists, the start of its skill name, effects (all freed), a party role's block, the weak enemies'
// evasion streak, and its state words; the targets back to -1
void BattleUnit::Reset(BattleServices& services)
{
    this->mainAct = ActState{};
    this->standAct = ActState{};
    this->castAct = ActState{};
    this->recoilAct = ActState{};
    this->attackAct = ActState{};
    this->unk5E8 = ActState{};
    this->slotActs[BattleUnit::SlotActs - 1] = ActState{};

    for (int slot = 0; slot < kSlotActsPerTurn; ++slot)
    {
        this->slotActs[static_cast<std::size_t>(slot)] = ActState{};
    }

    this->placement = UnitPlacement{};
    this->command = UnitCommand{};
    this->numberFades = {};
    this->pushedTargets = {};
    this->trails = {};
    this->digitHops = {};
    std::fill_n(this->skillName.begin(), BattleUnit::ClearedNameBytes, '\0');
    this->ExpireEffects(services, 1);

    if (this->kind == BattleUnit::PartyRole && this->data != nullptr)
    {
        this->ownedData.reset();
        this->data = nullptr;
    }

    services.state.enemyEvadeStreak = 0;

    this->targets = {BattleUnit::NoTarget, BattleUnit::NoTarget, BattleUnit::NoTarget, BattleUnit::NoTarget};
    this->aim = BattleUnit::NoAim;
    this->fadeLevel = BattleUnit::Opaque;
    this->brightLevel = 1;
    this->flashPhase = BattleUnit::FlashStart;
    this->flashFall = BattleUnit::FlashPeak;
    this->slotTint = 0;
    this->unk2B68 = 0;
    this->unk2B6C = 0;
    this->marks = 0;
    this->status = 0;
    this->guardPose = 0;
    this->glowLevel = 0;
    this->action = 0;
    this->commandAttack = 0;
    this->actId = 0;
    this->gauge = 0;
    this->unk2F30 = 0;
    this->glowPhase = 0;
    this->commandA = 0;
    this->unk2F8A = 0;
    this->unk2F8E = 0;
    this->caughtCount = 0;
    this->hurtStep = 0;
    this->castCounting = 0;
    this->targetCount = 0;
    this->queuedActions = 0;
    this->damageSlot = 0;
    this->landedActions = 0;
    this->stateFlags = 0;
    this->healChoice = 0;
    this->unk2FC4 = 0;
    this->evadeSkill = 0;
    this->defeatPose = 0;
    this->fixedPose = 0;
    this->commandFlags = 0;
    this->idleTurns = 0;
    this->itemWait = 0;
    this->skillWait = 0;
    this->choicePhase = 0;
    // The rebuild (deviations.md): a 連擊 taken in the battle before but not attacked with is not kept.
    this->extraAttacks = 0;
    this->pendingDamage = 0;
    this->equipmentFlags = 0;
    this->accessoryCommands = 0;
    this->castCountdown = 0;
    this->enrageCounter2FD3 = 0;
    this->enrageCounter2FD5 = 0;
    this->enrageCounter2FD6 = 0;
    this->unk2FD7 = 0;
    this->enrageCounter2FD8 = 0;
    this->enrageElement = 0;
    this->evadeCounter = 0;
    this->poisonTurns = 0;
    this->meterSum = 0;
    this->unk2FD9 = 0;
    this->unk2FDA = 0;
    this->kind = 0;
    this->unk2FE4 = 0;
    this->sweeping = 0;
    this->inAction = 0;
    this->gaugeFilled = 0;
    this->aimed = 0;
    this->defeated = 0;
    this->outline = 0;
    this->charging = 0;
    this->actionStarted = 0;
    this->stage = 0;
    this->held = 0;
    this->unk3014 = 0;
    this->numbersShown = 0;
    this->regenerationShown = false;
    this->unk301C = 0;
    this->unk3020 = 0;
    this->attackPose = 0;
    this->target = 0;
    this->extraNumber = 0;
    this->unk302C = 0;
    this->guarding = 0;
    this->unk3034 = 0;
    this->dying = 0;
    this->unk300C = 0;
    this->standingAside = 0;
    this->absorbing = 0;
    this->partyMember = 0;
    this->autoControl = 0;
    this->guestControl = 0;
    this->ghost = 0;
    this->ghostFlags = 0;
    this->facing = 0;
    this->unk3054 = 0;
    this->facingTurnsBack = 0;
    this->goldGuard = 0;
    this->noHurtAction = 0;
}

// swd3e.exe 0x00495BF0
int BattleUnit::SetFacing(int value)
{
    this->facing = value;
    return value;
}

// swd3e.exe 0x0049B170
void BattleUnit::SetDisplayName(std::span<const char> name)
{
    this->displayName = name;
}

// swd3e.exe 0x0049A9C0: a party role's maximum stamina and its stamina (nothing for an enemy)
void BattleUnit::GetStamina(u16& maximum, u16& value) const
{
    if (this->kind == BattleUnit::PartyRole)
    {
        maximum = static_cast<u16>(this->roleRecord->maxStamina);
        value = static_cast<u16>(this->roleRecord->stamina);
    }
}

// swd3e.exe 0x0049A9F0: a party role's maximum spirit and its spirit (nothing for an enemy)
void BattleUnit::GetSpirit(u16& maximum, u16& value) const
{
    if (this->kind == BattleUnit::PartyRole)
    {
        maximum = static_cast<u16>(this->roleRecord->maxSpirit);
        value = static_cast<u16>(this->roleRecord->spirit);
    }
}

// swd3e.exe 0x0049B680: the hit points and their maximum: a party role's from its record, an enemy's from its object
// (its current hit points when overridden)
void BattleUnit::GetHitPoints(i32& value, i32& maximum) const
{
    if (this->kind == BattleUnit::PartyRole)
    {
        maximum = this->roleRecord->maxHitPoints;
        value = this->roleRecord->hitPoints;
        return;
    }

    value = this->data->data.hitPoints;

    if (this->hitPointsOverride != 0)
    {
        value = this->hitPointsOverride;
    }

    maximum = this->data->data.maxHitPoints;
}

// swd3e.exe 0x00487C40: the action gauge filled by a quarter of the agility with speedShift added (speed up) and taken
// (speed down), with a quarter more and one when boosted, an invisible unit losing half the proficiency percent of it
// and 4, while below full; a full gauge marks the unit ready (true). Held, stopped (GaugeStopped) and stateFlags bit 31
// units do not move.
int BattleUnit::AdvanceGauge(const BattleServices& services, int boost)
{
    if ((this->marks & BattleUnit::Held) != 0 || (this->marks & BattleUnit::GaugeStopped) != 0 ||
        static_cast<i32>(this->stateFlags) < 0)
    {
        return 0;
    }

    const u16 gauge = this->gauge;

    if (static_cast<i32>(gauge) < services.state.gaugeFull)
    {
        int up = 0;
        int down = 0;

        if ((this->status & BattleUnit::SpeedUp) != 0)
        {
            up = this->speedShift;
        }

        if ((this->status & BattleUnit::SpeedDown) != 0)
        {
            down = this->speedShift;
        }

        int step = (up + this->data->data.agility - down) / kAgilityDivisor;

        if (boost == 1)
        {
            step += step / kBoostDivisor + 1;
        }

        int loss = 0;

        if ((this->status & BattleUnit::Invisible) != 0)
        {
            loss = step * this->proficiency / BattleUnit::Percent / 2 + kInvisibleLoss;
        }

        this->gaugeFilled = 0;
        this->gauge = static_cast<u16>(step + gauge - loss);
        return 0;
    }

    this->gaugeFilled = 1;
    this->unk302C = 0;

    if (this->facingTurnsBack == 1)
    {
        this->facingTurnsBack = 0;
        this->facing = 0;
    }

    return 1;
}

// The command block read as the skill script it was loaded from (the same 0x28-byte record in the original).
SkillScript BattleUnit::CommandSkill() const
{
    SkillScript skill;
    skill.unk00 = static_cast<u32>(this->command.unk00);
    skill.flags = this->command.actionFlags;
    skill.statusBits = static_cast<u32>(this->command.statusBits);
    skill.flagsAndValue = MakeWords(static_cast<u16>(this->command.value), this->command.flags);
    skill.resistanceAndFollowAct = MakeWords(this->command.followAct, this->command.resistance);
    skill.castAct = this->command.castAct;
    skill.sweepGap = this->command.sweepGap;
    skill.castSpeed = this->command.castSpeed;
    skill.ailment = this->command.ailment;
    skill.element = this->command.element;
    skill.pose = this->command.pose;
    skill.actSpeed = static_cast<u16>(this->command.actSpeed);
    skill.calledAct = this->command.calledAct;
    skill.stealChance = this->command.stealChance;
    skill.target = this->command.target;
    skill.unk28 = this->command.unk28;
    skill.turns = this->command.turns;
    return skill;
}

// The skill script `id` read into the command (0x00476A80 on the record at +0xD90; it sets only the fields its
// opcodes name).
void BattleUnit::LoadCommand(Database& database, u16 id)
{
    SkillScript skill = this->CommandSkill();
    database.LoadSkill(skill, id);
    this->command.unk00 = static_cast<i32>(skill.unk00);
    this->command.actionFlags = skill.flags;
    this->command.statusBits = static_cast<i32>(skill.statusBits);
    this->command.flags = static_cast<u16>(skill.flagsAndValue);
    this->command.value = static_cast<i16>(HighWord(skill.flagsAndValue));
    this->command.resistance = LowWord(skill.resistanceAndFollowAct);
    this->command.followAct = HighWord(skill.resistanceAndFollowAct);
    this->command.castAct = skill.castAct;
    this->command.sweepGap = skill.sweepGap;
    this->command.castSpeed = skill.castSpeed;
    this->command.ailment = skill.ailment;
    this->command.element = skill.element;
    this->command.pose = skill.pose;
    this->command.actSpeed = static_cast<i16>(skill.actSpeed);
    this->command.calledAct = skill.calledAct;
    this->command.stealChance = skill.stealChance;
    this->command.target = skill.target;
    this->command.unk28 = skill.unk28;
    this->command.turns = skill.turns;
}

// swd3e.exe 0x0049D3B0
ObjectRecord* BattleUnit::Data() const
{
    return this->data;
}

// swd3e.exe 0x00483490
bool BattleUnit::MayFlee() const
{
    return (this->marks & BattleUnit::NoFlee) == 0;
}

// swd3e.exe 0x00495C10: held (by the mark)
int BattleUnit::IsHeld() const
{
    return (this->marks & BattleUnit::Held) != 0 ? 1 : 0;
}

// swd3e.exe 0x00495C00
u16 BattleUnit::ActId() const
{
    return this->actId;
}

// swd3e.exe 0x00499EC0: the drain of the command: an attack drain (bit 8) drains life with a vampire ring (8) and hit
// points otherwise (1); bit 9 drains spirit (2); bit 10 stamina (4)
u16 BattleUnit::DrainKind() const
{
    const u32 flags = this->command.actionFlags;

    if ((flags & UnitCommand::DrainsLife) != 0)
    {
        return (this->equipmentFlags & BattleUnit::LifeDrain) != 0 ? u16{BattleUnit::DrainedLife}
                                                                   : u16{BattleUnit::DrainedHitPoints};
    }

    if ((flags & UnitCommand::DrainsSpirit) != 0)
    {
        return BattleUnit::DrainedSpirit;
    }

    return (flags & UnitCommand::DrainsStamina) != 0 ? u16{BattleUnit::DrainedStamina} : u16{0};
}

// swd3e.exe 0x0049A950
int BattleUnit::Confused() const
{
    return (this->status & BattleUnit::Confusion) != 0 ? 1 : 0;
}

// swd3e.exe 0x00498CD0
int BattleUnit::Regressed() const
{
    return (this->marks & BattleUnit::RegressedMark) != 0 ? 1 : 0;
}

// swd3e.exe 0x0049C2C0: gatheredCharge plus one in the low word (the high word is left over); its only caller
// (0x00478FA0) sign-extends the word
i32 BattleUnit::GatheredChargeShown() const
{
    return static_cast<i16>(this->gatheredCharge + 1);
}

// swd3e.exe 0x0049C2D0: the proficiency of accessory kind kGatherAccessory taken, whether gatheredCharge is below a
// tenth of it
bool BattleUnit::ChargeBelowProficiency(CounterList& proficiency)
{
    this->AccessoryProficiency(kGatherAccessory, proficiency);
    return this->gatheredCharge < static_cast<i32>(this->proficiency / kGatherShare);
}

// swd3e.exe 0x0049B160
int BattleUnit::SetInAction(int value)
{
    this->inAction = value;
    return value;
}

// swd3e.exe 0x0049B180: the facing (and +0x2B20) set, unless the unit is a defeated party role
int BattleUnit::SetFacingIfAble(int value)
{
    if (this->kind != BattleUnit::PartyRole || this->defeated != 1)
    {
        this->facingTurnsBack = value;
        this->facing = value;
        return value;
    }

    return 1;
}

// swd3e.exe 0x00498DB0: the nudge of a hit and how the unit is drawn by it (kRising, kDropping); a shake (1) only
// marks the unit nudged for HurtFrame
void BattleUnit::SetNudge(u16 nudge, u16 saved)
{
    this->nudge = nudge;
    this->drawAtSaved = saved;

    if (saved == kShaken)
    {
        this->nudged = 1;
        this->drawAtSaved = 0;
        this->nudge = 0;
    }
}

// swd3e.exe 0x0049A970: the two values of a command that names a target (flag 1)
bool BattleUnit::CommandTarget(u16& target, u16& second) const
{
    if ((this->command.flags & UnitCommand::TargetsUnit) == 0)
    {
        return false;
    }

    target = this->command.target;
    second = this->command.unk28;
    return true;
}

// swd3e.exe 0x00498CC0
int BattleUnit::MarkBit1() const
{
    return (this->marks >> 1) & 1;
}

// swd3e.exe 0x00498CB0
bool BattleUnit::MarkBit8Clear() const
{
    return (this->marks & BattleUnit::SealedMark) == 0;
}

// swd3e.exe 0x00499EB0: the role's battle block starts with 0x30
bool BattleUnit::FuryFull() const
{
    return *this->roleBlock == BattleUnit::MaxFury;
}

// swd3e.exe 0x00482350
int BattleUnit::CommandThrows() const
{
    return (this->commandFlags & BattleUnit::Throws) != 0 ? 1 : 0;
}

// swd3e.exe 0x00482360
int BattleUnit::CommandCallsEscort() const
{
    return (this->commandFlags & BattleUnit::CallsEscort) != 0 ? 1 : 0;
}

// swd3e.exe 0x00498D40: the main act started over (cleared, the cast act marked done and guardPose set) when it waits
// or when forced; guard pose 1 also ends the barrier against all attacks
bool BattleUnit::RestartMainAct(i16 value, int force)
{
    if (value == 1)
    {
        this->barrierTurns = 0;
        this->status &= ~BattleUnit::ResistAll;
    }

    if (this->mainAct.waiting != 1 && force != 1)
    {
        return false;
    }

    this->mainAct = ActState{};
    this->castAct.waiting = 1;
    this->guardPose = value;
    return true;
}

// swd32.exe 0x00476140 (unmatched in swd3e): the command sets status bit 28, or its flag 12
int BattleUnit::CommandStatusBit() const
{
    if ((static_cast<u32>(this->command.statusBits) & kCommandStatusBit) != 0)
    {
        return 1;
    }

    return (this->command.actionFlags & UnitCommand::Summons) != 0 ? 1 : 0;
}

// swd3e.exe 0x00489300
void BattleUnit::SummonValues(u16& value, u16& turns) const
{
    value = this->command.calledAct;
    turns = this->command.turns;
}

// swd3e.exe 0x004892D0: whether the enemy may be taken, the aim of 收化 and 誘餌 (crossed out otherwise): not a boss,
// of the absorbable kind and of a category up to ObjectData::LastAbsorbableCategory (the first checks of
// BattleRole::CanAbsorb)
bool BattleUnit::IsAbsorbable() const
{
    const u32 kind = this->data->data.kind;

    if ((kind & ObjectData::Boss) != 0)
    {
        return false;
    }

    if ((kind & ObjectData::Absorbable) != 0)
    {
        return this->data->data.category <= ObjectData::LastAbsorbableCategory;
    }

    return false;
}

// swd3e.exe 0x00487F80: the object's unk66 (30% more under flag 2BC0 bit 21) and unk90
void BattleUnit::Rewards(u16& first, u16& second) const
{
    first = this->data->data.experience;
    second = this->data->data.gold;

    if ((this->stateFlags & kFlag2BC0Pulse) != 0)
    {
        first = static_cast<u16>(first + kPulseRaise * this->data->data.experience / BattleUnit::Percent);
    }
}

// swd3e.exe 0x00499FA0: the value (+0x40, low 14 bits) of the worn accessory of `kind`, 0 without one (and for kind
// 0x28 under the StrikeBackArmed flag)
u16 BattleUnit::AccessoryValue(u16 kind) const
{
    for (const ObjectRecord& accessory : this->accessories)
    {
        if (static_cast<i32>(static_cast<i16>(accessory.data.actionKind)) == static_cast<i32>(kind))
        {
            if (accessory.data.actionKind == kStrikeBackAccessory &&
                (this->equipmentFlags & BattleUnit::StrikeBackArmed) != 0)
            {
                return 0;
            }

            return static_cast<u16>(accessory.data.costBits & kAccessoryValueMask);
        }
    }

    return 0;
}

// swd3e.exe 0x00499F40: the proficiency in percent of the worn accessory of `kind` (kept at +0x26DC; the last one
// kept without such an accessory)
i16 BattleUnit::AccessoryProficiency(u16 kind, CounterList& proficiency)
{
    for (const ObjectRecord& accessory : this->accessories)
    {
        if (static_cast<i32>(static_cast<i16>(accessory.data.actionKind)) == static_cast<i32>(kind))
        {
            this->proficiency = static_cast<u16>(FindCounterPercent(proficiency, static_cast<i16>(accessory.data.act)));
            return static_cast<i16>(this->proficiency);
        }
    }

    return static_cast<i16>(this->proficiency);
}

// swd3e.exe 0x004893C0: the enemy skills (+0x78..+0x7C) set where non-zero; the fourth value goes to the first
// skill count +0x7A as well (an original bug, kept)
void BattleUnit::SetEnemySkills(i16 first, i16 second, i16 third, i16 fourth)
{
    ObjectData& object = this->data->data;

    if (first != 0)
    {
        object.skillA = static_cast<u16>(first);
    }

    if (second != 0)
    {
        object.skillACount = static_cast<u16>(second);
    }

    if (third != 0)
    {
        object.skillB = static_cast<u16>(third);
    }

    if (fourth != 0)
    {
        object.skillACount = static_cast<u16>(fourth);
    }
}

// swd3e.exe 0x00489350: the object's words +0x6C..+0x76 (the three items and their counts) set where non-zero
void BattleUnit::SetEnemyItems(i16 a, i16 b, i16 c, i16 d, i16 e, i16 f)
{
    ObjectData& object = this->data->data;
    const std::array<std::pair<i16, u16*>, 6> words = {{
        {a, &object.itemA},
        {b, &object.itemACount},
        {c, &object.itemB},
        {d, &object.itemBCount},
        {e, &object.itemC},
        {f, &object.itemCCount},
    }};

    for (const auto& [value, word] : words)
    {
        if (value != 0)
        {
            *word = static_cast<u16>(value);
        }
    }
}

// swd3e.exe 0x00489320: the object's five resistances from the low bytes of five words
void BattleUnit::SetResistances(std::span<const i16, 5> values)
{
    for (std::size_t element = 0; element < this->data->data.resistances.size(); ++element)
    {
        this->data->data.resistances[element] = static_cast<u8>(values[element]);
    }
}

// swd3e.exe 0x00499EF0: the unit has an action and its main act shows picture `picture` - 1 (-1: the main act waits)
bool BattleUnit::ShowsPicture(i16 picture) const
{
    if (this->action == 0)
    {
        return false;
    }

    if (picture != -1)
    {
        // 0x00499F1C: the zero-extended picture against the sign-extended picture - 1
        return static_cast<int>(this->mainAct.picture) == picture - 1;
    }

    return this->mainAct.waiting == 1;
}

// swd3e.exe 0x00488BB0: skill `id` of mon.dat taken as the unit's action: its act (written to the whole dword, the
// high word 0), its name, its command script (the command's +0x0E adding to +0x2EB0) and command 2
void BattleUnit::LoadSkillAction(Database& database, u16 id, i32& act)
{
    database.LoadObject(this->object, id);
    act = this->object.data.act;
    const std::span<const char> name(this->object.data.name);
    const std::size_t length = std::min<std::size_t>(strnlen(name.data(), name.size()), this->skillName.size() - 1);
    std::copy_n(name.begin(), length, this->skillName.begin());
    this->skillName[length] = '\0';
    this->LoadCommand(database, this->object.data.skillScript);
    this->commandAttack = static_cast<u16>(this->commandAttack + static_cast<u16>(this->command.value));
    this->SetCommand(BattleUnit::SkillCommand);
    this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);
}

// swd3e.exe 0x00488C20: an enemy's command: with +0x2FB6 a command of flag 2 runs (command 2, its cast act returned);
// otherwise the enemy's own skill script is read afresh, +0x2EB0 starts from its attack and command 1 follows
u16 BattleUnit::PrepareCommand(Database& database)
{
    if (this->attackPose != 0)
    {
        if ((this->command.flags & UnitCommand::CastsSkill) == 0)
        {
            return 0;
        }

        this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);
        this->SetCommand(BattleUnit::SkillCommand);
        return this->command.castAct;
    }

    this->commandAttack = 0;
    this->command = UnitCommand{};
    this->LoadCommand(database, this->data->data.skill);
    this->commandAttack = static_cast<u16>(this->commandAttack + this->data->data.attack);
    this->SetCommand(BattleUnit::AttackCommand);
    return 0;
}

// swd3e.exe 0x00488B30: an enemy that uses objects and is not marked SealedMark heals itself: on a roll of 0..4 its
// first way, on 5..9 its second, when it has uses of it (the hit points are no longer looked at)
bool BattleUnit::ChooseHeal(BattleServices& services)
{
    const ObjectData& object = this->data->data;

    if ((this->marks & BattleUnit::SealedMark) != 0 || object.itemChance == 0)
    {
        return false;
    }

    const auto roll = static_cast<u16>(services.random.Below(kHealRoll));

    if (roll < kHealRoll / 2)
    {
        if (object.healCountA != 0)
        {
            this->healChoice = kFirstHeal;
            return true;
        }
    }
    else if (roll < kHealRoll && object.healCountB != 0)
    {
        this->healChoice = kSecondHeal;
        return true;
    }

    return false;
}

// swd3e.exe 0x00498CE0: a command that does not move across (flag 4) starts at x 0, or 0x280 for a target command of
// an enemy or of a role facing left; one that does not move down (flag 5) at y 0
void BattleUnit::ClearMoveAxes(u16& x, u16& y) const
{
    if ((this->command.actionFlags & UnitCommand::StaysAcross) != 0)
    {
        x = 0;

        if ((this->command.flags & UnitCommand::TargetsUnit) != 0)
        {
            if (this->kind == BattleUnit::PartyRole && this->facing == 1)
            {
                x = Display::Width;
            }

            if (this->kind == 0)
            {
                x = Display::Width;
            }
        }
    }

    if ((this->command.actionFlags & UnitCommand::StaysDown) != 0)
    {
        y = 0;
    }
}

// swd3e.exe 0x00485AD0: a roll of 0..99 at most 70% of `percent` plus 10 (16-bit compare)
bool RollChance(Random& random, int percent)
{
    return static_cast<u16>(kChanceScale * percent / BattleUnit::Percent + kChanceBase) >=
           static_cast<u16>(random.Below(BattleUnit::Percent));
}

// swd3e.exe 0x00497900: the damage of this unit's hit on `target` (negative: healing; -1 shows no number), with the
// spirit and stamina changes it makes. A stone target takes no hit that does not restore; a buff that lands with no
// restore and a ShowsResistances command show no number. A party target rolls the command's ailment against its
// chance; an enemy's defence is Defense, and its ailment (its value first taken through the elements unless the command
// is a spell) lands on a roll against its object's chance raised by the wisdom over its own (a twentieth; a Boss enemy
// only for ailments without bits 0x24 and 0x200, a resisted one never; ailment bit 15 fells it outright), after which
// a command with no value or attack shows no number; its pose and enrage cause 0 follow. A restoring command cures and
// heals at once. An attack (commands 1, 0x1A, 0x18) takes the attack (the battle record's bonus when enraged, for an
// auto, guest or ghost unit without a value, 70 percent under GhostGuards), times gatheredCharge + 1, plus a roll on
// the level, raised and cut by the attack effects, less the defence (at least 1), scaled when enraged, 2.5 times with
// BladeReturn and by the elements; under 強攻擊 the act of a party member adds its effect (falling, draining,
// 85 percent, 200 percent); doubled against status bit 1. Command 0x28 takes the meter's sum, 0x1B scales by the
// strength, 0x1F returns at once; spells (2, 0x16, 3, CastsMagic) take their value and a roll (a ghost's by its
// wisdom, CastsMagic by the weapon's attack). The original computes the damage in 16 bits.
i16 BattleUnit::HitDamage(BattleServices& services, BattleUnit& target, i16& spiritDamage, i16& staminaDamage)
{
    i32 attack = static_cast<u16>(this->commandAttack);
    i16 value = this->command.value;
    spiritDamage = 0;
    staminaDamage = 0;
    i32 healHitPoints = 0;
    i32 healSpirit = 0;
    i32 healStamina = 0;
    bool resisted = false;
    const RoleRecord* targetRecord = nullptr;
    const ObjectRecord* targetData = nullptr;
    std::array<u8, kElementResistances> resistances = {};
    target.PushTarget(BattleUnit::DamageTarget);
    const bool restores = (this->command.actionFlags & UnitCommand::Restores) != 0;

    if (!restores && target.HasEffectBits(BattleUnit::Stone) == 1)
    {
        return 0;
    }

    if (target.AddBuff(services, this->CommandSkill()) == 1 && this->restoreHitPoints == 0 &&
        this->restoreSpirit == 0 && this->restoreStamina == 0)
    {
        return -1;
    }

    if ((this->command.actionFlags & UnitCommand::ShowsResistances) != 0)
    {
        return -1;
    }

    const u16 element = this->command.resistance;
    const bool elemental = element != 0 && element <= kElementLimit;
    u32 defense = 0;

    auto elementScale = [&resistances, element](i16& scaled)
    {
        return ApplyElement(resistances, static_cast<i16>(element), scaled);
    };

    if (target.kind == BattleUnit::PartyRole)
    {
        targetRecord = static_cast<const RoleRecord*>(target.SelectEntry(0));
        defense = targetRecord->defenseBonus;
        std::copy_n(targetRecord->resistances.begin(), resistances.size(), resistances.begin());

        if (static_cast<u16>(services.random.Below(BattleUnit::AilmentRoll)) >
            static_cast<u16>(targetRecord->ailmentChance))
        {
            target.AddAilment(services, this->CommandSkill());
        }

        target.SetDefeatPose(LowByte(this->command.pose));
    }
    else
    {
        targetData = target.Data();
        defense = static_cast<u32>(target.Defense());
        std::copy_n(targetData->data.resistances.begin(), resistances.size(), resistances.begin());
        const u16 ailment = this->command.ailment;

        if (ailment != 0)
        {
            const u16 kind = this->commandA;

            if (value != 0 && kind != BattleUnit::SkillCommand && (this->commandFlags & BattleUnit::CastsMagic) == 0 &&
                kind != BattleUnit::ThunderCommand && kind != BattleUnit::ItemCommand && elemental &&
                target.MagicWarded() == 0 && elementScale(value) == 1)
            {
                resisted = true;
            }

            u16 raise = 0;
            const ObjectData& object = targetData->data;

            if (object.ailmentChance != 0)
            {
                const int over = static_cast<u16>(this->battleRecord->wisdom) - object.wisdom;

                if (over > 0)
                {
                    raise = static_cast<u16>(over / kWisdomShare);
                }
            }

            auto struck = [&target, &services]
            {
                target.Stagger(services.state);
            };

            auto evaded = [&target, &services]
            {
                target.RollEvade(services, kEvadeRoll);
            };

            auto nothingShown = [this, value]
            {
                return value == 0 && this->commandAttack == 0;
            };

            auto missed = [this, value, &struck, &evaded]
            {
                if (value != 0 || this->commandAttack != 0)
                {
                    struck();
                }
                else
                {
                    evaded();
                }
            };

            if (static_cast<u16>(services.random.Below(BattleUnit::AilmentRoll)) < raise + object.ailmentChance)
            {
                if ((object.kind & ObjectData::Boss) != 0)
                {
                    if ((ailment & kUnlandedAilments) == 0 && (ailment & kStatsScaledAilment) == 0)
                    {
                        if (target.AddAilment(services, this->CommandSkill()) == 1)
                        {
                            struck();
                        }
                    }
                    else
                    {
                        evaded();
                    }

                    if (nothingShown())
                    {
                        return -1;
                    }
                }
                else if (!resisted)
                {
                    if (target.AddAilment(services, this->CommandSkill()) == 1)
                    {
                        struck();

                        if ((ailment & kFellingAilment) != 0)
                        {
                            i32 hitPoints = 0;
                            i32 maximum = 0;
                            target.GetHitPoints(hitPoints, maximum);
                            target.Damage(services, kFellingDamage, 0, 0);
                            return static_cast<i16>(hitPoints);
                        }
                    }
                    else
                    {
                        missed();
                    }

                    if (nothingShown())
                    {
                        return -1;
                    }
                }
                else if (nothingShown())
                {
                    return -1;
                }
            }
            else if (this->autoControl != 1 || this->commandA == BattleUnit::SkillCommand || this->attackPose != 0)
            {
                missed();

                if (nothingShown())
                {
                    return -1;
                }
            }
            else
            {
                struck();
            }
        }

        target.SetDefeatPose(LowByte(this->command.pose));
        target.EnrageCheck(services, 0, static_cast<i16>(element));
    }

    if (this->command.ailment != kSleepAilment && this->restoreHitPoints == 0 && this->restoreSpirit == 0 &&
        this->restoreStamina == 0 && target.HasStatus(kSleepAilment))
    {
        target.CureEffects(services, kSleepAilment);
    }

    if (this->healPercent == 1)
    {
        if (targetRecord != nullptr)
        {
            healHitPoints = targetRecord->maxHitPoints * static_cast<i16>(this->restoreHitPoints) / BattleUnit::Percent;
            healSpirit = targetRecord->maxSpirit * static_cast<i16>(this->restoreSpirit) / BattleUnit::Percent;
            healStamina = targetRecord->maxStamina * static_cast<i16>(this->restoreStamina) / BattleUnit::Percent;
        }
    }
    else
    {
        healHitPoints = this->restoreHitPoints;
        healSpirit = this->restoreSpirit;
        healStamina = this->restoreStamina;
    }

    if (restores)
    {
        target.CureEffects(services, this->command.ailment);
        spiritDamage = static_cast<i16>(healSpirit);
        staminaDamage = static_cast<i16>(healStamina);

        if (static_cast<u16>(healHitPoints) == 0)
        {
            return -1;
        }

        target.PushTarget(BattleUnit::HealTarget);
        return static_cast<i16>(-healHitPoints);
    }

    const u16 kind = this->commandA;

    if (kind == BattleUnit::AttackCommand || kind == BattleUnit::SureHitCommand ||
        kind == BattleUnit::GroupAttackCommand)
    {
        target.CountEnrageEvent(0);

        if ((this->accessoryCommands & kAttackFromBonus) != 0)
        {
            attack = this->battleRecord->attackBonus;
        }

        if (this->AutoControl() == 1 || this->GuestControl() == 1 || this->ghost == 1)
        {
            if (value == 0)
            {
                attack = this->battleRecord->attackBonus;
            }

            if ((this->ghostFlags & BattleUnit::GhostGuards) != 0)
            {
                attack = kGuardingGhostPercent * this->battleRecord->attackBonus / BattleUnit::Percent;
            }
        }

        if (this->gatheredCharge > 0)
        {
            const i32 times = this->gatheredCharge + 1;
            this->gatheredCharge = 0;
            attack *= times;
        }

        const auto limit = static_cast<u16>(this->battleRecord->level / kLevelShare + kLevelRollBase);
        attack += static_cast<i32>(services.random.Below(limit)) + 1;
        i32 raise = 0;
        i32 cut = 0;

        if (this->HasEffectKind(static_cast<i16>(element)) == 1)
        {
            raise = kAttackBuffPercent * static_cast<i16>(attack) / BattleUnit::Percent;
        }

        if ((this->status & BattleUnit::AttackUp) != 0)
        {
            raise += static_cast<i16>(attack) * this->attackShift / BattleUnit::Percent;
        }

        if ((this->status & BattleUnit::AttackDown) != 0 &&
            (this->accessoryCommands & BattleUnit::AttackDownIgnored) == 0)
        {
            cut = static_cast<i16>(attack) * this->attackShift / BattleUnit::Percent;
        }

        attack += raise - cut;

        if (services.state.criticalAttack == 1)
        {
            target.CountEnrageEvent(1);

            if (this->partyMember == 1)
            {
                switch (this->placement.actId)
                {
                    case kFallAct:
                        target.SetDefeatPose(kFallPose);
                        break;

                    case kDrainAct:
                    {
                        // A party role as the target has no object: the original reads a null pointer here.
                        if ((this->stateFlags & kNoDrainStrike) != 0 || targetData == nullptr ||
                            (targetData->data.kind & ObjectData::Boss) != 0)
                        {
                            break;
                        }

                        i32 hitPoints = 0;
                        i32 maximum = 0;
                        target.GetHitPoints(hitPoints, maximum);

                        if (hitPoints + static_cast<u16>(defense) >= static_cast<i16>(attack))
                        {
                            attack = static_cast<i32>(defense) + hitPoints;
                        }

                        target.SetVitals(0, 0, 0);
                        target.SetDefeatPose(kDrainPose);
                        target.SetDefeatPose(kDrainPoseAfter);
                        break;
                    }

                    case kWeakAct:
                        attack = kWeakPercent * static_cast<i16>(attack) / BattleUnit::Percent;
                        target.SetDefeatPose(kWeakPose);
                        break;

                    case kStrongAct:
                        attack = kStrongPercent * static_cast<i16>(attack) / BattleUnit::Percent;
                        target.SetDefeatPose(kStrongPose);
                        break;

                    default:
                        break;
                }
            }
        }

        if (static_cast<i16>(attack) > static_cast<i32>(static_cast<u16>(defense)))
        {
            attack -= static_cast<i32>(defense);
        }
        else
        {
            attack = 1;
        }

        if ((this->accessoryCommands & kAttackFromBonus) != 0)
        {
            // 0x00498090: 40 times the attack word in 32 bits, divided, then kept to 16 bits.
            const auto share = static_cast<u16>(kEnragedSharePercent * static_cast<i16>(attack) / BattleUnit::Percent);
            attack = kEnragedPercent * static_cast<i16>(attack) / BattleUnit::Percent +
                     this->proficiency * share / BattleUnit::Percent;
        }

        if ((this->equipmentFlags & BattleUnit::BladeReturn) != 0)
        {
            attack = static_cast<i32>(crt::Ftol(static_cast<double>(static_cast<i16>(attack)) * kBladeScale));
        }

        if (elemental)
        {
            if (value != 0)
            {
                if (this->autoControl == 0 && target.MagicWarded() == 0)
                {
                    elementScale(value);
                    attack += value;
                }
            }
            else if (target.MagicWarded() == 0)
            {
                auto scaled = static_cast<i16>(attack);

                if (elementScale(scaled) == 1)
                {
                    resisted = true;
                }

                attack = scaled;
            }
        }

        if (target.HasEffectBits(BattleUnit::Frozen) == 1)
        {
            attack *= 2;
        }
    }

    if (kind == BattleUnit::StrikeBackCommand)
    {
        attack = this->meterSum;
        this->meterSum = 0;
        services.hud.AddToMeter(kMeterEmpties);
    }

    if (kind == BattleUnit::ThrowCommand)
    {
        // A signed division (idiv): a proficiency of 300 and above makes the divisor zero or negative.
        const int divisor = kChargeScaleTop - this->proficiency / kChargeScaleShare;

        if (divisor == 0)
        {
            Fault(services.errors, u8"Integer divide by zero (0x00498214)");
        }

        attack *= static_cast<int>(static_cast<u16>(this->battleRecord->strength)) / divisor;
    }

    if (kind == BattleUnit::MouseHammerCommand)
    {
        return (target.marks & BattleUnit::NoDamageMark) != 0 ? i16{0} : static_cast<i16>(attack);
    }

    const bool spell = kind == BattleUnit::SkillCommand || kind == BattleUnit::ThunderCommand ||
                       kind == BattleUnit::ItemCommand || (this->commandFlags & BattleUnit::CastsMagic) != 0;

    if (spell)
    {
        if ((this->commandFlags & BattleUnit::CastsMagic) != 0)
        {
            target.CountEnrageEvent(kSpellEnrageEvent);
        }

        attack = value;

        if (this->HasEffectKind(static_cast<i16>(element)) == 1)
        {
            attack += kAttackBuffPercent * static_cast<i16>(attack) / BattleUnit::Percent;
        }

        if ((this->commandFlags & BattleUnit::UsesObject) == 0)
        {
            int roll = 0;

            if (this->ghost == 1)
            {
                // (wisdom * 0.005f + 1.0) * attack, exact as on the x87 (0.005f is 10737418 / 2^31).
                const i64 scaled =
                    (static_cast<i64>(static_cast<u16>(this->battleRecord->wisdom)) * kWisdomFactor + kWisdomOne) *
                    static_cast<i16>(attack) / kWisdomOne;
                roll = static_cast<u16>(scaled) - attack;
            }
            else if ((this->commandFlags & BattleUnit::CastsMagic) != 0)
            {
                const auto half = static_cast<i16>(static_cast<i16>(this->weapon.data.attackBonusUp) / 2);
                roll = half + static_cast<i32>(services.random.Below(static_cast<u16>(half)));
            }
            else
            {
                const auto divisor = static_cast<u16>(services.random.Below(kSkillRollDivisors) + kSkillRollBase);
                const auto spread = static_cast<u16>(
                    (static_cast<u16>(this->battleRecord->wisdom) + this->battleRecord->level) / divisor
                );
                roll = static_cast<i32>(services.random.Below(spread)) + 1;

                if (target.MagicWarded() == 1)
                {
                    attack = static_cast<i16>(attack) / 2;
                }
            }

            if (static_cast<i16>(attack) > 0)
            {
                attack += roll;
            }
        }

        spiritDamage = static_cast<i16>(healSpirit);
        staminaDamage = static_cast<i16>(healStamina);

        if (elemental && target.MagicWarded() == 0)
        {
            auto scaled = static_cast<i16>(attack);

            if (elementScale(scaled) == 1)
            {
                resisted = true;
            }

            attack = scaled;
        }
    }

    if (static_cast<u16>(healHitPoints) != 0 || kind == BattleUnit::FocusCommand)
    {
        target.PushTarget(BattleUnit::HealTarget);
        attack = -healHitPoints;
    }

    if (kind == BattleUnit::RecoverSpiritCommand)
    {
        spiritDamage = static_cast<i16>(healSpirit);
        target.PushTarget(BattleUnit::SpiritGainTarget);

        if (static_cast<u16>(healSpirit) == 0)
        {
            attack = -1;
        }
    }

    if (kind == BattleUnit::MeditateCommand)
    {
        staminaDamage = static_cast<i16>(healStamina);
        target.PushTarget(BattleUnit::StaminaGainTarget);
    }

    if ((static_cast<u16>(healSpirit) != 0 || static_cast<u16>(healStamina) != 0) &&
        static_cast<u16>(healHitPoints) == 0)
    {
        attack = -1;
    }

    if (resisted)
    {
        target.PushTarget(BattleUnit::HealTarget);
    }

    if (target.GetGuard() == 1 && static_cast<u16>(healHitPoints) == 0 && element != 0)
    {
        // The original's attack - attack / 3 through a multiply by 0x55555555.
        const i32 hit = static_cast<i16>(attack);
        const auto third = static_cast<i32>((static_cast<i64>(hit) * kThirdMagic) >> kHighDword);
        const i32 less = third - hit;
        attack += static_cast<i32>(static_cast<u32>(less) >> kSignShift) + (less >> 1);
    }

    if (target.kind == BattleUnit::PartyRole && (targetRecord->condition & RoleRecord::Defeated) != 0)
    {
        spiritDamage = 0;
        attack = 0;
        staminaDamage = 0;

        if (static_cast<u16>(healSpirit) != 0)
        {
            target.PushTarget(BattleUnit::SpiritGainTarget);
        }

        if (static_cast<u16>(healStamina) != 0)
        {
            target.PushTarget(BattleUnit::StaminaGainTarget);
        }
    }

    return (target.marks & BattleUnit::NoDamageMark) != 0 ? i16{0} : static_cast<i16>(attack);
}

// swd3e.exe 0x00495C20: one frame of `act` (`id`) flying from (fromX, fromY) to the target's draw position (from the
// target back with `backwards`; a zero fromY keeps it level). The act is mirrored by the facing like the unit, its
// anchor measured from the picture's right edge. Each frame the flight takes flightSteps[slot] line steps, one more
// than the frame before, or with steps kSpeeding a doubling count (from 1, past 0x20 growing by 0x30). The act's sound
// plays, the picture is drawn, and 1 tells that the target's x was reached (the steps and the line are cleared).
// swd3e: the steps grow only after `delay` frames (flightDelay counting them), steps 0 also double, and a command
// with UnitCommand::ShrinksInFlight draws the act shrinking (zoomed by 0x400 less 10 a step).
int BattleUnit::FlyAct(
    BattleServices& services,
    const BattleUnit& target,
    ActState& act,
    int slot,
    i32 id,
    int fromX,
    int fromY,
    int steps,
    i16 delay,
    int backwards
)
{
    smooth::Scene scene;
    const int result =
        smooth::UnitFrame(*this).Fly(services, target, act, slot, id, fromX, fromY, steps, delay, backwards, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x0049A220: one frame of `act` drawn over its shadow, on the target (a command with AtTarget; under
// HasFixedOrigin at (0xF0, 0x12C), an enemy's at (0x1A4, 0x118)) or at the unit's place with its outline. Mirrored by
// the facing like the unit (a forced draw also adds Additive); target bit 0x1000 nudges the target once (0x28). The
// act's sound pans to the side of the screen it is on. An act following up with target bit 0x100 starts afterimages
// (stateFlags bit 18) that each frame adds one until the act waits. An invisible unit draws a fainter shadow. The act's
// overlay picture follows, cleared once the act waits. 0 when the act cannot run, 1 otherwise.
int BattleUnit::DrawAction(BattleServices& services, BattleUnit& target, ActState& act)
{
    smooth::Scene scene;
    const int result = smooth::UnitFrame(*this).Action(services, target, act, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x0049AA60: one frame of `act` placed on the target (mirrored by the facing like the unit), or with a
// shift and an anchored act at the act DrawAction placed, the act's anchor apart (shiftX only decides, shiftY adds).
// The act's sound pans to the target's side of the screen; the act's target bits start the quake and raise flag 2BC0
// of the target.
void BattleUnit::AimAction(BattleServices& services, BattleUnit& target, ActState& act, i16 shiftX, i16 shiftY)
{
    u16 targetX = 0;
    u16 targetY = 0;
    act.hold = 0;

    if (this->held == 1)
    {
        act.hold = 1;
    }

    if (services.acts.Run(act) == 0)
    {
        return;
    }

    this->picture = services.archive.GetPicture(act.frame, act.picture);

    // A missing picture is read through a null pointer in the original.
    if (this->picture == nullptr)
    {
        return;
    }

    services.painter.SetSource(this->picture->data.data());
    this->shadowMode = act.flags;
    this->aimOffsetX = static_cast<u16>(act.x);
    this->aimAnchorX = act.anchorX;

    auto mirror = [this, &act]
    {
        this->shadowMode ^= Painter::Mirror;

        if (act.x != 0)
        {
            this->aimOffsetX = static_cast<u16>(this->picture->width - static_cast<u16>(act.x));
        }

        if (act.anchorX != 0)
        {
            this->aimAnchorX = static_cast<u16>(this->picture->width - act.anchorX);
        }
    };

    if ((this->autoControl == 1 || this->guestControl == 1) && this->facing == 1)
    {
        mirror();
    }

    if (this->facing == 1 && this->autoControl == 0 && this->guestControl == 0)
    {
        mirror();
    }

    target.GetDrawPosition(targetX, targetY);
    this->aimX = static_cast<u16>(targetX - this->aimOffsetX);
    this->aimY = static_cast<u16>(targetY - static_cast<u16>(act.y));

    if ((act.anchorX != 0 || act.anchorY != 0) && (shiftX != 0 || shiftY != 0))
    {
        this->aimX = static_cast<u16>(this->actX + this->actAnchorX - this->aimAnchorX);
        this->aimY = static_cast<u16>(this->actY - act.anchorY + shiftY);
    }

    this->ClearMoveAxes(this->aimX, this->aimY);
    services.audio.PlaySound(act.view, services.config.soundVolume);
    services.audio.SetSoundPan(
        act.view,
        static_cast<i16>(targetX) >= BattleUnit::PanCentre ? BattleUnit::FadePan : -BattleUnit::FadePan
    );
    act.view = 0;

    if ((act.target & ActState::Quakes) != 0)
    {
        services.state.quaking = 1;
        services.state.quakePhase = 0;
    }

    if ((act.target & ActState::Staggers) != 0)
    {
        act.target = 0;
        target.Stagger(services.state);
    }
}

// swd3e.exe 0x0049ACC0: one frame of the recoil act `act` at the place DrawAction drew the unit's act, `y` lower (the
// act measured from its anchor, mirrored by the facing like the unit). Its sound pans to the unit's side of the
// screen. Once the act waits, it is drawn tinted by recoilTint, darkening by 2 a frame (not while held) until it
// reaches kRecoilFadeEnd: then recoilTint is cleared and 1 tells that the recoil is over.
int BattleUnit::DrawRecoil(BattleServices& services, ActState& act, i16 y)
{
    smooth::Scene scene;
    const int result = smooth::UnitFrame(*this).Recoil(services, act, y, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x0049AF40: AimAction for a facing unit only (its x always measured from the right edge), drawn at once
// with the shadow picture's palette as the draw argument; 1 once the act waits.
int BattleUnit::DrawAimed(BattleServices& services, BattleUnit& target, ActState& act, i16 shiftX, i16 shiftY)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DrawAimedAdvance(services, target, act, shiftX, shiftY, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00498DF0: one frame of the trail: every second frame the images move back one place and the current
// picture (`frame`, `picture`, `mode` at x, y) is pushed in front at level 12 (24 when additive). Each image is drawn
// at its own y and fades by fadeStep (gone at 0): additive ones tinted by their level (blue fixed at -16), the others
// translucent at their level with the trail's tint under them while above 1. The original places the image at
// 12 + 30 per place for direction 0 (the image's x cancels), at x + y - 12 - 30 per place for Left, at x for InPlace.
void BattleUnit::DrawTrail(
    BattleServices& services,
    AfterimageTrail& trail,
    u16 frame,
    u16 picture,
    u32 mode,
    i16 x,
    i16 y
)
{
    smooth::Scene scene;
    smooth::UnitFrame(*this).Trail(services, trail, frame, picture, mode, x, y, scene);
    scene.Show(services);
}

// swd3e.exe 0x00495FF0: one frame of the queued acts (`action`, when not 0, given to each first); 1 when there are none
// (queuedActions cleared). Each act, mirrored by the facing, waits on its line (from its anchor when set) for its shake
// frames, then flies it (`steps` more a frame, or doubling to 0x20 and 0x30 more after while speeding) with its trail,
// drawn until it arrives (Arrived); at the line's end its impact act (if any) plays a frame at a time until it waits,
// then the node is done and, unless it has NoHit, the hit lands on `target` once its evasion (a chance of 8 under
// status bit 7) fails or was already rolled. Done nodes are freed. A shaking node takes the arrival of the node before
// it (the original's first is uninitialised).
int BattleUnit::RunQueuedActions(BattleServices& services, BattleUnit& target, i32 action)
{
    smooth::Scene scene;
    const int result = smooth::UnitFrame(*this).Queued(services, target, action, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00496510: appends an act (`id`, `action`) flying from (fromX, fromY) to (toX, toY) with `steps` line
// steps a frame flown (1: speeding) after `shakeFrames` frames of shaking, its impact act and its QueuedAction::Flag
// bits (swd3e); counts it in queuedActions
void BattleUnit::AddQueuedAction(
    i32 id,
    i32 action,
    i16 fromX,
    i16 fromY,
    i16 toX,
    i16 toY,
    i16 steps,
    u16 shakeFrames,
    i32 impact,
    u8 flags
)
{
    std::unique_ptr<QueuedAction>* link = &this->actions;

    while (*link != nullptr)
    {
        link = &(*link)->next;
    }

    *link = std::make_unique<QueuedAction>();
    QueuedAction& node = **link;
    node.act.id = id;
    node.act.action = action;
    node.impact.id = impact;
    node.fromX = fromX;
    node.fromY = fromY;
    node.toX = toX;
    node.toY = toY;
    node.shakeFrames = shakeFrames;
    node.steps = steps;
    node.done = 0;
    node.flags = flags;
    ++this->queuedActions;
}

// swd3e.exe 0x004965D0: the last queued act leaves a trail (three images in place, tinted under them); its first call
// clears the images. The original reads the list head as a node when nothing is queued.
void BattleUnit::TrailLastQueuedAction(i32 tintRed, i32 tintGreen, i32 tintBlue)
{
    QueuedAction* last = this->actions.get();

    if (last == nullptr)
    {
        return;
    }

    while (last->next != nullptr)
    {
        last = last->next.get();
    }

    last->trailed = 1;
    AfterimageTrail& trail = last->trail;

    if (trail.started != 0)
    {
        return;
    }

    trail.started = 1;

    for (AfterimageTrail::Image& image : trail.images)
    {
        image.picture = AfterimageTrail::NoPicture;
    }

    trail.tintRed = tintRed;
    trail.tintGreen = tintGreen;
    trail.tintBlue = tintBlue;
    trail.direction = AfterimageTrail::InPlace;
    trail.count = kQueuedTrailImages;
}

// swd3e.exe 0x0049B3B0: DrawAction at (x, y) without the outline, the shake and the overlay: `act` over its shadow,
// mirrored like the unit (a forced draw adds Additive), the sound panned to its side. An invisible unit smears the
// destination with the act's own flags; a blending act (both bits of ActState::Signal) takes the main act's level.
void BattleUnit::DrawActionAt(BattleServices& services, i16 x, i16 y, ActState& act)
{
    smooth::Scene scene;
    smooth::UnitFrame(*this).DrawActionAtAdvance(services, x, y, act, scene);
    scene.Show(services);
}

// swd3e.exe 0x00499760: one frame of the unit walking back from the target to its place (the attack act, or `id` /
// `action` when given; the stand pose in the recoil act gives its x); 1 when there is no walk (a party role without
// kWalksHome or StepsIn / WaitsToWalk, an enemy without WalksHome, a forced unit, one standing aside under Confused
// or under Regressed) or it arrived (the unit back at its saved place, the acts and the line cleared, kWalksHome
// cleared). Once the act follows up the walk takes 0x1C (a ghost 0x18) line steps a frame more each frame, from the
// target (or the fixed origin) to the saved place (a ghost's own place), the unit's place following it (not a
// ghost's). Drawn over its shadow (an invisible unit smears) with the act's overlay. The rebuild's continuous motion
// splits it into HomeAdvance and the draw (DrawWalk).
int BattleUnit::ReturnHome(BattleServices& services, const BattleUnit& target, i32 id, i32 action)
{
    smooth::Scene scene;
    const int result = smooth::UnitFrame(*this).Home(services, target, id, action, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00488CA0: an enemy's command taken from its object (skill skillA for choice 1, skillB for another): the
// command script and its value; a CastsSkill command gives its cast act, sets PaysCost and command 2 (0);
// another sets attackPose to the choice and command 1 (1).
int BattleUnit::LoadEnemyCommand(Database& database, int choice, u32& act)
{
    this->command = UnitCommand{};
    this->commandAttack = 0;
    const ObjectData& data = this->data->data;
    this->LoadCommand(database, choice == 1 ? data.skillA : data.skillB);
    this->commandAttack = static_cast<u16>(this->command.value);

    if ((this->command.flags & UnitCommand::CastsSkill) != 0)
    {
        act = this->command.castAct;
        this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);
        this->SetCommand(BattleUnit::SkillCommand);
        return 0;
    }

    this->attackPose = static_cast<u16>(choice);
    this->SetCommand(BattleUnit::AttackCommand);
    return 1;
}

// swd3e.exe 0x00495A00: one frame of the unit fading out to invisible (mode 0) or back in (mode 1) at its place, over
// the shadow picture's shadow, glowLevel counting up to kInvisibleFadeFrames; 0 when done: mode 0 makes the unit
// Invisible, both clear InvisibleMark and FadingInMark (mode 1 also glowLevel)
int BattleUnit::FadeInvisible(BattleServices& services, int mode)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).FadeInvisibleAdvance(services, mode, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x0049A0E0: the proficiency counters of the worn accessories of `kind` (their actionKind; the counter is
// their act word) stepped by `amount` up to their counterMax in `list`, a missing one appended (a counterMax of 0 makes
// it full and done at once); 1 when either accessory counts. The search goes on from where the first accessory's ended
// (the original keeps its node), so the second may be appended again.
int BattleUnit::StepAccessoryCounters(CounterList& list, u16 kind, u16 amount)
{
    int counts = 0;
    CounterNode* at = list.id != 0 ? list.next.get() : &list;

    for (const ObjectRecord& accessory : this->accessories)
    {
        const ObjectData& data = accessory.data;
        const auto id = static_cast<i16>(data.act);

        if (id == 0 || static_cast<i32>(static_cast<i16>(data.actionKind)) != static_cast<i32>(kind))
        {
            continue;
        }

        counts = 1;

        while (at->id != id && at->next != nullptr)
        {
            at = at->next.get();
        }

        if (at->id == id)
        {
            if (at->done != 0)
            {
                continue;
            }

            at->value = static_cast<u16>(at->value + amount);

            if (at->value >= data.counterMax)
            {
                at->value = data.counterMax;
            }

            // A counterMax of 0 leaves the value 0: 0/0 is a NaN, and _ftol and Ftol both give 0x80000000 (percent 0).
            at->percent = static_cast<u16>(crt::Ftol(
                static_cast<double>(at->value) / static_cast<double>(data.counterMax) * BattleUnit::CounterPercent
            ));
            continue;
        }

        at->next = std::make_unique<CounterNode>();
        at = at->next.get();
        at->id = id;
        at->value = amount;
        at->percent = static_cast<u16>(
            crt::Ftol(static_cast<double>(amount) / static_cast<double>(data.counterMax) * BattleUnit::CounterPercent)
        );

        if (data.counterMax == 0)
        {
            at->value = 0;
            at->percent = kCounterFull;
            at->done = 1;
        }

        ++list.id;
    }

    return counts;
}

// swd3e.exe 0x0047E720: one tick of the action gauge: nothing while held, stopped (GaugeStopped), defeated, with
// standingAside, full (gaugeFilled), kept by its master (GhostGuards) or staggering. Below gaugeFull it fills by a
// quarter of the agility with speedShift added under SpeedUp and taken under SpeedDown (a quarter more and 1 with
// `boost`), less by half the proficiency percent of it and 4 while Invisible (0). Full, the talisman ghost obeys on a
// roll of 1..100 up to its trust and takes its order (else it stands weak and its gauge falls back a third, 0); it is
// then marked full, the main act's effect cleared, the cast act marked waiting and the facing of a unit with
// facingTurnsBack turned back (1); a ghost that rests starts over (0).
int BattleUnit::StepGauge(BattleServices& services, int boost)
{
    if ((this->marks & BattleUnit::Held) != 0 || (this->marks & BattleUnit::GaugeStopped) != 0 || this->defeated == 1 ||
        this->standingAside == 1 || this->gaugeFilled == 1 || (this->ghostFlags & BattleUnit::GhostGuards) != 0 ||
        (this->stateFlags & BattleUnit::StaggeringFlag) != 0)
    {
        return 0;
    }

    const u16 gauge = this->gauge;
    const i32 full = services.state.gaugeFull;

    if (static_cast<i32>(gauge) < full)
    {
        const u32 status = this->status;
        const int up = (status & BattleUnit::SpeedUp) != 0 ? this->speedShift : 0;
        const int down = (status & BattleUnit::SpeedDown) != 0 ? this->speedShift : 0;
        int speed = (up + static_cast<u16>(this->battleRecord->agility) - down) / kAgilityShare;

        if (boost == 1)
        {
            speed += speed / kBoostShare + 1;
        }

        int cut = 0;

        if ((status & BattleUnit::Invisible) != 0)
        {
            cut = speed * this->proficiency / BattleUnit::Percent / 2 + kInvisibleSlowdown;
        }

        this->gaugeFilled = 0;
        this->gauge = static_cast<u16>(speed + gauge - cut);
        return 0;
    }

    if (this->Ghost() == 1)
    {
        if (static_cast<i16>(services.random.Below(BattleUnit::ObeyRoll) + 1) > this->ghostRecord->trust)
        {
            this->ghostFlags = static_cast<u16>(this->ghostFlags | BattleUnit::WeakStand);
            this->gauge = static_cast<u16>(this->gauge + full / -kDisobeyShare);
            return 0;
        }

        // Only a party role is set up as the ghost (SetupGhost).
        static_cast<BattleRole&>(*this).TakeGhostOrder(services, *services.database);
        this->ghostFlags = static_cast<u16>(this->ghostFlags & ~BattleUnit::WeakStand);
    }

    this->gaugeFilled = 1;
    this->unk302C = 0;

    if (this->facingTurnsBack == 1)
    {
        this->facingTurnsBack = 0;

        if (this->guestControl == 0)
        {
            this->facing = 0;
        }
    }

    this->mainAct.effectA = 0;
    this->mainAct.effectQ = 0;
    this->castAct.waiting = 1;

    if ((this->ghostFlags & BattleUnit::GhostRests) == 0)
    {
        return 1;
    }

    this->gaugeFilled = 0;
    this->gauge = 0;
    this->ghostFlags = static_cast<u16>(this->ghostFlags & ~BattleUnit::GhostRests);
    return 0;
}

// swd3e.exe 0x004956B0: one frame of the unit's main act and overlay fading out (tinted by glowLevel, falling by 2 a
// frame while not held); 1 once at kFadedOut (the recoil act cleared)
int BattleUnit::FadeMainOut(BattleServices& services)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).FadeMainOutAdvance(services, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00495870: one frame of the unit's main act and overlay brightening (tinted by brightLevel, rising by 1
// a frame while not held); 1 once at 0 (MainFadeInMark cleared, brightLevel 1)
int BattleUnit::FadeMainIn(BattleServices& services)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).FadeMainInAdvance(services, scene);
    scene.Show(services);
    return result;
}

// The draw of FadeMainOut and FadeMainIn (inline in both): the main act's picture and its overlay additively at the
// unit's place, tinted by `tint`.
void BattleUnit::DrawMainFaded(BattleServices& services, int tint)
{
    smooth::Scene scene;
    smooth::UnitFrame(*this).DrawMainFadedAdvance(services, tint, scene);
    scene.Show(services);
}

// swd3e.exe 0x00497790: the unit's defence: a party role's from its battle record, with defenseShift percent of it
// added (DefenseUp) and taken (DefenseDown, in 16 bits) and 70 percent added with Barrier; a positive gatheredCharge
// then scales it (from its 16 bits) by gatheredCharge tenths, and one negative in 16 bits is 0. An enemy's from its
// object, with the same shifts.
int BattleUnit::Defense() const
{
    const u32 status = this->status;
    const int base = this->kind == 1 ? this->battleRecord->defenseBonus : this->data->data.defense;
    int up = 0;
    int down = 0;

    if ((status & BattleUnit::DefenseUp) != 0)
    {
        up = base * this->defenseShift / BattleUnit::Percent;
    }

    if ((status & BattleUnit::DefenseDown) != 0)
    {
        down = base * this->defenseShift / BattleUnit::Percent;
    }

    if (this->kind != 1)
    {
        return base - down + up;
    }

    int barrier = 0;

    if ((status & BattleUnit::Barrier) != 0)
    {
        barrier = kBarrierPercent * base / BattleUnit::Percent;
    }

    int defense = static_cast<u16>(base - down) + barrier + up;

    if (this->gatheredCharge > 0)
    {
        defense = static_cast<i16>(defense) * this->gatheredCharge * kGatherDefenseTenths / BattleUnit::Percent;
    }

    return (defense & kSignBit16) != 0 ? 0 : defense;
}

// swd3e.exe 0x0048CA10: one frame of the unit's defeat while `dying` (none for the talisman ghost); 1 once it is over
// (the cast act cleared, the turn reset, the unit defeated). A party role or a unit with standingAside (not forced)
// ends at once: a role is marked Defeated in its record, flags 2BC0 and gatheredCharge are cleared and its effects
// expire. Others play the defeat pose (the fixed pose, or kParticlePose for an Boss object; pose 0 ends at once) on the
// picture of the cast act's action kDefeatAction (0x28 under flag 2BC0 bit 16), glowLevel counting the frames.
int BattleUnit::DefeatFrame(BattleServices& services)
{
    if (this->dying == 0 || this->ghost == 1)
    {
        return 0;
    }

    this->inAction = 1;
    this->defeated = 1;
    ActState& act = this->castAct;
    act.id = this->actId;
    act.action = kDefeatAction;

    if ((this->stateFlags & kFlag2BC0Bit16) != 0)
    {
        act.action = kStrongDefeatAction;
    }

    if ((this->kind == 1 || this->standingAside == 1) && this->autoControl == 0 && this->guestControl == 0)
    {
        this->glowLevel = kDefeatedAtOnce;
        this->defeatPose = 0;

        if (this->kind == 1)
        {
            this->roleRecord->condition = static_cast<u16>(this->roleRecord->condition | RoleRecord::Defeated);
        }

        this->mainAct.effectA = 0;
        this->mainAct.effectQ = 0;
        this->glowLevel = 0;
        this->gauge = 0;
        act = ActState{};
        this->ResetTurn(services);
        this->inAction = 0;
        this->dying = 0;
        this->defeated = 1;
        this->stateFlags = 0;
        this->gatheredCharge = 0;
        this->ExpireEffects(services, 1);
        return 1;
    }

    if (services.acts.Run(act) == 0)
    {
        return 1;
    }

    this->shadowPicture = services.archive.GetPicture(act.frame, 0);
    int offsetX = act.x;

    if (this->facingTurnsBack == 1)
    {
        this->facing = 0;
    }

    // A missing picture is read through a null pointer in the original.
    if (this->shadowPicture == nullptr)
    {
        return 1;
    }

    const Picture& picture = *this->shadowPicture;

    if (this->facing == 1 && act.x != 0)
    {
        offsetX = picture.width - act.x;
    }

    this->drawFlags &= Painter::RleSource | Painter::Mirror | Painter::Flip;

    if ((this->data->data.kind & ObjectData::Boss) != 0)
    {
        this->defeatPose = kParticlePose;
    }

    if (this->fixedPose != 0)
    {
        this->defeatPose = this->fixedPose;
    }

    const int x = this->placement.x - offsetX;
    const int y = this->placement.y - act.y;

    switch (this->defeatPose)
    {
        case 0:
            this->glowLevel = 0;
            return this->EndDefeat(services);

        case kRisingPose:
            return this->DefeatRising(services, picture, x, y);

        case BattleUnit::BurstPose:
        case kSweepPose:
            return this->DefeatBurst(services, picture, x, y);

        case kSplitRowsPose:
            return this->DefeatSplitRows(services, picture, x, y);

        case kSplitColumnsPose:
            return this->DefeatSplitColumns(services, picture, x, y);

        case kFillPose:
        case BattleUnit::BlueFillPose:
            return this->DefeatFill(services, picture, x, y);

        case kFadePose:
            return this->DefeatFadeOut(services, picture);

        case kQuartersPose:
            return this->DefeatQuarters(services, picture, x, y);

        case kWavePose:
            return this->DefeatWave(services, picture);

        case kSinkPose:
            return this->DefeatSink(services, picture);

        case kZoomPose:
            return this->DefeatZoom(services, picture);

        case kStripsPose:
            return this->DefeatStrips(services, picture, x, y);

        case kHalvesPose:
            return this->DefeatHalves(services, picture, x, y);

        case kSlidePose:
            return this->DefeatSlide(services, picture);

        case kFlightPose:
            return this->DefeatFlight(services, picture);

        case kHopPose:
            return this->DefeatHop(services, picture, x, y);

        case kProjectedPose:
            return this->DefeatProjected(services, picture);

        case kParticlePose:
            return this->DefeatParticles(services, picture, x, y);

        case kBossPose:
            return this->DefeatBoss(services, picture);

        default:
            return 0;
    }
}

// The end of a defeat pose (inline in DefeatFrame): the gauge and the cast act cleared, the turn reset, the unit
// defeated.
int BattleUnit::EndDefeat(BattleServices& services)
{
    this->gauge = 0;
    this->castAct = ActState{};
    this->ResetTurn(services);
    this->inAction = 0;
    this->defeated = 1;
    this->dying = 0;
    return 1;
}

// The end of a particle pose: the decoded pixels freed and the effect cleared as well.
int BattleUnit::EndParticleDefeat(BattleServices& services)
{
    this->glowLevel = 0;
    this->absorbPixels.clear();
    this->absorb = ParticleEffect{};
    return this->EndDefeat(services);
}

// The defeat sound at the first frame of a pose, then the picture as the source.
void BattleUnit::StartDefeatDraw(BattleServices& services, const Picture& picture)
{
    if (this->glowLevel == 0)
    {
        services.audio.PlaySound(BattleUnit::DefeatSound, services.config.soundVolume);
    }

    services.painter.SetSource(picture.data.data());
}

// One of the split halves of a defeat pose drawn additively within (left, top, right, bottom), tinted by -glowLevel.
void BattleUnit::DrawDefeatPiece(
    BattleServices& services,
    const Picture& picture,
    int left,
    int top,
    int right,
    int bottom,
    int x,
    int y,
    int height
)
{
    smooth::Scene scene;
    smooth::UnitFrame(*this).DrawDefeatPieceAdvance(services, picture, left, top, right, bottom, x, y, height, scene);
    scene.Show(services);
}

// Pose 1: the picture rises by glowLevel (0x1F more a frame up to 0x1E0), glowing, scaled up by glowLevel rows.
int BattleUnit::DefeatRising(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatRisingAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Poses 2 and 8: the picture breaks into particles, into its middle (2, with the cast act's sound) or off the side
// the unit faces (8); 1 once they are gone.
int BattleUnit::DefeatBurst(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatBurstAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// The explosion of a particle pose; glowLevel kParticlesDone once it is over.
int BattleUnit::RunDefeatParticles(BattleServices& services)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).RunDefeatParticlesAdvance(services, scene);
    scene.Show(services);
    return result;
}

// The picture decoded into absorbPixels for a particle pose; a failed decode is reported (圖形還原失敗, role.cpp
// `line`).
void BattleUnit::DecodeForParticles(BattleServices& services, const Picture& picture, u32 line)
{
    this->absorbPixels.clear();
    const std::optional<RawPicture> raw = RleCodec(services.painter).Decode(picture.data);

    if (raw.has_value())
    {
        this->absorbPixels.resize(raw->pixels.size() / sizeof(u16));
        std::memcpy(this->absorbPixels.data(), raw->pixels.data(), this->absorbPixels.size() * sizeof(u16));
    }
    else
    {
        MaintenanceAssert(services.errors, kDecodeFailed, 0, kRoleFile, line);
    }

    this->absorb.pixels = this->absorbPixels;
}

// Pose 3: the left half rises and the right half sinks by 2 a frame, darkening, up to 0x20.
int BattleUnit::DefeatSplitRows(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatSplitRowsAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 4: the top half slides left and the bottom half right by 2 a frame, darkening, up to 0x20.
int BattleUnit::DefeatSplitColumns(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatSplitColumnsAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Poses 5 and 10: a tint fills the picture from the top (5: dark, 0xE rows a frame; 10: blue, 4 rows a frame); once
// full the unit goes on with pose 2.
int BattleUnit::DefeatFill(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatFillAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 6: the picture darkens by one tint step a frame at the unit's place down to -0x20.
int BattleUnit::DefeatFadeOut(BattleServices& services, const Picture& picture)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatFadeOutAdvance(services, picture, scene);
    scene.Show(services);
    return result;
}

// Pose 7: the four quarters fly apart diagonally by 1 a frame, darkening, up to 0x20 (the top left one drawn half
// high, the bottom right one 0x10 lower: as in the original).
int BattleUnit::DefeatQuarters(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatQuartersAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 9: the picture waves away (wave row glowLevel / 3 + 1), more transparent each frame, up to 0x2D frames.
int BattleUnit::DefeatWave(BattleServices& services, const Picture& picture)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatWaveAdvance(services, picture, scene);
    scene.Show(services);
    return result;
}

// Pose 11: the picture sinks by 10 a frame, darkening, under its fading translucent copy, down to -0x20.
int BattleUnit::DefeatSink(BattleServices& services, const Picture& picture)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatSinkAdvance(services, picture, scene);
    scene.Show(services);
    return result;
}

// Pose 13: four strips of a quarter of the height slide apart, alternately left and right, by 2 a frame, darkening.
int BattleUnit::DefeatStrips(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatStripsAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 14: the halves slide apart like pose 4, fast (4 a frame) to 8, then waiting 8 frames, then 1 a frame to 0x20.
int BattleUnit::DefeatHalves(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatHalvesAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 15: the picture slides right by 2 a frame, darkening, beside its fading translucent copy, down to -0x20.
int BattleUnit::DefeatSlide(BattleServices& services, const Picture& picture)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatSlideAdvance(services, picture, scene);
    scene.Show(services);
    return result;
}

// Pose 50: the picture hops (BattleUnit::HopHeights) upside down, more transparent each frame, for 15 frames; the
// cast act's sound plays first (the stand act's sound set to BattleUnit::DefeatSound).
int BattleUnit::DefeatHop(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatHopAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 51: the picture projected (DrawScaled) at the unit's place, growing by 4 in both scales and turned, every
// other frame number up to 100; the cast act's sound plays first.
int BattleUnit::DefeatProjected(BattleServices& services, const Picture& picture)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatProjectedAdvance(services, picture, scene);
    scene.Show(services);
    return result;
}

// Pose 100: the unit wobbles (recoilTint, flickering up by 4 and down by 1, BattleUnit::WobbleSound at its top) six
// times, then shakes while it breaks into particles that fly off a strip across the field.
int BattleUnit::DefeatParticles(BattleServices& services, const Picture& picture, int x, int y)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DefeatParticlesAdvance(services, picture, x, y, scene);
    scene.Show(services);
    return result;
}

// Pose 0xC: the picture zooms out wide and flat about the main act's place over 16 frames (mirrored with the unit; an
// unmirrored one is drawn without its flags).
int BattleUnit::DefeatZoom(BattleServices& services, const Picture& picture)
{
    if (this->glowLevel >= kZoomFrames)
    {
        this->glowLevel = 0;
        this->slotTint = 0;
        return this->EndDefeat(services);
    }

    smooth::Scene scene;
    const smooth::Scene::Owner owner(scene, this);
    this->StartDefeatDraw(services, picture);
    smooth::ScenePainter painter(services, scene);
    painter.SetSource(picture.data.data());
    painter.SetZoom(
        this->mainAct.x,
        this->mainAct.y,
        kZoomWiden * this->glowLevel + BattleUnit::ZoomUnit,
        (kZoomFrames - this->glowLevel) << kZoomFlatten
    );
    const u32 mode = (this->drawFlags & Painter::Mirror) != 0 ? this->drawFlags | Painter::ZoomCopy : Painter::ZoomCopy;
    painter.DrawPicture(
        this->placement.x - static_cast<i16>(this->originX),
        this->placement.y - this->mainAct.y,
        picture.width,
        picture.height,
        mode
    );
    ++this->glowLevel;
    scene.Show(services);
    return 0;
}

// Pose 0x10: the picture flies off along a line from its place to (0x15E, 0x64), shrinking and sheared, two steps of
// the line a frame (the line walked again from its start each frame); over once it reaches the line's end x.
int BattleUnit::DefeatFlight(BattleServices& services, const Picture& picture)
{
    LineWalker& line = this->flight;
    line = LineWalker{};
    line.fromX = this->placement.x - static_cast<i16>(this->originX);
    line.fromY = this->placement.y - this->mainAct.y;
    line.toX = kFlightEndX;
    line.toY = kFlightEndY;

    for (int step = 0; step < this->glowLevel; ++step)
    {
        LineStep(line);
    }

    smooth::Scene scene;
    const smooth::Scene::Owner owner(scene, this);
    this->StartDefeatDraw(services, picture);
    smooth::ScenePainter painter(services, scene);
    painter.SetSource(picture.data.data());
    const int zoom = 2 * (kFlightZoom - line.x);
    painter.SetZoomSheared(static_cast<i16>(this->originX), this->mainAct.y, zoom, zoom, kFlightZoom);
    const u32 mode = (this->drawFlags & Painter::Mirror) != 0 ? this->drawFlags | Painter::ZoomCopy : Painter::ZoomCopy;
    painter.DrawPicture(line.x + line.fromX, line.fromY + line.y, picture.width, picture.height, mode);
    scene.Show(services);
    this->glowLevel = static_cast<i16>(this->glowLevel + kFlightStep);
    this->slotTint = static_cast<i16>(this->slotTint + kFlightStep);

    if (line.x + line.fromX < line.toX)
    {
        return 0;
    }

    this->glowLevel = 0;
    this->slotTint = 0;
    return this->EndDefeat(services);
}

// Pose 0x65 (swd3e): a boss. It first wobbles brighter and dimmer like kParticlePose (sound 0x31 when done), then
// sinks into the ground, shaking, under act 0x1CB6 (sound 0x229 every 30 frames, a field flash with sound 0x233 every
// 35 and 45), while the battle music fades down a step a frame to 2; once sunk the music returns to its volume. An
// Boss object sets battleBusy meanwhile.
int BattleUnit::DefeatBoss(BattleServices& services, const Picture& picture)
{
    BattleState& battle = services.state;

    if (this->glowLevel == kDefeatedAtOnce)
    {
        battle.battleBusy = 0;
        battle.musicLevel = services.config.musicVolume;
        services.audio.Queue().SetVolume(MusicQueue::MaxVolume * services.config.musicVolume / Config::MaxVolume);
        this->glowLevel = 0;
        this->gauge = 0;
        this->castAct = ActState{};
        this->attackAct = ActState{};
        this->absorb = ParticleEffect{};
        this->ResetTurn(services);
        this->inAction = 0;
        this->defeated = 1;
        this->dying = 0;
        return 1;
    }

    if ((this->data->data.kind & ObjectData::Boss) != 0)
    {
        battle.battleBusy = 1;
    }

    if (this->glowLevel == 0)
    {
        if (this->throwSteps >= BattleUnit::Wobbles)
        {
            services.audio.PlaySound(BattleUnit::DefeatSound, services.config.soundVolume);
            this->recoilTint = 0;
            this->glowLevel = 1;
            this->throwSteps = 0;
            return 0;
        }

        smooth::Scene scene;
        const smooth::Scene::Owner owner(scene, this);
        this->DrawWobble(services, picture, scene);
        scene.Show(services);
        return 0;
    }

    const i32 level = battle.musicLevel;

    if (level > kBossMusicFloor)
    {
        --battle.musicLevel;
        services.audio.Queue().SetVolume(MusicQueue::MaxVolume * (level - 1) / Config::MaxVolume);
    }

    ++this->glowLevel;
    smooth::Scene scene;
    const smooth::Scene::Owner owner(scene, this);
    smooth::ScenePainter painter(services, scene);
    const int left = this->placement.x - static_cast<i16>(this->originX);
    painter.SetClipClamped(left, this->placement.y - this->mainAct.y, left + picture.width, this->placement.y);
    painter.SetSource(picture.data.data());
    painter.DrawPicture(
        left + this->glowLevel % kBossShake,
        this->glowLevel + this->placement.y - this->mainAct.y,
        picture.width,
        picture.height,
        this->drawFlags
    );

    if (this->glowLevel >= picture.height)
    {
        this->glowLevel = kDefeatedAtOnce;
    }

    painter.SetClipClamped(0, 0, Display::Width, Display::Height);
    ActState& act = this->attackAct;
    act.action = 0;
    act.id = kBossDefeatAct;

    if (services.acts.Run(act) == 0)
    {
        scene.Show(services);
        return 1;
    }

    this->shadowPicture = services.archive.GetPicture(act.frame, act.picture);

    // A missing picture is read through a null pointer in the original.
    if (this->shadowPicture != nullptr)
    {
        const Picture& effect = *this->shadowPicture;
        painter.SetSource(effect.data.data());
        painter
            .DrawPicture(this->placement.x - act.x, this->placement.y - act.y, effect.width, effect.height, act.flags);
    }

    scene.Show(services);

    if (this->glowLevel % kBossRumbleFrames == 1)
    {
        services.audio.PlaySound(kBossRumbleSound, services.config.soundVolume);
    }

    if (this->glowLevel % kBossFlashFrames == 0)
    {
        battle.fadingField = 1;
        battle.StartFieldFade(0, 0, 0, kBossFlashRed, kBossFlashGreen, kBossFlashBlue, kBossFlashLong);
        services.audio.PlaySound(kBossFlashSound, services.config.soundVolume);
    }

    if (this->glowLevel % kBossSecondFlashFrames == 0)
    {
        battle.fadingField = 1;
        battle.StartFieldFade(0, 0, 0, kBossFlashRed, kBossFlashGreen, kBossFlashBlue, kBossFlashShort);
        services.audio.PlaySound(kBossFlashSound, services.config.soundVolume);
    }

    return 0;
}

// The wobble before kParticlePose and kBossPose (inline in DefeatFrame): the picture drawn additively at its tint
// (recoilTint, sound 0xEB at its top), the tint rising by 4 on even wobbles and falling by 1 on odd ones; a wobble
// ends at the top or the bottom.
void BattleUnit::DrawWobble(BattleServices& services, const Picture& picture, smooth::Scene& scene)
{
    if (this->recoilTint == BattleUnit::WobbleTop)
    {
        services.audio.PlaySound(BattleUnit::WobbleSound, services.config.soundVolume);
    }

    smooth::ScenePainter painter(services, scene);
    painter.SetSource(picture.data.data());
    DrawOptions& options = painter.Options();
    options.tintRed = this->recoilTint;
    options.tintGreen = this->recoilTint;
    options.tintBlue = this->recoilTint;
    painter.DrawPicture(
        this->placement.x - static_cast<i16>(this->originX),
        this->placement.y - this->mainAct.y,
        picture.width,
        picture.height,
        this->drawFlags | Painter::Additive
    );
    const i32 wobble = this->throwSteps;

    if (wobble % 2 != 0)
    {
        --this->recoilTint;
    }
    else
    {
        this->recoilTint = static_cast<i16>(this->recoilTint + BattleUnit::WobbleRise);
    }

    if (this->recoilTint >= BattleUnit::WobbleTop || this->recoilTint <= BattleUnit::WobbleBottom)
    {
        this->throwSteps = wobble + 1;
    }
}

// swd3e.exe 0x00499060: one frame of the unit walking from its saved place (a ghost: its place) to the target (or the
// fixed origin), the attack act's walk action (0x39 under stateFlags bit 25), the stand pose in the recoil act giving
// its x: 0x18 (a ghost 0x10) line steps a frame more each frame; with WaitsToWalk none until the act follows up, then a
// sixteenth of the distance a frame more; the unit's place follows the walk (not a ghost's). Under Regressed, or a
// forced fading command (FadesIn), command B is taken at once (1); an invisible unit first fades out (1); stateFlags
// bit 31 stops it (0). At the target the acts and the line are cleared and command A becomes command B (1), a unit of
// act 1 setting stateFlags bit 25 instead, which then shows the act at the target until it ends. Drawn over its shadow
// (an invisible unit smears). The rebuild's continuous motion splits it into WalkAdvance and the draw (DrawWalk).
int BattleUnit::WalkToTarget(BattleServices& services, const BattleUnit& target)
{
    smooth::Scene scene;
    const int result = smooth::UnitFrame(*this).Walk(services, target, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x0049A000: whether the accessory command of `kind` can be taken: not when it costs more stamina than the
// role has; Invisibility not while Invisible, BreakJade not with its bit, Shield not under a Barrier, SpiritFan only
// with the equipment; Control sets its accessoryCommands bit.
int BattleUnit::CanUseAccessory(u16 kind)
{
    if (static_cast<i32>(this->AccessoryValue(kind)) > this->roleRecord->stamina)
    {
        return 0;
    }

    switch (kind)
    {
        case kAccessory19:
            this->accessoryCommands |= kAccessory19Bit;
            return 1;

        case kAccessory1C:
            return (this->status & BattleUnit::Invisible) != 0 ? 0 : 1;

        case kAccessory1D:
            return (this->accessoryCommands & kAccessory1DBit) != 0 ? 0 : 1;

        case kAccessory20:
            return (this->status & BattleUnit::Barrier) != 0 ? 0 : 1;

        case kSpiritFanKind:
            return (this->equipmentFlags & BattleUnit::SpiritFan) != 0 ? 1 : 0;

        default:
            return 1;
    }
}

// swd3e.exe 0x0049B1B0: drain effect `slot` started: the source unit's idle picture breaks into particles flying into
// this unit (a point 0x32 left of and 0x28 below its act's anchor), bursting in half the picture's height
void BattleUnit::StartDrainEffect(BattleServices& services, int slot, BattleUnit& source)
{
    u16 sourceX = 0;
    u16 sourceY = 0;
    this->absorbSource = source.StepIdleAction(services);
    source.GetOrigin(sourceX, sourceY);
    ParticleEffect& effect = this->drains[static_cast<std::size_t>(slot)];
    std::vector<u16>& pixels = this->drainPixels[static_cast<std::size_t>(slot)];
    effect = ParticleEffect{};
    pixels.clear();

    // A source without its picture is read through a null pointer in the original.
    if (this->absorbSource == nullptr)
    {
        return;
    }

    const std::optional<RawPicture> raw = RleCodec(services.painter).Decode(this->absorbSource->data);

    if (raw.has_value())
    {
        pixels.resize(raw->pixels.size() / sizeof(u16));
        std::memcpy(pixels.data(), raw->pixels.data(), pixels.size() * sizeof(u16));
    }

    effect.pixels = pixels;
    effect.width = this->absorbSource->width;
    effect.height = this->absorbSource->height;
    effect.x = static_cast<i16>(sourceX) - 1;
    effect.y = static_cast<i16>(sourceY);
    effect.targetLeft =
        static_cast<i16>(this->actAnchorX) - static_cast<i16>(this->originX) + this->placement.x - kDrainLeft;
    effect.targetTop = this->placement.y - this->mainAct.y + kDrainDown;
    effect.targetWidth = 1;
    effect.targetHeight = 1;
    effect.speed = kDrainSpeed;
    effect.lifeBase = kDrainLife;
    effect.bursts = static_cast<u16>(this->absorbSource->height >> 1);
    effect.divisor = kDrainDivisor;
    effect.tintRed = BattleUnit::DrainTint;
    effect.tintGreen = BattleUnit::DrainTint;
    effect.tintBlue = BattleUnit::DrainTint;
    effect.flags = BattleUnit::StripFlags;

    if (source.Mirrored() == 1)
    {
        effect.flags = static_cast<u16>(effect.flags | ParticleEffect::Mirrored);
    }

    this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::AbsorbPose);
    services.state.projector.SetScreen(Display::Width, Display::Height);
}

// swd3e.exe 0x0049B330: one frame of drain effect `slot` (absorbing set); 1 once it is gone (its pixels freed and the
// effect cleared)
int BattleUnit::DrainEffectFrame(BattleServices& services, int slot)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).DrainEffectFrameAdvance(services, slot, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00488D80: whether the enemy flees from a party of `level` (1), only shows its name (0) or stays (-1):
// never with NoFlee or when its object's catchChance is 0 (a 0..11 roll drawn and not used first). With Confused
// a coin decides between staying and a 3 in 10 flight, its name shown otherwise; with stateFlags bit 14 it flees in 8
// of 10 (the bit cleared). More than 10 levels above it 80 in 100, 6..10 above 50 in 100, exactly 5 above catchChance
// in 10 (its name shown instead with Confused); a failed roll there checks enrage cause 0x13 and shows its name with
// Confused.
int BattleUnit::CatchRoll(BattleServices& services, u8 level)
{
    auto showName = [this, &services]
    {
        this->text = {};
        const std::string name = ObjectName(*this->data);
        std::copy_n(name.begin(), std::min(name.size(), this->text.size() - 1), this->text.begin());
        services.messages.Add(
            kFleeNameX,
            kFleeNameY,
            kFleeNameFrames,
            std::span<const char>(this->text.data(), std::strlen(this->text.data())),
            BattleMessage::BlackBar | BattleMessage::Centered
        );
        return 0;
    };

    if ((this->marks & BattleUnit::NoFlee) != 0)
    {
        return kStays;
    }

    services.random.Below(kUnusedCatchRoll);
    const ObjectData& data = this->data->data;

    if (data.catchChance == 0)
    {
        return kStays;
    }

    if (this->Confused() == 1)
    {
        if (static_cast<u16>(services.random.Below(kCoin)) == 0)
        {
            return kStays;
        }

        if (static_cast<u16>(services.random.Below(kCatchRoll)) < kMarkedFlight)
        {
            return 1;
        }

        return showName();
    }

    if ((this->stateFlags & kFleeFlag) != 0)
    {
        if (static_cast<u16>(services.random.Below(kCatchRoll)) < kFleeFlagFlight)
        {
            this->stateFlags &= ~kFleeFlag;
            return 1;
        }

        return kStays;
    }

    const int above = level - data.level;

    auto failed = [this, &services, &showName]
    {
        this->EnrageCheck(services, kFleeEnrageCause, 0);
        return this->Confused() == 1 ? showName() : kStays;
    };

    if (above > kFarAbove)
    {
        return static_cast<u16>(services.random.Below(kPercentRoll)) < kFarFlight ? 1 : failed();
    }

    if (above > kNearAbove)
    {
        return static_cast<u16>(services.random.Below(kPercentRoll)) < kNearFlight ? 1 : failed();
    }

    if (above < kNearAbove)
    {
        return kStays;
    }

    if (data.catchChance != 0)
    {
        const auto roll = static_cast<u16>(services.random.Below(kCatchRoll));

        if (this->Confused() == 1)
        {
            return showName();
        }

        if (roll < data.catchChance)
        {
            return 1;
        }
    }

    this->EnrageCheck(services, kFleeEnrageCause, 0);
    return kStays;
}

// swd3e.exe 0x0048F390: one frame of the unit staggering from a hit (hurtStep one on each frame not held); 1 once over
// (from step 13 when its act waits or for a unit of noHurtAction: hurtStep back to 1, the attack act and the targets
// cleared, `charging` set) or when its act cannot run or the unit guards. A party member takes the hurt pose (the
// guard pose when GetGuard or hitCancelled, not held nor with damage pending; under Regressed act 0xFA), others the
// hurt pose (0x3A for noHurtAction); a unit nudged in place stands. The picture shakes back from the hit by
// StaggerShake (towards the side of an enemy or a unit acting by itself or under Regressed; slides back by StaggerSlide
// while nudged; lifts by StaggerLift when nudged in place, which lasts to step 22), over its shadow; a unit of
// noHurtAction leaves a red flash shaking by StaggerFlash. The stone (Stone) copies the main act and stays. Its
// effects, overlay and the recoil effect of its act follow.
int BattleUnit::HurtFrame(BattleServices& services)
{
    ActState& act = this->attackAct;
    act.id = this->actId;

    if (this->partyMember == 1)
    {
        if (this->Regressed() != 0)
        {
            act.id = BattleUnit::StillAct;
            act.action = BattleUnit::ShadowAction;
        }
        else
        {
            act.action = kHurtAction;

            if ((this->GetGuard() == 1 || this->hitCancelled == 1) && (this->marks & BattleUnit::Held) == 0 &&
                (this->stateFlags & kFlag2BC0Damage) == 0)
            {
                act.action = kHurtGuardAction;
            }
        }
    }
    else
    {
        act.action = kHurtAction;

        if (this->noHurtAction == 1)
        {
            act.action = BattleUnit::KnockBackAction;
        }
    }

    if (this->nudged == 1)
    {
        act.action = BattleUnit::ShadowAction;
    }

    if (services.acts.Run(act) == 0 || this->guarding == 1)
    {
        return 1;
    }

    if ((this->status & BattleUnit::Stone) != 0)
    {
        act = this->mainAct;
    }

    this->shadowPicture = services.archive.GetPicture(act.frame, act.picture);
    services.audio.PlaySound(act.view, services.config.soundVolume);

    if (act.view != 0)
    {
        services.audio.SetSoundPan(act.view, this->kind != 0 ? BattleUnit::FadePan : -BattleUnit::FadePan);
        act.view = 0;
    }

    // A missing picture is read through a null pointer in the original: the frame draws nothing.
    if (this->shadowPicture == nullptr)
    {
        return this->HurtStep(services);
    }

    const Picture& picture = *this->shadowPicture;
    smooth::Scene scene;
    const smooth::Scene::Owner owner(scene, this);
    smooth::ScenePainter painter(services, scene);
    DrawOptions& options = painter.Options();
    painter.SetSource(picture.data.data());
    this->homePoseX = act.x;

    if (this->autoControl == 1)
    {
        this->homePoseX = picture.width - act.x;
    }

    const u16 step = this->hurtStep;
    const int placeX = this->placement.x;
    int x = 0;

    if (this->nudged == 0)
    {
        x = placeX + StaggerValue(BattleUnit::StaggerShake, step) - this->homePoseX;
    }

    int y = this->placement.y - act.y;

    if (this->nudged == 1)
    {
        x = placeX - this->homePoseX;
        y = this->placement.y - StaggerValue(BattleUnit::StaggerLift, step) - act.y;
    }

    const bool turned = this->kind == 0 || this->autoControl == 1 || this->Regressed() == 1;

    if (turned)
    {
        if (this->kind == 0 && this->facing == 0)
        {
            x = placeX - StaggerValue(BattleUnit::StaggerShake, step) - this->homePoseX;
        }

        if (this->nudge != 0)
        {
            x = placeX - StaggerValue(BattleUnit::StaggerSlide, step) - this->homePoseX;
        }
    }

    if ((this->status & BattleUnit::Stone) != 0)
    {
        x = placeX - this->homePoseX;
    }
    else if (turned && this->noHurtAction == 1)
    {
        const int flash = StaggerValue(BattleUnit::StaggerFlash, step);
        options.tintRed = kKnockBackFlash;
        options.tintGreen = 0;
        options.tintBlue = 0;
        this->shadowMode = this->drawFlags & kPictureBits;

        if (this->facing == 0)
        {
            painter.DrawPicture(
                placeX + flash - this->homePoseX,
                this->placement.y - act.y,
                picture.width,
                picture.height,
                this->shadowMode | Painter::TintUnder
            );
            x = placeX - flash - this->homePoseX;
        }

        if (this->autoControl == 1)
        {
            painter.DrawPicture(
                placeX + flash - static_cast<i16>(this->originX),
                this->placement.y - act.y,
                picture.width,
                picture.height,
                this->shadowMode | Painter::TintUnder
            );
            x = placeX - flash - static_cast<i16>(this->originX);
        }
    }

    const int shadowHeight = picture.height / BattleUnit::ShadowShare;
    options.scaleHeight = shadowHeight;
    options.shear = picture.height >> BattleUnit::ShadowShearShift;
    const int shadowTint = this->autoControl == 1 ? BattleUnit::InvisibleShadowTint : BattleUnit::ShadowTint;
    options.tintRed = shadowTint;
    options.tintGreen = shadowTint;
    options.tintBlue = shadowTint;
    this->shadowMode = (this->drawFlags & kPictureBits) | Painter::Shadow;
    painter.DrawPicture(x, this->placement.y - shadowHeight, picture.width, picture.height, this->shadowMode);
    // The flags keep only the mirror: the blend of 0x14 below never holds.
    this->drawFlags &= kPictureBits;

    if ((this->drawFlags & ActState::Signal) == ActState::Signal)
    {
        options.alpha = act.signal;
    }

    painter.DrawPicture(x, y, picture.width, picture.height, this->drawFlags);
    options.alpha = 0;
    this->DrawEffects(services, x, y, scene);

    if ((this->status & BattleUnit::Stone) == 0 && act.rotation != 0 && act.actionCode != 0)
    {
        this->overlayPicture = services.archive.GetPicture(act.rotation, static_cast<u16>(act.actionCode - 1));

        // A missing picture is read through a null pointer in the original.
        if (this->overlayPicture != nullptr)
        {
            const Picture& overlay = *this->overlayPicture;
            painter.SetSource(overlay.data.data());
            painter.DrawPicture(
                static_cast<i16>(act.offsetX) + placeX - this->homePoseX,
                this->placement.y + static_cast<i16>(act.offsetY) - act.y,
                overlay.width,
                overlay.height,
                this->drawFlags | Painter::Additive
            );
        }
    }

    if ((act.target & ActState::Recoils) != 0)
    {
        ActState& recoil = this->castAct;
        recoil.action = act.effectQ;
        recoil.id = act.effectA;

        if (services.acts.Run(recoil) == 0)
        {
            scene.Show(services);
            return 0;
        }

        services.audio.PlaySound(recoil.view, services.config.soundVolume);
        recoil.view = 0;
        this->picture = services.archive.GetPicture(recoil.frame, recoil.picture);
        const u16 anchorX = act.anchorX;
        u32 flags = recoil.flags;
        int recoilX = recoil.x;

        if (anchorX != 0)
        {
            this->actAnchorX = anchorX;
        }

        // A missing picture is read through a null pointer in the original.
        if (this->picture != nullptr)
        {
            const Picture& effect = *this->picture;

            if (this->facing == 1)
            {
                flags ^= Painter::Mirror;
                recoilX = effect.width - recoil.x;
                this->actAnchorX = static_cast<u16>(picture.width - anchorX);
            }

            painter.SetSource(effect.data.data());
            painter.DrawPicture(
                x + static_cast<i16>(this->actAnchorX) - recoilX,
                y + static_cast<i16>(act.anchorY) - recoil.y,
                effect.width,
                effect.height,
                flags
            );
        }
    }

    scene.Show(services);
    return this->HurtStep(services);
}

// The end of HurtFrame (inline in the original): the step (on each frame not held, the glow phase cleared); 1 once
// the stagger is over.
int BattleUnit::HurtStep(BattleServices& services)
{
    ActState& act = this->attackAct;

    if (this->held == 0)
    {
        ++this->hurtStep;
        this->glowPhase = 0;
    }

    const u16 step = this->hurtStep;
    this->inAction = 1;

    if (step <= kHurtSteps || (act.waiting != 1 && this->noHurtAction != 1))
    {
        return 0;
    }

    if (this->nudged == 1)
    {
        if (step >= kNudgedSteps)
        {
            this->nudged = 0;
            this->hurtStep = 0;
        }

        return 0;
    }

    this->nudge = 0;
    services.state.unk57723C = 0;
    services.state.unk57723E = 0;
    this->hurtStep = 1;
    services.painter.Options().shear = 0;
    this->nudged = 0;
    act.target = 0;
    this->stateFlags &= ~(kFlag2BC0Spell | kFlag2BC0Damage);
    this->inAction = 0;
    this->charging = 1;
    act = ActState{};
    this->targets.fill(BattleUnit::NoTarget);
    return 1;
}

// swd3e.exe 0x0048BA60: one frame of the unit at rest (`paused`: its act holds). A staggering unit (flag 2BC0) runs
// HurtFrame (a gold guard's gold shown by it), a knocked back one KnockBackFrame. Otherwise, unless busy, the main act
// takes its pose: the stand pose (an enemy's plus unk2B8C; a weak one for ghostFlags bit 0 or a party member at a
// quarter of its hit points), the drain pose, the defeated pose of a party member, unk2F2A, the pose of a chosen
// command (nothing drawn for command flag 0x200), a guard pose by guardPose. The talisman ghost circles its saved
// place. The unit is drawn over its shadow (mirrored by the facing; a unit acting by itself adds Additive and is
// tinted), with its outlines, its blend or wave, the barrier flash, the pulse and tint of flags 2BC0 bits 21 and 19, a
// grey copy (ComboMark), a red copy for command 2, the hit point bar of a unit acting by itself, its sound; its
// effects, the spark of commands 6 and 0x50, its overlay, idle effect and follow-up follow. A fading or invisible
// unit runs its fade instead.
void BattleUnit::IdleFrame(BattleServices& services, int paused)
{
    ActState& act = this->mainAct;

    if ((this->equipmentFlags & BattleUnit::HitCancel) != 0 && this->hitCancelWindow > 0)
    {
        --this->hitCancelWindow;
    }

    this->unk3034 = paused;
    act.hold = 0;

    if (paused == 1 || (this->marks & BattleUnit::Held) != 0)
    {
        act.hold = 1;
    }

    if ((act.target & ActState::Holds) != 0)
    {
        act.hold = 1;
    }

    const bool shown = this->defeated != 1 || (this->kind != 0 && this->autoControl != 1 && this->guestControl != 1) ||
                       this->standingAside != 0;

    if (!shown)
    {
        return;
    }

    smooth::Scene scene;
    const smooth::Scene::Owner owner(scene, this);
    this->IdleFrameBody(services, scene);
    scene.Show(services);
}

// The part of IdleFrame (0x0048BA60) past its visibility test, its draws added to `scene`.
void BattleUnit::IdleFrameBody(BattleServices& services, smooth::Scene& scene)
{
    ActState& act = this->mainAct;

    if ((this->stateFlags & BattleUnit::StaggeringFlag) != 0)
    {
        if (this->HurtFrame(services) == 1)
        {
            this->charging = 0;
            this->ClearStagger();
        }

        const i32 gold = services.party.variables[Party::Gold];

        if (this->goldGuard == 1 && this->guardPose == 0 && gold != 0)
        {
            const int x = this->placement.x + kGoldLeft;
            const int y = this->placement.y - act.y + kGoldBelow;
            scene.Add(
                [gold, x, y](BattleServices& drawing)
                {
                    drawing.hud.DrawSmallNumber(kGoldNumbers, gold, x, y);
                }
            );
        }

        return;
    }

    if ((this->stateFlags & BattleUnit::Flag2BC0Blocked) != 0)
    {
        this->KnockBackFrame(services);
        return;
    }

    if (this->inAction == 1)
    {
        return;
    }

    act.id = this->actId;
    act.action = BattleUnit::ShadowAction;

    if ((this->ghostFlags & BattleUnit::WeakStand) != 0)
    {
        act.action = kWeakAction;
    }

    if (this->Regressed() == 1)
    {
        act.id = BattleUnit::StillAct;
        act.action = BattleUnit::ShadowAction;
    }

    if ((this->stateFlags & kFlag2BC0Bit30) != 0)
    {
        act.action = BattleUnit::ShadowAction;
    }

    this->restAction = static_cast<u16>(act.action);

    // 0x0048BB5F calls nullsub_1 without arguments for a party role: nothing to log.
    if (this->kind != 1)
    {
        act.action += this->unk2B8C;
    }

    const RoleRecord* record = this->roleRecord;

    if (this->kind == 1 && this->partyMember == 1 && record->hitPoints <= record->maxHitPoints / kWeakShare &&
        this->Regressed() == 0)
    {
        act.action = kWeakAction;
    }

    if (this->castCounting == 1)
    {
        act.action = kDrainAction;
    }

    if (this->defeated == 1 && this->partyMember == 1)
    {
        act.action = kDefeatedShadowAction;
    }

    if (this->action != 0)
    {
        act.action = this->action;
    }

    if (this->commandFlags != 0 && this->aimed == 1 && this->actionStarted == 1)
    {
        if (this->autoControl == 1)
        {
            this->guarding = 0;
        }

        if (this->guestControl == 1)
        {
            this->placement.x = kForcedPlaceX;
            this->placement.y = kForcedPlaceY;
        }

        this->homePoseX = 0;

        if (this->kind == 1)
        {
            this->unk2B7C = 0;
        }

        act.action = kReadyAction;

        if (this->readyAction != 0)
        {
            act.action = this->readyAction;
        }

        this->restAction = static_cast<u16>(act.action);

        if ((this->commandFlags & BattleUnit::UsesObject) != 0)
        {
            act.action = kItemReadyAction;
        }

        if ((this->commandFlags & BattleUnit::Throws) != 0)
        {
            act.action = kItemReadyAction;
        }

        if ((this->commandFlags & BattleUnit::UsesAccessory) != 0)
        {
            act.action = kItemReadyAction;
        }

        if ((this->commandFlags & BattleUnit::AbsorbPose) != 0)
        {
            act.action = kAbsorbReadyAction;
        }

        if ((this->commandFlags & BattleUnit::CastsMagic) != 0)
        {
            return;
        }
    }

    if (this->partyMember == 1)
    {
        if (this->guardPose == kGuardPose1)
        {
            this->unk3014 = 0;
            act.action = kGuardAction1;

            if (this->Regressed() == 1)
            {
                this->ExpireEffects(services, 1);
                act.id = this->actId;
            }
        }

        if (this->guardPose == kGuardPose2)
        {
            act.action = kGuardAction2;

            if (act.waiting == 1)
            {
                act.waiting = 0;
                act.view = 0;
            }
        }

        if (this->guardPose == kGuardPose4)
        {
            act.action = kGuardAction4;
        }
    }

    if (services.acts.Run(act) == 0)
    {
        const std::string_view name(this->displayName.data(), this->displayName.size());
        ErrorBox(services.errors, u8"Wait Act", u8"[%s]QQ:%d號錯誤!!", name.substr(0, name.find('\0')), act.action);
        return;
    }

    this->shadowPicture = services.archive.GetPicture(act.frame, act.picture);

    if ((act.target & ActState::FollowsUp) != 0)
    {
        if ((this->command.flags & UnitCommand::TargetsUnit) == 0 && this->command.followAct != 0)
        {
            this->stage |= BattleUnit::FollowingUp;
        }

        this->commandA = this->commandB;
        act.target = 0;

        if ((this->commandFlags & BattleUnit::PaysCost) == 0 || (this->commandFlags & BattleUnit::UsesObject) != 0)
        {
            act.hold = 0;
        }

        if ((this->command.actionFlags & UnitCommand::DelaysFadeIn) != 0)
        {
            this->marks = static_cast<u16>(this->marks | BattleUnit::MainFadeOutMark);
            this->recoilAct = act;
        }
    }

    // A missing picture is read through a null pointer in the original.
    if (this->shadowPicture == nullptr)
    {
        return;
    }

    const Picture& picture = *this->shadowPicture;
    this->originX = static_cast<u16>(act.x);
    this->originY = static_cast<u16>(act.y);
    this->drawFlags = act.flags;
    this->actAnchorX = act.anchorX;

    // The mirror of the act: a mirrored act is drawn unmirrored, another mirrored; mirroring twice keeps it mirrored.
    auto mirror = [this, &act, &picture]
    {
        this->drawFlags =
            (act.flags & Painter::Mirror) != 0 ? act.flags & ~Painter::Mirror : this->drawFlags | Painter::Mirror;

        if (act.x != 0)
        {
            this->originX = static_cast<u16>(picture.width - static_cast<u16>(act.x));
        }

        if (act.anchorX != 0)
        {
            this->actAnchorX = static_cast<u16>(picture.width - act.anchorX);
        }
    };

    if (this->ghost == 1 && (this->ghostFlags & BattleUnit::WeakStand) == 0 && this->actionStarted == 0)
    {
        std::array<std::array<i16, 2>, 4> points = {};

        for (std::size_t at = 0; at < points.size(); ++at)
        {
            const std::array<i16, 2>& point = kOrbit[this->orbitSegment + at];
            points[at] = {
                static_cast<i16>(this->savedPlacement.x + point[0]),
                static_cast<i16>(this->savedPlacement.y + point[1]),
            };
        }

        i32 x = 0;
        i32 y = 0;
        TalkCurvePoint(static_cast<float>(this->orbitStep), x, y, points);
        this->placement.x = static_cast<i16>(x);
        this->placement.y = static_cast<i16>(y);
        ++this->orbitStep;

        if (this->orbitStep > kOrbitSteps)
        {
            ++this->orbitSegment;
            this->orbitStep = 0;

            if (this->orbitSegment > kOrbitSegments)
            {
                this->orbitSegment = 0;
            }
        }

        if (this->orbitSegment < kOrbitTurn)
        {
            mirror();
        }
    }

    if (this->autoControl == 1 || this->guestControl == 1)
    {
        if (this->facing == 1)
        {
            mirror();
        }

        if ((this->drawFlags & ActState::NoBlend) == 0)
        {
            this->drawFlags |= Painter::Additive;
        }
    }

    if (this->facing == 1 && this->autoControl == 0 && this->guestControl == 0)
    {
        mirror();
    }

    const u16 marks = this->marks;

    if ((marks & BattleUnit::MainFadeOutMark) != 0)
    {
        this->FadeMainOut(services);
        return;
    }

    if ((marks & BattleUnit::MainFadeInMark) != 0)
    {
        this->FadeMainIn(services);
        return;
    }

    if (this->commandA == 0 || this->commandA == BattleUnit::InvisibilityCommand)
    {
        if ((marks & BattleUnit::InvisibleMark) != 0)
        {
            this->FadeInvisible(services, 0);
            return;
        }

        if ((marks & BattleUnit::FadingInMark) != 0)
        {
            this->FadeInvisible(services, 1);
            return;
        }
    }

    smooth::ScenePainter painter(services, scene);
    painter.SetSource(picture.data.data());
    const int left = this->placement.x - static_cast<i16>(this->originX);
    const int x = this->unk2BB0 + left;
    const int y = this->placement.y - this->unk2BB4 - act.y;

    if (this->guarding == 0 && (marks & BattleUnit::GuardingMark) == 0)
    {
        DrawOptions& options = painter.Options();

        if (this->drawAtSaved != kRising && this->drawAtSaved != kDropping &&
            (this->status & BattleUnit::Invisible) == 0 && this->autoControl == 0)
        {
            // An invisible unit would take tint -1 here, but it has no shadow.
            const int shadowHeight = picture.height / BattleUnit::ShadowShare;
            options.scaleHeight = shadowHeight;
            options.shear = picture.height >> BattleUnit::ShadowShearShift;
            options.tintRed = BattleUnit::ShadowTint;
            options.tintGreen = BattleUnit::ShadowTint;
            options.tintBlue = BattleUnit::ShadowTint;
            this->shadowMode = (this->drawFlags & kPictureBits) | Painter::Shadow;
            painter
                .DrawPicture(left, this->placement.y - shadowHeight, picture.width, picture.height, this->shadowMode);
        }

        if ((this->status & BattleUnit::ResistAll) != 0)
        {
            this->colorPair = kWhiteColorPair;
            painter.DrawOutline(
                x,
                y,
                picture.width,
                picture.height,
                this->drawFlags & kPictureBits,
                DrawArgument{.colorPair = this->colorPair}
            );
        }

        if (this->outline == 1)
        {
            this->colorPair = BattleUnit::OutlineColorPair;
            painter.DrawOutline(
                x,
                y,
                picture.width,
                picture.height,
                this->drawFlags & kPictureBits,
                DrawArgument{.colorPair = this->colorPair}
            );
        }

        painter.SetSource(picture.data.data());

        if ((this->status & BattleUnit::Invisible) != 0)
        {
            this->shadowMode = this->drawFlags & kPictureBits;
            painter.DrawPicture(x, y, picture.width, picture.height, this->shadowMode | Painter::SmearUnder);
        }
        else
        {
            if ((this->drawFlags & ActState::Signal) == ActState::Signal)
            {
                options.alpha = act.signal;
            }

            if (act.wait != 0)
            {
                painter.SetWave(act.wait);
            }

            if ((marks & BattleUnit::Held) != 0)
            {
                painter.SetWave(0);
            }

            if (this->autoControl == 1)
            {
                options.tintRed = kAutoTint;
                options.tintGreen = kAutoTint;
                options.tintBlue = kAutoTint;
            }

            painter.DrawPicture(x, y, picture.width, picture.height, this->drawFlags);
            painter.SetWave(0);

            if ((this->status & BattleUnit::Barrier) != 0)
            {
                this->DrawFlash(painter);
            }

            this->DrawPulse(services, painter);

            if ((this->stateFlags & kFlag2BC0Tinted) != 0)
            {
                this->DrawTint(painter);
            }
        }

        if ((marks & BattleUnit::ComboMark) != 0)
        {
            this->shadowMode = this->drawFlags & kPictureBits;
            painter.DrawPicture(x, y, picture.width, picture.height, this->shadowMode | Painter::GrayUnder);
        }

        if (this->commandA == BattleUnit::SkillCommand)
        {
            this->shadowMode = this->drawFlags & kPictureBits;
            options.tintRed = kHurtFlash;
            painter.DrawPicture(x, y, picture.width, picture.height, this->shadowMode | Painter::TintUnder);
        }

        if (this->autoControl == 1)
        {
            const int barX = this->placement.x - kAutoBarLeft;
            const int barY = this->placement.y + (picture.height >> 1) - act.y;
            const int share = this->HitPointShare(kAutoBarLength);
            const u32 blue = painter.MakeColor(0, 0, kAutoGaugeBlue);
            const int length = (this->GaugeLength(services) & 0xFFFF) + 1;
            scene.Add(
                [barX, barY, share, blue, length](BattleServices& drawing)
                {
                    drawing.hud.DrawBar(kAutoBar, kAutoBarFrame, barX, barY, share);
                    drawing.hud.FillColor(barX, barY + kAutoGaugeBelow, length, kAutoGaugeHeight, blue);
                }
            );
        }

        services.audio.PlaySound(act.view, services.config.soundVolume);

        if (act.view != 0)
        {
            services.audio.SetSoundPan(
                act.view,
                this->placement.x >= BattleUnit::PanCentre ? BattleUnit::FadePan : -BattleUnit::FadePan
            );
        }

        act.view = 0;
    }

    this->DrawEffects(services, x, y, scene);
    smooth::PictureSteps steps;

    if (this->commandA == BattleUnit::AbsorbCommand || this->commandA == BattleUnit::SealCommand)
    {
        ActState& spark = this->recoilAct;
        spark.action = 0;
        spark.id = kSparkAct;

        if (services.acts.Run(spark) == 0)
        {
            return;
        }

        this->picture = services.archive.GetPicture(spark.frame, spark.picture);

        // A missing picture is read through a null pointer in the original.
        if (this->picture != nullptr)
        {
            painter.SetSource(this->picture->data.data());
            painter.DrawPicture(
                static_cast<i16>(act.anchorX) + this->placement.x - spark.x - static_cast<i16>(this->originX),
                this->placement.y + static_cast<i16>(act.anchorY) - spark.y - act.y,
                this->picture->width,
                this->picture->height,
                spark.flags
            );
        }

        services.audio.PlaySound(spark.view, services.config.soundVolume);
        spark.view = 0;

        if (spark.waiting == 1)
        {
            spark.waiting = 0;
            spark.position = 0;
        }
    }

    if (this->guarding == 0 && (this->marks & BattleUnit::GuardingMark) == 0 &&
        (this->status & BattleUnit::Stone) == 0 && act.rotation != 0 && act.actionCode != 0)
    {
        this->overlayPicture = services.archive.GetPicture(act.rotation, static_cast<u16>(act.actionCode - 1));
        this->overlayOffsetX = static_cast<i16>(act.offsetX);

        // A missing picture is read through a null pointer in the original.
        if (this->overlayPicture != nullptr)
        {
            const Picture& overlay = *this->overlayPicture;
            painter.SetSource(overlay.data.data());
            painter.DrawPicture(
                this->overlayOffsetX + left,
                this->placement.y + static_cast<i16>(act.offsetY) - this->unk2BB4 - act.y,
                overlay.width,
                overlay.height,
                this->drawFlags | Painter::Additive
            );
        }
    }

    steps = smooth::PictureSteps{};
    smooth::UnitFrame(*this).IdleEffectAdvance(services, steps);
    scene.Add(std::move(steps));
    steps = smooth::PictureSteps{};
    smooth::UnitFrame(*this).FollowUpAdvance(services, steps);
    scene.Add(std::move(steps));
}

// swd3e.exe 0x00490A50: the barrier flash: a red and green tint rising 2..24 and falling back (each step only while
// the unit is not held) over the shadow picture; at the turn it is drawn with the tint left from before.
void BattleUnit::DrawFlash(smooth::ScenePainter& painter)
{
    DrawOptions& options = painter.Options();
    const u16 phase = this->flashPhase;

    if (phase == BattleUnit::FlashPeak)
    {
        const u16 fall = this->flashFall;

        if (fall != 0)
        {
            if (this->held == 0)
            {
                this->flashFall = static_cast<u16>(fall - 1);
            }

            options.tintRed = this->flashFall;
            options.tintGreen = this->flashFall;
        }
        else
        {
            this->flashPhase = BattleUnit::FlashStart;
            this->flashFall = BattleUnit::FlashPeak;
        }
    }
    else
    {
        if (this->held == 0)
        {
            this->flashPhase = static_cast<u16>(phase + 1);
        }

        options.tintRed = this->flashPhase;
        options.tintGreen = this->flashPhase;
    }

    this->DrawShadowTinted(painter);
}

// swd3e.exe 0x00490B50: under flag 2BC0 bit 21 (unless the battle waits or status bit 1 or 2 is set) a red pulse
// stepped like the barrier flash (sharing its phase) over the shadow picture; 1 when drawn.
int BattleUnit::DrawPulse(const BattleServices& services, smooth::ScenePainter& painter)
{
    if ((this->stateFlags & kFlag2BC0Pulse) == 0 || services.state.effectHolds == 1 ||
        (this->status & (BattleUnit::Frozen | BattleUnit::Stone)) != 0)
    {
        return 0;
    }

    DrawOptions& options = painter.Options();
    const u16 phase = this->flashPhase;

    if (phase == BattleUnit::FlashPeak)
    {
        const u16 fall = this->flashFall;

        if (fall != 0)
        {
            if (this->held == 0)
            {
                this->flashFall = static_cast<u16>(fall - 1);
            }

            options.tintRed = this->flashFall;
            options.tintGreen = 0;
            options.tintBlue = 0;
        }
        else
        {
            this->flashPhase = BattleUnit::FlashStart;
            this->flashFall = BattleUnit::FlashPeak;
        }
    }
    else
    {
        if (this->held == 0)
        {
            this->flashPhase = static_cast<u16>(phase + 1);
        }

        options.tintRed = this->flashPhase;
        options.tintGreen = 0;
        options.tintBlue = 0;
    }

    this->DrawShadowTinted(painter);
    return 1;
}

// swd3e.exe 0x00490C80: flag 2BC0 bit 19: the shadow picture tinted yellow (a yang object) or darkened.
void BattleUnit::DrawTint(smooth::ScenePainter& painter)
{
    DrawOptions& options = painter.Options();

    if (this->ObjectYang() != 0)
    {
        options.tintBlue = 0;
        options.tintRed = kTintedLevel;
        options.tintGreen = kTintedLevel;
    }
    else
    {
        options.tintRed = kUntintedLevel;
        options.tintGreen = kUntintedLevel;
        options.tintBlue = kUntintedLevel;
    }

    this->DrawShadowTinted(painter);
}

// The draw that ends DrawFlash, DrawPulse and DrawTint (inline in each): the shadow picture tinted under itself at the
// unit's place less its act's offset, its mirror kept in shadowMode.
void BattleUnit::DrawShadowTinted(smooth::ScenePainter& painter)
{
    const Picture& picture = *this->shadowPicture;
    painter.SetSource(picture.data.data());
    this->shadowMode = this->drawFlags & kPictureBits;
    painter.DrawPicture(
        this->placement.x - static_cast<i16>(this->originX),
        this->placement.y - this->mainAct.y,
        picture.width,
        picture.height,
        this->shadowMode | Painter::TintUnder
    );
}

// swd3e.exe 0x00496650: an enemy chooses its command for the turn; `act` takes the act of an object or a cast; 1 when
// the command is chosen with its act (PaysCost and command 2, or 0xF for Summons), 0 for an attack
// or a skill of command 1, 1 at once while PaysCost is set. A heal (healChoice) comes first; an enraged
// enemy chooses by its enrage effect (skills below 1001, objects from 6001, else a coin); otherwise emptyChoices or the
// turns of choicePhase. Confused makes it attack; waiting objects or skills with no idle turn yet take a skill. A
// named enemy at half its hit points or less tries with 3 more. An object or skill is tried with a roll of 0..9 below
// idleTurns plus its chance and passes when its buffs are not held already; the third object comes every 7 turns, the
// second skill every 5 (none for an enemy with an enrage effect), an enraged enemy past 6000 takes its effect's object
// in 8 of 10. The attack is the object's skill script with its attack added.
int BattleUnit::ChooseCommand(BattleServices& services, Database& database, u32& act)
{
    Random& random = services.random;
    ObjectData& data = this->data->data;

    if ((this->commandFlags & BattleUnit::PaysCost) != 0)
    {
        return 1;
    }

    this->command = UnitCommand{};
    std::fill_n(this->skillName.begin(), BattleUnit::ClearedNameBytes, '\0');
    int choice = kNoChoice;

    if (this->healChoice != 0)
    {
        choice = kHealChoice;
    }
    else if ((this->stateFlags & kEnragedFlag) != 0)
    {
        // Compared as a signed word (0x004966F4).
        const auto effect = static_cast<i16>(data.enrageEffect);

        if (effect < kEnrageSkillTop)
        {
            choice = kSkillChoice;
        }

        if (effect >= kEnrageObjectFrom)
        {
            choice = kItemChoice;
        }

        if (effect >= kEnrageSkillTop && effect < kEnrageObjectFrom)
        {
            choice = static_cast<int>(random.Below(kCoinChoices));
        }
    }
    else
    {
        if (this->emptyChoices == BattleEnemy::NoSkills)
        {
            choice = kItemChoice;
        }

        if (this->emptyChoices == BattleEnemy::NoObjects)
        {
            choice = kSkillChoice;
        }

        if (this->emptyChoices == 0)
        {
            if (this->choicePhase == kItemsChosen)
            {
                choice = kSkillChoice;
                this->choicePhase = kSkillsChosen;
            }
            else
            {
                choice = kItemChoice;
                this->choicePhase = kItemsChosen;
            }
        }
    }

    if (this->Confused() == 1)
    {
        choice = kStatusChoice;
    }

    if ((this->itemWait != 0 || this->skillWait != 0) && choice != kHealChoice &&
        (this->stateFlags & kEnragedFlag) == 0 && this->idleTurns == 0)
    {
        choice = kSkillChoice;
    }

    u32 lowBonus = 0;

    if ((data.kind & ObjectData::Boss) != 0 && data.hitPoints <= data.maxHitPoints / 2)
    {
        lowBonus = kLowLifeBonus;
    }

    // The command may be used: its buffs (unk08) not held by the unit already, not those of all party members
    // (items only), nor of party members while none is buffed; not a forced unit's kNoForcedStatus or support command,
    // nor a Summons one while calledAct is set.
    auto usable = [this, &services, &data](bool item)
    {
        const auto buffs = static_cast<u32>(this->command.statusBits);

        if ((data.kind & ObjectData::Boss) != 0 && buffs != 0)
        {
            if (item && (this->stateFlags & kChoiceBlocked) != 0)
            {
                return false;
            }

            if ((buffs & kPartyBuff) != 0 && !AnyRoleBuffed(services))
            {
                return false;
            }

            if (item && (buffs & kAllPartyBuffs) != 0 && AllRolesHaveEffect(services, buffs))
            {
                return false;
            }

            if (this->HasEffectBits(buffs) == 1)
            {
                return false;
            }

            if (!item && (this->stateFlags & kChoiceBlocked) != 0)
            {
                return false;
            }
        }

        if (this->autoControl == 1 && ((buffs & kNoForcedStatus) != 0 || this->CommandSupports() == 1))
        {
            return false;
        }

        return (this->command.actionFlags & UnitCommand::Summons) == 0 || services.state.calledAct == 0;
    };

    if (choice == kHealChoice)
    {
        if ((this->marks & BattleUnit::SealedMark) == 0 &&
            (this->healChoice == kFirstHeal || this->healChoice == kSecondHeal))
        {
            const bool first = this->healChoice == kFirstHeal;
            database.LoadObject(this->object, first ? data.healItemA : data.healItemB);
            Database::FreeDescription(this->object);
            act = this->object.data.act;
            this->LoadCommand(database, this->object.data.skillScript);
            this->restoreHitPoints = this->object.data.hitPointsUp;
            this->healChoice = 0;
            --(first ? data.healCountA : data.healCountB);
            this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);
            this->SetCommand(BattleUnit::SkillCommand);
            ++this->enrageCounter2FD8;
            return 1;
        }

        return this->ChooseAttack(database);
    }

    if (choice == kSkillChoice)
    {
        if (data.skillChance == 0)
        {
            return this->ChooseAttack(database);
        }

        const auto roll = static_cast<u16>(random.Below(kChoiceRoll));
        int skill = roll;

        if (roll <= kFirstSkillRoll)
        {
            skill = 0;
        }
        else if (roll <= kChoiceRoll)
        {
            skill = 1;
        }

        if (this->skillWait >= kSkillWaitTurns)
        {
            if (data.skillB != 0 && data.skillBCount != 0)
            {
                skill = 1;
            }

            this->skillWait = 0;
        }

        if (data.enrageEffect != 0)
        {
            skill = 0;
        }

        if (skill != 0 && skill != 1)
        {
            return this->ChooseAttack(database);
        }

        const u16 id = skill == 0 ? data.skillA : data.skillB;
        u16& count = skill == 0 ? data.skillACount : data.skillBCount;

        if (id == 0 || count == 0 ||
            static_cast<u16>(random.Below(kChoiceRoll)) >= lowBonus + data.skillChance + this->idleTurns)
        {
            return this->ChooseAttack(database);
        }

        this->unk2FDA = 1;
        ++this->itemWait;
        ++this->skillWait;
        this->LoadCommand(database, id);

        if (skill == 1)
        {
            this->skillWait = 0;
        }

        if (!usable(false))
        {
            return this->ChooseAttack(database);
        }

        this->commandAttack = static_cast<u16>(this->command.value);
        --count;

        if ((this->command.actionFlags & UnitCommand::Summons) != 0)
        {
            this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);
            this->SetCommand(BattleUnit::SummonCommand);
            return 1;
        }

        if ((this->command.flags & UnitCommand::CastsSkill) != 0)
        {
            act = this->command.castAct;
            this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);
            this->SetCommand(BattleUnit::SkillCommand);
            this->readyAction = skill == 0 ? kFirstSkillAction : kSecondSkillAction;
            return 1;
        }

        this->attackPose = static_cast<u16>(skill + 1);
        this->SetCommand(BattleUnit::AttackCommand);
        this->MarkDelayedAttack();
        return 0;
    }

    if (choice != kItemChoice || (this->marks & BattleUnit::SealedMark) != 0 || data.itemChance == 0)
    {
        return this->ChooseAttack(database);
    }

    int item = 0;

    if ((this->stateFlags & kEnragedFlag) != 0 && static_cast<i16>(data.enrageEffect) >= kEnrageObjectFrom &&
        static_cast<u16>(random.Below(kChoiceRoll)) >= kEnrageObjectMiss)
    {
        item = kEnrageObject;
    }
    else
    {
        const auto roll = static_cast<u16>(random.Below(kChoiceRoll));
        item = roll;

        if (roll <= kFirstItemRoll)
        {
            item = 0;
        }
        else if (roll <= kSecondItemRoll)
        {
            item = 1;
        }
        else if (roll <= kChoiceRoll)
        {
            item = 2;
        }
    }

    if (this->itemWait >= kItemWaitTurns)
    {
        if (data.itemC != 0 && data.itemCCount != 0)
        {
            item = 2;
        }

        this->itemWait = 0;
    }

    this->object = ObjectRecord{};
    bool chosen = false;

    auto useItem = [&](u16 id, u16& count, i32 readyAction)
    {
        if (id == 0 || count == 0 ||
            static_cast<u16>(random.Below(kChoiceRoll)) >= lowBonus + data.itemChance + this->idleTurns)
        {
            return false;
        }

        database.LoadObject(this->object, id);
        this->LoadCommand(database, this->object.data.skillScript);

        if (!usable(true))
        {
            return false;
        }

        act = this->object.data.act;
        --count;
        this->readyAction = readyAction;
        return true;
    };

    if (item == 0)
    {
        chosen = useItem(data.itemA, data.itemACount, kFirstItemAction);
    }
    else if (item == 1)
    {
        chosen = useItem(data.itemB, data.itemBCount, kSecondItemAction);
    }
    else if (item == 2)
    {
        if (useItem(data.itemC, data.itemCCount, kThirdItemAction))
        {
            chosen = true;
            this->itemWait = 0;
        }
    }
    else if (item == kEnrageObject)
    {
        database.LoadObject(this->object, data.enrageEffect);
        this->LoadCommand(database, this->object.data.skillScript);

        if ((this->autoControl != 1 || (static_cast<u32>(this->command.statusBits) & kNoForcedStatus) == 0) &&
            ((this->command.actionFlags & UnitCommand::Summons) == 0 || services.state.calledAct == 0))
        {
            chosen = true;
            act = this->object.data.act;
            this->readyAction = kFirstItemAction;
        }
    }

    Database::FreeDescription(this->object);
    std::fill_n(this->skillName.begin(), BattleUnit::ClearedNameBytes, '\0');

    if (!chosen)
    {
        return this->ChooseAttack(database);
    }

    const std::span<const char> name(this->object.data.name);
    const std::size_t length = std::min<std::size_t>(strnlen(name.data(), name.size()), this->skillName.size() - 1);
    std::copy_n(name.begin(), length, this->skillName.begin());
    this->skillName[length] = '\0';
    this->commandAttack = static_cast<u16>(this->commandAttack + static_cast<u16>(this->command.value));
    this->commandFlags = static_cast<u16>(this->commandFlags | BattleUnit::PaysCost);

    if (data.wisdom >= kWiseEnemy)
    {
        this->command.castSpeed = static_cast<u16>(
            this->command.castSpeed + this->command.castSpeed * (data.wisdom - kWiseEnemy) / BattleUnit::Percent
        );
    }

    const bool special = (this->command.actionFlags & UnitCommand::Summons) != 0;
    this->SetCommand(special ? BattleUnit::SummonCommand : BattleUnit::SkillCommand);
    this->unk2FD9 = 1;
    this->idleTurns = 0;
    ++this->itemWait;
    ++this->skillWait;
    return 1;
}

// The attack of ChooseCommand (inline in the original): the object's skill script as command 1, every wait and enrage
// counter 0x2FD3 counted up, the attack (a party role's equipment bonus) added to the value; with stateFlags bit 16 the
// command's flags become StepsIn alone; 0.
int BattleUnit::ChooseAttack(Database& database)
{
    this->command = UnitCommand{};
    this->LoadCommand(database, this->data->data.skill);
    this->SetCommand(BattleUnit::AttackCommand);
    ++this->idleTurns;
    ++this->itemWait;
    ++this->skillWait;
    ++this->enrageCounter2FD3;

    if (this->kind != 0)
    {
        this->commandAttack = static_cast<u16>(this->commandAttack + this->battleRecord->attackBonus);
    }
    else
    {
        this->commandAttack = static_cast<u16>(this->commandAttack + this->data->data.attack);
    }

    this->MarkDelayedAttack();

    if ((this->stateFlags & kAttackStepsIn) != 0)
    {
        this->command.flags = UnitCommand::StepsIn;
    }

    return 0;
}

// The end of a command-1 choice (inline in the original): a command with WalksHome chosen as command 1 becomes command
// 0xC8 with command B 1.
void BattleUnit::MarkDelayedAttack()
{
    if ((this->command.flags & UnitCommand::WalksHome) != 0 && this->commandA == BattleUnit::AttackCommand)
    {
        this->commandB = BattleUnit::AttackCommand;
        this->commandA = kDelayedCommand;
    }
}

// swd3e.exe 0x00498560: the damage of an enemy's hit on `target` (-1 shows no number). A stone target takes none; the
// buff lands first. A party role takes the ailment unless its spirit fan guards against it by proficiency (an
// ailment of 0x40 or 0x100 takes the attack as its value when it has none; ailment bit 15 fells the target outright),
// then its defence (Defense) and record resistances count; an enemy target its object's defence and resistances. A
// steal of gold (action flag 0x80000) takes the gold from a party member up to the value (the enemy then flees); a
// steal (0x100000) succeeds on a roll of 0..9 under unk24 (itemStolen, the enemy flees). Command 1 rolls on the level,
// raised and cut by the attack effects, less the defence (else the bare attack, at least 1, rolled again unless
// attackPose); other commands add a roll to a positive value, command 2 halved under DamageTransferred. The elements
// scale it, restoreHitPoints heals instead, a guard cuts it by 10..39%, and a party role gains fury. The original
// computes in 16 bits.
i16 BattleUnit::EnemyHitDamage(BattleServices& services, BattleUnit& target)
{
    Random& random = services.random;
    ObjectData& data = this->data->data;
    const i16 value = this->command.value;
    i32 damage = static_cast<u16>(this->commandAttack);
    bool resisted = false;
    u32 defense = 0;
    std::array<u8, kElementResistances> resistances = {};
    target.PushTarget(BattleUnit::DamageTarget);

    if (target.HasEffectBits(BattleUnit::Stone) == 1)
    {
        return 0;
    }

    if (target.AddBuff(services, this->CommandSkill()) == 1)
    {
        return -1;
    }

    if (target.kind == BattleUnit::PartyRole)
    {
        const auto* record = static_cast<const RoleRecord*>(target.SelectEntry(1));
        defense = static_cast<u32>(target.Defense());
        std::copy_n(record->resistances.begin(), resistances.size(), resistances.begin());
        const u16 ailment = this->command.ailment;

        if (ailment != 0 && !target.FanGuards(services, ailment))
        {
            if (((ailment & kSlowedAilment) != 0 || (ailment & kBurnAilment) != 0) && this->command.value == 0)
            {
                this->command.value = static_cast<i16>(this->commandAttack);
            }

            if (target.AddAilment(services, this->CommandSkill()) == 1)
            {
                target.Stagger(services.state);

                if ((ailment & kFellingAilment) != 0)
                {
                    i32 hitPoints = 0;
                    i32 maximum = 0;
                    target.GetHitPoints(hitPoints, maximum);
                    target.Damage(services, kFellingDamage, 0, 0);
                    return static_cast<i16>(hitPoints);
                }
            }
            else if (
                (this->attackPose == 0 && this->commandA != BattleUnit::SkillCommand) || value != 0 ||
                this->commandAttack != 0
            )
            {
                target.Stagger(services.state);
            }
            else
            {
                target.RollEvade(services, kEvadeRoll);
            }

            if (this->command.ailment != 0 && value == 0 && this->commandAttack == 0)
            {
                return -1;
            }
        }
    }
    else
    {
        const ObjectData& targetData = target.Data()->data;
        defense = targetData.defense;
        std::copy_n(targetData.resistances.begin(), resistances.size(), resistances.begin());
        target.SetDefeatPose(LowByte(this->command.pose));
    }

    if (this->command.ailment != kSleepAilment && this->restoreHitPoints == 0 && target.HasStatus(kSleepAilment))
    {
        target.CureEffects(services, kSleepAilment);
    }

    i32& gold = services.party.variables[Party::Gold];

    if (this->HasActionFlags(kStealsGold) && target.PartyMember() == 1 && gold != 0)
    {
        services.audio.PlaySound(kStealSound, services.config.soundVolume);
        const i32 wanted = this->command.value;

        // An unsigned compare (0x00498846).
        if (static_cast<u32>(gold) < static_cast<u32>(wanted))
        {
            this->command.value = static_cast<i16>(gold);
            gold = 0;
        }
        else
        {
            gold -= wanted;
        }

        data.gold = static_cast<u16>(data.gold + this->command.value);
        data.catchChance = kStolenCatchChance;
        this->stateFlags |= kFleeFlag;
        const std::string name(this->displayName.data(), std::strlen(this->displayName.data()));
        const std::string text = WinFormat(kGoldStolenLine, {name, static_cast<i32>(this->command.value)});
        this->text = {};
        std::copy_n(text.begin(), std::min(text.size(), this->text.size() - 1), this->text.begin());
        services.messages.Add(
            kStealMessageX,
            kStealMessageY,
            kStealMessageFrames,
            std::span<const char>(this->text.data(), std::strlen(this->text.data())),
            BattleMessage::BlackBar | BattleMessage::Centered
        );
        return -1;
    }

    if (this->HasActionFlags(kStealsItem) && target.PartyMember() == 1)
    {
        services.state.itemStolen = 0;

        if (static_cast<u16>(random.Below(kStealRoll)) >= this->command.stealChance)
        {
            services.audio.PlaySound(kStealFailSound, services.config.soundVolume);
            services.messages.Add(
                kStealMessageX,
                kStealMessageY,
                kStealMessageFrames,
                kStealFailed,
                BattleMessage::BlackBar | BattleMessage::Centered
            );
        }
        else
        {
            services.audio.PlaySound(kStealSound, services.config.soundVolume);
            data.catchChance = kStolenCatchChance;
            services.state.itemStolen = 1;
            this->stateFlags |= kFleeFlag;
        }

        return -1;
    }

    const u16 element = this->command.resistance;
    const bool elemental = element != 0 && element <= kElementLimit;

    auto scaleByElement = [&resistances, element, elemental, &damage, &resisted]
    {
        if (!elemental)
        {
            return;
        }

        auto scaled = static_cast<i16>(damage);

        if (ApplyElement(resistances, static_cast<i16>(element), scaled) == 1)
        {
            resisted = true;
        }

        damage = scaled;
    };

    if (this->commandA != BattleUnit::AttackCommand)
    {
        const auto divisor = static_cast<u16>(random.Below(kEnemySpreadRoll) + kEnemySpreadBase);
        const auto limit = static_cast<u16>((data.level + data.wisdom) / divisor);
        const i32 bonus = static_cast<i32>(random.Below(limit)) + 1;

        if (static_cast<i16>(damage) > 0)
        {
            damage += bonus;
        }

        if (this->commandA == BattleUnit::SkillCommand)
        {
            target.CountEnrageEvent(kSpellEnrageEvent2);

            if (target.DamageTransferred() == 1)
            {
                damage = static_cast<i16>(damage) / 2;
            }

            scaleByElement();
        }
    }
    else
    {
        const i32 roll = static_cast<i32>(random.Below(static_cast<u16>(data.level / kLevelShare + kLevelRollBase)));
        const i32 attack = roll + 1 + damage;
        const bool up = (this->status & BattleUnit::AttackUp) != 0;
        const bool down = (this->status & BattleUnit::AttackDown) != 0;
        i32 raise = up ? static_cast<i16>(attack) * this->attackShift / BattleUnit::Percent : 0;
        i32 cut = down ? static_cast<i16>(attack) * this->attackShift / BattleUnit::Percent : 0;
        const i32 raised = raise - cut + attack;

        if (static_cast<i16>(raised) > static_cast<i32>(static_cast<u16>(defense)))
        {
            damage = raised - static_cast<i32>(defense);
        }
        else
        {
            const i32 bare = (raised & kHighWordMask) | static_cast<u16>(this->commandAttack);

            if (up)
            {
                raise = static_cast<i16>(bare) * this->attackShift / BattleUnit::Percent;
            }

            if (down)
            {
                cut = static_cast<i16>(bare) * this->attackShift / BattleUnit::Percent;
            }

            damage = raise - static_cast<i32>(defense) - cut + bare;

            if ((damage & kSignBit) != 0)
            {
                damage = 1;
            }

            if (this->attackPose == 0)
            {
                damage +=
                    static_cast<i32>(random.Below(static_cast<u16>(data.level / kLevelShare + kLevelRollBase))) + 1;
            }
        }

        scaleByElement();
    }

    if (this->restoreHitPoints != 0)
    {
        target.PushTarget(BattleUnit::HealTarget);
        damage = -static_cast<i32>(this->restoreHitPoints);
    }

    if (resisted)
    {
        target.PushTarget(BattleUnit::HealTarget);
    }

    if (target.GetGuard() == 1)
    {
        const auto share = static_cast<u16>(random.Below(kGuardCutRoll) + kGuardCutBase);
        damage = static_cast<i16>(damage) * share / -BattleUnit::Percent + damage;
    }

    if (target.kind == BattleUnit::PartyRole && static_cast<i16>(damage) > 0)
    {
        static_cast<BattleRole&>(target).AddFury(services, static_cast<i16>(damage));
    }

    return static_cast<i16>(damage);
}

// The spirit fan of EnemyHitDamage (inline in the original): a worn one counts its proficiency up by kFanStep and, by
// each kFanShare of it, guards against more ailments (all at full proficiency).
bool BattleUnit::FanGuards(BattleServices& services, u16 ailment)
{
    if (this->CanUseAccessory(kSpiritFanKind) != 1)
    {
        return false;
    }

    CounterList& proficiency = services.party.fame.lists[Fame::ProficiencyList];
    this->StepAccessoryCounters(proficiency, kSpiritFanKind, kFanStep);
    const auto level = static_cast<u16>(this->AccessoryProficiency(kSpiritFanKind, proficiency)) / kFanShare;

    if (level == kFanGuards.size())
    {
        return true;
    }

    return level < kFanGuards.size() && (ailment & kFanGuards[level]) != 0;
}

// swd3e.exe 0x00488F50: one frame of the unit running off the field, counting fadeLevel down; 1 once it is down to
// kRunEnd (the unit counted defeated, the recoil act cleared) or the act ends. The recoil act runs the shadow action
// turned away from the facing, stepping kRunStep a frame; its first picture plays a step sound, fadeLevel kRunSoundAt
// the run sound.
int BattleUnit::RunAway(BattleServices& services)
{
    smooth::Scene scene;
    const auto result = smooth::UnitFrame(*this).RunAwayAdvance(services, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x0047FB90: the worn element orbs (AccessoryKind 0x33) step their proficiency counters (their act word) in
// `list` by kOrbStep up to their counterMax, when hit by `command` of an element 1..5 the orb resists; 1 when an orb
// counts. Each search starts at the head of the list, its count compared as an id; a missing counter is appended at
// the end and counted (a counterMax of 0 makes it full and done at once).
int BattleUnit::StepOrbCounters(CounterList& list, const UnitCommand& command)
{
    int counts = 0;

    for (const ObjectRecord& accessory : this->accessories)
    {
        const ObjectData& data = accessory.data;
        const auto id = static_cast<i16>(data.act);

        if (id == 0 || data.actionKind != static_cast<u16>(AccessoryKind::ElementOrb) || command.resistance == 0 ||
            command.resistance > data.resistances.size() || data.resistances[command.resistance - 1] == 0)
        {
            continue;
        }

        counts = 1;
        CounterNode* at = &list;

        while (at->id != id && at->next != nullptr)
        {
            at = at->next.get();
        }

        if (at->id == id)
        {
            if (at->done != 0)
            {
                continue;
            }

            at->value = static_cast<u16>(at->value + kOrbStep);

            if (at->value >= data.counterMax)
            {
                at->value = data.counterMax;
            }

            at->percent = static_cast<u16>(crt::Ftol(
                static_cast<double>(at->value) / static_cast<double>(data.counterMax) * BattleUnit::CounterPercent
            ));
            continue;
        }

        at->next = std::make_unique<CounterNode>();
        at = at->next.get();
        at->id = id;
        at->value = kOrbStep;
        at->percent = static_cast<u16>(
            crt::Ftol(static_cast<double>(kOrbStep) / static_cast<double>(data.counterMax) * BattleUnit::CounterPercent)
        );

        if (data.counterMax == 0)
        {
            at->value = 0;
            at->percent = kCounterFull;
            at->done = 1;
        }

        ++list.id;
    }

    return counts;
}

// swd3e.exe 0x0048FE60: one frame of the unit's damage numbers (while numbersShown): from damageSlot to targetCount,
// each slot waits out its delay, then its four digits (font pushedTargets) hop up one after another by DigitHops (not
// while held); once all have landed (step 9) a pending extra number (extraNumber: digits unk575FC4..E4) becomes the
// next slot, and the slot rises and fades by 2 a frame up to kNumberFadeEnd before it is cleared and the next is shown.
// A leading zero digit is not drawn. 1 once every slot is done (all cleared).
int BattleUnit::DrawDamageNumbers(BattleServices& services)
{
    smooth::Scene scene;
    const int result = smooth::UnitFrame(*this).Numbers(services, scene);
    scene.Show(services);
    return result;
}

// swd3e.exe 0x00489180: object `choice` (0..2: itemA, itemB, itemC) of the enemy loaded into `object`, its name copied
// to `name` and `id` set to itemA whichever was chosen (as in the original); 0 without that object
int BattleUnit::ItemName(Database& database, int choice, std::string& name, u32& id)
{
    const ObjectData& data = this->data->data;
    u16 item = 0;

    if (choice == 0)
    {
        item = data.itemA;
    }
    else if (choice == 1)
    {
        item = data.itemB;
    }
    else if (choice == 2)
    {
        item = data.itemC;
    }

    if (item == 0)
    {
        return 0;
    }

    database.LoadObject(this->object, item);
    id = this->data->data.itemA;
    name = ObjectName(this->object);
    return 1;
}

// swd3e.exe 0x00489260: skill `choice` (0: skillA, 1: skillB) of the enemy loaded into `object` and its name copied
// to `name`; 0 without that skill
int BattleUnit::SkillName(Database& database, int choice, std::string& name)
{
    const ObjectData& data = this->data->data;
    u16 skill = 0;

    if (choice == 0)
    {
        skill = data.skillA;
    }
    else if (choice == 1)
    {
        skill = data.skillB;
    }

    if (skill == 0)
    {
        return 0;
    }

    database.LoadObject(this->object, skill);
    name = ObjectName(this->object);
    return 1;
}

// swd3e.exe 0x00488D40: the object an enemy drops (dropItem) on a roll of 0..19 below its dropChance; 0 otherwise
u16 BattleUnit::RollDrop(BattleServices& services)
{
    const ObjectData& data = this->data->data;

    if (data.dropItem == 0 || services.random.Below(kDropRoll) >= data.dropChance)
    {
        return 0;
    }

    return this->data->data.dropItem;
}

// swd3e.exe 0x0047FF60: the first worn accessory whose proficiency counter in `list` is full (at its unk44) and not
// yet done: the counter marked done and the accessory's counter id returned (0 when none; the second accessory is not
// looked at once the first is). The search starts at the head of the list.
u16 BattleUnit::FinishProficiency(CounterList& list)
{
    u16 finished = 0;
    bool found = false;

    for (const ObjectRecord& accessory : this->accessories)
    {
        const ObjectData& data = accessory.data;

        if (data.act == 0)
        {
            continue;
        }

        if (found)
        {
            return finished;
        }

        for (CounterNode* node = &list; node != nullptr; node = node->next.get())
        {
            if (static_cast<u16>(node->id) == data.act && node->done == 0 && node->value >= data.counterMax)
            {
                found = true;
                node->value = data.counterMax;
                node->done = 1;
                finished = data.act;
                break;
            }
        }
    }

    return finished;
}

// swd32.exe 0x00476600 (unmatched in swd3e): a refinable enemy (MissedMark) turned into one of its objects by a role of
// `level` with the
// talisman brush proficiency `proficiency`: below 50 its first object, 50..79 one of the first two, 80..100 one of
// three at random; a roll of 0..99 below 60 (90 when `level` is at least the enemy's) loads it into `object` and ends
// the mark. The object's actionKind when it is of kind bit ObjectData::UnkKind8000000; 0 otherwise.
u16 BattleUnit::RefineTalisman(BattleServices& services, Database& database, u16 proficiency, u8 level)
{
    if ((this->marks & BattleUnit::MissedMark) == 0)
    {
        return 0;
    }

    u32 choices = 1;

    if (proficiency >= kTwoChoices && proficiency <= kTwoChoicesEnd)
    {
        choices = 2;
    }

    if (proficiency >= kThreeChoices && proficiency <= kThreeChoicesEnd)
    {
        choices = kRefineObjects;
    }

    const auto choice = static_cast<u16>(services.random.Below(choices) + 1) - 1;
    const ObjectData& data = this->data->data;
    const u16 item = choice == 0 ? data.itemA : choice == 1 ? data.itemB : choice == 2 ? data.itemC : u16{0};

    if (item == 0)
    {
        return 0;
    }

    const u16 chance = level >= data.level ? kSureRefine : kRefineChance;

    if (static_cast<u16>(services.random.Below(kRefineRoll)) >= chance)
    {
        return 0;
    }

    database.LoadObject(this->object, item);
    this->marks = static_cast<u16>(this->marks & ~BattleUnit::MissedMark);

    if ((this->object.data.kind & ObjectData::UnkKind8000000) == 0)
    {
        return 0;
    }

    return this->object.data.actionKind;
}

// swd32.exe 0x0046E090 (unmatched in swd3e): autoControl (only its address is used: battle talk command 0x3A tests it)
i32 BattleUnit::Unk2B00() const
{
    return this->autoControl;
}

// swd32.exe 0x0046E0A0 (unmatched in swd3e): guestControl (only its address is used: battle talk command 0x3A tests it)
i32 BattleUnit::Unk2B04() const
{
    return this->guestControl;
}

// swd3e.exe 0x0049B6D0: the party record's hit points as a share of `scale` (truncated)
i32 BattleUnit::HitPointShare(int scale) const
{
    const double share = static_cast<double>(this->roleRecord->hitPoints) /
                         static_cast<double>(this->roleRecord->maxHitPoints) * static_cast<double>(scale);
    return crt::Ftol(share);
}

// swd3e.exe 0x0049B700: with equipment flag HitCancel the hit number of the last target slot is taken back once: its
// amount off the hit damage, its digits cleared (hitCancelWindow -2, hitCancelled 1). Not while panel flag 0x800 is set
// or once spent; 1 while it holds.
int BattleUnit::CancelHitNumber(BattleServices& services)
{
    if ((services.state.panelFlags & BattleState::NoHitCancelPanel) != 0 || this->hitCancelWindow < 0)
    {
        return 0;
    }

    if (this->hitCancelled == 1)
    {
        return 1;
    }

    if ((this->equipmentFlags & BattleUnit::HitCancel) == 0)
    {
        return 0;
    }

    this->hitCancelled = 0;

    if (this->hitCancelWindow <= 0)
    {
        this->hitCancelWindow = kHitCancelMissed;
        return 0;
    }

    auto number = [](i16 thousands, i16 hundreds, i16 tens, i16 ones)
    {
        return ones + kTens * (tens + kTens * (hundreds + kTens * thousands));
    };

    // The slot before targetCount (0x0049B759). At 0 the original reads the last four damage delays as the digits
    // and clears them: the read is kept, the clearing is not. A wrapped count past the table takes nothing
    // (deviations.md).
    if (this->targetCount == 0)
    {
        constexpr std::size_t kBefore = BattleUnit::MaxTargets - BattleUnit::DamageDigits;
        const auto& delays = this->damageDelays;
        services.state.hitDamage -= number(
            static_cast<i16>(delays[kBefore]),
            static_cast<i16>(delays[kBefore + 1]),
            static_cast<i16>(delays[kBefore + 2]),
            static_cast<i16>(delays[kBefore + 3])
        );
    }
    else if (this->targetCount <= BattleUnit::MaxTargets)
    {
        auto& digits = this->damageDigits[static_cast<std::size_t>(this->targetCount - 1)];
        services.state.hitDamage -= number(digits[0], digits[1], digits[2], digits[3]);
        digits = {};
    }

    this->hitCancelWindow = kHitCancelTaken;
    this->hitCancelled = 1;
    return 1;
}

// swd3e.exe 0x0049B7D0: the enemy's attack is over: the 洞察光環 window closes
void BattleUnit::ClearHitCancel()
{
    this->hitCancelWindow = 0;
}

// swd3e.exe 0x0049B7E0: a lasting poison held more than three turns
bool BattleUnit::PoisonLasted() const
{
    return (this->stateFlags & BattleUnit::Flag2BC0Poison) != 0 && this->poisonTurns > kLastedTurns;
}

// swd3e.exe 0x0049B800
i16 BattleUnit::PoisonBase() const
{
    return this->poisonBase;
}

// swd3e.exe 0x0049B960: a turn of a lasting poison counted
void BattleUnit::CountPoisonTurn()
{
    if ((this->stateFlags & BattleUnit::Flag2BC0Poison) != 0)
    {
        ++this->poisonTurns;
    }
}

// swd3e.exe 0x0049B980
void BattleUnit::MarkAimsOwnSide()
{
    this->stateFlags |= kFlag2BC0Bit28;
}

// swd3e.exe 0x0049B990
i32 BattleUnit::PartyMember() const
{
    return this->partyMember;
}

// swd3e.exe 0x0049B9A0
i32 BattleUnit::AutoControl() const
{
    return this->autoControl;
}

// swd3e.exe 0x0049B9B0
i32 BattleUnit::GuestControl() const
{
    return this->guestControl;
}

// swd3e.exe 0x0049B9C0
i32 BattleUnit::Ghost() const
{
    return this->ghost;
}

// swd3e.exe 0x0049B9D0: a ripple over the whole screen (a 200 x 200 grid) splashed at (100, 50) and moved to 0x50
// left of and 0x78 above the unit, act 0x17E7 in slot act 10; stateFlags bit 20 marks it (DrawEffects runs it)
void BattleUnit::StartRipple(BattleServices& services)
{
    services.state.effectHolds = 1;
    services.state.battleBusy = 1;
    this->stateFlags |= kFlag2BC0Ripple;
    services.state.ripple = std::make_unique<ScriptObject>(
        Display::Width,
        Display::Height,
        0,
        0,
        BattleState::RippleGrid,
        BattleState::RippleGrid
    );
    services.state.ripple
        ->Splash(BattleUnit::RippleSplashX, BattleUnit::RippleSplashY, kRippleRadius, kRippleDepth, services.crtRandom);
    services.state.ripple->MoveTo(this->placement.x - kRippleLeft, this->placement.y - kRippleUp);
    this->slotActs[kRippleSlot].id = kRippleAct;
    this->rippleFrames = 0;
}

// swd3e.exe 0x00493EB0: the effects drawn over the unit, the shadow picture (the caller's, at (x, y)) for the overlays.
// The ripple of StartRipple runs over the unit for 30 frames, then ends. With an effect and the unit not guarding nor
// invisible: the first effect with an act (the head node itself when it has one) is animated above the unit (the
// turns of a status 0x400 effect passed on the way kept for its number); then by the status: the act of slot 10
// (status 0x200: at its end the unit is marked RegressedMark and turned), the stone overlay (bit 2, wiping in from the
// bottom while overlayWipe has bit 15; nothing follows it), the acts of status 0x100 and of Slowed, the poison tint
// (a lasting poison greener), the freeze tint (bit 1, wiping in likewise, greener and bluer while more turns are
// left) and the darkening of status 0x400 with its turns.
void BattleUnit::DrawEffects(BattleServices& services, int x, int y, smooth::Scene& scene)
{
    BattleState& battle = services.state;
    smooth::ScenePainter painter(services, scene);

    if ((this->stateFlags & kFlag2BC0Ripple) != 0)
    {
        ++this->rippleFrames;

        // Without a ripple the original calls through a null pointer: the ripple is skipped. The copy of the screen
        // the original takes before the ripple moves is taken where it refracts: nothing is drawn between.
        if (ScriptObject* ripple = battle.ripple.get(); ripple != nullptr)
        {
            ripple->MoveTo(this->placement.x - kRippleLeft, this->placement.y - kRippleUp);
            painter.Refract(*ripple);
            ripple->Step();
        }

        if (this->rippleFrames > kRippleFrames)
        {
            battle.ripple.reset();
            this->rippleFrames = 0;
            battle.effectHolds = 0;
            battle.turnPlaying = 0;
            battle.battleBusy = 0;
            this->stateFlags &= ~kFlag2BC0Ripple;
            this->slotActs[kRippleSlot] = ActState{};
        }
    }

    if (this->effects.next == nullptr || this->guarding == 1 || (this->marks & BattleUnit::GuardingMark) != 0 ||
        (this->status & BattleUnit::Invisible) != 0)
    {
        return;
    }

    u16 turns = 0;
    EffectNode* node = &this->effects;

    if (node->act.id <= 0)
    {
        do
        {
            if ((node->bits & BattleUnit::Cursed) != 0)
            {
                turns = node->turns;
            }

            node = node->next.get();
        } while (node != nullptr && node->act.id <= 0);
    }

    if (node != nullptr)
    {
        ActState& act = node->act;
        act.hold = this->held == 1 ? 1 : 0;

        if (services.acts.Run(act) == 0)
        {
            return;
        }

        this->picture = services.archive.GetPicture(act.frame, act.picture);

        // A missing picture is read through a null pointer in the original.
        if (this->picture != nullptr && (this->stateFlags & BattleUnit::StaggeringFlag) == 0)
        {
            const Picture& picture = *this->picture;
            painter.SetSource(picture.data.data());
            painter.DrawPicture(
                this->placement.x - act.x,
                this->placement.y - (picture.height >> 1) - this->mainAct.y,
                picture.width,
                picture.height,
                act.flags
            );
        }
    }

    if (this->status == 0)
    {
        return;
    }

    // An act drawn at the unit's place less its own (`act` run first: false when it cannot run).
    auto drawAct = [this, &services, &painter](ActState& act)
    {
        if (services.acts.Run(act) == 0)
        {
            return false;
        }

        this->picture = services.archive.GetPicture(act.frame, act.picture);

        // A missing picture is read through a null pointer in the original.
        if (this->picture != nullptr)
        {
            const Picture& picture = *this->picture;
            painter.SetSource(picture.data.data());
            painter.DrawPicture(
                this->placement.x - act.x,
                this->placement.y - act.y,
                picture.width,
                picture.height,
                act.flags
            );
        }

        return true;
    };

    ActState& slot = this->slotActs[kRippleSlot];

    if ((this->status & BattleUnit::StatsScaled) != 0 && (this->stateFlags & BattleUnit::StaggeringFlag) == 0 &&
        slot.id != 0)
    {
        if (!drawAct(slot))
        {
            return;
        }

        if (slot.waiting == 1)
        {
            this->marks = static_cast<u16>(this->marks | BattleUnit::RegressedMark);
            this->facing = 1;
            this->noHurtAction = 1;
            slot = ActState{};
        }
    }

    // A missing shadow picture is read through a null pointer in the original: its overlays are not drawn.
    const Picture* shadow = this->shadowPicture;
    const u32 mirrored = this->drawFlags & kPictureBits;

    // The shadow picture drawn at (x, y) in `mode`, wiping in from the bottom while overlayWipe has bit 15 (tinted
    // for the wipe; the full overlay keeps the tint set before it).
    auto drawWiped = [this, shadow, &painter, x, y](u32 mode, const auto& tint)
    {
        const auto wipe = static_cast<i16>(this->overlayWipe);

        if (wipe >= 0)
        {
            tint();
            painter.SetSource(shadow->data.data());
            painter.DrawPicture(x, y, shadow->width, shadow->height, mode);
            return;
        }

        this->overlayWipe = static_cast<u16>(wipe + kWipeStep);
        const int lines = this->overlayWipe & kWipeLines;
        painter.SetClipClamped(x, y + shadow->height - lines, x + shadow->width, shadow->height + y);
        DrawOptions& options = painter.Options();
        options.tintRed = 0;
        options.tintGreen = kStoneTintGreen;
        options.tintBlue = kStoneTintBlue;
        painter.SetSource(shadow->data.data());
        painter.DrawPicture(x, y, shadow->width, shadow->height, mode);
        painter.SetClipClamped(0, 0, Display::Width, Display::Height);

        if ((this->overlayWipe & kWipeLines) >= shadow->height)
        {
            this->overlayWipe = 0;
        }
    };

    if ((this->status & BattleUnit::Stone) != 0)
    {
        this->shadowMode = mirrored | Painter::GrayUnder;

        if (shadow != nullptr)
        {
            drawWiped(
                this->shadowMode,
                []
                {
                }
            );
        }

        return;
    }

    if ((this->status & BattleUnit::Burning) != 0)
    {
        ActState& act = this->status100Act;
        act.action = this->kind == 0 ? 1 : 0;
        act.id = kStatus100Act;

        if (!drawAct(act))
        {
            return;
        }

        if (act.waiting == 1)
        {
            act = ActState{};
        }
    }

    if ((this->status & BattleUnit::Slowed) != 0)
    {
        ActState& act = this->slowedAct;
        act.action = this->kind == 0 ? 1 : 0;
        act.id = kSlowedEffectAct;

        if (!drawAct(act))
        {
            return;
        }

        if (act.waiting == 1)
        {
            act = ActState{};
        }
    }

    DrawOptions& options = painter.Options();

    if ((this->status & BattleUnit::Poisoned) != 0)
    {
        this->shadowMode = mirrored;
        options.tintRed = kPoisonTint;
        options.tintGreen = 0;
        options.tintBlue = kPoisonTint;

        if ((this->stateFlags & BattleUnit::Flag2BC0Poison) != 0)
        {
            options.tintGreen = kLastingPoisonGreen;
            options.tintRed = kLastingPoisonTint;
            options.tintBlue = kLastingPoisonTint;
        }

        if (shadow != nullptr)
        {
            painter.SetSource(shadow->data.data());
            painter.DrawPicture(x, y, shadow->width, shadow->height, this->shadowMode | Painter::TintUnder);
        }
    }

    if ((this->status & BattleUnit::Frozen) != 0)
    {
        this->shadowMode = mirrored;

        if (shadow != nullptr)
        {
            drawWiped(
                this->shadowMode | Painter::TintUnder,
                [this, &options]
                {
                    const auto green = static_cast<int>(crt::Ftol(this->EffectShare(BattleUnit::Frozen)));
                    const auto blue = static_cast<int>(crt::Ftol(this->EffectShare(BattleUnit::Frozen)));
                    options.tintRed = 0;
                    options.tintGreen = kFreezeGreenStep * green + kFreezeGreen;
                    options.tintBlue = kFreezeBlueStep * blue + kFreezeBlue;
                }
            );
        }
    }

    if ((this->status & BattleUnit::Cursed) != 0)
    {
        this->shadowMode = mirrored;
        const double share = this->EffectShare(BattleUnit::Cursed) * static_cast<double>(kStatus400Scale);
        const int tint = kStatus400Tint - static_cast<int>(crt::Ftol(share));
        options.tintRed = tint;
        options.tintGreen = tint;
        options.tintBlue = tint;

        if (shadow != nullptr)
        {
            painter.SetSource(shadow->data.data());
            painter.DrawPicture(x, y, shadow->width, shadow->height, this->shadowMode | Painter::TintUnder);
        }

        const int numberX = this->placement.x + kTurnsLeft;
        const int numberY = this->placement.y - this->mainAct.y;
        scene.Add(
            [turns, numberX, numberY](BattleServices& drawing)
            {
                drawing.hud.DrawNumber(kTurnsNumbers, turns, numberX, numberY);
            }
        );
    }
}

// swd3e.exe 0x0049BAB0: the enrage counters: a party role's event 2 sets enrageCounter2FD6 to 1; an enemy counts
// events 0 and 2 (or spends the counter on events 1 and 3) when its condition is the matching one (4..7)
int BattleUnit::CountEnrageEvent(int event)
{
    if (this->kind == BattleUnit::PartyRole)
    {
        if (event == kEnrageEvent2)
        {
            this->enrageCounter2FD6 = 1;
        }

        return 1;
    }

    const u16 condition = this->data->data.enrageCondition;

    switch (event)
    {
        case kEnrageEvent0:
            if (condition == kCounter2FD5Condition)
            {
                ++this->enrageCounter2FD5;
            }

            break;

        case kEnrageEvent1:
            if (condition == kSpent2FD5Condition)
            {
                this->enrageCounter2FD5 = BattleUnit::CounterSpent;
            }

            break;

        case kEnrageEvent2:
            if (condition == kCounter2FD6Condition)
            {
                ++this->enrageCounter2FD6;
            }

            break;

        case kEnrageEvent3:
            if (condition == kSpent2FD6Condition)
            {
                this->enrageCounter2FD6 = BattleUnit::CounterSpent;
            }

            break;

        default:
            break;
    }

    return event;
}

// swd3e.exe 0x0049C290
u8 BattleUnit::EnrageElement() const
{
    return this->enrageElement;
}

// swd3e.exe 0x0049C2B0
u8 BattleUnit::CommandTurns() const
{
    return this->command.turns;
}

// swd3e.exe 0x0049C310
void BattleUnit::SetTinted(int on)
{
    if (on == 1)
    {
        this->stateFlags |= kFlag2BC0Tinted;
    }
    else
    {
        this->stateFlags &= ~kFlag2BC0Tinted;
    }
}

// swd3e.exe 0x0049C340: set by enrage 0x3F2
int BattleUnit::MagicWarded() const
{
    return (this->stateFlags & kFlag2BC0MagicWard) != 0 ? 1 : 0;
}

// swd3e.exe 0x0049C350
i32 BattleUnit::RaiseStateFlags(i32 bits)
{
    this->stateFlags |= static_cast<u32>(bits);
    return bits;
}

// swd3e.exe 0x0049C370
i32 BattleUnit::ClearStateFlags(i32 bits)
{
    this->stateFlags &= ~static_cast<u32>(bits);
    return ~bits;
}

// swd3e.exe 0x0049C390
int BattleUnit::DamageTransferred() const
{
    return (this->status & BattleUnit::DamageTransfer) != 0 ? 1 : 0;
}

// swd3e.exe 0x0049C3A0: the command brings a rise, invisibility or a barrier, has action flag 12, or the unit's own
// object has kind bit 2
int BattleUnit::CommandSupports() const
{
    const u32 buffs = static_cast<u32>(this->command.statusBits);

    if ((buffs & kSupportBuffs) != 0 || (this->command.actionFlags & UnitCommand::Summons) != 0)
    {
        return 1;
    }

    return (LowByte(this->object.data.kind) & kSupportKind) != 0 ? 1 : 0;
}

// swd3e.exe 0x0049C410: bit 15 of the command's ailment
int BattleUnit::CommandRefreshOnly() const
{
    return (this->command.ailment & SkillScript::RefreshOnly) != 0 ? 1 : 0;
}

// swd3e.exe 0x0049C420
bool BattleUnit::HasStatus(u32 bits) const
{
    return (bits & this->status) != 0;
}

// swd3e.exe 0x00489430: an enemy's hit points plus its attack
i32 BattleUnit::HitPointsAndAttack() const
{
    return this->data->data.hitPoints + this->data->data.attack;
}

// swd3e.exe 0x00489440: 1 when an enemy has no choice left: it chose its objects (unk2FD9) and has none of them, or
// it chose its skills (unk2FDA) and has no uses of them
int BattleUnit::OutOfChoices() const
{
    const ObjectData& data = this->data->data;

    if (this->unk2FD9 == 1 && data.itemACount == 0 && data.itemBCount == 0 && data.itemCCount == 0)
    {
        return 1;
    }

    if (this->unk2FDA != 1)
    {
        return 0;
    }

    return data.skillACount == 0 && data.skillBCount == 0 ? 1 : 0;
}

// swd3e.exe 0x004896C0
u8 BattleUnit::ObjectYang() const
{
    return this->data->data.yang;
}

// swd3e.exe 0x004896D0: the element (1..5) of the object's first resistance, 0 without one
int BattleUnit::FirstResistance() const
{
    const auto& resistances = this->data->data.resistances;

    for (std::size_t element = 0; element < resistances.size(); ++element)
    {
        if (resistances[element] != 0)
        {
            return static_cast<int>(element) + 1;
        }
    }

    return 0;
}

// swd3e.exe 0x004896F0: the object is a named one (kind bit 5)
int BattleUnit::Named() const
{
    return (LowByte(this->data->data.kind) & ObjectData::Boss) != 0 ? 1 : 0;
}

// swd3e.exe 0x00489710: the turn's command cleared: command word +0x18, the cast countdown, the ready action, aimed,
// the target and the start of the skill name
void BattleUnit::ClearTurnCommand()
{
    this->command.castSpeed = 0;
    this->castCountdown = 0;
    this->readyAction = 0;
    this->aimed = 0;
    this->target = 0;
    std::fill_n(this->skillName.begin(), BattleUnit::ClearedNameBytes, '\0');
}

// swd3e.exe 0x0049A9B0
u16 BattleUnit::FollowAct() const
{
    return this->command.followAct;
}

// swd3e.exe 0x00491CC0
int BattleUnit::CommandDefeatsAll() const
{
    return (this->command.actionFlags & UnitCommand::DefeatsAll) != 0 ? 1 : 0;
}

// swd3e.exe 0x00491CD0
int BattleUnit::CommandTransfersDamage() const
{
    return (this->command.actionFlags & UnitCommand::TransfersDamage) != 0 ? 1 : 0;
}

// swd3e.exe 0x00491CF0
bool BattleUnit::HasActionFlags(u32 flags) const
{
    return (flags & this->command.actionFlags) != 0;
}

// swd3e.exe 0x0048B790
int BattleUnit::SetStandingAside(int value)
{
    this->standingAside = value;
    return value;
}

// swd3e.exe 0x004875E0
void BattleUnit::RaiseFlag2BC0Bit17()
{
    this->stateFlags |= kFlag2BC0Bit17;
}

// swd3e.exe 0x004875F0
int BattleUnit::Flag2BC0Bit17() const
{
    return (this->stateFlags & kFlag2BC0Bit17) != 0 ? 1 : 0;
}

// swd3e.exe 0x00487A70: the party record's hit points at most a `share`th of their maximum
bool BattleUnit::HitPointsAtMost(int share) const
{
    return this->roleRecord->hitPoints <= this->roleRecord->maxHitPoints / share;
}

// swd3e.exe 0x0049AA20: a party role's agility (0 for others)
i16 BattleUnit::RoleAgility() const
{
    return this->kind == BattleUnit::PartyRole ? this->roleRecord->agility : i16{0};
}

// swd3e.exe 0x0049AA40: a party role's attack bonus (0 for others)
u16 BattleUnit::RoleAttackBonus() const
{
    return this->kind == BattleUnit::PartyRole ? this->roleRecord->attackBonus : u16{0};
}

// swd3e.exe 0x0048B170: the cast countdown filled for a command with castSpeed, else emptied
void BattleUnit::StartCastCountdown()
{
    this->castCountdown = this->command.castSpeed != 0 ? kCastCountdownFull : i16{0};
}

// swd3e.exe 0x0048B190: the cast countdown scaled to 62 pixels of its full 0x960
int BattleUnit::CastCountdownLength() const
{
    const double share = static_cast<double>(this->castCountdown) * static_cast<double>(kCastCountdownStep);
    return static_cast<int>(crt::Ftol(share * static_cast<double>(kCastCountdownPixels)));
}

// swd3e.exe 0x00488AB0: an enemy with heal uses left, unless flag 2BC0 bit 21 holds
bool BattleUnit::CanHeal() const
{
    if ((this->stateFlags & kFlag2BC0Pulse) != 0)
    {
        return false;
    }

    const ObjectData& data = this->data->data;
    return data.healCountA != 0 || data.healCountB != 0;
}

// swd3e.exe 0x0049C2A0: an empty member taking one value, called with 0 on every unit when the units start sliding
// back (0x0045BEA0)
void BattleUnit::SlideHook(int value)
{
    static_cast<void>(value);
}

// swd3e.exe 0x0047FF00: the level of the worn dragon treasure (accessory kind 0x25) in `list`, 0 without its counter.
// Without such a treasure the original reads the id past the two accessories (from the main act); id 0 here
// (deviations.md).
u16 BattleUnit::TreasureLevel(const CounterList& list) const
{
    i16 id = 0;

    for (const ObjectRecord& accessory : this->accessories)
    {
        if (accessory.data.actionKind == kTreasureKind)
        {
            id = static_cast<i16>(accessory.data.act);
            break;
        }
    }

    for (const CounterNode* node = &list; node != nullptr; node = node->next.get())
    {
        if (node->id == id)
        {
            return node->level;
        }
    }

    return 0;
}

// swd3e.exe 0x0047FD20: the worn treasures of `kind` (their actionKind) gain `amount` experience in `list` (a missing
// counter appended, needing 50 less the amount): the counter rises to its counterMax, the amount is taken from what its
// next level needs (all of it when it is less; then nothing is left for the second treasure), and reaching the level
// raises it (the next needing 50 below level 4, 0x78 below 8, 0x12C below 16, then 0x201, less what was left over: 1)
int BattleUnit::AddTreasureExperience(CounterList& list, u16 kind, u16 amount)
{
    int leveled = 0;
    bool found = false;
    CounterNode* at = list.id != 0 ? list.next.get() : &list;

    for (const ObjectRecord& accessory : this->accessories)
    {
        const ObjectData& data = accessory.data;
        const auto id = static_cast<i16>(data.act);

        if (id == 0 || static_cast<i32>(static_cast<i16>(data.actionKind)) != static_cast<i32>(kind))
        {
            continue;
        }

        leveled = 0;

        while (at->id != id && at->next != nullptr)
        {
            at = at->next.get();
        }

        if (at->id != id)
        {
            if (found)
            {
                continue;
            }

            at->next = std::make_unique<CounterNode>();
            at = at->next.get();
            at->id = id;
            at->value = amount >= data.counterMax ? data.counterMax : amount;
            at->toNext = static_cast<i16>(kFirstTreasureLevel - amount);
            at->percent = static_cast<u16>(crt::Ftol(
                static_cast<double>(at->value) / static_cast<double>(data.counterMax) * BattleUnit::CounterPercent
            ));
            ++list.id;
            continue;
        }

        found = true;

        if (at->done != 0)
        {
            continue;
        }

        at->value = static_cast<u16>(at->value + amount);

        if (at->value >= data.counterMax)
        {
            at->value = data.counterMax;
        }

        if (at->toNext < static_cast<int>(amount))
        {
            at->toNext = 0;
        }
        else
        {
            at->toNext = static_cast<i16>(at->toNext - amount);
            amount = 0;
        }

        if (at->toNext <= 0)
        {
            ++at->level;
            at->toNext = 0;

            // The level is compared as a signed word (0x0047FDDD..0x0047FE1C).
            const auto level = static_cast<i16>(at->level);

            if (level < kTreasureTier1)
            {
                at->toNext = kFirstTreasureLevel;
            }

            if (level >= kTreasureTier1 && level < kTreasureTier2)
            {
                at->toNext = kSecondTreasureLevel;
            }

            if (level >= kTreasureTier2 && level < kTreasureTier3)
            {
                at->toNext = kThirdTreasureLevel;
            }

            if (level >= kTreasureTier3)
            {
                at->toNext = kLastTreasureLevel;
            }

            at->toNext = static_cast<i16>(at->toNext - amount);
            leveled = 1;
        }

        at->percent = static_cast<u16>(crt::Ftol(
            static_cast<double>(at->value) / static_cast<double>(data.counterMax) * BattleUnit::CounterPercent
        ));
    }

    return leveled;
}

// swd3e.exe 0x00488AF0: an enemy below a third of its maximum hit points (its override, else its object's). The test
// of flag 2BC0 bit 21 in the original compares the masked bit with 1, which never holds.
bool BattleUnit::IsWeakEnemy() const
{
    const ObjectData& data = this->data->data;
    const i32 hitPoints = this->hitPointsOverride != 0 ? this->hitPointsOverride : data.hitPoints;
    return hitPoints < data.maxHitPoints / kWeakEnemyShare;
}

// swd3e.exe 0x004902E0: a frame of the cast countdown running down by the command's castSpeed (not while held or marked
// FrozenMark; then actionStarted is cleared): 1 once it is empty or without castSpeed. Nothing with a target; a fallen
// unit other than the talisman ghost loses its gauge (0).
int BattleUnit::StepCastCountdown()
{
    if (this->target != 0)
    {
        return 0;
    }

    if (this->Ghost() == 0 && (this->defeated == 1 || this->dying == 1))
    {
        this->castCountdown = 0;
        this->castCounting = 0;
        return 0;
    }

    const u16 step = this->command.castSpeed;

    if (step == 0)
    {
        return 1;
    }

    if ((this->marks & BattleUnit::Held) != 0 || (this->marks & BattleUnit::FrozenMark) != 0)
    {
        return 0;
    }

    this->castCountdown = static_cast<i16>(this->castCountdown - step);
    this->castCounting = 1;

    if (this->castCountdown <= 0)
    {
        this->castCountdown = 0;
        this->castCounting = 0;
        return 1;
    }

    this->actionStarted = 0;
    return 0;
}
}  // namespace swd3e

namespace swd3e
{

// swd3e.exe 0x004873C0: one frame of an entrance at the draw position of `anchor`: the field darkens by tint (darkRed,
// darkGreen and darkBlue -12, darkened set, darkenByTint as by Game::DarkenByTint), then while `stage` is 0 action
// 0x24 of act `act` grows in mirrored, zoomed from 0xC18 down by glowLevel (0x28 more a frame) about its origin, until
// glowLevel reaches 0x800 (stage 1, the act cleared); from stage 1 act 0x1C98 plays at the anchor's place, 1 once it
// ends (glowLevel and stage 0, the act cleared). 0 otherwise, or when an act cannot run.
int BattleUnit::ZoomEntranceFrame(BattleServices& services, BattleUnit& anchor, u16 act)
{
    BattleState& battle = services.state;
    battle.darkRed = kEntranceDark;
    battle.darkGreen = kEntranceDark;
    battle.darkBlue = kEntranceDark;
    battle.darkened = 1;
    battle.darkenByTint = 1;
    ActState& state = this->standAct;
    state.action = kEntranceAction;
    state.id = act;
    u16 x = 0;
    u16 y = 0;

    if (this->stage == 0)
    {
        if (services.acts.Run(state) == 0)
        {
            return 0;
        }

        this->picture = services.archive.GetPicture(state.frame, state.picture);
        anchor.GetDrawPosition(x, y);
        smooth::Scene scene;
        smooth::ScenePainter painter(services, scene);
        const int zoom = kEntranceZoom - this->glowLevel;
        painter.SetZoom(state.x, state.y, zoom, zoom);

        // A missing picture is read through a null pointer in the original.
        if (this->picture != nullptr)
        {
            painter.SetSource(this->picture->data.data());
            painter.DrawPicture(
                state.x + static_cast<i16>(x) - this->picture->width,
                static_cast<i16>(y) - state.y,
                this->picture->width,
                this->picture->height,
                state.flags | Painter::ZoomCopy | Painter::Mirror
            );
        }

        scene.Show(services);
        this->glowLevel = static_cast<i16>(this->glowLevel + kEntranceGrowth);

        if (this->glowLevel >= kEntranceGrown)
        {
            this->glowLevel = 0;
            this->stage = BattleUnit::Entered;
            state = ActState{};
            return 0;
        }
    }

    if (this->stage != BattleUnit::Entered)
    {
        return 0;
    }

    state.id = kEnteredAct;
    state.action = 0;

    if (services.acts.Run(state) == 0)
    {
        return 0;
    }

    this->picture = services.archive.GetPicture(state.frame, state.picture);
    anchor.GetDrawPosition(x, y);

    // A missing picture is read through a null pointer in the original.
    if (this->picture != nullptr)
    {
        smooth::Scene scene;
        smooth::ScenePainter painter(services, scene);
        painter.SetSource(this->picture->data.data());
        painter.DrawPicture(
            static_cast<i16>(x) - state.x,
            static_cast<i16>(y) - state.y,
            this->picture->width,
            this->picture->height,
            state.flags
        );
        scene.Show(services);
    }

    if (state.waiting != 1)
    {
        return 0;
    }

    this->glowLevel = 0;
    this->stage = 0;
    state = ActState{};
    return 1;
}

}  // namespace swd3e

namespace swd3e
{

// swd3e.exe 0x004877A0: one frame of the cast pose (action 0x34 of the unit's act; inAction set): its picture over its
// shadow (a third high, sheared by a quarter, tinted -6, -1 for an auto role) at its place, mirrored when facing back
// (actAnchorX from the right edge then), its sound played once and panned to the unit's side. Once the pose marks
// Strikes or FollowsUp it is done (1) without `slotAct`; with one, slot act 0 plays it over the screen from (0, 0) and
// both acts are cleared when it ends (1). 0 otherwise.
int BattleUnit::CastPoseFrame(BattleServices& services, i32 slotAct)
{
    ActState& pose = this->standAct;
    pose.id = this->actId;
    this->inAction = 1;
    pose.action = kCastPoseAction;

    if (services.acts.Run(pose) == 0)
    {
        return 0;
    }

    this->picture = services.archive.GetPicture(pose.frame, pose.picture);

    // A missing picture is read through a null pointer in the original.
    if (this->picture == nullptr)
    {
        return 0;
    }

    const Picture& picture = *this->picture;
    u32 flags = pose.flags;
    auto originX = static_cast<i16>(pose.x);
    this->actAnchorX = pose.anchorX;

    if (this->facing == 1)
    {
        flags ^= Painter::Mirror;
        originX = static_cast<i16>(picture.width - pose.x);

        if (pose.anchorX != 0)
        {
            this->actAnchorX = static_cast<u16>(picture.width - pose.anchorX);
        }
    }

    smooth::Scene scene;
    smooth::ScenePainter painter(services, scene);
    const int shadowHeight = picture.height / BattleUnit::ShadowShare;
    DrawOptions& options = painter.Options();
    options.scaleHeight = shadowHeight;
    options.shear = picture.height >> BattleUnit::ShadowShearShift;
    const int tint = this->autoControl == 1 ? kAutoShadowTint : BattleUnit::ShadowTint;
    options.tintRed = tint;
    options.tintGreen = tint;
    options.tintBlue = tint;
    services.audio.PlaySound(pose.view, services.config.soundVolume);
    services.audio.SetSoundPan(pose.view, this->placement.x >= kScreenMiddle ? kSidePan : -kSidePan);
    this->shadowMode = (flags & (Painter::RleSource | Painter::Mirror | Painter::Flip)) | Painter::Shadow;
    pose.view = 0;
    painter.SetSource(picture.data.data());
    painter.DrawPicture(
        this->placement.x - originX,
        this->placement.y - shadowHeight,
        picture.width,
        picture.height,
        this->shadowMode
    );
    painter.DrawPicture(this->placement.x - originX, this->placement.y - pose.y, picture.width, picture.height, flags);
    scene.Show(services);

    if ((pose.target & (ActState::Strikes | ActState::FollowsUp)) == 0)
    {
        return 0;
    }

    if (slotAct <= 0)
    {
        return 1;
    }

    ActState& extra = this->slotActs[0];
    extra.action = 0;
    extra.id = static_cast<u32>(slotAct);

    if (services.acts.Run(extra) == 0)
    {
        return 0;
    }

    services.audio.PlaySound(extra.view, services.config.soundVolume);
    extra.view = 0;
    this->picture = services.archive.GetPicture(extra.frame, extra.picture);

    // A missing picture is read through a null pointer in the original.
    if (this->picture != nullptr)
    {
        smooth::Scene over;
        smooth::ScenePainter overPainter(services, over);
        overPainter.SetSource(this->picture->data.data());
        overPainter.DrawPicture(0, 0, this->picture->width, this->picture->height, extra.flags);
        over.Show(services);
    }

    if (extra.waiting != 1)
    {
        return 0;
    }

    extra = ActState{};
    pose = ActState{};
    return 1;
}

}  // namespace swd3e
