#pragma once

#include <cstddef>

#include "battle/battle_message.h"
#include "core/types.h"

// The constants of the battle's turns shared across battle_turn*.cpp and smooth/smooth_turn*.cpp.
namespace swd3e
{

constexpr i32 kMenuColumns = 3;     // swd3e: the menu is a grid of three commands a row
constexpr i32 kGhostMenuEntry = 7;  // swd3e: the menu entry of 符鬼 (kept while the ghost's orders show)
constexpr i32 kListPages = 3;
constexpr std::size_t kFixedCommands = 5;     // the commands of the menu before the accessory ones
constexpr u16 kFirstAccessoryCommand = 0x15;  // the accessory kinds that add a command
constexpr int kMenuRowHeight = 0x18;
constexpr int kMenuColumnWidth = 0x30;
constexpr int kTabEffect = 0x2394;  // the page tabs of the list of state 2
constexpr int kTabWidth = 0x2A;
constexpr int kThrowCategory = 4;
constexpr int kListRowsShown = 7;
constexpr int kListRowHeight = 0x14;
constexpr int kListBarHeight = 0x18;
constexpr int kRefineRows = 5;
constexpr int kRefineColumnWidth = 0x70;
constexpr int kSpecialRowHeight = 0x16;
constexpr u16 kControlCommand = 0x19;
constexpr int kControlObjects = 3;
constexpr int kControlSkills = 2;
constexpr u16 kVictorySound = 0x12C;
constexpr std::size_t kBattlesFought = 1;  // RoleBattleBlock::unk00 [1] (inferred: battles fought)
constexpr u8 kNoLevelUp = 0xFF;            // the 升級 panel
constexpr u16 kLearnedSound = 0x160;
constexpr std::size_t kStatLines = 7;
constexpr u16 kShowNow = 0x64;  // BattleState::levelUpFrames: the new values show at once
constexpr u16 kRollStart = 0x1E;
constexpr u16 kRollSound = 0x125;
constexpr u16 kGaugePixel = 0xEEEE;
constexpr i32 kMenuOpened = 6;  // the confirm key of the menu
constexpr i32 kMenuIdleFrames = 0x96;

// Battle turn state machine, menu and command constants shared across battle_turn*.cpp.
constexpr i32 kBattleWon = 0x63;
constexpr i32 kBattleLost = 0x67;
constexpr i32 kLostQuietly = 0x68;  // a battle state that ends with frameResult 0
constexpr i32 kWaitState5 = 5;
constexpr i32 kWaitState1E = 0x1E;
constexpr i32 kWaitState29 = 0x29;  // swd3e
constexpr i32 kWaitState50 = 0x50;  // swd3e
constexpr i32 kWaitStateA = 0xA;    // swd3e: 融合 places its escort (the keys as state 5)
constexpr i32 kTurnState9 = 9;      // swd3e: prompts as kTurnState
constexpr int kTurnPointer = 0x238F;
constexpr int kNoTurnPointer = 0x2393;
constexpr i32 kListState2 = 2;
constexpr i32 kListState4 = 4;
constexpr i32 kListState1B = 0x1B;
constexpr u16 kNoPanelRole = 0xFFFF;
constexpr i32 kMenuState = 1;          // the command menu
constexpr i32 kMenuFixedCommands = 5;  // before the accessory commands
constexpr i32 kMenuStepMost = 10;
constexpr i32 kGatheringCommands = 2;  // the role that took 蓄勁 has commands 1 and 2
constexpr std::size_t kAccessorySlots = 2;
constexpr u16 kGatherCommand = 0x27;      // 蓄勁: below kGatherLeast percent the command is off
constexpr u16 kStrikeBackCommand = 0x28;  // 逆攻 (釋放 while the meter shows)
constexpr u16 kFuseCommand = 0x29;        // 融合: off without escorts
constexpr i32 kTargetState = 3;           // battle states of the menu
constexpr i32 kTalkState = 7;
constexpr i32 kSkillListState = 8;
constexpr i32 kSpellCommand = 2;  // the menu commands that open a list
constexpr i32 kItemCommand = 3;
constexpr i32 kSkillCommand = 4;
constexpr u16 kNoTalkRole = 0xFFFF;
constexpr i32 kListRows = 5;
constexpr i32 kListSlideStart = 0x50;    // the lists of states 0x29 and 0x50 slide in again from this
constexpr u8 kRefineOptionTaken = 0x80;  // refineOptionsOpen once a 煉妖 choice was taken (MenuConfirm)
constexpr i32 kEscortRows = 2;
constexpr i32 kRefineMenuCommand = 6;
constexpr i32 kOpenListRows = 4;
constexpr i32 kAttackCommand = 1;
constexpr i32 kGuardCommand = 5;
constexpr i32 kAimedCommand15 = 0x15;
constexpr i32 kBaitOption = 2;    // 誘餌: state 0x50
constexpr int kFuseCategory = 3;  // the object categories of SelectObject for 融合 and 誘餌
constexpr int kBaitCategory = 6;
constexpr i32 kLeaveCommand = 0x11;
constexpr i32 kLeaveState = 6;
constexpr i32 kGroupAttackCommand = 0x18;  // 群攻 (AccessoryKind::GroupAttack): aims at the whole enemy side
constexpr int kRefusalMessageX = 0x118;
constexpr int kRefusalMessageY = 0xA;
constexpr int kRefusalMessageFlags = BattleMessage::BlackBar | BattleMessage::Centered;
constexpr i32 kTalkOrder = 0x63;
constexpr i32 kEndCraft = 0x62;  // battle states of the end
constexpr i32 kEndVictory = 0x64;
constexpr i32 kEndLevelUps = 0x65;
constexpr i32 kEndLoot = 0x66;
constexpr i32 kEndStats = 0x6E;
constexpr i32 kEndNewSpell = 0x6F;
constexpr i32 kEndSpecials = 0x70;
constexpr i32 kEndMastery = 0x71;
constexpr i32 kEndMessageFrames = 0x14;
constexpr i16 kLearnedPose = 4;  // the pose of a learned skill (0x00471B93, 0x00475FAC, 0x0047606C)
constexpr u16 kRetreatMark = 0x4000;
}  // namespace swd3e
